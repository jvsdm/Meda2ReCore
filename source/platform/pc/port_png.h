// A small PNG reader for the art mods bring (docs/MODS.md): non-interlaced, 8-bit RGB / RGBA / grey(+alpha), or
// palette at 1, 2, 4 or 8 bits (with tRNS). Enough for what image editors and PIL write; no third-party code.
#ifndef PORT_PNG_H
#define PORT_PNG_H
#include <stdint.h>

struct PortPng {
    int w, h;
    int indexed;          // 1: idx holds palette indices, pal the colours (RGBA)
    uint8_t *idx;         // w * h indices (indexed only)
    uint8_t pal[256][4];  // the palette, alpha from tRNS (255 without it)
    int npal;
    uint8_t *rgba;        // w * h * 4, always
};

// 0 = ok; -1 = err holds why ("not a PNG", "interlaced PNGs are not supported", "broken data").
int port_png_load(const char *path, struct PortPng *out, char *err, int errlen);
int port_png_decode(const uint8_t *data, uint32_t len, struct PortPng *out, char *err, int errlen);
void port_png_free(struct PortPng *p);

#endif
