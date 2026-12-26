// Includes the game's headers next to the C library's: functions.h declares memcpy with the GBA compiler's
// size type, which clashes with <string.h>; the game's declaration is renamed away here.
#ifndef GUARD_PORT_GAME_H
#define GUARD_PORT_GAME_H
#include <string.h>
#define memcpy memcpy_gba_decl
#include "global.h"
#undef memcpy
#endif
