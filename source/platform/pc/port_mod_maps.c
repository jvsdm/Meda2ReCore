// Maps in mods (port_mod_maps.h). The pieces are built as tools/maps_build.py segment_bytes builds them.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define PORT_AREA_IMAGE_TABLES // here gAreaBgTiles & co. are the image's; the game reads the copies below
#include "port_os.h"
#include "port_game.h"
#include "port_mod_maps.h"
#include "port_png.h"
#include "port_rulesets.h"
#include "third_party/cJSON.h"

extern uint32_t gPortImageSize;

#define NAREAS 65535 // area ids 0-65534 (the field's id: area_id + its high byte, include/variables.h)
#define NIMAGE 192 // the image's areas (0-191, data/maps)
#define NSHEETS 336 // the image's gFieldSpriteTiles / gFieldSpritePalettes (tools/field_sheets.py SHEETS)
#define PORT_NSHEETS 65535 // the port's: sheets 336-65534 are new sheets of a mod (sheets/NNN.png)
#define NPORTRAITS 176 // the image's gPortraitTiles / gPortraitPalettes
#define PORT_NPORTRAITS 255 // the port's: 176-254 are new characters of a mod (portraits/NNN.png); 0xFF = none
#define PORTRAIT_BYTES 0x800 // 8x8 tiles 4bpp, row by row
#define SHEET_BYTES 0x900 // 12 frames of 16x24 (2x3 tiles 4bpp): 0-2 back, 3-5 front, 6-11 side
#define MAX_MODS 32
#define COL_CHARS ".#23456789abcdefghijklmnopqrstuvwxyz"

enum { K_COLLISION, K_TILEANIM, K_EXITS, K_WARPS, K_SPRITES, K_NPCS, K_SEGS };
static const char *const kSegName[K_SEGS] = {"collision", "tileanim", "exits", "warps", "sprites", "npcs"};

struct Fix {          // bytes written at an address of the image: a pointer slot or a per-area table's bytes
    uint32_t addr;
    uint8_t len, bytes[12];
};

struct ExitMsg {      // a mod exit's message: exits of area-owner `owner` with value `local` show text `msg`
    int32_t owner;
    uint8_t local;
    uint16_t id;
    uint32_t msg;
};

// A free tileset (area.json "tileset_png", docs/MODS.md "Free tilesets"): the PNG's 8x8 tiles in any colour, and an
// area's three layers of .tm32 cells over it. The game loads a stand-in of GBA graphics (one blank tile, the palette
// with the fade probes, tilemaps of FREE_CELL) and port_ppu.c draws a FREE_CELL it finds from here.
struct FreeSet {
    char name[64];
    uint16_t *pix;   // ntiles * 64 colours (RGB555; TRANSPARENT_PX: alpha under 128)
    uint32_t ntiles;
};

struct FreeArea {
    struct PortFreeLayer l[3];
    int32_t *anim_of; // [ntiles] (NULL: no animations)
    uint32_t *anim;
};

// "encounter_groups" as a list of {"battle", "chance"}: any battle id (0-65535), each with its own chance.
#define MAX_PICKS 32
struct AreaPicks {
    int n;
    uint16_t battle[MAX_PICKS];
    uint8_t chance[MAX_PICKS];
};

struct ModMaps {
    char id[64];
    struct FreeArea **free;           // [NAREAS] the areas with a free tileset (NULL: GBA graphics)
    struct FreeSet *sets;             // the PNGs they draw from
    int nsets;
    int nareas;
    uint32_t used;
    struct Fix *fix;
    int nfix, cap;
    int32_t *exit_owner;              // [NAREAS] the owner of each area's exits (-1: the image's)
    uint8_t *banks;                   // [NAREAS] BG palette banks of each area (0: the game's 13)
    uint16_t (*size)[2];              // [NAREAS] its areas' "size_8px" (0: not given), up to 512 (a free tileset's)
    int nsheets;                      // field sheets it brings (sheets/NNN.png)
    uint8_t *sheet;                   // [PORT_NSHEETS] 1: it brings that sheet (a game's replaced, or a new one)
    int nportraits;                   // portraits it brings (portraits/NNN.png)
    uint8_t portrait[PORT_NPORTRAITS];
    struct ExitMsg *exits;
    int nexits;
    struct AreaPicks **picks;         // [NAREAS] an area's random battles with their own chances (NULL: its 4 groups)
};

// The per-area tables the game reads (include/variables.h renames them in the PC build): the image's 192 entries
// copied after each apply (a mod's areas over them included), then the new areas 192-254 of the applied mod, which
// its fixes write here directly (zero for any other ruleset).
const uint8_t *PTR32 gPortAreaCollisionMaps[NAREAS];
const uint8_t *PTR32 gPortAreaTileAnims[NAREAS];
const void *PTR32 gPortAreaExits[NAREAS];
const void *PTR32 gPortAreaWarps[NAREAS];
const uint8_t *PTR32 gPortAreaSpriteSheetIds[NAREAS];
const void *PTR32 gPortAreaNpcRecords[NAREAS];
uint16_t gPortAreaMapSizes[NAREAS][2]; // in 8 px (the image's bytes; a free tileset's map up to 512)
u8 gPortTileMap[512 + FIELD_TILE_MAP_SIZE + 512]; // FIELD_TILE_MAP (include/variables.h)
uint8_t gPortAreaBattleSettings[NAREAS][8];
uint8_t gPortAreaRandomEncounters[NAREAS][4];
uint8_t gPortAreaTypes[NAREAS];
uint8_t gPortAreaSongs[NAREAS];
uint8_t gPortAreaTownMapPlace[NAREAS];
const void *PTR32 gPortAreaBgTiles[NAREAS];
const void *PTR32 gPortAreaAnimBgTiles[NAREAS];
const uint16_t *PTR32 gPortAreaBgPalettes[NAREAS];
struct AreaGfx gPortAreaBgTilemaps[NAREAS];
// The field sheets and portraits the game reads (include/variables.h renames them too): the image's entries copied
// after each apply (a mod's replacements included), then the new ones of the applied mod, which its fixes write here.
const uint8_t *PTR32 gPortFieldSpriteTiles[PORT_NSHEETS];
const uint16_t *PTR32 gPortFieldSpritePalettes[PORT_NSHEETS];
uint8_t gPortSpriteSheetBlendKinds[PORT_NSHEETS];
uint8_t gPortSpriteSheetHasShadow[PORT_NSHEETS];
const uint8_t *PTR32 gPortPortraitTiles[PORT_NPORTRAITS][9];
const uint16_t *PTR32 gPortPortraitPalettes[PORT_NPORTRAITS];

static void sync_tables(void) {
#define COPY(port, image) memcpy((void *)(port), (const void *)(image), sizeof((port)[0]) * NIMAGE)
    COPY(gPortAreaCollisionMaps, gAreaCollisionMaps);
    COPY(gPortAreaTileAnims, gAreaTileAnims);
    COPY(gPortAreaExits, gAreaExits);
    COPY(gPortAreaWarps, gAreaWarps);
    COPY(gPortAreaSpriteSheetIds, gAreaSpriteSheetIds);
    COPY(gPortAreaNpcRecords, gAreaNpcRecords);
    {
        int a, k;
        memset(gPortAreaMapSizes, 0, sizeof(gPortAreaMapSizes));
        for (a = 0; a < NIMAGE; a++)
            for (k = 0; k < 2; k++)
                gPortAreaMapSizes[a][k] = gAreaMapSizes[a][k];
    }
    COPY(gPortAreaBattleSettings, gAreaBattleSettings);
    COPY(gPortAreaRandomEncounters, gAreaRandomEncounters);
    COPY(gPortAreaTypes, gAreaTypes);
    COPY(gPortAreaSongs, gAreaSongs);
    COPY(gPortAreaTownMapPlace, gAreaTownMapPlace);
    COPY(gPortAreaBgTiles, gAreaBgTiles);
    COPY(gPortAreaAnimBgTiles, gAreaAnimBgTiles);
    COPY(gPortAreaBgPalettes, gAreaBgPalettes);
    COPY(gPortAreaBgTilemaps, gAreaBgTilemaps);
#undef COPY
    // the game's two byte tables have 176 entries; sheets 176-335 read the bytes after them, as on the GBA
    memcpy(gPortFieldSpriteTiles, gFieldSpriteTiles, sizeof(gPortFieldSpriteTiles[0]) * NSHEETS);
    memcpy(gPortFieldSpritePalettes, gFieldSpritePalettes, sizeof(gPortFieldSpritePalettes[0]) * NSHEETS);
    memcpy(gPortSpriteSheetBlendKinds, gSpriteSheetBlendKinds, NSHEETS);
    memcpy(gPortSpriteSheetHasShadow, gSpriteSheetHasShadow, NSHEETS);
    memcpy(gPortPortraitTiles, gPortraitTiles, sizeof(gPortPortraitTiles[0]) * NPORTRAITS);
    memcpy(gPortPortraitPalettes, gPortraitPalettes, sizeof(gPortPortraitPalettes[0]) * NPORTRAITS);
}

static void free_free(struct ModMaps *m) {
    int a, k;
    if (m->free)
        for (a = 0; a < NAREAS; a++)
            if (m->free[a]) {
                for (k = 0; k < 3; k++)
                    free((void *)m->free[a]->l[k].cells);
                free(m->free[a]->anim_of);
                free(m->free[a]->anim);
                free(m->free[a]);
            }
    for (k = 0; k < m->nsets; k++)
        free(m->sets[k].pix);
    if (m->picks)
        for (a = 0; a < NAREAS; a++)
            free(m->picks[a]);
    free(m->picks);
    m->picks = NULL;
    free(m->free);
    free(m->sets);
    m->free = NULL, m->sets = NULL, m->nsets = 0;
}

static struct ModMaps sMods[MAX_MODS];
static struct ModMaps *sApplied;   // the mod whose areas the tables hold now
static int sNMods;
static uint32_t sTop = PORT_MOD_MAPS_BASE;
static struct Fix *sSaved;      // the image's bytes under the fixes applied, to put back
static int sNSaved;

// ---------------------------------------------------------------- building
struct Build {
    const char *dir, *dump;
    char *err;
    int errlen;
    struct ModMaps *m;
    uint32_t seg[K_SEGS][NAREAS];      // a segment's address, by owner (0 = not built yet)
    uint16_t *msg_id;                  // maps/_exit_messages.json: id -> text in the region
    uint32_t *msg_addr;
    int nmsg;
    char (*gfx_name)[64];
    uint32_t *gfx_addr;
    int ngfx, gfx_cap;
};

static int fail(struct Build *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static int fail(struct Build *b, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b->err, b->errlen, fmt, ap);
    va_end(ap);
    return -1;
}

static uint8_t *read_file(const char *path, long *len) {
    FILE *f = fopen(path, "rb");
    uint8_t *p;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    fseek(f, 0, SEEK_SET);
    p = malloc(*len + 1);
    if (p && fread(p, 1, *len, f) != (size_t)*len) {
        free(p);
        p = NULL;
    }
    if (p)
        p[*len] = 0;
    fclose(f);
    return p;
}

static cJSON *read_json(struct Build *b, const char *rel, int must) {
    char path[1024];
    long n;
    uint8_t *s;
    cJSON *j;
    snprintf(path, sizeof(path), "%s/maps/%s", b->dir, rel);
    s = read_file(path, &n);
    if (!s) {
        if (must)
            fail(b, "maps/%s: missing", rel);
        return NULL;
    }
    j = cJSON_Parse((const char *)s + (n >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3) ? 3 : 0));
    free(s);
    if (!j)
        fail(b, "maps/%s: not valid JSON", rel);
    return j;
}

static void dump(struct Build *b, int area, const char *kind, const void *data, uint32_t len) {
    char path[1024];
    FILE *f;
    if (!b->dump)
        return;
    snprintf(path, sizeof(path), "%s/area_%03d_%s.bin", b->dump, area, kind);
    f = fopen(path, "wb");
    if (f) {
        fwrite(data, 1, len, f);
        fclose(f);
    }
}

// Copies data into the region; its GBA address, 0 when the region is full (err set).
static uint32_t put(struct Build *b, const void *data, uint32_t len) {
    uint32_t at = (sTop + 3) & ~3u;
    if (at + len > PORT_MOD_MAPS_BASE + PORT_MOD_MAPS_SIZE) {
        fail(b, "maps: more than %u KB of maps in the mods", PORT_MOD_MAPS_SIZE / 1024);
        return 0;
    }
    memcpy((void *)(uintptr_t)at, data, len);
    sTop = at + len;
    b->m->used += len;
    return at;
}

static int add_fix(struct Build *b, uint32_t addr, const void *bytes, int len) {
    struct ModMaps *m = b->m;
    if (m->nfix == m->cap) {
        m->cap = m->cap ? m->cap * 2 : 256;
        m->fix = realloc(m->fix, sizeof(*m->fix) * m->cap);
    }
    m->fix[m->nfix].addr = addr;
    m->fix[m->nfix].len = (uint8_t)len;
    memcpy(m->fix[m->nfix].bytes, bytes, len);
    m->nfix++;
    return 0;
}

static int add_ptr(struct Build *b, const void *slot, uint32_t value) {
    return add_fix(b, (uint32_t)(uintptr_t)slot, &value, 4);
}

// Growable byte buffer
struct Buf {
    uint8_t *p;
    int n, cap;
};
static void bput(struct Buf *o, const void *d, int n) {
    if (o->n + n > o->cap) {
        o->cap = (o->n + n) * 2 + 64;
        o->p = realloc(o->p, o->cap);
    }
    memcpy(o->p + o->n, d, n);
    o->n += n;
}
static void bbyte(struct Buf *o, int v) {
    uint8_t c = (uint8_t)v;
    bput(o, &c, 1);
}

static int hex_into(struct Build *b, struct Buf *o, const char *hex, const char *rel, const char *field) {
    int i, n = (int)strlen(hex);
    if (n % 2)
        return fail(b, "maps/%s: \"%s\": an odd number of hex digits", rel, field);
    for (i = 0; i < n; i += 2) {
        unsigned v;
        if (sscanf(hex + i, "%2x", &v) != 1)
            return fail(b, "maps/%s: \"%s\": not hex at %d", rel, field, i);
        bbyte(o, v);
    }
    return 0;
}

// An integer field 0..max of a record; -1 on error.
static int field(struct Build *b, const cJSON *rec, const char *key, int max, const char *rel, const char *list, int i) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(rec, key);
    if (!cJSON_IsNumber(v)) {
        fail(b, "maps/%s: %s[%d]: \"%s\" missing", rel, list, i, key);
        return -1;
    }
    if (v->valuedouble < 0 || v->valuedouble > max || v->valuedouble != (int)v->valuedouble) {
        fail(b, "maps/%s: %s[%d]: \"%s\" is 0-%d", rel, list, i, key, max);
        return -1;
    }
    return (int)v->valuedouble;
}

// An exit's value in the record: a message of the mod (maps/_exit_messages.json, 0 too: the engine has no "none")
// gets a number of its own in the owner's exits, from 255 down (the game's messages are 0-201), which
// port_mod_exit_message turns back into the text; any other value is the game's message, 0-255.
static int exit_value(struct Build *b, int owner, int value, const char *rel, int i) {
    struct ModMaps *m = b->m;
    int k, local = 255;
    for (k = 0; k < b->nmsg && b->msg_id[k] != value; k++)
        ;
    if (k == b->nmsg) {
        if (value > 201) { // the game has messages 0-201; 202-255 are the mod's local numbers
            fail(b, "maps/%s: exits[%d]: value %d: the game's messages are 0-201, and %d is not in "
                    "maps/_exit_messages.json", rel, i, value, value);
            return -1;
        }
        for (k = 0; k < m->nexits; k++)
            if (m->exits[k].owner == owner && m->exits[k].local == value) {
                fail(b, "maps/%s: exits[%d]: the game's message %d and a mod message share the number", rel, i, value);
                return -1;
            }
        return value;
    }
    for (i = 0; i < m->nexits; i++)
        if (m->exits[i].owner == owner) {
            if (m->exits[i].id == value)
                return m->exits[i].local;
            if (m->exits[i].local <= local)
                local = m->exits[i].local - 1;
        }
    if (local < 202) {
        fail(b, "maps/%s: more than 54 messages of the mod in one area's exits", rel);
        return -1;
    }
    m->exits = realloc(m->exits, sizeof(*m->exits) * (m->nexits + 1));
    m->exits[m->nexits].owner = owner;
    m->exits[m->nexits].local = (uint8_t)local;
    m->exits[m->nexits].id = (uint16_t)value;
    m->exits[m->nexits].msg = b->msg_addr[k];
    m->nexits++;
    return local;
}

// The bytes of segment kind of area owner (maps/area_NNN/<file>), as maps_build.segment_bytes.
static int segment(struct Build *b, int kind, int owner, struct Buf *o) {
    char rel[96];
    cJSON *j, *list, *tail, *hex;
    int i, rc = 0;
    if (kind == K_COLLISION) {
        char path[1024];
        long n, k, line = 1;
        uint8_t *s;
        snprintf(rel, sizeof(rel), "area_%03d/collision.txt", owner);
        snprintf(path, sizeof(path), "%s/maps/%s", b->dir, rel);
        s = read_file(path, &n);
        if (!s)
            return fail(b, "maps/%s: missing", rel);
        for (k = 0; k < n; k++) {
            const char *c;
            if (s[k] == '\n')
                line++;
            if (s[k] == ' ' || s[k] == '\t' || s[k] == '\r' || s[k] == '\n')
                continue;
            c = s[k] ? strchr(COL_CHARS, s[k]) : NULL;
            if (!c) {
                free(s);
                return fail(b, "maps/%s: line %ld: '%c' is not a collision tile", rel, line, s[k]);
            }
            bbyte(o, (int)(c - COL_CHARS));
        }
        free(s);
        snprintf(path, sizeof(path), "%s/maps/area_%03d/collision.tail", b->dir, owner);
        s = read_file(path, &n);
        if (s) {
            char *e = (char *)s + n;
            while (e > (char *)s && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '))
                *--e = 0;
            snprintf(rel, sizeof(rel), "area_%03d/collision.tail", owner);
            rc = hex_into(b, o, (char *)s, rel, "tail");
            free(s);
        }
        return rc;
    }
    snprintf(rel, sizeof(rel), "area_%03d/%s.json", owner, kSegName[kind]);
    j = read_json(b, rel, 1);
    if (!j)
        return -1;
    hex = cJSON_GetObjectItemCaseSensitive(j, "hex");
    if (cJSON_IsString(hex)) {
        rc = hex_into(b, o, hex->valuestring, rel, "hex");
        cJSON_Delete(j);
        return rc;
    }
    list = cJSON_GetObjectItemCaseSensitive(j, kSegName[kind]);
    tail = cJSON_GetObjectItemCaseSensitive(j, "tail");
    if (kind == K_SPRITES && cJSON_IsArray(list)) { // the list form: a game code (0-254) or {"sheet": N}
        uint16_t wide[16];
        int n = cJSON_GetArraySize(list), any = 0;
        if (n > 14)
            rc = fail(b, "maps/%s: up to 14 sprites (the 14 sheet slots of the field)", rel);
        for (i = 0; i < n && !rc; i++) {
            const cJSON *r = cJSON_GetArrayItem(list, i), *sh = cJSON_GetObjectItemCaseSensitive(r, "sheet");
            if (cJSON_IsNumber(r) && r->valuedouble >= 0 && r->valuedouble <= 254 && r->valuedouble == r->valueint) {
                bbyte(o, r->valueint);
                wide[i] = 0xFFFF;
            } else if (cJSON_IsObject(r) && cJSON_IsNumber(sh) && sh->valuedouble >= 0 &&
                       sh->valuedouble <= PORT_NSHEETS - 1 && sh->valuedouble == sh->valueint && sh->valueint != 0xFF) {
                bbyte(o, 1); // a sheet the GBA build would draw: the slot counts the same
                wide[i] = (uint16_t)sh->valueint;
                any = 1;
            } else
                rc = fail(b, "maps/%s: sprites[%d]: a game code 0-254 (as the hex) or {\"sheet\": 0-%d} (not 255, "
                             "the end of the list)", rel, i, PORT_NSHEETS - 1);
        }
        if (!rc) {
            bbyte(o, 0xFF);
            if (any) {
                bput(o, "WIDE", 4);
                bput(o, wide, 2 * n);
            }
        }
        cJSON_Delete(j);
        return rc;
    }
    if (kind == K_SPRITES || kind == K_TILEANIM || !cJSON_IsArray(list) || !cJSON_IsString(tail)) {
        cJSON_Delete(j);
        return fail(b, "maps/%s: needs \"hex\"%s", rel,
                    kind == K_SPRITES || kind == K_TILEANIM ? "" : ", or a list and its \"tail\"");
    }
    for (i = 0; i < cJSON_GetArraySize(list) && !rc; i++) {
        const cJSON *r = cJSON_GetArrayItem(list, i);
        const char *ln = kSegName[kind];
        if (kind == K_WARPS) {
            static const char *const keys[] = {"x", "y", "to_area", "dir"};
            const cJSON *un = cJSON_GetObjectItemCaseSensitive(r, "unused");
            int k, v[4], tx, ty;
            for (k = 0; k < 4; k++)
                if ((v[k] = field(b, r, keys[k], k == 2 ? NAREAS - 1 : 255, rel, ln, i)) < 0)
                    rc = -1;
            if (!rc && (!cJSON_IsArray(un) || cJSON_GetArraySize(un) != 2))
                rc = fail(b, "maps/%s: warps[%d]: \"unused\" is two numbers", rel, i);
            if (!rc && ((tx = field(b, r, "to_x", 255, rel, ln, i)) < 0 || (ty = field(b, r, "to_y", 255, rel, ln, i)) < 0))
                rc = -1;
            if (!rc) {
                for (k = 0; k < 4; k++)
                    bbyte(o, v[k] & 0xFF);
                if (v[2] > 255) { // an area past 255: unused = the mark and the high byte (AREA_HIGH_MARK, variables.h)
                    bbyte(o, 0xFE);
                    bbyte(o, v[2] >> 8);
                } else {
                    bbyte(o, cJSON_GetArrayItem(un, 0)->valueint);
                    bbyte(o, cJSON_GetArrayItem(un, 1)->valueint);
                }
                bbyte(o, tx);
                bbyte(o, ty);
            }
        } else if (kind == K_EXITS) {
            int x, y, mask, value;
            if ((x = field(b, r, "x", 255, rel, ln, i)) < 0 || (y = field(b, r, "y", 255, rel, ln, i)) < 0 ||
                (mask = field(b, r, "mask", 255, rel, ln, i)) < 0 || (value = field(b, r, "value", 65535, rel, ln, i)) < 0)
                rc = -1;
            else if ((value = exit_value(b, owner, value, rel, i)) < 0)
                rc = -1;
            else {
                bbyte(o, x);
                bbyte(o, y);
                bbyte(o, mask);
                bbyte(o, value);
            }
        } else { // npcs
            const cJSON *ph = cJSON_GetObjectItemCaseSensitive(r, "phases"), *p;
            int x, y, kd, ev, anim, lo;
            unsigned mask = 0;
            if ((x = field(b, r, "x", 255, rel, ln, i)) < 0 || (y = field(b, r, "y", 255, rel, ln, i)) < 0 ||
                (kd = field(b, r, "kind", 15, rel, ln, i)) < 0 || (ev = field(b, r, "event", 4095, rel, ln, i)) < 0 ||
                (anim = field(b, r, "anim", 255, rel, ln, i)) < 0 || (lo = field(b, r, "load_order", 255, rel, ln, i)) < 0)
                rc = -1;
            else if (!cJSON_IsArray(ph))
                rc = fail(b, "maps/%s: npcs[%d]: \"phases\" is a list", rel, i);
            else {
                uint16_t w;
                cJSON_ArrayForEach(p, ph) {
                    if (!cJSON_IsNumber(p) || p->valueint < 0 || p->valueint > 15) {
                        rc = fail(b, "maps/%s: npcs[%d]: a phase is 0-15", rel, i);
                        break;
                    }
                    mask |= 1u << p->valueint;
                }
                bbyte(o, x);
                bbyte(o, y);
                w = (uint16_t)(kd << 12 | ev);
                bput(o, &w, 2);
                bbyte(o, anim);
                bbyte(o, lo);
                w = (uint16_t)mask;
                bput(o, &w, 2);
            }
        }
    }
    if (!rc)
        rc = hex_into(b, o, tail->valuestring, rel, "tail");
    cJSON_Delete(j);
    return rc;
}

// A graphic named in area.json: "0x..." an address of the image, else maps/gfx/<name>.lz (.pal for a palette).
static uint32_t gfx(struct Build *b, int area, const char *key, const char *name, const char *kind) {
    char path[1024];
    long n;
    uint8_t *s;
    uint32_t at;
    int i;
    if (!strncmp(name, "0x", 2)) { // the image's graphics move from build to build: a mod names its files
        fail(b, "maps/area_%03d/area.json: \"%s\": %s: a graphic is a file of maps/gfx, not an address", area, key, name);
        return 0;
    }
    for (i = 0; i < b->ngfx; i++)
        if (!strcmp(b->gfx_name[i], name))
            goto have;
    snprintf(path, sizeof(path), "%s/maps/gfx/%s.%s", b->dir, name, strncmp(name, "palette", 7) ? "lz" : "pal");
    s = read_file(path, &n);
    if (!s) {
        fail(b, "maps/area_%03d/area.json: \"%s\": no maps/gfx/%s.%s", area, key, name, strncmp(name, "palette", 7) ? "lz" : "pal");
        return 0;
    }
    at = put(b, s, (uint32_t)n);
    free(s);
    if (!at)
        return 0;
    if (b->ngfx == b->gfx_cap) {
        b->gfx_cap = b->gfx_cap ? b->gfx_cap * 2 : 64;
        b->gfx_name = realloc(b->gfx_name, sizeof(*b->gfx_name) * b->gfx_cap);
        b->gfx_addr = realloc(b->gfx_addr, sizeof(*b->gfx_addr) * b->gfx_cap);
    }
    snprintf(b->gfx_name[b->ngfx], 64, "%s", name);
    b->gfx_addr[b->ngfx] = at;
    i = b->ngfx++;
have:
    if (b->dump && kind) { // the bytes of the file (its length from the file again: the region holds no sizes)
        snprintf(path, sizeof(path), "%s/maps/gfx/%s.%s", b->dir, name, strncmp(name, "palette", 7) ? "lz" : "pal");
        s = read_file(path, &n);
        if (s) {
            dump(b, area, kind, s, (uint32_t)n);
            free(s);
        }
    }
    return b->gfx_addr[i];
}

// maps/_exit_messages.json: {"messages": [{"id": 300, "text": "..."}]} (the remake's "mensagens" / "texto" too), each
// text in the game's codes (port_text_encode) in the region.
int port_text_encode(const char *utf8, uint8_t *out, int cap, char *err, int errcap);
static int read_messages(struct Build *b) {
    cJSON *j = read_json(b, "_exit_messages.json", 0), *list, *e;
    int i = 0;
    if (!j)
        return b->err[0] ? -1 : 0;
    list = cJSON_GetObjectItemCaseSensitive(j, "messages");
    if (!list)
        list = cJSON_GetObjectItemCaseSensitive(j, "mensagens");
    if (!cJSON_IsArray(list)) {
        cJSON_Delete(j);
        return fail(b, "maps/_exit_messages.json: needs a \"messages\" list");
    }
    b->msg_id = calloc(cJSON_GetArraySize(list) + 1, sizeof(*b->msg_id));
    b->msg_addr = calloc(cJSON_GetArraySize(list) + 1, sizeof(*b->msg_addr));
    cJSON_ArrayForEach(e, list) {
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(e, "id");
        const cJSON *t = cJSON_GetObjectItemCaseSensitive(e, "text");
        uint8_t buf[2048];
        char why[160];
        int n;
        if (!t)
            t = cJSON_GetObjectItemCaseSensitive(e, "texto");
        if (!cJSON_IsNumber(id) || id->valueint < 0 || id->valueint > 65535 || !cJSON_IsString(t)) {
            cJSON_Delete(j);
            return fail(b, "maps/_exit_messages.json: messages[%d]: an \"id\" 0-65535 and a \"text\"", i);
        }
        n = port_text_encode(t->valuestring, buf, sizeof(buf), why, sizeof(why));
        if (n < 0) {
            cJSON_Delete(j);
            return fail(b, "maps/_exit_messages.json: messages[%d]: %s", i, why);
        }
        b->msg_id[b->nmsg] = (uint16_t)id->valueint;
        if (!(b->msg_addr[b->nmsg] = put(b, buf, (uint32_t)n))) {
            cJSON_Delete(j);
            return -1;
        }
        b->nmsg++, i++;
    }
    cJSON_Delete(j);
    return 0;
}

static int owner_of(struct Build *b, int area, const cJSON *aj, const char *key, int *owner) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(aj, key);
    char path[1024];
    struct stat st;
    *owner = -1;
    if (!v)
        return 0;
    if (!cJSON_IsString(v) || sscanf(v->valuestring, "area_%d", owner) != 1 || *owner < 0 || *owner >= NAREAS)
        return fail(b, "maps/area_%03d/area.json: \"%s\" is \"area_NNN\" (0-%d)", area, key, NAREAS - 1);
    snprintf(path, sizeof(path), "%s/maps/area_%03d", b->dir, *owner);
    if (stat(path, &st))
        return fail(b, "maps/area_%03d/area.json: \"%s\": no maps/area_%03d in the mod", area, key, *owner);
    return 0;
}

static int bytes_of(struct Build *b, int area, const cJSON *aj, const char *key, int n, uint8_t *out) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(aj, key);
    int i;
    if (n == 1) {
        if (!cJSON_IsNumber(v) || v->valueint < 0 || v->valueint > 255)
            return fail(b, "maps/area_%03d/area.json: \"%s\" is 0-255", area, key);
        out[0] = (uint8_t)v->valueint;
        return 0;
    }
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != n)
        return fail(b, "maps/area_%03d/area.json: \"%s\" is a list of %d numbers", area, key, n);
    for (i = 0; i < n; i++) {
        const cJSON *e = cJSON_GetArrayItem(v, i);
        if (!cJSON_IsNumber(e) || e->valueint < 0 || e->valueint > 255)
            return fail(b, "maps/area_%03d/area.json: \"%s\"[%d] is 0-255", area, key, i);
        out[i] = (uint8_t)e->valueint;
    }
    return 0;
}

// ---------------------------------------------------------------- free tilesets
#define TRANSPARENT_PX 0x8000

static struct FreeSet *free_set(struct Build *b, const char *rel, const char *name) {
    char path[1024], perr[256];
    struct PortPng im;
    struct FreeSet *fs;
    uint32_t t, cols;
    int i, x, y;
    for (i = 0; i < b->m->nsets; i++)
        if (!strcmp(b->m->sets[i].name, name))
            return &b->m->sets[i];
    snprintf(path, sizeof(path), "%s/maps/gfx/%s.png", b->dir, name);
    if (port_png_load(path, &im, perr, sizeof(perr))) {
        fail(b, "maps/%s: \"tileset_png\": maps/gfx/%s.png: %s", rel, name, perr);
        return NULL;
    }
    if (im.w % 8 || im.h % 8 || !im.w || !im.h) {
        fail(b, "maps/%s: maps/gfx/%s.png is %dx%d: a free tileset is 8x8 tiles, its sides multiples of 8", rel, name, im.w,
             im.h);
        port_png_free(&im);
        return NULL;
    }
    b->m->sets = realloc(b->m->sets, sizeof(*b->m->sets) * (b->m->nsets + 1));
    fs = &b->m->sets[b->m->nsets++];
    snprintf(fs->name, sizeof(fs->name), "%s", name);
    cols = (uint32_t)im.w / 8;
    fs->ntiles = cols * ((uint32_t)im.h / 8);
    fs->pix = malloc(sizeof(uint16_t) * 64 * fs->ntiles);
    for (t = 0; t < fs->ntiles; t++) // tile t: column t % cols, row t / cols of the picture
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++) {
                const uint8_t *px = im.rgba + (((t / cols) * 8 + y) * (uint32_t)im.w + (t % cols) * 8 + x) * 4;
                fs->pix[t * 64 + y * 8 + x] = px[3] < 128 ? TRANSPARENT_PX
                                                          : (uint16_t)(px[0] >> 3 | (px[1] >> 3) << 5 | (px[2] >> 3) << 10);
            }
    port_png_free(&im);
    return fs;
}

// LZ77 of the game's decompressor, literals only
static uint32_t put_lz(struct Build *b, const uint8_t *d, uint32_t n) {
    uint32_t i, o = 4, at;
    uint8_t *lz = malloc(4 + (n + 7) / 8 * 9);
    lz[0] = 0x10, lz[1] = (uint8_t)n, lz[2] = (uint8_t)(n >> 8), lz[3] = (uint8_t)(n >> 16);
    for (i = 0; i < n; i += 8) {
        uint32_t k = n - i < 8 ? n - i : 8;
        lz[o++] = 0;
        memcpy(lz + o, d + i, k);
        memset(lz + o + k, 0, 8 - k);
        o += 8;
    }
    at = put(b, lz, o);
    free(lz);
    return at;
}

// The game's own "Le" compression (src/engine/decompress.c, the portraits' and most graphics'), literals only: "Le",
// the size (3 bytes), a 0, then a flags byte for each 4 steps, step 3 = 3 bytes, step 2 = 1 byte.
static uint32_t put_le(struct Build *b, const uint8_t *d, uint32_t n) {
    uint32_t i = 0, o = 6, at;
    uint8_t *le = malloc(6 + n + n / 3 / 4 + 8);
    le[0] = 'L', le[1] = 'e', le[2] = (uint8_t)n, le[3] = (uint8_t)(n >> 8), le[4] = (uint8_t)(n >> 16), le[5] = 0;
    while (i < n) {
        uint32_t f = o++, k;
        le[f] = 0;
        for (k = 0; k < 4 && i < n; k++) {
            uint32_t c = n - i >= 3 ? 3 : 1;
            le[f] |= (uint8_t)((c == 3 ? 3 : 2) << (k * 2));
            memcpy(le + o, d + i, c);
            o += c, i += c;
        }
    }
    at = put(b, le, o);
    free(le);
    return at;
}

// A layer of a free area: maps/gfx/<name>.tm32 ("TM32", width, height (u32), then the cells, u32 row by row: 0 nothing,
// else bits 0-23 the tile + 1, bit 30 mirrored left-right, bit 31 upside down), 1-512 a side. Its stand-in GBA tilemap
// (the header: the size) goes into the region.
static uint32_t free_layer(struct Build *b, const char *rel, const char *name, const struct FreeSet *fs,
                           struct PortFreeLayer *l) {
    char path[1024];
    long n;
    uint8_t *f;
    uint32_t w, h, i, at;
    uint8_t *gba;
    snprintf(path, sizeof(path), "%s/maps/gfx/%s.tm32", b->dir, name);
    if (!(f = read_file(path, &n))) {
        fail(b, "maps/%s: no maps/gfx/%s.tm32", rel, name);
        return 0;
    }
    if (n < 12 || memcmp(f, "TM32", 4)) {
        free(f);
        fail(b, "maps/gfx/%s.tm32: not a .tm32 (\"TM32\", width, height, cells)", name);
        return 0;
    }
    memcpy(&w, f + 4, 4);
    memcpy(&h, f + 8, 4);
    if (!w || !h || w > 512 || h > 512 || (long)(12 + w * h * 4) != n) {
        free(f);
        fail(b, "maps/gfx/%s.tm32: %ux%u cells: 1-512 a side, and its size 12 + 4 a cell", name, w, h);
        return 0;
    }
    l->cells = malloc(w * h * 4);
    memcpy((void *)l->cells, f + 12, w * h * 4);
    free(f);
    l->w = (int)w, l->h = (int)h, l->pix = fs->pix, l->ntiles = fs->ntiles;
    for (i = 0; i < w * h; i++) {
        uint32_t c = l->cells[i];
        if (c && ((c & 0xFFFFFF) - 1 >= fs->ntiles || (c & 0x3F000000))) {
            fail(b, "maps/gfx/%s.tm32: cell %u,%u (0x%08x): tile %u of %u in %s.png, or bits 24-29 set", name, i % w, i / w,
                 c, (c & 0xFFFFFF) - 1, fs->ntiles, fs->name);
            return 0;
        }
    }
    // the stand-in: the header only (its size, which the camera and the wide screen read); load_room_graphics puts
    // PORT_FREE_CELL in the whole screen blocks of a free area, port_ppu draws the cells from here
    gba = calloc(1, 16);
    memcpy(gba, &w, 4);
    memcpy(gba + 4, &h, 4);
    gba[8] = 1;
    at = put_lz(b, gba, 16);
    free(gba);
    return at;
}

// The stand-in of a free area: its tiles (one blank), palette (13 banks: the backdrop, the probes) and three tilemaps.
static int build_free(struct Build *b, int area, const char *rel, const cJSON *aj) {
    static const char *const keys[3] = {"tilemaps", "tilemaps1", "tilemaps2"};
    const cJSON *png = cJSON_GetObjectItemCaseSensitive(aj, "tileset_png"), *bd = cJSON_GetObjectItemCaseSensitive(aj, "backdrop");
    const int isnew = area >= NIMAGE;
    uint8_t blank[32] = {0};
    uint16_t pal[13 * 16] = {0};
    uint32_t three[3], at_tiles, at_pal;
    struct FreeSet *fs;
    struct FreeArea *fa;
    int k;
    unsigned rgb = 0;
    for (k = 0; k < 5; k++) {
        static const char *const gba_keys[] = {"tiles", "animtiles", "palette", "tilemaps_unused", "palette_banks"}; // (no animtiles: "animations")
        if (cJSON_GetObjectItemCaseSensitive(aj, gba_keys[k]))
            return fail(b, "maps/%s: \"%s\" is for GBA graphics: an area with \"tileset_png\" has none", rel, gba_keys[k]);
    }
    if (!cJSON_IsString(png))
        return fail(b, "maps/%s: \"tileset_png\" is a picture's name (maps/gfx/NAME.png)", rel);
    if (bd && (!cJSON_IsString(bd) || sscanf(bd->valuestring, "#%6x", &rgb) != 1 || strlen(bd->valuestring) != 7))
        return fail(b, "maps/%s: \"backdrop\" is a colour, \"#rrggbb\"", rel);
    for (k = 0; k < 3; k++)
        if (!cJSON_IsString(cJSON_GetObjectItemCaseSensitive(aj, keys[k])))
            return fail(b, "maps/%s: \"%s\" missing: an area with \"tileset_png\" names its three layers (.tm32)", rel, keys[k]);
    if (!(fs = free_set(b, rel, png->valuestring)))
        return -1;
    fa = calloc(1, sizeof(*fa));
    if (!b->m->free)
        b->m->free = calloc(NAREAS, sizeof(*b->m->free));
    b->m->free[area] = fa;
    for (k = 0; k < 3; k++)
        if (!(three[k] = free_layer(b, rel, cJSON_GetObjectItemCaseSensitive(aj, keys[k])->valuestring, fs, &fa->l[k])))
            return -1;
    { // "animations": [[tile of frame 0, of frame 1, ...], ...]: what the layers' tile shows at each frame of the area's
      // tile animation (its tileanim, as the game steps it)
        const cJSON *an = cJSON_GetObjectItemCaseSensitive(aj, "animations"), *one, *t;
        int n = 0, i;
        if (an && !cJSON_IsArray(an))
            return fail(b, "maps/%s: \"animations\" is a list of lists of tiles", rel);
        cJSON_ArrayForEach(one, an) {
            if (!cJSON_IsArray(one) || cJSON_GetArraySize(one) < 1)
                return fail(b, "maps/%s: animations[%d]: a list of tiles, one a frame", rel, n);
            n += 1 + cJSON_GetArraySize(one);
        }
        if (n) {
            int o = 0, a = 0;
            fa->anim = malloc(sizeof(uint32_t) * n);
            fa->anim_of = malloc(sizeof(int32_t) * fs->ntiles);
            for (i = 0; i < (int)fs->ntiles; i++)
                fa->anim_of[i] = -1;
            cJSON_ArrayForEach(one, an) {
                int first = o;
                fa->anim[o++] = (uint32_t)cJSON_GetArraySize(one);
                cJSON_ArrayForEach(t, one) {
                    if (!cJSON_IsNumber(t) || t->valuedouble < 0 || t->valuedouble >= fs->ntiles)
                        return fail(b, "maps/%s: animations[%d]: a tile is 0-%u (%s.png)", rel, a, fs->ntiles - 1, fs->name);
                    fa->anim[o++] = (uint32_t)t->valueint;
                }
                if (fa->anim_of[fa->anim[first + 1]] >= 0)
                    return fail(b, "maps/%s: animations[%d]: tile %u starts two animations", rel, a, fa->anim[first + 1]);
                fa->anim_of[fa->anim[first + 1]] = first;
                a++;
            }
        }
        for (k = 0; k < 3; k++)
            fa->l[k].anim_of = fa->anim_of, fa->l[k].anim = fa->anim;
    }
    pal[0] = (uint16_t)((rgb >> 19 & 31) | (rgb >> 11 & 31) << 5 | (rgb >> 3 & 31) << 10);
    for (k = 0; k < 32; k++) // the fade ramp
        pal[PORT_FREE_RAMP + k] = (uint16_t)(k | k << 5 | k << 10);
    if (!(at_tiles = put_lz(b, blank, sizeof(blank))) || !(at_pal = put(b, pal, sizeof(pal))))
        return -1;
    add_ptr(b, isnew ? (const void *)&gPortAreaBgTiles[area] : (const void *)&gAreaBgTiles[area], at_tiles);
    add_ptr(b, isnew ? (const void *)&gPortAreaAnimBgTiles[area] : (const void *)&gAreaAnimBgTiles[area], 0);
    add_ptr(b, isnew ? (const void *)&gPortAreaBgPalettes[area] : (const void *)&gAreaBgPalettes[area], at_pal);
    add_fix(b, (uint32_t)(uintptr_t)(isnew ? &gPortAreaBgTilemaps[area] : &gAreaBgTilemaps[area]), three, 12);
    return 0;
}

static int build_area(struct Build *b, int area) {
    static const struct {
        const char *key;
        int kind;
        const void *slot0;
        const void *slot0new; // a new area's (192-254): the port's table
    } segs[] = {{"collision", K_COLLISION, gAreaCollisionMaps, gPortAreaCollisionMaps},
                {"tileanim", K_TILEANIM, gAreaTileAnims, gPortAreaTileAnims},
                {"exits", K_EXITS, gAreaExits, gPortAreaExits},
                {"warps", K_WARPS, gAreaWarps, gPortAreaWarps},
                {"sprites", K_SPRITES, gAreaSpriteSheetIds, gPortAreaSpriteSheetIds},
                {"npcs", K_NPCS, gAreaNpcRecords, gPortAreaNpcRecords}};
    static const struct {
        const char *key;
        int n;
        const uint8_t *table, *tablenew;
    } inl[] = {{"battle_settings", 8, &gAreaBattleSettings[0][0], &gPortAreaBattleSettings[0][0]},
               {"encounter_groups", 4, &gAreaRandomEncounters[0][0], &gPortAreaRandomEncounters[0][0]},
               {"type", 1, gAreaTypes, gPortAreaTypes},
               {"song", 1, gAreaSongs, gPortAreaSongs},
               {"town_map_place", 1, gAreaTownMapPlace, gPortAreaTownMapPlace}};
    // a new area has no image values under it: everything the game reads, in its area.json
    static const char *const needed[] = {"collision", "tileanim", "exits", "warps", "sprites", "npcs", "tiles",
                                         "palette", "tilemaps", "size_8px", "battle_settings", "encounter_groups",
                                         "type", "song", "town_map_place"};
    const int isnew = area >= NIMAGE;
    static const char *const dumpname[] = {"battle_settings", "encounter_groups", "type", "song", "town_map_place"};
    char rel[64];
    cJSON *aj;
    const cJSON *v;
    int k, owner, rc = 0;
    snprintf(rel, sizeof(rel), "area_%03d/area.json", area);
    aj = read_json(b, rel, 1);
    if (!aj)
        return -1;
    v = cJSON_GetObjectItemCaseSensitive(aj, "id");
    if (v && (!cJSON_IsNumber(v) || v->valueint != area))
        rc = fail(b, "maps/%s: \"id\" is %d, as its folder", rel, area);
    for (k = 0; isnew && !rc && k < (int)(sizeof(needed) / sizeof(needed[0])); k++)
        if (!cJSON_GetObjectItemCaseSensitive(aj, needed[k]) &&
            !(cJSON_GetObjectItemCaseSensitive(aj, "tileset_png") && (!strcmp(needed[k], "tiles") || !strcmp(needed[k], "palette"))))
            rc = fail(b, "maps/%s: \"%s\" missing (a new area, past 191, has no game values under it)", rel, needed[k]);
    if (isnew && !rc && !cJSON_GetObjectItemCaseSensitive(aj, "tileset_png") && !cJSON_GetObjectItemCaseSensitive(aj, "tilemaps_unused") &&
        !(cJSON_GetObjectItemCaseSensitive(aj, "tilemaps1") && cJSON_GetObjectItemCaseSensitive(aj, "tilemaps2")))
        rc = fail(b, "maps/%s: \"tilemaps1\" and \"tilemaps2\" missing (a new area names its three layers)", rel);
    for (k = 0; !rc && k < (int)(sizeof(segs) / sizeof(segs[0])); k++) {
        struct Buf o = {0};
        if (owner_of(b, area, aj, segs[k].key, &owner)) {
            rc = -1;
            break;
        }
        if (owner < 0)
            continue;
        if (segs[k].kind == K_EXITS)
            b->m->exit_owner[area] = owner;
        if (!b->seg[segs[k].kind][owner]) {
            if (segment(b, segs[k].kind, owner, &o)) {
                free(o.p);
                rc = -1;
                break;
            }
            b->seg[segs[k].kind][owner] = put(b, o.p ? o.p : (uint8_t *)"", (uint32_t)o.n);
            if (!b->seg[segs[k].kind][owner]) {
                free(o.p);
                rc = -1;
                break;
            }
        } else if (b->dump)
            segment(b, segs[k].kind, owner, &o);
        dump(b, area, kSegName[segs[k].kind], o.p, (uint32_t)o.n);
        free(o.p);
        add_ptr(b, (const uint32_t *)(isnew ? segs[k].slot0new : segs[k].slot0) + area, b->seg[segs[k].kind][owner]);
    }
    if (!rc && cJSON_GetObjectItemCaseSensitive(aj, "tileset_png"))
        rc = build_free(b, area, rel, aj);
    else if (!rc) { // graphics
        static const char *const keys[] = {"tiles", "animtiles", "palette"};
        const void *const slots[] = {isnew ? (const void *)&gPortAreaBgTiles[area] : (const void *)&gAreaBgTiles[area],
                                     isnew ? (const void *)&gPortAreaAnimBgTiles[area] : (const void *)&gAreaAnimBgTiles[area],
                                     isnew ? (const void *)&gPortAreaBgPalettes[area] : (const void *)&gAreaBgPalettes[area]};
        for (k = 0; !rc && k < 3; k++) {
            uint32_t at;
            v = cJSON_GetObjectItemCaseSensitive(aj, keys[k]);
            if (!v)
                continue;
            if (!cJSON_IsString(v)) {
                rc = fail(b, "maps/%s: \"%s\" is a graphic's name", rel, keys[k]);
                break;
            }
            if (!(at = gfx(b, area, keys[k], v->valuestring, keys[k])))
                rc = -1;
            else
                add_ptr(b, slots[k], at);
        }
        v = cJSON_GetObjectItemCaseSensitive(aj, "tilemaps");
        if (!rc && v) { // the three BG layers' tilemaps: "tilemaps", then "tilemaps_unused" [2] or "tilemaps1" / "tilemaps2"
            const cJSON *un = cJSON_GetObjectItemCaseSensitive(aj, "tilemaps_unused");
            const cJSON *more[2] = {cJSON_GetObjectItemCaseSensitive(aj, "tilemaps1"),
                                    cJSON_GetObjectItemCaseSensitive(aj, "tilemaps2")};
            static const uint32_t none[3];
            const uint32_t *img = isnew ? none : (const uint32_t *)&gAreaBgTilemaps[area];
            uint32_t three[3] = {0, img[1], img[2]}; // layers 2 and 3 not named: the image's, of the same area
            if (cJSON_IsArray(un) && cJSON_GetArraySize(un) == 2)
                more[0] = cJSON_GetArrayItem(un, 0), more[1] = cJSON_GetArrayItem(un, 1);
            if (!cJSON_IsString(v))
                rc = fail(b, "maps/%s: \"tilemaps\" is a graphic's name", rel);
            else if (!(three[0] = gfx(b, area, "tilemaps", v->valuestring, "tilemaps")))
                rc = -1;
            for (k = 0; k < 2 && !rc; k++) {
                if (!more[k])
                    continue;
                if (!cJSON_IsString(more[k]))
                    rc = fail(b, "maps/%s: the tilemap of layer %d is a graphic's name", rel, k + 2);
                else if (!(three[1 + k] = gfx(b, area, k ? "tilemaps2" : "tilemaps1", more[k]->valuestring, NULL)))
                    rc = -1;
            }
            if (!rc)
                add_fix(b, (uint32_t)(uintptr_t)(isnew ? &gPortAreaBgTilemaps[area] : &gAreaBgTilemaps[area]), three, 12);
        }
    }
    v = cJSON_GetObjectItemCaseSensitive(aj, "palette_banks");
    if (!rc && v) { // BG palette banks loaded for the area (the game: 13); the .pal has to hold them
        const cJSON *pn = cJSON_GetObjectItemCaseSensitive(aj, "palette");
        char path[1024];
        struct stat st;
        if (!cJSON_IsNumber(v) || v->valueint < 1 || v->valueint > 16)
            rc = fail(b, "maps/%s: \"palette_banks\" is 1-16", rel);
        else if (!cJSON_IsString(pn))
            rc = fail(b, "maps/%s: \"palette_banks\" needs the area's \"palette\"", rel);
        else {
            snprintf(path, sizeof(path), "%s/maps/gfx/%s.pal", b->dir, pn->valuestring);
            if (stat(path, &st) || st.st_size < v->valueint * 32)
                rc = fail(b, "maps/%s: \"palette_banks\" %d: maps/gfx/%s.pal has fewer", rel, v->valueint, pn->valuestring);
            else
                b->m->banks[area] = (uint8_t)v->valueint;
        }
    }
    v = cJSON_GetObjectItemCaseSensitive(aj, "size_8px");
    if (!rc && v) { // the map's size in 8 px: up to 64 a side on GBA graphics (the GBA's screen), 512 with a free tileset
        int max = cJSON_GetObjectItemCaseSensitive(aj, "tileset_png") ? 512 : 255;
        const cJSON *e0 = cJSON_GetArrayItem(v, 0), *e1 = cJSON_GetArrayItem(v, 1);
        if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != 2 || !cJSON_IsNumber(e0) || !cJSON_IsNumber(e1) || e0->valueint < 0 ||
            e1->valueint < 0 || e0->valueint > max || e1->valueint > max)
            rc = fail(b, "maps/%s: \"size_8px\" is [width, height] in 8 px, 0-%d%s", rel, max,
                      max == 512 ? " (256 tiles of 16 px)" : " (past it, a \"tileset_png\" map: up to 512)");
        else if (max == 255 && (e0->valueint > 64 || e1->valueint > 64))
            rc = fail(b, "maps/%s: \"size_8px\" %dx%d: GBA graphics draw 64 a side at most; a bigger map has a \"tileset_png\"",
                      rel, e0->valueint, e1->valueint);
        else {
            uint8_t sz[4] = {(uint8_t)e0->valueint, (uint8_t)e1->valueint, (uint8_t)(e0->valueint >> 8), (uint8_t)(e1->valueint >> 8)};
            b->m->size[area][0] = (uint16_t)e0->valueint;
            b->m->size[area][1] = (uint16_t)e1->valueint;
            if (!isnew && e0->valueint < 256 && e1->valueint < 256)
                add_fix(b, (uint32_t)(uintptr_t)(&gAreaMapSizes[0][0] + 2 * area), sz, 2); // the image's too (as before)
            dump(b, area, "size", sz, e0->valueint < 256 && e1->valueint < 256 ? 2 : 4);
        }
    }
    v = cJSON_GetObjectItemCaseSensitive(aj, "encounter_groups");
    if (!rc && cJSON_IsArray(v) && cJSON_IsObject(cJSON_GetArrayItem(v, 0))) { // the list form: its own chances
        int n = cJSON_GetArraySize(v), sum = 0;
        struct AreaPicks *p = calloc(1, sizeof(*p));
        if (n > MAX_PICKS)
            rc = fail(b, "maps/%s: \"encounter_groups\" has %d battles, %d at most", rel, n, MAX_PICKS);
        for (k = 0; !rc && k < n; k++) {
            const cJSON *e = cJSON_GetArrayItem(v, k);
            const cJSON *bt = cJSON_GetObjectItemCaseSensitive(e, "battle"), *ch = cJSON_GetObjectItemCaseSensitive(e, "chance");
            if (!cJSON_IsObject(e) || !cJSON_IsNumber(bt) || bt->valueint < 0 || bt->valueint > 65535)
                rc = fail(b, "maps/%s: \"encounter_groups\"[%d]: \"battle\" is 0-65535", rel, k);
            else if (!cJSON_IsNumber(ch) || ch->valueint < 1 || ch->valueint > 100)
                rc = fail(b, "maps/%s: \"encounter_groups\"[%d]: \"chance\" is 1-100 (percent)", rel, k);
            else {
                p->battle[k] = (uint16_t)bt->valueint, p->chance[k] = (uint8_t)ch->valueint;
                sum += ch->valueint;
            }
        }
        if (!rc && sum != 100)
            rc = fail(b, "maps/%s: \"encounter_groups\": the chances add up to %d, not 100", rel, sum);
        if (rc)
            free(p);
        else {
            p->n = n;
            if (!b->m->picks)
                b->m->picks = calloc(NAREAS, sizeof(*b->m->picks));
            free(b->m->picks[area]);
            b->m->picks[area] = p;
        }
    }
    for (k = 0; !rc && k < (int)(sizeof(inl) / sizeof(inl[0])); k++) {
        uint8_t bytes[8];
        const cJSON *iv = cJSON_GetObjectItemCaseSensitive(aj, inl[k].key);
        if (!iv || (cJSON_IsArray(iv) && cJSON_IsObject(cJSON_GetArrayItem(iv, 0))))
            continue; // not given, or "encounter_groups" as the list above
        if (bytes_of(b, area, aj, inl[k].key, inl[k].n, bytes)) {
            rc = -1;
            break;
        }
        add_fix(b, (uint32_t)(uintptr_t)((isnew ? inl[k].tablenew : inl[k].table) + inl[k].n * area), bytes, inl[k].n);
        dump(b, area, dumpname[k], bytes, (uint32_t)inl[k].n);
    }
    cJSON_Delete(aj);
    return rc;
}

// ---------------------------------------------------------------- field sheets and portraits
// The colours of a PNG of w x h for a 16-colour picture: indexed with up to 16 colours (index 0 transparent) or RGBA
// with up to 15 opaque ones (alpha 0 transparent). idx gets w * h indices, pal the 16 colours in RGB555.
static int png_colours(struct Build *b, const char *what, const struct PortPng *im, uint8_t *idx, uint16_t *pal) {
    uint8_t cols[16][3];
    int ncol = 1, i, k, n = im->w * im->h;
    memset(cols, 0, sizeof(cols));
    if (im->indexed) {
        for (i = 0; i < n; i++)
            if ((idx[i] = im->idx[i]) > 15)
                return fail(b, "%s: colour index %d > 15 (up to 16 colours, 0 = transparent)", what, idx[i]);
        for (i = 0; i < 16; i++)
            cols[i][0] = im->pal[i][0], cols[i][1] = im->pal[i][1], cols[i][2] = im->pal[i][2];
    } else
        for (i = 0; i < n; i++) {
            const uint8_t *px = im->rgba + i * 4;
            uint8_t c[3] = {(uint8_t)(px[0] & 0xF8), (uint8_t)(px[1] & 0xF8), (uint8_t)(px[2] & 0xF8)};
            if (px[3] < 128) {
                idx[i] = 0;
                continue;
            }
            for (k = 1; k < ncol && memcmp(cols[k], c, 3); k++)
                ;
            if (k == ncol) {
                if (ncol == 16)
                    return fail(b, "%s: more than 15 opaque colours (15 + transparent)", what);
                memcpy(cols[ncol++], c, 3);
            }
            idx[i] = (uint8_t)k;
        }
    for (i = 0; i < 16; i++)
        pal[i] = (uint16_t)(cols[i][0] >> 3 | (cols[i][1] >> 3) << 5 | (cols[i][2] >> 3) << 10);
    return 0;
}

// The 4bpp tile at (ox, oy) of an index picture `stride` wide
static void tile4(uint8_t *dst, const uint8_t *idx, int stride, int ox, int oy) {
    int x, y;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x += 2)
            dst[y * 4 + x / 2] = (uint8_t)(idx[(oy + y) * stride + ox + x] | idx[(oy + y) * stride + ox + x + 1] << 4);
}

// A picture's file name: its number, three digits at least (005.png, 1200.png), up to max. -1: not a number's name.
static int number_of(const char *n, int max) {
    size_t len = strlen(n), d = strspn(n, "0123456789");
    long v;
    if (len < 7 || strcmp(n + len - 4, ".png") || d != len - 4 || (d > 3 && n[0] == '0'))
        return -1;
    v = strtol(n, NULL, 10);
    return v <= max ? (int)v : -1;
}

// sheets/NNN.png: the field sheet NNN, 192x24 = the 12 frames side by side. 000-335 replace the game's sheets
// (area sprite lists reach 0-191 by their byte), 336-65534 are new ones (an area sprite list names any sheet as
// {"sheet": N}). As tools/field_sheets.py from_png: the tiles LZ77 (literals only) and the 16 colours go into the
// region, gFieldSpriteTiles[NNN] / gFieldSpritePalettes[NNN] point at them. A new sheet may have sheets/NNN.json:
// {"shadow": false} (no shadow under it; default true, as most of the game's), {"blend": 0-2} (the draw order kind,
// gSpriteSheetBlendKinds: 2 in front, 1 behind; default 0).
static int sheet_from_png(struct Build *b, const char *name, const struct PortPng *im, uint8_t *tiles, uint16_t *pal) {
    uint8_t idx[192 * 24];
    char what[64];
    int f, k;
    if (im->w != 192 || im->h != 24)
        return fail(b, "sheets/%s: must be 192x24 (12 frames of 16x24), is %dx%d", name, im->w, im->h);
    snprintf(what, sizeof(what), "sheets/%s", name);
    if (png_colours(b, what, im, idx, pal))
        return -1;
    for (f = 0; f < 12; f++)
        for (k = 0; k < 6; k++)
            tile4(tiles + (f * 6 + k) * 32, idx, 192, f * 16 + (k % 2) * 8, (k / 2) * 8);
    return 0;
}

static int sheet_extras(struct Build *b, int id, const char *n) {
    char path[1024];
    long len;
    uint8_t *s, shadow = 1, blend = 0;
    cJSON *j;
    const cJSON *v;
    snprintf(path, sizeof(path), "%s/sheets/%.*s.json", b->dir, (int)strlen(n) - 4, n);
    s = read_file(path, &len);
    if (s) {
        if (id < NSHEETS) {
            free(s);
            return fail(b, "sheets/%.*s.json: only a new sheet (336 and up) has one; the game's keep their shadow and "
                           "order", (int)strlen(n) - 4, n);
        }
        j = cJSON_Parse((const char *)s + (len >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3) ? 3 : 0));
        free(s);
        if (!j)
            return fail(b, "sheets/%.*s.json: not valid JSON", (int)strlen(n) - 4, n);
        cJSON_ArrayForEach(v, j) {
            if (!strcmp(v->string, "shadow") && cJSON_IsBool(v))
                shadow = (uint8_t)cJSON_IsTrue(v);
            else if (!strcmp(v->string, "blend") && cJSON_IsNumber(v) && v->valueint >= 0 && v->valueint <= 2 &&
                     v->valuedouble == v->valueint)
                blend = (uint8_t)v->valueint;
            else {
                fail(b, "sheets/%.*s.json: \"%s\": the keys are \"shadow\" (true / false) and \"blend\" (0-2)",
                     (int)strlen(n) - 4, n, v->string);
                cJSON_Delete(j);
                return -1;
            }
        }
        cJSON_Delete(j);
    }
    if (id >= NSHEETS) {
        add_fix(b, (uint32_t)(uintptr_t)&gPortSpriteSheetHasShadow[id], &shadow, 1);
        add_fix(b, (uint32_t)(uintptr_t)&gPortSpriteSheetBlendKinds[id], &blend, 1);
    }
    return 0;
}

static int build_sheets(struct Build *b) {
    char path[1024], perr[256];
    PortDir *d;
    struct PortDirent *e;
    int rc = 0;
    snprintf(path, sizeof(path), "%s/sheets", b->dir);
    if (!(d = port_opendir(path)))
        return 0;
    while (!rc && (e = port_readdir(d))) {
        const char *n = e->d_name;
        size_t len = strlen(n);
        struct PortPng im;
        uint8_t tiles[SHEET_BYTES];
        uint16_t pal[16];
        uint32_t at_tiles, at_pal;
        int id;
        if (n[0] == '.' || len < 4 || strcmp(n + len - 4, ".png"))
            continue;
        if ((id = number_of(n, PORT_NSHEETS - 1)) < 0) {
            rc = fail(b, "sheets/%s: a sheet's file is its number, 000-%d (sheets/005.png; 336 and up: new sheets)", n,
                      PORT_NSHEETS - 1);
            break;
        }
        snprintf(path, sizeof(path), "%s/sheets/%s", b->dir, n);
        if (port_png_load(path, &im, perr, sizeof(perr))) {
            rc = fail(b, "sheets/%s: %s", n, perr);
            break;
        }
        rc = sheet_from_png(b, n, &im, tiles, pal);
        port_png_free(&im);
        if (rc || (rc = sheet_extras(b, id, n)))
            break;
        if (!(at_tiles = put_lz(b, tiles, SHEET_BYTES)) || !(at_pal = put(b, pal, sizeof(pal)))) {
            rc = -1;
            break;
        }
        if (id < NSHEETS) {
            add_ptr(b, &gFieldSpriteTiles[id], at_tiles);
            add_ptr(b, &gFieldSpritePalettes[id], at_pal);
        } else {
            add_ptr(b, &gPortFieldSpriteTiles[id], at_tiles);
            add_ptr(b, &gPortFieldSpritePalettes[id], at_pal);
        }
        if (b->dump) {
            char kind[32];
            snprintf(kind, sizeof(kind), "sheet%03d_tiles", id);
            dump(b, 0, kind, tiles, SHEET_BYTES);
            snprintf(kind, sizeof(kind), "sheet%03d_pal", id);
            dump(b, 0, kind, pal, sizeof(pal));
        }
        b->m->nsheets++;
        b->m->sheet[id] = 1;
    }
    port_closedir(d);
    return rc;
}

// portraits/NNN.png: the message portrait of character NNN, 64x64 a face, up to 9 faces side by side (64 to 576 px
// wide), 16 colours. 001-175 replace the game's characters (000 stands for the player's, by form), 176-254
// are new ones (a message shows them with <FB side NNN face>, NNN in hex). A face the picture does not have shows face
// 0. The tiles (8x8, row by row) in the game's "Le" compression and the palette go into the region, gPortraitTiles[NNN][0-8] /
// gPortraitPalettes[NNN] point at them.
static int build_portraits(struct Build *b) {
    char path[1024], perr[256], what[64];
    PortDir *d;
    struct PortDirent *e;
    int rc = 0;
    snprintf(path, sizeof(path), "%s/portraits", b->dir);
    if (!(d = port_opendir(path)))
        return 0;
    while (!rc && (e = port_readdir(d))) {
        const char *n = e->d_name;
        size_t len = strlen(n);
        struct PortPng im;
        uint8_t *idx, tiles[PORTRAIT_BYTES];
        uint16_t pal[16];
        uint32_t at[9], at_pal;
        int id, faces, f, t;
        if (n[0] == '.' || len < 4 || strcmp(n + len - 4, ".png"))
            continue;
        if ((id = number_of(n, PORT_NPORTRAITS - 1)) < 1) {
            rc = fail(b, "portraits/%s: a portrait's file is its character's number, 001-%d (portraits/176.png; 176 "
                         "and up: new characters)", n, PORT_NPORTRAITS - 1);
            break;
        }
        snprintf(path, sizeof(path), "%s/portraits/%s", b->dir, n);
        if (port_png_load(path, &im, perr, sizeof(perr))) {
            rc = fail(b, "portraits/%s: %s", n, perr);
            break;
        }
        faces = im.w / 64;
        if (im.h != 64 || im.w % 64 || faces < 1 || faces > 9) {
            rc = fail(b, "portraits/%s: must be 64 high and 64 a face wide, 1 to 9 faces (64-576), is %dx%d", n, im.w,
                      im.h);
            port_png_free(&im);
            break;
        }
        idx = malloc((size_t)im.w * 64);
        snprintf(what, sizeof(what), "portraits/%s", n);
        rc = png_colours(b, what, &im, idx, pal);
        for (f = 0; !rc && f < faces; f++) {
            for (t = 0; t < 64; t++)
                tile4(tiles + t * 32, idx, im.w, f * 64 + (t % 8) * 8, (t / 8) * 8);
            if (!(at[f] = put_le(b, tiles, PORTRAIT_BYTES)))
                rc = -1;
            if (!rc && b->dump) {
                char kind[32];
                snprintf(kind, sizeof(kind), "portrait%03d_%d", id, f);
                dump(b, 0, kind, tiles, PORTRAIT_BYTES);
            }
        }
        free(idx);
        port_png_free(&im);
        if (rc || !(at_pal = put(b, pal, sizeof(pal)))) {
            rc = -1;
            break;
        }
        for (f = 0; f < 9; f++)
            add_ptr(b, id < NPORTRAITS ? (const void *)&gPortraitTiles[id][f] : (const void *)&gPortPortraitTiles[id][f],
                    at[f < faces ? f : 0]);
        add_ptr(b, id < NPORTRAITS ? (const void *)&gPortraitPalettes[id] : (const void *)&gPortPortraitPalettes[id],
                at_pal);
        b->m->nportraits++;
        b->m->portrait[id] = 1;
    }
    port_closedir(d);
    return rc;
}

static struct ModMaps *mod_of(const char *id) {
    int i;
    for (i = 0; i < sNMods; i++)
        if (!strcmp(sMods[i].id, id))
            return &sMods[i];
    return NULL;
}

int port_mod_maps_load(const char *mod_dir, const char *mod_id, const char *dump_dir, char *err, int errlen) {
    char path[1024];
    struct stat st;
    struct Build *b;
    struct ModMaps *m;
    uint32_t top0 = sTop;
    int a, rc = 0, n = 0;
    snprintf(path, sizeof(path), "%s/maps", mod_dir);
    if (stat(path, &st) || !S_ISDIR(st.st_mode)) {
        snprintf(path, sizeof(path), "%s/sheets", mod_dir);
        if (stat(path, &st) || !S_ISDIR(st.st_mode)) {
            snprintf(path, sizeof(path), "%s/portraits", mod_dir);
            if (stat(path, &st) || !S_ISDIR(st.st_mode))
                return 0; // no maps/, sheets/ nor portraits/
        }
    }
    if (gPortImageSize > PORT_MOD_MAPS_BASE - 0x08000000u) {
        snprintf(err, errlen, "maps: the game image reaches the maps' region");
        return -1;
    }
    if (!(m = mod_of(mod_id))) {
        if (sNMods == MAX_MODS) {
            snprintf(err, errlen, "maps: more than %d mods with maps", MAX_MODS);
            return -1;
        }
        m = &sMods[sNMods++];
    }
    free(m->exit_owner);
    free(m->banks);
    free(m->size);
    free(m->sheet);
    if (sApplied == m)
        sApplied = NULL; // its free areas go: nothing draws from them until it is applied again
    free_free(m);
    memset(m, 0, sizeof(*m));
    snprintf(m->id, sizeof(m->id), "%s", mod_id);
    m->exit_owner = malloc(sizeof(*m->exit_owner) * NAREAS);
    m->banks = calloc(NAREAS, 1);
    m->size = calloc(NAREAS, sizeof(*m->size));
    m->sheet = calloc(PORT_NSHEETS, 1);
    b = calloc(1, sizeof(*b));
    b->dir = mod_dir, b->dump = dump_dir, b->err = err, b->errlen = errlen, b->m = m;
    for (a = 0; a < NAREAS; a++)
        m->exit_owner[a] = -1;
    { // the area folders: area_NNN (three digits at least), ids 0-65534 (192 and up: new areas)
        PortDir *d;
        struct PortDirent *e;
        snprintf(path, sizeof(path), "%s/maps", mod_dir);
        if ((d = port_opendir(path)) != NULL) {
            while (!rc && (e = port_readdir(d)) != NULL) {
                char tail;
                int id, len = (int)strlen(e->d_name);
                if (strncmp(e->d_name, "area_", 5))
                    continue;
                if (sscanf(e->d_name, "area_%d%c", &id, &tail) != 1 || len < 8 || id < 0 ||
                    strspn(e->d_name + 5, "0123456789") != (size_t)(len - 5))
                    continue; // not an area folder name
                if (id >= NAREAS)
                    rc = fail(b, "maps/%s: an area id is 0-%d (192 and up: new areas)", e->d_name, NAREAS - 1);
                else if (len - 5 > 3 && e->d_name[5] == '0')
                    rc = fail(b, "maps/%s: write it area_%03d", e->d_name, id);
                else {
                    snprintf(path, sizeof(path), "%s/maps/%s/area.json", mod_dir, e->d_name);
                    if (!stat(path, &st))
                        m->banks[id] |= 0x80; // found (the bank count is set when it is built)
                }
            }
            port_closedir(d);
        }
    }
    if (!rc)
        rc = read_messages(b);
    if (!rc)
        rc = build_sheets(b);
    if (!rc)
        rc = build_portraits(b);
    for (a = 0; a < NAREAS && !rc; a++) {
        if (!(m->banks[a] & 0x80))
            continue;
        m->banks[a] = 0;
        rc = build_area(b, a);
        n++;
    }
    free(b->gfx_name);
    free(b->gfx_addr);
    free(b->msg_id);
    free(b->msg_addr);
    free(b);
    if (rc) {
        free(m->fix);
        free(m->exits);
        free(m->exit_owner);
        free(m->banks);
        free(m->size);
        free(m->sheet);
        free_free(m);
        memset(m, 0, sizeof(*m));
        sTop = top0; // the region it took is free again
        return -1;
    }
    m->nareas = n;
    return 0;
}

int port_mod_maps_areas(const char *mod_id) {
    struct ModMaps *m = mod_of(mod_id);
    return m ? m->nareas : 0;
}

uint32_t port_mod_maps_bytes(const char *mod_id) {
    struct ModMaps *m = mod_of(mod_id);
    return m ? m->used : 0;
}

int port_mod_maps_sheets(const char *mod_id) {
    struct ModMaps *m = mod_of(mod_id);
    return m ? m->nsheets : 0;
}

void port_mod_maps_drop(const char *mod_id) {
    struct ModMaps *m = mod_of(mod_id);
    if (m)
        m->nareas = 0, m->nfix = 0, m->nexits = 0, m->nsheets = 0, m->nportraits = 0;
}

// ---------------------------------------------------------------- applying
void port_mod_maps_apply(const char *ruleset) {
    struct ModMaps *m = NULL;
    int i;
    for (i = sNSaved - 1; i >= 0; i--)
        memcpy((void *)(uintptr_t)sSaved[i].addr, sSaved[i].bytes, sSaved[i].len);
    sNSaved = 0;
    sApplied = NULL;
    if (ruleset && !strncmp(ruleset, "mod:", 4)) {
        char id[64];
        const char *c = strchr(ruleset + 4, ':');
        int n = c ? (int)(c - ruleset - 4) : (int)strlen(ruleset + 4);
        snprintf(id, sizeof(id), "%.*s", n < 63 ? n : 63, ruleset + 4);
        m = mod_of(id);
    }
    if (m && !port_ruleset_mod(ruleset))
        m = NULL; // the mod is off: its ruleset's saves are locked, the image's areas
    if (!m || (!m->nfix && !m->picks)) {
        sync_tables();
        return;
    }
    fprintf(stderr, "port: maps %s: %d areas, %d sheets, %d portraits\n", ruleset, m->nareas, m->nsheets, m->nportraits);
    free(sSaved);
    sSaved = malloc(sizeof(*sSaved) * m->nfix);
    for (i = 0; i < m->nfix; i++) {
        sSaved[i].addr = m->fix[i].addr;
        sSaved[i].len = m->fix[i].len;
        memcpy(sSaved[i].bytes, (void *)(uintptr_t)m->fix[i].addr, m->fix[i].len);
        memcpy((void *)(uintptr_t)m->fix[i].addr, m->fix[i].bytes, m->fix[i].len);
    }
    sNSaved = m->nfix;
    sApplied = m;
    sync_tables();
    for (i = 0; i < NAREAS; i++)
        if (m->size[i][0] | m->size[i][1])
            gPortAreaMapSizes[i][0] = m->size[i][0], gPortAreaMapSizes[i][1] = m->size[i][1];
}

const void *port_mod_exit_message(int area, int value) {
    int i, owner;
    if (!sApplied || area < 0 || area >= NAREAS || (owner = sApplied->exit_owner[area]) < 0)
        return NULL;
    for (i = 0; i < sApplied->nexits; i++)
        if (sApplied->exits[i].owner == owner && sApplied->exits[i].local == value) {
            fprintf(stderr, "port: exit message %u of mod %s\n", sApplied->exits[i].id, sApplied->id);
            return (const void *)(uintptr_t)sApplied->exits[i].msg;
        }
    return NULL;
}

int port_mod_sheet_replaced(int sheet) {
    return sApplied && sheet >= 0 && sheet < PORT_NSHEETS && sApplied->sheet[sheet];
}

int port_mod_maps_portraits(const char *mod_id) {
    struct ModMaps *m = mod_of(mod_id);
    return m ? m->nportraits : 0;
}

int port_mod_has_sheet(const char *mod_id, int sheet) {
    struct ModMaps *m = mod_of(mod_id);
    if (sheet < 0 || sheet >= PORT_NSHEETS)
        return 0;
    if (m && m->sheet && m->sheet[sheet])
        return 1;
    return sheet < NSHEETS && gFieldSpriteTiles[sheet] && gFieldSpritePalettes[sheet];
}

// A list of the applied mod's region written in its "sprites" list form: the bytes, 0xFF, "WIDE", then a u16 a slot
// (0xFFFF: the byte's own meaning). The sheet of slot `slot`, or -1 (the byte decides).
int port_mod_wide_sheet(const uint8_t *list, unsigned slot) {
    uint32_t at = (uint32_t)(uintptr_t)list;
    unsigned n;
    uint16_t w;
    if (!sApplied || !list || at < PORT_MOD_MAPS_BASE || at >= sTop)
        return -1;
    for (n = 0; n < 16 && list[n] != 0xFF; n++)
        ;
    if (n == 16 || slot >= n || at + n + 5 + 2 * n > sTop || memcmp(list + n + 1, "WIDE", 4))
        return -1;
    memcpy(&w, list + n + 5 + 2 * slot, 2);
    return w == 0xFFFF ? -1 : w;
}

int port_mod_area_palette_banks(int area) {
    return sApplied && area >= 0 && area < NAREAS && sApplied->banks[area] ? sApplied->banks[area] : 13;
}

int port_mod_maps_dump(const char *mod_dir, const char *out_dir) {
    char err[512] = "";
    if (port_mod_maps_load(mod_dir, "dump", out_dir, err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    printf("maps: %d areas, %u KB\n", port_mod_maps_areas("dump"), (port_mod_maps_bytes("dump") + 1023) / 1024);
    return 0;
}

// port_ppu.c: layer k (0-2: screen blocks 6, 10, 14) of the field's area, when the applied mod draws it from a free
// tileset; NULL otherwise
const struct PortFreeLayer *port_free_layer(int k) {
    uint32_t area = FIELD_AREA;
    if (!sApplied || !sApplied->free || area >= NAREAS || !sApplied->free[area] || k < 0 || k > 2)
        return NULL;
    return &sApplied->free[area]->l[k];
}

int port_free_area(void) {
    return port_free_layer(0) != NULL;
}

int port_free_anim_frame(void) {
    uint32_t area = FIELD_AREA;
    const uint8_t *anim = area < NAREAS ? gPortAreaTileAnims[area] : NULL;
    int at = gFieldWork.bg_anim_frame;
    if (!anim || !anim[2] || at < 1 || at > 250)
        return 0;
    return anim[at - 1 + 3] == 0xFF ? 0 : anim[at - 1 + 3];
}

// A random battle of the applied mod's area (src/battle/prebattle.c): "encounter_groups" as a list, picked by roll
// (0-99) over its chances; -1 when the area keeps the game's 4 groups (40/30/20/10).
int port_area_battle_pick(uint32_t area, uint32_t roll) {
    const struct AreaPicks *p;
    uint32_t acc = 0;
    int i;
    if (!sApplied || !sApplied->picks || area >= NAREAS || !(p = sApplied->picks[area]))
        return -1;
    for (i = 0; i < p->n; i++)
        if (roll < (acc += p->chance[i]))
            return p->battle[i];
    return p->battle[p->n - 1];
}

int port_mod_battles_has(const char *mod_id, uint32_t id); // port_mod_battles.c

// At load (port_mods.c, after the mod's battles): every battle of an area's list is the game's (0-245) or the mod's.
int port_mod_maps_check_picks(const char *mod_id, char *err, int errlen) {
    const struct ModMaps *m = mod_of(mod_id);
    int a, i;
    for (a = 0; m && m->picks && a < NAREAS; a++)
        for (i = 0; m->picks[a] && i < m->picks[a]->n; i++)
            if (m->picks[a]->battle[i] >= 246 && !port_mod_battles_has(mod_id, m->picks[a]->battle[i])) {
                snprintf(err, errlen, "maps/area_%03d/area.json: \"encounter_groups\": battle %u is not the game's (0-245) "
                         "nor a battles/%03u.json of the mod", a, m->picks[a]->battle[i], m->picks[a]->battle[i]);
                return -1;
            }
    return 0;
}
