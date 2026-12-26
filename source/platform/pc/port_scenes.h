// Scenes in Lua: a mod replaces a game script with a Lua function (mod.scenes:replace(id, fn)). The engine reads
// every script byte through read_map_script_byte (src/field/map_script.c); when the script starting has a scene,
// those bytes come from the scene instead. The scene is a coroutine: each call (s:say, s:move_player, ...) writes
// one command and yields, the game's own C carries the command out, and the coroutine goes on when the engine asks
// for the next byte. Decisions (if, loops) are Lua's, reading the game's state (s:flag, s:counter).
#ifndef PORT_SCENES_H
#define PORT_SCENES_H
#include <stdint.h>

typedef struct lua_State lua_State;

// The hook of read_map_script_byte: 1 and the byte in *out (and *pos advanced) when it comes from a scene; 0 = read
// the game's script. A read at position 0 is a script starting: the scene of that id (if any) starts there.
int port_scene_byte(uint16_t id, uint16_t *pos, uint8_t *out);

// --script-log FILE (tests): every byte the engine reads, "id pos byte" in hex, one a line.
void port_script_log_open(const char *path);
void port_script_log(uint16_t id, uint16_t pos, uint8_t b);

// A mod's Lua state ready for scenes: the scene API (s:...) and the mod table (mod.scenes, mod.id). text_bank is the
// bank byte of the mod's lines (PORT_MOD_TEXT_BANK0 + n), or -1 when it has none. Pushes the mod table.
void port_scenes_setup(lua_State *L, const char *mod_id, int text_bank);

// The mod's line `key` in language `lang` (lang/<lang>/messages.txt) is line `line` of its text bank. s:say picks
// the language shown, else en-US, else the mod's first language set here.
void port_scenes_set_line(lua_State *L, const char *lang, const char *key, int line);

int port_scenes_count_of(const char *mod);   // the scenes a mod registered
void port_scenes_drop_mod(const char *mod);  // forgets them (a mod that failed, or --mod-check's)
int port_scenes_total(void);
void port_scene_at(int i, uint16_t *id, const char **mod); // in load order

// Forgets every scene (before the mods are applied again).
void port_scenes_clear(void);

// --scene-test DIR (tests): DIR/main.lua and DIR/messages.txt as a mod. 0 ok; -1 with the error on stderr.
int port_scenes_test_load(const char *dir);

#endif
