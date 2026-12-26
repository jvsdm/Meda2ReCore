// Screen text drawn at the window's resolution, over the upscaled GBA picture (as the Battle Network Legacy
// Collection does). The game still runs at 240x160; text that the game draws as tiles is blanked in VRAM and drawn
// here instead, from glyph atlases baked from a TTF at build time (build_native/ui_text.c, tools/native/ui_text.py).
//
// Screens' lines: port_ui_text(screen) is called by the game right after it loads a screen's BG; it applies the
// screen's VRAM writes (blank tiles) and shows its lines while that BG is up.
// Messages (src/text/message.c): every glyph the window prints is reported (line, pen x, text code, alternate font)
// and the window gets blank tiles; the reported glyphs are drawn where the window's text tiles are on BG0.
// Text follows its BG: hidden when the BG is off or shows something else, moved by the BG scroll, coloured from the
// live palette (so palette fades and the message dimming apply) and by the brightness fade (BLDCNT / BLDY).
#include <SDL2/SDL.h>
#include <stdlib.h>
#include <string.h>

#include "port.h"
#include "port_text.h"
#include "port_options.h"
#include "port_first_run.h"

int gPortUiOriginal; // --original-ui: keep the game's art
extern const uint8_t gFontGlyphs[]; // the game's message font; glyph 0 is a blank window tile

static uint64_t sActive; // bit n: screen n's texts are up
#define MAX_FONTS 64
static SDL_Texture *sAtlas[MAX_FONTS], *sIcons;

// The language shown (port_text.h: PortUiLang). Its font and icon textures are made on first use, and again
// after a change.
static const struct PortUiLang *sTexLang;

// The font drawn for font: the dialogue's (1, 2 and the options' notes, gPortFontMsgU) in the face the options chose.
static int fmap(int font) {
    const struct PortMsgFace *m;
    if (gPortMsgFaceCount <= 0 || font < 0)
        return font;
    m = &gPortMsgFaces[gPortTextFont >= 0 && gPortTextFont < gPortMsgFaceCount ? gPortTextFont : 0];
    return font == PORT_FONT_MSG ? m->normal : font == PORT_FONT_MSG_ALT ? m->alt : font == gPortFontMsgU ? m->u : font;
}

// The dialogue's scale with the options' text size (1 = NORMAL).
static float msg_size(void) {
    if (gPortMsgFaceCount <= 0 || !gPortTextSize)
        return 1;
    return gPortMsgFaces[gPortTextFont >= 0 && gPortTextFont < gPortMsgFaceCount ? gPortTextFont : 0].large;
}

int port_msg_face_find(const char *name) {
    int k;
    for (k = 0; k < gPortMsgFaceCount; k++)
        if (!SDL_strcasecmp(gPortMsgFaces[k].name, name))
            return k;
    return 0;
}

int port_msg_face_count(void) {
    return gPortMsgFaceCount;
}

const char *port_msg_face_name(int k) {
    return gPortMsgFaceCount > 0 ? gPortMsgFaces[k >= 0 && k < gPortMsgFaceCount ? k : 0].name : "";
}

static void lang_textures(void) {
    int k;
    if (sTexLang == gPortUi)
        return;
    for (k = 0; k < MAX_FONTS; k++)
        if (sAtlas[k])
            SDL_DestroyTexture(sAtlas[k]), sAtlas[k] = NULL;
    if (sIcons)
        SDL_DestroyTexture(sIcons), sIcons = NULL;
    sTexLang = gPortUi;
}

int port_ui_lang(void) {
    int k;
    for (k = 0; k < gPortUiLangCount; k++)
        if (gPortUiLangs[k] == gPortUi)
            return k;
    return 0;
}

void port_ui_set_lang(int k) {
    extern int port_game_text_ready(void);
    extern void port_game_text_sync(void);
    if (k >= 0 && k < gPortUiLangCount)
        gPortUi = gPortUiLangs[k];
    if (port_game_text_ready())   // the game's text too, once the image is loaded
        port_game_text_sync();
}

const char *port_ui_lang_name(int k) {
    return k >= 0 && k < gPortUiLangCount ? gPortUiLangs[k]->name : "";
}

const char *port_ui_lang_code(void) {
    return gPortUi->code;
}

int port_ui_lang_find(const char *code) {
    int k;
    for (k = 0; k < gPortUiLangCount; k++)
        if (!SDL_strcasecmp(gPortUiLangs[k]->code, code))
            return k;
    return -1;
}
static Uint8 sAlpha = 255; // the item being drawn: its BG's weight in the alpha blend (screens with blend)

#define REG16(a) (*(volatile uint16_t *)(uintptr_t)(a))

// ---------------------------------------------------------------- screens' lines

// The GBA-icon mode (--buttons gba, port_icon_set): the screens' icon tiles as the game loaded them, no HD icons.
#define UI_SCREENS_MAX 64 // the bit masks sActive and sUp are 64 bits
static uint8_t *sAltOwn[UI_SCREENS_MAX];
static int sAltGba[UI_SCREENS_MAX];

static void apply_icon_mode(int screen, int gba) {
    const struct PortUiScreen *s = &gPortUiScreens[screen];
    int i, j;
    for (i = 0; i < s->nalts; i++) {
        const struct PortUiAlt *a = &s->alts[i];
        const uint8_t *px = a->own ? sAltOwn[screen] + i * 32 : a->px;
        if (!gba)
            for (j = 0; j < s->ntiles; j++)
                if (s->tiles[j].addr == a->addr)
                    px = s->tiles[j].px;
        if (px && (gba || px != a->px))
            memcpy((void *)(uintptr_t)a->addr, px, 32);
    }
    sAltGba[screen] = gba;
}

// The HD / GBA switch (options) takes effect on the screen that is up: its tiles and cells as the game loaded them are
// kept (sOrig), put back for the GBA's art and written again for the HD text.
static uint8_t *sOrig[UI_SCREENS_MAX];
static uint64_t sUp; // screens loaded (either mode)
static int sHd[UI_SCREENS_MAX];  // 1: the screen's HD tiles are in VRAM

// sOrig: the HD tiles' and cells' addresses, then the GBA art's, as the game loaded them
static void save_orig(int screen) {
    const struct PortUiScreen *s = &gPortUiScreens[screen];
    uint8_t *o;
    int i;
    o = sOrig[screen] = SDL_realloc(sOrig[screen], (s->ntiles + s->ngtiles) * 32 + (s->ncells + s->ngcells) * 2 + 1);
    for (i = 0; i < s->ntiles; i++, o += 32)
        memcpy(o, (void *)(uintptr_t)s->tiles[i].addr, 32);
    for (i = 0; i < s->ncells; i++, o += 2)
        memcpy(o, (void *)(uintptr_t)s->cells[i].addr, 2);
    for (i = 0; i < s->ngtiles; i++, o += 32)
        memcpy(o, (void *)(uintptr_t)s->gtiles[i].addr, 32);
    for (i = 0; i < s->ngcells; i++, o += 2)
        memcpy(o, (void *)(uintptr_t)s->gcells[i].addr, 2);
}

// The game's tiles back (no HD tiles, no GBA art); the GBA art in reverse order of writing.
static void restore_orig(int screen) {
    const struct PortUiScreen *s = &gPortUiScreens[screen];
    const uint8_t *o = sOrig[screen];
    int i;
    for (i = 0; i < s->ntiles; i++, o += 32)
        memcpy((void *)(uintptr_t)s->tiles[i].addr, o, 32);
    for (i = 0; i < s->ncells; i++, o += 2)
        memcpy((void *)(uintptr_t)s->cells[i].addr, o, 2);
    for (i = 0; i < s->ngtiles; i++, o += 32)
        memcpy((void *)(uintptr_t)s->gtiles[i].addr, o, 32);
    for (i = 0; i < s->ngcells; i++, o += 2)
        memcpy((void *)(uintptr_t)s->gcells[i].addr, o, 2);
}

static void gba_apply(int screen) {
    const struct PortUiScreen *s = &gPortUiScreens[screen];
    int i;
    for (i = 0; i < s->ngtiles; i++)
        memcpy((void *)(uintptr_t)s->gtiles[i].addr, s->gtiles[i].px, 32);
    for (i = 0; i < s->ngcells; i++)
        REG16(s->gcells[i].addr) = s->gcells[i].value;
}

static void hd_apply(int screen) {
    const struct PortUiScreen *s = &gPortUiScreens[screen];
    int i;
    if (s->nalts) { // the tiles as the game loaded them, for the GBA-icon mode
        sAltOwn[screen] = SDL_realloc(sAltOwn[screen], s->nalts * 32);
        for (i = 0; i < s->nalts; i++)
            memcpy(sAltOwn[screen] + i * 32, (void *)(uintptr_t)s->alts[i].addr, 32);
    }
    for (i = 0; i < s->ntiles; i++)
        memcpy((void *)(uintptr_t)s->tiles[i].addr, s->tiles[i].px, 32);
    sAltGba[screen] = 0;
    for (i = 0; i < s->ncells; i++)
        REG16(s->cells[i].addr) = s->cells[i].value;
    if (s->nlines || s->nanchors || s->nicons || s->nwords || s->nnumbers)
        sActive |= 1ull << screen;
    if (s->nalts && port_icon_set() == PORT_ICONS_GBA && sAltOwn[screen])
        apply_icon_mode(screen, 1);
    sHd[screen] = 1;
}

static void hd_remove(int screen) {
    restore_orig(screen);
    sActive &= ~(1ull << screen);
    sHd[screen] = 0;
    gba_apply(screen);
}

void port_ui_text(int screen) {
    int i;
    if (screen < 0 || screen >= gPortUiScreenCount || !gPortUiScreens[screen].overlay) {
        for (i = 0; i < gPortUiScreenCount; i++) // a screen replaces the one before it
            if (!gPortUiScreens[i].overlay)
                sActive &= ~(1ull << i), sUp &= ~(1ull << i);
    }
    if (screen < 0 || screen >= gPortUiScreenCount)
        return;
    save_orig(screen);
    sUp |= 1ull << screen;
    sHd[screen] = 0;
    if (!gPortUiOriginal)
        hd_apply(screen);
    else
        gba_apply(screen);
}

static struct { int16_t x, y, sy; uint8_t shown; } sSprHook[4];

int port_ui_sprite(int screen, int id, int x, int y, int scale_y, int shown) {
    if (id < 0 || id >= 4)
        return 0;
    sSprHook[id].x = (int16_t)x, sSprHook[id].y = (int16_t)y, sSprHook[id].sy = (int16_t)scale_y;
    sSprHook[id].shown = (uint8_t)shown;
    return !gPortUiOriginal && screen >= 0 && screen < gPortUiScreenCount && (sActive >> screen & 1);
}

static int is_alt(const struct PortUiScreen *s, uint32_t addr) {
    int i;
    for (i = 0; i < s->nalts; i++)
        if (s->alts[i].addr == addr)
            return 1;
    return 0;
}

// Still the screen we set up: same BGCNT, and our first VRAM write still there (one the icon mode does not change).
// A screen loaded in the GBA mode: still the game's tiles it had then (first tile, first cell)?
static int screen_up_orig(int screen) {
    const struct PortUiScreen *s = &gPortUiScreens[screen];
    if (s->bgcnt && REG16(0x04000008 + 2 * s->bg) != s->bgcnt)
        return 0;
    const uint8_t *px = sOrig[screen];
    const void *cell = sOrig[screen] + s->ntiles * 32;
    int i;
    for (i = 0; i < s->ngtiles; i++) // the GBA art over it
        if (s->ntiles && s->gtiles[i].addr == s->tiles[0].addr)
            px = s->gtiles[i].px;
    for (i = 0; i < s->ngcells; i++)
        if (s->ncells && s->gcells[i].addr == s->cells[0].addr)
            cell = &s->gcells[i].value;
    if (s->ntiles && memcmp((void *)(uintptr_t)s->tiles[0].addr, px, 32))
        return 0;
    if (s->ncells && memcmp((void *)(uintptr_t)s->cells[0].addr, cell, 2))
        return 0;
    return 1;
}

static int screen_still_up(const struct PortUiScreen *s) {
    int i;
    if (s->bgcnt && REG16(0x04000008 + 2 * s->bg) != s->bgcnt)
        return 0;
    for (i = 0; i < s->ntiles; i++)
        if (!is_alt(s, s->tiles[i].addr)) {
            if (memcmp((void *)(uintptr_t)s->tiles[i].addr, s->tiles[i].px, 32))
                return 0;
            break;
        }
    if (s->ncells && REG16(s->cells[0].addr) != s->cells[0].value)
        return 0;
    return 1;
}

// ---------------------------------------------------------------- messages

#define MSG_MAX 96
static struct {
    int n, x0;
    uint8_t code[MSG_MAX], alt[MSG_MAX];
} sMsg[2];
static uint16_t sMsgCnt;

static int msg_hd(void) {
    return gPortFontCount > PORT_FONT_MSG && !gPortUiOriginal;
}

const uint8_t *port_msg_tile(const uint8_t *tile) {
    return msg_hd() ? gFontGlyphs : tile;
}

extern const uint8_t gPortKanaWidths[][2], gPortKanaGlyphs[]; // port_kana.c: the kana page

void port_msg_glyph(uint32_t line, uint32_t x, uint32_t code, uint32_t alt) {
    if (line > 1 || sMsg[line].n >= MSG_MAX)
        return;
    if (sMsg[line].n == 0)
        sMsg[line].x0 = (int)x;
    sMsgCnt = REG16(0x04000008); // the box's BG0: drawn while BG0 is still that one
    sMsg[line].code[sMsg[line].n] = (uint8_t)code;
    sMsg[line].alt[sMsg[line].n++] = (uint8_t)alt;
}

void port_msg_clear(void) {
    sMsg[0].n = sMsg[1].n = 0;
}

// The HD switch changed with a message up: its tiles again (VRAM 0x06000280, two lines of 26 columns of 8x16, 0x680
// apart): blank for the HD text, or the game's glyphs composed again from the codes kept, as message_print_step does
// (a column's glyphs ORed together, the next column started from glyph 0 with the overflow).
static void msg_redraw(int gba) {
    extern const uint8_t gFontWidths[][2], gAltFontWidths[][2], gAltFontGlyphs[];
    extern const uint8_t gPortKanaWidths[][2], gPortKanaGlyphs[]; // port_kana.c (alt bit 1: the kana page)
    uint8_t *vram = (uint8_t *)(uintptr_t)0x06000280;
    int line, col, i, r;
    for (line = 0; line < 2; line++)
        for (col = 0; col < 26; col++)
            memcpy(vram + line * 0x680 + col * 0x40, gFontGlyphs, 0x40);
    if (!gba)
        return;
    for (line = 0; line < 2; line++) {
        uint32_t comp[16], glyph[16];
        int pen = sMsg[line].x0, n = 0, sh = 0;
        for (i = 0; i < sMsg[line].n; i++) {
            int c = sMsg[line].code[i], alt = sMsg[line].alt[i];
            int w = alt & 2 ? gPortKanaWidths[c][0] : alt ? gAltFontWidths[c][0] : gFontWidths[c][0];
            memcpy(glyph, (alt & 2 ? gPortKanaGlyphs : alt ? gAltFontGlyphs : gFontGlyphs) + c * 64, 64);
            pen += w;
            if (n == 0) {
                memcpy(comp, glyph, 64);
                n = w;
            } else {
                sh = n;
                for (r = 0; r < 16; r++)
                    comp[r] |= sh < 8 ? glyph[r] << (sh * 4) : 0;
                n += w;
            }
            if (n > 7) {
                col = (pen >> 3) - 1;
                if (col >= 0 && col < 26)
                    memcpy(vram + line * 0x680 + col * 0x40, comp, 64);
                if (n == 8)
                    n = 0;
                else {
                    n -= 8;
                    memcpy(comp, alt ? gAltFontGlyphs : gFontGlyphs, 64);
                    for (r = 0; r < 16; r++)
                        comp[r] |= (8 - sh) < 8 ? glyph[r] >> ((8 - sh) * 4) : 0;
                }
            }
        }
        col = (pen + 8) / 8 - 1; // the column still being composed (the game writes it at the line's end)
        if (n && col >= 0 && col < 26)
            memcpy(vram + line * 0x680 + col * 0x40, comp, 64);
    }
}

// ---------------------------------------------------------------- the sprite font
// Names, numbers and labels the game writes with its sprite font (src/engine/sprites.c render_text_*: one 8x8 sprite
// a character, codes 1-78 = the message font's). build_sprite_oam hands us those glyphs instead of making OAM entries;
// the strings the render functions laid out are kept (slot, codes, the game's alignment) so that each one is drawn
// again whole in the message font, at its place this frame (it follows the sprites' moves).

extern const uint8_t gFontWidths[][2];
#define SPR_RUN_MAX 64
#define RUN_SKIP 0xFFFF // a string's 0xF6: a slot with no letter (it turns the kana page on / off)
static struct {
    uint8_t n, align;
    uint16_t code[SPR_RUN_MAX]; // the message font's code: a Latin one, 0x100 + a kana one, RUN_SKIP
    int16_t off[SPR_RUN_MAX]; // pen x of each character from the string's start (the game's widths)
    int16_t width;
} sRun[128];             // by first slot
static uint8_t sRunOf[128]; // slot -> first slot of its string + 1 (0: none)
static struct {
    uint8_t slot, code, pal, prio;
    int16_t x, y;
} sSpr[128];
static int sSprN;

// The sprite font's code for a text code (src/engine/sprites.c): itself up to 0x4E (the font's last), else the plain
// letter of an accented one (or ?).
uint8_t port_code_base(uint8_t code) {
    static const uint16_t from[] = {0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD,
                                    0xCE, 0xCF, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD9, 0xDA, 0xDB, 0xDC, 0xDF, 0xE0,
                                    0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE,
                                    0xEF, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF9, 0xFA, 0xFB, 0xFC, 0xA1, 0xBF};
    static const char to[] = "AAAAAAACEEEEIIIINOOOOOUUUUsaaaaaaaceeeeiiiinooooouuuu!?";
    uint32_t cp;
    int i, c;
    if (code <= 0x4E)
        return code;
    cp = code < 128 ? gPortMsgUnicode[code] : 0;
    for (i = 0; i < (int)(sizeof(from) / sizeof(from[0])); i++)
        if (from[i] == cp)
            for (c = 1; c <= 0x4E; c++)
                if (gPortMsgUnicode[c] == (uint32_t)(uint8_t)to[i])
                    return (uint8_t)c;
    return 0x46; // ?
}

// The unified text: a string's 0xF6 turns the kana page on / off (each byte has its slot, the 0xF6 an empty one); a
// kana's sprite is frame 0 (code 1, as A) with its kana code in gPortSprGlyph[slot] (port_kana.c), drawn here as the
// message font's 0x100 + that code.
extern const uint8_t gPortKanaWidths[][2];
extern uint8_t gPortSprGlyph[128];

static unsigned spr_code(int k) {
    return sSpr[k].code == 1 && sSpr[k].slot < 128 && gPortSprGlyph[sSpr[k].slot] ? 0x100u | gPortSprGlyph[sSpr[k].slot]
                                                                                   : sSpr[k].code;
}

// The run's letter a sprite shows (the sprite font has no accents: the plain letter).
static int run_shows(unsigned code, int k) {
    return code >= 0x100 ? code == spr_code(k) : port_code_base((uint8_t)code) == sSpr[k].code && spr_code(k) < 0x100;
}

static int run_width(unsigned code) {
    return code == RUN_SKIP ? 0 : code >= 0x100 ? gPortKanaWidths[code & 0xFF][0] : gFontWidths[code][0];
}

void port_sprite_text_run(const uint8_t *str, uint32_t slot, uint32_t x, uint32_t width, uint32_t align) {
    int i, pen = 0, kana = 0;
    (void)x, (void)width;
    if (slot >= 128)
        return;
    for (i = 0; str[i] != 0xFE && i < SPR_RUN_MAX && slot + i < 128; i++) {
        if (str[i] == 0xF6)
            kana ^= 1;
        sRun[slot].code[i] = str[i] == 0xF6 ? RUN_SKIP : kana ? 0x100u | str[i] : str[i];
        sRun[slot].off[i] = (int16_t)pen;
        sRunOf[slot + i] = (uint8_t)(slot + 1);
        pen += run_width(sRun[slot].code[i]);
    }
    sRun[slot].n = (uint8_t)i, sRun[slot].align = (uint8_t)align, sRun[slot].width = (int16_t)pen;
}

// Sprites the text layer draws on, by frame (frame table 0): hook 1 = the pre-battle Rubberobo Medal prompt (0x700),
// its top-left this frame (src/engine/oam.c build_sprite_oam). Lines and icons with spr / bg 4 follow it.
static const struct { uint16_t frame; uint8_t hook; } sSprFrames[] = {{0x700, 1}};

void port_sprite_frame(uint32_t frame, int32_t x, int32_t y) {
    int k;
    for (k = 0; k < (int)(sizeof sSprFrames / sizeof sSprFrames[0]); k++)
        if (sSprFrames[k].frame == frame) {
            sSprHook[sSprFrames[k].hook].x = (int16_t)x, sSprHook[sSprFrames[k].hook].y = (int16_t)y;
            sSprHook[sSprFrames[k].hook].sy = 64, sSprHook[sSprFrames[k].hook].shown = 1;
        }
}

void port_sprite_text_begin(void) {
    int k;
    sSprN = 0;
    for (k = 0; k < (int)(sizeof sSprFrames / sizeof sSprFrames[0]); k++)
        sSprHook[sSprFrames[k].hook].shown = 0; // shown again if build_sprite_oam meets it
}

int port_sprite_text(uint32_t slot, int32_t x, int32_t y, uint32_t code, uint32_t pal, uint32_t prio) {
    if (!msg_hd() || sSprN >= 128 || !code || code > 78)
        return 0;
    sSpr[sSprN].slot = (uint8_t)slot, sSpr[sSprN].code = (uint8_t)code, sSpr[sSprN].pal = (uint8_t)pal;
    sSpr[sSprN].prio = (uint8_t)prio;
    sSpr[sSprN].x = (int16_t)x, sSpr[sSprN].y = (int16_t)y;
    sSprN++;
    return 1;
}

// ---------------------------------------------------------------- numbers
// The game's numbers in digit tiles (src/engine/common.c draw_number_bgcnt, draw_number_tall_bgcnt,
// fill_tilemap_pair_or_divide): each call reports its cells and value; the number is drawn while those cells still
// hold what the call wrote, if the screen up has a style for that digit set (PortUiNumber), whose tiles it blanked.
static float styled_width(int font, const char *text, float scale, const struct PortUiStyle *st);
static void draw_styled(SDL_Renderer *r, int font, const char *text, float x, float y, float scale,
                        const struct PortUiStyle *st, int pal, int bg);
#define NUM_MAX 64
static struct {
    uintptr_t addr; // first cell
    uint8_t n, rows;
    uint16_t tile, pal;
    char text[8];
    uint16_t cell[2][8];
    uint8_t left; // written from its first cell (draw_number's width <= 0): drawn from there
} sNum[NUM_MAX];
static int sNumN;

static const struct PortUiNumber *number_style(int tile);

// Returns 1 when a translation's art moved this row of digits (row_dy): the caller then puts back the cells it
// wrote, so the art under them (the save screen's bars) stays; the digits are drawn row_dy px lower.
int port_ui_number(const volatile uint16_t *first, uint32_t n, uint32_t rows, uint32_t value, uint32_t digits,
                   uint32_t tile) {
    const struct PortUiNumber *st;
    int i, k, j, pad = (int)(digits >> 8 & 7); // digits bits 8-10: zero-padded to that many (minutes "05")
    int left = (int)(digits >> 11 & 1);         // bit 11: left-aligned (the game writes it from its first cell)
    char buf[8];
    digits &= 0xFF;
    if (n > 8 || rows > 2 || !n)
        return 0;
    for (i = 0; i < sNumN && sNum[i].addr != (uintptr_t)first; i++)
        ;
    if (i == sNumN) {
        if (sNumN == NUM_MAX) // the oldest goes
            memmove(&sNum[0], &sNum[1], sizeof sNum[0] * --sNumN), i = sNumN;
        sNumN++;
    }
    sNum[i].addr = (uintptr_t)first, sNum[i].n = (uint8_t)n, sNum[i].rows = (uint8_t)rows;
    sNum[i].tile = (uint16_t)(tile & 0x3FF), sNum[i].pal = (uint16_t)(tile >> 12), sNum[i].left = (uint8_t)left;
    if (value == 0xFFFFFFFFu)
        strcpy(sNum[i].text, "--");
    else {
        uint32_t m = 1;
        for (k = 0; k < (int)digits && k < 6; k++)
            m *= 10;
        value %= m;
        j = 0;
        do
            buf[j++] = (char)('0' + value % 10), value /= 10;
        while ((value || j < pad) && j < 7);
        for (k = 0; k < j; k++)
            sNum[i].text[k] = buf[j - 1 - k];
        sNum[i].text[j] = 0;
    }
    for (k = 0; k < (int)rows; k++)
        for (j = 0; j < (int)n; j++)
            sNum[i].cell[k][j] = first[k * 32 + j];
    st = gPortUiOriginal ? NULL : number_style((int)(tile & 0x3FF));
    return st && st->row_dy[((uintptr_t)first - 0x06000000) % 0x800 / 64 & 31] != 0.0f;
}

void port_ui_number_cells(const volatile uint16_t *first, uint32_t n) { // the cells the caller put back
    int i, j;
    for (i = 0; i < sNumN; i++)
        if (sNum[i].addr == (uintptr_t)first)
            for (j = 0; j < (int)n && j < 8; j++)
                sNum[i].cell[0][j] = first[j];
}

static const struct PortUiNumber *number_style(int tile) {
    int i, k;
    for (i = 0; i < gPortUiScreenCount; i++)
        if (sActive >> i & 1)
            for (k = 0; k < gPortUiScreens[i].nnumbers; k++)
                if (gPortUiScreens[i].numbers[k].tile == tile)
                    return &gPortUiScreens[i].numbers[k];
    return NULL;
}

static int number_blends(int tile) { // the number's screen follows the layers (PortUiScreen.blend)
    int i, k;
    for (i = 0; i < gPortUiScreenCount; i++)
        if (sActive >> i & 1)
            for (k = 0; k < gPortUiScreens[i].nnumbers; k++)
                if (gPortUiScreens[i].numbers[k].tile == tile)
                    return gPortUiScreens[i].blend;
    return 0;
}

static Uint8 layer_alpha(int bg, int x, int y);
static SDL_Rect sClip; // the game's picture (port_text_draw)

static void draw_numbers(SDL_Renderer *r, float ox, float oy, float scale) {
    int i, k, j, bg;
    for (i = 0; i < sNumN; i++) {
        const volatile uint16_t *first = (const volatile uint16_t *)sNum[i].addr;
        const struct PortUiNumber *st = number_style(sNum[i].tile);
        int same = 1, font, cell, hofs, vofs;
        float w;
        // only the digits' cells (right-aligned, one a digit): the blank ones left of them may take other art (the
        // Medapart detail's Chain Reaction icon over the POWER field's first cell)
        int used = (int)strlen(sNum[i].text) < sNum[i].n ? (int)strlen(sNum[i].text) : sNum[i].n;
        for (k = 0; k < sNum[i].rows; k++)
            for (j = sNum[i].n - used; j < sNum[i].n; j++)
                same &= first[k * 32 + j] == sNum[i].cell[k][j];
        if (!same) { // overwritten: forget it
            memmove(&sNum[i], &sNum[i + 1], sizeof sNum[0] * (sNumN - i - 1));
            sNumN--, i--;
            continue;
        }
        if (!st)
            continue;
        for (bg = 0; bg < 4; bg++) // the BG whose screen block holds the cells
            if ((REG16(0x04000000) >> (8 + bg) & 1) &&
                (sNum[i].addr - 0x06000000) / 0x800 == (REG16(0x04000008 + 2 * bg) >> 8 & 31))
                break;
        if (bg == 4)
            continue;
        cell = (int)((sNum[i].addr - 0x06000000) % 0x800 / 2);
        hofs = REG16(0x04000010 + 4 * bg) & 511, vofs = REG16(0x04000012 + 4 * bg) & 511;
        if ((cell & 31) * 8 - hofs < -256) // the layer wraps (a small negative scroll reads as 512 - n)
            hofs -= 512;
        if ((cell >> 5) * 8 - vofs < -256)
            vofs -= 512;
        font = st->font < gPortFontCount && st->font < 8 ? st->font : PORT_FONT_UI;
        w = styled_width(font, sNum[i].text, scale, &st->st);
        if (number_blends(sNum[i].tile)) { // under a window in front (the shop list's "Are you all set?"): cut at
            // the first row it covers, as the game's tiles are
            int cx = ((cell & 31) + sNum[i].n) * 8 - 4 - hofs, top = (cell >> 5) * 8 - vofs, k;
            for (k = 0; k < 8 * sNum[i].rows && layer_alpha(bg, cx, top + k); k++)
                ;
            if (k == 0)
                continue;
            if (k < 8 * sNum[i].rows) {
                SDL_Rect cut = sClip;
                int bottom = (int)(oy + (top + k) * scale + 0.5f);
                if (bottom < cut.y + cut.h)
                    cut.h = bottom - cut.y;
                SDL_RenderSetClipRect(r, &cut);
            }
            sAlpha = layer_alpha(bg, cx, top);
        }
        draw_styled(r, font, sNum[i].text,
                    st->col_center[cell & 31] ? ox + (st->col_center[cell & 31] - hofs) * scale - w / 2
                    : sNum[i].left ? ox + ((cell & 31) * 8 + st->right - hofs) * scale
                                   : ox + (((cell & 31) + sNum[i].n) * 8 - st->right - hofs) * scale - w,
                    oy + ((cell >> 5) * 8 + st->dy + st->row_dy[cell >> 5 & 31] - vofs) * scale,
                    scale, &st->st, sNum[i].pal * 16, bg);
        sAlpha = 255;
        SDL_RenderSetClipRect(r, &sClip);
    }
}

// ---------------------------------------------------------------- drawing

static SDL_Color live_colour(int pal_index, int bg) {
    uint16_t c = REG16(0x05000000 + 2 * pal_index);
    int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    uint16_t bldcnt = REG16(0x04000050);
    int evy = REG16(0x04000054) & 31, mode = bldcnt >> 6 & 3;
    SDL_Color out;
    if (evy > 16)
        evy = 16;
    if ((bldcnt >> bg & 1) && mode == 2) {
        r += (31 - r) * evy / 16, g += (31 - g) * evy / 16, b += (31 - b) * evy / 16;
    } else if ((bldcnt >> bg & 1) && mode == 3) {
        r -= r * evy / 16, g -= g * evy / 16, b -= b * evy / 16;
    }
    out.r = (Uint8)(r * 255 / 31), out.g = (Uint8)(g * 255 / 31), out.b = (Uint8)(b * 255 / 31), out.a = 255;
    return out;
}

static const struct PortGlyph *glyph(const struct PortFont *f, unsigned cp) {
    int i;
    if (cp < (unsigned)f->count && f->glyphs[cp].cp == cp) // the message fonts are indexed by code
        return &f->glyphs[cp];
    for (i = 0; i < f->count; i++)
        if (f->glyphs[i].cp == cp)
            return &f->glyphs[i];
    return NULL;
}

// Next code point of a UTF-8 string.
static unsigned utf8_next(const char **p) {
    const unsigned char *s = (const unsigned char *)*p;
    unsigned cp;
    if (s[0] < 0x80)
        cp = s[0], *p += 1;
    else if ((s[0] & 0xE0) == 0xC0)
        cp = (s[0] & 31u) << 6 | (s[1] & 63u), *p += 2;
    else if ((s[0] & 0xF0) == 0xE0)
        cp = (s[0] & 15u) << 12 | (s[1] & 63u) << 6 | (s[2] & 63u), *p += 3;
    else
        cp = '?', *p += 1;
    return cp;
}

static SDL_Texture *atlas(SDL_Renderer *r, int font) {
    const struct PortFont *f;
    font = fmap(font);
    f = &gPortFonts[fmap(font)];
    if (!sAtlas[font]) {
        int i, n = f->w * f->h;
        Uint32 *px = SDL_malloc(n * 4);
        for (i = 0; i < n; i++)
            px[i] = (Uint32)((f->atlas[i >> 1] >> (i & 1) * 4 & 15) * 17) << 24 | 0xFFFFFF;
        sAtlas[font] = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, f->w, f->h);
        SDL_UpdateTexture(sAtlas[font], NULL, px, f->w * 4);
        SDL_SetTextureBlendMode(sAtlas[font], SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(sAtlas[font], f->pixel ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
        SDL_free(px);
    }
    return sAtlas[font];
}

// One glyph with its pen at (x, y) on the baseline, in window pixels; returns the advance in GBA pixels * scale.
// FONT_GBA: the game's own message font (gFontGlyphs / gFontWidths in the image: the player's ROM), for the PC
// screens' texts with the game's text (Text: GBA). A glyph is 8 x 16 (two 4bpp tiles); 1 is the paper and 2-15 the
// ink's coverage (the game blends them to the window's colours), drawn as the ink at that alpha, on the GBA's
// pixel grid. The pen's y is the HD faces' baseline: the glyphs stand on their row 11.
#define FONT_GBA (-100)
#define GBA_BASE 11

static int gba_code(unsigned cp) {
    int code;
    for (code = 0; code < 128; code++)
        if (gPortMsgUnicode[code] == cp)
            return code;
    return -1;
}

static float gba_glyph(SDL_Renderer *r, unsigned cp, float x, float y, float s, float sx, SDL_Color c);

// The two the game's font has not, from its own: ';' is ':' over ',', '+' is '-' with a stroke across.
static float gba_composed(SDL_Renderer *r, unsigned cp, float x, float y, float s, float sx, SDL_Color c) {
    int code = gba_code('-'), gx, gy, row = -1, c0 = 8, c1 = -1;
    float w;
    if (cp == ';') {
        w = gba_glyph(r, ',', x, y, s, sx, c);
        return SDL_max(w, gba_glyph(r, ':', x, y, s, sx, c));
    }
    w = gba_glyph(r, '-', x, y, s, sx, c);
    if (!r || code < 0)
        return w;
    int vmax = 2;
    for (gy = 0; gy < 16; gy++) // the dash's darkest shade (not always 15)
        for (gx = 0; gx < 8; gx++)
            vmax = SDL_max(vmax, gFontGlyphs[code * 64 + (gy >> 3) * 32 + (gy & 7) * 4 + (gx >> 1)] >> (gx & 1) * 4 & 15);
    for (gy = 0; gy < 16; gy++) // its first row in that shade and the row's ends
        for (gx = 0; gx < 8; gx++)
            if ((gFontGlyphs[code * 64 + (gy >> 3) * 32 + (gy & 7) * 4 + (gx >> 1)] >> (gx & 1) * 4 & 15) == vmax) {
                row = row < 0 ? gy : row;
                if (gy == row)
                    c0 = SDL_min(c0, gx), c1 = SDL_max(c1, gx);
            }
    if (row >= 0) {
        SDL_FRect f = {SDL_floorf(x + 0.5f) + (c0 + c1) / 2 * s * sx,
                       SDL_floorf(y / s + 0.5f) * s - (GBA_BASE - row + (c1 - c0) / 2) * s, s * sx,
                       (float)((c1 - c0) / 2 * 2 + 1) * s};
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, (Uint8)(sAlpha * (vmax - 1) / 14));
        SDL_RenderFillRectF(r, &f);
    }
    return w;
}

// A kana's code in the J font (port_kana.c's gPortKanaUnicode), -1 when cp is none.
static int gba_kana_code(unsigned cp) {
    extern const uint32_t gPortKanaUnicode[256];
    int i;
    if (cp < 0x3000)
        return -1;
    for (i = 0; i < 256; i++)
        if (gPortKanaUnicode[i] == cp)
            return i;
    return -1;
}

static float gba_glyph(SDL_Renderer *r, unsigned cp, float x, float y, float s, float sx, SDL_Color c) {
    extern const uint8_t gPortKanaWidths[][2], gPortKanaGlyphs[];
    int code = gba_code(cp == '|' ? ' ' : cp), gx, gy, kana = 0;
    const uint8_t *glyphs = gFontGlyphs;
    float top;
    if (code < 0 && (code = gba_kana_code(cp)) >= 0) // the kana page's letters: the J font's (unified text)
        kana = 1, glyphs = gPortKanaGlyphs;
    if (code < 0) { // Japanese punctuation neither GBA font has: the Latin one (、。：（）× ; … as three dots)
        static const unsigned from[] = {0x3001, 0x3002, 0xFF1A, 0xFF08, 0xFF09, 0xD7}, to[] = {',', '.', ':', '(', ')', 'x'};
        int i;
        if (cp == 0x2026) {
            float w = 0;
            for (i = 0; i < 3; i++)
                w += gba_glyph(r, '.', x + w, y, s, sx, c);
            return w;
        }
        for (i = 0; i < (int)(sizeof from / sizeof from[0]); i++)
            if (cp == from[i])
                return gba_glyph(r, to[i], x, y, s, sx, c);
    }
    if (code < 0)
        return cp == ';' || cp == '+' ? gba_composed(r, cp, x, y, s, sx, c) : 0;
    if (r) {
        x = SDL_floorf(x + 0.5f);
        top = SDL_floorf(y / s + 0.5f) * s - GBA_BASE * s;
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        for (gy = 0; gy < 16; gy++)
            for (gx = 0; gx < 8; gx++) {
                int v = glyphs[code * 64 + (gy >> 3) * 32 + (gy & 7) * 4 + (gx >> 1)] >> (gx & 1) * 4 & 15;
                SDL_FRect f;
                if (v < 2)
                    continue;
                f = (SDL_FRect){x + gx * s * sx, top + gy * s, s * sx, s};
                SDL_SetRenderDrawColor(r, c.r, c.g, c.b, (Uint8)(sAlpha * (v - 1) / 14));
                SDL_RenderFillRectF(r, &f);
            }
    }
    return (kana ? gPortKanaWidths[code][0] : gFontWidths[code][0]) * s * sx;
}

// A character's advance in GBA pixels.
static float glyph_adv(int font, unsigned cp) {
    const struct PortGlyph *g;
    if (font == FONT_GBA)
        return gba_glyph(NULL, cp, 0, 0, 1, 1, (SDL_Color){0, 0, 0, 0});
    g = glyph(&gPortFonts[fmap(font)], cp);
    return g ? g->adv / gPortFonts[fmap(font)].bake : 0;
}

static float draw_glyph(SDL_Renderer *r, int font, unsigned cp, float x, float y, float scale, float sx, SDL_Color c) {
    if (font == FONT_GBA)
        return gba_glyph(r, cp, x, y, scale, sx, c);
    {
    const struct PortFont *f = &gPortFonts[fmap(font)];
    const struct PortGlyph *g = glyph(f, cp);
    float k = scale / f->bake;
    SDL_Texture *t;
    if (!g)
        return 0;
    if (g->w) {
        SDL_Rect src = {g->x, g->y, g->w, g->h};
        SDL_FRect dst = {x + g->ox * k * sx, y + g->oy * k, g->w * k * sx, g->h * k};
        t = atlas(r, font);
        SDL_SetTextureColorMod(t, c.r, c.g, c.b);
        SDL_SetTextureAlphaMod(t, sAlpha);
        SDL_RenderCopyF(r, t, &src, &dst);
    }
    return g->adv * k * sx;
    }
}

static void draw_string(SDL_Renderer *r, int font, const char *text, float x, float y, float scale, SDL_Color c) {
    while (*text) {
        unsigned cp = utf8_next(&text), code;
        if (gPortFonts[fmap(font)].by_code) { // the message fonts are indexed by the game's text code
            for (code = 0; code < 128 && gPortMsgUnicode[code] != cp; code++)
                ;
            cp = code;
        }
        x += draw_glyph(r, font, cp, x, y, scale, 1, c);
    }
}

// ---------------------------------------------------------------- the first-run screen (port_first_run.c)
// Text before the game runs: fixed colours, no palette. face: PORT_FR_TITLE, _MENU, _MSG (the options' faces);
// scale: window pixels per GBA pixel; align 0 left, 1 centre, 2 right of x; a rim (rim.a > 0) one face pixel out.
static int fr_font(int face) {
    int f = face == PORT_FR_TITLE ? gPortFontTitle : face == PORT_FR_MENU ? gPortFontMenu : fmap(gPortFontMsgU);
    return f >= 0 ? f : PORT_FONT_UI;
}

float port_fr_width(int face, const char *text, float scale) {
    int font = fr_font(face);
    const struct PortFont *f = &gPortFonts[fmap(font)];
    float w = 0;
    while (*text) {
        const struct PortGlyph *g = glyph(f, utf8_next(&text));
        if (g)
            w += g->adv * scale / f->bake;
    }
    return w;
}

float port_fr_text(SDL_Renderer *r, int face, const char *text, float x, float y, float scale, SDL_Color ink,
                   SDL_Color rim, int align) {
    int font = fr_font(face), pass;
    float w = port_fr_width(face, text, scale), d = 0.5f * scale;
    lang_textures();
    sAlpha = 255;
    x -= align == 1 ? w / 2 : align == 2 ? w : 0;
    for (pass = rim.a ? 0 : 8; pass < 9; pass++) {
        const char *p = text;
        float gx = x + (pass < 8 ? (float)((int[]){-1, 0, 1, -1, 1, -1, 0, 1})[pass] * d : 0);
        float gy = y + (pass < 8 ? (float)((int[]){-1, -1, -1, 0, 0, 1, 1, 1})[pass] * d : 0);
        while (*p)
            gx += draw_glyph(r, font, utf8_next(&p), gx, gy, scale, 1, pass < 8 ? rim : ink);
    }
    return w;
}

// Colour index (0: transparent) BG bg shows at GBA (x, y) of the screen (mode 0 text BGs).
static int bg_pixel(int bg, int x, int y) {
    uint16_t cnt = REG16(0x04000008 + 2 * bg), e;
    int px, py, size, blk, tx, ty;
    uint32_t cb;
    size = cnt >> 14;
    px = (x + (REG16(0x04000010 + 4 * bg) & 511)) & (size & 1 ? 511 : 255);
    py = (y + (REG16(0x04000012 + 4 * bg) & 511)) & (size & 2 ? 511 : 255);
    blk = size == 1 ? px >> 8 : size == 2 ? py >> 8 : size == 3 ? (px >> 8) + (py >> 8) * 2 : 0;
    e = *(volatile uint16_t *)(uintptr_t)(0x06000000 + ((cnt >> 8 & 31) + blk) * 0x800 +
                                          ((py & 255) / 8 * 32 + (px & 255) / 8) * 2);
    tx = e & 0x400 ? 7 - (px & 7) : px & 7, ty = e & 0x800 ? 7 - (py & 7) : py & 7;
    cb = 0x06000000 + (cnt >> 2 & 3) * 0x4000;
    if (cnt & 0x80)
        return *(volatile uint8_t *)(uintptr_t)(cb + (e & 0x3FF) * 64 + ty * 8 + tx);
    {
        uint8_t b = *(volatile uint8_t *)(uintptr_t)(cb + (e & 0x3FF) * 32 + ty * 4 + tx / 2);
        return tx & 1 ? b >> 4 : b & 15;
    }
}

// How much of an item of BG bg at GBA (x, y) shows (0-255), as the GBA draws that BG's pixel there: hidden by a BG in
// front of it that has a pixel there (seen through it, in its weight, when the two blend), or blended in its own
// weight (EVA) when it is the blend's first target.
static Uint8 layer_alpha(int bg, int x, int y) {
    uint16_t disp = REG16(0x04000000), bldcnt = REG16(0x04000050), bld = REG16(0x04000052);
    int mode = bldcnt >> 6 & 3, eva = bld & 31, evb = bld >> 8 & 31, b, prio = REG16(0x04000008 + 2 * bg) & 3;
    if (eva > 16)
        eva = 16;
    if (evb > 16)
        evb = 16;
    if (x < 0 || y < 0 || x >= 240 || y >= 160 || (disp & 7))
        return 255;
    for (b = 0; b < 4; b++) {
        int p = REG16(0x04000008 + 2 * b) & 3;
        if (b == bg || !(disp >> (8 + b) & 1) || p > prio || (p == prio && b > bg) || !bg_pixel(b, x, y))
            continue;
        if (mode == 1 && (bldcnt >> b & 1) && (bldcnt >> (8 + bg) & 1))
            return (Uint8)(255 * evb / 16);
        return 0;
    }
    if (mode == 1 && (bldcnt >> bg & 1))
        return (Uint8)(255 * eva / 16);
    return 255;
}

// Button icons tied to tiles. They keep their own colours; the brightness fade is applied (darken: colour mod;
// brighten: the icon again, added in white).
static void draw_key(SDL_Renderer *r, int slot, const char *text, float cx, float cy, float ox, float oy, float s);

// The GBA key an icon stands for (its slot in port_options.h's order: A B SELECT START RIGHT LEFT UP DOWN R L), -1:
// none (the pad, the triggers).
static int icon_key_slot(int icon) {
    static const char *const kSlots[10] = {"A_Button", "B_Button", "Minus_Button", "Plus_Button", 0, 0, 0, 0,
                                           "R_Button", "L_Button"};
    int k;
    for (k = 0; k < 10; k++)
        if (kSlots[k] && !strcmp(gPortIconNames[icon], kSlots[k]))
            return k;
    return -1;
}

// With the keyboard's icons: the player's own key (as remapped) on a cap in the icon's rectangle (window px) instead
// of the pack's picture of the default key. 0: not a key's icon (drawn as before).
static int key_icon(SDL_Renderer *r, int icon, float x, float y, float w, float h) {
    int slot;
    float ks;
    if (port_icon_set() != 3 || (slot = icon_key_slot(icon)) < 0)
        return 0;
    ks = h * 0.8f / 11; // the cap 11 units high
    draw_key(r, slot, NULL, (x + w / 2) / ks, (y + h / 2) / ks, 0, 0, ks);
    return 1;
}

static void draw_icons(SDL_Renderer *r, const struct PortUiScreen *s, float ox, float oy, float scale) {
    int i, k;
    if (port_icon_set() == PORT_ICONS_GBA)
        return; // the game's own icons are in the tiles
    uint16_t bldcnt = REG16(0x04000050);
    int evy = REG16(0x04000054) & 31, mode = bldcnt >> 6 & 3;
    if (evy > 16)
        evy = 16;
    if (!sIcons) {
        sIcons = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, gPortIconAtlasW,
                                   gPortIconAtlasH);
        SDL_UpdateTexture(sIcons, NULL, gPortIconAtlas, gPortIconAtlasW * 4);
        SDL_SetTextureScaleMode(sIcons, SDL_ScaleModeLinear);
    }
    int set = port_icon_set();
    if (set < 0 || set >= gPortIconSetCount)
        set = 0; // only the Switch set baked (no --ui-icons-kenney)
    for (k = 0; k < s->nicons; k++) {
        const struct PortUiIcon *ic = &s->icons[k];
        if (ic->bg == 4) { // on a sprite (tile = its hook): at its top-left + (dx, dy)
            const struct PortIconRect *src = &gPortIcons[set * gPortIconCount + ic->icon];
            float x, y;
            if (ic->tile >= 4 || !sSprHook[ic->tile].shown)
                continue;
            x = ox + (sSprHook[ic->tile].x + ic->dx) * scale, y = oy + (sSprHook[ic->tile].y + ic->dy) * scale;
            if (!key_icon(r, ic->icon, x, y, ic->w * scale, ic->h * scale)) {
                SDL_Rect sr = {src->x, src->y, src->w, src->h};
                SDL_FRect dst = {x, y, ic->w * scale, ic->h * scale};
                SDL_SetTextureBlendMode(sIcons, SDL_BLENDMODE_BLEND);
                SDL_SetTextureColorMod(sIcons, 255, 255, 255);
                SDL_SetTextureAlphaMod(sIcons, 255);
                SDL_RenderCopyF(r, sIcons, &sr, &dst);
            }
            continue;
        }
        uint16_t cnt = REG16(0x04000008 + 2 * ic->bg);
        const volatile uint16_t *map = (const volatile uint16_t *)(uintptr_t)(0x06000000 + (cnt >> 8 & 31) * 0x800);
        int hofs = REG16(0x04000010 + 4 * ic->bg) & 511, vofs = REG16(0x04000012 + 4 * ic->bg) & 511;
        int faded = bldcnt >> ic->bg & 1;
        if (!(REG16(0x04000000) >> (8 + ic->bg) & 1))
            continue;
        for (i = 0; i < 32 * 32; i++)
            if ((map[i] & 0x3FF) == ic->tile) {
                const struct PortIconRect *src = &gPortIcons[set * gPortIconCount + ic->icon];
                if (key_icon(r, ic->icon, ox + ((i & 31) * 8 + ic->dx - hofs) * scale,
                             oy + ((i >> 5) * 8 + ic->dy - vofs) * scale, ic->w * scale, ic->h * scale))
                    break;
                SDL_Rect sr = {src->x, src->y, src->w, src->h};
                SDL_FRect dst = {ox + ((i & 31) * 8 + ic->dx - hofs) * scale, oy + ((i >> 5) * 8 + ic->dy - vofs) * scale,
                                 ic->w * scale, ic->h * scale};
                Uint8 m = (Uint8)(faded && mode == 3 ? 255 - 255 * evy / 16 : 255);
                if (s->blend)
                    sAlpha = layer_alpha(ic->bg, (i & 31) * 8 + (int)(ic->dx + ic->w / 2) - hofs,
                                         (i >> 5) * 8 + (int)(ic->dy + ic->h / 2) - vofs);
                SDL_SetTextureBlendMode(sIcons, SDL_BLENDMODE_BLEND);
                SDL_SetTextureColorMod(sIcons, m, m, m);
                SDL_SetTextureAlphaMod(sIcons, sAlpha);
                SDL_RenderCopyF(r, sIcons, &sr, &dst);
                if (faded && mode == 2 && evy) {
                    SDL_SetTextureBlendMode(sIcons, SDL_BLENDMODE_ADD);
                    SDL_SetTextureColorMod(sIcons, 255, 255, 255);
                    SDL_SetTextureAlphaMod(sIcons, (Uint8)(sAlpha * evy / 16));
                    SDL_RenderCopyF(r, sIcons, &sr, &dst);
                }
                SDL_SetTextureAlphaMod(sIcons, 255);
                sAlpha = 255;
                break;
            }
    }
}

// The texts tied to tiles: found on the screen's BG this frame.
static void draw_anchors(SDL_Renderer *r, const struct PortUiScreen *s, float ox, float oy, float scale) {
    uint16_t cnt = REG16(0x04000008 + 2 * s->bg);
    const volatile uint16_t *map = (const volatile uint16_t *)(uintptr_t)(0x06000000 + (cnt >> 8 & 31) * 0x800);
    int i, k, hofs = REG16(0x04000010 + 4 * s->bg) & 511, vofs = REG16(0x04000012 + 4 * s->bg) & 511;
    for (k = 0; k < s->nanchors; k++) {
        const struct PortUiAnchor *a = &s->anchors[k];
        int font = a->font < gPortFontCount ? a->font : PORT_FONT_UI;
        float size = a->cap / gPortFonts[fmap(font)].cap;
        for (i = 0; i < 32 * 32; i++)
            if ((map[i] & 0x3FF) == a->tile) {
                float x = ox + ((i & 31) * 8 + a->dx - hofs) * scale, y = oy + ((i >> 5) * 8 + a->dy - vofs) * scale;
                draw_string(r, font, a->text, x, y, scale * size, live_colour((map[i] >> 12) * 16 + a->ink, s->bg));
                break;
            }
    }
}

// A dark outline all round (contrast with busy backgrounds), heavier towards bottom-right: offsets in GBA pixels.
static const float sOutline[9][2] = {{-0.4f, -0.4f}, {0, -0.4f}, {0.4f, -0.4f}, {-0.4f, 0}, {0.4f, 0},
                                     {-0.4f, 0.4f}, {0, 0.4f}, {0.4f, 0.4f}, {0.6f, 0.6f}};

static SDL_Color outline_colour(int pal_index, int bg) {
    SDL_Color c = live_colour(pal_index, bg);
    c.r = c.r * 3 / 10, c.g = c.g * 3 / 10, c.b = c.b * 3 / 10; // darker than the palette's darkest
    return c;
}

// A glyph filled with the line's rows of colour: the atlas cut in bands, one per fill row.
static float draw_glyph_grad(SDL_Renderer *r, int font, unsigned cp, float x, float y, float scale,
                             const struct PortUiStyle *l, int pal, int bg) {
    const struct PortFont *f = &gPortFonts[fmap(font)];
    const struct PortGlyph *g = glyph(f, cp);
    float k = scale / f->bake;
    SDL_Texture *t;
    int j0, j1, row, next;
    if (!g)
        return 0;
    if (g->w) {
        t = atlas(r, font);
        for (j0 = 0; j0 < g->h; j0 = j1) {
            // fill row of atlas row j: 0 at the capitals' top, ngrad - 1 at the baseline
            row = (int)((f->cap + (g->oy + j0 + 0.5f) / f->bake) / f->cap * l->ngrad);
            row = row < 0 ? 0 : row >= l->ngrad ? l->ngrad - 1 : row;
            for (j1 = j0 + 1; j1 < g->h; j1++) {
                next = (int)((f->cap + (g->oy + j1 + 0.5f) / f->bake) / f->cap * l->ngrad);
                next = next < 0 ? 0 : next >= l->ngrad ? l->ngrad - 1 : next;
                if (next != row)
                    break;
            }
            {
                SDL_Rect src = {g->x, g->y + j0, g->w, j1 - j0};
                SDL_FRect dst = {x + g->ox * k, y + (g->oy + j0) * k, g->w * k, (j1 - j0) * k};
                SDL_Color c = live_colour(pal + l->grad[row], bg);
                SDL_SetTextureColorMod(t, c.r, c.g, c.b);
                SDL_SetTextureAlphaMod(t, sAlpha);
                SDL_RenderCopyF(r, t, &src, &dst);
            }
        }
    }
    return g->adv * k;
}

// The art style's rim: the text at 12 points round a circle (GBA pixels).
#define RIM 0.75f
static const float sRim[12][2] = {{RIM, 0}, {0.65f, 0.375f}, {0.375f, 0.65f}, {0, RIM}, {-0.375f, 0.65f},
                                  {-0.65f, 0.375f}, {-RIM, 0}, {-0.65f, -0.375f}, {-0.375f, -0.65f}, {0, -RIM},
                                  {0.375f, -0.65f}, {0.65f, -0.375f}};

// A run of text in a style's spacing: one pass in colour c (grad: the fill rows instead); returns its width.
// scale: window pixels per GBA pixel; size: the glyphs' scale over the font's capitals (st->size / cap).
static float spaced_pass(SDL_Renderer *r, int font, const char *text, float x, float y, float scale, float size,
                         const struct PortUiStyle *st, int grad, SDL_Color c, int pal, int bg) {
    const char *p = text;
    float x0 = x;
    while (*p) {
        unsigned cp = utf8_next(&p);
        float adv;
        if (cp == ' ' && st->space >= 0) {
            x += st->space * scale;
            continue;
        }
        if (!r) {
            const struct PortGlyph *g = glyph(&gPortFonts[fmap(font)], cp);
            adv = g ? g->adv / gPortFonts[fmap(font)].bake * scale * size : 0;
        } else if (grad)
            adv = draw_glyph_grad(r, font, cp, x, y, scale * size, st, pal, bg);
        else
            adv = draw_glyph(r, font, cp, x, y, scale * size, 1, c);
        x += adv + (*p ? st->track * scale : 0);
    }
    return x - x0;
}

static float style_size(int font, const struct PortUiStyle *st) {
    return st->size > 0 ? st->size / gPortFonts[fmap(font)].cap : 1;
}

// Width in window pixels of text in a style.
static float styled_width(int font, const char *text, float scale, const struct PortUiStyle *st) {
    SDL_Color c = {0, 0, 0, 0};
    return spaced_pass(NULL, font, text, 0, 0, scale, style_size(font, st), st, 0, c, 0, 0);
}

// Text in the art style: the drop shadow, the rim (12 points round a circle) and the fill rows; colours from palette
// indices pal + st's.
static void draw_styled(SDL_Renderer *r, int font, const char *text, float x, float y, float scale,
                        const struct PortUiStyle *st, int pal, int bg) {
    float size = style_size(font, st);
    int k;
    if (st->drop) { // the shadow 1 px off; at (0, 0) a second rim round the first (the title's PRESS START)
        float out = st->drop_x || st->drop_y ? 1.0f : 2.0f;
        for (k = 0; k < 12; k++)
            spaced_pass(r, font, text, x + (st->drop_x + sRim[k][0] * out) * scale,
                        y + (st->drop_y + sRim[k][1] * out) * scale, scale, size, st, 0,
                        live_colour(pal + st->drop, bg), pal, bg);
    }
    for (k = 0; st->rim && k < 12; k++) // rim 0: none (plain text, as the dialogue's)
        spaced_pass(r, font, text, x + sRim[k][0] * scale, y + sRim[k][1] * scale, scale, size, st, 0,
                    live_colour(pal + st->rim, bg), pal, bg);
    spaced_pass(r, font, text, x, y, scale, size, st, 1, live_colour(0, bg), pal, bg);
}

// The words the game puts as tiles (PortUiWord), wherever the tilemap shows them this frame.
static void draw_words(SDL_Renderer *r, const struct PortUiScreen *s, float ox, float oy, float scale) {
    int k, i;
    for (k = 0; k < s->nwords; k++) {
        const struct PortUiWord *w = &s->words[k];
        uint16_t cnt = REG16(0x04000008 + 2 * w->bg);
        const volatile uint16_t *map = (const volatile uint16_t *)(uintptr_t)(0x06000000 + (cnt >> 8 & 31) * 0x800);
        int hofs = REG16(0x04000010 + 4 * w->bg) & 511, vofs = REG16(0x04000012 + 4 * w->bg) & 511;
        int font = w->font < gPortFontCount && w->font < 8 ? w->font : PORT_FONT_UI;
        uint32_t at = 0x06000000 + (cnt >> 2 & 3) * 0x4000 + w->tile * 32;
        if (!(REG16(0x04000000) >> (8 + w->bg) & 1))
            continue;
        for (i = 0; i < s->ntiles && s->tiles[i].addr != at; i++)
            ;
        if (i < s->ntiles && memcmp((void *)(uintptr_t)at, s->tiles[i].px, 32))
            continue; // the game put other art in the word's tiles (the vehicle menu's blank row over SAVE)
        for (i = 0; i < 32 * 32; i++)
            if ((map[i] & 0x3FF) == w->tile) {
                if (s->blend)
                    sAlpha = layer_alpha(w->bg, (i & 31) * 8 + (int)w->dx + 2 - hofs, (i >> 5) * 8 + (int)w->dy - 3 - vofs);
                draw_styled(r, font, w->text, ox + ((i & 31) * 8 + w->dx - hofs) * scale,
                            oy + ((i >> 5) * 8 + w->dy - vofs) * scale, scale, &w->st, (map[i] >> 12) * 16, w->bg);
                sAlpha = 255;
            }
    }
}

static void draw_lines(SDL_Renderer *r, int screen, float ox, float oy, float scale) {
    const struct PortUiScreen *s = &gPortUiScreens[screen];
    int i, hofs, vofs;
    if (!screen_still_up(s)) {
        sActive &= ~(1ull << screen);
        return;
    }
    if (s->nicons)
        draw_icons(r, s, ox, oy, scale);
    for (i = 0; i < s->nlines; i++) {
        const struct PortUiLine *l = &s->lines[i];
        int font = l->font < gPortFontCount && l->font < 8 ? l->font : PORT_FONT_UI;
        float x, y;
        if (!(REG16(0x04000000) >> (8 + l->bg) & 1))
            continue;
        if (l->mode && (l->mode == 2) != (port_icon_set() == PORT_ICONS_GBA))
            continue; // a layout for the other kind of icons
        if (l->after && l->after <= s->nicons) { // a hint: only beside its icon
            const struct PortUiIcon *ic = &s->icons[l->after - 1];
            const volatile uint16_t *map =
                (const volatile uint16_t *)(uintptr_t)(0x06000000 + (REG16(0x04000008 + 2 * ic->bg) >> 8 & 31) * 0x800);
            int c;
            for (c = 0; c < 32 * 32 && (map[c] & 0x3FF) != ic->tile; c++)
                ;
            if (c == 32 * 32)
                continue;
        }
        if (l->spr) { // on a sprite the game reports (bg 4 = OBJ: the OBJ palettes, the sprites' blend bit)
            float sx, sy, k, cy, wd = l->wide ? l->wide / 100.0f : 1.0f;
            if (l->spr > 4 || !sSprHook[l->spr - 1].shown || sSprHook[l->spr - 1].sy <= 0)
                continue;
            k = sSprHook[l->spr - 1].sy / 64.0f;
            cy = oy + sSprHook[l->spr - 1].y * scale;
            SDL_RenderGetScale(r, &sx, &sy);
            SDL_RenderSetScale(r, sx * wd, sy * k); // squashed about the sprite's centre, as its affine; stretched
            draw_styled(r, font, l->text, (ox + sSprHook[l->spr - 1].x * scale) / wd + l->x * scale,
                        cy / k + l->y * scale, scale, &l->st, 0, l->bg);
            SDL_RenderSetScale(r, sx, sy);
            continue;
        }
        hofs = REG16(0x04000010 + 4 * l->bg) & 511;
        vofs = REG16(0x04000012 + 4 * l->bg) & 511;
        x = ox + ((l->gba_x && port_icon_set() == PORT_ICONS_GBA ? l->gba_x : l->x) - hofs) * scale;
        y = oy + (l->y - vofs) * scale;
        if (s->blend)
            sAlpha = layer_alpha(l->bg, (int)l->x + 2 - hofs, (int)l->y - 3 - vofs);
        if (l->st.ngrad && l->wide) { // narrowed / stretched across (x is where it starts on screen)
            float sx, sy, wd = l->wide / 100.0f;
            SDL_RenderGetScale(r, &sx, &sy);
            SDL_RenderSetScale(r, sx * wd, sy);
            draw_styled(r, font, l->text, x / wd, y, scale, &l->st, 0, l->bg);
            SDL_RenderSetScale(r, sx, sy);
            sAlpha = 255;
            continue;
        }
        if (l->st.ngrad) {
            int pal = 0;
            if (l->cell) { // the palette the game gives that cell this frame (a highlighted row, the chosen value)
                uint16_t cnt = REG16(0x04000008 + 2 * l->bg);
                pal = (((const volatile uint16_t *)(uintptr_t)(0x06000000 + (cnt >> 8 & 31) * 0x800))[l->cell - 1]
                       >> 12) * 16;
            }
            draw_styled(r, font, l->text, x, y, scale, &l->st, pal, l->bg);
            sAlpha = 255;
            continue;
        }
        if (l->shadow) {
            SDL_Color sc = outline_colour(l->shadow, l->bg);
            int k;
            for (k = 0; k < 9; k++)
                draw_string(r, font, l->text, x + sOutline[k][0] * scale, y + sOutline[k][1] * scale, scale, sc);
        }
        draw_string(r, font, l->text, x, y, scale, live_colour(l->colour, l->bg));
        sAlpha = 255;
    }
    if (REG16(0x04000000) >> (8 + s->bg) & 1)
        draw_anchors(r, s, ox, oy, scale);
    draw_words(r, s, ox, oy, scale);
}

// The message's text lines are the window's tiles 0x14 + 2 * column (line 0) and 0x48 + 2 * column (line 1), 8x16
// cells on BG0, 208 pixels wide: find where the window put them this frame.
static void draw_message(SDL_Renderer *r, float ox, float oy, float scale) {
    uint16_t cnt = REG16(0x04000008);
    const volatile uint16_t *map = (const volatile uint16_t *)(uintptr_t)(0x06000000 + (cnt >> 8 & 31) * 0x800);
    int line, i, hofs = REG16(0x04000010) & 511, vofs = REG16(0x04000012) & 511;
    if (!(REG16(0x04000000) & 0x100) || cnt != sMsgCnt) // another BG0 (the title screen's art has a tile 0x14 too)
        return;
    for (line = 0; line < 2; line++) {
        const struct PortFont *f = &gPortFonts[fmap(PORT_FONT_MSG)];
        int cell = -1;
        float width = 0, sx = 1, x, y, big = msg_size();
        SDL_Color c;
        if (!sMsg[line].n)
            continue;
        for (i = 0; i < 32 * 32; i++)
            if ((map[i] & 0x3FF) == (line ? 0x48 : 0x14)) {
                cell = i;
                break;
            }
        if (cell < 0)
            continue;
        for (i = 0; i < sMsg[line].n; i++) { // the kana page's glyphs are 0x100 + their code (ui_text.kana_items)
            const struct PortGlyph *g = glyph(&gPortFonts[fmap(sMsg[line].alt[i] & 1 ? PORT_FONT_MSG_ALT : PORT_FONT_MSG)],
                                              sMsg[line].code[i] | (sMsg[line].alt[i] & 2 ? 0x100u : 0));
            width += g ? g->adv / f->bake * big : 0;
        }
        if (sMsg[line].x0 + width > 208) // the game wrapped by its own font's widths: narrow the line to fit
            sx = (208 - sMsg[line].x0) / width;
        // the game's capitals are rows 4-11 of the 16-pixel line: centre ours on them
        x = ox + ((cell & 31) * 8 + sMsg[line].x0 - hofs) * scale;
        y = oy + ((cell >> 5) * 8 + 8 + f->cap * big / 2 - vofs) * scale;
        c = live_colour((map[cell] >> 12) * 16 + 15, 0);
        for (i = 0; i < sMsg[line].n; i++)
            x += draw_glyph(r, sMsg[line].alt[i] & 1 ? PORT_FONT_MSG_ALT : PORT_FONT_MSG,
                            sMsg[line].code[i] | (sMsg[line].alt[i] & 2 ? 0x100u : 0), x, y, scale * big, sx, c);
    }
}

// The sprite font's glyphs this frame: whole strings where the render functions laid them out, the others one by one
// in their character's cell. Capitals centred on the game's (rows 0-6 of the 8x8 tile), colour index 15 of the
// sprite's palette.
static int sprite_shift(int slot) {
    int i;
    for (i = 0; i < gPortUiScreenCount; i++) {
        const struct PortUiScreen *s = &gPortUiScreens[i];
        if ((sActive >> i & 1) && slot >= s->spr_first && slot < s->spr_first + s->spr_count)
            return s->spr_dx;
    }
    return 0;
}

// 1 when a BG drawn in front of sprites of priority prio shows a pixel at GBA (x, y) (mode 0 text BGs): the game's
// sprite there is hidden behind it (e.g. a name panel under the message box), so its HD text must be too.
static int bg_covers(int x, int y, int prio) {
    uint16_t disp = REG16(0x04000000);
    int bg;
    if (disp & 7)
        return 0;
    for (bg = 0; bg < 4; bg++)
        if ((disp >> (8 + bg) & 1) && (REG16(0x04000008 + 2 * bg) & 3) < prio && bg_pixel(bg, x, y))
            return 1;
    return 0;
}

// How many of a sprite glyph's 8 rows (from y) show at GBA column x: the rows down to the first one a BG in front
// covers (the message box's top edge cuts the list row above it in half, as in the game).
static int glyph_rows(int x, int y, int prio) {
    int k;
    for (k = 0; k < 8; k++)
        if (bg_covers(x, y + k, prio))
            return k;
    return 8;
}

// Draws a sprite glyph cut at the rows that show (glyph_rows); returns its advance.
static float draw_glyph_cut(SDL_Renderer *r, unsigned code, float x, float y, float scale, float sx, SDL_Color c,
                            int rows, int top, float oy) {
    float adv;
    if (rows >= 8)
        return draw_glyph(r, PORT_FONT_MSG, code, x, y, scale, sx, c);
    if (rows > 0) {
        SDL_Rect cut = sClip;
        int bottom = (int)(oy + (top + rows) * scale + 0.5f);
        if (bottom < cut.y + cut.h)
            cut.h = bottom - cut.y;
        SDL_RenderSetClipRect(r, &cut);
        adv = draw_glyph(r, PORT_FONT_MSG, code, x, y, scale, sx, c);
        SDL_RenderSetClipRect(r, &sClip);
        return adv;
    }
    {
        const struct PortGlyph *g = glyph(&gPortFonts[fmap(PORT_FONT_MSG)], code);
        return g ? g->adv / gPortFonts[fmap(PORT_FONT_MSG)].bake * scale * sx : 0;
    }
}

// A screen the game puts back from a copy (the Robattle after its Status screen: robattle_backup_screen) shows its
// sprites again without laying the strings out, so the runs kept may be another screen's: a run any of whose sprites
// shows another code is rebuilt from the sprites (consecutive slots on one row, each the last one's width further on).
static void heal_sprite_runs(void) {
    uint8_t bad[128] = {0}, at[128];
    int k, s;
    memset(at, 0xFF, sizeof at);
    for (k = 0; k < sSprN; k++) {
        int slot = sSpr[k].slot, start = sRunOf[slot] - 1;
        at[slot] = (uint8_t)k;
        if (start >= 0 && (slot - start >= sRun[start].n || !run_shows(sRun[start].code[slot - start], k)))
            bad[start] = 1;
    }
    for (s = 0; s < 128; s++) {
        int start, n, pen;
        if (at[s] == 0xFF || sRunOf[s] == 0 || !bad[sRunOf[s] - 1])
            continue;
        start = s, n = 0, pen = 0;
        while (start + n < 128 && n < SPR_RUN_MAX && at[start + n] != 0xFF) {
            int k2 = at[start + n];
            if (n && (abs(sSpr[k2].y - sSpr[at[start]].y) > 1 || sSpr[k2].x - sSpr[at[start]].x != pen))
                break;
            sRun[start].code[n] = (uint16_t)spr_code(k2);
            sRun[start].off[n] = (int16_t)pen;
            sRunOf[start + n] = (uint8_t)(start + 1);
            pen += run_width(sRun[start].code[n]);
            n++;
        }
        sRun[start].n = (uint8_t)n, sRun[start].align = 0, sRun[start].width = (int16_t)pen;
        s = start + n - 1;
    }
}

static void draw_sprite_text(SDL_Renderer *r, float ox0, float oy, float scale) {
    const struct PortFont *f = &gPortFonts[fmap(PORT_FONT_MSG)];
    uint8_t done[128] = {0};
    int k, i;
    if (!(REG16(0x04000000) & 0x1000))
        return;
    heal_sprite_runs();
    for (k = 0; k < sSprN; k++) {
        int slot = sSpr[k].slot, start = sRunOf[slot] - 1;
        float ox = ox0 + sprite_shift(slot) * scale;
        float x, y = oy + (sSpr[k].y + (7 + f->cap) / 2) * scale, sx = 1;
        SDL_Color c = live_colour(256 + sSpr[k].pal * 16 + 15, 4), sc = outline_colour(256 + sSpr[k].pal * 16 + 2, 4);
        int pass, first = c.r * 3 + c.g * 6 + c.b > 1100 ? 0 : 9; // outline light text only (dark ink has a light plate)
        if (start >= 0 && slot - start < sRun[start].n && run_shows(sRun[start].code[slot - start], k)) {
            float width = 0, gx;
            if (done[start])
                continue;
            done[start] = 1;
            { // the string's line: the y most of its glyphs have (a glyph's frame may sit a pixel off the others)
                int k2, k3, best = 0;
                for (k2 = 0; k2 < sSprN; k2++) {
                    int votes = 0;
                    if (sRunOf[sSpr[k2].slot] != start + 1)
                        continue;
                    for (k3 = 0; k3 < sSprN; k3++)
                        votes += sRunOf[sSpr[k3].slot] == start + 1 && sSpr[k3].y == sSpr[k2].y;
                    if (votes > best)
                        best = votes, y = oy + (sSpr[k2].y + (7 + f->cap) / 2) * scale;
                }
            }
            for (i = 0; i < sRun[start].n; i++) {
                const struct PortGlyph *g = glyph(f, sRun[start].code[i]);
                width += g ? g->adv / f->bake : 0;
            }
            gx = sSpr[k].x - sRun[start].off[slot - start];
            if (width > sRun[start].width) // never wider than the game's string
                sx = sRun[start].width / width, width = sRun[start].width;
            if (sRun[start].align == 0)
                gx += (sRun[start].width - width) / 2;
            else if (sRun[start].align == 2)
                gx += sRun[start].width - width;
            for (pass = first; pass < 10; pass++) { // the outline (like the game's dark rim), then the text
                float dx = pass < 9 ? sOutline[pass][0] * scale : 0, dy = pass < 9 ? sOutline[pass][1] * scale : 0;
                float at = gx; // GBA x of the glyph: each one hidden where a BG in front covers it (a price under
                               // the shop's Yes / No window shows only its first characters, as in the game)
                x = ox + gx * scale + dx;
                for (i = 0; i < sRun[start].n; i++) {
                    const struct PortGlyph *g = glyph(f, sRun[start].code[i]);
                    float adv = g ? g->adv / f->bake * sx : 0;
                    x += draw_glyph_cut(r, sRun[start].code[i], x, y + dy, scale, sx, pass < 9 ? sc : c,
                                        glyph_rows((int)(at + adv / 2), sSpr[k].y, sSpr[k].prio), sSpr[k].y, oy);
                    at += adv;
                }
            }
        } else {
            unsigned code = spr_code(k);
            const struct PortGlyph *g = glyph(f, code);
            float adv = g ? g->adv / f->bake : 0;
            int rows = glyph_rows(sSpr[k].x + 3, sSpr[k].y, sSpr[k].prio);
            x = ox + (sSpr[k].x + (run_width(code) - adv) / 2) * scale;
            for (pass = first; pass < 10; pass++)
                draw_glyph_cut(r, code, x + (pass < 9 ? sOutline[pass][0] * scale : 0),
                               y + (pass < 9 ? sOutline[pass][1] * scale : 0), scale, 1, pass < 9 ? sc : c, rows,
                               sSpr[k].y, oy);
        }
    }
}

// The name entry's letter grid (src/menu/name_entry.c) in the dialogue's face the options chose, as the name typed
// above it: while port_name_grid_hd() the game blanks the grid's tiles and reports each letter here (its cell's
// middle x2, the baseline, the codes: a Latin code, 0x100 + a kana code, 0x200 / 0x201 the ゛ / ゜ keys), every time
// it draws a page. Ink: the art's dark blue (BG palette 2, 14); a Latin glyph wider than its cell is narrowed to fit,
// a kana one made smaller (both ways: a narrowed kana reads badly).
#define GRID_MAX 96
static struct {
    int16_t x2, base;
    uint16_t code[3];
    uint8_t n;
} sGrid[GRID_MAX];
static int sGridN;

int port_name_grid_hd(void) {
    return msg_hd();
}

// The kana pages in HD too: the dialogue's face has the kana page's glyphs (ui_text.py kana_items, from the
// --ui-kana-* fonts); without them the kana pages keep the grid's art.
int port_name_grid_kana(void) {
    const struct PortGlyph *g;
    if (!msg_hd())
        return 0;
    g = glyph(&gPortFonts[fmap(PORT_FONT_MSG)], 0x101); // ア
    return g && g->w;
}

void port_name_grid_begin(void) {
    sGridN = 0;
}

void port_name_grid_cell(int x2, int base, const uint16_t *codes, int n) {
    int i;
    if (sGridN >= GRID_MAX || n < 1 || n > 3)
        return;
    sGrid[sGridN].x2 = (int16_t)x2, sGrid[sGridN].base = (int16_t)base, sGrid[sGridN].n = (uint8_t)n;
    for (i = 0; i < n; i++)
        sGrid[sGridN].code[i] = codes[i];
    sGridN++;
}

static void draw_name_grid(SDL_Renderer *r, float ox, float oy, float scale) {
    const struct PortFont *f = &gPortFonts[fmap(PORT_FONT_MSG)];
    SDL_Color c;
    int k, i;
    if (!sGridN || !msg_hd() || !(REG16(0x04000000) & 0x200) || REG16(0x0400000A) != 0x1F05)
        return;
    c = live_colour(2 * 16 + 14, 1);
    for (k = 0; k < sGridN; k++) {
        float w = 0, sx = 1, sk = 1, x;
        int kana = 0;
        for (i = 0; i < sGrid[k].n; i++) {
            const struct PortGlyph *g = glyph(f, sGrid[k].code[i]);
            w += g ? g->adv / f->bake : 0;
            kana |= sGrid[k].code[i] >= 0x100;
        }
        if (w > 7.0f * sGrid[k].n) { // a cell is 8 px: 1 px between letters
            if (kana)
                sk = 7.0f * sGrid[k].n / w;
            else
                sx = 7.0f * sGrid[k].n / w;
            w = 7.0f * sGrid[k].n;
        }
        x = ox + (sGrid[k].x2 / 2.0f - w / 2) * scale;
        for (i = 0; i < sGrid[k].n; i++)
            x += draw_glyph(r, PORT_FONT_MSG, sGrid[k].code[i], x, oy + sGrid[k].base * scale, scale * sk, sx, c);
    }
}

// Called by port_present after the GBA picture is drawn at (ox, oy), scale pixels per GBA pixel.
// Fast forward's mark at the picture's bottom left (the menus keep their words at the top right): two arrows and
// the speed ("x3") on a dark plate.
void port_speed_draw(SDL_Renderer *r, float ox, float oy, float scale, int speed) {
    lang_textures();
    float x = ox + 2 * scale, y = oy + (GBA_H - 12) * scale, s = scale;
    SDL_FRect plate = {x, y, 27 * s, 10 * s};
    SDL_Color white = {255, 255, 255, 255};
    SDL_Vertex v[6];
    int i;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 160);
    SDL_RenderFillRectF(r, &plate);
    for (i = 0; i < 2; i++) {
        float x0 = x + (3 + i * 5) * s;
        v[i * 3 + 0].position = (SDL_FPoint){x0, y + 2 * s};
        v[i * 3 + 1].position = (SDL_FPoint){x0 + 5 * s, y + 5 * s};
        v[i * 3 + 2].position = (SDL_FPoint){x0, y + 8 * s};
    }
    for (i = 0; i < 6; i++)
        v[i].color = white, v[i].tex_coord = (SDL_FPoint){0, 0};
    SDL_RenderGeometry(r, NULL, v, 6, NULL, 0);
    if (gPortFontLabel >= 0) {
        char t[4] = {'x', (char)('0' + speed), 0};
        draw_string(r, gPortFontLabel, t, x + 15 * s, y + 7.5f * s, scale, white);
    }
}

// ---------------------------------------------------------------- the menus' blue arrows in HD
// The menus' little blue arrow (◀, ▶ with the flip): an 8x8 sprite whose tile holds exactly these pixels. Unless the
// game's own icons are asked for (--buttons gba), the PPU leaves it out (port_obj_hd) and it is drawn here as a
// triangle in its live colours (6 outline, 4 / 5 fill).
static const uint8_t kArrowTile[32] = {0x00, 0x00, 0x60, 0x06, 0x00, 0x60, 0x56, 0x06, 0x60, 0x56, 0x44, 0x06,
                                       0x56, 0x44, 0x44, 0x06, 0x66, 0x56, 0x44, 0x06, 0x60, 0x66, 0x56, 0x06,
                                       0x00, 0x60, 0x66, 0x06, 0x00, 0x00, 0x60, 0x06};

int port_obj_hd(uint16_t a0, uint16_t a1, uint16_t a2) {
    if (gPortUiOriginal || (a0 >> 8 & 3) == 2 || a0 >> 14 || a1 >> 14 || (a0 >> 13 & 1) || (a0 >> 8 & 1))
        return 0; // hidden, not 8x8, 256 colours or affine
    if (memcmp((const void *)(uintptr_t)(0x06010000 + (a2 & 0x3FF) * 32), kArrowTile, 32))
        return 0;
    return port_icon_set() != PORT_ICONS_GBA;
}

static void draw_obj_arrows(SDL_Renderer *r, float ox, float oy, float scale) {
    int i, k;
    for (i = 0; i < 128; i++) {
        uint16_t a0 = REG16(0x07000000 + i * 8), a1 = REG16(0x07000002 + i * 8), a2 = REG16(0x07000004 + i * 8);
        int x = a1 & 511, y = a0 & 255, pal = 256 + (a2 >> 12) * 16;
        float flip, gx, px[6], py[6];
        SDL_Vertex v[6];
        SDL_Color edge, top, bottom;
        if (!port_obj_hd(a0, a1, a2))
            continue;
        if (x >= 256)
            x -= 512;
        if (y >= 160)
            y -= 256;
        flip = a1 >> 12 & 1 ? -1.0f : 1.0f; // the flipped one points right
        gx = a1 >> 12 & 1 ? x + 8.0f : (float)x;
        edge = live_colour(pal + 6, 4), top = live_colour(pal + 4, 4), bottom = live_colour(pal + 5, 4); // 4: OBJ (fades)
        // the outline, then the fill inside it (GBA pixels from the sprite's left / right edge)
        px[0] = 0.0f, py[0] = 4.0f, px[1] = 8.0f, py[1] = -0.3f, px[2] = 8.0f, py[2] = 8.3f;
        px[3] = 2.3f, py[3] = 4.0f, px[4] = 6.6f, py[4] = 1.7f, px[5] = 6.6f, py[5] = 6.3f;
        for (k = 0; k < 6; k++) {
            v[k].position = (SDL_FPoint){ox + (gx + flip * px[k]) * scale, oy + (y + py[k]) * scale};
            v[k].color = k < 3 ? edge : py[k] < 4.0f ? top : py[k] > 4.0f ? bottom : top;
            v[k].tex_coord = (SDL_FPoint){0, 0};
        }
        SDL_RenderGeometry(r, NULL, v, 6, NULL, 0);
    }
}

// ---------------------------------------------------------------- the PC options screen (src/menu/options_screen.c)
// The screen lists what to draw each frame (port_opt_begin, then port_opt_*); drawn here over its BGs, at the window's
// resolution, in the live palette's colours (so the screen's fades apply). Faces: the titles' (tabs), the menus'
// (rows and values), the dialogue's (the description in the message box), the labels' (key caps).
enum { OPT_STYLED, OPT_MENU, OPT_MSG, OPT_KEY, OPT_ICON, OPT_ARROW, OPT_THUMB, OPT_LABEL, OPT_NOTE, OPT_STAR };
#define OPT_MAX 64
static struct {
    uint8_t kind, align, bg;
    int16_t pal, arg;
    float x, y;
    char text[128];
} sOpt[OPT_MAX];
static int sOptN, sOptOn;
static uint32_t sOptFrame; // the game frame of the last port_opt_begin: a list not refreshed is not drawn
extern uint32_t gFrameCounter;

const char *port_opt_str(const char *key) {
    const struct PortOptText *t;
    for (t = gPortOptText; t->key; t++)
        if (!strcmp(t->key, key))
            return t->text;
    return key;
}

// The options screen's edited art layer k (gPortOptArt): its tiles copied to VRAM at tile base of char block 0, the
// map written in map (32 x 32 entries) with base added (alt: its title-screen map, if any); returns the tiles used (0: no art, nothing written).
int port_opt_art(int k, int base, int alt, uint16_t *map) {
    const struct PortOptArt *a = &gPortOptArt[k];
    int i;
    if (k < 0 || k >= PORT_OPT_ART_COUNT || !a->tiles)
        return 0;
    memcpy((void *)(uintptr_t)(0x06000000 + base * 32), a->tiles, a->ntiles * 32);
    if (a->npal) // its own colours: BG palette rows 11.. (free on the options screen)
        memcpy((void *)(uintptr_t)(0x05000000 + 11 * 32), a->pal, a->npal * 32);
    for (i = 0; i < 1024; i++)
        map[i] = (alt && a->alt ? a->alt : a->map)[i] ? (uint16_t)((alt && a->alt ? a->alt : a->map)[i] + base) : 0;
    return a->ntiles;
}

// Tab k's word colours into palette entries dst (16 halfwords): a title row of the Medal pages' palettes, read
// from the game image (the release holds no game data).
extern const uint8_t gMedalAbilityBgPalette[], gMedalMedaforceBgPalette[], gMedalRotationBgPalette[],
    gMedalSkillBgPalette[];
void port_opt_tab_palette(int k, uint16_t *dst) {
    static const uint8_t *const rows[4] = {gMedalAbilityBgPalette + 0x100, gMedalMedaforceBgPalette + 0x100,
                                           gMedalRotationBgPalette + 0x20, gMedalSkillBgPalette + 0x100};
    memcpy(dst, rows[k & 3], 32);
}

void port_opt_begin(void) {
    sOptN = 0;
    sOptOn = 1;
    sOptFrame = gFrameCounter;
}

void port_opt_end(void) {
    sOptN = 0;
    sOptOn = 0;
}

static void opt_add(int kind, const char *text, float x, float y, int align, int pal, int bg, int arg) {
    if (sOptN >= OPT_MAX)
        return;
    sOpt[sOptN].kind = (uint8_t)kind, sOpt[sOptN].align = (uint8_t)align, sOpt[sOptN].bg = (uint8_t)bg;
    sOpt[sOptN].pal = (int16_t)pal, sOpt[sOptN].arg = (int16_t)arg;
    sOpt[sOptN].x = x, sOpt[sOptN].y = y;
    SDL_strlcpy(sOpt[sOptN].text, text ? text : "", sizeof(sOpt[sOptN].text));
    sOptN++;
}

// kind 0: the titles' style (fill 3 2 1 1 1 1 1 2 3, rim 15, shadow 13 of palette pal / 16); 1: a row, colour index pal;
// 2: the description, its two lines ("|") from baseline y, 16 px apart. align: 0 left, 1 centred on x, 2 right.
void port_opt_text(int kind, const char *text, float x, float y, int align, int pal, int bg) {
    opt_add(kind, text, x, y, align, pal, bg, 0);
}

// The item added last in grey (a locked row's value).
void port_opt_dim_last(void) {
    if (sOptN)
        sOpt[sOptN - 1].kind |= 16;
}

// A row's value centred on x, narrowed to fit in width GBA px (between the arrows).
void port_opt_value(const char *text, float x, float y, int pal, int bg, int width) {
    opt_add(OPT_MENU, text, x, y, 1, pal, bg, width);
}

// The key cap of GBA key slot (port_options.h order) centred on (x, y); slot -1: text instead (the "?" while waiting).
void port_opt_key(int slot, const char *text, float x, float y) {
    opt_add(OPT_KEY, text, x, y, 1, 0, 1, slot);
}

// A button icon by its name (gPortIconNames), w x h GBA px with its top-left at (x, y); none with the GBA's icons.
void port_opt_icon(const char *name, float x, float y, int w, int h) {
    int i;
    for (i = 0; gPortIconNames[i]; i++)
        if (!strcmp(gPortIconNames[i], name))
            opt_add(OPT_ICON, "", x, y, w, h, 0, i);
}

// A row in grey (a value that cannot change): port_opt_text / port_opt_value with OPT_DIM added to kind.
#define OPT_DIM 16

// Save slot k's picture (slotNN.bmp, port_save.c) in w x h GBA px with its top-left at (x, y), a dark frame round it;
// none if the slot has no picture.
static SDL_Texture *sThumbTex[PORT_SLOTS];
static uint8_t sThumbTried[PORT_SLOTS];

void port_opt_thumb(int k, float x, float y, int w, int h) {
    if (k >= 0 && k < PORT_SLOTS)
        opt_add(OPT_THUMB, "", x, y, w, h, 0, k);
}

// Lines in the labels' pixel face (Silkscreen) from (x, y), the first baseline: "\1" starts a label (yellow), "\2" its
// value (white), "\n" a line 7 px down; one face pixel is half a GBA pixel, with a dark rim (the save slots' picture).
void port_opt_label(const char *text, float x, float y) {
    opt_add(OPT_LABEL, text, x, y, 0, 0, 0, 0);
}

// A message in the dialogue's face, smaller, white with a dark rim, its words wrapped to width GBA px from (x, y),
// the first baseline ("|" starts a new line).
void port_opt_note(const char *text, float x, float y, int width) {
    opt_add(OPT_NOTE, text, x, y, 0, 0, 0, width);
}

// A NEW GAME+ save's star (11 x 11 GBA px, its top-left at (x, y)): the Penguin's Full Body Repair star's colours.
void port_opt_star(float x, float y) {
    opt_add(OPT_STAR, "", x, y, 0, 0, 0, 0);
}

// The slots' pictures are read again (a slot was saved, or the list opens).
void port_opt_thumbs_reset(void) {
    int k;
    for (k = 0; k < PORT_SLOTS; k++) {
        if (sThumbTex[k])
            SDL_DestroyTexture(sThumbTex[k]);
        sThumbTex[k] = NULL;
        sThumbTried[k] = 0;
    }
}

static SDL_Texture *thumb_texture(SDL_Renderer *r, int k) {
    if (!sThumbTried[k]) {
        char path[1100];
        SDL_Surface *img;
        sThumbTried[k] = 1;
        port_slot_path(k, "bmp", path, sizeof(path));
        if ((img = SDL_LoadBMP(path)) != NULL) {
            sThumbTex[k] = SDL_CreateTextureFromSurface(r, img);
            SDL_FreeSurface(img);
        }
    }
    return sThumbTex[k];
}

// The game's text codes (a name in the save, 0xFE ends it) as UTF-8, for the menus' face.
void port_code_utf8(const uint8_t *codes, int n, char *out, int outn) {
    extern const uint32_t gPortKanaUnicode[256]; // kana_font.c: 0xF6 turns the kana page on / off (port_kana.c)
    int i, k = 0, kana = 0;
    for (i = 0; i < n && codes[i] != 0xFE && codes[i] != 0xFF && k < outn - 4; i++) {
        unsigned cp;
        if (codes[i] == 0xF6) {
            kana ^= 1;
            continue;
        }
        cp = kana ? (gPortKanaUnicode[codes[i]] ? gPortKanaUnicode[codes[i]] : '?')
                  : codes[i] < 128 ? gPortMsgUnicode[codes[i]] : '?';
        if (!cp)
            continue;
        if (cp < 0x80)
            out[k++] = (char)cp;
        else if (cp < 0x800)
            out[k++] = (char)(0xC0 | cp >> 6), out[k++] = (char)(0x80 | (cp & 63));
        else
            out[k++] = (char)(0xE0 | cp >> 12), out[k++] = (char)(0x80 | (cp >> 6 & 63)),
            out[k++] = (char)(0x80 | (cp & 63));
    }
    out[k] = 0;
}

// The blue arrow (OBJ palette pal / 16, as the menus' sprite) with its tip at (x, y): dir 0 left, 1 right, 2 down,
// 3 up.
void port_opt_arrow(float x, float y, int dir, int pal) {
    opt_add(OPT_ARROW, "", x, y, dir, pal, 4, 0);
}

static SDL_Color opt_fade(SDL_Color c, int bg) { // a fixed colour through the brightness fade, as live_colour
    uint16_t bldcnt = REG16(0x04000050);
    int evy = REG16(0x04000054) & 31, mode = bldcnt >> 6 & 3;
    if (evy > 16)
        evy = 16;
    if ((bldcnt >> bg & 1) && mode == 3)
        c.r -= c.r * evy / 16, c.g -= c.g * evy / 16, c.b -= c.b * evy / 16;
    else if ((bldcnt >> bg & 1) && mode == 2)
        c.r += (255 - c.r) * evy / 16, c.g += (255 - c.g) * evy / 16, c.b += (255 - c.b) * evy / 16;
    return c;
}

static void fill_rect(SDL_Renderer *r, float x, float y, float w, float h, SDL_Color c) {
    SDL_FRect f = {x, y, w, h};
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRectF(r, &f);
}

static void fill_round(SDL_Renderer *r, float x, float y, float w, float h, float rad, SDL_Color c) {
    fill_rect(r, x + rad, y, w - 2 * rad, h, c);
    fill_rect(r, x, y + rad, rad, h - 2 * rad, c);
    fill_rect(r, x + w - rad, y + rad, rad, h - 2 * rad, c);
    fill_rect(r, x + rad * 0.3f, y + rad * 0.3f, rad * 0.7f, rad * 0.7f, c); // the corners, cut at 45 degrees
    fill_rect(r, x + w - rad, y + rad * 0.3f, rad * 0.7f, rad * 0.7f, c);
    fill_rect(r, x + rad * 0.3f, y + h - rad, rad * 0.7f, rad * 0.7f, c);
    fill_rect(r, x + w - rad, y + h - rad, rad * 0.7f, rad * 0.7f, c);
}

static void triangle(SDL_Renderer *r, const float *px, const float *py, SDL_Color c) {
    SDL_Vertex v[3];
    int k;
    for (k = 0; k < 3; k++) {
        v[k].position = (SDL_FPoint){px[k], py[k]};
        v[k].color = c, v[k].tex_coord = (SDL_FPoint){0, 0};
    }
    SDL_RenderGeometry(r, NULL, v, 3, NULL, 0);
}

// A key's name on its cap: the keyboard's word, short (the cap is small).
static void key_name(int scancode, char *out, size_t n) {
    static const char *const kShort[][2] = {
        {"Return", "ENTER"},    {"Backspace", "BKSP"},   {"Escape", "ESC"},       {"Left Shift", "L SHIFT"},
        {"Right Shift", "R SHIFT"}, {"Left Ctrl", "L CTRL"}, {"Right Ctrl", "R CTRL"}, {"Left Alt", "L ALT"},
        {"Right Alt", "R ALT"}, {"Space", "SPACE"},      {"CapsLock", "CAPS"},    {"PageUp", "PG UP"},
        {"PageDown", "PG DN"},  {"Delete", "DEL"},       {"Insert", "INS"}};
    const char *name = SDL_GetScancodeName((SDL_Scancode)scancode);
    size_t i;
    for (i = 0; i < sizeof(kShort) / sizeof(kShort[0]); i++)
        if (!strcmp(name, kShort[i][0]))
            name = kShort[i][1];
    if (!strncmp(name, "Keypad ", 7)) {
        SDL_snprintf(out, n, "NUM %s", name + 7);
        name = out;
    }
    if (name != out)
        SDL_strlcpy(out, name[0] ? name : "?", n);
    for (i = 0; out[i]; i++)
        out[i] = (char)SDL_toupper((unsigned char)out[i]);
}

static const struct PortUiStyle kKeyPlain = {0, 0, 0, 0, 0, {0}, -1.0f, 3.0f, 5.0f};

// A key cap's width (GBA px) for a name: one size for the single keys, words grow.
static float key_cap_w(const char *name, float *tw) {
    float w = gPortFontLabel >= 0 ? styled_width(gPortFontLabel, name, 1, &kKeyPlain) : 0;
    if (tw)
        *tw = w;
    return w <= 7 ? 15 : (float)SDL_ceil(w) + 8;
}

// A key cap: a black plate, the key in white on it (a grey edge below), the key's name in black on the key, centred.
// The arrow keys get an arrow instead of their name.
static void draw_key(SDL_Renderer *r, int slot, const char *text, float cx, float cy, float ox, float oy, float s) {
    extern int gPortKeys[];
    char name[32];
    int arrow = -1, font = gPortFontLabel;
    float tw = 0, w, h = 11, x, y;
    SDL_Color black = opt_fade((SDL_Color){0, 0, 0, 255}, 1), white = opt_fade((SDL_Color){250, 250, 250, 255}, 1),
              grey = opt_fade((SDL_Color){150, 150, 160, 255}, 1), ink = opt_fade((SDL_Color){20, 20, 28, 255}, 1);
    const struct PortUiStyle plain = kKeyPlain;
    if (slot >= 0) {
        int sc = gPortKeys[slot];
        arrow = sc == SDL_SCANCODE_LEFT ? 0 : sc == SDL_SCANCODE_RIGHT ? 1 : sc == SDL_SCANCODE_UP ? 2
              : sc == SDL_SCANCODE_DOWN ? 3 : -1;
        key_name(sc, name, sizeof(name));
    } else
        SDL_strlcpy(name, text, sizeof(name));
    w = arrow >= 0 ? 15 : key_cap_w(name, &tw);
    x = SDL_floorf(ox + (cx - w / 2) * s + 0.5f), y = SDL_floorf(oy + (cy - h / 2) * s + 0.5f); // whole pixels
    {
        float b = SDL_max(1.0f, SDL_floorf(0.5f * s + 0.5f)); // the black edge: half a GBA pixel (1 at least)
        fill_round(r, x, y, w * s, h * s, 2 * s, black);
        fill_round(r, x + b, y + b, w * s - 2 * b, h * s - 2 * b, 1.5f * s, grey);
        fill_round(r, x + b, y + b, w * s - 2 * b, (h - 2.5f) * s - b, 1.5f * s, white);
    }
    if (arrow >= 0) {
        float mx = x + w / 2 * s, my = y + (1 + (h - 3.5f) / 2) * s, a = 2.4f * s;
        float px[3], py[3];
        if (arrow < 2) {
            float d = arrow ? 1 : -1;
            px[0] = mx + d * a, py[0] = my, px[1] = mx - d * a, py[1] = my - a, px[2] = mx - d * a, py[2] = my + a;
        } else {
            float d = arrow == 3 ? 1 : -1;
            px[0] = mx, py[0] = my + d * a, px[1] = mx - a, py[1] = my - d * a, px[2] = mx + a, py[2] = my - d * a;
        }
        triangle(r, px, py, ink);
    } else if (font >= 0) {
        SDL_Color c = ink;
        float gx = x + (w - tw) / 2 * s, gy = y + (1 + (h - 3.5f) / 2 + 2.5f) * s; // the capitals centred on the key
        spaced_pass(r, font, name, gx, gy, s, style_size(font, &plain), &plain, 0, c, 0, 1);
    }
}

// Button icon k of the current set (the Switch one if that set is not baked) in the rectangle (window pixels).
static void opt_icon(SDL_Renderer *r, int k, float x, float y, float w, float h) {
    int set = port_icon_set();
    const struct PortIconRect *src;
    SDL_Rect sr;
    SDL_FRect dst = {x, y, w, h};
    Uint8 m = opt_fade((SDL_Color){255, 255, 255, 255}, 0).r;
    if (set < 0 || set >= gPortIconSetCount)
        set = 0;
    if (!sIcons) {
        sIcons = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, gPortIconAtlasW,
                                   gPortIconAtlasH);
        SDL_UpdateTexture(sIcons, NULL, gPortIconAtlas, gPortIconAtlasW * 4);
        SDL_SetTextureScaleMode(sIcons, SDL_ScaleModeLinear);
    }
    src = &gPortIcons[set * gPortIconCount + k];
    sr.x = src->x, sr.y = src->y, sr.w = src->w, sr.h = src->h;
    SDL_SetTextureBlendMode(sIcons, SDL_BLENDMODE_BLEND);
    SDL_SetTextureColorMod(sIcons, m, m, m);
    SDL_RenderCopyF(r, sIcons, &sr, &dst);
}

// The description's inline marks: {A} {B} {L} {R} {START} {SELECT} {ZR} {ZL} = that button's icon in the current set
// (its name in GBA mode: the game's icons have no such picture); {K:name} = a key cap with name on it.
#define INLINE_ICON_H 11.0f // GBA px, the icon's cell (its drawn part is smaller)
#define INLINE_KEY 0.7f     // a key cap in a line: the list's caps at this size
struct Inline {
    int icon;         // >= 0: an icon (gPortIconNames index)
    char text[16];    // a key cap's name, or the icon's name in words
    int cap;          // 1: text on a key cap, 0: plain words
    int gba;          // 1: the game's own A icon (Text: GBA)
};

// The game's A button icon (the shop's "A ··· DECIDE"): 16 x 16 from tiles 34, 35, 47, 48 of gShopMenuBgTiles2 in
// gShopListBgPalettes' row 2, read from the image (the player's ROM) once; its drawn part is 10 x 10 from (3, 3).
extern const uint32_t gShopMenuBgTiles2[];
extern const uint16_t gShopListBgPalettes[];
uint32_t dma3_copy_or_decompress(const uint32_t *src, void *dst);
static uint16_t sGbaA[16][16]; // BGR555 | 0x8000 where drawn
static int sGbaAState;         // 0: not read, 1: read, -1: not there
static int gba_a_icon(void) {
    if (!sGbaAState) {
        uint8_t *buf = malloc(0x10000);
        static const int kTiles[4] = {34, 35, 47, 48};
        uint32_t n = buf ? dma3_copy_or_decompress(gShopMenuBgTiles2, buf) : 0;
        int t, i;
        sGbaAState = n >= 49 * 32 ? 1 : -1;
        for (t = 0; t < 4 && sGbaAState > 0; t++)
            for (i = 0; i < 64; i++) {
                int v = buf[kTiles[t] * 32 + i / 2] >> (i & 1) * 4 & 15;
                sGbaA[(t / 2) * 8 + i / 8][(t % 2) * 8 + i % 8] = v ? gShopListBgPalettes[2 * 16 + v] | 0x8000 : 0;
            }
        free(buf);
    }
    return sGbaAState > 0;
}

static void draw_gba_a(SDL_Renderer *r, float x, float y, float s) { // (x, y): the icon's drawn part's top-left
    int i, j;
    Uint8 m = opt_fade((SDL_Color){255, 255, 255, 255}, 0).r;
    for (j = 3; j < 13; j++)
        for (i = 3; i < 13; i++) {
            uint16_t c = sGbaA[j][i];
            SDL_FRect d = {SDL_floorf(x + (i - 3) * s + 0.5f), SDL_floorf(y + (j - 3) * s + 0.5f), 0, 0};
            if (!c)
                continue;
            d.w = SDL_floorf(x + (i - 2) * s + 0.5f) - d.x, d.h = SDL_floorf(y + (j - 2) * s + 0.5f) - d.y;
            SDL_SetRenderDrawColor(r, (c & 31) * 255 / 31 * m / 255, (c >> 5 & 31) * 255 / 31 * m / 255,
                                   (c >> 10 & 31) * 255 / 31 * m / 255, 255);
            SDL_RenderFillRectF(r, &d);
        }
}

static const char *inline_mark(const char *p, const char *end, struct Inline *in) { // p at '{'; NULL: not a mark
    static const char *const kMarks[][3] = {{"A", "A_Button", "A"},          {"B", "B_Button", "B"},
                                            {"L", "L_Button", "L"},          {"R", "R_Button", "R"},
                                            {"START", "Plus_Button", "START"}, {"SELECT", "Minus_Button", "SELECT"},
                                            {"ZR", "ZR_Button", "R2"},       {"ZL", "ZL_Button", "L2"}};
    const char *q = p + 1, *c;
    size_t n, k;
    int i;
    for (c = q; c < end && *c != '}'; c++)
        ;
    if (c >= end || c - q >= (int)sizeof(in->text))
        return NULL;
    n = (size_t)(c - q);
    in->icon = -1, in->cap = 0, in->gba = 0;
    if (n > 2 && q[0] == 'K' && q[1] == ':') {
        memcpy(in->text, q + 2, n - 2), in->text[n - 2] = 0, in->cap = 1;
        return c + 1;
    }
    for (k = 0; k < sizeof(kMarks) / sizeof(kMarks[0]); k++)
        if (strlen(kMarks[k][0]) == n && !strncmp(q, kMarks[k][0], n)) {
            SDL_strlcpy(in->text, kMarks[k][2], sizeof(in->text));
            if (gPortUiOriginal && k == 0 && gba_a_icon()) { // Text: GBA: the game's A icon
                in->gba = 1;
                return c + 1;
            }
            if (port_icon_set() != PORT_ICONS_GBA)
                for (i = 0; gPortIconNames[i]; i++)
                    if (!strcmp(gPortIconNames[i], kMarks[k][1]))
                        in->icon = i;
            if (in->icon >= 0 && port_icon_set() == 3 && icon_key_slot(in->icon) >= 0) { // the player's key
                extern int gPortKeys[];
                key_name(gPortKeys[icon_key_slot(in->icon)], in->text, sizeof(in->text));
                in->icon = -1, in->cap = 1;
            }
            return c + 1;
        }
    return NULL;
}

static float inline_w(int font, const struct Inline *in) {
    if (in->gba)
        return 11;
    if (in->icon >= 0) {
        const struct PortIconRect *src = &gPortIcons[in->icon];
        float k = INLINE_ICON_H / (src->h ? src->h : 1);
        return (gPortIconInk[in->icon][1] - gPortIconInk[in->icon][0]) * k + 1;
    }
    if (in->cap)
        return key_cap_w(in->text, NULL) * INLINE_KEY + 1;
    {
        const char *p = in->text;
        float w = 0;
        while (*p)
            w += glyph_adv(font, utf8_next(&p));
        return w;
    }
}

// The description, wrapped to the message box (206 px from x, as the game's lines; "|" is a space), two lines 16 px
// apart; a third line's words go on the second, narrowed to fit (as draw_message).
static float msg_word_w(int font, const char *p, const char *end) {
    float w = 0;
    struct Inline in;
    while (p < end) {
        const char *e = *p == '{' ? inline_mark(p, end, &in) : NULL;
        if (e) {
            w += inline_w(font, &in);
            p = e;
            continue;
        }
        w += glyph_adv(font, utf8_next(&p));
    }
    return w;
}

// One line of a message from q to stop, its pen at (gx, base) in window pixels, s window pixels a GBA pixel, sx its
// narrowing; icons 0: their room only (a rim's pass).
static void msg_line(SDL_Renderer *r, int font, const char *q, const char *stop, float gx, float base, float s,
                     float sx, SDL_Color c, int icons) {
    while (q < stop) {
        struct Inline in;
        const char *e = *q == '{' ? inline_mark(q, stop, &in) : NULL;
        if (e) {
            float iw = inline_w(font, &in);
            if (in.gba) {
                if (icons)
                    draw_gba_a(r, gx, base - 9 * s, s);
            } else if (in.icon >= 0) {
                const struct PortIconRect *src = &gPortIcons[in.icon];
                float kk = INLINE_ICON_H / (src->h ? src->h : 1);
                if (icons)
                    opt_icon(r, in.icon, gx + (0.5f - gPortIconInk[in.icon][0] * kk) * s,
                             base - (INLINE_ICON_H / 2 + 4.5f) * s, src->w * kk * s, INLINE_ICON_H * s);
            } else if (in.cap) {
                if (icons)
                    draw_key(r, -1, in.text, (gx / s + (iw - 1) / 2 + 0.5f) / INLINE_KEY, (base / s - 4) / INLINE_KEY,
                             0, 0, s * INLINE_KEY);
            } else {
                const char *t = in.text;
                float tx = gx;
                while (*t)
                    tx += draw_glyph(r, font, utf8_next(&t), tx, base, s, sx, c);
            }
            gx += iw * sx * s;
            q = e;
            continue;
        }
        {
            unsigned cp = utf8_next(&q);
            gx += draw_glyph(r, font, cp == '|' ? ' ' : cp, gx, base, s, sx, c);
        }
    }
}

static void opt_msg(SDL_Renderer *r, int font, const char *text, float x, float y, float s, SDL_Color c) {
    const float room = 206;
    const char *p = text, *line[2] = {text, NULL}, *stop[2] = {NULL, NULL};
    float space = msg_word_w(font, " ", " " + 1), w = 0;
    int n = 0, k;
    while (*p) { // break before a word that does not fit on line 0
        const char *e = p;
        float ww;
        while (*e && *e != ' ' && *e != '|' && *e != '\n')
            e++;
        ww = msg_word_w(font, p, e);
        if (n == 0 && w > 0 && w + space + ww > room) {
            stop[0] = p, line[1] = p, n = 1;
        }
        if (n == 0 && *e == '\n') { // a forced break (the save slots' two lines)
            stop[0] = e, line[1] = e + 1, n = 1;
            p = e + 1;
            continue;
        }
        w = (n == 0 ? w + (w > 0 ? space : 0) + ww : 0);
        p = *e ? e + 1 : e;
    }
    if (!stop[0])
        stop[0] = p;
    stop[1] = p;
    for (k = 0; k <= n; k++) {
        const char *q = line[k];
        float sx = 1, lw = 0, gx = x, base = y + k * 16 * s;
        while (q < stop[k] && (*q == ' ' || *q == '|' || *q == '\n'))
            q++;
        lw = msg_word_w(font, q, stop[k]);
        if (lw > room)
            sx = room / lw;
        msg_line(r, font, q, stop[k], gx, base, s, sx, c, 1);
    }
}

// port_opt_label: the eight rim passes (one face pixel out), then the inks.
static void opt_label(SDL_Renderer *r, const char *text, float x, float y, float s) {
    // one face pixel: half a GBA pixel; with Text: GBA the game's font, its pixels and lines 10 px apart
    const float k = gPortUiOriginal ? s : 0.5f * s, gap = (gPortUiOriginal ? 10 : 7) * s;
    SDL_Color ink[2] = {opt_fade((SDL_Color){248, 224, 56, 255}, 2), opt_fade((SDL_Color){255, 255, 255, 255}, 2)},
              rim = opt_fade((SDL_Color){8, 32, 24, 255}, 2);
    int pass, font = gPortUiOriginal ? FONT_GBA : gPortFontLabel;
    if (font < 0 && font != FONT_GBA)
        return;
    for (pass = 0; pass < 9; pass++) {
        const char *p = text;
        float dx = pass < 8 ? (float)((int[]){-1, 0, 1, -1, 1, -1, 0, 1})[pass] * k : 0;
        float dy = pass < 8 ? (float)((int[]){-1, -1, -1, 0, 0, 1, 1, 1})[pass] * k : 0;
        float gx = x, base = y;
        int which = 1;
        while (*p) {
            unsigned cp = utf8_next(&p);
            if (cp == 1 || cp == 2) {
                which = (int)cp - 1;
                continue;
            }
            if (cp == '\n') {
                gx = x, base += gap;
                continue;
            }
            if (cp >= 'a' && cp <= 'z')
                cp -= 32;
            gx += draw_glyph(r, font, cp, gx + dx, base + dy, font == FONT_GBA ? s : k, 1, pass < 8 ? rim : ink[which]);
        }
    }
}

// port_opt_note: the words wrapped to width at 0.7 of the dialogue's size, lines 9 px apart, each with a rim.
static void opt_note(SDL_Renderer *r, int font, const char *text, float x, float y, float s, int width) {
    const float sc = font == FONT_GBA ? 1 : 0.7f, gap = font == FONT_GBA ? 10 : 9; // the game's font: its size
    float space = msg_word_w(font, " ", " " + 1) * sc, w = 0, base = y;
    SDL_Color ink = opt_fade((SDL_Color){255, 255, 255, 255}, 2), rim = opt_fade((SDL_Color){8, 32, 24, 255}, 2);
    const char *p = text, *start = text;
    while (1) {
        const char *e = p;
        float ww;
        while (*p == ' ')
            p++;
        e = p;
        while (*e && *e != ' ' && *e != '|' && *e != '\n')
            e++;
        ww = msg_word_w(font, p, e) * sc;
        if (!*p || *p == '\n' || *p == '|' || (w > 0 && w + space + ww > width)) { // the line from start to p
            const char *stop = p;
            int pass;
            while (stop > start && stop[-1] == ' ')
                stop--;
            for (pass = 0; pass < 9; pass++) {
                float d = font == FONT_GBA ? s : 0.45f * s;
                float dx = pass < 8 ? (float)((int[]){-1, 0, 1, -1, 1, -1, 0, 1})[pass] * d : 0;
                float dy = pass < 8 ? (float)((int[]){-1, -1, -1, 0, 0, 1, 1, 1})[pass] * d : 0;
                msg_line(r, font, start, stop, x + dx, base + dy, s * sc, 1, pass < 8 ? rim : ink, pass == 8);
            }
            if (!*p)
                break;
            base += gap * s;
            if (*p == '\n' || *p == '|')
                p++;
            start = p, w = 0;
            continue;
        }
        w += (w > 0 ? space : 0) + ww;
        p = e;
    }
}

// port_opt_star: 11 x 11 GBA pixels; its light glints white now and then.
static void opt_star(SDL_Renderer *r, float x, float y, float s) {
    static const char *const kStar[11] = {".....O.....", "....OWO....", "....OWO....", "OOOOYWYOOOO",
                                          "OYYYYWYYYYO", ".OYYYYYYYO.", "..OYYYYYO..", "..OYYRYYO..",
                                          ".OYRO.ORYO.", ".OYO...OYO.", ".OO.....OO."};
    int glint = (SDL_GetTicks() / 17) % 96 < 8, i, j;
    SDL_Color o = opt_fade((SDL_Color){208, 0, 0, 255}, 2), yl = opt_fade((SDL_Color){248, 248, 0, 255}, 2),
              rd = opt_fade((SDL_Color){248, 168, 0, 255}, 2),
              w = opt_fade(glint ? (SDL_Color){248, 248, 248, 255} : (SDL_Color){248, 248, 128, 255}, 2);
    for (j = 0; j < 11; j++)
        for (i = 0; i < 11; i++) {
            char c = kStar[j][i];
            if (c != '.')
                fill_rect(r, x + i * s, y + j * s, s, s, c == 'O' ? o : c == 'Y' ? yl : c == 'R' ? rd : w);
        }
}

static void draw_options(SDL_Renderer *r, float ox, float oy, float s) {
    static const struct PortUiStyle title_st = {15, 13, 1, 1, 9, {3, 2, 1, 1, 1, 1, 1, 2, 3}, 0.0f, -1.0f, 0.0f};
    int i;
    if (sOptOn && gFrameCounter - sOptFrame > 4) // the screen left without port_opt_end (a soft reset): its list
        sOptOn = 0;                              // stays out of the screens after it
    if (!sOptOn || !(REG16(0x04000000) >> 9 & 1)) // BG1 off: the screen is not up
        return;
    for (i = 0; i < sOptN; i++) {
        const char *t = sOpt[i].text;
        float x = sOpt[i].x, y = sOpt[i].y, w = 0;
        int font;
        sAlpha = sOpt[i].kind & OPT_DIM ? 110 : 255;
        switch (sOpt[i].kind & ~OPT_DIM) {
        case OPT_THUMB: {
            SDL_Texture *t2 = thumb_texture(r, sOpt[i].arg);
            SDL_FRect dst = {ox + x * s, oy + y * s, sOpt[i].align * s, sOpt[i].pal * s};
            SDL_Color m = opt_fade((SDL_Color){255, 255, 255, 255}, 2), edge = opt_fade((SDL_Color){16, 24, 48, 255}, 2);
            fill_rect(r, dst.x - s, dst.y - s, dst.w + 2 * s, dst.h + 2 * s, edge);
            if (t2) {
                SDL_SetTextureColorMod(t2, m.r, m.g, m.b);
                SDL_SetTextureScaleMode(t2, SDL_ScaleModeLinear);
                SDL_RenderCopyF(r, t2, NULL, &dst);
            }
            break;
        }
        case OPT_LABEL:
            opt_label(r, t, ox + x * s, oy + y * s, s);
            break;
        case OPT_NOTE:
            if ((font = gPortUiOriginal ? FONT_GBA : fmap(gPortFontMsgU)) != -1)
                opt_note(r, font, t, ox + x * s, oy + y * s, s, sOpt[i].arg);
            break;
        case OPT_STAR:
            opt_star(r, ox + x * s, oy + y * s, s);
            break;
        case OPT_STYLED:
            if ((font = gPortFontTitle) < 0)
                break;
            w = styled_width(font, t, 1, &title_st);
            draw_styled(r, font, t, ox + (x - (sOpt[i].align == 1 ? w / 2 : sOpt[i].align == 2 ? w : 0)) * s,
                        oy + y * s, s, &title_st, sOpt[i].pal, sOpt[i].bg);
            break;
        case OPT_MENU:
            if (gPortUiOriginal)
                font = FONT_GBA; // the rows in the game's own font with the game's text
            else if ((font = gPortFontMenu) < 0)
                break;
            {
                static const struct PortUiStyle plain = {0, 0, 0, 0, 0, {0}, 0.0f, -1.0f, 0.0f};
                float sx = 1, gx;
                const char *p = t;
                SDL_Color c = live_colour(sOpt[i].pal, sOpt[i].bg);
                if (font == FONT_GBA) {
                    const char *q = t;
                    while (*q)
                        w += glyph_adv(font, utf8_next(&q));
                } else
                    w = styled_width(font, t, 1, &plain);
                if (sOpt[i].arg && w > sOpt[i].arg && font != FONT_GBA) // too wide for its room: narrowed
                    sx = sOpt[i].arg / w, w = sOpt[i].arg;
                gx = x - (sOpt[i].align == 1 ? w / 2 : sOpt[i].align == 2 ? w : 0);
                if (font == FONT_GBA) // the game's pixels on the GBA's grid, as its own text
                    gx = SDL_floorf(gx + 0.5f);
                gx = ox + gx * s;
                while (*p)
                    gx += draw_glyph(r, font, utf8_next(&p), gx, oy + y * s, s, sx, c);
            }
            break;
        case OPT_MSG:
            if (gPortUiOriginal)
                font = FONT_GBA; // the game's own font with the game's text
            else if ((font = fmap(gPortFontMsgU)) < 0)
                break;
            opt_msg(r, font, t, ox + x * s, oy + y * s, s, live_colour(sOpt[i].pal, sOpt[i].bg));
            break;
        case OPT_KEY:
            draw_key(r, sOpt[i].arg, t, x, y, ox, oy, s);
            break;
        case OPT_ICON:
            if (port_icon_set() != PORT_ICONS_GBA &&
                !key_icon(r, sOpt[i].arg, ox + x * s, oy + y * s, sOpt[i].align * s, sOpt[i].pal * s))
                opt_icon(r, sOpt[i].arg, ox + x * s, oy + y * s, sOpt[i].align * s, sOpt[i].pal * s);
            break;
        case OPT_ARROW: {
            int pal = sOpt[i].pal, dir = sOpt[i].align, k;
            SDL_Color edge = live_colour(pal + 6, 4), top = live_colour(pal + 4, 4), bottom = live_colour(pal + 5, 4);
            if (port_icon_set() == PORT_ICONS_GBA || gPortUiOriginal) { // the game's pixels (kArrowTile), turned
                y = SDL_floorf(y + 0.5f); // on the GBA's pixel grid
                for (k = 0; k < 64; k++) {
                    int px = k & 7, py = k >> 3, v = kArrowTile[py * 4 + px / 2] >> (px & 1) * 4 & 15, gx, gy;
                    if (!v)
                        continue;
                    // the tile points left with its tip at (0, 4): place that tip at (x, y)
                    gx = dir == 0 ? px : dir == 1 ? -px : 4 - py;
                    gy = dir == 2 ? -px : dir == 3 ? px : py - 4;
                    fill_rect(r, ox + (x + gx) * s, oy + (y + gy) * s, s, s, live_colour(pal + v, 4));
                }
                break;
            }
            {
                float px[6] = {0.0f, 8.0f, 8.0f, 2.3f, 6.6f, 6.6f}, py[6] = {0.0f, -4.3f, 4.3f, 0.0f, -2.3f, 2.3f};
                SDL_Vertex v[6];
                for (k = 0; k < 6; k++) {
                    float u = dir == 0 ? px[k] : dir == 1 ? -px[k] : py[k];
                    float vv = dir == 2 ? -px[k] : dir == 3 ? px[k] : py[k];
                    v[k].position = (SDL_FPoint){ox + (x + u) * s, oy + (y + vv) * s};
                    v[k].color = k < 3 ? edge : py[k] <= 0.0f ? top : bottom;
                    v[k].tex_coord = (SDL_FPoint){0, 0};
                }
                SDL_RenderGeometry(r, NULL, v, 6, NULL, 0);
            }
            break;
        }
        }
    }
    sAlpha = 255;
}

// A menu word with no art of its own (the field menu's OPTIONS, src/menu/field_menu.c): drawn as the menu words, in
// the titles' style 18 px into its 12 x 2 label, wherever BG0 shows tile (while that tile holds what it held now).
static struct {
    int tile;
    uint8_t px[32];
    char text[48];
} sMenuWord = {-1};

// With the game's text: the label's tiles from the translation's pixel art (menu_opcoes.png) at tile, no HD word; 0:
// none (the caller draws the word in HD).
int port_ui_menu_word_art(int tile) {
    extern int gPortUiOriginal;
    if (!gPortUiOriginal || !(gPortFieldLabelMask & 16))
        return 0;
    memcpy((void *)(uintptr_t)(0x06000000 + tile * 32), gPortFieldLabels[4], 24 * 32);
    sMenuWord.tile = -1;
    return 1;
}

// With the game's text: the four labels the field menu just loaded (tiles 0xC0, 0xD8, 0xF0, 0x108) replaced by the
// translation's (telas/FieldMenu).
void port_ui_field_labels(void) {
    extern int gPortUiOriginal;
    int k;
    if (!gPortUiOriginal)
        return;
    for (k = 0; k < 4; k++)
        if (gPortFieldLabelMask >> k & 1)
            memcpy((void *)(uintptr_t)(0x06000000 + 0x1800 + k * 0x300), gPortFieldLabels[k], 24 * 32);
}

// The Robattle team pick's LEADER / PARTNER labels the Medabots screen just loaded (OBJ tiles 0x364, 0x36C, 0x374),
// replaced by the translation's (telas/TeamRoles): art, with HD text or the game's.
void port_ui_team_roles(void) {
    int k;
    for (k = 0; k < 3; k++)
        if (gPortTeamRoleMask >> k & 1)
            memcpy((void *)(uintptr_t)(0x06010000 + (0x364 + 8 * k) * 32), gPortTeamRoles[k], 8 * 32);
}

// The battle command cross's letters (H R L) in the language, for medachange_cross_icons: every time the cross opens.
const uint8_t *port_ui_cross_icons(const uint8_t *game) {
    return gPortCrossIconMask ? gPortCrossIcons : game;
}

// Yes / No of the choice menus in the language, over the game's labels.
void port_ui_choice_words(void) {
    if (gPortChoiceWordMask)
        memcpy((void *)(uintptr_t)(0x06000000 + 0x26E0), gPortChoiceWords, 9 * 32);
}

void port_ui_menu_word(int tile, const char *text) {
    sMenuWord.tile = tile;
    memcpy(sMenuWord.px, (const void *)(uintptr_t)(0x06000000 + tile * 32), 32);
    SDL_strlcpy(sMenuWord.text, text, sizeof(sMenuWord.text));
}

static void draw_menu_word(SDL_Renderer *r, float ox, float oy, float s) {
    static const struct PortUiStyle st = {15, 13, 1, 1, 9, {3, 2, 1, 1, 1, 1, 1, 2, 3}, 0.0f, -1.0f, 0.0f};
    uint16_t cnt = REG16(0x04000008);
    const volatile uint16_t *map = (const volatile uint16_t *)(uintptr_t)(0x06000000 + (cnt >> 8 & 31) * 0x800);
    int i, hofs = REG16(0x04000010) & 511, vofs = REG16(0x04000012) & 511;
    if (sMenuWord.tile < 0 || gPortFontTitle < 0 || !(REG16(0x04000000) & 0x100) || (cnt >> 2 & 3) ||
        memcmp((const void *)(uintptr_t)(0x06000000 + sMenuWord.tile * 32), sMenuWord.px, 32))
        return;
    for (i = 0; i < 32 * 32; i++)
        if ((map[i] & 0x3FF) == sMenuWord.tile)
            draw_styled(r, gPortFontTitle, sMenuWord.text, ox + ((i & 31) * 8 + 18 - hofs) * s,
                        oy + ((i >> 5) * 8 + 11 - vofs) * s, s, &st, (map[i] >> 12) * 16, 0);
}

void port_text_draw(SDL_Renderer *r, float ox, float oy, float scale) {
    SDL_Rect clip = {(int)ox, (int)oy, (int)(GBA_W * scale + 0.5f), (int)(GBA_H * scale + 0.5f)};
    int i;
    int gba = port_icon_set() == PORT_ICONS_GBA;
    lang_textures();
    sClip = clip;
    {
        static int last_hd = -1;
        int hd = msg_hd();
        if (last_hd >= 0 && hd != last_hd && (sMsg[0].n || sMsg[1].n) && sMsgCnt == REG16(0x04000008))
            msg_redraw(!hd);
        last_hd = hd;
    }
    for (i = 0; i < gPortUiScreenCount; i++) // the HD switch changed while a screen is up: its tiles again
        if (sUp >> i & 1 && sOrig[i] && sHd[i] != !gPortUiOriginal) {
            if (!(sHd[i] ? screen_still_up(&gPortUiScreens[i]) : screen_up_orig(i)))
                sUp &= ~(1ull << i);
            else if (gPortUiOriginal)
                hd_remove(i);
            else {
                restore_orig(i); // the GBA art off, then the game's tiles as they are now
                save_orig(i);
                hd_apply(i);
            }
        }
    for (i = 0; i < gPortUiScreenCount; i++) // the icon mode changed while a screen is up: its tiles again
        if (sActive >> i & 1 && gPortUiScreens[i].nalts && sAltGba[i] != gba && sAltOwn[i] &&
            screen_still_up(&gPortUiScreens[i]))
            apply_icon_mode(i, gba);
    SDL_RenderSetClipRect(r, &clip); // the text stays inside the game's picture
    for (i = 0; i < gPortUiScreenCount; i++)
        if (sActive >> i & 1)
            draw_lines(r, i, ox, oy, scale);
    if (!gPortUiOriginal)
        draw_numbers(r, ox, oy, scale);
    if (msg_hd()) {
        draw_sprite_text(r, ox, oy, scale);
        draw_name_grid(r, ox, oy, scale);
        draw_message(r, ox, oy, scale);
    }
    draw_obj_arrows(r, ox, oy, scale);
    draw_options(r, ox, oy, scale);
    draw_menu_word(r, ox, oy, scale);
    SDL_RenderSetClipRect(r, NULL);
}
