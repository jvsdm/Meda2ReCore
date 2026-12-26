// The PC build's own options, kept in options.ini in the data folder (port_data_dir), apart from the game's save:
// button icons, the keyboard's keys, text speed, the dialogue's face and size, HD text, window, volume, the menus' language. The options screen
// (src/menu/options_screen.c) reads and changes them through port_opt_get / port_opt_set and saves on leaving.
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "port_options.h"
#include "port_mods.h"

extern int gPortButtons; // port_sdl.c: -1 auto, 0 Switch, 1 Xbox, 2 PlayStation, 3 keyboard, 4 the GBA's own
extern int gPortHidden;
int port_ui_lang_find(const char *code); // port_text.c: the menus' language
void port_ui_set_lang(int k);
const char *port_ui_lang_code(void);
int port_msg_face_find(const char *name); // port_text.c: the dialogue's faces
const char *port_msg_face_name(int k);

// KEYINPUT order: A B SELECT START RIGHT LEFT UP DOWN R L
static const SDL_Scancode kDefaultKeys[PORT_KEY_COUNT] = {
    SDL_SCANCODE_Z,     SDL_SCANCODE_X,    SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_RETURN, SDL_SCANCODE_RIGHT,
    SDL_SCANCODE_LEFT,  SDL_SCANCODE_UP,   SDL_SCANCODE_DOWN,      SDL_SCANCODE_S,      SDL_SCANCODE_A};
static const char *const kKeyNames[PORT_KEY_COUNT] = {"key_a",    "key_b",  "key_select", "key_start", "key_right",
                                                      "key_left", "key_up", "key_down",   "key_r",     "key_l"};

int gPortKeys[PORT_KEY_COUNT];
int gPortTextSpeed = 0;  // 0 the game's speed, 1 fast (2 tiles a frame), 2 faster (4), 3 instant
int gPortHdText = 0;     // 0 (the default): the game's own pixel text (as --original-ui), from the next screen on
int gPortFullscreen = 0;
int gPortIntegerScale = 0; // 1: the picture at a whole multiple of 240 x 160
int gPortVolume = 10;      // 0-10
int gPortTextFont = 0;     // the dialogue's face: gPortMsgFaces[k] (options.ini by its name)
int gPortTextSize = 0;     // 0 normal, 1 large
int gPortWide = 0;         // 1: widescreen (the field 360 px wide)
int gPortVoxel = 0;        // 1: the field in 3D (port_voxel.c)
int gPortButtonsArg;       // --buttons given: options.ini does not change it

static char sPath[1100];
static int sForced; // --options FILE (tests): this file, read and written even in --hidden runs

void port_options_set_path(const char *path) {
    snprintf(sPath, sizeof(sPath), "%s", path);
    sForced = 1;
}
static char sButtonsFile[16] = "auto"; // the file's button icons, kept when --buttons overrides them for a run

void port_options_reset_keys(void) {
    memcpy(gPortKeys, kDefaultKeys, sizeof(gPortKeys));
}

static int clamp(int v, int lo, int hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

void port_options_load(void) {
    char line[256];
    FILE *f;
    port_options_reset_keys();
    if (gPortHidden && !sForced)
        return; // test runs: the defaults, whatever the player chose
    if (!sForced)
        snprintf(sPath, sizeof(sPath), "%soptions.ini", port_data_dir());
    f = fopen(sPath, "r");
    if (!f)
        return;
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '='), *v, *e;
        int i;
        if (!eq || line[0] == '#')
            continue;
        *eq = 0;
        v = eq + 1;
        for (e = v + strlen(v); e > v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); e--)
            e[-1] = 0;
        for (e = eq; e > line && e[-1] == ' '; e--)
            e[-1] = 0;
        while (*v == ' ')
            v++;
        for (i = 0; i < PORT_KEY_COUNT; i++)
            if (!strcmp(line, kKeyNames[i])) {
                SDL_Scancode sc = SDL_GetScancodeFromName(v);
                if (sc != SDL_SCANCODE_UNKNOWN)
                    gPortKeys[i] = sc;
            }
        if (!strcmp(line, "buttons")) {
            snprintf(sButtonsFile, sizeof(sButtonsFile), "%s", v);
            if (!gPortButtonsArg)
                port_buttons_arg(v);
        } else if (!strcmp(line, "text_speed"))
            gPortTextSpeed = clamp(atoi(v), 0, 3);
        else if (!strcmp(line, "hd_text"))
            gPortHdText = !!atoi(v);
        else if (!strcmp(line, "fullscreen"))
            gPortFullscreen = !!atoi(v);
        else if (!strcmp(line, "integer_scale"))
            gPortIntegerScale = !!atoi(v);
        else if (!strcmp(line, "volume"))
            gPortVolume = clamp(atoi(v), 0, 10);
        else if (!strcmp(line, "text_font"))
            gPortTextFont = port_msg_face_find(v);
        else if (!strcmp(line, "text_size"))
            gPortTextSize = !!atoi(v);
        else if (!strcmp(line, "widescreen"))
            gPortWide = !!atoi(v);
        else if (!strcmp(line, "field_3d"))
            gPortVoxel = !!atoi(v);
        else if (!strcmp(line, "language"))
            port_ui_set_lang(port_ui_lang_find(v));
        else if (!strcmp(line, "mods"))
            port_mods_set_list(v);
    }
    fclose(f);
}

void port_options_save(void) {
    static const char *const buttons[] = {"auto", "switch", "xbox", "ps", "keys", "gba"};
    FILE *f;
    int i;
    char mods[1024];
    if ((gPortHidden && !sForced) || !sPath[0])
        return;
    f = fopen(sPath, "w");
    if (!f)
        return;
    fprintf(f, "# Medabots (PC): options. The game's own (time, messages, BGM, scenes) are in the save.\n");
    if (!gPortButtonsArg) // --buttons is for that run: the file keeps its own (unless chosen on the options screen)
        snprintf(sButtonsFile, sizeof(sButtonsFile), "%s", buttons[clamp(gPortButtons + 1, 0, 5)]);
    fprintf(f, "buttons = %s\n", sButtonsFile);
    fprintf(f, "text_speed = %d\nhd_text = %d\nfullscreen = %d\ninteger_scale = %d\nvolume = %d\n", gPortTextSpeed,
            gPortHdText, gPortFullscreen, gPortIntegerScale, gPortVolume);
    fprintf(f, "text_font = %s\ntext_size = %d\nwidescreen = %d\n", port_msg_face_name(gPortTextFont), gPortTextSize,
            gPortWide);
    fprintf(f, "field_3d = %d\n", gPortVoxel);
    fprintf(f, "language = %s\n", port_ui_lang_code());
    if (port_mods_list_string(mods, sizeof(mods))) // the mods on, in their order (none given or changed: no line)
        fprintf(f, "mods = %s\n", mods);
    for (i = 0; i < PORT_KEY_COUNT; i++)
        fprintf(f, "%s = %s\n", kKeyNames[i], SDL_GetScancodeName((SDL_Scancode)gPortKeys[i]));
    fclose(f);
}
