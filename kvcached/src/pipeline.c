#include "pipeline.h"

#include <string.h>

#include "connmgr.h"
#include "db.h"
#include "entry.h"
#include "expire.h"
#include "log.h"
#include "server.h"
#include "util.h"

/* ------------------------------------------------------------------ */
/* Step 1: connection audit                                             */
/* ------------------------------------------------------------------ */

static void step_conn_audit(kvc_pipeline *p, kvc_server *srv, int64_t now)
{
    int closed = connmgr_audit(srv, now);
    if (closed > 0) {
        kv_log(KVC_LOG_DEBUG, "pipeline", "audit closed %d idle conns", closed);
        p->n_conns_closed += (uint64_t)closed;
    }
}

/* ------------------------------------------------------------------ */
/* Step 2: rate-limit counter roll                                      */
/* ------------------------------------------------------------------ */

static void step_ratelimit_reset(kvc_pipeline *p, kvc_server *srv, int64_t now)
{
    (void)p; (void)srv; (void)now;
    /* Per-connection rate-limit windows are reset on the connection's own
     * timer; this step exists so future per-IP global throttling can be
     * wired in without touching the event loop. */
}

/* ------------------------------------------------------------------ */
/* Step 3: deferred reclamation                                        */
/* ------------------------------------------------------------------ */

static void step_reclaim(kvc_pipeline *p, kvc_server *srv, int64_t now)
{
    (void)now;

    kv_db *db = &srv->db;
    kv_entry *e = db->retired;
    if (!e)
        return;

    int n = 0;
    db->retired = NULL;
    while (e) {
        kv_entry *next = e->hnext;
        /* physical release of entries that were logically deleted earlier
         * in this tick or in previous ticks */
        entry_free(&db->mem, e);
        e = next;
        n++;
    }
    p->n_entries_reclaimed += (uint64_t)n;
    kv_log(KVC_LOG_DEBUG, "pipeline", "reclaimed %d deferred entries", n);
}

/* ------------------------------------------------------------------ */
/* Step 4: incremental TTL sweep                                       */
/* ------------------------------------------------------------------ */

static void step_expire_cycle(kvc_pipeline *p, kvc_server *srv, int64_t now)
{
    int removed = expire_cycle(&srv->db, now, srv->cfg.expire_cycle_buckets);
    if (removed > 0) {
        p->n_entries_expired += (uint64_t)removed;
        kv_log(KVC_LOG_DEBUG, "expire", "cycle removed %d entries", removed);
    }
}

/* ------------------------------------------------------------------ */
/* Step 5: periodic stats log                                          */
/* ------------------------------------------------------------------ */

static void step_stats_flush(kvc_pipeline *p, kvc_server *srv, int64_t now)
{
    (void)p;
    if (now - p->last_stats_ms < srv->cfg.stats_log_ms)
        return;
    p->last_stats_ms = now;

    kv_db *db = &srv->db;
    kv_log(KVC_LOG_INFO, "stats",
           "items=%u used_memory=%zu mem_limit=%zu evictions=%llu "
           "expired_lazy=%llu expired_cycle=%llu hits=%llu misses=%llu "
           "sets=%llu dels=%llu conns=%d uptime_ms=%lld",
           db->dict.count, mem_acct_used(&db->mem), db->mem.limit,
           (unsigned long long)db->stats.evictions,
           (unsigned long long)db->stats.expired_lazy,
           (unsigned long long)db->stats.expired_cycle,
           (unsigned long long)db->stats.hits,
           (unsigned long long)db->stats.misses,
           (unsigned long long)db->stats.sets,
           (unsigned long long)db->stats.dels,
           srv->nconns,
           (long long)(util_now_ms() - srv->start_ms));
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */

void pipeline_init(kvc_pipeline *p)
{
    memset(p, 0, sizeof(*p));
}

void pipeline_tick(kvc_pipeline *p, kvc_server *srv, int64_t now)
{
    p->tick_count++;

    step_conn_audit(p, srv, now);
    step_ratelimit_reset(p, srv, now);
    step_reclaim(p, srv, now);

    if (now - p->last_expire_ms >= srv->cfg.expire_cycle_ms) {
        p->last_expire_ms = now;
        step_expire_cycle(p, srv, now);
    }

    step_stats_flush(p, srv, now);
}

void pipeline_flush_retired(kvc_pipeline *p, kvc_server *srv)
{
    kv_db *db = &srv->db;
    kv_entry *e = db->retired;
    db->retired = NULL;
    int n = 0;
    while (e) {
        kv_entry *next = e->hnext;
        entry_free(&db->mem, e);
        e = next;
        n++;
    }
    p->n_entries_reclaimed += (uint64_t)n;
}
