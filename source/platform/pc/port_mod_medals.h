// Medals in mods (docs/MODS.md, "Medals"): a mod's medals/NNN.json changes the game's Medal NNN (0-29): its name,
// Attribute, Aim skill type, compatibility, the levels where its sprite changes form, its skills' steps and its 3
// Medaforces, while the open save's ruleset is one of the mod's. What the file leaves out stays as the game has it.
#ifndef PORT_MOD_MEDALS_H
#define PORT_MOD_MEDALS_H
#include <stdint.h>

#define PORT_GAME_MEDALS 30      // the game's Medals 0-29
#define PORT_MOD_MEDALS 594      // ids a mod may use: the game's, then its new Medals 030-593 (MEDALS_MAX)
#define PORT_MEDAL_ATTRIBUTES 27 // Attributes 0-26 (gAttributeNames)
#define PORT_MEDAL_COMPAT_MAX 10 // compatibility icons (the game uses 0-10)
#define PORT_MEDAFORCES 52       // gMedaforceRecords
#define PORT_MEDAL_NAME_MAX 9    // characters: the game's longest Medal name (the screens copy 11 bytes)

// Reads mod_dir/medals (if any) for mod mod_id. 0 = ok; -1 = an error in err.
int port_mod_medals_load(const char *mod_dir, const char *mod_id, char *err, int errlen);
int port_mod_medals_count(const char *mod_id);
int port_mod_medals_has(const char *mod_id, int id); // a medals/NNN.json of Medal id
void port_mod_medals_drop(const char *mod_id);
// The open save's ruleset: a mod's ruleset gets its Medals, any other the game's.
void port_mod_medals_apply(const char *ruleset);
// The applied mod's Medal names in the language shown (port_mods_lang_sync, after the game's text).
void port_mod_medals_lang_sync(void);
// Medal id's form f (0-4) drawn with the applied mod's picture: its own 16 colours; NULL the game's shared bank.
const uint16_t *port_mod_medal_pal(int id, int f);
// The screens' Medal sprite (sprite entry, after its palette is set): that form's own colours, or the bank's.
void port_medal_sprite_pal(uint32_t sprite, int id, int form);
// The applied mod's icons with colours of their own: a copy into VRAM (the BIOS copies tell where icons went), how
// many there are, and BG tile t's colours when it is still the own-coloured icon tile copied there (NULL: its bank).
void port_icon_copied(const void *src, void *dst, uint32_t bytes);
int port_icon_own_count(void);
const uint16_t *port_icon_tile_pal(int t, const uint8_t *tile);

#endif
