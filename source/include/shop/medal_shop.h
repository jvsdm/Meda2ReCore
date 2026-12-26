#ifndef GUARD_SHOP_MEDAL_SHOP_H
#define GUARD_SHOP_MEDAL_SHOP_H

// Mode-2 state 18: Medal list shop screen

#ifdef PORTABLE
typedef u16 rename_n; // the PC's list holds every owned Medal (MEDALS_MAX)
#else
typedef u8 rename_n;
#endif
void medal_rename_draw_list(rename_n start);

#endif // GUARD_SHOP_MEDAL_SHOP_H
