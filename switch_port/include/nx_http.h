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
};

/* https only, unless `test`. */
int NxHttp_Get(const char *url, int64_t from, bool test, const NxHttpSink *sink);

#endif
