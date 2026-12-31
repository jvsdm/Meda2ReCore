// Mods: read and check mods/<id>/ (manifest.json, bots/<key>.json). The format is docs/MODS.md; the error messages
// below are quoted there, keep them in step.
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "port_os.h"
#include "port_game.h"
#include "port_mod_text.h"
#include "port_game_text.h"
#include "port_mod_events.h"
#include "port_mod_maps.h"
#include "port_music.h"
#include "port_mod_battles.h"
#include "port_mod_shops.h"
#include "port_mod_medals.h"
#include "port_mod_seq.h"
#include "port_mods.h"
#include "port_packs.h"
#include "port_rulesets.h"
#include "port_text.h"
#include "third_party/cJSON.h"

struct PortMod *gPortMods;
int gPortModCount;

void port_code_utf8(const uint8_t *codes, int n, char *out, int outn); // port_text.c
const char *port_ui_lang_code(void);                                  // port_text.c
int port_ui_lang_find(const char *code);                              // port_text.c
extern const uint32_t gPortKanaUnicode[256];                          // kana_font.c: the kana page's letters

// The languages of the mods' names: any code ("fr", "pt-PT", "zh-Hant"), kept even when the game has not that language.
static char sLangs[PORT_MOD_LANGS][12] = {"en-US", "pt-BR", "es", "ja"};
static int sLangCount = 4;

int port_mod_lang(const char *code) {
    int l, i, n = (int)strlen(code), part = 0;
    for (l = 0; l < sLangCount; l++)
        if (!strcasecmp(code, sLangs[l]))
            return l;
    // 2-3 letters, then parts of 2-8 letters or digits after '-'
    if (n < 2 || n >= (int)sizeof(sLangs[0]) || sLangCount == PORT_MOD_LANGS)
        return -1;
    for (i = 0, l = 0; i <= n; i++) {
        if (i == n || code[i] == '-') {
            if (l < 2 || l > (part ? 8 : 3))
                return -1;
            part++, l = 0;
        } else if (isalpha((unsigned char)code[i]) || (part && isdigit((unsigned char)code[i])))
            l++;
        else
            return -1;
    }
    strcpy(sLangs[sLangCount], code);
    return sLangCount++;
}

const char *port_mod_lang_code(int l) {
    return sLangs[l];
}

int port_mod_lang_shown(void) {
    const char *code = port_ui_lang_code();
    int l;
    for (l = 0; code && l < sLangCount; l++)
        if (!strcasecmp(code, sLangs[l]))
            return l;
    return 0;
}

// The game has the language (the Language menu): its names must be in the font. Another's are only kept.
static int lang_in_game(int l) {
    return !l || port_ui_lang_find(sLangs[l]) >= 0;
}

static const char *const kSlots[4] = {"head", "right_arm", "left_arm", "legs"};
static const char *const kNameKeys[PORT_MOD_NAMES] = {"bot", "head", "right_arm", "left_arm", "legs"};

// A part record's fields (the names of ../Medabots/data/bots/*.json "stats") and their ranges. The byte layout is
// ../Medabots/docs/EXPANSAO_MEDABOTS.md section 2.3; the ranges are the game's tables (30 Medals, 60 skills, 8
// specialities, leg types 100-106) and one byte for the rest; armor 0 would be a broken part.
// The techniques a part or Drive may have: the game's 0-59 and the Medarot 3 actions 60-70 (EXP_M3_ACTIONS).
#define PORT_TECHNIQUE_MAX 70

struct Field {
    const char *name;
    int byte, lo, hi;
};
static const struct Field kArmFields[] = {
    {"medal_compat", 0, 0, 29}, {"technique", 1, 0, PORT_TECHNIQUE_MAX}, {"speciality", 2, 0, 7}, {"female", 3, 0, 1},
    {"armor", 4, 1, 255},       {"success", 5, 0, 255},  {"power", 6, 0, 255},    {"chain_reaction", 7, 0, 1},
    {"uses_or_charge", 8, 0, 255}, {"radiation", 9, 0, 255}, {"u10", 10, 0, 255}, {"buy_price", 11, 0, 255},
    {"u12", 12, 0, 255},        {"u13", 13, 0, 255},     {"u14", 14, 0, 255},     {"u15", 15, 0, 255},
};
static const struct Field kLegFields[] = {
    {"medal_compat", 0, 0, 29}, {"leg_type", 1, 100, 106}, {"speciality", 2, 0, 0}, {"female", 3, 0, 1},
    {"armor", 4, 1, 255},       {"propulsion", 5, 0, 255}, {"evasion", 6, 0, 255},  {"defense", 7, 0, 255},
    {"proximity", 8, 0, 255},   {"remoteness", 9, 0, 255}, {"u10", 10, 0, 255},     {"buy_price", 11, 0, 255},
    {"u12", 12, 0, 255},        {"u13", 13, 0, 255},       {"u14", 14, 0, 255},     {"u15", 15, 0, 255},
};

static int fail(struct PortMod *m, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static int fail(struct PortMod *m, const char *fmt, ...) {
    va_list ap;
    if (!m->error) { // the first error is the one shown
        va_start(ap, fmt);
        vsnprintf(m->message, sizeof(m->message), fmt, ap);
        va_end(ap);
        m->error = 1;
    }
    return 1;
}

static char *read_text(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    char *s;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > (1 << 22)) { // not a file to read whole (a mod's JSON is a few KB)
        fclose(f);
        return NULL;
    }
    s = malloc(n + 1);
    if (s) {
        n = (long)fread(s, 1, n, f);
        s[n] = 0;
    }
    fclose(f);
    return s;
}

// Parses path; on a syntax error, the 1-based line of it into *line.
static cJSON *read_json(const char *path, int *line, int *missing) {
    char *s = read_text(path);
    cJSON *j;
    const char *end = NULL;
    *line = 0;
    *missing = !s;
    if (!s)
        return NULL;
    j = cJSON_ParseWithOpts(s + (strncmp(s, "\xEF\xBB\xBF", 3) ? 0 : 3), &end, 1); // a UTF-8 BOM is skipped
    if (!j) {
        const char *p;
        *line = 1;
        for (p = s; end && p < end && *p; p++)
            *line += *p == '\n';
    }
    free(s);
    return j;
}

static const char *str(const cJSON *o, const char *key) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring[0] ? v->valuestring : NULL;
}

static int valid_id(const char *s) {
    if (!*s)
        return 0;
    for (; *s; s++)
        if (!(islower((unsigned char)*s) || isdigit((unsigned char)*s) || *s == '_'))
            return 0;
    return 1;
}

// The game's bot with this name (the image's names, any case) or number; -1 none.
static int find_base(const cJSON *v) {
    int i;
    if (cJSON_IsNumber(v))
        return v->valueint >= 0 && v->valueint < NUM_GAME_MEDABOTS && v->valuedouble == v->valueint ? v->valueint
                                                                                                    : -1;
    if (!cJSON_IsString(v))
        return -1;
    for (i = 0; i < NUM_GAME_MEDABOTS; i++) {
        char name[64];
        port_code_utf8((const uint8_t *)(uintptr_t)port_game_text_image_slot(&gMedabotNames[i]), 32, name, sizeof(name));
        if (name[0] && !strcasecmp(name, v->valuestring))
            return i;
    }
    return -1;
}

static int read_colour(const char *s, uint16_t *out) {
    unsigned r, g, b;
    if (!s || strlen(s) != 7 || sscanf(s, "#%2x%2x%2x", &r, &g, &b) != 3)
        return 0;
    *out = (uint16_t)((r >> 3) | (g >> 3) << 5 | (b >> 3) << 10);
    return 1;
}

static char *str_dup(const char *s) {
    char *d = malloc(strlen(s) + 1);
    if (d)
        strcpy(d, s);
    return d;
}

// ---------------------------------------------------------------- names in the game's text codes
// Every language's text uses the same 128 codes (tools/native/ui_text.py MSG_CHARS, the table
// ../Medabots/tools/text_build.py encodes the translations with; accents of pt-BR and es included): gPortMsgUnicode
// is code -> Unicode (port_text.h: the language shown; the three build_native/ui_text_<lang>.c tables are equal), the
// encoder goes back.
static char sBadChar[8];                     // the last character port_mods_encode could not write (UTF-8)

// One UTF-8 character at *s (advanced); 0 at the end, 0xFFFD for a broken byte.
static uint32_t utf8_next(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t c = *p;
    int n = c < 0x80 ? 0 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
    if (!c)
        return 0;
    if (n < 0) {
        *s += 1;
        return 0xFFFD;
    }
    c &= n ? 0x3F >> n : 0x7F;
    for (p++; n > 0; n--, p++) {
        if ((*p & 0xC0) != 0x80)
            break;
        c = c << 6 | (*p & 0x3F);
    }
    *s = (const char *)p;
    return c;
}

static int utf8_len(const char *s) {
    int n = 0;
    while (utf8_next(&s))
        n++;
    return n;
}

int port_mods_encode(const char *utf8, uint8_t *out, int max) {
    const char *s = utf8, *at;
    uint32_t c;
    int n = 0, code, kana = 0, page;
    sBadChar[0] = 0;
    while (at = s, (c = utf8_next(&s)) != 0) {
        for (code = 0; code < 128 && gPortMsgUnicode[code] != c; code++)
            ;
        page = code == 128;
        if (page) { // the Medarot 2 Core's letters, between 0xF6 (port_mod_text.c)
            for (code = 0; code < 256 && gPortKanaUnicode[code] != c; code++)
                ;
            if (code == 256) {
                snprintf(sBadChar, sizeof(sBadChar), "%.*s", (int)(s - at), at);
                return -1;
            }
        }
        if (n + (page != kana) + 1 + page + 1 > max) // the letter, the page's marks and the end
            return -1;
        if (page != kana)
            out[n++] = 0xF6, kana = page;
        out[n++] = (uint8_t)code;
    }
    if (kana)
        out[n++] = 0xF6;
    if (n + 1 > max)
        return -1;
    out[n++] = 0xFE;
    return n;
}

static int read_int(struct PortMod *m, const char *file, const cJSON *o, const char *key, const char *what, int lo,
                    int hi, int *out, int required) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!v)
        return required ? fail(m, "%s: %s missing", file, what) : 0;
    if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint || v->valueint < lo || v->valueint > hi) {
        if (cJSON_IsNumber(v))
            return fail(m, "%s: %s %g out of range %d-%d", file, what, v->valuedouble, lo, hi);
        return fail(m, "%s: %s is not a number", file, what);
    }
    *out = v->valueint;
    return 0;
}

// The game's Medachange forms: the highest form a bot of the image has (gNaviMedachange)
static int form_count(void) {
    int i, n = 0;
    for (i = 0; i < NUM_MEDABOTS; i++)
        if (gNaviMedachange[i] > n)
            n = gNaviMedachange[i];
    return n;
}

// "medachange": {"form": 1-53, "legs": {...}, "drives": {"a": {...}, "b": ..., "c": ...}} (docs/MODS.md)
static int read_medachange(struct PortMod *m, const char *file, const cJSON *mc, struct PortModBot *b) {
    static const char *const kLegs[6] = {"leg_type", "propulsion", "evasion", "defense", "proximity", "remoteness"};
    static const char *const kDrive[11] = {"technique", "type", "success", "power", "effect", "anim", "emit", "",
                                           "chain", "class", "amount"};
    static const char *const kDrives[3] = {"a", "b", "c"};
    const cJSON *legs, *drives, *v;
    char what[64];
    int k, i, val, forms = form_count();
    if (!cJSON_IsObject(mc))
        return fail(m, "%s: medachange must be an object", file);
    if (read_int(m, file, mc, "form", "medachange.form", 1, forms ? forms : 1, &b->form, 1))
        return 1;
    memcpy(b->form_legs, &gNaviFormLegs[(b->form - 1) * 6], 6);
    for (k = 0; k < 3; k++)
        memcpy(b->drives[k], &gNaviDrives[((b->form - 1) * 3 + k) * NAVI_DRIVE_SIZE], 11);
    if (b->form <= PORT_FORM_COUNT)
        memcpy(b->drive_mf, gPortDriveMf[b->form - 1], 3);
    legs = cJSON_GetObjectItemCaseSensitive(mc, "legs");
    if (legs && !cJSON_IsObject(legs))
        return fail(m, "%s: medachange.legs must be an object", file);
    for (v = legs ? legs->child : NULL; v; v = v->next) {
        for (i = 0; i < 6 && strcmp(kLegs[i], v->string); i++)
            ;
        snprintf(what, sizeof(what), "medachange.legs.%s", v->string);
        if (i == 6)
            return fail(m, "%s: %s is not a field of the form's legs", file, what);
        if (read_int(m, file, legs, v->string, what, i ? 0 : 100, i ? 255 : 106, &val, 1))
            return 1;
        b->form_legs[i] = (uint8_t)val;
    }
    drives = cJSON_GetObjectItemCaseSensitive(mc, "drives");
    if (drives && !cJSON_IsObject(drives))
        return fail(m, "%s: medachange.drives must be an object", file);
    for (v = drives ? drives->child : NULL; v; v = v->next) {
        const cJSON *f;
        for (k = 0; k < 3 && strcmp(kDrives[k], v->string); k++)
            ;
        if (k == 3)
            return fail(m, "%s: medachange.drives.%s: the Drives are a, b and c", file, v->string);
        if (!cJSON_IsObject(v))
            return fail(m, "%s: medachange.drives.%s must be an object", file, v->string);
        for (f = v->child; f; f = f->next) {
            for (i = 0; i < 11 && strcmp(kDrive[i], f->string); i++)
                ;
            snprintf(what, sizeof(what), "medachange.drives.%s.%s", v->string, f->string);
            if (!strcmp(f->string, "mf")) { // the Medaforce it costs under "medachange": "drive"
                if (read_int(m, file, v, "mf", what, 0, 80, &val, 1))
                    return 1;
                b->drive_mf[k] = (uint8_t)val;
                continue;
            }
            if (i == 11 || !kDrive[i][0])
                return fail(m, "%s: %s is not a field of a Drive", file, what);
            if (i == 6) { // emit: [dx, dy], -128..127 each
                const cJSON *dx = cJSON_GetArrayItem(f, 0), *dy = cJSON_GetArrayItem(f, 1);
                if (!cJSON_IsArray(f) || cJSON_GetArraySize(f) != 2 || !cJSON_IsNumber(dx) || !cJSON_IsNumber(dy) ||
                    dx->valueint < -128 || dx->valueint > 127 || dy->valueint < -128 || dy->valueint > 127)
                    return fail(m, "%s: %s must be [dx, dy], -128 to 127", file, what);
                b->drives[k][6] = (uint8_t)dx->valueint;
                b->drives[k][7] = (uint8_t)dy->valueint;
                continue;
            }
            if (i == 5 && cJSON_IsString(f)) { // anim: a move of the mod's anim/seq, by name
                if (strlen(f->valuestring) >= sizeof(b->drive_anim_name[k]))
                    return fail(m, "%s: %s: no anim/seq name is that long", file, what);
                snprintf(b->drive_anim_name[k], sizeof(b->drive_anim_name[k]), "%s", f->valuestring);
                continue;
            }
            if (read_int(m, file, v, f->string, what, 0, i ? 255 : PORT_TECHNIQUE_MAX, &val, 1))
                return 1;
            b->drives[k][i] = (uint8_t)val;
        }
    }
    return 0;
}

static int read_bot(struct PortMod *m, const char *file, const cJSON *j, struct PortModBot *b) {
    const cJSON *names, *parts, *v;
    int k, l, i;
    b->slot = -1;
    b->base = find_base(cJSON_GetObjectItemCaseSensitive(j, "base"));
    if (b->base < 0) {
        v = cJSON_GetObjectItemCaseSensitive(j, "base");
        if (!v)
            return fail(m, "%s: base missing", file);
        if (cJSON_IsString(v))
            return fail(m, "%s: base \"%s\" is not a bot of the game", file, v->valuestring);
        return fail(m, "%s: base \"%g\" is not a bot of the game", file, cJSON_IsNumber(v) ? v->valuedouble : -1.0);
    }
    for (k = 0; k < 4; k++) // the base's records, then the file's fields over them
        memcpy(b->stats[k], &gMedapartData[b->base * 64 + k * 16], 16);
    parts = cJSON_GetObjectItemCaseSensitive(j, "parts");
    if (parts && !cJSON_IsObject(parts))
        return fail(m, "%s: parts must be an object", file);
    for (k = 0; k < 4 && parts; k++) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(parts, kSlots[k]), *st;
        const struct Field *fs = k == 3 ? kLegFields : kArmFields;
        if (!p)
            continue;
        if (!cJSON_IsObject(p))
            return fail(m, "%s: parts.%s must be an object", file, kSlots[k]);
        st = cJSON_GetObjectItemCaseSensitive(p, "anim");
        if (st && k == 3)
            return fail(m, "%s: legs.anim: the legs play no move", file);
        if (cJSON_IsString(st)) { // a move of the mod's anim/seq, by name (resolved in mod_maps)
            if (strlen(st->valuestring) >= sizeof(b->anim_name[k]))
                return fail(m, "%s: %s.anim: no anim/seq name is that long", file, kSlots[k]);
            snprintf(b->anim_name[k], sizeof(b->anim_name[k]), "%s", st->valuestring);
        } else if (st) { // a game move by number
            char what[64];
            int val;
            snprintf(what, sizeof(what), "%s.anim", kSlots[k]);
            if (read_int(m, file, p, "anim", what, 0, PORT_GAME_MOVES - 1, &val, 1))
                return 1;
            b->anim_set[k] = 1, b->anim[k] = (uint8_t)val;
        }
        st = cJSON_GetObjectItemCaseSensitive(p, "stats");
        if (st && !cJSON_IsObject(st))
            return fail(m, "%s: %s.stats must be an object", file, kSlots[k]);
        for (v = st ? st->child : NULL; v; v = v->next) {
            char what[64];
            int val;
            for (i = 0; i < 16 && strcmp(fs[i].name, v->string); i++)
                ;
            snprintf(what, sizeof(what), "%s.%s", kSlots[k], v->string);
            if (i == 16)
                return fail(m, "%s: %s is not a field of a %s", file, what, k == 3 ? "leg part" : "part");
            if (read_int(m, file, st, v->string, what, fs[i].lo, fs[i].hi, &val, 1))
                return 1;
            b->stats[k][fs[i].byte] = (uint8_t)val;
        }
    }
    names = cJSON_GetObjectItemCaseSensitive(j, "names");
    if (names && !cJSON_IsObject(names))
        return fail(m, "%s: names must be an object", file);
    if (!cJSON_GetObjectItemCaseSensitive(names, "en-US"))
        return fail(m, "%s: names.en-US missing", file);
    for (v = names->child; v; v = v->next) {
        const cJSON *ln = v;
        if ((l = port_mod_lang(v->string)) < 0)
            return fail(m, "%s: names.%s is not a language code (en-US, ja, fr...)", file, v->string);
        if (!cJSON_IsObject(ln))
            return fail(m, "%s: names.%s must be an object", file, v->string);
        for (i = 0; i < PORT_MOD_NAMES; i++) {
            const char *s = str(ln, kNameKeys[i]);
            uint8_t enc[PORT_MOD_NAME_ENC];
            if (!s && !l)
                return fail(m, "%s: names.en-US.%s missing", file, kNameKeys[i]);
            if (!s)
                continue;
            free(b->names[l][i]);
            b->names[l][i] = str_dup(s);
            if (utf8_len(s) > PORT_MOD_NAME_MAX)
                return fail(m, "%s: names.%s.%s is longer than %d characters", file, v->string, kNameKeys[i],
                            PORT_MOD_NAME_MAX);
            if (lang_in_game(l) && port_mods_encode(s, enc, sizeof(enc)) < 0)
                return sBadChar[0]
                           ? fail(m, "%s: \"%s\" is not in the %s font", file, sBadChar, v->string)
                           : fail(m, "%s: names.%s.%s is too long: Japanese letters take 2 more, so at most 12 of them",
                                  file, v->string, kNameKeys[i]);
        }
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "palette");
    if (v) {
        if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != 16)
            return fail(m, "%s: palette must be 16 colours \"#RRGGBB\"", file);
        for (i = 0; i < 16; i++)
            if (!read_colour(cJSON_GetStringValue(cJSON_GetArrayItem(v, i)), &b->palette[i]))
                return fail(m, "%s: palette colour %d is not \"#RRGGBB\"", file, i);
        b->has_palette = 1;
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "medachange");
    if (v && read_medachange(m, file, v, b))
        return 1;
    {
        char aerr[220];
        v = cJSON_GetObjectItemCaseSensitive(j, "rig");
        if (v ? port_mod_rig_read(m->dir, v, b, aerr, sizeof(aerr)) : port_mod_art_read(m->dir, b, aerr, sizeof(aerr)))
            return fail(m, "%s", aerr);
        if (v && cJSON_GetObjectItemCaseSensitive(j, "pivots"))
            return fail(m, "%s: pivots: a bot with a rig has its pivots there", file);
        v = cJSON_GetObjectItemCaseSensitive(j, "pivots");
        if (v && port_mod_pivots_read(v, b, aerr, sizeof(aerr)))
            return fail(m, "%s: %s", file, aerr);
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "shop");
    if (v) {
        const cJSON *e;
        if (!cJSON_IsArray(v))
            return fail(m, "%s: shop must be a list of shop numbers", file);
        cJSON_ArrayForEach(e, v) {
            if (b->shop_count == PORT_MOD_MAX_SHOPS)
                return fail(m, "%s: shop has more than %d entries", file, PORT_MOD_MAX_SHOPS);
            if (cJSON_IsNumber(e) && e->valuedouble != e->valueint)
                return fail(m, "%s: shop %g is not a whole number", file, e->valuedouble);
            if (!cJSON_IsNumber(e) || e->valueint < 0 || e->valueint >= PORT_MOD_MAX_SHOPS)
                return fail(m, "%s: shop %g out of range 0-%d", file, cJSON_IsNumber(e) ? e->valuedouble : -1.0,
                            PORT_MOD_MAX_SHOPS - 1);
            b->shops[b->shop_count++] = e->valueint;
        }
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "encounters");
    if (v) {
        const cJSON *e;
        if (!cJSON_IsArray(v))
            return fail(m, "%s: encounters must be a list", file);
        cJSON_ArrayForEach(e, v) {
            struct PortModEncounter *en = &b->enc[b->enc_count];
            if (b->enc_count == PORT_MOD_MAX_ENC)
                return fail(m, "%s: encounters has more than %d entries", file, PORT_MOD_MAX_ENC);
            if (!cJSON_IsObject(e))
                return fail(m, "%s: each encounter must be an object", file);
            en->from_phase = 0, en->chance = 100, en->level = 0;
            if (read_int(m, file, e, "area", "encounters.area", 0, PORT_MOD_AREAS - 1, &en->area, 1) ||
                read_int(m, file, e, "from_phase", "encounters.from_phase", 0, 255, &en->from_phase, 0) ||
                read_int(m, file, e, "chance", "encounters.chance", 1, 100, &en->chance, 0) ||
                read_int(m, file, e, "level", "encounters.level", 0, 99, &en->level, 0))
                return 1;
            b->enc_count++;
        }
    }
    return 0;
}

// "Big Bot" / "big-bot" -> "big_bot"; 0 if it has other characters.
static int make_key(const char *stem, char *out, size_t n) {
    size_t i;
    for (i = 0; stem[i] && i + 1 < n; i++) {
        char c = (char)tolower((unsigned char)stem[i]);
        if (c == '-' || c == ' ')
            c = '_';
        if (!(islower((unsigned char)c) || isdigit((unsigned char)c) || c == '_'))
            return 0;
        out[i] = c;
    }
    out[i] = 0;
    return i > 0 && !stem[i];
}

static int by_name(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// A text in each language: a string (every language) or {"en-US": ..., "ja": ..., any code} (en-US required).
static int read_langs(struct PortMod *m, const char *what, const cJSON *v, char *out[PORT_MOD_LANGS], int max_chars,
                      int game_font) {
    const cJSON *c = cJSON_IsString(v) ? v : v ? v->child : NULL;
    int l, text = cJSON_IsString(v);
    if (!text && !str(v, "en-US"))
        return fail(m, "manifest.json: %s: en-US missing", what);
    for (; c; c = text ? NULL : c->next) {
        const char *t = cJSON_GetStringValue(c), *lang = text ? "en-US" : c->string;
        uint8_t code[64];
        if ((l = port_mod_lang(lang)) < 0)
            return fail(m, "manifest.json: %s: %s is not a language code (en-US, ja, fr...)", what, lang);
        if (!t || !*t || utf8_len(t) > max_chars)
            return fail(m, "manifest.json: %s (%s): 1 to %d characters", what, lang, max_chars);
        if (game_font && lang_in_game(l) && port_mods_encode(t, code, (int)sizeof(code)) < 0)
            return fail(m, "manifest.json: %s (%s): \"%s\" is not in the game's font", what, lang, sBadChar);
        free(out[l]);
        out[l] = str_dup(t);
    }
    return 0;
}

static int int_in(struct PortMod *m, const char *rs, const cJSON *o, const char *what, int lo, int hi, int *out) {
    if (!cJSON_IsNumber(o))
        return fail(m, "manifest.json: ruleset %s: %s must be a whole number", rs, what);
    if (o->valuedouble < lo || o->valuedouble > hi) // checked before the cast: 1e20 has no int
        return fail(m, "manifest.json: ruleset %s: %s %.0f out of range %d-%d", rs, what, o->valuedouble, lo, hi);
    if (o->valuedouble != (double)(int)o->valuedouble)
        return fail(m, "manifest.json: ruleset %s: %s must be a whole number", rs, what);
    *out = o->valueint;
    return 0;
}

// A game string (game codes, 0xFE/0xFF ends it) equal to `name` encoded as written or in upper case
static int game_name_is(const uint8_t *game, const char *name) {
    uint8_t enc[64];
    char up[64], err[80];
    int pass, n, i;
    if (!game)
        return 0;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; name[i] && i < 63; i++)
            up[i] = pass ? (char)toupper((unsigned char)name[i]) : name[i];
        up[i] = 0;
        n = port_text_encode(up, enc, sizeof(enc), err, sizeof(err));
        if (n < 2)
            continue;
        n -= 2;
        for (i = 0; i < n && game[i] < 0xFE && game[i] == enc[i]; i++)
            ;
        if (i == n && (game[n] == 0xFE || game[n] == 0xFF))
            return 1;
    }
    return 0;
}

// A bot: its id (a number), a key of the Expanded's plan ("binario/metalbeetle"), or its name as the game writes it
static int resolve_bot(const cJSON *v) {
    int i;
    if (cJSON_IsNumber(v))
        return v->valuedouble >= 0 && v->valuedouble < MEDAPART_COUNT && v->valuedouble == (int)v->valuedouble
                   ? v->valueint : -1;
    if (!cJSON_IsString(v))
        return -1;
    if (strchr(v->valuestring, '/')) {
        for (i = 0; i < gPortPlanAllCount; i++)
            if (!strcmp(gPortPlanAllKeys[i], v->valuestring))
                return gPortPlanAll[i].bot;
        return -1;
    }
    for (i = 0; i < MEDAPART_COUNT; i++)
        if (game_name_is((const uint8_t *)(uintptr_t)port_game_text_image_slot(&gMedabotNames[i]), v->valuestring))
            return i;
    return -1;
}

static int resolve_medal(const cJSON *v) {
    int i;
    if (cJSON_IsNumber(v)) // 030 on: a mod's new Medal (medals/030.json ...), by number only
        return v->valuedouble >= 0 && v->valuedouble < PORT_MOD_MEDALS && v->valuedouble == (int)v->valuedouble
                   ? v->valueint
                   : -1;
    if (!cJSON_IsString(v))
        return -1;
    for (i = 0; i < 30; i++)
        if (game_name_is((const uint8_t *)(uintptr_t)port_game_text_image_slot(&gMedalNames[i]), v->valuestring))
            return i;
    return -1;
}

int port_mods_resolve_bot(const struct cJSON *v) {
    return resolve_bot(v);
}

int port_mods_resolve_medal(const struct cJSON *v) {
    return resolve_medal(v);
}

static const char *ref_text(const cJSON *v, char *buf, size_t cap) {
    if (cJSON_IsString(v))
        snprintf(buf, cap, "\"%s\"", v->valuestring);
    else if (cJSON_IsNumber(v))
        snprintf(buf, cap, "%g", v->valuedouble);
    else
        snprintf(buf, cap, "(not a name or a number)");
    return buf;
}

static const char *const kPartKeys[4] = {"head", "right_arm", "left_arm", "legs"};

static int read_team(struct PortMod *m, const char *rs, const cJSON *j, struct PortModStart *st) {
    const cJSON *e;
    char buf[80];
    if (!cJSON_IsArray(j) || !cJSON_GetArraySize(j))
        return fail(m, "manifest.json: ruleset %s: start.team must be a list of Medabots", rs);
    if (st->nteam + cJSON_GetArraySize(j) > PORT_START_TEAM) // a "team" key twice adds up
        return fail(m, "manifest.json: ruleset %s: start.team: at most %d", rs, PORT_START_TEAM);
    cJSON_ArrayForEach(e, j) {
        struct PortModStartBot *b = &st->team[st->nteam];
        const cJSON *whole = cJSON_GetObjectItemCaseSensitive(e, "bot"), *med = cJSON_GetObjectItemCaseSensitive(e, "medal");
        int k, n = st->nteam, id = -1;
        if (!cJSON_IsObject(e))
            return fail(m, "manifest.json: ruleset %s: start.team[%d] must be an object", rs, n);
        b->mod_bot[0] = 0;
        if (whole && (id = resolve_bot(whole)) < 0 && cJSON_IsString(whole) && !strchr(whole->valuestring, '/') &&
            strlen(whole->valuestring) < sizeof(b->mod_bot)) {
            // a bot of this mod by key: checked once its bots are read, its slot taken at NEW GAME
            snprintf(b->mod_bot, sizeof(b->mod_bot), "%s", whole->valuestring);
            for (k = 0; k < 4; k++)
                b->parts[k] = -1;
        }
        if (whole && id < 0 && !b->mod_bot[0])
            return fail(m, "manifest.json: ruleset %s: start.team[%d].bot: %s is not a bot", rs, n,
                        ref_text(whole, buf, sizeof(buf)));
        for (k = 0; k < 4 && !b->mod_bot[0]; k++) {
            const cJSON *p = cJSON_GetObjectItemCaseSensitive(e, kPartKeys[k]);
            b->parts[k] = id;
            if (p && (b->parts[k] = resolve_bot(p)) < 0)
                return fail(m, "manifest.json: ruleset %s: start.team[%d].%s: %s is not a bot", rs, n, kPartKeys[k],
                            ref_text(p, buf, sizeof(buf)));
            if (b->parts[k] < 0)
                return fail(m, "manifest.json: ruleset %s: start.team[%d]: \"bot\" or all four of head, right_arm, "
                               "left_arm, legs", rs, n);
        }
        for (k = 1; k < 4 && !b->mod_bot[0]; k++)
            if (port_part_female(b->parts[k], k) != port_part_female(b->parts[0], 0))
                return fail(m, "manifest.json: ruleset %s: start.team[%d]: the parts' genders differ", rs, n);
        if (!med)
            return fail(m, "manifest.json: ruleset %s: start.team[%d].medal missing", rs, n);
        if (cJSON_IsNumber(med) && (med->valuedouble < 0 || med->valuedouble > PORT_MOD_MEDALS - 1))
            return fail(m, "manifest.json: ruleset %s: start.team[%d].medal %.0f out of range 0-593", rs, n,
                        med->valuedouble);
        if ((b->medal = resolve_medal(med)) < 0)
            return fail(m, "manifest.json: ruleset %s: start.team[%d].medal: %s is not a Medal", rs, n,
                        ref_text(med, buf, sizeof(buf)));
        for (k = 0; k < n; k++) // the game holds each Medal once: one Medabot each
            if (st->team[k].medal == b->medal)
                return fail(m, "manifest.json: ruleset %s: start.team[%d].medal: Medal %d is on another Medabot",
                            rs, n, b->medal);
        st->nteam++;
    }
    return 0;
}

static int medalia_type(const cJSON *t) { // a type's name or 0-7; -1 neither
    static const char *const kTypes[8] = {"strike", "berserk", "shoot", "aim", "defend", "heal", "support",
                                          "interrupt"};
    int i;
    if (cJSON_IsNumber(t))
        return t->valuedouble >= 0 && t->valuedouble <= 7 && t->valuedouble == (int)t->valuedouble ? (int)t->valuedouble
                                                                                                     : -1;
    for (i = 0; cJSON_IsString(t) && i < 8; i++)
        if (!strcmp(t->valuestring, kTypes[i]))
            return i;
    return -1;
}

// "medalias": [{"type", "level", "medal"}] (Medalia): up to 30; "medal" one of the start's, it goes in a free slot
static int read_start_medalias(struct PortMod *m, const char *rs, const cJSON *j, struct PortModStart *st) {
    const cJSON *e, *f;
    char buf[80];
    if (!cJSON_IsArray(j))
        return fail(m, "manifest.json: ruleset %s: start.medalias must be a list", rs);
    cJSON_ArrayForEach(e, j) {
        int n = st->nmedalias, type, level = -1, medal = -1;
        if (n == 30)
            return fail(m, "manifest.json: ruleset %s: start.medalias: at most 30", rs);
        if (!cJSON_IsObject(e))
            return fail(m, "manifest.json: ruleset %s: start.medalias[%d] must be an object", rs, n);
        cJSON_ArrayForEach(f, e)
            if (strcmp(f->string, "type") && strcmp(f->string, "level") && strcmp(f->string, "medal"))
                return fail(m, "manifest.json: ruleset %s: start.medalias[%d]: \"%s\" is not a key (type, level, medal)",
                            rs, n, f->string);
        type = medalia_type(cJSON_GetObjectItemCaseSensitive(e, "type"));
        if (type < 0)
            return fail(m, "manifest.json: ruleset %s: start.medalias[%d]: \"type\" must be one of strike, berserk, "
                           "shoot, aim, defend, heal, support, interrupt (or 0-7)", rs, n);
        f = cJSON_GetObjectItemCaseSensitive(e, "level");
        if (f && (!cJSON_IsNumber(f) || f->valuedouble < 0 || f->valuedouble > 80 ||
                  f->valuedouble != (int)f->valuedouble))
            return fail(m, "manifest.json: ruleset %s: start.medalias[%d]: \"level\" must be 0-80", rs, n);
        level = f ? (int)f->valuedouble : 0;
        f = cJSON_GetObjectItemCaseSensitive(e, "medal");
        if (f && (medal = resolve_medal(f)) < 0)
            return fail(m, "manifest.json: ruleset %s: start.medalias[%d]: %s is not a Medal", rs, n,
                        ref_text(f, buf, sizeof(buf)));
        st->medalia_type[n] = type;
        st->medalia_level[n] = level;
        st->medalia_medal[n] = medal;
        st->nmedalias++;
    }
    return 0;
}

static int read_start_medals(struct PortMod *m, const char *rs, const cJSON *j, struct PortModStart *st) {
    const cJSON *e;
    char buf[80];
    if (!cJSON_IsArray(j))
        return fail(m, "manifest.json: ruleset %s: start.medals must be a list of Medals", rs);
    cJSON_ArrayForEach(e, j) {
        int id = resolve_medal(e);
        if (id < 0)
            return fail(m, "manifest.json: ruleset %s: start.medals[%d]: %s is not a Medal", rs, st->nmedals,
                        ref_text(e, buf, sizeof(buf)));
        if (st->nmedals == PORT_MOD_MEDALS)
            return fail(m, "manifest.json: ruleset %s: start.medals: at most %d", rs, PORT_MOD_MEDALS);
        st->medals[st->nmedals++] = id;
    }
    return 0;
}

static int read_start_parts(struct PortMod *m, const char *rs, const cJSON *j, struct PortModStart *st) {
    const cJSON *e;
    char buf[80];
    if (!cJSON_IsArray(j))
        return fail(m, "manifest.json: ruleset %s: start.parts must be a list of bots or bot/part", rs);
    cJSON_ArrayForEach(e, j) {
        int n = st->nparts, kind = -1, k, bot;
        char key[64] = "";
        if (n == PORT_START_ITEMS)
            return fail(m, "manifest.json: ruleset %s: start.parts: at most %d", rs, PORT_START_ITEMS);
        bot = resolve_bot(e); // a number, a name, or a whole plan key ("binario/metalbeetle")
        if (bot < 0 && cJSON_IsString(e))
            snprintf(key, sizeof(key), "%s", e->valuestring);
        if (bot < 0 && cJSON_IsString(e) && strrchr(e->valuestring, '/')) { // "<bot>/<part>"
            const char *slash = strrchr(e->valuestring, '/');
            char pre[64];
            cJSON *tmp;
            snprintf(pre, sizeof(pre), "%.*s", (int)(slash - e->valuestring), e->valuestring);
            for (k = 0; pre[k] >= '0' && pre[k] <= '9'; k++)
                ;
            tmp = k && !pre[k] ? cJSON_CreateNumber(atoi(pre)) : cJSON_CreateString(pre); // "42/head"; a name else
            bot = resolve_bot(tmp);
            cJSON_Delete(tmp);
            for (k = 0; k < 4 && strcmp(slash + 1, kPartKeys[k]); k++)
                ;
            if (bot >= 0 && k == 4)
                return fail(m, "manifest.json: ruleset %s: start.parts[%d]: part must be head, right_arm, left_arm or "
                               "legs", rs, n);
            kind = k == 4 ? -1 : k;
            if (kind >= 0)
                snprintf(key, sizeof(key), "%s", pre);
        }
        st->part_mod_bot[n][0] = 0; // a bot of this mod by key: checked once its bots are read (as start.team's)
        if (bot < 0 && key[0] && !strchr(key, '/') && strlen(key) < sizeof(st->part_mod_bot[n]))
            snprintf(st->part_mod_bot[n], sizeof(st->part_mod_bot[n]), "%s", key);
        if (bot < 0 && !st->part_mod_bot[n][0])
            return fail(m, "manifest.json: ruleset %s: start.parts[%d]: %s is not a bot", rs, n,
                        ref_text(e, buf, sizeof(buf)));
        st->part_bot[n] = bot;
        st->part_kind[n] = kind;
        st->nparts++;
    }
    return 0;
}

// "start": {"map": {"area", "x", "y", "dir"}, "name_entry", "player_name", "player_sprite", "scene", "money", "team",
// "medals", "parts"}
static int read_start(struct PortMod *m, const char *rs, const cJSON *j, struct PortModStart *st) {
    static const char *const kDirs[] = {"north", "south", "west", "east"};
    const cJSON *f;
    st->area = st->sheet = st->scene = st->money = -1;
    st->dir = 1;
    if (!j)
        return 0;
    if (!cJSON_IsObject(j))
        return fail(m, "manifest.json: ruleset %s: start must be an object", rs);
    st->on = 1;
    cJSON_ArrayForEach(f, j) {
        const char *k = f->string;
        if (!strcmp(k, "team")) {
            if (read_team(m, rs, f, st))
                return 1;
        } else if (!strcmp(k, "medals")) {
            if (read_start_medals(m, rs, f, st))
                return 1;
        } else if (!strcmp(k, "medalias")) {
            if (read_start_medalias(m, rs, f, st))
                return 1;
        } else if (!strcmp(k, "parts")) {
            if (read_start_parts(m, rs, f, st))
                return 1;
        } else if (!strcmp(k, "map")) {
            const cJSON *d = cJSON_GetObjectItemCaseSensitive(f, "dir");
            int i;
            if (!cJSON_IsObject(f))
                return fail(m, "manifest.json: ruleset %s: start.map must be an object", rs);
            if (int_in(m, rs, cJSON_GetObjectItemCaseSensitive(f, "area"), "start.map.area", 0, PORT_MOD_AREAS - 1, &st->area) ||
                int_in(m, rs, cJSON_GetObjectItemCaseSensitive(f, "x"), "start.map.x", 0, 255, &st->x) ||
                int_in(m, rs, cJSON_GetObjectItemCaseSensitive(f, "y"), "start.map.y", 0, 255, &st->y))
                return 1;
            if (d) {
                for (i = 0; i < 4 && !(cJSON_IsString(d) && !strcmp(d->valuestring, kDirs[i])); i++)
                    ;
                if (i == 4)
                    return fail(m, "manifest.json: ruleset %s: start.map.dir must be north, south, west or east", rs);
                st->dir = i;
            }
        } else if (!strcmp(k, "name_entry")) {
            if (!cJSON_IsBool(f))
                return fail(m, "manifest.json: ruleset %s: start.name_entry must be true or false", rs);
            st->name_entry = cJSON_IsTrue(f);
        } else if (!strcmp(k, "player_name")) {
            uint8_t buf[64];
            char err[120];
            int n, i;
            if (!cJSON_IsString(f) || !f->valuestring[0])
                return fail(m, "manifest.json: ruleset %s: start.player_name must be text", rs);
            n = port_text_encode(f->valuestring, buf, sizeof(buf), err, sizeof(err));
            if (n < 0)
                return fail(m, "manifest.json: ruleset %s: start.player_name: %s", rs, err);
            n -= 2; // FF 00
            for (i = 0; i < n; i++)
                if (buf[i] >= 0xFB) // a text control (|, ||, <..>): FB-FF end or break a name
                    return fail(m, "manifest.json: ruleset %s: start.player_name: only letters (no |, || or <..>)", rs);
            if (n > PORT_START_NAME)
                return fail(m, "manifest.json: ruleset %s: start.player_name is longer than %d characters", rs,
                            PORT_START_NAME);
            memcpy(st->name, buf, (size_t)n);
            st->name[n] = 0xFE;
            st->has_name = 1;
            snprintf(st->name_text, sizeof(st->name_text), "%s", f->valuestring);
        } else if (!strcmp(k, "player_sprite")) {
            if (int_in(m, rs, f, "start.player_sprite", 0, 65534, &st->sheet))
                return 1;
            if (st->sheet == 0xFF)
                return fail(m, "manifest.json: ruleset %s: start.player_sprite 255 ends a sprite list (another sheet)",
                            rs); // whether it exists: mod_maps, once sheets/ is read
        } else if (!strcmp(k, "scene")) {
            if (int_in(m, rs, f, "start.scene", 0, 0xFFFF, &st->scene))
                return 1;
        } else if (!strcmp(k, "money")) {
            if (int_in(m, rs, f, "start.money", 0, 99999, &st->money))
                return 1;
        } else
            return fail(m, "manifest.json: ruleset %s: start: \"%s\" is not a start field", rs, k);
    }
    return 0;
}

// manifest.json "rulesets": [{"key", "name", "description", "base": "2core" | "shingata" | "navi" | "none", "bots": [keys]}]
// "none": a total conversion, 2CORE's tables with none of the Expanded's added groups (the mod brings the rest)
static int read_rulesets(struct PortMod *m, const cJSON *j) {
    static const char *const kBases[] = {"2core", "shingata", "navi"};
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(j, "rulesets"), *r;
    if (!list)
        return 0;
    if (!cJSON_IsArray(list))
        return fail(m, "manifest.json: rulesets is not a list");
    cJSON_ArrayForEach(r, list) {
        struct PortModRuleset *rs;
        const char *key = str(r, "key"), *base = str(r, "base");
        const cJSON *bots = cJSON_GetObjectItemCaseSensitive(r, "bots"), *b;
        int i, k;
        if (m->ruleset_count == PORT_MOD_MAX_RULESETS)
            return fail(m, "manifest.json: at most %d rulesets", PORT_MOD_MAX_RULESETS);
        rs = &m->rulesets[m->ruleset_count];
        memset(rs, 0, sizeof(*rs));
        if (!key || !valid_id(key) || strlen(key) >= sizeof(rs->key))
            return fail(m, "manifest.json: a ruleset's key: lower case letters, digits and _, at most %d",
                        (int)sizeof(rs->key) - 1);
        for (k = 0; k < m->ruleset_count; k++)
            if (!strcmp(m->rulesets[k].key, key))
                return fail(m, "manifest.json: ruleset %s repeated", key);
        snprintf(rs->key, sizeof(rs->key), "%s", key);
        m->ruleset_count++; // freed with the mod from here on
        rs->base = -1;
        for (i = 0; base && i < 3; i++)
            if (!strcmp(base, kBases[i]))
                rs->base = 2 + i;
        if (base && !strcmp(base, "none"))
            rs->base = 2, rs->total = 1;
        if (rs->base < 0)
            return fail(m, "manifest.json: ruleset %s: base must be 2core, shingata, navi or none", key);
        if (read_langs(m, "a ruleset's name", cJSON_GetObjectItemCaseSensitive(r, "name"), rs->name,
                       PORT_MOD_RULESET_NAME, 1) ||
            read_langs(m, "a ruleset's description", cJSON_GetObjectItemCaseSensitive(r, "description"), rs->desc,
                       90, 0))
            return 1;
        if (read_start(m, key, cJSON_GetObjectItemCaseSensitive(r, "start"), &rs->start))
            return 1;
        {
            const cJSON *md = cJSON_GetObjectItemCaseSensitive(r, "medalia");
            if (md && !cJSON_IsBool(md))
                return fail(m, "manifest.json: ruleset %s: medalia must be true or false", key);
            rs->medalia = cJSON_IsTrue(md);
            if (rs->start.nmedalias && !rs->medalia)
                return fail(m, "manifest.json: ruleset %s: start.medalias needs \"medalia\": true", key);
        }
        {
            const cJSON *mc = cJSON_GetObjectItemCaseSensitive(r, "medachange");
            if (mc && (!cJSON_IsString(mc) || (strcmp(mc->valuestring, "gauge") && strcmp(mc->valuestring, "drive"))))
                return fail(m, "manifest.json: ruleset %s: medachange must be \"gauge\" or \"drive\"", key);
            rs->medachange_drive = mc && !strcmp(mc->valuestring, "drive");
            if ((rs->total || mc) && !bots)
                continue; // a total conversion needs no added bot, nor does a ruleset that changes a rule
        }
        if (!cJSON_IsArray(bots) || !cJSON_GetArraySize(bots))
            return fail(m, "manifest.json: ruleset %s: bots must be a list of bot keys", key);
        cJSON_ArrayForEach(b, bots) {
            int found = -1;
            if (!cJSON_IsString(b))
                return fail(m, "manifest.json: ruleset %s: a bot key is not text", key);
            for (i = 0; i < gPortPlanAllCount && found < 0; i++)
                if (!strcmp(gPortPlanAllKeys[i], b->valuestring))
                    found = i;
            if (found < 0)
                return fail(m, "manifest.json: ruleset %s: bot \"%s\" is not in the Expanded's plan", key,
                            b->valuestring);
            if (rs->nbots == PORT_MOD_RULESET_BOTS)
                return fail(m, "manifest.json: ruleset %s: at most %d bots", key, PORT_MOD_RULESET_BOTS);
            rs->bots[rs->nbots++] = found;
        }
    }
    return 0;
}

// "applies_to": ["KABUTO", "2CORE", "mod:x:y", ...] (any case): the rulesets the mod's scenes play in
static void read_applies(struct PortMod *m, const cJSON *j) {
    static const char *const kGame[] = {"expanded", "2core", "kabuto", "kuwagata", "shingata", "navi"};
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(j, "applies_to"), *v;
    if (!list)
        return;
    if (!cJSON_IsArray(list)) {
        fail(m, "manifest.json: applies_to must be a list of rulesets");
        return;
    }
    cJSON_ArrayForEach(v, list) {
        char low[64];
        size_t i, known = 0;
        if (!cJSON_IsString(v) || !v->valuestring[0] || strlen(v->valuestring) >= sizeof(low)) {
            fail(m, "manifest.json: applies_to must be a list of rulesets");
            return;
        }
        for (i = 0; v->valuestring[i]; i++)
            low[i] = (char)tolower((unsigned char)v->valuestring[i]);
        low[i] = 0;
        for (i = 0; i < sizeof(kGame) / sizeof(kGame[0]); i++)
            if (!strcmp(low, kGame[i])) {
                fail(m, "manifest.json: applies_to: \"%s\": the game's rulesets take no mods", v->valuestring);
                return;
            }
        known = !strcmp(low, "custom");
        if (!known && strncmp(low, "mod:", 4)) {
            fail(m, "manifest.json: applies_to: \"%s\" is not a ruleset", v->valuestring);
            return;
        }
        if (m->napplies < (int)(sizeof(m->applies) / sizeof(m->applies[0])))
            snprintf(m->applies[m->napplies++], sizeof(m->applies[0]), "%s", low);
    }
}

// Where a mod plays (docs/MODS.md, "Where a mod plays"): never in the game's six rulesets; always in its own rulesets;
// with applies_to, also where it lists (CUSTOM, other mods' rulesets); without it, in CUSTOM when it has no ruleset.
int port_mod_applies(const struct PortMod *m, const char *rs) {
    char low[64];
    int k;
    for (k = 0; rs && rs[k] && k < (int)sizeof(low) - 1; k++)
        low[k] = (char)tolower((unsigned char)rs[k]);
    low[k] = 0;
    if (!strcmp(low, "custom")) {
        if (!m->ruleset_count && !m->napplies)
            return 1;
    } else if (!strncmp(low, "mod:", 4)) {
        size_t n = strlen(m->id);
        if (!strncmp(low + 4, m->id, n) && low[4 + n] == ':')
            return 1;
    } else
        return 0; // the game's rulesets (and none: --save, which plays the Expanded)
    for (k = 0; k < m->napplies; k++) {
        const char *a = m->applies[k];
        size_t n = strlen(a);
        if (!strcmp(low, a) || (!strncmp(a, "mod:", 4) && !strncmp(low, a, n) && low[n] == ':'))
            return 1;
    }
    return 0;
}

int port_mod_read(const char *dir, struct PortMod *m) {
    char path[1100], **files = NULL;
    int line, missing, nf = 0, cap = 0, i, k;
    cJSON *j;
    PortDir *d;
    struct PortDirent *e;
    const char *s;
    memset(m, 0, sizeof(*m));
    snprintf(m->dir, sizeof(m->dir), "%s", dir);
    snprintf(path, sizeof(path), "%s/manifest.json", dir);
    j = read_json(path, &line, &missing);
    if (!j)
        return missing ? fail(m, "manifest.json missing") : fail(m, "manifest.json: invalid JSON at line %d", line);
    if (!(s = str(j, "id")))
        fail(m, "manifest.json: id missing");
    else if (!valid_id(s) || strlen(s) >= sizeof(m->id))
        fail(m, "manifest.json: id \"%s\" must be lower case letters, digits and _", s);
    else
        snprintf(m->id, sizeof(m->id), "%s", s);
    if (!(s = str(j, "name")))
        fail(m, "manifest.json: name missing");
    else
        snprintf(m->name, sizeof(m->name), "%s", s);
    if (!(s = str(j, "version")))
        fail(m, "manifest.json: version missing");
    else
        snprintf(m->version, sizeof(m->version), "%s", s);
    if ((s = str(j, "author")))
        snprintf(m->author, sizeof(m->author), "%s", s);
    if (!m->error) {
        int api;
        read_int(m, "manifest.json", j, "api", "api", 1, 2, &api, 1);
        snprintf(path, sizeof(path), "%s/main.lua", dir);
        m->has_main = access(path, 0) == 0;
        if (!m->error && m->has_main && api < 2)
            fail(m, "main.lua needs \"api\": 2 in manifest.json");
        m->has_lua = m->has_main;
        snprintf(path, sizeof(path), "%s/lang", dir);
        m->has_lua |= access(path, 0) == 0;
        snprintf(path, sizeof(path), "%s/events", dir);
        if (access(path, 0) == 0) {
            m->has_lua = 1;
            if (!m->error && api < 2)
                fail(m, "events/ needs \"api\": 2 in manifest.json");
        }
    }
    if (!m->error)
        read_applies(m, j);
    if (!m->error)
        read_rulesets(m, j);
    cJSON_Delete(j);
    for (i = 0; i < m->ruleset_count; i++)
        snprintf(m->rulesets[i].full, sizeof(m->rulesets[i].full), "mod:%s:%s", m->id, m->rulesets[i].key);
    if (m->error)
        return 1;
    // bots/*.json, in name order (the order slots are given)
    snprintf(path, sizeof(path), "%s/bots", dir);
    if ((d = port_opendir(path))) {
        while ((e = port_readdir(d))) {
            size_t n = strlen(e->d_name);
            if (n <= 5 || strcasecmp(e->d_name + n - 5, ".json"))
                continue;
            if (nf == cap) {
                char **more = realloc(files, (size_t)(cap = cap ? cap * 2 : 64) * sizeof(*files));
                if (!more)
                    break;
                files = more;
            }
            files[nf++] = str_dup(e->d_name);
        }
        port_closedir(d);
    }
    if (nf)
        qsort(files, nf, sizeof(files[0]), by_name);
    m->bots = calloc(nf ? nf : 1, sizeof(*m->bots));
    for (i = 0; i < nf && !m->error; i++) {
        char file[300], stem[256], key[32];
        struct PortModBot *b = &m->bots[m->bot_count];
        snprintf(file, sizeof(file), "bots/%s", files[i]);
        snprintf(stem, sizeof(stem), "%.*s", (int)strlen(files[i]) - 5, files[i]);
        if (strlen(stem) >= sizeof(key)) {
            fail(m, "%s: the file name is longer than %d characters", file, (int)sizeof(key) - 1);
            break;
        }
        if (!make_key(stem, key, sizeof(key))) {
            fail(m, "%s: the file name must be letters, digits, _ or -", file);
            break;
        }
        for (k = 0; k < m->bot_count; k++)
            if (!strcmp(m->bots[k].key, key))
                fail(m, "%s: key repeated", file);
        if (m->error)
            break;
        snprintf(path, sizeof(path), "%s/%s", dir, file);
        j = read_json(path, &line, &missing);
        if (!j) {
            fail(m, "%s: invalid JSON at line %d", file, line);
            break;
        }
        snprintf(b->key, sizeof(b->key), "%s", key);
        if (!read_bot(m, file, j, b))
            m->bot_count++;
        cJSON_Delete(j);
    }
    for (i = 0; i < nf; i++)
        free(files[i]);
    free(files);
    if (!m->error && !m->bot_count && !m->ruleset_count && !m->has_lua)
        fail(m, "bots/: no bot (and no ruleset, no main.lua)");
    return m->error;
}

// maps/: built into the maps' region (port_mod_maps.h). Only for a mod that is on (port_mods_load) or checked
// (port_mod_check): a mod turned off, or a second folder with the same id, never takes room nor touches the maps of
// the mod with that id.
static void mod_maps(struct PortMod *m) {
    char err[160] = "";
    int r;
    if (!m->error && port_mod_maps_load(m->dir, m->id, NULL, err, sizeof(err)))
        fail(m, "%s", err);
    if (!m->error && port_music_load(m->dir, m->id, err, sizeof(err)))
        fail(m, "%s", err);
    if (!m->error && port_mod_battles_load(m->dir, m->id, err, sizeof(err)))
        fail(m, "%s", err);
    if (!m->error && (r = port_mod_battles_has_medalia(m->id))) {
        int k, on = 0;
        for (k = 0; k < m->ruleset_count; k++)
            on |= m->rulesets[k].medalia;
        if (!on)
            fail(m, "battles/%03d.json: \"medalia\" needs a ruleset with \"medalia\": true", r - 1);
    }
    if (!m->error && port_mod_medals_load(m->dir, m->id, err, sizeof(err)))
        fail(m, "%s", err);
    if (!m->error && port_mod_seq_load(m->dir, m->id, err, sizeof(err)))
        fail(m, "%s", err);
    for (r = 0; !m->error && r < m->bot_count; r++) { // parts and Drives naming a move: its id
        struct PortModBot *b = &m->bots[r];
        int k, id;
        for (k = 0; !m->error && k < 3; k++) {
            if (b->anim_name[k][0]) {
                if ((id = port_mod_seq_id(m->id, b->anim_name[k])) < 0)
                    fail(m, "bots/%s.json: %s.anim: the mod has no anim/seq/%s.json", b->key, kSlots[k],
                         b->anim_name[k]);
                else
                    b->anim_set[k] = 1, b->anim[k] = (uint8_t)id;
            }
            if (!m->error && b->drive_anim_name[k][0]) {
                if ((id = port_mod_seq_id(m->id, b->drive_anim_name[k])) < 0)
                    fail(m, "bots/%s.json: medachange.drives.%c.anim: the mod has no anim/seq/%s.json", b->key,
                         'a' + k, b->drive_anim_name[k]);
                else
                    b->drives[k][5] = (uint8_t)id;
            }
        }
    }
    if (!m->error && port_mod_shops_load(m->dir, m->id, err, sizeof(err)))
        fail(m, "%s", err);
    if (!m->error && port_mod_battles_check_medals(m->id, err, sizeof(err)))
        fail(m, "%s", err);
    if (!m->error && port_mod_maps_check_picks(m->id, err, sizeof(err)))
        fail(m, "%s", err);
    for (r = 0; !m->error && r < m->ruleset_count; r++) { // a start's new Medal (030 on) is one of the mod's
        const struct PortModStart *st = &m->rulesets[r].start;
        int k;
        for (k = 0; !m->error && k < st->nteam; k++) { // a team bot by key is a bot of this mod
            int b;
            for (b = 0; st->team[k].mod_bot[0] && b < m->bot_count && strcmp(m->bots[b].key, st->team[k].mod_bot); b++)
                ;
            if (st->team[k].mod_bot[0] && b == m->bot_count)
                fail(m, "manifest.json: ruleset %s: start.team[%d].bot: \"%s\" is not a bot (of the game or of the mod)",
                     m->rulesets[r].key, k, st->team[k].mod_bot);
        }
        for (k = 0; !m->error && k < st->nparts; k++) { // and so is one of its parts
            int b;
            for (b = 0; st->part_mod_bot[k][0] && b < m->bot_count && strcmp(m->bots[b].key, st->part_mod_bot[k]); b++)
                ;
            if (st->part_mod_bot[k][0] && b == m->bot_count)
                fail(m, "manifest.json: ruleset %s: start.parts[%d]: \"%s\" is not a bot (of the game or of the mod)",
                     m->rulesets[r].key, k, st->part_mod_bot[k]);
        }
        for (k = 0; !m->error && k < st->nteam; k++)
            if (st->team[k].medal >= PORT_GAME_MEDALS && !port_mod_medals_has(m->id, st->team[k].medal))
                fail(m, "manifest.json: ruleset %s: start.team[%d].medal %d: the mod has no medals/%03d.json",
                     m->rulesets[r].key, k, st->team[k].medal, st->team[k].medal);
        for (k = 0; !m->error && k < st->nmedals; k++)
            if (st->medals[k] >= PORT_GAME_MEDALS && !port_mod_medals_has(m->id, st->medals[k]))
                fail(m, "manifest.json: ruleset %s: start.medals[%d]: %d: the mod has no medals/%03d.json",
                     m->rulesets[r].key, k, st->medals[k], st->medals[k]);
    }
    for (r = 0; !m->error && r < m->ruleset_count; r++) { // the battle palette path reads the start's sheet too
        int sheet = m->rulesets[r].start.sheet;
        if (sheet >= 0 && !port_mod_has_sheet(m->id, sheet))
            fail(m, "manifest.json: ruleset %s: start.player_sprite %d: %s %d", m->rulesets[r].key, sheet,
                 sheet < 336 ? "the game has no sheet" : "no sheets/ file of the mod is", sheet);
    }
}

void port_mods_free(struct PortMod *mods, int n) {
    int i, b, l, k;
    for (i = 0; i < n; i++) {
        for (b = 0; b < mods[i].bot_count; b++) {
            for (l = 0; l < PORT_MOD_LANGS; l++)
                for (k = 0; k < PORT_MOD_NAMES; k++)
                    free(mods[i].bots[b].names[l][k]);
            port_mod_rig_free(&mods[i].bots[b]);
            for (k = 0; k < 64; k++)
                free(mods[i].bots[b].art[k]), free(mods[i].bots[b].form_art[k]);
        }
        free(mods[i].bots);
        for (b = 0; b < mods[i].ruleset_count; b++)
            for (l = 0; l < PORT_MOD_LANGS; l++)
                free(mods[i].rulesets[b].name[l]), free(mods[i].rulesets[b].desc[l]);
    }
    free(mods);
}

int port_mods_scan(const char *dir, struct PortMod **out) {
    PortDir *d = port_opendir(dir);
    struct PortDirent *e;
    char **names = NULL;
    int n = 0, cap = 0, i, k;
    struct PortMod *mods;
    *out = NULL;
    if (!d)
        return 0;
    while ((e = port_readdir(d))) {
        char path[1100];
        struct stat st;
        if (e->d_name[0] == '.')
            continue;
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        if (stat(path, &st) || !S_ISDIR(st.st_mode))
            continue;
        if (n == cap) {
            char **more = realloc(names, (size_t)(cap = cap ? cap * 2 : 32) * sizeof(*names));
            if (!more)
                break;
            names = more;
        }
        names[n++] = str_dup(e->d_name);
    }
    port_closedir(d);
    if (n)
        qsort(names, n, sizeof(names[0]), by_name);
    mods = calloc(n ? n : 1, sizeof(*mods));
    for (i = 0; i < n; i++) {
        char path[1100];
        snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
        port_mod_read(path, &mods[i]);
        for (k = 0; k < i && !mods[i].error; k++) // the same id twice: the second stays off
            if (!mods[k].error && !strcmp(mods[k].id, mods[i].id))
                fail(&mods[i], "manifest.json: id \"%s\" is also the id of %s", mods[i].id, names[k]);
        if (!mods[i].id[0]) // a mod whose manifest has no id is listed by its folder
            snprintf(mods[i].id, sizeof(mods[i].id), "%.31s", names[i]);
        mods[i].enabled = !mods[i].error;
        free(names[i]);
    }
    free(names);
    *out = mods;
    return n;
}

int port_mod_check(const char *dir) {
    struct PortMod m;
    uint32_t evt_bytes = 0;
    int err = port_mod_read(dir, &m);
    if (!err)
        mod_maps(&m), err = m.error;
    if (!err && m.has_lua) { // main.lua run, its scenes, lines and scripts read, then let go
        err = port_mods_lua_start(&m, 0xF0);
        if (!err && port_mod_battles_check_lines(m.id, 0xF0, m.message, sizeof(m.message)))
            err = 1;
        if (!err && m.event_count)
            evt_bytes = port_mod_events_bytes(m.id);
        port_mods_lua_stop(&m);
    }
    if (err)
        printf("error: %s\n", m.message);
    else if (m.has_lua)
        printf("ok: %d bot%s, %d ruleset%s, %d scene%s, %d line%s\n", m.bot_count, m.bot_count == 1 ? "" : "s",
               m.ruleset_count, m.ruleset_count == 1 ? "" : "s", m.scene_count, m.scene_count == 1 ? "" : "s",
               m.line_count, m.line_count == 1 ? "" : "s");
    else
        printf("ok: %d bot%s, %d ruleset%s\n", m.bot_count, m.bot_count == 1 ? "" : "s", m.ruleset_count,
               m.ruleset_count == 1 ? "" : "s");
    if (!err && m.event_count)
        printf("events: %d scripts, %u KB\n", m.event_count, (evt_bytes + 1023) / 1024);
    if (!err) {
        int b;
        for (b = 0; b < m.bot_count; b++)
            if (m.bots[b].form)
                printf("medachange: form %d (%s)%s\n", m.bots[b].form, m.bots[b].key,
                       port_pack_present("navi") ? "" : "; its picture is the Navi pack's, off now: no Medachange");
    }
    if (!err && (port_mod_maps_areas(m.id) || port_mod_maps_sheets(m.id) || port_mod_maps_portraits(m.id)))
        printf("maps: %d areas, %d field sheets, %d portraits, %u KB\n", port_mod_maps_areas(m.id),
               port_mod_maps_sheets(m.id), port_mod_maps_portraits(m.id), (port_mod_maps_bytes(m.id) + 1023) / 1024);
    if (!err && port_music_count(m.id))
        printf("music: %d songs\n", port_music_count(m.id));
    if (!err && port_mod_battles_count(m.id))
        printf("battles: %d\n", port_mod_battles_count(m.id));
    if (!err && port_mod_medals_count(m.id))
        printf("medals: %d\n", port_mod_medals_count(m.id));
    if (!err && port_mod_seq_count(m.id))
        printf("moves: %d\n", port_mod_seq_count(m.id));
    if (!err && port_mod_pose_count(m.id))
        printf("poses: %d\n", port_mod_pose_count(m.id));
    if (!err && port_mod_shops_count(m.id))
        printf("shops: %d\n", port_mod_shops_count(m.id));
    if (!err) {
        static const char *const kDirs[] = {"north", "south", "west", "east"};
        int i;
        for (i = 0; i < m.ruleset_count; i++) {
            const struct PortModStart *st = &m.rulesets[i].start;
            if (!st->on)
                continue;
            printf("ruleset %s start:", m.rulesets[i].key);
            if (st->area >= 0)
                printf(" area %d (%d,%d) %s,", st->area, st->x, st->y, kDirs[st->dir]);
            if (st->name_entry)
                printf(" name entry,");
            if (st->has_name)
                printf(" name \"%s\",", st->name_text);
            if (st->sheet >= 0)
                printf(" sheet %d,", st->sheet);
            if (st->scene >= 0)
                printf(" scene %d,", st->scene);
            if (st->nteam)
                printf(" team %d,", st->nteam);
            if (st->nmedals)
                printf(" medals %d,", st->nmedals);
            if (st->nparts)
                printf(" parts %d,", st->nparts);
            printf("\n");
        }
    }
    fflush(stdout);
    {
        struct PortMod *p = malloc(sizeof(m));
        if (p) {
            *p = m;
            port_mods_free(p, 1);
        }
    }
    return err != 0;
}

static char sList[1024];
static int sListed, sChanged;

void port_mods_set_list(const char *csv) {
    snprintf(sList, sizeof(sList), "%s", csv ? csv : "");
    sListed = 1;
}

// id's place in the "mods" line, -1 none
static int list_pos(const char *id) {
    const char *p = sList;
    int k = 0;
    while (*p) {
        const char *e;
        size_t n;
        while (*p == ' ' || *p == ',')
            p++;
        for (e = p; *e && *e != ','; e++)
            ;
        n = (size_t)(e - p);
        while (n && p[n - 1] == ' ')
            n--;
        if (n && n == strlen(id) && !strncmp(p, id, n))
            return k;
        if (n)
            k++;
        p = e;
    }
    return -1;
}

int port_mods_list_string(char *out, int n) {
    int i, len = 0;
    if (!sListed && !sChanged)
        return 0;
    out[0] = 0;
    { // the line's ids in its order: a present mod if on, an absent one kept
        const char *p = sList;
        while (*p) {
            char id[32];
            const char *e;
            size_t k;
            int present = 0;
            while (*p == ' ' || *p == ',')
                p++;
            for (e = p; *e && *e != ','; e++)
                ;
            for (k = (size_t)(e - p); k && p[k - 1] == ' '; k--)
                ;
            if (k && k < sizeof(id)) {
                memcpy(id, p, k);
                id[k] = 0;
                for (i = 0; i < gPortModCount; i++)
                    if (!strcmp(gPortMods[i].id, id))
                        present = 1 + (gPortMods[i].want != 0);
                if (present != 1 && len + (int)k + 2 < n)
                    len += snprintf(out + len, (size_t)(n - len), "%s%s", len ? "," : "", id);
            }
            p = e;
        }
    }
    for (i = 0; i < gPortModCount; i++) // then the ones on that the line did not have
        if (gPortMods[i].want && list_pos(gPortMods[i].id) < 0 && len + (int)strlen(gPortMods[i].id) + 2 < n)
            len += snprintf(out + len, (size_t)(n - len), "%s%s", len ? "," : "", gPortMods[i].id);
    return 1;
}

void port_mods_toggle(int k) {
    if (k < 0 || k >= gPortModCount || gPortMods[k].error)
        return;
    gPortMods[k].want ^= 1;
    sChanged = 1;
}

int port_mods_count(void) {
    return gPortModCount;
}

const char *port_mods_label(int k) {
    static char buf[96];
    if (k < 0 || k >= gPortModCount)
        return "";
    {
        const char *s = gPortMods[k].name[0] ? gPortMods[k].name : gPortMods[k].id, *at = s;
        int c;
        for (c = 0; c < 18 && utf8_next(&at);) // 18 characters, not bytes: no character cut in two
            c++;
        snprintf(buf, sizeof(buf), "%.*s %.5s", (int)(at - s), s, gPortMods[k].version);
    }
    return buf;
}

int port_mods_state(int k) {
    if (k < 0 || k >= gPortModCount)
        return 0;
    return gPortMods[k].error ? 2 : gPortMods[k].want ? 1 : 0;
}

// the error message for the message box: split at a space near its middle when longer than a line
const char *port_mods_error(int k) {
    static char buf[170];
    int n, i, best = -1;
    if (k < 0 || k >= gPortModCount)
        return "";
    snprintf(buf, sizeof(buf), "%s", gPortMods[k].message);
    n = (int)strlen(buf);
    if (n <= 44)
        return buf;
    for (i = 0; i < n; i++)
        if (buf[i] == ' ' && (best < 0 || abs(i - n / 2) < abs(best - n / 2)))
            best = i;
    if (best >= 0)
        buf[best] = '|';
    return buf;
}

void port_mods_load(const char *dir) {
    int i, j;
    gPortModCount = port_mods_scan(dir, &gPortMods);
    // the "mods" line's order first, then the others by folder (insertion sort: the folder order kept among them)
    for (i = 1; i < gPortModCount; i++) {
        struct PortMod m = gPortMods[i];
        int key = sListed && list_pos(m.id) >= 0 ? list_pos(m.id) : 100000;
        for (j = i; j > 0; j--) {
            int kj = sListed && list_pos(gPortMods[j - 1].id) >= 0 ? list_pos(gPortMods[j - 1].id) : 100000;
            if (kj <= key)
                break;
            gPortMods[j] = gPortMods[j - 1];
        }
        gPortMods[j] = m;
    }
    for (i = 0; i < gPortModCount; i++) {
        gPortMods[i].want = !sListed || list_pos(gPortMods[i].id) >= 0;
        gPortMods[i].enabled = gPortMods[i].want && !gPortMods[i].error;
    }
    for (i = 0; i < gPortModCount; i++)
        if (gPortMods[i].enabled)
            mod_maps(&gPortMods[i]), gPortMods[i].enabled = !gPortMods[i].error;
    for (i = 0; i < gPortModCount; i++)
        if (gPortMods[i].error)
            fprintf(stderr, "mod %s: %s\n", gPortMods[i].id, gPortMods[i].message);
}
