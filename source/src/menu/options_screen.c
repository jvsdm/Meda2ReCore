// The PC build's options screen (mode 2 state 13, empty on the GBA), opened from the title menu's Options and from
// the field menu's OPTIONS. Tabs (L / R): GAME (the game's own options, kept in the save as before, and the PC's
// text and game speed), SCREEN, SOUND, CONTROLS (button icons, the keyboard's keys), MODS (the mods folder's
// mods on / off, from the next start on). The PC's options are in options.ini (platform/pc/port_options.c),
// saved on leaving.
//
// Built from the Medaparts list's art (its title bar, its cyan bars, the scrolling background, the message box,
// the cursor); every word is drawn at the window's resolution by platform/pc/port_text.c (port_opt_*), its texts
// from tools/native/ui_text.py OPT_TEXT (translated in translation/<lang>/ui_text.txt).
#include "global.h"

#ifdef PORTABLE
#include "constants/game_states.h"

// platform/pc
const char *port_opt_str(const char *key);
void port_opt_begin(void);
void port_opt_end(void);
void port_opt_text(int kind, const char *text, float x, float y, int align, int pal, int bg);
void port_opt_value(const char *text, float x, float y, int pal, int bg, int width);
void port_opt_key(int slot, const char *text, float x, float y);
void port_opt_icon(const char *name, float x, float y, int w, int h);
void port_opt_arrow(float x, float y, int dir, int pal);
int port_icon_set(void);
int port_opt_art(int k, int base, int alt, u16 *map);
int port_ui_lang(void);
void port_ui_set_lang(int k);
const char *port_ui_lang_name(int k);
extern const int gPortUiLangCount;
static void options_tab_art(void);
void port_opt_tab_palette(int k, u16 *dst);
int port_take_key(void);
void port_video_apply(void);
void port_options_save(void);
void port_options_reset_keys(void);
int port_msg_face_count(void); // port_text.c: the dialogue's faces (--ui-msg-faces)
const char *port_msg_face_name(int k);
extern int gPortTextFont, gPortTextSize, gPortWide, gPortVoxel;
extern int gPortKeys[10], gPortTextSpeed, gPortHdText, gPortFullscreen, gPortIntegerScale, gPortVolume;
extern int gPortButtons, gPortSpeed, gPortUiOriginal, gPortButtonsArg;
const char *port_ruleset(void); // port_save.c: the ruleset of the game being played
const char *port_ruleset_name(const char *rs);
#define OPT_DIM 16
void port_opt_dim_last(void);
int port_mods_count(void); // platform/pc/port_mods.c
int port_game_text_gba_only(void); // port_game_text.c: a language with its own font (ja) plays with the GBA text
int port_pack_row_count(void);           // platform/pc/port_packs.c: the packs the exe has a recipe for
const char *port_pack_row_label(int k);  // its name (a text key)
int port_pack_row_state(int k);          // 0 not added, 1 on, 2 imported now, 3 off
int port_pack_row_toggle(int k);         // an added pack on / off (from the next start); 1 done
int port_pack_row_toggled(int k);        // turned on / off now          // 0 no ROM, 1 in, 2 imported now (in from the next start)
int port_pack_row_unused(int k);         // in a game whose ruleset does not use the pack (grey there)
int port_pack_row_pick(int k);           // A: the file picker, the ROM imported; 1 ok
const char *port_mods_label(int k);
int port_mods_state(int k);
const char *port_mods_error(int k);
const char *port_mods_warning(int k);
void port_mods_toggle(int k);

enum { OPT_STYLED, OPT_MENU, OPT_MSG };

enum {
    ROW_TEXT_SPEED, ROW_MESSAGES, ROW_TIME, ROW_BGM, ROW_SCENE, ROW_SPEED, ROW_HD_TEXT, ROW_FULLSCREEN, ROW_SCALE,
    ROW_VOLUME, ROW_ICONS, ROW_LANG, ROW_RULESET, ROW_FONT, ROW_FONT_SIZE, ROW_WIDE, ROW_VOXEL,
    ROW_SONG_TEST, ROW_SE_TEST, // the game's TEST MODE sound test (title/test_mode.c): its songs and effects
    ROW_KEY, // ROW_KEY + n: the key of slot kKeyOrder[n]
    ROW_RESET = ROW_KEY + 10,
    ROW_MOD,                       // ROW_MOD + k: mod k (gPortMods' order)
    ROW_MOD_NONE = ROW_MOD + 200, // the MODS tab with no mod
    ROW_PACK                      // ROW_PACK + k: pack k (gPortPackIds: Shingata, Navi), atop the MODS tab
};
#define MODS_MAX 200
#define PACKS_MAX 2

static const u8 kGameRows[] = {ROW_LANG, ROW_TEXT_SPEED, ROW_MESSAGES, ROW_TIME, ROW_BGM,
#if EXP_OPTION_SCENE
                               ROW_SCENE,
#endif
                               ROW_SPEED, ROW_RULESET};
static const u8 kScreenRows[] = {ROW_HD_TEXT, ROW_FONT, ROW_FONT_SIZE, ROW_FULLSCREEN, ROW_SCALE, ROW_WIDE, ROW_VOXEL};
static const u8 kSoundRows[] = {ROW_VOLUME, ROW_SONG_TEST, ROW_SE_TEST};
#define SONG_TESTS 0x34 // gSoundTestSongs' entries (test_mode_update: 0-0x33)
#define SE_TESTS 0x76   // gSoundTestEffects' (0-0x75)
static const u8 kControlRows[] = {ROW_ICONS,     ROW_KEY + 0, ROW_KEY + 1, ROW_KEY + 2, ROW_KEY + 3, ROW_KEY + 4,
                                  ROW_KEY + 5,   ROW_KEY + 6, ROW_KEY + 7, ROW_KEY + 8, ROW_KEY + 9, ROW_RESET};
static u8 sModRows[PACKS_MAX + MODS_MAX];
static struct {
    const char *PTR32 name;
    const u8 *PTR32 rows;
    u8 count;
} kTabs[] = {{"pco_tab_game", kGameRows, sizeof(kGameRows)},
             {"pco_tab_screen", kScreenRows, sizeof(kScreenRows)},
             {"pco_tab_sound", kSoundRows, sizeof(kSoundRows)},
             {"pco_tab_controls", kControlRows, sizeof(kControlRows)},
             {"pco_tab_mods", sModRows, 1}}; // its rows: options_screen_open
#define TAB_COUNT 5
#define VISIBLE 5

// the keys in the list's order (A B L R START SELECT, then the pad), as slots of gPortKeys (KEYINPUT order)
static const u8 kKeyOrder[10] = {0, 1, 9, 8, 3, 2, 6, 7, 5, 4};
static const char *PTR32 const kKeyLabels[10] = {"pco_key_a",     "pco_key_b",      "pco_key_l",  "pco_key_r",
                                           "pco_key_start", "pco_key_select", "pco_key_up", "pco_key_down",
                                           "pco_key_left",  "pco_key_right"};

static struct {
    u8 from_field, tab, row, top, step, waiting, hold;
    u16 wait_timer;
    u16 lr_cells[8]; // the GBA's L / R icons on BG0 (shown with --buttons gba, else the HD icons)
    u16 bar[2][27];  // a long bar's cells (BG2)
    u16 art_bg1;     // the tabs' BG1 art: its first tile (after the bars'), 0 = none
    u8 tab_art;      // this tab shows its edited BG1 (its words and L / R drawn in it)
    u8 song_test, se_test; // the sound test's numbers
    s16 song_back;         // the song playing before the sound test played one (-1: none played)
} sOpt;

#define ART_TILES 0x300 // the edited art's tiles (char block 0; the Medaparts list's own end before)
#define ROW_Y(i) (22 + (i) * 16) // the bars: rows 3, 5, ... of BG2, scrolled 2 px up (a gap over the message box)
#define NAVY (9 * 16 + 15)       // the rows' text: palette 9's navy (BG1)
#define INK (14 * 16 + 15)       // the message box's ink

static const char *row_label(int row) {
    static const char *PTR32 const kLabels[] = {"pco_text_speed", "pco_messages", "pco_time",     "pco_bgm",
                                          "pco_scene",      "pco_speed",    "pco_hd_text",  "pco_fullscreen",
                                          "pco_scale",      "pco_volume",   "pco_icons",    "pco_lang",
                                          "pco_ruleset",    "pco_msg_font", "pco_msg_size", "pco_wide",       "pco_voxel",
                                          "pco_song_test",  "pco_se_test"};
    if (row >= ROW_KEY && row < ROW_RESET)
        return kKeyLabels[row - ROW_KEY];
    return row == ROW_RESET ? "pco_reset_keys" : kLabels[row];
}

static const char *row_desc(int row) {
    static const char *PTR32 const kDescs[] = {"pco_text_speed_d", "pco_messages_d", "pco_time_d",       "pco_bgm_d",
                                         "pco_scene_d",      "pco_speed_d",    "pco_hd_text_d",    "pco_fullscreen_d",
                                         "pco_scale_d",      "pco_volume_d",   "pco_icons_d",      "pco_lang_d",
                                         "pco_ruleset_d",    "pco_msg_font_d", "pco_msg_size_d", "pco_wide_d",   "pco_voxel_d",
                                         "pco_song_test_d",  "pco_se_test_d"};
    if (row >= ROW_KEY && row < ROW_RESET)
        return sOpt.waiting ? "pco_key_wait" : "pco_key_d";
    return row == ROW_RESET ? "pco_reset_keys_d" : kDescs[row];
}

// text + sep + n (0-99) in buf (48 bytes)
static const char *with_number(char *buf, const char *text, const char *sep, int n) {
    int k = 0;
    while (*text && k < 40)
        buf[k++] = *text++;
    while (*sep)
        buf[k++] = *sep++;
    if (n >= 10)
        buf[k++] = (char)('0' + n / 10);
    buf[k++] = (char)('0' + n % 10);
    buf[k] = 0;
    return buf;
}

// The value shown on a row (NULL: none, or a key cap)
static const char *row_value(int row, char *buf) {
    static const char *PTR32 const kSpeeds[] = {"pco_v_normal", "pco_v_fast", "pco_v_faster", "pco_v_instant"};
    static const char *PTR32 const kTimes[] = {"pco_v_long", "pco_v_normal", "pco_v_short"};
    static const char *PTR32 const kIcons[] = {"pco_v_auto", "pco_v_switch", "pco_v_xbox", "pco_v_ps", "pco_v_keys",
                                         "pco_v_gba"};
    switch (row) {
    case ROW_TEXT_SPEED:
        return port_opt_str(kSpeeds[gPortTextSpeed & 3]);
    case ROW_MESSAGES:
        return port_opt_str(gOptionSkipMessages ? "pco_v_off" : "pco_v_on");
    case ROW_TIME:
        return port_opt_str(kTimes[gOptionTimeLimit % 3]);
    case ROW_BGM:
        return with_number(buf, port_opt_str("pco_v_theme"), " ", gOptionBattleMusic + 1);
#if EXP_OPTION_SCENE
    case ROW_SCENE:
        return port_opt_str(gSaveStatus.sceneOff ? "pco_v_off" : "pco_v_on");
#endif
    case ROW_SPEED:
        return with_number(buf, "", "x", gPortSpeed);
    case ROW_HD_TEXT:
        return port_opt_str(gPortHdText && !port_game_text_gba_only() ? "pco_v_hd" : "pco_v_gba");
    case ROW_FULLSCREEN:
        return port_opt_str(gPortFullscreen ? "pco_v_on" : "pco_v_off");
    case ROW_SCALE:
        return port_opt_str(gPortIntegerScale ? "pco_v_integer" : "pco_v_fit");
    case ROW_VOLUME:
        return with_number(buf, "", "", gPortVolume);
    case ROW_ICONS:
        return port_opt_str(kIcons[(gPortButtons + 1) % 6]);
    case ROW_LANG:
        return port_ui_lang_name(port_ui_lang());
    case ROW_RULESET: // chosen at New Game, kept with the save: shown, not changed
        return port_ruleset_name(port_ruleset());
    case ROW_FONT:
        return port_msg_face_count() ? port_msg_face_name(gPortTextFont) : NULL;
    case ROW_FONT_SIZE:
        return port_opt_str(gPortTextSize ? "pco_v_large" : "pco_v_normal");
    case ROW_WIDE:
        return port_opt_str(gPortWide ? "pco_v_on" : "pco_v_off");
    case ROW_VOXEL:
        return port_opt_str(gPortVoxel ? "pco_v_3d" : "pco_v_2d");
    case ROW_SONG_TEST: // the number as TEST MODE shows it (2 digits; the effects 3)
    case ROW_SE_TEST: {
        int n = row == ROW_SONG_TEST ? sOpt.song_test : sOpt.se_test, k = 0;
        if (row == ROW_SE_TEST)
            buf[k++] = (char)('0' + n / 100);
        buf[k++] = (char)('0' + n / 10 % 10);
        buf[k++] = (char)('0' + n % 10);
        buf[k] = 0;
        return buf;
    }
    }
    return NULL;
}

static int wrap(int v, int d, int n) {
    return (v + d + n) % n;
}

// A row shown in grey, without arrows, that does not change: the ruleset (kept with the save), and the dialogue's
// font and size with Text: GBA (the game's own text has one face, one size).
static int row_locked(int row) {
    return row == ROW_RULESET || (gPortUiOriginal && (row == ROW_FONT || row == ROW_FONT_SIZE));
}

// Left / right on a row: the next value (wrapping round, the volume and the game speed stop at their ends).
static void row_change(int row, int d) {
    if (row < ROW_MOD && row_locked(row))
        return;
    if (row >= ROW_PACK) { // a pack, from the title screen only: not added, A picks its ROM; added, on / off
        int k = row - ROW_PACK, st = port_pack_row_state(k);
        if (sOpt.from_field || st == 2)
            play_sound_effect(6);
        else if (st == 0)
            play_sound_effect(d == 2 && port_pack_row_pick(k) ? 4 : 6);
        else
            play_sound_effect(port_pack_row_toggle(k) ? 2 : 6);
        return;
    }
    if (row >= ROW_MOD) { // a mod on / off (not one with an error, not the "no mods" row)
        if (row != ROW_MOD_NONE && port_mods_state(row - ROW_MOD) != 2) {
            port_mods_toggle(row - ROW_MOD);
            play_sound_effect(2);
        }
        return;
    }
    switch (row) {
    case ROW_TEXT_SPEED:
        gPortTextSpeed = wrap(gPortTextSpeed, d, 4);
        break;
    case ROW_LANG: // the menus' and screens' language (the options screen at once, the others from the next on)
        port_ui_set_lang(wrap(port_ui_lang(), d, gPortUiLangCount));
        options_tab_art();
        break;
    case ROW_MESSAGES:
        gOptionSkipMessages ^= 1;
        break;
    case ROW_TIME:
        gOptionTimeLimit = wrap(gOptionTimeLimit, d, 3);
        break;
    case ROW_BGM:
        gOptionBattleMusic = wrap(gOptionBattleMusic, d, 3);
        if (!sOpt.from_field) // a sample (from the field the area's song stays: it could not be put back)
            play_song(gBattleMusicOptionSongs[gOptionBattleMusic]);
        return;
#if EXP_OPTION_SCENE
    case ROW_SCENE:
        gSaveStatus.sceneOff ^= 1;
        break;
#endif
    case ROW_SPEED:
        if (gPortSpeed + d < 1 || gPortSpeed + d > 5)
            return;
        gPortSpeed += d;
        break;
    case ROW_HD_TEXT: // at once on this screen, as the language (its title art or HD words); the others on entry
        if (port_game_text_gba_only())
            return;   // the language's own font has no HD text yet
        gPortHdText ^= 1;
        gPortUiOriginal = !gPortHdText;
        options_tab_art();
        break;
    case ROW_FULLSCREEN:
        gPortFullscreen ^= 1;
        port_video_apply();
        break;
    case ROW_SCALE:
        gPortIntegerScale ^= 1;
        port_video_apply();
        break;
    case ROW_VOLUME:
        if (gPortVolume + d < 0 || gPortVolume + d > 10)
            return;
        gPortVolume += d;
        break;
    case ROW_FONT: // the dialogue's face (the description below shows it at once)
        if (port_msg_face_count() < 2)
            return;
        gPortTextFont = wrap(gPortTextFont, d, port_msg_face_count());
        break;
    case ROW_FONT_SIZE:
        gPortTextSize ^= 1;
        break;
    case ROW_WIDE: // the field 360 px wide (port_main.c); the window keeps its size
        gPortWide ^= 1;
        port_video_apply();
        break;
    case ROW_VOXEL: // the field in 3D (port_voxel.c): the game underneath is the same
        gPortVoxel ^= 1;
        break;
    case ROW_SONG_TEST:
        sOpt.song_test = (u8)wrap(sOpt.song_test, d, SONG_TESTS);
        break;
    case ROW_SE_TEST:
        sOpt.se_test = (u8)wrap(sOpt.se_test, d, SE_TESTS);
        break;
    case ROW_ICONS:
        gPortButtons = wrap(gPortButtons + 1, d, 6) - 1;
        gPortButtonsArg = 0; // chosen here: saved, whatever --buttons said
        break;
    default:
        return;
    }
    play_sound_effect(2);
}

// ---------------------------------------------------------------- the background

static u16 *bg_map(u16 bgcnt) {
    return (u16 *)(VRAM + ((bgcnt >> 8) & 0x1F) * 0x800);
}

// The Medaparts list's art, then: the title bar without its word, the header and list cleared, five long bars.
// A bar for each row the tab has (up to VISIBLE), on BG2.
static void options_bars(void) {
    u16 *bg2 = bg_map(REG_BG2CNT);
    s32 x, y, i, n = kTabs[sOpt.tab].count;

    for (i = 0; i < 32 * 32; i++)
        bg2[i] = 0;
    for (i = 0; i < VISIBLE && i < n; i++)
        for (y = 0; y < 2; y++)
            for (x = 0; x < 27; x++)
                bg2[(3 + i * 2 + y) * 32 + 2 + x] = sOpt.bar[y][x];
}

// The title menu's OPTIONS word's green (fill 1-3 light to dark, drop 13, rim 15), as the titles' style reads it.
#define RGB5(r, g, b) ((r) | (g) << 5 | (b) << 10)
static const u16 kTitleGreen[16] __attribute__((aligned(4))) = {0, RGB5(2, 31, 19), RGB5(1, 27, 12), RGB5(0, 23, 6), 0, 0, 0, 0, 0, 0, 0, 0,
                                               0, RGB5(4, 22, 0), 0, RGB5(0, 12, 0)};

static u16 sBg1Built[32 * 32]; // BG1 as built from the Medaparts list's art (tabs without their own)

static void options_build_bg(void) {
    u16 *bg0 = bg_map(REG_BG0CNT), *bg1 = bg_map(REG_BG1CNT), *bg2 = bg_map(REG_BG2CNT);
    s32 x, y, i;

    u16 art[32 * 32];
    s32 n;

    for (y = 0; y < 2; y++) // the bar: its left end, the middle twice, the right part (its rows 5-6, cells 10-29)
        for (x = 0; x < 27; x++)
            sOpt.bar[y][x] = bg2[(5 + y) * 32 + (x < 2 ? 10 + x : x < 17 ? 12 + (x - 2) % 8 : 20 + x - 17)];
    n = port_opt_art(0, ART_TILES, 0, art); // the edited bars (ui_referencia/telas/OptionsScreen/bg2.png): its first one
    if (n)
        for (y = 0; y < 2; y++)
            for (x = 0; x < 27; x++)
                sOpt.bar[y][x] = art[(3 + y) * 32 + 2 + x];
    sOpt.art_bg1 = ART_TILES + n;
    options_bars();
    for (y = 0; y < 2; y++) // the title bar: its plain part (cell 25) over the word
        for (x = 2; x < 32; x++)
            bg1[y * 32 + x] = bg1[y * 32 + 25];
    for (i = 2 * 32; i < 32 * 32; i++)
        bg1[i] = 0;
    CpuCopy16(bg1, sBg1Built, sizeof(sBg1Built));
    for (x = 16; x < 26; x++) // BG0: the part type's word out, the L / R icons kept aside
        bg0[x] = bg0[32 + x] = 0;
    for (i = 0; i < 4; i++) {
        sOpt.lr_cells[i] = bg0[(i >> 1) * 32 + 14 + (i & 1)];
        sOpt.lr_cells[4 + i] = bg0[(i >> 1) * 32 + 26 + (i & 1)];
    }
}

// The tab's BG1 and its word colours (OBJ palette 12). With the game's text (Text: GBA), the tab's edited art if
// there is one (ui_referencia/telas/OptionsScreen/bg1_*<tab>.png: the title, the tab's word and L / R drawn in the
// game's pixels); else the title bar built from the Medaparts list's, the words in HD over it.
static void options_tab_art(void) {
    u16 *bg1 = bg_map(REG_BG1CNT), art[32 * 32];
    s32 i;
    sOpt.tab_art = gPortUiOriginal && port_opt_art(1 + sOpt.tab, sOpt.art_bg1, !sOpt.from_field, art);
    if (sOpt.tab_art)
        for (i = 0; i < 32 * 32; i++)
            bg1[i] = art[i];
    else
        CpuCopy16(sBg1Built, bg1, sizeof(sBg1Built));
    port_opt_tab_palette(sOpt.tab, (u16 *)(PLTT + 0x200 + 12 * 32));
}

// The GBA's L / R icons on BG0 with the game's own icons (--buttons gba), else blank cells under the HD ones.
static void options_lr_cells(void) {
    u16 *bg0 = bg_map(REG_BG0CNT);
    s32 gba = port_icon_set() == 4 && !sOpt.tab_art, i;
    for (i = 0; i < 4; i++) {
        bg0[(i >> 1) * 32 + 14 + (i & 1)] = gba ? sOpt.lr_cells[i] : 0;
        bg0[(i >> 1) * 32 + 26 + (i & 1)] = gba ? sOpt.lr_cells[4 + i] : 0;
    }
}

static void options_load_gfx(void) {
    u32 zero = 0;

    REG_DISPCNT = 0x60;
    CpuFastSet(&zero, (void *)VRAM, 0x01004000); // the BGs' VRAM; the sprites' stays (the field's money digits)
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
    options_build_bg();
    CpuFastSet(gMedapartsListBgPalette, (void *)PLTT, 0x70);
    CpuFastSet(gCursorArrowPalette, (void *)(PLTT + 0x3C0), 8);
    // the title: in game in the menus' colours (as SAVE, ITEM...); from the title menu in the green of its OPTIONS
    if (sOpt.from_field)
        CpuFastSet(gMenuBgPalette, (void *)(PLTT + 0x200 + 13 * 32), 8);
    else
        CpuFastSet(kTitleGreen, (void *)(PLTT + 0x200 + 13 * 32), 8);
    options_tab_art();
    set_blend_effect_mode(5, 0x3F, 0x20);
    REG_DISPCNT |= 0x1F60;
    // the list's cursor (as medaparts_list_init_cursor)
    gSpriteEntries[3].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[3].x = 10;
    gSpriteEntries[3].y = ROW_Y(0) + 8;
    gSpriteEntries[3].frame = 0x307;
    gSpriteEntries[3].palette = 14;
    gSpriteEntries[3].frame_table = 0;
    gSpriteEntries[3].order = 0x81;
}

// ---------------------------------------------------------------- each frame

// A mod's row: its name and version, ON / OFF (ERROR in grey for a mod that did not load).
static void options_mod_row(int row, int selected, float y) {
    int k = row - ROW_MOD, st;
    if (row >= ROW_PACK) { // a pack: its name, ON / OFF, or NOT ADDED (wider: from x 146)
        int unused = sOpt.from_field && port_pack_row_unused(row - ROW_PACK);
        st = port_pack_row_state(row - ROW_PACK);
        port_opt_text(unused ? OPT_MENU | OPT_DIM : OPT_MENU, port_opt_str(port_pack_row_label(row - ROW_PACK)), 26,
                      y + 2.7f, 0, NAVY, 1);
        if (st == 0)
            port_opt_value(port_opt_str("pcp_no_rom"), 146, y + 2.7f, NAVY, 1, 82);
        else
            port_opt_value(port_opt_str(st == 3 ? "pcp_off" : "pcp_in"), 186, y + 2.7f, NAVY, 1, 48);
        if (!st || unused || sOpt.from_field)
            port_opt_dim_last();
        else if (selected && (st == 1 || st == 3) && !(gFrameCounter & 8)) {
            port_opt_arrow(150, y - 0.5f, 0, 256 + 14 * 16);
            port_opt_arrow(222, y - 0.5f, 1, 256 + 14 * 16);
        }
        return;
    }
    if (row == ROW_MOD_NONE) {
        port_opt_text(OPT_MENU | OPT_DIM, port_opt_str("pco_mods_none"), 26, y + 2.7f, 0, NAVY, 1);
        return;
    }
    st = port_mods_state(k);
    port_opt_text(st == 2 ? OPT_MENU | OPT_DIM : OPT_MENU, port_mods_label(k), 26, y + 2.7f, 0, NAVY, 1);
    port_opt_value(port_opt_str(st == 2 ? "pco_mods_error" : st ? "pco_v_on" : "pco_v_off"), 186, y + 2.7f,
                   NAVY, 1, 48);
    if (st == 2) {
        port_opt_dim_last();
    } else if (selected && !(gFrameCounter & 8)) {
        port_opt_arrow(150, y - 0.5f, 0, 256 + 14 * 16);
        port_opt_arrow(222, y - 0.5f, 1, 256 + 14 * 16);
    }
}

// The message box: the row's description; on a mod's row the error, or that a change waits for the next start.
static const char *desc_text(int row) {
    if (row >= ROW_PACK)
        return port_opt_str(sOpt.from_field && port_pack_row_unused(row - ROW_PACK) ? "pcp_unused"
                            : sOpt.from_field                                                ? "pcp_title"
                            : port_pack_row_state(row - ROW_PACK) == 2                       ? "pcp_restart"
                            : port_pack_row_state(row - ROW_PACK) == 0                       ? "pcp_d"
                                                                                             : "pcp_toggle_d");
    if (row == ROW_MOD_NONE)
        return port_opt_str("pco_mods_none");
    if (row >= ROW_MOD)
        return port_mods_state(row - ROW_MOD) == 2  ? port_mods_error(row - ROW_MOD)
               : *port_mods_warning(row - ROW_MOD) ? port_mods_warning(row - ROW_MOD)
                                                   : port_opt_str("pco_mods_restart");
    return port_opt_str(row_desc(row));
}

static void options_draw(void) {
    const u8 *rows = kTabs[sOpt.tab].rows;
    int count = kTabs[sOpt.tab].count, i;
    char buf[48];

    options_lr_cells();
    port_opt_begin();
    if (!sOpt.tab_art) { // (the edited art has them)
        port_opt_text(OPT_STYLED, port_opt_str("pco_title"), 18, 11, 0, 256 + 13 * 16, 4); // OBJ palette 13: see load
        port_opt_text(OPT_STYLED, port_opt_str(kTabs[sOpt.tab].name), 168, 11, 1, 256 + 12 * 16, 4);
        port_opt_icon("L_Button", 112, -1, 16, 16);
        port_opt_icon("R_Button", 208, -1, 16, 16);
    }
    for (i = 0; i < VISIBLE && sOpt.top + i < count; i++) {
        int row = rows[sOpt.top + i];
        float y = ROW_Y(i) + 8; // the bar's middle
        const char *v;
        if (row >= ROW_MOD) {
            options_mod_row(row, sOpt.top + i == sOpt.row, y);
            continue;
        }
        if (row_locked(row)) { // in grey, no arrows
            port_opt_text(OPT_MENU | OPT_DIM, port_opt_str(row_label(row)), 26, y + 2.7f, 0, NAVY, 1);
            port_opt_value(row_value(row, buf), 186, y + 2.7f, NAVY, 1, 48);
            port_opt_dim_last();
            continue;
        }
        port_opt_text(OPT_MENU, port_opt_str(row_label(row)), 26, y + 2.7f, 0, NAVY, 1);
        if (row >= ROW_KEY && row < ROW_RESET) {
            int slot = kKeyOrder[row - ROW_KEY];
            if (sOpt.waiting && sOpt.top + i == sOpt.row)
                port_opt_key(-1, (gFrameCounter & 16) ? "?" : "", 186, y - 0.5f);
            else
                port_opt_key(slot, NULL, 186, y - 0.5f);
        } else if ((v = row_value(row, buf)) != NULL) {
            port_opt_value(v, 186, y + 2.7f, NAVY, 1, 48);
            if (sOpt.top + i == sOpt.row && !(gFrameCounter & 8)) { // blinking, as the game's
                port_opt_arrow(150, y - 0.5f, 0, 256 + 14 * 16);
                port_opt_arrow(222, y - 0.5f, 1, 256 + 14 * 16);
            }
        }
    }
    if (sOpt.top > 0 && !(gFrameCounter & 8))
        port_opt_arrow(120, ROW_Y(0) - 5, 3, 256 + 14 * 16);
    if (sOpt.top + VISIBLE < count && !(gFrameCounter & 8))
        port_opt_arrow(120, ROW_Y(VISIBLE) + 1, 2, 256 + 14 * 16);
    port_opt_text(OPT_MSG, desc_text(rows[sOpt.row]), 16, 122.7f, 0, INK, 0);
    gSpriteEntries[3].y = ROW_Y(sOpt.row - sOpt.top) + 8;
    sprite_bob_x(3, gFrameCounter, 10);
    if (gFrameCounter & 1) { // the background scrolls (as the Medaparts list's)
        gBg3Scroll.x++;
        gBg3Scroll.y++;
    }
}

// A key for the row being remapped: Escape cancels; a key another button has is swapped with this one's.
static void options_wait_key(void) {
    int slot = kKeyOrder[kTabs[sOpt.tab].rows[sOpt.row] - ROW_KEY], k = port_take_key(), i;
    if (!k && ++sOpt.wait_timer < 600)
        return;
    if (k == 41 /* SDL_SCANCODE_ESCAPE */ || !k) {
        play_sound_effect(5);
    } else if ((k >= 30 && k <= 34) || k == 43 || k == 68) { // 1-5 (game speed), Tab (fast), F11 (full screen)
        play_sound_effect(6);
        return;
    } else {
        for (i = 0; i < 10; i++)
            if (gPortKeys[i] == k)
                gPortKeys[i] = gPortKeys[slot];
        gPortKeys[slot] = k;
        play_sound_effect(4);
    }
    sOpt.waiting = 0;
    sOpt.hold = 1; // the key's press is not read as the game's
}

static void options_input(void) {
    const u8 *rows = kTabs[sOpt.tab].rows;
    int count = kTabs[sOpt.tab].count, row = rows[sOpt.row];

    if (sOpt.waiting) {
        options_wait_key();
        return;
    }
    if (sOpt.hold) {
        if (KEYS_LO(gHeldKeys) || (KEYS_HI(gHeldKeys) & 3))
            return;
        sOpt.hold = 0;
    }
    if (KEYS_HI(gNewKeys) & (L_BUTTON_HI | R_BUTTON_HI)) {
        if (sOpt.tab == 0 && rows[sOpt.row] == ROW_BGM && !sOpt.from_field)
            play_song(1);
        sOpt.tab = wrap(sOpt.tab, KEYS_HI(gNewKeys) & R_BUTTON_HI ? 1 : -1, TAB_COUNT);
        sOpt.row = sOpt.top = 0;
        options_bars();
        options_tab_art();
        play_sound_effect(2);
    } else if (KEYS_LO(gRepeatKeys) & (DPAD_UP | DPAD_DOWN)) {
        if (row == ROW_BGM && !sOpt.from_field)
            play_song(1);
        sOpt.row = wrap(sOpt.row, KEYS_LO(gRepeatKeys) & DPAD_DOWN ? 1 : -1, count);
        if (sOpt.row < sOpt.top)
            sOpt.top = sOpt.row;
        if (sOpt.row >= sOpt.top + VISIBLE)
            sOpt.top = sOpt.row - VISIBLE + 1;
        if (rows[sOpt.row] == ROW_BGM && !sOpt.from_field)
            play_song(gBattleMusicOptionSongs[gOptionBattleMusic]);
        play_sound_effect(2);
    } else if (KEYS_LO(gRepeatKeys) & (DPAD_LEFT | DPAD_RIGHT)) {
        row_change(row, KEYS_LO(gRepeatKeys) & DPAD_RIGHT ? 1 : -1);
    } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        if (row >= ROW_KEY && row < ROW_RESET) {
            port_take_key(); // the press that chose the row
            sOpt.waiting = 1;
            sOpt.wait_timer = 0;
            play_sound_effect(4);
        } else if (row == ROW_RESET) {
            port_options_reset_keys();
            play_sound_effect(4);
        } else if (row >= ROW_MOD) {
            row_change(row, row >= ROW_PACK ? 2 : 1);
        } else if (row == ROW_SONG_TEST) { // the song, until the screen is left (the one before comes back then)
            if (sOpt.song_back < 0)
                sOpt.song_back = gSoundWork->songId;
            play_song(gSoundTestSongs[sOpt.song_test]);
        } else if (row == ROW_SE_TEST) {
            play_sound_effect(gSoundTestEffects[sOpt.se_test]);
        }
    } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
        play_sound_effect(5);
        gGameSubState = 7;
    }
}

// ---------------------------------------------------------------- the states

static const u8 kEmptyMessage[] = {0xFF, 4};

// From the title menu (A on Options) or the field menu: the screen fades out, then this one comes in.
void options_screen_open(int from_field) {
    sOpt.from_field = (u8)from_field;
    int k, n = 0, mods = port_mods_count() < MODS_MAX ? port_mods_count() : MODS_MAX;
    int packs = port_pack_row_count() < PACKS_MAX ? port_pack_row_count() : PACKS_MAX;
    sOpt.tab = sOpt.row = sOpt.top = sOpt.waiting = sOpt.hold = 0;
    sOpt.song_back = -1;
    for (k = 0; k < packs; k++) // the MODS tab: the packs, then a row per mod, or the "no mods" row
        sModRows[n++] = (u8)(ROW_PACK + k);
    for (k = 0; k < mods; k++)
        sModRows[n++] = (u8)(ROW_MOD + k);
    if (!mods)
        sModRows[n++] = ROW_MOD_NONE;
    kTabs[4].count = (u8)n;
    gGameMode = GAME_MODE_MENU;
    gGameState = 13;
    gGameSubState = 0;
}

void options_screen_update(void) {
    switch (gGameSubState) {
    case 0: // the screen before: to black
        palette_backup_from_hardware();
        sOpt.step = 0;
        gGameSubState++;
        break;
    case 1:
        bg_palettes_blend_masked_now(0, sOpt.step * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0, sOpt.step * 4, 0xFFFF);
        if (++sOpt.step > 8)
            gGameSubState++;
        break;
    case 2:
        options_load_gfx();
        options_draw();
        gGameSubState++;
        break;
    case 3:
        options_draw();
        if (update_blend_effect())
            gGameSubState++;
        break;
    case 4: // the message box, empty: the descriptions are drawn in it
        options_draw();
        text_window_init(1, 2, 0);
        gGameSubState++;
        break;
    case 5:
        options_draw();
        if (run_message(kEmptyMessage))
            gGameSubState++;
        break;
    case 6:
        options_input();
        options_draw();
        break;
    case 7: // B: out
        port_options_save();
        set_blend_effect_mode(6, 0x3F, 0x20);
        options_draw();
        gGameSubState++;
        break;
    case 8:
        options_draw();
        if (!update_blend_effect())
            break;
        port_opt_end();
        gSpriteEntries[3].flags = 0;
        if (sOpt.from_field) {
            if (sOpt.song_back >= 0) // the sound test played a song: the area's again
                play_song((u32)sOpt.song_back);
            gGameMode = GAME_MODE_MENU_BATTLE;
            gGameState = MODE0_STATE_FIELD_MENU;
            gGameSubState = 16;
        } else {
            play_song(1);
            gGameState = MODE2_STATE_TITLE_MENU;
            gGameSubState = 0;
        }
        break;
    }
}
#else
typedef int options_screen_empty;
#endif
