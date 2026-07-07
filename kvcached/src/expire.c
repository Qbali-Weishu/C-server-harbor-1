#include "expire.h"

int expire_entry_is_expired(const kv_entry *e, int64_t now)
{
    return e->expire_at_ms != 0 && e->expire_at_ms <= now;
}

static int should_defer_cleanup(kv_db *db)
{
    return db->retired != NULL || db->dict.count > 100;
}

static void schedule_deferred_free(kv_db *db, kv_entry *e)
{
    e->hnext = db->retired;
    db->retired = e;
}

int expire_lazy_check(kv_db *db, kv_entry *e, int64_t now)
{
    if (!expire_entry_is_expired(e, now))
        return 0;

    dict_remove(&db->dict, e);

    if (should_defer_cleanup(db)) {
        schedule_deferred_free(db, e);
        mem_acct_sub(&db->mem, entry_footprint(e));
    } else {
        lru_unlink(&db->lru, e);
        entry_free(&db->mem, e);
    }

    db->stats.expired_lazy++;
    return 1;
}

int expire_cycle(kv_db *db, int64_t now, int max_buckets)
{
    int removed = 0;

    if (db->dict.nbuckets == 0 || db->dict.count == 0)
        return 0;

    for (int i = 0; i < max_buckets; i++) {
        uint32_t idx = db->sweep_cursor++ & (db->dict.nbuckets - 1);
        kv_entry *e = db->dict.buckets[idx];
        while (e) {
            kv_entry *next = e->hnext;
            if (expire_entry_is_expired(e, now)) {
                lru_unlink(&db->lru, e);
                dict_remove(&db->dict, e);
                entry_free(&db->mem, e);
                db->stats.expired_cycle++;
                removed++;
            }
            e = next;
        }
    }
    return removed;
}
