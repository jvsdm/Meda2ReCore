// A mod ruleset's "start" (docs/MODS.md, "start"): how a NEW GAME of the ruleset begins. The game's C asks here at
// new_game_init (map, name, scene), slots_finish and the name entry (name entry first), resolve_sprite_sheet_id
// (the player's sheet). The game's rulesets and CUSTOM have no start: port_start() is NULL for them.
#ifndef PORT_START_H
#define PORT_START_H
#include <stdint.h>

struct PortModStart;
const struct PortModStart *port_start(void); // the open save's ruleset's start, or NULL
void port_start_new_game(void);   // new_game_init: the start's place and name, its scene pending; logs "port: start"
void port_start_tick(void);       // each frame: the pending scene, once the player has walked the field 10 frames
int port_field_scene_result(void); // the last Robattle's or minigame's result: 1 won, 2 lost
void port_field_run_script(int id); // map script id starts, as stepping on its object (port_main.c's --run-script)
// forgets a start half done (its name entry or its scene, then a soft reset): slots_finish calls it first
void port_start_reset(void);
// --playtest: the new game starts at area, tile x, y, with no name entry and no scene (the Studio's Play)
void port_start_playtest(int area, int x, int y);
// name entry first: slots_finish asks port_start_name_first_begin() (1: it opened the name entry); the name entry
// offers port_start_offered_name() (NULL: the game's) and, while port_start_name_first(), hands the typed name to
// port_start_name_done() and starts the new game; new_game_init then keeps that name.
int port_start_name_first_begin(void);
int port_start_name_first(void);
const uint8_t *port_start_offered_name(void);
void port_start_name_done(const uint8_t *name);
int port_start_sheet(void); // the start's player sprite sheet, or -1

#endif
