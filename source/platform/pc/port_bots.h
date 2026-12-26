// Bot ids on PC: the game's bots (0 .. NUM_GAME_MEDABOTS - 1), then the slots reserved for mods up to NUM_MEDABOTS
// (tools/decomp_expand.py --mod-slots). An empty slot is hidden wherever ids are listed (the Medaparts list's pages);
// a mod fills one (port_mods.c, port_bot_set). The bare Tinpet and Medachange forms (>= NUM_MEDABOTS) count as present.
#ifndef GUARD_PORT_BOTS_H
#define GUARD_PORT_BOTS_H

#include <stdint.h>

int port_bot_present(uint32_t id);
void port_bot_set(uint32_t id, int present);
uint32_t port_medapart_page_last(void);               // last Medaparts page (4 ids each) with a present bot
uint32_t port_medapart_page_step(uint32_t page, int dir); // next / previous page (dir +1 / -1) with a present bot, wraps
uint32_t port_medapart_page_index(uint32_t page);      // the page's number among the pages shown (0 ..)

#endif
