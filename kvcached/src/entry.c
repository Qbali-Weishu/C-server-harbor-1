#include "entry.h"

#include <stdlib.h>
#include <string.h>

size_t entry_footprint(const kv_entry *e)
{
    return ENTRY_OVERHEAD + e->klen + e->vlen;
}

kv_entry *entry_new(mem_acct *mem, const char *key, uint32_t klen,
                    const char *val, uint32_t vlen)
{
    kv_entry *e = calloc(1, sizeof(kv_entry));
    if (!e)
        return NULL;

    e->key = malloc(klen);
    if (!e->key) {
        free(e);
        return NULL;
    }
    memcpy(e->key, key, klen);
    e->klen = klen;

    e->val = malloc(vlen ? vlen : 1);
    if (!e->val) {
        free(e->key);
        free(e);
        return NULL;
    }
    if (vlen)
        memcpy(e->val, val, vlen);
    e->vlen = vlen;

    mem_acct_add(mem, entry_footprint(e));
    return e;
}

void entry_free(mem_acct *mem, kv_entry *e)
{
    mem_acct_sub(mem, entry_footprint(e));
    free(e->key);
    free(e->val);
    free(e);
}

static void update_value_accounting(mem_acct *mem, uint32_t old_vlen, uint32_t new_vlen)
{
    if (new_vlen > old_vlen) {
        mem_acct_add(mem, new_vlen - old_vlen);
    } else if (new_vlen < old_vlen) {
        mem_acct_sub(mem, old_vlen - new_vlen);
    }
}

int entry_set_value_with_accounting(mem_acct *mem, kv_entry *e, const char *val, uint32_t vlen)
{
    uint32_t old_vlen = e->vlen;
    char *nv = malloc(vlen ? vlen : 1);
    if (!nv)
        return -1;
    if (vlen)
        memcpy(nv, val, vlen);
    free(e->val);
    e->val = nv;
    e->vlen = vlen;

    update_value_accounting(mem, old_vlen, vlen);
    return 0;
}

int entry_set_value(kv_entry *e, const char *val, uint32_t vlen)
{
    char *nv = malloc(vlen ? vlen : 1);
    if (!nv)
        return -1;
    if (vlen)
        memcpy(nv, val, vlen);
    free(e->val);
    e->val = nv;
    e->vlen = vlen;
    return 0;
}
