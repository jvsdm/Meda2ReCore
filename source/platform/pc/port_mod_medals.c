// Medals in mods: medals/NNN.json over the game's Medal NNN (port_mod_medals.h).
//
// The game reads a Medal from three tables of the image: gMedalRecords (16 bytes: the id, the Attribute, the Aim skill
// type, the four levels where the Medal's sprite changes form (0xFF none), the compatibility icon, the level step of
// each of the 8 skills every 10 levels; medal_add_by_id, init_enemy_bot_medal), gMedalMedaforceIds (its 3 Medaforces,
// open at levels 10 / 30 / 60) and gMedalNames (the name a new Medal gets, and the Medal's kind on the screens). While
// the open save's ruleset is one of the mod's, its files are written over them; any other ruleset gets the image's back.
//
// Pictures: medals/NNN_F.png is form F (0 the first, up to 4) of Medal NNN, 64x64 with up to 15 colours of its own
// (+ transparent): its tiles go "Le"-packed into the mods' region and gMedalSpriteGfx[NNN][F] points at them; its
// colours are the sprite's alone (port_sprite_own_pal: the game draws every Medal with one shared bank).
// medals/NNN_icon.png is the 16x16 icon of the lists, written over gMedalIconTiles. In the colours of the game's icons
// it is drawn as the game's (each screen's own BG bank); with colours of its own (up to 15) the PC's renderer knows
// its tiles wherever a screen copies them (port_icon_copied from the BIOS copies, port_icon_tile_pal in port_ppu.c)
// and draws them in those colours. A form the Medal reaches (its "forms" levels) needs a picture: the
// game's, or the mod's.
//
// New Medals: medals/030.json to 593.json are Medals the game doesn't have (platform/pc/port_medals_wide.c holds their
// tables and list slots). One needs "names" and either "like": N (a game Medal 0-29 whose record, Medaforces,
// pictures and icon it starts from; its own fields go over them) or all of attribute, aim, compatibility, forms,
// skills and medaforce with its form 0 picture and icon. Their pictures are packed apart (not in the 30's slots).
#include "port_os.h"
#include "port_png.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "third_party/cJSON.h"
#include "port_mod_medals.h"
#include "port_mods.h"
#include "port_rulesets.h"

int port_ui_lang_find(const char *code); // port_text.c
extern const unsigned char gMedalRecords[][16];
extern const unsigned char gMedalMedaforceIds[];
extern const unsigned int gMedalNames[];
extern const unsigned char *PTR32 const gMedalSpriteGfx[][5];
extern const unsigned char gMedalIconTiles[];
extern const unsigned short gMedalsListBgPalette[];
void port_medal_set_name(unsigned int id, const unsigned char *name); // port_medals_wide.c
unsigned int find_medal_slot_by_id(unsigned int id);                 // inventory.c: slot + 1, 0 when not owned

#define ART_AT (PORT_MOD_BASE + 0x380000u)  // the applied mod's Medal pictures, "Le"-packed, one slot a form
#define ART_SLOT 0x900u                     // 6 + 2048 + a flag byte per 12: 2225 bytes at most
#define ART_BYTES 2048                      // 64x64, 4 bits a pixel, tiles row by row (OBJ 1D)
#define ICON_BYTES 0x80                     // 16x16: 4 tiles
#define ICON_BANK 6                         // the BG bank the Medals list draws icons with (tile entries 0x6xxx)

#define MAX_MODS 64
#define NAME_BYTES 16                       // a name in the game's codes, 0xFE included
#define NAMES_AT (PORT_MOD_BASE + 0x3F0000u) // the applied mod's Medal names: the end of the mods' names region

struct Medal {
    int used;
    int like;                               // a new Medal's game Medal 0-29 (-1: none)
    int attribute, aim, compat;             // -1: the game's
    int forms[4], has_forms;                // levels where the sprite changes form (0: none)
    int skills[8], has_skills;              // level step per 10 levels of each skill
    int medaforce[3], has_medaforce;
    int evolve[4][4], n_evolve;             // "evolve": to, level, skill type (-1: any), its level at least
    char *names[PORT_MOD_LANGS];            // UTF-8; NULL: the en-US one (all NULL: the game's name)
    uint8_t *art[5];                        // the mod's pictures of each form (ART_BYTES), NULL: the game's
    uint16_t pal[5][16];                    // their colours
    uint8_t *icon;                          // ICON_BYTES, NULL: the game's
    uint16_t icon_pal[16];                  // its own colours (icon_own: not the game icons' bank)
    int icon_own;
    uint8_t *le[5];                         // a new Medal's pictures "Le"-packed (built when applied)
};

struct ModMedals {
    char id[64];
    int count;
    struct Medal m[PORT_MOD_MEDALS];
};

static struct ModMedals *sMods[MAX_MODS];
static int sNMods;

// The applied mod's icons with colours of their own (by Medal id), and where the screens copied icons: a BG tile of
// VRAM the icon tile it was copied from (CpuSet / CpuFastSet from gMedalIconTiles, port_icon_copied), + 1
static const uint16_t *sOwnPal[PORT_MOD_MEDALS];
static int sOwnCount;
static uint16_t sTileSrc[0x10000 / 32];

static void own_clear(void) {
    memset(sOwnPal, 0, sizeof(sOwnPal));
    sOwnCount = 0;
}

static void own_add(int id, const uint16_t *pal) {
    sOwnPal[id] = pal;
    sOwnCount++;
}

void port_icon_copied(const void *src, void *dst, uint32_t bytes) {
    uintptr_t s = (uintptr_t)src, b = (uintptr_t)gMedalIconTiles, d = (uintptr_t)dst, k;
    if (d < 0x06000000u || d >= 0x06010000u)
        return;
    for (k = 0; k * 32 < bytes && (d - 0x06000000u) / 32 + k < 0x10000 / 32; k++) {
        uintptr_t from = s + k * 32;
        sTileSrc[(d - 0x06000000u) / 32 + k] = from >= b && from < b + PORT_MOD_MEDALS * ICON_BYTES && !((from - b) & 31)
                                                   ? (uint16_t)((from - b) / 32 + 1) : 0;
    }
}

int port_icon_own_count(void) {
    return sOwnCount;
}

const uint16_t *port_icon_tile_pal(int t, const uint8_t *tile) {
    int src = sTileSrc[t] - 1;
    if (src < 0 || !sOwnPal[src / 4])
        return NULL;
    if (memcmp(tile, gMedalIconTiles + src * 32, 32)) { // the screen has put something else there since
        sTileSrc[t] = 0;
        return NULL;
    }
    return sOwnPal[src / 4];
}
static struct ModMedals *sApplied;
static uint8_t sRecords[PORT_MOD_MEDALS][16], sForces[PORT_MOD_MEDALS][3]; // the image's, while a mod is applied
static uint32_t sNames[PORT_MOD_MEDALS];                                    // the name slots as the game text left them
static uint8_t sNamed[PORT_MOD_MEDALS];
static const unsigned char *PTR32 sGfx[PORT_MOD_MEDALS][5];      // the image's picture pointers, while a mod is applied
static uint8_t sIcons[PORT_MOD_MEDALS][ICON_BYTES];

// The game's record and pictures of Medal id, whatever mod is applied now
static const uint8_t *game_record(int id) {
    return sApplied ? sRecords[id] : gMedalRecords[id];
}

static const unsigned char *game_gfx(int id, int f) {
    return sApplied ? sGfx[id][f] : gMedalSpriteGfx[id][f];
}

// The picture the game shows for a form it has no art of (Medal 29's last slot: the same one in every gap)
static int game_has_form(int id, int f) {
    return f == 0 || game_gfx(id, f) != game_gfx(PORT_GAME_MEDALS - 1, 4);
}

static struct ModMedals *mod_of(const char *id) {
    int i;
    for (i = 0; i < sNMods; i++)
        if (!strcmp(sMods[i]->id, id))
            return sMods[i];
    return NULL;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    char *s;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    s = malloc((size_t)n + 1);
    if (s && fread(s, 1, (size_t)n, f) != (size_t)n)
        free(s), s = NULL;
    fclose(f);
    if (s)
        s[n] = 0;
    return s;
}

static void free_medal(struct Medal *m) {
    int l;
    for (l = 0; l < PORT_MOD_LANGS; l++)
        free(m->names[l]);
    for (l = 0; l < 5; l++)
        free(m->art[l]), free(m->le[l]);
    free(m->icon);
    memset(m, 0, sizeof(*m));
}

// a list of n numbers lo-hi (null allowed where nulls: it reads 0)
static int numbers(const cJSON *v, int n, int lo, int hi, int nulls, int *out) {
    int i;
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != n)
        return -1;
    for (i = 0; i < n; i++) {
        const cJSON *e = cJSON_GetArrayItem(v, i);
        if (nulls && cJSON_IsNull(e))
            out[i] = 0;
        else if (!cJSON_IsNumber(e) || e->valuedouble != (double)e->valueint || e->valueint < lo || e->valueint > hi)
            return -1;
        else
            out[i] = e->valueint;
    }
    return 0;
}

static int one(const cJSON *j, const char *key, int lo, int hi, int *out) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, key);
    *out = -1;
    if (!v)
        return 0;
    if (!cJSON_IsNumber(v) || v->valuedouble != (double)v->valueint || v->valueint < lo || v->valueint > hi)
        return -1;
    *out = v->valueint;
    return 0;
}

// The keys a medals/NNN.json may have: any other is a typo the game would skip without a word.
static const char *const kMedalKeys[] = {"names", "like", "attribute", "aim", "compatibility", "forms", "skills",
                                         "medaforce", "evolve"};

// "evolve": up to 4 rules {"to": Medal, "level": 1-100, "skill": 0-7, "min": 0-100}, the first that holds wins
static int read_evolve(const char *file, const cJSON *v, int id, struct Medal *m, char *err, int errlen) {
    const cJSON *r, *k;
    int n = 0;
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) < 1 || cJSON_GetArraySize(v) > 4)
        return snprintf(err, errlen, "%s: \"evolve\" is a list of 1 to 4 rules", file), -1;
    for (r = v->child; r; r = r->next, n++) {
        int *e = m->evolve[n];
        if (!cJSON_IsObject(r))
            return snprintf(err, errlen, "%s: evolve %d is not {\"to\": ..., \"level\": ...}", file, n + 1), -1;
        for (k = r->child; k; k = k->next)
            if (strcmp(k->string, "to") && strcmp(k->string, "level") && strcmp(k->string, "skill") &&
                strcmp(k->string, "min"))
                return snprintf(err, errlen, "%s: evolve %d: \"%s\" is not a rule key (to, level, skill, min)", file,
                                n + 1, k->string), -1;
        if (!cJSON_GetObjectItemCaseSensitive(r, "to") || one(r, "to", 0, PORT_MOD_MEDALS - 1, &e[0]) || e[0] == id)
            return snprintf(err, errlen, "%s: evolve %d: \"to\" is another Medal, 000-%03d", file, n + 1,
                            PORT_MOD_MEDALS - 1), -1;
        if (!cJSON_GetObjectItemCaseSensitive(r, "level") || one(r, "level", 1, 100, &e[1]))
            return snprintf(err, errlen, "%s: evolve %d: \"level\" is 1-100", file, n + 1), -1;
        if (one(r, "skill", 0, 7, &e[2]))
            return snprintf(err, errlen, "%s: evolve %d: \"skill\" is a skill type, 0-7", file, n + 1), -1;
        if (one(r, "min", 0, 100, &e[3]) || (e[2] >= 0) != (e[3] >= 0))
            return snprintf(err, errlen, "%s: evolve %d: \"skill\" and \"min\" (0-100) go together", file, n + 1), -1;
    }
    m->n_evolve = n;
    return 0;
}

// forms the game reaches in order: each level above the one before, none after a null (medal_tier_for_level checks
// from the 4th down, so a lower level later, a repeat or a gap would skip a form without a word)
static int forms_in_order(const int *f) {
    int i;
    for (i = 1; i < 4; i++)
        if (f[i] && (!f[i - 1] || f[i] <= f[i - 1]))
            return 0;
    return 1;
}

static int read_medal(const char *file, const char *text, int id, struct Medal *m, char *err, int errlen) {
    cJSON *j = cJSON_Parse(text);
    const cJSON *v;
    int l, rc = 0;
    memset(m, 0, sizeof(*m));
    m->used = 1;
    if (!cJSON_IsObject(j)) {
        snprintf(err, errlen, "%s: not a JSON object", file);
        cJSON_Delete(j);
        return -1;
    }
    for (v = j->child; v && !rc; v = v->next) {
        size_t k;
        for (k = 0; k < sizeof(kMedalKeys) / sizeof(kMedalKeys[0]) && strcmp(v->string, kMedalKeys[k]); k++)
            ;
        if (k == sizeof(kMedalKeys) / sizeof(kMedalKeys[0]))
            rc = snprintf(err, errlen, "%s: \"%s\" is not a Medal key (names, like, attribute, aim, compatibility, "
                          "forms, skills, medaforce)", file, v->string), -1;
    }
    if (rc)
        ;
    else if (one(j, "like", 0, PORT_GAME_MEDALS - 1, &m->like))
        rc = snprintf(err, errlen, "%s: \"like\" is a game Medal, 0-%d", file, PORT_GAME_MEDALS - 1), -1;
    else if (m->like >= 0 && id < PORT_GAME_MEDALS)
        rc = snprintf(err, errlen, "%s: \"like\" is for a new Medal (030 on)", file), -1;
    else if (id >= PORT_GAME_MEDALS && !cJSON_GetObjectItemCaseSensitive(j, "names"))
        rc = snprintf(err, errlen, "%s: a new Medal needs \"names\"", file), -1;
    else if (id >= PORT_GAME_MEDALS && m->like < 0 &&
             !(cJSON_GetObjectItemCaseSensitive(j, "attribute") && cJSON_GetObjectItemCaseSensitive(j, "aim") &&
               cJSON_GetObjectItemCaseSensitive(j, "compatibility") && cJSON_GetObjectItemCaseSensitive(j, "forms") &&
               cJSON_GetObjectItemCaseSensitive(j, "skills") && cJSON_GetObjectItemCaseSensitive(j, "medaforce")))
        rc = snprintf(err, errlen, "%s: a new Medal needs \"like\" (a game Medal) or all of attribute, aim, "
                      "compatibility, forms, skills and medaforce", file), -1;
    else if (one(j, "attribute", 0, PORT_MEDAL_ATTRIBUTES - 1, &m->attribute))
        rc = snprintf(err, errlen, "%s: \"attribute\" is 0-%d", file, PORT_MEDAL_ATTRIBUTES - 1), -1;
    else if (one(j, "aim", 0, 7, &m->aim))
        rc = snprintf(err, errlen, "%s: \"aim\" is a skill type, 0-7", file), -1;
    else if (one(j, "compatibility", 0, PORT_MEDAL_COMPAT_MAX, &m->compat))
        rc = snprintf(err, errlen, "%s: \"compatibility\" is 0-%d", file, PORT_MEDAL_COMPAT_MAX), -1;
    if (!rc && (v = cJSON_GetObjectItemCaseSensitive(j, "forms"))) {
        if (numbers(v, 4, 1, 100, 1, m->forms) || !forms_in_order(m->forms))
            rc = snprintf(err, errlen, "%s: \"forms\" is 4 levels 1-100, each above the one before (null: no more "
                          "forms)", file), -1;
        m->has_forms = 1;
    }
    if (!rc && (v = cJSON_GetObjectItemCaseSensitive(j, "skills"))) {
        if (numbers(v, 8, 0, 100, 0, m->skills))
            rc = snprintf(err, errlen, "%s: \"skills\" is 8 numbers 0-100 (each skill's step every 10 levels)", file), -1;
        m->has_skills = 1;
    }
    if (!rc && (v = cJSON_GetObjectItemCaseSensitive(j, "medaforce"))) {
        if (numbers(v, 3, 0, PORT_MEDAFORCES - 1, 0, m->medaforce))
            rc = snprintf(err, errlen, "%s: \"medaforce\" is 3 Medaforces 0-%d (open at levels 10, 30, 60)", file,
                          PORT_MEDAFORCES - 1), -1;
        m->has_medaforce = 1;
    }
    if (!rc && (v = cJSON_GetObjectItemCaseSensitive(j, "evolve")))
        rc = read_evolve(file, v, id, m, err, errlen);
    if (!rc && (v = cJSON_GetObjectItemCaseSensitive(j, "names"))) {
        uint8_t enc[NAME_BYTES];
        if (!cJSON_IsObject(v) || !cJSON_IsString(cJSON_GetObjectItemCaseSensitive(v, "en-US")))
            rc = snprintf(err, errlen, "%s: \"names\" needs \"en-US\"", file), -1;
        for (v = rc ? NULL : v->child; !rc && v; v = v->next) {
            if ((l = port_mod_lang(v->string)) < 0)
                rc = snprintf(err, errlen, "%s: names.%s is not a language code (en-US, ja, fr...)", file, v->string), -1;
            else if (!cJSON_IsString(v) || !v->valuestring[0] ||
                     ((!l || port_ui_lang_find(v->string) >= 0) && // another language's: kept for when the game has it
                      port_mods_encode(v->valuestring, enc, PORT_MEDAL_NAME_MAX + 1) < 0))
                rc = snprintf(err, errlen, "%s: names.%s: 1 to %d characters of the font", file, v->string,
                              PORT_MEDAL_NAME_MAX), -1;
            else
                free(m->names[l]), m->names[l] = strdup(v->valuestring);
        }
    }
    cJSON_Delete(j);
    if (rc)
        free_medal(m);
    return rc ? -1 : 0;
}

void port_mod_medals_drop(const char *mod_id) {
    struct ModMedals *m = mod_of(mod_id);
    int i;
    if (!m)
        return;
    if (sApplied == m)
        port_mod_medals_apply(NULL);
    for (i = 0; i < PORT_MOD_MEDALS; i++)
        free_medal(&m->m[i]);
    m->count = 0;
}

// A PNG's 16 colours: indexed (index 0 transparent, up to 16) or RGBA (alpha 0 transparent, up to 15 opaque). idx: w*h
static int png_colours(const char *file, const struct PortPng *im, uint8_t *idx, uint16_t *pal, char *err, int errlen) {
    uint8_t cols[16][3];
    int ncol = 1, i, k, n = im->w * im->h;
    memset(cols, 0, sizeof(cols));
    if (im->indexed) {
        for (i = 0; i < n; i++)
            if ((idx[i] = im->idx[i]) > 15)
                return snprintf(err, errlen, "%s: colour index %d > 15 (up to 16 colours, 0 = transparent)", file,
                                idx[i]), -1;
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
                    return snprintf(err, errlen, "%s: more than 15 opaque colours (15 + transparent)", file), -1;
                memcpy(cols[ncol++], c, 3);
            }
            idx[i] = (uint8_t)k;
        }
    for (i = 0; i < 16; i++)
        pal[i] = (uint16_t)(cols[i][0] >> 3 | (cols[i][1] >> 3) << 5 | (cols[i][2] >> 3) << 10);
    return 0;
}

static void tile4(uint8_t *dst, const uint8_t *idx, int stride, int ox, int oy) {
    int x, y;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x += 2)
            dst[y * 4 + x / 2] = (uint8_t)(idx[(oy + y) * stride + ox + x] | idx[(oy + y) * stride + ox + x + 1] << 4);
}

// medals/NNN_F.png (form F, 64x64) or medals/NNN_icon.png (16x16, the game icons' colours) into Medal m
static int read_picture(const char *dir, const char *name, int form, struct Medal *m, char *err, int errlen) {
    char path[1200], file[64], perr[160];
    struct PortPng im;
    uint8_t idx[64 * 64];
    uint16_t pal[16];
    int size = form < 0 ? 16 : 64, t, i, k;
    snprintf(file, sizeof(file), "medals/%.40s", name);
    snprintf(path, sizeof(path), "%s/medals/%s", dir, name);
    if (port_png_load(path, &im, perr, sizeof(perr)))
        return snprintf(err, errlen, "%s: %s", file, perr), -1;
    if (im.w != size || im.h != size) {
        snprintf(err, errlen, "%s: must be %dx%d, is %dx%d", file, size, size, im.w, im.h);
        port_png_free(&im);
        return -1;
    }
    if (png_colours(file, &im, idx, pal, err, errlen)) {
        port_png_free(&im);
        return -1;
    }
    port_png_free(&im);
    if (form < 0) { // the icon: in the game icons' bank when every colour is one of it, else its own colours
        const uint16_t *game = gMedalsListBgPalette + 16 * ICON_BANK;
        uint8_t map[16];
        int own = 0;
        for (i = 1; i < 16; i++) {
            for (k = 1; k < 16 && (game[k] & 0x7FFF) != pal[i]; k++)
                ;
            map[i] = (uint8_t)k;
        }
        map[0] = 0;
        for (i = 0; i < 16 * 16; i++)
            own |= map[idx[i]] == 16;
        for (i = 0; !own && i < 16 * 16; i++)
            idx[i] = map[idx[i]];
        m->icon_own = own;
        if (own)
            memcpy(m->icon_pal, pal, sizeof(m->icon_pal));
        m->icon = malloc(ICON_BYTES);
        for (t = 0; t < 4; t++)
            tile4(m->icon + t * 32, idx, 16, (t % 2) * 8, (t / 2) * 8);
        return 0;
    }
    m->art[form] = malloc(ART_BYTES);
    for (t = 0; t < 64; t++)
        tile4(m->art[form] + t * 32, idx, 64, (t % 8) * 8, (t / 8) * 8);
    memcpy(m->pal[form], pal, sizeof(pal));
    return 0;
}

// "006_2.png" form 2, "006_icon.png" -1; -2 not a picture's name. *id: the Medal
static int picture_name(const char *name, int *id) {
    char tail[16];
    if (strspn(name, "0123456789") != 3 || name[3] != '_' || sscanf(name, "%3d_%15s", id, tail) != 2)
        return -2;
    if (!strcmp(tail, "icon.png"))
        return -1;
    if (strlen(tail) == 5 && tail[0] >= '0' && tail[0] <= '4' && !strcmp(tail + 1, ".png"))
        return tail[0] - '0';
    return -2;
}

// "001.json": the Medal 0-593 (three digits; 030 on a new one)
static int medal_number(const char *name) {
    int id;
    char tail[8];
    if (strlen(name) != 8 || sscanf(name, "%3d%7s", &id, tail) != 2 || strcmp(tail, ".json") ||
        strspn(name, "0123456789") != 3)
        return -1;
    return id;
}

static int check_forms(struct ModMedals *m, const char *mod_id, char *err, int errlen);

int port_mod_medals_load(const char *mod_dir, const char *mod_id, char *err, int errlen) {
    char path[1200], file[64];
    struct ModMedals *m;
    struct PortDirent *d;
    PortDir *dir;
    port_mod_medals_drop(mod_id);
    snprintf(path, sizeof(path), "%s/medals", mod_dir);
    if (!(dir = port_opendir(path)))
        return 0;
    if (!(m = mod_of(mod_id))) {
        if (sNMods == MAX_MODS) {
            port_closedir(dir);
            return 0;
        }
        m = sMods[sNMods++] = calloc(1, sizeof(struct ModMedals));
        snprintf(m->id, sizeof(m->id), "%s", mod_id);
    }
    while ((d = port_readdir(dir))) {
        int id;
        char *text;
        if (d->d_name[0] == '.' || !strstr(d->d_name, ".json") || strstr(d->d_name, ".png"))
            continue;
        snprintf(file, sizeof(file), "medals/%.40s", d->d_name);
        if ((id = medal_number(d->d_name)) < 0 || id >= PORT_MOD_MEDALS) {
            snprintf(err, errlen, "%s: the name is a Medal, 000 to %03d (\"001.json\": Kabuto; 030 on: new ones)",
                     file, PORT_MOD_MEDALS - 1);
            port_closedir(dir);
            port_mod_medals_drop(mod_id);
            return -1;
        }
        snprintf(path, sizeof(path), "%s/medals/%s", mod_dir, d->d_name);
        if (!(text = read_file(path))) {
            snprintf(err, errlen, "%s: cannot be read", file);
            port_closedir(dir);
            port_mod_medals_drop(mod_id);
            return -1;
        }
        if (read_medal(file, text, id, &m->m[id], err, errlen)) {
            free(text);
            port_closedir(dir);
            port_mod_medals_drop(mod_id);
            return -1;
        }
        free(text);
        m->count++;
    }
    port_rewinddir(dir); // then the pictures (a Medal may bring pictures and no .json)
    while ((d = port_readdir(dir))) {
        int id, form;
        size_t len = strlen(d->d_name);
        if (d->d_name[0] == '.' || len < 4 || strcmp(d->d_name + len - 4, ".png"))
            continue;
        if ((form = picture_name(d->d_name, &id)) == -2 || id >= PORT_MOD_MEDALS) {
            snprintf(err, errlen, "medals/%.40s: a picture is NNN_F.png (form F 0-4, 64x64) or NNN_icon.png (16x16), "
                     "NNN 000-%03d", d->d_name, PORT_MOD_MEDALS - 1);
            port_closedir(dir);
            port_mod_medals_drop(mod_id);
            return -1;
        }
        if (!m->m[id].used) {
            m->m[id].used = 1, m->m[id].attribute = m->m[id].aim = m->m[id].compat = m->m[id].like = -1;
            m->count++;
        }
        if (read_picture(mod_dir, d->d_name, form, &m->m[id], err, errlen)) {
            port_closedir(dir);
            port_mod_medals_drop(mod_id);
            return -1;
        }
    }
    port_closedir(dir);
    return check_forms(m, mod_id, err, errlen);
}

// every form a Medal reaches has a picture (the game's or the mod's)
static int check_forms(struct ModMedals *m, const char *mod_id, char *err, int errlen) {
    int id;
    for (id = 0; id < PORT_MOD_MEDALS; id++) {
        const struct Medal *md = &m->m[id];
        int base = id < PORT_GAME_MEDALS ? id : md->like; // whose pictures it falls back on (-1: none)
        const uint8_t *rec;
        int f;
        if (!md->used)
            continue;
        if (id >= PORT_GAME_MEDALS && !md->names[0]) {
            snprintf(err, errlen, "medals/%03d: a new Medal needs medals/%03d.json (its name and data)", id, id);
            port_mod_medals_drop(mod_id);
            return -1;
        }
        if (base < 0 && (!md->art[0] || !md->icon)) {
            snprintf(err, errlen, "medals/%03d: a new Medal without \"like\" needs medals/%03d_0.png and "
                     "medals/%03d_icon.png", id, id, id);
            port_mod_medals_drop(mod_id);
            return -1;
        }
        for (f = 0; f < md->n_evolve; f++) { // a rule goes to a game Medal or to one of the mod's
            int to = md->evolve[f][0];
            if (to >= PORT_GAME_MEDALS && !m->m[to].names[0]) {
                snprintf(err, errlen, "medals/%03d: evolve %d goes to Medal %03d, which the mod does not have (give "
                         "medals/%03d.json)", id, f + 1, to, to);
                port_mod_medals_drop(mod_id);
                return -1;
            }
        }
        rec = base >= 0 ? game_record(base) : NULL;
        for (f = 0; f < 4; f++) {
            int level = md->has_forms ? md->forms[f] : (rec[3 + f] == 0xFF ? 0 : rec[3 + f]);
            if (level && !md->art[f + 1] && (base < 0 || !game_has_form(base, f + 1))) {
                snprintf(err, errlen, "medals/%03d: form %d (level %d) has no picture: the game has none, give "
                         "medals/%03d_%d.png", id, f + 1, level, id, f + 1);
                port_mod_medals_drop(mod_id);
                return -1;
            }
        }
    }
    return 0;
}

// Medal id's form f as the applied mod draws it: its own colours, or NULL (the game's shared bank)
const uint16_t *port_mod_medal_pal(int id, int f) {
    if (!sApplied || id < 0 || id >= PORT_MOD_MEDALS || f < 0 || f > 4 || !sApplied->m[id].art[f])
        return NULL;
    return sApplied->m[id].pal[f];
}

void port_sprite_own_pal(uint32_t sprite, const uint16_t *pal); // port_mod_pal.c

// The Medal sprite of a screen (medals_screen.c, medal_level_up.c, link_trade.c), set up: its form's own colours
void port_medal_sprite_pal(uint32_t sprite, int id, int form) {
    port_sprite_own_pal(sprite, port_mod_medal_pal(id, form));
}

// "Le" with literals only (the game's decompressor: a flag byte, 2 bits a token, 3 = 3 bytes, 2 = 1 byte)
static void put_le(uint8_t *le, const uint8_t *d, uint32_t n) {
    uint32_t i = 0, o = 6;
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
}

// mod_id has a medals/NNN.json of Medal id (a new Medal 030 on is only there)
int port_mod_medals_has(const char *mod_id, int id) {
    const struct ModMedals *m = mod_of(mod_id);
    return m && id >= 0 && id < PORT_MOD_MEDALS && m->m[id].used;
}

int port_mod_medals_count(const char *mod_id) {
    const struct ModMedals *m = mod_of(mod_id);
    return m ? m->count : 0;
}

// the applied mod's names over the name slots, in the language shown (after the game text wrote its own there)
void port_mod_medals_lang_sync(void) {
    int i, l = port_mod_lang_shown();
    uint32_t *slot = (uint32_t *)(uintptr_t)gMedalNames;
    for (i = 0; i < PORT_MOD_MEDALS; i++) {
        const struct Medal *m = sApplied ? &sApplied->m[i] : NULL;
        uint8_t *dst = (uint8_t *)(uintptr_t)(NAMES_AT + (uint32_t)i * NAME_BYTES);
        if (!m || !m->used || !m->names[0])
            continue;
        if (i >= PORT_GAME_MEDALS) { // a new Medal: no slot of the game's table (medal_kind_name reads it)
            if (port_mods_encode(m->names[l] ? m->names[l] : m->names[0], dst, NAME_BYTES) < 0)
                port_mods_encode(m->names[0], dst, NAME_BYTES);
            port_medal_set_name((unsigned)i, dst);
            continue;
        }
        if (slot[i] != NAMES_AT + (uint32_t)i * NAME_BYTES) // the game text's value (the language changed): kept
            sNames[i] = slot[i], sNamed[i] = 1;
        if (port_mods_encode(m->names[l] ? m->names[l] : m->names[0], dst, NAME_BYTES) < 0)
            port_mods_encode(m->names[0], dst, NAME_BYTES);
        slot[i] = NAMES_AT + (uint32_t)i * NAME_BYTES;
    }
}

// The Medal a levelled-up Medal becomes in the applied mod's ruleset (its first "evolve" rule that holds), or -1.
// A rule to a Medal the player already has is skipped: the save keeps one Medal of each kind.
int port_medal_evolve(int id, int level, const unsigned char *skill_levels) {
    const struct Medal *md;
    int r;
    if (!sApplied || id < 0 || id >= PORT_MOD_MEDALS)
        return -1;
    md = &sApplied->m[id];
    for (r = 0; r < md->n_evolve; r++) {
        const int *e = md->evolve[r];
        if (level >= e[1] && (e[2] < 0 || skill_levels[e[2]] >= e[3]) && !find_medal_slot_by_id((unsigned)e[0]))
            return e[0];
    }
    return -1;
}

void port_mod_medals_apply(const char *ruleset) {
    struct ModMedals *m = NULL;
    uint8_t *rec = (uint8_t *)(uintptr_t)gMedalRecords, *mf = (uint8_t *)(uintptr_t)gMedalMedaforceIds;
    uint32_t *slot = (uint32_t *)(uintptr_t)gMedalNames;
    int i, k;
    if (sApplied) { // the image's values back
        own_clear();
        memcpy(rec, sRecords, sizeof(sRecords));
        memcpy(mf, sForces, sizeof(sForces));
        for (i = 0; i < PORT_GAME_MEDALS; i++)
            if (sNamed[i])
                slot[i] = sNames[i], sNamed[i] = 0;
        for (i = PORT_GAME_MEDALS; i < PORT_MOD_MEDALS; i++)
            port_medal_set_name((unsigned)i, NULL);
        memcpy((void *)(uintptr_t)gMedalSpriteGfx, sGfx, sizeof(sGfx));
        memcpy((void *)(uintptr_t)gMedalIconTiles, sIcons, sizeof(sIcons));
        sApplied = NULL;
    }
    if (ruleset && !strncmp(ruleset, "mod:", 4) && port_ruleset_mod(ruleset)) {
        char id[64];
        const char *c = strchr(ruleset + 4, ':');
        int n = c ? (int)(c - ruleset - 4) : (int)strlen(ruleset + 4);
        snprintf(id, sizeof(id), "%.*s", n < 63 ? n : 63, ruleset + 4);
        m = mod_of(id);
    }
    if (!m || !m->count)
        return;
    memcpy(sRecords, rec, sizeof(sRecords));
    memcpy(sForces, mf, sizeof(sForces));
    memcpy(sGfx, (const void *)gMedalSpriteGfx, sizeof(sGfx));
    memcpy(sIcons, gMedalIconTiles, sizeof(sIcons));
    for (i = 0; i < PORT_MOD_MEDALS; i++) {
        struct Medal *md = &m->m[i];
        uint8_t *r = rec + 16 * i;
        if (!md->used)
            continue;
        if (i >= PORT_GAME_MEDALS) { // a new Medal starts from its "like" (else nothing: its file has every field)
            const unsigned char *PTR32 *gfx = (const unsigned char *PTR32 *)(uintptr_t)gMedalSpriteGfx;
            memset(r, 0, 16);
            memset(mf + 3 * i, 0, 3);
            if (md->like >= 0) { // the game's Medal (sRecords ...: as before this mod's files went over them)
                memcpy(r, sRecords[md->like], 16);
                memcpy(mf + 3 * i, sForces[md->like], 3);
                for (k = 0; k < 5; k++)
                    gfx[i * 5 + k] = sGfx[md->like][k];
                memcpy((uint8_t *)(uintptr_t)gMedalIconTiles + i * ICON_BYTES, sIcons[md->like], ICON_BYTES);
            } else
                for (k = 0; k < 5; k++) // a form with no picture: the game's "none" (Medal 29's last)
                    gfx[i * 5 + k] = sGfx[PORT_GAME_MEDALS - 1][4];
            r[0] = (uint8_t)i;
        }
        if (md->attribute >= 0)
            r[1] = (uint8_t)md->attribute;
        if (md->aim >= 0)
            r[2] = (uint8_t)md->aim;
        if (md->compat >= 0)
            r[7] = (uint8_t)md->compat;
        for (k = 0; md->has_forms && k < 4; k++)
            r[3 + k] = md->forms[k] ? (uint8_t)md->forms[k] : 0xFF;
        for (k = 0; md->has_skills && k < 8; k++)
            r[8 + k] = (uint8_t)md->skills[k];
        for (k = 0; md->has_medaforce && k < 3; k++)
            mf[3 * i + k] = (uint8_t)md->medaforce[k];
        for (k = 0; k < 5; k++)
            if (md->art[k] && i >= PORT_GAME_MEDALS) { // packed apart: the region's slots are the game 30's
                if (!md->le[k] && (md->le[k] = malloc(ART_SLOT)))
                    put_le(md->le[k], md->art[k], ART_BYTES);
                ((const unsigned char *PTR32 *)(uintptr_t)gMedalSpriteGfx)[i * 5 + k] = md->le[k];
            } else if (md->art[k]) {
                uint32_t at = ART_AT + (uint32_t)(i * 5 + k) * ART_SLOT;
                put_le((uint8_t *)(uintptr_t)at, md->art[k], ART_BYTES);
                ((const unsigned char *PTR32 *)(uintptr_t)gMedalSpriteGfx)[i * 5 + k] = (const unsigned char *)(uintptr_t)at;
            }
        if (md->icon) {
            memcpy((uint8_t *)(uintptr_t)gMedalIconTiles + i * ICON_BYTES, md->icon, ICON_BYTES);
            if (md->icon_own)
                own_add(i, md->icon_pal);
        }
    }
    sApplied = m;
    port_mod_medals_lang_sync();
    fprintf(stderr, "port: medals %s: %d\n", ruleset, m->count);
}
