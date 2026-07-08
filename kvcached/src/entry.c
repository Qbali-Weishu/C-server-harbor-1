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
