#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "config.h"
#include "log.h"
#include "server.h"
#include "version.h"

static void on_signal(int sig)
{
    (void)sig;
    server_request_stop();
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [-c config_file] [-p port] [-V]\n"
            "  -c FILE  load configuration from FILE\n"
            "  -p PORT  override listen port\n"
            "  -V       print version and exit\n",
            prog);
}

int main(int argc, char **argv)
{
    kvc_config cfg;
    const char *conf_path = NULL;
    int port_override = 0;
    int opt;

    config_defaults(&cfg);

    while ((opt = getopt(argc, argv, "c:p:Vh")) != -1) {
        switch (opt) {
        case 'c':
            conf_path = optarg;
            break;
        case 'p':
            port_override = atoi(optarg);
            break;
        case 'V':
            printf("kvcached %s\n", KVC_VERSION);
            return 0;
        case 'h':
        default:
            usage(argv[0]);
            return opt == 'h' ? 0 : 2;
        }
    }

    if (conf_path && config_load(&cfg, conf_path) != 0)
        return 1;
    if (port_override > 0)
        cfg.listen_port = port_override;

    kv_log_set_level(cfg.log_level);

    static const char *level_names[] = { "debug", "info", "warn", "error" };
    kv_log(KVC_LOG_INFO, "main", "kvcached %s starting pid=%d",
           KVC_VERSION, (int)getpid());
    kv_log(KVC_LOG_INFO, "config",
           "listen=%s:%d mem_limit_bytes=%zu max_value_bytes=%zu "
           "expire_cycle_ms=%d expire_cycle_buckets=%d stats_log_ms=%d "
           "max_conns=%d log_level=%s",
           cfg.listen_host, cfg.listen_port, cfg.mem_limit_bytes,
           cfg.max_value_bytes, cfg.expire_cycle_ms, cfg.expire_cycle_buckets,
           cfg.stats_log_ms, cfg.max_conns, level_names[cfg.log_level]);

    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    kvc_server srv;
    if (server_init(&srv, &cfg) != 0) {
        kv_log(KVC_LOG_ERROR, "main", "startup failed");
        return 1;
    }

    int rc = server_run(&srv);
    server_shutdown(&srv);
    kv_log(KVC_LOG_INFO, "main", "kvcached stopped");
    return rc == 0 ? 0 : 1;
}
