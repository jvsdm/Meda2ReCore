// api 2 mods: main.lua (scenes in Lua, port_scenes.h) and lang/<code>/messages.txt (their lines, port_mod_text.h).
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "third_party/lua/lua.h"
#include "third_party/lua/lauxlib.h"
#include "port_os.h"
#include "port_lua.h"
#include "port_mod_events.h"
#include "port_mod_text.h"
#include "port_mods.h"
#include "port_scenes.h"

const char *port_ruleset(void); // port_save.c: the open save's ruleset key

static int set_error(struct PortMod *m, const char *msg) {
    if (!m->error) {
        snprintf(m->message, sizeof(m->message), "%s", msg);
        m->error = 1;
    }
    return 1;
}

static int by_name(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// lang/<code>/messages.txt: "key = text" a line; '#' comments and blank lines skipped.
static int read_messages(struct PortMod *m, lua_State *L, int bank, const char *code, const char *path) {
    FILE *f = fopen(path, "rb");
    static char line[8192];
    char err[200], msg[300];
    int n = 0;
    if (!f)
        return 0;
    while (fgets(line, sizeof(line), f)) {
        char *s = line, *eq, *end, *key;
        int id;
        n++;
        if (n == 1 && !strncmp(s, "\xEF\xBB\xBF", 3)) // a UTF-8 BOM
            s += 3;
        end = s + strlen(s);
        while (end > s && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        while (*s == ' ' || *s == '\t')
            s++;
        if (!*s || *s == '#')
            continue;
        eq = strstr(s, " = ");
        if (!eq || eq == s) {
            snprintf(msg, sizeof(msg), "lang/%s/messages.txt:%d: a line is key = text", code, n);
            fclose(f);
            return set_error(m, msg);
        }
        *eq = 0;
        key = s;
        lua_getfield(L, LUA_REGISTRYINDEX, "port_lines");
        lua_getfield(L, -1, code);
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, key);
            if (!lua_isnil(L, -1)) {
                lua_pop(L, 3);
                snprintf(msg, sizeof(msg), "lang/%s/messages.txt:%d: key \"%s\" repeated", code, n, key);
                fclose(f);
                return set_error(m, msg);
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 2);
        id = port_mod_text_add(bank, eq + 3, err, sizeof(err));
        if (id < 0) {
            snprintf(msg, sizeof(msg), "lang/%s/messages.txt:%d: %s", code, n, err);
            fclose(f);
            return set_error(m, msg);
        }
        port_scenes_set_line(L, code, key, id);
        port_mod_text_name(bank, code, key, id);
        { // a key of digits is also a numbered line, what a script's bank=mod, id=N shows (port_mod_text.h)
            char *d = key;
            long k = 0;
            for (; *d >= '0' && *d <= '9' && k < 65536; d++)
                k = k * 10 + (*d - '0');
            if (!*d && d > key && k < 65536)
                port_mod_text_number(bank, code, (int)k, id);
        }
        m->line_count++;
    }
    fclose(f);
    return 0;
}

// Every lang/<code>/messages.txt, codes in name order.
static int read_langs(struct PortMod *m, lua_State *L, int bank) {
    char path[1200], *codes[64];
    PortDir *d;
    struct PortDirent *e;
    int n = 0, i, err = 0;
    snprintf(path, sizeof(path), "%s/lang", m->dir);
    if (!(d = port_opendir(path)))
        return 0;
    while ((e = port_readdir(d)) && n < 64)
        if (e->d_name[0] != '.' && strlen(e->d_name) < 16)
            codes[n++] = strdup(e->d_name);
    port_closedir(d);
    qsort(codes, n, sizeof(codes[0]), by_name);
    for (i = 0; i < n; i++) {
        if (!err) {
            snprintf(path, sizeof(path), "%s/lang/%s/messages.txt", m->dir, codes[i]);
            err = read_messages(m, L, bank, codes[i], path);
        }
        free(codes[i]);
    }
    return err;
}

int port_mods_lua_start(struct PortMod *m, int text_bank) {
    lua_State *L = port_lua_new(m->id);
    char path[1200], err[400];
    if (!L)
        return set_error(m, "main.lua: out of memory");
    m->line_count = 0;
    port_scenes_setup(L, m->id, text_bank); // the mod table on the stack
    if (read_langs(m, L, text_bank))
        goto fail;
    { // events/: the scripts, bank=mod as the numbered lines of this bank (port_mod_events.h)
        int mb = m->line_count ? PORT_MOD_NUM_BANK0 + (text_bank - PORT_MOD_TEXT_BANK0) : -1;
        if (port_mod_events_load(m->dir, m->id, mb, err, sizeof(err))) {
            set_error(m, err);
            goto fail;
        }
        m->event_count = port_mod_events_count(m->id);
    }
    if (!m->has_main) { // lines (and scripts) only: no Lua to run
        lua_settop(L, 0);
        m->scene_count = 0;
        m->lua = L;
        m->text_bank = text_bank;
        return 0;
    }
    snprintf(path, sizeof(path), "%s/main.lua", m->dir);
    if (port_lua_run_file(L, path, err, sizeof(err))) {
        set_error(m, err);
        goto fail;
    }
    if (!lua_isfunction(L, -1)) {
        set_error(m, "main.lua must return a function (function(mod) ... end)");
        goto fail;
    }
    lua_pushvalue(L, -2);
    port_lua_budget_reset(L);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        set_error(m, lua_tostring(L, -1) ? lua_tostring(L, -1) : "main.lua: error");
        goto fail;
    }
    lua_settop(L, 0);
    m->scene_count = port_scenes_count_of(m->id);
    m->lua = L;
    m->text_bank = text_bank;
    return 0;
fail:
    port_scenes_drop_mod(m->id);
    port_mod_events_drop(m->id);
    port_lua_close(L);
    m->lua = NULL;
    return 1;
}

void port_mods_lua_stop(struct PortMod *m) {
    port_scenes_drop_mod(m->id);
    port_mod_events_drop(m->id);
    if (m->lua)
        port_lua_close((lua_State *)m->lua);
    m->lua = NULL;
}

void port_mods_lua_load(void) {
    int i, k, bank = PORT_MOD_TEXT_BANK0;
    for (i = 0; i < gPortModCount; i++) {
        struct PortMod *m = &gPortMods[i];
        if (!m->enabled || !m->has_lua)
            continue;
        if (bank >= PORT_MOD_TEXT_BANK0 + PORT_MOD_TEXT_BANKS) {
            set_error(m, "more than 15 mods with scenes");
            m->enabled = 0;
            fprintf(stderr, "mod %s: %s\n", m->id, m->message);
            continue;
        }
        if (port_mods_lua_start(m, bank)) {
            m->enabled = 0;
            fprintf(stderr, "mod %s: %s\n", m->id, m->message);
            continue;
        }
        if (m->line_count)
            bank++;
        fprintf(stderr, "mod %s: %d scenes, %d lines, %d scripts\n", m->id, m->scene_count, m->line_count,
                m->event_count);
    }
    // two mods on one scene: the one loaded last plays (where both apply); both are told
    for (i = 0; i < port_scenes_total(); i++)
        for (k = i + 1; k < port_scenes_total(); k++) {
            uint16_t a, b;
            const char *ma, *mb;
            int x, y;
            port_scene_at(i, &a, &ma);
            port_scene_at(k, &b, &mb);
            if (a != b || !strcmp(ma, mb))
                continue;
            for (x = 0; x < gPortModCount && strcmp(gPortMods[x].id, ma); x++)
                ;
            for (y = 0; y < gPortModCount && strcmp(gPortMods[y].id, mb); y++)
                ;
            if (x < gPortModCount && !gPortMods[x].warning[0])
                snprintf(gPortMods[x].warning, sizeof(gPortMods[x].warning), "scene %u is also replaced by %s", a, mb);
            if (y < gPortModCount && !gPortMods[y].warning[0])
                snprintf(gPortMods[y].warning, sizeof(gPortMods[y].warning), "scene %u is also replaced by %s", a, ma);
            fprintf(stderr, "mod %s: scene %u is also replaced by %s\n", ma, a, mb);
            fprintf(stderr, "mod %s: scene %u is also replaced by %s\n", mb, a, ma);
        }
}

int port_mods_scene_allowed(const char *mod_id) {
    int i;
    for (i = 0; i < gPortModCount && strcmp(gPortMods[i].id, mod_id); i++)
        ;
    if (i == gPortModCount) // not a mod of the folder (--scene-test)
        return 1;
    return gPortMods[i].enabled && port_mod_applies(&gPortMods[i], port_ruleset());
}

void port_mods_scene_error(const char *mod_id, const char *msg) {
    int i;
    for (i = 0; i < gPortModCount; i++)
        if (!strcmp(gPortMods[i].id, mod_id))
            snprintf(gPortMods[i].warning, sizeof(gPortMods[i].warning), "%s", msg);
}

const char *port_mods_warning(int k) {
    static char buf[170];
    int n, i, best = -1;
    if (k < 0 || k >= gPortModCount || !gPortMods[k].warning[0])
        return "";
    snprintf(buf, sizeof(buf), "%s", gPortMods[k].warning);
    n = (int)strlen(buf);
    if (n <= 44)
        return buf;
    for (i = 0; i < n; i++)
        if (buf[i] == ' ' && (best < 0 || abs(i - n / 2) < abs(best - n / 2)))
            best = i;
    if (best >= 0)
        buf[best] = '|';
    return buf;
}
