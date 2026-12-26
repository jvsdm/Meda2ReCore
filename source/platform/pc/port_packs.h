// Packs (docs/superpowers/specs/2026-12-10-pacotes-rom-design.md): the content of another game (Shingata Medarot,
// Medarot Navi) the release does not carry. The player imports their own ROM of it once; the pack's recipe
// (packs/<pack>.<version>.rcp next to the exe, tools/native/pack_recipe.py) rebuilds the pieces from it into
// packs/<pack>.bin in the data folder, written into the game image at every start. Without a pack its bots are
// absent: hidden like an empty mod slot (port_bot_present).
#ifndef GUARD_PORT_PACKS_H
#define GUARD_PORT_PACKS_H

#include <stddef.h>
#include <stdint.h>

struct PortPackIds {
    const char *id; // "shingata", "navi"
    int first, last; // its bot ids (bot_ids.json)
};
extern const struct PortPackIds gPortPackIds[]; // build_native/pack_ids.c; {0} ends it

void port_packs_set_image_crc(uint32_t crc); // port_import.c: the base image's CRC (0: a dev image, packs inside)
void port_packs_boot(void);                  // after port_load_rom: the imported packs into the image; presence
int port_pack_present(const char *id);       // its content is in the image (imported, or a dev image)
int port_pack_known(const char *id);         // the exe has a recipe for it (packs/<id>.*.rcp)
int port_bot_in_absent_pack(uint32_t id);    // the bot belongs to a pack that is not present
int port_pack_cached(const char *id);        // its file in the data folder is there and made for this build
// A ROM the player picked: the pack whose recipe takes it (by CRC32) is rebuilt into packs/<pack>.bin; 1 ok
// (*pack: its id), 0: *why is a text key (pfr_err_pack_rom, pfr_err_read, pfr_err_write). In effect from the next
// start (port_packs_boot), or at once before the game image is loaded (the first-run screen).
int port_pack_import(const uint8_t *rom, size_t len, char *pack, size_t pn, const char **why);

#endif
