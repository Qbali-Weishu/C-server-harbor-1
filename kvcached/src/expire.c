#include "expire.h"

int expire_entry_is_expired(const kv_entry *e, int64_t now)
{
    return e->expire_at_ms != 0 && e->expire_at_ms <= now;
}

int expire_lazy_check(kv_db *db, kv_entry *e, int64_t now)
{
    if (!expire_entry_is_expired(e, now))
        return 0;

    /* Deferred reclamation path: sever the entry from the lookup table so
     * any command issued after this point sees a miss, then hand it to the
     * shared retire helper, which parks it for physical release at the end
     * of the current event-loop tick. */
    dict_remove(&db->dict, e);
    db_retire_entry(db, e);
    return 1;
}

int expire_cycle(kv_db *db, int64_t now, int max_buckets)
{
    kv_dict *d = &db->dict;
    int removed = 0;

    /* While a table migration is in flight, live entries are spread over
     * both tables, so the sweep covers the combined bucket space. */
    uint32_t total = d->nbuckets + (dict_migrating(d) ? d->mig_nbuckets : 0);
    if (total == 0 || d->count == 0)
        return 0;

    for (int i = 0; i < max_buckets; i++) {
        uint32_t idx = db->sweep_cursor++ % total;
        kv_entry *e = idx < d->nbuckets ? d->buckets[idx]
                                        : d->mig_buckets[idx - d->nbuckets];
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
