// The sandbox a mod's Lua runs in (port_lua.h).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "third_party/lua/lua.h"
#include "third_party/lua/lauxlib.h"
#include "third_party/lua/lualib.h"
#include "port_lua.h"

#define HOOK_EVERY 1000        // instructions between two checks
#define BUDGET_TICKS 10000     // 10 million instructions per run or resume

struct LuaMod {
    char id[64];
    long ticks;
    int tripped; // the limit was reached: stays so until port_lua_budget_reset, whatever the Lua catches
};

static struct LuaMod *mod_of(lua_State *L) {
    return *(struct LuaMod **)lua_getextraspace(L);
}

static void count_hook(lua_State *L, lua_Debug *ar) {
    struct LuaMod *m = mod_of(L);
    (void)ar;
    if (m && (m->tripped || --m->ticks < 0)) {
        m->tripped = 1;
        m->ticks = BUDGET_TICKS;   // room for the error to unwind
        luaL_error(L, "instruction limit reached (an endless loop?)");
    }
}

void port_lua_close(lua_State *L);

static int c_tripped(lua_State *L) {
    struct LuaMod *m = mod_of(L);
    lua_pushboolean(L, m && m->tripped);
    return 1;
}

// pcall, xpcall and coroutine.resume catch errors: past the limit they pass its error on, so a loop around them
// cannot run on (the hook alone would raise again, and be caught again, forever).
static const char kGuard[] =
    "local tripped = ...\n"
    "local pcall0, xpcall0, resume0, pack, unpack = pcall, xpcall, coroutine.resume, table.pack, table.unpack\n"
    "local function pass(r) if tripped() then error(r[2], 0) end return unpack(r, 1, r.n) end\n"
    "pcall = function(...) return pass(pack(pcall0(...))) end\n"
    "xpcall = function(...) return pass(pack(xpcall0(...))) end\n"
    "coroutine.resume = function(...) return pass(pack(resume0(...))) end\n";

static void open_lib(lua_State *L, const char *name, lua_CFunction open) {
    luaL_requiref(L, name, open, 1);
    lua_pop(L, 1);
}

lua_State *port_lua_new(const char *mod_id) {
    lua_State *L = luaL_newstate();
    struct LuaMod *m;
    static const char *const drop_base[] = {"dofile", "loadfile", "load", NULL};
    int i;
    if (!L)
        return NULL;
    m = calloc(1, sizeof(*m));
    if (!m) {
        lua_close(L);
        return NULL;
    }
    snprintf(m->id, sizeof(m->id), "%s", mod_id ? mod_id : "?");
    m->ticks = BUDGET_TICKS;
    *(struct LuaMod **)lua_getextraspace(L) = m;   // new coroutines copy the extra space
    open_lib(L, LUA_GNAME, luaopen_base);
    open_lib(L, LUA_STRLIBNAME, luaopen_string);
    open_lib(L, LUA_TABLIBNAME, luaopen_table);
    open_lib(L, LUA_MATHLIBNAME, luaopen_math);
    open_lib(L, LUA_COLIBNAME, luaopen_coroutine);
    open_lib(L, LUA_UTF8LIBNAME, luaopen_utf8);
    for (i = 0; drop_base[i]; i++) {
        lua_pushnil(L);
        lua_setglobal(L, drop_base[i]);
    }
    lua_getglobal(L, LUA_STRLIBNAME);
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);
    if (luaL_loadbuffer(L, kGuard, sizeof(kGuard) - 1, "=guard") != LUA_OK) {
        port_lua_close(L);
        return NULL;
    }
    lua_pushcfunction(L, c_tripped);
    lua_call(L, 1, 0);
    lua_sethook(L, count_hook, LUA_MASKCOUNT, HOOK_EVERY);   // coroutines made later copy the hook
    return L;
}

void port_lua_close(lua_State *L) {
    struct LuaMod *m;
    if (!L)
        return;
    m = mod_of(L);
    lua_close(L);
    free(m);
}

void port_lua_budget_reset(lua_State *L) {
    struct LuaMod *m = mod_of(L);
    if (m) {
        m->ticks = BUDGET_TICKS;
        m->tripped = 0;
    }
}

int port_lua_run_file(lua_State *L, const char *path, char *err, int errcap) {
    char name[256];
    const char *base = path, *p;
    FILE *f;
    char *text;
    long len;
    int rc;
    for (p = path; *p; p++)
        if (*p == '/' || *p == '\\')
            base = p + 1;
    snprintf(name, sizeof(name), "@%s", base);
    f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errcap, "%s: cannot open the file", base);
        return -1;
    }
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = malloc(len > 0 ? len : 1);
    if (!text || (len > 0 && fread(text, 1, len, f) != (size_t)len)) {
        fclose(f);
        free(text);
        snprintf(err, errcap, "%s: cannot read the file", base);
        return -1;
    }
    fclose(f);
    port_lua_budget_reset(L);
    rc = luaL_loadbufferx(L, text, len, name, "t");   // text only: no precompiled chunks
    free(text);
    if (rc == LUA_OK)
        rc = lua_pcall(L, 0, LUA_MULTRET, 0);
    if (rc != LUA_OK) {
        snprintf(err, errcap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "error");
        lua_pop(L, 1);
        return -1;
    }
    return 0;
}

int port_lua_eval_file(const char *path) {
    lua_State *L = port_lua_new("eval");
    char err[512];
    int top, i;
    if (!L) {
        fprintf(stderr, "lua: out of memory\n");
        return 1;
    }
    top = lua_gettop(L);
    if (port_lua_run_file(L, path, err, sizeof(err))) {
        fprintf(stderr, "lua: %s\n", err);
        port_lua_close(L);
        return 1;
    }
    for (i = top + 1; i <= lua_gettop(L); i++)
        printf("%s\n", luaL_tolstring(L, i, NULL)), lua_pop(L, 1);
    fflush(stdout);
    port_lua_close(L);
    return 0;
}
