#ifndef KVC_LRU_H
#define KVC_LRU_H

#include "entry.h"

/* Global recency list.  Head is the most recently used entry, tail is the
 * eviction candidate. */
typedef struct kv_lru {
    kv_entry *head;
    kv_entry *tail;
} kv_lru;

void lru_init(kv_lru *l);
void lru_push_head(kv_lru *l, kv_entry *e);
void lru_unlink(kv_lru *l, kv_entry *e);
void lru_touch(kv_lru *l, kv_entry *e);

#endif
