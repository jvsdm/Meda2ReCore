// The unified text's kana page (docs/superpowers/specs/2026-12-15-texto-unificado-es-jp.md): 0xF6 turns it on / off;
// on it a code is a letter of the Medarot 2 Core's fonts. The fonts come from the Japanese translation
// (build_native/kana_font.c, tools/native/kana_font.py); without it they are blank.
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#define KANA 0xF6

extern const u8 gFontWidths[][2], gAltFontWidths[][2];
extern const u8 gPortKanaWidths[256][2];   // kana_font.c: the J's main font
extern const u8 gPortKanaSprite[];         // the J's sprite font, tile = code - 1
extern const u32 gPortKanaSpriteTiles;

u8 gPortKana; // the page the message is printing on (src/text/message.c)

// A word's width from s, as text_render_glyph_step measures it: its letters up to a control code (0xF7 counts, as in
// the game) or up to a space, which it takes in; 0xF6 changes the page and has no width.
u32 port_msg_word_width(const u8 *s, u32 alt) {
    u32 kana = gPortKana, w = 0, i = 0;
    for (;;) {
        u8 ch = s[i++];
        if (ch == KANA)
            kana ^= 1;
        else
            w += alt ? gAltFontWidths[ch][0] : kana ? gPortKanaWidths[ch][0] : gFontWidths[ch][0];
        ch = s[i];
        if (ch > 0xF7)
            break;
        if (ch == 0) {
            w += alt ? gAltFontWidths[0][0] : kana ? gPortKanaWidths[0][0] : gFontWidths[0][0];
            break;
        }
    }
    return w & 0xFF; // (the game keeps it in a byte)
}

// Sprite text (src/engine/sprites.c): each letter is a sprite in its own slot. A kana is frame 0 with its code kept
// here; oam.c hands it to the PPU, which draws it from the J's sprite font (port_ppu.c).
u8 gPortSprGlyph[128];
static u8 sSprKana;

uint8_t port_code_base(uint8_t code); // port_text.c

void port_spr_page_reset(void) {
    sSprKana = 0;
}

u32 port_spr_width(u8 code) {
    if (code == KANA) {
        sSprKana ^= 1;
        return 0;
    }
    return sSprKana ? gPortKanaWidths[code][0] : gFontWidths[code][0];
}

u32 port_spr_frame(u32 slot, u8 code) {
    if (slot < 128)
        gPortSprGlyph[slot] = sSprKana ? code : 0;
    return sSprKana ? 0 : port_code_base(code) - 1u;
}

// The 4bpp tile of a kana in the J's sprite font (NULL: none).
const uint8_t *port_kana_sprite_tile(uint8_t code) {
    return code && code <= gPortKanaSpriteTiles ? gPortKanaSprite + (code - 1) * 32 : NULL;
}
