// The rulesets (tools/native/rulesets.py -> build_native/rulesets.c; platform/pc/port_rulesets.c).
#ifndef PORT_RULESETS_H
#define PORT_RULESETS_H
#include <stdint.h>

// One fixed encounter of an added bot: a copy of the game's group from_group with enemy `record` swapped for bot
// (its medal levels, when given), drawn from story phase min_phase on; chance > 0: a rare one (its own % each time).
struct PortExtraPlan {
    uint16_t from_group;
    uint8_t record;
    uint16_t bot;
    uint8_t nlevels;
    uint8_t levels[3];
    uint8_t min_phase, chance;
};

struct PortRuleset {
    uint8_t available; // this image can play it (its bots are there; KABUTO / KUWAGATA: their scripts)
    uint8_t image;     // the image's own tables (the Expanded build's, data/encounters_new.json)
    uint8_t version;   // KABUTO / KUWAGATA: the version's own game (scripts, shop, random encounters)
    const uint8_t *scripts;      // its map scripts (gMapScripts' layout), NULL = the image's
    const uint8_t (*areas)[5];   // area, its 4 random encounter groups: where they differ from the image's
    uint8_t nareas;
    uint8_t percent;   // chance (%) a random battle comes from the area's extra list
    uint16_t count;
    const struct PortExtraPlan *plan;
    const uint16_t *first; // [area]..[area + 1]: the area's part of list
    const uint16_t *list;
};

// kabuto, kuwagata, 2core, shingata, navi, expanded (src/menu/save_slots.c's order)
extern const struct PortRuleset gPortRulesets[6];

// The Expanded plan's groups (data/encounters_new.json), each with its bot's key ("pack/name") and its areas
// (gPortPlanAllAreas[gPortPlanAllFirst[i]..gPortPlanAllFirst[i + 1]]): a mod's ruleset adds some by key.
extern const int gPortPlanAllCount;
extern const struct PortExtraPlan gPortPlanAll[];
extern const char *const gPortPlanAllKeys[];
extern const uint16_t gPortPlanAllFirst[];
extern const uint8_t gPortPlanAllAreas[];

// The rulesets offered: the six above, then the mods' (key "mod:<mod id>:<its key>", from the mods on).
int port_ruleset_count(void);
const char *port_ruleset_key(int i);
struct PortModRuleset;
const struct PortModRuleset *port_ruleset_mod(const char *rs); // a mod ruleset of a mod that is on, or NULL
const char *port_ruleset_desc(const char *rs); // a mod ruleset's description (UTF-8, "|" a line break), else NULL
int port_ruleset_is_mod(const char *rs);
// shop * 4 + slot of the project's shop changes (data/story/shops.json): back to the game's in a version ruleset
extern const uint8_t gPortShopRevert[];
extern const int gPortShopRevertCount;

// NEW GAME+ (tools/native/rulesets.py from <tree>/ngplus.json): floor per tier (1-3 Tinpets, 4 = post-game), whether
// the image has the NG+ tables (../Medabots/tools/ngplus_build.py), the Expanded's extra records per tier, and the
// story phase a save must reach to start a NEW GAME+ from it
extern const uint8_t gPortNGPlusFloor[5];
extern const int gPortNGPlusAvailable;
extern const int gPortNGPlusExtraCount;
extern const int gPortNGPlusPostgamePhase;

#endif
