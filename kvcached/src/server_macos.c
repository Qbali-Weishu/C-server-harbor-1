#ifdef __APPLE__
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
#include <sys/event.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "cmd.h"
#include "connmgr.h"
#include "keyspace.h"
#include "log.h"
#include "proto.h"
#include "util.h"

static volatile sig_atomic_t g_stop;
void server_request_stop(void) { g_stop = 1; }

static int set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

#define EPOLLIN  (1 << 0)
#define EPOLLOUT (1 << 1)

static int conn_mod_events(kvc_server *srv, kvc_conn *c, uint32_t mask) {
    if (c->ev_mask == mask) return 0;
    struct kevent kev[2];
    int n = 0;
    if ((mask & EPOLLIN) != (c->ev_mask & EPOLLIN)) {
        EV_SET(&kev[n++], c->fd, EVFILT_READ, (mask & EPOLLIN) ? EV_ADD : EV_DELETE, 0, 0, c);
    }
    if ((mask & EPOLLOUT) != (c->ev_mask & EPOLLOUT)) {
        EV_SET(&kev[n++], c->fd, EVFILT_WRITE, (mask & EPOLLOUT) ? EV_ADD : EV_DELETE, 0, 0, c);
    }
    if (n > 0 && kevent(srv->kq, kev, n, NULL, 0, NULL) < 0) return -1;
    c->ev_mask = mask;
    return 0;
}

void server_close_conn(kvc_server *srv, kvc_conn *c) {
    kv_log(KVC_LOG_INFO, "conn", "closed peer=%s fd=%d", c->peer, c->fd);
    connmgr_on_close(srv, c, util_now_ms(), "error");
    struct kevent kev[2];
    EV_SET(&kev[0], c->fd, EVFILT_READ, EV_DELETE, 0, 0, NULL);
    EV_SET(&kev[1], c->fd, EVFILT_WRITE, EV_DELETE, 0, 0, NULL);
    kevent(srv->kq, kev, 2, NULL, 0, NULL);
    close(c->fd);
    srv->conns[c->fd] = NULL;
    srv->nconns--;
    conn_release(c);
}

static void server_flush_conn(kvc_server *srv, kvc_conn *c) {
    while (c->out.len - c->out.off > 0) {
        ssize_t n = write(c->fd, c->out.p + c->out.off, c->out.len - c->out.off);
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

static void conn_process_input(kvc_server *srv, kvc_conn *c) {
    for (;;) {
        if (c->want_close) break;
        ssize_t n = read(c->fd, c->in.p + c->in.len, c->in.cap - c->in.len);
        if (n > 0) { c->in.len += (size_t)n; } 
        else if (n == 0) { server_close_conn(srv, c); return; }
        else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        else if (errno == EINTR) continue;
        else { server_close_conn(srv, c); return; }
        
        for (;;) {
            size_t used = 0;
            int ok = proto_parse(&c->in, &c->req, &used);
            if (ok < 0) { server_close_conn(srv, c); return; }
            if (ok == 0) break;
            c->in.off += used;
            cmd_exec(srv, c, &c->req, util_now_ms());
            if (c->want_close) break;
        }
        if (c->in.off > 0) {
            memmove(c->in.p, c->in.p + c->in.off, c->in.len - c->in.off);
            c->in.len -= c->in.off;
            c->in.off = 0;
        }
        if (c->in.len == c->in.cap) {
            if (c->in.cap >= 16 * 1024 * 1024) { server_close_conn(srv, c); return; }
            buf_ensure(&c->in, c->in.cap * 2);
        }
    }
    if (c->out.len > c->out.off) server_flush_conn(srv, c);
}

static void server_accept(kvc_server *srv) {
    for (;;) {
        struct sockaddr_in addr;
        socklen_t len = sizeof(addr);
        int fd = accept(srv->lfd, (struct sockaddr *)&addr, &len);
        if (fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            kv_log(KVC_LOG_ERROR, "server", "accept failed: %s", strerror(errno));
            break;
        }
        if (fd >= KVC_MAX_CONNS) { close(fd); break; }
        if (set_nonblock(fd) < 0) { close(fd); continue; }
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        
        kvc_conn *c = conn_acquire();
        c->fd = fd;
        snprintf(c->peer, sizeof(c->peer), "%s:%d", inet_ntoa(addr.sin_addr), ntohs(addr.sin_port));
        srv->conns[fd] = c;
        srv->nconns++;
        
        struct kevent kev;
        EV_SET(&kev, fd, EVFILT_READ, EV_ADD, 0, 0, c);
        if (kevent(srv->kq, &kev, 1, NULL, 0, NULL) != 0) {
            kv_log(KVC_LOG_ERROR, "server", "kevent add failed: %s", strerror(errno));
            close(fd);
            srv->conns[fd] = NULL;
            srv->nconns--;
            conn_release(c);
            break;
        }
        c->ev_mask = EPOLLIN;
        kv_log(KVC_LOG_INFO, "conn", "accepted peer=%s fd=%d", c->peer, fd);
    }
}

int server_init(kvc_server *srv, const char *bind, int port) {
    memset(srv, 0, sizeof(*srv));
    srv->keyspace = keyspace_new();
    srv->lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (srv->lfd < 0) {
        kv_log(KVC_LOG_ERROR, "server", "socket failed: %s", strerror(errno));
        return -1;
    }
    int one = 1;
    setsockopt(srv->lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, bind, &addr.sin_addr);
    if (bind(srv->lfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        kv_log(KVC_LOG_ERROR, "server", "bind failed: %s", strerror(errno));
        close(srv->lfd);
        return -1;
    }
    if (listen(srv->lfd, 128) < 0) {
        kv_log(KVC_LOG_ERROR, "server", "listen failed: %s", strerror(errno));
        close(srv->lfd);
        return -1;
    }
    set_nonblock(srv->lfd);
    
    srv->kq = kqueue();
    if (srv->kq < 0) {
        kv_log(KVC_LOG_ERROR, "server", "kqueue failed: %s", strerror(errno));
        close(srv->lfd);
        return -1;
    }
    struct kevent kev;
    EV_SET(&kev, srv->lfd, EVFILT_READ, EV_ADD, 0, 0, NULL);
    if (kevent(srv->kq, &kev, 1, NULL, 0, NULL) != 0) {
        kv_log(KVC_LOG_ERROR, "server", "kevent add listen failed: %s", strerror(errno));
        close(srv->kq);
        close(srv->lfd);
        return -1;
    }
    kv_log(KVC_LOG_INFO, "server", "listening on %s:%d", bind, port);
    return 0;
}

void server_run(kvc_server *srv) {
    struct kevent evs[256];
    while (!g_stop) {
        struct timespec ts = {0, 50000000};
        int n = kevent(srv->kq, NULL, 0, evs, 256, &ts);
        if (n < 0) {
            if (errno == EINTR) continue;
            kv_log(KVC_LOG_ERROR, "server", "kevent: %s", strerror(errno));
            break;
        }
        uint64_t now = util_now_ms();
        expire_tick(srv->keyspace, now);
        for (int i = 0; i < n; i++) {
            if (evs[i].ident == (uintptr_t)srv->lfd) {
                server_accept(srv);
            } else {
                kvc_conn *c = (kvc_conn *)evs[i].udata;
                if (!c) continue;
                if (evs[i].filter == EVFILT_READ) conn_process_input(srv, c);
                else if (evs[i].filter == EVFILT_WRITE) server_flush_conn(srv, c);
            }
        }
    }
}

void server_cleanup(kvc_server *srv) {
    for (int i = 0; i < KVC_MAX_CONNS; i++) {
        if (srv->conns[i]) server_close_conn(srv, srv->conns[i]);
    }
    close(srv->kq);
    close(srv->lfd);
    keyspace_free(srv->keyspace);
}
#endif
