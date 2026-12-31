// The Medachange seen in the attack's scene (ruleset "medachange": "drive"): the change first, then the move, and the
// form's own way of moving in it. docs/superpowers/specs/2026-12-30-medachange-animacao-design.md. Only what the games
// themselves do: the body never turns nor stretches.
// - The change: the Medal evolution's flash (medal_level_up.c): the Medabot goes white, is gone for an instant and is
//   there in its other look, at once in its colours, as in the Medarot Navi. Meanwhile it moves as the kind of legs it
//   gets asks, in the game's own poses (kMoves). San-Ninja goes black: it goes with the clones of its form.
// - The moves: a form keeps the shift the game's poses give it; a beast adds the walkers' step, a flyer the hover of the
//   Navi's forms, and a sword's dash the Navi's leap onto the opponent and back.
// A Drive without a close-up scene (support, or the option that skips them) shows no change.
#include <string.h>
#include "port_game.h"
#include "engine/sprite_engine.h"
#include "port_mods.h"

extern int gPortFrame;
void medabot_sprite_slots_update(void);
int port_medachange_drive_rule(void); // port_medachange.c

static int sMorph = -1, sWaitBot = -1, sShowForm;
static int sDash, sDashT, sFrame;
static int sReady; // the pose line it got ready with: 9 (HAMMER, FREEZE, HOLD) leaps by itself
static int sLeap, sLeapT, sHide; // the leap on (1 to the opponent, 2 back) and its frame; the body not drawn
static int sKind, sBack, sSwapAt, sHoverT, sGone;

static int form_leg_type(void) { // of the acting Medabot: 100 flying ... 0 not in a form
    const struct BattleBot *b = &gBattleBots[gBattleWork.actor];
    if (!b->medachangeTurns || !gNaviMedachange[b->parts[3].partId] || !port_medachange_drive_rule())
        return 0;
    return b->parts[3].data[1];
}

// The move script's commands (battle_sequence.c): 0 begins, 1 actor_pose, 2 dash, 3 camera, 4 home
// and 5 actor_move (arg: the direction).
void port_form_event(int what, int arg) {
    if (what == 2)
        sDash = 1, sDashT = 0;
    else if (what != 3)
        sDash = 0;
    if (what == 1 && !sDash)
        sReady = arg;
    if (what == 2)
        sLeap = sReady == 0, sLeapT = 0;
    else if (what == 5 && arg == 24)
        sLeap = 2, sLeapT = 0;
    else if (what == 0 || what == 4)
        sLeap = 0;
    if (gNaviMedachange[gBattleBots[gBattleWork.actor].parts[3].partId] && port_medachange_drive_rule())
        navi_log("form event %d %d at %d", what, arg, gPortFrame);
}

#define LEAP_UP 28
#define LEAP_FROM 41 // frames of run before it leaves the ground: it lands with the blow (71 after the dash begins)
#define LEAP_LONG 30 // in the air
static int leap_height(void) {
    int t = sLeap == 1 ? sLeapT - LEAP_FROM : sLeapT, n = LEAP_LONG;
    if (!sLeap || t < 0 || t > n)
        return 0;
    return LEAP_UP * 4 * t * (n - t) / (n * n);
}

int port_form_hidden(u32 slot) {
    return sHide && slot == (gBattleWork.actorSideFlags & 2 ? 1u : 0u);
}

// px down of the acting form, as drawn
s32 port_form_step(u32 slot, u32 legs) {
    static const s8 kStep[10] = {0, -1, -3, -4, -5, -4, -3, -2, -1, 0}; // the walkers' own step, up from the ground
    static const s8 kHover[4] = {0, -2, -3, -1};                         // the Navi's forms
    int type = form_leg_type();
    if (!gGameWork.inCloseup || sMorph >= 0 || (int)legs <= NUM_MEDABOTS + 1 ||
        slot != (gBattleWork.actorSideFlags & 2 ? 1u : 0u))
        return 0;
    if (sFrame != gPortFrame)
        sFrame = gPortFrame, sDashT++, sLeapT++;
    if (leap_height())
        return -leap_height();
    if (type == 100)
        return kHover[(gPortFrame - sHoverT) / 10 % 4];
    return sDash && (type == 102 || type == 103) ? kStep[sDashT % 10] : 0;
}

void port_form_change(u32 bot, u32 to_form) {
    sWaitBot = (int)bot;
    sShowForm = !to_form;
}

void port_form_forget(void) {
    sWaitBot = -1, sMorph = -1, sDash = 0, sLeap = 0, sHide = 0;
}

u32 port_form_shown(u32 bot, u32 now) {
    return gGameWork.inCloseup && (int)bot == sWaitBot ? (u32)sShowForm : now;
}

// One stretch of a change: until frame `end`, to key `key` of pose line `line`, the whole body at down / ahead (px from
// its place). A stretch with `swap` starts with the other look, already in
// key swap - 1 of that pose at sdown / sahead.
struct FormMove {
    u8 end, line, key, swap;
    s8 down, ahead, sdown, sahead;
};
#define STAND 0x29
#define BEND 12 // keys 4-5: over its front, the hands near the ground
#define RUN 0   // key 3: stretched ahead, in the air
#define WAIT 10 // the scene opens

// By the form's legs, to it and back. Four stretches: ready, go, the new look comes, it settles.
static const struct FormMove kMoves[5][2][4] = {
    { // 0: multi-leg: falls on its front legs
        {{WAIT + 12, BEND, 4, 0, 4, 2, 0, 0},
         {WAIT + 21, BEND, 5, 0, 9, 10, 0, 0},
         {WAIT + 27, STAND, 0, 1, 3, 15, -6, 11},
         {WAIT + 32, STAND, 0, 0, 0, 15, 0, 0}},
        {{WAIT + 10, STAND, 0, 0, 3, -2, 0, 0},
         {WAIT + 19, STAND, 0, 0, -3, 3, 0, 0},
         {WAIT + 26, BEND, 4, 6, 6, 6, 9, 7},
         {WAIT + 40, STAND, 0, 0, 0, 0, 0, 0}},
    },
    { // 1: wheels, tanks: down on its front, and rolls ahead
        {{WAIT + 12, BEND, 4, 0, 4, 2, 0, 0},
         {WAIT + 21, BEND, 5, 0, 9, 8, 0, 0},
         {WAIT + 27, STAND, 0, 1, 1, 11, -3, 6},
         {WAIT + 40, STAND, 0, 0, 0, 16, 0, 0}},
        {{WAIT + 10, STAND, 0, 0, 1, -3, 0, 0},
         {WAIT + 19, STAND, 0, 0, 0, 3, 0, 0},
         {WAIT + 26, BEND, 4, 6, 6, 6, 9, 7},
         {WAIT + 40, STAND, 0, 0, 0, 0, 0, 0}},
    },
    { // 2: flying: leaps over its front, glides down to its place
        {{WAIT + 12, BEND, 4, 0, 8, 0, 0, 0},
         {WAIT + 21, RUN, 3, 0, -20, 8, 0, 0},
         {WAIT + 31, STAND, 0, 1, -15, 13, -20, 9},
         {WAIT + 48, STAND, 0, 0, 0, 15, 0, 0}},
        {{WAIT + 10, STAND, 0, 0, 3, 0, 0, 0},
         {WAIT + 19, STAND, 0, 0, -12, 3, 0, 0},
         {WAIT + 29, BEND, 4, 4, 8, 4, -12, 4},
         {WAIT + 42, STAND, 0, 0, 0, 0, 0, 0}},
    },
    { // 3: hover: the same, lower
        {{WAIT + 12, BEND, 4, 0, 7, 0, 0, 0},
         {WAIT + 21, RUN, 3, 0, -11, 5, 0, 0},
         {WAIT + 31, STAND, 0, 1, -8, 8, -11, 6},
         {WAIT + 46, STAND, 0, 0, 0, 10, 0, 0}},
        {{WAIT + 10, STAND, 0, 0, 2, 0, 0, 0},
         {WAIT + 19, STAND, 0, 0, -8, 2, 0, 0},
         {WAIT + 28, BEND, 4, 4, 7, 3, -8, 3},
         {WAIT + 41, STAND, 0, 0, 0, 0, 0, 0}},
    },
    { // 4: bipeds and the aquatic: crouches and stands
        {{WAIT + 12, BEND, 4, 0, 6, 0, 0, 0},
         {WAIT + 21, BEND, 4, 0, 7, 1, 0, 0},
         {WAIT + 29, STAND, 0, 1, 0, 3, 4, 2},
         {WAIT + 34, STAND, 0, 0, 0, 3, 0, 0}},
        {{WAIT + 10, STAND, 0, 0, 3, 0, 0, 0},
         {WAIT + 19, STAND, 0, 0, 4, 0, 0, 0},
         {WAIT + 27, BEND, 3, 5, 5, 0, 7, 0},
         {WAIT + 40, STAND, 0, 0, 0, 0, 0, 0}},
    },
};
#define WHITE_IN (m[1].end - 17) // 16 frames to white, as the evolution's, full on the old look's last; then the third stretch
#define DONE 80
#define GONE 6         // frames with nothing there (the Navi's 3 to 6)
#define FORM_NINJA 26  // San-Ninja

static int form_kind(u32 bot) { // of the legs it gets, or had
    u32 legs = gBattleBots[bot].parts[3].partId, form = gNaviMedachange[legs];
    const u8 *own = port_mods_form_legs(legs); // a mod bot's
    switch (own ? own[0] : form ? gNaviFormLegs[(form - 1) * 6] : 0) {
    case 100: return 2;
    case 101: return 3;
    case 102: return 0;
    case 103:
    case 106: return 4; // the aquatic forms stand (San-Ninja, Home Carry)
    default: return 1;
    }
}

// The body goes on to a key of a pose, there in `left` frames (1: now), the whole of it at down / ahead
static void form_pose(u32 side, int line, int key, int left, int down, int ahead) {
    struct InterpEnt *nodes = (struct InterpEnt *)SPRITE_TREE_OAMS_ADDR(side);
    s32 x = nodes[1].offsetX, y = nodes[1].offsetY;
    u8 ends[256];
    u32 anim;
    get_active_bot_part_index_and_load_values(side);
    anim = gPoseAnimIds[line][gLegPartPoseSets[BATTLE_PART_IDS[3]]];
    memset(ends, left, sizeof(ends));
    ((struct SpriteTree *)SPRITE_TREE_ADDR)->oams = (struct SpriteNodeOam *)nodes;
    int keys = 0;
    while (gPoseKeyframeEnds[anim][keys])
        keys++;
    if (key >= keys)
        key = keys - 1;
    interpolate_entity_positions(nodes, gPoseKeyframeAngles[anim], gPoseKeyframeOffsets[anim], ends, anim,
                                 left > 1 ? 0 : 1, key, 0x40, keys);
    nodes[1].offsetX = left > 1 ? x + ((down << 8) - x) / left : down << 8;
    nodes[1].offsetY = left > 1 ? y + ((ahead << 8) - y) / left : ahead << 8;
}

// The move's script starts as the scene opens, with the standing pose still 16 frames from its end, and counts on them
// (wait_pose). The change takes the pose's place, so where both poses were is kept as it begins and put back as it ends:
// without it a NAPALM left 15 frames early and flew under its target.
static void pose_mark(int put_back) {
    static u8 frame[2], key[2], pose[2];
    static u32 done[2];
    int i;
    for (i = 0; i < 2; i++) {
        u8 *f = (u8 *)SPRITE_TREE_POSE_FRAME_ADDR + i, *k = (u8 *)SPRITE_TREE_POSE_KEY_ADDR + i;
        u8 *p = i ? &gBattleWork.closeupRightPose : &gBattleWork.closeupLeftPose;
        if (put_back) {
            *f = frame[i], *k = key[i], *p = pose[i];
            if (i)
                gBattleWork.closeupRightPoseDone = done[i];
            else
                gBattleWork.closeupLeftPoseDone = done[i];
        } else {
            frame[i] = *f, key[i] = *k, pose[i] = *p;
            done[i] = i ? gBattleWork.closeupRightPoseDone : gBattleWork.closeupLeftPoseDone;
        }
    }
}

// Each frame of the attack's scene, before its script: 1 while the change is on.
u32 port_form_prelude(void) {
    u32 side = gBattleWork.actorSideFlags & 2 ? 1 : 0;
    u16 banks = side ? 0x0F00 : 0x00F0;
    const struct FormMove *m;
    int i, end = 0, dark;
    if (sMorph < 0) {
        if (sWaitBot != (int)gBattleWork.actor)
            return 0;
        sMorph = 0;
        sKind = form_kind(sWaitBot);
        sBack = sShowForm;
        sGone = 0;
        pose_mark(0);
        return 1;
    }
    dark = gNaviMedachange[gBattleBots[gBattleWork.actor].parts[3].partId] == FORM_NINJA;
    if (sHide && ++sGone <= GONE)
        return 1; // the change holds
    sHide = 0;
    sMorph++;
    m = kMoves[sKind][sBack];
    if (sMorph > WAIT)
        *(side ? &gBattleWork.closeupRightPose : &gBattleWork.closeupLeftPose) = STAND | 0x80; // over: moved from here
    if (sMorph == WHITE_IN) {
        palette_backup_from_hardware();
        play_sound_effect(0x51);
    }
    for (i = 0; i < 4; end = m[i++].end) {
        int start = end ? end : WAIT;
        if (sMorph == start + 1 && m[i].swap) {
            sWaitBot = -1;
            gSpriteWork->oamCount = 0; // this frame's sprites are the old look's
            gSpriteWork->affineIdx = 0;
            setup_battle_medapart_scenes(); // queued,
            medabot_sprite_slots_update();
            gSpriteWork->oamCount = 0;
            init_battle_scene_backgrounds(); // loaded,
            sHide = 1;
            form_pose(side, m[i].line, m[i].swap - 1, 1, m[i].sdown, m[i].sahead);
            gSpriteWork->oamCount = 0;
            gSpriteWork->affineIdx = 0;
            init_battle_scene_backgrounds(); // drawn
            palette_backup_from_hardware();
            sSwapAt = sMorph;
            navi_log("form bot %d %s, move %d, at %d", gBattleWork.actor, sBack ? "off" : "on", sKind, gPortFrame);
        } else if (sMorph > start && sMorph <= m[i].end)
            form_pose(side, m[i].line, m[i].key, m[i].end - sMorph + 1, m[i].down, m[i].ahead);
    }
    i = sWaitBot >= 0 ? (sMorph - WHITE_IN) * 2 : 0; // the new look: at once in its colours
    if (sMorph >= WHITE_IN && (sWaitBot >= 0 || sMorph <= sSwapAt + 1))
        obj_palettes_blend_masked_now(dark ? 0 : 0x7FFF, i > 32 ? 32 : i, banks);
    if (sMorph < DONE && sMorph <= m[3].end + 6)
        return 1;
    sMorph = -1;
    sHoverT = gPortFrame;
    pose_mark(1);
    return 0;
}
