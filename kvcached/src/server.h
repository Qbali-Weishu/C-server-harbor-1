#ifndef KVC_SERVER_H
#define KVC_SERVER_H

#include <stdint.h>

#include "config.h"
#include "conn.h"
#include "connmgr.h"
#include "db.h"
#include "keyspace.h"
#include "pipeline.h"

typedef struct kvc_server {
    kvc_config cfg;
    kv_db db;

#ifdef __linux__
    int epfd;
#else
    int kq;
#endif
    int lfd;

    kvc_conn **conns;
    int max_fds;
    int nconns;

    int64_t start_ms;

    kvc_pipeline pipeline;
    kvc_connmgr_stats connmgr_stats;
    kv_ns_stats ns_stats[3];
} kvc_server;

int  server_init(kvc_server *srv, const kvc_config *cfg);
int  server_run(kvc_server *srv);
void server_shutdown(kvc_server *srv);
void server_close_conn(kvc_server *srv, kvc_conn *c);
void server_request_stop(void);

#endif
