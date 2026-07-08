#include "cmd.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "expire.h"
#include "log.h"
#include "server.h"
#include "util.h"
#include "version.h"

#define KVC_MAX_TTL_SEC   (30LL * 24 * 3600)
#define KVC_SLOW_CMD_MS   10
#define KVC_EVICT_LOG_MS  10000

static int parse_ll(const char *s, long long *out)
{
    char *end = NULL;
    errno = 0;
    long long n = strtoll(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0')
        return -1;
    *out = n;
    return 0;
}

static void cmd_set_begin(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc != 4) {
        conn_reply(c, "-ERR usage: SET <key> <ttl_sec> <vlen>\r\n");
        return;
    }

    size_t klen = strlen(argv[1]);
    long long ttl, vlen;

    /* the value length decides whether the frame boundary can still be
     * trusted, so it is validated first */
    if (parse_ll(argv[3], &vlen) != 0 || vlen < 0 ||
        (size_t)vlen > srv->cfg.max_value_bytes) {
        conn_reply(c, "-ERR invalid value length\r\n");
        c->want_close = 1;
        return;
    }
    if (klen == 0 || klen > KVC_MAX_KEY) {
        conn_reply(c, "-ERR invalid key length\r\n");
        goto swallow;
    }
    if (parse_ll(argv[2], &ttl) != 0 || ttl < 0 || ttl > KVC_MAX_TTL_SEC) {
        conn_reply(c, "-ERR invalid ttl\r\n");
        goto swallow;
    }

    c->pend_key = malloc(klen);
    if (!c->pend_key) {
        conn_reply(c, "-ERR out of memory\r\n");
        goto swallow;
    }
    memcpy(c->pend_key, argv[1], klen);
    c->pend_klen = (uint32_t)klen;
    c->pend_ttl_sec = ttl;
    c->body_need = (uint32_t)vlen;
    c->state = CONN_STATE_BODY;
    return;

swallow:
    /* the client will still send vlen+2 bytes of body; eat them so the
     * connection stays framed */
    c->body_discard = 1;
    c->body_need = (uint32_t)vlen;
    c->state = CONN_STATE_BODY;
}

/* Eviction bursts would flood the log if reported per write, so they are
 * aggregated into at most one line per KVC_EVICT_LOG_MS. */
static void log_evictions(kv_db *db, kvc_conn *c, int evicted, int64_t now)
{
    static int64_t window_end_ms;
    static unsigned long long window_total;

    window_total += (unsigned long long)evicted;
    if (now < window_end_ms)
        return;
    kv_log(KVC_LOG_INFO, "evict",
           "reclaimed %llu entries trigger_key=%.*s used=%zu limit=%zu",
           window_total, (int)c->pend_klen, c->pend_key,
           mem_acct_used(&db->mem), db->mem.limit);
    window_total = 0;
    window_end_ms = now + KVC_EVICT_LOG_MS;
}

void cmd_on_body(kvc_server *srv, kvc_conn *c, const char *body, uint32_t vlen)
{
    kv_db *db = &srv->db;
    int64_t now = util_now_ms();

    int evicted = db_evict_if_needed(db);
    if (evicted > 0)
        log_evictions(db, c, evicted, now);

    kv_entry *e = db_lookup(db, c->pend_key, c->pend_klen, now);
    if (e) {
        /* overwrite in place: the old and the new value buffer briefly
         * coexist during the swap, so reserve room for the swap first */
        int reserved = db_make_room_for_swap(db, e, vlen);
        if (reserved > 0)
            log_evictions(db, c, reserved, now);

        uint32_t old_vlen = e->vlen;
        if (entry_set_value(e, body, vlen) != 0) {
            conn_reply(c, "-ERR out of memory\r\n");
            goto done;
        }
        if (vlen >= old_vlen)
            mem_acct_add(&db->mem, vlen - old_vlen);
        else
            mem_acct_sub(&db->mem, old_vlen - vlen);
        e->expire_at_ms = c->pend_ttl_sec > 0 ? now + c->pend_ttl_sec * 1000 : 0;
        lru_touch(&db->lru, e);
    } else {
        e = entry_new(&db->mem, c->pend_key, c->pend_klen, body, vlen);
        if (!e) {
            conn_reply(c, "-ERR out of memory\r\n");
            goto done;
        }
        e->expire_at_ms = c->pend_ttl_sec > 0 ? now + c->pend_ttl_sec * 1000 : 0;
        dict_insert(&db->dict, e);
        lru_push_head(&db->lru, e);
    }

    db->stats.sets++;
    conn_reply(c, "+OK\r\n");

done:
    free(c->pend_key);
    c->pend_key = NULL;
    c->pend_klen = 0;
    c->body_need = 0;
    c->state = CONN_STATE_LINE;

    int64_t took = util_now_ms() - now;
    if (took >= KVC_SLOW_CMD_MS)
        kv_log(KVC_LOG_WARN, "cmd", "slow command SET took %lldms peer=%s",
               (long long)took, c->peer);
}

static void cmd_get(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc != 2) {
        conn_reply(c, "-ERR usage: GET <key>\r\n");
        return;
    }

    kv_db *db = &srv->db;
    kv_entry *e = db_lookup(db, argv[1], (uint32_t)strlen(argv[1]),
                            util_now_ms());
    if (e) {
        db->stats.hits++;
        lru_touch(&db->lru, e);
        conn_reply(c, "$%u\r\n", e->vlen);
        conn_reply_raw(c, e->val, e->vlen);
        conn_reply_raw(c, "\r\n", 2);
    } else {
        db->stats.misses++;
        conn_reply(c, "$-1\r\n");
    }
}

static void cmd_del(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc != 2) {
        conn_reply(c, "-ERR usage: DEL <key>\r\n");
        return;
    }

    kv_db *db = &srv->db;
    kv_entry *e = db_lookup(db, argv[1], (uint32_t)strlen(argv[1]),
                            util_now_ms());
    if (e) {
        lru_unlink(&db->lru, e);
        dict_remove(&db->dict, e);
        entry_free(&db->mem, e);
        db->stats.dels++;
        conn_reply(c, ":1\r\n");
    } else {
        conn_reply(c, ":0\r\n");
    }
}

static void cmd_expire(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc != 3) {
        conn_reply(c, "-ERR usage: EXPIRE <key> <ttl_sec>\r\n");
        return;
    }

    long long ttl;
    if (parse_ll(argv[2], &ttl) != 0 || ttl < 0 || ttl > KVC_MAX_TTL_SEC) {
        conn_reply(c, "-ERR invalid ttl\r\n");
        return;
    }

    int64_t now = util_now_ms();
    kv_entry *e = db_lookup(&srv->db, argv[1], (uint32_t)strlen(argv[1]), now);
    if (!e) {
        conn_reply(c, ":0\r\n");
        return;
    }
    e->expire_at_ms = ttl > 0 ? now + ttl * 1000 : 0;
    conn_reply(c, ":1\r\n");
}

static void cmd_ttl(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc != 2) {
        conn_reply(c, "-ERR usage: TTL <key>\r\n");
        return;
    }

    int64_t now = util_now_ms();
    kv_entry *e = db_lookup(&srv->db, argv[1], (uint32_t)strlen(argv[1]), now);
    if (!e) {
        conn_reply(c, ":-2\r\n");
        return;
    }
    if (e->expire_at_ms == 0) {
        conn_reply(c, ":-1\r\n");
        return;
    }
    conn_reply(c, ":%lld\r\n",
               (long long)((e->expire_at_ms - now + 999) / 1000));
}

static void cmd_stats(kvc_server *srv, kvc_conn *c)
{
    kv_db *db = &srv->db;

    conn_reply(c, "version %s\r\n", KVC_VERSION);
    conn_reply(c, "items %u\r\n", db->dict.count);
    conn_reply(c, "used_memory %zu\r\n", mem_acct_used(&db->mem));
    conn_reply(c, "mem_limit %zu\r\n", db->mem.limit);
    conn_reply(c, "evictions %llu\r\n",
               (unsigned long long)db->stats.evictions);
    conn_reply(c, "expired_lazy %llu\r\n",
               (unsigned long long)db->stats.expired_lazy);
    conn_reply(c, "expired_cycle %llu\r\n",
               (unsigned long long)db->stats.expired_cycle);
    conn_reply(c, "hits %llu\r\n", (unsigned long long)db->stats.hits);
    conn_reply(c, "misses %llu\r\n", (unsigned long long)db->stats.misses);
    conn_reply(c, "sets %llu\r\n", (unsigned long long)db->stats.sets);
    conn_reply(c, "dels %llu\r\n", (unsigned long long)db->stats.dels);
    conn_reply(c, "conns_current %d\r\n", srv->nconns);
    conn_reply(c, "uptime_ms %lld\r\n",
               (long long)(util_now_ms() - srv->start_ms));
    conn_reply(c, "END\r\n");
}

static void cmd_exists(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc < 2) { conn_reply(c, "-ERR usage: EXISTS <key> [key ...]\r\n"); return; }
    int64_t now = util_now_ms();
    int found = 0;
    for (int i = 1; i < argc; i++) {
        kv_entry *e = db_lookup(&srv->db, argv[i], (uint32_t)strlen(argv[i]), now);
        if (e) found++;
    }
    conn_reply(c, ":%d\r\n", found);
}

static void cmd_type(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc != 2) { conn_reply(c, "-ERR usage: TYPE <key>\r\n"); return; }
    int64_t now = util_now_ms();
    kv_entry *e = db_lookup(&srv->db, argv[1], (uint32_t)strlen(argv[1]), now);
    /* kvcached stores only byte strings */
    conn_reply(c, e ? "+string\r\n" : "+none\r\n");
}

static void cmd_persist(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc != 2) { conn_reply(c, "-ERR usage: PERSIST <key>\r\n"); return; }
    int64_t now = util_now_ms();
    kv_entry *e = db_lookup(&srv->db, argv[1], (uint32_t)strlen(argv[1]), now);
    if (!e || e->expire_at_ms == 0) { conn_reply(c, ":0\r\n"); return; }
    e->expire_at_ms = 0;
    conn_reply(c, ":1\r\n");
}

static void cmd_rename(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc != 3) { conn_reply(c, "-ERR usage: RENAME <src> <dst>\r\n"); return; }
    int64_t now = util_now_ms();
    kv_entry *src = db_lookup(&srv->db, argv[1], (uint32_t)strlen(argv[1]), now);
    if (!src) { conn_reply(c, "-ERR no such key\r\n"); return; }

    uint32_t dklen = (uint32_t)strlen(argv[2]);
    if (dklen == 0 || dklen > KVC_MAX_KEY) {
        conn_reply(c, "-ERR invalid destination key\r\n"); return;
    }

    /* remove any existing key at the destination */
    kv_entry *dst = db_lookup(&srv->db, argv[2], dklen, now);
    if (dst) {
        lru_unlink(&srv->db.lru, dst);
        dict_remove(&srv->db.dict, dst);
        entry_free(&srv->db.mem, dst);
        srv->db.stats.dels++;
    }

    /* rekey the source entry */
    char *newkey = malloc(dklen);
    if (!newkey) { conn_reply(c, "-ERR out of memory\r\n"); return; }
    memcpy(newkey, argv[2], dklen);

    dict_remove(&srv->db.dict, src);
    size_t old_fp = entry_footprint(src);
    free(src->key);
    src->key = newkey;
    src->klen = dklen;
    size_t new_fp = entry_footprint(src);
    if (new_fp > old_fp)
        mem_acct_add(&srv->db.mem, new_fp - old_fp);
    else
        mem_acct_sub(&srv->db.mem, old_fp - new_fp);
    dict_insert(&srv->db.dict, src);
    lru_touch(&srv->db.lru, src);
    conn_reply(c, "+OK\r\n");
}

static void cmd_mget(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    if (argc < 2) { conn_reply(c, "-ERR usage: MGET <key> [key ...]\r\n"); return; }
    int64_t now = util_now_ms();
    conn_reply(c, "*%d\r\n", argc - 1);
    for (int i = 1; i < argc; i++) {
        kv_entry *e = db_lookup(&srv->db, argv[i], (uint32_t)strlen(argv[i]), now);
        if (!e) {
            conn_reply(c, "$-1\r\n");
            srv->db.stats.misses++;
        } else {
            conn_reply(c, "$%u\r\n", e->vlen);
            conn_reply_raw(c, e->val, e->vlen);
            conn_reply_raw(c, "\r\n", 2);
            lru_touch(&srv->db.lru, e);
            srv->db.stats.hits++;
        }
    }
}

void cmd_dispatch(kvc_server *srv, kvc_conn *c, int argc, char **argv)
{
    const char *name = argv[0];

    if      (strcasecmp(name, "SET")     == 0) cmd_set_begin(srv, c, argc, argv);
    else if (strcasecmp(name, "GET")     == 0) cmd_get(srv, c, argc, argv);
    else if (strcasecmp(name, "MGET")    == 0) cmd_mget(srv, c, argc, argv);
    else if (strcasecmp(name, "DEL")     == 0) cmd_del(srv, c, argc, argv);
    else if (strcasecmp(name, "EXPIRE")  == 0) cmd_expire(srv, c, argc, argv);
    else if (strcasecmp(name, "TTL")     == 0) cmd_ttl(srv, c, argc, argv);
    else if (strcasecmp(name, "PERSIST") == 0) cmd_persist(srv, c, argc, argv);
    else if (strcasecmp(name, "EXISTS")  == 0) cmd_exists(srv, c, argc, argv);
    else if (strcasecmp(name, "TYPE")    == 0) cmd_type(srv, c, argc, argv);
    else if (strcasecmp(name, "RENAME")  == 0) cmd_rename(srv, c, argc, argv);
    else if (strcasecmp(name, "STATS")   == 0) cmd_stats(srv, c);
    else if (strcasecmp(name, "PING")    == 0) conn_reply(c, "+PONG\r\n");
    else if (strcasecmp(name, "QUIT")    == 0) {
        conn_reply(c, "+OK\r\n"); c->want_close = 1;
    } else {
        conn_reply(c, "-ERR unknown command '%s'\r\n", name);
    }
}
