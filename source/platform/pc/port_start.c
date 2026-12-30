// A mod ruleset's "start" (port_start.h).
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "port_game.h"
#include "constants/game_states.h"
#include "constants/field_sprites.h"
#include "constants/map_objects.h"
#include "inventory/inventory.h"
#include "constants/medals.h"
#include "constants/medaparts.h"
#include "port_medalia.h"
#include "port_bots.h"
#include "port_mods.h"
#include "port_rulesets.h"
#include "port_mod_maps.h"
#include "port_start.h"

const char *port_ruleset(void); // port_save.c: the open save's ruleset

static int sPendingScene = -1, sWalked;
static int sNameFirst, sTyped;
static uint8_t sTypedName[16];

int port_field_scene_result(void) {
    return gFieldState.sceneResult;
}

static int sPlay;
static struct PortModStart sPlayStart;

void port_start_playtest(int area, int x, int y) {
    sPlay = 1;
    sPlayStart.area = area, sPlayStart.x = x, sPlayStart.y = y;
}

const struct PortModStart *port_start(void) {
    const struct PortModRuleset *m = port_ruleset_mod(port_ruleset());
    if (sPlay) { // --playtest: the ruleset's start (team, name, sheet) at the place given, no name entry, no scene
        int area = sPlayStart.area, x = sPlayStart.x, y = sPlayStart.y;
        if (m && m->start.on)
            sPlayStart = m->start;
        else
            memset(&sPlayStart, 0, sizeof(sPlayStart)), sPlayStart.sheet = -1, sPlayStart.dir = 1;
        sPlayStart.on = 1;
        sPlayStart.area = area, sPlayStart.x = x, sPlayStart.y = y;
        sPlayStart.name_entry = 0;
        sPlayStart.scene = -1;
        return &sPlayStart;
    }
    return m && m->start.on ? &m->start : NULL;
}

void port_field_run_script(int id) {
    int i, obj = 0;
    for (i = 0; i < 64; i++)
        if ((gFieldWork.objects[i].event & MAP_OBJ_EVENT_ID_MASK) == id)
            obj = i;
    gFieldWork.script_running = 1;
    gFieldWork.last_script_id = gFieldWork.script_id = (u16)id;
    gFieldWork.cmd_busy = 0;
    gFieldWork.script_pos = 0;
    gFieldWork.script_object = (u8)obj;
    gSpriteEntries[47].work[FIELD_SPR_SCRIPT_FLAG] = 1;
}

int port_start_has_team(void) {
    const struct PortModStart *st = port_start();
    return st && st->nteam;
}

// The slot of gMedals holding Medal id, or -1
static int owned_medal(int id) {
    int i;
    for (i = 0; i < MEDALS_MAX; i++)
        if ((gMedals[i].flags & MEDAL_FLAG_OWNED) && medal_id(&gMedals[i]) == id)
            return i;
    return -1;
}

static void give_medal(int id) {
    const u8 *name;
    int slot, k;
    if (owned_medal(id) >= 0) // the game owns a Medal once (a NEW GAME+'s may already be there)
        return;
    if (id >= 30 && medal_kind_name(id)[0] == 0xFE) { // a new Medal the ruleset's mod has no medals/NNN.json of
        fprintf(stderr, "port: start: Medal %03d is not one of the mod's: left out\n", id);
        return;
    }
    medal_add_by_id((u32)id);
    slot = owned_medal(id);
    if (slot < 0)
        return;
    if (gMedals[slot].level < 1) { // medal_new_level is the others' middle: 0 with no Medal yet; a start's is level 1
        gMedals[slot].level = 1;
        gMedals[slot].nextLevelExp = 2 * 100;
    }
    // its default name, as the new-Medal name entry offers it (name_entry.c mode 1: Kuwagata/Kabuto take
    // "Rokusho"/"Metabee", the others their Medal's name)
    name = id <= 1 ? (const u8 *)(uintptr_t)gMedalNames[id + 0x20] : medal_kind_name(id);
    for (k = 0; k < 14; k++)
        gMedals[slot].name[k] = 0xFE;
    for (k = 0; k < 13 && name[k] != 0xFE && name[k] != 0xFF; k++)
        gMedals[slot].name[k] = name[k];
}

// The team, Medals and Medaparts of the start (new_game_init cleared them; a NEW GAME+'s hand-over is in already)
static void give_start_items(const struct PortModStart *st) {
    int i, k, n;
    for (i = 0, n = 0; i < st->nteam; i++) {
        struct PortModStartBot mb = st->team[i];
        const struct PortModStartBot *b = &mb;
        struct TeamSlot *t = &gTeamSlots[n];
        int slot;
        if (mb.mod_bot[0]) { // a bot of the mod: the slot it has in this save
            int id = port_mods_slot_of(mb.mod_bot);
            if (id < 0) {
                fprintf(stderr, "port: start team[%d]: the mod's bot %s has no slot: left out\n", i, mb.mod_bot);
                continue;
            }
            mb.parts[0] = mb.parts[1] = mb.parts[2] = mb.parts[3] = id;
        }
        if (!port_bot_present(b->parts[0]) || !port_bot_present(b->parts[1]) || !port_bot_present(b->parts[2]) ||
            !port_bot_present(b->parts[3])) {
            fprintf(stderr, "port: start team[%d]: a part's bot is not here (its pack is off): left out\n", i);
            continue;
        }
        if (b->medal >= 30 && medal_kind_name(b->medal)[0] == 0xFE) {
            fprintf(stderr, "port: start team[%d]: Medal %03d is not one of the mod's: left out\n", i, b->medal);
            continue;
        }
        n++;
        give_medal(b->medal);
        slot = owned_medal(b->medal);
        if (slot >= 0)
            gMedals[slot].flags |= MEDAL_FLAG_IN_MEDABOT;
        t->state = 3;
        t->gender = (u8)port_part_female(b->parts[0], 0);
        team_set_medal(t, b->medal); // TeamSlot.medal is the Medal id (constants/medals.h), as give_starter_medabot
        t->head = (medapart_id_t)b->parts[0];
        t->rightArm = (medapart_id_t)b->parts[1];
        t->leftArm = (medapart_id_t)b->parts[2];
        t->legs = (medapart_id_t)b->parts[3];
        for (k = 0; k < 4; k++) { // owned (byte 0) and in use (byte 1): spare = owned - in use
            u8 *inv = &gMedapartInventory[k * MEDAPART_INV_STRIDE + b->parts[k] * 2];
            if (inv[0] < 99)
                inv[0]++, inv[1]++;
        }
    }
    for (i = 0; i < st->nmedals; i++)
        give_medal(st->medals[i]);
    for (i = 0; i < st->nmedalias; i++) { // Medalia: held, and in the Medal's first free slot if it names one
        int n = port_medalia_give((u32)st->medalia_type[i], (u32)st->medalia_level[i]), slot, s;
        if (!n || st->medalia_medal[i] < 0)
            continue;
        slot = owned_medal(st->medalia_medal[i]);
        if (slot < 0 || (s = port_medalia_free_slot((u32)slot)) < 0) {
            fprintf(stderr, "port: start medalias[%d]: Medal %d not held or no free slot: not equipped\n", i,
                    st->medalia_medal[i]);
            continue;
        }
        port_medalia_equip((u32)slot, (u32)s, (u32)n);
    }
    for (i = 0; i < st->nparts; i++) {
        int bot = st->part_mod_bot[i][0] ? port_mods_slot_of(st->part_mod_bot[i]) : st->part_bot[i];
        if (bot < 0) {
            fprintf(stderr, "port: start parts[%d]: the mod's bot %s has no slot: left out\n", i, st->part_mod_bot[i]);
            continue;
        }
        for (k = 0; k < 4; k++)
            if (st->part_kind[i] < 0 || st->part_kind[i] == k)
                medapart_add_quantity((medapart_id_t)bot, (u8)k, 1);
    }
    if (!st->nteam && !st->nmedals && !st->nparts)
        return;
    fprintf(stderr, "port: start team");
    for (i = 0; i < 3; i++) // what the game holds now
        fprintf(stderr, " [%u %u %u %u %u %u]", gTeamSlots[i].state,
                team_medal(&gTeamSlots[i]) == MEDAL_NONE ? 30u : team_medal(&gTeamSlots[i]), gTeamSlots[i].head,
                gTeamSlots[i].rightArm, gTeamSlots[i].leftArm, gTeamSlots[i].legs);
    fprintf(stderr, ", medals");
    for (i = 0; i < MEDALS_MAX; i++)
        if (gMedals[i].flags & MEDAL_FLAG_OWNED)
        {
            int k;
            fprintf(stderr, " %u%s:", medal_id(&gMedals[i]), gMedals[i].flags & MEDAL_FLAG_IN_MEDABOT ? "*" : "");
            for (k = 0; k < 14 && gMedals[i].name[k] != 0xFE; k++)
                fprintf(stderr, "%02x", gMedals[i].name[k]);
        }
    fprintf(stderr, "\n");
}

u32 area_map_size(AreaId area, u8 which); // src/field/map_objects.c

// field_load_area_tiles' origin of an area: a map under 15 x 10 tiles (16 px) is centred on the screen
static int start_origin(int area, int which) {
    int n = (int)(area_map_size((AreaId)area, (u8)which) >> 1), screen = which ? 10 : 15;
    return n < screen ? (screen - n) * 8 : 0;
}

void port_start_new_game(void) {
    static const char *const kDirs[] = {"north", "south", "west", "east"};
    const struct PortModStart *st = port_start();
    int i;
    sPendingScene = -1;
    sWalked = 0;
    if (!st)
        return;
    if (st->area >= 0) { // FIELD_SET_AREA also writes warp_unused0/1 (the id's high byte and its mark): the new
        FIELD_SET_AREA(st->area); // game's 0xE, 7 there do not stay
        // tile*16 + the area's origin, as warps and the lab. The origin (a room smaller than the screen is
        // centred) is only set when the field loads the area (field_load_area_tiles), after this: the target
        // area's is worked out here the same way
        gFieldWork.map_origin_x = start_origin(st->area, 0);
        gFieldWork.map_origin_y = start_origin(st->area, 1);
        gFieldWork.player_x = gFieldWork.map_origin_x + st->x * 16;
        gFieldWork.player_y = gFieldWork.map_origin_y + st->y * 16;
        gFieldWork.player_facing = (u8)st->dir;
    }
    if (sTyped) // the name typed at the start's name entry (new_game_init cleared the record)
        memcpy(gPlayerRecord.name, sTypedName, sizeof(sTypedName));
    else if (st->has_name)
        memcpy(gPlayerRecord.name, st->name, sizeof(st->name));
    else if (!gPlayerRecord.name[0]) { // no name entry and none given (--playtest): a name all the same, texts print it
        static const uint8_t kIkki[4] = {0x09, 0x25, 0x25, 0x23};
        memset(gPlayerRecord.name, 0xFE, sizeof(gPlayerRecord.name));
        memcpy(gPlayerRecord.name, kIkki, sizeof(kIkki));
    }
    sTyped = 0;
    if (st->money >= 0)
        gPlayerRecord.money = (u32)st->money;
    give_start_items(st);
    if (st->nteam || st->nmedals) // Medabots or Medals given: the Medawatch (B) to see them, as the game opens it later
        gFieldWork.medawatch_enabled = 1;
    sPendingScene = st->scene;
    fprintf(stderr, "port: start %s area %u tile %d,%d px %d,%d %s, name", port_ruleset(), FIELD_AREA,
            (gFieldWork.player_x - gFieldWork.map_origin_x) / 16, (gFieldWork.player_y - gFieldWork.map_origin_y) / 16,
            gFieldWork.player_x - gFieldWork.map_origin_x, gFieldWork.player_y - gFieldWork.map_origin_y,
            kDirs[gFieldWork.player_facing & 3]);
    for (i = 0; i < 16 && gPlayerRecord.name[i] != 0xFE; i++)
        fprintf(stderr, " %02x", gPlayerRecord.name[i]);
    fprintf(stderr, ", scene %d\n", sPendingScene);
}

void port_start_reset(void) {
    sNameFirst = sTyped = 0;
    sPendingScene = -1;
    sWalked = 0;
}

int port_start_name_first_begin(void) {
    const struct PortModStart *st = port_start();
    sNameFirst = st && st->name_entry;
    sTyped = 0;
    if (sNameFirst)
        fprintf(stderr, "port: start: name entry first\n");
    return sNameFirst;
}

int port_start_name_first(void) {
    return sNameFirst;
}

const uint8_t *port_start_offered_name(void) {
    const struct PortModStart *st = port_start();
    return sNameFirst && st && st->has_name ? st->name : NULL;
}

void port_start_name_done(const uint8_t *name) {
    memcpy(sTypedName, name, sizeof(sTypedName));
    sTyped = 1;
    sNameFirst = 0;
}

int port_start_sheet(void) {
    const struct PortModStart *st = port_start();
    return st ? st->sheet : -1;
}

// The name entry's walking player: the start's sheet, or the player's own when the ruleset's mod replaces it
// (sheets/NNN.png of the normal form's sheet); -1 = the screen's own.
int port_name_entry_sheet(void) {
    int sheet = port_start_sheet();
    if (sheet < 0 && port_mod_sheet_replaced(gPlayerFormSpriteSheets[0]))
        sheet = gPlayerFormSpriteSheets[0];
    return sheet;
}

// The field sheet of the player's form: the game's table, or the start's sheet for the normal form (a costume a
// script puts on keeps its own sheet)
int port_player_sheet(int form) {
    static int logged = -1;
    int sheet = port_start_sheet();
    if (form != 0 || sheet < 0) // 0: PLAYER_FORM_NORMAL
        return gPlayerFormSpriteSheets[form];
    if (sheet != logged)
        fprintf(stderr, "port: player sheet %d\n", logged = sheet);
    return sheet;
}

void port_start_tick(void) {
    if (sPendingScene < 0)
        return;
    if (gGameMode == GAME_MODE_FIELD && gGameState == MODE1_STATE_FIELD && !gFieldWork.script_running)
        sWalked++;
    else
        sWalked = 0;
    if (sWalked > 10) {
        port_field_run_script(sPendingScene);
        sPendingScene = -1;
    }
}
