// Scenes in Lua (port_scenes.h).
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "third_party/lua/lua.h"
#include "third_party/lua/lauxlib.h"
#include "port_lua.h"
#include "port_mod_text.h"
#include "port_scenes.h"
#include "port_mods.h"
#include "port_start.h"

// The game's event flags and counters (src/field/map_objects.c), indexed by event id.
uint32_t event_flag_get(uint16_t id);
void event_flag_set(uint16_t id);
void event_flag_clear(uint16_t id);
uint32_t event_counter_get(uint16_t id);
void event_counter_set(uint16_t id, uint8_t val);

#define MAX_SCENES 1024
#define BUF 64

struct Scene {
    lua_State *L;      // the mod's state
    int fn;            // the scene function (registry ref)
    uint16_t id;       // the game script it replaces
    char mod[64];
};

struct Run {
    int active, sent, done;
    uint16_t id;
    struct Scene *scene;
    lua_State *co;     // the coroutine
    int co_ref;
    int nargs;         // arguments of the next resume (the scene object, the first time)
    uint8_t buf[BUF];
    int len, at;
    uint16_t expect;   // the read position the next byte comes from, if the engine did not jump
    int has_expect, jumped;
};

static void run_end_any(void);
static struct Scene sScenes[MAX_SCENES];
static int sCount;
static struct Run sRun;
static FILE *sLog;

// ---------------------------------------------------------------- the scene API, in Lua over the C functions
// C (the upvalue table): emit(op, bytes...) writes one command; line(key) the mod's line id; bank() its text bank
// byte; flag / set_flag / counter / set_counter the game's event state. Commands the engine jumps with (the read
// position) are refused: the flow is the scene's.
static const char kSceneApi[] =
    "local C = ...\n"
    "local S = {}\n"
    "S.__index = S\n"
    "local DIRS = {north = 0, south = 1, west = 2, east = 3}\n"
    "local FLOW = {[0x06] = 'End', [0x19] = 'Goto_Event (use s:goto_event)', [0x2E] = 'a jump', [0x2F] = 'a jump',\n"
    "  [0x30] = 'a jump', [0x4A] = 'a jump', [0x4B] = 'a jump', [0x4C] = 'a jump', [0x4D] = 'a jump',\n"
    "  [0x4E] = 'a jump', [0x4F] = 'a jump', [0x50] = 'a jump', [0x51] = 'a jump', [0x52] = 'a jump',\n"
    "  [0x5B] = 'a jump', [0x5C] = 'a jump', [0x78] = 'a race (it jumps)', [0x7B] = 'a jump', [0x88] = 'a jump',\n"
    "  [0x31] = 'a yes/no (it jumps)', [0x32] = 'a yes/no (it jumps)', [0x01] = 'a message (use s:say or s:say_game)'}\n"
    "local function byte(v, what)\n"
    "  if math.type(v) ~= 'integer' or v < 0 or v > 255 then error(what .. ' must be a whole number 0-255', 3) end\n"
    "  return v\n"
    "end\n"
    "local function dir(d)\n"
    "  local v = DIRS[d]\n"
    "  if not v then error('direction must be north, south, west or east, not ' .. tostring(d), 3) end\n"
    "  return v\n"
    "end\n"
    "local function send(...) C.emit(...) coroutine.yield() end\n"
    "function S:cmd(op, ...)\n"
    "  byte(op, 'the command')\n"
    "  if FLOW[op] then error(string.format('command 0x%02X is %s: not with s:cmd', op, FLOW[op]), 2) end\n"
    "  local t = {...}\n"
    "  for i = 1, #t do byte(t[i], 'argument ' .. i) end\n"
    "  send(op, ...)\n"
    "end\n"
    "function S:say_game(bank, id)\n"
    "  if math.type(bank) ~= 'integer' or bank < 0 or bank > 15 then error('bank must be 0-15', 2) end\n"
    "  if math.type(id) ~= 'integer' or id < 0 or id > 0xFFFF then error('id must be 0-65535', 2) end\n"
    "  if not C.game_line(bank, id) then error('no line ' .. id .. ' in bank ' .. bank .. ' of the game', 2) end\n"
    "  send(0x01, bank + 2, id >> 8, id & 0xFF)\n"
    "end\n"
    "local function say_key(key)\n"
    "  local id = C.line(key)\n"
    "  if not id then error('no line \"' .. tostring(key) .. '\" in the mod\\'s messages.txt', 3) end\n"
    "  send(0x01, C.bank(), id >> 8, id & 0xFF)\n"
    "end\n"
    "function S:say(key) say_key(key) end\n"
    "function S:ask(key)\n"
    "  if key ~= nil then say_key(key) end\n"
    "  send(0x31, 0x10)\n"
    "  return not C.jumped()\n"
    "end\n"
    "function S:battle(id, mode, post)\n"
    "  if math.type(id) ~= 'integer' or id < 0 or id > 65535 then error('the battle must be a whole number 0-65535', 2) end\n"
    "  local m, p = byte(mode or 1, 'the mode flags'), byte(post or 0, 'the post-battle flags')\n"
    "  if id > 255 then send(0x89, id >> 8, id & 0xFF, m, p) else send(0x33, id, m, p) end\n"
    "  return C.result() == 1\n"
    "end\n"
    "function S:move_player(d, n)\n"
    "  local v = dir(d)\n"
    "  n = n or 1\n"
    "  if math.type(n) ~= 'integer' or n < 1 or n > 60 then error('steps must be 1-60', 2) end\n"
    "  local steps = {}\n"
    "  while n > 0 do local k = math.min(n, 15); steps[#steps + 1] = v << 4 | k; n = n - k end\n"
    "  while #steps < 4 do steps[#steps + 1] = 0xFF end\n"
    "  send(0x10, table.unpack(steps))\n"
    "end\n"
    "function S:face_player(d) send(0x0D, dir(d)) end\n"
    "function S:wait(frames)\n"
    "  if math.type(frames) ~= 'integer' or frames < 0 then error('frames must be a whole number', 2) end\n"
    "  while frames > 0 do local k = math.min(frames, 255); send(0x04, k); frames = frames - k end\n"
    "end\n"
    "local FADES = {to_black = 0x07, from_black = 0x08, to_white = 0x09, from_white = 0x0A}\n"
    "function S:fade(kind, frames)\n"
    "  local op = FADES[kind]\n"
    "  if not op then error('fade must be to_black, from_black, to_white or from_white', 2) end\n"
    "  send(op, byte(frames or 16, 'frames'))\n"
    "end\n"
    "function S:goto_event(id)\n"
    "  if math.type(id) ~= 'integer' or id < 0 or id > 0xFFFF then error('id must be 0-65535', 2) end\n"
    "  send(0x19, id >> 8, id & 0xFF)\n"
    "end\n"
    "function S:warp(area, x, y, d)\n"
    "  if math.type(area) ~= 'integer' or area < 0 or area > 65534 then error('area must be 0-65534', 2) end\n"
    "  local v = dir(d or 'south')\n"
    "  if area > 255 then send(0x0B, area & 0xFF, 0xFE, area >> 8, byte(x, 'x'), byte(y, 'y'))\n"
    "  else send(0x0B, area, 0, 0, byte(x, 'x'), byte(y, 'y')) end\n"
    "  send(0x0D, v)\n"
    "end\n"
    "function S:name_entry() send(0x71) end\n"
    "function S:flag(id) return C.flag(id) end\n"
    "function S:set_flag(id, v) C.set_flag(id, v) end\n"
    "function S:counter(id) return C.counter(id) end\n"
    "function S:set_counter(v, id) C.set_counter(v, id) end\n"
    "function S:give_medalia(t, l) return C.give_medalia(t, l) end\n"
    "return S\n";

static int event_id(lua_State *L, int arg) {
    lua_Integer v = luaL_checkinteger(L, arg);
    luaL_argcheck(L, v >= 0 && v <= 0xFFFF, arg, "event id must be 0-65535");
    return (int)v;
}

static int c_emit(lua_State *L) {
    int n = lua_gettop(L), i;
    if (!sRun.active || !sRun.co)
        return luaL_error(L, "a command outside a running scene");
    for (i = 1; i <= n; i++) {
        lua_Integer v = luaL_checkinteger(L, i);
        if (sRun.len >= BUF)
            return luaL_error(L, "command too long");
        sRun.buf[sRun.len++] = (uint8_t)v;
    }
    return 0;
}

const char *port_ui_lang_code(void); // port_text.c

// The line in one language's table (port_lines[code][key]) on top, or 0.
static int line_in(lua_State *L, const char *code) {
    lua_getfield(L, LUA_REGISTRYINDEX, "port_lines");
    lua_getfield(L, -1, code);
    if (lua_istable(L, -1)) {
        lua_pushvalue(L, 1);
        lua_gettable(L, -2);
        if (!lua_isnil(L, -1))
            return 1;
        lua_pop(L, 1);
    }
    lua_pop(L, 2);
    return 0;
}

// s:say's key: the language shown, else en-US, else the mod's first language (port_langs, in name order).
static int c_line(lua_State *L) {
    int i, n;
    if (line_in(L, port_ui_lang_code()) || line_in(L, "en-US"))
        return 1;
    lua_getfield(L, LUA_REGISTRYINDEX, "port_langs");
    n = lua_istable(L, -1) ? (int)lua_rawlen(L, -1) : 0;
    for (i = 1; i <= n; i++) {
        const char *code;
        lua_rawgeti(L, -1, i);
        code = lua_tostring(L, -1);
        lua_pop(L, 1);
        if (code && line_in(L, code))
            return 1;
    }
    lua_pushnil(L);
    return 1;
}

static int c_bank(lua_State *L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "port_bank");
    return 1;
}

static int c_flag(lua_State *L) {
    lua_pushboolean(L, event_flag_get((uint16_t)event_id(L, 1)) != 0);
    return 1;
}

static int c_set_flag(lua_State *L) {
    uint16_t id = (uint16_t)event_id(L, 1);
    if (lua_toboolean(L, 2))
        event_flag_set(id);
    else
        event_flag_clear(id);
    return 0;
}

int port_medalia_on(void);                                // port_medalia.c
int port_medalia_give(uint32_t type, uint32_t level);
int port_medalia_type_of(const char *name);

// s:give_medalia(type, level): true when given; false when the 30 are full or the ruleset has no Medalia
static int c_give_medalia(lua_State *L) {
    int type = lua_type(L, 1) == LUA_TSTRING ? port_medalia_type_of(lua_tostring(L, 1))
               : lua_isinteger(L, 1)          ? (int)lua_tointeger(L, 1)
                                              : -1;
    lua_Integer level = luaL_optinteger(L, 2, 0);
    if (type < 0 || type > 7)
        return luaL_error(L, "the type must be strike, berserk, shoot, aim, defend, heal, support, interrupt or 0-7");
    if (level < 0 || level > 80)
        return luaL_error(L, "the level must be 0-80");
    lua_pushboolean(L, port_medalia_on() && port_medalia_give((uint32_t)type, (uint32_t)level) > 0);
    return 1;
}

static int c_counter(lua_State *L) {
    int id = lua_isnoneornil(L, 1) ? (sRun.active ? sRun.id : -1) : event_id(L, 1);
    if (id < 0)
        return luaL_error(L, "s:counter() without an id outside a scene");
    lua_pushinteger(L, event_counter_get((uint16_t)id));
    return 1;
}

static int c_set_counter(lua_State *L) {
    lua_Integer v = luaL_checkinteger(L, 1);
    int id = lua_isnoneornil(L, 2) ? (sRun.active ? sRun.id : -1) : event_id(L, 2);
    luaL_argcheck(L, v >= 0 && v <= 7, 1, "a counter is 0-7");
    if (id < 0)
        return luaL_error(L, "s:set_counter() without an id outside a scene");
    event_counter_set((uint16_t)id, (uint8_t)v);
    return 0;
}

// mod.scenes:replace(id, fn): kept in load order; the last one of an id whose mod plays in the save's ruleset runs
static int c_replace(lua_State *L) {
    int id = event_id(L, 2);
    struct Scene *sc;
    luaL_checktype(L, 3, LUA_TFUNCTION);
    if (sCount >= MAX_SCENES)
        return luaL_error(L, "more than %d scenes", MAX_SCENES);
    sc = &sScenes[sCount++];
    lua_pushvalue(L, 3);
    sc->fn = luaL_ref(L, LUA_REGISTRYINDEX);
    sc->L = L;
    sc->id = (uint16_t)id;
    lua_getfield(L, LUA_REGISTRYINDEX, "port_mod_id");
    snprintf(sc->mod, sizeof(sc->mod), "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
    lua_pop(L, 1);
    return 0;
}

static int c_game_line(lua_State *L); // below

// The last command jumped (the read position is not the one after its bytes): a yes/no box answered "no".
static int c_jumped(lua_State *L) {
    lua_pushboolean(L, sRun.jumped);
    return 1;
}

// The last Robattle's (or minigame's) result: 1 won, 2 lost.
static int c_result(lua_State *L) {
    lua_pushinteger(L, port_field_scene_result());
    return 1;
}

void port_scenes_setup(lua_State *L, const char *mod_id, int text_bank) {
    static const luaL_Reg c_funcs[] = {{"emit", c_emit}, {"line", c_line}, {"bank", c_bank}, {"game_line", c_game_line}, {"flag", c_flag},
                                       {"jumped", c_jumped}, {"result", c_result},
                                       {"set_flag", c_set_flag}, {"counter", c_counter}, {"give_medalia", c_give_medalia},
                                       {"set_counter", c_set_counter}, {NULL, NULL}};
    lua_pushstring(L, mod_id);
    lua_setfield(L, LUA_REGISTRYINDEX, "port_mod_id");
    lua_pushinteger(L, text_bank);
    lua_setfield(L, LUA_REGISTRYINDEX, "port_bank");
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "port_lines");
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "port_langs");
    if (luaL_loadbufferx(L, kSceneApi, sizeof(kSceneApi) - 1, "=scene_api", "t") != LUA_OK) {
        fprintf(stderr, "scenes: %s\n", lua_tostring(L, -1));
        lua_pop(L, 1);
        lua_newtable(L);
    } else {
        luaL_newlib(L, c_funcs);
        if (lua_pcall(L, 1, 1, 0) != LUA_OK) {
            fprintf(stderr, "scenes: %s\n", lua_tostring(L, -1));
            lua_pop(L, 1);
            lua_newtable(L);
        }
    }
    lua_setfield(L, LUA_REGISTRYINDEX, "port_scene_meta");
    // the mod table: mod.id, mod.scenes:replace
    lua_newtable(L);
    lua_pushstring(L, mod_id);
    lua_setfield(L, -2, "id");
    lua_newtable(L);
    lua_pushcfunction(L, c_replace);
    lua_setfield(L, -2, "replace");
    lua_setfield(L, -2, "scenes");
}

void port_scenes_set_line(lua_State *L, const char *lang, const char *key, int line) {
    lua_getfield(L, LUA_REGISTRYINDEX, "port_lines");
    lua_getfield(L, -1, lang);
    if (!lua_istable(L, -1)) { // a new language: its table, and its code at the end of port_langs
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, -3, lang);
        lua_getfield(L, LUA_REGISTRYINDEX, "port_langs");
        lua_pushstring(L, lang);
        lua_rawseti(L, -2, (lua_Integer)lua_rawlen(L, -2) + 1);
        lua_pop(L, 1);
    }
    lua_pushinteger(L, line);
    lua_setfield(L, -2, key);
    lua_pop(L, 2);
}

int port_scenes_count_of(const char *mod) {
    int i, n = 0;
    for (i = 0; i < sCount; i++)
        n += !strcmp(sScenes[i].mod, mod);
    return n;
}

void port_scenes_drop_mod(const char *mod) {
    int i, k = 0;
    if (sRun.active && sRun.scene && !strcmp(sRun.scene->mod, mod))
        run_end_any();
    for (i = 0; i < sCount; i++)
        if (strcmp(sScenes[i].mod, mod))
            sScenes[k++] = sScenes[i];
    sCount = k;
}

int port_scenes_total(void) {
    return sCount;
}

void port_scene_at(int i, uint16_t *id, const char **mod) {
    *id = sScenes[i].id;
    *mod = sScenes[i].mod;
}

void port_scenes_clear(void) {
    if (sRun.co_ref && sRun.scene)
        luaL_unref(sRun.scene->L, LUA_REGISTRYINDEX, sRun.co_ref);
    memset(&sRun, 0, sizeof(sRun));
    sCount = 0;   // the states (and their refs) are closed by their owners
}

// ---------------------------------------------------------------- running a scene
static void run_end(void);
static void run_end_any(void) {
    run_end();
}

static void run_end(void) {
    if (sRun.co_ref && sRun.scene)
        luaL_unref(sRun.scene->L, LUA_REGISTRYINDEX, sRun.co_ref);
    memset(&sRun, 0, sizeof(sRun));
}

static int run_start(uint16_t id) {
    int i;
    lua_State *L;
    for (i = sCount - 1; i >= 0 && (sScenes[i].id != id || !port_mods_scene_allowed(sScenes[i].mod)); i--)
        ;
    if (i < 0)
        return 0;
    L = sScenes[i].L;
    memset(&sRun, 0, sizeof(sRun));
    sRun.scene = &sScenes[i];
    sRun.id = id;
    sRun.co = lua_newthread(L);
    sRun.co_ref = luaL_ref(L, LUA_REGISTRYINDEX);   // keeps the coroutine alive
    lua_rawgeti(sRun.co, LUA_REGISTRYINDEX, sScenes[i].fn);
    lua_newtable(sRun.co);                            // the scene object, s
    lua_getfield(sRun.co, LUA_REGISTRYINDEX, "port_scene_meta");
    lua_setmetatable(sRun.co, -2);
    sRun.nargs = 1;
    sRun.active = 1;
    return 1;
}

// Resumes the scene until it writes a command or ends. 0 = nothing (an error before any command: the game's script
// plays instead).
static int run_fill(void) {
    int guard;
    sRun.len = sRun.at = 0;
    if (sRun.done)
        return 0;
    port_lua_budget_reset(sRun.co);   // one budget for each byte the game reads, however many yields
    for (guard = 0; guard < 64 && !sRun.len; guard++) {
        int nres = 0, rc;
        rc = lua_resume(sRun.co, NULL, sRun.nargs, &nres);
        sRun.nargs = 0;
        if (rc == LUA_YIELD) {
            lua_pop(sRun.co, nres);
            continue;
        }
        if (rc != LUA_OK) {
            const char *msg = lua_tostring(sRun.co, -1) ? lua_tostring(sRun.co, -1) : "error";
            fprintf(stderr, "scene %u of mod %s: %s\n", sRun.id, sRun.scene->mod, msg);
            port_mods_scene_error(sRun.scene->mod, msg);
            if (!sRun.sent) {
                sRun.done = 1;
                return 0;
            }
        }
        sRun.len = 0;
        sRun.buf[sRun.len++] = 0x06;   // the end (the scene returned, or failed midway)
        sRun.done = 1;
    }
    sRun.sent = 1;
    return sRun.len;
}

int port_scene_byte(uint16_t id, uint16_t *pos, uint8_t *out) {
    if (!sCount)
        return 0;
    if (*pos == 0) {   // a script starting
        if (sRun.active)
            run_end();
        if (!run_start(id))
            return 0;
    }
    if (!sRun.active || sRun.id != id)
        return 0;
    if (sRun.has_expect)
        sRun.jumped = *pos != sRun.expect;
    if (sRun.at >= sRun.len && !run_fill()) {
        if (!sRun.sent) {   // nothing sent: the game's script reads on, from here
            run_end();
            return 0;
        }
        sRun.buf[0] = 0x06, sRun.len = 1, sRun.at = 0;
    }
    *out = sRun.buf[sRun.at++];
    port_script_log(id, *pos, *out);
    (*pos)++;
    sRun.expect = *pos, sRun.has_expect = 1;
    return 1;
}

void port_script_log_open(const char *path) {
    sLog = fopen(path, "w");
}

void port_script_log(uint16_t id, uint16_t pos, uint8_t b) {
    if (sLog) {
        fprintf(sLog, "%04X %04X %02X\n", id, pos, b);
        fflush(sLog);
    }
}

// A line of the game's bank (0-15) exists: its entry and the ones before it point into the image or its text.
extern uint32_t gPortImageSize;
extern const uint32_t gPortGameTextBase;
extern const uint32_t *PTR32 const *PTR32 const gTextBankTables[];
static int text_addr_ok(uint32_t v) {
    return (v >= 0x08000000u && v - 0x08000000u < gPortImageSize) || (v >= gPortGameTextBase && v - gPortGameTextBase < 0x400000u);
}
static int c_game_line(lua_State *L) {
    lua_Integer bank = luaL_checkinteger(L, 1), id = luaL_checkinteger(L, 2), i;
    const uint32_t *PTR32 const *t;
    int ok = bank >= 0 && bank < 16 && id >= 0 && id <= 0xFFFF;
    if (ok) {
        t = gTextBankTables[bank];
        ok = text_addr_ok((uint32_t)(uintptr_t)t);
        for (i = 0; ok && i <= id; i++)
            ok = text_addr_ok((uint32_t)(uintptr_t)t[i]);
    }
    lua_pushboolean(L, ok);
    return 1;
}

// ---------------------------------------------------------------- --scene-test
int port_scenes_test_load(const char *dir) {
    char path[1024], err[512], line[1200];
    lua_State *L = port_lua_new("test");
    FILE *f;
    int bank = PORT_MOD_TEXT_BANK0;
    if (!L)
        return -1;
    port_scenes_setup(L, "test", bank);    // the mod table on the stack
    snprintf(path, sizeof(path), "%s/messages.txt", dir);
    f = fopen(path, "rb");
    while (f && fgets(line, sizeof(line), f)) {
        char *eq = strstr(line, " = "), *end;
        int id;
        if (!eq || line[0] == '#')
            continue;
        *eq = 0;
        end = eq + 3 + strlen(eq + 3);
        while (end > eq + 3 && (end[-1] == '\n' || end[-1] == '\r'))
            *--end = 0;
        id = port_mod_text_add(bank, eq + 3, err, sizeof(err));
        if (id < 0) {
            fprintf(stderr, "scene test: messages.txt: %s: %s\n", line, err);
            fclose(f);
            return -1;
        }
        port_scenes_set_line(L, "en-US", line, id);
    }
    if (f)
        fclose(f);
    snprintf(path, sizeof(path), "%s/main.lua", dir);
    if (port_lua_run_file(L, path, err, sizeof(err))) {
        fprintf(stderr, "scene test: %s\n", err);
        return -1;
    }
    if (!lua_isfunction(L, -1)) {
        fprintf(stderr, "scene test: main.lua must return a function\n");
        return -1;
    }
    lua_pushvalue(L, -2);   // the mod table
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        fprintf(stderr, "scene test: %s\n", lua_tostring(L, -1));
        return -1;
    }
    lua_pop(L, 1);
    fprintf(stderr, "scene test: %d scenes\n", sCount);
    return 0;
}
