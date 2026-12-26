// The game's text follows the Language option (port_game_text.h). The slots a language set get the image's values
// back before the next one's are written.
#include "port_mods.h"
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>
#include "port_game_text.h"

const char *port_ui_lang_code(void);

static const struct PortGameText *sShown;
static uint32_t (*sSaved)[2]; // slot, the image's value
static int sSavedCount, sReady;

extern int gPortHdText, gPortUiOriginal;

uint32_t port_game_text_image_slot(const void *slot) {
    int k;
    for (k = 0; k < sSavedCount; k++)
        if (sSaved[k][0] == (uint32_t)(uintptr_t)slot)
            return sSaved[k][1];
    return *(const uint32_t *)slot;
}

// A language the HD text cannot draw: none since the kana page has its Japanese fonts (step 4 of the unified text,
// ui_text.KANA_FONTS); kept for a language with letters no HD font has.
int port_game_text_gba_only(void) {
    return 0;
}

void port_game_text_sync(void) {
    const struct PortGameText *t = NULL;
    int k;
    sReady = 1;
    for (k = 0; k < gPortGameTextCount; k++)
        if (!SDL_strcasecmp(gPortGameTexts[k].code, port_ui_lang_code()))
            t = &gPortGameTexts[k];
    if (t == sShown) {
        port_mods_lang_sync(); // the mods' names in the language shown (port_mods_apply.c)
        return;
    }
    for (k = sSavedCount - 1; k >= 0; k--)
        *(volatile uint32_t *)(uintptr_t)sSaved[k][0] = sSaved[k][1];
    free(sSaved);
    sSaved = NULL;
    sSavedCount = 0;
    sShown = t;
    port_mods_lang_sync(); // the mods' names in the language shown (port_mods_apply.c)
    { // a language the HD text cannot draw yet: the GBA text while it is shown, the choice before it back after
        static int forced, before;
        if (port_game_text_gba_only() && !forced) {
            forced = 1;
            before = gPortUiOriginal;
            gPortUiOriginal = 1;
        } else if (!port_game_text_gba_only() && forced) {
            forced = 0;
            gPortUiOriginal = before;
        }
    }
    if (!t || !*t->count)
        return;   // (its graphics still come through port_art_override)
    memcpy((void *)(uintptr_t)gPortGameTextBase, t->blob, *t->len);
    sSaved = malloc(sizeof(*sSaved) * *t->count);
    for (k = 0; k < *t->count; k++) {
        volatile uint32_t *slot = (volatile uint32_t *)(uintptr_t)t->fix[k][0];
        sSaved[k][0] = t->fix[k][0];
        sSaved[k][1] = *slot;
        *slot = t->fix[k][1];
    }
    sSavedCount = *t->count;
}

int port_game_text_ready(void) {
    return sReady;
}

const uint8_t *port_art_override(const void *src, uint32_t *size) {
    int k;
    if (!sShown || !sShown->art_count)
        return NULL;
    for (k = 0; k < *sShown->art_count; k++)
        if (sShown->art_list[k][0] == (uint32_t)(uintptr_t)src) {
            *size = sShown->art_list[k][2];
            return sShown->art + sShown->art_list[k][1];
        }
    return NULL;
}
