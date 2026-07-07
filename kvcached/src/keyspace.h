#ifndef KVC_KEYSPACE_H
#define KVC_KEYSPACE_H

#include <stdint.h>
#include <stddef.h>

/* Keyspace utilities — prefix parsing, key validation, and namespace
 * accounting.  kvcached recognises two implicit namespaces by key prefix:
 *   sess:  session tickets    (written by auth path, TTL-bound)
 *   rl:    rate-limit counters (written by middleware, short TTL)
 * All other keys fall into the "generic" namespace.
 */

typedef enum {
    KV_NS_GENERIC = 0,
    KV_NS_SESSION = 1,
    KV_NS_RATELIMIT = 2
} kv_namespace;

typedef struct kv_ns_stats {
    uint64_t hits;
    uint64_t misses;
    uint64_t sets;
    uint64_t dels;
    uint64_t evictions;
    uint64_t expired;
} kv_ns_stats;

/* Returns the namespace for a key (never fails). */
kv_namespace keyspace_classify(const char *key, uint32_t klen);

/* Validates key bytes.  Returns 0 if key is acceptable, -1 on violation
 * (embedded NUL, forbidden prefix, length == 0). */
int keyspace_validate(const char *key, uint32_t klen, size_t max_klen);

/* Namespace-level statistics.  Updated by db_lookup / cmd layer. */
void keyspace_stats_hit(kv_ns_stats stats[3], kv_namespace ns);
void keyspace_stats_miss(kv_ns_stats stats[3], kv_namespace ns);
void keyspace_stats_set(kv_ns_stats stats[3], kv_namespace ns);
void keyspace_stats_del(kv_ns_stats stats[3], kv_namespace ns);
void keyspace_stats_evict(kv_ns_stats stats[3], kv_namespace ns);
void keyspace_stats_expire(kv_ns_stats stats[3], kv_namespace ns);

/* Formats namespace stats as multi-line key=value (appended to buf).
 * Returns the number of bytes written (not including NUL). */
int  keyspace_format_stats(const kv_ns_stats stats[3],
                           char *buf, int buflen);

#endif
