// The first-run screen (port_first_run.c): the package holds no game data, so the first start asks for the player's
// ROM (and, optionally, a save of Medabots Expanded) in the game's window, in the player's language.
#ifndef GUARD_PORT_FIRST_RUN_H
#define GUARD_PORT_FIRST_RUN_H

#include <SDL2/SDL.h>
#include <stddef.h>
#include <stdint.h>

// the faces port_fr_text draws in (port_text.c)
#define PORT_FR_TITLE 0
#define PORT_FR_MENU 1
#define PORT_FR_MSG 2
float port_fr_width(int face, const char *text, float scale);
float port_fr_text(SDL_Renderer *r, int face, const char *text, float x, float y, float scale, SDL_Color ink,
                   SDL_Color rim, int align);

// port_import.c: a ROM the player has -> this build's game image (malloc) in the private cache. 1 ok, with *version
// the patch that took it ("medabots": Rokusho USA, else the converter's file name without .bps); 0: *why is a text
// key (pfr_err_*).
int port_import_rom(const uint8_t *rom, size_t len, char *version, size_t vn, const char **why);
const char *port_import_cache(void); // the cache's path
void port_dirs_init(void);           // the data folder (before options.ini is read)

void port_setup_folder(void);        // setup/ next to the program, from the setup page (after options.ini is read)

// The screen: returns 1 once the image is in the cache (out: its path), 0 if the player quit.
// script: --first-run-script FILE (tests), one action a frame: "lang CODE", "drop FILE", "save FILE", "shot FILE",
// "play", "quit".
int port_first_run(char *out, size_t n, const char *script);
extern int gPortStartScale; // the window's scale (--scale), for the window the screen opens
extern const char *gPortFirstRunScript;

SDL_Renderer *port_video_renderer(void); // port_sdl.c
void port_pad_event(const SDL_Event *e);
int port_video_init(int scale);

#endif
