#include "config.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"

void config_defaults(kvc_config *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->listen_host, sizeof(cfg->listen_host), "0.0.0.0");
    cfg->listen_port = 7601;
    cfg->mem_limit_bytes = 64 * 1024 * 1024;
    cfg->max_value_bytes = 1024 * 1024;
    cfg->expire_cycle_ms = 100;
    cfg->expire_cycle_buckets = 128;
    cfg->stats_log_ms = 60000;
    cfg->max_conns = 1024;
    cfg->log_level = KVC_LOG_INFO;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    char *end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' ||
                       end[-1] == '\r' || end[-1] == '\n'))
        *--end = '\0';
    return s;
}

static int parse_size(const char *v, size_t *out)
{
    char *end = NULL;
    errno = 0;
    unsigned long long n = strtoull(v, &end, 10);
    if (errno != 0 || end == v || *end != '\0')
        return -1;
    *out = (size_t)n;
    return 0;
}

static int parse_int(const char *v, int *out)
{
    char *end = NULL;
    errno = 0;
    long n = strtol(v, &end, 10);
    if (errno != 0 || end == v || *end != '\0' || n < 0 || n > 2147483647L)
        return -1;
    *out = (int)n;
    return 0;
}

int config_load(kvc_config *cfg, const char *path)
{
    FILE *fp = fopen(path, "r");
    if (!fp) {
        fprintf(stderr, "config: cannot open %s: %s\n", path, strerror(errno));
        return -1;
    }

    char line[512];
    int lineno = 0;
    int rc = 0;

    while (fgets(line, sizeof(line), fp)) {
        lineno++;
        char *s = trim(line);
        if (*s == '\0' || *s == '#')
            continue;

        char *eq = strchr(s, '=');
        if (!eq) {
            fprintf(stderr, "config: %s:%d: expected key = value\n", path, lineno);
            rc = -1;
            break;
        }
        *eq = '\0';
        char *key = trim(s);
        char *val = trim(eq + 1);
        int bad = 0;

        if (strcmp(key, "listen_host") == 0) {
            snprintf(cfg->listen_host, sizeof(cfg->listen_host), "%s", val);
        } else if (strcmp(key, "listen_port") == 0) {
            bad = parse_int(val, &cfg->listen_port);
        } else if (strcmp(key, "mem_limit_bytes") == 0) {
            bad = parse_size(val, &cfg->mem_limit_bytes);
        } else if (strcmp(key, "max_value_bytes") == 0) {
            bad = parse_size(val, &cfg->max_value_bytes);
        } else if (strcmp(key, "expire_cycle_ms") == 0) {
            bad = parse_int(val, &cfg->expire_cycle_ms);
        } else if (strcmp(key, "expire_cycle_buckets") == 0) {
            bad = parse_int(val, &cfg->expire_cycle_buckets);
        } else if (strcmp(key, "stats_log_ms") == 0) {
            bad = parse_int(val, &cfg->stats_log_ms);
        } else if (strcmp(key, "max_conns") == 0) {
            bad = parse_int(val, &cfg->max_conns);
        } else if (strcmp(key, "log_level") == 0) {
            int lvl = kv_log_level_from_name(val);
            if (lvl < 0)
                bad = 1;
            else
                cfg->log_level = lvl;
        } else {
            fprintf(stderr, "config: %s:%d: unknown key '%s' (skipped)\n",
                    path, lineno, key);
        }

        if (bad) {
            fprintf(stderr, "config: %s:%d: bad value for '%s'\n",
                    path, lineno, key);
            rc = -1;
            break;
        }
    }

    fclose(fp);
    return rc;
}
