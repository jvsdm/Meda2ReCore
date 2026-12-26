// The Lua 5.4 a mod's code runs in (platform/pc/third_party/lua, MIT). One state per mod, in a sandbox: base (without
// dofile, loadfile, load), string (without dump), table, math, coroutine and utf8; no io, os, package or debug.
// Each run is bounded by an instruction limit, so an endless loop ends in an error instead of freezing the game.
#ifndef PORT_LUA_H
#define PORT_LUA_H

typedef struct lua_State lua_State;

// A new sandboxed state for the mod `mod_id` (its name in the error lines). NULL when out of memory.
lua_State *port_lua_new(const char *mod_id);
void port_lua_close(lua_State *L);

// Gives the state (and every coroutine it made) a fresh instruction budget: call before each run or resume.
void port_lua_budget_reset(lua_State *L);

// Loads and runs the Lua file `path` (its name, not the folder, in the error lines). The values it returns stay on
// the stack. 0 = ok; -1 = error, with "file:line: reason" in err.
int port_lua_run_file(lua_State *L, const char *path, char *err, int errcap);

// --lua-eval FILE (tests): runs FILE in a sandbox and prints what it returns. The exit code: 0 ok, 1 error.
int port_lua_eval_file(const char *path);

#endif
