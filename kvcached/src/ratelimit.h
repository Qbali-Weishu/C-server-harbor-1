#ifndef KVC_RATELIMIT_H
#define KVC_RATELIMIT_H

#include <stdint.h>

/* Token-bucket rate limiter, one instance per connection.  Refills at
 * `rate` tokens per second, capped at `burst`.  A command consumes one
 * token; when the bucket is empty the command is rejected with -ERR. */
typedef struct kvc_ratelimit {
    double tokens;
    double rate;       /* tokens per second, 0 disables limiting */
    double burst;      /* bucket capacity */
    int64_t last_ms;
} kvc_ratelimit;

void ratelimit_init(kvc_ratelimit *rl, double rate, double burst);

/* Returns 1 if a token was available (and consumed), 0 if throttled. */
int  ratelimit_allow(kvc_ratelimit *rl, int64_t now);

/* Current token count (for diagnostics). */
double ratelimit_tokens(const kvc_ratelimit *rl, int64_t now);

#endif
