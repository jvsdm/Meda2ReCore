// The PC's Medals past the game's 30 (constants/medals.h MEDALS_MAX). The C here defines the Medal list and the
// tables the game indexes by Medal id, so tools/native/build.py does not take them from the GBA ELF: they are bigger
// arrays of the PC, given the game's 30 at boot (port_medals_wide_init, from gPortRom_<name>: the image's own, the
// build's alias of the ELF symbol). A mod's Medals 030 on are written past them while its ruleset plays
// (port_mod_medals.c). gMedalNames stays the image's (the language's text writes its slots): medal_kind_name.
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "gba/types.h"
#include "config/expansion.h"
#include "structs.h"
#include "constants/medals.h"
#include "port_mods.h"
#include "port_mod_medals.h"
#include "port_medalia.h"

_Static_assert(PORT_MOD_MEDALS == MEDALS_MAX, "port_mod_medals.h and constants/medals.h disagree");

#define GAME 30 // the game's Medals

struct MedalData gMedals[MEDALS_MAX];
u8 gMedalRecords[MEDALS_MAX][16];
u8 gMedalMedaforceIds[MEDALS_MAX * 3];
const u8 *PTR32 gMedalSpriteGfx[MEDALS_MAX][5];
u8 gMedalIconTiles[MEDALS_MAX * 0x80];
u16 gCurrentMedalSlot;                                  // the image's is a byte
u16 gMedalShownSlot, gMedalShownMedal, gMedalLevelUpSlot; // see variables.h (MEDAL_SHOWN_ID ...)

extern const u32 gMedalNames[]; // the image's (by the game's id; +0x20: "Rokusho" / "Metabee")
extern const u8 gPortRom_gMedalRecords[], gPortRom_gMedalMedaforceIds[], gPortRom_gMedalIconTiles[];
extern const u8 *PTR32 const gPortRom_gMedalSpriteGfx[][5];

static const u8 *sNames[MEDALS_MAX]; // a mod's Medal's name (its kind on the screens), the game codes, 0xFE-ended
static const u8 kNoName[] = {0xFE};

void port_medals_wide_init(void) {
    memcpy(gMedalRecords, gPortRom_gMedalRecords, GAME * 16);
    memcpy(gMedalMedaforceIds, gPortRom_gMedalMedaforceIds, GAME * 3);
    memcpy(gMedalSpriteGfx, gPortRom_gMedalSpriteGfx, sizeof(gMedalSpriteGfx[0]) * GAME);
    memcpy(gMedalIconTiles, gPortRom_gMedalIconTiles, GAME * 0x80);
}

// Medal id's name: the game's (the language shown) or the one a mod set (port_medal_set_name), else empty
const u8 *medal_kind_name(u32 id) {
    if (id < GAME)
        return (const u8 *)(uintptr_t)gMedalNames[id];
    return id < MEDALS_MAX && sNames[id] ? sNames[id] : kNoName;
}

// ---------------------------------------------------------------- the save: slots 0-29 are in the game's SaveData,
// the rest in a block of the slot file after its 64 KB (port_save_medals): kMagic, then the slots, 64 bytes each.
static const u8 kMagic[16] = "MEDALS-WIDE-1";
_Static_assert(sizeof(kMagic) + (MEDALS_MAX - GAME) * sizeof(struct MedalData) <= PORT_SAVE_MEDALS_SIZE,
               "the Medal slots don't fit the save's block");

void port_medals_wide_save(u8 *blk) {
    if (!blk)
        return;
    memcpy(blk, kMagic, sizeof(kMagic));
    memcpy(blk + sizeof(kMagic), &gMedals[GAME], (MEDALS_MAX - GAME) * sizeof(struct MedalData));
    port_medalia_save(blk); // the 30 Medalias, further in the block
}

// Slots 30 on from blk; 0: a save from before them (no block): those slots stay empty, and the caller turns the
// team's "no Medal" (the game's 30) into MEDAL_NONE.
int port_medals_wide_load(const u8 *blk) {
    u32 i;
    port_medalia_load(blk);
    if (blk && !memcmp(blk, kMagic, sizeof(kMagic))) {
        memcpy(&gMedals[GAME], blk + sizeof(kMagic), (MEDALS_MAX - GAME) * sizeof(struct MedalData));
        return 1;
    }
    memset(&gMedals[GAME], 0, (MEDALS_MAX - GAME) * sizeof(struct MedalData));
    for (i = GAME; i < MEDALS_MAX; i++)
        gMedals[i].flags = i & MEDAL_ORDER_MASK;
    return 0;
}

// --image-dump's <file>.medals (tests): u32 MEDALS_MAX, then gMedals, gMedalRecords, gMedalMedaforceIds,
// gMedalSpriteGfx (u32 GBA addresses), gMedalIconTiles and each id's medal_kind_name (16 bytes, 0xFE-padded).
void port_medals_wide_dump(FILE *f) {
    u32 n = MEDALS_MAX, i, k;
    fwrite(&n, 4, 1, f);
    fwrite(gMedals, sizeof(gMedals), 1, f);
    fwrite(gMedalRecords, sizeof(gMedalRecords), 1, f);
    fwrite(gMedalMedaforceIds, sizeof(gMedalMedaforceIds), 1, f);
    for (i = 0; i < MEDALS_MAX; i++)
        for (k = 0; k < 5; k++) {
            u32 a = (u32)(uintptr_t)gMedalSpriteGfx[i][k];
            fwrite(&a, 4, 1, f);
        }
    fwrite(gMedalIconTiles, sizeof(gMedalIconTiles), 1, f);
    for (i = 0; i < MEDALS_MAX; i++) {
        u8 name[16];
        const u8 *s = medal_kind_name(i);
        memset(name, 0xFE, sizeof(name));
        for (k = 0; k < sizeof(name) && s[k] != 0xFE; k++)
            name[k] = s[k];
        fwrite(name, sizeof(name), 1, f);
    }
}

void port_medal_set_name(u32 id, const u8 *name) {
    if (id >= GAME && id < MEDALS_MAX)
        sNames[id] = name;
}
