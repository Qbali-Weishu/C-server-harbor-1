#ifdef __linux__
#include "server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "cmd.h"
#include "connmgr.h"
#include "keyspace.h"
#include "log.h"
#include "proto.h"
#include "util.h"

static volatile sig_atomic_t g_stop;

void server_request_stop(void) { g_stop = 1; }

static int set_nonblock(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int conn_mod_events(kvc_server *srv, kvc_conn *c, uint32_t mask)
{
    if (c->ev_mask == mask) return 0;
    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events = mask;
    ev.data.fd = c->fd;
    if (epoll_ctl(srv->epfd, EPOLL_CTL_MOD, c->fd, &ev) != 0) return -1;
    c->ev_mask = mask;
    return 0;
}

void server_close_conn(kvc_server *srv, kvc_conn *c)
{
    kv_log(KVC_LOG_INFO, "conn", "closed peer=%s fd=%d", c->peer, c->fd);
    connmgr_on_close(srv, c, util_now_ms(), "error");
    epoll_ctl(srv->epfd, EPOLL_CTL_DEL, c->fd, NULL);
    close(c->fd);
    srv->conns[c->fd] = NULL;
    srv->nconns--;
    conn_release(c);
}

static void server_flush_conn(kvc_server *srv, kvc_conn *c)
{
    while (c->out.len - c->out.off > 0) {
        ssize_t n = write(c->fd, c->out.p + c->out.off,
                          c->out.len - c->out.off);
        if (n > 0) { c->out.off += (size_t)n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (n < 0 && errno == EINTR) continue;
        server_close_conn(srv, c);
        return;
    }
    if (c->out.len - c->out.off == 0) {
        buf_reset(&c->out);
        if (c->want_close) { server_close_conn(srv, c); return; }
        conn_mod_events(srv, c, EPOLLIN);
    } else {
        conn_mod_events(srv, c, EPOLLIN | EPOLLOUT);
    }
}

static void conn_process_input(kvc_server *srv, kvc_conn *c)
{
    for (;;) {
        if (c->want_close) break;
        size_t avail = c->in.len - c->in.off;
        char *base = c->in.p + c->in.off;

        if (c->state == CONN_STATE_BODY) {
            size_t need = (size_t)c->body_need + 2;
            if (avail < need) break;
            if (base[c->body_need] != '\r' || base[c->body_need+1] != '\n') {
                kv_log(KVC_LOG_WARN, "conn",
                       "protocol error from %s: malformed value body", c->peer);
                conn_reply(c, "-ERR malformed value body\r\n");
                c->want_close = 1;
                break;
            }
            if (c->body_discard) {
                c->body_discard = 0; c->body_need = 0;
                c->state = CONN_STATE_LINE;
            } else {
                cmd_on_body(srv, c, base, c->body_need);
            }
            c->in.off += need;
            continue;
        }

        char *nl = memchr(base, '\n', avail);
        if (!nl) {
            if (avail > KVC_MAX_LINE) {
                kv_log(KVC_LOG_WARN, "conn",
                       "protocol error from %s: line too long", c->peer);
                conn_reply(c, "-ERR line too long\r\n");
                c->want_close = 1;
            }
            break;
        }
        size_t linelen = (size_t)(nl - base);
        size_t eat = linelen + 1;
        if (linelen > 0 && base[linelen-1] == '\r') linelen--;
        if (linelen > KVC_MAX_LINE) {
            kv_log(KVC_LOG_WARN, "conn",
                   "protocol error from %s: line too long", c->peer);
            conn_reply(c, "-ERR line too long\r\n");
            c->want_close = 1;
            break;
        }
        base[linelen] = '\0';
        c->in.off += eat;

        char *argv[PROTO_MAX_ARGS];
        int argc = proto_split_line(base, argv, PROTO_MAX_ARGS);
        if (argc < 0) { conn_reply(c, "-ERR too many arguments\r\n"); continue; }
        if (argc == 0) continue;

        connmgr_on_command(srv, c, util_now_ms());
        cmd_dispatch(srv, c, argc, argv);
    }
    buf_compact(&c->in);
}

static void conn_on_readable(kvc_server *srv, kvc_conn *c)
{
    size_t inbuf_cap = srv->cfg.max_value_bytes + 2 * KVC_MAX_LINE;
    for (;;) {
        if (buf_reserve(&c->in, 4096) != 0) {
            server_close_conn(srv, c); return;
        }
        ssize_t n = read(c->fd, c->in.p + c->in.len, c->in.cap - c->in.len);
        if (n > 0) {
            c->in.len += (size_t)n;
            if (c->in.len - c->in.off > inbuf_cap) {
                kv_log(KVC_LOG_WARN, "conn",
                       "protocol error from %s: input overflow", c->peer);
                server_close_conn(srv, c); return;
            }
            continue;
        }
        if (n == 0) { server_close_conn(srv, c); return; }
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        if (errno == EINTR) continue;
        server_close_conn(srv, c); return;
    }
    conn_process_input(srv, c);
    server_flush_conn(srv, c);
}

static void server_accept_loop(kvc_server *srv)
{
    for (;;) {
        struct sockaddr_in sa;
        socklen_t salen = sizeof(sa);
        int fd = accept(srv->lfd, (struct sockaddr *)&sa, &salen);
        if (fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            kv_log(KVC_LOG_ERROR, "server", "accept failed: %s", strerror(errno));
            break;
        }
        if (srv->nconns >= srv->cfg.max_conns || fd >= srv->max_fds) {
            kv_log(KVC_LOG_WARN, "server",
                   "rejecting connection fd=%d: limit reached", fd);
            const char msg[] = "-ERR max connections reached\r\n";
            ssize_t wr = write(fd, msg, sizeof(msg)-1); (void)wr;
            close(fd); continue;
        }
        set_nonblock(fd);
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

        char peer[64], ip[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &sa.sin_addr, ip, sizeof(ip));
        snprintf(peer, sizeof(peer), "%s:%d", ip, (int)ntohs(sa.sin_port));

        kvc_conn *c = conn_new(fd, peer);
        if (!c) { close(fd); continue; }
        ratelimit_init(&c->rl, 0.0, 0.0);  /* rate limiting disabled by default */

        struct epoll_event ev;
        memset(&ev, 0, sizeof(ev));
        ev.events = EPOLLIN; ev.data.fd = fd;
        if (epoll_ctl(srv->epfd, EPOLL_CTL_ADD, fd, &ev) != 0) {
            kv_log(KVC_LOG_ERROR, "server", "epoll add failed: %s",
                   strerror(errno));
            close(fd); conn_release(c); continue;
        }
        c->ev_mask = EPOLLIN;
        srv->conns[fd] = c;
        srv->nconns++;
        connmgr_on_accept(srv, c, util_now_ms());
        kv_log(KVC_LOG_INFO, "conn", "accepted peer=%s fd=%d", peer, fd);
    }
}

int server_init(kvc_server *srv, const kvc_config *cfg)
{
    memset(srv, 0, sizeof(*srv));
    srv->cfg = *cfg;
    srv->epfd = -1; srv->lfd = -1;

    if (db_init(&srv->db, cfg->mem_limit_bytes) != 0) {
        kv_log(KVC_LOG_ERROR, "server", "db init failed"); return -1;
    }
    pipeline_init(&srv->pipeline);
    srv->pipeline.last_stats_ms = util_now_ms();

    srv->max_fds = cfg->max_conns + 16;
    srv->conns = calloc((size_t)srv->max_fds, sizeof(kvc_conn *));
    if (!srv->conns) return -1;

    srv->lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (srv->lfd < 0) {
        kv_log(KVC_LOG_ERROR, "server", "socket failed: %s", strerror(errno));
        return -1;
    }
    int one = 1;
    setsockopt(srv->lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)cfg->listen_port);
    if (inet_pton(AF_INET, cfg->listen_host, &sa.sin_addr) != 1) {
        kv_log(KVC_LOG_ERROR, "server", "bad listen_host %s", cfg->listen_host);
        return -1;
    }
    if (bind(srv->lfd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        kv_log(KVC_LOG_ERROR, "server", "bind %s:%d failed: %s",
               cfg->listen_host, cfg->listen_port, strerror(errno));
        return -1;
    }
    if (listen(srv->lfd, 512) != 0) {
        kv_log(KVC_LOG_ERROR, "server", "listen failed: %s", strerror(errno));
        return -1;
    }
    set_nonblock(srv->lfd);

    srv->epfd = epoll_create1(0);
    if (srv->epfd < 0) {
        kv_log(KVC_LOG_ERROR, "server", "epoll_create1 failed: %s",
               strerror(errno));
        return -1;
    }
    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN; ev.data.fd = srv->lfd;
    if (epoll_ctl(srv->epfd, EPOLL_CTL_ADD, srv->lfd, &ev) != 0) {
        kv_log(KVC_LOG_ERROR, "server", "epoll add listen failed: %s",
               strerror(errno));
        return -1;
    }
    srv->start_ms = util_now_ms();
    kv_log(KVC_LOG_INFO, "server", "listening on %s:%d fd=%d",
           cfg->listen_host, cfg->listen_port, srv->lfd);
    return 0;
}

int server_run(kvc_server *srv)
{
    struct epoll_event evs[256];
    while (!g_stop) {
        int n = epoll_wait(srv->epfd, evs, 256, 50);
        if (n < 0) {
            if (errno == EINTR) continue;
            kv_log(KVC_LOG_ERROR, "server", "epoll_wait: %s", strerror(errno));
            return -1;
        }
        for (int i = 0; i < n; i++) {
            int fd = evs[i].data.fd;
            uint32_t events = evs[i].events;
            if (fd == srv->lfd) { server_accept_loop(srv); continue; }
            kvc_conn *c = srv->conns[fd];
            if (!c) continue;
            if (events & (EPOLLHUP | EPOLLERR)) {
                server_close_conn(srv, c); continue;
            }
            if (events & EPOLLIN) conn_on_readable(srv, c);
            c = srv->conns[fd];
            if (c && (events & EPOLLOUT)) server_flush_conn(srv, c);
        }
        pipeline_tick(&srv->pipeline, srv, util_now_ms());
    }
    kv_log(KVC_LOG_INFO, "server", "stop requested, exiting event loop");
    return 0;
}

void server_shutdown(kvc_server *srv)
{
    pipeline_flush_retired(&srv->pipeline, srv);
    for (int fd = 0; fd < srv->max_fds; fd++) {
        if (srv->conns[fd]) {
            close(fd);
            conn_release(srv->conns[fd]);
            srv->conns[fd] = NULL;
        }
    }
    free(srv->conns);
    if (srv->lfd >= 0) close(srv->lfd);
    if (srv->epfd >= 0) close(srv->epfd);
    db_destroy(&srv->db);
}
#endif
