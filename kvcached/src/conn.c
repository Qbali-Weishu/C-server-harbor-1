#include "conn.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int buf_reserve(kvc_buf *b, size_t extra)
{
    if (b->cap - b->len >= extra)
        return 0;
    size_t ncap = b->cap ? b->cap : 4096;
    while (ncap - b->len < extra)
        ncap <<= 1;
    char *np = realloc(b->p, ncap);
    if (!np)
        return -1;
    b->p = np;
    b->cap = ncap;
    return 0;
}

int buf_append(kvc_buf *b, const void *data, size_t n)
{
    if (buf_reserve(b, n) != 0)
        return -1;
    memcpy(b->p + b->len, data, n);
    b->len += n;
    return 0;
}

void buf_compact(kvc_buf *b)
{
    if (b->off == 0)
        return;
    size_t rem = b->len - b->off;
    if (rem > 0)
        memmove(b->p, b->p + b->off, rem);
    b->len = rem;
    b->off = 0;
}

void buf_reset(kvc_buf *b)
{
    b->len = 0;
    b->off = 0;
}

void buf_release(kvc_buf *b)
{
    free(b->p);
    memset(b, 0, sizeof(*b));
}

kvc_conn *conn_new(int fd, const char *peer)
{
    kvc_conn *c = calloc(1, sizeof(kvc_conn));
    if (!c)
        return NULL;
    c->fd = fd;
    c->state = CONN_STATE_LINE;
    snprintf(c->peer, sizeof(c->peer), "%s", peer);
    return c;
}

void conn_release(kvc_conn *c)
{
    buf_release(&c->in);
    buf_release(&c->out);
    free(c->pend_key);
    free(c);
}

int conn_reply(kvc_conn *c, const char *fmt, ...)
{
    char tmp[512];
    va_list ap;

    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);

    if (n < 0)
        return -1;
    if ((size_t)n >= sizeof(tmp))
        n = sizeof(tmp) - 1;
    return buf_append(&c->out, tmp, (size_t)n);
}

int conn_reply_raw(kvc_conn *c, const void *data, size_t n)
{
    return buf_append(&c->out, data, n);
}
