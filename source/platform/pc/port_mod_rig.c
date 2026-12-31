// Mods: a bot with a skeleton of its own ("rig" in bots/<key>.json, docs/MODS.md).
//
// Its pictures (bots/<key>/art/<part>_<n>.png, and <part>_<n>_side2.png for the right side) have any size and any
// colours; "rig" says where each piece turns and where it hangs. The base still gives the moves (its nodes). The
// sprite engine leaves a mark in OBJ VRAM in the piece's place (port_rig_load) and the renderer draws the picture
// from here when it meets the mark (port_rig_tile), so neither the tiles nor the 16 colours of a part are a limit.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port_os.h"
#include "port_game.h"
#include "port_mods.h"
#include "port_png.h"
#include "third_party/cJSON.h"

#define MAX_RIGS 255
#define MAX_SIDE 128 // px of a picture

struct RigNode {
    struct PortPiece *pic[2]; // as drawn on the left side; on the right side (as seen there), NULL: the first, mirrored
    int16_t pivot[2][2];      // the pixel of each it turns around: right, down
    int16_t joint[2][2];      // right, down from the parent's pivot; of the right side as seen there
    int16_t depth[2];         // added to the parent's (lower: nearer)
    uint8_t has_pivot[2], has_joint[2], has_depth[2];
};

struct PortModRig {
    int id;
    struct RigNode n[64];
    uint16_t pal[4][16]; // each part's commonest colours: its palette bank, which the game fades
};

static struct PortModRig *sRigs[MAX_RIGS];
static const char *const kParts[4] = {"head", "right_arm", "left_arm", "legs"};
static const char kMark[8] = {'M', '2', 'R', 'C', 'R', 'I', 'G', '\x7F'};

static const struct SpriteTileRef *part_list(int k, int bot) {
    return k == 0   ? gHeadPartSpriteNodes[bot]
           : k == 1 ? gRightArmPartSpriteNodes[bot]
           : k == 2 ? gLeftArmPartSpriteNodes[bot]
                    : gLegPartSpriteNodes[bot];
}

// "<part>_<n>" and what follows it: the skeleton node, -1 (err says why)
static int piece_node(const char *name, int base, const char **rest, int *part, char *err, int errlen) {
    int k, n, count;
    char *end;
    for (k = 0; k < 4; k++) {
        size_t l = strlen(kParts[k]);
        const struct SpriteTileRef *list;
        if (strncmp(name, kParts[k], l) || name[l] != '_' || name[l + 1] < '0' || name[l + 1] > '9')
            continue;
        n = (int)strtol(name + l + 1, &end, 10);
        list = part_list(k, base);
        for (count = 0; list[count].node; count++)
            ;
        if (n >= count) {
            snprintf(err, errlen, "the base's %s has %d piece%s (0-%d)", kParts[k], count, count == 1 ? "" : "s",
                     count - 1);
            return -1;
        }
        *rest = end;
        *part = k;
        return list[n].node;
    }
    snprintf(err, errlen, "the name is <part>_<n> (head, right_arm, left_arm, legs)");
    return -1;
}

static int read_pair(const cJSON *v, int16_t *at) {
    int i;
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != 2)
        return -1;
    for (i = 0; i < 2; i++) {
        const cJSON *c = cJSON_GetArrayItem(v, i);
        if (!cJSON_IsNumber(c) || c->valuedouble != c->valueint || c->valueint < -MAX_SIDE || c->valueint > MAX_SIDE)
            return -1;
        at[i] = (int16_t)c->valueint;
    }
    return 0;
}

// {"pivot", "joint", "depth", "side2": {"pivot", "joint", "depth"}} of a piece
static int read_piece(const cJSON *j, struct RigNode *n, int side, const char *what, char *err, int errlen) {
    const cJSON *f;
    if (!cJSON_IsObject(j)) {
        snprintf(err, errlen, "%s must be an object", what);
        return -1;
    }
    cJSON_ArrayForEach(f, j) {
        if (!strcmp(f->string, "pivot")) {
            if (read_pair(f, n->pivot[side]))
                goto pair;
            n->has_pivot[side] = 1;
        } else if (!strcmp(f->string, "joint")) {
            if (read_pair(f, n->joint[side]))
                goto pair;
            n->has_joint[side] = 1;
        } else if (!strcmp(f->string, "depth")) {
            if (!cJSON_IsNumber(f) || f->valuedouble != f->valueint || f->valueint < -40 || f->valueint > 40) {
                snprintf(err, errlen, "%s.depth must be a whole number from -40 to 40", what);
                return -1;
            }
            n->depth[side] = (int16_t)f->valueint;
            n->has_depth[side] = 1;
        } else if (!strcmp(f->string, "side2") && !side) {
            char w2[80];
            snprintf(w2, sizeof(w2), "%.60s.side2", what);
            if (read_piece(f, n, 1, w2, err, errlen))
                return -1;
        } else {
            snprintf(err, errlen, "%s.%.30s: a piece has pivot, joint, depth and side2 (pivot, joint, depth)", what, f->string);
            return -1;
        }
        continue;
    pair:
        snprintf(err, errlen, "%s.%s must be [right, down], whole pixels from -%d to %d", what, f->string, MAX_SIDE,
                 MAX_SIDE);
        return -1;
    }
    return 0;
}

// The picture as 15-bit colours, its sides made even (the engine turns a picture around its half)
static struct PortPiece *read_picture(const char *path, char *err, int errlen) {
    struct PortPng im;
    struct PortPiece *p;
    int x, y, w, h;
    if (port_png_load(path, &im, err, errlen))
        return NULL;
    if (im.w > MAX_SIDE || im.h > MAX_SIDE) {
        snprintf(err, errlen, "at most %dx%d, is %dx%d", MAX_SIDE, MAX_SIDE, im.w, im.h);
        port_png_free(&im);
        return NULL;
    }
    w = (im.w + 1) & ~1;
    h = (im.h + 1) & ~1;
    p = calloc(1, sizeof(*p) + (size_t)(w * h) * 2);
    p->w = (uint16_t)w;
    p->h = (uint16_t)h;
    for (y = 0; y < im.h; y++)
        for (x = 0; x < im.w; x++) {
            const uint8_t *px = im.rgba + (y * im.w + x) * 4;
            if (px[3] >= 128)
                p->px[y * w + x] = (uint16_t)(0x8000 | px[0] >> 3 | (px[1] >> 3) << 5 | (px[2] >> 3) << 10);
        }
    port_png_free(&im);
    return p;
}

static void count_colours(const struct PortPiece *p, uint32_t *count) {
    int i;
    for (i = 0; p && i < p->w * p->h; i++)
        if (p->px[i])
            count[p->px[i] & 0x7FFF]++;
}

void port_mod_rig_free(struct PortModBot *b) {
    int k;
    if (!b->rig)
        return;
    for (k = 0; k < 64; k++)
        free(b->rig->n[k].pic[0]), free(b->rig->n[k].pic[1]);
    sRigs[b->rig->id] = NULL;
    free(b->rig);
    b->rig = NULL;
}

int port_mod_rig_read(const char *mod_dir, const cJSON *j, struct PortModBot *b, char *err, int errlen) {
    static uint32_t count[4][0x8000];
    char dir[1100], path[1400], why[160];
    const char *rest;
    const cJSON *e;
    struct PortDirent *f;
    struct PortModRig *r;
    PortDir *d;
    int id, k, i, node, part, pictures = 0;
    if (!cJSON_IsObject(j)) {
        snprintf(err, errlen, "bots/%s.json: rig must be an object {\"<part>_<n>\": {...}}", b->key);
        return -1;
    }
    for (id = 0; id < MAX_RIGS && sRigs[id]; id++)
        ;
    if (id == MAX_RIGS) {
        snprintf(err, errlen, "bots/%s.json: rig: at most %d bots have one", b->key, MAX_RIGS);
        return -1;
    }
    r = b->rig = sRigs[id] = calloc(1, sizeof(*r));
    r->id = id;
    cJSON_ArrayForEach(e, j) {
        char what[80];
        snprintf(what, sizeof(what), "rig.%.40s", e->string);
        node = piece_node(e->string, b->base, &rest, &part, why, sizeof(why));
        if (node >= 0 && *rest)
            node = -1, snprintf(why, sizeof(why), "the name is <part>_<n> (head, right_arm, left_arm, legs)");
        if (node < 0) {
            snprintf(err, errlen, "bots/%s.json: %s: %s", b->key, what, why);
            return -1;
        }
        if (read_piece(e, &r->n[node], 0, what, why, sizeof(why))) {
            snprintf(err, errlen, "bots/%s.json: %s", b->key, why);
            return -1;
        }
    }
    snprintf(dir, sizeof(dir), "%s/bots/%s/art", mod_dir, b->key);
    if (!(d = port_opendir(dir))) {
        snprintf(err, errlen, "bots/%s.json: a bot with a rig needs its pictures (bots/%s/art)", b->key, b->key);
        return -1;
    }
    memset(count, 0, sizeof(count));
    while ((f = port_readdir(d))) {
        int side = 0;
        struct PortPiece *p = NULL;
        if (f->d_name[0] == '.')
            continue;
        node = piece_node(f->d_name, b->base, &rest, &part, why, sizeof(why));
        if (node >= 0 && !strcmp(rest, "_side2.png"))
            side = 1;
        else if (node >= 0 && strcmp(rest, ".png"))
            node = -1, snprintf(why, sizeof(why), "the name is <part>_<n>.png or <part>_<n>_side2.png");
        if (node >= 0) {
            snprintf(path, sizeof(path), "%s/%s", dir, f->d_name);
            p = read_picture(path, why, sizeof(why));
        }
        if (!p) {
            snprintf(err, errlen, "bots/%s/art/%.60s: %s", b->key, f->d_name, why);
            port_closedir(d);
            return -1;
        }
        r->n[node].pic[side] = p;
        p->bank = r->pal[part];
        count_colours(p, count[part]);
        pictures++;
    }
    port_closedir(d);
    if (!pictures) {
        snprintf(err, errlen, "bots/%s.json: a bot with a rig needs its pictures (bots/%s/art)", b->key, b->key);
        return -1;
    }
    for (k = 0; k < 4; k++) // the part's bank: its commonest colours
        for (i = 1; i < 16; i++) {
            int c, best = 0;
            for (c = 1; c < 0x8000; c++)
                if (count[k][c] > count[k][best])
                    best = c;
            if (!count[k][best])
                break;
            r->pal[k][i] = (uint16_t)best;
            count[k][best] = 0;
        }
    return 0;
}

const uint16_t *port_rig_palette(const struct PortModRig *r, uint32_t node) {
    return r->pal[node <= 13 ? 0 : node >= 17 && node <= 19 ? 1 : node <= 16 ? 2 : 3];
}

static const struct RigNode *ref_node(uint32_t ref, int *side) {
    const struct PortModRig *r = ref & 0x8000 ? sRigs[(ref >> 7) & 0xFF] : NULL;
    *side = ref & 1;
    return r ? &r->n[(ref >> 1) & 63] : NULL;
}

uint32_t port_rig_load(const struct PortModRig *r, uint32_t node, uint32_t side2, uint32_t tile) {
    uint32_t ref = 0x8000 | (uint32_t)r->id << 7 | (node & 63) << 1 | (side2 && r->n[node & 63].pic[1]);
    uint8_t *at = (uint8_t *)OBJ_VRAM0 + (tile & 0x3FF) * 32;
    memset(at, 0, 32);
    memcpy(at, kMark, 8);
    memcpy(at + 8, &ref, 4);
    return ref;
}

const struct PortPiece *port_rig_tile(uint32_t tile) {
    const uint8_t *at = (const uint8_t *)OBJ_VRAM0 + (tile & 0x3FF) * 32;
    const struct RigNode *n;
    uint32_t ref;
    int side;
    if (memcmp(at, kMark, 8))
        return NULL;
    memcpy(&ref, at + 8, 4);
    n = ref_node(ref, &side);
    return n ? n->pic[side] : NULL;
}

int port_rig_piece(uint32_t ref, uint32_t from, uint32_t flip, struct PortRigDraw *o) {
    int side;
    const struct RigNode *n = ref_node(ref, &side), *j;
    const struct PortPiece *p;
    if (!n)
        return 0;
    p = n->pic[side];
    j = &sRigs[(ref >> 7) & 0xFF]->n[from & 63]; // whose joint: the piece's, or the other arm's on the right side
    if (flip && n->has_joint[1]) // (the engine mirrors it)
        o->joint_right = (int16_t)-n->joint[1][0], o->joint_down = n->joint[1][1];
    else if (j->has_joint[0])
        o->joint_right = j->joint[0][0], o->joint_down = j->joint[0][1];
    if (flip && n->has_depth[1])
        o->depth = n->depth[1];
    else if (j->has_depth[0])
        o->depth = j->depth[0];
    o->w = p ? p->w : 0;
    o->h = p ? p->h : 0;
    o->unflip = side;
    if (n->has_pivot[side])
        o->pivot_right = n->pivot[side][0], o->pivot_down = n->pivot[side][1];
    else if (side && n->has_pivot[0]) // the first picture's, mirrored
        o->pivot_right = (int16_t)(o->w - n->pivot[0][0]), o->pivot_down = n->pivot[0][1];
    return 1;
}

// ---- the pieces stay together
// The game's poses also push the pieces aside, the shoulders the most (up to 25 px), for the wide shoulders of its own
// bots; the pictures of a rig and of the Navi's bots would leave the body. As in Navi, their head and arms only turn: each
// stays in its place on the piece it hangs from (a shoulder: on the body, as it is turned). The legs keep the poses, which
// bend them to the ground, but never go further from the picture they hang from than they are standing: neither their
// turning point (hold) nor, once turned, their picture (touch).
struct Drawn {
    int drawn;
    const struct PortPiece *pic; // NULL: only its place is known
    double x, y, m[4];           // where the next pieces hang from on the screen, and the screen to picture matrix
    int pivot_right, pivot_down, joint_right, joint_down, mirrored;
};
static struct Drawn sDrawn[64];
static uint32_t sBody; // the node of the bot's body, 0: not one of these
static union {
    struct PortPiece p;
    uint16_t room[4 + sizeof(void *) + 64 * 64];
} sTiles[64]; // the picture of a piece of the game, from its tiles

// ref: a rig's piece, or the first tile of a piece of the game (o->w, o->h: its size, 0: the picture is not needed)
static const struct PortPiece *picture_of(uint32_t node, uint32_t ref, const struct PortRigDraw *o) {
    const uint8_t *at = (const uint8_t *)OBJ_VRAM0 + (ref & 0x3FF) * 32;
    struct PortPiece *p = &sTiles[node & 63].p;
    int side, r, c;
    if (ref & 0x8000) {
        const struct RigNode *n = ref_node(ref, &side);
        return n ? n->pic[side] : NULL;
    }
    if (o->w <= 0 || o->h <= 0 || o->w > 64 || o->h > 64 || (ref & 0x3FF) * 32 + o->w * o->h / 2 > 0x8000)
        return NULL;
    p->w = (uint16_t)o->w;
    p->h = (uint16_t)o->h;
    for (r = 0; r < o->h; r++)
        for (c = 0; c < o->w; c++)
            p->px[r * o->w + c] =
                at[(r / 8 * (o->w / 8) + c / 8) * 32 + r % 8 * 4 + c % 8 / 2] >> (c % 2 * 4) & 15;
    return p;
}

void port_rig_begin(void) {
    memset(sDrawn, 0, sizeof(sDrawn));
    sBody = 0;
}

void port_rig_drawn(uint32_t node, uint32_t parent, uint32_t ref, const struct PortRigDraw *o, int mirrored, int32_t x,
                    int32_t y, const int16_t m[4]) {
    struct Drawn *d = &sDrawn[node & 63];
    int i;
    d->drawn = 1;
    d->pic = picture_of(node, ref, o);
    d->x = x / 256.0;
    d->y = y / 256.0;
    for (i = 0; i < 4; i++)
        d->m[i] = m[i] / 256.0;
    d->pivot_right = o->pivot_right;
    d->pivot_down = o->pivot_down;
    d->joint_right = o->joint_right;
    d->joint_down = o->joint_down;
    d->mirrored = mirrored;
    if (parent == 3)
        sBody = node;
}

// from a point of the screen to the picture's nearest pixel, px
static double away(const struct Drawn *d, double x, double y) {
    double u = d->m[0] * (x - d->x) + d->m[1] * (y - d->y) + d->pivot_right;
    double v = d->m[2] * (x - d->x) + d->m[3] * (y - d->y) + d->pivot_down;
    double best = 1e9;
    int r, c;
    for (r = 0; r < d->pic->h; r++)
        for (c = 0; c < d->pic->w; c++)
            if (d->pic->px[r * d->pic->w + c]) {
                double q = (c - u) * (c - u) + (r - v) * (r - v);
                if (q < best)
                    best = q;
            }
    return sqrt(best);
}

void port_rig_hold(uint32_t node, uint32_t parent, int leg, const struct PortRigDraw *o, int flip, int32_t *x,
                   int32_t *y) {
    const struct Drawn *d;
    double right = o->joint_right, down = o->joint_down, px = *x / 256.0, py = *y / 256.0, qx, qy, most;
    int i;
    if (parent == 4 || parent == 5) { // a shoulder: it and the body hang from the same place
        d = &sDrawn[sBody];
        right -= d->joint_right;
        down -= d->joint_down;
    } else if (parent > 6) {
        d = &sDrawn[parent & 63];
    } else {
        return;
    }
    if (!d->drawn || node == parent)
        return;
    if (flip != d->mirrored) // in the picture as it is drawn
        right = -right;
    qx = d->x + d->m[0] * right + d->m[2] * down; // its place, on the piece as it is turned now
    qy = d->y + d->m[1] * right + d->m[3] * down;
    if (!leg) { // the head and the arms
        *x = (int32_t)floor(qx * 256 + 0.5);
        *y = (int32_t)floor(qy * 256 + 0.5);
        return;
    }
    if (!d->pic || !d->pic->w)
        return;
    most = away(d, qx, qy);
    if (most < 1)
        most = 1;
    if (away(d, px, py) <= most + 0.01)
        return;
    {
        double in = 1, out = 0; // how much of the way back: in reaches it, out does not
        for (i = 0; i < 6; i++) {
            double t = (in + out) / 2;
            if (away(d, px + (qx - px) * t, py + (qy - py) * t) <= most + 0.01)
                in = t;
            else
                out = t;
        }
        *x = (int32_t)((px + (qx - px) * in) * 256);
        *y = (int32_t)((py + (qy - py) * in) * 256);
    }
}

// The pixels of a picture's outline: at most max of them, as (right, down) from its turning point
static int outline(const struct PortPiece *p, int pivot_right, int pivot_down, int16_t (*at)[2], int max) {
    int r, c, n = 0;
#define INK(r, c) ((r) >= 0 && (c) >= 0 && (r) < p->h && (c) < p->w && p->px[(r) * p->w + (c)])
    for (r = 0; r < p->h; r++)
        for (c = 0; c < p->w; c++)
            if (n < max && INK(r, c) && !(INK(r - 1, c) && INK(r + 1, c) && INK(r, c - 1) && INK(r, c + 1))) {
                at[n][0] = (int16_t)(c - pivot_right);
                at[n++][1] = (int16_t)(r - pivot_down);
            }
#undef INK
    return n;
}

// The shortest way, px on the screen, from a piece (its outline a, turned by m, at x, y) to the parent's (b, d)
static double shortest(int16_t (*a)[2], int na, const double m[4], double x, double y, int16_t (*b)[2], int nb,
                       const struct Drawn *d, double *right, double *down) {
    static double at[2048][2];
    double best = 1e9;
    int i, j;
    for (j = 0; j < nb; j++) {
        at[j][0] = d->x + d->m[0] * b[j][0] + d->m[2] * b[j][1];
        at[j][1] = d->y + d->m[1] * b[j][0] + d->m[3] * b[j][1];
    }
    for (i = 0; i < na; i++) {
        double u = x + m[0] * a[i][0] + m[2] * a[i][1], v = y + m[1] * a[i][0] + m[3] * a[i][1];
        for (j = 0; j < nb; j++) {
            double q = (at[j][0] - u) * (at[j][0] - u) + (at[j][1] - v) * (at[j][1] - v);
            if (q < best)
                best = q, *right = at[j][0] - u, *down = at[j][1] - v;
        }
    }
    return sqrt(best);
}

void port_rig_touch(uint32_t node, uint32_t parent, uint32_t ref, const struct PortRigDraw *o, int flip, int mirrored,
                    const int16_t turn[4], int32_t *x, int32_t *y) {
    static int16_t a[2048][2], b[2048][2];
    const struct Drawn *d = &sDrawn[parent & 63];
    const struct PortPiece *pic;
    double m[4], still[4], right = 0, down = 0, joint = o->joint_right, most, gap;
    int i, na, nb;
    if (parent <= 6 || node == parent || !d->drawn || !d->pic || !d->pic->w)
        return;
    pic = picture_of(node, ref, o);
    if (!pic || !pic->w)
        return;
    na = outline(pic, o->pivot_right, o->pivot_down, a, 2048);
    nb = outline(d->pic, d->pivot_right, d->pivot_down, b, 2048);
    if (!na || !nb)
        return;
    for (i = 0; i < 4; i++)
        m[i] = turn[i] / 256.0, still[i] = d->m[i];
    if (flip != d->mirrored)
        joint = -joint;
    if (mirrored != d->mirrored) // its own picture for the other side: not mirrored as the parent's
        still[0] = -still[0], still[1] = -still[1];
    // standing: turned as the parent is, in its place on it
    most = shortest(a, na, still, d->x + d->m[0] * joint + d->m[2] * o->joint_down,
                    d->y + d->m[1] * joint + d->m[3] * o->joint_down, b, nb, d, &right, &down);
    if (most < 1.5)
        most = 1.5;
    gap = shortest(a, na, m, *x / 256.0, *y / 256.0, b, nb, d, &right, &down);
    if (gap > most) {
        *x += (int32_t)(right * (1 - most / gap) * 256);
        *y += (int32_t)(down * (1 - most / gap) * 256);
    }
}

// A picture's colour while the game fades or flashes its part's bank: the same change on it.
// (A Robattle loads the banks by itself: gPaletteBackup does not hold them, the part's own colours do.)
uint16_t port_rig_colour(const struct PortPiece *p, uint16_t c, int bank) {
    const uint16_t *live = (const uint16_t *)OBJ_PLTT + bank * 16, *src = p->bank;
    int i, best = 0, s, out = 0;
    long near = 1L << 30;
    c &= 0x7FFF;
    for (i = 1; i < 16; i++)
        if (src[i] && ((live[i] ^ src[i]) & 0x7FFF))
            break;
    if (i == 16)
        return c;
    if (port_mods_blend_from(bank, src, &c))
        return c;
    for (i = 1; i < 16; i++) {
        long d = 0;
        if (!src[i])
            continue;
        for (s = 0; s < 15; s += 5) {
            int v = ((src[i] >> s) & 31) - ((c >> s) & 31);
            d += v * v;
        }
        if (d < near)
            near = d, best = i;
    }
    for (s = 0; s < 15; s += 5) {
        int v = ((c >> s) & 31) + ((live[best] >> s) & 31) - ((src[best] >> s) & 31);
        out |= (v < 0 ? 0 : v > 31 ? 31 : v) << s;
    }
    return (uint16_t)out;
}
