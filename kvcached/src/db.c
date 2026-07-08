#include "db.h"

#include <string.h>

#include "expire.h"
#include "util.h"

/* Park a logically-deleted entry on the deferred-reclaim list.  Shared by
 * the command-path lazy expire and the migration-time drop filter so the
 * two producers of retired entries agree on the retire bookkeeping.  The
 * caller is responsible for severing the entry's lookup-table linkage
 * beforehand (the command path calls dict_remove; the migration path lets
 * the walk drop it), because only the caller knows which table the entry
 * currently lives in.  Physical release happens later in the reclamation
 * step. */
void db_retire_entry(kv_db *db, kv_entry *e)
{
    e->hnext = db->retired;
    db->retired = e;
    db->stats.expired_lazy++;
}

/* Migration-time drop filter: entries that are already past their
 * deadline are not worth carrying into the grown table; hand them to
 * the deferred reclamation list instead.  The migration walk has already
 * detached the entry from the old bucket chain, so retiring it only needs
 * to park it for reclamation. */
static int db_migrate_drop(kv_entry *e, void *ud)
{
    kv_db *db = ud;

    if (!expire_entry_is_expired(e, util_now_ms()))
        return 0;
    db_retire_entry(db, e);
    return 1;
}

int db_init(kv_db *db, size_t mem_limit)
{
    memset(db, 0, sizeof(*db));
    if (dict_init(&db->dict, 1024) != 0)
        return -1;
    dict_set_drop_cb(&db->dict, db_migrate_drop, db);
    lru_init(&db->lru);
    mem_acct_init(&db->mem, mem_limit);
    return 0;
}

void db_destroy(kv_db *db)
{
    /* drain any pending retired entries */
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
    for (uint32_t i = 0; db->dict.mig_buckets && i < db->dict.mig_nbuckets; i++) {
        kv_entry *e = db->dict.mig_buckets[i];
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

int db_make_room_for_swap(kv_db *db, const kv_entry *e, uint32_t new_vlen)
{
    int n = 0;
    if (db->mem.limit == 0)
        return 0;

    /* Compute the reservation delta from the entry's current and next
     * footprints.  Only the value size changes; key and overhead stay the
     * same, so the difference isolates the net memory swing. */
    size_t cur = entry_footprint(e);
    size_t nxt = ENTRY_OVERHEAD + e->klen + new_vlen;
    size_t need = nxt - cur;

    while (db->mem.limit - mem_acct_used(&db->mem) < need) {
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
