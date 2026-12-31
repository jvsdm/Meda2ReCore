// Medarot 3 actions: techniques 60-70 (EXP_M3_ACTIONS). Spec: Medabots/specs/motor/changes/003-acoes-m3.md.
//
// The game's tables by technique have 60 entries (AI, names, help) or point 60-79 at the Sword's script and
// sequence. Every reader goes through the accessors here: a technique 60-70 gets our script, name and help, and
// borrows a "base" technique's AI entries and battle sequence (kBase).
// No writable static variables: in this decomp they go to ROM; the state lives in gBattleBots / gBattleWork.

#include "global.h"

#if EXP_M3_ACTIONS
#include "m3_text.inc"

#ifdef PORTABLE
#include <stdarg.h>
#include <stdio.h>
const char *port_ui_lang_code(void); // platform/pc/port_text.c
#endif

// The technique whose AI entries and battle sequence a technique 60-70 borrows.
static const u8 kBase[SKILL_M3_LAST - SKILL_M3_FIRST + 1] = {
    SKILL_CNTR_ATTK, // Reflect
    SKILL_CNTR_ATTK, // Damage Reduction
    SKILL_CNTR_ATTK, // Perfect Disable
    SKILL_BUG,       // Countdown
    SKILL_WAVE,      // Homesick
    SKILL_IMPAIR,    // Scan Clear
    SKILL_IMPAIR,    // Conceal Clear
    SKILL_IMPAIR,    // Buff Clear
    SKILL_IMPAIR,    // Stance Disable
    SKILL_CHANGE,    // Change (Speed)
    SKILL_CHANGE,    // Change (Ailment)
};

u32 m3_base_skill(u32 skill) {
    if (IS_M3_SKILL(skill))
        return kBase[skill - SKILL_M3_FIRST];
    return skill;
}

// Our action scripts, 60-70 and the shutdown (71); NULL = the base technique's.
// Script bytes: the game's opcodes (battle/action_script.c; 0x01 end_action, 0x3E counter_attack) and ours from
// M3_OP_FIRST.
static const u8 sStanceScript[] = {0x3E, 0x01}; // Reflect, Damage Reduction, Perfect Disable: the CntrAttk's stance

// Countdown, Homesick: the Destroy's script without its destroy_check, so no trap, guard or stance stops them; the
// status comes from status_attack (0x1F).
static const u8 sPassScript[] = {0x05, 0x03, 0x82, 0x81, 0x81, 0x81, 0x82, 0x06, 0x07, 0x03, 0x83, 0x81, 0x81,
                                 0x81, 0x83, 0x08, 0x0B, 0x0C, 0x0E, 0x0F, 0x10, 0x03, 0x86, 0x87, 0x87, 0x87,
                                 0x86, 0x11, 0x12, 0x13, 0x14, 0x18, 0x87, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E,
                                 0x1F, 0x20, 0x81, 0x21, 0x01};
static const u8 sClearScript[] = {0x06, 0x08, M3_OP_CLEAR, 0x01};         // Scan Clear, Conceal Clear
static const u8 sStanceBreakScript[] = {0x06, 0x08, M3_OP_STANCE_BREAK, 0x21, 0x01}; // then bot_defeat
static const u8 sBuffClearScript[] = {0x06, 0x08, M3_OP_BUFF_CLEAR, 0x01}; // like the Impair's
static const u8 sShutdownScript[] = {M3_OP_SHUTDOWN, 0x21, 0x01};           // the Countdown ran out: bot_defeat

static const u8 *PTR32 const sM3Scripts[SKILL_M3_SHUTDOWN - SKILL_M3_FIRST + 1] = {
    sStanceScript, sStanceScript, sStanceScript, sPassScript, sPassScript, sClearScript, sClearScript, sBuffClearScript, sStanceBreakScript, NULL,
    NULL, sShutdownScript,
};

const u8 *action_script_of(u32 skill) {
    if (skill - SKILL_M3_FIRST <= SKILL_M3_SHUTDOWN - SKILL_M3_FIRST) {
        const u8 *s = sM3Scripts[skill - SKILL_M3_FIRST];
        if (s != NULL)
            return s;
        return gActionScripts[skill == SKILL_M3_SHUTDOWN ? SKILL_SWORD : kBase[skill - SKILL_M3_FIRST]];
    }
    return gActionScripts[skill];
}

// The language shown (Meda2 ReCore's option); the GBA has only English.
static u32 m3_lang(void) {
#ifdef PORTABLE
    const char *code = port_ui_lang_code();
    u32 l;

    for (l = 0; code != NULL && l < M3_LANG_COUNT; l++) {
        const char *a = sM3Langs[l], *b = code;
        while (*a && (*a | 0x20) == (*b | 0x20))
            a++, b++;
        if (*a == *b || (*b == 0 && *a == '-') || (*a == 0 && *b == '-'))
            return l;
    }
#endif
    return 0;
}

const u8 *skill_name_of(u32 skill) {
    if (IS_M3_SKILL(skill))
        return sM3Text + sM3NameOff[m3_lang()][skill - SKILL_M3_FIRST];
    return (const u8 *)gSkillNames[skill];
}

const u8 *skill_help_of(u32 skill) {
    if (IS_M3_SKILL(skill))
        return sM3Text + sM3HelpOff[m3_lang()][skill - SKILL_M3_FIRST];
    return gMedapartDetailHelpMessages[skill];
}

const u8 *m3_message(u32 msg) {
    return sM3Text + sM3MsgOff[m3_lang()][msg - M3_MSG_FIRST];
}

// A line "port: m3: ..." on stderr (the tests read it); nothing on the GBA.
void m3_log(const char *fmt, ...) {
#ifdef PORTABLE
    va_list ap;

    fputs("port: m3: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
#endif
}

static const char *PTR32 const kStanceNames[3] = {"reflect", "damage reduction", "perfect disable"};

// Opcode 0x17 (script_op_counter_check), before the CntrAttk's own check: the target's stance is one of ours. It
// works on a hit that was not blocked, with a chance of 50% + the stance part's success (at most 95%):
// Reflect counters any damage (the CntrAttk only damage above its power), Damage Reduction takes the part's power off
// the damage (at least 1 is left), Perfect Disable nullifies the attack and ends the stance. Returns 1 when the
// stance is ours (the CntrAttk's check is then skipped).
u32 m3_stance_check(void) {
    struct BattleBot *t = &gBattleBots[gBattleWork.target];
    u32 skill = t->lastActionSkill, chance;

    if (!(t->stateFlags & 0x10) || skill - SKILL_REFLECT > SKILL_PERF_DISABLE - SKILL_REFLECT)
        return 0;
    if (t->lastAction - 1 > 2 || t->parts[t->lastAction - 1].armor == 0 || gBattleWork.hitResult != 0 ||
        gBattleWork.blockResult != 0)
        return 1;
    chance = 50 + t->parts[t->lastAction - 1].data[5];
    if (chance > 95)
        chance = 95;
    if (rng_next_byte() % 100 >= chance) {
        m3_log("%s failed on bot %d", kStanceNames[skill - SKILL_REFLECT], gBattleWork.target);
        return 1;
    }
    switch (skill) {
    case SKILL_REFLECT:
        if (gBattleWork.amount > 0)
            gBattleWork.hitResult = 3;
        break;
    case SKILL_DMG_REDUCE:
        gBattleWork.amount = gBattleWork.amount > (s16)t->defence + 1 ? gBattleWork.amount - t->defence : 1;
        break;
    default: // Perfect Disable
        gBattleWork.blockResult = 2;
        gBattleWork.nullifyReason = 5;
        t->stateFlags &= ~0x10;
        break;
    }
    m3_log("%s on bot %d, damage %d", kStanceNames[skill - SKILL_REFLECT], gBattleWork.target, gBattleWork.amount);
    return 1;
}

// The techniques Change (Speed) / Change (Ailment) turn a part into: the Medarot 3's Speed / Status attributes.
static const u8 kSpeedSet[] = {SKILL_SWORD,   SKILL_HAMMER, SKILL_RIFLE,     SKILL_CHAIN_GUN,
                               SKILL_MISSILE, SKILL_SCOUT,  SKILL_SHOT_TRAP, SKILL_BOOST_CHRG};
static const u8 kAilmentSet[] = {SKILL_BUG,  SKILL_VIRUS, SKILL_THUNDER, SKILL_FREEZE,    SKILL_WAVE,
                                 SKILL_HOLD, SKILL_FIRE,  SKILL_MELT,    SKILL_COUNTDOWN, SKILL_HOMESICK};

// Part id `id` of kind `kind` exists (armor > 0: the mod slots left empty are zeros) and its technique is in the set.
static u32 change_part_matches(u32 which, u32 id, u32 kind) {
    const u8 *rec = &gMedapartData[id * 64 + kind * 16];
    const u8 *set = which ? kAilmentSet : kSpeedSet;
    u32 n = which ? sizeof(kAilmentSet) : sizeof(kSpeedSet), i;

    if (rec[4] == 0)
        return 0;
    for (i = 0; i < n; i++)
        if (rec[1] == set[i])
            return 1;
    return 0;
}

// Change (Speed) (which 0) / Change (Ailment) (1): a random part of the kind (0 head, 1 right arm, 2 left arm) among
// all the loaded ones (the game's and the mods') whose technique is in the set, each as likely. Counted on the fly
// (no list kept: the original Change lists are fixed ROM tables); ids up to 255, as changePartId is one byte. None:
// the Change's own list.
u8 m3_change_part(u32 which, u32 kind) {
    u32 id, count = 0, pick;
    u32 last = MEDAPART_COUNT - 1 < 255 ? MEDAPART_COUNT - 1 : 255;

    for (id = 0; id <= last; id++)
        count += change_part_matches(which, id, kind);
    if (count == 0)
        return pick_random_change_part(0, kind);
    pick = (rng_next_byte() | (rng_next_byte() << 8)) % count;
    for (id = 0; id <= last; id++)
        if (change_part_matches(which, id, kind) && pick-- == 0)
            break;
    m3_log("change %d: kind %d -> part %d, technique %d", which, kind, id, gMedapartData[id * 64 + kind * 16 + 1]);
    return id;
}

// Statuses 63 Countdown, 64 Homesick, 67 Buff Clear (battle_inflict_status: timer = success, amount = power). The
// Countdown's time goes down as the power goes up: 400 / power, ticked -4 every 32 frames (the Medarot 3's Countdown
// parts have power 12-30: about 9 ticks at 12, 4 at 30); the success says only whether it hits.
void m3_status_inflicted(u32 rec, u32 skill, u32 power) {
    static const char *PTR32 const kNames[3] = {"countdown", "homesick", "buff clear"};

    if (skill == SKILL_COUNTDOWN)
        gBattleBots[rec].statusTimer = clamp_1_99(400 / (power ? power : 1));

    if (skill == SKILL_BUFF_CLEAR)
        m3_log("%s on bot %d", kNames[2], rec);
    else if (skill - SKILL_COUNTDOWN <= 1)
        m3_log("%s on bot %d", kNames[skill - SKILL_COUNTDOWN], rec);
}

// Every 32 frames (battle_tick_status_effect), before the timer: 1 = done, skip the rest. Countdown: at 0 it does not
// end but is marked expired (statusAmount 0xFF) until the bot's next action (m3_countdown_expired). Homesick: while
// the bot charges toward its order, power / 4 percent each tick to turn back (the order is erased, stateFlags bit 0).
u32 m3_status_tick(u32 rec) {
    struct BattleBot *b = &gBattleBots[rec];

    if (b->statusType == SKILL_COUNTDOWN) {
        if (b->statusAmount == 0xFF)
            return 1;
        if ((s32)b->statusTimer - 4 <= 0) {
            b->statusTimer = 1;
            b->statusAmount = 0xFF;
            m3_log("countdown over on bot %d", rec);
            return 1;
        }
    } else if (b->statusType == SKILL_HOMESICK) {
        if (b->chosenAction != 0 && !(b->stateFlags & 5) && rng_next_byte() % 100 < b->statusAmount / 4u) {
            b->stateFlags |= 1;
            m3_log("homesick: bot %d turns back", rec);
        }
    }
    return 0;
}

// action_phase_resolve_command: the actor's Countdown ran out, it acts the shutdown instead of its order.
u32 m3_countdown_expired(u32 rec) {
    return gBattleBots[rec].statusType == SKILL_COUNTDOWN && gBattleBots[rec].statusAmount == 0xFF;
}

// While Buff Clear lasts on a bot, Conceal / AutoRecover / Boost Charge give it nothing.
u32 m3_buffs_blocked(u32 rec) {
    return gBattleBots[rec].statusType == SKILL_BUFF_CLEAR;
}

// The status icon of statuses 63+ (status_sprites.c): Impair's for Countdown, Confusion's for Homesick, No
// Defense's for Buff Clear.
u32 m3_status_look(u32 type) {
    if (type == SKILL_COUNTDOWN)
        return SKILL_IMPAIR;
    if (type == SKILL_HOMESICK)
        return SKILL_CONFUSION;
    if (type == SKILL_BUFF_CLEAR)
        return SKILL_NO_DEFENSE;
    return type;
}

// Buff Clear on the target: its positive effects go (AutoRecover / Boost, Conceal, Power Up, Iron Wall, the attack
// bonuses, the status guards, the Navi's positive mods) and status 67 keeps new ones off.
static void buff_clear_apply(u32 rec) {
    struct BattleBot *b = &gBattleBots[rec];
    u32 i;

    b->buffType = b->buffPart = b->buffTimer = b->buffAmount = 0;
    b->evasionBonus = b->powerBonus = b->ironWallBonus = b->meleeBonus = b->rangedBonus = 0;
    b->statusGuardFlags = 0;
#if EXP_MEDACHANGE
    for (i = 0; i < 3; i++)
        if (b->naviModValue[i] > 0)
            b->naviModType[i] = b->naviModValue[i] = b->naviModLeft[i] = 0;
#else
    (void)i;
#endif
    battle_inflict_status(rec, SKILL_BUFF_CLEAR, gBattleWork.success, gBattleWork.amount);
}

// Stance Disable (68): a target that guards (Defence and the like, stateFlags bit 3) or holds a stance (CntrAttk,
// Reflect..., bit 4) with that part intact loses the part (the head: it is defeated, bot_defeat follows); the
// stance ends. Else it fails (0xE9). A Medachange form is not hit, as with the Destroy.
static u32 m3_stance_break(u32 rec) {
    struct BattleBot *b = &gBattleBots[rec];
    u32 part = b->lastAction - 1;

    if (!(b->stateFlags & 0x18) || part > 2 || b->parts[part].armor == 0
#if EXP_MEDACHANGE
        || BOT_IN_FORM(rec)
#endif
    ) {
        m3_log("stance break failed on bot %d (flags %x, last %d)", rec, b->stateFlags, b->lastAction);
        return 0xE9;
    }
    b->parts[part].armor = 0;
    b->stateFlags &= ~0x18;
    if (part == 0)
        add_bot_to_defeated_list(rec);
    m3_log("stance break on bot %d part %d", rec, part);
    return 0xE8;
}

// Scan Clear (65): the target's side loses its Scout bonus (traps[side].successBonus). Conceal Clear (66): the target's
// side loses its Conceal (each Medabot's evasionBonus). Only that: the side may Scout / Conceal again. Returns the
// message (0xEA when there was nothing to clear).
static u32 m3_clear(u32 rec) {
    u32 side = rec >= 3, i, any = 0;

    if (gBattleWork.actorSkill == SKILL_SCAN_CLEAR) {
        any = gBattleWork.traps[side].successBonus;
        m3_log("scan clear on side %d: %d -> 0", side, any);
        gBattleWork.traps[side].successBonus = 0;
        return any ? 0xE5 : 0xEA;
    }
    for (i = side * 3; i < side * 3 + 3; i++) {
        if (gBattleBots[i].evasionBonus)
            m3_log("conceal clear on bot %d: %d -> 0", i, gBattleBots[i].evasionBonus);
        any |= gBattleBots[i].evasionBonus;
        gBattleBots[i].evasionBonus = 0;
    }
    if (!any)
        m3_log("conceal clear on side %d: 0 -> 0", side);
    return any ? 0xE6 : 0xEA;
}

// Action script opcodes M3_OP_FIRST.. (battle_run_action_script), run every frame until they advance. Step 0
// applies, then the message shows (battle_message_show, as end_action shows the Navi's).
void m3_script_op(u32 op) {
    u32 rec = op == M3_OP_SHUTDOWN ? gBattleWork.actor : gBattleWork.target;

    if (gBattleWork.step == 0) {
        if (op == M3_OP_SHUTDOWN) {
            gBattleBots[rec].parts[0].armor = 0;
            gBattleBots[rec].statusType = gBattleBots[rec].statusTimer = gBattleBots[rec].statusAmount = 0;
            add_bot_to_defeated_list(rec);
            m3_log("bot %d shuts down", rec);
            gBattleWork.messageId = 0xE4;
        } else if (op == M3_OP_STANCE_BREAK) {
            gBattleWork.messageId = m3_stance_break(rec);
        } else if (op == M3_OP_CLEAR) {
            gBattleWork.messageId = m3_clear(rec);
        } else if (op == M3_OP_BUFF_CLEAR) {
            buff_clear_apply(rec);
            gBattleWork.messageId = 0xE7;
        } else {
            battle_script_advance();
            gBattleWork.runNextStep = 1;
            return;
        }
        gBattleWork.step = 1;
    }
    if (battle_message_show(gBattleWork.messageId))
        battle_script_advance();
}

#endif // EXP_M3_ACTIONS
