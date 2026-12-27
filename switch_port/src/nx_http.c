/*
 * HTTPS by libcurl: the system's on Linux and macOS, with its certificates;
 * devkitPro's on the Switch, which uses the console's own TLS and
 * certificates. Windows has its own: nx_http_win.c. The AppImage carries its
 * own curl, which does not know where this system keeps its certificates
 * (NX_FIND_CA, linux.mk).
 */
#if !defined(NX_PHONE) && !defined(_WIN32)

#include <stdlib.h>
#include <string.h>
#ifdef NX_MACOS
#define CURL_DISABLE_DEPRECATION /* (the older options are wanted: Perform) */
#endif
#include <curl/curl.h>
#include <unistd.h>

#include "nx_http.h"
#include "nx_platform.h"
#include "nx_sockets.h"

typedef struct
{
    CURL *curl;
    const NxHttpSink *sink;
    int64_t from, size;
    bool told, stopped;
} Request;

static bool Tell(Request *r)
{
    long status = 0;

    if (r->told)
        return !r->stopped;
    r->told = true;
    curl_easy_getinfo(r->curl, CURLINFO_RESPONSE_CODE, &status);
    r->stopped = !r->sink->head(r->sink->context, (int)status, status == 206 ? r->from : 0, r->size);
    return !r->stopped;
}

static size_t OnHeader(char *line, size_t one, size_t count, void *context)
{
    Request *r = context;
    char text[128];
    size_t n = count < sizeof(text) - 1 ? count : sizeof(text) - 1;
    long long from, to, size;

    (void)one;
    memcpy(text, line, n);
    text[n] = 0;
    if (strncmp(text, "HTTP/", 5) == 0) /* another answer: after a redirection */
        r->from = 0, r->size = -1;
    else if (strncasecmp(text, "Content-Length:", 15) == 0 && r->size < 0)
        r->size = strtoll(text + 15, NULL, 10);
    else if (strncasecmp(text, "Content-Range:", 14) == 0
             && sscanf(text + 14, " bytes %lld-%lld/%lld", &from, &to, &size) == 3)
        r->from = from, r->size = size;
    return count;
}

static size_t OnData(char *data, size_t one, size_t count, void *context)
{
    Request *r = context;

    (void)one;
    if (!Tell(r) || !r->sink->data(r->sink->context, data, count))
    {
        r->stopped = true;
        return 0;
    }
    return count;
}

static int OnProgress(void *context, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d)
{
    Request *r = context;

    (void)a, (void)b, (void)c, (void)d;
    if (!r->sink->going(r->sink->context))
        r->stopped = true;
    return r->stopped;
}

#ifdef NX_FIND_CA
/* The system's certificates, where each family of distributions keeps them,
 * unless SSL_CERT_FILE says (OpenSSL reads it then). NULL: OpenSSL's own. */
static const char *SystemCertificates(void)
{
    static const char *const kFiles[] = {
        "/etc/ssl/certs/ca-certificates.crt",                /* Debian, Ubuntu, Arch, Gentoo */
        "/etc/pki/tls/certs/ca-bundle.crt",                  /* Fedora, RHEL */
        "/etc/ssl/ca-bundle.pem",                            /* openSUSE */
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", /* RHEL, CentOS */
        "/etc/ssl/cert.pem",                                 /* Alpine, Void */
    };
    size_t i;

    if (getenv("SSL_CERT_FILE") != NULL)
        return NULL;
    for (i = 0; i < sizeof(kFiles) / sizeof(kFiles[0]); i++)
        if (access(kFiles[i], R_OK) == 0)
            return kFiles[i];
    return NULL;
}
#endif

/* The Date of the same host's answer over plain HTTP, -1 if there is none. A
 * test's port is kept: its server answers both on one. */
static size_t OnDate(char *line, size_t one, size_t count, void *context)
{
    char text[128];
    size_t n = count < sizeof(text) - 1 ? count : sizeof(text) - 1;

    (void)one;
    memcpy(text, line, n);
    text[n] = 0;
    if (strncasecmp(text, "Date:", 5) == 0)
        *(int64_t *)context = (int64_t)curl_getdate(text + 5, NULL);
    return count;
}

static int64_t ServerTime(const char *url, bool test, const NxHttpSink *sink)
{
    Request r = {.sink = sink};
    const char *host = strstr(url, "://");
    char plain[300];
    int64_t said = -1;
    size_t n;

    if (host == NULL)
        return -1;
    host += 3;
    n = strcspn(host, test ? "/?#" : "/?#:");
    snprintf(plain, sizeof(plain), "http://%.*s/", (int)n, host);
    r.curl = curl_easy_init();
    if (r.curl == NULL)
        return -1;
    curl_easy_setopt(r.curl, CURLOPT_URL, plain);
    curl_easy_setopt(r.curl, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(r.curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(r.curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(r.curl, CURLOPT_TIMEOUT, 15L);
#if LIBCURL_VERSION_NUM >= 0x075700
    curl_easy_setopt(r.curl, CURLOPT_QUICK_EXIT, 1L);
#endif
    curl_easy_setopt(r.curl, CURLOPT_USERAGENT, "models-download/1");
    curl_easy_setopt(r.curl, CURLOPT_HEADERFUNCTION, OnDate);
    curl_easy_setopt(r.curl, CURLOPT_HEADERDATA, &said);
    curl_easy_setopt(r.curl, CURLOPT_XFERINFOFUNCTION, OnProgress);
    curl_easy_setopt(r.curl, CURLOPT_XFERINFODATA, &r);
    curl_easy_setopt(r.curl, CURLOPT_NOPROGRESS, 0L);
    if (curl_easy_perform(r.curl) != CURLE_OK)
        said = -1;
    curl_easy_cleanup(r.curl);
    return said;
}

static int Perform(const char *url, int64_t from, bool test, const NxHttpSink *sink)
{
    Request r = {.sink = sink, .size = -1};
    char range[32], error[CURL_ERROR_SIZE] = "";
    CURLcode result;
    long verified = 0;

    r.curl = curl_easy_init();
    if (r.curl == NULL)
        return NX_HTTP_CONNECTION;
    curl_easy_setopt(r.curl, CURLOPT_URL, url);
#ifdef NX_FIND_CA
    if (SystemCertificates() != NULL)
        curl_easy_setopt(r.curl, CURLOPT_CAINFO, SystemCertificates());
#endif
    /* A test's own authority, in its data folder. */
    if (test)
    {
        char authority[700];

        snprintf(authority, sizeof(authority), "%s/test_ca.crt", NxPlatform_DataDir());
        if (access(authority, R_OK) == 0)
            curl_easy_setopt(r.curl, CURLOPT_CAINFO, authority);
    }
    /* (macOS runs the player's own curl, which may be older than the SDK's
     * headers: macOS 11's refuses the _STR options and would leave a redirect
     * to http allowed.) */
#if LIBCURL_VERSION_NUM >= 0x075500 && !defined(NX_MACOS)
    curl_easy_setopt(r.curl, CURLOPT_PROTOCOLS_STR, test ? "https,http" : "https");
    curl_easy_setopt(r.curl, CURLOPT_REDIR_PROTOCOLS_STR, test ? "https,http" : "https");
#else
    curl_easy_setopt(r.curl, CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTPS | (test ? CURLPROTO_HTTP : 0)));
    curl_easy_setopt(r.curl, CURLOPT_REDIR_PROTOCOLS, (long)(CURLPROTO_HTTPS | (test ? CURLPROTO_HTTP : 0)));
#endif
    curl_easy_setopt(r.curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(r.curl, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(r.curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(r.curl, CURLOPT_CONNECTTIMEOUT, 20L);
#if LIBCURL_VERSION_NUM >= 0x075700
    /* Stopped while a name is looked up: not waited for. */
    curl_easy_setopt(r.curl, CURLOPT_QUICK_EXIT, 1L);
#endif
    /* Nothing for half a minute: the connection is lost. */
    curl_easy_setopt(r.curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(r.curl, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(r.curl, CURLOPT_USERAGENT, "models-download/1");
    curl_easy_setopt(r.curl, CURLOPT_ERRORBUFFER, error);
    curl_easy_setopt(r.curl, CURLOPT_HEADERFUNCTION, OnHeader);
    curl_easy_setopt(r.curl, CURLOPT_HEADERDATA, &r);
    curl_easy_setopt(r.curl, CURLOPT_WRITEFUNCTION, OnData);
    curl_easy_setopt(r.curl, CURLOPT_WRITEDATA, &r);
    curl_easy_setopt(r.curl, CURLOPT_XFERINFOFUNCTION, OnProgress);
    curl_easy_setopt(r.curl, CURLOPT_XFERINFODATA, &r);
    curl_easy_setopt(r.curl, CURLOPT_NOPROGRESS, 0L);
    if (from > 0)
    {
        snprintf(range, sizeof(range), "%lld-", (long long)from);
        curl_easy_setopt(r.curl, CURLOPT_RANGE, range);
    }
    result = curl_easy_perform(r.curl);
    if (result == CURLE_OK)
        Tell(&r); /* (an answer without data) */
    if (result != CURLE_OK)
        curl_easy_getinfo(r.curl, CURLINFO_SSL_VERIFYRESULT, &verified);
    curl_easy_cleanup(r.curl);
    if (r.stopped)
        return NX_HTTP_STOPPED;
    if (result != CURLE_OK)
    {
        NxLog_Write(NX_LOG_INFO, "download: %s (curl %d)", error[0] != 0 ? error : curl_easy_strerror(result),
                    (int)result);
        /* (OpenSSL's 9 and 10: not valid yet, expired. The Switch's does not
         * say why.) */
        if (result == CURLE_PEER_FAILED_VERIFICATION
            && NxHttp_BlameClock(ServerTime(url, test, sink), verified == 9 || verified == 10))
        {
            NxLog_Write(NX_LOG_INFO, "download: this device's date or time is wrong");
            return NX_HTTP_DATE;
        }
        return NX_HTTP_CONNECTION;
    }
    return NX_HTTP_DONE;
}

int NxHttp_Get(const char *url, int64_t from, bool test, const NxHttpSink *sink)
{
    int result;

#ifdef __SWITCH__
    if (!NxSockets_Take())
        return NX_HTTP_CONNECTION;
#endif
    curl_global_init(CURL_GLOBAL_DEFAULT);
    result = Perform(url, from, test, sink);
    curl_global_cleanup();
#ifdef __SWITCH__
    NxSockets_Give();
#endif
    return result;
}

#endif
