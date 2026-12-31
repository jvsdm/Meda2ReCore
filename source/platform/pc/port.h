// PC build: the platform layer that stands in for the GBA hardware.
// The game's C runs as a 64-bit program whose stored pointers are still 4 bytes (include/ptr32.h). EWRAM, IWRAM, I/O, palette, VRAM, OAM and the ROM are mapped at the
// GBA's own addresses (port_mem.c), so the fixed addresses in symbols.ld and the pointers inside the ROM data work
// unchanged. The ROM is the GBA build of this same tree (tools/native/build_rom.py).
#ifndef GUARD_PORT_H
#define GUARD_PORT_H

#include <stddef.h>
#include <stdint.h>

#include "ptr32.h"

#define GBA_W 240
#define GBA_H 160
// Widescreen (gPortWide): the frame is PORT_WIDE_W wide, the GBA's 240 at PORT_WIDE_PAD. The field is drawn over all
// of it (port_ppu.c, gPortWideFrame); the other screens only in the middle 240 (the sides black).
#define PORT_WIDE_W 360
#define PORT_WIDE_PAD 60
extern int gPortWideFrame;       // this frame is drawn wide (set by port_main.c before the lines)
extern int gPortWideBgW;         // the field's BG map width in pixels: the wide sides show the map only inside it
extern int16_t gPortObjX[128];   // OAM entry i's whole X (oam.c), used while (gPortObjX[i] & 0x1FF) == its 9 bits
// widescreen with the field menu open: the menu (BG layers narrower than 512, sprites below the field's 47, the
// HD text) drawn this many pixels to the right, at the wide screen's right edge (0 otherwise)
extern int gPortWideUi;
// widescreen, the camera at the map's edge: the wide frame slides this many pixels into the map (port_wide_shift),
// so the map reaches the screen's edges; the map layers and the field's sprites move with it, the rest stays
extern int gPortWideShift;
extern int16_t gPortObjDx[128]; // OAM entry i drawn this many pixels right (the menu's +gPortWideUi, the field's -shift)
extern uint8_t gPortObjMap[128]; // OAM entry i is the field's (cut at the map's edge); 2: one port_voxel.c stands up itself

// port_mem.c
int port_mem_map(void);
int port_load_rom(const char *path);
// port_import.c: the game image to load (cache, or imported from the player's ROM); saves go in port_data_dir()
int port_import(const char *rom_arg, char *out, size_t n);
const char *port_data_dir(void);
int port_load_funcs(const char *path);
void port_install_fault_handler(void);
const char *port_func_name(uint32_t armAddr);

// port_ppu.c: draws one GBA line into out (ARGB8888, GBA_W pixels; with gPortWideFrame also out[-PORT_WIDE_PAD..-1]
// and out[GBA_W..GBA_W + PORT_WIDE_PAD - 1]).
void port_ppu_frame_start(void);
void port_ppu_draw_line(int y, uint32_t *out);

// port_dma.c
void port_dma_hblank(void);
void port_dma_vblank(void);

// port_sdl.c
int port_video_init(int scale);
void port_present(const uint32_t *frame);
int port_poll_input(void); // 0 = quit requested
int port_buttons_arg(const char *name); // --buttons auto|switch|xbox|ps|keys (port_sdl.c); 0 = unknown name
void port_frame_pace(void);
void port_video_apply(void); // full screen as gPortFullscreen (port_options.h)
int port_take_key(void); // the last key pressed since the last call (SDL scancode), 0 = none
extern const char *gPortShotHdPath; // --shot-hd
void port_save_shot_hd(void);
void port_save_shot_hd_to(const char *path);

// port_text.c: screen text at the window's resolution (see port_text.h)
void port_ui_text(int screen);
extern int gPortUiOriginal;

// port_audio.c: GBA sound (PSG channels 1-4, Direct Sound FIFO A / B) mixed at 48 kHz.
int port_audio_init(const char *wavPath, int quiet);
void port_audio_frame(void); // one frame of sound, after the VBlank handler
void port_audio_dma_start(int ch);
void port_audio_close(void);
int port_audio_pace(void); // 1 if the sound card paced this frame

// port_save.c
void port_save_open(const char *path);
void port_save_flush(void);
// save slots (no --save): see port_save.c
#define PORT_SLOTS 10
extern int gPortSlots;
void port_slots_init(const char *dir, const char *old_save);
void port_slot_path(int k, const char *ext, char *out, size_t n);
void port_thumb_grab(void); // port_sdl.c: the picture shown now, kept for the next save's slot picture

// port_ppu.c: set by the DMA when it writes the BG2/BG3 reference point (BGxX/BGxY), so the line reloads it.
extern int gPortAffineReload;

// port_watchdog.c
void port_watchdog_start(const char *symPath);
const char *port_native_name(uintptr_t addr, uint32_t *offset);
uint32_t port_native_off(uintptr_t addr);
extern int gPortFrame;
extern int gPortTrace;
extern int gPortAutoBattle;

#endif
