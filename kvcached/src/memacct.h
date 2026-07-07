#ifndef KVC_MEMACCT_H
#define KVC_MEMACCT_H

#include <stddef.h>

/* Byte-level accounting of cache payload memory.  All entry allocations and
 * releases must be reported here so the eviction policy can compare the
 * tracked usage against the configured limit. */
typedef struct mem_acct {
    size_t used;
    size_t limit;
} mem_acct;

void   mem_acct_init(mem_acct *m, size_t limit);
void   mem_acct_add(mem_acct *m, size_t n);
void   mem_acct_sub(mem_acct *m, size_t n);
size_t mem_acct_used(const mem_acct *m);
int    mem_acct_over_limit(const mem_acct *m);

#endif
