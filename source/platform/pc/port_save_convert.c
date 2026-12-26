// An 8 KB EEPROM save of the Expanded (the emulators' .sav: 8-byte blocks in the chip's order) -> the big save's
// 64 KB image (EXP_BIG_SAVE: bytes in order, inventory fixed at SAVE_TINPET_ID ids per kind, bare Tinpet = 2000 /
// 2001). The same rule as ../Medabots/tools/save_convert.py --big-save-to, with the bot list unchanged: the game's
// bots keep their ids (NUM_GAME_MEDABOTS of them in the old save), only the Tinpet and the inventory's layout move.
#include <string.h>

#include "port_game.h"

#define EE_SIZE 0x2000
#define BIG_SIZE 0x10000
#define INV_A 0x7AC       // SaveData.medaparts: the first 0x780 bytes of the inventory
#define INV_A_LEN 0x780
#define INV_B 0x1D04      // SaveData.medapartsExtra: the rest
#define TEAM 0xF2C        // 9 x 16 B: state, gender, Medal, -, 4 x u16 part id, slot
#define CHECKSUM 0x103C
#define BIG_TINPET 2000   // SAVE_TINPET_ID
#define BIG_STRIDE (BIG_TINPET * 2)

static u32 save_size(u32 stride) {
    return INV_B + 4 * stride - INV_A_LEN;
}

static u16 sum_without_checksum(const u8 *img, u32 n) {
    u32 i, s = 0;
    for (i = 0; i < n; i++)
        s += img[i];
    return (u16)(s - img[CHECKSUM] - img[CHECKSUM + 1]);
}

// Inventory byte i (kind * stride + id * 2 + 0/1) of a save image.
static u8 *inv_at(u8 *img, u32 i) {
    return i < INV_A_LEN ? &img[INV_A + i] : &img[INV_B + i - INV_A_LEN];
}

// 1: converted (out = 64 KB); 0: not an 8 KB save of this build's game bots (magic or checksum), out untouched.
int port_save_convert_eeprom(const u8 *eeprom, u8 *out) {
    static u8 img[EE_SIZE], big[BIG_SIZE];
    u32 n0 = NUM_GAME_MEDABOTS, s0 = ((n0 + 3) & ~3u) * 2, i, k, t, s;
    u32 size1 = save_size(BIG_STRIDE);
    if (save_size(s0) > EE_SIZE)
        return 0;
    for (i = 0; i < EE_SIZE; i += 8)
        for (k = 0; k < 8; k++)
            img[i + k] = eeprom[i + 7 - k];
    if (memcmp(img, "MEDAROT2 Ver.", 13))
        return 0;
    if ((img[CHECKSUM] | img[CHECKSUM + 1] << 8) != sum_without_checksum(img, save_size(s0)))
        return 0;
    // team: the bare Tinpet N0 / N0 + 1 -> 2000 / 2001 (slots in use only, as save_convert.py)
    for (s = 0; s < 9; s++) {
        u8 *at = &img[TEAM + 16 * s];
        if (!at[0])
            continue;
        for (k = 0; k < 4; k++) {
            u32 v = at[4 + 2 * k] | at[5 + 2 * k] << 8;
            if (v == n0 || v == n0 + 1) {
                v = v - n0 + BIG_TINPET;
                at[4 + 2 * k] = (u8)v;
                at[5 + 2 * k] = (u8)(v >> 8);
            }
        }
    }
    memset(big, 0xFF, sizeof(big));
    memcpy(big, img, INV_B);
    memset(big + INV_B, 0, size1 - INV_B);
    memset(big + INV_A, 0, INV_A_LEN);
    for (t = 0; t < 4; t++) // inventory id by id: the game's bots keep their ids
        for (i = 0; i < n0 * 2; i++)
            *inv_at(big, t * BIG_STRIDE + i) = *inv_at(img, t * s0 + i);
    {
        u16 sum = sum_without_checksum(big, size1);
        big[CHECKSUM] = (u8)sum;
        big[CHECKSUM + 1] = (u8)(sum >> 8);
    }
    memcpy(out, big, BIG_SIZE);
    return 1;
}
