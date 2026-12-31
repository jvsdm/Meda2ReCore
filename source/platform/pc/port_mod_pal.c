// Mods: a bot drawn with its own 16 colours (port_mods.h).
//
// The game draws every bot with one of a few family OBJ palettes (gMedabotSpritePalettes: a palette bank, shared by
// the bots of a family), and no screen has a bank to spare. So a mod bot keeps its base's bank, and the PC renderer
// takes its colours from the mod instead: the sprite entries that draw a mod bot are marked here when the game sets
// them up (common.c, item_list.c), oam.c copies the mark to each OAM entry it builds (gPortObjPal), and port_ppu.c
// reads the colour through port_mods_obj_colour.
//
// A mark holds the bank and the frame's group of 8 at setup: a sprite entry the game reuses for something else (no
// call to clear it) no longer matches and is drawn as the game set it.
//
// Fades: the game blends OBJ banks from gPaletteBackup toward a colour (palette_blend.c, palette.c), and records the
// blend here (port_mods_obj_blend). When the live bank equals the backup blended by the last or the one before last
// blend (the upload runs a frame after the blend), the mod's colours get the same blend; otherwise they are drawn
// as they are.
#include "port_game.h"
#include "port_mods.h"

#define NSPR (0x2000 / sizeof(struct SpriteEntry))

struct SprPal {
    const uint16_t *pal;
    uint16_t sig; // frame & ~7 at setup, 0xFFFF: any frame
    uint8_t bank;
};

static struct SprPal sSpr[NSPR];
const uint16_t *PTR32 gPortObjPal[128]; // per OAM entry (oam.c), NULL: the bank's colours

static struct {
    uint16_t colour;
    uint8_t amount; // 0: none
} sBlend[2][16]; // [0] the last blend, [1] the one before

void port_mods_sprite_pal(uint32_t sprite, uint32_t bot_id, int any_frame) {
    const uint16_t *pal;
    if (sprite >= NSPR)
        return;
    pal = port_mods_palette(bot_id);
    sSpr[sprite].pal = pal;
    sSpr[sprite].bank = gSpriteEntries[sprite].palette & 0xF;
    sSpr[sprite].sig = any_frame ? 0xFFFF : gSpriteEntries[sprite].frame & ~7;
}

void port_mods_bot_sprites(uint32_t sprite, uint32_t head, uint32_t rarm, uint32_t larm, uint32_t legs) {
    port_mods_sprite_pal(sprite, head, 0);
    port_mods_sprite_pal(sprite + 1, rarm, 0);
    port_mods_sprite_pal(sprite + 2, larm, 0);
    port_mods_sprite_pal(sprite + 3, legs, 0);
}

// A sprite drawn with 16 colours of its own (a mod's Medal picture: port_mod_medals.c), NULL: its bank's again
void port_sprite_own_pal(uint32_t sprite, const uint16_t *pal) {
    if (sprite >= NSPR)
        return;
    sSpr[sprite].pal = pal;
    sSpr[sprite].bank = gSpriteEntries[sprite].palette & 0xF;
    sSpr[sprite].sig = 0xFFFF;
}

const uint16_t *port_mods_sprite_pal_of(uint32_t sprite) {
    const struct SprPal *s;
    if (sprite >= NSPR)
        return NULL;
    s = &sSpr[sprite];
    if (!s->pal || (gSpriteEntries[sprite].palette & 0xF) != s->bank)
        return NULL;
    if (s->sig != 0xFFFF && (gSpriteEntries[sprite].frame & ~7) != s->sig)
        return NULL;
    return s->pal;
}

void port_mods_obj_blend(uint16_t colour, uint32_t amount, uint16_t mask) {
    int i;
    if (amount > 32)
        amount = 32;
    for (i = 0; i < 16; i++) {
        sBlend[1][i] = sBlend[0][i];
        sBlend[0][i].colour = colour;
        sBlend[0][i].amount = (mask >> i) & 1 ? (uint8_t)amount : 0;
    }
}

static uint16_t blend(uint16_t s, uint16_t c, uint32_t a) {
    uint32_t inv = 32 - a;
    return (((s & 0x1F) * inv + a * (c & 0x1F)) >> 5) | ((((s & 0x3E0) * inv + a * (c & 0x3E0)) >> 5) & 0x3E0) |
           ((((s & 0x7C00) * inv + a * (c & 0x7C00)) >> 5) & 0x7C00);
}

int port_mods_blend_from(int bank, const uint16_t *src, uint16_t *out) {
    const uint16_t *live = (const uint16_t *)OBJ_PLTT + bank * 16;
    int h, j, all = src == gPaletteBackup + bank * 16;
    for (h = 0; h < 2; h++) {
        uint16_t c = sBlend[h][bank].colour;
        uint32_t a = sBlend[h][bank].amount;
        if (!a)
            continue;
        for (j = 1; j < 16; j++)
            if ((all || src[j]) && (live[j] & 0x7FFF) != blend(src[j], c, a))
                break;
        if (j == 16)
            return *out = blend(*out, c, a), 1;
    }
    return 0;
}

int port_mods_blend_colour(int bank, uint16_t *out) {
    return port_mods_blend_from(bank, gPaletteBackup + bank * 16, out);
}

uint16_t port_mods_obj_colour(const uint16_t *pal, int bank, int idx) {
    uint16_t c = pal[idx];
    port_mods_blend_colour(bank, &c);
    return c;
}
