// Window, keyboard / gamepad and frame pacing (SDL2).
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "port_voxel.h"
#include "port_options.h"

void port_text_draw(SDL_Renderer *r, float ox, float oy, float scale);

static SDL_Window *sWindow;
static SDL_Renderer *sRenderer;
static SDL_Texture *sTexture;
static SDL_GameController *sPad;
static Uint64 sNextFrame;
static int sFast;
// Fast forward: the game runs gPortSpeed frames (1-5) for each one shown. Keys 1-5 of the main row set it; a
// controller's right / left trigger (R2 / ZR, L2 / ZL) steps it up / down. Tab held: as fast as it goes.
int gPortSpeed = 1;
static int sSpeedFrame; // frames run of the current group of gPortSpeed
static int sTrigger[2]; // the triggers held (L, R): one step for each press
static int sLastKey;    // the last key pressed (port_take_key: the options screen's key remap)

int port_take_key(void) {
    int k = sLastKey;
    sLastKey = 0;
    return k;
}
uint16_t gPortScriptKeys; // keys pressed by --keys (GBA order, 1 = pressed)
int gPortHidden;

// The button icons' set (port_text.c): --buttons switch|xbox|ps|keys|gba fixes it (gba: the game's own); auto (-1, the default) follows the
// last device used: a key -> the keyboard's, a controller's button or stick -> its type's (unknown types: Xbox).
enum { ICONS_SWITCH, ICONS_XBOX, ICONS_PS, ICONS_KEYS, ICONS_GBA };
int gPortButtons = -1;
static int sLastDevice = ICONS_KEYS;

static int pad_icons(SDL_GameController *pad) {
    switch (SDL_GameControllerGetType(pad)) {
    case SDL_CONTROLLER_TYPE_PS3:
    case SDL_CONTROLLER_TYPE_PS4:
#if SDL_VERSION_ATLEAST(2, 0, 14)
    case SDL_CONTROLLER_TYPE_PS5:
#endif
        return ICONS_PS;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
#if SDL_VERSION_ATLEAST(2, 24, 0)
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
#endif
        return ICONS_SWITCH;
    default:
        return ICONS_XBOX;
    }
}

// Full screen (the desktop's resolution) as gPortFullscreen says; F11 / Alt+Enter flips it.
void port_video_apply(void) {
    if (sWindow)
        SDL_SetWindowFullscreen(sWindow, gPortFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

int port_icon_set(void) {
    return gPortButtons >= 0 ? gPortButtons : sLastDevice;
}

int port_buttons_arg(const char *name) {
    static const char *const names[] = {"switch", "xbox", "ps", "keys", "gba"};
    int i;
    for (i = 0; i < 5; i++)
        if (!strcmp(name, names[i]))
            return gPortButtons = i, 1;
    if (!strcmp(name, "auto"))
        return gPortButtons = -1, 1;
    return 0;
}

// The window, made once: the first-run screen (port_first_run.c) opens it before the game and the game keeps it.
int port_video_init(int scale) {
    if (sWindow)
        return 1;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 0;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    sWindow = SDL_CreateWindow("Meda2 ReCore", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               (gPortWide ? PORT_WIDE_W : GBA_W) * scale,
                               GBA_H * scale, SDL_WINDOW_RESIZABLE | (gPortHidden ? SDL_WINDOW_HIDDEN : 0));
    if (!sWindow)
        return 0;
    sRenderer = SDL_CreateRenderer(sWindow, -1, SDL_RENDERER_ACCELERATED);
    if (!sRenderer)
        sRenderer = SDL_CreateRenderer(sWindow, -1, SDL_RENDERER_SOFTWARE);
    sTexture = SDL_CreateTexture(sRenderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, PORT_WIDE_W, GBA_H);
    sNextFrame = SDL_GetPerformanceCounter();
    return 1;
}

SDL_Renderer *port_video_renderer(void) {
    return sRenderer;
}

// A controller plugged in or out (the game's loop, and the first-run screen's before it): the one the game reads.
void port_pad_event(const SDL_Event *e) {
    if (e->type == SDL_CONTROLLERDEVICEADDED && !sPad) {
        sPad = SDL_GameControllerOpen(e->cdevice.which);
        if (sPad)
            sLastDevice = pad_icons(sPad); // a controller plugged in (or there at start): its icons
    } else if (e->type == SDL_CONTROLLERDEVICEREMOVED && sPad &&
               e->cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(sPad))) {
        SDL_GameControllerClose(sPad);
        sPad = NULL;
        sLastDevice = ICONS_KEYS;
    }
}

// --shot-hd: the last frame at the window's size, with the text layer (port_main.c saves it at quit).
const char *gPortShotHdPath;
static SDL_Surface *sShotHd;

void port_save_shot_hd(void) {
    if (gPortShotHdPath && sShotHd)
        SDL_SaveBMP(sShotHd, gPortShotHdPath);
}

// --shot-every with --shot-hd: also the window-size frame, to path.
void port_save_shot_hd_to(const char *path) {
    if (sShotHd)
        SDL_SaveBMP(sShotHd, path);
}

void port_speed_draw(SDL_Renderer *r, float ox, float oy, float scale, int speed); // port_text.c

// The save slots' picture (port_save.c): the last frame shown when the field's menu opened (port_thumb_grab), saved
// as slotNN.bmp with the slot; a save made elsewhere (link) takes the frame shown then.
static const uint32_t *sLastFrame;
static uint32_t sThumb[GBA_W * GBA_H];
static int sThumbOk;

void port_thumb_grab(void) {
    if (!sLastFrame)
        return;
    int y;
    for (y = 0; y < GBA_H; y++) // the GBA's 240 of each line
        memcpy(sThumb + y * GBA_W, sLastFrame + y * PORT_WIDE_W + PORT_WIDE_PAD, GBA_W * 4);
    sThumbOk = 1;
}

void port_thumb_save(const char *path) {
    SDL_Surface *s;
    if (!sThumbOk)
        port_thumb_grab();
    if (!sThumbOk)
        return;
    s = SDL_CreateRGBSurfaceWithFormatFrom(sThumb, GBA_W, GBA_H, 32, GBA_W * 4, SDL_PIXELFORMAT_ARGB8888);
    if (s) {
        SDL_SaveBMP(s, path);
        SDL_FreeSurface(s);
    }
}

void port_present(const uint32_t *frame) {
    int w, h;
    float scale;
    SDL_FRect dst;
    SDL_Rect src;
    int fw = gPortWide ? PORT_WIDE_W : GBA_W; // the picture's width: widescreen shows all 360
    sLastFrame = frame;
    if (gPortSpeed > 1 && !gPortShotHdPath && sSpeedFrame < gPortSpeed - 1)
        return; // fast forward: only the group's last frame is shown
    SDL_UpdateTexture(sTexture, NULL, frame, PORT_WIDE_W * 4);
    SDL_SetRenderDrawColor(sRenderer, 0, 0, 0, 255);
    SDL_RenderClear(sRenderer);
    // the GBA picture as large as it fits, centred (nearest: square pixels); the text layer at that size on top
    SDL_GetRendererOutputSize(sRenderer, &w, &h);
    scale = (float)w / fw < (float)h / GBA_H ? (float)w / fw : (float)h / GBA_H;
    if (gPortIntegerScale && scale >= 1.0f)
        scale = (float)(int)scale; // whole pixels: every GBA pixel the same size
    dst.w = fw * scale, dst.h = GBA_H * scale;
    dst.x = (w - dst.w) / 2, dst.y = (h - dst.h) / 2;
    src.x = gPortWide ? 0 : PORT_WIDE_PAD, src.y = 0, src.w = fw, src.h = GBA_H;
    if (port_voxel_frame_on()) // the field in 3D (port_voxel.c), the text window and the menus' sprites flat over it
        port_voxel_draw(sRenderer, dst.x, dst.y, dst.w, dst.h, fw);
    else
        SDL_RenderCopyF(sRenderer, sTexture, &src, &dst);
    float picX = dst.x; // the whole picture's left edge (all 360 in widescreen)
    if (gPortWide) // the text layer over the GBA's 240 in the middle (the field menu's at the right edge)
        dst.x += (PORT_WIDE_PAD + gPortWideUi) * scale;
    port_text_draw(sRenderer, dst.x, dst.y, scale);
    if (gPortSpeed > 1) // at the picture's own bottom left, not the 240's: it stays put when the menu opens
        port_speed_draw(sRenderer, picX, dst.y, scale, gPortSpeed);
    if (gPortShotHdPath) {
        if (!sShotHd || sShotHd->w != w || sShotHd->h != h) {
            SDL_FreeSurface(sShotHd);
            sShotHd = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
        }
        SDL_RenderReadPixels(sRenderer, NULL, SDL_PIXELFORMAT_ARGB8888, sShotHd->pixels, sShotHd->pitch);
    }
    SDL_RenderPresent(sRenderer);
}

// KEYINPUT bits: A B SELECT START RIGHT LEFT UP DOWN R L.
static uint16_t read_keys(void) {
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    uint16_t keys = gPortScriptKeys;
    int i;
    for (i = 0; i < PORT_KEY_COUNT; i++) // the player's keys (options.ini / the options screen)
        if (gPortKeys[i] > 0 && gPortKeys[i] < SDL_NUM_SCANCODES && k[gPortKeys[i]])
            keys |= 1 << i;
    if (sPad) {
        static const SDL_GameControllerButton map[10] = {
            SDL_CONTROLLER_BUTTON_A,         SDL_CONTROLLER_BUTTON_B,          SDL_CONTROLLER_BUTTON_BACK,
            SDL_CONTROLLER_BUTTON_START,     SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_DPAD_LEFT,
            SDL_CONTROLLER_BUTTON_DPAD_UP,   SDL_CONTROLLER_BUTTON_DPAD_DOWN,  SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
            SDL_CONTROLLER_BUTTON_LEFTSHOULDER};
        int x = SDL_GameControllerGetAxis(sPad, SDL_CONTROLLER_AXIS_LEFTX);
        int y = SDL_GameControllerGetAxis(sPad, SDL_CONTROLLER_AXIS_LEFTY);
        for (i = 0; i < 10; i++)
            if (SDL_GameControllerGetButton(sPad, map[i]))
                keys |= 1 << i;
        // the left stick as the d-pad: its stronger direction past the dead zone (no diagonals by accident)
        if (abs(x) > 16000 && abs(x) >= abs(y))
            keys |= x > 0 ? 1 << 4 : 1 << 5;
        else if (abs(y) > 16000)
            keys |= y > 0 ? 1 << 7 : 1 << 6;
    }
    sFast = k[SDL_SCANCODE_TAB];
    return keys;
}

int port_poll_input(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT)
            return 0;
        if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) {
            port_pad_event(&e);
        } else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            sLastDevice = ICONS_KEYS;
            if (e.key.keysym.scancode >= SDL_SCANCODE_1 && e.key.keysym.scancode <= SDL_SCANCODE_5)
                gPortSpeed = e.key.keysym.scancode - SDL_SCANCODE_1 + 1;
            if (e.key.keysym.scancode == SDL_SCANCODE_F11 ||
                (e.key.keysym.scancode == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT))) {
                gPortFullscreen ^= 1;
                port_video_apply();
                port_options_save();
            }
            sLastKey = e.key.keysym.scancode;
        } else if (e.type == SDL_CONTROLLERAXISMOTION && (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ||
                                                          e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) {
            int k = e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
            if (e.caxis.value > 16000 && !sTrigger[k]) {
                sTrigger[k] = 1;
                gPortSpeed += k ? 1 : -1;
                gPortSpeed = gPortSpeed < 1 ? 1 : gPortSpeed > 5 ? 5 : gPortSpeed;
                if (sPad)
                    sLastDevice = pad_icons(sPad);
            } else if (e.caxis.value < 8000)
                sTrigger[k] = 0;
        } else if (sPad && (e.type == SDL_CONTROLLERBUTTONDOWN ||
                          (e.type == SDL_CONTROLLERAXISMOTION && (e.caxis.value > 16000 || e.caxis.value < -16000))))
            sLastDevice = pad_icons(sPad);
    }
    *(volatile uint16_t *)(uintptr_t)0x04000130 = (uint16_t)(~read_keys() & 0x3FF);
    return 1;
}

// The GBA draws 59.7275 frames a second; Tab runs without waiting.
void port_frame_pace(void) {
    Uint64 freq = SDL_GetPerformanceFrequency(), now = SDL_GetPerformanceCounter();
    Uint64 step = (Uint64)(freq / 59.7275);
    if (sFast || gPortHidden) {
        sNextFrame = now;
        return;
    }
    if (gPortSpeed > 1) { // one wait for each group of gPortSpeed frames (the sound drops what it cannot play)
        if (++sSpeedFrame < gPortSpeed)
            return;
        sSpeedFrame = 0;
    } else if (sSpeedFrame) {
        sSpeedFrame = 0;
        sNextFrame = now;
    } else if (port_audio_pace()) {
        sNextFrame = SDL_GetPerformanceCounter();
        return;
    }
    sNextFrame += step;
    if (now > sNextFrame + step * 4) {
        sNextFrame = now; // fell behind: do not try to catch up
        return;
    }
    while ((now = SDL_GetPerformanceCounter()) < sNextFrame) {
        Uint64 left = (sNextFrame - now) * 1000 / freq;
        if (left > 2)
            SDL_Delay((Uint32)(left - 1));
    }
}
