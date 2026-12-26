// Game state 4: the Medals screen (Medawatch > Medals): the Medal list, a Medal's pages (Ability, Medaforce,
// Rotation, Skill), the START help, and the drawing helpers for Medal sprites, names, levels and skill bars.

#include "global.h"
#include "constants/medals.h"
#include "constants/sprites.h"

// gSpriteEntries work[] indices
#define MEDALS_SPR_BLINK_TIMER 0x7 // trade choice cursor (sprite 7): blink frames, 0-30
#define MEDALS_SPR_CLOSE_STEP 0x9  // trade choice cursor: gMedalTradeChoiceCloseSteps index

static void medals_scroll_bg(void);
static void medals_list_set_cursor_from_medal(void);
static void count_owned_medals(void);
static void render_medal_sprite_tile(void);
static void render_medal_list_entries(void);
static void render_medal_slots_in_menu(void);
static void render_medal_name_display(void);
static void medals_list_init_tab_arrows(void);
static void medals_list_init_cursor(void);
static void medals_list_blink_tab_arrows(void);
static void medals_list_row_input(void);
static void medals_list_tab_input(void);
static void medals_list_update_swap_marker(void);
static void medals_list_swap_input(void);
static void decompress_active_medal_sprite(void);
#ifdef PORTABLE
void port_medal_sprite_pal(u32 sprite, int id, int form);
#endif
static void init_active_medal_battle_sprites(void);

#ifdef PORTABLE
// ---------------------------------------------------------------- tabs past the game's 5 (Medal slots 30 on,
// platform/pc/port_medals_wide.c): as many tabs as the last owned slot needs, 5 shown at a time and sliding with
// the cursor, like the Medaparts list. With 5 or fewer the game's own drawing stays. Tabs 1-5 are the game's pixels
// (read from VRAM when the screen loads); 6 on are drawn from the user's art: a blank tab (the number's box in the
// tab's colour) and the digits of base numeros.png, 5x6 on a normal tab, 5x8 on the selected one; two digits at
// x 3 and 8 (the two-digit blank), one at x 6. Colours are BG bank 13's indices.
#define TAB_SEL_TILE 0x300 // gMedalsTabNumberTiles: the selected tab's 4 tiles (the game's BG1 tab rows use them)
// the 5 normal tabs shown (BG2), 4 tiles each: the game's tab tiles no other place of the screen uses (0x225-0x229
// are also its frame), then the rest of gMedalsTabNumberTiles (the other selected tabs, unused here)
static const u16 kTabNormalTiles[20] = {0x220, 0x221, 0x222, 0x223, 0x224, 0x22A, 0x22B, 0x22C, 0x22D, 0x22E,
                                        0x22F, 0x230, 0x231, 0x232, 0x233, 0x304, 0x305, 0x306, 0x307, 0x308};
static const char kTabBlank[2][2][16][17] = {
    {{"0000000000000000", "0000000000000000", "0000ffffffff0000", "000fcbbbbbbcf000", "000fcddddddcf000", "00fcddddddddcf00", "00fcddddddddcf00", "0fcddddddddddcf0", "0fcddddddddddcf0", "fcddddddddddddcf", "fcddddddddddddcf", "ffffffffffffffff", "bbbbbbbbbbbbbbbb", "dddddddddddddddd", "dddddddddddddddd", "dddddddddddddddd"},
     {"0000000000000000", "0000000000000000", "0000aaaaaaaa0000", "000a76666667a000", "000a78888887a000", "00a7888888887a00", "00a7888888887a00", "0a788888888887a0", "0a788888888887a0", "a78888888888887a", "a78888888888887a", "aa888888888888aa", "ca888888888888ac", "da888888888888ad", "daaaaaaaaaaaaaad", "deeeeeeeeeeeeeed"}},
    {{"0000000000000000", "0000000000000000", "0000ffffffff0000", "000fcbbbbbbcf000", "000fcddddddcf000", "00fddddddddddf00", "00fddddddddddf00", "0fcddddddddddcf0", "0fcddddddddddcf0", "fcddddddddddddcf", "fcddddddddddddcf", "ffffffffffffffff", "bbbbbbbbbbbbbbbb", "dddddddddddddddd", "dddddddddddddddd", "dddddddddddddddd"},
     {"0000000000000000", "0000000000000000", "0000aaaaaaaa0000", "000a76666667a000", "000a78888887a000", "00a8888888888a00", "00a8888888888a00", "0a788888888887a0", "0a788888888887a0", "a78888888888887a", "a78888888888887a", "aa888888888888aa", "ca888888888888ac", "da888888888888ad", "daaaaaaaaaaaaaad", "deeeeeeeeeeeeeed"}}};
// base numeros.png: digit d's 5x8 (the normal tab takes the first 6 rows); 4 = brown, 1 = yellow, 0 = the tab
static const char kTabDigit[10][8][6] = {
    {"44444", "41114", "41414", "41414", "41414", "41414", "41114", "44444"},
    {"4444 ", "4114 ", "4414 ", " 414 ", " 414 ", "44144", "41114", "44444"},
    {"44444", "41114", "44414", "41114", "41444", "41444", "41114", "44444"},
    {"44444", "41114", "44414", "41114", "44414", "44414", "41114", "44444"},
    {"44444", "41414", "41414", "41414", "41114", "44414", "  414", "  444"},
    {"44444", "41114", "41444", "41114", "44414", "44414", "41114", "44444"},
    {"44444", "41114", "41444", "41114", "41414", "41414", "41114", "44444"},
    {"44444", "41114", "44414", "  414", "  414", "  414", "  414", "  444"},
    {"44444", "41114", "41414", "41114", "41414", "41414", "41114", "44444"},
    {"44444", "41114", "41414", "41414", "41114", "44414", "41114", "44444"}};
static u8 sTabFirst;           // the first tab shown
static u8 sGameTab[2][5][256]; // the game's tabs 1-5, normal / selected, as colour indices (16x16)
static u16 sSwapSlot;          // Select's picked slot + 1 (0: none); the game keeps slot | 0x80 in partSlot (a byte)

static u32 medals_tab_count(void) {
    u32 i, last = 0;
    for (i = 0; i < MEDALS_MAX; i++)
        if (gMedals[i].flags & MEDAL_FLAG_OWNED)
            last = i;
    return last / 6 + 1 > 5 ? last / 6 + 1 : 5;
}

static u8 tile_pixel(u32 entry, u32 x, u32 y) {
    const u8 *t = (const u8 *)BG_VRAM + (entry & 0x3FF) * 32;
    if (entry & 0x400)
        x = 7 - x;
    if (entry & 0x800)
        y = 7 - y;
    return (t[y * 4 + x / 2] >> ((x & 1) * 4)) & 15;
}

// the 16x16 picture of the 2x2 tiles at tilemap entries e[0..3] (top-left, top-right, bottom-left, bottom-right)
static void tab_read(const u16 *e, u8 *img) {
    u32 x, y;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++)
            img[y * 16 + x] = tile_pixel(e[(y / 8) * 2 + x / 8], x & 7, y & 7);
}

// img into tiles[0..3] (top-left, top-right, bottom-left, bottom-right)
static void tab_write(const u16 *tiles, const u8 *img) {
    u32 k, x, y;
    for (k = 0; k < 4; k++) {
        u8 *t = (u8 *)BG_VRAM + tiles[k] * 32;
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x += 2) {
                u32 px = (k & 1) * 8 + x, py = (k >> 1) * 8 + y;
                t[y * 4 + x / 2] = (u8)(img[py * 16 + px] | img[py * 16 + px + 1] << 4);
            }
    }
}

// on load, before anything is drawn over them: the game's tabs (BG2's row, the selected ones in TAB_SEL_TILE's
// gMedalsTabNumberTiles, 4 tiles a tab)
static void medals_tabs_read_game(void) {
    const u16 *bg2 = (const u16 *)(BG_VRAM + BGCNT_SCREEN_OFFSET(REG_BG2CNT));
    u32 t;
    for (t = 0; t < 5; t++) {
        u16 e[4] = {bg2[2 * 32 + 5 + t * 2], bg2[2 * 32 + 6 + t * 2], bg2[3 * 32 + 5 + t * 2], bg2[3 * 32 + 6 + t * 2]};
        u16 s[4] = {TAB_SEL_TILE + t * 4, TAB_SEL_TILE + t * 4 + 1, TAB_SEL_TILE + t * 4 + 2, TAB_SEL_TILE + t * 4 + 3};
        tab_read(e, sGameTab[0][t]);
        tab_read(s, sGameTab[1][t]);
    }
    sSwapSlot = gGameWork.partSlot & 0x80 ? sSwapSlot : 0;
    sTabFirst = 0; // medals_tabs_draw slides it to the cursor's tab
}

static u8 hexval(char c) {
    return c >= 'a' ? c - 'a' + 10 : c - '0';
}

// tab number n (1-99), sel: the selected one
static void tab_image(u32 n, u32 sel, u8 *img) {
    u32 i, x, y, k, nd = n > 9 ? 2 : 1;
    if (n <= 5) {
        for (i = 0; i < 256; i++)
            img[i] = sGameTab[sel][n - 1][i];
        return;
    }
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++)
            img[y * 16 + x] = hexval(kTabBlank[nd - 1][sel][y][x]);
    for (k = 0; k < nd; k++) {
        u32 d = nd == 2 ? (k ? n % 10 : n / 10) : n, ox = nd == 2 ? 3 + k * 5 : 6;
        for (y = 0; y < (sel ? 8u : 6u); y++)
            for (x = 0; x < 5; x++) {
                char c = kTabDigit[d][y][x];
                if (c != ' ')
                    img[(5 + y) * 16 + ox + x] = hexval(c);
            }
    }
}

// the tab row: the 5 shown (BG2), the selected one over them (BG1), as the game's gUiTilemaps[0x4B + tab] does
static void medals_tabs_draw(void) {
    u16 *bg1 = (u16 *)(BG_VRAM + BGCNT_SCREEN_OFFSET(REG_BG1CNT));
    u16 *bg2 = (u16 *)(BG_VRAM + BGCNT_SCREEN_OFFSET(REG_BG2CNT));
    u32 n = medals_tab_count(), p, x;
    u8 img[256];
    if (n <= 5 && sTabFirst == 0) {
        write_tilemap_rect(10, 2, 5, 2, gUiTilemaps[gGameWork.listTab + 0x4B], REG_BG1CNT, 0x200);
        return;
    }
    if (gGameWork.listTab < sTabFirst)
        sTabFirst = gGameWork.listTab;
    if (gGameWork.listTab > sTabFirst + 4)
        sTabFirst = gGameWork.listTab - 4;
    if (sTabFirst + 5 > n)
        sTabFirst = n - 5;
    static const u16 kSel[4] = {TAB_SEL_TILE, TAB_SEL_TILE + 1, TAB_SEL_TILE + 2, TAB_SEL_TILE + 3};
    for (p = 0; p < 5; p++) {
        const u16 *t = kTabNormalTiles + p * 4;
        tab_image(sTabFirst + p + 1, 0, img);
        tab_write(t, img);
        for (x = 0; x < 2; x++) {
            bg2[2 * 32 + 5 + p * 2 + x] = 0xD000 | t[x];
            bg2[3 * 32 + 5 + p * 2 + x] = 0xD000 | t[2 + x];
            bg1[2 * 32 + 5 + p * 2 + x] = 0xD200; // the game's empty tile
            bg1[3 * 32 + 5 + p * 2 + x] = 0xD200;
        }
    }
    p = gGameWork.listTab - sTabFirst;
    tab_image(gGameWork.listTab + 1, 1, img);
    tab_write(kSel, img);
    for (x = 0; x < 2; x++) {
        bg1[2 * 32 + 5 + p * 2 + x] = 0xD000 | (TAB_SEL_TILE + x);
        bg1[3 * 32 + 5 + p * 2 + x] = 0xD000 | (TAB_SEL_TILE + 2 + x);
    }
}
#define MEDALS_TABS_DRAW() medals_tabs_draw()
#define SWAP_PICKED() (sSwapSlot != 0)
#define SWAP_SLOT() ((u32)sSwapSlot - 1)
#define SWAP_SET(s) (sSwapSlot = (u16)((s) + 1), gGameWork.partSlot = 0x80)
#define SWAP_CLEAR() (sSwapSlot = 0, gGameWork.partSlot = 0)
#else
#define MEDALS_TABS_DRAW() write_tilemap_rect(10, 2, 5, 2, gUiTilemaps[gGameWork.listTab + 0x4B], REG_BG1CNT, 0x200)
#define SWAP_PICKED() (gGameWork.partSlot & 0x80)
#define SWAP_SLOT() (gGameWork.partSlot & 0x7F)
#define SWAP_SET(s) (gGameWork.partSlot = (s) + 0x80)
#define SWAP_CLEAR() (gGameWork.partSlot = 0)
#endif
#if EXP_MEDALIA
// The Medalia page (the 5th, L/R, while the ruleset turns Medalia on; not from a Robattle): sub-states 0x70 on, past
// the image's handler table (medals_screen_update runs them). Text and the help line from medalia_text.inc.
#include <stdio.h>
#include "medalia_text.inc"
const char *port_ui_lang_code(void); // platform/pc/port_text.c
static void medalia_page_state(void);
static u32 medal_page_count(void) {
    return port_medalia_on() && gGameWork.openedFrom != 2 ? 5 : 4;
}
#define MEDAL_PAGE_PREV() ((gGameWork.medalPage + medal_page_count() - 1) % medal_page_count())
#define MEDAL_PAGE_NEXT() ((gGameWork.medalPage + 1) % medal_page_count())
#else
#define MEDAL_PAGE_PREV() ((gGameWork.medalPage - 1) & 3)
#define MEDAL_PAGE_NEXT() ((gGameWork.medalPage + 1) & 3)
#endif
static void draw_medal_position_tile(void);
static void medal_page_draw_icon(void);
static void medal_skill_draw_icon(void);
static void medal_page_draw_kind_name(void);
static void medal_page_draw_name(void);
static void medal_page_draw_level(void);
static void medal_skill_draw_level(void);
static void medal_ability_draw_attribute(void);
static void medal_ability_draw_aim(void);
static void medal_ability_draw_compatibility(void);
static void medal_page_init_medal_arrows(void);
static void medal_page_blink_medal_arrows(void);
static void medal_page_cycle_medal_input(void);
static void medal_ability_redraw(void);
static void medal_medaforce_draw_list(void);
static void medal_medaforce_draw_selected(void);
static void medal_medaforce_init_cursor(void);
static u32 medal_medaforce_cursor_input(void);
static u32 medal_medaforce_redraw(void);
// Moves the help cursor sprite to entry helpPage.
static void medals_help_move_cursor(void);
// Arrow path under the slots for the Repetition count (MedalData.rotationLen).
static void medal_rotation_draw_repeat_path(void);
static void medal_rotation_redraw(void);
// Up/down arrow sprites 1-2 above and below action slot pageCursor.
static void medal_rotation_init_slot_arrows(void);
// Repetition cursor sprite 3 at slot rotationLen.
static void medal_rotation_init_repeat_cursor(void);
static void medal_rotation_blink_slot_arrows(void);
// UP/DOWN cycles the action (0-7) in slot pageCursor; returns 1 on change.
static u32 medal_rotation_action_input(void);
// LEFT/RIGHT moves the slot cursor pageCursor (0-7); returns 1 on change.
static u32 medal_rotation_slot_input(void);
// LEFT/RIGHT changes the Repetition count (MedalData.rotationLen, 0-7); returns 1 on change.
static u32 medal_rotation_repeat_input(void);
// The next three show the Medabot the Medal is set in (nothing if it's in none).
static void medal_page_load_bot_gfx(void);
static void medal_page_draw_bot_sprite(void);
// guess: legs type icon (load_part_data kind 3 of the legs part)
static void medal_page_draw_bot_legs_type(void);
// guess: a shine sweep over the Skill page, a frame every 2 ticks after 180 ticks
static void medal_skill_animate_shine(void);
static void medal_skill_redraw(void);
static void medal_trade_init_choice_cursor(void);
static void medal_trade_choice_cursor_input(void);

// Game state 4: the Medals screen (runtime-checked from Medawatch > Medals). Sub-states 0-5 = Medal
// list (listTab tab, medalRow row); A opens a Medal's pages, L/R cycle medalPage: 8.. Ability, 24.. Medaforce,
// 40.. Rotation, 56.. Skill. START = help (0x48..).
void medals_screen_update(void) {
    if (link_error_check() == 0) {
#if EXP_MEDALIA
        if (gGameSubState >= 0x70) {
            medalia_page_state();
            return;
        }
#endif
        gMedalsScreenHandlers[gGameSubState]();
    }
}

#ifdef PORTABLE
void port_ui_text(int screen);
#endif

void medals_list_load_gfx(void) {
    u32 zero;

    REG_DISPCNT &= 0xF0FF;
    REG_BG0CNT = 0x500;
    REG_BG1CNT = 0x1801;
    REG_BG2CNT = 0x1902;
    REG_BG3CNT = 0x1A03;
    lz_decompress_dispatch(gMedalsListBgTiles, (void *)BG_CHAR_ADDR(1));
    lz_decompress_dispatch(gMedalsTabNumberTiles, (void *)(BG_VRAM + 0x6000));
    lz_decompress_dispatch(gSmallDigitTiles, (void *)(BG_VRAM + 0x6280));
    lz_decompress_dispatch(gLegTypePedestalTiles, (void *)(BG_VRAM + 0x7400));
    lz_decompress_dispatch(gLegTypePedestalTiles2, (void *)(BG_VRAM + 0x7600));
    lz_decompress_dispatch(gSpriteFontTiles, (void *)(OBJ_VRAM0 + 0x7400));
    lz_decompress_dispatch(gCursorArrowTiles, (void *)(OBJ_VRAM0 + 0x7E00));
    lz_decompress_dispatch(gTradeChoiceWindowTiles, (void *)(BG_VRAM + 0x6A00));
    set_tilemap_and_decompress_bg(0, 0, gMedalsListBg0Tilemap, REG_BG0CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalsListBg1Tilemap, REG_BG1CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalsListBg2Tilemap, REG_BG2CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalsListBg3Tilemap, REG_BG3CNT, 0x200);
#ifdef PORTABLE
    port_ui_text(0);   // PC: the hints as text at the window's resolution (platform/pc/port_text.c)
#endif
    CpuFastSet(gMedalsListBgPalette, (void *)0x05000000, 0x70);
    CpuFastSet(gTradeChoiceWindowPalette, (void *)0x05000160, 8);
    CpuFastSet(gMenuObjPalettes, (void *)0x05000200, 0x40);
    CpuFastSet(gGradientPaletteOlive, (void *)0x05000300, 8);
    CpuFastSet(gGradientPaletteOlive - 0x20, (void *)0x05000320, 8);
    CpuFastSet(gCommonObjPalette, (void *)0x050003A0, 8);
    CpuFastSet(gGradientPaletteOlive + 0x60, (void *)0x05000340, 8);
    CpuFastSet(gCursorArrowPalette, (void *)0x050003C0, 8);
    zero = 0;
    CpuFastSet(&zero, gSpriteEntries, 0x01000800);
    REG_DISPCNT |= 0x1F60;
    medals_list_set_cursor_from_medal();
#ifdef PORTABLE
    medals_tabs_read_game();
#endif
    MEDALS_TABS_DRAW();
    render_medal_sprite_tile();
    render_medal_list_entries();
    render_medal_slots_in_menu();
    render_medal_name_display();
    load_medal_sprite();
    render_medal_level_display();
    medals_list_init_tab_arrows();
    medals_list_init_cursor();
    count_owned_medals();
    decompress_active_medal_sprite();
    init_active_medal_battle_sprites();
    draw_medal_position_tile();
    set_blend_effect_mode(5, 0x3F, 0x20);
    if (gGameWork.openedFrom == 4 && gGameWork.medalsSongStarted == 0) {
        gGameWork.medalsSongStarted = 1;
        play_song(7);
    }
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void medals_list_fade_in(void) {
    medals_scroll_bg();
    medals_list_blink_tab_arrows();
    sprite_bob_x(3, gFrameCounter, 0x18);
    if (update_blend_effect())
        gGameSubState++;
}

void medals_list_handle_input(void) {
    u8 cancel_pressed;

    medals_scroll_bg();
    medals_list_blink_tab_arrows();
    sprite_bob_x(3, gFrameCounter, 0x18);
    medals_list_update_swap_marker();
    medals_list_row_input();
    medals_list_tab_input();
    medals_list_swap_input();
    if ((cancel_pressed = KEYS_LO(gNewKeys) & B_BUTTON)) {
        if (SWAP_PICKED()) {
            play_sound_effect(2);
            SWAP_CLEAR();
            medals_list_update_swap_marker();
        } else {
            play_sound_effect(5);
            gGameSubState++;
        }
    } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        MEDAL_SHOWN_ID = gGameWork.listTab * 6 + gGameWork.medalRow;
        if (gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_OWNED) {
            play_sound_effect(4);
            if (gGameWork.openedFrom == 4)
                gGameSubState = 0x60;
            else {
                gGameWork.medalPage = cancel_pressed;
                set_blend_effect_mode(6, 0x3F, 0x20);
                gGameSubState = 7;
            }
        } else {
            play_sound_effect(6);
        }
    }
}

void medals_list_start_fade_out(void) {
    set_blend_effect_mode(6, 0x3F, 0x20);
    medals_scroll_bg();
    medals_list_blink_tab_arrows();
    sprite_bob_x(3, gFrameCounter, 0x18);
    gGameSubState++;
}

void medals_list_wait_fade(void) {
    medals_scroll_bg();
    medals_list_blink_tab_arrows();
    sprite_bob_x(3, gFrameCounter, 0x18);
    if (update_blend_effect())
        gGameSubState++;
}

void medals_list_exit(void) {
    clear_battle_sprite_slot(0, 0x80);
    if (gGameWork.openedFrom == 4)
        goto_link_scene(0);
    else {
        gGameState = MODE0_STATE_MEDAWATCH;
        gGameSubState = 0x10;
    }
}

void medal_ability_load_gfx(void) {
    u32 zero;

    REG_DISPCNT &= 0xF0FF;
    REG_BG0CNT = 0x500;
    REG_BG1CNT = 0x1801;
    REG_BG2CNT = 0x1902;
    REG_BG3CNT = 0x1A03;
    lz_decompress_dispatch(gMedalAbilityBgTiles, (void *)BG_CHAR_ADDR(1));
    lz_decompress_dispatch(gSmallDigitTiles, (void *)(BG_VRAM + 0x6280));
    lz_decompress_dispatch(gCompatibilityIconTiles, (void *)(BG_VRAM + 0x6800));
    lz_decompress_dispatch(gCursorArrowTiles, (void *)(OBJ_VRAM0 + 0x7E00));
    set_tilemap_and_decompress_bg(0, 0, gMedalAbilityBg0Tilemap, REG_BG0CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalAbilityBg1Tilemap, REG_BG1CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalAbilityBg2Tilemap, REG_BG2CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalAbilityBg3Tilemap, REG_BG3CNT, 0x200);
#ifdef PORTABLE
    port_ui_text(2); // PC: the button icons at the window's resolution (platform/pc/port_text.c)
#endif
    CpuFastSet(gMedalAbilityBgPalette, (void *)0x05000000, 0x70);
    CpuFastSet(gGradientPaletteOlive + 0x70, (void *)0x05000340, 8);
    CpuFastSet(gGradientPaletteOlive + 0x40, (void *)0x05000360, 8);
    CpuFastSet(gGradientPaletteOlive - 0x20, (void *)0x05000380, 8);
    CpuFastSet(gGradientPaletteOlive - 0x10, (void *)0x050003A0, 8);
    CpuFastSet(gCursorArrowPalette, (void *)0x050003C0, 8);
    zero = 0;
    CpuFastSet(&zero, gSpriteEntries, 0x01000800);
    REG_DISPCNT |= 0x1F60;
    gGameWork.helpPage = 0;
    medal_page_draw_icon();
    medal_page_draw_kind_name();
    medal_page_draw_name();
    medal_page_draw_level();
    medal_ability_draw_attribute();
    medal_ability_draw_aim();
    medal_ability_draw_compatibility();
    medal_page_init_medal_arrows();
    set_blend_effect_mode(5, 0x3F, 0x20);
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void medal_page_wait_fade(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    if (update_blend_effect())
        gGameSubState++;
}

void medal_page_open_text_window(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    text_window_init(1, 2, 0);
    gGameSubState++;
}

void medal_ability_show_hint(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    if (run_message(gMenuMessages[4]))
        gGameSubState++;
}

void medal_ability_handle_input(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    medal_page_cycle_medal_input();
    medal_ability_redraw();
    if (KEYS_LO(gNewKeys) & B_BUTTON) {
        play_sound_effect(5);
        gGameSubState++;
    } else if (KEYS_HI(gNewKeys) & L_BUTTON_HI) {
        play_sound_effect(2);
        gGameWork.medalPage = MEDAL_PAGE_PREV();
        gGameSubState = 0x14;
    } else if (KEYS_HI(gNewKeys) & R_BUTTON_HI) {
        play_sound_effect(2);
        gGameWork.medalPage = MEDAL_PAGE_NEXT();
        gGameSubState = 0x14;
    } else if (KEYS_LO(gNewKeys) & START_BUTTON) {
        play_sound_effect(4);
        gGameWork.helpFromPage = 0;
        gGameSubState = 0x48;
    }
}

void medal_page_start_fade_out(void) {
    set_blend_effect_mode(6, 0x3F, 0x20);
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    gGameSubState++;
}

void medal_page_exit(void) {
    u32 zero;
    u32 zero2;

    clear_battle_sprite_slot(0, 0x80);
    switch (gGameWork.openedFrom) {
    case 1:
        MEDAL_SHOWN_MEDAL = MEDAL_SHOWN_ID;
        gGameState = MODE0_STATE_MEDABOTS;
        gGameSubState = 0x10;
        break;
    case 2:
        medal_rotation_store_to_battle_bot();
        zero = 0;
        CpuFastSet(&zero, (void *)0x05000200, 0x01000080);
        zero2 = 0;
        CpuFastSet(&zero2, (void *)0x05000000, 0x01000080);
        gGameState = MODE0_STATE_ROBATTLE;
        gGameSubState = 0x3C;
        break;
    case 0:
    case 3:
    case 4:
        gGameSubState = 0;
        break;
    }
}

void medal_page_switch(void) {
    clear_battle_sprite_slot(0, 0x80);
    switch (gGameWork.medalPage) {
    case 0:
        gGameSubState = 8;
        break;
    case 1:
        gGameSubState = 0x18;
        break;
    case 2:
        gGameSubState = 0x28;
        break;
#if EXP_MEDALIA
    case 4:
        gGameSubState = 0x70;
        break;
#endif
    default:
        gGameSubState = 0x38;
        break;
    }
}

void medal_medaforce_load_gfx(void) {
    u32 zero;

    REG_DISPCNT &= 0xF0FF;
    REG_BG0CNT = 0x500;
    REG_BG1CNT = 0x1801;
    REG_BG2CNT = 0x1902;
    REG_BG3CNT = 0x1A03;
    lz_decompress_dispatch(gMedalMedaforceBgTiles, (void *)BG_CHAR_ADDR(1));
    lz_decompress_dispatch(gSmallDigitTiles, (void *)(BG_VRAM + 0x6280));
    lz_decompress_dispatch(gMedaforceTypeIconTiles, (void *)(BG_VRAM + 0x6000));
    lz_decompress_dispatch(gMedaforceGaugeTiles, (void *)(BG_VRAM + 0x6680));
    lz_decompress_dispatch(gCursorArrowTiles, (void *)(OBJ_VRAM0 + 0x7E00));
    set_tilemap_and_decompress_bg(0, 0, gMedalMedaforceBg0Tilemap, REG_BG0CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalMedaforceBg1Tilemap, REG_BG1CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalMedaforceBg2Tilemap, REG_BG2CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalMedaforceBg3Tilemap, REG_BG3CNT, 0x200);
#ifdef PORTABLE
    port_ui_text(3); // PC: labels and button icons at the window's resolution (platform/pc/port_text.c)
#endif
    CpuFastSet(gMedalMedaforceBgPalette, (void *)0x05000000, 0x70);
    CpuFastSet(gGradientPaletteOlive + 0x30, (void *)0x05000340, 8);
    CpuFastSet(gGradientPaletteOlive + 0x40, (void *)0x05000360, 8);
    CpuFastSet(gGradientPaletteOlive - 0x20, (void *)0x05000380, 8);
    CpuFastSet(gGradientPaletteOlive - 0x10, (void *)0x050003A0, 8);
    CpuFastSet(gCursorArrowPalette, (void *)0x050003C0, 8);
    zero = 0;
    CpuFastSet(&zero, gSpriteEntries, 0x01000800);
    REG_DISPCNT |= 0x1F60;
    gGameWork.helpPage = 0;
    gGameWork.pageCursor = 0;
    medal_page_draw_icon();
    medal_page_draw_kind_name();
    medal_page_draw_name();
    medal_page_draw_level();
    medal_page_init_medal_arrows();
    medal_medaforce_draw_list();
    medal_medaforce_draw_selected();
    medal_medaforce_init_cursor();
    set_blend_effect_mode(5, 0x3F, 0x20);
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void medal_medaforce_wait_fade(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    sprite_bob_x(3, gFrameCounter, 8);
    if (update_blend_effect())
        gGameSubState++;
}

void medal_medaforce_open_text_window(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    sprite_bob_x(3, gFrameCounter, 8);
    text_window_init(1, 2, 0);
    gGameSubState++;
}

void medal_medaforce_show_message(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    sprite_bob_x(3, gFrameCounter, 8);
    if (run_message(gMedaforceDescMessages[medal_medaforce_get_selected()]))
        gGameSubState++;
}

void medal_medaforce_handle_input(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    sprite_bob_x(3, gFrameCounter, 8);
    if (medal_medaforce_cursor_input()) {
        message_next();
        gGameSubState++;
        return;
    }
    medal_page_cycle_medal_input();
    if (medal_medaforce_redraw()) {
        message_next();
        gGameSubState++;
    } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
        play_sound_effect(5);
        gGameSubState = 0x1E;
    } else if (KEYS_HI(gNewKeys) & L_BUTTON_HI) {
        play_sound_effect(2);
        gGameWork.medalPage = MEDAL_PAGE_PREV();
        gGameSubState = 0x24;
    } else if (KEYS_HI(gNewKeys) & R_BUTTON_HI) {
        play_sound_effect(2);
        gGameWork.medalPage = MEDAL_PAGE_NEXT();
        gGameSubState = 0x24;
    } else if (KEYS_LO(gNewKeys) & START_BUTTON) {
        play_sound_effect(4);
        gGameWork.helpFromPage = 1;
        gGameSubState = 0x48;
    }
}

void medal_medaforce_show_message_back(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    sprite_bob_x(3, gFrameCounter, 8);
    if (run_message(gMedaforceDescMessages[medal_medaforce_get_selected()]))
        gGameSubState--;
}

void medal_medaforce_start_fade_out(void) {
    set_blend_effect_mode(6, 0x3F, 0x20);
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    sprite_bob_x(3, gFrameCounter, 8);
    gGameSubState++;
}

void medal_rotation_load_gfx(void) {
    u32 zero;

    REG_DISPCNT &= 0xF0FF;
    REG_BG0CNT = 0x500;
    REG_BG1CNT = 0x1801;
    REG_BG2CNT = 0x1902;
    REG_BG3CNT = 0x1A03;
    lz_decompress_dispatch(gMedalRotationBgTiles, (void *)BG_CHAR_ADDR(1));
    lz_decompress_dispatch(gSmallDigitTiles, (void *)(BG_VRAM + 0x6280));
    lz_decompress_dispatch(gRotationActionIconTiles, (void *)(BG_VRAM + 0x6800));
    lz_decompress_dispatch(gRotationPathTiles, (void *)(BG_VRAM + 0x6C00));
    lz_decompress_dispatch(gLegTypePedestalTiles, (void *)(BG_VRAM + 0x7400));
    lz_decompress_dispatch(gLegTypePedestalTiles2, (void *)(BG_VRAM + 0x7600));
    lz_decompress_dispatch(gCursorArrowTiles, (void *)(OBJ_VRAM0 + 0x7E00));
    set_tilemap_and_decompress_bg(0, 0, gMedalRotationBg0Tilemap, REG_BG0CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalRotationBg1Tilemap, REG_BG1CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalRotationBg2Tilemap, REG_BG2CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalRotationBg3Tilemap, REG_BG3CNT, 0x200);
#ifdef PORTABLE
    port_ui_text(4); // PC: labels and button icons at the window's resolution (platform/pc/port_text.c)
#endif
    CpuFastSet(gMedalRotationBgPalette, (void *)0x05000000, 0x70);
    CpuFastSet(gMenuObjPalettes, (void *)0x05000200, 0x40);
    CpuFastSet(gGradientPaletteGold, (void *)0x05000380, 8);
    CpuFastSet(gGradientPaletteGold + 0x10, (void *)0x050003A0, 8);
    CpuFastSet(gCursorArrowPalette, (void *)0x050003C0, 8);
    zero = 0;
    CpuFastSet(&zero, gSpriteEntries, 0x01000800);
    REG_DISPCNT |= 0x1F60;
    gGameWork.helpPage = 0;
    gGameWork.pageCursor = 0;
    medal_page_draw_icon();
    medal_page_draw_kind_name();
    medal_page_draw_name();
    medal_page_draw_level();
    medal_page_init_medal_arrows();
    medal_rotation_draw_actions();
    medal_rotation_draw_repeat_path();
    medal_page_load_bot_gfx();
    medal_page_draw_bot_sprite();
    medal_page_draw_bot_legs_type();
    set_blend_effect_mode(5, 0x3F, 0x20);
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void medal_rotation_wait_fade(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    if (update_blend_effect())
        gGameSubState++;
}

void medal_rotation_open_text_window(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    text_window_init(1, 2, 0);
    gGameSubState++;
}

void medal_rotation_show_hint(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    if (run_message(gMenuMessages[12]))
        gGameSubState++;
}

void medal_rotation_handle_input(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    medal_page_cycle_medal_input();
    medal_rotation_redraw();
    if (KEYS_LO(gNewKeys) & A_BUTTON) {
        play_sound_effect(4);
        disable_sprites(1, 2);
        gGameWork.pageCursor = 0;
        gGameWork.listTab = 0;
        gGameSubState = 0x30;
    } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
        play_sound_effect(5);
        gGameSubState++;
    } else if (KEYS_HI(gNewKeys) & L_BUTTON_HI) {
        play_sound_effect(2);
        gGameWork.medalPage = MEDAL_PAGE_PREV();
        gGameSubState = 0x34;
    } else if (KEYS_HI(gNewKeys) & R_BUTTON_HI) {
        play_sound_effect(2);
        gGameWork.medalPage = MEDAL_PAGE_NEXT();
        gGameSubState = 0x34;
    } else if (KEYS_LO(gNewKeys) & START_BUTTON) {
        play_sound_effect(4);
        gGameWork.helpFromPage = 2;
        gGameSubState = 0x48;
    }
}

void medal_rotation_start_fade_out(void) {
    set_blend_effect_mode(6, 0x3F, 0x20);
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    gGameSubState++;
}

void medal_rotation_edit_init(void) {
    medals_scroll_bg();
    if (gGameWork.listTab == 0)
        medal_rotation_init_slot_arrows();
    else
        medal_rotation_init_repeat_cursor();
    message_next();
    gGameSubState++;
}

void medal_rotation_edit_show_message(void) {
    const void *msg;

    medals_scroll_bg();
    if (gGameWork.listTab == 0) {
        medal_rotation_blink_slot_arrows();
        msg = gRotationActionMessages[gMedals[MEDAL_SHOWN_ID].rotation[gGameWork.pageCursor]];
    } else {
        msg = gMenuMessages[15];
    }
    if (run_message(msg))
        gGameSubState++;
}

void medal_rotation_edit_input(void) {
    medals_scroll_bg();
    if (gGameWork.listTab == 0) {
        medal_rotation_blink_slot_arrows();
        if (medal_rotation_action_input()) {
            medal_rotation_draw_actions();
            message_next();
            gGameSubState--;
            return;
        }
        if (medal_rotation_slot_input()) {
            message_next();
            gGameSubState--;
            return;
        }
        if (KEYS_LO(gNewKeys) & A_BUTTON) {
            play_sound_effect(4);
            disable_sprites(1, 2);
            medal_rotation_init_repeat_cursor();
            message_next();
            gGameWork.listTab = 1;
            gGameSubState--;
            return;
        }
        if (KEYS_LO(gNewKeys) & B_BUTTON) {
            play_sound_effect(5);
            disable_sprites(1, 2);
            gGameWork.pageCursor = 0;
            medal_page_init_medal_arrows();
            message_next();
            gGameSubState = 0x2B;
            return;
        }
    } else {
        sprite_bob_y(3, gFrameCounter, 0x30);
        if (medal_rotation_repeat_input()) {
            medal_rotation_draw_actions();
            medal_rotation_draw_repeat_path();
            medal_rotation_init_repeat_cursor();
            return;
        }
        if (KEYS_LO(gNewKeys) & A_BUTTON) {
            play_sound_effect(4);
            disable_sprites(3, 1);
            gGameWork.pageCursor = 0;
            medal_page_init_medal_arrows();
            message_next();
            gGameSubState = 0x2B;
            return;
        }
        if (KEYS_LO(gNewKeys) & B_BUTTON) {
            play_sound_effect(5);
            disable_sprites(3, 1);
            medal_rotation_init_slot_arrows();
            message_next();
            gGameWork.listTab = 0;
            gGameSubState--;
            return;
        }
    }
    if (KEYS_LO(gNewKeys) & START_BUTTON) {
        play_sound_effect(4);
        gGameWork.pageCursor |= 0x80;
        gGameWork.helpFromPage = 2;
        gGameSubState = 0x48;
    }
}

void medal_skill_load_gfx(void) {
    u32 zero;

    REG_DISPCNT &= 0xF0FF;
    REG_BG0CNT = 0x500;
    REG_BG1CNT = 0x1801;
    REG_BG2CNT = 0x1902;
    REG_BG3CNT = 0x1A03;
    lz_decompress_dispatch(gMedalSkillBgTiles, (void *)BG_CHAR_ADDR(1));
    lz_decompress_dispatch(gSmallDigitTiles, (void *)(BG_VRAM + 0x7480));
    lz_decompress_dispatch(gMedaforceGaugeTiles, (void *)(BG_VRAM + 0x7880));
    lz_decompress_dispatch(gCursorArrowTiles, (void *)(OBJ_VRAM0 + 0x7E00));
    set_tilemap_and_decompress_bg(0, 0, gMedalSkillBg0Tilemap, REG_BG0CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalSkillBg1Tilemap, REG_BG1CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalSkillBg2Tilemap, REG_BG2CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalSkillBg3Tilemap, REG_BG3CNT, 0x200);
#ifdef PORTABLE
    port_ui_text(5); // PC: labels and button icons at the window's resolution (platform/pc/port_text.c)
#endif
    CpuFastSet(gMedalSkillBgPalette, (void *)0x05000000, 0x70);
    CpuFastSet(gGradientPaletteGold, (void *)0x05000380, 8);
    CpuFastSet(gGradientPaletteGold + 0x10, (void *)0x050003A0, 8);
    CpuFastSet(gCursorArrowPalette, (void *)0x050003C0, 8);
    zero = 0;
    CpuFastSet(&zero, gSpriteEntries, 0x01000800);
    REG_DISPCNT |= 0x1F60;
    gGameWork.subCounter = 0;
    gGameWork.listTab = 0;
    medal_skill_draw_icon();
    medal_page_draw_kind_name();
    medal_page_draw_name();
    medal_skill_draw_level();
    medal_page_init_medal_arrows();
    render_medal_skill_stats();
    medal_skill_load_shine_frame();
    draw_medal_skill_bars();
    set_blend_effect_mode(5, 0x3F, 0x20);
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void medal_skill_wait_fade(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    medal_skill_animate_shine();
    if (update_blend_effect())
        gGameSubState++;
}

void medal_skill_handle_input(void) {
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    medal_skill_animate_shine();
    medal_page_cycle_medal_input();
    medal_skill_redraw();
    if (KEYS_LO(gNewKeys) & B_BUTTON) {
        play_sound_effect(5);
        gGameSubState++;
    } else if (KEYS_HI(gNewKeys) & L_BUTTON_HI) {
        play_sound_effect(2);
        gGameWork.medalPage = MEDAL_PAGE_PREV();
        gGameSubState = 0x44;
    } else if (KEYS_HI(gNewKeys) & R_BUTTON_HI) {
        play_sound_effect(2);
        gGameWork.medalPage = MEDAL_PAGE_NEXT();
        gGameSubState = 0x44;
    }
}

void medal_skill_start_fade_out(void) {
    set_blend_effect_mode(6, 0x3F, 0x20);
    medals_scroll_bg();
    medal_page_blink_medal_arrows();
    medal_skill_animate_shine();
    gGameSubState++;
}

// Debug Skill level editor (sub-state 64, no handler jumps there; UP/DOWN pick a skill, RIGHT/LEFT change its level,
// SELECT, B -> 58)
void medal_skill_debug_edit_input(void) {
    u8 up_pressed;

    medal_skill_debug_init_cursor();
    if ((up_pressed = KEYS_LO(gRepeatKeys) & DPAD_UP)) {
        if (gGameWork.subCounter == 0)
            gGameWork.subCounter = 7;
        else
            gGameWork.subCounter--;
    } else if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
        if (gGameWork.subCounter == 7)
            gGameWork.subCounter = up_pressed;
        else
            gGameWork.subCounter++;
    } else if (KEYS_LO(gRepeatKeys) & DPAD_RIGHT &&
               gMedals[MEDAL_SHOWN_ID].skillLevel[gGameWork.subCounter] != 100) {
        gMedals[MEDAL_SHOWN_ID].skillLevel[gGameWork.subCounter]++;
        render_medal_skill_stats();
    } else if (KEYS_LO(gRepeatKeys) & DPAD_LEFT && gMedals[MEDAL_SHOWN_ID].skillLevel[gGameWork.subCounter] != 0) {
        gMedals[MEDAL_SHOWN_ID].skillLevel[gGameWork.subCounter]--;
        render_medal_skill_stats();
    } else if (KEYS_LO(gNewKeys) & SELECT_BUTTON) {
        gMedals[MEDAL_SHOWN_ID].skillExp[gGameWork.subCounter] = 7;
        draw_medal_skill_bars();
    } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
        clear_battle_sprite_slot(0x7F, 1);
        gGameSubState = 0x3A;
    }
}

void medals_help_load(void) {
    medals_scroll_bg();
    disable_sprites(1, 5);
    CpuFastSet(gHelpCursorPalette, (void *)0x050003C0, 8);
    medals_help_init_cursor();
    message_next();
    gGameSubState++;
}

void medals_help_show_intro(void) {
    medals_scroll_bg();
    if (run_message(gMenuMessages[5]))
        gGameSubState++;
}

void medals_help_cursor_input(void) {
    u8 up_pressed;

    medals_scroll_bg();
    process_sprite_anim_commands(gBattleSpriteAnimScripts[3], 6);
    if ((up_pressed = KEYS_LO(gRepeatKeys) & DPAD_UP)) {
        if (gGameWork.helpPage == 0)
            gGameWork.helpPage = gGameWork.helpPageCount - 1;
        else
            gGameWork.helpPage--;
        goto moved;
    } else if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
        if (gGameWork.helpPage == gGameWork.helpPageCount - 1)
            gGameWork.helpPage = up_pressed;
        else
            gGameWork.helpPage++;
    moved:
        play_sound_effect(2);
        medals_help_move_cursor();
    } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        play_sound_effect(4);
        medals_help_init_cursor();
        message_next();
        gGameSubState++;
    } else if (KEYS_LO(gNewKeys) & (B_BUTTON | START_BUTTON)) {
        play_sound_effect(5);
        gGameSubState = 0x4E;
    }
}

void medals_help_show_text(void) {
    u8 done;

    medals_scroll_bg();
    switch (gGameWork.medalPage) {
    case 0:
        switch (gGameWork.helpPage) {
        case 0:
            done = run_message(gMenuMessages[6]);
            break;
        case 1:
            done = run_message(gMenuMessages[7]);
            break;
        case 2:
            done = run_message(gAttributeHelpMessages[gMedals[MEDAL_SHOWN_ID].attribute]);
            break;
        case 3:
            done = run_message(gSkillTypeHelpMessages[gMedals[MEDAL_SHOWN_ID].aimSkillType]);
            break;
        case 4:
            done = run_message(gMenuMessages[8]);
            break;
        }
        break;
    case 1:
        switch (gGameWork.helpPage) {
        case 0:
            if (gMedals[MEDAL_SHOWN_ID].level > 9) {
                copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility,
                                 3);
                copy_bytes_short(gMedaforceRecords + gGameWork.partAbility * 6, gGameWork.medalGfxRecord, 6);
                done = run_message(gMedaforceTypeHelpMessages[gGameWork.medalGfxRecord[5]]);
            } else {
                done = run_message(gMedaforceTypeHelpMessages[4]);
            }
            break;
        case 1:
            if (gMedals[MEDAL_SHOWN_ID].level > 29) {
                copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility,
                                 3);
                copy_bytes_short(gMedaforceRecords + gGameWork.partSkill * 6, gGameWork.medalGfxRecord, 6);
                done = run_message(gMedaforceTypeHelpMessages[gGameWork.medalGfxRecord[5]]);
            } else {
                done = run_message(gMedaforceTypeHelpMessages[4]);
            }
            break;
        case 2:
            if (gMedals[MEDAL_SHOWN_ID].level > 59) {
                copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility,
                                 3);
                copy_bytes_short(gMedaforceRecords + gGameWork.partSkillType * 6, gGameWork.medalGfxRecord, 6);
                done = run_message(gMedaforceTypeHelpMessages[gGameWork.medalGfxRecord[5]]);
            } else {
                done = run_message(gMedaforceTypeHelpMessages[4]);
            }
            break;
        case 3:
            done = run_message(gMenuMessages[9]);
            break;
        case 4:
            done = run_message(gMenuMessages[10]);
            break;
        case 5:
            switch (gGameWork.pageCursor) {
            case 0:
                if (gMedals[MEDAL_SHOWN_ID].level > 9) {
                    copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3,
                                     &gGameWork.partAbility, 3);
                    copy_bytes_short(gMedaforceRecords + (&gGameWork.partAbility)[gGameWork.pageCursor] * 6,
                                     gGameWork.medalGfxRecord, 6);
                    done = run_message(gMedaforceSkillHelpMessages[gGameWork.medalGfxRecord[1]]);
                } else {
                    done = run_message(gMenuMessages[11]);
                }
                break;
            case 1:
                if (gMedals[MEDAL_SHOWN_ID].level > 29) {
                    copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3,
                                     &gGameWork.partAbility, 3);
                    copy_bytes_short(gMedaforceRecords + (&gGameWork.partAbility)[gGameWork.pageCursor] * 6,
                                     gGameWork.medalGfxRecord, 6);
                    done = run_message(gMedaforceSkillHelpMessages[gGameWork.medalGfxRecord[1]]);
                } else {
                    done = run_message(gMenuMessages[11]);
                }
                break;
            case 2:
                if (gMedals[MEDAL_SHOWN_ID].level > 59) {
                    copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3,
                                     &gGameWork.partAbility, 3);
                    copy_bytes_short(gMedaforceRecords + (&gGameWork.partAbility)[gGameWork.pageCursor] * 6,
                                     gGameWork.medalGfxRecord, 6);
                    done = run_message(gMedaforceSkillHelpMessages[gGameWork.medalGfxRecord[1]]);
                } else {
                    done = run_message(gMenuMessages[11]);
                }
                break;
            }
            break;
        }
        break;
    case 2:
        switch (gGameWork.helpPage) {
        case 0:
            done = run_message(gMenuMessages[13]);
            break;
        case 1:
            done = run_message(gMenuMessages[14]);
            break;
        }
        break;
    }
    if (done) {
        message_next();
        gGameSubState = 0x49;
    }
}

void medals_help_exit(void) {
    medals_scroll_bg();
    disable_sprites(6, 1);
    CpuFastSet(gCursorArrowPalette, (void *)0x050003C0, 8);
    switch (gGameWork.medalPage) {
    case 0:
        message_next();
        medal_page_init_medal_arrows();
        gGameSubState = 0xB;
        break;
    case 1:
        message_next();
        medal_page_init_medal_arrows();
        medal_medaforce_init_cursor();
        gGameSubState = 0x1B;
        break;
    case 2:
        if (gGameWork.pageCursor & 0x80) {
            gGameWork.pageCursor &= 0x7F;
            gGameSubState = 0x30;
        } else {
            message_next();
            medal_page_init_medal_arrows();
            gGameSubState = 0x2B;
        }
        break;
    }
}

// Medals screen sub-states 96-104: A on a Medal in link trade mode (openedFrom == 4) opens a 3-entry choice (cursor
// tradeChoice): 0 opens the Medal's pages, 1 offers it for trade, 2 goes back to the list. Code-read only (needs a link
// partner). guess: the refusal messages are gLinkMessages[9] for Medal flag 0x40 and [8] for a Medal kind the
// partner already has (gLinkTradeData is synced from the partner in link_medal_sync).
void medal_trade_choice_open(void) {
    medals_scroll_bg();
    medals_list_update_swap_marker();
    gSpriteEntries[1].flags &= (u16)~SPRITE_FLAG_VISIBLE;
    gSpriteEntries[2].flags &= (u16)~SPRITE_FLAG_VISIBLE;
    set_tilemap_and_decompress_bg(0x12, 0xC, gTradeChoiceWindowTilemap, REG_BG0CNT, 0x350);
    gGameWork.tradeChoice = 0;
    medal_trade_init_choice_cursor();
    gGameSubState++;
}

void medal_trade_choice_input(void) {
    medals_scroll_bg();
    medals_list_update_swap_marker();
    sprite_bob_x(7, gFrameCounter, 0xA8);
    medal_trade_choice_cursor_input();
    if (KEYS_LO(gNewKeys) & A_BUTTON) {
        play_sound_effect(4);
    } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
        play_sound_effect(5);
        gGameWork.tradeChoice = 2;
    } else {
        return;
    }
    medal_trade_init_choice_cursor();
    gGameSubState++;
}

void medal_trade_choice_close(void) {
    medals_scroll_bg();
    medals_list_update_swap_marker();
    if (medal_trade_choice_close_step()) {
        disable_sprites(7, 1);
        gGameSubState++;
    }
}

void medal_trade_choice_dispatch(void) {
    medals_scroll_bg();
    medals_list_update_swap_marker();
    switch (gGameWork.tradeChoice) {
    case 0:
        gGameWork.medalPage = gGameWork.tradeChoice;
        set_blend_effect_mode(6, 0x3F, 0x20);
        gGameSubState = 7;
        break;
    case 1:
        gGameSubState++;
        break;
    case 2:
        gGameSubState = gGameWork.tradeChoice;
        break;
    }
}

void medal_trade_check_medal(void) {
    u32 bit;

    medals_scroll_bg();
    medals_list_update_swap_marker();
#if EXP_MEDALIA
    if (port_medalia_on() && port_medalia_in_medal(MEDAL_SHOWN_ID)) { // a Medal with a Medalia stays (Medabots 3's rule)
        text_window_init(1, 2, 0);
        gGameWork.stepCounter = 0xFF;
        gGameSubState++;
    } else
#endif
    if (gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_IN_MEDABOT) {
        text_window_init(1, 2, 0);
        gGameWork.stepCounter = 9;
        gGameSubState++;
    } else if ((bit = (medal_id(&gMedals[MEDAL_SHOWN_ID]) < 30 ? 1 << medal_id(&gMedals[MEDAL_SHOWN_ID]) : 0) & gLinkTradeData)) {
        text_window_init(1, 2, 0);
        gGameWork.stepCounter = 8;
        gGameSubState++;
    } else {
        clear_battle_sprite_slot(5, 1);
        fade_out_music(8);
        gGameWork.partSlot = bit;
        gGameSubState = 0x68;
    }
}

void medal_trade_refused_message(void) {
    medals_scroll_bg();
    medals_list_update_swap_marker();
#if EXP_MEDALIA
    if (gGameWork.stepCounter == 0xFF) {
        if (run_message(medalia_message(0)))
            gGameSubState = 2;
        return;
    }
#endif
    if (run_message(gLinkMessages[gGameWork.stepCounter]))
        gGameSubState = 2;
}

void medal_trade_copy_medal(void) {
    copy_bytes(&gMedals[MEDAL_SHOWN_ID], (void *)LIST_WORK_BUFFER_ADDR, 0x40);
#if EXP_MEDALIA
    ((struct MedalData *)LIST_WORK_BUFFER_ADDR)->filler30[1] = 0; // the slots point at this player's Medalias
    ((struct MedalData *)LIST_WORK_BUFFER_ADDR)->filler30[2] = 0;
    ((struct MedalData *)LIST_WORK_BUFFER_ADDR)->filler30[3] = 0;
#endif
    gGameSubState++;
}

void medal_trade_enter_link(void) {
    clear_battle_sprite_slot(0, 0x80);
    clear_bg_scroll();
    goto_link_scene(1);
}

static void medals_scroll_bg(void) {
    if (gFrameCounter & 1) {
        gBg3Scroll.x++;
        gBg3Scroll.y++;
    }
}

static void medals_list_set_cursor_from_medal(void) {
    gGameWork.listTab = MEDAL_SHOWN_ID / 6;
    gGameWork.medalRow = MEDAL_SHOWN_ID % 6;
}

static void count_owned_medals(void) {
    u32 i;

    gGameWork.freeMedalCount = 0;
    for (i = 0; i < MEDALS_MAX; i++) {
        if ((gMedals[i].flags & MEDAL_FLAG_OWNED) && gGameWork.freeMedalCount < 0xFF) // only "more than one" is read
            gGameWork.freeMedalCount++;
    }
}

static void render_medal_sprite_tile(void) {
    u8 n = 0;
    u32 i;

    for (i = gGameWork.listTab * 6; i < gGameWork.listTab * 6 + 6; n++, i++) {
        if (gMedals[i].flags & MEDAL_FLAG_OWNED)
            CpuFastSet(gMedalIconTiles + medal_id(&gMedals[i]) * 0x80, (void *)(BG_VRAM + 0x6600) + n * 0x80, 0x20);
        else
            CpuFastSet(gMedalIconBlankTiles, (void *)(BG_VRAM + 0x6600) + n * 0x80, 0x20);
    }
    write_tilemap_rect(2, 12, 4, 4, gUiTilemaps[0x50], REG_BG1CNT, 0x200);
}

static void render_medal_list_entries(void) {
    u8 n = 0;
    u32 i;

    disable_sprites(10, 0x3C);
    for (i = gGameWork.listTab * 6; i < gGameWork.listTab * 6 + 6; n++, i++) {
        if (gMedals[i].flags & MEDAL_FLAG_OWNED) {
            copy_bytes(medal_kind_name(medal_id(&gMedals[i])), gGameWork.textBuf, 11);
            render_text_sprites_at(gGameWork.textBuf, n * 10 + 10, 6, n * 2 + 4, 7, 8, 1, 2);
        } else {
            fill_text_blank(gGameWork.textBuf, 9);
            render_text_sprites_at(gGameWork.textBuf, n * 10 + 10, 6, n * 2 + 4, 7, 8, 1, 2);
        }
    }
}

static void render_medal_slots_in_menu(void) {
    u32 i;
    u32 n;

    for (n = 0, i = gGameWork.listTab * 6; i < gGameWork.listTab * 6 + 6; n++, i++) {
        if (gMedals[i].flags & MEDAL_FLAG_OWNED) {
            fill_tilemap_pair_or_divide(gMedals[i].level, 14, (u8)(n * 2 + 4), REG_BG1CNT, 0xD314);
        } else {
            draw_tile_block(1, 2, 14, n * 2 + 4, REG_BG1CNT, 0xD32C);
            draw_tile_block(1, 2, 15, n * 2 + 4, REG_BG1CNT, 0xD32C);
        }
    }
}

static void render_medal_name_display(void) {
    u8 has;

    MEDAL_SHOWN_ID = gGameWork.listTab * 6 + gGameWork.medalRow;
    disable_sprites(0x46, 10);
    if ((has = gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_OWNED)) {
        render_text_sprites_at(gMedals[MEDAL_SHOWN_ID].name, 0x46, 0x13, 3, 10, 9, 0, 2);
    } else {
        fill_text_blank(gGameWork.textBuf, 10);
        render_text_sprites_at(gGameWork.textBuf, 0x46, 0x13, 3, 10, 9, has, 2);
    }
}

void load_medal_sprite(void) {
    MEDAL_SHOWN_ID = gGameWork.listTab * 6 + gGameWork.medalRow;
    if (gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_OWNED) {
        lz_decompress_dispatch(
            gMedalSpriteGfx[medal_id(&gMedals[MEDAL_SHOWN_ID])][gMedals[MEDAL_SHOWN_ID].spriteVariant],
            (void *)OBJ_VRAM0);
        gSpriteEntries[0].flags =
            SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
        gSpriteEntries[0].x = 0xC0;
        gSpriteEntries[0].y = 0x50;
        gSpriteEntries[0].frame = 0x200;
        gSpriteEntries[0].palette = 13;
        gSpriteEntries[0].frame_table = 0;
        gSpriteEntries[0].order = 0x40;
#ifdef PORTABLE
        // a mod's picture of the Medal: its own colours (platform/pc/port_mod_medals.c)
        port_medal_sprite_pal(0, medal_id(&gMedals[MEDAL_SHOWN_ID]), gMedals[MEDAL_SHOWN_ID].spriteVariant);
#endif
    } else {
        disable_sprites(0, 1);
    }
}

void render_medal_level_display(void) {
    u8 *buf;

    MEDAL_SHOWN_ID = gGameWork.listTab * 6 + gGameWork.medalRow;
    disable_sprites(0x50, 6);
    if (gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_OWNED) {
        if (gMedals[MEDAL_SHOWN_ID].level != 100) {
            buf = gGameWork.textBuf;
            format_number_5_digits(buf, gMedals[MEDAL_SHOWN_ID].nextLevelExp);
        } else {
            buf = gGameWork.textBuf;
            fill_text_blank(buf, 5);
        }
        render_text_sprites_at(buf, 0x50, 0x13, 0x11, 6, 10, 2, 2);
    } else {
        buf = gGameWork.textBuf;
        fill_text_blank(buf, 5);
        render_text_sprites_at(buf, 0x50, 0x13, 0x11, 6, 10, 2, 2);
    }
}

static void medals_list_init_tab_arrows(void) {
    gSpriteEntries[1].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[1].x = 0x24;
    gSpriteEntries[1].y = 0x18;
    gSpriteEntries[1].frame = 0x302;
    gSpriteEntries[1].palette = 14;
    gSpriteEntries[1].frame_table = 0;
    gSpriteEntries[1].order = 0x40;
    gSpriteEntries[2].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[2].x = 0x7C;
    gSpriteEntries[2].y = 0x18;
    gSpriteEntries[2].frame = 0x303;
    gSpriteEntries[2].palette = 14;
    gSpriteEntries[2].frame_table = 0;
    gSpriteEntries[2].order = 0x40;
}

static void medals_list_init_cursor(void) {
    gSpriteEntries[3].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[3].x = 0x18;
    gSpriteEntries[3].y = gGameWork.medalRow * 16 + 0x28;
    gSpriteEntries[3].frame = 0x307;
    gSpriteEntries[3].palette = 14;
    gSpriteEntries[3].frame_table = 0;
    gSpriteEntries[3].order = 0x41;
}

static void medals_list_blink_tab_arrows(void) {
    if (gFrameCounter & 8) {
        gSpriteEntries[1].flags &= (u16)~SPRITE_FLAG_VISIBLE;
        gSpriteEntries[2].flags &= (u16)~SPRITE_FLAG_VISIBLE;
    } else {
        gSpriteEntries[1].flags |= SPRITE_FLAG_VISIBLE;
        gSpriteEntries[2].flags |= SPRITE_FLAG_VISIBLE;
    }
}

static void medals_list_row_input(void) {
    if (KEYS_LO(gRepeatKeys) & DPAD_UP) {
        if (gGameWork.medalRow == 0)
            gGameWork.medalRow = 5;
        else
            gGameWork.medalRow--;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
        if (gGameWork.medalRow == 5)
            gGameWork.medalRow = 0;
        else
            gGameWork.medalRow++;
    }
    if (KEYS_LO(gRepeatKeys) & (DPAD_UP | DPAD_DOWN)) {
        play_sound_effect(2);
        gSpriteEntries[3].y = gGameWork.medalRow * 16 + 0x28;
        render_medal_name_display();
        load_medal_sprite();
        render_medal_level_display();
        decompress_active_medal_sprite();
        init_active_medal_battle_sprites();
        draw_medal_position_tile();
    }
}

static void medals_list_tab_input(void) {
#ifdef PORTABLE
    u32 last = medals_tab_count() - 1;
#else
    u32 last = 4;
#endif
    if (KEYS_LO(gRepeatKeys) & DPAD_LEFT) {
        if (gGameWork.listTab == 0)
            gGameWork.listTab = last;
        else
            gGameWork.listTab--;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_RIGHT) {
        if (gGameWork.listTab >= last)
            gGameWork.listTab = 0;
        else
            gGameWork.listTab++;
    }
    if (KEYS_LO(gRepeatKeys) & (DPAD_RIGHT | DPAD_LEFT)) {
        play_sound_effect(2);
        MEDALS_TABS_DRAW();
        render_medal_sprite_tile();
        render_medal_list_entries();
        render_medal_slots_in_menu();
        render_medal_name_display();
        load_medal_sprite();
        render_medal_level_display();
        decompress_active_medal_sprite();
        init_active_medal_battle_sprites();
        draw_medal_position_tile();
    }
}

static void medals_list_update_swap_marker(void) {
    u32 medal;

    if (SWAP_PICKED()) {
        medal = SWAP_SLOT();
        if (medal / 6 == gGameWork.listTab) {
            if (gFrameCounter & 1) {
                gSpriteEntries[5].flags =
                    SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
                gSpriteEntries[5].x = 0x19;
                gSpriteEntries[5].y = (u8)(medal % 6) * 16 + 0x2A;
                gSpriteEntries[5].frame = 0x307;
                gSpriteEntries[5].palette = 0xE;
                gSpriteEntries[5].frame_table = 0;
                gSpriteEntries[5].order = 0x40;
            } else
                gSpriteEntries[5].flags &= (u16)~SPRITE_FLAG_VISIBLE;
        } else
            gSpriteEntries[5].flags &= (u16)~SPRITE_FLAG_VISIBLE;
    } else
        gSpriteEntries[5].flags &= (u16)~SPRITE_FLAG_VISIBLE;
}

static void medals_list_swap_input(void) {
    u32 cur;

    if (KEYS_LO(gNewKeys) & SELECT_BUTTON) {
        play_sound_effect(2);
        if (SWAP_PICKED()) {
            u32 picked = SWAP_SLOT();
            if (picked != (cur = gGameWork.listTab * 6 + gGameWork.medalRow)) {
                memswap(&gMedals[picked], &gMedals[cur], 0x40);
                MEDALS_TABS_DRAW();
                render_medal_sprite_tile();
                render_medal_list_entries();
                render_medal_slots_in_menu();
                render_medal_name_display();
                load_medal_sprite();
                render_medal_level_display();
                decompress_active_medal_sprite();
                init_active_medal_battle_sprites();
                draw_medal_position_tile();
            }
            SWAP_CLEAR();
            medals_list_update_swap_marker();
        } else {
            SWAP_SET(gGameWork.listTab * 6 + gGameWork.medalRow);
            medals_list_update_swap_marker();
        }
    }
}

static u32 get_medal_active_slot(u32 medal) {
    if (gMedals[medal].flags & MEDAL_FLAG_OWNED && gMedals[medal].flags & MEDAL_FLAG_IN_MEDABOT)
        return find_medabot_slot_by_medal(medal_id(&gMedals[medal]));
    return 0xFF;
}

static void decompress_active_medal_sprite(void) {
    u32 slot;

    MEDAL_SHOWN_ID = gGameWork.listTab * 6 + gGameWork.medalRow;
    slot = get_medal_active_slot(MEDAL_SHOWN_ID);
    if (slot != 0xFF)
        load_medabot_part_tiles(gTeamSlots[slot].head, gTeamSlots[slot].rightArm, gTeamSlots[slot].leftArm,
                                gTeamSlots[slot].legs, 2);
}

static void init_active_medal_battle_sprites(void) {
    u32 slot;

    MEDAL_SHOWN_ID = gGameWork.listTab * 6 + gGameWork.medalRow;
    slot = get_medal_active_slot(MEDAL_SHOWN_ID);
    if (slot != 0xFF)
        init_battle_medabot_sprites(gTeamSlots[slot].head, gTeamSlots[slot].rightArm, gTeamSlots[slot].leftArm,
                                    gTeamSlots[slot].legs, 2, 0x64, 0xE0, 0x78, 0, 2, 0);
    else
        disable_sprites(0x64, 4);
}

static void draw_medal_position_tile(void) {
    u32 slot;

    MEDAL_SHOWN_ID = gGameWork.listTab * 6 + gGameWork.medalRow;
    slot = get_medal_active_slot(MEDAL_SHOWN_ID);
    if (slot != 0xFF) {
        if (gTeamSlots[slot].legs < MEDAPART_COUNT) {
            load_part_data(gTeamSlots[slot].legs, 3, gGameWork.medalGfxRecord);
            draw_tilemap_with_offset(gGameWork.medalGfxRecord[1] - 0x64, 0x1B, 0x11, REG_BG1CNT, 0x83A0);
        } else
            draw_tilemap_with_offset(0xFF, 0x1B, 0x11, REG_BG1CNT, 0x83A0);
    } else
        draw_tilemap_with_offset(0xFF, 0x1B, 0x11, REG_BG1CNT, 0x83A0);
}

static void medal_page_draw_icon(void) {
    CpuFastSet(gMedalIconTiles + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 0x80, (void *)(BG_VRAM + 0x6600), 0x20);
    draw_tile_block(2, 2, 2, 3, REG_BG1CNT, 0x6330);
}

static void medal_skill_draw_icon(void) {
    CpuFastSet(gMedalIconTiles + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 0x80, (void *)(BG_VRAM + 0x7800), 0x20);
    draw_tile_block(2, 2, 2, 3, REG_BG1CNT, 0x63C0);
}

static void medal_page_draw_kind_name(void) {
    disable_sprites(10, 10);
    copy_bytes(medal_kind_name(medal_id(&gMedals[MEDAL_SHOWN_ID])), gGameWork.textBuf, 11);
    render_text_sprites_at(gGameWork.textBuf, 10, 4, 3, 7, 13, 1, 1);
}

static void medal_page_draw_name(void) {
    disable_sprites(0x14, 10);
    render_text_sprites_at(gMedals[MEDAL_SHOWN_ID].name, 0x14, 0x12, 3, 10, 12, 0, 1);
}

static void medal_page_draw_level(void) {
    fill_tilemap_pair_or_divide(gMedals[MEDAL_SHOWN_ID].level, 12, 3, REG_BG1CNT, 0xC314);
}

static void medal_skill_draw_level(void) {
    fill_tilemap_pair_or_divide(gMedals[MEDAL_SHOWN_ID].level, 12, 3, REG_BG1CNT, 0xC3A4);
}

static void medal_ability_draw_attribute(void) {
    disable_sprites(0x1E, 15);
    copy_bytes((void *)gAttributeNames[gMedals[MEDAL_SHOWN_ID].attribute], gGameWork.textBuf, 14);
    render_text_sprites_at(gGameWork.textBuf, 0x1E, 10, 7, 8, 11, 1, 1);
}

static void medal_ability_draw_aim(void) {
    disable_sprites(0x2D, 13);
    copy_bytes((void *)gSkillTypeNames[gMedals[MEDAL_SHOWN_ID].aimSkillType], gGameWork.textBuf, 14);
    render_text_sprites_at(gGameWork.textBuf, 0x2D, 10, 10, 10, 10, 1, 1);
}

static void medal_ability_draw_compatibility(void) {
    draw_tile_block(2, 2, 0x1B, 7, REG_BG1CNT, gMedals[MEDAL_SHOWN_ID].compatibility * 4 + 0xD340);
}

static void medal_page_init_medal_arrows(void) {
    if (gGameWork.freeMedalCount > 1) {
        gSpriteEntries[1].flags =
            SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
        gSpriteEntries[1].x = 4;
        gSpriteEntries[1].y = 0x20;
        gSpriteEntries[1].frame = 0x302;
        gSpriteEntries[1].palette = 14;
        gSpriteEntries[1].frame_table = 0;
        gSpriteEntries[1].order = 0x40;
        gSpriteEntries[2].flags =
            SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
        gSpriteEntries[2].x = 0x7C;
        gSpriteEntries[2].y = 0x20;
        gSpriteEntries[2].frame = 0x303;
        gSpriteEntries[2].palette = 14;
        gSpriteEntries[2].frame_table = 0;
        gSpriteEntries[2].order = 0x40;
    }
}

static void medal_page_blink_medal_arrows(void) {
    if (gGameWork.freeMedalCount > 1) {
        if (gFrameCounter & 8) {
            gSpriteEntries[1].flags &= (u16)~SPRITE_FLAG_VISIBLE;
            gSpriteEntries[2].flags &= (u16)~SPRITE_FLAG_VISIBLE;
        } else {
            gSpriteEntries[1].flags |= SPRITE_FLAG_VISIBLE;
            gSpriteEntries[2].flags |= SPRITE_FLAG_VISIBLE;
        }
    }
}

static void medal_page_cycle_medal_input(void) {
    u32 found;

    if (gGameWork.freeMedalCount > 1) {
        if (KEYS_LO(gRepeatKeys) & DPAD_LEFT) {
            play_sound_effect(2);
            found = 0;
            do {
                if (MEDAL_SHOWN_ID == 0)
                    MEDAL_SHOWN_ID = MEDALS_MAX - 1;
                else
                    MEDAL_SHOWN_ID--;
                if (gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_OWNED) {
                    if (gGameWork.openedFrom != 1)
                        found = 1;
                    else if (!(gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_IN_MEDABOT))
                        found = 1;
                }
            } while (!found);
        }
        if (KEYS_LO(gRepeatKeys) & DPAD_RIGHT) {
            play_sound_effect(2);
            found = 0;
            do {
                if (MEDAL_SHOWN_ID >= MEDALS_MAX - 1)
                    MEDAL_SHOWN_ID = 0;
                else
                    MEDAL_SHOWN_ID++;
                if (gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_OWNED) {
                    if (gGameWork.openedFrom != 1)
                        found = 1;
                    else if (!(gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_IN_MEDABOT))
                        found = 1;
                }
            } while (!found);
        }
    }
}

static void medal_ability_redraw(void) {
    if (KEYS_LO(gRepeatKeys) & (DPAD_RIGHT | DPAD_LEFT)) {
        medal_page_draw_icon();
        medal_page_draw_kind_name();
        medal_page_draw_name();
        medal_page_draw_level();
        medal_ability_draw_attribute();
        medal_ability_draw_aim();
        medal_ability_draw_compatibility();
    }
}

static void medal_medaforce_draw_list(void) {
    disable_sprites(0x1E, 0x3C);
    if (gMedals[MEDAL_SHOWN_ID].level >= 10) {
        copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility, 3);
        copy_bytes_short(gMedaforceRecords + gGameWork.partAbility * 6, gGameWork.medalGfxRecord, 6);
        copy_bytes((void *)gMedaforceNames[gGameWork.partAbility], gGameWork.textBuf, 17);
        render_text_sprites_at(gGameWork.textBuf, 0x1E, 2, 6, 10, 10, 1, 1);
        draw_tile_block(2, 2, 12, 6, REG_BG1CNT, gGameWork.medalGfxRecord[5] * 4 + 0x5300);
    } else {
        fill_text_blank(gGameWork.textBuf, 13);
        render_text_sprites_at(gGameWork.textBuf, 0x1E, 2, 6, 10, 10, 1, 1);
        vram_fill_tilemap_rect(2, 2, 12, 6, REG_BG1CNT, 0);
    }
    if (gMedals[MEDAL_SHOWN_ID].level >= 30) {
        copy_bytes_short(gMedaforceRecords + gGameWork.partSkill * 6, gGameWork.medalGfxRecord, 6);
        copy_bytes((void *)gMedaforceNames[gGameWork.partSkill], gGameWork.textBuf, 17);
        render_text_sprites_at(gGameWork.textBuf, 0x32, 2, 8, 10, 10, 1, 1);
        draw_tile_block(2, 2, 12, 8, REG_BG1CNT, gGameWork.medalGfxRecord[5] * 4 + 0x5300);
    } else {
        fill_text_blank(gGameWork.textBuf, 13);
        render_text_sprites_at(gGameWork.textBuf, 0x32, 2, 8, 10, 10, 1, 1);
        vram_fill_tilemap_rect(2, 2, 12, 8, REG_BG1CNT, 0);
    }
    if (gMedals[MEDAL_SHOWN_ID].level >= 60) {
        copy_bytes_short(gMedaforceRecords + gGameWork.partSkillType * 6, gGameWork.medalGfxRecord, 6);
        copy_bytes((void *)gMedaforceNames[gGameWork.partSkillType], gGameWork.textBuf, 17);
        render_text_sprites_at(gGameWork.textBuf, 0x46, 2, 10, 10, 10, 1, 1);
        draw_tile_block(2, 2, 12, 10, REG_BG1CNT, gGameWork.medalGfxRecord[5] * 4 + 0x5300);
    } else {
        fill_text_blank(gGameWork.textBuf, 13);
        render_text_sprites_at(gGameWork.textBuf, 0x46, 2, 10, 10, 10, 1, 1);
        vram_fill_tilemap_rect(2, 2, 12, 10, REG_BG1CNT, 0);
    }
}

static void medal_medaforce_draw_selected(void) {
    disable_sprites(0x5A, 15);
    switch (gGameWork.pageCursor) {
    case 0:
        if (gMedals[MEDAL_SHOWN_ID].level >= 10) {
            copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility, 3);
            copy_bytes_short(gMedaforceRecords + gGameWork.partAbility * 6, gGameWork.medalGfxRecord, 6);
            copy_bytes((void *)gSkillTypeNames[gGameWork.medalGfxRecord[1]], gGameWork.textBuf, 14);
            render_text_sprites_at(gGameWork.textBuf, 0x5A, 0x13, 7, 10, 11, 1, 1);
            draw_number_bgcnt(gGameWork.medalGfxRecord[2], 0x19, 10, 2, REG_BG1CNT, 0xD334);
        } else {
            fill_text_blank(gGameWork.textBuf, 13);
            render_text_sprites_at(gGameWork.textBuf, 0x5A, 0x13, 7, 10, 11, 1, 1);
            draw_number_bgcnt(0, 0x19, 10, 2, REG_BG1CNT, 0xD334);
        }
        break;
    case 1:
        if (gMedals[MEDAL_SHOWN_ID].level >= 30) {
            copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility, 3);
            copy_bytes_short(gMedaforceRecords + gGameWork.partSkill * 6, gGameWork.medalGfxRecord, 6);
            copy_bytes((void *)gSkillTypeNames[gGameWork.medalGfxRecord[1]], gGameWork.textBuf, 14);
            render_text_sprites_at(gGameWork.textBuf, 0x5A, 0x13, 7, 10, 11, 1, 1);
            draw_number_bgcnt(gGameWork.medalGfxRecord[2], 0x19, 10, 2, REG_BG1CNT, 0xD334);
        } else {
            fill_text_blank(gGameWork.textBuf, 13);
            render_text_sprites_at(gGameWork.textBuf, 0x5A, 0x13, 7, 10, 11, 1, 1);
            draw_number_bgcnt(0, 0x19, 10, 2, REG_BG1CNT, 0xD334);
        }
        break;
    default:
        if (gMedals[MEDAL_SHOWN_ID].level >= 60) {
            copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility, 3);
            copy_bytes_short(gMedaforceRecords + gGameWork.partSkillType * 6, gGameWork.medalGfxRecord, 6);
            copy_bytes((void *)gSkillTypeNames[gGameWork.medalGfxRecord[1]], gGameWork.textBuf, 14);
            render_text_sprites_at(gGameWork.textBuf, 0x5A, 0x13, 7, 10, 11, 1, 1);
            draw_number_bgcnt(gGameWork.medalGfxRecord[2], 0x19, 10, 2, REG_BG1CNT, 0xD334);
        } else {
            fill_text_blank(gGameWork.textBuf, 13);
            render_text_sprites_at(gGameWork.textBuf, 0x5A, 0x13, 7, 10, 11, 1, 1);
            draw_number_bgcnt(0, 0x19, 10, 2, REG_BG1CNT, 0xD334);
        }
        break;
    }
}

static void medal_medaforce_init_cursor(void) {
    gSpriteEntries[3].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[3].x = 8;
    gSpriteEntries[3].y = gGameWork.pageCursor * 16 + 0x38;
    gSpriteEntries[3].frame = 0x307;
    gSpriteEntries[3].palette = 14;
    gSpriteEntries[3].frame_table = 0;
    gSpriteEntries[3].order = 0x41;
}

static u32 medal_medaforce_cursor_input(void) {
    if (KEYS_LO(gRepeatKeys) & DPAD_UP) {
        if (gGameWork.pageCursor == 0)
            gGameWork.pageCursor = 2;
        else
            gGameWork.pageCursor--;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
        if (gGameWork.pageCursor == 2)
            gGameWork.pageCursor = 0;
        else
            gGameWork.pageCursor++;
    }
    if (KEYS_LO(gRepeatKeys) & (DPAD_UP | DPAD_DOWN)) {
        play_sound_effect(2);
        gSpriteEntries[3].y = gGameWork.pageCursor * 16 + 0x38;
        medal_medaforce_draw_selected();
        return 1;
    }
    return 0;
}

static u32 medal_medaforce_redraw(void) {
    if (KEYS_LO(gRepeatKeys) & (DPAD_RIGHT | DPAD_LEFT)) {
        medal_page_draw_icon();
        medal_page_draw_kind_name();
        medal_page_draw_name();
        medal_page_draw_level();
        medal_medaforce_draw_list();
        medal_medaforce_draw_selected();
        return 1;
    }
    return 0;
}

u32 medal_medaforce_get_selected(void) {
    switch (gGameWork.pageCursor) {
    default:
        if (gMedals[MEDAL_SHOWN_ID].level >= 60)
            goto slot2;
    none:
        return 0x34;
    case 0:
        if (gMedals[MEDAL_SHOWN_ID].level < 10)
            goto none;
        copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility, 3);
        return gGameWork.partAbility;
    case 1:
        if (gMedals[MEDAL_SHOWN_ID].level < 30)
            goto none;
        copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility, 3);
        return gGameWork.partSkill;
    }
slot2:
    copy_bytes_short(gMedalMedaforceIds + medal_id(&gMedals[MEDAL_SHOWN_ID]) * 3, &gGameWork.partAbility, 3);
    return gGameWork.partSkillType;
}

void medals_help_init_cursor(void) {
    const u8 *rec = gHelpCursorLayouts[gGameWork.helpFromPage];

    gGameWork.helpPageCount = rec[0];
    gSpriteEntries[6].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[6].x = rec[(gGameWork.helpPage + 1) << 1] * 8;
    gSpriteEntries[6].y = rec[((gGameWork.helpPage + 1) << 1) + 1] * 8;
    gSpriteEntries[6].frame = 0x308;
    gSpriteEntries[6].palette = 14;
    gSpriteEntries[6].frame_table = 0;
    gSpriteEntries[6].order = 0xC1;
    battle_sprite_anim_init(gBattleSpriteAnimScripts[3], 6);
}

static void medals_help_move_cursor(void) {
    const u8 *rec = gHelpCursorLayouts[gGameWork.helpFromPage];

    gSpriteEntries[6].x = rec[(gGameWork.helpPage + 1) << 1] * 8;
    gSpriteEntries[6].y = rec[((gGameWork.helpPage + 1) << 1) + 1] * 8;
}

void medal_rotation_draw_actions(void) {
    u32 i;

    for (i = 0; i < 8; i++) {
        if (i < gMedals[MEDAL_SHOWN_ID].rotationLen)
            draw_tile_block(2, 2, i * 2 + 6, 7, REG_BG1CNT, gMedals[MEDAL_SHOWN_ID].rotation[i] * 4 + 0xB340);
        else
            draw_tile_block(2, 2, i * 2 + 6, 7, REG_BG1CNT, gMedals[MEDAL_SHOWN_ID].rotation[i] * 4 + 0xA340);
    }
}

static void medal_rotation_draw_repeat_path(void) {
    write_tilemap_rect(16, 2, 6, 10, gUiTilemaps[gMedals[MEDAL_SHOWN_ID].rotationLen + 0x51], REG_BG1CNT, 0x200);
}

static void medal_rotation_redraw(void) {
    if (KEYS_LO(gRepeatKeys) & (DPAD_RIGHT | DPAD_LEFT)) {
        medal_page_draw_icon();
        medal_page_draw_kind_name();
        medal_page_draw_name();
        medal_page_draw_level();
        medal_rotation_draw_actions();
        medal_rotation_draw_repeat_path();
        medal_page_load_bot_gfx();
        medal_page_draw_bot_sprite();
        medal_page_draw_bot_legs_type();
    }
}

static void medal_rotation_init_slot_arrows(void) {
    gSpriteEntries[1].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[1].x = gGameWork.pageCursor * 16 + 0x38;
    gSpriteEntries[1].y = 0x34;
    gSpriteEntries[1].frame = 0x300;
    gSpriteEntries[1].palette = 14;
    gSpriteEntries[1].frame_table = 0;
    gSpriteEntries[1].order = 0x40;
    gSpriteEntries[2].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[2].x = gGameWork.pageCursor * 16 + 0x38;
    gSpriteEntries[2].y = 0x4C;
    gSpriteEntries[2].frame = 0x301;
    gSpriteEntries[2].palette = 14;
    gSpriteEntries[2].frame_table = 0;
    gSpriteEntries[2].order = 0x40;
}

static void medal_rotation_init_repeat_cursor(void) {
    gSpriteEntries[3].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[3].x = gMedals[MEDAL_SHOWN_ID].rotationLen * 16 + 0x30;
    gSpriteEntries[3].y = 0x30;
    gSpriteEntries[3].frame = 0x305;
    gSpriteEntries[3].palette = 14;
    gSpriteEntries[3].frame_table = 0;
    gSpriteEntries[3].order = 0x40;
}

static void medal_rotation_blink_slot_arrows(void) {
    if (gFrameCounter & 8) {
        gSpriteEntries[1].flags &= (u16)~SPRITE_FLAG_VISIBLE;
        gSpriteEntries[2].flags &= (u16)~SPRITE_FLAG_VISIBLE;
    } else {
        gSpriteEntries[1].flags |= SPRITE_FLAG_VISIBLE;
        gSpriteEntries[2].flags |= SPRITE_FLAG_VISIBLE;
    }
}

static u32 medal_rotation_action_input(void) {
    u8 up;

    if ((up = KEYS_LO(gRepeatKeys) & DPAD_UP)) {
        play_sound_effect(2);
        if (gMedals[MEDAL_SHOWN_ID].rotation[gGameWork.pageCursor] == 0)
            gMedals[MEDAL_SHOWN_ID].rotation[gGameWork.pageCursor] = 7;
        else
            gMedals[MEDAL_SHOWN_ID].rotation[gGameWork.pageCursor]--;
        return 1;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
        play_sound_effect(2);
        if (gMedals[MEDAL_SHOWN_ID].rotation[gGameWork.pageCursor] == 7)
            gMedals[MEDAL_SHOWN_ID].rotation[gGameWork.pageCursor] = up;
        else
            gMedals[MEDAL_SHOWN_ID].rotation[gGameWork.pageCursor]++;
        return 1;
    }
    return 0;
}

static u32 medal_rotation_slot_input(void) {
    u8 left;

    if ((left = KEYS_LO(gRepeatKeys) & DPAD_LEFT)) {
        play_sound_effect(2);
        if (gGameWork.pageCursor == 0)
            gGameWork.pageCursor = 7;
        else
            gGameWork.pageCursor--;
        medal_rotation_init_slot_arrows();
        return 1;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_RIGHT) {
        play_sound_effect(2);
        if (gGameWork.pageCursor == 7)
            gGameWork.pageCursor = left;
        else
            gGameWork.pageCursor++;
        medal_rotation_init_slot_arrows();
        return 1;
    }
    return 0;
}

static u32 medal_rotation_repeat_input(void) {
    u8 left;

    if ((left = KEYS_LO(gRepeatKeys) & DPAD_LEFT)) {
        play_sound_effect(2);
        if (gMedals[MEDAL_SHOWN_ID].rotationLen == 0)
            gMedals[MEDAL_SHOWN_ID].rotationLen = 7;
        else
            gMedals[MEDAL_SHOWN_ID].rotationLen--;
        return 1;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_RIGHT) {
        play_sound_effect(2);
        if (gMedals[MEDAL_SHOWN_ID].rotationLen == 7)
            gMedals[MEDAL_SHOWN_ID].rotationLen = left;
        else
            gMedals[MEDAL_SHOWN_ID].rotationLen++;
        return 1;
    }
    return 0;
}

static void medal_page_load_bot_gfx(void) {
    u32 slot = get_medal_active_slot(MEDAL_SHOWN_ID);

    if (slot != 0xFF)
        load_medabot_part_tiles(gTeamSlots[slot].head, gTeamSlots[slot].rightArm, gTeamSlots[slot].leftArm,
                                gTeamSlots[slot].legs, 2);
}

static void medal_page_draw_bot_sprite(void) {
    u32 slot = get_medal_active_slot(MEDAL_SHOWN_ID);

    if (slot != 0xFF)
        init_battle_medabot_sprites(gTeamSlots[slot].head, gTeamSlots[slot].rightArm, gTeamSlots[slot].leftArm,
                                    gTeamSlots[slot].legs, 2, 0x64, 0x18, 0x40, 0, 2, 0);
    else
        disable_sprites(0x64, 4);
}

static void medal_page_draw_bot_legs_type(void) {
    u32 slot = get_medal_active_slot(MEDAL_SHOWN_ID);

    if (slot != 0xFF) {
        if (gTeamSlots[slot].legs < MEDAPART_COUNT) {
            load_part_data(gTeamSlots[slot].legs, 3, gGameWork.medalGfxRecord);
            draw_tilemap_with_offset(gGameWork.medalGfxRecord[1] - 100, 2, 10, REG_BG1CNT, 0x83A0);
        } else {
            draw_tilemap_with_offset(0xFF, 2, 10, REG_BG1CNT, 0x83A0);
        }
    } else {
        draw_tilemap_with_offset(0xFF, 2, 10, REG_BG1CNT, 0x83A0);
    }
}

void render_medal_skill_stats(void) {
    draw_number_bgcnt(gMedals[MEDAL_SHOWN_ID].skillLevel[0], 11, 9, 3, REG_BG1CNT, 0xC3C4);
    draw_number_bgcnt(gMedals[MEDAL_SHOWN_ID].skillLevel[1], 11, 12, 3, REG_BG1CNT, 0xC3C4);
    draw_number_bgcnt(gMedals[MEDAL_SHOWN_ID].skillLevel[2], 25, 9, 3, REG_BG1CNT, 0xC3C4);
    draw_number_bgcnt(gMedals[MEDAL_SHOWN_ID].skillLevel[3], 25, 12, 3, REG_BG1CNT, 0xC3C4);
    draw_number_bgcnt(gMedals[MEDAL_SHOWN_ID].skillLevel[4], 11, 15, 3, REG_BG1CNT, 0xC3C4);
    draw_number_bgcnt(gMedals[MEDAL_SHOWN_ID].skillLevel[5], 11, 18, 3, REG_BG1CNT, 0xC3C4);
    draw_number_bgcnt(gMedals[MEDAL_SHOWN_ID].skillLevel[6], 25, 15, 3, REG_BG1CNT, 0xC3C4);
    draw_number_bgcnt(gMedals[MEDAL_SHOWN_ID].skillLevel[7], 25, 18, 3, REG_BG1CNT, 0xC3C4);
}

void medal_skill_load_shine_frame(void) {
    u32 i;

    for (i = 0; i < 5; i++)
        CpuFastSet(gMedalSkillShineTiles + (i * 0x100 + gGameWork.listTab * 0x20),
                   (void *)(BG_VRAM + 0x7A00) + i * 0x20, 8);
}

static void medal_skill_animate_shine(void) {
    if (++gGameWork.subCounter > 180 && gGameWork.subCounter & 1) {
        medal_skill_load_shine_frame();
        if (++gGameWork.listTab == 8) {
            gGameWork.subCounter = 0;
            gGameWork.listTab = 0;
        }
    }
}

void draw_medal_skill_bars(void) {
    u32 i;

    for (i = 0; i < 8; i++) {
        if (gMedals[MEDAL_SHOWN_ID].skillExp[0] > i)
            draw_tile_block(1, 1, i + 2, 9, REG_BG1CNT, 0xD3D0);
        else
            vram_fill_tilemap_rect(1, 1, i + 2, 9, REG_BG1CNT, 0);
    }

    for (i = 0; i < 8; i++) {
        if (gMedals[MEDAL_SHOWN_ID].skillExp[1] > i)
            draw_tile_block(1, 1, i + 2, 12, REG_BG1CNT, 0xD3D0);
        else
            vram_fill_tilemap_rect(1, 1, i + 2, 12, REG_BG1CNT, 0);
    }

    for (i = 0; i < 8; i++) {
        if (gMedals[MEDAL_SHOWN_ID].skillExp[2] > i)
            draw_tile_block(1, 1, i + 16, 9, REG_BG1CNT, 0xD3D3);
        else
            vram_fill_tilemap_rect(1, 1, i + 16, 9, REG_BG1CNT, 0);
    }

    for (i = 0; i < 8; i++) {
        if (gMedals[MEDAL_SHOWN_ID].skillExp[3] > i)
            draw_tile_block(1, 1, i + 16, 12, REG_BG1CNT, 0xD3D3);
        else
            vram_fill_tilemap_rect(1, 1, i + 16, 12, REG_BG1CNT, 0);
    }

    for (i = 0; i < 8; i++) {
        if (gMedals[MEDAL_SHOWN_ID].skillExp[4] > i)
            draw_tile_block(1, 1, i + 2, 15, REG_BG1CNT, 0xD3D1);
        else
            vram_fill_tilemap_rect(1, 1, i + 2, 15, REG_BG1CNT, 0);
    }

    for (i = 0; i < 8; i++) {
        if (gMedals[MEDAL_SHOWN_ID].skillExp[5] > i)
            draw_tile_block(1, 1, i + 2, 18, REG_BG1CNT, 0xD3D2);
        else
            vram_fill_tilemap_rect(1, 1, i + 2, 18, REG_BG1CNT, 0);
    }

    for (i = 0; i < 8; i++) {
        if (gMedals[MEDAL_SHOWN_ID].skillExp[6] > i)
            draw_tile_block(1, 1, i + 16, 15, REG_BG1CNT, 0xD3D4);
        else
            vram_fill_tilemap_rect(1, 1, i + 16, 15, REG_BG1CNT, 0);
    }

    for (i = 0; i < 8; i++) {
        if (gMedals[MEDAL_SHOWN_ID].skillExp[7] > i)
            draw_tile_block(1, 1, i + 16, 18, REG_BG1CNT, 0xD3D0);
        else
            vram_fill_tilemap_rect(1, 1, i + 16, 18, REG_BG1CNT, 0);
    }
}

static void medal_skill_redraw(void) {
    if (KEYS_LO(gRepeatKeys) & (DPAD_RIGHT | DPAD_LEFT)) {
        medal_skill_draw_icon();
        medal_page_draw_kind_name();
        medal_page_draw_name();
        medal_skill_draw_level();
        render_medal_skill_stats();
        draw_medal_skill_bars();
    }
}

void medal_rotation_store_to_battle_bot(void) {
    u32 i;

    gBattleBots[gBattleWork.commandBot].medal.rotationLen = gMedals[MEDAL_SHOWN_ID].rotationLen;
    for (i = 0; i < 8; i++)
        gBattleBots[gBattleWork.commandBot].medal.rotation[i] = gMedals[MEDAL_SHOWN_ID].rotation[i];
}

static void increment_medal_level_on_input(void) {
    if (gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_OWNED && KEYS_LO(gHeldKeys) & START_BUTTON &&
        KEYS_HI(gRepeatKeys) & L_BUTTON_HI && gMedals[MEDAL_SHOWN_ID].level != 100) {
        gMedals[MEDAL_SHOWN_ID].level++;
        copy_bytes_short(gMedalRecords[medal_id(&gMedals[MEDAL_SHOWN_ID])], &gGameWork.partAbility, 16);
        gMedals[MEDAL_SHOWN_ID].spriteVariant =
            medal_tier_for_level(gMedals[MEDAL_SHOWN_ID].level, gGameWork.partGender, gGameWork.partStat0,
                                 gGameWork.partStat1, gGameWork.partStat2);
        load_medal_sprite();
        render_medal_slots_in_menu();
    }
}

static void handle_medal_level_down_input(void) {
    if (gMedals[MEDAL_SHOWN_ID].flags & MEDAL_FLAG_OWNED && KEYS_LO(gHeldKeys) & START_BUTTON &&
        KEYS_HI(gRepeatKeys) & R_BUTTON_HI && gMedals[MEDAL_SHOWN_ID].nextLevelExp > 99) {
        gMedals[MEDAL_SHOWN_ID].nextLevelExp -= 100;
        render_medal_level_display();
    }
}

void medal_skill_debug_init_cursor(void) {
    gSpriteEntries[127].flags =
        SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[127].x = gMedalSkillDebugCursorPos[gGameWork.subCounter * 2];
    gSpriteEntries[127].y = gMedalSkillDebugCursorPos[gGameWork.subCounter * 2 + 1];
    gSpriteEntries[127].frame = 0x303;
    gSpriteEntries[127].palette = 0xE;
    gSpriteEntries[127].frame_table = 0;
    gSpriteEntries[127].order = 0x40;
}

static void medal_trade_init_choice_cursor(void) {
    gSpriteEntries[7].flags =
        SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_FLAG_HFLIP | SPRITE_FLAG_AFFINE | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[7].x = 0xA8;
    gSpriteEntries[7].y = gGameWork.tradeChoice * 16 + 0x70;
    gSpriteEntries[7].frame = 0x307;
    gSpriteEntries[7].palette = 0xE;
    gSpriteEntries[7].scale_x = 0x40;
    gSpriteEntries[7].scale_y = 0x40;
    gSpriteEntries[7].frame_table = 0;
    gSpriteEntries[7].work[MEDALS_SPR_CLOSE_STEP] = 0;
    gSpriteEntries[7].work[MEDALS_SPR_BLINK_TIMER] = 0;
    gSpriteEntries[7].order = 0xC1;
}

static void medal_trade_choice_cursor_input(void) {
    if (KEYS_LO(gRepeatKeys) & DPAD_UP) {
        if (gGameWork.tradeChoice == 0)
            gGameWork.tradeChoice = 2;
        else
            gGameWork.tradeChoice--;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
        if (gGameWork.tradeChoice == 2)
            gGameWork.tradeChoice = 0;
        else
            gGameWork.tradeChoice++;
    }
    if (KEYS_LO(gRepeatKeys) & (DPAD_UP | DPAD_DOWN)) {
        play_sound_effect(2);
        gSpriteEntries[7].y = gGameWork.tradeChoice * 16 + 0x70;
    }
}

u32 medal_trade_choice_close_step(void) {
    gMedalTradeChoiceCloseSteps[gSpriteEntries[7].work[MEDALS_SPR_CLOSE_STEP]]();
    if (gSpriteEntries[7].work[MEDALS_SPR_CLOSE_STEP] == 3)
        return 1;
    return 0;
}

void medal_trade_choice_blink_step(void) {
    if (gSpriteEntries[7].work[MEDALS_SPR_BLINK_TIMER] != 30) {
        if (gSpriteEntries[7].work[MEDALS_SPR_BLINK_TIMER] & 4)
            gSpriteEntries[7].flags &= (u16)~SPRITE_FLAG_VISIBLE;
        else
            gSpriteEntries[7].flags |= SPRITE_FLAG_VISIBLE;
        gSpriteEntries[7].work[MEDALS_SPR_BLINK_TIMER]++;
    } else {
        gSpriteEntries[7].flags |= SPRITE_FLAG_VISIBLE;
        gSpriteEntries[7].work[MEDALS_SPR_CLOSE_STEP]++;
    }
}

void medal_trade_choice_shrink_step(void) {
    gSpriteEntries[7].scale_x -= 8;
    gSpriteEntries[7].scale_y -= 8;
    if (gSpriteEntries[7].scale_x == 0) {
        disable_sprites(7, 1);
        gSpriteEntries[7].work[MEDALS_SPR_CLOSE_STEP]++;
    }
}

void medal_trade_choice_clear_step(void) {
    vram_fill_tilemap_rect(12, 8, 18, 12, REG_BG0CNT, 0);
    gSpriteEntries[7].work[MEDALS_SPR_CLOSE_STEP]++;
}

#if EXP_MEDALIA
// ---------------------------------------------------------------- the Medalia page
#define MD_ROWS 2      // list rows shown, in the text window
#define MD_SPR 0x1E    // its text sprites from here: 10 a slot, 20 a list row, 10 a holder name
#define MD_PAL_DARK 11 // the list's text, dark on the text window (sprite palette 11, set by medalia_load_gfx)
static u8 sMdMode, sMdSlot, sMdRow, sMdTop; // PC only (EXP_MEDALIA): 0 slots / 1 list, the cursors, the list's top

static u32 medalia_lang(void) {
    const char *code = port_ui_lang_code();
    u32 l;

    for (l = 0; code != NULL && l < MEDALIA_LANG_COUNT; l++) {
        const char *a = sMedaliaLangs[l], *b = code;
        while (*a && (*a | 0x20) == (*b | 0x20))
            a++, b++;
        if (*a == *b || (*b == 0 && *a == '-') || (*a == 0 && *b == '-'))
            return l;
    }
    return 0;
}

const u8 *medalia_label(u32 k) {
    return sMedaliaText + sMedaliaLabelOff[medalia_lang()][k];
}

const u8 *medalia_message(u32 k) {
    return sMedaliaText + sMedaliaMsgOff[medalia_lang()][k];
}

// Row k of the list: 0 REMOVE, then the Medalias held, in their order; the Medalia's number, 0 REMOVE, -1 past the end
static int medalia_list_at(u32 k) {
    u32 n, t, l;

    if (k == 0)
        return 0;
    for (n = 1; n <= 30; n++)
        if (port_medalia_info(n, &t, &l) && --k == 0)
            return (int)n;
    return -1;
}

static u32 medalia_list_len(void) {
    u32 n, t, l, c = 1;

    for (n = 1; n <= 30; n++)
        c += port_medalia_info(n, &t, &l);
    return c;
}

// A text line: str (0xFE-ended) at tile (x, y), 10 sprites from slot
static void medalia_text(const u8 *str, u32 slot, u32 x, u32 y, u32 pal) {
    copy_bytes((void *)str, gGameWork.textBuf, 14);
    render_text_sprites_at(gGameWork.textBuf, (u8)slot, x, y, 9, (u8)pal, 1, pal == MD_PAL_DARK ? 0 : 1);
}

// Slot s's Medalia on the page's green row s (as the Medaforce page's rows): its type, its level
static void medalia_draw_slot(u32 s) {
    u32 type, level, y = 6 + s * 2;
    int n = gMedals[MEDAL_SHOWN_ID].filler30[1 + s];

    if (n > 0 && port_medalia_info((u32)n, &type, &level)) {
        medalia_text((const u8 *)gSkillTypeNames[type], MD_SPR + s * 10, 2, y, 10);
        fill_tilemap_pair_or_divide((u8)level, 10, (u8)y, REG_BG1CNT, 0xD314);
    } else {
        medalia_text(medalia_label(2), MD_SPR + s * 10, 2, y, 10); // ---
        draw_tile_block(1, 2, 10, y, REG_BG1CNT, 0xD32C);
        draw_tile_block(1, 2, 11, y, REG_BG1CNT, 0xD32C);
    }
}

// List row r (in the text window): Medalia n's type and level, or REMOVE; the Medal it sits in, if another
static void medalia_draw_list_row(u32 r) {
    u32 type, level, y = 14 + r * 2, slot = MD_SPR + 30 + r * 20;
    int n = medalia_list_at(sMdTop + r), h;
    u8 *buf = gGameWork.textBuf;

    disable_sprites((u8)slot, 20);
    disable_sprites((u8)(MD_SPR + 70 + r * 10), 10);
    if (n < 0)
        return;
    if (n == 0) {
        medalia_text(medalia_label(1), slot, 3, y, MD_PAL_DARK); // REMOVE
        return;
    }
    if (!port_medalia_info((u32)n, &type, &level))
        return;
    medalia_text((const u8 *)gSkillTypeNames[type], slot, 3, y, MD_PAL_DARK);
    copy_bytes((void *)medalia_label(3), buf, 4); // Lv.
    format_number_5_digits(buf + 8, level);
    render_text_sprites_at(buf + 8, (u8)(slot + 14), 12, y, 2, MD_PAL_DARK, 2, 0);
    render_text_sprites_at(buf, (u8)(slot + 10), 10, y, 2, MD_PAL_DARK, 1, 0);
    h = port_medalia_holder((u32)n);
    if (h >= 0 && (u32)h != MEDAL_SHOWN_ID)
        medalia_text(medal_kind_name(medal_id(&gMedals[h])), MD_SPR + 70 + r * 10, 17, y, MD_PAL_DARK);
}

static void medalia_draw(void) {
    u32 s, r;

    for (s = 0; s < 3; s++)
        medalia_draw_slot(s);
    for (r = 0; r < MD_ROWS; r++)
        medalia_draw_list_row(r);
    // the cursors: the slot's (as the Medaforce page's); in the list, a second one on the row
    gSpriteEntries[3].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[3].x = 8;
    gSpriteEntries[3].y = sMdSlot * 16 + 0x38;
    gSpriteEntries[3].frame = 0x307;
    gSpriteEntries[3].palette = 14;
    gSpriteEntries[3].frame_table = 0;
    gSpriteEntries[3].order = 0x40;
    if (sMdMode) {
        gSpriteEntries[7].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(0) | SPRITE_FLAG_PART_PALETTE;
        gSpriteEntries[7].x = 0x10;
        gSpriteEntries[7].y = (14 + (sMdRow - sMdTop) * 2) * 8 + 8;
        gSpriteEntries[7].frame = 0x307;
        gSpriteEntries[7].palette = 14;
        gSpriteEntries[7].frame_table = 0;
        gSpriteEntries[7].order = 0x40;
    } else
        disable_sprites(7, 1);
}

// The Medal's big picture, right of the slots (as the Medals list's; mod art keeps its own colours)
static void medalia_draw_medal(void) {
    struct MedalData *m = &gMedals[MEDAL_SHOWN_ID];

    lz_decompress_dispatch(gMedalSpriteGfx[medal_id(m)][m->spriteVariant], (void *)OBJ_VRAM0);
    gSpriteEntries[0].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(2) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[0].x = 0xB4;
    gSpriteEntries[0].y = 0x48;
    gSpriteEntries[0].frame = 0x200;
    gSpriteEntries[0].palette = 8;
    gSpriteEntries[0].frame_table = 0;
    gSpriteEntries[0].order = 0x40;
    port_medal_sprite_pal(0, medal_id(m), m->spriteVariant);
}

static void medalia_load_gfx(void) {
    u32 zero, i;
    u16 *dark = (u16 *)(0x05000200 + MD_PAL_DARK * 0x20);

    REG_DISPCNT &= 0xF0FF;
    REG_BG0CNT = 0x500;
    REG_BG1CNT = 0x1801;
    REG_BG2CNT = 0x1902;
    REG_BG3CNT = 0x1A03;
    lz_decompress_dispatch(gMedalMedaforceBgTiles, (void *)BG_CHAR_ADDR(1));
    lz_decompress_dispatch(gSmallDigitTiles, (void *)(BG_VRAM + 0x6280));
    lz_decompress_dispatch(gCursorArrowTiles, (void *)(OBJ_VRAM0 + 0x7E00));
    lz_decompress_dispatch(gSpriteFontTiles, (void *)(OBJ_VRAM0 + 0x7400));
    set_tilemap_and_decompress_bg(0, 0, gMedalMedaforceBg0Tilemap, REG_BG0CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalMedaforceBg1Tilemap, REG_BG1CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalMedaforceBg2Tilemap, REG_BG2CNT, 0x200);
    set_tilemap_and_decompress_bg(0, 0, gMedalMedaforceBg3Tilemap, REG_BG3CNT, 0x200);
    // the Medaforce page's right half (Skill, CONSUMPTION, MF, START / HELP) and its rows' type icons: the Medal there
    vram_fill_tilemap_rect(16, 7, 14, 6, REG_BG1CNT, 0);
    vram_fill_tilemap_rect(16, 7, 14, 6, REG_BG2CNT, 0);
    vram_fill_tilemap_rect(2, 6, 12, 6, REG_BG1CNT, 0);
    port_ui_text(32); // after the clears: the HD texts keep the map as it is then
    CpuFastSet(gMedalMedaforceBgPalette, (void *)0x05000000, 0x70);
    CpuFastSet(gCommonObjPalette, (void *)0x05000300, 8);
    CpuFastSet(gGradientPaletteOlive + 0x30, (void *)0x05000340, 8);
    CpuFastSet(gGradientPaletteOlive - 0x20, (void *)0x05000380, 8);
    CpuFastSet(gGradientPaletteOlive - 0x10, (void *)0x050003A0, 8);
    CpuFastSet(gCursorArrowPalette, (void *)0x050003C0, 8);
    dark[0] = 0;
    for (i = 1; i < 16; i++)
        dark[i] = 0x0C63; // the window's text: one dark grey, whatever index the font draws with
    zero = 0;
    CpuFastSet(&zero, gSpriteEntries, 0x01000800);
    REG_DISPCNT |= 0x1F60;
    medal_page_draw_icon();
    medal_page_draw_kind_name();
    medal_page_draw_name();
    medal_page_draw_level();
    medalia_draw_medal();
    sMdMode = sMdSlot = sMdRow = sMdTop = 0;
    medalia_draw();
    set_blend_effect_mode(5, 0x3F, 0x20);
    gGameWork.stepCounter = 0;
    fprintf(stderr, "port: medalia: page medal %u held %d\n", (u32)MEDAL_SHOWN_ID, (int)medalia_list_len() - 1);
    gGameSubState++;
}

static void medalia_input(void) {
    u32 len = medalia_list_len();

    medals_scroll_bg();
    sprite_bob_x(sMdMode ? 7 : 3, gFrameCounter, sMdMode ? 0x10 : 8);
    if (sMdMode == 0) {
        if (KEYS_LO(gRepeatKeys) & DPAD_UP) {
            sMdSlot = sMdSlot ? sMdSlot - 1 : 2;
            play_sound_effect(2);
            medalia_draw();
        } else if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
            sMdSlot = sMdSlot == 2 ? 0 : sMdSlot + 1;
            play_sound_effect(2);
            medalia_draw();
        } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
            play_sound_effect(4);
            sMdMode = 1;
            sMdRow = sMdTop = 0;
            medalia_draw();
        } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
            play_sound_effect(5);
            disable_sprites(3, 1);
            gGameSubState = 0x0D; // medal_page_start_fade_out, then medal_page_exit
        } else if (KEYS_HI(gNewKeys) & (L_BUTTON_HI | R_BUTTON_HI)) {
            play_sound_effect(2);
            gGameWork.medalPage = (KEYS_HI(gNewKeys) & L_BUTTON_HI) ? MEDAL_PAGE_PREV() : MEDAL_PAGE_NEXT();
            disable_sprites(3, 1);
            gGameSubState = 0x14; // fade out, then medal_page_switch
        }
        return;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_UP) {
        sMdRow = sMdRow ? sMdRow - 1 : len - 1;
    } else if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
        sMdRow = sMdRow + 1 >= len ? 0 : sMdRow + 1;
    } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        int n = medalia_list_at(sMdRow);
        play_sound_effect(4);
        port_medalia_equip(MEDAL_SHOWN_ID, sMdSlot, n > 0 ? (u32)n : 0);
        fprintf(stderr, "port: medalia: medal %u slot %u gets %d\n", (u32)MEDAL_SHOWN_ID, sMdSlot, n);
        sMdMode = 0;
        medalia_draw();
        return;
    } else if (KEYS_LO(gNewKeys) & B_BUTTON) {
        play_sound_effect(5);
        sMdMode = 0;
        medalia_draw();
        return;
    } else
        return;
    play_sound_effect(2);
    if (sMdRow < sMdTop)
        sMdTop = sMdRow;
    if (sMdRow >= sMdTop + MD_ROWS)
        sMdTop = sMdRow - MD_ROWS + 1;
    medalia_draw();
}

static void medalia_page_state(void) {
    switch (gGameSubState) {
    case 0x70:
        medalia_load_gfx();
        break;
    case 0x71:
        medals_scroll_bg();
        if (update_blend_effect())
            gGameSubState++;
        break;
    case 0x72:
        medals_scroll_bg();
        text_window_init(1, 2, 0); // the yellow window: the list of Medalias held, over a blank message
        gGameSubState++;
        break;
    case 0x73:
        medals_scroll_bg();
        if (run_message(medalia_message(1)))
            gGameSubState++;
        break;
    default:
        medalia_input();
        break;
    }
}
#endif
