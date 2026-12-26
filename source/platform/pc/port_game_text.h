#ifndef PORT_GAME_TEXT_H
#define PORT_GAME_TEXT_H

#include <stdint.h>

// The game's own text in each language of the build (tools/native/game_text.py: build_native/game_text*.c): a blob
// laid out for GBA address gPortGameTextBase and the image's pointer slots (text banks, table entries) to point
// into it. A language without its text/ has no slots: the image's own text.
struct PortGameText {
    const char *code;
    const uint8_t *blob;
    const int *len;
    const uint32_t (*fix)[2];
    const int *count;
    const uint8_t *art;          // the language's graphics, decompressed: art_list {source address, offset, size}
    const uint32_t (*art_list)[3];
    const int *art_count;
};
extern const struct PortGameText gPortGameTexts[];
extern const int gPortGameTextCount;
extern const uint32_t gPortGameTextBase;

void port_game_text_sync(void); // after the image is loaded, and on every language change
// 1 while the language shown is one the HD text cannot draw yet (ja: its kana, step 4 of the unified text).
int port_game_text_gba_only(void);
// A pointer slot's value in the image itself, whatever the language shown wrote there (a mod finds a game bot by its
// English name).
uint32_t port_game_text_image_slot(const void *slot);
// The decompressors (lz_decompress_dispatch, LZ77UnComp*): the language's own version of the graphic at src, or NULL.
const uint8_t *port_art_override(const void *src, uint32_t *size);

#endif
