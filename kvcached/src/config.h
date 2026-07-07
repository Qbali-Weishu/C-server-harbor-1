#ifndef KVC_CONFIG_H
#define KVC_CONFIG_H

#include <stddef.h>

typedef struct kvc_config {
    char   listen_host[64];
    int    listen_port;
    size_t mem_limit_bytes;      /* 0 disables the limit */
    size_t max_value_bytes;
    int    expire_cycle_ms;      /* background sweep period */
    int    expire_cycle_buckets; /* buckets scanned per sweep */
    int    stats_log_ms;         /* periodic stats log period */
    int    max_conns;
    int    log_level;
} kvc_config;

void config_defaults(kvc_config *cfg);

/* Parses a "key = value" file.  Unknown keys are reported and skipped.
 * Returns 0 on success, -1 if the file cannot be read or a value is
 * malformed. */
int config_load(kvc_config *cfg, const char *path);

#endif
