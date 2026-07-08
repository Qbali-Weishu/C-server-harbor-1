#ifndef KVC_DB_H
#define KVC_DB_H

#include <stdint.h>

#include "dict.h"
#include "lru.h"
#include "memacct.h"

typedef struct kv_db_stats {
    uint64_t hits;
    uint64_t misses;
    uint64_t sets;
    uint64_t dels;
    uint64_t evictions;
    uint64_t expired_lazy;
    uint64_t expired_cycle;
} kv_db_stats;

typedef struct kv_db {
    kv_dict dict;
    kv_lru lru;
    mem_acct mem;
    uint32_t sweep_cursor;
    kv_entry *retired;  /* deferred-reclaim list threaded through hnext */
    kv_db_stats stats;
} kv_db;

int  db_init(kv_db *db, size_t mem_limit);
void db_destroy(kv_db *db);

kv_entry *db_lookup(kv_db *db, const char *key, uint32_t klen, int64_t now);

/* Retire an entry onto the deferred-reclaim list: the entry has already
 * stopped being command-visible (its lookup-table linkage is severed by
 * the caller, which differs between the command path and the migration
 * path) and is parked here for physical release by the reclamation step
 * at the end of the event-loop tick. */
void db_retire_entry(kv_db *db, kv_entry *e);

int db_evict_if_needed(kv_db *db);

/* Evicts from the LRU tail to make room for an in-place value swap of an
 * existing entry to new_vlen bytes.  The reservation is sized from the
 * entry's current footprint so the fixed overhead and key bytes cancel
 * out.  Returns the number of evicted entries. */
int db_make_room_for_swap(kv_db *db, const kv_entry *e, uint32_t new_vlen);

#endif
