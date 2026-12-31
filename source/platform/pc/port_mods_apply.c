// The mods' bots in the image: each one gets a reserved slot (a bot id from NUM_GAME_MEDABOTS on), kept in the open
// save's slot map. A slot's rows are a copy of its base bot's in every per-bot / per-part table (gPortModTables),
// then the mod's part records and names. A slot in the map whose mod is absent stays reserved and hidden, and its
// parts are kept aside while the save is played (port_mods_inv_hide), so nothing of a save is lost. A part of it
// that a team Medabot wears is not hidden: the slot holds the mod bot's base bot until the mod comes back.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port_game.h"
#include "port_game_text.h"
#include "port_bots.h"
#include "port_mods.h"
#include "port_mod_medals.h"
#include "port_packs.h"

#define FIRST NUM_GAME_MEDABOTS
#define NSLOTS (NUM_MEDABOTS - NUM_GAME_MEDABOTS)
#define NAME_BYTES 16 // a name in the game's codes, 0xFE included (PORT_MOD_NAME_MAX = 14 characters)
#define SLOT_NAMES (PORT_MOD_NAMES * NAME_BYTES)

const char *port_ruleset(void);      // port_save.c: the open save's ruleset

struct MapEntry {
    char mod[32], key[32];
    int base; // the bot's base (a game bot), -1 not known
};
static struct MapEntry sMap[NSLOTS > 0 ? NSLOTS : 1]; // [slot - FIRST]; mod[0] == 0: free
static struct PortModBot *sBot[NSLOTS > 0 ? NSLOTS : 1]; // the bot filling the slot
static uint8_t sEmpty[32][64];                          // an empty slot's row of each table
static int sSnapped;
static uint8_t sStash[NSLOTS > 0 ? NSLOTS : 1][8];      // parts of an absent mod's slot: 4 kinds x (count, in use)
static uint8_t sStashed[NSLOTS > 0 ? NSLOTS : 1];
static uint8_t sStandIn[NSLOTS > 0 ? NSLOTS : 1];      // an absent mod's slot worn by the team: its base bot

static uint8_t *row(const struct PortModTable *t, int id) {
    return (uint8_t *)(uintptr_t)(t->addr + (uint32_t)id * t->row_bytes);
}

static uint32_t name_addr(int i, int k) {
    return PORT_MOD_BASE + (uint32_t)i * SLOT_NAMES + (uint32_t)k * NAME_BYTES;
}

static void clear_slot(int i) {
    int t;
    for (t = 0; t < gPortModTableCount && t < 32; t++)
        memcpy(row(&gPortModTables[t], FIRST + i), sEmpty[t], gPortModTables[t].row_bytes);
    port_bot_set(FIRST + i, 0);
    sBot[i] = NULL;
    sStandIn[i] = 0;
}

static void fill_slot(int i, struct PortModBot *b) {
    int t, k;
    for (t = 0; t < gPortModTableCount; t++) {
        const struct PortModTable *tb = &gPortModTables[t];
        uint8_t *dst = row(tb, FIRST + i);
        memcpy(dst, row(tb, b->base), tb->row_bytes);
        if (!strcmp(tb->symbol, "gMedapartData"))
            memcpy(dst, b->stats, 64);
        else if (!strcmp(tb->symbol, "gMedabotNames"))
            *(uint32_t *)dst = name_addr(i, 0);
        else if (!strcmp(tb->symbol, "gMedapartNames"))
            for (k = 0; k < 4; k++)
                ((uint32_t *)dst)[k] = name_addr(i, 1 + k);
        else if (!strcmp(tb->symbol, "gPartAnimSkill"))
            for (k = 0; k < 4; k++) {
                if (b->anim_set[k])
                    dst[k] = b->anim[k]; // parts.<p>.anim: the move it plays
            }
        else if (!strcmp(tb->symbol, "gNaviMedachange"))
            dst[0] = port_pack_present("navi") ? (uint8_t)b->form : 0; // its Medachange: a form of the Navi pack
    }
    port_bot_set(FIRST + i, 1);
    b->slot = FIRST + i;
    sBot[i] = b;
    sMap[i].base = b->base;
}

// An absent mod's slot that the team wears: its base bot's rows (names included), so the parts still work.
static void stand_in(int i) {
    int t;
    for (t = 0; t < gPortModTableCount; t++)
        memcpy(row(&gPortModTables[t], FIRST + i), row(&gPortModTables[t], sMap[i].base),
               gPortModTables[t].row_bytes);
    port_bot_set(FIRST + i, 1);
    sStandIn[i] = 1;
}

static int worn(int id) {
    int s, k;
    for (s = 0; s < 9; s++)
        for (k = 0; gTeamSlots[s].state && k < 4; k++)
            if ((&gTeamSlots[s].head)[k] == id)
                return 1;
    return 0;
}

static struct PortModBot *find_bot(const char *mod, const char *key) {
    int m, k;
    for (m = 0; m < gPortModCount; m++)
        if (gPortMods[m].enabled && !strcmp(gPortMods[m].id, mod) && port_mod_applies(&gPortMods[m], port_ruleset()))
            for (k = 0; k < gPortMods[m].bot_count; k++)
                if (!strcmp(gPortMods[m].bots[k].key, key))
                    return &gPortMods[m].bots[k];
    return NULL;
}

static void map_read(void) {
    uint32_t size, at;
    uint8_t *p = port_save_modmap(&size);
    memset(sMap, 0, sizeof(sMap));
    for (at = 0; at < NSLOTS; at++)
        sMap[at].base = -1;
    if (!p || size < 8 || memcmp(p, "MBMODS1\n", 8))
        return;
    for (at = 8; at < size && p[at] && p[at] != 0xFF;) {
        char line[96], mod[32], key[32];
        uint32_t n = 0;
        int slot, base = -1;
        while (at < size && p[at] != '\n' && p[at] && p[at] != 0xFF && n + 1 < sizeof(line))
            line[n++] = (char)p[at++];
        line[n] = 0;
        if (at < size && p[at] == '\n')
            at++;
        if (sscanf(line, "%d %31s %31s %d", &slot, mod, key, &base) >= 3 && slot >= FIRST && slot < NUM_MEDABOTS) {
            snprintf(sMap[slot - FIRST].mod, 32, "%s", mod);
            snprintf(sMap[slot - FIRST].key, 32, "%s", key);
            sMap[slot - FIRST].base = base >= 0 && base < FIRST ? base : -1;
        }
    }
}

static void map_write(void) {
    uint32_t size, at = 8;
    uint8_t *p = port_save_modmap(&size);
    int i;
    if (!p)
        return;
    memset(p, 0xFF, size);
    memcpy(p, "MBMODS1\n", 8);
    for (i = 0; i < NSLOTS; i++) {
        char line[96];
        int n;
        if (!sMap[i].mod[0])
            continue;
        n = snprintf(line, sizeof(line), "%d %s %s %d\n", FIRST + i, sMap[i].mod, sMap[i].key, sMap[i].base);
        if (at + n + 1 > size)
            break; // (not reached: port_mods_apply gives a slot only when its line fits)
        memcpy(p + at, line, n);
        at += n;
    }
    p[at] = 0;
}

// A map line's bytes ("slot mod key base\n"; the slot and base at most 4 digits).
static uint32_t line_bytes(const char *mod, const char *key) {
    return (uint32_t)(4 + 1 + strlen(mod) + 1 + strlen(key) + 1 + 4 + 1);
}

// The mod stays off for this save (its bots have no room): said on the MODS tab and on stderr.
static void slot_fail(struct PortMod *m, const char *why, int need) {
    snprintf(m->message, sizeof(m->message), "%s for its %d bot%s", why, need, need == 1 ? "" : "s");
    int k;
    m->error = m->slot_error = 1;
    m->enabled = 0;
    for (k = 0; k < m->bot_count; k++) // its bots already in their slots (from the map) leave them: absent, hidden
        if (m->bots[k].slot >= 0) {
            clear_slot(m->bots[k].slot - FIRST);
            m->bots[k].slot = -1;
        }
    fprintf(stderr, "mod %s: %s\n", m->id, m->message);
}

// The image's per-bot tables as this code copies them: at most 32, rows of at most 64 bytes, part records of 64.
static int tables_fit(void) {
    int t;
    if (gPortModTableCount > 32)
        return 0;
    for (t = 0; t < gPortModTableCount; t++)
        if (gPortModTables[t].row_bytes > 64 ||
            (!strcmp(gPortModTables[t].symbol, "gMedapartData") && gPortModTables[t].row_bytes != 64))
            return 0;
    return 1;
}

static void packs_forget(void); // below: an absent pack's parts kept aside / stood in, of the save before

void port_mods_apply(void) {
    int i, m, k;
    uint32_t used, size;
    packs_forget(); // another save opens (a new game included): nothing of the last one's packs' parts comes along
    if (NSLOTS <= 0 || !gPortModTableCount)
        return;
    if (!sSnapped) { // the generator's empty row (zero stats, blank name, Tinpet graphics), before any fill
        if (!tables_fit()) {
            for (m = 0; m < gPortModCount; m++)
                if (!gPortMods[m].error) {
                    snprintf(gPortMods[m].message, sizeof(gPortMods[m].message),
                             "this build's bot tables are not the mods' layout");
                    gPortMods[m].error = 1, gPortMods[m].enabled = 0;
                }
            return;
        }
        for (i = 0; i < gPortModTableCount; i++)
            memcpy(sEmpty[i], row(&gPortModTables[i], FIRST), gPortModTables[i].row_bytes);
        sSnapped = 1;
    }
    for (m = 0; m < gPortModCount; m++) // the last save's "no room": this one may have it
        if (gPortMods[m].slot_error) {
            gPortMods[m].slot_error = gPortMods[m].error = 0;
            gPortMods[m].message[0] = 0;
            gPortMods[m].enabled = gPortMods[m].want;
        }
    for (i = 0; i < NSLOTS; i++)
        if (sBot[i] || sStandIn[i] || port_bot_present(FIRST + i))
            clear_slot(i);
    memset(sStashed, 0, sizeof(sStashed)); // another save: nothing of the last one's kept aside
    for (m = 0; m < gPortModCount; m++)
        for (k = 0; k < gPortMods[m].bot_count; k++)
            gPortMods[m].bots[k].slot = -1;
    map_read();
    for (i = 0; i < NSLOTS; i++) { // the save's slots first
        struct PortModBot *b = sMap[i].mod[0] ? find_bot(sMap[i].mod, sMap[i].key) : NULL;
        if (b && b->slot < 0)
            fill_slot(i, b);
    }
    // then the new bots, in the first free slots: a mod whose new bots do not all fit (slots, or the map's bytes)
    // gets none, it stays off for this save
    used = 8 + 1;
    for (i = 0; i < NSLOTS; i++)
        if (sMap[i].mod[0])
            used += line_bytes(sMap[i].mod, sMap[i].key);
    if (!port_save_modmap(&size))
        size = 0;
    for (m = 0; m < gPortModCount; m++) {
        int need = 0, free_slots = 0;
        uint32_t bytes = 0;
        if (!gPortMods[m].enabled || !port_mod_applies(&gPortMods[m], port_ruleset()))
            continue; // a mod plays only in CUSTOM and the mods' rulesets: elsewhere its slots stay hidden
        for (k = 0; k < gPortMods[m].bot_count; k++)
            if (gPortMods[m].bots[k].slot < 0)
                need++, bytes += line_bytes(gPortMods[m].id, gPortMods[m].bots[k].key);
        if (!need)
            continue;
        for (i = 0; i < NSLOTS; i++)
            free_slots += !sMap[i].mod[0];
        if (!size) {
            slot_fail(&gPortMods[m], "this build has no slot map (it needs the big save)", need);
            continue;
        }
        if (need > free_slots) {
            slot_fail(&gPortMods[m], "no free bot slot", need);
            continue;
        }
        if (used + bytes > size) {
            slot_fail(&gPortMods[m], "the save's slot map is full", need);
            continue;
        }
        used += bytes;
        for (k = 0; k < gPortMods[m].bot_count; k++) {
            struct PortModBot *b = &gPortMods[m].bots[k];
            if (b->slot >= 0)
                continue;
            for (i = 0; i < NSLOTS && sMap[i].mod[0]; i++)
                ;
            snprintf(sMap[i].mod, 32, "%s", gPortMods[m].id);
            snprintf(sMap[i].key, 32, "%s", b->key);
            fill_slot(i, b);
        }
    }
    map_write();
    port_mods_lang_sync();
}

const uint16_t *port_mods_palette(uint32_t bot_id) {
    struct PortModBot *b;
    if (bot_id < FIRST || bot_id >= FIRST + NSLOTS)
        return NULL;
    b = sBot[bot_id - FIRST];
    return b && b->has_palette ? b->palette : NULL;
}

const struct PortModRig *port_mods_rig(uint32_t bot_id) {
    const struct PortModBot *b = bot_id < FIRST || bot_id >= FIRST + NSLOTS ? NULL : sBot[bot_id - FIRST];
    return b ? b->rig : NULL;
}

static struct PortModBot *form_bot(uint32_t legs_id) {
    struct PortModBot *b;
    if (legs_id < FIRST || legs_id >= FIRST + NSLOTS)
        return NULL;
    b = sBot[legs_id - FIRST];
    return b && b->form && gNaviMedachange[legs_id] ? b : NULL;
}

int port_mods_slot_of(const char *key) {
    int i;
    for (i = 0; i < NSLOTS; i++)
        if (sBot[i] && !strcmp(sBot[i]->key, key))
            return FIRST + i;
    return -1;
}

int port_mods_has_form(uint32_t legs_id) {
    return form_bot(legs_id) != NULL;
}

const uint8_t *port_mods_form_legs(uint32_t legs_id) {
    struct PortModBot *b = form_bot(legs_id);
    return b ? b->form_legs : NULL;
}

const uint8_t *port_mods_form_drive(uint32_t legs_id, uint32_t k) {
    struct PortModBot *b = form_bot(legs_id);
    return b && k < 3 ? b->drives[k] : NULL;
}

const uint8_t *port_mods_form_mf(uint32_t legs_id) {
    struct PortModBot *b = form_bot(legs_id);
    return b ? b->drive_mf : NULL;
}

// form part id -> the legs id of the bot it is drawn for now (port_mods_form_drawn)
static uint32_t sFormOwner[64];

void port_mods_form_drawn(uint32_t form_id, uint32_t legs_id) {
    if (form_id > MEDAPART_COUNT && form_id - MEDAPART_COUNT < 64)
        sFormOwner[form_id - MEDAPART_COUNT] = legs_id;
}

const uint8_t *port_mods_art(uint32_t part_id, uint32_t node, uint32_t *size) {
    struct PortModBot *b;
    if (node >= 64)
        return NULL;
    if (part_id > MEDAPART_COUNT && part_id - MEDAPART_COUNT < 64) { // a Medachange form: its mod bot's pictures of it
        b = form_bot(sFormOwner[part_id - MEDAPART_COUNT]);
        if (!b || !b->form_art[node])
            return NULL;
        *size = b->form_art_size[node];
        return b->form_art[node];
    }
    if (part_id < FIRST || part_id >= FIRST + NSLOTS)
        return NULL;
    b = sBot[part_id - FIRST];
    if (!b || !b->art[node])
        return NULL;
    *size = b->art_size[node];
    return b->art[node];
}

uint16_t port_mods_pivot(uint32_t part_id, uint32_t node) {
    const struct PortModBot *b;
    if (node >= 64 || part_id < FIRST || part_id >= FIRST + NSLOTS || !(b = sBot[part_id - FIRST]))
        return 0;
    return (uint16_t)((uint8_t)b->pivot[node][0] | (uint8_t)b->pivot[node][1] << 8);
}

int port_mods_shop(int shop_id, uint16_t *ids, int max) {
    int i, k, n = 0;
    for (i = 0; i < NSLOTS && n < max; i++) {
        const struct PortModBot *b = sBot[i];
        if (!b)
            continue;
        for (k = 0; k < b->shop_count; k++)
            if (b->shops[k] == shop_id) {
                ids[n++] = (uint16_t)(FIRST + i);
                break;
            }
    }
    return n;
}

int port_mods_encounters(int area, int phase, uint16_t *bots, const struct PortModEncounter **enc, int max) {
    int i, k, n = 0;
    for (i = 0; i < NSLOTS && n < max; i++) {
        const struct PortModBot *b = sBot[i];
        if (!b)
            continue;
        for (k = 0; k < b->enc_count && n < max; k++)
            if (b->enc[k].area == area && phase >= b->enc[k].from_phase) {
                bots[n] = (uint16_t)(FIRST + i);
                enc[n++] = &b->enc[k];
            }
    }
    return n;
}

static const char *bot_name(const struct PortModBot *b, int l, int k) {
    return b->names[l][k] ? b->names[l][k] : b->names[0][k];
}

void port_mods_lang_sync(void) {
    int i, k, l = port_mod_lang_shown();
    for (i = 0; i < NSLOTS; i++) {
        if (!sBot[i])
            continue;
        for (k = 0; k < PORT_MOD_NAMES; k++) {
            uint8_t *dst = (uint8_t *)(uintptr_t)name_addr(i, k);
            if (port_mods_encode(bot_name(sBot[i], l, k), dst, NAME_BYTES) < 0)
                port_mods_encode(sBot[i]->names[0][k], dst, NAME_BYTES); // checked when the mod was read
        }
    }
    port_mod_medals_lang_sync(); // the applied mod's Medal names too (port_mod_medals.c)
}

// NEW GAME+ (src/menu/save_slots.c): the finished save's parts are counted by its own slots, so the new game's
// save takes that save's map, and its bots go back in those slots.
void port_mods_take_map(const uint8_t *image) {
    uint32_t size;
    uint8_t *p = port_save_modmap(&size);
    if (!p)
        return;
    memcpy(p, image + PORT_SAVE_MODMAP_OFS, size);
    port_mods_apply();
}

// ---------------------------------------------------------------- an absent pack's bots (port_packs.h)
// Their parts in the inventory are kept aside as an absent mod's; a part the team wears makes the bot stand in as a
// game bot (its rows: the same mini sprite, as the Navi's clones, else the same leg type), so the save stays whole.
#define ORIGINAL_BOTS 120 // the game's own (the bases a pack's bot stands in as)
static uint8_t sPackStash[NUM_GAME_MEDABOTS][8], sPackStashed[NUM_GAME_MEDABOTS], sPackStood[NUM_GAME_MEDABOTS];
static uint8_t *sPackRows[NUM_GAME_MEDABOTS]; // the bot's own rows, while it stands in

static const struct PortModTable *mod_table(const char *symbol) {
    int t;
    for (t = 0; t < gPortModTableCount; t++)
        if (!strcmp(gPortModTables[t].symbol, symbol))
            return &gPortModTables[t];
    return NULL;
}

int port_part_female(int bot, int kind) {
    const struct PortModTable *data = mod_table("gMedapartData");
    return data && bot >= 0 && bot < MEDAPART_COUNT ? row(data, bot)[kind * 16 + 3] != 0 : 0;
}

static int pack_base(int id) {
    const struct PortModTable *mini = mod_table("gMedabotPartSpriteTiles"), *data = mod_table("gMedapartData");
    int b;
    for (b = 0; mini && b < ORIGINAL_BOTS; b++)
        if (!memcmp(row(mini, b), row(mini, id), mini->row_bytes))
            return b;
    for (b = 0; data && b < ORIGINAL_BOTS; b++)
        if (row(data, b)[49] == row(data, id)[49]) // the legs' record (+48), leg type at +1
            return b;
    return 0;
}

static void pack_rows_back(void) {
    int id, t, at;
    for (id = 0; id < NUM_GAME_MEDABOTS; id++) {
        if (!sPackStood[id])
            continue;
        for (t = at = 0; t < gPortModTableCount; at += gPortModTables[t].row_bytes, t++)
            memcpy(row(&gPortModTables[t], id), sPackRows[id] + at, gPortModTables[t].row_bytes);
        free(sPackRows[id]);
        sPackRows[id] = NULL;
        sPackStood[id] = 0;
        port_bot_set(id, 0);
    }
}

static void pack_stand_in(int id) {
    int t, at, size = 0, base = pack_base(id);
    for (t = 0; t < gPortModTableCount; t++)
        size += gPortModTables[t].row_bytes;
    if (!(sPackRows[id] = malloc(size)))
        return;
    for (t = at = 0; t < gPortModTableCount; at += gPortModTables[t].row_bytes, t++) {
        memcpy(sPackRows[id] + at, row(&gPortModTables[t], id), gPortModTables[t].row_bytes);
        memcpy(row(&gPortModTables[t], id), row(&gPortModTables[t], base), gPortModTables[t].row_bytes);
    }
    sPackStood[id] = 1;
    port_bot_set(id, 1);
    fprintf(stderr, "port: bot %d (its pack is absent) worn by the team: stands in as bot %d\n", id, base);
}

static void packs_forget(void) {
    pack_rows_back();
    memset(sPackStashed, 0, sizeof(sPackStashed));
}

static void packs_inv_hide(void) {
    int id, k;
    packs_forget();
    for (id = 0; id < NUM_GAME_MEDABOTS; id++) {
        if (!port_bot_in_absent_pack(id))
            continue;
        if (worn(id)) {
            pack_stand_in(id);
            continue;
        }
        for (k = 0; k < 4; k++) {
            uint8_t *at = &gMedapartInventory[k * MEDAPART_INV_STRIDE + id * 2];
            sPackStash[id][2 * k] = at[0], sPackStash[id][2 * k + 1] = at[1];
            at[0] = at[1] = 0;
        }
        sPackStashed[id] = 1;
    }
}

static void packs_inv_restore(void) {
    int id, k;
    for (id = 0; id < NUM_GAME_MEDABOTS; id++)
        if (sPackStashed[id])
            for (k = 0; k < 4; k++) {
                uint8_t *at = &gMedapartInventory[k * MEDAPART_INV_STRIDE + id * 2];
                at[0] = sPackStash[id][2 * k], at[1] = sPackStash[id][2 * k + 1];
            }
}

void port_mods_inv_hide(void) {
    int i, k;
    packs_inv_hide();
    for (i = 0; i < NSLOTS; i++) {
        if (!sMap[i].mod[0] || sBot[i] || sStandIn[i])
            continue;
        if (sMap[i].base >= 0 && worn(FIRST + i)) {
            stand_in(i);
            continue;
        }
        for (k = 0; k < 4; k++) {
            uint8_t *at = &gMedapartInventory[k * MEDAPART_INV_STRIDE + (FIRST + i) * 2];
            sStash[i][2 * k] = at[0], sStash[i][2 * k + 1] = at[1];
            at[0] = at[1] = 0;
        }
        sStashed[i] = 1;
    }
}

void port_mods_inv_restore(void) {
    int i, k;
    packs_inv_restore();
    for (i = 0; i < NSLOTS; i++) {
        if (!sStashed[i])
            continue;
        for (k = 0; k < 4; k++) {
            uint8_t *at = &gMedapartInventory[k * MEDAPART_INV_STRIDE + (FIRST + i) * 2];
            at[0] = sStash[i][2 * k], at[1] = sStash[i][2 * k + 1];
        }
    }
}

void port_mods_dump(const char *path) {
    FILE *f = fopen(path, "w");
    int i, l = port_mod_lang_shown();
    if (!f)
        return;
    for (i = 0; i < NSLOTS; i++)
        if (sMap[i].mod[0])
        {
            fprintf(f, "%d %s %s %d %d %s\n", FIRST + i, sMap[i].mod, sMap[i].key, sMap[i].base,
                    port_bot_present(FIRST + i), sBot[i] ? bot_name(sBot[i], l, 0) : "-");
            if (sBot[i] && sBot[i]->form) { // what the battle uses for its Medachange (port_mods_form_*)
                const uint8_t *lg = port_mods_form_legs(FIRST + i);
                int k, d;
                fprintf(f, "%d medachange form %d can %d legs", FIRST + i, gNaviMedachange[FIRST + i],
                        port_mods_has_form(FIRST + i));
                for (k = 0; k < 6; k++)
                    fprintf(f, "%s%d", k ? "," : " ", lg ? lg[k] : -1);
                fprintf(f, " drives");
                for (d = 0; d < 3; d++)
                    for (k = 0; k < 11; k++) {
                        const uint8_t *dr = port_mods_form_drive(FIRST + i, d);
                        fprintf(f, "%s%d", d || k ? "," : " ", dr ? dr[k] : -1);
                    }
                fprintf(f, " mf %d,%d,%d", sBot[i]->drive_mf[0], sBot[i]->drive_mf[1], sBot[i]->drive_mf[2]);
                fprintf(f, "\n");
            }
        }
    fclose(f);
}
