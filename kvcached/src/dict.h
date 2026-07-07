#ifndef KVC_DICT_H
#define KVC_DICT_H

#include <stdint.h>

#include "entry.h"

/* Chained hash table keyed by the entry's key bytes.  The table stores
 * entries by reference; entry lifetime is managed by the callers. */
typedef struct kv_dict {
    kv_entry **buckets;
    uint32_t nbuckets;   /* power of two */
    uint32_t count;
} kv_dict;

int       dict_init(kv_dict *d, uint32_t initial_buckets);
void      dict_destroy(kv_dict *d);
kv_entry *dict_find(kv_dict *d, const char *key, uint32_t klen);

/* Inserts a new entry.  The key must not already be present. */
void dict_insert(kv_dict *d, kv_entry *e);

/* Unlinks the entry from its bucket chain.  Tolerates entries that are
 * not present (no-op). */
void dict_remove(kv_dict *d, kv_entry *e);

#endif
