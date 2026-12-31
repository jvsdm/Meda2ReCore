// Map scripts in mods (port_mod_events.h).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port_os.h"
#include "port_evt.h"
#include "port_mod_events.h"

#define BANK 0x4000
#define MAX_MODS 64

extern const uint8_t gMapScripts[]; // the image's block: header in bank 1, banks of 0x4000

struct Script {
    int id, len;
    uint8_t *bytes;
};

struct ModEvents {
    char id[32];
    struct Script *scripts;
    int n;
    uint32_t bytes;
    const uint8_t *base; // the block the cached one was built on
    uint8_t *block;
};

static struct ModEvents sMods[MAX_MODS];
static int sCount;

// The block's header: the two tables' offsets in bank 1, the scripts' count and the banks it spans.
static void header(const uint8_t *d, int *offs, int *banks, int *count, int *nbanks) {
    int i, top = 1;
    *offs = (d[0] | d[1] << 8) - 0x4000;
    *banks = (d[2] | d[3] << 8) - 0x4000;
    *count = (*banks - *offs) / 2;
    for (i = 0; i < *count; i++)
        if (d[BANK + *banks + i] > top)
            top = d[BANK + *banks + i];
    *nbanks = top + 1;
}

static struct ModEvents *find(const char *mod_id) {
    int i;
    for (i = 0; i < sCount; i++)
        if (!strcmp(sMods[i].id, mod_id))
            return &sMods[i];
    return NULL;
}

void port_mod_events_drop(const char *mod_id) {
    struct ModEvents *m = find(mod_id);
    int i;
    if (!m)
        return;
    for (i = 0; i < m->n; i++)
        free(m->scripts[i].bytes);
    free(m->scripts);
    free(m->block);
    *m = sMods[--sCount];
    memset(&sMods[sCount], 0, sizeof(sMods[sCount]));
}

static int by_id(const void *a, const void *b) {
    return ((const struct Script *)a)->id - ((const struct Script *)b)->id;
}

int port_mod_events_load(const char *mod_dir, const char *mod_id, int mod_bank, char *err, int errlen) {
    char path[1200], where[300];
    struct PortEvtOps *ops;
    struct ModEvents *m;
    struct PortDirent *e;
    PortDir *d;
    int offs, banks, count, nbanks, cap = 0, i;
    snprintf(path, sizeof(path), "%s/events", mod_dir);
    if (!(d = port_opendir(path)))
        return 0;
    port_mod_events_drop(mod_id);
    if (sCount == MAX_MODS) {
        port_closedir(d);
        snprintf(err, errlen, "events/: more than %d mods with scripts", MAX_MODS);
        return -1;
    }
    snprintf(path, sizeof(path), "%s/events/_opcodes.json", mod_dir);
    if (!(ops = port_evt_ops_load(path, where, sizeof(where)))) {
        port_closedir(d);
        snprintf(err, errlen, "events/_opcodes.json: %s", strstr(where, ": ") ? strstr(where, ": ") + 2 : where);
        return -1;
    }
    header(gMapScripts, &offs, &banks, &count, &nbanks);
    m = &sMods[sCount];
    memset(m, 0, sizeof(*m));
    snprintf(m->id, sizeof(m->id), "%s", mod_id);
    while ((e = port_readdir(d))) {
        size_t n = strlen(e->d_name);
        char *end;
        long id;
        uint8_t *bytes;
        int len, k;
        if (n <= 4 || strcmp(e->d_name + n - 4, ".evt"))
            continue;
        id = strtol(e->d_name, &end, 10);
        snprintf(where, sizeof(where), "events/%s", e->d_name);
        if (end != e->d_name + n - 4 || end == e->d_name) {
            snprintf(err, errlen, "%s: the name must be the script's id (0471.evt)", where);
            goto fail;
        }
        if (id < 0 || id >= count) {
            snprintf(err, errlen, "%s: script %ld is past the game's last (%d)", where, id, count - 1);
            goto fail;
        }
        for (k = 0; k < m->n; k++)
            if (m->scripts[k].id == id) {
                snprintf(err, errlen, "%s: script %ld is also another file", where, id);
                goto fail;
            }
        snprintf(path, sizeof(path), "%s/%s", mod_dir, where);
        len = port_evt_asm_file(ops, path, where, mod_bank, &bytes, err, errlen);
        if (len < 0)
            goto fail;
        if (len > BANK) {
            free(bytes);
            snprintf(err, errlen, "%s: %d bytes, more than a bank (%d)", where, len, BANK);
            goto fail;
        }
        if (m->n == cap) {
            cap = cap ? cap * 2 : 256;
            m->scripts = realloc(m->scripts, (size_t)cap * sizeof(*m->scripts));
        }
        m->scripts[m->n].id = (int)id;
        m->scripts[m->n].len = len;
        m->scripts[m->n++].bytes = bytes;
        m->bytes += (uint32_t)len;
    }
    port_closedir(d);
    port_evt_ops_free(ops);
    qsort(m->scripts, m->n, sizeof(*m->scripts), by_id);
    sCount++;
    return 0;
fail:
    port_closedir(d);
    port_evt_ops_free(ops);
    for (i = 0; i < m->n; i++)
        free(m->scripts[i].bytes);
    free(m->scripts);
    memset(m, 0, sizeof(*m));
    return -1;
}

int port_mod_events_count(const char *mod_id) {
    struct ModEvents *m = find(mod_id);
    return m ? m->n : 0;
}

uint32_t port_mod_events_bytes(const char *mod_id) {
    struct ModEvents *m = find(mod_id);
    return m ? m->bytes : 0;
}

// The copy of base with the mod's scripts in new banks after it (packed: a script never crosses a bank).
static uint8_t *build(const struct ModEvents *m, const uint8_t *base) {
    int offs, banks, count, nbanks, i;
    size_t size, at;
    uint8_t *blk, *hdr;
    header(base, &offs, &banks, &count, &nbanks);
    size = (size_t)nbanks * BANK;
    at = size;
    for (i = 0; i < m->n; i++) { // the room the new banks take
        if (at % BANK + (size_t)m->scripts[i].len > BANK)
            at += BANK - at % BANK;
        at += (size_t)m->scripts[i].len;
    }
    at += (BANK - at % BANK) % BANK;
    if (at / BANK > 256)
        return NULL; // the bank is a byte
    blk = calloc(1, at);
    if (!blk)
        return NULL;
    memcpy(blk, base, size);
    hdr = blk + BANK;
    at = size;
    for (i = 0; i < m->n; i++) {
        const struct Script *s = &m->scripts[i];
        unsigned start;
        if (at % BANK + (size_t)s->len > BANK)
            at += BANK - at % BANK;
        memcpy(blk + at, s->bytes, (size_t)s->len);
        start = (unsigned)(at % BANK) + 0x4000;
        hdr[offs + 2 * s->id] = (uint8_t)(start & 0xFF);
        hdr[offs + 2 * s->id + 1] = (uint8_t)(start >> 8);
        hdr[banks + s->id] = (uint8_t)(at / BANK);
        at += (size_t)s->len;
    }
    return blk;
}

const uint8_t *port_mod_events_block(const char *ruleset, const uint8_t *base) {
    char id[40];
    const char *colon;
    struct ModEvents *m;
    if (strncmp(ruleset, "mod:", 4) || !(colon = strchr(ruleset + 4, ':')) || colon - ruleset - 4 >= (int)sizeof(id))
        return NULL;
    snprintf(id, sizeof(id), "%.*s", (int)(colon - ruleset - 4), ruleset + 4);
    if (!(m = find(id)) || !m->n)
        return NULL;
    if (!m->block || m->base != base) {
        free(m->block);
        m->block = build(m, base);
        m->base = base;
        if (!m->block) {
            fprintf(stderr, "mod %s: the scripts do not fit in 256 banks\n", id);
            return NULL;
        }
        fprintf(stderr, "port: scripts %s: %d of the mod's\n", ruleset, m->n);
    }
    return m->block;
}
