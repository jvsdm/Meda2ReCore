// BG helpers shared by the title, save and item screens: clear all sprites, clear BG1 / BG2 tilemaps,
// and draw decimal numbers into BG tilemaps (draw_number*, plain and two-tile tall digits). Called from
// code_0805AB40 and code_0805EE6C; several of the variants are dead code.
#include "global.h"

void free_all_sprites(void) {
    s32 i;

    for (i = 0; i < 128; i++)
        gSpriteEntries[i].flags = 0;
}

static void clear_vram_bg2_tilemap(void) {
    u32 zero = 0;
    vu16 *bg2;
    u16 bgcnt;

    CpuFastSet(&zero, (void *)BG_CHAR_ADDR(2), 0x01001000);
    lz_decompress_dispatch(gMenuDigitTilesLz, (void *)(BG_VRAM + 0x8020));
    CpuFastSet(gMenuDigitPalette, (void *)0x05000020, 8);
    bg2 = &REG_BG2CNT;
    bgcnt = 0x1608;
    *bg2 = bgcnt;
    REG_DISPCNT |= 0x400;
}

static void clear_vram_bg1_tilemap(void) {
    u32 zero = 0;
    vu16 *bg1;
    u16 bgcnt;

    CpuFastSet(&zero, (void *)BG_CHAR_ADDR(1), 0x01001000);
    lz_decompress_dispatch(gMenuDigitTilesLz, (void *)(BG_VRAM + 0x4020));
    bg1 = &REG_BG1CNT;
    bgcnt = 0x1E04;
    *bg1 = bgcnt;
    REG_DISPCNT |= 0x200;
}

static void clear_vram_bg2_screenblock(void) {
    u32 zero = 0;
    vu16 *bg2;
    u16 bgcnt;

    CpuFastSet(&zero, (void *)(BG_VRAM + 0x8400), 0x01000F00);
    bg2 = &REG_BG2CNT;
    bgcnt = 0x1608;
    *bg2 = bgcnt;
    REG_DISPCNT |= 0x400;
}

// Decimal number on BG screen block bg: width > 0 right-aligned blank-padded, < 0 zero-padded in -width
// places, 0 left-aligned.
#ifdef PORTABLE
int port_ui_number(const volatile u16 *first, u32 n, u32 rows, u32 value, u32 digits, u32 tile);
void port_ui_number_cells(const volatile u16 *first, u32 n);
#endif

void draw_number(u16 value, s32 width, u8 x, u8 y, u8 pal, u8 bg) {
    u16 buf[6];
    u16 base = gMenuWork->bg_tile_base + 0x16;
    s8 w = width;
    vu16 *dst;
    s32 i;
#ifdef PORTABLE
    u32 shown = value, len = 1, cells = w > 0 ? (u32)w : w < 0 ? (u32)-w : 0;
    u16 under[8];
    vu16 *at = (vu16 *)(VRAM + (bg << 11)) + x + y * 32;
    for (i = value; i >= 10; i /= 10)
        len++;
    if (!cells)
        cells = len;
    for (i = 0; i < (s32)cells && i < 8; i++) // what the cells showed (a translation's art may keep it)
        under[i] = at[i];
#endif

    if (w != 0) {
        if (w > 0) {
            dst = (vu16 *)(VRAM + (bg << 11)) + (x + w - 1) + y * 32;
            for (i = 0; i < w; i++) {
                if (i != 0 && value == 0)
                    *dst-- = pal << 12;
                else {
                    *dst-- = (value % 10 + base) | (pal << 12);
                    value /= 10;
                }
            }
        } else {
            s8 n = -w;
            dst = (vu16 *)(VRAM + (bg << 11)) + (x + n - 1) + y * 32;
            for (i = 0; i < n; i++) {
                if (i != 0 && value == 0)
                    *dst-- = base | (pal << 12);
                else {
                    *dst-- = (value % 10 + base) | (pal << 12);
                    value /= 10;
                }
            }
        }
    } else {
        dst = (vu16 *)(VRAM + (bg << 11)) + x + y * 32;
        for (i = 0; i <= 4; i++) {
            buf[i] = value % 10;
            if (value == 0 && i != 0)
                break;
            value /= 10;
        }
        for (i--; i >= 0; i--)
            *dst++ = (buf[i] + base) | (pal << 12);
    }
#ifdef PORTABLE // PC: the number in the labels' font (platform/pc/port_text.c); w < 0: zero-padded; w <= 0: from x
    if (port_ui_number(at, cells, 1, shown, (w < 0 ? (u32)(-w) << 8 : 0) | (w <= 0 ? 0x800u : 0) | 5,
                       base | pal << 12)) {
        for (i = 0; i < (s32)cells && i < 8; i++)
            at[i] = under[i];
        port_ui_number_cells(at, cells);
    }
#endif
}

// draw_number with 2-tile-tall digits (rows y and y + 1).
void draw_number_tall(u16 value, s8 w, u8 x, u8 y, u8 pal, u8 bg) {
    u16 buf[6];
    u16 saved = value;
    u16 base = gMenuWork->bg_tile_base + 1;
    vu16 *dst;
    s32 i;
#ifdef PORTABLE
    s8 w0 = w;
    u16 base0 = base;
#endif

    if (w != 0) {
        if (w > 0) {
            dst = (vu16 *)(VRAM + (bg << 11)) + (x + w - 1) + y * 32;
            for (i = 0; i < w; i++) {
                if (i != 0 && value == 0)
                    *dst-- = pal << 12;
                else {
                    *dst-- = (value % 10 + base) | (pal << 12);
                    value /= 10;
                }
            }
            value = saved;
            base += 10;
            dst = (vu16 *)(VRAM + (bg << 11)) + (x + w - 1) + (y + 1) * 32;
            for (i = 0; i < w; i++) {
                if (i != 0 && value == 0)
                    *dst-- = pal << 12;
                else {
                    *dst-- = (value % 10 + base) | (pal << 12);
                    value /= 10;
                }
            }
        } else {
            w = -w;
            dst = (vu16 *)(VRAM + (bg << 11)) + (x + w - 1) + y * 32;
            for (i = 0; i < w; i++) {
                if (i != 0 && value == 0)
                    *dst-- = base | (pal << 12);
                else {
                    *dst-- = (value % 10 + base) | (pal << 12);
                    value /= 10;
                }
            }
            value = saved;
            base += 10;
            dst = (vu16 *)(VRAM + (bg << 11)) + (x + w - 1) + (y + 1) * 32;
            for (i = 0; i < w; i++) {
                if (i != 0 && value == 0)
                    *dst-- = base | (pal << 12);
                else {
                    *dst-- = (value % 10 + base) | (pal << 12);
                    value /= 10;
                }
            }
        }
    } else {
        dst = (vu16 *)(VRAM + (bg << 11)) + x + y * 32;
        for (i = 0; i <= 4; i++) {
            if ((buf[i] = value % 10) == 0 && i != 0)
                break;
            value /= 10;
        }
        for (i--; i >= 0; i--)
            *dst++ = (buf[i] + base) | (pal << 12);
        dst = (vu16 *)(VRAM + (bg << 11)) + x + (y + 1) * 32;
        value = saved;
        for (i = 0; i <= 4; i++) {
            if ((buf[i] = value % 10) == 0 && i != 0)
                break;
            value /= 10;
        }
        for (i--; i >= 0; i--)
            *dst++ = (buf[i] + base) | (pal << 12);
    }
#ifdef PORTABLE // PC: the number in the labels' font (the shop list's quantities); w < 0: zero-padded; w == 0: from x
    {
        u32 n = w0 < 0 ? (u32)-w0 : (u32)w0, k;
        if (w0 == 0)
            for (n = 1, k = saved; k >= 10 && n < 5; k /= 10)
                n++;
        port_ui_number((vu16 *)(VRAM + (bg << 11)) + x + y * 32, n, 2, saved,
                       (w0 < 0 ? n << 8 : 0) | (w0 == 0 ? 0x800u : 0) | n, base0 | pal << 12);
    }
#endif
}

// Runtime: item list page numbers (item_menu_draw_page_numbers).
void draw_number_3digits(s32 n, s32 x, s32 y) {
    s32 pal = 13;
    u16 base = gMenuWork->bg_tile_base + 0x16;
    vu16 *dst = (vu16 *)(VRAM + 0xF000);

    dst = dst + x + y * 32;
    if (n / 100 % 10)
        *dst = (base + n / 100 % 10) | (pal << 12);
    else
        *dst = 0;
    *dst++;
    if (n / 100 % 10 || n / 10 % 10)
        *dst = (base + n / 10 % 10) | (pal << 12);
    else
        *dst = 0;
    *dst++;
    *dst = (base + n % 10) | (pal << 12);
#ifdef PORTABLE // PC: the number in the labels' font
    port_ui_number((vu16 *)(VRAM + 0xF000) + x + y * 32, 3, 1, (u32)n % 1000, 3, base | pal << 12);
#endif
}

// n % 100 as 2-tile-tall digits. Runtime: item quantities (update_battle_medapart_icons).
void draw_number_2digits_tall(s32 n, s32 x, s32 y) {
    s16 base;
    s32 pal = 12;
    vu16 *dst;
    s32 sbb = 30;

    n %= 100;
    base = gMenuWork->bg_tile_base;
    dst = (vu16 *)(VRAM + (sbb << 11)) + x + y * 32;
    if (n / 100 % 10 || n / 10 % 10)
        *dst = (n / 10 % 10 + (base + 1)) | (pal << 12);
    else
        *dst = 0;
    *dst++;
    *dst = (n % 10 + (base + 1)) | (pal << 12);
    dst = (vu16 *)(VRAM + (sbb << 11)) + x + (y + 1) * 32;
    if (n / 100 % 10 || n / 10 % 10)
        *dst = (n / 10 % 10 + (base + 0xB)) | (pal << 12);
    else
        *dst = 0;
    *dst++;
    *dst = (n % 10 + (base + 0xB)) | (pal << 12);
#ifdef PORTABLE // PC: the number in the labels' font
    port_ui_number((vu16 *)(VRAM + (sbb << 11)) + x + y * 32, 2, 2, (u32)n, 2, (u16)(base + 1) | pal << 12);
#endif
}

// 5 digits on BG screen block 22, leading zeros blanked.
static void draw_number_5digits(u16 value, u8 x, u8 y) {
    vu16 *dst;
    u32 sbb = 22;
    u32 pal = 1;
    u16 base = 0x16;
    u16 digit;

    dst = (vu16 *)(VRAM + sbb * 0x800 + x * 2 + y * 64);
    digit = value / 10000;
    if (digit != 0)
        *dst = (digit + base) | (pal << 12);
    else
        *dst = 0;
    *dst++;

    digit = (u16)(value / 1000) % 10;
    if (digit != 0 || (u16)(value / 10000) != 0)
        *dst = (digit + base) | (pal << 12);
    else
        *dst = 0;
    *dst++;

    digit = (u16)(value / 100) % 10;
    if (digit != 0 || (u16)(value / 10000) != 0 || (u16)((u16)(value / 1000) % 10) != 0)
        *dst = (digit + base) | (pal << 12);
    else
        *dst = 0;
    *dst++;

    digit = (u16)(value / 10) % 10;
    if (digit != 0 || (u16)(value / 10000) != 0 || (u16)((u16)(value / 1000) % 10) != 0 ||
        (u16)((u16)(value / 100) % 10) != 0)
        *dst = (digit + base) | (pal << 12);
    else
        *dst = 0;
    *dst++;

    *dst = (value % 10 + base) | (pal << 12);
}

// Unused.
static void draw_number_5digits_tall(u16 value, u8 x, u8 y) {
    vu16 *dst;
    u32 pal = 1;
    u16 base = 1;
    u32 sbb = 22;
    u16 digit;

    dst = (vu16 *)(VRAM + sbb * 0x800 + x * 2 + y * 64);
    digit = value / 10000;
    if (digit != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = (u16)(value / 1000) % 10;
    if (digit != 0 || (u16)(value / 10000) != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = (u16)(value / 100) % 10;
    if (digit != 0 || (u16)(value / 10000) != 0 || (u16)((u16)(value / 1000) % 10) != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = (u16)(value / 10) % 10;
    if (digit != 0 || (u16)(value / 10000) != 0 || (u16)((u16)(value / 1000) % 10) != 0 ||
        (u16)((u16)(value / 100) % 10) != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    *dst = (value % 10 + base) | (pal << 12);

    dst = (vu16 *)(VRAM + sbb * 0x800 + x * 2 + (y + 1) * 64);
    base = 0xB;
    digit = value / 10000;
    if (digit != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = (u16)(value / 1000) % 10;
    if (digit != 0 || (u16)(value / 10000) != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = (u16)(value / 100) % 10;
    if (digit != 0 || (u16)(value / 10000) != 0 || (u16)((u16)(value / 1000) % 10) != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = (u16)(value / 10) % 10;
    if (digit != 0 || (u16)(value / 10000) != 0 || (u16)((u16)(value / 1000) % 10) != 0 ||
        (u16)((u16)(value / 100) % 10) != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    *dst = (value % 10 + base) | (pal << 12);
}

// Unused; the tens-of-thousands digit misses its % 10 in the original.
static void draw_number_7digits(u32 value, u32 x, u32 y) {
    vu16 *dst;
    u32 sbb = 22;
    u32 pal = 1;
    u16 base = 0x16;
    u16 digit;

    dst = (vu16 *)(VRAM + sbb * 0x800 + x * 2 + y * 64);
    digit = value / 1000000;
    if (digit != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = value / 100000 % 10;
    if (digit != 0 || value / 1000000 != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = value / 10000 % 10;
    if (digit != 0 || value / 1000000 != 0 || value / 100000 % 10 != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = value / 1000 % 10;
    if (digit != 0 || value / 1000000 != 0 || value / 100000 % 10 != 0 || value / 10000 % 10 != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = value / 100 % 10;
    if (digit != 0 || value / 1000000 != 0 || value / 100000 % 10 != 0 || value / 10000 % 10 != 0 ||
        value / 1000 % 10 != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    digit = value / 10 % 10;
    if (digit != 0 || value / 1000000 != 0 || value / 100000 % 10 != 0 || value / 10000 != 0 ||
        value / 1000 % 10 != 0 || value / 100 % 10 != 0)
        *dst++ = (digit + base) | (pal << 12);
    else
        *dst++;

    *dst = (value % 10 + base) | (pal << 12);
}

// Unused (nothing calls it): writes row `row` of a len-wide byte grid to screenblock 22 at (x, y) as
// tiles 0x9F + byte, palette 1.
static void bg22_draw_tile_row(u8 *src, u16 row, u16 x, u16 y, u8 len) {
    u32 entry;
    vu16 *dst;
    u32 sbb = 22;
    u16 i;

    entry &= 0xFFFF0000;
    dst = (vu16 *)(VRAM + sbb * 0x800 + x * 2 + y * 64);
    ((struct BgTileEntry *)&entry)->pal = 1;
    for (i = 0; i < len; i++) {
        ((struct BgTileEntry *)&entry)->tile = (src + i)[row * len] + 0x9F;
        *dst++ = *(u16 *)&entry;
    }
}

static void copy_palettes_to_backup(void) {
    CpuFastSet((void *)(PLTT + 0x200), gPaletteBackup, 0x80);
    CpuFastSet((void *)PLTT, gPaletteBackupBg, 0x80);
}
