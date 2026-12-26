#ifndef GUARD_BATTLE_M3_ACTIONS_H
#define GUARD_BATTLE_M3_ACTIONS_H

// Medarot 3 actions, techniques 60-70 (EXP_M3_ACTIONS; battle/m3_actions.c).

#if EXP_M3_ACTIONS
#define SKILL_M3_FIRST SKILL_REFLECT
#define SKILL_M3_LAST SKILL_AIL_CHANGE
#define IS_M3_SKILL(s) ((u32)(s) - SKILL_M3_FIRST <= SKILL_M3_LAST - SKILL_M3_FIRST)
#define M3_OP_FIRST 0x6B
#define M3_OP_SHUTDOWN 0x6B   // the Countdown ran out (script 71)
#define M3_OP_BUFF_CLEAR 0x6C // Buff Clear on the target
#define M3_OP_CLEAR 0x6D      // Scan Clear / Conceal Clear on the target's side
#define M3_OP_STANCE_BREAK 0x6E // Stance Disable on the target // action script opcodes 0x6B-0x7F are free in the game's table
#define M3_MSG_FIRST 0xE0 // battle messages 0xE0-0xEB (battle_message_print)
#define M3_MSG_LAST 0xEB

u32 m3_base_skill(u32 skill);
const u8 *action_script_of(u32 skill);
const u8 *skill_name_of(u32 skill);
const u8 *skill_help_of(u32 skill);
const u8 *m3_message(u32 msg);
void m3_script_op(u32 op);
void m3_log(const char *fmt, ...);
u8 m3_change_part(u32 which, u32 kind);
u32 m3_stance_check(void);
void m3_status_inflicted(u32 rec, u32 skill, u32 power);
u32 m3_status_tick(u32 rec);
u32 m3_countdown_expired(u32 rec);
u32 m3_buffs_blocked(u32 rec);
u32 m3_status_look(u32 type);
#define ACTION_SCRIPT(s) action_script_of(s)
#define SKILL_NAME(s) skill_name_of(s)
#define SKILL_HELP(s) skill_help_of(s)
#define AI_SKILL(s) m3_base_skill(s)
#else
#define ACTION_SCRIPT(s) gActionScripts[s]
#define SKILL_NAME(s) gSkillNames[s]
#define SKILL_HELP(s) gMedapartDetailHelpMessages[s]
#define AI_SKILL(s) (s)
#endif

#endif // GUARD_BATTLE_M3_ACTIONS_H
