// Game state 6: the screens around a Robattle. Before it: the mosaic flash and stripe wipe over the field,
// loading the encounter (random encounter enemies, battlefield), the opponent's line, the Rubberobo option
// and team select. After it: the battle count, the part won (with its detail page), experience and Medal
// level-up, the loss path (part taken, no Medabots left), and the exit back to the field.
// Entry point prebattle_screen_update (sub-states in gPrebattleScreenHandlers). Hands over to state 7
// (battle/robattle) and back to the field (game mode 1).

#include "global.h"
#ifdef PORTABLE
void port_ui_text(int screen); // platform/pc/port_text.c
int port_ruleset_encounters(const u8 **setups, const u16 **first, const u16 **list, u8 *percent, const u8 **phase,
                            const u8 **chance, u32 story_phase);
const u8 *port_encounter_setup(u32 id, int fixed, u32 story_phase, const u8 *image); // platform/pc/port_rulesets.c
const u8 *port_mod_battle(u32 id, const u8 *game); // platform/pc/port_mod_battles.c: a mod's battles/NNN.json
void port_log_battle_missing(u32 id);
int port_battle_wide(void);
void port_battle_wide_set(int id);
int port_area_battle_pick(u32 area, u32 roll);
const void *port_mod_battle_line(const void *game); // a mod battle's "speaker" (port_mod_battles.h), else the game's
const void *port_mod_battle_after(const void *game);
const u8 *port_mod_battle_name(const u8 *game);
const u8 *port_area_encounters(u32 area, const u8 *image);
int port_mod_encounter_groups(u32 area, u32 story_phase, const u8 **groups, u8 *chance, int max);
int port_setup_present(const u8 *rec); // platform/pc/port_bots.c: every opponent's bot exists in this run
#else
#define port_ui_text(screen)
#endif
#include "constants/skill_sprites.h"
#include "constants/sprites.h"

#ifdef PORTABLE
// memberResults[i][0] holds the levelled-up Medal's id + 1 in a byte; on PC the id can pass 255, so it is kept here.
static u16 sResultMedal[3];
#define RESULT_MEDAL(i) sResultMedal[i]
// the transform's "before": the Medal and form it was (a mod's "evolve" changes the Medal itself)
static u16 sResultOldMedal[3];
static u8 sResultOldForm[3];
u16 gPortTransformOldMedal; // medal_level_up.c draws these first
u8 gPortTransformOldForm;
int port_medal_evolve(int id, int level, const unsigned char *skill_levels); // platform/pc/port_mod_medals.c
#else
#define RESULT_MEDAL(i) (gBattleWork.memberResults[i][0] - 1)
#endif

static void load_encounter_into_battle_setup(void);
static void prebattle_draw_opponent_name(void);
static void prebattle_draw_battlefield_name(void);
static void load_opponent_medabot_sprites(void);
static void update_all_battle_sprite_orbits(void);
static void prebattle_init_rubberobo_sprite(void);
static void afterbattle_choose_won_part(void);
static s32 afterbattle_broken_part_chance(void);
static void setup_battle_result_sprite(void);
static void afterbattle_pulse_new_sprite(void);
static void setup_battle_result_sprite_animation(void);
static void prebattle_score_add_opponent_levels(void);
static void accumulate_alive_bot_score(void);
static void prebattle_score_add_level_gap(void);
static void calc_medaforce_gauge_from_damage(void);
static void battle_score_add_time_bonus(void);
static void battle_check_medal_level_up(void);

// Game state 6, "Get ready to Robattle" (runtime-checked from the debug Battle entry): sub-states 0-5
// flash a mosaic over the field three times, 6-7 wipe the screen in stripes, 8 loads the encounter,
// 9 loads the pre-battle screen graphics.
void prebattle_screen_update(void) {
    u32 fill;

    if (gVBlankOamMode == 2) {
        fill = 0x200;
        DmaSet(3, &fill, gSpriteWork->oamBuf, 0x85000100);
    }
    gPrebattleScreenHandlers[gGameSubState]();
}

void prebattle_mosaic_start(void) {
    REG_BG0CNT |= 0x40;
    REG_BG1CNT |= 0x40;
    REG_BG2CNT |= 0x40;
    REG_BG3CNT |= 0x40;
    play_song(8);
    gGameWork.repeatCounter = 0;
    gGameSubState++;
}

void prebattle_mosaic_grow_init(void) {
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void prebattle_mosaic_grow(void) {
    REG_MOSAIC = gGameWork.stepCounter + (gGameWork.stepCounter << 4);
    gGameWork.stepCounter += 2;
    if (gGameWork.stepCounter == 16)
        gGameSubState = 5;
}

void prebattle_mosaic_shrink_init(void) {
    gGameWork.stepCounter = 16;
    gGameSubState++;
}

void prebattle_mosaic_shrink(void) {
    u32 mosaic_size = gGameWork.stepCounter - 2;

    gGameWork.stepCounter = mosaic_size;
    REG_MOSAIC = gGameWork.stepCounter + (gGameWork.stepCounter << 4);
    if ((u8)mosaic_size == 0)
        gGameSubState = 5;
}

void prebattle_mosaic_repeat(void) {
    if (gGameWork.repeatCounter <= 2) {
        if (gGameWork.repeatCounter & 1)
            gGameSubState = 1;
        else
            gGameSubState = 3;
        gGameWork.repeatCounter++;
    } else
        gGameSubState++;
}

void prebattle_wipe_init(void) {
    REG_DISPCNT |= 0x100;
    REG_BG0CNT = 0x500;
    gBg0Scroll.x = 0;
    gBg0Scroll.y = 0;
    lz_decompress_dispatch(gPrebattleWipeTiles, (void *)(BG_VRAM + 0x2600));
    DmaSet(3, gPrebattleWipePalette, 0x050001A0, 0x84000008);
    gGameWork.listTab = 0;
    gGameWork.subCounter = 0;
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void prebattle_wipe(void) {
    s32 start, i;

    if (gGameWork.subCounter <= 4)
        start = 0;
    else
        start = gGameWork.subCounter - 4;
    for (i = start; i <= gGameWork.subCounter; i++) {
        if (i <= 14)
            vram_fill_tilemap_rect(1, 20, i, 0, REG_BG0CNT, gGameWork.subCounter - i - 0x2ED0);
    }
    for (i = start; i <= gGameWork.subCounter; i++) {
        if (i <= 14)
            vram_fill_tilemap_rect(1, 20, 29 - i, 0, REG_BG0CNT, gGameWork.subCounter - i - 0x2ED0);
    }
    if (++gGameWork.subCounter > 19)
        gGameSubState++;
}

void prebattle_load_encounter(void) {
    u32 zero0, zero1;

    load_encounter_into_battle_setup();
    gGameWork.battleOver = 0;
    zero0 = 0;
    CpuFastSet(&zero0, (void *)0x05000200, 0x01000080);
    zero1 = 0;
    CpuFastSet(&zero1, (void *)0x05000000, 0x01000080);
    gGameSubState++;
}

void prebattle_load_gfx(void) {
    u32 zero;

    clear_bg_scroll();
    REG_DISPCNT &= 0xE0FF;
    REG_BG0CNT = 0x500;
    REG_BG1CNT = 0x1801;
    REG_BG2CNT = 0x590A;
    REG_BG3CNT = 0x5B0B;
    lz_decompress_dispatch(gPrebattleBgTiles, (void *)BG_CHAR_ADDR(1));
    lz_decompress_dispatch(gLegTypePedestalTiles, (void *)(BG_VRAM + 0x6000));
    lz_decompress_dispatch(gLegTypePedestalTiles2, (void *)(BG_VRAM + 0x6200));
    lz_decompress_dispatch(gPrebattleObjTiles, (void *)(OBJ_VRAM0 + 0x2800));
    port_ui_text(22); // PC: the Rubberobo Medal prompt's button and words at the window's resolution
    lz_decompress_dispatch(gSpriteFontTiles, (void *)(OBJ_VRAM0 + 0x7400));
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG0CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG1CNT, 0);
    set_tilemap_and_decompress_bg(0, 0, gPrebattleBg1Tilemap, REG_BG1CNT, 0x200);
    DmaSet(3, gPrebattleBgPalette, BG_PAL_BACKUP_ADDR(0), 0x84000070);
    DmaSet(3, gLegTypePedestalPalette, BG_PAL_BACKUP_ADDR(8), 0x84000008);
    DmaSet(3, gLegTypePedestalPalette2, BG_PAL_BACKUP_ADDR(9), 0x84000008);
    DmaSet(3, gMenuObjPalettes, OBJ_PAL_BACKUP_ADDR(0), 0x84000040);
    DmaSet(3, gGradientPaletteYellow + 0xB0, OBJ_PAL_BACKUP_ADDR(12), 0x84000008);
    DmaSet(3, gGradientPaletteYellow, OBJ_PAL_BACKUP_ADDR(13), 0x84000008);
    DmaSet(3, gPrebattleObjPalette, OBJ_PAL_BACKUP_ADDR(10), 0x84000008);
    DmaSet(3, gPartIconSpritePalette, OBJ_PAL_BACKUP_ADDR(11), 0x84000008);
    decompress_tileset_to_vram(gBattleWork.battlefield, 1);
    zero = 0;
    DmaSet(3, &zero, gSpriteEntries, 0x85000800);
    REG_DISPCNT |= 0x1F60;
    prebattle_draw_opponent_name();
    prebattle_draw_battlefield_name();
    load_opponent_medabot_sprites();
    init_opponent_medabot_sprites();
    draw_opponent_leg_type_icons();
    prebattle_init_rubberobo_sprite();
    battlefield_load_params();
    apply_battle_blend_effect_a();
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

// guess: fades the sprites in from white (state 6 sub 10)
void prebattle_fade_in(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gGameWork.stepCounter <= 8) {
        bg_palettes_blend_masked_now(0, 32 - gGameWork.stepCounter * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0, 32 - gGameWork.stepCounter * 4, 0xFFFF);
        gGameWork.stepCounter++;
    } else
        gGameSubState++;
}

void prebattle_open_text_window(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    text_window_init(1, 0, 0);
    gGameSubState++;
}

void prebattle_show_opponent_line(void) {
    update_scroll_movement_a();
#ifdef PORTABLE
    if (run_message(port_mod_battle_line(gOpponentPreBattleMessages[gBattleWork.encounterMessage]))) {
#else
    if (run_message(gOpponentPreBattleMessages[gBattleWork.encounterMessage])) {
#endif
        update_all_battle_sprite_orbits();
        gGameWork.stepCounter = 8;
        gGameWork.repeatCounter = 8;
        gGameSubState++;
    }
    update_all_battle_sprite_orbits();
}

// START (with a Rubberobo Medal, item 50, outside debug battles) asks to use it; A starts the battle
void prebattle_wait_for_start_input(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if ((KEYS_LO(gNewKeys) & START_BUTTON) && get_item_quantity_by_id(50) && gFieldWork.fixed_battle == 0) {
        play_sound_effect(4);
        gGameSubState++;
    } else if (KEYS_LO(gNewKeys) & A_BUTTON) {
        play_sound_effect(4);
        gGameSubState = 32;
    }
}

void prebattle_rubberobo_open_window(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (game_state_execute_handler_a()) {
        text_window_init(1, 2, 0);
        gGameSubState++;
    }
}

void prebattle_rubberobo_ask(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (run_message(gMenuMessages[20])) {
        open_choice_menu(1, 22, 7);
        gGameSubState++;
    }
}

void prebattle_rubberobo_choice(void) {
    u32 choice;

    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    choice = poll_choice_menu();
    if (choice) {
        if ((choice >> 4) == 0) {
            message_next();
            gGameSubState++;
        } else
            gGameSubState = 32;
    }
}

void prebattle_rubberobo_use(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (run_message(gMenuMessages[21])) {
        fade_out_music(8);
        item_remove_quantity(50, 1);
        gGameSubState++;
    }
}

void prebattle_fade_out_init(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    palette_backup_from_hardware();
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void prebattle_fade_out(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gGameWork.stepCounter <= 8) {
        bg_palettes_blend_masked_now(0, gGameWork.stepCounter * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0, gGameWork.stepCounter * 4, 0xFFFF);
        gGameWork.stepCounter++;
    } else
        gGameSubState++;
}

void prebattle_clear_screen(void) {
    set_blend_effect_mode(0, 0, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG0CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG1CNT, 0);
    clear_battle_sprite_slot(0, 0x80);
    gGameSubState++;
}

void prebattle_rubberobo_load_field(void) {
    area_load_graphics();
    blend_set_alpha_12_10();
    setup_blend_effect(0x40, 0x2F00, 5, 16, 16, 16, 12, 10, 0);
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

// Rubberobo Medal used (runtime-checked: "You avoided the Robattle!", then back in the field): fade the field
// back in and skip the battle.
void prebattle_rubberobo_return_to_field(void) {
    if (gGameWork.stepCounter <= 16) {
        blend_effect_update();
        bg_palettes_blend_masked_now(0, 32 - gGameWork.stepCounter * 2, 0xFFFF);
        obj_palettes_blend_masked_now(0, 32 - gGameWork.stepCounter * 2, 0xFFFF);
        gGameWork.stepCounter++;
    } else {
        gVBlankCallback = empty_callback;
        return_to_field();
    }
}

// A on the pre-battle screen: Medabots screen in team select mode (game state 3, medabotsMode = 2)
void prebattle_open_team_select(void) {
    mem_fill8(&gGameWork.medabotsMode, 0x14, 0);
    gGameWork.medabotsMode = 2;
    gGameState = MODE0_STATE_MEDABOTS;
    gGameSubState = 0;
}

// Game state 6 sub-states 48+ = after the Robattle (runtime-checked from a debug battle,
// re/scratch/afterbattle_probe.txt): 53 opponent line, 55-61 Medapart won (START = details),
// 64-65 experience, 66+ Medal level-ups and Medaforces per team member (resultsMember)
void afterbattle_count_battle(void) {
    inc_u16_saturating(&gRobattleCounts[0], 9999);
    if (gGameWork.battleResult == 1) {
        inc_u16_saturating(&gRobattleCounts[1], 9999);
#if EXP_MEDALIA
        if (gGameWork.skipBotSetup != 1) // not a link battle
            port_medalia_battle_won();
#endif
        play_song(14);
    } else
        play_song(15);
    gGameSubState++;
}

void afterbattle_check_won(void) {
    update_scroll_movement_a();
    if (gGameWork.battleResult == 1)
        gGameSubState++;
    else
        gGameSubState = 0x70;
}

void afterbattle_show_opponent_line(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
#ifdef PORTABLE
    if (run_message(port_mod_battle_after(gOpponentAfterBattleMessages[gBattleWork.encounterMessage])) &&
#else
    if (run_message(gOpponentAfterBattleMessages[gBattleWork.encounterMessage]) &&
#endif
        (KEYS_LO(gNewKeys) & (A_BUTTON | B_BUTTON))) {
        gGameWork.endModeStep = 0;
        play_sound_effect(13);
        gGameSubState++;
    }
}

void afterbattle_close_opponent_line(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (game_state_execute_handler_b()) {
        message_next();
        gGameSubState++;
    }
}

void afterbattle_give_part(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gFieldWork.battle_flags & 0xF) {
        gFieldWork.battle_flags = 0;
        gGameSubState = 62;
    } else {
        afterbattle_choose_won_part();
        if (medapart_get_counts(WON_PART_ID, gBattleWork.wonPartKind))
            gBattleWork.wonPartNew = 0;
        else
            gBattleWork.wonPartNew = 1;
        medapart_add_quantity(WON_PART_ID, gBattleWork.wonPartKind, 1);
        gGameSubState++;
    }
}

void afterbattle_load_part_name(void) {
    const u32 *tbl;

    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite_animation();
    copy_bytes(gPartKindNames[gBattleWork.wonPartKind], gGameWork.textBuf, 14);
    tbl = gMedapartNames[0];
    copy_bytes((const void *)tbl[WON_PART_ID * 4 + gBattleWork.wonPartKind], gGameWork.textBuf + 20, 15);
    gGameSubState++;
}

void afterbattle_show_part_acquired(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    if (run_message(gBattleMessages[107])) {
        if (gBattleWork.wonPartNew)
            gGameSubState++;
        else
            gGameSubState = 60;
    }
}

// guess: new Medapart: "NEW" sprite (sprite 1, sound 0x2A)
void afterbattle_load_new_part_sprite(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    lz_decompress_dispatch(gNewPartSpriteTiles, (void *)(OBJ_VRAM0 + 0x2400));
    DmaSet(3, gResultSpritePalettes, 0x05000340, 0x84000008);
    gSpriteEntries[1].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(1) | SPRITE_FLAG_AFFINE |
                              SPRITE_FLAG_DOUBLE_SIZE | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[1].frame_table = 0;
    gSpriteEntries[1].x = 0xC0;
    gSpriteEntries[1].y = 0x60;
    gSpriteEntries[1].palette = 10;
    gSpriteEntries[1].order = 0xC0;
    gSpriteEntries[1].frame = 0x5900;
    gSpriteEntries[1].scale_y = 0x40;
    gSpriteEntries[1].scale_x = 0x40;
    gSpriteEntries[1].work[FX_SPR_STEP] = 0;
    gSpriteEntries[1].work[NEW_SPR_SHRINK] = 0;
    play_sound_effect(0x2A);
    gGameSubState++;
}

void afterbattle_animate_new_part_sprite(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    if (advance_sprite_anim_frame(1, 0))
        gGameSubState++;
}

void afterbattle_load_part_icon_sprite(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    afterbattle_pulse_new_sprite();
    lz_decompress_dispatch(gPartIconSpriteTiles, (void *)(OBJ_VRAM0 + 0x6C00));
    DmaSet(3, gPartIconSpritePalette, 0x05000360, 0x84000008);
    gSpriteEntries[2].flags = SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(1) | SPRITE_FLAG_PART_PALETTE;
    gSpriteEntries[2].frame_table = 0;
    gSpriteEntries[2].x = 8;
    gSpriteEntries[2].y = 0x50;
    gSpriteEntries[2].palette = 11;
    gSpriteEntries[2].order = 0xC0;
    gSpriteEntries[2].frame = 0x5A00;
    gGameSubState++;
}

void afterbattle_part_details_input(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    afterbattle_pulse_new_sprite();
    if (KEYS_LO(gNewKeys) & (A_BUTTON | B_BUTTON)) {
        clear_battle_sprite_slot(1, 2);
        gVBlankOamMode = 0;
        play_sound_effect(13);
        gGameSubState++;
    } else if (KEYS_LO(gNewKeys) & START_BUTTON) {
        play_sound_effect(4);
        gGameSubState = 0x60;
    }
}

// Some opponents (gBattleWork.rubberoboReward) also hand over a Rubberobo Medal (item 50) after the battle.
void afterbattle_check_rubberobo_reward(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gBattleWork.rubberoboReward) {
        message_next();
        gGameSubState++;
    } else
        gGameSubState = 0x40;
}

void afterbattle_give_rubberobo_medal(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (run_message(gBattleMessages[118])) {
        item_add_quantity(50, 1);
        gGameSubState++;
    }
}

void afterbattle_load_experience(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    calculate_battle_score_summary();
    divide_by_100000_b(gGameWork.textBuf, gBattleWork.score, 0x35);
    message_next();
    gGameSubState++;
}

void afterbattle_show_experience(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (run_message(gBattleMessages[109]))
        gGameSubState++;
}

void afterbattle_start_medal_level_up(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    battle_check_medal_level_up();
    gBattleWork.resultsMember = 0;
    gGameSubState++;
}

// guess: 0x43-0x45 announce, bot by bot (resultsMember = team slot), each Medal that levelled up (memberResults[i][0] =
// Medal id
// + 1); 0x47-0x49 then announce learned Medaforces (memberResults[i][6], name index [7]) and 0x4B-0x50 play the Medal
// transform for bots with memberResults[i][1] set.
void afterbattle_level_up_next_bot(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gBattleWork.resultsMember == 3) {
        gBattleWork.resultsMember = 0;
        gGameSubState = 0x47;
    } else if (gBattleWork.memberResults[gBattleWork.resultsMember][0]) {
        message_next();
        copy_bytes((const void *)medal_kind_name(RESULT_MEDAL(gBattleWork.resultsMember)),
                   gGameWork.textBuf, 11);
        play_song(16);
        gGameSubState++;
    } else
        gBattleWork.resultsMember++;
}

void afterbattle_level_up_show_message(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (run_message(gBattleMessages[119]))
        gGameSubState++;
}

void afterbattle_level_up_advance(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    gBattleWork.resultsMember++;
    gGameSubState = 0x43;
}

void afterbattle_medaforce_next_bot(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gBattleWork.resultsMember == 3) {
        gBattleWork.resultsMember = 0;
        gGameSubState = 0x4B;
    } else if (gBattleWork.memberResults[gBattleWork.resultsMember][6]) {
        message_next();
        copy_bytes((const void *)medal_kind_name(RESULT_MEDAL(gBattleWork.resultsMember)),
                   gGameWork.textBuf, 11);
        copy_bytes((const void *)gMedaforceNames[gBattleWork.memberResults[gBattleWork.resultsMember][7]],
                   gGameWork.textBuf + 20, 17);
        play_song(16);
        gGameSubState++;
    } else
        gBattleWork.resultsMember++;
}

void afterbattle_medaforce_show_message(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (run_message(gBattleMessages[120]))
        gGameSubState++;
}

void afterbattle_medaforce_advance(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    gBattleWork.resultsMember++;
    gGameSubState = 0x47;
}

void afterbattle_transform_next_bot(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gBattleWork.resultsMember == 3) {
        gBattleWork.resultsMember = 0;
        gGameSubState = 0x58;
    } else if (gBattleWork.memberResults[gBattleWork.resultsMember][1])
        gGameSubState++;
    else
        gBattleWork.resultsMember++;
}

void afterbattle_fade_out_init(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    palette_backup_from_hardware();
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void afterbattle_fade_out(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gGameWork.stepCounter <= 8) {
        bg_palettes_blend_masked_now(0, gGameWork.stepCounter * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0, gGameWork.stepCounter * 4, 0xFFFF);
        gGameWork.stepCounter++;
    } else
        gGameSubState++;
}

void afterbattle_start_medal_transform(void) {
    vu32 zero;

    clear_battle_sprite_slot(0, 0x80);
    clear_bg_scroll();
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG0CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG1CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG2CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG3CNT, 0);
    set_blend_effect_mode(5, 0x3F, 0x20);
    gVBlankCallback = empty_callback;
    zero = 0;
    DmaSet(3, &zero, 0x05000200, 0x85000080);
    zero = 0;
    DmaSet(3, &zero, 0x05000000, 0x85000080);
    MEDAL_LEVEL_UP_SLOT = find_medal_slot_by_id(RESULT_MEDAL(gBattleWork.resultsMember)) - 1;
    gGameWork.transformOldMedal = gBattleWork.memberResults[gBattleWork.resultsMember][2];
    gGameWork.transformOldVariant = gBattleWork.memberResults[gBattleWork.resultsMember][3];
    gGameWork.transformNewMedal = gBattleWork.memberResults[gBattleWork.resultsMember][4];
    gGameWork.transformNewVariant = gBattleWork.memberResults[gBattleWork.resultsMember][5];
#ifdef PORTABLE
    gPortTransformOldMedal = sResultOldMedal[gBattleWork.resultsMember];
    gPortTransformOldForm = sResultOldForm[gBattleWork.resultsMember];
#endif
    start_medal_transform(MEDAL_LEVEL_UP_SLOT);
    gBattleWork.resultsMember++;
}

void afterbattle_transform_advance(void) {
    if (gBattleWork.resultsMember == 3) {
        gBattleWork.resultsMember = 0;
        gGameSubState = 0x5B;
    } else if (gBattleWork.memberResults[gBattleWork.resultsMember][1])
        gGameSubState = 0x4E;
    else
        gBattleWork.resultsMember++;
}

void afterbattle_stop_music(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    fade_out_music(8);
    gGameSubState++;
}

void afterbattle_resume_field(void) {
    play_song(1);
    clear_battle_sprite_slot(0, 0x80);
    clear_bg_scroll();
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG0CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG1CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG2CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG3CNT, 0);
    gFieldWork.fixed_battle = 0;
    gFieldWork.battle_flags = 0;
    gFieldWork.story_battle = 0;
    gVBlankCallback = empty_callback;
    field_resume(0);
}

// Sub-states 0x60-0x67: START on "Medapart was acquired" opens the won part's Medaparts detail page
// (0x62 saves BG tiles and sprites, 0x63 enters game state 5, 0x65 restores the screen on return).
void afterbattle_part_detail_init_fade(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    afterbattle_pulse_new_sprite();
    palette_backup_from_hardware();
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void afterbattle_part_detail_fade_out(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    afterbattle_pulse_new_sprite();
    if (gGameWork.stepCounter <= 8) {
        bg_palettes_blend_masked_now(0, gGameWork.stepCounter * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0, gGameWork.stepCounter * 4, 0xFFFF);
        gGameWork.stepCounter++;
    } else
        gGameSubState++;
}

void afterbattle_part_detail_save_screen(void) {
    DmaSet(3, BG_VRAM + 0x2800, gBgTileBackup, 0x84000200);
    DmaSet(3, BG_VRAM + 0x280, BG_TILE_BACKUP_HIGH_ADDR, 0x84000380);
    DmaSet(3, gSpriteEntries, SPRITE_ENTRIES_BACKUP_ADDR, 0x84000800);
    set_blend_effect_mode(5, 0x3F, 0x20);
    gVBlankCallback = empty_callback;
    gGameSubState++;
}

// Guess: START on "Medapart was acquired": open the Medaparts detail page (game state 5 sub 0x10) of the
// won part (gBattleWork.wonPartKind = part kind, wonPartId = part id).
void afterbattle_part_detail_open_screen(void) {
    struct GameWork *game;
    struct BattleWork *battle;
    u8 kind;

    clear_bg_scroll();
    clear_battle_sprite_slot(0, 0x80);
    game = &gGameWork;
    game->noAffineSprites = 0;
    gVBlankOamMode = 0;
    battle = &gBattleWork;
    kind = battle->wonPartKind;
    switch (kind) {
    case 0:
        mem_fill8(&game->openedFrom, 0x14, 0);
        game->openedFrom = 2;
#if NUM_MEDABOTS > 252
        MEDAPARTS_SHOWN_ID = WON_PART_ID;
#else
        game->shownId = battle->wonPartId;
#endif
        game->partSlot = kind;
        gGameState = MODE0_STATE_MEDAPARTS;
        gGameSubState = 0x10;
        break;
    case 1:
        mem_fill8(&game->openedFrom, 0x14, 0);
        game->openedFrom = 2;
#if NUM_MEDABOTS > 252
        MEDAPARTS_SHOWN_ID = WON_PART_ID;
#else
        game->shownId = battle->wonPartId;
#endif
        game->partSlot = kind;
        gGameState = MODE0_STATE_MEDAPARTS;
        gGameSubState = 0x10;
        break;
    case 2:
        mem_fill8(&game->openedFrom, 0x14, 0);
        game->openedFrom = 2;
#if NUM_MEDABOTS > 252
        MEDAPARTS_SHOWN_ID = WON_PART_ID;
#else
        game->shownId = battle->wonPartId;
#endif
        game->partSlot = kind;
        gGameState = MODE0_STATE_MEDAPARTS;
        gGameSubState = 0x10;
        break;
    case 3:
        mem_fill8(&game->openedFrom, 0x14, 0);
        game->openedFrom = 2;
#if NUM_MEDABOTS > 252
        MEDAPARTS_SHOWN_ID = WON_PART_ID;
#else
        game->shownId = battle->wonPartId;
#endif
        game->partSlot = kind;
        gGameState = MODE0_STATE_MEDAPARTS;
        gGameSubState = 0x10;
        break;
    }
}

void afterbattle_part_detail_restore_screen(void) {
    const u32 *tbl;
    u32 zero;

    clear_bg_scroll();
    REG_DISPCNT &= 0xE0FF;
    REG_BG0CNT = 0x500;
    REG_BG1CNT = 0x1801;
    REG_BG2CNT = 0x590A;
    REG_BG3CNT = 0x5B0B;
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG0CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG1CNT, 0);
    lz_decompress_dispatch(gPrebattleBgTiles, (void *)BG_CHAR_ADDR(1));
    lz_decompress_dispatch(gLegTypePedestalTiles, (void *)(BG_VRAM + 0x6000));
    lz_decompress_dispatch(gLegTypePedestalTiles2, (void *)(BG_VRAM + 0x6200));
    lz_decompress_dispatch(gPrebattleObjTiles, (void *)(OBJ_VRAM0 + 0x2800));
    port_ui_text(22); // PC: the Rubberobo Medal prompt's button and words at the window's resolution
    lz_decompress_dispatch(gSpriteFontTiles, (void *)(OBJ_VRAM0 + 0x7400));
    set_tilemap_and_decompress_bg(0, 0, gPrebattleBg1Tilemap, REG_BG1CNT, 0x200);
    DmaSet(3, gPrebattleBgPalette, BG_PAL_BACKUP_ADDR(0), 0x84000070);
    DmaSet(3, gLegTypePedestalPalette, BG_PAL_BACKUP_ADDR(8), 0x84000008);
    DmaSet(3, gLegTypePedestalPalette2, BG_PAL_BACKUP_ADDR(9), 0x84000008);
    DmaSet(3, gMenuObjPalettes, OBJ_PAL_BACKUP_ADDR(0), 0x84000040);
    DmaSet(3, gGradientPaletteYellow + 0xB0, OBJ_PAL_BACKUP_ADDR(12), 0x84000008);
    DmaSet(3, gGradientPaletteYellow, OBJ_PAL_BACKUP_ADDR(13), 0x84000008);
    DmaSet(3, gPrebattleObjPalette, OBJ_PAL_BACKUP_ADDR(10), 0x84000008);
    DmaSet(3, gPartIconSpritePalette, OBJ_PAL_BACKUP_ADDR(11), 0x84000008);
    decompress_tileset_to_vram(gBattleWork.battlefield, 1);
    lz_decompress_dispatch(gNewPartSpriteTiles, (void *)(OBJ_VRAM0 + 0x2400));
    DmaSet(3, gResultSpritePalettes, OBJ_PAL_BACKUP_ADDR(10), 0x84000008);
    lz_decompress_dispatch(gPartIconSpriteTiles, (void *)(OBJ_VRAM0 + 0x6C00));
    DmaSet(3, gPartIconSpritePalette, OBJ_PAL_BACKUP_ADDR(11), 0x84000008);
    zero = 0;
    DmaSet(3, &zero, gSpriteEntries, 0x85000800);
    DmaSet(3, gBgTileBackup, BG_VRAM + 0x2800, 0x84000200);
    DmaSet(3, BG_TILE_BACKUP_HIGH_ADDR, BG_VRAM + 0x280, 0x84000380);
    DmaSet(3, SPRITE_ENTRIES_BACKUP_ADDR, gSpriteEntries, 0x84000800);
    REG_DISPCNT |= 0x1F60;
    prebattle_draw_opponent_name();
    prebattle_draw_battlefield_name();
    load_opponent_medabot_sprites();
    init_opponent_medabot_sprites();
    draw_opponent_leg_type_icons();
    prebattle_init_rubberobo_sprite();
    battlefield_load_params();
    apply_battle_blend_effect_a();
    setup_battle_result_sprite_animation();
    copy_bytes(gPartKindNames[gBattleWork.wonPartKind], gGameWork.textBuf, 14);
    tbl = gMedapartNames[0];
    copy_bytes((const void *)tbl[WON_PART_ID * 4 + gBattleWork.wonPartKind], gGameWork.textBuf + 20, 15);
    gGameWork.stepCounter = 0;
    gGameSubState++;
}

void afterbattle_part_detail_fade_in(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    afterbattle_pulse_new_sprite();
    if (gGameWork.stepCounter <= 8) {
        bg_palettes_blend_masked_now(0, 32 - gGameWork.stepCounter * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0, 32 - gGameWork.stepCounter * 4, 0xFFFF);
        gGameWork.stepCounter++;
    } else
        gGameSubState++;
}

void afterbattle_part_detail_return(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    afterbattle_pulse_new_sprite();
    gGameSubState = 0x3D;
}

// Sub-states 0x70+: lost Robattle ("You lost the Robattle").
void afterbattle_show_lost_message(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (run_message(gBattleMessages[110])) {
        gGameWork.endModeStep = 0;
        gGameSubState++;
    }
}

// 0x71, after the loss message: a map-script battle (story_battle set) just fades out (0x72); a random battle goes on
// to 0x77, where a Medapart is taken.
void afterbattle_lost_check_story_battle(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (game_state_execute_handler_b()) {
        if (gFieldWork.story_battle)
            gGameSubState++;
        else
            gGameSubState = 0x77;
    }
}

void afterbattle_fade_to_white(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gGameWork.stepCounter <= 8) {
        bg_palettes_blend_masked_now(0x7FFF, gGameWork.stepCounter * 4, 0xFFFF);
        obj_palettes_blend_masked_now(0x7FFF, gGameWork.stepCounter * 4, 0xFFFF);
        gGameWork.stepCounter++;
    } else
        gGameSubState++;
}

void afterbattle_exit_to_field(void) {
    clear_battle_sprite_slot(0, 0x80);
    clear_bg_scroll();
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG0CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG1CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG2CNT, 0);
    vram_fill_tilemap_rect(32, 32, 0, 0, REG_BG3CNT, 0);
    gFieldWork.fixed_battle = 0;
    gFieldWork.battle_flags = 0;
    gFieldWork.story_battle = 0;
    gVBlankCallback = empty_callback;
    set_blend_effect_mode(3, 0x3F, 0x20);
    gGameMode = GAME_MODE_MENU;
    gGameState = MODE2_STATE_GAME_OVER;
    gGameSubState = 0;
}

// 0x77: picks one of the player's parts (battle_pick_random_bot_part(0): slots 0-2) and removes it
// (team_lose_equipped_part).
void battle_loss_take_part(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (gFieldWork.battle_flags & 0xF) {
        gFieldWork.battle_flags = 0;
        gGameSubState = 0x40;
    } else {
        battle_pick_random_bot_part(0);
        team_lose_equipped_part(gBattleBots[gBattleWork.lossBot].teamSlot, gBattleWork.wonPartKind);
        message_next();
        gGameSubState++;
    }
}

void battle_loss_show_part_taken(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    setup_battle_result_sprite();
    if (run_message(gBattleMessages[108]) && (KEYS_LO(gNewKeys) & (A_BUTTON | B_BUTTON))) {
        gVBlankOamMode = 0;
        play_sound_effect(13);
        gGameSubState++;
    }
}

// guess: count_assembled_medabots() nonzero = a Medabot is still assembled
void battle_loss_check_team(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (count_assembled_medabots())
        gGameSubState = 0x40;
    else {
        message_next();
        gGameSubState++;
    }
}

void battle_loss_show_no_medabots(void) {
    update_all_battle_sprite_orbits();
    update_scroll_movement_a();
    if (run_message(gBattleMessages[111]))
        gGameSubState = 0x72;
}

static void load_encounter_into_battle_setup(void) {
    u32 zero = 0;

    DmaSet(3, &zero, &gBattleWork, 0x85000100);
    load_area_battlefield();
    setup_random_encounter_enemies();
}

void load_area_battlefield(void) {
    copy_bytes_short(gAreaBattleSettings[FIELD_AREA], &gGameWork.partAbility, 2);
    gBattleWork.battlefield = (&gGameWork.partAbility)[1];
}

// Picks the encounter (area table unless a debug battle set battle_id), copies its setup and re-rolls
// each opponent part with random_pick_weighted4 unless the setup has fixed parts (fixedParts).
void setup_random_encounter_enemies(void) {
    struct FieldWork *st;
    u8 flag;
    u32 roll;
    u8 id;
    u32 i;
    u8 head_id, rarm_id, larm_id, legs_id;
#ifdef PORTABLE
    int listed = 0; // the area's random battles are a mod's list: the Expanded's extra ones do not replace its pick
#endif

    flag = gFieldWork.fixed_battle;
    st = &gFieldWork;
    if (!flag) {
#ifdef PORTABLE
        // KABUTO: the Metabee's groups in the areas where they differ (platform/pc/port_rulesets.c)
        copy_bytes_short(port_area_encounters(FIELD_AREA_OF(st), gAreaRandomEncounters[FIELD_AREA_OF(st)]),
                         &gGameWork.partAbility, 4);
#else
        copy_bytes_short(gAreaRandomEncounters[FIELD_AREA_OF(st)], &gGameWork.partAbility, 4);
#endif
        roll = rng_percent();
#ifdef PORTABLE
        // a mod's area with its random battles as a list: their own chances, any battle id (wide past 255)
        port_battle_wide_set(-1);
        {
            int w = port_area_battle_pick(FIELD_AREA_OF(st), roll);
            if (w >= 0) {
                listed = 1;
                port_battle_wide_set(w > 255 ? w : -1);
                (&gGameWork.partAbility)[0] = (&gGameWork.partAbility)[1] = (&gGameWork.partAbility)[2] =
                    (&gGameWork.partAbility)[3] = (u8)(w > 255 ? 0 : w);
            }
        }
#endif
        if (roll < 40)
            id = (&gGameWork.partAbility)[0];
        else if (roll < 70)
            id = (&gGameWork.partAbility)[1];
        else if (roll < 90)
            id = (&gGameWork.partAbility)[2];
        else
            id = (&gGameWork.partAbility)[3];
        st->battle_id = id;
    }
#ifdef PORTABLE
    // NEW GAME+: the NG+ table (platform/pc/port_rulesets.c); then a mod's battles/NNN.json over it
    // battles 246 and up are not the game's (their pointers are other data): a mod's new battle, or battle 0. Past
    // 255 the id is the port's (Robattle 0x89, s:battle, --battle, or a mod area's list of random battles).
    {
        u32 bid = port_battle_wide() >= 0 ? (u32)port_battle_wide() : st->battle_id;
        const u8 *rec = bid < 246 ? port_encounter_setup(bid, flag, st->story_phase, gEncounterSetups[bid]) : NULL;
        if (!flag)
            port_battle_wide_set(-1);
        rec = port_mod_battle(bid, rec);
        if (!rec) {
            port_log_battle_missing(bid);
            rec = gEncounterSetups[0];
        }
        copy_bytes_short(rec, &gBattleWork, 0x28);
    }
#else
    copy_bytes_short(gEncounterSetups[st->battle_id], &gBattleWork, 0x28);
#endif
#if EXP_ENCOUNTER_EXTRA
    // encontro aleatorio: chance de vir da lista extra da area (bot novo fixo, sempre inteiro; data/encounters_new.json)
#ifdef PORTABLE
    if (!flag && !listed) {
#else
    if (!flag) {
#endif
        const u8 *xSetups = gExtraEncounterSetups, *xPhase = gExtraEncounterMinPhase, *xChance = gExtraEncounterChance;
        const u16 *xFirst = gAreaExtraFirst, *xList = gAreaExtraList;
        u8 xPercent = gExtraEncounterPercent;
#ifdef PORTABLE
        // the slot's ruleset: its own list (2CORE, SHINGATA, NAVI); the Expanded keeps the image's
        port_ruleset_encounters(&xSetups, &xFirst, &xList, &xPercent, &xPhase, &xChance, st->story_phase);
#endif
#ifdef PORTABLE
        // a mod's new area (192 and up): the lists cover the game's 192
        u32 first = FIELD_AREA_OF(st) < 192 ? xFirst[FIELD_AREA_OF(st)] : 0;
        u32 n = FIELD_AREA_OF(st) < 192 ? xFirst[FIELD_AREA_OF(st) + 1] - first : 0;
#else
        u32 first = xFirst[FIELD_AREA_OF(st)];
        u32 n = xFirst[FIELD_AREA_OF(st) + 1] - first;
#endif
        u16 ok[32];
        u32 m = 0, j;

        u32 rare = 0xFFFF;

        // so os grupos ja liberados pela fase da historia (min_phase em data/encounters_new.json); os raros (percent)
        // tiram a chance propria um a um, antes e fora do sorteio comum
        for (j = 0; j < n && m < 32; j++) {
            u32 g = xList[first + j];

#ifdef PORTABLE
            if (!port_setup_present(xSetups + 0x28 * g)) // a Shingata / Navi bot whose pack is not imported
                continue;
#endif
            if (gFieldWork.story_phase < xPhase[g])
                continue;
            if (xChance[g]) {
                if (rare == 0xFFFF && rng_percent() < xChance[g])
                    rare = g;
            } else {
                ok[m++] = g;
            }
        }
        if (rare != 0xFFFF)
            copy_bytes_short(xSetups + 0x28 * rare, &gBattleWork, 0x28);
        else if (m && rng_percent() < xPercent)
            copy_bytes_short(xSetups + 0x28 * ok[(u32)(rng_next_byte() & 0xFF) % m], &gBattleWork, 0x28);
    }
#endif
#ifdef PORTABLE
    // the mods' random encounters (platform/pc/port_rulesets.c): each its own chance, after the game's pick
    if (!flag) {
        const u8 *mg[16];
        u8 mc[16];
        int k, mn = port_mod_encounter_groups(FIELD_AREA_OF(st), st->story_phase, mg, mc, 16);
        for (k = 0; k < mn; k++)
            if (rng_percent() < mc[k]) {
                copy_bytes_short(mg[k], &gBattleWork, 0x28);
                break;
            }
    }
#endif
#if EXP_ENCOUNTER_MIX
    // inimigo curinga (fillerB 0xFF; tools/decomp_expand.py, data/encounter_mix.json): vira um bot novo sorteado
    for (i = 0; i < gBattleWork.opponentCount && i < 3; i++) {
        if (gBattleWork.encounterBots[i].fillerB == 0xFF && gEncounterWildCount) {
            u32 pick = gEncounterWildBots[(u32)((rng_next_byte() & 0xFF) | ((rng_next_byte() & 0xFF) << 8)) %
                                          gEncounterWildCount];

            gBattleWork.encounterBots[i].parts[0] = gBattleWork.encounterBots[i].parts[1] =
                gBattleWork.encounterBots[i].parts[2] = gBattleWork.encounterBots[i].parts[3] = pick & 0xFF;
            gBattleWork.encounterBots[i].fillerB = pick >> 8;
        }
    }
#endif
    if (!gBattleWork.fixedParts) {
        for (i = 0; i < 3; i++) {
            head_id =
                random_pick_weighted4(gBattleWork.encounterBots[i].parts[0], gBattleWork.encounterBots[i].parts[1],
                                      gBattleWork.encounterBots[i].parts[2], gBattleWork.encounterBots[i].parts[3]);
            rarm_id =
                random_pick_weighted4(gBattleWork.encounterBots[i].parts[0], gBattleWork.encounterBots[i].parts[1],
                                      gBattleWork.encounterBots[i].parts[2], gBattleWork.encounterBots[i].parts[3]);
            larm_id =
                random_pick_weighted4(gBattleWork.encounterBots[i].parts[0], gBattleWork.encounterBots[i].parts[1],
                                      gBattleWork.encounterBots[i].parts[2], gBattleWork.encounterBots[i].parts[3]);
            legs_id =
                random_pick_weighted4(gBattleWork.encounterBots[i].parts[0], gBattleWork.encounterBots[i].parts[1],
                                      gBattleWork.encounterBots[i].parts[2], gBattleWork.encounterBots[i].parts[3]);
            gBattleWork.encounterBots[i].parts[0] = head_id;
            gBattleWork.encounterBots[i].parts[1] = rarm_id;
            gBattleWork.encounterBots[i].parts[2] = larm_id;
            gBattleWork.encounterBots[i].parts[3] = legs_id;
        }
    }
}

// Returns a, b, c or d with 40/30/20/10% probability.
u32 random_pick_weighted4(u32 common, u32 uncommon, u32 rare, u32 very_rare) {
    u32 roll = rng_percent();

    if (roll < 40)
        return common;
    if (roll < 70)
        return uncommon;
    if (roll < 90)
        return rare;
    return very_rare;
}

static void prebattle_draw_opponent_name(void) {
#ifdef PORTABLE
    copy_bytes(port_mod_battle_name(gOpponentNames[gBattleWork.encounterMessage]), gGameWork.textBuf, 18);
#else
    copy_bytes(gOpponentNames[gBattleWork.encounterMessage], gGameWork.textBuf, 18);
#endif
    render_text_sprites_offset(gGameWork.textBuf, 10, 18, 3, 10, 13, 0, 1, 0, -4);
}

static void prebattle_draw_battlefield_name(void) {
    copy_bytes(gBattlefieldNames[gBattleWork.battlefield], gGameWork.textBuf, 11);
    render_text_sprites_at(gGameWork.textBuf, 30, 1, 3, 8, 12, 0, 1);
}

// Koishimaru (J 0x0801259E / 0x08012632): antes da luta o time adversario fica escondido (ainda nao foi copiado)
static u32 koishimaru_team_hidden(void) {
    return gFieldWork.battle_id == BATTLE_KOISHIMARU && !gGameWork.battleOver;
}

static void load_opponent_medabot_sprites(void) {
    u32 i;

    if (koishimaru_team_hidden())
        return;
    for (i = 0; i < gBattleWork.opponentCount; i++)
#if NUM_MEDABOTS > 252   // id completo: com so o byte baixo, inimigo de id > 255 mostrava o mini de outro bot
        load_medabot_part_tiles(encounter_part_id(i, 0), encounter_part_id(i, 1), encounter_part_id(i, 2),
                                encounter_part_id(i, 3), i);
#else
        load_medabot_part_tiles(gBattleWork.encounterBots[i].parts[0], gBattleWork.encounterBots[i].parts[1],
                                gBattleWork.encounterBots[i].parts[2], gBattleWork.encounterBots[i].parts[3], i);
#endif
}

void init_opponent_medabot_sprites(void) {
    u32 i;

    if (koishimaru_team_hidden())
        return;
    for (i = 0; i < gBattleWork.opponentCount; i++) {
#if NUM_MEDABOTS > 252
        init_battle_medabot_sprites(encounter_part_id(i, 0), encounter_part_id(i, 1), encounter_part_id(i, 2),
                                    encounter_part_id(i, 3), i, 40 + i * 4, gOpponentSpritePositions[i][0],
                                    gOpponentSpritePositions[i][1], 1, 1, 0);
#else
        init_battle_medabot_sprites(gBattleWork.encounterBots[i].parts[0], gBattleWork.encounterBots[i].parts[1],
                                    gBattleWork.encounterBots[i].parts[2], gBattleWork.encounterBots[i].parts[3], i,
                                    40 + i * 4, gOpponentSpritePositions[i][0], gOpponentSpritePositions[i][1], 1, 1,
                                    0);
#endif
        battle_sprite_group_set_anim(40 + i * 4, 8);
    }
}

static void update_all_battle_sprite_orbits(void) {
    u32 i;

    for (i = 0; i < gBattleWork.opponentCount; i++)
        update_battle_sprite_orbiting_positions(40 + i * 4, i, 1);
}

void draw_opponent_leg_type_icons(void) {
    u32 i;

    for (i = 0; i < 3; i++) {
        if (gBattleWork.opponentCount > i && !koishimaru_team_hidden()) {
#if NUM_MEDABOTS > 252
            load_part_data(encounter_part_id(i, 3), 3, &gGameWork.partAbility);
#else
            load_part_data(gBattleWork.encounterBots[i].parts[3], 3, &gGameWork.partAbility);
#endif
            draw_tilemap_with_offset((&gGameWork.partAbility)[1] - 100, gOpponentLegIconPositions[i][0],
                                     gOpponentLegIconPositions[i][1], REG_BG0CNT, 0x8300);
        } else
            draw_tilemap_with_offset(0xFF, gOpponentLegIconPositions[i][0], gOpponentLegIconPositions[i][1], REG_BG0CNT,
                                     0x8300);
    }
}

// Shows sprite 0 when the player owns a Rubberobo Medal (item 50) outside debug battles.
static void prebattle_init_rubberobo_sprite(void) {
    if (!gGameWork.battleOver && get_item_quantity_by_id(50) && !gFieldWork.fixed_battle) {
        gSpriteEntries[0].flags =
            SPRITE_FLAG_ENABLED | SPRITE_FLAG_VISIBLE | SPRITE_PRIORITY(1) | SPRITE_FLAG_PART_PALETTE;
        gSpriteEntries[0].x = 8;
        gSpriteEntries[0].y = 0x50;
        gSpriteEntries[0].palette = 11;
        gSpriteEntries[0].order = 0xC0;
        gSpriteEntries[0].frame = 0x700;
    }
}

// guess: copies the battlefield's 8 parameter bytes (gBattlefieldParams[battlefield]) into
// gBattleWork.battlefieldParams.
void battlefield_load_params(void) {
    copy_bytes(gBattlefieldParams[gBattleWork.battlefield], gBattleWork.battlefieldParams, 8);
}

// Chooses the won Medapart (wonPartKind kind, wonPartId id): afterbattle_broken_part_chance (10 per broken opponent
// part) against a 0-100 roll, then afterbattle_pick_unowned_part (a part the player doesn't own yet), else any opponent
// part (battle_pick_random_bot_part(3)).
static void afterbattle_choose_won_part(void) {
    s32 n = afterbattle_broken_part_chance();

    if (n < rng_percent() || !afterbattle_pick_unowned_part())
        battle_pick_random_bot_part(3);
}

// Chance (percent) of winning a part the player doesn't own: 10 per broken (armor 0) arm / legs part of the
// present opponents (records 3-5).
static s32 afterbattle_broken_part_chance(void) {
    s32 sum = 0;
    u32 i = 0, j, k;
    struct BattleBot *base = gBattleBots;
    u8 *armor = &base->parts[0].armor;
    u8 *part_armor;

loop:
    k = (i + 3) << 8;
    if (!*(&base->present + k))
        goto end;
    j = 1;
    i++;
    part_armor = (u8 *)(k + (u32)armor) + 0x18;
inner:
    if (!*part_armor)
        sum += 10;
    part_armor += 0x18;
    j++;
    if (j <= 3)
        goto inner;
    if (i <= 2)
        goto loop;
end:
    return sum;
}

// Looks for an opponent part the player owns none of, from a random opponent and kind; 1 and sets wonPartKind /
// wonPartId when found.
u32 afterbattle_pick_unowned_part(void) {
    u32 slot, n, j, part, k;
    u8 *part_id;
    struct BattleBot *bb;

    slot = gRandomBotSlotStarts[rng_next_byte() & 0xF];
    for (n = 0; n < 3; n++) {
        register struct BattleBot *base asm("r5") = gBattleBots;
        if (base[k = slot + 3].present) {
            part = rng_next_byte() & 3;
            for (j = 0, bb = base; j < 4; j++) {
#if NUM_MEDABOTS > 252
                if (!medapart_get_counts(gBattleBots[slot + 3].parts[part].partId, part)) {
                    gBattleWork.wonPartKind = part;
                    SET_WON_PART_ID(gBattleBots[slot + 3].parts[part].partId);
#else
                part_id = (u8 *)(part * 24 + ((slot + 3) << 8) + (u32)bb) + 0x5F;
                if (!medapart_get_counts(*part_id, part)) {
                    gBattleWork.wonPartKind = part;
                    WON_PART_ID = *part_id;
#endif
                    return 1;
                }
                part = (part + 1) & 3;
            }
        }
        if (slot == 2)
            slot = 0;
        else
            slot++;
    }
    return 0;
}

// Picks a random part of a present Medabot of one side (first = 0 player, 3 opponents): wonPartKind kind, wonPartId id,
// lossBot the Medabot record.
void battle_pick_random_bot_part(u32 first) {
    u32 slot, dir, i, k;

    slot = gRandomBotSlotStarts[rng_next_byte() & 0xF];
    dir = rng_next_byte() & 1;
    for (i = 0; i < 3; i++) {
        k = first + slot;
        if (gBattleBots[k].present) {
            gBattleWork.wonPartKind = rng_next_byte() & 3;
            SET_WON_PART_ID(gBattleBots[k].parts[gBattleWork.wonPartKind].partId);
            gBattleWork.lossBot = k;
            return;
        }
        if (dir) {
            if (++slot > 2)
                slot = 0;
        } else {
            if (slot == 0)
                slot = 2;
            else
                slot--;
        }
    }
}

static void setup_battle_result_sprite(void) {
    switch (gBattleWork.wonPartKind) {
    case 0:
        setup_sprite_animation_entry(0, WON_PART_ID, 0, 0xC2, 0x50, 1, 8, 0, 1);
        break;
    case 1:
        setup_sprite_animation_entry(0, WON_PART_ID, 1, 0xCC, 0x38, 1, 7, 0, 1);
        break;
    case 2:
        setup_sprite_animation_entry(0, WON_PART_ID, 2, 0xB8, 0x38, 1, 6, 1, 1);
        break;
    case 3:
        setup_sprite_animation_entry(0, WON_PART_ID, 3, 0xC2, 0x2E, 1, 5, 0, 1);
        break;
    }
}

// Pulses the "NEW" sprite (sprite 1, scale_y between 0x40 and 0x80) while the won part is a new one.
static void afterbattle_pulse_new_sprite(void) {
    if (gBattleWork.wonPartNew) {
        if (!gSpriteEntries[1].work[NEW_SPR_SHRINK]) {
            if ((u8)(gSpriteEntries[1].scale_y += 2) == 0x80)
                gSpriteEntries[1].work[NEW_SPR_SHRINK] = 1;
        } else {
            if ((u8)(gSpriteEntries[1].scale_y -= 2) == 0x40)
                gSpriteEntries[1].work[NEW_SPR_SHRINK] = 0;
        }
    }
}

static void setup_battle_result_sprite_animation(void) {
    init_medabot_sprite_tree();
    switch (gBattleWork.wonPartKind) {
    case 0:
        setup_sprite_animation_entry(0, WON_PART_ID, 0, 0xC2, 0x3C, 1, 8, 0, 0);
        break;
    case 1:
        setup_sprite_animation_entry(0, WON_PART_ID, 1, 0xCC, 0x28, 1, 7, 0, 0);
        break;
    case 2:
        setup_sprite_animation_entry(0, WON_PART_ID, 2, 0xB8, 0x28, 1, 6, 1, 0);
        break;
    case 3:
        setup_sprite_animation_entry(0, WON_PART_ID, 3, 0xC2, 0x1E, 1, 5, 0, 0);
        break;
    }
}

// Experience points for the won Robattle (gBattleWork.score), from the opponents' Medal levels,
// their count, the level gap to the team, their parts (guess: broken ones), timeTicks and armor.
void calculate_battle_score_summary(void) {
    gBattleWork.score = 0;
    prebattle_score_add_opponent_levels();
    accumulate_alive_bot_score();
    prebattle_score_add_level_gap();
    calc_medaforce_gauge_from_damage();
    battle_score_add_time_bonus();
    accumulate_team_armor_stats();
}

static void prebattle_score_add_opponent_levels(void) {
    u32 sum = 0;
    u32 i;

    for (i = 0; i <= 2; i++) {
        if (gBattleBots[i + 3].present)
            sum += gBattleBots[i + 3].medal.level;
    }
    gBattleWork.score += sum / 3;
}

static void accumulate_alive_bot_score(void) {
    u32 n = 0;
    u32 i;

    for (i = 0; i <= 2; i++) {
        if (gBattleBots[i + 3].present)
            n++;
    }
    gBattleWork.score += n * 8;
}

static void prebattle_score_add_level_gap(void) {
    u32 opp = 0;
    u32 team = 0;
    u32 i;
    u32 nopp;
    u32 nteam;

    for (i = 0, nopp = 0; i <= 2; i++) {
        if (gBattleBots[i + 3].present) {
            opp += gBattleBots[i + 3].medal.level;
            nopp++;
        }
    }
    opp = opp / nopp;
    for (i = 0, nteam = 0; i <= 2; i++) {
        if (gBattleBots[i].present) {
            team += gBattleBots[i].medal.level;
            nteam++;
        }
    }
    team = team / nteam;
    if (team < opp)
        gBattleWork.score += (opp - team) * (nopp << 4);
}

static void calc_medaforce_gauge_from_damage(void) {
    u32 i;
    u32 score;

    for (i = 0, score = 0; i <= 2; i++) {
        if (gBattleBots[i + 3].present) {
            if (!gBattleBots[i + 3].parts[0].armor)
                score += 8;
            if (!gBattleBots[i + 3].parts[1].armor)
                score += 16;
            if (!gBattleBots[i + 3].parts[2].armor)
                score += 16;
            if (!gBattleBots[i + 3].parts[3].armor)
                score += 16;
        }
    }
    gBattleWork.score += score * 2;
}

// 5 experience points per Robattle TIME tick.
static void battle_score_add_time_bonus(void) {
    gBattleWork.score += gBattleWork.timeTicks * 5;
}

void accumulate_team_armor_stats(void) {
    u32 i;
    u32 sum;

    for (i = 0, sum = 0; i <= 2; i++) {
        if (gBattleBots[i + 3].present) {
            sum += gBattleBots[i + 3].parts[0].data[0xA];
            sum += gBattleBots[i + 3].parts[1].data[0xA];
            sum += gBattleBots[i + 3].parts[2].data[0xA];
            sum += gBattleBots[i + 3].parts[3].data[0xA];
        }
    }
    gBattleWork.score += sum;
}

#ifdef PORTABLE
#include <stdio.h>
void afterbattle_start_medal_transform(void);
// tests (--medal-level-up): the list's first Medal as team Medabot 1's after a won Robattle worth one level, then its
// transform (when its form or, by a mod's "evolve", its kind changed)
void port_test_medal_level_up(int to) {
    u32 s;
    for (s = 0; s < MEDALS_MAX && !(gMedals[s].flags & MEDAL_FLAG_OWNED); s++)
        ;
    if (s == MEDALS_MAX)
        return;
    gBattleBots[0].present = 1;
    gBattleBots[1].present = gBattleBots[2].present = 0;
    medal_set_id(&gBattleBots[0].medal, medal_id(&gMedals[s]));
    if (to >= 2 && to <= 100) // from the level below
        gMedals[s].level = (u8)(to - 1);
    gBattleWork.score = gMedals[s].nextLevelExp;
    battle_check_medal_level_up();
    fprintf(stderr, "port: medal level-up: Medal %u -> %u, level %u, form %u, team Medal %u\n",
            (unsigned)sResultOldMedal[0], (unsigned)medal_id(&gMedals[s]), gMedals[s].level, gMedals[s].spriteVariant,
            (unsigned)team_medal(&gTeamSlots[0]));
    if (gBattleWork.memberResults[0][1]) {
        gBattleWork.resultsMember = 0;
        afterbattle_start_medal_transform();
    }
}
#endif

static void battle_check_medal_level_up(void) {
    u32 i;
    struct MedalData *medal;
    u32 tier;
    u32 slot;

    mem_fill8(&gBattleWork.memberResults[0][0], 0x18, 0);
    for (i = 0; i <= 2; i++) {
        if (!gBattleBots[i].present)
            continue;
        slot = find_medal_slot_by_id(medal_id(&gBattleBots[i].medal)) - 1;
        {
            struct MedalData *medals = gMedals;
            medal = &medals[slot];
        }
        if (medal->level == 100)
            continue;
        if (medal->nextLevelExp > gBattleWork.score) {
            medal->nextLevelExp -= gBattleWork.score;
            continue;
        }
        medal->level++;
        medal->nextLevelExp = (medal->level + 1) * 100;
#ifdef PORTABLE
        sResultOldMedal[i] = medal_id(medal);
        sResultOldForm[i] = medal->spriteVariant;
        {
            int to = port_medal_evolve(medal_id(medal), medal->level, medal->skillLevel);
            if (to >= 0) { // a mod's evolution: the new kind's data; level, skills and the given name stay
                medal_set_id(medal, to);
                medal->attribute = gMedalRecords[to][1];
                medal->aimSkillType = gMedalRecords[to][2];
                medal->compatibility = gMedalRecords[to][7];
                gBattleWork.memberResults[i][1] = 1; // the transform plays even when the form number stays
                { // the team keeps a Medal by its kind: the Medabot wearing it now wears the new one
                    u32 k;
                    for (k = 0; k < 9; k++)
                        if (gTeamSlots[k].state >= 2 && team_medal(&gTeamSlots[k]) == sResultOldMedal[i])
                            team_set_medal(&gTeamSlots[k], (u32)to);
                }
                medal_set_id(&gBattleBots[i].medal, (u32)to);
            }
        }
        sResultMedal[i] = medal_id(medal);
#endif
        gBattleWork.memberResults[i][0] = medal_id(medal) + 1;
        copy_bytes_short(gMedalRecords[medal_id(medal)], &gGameWork.partAbility, 16);
        tier = medal_tier_for_level(medal->level, (&gGameWork.partAbility)[3], (&gGameWork.partAbility)[4],
                                    (&gGameWork.partAbility)[5], (&gGameWork.partAbility)[6]);
        if (tier != medal->spriteVariant) {
            gBattleWork.memberResults[i][1] = 1;
            gBattleWork.memberResults[i][2] = medal_id(medal);
            gBattleWork.memberResults[i][3] = medal->spriteVariant;
            gBattleWork.memberResults[i][4] = medal_id(medal);
            gBattleWork.memberResults[i][5] = tier;
            medal->spriteVariant = tier;
        }
        copy_bytes_short(&gMedalMedaforceIds[medal_id(medal) * 3], &gGameWork.partAbility, 3);
        if (medal->level == 10) {
            gBattleWork.memberResults[i][6] = 1;
            gBattleWork.memberResults[i][7] = (&gGameWork.partAbility)[0];
        }
        if (medal->level == 30) {
            gBattleWork.memberResults[i][6] = 1;
            gBattleWork.memberResults[i][7] = (&gGameWork.partAbility)[1];
        }
        if (medal->level == 60) {
            gBattleWork.memberResults[i][6] = 1;
            gBattleWork.memberResults[i][7] = (&gGameWork.partAbility)[2];
        }
    }
}
