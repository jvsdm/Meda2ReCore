// The ruleset of the slot being played (port_save.c's port_ruleset) as the game asks for it: what this image can
// play, the fixed encounters of the added bots (src/battle/prebattle.c) and the Medachange (src/battle/battle_bots.c).
// The tables come from tools/native/rulesets.py (build_native/rulesets.c); the Expanded one is the image's own.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port_mod_events.h"
#include "port_rulesets.h"
#include "port_packs.h"
#include "port_mods.h"
const char *port_ui_lang_code(void); // port_text.c
#include "config/expansion.h" // EXP_ENCOUNTER_EXTRA: the image has the added bots' lists (Expanded only)

extern const uint8_t *PTR32 const gEncounterSetups[]; // the image's encounter groups (0x28 bytes each)
const char *port_ruleset(void);                 // port_save.c
int port_ngplus(void);                          // port_save.c
extern const uint8_t *PTR32 const gEncounterSetupsNGPlus[];     // NEW GAME+ tables (../Medabots/tools/ngplus_build.py)
extern const uint8_t *PTR32 const gEncounterSetupsNGPlusTier[]; // [tier - 1][256]
extern const uint8_t gNGPlusPhaseTier[16];
extern const uint8_t gExtraEncounterSetupsNGPlus[];       // [tier - 1][gPortNGPlusExtraCount][0x28]
#if EXP_ENCOUNTER_EXTRA
extern const uint16_t gAreaExtraFirst[], gAreaExtraList[];
extern const uint8_t gExtraEncounterPercent, gExtraEncounterMinPhase[], gExtraEncounterChance[];
#endif

int gPortModEncAlways; // --mod-encounter-always (tests): the mods' encounters at 100%

static const char *const kKeys[6] = {"kabuto", "kuwagata", "2core", "shingata", "navi", "expanded"};
// CUSTOM: the seventh ruleset of the list, 2CORE's tables with the mods that are on (port_mod_applies)
#define CUSTOM "custom"
#define CUSTOM_BASE 2

// ---------------------------------------------------------------- the mods' rulesets (docs/MODS.md, "rulesets")
int port_ruleset_is_mod(const char *rs) {
    return rs && !strncmp(rs, "mod:", 4);
}

// The mod ruleset rs ("mod:<mod id>:<key>") of a mod that is on, or NULL.
static const struct PortModRuleset *mod_ruleset(const char *rs);
const struct PortModRuleset *port_ruleset_mod(const char *rs) {
    return mod_ruleset(rs);
}

static const struct PortModRuleset *mod_ruleset(const char *rs) {
    int i, k;
    if (!port_ruleset_is_mod(rs))
        return NULL;
    for (i = 0; i < gPortModCount; i++)
        for (k = 0; gPortMods[i].enabled && k < gPortMods[i].ruleset_count; k++)
            if (!strcmp(gPortMods[i].rulesets[k].full, rs))
                return &gPortMods[i].rulesets[k];
    return NULL;
}

int port_ruleset_count(void) {
    int i, n = 7; // the game's six, CUSTOM
    for (i = 0; i < gPortModCount; i++)
        n += gPortMods[i].enabled ? gPortMods[i].ruleset_count : 0;
    return n;
}

const char *port_ruleset_key(int k) {
    int i;
    if (k < 6)
        return kKeys[k < 0 ? 5 : k];
    if (k == 6)
        return CUSTOM;
    k -= 7;
    for (i = 0; i < gPortModCount; i++) {
        if (!gPortMods[i].enabled)
            continue;
        if (k < gPortMods[i].ruleset_count)
            return gPortMods[i].rulesets[k].full;
        k -= gPortMods[i].ruleset_count;
    }
    return kKeys[5];
}

// A mod ruleset's name (the RULES screen, the slot's lines): NULL for the game's (port_save.c names those).
const char *port_ruleset_mod_name(const char *rs) {
    const struct PortModRuleset *m = mod_ruleset(rs);
    int l = port_mod_lang_shown();
    if (!m)
        return port_ruleset_is_mod(rs) ? strrchr(rs, ':') + 1 : NULL;
    return m->name[l] ? m->name[l] : m->name[0];
}

const char *port_ruleset_desc(const char *rs) {
    const struct PortModRuleset *m = mod_ruleset(rs);
    int l = port_mod_lang_shown();
    return !m ? NULL : m->desc[l] ? m->desc[l] : m->desc[0];
}

static int ruleset_index(const char *rs) {
    int i;
    const struct PortModRuleset *m = mod_ruleset(rs);
    if (m)
        return m->base; // its base's scripts, Medachange, pack
    if (rs && !strcmp(rs, CUSTOM))
        return CUSTOM_BASE;
    for (i = 0; i < 6; i++)
        if (rs && !strcmp(rs, kKeys[i]))
            return i;
    return 5; // none (one save, --save): the Expanded
}

// The pack a ruleset's bots come from (SHINGATA, NAVI; a mod's: its base's), or NULL.
const char *port_ruleset_pack(const char *rs) {
    const struct PortModRuleset *m = mod_ruleset(rs);
    if (m)
        rs = kKeys[m->base];
    return rs && !strcmp(rs, "shingata") ? "shingata" : rs && !strcmp(rs, "navi") ? "navi" : NULL;
}

int port_ruleset_available(const char *rs) {
    int i = ruleset_index(rs);
    const char *pack = port_ruleset_pack(rs);
    if (port_ruleset_is_mod(rs))
        return mod_ruleset(rs) && gPortRulesets[i].available && (!pack || port_pack_present(pack));
    if (rs && !strcmp(rs, CUSTOM))
        return gPortRulesets[CUSTOM_BASE].available;
    return rs && !strcmp(rs, kKeys[i]) && gPortRulesets[i].available && (!pack || port_pack_present(pack));
}

// A mod ruleset as the game plays it: its base's, the base's plan plus every Expanded group of its bots.
static struct PortRuleset sModRs;
static char sModRsKey[64];
static struct PortExtraPlan *sModPlan;
static uint16_t sModFirst[257], *sModList;

static int sModDirty; // the records of port_ruleset_encounters to build again (another mod ruleset)

static const struct PortRuleset *mod_current(const struct PortModRuleset *m) {
    const struct PortRuleset *base = &gPortRulesets[m->base];
    int a, i, k, n = 0, count = m->total ? 0 : base->count, room = m->total ? 0 : base->first[256];
    uint16_t *plan_of = NULL; // gPortPlanAll index -> its index in the plan, or 0xFFFF
    if (!strcmp(sModRsKey, m->full))
        return &sModRs;
    if (!base->first || !base->plan)
        return base; // no data for its base in this image
    plan_of = malloc(sizeof(*plan_of) * (gPortPlanAllCount + 1));
    if (!plan_of)
        return base;
    for (i = 0; i < gPortPlanAllCount; i++) { // the groups of its bots (every group of each key)
        int want = 0;
        for (k = 0; k < m->nbots; k++)
            want |= !strcmp(gPortPlanAllKeys[i], gPortPlanAllKeys[m->bots[k]]);
        plan_of[i] = want ? (uint16_t)count++ : 0xFFFF;
        room += want ? gPortPlanAllFirst[i + 1] - gPortPlanAllFirst[i] : 0;
    }
    free(sModPlan), free(sModList);
    sModPlan = malloc(sizeof(*sModPlan) * (count + 1));
    sModList = malloc(sizeof(*sModList) * (room + 1));
    if (!sModPlan || !sModList) {
        free(plan_of);
        sModRsKey[0] = 0;
        return base;
    }
    if (count && !m->total && base->count)
        memcpy(sModPlan, base->plan, sizeof(*sModPlan) * base->count);
    for (i = 0; i < gPortPlanAllCount; i++)
        if (plan_of[i] != 0xFFFF)
            sModPlan[plan_of[i]] = gPortPlanAll[i];
    for (a = 0; a < 256; a++) { // each area: the base's groups, then the added ones there
        sModFirst[a] = (uint16_t)n;
        for (i = base->first[a]; !m->total && i < base->first[a + 1]; i++)
            sModList[n++] = base->list[i];
        for (i = 0; i < gPortPlanAllCount; i++)
            for (k = gPortPlanAllFirst[i]; plan_of[i] != 0xFFFF && k < gPortPlanAllFirst[i + 1]; k++)
                if (gPortPlanAllAreas[k] == a)
                    sModList[n++] = plan_of[i];
    }
    sModFirst[256] = (uint16_t)n;
    free(plan_of);
    sModRs = *base;
    sModRs.count = (uint16_t)count, sModRs.plan = sModPlan, sModRs.first = sModFirst, sModRs.list = sModList;
    sModRs.available = 1;
    snprintf(sModRsKey, sizeof(sModRsKey), "%s", m->full);
    sModDirty = 1;
    return &sModRs;
}

static const struct PortRuleset *current(void) {
    const struct PortModRuleset *m = mod_ruleset(port_ruleset());
    return m ? mod_current(m) : &gPortRulesets[ruleset_index(port_ruleset())];
}

// The fixed encounter groups of the added bots the slot's ruleset has (its log line, the tests): -1 the image's own.
int port_ruleset_groups(void) {
    const struct PortRuleset *rs = current();
    return rs->image ? -1 : rs->count;
}

// The map scripts (src/field/field_update.c): KABUTO / KUWAGATA their own, else the image's.
const uint8_t *port_map_scripts(const uint8_t *image) {
    const struct PortRuleset *rs = current();
    const uint8_t *base = rs->scripts ? rs->scripts : image;
    const uint8_t *mod = port_mod_events_block(port_ruleset(), base); // a mod's ruleset: its scripts over them
    return mod ? mod : base;
}

// An area's 4 random encounter groups (src/battle/prebattle.c): KABUTO the Metabee's where they differ.
const uint8_t *port_area_encounters(uint32_t area, const uint8_t *image) {
    const struct PortRuleset *rs = current();
    int i;
    for (i = 0; i < rs->nareas; i++)
        if (rs->areas[i][0] == area)
            return &rs->areas[i][1];
    return image;
}

// A shop slot (src/shop/shop_list.c): in KABUTO / KUWAGATA the project's changes go back to the game's stock.
uint16_t port_shop_stock(uint32_t index, uint16_t image) {
    extern const uint8_t gShopStock[];
    int i;
    if (!current()->version)
        return image;
    for (i = 0; i < gPortShopRevertCount; i++)
        if (gPortShopRevert[i] == index)
            return gShopStock[index] == 0xFF ? 0xFFFF : gShopStock[index];
    return image;
}

// The version's own Medabot (src/cutscene/medabots_weekly.c's lecture): Metabee (0x2B) in KABUTO, else the image's
// Rokusho (0x2A).
uint8_t port_version_bot(void) {
    const struct PortModRuleset *m = mod_ruleset(port_ruleset());
    // a mod ruleset's start team: its first head, when the Weekly has frames for it (the Metabee, the Rokusho)
    if (m && m->start.nteam && (m->start.team[0].parts[0] == 0x2A || m->start.team[0].parts[0] == 0x2B))
        return (uint8_t)m->start.team[0].parts[0];
    return ruleset_index(port_ruleset()) == 0 ? 0x2B : 0x2A;
}

// Medachange (the Medarot Navi's forms): NAVI and the Expanded.
int port_ruleset_medachange(void) {
    int i = ruleset_index(port_ruleset());
    return i == 4 || i == 5;
}

// NEW GAME+: the tier (1-3 Tinpets, 4 = post-game) of a story phase.
static int ngplus_tier(uint32_t story_phase) {
    return gNGPlusPhaseTier[story_phase & 15];
}

// The setup of battle id (src/battle/prebattle.c): the image's; in a NEW GAME+ slot the NG+ one, a story battle
// (fixed) resolved for its point in the story, a random one for the tier of the current story phase.
const uint8_t *port_encounter_setup(uint32_t id, int fixed, uint32_t story_phase, const uint8_t *image) {
    if (!port_ngplus())
        return image;
    id &= 0xFF;
    return fixed ? gEncounterSetupsNGPlus[id] : gEncounterSetupsNGPlusTier[256 * (ngplus_tier(story_phase) - 1) + id];
}

// A mod's random encounters (src/battle/prebattle.c rolls each chance): the area's first group (as this ruleset and
// NEW GAME+ tier have it) is the mould, its first opponent becomes the mod bot at the mod's level (in NEW GAME+ at
// least the tier's floor).
extern const uint8_t gPortAreaRandomEncounters[][4]; // port_mod_maps.c: the table the game reads (areas 0-254)
#define gAreaRandomEncounters gPortAreaRandomEncounters
static uint8_t sModRecs[64][0x28];

int port_mod_encounter_groups(uint32_t area, uint32_t story_phase, const uint8_t **groups, uint8_t *chance, int max) {
    uint16_t bots[64];
    const struct PortModEncounter *enc[64];
    int n = port_mods_encounters((int)area, (int)story_phase, bots, enc, max < 64 ? max : 64), k;
    int tier = port_ngplus() ? ngplus_tier(story_phase) : 0;
    uint8_t g;
    if (!n)
        return 0;
    g = port_area_encounters(area, gAreaRandomEncounters[area])[0];
    for (k = 0; k < n; k++) {
        uint8_t *rec = sModRecs[k];
        int level = enc[k]->level;
        memcpy(rec, port_encounter_setup(g, 0, story_phase, gEncounterSetups[g]), 0x28);
        memset(rec + 4, bots[k] & 0xFF, 4);
        rec[4 + 11] = (uint8_t)(bots[k] >> 8);
        if (tier && level < gPortNGPlusFloor[tier])
            level = gPortNGPlusFloor[tier];
        if (level)
            rec[4 + 5] = (uint8_t)level;
        groups[k] = rec;
        chance[k] = (uint8_t)(gPortModEncAlways ? 100 : enc[k]->chance);
    }
    return n;
}

#define MAX_EXTRA 256
static uint8_t sRecs[MAX_EXTRA][0x28], sPhase[MAX_EXTRA], sChance[MAX_EXTRA];
static int sBuilt = -1;

// The ruleset's fixed encounters (prebattle.c): 0 = the image's own tables (gExtraEncounterSetups...); 1 = these.
int port_ruleset_encounters(const uint8_t **setups, const uint16_t **first, const uint16_t **list, uint8_t *percent,
                            const uint8_t **phase, const uint8_t **chance, uint32_t story_phase) {
    const struct PortRuleset *rs = current();
    int r = rs == &sModRs ? 7 : ruleset_index(port_ruleset()); // a mod ruleset: its own records
    int i, j;
    if (rs == &sModRs && sModDirty)
        sBuilt = -1, sModDirty = 0;
    int tier = port_ngplus() ? ngplus_tier(story_phase) : 0;
    static const uint16_t none[257];
    if (rs->image) {
        if (!tier)
            return 0;
#if EXP_ENCOUNTER_EXTRA
        // NEW GAME+ in the Expanded: the image's lists, its records resolved for this tier
        *setups = gExtraEncounterSetupsNGPlus + 0x28 * gPortNGPlusExtraCount * (tier - 1);
        *first = gAreaExtraFirst, *list = gAreaExtraList, *percent = gExtraEncounterPercent;
        *phase = gExtraEncounterMinPhase, *chance = gExtraEncounterChance;
        return 1;
#else
        return 0; // a CORE image has no added bots' lists: its own tables
#endif
    }
    if (!rs->first) { // no data for it (not offered): no added bots
        *setups = sRecs[0], *first = none, *list = none, *percent = 0, *phase = sPhase, *chance = sChance;
        return 1;
    }
    if (sBuilt != r * 8 + tier) { // the records, as tools/decomp_expand.py makes them; NEW GAME+: from the tier's
                                  // group (already its size and floor), levels at least the floor
        for (i = 0; i < rs->count && i < MAX_EXTRA; i++) {
            const struct PortExtraPlan *p = &rs->plan[i];
            uint8_t *rec = sRecs[i];
            memcpy(rec, tier ? gEncounterSetupsNGPlusTier[256 * (tier - 1) + p->from_group]
                             : gEncounterSetups[p->from_group], 0x28);
            memset(rec + 4 + 12 * p->record, p->bot & 0xFF, 4);
            rec[4 + 12 * p->record + 11] = (uint8_t)(p->bot >> 8);
            for (j = 0; j < p->nlevels && j < 3 && j < rec[2]; j++)
                rec[4 + 12 * j + 5] = tier && p->levels[j] < gPortNGPlusFloor[tier] ? gPortNGPlusFloor[tier]
                                                                                    : p->levels[j];
            sPhase[i] = p->min_phase;
            sChance[i] = p->chance;
        }
        sBuilt = r * 8 + tier;
    }
    *setups = sRecs[0], *first = rs->first, *list = rs->list, *percent = rs->percent;
    *phase = sPhase, *chance = sChance;
    return 1;
}
