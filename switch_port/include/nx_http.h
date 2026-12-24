/*
 * A file read over HTTPS, from any place in it: libcurl (src/nx_http.c, Linux
 * and Switch), WinHTTP (src/nx_http_win.c) or Android's own (android_port).
 * Called on a thread of its own: it returns when all has come or it ends for
 * some other reason.
 */
#ifndef NX_HTTP_H
#define NX_HTTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

typedef struct
{
    /* The answer, before its data: the place in the file of the first byte to
     * come, the size of the whole file (-1: not said). False: stop. */
    bool (*head)(void *context, int status, int64_t from, int64_t size);
    bool (*data)(void *context, const void *bytes, size_t count);
    /* Asked every second or so while waiting. */
    bool (*going)(void *context);
    void *context;
} NxHttpSink;

enum
{
    NX_HTTP_DONE,       /* the server has no more to send */
    NX_HTTP_STOPPED,    /* by the sink */
    NX_HTTP_CONNECTION, /* no connection, or lost half way (the log says what) */
    NX_HTTP_DATE,       /* refused because this device's date or time is wrong */
};

/*
 * A certificate was refused: is it this device's clock? `server` is the time
 * that the same host says over plain HTTP (no certificate needed; -1: it did
 * not say), and `dateRefusal` what the system says of the certificate, where
 * it says. The server's time is believed first, so that an expired certificate
 * of the server's own is not blamed on the player; it is only asked to choose
 * the words, and nothing is taken from it.
 */
static inline bool NxHttp_BlameClock(int64_t server, bool dateRefusal)
{
    /* No device has an earlier date but by mistake: 2026-12-01. */
    const int64_t since = 1796083200, off = 12 * 3600;
    int64_t now = (int64_t)time(NULL);

    if (server > 0)
        return llabs(server - now) > off;
    return dateRefusal || now < since;
}

/* https only, unless `test`. */
int NxHttp_Get(const char *url, int64_t from, bool test, const NxHttpSink *sink);

#endif
