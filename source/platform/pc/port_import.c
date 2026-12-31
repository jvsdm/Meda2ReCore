// First-boot import, in the style of gen1recomp: the package holds no game data. The player points the game at a
// ROM they own; it is checked, turned into this build's game image by the shipped patches and kept in a private
// cache, and the ROM itself is released. Later launches read only the cache.
//
//   patches/medabots.bps      Medabots - Rokusho Version (USA) -> this build's game image
//   patches/<other>.bps       another release (Rokusho EU, Metabee USA/EU...) -> Rokusho (USA)
//
// Every patch is BPS (tools/make_bps.py in ../Medabots): it carries the CRC32 of its source and of its result, so
// a wrong ROM is refused and a bad result never reaches the cache.
#include <SDL2/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port.h"
#include "port_os.h"
#include "port_first_run.h"
#include "port_packs.h"

static uint32_t sCrcTable[256];

static uint32_t crc32_of(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    size_t i;
    if (!sCrcTable[1]) {
        uint32_t k, j;
        for (k = 0; k < 256; k++) {
            uint32_t v = k;
            for (j = 0; j < 8; j++)
                v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            sCrcTable[k] = v;
        }
    }
    for (i = 0; i < n; i++)
        c = sCrcTable[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static uint32_t le32(const uint8_t *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long n;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 0x4000000) {
        fclose(f);
        return NULL;
    }
    buf = malloc(n);
    if (buf && fread(buf, 1, n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    *len = n;
    return buf;
}

static int write_file(const char *path, const uint8_t *p, size_t n) {
    char tmp[1100];
    FILE *f;
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (!f)
        return 0;
    if (fwrite(p, 1, n, f) != n) {
        fclose(f);
        remove(tmp);
        return 0;
    }
    fclose(f);
    return port_os_replace(tmp, path);
}

// ---- BPS ----

static uint64_t bps_num(const uint8_t *p, size_t end, size_t *i) {
    uint64_t n = 0, shift = 1;
    while (*i < end) {
        uint8_t x = p[(*i)++];
        n += (x & 0x7F) * shift;
        if (x & 0x80)
            break;
        shift <<= 7;
        n += shift;
    }
    return n;
}

struct Bps {
    uint32_t src_crc, dst_crc;
};

static int bps_header(const uint8_t *p, size_t n, struct Bps *h) {
    if (n < 16 || memcmp(p, "BPS1", 4) || crc32_of(p, n - 4) != le32(p + n - 4))
        return 0;
    h->src_crc = le32(p + n - 12);
    h->dst_crc = le32(p + n - 8);
    return 1;
}

// Applies a checked patch; returns the result (malloc) or NULL.
static uint8_t *bps_apply(const uint8_t *src, size_t slen, const uint8_t *p, size_t n, size_t *olen) {
    struct Bps h;
    size_t i = 4, end, out = 0, srel = 0, trel = 0;
    uint64_t want_s, tlen, mlen;
    uint8_t *dst;
    if (!bps_header(p, n, &h) || crc32_of(src, slen) != h.src_crc)
        return NULL;
    end = n - 12;
    want_s = bps_num(p, end, &i);
    tlen = bps_num(p, end, &i);
    mlen = bps_num(p, end, &i);
    i += mlen;
    if (want_s != slen || tlen > 0x4000000)
        return NULL;
    dst = malloc(tlen ? tlen : 1);
    while (dst && i < end) {
        uint64_t d = bps_num(p, end, &i), len = (d >> 2) + 1;
        if (out + len > tlen)
            goto bad;
        switch (d & 3) {
        case 0:  // SourceRead
            if (out + len > slen)
                goto bad;
            memcpy(dst + out, src + out, len);
            out += len;
            break;
        case 1:  // TargetRead
            if (i + len > end)
                goto bad;
            memcpy(dst + out, p + i, len);
            i += len;
            out += len;
            break;
        default: {
            uint64_t o = bps_num(p, end, &i);
            int64_t off = o & 1 ? -(int64_t)(o >> 1) : (int64_t)(o >> 1);
            if ((d & 3) == 2) {  // SourceCopy
                srel += off;
                if (srel + len > slen)
                    goto bad;
                memcpy(dst + out, src + srel, len);
                srel += len;
                out += len;
            } else {  // TargetCopy (may overlap: byte by byte)
                trel += off;
                if (trel >= out)
                    goto bad;
                while (len--)
                    dst[out++] = dst[trel++];
            }
        }
        }
    }
    if (!dst || out != tlen || crc32_of(dst, out) != h.dst_crc)
        goto bad;
    *olen = out;
    return dst;
bad:
    free(dst);
    return NULL;
}

// ---- import ----

static char sExeDir[1024], sDataDir[1024];

static void path_join(char *out, size_t n, const char *dir, const char *name) {
    snprintf(out, n, "%s%s", dir, name);
}

const char *port_data_dir(void) {
    return sDataDir;
}

const char *port_exe_dir(void) {
    return sExeDir;
}

uint32_t port_crc32(const uint8_t *p, size_t n) {
    return crc32_of(p, n);
}

// Where saves and the cache live: next to the executable when "portable.txt" is there (a USB stick, and the dev
// build), else the user's app data folder.
static void find_dirs(void) {
    char *base = SDL_GetBasePath(), probe[1100];
    FILE *f;
    snprintf(sExeDir, sizeof(sExeDir), "%s", base ? base : "");
    SDL_free(base);
    path_join(probe, sizeof(probe), sExeDir, "portable.txt");
    f = fopen(probe, "rb");
    if (f) {
        fclose(f);
        snprintf(sDataDir, sizeof(sDataDir), "%s", sExeDir);
    } else {
        char *pref = SDL_GetPrefPath("", "Meda2 ReCore");
        snprintf(sDataDir, sizeof(sDataDir), "%s", pref ? pref : sExeDir);
        SDL_free(pref);
    }
}

// Turns a ROM the player has into the game image: directly by patches/medabots.bps, or first into Rokusho (USA)
// by one of the other patches. Returns the image (malloc) or NULL; *version: the patch's name (without .bps).
static uint8_t *convert(const uint8_t *rom, size_t len, const uint8_t *main, size_t mlen, size_t *olen,
                        char *version, size_t vn) {
    struct Bps mh, h;
    uint32_t crc = crc32_of(rom, len);
    char dir[1100];
    PortDir *d;
    struct PortDirent *e;
    bps_header(main, mlen, &mh);
    if (crc == mh.src_crc) {
        snprintf(version, vn, "medabots");
        return bps_apply(rom, len, main, mlen, olen);
    }
    path_join(dir, sizeof(dir), sExeDir, "patches");
    if ((d = port_opendir(dir)) != NULL) {
        while ((e = port_readdir(d)) != NULL) {
            char path[1400];
            size_t plen, mid_len, n = strlen(e->d_name);
            uint8_t *p, *mid, *out = NULL;
            if (n <= 4 || SDL_strcasecmp(e->d_name + n - 4, ".bps") || !SDL_strcasecmp(e->d_name, "medabots.bps"))
                continue;
            snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
            p = read_file(path, &plen);
            if (p && bps_header(p, plen, &h) && h.src_crc == crc && h.dst_crc == mh.src_crc) {
                mid = bps_apply(rom, len, p, plen, &mid_len);
                if (mid)
                    out = bps_apply(mid, mid_len, main, mlen, olen);
                free(mid);
            }
            free(p);
            if (out) {
                char *dot;
                snprintf(version, vn, "%s", e->d_name);
                port_closedir(d);
                if ((dot = strrchr(version, '.')))
                    *dot = 0;
                return out;
            }
        }
        port_closedir(d);
    }
    return NULL;
}

static uint8_t *sMain; // patches/medabots.bps
static size_t sMainLen;
static char sCache[1100];

const char *port_import_cache(void) {
    return sCache;
}

int port_import_rom(const uint8_t *rom, size_t len, char *version, size_t vn, const char **why) {
    size_t ilen;
    uint8_t *img = rom ? convert(rom, len, sMain, sMainLen, &ilen, version, vn) : NULL;
    int ok;
    if (!img) {
        *why = rom ? "pfr_err_rom" : "pfr_err_read";
        return 0;
    }
    ok = write_file(sCache, img, ilen);
    free(img);
    if (!ok)
        *why = "pfr_err_write";
    return ok;
}

// A dev build (tools/native/build.py): medabots.bps makes the base image (no packs' pieces); the full image next to
// the exe is accepted when its CRC is the one build.py wrote in packs/image.crc (a release has no such file).
static int dev_full_image(uint32_t crc) {
    char path[1100], line[32] = "";
    FILE *f;
    path_join(path, sizeof(path), sExeDir, "packs/image.crc");
    f = fopen(path, "r");
    if (!f)
        return 0;
    if (!fgets(line, sizeof(line), f))
        line[0] = 0;
    fclose(f);
    return line[0] && strtoul(line, NULL, 16) == crc;
}

// The data folder (saves, options.ini, the cache), before the options are read.
void port_dirs_init(void) {
    if (!sDataDir[0])
        find_dirs();
}

// Fills out with the path of the game image to load. rom_arg: --rom, or NULL.
// Order: --rom (the image itself, or a ROM to import); the cache; the setup page's (setup/game.bin); the dev image next
// to the exe; the first-run screen.
int port_import(const char *rom_arg, char *out, size_t n) {
    char main_path[1100], dev[1100], setup[1100];
    size_t len;
    uint8_t *buf;
    struct Bps mh;

    port_dirs_init();
    path_join(main_path, sizeof(main_path), sExeDir, "patches/medabots.bps");
    path_join(sCache, sizeof(sCache), sDataDir, "game.bin");
    free(sMain);
    sMain = read_file(main_path, &sMainLen);
    if (!sMain || !bps_header(sMain, sMainLen, &mh)) {
        // a dev tree without patches: the image is whatever --rom or the file next to the exe holds
        free(sMain);
        sMain = NULL;
        if (rom_arg)
            snprintf(out, n, "%s", rom_arg);
        else
            path_join(out, n, sExeDir, "medabots_rokusho.gba");
        return 1;
    }

    // the cache, or a file that already is this build's image
    {
        const char *tries[4];
        int k;
        path_join(dev, sizeof(dev), sExeDir, "medabots_rokusho.gba");
        path_join(setup, sizeof(setup), sExeDir, "setup/game.bin");
        tries[0] = rom_arg;
        tries[1] = sCache;
        tries[2] = setup;
        tries[3] = dev;
        for (k = 0; k < 4; k++) {
            if (!tries[k] || !(buf = read_file(tries[k], &len)))
                continue;
            if (crc32_of(buf, len) == mh.dst_crc) {
                free(buf);
                port_packs_set_image_crc(mh.dst_crc); // the base image: the packs are added at boot
                snprintf(out, n, "%s", tries[k]);
                return 1;
            }
            if (k != 1 && dev_full_image(crc32_of(buf, len))) { // the dev build's full image (packs inside)
                free(buf);
                snprintf(out, n, "%s", tries[k]);
                return 1;
            }
            free(buf);
            if (k == 1)
                fprintf(stderr, "port: cache %s does not match this build: importing again\n", sCache);
        }
    }

    if (rom_arg) { // --rom: a ROM to import, no screen
        char version[64];
        const char *why = "pfr_err_read";
        buf = read_file(rom_arg, &len);
        if (port_import_rom(buf, len, version, sizeof(version), &why)) {
            free(buf);
            port_packs_set_image_crc(mh.dst_crc);
            snprintf(out, n, "%s", sCache);
            fprintf(stderr, "port: imported %s (%s) -> %s\n", rom_arg, version, sCache);
            return 1;
        }
        free(buf);
        fprintf(stderr, "port: %s: %s\n", rom_arg, why);
        return 0;
    }
    port_packs_set_image_crc(mh.dst_crc); // the packs the screen imports are made for this image
    return port_first_run(out, n, gPortFirstRunScript);
}
