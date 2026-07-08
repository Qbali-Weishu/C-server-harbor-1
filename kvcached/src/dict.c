#include "dict.h"

#include <stdlib.h>
#include <string.h>

static uint64_t dict_hash(const char *key, uint32_t klen)
{
    /* FNV-1a 64 bit */
    uint64_t h = 1469598103934665603ULL;
    for (uint32_t i = 0; i < klen; i++) {
        h ^= (unsigned char)key[i];
        h *= 1099511628211ULL;
    }
    return h;
}

int dict_init(kv_dict *d, uint32_t initial_buckets)
{
    uint32_t n = 16;
    while (n < initial_buckets)
        n <<= 1;
    d->buckets = calloc(n, sizeof(kv_entry *));
    if (!d->buckets)
        return -1;
    d->nbuckets = n;
    d->mig_buckets = NULL;
    d->mig_nbuckets = 0;
    d->rehash_idx = 0;
    d->count = 0;
    d->drop_cb = NULL;
    d->drop_ud = NULL;
    return 0;
}

void dict_destroy(kv_dict *d)
{
    free(d->buckets);
    free(d->mig_buckets);
    d->buckets = NULL;
    d->mig_buckets = NULL;
    d->nbuckets = 0;
    d->mig_nbuckets = 0;
    d->rehash_idx = 0;
    d->count = 0;
}

void dict_set_drop_cb(kv_dict *d, kv_dict_drop_cb cb, void *ud)
{
    d->drop_cb = cb;
    d->drop_ud = ud;
}

int dict_migrating(const kv_dict *d)
{
    return d->mig_buckets != NULL;
}

/* During migration, keys are incrementally moved from buckets[] to
 * mig_buckets[].  The walk cursor rehash_idx tracks which old buckets
 * have already been processed: buckets with idx in [0, rehash_idx] have
 * been migrated, so a key whose primary bucket is in that range now lives
 * in the new table.  Keys outside that range still reside in the old
 * table. */
static int dict_bucket_migrated(const kv_dict *d, uint32_t idx)
{
    return d->mig_buckets != NULL && idx <= d->rehash_idx;
}

/* Home chain of a key: while a migration is in flight, the key lives in
 * the migration table iff its primary bucket has already been walked. */
static kv_entry **dict_home_chain(kv_dict *d, uint64_t h)
{
    uint32_t idx = (uint32_t)(h & (d->nbuckets - 1));
    if (dict_bucket_migrated(d, idx))
        return &d->mig_buckets[(uint32_t)(h & (d->mig_nbuckets - 1))];
    return &d->buckets[idx];
}

static void dict_migrate_finish(kv_dict *d)
{
    free(d->buckets);
    d->buckets = d->mig_buckets;
    d->nbuckets = d->mig_nbuckets;
    d->mig_buckets = NULL;
    d->mig_nbuckets = 0;
    d->rehash_idx = 0;
}

/* Walk one primary bucket, moving its chain into the migration table.
 * Entries flagged by the drop filter are handed over to the store layer
 * instead of being carried along. */
static void dict_migrate_step(kv_dict *d)
{
    kv_entry *e = d->buckets[d->rehash_idx];
    d->buckets[d->rehash_idx] = NULL;
    while (e) {
        kv_entry *next = e->hnext;
        if (d->drop_cb && d->drop_cb(e, d->drop_ud)) {
            d->count--;
        } else {
            uint32_t mi = (uint32_t)(dict_hash(e->key, e->klen) &
                                     (d->mig_nbuckets - 1));
            e->hnext = d->mig_buckets[mi];
            d->mig_buckets[mi] = e;
        }
        e = next;
    }
    d->rehash_idx++;
    if (d->rehash_idx == d->nbuckets)
        dict_migrate_finish(d);
}

static void dict_maybe_grow(kv_dict *d)
{
    if (d->mig_buckets || d->count <= d->nbuckets)
        return;

    uint32_t nn = d->nbuckets << 1;
    kv_entry **nb = calloc(nn, sizeof(kv_entry *));
    if (!nb)
        return; /* keep the current table, just slower */
    d->mig_buckets = nb;
    d->mig_nbuckets = nn;
    d->rehash_idx = 0;
}

kv_entry *dict_find(kv_dict *d, const char *key, uint32_t klen)
{
    uint64_t h = dict_hash(key, klen);
    for (kv_entry *e = *dict_home_chain(d, h); e; e = e->hnext) {
        if (e->klen == klen && memcmp(e->key, key, klen) == 0)
            return e;
    }
    return NULL;
}

void dict_insert(kv_dict *d, kv_entry *e)
{
    dict_maybe_grow(d);
    if (d->mig_buckets)
        dict_migrate_step(d);
    uint64_t h = dict_hash(e->key, e->klen);
    kv_entry **chain = dict_home_chain(d, h);
    e->hnext = *chain;
    *chain = e;
    d->count++;
}

void dict_remove(kv_dict *d, kv_entry *e)
{
    uint64_t h = dict_hash(e->key, e->klen);
    kv_entry **pp = dict_home_chain(d, h);
    while (*pp) {
        if (*pp == e) {
            *pp = e->hnext;
            e->hnext = NULL;
            d->count--;
            return;
        }
        pp = &(*pp)->hnext;
    }
}
