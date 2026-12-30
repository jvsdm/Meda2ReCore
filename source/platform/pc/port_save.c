// The 8 KB EEPROM (64 kbit, 1024 blocks of 8 bytes), kept in a .sav file. Same layout as an emulator's .sav (mGBA):
// each block holds the 64 bits in the order the chip sends them, the reverse of the four u16 the EEPROM library
// returns (data[3] first, big-endian). So saves move between an emulator and the PC build.
// EXP_BIG_SAVE (the mods' build): a 64 KB Flash image instead, bytes in order (src/save/save_data.c reads and writes
// it with port_save_read / port_save_write). An 8 KB save found there is converted on open (port_save_convert.c) and
// the original is kept as <save>.8k. The last 8 KB (PORT_SAVE_MODMAP_OFS) are the mods' slot map, never erased by
// the game's writes.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include "port_game.h"
#include "port.h"
#include "port_rulesets.h"
#include "port_mods.h"
#include "port_mod_medals.h"
#include "port_mod_maps.h"
#include "port_music.h"
#include "port_mod_battles.h"
#include "port_mod_shops.h"

static char sRuleset[64] = "expanded"; // or a mod's: "mod:<mod id>:<key>"

#define EEPROM_SIZE 0x2000
#if EXP_BIG_SAVE
#define FLASH_SIZE 0x10000 // the Flash the game reads and writes
// After it, only in the file: the Medal slots past the game's 30 (port_medals_wide.c); 0xFF in an older save.
#define SAVE_FILE_SIZE (FLASH_SIZE + PORT_SAVE_MEDALS_SIZE)
#else
#define FLASH_SIZE EEPROM_SIZE
#define SAVE_FILE_SIZE EEPROM_SIZE
#endif

int port_save_convert_eeprom(const u8 *eeprom, u8 *out); // port_save_convert.c

static u8 sEeprom[SAVE_FILE_SIZE]; // the EEPROM's 8 KB (file order) or the 64 KB Flash
static char sPath[1024];

// 1: the whole file written (a short write, a full disk, is 0)
static int write_file(const char *path, const u8 *data, size_t n) {
    FILE *f = fopen(path, "wb");
    int ok;
    if (!f)
        return 0;
    ok = fwrite(data, 1, n, f) == n;
    ok = !fclose(f) && ok;
    return ok;
}

#if EXP_BIG_SAVE
// the game's writes erase the 4 KB sectors the SaveData covers: they must end before the mods' slot map
_Static_assert(((sizeof(struct SaveData) + 0xFFF) & ~0xFFF) <= PORT_SAVE_MODMAP_OFS, "SaveData reaches the slot map");
#endif

// The save inside a file of n bytes: where it starts (*at) and its size, 0: none. Some emulators write a bigger file:
// 128 KB with the save first, or 136 KB with the EEPROM after the 128 KB of a Flash.
size_t port_save_find(const uint8_t *file, size_t n, size_t *at) {
    static const size_t kAt[] = {0, 0x20000};
    size_t i;
    for (i = 0; i < 2; i++) // the EEPROM's 8 KB: "MEDAROT2" in the chip's order
        if (n >= kAt[i] + EEPROM_SIZE && !memcmp(file + kAt[i], "2TORADEM", 8)) {
            *at = kAt[i];
            return EEPROM_SIZE;
        }
    *at = 0;
    if (n < 0x10000 || memcmp(file, "MEDAROT2", 8))
        return 0;
    return n == 0x10000 + PORT_SAVE_MEDALS_SIZE ? n : 0x10000; // the big save (a slot of this port: with its Medals)
}

static u8 sOld8k[EEPROM_SIZE]; // the 8 KB save read_save_file converted last

// A save file as this build keeps it (SAVE_FILE_SIZE bytes, 0xFF past its end): 0 no file. EXP_BIG_SAVE: an 8 KB
// file is converted (*was_8k = 1; out stays all 0xFF if it is not a save of this build's game bots).
static int read_save_file(const char *path, u8 *out, int *was_8k) {
    static u8 raw[0x24000];
    size_t n, at = 0;
    FILE *f = fopen(path, "rb");
    *was_8k = 0;
    memset(out, 0xFF, SAVE_FILE_SIZE);
    if (!f)
        return 0;
    memset(raw, 0xFF, sizeof(raw));
    n = fread(raw, 1, sizeof(raw), f);
    fclose(f);
#if EXP_BIG_SAVE
    if (n == EEPROM_SIZE || port_save_find(raw, n, &at) == EEPROM_SIZE) {
        *was_8k = 1;
        memcpy(sOld8k, raw + at, EEPROM_SIZE);
        port_save_convert_eeprom(sOld8k, out);
        return 1;
    }
#endif
    (void)n, (void)at;
    memcpy(out, raw, SAVE_FILE_SIZE);
    return 1;
}

void port_save_open(const char *path) {
    int was_8k;
    strncpy(sPath, path, sizeof(sPath) - 1);
    if (read_save_file(sPath, sEeprom, &was_8k) && was_8k) {
        // the old 8 KB save stays next to the new one (<save>.8k), then the slot file becomes the 64 KB image
        char bak[1100];
        snprintf(bak, sizeof(bak), "%s.8k", sPath);
        if (write_file(bak, sOld8k, sizeof(sOld8k)))
            write_file(sPath, sEeprom, sizeof(sEeprom));
    }
    port_mods_apply(); // this save's slot map -> the mods' bots in their slots (it can turn a mod on or off for it)
    port_mod_maps_apply(sRuleset); // then the areas of the save's ruleset (a mod's maps, else the image's)
    port_music_apply(sRuleset);    // and its songs (a mod's music/NNN.ogg)
    port_mod_battles_apply(sRuleset); // and its Robattles (battles/NNN.json)
    port_mod_medals_apply(sRuleset);  // and its Medals (medals/NNN.json)
    port_mod_shops_apply(sRuleset);   // and its shops (shops/NN.json)
}

// The slot map's bytes inside the open save (port_mods_apply.c), written with the save; NULL in an 8 KB build.
uint8_t *port_save_modmap(uint32_t *size) {
#if EXP_BIG_SAVE
    *size = FLASH_SIZE - PORT_SAVE_MODMAP_OFS;
    return sEeprom + PORT_SAVE_MODMAP_OFS;
#else
    *size = 0;
    return NULL;
#endif
}

// The Medal slots block after the Flash (port_medals_wide.c) in the open save; NULL in an 8 KB build.
uint8_t *port_save_medals(void) {
#if EXP_BIG_SAVE
    return sEeprom + FLASH_SIZE;
#else
    return NULL;
#endif
}

// ... and in slot k's file (PORT_SAVE_MEDALS_SIZE bytes into out, 0xFF if it has none). 0: no file.
int port_slot_medals(int k, u8 *out) {
#if EXP_BIG_SAVE
    char path[1100];
    static u8 img[SAVE_FILE_SIZE];
    int was_8k;
    port_slot_path(k, "sav", path, sizeof(path));
    if (!read_save_file(path, img, &was_8k))
        return 0;
    memcpy(out, img + FLASH_SIZE, PORT_SAVE_MEDALS_SIZE);
    return 1;
#else
    (void)k, (void)out;
    return 0;
#endif
}

// --save-convert IN OUT (tests): IN (an 8 KB save) as this build opens it. 0: done.
int port_save_convert_file(const char *in, const char *out) {
    static u8 img[SAVE_FILE_SIZE];
    int was_8k;
    if (!read_save_file(in, img, &was_8k) || !was_8k)
        return 1;
    return !write_file(out, img, FLASH_SIZE); // the Flash: a converted save has no Medal block yet
}

static int sDirty;
static void slot_saved(void);

static void flush(void) {
    sDirty = 1;
}

// Once per frame: the game writes the save 8 bytes at a time.
void port_save_flush(void) {
    if (!sDirty)
        return;
    sDirty = 0;
    write_file(sPath, sEeprom, sizeof(sEeprom));
    slot_saved();
}

// EXP_BIG_SAVE: the Flash, read from its start (src/save/save_data.c flash_read). 0: ok.
int port_save_read(u8 *dst, u32 n) {
    if (n > FLASH_SIZE)
        n = FLASH_SIZE;
    memcpy(dst, sEeprom, n);
    return 0;
}

// ... written from its start: the 4 KB sectors it covers are erased first (0xFF), as the chip's sector erase
void port_save_write(const u8 *src, u32 n) {
    u32 end = (n + 0xFFF) & ~0xFFFu;
    if (end > FLASH_SIZE)
        end = n = FLASH_SIZE;
    memset(sEeprom, 0xFF, end);
    memcpy(sEeprom, src, n);
    flush();
}

u16 sub_0807C740(u16 kbitSize) {
    (void)kbitSize;
    return 0;
}

u16 sub_0807C7A8(u8 timer, Func *slot) {
    (void)timer;
    (void)slot;
    return 0;
}

u16 ReadEepromDword(u16 address, u16 *data) {
    if (address >= EEPROM_SIZE / 8)
        return 0x80FF;
    {
        int k;
        for (k = 0; k < 8; k++)
            ((u8 *)data)[k] = sEeprom[address * 8 + 7 - k];
    }
    return 0;
}

u16 ProgramEepromDword(u16 address, u16 *data) {
    if (address >= EEPROM_SIZE / 8)
        return 0x80FF;
    {
        int k;
        for (k = 0; k < 8; k++)
            sEeprom[address * 8 + 7 - k] = ((const u8 *)data)[k];
    }
    flush();
    return 0;
}

u32 ProgramEepromDwordEx(u16 address, u16 *data) {
    return ProgramEepromDword(address, data);
}

// ---------------------------------------------------------------- save slots (no --save): the title's Continue / New
// Game pick one of PORT_SLOTS saves (src/menu/save_slots.c). Slot k: slotNN.sav (the same 8 KB EEPROM image, so it
// still opens in an emulator), slotNN.bmp (the field when its menu was opened: the picture the slot list shows) and
// slotNN.ini (when it was saved, its ruleset), written with the .sav.
int gPortSlots;
static char sSlotDir[1024];
static int sSlot = -1;

static int sNgplus; // the slot is a NEW GAME+ (slotNN.ini: ngplus = 1)

// --ruleset KEY (tests): the ruleset of a --save run, which has no slot .ini (without it: expanded).
void port_ruleset_set(const char *rs) {
    snprintf(sRuleset, sizeof(sRuleset), "%s", rs);
}

void port_thumb_save(const char *path); // port_sdl.c

void port_slot_path(int k, const char *ext, char *out, size_t n) {
    snprintf(out, n, "%sslot%02d.%s", sSlotDir, k + 1, ext);
}

static void make_dir(const char *dir) {
    char tmp[1024];
    size_t n = strlen(dir);
    if (!n || n >= sizeof(tmp))
        return;
    memcpy(tmp, dir, n + 1);
    if (tmp[n - 1] == '/' || tmp[n - 1] == '\\')
        tmp[n - 1] = 0;
#ifdef _WIN32
    _mkdir(tmp);
#else
    mkdir(tmp, 0755);
#endif
}

static int copy_file(const char *from, const char *to) {
    static u8 buf[SAVE_FILE_SIZE];
    size_t n;
    FILE *f = fopen(from, "rb");
    if (!f)
        return 0;
    n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    f = fopen(to, "wb");
    if (!f)
        return 0;
    fwrite(buf, 1, n, f);
    fclose(f);
    return 1;
}

static void write_info(int k, long long when) {
    char path[1100];
    FILE *f;
    port_slot_path(k, "ini", path, sizeof(path));
    f = fopen(path, "w");
    if (!f)
        return;
    fprintf(f, "time = %lld\nruleset = %s\n", when, sRuleset);
    if (sNgplus)
        fprintf(f, "ngplus = 1\n");
    fclose(f);
}

// dir: the slots' folder (ending in a slash); the old single save (old_save) becomes slot 1 if there is no slot yet.
void port_slots_init(const char *dir, const char *old_save) {
    char path[1100];
    int k;
    struct stat st;
    snprintf(sSlotDir, sizeof(sSlotDir), "%s", dir);
    memset(sEeprom, 0xFF, sizeof(sEeprom)); // no slot yet
    make_dir(sSlotDir);
    gPortSlots = 1;
    for (k = 0; k < PORT_SLOTS; k++) {
        port_slot_path(k, "sav", path, sizeof(path));
        if (!stat(path, &st))
            return;
    }
    port_slot_path(0, "sav", path, sizeof(path));
    if (old_save && !stat(old_save, &st) && copy_file(old_save, path))
        write_info(0, (long long)st.st_mtime);
}

// Slot k's save as the game reads it (ReadEepromDword's order; EXP_BIG_SAVE: the Flash, an 8 KB file converted as
// it will be on open), PORT_SAVE_RAW_SIZE bytes; 0: no file.
int port_slot_raw(int k, u8 *out) {
    char path[1100];
    static u8 img[SAVE_FILE_SIZE];
    int i, j, was_8k;
    port_slot_path(k, "sav", path, sizeof(path));
    if (!read_save_file(path, img, &was_8k))
        return 0;
#if EXP_BIG_SAVE
    (void)i, (void)j;
    memcpy(out, img, FLASH_SIZE);
#else
    for (i = 0; i < EEPROM_SIZE / 8; i++)
        for (j = 0; j < 8; j++)
            out[i * 8 + j] = img[i * 8 + 7 - j];
#endif
    return 1;
}

static int sInfoNgplus; // the last port_slot_info's slot is a NEW GAME+

// Slot k's info: when it was saved (0: unknown) and its ruleset (into rs, n bytes).
long long port_slot_info(int k, char *rs, size_t n) {
    char path[1100], line[128], key[32], val[64];
    long long when = 0;
    struct stat st;
    FILE *f;
    sInfoNgplus = 0;
    if (rs)
        snprintf(rs, n, "expanded");
    port_slot_path(k, "ini", path, sizeof(path));
    f = fopen(path, "r");
    if (f) {
        while (fgets(line, sizeof(line), f))
            if (sscanf(line, " %31[a-z_] = %63s", key, val) == 2) {
                if (!strcmp(key, "time"))
                    when = atoll(val);
                else if (!strcmp(key, "ruleset") && rs)
                    snprintf(rs, n, "%s", val);
                else if (!strcmp(key, "ngplus"))
                    sInfoNgplus = atoi(val);
            }
        fclose(f);
    }
    if (!when) {
        port_slot_path(k, "sav", path, sizeof(path));
        if (!stat(path, &st))
            when = (long long)st.st_mtime;
    }
    return when;
}

// The game plays slot k from now on (its saves go there), with ruleset rs (NULL: the one in its info).
void port_slot_use(int k, const char *rs) {
    char path[1100];
    sSlot = k;
    if (rs) {
        snprintf(sRuleset, sizeof(sRuleset), "%s", rs);
        sNgplus = 0; // a new game; port_slot_set_ngplus makes it a NEW GAME+
    } else {
        port_slot_info(k, sRuleset, sizeof(sRuleset));
        sNgplus = sInfoNgplus;
    }
    port_slot_path(k, "sav", path, sizeof(path));
    port_save_open(path);
    {
        int port_ruleset_groups(void); // port_rulesets.c
        fprintf(stderr, "port: slot %d, ruleset %s: %d added-bot groups\n", k + 1, sRuleset, port_ruleset_groups());
    }
}

int port_slot_current(void) {
    return sSlot;
}

const char *port_ruleset(void) {
    return sRuleset;
}

// NEW GAME+ (platform/pc/port_rulesets.c picks its battle tables): the slot being played is one.
int port_ngplus(void) {
    return sNgplus && gPortNGPlusAvailable; // a NG+ slot in a build without the NG+ tables plays the normal ones
}

void port_slot_set_ngplus(int on) {
    sNgplus = on != 0;
}

// Slot k is a NEW GAME+ (its .ini).
int port_slot_is_ngplus(int k) {
    port_slot_info(k, NULL, 0);
    return sInfoNgplus;
}

static void slot_saved(void) {
    char path[1100];
    if (sSlot < 0)
        return;
    write_info(sSlot, (long long)time(NULL));
    port_slot_path(sSlot, "bmp", path, sizeof(path));
    port_thumb_save(path);
}

// A ruleset's name as shown (the slot list, the options screen).
const char *port_ruleset_name(const char *rs) {
    static const char *const kNames[][2] = {{"expanded", "Expanded"}, {"2core", "2CORE"},   {"shingata", "SHINGATA"},
                                            {"navi", "NAVI"},         {"kabuto", "KABUTO"}, {"kuwagata", "KUWAGATA"},
                                            {"custom", "CUSTOM"}};
    size_t i;
    const char *port_ruleset_mod_name(const char *rs); // port_rulesets.c
    for (i = 0; i < sizeof(kNames) / sizeof(kNames[0]); i++)
        if (!strcmp(rs, kNames[i][0]))
            return kNames[i][1];
    return port_ruleset_mod_name(rs) ? port_ruleset_mod_name(rs) : rs;
}

const char *port_opt_str(const char *key); // port_text.c
extern int gPortUiOriginal; // port_text.c: Text: GBA

// Slot k's two lines under its picture (port_opt_label: \1 a label, \2 its value): ruleset and play time, then when
// it was saved (pcs_date: strftime's). The hours have no cap. A NEW GAME+ is told by the star in its bar, not here.
void port_slot_describe(int k, u32 play_time, char *out, size_t n) {
    char rs[64], date[64] = "";
    long long when = port_slot_info(k, rs, sizeof(rs));
    u32 min = play_time / 3600;
    if (when) {
        time_t t = (time_t)when;
        struct tm *tm = localtime(&t);
        if (tm)
            strftime(date, sizeof(date), port_opt_str("pcs_date"), tm);
    }
    if (gPortUiOriginal) // the game's font is wider: three lines, the date without its label
        snprintf(out, n, "\1%s: \2%s\n\1%s: \2%u:%02u\n\2%s", port_opt_str("pcs_rules"), port_ruleset_name(rs),
                 port_opt_str("pcs_time"), min / 60, min % 60, date);
    else
        snprintf(out, n, "\1%s: \2%s   \1%s: \2%u:%02u\n\1%s: \2%s", port_opt_str("pcs_rules"),
                 port_ruleset_name(rs), port_opt_str("pcs_time"), min / 60, min % 60, port_opt_str("pcs_saved"), date);
}

// port_ruleset_available: port_rulesets.c
