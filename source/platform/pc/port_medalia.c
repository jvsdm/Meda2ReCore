// Medalia (port_medalia.h). The 30 held live here and in a block of the slot file (after the wide Medals, at
// PORT_SAVE_MEDALIA_OFS of port_save_medals); a Medal's slots in MedalData.filler30[1..3]. The log lines
// ("port: medalia: ...") are for the tests.
#include <stdio.h>
#include <string.h>
#include "gba/types.h"
#include "config/expansion.h"
#include "structs.h"
#include "constants/medals.h"
#include "port_mods.h"
#include "port_rulesets.h"
#include "port_medalia.h"

const char *port_ruleset(void); // port_save.c

const char *const gPortMedaliaTypes[8] = {"strike", "berserk", "shoot", "aim", "defend", "heal", "support",
                                          "interrupt"};

extern struct MedalData gMedals[];

static struct PortMedalia sHeld[PORT_MEDALIA_MAX];

static const u8 kMagic[16] = "MEDALIA-1";
_Static_assert(PORT_SAVE_MEDALIA_OFS + sizeof(kMagic) + sizeof(sHeld) <= PORT_SAVE_MEDALS_SIZE,
               "the Medalia block doesn't fit the save's wide block");

int port_medalia_on(void) {
    const struct PortModRuleset *r = port_ruleset_mod(port_ruleset());
    return r && r->medalia;
}

int port_medalia_type_of(const char *name) {
    int i;
    for (i = 0; i < 8; i++)
        if (!strcmp(name, gPortMedaliaTypes[i]))
            return i;
    return -1;
}

// The slot's Medalia (1-30) if it holds one, else 0
static u32 slot_medalia(const struct MedalData *m, u32 s) {
    u32 n = m->filler30[1 + s];
    return n >= 1 && n <= PORT_MEDALIA_MAX && sHeld[n - 1].present ? n : 0;
}

// The highest level of a Medalia of type in the Medal's slots; -1 none
static int best_of(const struct MedalData *m, u32 type) {
    int best = -1;
    u32 s, n;
    for (s = 0; s < PORT_MEDALIA_SLOTS; s++)
        if ((n = slot_medalia(m, s)) && sHeld[n - 1].type == type && sHeld[n - 1].level > best)
            best = sHeld[n - 1].level;
    return best;
}

u32 port_medalia_skill(const struct MedalData *m, u32 type, u32 own, u32 rec) {
    int best;
    if (rec > 2 || type > 7 || !port_medalia_on())
        return own;
    best = best_of(m, type);
    if (best < 0)
        return own;
    fprintf(stderr, "port: medalia: success bot %u type %u own %u medalia %d\n", rec, type, own, best);
    return (u32)best > own ? (u32)best : own;
}

u32 port_medalia_own_double(const struct MedalData *m, u32 type, u32 own) {
    if (type > 7 || !port_medalia_on())
        return 0;
    return best_of(m, type) > (int)own;
}

void port_medalia_grow(const struct MedalData *m, u32 type, u32 own, u32 rec, u32 own_double) {
    u32 s, n;
    if (type > 7 || !port_medalia_on())
        return;
    for (s = 0; s < PORT_MEDALIA_SLOTS; s++) {
        struct PortMedalia *d;
        if (!(n = slot_medalia(m, s)) || sHeld[n - 1].type != type)
            continue;
        d = &sHeld[n - 1];
        if (d->level >= PORT_MEDALIA_LEVEL_MAX)
            continue;
        d->exp += d->level < own ? 2 : 1;
        while (d->exp >= PORT_MEDALIA_EXP_LEVEL && d->level < PORT_MEDALIA_LEVEL_MAX)
            d->exp -= PORT_MEDALIA_EXP_LEVEL, d->level++;
        if (d->level >= PORT_MEDALIA_LEVEL_MAX)
            d->exp = 0;
        fprintf(stderr, "port: medalia: grow %u type %u level %u exp %u%s\n", rec, type, d->level, d->exp,
                own_double ? " own double" : "");
    }
}

int port_mod_battle_prize(int *type, int *level); // port_mod_battles.c

// After a won Robattle: the battle's Medalia prize, if it has one
void port_medalia_battle_won(void) {
    int type, level;
    if (port_medalia_on() && port_mod_battle_prize(&type, &level))
        port_medalia_give((u32)type, (u32)level);
}

void port_medalia_clear(void) {
    memset(sHeld, 0, sizeof(sHeld));
}

int port_medalia_give(u32 type, u32 level) {
    int i;
    if (type > 7)
        return 0;
    for (i = 0; i < PORT_MEDALIA_MAX; i++)
        if (!sHeld[i].present) {
            sHeld[i].present = 1;
            sHeld[i].type = (u8)type;
            sHeld[i].level = (u8)(level > PORT_MEDALIA_LEVEL_MAX ? PORT_MEDALIA_LEVEL_MAX : level);
            sHeld[i].exp = 0;
            fprintf(stderr, "port: medalia: given %d type %u level %u\n", i + 1, type, sHeld[i].level);
            return i + 1;
        }
    fprintf(stderr, "port: medalia: full, type %u not given\n", type);
    return 0;
}

int port_medalia_equip(u32 medal, u32 slot, u32 n) {
    u32 i, s;
    if (medal >= MEDALS_MAX || slot >= PORT_MEDALIA_SLOTS || n > PORT_MEDALIA_MAX || (n && !sHeld[n - 1].present))
        return 0;
    if (n)
        for (i = 0; i < MEDALS_MAX; i++)
            for (s = 0; s < PORT_MEDALIA_SLOTS; s++)
                if (gMedals[i].filler30[1 + s] == n)
                    gMedals[i].filler30[1 + s] = 0;
    gMedals[medal].filler30[1 + slot] = (u8)n;
    return 1;
}

int port_medalia_free_slot(u32 medal) {
    u32 s;
    for (s = 0; medal < MEDALS_MAX && s < PORT_MEDALIA_SLOTS; s++)
        if (!slot_medalia(&gMedals[medal], s))
            return (int)s;
    return -1;
}

const struct PortMedalia *port_medalia_get(u32 n) {
    return n >= 1 && n <= PORT_MEDALIA_MAX && sHeld[n - 1].present ? &sHeld[n - 1] : NULL;
}

int port_medalia_info(u32 n, u32 *type, u32 *level) {
    const struct PortMedalia *d = port_medalia_get(n);
    if (!d)
        return 0;
    *type = d->type;
    *level = d->level;
    return 1;
}

int port_medalia_holder(u32 n) {
    u32 i, s;
    for (i = 0; n && i < MEDALS_MAX; i++)
        if (gMedals[i].flags & MEDAL_FLAG_OWNED)
            for (s = 0; s < PORT_MEDALIA_SLOTS; s++)
                if (gMedals[i].filler30[1 + s] == n)
                    return (int)i;
    return -1;
}

int port_medalia_in_medal(u32 medal) {
    u32 s;
    int c = 0;
    for (s = 0; medal < MEDALS_MAX && s < PORT_MEDALIA_SLOTS; s++)
        c += slot_medalia(&gMedals[medal], s) != 0;
    return c;
}

int port_medalia_count(void) {
    int i, c = 0;
    for (i = 0; i < PORT_MEDALIA_MAX; i++)
        c += sHeld[i].present;
    return c;
}

void port_medalia_save(u8 *blk) {
    if (!blk)
        return;
    memcpy(blk + PORT_SAVE_MEDALIA_OFS, kMagic, sizeof(kMagic));
    memcpy(blk + PORT_SAVE_MEDALIA_OFS + sizeof(kMagic), sHeld, sizeof(sHeld));
}

// A save from before Medalia (no block, 0xFF): none held
void port_medalia_load(const u8 *blk) {
    if (blk && !memcmp(blk + PORT_SAVE_MEDALIA_OFS, kMagic, sizeof(kMagic)))
        memcpy(sHeld, blk + PORT_SAVE_MEDALIA_OFS + sizeof(kMagic), sizeof(sHeld));
    else
        port_medalia_clear();
}
