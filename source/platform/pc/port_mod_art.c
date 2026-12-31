// Mods: a mod bot's own pictures, piece by piece (docs/MODS.md "Art"; design
// docs/superpowers/specs/2026-12-18-bot-de-mod-arte-medachange-design.md).
//
// bots/<key>/art/<part>_<n>.png is piece n (0, 1, 2...) of the part's list of the base bot (g*PartSpriteNodes): the
// same size as that piece's mold, every colour one of the bot's 16 (its palette, else the base's head colours) or
// transparent. Read when the mod is, kept as 4bpp tiles; the sprite engine asks port_mods_art (port_mods_apply.c)
// for them while it loads a part of a mod bot, in place of the mold's.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port_os.h"
#include "port_game.h"
#include "port_mods.h"
#include "port_png.h"
#include "third_party/cJSON.h"

static const char *const kParts[4] = {"head", "right_arm", "left_arm", "legs"};

static const struct SpriteTileRef *part_list(int k, int bot) {
    switch (k) {
    case 0:
        return gHeadPartSpriteNodes[bot];
    case 1:
        return gRightArmPartSpriteNodes[bot];
    case 2:
        return gLeftArmPartSpriteNodes[bot];
    default:
        return gLegPartSpriteNodes[bot];
    }
}

static const struct SpriteNodeDesc *mold(const struct SpriteTileRef *e) {
#if EXP_NAVI_SPRITES
    if (e->navi)
        return ((const struct SpriteNodeDesc *PTR32 const *)gNaviSpriteNodeDescs)[e->node];
#endif
    return ((const struct SpriteNodeDesc *PTR32 const *)gMedabotSpriteNodeDescs)[e->node];
}

// The piece's size on screen (the engine's "width" is the height: sprite_engine.c, set_oam_sprite_shape_size)
static void piece_size(const struct SpriteNodeDesc *d, int *w, int *h) {
    *h = d->wDiv > 1 ? d->width / d->wDiv : d->width;
    *w = d->hDiv > 1 ? d->height / d->hDiv : d->height;
}

// The colours of a part list: its first piece's palette (the form's own colours), NULL none
static const uint16_t *list_palette(const struct SpriteTileRef *list) {
    int i;
    for (i = 0; list[i].node; i++) {
        const struct SpriteNodeDesc *d = mold(&list[i]);
        if (d && d->frames[list[i].frame * 2 + 1] && d->frames[list[i].frame * 2 + 1] != d->frames[list[i].frame * 2])
            return (const uint16_t *)d->frames[list[i].frame * 2 + 1];
    }
    return NULL;
}

// The 16 colours the art is drawn in: the bot's own, else its base's head (the first piece's palette)
static const uint16_t *art_palette(const struct PortModBot *b) {
    const struct SpriteTileRef *e;
    const struct SpriteNodeDesc *d;
    if (b->has_palette)
        return b->palette;
    e = part_list(0, b->base);
    if (!e->node)
        return NULL;
    d = mold(e);
    return (const uint16_t *)d->frames[e->frame * 2 + 1];
}

static int colour_index(const uint8_t *px, const uint16_t *pal) {
    int i;
    uint16_t c;
    if (px[3] < 128)
        return 0;
    c = (uint16_t)((px[0] >> 3) | (px[1] >> 3) << 5 | (px[2] >> 3) << 10);
    for (i = 1; i < 16; i++)
        if ((pal[i] & 0x7FFF) == c)
            return i;
    return -1;
}

int port_mod_art_read(const char *mod_dir, struct PortModBot *b, char *err, int errlen) {
    char dir[1100], path[1400];
    PortDir *d;
    struct PortDirent *e;
    const uint16_t *pal = NULL;
    snprintf(dir, sizeof(dir), "%s/bots/%s/art", mod_dir, b->key);
    if (!(d = port_opendir(dir)))
        return 0; // no art: the base's pictures
    while ((e = port_readdir(d))) {
        const struct SpriteTileRef *list, *piece;
        const struct SpriteNodeDesc *desc;
        const uint16_t *use_pal;
        struct PortPng im;
        char perr[160], name[64];
        int k, n, count, w, h, x, y, len, form = 0;
        uint8_t *tiles, **store;
        uint16_t *store_size;
        if (e->d_name[0] == '.')
            continue;
        snprintf(name, sizeof(name), "%s", e->d_name);
        len = (int)strlen(name);
        if (len < 5 || strcmp(name + len - 4, ".png")) {
            snprintf(err, errlen, "bots/%s/art/%s: not a .png", b->key, name);
            port_closedir(d);
            return -1;
        }
        form = !strncmp(name, "form_", 5); // form_<part>_<n>.png: a piece of the Medachange form
        for (k = 0; k < 4; k++) {
            const char *nm = name + (form ? 5 : 0);
            int pl = (int)strlen(kParts[k]);
            char *end;
            if (!strncmp(nm, kParts[k], pl) && nm[pl] == '_' && nm[pl + 1] >= '0' && nm[pl + 1] <= '9') {
                n = (int)strtol(nm + pl + 1, &end, 10);
                if (!strcmp(end, ".png"))
                    break;
            }
        }
        if (k == 4) {
            snprintf(err, errlen, "bots/%s/art/%s: the name is <part>_<n>.png or form_<part>_<n>.png (head, right_arm, "
                     "left_arm, legs)", b->key, name);
            port_closedir(d);
            return -1;
        }
        if (form && !b->form) {
            snprintf(err, errlen, "bots/%s/art/%s: a picture of the form, but the bot has no medachange", b->key, name);
            port_closedir(d);
            return -1;
        }
        list = part_list(k, form ? MEDACHANGE_FORM_ID(b->form) : b->base);
        if (form && !list[0].node) {
            snprintf(err, errlen, "bots/%s/art/%s: form %d's picture is the Navi pack's, and it is off", b->key, name, b->form);
            port_closedir(d);
            return -1;
        }
        for (count = 0; list[count].node; count++)
            ;
        if (n >= count) {
            snprintf(err, errlen, "bots/%s/art/%s: the %s's %s has %d piece%s (0-%d)", b->key, name, form ? "form" : "base", kParts[k], count,
                     count == 1 ? "" : "s", count - 1);
            port_closedir(d);
            return -1;
        }
        piece = &list[n];
        desc = mold(piece);
        piece_size(desc, &w, &h);
        if (desc->bpp) {
            snprintf(err, errlen, "bots/%s/art/%s: that piece is 256 colours; only 16-colour pieces take art", b->key, name);
            port_closedir(d);
            return -1;
        }
        if (form) // the form keeps its own colours: those of its part's list (or of its legs')
            use_pal = list_palette(list) ? list_palette(list) : list_palette(part_list(3, MEDACHANGE_FORM_ID(b->form)));
        else if (!pal && !(pal = art_palette(b))) {
            snprintf(err, errlen, "bots/%s.json: give the bot a palette to draw its own art", b->key);
            port_closedir(d);
            return -1;
        } else
            use_pal = pal;
        if (!use_pal) {
            snprintf(err, errlen, "bots/%s/art/%s: the piece has no colours to draw in", b->key, name);
            port_closedir(d);
            return -1;
        }
        snprintf(path, sizeof(path), "%s/%s", dir, name);
        if (port_png_load(path, &im, perr, sizeof(perr))) {
            snprintf(err, errlen, "bots/%s/art/%s: %s", b->key, name, perr);
            port_closedir(d);
            return -1;
        }
        if (im.w != w || im.h != h) {
            snprintf(err, errlen, "bots/%s/art/%s: must be %dx%d (the piece's size), is %dx%d", b->key, name, w, h, im.w, im.h);
            port_png_free(&im);
            port_closedir(d);
            return -1;
        }
        tiles = calloc(1, (size_t)(w * h / 2));
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                const uint8_t *px = im.rgba + (y * w + x) * 4;
                int v = colour_index(px, use_pal), o;
                if (v < 0) {
                    snprintf(err, errlen, "bots/%s/art/%s: pixel %d,%d (#%02X%02X%02X) is not one of the %s's 16 colours",
                             b->key, name, x, y, px[0], px[1], px[2], form ? "form" : "bot");
                    free(tiles);
                    port_png_free(&im);
                    port_closedir(d);
                    return -1;
                }
                o = ((y / 8) * (w / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2;
                tiles[o] |= (uint8_t)((x & 1) ? v << 4 : v);
            }
        port_png_free(&im);
        store = form ? b->form_art : b->art;
        store_size = form ? b->form_art_size : b->art_size;
        free(store[piece->node]);
        store[piece->node] = tiles;
        store_size[piece->node] = (uint16_t)(w * h / 2);
        b->art_count++;
    }
    port_closedir(d);
    return 0;
}

// "pivots": {"<part>_<n>": [right, down]}: the piece turns around a point that far (px) from its base's pivot. The
// sprite engine moves the joint with it and holds the pieces after it, so the standing Medabot does not change.
int port_mod_pivots_read(const cJSON *v, struct PortModBot *b, char *err, int errlen) {
    const cJSON *e;
    if (!cJSON_IsObject(v)) {
        snprintf(err, errlen, "pivots must be {\"<part>_<n>\": [right, down]}");
        return -1;
    }
    cJSON_ArrayForEach(e, v) {
        const struct SpriteTileRef *list;
        int k, i, n = 0, count, at[2];
        char *end = NULL;
        for (k = 0; k < 4; k++) {
            int pl = (int)strlen(kParts[k]);
            if (!strncmp(e->string, kParts[k], pl) && e->string[pl] == '_' && e->string[pl + 1] >= '0' &&
                e->string[pl + 1] <= '9') {
                n = (int)strtol(e->string + pl + 1, &end, 10);
                if (!*end)
                    break;
            }
        }
        if (k == 4) {
            snprintf(err, errlen, "pivots.%.40s: the name is <part>_<n> (head, right_arm, left_arm, legs)", e->string);
            return -1;
        }
        list = part_list(k, b->base);
        for (count = 0; list[count].node; count++)
            ;
        if (n >= count) {
            snprintf(err, errlen, "pivots.%s: the base's %s has %d piece%s (0-%d)", e->string, kParts[k], count,
                     count == 1 ? "" : "s", count - 1);
            return -1;
        }
        for (i = 0; i < 2; i++) {
            const cJSON *c = cJSON_IsArray(e) && cJSON_GetArraySize(e) == 2 ? cJSON_GetArrayItem(e, i) : NULL;
            if (!cJSON_IsNumber(c) || c->valuedouble < -32 || c->valuedouble > 32 || c->valuedouble != c->valueint) {
                snprintf(err, errlen, "pivots.%s must be [right, down], whole pixels from -32 to 32", e->string);
                return -1;
            }
            at[i] = c->valueint;
        }
        b->pivot[list[n].node][0] = (int8_t)at[0];
        b->pivot[list[n].node][1] = (int8_t)at[1];
    }
    return 0;
}
