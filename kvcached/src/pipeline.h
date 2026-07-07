#ifndef KVC_PIPELINE_H
#define KVC_PIPELINE_H

#include <stdint.h>

struct kvc_server;

/* Maintenance pipeline — executed once per event-loop tick.
 *
 * Steps (in order):
 *   1. connection audit   — close idle/over-quota connections
 *   2. rate-limit reset   — roll per-connection request counters
 *   3. deferred reclaim   — release entries parked for deferred reclamation
 *   4. expire cycle       — background TTL sweep (incremental)
 *   5. stats flush        — emit periodic stats log
 */
typedef struct kvc_pipeline {
    int64_t last_audit_ms;
    int64_t last_ratelimit_ms;
    int64_t last_expire_ms;
    int64_t last_stats_ms;
    uint64_t tick_count;
    /* per-step counters for diagnostics */
    uint64_t n_conns_closed;
    uint64_t n_entries_reclaimed;
    uint64_t n_entries_expired;
} kvc_pipeline;

void pipeline_init(kvc_pipeline *p);

/* Run one maintenance tick.  Called from the event loop after all I/O
 * events for the tick have been processed. */
void pipeline_tick(kvc_pipeline *p, struct kvc_server *srv, int64_t now);

/* Drain the deferred-reclamation list immediately (used on shutdown). */
void pipeline_flush_retired(kvc_pipeline *p, struct kvc_server *srv);

#endif
