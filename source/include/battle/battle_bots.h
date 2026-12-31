#ifndef GUARD_BATTLE_BATTLE_BOTS_H
#define GUARD_BATTLE_BATTLE_BOTS_H

// Battle Medabots: team setup from the save, opponents, per-turn action and part selection (AI)

void battle_bots_load_parts(u32 rec, u32 n);
void clear_battle_bot_array(void);
void count_active_battle_bots(void);
void battle_setup_team_bots(void);
void battle_process_bot_actions_for_side(u32 side);
void init_opponent_bots(void);
// Luta do Koishimaru (so na Medarot 2 Core J; luta 252 em data/story/battles_new.json): o adversario e um espelho
// do time do jogador, com o nivel das Medalhas x1,5 (teto 100)
#define BATTLE_KOISHIMARU 252
void koishimaru_copy_team(void);
void battle_pick_all_ai_targets(void);
void process_bot_battle_turn(u32 rec);
void battle_bot_select_medaforce(u32 rec, u32 part);
void battle_bot_select_part(u32 rec, u32 part);
#if EXP_MEDACHANGE
u32 bot_can_medachange(u32 rec);
u32 bot_medachange_toggle(u32 rec);
void bot_medachange_tick(u32 rec);
void medachange_cross_icons(u32 rec, u32 mf);
#define BOT_IN_FORM(rec) (gBattleBots[rec].medachangeTurns != 0)
#if EXP_MEDACHANGE_DRIVE
// medachangePending under "medachange": "drive" (1 is also today's rule: the change is the whole action)
#define MEDACHANGE_WITH_ACTION 1 // the change comes with the chosen action (1-3 of the other side)
#define MEDACHANGE_PREVIEW 2     // the command menu shows the other side's actions
#define MEDACHANGE_ACTION_NEXT 3 // changed: its message is on screen, the chosen action follows
u32 medachange_drive_rule(void);                  // 1: the ruleset's Medachange is paid by the Drive
u32 bot_on_drives(u32 rec);                       // the part actions of rec's data are the Drives now
u32 bot_form_drive_mf(u32 rec, u32 action);       // Medaforce Drive action (1-3) costs, in the form or not
u32 bot_drive_cost(u32 rec, u32 action);          // the same for what action is now: 0 for a normal part
void medachange_preview(u32 rec, u32 on);         // the other side's actions and targets in rec's data / back
u32 medachange_commit(u32 rec, u32 action);       // the menu's choice while previewing; 0 when it is not
u32 medachange_refusal(u32 rec, u32 action);      // 0, or 1 + the gBattleMenuTexts entry that says why not
u32 medachange_action_type(u32 rec, u32 type);    // skill type of the chosen action (type: the one in the data now)
#else
#define bot_on_drives(rec) BOT_IN_FORM(rec)
#endif
u32 medachange_pool_take(u32 rec, u32 amount);
u32 medachange_pool_heal(u32 rec, u32 amount);
u32 bot_shown_armor(u32 rec, u32 part);
#endif
#if EXP_NAVI_EFFECTS
#define NAVI_MOD_PROX 1
#define NAVI_MOD_REMOTE 2
#define NAVI_MOD_MF 4      // Force Plant / Force Up: soma na barra de Medaforce no fim de cada acao do bot
#define NAVI_MOD_SPEED 3   // soma na propulsao das pernas so no andar (bot_move_delay_sub_propulsion)
void navi_mod_add(u32 rec, u32 type, s32 value, u32 actions, u32 self);
s32 navi_mod_sum(u32 rec, u32 type);
void navi_mod_tick(u32 rec);
u32 navi_drive_effect_apply(void);
// The Navi's [Equip] effects (gPartNaviEffect): passive on a normal part outside the Medachange form
#define NAVI_FX_BOOSTER 3
#define NAVI_FX_SCOPE 4
#define NAVI_FX_DETECT 6
#define NAVI_FX_GRAVITY 7
u32 navi_part_is_passive(u32 rec, u32 part);   // part 0-2
u32 navi_passive_part(u32 rec, u32 effect);    // the intact passive part with the effect, index + 1, or 0
void navi_log(const char *fmt, ...);           // "port: navi: ..." on stderr (PC only)
#endif
void battle_bot_advance_rotation(u32 rec);
void copy_team_slots_to_battle_bots(void);
void init_enemy_bot_medal(u8 i);
void init_opponent_bot_slots(void);
void select_bot_battle_action(u32 rec);
u32 part_blocked_by_effect(
    u32 rec,
    u32 part); // 1 if statusType == 0x2B and statusPart == part (guess: part sealed by a status effect)
u32 check_medaforce_availability(
    u32 rec, u32 slot, u32 random); // 0 = Medaforce slot chosen (battle_bot_select_medaforce), 1 = not available
void battle_ai_roll_part_order(void);
u32 bot_side_index(u32 rec, u32 opposite); // side of rec (0 team, 1 opponents), or the other side when opposite is 1

#endif // GUARD_BATTLE_BATTLE_BOTS_H
