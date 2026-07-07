#include "memacct.h"

void mem_acct_init(mem_acct *m, size_t limit)
{
    m->used = 0;
    m->limit = limit;
}

void mem_acct_add(mem_acct *m, size_t n)
{
    m->used += n;
}

void mem_acct_sub(mem_acct *m, size_t n)
{
    m->used -= n;
}

size_t mem_acct_used(const mem_acct *m)
{
    return m->used;
}

int mem_acct_over_limit(const mem_acct *m)
{
    return m->limit != 0 && m->used > m->limit;
}
