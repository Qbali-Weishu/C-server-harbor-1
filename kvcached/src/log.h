#ifndef KVC_LOG_H
#define KVC_LOG_H

enum {
    KVC_LOG_DEBUG = 0,
    KVC_LOG_INFO  = 1,
    KVC_LOG_WARN  = 2,
    KVC_LOG_ERROR = 3
};

void kv_log_set_level(int level);
int  kv_log_level_from_name(const char *name); /* -1 if unknown */

/* Line format: "YYYY-mm-dd HH:MM:SS.mmm [LEVEL] tag: message" */
void kv_log(int level, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#endif
