// Robattles in mods (docs/MODS.md, "Robattles"): a mod's battles/NNN.json changes the game's battle NNN (0-255, the
// id scripts and s:battle use, and the area's random groups) while the open save's ruleset is one of the mod's. What
// the file leaves out stays as the game has it. Races read the game's records (their rivals are not battles).
#ifndef PORT_MOD_BATTLES_H
#define PORT_MOD_BATTLES_H
#include <stdint.h>

#define PORT_BATTLES 65536 // ids 0-65535: past 255 the port's own Robattle command (0x89, 2-byte id)
#define PORT_GAME_BATTLES 246 // the game's battles 0-245; 246-255 are a mod's new battles, given whole
#define PORT_BATTLE_BYTES 0x28 // struct BattleWork's first 0x28 bytes: 4 of the battle, 12 per opponent (3)

// Reads mod_dir/battles (if any) for mod mod_id: each NNN.json is parsed and checked. 0 = ok; -1 = error in err.
int port_mod_battles_load(const char *mod_dir, const char *mod_id, char *err, int errlen);
int port_mod_battles_count(const char *mod_id);
// After the mod's Medals are read: an opponent's new Medal (030 on) is one of the mod's. 0 ok; -1 err.
int port_mod_battles_check_medals(const char *mod_id, char *err, int errlen);
// The battle's opponent i Medal: the record has its low byte (low); a mod's new Medal gives the whole id.
uint32_t port_opp_medal(uint32_t i, uint32_t low);
void port_opp_medal_set(uint32_t i, int id);
void port_mod_battles_drop(const char *mod_id);
// The open save's ruleset: a mod's ruleset uses its battles, any other ruleset the game's.
void port_mod_battles_apply(const char *ruleset);
// The record battle id starts from: game is the game's (or NEW GAME+'s) record; the applied mod's when it has one.
// For a new battle (246-255) game is NULL: the mod's record, or NULL when the applied mod has none.
const uint8_t *port_mod_battle(uint32_t id, const uint8_t *game);
// After the mod's lines are read (its text bank): every battle's "speaker" keys are lines of the mod, its name one
// line of 17 characters at most. 0 ok; -1 err.
int port_mod_battles_check_lines(const char *mod_id, int bank, char *err, int errlen);
// The battle that started last, with a "speaker": its line before, after, and name (18 bytes, FE-ended); else the
// game's (game, by the battle's message).
const void *port_mod_battle_line(const void *game);
const void *port_mod_battle_after(const void *game);
const uint8_t *port_mod_battle_name(const uint8_t *game);
// A battle past 255 (port command 0x89, s:battle, --battle): the id prebattle uses for the next fixed battle; -1
// none (the game's 1-byte battle_id).
void port_battle_wide_set(int id);
int port_battle_wide(void);
// battle id (246-255) has no record here: the log says so, and the game plays battle 0.
void port_log_battle_missing(uint32_t id);
// Medalia: a battle of the mod with a "medalia" prize (its id + 1, 0 none); the last battle's prize (1, else 0)
int port_mod_battles_has_medalia(const char *mod_id);
int port_mod_battle_prize(int *type, int *level);

#endif
