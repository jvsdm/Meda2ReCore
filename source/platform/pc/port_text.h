// Data of the screen text layer (port_text.c), generated into build_native/ui_text.c by tools/native/ui_text.py.
#ifndef GUARD_PORT_TEXT_H
#define GUARD_PORT_TEXT_H

#include <stdint.h>

// One glyph of a font's atlas: code (Unicode for the screens' lines, the game's text code for the message fonts),
// rectangle in the atlas, offset from the pen on the baseline, advance (atlas pixels).
struct PortGlyph {
    uint32_t cp;
    uint16_t x, y, w, h;
    float ox, oy, adv;
};

// A font baked at bake atlas pixels per GBA pixel; atlas = alpha, 4 bits a pixel (low nibble first), w x h.
struct PortFont {
    const struct PortGlyph *glyphs;
    int count;
    const uint8_t *atlas;
    int w, h;
    float bake;
    float cap; // capital height, GBA pixels
    int by_code; // glyphs indexed by the game's text code (the message fonts), not Unicode
    int pixel;   // a pixel font: scaled without smoothing
};

// A face of the dialogue the options offer (--ui-msg-faces): its fonts in gPortFonts, normal / alternate (by the game's
// codes) and by character (the options' notes); large: its scale with the text size LARGE.
struct PortMsgFace {
    const char *name;
    int normal, alt, u, pixel;
    float large;
};

// Fonts: 0 = the screens' lines; 1 / 2 = the message window (normal / alternate font), if built; then the
// lines' other faces (e.g. the skill labels' pixel font).
#define PORT_FONT_UI 0
#define PORT_FONT_MSG 1
#define PORT_FONT_MSG_ALT 2

// The game's art style (titles, labels, numbers): the fill in grad[0..ngrad) from the capitals' top row to the
// baseline, a rim in rim and a drop shadow in drop (0 = none; drop_x, drop_y GBA pixels away); palette indices
// (absolute in a line, within the cell's palette for words and numbers), colours as they are. track: GBA pixels added
// after each letter; space >= 0: a space's width (else the font's); size: capitals' height (0 = the font's).
struct PortUiStyle {
    uint16_t rim, drop;
    int8_t drop_x, drop_y;
    uint8_t ngrad;
    uint16_t grad[9];
    float track, space, size;
};

// A line of text: GBA pixel position of the baseline's left end on BG bg, UTF-8 text, palette indices (live
// colours) of the text and of its dark outline (0 = none), font (index into gPortFonts); st.ngrad > 0: the art style.
struct PortUiLine {
    float x, y;
    const char *text;
    uint16_t colour, shadow;
    uint16_t bg, font;
    struct PortUiStyle st;
    uint16_t cell; // 0, or 1 + a cell of BG bg's tilemap (row * 32 + column): the colours in that cell's palette
    uint16_t spr;  // 0, or 1 + a sprite the game reports (port_ui_sprite): x, y from its centre, its vertical scale
    uint16_t wide; // horizontal stretch in percent (0 = 100): a sprite's wide letters, a line narrowed to the art's width
    float gba_x; // a hint after an icon: its x with the GBA's own icon (--buttons gba), 0 = the same
    uint16_t after; // 0, or 1 + the icon (in the screen's icons) the hint follows: drawn only while that icon's tile
                    // is on its BG (a screen that reuses the BGs without the hint row, e.g. the Robattle's team pick)
    uint8_t mode;   // 0 always, 1 only with the pad's / keyboard's icons, 2 only with the GBA's own (--buttons gba)
};

// A word the game puts on BG bg as tiles (from tile on, one row): drawn wherever the tilemap shows tile, its baseline's
// left end at (dx, dy) from that cell, in the cell's palette.
struct PortUiWord {
    uint16_t bg, tile;
    const char *text;
    float dx, dy;
    uint16_t font;
    struct PortUiStyle st;
};

// The numbers the game draws with the digit tiles from tile on (src/engine/common.c draw_number_*, reported by
// port_ui_number): the number right-aligned right GBA pixels left of its cells' end, baseline dy below their top.
struct PortUiNumber {
    uint16_t tile, font;
    float right, dy;
    struct PortUiStyle st;
    float row_dy[32]; // the digits on each cell row drawn that many px lower: a translation's art moved them
    float col_center[32]; // a number whose first cell is in this column: centred on that x (GBA px), if not 0
};

// A text tied to a tile: drawn wherever BG bg's tilemap shows that tile number (it follows the game's own copies and
// slides of the tiles), with its baseline's left end at (dx, dy) from the cell's top-left, capitals cap GBA pixels
// high, in colour index ink of the cell's palette.
struct PortUiAnchor {
    uint16_t tile;
    float dx, dy, cap;
    const char *text;
    uint16_t ink;
    uint16_t font; // PORT_FONT_*: the message font keeps these words in the same style as the window's text
};

// A button icon tied to a tile (as PortUiAnchor), drawn w x h GBA pixels with its top-left at (dx, dy) from the cell
// on BG bg; icon = its rectangle in the icon atlas (RGBA, baked from the icon set at build time).
struct PortUiIcon {
    uint16_t bg, tile;
    float dx, dy, w, h;
    uint16_t icon;
};
struct PortIconRect {
    uint16_t x, y, w, h;
};

struct PortUiTile {
    uint32_t addr;
    uint8_t px[32];
};
struct PortUiCell {
    uint32_t addr;
    uint16_t value;
};
// A tile written differently with the game's own button icons (--buttons gba): own = 1, the tile as the game loaded it
// (the write skipped); else px (the other erases kept, the icon's not).
struct PortUiAlt {
    uint32_t addr;
    uint8_t own;
    uint8_t px[32];
};

// A screen: VRAM writes made when the game loads it, then its lines and anchored texts, drawn while BG bg still has
// BGCNT bgcnt (0 = any) and the first write.
struct PortUiScreen {
    int overlay; // 1: stays up with other screens (Yes / No); 0: loading another screen (or -1) takes it down
    int bg;
    uint16_t bgcnt;
    const struct PortUiTile *tiles;
    int ntiles;
    const struct PortUiCell *cells;
    int ncells;
    const struct PortUiLine *lines;
    int nlines;
    const struct PortUiAnchor *anchors;
    int nanchors;
    const struct PortUiIcon *icons;
    int nicons;
    int spr_first, spr_count, spr_dx; // the game's sprite text in slots spr_first.. moved spr_dx px (translated art)
    const struct PortUiWord *words;
    int nwords;
    const struct PortUiNumber *numbers;
    int nnumbers;
    int blend; // 1: the text follows the BGs' alpha blend (BLDALPHA) and is hidden by the BGs in front of it
    const struct PortUiAlt *alts; // the tiles to write instead with the GBA's icons
    int nalts;
    const struct PortUiTile *gtiles; // the GBA mode's art from the translation (its GBA version: es the Spain ROM's)
    int ngtiles;
    const struct PortUiCell *gcells;
    int ngcells;
};

extern const struct PortFont gPortFonts[];
extern const int gPortFontCount;
extern const int gPortFontLabel; // the labels' pixel face, -1 = none
extern const uint32_t gPortMsgUnicode[128]; // the character of each text code (message fonts)
extern const uint8_t gPortIconAtlas[]; // RGBA, gPortIconAtlasW x gPortIconAtlasH
extern const int gPortIconAtlasW, gPortIconAtlasH, gPortIconCount, gPortIconSetCount; // gPortIcons: set by set
int port_icon_set(void); // port_sdl.c: 0 Switch, 1 Xbox, 2 PlayStation, 3 keyboard, 4 the GBA's own (--buttons, or the last device)
#define PORT_ICONS_GBA 4
extern const struct PortIconRect gPortIcons[];
extern const uint16_t gPortIconInk[][2]; // the Switch icon's drawn columns in its atlas cell, by icon
extern const char *const gPortIconNames[]; // each icon's name (the Switch pack's file), NULL at the end
// The PC options screen's texts (tools/native/ui_text.py OPT_TEXT, translated): key -> text; {0, 0} ends it.
struct PortOptText {
    const char *key, *text;
};
extern const struct PortOptText gPortOptText[];
extern const int gPortFontTitle, gPortFontMenu, gPortFontMsgU; // the titles', menus' and dialogue's faces, -1 = none
extern const struct PortMsgFace gPortMsgFaces[];
extern const int gPortMsgFaceCount; // 0: the dialogue keeps fonts 1 / 2
// Its edited art (ui_referencia/telas/OptionsScreen): 0 the bars (BG2), 1-5 each tab's BG1, 6-9 the save screens'
// titles (save_slots.c: CONTINUE, NEW GAME, the finished save, RULES); tiles 4bpp (tile 0
// blank), map entries = tile | palette << 12 (0 = empty). tiles NULL: none, the screen builds its own.
struct PortOptArt {
    const uint8_t *tiles;
    int ntiles;
    const uint16_t *map;
    const uint16_t *pal; // npal rows of 16 for BG palette rows 11, 12... (the art's own colours)
    int npal;
    const uint16_t *alt; // the map with the title for the options opened from the title screen (NULL: map)
};
#define PORT_OPT_ART_COUNT 10
extern const struct PortOptArt gPortOptArt[PORT_OPT_ART_COUNT];
// the field menu's labels drawn in pixels (MEDAWATCH ITEM VEHICLE SAVE OPTIONS; bit k of the mask: label k there),
// 24 tiles (12 x 2) each, BG palette 15
extern const int gPortFieldLabelMask;
extern const uint8_t gPortFieldLabels[5][24 * 32];
// the Robattle team pick's labels (LEADER, PARTNER 1, PARTNER 2: 32x16 sprites, 8 tiles each) in the translation's
// pixels (bit k of the mask: label k there)
extern const int gPortTeamRoleMask;
extern const uint8_t gPortTeamRoles[3][8 * 32];
// the battle command cross's letters in the language (H R L: es C D I, pt-BR C D E), 12 tiles as
// gBattleUiSpriteTiles' 0x10-0x15 and 0x18-0x1D (mask 0: the game's)
extern const int gPortCrossIconMask;
extern const uint8_t gPortCrossIcons[12 * 32];
// Yes / No of the choice menus in the language, as gChoiceMenuLabelTiles unpacked (mask 0: the game's)
extern const int gPortChoiceWordMask;
extern const uint8_t gPortChoiceWords[9 * 32];
void port_ui_choice_words(void); // after the game unpacks its own (BG VRAM + 0x26E0)
const uint8_t *port_ui_cross_icons(const uint8_t *game); // the language's, else game
void port_ui_team_roles(void); // after the game loads them (OBJ tiles 0x364-0x37B)

extern const struct PortUiScreen gPortUiScreens[];
extern const int gPortUiScreenCount;


// Every language's UI data is in the build (build_native/ui_text_<lang>.c, its names with _<lang>, each file
// with PORT_UI_LANG_FILE defined); gPortUi is the one shown, the names above read through it (port_ui_set_lang).
struct PortUiLang {
    const char *code, *name; // "pt-BR", "PORTUGUÊS"
    const struct PortFont *Fonts;
    const int *FontCount;
    const int *FontLabel;
    const int *FontTitle;
    const int *FontMenu;
    const int *FontMsgU;
    const struct PortMsgFace *MsgFaces;
    const int *MsgFaceCount;
    const uint32_t *MsgUnicode;
    const uint8_t *IconAtlas;
    const int *IconAtlasW;
    const int *IconAtlasH;
    const int *IconCount;
    const int *IconSetCount;
    const struct PortIconRect *Icons;
    const uint16_t (*IconInk)[2];
    const char *const *IconNames;
    const struct PortOptText *OptText;
    const struct PortOptArt *OptArt;
    const int *FieldLabelMask;
    const uint8_t (*FieldLabels)[24 * 32];
    const int *TeamRoleMask;
    const uint8_t (*TeamRoles)[8 * 32];
    const int *CrossIconMask;
    const uint8_t *CrossIcons;
    const int *ChoiceWordMask;
    const uint8_t *ChoiceWords;
    const struct PortUiScreen *UiScreens;
    const int *UiScreenCount;
};
extern const struct PortUiLang *const gPortUiLangs[];
extern const int gPortUiLangCount, gPortUiLangDefault; // the build's --lang
#ifndef PORT_UI_LANG_FILE
extern const struct PortUiLang *gPortUi;
int port_ui_lang(void);             // the index shown
void port_ui_set_lang(int k);       // from the next screen on (the options screen at once)
int port_ui_lang_find(const char *code);
#define gPortFonts (gPortUi->Fonts)
#define gPortFontCount (*gPortUi->FontCount)
#define gPortFontLabel (*gPortUi->FontLabel)
#define gPortFontTitle (*gPortUi->FontTitle)
#define gPortFontMenu (*gPortUi->FontMenu)
#define gPortFontMsgU (*gPortUi->FontMsgU)
#define gPortMsgFaces (gPortUi->MsgFaces)
#define gPortMsgFaceCount (*gPortUi->MsgFaceCount)
#define gPortMsgUnicode (gPortUi->MsgUnicode)
#define gPortIconAtlas (gPortUi->IconAtlas)
#define gPortIconAtlasW (*gPortUi->IconAtlasW)
#define gPortIconAtlasH (*gPortUi->IconAtlasH)
#define gPortIconCount (*gPortUi->IconCount)
#define gPortIconSetCount (*gPortUi->IconSetCount)
#define gPortIcons (gPortUi->Icons)
#define gPortIconInk (gPortUi->IconInk)
#define gPortIconNames (gPortUi->IconNames)
#define gPortOptText (gPortUi->OptText)
#define gPortOptArt (gPortUi->OptArt)
#define gPortFieldLabelMask (*gPortUi->FieldLabelMask)
#define gPortFieldLabels (gPortUi->FieldLabels)
#define gPortTeamRoleMask (*gPortUi->TeamRoleMask)
#define gPortTeamRoles (gPortUi->TeamRoles)
#define gPortCrossIconMask (*gPortUi->CrossIconMask)
#define gPortCrossIcons (gPortUi->CrossIcons)
#define gPortChoiceWordMask (*gPortUi->ChoiceWordMask)
#define gPortChoiceWords (gPortUi->ChoiceWords)
#define gPortUiScreens (gPortUi->UiScreens)
#define gPortUiScreenCount (*gPortUi->UiScreenCount)
#endif

#endif
