// Mods (docs/MODS.md): mods/<id>/manifest.json + bots/<key>.json, read at boot (port_mods_load), checked from the
// command line (--mod-check). A mod with an error stays off, with its message (the options' MODS tab shows it).
#ifndef GUARD_PORT_MODS_H
#define GUARD_PORT_MODS_H

#include "ptr32.h"
#include <stdint.h>

#define PORT_MOD_LANGS 64     // languages of a name: 0 en-US, 1 pt-BR, 2 es, 3 ja, then the mods' others as they are read
#define PORT_MOD_NAMES 5      // the bot, head, right arm, left arm, legs
#define PORT_MOD_MAX_SHOPS 15 // the game's shops
#define PORT_MOD_MAX_ENC 16
#define PORT_MOD_NAME_MAX 14  // characters of a name: the game's longest ("PSYCHO MISSILE")
#define PORT_MOD_NAME_ENC 15  // its bytes, 0xFE included: what the screens copy (a kana stretch takes 2 more, 0xF6)
#define PORT_MOD_AREAS 65535  // area ids: the game's 0-191 (data/maps), a mod's new areas 192-65534 (port_mod_maps.c)

struct PortModEncounter {
    int area, from_phase, chance, level;
};

struct PortModRig; // a bot's own skeleton (port_mod_rig.c)

struct PortModBot {
    char key[32];                                 // bots/<key>.json (lower case, '-' and ' ' as '_')
    int base;                                     // the game's bot whose skeleton, drawings and moves it uses
    uint8_t stats[4][16];                         // the four part records (the base's, then the file's fields)
    char *names[PORT_MOD_LANGS][PORT_MOD_NAMES];  // UTF-8; NULL = the en-US one
    uint16_t palette[16];                         // GBA colours (5 bits per channel)
    int has_palette;
    int shops[PORT_MOD_MAX_SHOPS], shop_count;    // shop numbers that sell it
    struct PortModEncounter enc[PORT_MOD_MAX_ENC];
    int enc_count;
    int slot;                                     // its bot id in this run (port_mods_apply), -1 none
    uint8_t *art[64];                             // its own pictures by skeleton node (bots/<key>/art: 4bpp tiles), NULL = the base's
    uint16_t art_size[64];
    int art_count;
    int8_t pivot[64][2];                          // "pivots": px right, down its turning point is from the base's, by node
    struct PortModRig *rig;                       // "rig": its own skeleton and pictures of any size, NULL = the base's
    uint8_t *form_art[64];                        // its own pictures of the form (bots/<key>/art/form_*), by node
    uint16_t form_art_size[64];
    int form;                                     // Medachange: the game's form (1-53) it borrows the picture of, 0 none
    uint8_t form_legs[6];                         // the form's legs (gNaviFormLegs row) under the mod's fields
    uint8_t drives[3][11];                        // Drives A, B, C (gNaviDrives rows) under the mod's fields
    uint8_t drive_mf[3];                          // medachange.drives.<d>.mf: Medaforce it costs (0-80); unset = the form's
    uint8_t anim_set[4], anim[4];                 // parts.<p>.anim: the move it plays (gPartAnimSkill); unset = base's
    char anim_name[4][32];                        // ... by the mod's anim/seq name (resolved once the moves are read)
    char drive_anim_name[3][32];                  // medachange.drives.<d>.anim by name
};

// A mod bot's Medachange for the battle (port_mods_apply.c), by the legs' part id: the legs / Drive k it uses, NULL
// for a bot that is not a mod's with one (the form's own then).
const uint8_t *port_mods_form_legs(uint32_t legs_id);
const uint8_t *port_mods_form_drive(uint32_t legs_id, uint32_t k);
int port_mods_has_form(uint32_t legs_id);
const uint8_t *port_mods_form_mf(uint32_t legs_id); // its Drives' Medaforce costs (3), NULL as above
#define PORT_FORM_COUNT 53
extern const uint8_t gPortDriveMf[PORT_FORM_COUNT][3]; // the game's forms' (port_medachange.c)
// The bot id of a mod bot by key in this run (its slot), -1 none (port_mods_apply.c)
int port_mods_slot_of(const char *key);
// The battle draws a Medachange form (part id form_id) for the bot whose legs are legs_id (battle_hud.c): the mod
// bot's own pictures of the form go to that drawing (port_mods_art).
void port_mods_form_drawn(uint32_t form_id, uint32_t legs_id);

// bots/<key>/art/<part>_<n>.png of a bot already read (port_mod_art.c): 0, or -1 and err says why.
int port_mod_art_read(const char *mod_dir, struct PortModBot *b, char *err, int errlen);
// A mod bot's own picture of a skeleton node while the sprite engine loads part part_id (port_mods_apply.c), NULL none.
const uint8_t *port_mods_art(uint32_t part_id, uint32_t node, uint32_t *size);
struct cJSON;
// The bot file's "pivots" (port_mod_art.c): 0, or -1 and err says why.
int port_mod_pivots_read(const struct cJSON *v, struct PortModBot *b, char *err, int errlen);
// How far a mod bot moves a piece's turning point: px right in the low byte, down in the high one (s8 each), 0 none.
uint16_t port_mods_pivot(uint32_t part_id, uint32_t node);

// ---- a mod bot's own skeleton (port_mod_rig.c, docs/MODS.md "rig")
struct PortPiece { // a picture: 0 clear, else 0x8000 | the 15-bit colour
    uint16_t w, h;
    const uint16_t *bank; // its part's 16 colours, as its palette bank is loaded (0: unused)
    uint16_t px[];
};
struct PortRigDraw { // a piece as the sprite engine draws it; what the rig does not say stays as the caller put it
    int16_t joint_right, joint_down, depth; // from the parent
    int16_t pivot_right, pivot_down;        // in the picture
    int16_t w, h;                           // 0: no picture
    int unflip;                             // the picture is the right side's own: not mirrored there
};
int port_mod_rig_read(const char *mod_dir, const struct cJSON *j, struct PortModBot *b, char *err, int errlen);
void port_mod_rig_free(struct PortModBot *b);
const struct PortModRig *port_mods_rig(uint32_t part_id); // the rig of the mod bot whose part it is, NULL none
const uint16_t *port_rig_palette(const struct PortModRig *r, uint32_t node); // the bank of the node's part
// Leaves the piece's mark at an OBJ tile; the reference the engine keeps to draw it (bit 15 set).
uint32_t port_rig_load(const struct PortModRig *r, uint32_t node, uint32_t side2, uint32_t tile);
const struct PortPiece *port_rig_tile(uint32_t tile); // the picture marked at an OBJ tile, NULL: common tiles
int port_rig_piece(uint32_t ref, uint32_t from, uint32_t flip, struct PortRigDraw *o); // from: the node of the joint
// The pieces of a rig's or a Navi's bot stay together (port_mod_rig.c). parent: the node the piece hangs from (a part's
// layer, 3-6, for its first piece, 0 none); x, y: its turning point on the screen, 8.8. Call hold before a piece is drawn,
// drawn after. ref: a rig's piece (port_rig_load) or the first OBJ tile of a piece of the game.
void port_rig_begin(void); // a new bot
void port_rig_hold(uint32_t node, uint32_t parent, int leg, const struct PortRigDraw *o, int flip, int32_t *x, int32_t *y);
void port_rig_touch(uint32_t node, uint32_t parent, uint32_t ref, const struct PortRigDraw *o, int flip, int mirrored,
                    const int16_t turn[4], int32_t *x, int32_t *y); // a leg, once turned
void port_rig_drawn(uint32_t node, uint32_t parent, uint32_t ref, const struct PortRigDraw *o, int mirrored, int32_t x,
                    int32_t y, const int16_t m[4]); // m: the piece's affine matrix (pa, pb, pc, pd)
uint16_t port_rig_colour(const struct PortPiece *p, uint16_t c, int bank);
int port_mods_blend_colour(int bank, uint16_t *c); // the running blend of a bank on another colour: 0 none matches
int port_mods_blend_from(int bank, const uint16_t *src, uint16_t *out); // the bank's colours before it: src (0: unused)

// A ruleset of a mod (manifest.json "rulesets"): a plan-based ruleset of the game (2core, shingata, navi) plus groups
// of the Expanded plan by bot key (gPortPlanAll, port_rulesets.h).
#define PORT_MOD_MAX_RULESETS 4
#define PORT_MOD_RULESET_BOTS 32
#define PORT_MOD_RULESET_NAME 16 // characters of its name on the RULES screen
#define PORT_START_NAME 10       // characters of a start's player_name (the name entry's limit)

#define PORT_START_TEAM 3   // Medabots a start's team holds
#define PORT_START_ITEMS 64 // entries of a start's "parts"
struct PortModStartBot {
    int parts[4]; // head, right arm, left arm, legs: bot ids (-1 with mod_bot: its slot, at NEW GAME)
    char mod_bot[32]; // "bot": a bot of this mod by key (bots/<key>.json), "" none
    int medal;    // Medal id 0-593 (030 on: the mod's new Medals)
};

// A mod ruleset's "start" (docs/MODS.md, "start"): how a NEW GAME (and a NEW GAME+) of the ruleset begins.
struct PortModStart {
    int on;              // the ruleset has a "start"
    int area, x, y, dir; // area -1: no "map" (the lab, as the game); dir 0 north 1 south 2 west 3 east
    int name_entry;      // 1: the name entry opens first
    int has_name;        // name: the offered (or, without name_entry, set) name, game codes, 0xFE-terminated
    uint8_t name[16];
    char name_text[48];  // as written (UTF-8), for --mod-check and the log
    int sheet;           // -1: the player's own field sprite sheet
    int scene;           // -1: none; else the map script run once the player can walk
    int money;           // -1: the game's ($0); else the wallet, in cents (0-99999: $999.99)
    int nteam;           // the team: whole bots or part by part, each with its Medal
    struct PortModStartBot team[PORT_START_TEAM];
    int nmedals, medals[594];                                     // Medals more (ids)
    int nparts, part_bot[PORT_START_ITEMS], part_kind[PORT_START_ITEMS]; // Medaparts more; kind -1: all four
    char part_mod_bot[PORT_START_ITEMS][32]; // a bot of this mod by key (part_bot -1: its slot, at NEW GAME), "" none
    int nmedalias;       // "medalias" (Medalia, port_medalia.h): type 0-7, level 0-80, the Medal it sits in (-1 none)
    int medalia_type[30], medalia_level[30], medalia_medal[30];
};

int port_part_female(int bot, int kind); // port_mods_apply.c: byte 3 of the part's 16 in gMedapartData

struct PortModRuleset {
    char key[16];
    char full[64];                // "mod:<mod id>:<key>": the slot's ruleset
    int base;                     // index in gPortRulesets (2 2core, 3 shingata, 4 navi)
    int total;                    // "base": "none": 2CORE's tables, none of their added groups
    char *name[PORT_MOD_LANGS], *desc[PORT_MOD_LANGS]; // UTF-8; NULL = the en-US one
    int nbots, bots[PORT_MOD_RULESET_BOTS];            // gPortPlanAll keys: every group of each key is added
    int medalia;                  // "medalia": true (port_medalia.h)
    int medachange_drive;         // "medachange": "drive": paid by the Drive (port_medachange.c)
    struct PortModStart start;
};

struct PortMod {
    char id[32], name[64], version[16], author[64];
    char dir[512];
    int enabled, error;
    int slot_error; // the error is the open save's (no room for its bots): cleared when another save opens
    int want; // the player's choice (options.ini "mods"): from the next start on; enabled = want && !error
    char message[160];
    int bot_count;
    struct PortModBot *bots;
    int ruleset_count;
    struct PortModRuleset rulesets[PORT_MOD_MAX_RULESETS];
    // api 2: scenes in Lua (port_mods_lua.c)
    int has_lua;                  // main.lua, lang/ or events/: the mod gets a Lua state and a text bank
    int has_main;                 // main.lua
    int napplies;                 // manifest "applies_to": the rulesets its scenes play in (none: every one)
    char applies[8][64];          // lower case: expanded, 2core, kabuto, kuwagata, shingata, navi, mod:<id>[:<key>]
    char warning[160];            // not an error (two mods on one scene, a scene's runtime error): the MODS tab
    void *lua;                    // its Lua state once loaded
    int scene_count, line_count, text_bank;
    int event_count;              // events/: the scripts it brings (port_mod_events.h)
};

extern struct PortMod *gPortMods;
extern int gPortModCount;

int port_mod_read(const char *dir, struct PortMod *m); // one mod folder; 0 ok, else m->error / m->message
struct cJSON;
int port_mods_resolve_bot(const struct cJSON *v);   // a bot of the game (number, name) or of the plan ("x/key"); -1
int port_mods_resolve_medal(const struct cJSON *v); // a Medal (0-593, or a game Medal's name); -1
int port_mods_scan(const char *dir, struct PortMod **out); // every mod folder of dir; returns how many
int port_mod_check(const char *dir);                   // --mod-check: prints "ok: N bots" or the error; 0 = ok
void port_mods_load(const char *dir);                  // boot: gPortMods / gPortModCount from dir (NULL: <exe>/mods)
void port_mods_free(struct PortMod *mods, int n);
// options.ini "mods = id1,id2": the mods on, in their load order (port_options.c). No such line: every mod is on.
void port_mods_set_list(const char *csv);
int port_mods_list_string(char *out, int n); // the line's value to save: 0 = no line (none given, none changed)
void port_mods_toggle(int k);                 // the MODS tab: mod k on / off (not one with an error)
int port_mods_count(void);
const char *port_mods_label(int k); // "name version", at most 24 characters
int port_mods_state(int k);         // 0 off, 1 on (from the next start), 2 an error (off)
const char *port_mods_error(int k); // the error, in two lines ("|") if long
const char *port_mods_warning(int k); // a warning of a mod that is on (port_mods_lua.c), "" none; two lines if long
// api 2 (port_mods_lua.c): the Lua of the mods on, at boot (after port_mods_load); one mod's for --mod-check
void port_mods_lua_load(void);
int port_mods_lua_start(struct PortMod *m, int text_bank); // 0 ok; else m->error / m->message
void port_mods_lua_stop(struct PortMod *m);
int port_mod_applies(const struct PortMod *m, const char *ruleset); // port_mods.c: the mod plays in that ruleset
int port_mods_scene_allowed(const char *mod_id);          // its scenes play in the open save's ruleset
void port_mods_scene_error(const char *mod_id, const char *msg); // a scene failed while playing
// a name in the game's text codes, 0xFE at the end: bytes written, or -1 (a character the font has not, or past max).
// The name in the game's codes (kana between 0xF6, 0xFE at the end); -1: a letter the font lacks, or over max bytes.
int port_mods_encode(const char *utf8, uint8_t *out, int max);
int port_mod_lang(const char *code);  // a language code's index (a new one is added), -1 not a code or no room
const char *port_mod_lang_code(int l);
int port_mod_lang_shown(void);        // the index of the language the game shows

// ---------------------------------------------------------------- the mods' bots in the image (port_mods_apply.c)
// The per-bot / per-part tables a slot has a row in (build_native/mod_tables.c, from the generator's mod_tables.json)
struct PortModTable {
    const char *symbol;
    uint32_t addr;
    int row_bytes, rows;
};
extern const struct PortModTable gPortModTables[];
extern const int gPortModTableCount;

#define PORT_MOD_BASE 0x09800000u // the mods' data in the image (names): 4 MB below the game's text (0x09C00000)

// The save's slot map (port_save.c, EXP_BIG_SAVE): text lines "slot mod key" after "MBMODS1", from
// PORT_SAVE_MODMAP_OFS to the end of the 64 KB file (the game's writes erase up to 0x6000 only).
#define PORT_SAVE_MODMAP_OFS 0x6000
uint8_t *port_save_modmap(uint32_t *size); // NULL in an 8 KB save build
// The Medal slots past the game's 30 (port_medals_wide.c), kept in the slot file after its 64 KB.
#define PORT_SAVE_MEDALS_SIZE 0x9000
uint8_t *port_save_medals(void);          // the open save's block; NULL in an 8 KB save build
int port_slot_medals(int k, uint8_t *out); // slot k's (0xFF: none); 0 no file

void port_mods_apply(void);     // the open save's map -> the slots (boot, each save opened)
void port_mods_lang_sync(void); // the slots' names in the language shown
void port_mods_inv_hide(void);  // the inventory of slots whose mod is absent: kept aside, 0 in RAM (load / save)
void port_mods_take_map(const uint8_t *image); // NEW GAME+: another save's map (its 64 KB image) -> the open one
void port_mods_inv_restore(void); // ... back into the inventory (before the game writes the save)
void port_mods_dump(const char *path); // --mods-dump: "slot mod key base present name" per slot in the map

// ---------------------------------------------------------------- a bot's own palette (port_mod_pal.c)
const uint16_t *port_mods_palette(uint32_t bot_id); // the mod bot's 16 colours (BGR555), NULL: its family palette
void port_mods_sprite_pal(uint32_t sprite, uint32_t bot_id, int any_frame); // sprite entry set up to draw bot_id
void port_mods_bot_sprites(uint32_t sprite, uint32_t head, uint32_t rarm, uint32_t larm, uint32_t legs); // 4 parts
const uint16_t *port_mods_sprite_pal_of(uint32_t sprite); // oam.c: the colours a sprite entry is drawn with, or NULL
void port_mods_obj_blend(uint16_t colour, uint32_t amount, uint16_t mask); // an OBJ fade (palette_blend.c)
uint16_t port_mods_obj_colour(const uint16_t *pal, int bank, int idx); // port_ppu.c: colour idx, faded as the bank
extern const uint16_t *PTR32 gPortObjPal[128];

// ---------------------------------------------------------------- shops and random encounters (port_mods_apply.c)
int port_mods_shop(int shop_id, uint16_t *ids, int max); // the mod bots shop shop_id sells, in slot order
// the mod bots met in area from story phase phase on, with their encounter (chance, level)
int port_mods_encounters(int area, int phase, uint16_t *bots, const struct PortModEncounter **enc, int max);
// port_rulesets.c: their battle setups (0x28 bytes), from the area's first group, the first opponent the mod bot
int port_mod_encounter_groups(uint32_t area, uint32_t story_phase, const uint8_t **groups, uint8_t *chance, int max);
extern int gPortModEncAlways; // --mod-encounter-always (tests): every chance 100%

#endif
