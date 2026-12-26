// Shops in mods (docs/MODS.md, "Shops"): a mod's shops/NN.json gives shop NN's stock (the parts it sells, as many
// rows as it wants, each with its price or the part's) while the open save's ruleset is one of the mod's. The game
// has shops 0-14 (its scripts pick one by the story); 15-255 are new shops, for the mod's own scripts.
#ifndef PORT_MOD_SHOPS_H
#define PORT_MOD_SHOPS_H
#include <stdint.h>

#define PORT_GAME_SHOPS 15  // the game's stocks 0-14, 4 rows each (gShopStockWide)
#define PORT_SHOP_ROWS 64   // rows a file can give

// Reads mod_dir/shops (if any) for mod mod_id. 0 = ok; -1 = error in err.
int port_mod_shops_load(const char *mod_dir, const char *mod_id, char *err, int errlen);
int port_mod_shops_count(const char *mod_id);
void port_mod_shops_drop(const char *mod_id);
// The open save's ruleset: a mod's ruleset uses its shops, any other ruleset the game's.
void port_mod_shops_apply(const char *ruleset);
// Shop shop's rows of the applied mod: ids[] (bot ids) and prices[] (0: the part's); *game 1 when the game's stock
// comes first. -1: the mod has no file for it (the game's stock alone).
int port_mod_shop_rows(uint32_t shop, int *game, uint16_t *ids, uint32_t *prices, int max);
// The game's shop (0-14) whose shopkeeper greets in shop: the file's "keeper", else the shop itself (a new shop: 0).
uint32_t port_mod_shop_keeper(uint32_t shop);

#endif
