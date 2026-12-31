// The first-run screen, in the game's window and the player's language: the package holds no game data, so the
// first start asks for the player's own ROM (a button that opens the file picker, or the file dropped on the window),
// imports it (port_import.c) and then offers to bring a save of Medabots Expanded into the first free save slot.
// Drawn with the build's own fonts (no game graphics: the game is not there yet). Keyboard, controller and mouse.
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "port.h"
#include "port_first_run.h"
#include "port_options.h"
#include "port_os.h"
#include "port_packs.h"

int gPortStartScale = 4;
const char *gPortFirstRunScript;

const char *port_opt_str(const char *key);
int port_ui_lang(void);
void port_ui_set_lang(int k);
int port_ui_lang_find(const char *code);
const char *port_ui_lang_name(int k);
extern const int gPortUiLangCount;
const char *port_data_dir(void);
const char *port_exe_dir(void);

enum { ASK, DONE };
enum { B_LANG, B_ROM, B_QUIT, B_SAVE = 0, B_SHINGATA, B_NAVI, B_PLAY };

static struct {
    int state, sel, quit, play;
    const char *err;     // a text key, or NULL
    char version[64];    // the patch that took the ROM
    char note[160];      // the save import's result (already in words)
    int note_bad;
} S;

static const SDL_Color kInk = {255, 255, 255, 255}, kRim = {8, 32, 24, 255}, kGold = {248, 224, 56, 255},
                       kErr = {255, 140, 120, 255}, kBg = {14, 44, 34, 255}, kPanel = {22, 62, 48, 255},
                       kNone = {0, 0, 0, 0};

static const char *str(const char *key) {
    return port_opt_str(key);
}

// ---------------------------------------------------------------- actions

static int ends_with(const char *s, const char *ext) {
    size_t n = strlen(s), e = strlen(ext);
    return n >= e && !SDL_strcasecmp(s + n - e, ext);
}

static void do_rom(const char *path) {
    size_t len = 0;
    void *buf = SDL_LoadFile(path, &len);
    const char *why = "pfr_err_read";
    S.err = NULL;
    if (port_import_rom(buf, len, S.version, sizeof(S.version), &why)) {
        S.state = DONE, S.sel = B_PLAY;
        fprintf(stderr, "port: imported %s (%s) -> %s\n", path, S.version, port_import_cache());
    } else
        S.err = why;
    SDL_free(buf);
}

// A save of Medabots Expanded (the EEPROM's 8 KB, or the 64 KB big save, without what the emulator put around it) into
// the first free slot: the slot list shows it and opening it converts it (port_save.c). Returns the slot (1 on), or
// one of these.
enum { SAVE_BAD = 0, SAVE_FULL = -1, SAVE_UNWRITTEN = -2 };

static int save_to_slot(const char *path) {
    size_t port_save_find(const uint8_t *file, size_t n, size_t *at); // port_save.c
    size_t len = 0, at = 0;
    uint8_t *buf = SDL_LoadFile(path, &len);
    char dir[1100], slot[1200];
    struct stat st;
    FILE *f;
    int k, ok;
    if (!buf || !(len = port_save_find(buf, len, &at))) {
        SDL_free(buf);
        return SAVE_BAD;
    }
    snprintf(dir, sizeof(dir), "%ssaves", port_data_dir());
    port_os_mkdir(dir);
    for (k = 0; k < PORT_SLOTS; k++) {
        snprintf(slot, sizeof(slot), "%s/slot%02d.sav", dir, k + 1);
        if (stat(slot, &st))
            break;
    }
    if (k == PORT_SLOTS) {
        SDL_free(buf);
        return SAVE_FULL;
    }
    f = fopen(slot, "wb");
    ok = f && fwrite(buf + at, 1, len, f) == len;
    if (f)
        ok = !fclose(f) && ok;
    if (f && !ok)
        remove(slot); // half a save would take the slot
    SDL_free(buf);
    return ok ? k + 1 : SAVE_UNWRITTEN;
}

static void do_save(const char *path) {
    int slot = save_to_slot(path);
    S.note_bad = slot <= 0;
    if (slot > 0) {
        const char *t = str("pfr_save_ok"), *hash = strchr(t, '#');
        if (hash)
            snprintf(S.note, sizeof(S.note), "%.*s%d%s", (int)(hash - t), t, slot, hash + 1);
        else
            snprintf(S.note, sizeof(S.note), "%s", t);
    } else
        snprintf(S.note, sizeof(S.note), "%s",
                 str(slot == SAVE_BAD ? "pfr_save_bad" : slot == SAVE_FULL ? "pfr_save_full" : "pfr_err_write"));
}

// ---------------------------------------------------------------- setup/

// setup/NAME.EXT becomes setup/NAME.done: its turn is over. 0: there is none, or the folder cannot be written (then
// it is left alone, or it would come in again at every start).
static int setup_take(const char *name, const char *ext, char *done, size_t n) {
    char path[1200];
    snprintf(path, sizeof(path), "%ssetup/%s.%s", port_exe_dir(), name, ext);
    snprintf(done, n, "%ssetup/%s.done", port_exe_dir(), name);
    return port_os_replace(path, done);
}

// A package made by the setup page (web/setup) brings a folder setup/ next to the program: game.bin, the game image
// made from the player's ROM (port_import.c reads it there), language.txt, a language code, and save.sav, a save of
// Medabots Expanded. The last two are taken once, on the first start; a save that finds every slot taken waits.
void port_setup_folder(void) {
    char path[1200], done[1200], code[32] = "";
    struct stat st;
    FILE *f;
    if (setup_take("language", "txt", done, sizeof(done)) && (f = fopen(done, "r")) != NULL) {
        int k;
        if (fgets(code, sizeof(code), f))
            code[strcspn(code, "\r\n ")] = 0;
        fclose(f);
        if ((k = port_ui_lang_find(code)) >= 0) {
            port_ui_set_lang(k);
            port_options_save();
        }
        fprintf(stderr, "port: setup: language %s%s\n", code, k < 0 ? " (unknown)" : "");
    }
    snprintf(path, sizeof(path), "%ssetup/save.sav", port_exe_dir());
    if (!stat(path, &st)) {
        int slot = setup_take("save", "sav", done, sizeof(done)) ? save_to_slot(done) : SAVE_UNWRITTEN;
        if (slot == SAVE_FULL || slot == SAVE_UNWRITTEN)
            port_os_replace(done, path); // the next start tries again
        fprintf(stderr, "port: setup: save %s %d\n", slot > 0 ? "in slot" : "not brought in:", slot);
    }
}

// A ROM of another game (Shingata Medarot, Medarot Navi): its pack (port_packs.c), in from the game's start.
static void do_pack(const char *path) {
    size_t len = 0;
    void *buf = SDL_LoadFile(path, &len);
    char pack[16], name[32];
    const char *why = "pfr_err_read";
    S.note_bad = 1;
    if (port_pack_import(buf, len, pack, sizeof(pack), &why)) {
        const char *t = str("pfr_pack_ok"), *hash = strchr(t, '#');
        snprintf(name, sizeof(name), "pcp_%s", pack);
        if (hash)
            snprintf(S.note, sizeof(S.note), "%.*s%s%s", (int)(hash - t), t, str(name), hash + 1);
        else
            snprintf(S.note, sizeof(S.note), "%s", t);
        S.note_bad = 0;
        fprintf(stderr, "port: pack %s imported from %s\n", pack, path);
    } else
        snprintf(S.note, sizeof(S.note), "%s", str(why));
    SDL_free(buf);
}

// The pack is imported for this build (its file made for this image: an older one asks for the ROM again).
static int pack_in(const char *id) {
    return port_pack_cached(id);
}

// The file picker. On a system without one: the line that says the file can be dragged onto the window.
static int pick(int save, char *out, size_t n) {
    int r = port_os_pick(save ? PORT_PICK_SAVE : PORT_PICK_ROM, str(save ? "pfr_save" : "pfr_pick"), out, n);
    if (r < 0 && S.state == ASK)
        S.err = "pfr_drop";
    else if (r < 0)
        snprintf(S.note, sizeof(S.note), "%s", str("pfr_drop")), S.note_bad = 1;
    return r > 0;
}

static void set_lang(int k) {
    int n = gPortUiLangCount;
    port_ui_set_lang(((k % n) + n) % n);
    port_options_save();
}

static void activate(void) {
    char path[1024];
    if (S.state == ASK) {
        if (S.sel == B_LANG)
            set_lang(port_ui_lang() + 1);
        else if (S.sel == B_ROM && pick(0, path, sizeof(path)))
            do_rom(path);
        else if (S.sel == B_QUIT)
            S.quit = 1;
    } else if (S.sel == B_SAVE) {
        if (pick(1, path, sizeof(path)))
            do_save(path);
    } else if (S.sel == B_SHINGATA || S.sel == B_NAVI) {
        if (pick(0, path, sizeof(path)))
            do_pack(path);
    } else
        S.play = 1;
}

static void dropped(const char *path) {
    if (S.state == DONE && (ends_with(path, ".sav") || ends_with(path, ".srm")))
        do_save(path);
    else if (S.state == DONE)
        do_pack(path);
    else if (S.state == ASK)
        do_rom(path);
}

// ---------------------------------------------------------------- drawing (GBA pixels, s window pixels each)

static float sS, sOx, sOy;

static void box(float x, float y, float w, float h, SDL_Color c) {
    SDL_FRect r = {sOx + x * sS, sOy + y * sS, w * sS, h * sS};
    SDL_SetRenderDrawColor(port_video_renderer(), c.r, c.g, c.b, c.a);
    SDL_RenderFillRectF(port_video_renderer(), &r);
}

static void text(int face, const char *t, float x, float y, float size, SDL_Color ink, int align) {
    port_fr_text(port_video_renderer(), face, t, sOx + x * sS, sOy + y * sS, sS * size, ink, kRim, align);
}

// The words wrapped to width; returns the y after the last line.
static float para(const char *t, float x, float y, float width, float size, SDL_Color ink) {
    char line[256];
    const char *p = t;
    while (*p) {
        const char *best = NULL, *q = p;
        while (*q && *q != '|') {
            const char *e = q;
            while (*e && *e != ' ' && *e != '|')
                e++;
            snprintf(line, sizeof(line), "%.*s", (int)(e - p), p);
            if (best && port_fr_width(PORT_FR_MSG, line, size) > width)
                break;
            best = e;
            q = *e == ' ' ? e + 1 : e;
        }
        if (!best)
            best = q;
        snprintf(line, sizeof(line), "%.*s", (int)(best - p), p);
        text(PORT_FR_MSG, line, x, y, size, ink, 1);
        y += 11 * size;
        p = best;
        while (*p == ' ' || *p == '|')
            p++;
    }
    return y;
}

static const float kBtnX = 60, kBtnW = 120, kBtnH = 15;

static void button(int k, float y, const char *label) {
    int on = S.sel == k;
    box(kBtnX - 1, y - 1, kBtnW + 2, kBtnH + 2, on ? kGold : kRim);
    box(kBtnX, y, kBtnW, kBtnH, on ? (SDL_Color){60, 120, 92, 255} : (SDL_Color){30, 76, 58, 255});
    text(PORT_FR_MENU, label, 120, y + 11, 1, on ? kGold : kInk, 1);
}

static float button_y(int k) {
    return S.state == ASK ? (k == B_ROM ? 106 : 124) : 78 + 17 * k;
}

static void draw(void) {
    SDL_Renderer *r = port_video_renderer();
    int w, h;
    float y;
    char lang[96];
    SDL_GetRendererOutputSize(r, &w, &h);
    sS = (float)w / GBA_W < (float)h / GBA_H ? (float)w / GBA_W : (float)h / GBA_H;
    sOx = (w - GBA_W * sS) / 2, sOy = (h - GBA_H * sS) / 2;
    SDL_SetRenderDrawColor(r, kBg.r, kBg.g, kBg.b, 255);
    SDL_RenderClear(r);
    box(0, 0, GBA_W, GBA_H, kPanel);
    if (S.state == ASK) {
        text(PORT_FR_TITLE, str("pfr_title"), 120, 20, 1, kGold, 1);
        y = para(str("pfr_intro"), 120, 36, 214, 0.8f, kInk);
        if (S.err)
            para(str(S.err), 120, y + 1, 214, 0.8f, kErr);
        snprintf(lang, sizeof(lang), "%s:  <  %s  >", str("pfr_lang"), port_ui_lang_name(port_ui_lang()));
        text(PORT_FR_MENU, lang, 120, 98, 1, S.sel == B_LANG ? kGold : kInk, 1);
        button(B_ROM, button_y(B_ROM), str("pfr_pick"));
        button(B_QUIT, button_y(B_QUIT), str("pfr_quit"));
        para(str("pfr_drop"), 120, 151, 220, 0.7f, kInk);
    } else {
        char ok[160];
        char key[96];
        snprintf(key, sizeof(key), "pfr_rom_%s", S.version);
        snprintf(ok, sizeof(ok), "%s %s", str("pfr_ok"), strcmp(str(key), key) ? str(key) : S.version);
        text(PORT_FR_TITLE, str("pfr_done"), 120, 20, 1, kGold, 1);
        y = para(ok, 120, 34, 214, 0.8f, kInk);
        para(str("pfr_packs_d"), 120, y + 2, 220, 0.7f, kInk);
        button(B_SAVE, button_y(B_SAVE), str("pfr_save"));
        button(B_SHINGATA, button_y(B_SHINGATA), str(pack_in("shingata") ? "pfr_pack_shingata_ok" : "pfr_pack_shingata"));
        button(B_NAVI, button_y(B_NAVI), str(pack_in("navi") ? "pfr_pack_navi_ok" : "pfr_pack_navi"));
        button(B_PLAY, button_y(B_PLAY), str("pfr_play"));
        if (S.note[0])
            para(S.note, 120, 153, 226, 0.7f, S.note_bad ? kErr : kGold);
    }
    (void)kNone;
}

static int hit(int mx, int my) {
    float x = (mx - sOx) / sS, y = (my - sOy) / sS;
    int k;
    if (S.state == ASK && y >= 88 && y < 102)
        return B_LANG;
    for (k = S.state == ASK ? B_ROM : B_SAVE; k <= (S.state == ASK ? B_QUIT : B_PLAY); k++)
        if (x >= kBtnX && x < kBtnX + kBtnW && y >= button_y(k) && y < button_y(k) + kBtnH)
            return k;
    return -1;
}

static void move(int d) {
    int lo = S.state == ASK ? B_LANG : B_SAVE, hi = S.state == ASK ? B_QUIT : B_PLAY;
    S.sel += d;
    S.sel = S.sel < lo ? hi : S.sel > hi ? lo : S.sel;
}

static void event(const SDL_Event *e) {
    int k;
    switch (e->type) {
    case SDL_QUIT:
        S.quit = 1;
        break;
    case SDL_CONTROLLERDEVICEADDED:
    case SDL_CONTROLLERDEVICEREMOVED:
        port_pad_event(e);
        break;
    case SDL_DROPFILE:
        dropped(e->drop.file);
        SDL_free(e->drop.file);
        break;
    case SDL_MOUSEMOTION:
        if ((k = hit(e->motion.x, e->motion.y)) >= 0)
            S.sel = k;
        break;
    case SDL_MOUSEBUTTONDOWN:
        if (e->button.button == SDL_BUTTON_LEFT && (k = hit(e->button.x, e->button.y)) >= 0) {
            S.sel = k;
            if (k == B_LANG && S.state == ASK)
                set_lang(port_ui_lang() + ((e->button.x - sOx) / sS < 120 ? -1 : 1));
            else
                activate();
        }
        break;
    case SDL_KEYDOWN:
        switch (e->key.keysym.scancode) {
        case SDL_SCANCODE_UP: move(-1); break;
        case SDL_SCANCODE_DOWN: move(1); break;
        case SDL_SCANCODE_LEFT:
        case SDL_SCANCODE_RIGHT:
            if (S.state == ASK && S.sel == B_LANG)
                set_lang(port_ui_lang() + (e->key.keysym.scancode == SDL_SCANCODE_LEFT ? -1 : 1));
            break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_SPACE:
        case SDL_SCANCODE_Z:
            activate();
            break;
        case SDL_SCANCODE_ESCAPE:
            if (S.state == ASK)
                S.quit = 1;
            break;
        default:
            break;
        }
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        switch (e->cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: move(-1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: move(1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
            if (S.state == ASK && S.sel == B_LANG)
                set_lang(port_ui_lang() + (e->cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? -1 : 1));
            break;
        case SDL_CONTROLLER_BUTTON_A:
        case SDL_CONTROLLER_BUTTON_START:
            activate();
            break;
        case SDL_CONTROLLER_BUTTON_B:
            if (S.state == ASK)
                S.quit = 1;
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
}

// --first-run-script: one line a frame (tests drive the same actions the player's input does).
static void script_step(FILE *f) {
    char line[1100], arg[1024];
    if (!f || !fgets(line, sizeof(line), f))
        return;
    line[strcspn(line, "\r\n")] = 0;
    arg[0] = 0;
    sscanf(line, "%*s %1023[^\n]", arg);
    if (!strncmp(line, "lang ", 5)) {
        extern int port_ui_lang_find(const char *code);
        int k = port_ui_lang_find(arg);
        if (k >= 0)
            set_lang(k);
    } else if (!strncmp(line, "drop ", 5))
        dropped(arg);
    else if (!strncmp(line, "save ", 5))
        do_save(arg);
    else if (!strncmp(line, "pack ", 5))
        do_pack(arg);
    else if (!strncmp(line, "shot ", 5)) {
        SDL_Renderer *r = port_video_renderer();
        int w, h;
        SDL_Surface *s;
        draw();
        SDL_GetRendererOutputSize(r, &w, &h);
        s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
        SDL_RenderReadPixels(r, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
        SDL_SaveBMP(s, arg);
        SDL_FreeSurface(s);
    } else if (!strcmp(line, "play"))
        S.play = S.state == DONE;
    else if (!strcmp(line, "quit"))
        S.quit = 1;
}

int port_first_run(char *out, size_t n, const char *script) {
    FILE *sf = script ? fopen(script, "r") : NULL;
    memset(&S, 0, sizeof(S));
    S.sel = B_ROM;
    if (!port_video_init(gPortStartScale)) {
        if (sf)
            fclose(sf);
        return 0;
    }
    SDL_SetWindowTitle(SDL_RenderGetWindow(port_video_renderer()), "Meda2 ReCore");
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    while (!S.quit && !S.play) {
        SDL_Event e;
        while (SDL_PollEvent(&e))
            event(&e);
        script_step(sf);
        if (sf && feof(sf) && !S.play)
            S.quit = 1; // a script that ends without "play": out, as the player quitting
        draw();
        SDL_RenderPresent(port_video_renderer());
        SDL_Delay(16);
    }
    if (sf)
        fclose(sf);
    if (!S.play)
        return 0;
    snprintf(out, n, "%s", port_import_cache());
    return 1;
}
