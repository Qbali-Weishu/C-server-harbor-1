#ifndef KVC_CONN_H
#define KVC_CONN_H

#include <stdint.h>
#include <stddef.h>

#include "ratelimit.h"

#define KVC_MAX_LINE 4096

typedef struct kvc_buf {
    char  *p;
    size_t len;
    size_t off;
    size_t cap;
} kvc_buf;

int  buf_reserve(kvc_buf *b, size_t extra);
int  buf_append(kvc_buf *b, const void *data, size_t n);
void buf_compact(kvc_buf *b);
void buf_reset(kvc_buf *b);
void buf_release(kvc_buf *b);

enum {
    CONN_STATE_LINE = 0,
    CONN_STATE_BODY = 1
};

typedef struct kvc_conn {
    int fd;
    int state;
    int want_close;
    uint32_t ev_mask;
    char peer[64];

    kvc_buf in;
    kvc_buf out;

    /* pending SET */
    char    *pend_key;
    uint32_t pend_klen;
    int64_t  pend_ttl_sec;
    uint32_t body_need;
    int      body_discard;

    /* lifecycle tracking (used by connmgr) */
    int64_t  last_active_ms;
    uint64_t request_count;

    /* per-connection rate limiter */
    kvc_ratelimit rl;
} kvc_conn;

kvc_conn *conn_new(int fd, const char *peer);
void      conn_release(kvc_conn *c);

int conn_reply(kvc_conn *c, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
int conn_reply_raw(kvc_conn *c, const void *data, size_t n);

#endif
