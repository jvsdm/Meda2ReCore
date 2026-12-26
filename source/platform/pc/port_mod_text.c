// The mods' dialogue lines (port_mod_text.h).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port_text.h"
#include "port_mod_text.h"

#define BANK_LINES 4096

const char *port_ui_lang_code(void); // port_text.c

struct ModBank {
    uint32_t *lines;   // pointers to the encoded lines (malloc'd), as the game's banks hold them
    int count;
};

static struct ModBank sBanks[PORT_MOD_TEXT_BANKS];

// One UTF-8 character at *s (advanced); 0 at the end, 0xFFFD for a broken byte.
static uint32_t next_char(const char **s) {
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

static int hex_digit(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

extern const uint32_t gPortKanaUnicode[256]; // kana_font.c: the kana page's letters (port_kana.c)

// The unified text (docs/superpowers/specs/2026-12-15-texto-unificado-es-jp.md, Medabots tools/text_codec.py): a
// letter the Latin page has is written there; one only the Medarot 2 Core's font has goes on the kana page, 0xF6 on /
// off around it. The page is closed before a new line, a page, raw bytes and the end.
int port_text_encode(const char *utf8, uint8_t *out, int cap, char *err, int errcap) {
    const char *s = utf8, *at;
    int n = 0, code, kana = 0;
    uint32_t c;
    while (*s) {
        if (n + 5 > cap) {   // room for the letter, the page's two marks and the end (FF 00)
            snprintf(err, errcap, "the line is too long");
            return -1;
        }
        if (kana && (s[0] == '|' || s[0] == '<'))
            out[n++] = 0xF6, kana = 0;
        if (s[0] == '|') {
            if (s[1] == '|')
                out[n++] = 0xFC, s += 2;
            else
                out[n++] = 0xFD, s += 1;
            continue;
        }
        if (s[0] == '<') {   // raw bytes: <FB 00 44 00>
            const char *p = s + 1;
            while (*p && *p != '>') {
                int hi, lo;
                if (*p == ' ') {
                    p++;
                    continue;
                }
                hi = hex_digit(p[0]);
                lo = hi < 0 ? -1 : hex_digit(p[1]);
                if (lo < 0 || n + 3 > cap) {
                    snprintf(err, errcap, "broken <..> in the line");
                    return -1;
                }
                out[n++] = (uint8_t)(hi << 4 | lo);
                p += 2;
            }
            if (*p != '>') {
                snprintf(err, errcap, "broken <..> in the line");
                return -1;
            }
            s = p + 1;
            continue;
        }
        at = s;
        c = next_char(&s);
        if (c == '$' || c == 0xA3 || c == 0xA5 || c == 0x20AC || c == 0x5186)
            c = gPortMsgUnicode[0x4C];   // money is $ in every language: pound, yen, euro and the kana's yen too
        for (code = 0; code < 128 && gPortMsgUnicode[code] != c; code++)
            ;
        if (code < 128) {
            if (kana)
                out[n++] = 0xF6, kana = 0;
        } else {
            for (code = 0; code < 256 && (!c || gPortKanaUnicode[code] != c); code++)
                ;
            if (code == 256) {
                snprintf(err, errcap, "\"%.*s\" is not in the game's font", (int)(s - at), at);
                return -1;
            }
            if (!kana)
                out[n++] = 0xF6, kana = 1;
        }
        out[n++] = (uint8_t)code;
    }
    if (kana)
        out[n++] = 0xF6;
    out[n++] = 0xFF;
    out[n++] = 0x00;
    return n;
}

int port_mod_text_add(int bank, const char *utf8, char *err, int errcap) {
    struct ModBank *b;
    static uint8_t buf[PORT_MOD_LINE_MAX];
    uint8_t *copy;
    int len;
    if (bank < PORT_MOD_TEXT_BANK0 || bank >= PORT_MOD_TEXT_BANK0 + PORT_MOD_TEXT_BANKS) {
        snprintf(err, errcap, "text bank 0x%02X is not a mod's", bank);
        return -1;
    }
    b = &sBanks[bank - PORT_MOD_TEXT_BANK0];
    if (b->count >= BANK_LINES) {
        snprintf(err, errcap, "more than %d lines", BANK_LINES);
        return -1;
    }
    len = port_text_encode(utf8, buf, sizeof(buf), err, errcap);
    if (len < 0)
        return -1;
    if (!b->lines && !(b->lines = calloc(BANK_LINES, sizeof(*b->lines)))) {
        snprintf(err, errcap, "out of memory");
        return -1;
    }
    copy = malloc(len);
    if (!copy) {
        snprintf(err, errcap, "out of memory");
        return -1;
    }
    memcpy(copy, buf, len);
    b->lines[b->count] = (uint32_t)(uintptr_t)copy;   // the 32-bit exe: a pointer fits the game's u32 entries
    return b->count++;
}

const uint32_t *port_mod_text_table(int bank) {
    if (bank < PORT_MOD_TEXT_BANK0 || bank >= PORT_MOD_TEXT_BANK0 + PORT_MOD_TEXT_BANKS)
        return NULL;
    return sBanks[bank - PORT_MOD_TEXT_BANK0].lines;
}

// The numbered lines (a key of digits: "921 = ..."), the ids scripts give with bank=mod: per bank, per language, the
// line's id in the bank by key (-1 none). Languages in the order they were read (name order).
#define NUM_LANGS 16
#define NUM_KEYS 65536
struct NumLang {
    char code[16];
    int32_t *ids;
};
static struct NumLang sNum[PORT_MOD_TEXT_BANKS][NUM_LANGS];

void port_mod_text_number(int bank, const char *code, int key, int id) {
    struct NumLang *l;
    int i;
    if (bank < PORT_MOD_TEXT_BANK0 || bank >= PORT_MOD_TEXT_BANK0 + PORT_MOD_TEXT_BANKS || key < 0 || key >= NUM_KEYS)
        return;
    l = sNum[bank - PORT_MOD_TEXT_BANK0];
    for (i = 0; i < NUM_LANGS && l[i].ids && strcmp(l[i].code, code); i++)
        ;
    if (i == NUM_LANGS)
        return;
    if (!l[i].ids) {
        if (!(l[i].ids = malloc(NUM_KEYS * sizeof(int32_t))))
            return;
        memset(l[i].ids, 0xFF, NUM_KEYS * sizeof(int32_t));
        snprintf(l[i].code, sizeof(l[i].code), "%s", code);
    }
    l[i].ids[key] = id;
}

static int num_in(int bank, const char *code, int key) {
    struct NumLang *l = sNum[bank - PORT_MOD_TEXT_BANK0];
    int i;
    for (i = 0; i < NUM_LANGS && l[i].ids; i++)
        if (!strcmp(l[i].code, code))
            return l[i].ids[key];
    return -1;
}

int port_mod_text_resolve(int bank, int key) {
    struct NumLang *l;
    int id, i;
    if (bank < PORT_MOD_TEXT_BANK0 || bank >= PORT_MOD_TEXT_BANK0 + PORT_MOD_TEXT_BANKS || key < 0 || key >= NUM_KEYS)
        return -1;
    if ((id = num_in(bank, port_ui_lang_code(), key)) >= 0 || (id = num_in(bank, "en-US", key)) >= 0)
        return id;
    l = sNum[bank - PORT_MOD_TEXT_BANK0];
    for (i = 0; i < NUM_LANGS && l[i].ids; i++)
        if (l[i].ids[key] >= 0)
            return l[i].ids[key];
    return -1;
}

// Lines by key (battles/NNN.json's "line"): a list, looked up when a battle starts.
struct NamedLine {
    int bank, id;
    char code[16];
    char *key;
};
static struct NamedLine *sNamed;
static int sNamedCount, sNamedCap;

void port_mod_text_name(int bank, const char *code, const char *key, int id) {
    if (sNamedCount == sNamedCap) {
        int cap = sNamedCap ? sNamedCap * 2 : 256;
        struct NamedLine *n = realloc(sNamed, cap * sizeof(*n));
        if (!n)
            return;
        sNamed = n, sNamedCap = cap;
    }
    if (!(sNamed[sNamedCount].key = strdup(key)))
        return;
    sNamed[sNamedCount].bank = bank, sNamed[sNamedCount].id = id;
    snprintf(sNamed[sNamedCount].code, sizeof(sNamed[sNamedCount].code), "%s", code);
    sNamedCount++;
}

static int named_in(int bank, const char *code, const char *key) {
    int i;
    for (i = 0; i < sNamedCount; i++)
        if (sNamed[i].bank == bank && (!code || !strcmp(sNamed[i].code, code)) && !strcmp(sNamed[i].key, key))
            return sNamed[i].id;
    return -1;
}

int port_mod_text_find(int bank, const char *key) {
    int id;
    if ((id = named_in(bank, port_ui_lang_code(), key)) >= 0 || (id = named_in(bank, "en-US", key)) >= 0)
        return id;
    return named_in(bank, NULL, key);
}

const uint8_t *port_mod_text_bytes(int bank, int id) {
    const struct ModBank *b;
    if (bank < PORT_MOD_TEXT_BANK0 || bank >= PORT_MOD_TEXT_BANK0 + PORT_MOD_TEXT_BANKS)
        return NULL;
    b = &sBanks[bank - PORT_MOD_TEXT_BANK0];
    return id >= 0 && id < b->count ? (const uint8_t *)(uintptr_t)b->lines[id] : NULL;
}

void port_mod_text_clear(void) {
    int i, k;
    for (i = 0; i < sNamedCount; i++)
        free(sNamed[i].key);
    sNamedCount = 0;
    for (i = 0; i < PORT_MOD_TEXT_BANKS; i++) {
        for (k = 0; k < NUM_LANGS; k++) {
            free(sNum[i][k].ids);
            sNum[i][k].ids = NULL;
        }
        for (k = 0; k < sBanks[i].count; k++)
            free((void *)(uintptr_t)sBanks[i].lines[k]);
        free(sBanks[i].lines);
        sBanks[i].lines = NULL;
        sBanks[i].count = 0;
    }
}

int port_text_encode_print(const char *path) {
    uint8_t buf[1024];
    char err[160], line[1024];
    FILE *f = fopen(path, "rb");
    size_t len;
    int n, i;
    if (!f) {
        fprintf(stderr, "text: cannot open %s\n", path);
        return 1;
    }
    len = fread(line, 1, sizeof(line) - 1, f);
    fclose(f);
    while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
        len--;
    line[len] = 0;
    n = port_text_encode(line, buf, sizeof(buf), err, sizeof(err));
    if (n < 0) {
        fprintf(stderr, "text: %s\n", err);
        return 1;
    }
    for (i = 0; i < n; i++)
        printf(i ? " %02X" : "%02X", buf[i]);
    printf("\n");
    fflush(stdout);
    return 0;
}
