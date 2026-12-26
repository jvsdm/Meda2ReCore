// Map scripts in mods (docs/MODS.md, "Scripts"): a mod's events/NNNN.evt, assembled at load (port_evt.h) with the
// mod's events/_opcodes.json. While the open save's ruleset is one of the mod's, the engine reads a block of map
// scripts of its own: the image's, plus new banks (0x4000 bytes each) holding the mod's scripts, with the header's
// start and bank of each of those ids pointing at them. Other rulesets read the image's block.
#ifndef PORT_MOD_EVENTS_H
#define PORT_MOD_EVENTS_H
#include <stdint.h>

// Reads and assembles mod_dir/events (if any) for mod mod_id. mod_bank: the byte "bank=mod" becomes (-1: the mod has
// no lines). 0 = ok (or no events/); -1 = an error in err ("events/0471.evt:12: unknown command Foo").
int port_mod_events_load(const char *mod_dir, const char *mod_id, int mod_bank, char *err, int errlen);
int port_mod_events_count(const char *mod_id);    // scripts the mod brings
uint32_t port_mod_events_bytes(const char *mod_id); // their bytes
void port_mod_events_drop(const char *mod_id);    // forgets the mod's scripts
// port_map_scripts: the block for ruleset (built once from base, the block the ruleset would read), or NULL when the
// ruleset is not a mod's with scripts.
const uint8_t *port_mod_events_block(const char *ruleset, const uint8_t *base);

#endif
