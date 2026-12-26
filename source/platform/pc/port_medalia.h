// Medalia (EXP_MEDALIA, docs/superpowers/specs/2026-12-22-medalia-design.md): Medabots 3's Medalia adapted to the
// 2 Core, on while a mod's ruleset says "medalia": true. The player holds up to 30 (type 0-7, level 0-80,
// experience); a Medal's slots are MedalData.filler30[1..3] (0 empty, 1-30 a Medalia). In battle a team Medabot's
// skill of a type is the higher of the Medal's own and the Medalias of that type in its slots; both grow with use.
#ifndef GUARD_PORT_MEDALIA_H
#define GUARD_PORT_MEDALIA_H
#include <stdint.h>

#define PORT_MEDALIA_MAX 30
#define PORT_MEDALIA_SLOTS 3
#define PORT_MEDALIA_LEVEL_MAX 80
#define PORT_MEDALIA_EXP_LEVEL 12 // experience a level (a Medal's skill: 8)
// Where the 30 sit in the save's wide Medal block (port_medals_wide.c, PORT_SAVE_MEDALS_SIZE)
#define PORT_SAVE_MEDALIA_OFS 0x8E00

struct PortMedalia {
    uint8_t present, type, level, exp;
};

struct MedalData;
extern const char *const gPortMedaliaTypes[8]; // strike berserk shoot aim defend heal support interrupt

int port_medalia_on(void); // the playing ruleset turns it on
// A team Medabot's (rec 0-2) skill of type: the higher of own and its Medal's slots' Medalias of that type
uint32_t port_medalia_skill(const struct MedalData *m, uint32_t type, uint32_t own, uint32_t rec);
// 1: a Medalia of type in the Medal's slots is higher than own (the Medal's skill gets double that use)
uint32_t port_medalia_own_double(const struct MedalData *m, uint32_t type, uint32_t own);
// A use of type: experience to the slots' Medalias of that type (double when lower than own)
void port_medalia_grow(const struct MedalData *m, uint32_t type, uint32_t own, uint32_t rec, uint32_t own_double);

void port_medalia_battle_won(void); // after a won Robattle: its prize
void port_medalia_clear(void);                    // none held (NEW GAME)
int port_medalia_give(uint32_t type, uint32_t level); // its number 1-30, 0 when the 30 are full
// Medal slot (gMedals index) medal, its slot 0-2: Medalia n (1-30) moved there from wherever it was; 0 empties
int port_medalia_equip(uint32_t medal, uint32_t slot, uint32_t n);
int port_medalia_free_slot(uint32_t medal); // its first empty slot 0-2, -1 none
const struct PortMedalia *port_medalia_get(uint32_t n); // Medalia 1-30, NULL if none
int port_medalia_info(uint32_t n, uint32_t *type, uint32_t *level); // 1 and its type, level if Medalia n is held
int port_medalia_holder(uint32_t n);        // the gMedals index of the owned Medal it is in, -1 none
int port_medalia_in_medal(uint32_t medal); // Medalias in the Medal (gMedals index) slots
int port_medalia_count(void);
int port_medalia_type_of(const char *name); // 0-7, -1 not a type name

void port_medalia_save(uint8_t *blk); // PORT_SAVE_MEDALIA_OFS bytes into the wide block
void port_medalia_load(const uint8_t *blk);
#endif
