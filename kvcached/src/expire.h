#ifndef KVC_EXPIRE_H
#define KVC_EXPIRE_H

#include <stdint.h>

#include "db.h"

int expire_entry_is_expired(const kv_entry *e, int64_t now);

/* Command-path check: if the entry's deadline has passed, drop it so the
 * caller can treat the key as absent.  Returns 1 when the entry was
 * removed. */
int expire_lazy_check(kv_db *db, kv_entry *e, int64_t now);

/* Incremental background sweep.  Scans up to max_buckets hash buckets and
 * removes every expired entry found.  Returns the number removed. */
int expire_cycle(kv_db *db, int64_t now, int max_buckets);

#endif
