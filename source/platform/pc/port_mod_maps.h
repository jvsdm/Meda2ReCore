// Maps in mods (docs/MODS.md, "Maps"): a mod's maps/ folder, in the format of the Medabots data/maps that
// tools/maps_build.py reads, is built at load into the mods' map region of the image (PORT_MOD_MAPS_BASE) and, while
// the open save's ruleset is one of the mod's, the per-area tables (gAreaBgTiles[id], gAreaWarps[id], gAreaMapSizes[id]
// ...) point at it. Other rulesets see the image's values, put back.
#ifndef PORT_MOD_MAPS_H
#define PORT_MOD_MAPS_H
#include <stdint.h>

#define PORT_MOD_MAPS_BASE 0x09000000u // 8 MB, below the mods' names (PORT_MOD_BASE, 0x09800000)
#define PORT_MOD_MAPS_SIZE 0x00800000u

// Reads and builds mod_dir/maps and mod_dir/sheets (if any) for mod mod_id. 0 = ok (or no maps/); -1 = an error in err ("maps/area_002/
// warps.json: warps[0]: \"to_x\" missing"). dump_dir: each piece built also as dump_dir/area_NNN_<kind>.bin (tests).
int port_mod_maps_load(const char *mod_dir, const char *mod_id, const char *dump_dir, char *err, int errlen);
int port_mod_maps_areas(const char *mod_id); // areas the mod brings (0 = none)
int port_mod_maps_sheets(const char *mod_id); // field sheets it brings (sheets/NNN.png)
int port_mod_maps_portraits(const char *mod_id); // portraits it brings (portraits/NNN.png)
// 1 when field sheet `sheet` exists for mod mod_id's rulesets: the game's, or one of its sheets/NNN.png
int port_mod_has_sheet(const char *mod_id, int sheet);
// area_sprite_sheet_id: the sheet of slot `slot` of an area sprite list written as {"sheet": N}, or -1 (the byte's)
int port_mod_wide_sheet(const uint8_t *list, unsigned slot);
uint32_t port_mod_maps_bytes(const char *mod_id); // bytes it took in the region
void port_mod_maps_drop(const char *mod_id); // a mod turned off: its areas are no longer applied
// The tables for the open save's ruleset: the image's values back, then the areas of the ruleset's mod (if it has maps).
void port_mod_maps_apply(const char *ruleset);
// field_exit_message_show: the text of the applied mod's exit `value` in `area`, or NULL (the game's message)
const void *port_mod_exit_message(int area, int value);
// 1 when the applied mod replaces field sheet `sheet` (sheets/NNN.png)
int port_mod_sheet_replaced(int sheet);
// area_load_bg_palettes: BG palette banks to load for `area` (13, or the applied mod area's "palette_banks")
int port_mod_area_palette_banks(int area);
// area.json "encounter_groups" as a list of {"battle", "chance"}: the applied mod area's battle for roll 0-99, or -1
// (the area's 4 groups, 40/30/20/10); the check that each battle of the lists is the game's or the mod's (0 ok)
int port_area_battle_pick(uint32_t area, uint32_t roll);
int port_mod_maps_check_picks(const char *mod_id, char *err, int errlen);
// --maps-dump MODDIR OUTDIR (tests): builds MODDIR's maps, writes each piece, 0 ok
int port_mod_maps_dump(const char *mod_dir, const char *out_dir);

// Free tilesets (area.json "tileset_png"): a field layer whose screen block cell is PORT_FREE_CELL is drawn from the
// layer's .tm32 cells over the PNG's tiles. The stand-in palette holds a ramp (banks 10 and 11: grey 0-31 as loaded):
// what the game's fade makes of each level is what the free colours get, a channel at a time.
#define PORT_FREE_CELL 0xFFFF
#define PORT_FREE_RAMP (10 * 16)
struct PortFreeLayer {
    const uint16_t *pix;   // 64 colours a tile (RGB555, 0x8000 transparent)
    uint32_t ntiles;
    const uint32_t *cells; // w * h: 0 nothing, else tile + 1 (bits 0-23), bit 30 mirrored, bit 31 upside down
    int w, h;
    // animated tiles ("animations"): anim_of[tile] -1, or where its frames start in anim: [count, tile of frame 0, ...]
    const int32_t *anim_of;
    const uint32_t *anim;
};
const struct PortFreeLayer *port_free_layer(int k);
// 1: the field's area draws from a free tileset (src/field/field_update.c load_room_graphics)
int port_free_area(void);
// the frame of the area's tile animation the game shows (gAreaTileAnims, as animate_area_bg_tiles steps it), 0 before any
int port_free_anim_frame(void);

#endif
