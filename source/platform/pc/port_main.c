// Entry point of the PC build and the frame loop behind VBlankIntrWait.
//
// The game's own loop (AgbMain) runs unchanged on the main thread. Each time it waits for the VBlank, this file
// plays the GBA's part of a frame: the VBlank interrupt, the 160 lines with their HBlank interrupts and DMA, then
// shows the picture and reads the keys.
//
// Options: --rom <file> (this build's image, or a ROM to import; default: the cache, see port_import.c),
// --save <file> (one save, no slot list; default: the save slots in saves/ of the data folder, see port_save.c),
// --slots <dir/> (the save slots in that folder, e.g. for tests), --scale <n>,
// --frames <n> (quit after n frames), --shot <file.bmp> (picture of the last frame), --keys <script>
// (lines "frame keys", keys as GBA hex mask, held until the next line), --hidden, --wav <file> (record
// the sound), --mute, --original-ui (the screens' hints as the game draws them, not build_native/ui_text.c),
// --shot-hd <file.bmp> (the last frame at the window's size, with the text layer), --buttons <set> (the button
// icons: auto = the last device used, or switch, xbox, ps, keys, gba = the game's own), --speed <1-5> (fast forward; keys 1-5 / R2, L2).
// --lang <code> (pt-BR, es, en-US: the language shown, over options.ini). --wide: widescreen (over options.ini);
// --playtest RULESET@AREA,X,Y: a new game of the ruleset (e.g. mod:<id>:<key>) at that tile, its saves in playtest/
// of the data folder (the Studio's Play). --goto, --run-script (--event-counter), --name-entry, --wide-tour: tests (see debug_field_hooks); --orig-scenes: the map scripts without the
// widescreen's moves (port_wide_scenes.h);
// --wide-log <file>: widescreen and its log of NPCs appearing / vanishing on the wide sides (port_wide_log_entity).
// --first-run-script <file>: tests, the first-run screen's actions (port_first_run.h). --image-dump <file>: the game
// image at the end (tests: the packs written in). --bots-dump <file>: the game's bot ids absent in this run.
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port_game.h"
#include "port.h"
#include "port_os.h"
#include "port_options.h"
#include "port_game_text.h"
#include "port_wide_scenes.h"
#include "port_mod_battles.h"
#include "inventory/inventory.h"
#include "port_mods.h"
#include "port_music.h"
#include "port_first_run.h"
#include "port_packs.h"
#include "port_start.h"
#include "port_rulesets.h"
#include "port_voxel.h"
void port_ui_set_lang(int k);
int port_ui_lang_find(const char *code);
#include "constants/game_states.h"
#include "constants/field_sprites.h"
#include "constants/map_objects.h"

void AgbMain(void);

int gPortFrame;
int gPortTrace;
static int sSceneOff; // --scene-off: Robattles without close-ups (the game's option), and a line on stderr for each guard
int gPortAutoBattle; // --auto-battle: the team's Medabots always take the Auto command (the AI picks; tests)
extern uint16_t gPortScriptKeys;
extern int gPortHidden;

static uint32_t sFrame[PORT_WIDE_W * GBA_H]; // PORT_WIDE_W a line; the GBA's 240 from PORT_WIDE_PAD

// Widescreen: the field (walking the map, its START menu and the Vehicle window over it) is drawn 360 px wide; every
// other screen keeps its 240 in the middle. The menus go to the wide screen's right edge (port_wide_ui).
static int port_wide_menu(void) {
    return (gGameMode == GAME_MODE_MENU_BATTLE && gGameState == MODE0_STATE_FIELD_MENU) ||
           (gGameMode == GAME_MODE_FIELD && gGameState == MODE1_STATE_VEHICLE_MENU);
}

int port_wide_field(void) {
    return gPortWide && ((gGameMode == GAME_MODE_FIELD && gGameState == MODE1_STATE_FIELD) || port_wide_menu());
}

int gPortWideUi, gPortWideShift;

// The 3D field (port_voxel.c): walking the map with the option on, no menu over it (the menus draw on the field's
// layers), a map loaded
int port_voxel_field(void) {
    return gPortVoxel && ((gGameMode == GAME_MODE_FIELD && gGameState == MODE1_STATE_FIELD) || port_wide_menu()) &&
           gFieldWork.bg_map_width > 0 && gFieldWork.bg_map_height > 0;
}

void port_voxel_view(int *scroll_x, int *scroll_y, int *map_w, int *map_h) {
    *scroll_x = gBg1Scroll.x + gPortWideShift;
    *scroll_y = gBg1Scroll.y;
    *map_w = gFieldWork.bg_map_width * 8;
    *map_h = gFieldWork.bg_map_height * 8;
}

int port_voxel_player(int *x, int *y) {
    *x = gFieldWork.player_x + 8, *y = gFieldWork.player_y + 8;
    return gFieldWork.bg_map_width > 0 && *x > 0 && *y > 0 && *x < gFieldWork.bg_map_width * 8 && *y < gFieldWork.bg_map_height * 8;
}

// the field's collision map (one byte per 16-px tile, 0 walkable), tw x th tiles, its first tile at layer pixel
// (ox, oy) (a map narrower or shorter than the screen sits in the middle of its layers: map_origin)
const uint8_t *port_voxel_collision(int *tw, int *th, int *ox, int *oy) {
    *tw = gFieldWork.map_width >> 1;
    *th = gFieldWork.map_height >> 1;
    *ox = gFieldWork.map_origin_x;
    *oy = gFieldWork.map_origin_y;
    // the area's own map, not the live one: that marks the people standing (7) and follows them as they walk, so a
    // room's walls would change shape with who is in it (the same house with and without a visitor)
    return (const uint8_t *)gAreaCollisionMaps[FIELD_AREA];
}

// Widescreen: how far the wide frame slides from the GBA camera (its 240 in the middle) to stay inside the map, the
// map then reaching both edges of the screen; a map narrower than the frame is centred. Drawing only: the game's
// camera (gBg1Scroll) is the GBA's. Map x of the frame's first column: gBg1Scroll.x - PORT_WIDE_PAD + shift.
int port_wide_shift(void) {
    int mapw = gFieldWork.bg_map_width * 8, v = gBg1Scroll.x - PORT_WIDE_PAD, to;
    if (!port_wide_field() || mapw <= 0)
        return 0;
    if (mapw < PORT_WIDE_W)
        to = (mapw - PORT_WIDE_W) / 2;
    else
        to = v < 0 ? 0 : v > mapw - PORT_WIDE_W ? mapw - PORT_WIDE_W : v;
    return to - v;
}

// How far right the field menu is drawn (oam.c, port_ppu.c, port_sdl.c): PORT_WIDE_PAD with it open in widescreen.
int port_wide_ui(void) {
    return port_wide_field() && port_wide_menu() ? PORT_WIDE_PAD : 0;
}

// --wide-log FILE: in widescreen, each NPC / actor (script=0: no map script running) that appears on the wide sides without
// passing through the screen first (it was not there before) or vanishes there, one line:
// frame script area slot event x pos (x on the GBA's screen: 0-239 inside it; pos: the script's next byte). map_objects.c calls this every frame.
static FILE *sWideLog;
static unsigned char sWideState[128];
static short sWideX[128];

void port_wide_log_entity(int slot, int state, int x, int script, int area, int pos) {
    int prev = sWideState[slot & 127], last_x = sWideX[slot & 127];
    sWideState[slot & 127] = (unsigned char)state;
    if (state)
        sWideX[slot & 127] = (short)x;
    if (!sWideLog || prev == state)
        return;
    if (state == 2 && prev == 0)
        fprintf(sWideLog, "%d script=%d area=%d slot=%d appears x=%d pos=%d\n", gPortFrame, script, area, slot, x, pos);
    else if (prev == 2 && state == 0)
        fprintf(sWideLog, "%d script=%d area=%d slot=%d vanishes x=%d pos=%d\n", gPortFrame, script, area, slot, last_x, pos);
    else
        return;
    fflush(sWideLog);
}
static int sMaxFrames = -1;
static const char *sShotPath;
static const char *sWavPath;
static int sMute;

struct KeyStep {
    int frame;
    uint16_t keys;
};
static struct KeyStep *sScript;
static int sScriptLen, sScriptPos;

static void load_key_script(const char *path) {
    FILE *f = fopen(path, "r");
    char line[128];
    int cap = 64;
    if (!f) {
        fprintf(stderr, "port: cannot open key script %s\n", path);
        return;
    }
    sScript = malloc(cap * sizeof(*sScript));
    while (fgets(line, sizeof(line), f)) {
        int fr;
        unsigned k;
        if (line[0] == '#' || sscanf(line, "%d %x", &fr, &k) != 2)
            continue;
        if (sScriptLen == cap)
            sScript = realloc(sScript, (cap *= 2) * sizeof(*sScript));
        sScript[sScriptLen].frame = fr;
        sScript[sScriptLen].keys = (uint16_t)k;
        sScriptLen++;
    }
    fclose(f);
}

static void save_bmp(const char *path) {
    // widescreen: the whole 360; else the GBA's 240
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(sFrame + (gPortWide ? 0 : PORT_WIDE_PAD),
                                                        gPortWide ? PORT_WIDE_W : GBA_W, GBA_H, 32, PORT_WIDE_W * 4,
                                                        SDL_PIXELFORMAT_ARGB8888);
    if (s) {
        SDL_SaveBMP(s, path);
        SDL_FreeSurface(s);
    }
}

// --dump: the field state and the GBA memory at the last frame, for tools/native/scene_export.py.
// Format: "MBDUMP1\n", then a text header line, then IO, PLTT, VRAM, OAM, EWRAM, IWRAM raw.
static const char *sDumpPath;
static const char *sBotsDump; // --bots-dump: the bot ids absent in this run (port_bot_present), one a line
static const char *sImageDump; // --image-dump: the game image as it is at the end (tests: the packs written in), and
                               // <file>.mods the mods' region, <file>.medals the Medal tables (port_medals_wide.c)
extern uint32_t gPortImageSize;

static void dump_state(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "MBDUMP1\narea=%u map_w=%u map_h=%u bg_w=%u bg_h=%u bg1=%d,%d bg2=%d,%d bg3=%d,%d frame=%d\n",
            FIELD_AREA, gFieldWork.map_width, gFieldWork.map_height, gFieldWork.bg_map_width,
            gFieldWork.bg_map_height, REG_BG1HOFS, REG_BG1VOFS, REG_BG2HOFS, REG_BG2VOFS, REG_BG3HOFS, REG_BG3VOFS,
            gPortFrame);
    fwrite((void *)0x04000000, 1, 0x400, f);
    fwrite((void *)0x05000000, 1, 0x400, f);
    fwrite((void *)0x06000000, 1, 0x18000, f);
    fwrite((void *)0x07000000, 1, 0x400, f);
    fwrite((void *)0x02000000, 1, 0x40000, f);
    fwrite((void *)0x03000000, 1, 0x8000, f);
    fclose(f);
}

// --battle ID@FRAME: at that frame, start Robattle ID the way the debug menu's "Battle" entry does (game state 6,
// the Robattle intro; ID@+F: F frames after --playtest's new game starts); --encounter FRAME: a random Robattle of the area there instead (as walking starts one: the
// Rubberobo Medal prompt shows). --shot-every N PREFIX: a picture every N frames, PREFIX_<frame>.bmp.
static int sBattleId = -1, sBattleAt = -1, sBattleAfter = -1, sShotEvery; // sBattleAfter: --battle ID@+F
static int sGiveId = -1, sGiveAt = -1; // --give-part
static const char *sModsDump;          // --mods-dump
static const char *sShotPrefix;

// --goto AREA,X,Y@FRAME: at that frame (walking the map), the player to tile X,Y of AREA as a door does (the room's
// entry: sprites, objects, music). --run-script ID@FRAME: map script ID starts there, as stepping on its object
// (the area's object with that event, if any, is its own). For the widescreen log (--wide-log) and tests.
// --wide-tour FILE[@START]: from the first frame walking the map on, each line "area x y script" of FILE in turn
// (from line START): goto, script, A pressed every 30 frames until the script ends (or 6000 frames; its Robattles skipped as won), next. A line
// "# tour N script S area A" in the --wide-log before each. For the widescreen log of every scene.
static int sGotoArea = -1, sGotoX, sGotoY, sGotoAt = -1, sRunScript = -1, sRunAt = -1;
// --medachange REC@FRAME (tests): from that frame, in a battle, battle bot REC's (0-2 the team, 3-5 the opponents)
// Medaforce gauge full until it transforms: the MF cross's Charge MF then is Medachange (robattle_command_commit)
static int sMcRec = -1, sMcAt = -1;
// --battle-set "REC FIELD VALUE@FRAME" (tests, as many as wanted): a battle bot's mf (Medaforce gauge), head, right,
// left, legs (armour) or pool (the form's HP) at that frame; "0 bind 1@F" puts Force Bind on (0 off)
static struct { int rec, val, at; char field[8]; } *sBattleSet;
static int sBattleSets;
static void battle_set_apply(void) {
    static const char *const kParts[4] = {"head", "right", "left", "legs"};
    int i, k;
    for (i = 0; i < sBattleSets; i++) {
        struct BattleBot *b = &gBattleBots[sBattleSet[i].rec];
        if (sBattleSet[i].at != gPortFrame)
            continue;
        if (!strcmp(sBattleSet[i].field, "mf"))
            b->medaforceGauge = sBattleSet[i].val;
        else if (!strcmp(sBattleSet[i].field, "bind"))
            gBattleWork.medaforceBlocked = sBattleSet[i].val;
#if EXP_MEDACHANGE
        else if (!strcmp(sBattleSet[i].field, "pool"))
            b->medachangePool = sBattleSet[i].val;
#endif
        for (k = 0; k < 4; k++)
            if (!strcmp(sBattleSet[i].field, kParts[k]))
                b->parts[k].armor = sBattleSet[i].val;
    }
}
// --medal-level-up FRAME[@LEVEL] (tests): at that frame the first Medal of the list levels up as after a won Robattle
// (a mod's "evolve" checked as there; @LEVEL: to that level, from the one below) and its transform plays
// (port_test_medal_level_up, battle/prebattle.c)
static int sMedalUpAt = -1, sMedalUpTo = -1;
void port_test_medal_level_up(int to);
// --shop ID@FRAME (tests): at that frame, on the field, shop ID opens as a shopkeeper opens it
static int sShopId = -1, sShopAt = -1;
// --name-entry MODE@FRAME (tests): at that frame, on the field, the name entry opens (MODE: gNameEntryMode, 0 the
// player's name, 1 a new Medal's, 2 renaming one)
static int sNameMode = -1, sNameAt = -1;
// --screen MODE,STATE@FRAME (tests): at that frame, on the field, the game goes to that screen (constants/game_states.h):
// 2,20 the link menu, 2,16 / 2,17 the trades, 2,7 the test mode, 2,23 the town map, 3,4 the race
static int sScreenMode = -1, sScreenState, sScreenAt = -1;
// --substate N@FRAME (tests, with --screen): the screen's step N at that frame (the link menu's fade-in, 2, past its
// wait for the partner)
static int sSubState = -1, sSubAt = -1;
static int (*sTour)[4], sTourLen, sTourPos, sTourPhase, sTourTimer;
void field_load_area_tiles(AreaId area);
void field_center_camera_on_player(void);

static void field_goto(int area, int x, int y) {
    FIELD_SET_AREA(area);
    field_load_area_tiles(FIELD_AREA);
    gFieldWork.player_x = x * 16 + gFieldWork.map_origin_x;
    gFieldWork.player_y = y * 16 + gFieldWork.map_origin_y;
    gFieldWork.player_tile_x = (u8)x;
    gFieldWork.player_tile_y = (u8)y;
    field_center_camera_on_player();
    gGameSubState = 1; // field_room_enter_reset: the room as on entering it
}

// --event-counter ID=N (tests, with --run-script): the event's counter (map_objects.c's event_counter_get) set to N
// as the script starts, so a scene the save has already passed plays again.
static int sEventCounterId = -1, sEventCounterValue;

static void field_run_script(int id) {
    if (sEventCounterId >= 0) {
        u8 *flags = gEventFlags + (sEventCounterId >> 1);
        if (sEventCounterId & 1)
            *flags = (*flags & 0xF8) | (sEventCounterValue & 7);
        else
            *flags = (*flags & 0x8F) | ((sEventCounterValue & 7) << 4);
    }
    port_field_run_script(id);
}

static void load_tour(const char *arg) {
    char path[1024], line[128];
    const char *at = strrchr(arg, '@');
    FILE *f;
    int cap = 64;
    snprintf(path, sizeof(path), "%.*s", at ? (int)(at - arg) : (int)strlen(arg), arg);
    sTourPos = at ? atoi(at + 1) : 0;
    f = fopen(path, "r");
    if (!f)
        return;
    sTour = malloc(cap * sizeof(*sTour));
    while (fgets(line, sizeof(line), f)) {
        int a, x, y, s;
        if (sscanf(line, "%d %d %d %d", &a, &x, &y, &s) != 4)
            continue;
        if (sTourLen == cap)
            sTour = realloc(sTour, (cap *= 2) * sizeof(*sTour));
        sTour[sTourLen][0] = a, sTour[sTourLen][1] = x, sTour[sTourLen][2] = y, sTour[sTourLen][3] = s;
        sTourLen++;
    }
    fclose(f);
}

static void tour_step(void) {
    int walking = gGameMode == GAME_MODE_FIELD && gGameState == MODE1_STATE_FIELD;
    if (sTourPos >= sTourLen) {
        if (sTourPhase != 9)
            fprintf(stderr, "port: frame %d: tour done\n", gPortFrame), sTourPhase = 9, sMaxFrames = gPortFrame + 2;
        return;
    }
    sTourTimer++;
    switch (sTourPhase) {
    case 0: // walking the map, no script: to the next scene's place (A through what is left of a battle)
        gPortScriptKeys = !walking && (sTourTimer % 30) < 4 ? 1 : 0;
        if (walking && !gFieldWork.script_running && sTourTimer > 90) {
            field_goto(sTour[sTourPos][0], sTour[sTourPos][1], sTour[sTourPos][2]);
            sTourPhase = 1, sTourTimer = 0;
        }
        break;
    case 1: // the room entered (A through a script of its own, if it runs one): the scene's script
        gPortScriptKeys = gFieldWork.script_running && (sTourTimer % 30) < 4 ? 1 : 0;
        if (walking && !gFieldWork.script_running && sTourTimer > 120) {
            if (sWideLog)
                fprintf(sWideLog, "# tour %d script %d area %d (%d,%d) frame %d\n", sTourPos, sTour[sTourPos][3],
                        sTour[sTourPos][0], sTour[sTourPos][1], sTour[sTourPos][2], gPortFrame);
            field_run_script(sTour[sTourPos][3]);
            sTourPhase = 2, sTourTimer = 0;
        } else if (sTourTimer > 3000) {
            if (sWideLog)
                fprintf(sWideLog, "# tour %d not started (mode %u state %u script %d)\n", sTourPos, gGameMode,
                        gGameState, gFieldWork.script_running ? gFieldWork.script_id : -1);
            sTourPhase = 0, sTourTimer = 0, sTourPos++;
        }
        break;
    case 2: // A through its messages until it ends
        gPortScriptKeys = (sTourTimer % 30) < 4 ? 1 : 0;
        if (gFieldWork.script_running && gFieldWork.cmd_busy && gFieldWork.cmd == 0x33 && gFieldWork.cmd_step == 0) {
            // its Robattle (opcode 0x33): not fought, won (the scene goes on as after a win)
            void map_script_command_done(void);
            gFieldWork.robattle_result = 1;
            gFieldState.sceneResult = 1;
            map_script_command_done();
            if (sWideLog)
                fprintf(sWideLog, "# tour %d robattle skipped (won)\n", sTourPos);
        }
        if ((walking && !gFieldWork.script_running && sTourTimer > 10) || sTourTimer > 6000) {
            if (sTourTimer > 6000 && sWideLog)
                fprintf(sWideLog, "# tour %d timeout (mode %u state %u)\n", sTourPos, gGameMode, gGameState);
            sTourPhase = 0, sTourTimer = 0, sTourPos++;
        }
        break;
    }
}

static void debug_field_hooks(void) {
    if (gPortFrame == sGotoAt && gGameMode == GAME_MODE_FIELD) {
        field_goto(sGotoArea, sGotoX, sGotoY);
        fprintf(stderr, "port: frame %d: goto area %d (%d,%d)\n", gPortFrame, sGotoArea, sGotoX, sGotoY);
    }
    if (gPortFrame == sShopAt && gGameMode == GAME_MODE_FIELD) {
        void save_script_sprites(void);
        void switch_game_mode(u32 mode, u32 shop_id);
        save_script_sprites();
        switch_game_mode(3, (u32)sShopId);
        fprintf(stderr, "port: frame %d: shop %d\n", gPortFrame, sShopId);
    }
    if (gPortFrame == sScreenAt && gGameMode == GAME_MODE_FIELD) {
        void save_script_sprites(void);
        save_script_sprites();
        gGameMode = (u8)sScreenMode;
        gGameState = (u8)sScreenState;
        gGameSubState = 0;
        fprintf(stderr, "port: frame %d: screen %d,%d\n", gPortFrame, sScreenMode, sScreenState);
    }
    if (gPortFrame == sSubAt) {
        gGameSubState = (u8)sSubState;
        fprintf(stderr, "port: frame %d: substate %d\n", gPortFrame, sSubState);
    }
    if (gPortFrame == sNameAt && gGameMode == GAME_MODE_FIELD) {
        void save_script_sprites(void);
        void switch_game_mode(u32 mode, u32 shop_id);
        save_script_sprites();
        switch_game_mode((u32)sNameMode, 0);
        fprintf(stderr, "port: frame %d: name entry %d\n", gPortFrame, sNameMode);
    }
    if (gPortFrame == sRunAt && gGameMode == GAME_MODE_FIELD) {
        field_run_script(sRunScript);
        fprintf(stderr, "port: frame %d: script %d\n", gPortFrame, sRunScript);
    }
    if (sTour && (sTourPhase || (gGameMode == GAME_MODE_FIELD && gGameState == MODE1_STATE_FIELD)))
        tour_step();
}

// --playtest RULESET@AREA,X,Y (the Studio's Play): START through the title, then a new game of the ruleset at that place
static const char *sPlaytestRs;
static int sPlaytestDone;

static void playtest_hook(void) {
    void save_slots_playtest(const char *rs); // src/menu/save_slots.c
    if (!sPlaytestRs || sPlaytestDone)
        return;
    if (gGameMode == GAME_MODE_MENU && gGameState == MODE2_STATE_TITLE_MENU) {
        sPlaytestDone = 1;
        gPortScriptKeys = 0;
        fprintf(stderr, "port: playtest %s\n", sPlaytestRs);
        save_slots_playtest(sPlaytestRs);
        if (sBattleAfter >= 0)
            sBattleAt = gPortFrame + sBattleAfter;
        return;
    }
    gPortScriptKeys = (gPortFrame / 6) % 2 ? 0x0008 : 0; // START, pressed and let go
}

static void debug_hooks(void) {
    playtest_hook();
    debug_field_hooks();
    port_start_tick();
    if (gPortFrame == sGiveAt) {
        int k;
        for (k = 0; k < 4; k++)
            medapart_add_quantity((medapart_id_t)sGiveId, (u8)k, 1);
    }
    if (gPortFrame == sMedalUpAt)
        port_test_medal_level_up(sMedalUpTo);
    if (gPortFrame == sBattleAt) {
        gFieldWork.battle_flags = 0;
        gFieldWork.story_battle = 0;
        gFieldWork.fixed_battle = sBattleId >= 0;
        if (sBattleId >= 0)
            gFieldWork.battle_id = sBattleId > 255 ? 0 : (u8)sBattleId;
        port_battle_wide_set(sBattleId > 255 ? sBattleId : -1); // a mod's battle past 255
        gGameMode = 0;
        gGameState = MODE0_STATE_PREBATTLE;
        gGameSubState = 0;
        fprintf(stderr, "port: frame %d: battle %d\n", gPortFrame, sBattleId);
    }
#if EXP_OPTION_SCENE
    if (sSceneOff) { // a Medabot that jumped in front of another one: is it back where it was?
        static int guard, x, y;
        int now = gGameMode == 0 ? gBattleWork.guardBot : 0;
        gSaveStatus.sceneOff = 1;
        if (now && !guard) {
            x = gSpriteEntries[BOT_SPRITE_LEGS(now - 1)].x;
            y = gSpriteEntries[BOT_SPRITE_LEGS(now - 1)].y;
        } else if (!now && guard && gGameMode == 0) {
            fprintf(stderr, "port: frame %d: guard %d from %d,%d back at %d,%d\n", gPortFrame, guard - 1, x, y,
                    gSpriteEntries[BOT_SPRITE_LEGS(guard - 1)].x, gSpriteEntries[BOT_SPRITE_LEGS(guard - 1)].y);
        }
        guard = now;
    }
#endif
    battle_set_apply();
    if (sBattleSets) { // the tests' keys start from here: each time a command ring opens
        static int ring;
        int now = gGameMode == 0 && gGameState == MODE0_STATE_ROBATTLE && gGameSubState == 7;
        if (now && !ring)
            fprintf(stderr, "port: frame %d: command ring of battle bot %d\n", gPortFrame, gBattleWork.commandBot);
        ring = now;
        static int result;
        if (gGameWork.battleResult != result && gGameMode == 0 && (result = gGameWork.battleResult) != 0)
            fprintf(stderr, "port: frame %d: battle %s\n", gPortFrame, result == 1 ? "won" : "lost");
    }
#if EXP_MEDACHANGE
    if (sMcAt >= 0 && gPortFrame >= sMcAt && sMcRec >= 0 && sMcRec < 6 && !gBattleBots[sMcRec].medachangeTurns)
        gBattleBots[sMcRec].medaforceGauge = 0x50; // kept full until it transforms (the MF cross's own way)
    if (sMcAt >= 0) { // --medachange: each time a battle bot takes its form or leaves it
        static u8 in_form[6];
        int b;
        for (b = 0; b < 6; b++)
            if (in_form[b] != (gBattleBots[b].medachangeTurns != 0)) {
                in_form[b] = !in_form[b];
                fprintf(stderr, "port: frame %d: battle bot %d %s its form\n", gPortFrame, b,
                        in_form[b] ? "takes" : "leaves");
            }
    }
    if (gPortFrame == sMcAt && sMcRec >= 0 && sMcRec < 6) {
        {
            u32 bot_can_medachange(u32 rec);
            int port_mods_has_form(u32 legs_id);
            const struct BattleBot *bb = &gBattleBots[sMcRec];
            fprintf(stderr, "port: frame %d: Medachange asked for battle bot %d (parts %d %d %d %d, form %d, mod form %d, "
                    "can %d)\n", gPortFrame, sMcRec, bb->parts[0].partId, bb->parts[1].partId, bb->parts[2].partId,
                    bb->parts[3].partId, gNaviMedachange[bb->parts[3].partId], port_mods_has_form(bb->parts[3].partId),
                    bot_can_medachange(sMcRec));
        }
    }
#endif
    if (sShotEvery && gPortFrame % sShotEvery == 0) {
        char path[1024];
        snprintf(path, sizeof(path), "%s_%05d.bmp", sShotPrefix, gPortFrame);
        save_bmp(path);
        if (gPortShotHdPath) {
            snprintf(path, sizeof(path), "%s_%05d_hd.bmp", sShotPrefix, gPortFrame);
            port_save_shot_hd_to(path);
        }
    }
}

static void quit(int code) {
    if (sModsDump)
        port_mods_dump(sModsDump);
    if (sDumpPath)
        dump_state(sDumpPath);
    if (sBotsDump) {
        int port_bot_present(uint32_t id);
        FILE *f = fopen(sBotsDump, "w");
        uint32_t id;
        if (f) {
            for (id = 0; id < NUM_GAME_MEDABOTS; id++)
                if (!port_bot_present(id))
                    fprintf(f, "%u\n", id);
            fclose(f);
        }
    }
    if (sImageDump) {
        FILE *f = fopen(sImageDump, "wb");
        if (f) {
            fwrite((void *)0x08000000, 1, gPortImageSize, f);
            fclose(f);
        }
        { // and <file>.mods: the mods' region (PORT_MOD_BASE, 4 MB: names, Medal pictures)
            char mods[1100];
            snprintf(mods, sizeof(mods), "%s.mods", sImageDump);
            if ((f = fopen(mods, "wb"))) {
                fwrite((void *)(uintptr_t)PORT_MOD_BASE, 1, 0x400000, f);
                fclose(f);
            }
            snprintf(mods, sizeof(mods), "%s.medals", sImageDump);
            if ((f = fopen(mods, "wb"))) {
                void port_medals_wide_dump(FILE * f); // port_medals_wide.c
                port_medals_wide_dump(f);
                fclose(f);
            }
        }
    }
    if (sShotPath)
        save_bmp(sShotPath);
    port_save_shot_hd();
    port_save_flush();
    port_audio_close();
    fflush(stdout);
    fflush(stderr);
    exit(code);
}

static void call_irq(int slot) {
    gIntrTable[slot]();
}

void VBlankIntrWait(void) {
    int y, voxel;
    u16 ie = REG_IE;

    REG_DISPSTAT |= 1;
    REG_VCOUNT = 160;
    if (REG_IME && (ie & 1))
        call_irq(1);
    REG_DISPSTAT &= ~1;
    port_dma_vblank();
    port_audio_frame();

    port_ppu_frame_start();
    gPortWideFrame = port_wide_field();
    gPortWideUi = port_wide_ui();
    gPortWideShift = port_wide_shift();
    gPortWideBgW = gFieldWork.bg_map_width * 8;
    voxel = port_voxel_field();
    port_voxel_set_frame(voxel);
    if (!gPortWideFrame && gPortWide) // the sides black around a 240 screen
        for (y = 0; y < GBA_H; y++) {
            memset(sFrame + y * PORT_WIDE_W, 0, PORT_WIDE_PAD * 4);
            memset(sFrame + y * PORT_WIDE_W + PORT_WIDE_PAD + GBA_W, 0, PORT_WIDE_PAD * 4);
        }
    for (y = 0; y < GBA_H; y++) {
        u16 stat;
        REG_VCOUNT = (u16)y;
        stat = REG_DISPSTAT;
        if ((stat & 0x20) && (stat >> 8) == y && REG_IME && (REG_IE & 4))
            call_irq(2);
        port_ppu_draw_line(y, sFrame + y * PORT_WIDE_W + PORT_WIDE_PAD);
        if (voxel) { // the 3D field's groups, each into its own frame (port_voxel.c)
            int pass;
            for (pass = PORT_PASS_ACTORS; pass <= PORT_PASS_UI; pass++) {
                gPortPpuPass = pass;
                port_ppu_draw_line(y, port_voxel_frame(pass) + y * PORT_WIDE_W + PORT_WIDE_PAD);
            }
            gPortPpuPass = PORT_PASS_PICTURE;
        }
        REG_DISPSTAT |= 2;
        port_dma_hblank();
        if ((REG_DISPSTAT & 0x10) && REG_IME && (REG_IE & 2))
            call_irq(3);
        REG_DISPSTAT &= ~2;
    }

    if (sScript) {
        while (sScriptPos < sScriptLen && sScript[sScriptPos].frame <= gPortFrame)
            gPortScriptKeys = sScript[sScriptPos++].keys;
    }
    port_present(sFrame);
    debug_hooks();
    if (!port_poll_input())
        quit(0);
    port_save_flush();
    port_frame_pace();
    gPortFrame++;
    if (sMaxFrames >= 0 && gPortFrame >= sMaxFrames)
        quit(0);
}

// The release's version, kept as one string in the exe: Meda2Studio reads it there (without starting the game) and
// warns when the two are not from the same release. --version prints it.
#define PORT_VERSION "1.1-beta-2"
const char gPortVersion[] = "MEDA2RECORE_VERSION=" PORT_VERSION;

static void exe_dir_path(char *out, size_t n, const char *name) {
    char *base = SDL_GetBasePath();
    snprintf(out, n, "%s%s", base ? base : "", name);
    SDL_free(base);
}

static int run(int argc, char **argv) {
    char rom[1024], save[1024], funcs[1024], syms[1024];
    const char *lang_arg = NULL, *text_font_arg = NULL, *text_size_arg = NULL;
    int voxel_arg = 0;
    const char *rom_arg = NULL, *save_arg = NULL, *slots_arg = NULL;
    const char *mod_check_arg = NULL, *mods_arg = NULL, *song_mod_arg = NULL; // --mod-check <mod folder>, --mods <mods folder>
    const char *maps_dump_mod = NULL, *maps_dump_out = NULL; // --maps-dump <mod folder> <out folder>
    const char *rig_dump_ids = NULL, *rig_dump_out = NULL; // --rig-dump H,R,L,G FILE (port_rig_dump.c)
    const char *poses_dump_out = NULL;                      // --poses-dump FILE (port_rig_dump.c)
    const char *text_encode_arg = NULL; // --text-encode <file with one line> (tests)
    const char *scene_test_arg = NULL; // --scene-test <folder> (tests): its main.lua and messages.txt as a mod
    int scale = 4, i, wide_arg = 0, orig_scenes = 0;

    // The GBA memory map first, before anything else takes those addresses.
    if (!port_mem_map())
        return 1;
    port_install_fault_handler();

    exe_dir_path(funcs, sizeof(funcs), "funcs.txt");
    exe_dir_path(syms, sizeof(syms), "native.txt");
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version")) {
            printf("Meda2 ReCore %s\n", gPortVersion + sizeof("MEDA2RECORE_VERSION=") - 1);
            return 0;
        }
        if (!strcmp(argv[i], "--rom") && i + 1 < argc)
            rom_arg = argv[++i];
        else if (!strcmp(argv[i], "--save-convert") && i + 2 < argc) { // tests: an 8 KB save as this build opens it
            int port_save_convert_file(const char *in, const char *out);
            return port_save_convert_file(argv[i + 1], argv[i + 2]);
        } else if (!strcmp(argv[i], "--lua-eval") && i + 1 < argc) { // tests: a Lua file in a mod's sandbox
            int port_lua_eval_file(const char *path);
            return port_lua_eval_file(argv[i + 1]);
        } else if (!strcmp(argv[i], "--text-encode") && i + 1 < argc) // tests: a mod's line in the game's codes
            text_encode_arg = argv[++i];
        else if (!strcmp(argv[i], "--scene-test") && i + 1 < argc)
            scene_test_arg = argv[++i];
        else if (!strcmp(argv[i], "--script-log") && i + 1 < argc) { // tests: every map script byte the engine reads
            void port_script_log_open(const char *path);
            port_script_log_open(argv[++i]);
        } else if (!strcmp(argv[i], "--seq-log") && i + 1 < argc) { // tests: every move script command run
            void port_seq_log_open(const char *path);
            port_seq_log_open(argv[++i]);
        } else if (!strcmp(argv[i], "--mod-check") && i + 1 < argc)
            mod_check_arg = argv[++i];
        else if (!strcmp(argv[i], "--evt-asm") && i + 2 < argc) { // tests: every .evt of a folder assembled
            int port_evt_asm_dir(const char *dir, const char *outdir);
            return port_evt_asm_dir(argv[i + 1], argv[i + 2]);
        } else if (!strcmp(argv[i], "--poses-dump") && i + 1 < argc) { // Meda2Studio: the battle poses
            poses_dump_out = argv[++i];
        } else if (!strcmp(argv[i], "--rig-dump") && i + 2 < argc) { // Meda2Studio: what draws a Medabot (port_rig_dump.c)
            rig_dump_ids = argv[i + 1], rig_dump_out = argv[i + 2];
            i += 2;
        } else if (!strcmp(argv[i], "--maps-dump") && i + 2 < argc) { // tests: a mod's maps/ built, each piece written
            maps_dump_mod = argv[i + 1], maps_dump_out = argv[i + 2];
            i += 2;
        }
        else if (!strcmp(argv[i], "--mods") && i + 1 < argc)
            mods_arg = argv[++i];
        else if (!strcmp(argv[i], "--playtest") && i + 1 < argc) { // RULESET@AREA,X,Y: the Studio's Play
            static char rs[96];
            int area = -1, x = 0, y = 0;
            const char *at = strchr(argv[++i], '@');
            if (!at || at - argv[i] >= (int)sizeof(rs) || sscanf(at + 1, "%d,%d,%d", &area, &x, &y) != 3 || area < 0 || area > 65534) {
                fprintf(stderr, "--playtest RULESET@AREA,X,Y (area 0-65534)\n");
                return 2;
            }
            memcpy(rs, argv[i], (size_t)(at - argv[i]));
            rs[at - argv[i]] = 0;
            sPlaytestRs = rs;
            port_start_playtest(area, x, y);
        }
        else if (!strcmp(argv[i], "--mods-dump") && i + 1 < argc) // tests: the slot map at the last frame
            sModsDump = argv[++i];
        else if (!strcmp(argv[i], "--give-part") && i + 1 < argc) // tests: ID@FRAME, one of each of bot ID's parts
            sscanf(argv[++i], "%d@%d", &sGiveId, &sGiveAt);
        else if (!strcmp(argv[i], "--save") && i + 1 < argc)
            save_arg = argv[++i];
        else if (!strcmp(argv[i], "--ruleset") && i + 1 < argc) { // tests: the ruleset of a --save run
            void port_ruleset_set(const char *rs);                // port_save.c
            port_ruleset_set(argv[++i]);
        }
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc)
            scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc)
            sMaxFrames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc)
            sShotPath = argv[++i];
        else if (!strcmp(argv[i], "--keys") && i + 1 < argc)
            load_key_script(argv[++i]);
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc)
            sDumpPath = argv[++i];
        else if (!strcmp(argv[i], "--bots-dump") && i + 1 < argc)
            sBotsDump = argv[++i];
        else if (!strcmp(argv[i], "--image-dump") && i + 1 < argc)
            sImageDump = argv[++i];
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc)
            sWavPath = argv[++i];
        else if (!strcmp(argv[i], "--song") && i + 1 < argc) { // --song ID: only song ID plays, no sound effects
            extern int gPortSongLock;
            gPortSongLock = atoi(argv[++i]);
            gPortSongLock = gPortSongLock < 0 ? 0 : gPortSongLock > 254 ? 254 : gPortSongLock;
        } else if (!strcmp(argv[i], "--song-mod") && i + 1 < argc)
            song_mod_arg = argv[++i]; // with --song: the mod folder whose music/NNN.ogg plays in place of the song
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) {
            extern int gPortSpeed;
            gPortSpeed = atoi(argv[++i]);
            gPortSpeed = gPortSpeed < 1 ? 1 : gPortSpeed > 5 ? 5 : gPortSpeed;
        } else if (!strcmp(argv[i], "--buttons") && i + 1 < argc) {
            if (!port_buttons_arg(argv[++i]))
                fprintf(stderr, "--buttons: auto, switch, xbox, ps, keys or gba\n");
            gPortButtonsArg = 1;
        } else if (!strcmp(argv[i], "--battle") && i + 1 < argc) {
            // ID@FRAME, or ID@+F: F frames after --playtest's new game starts (the Studio's "Fight it now")
            if (sscanf(argv[++i], "%d@+%d", &sBattleId, &sBattleAfter) != 2)
                sBattleAfter = -1, sscanf(argv[i], "%d@%d", &sBattleId, &sBattleAt);
        }
        else if (!strcmp(argv[i], "--battle-set") && i + 1 < argc) {
            sBattleSet = realloc(sBattleSet, (sBattleSets + 1) * sizeof(*sBattleSet));
            if (sscanf(argv[++i], "%d %7s %d@%d", &sBattleSet[sBattleSets].rec, sBattleSet[sBattleSets].field,
                       &sBattleSet[sBattleSets].val, &sBattleSet[sBattleSets].at) == 4 &&
                sBattleSet[sBattleSets].rec >= 0 && sBattleSet[sBattleSets].rec < 6)
                sBattleSets++;
        }
        else if (!strcmp(argv[i], "--medachange") && i + 1 < argc)
            sscanf(argv[++i], "%d@%d", &sMcRec, &sMcAt);
        else if (!strcmp(argv[i], "--encounter") && i + 1 < argc)
            sBattleId = -1, sBattleAt = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--shot-every") && i + 2 < argc) {
            sShotEvery = atoi(argv[++i]);
            sShotPrefix = argv[++i];
        } else if (!strcmp(argv[i], "--mute"))
            sMute = 1;
        else if (!strcmp(argv[i], "--hidden"))
            gPortHidden = 1;
        else if (!strcmp(argv[i], "--medal-level-up") && i + 1 < argc)
            sscanf(argv[++i], "%d@%d", &sMedalUpAt, &sMedalUpTo);
        else if (!strcmp(argv[i], "--scene-off"))
            sSceneOff = 1;
        else if (!strcmp(argv[i], "--auto-battle"))
            gPortAutoBattle = 1;
        else if (!strcmp(argv[i], "--trace"))
            gPortTrace = 1;
        else if (!strcmp(argv[i], "--shot-hd") && i + 1 < argc)
            gPortShotHdPath = argv[++i];
        else if (!strcmp(argv[i], "--original-ui"))
            gPortUiOriginal = 1;
        else if (!strcmp(argv[i], "--lang") && i + 1 < argc)
            lang_arg = argv[++i];
        else if (!strcmp(argv[i], "--slots") && i + 1 < argc)
            slots_arg = argv[++i];
        else if (!strcmp(argv[i], "--text-font") && i + 1 < argc)
            text_font_arg = argv[++i];
        else if (!strcmp(argv[i], "--text-size") && i + 1 < argc)
            text_size_arg = argv[++i];
        else if (!strcmp(argv[i], "--options") && i + 1 < argc) { // tests: this options.ini, even hidden
            void port_options_set_path(const char *path);
            port_options_set_path(argv[++i]);
        } else if (!strcmp(argv[i], "--shop") && i + 1 < argc) // tests: ID@FRAME
            sscanf(argv[++i], "%d@%d", &sShopId, &sShopAt);
        else if (!strcmp(argv[i], "--name-entry") && i + 1 < argc) // tests: MODE@FRAME
            sscanf(argv[++i], "%d@%d", &sNameMode, &sNameAt);
        else if (!strcmp(argv[i], "--screen") && i + 1 < argc) // tests: MODE,STATE@FRAME
            sscanf(argv[++i], "%d,%d@%d", &sScreenMode, &sScreenState, &sScreenAt);
        else if (!strcmp(argv[i], "--substate") && i + 1 < argc)
            sscanf(argv[++i], "%d@%d", &sSubState, &sSubAt);
        else if (!strcmp(argv[i], "--mod-encounter-always")) { // tests: a mod's encounters at 100%
            extern int gPortModEncAlways;
            gPortModEncAlways = 1;
        } else if (!strcmp(argv[i], "--goto") && i + 1 < argc)
            sscanf(argv[++i], "%d,%d,%d@%d", &sGotoArea, &sGotoX, &sGotoY, &sGotoAt);
        else if (!strcmp(argv[i], "--wide-tour") && i + 1 < argc)
            load_tour(argv[++i]);
        else if (!strcmp(argv[i], "--run-script") && i + 1 < argc)
            sscanf(argv[++i], "%d@%d", &sRunScript, &sRunAt);
        else if (!strcmp(argv[i], "--event-counter") && i + 1 < argc) // tests: ID=N, with --run-script
            sscanf(argv[++i], "%d=%d", &sEventCounterId, &sEventCounterValue);
        else if (!strcmp(argv[i], "--first-run-script") && i + 1 < argc) // tests: the first-run screen's actions
            gPortFirstRunScript = argv[++i];
        else if (!strcmp(argv[i], "--orig-scenes"))
            orig_scenes = 1;
        else if (!strcmp(argv[i], "--wide"))
            wide_arg = 1;
        else if (!strcmp(argv[i], "--voxel")) // the field in 3D for this run, over options.ini
            voxel_arg = 1;
        else if (!strcmp(argv[i], "--wide-log") && i + 1 < argc)
            sWideLog = fopen(argv[++i], "w"), wide_arg = 1;
    }
    // the game image: the private cache, imported from the player's ROM on first boot (port_import.c; the first-run
    // screen, port_first_run.c, in the language of options.ini)
    gPortStartScale = scale;
    port_dirs_init();
    port_options_load(); // options.ini in the data folder (not for --hidden runs)
    port_setup_folder(); // what the setup page left next to the program: the language and a save, once
    if (!port_import(rom_arg, rom, sizeof(rom)))
        return 1;
    if (save_arg)
        snprintf(save, sizeof(save), "%s", save_arg);
    else
        snprintf(save, sizeof(save), "%smedabots.sav", port_data_dir());
    if (lang_arg) // --lang <code> (pt-BR, es, en-US): over options.ini, e.g. for --hidden tests
        port_ui_set_lang(port_ui_lang_find(lang_arg));
    if (text_font_arg) { // --text-font <name> (--ui-msg-faces), --text-size 0 / 1: the dialogue's, as --lang
        int port_msg_face_find(const char *name);
        gPortTextFont = port_msg_face_find(text_font_arg);
    }
    if (text_size_arg)
        gPortTextSize = !!atoi(text_size_arg);
    if (wide_arg) // --wide / --wide-log: widescreen for this run, over options.ini
        gPortWide = 1;
    if (voxel_arg)
        gPortVoxel = 1;
    if (!gPortHdText)
        gPortUiOriginal = 1;
    if (!port_load_rom(rom) || !port_load_funcs(funcs))
        return 1;
    port_packs_boot(); // the imported packs (Shingata, Navi) into the image; which are present (port_packs.h)
    {
        void port_medals_wide_init(void); // port_medals_wide.c: the Medal tables, the game's 30 in them
        port_medals_wide_init();
    }
    port_game_text_sync(); // the game's text in the language shown (options.ini)
    if (text_encode_arg) { // --text-encode: the bytes, with the game's text table loaded
        int port_text_encode_print(const char *path);
        return port_text_encode_print(text_encode_arg);
    }
    if (poses_dump_out) { // --poses-dump: the battle poses (port_rig_dump.c), and out
        int port_poses_dump(const char *path);
        return port_poses_dump(poses_dump_out);
    }
    if (rig_dump_ids) { // --rig-dump: what draws a Medabot of those part ids (port_rig_dump.c), and out
        int port_rig_dump(const char *ids, const char *path);
        return port_rig_dump(rig_dump_ids, rig_dump_out);
    }
    if (maps_dump_mod) { // --maps-dump: the mod's maps built, each piece written, and out
        int port_mod_maps_dump(const char *mod_dir, const char *out_dir);
        return port_mod_maps_dump(maps_dump_mod, maps_dump_out);
    }
    if (mod_check_arg) // --mod-check: the mod's errors (or "ok: N bots") and out, no window
        return port_mod_check(mod_check_arg);
    { // the mods next to the exe (mods/<id>/, docs/MODS.md), or --mods <folder>
        char mods_dir[1024];
        if (mods_arg)
            snprintf(mods_dir, sizeof(mods_dir), "%s", mods_arg);
        else
            exe_dir_path(mods_dir, sizeof(mods_dir), "mods");
        port_mods_load(mods_dir);
        port_mods_lua_load(); // api 2: the scenes in Lua and their lines (port_mods_lua.c)
    }
    port_mod_maps_apply(NULL); // the per-area tables the game reads: the image's, until a save picks a ruleset
    if (song_mod_arg) { // --song-mod: its music/ used whatever the ruleset (the Studio's preview of a mod's song)
        char err[200] = "";
        if (port_music_load(song_mod_arg, "-song-mod", err, sizeof(err))) {
            fprintf(stderr, "--song-mod: %s\n", err);
            return 3;
        }
        port_music_use("-song-mod");
    }
    if (sPlaytestRs && !strncmp(sPlaytestRs, "mod:", 4) && !port_ruleset_mod(sPlaytestRs)) {
        fprintf(stderr, "--playtest: no ruleset %s (the mod is off or has an error: --mod-check)\n", sPlaytestRs);
        return 3;
    }
    if (scene_test_arg) { // --scene-test: a folder's scenes, as a mod's
        int port_scenes_test_load(const char *dir);
        if (port_scenes_test_load(scene_test_arg))
            return 1;
    }
    if (!orig_scenes) // the widescreen's scenes, in either screen mode (port_wide_scenes.h); --orig-scenes: as the image
        port_wide_scenes_apply((uint8_t *)gMapScripts);
    if (save_arg) // one save, as before
        port_save_open(save);
    else { // the save slots; the old medabots.sav becomes slot 1 (the title's Continue / New Game pick one)
        char dir[1024];
        if (slots_arg)
            snprintf(dir, sizeof(dir), "%s", slots_arg);
        else if (sPlaytestRs) // a playtest saves apart from the player's slots
            snprintf(dir, sizeof(dir), "%splaytest/", port_data_dir());
        else
            snprintf(dir, sizeof(dir), "%ssaves/", port_data_dir());
        port_slots_init(dir, slots_arg ? NULL : save);
    }
    port_watchdog_start(syms);
    SDL_SetMainReady();
    if (!port_video_init(scale))
        return 1;
    port_video_apply();
    port_audio_init(sWavPath, sMute || gPortHidden);
    *(volatile uint16_t *)(uintptr_t)0x04000130 = 0x3FF;
    // The BIOS leaves BG2 / BG3 with the identity matrix (PA = PD = 0x100). The title screen never writes BG2PD
    // and relies on it: with 0 every line of its beam layer reads map row 0 (stripes over the whole screen).
    *(volatile uint16_t *)(uintptr_t)0x04000020 = 0x100;
    *(volatile uint16_t *)(uintptr_t)0x04000026 = 0x100;
    *(volatile uint16_t *)(uintptr_t)0x04000030 = 0x100;
    *(volatile uint16_t *)(uintptr_t)0x04000036 = 0x100;
    AgbMain();
    return 0;
}

int main(int argc, char **argv) {
    return port_os_main(run, argc, argv);
}
