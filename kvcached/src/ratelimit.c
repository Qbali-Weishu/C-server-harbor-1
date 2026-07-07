#include "ratelimit.h"

#include <stddef.h>

void ratelimit_init(kvc_ratelimit *rl, double rate, double burst)
{
    rl->rate = rate;
    rl->burst = burst;
    rl->tokens = burst;
    rl->last_ms = 0;
}

static void refill(kvc_ratelimit *rl, int64_t now)
{
    if (rl->last_ms == 0) {
        rl->last_ms = now;
        return;
    }
    int64_t elapsed = now - rl->last_ms;
    if (elapsed <= 0)
        return;
    rl->tokens += (double)elapsed / 1000.0 * rl->rate;
    if (rl->tokens > rl->burst)
        rl->tokens = rl->burst;
    rl->last_ms = now;
}

int ratelimit_allow(kvc_ratelimit *rl, int64_t now)
{
    if (rl->rate <= 0.0)
        return 1;   /* disabled */
    refill(rl, now);
    if (rl->tokens >= 1.0) {
        rl->tokens -= 1.0;
        return 1;
    }
    return 0;
}

double ratelimit_tokens(const kvc_ratelimit *rl, int64_t now)
{
    kvc_ratelimit tmp = *rl;
    refill(&tmp, now);
    return tmp.tokens;
}
