#include "db.h"

#include <string.h>

#include "expire.h"

int db_init(kv_db *db, size_t mem_limit)
{
    memset(db, 0, sizeof(*db));
    if (dict_init(&db->dict, 1024) != 0)
        return -1;
    lru_init(&db->lru);
    mem_acct_init(&db->mem, mem_limit);
    return 0;
}

void db_destroy(kv_db *db)
{
    kv_entry *r = db->retired;
    while (r) {
        kv_entry *next = r->hnext;
        entry_free(&db->mem, r);
        r = next;
    }
    db->retired = NULL;
    for (uint32_t i = 0; i < db->dict.nbuckets; i++) {
        kv_entry *e = db->dict.buckets[i];
        while (e) {
            kv_entry *next = e->hnext;
            entry_free(&db->mem, e);
            e = next;
        }
    }
    dict_destroy(&db->dict);
    lru_init(&db->lru);
}

kv_entry *db_lookup(kv_db *db, const char *key, uint32_t klen, int64_t now)
{
    kv_entry *e = dict_find(&db->dict, key, klen);
    if (!e)
        return NULL;
    if (expire_lazy_check(db, e, now))
        return NULL;
    return e;
}

int db_evict_if_needed(kv_db *db)
{
    int n = 0;
    while (mem_acct_over_limit(&db->mem)) {
        kv_entry *victim = db->lru.tail;
        if (!victim)
            break;
        lru_unlink(&db->lru, victim);
        dict_remove(&db->dict, victim);
        entry_free(&db->mem, victim);
        db->stats.evictions++;
        n++;
    }
    return n;
}

static size_t compute_value_size_delta(uint32_t old_vlen, uint32_t new_vlen)
{
    return (size_t)new_vlen - (size_t)old_vlen;
}

static int needs_eviction(kv_db *db, size_t space_needed)
{
    if (db->mem.limit == 0)
        return 0;
    size_t current_free = db->mem.limit - mem_acct_used(&db->mem);
    return current_free < space_needed;
}

int db_make_room_for_swap(kv_db *db, uint32_t old_vlen, uint32_t new_vlen)
{
    int n = 0;
    size_t delta = compute_value_size_delta(old_vlen, new_vlen);

    while (needs_eviction(db, delta)) {
        kv_entry *victim = db->lru.tail;
        if (!victim)
            break;
        lru_unlink(&db->lru, victim);
        dict_remove(&db->dict, victim);
        entry_free(&db->mem, victim);
        db->stats.evictions++;
        n++;
    }
    return n;
}
