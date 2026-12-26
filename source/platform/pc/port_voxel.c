// The field in 3D (port_voxel.h): each frame the map's layers are read whole from VRAM and stood up in front of a
// tilted camera, the GBA game running as ever underneath. Triangles through SDL_RenderGeometry (the renderer the HD
// text draws on), back to front: the floor first, then the shadows on it, then every standing piece by its front.
//
// Shapes come from the map itself (no table, so a mod's maps work the same): the art on BG2 / BG1 stands where the
// game's collision map blocks the way, as cards and boxes (see "the standing art"); the art on free ground lies on
// the floor. The camera looks down at 45 degrees, so a standing piece keeps the art's proportions.
#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "port_voxel.h"

#define PITCH_DEG 45.0f
#define CAM_DIST 420.0f // map pixels from the camera to the screen's middle on the floor
#define ZOOM 1.15f      // the screen's middle: a map pixel this many GBA pixels across
#define FLOOR_CELL 16

static uint32_t sPass[3][PORT_WIDE_W * GBA_H]; // PORT_PASS_ACTORS..PORT_PASS_UI
static int sFrameOn;

uint32_t *port_voxel_frame(int pass) {
    return sPass[pass - PORT_PASS_ACTORS];
}

void port_voxel_set_frame(int on) {
    sFrameOn = on;
}

int port_voxel_frame_on(void) {
    return sFrameOn;
}

// ---------------------------------------------------------------- the map's pictures
static int sMapW, sMapH, sAtlasW, sAtlasH;
static uint32_t *sFloor, *sAtlas, *sTop, *sBg3Buf; // sAtlas: the standing art (BG2, BG1 over it), the map's size
// sObj: every standing object's own pixels, packed in rows (a piece of one object never shows another's), and the
// actors' frame in its last GBA_H rows. sObjW x sObjH.
static uint32_t *sObj;
static int sObjW, sObjH, sObjDirty;
static SDL_Texture *sTexFloor, *sTexObj, *sTexShadow, *sTexUi;
static int sTexObjW, sTexObjH;
static SDL_Renderer *sTexOwner;

static SDL_Texture *make_tex(SDL_Renderer *r, int w, int h, SDL_BlendMode blend) {
    SDL_Texture *t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (t) {
        SDL_SetTextureBlendMode(t, blend);
        SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
    }
    return t;
}

static int ensure(SDL_Renderer *r, int mw, int mh) {
    if (sTexOwner != r || mw != sMapW || mh != sMapH || !sTexFloor) {
        if (sTexFloor)
            SDL_DestroyTexture(sTexFloor);
        free(sFloor), free(sAtlas), free(sTop), free(sBg3Buf);
        sMapW = mw, sMapH = mh;
        sAtlasW = mw, sAtlasH = mh;
        sFloor = malloc((size_t)mw * mh * 4);
        sTop = malloc((size_t)mw * mh * 4);
        sBg3Buf = malloc((size_t)mw * mh * 4);
        sAtlas = calloc((size_t)sAtlasW * sAtlasH, 4);
        sTexFloor = make_tex(r, mw, mh, SDL_BLENDMODE_NONE);
        sObjDirty = 1;
        if (sTexOwner != r) {
            if (sTexShadow)
                SDL_DestroyTexture(sTexShadow);
            if (sTexUi)
                SDL_DestroyTexture(sTexUi);
            sTexShadow = make_tex(r, PORT_WIDE_W, GBA_H, SDL_BLENDMODE_BLEND);
            sTexUi = make_tex(r, PORT_WIDE_W, GBA_H, SDL_BLENDMODE_BLEND);
        }
        sTexOwner = r;
    }
    return sFloor && sTop && sBg3Buf && sAtlas && sTexFloor && sTexShadow && sTexUi;
}

// the layers' state: VRAM (the maps and tiles), the palette, port_ppu_bg_stamp; 0 if unchanged since the last call
static int layers_changed(void) {
    static uint32_t last;
    static int lastW, lastH;
    const uint64_t *v = (const uint64_t *)(uintptr_t)0x06000000, *pal = (const uint64_t *)(uintptr_t)0x05000000;
    uint64_t h = 1469598103934665603ull;
    uint32_t s;
    int i;
    for (i = 0; i < 0x10000 / 8; i++)
        h = (h ^ v[i]) * 1099511628211ull;
    for (i = 0; i < 0x200 / 8; i++)
        h = (h ^ pal[i]) * 1099511628211ull;
    { // and the collision map (a door that opens)
        int tw, th, k;
        int ox, oy;
        const uint8_t *col = port_voxel_collision(&tw, &th, &ox, &oy);
        for (k = 0; k < tw * th; k++)
            h = (h ^ col[k]) * 1099511628211ull;
    }
    s = (uint32_t)(h ^ (h >> 32)) ^ port_ppu_bg_stamp();
    if (s == last && lastW == sMapW && lastH == sMapH && !sObjDirty)
        return 0;
    last = s, lastW = sMapW, lastH = sMapH;
    return 1;
}

static void read_layers(void) {
    uint32_t bd = 0xFF000000u | (*(const uint16_t *)(uintptr_t)0x05000000 & 0x7FFF);
    int i, y, n = sMapW * sMapH;
    uint16_t c = (uint16_t)bd;
    uint32_t r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    bd = 0xFF000000u | ((r << 3 | r >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
    port_ppu_bg_area(3, sMapW, sMapH, sFloor);
    memcpy(sBg3Buf, sFloor, (size_t)n * 4); // as read: a wall drawn on the floor layer stands with its wall
    for (i = 0; i < n; i++) // the floor is solid: the backdrop where the ground layer is clear
        if (!sFloor[i])
            sFloor[i] = bd;
    port_ppu_bg_area(2, sMapW, sMapH, sTop);
    for (y = 0; y < sMapH; y++)
        memcpy(sAtlas + y * sAtlasW, sTop + y * sMapW, sMapW * 4);
    port_ppu_bg_area(1, sMapW, sMapH, sTop);
    for (y = 0; y < sMapH; y++) {
        uint32_t *d = sAtlas + y * sAtlasW, *s = sTop + y * sMapW;
        int x;
        for (x = 0; x < sMapW; x++)
            if (s[x])
                d[x] = s[x];
    }
}

// ---------------------------------------------------------------- the camera
static float sCx, sCy, sF, sTx, sTz, sSin, sCos;

// map point (x, height up, z = map y) to the screen; 0 behind the camera
static int project(float x, float up, float z, SDL_FPoint *out) {
    float zc = CAM_DIST - up * sSin - (z - sTz) * sCos;
    float yc = up * sCos - (z - sTz) * sSin;
    if (zc < 8.0f)
        return 0;
    out->x = sCx + sF * (x - sTx) / zc;
    out->y = sCy - sF * yc / zc;
    return 1;
}

// ---------------------------------------------------------------- the pieces, sorted back to front
struct Piece {
    float key;
    int first; // its 6 vertices in sVerts
};
static SDL_Vertex *sVerts;
static int sNVerts, sCapVerts;
static struct Piece *sPieces;
static int sNPieces, sCapPieces;
static SDL_Vertex *sSorted;
static int sCapSorted;
static float sClipX0, sClipY0, sClipX1, sClipY1;

static int grow(void **p, int *cap, int need, size_t size) {
    if (need <= *cap)
        return 1;
    int n = *cap ? *cap * 2 : 4096;
    while (n < need)
        n *= 2;
    void *q = realloc(*p, (size_t)n * size);
    if (!q)
        return 0;
    *p = q, *cap = n;
    return 1;
}

// a quad: 4 corners (map x, height, z) and their texel (u, v); clockwise from the top left. Kept if on screen.
static int quad(const float c[4][3], const float uv[4][2], float tw, float th, uint8_t shade) {
    SDL_FPoint s[4];
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    int i;
    static const int kTri[6] = {0, 1, 2, 0, 2, 3};
    for (i = 0; i < 4; i++) {
        if (!project(c[i][0], c[i][1], c[i][2], &s[i]))
            return 0;
        x0 = s[i].x < x0 ? s[i].x : x0, x1 = s[i].x > x1 ? s[i].x : x1;
        y0 = s[i].y < y0 ? s[i].y : y0, y1 = s[i].y > y1 ? s[i].y : y1;
    }
    if (x1 < sClipX0 || x0 > sClipX1 || y1 < sClipY0 || y0 > sClipY1)
        return 0;
    if (!grow((void **)&sVerts, &sCapVerts, sNVerts + 6, sizeof(SDL_Vertex)))
        return 0;
    for (i = 0; i < 6; i++) {
        SDL_Vertex *v = &sVerts[sNVerts + i];
        int k = kTri[i];
        v->position = s[k];
        v->color.r = v->color.g = v->color.b = shade;
        v->color.a = 255;
        // inside 0..1: SDL refuses the whole draw call over one texel outside (the seam's overhang at an edge)
        v->tex_coord.x = uv[k][0] <= 0.0f ? 0.0f : uv[k][0] >= tw ? 1.0f : uv[k][0] / tw;
        v->tex_coord.y = uv[k][1] <= 0.0f ? 0.0f : uv[k][1] >= th ? 1.0f : uv[k][1] / th;
    }
    sNVerts += 6;
    return 1;
}

static void piece(float key, const float c[4][3], const float uv[4][2], uint8_t shade) {
    int at = sNVerts;
    if (!quad(c, uv, (float)sObjW, (float)sObjH, shade))
        return;
    if (!grow((void **)&sPieces, &sCapPieces, sNPieces + 1, sizeof(struct Piece)))
        return;
    sPieces[sNPieces].key = key;
    sPieces[sNPieces].first = at;
    sNPieces++;
}

static int by_key(const void *a, const void *b) {
    float ka = ((const struct Piece *)a)->key, kb = ((const struct Piece *)b)->key;
    return ka < kb ? -1 : ka > kb;
}

// a card standing at map line z (its foot), from x0 to x1, h tall: texels (u0, v0)-(u1, v0 + h)
static void card(float key, float x0, float x1, float z, float h, float u0, float u1, float v0, uint8_t shade) {
    const float c[4][3] = {{x0, h, z}, {x1, h, z}, {x1, 0, z}, {x0, 0, z}};
    const float uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v0 + h}, {u0, v0 + h}};
    piece(key, c, uv, shade);
}

// ---------------------------------------------------------------- the standing art: boxes on the collision map
// The GBA's art is an oblique projection: a point at (x, height y, map line z) is drawn at (x, z - y). So a box of
// height h whose front stands at line `foot` shows its front as the h rows above the foot and its top as the rows
// above those, the top lying at height h (texel row v at line v + h): at 45 degrees the box looks as the GBA drew it,
// and from the sides it has depth.
//
// What stands is what the game blocks (its collision map, the area's own: not the people in it). Each vertical stretch
// of blocked tiles in a pixel column takes the art drawn on it, up from the stretch's bottom edge (its foot) into the
// free tiles above while the art goes on (a crown, an eave: at most OVER_MAX rows). Every stretch of one object (a
// group of blocked tiles that touch) and one kind gets the object's height, so a house, a desk, a row of trees is one
// solid, its top level, no steps between its columns:
//  - a room's back wall (a stretch from the map's top edge): a thin wall WALL_T deep, its face the rows below its
//    top; the wall's face may be drawn on the floor layer (the school's rooms), so that stands with it;
//  - a stretch from the top to the bottom edge (a room's side wall, drawn from above): it lies;
//  - a wall running back (narrow, deep: a courtyard's side wall, a counter along a room): drawn from above, it
//    stands LOW_H high, its top the band the GBA drew;
//  - anything else: its front is the art that rises above its tiles, its top the rest (a desk's side and top); a
//    tall thing at least FRONT_PART of its art (a building's facade and roof, a tree's crown and its top).
// The art on free ground (a path's edge, a flower bed) lies on the floor. A box's sides repeat its edge column.
#define OVER_MAX 64
#define MAX_RUNS 32
#define WALL_T 8          // a back wall's thickness: its top band
#define LOW_H 8           // a wall running back (narrow and deep: drawn from above) stands this high
#define NARROW_W 2        // ... narrow: this many tiles wide or less on most of its rows
#define NARROW_D 1        // ... deep: more tiles than this
#define RECT_FILL 0.8f    // a building or a tree fills its bounding box this much (terrain does not)
#define SLIVER_W 6        // a piece this many pixel columns wide or less lies (a rope over water, a cliff's edge)
#define FRONT_PART 0.5f   // the share of a tall object's art that is its front
#define TALL 64           // ... tall: more art rows than this
#define MIN_H 6           // the lowest front (a low table)
#define TERRAIN_H 12      // terrain (an object not filling its box: rock, cliffs) stands this high
#define SPILL_MAX 10      // art going on below a stretch's edge into the free tile (a door's step, a desk's foot):
                          // this many rows at most belong to its front
#define COL_WATER 3       // the collision map's value for water
#define NOTCH_W 2         // tiles: a notch this wide in a room's back wall stands with it
#define FOOT_NEAR 3       // tiles: an object's foot lines this near its main one share its height
#define EAVE_W 32         // a building folding at its eave: this many pixel columns wide at least
#define EAVE_SPAN 40      // ... this many art rows tall at least
#define EAVE_SOLID 92     // ... its art this solid (percent of its box; a tree's crown has holes)
#define EAVE_MIN 8        // ... its front this tall at least
#define EAVE_EDGE 60      // ... the eave a colour change this strong per column on average (else: no eave)
#define EDGE_PX 2         // a building's outline this many pixels past its tiles stands with it
#define SIDE_TRIM 3      // a side leaves out this many dark outline rows at most at either end
#define SIDE_SHADE 176    // a box's sides, darker than its front and top
#define SEAM 0.4f         // how far a standing piece reaches past its columns

enum { KIND_OBJECT, KIND_WALL, KIND_FLAT, KIND_LOW, KINDS };
struct Run {
    int16_t a, b; // its top row in this column and its last (the foot is b + 1)
    int16_t h;    // its height: the front is the h rows above the foot (0: it lies)
    int16_t pad;
    int32_t grp;  // its object, kind and foot line: columns with the same grp are one solid (no side between them)
};
static struct Run *sRuns;
static int *sNRun, sRunsW;
static uint8_t *sStand;   // per map pixel: 1 if it stands
static int *sWallZ, sRoom, sWallMode;
static uint8_t *sRect;     // per object: it fills its bounding box // per tile column: its back wall's depth (find_runs); the map is a room
#define sBg3 sBg3Buf // the floor layer as read (0: clear), for the walls drawn on it

static int art(int x, int y) {
    return y >= 0 && (sAtlas[y * sAtlasW + x] >> 24) != 0;
}

// the art a stretch of this kind stands with: a wall's also on the floor layer
static int art_k(int x, int y, int kind) {
    return art(x, y) || (kind == KIND_WALL && y >= 0 && (sBg3[y * sMapW + x] >> 24));
}

static int cmp_pair(const void *a, const void *b) { // (grp, h) by grp, then h
    const int *p = a, *q = b;
    return p[0] != q[0] ? (p[0] < q[0] ? -1 : 1) : p[1] - q[1];
}

// a run of solid grp in column x
static int solid_any(int x, int32_t grp) {
    int j;
    for (j = 0; j < sNRun[x]; j++)
        if (sRuns[x * MAX_RUNS + j].grp == grp)
            return 1;
    return 0;
}

// how different two art pixels are (0: the same colour)
static int px_diff(uint32_t p, uint32_t q) {
    int d = 0, s;
    for (s = 0; s < 24; s += 8) {
        int a = (int)((p >> s) & 255) - (int)((q >> s) & 255);
        d += a < 0 ? -a : a;
    }
    return d;
}

// A building (a solid object, wide and tall, its art without holes) folds at its eave: the row where the colour
// changes across its whole width (the roof ends, the wall begins). Its front is the art below that row, so the
// facade stands whole and the roof lies whole; a fold through the windows bends them. gl: per group (grp, count,
// height), sorted by grp; a building's height is replaced by its eave's.
static void eave_heights(int *gl, int ng) {
    static int *gs, capGs; // per group: x0, x1, top row, foot row
    int g, x, i;
    if (ng * 4 > capGs) {
        free(gs);
        gs = malloc((size_t)ng * 4 * sizeof(int));
        capGs = gs ? ng * 4 : 0;
    }
    if (!gs)
        return;
    for (g = 0; g < ng; g++)
        gs[g * 4] = 1 << 30, gs[g * 4 + 1] = -1, gs[g * 4 + 2] = 1 << 30, gs[g * 4 + 3] = -1;
    for (x = 0; x < sMapW; x++)
        for (i = 0; i < sNRun[x]; i++) {
            const struct Run *r = &sRuns[x * MAX_RUNS + i];
            int lo = 0, hi = ng;
            if ((r->grp >> 8) % KINDS != KIND_OBJECT || !sRect[(r->grp >> 8) / KINDS])
                continue;
            while (lo < hi) {
                int k = (lo + hi) / 2;
                if (gl[k * 3] < r->grp)
                    lo = k + 1;
                else
                    hi = k;
            }
            if (lo >= ng || gl[lo * 3] != r->grp)
                continue;
            gs[lo * 4] = x < gs[lo * 4] ? x : gs[lo * 4];
            gs[lo * 4 + 1] = x > gs[lo * 4 + 1] ? x : gs[lo * 4 + 1];
            gs[lo * 4 + 2] = r->a < gs[lo * 4 + 2] ? r->a : gs[lo * 4 + 2];
            gs[lo * 4 + 3] = r->b + 1;
        }
    for (g = 0; g < ng; g++) {
        int x0 = gs[g * 4], x1 = gs[g * 4 + 1], top = gs[g * 4 + 2], foot = gs[g * 4 + 3], span = foot - top;
        int y, best = -1;
        long full = 0, solid = 0, bestScore = 0;
        if (x1 - x0 + 1 < EAVE_W || span < EAVE_SPAN)
            continue;
        for (y = top; y < foot; y++)
            for (x = x0; x <= x1; x++)
                full++, solid += art(x, y);
        if (solid * 100 < full * EAVE_SOLID) // holes: a tree's crown, a fence
            continue;
        for (y = foot - span * 3 / 4; y <= foot - EAVE_MIN; y++) { // the front is [y, foot)
            long score = 0;
            int mid = foot - span / 2, off = y > mid ? y - mid : mid - y;
            for (x = x0; x <= x1; x++)
                if (art(x, y) && art(x, y - 1))
                    score += px_diff(sAtlas[y * sAtlasW + x], sAtlas[(y - 1) * sAtlasW + x]);
            score = score * (span - off) / span; // a tie: nearer the middle
            if (score > bestScore)
                bestScore = score, best = y;
        }
        if (best >= 0 && bestScore >= (long)(x1 - x0 + 1) * EAVE_EDGE)
            gl[g * 3 + 2] = foot - best;
    }
}

// the runs of every column, the pixels that stand; sObj: those pixels (the map's size), the actors' frame below
static void find_runs(void) {
    int w = sMapW, h = sMapH, tw, th, ox, oy, x, W = w > PORT_WIDE_W ? w : PORT_WIDE_W, H = h + 2 + GBA_H;
    const uint8_t *col0 = port_voxel_collision(&tw, &th, &ox, &oy);
    static uint8_t *col; // a copy: the drawing fills a notch in a room's back wall (the game's map is not changed)
    static int capCol;
    static int *comp, capComp, *hs, capHs, *grpSpill, capSpill;
    int ncomp = 0, i;
    if (sRunsW != w || !sRuns) {
        free(sRuns), free(sNRun);
        sRuns = malloc((size_t)w * MAX_RUNS * sizeof(struct Run));
        sNRun = malloc((size_t)w * sizeof(int));
        sRunsW = sRuns && sNRun ? w : 0;
    }
    free(sStand);
    sStand = calloc((size_t)w * h, 1);
    if (W != sObjW || H != sObjH || !sObj) {
        free(sObj);
        sObjW = W, sObjH = H;
        sObj = malloc((size_t)W * H * 4);
    }
    sObjDirty = 1;
    if (tw * th > capComp) {
        free(comp);
        comp = malloc((size_t)tw * th * sizeof(int));
        capComp = comp ? tw * th : 0;
    }
    if (tw * th > capCol) {
        free(col);
        col = malloc((size_t)tw * th);
        capCol = col ? tw * th : 0;
    }
    if (!sRunsW || !sStand || !sObj || !comp || !col)
        return;
    for (i = 0; i < tw * th; i++) // water (3: a river, the sea, a pool) is floor, nothing stands on it
        col[i] = col0[i] == COL_WATER ? 0 : col0[i];
    { // the objects: blocked tiles that touch (4 ways), numbered
        static int *stack, capStack;
        if (tw * th > capStack) {
            free(stack);
            stack = malloc((size_t)tw * th * sizeof(int));
            capStack = stack ? tw * th : 0;
        }
        if (!stack)
            return;
        for (i = 0; i < tw * th; i++)
            comp[i] = -1;
        for (i = 0; i < tw * th; i++) {
            int sp = 0;
            if (!col[i] || comp[i] >= 0)
                continue;
            comp[i] = ncomp, stack[sp++] = i;
            while (sp) {
                int c = stack[--sp], cx = c % tw, cy = c / tw, d;
                static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
                for (d = 0; d < 4; d++) {
                    int nx = cx + dx[d], ny = cy + dy[d], n = ny * tw + nx;
                    if (nx < 0 || ny < 0 || nx >= tw || ny >= th || !col[n] || comp[n] >= 0)
                        continue;
                    comp[n] = ncomp, stack[sp++] = n;
                }
            }
            ncomp++;
        }
    }
    { // each object's shape: does it fill its bounding box (a building, a tree) or not (terrain: rock, cliffs)
        static int *bb, capBb;
        int c;
        if (ncomp * 5 > capBb) {
            free(bb), free(sRect);
            bb = malloc((size_t)ncomp * 5 * sizeof(int));
            sRect = malloc((size_t)ncomp + 1);
            capBb = bb && sRect ? ncomp * 5 : 0;
        }
        if (!capBb && ncomp)
            return;
        for (c = 0; c < ncomp; c++)
            bb[c * 5] = tw, bb[c * 5 + 1] = th, bb[c * 5 + 2] = -1, bb[c * 5 + 3] = -1, bb[c * 5 + 4] = 0;
        for (i = 0; i < tw * th; i++)
            if (comp[i] >= 0) {
                int *q = &bb[comp[i] * 5], cx = i % tw, cy = i / tw;
                q[0] = cx < q[0] ? cx : q[0], q[1] = cy < q[1] ? cy : q[1];
                q[2] = cx > q[2] ? cx : q[2], q[3] = cy > q[3] ? cy : q[3];
                q[4]++;
            }
        for (c = 0; c < ncomp; c++) {
            int *q = &bb[c * 5], area = (q[2] - q[0] + 1) * (q[3] - q[1] + 1);
            sRect[c] = (uint8_t)((float)q[4] >= RECT_FILL * (float)area);
        }
    }
    { // a room: most columns start with a back wall. Its side walls (blocked top to bottom) stand as far down as the
      // back wall beside them (no step at its corners); its bottom wall lies, as drawn (its face partly on the floor)
        static int *wallZ, capWall;
        int cx, walls = 0;
        if (tw > capWall) {
            free(wallZ);
            wallZ = malloc((size_t)tw * sizeof(int));
            capWall = wallZ ? tw : 0;
        }
        sWallZ = wallZ;
        if (!wallZ)
            return;
        for (cx = 0; cx < tw; cx++) {
            int t = 0;
            while (t < th && col[t * tw + cx])
                t++;
            wallZ[cx] = t > 0 && t < th ? t : -1; // tiles of back wall (-1: none, or blocked all the way)
            walls += wallZ[cx] > 0;
        }
        sRoom = walls * 2 >= tw;
        { // the back wall's usual depth: furniture against it (a piano) is in front of it, not the wall
            int d, best = 0, bestN = 0;
            for (d = 1; d < th; d++) {
                int k, nn = 0;
                for (k = 0; k < tw; k++)
                    nn += wallZ[k] == d;
                if (nn > bestN)
                    bestN = nn, best = d;
            }
            sWallMode = best;
        }
        if (sRoom && sWallMode > 1) // a notch in the back wall (a gap in a railing along it), at most NOTCH_W tiles
            for (cx = 1; cx < tw - 1; cx++) { // and one tile shallow: it stands with the wall, no step
                int e = cx, k;
                if (wallZ[cx] != sWallMode - 1)
                    continue;
                while (e + 1 < tw && wallZ[e + 1] == sWallMode - 1)
                    e++;
                if (e - cx + 1 <= NOTCH_W && wallZ[cx - 1] >= sWallMode && e + 1 < tw && wallZ[e + 1] >= sWallMode)
                    for (k = cx; k <= e; k++) {
                        int at = (sWallMode - 1) * tw + k;
                        col[at] = 1, comp[at] = comp[at - tw], wallZ[k] = sWallMode;
                    }
                cx = e;
            }
        for (cx = 0; cx < tw; cx++)
            if (wallZ[cx] < 0 && col[cx]) { // blocked all the way down: the nearest back wall's depth
                int d, best = -1;
                for (d = 1; d <= 3 && best < 0; d++) {
                    if (cx - d >= 0 && sWallZ[cx - d] > 0)
                        best = sWallZ[cx - d];
                    if (best < 0 && cx + d < tw && sWallZ[cx + d] > 0)
                        best = sWallZ[cx + d];
                }
                wallZ[cx] = best > 0 ? -1000 - best : -1; // a side wall's top part: that many tiles
            }
    }
    // every stretch of every column: its art, its kind, the height it would have alone
    for (x = 0; x < w; x++) {
        struct Run *rs = &sRuns[x * MAX_RUNS];
        int n = 0, t = th - 1, cx = x < ox ? tw : (x - ox) / 16; // the map's origin: a narrow room is centred
        while (t >= 0 && n < MAX_RUNS) { // bottom up
            int t1, zt, zb, y, limit, kind, a = -1, b = -1, hh;
            if (cx >= tw || !col[t * tw + cx]) {
                t--;
                continue;
            }
            for (t1 = t; t >= 0 && col[t * tw + cx]; t--)
                ;
            if (sRoom && sWallMode > 0 && t < 0 && t1 < th - 1 && t1 + 1 > sWallMode)
                t = sWallMode - 1; // in front of the back wall: an object of its own (the wall: the next stretch)
            if (t < 0 && t1 == th - 1 && sWallZ[cx] <= -1000) { // a side wall: its top part stands with the back wall
                t1 = -1000 - sWallZ[cx] - 1;
                if (sWallMode > 0 && t1 + 1 > sWallMode) // no deeper than the back wall usually is
                    t1 = sWallMode - 1;
                t = -1;
            }
            zt = oy + (t + 1) * 16, zb = oy + (t1 + 1) * 16;
            zb = zb > h ? h : zb;
            kind = t < 0 ? (t1 == th - 1 ? KIND_FLAT : KIND_WALL) : KIND_OBJECT;
            if (kind == KIND_WALL && !sRoom) // outdoors, a cave: the map's top edge cuts an object, not a wall
                kind = KIND_OBJECT;
            if (kind == KIND_OBJECT && sRoom && t1 == th - 1)
                kind = KIND_FLAT; // a room's bottom wall
            if (kind == KIND_OBJECT && t1 - t > NARROW_D) { // a wall running back: narrow on most of its rows
                int k, narrow = 0;
                for (k = t + 1; k <= t1; k++) {
                    int l = cx, r = cx;
                    while (l > 0 && col[k * tw + l - 1])
                        l--;
                    while (r < tw - 1 && col[k * tw + r + 1])
                        r++;
                    narrow += r - l + 1 <= NARROW_W;
                }
                if (narrow * 2 > t1 - t)
                    kind = KIND_LOW;
            }
            limit = zt - OVER_MAX; // the crown above, but not into another blocked stretch
            if (t >= 0 && limit < 0)
                limit = 0;
            {
                int k;
                for (k = t; k >= 0 && oy + k * 16 + 16 > limit; k--)
                    if (col[k * tw + cx]) {
                        limit = oy + k * 16 + 16;
                        break;
                    }
            }
            limit = limit < 0 ? 0 : limit;
            if (kind == KIND_WALL)
                limit = 0; // the map's top edge cuts a back wall: all of it from there
            else if (kind == KIND_LOW || (kind == KIND_OBJECT && !sRect[comp[t1 * tw + cx]]))
                limit = zt; // terrain (rock, a cliff) and walls running back: no crown above their tiles
            for (y = zb - 1; y >= zt; y--)
                if (art_k(x, y, kind)) {
                    a = y;
                    b = b < 0 ? y : b;
                }
            if (a < 0)
                continue;
            while (a - 1 >= limit && (art_k(x, a - 1, kind) || (a - 2 >= limit && art_k(x, a - 2, kind)) ||
                                      (a - 3 >= limit && art_k(x, a - 3, kind))))
                a -= art_k(x, a - 1, kind) ? 1 : art_k(x, a - 2, kind) ? 2 : 3;
            if (kind == KIND_FLAT)
                hh = 0;
            else if (kind == KIND_WALL)
                hh = zb - a - WALL_T;
            else if (kind == KIND_LOW) {
                int alone = zb - a - (zb - zt);
                hh = alone > LOW_H ? alone : LOW_H;
            }
            else {
                // what rises above its tiles is its front (the drawing is the box at 45 degrees on its tiles); a
                // tall thing (a building, a tree: drawn flatter than it is) at least FRONT_PART of it
                int deep = zb - zt, alone = zb - a - deep, part = (int)((float)(zb - a) * FRONT_PART + 0.5f);
                if (zb - a <= TALL)
                    part = MIN_H;
                hh = alone > part ? alone : part;
                if (!sRect[comp[t1 * tw + cx]])
                    hh = TERRAIN_H; // terrain: a low wall, its face and top as drawn
            }
            { // the art going on below the edge, joined to it
                int sp = 0;
                if ((kind == KIND_OBJECT || kind == KIND_LOW) && art(x, zb - 1)) { // gaps of 2 rows go on
                    int k2, last = -1;
                    for (k2 = 0; k2 < SPILL_MAX && zb + k2 < h; k2++)
                        if (art(x, zb + k2))
                            last = k2;
                        else if (k2 - last > 2)
                            break;
                    sp = last + 1;
                }
                rs[n].pad = (int16_t)sp;
            }
            rs[n].a = (int16_t)a, rs[n].b = (int16_t)(zb - 1), rs[n].h = (int16_t)(hh < 0 ? 0 : hh);
             rs[n].grp = (comp[t1 * tw + cx] * KINDS + kind) * 256 + (t1 & 255);
            n++;
        }
        sNRun[x] = n;
    }
    { // one height per solid (an object's stretches of one kind on one foot line): the middle of its columns'
      // (a level top, no steps; a courtyard's front wall and the building behind it each their own)
        int m = 0, k, j;
        if (w * MAX_RUNS * 2 > capHs) {
            free(hs);
            hs = malloc((size_t)w * MAX_RUNS * 2 * sizeof(int));
            capHs = hs ? w * MAX_RUNS * 2 : 0;
        }
        if (!hs)
            return;
        for (x = 0; x < w; x++) // (grp, h) pairs
            for (i = 0; i < sNRun[x]; i++)
                hs[m * 2] = sRuns[x * MAX_RUNS + i].grp, hs[m * 2 + 1] = sRuns[x * MAX_RUNS + i].h, m++;
        qsort(hs, m, 2 * sizeof(int), cmp_pair);
        { // each group's middle height; a group whose foot is within FOOT_NEAR tiles of its object's main group (the
          // one with the most columns: a doorway set back) takes the main one's, so the roof is one level
            static int *gl, capGl; // per group: grp, count, height
            int ng = 0, g0, g;
            if (m * 3 > capGl) {
                free(gl);
                gl = malloc((size_t)m * 3 * sizeof(int));
                capGl = gl ? m * 3 : 0;
            }
            if (!gl)
                return;
            for (k = 0; k < m; k = j) {
                for (j = k; j < m && hs[j * 2] == hs[k * 2]; j++)
                    ;
                gl[ng * 3] = hs[k * 2], gl[ng * 3 + 1] = j - k, gl[ng * 3 + 2] = hs[((k + j) / 2) * 2 + 1], ng++;
            }
            eave_heights(gl, ng);
            for (g0 = 0; g0 < ng; g0 = g) { // one object and kind: consecutive (grp = key * 256 + foot row)
                int best = g0, at;
                for (g = g0; g < ng && (gl[g * 3] >> 8) == (gl[g0 * 3] >> 8); g++)
                    if (gl[g * 3 + 1] > gl[best * 3 + 1])
                        best = g;
                for (at = g0; at < g; at++) {
                    int d = (gl[at * 3] & 255) - (gl[best * 3] & 255);
                    if (d >= -FOOT_NEAR && d <= FOOT_NEAR)
                        gl[at * 3 + 2] = gl[best * 3 + 2];
                }
            }
            // back into hs: every pair of a group carries its height
            for (k = 0, g = 0; k < m; k++) {
                while (gl[g * 3] != hs[k * 2])
                    g++;
                hs[k * 2 + 1] = gl[g * 3 + 2];
            }
        }
        if (!grpSpill || w * MAX_RUNS * 2 > capSpill) {
            free(grpSpill);
            grpSpill = malloc((size_t)w * MAX_RUNS * 2 * sizeof(int));
            capSpill = grpSpill ? w * MAX_RUNS * 2 : 0;
            if (!grpSpill)
                return;
        }
        for (k = 0, x = 0; x < w; x++) // (grp, spill) pairs: the solid's foot goes down by its deepest spill
            for (i = 0; i < sNRun[x]; i++, k++)
                grpSpill[k * 2] = sRuns[x * MAX_RUNS + i].grp, grpSpill[k * 2 + 1] = sRuns[x * MAX_RUNS + i].pad;
        qsort(grpSpill, m, 2 * sizeof(int), cmp_pair);
        for (x = 0; x < w; x++)
            for (i = 0; i < sNRun[x]; i++) {
                struct Run *r = &sRuns[x * MAX_RUNS + i];
                int lo = 0, hi = m, full = r->b + 1 - r->a, mid;
                while (lo < hi) { // the group's first pair
                    k = (lo + hi) / 2;
                    if (hs[k * 2] < r->grp)
                        lo = k + 1;
                    else
                        hi = k;
                }
                for (j = lo; j < m && hs[j * 2] == r->grp; j++)
                    ;
                mid = hs[((lo + j) / 2) * 2 + 1];
                r->h = (int16_t)(mid > full ? full : mid);
                { // the deepest spill: the last pair of the group
                    int l2 = 0, h2 = m, sp;
                    while (l2 < h2) {
                        k = (l2 + h2) / 2;
                        if (grpSpill[k * 2] <= r->grp)
                            l2 = k + 1;
                        else
                            h2 = k;
                    }
                    sp = l2 > 0 && grpSpill[(l2 - 1) * 2] == r->grp ? grpSpill[(l2 - 1) * 2 + 1] : 0;
                    sp = r->b + 1 + sp > h ? h - r->b - 1 : sp;
                    if (r->h > 0 && sp > 0)
                        r->b = (int16_t)(r->b + sp), r->h = (int16_t)(r->h + sp);
                    r->pad = 0;
                }
            }
    }
    { // a piece only a sliver wide lies (a rope over water, a cliff's edge): its solid's columns side by side
        static uint8_t *thin;
        static int capThin;
        if (w * MAX_RUNS > capThin) {
            free(thin);
            thin = malloc((size_t)w * MAX_RUNS);
            capThin = thin ? w * MAX_RUNS : 0;
        }
        if (!thin)
            return;
        for (x = 0; x < w; x++)
            for (i = 0; i < sNRun[x]; i++) {
                const struct Run *r = &sRuns[x * MAX_RUNS + i];
                int x0 = x, x1 = x;
                while (x0 > 0 && x - x0 <= SLIVER_W && solid_any(x0 - 1, r->grp))
                    x0--;
                while (x1 < w - 1 && x1 - x0 <= SLIVER_W && solid_any(x1 + 1, r->grp))
                    x1++;
                thin[x * MAX_RUNS + i] = (uint8_t)(x1 - x0 + 1 <= SLIVER_W);
            }
        for (x = 0; x < w; x++)
            for (i = 0; i < sNRun[x]; i++)
                if (thin[x * MAX_RUNS + i])
                    sRuns[x * MAX_RUNS + i].h = 0;
    }
    { // a building's outline a pixel or two past its tiles (the drawing overhangs them): it stands with the building,
      // else it lies on the ground where the 2D drew it, a thin line apart from the box
        static int *add, capAdd; // (column, source column, run index)
        int na = 0, d, s, k;
        if (w * 2 * EDGE_PX * 3 > capAdd) {
            free(add);
            add = malloc((size_t)w * 2 * EDGE_PX * 3 * sizeof(int));
            capAdd = add ? w * 2 * EDGE_PX * 3 : 0;
        }
        if (!add)
            return;
        for (x = 0; x < w; x++)
            for (i = 0; i < sNRun[x]; i++) {
                const struct Run *r = &sRuns[x * MAX_RUNS + i];
                if (r->h <= 0 || (r->grp >> 8) % KINDS != KIND_OBJECT || !sRect[(r->grp >> 8) / KINDS])
                    continue;
                for (s = -1; s <= 1; s += 2)
                    for (d = 1; d <= EDGE_PX; d++) {
                        int cx = x + s * d, y, n = 0, k, taken = 0;
                        if (cx < 0 || cx >= w || solid_any(cx, r->grp))
                            break;
                        for (k = 0; k < sNRun[cx]; k++)
                            taken |= sRuns[cx * MAX_RUNS + k].a <= r->b && sRuns[cx * MAX_RUNS + k].b >= r->a;
                        if (taken)
                            break;
                        for (y = r->a; y <= r->b; y++) // (a roof overhanging: its top's rows, not its front's)
                            n += art(cx, y);
                        if (n * 10 < (r->b + 1 - r->a) * 6) // not its outline going down: the ground
                            break;
                        add[na * 3] = cx, add[na * 3 + 1] = x, add[na * 3 + 2] = i, na++;
                    }
            }
        for (k = 0; k < na; k++) {
            int cx = add[k * 3], j, dup = 0;
            const struct Run *r = &sRuns[add[k * 3 + 1] * MAX_RUNS + add[k * 3 + 2]];
            for (j = 0; j < sNRun[cx]; j++)
                dup |= sRuns[cx * MAX_RUNS + j].grp == r->grp;
            if (!dup && sNRun[cx] < MAX_RUNS) {
                sRuns[cx * MAX_RUNS + sNRun[cx]] = *r;
                sRuns[cx * MAX_RUNS + sNRun[cx]++].pad = 1; // an overhang: the box's side stays where it was (none)
            }
        }
    }
    for (x = 0; x < w; x++) // what stands: the art of every run with a height
        for (i = 0; i < sNRun[x]; i++) {
            const struct Run *r = &sRuns[x * MAX_RUNS + i];
            int y, kind = (r->grp >> 8) % KINDS;
            if (r->h <= 0)
                continue;
            for (y = r->a; y <= r->b; y++)
                if (art_k(x, y, kind))
                    sStand[y * w + x] = (uint8_t)(1 + (kind == KIND_WALL && !art(x, y)));
        }
    if (getenv("MB_VOXEL_DUMP")) { // tests (tools/native/voxel_report.py): the map, its collision and its runs
        FILE *f = fopen(getenv("MB_VOXEL_DUMP"), "wb");
        if (f) {
            int32_t hd[6] = {w, h, tw, th, ox, oy};
            fwrite(hd, 4, 6, f);
            fwrite(col, 1, (size_t)tw * th, f);
            fwrite(sAtlas, 4, (size_t)w * h, f);
            fwrite(sNRun, sizeof(int), (size_t)w, f);
            fwrite(sRuns, sizeof(struct Run), (size_t)w * MAX_RUNS, f);
            fwrite(sTop, 4, (size_t)w * h, f); // BG1 alone (read_layers leaves it there)
            fclose(f);
        }
    }
    {
        int y;
        memset(sObj, 0, (size_t)sObjW * sObjH * 4);
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++)
                if (sStand[y * w + x])
                    sObj[y * sObjW + x] = sStand[y * w + x] == 2 ? sBg3[y * w + x] : sAtlas[y * sAtlasW + x];
    }
}

// a side's picture: the front's column nearest the edge x (inward: step) with the most art, not one with holes
static float side_column(int x, int step, struct Run r) {
    int i, best = x, most = -1, edge = 0, y0;
    for (y0 = r.b + 1 - r.h; y0 <= r.b; y0++) // the edge itself mostly holes (foliage): no side, or it shows as a frame
        edge += sStand[y0 * sMapW + x] != 0;
    if (edge * 10 < r.h * 6)
        return -1.0f;
    static const int kFrom[10] = {2, 3, 4, 5, 6, 7, 8, 9, 1, 0}; // past the drawing's outline first (a dark post)
    for (i = 0; i < 10; i++) {
        int cx = x + kFrom[i] * step, y, n = 0;
        if (cx < 0 || cx >= sMapW)
            continue;
        for (y = r.b + 1 - r.h; y <= r.b; y++)
            n += sStand[y * sMapW + cx] != 0;
        if (n > most + 1) // further in only for clearly more
            most = n, best = cx;
    }
    return most * 10 >= r.h * 6 ? (float)best : -1.0f; // mostly holes (foliage): no side, or it shows as a thread
}

static int lum(uint32_t p) {
    return (int)(((p >> 16) & 255) + ((p >> 8) & 255) + (p & 255));
}

// a side's rows of column u (y0..y1, the front): without the outline's dark rows at either end (at most SIDE_TRIM)
static void side_rows(int u, int y0, int y1, float *v0, float *v1) {
    int y, n = 0, hist[8] = {0}, mid = 0, a = y0, b = y1;
    if (u < 0 || u >= sMapW || y1 - y0 < 4)
        return;
    for (y = y0; y <= y1; y++)
        if (sStand[y * sMapW + u])
            hist[lum(sAtlas[y * sAtlasW + u]) * 8 / 766]++, n++;
    for (y = 0, b = 0; y < 8; y++) // the median brightness, in eighths
        if ((b += hist[y]) * 2 >= n) {
            mid = y;
            break;
        }
    b = y1;
    while (a < y0 + SIDE_TRIM && lum(sAtlas[a * sAtlasW + u]) * 8 / 766 < mid - 1)
        a++;
    while (b > y1 - SIDE_TRIM && lum(sAtlas[b * sAtlasW + u]) * 8 / 766 < mid - 1)
        b--;
    *v0 = (float)a, *v1 = (float)(b + 1);
}

// the pieces of columns x0..x1 with the same run: its front, its top; its sides where the solid ends
static void span(int x0, int x1, struct Run r, int left, int right) {
    float fx0 = (float)x0 - SEAM, fx1 = (float)(x1 + 1) + SEAM, foot = (float)(r.b + 1), hh = (float)r.h;
    float vf = foot - hh, back = (float)r.a + hh; // the front's first texel row; the top's back line
    card(foot, fx0, fx1, foot, hh, fx0, fx1, vf, 255);
    if (r.a < vf) { // the top: texel row v at line v + h
        const float top[4][3] = {{fx0, hh, back}, {fx1, hh, back}, {fx1, hh, foot}, {fx0, hh, foot}};
        const float top_uv[4][2] = {{fx0, (float)r.a}, {fx1, (float)r.a}, {fx1, vf}, {fx0, vf}};
        piece(foot - 0.3f, top, top_uv, 255);
    }
    if (back < foot && sRect[(r.grp >> 8) / KINDS]) {
        // the sides: the edge column, run back to the top's end; terrain (water's edge, rock: an object that does
        // not fill its box) has none, its edge column is an outline and would stand as a dark post
        int s;
        for (s = 0; s < 2; s++) {
            float sx = s ? (float)(x1 + 1) : (float)x0, u = side_column(s ? x1 : x0, s ? -1 : 1, r) + 0.5f;
            if (u < 0.0f)
                continue;
            const float c[4][3] = {{sx, hh, back}, {sx, hh, foot}, {sx, 0, foot}, {sx, 0, back}};
            // the front's edge column run back at each height (the wall going round the corner): bands along
            // the side, not the diagonal streaks the projection gives a side seen at a slant. Its dark outline rows
            // at the top and the bottom left out: run back, each would stand as a thin line apart from the box
            float v0 = vf, v1 = foot;
            side_rows((int)u, r.b + 1 - r.h, r.b, &v0, &v1);
            const float uv[4][2] = {{u, v0}, {u, v0}, {u, v1}, {u, v1}};
            if (s ? right : left)
                piece(foot - 0.2f, c, uv, SIDE_SHADE);
        }
    }
}

static int same_run(struct Run p, struct Run q) {
    return p.a == q.a && p.b == q.b && p.h == q.h && p.grp == q.grp;
}

// the same solid in column x (its object and kind, its foot and height): no side between the two columns
static int solid_in(int x, struct Run r) {
    int j;
    if (x < 0 || x >= sMapW)
        return 1; // the map's edge: nothing beyond to close it from
    for (j = 0; j < sNRun[x]; j++) {
        struct Run q = sRuns[x * MAX_RUNS + j];
        if (q.grp == r.grp && q.b == r.b && q.h == r.h)
            return 1;
        // the same object and kind on a foot line near this one (a doorway set back): its front stands behind this
        // one's side (seen from above, past the side only its own top), which would show the edge's outline as a post
        if ((q.grp >> 8) == (r.grp >> 8) && q.h > 0 && q.b - r.b <= (FOOT_NEAR + 1) * 16 && r.b - q.b <= (FOOT_NEAR + 1) * 16)
            return 1;
    }
    return 0;
}

static void standing_art(int xa, int xb) {
    int x, i, j;
    if (!sRunsW)
        return;
    xa = xa < 0 ? 0 : xa, xb = xb > sMapW - 1 ? sMapW - 1 : xb;
    for (x = xa; x <= xb; x++)
        for (i = 0; i < sNRun[x]; i++) {
            struct Run r = sRuns[x * MAX_RUNS + i];
            int s = x, done = 0;
            if (r.h <= 0)
                continue;
            if (x > xa) // drawn with the span that started left of here
                for (j = 0; j < sNRun[x - 1]; j++)
                    if (same_run(sRuns[(x - 1) * MAX_RUNS + j], r))
                        done = 1;
            if (done)
                continue;
            for (;;) { // the span goes on while the next column has the same run
                int more = 0;
                if (s + 1 > xb)
                    break;
                for (j = 0; j < sNRun[s + 1]; j++)
                    if (same_run(sRuns[(s + 1) * MAX_RUNS + j], r))
                        more = 1;
                if (!more)
                    break;
                s++;
            }
            { // a span ending on an overhang (the outline past the tiles) has no side there: it would stand as a tab
                int left = !solid_in(x - 1, r), right = !solid_in(s + 1, r);
                for (j = 0; j < sNRun[x]; j++)
                    if (same_run(sRuns[x * MAX_RUNS + j], r) && sRuns[x * MAX_RUNS + j].pad == 1)
                        left = 0;
                for (j = 0; j < sNRun[s]; j++)
                    if (same_run(sRuns[s * MAX_RUNS + j], r) && sRuns[s * MAX_RUNS + j].pad == 1)
                        right = 0;
                span(x, s, r, left, right);
            }
        }
}

// ---------------------------------------------------------------- the actors: blobs of the actors' frame
#define MAX_BLOBS 96
static uint16_t sLabel[PORT_WIDE_W * GBA_H];
static uint16_t sParent[PORT_WIDE_W * GBA_H / 2];

static int find(int a) {
    while (sParent[a] != a)
        a = sParent[a] = sParent[sParent[a]];
    return a;
}

static void actors(int scroll_x, int scroll_y) {
    const uint32_t *f = sPass[0];
    int x, y, n = 1, i;
    struct {
        int x0, y0, x1, y1, used;
    } box[MAX_BLOBS];
    int nbox = 0;
    static int root_box[PORT_WIDE_W * GBA_H / 2];
    memset(sLabel, 0, sizeof(sLabel));
    // label the pixels; pixels up to 2 apart join (a sprite's head and body, a gap in its outline)
    for (y = 0; y < GBA_H; y++)
        for (x = 0; x < PORT_WIDE_W; x++) {
            int dy, dx, l = 0;
            if (!(f[y * PORT_WIDE_W + x] >> 24))
                continue;
            for (dy = -2; dy <= 0; dy++)
                for (dx = -2; dx <= 2; dx++) {
                    int qx = x + dx, qy = y + dy, m;
                    if ((dy == 0 && dx >= 0) || qx < 0 || qx >= PORT_WIDE_W || qy < 0)
                        continue;
                    m = sLabel[qy * PORT_WIDE_W + qx];
                    if (!m)
                        continue;
                    if (!l)
                        l = find(m);
                    else {
                        int a = find(l), b = find(m);
                        if (a != b)
                            sParent[a > b ? a : b] = (uint16_t)(a < b ? a : b), l = a < b ? a : b;
                    }
                }
            if (!l) {
                if (n >= (int)(sizeof(sParent) / sizeof(sParent[0])))
                    continue;
                l = n;
                sParent[n] = (uint16_t)n;
                n++;
            }
            sLabel[y * PORT_WIDE_W + x] = (uint16_t)l;
        }
    for (i = 1; i < n; i++)
        root_box[i] = -1;
    for (y = 0; y < GBA_H; y++)
        for (x = 0; x < PORT_WIDE_W; x++) {
            int l = sLabel[y * PORT_WIDE_W + x], r, b;
            if (!l)
                continue;
            r = find(l);
            b = root_box[r];
            if (b < 0) {
                if (nbox >= MAX_BLOBS)
                    continue;
                b = root_box[r] = nbox++;
                box[b].x0 = box[b].x1 = x, box[b].y0 = box[b].y1 = y;
            }
            box[b].x0 = x < box[b].x0 ? x : box[b].x0, box[b].x1 = x > box[b].x1 ? x : box[b].x1;
            box[b].y0 = y < box[b].y0 ? y : box[b].y0, box[b].y1 = y > box[b].y1 ? y : box[b].y1;
        }
    for (i = 0; i < nbox; i++) {
        // frame column fx is map x fx - PORT_WIDE_PAD + scroll_x; line fy is map y fy + scroll_y
        float mx0 = (float)(box[i].x0 - PORT_WIDE_PAD + scroll_x), mx1 = (float)(box[i].x1 + 1 - PORT_WIDE_PAD + scroll_x);
        float foot = (float)(box[i].y1 + 1 + scroll_y), h = (float)(box[i].y1 + 1 - box[i].y0), key = foot + 0.1f;
        int cx = (int)((mx0 + mx1) / 2), k;
        // feet inside a standing object (a Medabot in its capsule, someone at a counter, behind a roof's edge): drawn
        // after that object; its frame holds only what the GBA picture shows of it, so it looks as there
        if (cx >= 0 && cx < sRunsW)
            for (k = 0; k < sNRun[cx]; k++) {
                const struct Run *q = &sRuns[cx * MAX_RUNS + k];
                if (q->h > 0 && q->a + q->h < foot && foot <= q->b + 1 && q->b + 1.1f > key)
                    key = q->b + 1.1f;
            }
        card(key, mx0, mx1, foot, h, (float)box[i].x0, (float)(box[i].x1 + 1),
             (float)(sObjH - GBA_H + box[i].y0), 255);
    }
}

// ---------------------------------------------------------------- a flat picture on the floor
// tex covers map rows z0.. and columns x0.. with tw x th texels; drawn in FLOOR_CELL squares (straight texels)
static void floor_picture(SDL_Renderer *r, SDL_Texture *tex, float x0, float z0, int tw, int th, int cx0, int cz0,
                          int cx1, int cz1, float lift) {
    int cx, cz;
    sNVerts = 0;
    for (cz = cz0; cz < cz1; cz += FLOOR_CELL)
        for (cx = cx0; cx < cx1; cx += FLOOR_CELL) {
            float ax = (float)cx, az = (float)cz;
            float bx = (float)(cx + FLOOR_CELL < cx1 ? cx + FLOOR_CELL : cx1);
            float bz = (float)(cz + FLOOR_CELL < cz1 ? cz + FLOOR_CELL : cz1);
            const float c[4][3] = {{ax, lift, az}, {bx, lift, az}, {bx, lift, bz}, {ax, lift, bz}};
            const float uv[4][2] = {{ax - x0, az - z0}, {bx - x0, az - z0}, {bx - x0, bz - z0}, {ax - x0, bz - z0}};
            quad(c, uv, (float)tw, (float)th, 255);
        }
    if (sNVerts)
        SDL_RenderGeometry(r, tex, sVerts, sNVerts, NULL, 0);
}

void port_voxel_draw(SDL_Renderer *r, float px, float py, float pw, float ph, int fw) {
    int scroll_x, scroll_y, mw, mh, i, cz0, cz1, cx0, cx1;
    float s = pw / (float)fw;
    SDL_Rect clip;
    uint16_t bldcnt = *(volatile uint16_t *)(uintptr_t)0x04000050;
    int evy = *(volatile uint16_t *)(uintptr_t)0x04000054 & 31, effect = (bldcnt >> 6) & 3;
    port_voxel_view(&scroll_x, &scroll_y, &mw, &mh);
    if (mw <= 0 || mh <= 0 || !ensure(r, mw, mh))
        return;
    if (layers_changed()) { // the map's pictures again (a tile animated, a door opened, another map)
        read_layers();
        find_runs();
        if (!sObj || !sStand)
            return;
        for (i = 0; i < mw * mh; i++) // the art on free ground: painted on the floor
            if (!sStand[i] && (sAtlas[i] >> 24))
                sFloor[i] = sAtlas[i];
        SDL_UpdateTexture(sTexFloor, NULL, sFloor, mw * 4);
    }
    if (!sObj || !sStand)
        return;
    if (!sTexObj || sTexObjW != sObjW || sTexObjH != sObjH) {
        if (sTexObj)
            SDL_DestroyTexture(sTexObj);
        sTexObj = make_tex(r, sObjW, sObjH, SDL_BLENDMODE_BLEND);
        sTexObjW = sObjW, sTexObjH = sObjH;
        sObjDirty = 1;
    }
    if (!sTexObj)
        return;
    for (i = 0; i < GBA_H; i++) // the actors' frame in the last rows
        memcpy(sObj + (sObjH - GBA_H + i) * sObjW, sPass[0] + i * PORT_WIDE_W, PORT_WIDE_W * 4);
    if (sObjDirty) {
        SDL_UpdateTexture(sTexObj, NULL, sObj, sObjW * 4);
        sObjDirty = 0;
    } else {
        SDL_Rect ar = {0, sObjH - GBA_H, PORT_WIDE_W, GBA_H};
        SDL_UpdateTexture(sTexObj, &ar, sObj + (sObjH - GBA_H) * sObjW, sObjW * 4);
    }
    SDL_UpdateTexture(sTexShadow, NULL, sPass[1], PORT_WIDE_W * 4);
    SDL_UpdateTexture(sTexUi, NULL, sPass[2], PORT_WIDE_W * 4);

    // the camera: on the floor at the GBA screen's middle (the wide frame's: the same), looking down from the south
    sSin = sinf(PITCH_DEG * (float)M_PI / 180.0f);
    sCos = cosf(PITCH_DEG * (float)M_PI / 180.0f);
    sTx = (float)(scroll_x + GBA_W / 2);
    sTz = (float)(scroll_y + GBA_H / 2);
    sCx = px + pw / 2;
    sCy = py + ph / 2;
    sF = s * ZOOM * CAM_DIST;
    sClipX0 = px, sClipY0 = py, sClipX1 = px + pw, sClipY1 = py + ph;
    clip.x = (int)px, clip.y = (int)py, clip.w = (int)pw, clip.h = (int)ph;
    SDL_RenderSetClipRect(r, &clip);

    // what the camera can see of the map (generous; quads off the picture are dropped)
    cz0 = scroll_y - 160, cz1 = scroll_y + GBA_H + 120;
    cx0 = scroll_x - PORT_WIDE_PAD - 160, cx1 = scroll_x + GBA_W + PORT_WIDE_PAD + 160;
    { // no further than the area itself: its layers go on past it with other tiles (the GBA shows black there)
        int tw, th, ox, oy, ax1, az1;
        port_voxel_collision(&tw, &th, &ox, &oy);
        ax1 = ox + tw * 16, az1 = oy + th * 16;
        if (tw > 0 && th > 0) {
            cx0 = cx0 < ox ? ox : cx0, cz0 = cz0 < oy ? oy : cz0;
            cx1 = cx1 > ax1 ? ax1 : cx1, cz1 = cz1 > az1 ? az1 : cz1;
        }
    }
    cz0 = cz0 < 0 ? 0 : cz0, cz1 = cz1 > mh ? mh : cz1;
    cx0 = cx0 < 0 ? 0 : cx0, cx1 = cx1 > mw ? mw : cx1;

    floor_picture(r, sTexFloor, 0, 0, mw, mh, cx0, cz0, cx1, cz1, 0.0f);
    { // the shadows, where the GBA screen is (the actors' frame's place on the map)
        int fx0 = scroll_x - PORT_WIDE_PAD, fz0 = scroll_y;
        floor_picture(r, sTexShadow, (float)fx0, (float)fz0, PORT_WIDE_W, GBA_H, fx0, fz0, fx0 + PORT_WIDE_W,
                      fz0 + GBA_H, 0.05f);
    }
    sNVerts = 0;
    sNPieces = 0;
    standing_art(cx0, cx1 - 1);
    actors(scroll_x, scroll_y);
    if (sNPieces) {
        qsort(sPieces, sNPieces, sizeof(struct Piece), by_key);
        if (grow((void **)&sSorted, &sCapSorted, sNPieces * 6, sizeof(SDL_Vertex))) {
            for (i = 0; i < sNPieces; i++)
                memcpy(&sSorted[i * 6], &sVerts[sPieces[i].first], 6 * sizeof(SDL_Vertex));
            if (SDL_RenderGeometry(r, sTexObj, sSorted, sNPieces * 6, NULL, 0) < 0) {
                static int told;
                if (!told++) // nothing standing would show: say why, once
                    fprintf(stderr, "port: field 3D: the standing pieces were refused: %s\n", SDL_GetError());
            }
        }
    }
    // the game's fade to white / black over the field's layers (BLDCNT brighten / darken of BG1-BG3)
    if ((effect == 2 || effect == 3) && (bldcnt & 0xE) && evy) {
        int a = (evy > 16 ? 16 : evy) * 255 / 16;
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, effect == 2 ? 255 : 0, effect == 2 ? 255 : 0, effect == 2 ? 255 : 0, (Uint8)a);
        SDL_RenderFillRect(r, NULL);
    }
    SDL_RenderSetClipRect(r, NULL);
    { // the text window and the menus' sprites, flat, where the GBA picture would be
        SDL_Rect src;
        SDL_FRect dst;
        src.x = fw == PORT_WIDE_W ? 0 : PORT_WIDE_PAD, src.y = 0, src.w = fw, src.h = GBA_H;
        dst.x = px, dst.y = py, dst.w = pw, dst.h = ph;
        SDL_RenderCopyF(r, sTexUi, &src, &dst);
    }
}
