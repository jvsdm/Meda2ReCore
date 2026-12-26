// A small PNG reader (port_png.h): zlib inflate (stored, fixed and dynamic Huffman blocks, after RFC 1950 / 1951)
// and the PNG filters (RFC 2083). The checksums are not checked: a broken file fails on its data.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port_png.h"

// ---------------------------------------------------------------- inflate
struct In {
    const uint8_t *p;
    uint32_t len, pos;
    uint32_t bits;
    int nbits;
    uint8_t *out;
    uint32_t olen, ocap;
    int bad;
};

static int bits(struct In *s, int n) {
    uint32_t v;
    while (s->nbits < n) {
        if (s->pos >= s->len) {
            s->bad = 1;
            return 0;
        }
        s->bits |= (uint32_t)s->p[s->pos++] << s->nbits;
        s->nbits += 8;
    }
    v = s->bits & ((1u << n) - 1);
    s->bits >>= n;
    s->nbits -= n;
    return (int)v;
}

static void emit(struct In *s, uint8_t b) {
    if (s->olen == s->ocap) {
        if (s->olen >= 64u << 20) { // 64 MB: no art of a mod is that big
            s->bad = 1;
            return;
        }
        s->ocap = s->ocap ? s->ocap * 2 : 65536;
        s->out = realloc(s->out, s->ocap);
    }
    s->out[s->olen++] = b;
}

struct Huff {
    uint16_t count[16], sym[320];
};

static int huff_build(struct Huff *h, const uint8_t *lens, int n) {
    uint16_t off[16];
    int i, left = 1;
    memset(h->count, 0, sizeof(h->count));
    for (i = 0; i < n; i++)
        h->count[lens[i]]++;
    h->count[0] = 0;
    for (i = 1; i < 16; i++) {
        left <<= 1;
        left -= h->count[i];
        if (left < 0)
            return -1; // over-subscribed
    }
    off[1] = 0;
    for (i = 1; i < 15; i++)
        off[i + 1] = off[i] + h->count[i];
    for (i = 0; i < n; i++)
        if (lens[i])
            h->sym[off[lens[i]]++] = (uint16_t)i;
    return 0;
}

static int decode(struct In *s, const struct Huff *h) {
    int code = 0, first = 0, index = 0, len;
    for (len = 1; len < 16; len++) {
        code |= bits(s, 1);
        if (s->bad)
            return -1;
        if (code - first < h->count[len])
            return h->sym[index + code - first];
        index += h->count[len];
        first = (first + h->count[len]) << 1;
        code <<= 1;
    }
    s->bad = 1;
    return -1;
}

static const uint16_t kLenBase[] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                    31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t kLenExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t kDistBase[] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                     193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t kDistExtra[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

static int codes(struct In *s, const struct Huff *lit, const struct Huff *dist) {
    for (;;) {
        int sym = decode(s, lit);
        if (sym < 0)
            return -1;
        if (sym < 256)
            emit(s, (uint8_t)sym);
        else if (sym == 256)
            return 0;
        else {
            int len, d;
            uint32_t from;
            sym -= 257;
            if (sym >= 29)
                return -1;
            len = kLenBase[sym] + bits(s, kLenExtra[sym]);
            d = decode(s, dist);
            if (d < 0 || d >= 30)
                return -1;
            d = kDistBase[d] + bits(s, kDistExtra[d]);
            if (s->bad || (uint32_t)d > s->olen)
                return -1;
            from = s->olen - (uint32_t)d;
            while (len--)
                emit(s, s->out[from++]);
        }
        if (s->bad)
            return -1;
    }
}

static int inflate_zlib(const uint8_t *p, uint32_t len, uint8_t **out, uint32_t *olen) {
    struct In s;
    int last;
    memset(&s, 0, sizeof(s));
    if (len < 2 || (p[0] & 15) != 8 || ((p[0] << 8) | p[1]) % 31 || (p[1] & 0x20))
        return -1;
    s.p = p + 2, s.len = len - 2;
    do {
        int type;
        last = bits(&s, 1);
        type = bits(&s, 2);
        if (s.bad)
            break;
        if (type == 0) { // stored
            uint32_t n;
            s.bits = 0, s.nbits = 0;
            if (s.pos + 4 > s.len) {
                s.bad = 1;
                break;
            }
            n = s.p[s.pos] | s.p[s.pos + 1] << 8;
            if ((n ^ (s.p[s.pos + 2] | s.p[s.pos + 3] << 8)) != 0xFFFF || s.pos + 4 + n > s.len) {
                s.bad = 1;
                break;
            }
            s.pos += 4;
            while (n--)
                emit(&s, s.p[s.pos++]);
        } else if (type == 1) { // fixed
            static struct Huff lit, dist;
            static int ready;
            if (!ready) {
                uint8_t l[288];
                int i;
                for (i = 0; i < 288; i++)
                    l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                huff_build(&lit, l, 288);
                for (i = 0; i < 30; i++)
                    l[i] = 5;
                huff_build(&dist, l, 30);
                ready = 1;
            }
            if (codes(&s, &lit, &dist))
                s.bad = 1;
        } else if (type == 2) { // dynamic
            static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            struct Huff lit, dist, cl;
            uint8_t l[320];
            int nlen = bits(&s, 5) + 257, ndist = bits(&s, 5) + 1, ncode = bits(&s, 4) + 4, i;
            if (s.bad || nlen > 286 || ndist > 30)
                s.bad = 1;
            memset(l, 0, sizeof(l));
            for (i = 0; i < ncode && !s.bad; i++)
                l[order[i]] = (uint8_t)bits(&s, 3);
            if (s.bad || huff_build(&cl, l, 19)) {
                s.bad = 1;
                break;
            }
            for (i = 0; i < nlen + ndist && !s.bad;) {
                int sym = decode(&s, &cl), rep = 0, val = 0;
                if (sym < 0)
                    break;
                if (sym < 16) {
                    l[i++] = (uint8_t)sym;
                    continue;
                }
                if (sym == 16) {
                    if (!i) {
                        s.bad = 1;
                        break;
                    }
                    val = l[i - 1], rep = 3 + bits(&s, 2);
                } else if (sym == 17)
                    rep = 3 + bits(&s, 3);
                else
                    rep = 11 + bits(&s, 7);
                if (i + rep > nlen + ndist) {
                    s.bad = 1;
                    break;
                }
                while (rep--)
                    l[i++] = (uint8_t)val;
            }
            if (s.bad || huff_build(&lit, l, nlen) || huff_build(&dist, l + nlen, ndist) || codes(&s, &lit, &dist))
                s.bad = 1;
        } else
            s.bad = 1;
    } while (!last && !s.bad);
    if (s.bad) {
        free(s.out);
        return -1;
    }
    *out = s.out, *olen = s.olen;
    return 0;
}

// ---------------------------------------------------------------- PNG
static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int paeth(int a, int b, int c) {
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

static int failf(char *err, int errlen, const char *why) {
    snprintf(err, errlen, "%s", why);
    return -1;
}

int port_png_decode(const uint8_t *d, uint32_t len, struct PortPng *o, char *err, int errlen) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    uint8_t *z = NULL, *raw = NULL, *prev, *cur;
    uint32_t zlen = 0, rlen, pos = 8, stride, need, y, x;
    int depth = 0, ctype = -1, chans, bpp, have_trns = 0, i;
    uint8_t trns_rgb[6] = {0};
    memset(o, 0, sizeof(*o));
    for (i = 0; i < 256; i++)
        o->pal[i][3] = 255;
    if (len < 8 || memcmp(d, sig, 8))
        return failf(err, errlen, "not a PNG");
    while (pos + 12 <= len) {
        uint32_t n = be32(d + pos);
        const uint8_t *t = d + pos + 4, *c = d + pos + 8;
        if (n > len - pos - 12) {
            free(z);
            return failf(err, errlen, "broken PNG (a chunk past the end)");
        }
        if (!memcmp(t, "IHDR", 4) && n >= 13) {
            o->w = (int)be32(c), o->h = (int)be32(c + 4), depth = c[8], ctype = c[9];
            if (c[12]) {
                free(z);
                return failf(err, errlen, "interlaced PNGs are not supported (save it without interlacing)");
            }
        } else if (!memcmp(t, "PLTE", 4)) {
            o->npal = (int)(n / 3 > 256 ? 256 : n / 3);
            for (i = 0; i < o->npal; i++)
                o->pal[i][0] = c[3 * i], o->pal[i][1] = c[3 * i + 1], o->pal[i][2] = c[3 * i + 2];
        } else if (!memcmp(t, "tRNS", 4)) {
            have_trns = 1;
            if (ctype == 3)
                for (i = 0; i < (int)n && i < 256; i++)
                    o->pal[i][3] = c[i];
            else
                memcpy(trns_rgb, c, n < 6 ? n : 6);
        } else if (!memcmp(t, "IDAT", 4)) {
            z = realloc(z, zlen + n + 1);
            memcpy(z + zlen, c, n);
            zlen += n;
        } else if (!memcmp(t, "IEND", 4))
            break;
        pos += n + 12;
    }
    chans = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
    if (!chans || o->w <= 0 || o->h <= 0 || o->w > 4096 || o->h > 4096 ||
        (ctype == 3 ? (depth != 1 && depth != 2 && depth != 4 && depth != 8) : depth != 8)) {
        free(z);
        return failf(err, errlen, "unsupported PNG (8-bit RGB / RGBA / grey, or a palette of 1-8 bits)");
    }
    if (!zlen || inflate_zlib(z, zlen, &raw, &rlen)) {
        free(z);
        return failf(err, errlen, "broken PNG (its image data does not unpack)");
    }
    free(z);
    stride = ((uint32_t)o->w * chans * depth + 7) / 8;
    need = (stride + 1) * (uint32_t)o->h;
    if (rlen < need) {
        free(raw);
        return failf(err, errlen, "broken PNG (its image data is short)");
    }
    bpp = (chans * depth + 7) / 8;
    prev = calloc(1, stride);
    for (y = 0; y < (uint32_t)o->h; y++) { // unfilter in place
        uint8_t f = raw[y * (stride + 1)];
        cur = raw + y * (stride + 1) + 1;
        for (x = 0; x < stride; x++) {
            int a = x >= (uint32_t)bpp ? cur[x - bpp] : 0, b = prev[x], c = x >= (uint32_t)bpp ? prev[x - bpp] : 0;
            cur[x] = (uint8_t)(cur[x] + (f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : f == 4 ? paeth(a, b, c) : 0));
        }
        if (f > 4) {
            free(prev);
            free(raw);
            return failf(err, errlen, "broken PNG (an unknown row filter)");
        }
        memcpy(prev, cur, stride);
    }
    free(prev);
    o->indexed = ctype == 3;
    o->rgba = malloc((size_t)o->w * o->h * 4);
    if (o->indexed)
        o->idx = malloc((size_t)o->w * o->h);
    for (y = 0; y < (uint32_t)o->h; y++) {
        cur = raw + y * (stride + 1) + 1;
        for (x = 0; x < (uint32_t)o->w; x++) {
            uint8_t *px = o->rgba + ((size_t)y * o->w + x) * 4;
            if (ctype == 3) {
                int v = (cur[x * depth / 8] >> (8 - depth - (int)(x * depth % 8))) & ((1 << depth) - 1);
                o->idx[(size_t)y * o->w + x] = (uint8_t)v;
                memcpy(px, o->pal[v], 4);
            } else {
                const uint8_t *s = cur + x * chans;
                px[0] = s[0], px[1] = chans >= 3 ? s[1] : s[0], px[2] = chans >= 3 ? s[2] : s[0];
                px[3] = chans == 4 ? s[3] : chans == 2 ? s[1] : 255;
                if (have_trns && (chans == 1 ? s[0] == trns_rgb[1]
                                             : chans == 3 && s[0] == trns_rgb[1] && s[1] == trns_rgb[3] && s[2] == trns_rgb[5]))
                    px[3] = 0;
            }
        }
    }
    free(raw);
    return 0;
}

int port_png_load(const char *path, struct PortPng *o, char *err, int errlen) {
    FILE *f = fopen(path, "rb");
    uint8_t *d;
    long n;
    int rc;
    memset(o, 0, sizeof(*o));
    if (!f)
        return failf(err, errlen, "missing");
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (16L << 20)) {
        fclose(f);
        return failf(err, errlen, n <= 0 ? "empty" : "bigger than 16 MB");
    }
    d = malloc((size_t)n);
    if (fread(d, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(d);
        return failf(err, errlen, "unreadable");
    }
    fclose(f);
    rc = port_png_decode(d, (uint32_t)n, o, err, errlen);
    free(d);
    return rc;
}

void port_png_free(struct PortPng *p) {
    free(p->idx);
    free(p->rgba);
    p->idx = p->rgba = NULL;
}
