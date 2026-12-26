// Packs: the Shingata / Navi content rebuilt from the player's own ROM (port_packs.h). Self-contained (its own LZ77
// and Malias code, as tools/native/pack_recipe.py and ../Medabots/tools/codecs_gba.py, mini_palette.py): an import
// runs on the first-run screen, before the game image is loaded.
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <commdlg.h>
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port_packs.h"

extern uint32_t gPortImageSize;               // port_mem.c: the game image's bytes
const char *port_data_dir(void);              // port_import.c
const char *port_exe_dir(void);
uint32_t port_crc32(const uint8_t *p, size_t n);

#define MAX_PACKS 8
#define IMAGE_MAX 0x2000000u

static uint32_t sImageCrc;
static struct {
    char id[16];
    int known, present;
    int added, off; // its file in the data folder; turned off on the MODS tab (packs\<id>.off: not applied)
} sPack[MAX_PACKS];
static int sPackN;

// The game image as the packs write it (the one place this file reaches GBA memory).
static uint8_t *image(uint32_t off) {
    return (uint8_t *)(uintptr_t)(0x08000000u + off);
}

void port_packs_set_image_crc(uint32_t crc) {
    sImageCrc = crc;
}

// ---------------------------------------------------------------- codecs

static uint8_t *lz77_decode(const uint8_t *rom, size_t len, uint32_t at, uint32_t *out_len) {
    uint32_t n, o = 0, s;
    uint8_t *out;
    if (at > len || len - at < 4 || rom[at] != 0x10)
        return NULL;
    n = rom[at + 1] | rom[at + 2] << 8 | (uint32_t)rom[at + 3] << 16;
    out = malloc(n ? n : 1);
    s = at + 4;
    while (out && o < n) {
        uint8_t flags;
        int bit;
        if (s >= len)
            goto bad;
        flags = rom[s++];
        for (bit = 0; bit < 8 && o < n; bit++) {
            if (flags & (0x80 >> bit)) {
                uint32_t count, dist, k;
                if (s + 2 > len)
                    goto bad;
                count = (rom[s] >> 4) + 3, dist = (((rom[s] & 0xF) << 8) | rom[s + 1]) + 1;
                s += 2;
                if (dist > o)
                    goto bad;
                for (k = 0; k < count && o < n; k++, o++)
                    out[o] = out[o - dist];
            } else {
                if (s >= len)
                    goto bad;
                out[o++] = rom[s++];
            }
        }
    }
    *out_len = n;
    return out;
bad:
    free(out);
    return NULL;
}

// LZ77 with literals only (codecs_gba.lz77_store): flag 0 before each 8 bytes, padded to a word.
static uint8_t *lz77_store(const uint8_t *p, uint32_t n, uint32_t *out_len) {
    uint32_t cap = 4 + n + (n + 7) / 8 + 4, o = 0, i;
    uint8_t *out = malloc(cap);
    if (!out)
        return NULL;
    out[o++] = 0x10, out[o++] = n & 0xFF, out[o++] = (n >> 8) & 0xFF, out[o++] = (n >> 16) & 0xFF;
    for (i = 0; i < n; i += 8) {
        uint32_t k = n - i < 8 ? n - i : 8;
        out[o++] = 0;
        memcpy(out + o, p + i, k);
        o += k;
    }
    while (o % 4)
        out[o++] = 0;
    *out_len = o;
    return out;
}

static uint8_t *malias_decode(const uint8_t *rom, size_t len, uint32_t at, uint32_t *out_len) {
    uint32_t n, o = 0, s;
    uint8_t *out;
    if (at > len || len - at < 6 || rom[at] != 'L' || rom[at + 1] != 'e')
        return NULL;
    n = rom[at + 2] | rom[at + 3] << 8 | (uint32_t)rom[at + 4] << 16;
    out = malloc(n + 3); // a last 3-byte literal may run past n (cut there); copies stop at n
    s = at + 6;
    while (out && o < n) {
        uint8_t cmd;
        int op;
        if (s >= len)
            goto bad;
        cmd = rom[s++];
        for (op = 0; op < 4 && o < n; op++, cmd >>= 2) {
            uint32_t mode = cmd & 3, dist, count, k;
            if (mode == 0) {
                uint32_t v;
                if (s + 2 > len)
                    goto bad;
                v = rom[s] | rom[s + 1] << 8;
                s += 2;
                dist = (v & 0xFFF) + 5, count = (v >> 12) + 3;
            } else if (mode == 1) {
                if (s >= len)
                    goto bad;
                dist = (rom[s] & 3) + 1, count = (rom[s] >> 2) + 2;
                s++;
            } else {
                k = mode == 2 ? 1 : 3;
                if (s + k > len)
                    goto bad;
                memcpy(out + o, rom + s, k);
                s += k, o += k;
                continue;
            }
            if (dist > o)
                goto bad;
            for (k = 0; k < count && o < n; k++, o++) // as the Python decoder, which cuts the output at n
                out[o] = out[o - dist];
        }
    }
    *out_len = n;
    return out;
bad:
    free(out);
    return NULL;
}

// Malias with literals only (mini_palette.malias_store): 3-byte literals while 3 bytes are left, then 1-byte ones.
static uint8_t *malias_store(const uint8_t *p, uint32_t n, uint32_t *out_len) {
    uint32_t cap = 6 + n + n / 3 + 8, o = 0, i = 0;
    uint8_t *out = malloc(cap);
    if (!out)
        return NULL;
    out[o++] = 'L', out[o++] = 'e', out[o++] = n & 0xFF, out[o++] = (n >> 8) & 0xFF, out[o++] = (n >> 16) & 0xFF;
    out[o++] = 0;
    while (i < n) {
        uint32_t cmd_at = o++, cmd = 0;
        int op;
        for (op = 0; op < 4 && i < n; op++) {
            uint32_t k = n - i >= 3 ? 3 : 1;
            cmd |= (k == 3 ? 3u : 2u) << (2 * op);
            memcpy(out + o, p + i, k);
            o += k, i += k;
        }
        out[cmd_at] = (uint8_t)cmd;
    }
    *out_len = o;
    return out;
}

static void flip(uint8_t *px, uint32_t w, uint32_t h) {
    uint32_t across = w / 8, ty, tx, row, b;
    uint8_t *src = malloc(w * h / 2);
    if (!src)
        return;
    memcpy(src, px, w * h / 2);
    for (ty = 0; ty < h / 8; ty++)
        for (tx = 0; tx < across; tx++) {
            uint32_t fr = 32 * (ty * across + tx), to = 32 * (ty * across + across - 1 - tx);
            for (row = 0; row < 8; row++)
                for (b = 0; b < 4; b++) {
                    uint8_t v = src[fr + 4 * row + b];
                    px[to + 4 * row + 3 - b] = (uint8_t)((v >> 4) | (v << 4));
                }
        }
    free(src);
}

// ---------------------------------------------------------------- recipes

static uint8_t *read_all(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long n;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = n > 0 && n < 0x4000000 ? malloc(n) : NULL;
    if (buf && fread(buf, 1, n, f) != (size_t)n)
        free(buf), buf = NULL;
    fclose(f);
    *len = buf ? (size_t)n : 0;
    return buf;
}

static uint32_t le32(const uint8_t *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static int op_size(uint8_t kind) {
    return kind == 3 ? 20 : 16;
}

// Replays recipe rc (len rn) on rom into a pack file at out_path. 1 ok.
static int replay(const uint8_t *rc, size_t rn, const uint8_t *rom, size_t len, const char *out_path) {
    uint32_t count = le32(rc + 12), k;
    size_t at = 16;
    FILE *f;
    char tmp[1200];
    snprintf(tmp, sizeof(tmp), "%s.tmp", out_path);
    f = fopen(tmp, "wb");
    if (!f)
        return 0;
    fwrite("MBPAK1\0\0", 1, 8, f);
    fwrite(&sImageCrc, 4, 1, f);
    fwrite(&count, 4, 1, f);
    for (k = 0; k < count; k++) {
        uint8_t kind, *piece = NULL, *px;
        uint32_t dst, src, plen = 0, n;
        if (at + 16 > rn || at + op_size(rc[at]) > rn)
            goto bad;
        kind = rc[at], dst = le32(rc + at + 4), src = le32(rc + at + 8);
        if (kind == 1) {
            n = le32(rc + at + 12);
            if (src > len || n > len - src)
                goto bad;
            piece = malloc(n ? n : 1);
            if (piece)
                memcpy(piece, rom + src, n), plen = n;
        } else if (kind == 2) {
            uint32_t w = rc[at + 12] | rc[at + 13] << 8, h = rc[at + 14] | rc[at + 15] << 8;
            px = lz77_decode(rom, len, src, &n);
            if (!px || n < w * h / 2)
                goto bad;
            flip(px, w, h);
            piece = lz77_store(px, n, &plen);
            free(px);
        } else if (kind == 3) {
            uint8_t lut[16];
            uint32_t i;
            for (i = 0; i < 8; i++)
                lut[2 * i] = rc[at + 12 + i] & 15, lut[2 * i + 1] = rc[at + 12 + i] >> 4;
            px = malias_decode(rom, len, src, &n);
            if (!px)
                goto bad;
            for (i = 0; i < n; i++)
                px[i] = (uint8_t)(lut[px[i] & 15] | lut[px[i] >> 4] << 4);
            piece = malias_store(px, n, &plen);
            free(px);
        } else
            goto bad;
        if (!piece || dst > IMAGE_MAX || plen > IMAGE_MAX - dst) {
            free(piece);
            goto bad;
        }
        fwrite(&dst, 4, 1, f);
        fwrite(&plen, 4, 1, f);
        fwrite(piece, 1, plen, f);
        free(piece);
        at += op_size(kind);
    }
    fclose(f);
    return MoveFileExA(tmp, out_path, MOVEFILE_REPLACE_EXISTING) != 0;
bad:
    fclose(f);
    remove(tmp);
    return 0;
}

static void pack_path(const char *id, char *out, size_t n) {
    snprintf(out, n, "%spacks\\%s.bin", port_data_dir(), id);
}

static void off_path(const char *id, char *out, size_t n) {
    snprintf(out, n, "%spacks\\%s.off", port_data_dir(), id);
}

static int file_there(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

int port_pack_import(const uint8_t *rom, size_t len, char *pack, size_t pn, const char **why) {
    char pattern[1100], dir[1100];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    uint32_t crc;
    int ok = 0;
    *why = "pfr_err_read";
    if (!rom || !len)
        return 0;
    crc = port_crc32(rom, len);
    *why = "pfr_err_pack_rom";
    snprintf(pattern, sizeof(pattern), "%spacks\\*.rcp", port_exe_dir());
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do {
        char path[1200], out[1200], id[16];
        size_t rn;
        uint8_t *rc;
        const char *dot = strchr(fd.cFileName, '.');
        snprintf(path, sizeof(path), "%spacks\\%s", port_exe_dir(), fd.cFileName);
        rc = read_all(path, &rn);
        if (!rc || rn < 16 || memcmp(rc, "MBRCP1", 6) || le32(rc + 8) != crc || !dot) {
            free(rc);
            continue;
        }
        snprintf(id, sizeof(id), "%.*s", (int)(dot - fd.cFileName), fd.cFileName);
        snprintf(dir, sizeof(dir), "%spacks", port_data_dir());
        _mkdir(dir);
        pack_path(id, out, sizeof(out));
        ok = replay(rc, rn, rom, len, out);
        free(rc);
        if (ok)
            snprintf(pack, pn, "%s", id);
        else
            *why = "pfr_err_write";
        break;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return ok;
}

// ---------------------------------------------------------------- boot

static int find_pack(const char *id) {
    int k;
    for (k = 0; k < sPackN; k++)
        if (!strcmp(sPack[k].id, id))
            return k;
    return -1;
}

// The first ops of a recipe of id: their places hold something (the content is in the image).
static int probe(const char *id) {
    char pattern[1100], path[1200];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    size_t rn, at = 16;
    uint8_t *rc;
    uint32_t count, k, filled = 0, seen = 0;
    snprintf(pattern, sizeof(pattern), "%spacks\\%s.*.rcp", port_exe_dir(), id);
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return -1; // no recipe: not split, the content is the image's own
    snprintf(path, sizeof(path), "%spacks\\%s", port_exe_dir(), fd.cFileName);
    FindClose(h);
    rc = read_all(path, &rn);
    if (!rc || rn < 16)
        return free(rc), -1;
    count = le32(rc + 12);
    for (k = 0; k < count && k < 32 && at + 16 <= rn; k++) {
        uint32_t dst = le32(rc + at + 4), i;
        int any = 0;
        if (dst < IMAGE_MAX - 16) {
            for (i = 0; i < 16; i++)
                any |= image(dst)[i];
            filled += any != 0, seen++;
        }
        at += op_size(rc[at]);
    }
    free(rc);
    return seen && filled * 2 > seen;
}

static void apply_cache(const char *id) {
    char path[1200];
    size_t n, at = 16;
    uint8_t *p;
    uint32_t count, k;
    pack_path(id, path, sizeof(path));
    p = read_all(path, &n);
    if (!p || n < 16 || memcmp(p, "MBPAK1", 6) || le32(p + 8) != sImageCrc) {
        if (p)
            fprintf(stderr, "port: %s: made for another build; import its ROM again\n", path);
        free(p);
        return;
    }
    count = le32(p + 12);
    for (k = 0; k < count && n - at >= 8; k++) {
        uint32_t dst = le32(p + at), len = le32(p + at + 4);
        // every bound without a sum that can wrap (the process is 32-bit): a corrupted file stops here
        if (len > n - at - 8 || dst > gPortImageSize || len > gPortImageSize - dst) {
            fprintf(stderr, "port: %s: corrupted at entry %u; import its ROM again\n", path, k);
            break;
        }
        memcpy(image(dst), p + at + 8, len);
        at += 8 + len;
    }
    free(p);
}

void port_packs_boot(void) {
    int k;
    sPackN = 0;
    for (k = 0; gPortPackIds[k].id && sPackN < MAX_PACKS; k++) {
        int pr;
        char path[1200];
        snprintf(sPack[sPackN].id, sizeof(sPack[sPackN].id), "%s", gPortPackIds[k].id);
        pack_path(gPortPackIds[k].id, path, sizeof(path));
        sPack[sPackN].added = file_there(path);
        off_path(gPortPackIds[k].id, path, sizeof(path));
        sPack[sPackN].off = file_there(path);
        if (sImageCrc && !sPack[sPackN].off)
            apply_cache(gPortPackIds[k].id);
        pr = probe(gPortPackIds[k].id);
        sPack[sPackN].known = pr >= 0;
        sPack[sPackN].present = pr != 0;
        fprintf(stderr, "port: pack %s: %s\n", gPortPackIds[k].id,
                pr < 0 ? "in the image (no recipe)" : pr ? "present" : "absent");
        sPackN++;
    }
}

int port_pack_present(const char *id) {
    int k = find_pack(id);
    return k < 0 || sPack[k].present;
}

int port_pack_known(const char *id) {
    int k = find_pack(id);
    return k >= 0 && sPack[k].known;
}

int port_bot_in_absent_pack(uint32_t id) {
    int k;
    for (k = 0; gPortPackIds[k].id; k++)
        if ((int)id >= gPortPackIds[k].first && (int)id <= gPortPackIds[k].last)
            return !port_pack_present(gPortPackIds[k].id);
    return 0;
}

// ---------------------------------------------------------------- the options' MODS tab (src/menu/options_screen.c)
// One row per pack the exe has a recipe for, in gPortPackIds' order.
static int sImportedNow[MAX_PACKS];

static int row_pack(int k) {
    int i, n = 0;
    for (i = 0; i < sPackN; i++)
        if (sPack[i].known && n++ == k)
            return i;
    return -1;
}

int port_pack_row_count(void) {
    int i, n = 0;
    for (i = 0; i < sPackN; i++)
        n += sPack[i].known;
    return n;
}

const char *port_pack_row_label(int k) {
    static char key[24];
    int i = row_pack(k);
    snprintf(key, sizeof(key), "pcp_%s", i >= 0 ? sPack[i].id : "");
    return key;
}

// In a game (the field menu's options) whose ruleset does not use row k's pack: KABUTO, KUWAGATA and 2CORE none,
// SHINGATA / NAVI their own, the Expanded both. Its ROM is not picked there (the row in grey).
const char *port_ruleset(void); // port_save.c
int port_pack_row_unused(int k) {
    const char *rs = port_ruleset();
    int i = row_pack(k);
    if (i < 0 || !rs || !strcmp(rs, "expanded"))
        return 0;
    return strcmp(rs, sPack[i].id) != 0;
}

// 0 not added (A picks its ROM), 1 on, 2 imported now (in from the next start), 3 off (turned off on the tab).
static int sToggled[MAX_PACKS]; // turned on / off now: from the next start
int port_pack_row_state(int k) {
    int i = row_pack(k);
    if (i < 0)
        return 0;
    if (sImportedNow[i])
        return 2;
    if (!sPack[i].added && !sPack[i].present)
        return 0;
    return sPack[i].off ? 3 : 1;
}

int port_pack_row_toggled(int k) {
    int i = row_pack(k);
    return i >= 0 && sToggled[i];
}

// An added pack on / off: packs\<id>.off made or removed; the boot reads it (from the next start). 1 done.
int port_pack_row_toggle(int k) {
    char path[1200];
    int i = row_pack(k);
    if (i < 0 || port_pack_row_state(k) == 0 || port_pack_row_state(k) == 2)
        return 0;
    off_path(sPack[i].id, path, sizeof(path));
    if (sPack[i].off) {
        if (remove(path))
            return 0;
    } else {
        FILE *f = fopen(path, "wb");
        if (!f)
            return 0;
        fclose(f);
    }
    sPack[i].off ^= 1, sToggled[i] ^= 1;
    return 1;
}

int port_pack_row_pick(int k) {
    wchar_t path[1024] = L"";
    OPENFILENAMEW ofn;
    size_t len = 0;
    uint8_t *rom = NULL;
    char pack[16];
    const char *why = "pfr_err_read";
    int ok, i;
    FILE *f;
    (void)k;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = L"Game Boy Advance (*.gba)\0*.gba\0*.*\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = 1024;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn))
        return 0;
    f = _wfopen(path, L"rb"); // any name: accents, Japanese
    if (f) {
        long n;
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fseek(f, 0, SEEK_SET);
        rom = n > 0 && n < 0x4000000 ? malloc(n) : NULL;
        if (rom && fread(rom, 1, n, f) == (size_t)n)
            len = (size_t)n;
        fclose(f);
    }
    ok = port_pack_import(len ? rom : NULL, len, pack, sizeof(pack), &why);
    free(rom);
    if (ok && (i = find_pack(pack)) >= 0) {
        char off[1200];
        off_path(pack, off, sizeof(off));
        remove(off); // a ROM chosen again: the pack on
        sImportedNow[i] = 1;
    }
    fprintf(stderr, "port: pack ROM: %s\n", ok ? pack : why);
    return ok;
}

// The pack's file in the data folder is there and made for this build's image (the first-run screen's OK).
int port_pack_cached(const char *id) {
    char path[1200];
    uint8_t head[16];
    FILE *f;
    size_t n;
    pack_path(id, path, sizeof(path));
    f = fopen(path, "rb");
    if (!f)
        return 0;
    n = fread(head, 1, sizeof(head), f);
    fclose(f);
    return n == sizeof(head) && !memcmp(head, "MBPAK1", 6) && le32(head + 8) == sImageCrc;
}
