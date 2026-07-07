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
    d->count = 0;
    return 0;
}

void dict_destroy(kv_dict *d)
{
    free(d->buckets);
    d->buckets = NULL;
    d->nbuckets = 0;
    d->count = 0;
}

static void dict_maybe_resize(kv_dict *d)
{
    if (d->count <= d->nbuckets)
        return;

    uint32_t nn = d->nbuckets << 1;
    kv_entry **nb = calloc(nn, sizeof(kv_entry *));
    if (!nb)
        return; /* keep the old table, just slower */

    for (uint32_t i = 0; i < d->nbuckets; i++) {
        kv_entry *e = d->buckets[i];
        while (e) {
            kv_entry *next = e->hnext;
            uint32_t idx = (uint32_t)(dict_hash(e->key, e->klen) & (nn - 1));
            e->hnext = nb[idx];
            nb[idx] = e;
            e = next;
        }
    }
    free(d->buckets);
    d->buckets = nb;
    d->nbuckets = nn;
}

kv_entry *dict_find(kv_dict *d, const char *key, uint32_t klen)
{
    uint32_t idx = (uint32_t)(dict_hash(key, klen) & (d->nbuckets - 1));
    for (kv_entry *e = d->buckets[idx]; e; e = e->hnext) {
        if (e->klen == klen && memcmp(e->key, key, klen) == 0)
            return e;
    }
    return NULL;
}

void dict_insert(kv_dict *d, kv_entry *e)
{
    dict_maybe_resize(d);
    uint32_t idx = (uint32_t)(dict_hash(e->key, e->klen) & (d->nbuckets - 1));
    e->hnext = d->buckets[idx];
    d->buckets[idx] = e;
    d->count++;
}

void dict_remove(kv_dict *d, kv_entry *e)
{
    uint32_t idx = (uint32_t)(dict_hash(e->key, e->klen) & (d->nbuckets - 1));
    kv_entry **pp = &d->buckets[idx];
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
