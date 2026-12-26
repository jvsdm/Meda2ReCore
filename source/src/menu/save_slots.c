// The PC build's save slots (mode 2 state 14, empty on the GBA): the title menu's Continue and New Game open this
// list of PORT_SLOTS saves (platform/pc/port_save.c keeps them as slotNN.sav / .bmp / .ini). Each row: the player's
// name (a NEW GAME+ save: a star); the selected one's picture (the field when its menu was last opened before saving)
// beside the list, its ruleset, play time and date under it (no message box: only the rulesets' list opens one). Continue loads the slot picked; New Game starts the intro in the slot
// picked (a used one asks first: the old save is only replaced when the new game is saved; the game's own "erase the
// save?" prompt is skipped). NEW GAME+: the ruleset list's last row; then the finished save (story phase at the
// post-game) whose Medals (level 1, skills kept) and Medaparts (the team's too) the new game starts with, in its
// ruleset; the finished save is not touched.
//
// Built from the same art as the options screen (src/menu/options_screen.c: the Medaparts list's title bar, cyan bars,
// scrolling background and message box); every word drawn at the window's resolution (port_opt_*), its texts from
// tools/native/ui_text.py OPT_TEXT (pcs_*).
#include "global.h"
#include <stddef.h>
#include "constants/medals.h"

#ifdef PORTABLE
#include "constants/game_states.h"

#define SLOT_COUNT 10 // PORT_SLOTS (platform/pc/port.h)
#define VISIBLE 5    // the rulesets' rows (over the message box)
#define SLOT_ROWS 8  // the slots' rows: no message box, what the slot holds is under its picture
#define BAR_W 15 // cells: the slots' bar from x 16 to 136, the picture to its right
#define RULE_BAR_W 27 // the rulesets' bar: the options screen's
#define RULE_COUNT port_ruleset_count() // the game's six, then the mods' (platform/pc/port_rulesets.c)
#define RULE_ROWS (RULE_COUNT + 1)       // the rulesets, then NEW GAME+
#define ROW_Y(i) (22 + (i) * 16)
#define NAVY (9 * 16 + 15)
#define INK (14 * 16 + 15)
#define THUMB_X 144
#define THUMB_Y 25
#define THUMB_W 87
#define THUMB_H 58
#define INFO_Y (THUMB_Y + THUMB_H + 9.5f) // the picture's two lines (port_opt_label), 7 px apart
#define NOTE_Y (INFO_Y + (gPortUiOriginal ? 30 : 17)) // a note under them (the game's font: three lines, 10 apart)
#define STAR_X 115 // a NEW GAME+ save's star: in the bar's right cell

enum { OPT_STYLED, OPT_MENU, OPT_MSG };
#define OPT_DIM 16

// platform/pc
extern int gPortSlots;
extern int gPortUiOriginal;
int port_opt_art(int k, int base, int alt, u16 *map);
#define ART_TILES 0x300 // the title art's tiles (char block 0, as the options screen's)
#define ART_LOAD 6      // gPortOptArt: 6 CONTINUE, 7 NEW GAME, 8 the finished save (NEW GAME+), 9 RULES
const char *port_opt_str(const char *key);
void port_opt_begin(void);
void port_opt_end(void);
void port_opt_text(int kind, const char *text, float x, float y, int align, int pal, int bg);
void port_opt_arrow(float x, float y, int dir, int pal);
void port_opt_thumb(int k, float x, float y, int w, int h);
void port_opt_thumbs_reset(void);
void port_code_utf8(const u8 *codes, int n, char *out, int outn);
int port_slot_raw(int k, u8 *out);
int port_slot_medals(int k, u8 *out); // platform/pc/port_save.c: slot k's Medal slots 30 on
#define PORT_SAVE_MEDALS_SIZE 0x9000  // as platform/pc/port_mods.h
void port_slot_use(int k, const char *rs);
#if EXP_BIG_SAVE
void port_mods_take_map(const u8 *image); // platform/pc/port_mods_apply.c
#endif
long long port_slot_info(int k, char *rs, unsigned n);
void port_ruleset_set(const char *rs); // platform/pc/port_save.c
void port_slot_describe(int k, u32 play_time, char *out, unsigned n);
int port_slot_is_ngplus(int k);
void port_opt_label(const char *text, float x, float y);
void port_opt_note(const char *text, float x, float y, int width);
void port_opt_star(float x, float y);
void title_menu_continue_game(void);
void title_menu_start_new_game(void);

enum { MODE_LOAD, MODE_NEW };

// The rulesets (New Game, after the slot): the order shown, the one a new game starts with last. Only those this
// build has can be picked (port_ruleset_available); the others are listed in grey.
int port_ruleset_count(void);
const char *port_ruleset_key(int i);           // kabuto, kuwagata, 2core, shingata, navi, expanded, the mods'
const char *port_ruleset_desc(const char *rs); // a mod ruleset's description, NULL for the game's
int port_ruleset_is_mod(const char *rs);
#define kRules(i) port_ruleset_key(i)
int port_ruleset_available(const char *rs);
const char *port_ruleset_pack(const char *rs); // the pack a ruleset needs (platform/pc/port_rulesets.c)
const char *port_ruleset_name(const char *rs);
enum { OUT_BACK, OUT_LOAD, OUT_NEW, OUT_NGPLUS };
// NEW GAME+ (platform/pc/port_rulesets.c, port_save.c)
extern const int gPortNGPlusAvailable;
extern const int gPortNGPlusPostgamePhase;
void port_slot_set_ngplus(int on);

static struct {
    u8 mode, row, top, step, confirm, out, back_cursor;
    u8 valid[SLOT_COUNT];
    u8 locked[SLOT_COUNT]; // its ruleset needs a pack that is not imported (SHINGATA, NAVI: port_rulesets.c)
    u8 name[SLOT_COUNT][16];
    u32 play_time[SLOT_COUNT];
    long long when[SLOT_COUNT];
    u8 rules, rrow, rtop; // the ruleset list is up (New Game, after the slot); its row, its first row shown
    u8 finished[SLOT_COUNT]; // the save reached the post-game (it can start a NEW GAME+)
    u8 pick, target;         // NEW GAME+: the finished save is being picked; the new game's slot
    u16 bar_src[2][20];   // the list's bar: rows 5-6, cells 10-29 of the Medaparts list's BG2
    u8 ngplus[SLOT_COUNT]; // the save is a NEW GAME+ (its star)
    s8 art;                // the title art on BG1 (gPortOptArt index), 0: the bar built here, its title in HD
    u16 bar_bg1[2][32];    // that bar (BG1 rows 0-1)
} sSl;

#if EXP_BIG_SAVE
static u8 sRaw[0x10000]; // port_slot_raw: the 64 KB Flash
#else
static u8 sRaw[0x2000];
#endif

// NEW GAME+: what the finished save hands over (ngplus_take), put in by new_game_init (save_slots_ngplus_apply)
static u8 sCarry;
static struct MedalData sCarryMedals[MEDALS_MAX];
static u8 sCarryParts[MEDAPART_INV_SIZE];
typedef char ngplus_phase_in_save[offsetof(struct FieldWork, story_phase) < 0xCC0 ? 1 : -1];

// Slot k as the game's own check (validate_save_data) would take it: the magic and the checksum.
static int slot_read(int k) {
    struct SaveData *save = (struct SaveData *)sRaw;
    u32 n, i;
    u16 sum, stored;

    if (sizeof(struct SaveData) > sizeof(sRaw) || !port_slot_raw(k, sRaw))
        return 0;
#if EXP_BIG_SAVE
    n = sizeof(struct SaveData); // flash_read reads exactly the SaveData
#elif NUM_MEDABOTS > 240
    n = (sizeof(struct SaveData) + 7) / 8 * 8;
#else
    n = 920 * 8;
#endif
    for (i = n; i < sizeof(sRaw); i++) // the game reads only n bytes into a zeroed buffer
        sRaw[i] = 0;
    for (i = 0; i < 16; i++)
        if (save->magic[i] != gSaveMagic[i])
            return 0;
    stored = save->checksum;
    save->checksum = 0;
    for (sum = 0, i = 0; i < sizeof(struct SaveData); i++)
        sum += sRaw[i];
    if (sum != stored || save->player.name[0] == 0xFE)
        return 0;
    for (i = 0; i < 16; i++)
        sSl.name[k][i] = save->player.name[i];
    sSl.play_time[k] = save->player.playTime;
    sSl.finished[k] = ((struct FieldWork *)save->field)->story_phase >= gPortNGPlusPostgamePhase;
    return 1;
}

static void slots_scan(void) {
    int k;
    for (k = 0; k < SLOT_COUNT; k++) {
        sSl.finished[k] = 0;
        sSl.valid[k] = (u8)slot_read(k);
        sSl.when[k] = sSl.valid[k] ? port_slot_info(k, NULL, 0) : 0;
        sSl.locked[k] = 0;
        if (sSl.valid[k]) {
            char rs[64];
            port_slot_info(k, rs, sizeof(rs));
            sSl.locked[k] = (u8)((port_ruleset_pack(rs) || port_ruleset_is_mod(rs)) && !port_ruleset_available(rs));
        }
        sSl.ngplus[k] = (u8)(sSl.valid[k] && port_slot_is_ngplus(k));
    }
}

// The title menu: the newest valid slot is the one the game loads behind it (port_slot_use); -1: none.
int save_slots_latest(void) {
    int k, best = -1;
    slots_scan();
    for (k = 0; k < SLOT_COUNT; k++)
        if (sSl.valid[k] && !sSl.locked[k] && (best < 0 || sSl.when[k] > sSl.when[best]))
            best = k;
    if (best >= 0)
        port_slot_use(best, NULL);
    return best;
}

// Back on the title menu from the list (B): the row it was on (1 + row), else 0.
int save_slots_back(void) {
    int c = sSl.back_cursor;
    sSl.back_cursor = 0;
    return c;
}

// ---------------------------------------------------------------- the background

static u16 *bg_map(u16 bgcnt) {
    return (u16 *)(VRAM + ((bgcnt >> 8) & 0x1F) * 0x800);
}

// The bars from x 16 on BG2, w cells long (the list's left end, its middle repeated, its right part): the slots'
// SLOT_ROWS, or the rulesets' VISIBLE over the message box (the text window: BG0 from row 13, opened by
// save_slots_update's states 4-5 for the rulesets only; the slots clear it).
static void slots_bars(int rules) {
    u16 *bg2 = bg_map(REG_BG2CNT), *bg0 = bg_map(REG_BG0CNT);
    s32 x, y, i, w = rules ? RULE_BAR_W : BAR_W, rows = rules ? VISIBLE : SLOT_ROWS;
    for (i = 0; i < 32 * 32; i++)
        bg2[i] = 0;
    if (!rules)
        for (i = 2 * 32; i < 32 * 32; i++)
            bg0[i] = 0;
    for (i = 0; i < rows; i++)
        for (y = 0; y < 2; y++)
            for (x = 0; x < w; x++)
                bg2[(3 + i * 2 + y) * 32 + 2 + x] =
                    sSl.bar_src[y][x < 2 ? x : x < w - 10 ? 2 + (x - 2) % 8 : 10 + x - (w - 10)];
}

static void slots_load_gfx(void) {
    u32 zero = 0;
    u16 *bg0, *bg1, *bg2;
    s32 x, y, i;

    REG_DISPCNT = 0x60;
    CpuFastSet(&zero, (void *)VRAM, 0x01004000);
    CpuFastSet(&zero, gSpriteEntries, 0x01000800);
    reset_bg_scroll();
    gBg2Scroll.y = 2;
    REG_BG0CNT = 0x500;
    REG_BG1CNT = 0x1801;
    REG_BG2CNT = 0x1902;
    REG_BG3CNT = 0x1A03;
    lz_decompress_dispatch(gMedapartsListBgTiles, (void *)BG_CHAR_ADDR(1));
    lz_decompress_dispatch(gCursorArrowTiles, (void *)(OBJ_VRAM0 + 0x7E00));
    set_tilemap_and_decompress_bg(0, 0, gMedapartsListBg0Tilemap, REG_BG0CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedapartsListBg1Tilemap, REG_BG1CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedapartsListBg2Tilemap, REG_BG2CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedapartsListBg3Tilemap, REG_BG3CNT, 0x200);
    bg0 = bg_map(REG_BG0CNT), bg1 = bg_map(REG_BG1CNT), bg2 = bg_map(REG_BG2CNT);
    for (y = 0; y < 2; y++)
        for (x = 0; x < 20; x++)
            sSl.bar_src[y][x] = bg2[(5 + y) * 32 + 10 + x];
    for (i = 0; i < 2 * 32; i++) // BG0: the part type's word and the L / R icons out
        bg0[i] = 0;
    slots_bars(sSl.rules);
    for (y = 0; y < 2; y++) // the title bar: its plain part over the word
        for (x = 2; x < 32; x++)
            bg1[y * 32 + x] = bg1[y * 32 + 25];
    for (i = 2 * 32; i < 32 * 32; i++)
        bg1[i] = 0;
    CpuCopy16(bg1, sSl.bar_bg1, sizeof(sSl.bar_bg1));
    sSl.art = 0;
    CpuFastSet(gMedapartsListBgPalette, (void *)PLTT, 0x70);
    CpuFastSet(gCursorArrowPalette, (void *)(PLTT + 0x3C0), 8);
    // the title in its title menu word's colours (fill 1-3, drop 13, rim 15; that menu's BG palette row j is word j's):
    // CONTINUE red (row 0), NEW GAME yellow (row 2), also for its rulesets and finished game
    CpuFastSet(gTitleMenuBgPalette + (sSl.mode == MODE_LOAD ? 0 : 2) * 16, (void *)(PLTT + 0x200 + 13 * 32), 8);
    set_blend_effect_mode(5, 0x3F, 0x20);
    REG_DISPCNT |= 0x1F60;
    gSpriteEntries[3].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[3].x = 10;
    gSpriteEntries[3].y = ROW_Y(0) + 8;
    gSpriteEntries[3].frame = 0x307;
    gSpriteEntries[3].palette = 14;
    gSpriteEntries[3].frame_table = 0;
    gSpriteEntries[3].order = 0x81;
}

// ---------------------------------------------------------------- each frame

// NEW GAME+ can start from slot k: a finished save that is not the new game's slot.
static int ngplus_source_ok(int k) { // a locked slot (its ruleset's pack absent) would carry that ruleset on
    return sSl.valid[k] && sSl.finished[k] && k != sSl.target && !sSl.locked[k];
}

static int ngplus_ok(void) {
    int k;
    if (!gPortNGPlusAvailable)
        return 0;
    for (k = 0; k < SLOT_COUNT; k++)
        if (ngplus_source_ok(k))
            return 1;
    return 0;
}

static int rule_ok(int row) {
    return row < RULE_COUNT ? port_ruleset_available(kRules(row)) : ngplus_ok();
}

// With the game's text (Text: GBA), the title's edited art if the translation has it
// (ui_referencia/telas/OptionsScreen/bg1_<lang>_<continuar|novojogo|zerado|regras>.png); else the built bar, the
// title in HD. Returns whether the art is up.
static int slots_title_art(void) {
    u16 *bg1 = bg_map(REG_BG1CNT), art[32 * 32];
    int k = sSl.rules ? ART_LOAD + 3 : sSl.pick ? ART_LOAD + 2 : sSl.mode == MODE_NEW ? ART_LOAD + 1 : ART_LOAD, i;
    if (!gPortUiOriginal)
        k = 0;
    if (k == sSl.art)
        return k != 0;
    if (k && port_opt_art(k, ART_TILES, 0, art)) {
        for (i = 0; i < 2 * 32; i++)
            bg1[i] = art[i];
    } else {
        k = 0;
        CpuCopy16(sSl.bar_bg1, bg1, sizeof(sSl.bar_bg1));
    }
    sSl.art = (s8)k;
    return k != 0;
}

static void rules_draw(void) {
    int i;
    if (!slots_title_art())
        port_opt_text(OPT_STYLED, port_opt_str("pcr_title"), 18, 11, 0, 256 + 13 * 16, 4);
    for (i = 0; i < VISIBLE && sSl.rtop + i < RULE_ROWS; i++) {
        int row = sSl.rtop + i;
        port_opt_text(OPT_MENU | (rule_ok(row) ? 0 : OPT_DIM),
                      row < RULE_COUNT ? port_ruleset_name(kRules(row)) : port_opt_str("pcr_ngplus"), 26,
                      ROW_Y(i) + 8 + 2.7f, 0, NAVY, 1);
    }
    if (sSl.rtop > 0 && !(gFrameCounter & 8))
        port_opt_arrow(120, ROW_Y(0) - 5, 3, 256 + 14 * 16);
    if (sSl.rtop + VISIBLE < RULE_ROWS && !(gFrameCounter & 8))
        port_opt_arrow(120, ROW_Y(VISIBLE) + 1, 2, 256 + 14 * 16);
    if (sSl.rrow == RULE_COUNT)
        port_opt_text(OPT_MSG, port_opt_str(ngplus_ok() ? "pcr_ngplus_d" : "pcr_ngplus_missing"), 16, 122.7f, 0, INK,
                      0);
    else {
        char key[32] = "pcr_";
        const char *rs = kRules(sSl.rrow), *pack = port_ruleset_pack(rs), *desc = port_ruleset_desc(rs);
        int n = 4;
        while (*rs && n < 28)
            key[n++] = *rs++;
        key[n++] = '_', key[n++] = 'd', key[n] = 0;
        rs = kRules(sSl.rrow);
        port_opt_text(OPT_MSG, !port_ruleset_available(rs) ? port_opt_str(pack ? (pack[0] == 'n' ? "pcp_needs_navi"
                                                                                                 : "pcp_needs_shingata")
                                                                                : "pcr_missing")
                               : desc ? desc // a mod's: its own words
                                      : port_opt_str(key),
                      16, 122.7f, 0, INK, 0);
    }
    gSpriteEntries[3].y = ROW_Y(sSl.rrow - sSl.rtop) + 8;
}

static void slots_draw(void) {
    char buf[160];
    int i, k = sSl.row;

    port_opt_begin();
    if (sSl.rules) {
        rules_draw();
        goto scroll;
    }
    if (!slots_title_art())
        port_opt_text(OPT_STYLED,
                      port_opt_str(sSl.pick ? "pcs_title_ngplus" : sSl.mode == MODE_NEW ? "pcs_title_new" : "pcs_title_load"),
                      18, 11, 0, 256 + 13 * 16, 4);
    for (i = 0; i < SLOT_ROWS && sSl.top + i < SLOT_COUNT; i++) {
        int s = sSl.top + i;
        float y = ROW_Y(i) + 8 + 2.7f;
        buf[0] = (char)('0' + (s + 1) / 10), buf[1] = (char)('0' + (s + 1) % 10), buf[2] = 0;
        port_opt_text(OPT_MENU, buf, 26, y, 0, NAVY, 1);
        if (sSl.valid[s]) {
            port_code_utf8(sSl.name[s], 16, buf, sizeof(buf));
            port_opt_text(OPT_MENU | ((sSl.pick && !ngplus_source_ok(s)) || sSl.locked[s] ? OPT_DIM : 0), buf, 44, y,
                          0, NAVY, 1);
            if (sSl.ngplus[s])
                port_opt_star(STAR_X, ROW_Y(i) + 2);
        } else
            port_opt_text(OPT_MENU | OPT_DIM, port_opt_str("pcs_empty"), 44, y, 0, NAVY, 1);
    }
    if (sSl.top > 0 && !(gFrameCounter & 8))
        port_opt_arrow(72, ROW_Y(0) - 5, 3, 256 + 14 * 16);
    if (sSl.top + SLOT_ROWS < SLOT_COUNT && !(gFrameCounter & 8))
        port_opt_arrow(72, ROW_Y(SLOT_ROWS) + 1, 2, 256 + 14 * 16);
    // beside the list: the picture, its two lines under it; a message under them (or in the empty picture's place)
    if (sSl.valid[k]) {
        port_opt_thumb(k, THUMB_X, THUMB_Y, THUMB_W, THUMB_H);
        port_slot_describe(k, sSl.play_time[k], buf, sizeof(buf));
        port_opt_label(buf, THUMB_X - 1, INFO_Y);
    }
    if (sSl.pick && !ngplus_source_ok(k))
        port_opt_note(port_opt_str("pcs_ngplus_need"), THUMB_X - 1, sSl.valid[k] ? NOTE_Y : THUMB_Y + 8, THUMB_W + 4);
    else if (sSl.confirm) // before the lock's note: a NEW GAME over a locked slot is an overwrite
        port_opt_note(port_opt_str("pcs_overwrite"), THUMB_X - 1, NOTE_Y, THUMB_W + 4);
    else if (sSl.locked[k]) {
        char rs[64];
        port_slot_info(k, rs, sizeof(rs));
        const char *pack = port_ruleset_pack(rs);
        port_opt_note(port_opt_str(!pack ? "pcp_needs_mod" : pack[0] == 'n' ? "pcp_needs_navi" : "pcp_needs_shingata"),
                      THUMB_X - 1, NOTE_Y, THUMB_W + 4);
    }
    else if (!sSl.valid[k])
        port_opt_note(port_opt_str(sSl.mode == MODE_NEW ? "pcs_empty_new_d" : "pcs_empty_load_d"), THUMB_X - 1,
                      THUMB_Y + 8, THUMB_W + 4);
    gSpriteEntries[3].y = ROW_Y(sSl.row - sSl.top) + 8;
scroll:
    sprite_bob_x(3, gFrameCounter, 10);
    if (gFrameCounter & 1) {
        gBg3Scroll.x++;
        gBg3Scroll.y++;
    }
}

static void slots_leave(int out) {
    sSl.out = (u8)out;
    set_blend_effect_mode(6, 0x3F, 0x20);
    gGameSubState = 7;
}

// New Game: the slot is chosen, now its ruleset (on the newest the build has).
static void rules_open(void) {
    int k;
    sSl.rules = 1;
    sSl.confirm = 0;
    sSl.target = sSl.row;
    sSl.rrow = 5; // the Expanded, or the newest of the game's six this build has (the mods' after them)
    for (k = 5; k >= 0; k--)
        if (port_ruleset_available(kRules(k))) {
            sSl.rrow = (u8)k;
            break;
        }
    sSl.rtop = sSl.rrow >= VISIBLE ? (u8)(sSl.rrow - VISIBLE + 1) : 0;
    slots_bars(1);
    gGameSubState = 4; // the message box (states 4-5), then the input again
}

static void rules_input(void) {
    if (KEYS_LO(gRepeatKeys) & (DPAD_UP | DPAD_DOWN)) {
        sSl.rrow = (u8)((sSl.rrow + (KEYS_LO(gRepeatKeys) & DPAD_DOWN ? 1 : RULE_ROWS - 1)) % RULE_ROWS);
        if (sSl.rrow < sSl.rtop)
            sSl.rtop = sSl.rrow;
        if (sSl.rrow >= sSl.rtop + VISIBLE)
            sSl.rtop = (u8)(sSl.rrow - VISIBLE + 1);
        play_sound_effect(2);
    } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        if (!rule_ok(sSl.rrow)) {
            play_sound_effect(6);
            return;
        }
        play_sound_effect(4);
        if (sSl.rrow == RULE_COUNT) { // NEW GAME+: now the finished save, on the first one
            int k;
            sSl.rules = 0;
            sSl.pick = 1;
            for (k = 0; k < SLOT_COUNT && !ngplus_source_ok(k); k++)
                ;
            sSl.row = (u8)k;
            sSl.top = sSl.row >= SLOT_ROWS ? (u8)(sSl.row - SLOT_ROWS + 1) : 0;
            slots_bars(0);
            return;
        }
        slots_leave(OUT_NEW);
    } else if (KEYS_LO(gNewKeys) & B_BUTTON) { // back to the slots
        play_sound_effect(5);
        sSl.rules = 0;
        slots_bars(0);
    }
}

// NEW GAME+: picking the finished save (B: back to the rulesets).
static void pick_input(void) {
    if (KEYS_LO(gRepeatKeys) & (DPAD_UP | DPAD_DOWN)) {
        sSl.row = (u8)((sSl.row + (KEYS_LO(gRepeatKeys) & DPAD_DOWN ? 1 : SLOT_COUNT - 1)) % SLOT_COUNT);
        if (sSl.row < sSl.top)
            sSl.top = sSl.row;
        if (sSl.row >= sSl.top + SLOT_ROWS)
            sSl.top = (u8)(sSl.row - SLOT_ROWS + 1);
        play_sound_effect(2);
    } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        if (!ngplus_source_ok(sSl.row)) {
            play_sound_effect(6);
            return;
        }
        play_sound_effect(4);
        slots_leave(OUT_NGPLUS);
    } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
        play_sound_effect(5);
        sSl.pick = 0;
        sSl.rules = 1;
        sSl.row = sSl.target;
        slots_bars(1);
        gGameSubState = 4; // the message box again
    }
}

static void slots_input(void) {
    if (sSl.rules) {
        rules_input();
        return;
    }
    if (sSl.pick) {
        pick_input();
        return;
    }
    if (sSl.confirm) {
        if (KEYS_LO(gNewKeys) & A_BUTTON) {
            play_sound_effect(4);
            rules_open();
        } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
            play_sound_effect(5);
            sSl.confirm = 0;
        }
        return;
    }
    if (KEYS_LO(gRepeatKeys) & (DPAD_UP | DPAD_DOWN)) {
        sSl.row = (u8)((sSl.row + (KEYS_LO(gRepeatKeys) & DPAD_DOWN ? 1 : SLOT_COUNT - 1)) % SLOT_COUNT);
        if (sSl.row < sSl.top)
            sSl.top = sSl.row;
        if (sSl.row >= sSl.top + SLOT_ROWS)
            sSl.top = (u8)(sSl.row - SLOT_ROWS + 1);
        play_sound_effect(2);
    } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        if (sSl.mode == MODE_LOAD) {
            if (!sSl.valid[sSl.row] || sSl.locked[sSl.row]) {
                play_sound_effect(6);
                return;
            }
            play_sound_effect(4);
            slots_leave(OUT_LOAD);
        } else if (sSl.valid[sSl.row]) {
            play_sound_effect(4);
            sSl.confirm = 1;
        } else {
            play_sound_effect(4);
            rules_open();
        }
    } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
        play_sound_effect(5);
        sSl.back_cursor = (u8)(1 + sSl.mode);
        slots_leave(OUT_BACK);
    }
}

// ---------------------------------------------------------------- the states

static const u8 kEmptyMessage[] = {0xFF, 4};

// From the title menu: mode 0 Continue (load a slot), 1 New Game (start in a slot).
void save_slots_open(int mode) {
    int k;
    sSl.mode = (u8)mode;
    sSl.confirm = sSl.top = sSl.rules = sSl.pick = 0;
    slots_scan();
    sSl.row = 0;
    if (mode == MODE_LOAD) { // on the newest save
        for (k = 0; k < SLOT_COUNT; k++)
            if (sSl.valid[k] && (!sSl.valid[sSl.row] || sSl.when[k] > sSl.when[sSl.row]))
                sSl.row = (u8)k;
    } else { // on the first empty slot
        for (k = 0; k < SLOT_COUNT && sSl.valid[k]; k++)
            ;
        sSl.row = (u8)(k < SLOT_COUNT ? k : 0);
    }
    if (sSl.row >= SLOT_ROWS)
        sSl.top = (u8)(sSl.row - SLOT_ROWS + 1);
    port_opt_thumbs_reset();
    gGameMode = GAME_MODE_MENU;
    gGameState = 14;
    gGameSubState = 0;
}

// NEW GAME+: slot k's Medals and Medaparts (read with the game's own load_save_data, the options kept).
static void ngplus_take(int k) {
    u8 tl = gOptionTimeLimit, sk = gOptionSkipMessages, bm = gOptionBattleMusic;
    char rs[64];
    u32 i;
    port_slot_info(k, rs, sizeof(rs)); // read slot k in its own ruleset (where its mods play), not the title's save's
    port_ruleset_set(rs);
#if EXP_BIG_SAVE
    if (port_slot_raw(k, sRaw)) // the whole file (slot_read keeps only the SaveData): its parts are read by its own
        port_mods_take_map(sRaw); // mod slots
#endif
    if (!slot_read(k))
        return;
    load_save_data((struct SaveData *)sRaw);
    {
        // its Medal slots 30 on are in its own file (load_save_data read the open save's)
        static u8 blk[PORT_SAVE_MEDALS_SIZE];
        int port_medals_wide_load(const u8 *blk);
        port_medals_wide_load(port_slot_medals(k, blk) ? blk : NULL);
    }
    gOptionTimeLimit = tl, gOptionSkipMessages = sk, gOptionBattleMusic = bm;
    for (i = 0; i < MEDALS_MAX; i++)
        sCarryMedals[i] = gMedals[i];
    for (i = 0; i < MEDAPART_INV_SIZE; i++)
        sCarryParts[i] = gMedapartInventory[i];
    sCarry = 1;
}

// new_game_init (src/field/field_update.c), after it clears the game: a NEW GAME+ starts with the finished save's
// Medals, back to level 1 with their skills, and every Medapart (the team's were already counted: now free).
void save_slots_ngplus_apply(void) {
    u32 i;
    if (!sCarry)
        return;
    sCarry = 0;
    for (i = 0; i < MEDALS_MAX; i++) {
        struct MedalData *m = &gMedals[i];
        *m = sCarryMedals[i];
        m->flags &= ~MEDAL_FLAG_IN_MEDABOT;
        if (!(m->flags & MEDAL_FLAG_OWNED))
            continue;
        copy_bytes_short(gMedalRecords[medal_id(m)], &gGameWork.partAbility, 16);
        m->level = 1;
        m->nextLevelExp = (m->level + 1) * 100;
        m->spriteVariant = medal_tier_for_level(m->level, gGameWork.partGender, gGameWork.partStat0,
                                                gGameWork.partStat1, gGameWork.partStat2);
    }
    for (i = 0; i < MEDAPART_INV_SIZE; i += 2) { // byte 0: how many (the team's included); byte 1: set in a Medabot
        gMedapartInventory[i] = sCarryParts[i];
        gMedapartInventory[i + 1] = 0; // the team starts empty: none in use
    }
}

// The new game: the field (dispatch 10, new_game_init), or first the name entry of a mod ruleset's start that asks
// for it (platform/pc/port_start.c; the name entry starts the field when done). As the remake's REMAKE_M1 did.
static void start_game(void) {
    int port_start_name_first_begin(void);
    if (!port_start_name_first_begin()) {
        dispatch_by_index_0476e8(10);
        return;
    }
    // the title menu leaves BG2-over-BG3 alpha on, which washes out the letter panel: the field's values
    REG_BLDCNT = 0x2F40;
    REG_BLDALPHA = 0x1010;
    REG_BLDY = 0;
    gNameEntryMode = 0;
    gGameMode = GAME_MODE_MENU;
    gGameState = MODE2_STATE_MEDAL_RENAME;
    gGameSubState = 0;
}

#ifdef PORTABLE
// --playtest (platform/pc/port_main.c, the Studio's Play): from the title menu straight into a new game of ruleset
// rs, in slot 1 of the playtest's own folder, as OUT_NEW does
void save_slots_playtest(const char *rs) {
    void port_start_reset(void);
    port_start_reset();
    sCarry = 0;
    port_slot_use(0, rs);
    gSaveStatus.linkIntroSeen = 0;
    title_menu_start_new_game();
    start_game();
}
#endif

static void slots_finish(void) {
    s32 i, ret = 1;
    void port_start_reset(void);
    // a soft reset during a start's name entry (or before its scene ran, or after ngplus_take) leaves these set
    port_start_reset();
    sCarry = 0;
    port_opt_end();
    gSpriteEntries[3].flags = 0;
    switch (sSl.out) {
    case OUT_LOAD:
        port_slot_use(sSl.row, NULL);
        for (i = 0; i < 16; i++)
            gPlayerRecord.name[i] = 0xFE;
        for (i = 0; i <= 3 && ret; i++)
            ret = save_dispatch(1);
        if (ret) { // (checked when the list was read: not expected)
            gGameState = MODE2_STATE_TITLE_MENU;
            gGameSubState = 0;
            return;
        }
        gSaveStatus.saveExists = 1;
        title_menu_continue_game();
        break;
    case OUT_NGPLUS: {
        char rs[64];
        ngplus_take(sSl.row);
        port_slot_info(sSl.row, rs, sizeof(rs));
        port_slot_use(sSl.target, rs);
#if EXP_BIG_SAVE
        if (port_slot_raw(sSl.row, sRaw)) // the parts carried are in the finished save's slots: its map comes too
            port_mods_take_map(sRaw);
#endif
        port_slot_set_ngplus(1);
        gSaveStatus.linkIntroSeen = 0;
        title_menu_start_new_game();
        start_game();
        break;
    }
    case OUT_NEW:
        port_slot_use(sSl.target, kRules(sSl.rrow));
        gSaveStatus.linkIntroSeen = 0;
        title_menu_start_new_game();
        // the game's "a new game erases the save, OK?" prompt (state 28) is the list's own question here: its Yes,
        // the intro (new_game_prompt_start_intro)
        start_game();
        break;
    default:
        gGameState = MODE2_STATE_TITLE_MENU;
        gGameSubState = 0;
        break;
    }
}

void save_slots_update(void) {
    switch (gGameSubState) {
    case 0: // the title menu (flashed white): to black
        palette_backup_from_hardware();
        sSl.step = 0;
        gGameSubState++;
        break;
    case 1:
        bg_palettes_blend_masked_now(0, sSl.step * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0, sSl.step * 4, 0xFFFF);
        if (++sSl.step > 8)
            gGameSubState++;
        break;
    case 2:
        slots_load_gfx();
        slots_draw();
        gGameSubState++;
        break;
    case 3:
        slots_draw();
        if (update_blend_effect())
            gGameSubState++;
        break;
    case 4: // the rulesets' message box (rules_open); the slots have none
        slots_draw();
        if (!sSl.rules) {
            gGameSubState = 6;
            break;
        }
        text_window_init(1, 2, 0);
        gGameSubState++;
        break;
    case 5:
        slots_draw();
        if (run_message(kEmptyMessage))
            gGameSubState++;
        break;
    case 6:
        slots_input();
        slots_draw();
        break;
    case 7:
        slots_draw();
        if (update_blend_effect())
            slots_finish();
        break;
    }
}
#else
typedef int save_slots_empty;
#endif
