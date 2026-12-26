// Which bot ids exist in this run: the game's (but those of a pack not imported), plus the mod slots a mod filled
// (port_bots.h).
#include "port_game.h"
#include "port_bots.h"
#include "port_packs.h"

static uint8_t sFilled[NUM_MEDABOTS]; // mod slots in use (ids >= NUM_GAME_MEDABOTS); a game id: an absent pack's bot
                                      // standing in as a base bot (port_mods_apply.c)

int port_bot_present(uint32_t id) {
    if (id < NUM_GAME_MEDABOTS)
        return sFilled[id] || !port_bot_in_absent_pack(id); // a Shingata / Navi bot without its pack (port_packs.h)
    if (id >= NUM_MEDABOTS)
        return 1;
    return sFilled[id];
}

void port_bot_set(uint32_t id, int present) {
    if (id < NUM_MEDABOTS)
        sFilled[id] = present != 0;
}

static int page_shown(uint32_t page) {
    uint32_t k;
    for (k = 0; k < 4; k++)
        if (page * 4 + k < NUM_MEDABOTS && port_bot_present(page * 4 + k))
            return 1;
    return 0;
}

uint32_t port_medapart_page_last(void) {
    uint32_t page = MEDAPART_PAGE_LAST;
    while (page > 0 && !page_shown(page))
        page--;
    return page;
}

uint32_t port_medapart_page_step(uint32_t page, int dir) {
    uint32_t last = port_medapart_page_last(), k;
    for (k = 0; k <= last; k++) {
        if (dir > 0)
            page = page >= last ? 0 : page + 1;
        else
            page = page == 0 || page > last ? last : page - 1;
        if (page_shown(page))
            return page;
    }
    return 0;
}

uint32_t port_medapart_page_index(uint32_t page) {
    uint32_t p, n = 0;
    for (p = 0; p < page; p++)
        n += page_shown(p);
    return n;
}

// An encounter setup (0x28 bytes: 4 of header, then 3 opponents of 12) whose opponents all exist in this run. The
// extra encounters keep an opponent's id high byte in fillerB (include/config/expansion.h).
int port_setup_present(const uint8_t *rec) {
    uint32_t i, k, n = rec[2] < 3 ? rec[2] : 3;
    for (i = 0; i < n; i++) {
        const uint8_t *eb = rec + 4 + 12 * i;
        for (k = 0; k < 4; k++)
            if (!port_bot_present(eb[k] | (uint32_t)eb[11] << 8))
                return 0;
    }
    return 1;
}
