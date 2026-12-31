// Mode-2 state 0x12: name entry (the player's name, a new Medal's name, or renaming a Medal: gNameEntryMode).
// name_entry_screen_update runs gNameEntryStates: 0 clear, 1 graphics, 2 load the current / default name,
// 3 fade in, 4 letter grid input (name_entry_input), 5 wait for the sound, 6 fade out and store the name.
// calc_text_pixel_width centres the name. Uses text/ and engine/.
#include "global.h"
#include "constants/sprites.h"

#ifdef PORTABLE
void port_ui_text(int screen); // platform/pc/port_text.c
// The name entry's grid in every language (tools/native/name_grid.py -> build_native/name_grid.c): the Spain ROM's
// pages (capitals, small letters with the accents) and, with the Japanese translation's fonts, hiragana and katakana:
// ABC -> abc -> かな -> カナ, switched by the box at the end of row 2 (columns 22-25, the cursor's column 22) or Select.
// Without the Spanish telas at build time there are no pages: the USA grid. A name mixes the pages: it is kept as
// letters (page, code) and written in the unified text (0xF6 around kana, docs/superpowers/specs/
// 2026-12-15-texto-unificado-es-jp.md) within the name's bytes: 15 for the player, 13 for a Medal (+ 0xFE).
extern const int gNameGridPages;
extern const int gNameGridTileCount;   // the box's tiles, loaded once; each page's after them, when it is shown
extern const u8 gNameGridTiles[];
extern const u8 *PTR32 const gNameGridPageTiles[4];
extern const int gNameGridPageTileCount[4];
extern const u16 gNameGridBg1[4][9 * 32];
extern const int gNameGridBg2Count;
extern const u16 gNameGridBg2[][2];
extern const u16 gNameGridKana[2][3][26]; // a kana page's cells: 0x100 | kana code, a Latin code, GRID_DAKU / HANDAKU
extern const u8 gNameGridVoice[2][256];   // ゛ / ゜: a kana -> its pair, both ways
#define GRID_BOX 22
#define GRID_KANA 0x100
#define GRID_DAKU 0x200
#define GRID_HANDAKU 0x201
#define GRID_BACK 0xFFFF
#define NAME_SPR 15     // the name's sprites: one a byte (5-19)
#define NAME_LINE 21    // the blanks after it (21-30; 20 is the walking player)
u32 port_spr_width(u8 code);       // platform/pc/port_kana.c
void port_spr_page_reset(void);
static const u8 sGridCodes[2][2][26] = {
    {{0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D,
      0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A},
     {0x79, 0x52, 0x54, 0x50, 0x73, 0x56, 0x58, 0x5A, 0x5C, 0x62, 0x5E, 0x60, 0x75,
      0x68, 0x66, 0x64, 0x6E, 0x70, 0x6C, 0x6A, 0x72, 0x7B, 0x49, 0x4A, 0x46, 0x47}},
    {{0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27,
      0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34},
     {0x7A, 0x53, 0x55, 0x51, 0x74, 0x57, 0x59, 0x5B, 0x5D, 0x63, 0x5F, 0x61, 0x76,
      0x69, 0x67, 0x65, 0x6F, 0x71, 0x6D, 0x6B, 0x72, 0x7C, 0x49, 0x4A, 0x78, 0x77}},
};
static const u8 sGridRow2[GRID_BOX] = {0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F,
                                       0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x48, 0x4B, 0x4C, 0x4D, 0x4E};
static u8 sGridPage, sGridHd;
int port_name_grid_hd(void);  // platform/pc/port_text.c: the letters in the dialogue's face
int port_name_grid_kana(void); // the face has the kana page's glyphs
void port_name_grid_begin(void);
void port_name_grid_cell(int x2, int base, const u16 *codes, int n);

// With the HD text (port_name_grid_hd) the grid's tiles are blanked and port_text.c draws its letters in the
// dialogue's face: a letter where the page's art has one (rows 4-7 of tile row 8 + 3 * row and the row under it),
// centred on its cell (art x 16 + 8 * column, 5 px wide), on the art's baseline (y 76 + 24 * row); the box's word
// (the next page: abc, かな, カナ, ABC) at its middle. The kana pages only when the face has their glyphs
// (port_name_grid_kana): else they keep the grid's art.
static u8 name_grid_hd(void) {
    return port_name_grid_hd() && (sGridPage < 2 || port_name_grid_kana());
}

static void name_grid_draw(void) {
    static const u16 abc[2][3] = {{0x1B, 0x1C, 0x1D}, {0x01, 0x02, 0x03}}; // abc ABC
    u16 *map = BG_TILEMAP(REG_BG1CNT) + 8 * 32;
    const u16 *pg = gNameGridBg1[sGridPage];
    s32 i, r, c;
    sGridHd = name_grid_hd();
    CpuCopy16(gNameGridPageTiles[sGridPage], (void *)(BG_CHAR_ADDR(1) + 0x4520 + gNameGridTileCount * 32),
              gNameGridPageTileCount[sGridPage] * 32);
    for (i = 0; i < 9 * 32; i++)
        map[i] = sGridHd ? 0 : pg[i];
    port_name_grid_begin();
    if (!sGridHd)
        return;
    for (r = 0; r < 3; r++)
        for (c = 0; c < (r == 2 ? GRID_BOX : 26); c++)
            if (pg[3 * r * 32 + 2 + c] || pg[(3 * r + 1) * 32 + 2 + c]) {
                u16 code = sGridPage >= 2  ? gNameGridKana[sGridPage - 2][r][c]
                           : r == 2        ? sGridRow2[c]
                                           : sGridCodes[sGridPage][r][c];
                port_name_grid_cell(2 * (16 + 8 * c) + 7, 76 + 24 * r, &code, 1);
            }
    if ((sGridPage == 1 || sGridPage == 2) && gNameGridPages > 2) { // かな / カナ: row 0's 6th and 21st letters
        u16 kana[2] = {gNameGridKana[sGridPage - 1][0][5], gNameGridKana[sGridPage - 1][0][20]};
        port_name_grid_cell(2 * 208 - 1, 76 + 48, kana, 2);
    } else
        port_name_grid_cell(2 * 208 - 1, 76 + 48, abc[sGridPage != 0], 3);
}

static void name_grid_init(void) {
    u16 *map = BG_TILEMAP(REG_BG2CNT);
    s32 i;
    sGridPage = 0;
    if (!gNameGridPages)
        return;
    CpuCopy16(gNameGridTiles, (void *)(BG_CHAR_ADDR(1) + 0x4520), gNameGridTileCount * 32);
    for (i = 0; i < gNameGridBg2Count; i++)
        map[gNameGridBg2[i][0]] = gNameGridBg2[i][1];
    name_grid_draw();
}

static u16 name_grid_cell(void) {
    u8 r = gMenuWork->grid_row, c = gMenuWork->grid_col;
    if (!gNameGridPages)
        return r * 26 + c + 1;
    if (sGridPage >= 2)
        return gNameGridKana[sGridPage - 2][r][c];
    return r == 2 ? sGridRow2[c] : sGridCodes[sGridPage][r][c];
}

// The name as letters: the page (0 Latin, 1 kana) and code of each.
static u8 sNamePage[10], sNameCode[10], sNameMax;

static void name_parse(void) {
    u8 kana = 0, n = 0, i;
    for (i = 0; i < 16 && n < 10; i++) {
        u8 b = gMenuWork->name_buf[i];
        if (b == TEXT_EOS || b == 0xFF)
            break;
        if (b == 0xF6) {
            kana ^= 1;
            continue;
        }
        sNamePage[n] = kana;
        sNameCode[n++] = b;
    }
    gMenuWork->name_len = n;
}

// The first n letters into name_buf; 0 (name_buf kept) when they do not fit in the name's bytes.
static int name_build(u8 n) {
    u8 buf[16], kana = 0, k = 0, i;
    for (i = 0; i <= n; i++) {
        u8 page = i < n ? sNamePage[i] : 0;
        if (page != kana) {
            if (k >= sNameMax)
                return 0;
            buf[k++] = 0xF6;
            kana = page;
        }
        if (i < n) {
            if (k >= sNameMax)
                return 0;
            buf[k++] = sNameCode[i];
        }
    }
    for (i = 0; i < 16; i++)
        gMenuWork->name_buf[i] = i < k ? buf[i] : TEXT_EOS;
    return 1;
}

static s32 calc_text_pixel_width(const u8 *text);

static void name_draw(void) {
    s32 i, x;
    disable_sprites(5, NAME_SPR);
    disable_sprites(NAME_LINE, 10);
    render_text_sprites_at(gMenuWork->name_buf, 5, 5, 3, 10, 13, 1, 0);
    gSpriteEntries[4].x = calc_text_pixel_width(gMenuWork->name_buf) + 0x28;
    gSpriteEntries[4].y = 0x1B;
    x = gSpriteEntries[4].x + 2;
    for (i = gMenuWork->name_len; i <= 9; i++) {
        struct SpriteEntry *e = &gSpriteEntries[NAME_LINE + i - gMenuWork->name_len];
        e->flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE;
        e->frame_table = 0;
        e->palette = 0xD;
        e->frame = 0x42;
        e->x = x;
        e->y = 0x1C;
        e->order = 0xFF;
        x += gFontWidths[0x43][0];
    }
}

// A key: a letter, the space, ゛ / ゜ on the last kana, or GRID_BACK.
static void name_key(u16 v) {
    u8 n = gMenuWork->name_len;
    if (v == GRID_BACK) {
        play_sound_effect(5);
        if (n)
            name_build(--gMenuWork->name_len);
        gSpriteEntries[4].flags |= SPRITE_FLAG_VISIBLE;
        name_draw();
        return;
    }
    if (v == GRID_DAKU || v == GRID_HANDAKU) {
        u8 to = n && sNamePage[n - 1] ? gNameGridVoice[v - GRID_DAKU][sNameCode[n - 1]] : 0;
        if (!to) {
            play_sound_effect(6);
            return;
        }
        sNameCode[n - 1] = to;
        name_build(n);
        play_sound_effect(4);
        name_draw();
        return;
    }
    if (n >= 10) {
        play_sound_effect(6);
        return;
    }
    sNamePage[n] = v >> 8 & 1;
    sNameCode[n] = (u8)v;
    if (!name_build(n + 1)) { // no more bytes: the name is full
        play_sound_effect(6);
        return;
    }
    gMenuWork->name_len = n + 1;
    play_sound_effect(4);
    if (gMenuWork->name_len == 10) {
        gSpriteEntries[4].flags &= (u16)~SPRITE_FLAG_VISIBLE;
        play_sound_effect(4);
        gMenuWork->grid_row = 3;
        gMenuWork->grid_col = 2;
    }
    name_draw();
}
#endif

void name_entry_animate_sprite(u16 anim_counter) {
    gSpriteEntries[20].frame = gNameEntrySpriteFrames[anim_counter & 3];
}

static s32 calc_text_pixel_width(const u8 *text) {
    s32 w = 0;
    s32 i;
#ifdef PORTABLE
    port_spr_page_reset(); // the unified text: the name's bytes, 0xF6 changes the page
    for (i = 0; i < 16 && text[i] != TEXT_EOS; i++)
        w += port_spr_width(text[i]);
    return w;
#endif
    for (i = 0; i < 10 && *text != TEXT_EOS; i++)
        w += gFontWidths[*text++][0];
    return w;
}

static inline u32 ato(u32 screen_block, u32 col) {
    return (screen_block << 11) + col * 2;
}

static void name_entry_draw_name_tiles(const u8 *name) {
    u16 *top;
    u16 *bot;
    s32 i;
    u8 char_idx, col, row;
    u32 scr;

    top = BG_TILEMAP(REG_BG1CNT) + 0x65;
    bot = BG_TILEMAP(REG_BG1CNT) + 0x85;
    for (i = 0; i < 10; i++) {
        if (*name != 0) {
            char_idx = *name - 1;
            scr = BGCNT_SCREEN_BLOCK(REG_BG1CNT);
            col = char_idx % 26;
            row = char_idx / 26;
            *top++ = *((u16 *)(VRAM + 0x204) + ((ato(scr, col) + row * 192) >> 1));
            *bot++ = *((u16 *)(VRAM + 0x244) + ((ato(BGCNT_SCREEN_BLOCK(REG_BG1CNT), col) + row * 192) >> 1));
        } else {
            *top++ = 0;
            *bot++ = 0;
        }
        name++;
    }
}

void name_entry_screen_update(void) {
    gNameEntryStates[gGameSubState]();
    if (gFrameCounter & 1) {
        gBg3Scroll.x++;
        gBg3Scroll.y++;
    }
    name_entry_animate_sprite(gFrameCounter >> 3);
}

void name_entry_clear(void) {
    clear_battle_sprite_slot(0, 0x80);
    reset_bg_scroll();
    REG_DISPCNT = 0x60;
    gGameSubState++;
}

// Inline helpers keep agbcc from refolding the sums (see CONTRIBUTING: mul9/sub8) and make it
// reload 0x06004000 instead of keeping it in a callee-saved register.
static inline s32 half8(s32 step) {
    return step / 2 - 0x50;
}
static inline s32 half4(s32 step) {
    return step / 2 + 0x40;
}
static inline s32 mul16(u8 row) {
    return row * 16;
}
static inline void *vram_at2(u32 off) {
    return (void *)(BG_CHAR_ADDR(1) + off);
}

// First step of the name-entry screen (runs once as it opens): BG1-3 tilemaps, tiles, palettes, the letter
// and cursor sprites.
void name_entry_init_graphics(void) {
    u32 size;
    u16 bgcnt;
    vu16 *bg1;
    vu16 *bg2;
    vu16 *bg3;
    u32 zero;
    u32 zero2;
    vu16 **pbg2;
    u8 i;
    u16 tile;
    u32 base;
    u16 *tile_ptr;
    u16 *map;
    s32 y;
    bg1 = &REG_BG1CNT;
    bgcnt = 0x1F05;
    *bg1 = bgcnt;
    bg2 = &REG_BG2CNT;
    bgcnt -= 0xFF;
    pbg2 = &bg2;
    *(*pbg2) = bgcnt;
    bg3 = &REG_BG3CNT;
    bgcnt -= 0xFF;
    *bg3 = bgcnt;
    decompress_and_write_tilemap(gNameEntryBg1Tilemap, *bg1);
    decompress_and_write_tilemap(gNameEntryBg2Tilemap, *(*pbg2));
    decompress_and_write_tilemap(gNameEntryBg3Tilemap, *bg3);
    size = dma3_copy_or_decompress(gNameEntryBgTiles, gDecompressBuffer);
    CpuSet(gDecompressBuffer, vram_at2(0), (size / 2) & 0x1FFFFF);
    gMenuWork->bg_tile_base = (size >> 5) - 1;
    CpuSet(gMedalIconTiles, vram_at2(size), (0x1000 / 2) & 0x1FFFFF);
#ifdef PORTABLE
    name_grid_init(); // before the screen's text: it keeps what it finds (its art may redo the abc box)
    port_ui_text(23); // PC: title, hint and buttons at the window's resolution
#endif
    zero = 0;
    CpuFastSet(&zero, (void *)0x05000000, 0x01000080);
    zero2 = 0;
    CpuFastSet(&zero2, (void *)0x05000200, 0x01000080);
    lz_decompress_dispatch(gMenuObjTilesLz, (void *)OBJ_VRAM0);
    lz_decompress_dispatch(gSpriteFontTiles, (void *)(OBJ_VRAM0 + 0x7400));
    for (i = 0; i < 2; i++) {
        gSpriteEntries[i].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE;
        gSpriteEntries[i].frame_table = 2;
        gSpriteEntries[i].palette = 0xE;
        gSpriteEntries[i].frame = 8;
    }

    gSpriteEntries[0].flags |= SPRITE_FLAG_VFLIP;
    gSpriteEntries[20].flags = SPRITE_FLAG_ENABLED;
    gSpriteEntries[20].frame_table = 2;
    gSpriteEntries[20].x = 0x10;
    gSpriteEntries[20].y = 0x10;
    gSpriteEntries[20].palette = 0;
    gSpriteEntries[20].frame = 0x23;
    if (gNameEntryMode == 0) {
        gSpriteEntries[20].flags |= SPRITE_FLAG_VISIBLE;
    } else {
#ifdef PORTABLE // the Medal's icon over the game's icon 0 (the screen loads only the game's 32; a mod's new ones pass it)
        CpuFastSet(gMedalIconTiles + medal_id(&gMedals[gCurrentMedalSlot]) * 0x80,
                   vram_at2((gMenuWork->bg_tile_base + 1) * 32), 0x20);
        tile = gMenuWork->bg_tile_base + 1;
#else
        tile = gMenuWork->bg_tile_base + ((medal_id(&gMedals[gCurrentMedalSlot]) * 4) + 1);
#endif
        tile |= 0x6000;
        base = BGCNT_SCREEN_OFFSET(REG_BG1CNT);
        map = (u16 *)(BG_SCREEN_ADDR(0) + base);
        tile_ptr = (u16 *)(base + (BG_VRAM + 0xC4));
        *tile_ptr = tile;
        tile_ptr = &map[0x63];
        *tile_ptr = tile + 1;
        tile_ptr = &map[0x82];
        *tile_ptr = tile + 2;
        tile_ptr = &map[0x83];
        *tile_ptr = tile + 3;
    }
    for (i = 0; i < 2; i++) {
        gSpriteEntries[i + 2].flags = SPRITE_FLAG_ENABLED;
        gSpriteEntries[i + 2].frame_table = 2;
        gSpriteEntries[i + 2].palette = 0xE;
        gSpriteEntries[i + 2].frame = 5;
    }

    gSpriteEntries[3].flags |= SPRITE_FLAG_HFLIP;
    gMenuWork->grid_col = 0;
    gMenuWork->grid_row = 0;
    gMenuWork->step = 0;
    gSpriteEntries[0].x = (y = (gMenuWork->grid_col * 8) + 0x14);
    gSpriteEntries[0].y = mul16(gMenuWork->grid_row) + half4(gMenuWork->step);
    gSpriteEntries[1].x = y;
    gSpriteEntries[1].y = mul16(gMenuWork->grid_row) - half8(gMenuWork->step);
    gSpriteEntries[4].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE;
    gSpriteEntries[4].frame_table = 2;
    gSpriteEntries[4].palette = 0xE;
    gSpriteEntries[4].frame = 0x26;
    gGameSubState++;
}

void name_entry_load_name(void) {
    s8 i;
    s32 x;
    u8 k;
    const u8(*tbl)[2];

    REG_DISPCNT |= 0x200;
    REG_DISPCNT |= 0x400;
    REG_DISPCNT |= 0x800;
    REG_DISPCNT |= 0x1000;
    for (i = 0; i < 16; i++)
        gMenuWork->name_buf[i] = TEXT_EOS;
    disable_sprites(5, 10);
    switch (gNameEntryMode) {
    case 0:
#ifdef PORTABLE
        {   // a mod ruleset's start offers its own name (platform/pc/port_start.c)
            const u8 *port_start_offered_name(void);
            const u8 *offer = port_start_offered_name();
            for (i = 0; i < 16; i++) {
                gMenuWork->name_buf[i] = offer ? offer[i] : gDefaultPlayerName[i];
                if (gMenuWork->name_buf[i] == TEXT_EOS)
                    break;
            }
        }
        gMenuWork->name_len = i;
        break;
#endif
        for (i = 0; i < 16; i++) {
            gMenuWork->name_buf[i] = gDefaultPlayerName[i];
            if (gMenuWork->name_buf[i] == TEXT_EOS)
                break;
        }
        gMenuWork->name_len = i;
        break;
    case 1:
        k = medal_id(&gMedals[gCurrentMedalSlot]);
        if (k <= 1) {
            for (i = 0; i < 16; i++) {
                gMenuWork->name_buf[i] = ((const u8 *)gMedalNames[k + 0x20])[i];
                if (gMenuWork->name_buf[i] == TEXT_EOS)
                    break;
            }
        } else {
            for (i = 0; i < 16; i++) {
                gMenuWork->name_buf[i] = medal_kind_name(k)[i];
                if (gMenuWork->name_buf[i] == TEXT_EOS)
                    break;
            }
        }
        gMenuWork->name_len = i;
        break;
    case 2:
        for (i = 0; i < 16; i++) {
            gMenuWork->name_buf[i] = gMedals[gCurrentMedalSlot].name[i];
            if (gMenuWork->name_buf[i] == TEXT_EOS)
                break;
        }
        gMenuWork->name_len = i;
        break;
    }
    CpuSet(gMenuWork->name_buf, gMenuWork->name_buf + 0x10, 8);
    gSpriteEntries[4].x = calc_text_pixel_width(gMenuWork->name_buf) + 0x28;
    gSpriteEntries[4].y = 0x1B;
    render_text_sprites_at(gMenuWork->name_buf, 5, 5, 3, 10, 13, 1, 0);
    x = gSpriteEntries[4].x + 2;
    {
        register const u8(*tb)[2] asm("r4");
        for (i = gMenuWork->name_len; i <= 9; i++) {
            tb = gFontWidths;
            gSpriteEntries[i + 5].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE;
            gSpriteEntries[i + 5].frame_table = 0;
            gSpriteEntries[i + 5].palette = 0xD;
            gSpriteEntries[i + 5].frame = 0x42;
            gSpriteEntries[i + 5].x = x;
            gSpriteEntries[i + 5].y = 0x1C;
            gSpriteEntries[i + 5].order = 0xFF;
            x += tb[0x43][0];
        }
    }
#ifdef PORTABLE
    sNameMax = gNameEntryMode == 0 ? 15 : 13; // the name as letters, drawn again with its bytes (name_draw)
    name_parse();
    name_draw();
#endif
    CpuFastSet(gMenuDigitPalette, (void *)BG_PAL_BACKUP_ADDR(1), 8);
    CpuFastSet(gCursorArrowPalette, (void *)OBJ_PAL_BACKUP_ADDR(14), 8);
    CpuFastSet(gSpriteFontPalette, (void *)OBJ_PAL_BACKUP_ADDR(13), 8);
    CpuFastSet(gNameEntryObjPalette, gPaletteBackup, 8);
#ifdef PORTABLE
    {   // the walking player in the corner (sprite 20, frames 0x23-0x25 = OBJ tiles 0x1B2-0x1C3) copies the front
        // frames 3-5 of field sheet 0: a mod ruleset's start with a player sprite shows that sheet's (as REMAKE_M1),
        // and so does one whose mod replaces the player's sheet (platform/pc/port_start.c)
        int port_start_name_first(void);
        int port_name_entry_sheet(void);
        int sheet = port_start_name_first() ? port_name_entry_sheet() : -1;
        if (gNameEntryMode == 0 && sheet >= 0 && gFieldSpriteTiles[sheet] != NULL &&
            gFieldSpritePalettes[sheet] != NULL) {
            LZ77UnCompVram(gFieldSpriteTiles[sheet], gDecompressBuffer);
            CpuSet(gDecompressBuffer + 3 * 0xC0, (void *)(OBJ_VRAM0 + 0x1B2 * 0x20), 3 * 0xC0 / 2);
            CpuFastSet(gFieldSpritePalettes[sheet], gPaletteBackup, 8);
        }
    }
#endif
    CpuFastSet(gNameEntryBgPalettes, gPaletteBackupBg, 0x80);
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void name_entry_fade_in(void) {
    struct GameWork *game = &gGameWork;
    if (game->stepCounter <= 8) {
        bg_palettes_blend_masked_now(0, 0x20 - game->stepCounter * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0, 0x20 - game->stepCounter * 4, 0xFFFF);
        game->stepCounter++;
    } else {
        gMenuWork->timer = 0;
        gMenuWork->returning = 0;
        gGameSubState++;
    }
}

// Per-frame update of the name-entry screen (runs every frame while naming a Medal): cursor blink and
// movement (rows 0-2 letters, row 3 Space / Back / End), Start / R / A / B, edits the name in gMenuWork->name_buf.
void name_entry_input(void) {
    s32 i;
    s32 x;
    u8 blank;
    u8 col;
    // FAKEMATCH: assigned inline in the arrow position expressions only to shape codegen
    s32 arrow_offset;

    gSpriteEntries[4].frame = ((gFrameCounter / 6) & 3) + 0x26;
#ifdef PORTABLE
    if (gNameGridPages && sGridHd != name_grid_hd()) // the options switched the HD text
        name_grid_draw();
#endif
    if (gMenuWork->returning) {
        if (gMenuWork->timer++ < 8)
            gMenuWork->step++;
        else {
            gMenuWork->timer = 0;
            gMenuWork->returning = 0;
        }
    } else {
        if (gMenuWork->timer++ < 8)
            gMenuWork->step--;
        else {
            gMenuWork->timer = 0;
            gMenuWork->returning = 1;
        }
    }

    if (KEYS_LO(gRepeatKeys) & DPAD_RIGHT) {
        play_sound_effect(2);
        col = gMenuWork->grid_col;
#ifdef PORTABLE
        if (gNameGridPages && gMenuWork->grid_row == 2 && col >= GRID_BOX)
            gMenuWork->grid_col = 0;
        else
#endif
        if (gMenuWork->grid_row == 3 ? col == 2 : col == 0x19)
            gMenuWork->grid_col = 0;
        else
            gMenuWork->grid_col++;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_LEFT) {
        play_sound_effect(2);
        if (gMenuWork->grid_col == 0) {
            gMenuWork->grid_col = gMenuWork->grid_row == 3 ? 2 : 0x19;
#ifdef PORTABLE
            if (gNameGridPages && gMenuWork->grid_row == 2)
                gMenuWork->grid_col = GRID_BOX;
#endif
        } else
            gMenuWork->grid_col--;
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_UP) {
        play_sound_effect(2);
        if (gMenuWork->grid_row == 0) {
            gMenuWork->grid_row = 3;
            if (gMenuWork->grid_col <= 8)
                gMenuWork->grid_col = 0;
            else if (gMenuWork->grid_col <= 0x10)
                gMenuWork->grid_col = 1;
            else
                gMenuWork->grid_col = 2;
        } else {
            gMenuWork->grid_row--;
            if (gMenuWork->grid_row == 2)
                gMenuWork->grid_col = gNameEntryColumnRemap[gMenuWork->grid_col];
        }
    }
    if (KEYS_LO(gRepeatKeys) & DPAD_DOWN) {
        play_sound_effect(2);
        if (gMenuWork->grid_row == 3) {
            gMenuWork->grid_row = 0;
            gMenuWork->grid_col = gNameEntryColumnRemap[gMenuWork->grid_col];
        } else {
            gMenuWork->grid_row++;
            if (gMenuWork->grid_row == 3) {
                if (gMenuWork->grid_col <= 8)
                    gMenuWork->grid_col = 0;
                else if (gMenuWork->grid_col <= 0x10)
                    gMenuWork->grid_col = 1;
                else
                    gMenuWork->grid_col = 2;
            }
        }
    }

#ifdef PORTABLE
    if (gNameGridPages && gMenuWork->grid_row == 2 && gMenuWork->grid_col > GRID_BOX)
        gMenuWork->grid_col = GRID_BOX; // row 2 ends in the abc / ABC box
    if (KEYS_LO(gNewKeys) & SELECT_BUTTON && gNameGridPages) {
        play_sound_effect(2);
        sGridPage = (sGridPage + 1) % gNameGridPages;
        name_grid_draw();
    }
#endif
    if (gMenuWork->grid_row == 3) {
        gSpriteEntries[0].x = gMenuWork->grid_col * 64 - (arrow_offset = (s32)gMenuWork->step / 2 - 0x18);
        gSpriteEntries[0].y = 0x8C;
        gSpriteEntries[1].x = gMenuWork->grid_col * 64 + (arrow_offset = (s32)gMenuWork->step / 2 + 0x58);
        gSpriteEntries[1].y = gSpriteEntries[0].y;
        gSpriteEntries[0].frame = 5;
        gSpriteEntries[1].frame = 5;
        gSpriteEntries[0].flags &= (u16)~SPRITE_FLAG_VFLIP;
        gSpriteEntries[1].flags |= SPRITE_FLAG_HFLIP;
    } else {
        gSpriteEntries[0].x = gMenuWork->grid_col * 8 + 0x14;
        gSpriteEntries[0].y = gMenuWork->grid_row * 24 + (arrow_offset = (s32)gMenuWork->step / 2 + 0x40);
        gSpriteEntries[1].x = gSpriteEntries[0].x;
        gSpriteEntries[1].y = gMenuWork->grid_row * 24 - (arrow_offset = (s32)gMenuWork->step / 2 - 0x50);
        gSpriteEntries[0].frame = 8;
        gSpriteEntries[1].frame = 8;
        gSpriteEntries[0].flags |= SPRITE_FLAG_VFLIP;
        gSpriteEntries[1].flags &= (u16)~SPRITE_FLAG_HFLIP;
#ifdef PORTABLE
        if (gNameGridPages && gMenuWork->grid_row == 2 && gMenuWork->grid_col == GRID_BOX)
            gSpriteEntries[0].x = gSpriteEntries[1].x = 208; // the box's middle
#endif
    }

#ifdef PORTABLE
    // The keys on the name as letters (name_key): the pages, ゛ / ゜ and the name's bytes.
    if (KEYS_LO(gNewKeys) & START_BUTTON) {
        play_sound_effect(4);
        gMenuWork->grid_row = 3;
        gMenuWork->grid_col = 2;
    } else if (KEYS_HI(gNewKeys) & R_BUTTON_HI)
        name_key(0);
    else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        if (gMenuWork->grid_row == 3 && gMenuWork->grid_col == 2) {
            gSpriteEntries[4].flags &= (u16)~SPRITE_FLAG_VISIBLE;
            blank = 1;
            for (i = 0; (u32)i < 16 && gMenuWork->name_buf[i] != TEXT_EOS; i++)
                if (gMenuWork->name_buf[i] != 0) {
                    blank = 0;
                    break;
                }
            if (blank)
                CpuSet(gMenuWork->name_buf + 0x10, gMenuWork->name_buf, 8);
            disable_sprites(5, NAME_SPR);
            disable_sprites(NAME_LINE, 10);
            render_text_sprites_at(gMenuWork->name_buf, 5, 5, 3, 10, 13, 1, 0);
            play_sound_effect(7);
            gGameSubState++;
        } else if (gMenuWork->grid_row == 3)
            name_key(gMenuWork->grid_col ? GRID_BACK : 0);
        else if (gNameGridPages && gMenuWork->grid_row == 2 && gMenuWork->grid_col == GRID_BOX) {
            play_sound_effect(4);
            sGridPage = (sGridPage + 1) % gNameGridPages;
            name_grid_draw();
        } else
            name_key(name_grid_cell());
    } else if (gNewKeys & (B_BUTTON | L_BUTTON))
        name_key(GRID_BACK);
    return;
#endif
    if (KEYS_LO(gNewKeys) & START_BUTTON) {
    start:
        play_sound_effect(4);
        gMenuWork->grid_row = 3;
        gMenuWork->grid_col = 2;
    } else if (KEYS_HI(gNewKeys) & R_BUTTON_HI) {
    space:
        if (gMenuWork->name_len <= 9) {
            play_sound_effect(4);
            gMenuWork->name_buf[gMenuWork->name_len] = 0;
            gMenuWork->name_len++;
            if (gMenuWork->name_len == 10) {
                gSpriteEntries[4].flags &= (u16)~SPRITE_FLAG_VISIBLE;
                disable_sprites(5, 10);
                render_text_sprites_at(gMenuWork->name_buf, 5, 5, 3, 10, 13, 1, 0);
                goto start;
            }
        } else
            play_sound_effect(6);
        goto redraw;
    } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        if (gMenuWork->grid_row == 3) {
            switch (gMenuWork->grid_col) {
            case 1:
                goto back;
            case 0:
                goto space;
            case 2:
                gSpriteEntries[4].flags &= (u16)~SPRITE_FLAG_VISIBLE;
                blank = 1;
                for (i = 0; (u32)i < 16 && gMenuWork->name_buf[i] != TEXT_EOS; i++) {
                    if (gMenuWork->name_buf[i] != 0) {
                        blank = 0;
                        break;
                    }
                }
                if (blank)
                    CpuSet(gMenuWork->name_buf + 0x10, gMenuWork->name_buf, 8);
                disable_sprites(5, 10);
                render_text_sprites_at(gMenuWork->name_buf, 5, 5, 3, 10, 13, 1, 0);
                play_sound_effect(7);
                gGameSubState++;
                return;
            }
        }
        if (gMenuWork->name_len <= 9) {
            play_sound_effect(4);
            gMenuWork->name_buf[gMenuWork->name_len] = gMenuWork->grid_row * 26 + gMenuWork->grid_col + 1;
            gMenuWork->name_len++;
            if (gMenuWork->name_len == 10) {
                gSpriteEntries[4].flags &= (u16)~SPRITE_FLAG_VISIBLE;
                disable_sprites(5, 10);
                render_text_sprites_at(gMenuWork->name_buf, 5, 5, 3, 10, 13, 1, 0);
                goto start;
            }
        } else
            play_sound_effect(6);
    redraw:
        disable_sprites(5, 10);
        render_text_sprites_at(gMenuWork->name_buf, 5, 5, 3, 10, 13, 1, 0);
    } else if (gNewKeys & (B_BUTTON | L_BUTTON)) {
    back:
        play_sound_effect(5);
        if (gMenuWork->name_len != 0) {
            gMenuWork->name_len--;
            gMenuWork->name_buf[gMenuWork->name_len] = TEXT_EOS;
        } else {
            gMenuWork->name_len = 0;
            gMenuWork->name_buf[gMenuWork->name_len] = TEXT_EOS;
        }
        disable_sprites(5, 10);
        render_text_sprites_at(gMenuWork->name_buf, 5, 5, 3, 10, 13, 1, 0);
        gSpriteEntries[4].flags |= SPRITE_FLAG_VISIBLE;
    } else
        return;

    gSpriteEntries[4].x = calc_text_pixel_width(gMenuWork->name_buf) + 0x28;
    gSpriteEntries[4].y = 0x1B;
    x = gSpriteEntries[4].x + 2;
    {
        register const u8(*tb)[2] asm("r4");
        for (i = gMenuWork->name_len; i <= 9; i++) {
            tb = gFontWidths;
            gSpriteEntries[i + 5].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE;
            gSpriteEntries[i + 5].frame_table = 0;
            gSpriteEntries[i + 5].palette = 0xD;
            gSpriteEntries[i + 5].frame = 0x42;
            gSpriteEntries[i + 5].x = x;
            gSpriteEntries[i + 5].y = 0x1C;
            gSpriteEntries[i + 5].order = 0xFF;
            x += tb[0x43][0];
            tb = gFontWidths;
        }
    }
}

void name_entry_wait_sound(void) {
    u32 playing = is_sound_effect_playing(7);
    if (playing == 0) {
        gGameWork.stepCounter = playing;
        gGameSubState++;
    }
}

void name_entry_fade_out_store_name(void) {
    struct GameWork *game = &gGameWork;
    u8 *n = &game->stepCounter;

    if (*n <= 8) {
        bg_palettes_blend_masked_now(0, *n * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0, *n * 4, 0xFFFF);
        (*n)++;
    } else {
        u32 zero;

        REG_DISPCNT &= 0xFDFF;
#ifdef PORTABLE
        port_name_grid_begin(); // the grid's HD letters off with the screen
#endif
        zero = 0;
        CpuFastSet(&zero, (void *)VRAM, 0x01006000);
        switch (gNameEntryMode) {
        case 0:
            CpuSet(gMenuWork->name_buf, gPlayerRecord.name, 8);
#ifdef PORTABLE
            {   // the name entry a mod ruleset's start opened first: the new game starts now (port_start.c)
                int port_start_name_first(void);
                void port_start_name_done(const u8 *name);
                if (port_start_name_first()) {
                    port_start_name_done(gMenuWork->name_buf);
                    dispatch_by_index_0476e8(10);
                    break;
                }
            }
#endif
            dispatch_by_index_0476e8(0);
            break;
        case 1:
            CpuSet(gMenuWork->name_buf, gMedals[gCurrentMedalSlot].name, 7);
            dispatch_by_index_0476e8(1);
            break;
        case 2:
            CpuSet(gMenuWork->name_buf, gMedals[gCurrentMedalSlot].name, 7);
            gGameState = MODE2_STATE_MEDAL_RENAME;
            gGameSubState = 10;
            break;
        }
    }
}
