#ifndef KVC_ENTRY_H
#define KVC_ENTRY_H

#include <stdint.h>
#include <stddef.h>

#include "memacct.h"

#define ENTRY_OVERHEAD 64

typedef struct kv_entry {
    struct kv_entry *hnext;
    struct kv_entry *lru_prev;
    struct kv_entry *lru_next;
    int64_t expire_at_ms;
    uint32_t klen;
    uint32_t vlen;
    char *key;
    char *val;
} kv_entry;

kv_entry *entry_new(mem_acct *mem, const char *key, uint32_t klen,
                    const char *val, uint32_t vlen);

void entry_free(mem_acct *mem, kv_entry *e);

int entry_set_value(kv_entry *e, const char *val, uint32_t vlen);

int entry_set_value_with_accounting(mem_acct *mem, kv_entry *e,
                                     const char *val, uint32_t vlen);

size_t entry_footprint(const kv_entry *e);

#endif
