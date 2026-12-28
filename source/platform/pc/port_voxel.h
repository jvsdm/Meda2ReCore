// The field in 3D (gPortVoxel, OPTIONS > SCREEN > Field view): drawn from the game's own layers each frame, the GBA
// picture's logic untouched. BG3 (the ground, whole under the buildings) is the floor; BG2 with BG1 over it (the
// buildings, trees, fences) stand up: a short column of art as a card at its foot, a tall one as a front wall with
// its upper art folded back as the roof. The field's sprites stand as cards at their feet, their shadows lie on the
// floor; the text window, the menus' sprites and the HD text stay flat on top.
#ifndef GUARD_PORT_VOXEL_H
#define GUARD_PORT_VOXEL_H

#include <stdint.h>

// gPortPpuPass: port_ppu_draw_line draws one group into a clear (ARGB 0) line, for port_voxel.c
enum {
    PORT_PASS_PICTURE, // the GBA picture (normal)
    PORT_PASS_ACTORS,  // the field's effects (gPortObjMap 1) of priority 0-2; the actors: port_voxel_sprite
    PORT_PASS_SHADOWS, // ... of priority 3, semi-transparent ones half alpha
    PORT_PASS_UI,      // BG0 and the other sprites (the text window, the menus' cursors and portraits)
};
extern int gPortPpuPass;
extern int gPortVoxel; // the option: 0 the field as on the GBA, 1 in 3D

// port_ppu.c: text BG n over the whole map (w x h map pixels: the field's layers hold all of it), ARGB, 0 where clear
void port_ppu_bg_area(int n, int w, int h, uint32_t *out);
uint32_t port_ppu_bg_stamp(void);
// port_ppu.c: a sprite entry's size, and its pixels (ARGB) into out where that is still clear. pal: a mod bot's colours
void port_ppu_obj_size(uint16_t a0, uint16_t a1, int *w, int *h);
void port_ppu_obj(uint16_t a0, uint16_t a1, uint16_t a2, const uint16_t *pal, uint32_t *out, int stride);

// port_main.c: this frame's field is drawn in 3D (the option on, walking the map, no menu over it)
int port_voxel_field(void);
// port_main.c: the camera (the GBA screen's top left on the map, with the wide frame's shift) and the map's size
void port_voxel_view(int *scroll_x, int *scroll_y, int *map_w, int *map_h);
// the middle of the player's tile on the map; 0: not on it
int port_voxel_player(int *x, int *y);
const uint8_t *port_voxel_collision(int *tw, int *th, int *ox, int *oy);

// port_voxel.c: the passes' frames (PORT_WIDE_W x GBA_H, as the picture's), filled by port_main.c's line loop
uint32_t *port_voxel_frame(int pass);
void port_voxel_set_frame(int on); // this frame is a 3D one (port_main.c, before the lines)
int port_voxel_frame_on(void);
// oam.c: the player's, the NPCs' and the script actors' sprites (and their shadows), every one on the map: a part at a
// time, in the GBA's order (the first in front), x and y from the GBA screen's top left. begin: none again
void port_voxel_sprites_begin(void);
void port_voxel_sprite(int slot, uint32_t a0, uint32_t a1, uint32_t a2, int x, int y, const uint16_t *pal);
struct SDL_Renderer;
// port_sdl.c: draws the 3D field into the picture's rectangle (fw: 240 or 360 GBA pixels across it)
void port_voxel_draw(struct SDL_Renderer *r, float x, float y, float w, float h, int fw);

#endif // GUARD_PORT_VOXEL_H
