#ifndef KVC_DICT_H
#define KVC_DICT_H

#include <stdint.h>

#include "entry.h"

/* Migration-time drop filter.  Invoked for each entry while its bucket
 * is being walked into the grown table.  A non-zero return tells the
 * dict that the store layer has taken ownership of the entry and that
 * it must not be carried into the new table; the dict only forgets the
 * entry (the item count is adjusted by the dict itself). */
typedef int (*kv_dict_drop_cb)(kv_entry *e, void *ud);

/* Chained hash table keyed by the entry's key bytes.  The table stores
 * entries by reference; entry lifetime is managed by the callers.
 *
 * Growth is incremental ("progressive rehash").  When the load factor
 * threshold is crossed, a second table of twice the size is allocated
 * and the primary table is migrated one bucket at a time.  Migration
 * work is amortised over insertions — the operations that created the
 * pressure — so neither lookups nor a stop-the-world resize pay for it.
 * While a migration is in flight, every key has exactly one home table,
 * decided by the key's primary-table bucket index:
 *
 *   - buckets [0, rehash_idx) have already been walked: keys hashing
 *     there live in the migration table;
 *   - buckets [rehash_idx, nbuckets) have not been walked yet: keys
 *     hashing there live in the primary table, and new keys hashing
 *     there are inserted into the primary table so that the bucket walk
 *     later migrates them like any pre-existing entry.
 *
 * Because the home table of a key is uniquely determined, no operation
 * ever needs to consult both tables. */
typedef struct kv_dict {
    kv_entry **buckets;      /* primary table */
    uint32_t nbuckets;       /* power of two */
    kv_entry **mig_buckets;  /* migration target, non-NULL while migrating */
    uint32_t mig_nbuckets;   /* power of two, 2 * nbuckets */
    uint32_t rehash_idx;     /* next primary bucket to walk */
    uint32_t count;
    kv_dict_drop_cb drop_cb; /* optional migration-time drop filter */
    void *drop_ud;
} kv_dict;

int  dict_init(kv_dict *d, uint32_t initial_buckets);
void dict_destroy(kv_dict *d);

/* Installs the migration-time drop filter (may be NULL to disable). */
void dict_set_drop_cb(kv_dict *d, kv_dict_drop_cb cb, void *ud);

kv_entry *dict_find(kv_dict *d, const char *key, uint32_t klen);

/* Inserts a new entry.  The key must not already be present.  May start
 * or advance an incremental migration. */
void dict_insert(kv_dict *d, kv_entry *e);

/* Unlinks the entry from its bucket chain.  Tolerates entries that are
 * not present (no-op). */
void dict_remove(kv_dict *d, kv_entry *e);

/* Non-zero while an incremental migration is in flight. */
int dict_migrating(const kv_dict *d);

#endif
