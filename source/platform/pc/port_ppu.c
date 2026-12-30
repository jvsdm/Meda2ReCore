// Software GBA picture processor, one line at a time: text and affine backgrounds (modes 0-2), bitmap modes 3 and
// 4, regular and affine sprites, windows (WIN0, WIN1, OBJ window) and colour effects (alpha, brighten, darken).
// Mosaic: backgrounds (BGCNT bit 6) and sprites (attr0 bit 12), on a grid fixed to the screen. It reads the GBA registers, VRAM, OAM and palette straight from their mapped addresses.
#include <string.h>
#include "port.h"
#include "port_mods.h"
#include "port_mod_maps.h"
#include "port_mod_medals.h"
#include "port_voxel.h"

int port_obj_hd(uint16_t a0, uint16_t a1, uint16_t a2); // port_text.c

#define IO8(o) (*(volatile uint8_t *)(uintptr_t)(0x04000000 + (o)))
#define IO16(o) (*(volatile uint16_t *)(uintptr_t)(0x04000000 + (o)))
#define IO32(o) (*(volatile uint32_t *)(uintptr_t)(0x04000000 + (o)))
#define VRAM8 ((const uint8_t *)(uintptr_t)0x06000000)
#define PAL16 ((const uint16_t *)(uintptr_t)0x05000000)
#define OAM16 ((const uint16_t *)(uintptr_t)0x07000000)

#define TRANSPARENT 0x8000
enum { L_BG0, L_BG1, L_BG2, L_BG3, L_OBJ, L_BD };

int gPortPpuPass; // PORT_PASS_* (port_voxel.h): which group port_ppu_draw_line draws
int gPortAffineReload; // bits set by a DMA into the reference registers: 1 << (bg * 2 + (0 = X, 1 = Y))

static int32_t sRefX[2], sRefY[2];      // internal reference points of BG2 and BG3
static uint32_t sSeenX[2], sSeenY[2];   // register values they were loaded from

// Line buffers over the widescreen frame: index x + PORT_WIDE_PAD (x from -PORT_WIDE_PAD; 0..239 is the GBA's).
#define LW PORT_WIDE_W
#define LX(x) ((x) + PORT_WIDE_PAD)
static uint16_t sBgL[4][LW];
static uint16_t sObjL[LW];
static uint8_t sObjPrioL[LW], sObjSemiL[LW], sObjWinL[LW];
#define sBg(n) (sBgL[n] + PORT_WIDE_PAD)
#define sObj (sObjL + PORT_WIDE_PAD)
#define sObjPrio (sObjPrioL + PORT_WIDE_PAD)
#define sObjSemi (sObjSemiL + PORT_WIDE_PAD)
#define sObjWin (sObjWinL + PORT_WIDE_PAD)

static uint32_t to_argb(uint16_t c);

int gPortWideFrame;
int gPortWideBgW;
int16_t gPortObjX[128];
int16_t gPortObjDx[128];
uint16_t gPortObjPalA2[128]; // attr2 an entry had when oam.c set gPortObjPal (port_mod_pal.c)
uint8_t gPortObjGlyph[128]; // oam.c: the entry is a kana of the sprite text, drawn from the J's sprite font
const uint8_t *port_kana_sprite_tile(uint8_t code); // port_kana.c
uint8_t gPortObjMap[128];
// Entries a field effect (src/field/scene_3d.c) has taken: placed on the GBA's screen like the field's own sprites,
// so they slide with the wide frame (oam.c). sprite_entry_init / sprite_entry_clear give an entry back.
uint8_t gPortObjFx[128];
static int sX0 = 0, sX1 = GBA_W; // this frame's columns: 0..240, or -PAD..240 + PAD when wide
static int sMapX0, sMapX1;       // this line's map on screen (the first 512-wide layer): the field's sprites stop there

static int32_t sext28(uint32_t v) {
    return (int32_t)(v << 4) >> 4;
}

// A write to BGxX reloads only the internal X, a write to BGxY only Y (the other keeps advancing by PB / PD per line).
static void load_ref_x(int i) {
    sSeenX[i] = IO32(0x28 + i * 0x10);
    sRefX[i] = sext28(sSeenX[i]);
}

static void load_ref_y(int i) {
    sSeenY[i] = IO32(0x2C + i * 0x10);
    sRefY[i] = sext28(sSeenY[i]);
}

static void load_ref(int i) {
    load_ref_x(i);
    load_ref_y(i);
}

// Medal icons with colours of their own (port_mod_medals.c): each BG tile of VRAM a screen copied one of their tiles
// to (and still holds it), with its colours, found once a frame; NULL the tile's bank.
static const uint16_t *sTilePal[0x10000 / 32];
static int sTilePals; // any set this frame

static void find_icon_tiles(void) {
    int t, any = 0;
    if (!port_icon_own_count()) {
        if (sTilePals)
            memset(sTilePal, 0, sizeof(sTilePal));
        sTilePals = 0;
        return;
    }
    for (t = 0; t < 0x10000 / 32; t++)
        any |= (sTilePal[t] = port_icon_tile_pal(t, VRAM8 + t * 32)) != NULL;
    sTilePals = any;
}

// An own-coloured icon's colour c as the screen shows its bank now: faded to black or white as the bank's bright gold
// (colour 2 of the game icons' bank: r0 in the image, r now) has been
static uint16_t icon_colour(uint16_t c, int bank) {
    extern const unsigned short gMedalsListBgPalette[];
    uint16_t r0 = gMedalsListBgPalette[16 * 6 + 2] & 0x7FFF, r = PAL16[bank * 16 + 2] & 0x7FFF;
    int ch, out = 0;
    if (r == r0)
        return c;
    if ((r & 31) <= (r0 & 31) && (r >> 5 & 31) <= (r0 >> 5 & 31) && (r >> 10 & 31) <= (r0 >> 10 & 31)) {
        int k = (r & 31) * 256 / ((r0 & 31) ? (r0 & 31) : 1); // to black: red has the most room
        for (ch = 0; ch < 15; ch += 5)
            out |= (((c >> ch & 31) * k) >> 8 & 31) << ch;
    } else {
        int k = ((r >> 10 & 31) - (r0 >> 10 & 31)) * 256 / (31 - (r0 >> 10 & 31) ? 31 - (r0 >> 10 & 31) : 1); // white
        if (k < 0)
            return c;
        for (ch = 0; ch < 15; ch += 5) {
            int v = c >> ch & 31;
            out |= ((v + (((31 - v) * k) >> 8)) & 31) << ch;
        }
    }
    return (uint16_t)out;
}

void port_ppu_frame_start(void) {
    load_ref(0);
    load_ref(1);
    gPortAffineReload = 0;
    find_icon_tiles();
}

// A field layer drawn from a free tileset (port_mod_maps.h): the layer of this BG (its screen block 6, 10 or 14, char
// block 2, 4 bits: as load_room_graphics sets the field), the fade the game put on the stand-in palette as a map of
// each 5-bit channel (the ramp: grey 0-31 as loaded, what each is now), and the tile animation's frame.
static const struct PortFreeLayer *free_layer_of(uint16_t cnt, uint8_t lut[3][32], int *frame) {
    const struct PortFreeLayer *fl;
    int sbase = (cnt >> 8) & 0x1F, k, c;
    if (((cnt >> 2) & 3) != 2 || (cnt & 0x80) || (sbase != 6 && sbase != 10 && sbase != 14))
        return NULL;
    if (!(fl = port_free_layer((sbase - 6) / 4)))
        return NULL;
    for (k = 0; k < 32; k++)
        for (c = 0; c < 3; c++)
            lut[c][k] = (uint8_t)((PAL16[PORT_FREE_RAMP + k] >> (c * 5)) & 31);
    *frame = fl->anim_of ? port_free_anim_frame() : 0;
    return fl;
}

static uint16_t free_px(const struct PortFreeLayer *fl, uint8_t lut[3][32], int frame, int sx, int sy) {
    int cx = sx >> 3, cy = sy >> 3, px = sx & 7, py = sy & 7;
    uint32_t c, t;
    uint16_t v;
    if (sx < 0 || sy < 0 || cx >= fl->w || cy >= fl->h || !(c = fl->cells[cy * fl->w + cx]))
        return TRANSPARENT;
    if (c & 0x40000000u)
        px = 7 - px;
    if (c & 0x80000000u)
        py = 7 - py;
    t = (c & 0xFFFFFF) - 1;
    if (fl->anim_of && fl->anim_of[t] >= 0) { // an animated tile: its tile at this frame
        const uint32_t *a = fl->anim + fl->anim_of[t];
        t = a[1 + (uint32_t)frame % a[0]];
    }
    v = fl->pix[t * 64 + py * 8 + px];
    if (v & 0x8000)
        return TRANSPARENT;
    return (uint16_t)(lut[0][v & 31] | lut[1][(v >> 5) & 31] << 5 | lut[2][(v >> 10) & 31] << 10);
}

static void draw_text_bg(int n, int y, uint16_t *out) {
    uint16_t cnt = IO16(0x08 + n * 2);
    uint32_t charBase = ((cnt >> 2) & 3) * 0x4000, mapBase = ((cnt >> 8) & 0x1F) * 0x800;
    int bpp8 = (cnt >> 7) & 1, size = cnt >> 14;
    int w = (size & 1) ? 512 : 256, h = (size & 2) ? 512 : 256;
    int hofs = IO16(0x10 + n * 4) & 0x1FF, vofs = IO16(0x12 + n * 4) & 0x1FF;
    int sy = (y + vofs) & (h - 1), x;
    uint8_t lut[3][32];
    int frame = 0;
    const struct PortFreeLayer *fl = free_layer_of(cnt, lut, &frame);
    // a free layer wider or taller than the GBA's 512 px screen: its pixel where the camera really is (the scroll's
    // whole 16 bits, the camera's pixel), the screen block (all stand-in cells) only for what a menu writes over it
    const int bigx = fl && fl->w > 64, bigy = fl && fl->h > 64;
    const int rawh = (int16_t)IO16(0x10 + n * 4), fsy = bigy ? y + (int16_t)IO16(0x12 + n * 4) : sy;
    for (x = sX0; x < sX1; x++) {
        int sx = (x + hofs) & (w - 1), sb = 0, px, py, fsx = bigx ? x + rawh : 0;
        uint16_t e;
        uint32_t tile, addr;
        uint8_t idx;
        if (gPortWideUi && w != 512 && sX0 < 0) {
            // the field menu in widescreen: its layer gPortWideUi pixels right, nothing left of it
            int ux = x - gPortWideUi;
            if (ux < 0 || ux >= GBA_W) {
                out[x] = TRANSPARENT;
                continue;
            }
            sx = (ux + hofs) & (w - 1);
        } else if (sX0 < 0 && (x < 0 || x >= GBA_W || (w == 512 && gPortWideShift))) {
            // the wide sides: only a 512-wide layer (the field's map), only inside its map, never wrapped round; the
            // map slid by gPortWideShift at its edges (over the middle too)
            int lin = x + (bigx ? rawh : hofs) + gPortWideShift, mapw = gPortWideBgW ? gPortWideBgW : w;
            if (w == 512 && x == sX0 && sMapX0 == sX0 && sMapX1 == sX1) {
                sMapX0 = -(bigx ? rawh : hofs) - gPortWideShift;
                sMapX1 = mapw - (bigx ? rawh : hofs) - gPortWideShift;
            }
            if (w != 512 || lin < 0 || lin >= mapw) {
                out[x] = TRANSPARENT;
                continue;
            }
            sx = lin;
            fsx = lin;
            if (bigx)
                sx = lin & (w - 1);
        }
        if (size == 1)
            sb = sx >> 8;
        else if (size == 2)
            sb = sy >> 8;
        else if (size == 3)
            sb = (sx >> 8) + (sy >> 8) * 2;
        e = *(const uint16_t *)(VRAM8 + mapBase + sb * 0x800 + (((sy & 255) >> 3) * 32 + ((sx & 255) >> 3)) * 2);
        if (fl && e == PORT_FREE_CELL) { // a cell of a free tileset's layer, where the game put the stand-in
            out[x] = free_px(fl, lut, frame, bigx ? fsx : sx, fsy);
            continue;
        }
        tile = e & 0x3FF;
        px = sx & 7;
        py = sy & 7;
        if (e & 0x400)
            px = 7 - px;
        if (e & 0x800)
            py = 7 - py;
        if (bpp8) {
            addr = charBase + tile * 64 + py * 8 + px;
            if (addr >= 0x10000) {
                out[x] = TRANSPARENT;
                continue;
            }
            idx = VRAM8[addr];
            out[x] = idx ? (PAL16[idx] & 0x7FFF) : TRANSPARENT;
        } else {
            addr = charBase + tile * 32 + py * 4 + (px >> 1);
            if (addr >= 0x10000) {
                out[x] = TRANSPARENT;
                continue;
            }
            idx = (VRAM8[addr] >> ((px & 1) * 4)) & 0xF;
            if (idx && sTilePals && sTilePal[addr >> 5]) // a Medal icon of the mod in its own colours
                out[x] = icon_colour(sTilePal[addr >> 5][idx] & 0x7FFF, e >> 12);
            else
                out[x] = idx ? (PAL16[(e >> 12) * 16 + idx] & 0x7FFF) : TRANSPARENT;
        }
    }
}

static void draw_affine_bg(int n, uint16_t *out) {
    int i = n - 2;
    uint16_t cnt = IO16(0x08 + n * 2);
    uint32_t charBase = ((cnt >> 2) & 3) * 0x4000, mapBase = ((cnt >> 8) & 0x1F) * 0x800;
    int size = 128 << (cnt >> 14), wrap = (cnt >> 13) & 1, x;
    int16_t pa = (int16_t)IO16(0x20 + i * 0x10), pc = (int16_t)IO16(0x24 + i * 0x10);
    int32_t fx = sRefX[i], fy = sRefY[i];
    for (x = sX0; x < 0; x++)
        out[x] = TRANSPARENT;
    for (x = GBA_W; x < sX1; x++)
        out[x] = TRANSPARENT;
    for (x = 0; x < GBA_W; x++, fx += pa, fy += pc) {
        int tx = fx >> 8, ty = fy >> 8;
        uint8_t tile, idx;
        if (wrap) {
            tx &= size - 1;
            ty &= size - 1;
        } else if (tx < 0 || ty < 0 || tx >= size || ty >= size) {
            out[x] = TRANSPARENT;
            continue;
        }
        tile = VRAM8[mapBase + (ty >> 3) * (size >> 3) + (tx >> 3)];
        idx = VRAM8[charBase + tile * 64 + (ty & 7) * 8 + (tx & 7)];
        out[x] = idx ? (PAL16[idx] & 0x7FFF) : TRANSPARENT;
    }
}

static void draw_bitmap_bg(int mode, int y, uint16_t *out) {
    int x;
    uint32_t page = (IO16(0) & 0x10) ? 0xA000 : 0;
    for (x = sX0; x < 0; x++)
        out[x] = TRANSPARENT;
    for (x = GBA_W; x < sX1; x++)
        out[x] = TRANSPARENT;
    for (x = 0; x < GBA_W; x++) {
        if (mode == 3) {
            out[x] = *(const uint16_t *)(VRAM8 + (y * GBA_W + x) * 2) & 0x7FFF;
        } else if (mode == 4) {
            uint8_t idx = VRAM8[page + y * GBA_W + x];
            out[x] = idx ? (PAL16[idx] & 0x7FFF) : TRANSPARENT;
        } else if (x < 160 && y < 128) {
            out[x] = *(const uint16_t *)(VRAM8 + page + (y * 160 + x) * 2) & 0x7FFF;
        } else {
            out[x] = TRANSPARENT;
        }
    }
}

static const uint8_t kObjW[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
static const uint8_t kObjH[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};

// The colour of pixel (tx, ty) of a sprite entry w pixels wide, -1 where clear. mp: a mod bot's own colours; gl: a kana's
// tile of the sprite text.
static int obj_texel(int tile, int pal, int bpp8, int oneD, int w, int tx, int ty, const uint16_t *mp, const uint8_t *gl) {
    uint32_t addr;
    uint8_t idx;
    int ti;
    if (bpp8) {
        ti = oneD ? tile + ((ty >> 3) * (w >> 3) + (tx >> 3)) * 2 : tile + (ty >> 3) * 32 + (tx >> 3) * 2;
        addr = 0x10000 + (ti & 0x3FF) * 32 + (ty & 7) * 8 + (tx & 7);
        idx = VRAM8[addr];
        return idx ? PAL16[256 + idx] & 0x7FFF : -1;
    }
    ti = oneD ? tile + (ty >> 3) * (w >> 3) + (tx >> 3) : tile + (ty >> 3) * 32 + (tx >> 3);
    addr = 0x10000 + (ti & 0x3FF) * 32 + (ty & 7) * 4 + ((tx & 7) >> 1);
    idx = gl ? (tx < 8 && ty < 8 ? (gl[ty * 4 + (tx >> 1)] >> ((tx & 1) * 4)) & 0xF : 0)
             : (VRAM8[addr] >> ((tx & 1) * 4)) & 0xF;
    return idx ? (mp ? port_mods_obj_colour(mp, pal, idx) : PAL16[256 + pal * 16 + idx]) & 0x7FFF : -1;
}

void port_ppu_obj_size(uint16_t a0, uint16_t a1, int *w, int *h) {
    int shape = a0 >> 14;
    *w = shape == 3 ? 0 : kObjW[shape][a1 >> 14];
    *h = shape == 3 ? 0 : kObjH[shape][a1 >> 14];
}

void port_ppu_obj(uint16_t a0, uint16_t a1, uint16_t a2, const uint16_t *pal, uint32_t *out, int stride) {
    int w, h, x, y;
    port_ppu_obj_size(a0, a1, &w, &h);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            int c;
            if (out[y * stride + x])
                continue;
            c = obj_texel(a2 & 0x3FF, a2 >> 12, (a0 >> 13) & 1, (IO16(0) >> 6) & 1, w, (a1 & 0x1000) ? w - 1 - x : x,
                          (a1 & 0x2000) ? h - 1 - y : y, pal, NULL);
            if (c >= 0) // (semi-transparent, a shadow: half alpha, as in the shadows' pass)
                out[y * stride + x] = ((a0 >> 10) & 3) == 1 ? (to_argb((uint16_t)c) & 0xFFFFFFu) | 0x80000000u
                                                            : to_argb((uint16_t)c);
        }
}

static void draw_objs(int y) {
    uint16_t dispcnt = IO16(0), mosaic = IO16(0x4C);
    int oneD = (dispcnt >> 6) & 1, bitmapMode = (dispcnt & 7) >= 3, i;
    int moH = ((mosaic >> 8) & 0xF) + 1, moV = ((mosaic >> 12) & 0xF) + 1;
    for (i = sX0; i < sX1; i++) {
        sObj[i] = TRANSPARENT;
        sObjPrio[i] = 4;
        sObjSemi[i] = 0;
        sObjWin[i] = 0;
    }
    for (i = 0; i < 128; i++) {
        uint16_t a0 = OAM16[i * 4], a1 = OAM16[i * 4 + 1], a2 = OAM16[i * 4 + 2];
        int affine = (a0 >> 8) & 1, dbl = (a0 >> 9) & 1, mode = (a0 >> 10) & 3, bpp8 = (a0 >> 13) & 1;
        int shape = a0 >> 14, size = a1 >> 14, w, h, bw, bh, sy, x0, px;
        int tile = a2 & 0x3FF, prio = (a2 >> 10) & 3, pal = a2 >> 12;
        int16_t pa = 0x100, pb = 0, pc = 0, pd = 0x100;
        const uint16_t *mp = gPortObjPal[i] && gPortObjPalA2[i] == a2 ? gPortObjPal[i] : NULL; // a mod bot
        const uint8_t *gl = gPortObjGlyph[i] && gPortObjPalA2[i] == a2 ? port_kana_sprite_tile(gPortObjGlyph[i]) : NULL;
        const struct PortPiece *piece;
        if ((!affine && dbl) || mode == 3 || shape == 3 || port_obj_hd(a0, a1, a2))
            continue; // (port_obj_hd: drawn in HD by port_text.c)
        if (gPortPpuPass && (gPortPpuPass == PORT_PASS_UI ? gPortObjMap[i]
                                                          : gPortObjMap[i] != 1 || (prio == 3) != (gPortPpuPass == PORT_PASS_SHADOWS)))
            continue; // the 3D field's passes (port_voxel.c): the field's actors, their shadows, the rest
        w = kObjW[shape][size];
        h = kObjH[shape][size];
        bw = w;
        bh = h;
        if (affine && dbl) {
            bw *= 2;
            bh *= 2;
        }
        piece = bpp8 ? NULL : port_rig_tile((uint32_t)tile); // a mod bot's picture of any size (port_mod_rig.c)
        if (piece) {
            w = piece->w;
            h = piece->h;
            bw = affine ? ((w + h) | 1) + 1 : w; // room to turn
            bh = affine ? bw : h;
        }
        sy = (y - (a0 & 0xFF) + (piece ? (bh - h) / 2 : 0)) & 0xFF;
        if (sy >= bh)
            continue;
        if ((a0 & 0x1000) && moV > 1) {
            // the line of the mosaic block's top; a sprite starting inside a block keeps its own first line
            int my = (y - y % moV - (a0 & 0xFF)) & 0xFF;
            if (my < bh)
                sy = my;
        }
        if (bitmapMode && tile < 512)
            continue;
        x0 = a1 & 0x1FF;
        if (x0 >= 256)
            x0 -= 512;
        if (sX0 < 0 && (gPortObjX[i] & 0x1FF) == x0 + (x0 < 0 ? 512 : 0))
            x0 = gPortObjX[i]; // the whole X (oam.c): a sprite on the wide sides
        if (sX0 < 0)
            x0 += gPortObjDx[i]; // the field menu's at the wide right edge, the field's with the slid map
        if (piece)
            x0 -= (bw - w) / 2;
        if (affine) {
            int p = ((a1 >> 9) & 0x1F) * 16;
            pa = (int16_t)OAM16[p + 3];
            pb = (int16_t)OAM16[p + 7];
            pc = (int16_t)OAM16[p + 11];
            pd = (int16_t)OAM16[p + 15];
        }
        for (px = 0; px < bw; px++) {
            int sx = x0 + px, tx, ty, spx = px, col;
            if (sx < sX0 || sx >= sX1 || (sX0 < 0 && gPortObjMap[i] && (sx < sMapX0 || sx >= sMapX1)))
                continue; // (the sides past the map's edge show only the backdrop, as the GBA's screen would)
            if (sX0 < 0 && !gPortObjMap[i] && (sx < gPortObjDx[i] || sx >= gPortObjDx[i] + GBA_W))
                continue; // a menu's sprite stays in the menu's 240 (the Vehicle icons parked past it as it closes)
            if ((a0 & 0x1000) && moH > 1) {
                spx = px - sx % moH;
                if (spx < 0)
                    spx = 0;
            }
            if (affine) {
                int dx = spx - bw / 2, dy = sy - bh / 2;
                tx = ((pa * dx + pb * dy) >> 8) + w / 2;
                ty = ((pc * dx + pd * dy) >> 8) + h / 2;
                if (tx < 0 || ty < 0 || tx >= w || ty >= h)
                    continue;
            } else {
                tx = (a1 & 0x1000) ? w - 1 - spx : spx;
                ty = (a1 & 0x2000) ? h - 1 - sy : sy;
            }
            if (piece)
                col = piece->px[ty * w + tx] ? port_rig_colour(piece, piece->px[ty * w + tx], pal) : -1;
            else
                col = obj_texel(tile, pal, bpp8, oneD, w, tx, ty, mp, gl);
            if (col < 0)
                continue;
            if (mode == 2) {
                sObjWin[sx] = 1;
                continue;
            }
            // Lowest priority value wins; on a tie the lower OAM index (drawn first) stays.
            if (prio < sObjPrio[sx]) {
                sObj[sx] = (uint16_t)col;
                sObjPrio[sx] = (uint8_t)prio;
                sObjSemi[sx] = mode == 1;
            }
        }
    }
}

// Window edges: an end past the screen or before the start counts as the screen edge (GBATEK).
static int in_range(int v, int a, int b, int limit) {
    if (b > limit || a > b)
        b = limit;
    return v >= a && v < b;
}

static uint32_t to_argb(uint16_t c) {
    uint32_t r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    return 0xFF000000u | ((r << 3 | r >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
}

static uint16_t blend(uint16_t a, uint16_t b, int eva, int evb) {
    int r = ((a & 31) * eva + (b & 31) * evb) >> 4, g = (((a >> 5) & 31) * eva + ((b >> 5) & 31) * evb) >> 4,
        bl = (((a >> 10) & 31) * eva + ((b >> 10) & 31) * evb) >> 4;
    if (r > 31)
        r = 31;
    if (g > 31)
        g = 31;
    if (bl > 31)
        bl = 31;
    return (uint16_t)(r | g << 5 | bl << 10);
}

static uint16_t fade(uint16_t c, int evy, int up) {
    int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    if (up) {
        r += ((31 - r) * evy) >> 4;
        g += ((31 - g) * evy) >> 4;
        b += ((31 - b) * evy) >> 4;
    } else {
        r -= (r * evy) >> 4;
        g -= (g * evy) >> 4;
        b -= (b * evy) >> 4;
    }
    return (uint16_t)(r | g << 5 | b << 10);
}

// port_voxel.c: text BG n over the whole map, a tile at a time (the field's 512 x 512 layers hold the map; a free
// layer wider or taller than that, its pixels where the map is). ARGB, 0 where clear.
// port_voxel.c: what port_ppu_bg_area's picture of the field's layers depends on beyond VRAM and the palette (the
// layers' registers, a free layer and its animation frame): the same stamp, the same picture
uint32_t port_ppu_bg_stamp(void) {
    uint32_t h = 2166136261u;
    int n;
    for (n = 1; n < 4; n++) {
        uint16_t cnt = IO16(0x08 + n * 2);
        uint8_t lut[3][32];
        int frame = 0;
        const struct PortFreeLayer *fl = free_layer_of(cnt, lut, &frame);
        h = (h ^ cnt) * 16777619u;
        h = (h ^ (uint32_t)(uintptr_t)fl) * 16777619u;
        h = (h ^ (uint32_t)frame) * 16777619u;
    }
    return h ^ (uint32_t)(uintptr_t)sTilePals;
}

void port_ppu_bg_area(int n, int w, int h, uint32_t *out) {
    uint16_t cnt = IO16(0x08 + n * 2);
    uint32_t charBase = ((cnt >> 2) & 3) * 0x4000, mapBase = ((cnt >> 8) & 0x1F) * 0x800;
    int bpp8 = (cnt >> 7) & 1, size = cnt >> 14;
    int lw = (size & 1) ? 512 : 256, lh = (size & 2) ? 512 : 256, tx, ty, px, py;
    uint8_t lut[3][32];
    int frame = 0;
    const struct PortFreeLayer *fl = free_layer_of(cnt, lut, &frame);
    for (ty = 0; ty < (h + 7) / 8; ty++)
        for (tx = 0; tx < (w + 7) / 8; tx++) {
            int sx = (tx * 8) & (lw - 1), sy = (ty * 8) & (lh - 1), sb = 0;
            uint16_t e;
            uint32_t tile;
            if (size == 1)
                sb = sx >> 8;
            else if (size == 2)
                sb = sy >> 8;
            else if (size == 3)
                sb = (sx >> 8) + (sy >> 8) * 2;
            e = *(const uint16_t *)(VRAM8 + mapBase + sb * 0x800 + (((sy & 255) >> 3) * 32 + ((sx & 255) >> 3)) * 2);
            tile = e & 0x3FF;
            for (py = 0; py < 8 && ty * 8 + py < h; py++) {
                uint32_t *row = out + (ty * 8 + py) * w + tx * 8;
                for (px = 0; px < 8 && tx * 8 + px < w; px++) {
                    int qx = (e & 0x400) ? 7 - px : px, qy = (e & 0x800) ? 7 - py : py;
                    uint16_t c = TRANSPARENT;
                    uint32_t addr;
                    uint8_t idx;
                    if (fl && e == PORT_FREE_CELL) {
                        int mx = tx * 8 + px, my = ty * 8 + py;
                        c = free_px(fl, lut, frame, fl->w > 64 ? mx : (mx & (lw - 1)), fl->h > 64 ? my : (my & (lh - 1)));
                    } else if (bpp8) {
                        addr = charBase + tile * 64 + qy * 8 + qx;
                        idx = addr < 0x10000 ? VRAM8[addr] : 0;
                        if (idx)
                            c = PAL16[idx] & 0x7FFF;
                    } else {
                        addr = charBase + tile * 32 + qy * 4 + (qx >> 1);
                        idx = addr < 0x10000 ? (VRAM8[addr] >> ((qx & 1) * 4)) & 0xF : 0;
                        if (idx && sTilePals && sTilePal[addr >> 5])
                            c = icon_colour(sTilePal[addr >> 5][idx] & 0x7FFF, e >> 12);
                        else if (idx)
                            c = PAL16[(e >> 12) * 16 + idx] & 0x7FFF;
                    }
                    row[px] = c == TRANSPARENT ? 0 : to_argb(c);
                }
            }
        }
}

void port_ppu_draw_line(int y, uint32_t *out) {
    uint16_t dispcnt = IO16(0), bldcnt = IO16(0x50), bldalpha = IO16(0x52);
    int mode = dispcnt & 7, n, x, prio[4];
    int bgOn[4] = {0, 0, 0, 0};
    int eva = bldalpha & 31, evb = (bldalpha >> 8) & 31, evy = IO16(0x54) & 31;
    int winAny = (dispcnt >> 13) & 7;
    uint16_t win0h = IO16(0x40), win1h = IO16(0x42), win0v = IO16(0x44), win1v = IO16(0x46);
    uint16_t winin = IO16(0x48), winout = IO16(0x4A);
    int in0y, in1y;
    int32_t keepX[2] = {sRefX[0], sRefX[1]}, keepY[2] = {sRefY[0], sRefY[1]};

    // Reference points rewritten during the frame (by the HBlank DMA or a handler) are reloaded.
    for (n = 0; n < 2; n++) {
        if ((gPortAffineReload >> (n * 2) & 1) || IO32(0x28 + n * 0x10) != sSeenX[n])
            load_ref_x(n);
        if ((gPortAffineReload >> (n * 2 + 1) & 1) || IO32(0x2C + n * 0x10) != sSeenY[n])
            load_ref_y(n);
    }
    gPortAffineReload = 0;
    sX0 = gPortWideFrame ? -PORT_WIDE_PAD : 0;
    sX1 = gPortWideFrame ? GBA_W + PORT_WIDE_PAD : GBA_W;
    sMapX0 = sX0;
    sMapX1 = sX1;

    if (dispcnt & 0x80) {
        for (x = sX0; x < sX1; x++)
            out[x] = gPortPpuPass ? 0 : 0xFFFFFFFFu;
        return;
    }
    if (eva > 16)
        eva = 16;
    if (evb > 16)
        evb = 16;
    if (evy > 16)
        evy = 16;

    for (n = 0; n < 4; n++) {
        uint16_t cnt = IO16(0x08 + n * 2), mosaic = IO16(0x4C);
        int mh = (cnt & 0x40) ? (mosaic & 0xF) + 1 : 1, mv = (cnt & 0x40) ? ((mosaic >> 4) & 0xF) + 1 : 1;
        int my = y - y % mv; // the mosaic block's top line (affine layers keep their own line: see below)
        prio[n] = cnt & 3;
        if (!((dispcnt >> (8 + n)) & 1) || (gPortPpuPass == PORT_PASS_SHADOWS) ||
            (gPortPpuPass == PORT_PASS_UI && n != 0))
            continue; // (the actors' pass keeps the layers: an actor's pixel only where the GBA picture shows it)
        if (mode == 0 || (mode == 1 && n < 2)) {
            draw_text_bg(n, my, sBg(n));
            bgOn[n] = 1;
        } else if ((mode == 1 && n == 2) || (mode == 2 && n >= 2)) {
            // the reference point advances per line, so only the horizontal mosaic applies here
            draw_affine_bg(n, sBg(n));
            bgOn[n] = 1;
        } else if (mode >= 3 && n == 2) {
            draw_bitmap_bg(mode, my, sBg(n));
            bgOn[n] = 1;
        }
        if (bgOn[n] && mh > 1)
            for (x = 0; x < GBA_W; x++)
                sBg(n)[x] = sBg(n)[x - x % mh];
    }
    if (dispcnt & 0x1000)
        draw_objs(y);
    else
        for (x = sX0; x < sX1; x++) {
            sObj[x] = TRANSPARENT;
            sObjWin[x] = 0;
        }

    in0y = in_range(y, win0v >> 8, win0v & 0xFF, GBA_H);
    in1y = in_range(y, win1v >> 8, win1v & 0xFF, GBA_H);

    for (x = sX0; x < sX1; x++) {
        int ctl = 0x3F, l, p, top = L_BD, second = L_BD, topPrio = 5, secPrio = 5;
        uint16_t topCol = PAL16[0] & 0x7FFF, secCol = topCol, c;
        if (winAny) {
            if ((dispcnt & 0x2000) && in0y && in_range(x, win0h >> 8, win0h & 0xFF, GBA_W))
                ctl = winin & 0x3F;
            else if ((dispcnt & 0x4000) && in1y && in_range(x, win1h >> 8, win1h & 0xFF, GBA_W))
                ctl = (winin >> 8) & 0x3F;
            else if ((dispcnt & 0x8000) && sObjWin[x])
                ctl = (winout >> 8) & 0x3F;
            else
                ctl = winout & 0x3F;
        }
        // Front to back: priority 0..3; at each priority the OBJ layer, then BG0..BG3.
        for (p = 0; p < 4 && second == L_BD; p++) {
            if ((ctl & 0x10) && sObj[x] != TRANSPARENT && sObjPrio[x] == p) {
                if (top == L_BD) {
                    top = L_OBJ;
                    topCol = sObj[x];
                    topPrio = p;
                } else {
                    second = L_OBJ;
                    secCol = sObj[x];
                    secPrio = p;
                    break;
                }
            }
            for (l = 0; l < 4; l++) {
                if (!bgOn[l] || prio[l] != p || !((ctl >> l) & 1) || sBg(l)[x] == TRANSPARENT)
                    continue;
                if (top == L_BD) {
                    top = l;
                    topCol = sBg(l)[x];
                    topPrio = p;
                } else {
                    second = l;
                    secCol = sBg(l)[x];
                    secPrio = p;
                    break;
                }
            }
        }
        (void)topPrio;
        (void)secPrio;
        c = topCol;
        if (ctl & 0x20) {
            int effect = (bldcnt >> 6) & 3;
            int firstOk = (bldcnt >> top) & 1, secondOk = (bldcnt >> (8 + second)) & 1;
            if (top == L_OBJ && sObjSemi[x] && secondOk)
                c = blend(topCol, secCol, eva, evb);
            else if (effect == 1 && firstOk && secondOk)
                c = blend(topCol, secCol, eva, evb);
            else if (effect == 2 && firstOk)
                c = fade(topCol, evy, 1);
            else if (effect == 3 && firstOk)
                c = fade(topCol, evy, 0);
        }
        if (gPortPpuPass) { // the 3D field's passes: clear where only the backdrop is
            if (top == L_BD || (gPortPpuPass == PORT_PASS_ACTORS && top != L_OBJ))
                out[x] = 0;
            else if (gPortPpuPass == PORT_PASS_SHADOWS && sObjSemi[x])
                out[x] = (to_argb(topCol) & 0xFFFFFFu) | 0x80000000u;
            else
                out[x] = to_argb(gPortPpuPass == PORT_PASS_UI && second != L_BD ? c : topCol);
            continue;
        }
        out[x] = to_argb(c);
    }
    if (gPortPpuPass) { // a pass draws the line again: the reference points stay where the picture's left them
        for (n = 0; n < 2; n++)
            sRefX[n] = keepX[n], sRefY[n] = keepY[n];
        return;
    }

    // The internal reference points move by PB / PD each line.
    for (n = 0; n < 2; n++) {
        sRefX[n] += (int16_t)IO16(0x22 + n * 0x10);
        sRefY[n] += (int16_t)IO16(0x26 + n * 0x10);
    }
}
