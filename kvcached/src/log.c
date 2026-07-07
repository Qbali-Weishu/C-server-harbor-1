#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>

static int g_level = KVC_LOG_INFO;

static const char *level_names[] = { "DEBUG", "INFO", "WARN", "ERROR" };

void kv_log_set_level(int level)
{
    if (level < KVC_LOG_DEBUG)
        level = KVC_LOG_DEBUG;
    if (level > KVC_LOG_ERROR)
        level = KVC_LOG_ERROR;
    g_level = level;
}

int kv_log_level_from_name(const char *name)
{
    for (int i = 0; i < 4; i++) {
        if (strcasecmp(name, level_names[i]) == 0)
            return i;
    }
    return -1;
}

void kv_log(int level, const char *tag, const char *fmt, ...)
{
    if (level < g_level)
        return;

    struct timeval tv;
    struct tm tm;
    char ts[32];
    char msg[1024];
    va_list ap;

    gettimeofday(&tv, NULL);
    localtime_r(&tv.tv_sec, &tm);
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    fprintf(stdout, "%s.%03d [%s] %s: %s\n",
            ts, (int)(tv.tv_usec / 1000), level_names[level], tag, msg);
    fflush(stdout);
}
