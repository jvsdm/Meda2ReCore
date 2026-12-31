// Sprite engine: DMA copies and LZ decompression of sprite tiles into VRAM, OAM shape/size setup, OAM entry
// copies (priority, flips, affine params), and the sprite trees (load_sprite_tree_recursive,
// render_sprite_node_recursive) used for scene layers and animations (setup_medabot_part_sprites).
// Used by the menus, battle and field scenes; talks to engine/oam and engine/decompress.

#include "global.h"
#include "constants/medaparts.h"

// guess: enters one of the link scenes (game mode 2, states 26 / 17 / 16 / 20) from the menus
void goto_link_scene(u32 scene) {
    switch (scene) {
    case 0:
        link_enter_handshake();
        break;
    case 1:
        link_enter_medal_trade();
        break;
    case 2:
        link_enter_medapart_trade();
        break;
    case 3:
        link_enter_menu();
        break;
    }
}

u32 dma3_copy_or_decompress(const u32 *src, void *dst) {
    u32 hdr = *src;
    u32 size = hdr >> 8;

    if (((hdr << 24) >> 28) == 1) {
        LZ77UnCompWram(src, dst);
    } else {
        vu32 *dma;

        CpuCopy16(src, dst, size / 2);
        dma = (vu32 *)REG_ADDR_DMA3;
        dma[0] = (u32)src + size / 2;
        dma[1] = (u32)dst + size / 2;
        dma[2] = 0x80000000 | (size / 2 / 2);
        DMA_KICK(3);
        dma[2];
    }
    return size;
}

// Word copy; returns the 0-3 bytes left over.
static u32 mem_copy32_partial(u32 *dst, const u32 *src, u32 n) {
    while (n > 3) {
        *dst++ = *src++;
        n -= 4;
    }
    return n;
}

// Halfword copy; returns the 0-1 byte left over.
static u32 mem_copy16_partial(u16 *dst, const u16 *src, u32 n) {
    while (n > 1) {
        *dst++ = *src++;
        n -= 2;
    }
    return n;
}

static void mem_copy8(u8 *dst, const u8 *src, u32 n) {
    while (n != 0) {
        *dst++ = *src++;
        n--;
    }
}

static void set_oam_sprite_shape_size(u8 *oam, s32 h, s32 w) {
    if (h > w) {
        oam[1] = (oam[1] & 0x3F) | 0x80;
        if (h == 8)
            oam[3] = oam[3] & 0x3F;
        else if (h == 64)
            oam[3] |= 0xC0;
        else if (w == 8)
            oam[3] = (oam[3] & 0x3F) | 0x40;
        else
            oam[3] = (oam[3] & 0x3F) | 0x80;
    } else if (h < w) {
        oam[1] = (oam[1] & 0x3F) | 0x40;
        if (w == 8)
            oam[3] = oam[3] & 0x3F;
        else if (w == 64)
            oam[3] |= 0xC0;
        else if (h == 8)
            oam[3] = (oam[3] & 0x3F) | 0x40;
        else
            oam[3] = (oam[3] & 0x3F) | 0x80;
    } else {
        oam[1] = oam[1] & 0x3F;
        if (h == 8)
            oam[3] = oam[3] & 0x3F;
        else if (h == 16)
            oam[3] = (oam[3] & 0x3F) | 0x40;
        else if (h == 32)
            oam[3] = (oam[3] & 0x3F) | 0x80;
        else
            oam[3] |= 0xC0;
    }
}

// OAM attr0 shape / attr1 size bits -> height << 16 | width in pixels.
u32 oam_shape_size_dims(s32 shape, s32 size) {
    u32 dims = 0;

    switch (shape) {
    case 0:
        switch (size) {
        case 0:
            dims = 0x00080008;
            break;
        case 0x40000000:
            dims = 0x00100010;
            break;
        case (s32)0x80000000:
            dims = 0x00200020;
            break;
        case (s32)0xC0000000:
            dims = 0x00400040;
            break;
        }
        break;
    case 0x4000:
        switch (size) {
        case 0:
            dims = 0x00080010;
            break;
        case 0x40000000:
            dims = 0x00080020;
            break;
        case (s32)0x80000000:
            dims = 0x00100020;
            break;
        case (s32)0xC0000000:
            dims = 0x00200040;
            break;
        }
        break;
    case 0x8000:
        switch (size) {
        case 0:
            dims = 0x00100008;
            break;
        case 0x40000000:
            dims = 0x00200008;
            break;
        case (s32)0x80000000:
            dims = 0x00200010;
            break;
        case (s32)0xC0000000:
            dims = 0x00400020;
            break;
        }
        break;
    }
    return dims;
}

#include "keys.h"

static void dma_load_sprite_tiles(const u32 *src, u16 tile, void *buf, u32 useCpu) {
    if (src != NULL) {
        u32 size = dma3_copy_or_decompress(src, buf);

        if (useCpu)
            CpuSet(buf, (void *)(OBJ_VRAM0 + tile * 32), ((size / 4) & 0x1FFFFF) | CPU_SET_32BIT);
        else
            DmaSet(0, buf, OBJ_VRAM0 + tile * 32, (size >> 2) | 0x94000000);
    }
}

static void copy_sprite_tiles_to_vram(u8 *dst, u8 *src, s32 shape, s32 size, s32 rows, s32 cols, s32 bpp) {
    u16 dim[2];
    u32 hw;
    s32 i, j, k;
    u8 *rowStart;
    register u8 *colStart asm("r8"); // pinned: the original swaps dst / colStart (r9 / r8)

    hw = oam_shape_size_dims(shape, size);
    dim[0] = hw >> 16;
    dim[1] = hw;
    dim[0] >>= 3;
    dim[1] >>= 3;
    dim[1] = Div(0x40, 2 - bpp) * dim[1];
    for (i = 0; i < rows; i++) {
        rowStart = src;
        for (j = 0; j < cols; j++) {
            colStart = src;
            for (k = 0; k < dim[0]; k++) {
                CpuSet(src, dst, (dim[1] >> 2) | CPU_SET_32BIT);
                src += dim[1] * cols;
                dst += dim[1];
            }
            src = colStart + dim[1];
        }
        src = rowStart + dim[0] * dim[1] * cols;
    }
}

static void decompress_and_load_sprite_tiles(const u32 *src, s32 shape, s32 size, s32 rows, s32 cols, s32 bpp, u16 tile,
                                             u32 unused, u8 *buf, u32 useCpu) {
    if (src != NULL) {
        u32 n = dma3_copy_or_decompress(src, buf);
        u8 *out = buf + n;

        copy_sprite_tiles_to_vram(out, buf, shape, size, rows, cols, bpp);
        if (useCpu)
            CpuSet(out, (void *)(OBJ_VRAM0 + tile * 32), ((n / 4) & 0x1FFFFF) | CPU_SET_32BIT);
        else
            DmaSet(0, out, OBJ_VRAM0 + tile * 32, (n >> 2) | 0x94000000);
    }
}

// Local struct (new): byte-wise view of struct SpriteDesc; the u8 bitfields are needed to match
// (the header's u32 bitfields change the code).
struct SpriteDesc8 {
    u8 bpp : 4;
    u8 shape : 2;
    u8 size : 2;
    u8 w : 4;
    u8 h : 4;
    u16 unused16; // struct SpriteDesc.unused16
};

// Local view of struct SpriteAnchor with the x / y / attribute bitfields.
struct SpriteAnchorFull {
    u8 filler0[2];
    s16 x;
    u16 y;
    s8 depth;
    u8 affineMode : 2;
    u8 objMode : 2;
};

u32 setup_oam_sprite_entries(struct OamData *oams, void *tiles, void *pal, const struct SpriteDesc *desc,
                             const struct SpriteAnchor *anchor, u8 palNum, u16 tile) {
    const struct SpriteDesc8 *desc8;
    u16 dims[2];
    u32 n;
    u8 i, j;

#define DESC ((const struct SpriteDesc8 *)desc)
#define oam ((struct OamFull *)oams)
#define ANCHOR ((const struct SpriteAnchorFull *)anchor)
    n = oam_shape_size_dims(DESC->shape << 14, DESC->size << 30);
    dims[0] = n >> 16;
    dims[1] = n;
    n = dims[0] * dims[1];
    if (DESC->bpp == 0)
        n >>= 1;
    n = n * DESC->w * DESC->h;
    // the copy (assigned here, not at the top) puts the hoisted desc word in the matching spill slot
    desc8 = DESC;
    decompress_and_load_sprite_tiles(tiles, desc8->shape << 14, DESC->size << 30, desc8->w, DESC->h, DESC->bpp, tile, n,
                                     gDecompressBuffer, 1);
#undef DESC
    if (pal != NULL)
        CpuSet(pal, (void *)(OBJ_PLTT + palNum * 32), 0x10);
    n = (dims[0] >> 3) * (dims[1] >> 3);
    for (i = 0; i < desc8->w; i++) {
        for (j = 0; j < desc8->h; j++) {
            oam->y = ANCHOR->y + dims[0] * i;
            oam->affineMode = ANCHOR->affineMode;
            oam->objMode = ANCHOR->objMode;
            oam->mosaic = 0;
            oam->bpp = desc8->bpp;
            oam->shape = desc8->shape;
            oam->x = ANCHOR->x + dims[1] * j;
            oam->matrixNum = 0;
            oam->hFlip = 0;
            oam->vFlip = 0;
            oam->size = desc8->size;
            oam->tileNum = tile;
            oam->priority = 0;
            oam->paletteNum = palNum;
            tile += n;
            oams++;
        }
    }
    return tile;
#undef oam
#undef ANCHOR
}

u32 init_sprite_object_entry(struct SpriteOamList *obj, struct OamData *oams, void *tiles, void *pal,
                             const struct SpriteDesc *desc, const struct SpriteAnchor *anchor, u8 pal_num, u16 tile) {
    obj->oams = oams;
    obj->anchor = anchor;
    obj->w = desc->w;
    obj->h = desc->h;
    obj->depth = anchor->depth;
    return setup_oam_sprite_entries(oams, tiles, pal, desc, anchor, pal_num, tile);
}

static void set_oam_sprite_tile_positions(struct SpriteOamList *obj, s16 y, s16 x, s16 depth) {
    u32 dims[2];
    u32 n;
    u16 i, j;
    struct OamBits *oam = (struct OamBits *)obj->oams;

    dims[0] = ((u8 *)oam)[1] >> 6;
    dims[1] = ((u8 *)oam)[3] >> 6;
    n = oam_shape_size_dims(dims[0] << 14, dims[1] << 30);
    dims[0] = n >> 16;
    dims[1] = n & 0xFFFF;
    do {
        obj->depth = depth;
    } while (0);
    for (i = 0; i < obj->w; i++) {
        for (j = 0; j < obj->h; j++) {
            oam->y = y;
            {
                s32 pos_x = x;
                oam->x = pos_x;
            }
            x += dims[1];
            oam++;
        }
        x -= obj->h * dims[1];
        y += dims[0];
    }
}

static void setup_sprite_from_oam_descriptor(const u32 *src, const struct SpriteDesc *desc, u16 tile, u32 useCpu) {
    u16 dims[2];
    u32 n;
    const struct SpriteDesc8 *desc8 = (const struct SpriteDesc8 *)desc;

    n = oam_shape_size_dims(desc8->shape << 14, desc8->size << 30);
    dims[0] = n >> 16;
    dims[1] = n;
    n = dims[0] * dims[1];
    if (desc8->bpp == 0)
        n >>= 1;
    n = n * desc8->w * desc8->h;
    decompress_and_load_sprite_tiles(src, desc8->shape << 14, desc8->size << 30, desc8->w, desc8->h, desc8->bpp, tile,
                                     n, gDecompressBuffer, useCpu);
}

static u16 binary_search_sorted_table(struct SortEntry *arr, u16 n, u16 key) {
    u16 lo, hi, mid = 0;
    s16 depth;

    if (n != 0) {
        lo = 0;
        hi = n - 1;
        mid = (lo + hi) >> 1;
        while (mid != lo && mid != hi) {
            depth = arr[mid].value2;
            if (depth == (s16)key)
                break;
            if (depth < (s16)key)
                lo = mid;
            if (depth > (s16)key)
                hi = mid;
            mid = (lo + hi) >> 1;
        }
        while (mid < n && (s16)arr[mid].value2 <= (s16)key)
            mid++;
    }
    return mid;
}

static struct OamFull *sorted_array_insert_shift(struct OamFull *arr, u16 n, u16 shift, s16 key) {
    struct OamFull *dst;
    s32 k;
    u16 count;

    count = n;
    n = count - 1;
    if (count != 0) {
        dst = &arr[n + shift];
        arr = &arr[n];
        k = key;
    loop:
        if ((s16)arr->affineParam > k) {
            do {
                *dst = *arr;
                if (n == 0)
                    arr--;
                else {
                    n--;
                    arr--;
                    dst--;
                    goto loop;
                }
            } while (0);
        }
        arr++;
    }
    return arr;
}

u16 copy_oam_entries_with_priority(struct SpriteOamList *list, struct OamData *dst, u16 slot, u16 end) {
    u16 i;

    for (i = 0; i < list->w * list->h && slot < end; i++, slot++) {
        *(struct OamData *)&((struct OamBits *)dst)[slot] = list->oams[i];
        ((struct OamBits *)dst)[slot].affineParam = list->depth;
        if (list->depth > 300)
            ((struct OamBits *)dst)[slot].priority = 3;
        else if (list->depth > 200)
            ((struct OamBits *)dst)[slot].priority = 2;
        else if (list->depth > 100)
            ((struct OamBits *)dst)[slot].priority = 1;
    }
    return slot;
}

// K&R: pal is a u8 here, but callers pass it sign-extended (see the prototype).
static u16 copy_sprite_oam_entries(list, dst, slot, pal, end, flip)
struct SpriteOamList *list;
struct OamFull *dst;
u16 slot;
u8 pal;
u16 end;
u8 flip;
{
    u16 i;
    u32 n = list->w * list->h;

    dst = sorted_array_insert_shift(dst, slot, n, list->depth);
    for (i = 0; i < n && slot < end; dst++, slot++, i++) {
        *(struct OamData *)dst = list->oams[i];
        dst->paletteNum += (s8)pal;
        dst->hFlip = flip & 1;
        dst->vFlip = (flip >> 1) % 2;
        dst->affineParam = list->depth;
        if (list->depth > 300)
            dst->priority = 3;
        else if (list->depth > 200)
            dst->priority = 2;
        else if (list->depth > 100)
            dst->priority = 1;
    }
    return slot;
}

// The same with the affine matrix number (flags & 7) and the flips (flags bits 3, 4).
static u16 copy_sprite_oam_entries_affine(list, dst, slot, pal, end, flags)
struct SpriteOamList *list;
struct OamFull *dst;
u16 slot;
u8 pal;
u16 end;
u32 flags;
{
    u16 i;
    u32 n = list->w * list->h;

    dst = sorted_array_insert_shift(dst, slot, n, list->depth);
    for (i = 0; i < n && slot < end; dst++, slot++, i++) {
        *(struct OamData *)dst = list->oams[i];
        dst->paletteNum += (s8)pal;
        dst->affineParam = list->depth;
        dst->matrixNum = flags;
        dst->hFlip = (flags >> 3) & 1;
        dst->vFlip = (flags >> 4) & 1;
        if (list->depth > 300)
            dst->priority = 3;
        else if (list->depth > 200)
            dst->priority = 2;
        else if (list->depth > 100)
            dst->priority = 1;
    }
    return slot;
}

// A batch is a list of sprite objects copied to OAM together.
static void oam_batch_init(struct SpriteOamBatch *batch, struct SpriteOamList *PTR32 *buf) {
    batch->lists = buf;
    batch->count = 0;
}

static void oam_batch_add(struct SpriteOamBatch *batch, struct SpriteOamList *list, u16 depth) {
    list->depth = depth;
    batch->lists[batch->count] = list;
    batch->count++;
}

u16 batch_copy_oam_entries(struct SpriteOamBatch *batch, struct OamData *dst, u16 end) {
    u16 n = 0;
    u16 count = batch->count;
    u16 i;

    for (i = 0; i < count; i++) {
        n += copy_oam_entries_with_priority(batch->lists[i], dst, n, end);
        if (n >= end)
            break;
    }
    return n;
}

// Like batch_copy_oam_entries, sorting the lists by depth first.
static u16 batch_copy_oam_entries_sorted(struct SpriteOamBatch *batch, struct OamData *dst, u16 end) {
    u16 count = batch->count;
    u16 n = 0;
    u16 i, j;

    for (i = 0; i < count; i++) {
        for (j = i + 1; j < count; j++) {
            struct SpriteOamList *first = batch->lists[i];
            struct SpriteOamList *second = batch->lists[j];
            if (first->depth > second->depth) {
                batch->lists[i] = second;
                batch->lists[j] = first;
            }
        }
        n += copy_oam_entries_with_priority(batch->lists[i], dst, n, end);
        if (n >= end)
            break;
    }
    return n;
}

struct DepthEntry {
    u32 value; // carried along by the sort
    s16 value2;
    s16 depth;
};

// Sorts arr[lo..n) by depth (exchange sort).
static void sort_depth_entries(struct DepthEntry *arr, u16 lo, u16 n) {
    s32 i, j;
    struct DepthEntry *cur, *other;

    if (n > lo) {
        cur = &arr[lo];
        for (i = lo; i < n - 1; cur++, i++) {
            other = cur;
            for (j = i; j < n; other++, j++) {
                if (cur->depth > other->depth) {
                    struct DepthEntry swap = *cur;
                    *cur = *other;
                    *other = swap;
                }
            }
        }
    }
}

void copy_oam_affine_params(struct OamData *oam, u16 *affine) {
    s32 i;

    for (i = 31; i >= 0; i--) {
        oam->affineParam = *affine;
        affine++;
        oam++;
        oam->affineParam = *affine;
        affine++;
        oam++;
        oam->affineParam = *affine;
        affine++;
        oam++;
        oam->affineParam = *affine;
        affine++;
        oam++;
    }
}

// True if a sprite at (x, y) can be visible (y in -63..159, x in -31..239).
static u32 sprite_pos_on_screen(s32 y, s32 x) {
    u32 ret = 0;

    if (y > -0x40 && x > -0x20 && y <= 0x9F && x <= 0xEF)
        ret = 1;
    return ret;
}

static u16 copy_sprite_oam_with_vflip(void *list, void *dst, u16 slot, u32 unused, s8 pal, u8 flip) {
    return copy_sprite_oam_entries(list, dst, slot, pal, 0x80, flip);
}

// Repositions a sprite object's OAM tiles: mode 0 absolute, 1 relative to its current position, 2 relative to
// its anchor.
void move_sprite_object(struct SpriteOamList *obj, s16 y, s16 x, s32 mode) {
    if (mode != 0) {
        if (mode == 1) {
            y += ((struct OamBits *)obj->oams)->y;
            x += ((struct OamBits *)obj->oams)->x;
        } else {
            y += (s16)obj->anchor->offsetY;
            x += (s16)obj->anchor->offsetX;
        }
    }
    set_oam_sprite_tile_positions(obj, y, x, obj->depth);
}

static u16 render_sprite_if_visible(struct SpriteOamList *list, void *dst, u16 slot, s16 y, s16 x, u16 depth, u8 pal,
                                    u8 flip) {
    u16 n = slot;

    if (sprite_pos_on_screen(y, x)) {
        set_oam_sprite_tile_positions(list, y, x, depth);
        n = copy_sprite_oam_entries(list, dst, slot, (s8)pal, 0x80, flip);
    }
    return n;
}

// The same plus a scale / flip affine matrix (pa = +-scale, pb = pc = 0, pd = scale) at affine[k * 4].
static u16 render_sprite_if_visible_scaled(struct SpriteOamList *list, void *dst, u16 slot, s16 y, s16 x, u16 depth,
                                           u8 pal, u8 neg, u16 scale, u16 *affine, u32 k) {
    u16 n = slot;

    if (sprite_pos_on_screen(y, x)) {
        set_oam_sprite_tile_positions(list, y, x, depth);
        n = copy_sprite_oam_entries_affine(list, dst, slot, (s8)pal, 0x80, k);
        if (affine != NULL) {
            k *= 4;
            if (neg)
                affine[k] = -scale;
            else
                affine[k] = scale;
            k++;
            affine[k] = 0;
            k++;
            affine[k] = 0;
            k++;
            affine[k] = scale;
        }
    }
    return n;
}

// The same plus a rotation matrix (ObjAffineSet, scale 0x100, rotation -angle).
u16 render_sprite_if_visible_rotated(struct SpriteOamList *list, void *dst, u16 slot, s16 y, s16 x, u16 depth, u8 pal,
                                     u16 angle, u16 *affine, u32 k) {
    struct ObjAffineDstData affine_dst;
    u16 n = slot;

    if (sprite_pos_on_screen(y, x)) {
        set_oam_sprite_tile_positions(list, y, x, depth);
        n = copy_sprite_oam_entries_affine(list, dst, slot, (s8)pal, 0x80, k);
        if (affine != NULL) {
            struct ObjAffineSrcData src = {0x100, 0x100, 0x10000 - angle};

            affine_dst = gAffineIdentityRotated;
            ObjAffineSet(&src, &affine_dst, 1, 2);
            k *= 4;
            affine[k] = affine_dst.pa;
            k++;
            affine[k] = affine_dst.pb;
            k++;
            affine[k] = affine_dst.pc;
            k++;
            affine[k] = affine_dst.pd;
        }
    }
    return n;
}

// guess: unused; clears the two bytes after affineIdx, whose use is unknown
static void sprite_work_clear_spare(struct SpriteWork *work) {
    work->spare1096 = 0;
    work->spare1097 = 0;
}

u16 init_oam_sprite_entry(struct OamFull *oam, struct SpriteNodeDesc *desc, u8 pal, u16 tile) {
    u16 dims[2];
    u16 n;

    oam->y = 0;
    oam->affineMode = desc->affineMode;
    oam->objMode = desc->objMode;
    oam->mosaic = 0;
    oam->bpp = desc->bpp;
    oam->shape = 0;
    oam->x = 0;
    oam->matrixNum = 0;
    oam->hFlip = desc->hFlip;
    oam->vFlip = desc->vFlip;
    oam->size = 0;
    oam->tileNum = tile;
    oam->priority = 2;
    oam->paletteNum = pal + desc->paletteNum;
    oam->affineParam = 0;
    dims[0] = desc->width;
    if (desc->wDiv > 1)
        dims[0] = Div(dims[0], desc->wDiv);
    dims[1] = desc->height;
    if (desc->hDiv > 1)
        dims[1] = Div(dims[1], desc->hDiv);
    set_oam_sprite_shape_size((u8 *)oam, dims[0], dims[1]);
    n = (dims[0] >> 3) * (dims[1] >> 3);
    if (desc->bpp)
        n *= 2;
    return n;
}

#if EXP_NAVI_SPRITES
// Bots do Medarot Navi (tools/decomp_navi.py; Toolkit: inject/src/navi_molds.c). A peca do Navi marca a entrada com
// `navi`: o no usa o registro do Navi (pivo, juntas, tamanho, lista de imagens) no mesmo ID do Medabots, e o movimento
// do Medabots continua servindo. Nos sem entrada voltam a tabela do Medabots.
static const struct SpriteTileRef *navi_entry(const struct SpriteTileRef *list, u32 node) {
    if (list != NULL)
        for (; list->node; list++)
            if (list->node == (node & 0xFF))
                return list;
    return NULL;
}

// Lado 1: o jogo desenha cada braco com a geometria do no espelhado (gMirroredPartNodeNavi) e troca as imagens dos
// bracos para compensar. Peca do Navi com arte propria do lado 1 (alt) nao troca a imagem, e a arte de um braco caia
// na junta do outro (Solid Cottage, Gemini, Discratch: pedacos soltos longe do corpo). Esses bots viram espelho de
// verdade: cada no no proprio lugar, refletido, com a arte do lado 0 nos bracos e sem a troca de imagens. Vale para a
// lista inteira que vai ser desenhada (carregar e desenhar usam o mesmo criterio).
//
// 30/11/2026: o espelho de verdade punha o braco direito no lugar do esquerdo (quebrar o braco R da Lady Outer no
// lado 1 sumia a peca do lado L). O proprio Navi (OAM da Lady Outer inimiga no Navi Kabuto) desenha a peca com alt
// na junta e na profundidade do no espelhado, com a imagem e o pivo do proprio molde e SEM espelhar a arte (navi_unflip);
// o espelho de verdade fica so para os moldes proprios.
static u32 navi_true_mirror(const struct SpriteTileRef *list) {
#if EXP_CUSTOM_MOLDS
    if (list != NULL)
        for (; list->node; list++)
            // molde proprio num no trocado (bracos): a geometria e so deste bot, entao espelho de verdade
            if (list->custom && gMirroredPartNodeNavi[list->node] != list->node)
                return 1;
#else
    (void)list;
#endif
    return 0;
}

// Lado 1, peca do Navi com arte propria do lado (alt) num no trocado: o registro do proprio no (tamanho, pivo), para
// desenhar sem espelhar na junta do no espelhado. NULL nos outros casos.
static const struct SpriteNodeDesc *navi_unflip(const struct SpriteTileRef *list, u32 node) {
    const struct SpriteTileRef *e = navi_entry(list, node);

    if (e != NULL && e->navi && e->alt && gMirroredPartNodeNavi[node] != node)
        return ((const struct SpriteNodeDesc *PTR32 const *)gNaviSpriteNodeDescs)[node];
    return NULL;
}

static u32 navi_true_mirror4(const struct SpriteTileRef *a, const struct SpriteTileRef *b, const struct SpriteTileRef *c,
                             const struct SpriteTileRef *d) {
    return navi_true_mirror(a) || navi_true_mirror(b) || navi_true_mirror(c) || navi_true_mirror(d);
}

static struct SpriteNodeDesc *PTR32 *navi_nodes(struct SpriteNodeDesc *PTR32 *nodes, const struct SpriteTileRef *list, u32 node) {
    const struct SpriteTileRef *e = navi_entry(list, node);

    if (e != NULL && e->navi)
        return (struct SpriteNodeDesc *PTR32 *)gNaviSpriteNodeDescs;
    if (nodes == (struct SpriteNodeDesc *PTR32 *)gNaviSpriteNodeDescs)
        return (struct SpriteNodeDesc *PTR32 *)gMedabotSpriteNodeDescs;
    return nodes;
}

#if EXP_CUSTOM_MOLDS
// Moldes proprios (data/anim/molds.json "custom"): a entrada marca `custom` (1..127) e o no desenha com esse registro
// (imagens, pivo, junta, tamanho, profundidade) so neste bot; a arvore (filho/irmao) e o movimento seguem os do no.
static struct SpriteNodeDesc *custom_desc(const struct SpriteTileRef *list, u32 node) {
    const struct SpriteTileRef *e = navi_entry(list, node);

    if (e != NULL && e->custom)
        return (struct SpriteNodeDesc *)gCustomSpriteNodeDescs[e->custom];
    return NULL;
}
#endif

// px que o bot inteiro sobe (pernas do Navi na linha do chao do Medabots)
static s32 navi_lift(const struct SpriteTileRef *list) {
    if (list != NULL)
        for (; list->node; list++)
            if (list->navi && list->lift)
                return (s8)list->lift;
    return 0;
}
#endif

// Loads the OBJ tiles of a sprite tree (and the palette of the list's first node) into VRAM via gDecompressBuffer +
// 0x800.
#ifdef PORTABLE
const u16 *port_mods_palette(u32 bot_id);
const u8 *port_mods_art(u32 part_id, u32 node, u32 *size);
u16 port_mods_pivot(u32 part_id, u32 node);
struct PortModRig;
struct PortRigDraw { // platform/pc/port_mods.h
    s16 joint_right, joint_down, depth, pivot_right, pivot_down, w, h;
    int unflip;
};
const struct PortModRig *port_mods_rig(u32 part_id);
const u16 *port_rig_palette(const struct PortModRig *r, u32 node);
u32 port_rig_load(const struct PortModRig *r, u32 node, u32 side2, u32 tile);
int port_rig_piece(u32 ref, u32 from, u32 flip, struct PortRigDraw *o);
void port_rig_begin(void);
void port_rig_hold(u32 node, u32 parent, int leg, const struct PortRigDraw *o, int flip, s32 *x, s32 *y);
void port_rig_touch(u32 node, u32 parent, u32 ref, const struct PortRigDraw *o, int flip, int mirrored, const s16 turn[4],
                    s32 *x, s32 *y);
void port_rig_drawn(u32 node, u32 parent, u32 ref, const struct PortRigDraw *o, int mirrored, s32 x, s32 y, const s16 m[4]);
static u32 sPortParent; // the node the one being drawn hangs from (render_sprite_node_body)
static u32 sPortLayer;  // ... and its part's layer (3 head, 4-5 arms, 6 legs)
static s32 sPortRootX, sPortRootY; // the bot's root, 8.8, and its angle
static s16 sPortRootAngle;
static u32 sPortHip; // the first piece of its legs
static const u16 *PTR32 sPortPartPal; // set by load_part_tree while a mod bot's part loads
static s32 sPortPartId = -1;    // the part loading (load_part_tree): a mod bot's own pictures (port_mod_art.c)

// The node's pictures into OBJ VRAM at tile: a mod bot's own (port_mods_art) or the mold's frame. Returns the bytes.
static s32 port_part_tiles(s32 id, u32 node, const u32 *frame, u16 tile) {
    u32 own_size;
    const u8 *own = id >= 0 ? port_mods_art(id, node, &own_size) : NULL;
    s32 size;

    if (own != NULL) {
        CpuCopy16(own, (void *)(OBJ_VRAM0 + tile * 32), own_size);
        return own_size;
    }
    size = dma3_copy_or_decompress(frame, (void *)0x02030800);
    if (size != 0)
        CpuCopy16((void *)0x02030800, (void *)(OBJ_VRAM0 + tile * 32), size);
    return size;
}
#endif
u32 load_sprite_tree_recursive(struct SpriteNodeDesc *PTR32 *nodes, struct SpriteTileRef *list, u8 node, u8 pal,
                               struct SpriteNodeOam *oams, u16 *tile, u32 alt) {
    u32 total = 0;
    s32 key = node; // compared as (u8)key
#if EXP_NAVI_SPRITES
    struct SpriteNodeDesc *desc = (nodes = navi_nodes(nodes, list, node))[node];
#else
    struct SpriteNodeDesc *desc = nodes[node];
#endif
#if NUM_MEDABOTS > 120
    u16 frame = 0; // seletor de 8 bits: ate 256 imagens por molde (bots novos usam as vagas 128-255)
#else
    u8 frame = 0;
#endif
    u32 affine = 0;
    u32 size = 0;
    struct SpriteNodeOam *obj;
    s32 i;
#if EXP_CUSTOM_MOLDS
    struct SpriteNodeDesc *own = custom_desc(list, node);

    if (own != NULL)
        desc = own;
#endif

    if (list != NULL) {
        for (i = 0; list[i].node != 0; i++) {
            struct SpriteTileRef ref = list[i];

            if ((u8)key == ref.node) {
                frame = (ref.frame + (alt & ref.alt)) << 1;
                if (gGameWork.noAffineSprites)
                    affine = 0;
                else
                    affine = ref.affine;
                size = 1;
                if (i == 0 && desc->frames[frame + 1] != NULL) {
                    size = 0x20;
#ifdef PORTABLE
                    if (sPortPartPal != NULL) { // a mod bot's own colours (platform/pc/port_mod_pal.c)
                        CpuSet(sPortPartPal, (void *)(OBJ_PLTT + (desc->paletteNum + pal) * 32), 0x10);
                        CpuSet(sPortPartPal, (u8 *)0x02030400 + (desc->paletteNum + pal) * 32, 0x10);
                    } else
#endif
                    {
                        CpuSet(desc->frames[frame + 1], (void *)(OBJ_PLTT + (desc->paletteNum + pal) * 32), 0x10);
                        CpuSet(desc->frames[frame + 1], (u8 *)0x02030400 + (desc->paletteNum + pal) * 32, 0x10);
                    }
                }
                break;
            }
        }
    } else {
        size = 1;
    }
#ifdef PORTABLE
    if (size != 0 && sPortPartId >= 0 && port_mods_rig(sPortPartId) != NULL) { // a mod bot with a skeleton of its own
        obj = &oams[node];
        obj->unusedE = port_rig_load(port_mods_rig(sPortPartId), node, alt, *tile);
        *tile += init_oam_sprite_entry(&obj->oam, desc, pal, *tile);
        obj->oam.affineMode = affine;
        obj->oam.bpp = 0;
        total += size;
    } else
#endif
    if (size != 0 && desc->frames[frame] != NULL) {
#ifdef PORTABLE
        size = port_part_tiles(sPortPartId, node, desc->frames[frame], *tile);
#else
        size = dma3_copy_or_decompress(desc->frames[frame], (void *)0x02030800);
        if (size != 0)
            CpuCopy16((void *)0x02030800, (void *)(OBJ_VRAM0 + *tile * 32), size);
#endif
        obj = &oams[node];
#ifdef PORTABLE
        obj->unusedE = sPortPartId + 1;
#endif
        *tile += init_oam_sprite_entry(&obj->oam, desc, pal, *tile);
        if (gGameWork.noAffineSprites)
            obj->oam.affineMode = 0;
        else
            obj->oam.affineMode = affine;
        total += size;
    }
    if (nodes[node]->child != 0)
        total += load_sprite_tree_recursive(nodes, list, nodes[node]->child, pal, oams, tile, alt);
    if (nodes[node]->sibling != 0)
        total += load_sprite_tree_recursive(nodes, list, nodes[node]->sibling, pal, oams, tile, alt);
    return total;
}

#ifdef PORTABLE
// A bot part's sprite tree, with the colours of the mod bot it belongs to (if any) in place of the part's.
static u32 load_part_tree(u32 id, struct SpriteNodeDesc *PTR32 *nodes, struct SpriteTileRef *list, u8 node, u8 pal,
                          struct SpriteNodeOam *oams, u16 *tile, u32 alt) {
    u32 n;
    sPortPartPal = port_mods_rig(id) != NULL ? port_rig_palette(port_mods_rig(id), node) : port_mods_palette(id);
    sPortPartId = (s32)id;
    n = load_sprite_tree_recursive(nodes, list, node, pal, oams, tile, alt);
    sPortPartPal = NULL;
    sPortPartId = -1;
    return n;
}
#define LOAD_PART(id, ...) load_part_tree(id, __VA_ARGS__)
#else
#define LOAD_PART(id, ...) load_sprite_tree_recursive(__VA_ARGS__)
#endif

// id: the part whose list this is (a mod bot's own pictures, port_mods_art)
static void load_sprite_tiles_by_table(u32 id, struct SpriteNodeDesc *PTR32 *nodes, struct SpriteNodeOam *oams,
                                       struct SpriteTileRef *list, u8 node, u8 k) {
#ifdef PORTABLE
    if (port_mods_rig(id) != NULL) // each arm keeps its own picture
        return;
#endif
#if EXP_NAVI_SPRITES
    // lado 1: os bracos trocam as imagens peca a peca; com tamanhos diferentes (braco 64x64 de uma peca do Navi contra
    // um do Medabots) ou peca do Navi com arte propria do lado 1 (alt), cada braco fica com a sua imagem
    struct SpriteNodeDesc *PTR32 const *core = (struct SpriteNodeDesc *PTR32 const *)gMedabotSpriteNodeDescs;
    const struct SpriteTileRef *e = navi_entry(list, node);
    struct SpriteNodeDesc *desc;

    if ((e != NULL && e->navi && e->alt) || core[node]->width != core[k]->width ||
        core[node]->height != core[k]->height)
        return;
#if EXP_CUSTOM_MOLDS
    if (e != NULL && e->custom)   // molde proprio: espelho de verdade, sem troca de imagens
        return;
#endif
    desc = navi_nodes(nodes, list, node)[node];
#else
    struct SpriteNodeDesc *desc = nodes[node];
#endif

    if (list != NULL) {
        while (list->node) {
            if (node == list->node) {
#ifdef PORTABLE
                port_part_tiles((s32)id, node, desc->frames[list->frame * 2], oams[k].oam.tileNum);
#else
                s32 size = dma3_copy_or_decompress(desc->frames[list->frame * 2], (void *)0x02030800);
                if (size != 0)
                    CpuCopy16((void *)0x02030800, (void *)(OBJ_VRAM0 + oams[k].oam.tileNum * 32), size);
#endif
                return;
            }
            list++;
        }
    }
}

// guess: builds a Medabot sprite (4 part trees, tile base 0x160) into work and copies its OAM / affine out;
// like setup_medabot_part_sprites without the per-side layer state
u8 build_medabot_sprite(struct SpriteWork *work, u16 *affine, u32 side, struct OamData *oam, u16 tile, u8 *parts,
                        u8 pal, u8 x, u8 y, u32 alt) {
    struct SpriteTileRef buf[32];
    struct SpriteNodeOam oams[130];
    struct SpriteTreePadded obj;
    vu32 fill;
    u32 zero;
    u32 head, right_arm, left_arm, legs;
    u16 base;
    s32 k;
    s16 depth;
    struct SpriteTileRef *dst;
    struct SpriteTileRef *src;
    struct SpriteTileRef *pa, *pb, *pc, *pd;
#if EXP_NAVI_SPRITES
    u32 own; // navi_true_mirror4: bracos em espelho de verdade no lado 1
#endif

    depth = 0x32;
    zero = 0;
    head = parts[0];
    right_arm = parts[1];
    left_arm = parts[2];
    legs = parts[3];
    custom_memset(buf, 0, sizeof(buf));
    custom_memset(oams, 0, sizeof(oams));
    custom_memset(&obj, 0, sizeof(obj));
    fill = zero;
    CpuFastSet((void *)&fill, work, 0x01000426);
    gSpriteWork = work;
    init_sprite_tree(&obj.o, (u8 *)work, (struct SpriteNodeDesc *PTR32 *)gMedabotSpriteNodeDescs, oams);
    gSpriteWork->oamCount = zero;
    gSpriteWork->affineIdx = side;
    gSpriteWork->spare1097 = zero;
    base = 0x160;
    gHeadPartLayer = gHeadPartLayerTemplate;
    gLeftArmPartLayer = gLeftArmPartLayerTemplate;
    gRightArmPartLayer = gRightArmPartLayerTemplate;
    gLegPartLayer = gLegPartLayerTemplate;
    pa = gHeadPartSpriteNodes[head];
    gHeadPartLayer.root_node = pa->node;
    pb = gRightArmPartSpriteNodes[right_arm];
    gRightArmPartLayer.root_node = pb->node;
    pc = gLeftArmPartSpriteNodes[left_arm];
    gLeftArmPartLayer.root_node = pc->node;
    pd = gLegPartSpriteNodes[legs];
    gLegPartLayer.root_node = pd->node;
    tile = base + 0x140;
    LOAD_PART(head, obj.o.nodes, pa, pa->node, pal, obj.o.oams, &tile, alt);
#if EXP_NAVI_SPRITES
    own = navi_true_mirror4(pa, pb, pc, pd);
    tile = base + 0x1A0;
    LOAD_PART(right_arm, obj.o.nodes, pb, pb->node, pal, obj.o.oams, &tile, own ? 0 : alt);
    tile = base + 0x1E0;
    LOAD_PART(left_arm, obj.o.nodes, pc, pc->node, pal, obj.o.oams, &tile, own ? 0 : alt);
#else
    tile = base + 0x1A0;
    LOAD_PART(right_arm, obj.o.nodes, pb, pb->node, pal, obj.o.oams, &tile, alt);
    tile = base + 0x1E0;
    LOAD_PART(left_arm, obj.o.nodes, pc, pc->node, pal, obj.o.oams, &tile, alt);
#endif
    tile = base + 0x220;
    LOAD_PART(legs, obj.o.nodes, pd, pd->node, pal, obj.o.oams, &tile, alt);
    if (alt != 0) {
#if EXP_NAVI_SPRITES
        if (!own)
#endif
        for (k = 0; gRightArmPartSpriteNodes[right_arm][k].node; k++) {
            if (!gRightArmPartSpriteNodes[right_arm][k].alt)
                load_sprite_tiles_by_table(right_arm, obj.o.nodes, obj.o.oams, gLeftArmPartSpriteNodes[right_arm],
                                           gLeftArmPartSpriteNodes[right_arm][k].node,
                                           gRightArmPartSpriteNodes[right_arm][k].node);
        }
#if EXP_NAVI_SPRITES
        if (!own)
#endif
        for (k = 0; gLeftArmPartSpriteNodes[left_arm][k].node; k++) {
            if (!gLeftArmPartSpriteNodes[left_arm][k].alt)
                load_sprite_tiles_by_table(left_arm, obj.o.nodes, obj.o.oams, gRightArmPartSpriteNodes[left_arm],
                                           gRightArmPartSpriteNodes[left_arm][k].node,
                                           gLeftArmPartSpriteNodes[left_arm][k].node);
        }
        part_layers_toggle_mirror(head, right_arm, left_arm, legs);
    }
    dst = buf;
    if (gHeadPartLayer.root_node)
        for (src = gHeadPartSpriteNodes[head]; src->node;)
            *dst++ = *src++;
    if (gRightArmPartLayer.root_node)
        for (src = gRightArmPartSpriteNodes[right_arm]; src->node;)
            *dst++ = *src++;
    if (gLeftArmPartLayer.root_node)
        for (src = gLeftArmPartSpriteNodes[left_arm]; src->node;)
            *dst++ = *src++;
    if (gLegPartLayer.root_node)
        for (src = gLegPartSpriteNodes[legs]; src->node;)
            *dst++ = *src++;
    render_sprite_node_recursive(&obj.o, buf, 1, x << 8, y << 8, depth, 0, alt);
    CpuSet(((struct SpriteWork *)obj.o.spriteWork)->oamBuf, oam, gSpriteWork->oamCount << 2);
    CpuSet(((struct SpriteWork *)obj.o.spriteWork)->affineBuf, affine, 0x80);
    return gSpriteWork->oamCount;
}

#ifdef PORTABLE
// (right, down) px of a piece turned by angle, added to a place on the screen: what the engine does with a joint.
static void port_step(s16 angle, u8 flip, s32 right, s32 down, s32 *x, s32 *y) {
    struct ObjAffineSrcData src = {0x100, 0x100, -angle};
    struct ObjAffineDstData m;

    ObjAffineSet(&src, &m, 1, 2);
    *y += m.pb * right + m.pd * down;
    if (flip)
        *x -= m.pa * right + m.pc * down;
    else
        *x += m.pa * right + m.pc * down;
}

// Is the node one of the Navi's pieces?
static u32 port_navi_piece(const struct SpriteTileRef *list, u32 node) {
#if EXP_NAVI_SPRITES
    const struct SpriteTileRef *e = navi_entry(list, node);
    return e != NULL && e->navi;
#else
    return 0;
#endif
}

// The body of a rig's or a Navi's bot turns on its hip: the poses also push it aside, for the waists of the game's own
// bots. The hip is drawn after it, so its place comes from the root. angle: the body's. On other legs: the pose's place.
static void port_rig_waist(struct SpriteTree *obj, struct SpriteTileRef *list, const struct PortRigDraw *body, s16 angle,
                           u8 flip, s32 *x, s32 *y) {
    struct SpriteNodeDesc *PTR32 *nodes = obj->nodes;
    u32 hip = sPortHip;
    u32 from;
    struct PortRigDraw rig;
    s32 i;

    for (i = 0; list != NULL && list[i].node != 0 && list[i].node != hip; i++)
        ;
    if (hip == 0 || list == NULL || list[i].node == 0 ||
        !(obj->oams[hip].unusedE & 0x8000 || port_navi_piece(list, hip)))
        return;
#if EXP_NAVI_SPRITES
    from = flip ? gMirroredPartNodeNavi[hip] : hip;
    nodes = navi_nodes(nodes, list, hip);
#else
    from = flip ? gMirroredPartNode[hip] : hip;
#endif
    rig.joint_right = nodes[from]->jointY;
    rig.joint_down = nodes[from]->jointX;
    rig.depth = 0;
    rig.pivot_right = rig.pivot_down = 0;
    if (obj->oams[hip].unusedE & 0x8000 && (!port_rig_piece(obj->oams[hip].unusedE, from, flip, &rig) || rig.w == 0))
        return;
    *x = sPortRootX;
    *y = sPortRootY;
    port_step(sPortRootAngle, flip, rig.joint_right + (obj->oams[from].offsetY >> 8),
              rig.joint_down + (obj->oams[from].offsetX >> 8), x, y);
    port_step(angle, flip, body->joint_right - rig.joint_right, body->joint_down - rig.joint_down, x, y);
}
#endif

#if EXP_NAVI_SPRITES
static void render_sprite_node_body(struct SpriteTree *obj, struct SpriteTileRef *list, u8 node, s32 y, s32 x,
                                    s16 depth, s16 angle, u8 flip);

// Escolhe a tabela de moldes do no (no lado 1, a do no espelhado, cuja imagem e geometria sao as desenhadas ali) e,
// na raiz (no 1), sobe o bot do Navi ate a linha do chao; os filhos passam de novo por aqui.
void render_sprite_node_recursive(struct SpriteTree *obj, struct SpriteTileRef *list, u8 node, s32 y, s32 x, s16 depth,
                                  s16 angle, u8 flip) {
    struct SpriteNodeDesc *PTR32 *saved = obj->nodes;
    u32 drawn = node;

    if (node == 1)
        y -= navi_lift(list) << 8;
    // A tabela vem do proprio no (a peca dele e a que carregou a imagem). Pelo no espelhado, um braco do Navi com o
    // outro braco do Medabots (quebrado = Tinpet) pegava a geometria do Medabots e ia parar longe do corpo no lado 1.
    if (flip && navi_entry(list, node) == NULL && navi_entry(list, gMirroredPartNodeNavi[node]) != NULL &&
        !navi_true_mirror(list))
        drawn = gMirroredPartNodeNavi[node];
    obj->nodes = navi_nodes(saved, list, drawn);
    render_sprite_node_body(obj, list, node, y, x, depth, angle, flip);
    obj->nodes = saved;
}

static void render_sprite_node_body(struct SpriteTree *obj, struct SpriteTileRef *list, u8 node, s32 y, s32 x,
                                    s16 depth, s16 angle, u8 flip) {
#else
void render_sprite_node_recursive(struct SpriteTree *obj, struct SpriteTileRef *list, u8 node, s32 y, s32 x, s16 depth,
                                  s16 angle, u8 flip) {
#endif
    s32 oy = y;
    s32 ox = x;
    s16 rot;
    s16 z;
    struct SpriteNodeDesc *desc = obj->nodes[node];
    struct SpriteNodeOam *oam = &obj->oams[node];
    struct ObjAffineDstData affine_dst = gAffineIdentity;
    struct ObjAffineSrcData src = {0x100, 0x100, -angle};
    s32 offx, offy;
    s32 dx, dy;
    u32 vis;
    u32 found;
    s32 i;
    struct OamFull *entry;
#ifdef PORTABLE
    s32 jh = 0, jv = 0; // a mod bot's own turning point (port_mods_pivot), px right and down: the joint's
    s32 ph, pv;         // ... and the picture's
    u32 turned = node;  // the node whose joint is drawn (the other side: the mirrored one)
    struct PortRigDraw rig;     // a mod bot with a skeleton of its own (platform/pc/port_mod_rig.c)
    struct SpriteNodeDesc picture;
    u32 rigged = 0;
    u32 held = 0; // a rig's or a Navi's piece: it does not leave the one it hangs from
    u32 parent = node == 1 ? 0 : sPortParent;
    s16 turn[4] = {0x100, 0, 0, 0x100};

    if (node == 1) {
        port_rig_begin();
        sPortHip = obj->nodes[6] != NULL ? obj->nodes[6]->child : 0;
    }
    if (node >= 3 && node <= 6)
        sPortLayer = node;
#endif
#if EXP_NAVI_SPRITES
    const struct SpriteNodeDesc *shape; // tamanho e pivo da imagem
    u32 dflip = flip;                   // a imagem sai espelhada (navi_unflip: nao)
#else
#define shape desc
#define dflip flip
#endif

    if (flip) {
#if EXP_NAVI_SPRITES
        u8 mirror_node = navi_true_mirror(list) ? node : gMirroredPartNodeNavi[node];
#else
        u8 mirror_node = gMirroredPartNode[node];
#endif
        desc = obj->nodes[mirror_node];
#ifdef PORTABLE
        turned = mirror_node;
#endif
#if EXP_CUSTOM_MOLDS
        if (custom_desc(list, mirror_node) != NULL)
            desc = custom_desc(list, mirror_node);
#endif
        rot = obj->oams[mirror_node].rotation;
        offx = obj->oams[mirror_node].offsetX;
        offy = obj->oams[mirror_node].offsetY;
    } else {
#if EXP_CUSTOM_MOLDS
        if (custom_desc(list, node) != NULL)
            desc = custom_desc(list, node);
#endif
        rot = oam->rotation;
        offx = oam->offsetX;
        offy = oam->offsetY;
    }
#if EXP_NAVI_SPRITES
    shape = desc;
    if (flip && navi_unflip(list, node) != NULL) {
        shape = navi_unflip(list, node);
        dflip = 0;
    }
#endif
#ifdef PORTABLE
    for (i = 0; list != NULL && list[i].node != 0 && list[i].node != node; i++)
        ;
    if (oam->unusedE & 0x8000 && list != NULL && list[i].node != 0) {
        u32 from = turned == node || node == 15 || node == 18 ? node : turned; // a forearm hangs from its own arm
        if (from != turned)
            desc = obj->nodes[from];
        rig.joint_right = desc->jointY;
        rig.joint_down = desc->jointX;
        rig.depth = desc->depthOffset;
        rig.pivot_right = obj->nodes[node]->pivotY;
        rig.pivot_down = obj->nodes[node]->pivotX;
        rigged = port_rig_piece(oam->unusedE, from, flip, &rig);
    }
    if (oam->unusedE && !(oam->unusedE & 0x8000)) {
        u16 at = port_mods_pivot(oam->unusedE - 1, turned);
        jh = (s8)at;
        jv = (s8)(at >> 8);
    }
    ph = jh;
    pv = jv;
#if EXP_NAVI_SPRITES
    // A piece with a picture of its own for the other side (alt) has it drawn for the other arm's joint; a mod bot's
    // is the same picture on both sides: it hangs from that joint by its own turning point.
    if (turned != node && oam->unusedE && !(oam->unusedE & 0x8000)) {
        const struct SpriteTileRef *e = navi_entry(list, node);
        u32 size;
        if (e != NULL && e->alt && !e->navi && port_mods_art(oam->unusedE - 1, node, &size) != NULL) {
            u16 at = port_mods_pivot(oam->unusedE - 1, node);
            shape = obj->nodes[node];
            ph = (s8)at;
            pv = (s8)(at >> 8);
        }
    }
#endif
#endif
    z = depth + desc->depthOffset;
    if (z < 0)
        z = 0;
    dx = desc->jointX + (offx >> 8);
    dy = desc->jointY + (offy >> 8);
#ifdef PORTABLE
    dx += jv;
    dy += jh;
    if (rigged) {
        dx = rig.joint_down + (offx >> 8);
        dy = rig.joint_right + (offy >> 8);
        z = depth + rig.depth < 0 ? 0 : depth + rig.depth;
        picture = *desc;
        picture.width = rig.h;
        picture.height = rig.w;
        picture.pivotX = rig.pivot_down;
        picture.pivotY = rig.pivot_right;
        shape = &picture;
        dflip = flip && !rig.unflip;
        held = 1;
    } else if (port_navi_piece(list, node)) {
        rig.joint_right = desc->jointY + jh;
        rig.joint_down = desc->jointX + jv;
        held = 1;
    }
#endif
    ObjAffineSet(&src, &affine_dst, 1, 2);
    if (flip)
        src.rotation = -src.rotation;
    y += affine_dst.pb * dy + affine_dst.pd * dx;
    if (flip)
        x -= affine_dst.pa * dy + affine_dst.pc * dx;
    else
        x += affine_dst.pa * dy + affine_dst.pc * dx;
#ifdef PORTABLE
    if (held && parent == 3)
        port_rig_waist(obj, list, &rig, angle + rot, flip, &x, &y);
    else if (held)
        port_rig_hold(node, parent, sPortLayer == 6, &rig, flip != 0, &x, &y);
#endif

    if (gGameWork.noAffineSprites)
        vis = 0;
    else
        vis = 1;
    if (list != NULL) {
        s32 key = node;
        found = 0;
        for (i = 0; list[i].node != 0; i++) {
            struct SpriteTileRef ref = list[i];

            if ((u8)key == ref.node) {
                if (gGameWork.noAffineSprites)
                    vis = 0;
                else
                    vis = ref.affine;
                found = 1;
                break;
            }
        }
    } else
        found = 1;
#ifdef PORTABLE
    if (rigged && found && rig.w == 0) // a piece without a picture
        found = 0;
    if (!found)
        rigged = held = 0;
#endif
    if (found) {
        if (vis) {
            if (flip)
                src.rotation += rot;
            else
                src.rotation -= rot;
            ObjAffineSet(&src, &affine_dst, 1, 2);
            oam->oam.matrixNum = ((struct SpriteWork *)obj->spriteWork)->affineIdx & 7;
            oam->oam.hFlip = (u8)(((struct SpriteWork *)obj->spriteWork)->affineIdx & 8) >> 3;
            oam->oam.vFlip = (u8)(((struct SpriteWork *)obj->spriteWork)->affineIdx & 0x10) >> 4;
            dx = ((struct SpriteWork *)obj->spriteWork)->affineIdx * 4;
            if (dflip) {
                affine_dst.pa = -affine_dst.pa;
                affine_dst.pb = -affine_dst.pb;
            }
#ifdef PORTABLE
            turn[0] = affine_dst.pa;
            turn[1] = affine_dst.pb;
            turn[2] = affine_dst.pc;
            turn[3] = affine_dst.pd;
#endif
            ((struct SpriteWork *)obj->spriteWork)->affineBuf[dx] = affine_dst.pa;
            dx++;
            ((struct SpriteWork *)obj->spriteWork)->affineBuf[dx] = affine_dst.pb;
            dx++;
            ((struct SpriteWork *)obj->spriteWork)->affineBuf[dx] = affine_dst.pc;
            dx++;
            ((struct SpriteWork *)obj->spriteWork)->affineBuf[dx] = affine_dst.pd;
            if (++((struct SpriteWork *)obj->spriteWork)->affineIdx > 0x1F)
                ((struct SpriteWork *)obj->spriteWork)->affineIdx = 0;
        }
#ifdef PORTABLE
        if (held && sPortLayer == 6 && !oam->oam.bpp) {
            struct PortRigDraw leg = rig;
            if (!vis && dflip)
                turn[0] = -0x100;
            leg.pivot_right = shape->pivotY + ph;
            leg.pivot_down = shape->pivotX + pv;
            leg.w = shape->height;
            leg.h = shape->width;
            port_rig_touch(node, parent, rigged ? oam->unusedE : oam->oam.tileNum, &leg, flip != 0, dflip != 0, turn, &x, &y);
        }
#endif
        if (vis) {
            offx = shape->width >> 1;
            offy = shape->height >> 1;
            dx = shape->pivotX - offx;
            dy = shape->pivotY - offy;
#ifdef PORTABLE
            dx += pv;
            dy += ph;
#endif

            offx = y - (affine_dst.pb * dy + affine_dst.pd * dx + (offx << 8));
            offy = x - (affine_dst.pa * dy + affine_dst.pc * dx + (offy << 8));
        } else {
            offx = y - (shape->pivotX << 8);
            if (dflip)
                offy = x - ((shape->height - shape->pivotY) << 8);
            else
                offy = x - (shape->pivotY << 8);
#ifdef PORTABLE
            offx -= pv * 256;
            offy += (dflip ? ph : -ph) * 256;
#endif
        }
        while ((s8)gSpriteWork->oamCount < 0)
            ;
        entry = sorted_array_insert_shift((struct OamFull *)gSpriteWork->oamBuf, gSpriteWork->oamCount++, 1, z);
        *entry = oam->oam;
        entry->affineParam = z;
        if (!vis && dflip)
            entry->hFlip = 1;
#ifdef PORTABLE
        // The GBA cuts the corners a turned sprite has outside its box: a Navi's piece takes the box of twice the size.
        if (vis && held && !rigged && entry->affineMode == 1 && offx >> 8 > -64 && offx >> 8 < 160) {
            entry->affineMode = 3;
            offx -= shape->width << 7;
            offy -= shape->height << 7;
        }
#endif
        entry->y = offx >> 8;
        entry->x = (offy >> 8) & 0x3FF;
        if (depth > 0x17B)
            entry->priority = 3;
        else if (depth > 0x117)
            entry->priority = 2;
        else if (depth > 0xB3)
            entry->priority = 1;
        else
            entry->priority = 0;
    }
#ifdef PORTABLE
    sPortParent = node;
    if (node == 1) {
        sPortRootX = x;
        sPortRootY = y;
        sPortRootAngle = angle + rot;
    }
    if (jh | jv) { // the pieces after it hang from where the base's joint is on the turned piece
        src.rotation = vis ? -(angle + rot) : 0;
        ObjAffineSet(&src, &affine_dst, 1, 2);
        y -= affine_dst.pb * jh + affine_dst.pd * jv;
        if (flip)
            x += affine_dst.pa * jh + affine_dst.pc * jv;
        else
            x -= affine_dst.pa * jh + affine_dst.pc * jv;
    }
    if (held) {
        if (!vis && dflip)
            turn[0] = -0x100;
        if (!rigged) {
            rig.joint_right -= jh;
            rig.joint_down -= jv;
            rig.pivot_right = shape->pivotY + ph - jh;
            rig.pivot_down = shape->pivotX + pv - jv;
            rig.w = sPortLayer == 6 && !oam->oam.bpp ? shape->height : 0;
            rig.h = shape->width;
        }
        port_rig_drawn(node, parent, rigged ? oam->unusedE : oam->oam.tileNum, &rig, dflip != 0, x, y, turn);
    }
#endif
    if (obj->nodes[node]->child) {
        if (!vis)
            render_sprite_node_recursive(obj, list, obj->nodes[node]->child, y, x, z, 0, flip);
        else
            render_sprite_node_recursive(obj, list, obj->nodes[node]->child, y, x, z, (s16)rot + angle, flip);
    }
#ifdef PORTABLE
    sPortParent = parent;
#endif
    if (obj->nodes[node]->sibling)
        render_sprite_node_recursive(obj, list, obj->nodes[node]->sibling, oy, ox, depth, angle, flip);
}
#if !EXP_NAVI_SPRITES
#undef shape
#undef dflip
#endif

// Draws one Medapart (Medaparts screen, link trade) through the slot state of gMedabotSpriteSlots: the first
// call queues the load, the frame after loads the part's tiles, later calls render it.
void draw_medapart_sprite(struct OamData *oam, struct SpriteTree *obj, u32 id, u32 kind, u32 x, u32 y, u32 tile,
                          u32 pal, u32 mode) {
    struct SpriteTileRef *list = NULL;
    u16 vram_tile;
    u32 slot = -(mode & 2) >> 31;
    u32 i;

    switch ((s32)kind) {
    case 0:
        list = gHeadPartSpriteNodes[id];
        vram_tile = 0x140;
        break;
    case 1:
        list = gRightArmPartSpriteNodes[id];
        vram_tile = 0x1A0;
        break;
    case 2:
        list = gLeftArmPartSpriteNodes[id];
        vram_tile = 0x1E0;
        break;
    case 3:
        list = gLegPartSpriteNodes[id];
        vram_tile = 0x220;
        break;
    }

    if (!(mode & 4)) {
        gMedabotSpriteSlots[slot].flags = (gMedabotSpriteSlots[slot].flags | 1) & ~8;
        gMedabotSpriteSlots[slot].side = slot;
    } else if (gMedabotSpriteSlots[slot].flags & 2) {
#if EXP_NAVI_SPRITES
        // mode 8 (tela de depois da luta, uma peca so): sem o deslocamento do lado 2. Com ele o braco esquerdo vai
        // para os tiles 0x340-0x37F e uma peca grande do Navi (mais de 32 tiles) invade o icone DETAILS (0x360).
        if ((mode & 2) && !(mode & 8))
#else
        if (mode & 2)
#endif
            vram_tile += 0x160;
#if EXP_NAVI_SPRITES
        if (navi_true_mirror(list)) {
            LOAD_PART(id, obj->nodes, list, list->node, pal, obj->oams, &vram_tile, 0);
        } else
#endif
        LOAD_PART(id, obj->nodes, list, list->node, pal, obj->oams, &vram_tile, slot);
        if (slot
#if EXP_NAVI_SPRITES
            && !navi_true_mirror(list)
#endif
        ) {
            switch (kind) {
            case 1:
                for (i = 0; gRightArmPartSpriteNodes[id][i].node; i++) {
                    if (!gRightArmPartSpriteNodes[id][i].alt)
                        load_sprite_tiles_by_table(id, obj->nodes, obj->oams, gLeftArmPartSpriteNodes[id],
                                                   gLeftArmPartSpriteNodes[id][i].node,
                                                   gRightArmPartSpriteNodes[id][i].node);
                }
                break;
            case 2:
                for (i = 0; gLeftArmPartSpriteNodes[id][i].node; i++) {
                    if (!gLeftArmPartSpriteNodes[id][i].alt)
                        load_sprite_tiles_by_table(id, obj->nodes, obj->oams, gRightArmPartSpriteNodes[id],
                                                   gRightArmPartSpriteNodes[id][i].node,
                                                   gLeftArmPartSpriteNodes[id][i].node);
                }
                break;
            }
        }
        gMedabotSpriteSlots[slot].flags &= ~2;
        gMedabotSpriteSlots[slot].flags |= 4;
        gMedabotSpriteSlots[slot].flags |= 8;
    } else if (gMedabotSpriteSlots[slot].flags & 8) {
#if EXP_NAVI_SPRITES
#if EXP_CUSTOM_MOLDS
        if (custom_desc(list, list->node) != NULL) {
            x -= custom_desc(list, list->node)->jointX;
            y -= custom_desc(list, list->node)->jointY;
        } else
#endif
        {
            x -= navi_nodes(obj->nodes, list, list->node)[list->node]->jointX;
            y -= navi_nodes(obj->nodes, list, list->node)[list->node]->jointY;
        }
#else
        x -= obj->nodes[list->node]->jointX;
        y -= obj->nodes[list->node]->jointY;
#endif
        render_sprite_node_recursive(obj, list, list->node, x << 8, y << 8, tile, 0, slot);
    }
}

// Mirrors the layer offset of each part that is present (id >= 0), for the side drawn flipped.
void part_layers_toggle_mirror(s32 head, s32 right_arm, s32 left_arm, s32 legs) {
    if (head >= 0)
        gHeadPartLayer.mirror_pos = -gHeadPartLayer.mirror_pos - 2;
    if (right_arm >= 0)
        gRightArmPartLayer.mirror_pos = -gRightArmPartLayer.mirror_pos - 2;
    if (left_arm >= 0)
        gLeftArmPartLayer.mirror_pos = -gLeftArmPartLayer.mirror_pos - 2;
    if (legs >= 0)
        gLegPartLayer.mirror_pos = -gLegPartLayer.mirror_pos - 2;
}

// Draws a whole Medabot (4 parts) for one side, with the same queue / load / render steps as
// draw_medapart_sprite; the part layers are saved per side in the sprite tree.
void setup_medabot_part_sprites(void *oam, struct SpriteTree *obj, u32 head, u32 right_arm, u32 left_arm, u32 legs,
                                u32 x, u32 y, u32 depth, u32 pal, u32 mode, u32 side) {
    u32 slot = side;
    u16 tile;
    u16 base;
    s32 k;
    struct SpriteTileRef *dst;
    struct SpriteTileRef *src;
    struct SpriteTileRef *pa, *pb, *pc, *pd;
#if EXP_NAVI_SPRITES
    u32 own; // navi_true_mirror4: bracos em espelho de verdade no lado 1
#endif

    if (!(mode & 4)) {
        if (gGameWork.inCloseup)
            gGameWork.skipOamHigh = 1;
        gMedabotSpriteSlots[slot].flags = (gMedabotSpriteSlots[slot].flags | 1) & ~8;
        gMedabotSpriteSlots[slot].head = head;
        gMedabotSpriteSlots[slot].right_arm = right_arm;
        gMedabotSpriteSlots[slot].left_arm = left_arm;
        gMedabotSpriteSlots[slot].legs = legs;
        gMedabotSpriteSlots[slot].side = slot;
    } else if (gMedabotSpriteSlots[slot].flags & 2) {
        base = 0;
        if (mode & 2)
            base = 0x160;
        gHeadPartLayer = gHeadPartLayerTemplate;
        gLeftArmPartLayer = gLeftArmPartLayerTemplate;
        gRightArmPartLayer = gRightArmPartLayerTemplate;
        gLegPartLayer = gLegPartLayerTemplate;
        head = gMedabotSpriteSlots[slot].head;
        right_arm = gMedabotSpriteSlots[slot].right_arm;
        left_arm = gMedabotSpriteSlots[slot].left_arm;
        legs = gMedabotSpriteSlots[slot].legs;
        side = gMedabotSpriteSlots[slot].side;
        if ((s32)head < 0) {
            gHeadPartLayer.root_node = 0;
            gRightArmPartLayer.root_node = 0;
            gLeftArmPartLayer.root_node = 0;
        } else {
            pa = gHeadPartSpriteNodes[head];
            gHeadPartLayer.root_node = pa->node;
            pb = gRightArmPartSpriteNodes[right_arm];
            gRightArmPartLayer.root_node = pb->node;
            pc = gLeftArmPartSpriteNodes[left_arm];
            gLeftArmPartLayer.root_node = pc->node;
            pd = gLegPartSpriteNodes[legs];
            gLegPartLayer.root_node = pd->node;
            tile = base + 0x140;
            LOAD_PART(head, obj->nodes, pa, pa->node, pal, obj->oams, &tile, side);
#if EXP_NAVI_SPRITES
            own = navi_true_mirror4(pa, pb, pc, pd);
            tile = base + 0x1A0;
            LOAD_PART(right_arm, obj->nodes, pb, pb->node, pal, obj->oams, &tile, own ? 0 : side);
            tile = base + 0x1E0;
            LOAD_PART(left_arm, obj->nodes, pc, pc->node, pal, obj->oams, &tile, own ? 0 : side);
#else
            tile = base + 0x1A0;
            LOAD_PART(right_arm, obj->nodes, pb, pb->node, pal, obj->oams, &tile, side);
            tile = base + 0x1E0;
            LOAD_PART(left_arm, obj->nodes, pc, pc->node, pal, obj->oams, &tile, side);
#endif
            tile = base + 0x220;
            LOAD_PART(legs, obj->nodes, pd, pd->node, pal, obj->oams, &tile, side);
            if (slot != 0) {
#if EXP_NAVI_SPRITES
                if (!own)
#endif
                for (k = 0; gRightArmPartSpriteNodes[right_arm][k].node; k++) {
                    if (!gRightArmPartSpriteNodes[right_arm][k].alt)
                        load_sprite_tiles_by_table(right_arm, obj->nodes, obj->oams, gLeftArmPartSpriteNodes[right_arm],
                                                   gLeftArmPartSpriteNodes[right_arm][k].node,
                                                   gRightArmPartSpriteNodes[right_arm][k].node);
                }
#if EXP_NAVI_SPRITES
                if (!own)
#endif
                for (k = 0; gLeftArmPartSpriteNodes[left_arm][k].node; k++) {
                    if (!gLeftArmPartSpriteNodes[left_arm][k].alt)
                        load_sprite_tiles_by_table(left_arm, obj->nodes, obj->oams, gRightArmPartSpriteNodes[left_arm],
                                                   gRightArmPartSpriteNodes[left_arm][k].node,
                                                   gLeftArmPartSpriteNodes[left_arm][k].node);
                }
                part_layers_toggle_mirror(head, right_arm, left_arm, legs);
            }
        }
        obj->layers[slot][0] = gHeadPartLayer;
        obj->layers[slot][1] = gRightArmPartLayer;
        obj->layers[slot][2] = gLeftArmPartLayer;
        obj->layers[slot][3] = gLegPartLayer;
        gMedabotSpriteSlots[slot].flags = (gMedabotSpriteSlots[slot].flags & ~2) | 4;
        gMedabotSpriteSlots[slot].flags |= 8;
    } else if (gMedabotSpriteSlots[slot].flags & 8) {
        struct SpriteTileRef buf[32];

        custom_memset(buf, 0, sizeof(buf));
        gGameWork.skipOamHigh = 0;
        head = gMedabotSpriteSlots[slot].head;
        right_arm = gMedabotSpriteSlots[slot].right_arm;
        left_arm = gMedabotSpriteSlots[slot].left_arm;
        legs = gMedabotSpriteSlots[slot].legs;
        gHeadPartLayer = obj->layers[slot][0];
        gRightArmPartLayer = obj->layers[slot][1];
        gLeftArmPartLayer = obj->layers[slot][2];
        gLegPartLayer = obj->layers[slot][3];
        dst = buf;
        if (gHeadPartLayer.root_node)
            for (src = gHeadPartSpriteNodes[head]; src->node;)
                *dst++ = *src++;
        if (gRightArmPartLayer.root_node)
            for (src = gRightArmPartSpriteNodes[right_arm]; src->node;)
                *dst++ = *src++;
        if (gLeftArmPartLayer.root_node)
            for (src = gLeftArmPartSpriteNodes[left_arm]; src->node;)
                *dst++ = *src++;
        if (gLegPartLayer.root_node)
            for (src = gLegPartSpriteNodes[legs]; src->node;)
                *dst++ = *src++;
#ifdef PORTABLE
        { // a Medachange's form: its step, hover and leap (platform/pc/port_form_anim.c)
            s32 port_form_step(u32 slot, u32 legs);
            int port_form_hidden(u32 slot);
            if (port_form_hidden(slot))
                return;
            x += port_form_step(slot, legs);
        }
#endif
        render_sprite_node_recursive(obj, buf, 1, x << 8, y << 8, depth, 0, side);
    }
}

// Once per frame (main loop): moves queued slots to the load step and clears the just-loaded bit.
void medabot_sprite_slots_update(void) {
    s32 i;

    for (i = 0; i < 2; i++) {
        u32 flags = gMedabotSpriteSlots[i].flags;
        if (flags & 1) {
            flags &= ~1;
            flags |= 2;
            gMedabotSpriteSlots[i].flags = flags;
        } else if (!(flags & 2)) {
            if (flags & 8) {
                if (flags & 4) {
                    flags &= ~4;
                    gMedabotSpriteSlots[i].flags = flags;
                }
            }
        }
    }
}

// Unused: loads the sprite tree of one part (kind: 0 head, 1 right arm, 2 left arm, 3 legs) and, for the
// arms, the tiles of the other arm's nodes.
static void load_medabot_part_sprite_tree(u32 unused0, struct SpriteTree *obj, s32 kind, s32 idx, u32 unused4, u32 pal,
                                          u32 side, u32 alt) {
    u16 tile;
    u16 base;
    struct SpriteTileRef *arm_nodes;
    s32 i;

    base = 0;
    if (side == 2)
        base = 0x160;
    switch (kind) {
    case 0: {
        struct SpriteTileRef *part_nodes;

        tile = base + 0x140;
        load_sprite_tree_recursive(obj->nodes, part_nodes = gHeadPartSpriteNodes[idx], part_nodes->node, pal, obj->oams,
                                   &tile, alt);
        break;
    }
    case 1:
        tile = base + 0x1A0;
#if EXP_NAVI_SPRITES
        if (navi_true_mirror(gRightArmPartSpriteNodes[idx]))
            alt = 0;
#endif
        load_sprite_tree_recursive(obj->nodes, arm_nodes = gRightArmPartSpriteNodes[idx], arm_nodes->node, pal,
                                   obj->oams, &tile, alt);
        if (alt) {
            for (i = 0; gRightArmPartSpriteNodes[idx][i].node; i++) {
                if (!gRightArmPartSpriteNodes[idx][i].alt)
                    load_sprite_tiles_by_table(idx, obj->nodes, obj->oams, gLeftArmPartSpriteNodes[idx],
                                               gLeftArmPartSpriteNodes[idx][i].node,
                                               gRightArmPartSpriteNodes[idx][i].node);
            }
        }
        break;
    case 2:
        tile = base + 0x1E0;
#if EXP_NAVI_SPRITES
        if (navi_true_mirror(gLeftArmPartSpriteNodes[idx]))
            alt = 0;
#endif
        load_sprite_tree_recursive(obj->nodes, arm_nodes = gLeftArmPartSpriteNodes[idx], arm_nodes->node, pal,
                                   obj->oams, &tile, alt);
        if (alt) {
            for (i = 0; gLeftArmPartSpriteNodes[idx][i].node; i++) {
                if (!gLeftArmPartSpriteNodes[idx][i].alt)
                    load_sprite_tiles_by_table(idx, obj->nodes, obj->oams, gRightArmPartSpriteNodes[idx],
                                               gRightArmPartSpriteNodes[idx][i].node,
                                               gLeftArmPartSpriteNodes[idx][i].node);
            }
        }
        break;
    case 3: {
        struct SpriteTileRef *part_nodes;

        tile = base + 0x220;
        load_sprite_tree_recursive(obj->nodes, part_nodes = gLegPartSpriteNodes[idx], part_nodes->node, pal, obj->oams,
                                   &tile, alt);
        break;
    }
    }
}

// Binds a sprite tree to its work buffer, node descriptors and per-node OAM, with no OAM entries yet.
void init_sprite_tree(struct SpriteTree *obj, u8 *buf, struct SpriteNodeDesc *PTR32 *nodes, struct SpriteNodeOam *oams) {
    obj->spriteWork = buf;
    obj->nodes = nodes;
    obj->oams = oams;
    buf[0x1094] = 0;
}
