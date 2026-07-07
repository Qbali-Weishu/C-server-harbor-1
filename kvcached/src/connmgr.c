#include "connmgr.h"

#include <string.h>

#include "conn.h"
#include "log.h"
#include "server.h"

#define CONN_IDLE_TIMEOUT_MS  300000   /* 5 minutes */
#define CONN_MAX_REQUESTS     0        /* 0 = unlimited */

void connmgr_on_accept(kvc_server *srv, kvc_conn *c, int64_t now)
{
    c->last_active_ms = now;
    c->request_count  = 0;
    srv->connmgr_stats.total_accepted++;
    if ((uint64_t)srv->nconns > srv->connmgr_stats.peak_concurrent)
        srv->connmgr_stats.peak_concurrent = (uint64_t)srv->nconns;
}

void connmgr_on_close(kvc_server *srv, kvc_conn *c, int64_t now,
                      const char *reason)
{
    (void)c; (void)now;
    if (strcmp(reason, "quit") == 0)
        srv->connmgr_stats.total_closed_quit++;
    else if (strcmp(reason, "idle") == 0)
        srv->connmgr_stats.total_closed_idle++;
    else
        srv->connmgr_stats.total_closed_error++;
}

void connmgr_on_command(kvc_server *srv, kvc_conn *c, int64_t now)
{
    (void)srv;
    c->last_active_ms = now;
    c->request_count++;
}

int connmgr_audit(kvc_server *srv, int64_t now)
{
    int closed = 0;
    for (int fd = 0; fd < srv->max_fds; fd++) {
        kvc_conn *c = srv->conns[fd];
        if (!c)
            continue;
        int64_t idle = now - c->last_active_ms;
        if (idle > CONN_IDLE_TIMEOUT_MS) {
            kv_log(KVC_LOG_INFO, "connmgr",
                   "closing idle connection fd=%d peer=%s idle=%lldms",
                   fd, c->peer, (long long)idle);
            server_close_conn(srv, c);
            closed++;
        }
    }
    return closed;
}

void connmgr_get_stats(const kvc_server *srv, kvc_connmgr_stats *out)
{
    *out = srv->connmgr_stats;
}
