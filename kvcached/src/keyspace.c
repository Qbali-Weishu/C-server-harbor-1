#include "keyspace.h"

#include <stdio.h>
#include <string.h>

static int has_prefix(const char *key, uint32_t klen, const char *pfx)
{
    size_t n = strlen(pfx);
    return klen >= n && memcmp(key, pfx, n) == 0;
}

kv_namespace keyspace_classify(const char *key, uint32_t klen)
{
    if (has_prefix(key, klen, "sess:"))
        return KV_NS_SESSION;
    if (has_prefix(key, klen, "rl:"))
        return KV_NS_RATELIMIT;
    return KV_NS_GENERIC;
}

int keyspace_validate(const char *key, uint32_t klen, size_t max_klen)
{
    if (klen == 0 || klen > max_klen)
        return -1;
    for (uint32_t i = 0; i < klen; i++) {
        unsigned char ch = (unsigned char)key[i];
        if (ch == '\0' || ch == ' ' || ch == '\r' || ch == '\n')
            return -1;
    }
    return 0;
}

void keyspace_stats_hit(kv_ns_stats stats[3], kv_namespace ns)
{
    stats[ns].hits++;
}

void keyspace_stats_miss(kv_ns_stats stats[3], kv_namespace ns)
{
    stats[ns].misses++;
}

void keyspace_stats_set(kv_ns_stats stats[3], kv_namespace ns)
{
    stats[ns].sets++;
}

void keyspace_stats_del(kv_ns_stats stats[3], kv_namespace ns)
{
    stats[ns].dels++;
}

void keyspace_stats_evict(kv_ns_stats stats[3], kv_namespace ns)
{
    stats[ns].evictions++;
}

void keyspace_stats_expire(kv_ns_stats stats[3], kv_namespace ns)
{
    stats[ns].expired++;
}

int keyspace_format_stats(const kv_ns_stats stats[3], char *buf, int buflen)
{
    static const char *names[3] = { "generic", "session", "ratelimit" };
    int off = 0;
    for (int i = 0; i < 3; i++) {
        int n = snprintf(buf + off, (size_t)(buflen - off),
                         "ns_%s_hits %llu\r\nns_%s_misses %llu\r\n"
                         "ns_%s_sets %llu\r\nns_%s_dels %llu\r\n",
                         names[i], (unsigned long long)stats[i].hits,
                         names[i], (unsigned long long)stats[i].misses,
                         names[i], (unsigned long long)stats[i].sets,
                         names[i], (unsigned long long)stats[i].dels);
        if (n < 0 || n >= buflen - off)
            break;
        off += n;
    }
    return off;
}
