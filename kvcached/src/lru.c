#include "lru.h"

#include <stddef.h>

void lru_init(kv_lru *l)
{
    l->head = NULL;
    l->tail = NULL;
}

void lru_push_head(kv_lru *l, kv_entry *e)
{
    e->lru_prev = NULL;
    e->lru_next = l->head;
    if (l->head)
        l->head->lru_prev = e;
    l->head = e;
    if (!l->tail)
        l->tail = e;
}

void lru_unlink(kv_lru *l, kv_entry *e)
{
    if (e->lru_prev)
        e->lru_prev->lru_next = e->lru_next;
    else if (l->head == e)
        l->head = e->lru_next;

    if (e->lru_next)
        e->lru_next->lru_prev = e->lru_prev;
    else if (l->tail == e)
        l->tail = e->lru_prev;

    e->lru_prev = NULL;
    e->lru_next = NULL;
}

void lru_touch(kv_lru *l, kv_entry *e)
{
    if (l->head == e)
        return;
    lru_unlink(l, e);
    lru_push_head(l, e);
}
