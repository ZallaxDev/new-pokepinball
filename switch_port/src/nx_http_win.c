/*
 * HTTPS on Windows by WinHTTP: the system's own TLS and certificates, nothing
 * to carry. The same behaviour as nx_http.c's libcurl: redirections followed
 * (never from https to http), half a minute without data is a lost
 * connection, and the sink asked every quarter of a second whether to go on.
 * WinHTTP runs asynchronously for that: each step is waited for here, and
 * stopping closes the request, which a step waited for synchronously would
 * not notice until its time ran out.
 */
#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "nx_http.h"
#include "nx_platform.h"

/* Shared with WinHTTP's own threads: on the heap, and freed only once WinHTTP
 * says the request is closed. */
typedef struct
{
    HANDLE step;   /* a step has ended (auto-reset) */
    HANDLE closed; /* the request's handle is gone: nothing more will come */
    volatile LONG error;
    volatile LONG got;  /* bytes read by the last step */
    volatile LONG done; /* the status that ended it */
    volatile LONG distrust; /* why a certificate was refused (flags) */
    char buffer[64 * 1024];
} Shared;

typedef struct
{
    const NxHttpSink *sink;
    HINTERNET request;
    Shared *shared;
    bool stopped;
} Request;

static void CALLBACK OnStatus(HINTERNET handle, DWORD_PTR context, DWORD status, void *info, DWORD length)
{
    Shared *s = (Shared *)context;

    (void)handle;
    if (s == NULL)
        return;
    switch (status)
    {
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
        InterlockedExchange(&s->got, (LONG)length);
        InterlockedExchange(&s->done, (LONG)status);
        SetEvent(s->step);
        break;
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
        InterlockedExchange(&s->done, (LONG)status);
        SetEvent(s->step);
        break;
    case WINHTTP_CALLBACK_STATUS_SECURE_FAILURE: /* (why; the error comes after) */
        InterlockedExchange(&s->distrust, (LONG) * (DWORD *)info);
        break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        InterlockedExchange(&s->error, (LONG)((WINHTTP_ASYNC_RESULT *)info)->dwError);
        if (s->error == 0)
            InterlockedExchange(&s->error, -1);
        SetEvent(s->step);
        break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
        SetEvent(s->closed);
        break;
    default:
        break;
    }
}

/* Until the step started ends with the status it should: false if it
 * failed or the sink said stop. */
static bool Wait(Request *r, const char *what, DWORD expected)
{
    while (WaitForSingleObject(r->shared->step, 250) == WAIT_TIMEOUT)
    {
        if (!r->sink->going(r->sink->context))
        {
            r->stopped = true;
            return false;
        }
    }
    if (r->shared->error != 0)
    {
        NxLog_Write(NX_LOG_INFO, "download: %s failed (WinHTTP %ld)", what, (long)r->shared->error);
        return false;
    }
    if ((DWORD)r->shared->done != expected)
    {
        NxLog_Write(NX_LOG_INFO, "download: %s ended out of turn (%lx)", what, (unsigned long)r->shared->done);
        return false;
    }
    return true;
}

static int Failed(const char *what)
{
    NxLog_Write(NX_LOG_INFO, "download: %s failed (WinHTTP %lu)", what, (unsigned long)GetLastError());
    return NX_HTTP_CONNECTION;
}

/* The answer's status and, from its headers, where its data starts and the
 * whole file's size. */
static bool Head(HINTERNET request, int *status, int64_t *from, int64_t *size)
{
    DWORD value = 0, length = sizeof(value);
    wchar_t text[128];

    *from = 0, *size = -1;
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                             &value, &length, WINHTTP_NO_HEADER_INDEX))
        return false;
    *status = (int)value;
    length = sizeof(text);
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, text, &length,
                            WINHTTP_NO_HEADER_INDEX))
        *size = _wcstoi64(text, NULL, 10);
    length = sizeof(text);
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX, text, &length,
                            WINHTTP_NO_HEADER_INDEX))
    {
        long long a, b, whole;

        if (swscanf(text, L"bytes %lld-%lld/%lld", &a, &b, &whole) == 3)
            *from = a, *size = whole;
    }
    return true;
}

static int Transfer(Request *r, int64_t from)
{
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    wchar_t range[48];
    int status;
    int64_t start, size;

    if (!WinHttpSetOption(r->request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect)))
        Failed("redirect policy");
    if (from > 0)
    {
        swprintf(range, sizeof(range) / sizeof(range[0]), L"Range: bytes=%lld-", (long long)from);
        if (!WinHttpAddRequestHeaders(r->request, range, (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD))
            return Failed("range");
    }
    if (!WinHttpSendRequest(r->request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                            (DWORD_PTR)r->shared))
        return Failed("request");
    if (!Wait(r, "request", WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE))
        return NX_HTTP_CONNECTION;
    if (!WinHttpReceiveResponse(r->request, NULL))
        return Failed("answer");
    if (!Wait(r, "answer", WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE))
        return NX_HTTP_CONNECTION;
    if (!Head(r->request, &status, &start, &size))
        return Failed("status");
    if (!r->sink->head(r->sink->context, status, status == 206 ? start : 0, size))
        return NX_HTTP_STOPPED;
    for (;;)
    {
        if (!WinHttpReadData(r->request, r->shared->buffer, sizeof(r->shared->buffer), NULL))
            return Failed("reading");
        if (!Wait(r, "reading", WINHTTP_CALLBACK_STATUS_READ_COMPLETE))
            return NX_HTTP_CONNECTION;
        if (r->shared->got == 0)
            return NX_HTTP_DONE;
        if (!r->sink->data(r->sink->context, r->shared->buffer, (size_t)r->shared->got))
            return NX_HTTP_STOPPED;
    }
}

/* A certificate refused, rather than any other way of failing. (The last is
 * all that Wine says.) */
static bool Refused(LONG error)
{
    switch ((DWORD)error)
    {
    case ERROR_WINHTTP_SECURE_FAILURE:
    case ERROR_WINHTTP_SECURE_INVALID_CA:
    case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
    case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID:
    case ERROR_WINHTTP_SECURE_INVALID_CERT:
    case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
        return true;
    default:
        return false;
    }
}

/* The Date of the same host's answer over plain HTTP, -1 if there is none. */
static int64_t ServerTime(HINTERNET session, const wchar_t *host, INTERNET_PORT port)
{
    HINTERNET connection = WinHttpConnect(session, host, port, 0), request = NULL;
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    SYSTEMTIME date;
    FILETIME file;
    DWORD length = sizeof(date);
    int64_t said = -1;

    if (connection != NULL)
        request = WinHttpOpenRequest(connection, L"HEAD", L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    if (request != NULL)
    {
        WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
        if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
            && WinHttpReceiveResponse(request, NULL)
            && WinHttpQueryHeaders(request, WINHTTP_QUERY_DATE | WINHTTP_QUERY_FLAG_SYSTEMTIME,
                                   WINHTTP_HEADER_NAME_BY_INDEX, &date, &length, WINHTTP_NO_HEADER_INDEX)
            && SystemTimeToFileTime(&date, &file))
            said = (int64_t)((((uint64_t)file.dwHighDateTime << 32) | file.dwLowDateTime) / 10000000 - 11644473600ULL);
        WinHttpCloseHandle(request);
    }
    if (connection != NULL)
        WinHttpCloseHandle(connection);
    return said;
}

int NxHttp_Get(const char *url, int64_t from, bool test, const NxHttpSink *sink)
{
    Request r = {.sink = sink};
    wchar_t wide[1024], host[256], path[1024], query[1024];
    URL_COMPONENTS parts = {.dwStructSize = sizeof(parts)};
    HINTERNET session = NULL, connection = NULL;
    int result = NX_HTTP_CONNECTION;
    bool hooked = false, refused = false;
    LONG distrust = 0;

    if (MultiByteToWideChar(CP_UTF8, 0, url, -1, wide, sizeof(wide) / sizeof(wide[0])) == 0)
        return NX_HTTP_CONNECTION;
    parts.lpszHostName = host, parts.dwHostNameLength = sizeof(host) / sizeof(host[0]);
    parts.lpszUrlPath = path, parts.dwUrlPathLength = sizeof(path) / sizeof(path[0]);
    parts.lpszExtraInfo = query, parts.dwExtraInfoLength = sizeof(query) / sizeof(query[0]);
    if (!WinHttpCrackUrl(wide, 0, 0, &parts))
        return Failed("the address");
    /* The query goes with the path ("?..."; a "#..." stays here). */
    if (query[0] == L'?')
    {
        wchar_t *mark = wcschr(query, L'#');

        if (mark != NULL)
            *mark = 0;
        if (wcslen(path) + wcslen(query) >= sizeof(path) / sizeof(path[0]))
            return NX_HTTP_CONNECTION;
        wcscat(path, query);
    }
    if (parts.nScheme != INTERNET_SCHEME_HTTPS && !(test && parts.nScheme == INTERNET_SCHEME_HTTP))
    {
        NxLog_Write(NX_LOG_INFO, "download: only https");
        return NX_HTTP_CONNECTION;
    }
    session = WinHttpOpen(L"models-download/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (session == NULL) /* (before Windows 8.1) */
        session = WinHttpOpen(L"models-download/1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (session == NULL)
        return Failed("session");
    /* Name, connection: 20 s, as curl's; nothing sent or come for 30 s: lost. */
    WinHttpSetTimeouts(session, 20000, 20000, 30000, 30000);
    r.shared = calloc(1, sizeof(*r.shared));
    if (r.shared != NULL)
    {
        r.shared->step = CreateEventA(NULL, FALSE, FALSE, NULL);
        r.shared->closed = CreateEventA(NULL, TRUE, FALSE, NULL);
    }
    if (r.shared != NULL && r.shared->step != NULL && r.shared->closed != NULL)
        connection = WinHttpConnect(session, host, parts.nPort, 0);
    if (connection != NULL)
        r.request = WinHttpOpenRequest(connection, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (r.request != NULL)
    {
        /* (Every callback of the request has it, its closing's too.) */
        DWORD_PTR context = (DWORD_PTR)r.shared;

        WinHttpSetOption(r.request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context));
    }
    if (r.request != NULL)
        hooked = WinHttpSetStatusCallback(r.request, OnStatus,
                                          WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES
                                              | WINHTTP_CALLBACK_FLAG_SECURE_FAILURE, 0)
                 != WINHTTP_INVALID_STATUS_CALLBACK;
    if (hooked)
    {
        result = Transfer(&r, from);
        refused = result == NX_HTTP_CONNECTION && Refused(r.shared->error);
        distrust = r.shared->distrust;
    }
    else
        Failed("connection");
    if (r.request != NULL)
    {
        WinHttpCloseHandle(r.request);
        /* Its last word, before what it may still write to is freed (no
         * word without the callback: then nothing writes to it). */
        if (hooked && WaitForSingleObject(r.shared->closed, 10000) != WAIT_OBJECT_0)
            r.shared = NULL; /* (left, rather than freed under it) */
    }
    if (r.shared != NULL)
    {
        if (r.shared->step != NULL)
            CloseHandle(r.shared->step);
        if (r.shared->closed != NULL)
            CloseHandle(r.shared->closed);
        free(r.shared);
    }
    if (connection != NULL)
        WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    if (refused && !r.stopped && sink->going(sink->context))
    {
        /* (A session of its own, waited for here. Nothing stops it half
         * way, so it is not given long.) */
        session = WinHttpOpen(L"models-download/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
        if (session == NULL)
            session = WinHttpOpen(L"models-download/1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
        if (session != NULL)
        {
            WinHttpSetTimeouts(session, 3000, 3000, 3000, 3000);
            /* (The host's usual port; a test's server answers both on one.) */
            if (NxHttp_BlameClock(ServerTime(session, host, test ? parts.nPort : INTERNET_DEFAULT_HTTP_PORT),
                                  distrust == WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID))
            {
                NxLog_Write(NX_LOG_INFO, "download: this device's date or time is wrong");
                result = NX_HTTP_DATE;
            }
            WinHttpCloseHandle(session);
        }
    }
    return r.stopped ? NX_HTTP_STOPPED : result;
}

#endif
