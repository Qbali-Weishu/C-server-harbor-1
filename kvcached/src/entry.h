#ifndef KVC_ENTRY_H
#define KVC_ENTRY_H

#include <stdint.h>
#include <stddef.h>

#include "memacct.h"

/* Fixed per-entry bookkeeping estimate (struct itself plus allocator
 * overhead of the three allocations).  Used by entry_footprint(). */
#define ENTRY_OVERHEAD 64

/* A cache entry is simultaneously linked on the hash table chain (hnext)
 * and on the global LRU list (lru_prev/lru_next). */
typedef struct kv_entry {
    struct kv_entry *hnext;
    struct kv_entry *lru_prev;
    struct kv_entry *lru_next;
    int64_t expire_at_ms;   /* absolute deadline, 0 = no ttl */
    uint32_t klen;
    uint32_t vlen;
    char *key;
    char *val;
} kv_entry;

/* Allocates the entry and charges its footprint to the accounting. */
kv_entry *entry_new(mem_acct *mem, const char *key, uint32_t klen,
                    const char *val, uint32_t vlen);

/* Frees the entry and returns its footprint to the accounting. */
void entry_free(mem_acct *mem, kv_entry *e);

/* Swaps the value buffer only.  Accounting adjustment is the caller's
 * responsibility because the caller knows the surrounding context. */
int entry_set_value(kv_entry *e, const char *val, uint32_t vlen);

size_t entry_footprint(const kv_entry *e);

#endif
