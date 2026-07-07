#ifndef KVC_CONNMGR_H
#define KVC_CONNMGR_H

#include <stdint.h>

struct kvc_server;
struct kvc_conn;

/* Connection manager — owns lifecycle policies for client connections.
 * Tracks per-connection idle time and request throughput to support
 * automatic closure of stale or over-quota connections. */
typedef struct kvc_connmgr_stats {
    uint64_t total_accepted;
    uint64_t total_closed_idle;
    uint64_t total_closed_error;
    uint64_t total_closed_quit;
    uint64_t peak_concurrent;
} kvc_connmgr_stats;

void connmgr_on_accept(struct kvc_server *srv, struct kvc_conn *c,
                       int64_t now);
void connmgr_on_close(struct kvc_server *srv, struct kvc_conn *c,
                      int64_t now, const char *reason);
void connmgr_on_command(struct kvc_server *srv, struct kvc_conn *c,
                        int64_t now);

/* Close connections that have been idle longer than idle_timeout_ms or
 * that have exceeded the per-connection request budget.
 * Returns the number closed. */
int  connmgr_audit(struct kvc_server *srv, int64_t now);

void connmgr_get_stats(const struct kvc_server *srv,
                       kvc_connmgr_stats *out);

#endif
