// The field in 3D (port_voxel.h): each frame the map's layers are read whole from VRAM and stood up in front of a
// tilted camera, the GBA game running as ever underneath. Triangles through SDL_RenderGeometry (the renderer the HD
// text draws on), back to front: the floor first, then the shadows on it, then every standing piece by its front.
//
// Shapes come from the map itself (so a mod's maps work the same): the art on BG2 / BG1 stands where the game's
// collision map blocks the way, as cards and boxes (see "the standing art"); the art on free ground lies on the floor.
// The game's own buildings are written down one by one (port_voxel_shapes.inc: where each stands and folds), as no
// rule finds every roof: straight walls, a level eave. The camera looks down at 45 degrees, so a standing piece keeps the art's proportions.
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
#define FOLLOW_X 56.0f    // the player stays this far (map pixels) from the picture's sides (follow)
#define FOLLOW_UP 60.0f   // ... and at most this far from its middle, up
#define FOLLOW_DOWN 36.0f // ... or down (nearer: less of the map is seen there)
#define FOLLOW_STEP 4.0f  // ... the camera's fastest way there, a frame (the player's: 2)
#define FLOOR_CELL 16
#define ACTOR_ROWS 256 // sObj's rows for the actors' pictures
#define PIECE_CELL 8.0f // a standing wall or roof is drawn in cells this big (map pixels)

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
// actors (ACTOR_ROWS rows) and the effects' frame (the last GBA_H) under them. sObjW x sObjH.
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

// one standing quad, drawn in cells of at most PIECE_CELL texels: the renderer maps a texture onto a triangle without
// perspective, so a wall drawn as two big triangles bends where their diagonal crosses it
static void piece(float key, const float c[4][3], const float uv[4][2], uint8_t shade) {
    float eu = 0.0f, ev = 0.0f, d;
    int nu, nv, i, j, k;
    for (k = 0; k < 3; k++) { // its size on the map: across and down, the longer of its two edges each way
        d = fabsf(c[1][k] - c[0][k]), eu = d > eu ? d : eu;
        d = fabsf(c[2][k] - c[3][k]), eu = d > eu ? d : eu;
        d = fabsf(c[3][k] - c[0][k]), ev = d > ev ? d : ev;
        d = fabsf(c[2][k] - c[1][k]), ev = d > ev ? d : ev;
    }
    nu = (int)ceilf(eu / PIECE_CELL), nv = (int)ceilf(ev / PIECE_CELL);
    nu = nu < 1 ? 1 : nu, nv = nv < 1 ? 1 : nv;
    for (j = 0; j < nv; j++)
        for (i = 0; i < nu; i++) {
            static const int kI[4] = {0, 1, 1, 0}, kJ[4] = {0, 0, 1, 1};
            float q[4][3], quv[4][2];
            int at = sNVerts, n;
            for (n = 0; n < 4; n++) {
                float s = (float)(i + kI[n]) / nu, t = (float)(j + kJ[n]) / nv;
                for (k = 0; k < 3; k++)
                    q[n][k] = (c[0][k] * (1 - s) + c[1][k] * s) * (1 - t) + (c[3][k] * (1 - s) + c[2][k] * s) * t;
                for (k = 0; k < 2; k++)
                    quv[n][k] = (uv[0][k] * (1 - s) + uv[1][k] * s) * (1 - t) + (uv[3][k] * (1 - s) + uv[2][k] * s) * t;
            }
            if (!quad(q, quv, (float)sObjW, (float)sObjH, shade))
                continue;
            if (!grow((void **)&sPieces, &sCapPieces, sNPieces + 1, sizeof(struct Piece)))
                return;
            sPieces[sNPieces].key = key;
            sPieces[sNPieces].first = at;
            sNPieces++;
        }
}

static int by_key(const void *a, const void *b) {
    float ka = ((const struct Piece *)a)->key, kb = ((const struct Piece *)b)->key;
    if (ka != kb)
        return ka < kb ? -1 : 1;
    return ((const struct Piece *)a)->first - ((const struct Piece *)b)->first; // as they were drawn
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
#define PLATE_MIN 12      // a room's walls stand all round if its back wall is this high at least
#define PLATE_MAX 80      // ... and at most
#define PLATE_EDGE 7      // what hangs on a side wall is drawn this many pixels past its tiles at most
#define NARROW_W 2        // ... narrow: this many tiles wide or less on most of its rows
#define NARROW_D 1        // ... deep: more tiles than this
#define RECT_FILL 0.8f    // a building or a tree fills its bounding box this much (terrain does not)
#define SLIVER_W 6        // a piece this many pixel columns wide or less lies (a rope over water, a cliff's edge)
#define FRONT_PART 0.5f   // the share of a tall object's art that is its front
#define TALL 64           // ... tall: more art rows than this
#define RIM_MAX 12        // ... and the art of terrain and of walls running back goes on this far above their tiles
#define MIN_H 6           // the lowest front (a low table)
#define TERRAIN_H 12      // terrain (an object not filling its box: rock, cliffs) stands this high
#define FLOOR_EDGE 6      // how far an "edge" map's floor goes on past its sides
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
#define GAP_W 3           // tiles: cells on the floor layer this near standing ones on both sides stand with them
#define MAX_CELLS 1024
#define RIM_W 6           // natural rock's outline goes this many pixels past its tiles at most
#define SHADOW_W 14       // the shadow at the side of a cave's wall is this many pixels wide at most
#define RIM_DEEP 24       // the ground shows under a cave's wall this far in at most
#define EDGE_PX 3         // a building's outline, a counter's, this many pixels past its tiles stands with it
#define SIDE_TRIM 3      // a side leaves out this many dark outline rows at most at either end
#define PLATE_SHADE 216   // a room's side walls, inside
#define SIDE_SHADE 176    // a box's sides, darker than its front and top
#define BAND_MIN 3        // a step of a front's edge (an overhang) this many rows tall has a side of its own
#define MAX_BANDS 16
#define ROOF_ON 14.0f     // a roof cut by the map's top edge goes on with this many of its rows at most
#define WALL_NARROW 16    // a box this wide or less and long is a wall running back (box_piece)
#define SEAM 0.4f         // how far a standing piece reaches past its columns

enum { KIND_OBJECT, KIND_WALL, KIND_FLAT, KIND_LOW, KINDS };
struct Run {
    int16_t a, b; // its top row in this column and its last (the foot is b + 1)
    int16_t h;    // its height: the front is the h rows above the foot (0: it lies)
    int16_t pad;
    int32_t grp;  // its object, kind and foot line: columns with the same grp are one solid (no side between them)
};
static struct Run *sRuns;
static int sCell[MAX_CELLS], sNCell;
static int *sNRun, sRunsW;
static uint8_t *sStand;   // per map pixel: 1 if it stands
static int *sPlain;       // per column of a room: how unlike the plainest its back wall is there (plain_wall)
static int *sWallZ, sRoom, sWallMode, sFootMode, sRail, sPlate; // sPlate: a room's side and bottom walls' tops lie this high (0: on the floor)
static uint8_t *sRect;     // per object: it fills its bounding box // per tile column: its back wall's depth (find_runs); the map is a room
#define sBg3 sBg3Buf // the floor layer as read (0: clear), for the walls drawn on it

// ---------------------------------------------------------------- the buildings: boxes written down one by one
// No rule on the picture finds every roof (a gable, a barrel vault, a wing set back, a tower on a roof), so the
// game's buildings are in a table (port_voxel_shapes.inc): their columns, their foot line and their eave, a line of
// (x, row) points. The art above the eave is the roof, below it the facade. A map is known by its collision map; one
// not in the table (a mod's) stands by the rules below alone. The art of a box is its own (sOwn): the rules never see
// it, nor the tiles it covers.
#define MAX_BOXES 128
#define MAX_EAVE 24
struct Box {
    int x0, x1, top, foot; // columns x0..x1 - 1, art rows top..foot - 1
    int n;                 // eave points
    float ex[MAX_EAVE], ey[MAX_EAVE];
    float base;  // its foot's height above the ground (a tower on a roof, a hanging sign)
    float pitch; // the roof's slope: height gained per art row, from the eave back
    int sides;   // 1 left, 2 right
    int floor;   // its art is (also) on the floor layer
    int lies;    // not a box: this art is painted on the ground
    int deep;    // it goes on past the map's top edge, where its art ends: back to that edge (its line + 1; 0: no)
    int cut;     // only the art under the eave line is its own (a billboard's outline): no roof
    int over;    // stands on or before another box: its art is in sObj's copy
    int fill;    // lies, and the box it is cut from closes over it with its own art
    int turns;   // the sign that turns on its post (own_turning): its art is its shape's, not all of the box
    int wall;    // the picture column its left side repeats, the right one mirrored (-1: chosen)
    float key;   // drawing order
};
static struct Box sBoxes[MAX_BOXES];
static int sNBoxes;
static int sRock; // the map's first line: 1 "rock": a cave, its walls (drawn on both layers) stand whole, on one
                  // level; 2 "level": its cliffs stand on one level; 3 "edge": its floor goes on a little past the
                  // sides, under the walls' tops leaning out; 0 none
static int sWalls; // "walls=H": a room's walls are this high (0: they are no room's walls; -1: measured)
static int sFace;  // " face=X": the side walls' faces are drawn from the back wall's column X (-1: its plainest)
static int sSteps; // "cave": a "rock" map whose walls' steps show the rock's side
static int sWhole; // "cave", "rock whole": natural rock; the walls that reach the map's edges stand as the others do (no
                   // back wall, no flat one), and their ragged outline past their tiles stands with them (sRim)
struct Rim { // a pixel column of that outline: rows a..b, on the wall whose foot line is `foot` and height h
    int16_t x, a, b, foot, h;
};
static struct Rim *sRim;
static int sNRim, sCapRim;
static uint8_t *sOwn; // per map pixel: 0 the rules', 1 a box's, 2 a box's that stands on or before another one, 3 lies,
                      // 4 lies and is closed over (Box.fill)
#include "port_voxel_shapes.inc"

static float eave_at(const struct Box *b, float x) {
    int i;
    if (x <= b->ex[0])
        return b->ey[0];
    for (i = 1; i < b->n; i++)
        if (x <= b->ex[i])
            return b->ey[i - 1] + (b->ey[i] - b->ey[i - 1]) * (x - b->ex[i - 1]) / (b->ex[i] - b->ex[i - 1]);
    return b->ey[b->n - 1];
}

// The turning sign's pixels (Box.turns). The game's three (Riverview City, the Medabot Island) are one drawing with four
// poses: flat, turned one way, edge-on, turned the other way. Its colours are also the roof's behind it, so its art is
// known by its shape: the rows of the fourth pose, first and last pixel from the box's middle (the second: mirrored).
static void own_turning(const struct Box *b) {
    static const int8_t kTurned[28][2] = {{-10, -9}, {-11, -7}, {-12, -4}, {-12, -1}, {-13, 2}, {-13, 5}, {-13, 8},
        {-13, 10}, {-13, 11}, {-13, 12}, {-13, 12}, {-13, 12}, {-13, 12}, {-13, 12}, {-13, 12}, {-13, 12}, {-13, 12},
        {-13, 12}, {-13, 12}, {-12, 12}, {-10, 12}, {-8, 12}, {-5, 12}, {-2, 12}, {1, 12}, {3, 11}, {5, 10}, {7, 9}};
    int x, y, mid = (b->x0 + b->x1) / 2, pose;
    if (mid < 28 || b->foot - b->top < 30)
        return;
    // the sign's art at this place, not the roof's (its colour at the same row, left of all the poses)
#define SIGN(dx, dy, roof) ((sAtlas[(b->top + (dy)) * sAtlasW + mid + (dx)] >> 24) && \
        sAtlas[(b->top + (dy)) * sAtlasW + mid + (dx)] != sAtlas[(b->top + (dy)) * sAtlasW + mid - (roof)])
    pose = SIGN(-14, 14, 28) ? 0 : SIGN(9, 2, 27) ? 1 : SIGN(-9, 2, 27) ? 3 : 2;
#undef SIGN
    for (y = 0; y < 30; y++) {
        int a = 1, z = 0;
        if (pose == 0 && y >= 4 && y < 24)
            a = -16, z = 15;
        else if (pose == 2)
            a = y ? -3 : -2, z = y ? 2 : 1;
        else if (pose == 3 && y >= 1 && y < 29)
            a = kTurned[y - 1][0], z = kTurned[y - 1][1];
        else if (pose == 1 && y >= 1 && y < 29)
            a = -1 - kTurned[y - 1][1], z = -1 - kTurned[y - 1][0];
        for (x = mid + a; x <= mid + z; x++)
            if (sAtlas[(b->top + y) * sAtlasW + x] >> 24)
                sOwn[(b->top + y) * sMapW + x] = 2;
    }
}

// this map's boxes from the table (syntax: port_voxel_shapes.inc), and the pixels they own
static void read_boxes(void) {
    int tw, th, ox, oy, i, x, y, nb = 0;
    const uint8_t *col = port_voxel_collision(&tw, &th, &ox, &oy);
    uint32_t key = 2166136261u;
    const char *s = NULL;
    sNBoxes = 0;
    free(sOwn);
    sOwn = calloc((size_t)sMapW * sMapH, 1);
    if (!sOwn)
        return;
    for (i = 0; i < tw * th; i++)
        key = (key ^ col[i]) * 16777619u;
    key = (key ^ (uint32_t)tw) * 16777619u;
    for (i = 0; i < (int)(sizeof(kVoxelMaps) / sizeof(kVoxelMaps[0])); i++)
        if (kVoxelMaps[i].key == key)
            s = kVoxelMaps[i].boxes;
    sSteps = s && !strncmp(s, "cave", 4);
    sWhole = sSteps || (s && !strncmp(s, "rock whole", 10));
    sRock = !s ? 0 : sSteps || !strncmp(s, "rock", 4) ? 1 : !strncmp(s, "level", 5) ? 2 : !strncmp(s, "edge", 4) ? 3 : 0;
    if (sRock)
        s = strchr(s, '\n') ? strchr(s, '\n') + 1 : NULL;
    sWalls = sFace = -1;
    if (s && sscanf(s, "walls=%d face=%d", &sWalls, &sFace) >= 1)
        s = strchr(s, '\n') ? strchr(s, '\n') + 1 : NULL;
    while (s && *s && sNBoxes < MAX_BOXES) {
        struct Box *b = &sBoxes[sNBoxes];
        int used = 0, on = 0, gone = 0, paved = 0, ends = 0;
        memset(b, 0, sizeof(*b));
        b->sides = 3, b->wall = -1;
        if (sscanf(s, " %d %d %d %d%n", &b->x0, &b->x1, &b->top, &b->foot, &used) != 4)
            break;
        s += used;
        while (*s && *s != '\n') {
            float a, c;
            int k = 0;
            if (*s == ' ')
                s++;
            else if (sscanf(s, "%f:%f%n", &a, &c, &k) == 2 && k && b->n < MAX_EAVE)
                b->ex[b->n] = a, b->ey[b->n++] = c, s += k;
            else if (sscanf(s, "on=%f%n", &a, &k) == 1 && k)
                b->base = a, on = 1, s += k;
            else if (sscanf(s, "pitch=%f%n", &a, &k) == 1 && k)
                b->pitch = a / 100.0f, s += k;
            else if (sscanf(s, "sides=%f%n", &a, &k) == 1 && k)
                b->sides = (int)a, s += k;
            else if (sscanf(s, "wall=%f%n", &a, &k) == 1 && k)
                b->wall = (int)a, s += k;
            else if (!strncmp(s, "turns", 5))
                b->turns = 1, s += 5;
            else if (!strncmp(s, "fill", 4))
                b->fill = 1, s += 4;
            else if (!strncmp(s, "cut", 3))
                b->cut = 1, s += 3;
            else if (!strncmp(s, "floor", 5))
                b->floor = 1, s += 5;
            else if (!strncmp(s, "ends", 4))
                ends = 1, s += 4;
            else if (!strncmp(s, "paved", 5))
                b->lies = paved = 1, s += 5;
            else if (!strncmp(s, "gone", 4))
                b->lies = gone = 1, s += 4;
            else if (!strncmp(s, "lies", 4))
                b->lies = 1, s += 4;
            else if (sscanf(s, "%f%n", &a, &k) == 1 && k && b->n < MAX_EAVE)
                b->ex[b->n] = (float)b->x0, b->ey[b->n++] = a, s += k;
            else
                break;
        }
        s = strchr(s, '\n');
        s = s ? s + 1 : NULL;
        if (!b->n)
            b->ex[0] = (float)b->x0, b->ey[0] = (float)b->top, b->n = 1;
        b->x0 = b->x0 < 0 ? 0 : b->x0, b->x1 = b->x1 > sMapW ? sMapW : b->x1;
        b->top = b->top < 0 ? 0 : b->top, b->foot = b->foot > sMapH ? sMapH : b->foot;
        if (!on)
            nb = sNBoxes;
        b->over = on;
        b->key = (float)b->foot + b->base;
        for (i = nb; on && i < sNBoxes; i++) { // (its top and sides too: after the front of every box it covers)
            const struct Box *q = &sBoxes[i];
            if (q->x0 < b->x1 && q->x1 > b->x0 && q->top < b->foot && q->foot > b->top && b->key < q->key + 0.36f)
                b->key = q->key + 0.36f;
        }
        for (y = b->top < 16 ? 16 : b->top; paved && y < b->foot; y++)
            for (x = b->x0; x < b->x1; x++)
                sFloor[y * sMapW + x] = sFloor[(y - 16) * sMapW + x];
        if (paved)
            continue;
        for (y = b->top; gone && y < b->foot; y++)
            for (x = b->x0; x < b->x1; x++)
                sAtlas[y * sAtlasW + x] = sTop[y * sMapW + x] = 0;
        if (b->top <= oy + 4 && !ends && (!on || b->base > 0.0f) && !b->lies && !b->cut && b->pitch == 0.0f && b->sides)
            b->deep = oy + 1;
        for (y = b->top; b->floor && y < b->foot; y++)
            for (x = b->x0; x < b->x1; x++)
                if (!(sAtlas[y * sAtlasW + x] >> 24))
                    sAtlas[y * sAtlasW + x] = sBg3Buf[y * sMapW + x];
        if (b->turns) {
            own_turning(b);
            sNBoxes++;
            continue;
        }
        for (y = b->top; y < b->foot; y++)
            for (x = b->x0; x < b->x1; x++)
                if ((sAtlas[y * sAtlasW + x] >> 24) && (!b->cut || (float)y >= eave_at(b, (float)x + 0.5f)))
                    sOwn[y * sMapW + x] = (uint8_t)(b->lies ? b->fill ? 4 : 3 : on ? 2 : 1);
        sNBoxes++;
    }
    for (i = 0; i < sNBoxes; i++) { // a box's outline a column or two past the ones written down: its own too
        struct Box *b = &sBoxes[i];
        int side, k;
        for (side = 0; side < 2 && !b->lies && !b->over && !b->cut; side++)
            for (k = 0; k < EDGE_PX; k++) {
                int cx = side ? b->x1 : b->x0 - 1, past = side ? cx + 2 : cx - 2, n = 0, on = 0;
                if (cx < 0 || cx >= sMapW || past < 0 || past >= sMapW)
                    break;
                for (y = b->top; y < b->foot; y++) {
                    n += (sAtlas[y * sAtlasW + cx] >> 24) && !sOwn[y * sMapW + cx];
                    on += (sAtlas[y * sAtlasW + past] >> 24) && !sOwn[y * sMapW + past];
                }
                if (n <= 3 || n <= on * 2) // nothing, or something else beside it
                    break;
                for (y = b->top; y < b->foot; y++)
                    if ((sAtlas[y * sAtlasW + cx] >> 24) && !sOwn[y * sMapW + cx])
                        sOwn[y * sMapW + cx] = 1;
                if (side)
                    b->x1++;
                else
                    b->x0--;
            }
    }
}

// the tile of the collision map is a box's (more than half of it)
static int box_tile(int px, int py) {
    int i;
    for (i = 0; i < sNBoxes; i++) {
        const struct Box *b = &sBoxes[i];
        int w = (b->x1 < px + 16 ? b->x1 : px + 16) - (b->x0 > px ? b->x0 : px);
        int h = (b->foot < py + 16 ? b->foot : py + 16) - (b->top > py ? b->top : py);
        if (w >= 8 && h >= 8)
            return 1;
    }
    return 0;
}

static int art(int x, int y) {
    return y >= 0 && (sAtlas[y * sAtlasW + x] >> 24) != 0 && !sOwn[y * sMapW + x];
}

// the art a stretch of this kind stands with: a wall's also on the floor layer
static int art_k(int x, int y, int kind) {
    return art(x, y) || (kind == KIND_WALL && y >= 0 && (sBg3[y * sMapW + x] >> 24));
}

// ... and not the black drawn outside a level
static int art_seen(int x, int y, int kind) {
    uint32_t p = !art_k(x, y, kind) ? 0 : art(x, y) ? sAtlas[y * sAtlasW + x] : sBg3[y * sMapW + x];
    return (p & 0xF8F8F8) != 0;
}

// how many of a tile's 256 pixels are standing art (floor: on the floor layer)
static int cell_art(int px, int py, int floor) {
    int x, y, n = 0;
    for (y = py; y < py + 16; y++)
        for (x = px; x < px + 16; x++)
            if (x >= 0 && y >= 0 && x < sMapW && y < sMapH)
                n += floor ? sBg3[y * sMapW + x] >> 24 != 0 : art(x, y);
    return n;
}

static int cmp_pair(const void *a, const void *b) { // (grp, h) by grp, then h
    const int *p = a, *q = b;
    return p[0] != q[0] ? (p[0] < q[0] ? -1 : 1) : p[1] - q[1];
}

// a tile with some of its standing art copied from the floor layer (a cave's wall drawn on both)
static int shared_cell(int px, int py) {
    int x, y;
    for (y = py < 0 ? 0 : py; y < py + 16 && y < sMapH; y++)
        for (x = px < 0 ? 0 : px; x < px + 16 && x < sMapW; x++)
            if ((sBg3[y * sMapW + x] >> 24) && sAtlas[y * sAtlasW + x] == sBg3[y * sMapW + x])
                return 1;
    return 0;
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

// what column x of a room shows in rows y0..y1 - 1 is its side wall's top: standing art, or the floor layer's with the
// colours the column has beside the back wall (line z0 its foot). Else: floor by the wall that no one can walk on.
// -1: nothing is drawn there, or on less than half of it
static int strip_column(int x, int z0, int y0, int y1) {
    int y, k, s, n = 0, m = 0, lit = 0, all = 0, same = 0;
    for (s = 8; s <= 64 && same < 8; s += 8) // (its pattern goes on from beside the back wall, up to 4 tiles further)
        for (y = z0 - 8, same = 0; y < z0; y++)
            if (y >= 0 && y + s < sMapH) {
                uint32_t p = art(x, y) ? sAtlas[y * sAtlasW + x] : sBg3[y * sMapW + x];
                same += p == (art(x, y + s) ? sAtlas[(y + s) * sAtlasW + x] : sBg3[(y + s) * sMapW + x]);
            }
    for (y = y0; y < y1; y += 3) {
        uint32_t p = sBg3[y * sMapW + x];
        all++;
        if (art(x, y)) {
            n++, lit++;
            continue;
        }
        lit += (p & 0xF8F8F8) != 0;
        for (k = z0 - sPlate; p >> 24 && k < z0; k++)
            if (k >= 0 && (art(x, k) ? sAtlas[k * sAtlasW + x] : sBg3[k * sMapW + x]) == p) {
                m++;
                break;
            }
    }
    return lit * 2 < all ? -1 : n * 2 >= all || (same == 8 && (n + m) * 10 >= all * 8);
}

// ... and so do the columns between it and the map's edge it is at (dir: -1 the left one, 1 the right one, 0 neither)
static int side_strip(int x, int dir, int z0, int y0, int y1) {
    int cx, on;
    y0 = y0 < z0 ? z0 : y0, y1 = y1 > sMapH ? sMapH : y1;
    if (y1 - y0 < 8)
        return 0;
    for (cx = x; cx >= 0 && cx < sMapW; cx += dir) {
        on = strip_column(cx, z0, y0, y1);
        if (on < 0 && cx != x)
            break;
        if (on <= 0)
            return 0;
        if (!dir)
            break;
    }
    return 1;
}

static int same_run(struct Run p, struct Run q) {
    return p.a == q.a && p.b == q.b && p.h == q.h && p.grp == q.grp;
}

// ... or one of the same solid, its back line a pixel or two off
static int same_solid(struct Run p, struct Run q) {
    return p.b == q.b && p.grp == q.grp && abs(p.a - q.a) <= 2;
}

// A wall or a counter that runs on under the bottom wall's top (its last rows all alike: no front) ends behind that wall's
// face, not a strip of floor before it; a wall is as high as the room's
static void plate_joins(void) {
    int x, x1, i, k, y, joined = -1; // joined: the last wall's grp
    for (x = 0; x < sMapW && sRail >= 16; x = x1) {
        int n = 0, low, need;
        struct Run r;
        x1 = x + 1;
        for (i = 0; i < sNRun[x] && !(sRuns[x * MAX_RUNS + i].b == sRail - 1 && (sRuns[x * MAX_RUNS + i].grp >> 8) % KINDS != KIND_FLAT); i++)
            ;
        if (i == sNRun[x])
            continue;
        r = sRuns[x * MAX_RUNS + i], low = (r.grp >> 8) % KINDS == KIND_LOW;
        need = r.b - r.a < 40 ? 7 : low ? 4 : 6; // (short: perhaps a box, a bench)
        for (x1 = x; x1 < sMapW; x1++) { // the columns of one solid with one back line
            int same = 0;
            for (k = 0; k < sNRun[x1] && !same_solid(sRuns[x1 * MAX_RUNS + k], r); k++)
                ;
            if (k == sNRun[x1])
                break;
            for (y = sRail - 8; y < sRail; y++)
                same += sAtlas[y * sAtlasW + x1] == sAtlas[(y - 1) * sAtlasW + x1];
            n += same >= need;
        }
        if ((n * 10 < (x1 - x) * 8 || x1 - x < 7) && !(low && !n && joined == r.grp))
            continue;
        for (k = x; k < x1; k++)
            for (i = 0; i < sNRun[k]; i++) {
                struct Run *q = &sRuns[k * MAX_RUNS + i];
                if (!same_solid(*q, r))
                    continue;
                if (!n) { // the floor beside such a wall, drawn on the same layer: no part of it
                    memmove(q, q + 1, (size_t)(sNRun[k] - i - 1) * sizeof(*q));
                    sNRun[k]--;
                } else {
                    q->h = low ? (int16_t)sPlate : q->h;
                    q->b = (int16_t)(q->b + q->h);
                }
                break;
            }
        joined = n ? r.grp : joined;
    }
}

// What hangs on a room's side walls (a notice board seen edge-on) is drawn a few pixels past their tiles: it is at their
// top too, else it would lie on the floor by the wall. And sPlain: the side walls' faces take the back wall's column that
// is most like the others (each row's commonest colour), no furniture's
static void plate_edges(void) {
    static uint32_t *px;
    static int *add, *at, *ft, capPx, capAdd;
    int x, y, i, k, s, na = 0, d;
    if (sMapW > capPx) {
        free(px), free(sPlain), free(at), free(ft);
        px = malloc((size_t)sMapW * sizeof(uint32_t)), sPlain = malloc((size_t)sMapW * sizeof(int));
        at = malloc((size_t)sMapW * sizeof(int)), ft = malloc((size_t)sMapW * sizeof(int));
        capPx = px && sPlain && at && ft ? sMapW : 0;
    }
    if (!capPx)
        return;
    { // the wall where it is seen down to the floor: of the feet of 8 columns or more, the one furthest back
        int foot[64] = {0}, z = -1, h = 0, n = 0, j;
        for (x = 0; x < sMapW; x++)
            for (i = 0, sPlain[x] = 1 << 20; i < sNRun[x]; i++)
                if ((sRuns[x * MAX_RUNS + i].grp >> 8) % KINDS == KIND_WALL && sRuns[x * MAX_RUNS + i].h >= PLATE_MIN)
                    foot[(sRuns[x * MAX_RUNS + i].b >> 4) & 63]++;
        for (k = 63; k >= 0; k--)
            z = foot[k] >= 8 ? k : z;
        for (x = 0; x < sMapW; x++) // (n columns: at[], their foot rows: ft[])
            for (i = 0; i < sNRun[x]; i++) {
                const struct Run *r = &sRuns[x * MAX_RUNS + i];
                if ((r->grp >> 8) % KINDS == KIND_WALL && r->h >= PLATE_MIN && r->b >> 4 == z) {
                    at[n] = x, ft[n++] = r->b, sPlain[x] = 0;
                    h = r->h > h ? r->h : h;
                    break;
                }
            }
        for (k = 0; k < h; k++) { // each row: how many of the columns are not its commonest colour
            uint32_t best = 0;
            int m = 0;
            for (i = 0; i < n; i++) {
                y = ft[i] - k;
                px[i] = y < 0 ? 0 : art(at[i], y) ? sAtlas[y * sAtlasW + at[i]] : sBg3[y * sMapW + at[i]];
            }
            for (i = 0; i < n; i += 3) { // (every third one counted)
                int c = 0;
                for (j = 0; j < n; j++)
                    c += px[j] == px[i];
                if (c > m)
                    m = c, best = px[i];
            }
            for (i = 0; i < n; i++)
                sPlain[at[i]] += px[i] != best;
        }
    }
    if (sMapW * 64 > capAdd) {
        free(add);
        add = malloc((size_t)sMapW * 64 * 3 * sizeof(int));
        capAdd = add ? sMapW * 64 : 0;
    }
    if (!add)
        return;
    for (x = 0; x < sMapW; x++)
        for (i = 0; i < sNRun[x]; i++) {
            const struct Run *r = &sRuns[x * MAX_RUNS + i];
            if ((r->grp >> 8) % KINDS != KIND_FLAT || r->a >= 16)
                continue;
            for (s = -1; s <= 1; s += 2) {
                int nx = x + s, foot = 0;
                if (nx < 0 || nx >= sMapW || solid_any(nx, r->grp))
                    continue;
                for (k = 0; k < sNRun[nx]; k++)
                    if ((sRuns[nx * MAX_RUNS + k].grp >> 8) % KINDS == KIND_WALL && sRuns[nx * MAX_RUNS + k].b + 1 > foot)
                        foot = sRuns[nx * MAX_RUNS + k].b + 1;
                for (d = 1; d <= PLATE_EDGE; d++) {
                    int cx = x + s * d, from = -1;
                    if (cx < 0 || cx >= sMapW)
                        break;
                    for (y = foot; y <= r->b + 1; y++) {
                        int in = y <= r->b, n;
                        for (k = 0; in && k < sNRun[cx]; k++) // (furniture's own)
                            in = y < sRuns[cx * MAX_RUNS + k].a || y > sRuns[cx * MAX_RUNS + k].b;
                        for (n = 0; in && n <= PLATE_EDGE && x + s * (n + 1) >= 0 && x + s * (n + 1) < sMapW &&
                                    art(x + s * (n + 1), y); n++)
                            ;
                        if (in && n >= d && n <= PLATE_EDGE) {
                            from = from < 0 ? y : from;
                            continue;
                        }
                        if (from >= 0 && y - from >= 4 && na < capAdd)
                            add[na * 3] = cx, add[na * 3 + 1] = from, add[na * 3 + 2] = y - 1, na++;
                        from = -1;
                    }
                }
            }
        }
    for (k = 0; k < na; k++) {
        x = add[k * 3];
        if (sNRun[x] < MAX_RUNS) {
            struct Run *r = &sRuns[x * MAX_RUNS + sNRun[x]++];
            memset(r, 0, sizeof(*r));
            r->a = (int16_t)add[k * 3 + 1], r->b = (int16_t)add[k * 3 + 2], r->h = (int16_t)sPlate;
            r->grp = KIND_FLAT * 256 + 255;
        }
    }
}

// the runs of every column, the pixels that stand; sObj: those pixels (the map's size), the actors below
static void find_runs(void) {
    int w = sMapW, h = sMapH, tw, th, ox, oy, x, W = w > PORT_WIDE_W ? w : PORT_WIDE_W, H = h * 2 + 2 + ACTOR_ROWS + GBA_H;
    const uint8_t *col0 = port_voxel_collision(&tw, &th, &ox, &oy);
    static uint8_t *col; // a copy: the drawing fills a notch in a room's back wall (the game's map is not changed)
    static int capCol;
    static int *comp, capComp, *hs, capHs, *grpSpill, capSpill;
    int ncomp = 0, i;
    read_boxes();
    if (sRunsW != w || !sRuns) {
        free(sRuns), free(sNRun);
        sRuns = malloc((size_t)w * MAX_RUNS * sizeof(struct Run));
        sNRun = malloc((size_t)w * sizeof(int));
        sRunsW = sRuns && sNRun ? w : 0;
    }
    free(sStand);
    sStand = calloc((size_t)w * h, 1);
    if (sRunsW)
        memset(sNRun, 0, (size_t)w * sizeof(int)); // (given up below, out of memory: nothing stands)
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
    if (!sRunsW || !sStand || !sObj || !comp || !col || !sOwn)
        return;
    for (i = 0; i < tw * th; i++) // water (3: a river, the sea, a pool) is floor, nothing stands on it
        col[i] = col0[i] == COL_WATER || (sNBoxes && box_tile(ox + i % tw * 16, oy + i / tw * 16)) ? 0 : col0[i];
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
    // a blocked cell drawn on the floor layer alone between cells of its row that stand (a ceiling's plain squares):
    // it stands with them, else it would be a hole down to the floor
    for (i = 0; i < tw * th; i++) {
        int cx = i % tw, cy = i / tw, s, k, hits = 0;
        if (!col[i] || cy == 0 || cy == th - 1 || cell_art(ox + cx * 16, oy + cy * 16, 0) ||
            !cell_art(ox + cx * 16, oy + cy * 16, 1))
            continue;
        for (s = -1; s <= 1; s += 2)
            for (k = 1; k <= GAP_W; k++) {
                int nx = cx + s * k;
                if (nx < 0 || nx >= tw || !col[cy * tw + nx])
                    break;
                if (cell_art(ox + nx * 16, oy + cy * 16, 0) == 256) {
                    hits++;
                    break;
                }
            }
        if (hits == 2)
            sCell[sNCell < MAX_CELLS ? sNCell++ : 0] = i;
    }
    while (sNCell > 0) { // (after the search: a filled cell does not vouch for the next)
        int px = ox + sCell[--sNCell] % tw * 16, py = oy + sCell[sNCell] / tw * 16, y;
        for (y = py; y < py + 16 && y < h; y++)
            for (x = px; x < px + 16 && x < w; x++)
                if (!sOwn[y * w + x]) // (a box's art stays its own)
                    sAtlas[y * sAtlasW + x] = sBg3[y * w + x];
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
        if (sRock == 1) { // a cave's wall is any object that is not a full box, or with a cell on the floor layer alone
            for (i = 0; i < tw * th; i++)
                if (comp[i] >= 0 && !cell_art(ox + i % tw * 16, oy + i / tw * 16, 0))
                    sRect[comp[i]] = 0;
            for (i = 0; i < tw * th; i++) {
                int px = ox + i % tw * 16, py = oy + i / tw * 16, y;
                if (comp[i] < 0 || sRect[comp[i]])
                    continue;
                for (y = py < 0 ? 0 : py; y < py + 16 && y < h; y++)
                    for (x = px < 0 ? 0 : px; x < px + 16 && x < w; x++)
                        if (!(sAtlas[y * sAtlasW + x] >> 24))
                            sAtlas[y * sAtlasW + x] = sBg3[y * w + x];
            }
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
        sRoom = walls * 2 >= tw && !sWhole;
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
        { // the back wall's height: the middle of its columns', from the first row that is not the black above it
            int at[128] = {0}, m = 0, y, sum = 0;
            for (x = ox < 0 ? 0 : ox; x < w && x < ox + tw * 16; x++) {
                int foot = oy + sWallMode * 16;
                if (wallZ[(x - ox) / 16] != sWallMode)
                    continue;
                for (y = 0; y < foot && !art_seen(x, y, KIND_WALL); y++)
                    ;
                y = foot - y - WALL_T;
                if (y > 0)
                    at[y > 127 ? 127 : y]++, m++;
            }
            for (y = 0, sPlate = 0; sRoom && y < 128 && m > 0 && !sPlate; y++)
                if ((sum += at[y]) * 2 >= m)
                    sPlate = y;
            sPlate = sWalls >= 0 ? (sRoom ? sWalls : 0) : sPlate < PLATE_MIN || sPlate > PLATE_MAX ? 0 : sPlate;
            memset(at, 0, sizeof(at)); // ... and the bottom wall's usual depth: what is on it (a pot) stands before it
            for (cx = 0, sFootMode = 0; cx < tw; cx++) {
                int n = 0;
                while (n < th && col[(th - 1 - n) * tw + cx])
                    n++;
                if (n > 0 && n < th && n < 128)
                    at[n]++;
            }
            for (y = 1; y < 128; y++)
                if (at[y] > at[sFootMode])
                    sFootMode = y;
            { // ... and the row its top starts at (its rail may be drawn on the free tile over it)
                int best = 0, z = oy + (th - sFootMode) * 16;
                memset(at, 0, sizeof(at));
                for (x = ox < 0 ? 0 : ox; x < w && x < ox + tw * 16; x++) {
                    cx = (x - ox) / 16;
                    if (!sFootMode || !col[(th - sFootMode) * tw + cx] || (sFootMode < th && col[(th - sFootMode - 1) * tw + cx]))
                        continue;
                    for (y = z; y > 0 && z - y < 40 && art(x, y - 1); y--)
                        ;
                    if (z - y < 40 && ++at[z - y] > at[best])
                        best = z - y;
                }
                sRail = z - best;
            }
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
    for (i = 0; i < tw && sPlate; i++) { // the way out in a side wall is open; the bottom row under a door is the door's
        int cy;
        for (cy = 1; cy < th - 2 && (i == 0 || i == tw - 1); cy++)
            if (col0[cy * tw + i] == 2)
                col[cy * tw + i] = 0;
        if (sFootMode > 1 && !col[(th - 1) * tw + i] && col[(th - 2) * tw + i])
            col[(th - 1) * tw + i] = 1, comp[(th - 1) * tw + i] = comp[(th - 2) * tw + i];
    }
    // every stretch of every column: its art, its kind, the height it would have alone
    for (x = 0; x < w; x++) {
        struct Run *rs = &sRuns[x * MAX_RUNS];
        int n = 0, t = th - 1, cx = x < ox ? tw : (x - ox) / 16; // the map's origin: a narrow room is centred
        while (t >= 0 && n < MAX_RUNS) { // bottom up
            int t1, zt, zb, y, limit, kind, a = -1, b = -1, hh, strip, side;
            if (cx >= tw || !col[t * tw + cx]) {
                t--;
                continue;
            }
            for (t1 = t; t >= 0 && col[t * tw + cx]; t--)
                ;
            side = cx == 0 || (cx == 1 && t < 0 && t1 < th - 1) ? -1 : cx == tw - 1 || (cx == tw - 2 && t < 0 && t1 < th - 1) ? 1 : 0;
            strip = sPlate && (side || (t < 0 && t1 == th - 1)) &&
                    side_strip(x, side, oy + sWallMode * 16, oy + (t + 1) * 16, t1 == th - 1 ? sRail : oy + (t1 + 1) * 16 - sPlate); // (cut by a door: its front is no top)
            if (strip && side && cx > 0 && cx < tw - 1) // a tile in from the map's edge: only by the black outside
                strip = strip_column(ox + (side < 0 ? 12 : (tw - 1) * 16 + 4), oy + sWallMode * 16, oy + sWallMode * 16, oy + (t1 + 1) * 16 - sPlate) < 0;
            if (sRoom && sWallMode > 0 && t < 0 && t1 < th - 1 && t1 + 1 > sWallMode && !strip)
                t = sWallMode - 1; // in front of the back wall: an object of its own (the wall: the next stretch)
            if (t < 0 && t1 == th - 1 && sWallZ[cx] <= -1000 && !sWhole && !sPlate) { // a side wall: its top part stands with the back wall
                t1 = -1000 - sWallZ[cx] - 1;
                if (sWallMode > 0 && t1 + 1 > sWallMode) // no deeper than the back wall usually is
                    t1 = sWallMode - 1;
                t = -1;
            }
            if (sPlate && t1 == th - 1 && t1 - t > sFootMode && !strip)
                t = t1 - sFootMode;
            zt = oy + (t + 1) * 16, zb = oy + (t1 + 1) * 16;
            zb = zb > h ? h : zb;
            if (sPlate && t1 == th - 1 - sFootMode && t1 + 1 < th && col[(t1 + 1) * tw + cx] && zb > sRail) // on the bottom wall
                zb = sRail > zt ? sRail : zb;
            kind = t < 0 ? (t1 == th - 1 ? KIND_FLAT : KIND_WALL) : KIND_OBJECT;
            if ((kind == KIND_WALL && !sRoom) || (kind == KIND_FLAT && sWhole)) // outdoors, a cave: the map's top edge cuts an object, not a wall
                kind = KIND_OBJECT;
            if (kind == KIND_OBJECT && sRoom && t1 == th - 1)
                kind = KIND_FLAT; // a room's bottom wall
            if (strip && side && t1 + 1 > sWallMode)
                kind = KIND_FLAT; // a side wall cut by a door
            if (kind == KIND_OBJECT && t1 - t > NARROW_D) { // a wall running back: narrow on most of its rows
                int k, narrow = 0, wide = 0;
                for (k = t + 1; k <= t1; k++) {
                    int l = cx, r = cx;
                    while (l > 0 && col[k * tw + l - 1])
                        l--;
                    while (r < tw - 1 && col[k * tw + r + 1])
                        r++;
                    narrow += r - l + 1 <= NARROW_W;
                    wide = r - l + 1;
                }
                if (narrow * 2 > t1 - t && !(sRect[comp[t1 * tw + cx]] && wide >= t1 - t)) // (square: a tree in its pot)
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
            if (sPlate && kind == KIND_FLAT && t >= 0 && t == th - 1 - sFootMode && col[t * tw + cx])
                limit = sRail; // (something stands on it)
            if (kind == KIND_WALL || (kind == KIND_FLAT && t < 0))
                limit = 0; // the map's top edge cuts a back wall: all of it from there
            else if (kind == KIND_LOW || (kind == KIND_OBJECT && !sRect[comp[t1 * tw + cx]]))
                limit = limit > zt - RIM_MAX ? limit : zt - RIM_MAX; // terrain, walls running back: their rim, no crown
            for (y = zb - 1; y >= zt; y--)
                if (art_k(x, y, kind) || (sPlate && kind == KIND_FLAT && art_k(x, y, KIND_WALL))) { // (a door)
                    a = y;
                    b = b < 0 ? y : b;
                }
            if (a < 0)
                continue;
            while (a - 1 >= limit && (art_k(x, a - 1, kind) || (a - 2 >= limit && art_k(x, a - 2, kind)) ||
                                      (a - 3 >= limit && art_k(x, a - 3, kind))))
                a -= art_k(x, a - 1, kind) ? 1 : art_k(x, a - 2, kind) ? 2 : 3;
            if (sPlate && kind == KIND_FLAT && t >= 0 && t1 == th - 1 && a < sRail - 8 && zt > sRail - 8 && !strip)
                a = sRail; // (a bench drawn down to it is not the bottom wall's)
            if (sPlate && (kind == KIND_WALL || kind == KIND_FLAT)) { // the black above a wall or beside it is not its
                while (a < zb && !art_seen(x, a, KIND_WALL))
                    a++;
                if (a >= zb)
                    continue;
            }
            if (kind == KIND_FLAT)
                hh = 0;
            else if (kind == KIND_WALL) {
                for (y = a; y < zb && !art_seen(x, y, kind); y++)
                    ; // (black above it is no wall)
                hh = zb - (y < zb ? y : a) - WALL_T;
                hh = sWalls > 0 && hh > sWalls ? sWalls : hh; // (what is drawn above that lies on top: a ceiling)
            }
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
                if ((kind == KIND_OBJECT || kind == KIND_LOW) && art(x, zb - 1) && !(sPlate && zb == sRail)) { // gaps of 2 rows go on
                    int k2, last = -1;
                    for (k2 = 0; k2 < SPILL_MAX + 4 * sWhole && zb + k2 < h; k2++)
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
    { // the art below the edge raised a group's height with its foot: the groups near the object's main one (the one
      // with the most columns) take its final height, as before, so a roof has no step over a doorway
        static int *mg, capMg; // per object and kind: its main group, that group's columns, its height
        int keys = ncomp * KINDS, m = 0, k, j;
        if (keys * 3 > capMg) {
            free(mg);
            mg = malloc((size_t)keys * 3 * sizeof(int));
            capMg = mg ? keys * 3 : 0;
        }
        if (!mg && keys)
            return;
        for (k = 0; k < keys * 3; k++)
            mg[k] = 0;
        for (x = 0; x < w; x++)
            m += sNRun[x];
        for (k = 0; k < m; k = j) { // (hs: the groups in order)
            int *q = &mg[(hs[k * 2] >> 8) * 3];
            for (j = k; j < m && hs[j * 2] == hs[k * 2]; j++)
                ;
            if (j - k > q[1])
                q[0] = hs[k * 2], q[1] = j - k;
        }
        for (x = 0; x < w; x++)
            for (i = 0; i < sNRun[x]; i++)
                if (sRuns[x * MAX_RUNS + i].grp == mg[(sRuns[x * MAX_RUNS + i].grp >> 8) * 3] &&
                    sRuns[x * MAX_RUNS + i].h > mg[(sRuns[x * MAX_RUNS + i].grp >> 8) * 3 + 2])
                    mg[(sRuns[x * MAX_RUNS + i].grp >> 8) * 3 + 2] = sRuns[x * MAX_RUNS + i].h;
        for (x = 0; x < w; x++)
            for (i = 0; i < sNRun[x]; i++) {
                struct Run *r = &sRuns[x * MAX_RUNS + i];
                const int *q = &mg[(r->grp >> 8) * 3];
                int d = (r->grp & 255) - (q[0] & 255), full = r->b + 1 - r->a;
                if (r->h > 0 && q[2] > r->h && d >= -FOOT_NEAR && d <= FOOT_NEAR)
                    r->h = (int16_t)(q[2] > full ? full : q[2]);
            }
    }
    if (sRock && sRock != 3) { // terrain is one level: its stretches across and running back take the height of the one with the most columns
        static int *lv, capLv; // per object: that many columns, the height
        int k, j, m = 0;
        if (ncomp * 2 > capLv) {
            free(lv);
            lv = malloc((size_t)ncomp * 2 * sizeof(int));
            capLv = lv ? ncomp * 2 : 0;
        }
        if (!lv && ncomp)
            return;
        for (k = 0; k < ncomp * 2; k++)
            lv[k] = 0;
        for (x = 0; x < w; x++)
            m += sNRun[x];
        for (k = 0; k < m; k = j) { // (hs: the groups in order)
            int c = (hs[k * 2] >> 8) / KINDS, kind = (hs[k * 2] >> 8) % KINDS;
            for (j = k; j < m && hs[j * 2] == hs[k * 2]; j++)
                ;
            if (sRect[c] || (kind != KIND_OBJECT && kind != KIND_LOW) || j - k <= lv[c * 2])
                continue;
            lv[c * 2] = j - k, lv[c * 2 + 1] = 0; // the group's height: its tallest column's (an edge may be cut short)
            for (x = 0; x < w; x++)
                for (i = 0; i < sNRun[x]; i++)
                    if (sRuns[x * MAX_RUNS + i].grp == hs[k * 2] && sRuns[x * MAX_RUNS + i].h > lv[c * 2 + 1])
                        lv[c * 2 + 1] = sRuns[x * MAX_RUNS + i].h;
        }
        for (x = 0; x < w; x++)
            for (i = 0; i < sNRun[x]; i++) {
                struct Run *r = &sRuns[x * MAX_RUNS + i];
                int kind = (r->grp >> 8) % KINDS, c = (r->grp >> 8) / KINDS, full = r->b + 1 - r->a;
                if (r->h > 0 && !sRect[c] && (kind == KIND_OBJECT || kind == KIND_LOW) && lv[c * 2 + 1] > 0)
                    r->h = (int16_t)(lv[c * 2 + 1] > full ? full : lv[c * 2 + 1]);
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
    for (x = 0; x < w && sPlate; x++) // a room's side and bottom walls: their tops as high as the back wall's
        for (i = 0; i < sNRun[x]; i++)
            if ((sRuns[x * MAX_RUNS + i].grp >> 8) % KINDS == KIND_FLAT)
                sRuns[x * MAX_RUNS + i].h = (int16_t)sPlate;
    if (sPlate)
        plate_joins(), plate_edges();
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
                int kind = (r->grp >> 8) % KINDS;
                if (r->h <= 0 || (kind != KIND_LOW && (kind != KIND_OBJECT || !sRect[(r->grp >> 8) / KINDS])))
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
    sNRim = 0;
    if (sWhole) { // natural rock's outline past its tiles, pixel by pixel from the wall outwards
        int s, d, y;
        for (x = 0; x < w; x++)
            for (i = 0; i < sNRun[x]; i++) {
                const struct Run r = sRuns[x * MAX_RUNS + i];
                if (r.h <= 0 || sRect[(r.grp >> 8) / KINDS])
                    continue;
                for (s = -1; s <= 1; s += 2)
                    for (d = 1; d <= RIM_W && x + s * d >= 0 && x + s * d < w; d++) {
                        int cx = x + s * d, from = -1, any = 0;
                        for (y = r.a; y <= r.b + 1; y++) {
                            int in = y <= r.b && art(cx, y) && !sStand[y * w + cx], k;
                            for (k = 0; in && k < sNRun[cx]; k++) // (another wall's own)
                                in = y < sRuns[cx * MAX_RUNS + k].a || y > sRuns[cx * MAX_RUNS + k].b;
                            if (in && !(d == 1 ? art(x, y) : sStand[y * w + cx - s] == 4))
                                in = 0; // not joined to the wall
                            if (in) {
                                from = from < 0 ? y : from;
                                continue;
                            }
                            if (from >= 0 && grow((void **)&sRim, &sCapRim, sNRim + 1, sizeof(struct Rim))) {
                                struct Rim *q = &sRim[sNRim++];
                                q->x = (int16_t)cx, q->a = (int16_t)from, q->b = (int16_t)(y - 1);
                                q->foot = (int16_t)(r.b + 1), q->h = r.h, any = 1;
                                for (k = from; k < y; k++)
                                    sStand[k * w + cx] = 4;
                            }
                            from = -1;
                        }
                        if (!any)
                            break;
                    }
            }
        for (i = 0; i < w * h; i++)
            sStand[i] = sStand[i] == 4 ? 3 : sStand[i];
    }
    static int8_t *shared; // per tile: shared_cell (-1: not asked yet)
    static int capShared;
    if (tw * th > capShared) {
        free(shared);
        shared = malloc((size_t)tw * th);
        capShared = shared ? tw * th : 0;
    }
    if (shared)
        memset(shared, -1, (size_t)tw * th);
    for (x = 0; x < w; x++) // what stands: the art of every run with a height
        for (i = 0; i < sNRun[x]; i++) {
            const struct Run *r = &sRuns[x * MAX_RUNS + i];
            int y, kind = (r->grp >> 8) % KINDS;
            if (r->h <= 0)
                continue;
            for (y = r->a; y <= r->b; y++)
                if (art_k(x, y, kind) || (sPlate && kind == KIND_FLAT && art_k(x, y, KIND_WALL))) {
                    int terrain = sRock && sRock != 3 && kind != KIND_WALL && !sRect[(r->grp >> 8) / KINDS];
                    if (terrain && sRock == 1) {
                        int cx = x - ox, cy = y - oy;
                        int8_t *q = shared && cx >= 0 && cy >= 0 && cx < tw * 16 && cy < th * 16 ? &shared[cy / 16 * tw + cx / 16] : NULL;
                        if (!q)
                            terrain = shared_cell(x - cx % 16, y - cy % 16);
                        else
                            terrain = *q < 0 ? (*q = (int8_t)shared_cell(x - cx % 16, y - cy % 16)) : *q;
                    }
                    // 3, terrain: the floor layer under it is not the ground
                    sStand[y * w + x] = (uint8_t)(terrain ? 3 : 1 + ((kind == KIND_WALL || kind == KIND_FLAT) && !art(x, y)));
                }
        }
    if (getenv("MB_VOXEL_DUMP")) { // tests (tools/native/voxel_report.py): the map, its collision and its runs
        static int nth; // ("%d" in the name: every time they are found, so an animation's frames too)
        char path[512];
        snprintf(path, sizeof(path), getenv("MB_VOXEL_DUMP"), nth++);
        FILE *f = fopen(path, "wb");
        if (f) {
            int32_t hd[6] = {w, h, tw, th, ox, oy};
            fwrite(hd, 4, 6, f);
            fwrite(col0, 1, (size_t)tw * th, f);
            fwrite(sAtlas, 4, (size_t)w * h, f);
            fwrite(sNRun, sizeof(int), (size_t)w, f);
            fwrite(sRuns, sizeof(struct Run), (size_t)w * MAX_RUNS, f);
            fwrite(sTop, 4, (size_t)w * h, f); // BG1 alone (read_layers leaves it there)
            fwrite(sBg3Buf, 4, (size_t)w * h, f); // the floor layer (tools/native/voxel_view.c draws from the dump)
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
        // the boxes' art: what stands on or before another one in the copy below (h + 1 rows down), the one behind
        // it closed with its own art beside the hole
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                int own = sOwn[y * w + x], d;
                uint32_t p = sAtlas[y * sAtlasW + x];
                if (own == 2)
                    sObj[(y + h + 1) * sObjW + x] = p;
                if (own == 4) { // painted on the ground, and the box closes over it
                    for (d = 1, p = 0; d < 9 && !p; d++)
                        if (x - d >= 0 && sOwn[y * w + x - d] == 1)
                            p = sAtlas[y * sAtlasW + x - d];
                        else if (x + d < w && sOwn[y * w + x + d] == 1)
                            p = sAtlas[y * sAtlasW + x + d];
                    if (p)
                        sObj[y * sObjW + x] = p;
                }
                for (d = 1; own == 2 && d < 128; d++) {
                    if (x - d >= 0 && sOwn[y * w + x - d] == 1 && !(p = 0))
                        p = sAtlas[y * sAtlasW + x - d];
                    else if (x + d < w && sOwn[y * w + x + d] == 1 && !(p = 0))
                        p = sAtlas[y * sAtlasW + x + d];
                    else
                        continue;
                    own = 1;
                }
                if (own == 1)
                    sObj[y * sObjW + x] = p;
                if (own == 1 || own == 2)
                    sStand[y * w + x] = 1;
            }
    }
}

// a side's picture: the front's column nearest the edge x (inward: step) with the most art, not one with holes
static float side_column(int x, int step, struct Run r) {
    int i, best = x, most = -1, edge = 0, y0;
    for (y0 = r.b + 1 - r.h; y0 <= r.b; y0++) // the edge itself with holes (foliage, a round corner): no side, or it shows as a frame
        edge += sStand[y0 * sMapW + x] != 0;
    if (edge * 10 < r.h * (sRock || sWhole ? 6 : 8)) // (rock is ragged, and without its side the ground shows)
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
            if ((s ? right : left) && (s ? sx < sTx : sx > sTx)) // the one the camera sees
                piece(foot - 0.2f, c, uv, SIDE_SHADE);
        }
    }
}

// a cave's wall steps back at the edge of column x (s: 1 its right, 0 its left): the face between its front and the one
// further back in the next column, in the wall's own rock. Without it the ground behind shows through the step
static void step_side(int x, int s, struct Run r) {
    int nx = s ? x + 1 : x - 1, j, best = -1, u, n;
    float sx = s ? (float)(x + 1) : (float)x, foot = (float)(r.b + 1), hh = (float)r.h, z;
    if (!sSteps || nx < 0 || nx >= sMapW || sRect[(r.grp >> 8) / KINDS] || (s ? sx >= sTx : sx <= sTx))
        return;
    for (j = 0; j < sNRun[nx]; j++) {
        struct Run q = sRuns[nx * MAX_RUNS + j];
        if (q.a <= r.b && q.b >= r.b - 3) // the next column goes on past this front
            return;
        if (q.h == r.h && q.b < r.b && q.b >= r.a && (q.grp >> 8) / KINDS == (r.grp >> 8) / KINDS && q.b > best)
            best = q.b;
    }
    if (best < 0 || r.b - best > 20) // (further back than a tile: a wall running back, drawn with its own side)
        return;
    for (n = 0, u = x; n < r.b - best && u >= 0 && u < sMapW && sStand[(r.b - r.h / 2) * sMapW + u]; u += s ? -1 : 1)
        n++; // the front's columns next to the edge, as many as the step is deep
    if (n < 4)
        return;
    for (z = foot, j = 0; z > (float)(best + 1); z -= (float)n, j ^= 1) { // fewer: again, turned round
        float back = z - (float)n < (float)(best + 1) ? (float)(best + 1) : z - (float)n, d = s ? -1.0f : 1.0f;
        float u0 = j ? sx + d * (float)n : sx, u1 = u0 + (j ? -d : d) * (z - back);
        const float c[4][3] = {{sx, hh, back}, {sx, hh, z}, {sx, 0, z}, {sx, 0, back}};
        const float uv[4][2] = {{u1, foot - hh}, {u0, foot - hh}, {u0, foot}, {u1, foot}};
        piece(foot - 0.2f, c, uv, SIDE_SHADE);
    }
}

// A room's side and bottom walls, seen from above: their art is their top, as high as the back wall (a row v of it is
// the map line v + h there). Columns x0..x1 with the same run; the face of a side wall towards the room is the back
// wall's column beside it, run on to the front
static void plate(int x0, int x1, struct Run r) {
    float hh = (float)r.h, fx0 = (float)x0 - SEAM, fx1 = (float)(x1 + 1) + SEAM;
    float u0 = (float)x0 + 0.02f, u1 = (float)(x1 + 1) - 0.02f; // (its own columns only: the next one's art is not its)
    int y, s, i, k, cut = (r.grp & 255) != 255 && r.b < sRail; // cut: it ends at a door, its last rows are its front
    if (cut) {
        card((float)(r.b + 1), fx0, fx1, (float)(r.b + 1), hh, u0, u1, (float)(r.b + 1 - r.h), 255);
        r.b -= r.h;
    }
    for (y = r.a; y <= r.b; y = (y | 7) + 1) { // (the same strips in every column, no step between two)
        float v0 = (float)y, v1 = (float)((y | 7) + 1 > r.b + 1 ? r.b + 1 : (y | 7) + 1);
        const float c[4][3] = {{fx0, hh, v0 + hh}, {fx1, hh, v0 + hh}, {fx1, hh, v1 + hh}, {fx0, hh, v1 + hh}};
        const float uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
        piece(v1 + hh - 0.3f, c, uv, 255);
    }
    for (s = 0; s < 2; s++) {
        int step = s ? 1 : -1, nx = s ? x1 + 1 : x0 - 1, z0 = r.a + r.h, z1 = r.b + 1 + r.h, u = -1, uy0 = 0, uy1 = 0, plain = 1 << 20;
        float sx = (float)(s ? x1 + 1 : x0), in = sx + (s ? SEAM : -SEAM), v0, v1; // (in: over the floor's edge)
        if (nx < 0 || nx >= sMapW || (s ? sx >= sTx : sx <= sTx))
            continue;
        for (i = 0; i < sNRun[nx]; i++) { // the floor beside it: from the back wall's foot to the bottom wall
            const struct Run *q = &sRuns[nx * MAX_RUNS + i];
            int kind = (q->grp >> 8) % KINDS;
            if (kind == KIND_WALL && q->b + 1 > z0)
                z0 = q->b + 1;
            if (kind == KIND_FLAT && q->a + q->h < z1)
                z1 = q->a + q->h;
        }
        if (z1 > sRail + r.h) // (beside a door in the bottom wall: none)
            z1 = sRail + r.h;
        if (z1 - z0 < 2)
            continue;
        for (k = 0; k < 240 && sPlain; k++) { // the plainest column, a near one if two are as plain
            int cx = nx + step * k;
            for (i = 0; cx >= 0 && cx < sMapW && i < sNRun[cx]; i++) {
                const struct Run *q = &sRuns[cx * MAX_RUNS + i];
                if ((q->grp >> 8) % KINDS == KIND_WALL && (sFace >= 0 ? cx == sFace : sPlain[cx] < plain))
                    plain = sPlain[cx], u = cx, uy0 = q->b + 1 - q->h, uy1 = q->b;
            }
        }
        if (u < 0)
            continue;
        v0 = (float)uy0, v1 = (float)(uy1 + 1);
        side_rows(u, uy0, uy1, &v0, &v1);
        for (y = z0; y < z1; y += 16) {
            float a = (float)y, b = (float)(y + 16 > z1 ? z1 : y + 16);
            const float c[4][3] = {{sx, hh, a}, {sx, hh, b}, {in, 0, b}, {in, 0, a}};
            const float uv[4][2] = {{u + .5f, v0}, {u + .5f, v0}, {u + .5f, v1}, {u + .5f, v1}};
            piece((float)z0 - 0.2f, c, uv, PLATE_SHADE);
        }
    }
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

// how much of column x of a box's front is art (0..1), and its first art row
static float box_front(const struct Box *b, int x, int dv) {
    int y, n = 0, e = (int)eave_at(b, (float)x + 0.5f);
    for (y = e; y < b->foot; y++)
        n += sObj[(y + dv) * sObjW + x] >> 24 != 0;
    return b->foot > e ? (float)n / (float)(b->foot - e) : 0.0f;
}

// a piece of a box's top (across: corners 0 and 1 its back, 2 and 3 its front) or side (0 and 3 its back). A wall running
// back (narrow, long) is drawn in strips, each in its own place in the order: what stands between it and the camera covers it
static void box_piece(const struct Box *b, float off, const float c[4][3], const float uv[4][2], int across, uint8_t shade) {
    float z0 = c[0][2] < c[1][2] ? c[0][2] : c[1][2], z1 = c[2][2];
    int n = (int)ceilf((z1 - z0) / 16.0f), i, j, k;
    if (b->over || b->x1 - b->x0 > WALL_NARROW || b->foot + b->base - z0 < 32.0f || n < 1) {
        piece(b->key + off, c, uv, shade);
        return;
    }
    for (i = 0; i < n; i++) {
        float q[4][3], quv[4][2], t0 = (float)i / n, t1 = (float)(i + 1) / n;
        for (j = 0; j < 4; j++) {
            int back = across ? 3 - j : j ^ 1, isBack = across ? j < 2 : j == 0 || j == 3; // the corner facing it
            int bk = isBack ? j : back, fr = isBack ? back : j;
            float t = isBack ? t0 : t1;
            for (k = 0; k < 3; k++)
                q[j][k] = c[bk][k] * (1 - t) + c[fr][k] * t;
            for (k = 0; k < 2; k++)
                quv[j][k] = uv[bk][k] * (1 - t) + uv[fr][k] * t;
        }
        piece(z0 + (z1 - z0) * t1 + off, q, quv, shade);
    }
}

static void draw_box(const struct Box *b) {
    int i, s, dv = b->over ? sMapH + 1 : 0;
    float z = (float)b->foot + b->base, d = (float)dv, foot = (float)b->foot, top = (float)b->top;
    if (b->lies)
        return;
    for (i = 0; i < b->n; i++) { // a stretch between two points of the eave (after the last: level to the edge)
        float xa = i ? b->ex[i] : (float)b->x0, xb = i + 1 < b->n ? b->ex[i + 1] : (float)b->x1;
        float ea, eb, ha, hb, ra, rb, da, db;
        xa = xa < (float)b->x0 ? (float)b->x0 : xa, xb = xb > (float)b->x1 ? (float)b->x1 : xb;
        if (xb <= xa)
            continue;
        ea = eave_at(b, xa), eb = eave_at(b, xb);
        ha = b->base + foot - ea, hb = b->base + foot - eb; // the eave's height
        ra = ha + (ea - top) * b->pitch, rb = hb + (eb - top) * b->pitch; // the roof's back edge
        da = top + ra, db = top + rb;                                     // ... and its line on the map
        {
            const float c[4][3] = {{xa, ha, z}, {xb, hb, z}, {xb, b->base, z}, {xa, b->base, z}};
            const float uv[4][2] = {{xa, ea + d}, {xb, eb + d}, {xb, foot + d}, {xa, foot + d}};
            piece(b->key, c, uv, 255);
        }
        if (!b->cut && (ea > top || eb > top)) {
            const float c[4][3] = {{xa, ra, da}, {xb, rb, db}, {xb, hb, z}, {xa, ha, z}};
            const float uv[4][2] = {{xa, top + d}, {xb, top + d}, {xb, eb + d}, {xa, ea + d}};
            box_piece(b, -0.3f, c, uv, 1, 255);
        }
        if (b->deep) { // the roof goes on to the map's edge: its last rows mirrored, then the last of these run on
            float at = top, lim = (ea < eb ? ea : eb) - top, n = lim > ROOF_ON ? ROOF_ON : lim, end = (float)(b->deep - 1);
            int first = 1;
            for (; n >= 1.0f && at + (ha < hb ? ha : hb) > end; at -= n, first = 0) {
                float v0 = top + n - 0.5f, v1 = first ? top : v0;
                const float c[4][3] = {{xa, ha, at - n + ha}, {xb, hb, at - n + hb}, {xb, hb, at + hb}, {xa, ha, at + ha}};
                const float uv[4][2] = {{xa, v0 + d}, {xb, v0 + d}, {xb, v1 + d}, {xa, v1 + d}};
                box_piece(b, -0.31f, c, uv, 1, 255);
            }
        }
    }
    for (s = 0; s < 2; s++) { // the sides, at the wall's edge (the roof may reach past it)
        int step = s ? -1 : 1, x = s ? b->x1 - 1 : b->x0, k, u, y0, y1, a;
        float sx, h, r, back, v0, v1, before = 0.0f;
        int edge = x;
        if (b->cut || !(b->sides & (1 << s)))
            continue;
        while (x >= b->x0 && x < b->x1 && box_front(b, x, dv) < 0.7f)
            x += step;
        if (x < b->x0 || x >= b->x1)
            continue;
        sx = (float)(s ? x + 1 : x);
        if (s ? sx >= sTx : sx <= sTx) // the camera does not see it
            continue;
        for (u = x + 2 * step, k = 0; k < 8 && u > b->x0 && u < b->x1 - 1 && box_front(b, u, dv) < 0.95f; k++)
            u += step; // past the outline, a column without holes
        if (k == 8 || u <= b->x0 || u >= b->x1 - 1)
            u = x;
        if (b->wall >= 0)
            u = s ? b->x0 + b->x1 - 1 - b->wall : b->wall;
        y0 = (int)(eave_at(b, (float)x + 0.5f) + 0.5f), y1 = b->foot - 1;
        k = x + 2 * step < b->x0 || x + 2 * step >= b->x1 ? x : x + 2 * step; // past the outline
        for (a = b->top; a < y0 && !(sObj[(a + dv) * sObjW + k] >> 24); a++)
            ; // the roof's back edge in this column
        h = b->base + foot - (float)y0, r = h + (float)(y0 - a) * b->pitch, back = b->deep ? (float)(b->deep - 1) : (float)a + r;
        for (k = 0; k < sNBoxes; k++) { // the box next to it, as tall: the side shows only past that one's front
            const struct Box *q = &sBoxes[k];
            int nx = s ? x + 2 : x - 2;
            float qe = eave_at(q, (float)nx), qz = (float)q->foot + q->base;
            float qb = q->deep ? (float)(q->deep - 1) : qz - (qe - (float)q->top);
            int qx = s ? q->x0 : q->x1 - 1;
            if (q == b || q->lies || q->base != b->base || nx < q->x0 || nx >= q->x1)
                continue;
            while (qx >= q->x0 && qx < q->x1 && box_front(q, qx, q->over ? sMapH + 1 : 0) < 0.7f)
                qx -= step;
            if ((s ? qx - x : x - qx) > 2 && qx >= q->x0 && qx < q->x1) // roofs that meet over a gap between the walls
                before = -0.12f; // (drawn before that one's roof and front, which hide all but the gap)
            else if (q->base + (float)q->foot - qe >= h - 4.0f && qb <= back + 16.0f && qz > back)
                back = qz;
        }
        if (back >= z - 1.0f)
            continue;
        if (abs(x - edge) <= 1) {
            v0 = (float)y0, v1 = foot;
            side_rows(u, y0, y1, &v0, &v1);
            const float c[4][3] = {{sx, r, back}, {sx, h, z}, {sx, b->base, z}, {sx, b->base, back}};
            const float uv[4][2] = {{u + .5f, v0 + d}, {u + .5f, v0 + d}, {u + .5f, v1 + d}, {u + .5f, v1 + d}};
            box_piece(b, -0.2f + before, c, uv, 0, SIDE_SHADE);
            continue;
        }
        // an overhang: the side goes in as the front's edge does below it, a band for each stretch of rows.
        // From the lowest up, the ones set in under the roof (the roof reaches past them)
        int bx[MAX_BANDS], in1[MAX_BANDS], by[MAX_BANDS + 1], nb = 0, y, e0 = (int)(eave_at(b, (float)edge + 0.5f) + 0.5f);
        for (y = e0; y < b->foot; y++) {
            int c = edge;
            while (c != x && (!(sObj[(y + dv) * sObjW + c] >> 24) || (float)y + 0.5f < eave_at(b, (float)c + 0.5f)))
                c += step;
            if (nb && abs(c - bx[nb - 1]) <= 1) { // a pixel in or out: the same band, at the innermost (no gap by the front)
                in1[nb - 1] |= c == bx[nb - 1] + step;
                continue;
            }
            if (nb && y - by[nb - 1] < BAND_MIN) // too thin: the next one's
                nb--;
            if (nb && abs(c - bx[nb - 1]) <= 1)
                continue;
            if (nb && abs(c - edge) < abs(bx[nb - 1] - edge)) // further out again: a plinth, a tree beside it, not a side
                continue;
            if (nb == MAX_BANDS)
                break;
            in1[nb] = 0, bx[nb] = c, by[nb] = nb ? y : e0, nb++;
        }
        if (nb > 1 && b->foot - by[nb - 1] < BAND_MIN)
            nb--;
        by[nb] = b->foot;
        for (k = 0; k < nb; k++)
            bx[k] += in1[k] && bx[k] != x ? step : 0;
        for (k = nb - 1; k >= 0; k--) {
            int ya = by[k], yb = by[k + 1], in = abs(bx[k] - edge) > 1, bu = bx[k] == x ? u : bx[k] + 3 * step;
            float ex = (float)(s ? bx[k] + 1 : bx[k]), ht = b->base + foot - (float)ya, hb = b->base + foot - (float)yb;
            float hr = k ? ht : ht + r - h; // (the top one slopes with the roof)
            v0 = (float)ya, v1 = (float)yb;
            side_rows(bu, ya, yb - 1, &v0, &v1);
            const float c[4][3] = {{ex, hr, back}, {ex, ht, z}, {ex, hb, z}, {ex, hb, back}};
            const float uv[4][2] = {{bu + .5f, v0 + d}, {bu + .5f, v0 + d}, {bu + .5f, v1 + d}, {bu + .5f, v1 + d}};
            box_piece(b, (in ? -0.35f : -0.2f) + before, c, uv, 0, SIDE_SHADE);
        }
    }
}

static void draw_rim(const struct Rim *q) {
    float x0 = (float)q->x - SEAM, x1 = (float)(q->x + 1) + SEAM, foot = (float)q->foot, h = (float)q->h;
    float a = (float)q->a, b = (float)(q->b + 1), fold = foot - h; // the rows above the fold are the wall's top
    if (b > fold) {
        float v = a > fold ? a : fold;
        const float c[4][3] = {{x0, foot - v, foot}, {x1, foot - v, foot}, {x1, foot - b, foot}, {x0, foot - b, foot}};
        const float uv[4][2] = {{x0, v}, {x1, v}, {x1, b}, {x0, b}};
        piece(foot - 0.05f, c, uv, 255);
    }
    if (a < fold) {
        float v = b < fold ? b : fold;
        const float c[4][3] = {{x0, h, a + h}, {x1, h, a + h}, {x1, h, v + h}, {x0, h, v + h}};
        const float uv[4][2] = {{x0, a}, {x1, a}, {x1, v}, {x0, v}};
        piece(foot - 0.31f, c, uv, 255);
    }
}

static void standing_art(int xa, int xb) {
    int x, i, j;
    if (!sRunsW)
        return;
    for (i = 0; i < sNRim; i++)
        if (sRim[i].x >= xa && sRim[i].x <= xb)
            draw_rim(&sRim[i]);
    xa = xa < 0 ? 0 : xa, xb = xb > sMapW - 1 ? sMapW - 1 : xb;
    for (i = 0; i < sNBoxes; i++)
        if (sBoxes[i].x1 > xa && sBoxes[i].x0 <= xb)
            draw_box(&sBoxes[i]);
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
            if ((r.grp >> 8) % KINDS == KIND_FLAT) {
                plate(x, s, r);
                continue;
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
                step_side(x, 0, r);
                step_side(s, 1, r);
            }
        }
}

// ---------------------------------------------------------------- the actors: the player, the NPCs, the script's
// Each one's parts as the game's sprite builder gave them (oam.c), drawn whole into sObj's rows above the effects' frame:
// the GBA's screen cuts none, however much more of the map is seen here.
#define MAX_PARTS 512
#define MAX_ACTORS 80
struct Part {
    int slot;
    uint16_t a0, a1, a2;
    int x, y; // from the GBA screen's top left
    const uint16_t *pal;
};
static struct Part sParts[MAX_PARTS];
static int sNParts;
static struct Actor {
    int shadow, x0, y0, x1, y1; // what is seen of it on the map (x1, y1: past the last)
    int u, v;                   // ... and in sObj, of its top left
    float key;
    int of, gx0, gx1, foot; // the object it is a piece of (join_actors): its first piece, its sides and its foot
} sActors[MAX_ACTORS];
static int sNActors;

void port_voxel_sprites_begin(void) {
    sNParts = 0;
}

void port_voxel_sprite(int slot, uint32_t a0, uint32_t a1, uint32_t a2, int x, int y, const uint16_t *pal) {
    struct Part *p = &sParts[sNParts];
    if (sNParts >= MAX_PARTS)
        return;
    p->slot = slot, p->a0 = (uint16_t)a0, p->a1 = (uint16_t)a1, p->a2 = (uint16_t)a2;
    p->x = x, p->y = y, p->pal = pal;
    sNParts++;
}

// the parts into sActors and sObj. gx, gy: the GBA screen's top left on the map
static void read_actors(int gx, int gy) {
    uint16_t dispcnt = *(volatile uint16_t *)(uintptr_t)0x04000000;
    int prio1 = dispcnt & 0x200 ? *(volatile uint16_t *)(uintptr_t)0x0400000A & 3 : 4;
    int prio2 = dispcnt & 0x400 ? *(volatile uint16_t *)(uintptr_t)0x0400000C & 3 : 4;
    int i, j, k, x, y, first = sObjH - GBA_H - ACTOR_ROWS, u = 0, v = first, row = 0;
    sNActors = 0;
    memset(sObj + first * sObjW, 0, (size_t)sObjW * ACTOR_ROWS * 4);
    if (!(dispcnt & 0x1000) || (dispcnt & 0x80))
        return;
    for (i = 0; i < sNParts && sNActors < MAX_ACTORS; i = j) {
        struct Actor *a = &sActors[sNActors];
        int x0 = 1 << 20, y0 = 1 << 20, x1 = -(1 << 20), y1 = -(1 << 20), w, h, prio = (sParts[i].a2 >> 10) & 3;
        for (j = i; j < sNParts && sParts[j].slot == sParts[i].slot; j++) {
            port_ppu_obj_size(sParts[j].a0, sParts[j].a1, &w, &h);
            x0 = sParts[j].x < x0 ? sParts[j].x : x0, x1 = sParts[j].x + w > x1 ? sParts[j].x + w : x1;
            y0 = sParts[j].y < y0 ? sParts[j].y : y0, y1 = sParts[j].y + h > y1 ? sParts[j].y + h : y1;
        }
        w = x1 - x0, h = y1 - y0;
        if (w <= 0 || h <= 0 || w > sObjW)
            continue;
        if (u + w > sObjW)
            u = 0, v += row, row = 0;
        if (v + h > first + ACTOR_ROWS)
            continue;
        for (k = i; k < j; k++)
            port_ppu_obj(sParts[k].a0, sParts[k].a1, sParts[k].a2, sParts[k].pal,
                         sObj + (v + sParts[k].y - y0) * sObjW + u + sParts[k].x - x0, sObjW);
        a->shadow = sParts[i].slot >= 89;
        a->x0 = a->y0 = 1 << 20, a->x1 = a->y1 = -(1 << 20);
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                uint32_t *p = &sObj[(v + y) * sObjW + u + x];
                int mx = gx + x0 + x, my = gy + y0 + y, in = mx >= 0 && my >= 0 && mx < sMapW && my < sMapH;
                if (!*p)
                    continue;
                // behind a layer on the GBA (a counter, a roof's edge, a tree's crown): not seen here either
                // (a room's bottom wall stands here: it hides them itself, cut they would end above it)
                if (!a->shadow && in && !(sPlate && my >= sRail) && ((prio1 < prio && sTop[my * sMapW + mx] >> 24) ||
                                         (prio2 < prio && sAtlas[my * sAtlasW + mx] >> 24))) {
                    *p = 0;
                    continue;
                }
                a->x0 = x < a->x0 ? x : a->x0, a->x1 = x + 1 > a->x1 ? x + 1 : a->x1;
                a->y0 = y < a->y0 ? y : a->y0, a->y1 = y + 1 > a->y1 ? y + 1 : a->y1;
            }
        if (a->x1 > a->x0) {
            a->u = u + a->x0, a->v = v + a->y0;
            a->x0 += gx + x0, a->x1 += gx + x0, a->y0 += gy + y0, a->y1 += gy + y0;
            sNActors++;
        }
        u += w, row = h > row ? h : row;
    }
}

// where a card from x0 to x1 with its foot at line `foot` comes in the drawing order
static float actor_key(float x0, float x1, float foot) {
    float key = foot + 0.1f;
    int cx = (int)((x0 + x1) / 2), k;
    // feet inside a standing object (a Medabot in its capsule, someone at a counter, behind a roof's edge): drawn
    // after that object; only what the GBA picture shows of it is there, so it looks as in the picture
    if (cx >= 0 && cx < sRunsW)
        for (k = 0; k < sNRun[cx]; k++) {
            const struct Run *q = &sRuns[cx * MAX_RUNS + k];
            if (q->h > 0 && (q->grp >> 8) % KINDS != KIND_FLAT && q->a + q->h < foot && foot <= q->b + 1 && q->b + 1.1f > key)
                key = q->b + 1.1f;
        }
    for (k = 0; k < sNBoxes; k++) {
        const struct Box *q = &sBoxes[k];
        if (!q->lies && !q->over && cx >= q->x0 && cx < q->x1 && foot <= (float)q->foot &&
            foot > (float)q->top + (float)q->foot - eave_at(q, (float)cx) && q->key + 0.1f > key)
            key = q->key + 0.1f;
    }
    return key;
}

static void actor_shadows(SDL_Renderer *r) {
    int i;
    sNVerts = 0;
    for (i = 0; i < sNActors; i++) {
        const struct Actor *a = &sActors[i];
        float x0 = (float)a->x0, x1 = (float)a->x1, z0 = (float)a->y0, z1 = (float)a->y1, u = (float)a->u, v = (float)a->v;
        const float c[4][3] = {{x0, 0.05f, z0}, {x1, 0.05f, z0}, {x1, 0.05f, z1}, {x0, 0.05f, z1}};
        const float uv[4][2] = {{u, v}, {u + x1 - x0, v}, {u + x1 - x0, v + z1 - z0}, {u, v + z1 - z0}};
        if (a->shadow)
            quad(c, uv, (float)sObjW, (float)sObjH, 255);
    }
    if (sNVerts)
        SDL_RenderGeometry(r, sTexObj, sVerts, sNVerts, NULL, 0);
}

static int seen(const struct Actor *a, int x, int y) {
    return sObj[(a->v + y - a->y0) * sObjW + a->u + x - a->x0] >> 24 != 0;
}

// A big object is made of several of the game's sprites, a tile each (the plane in the Fort's hangar: four): those that
// meet along a whole edge are one object, on the foot line of the lowest. (People one behind the other overlap, or their
// feet and the next one's head share a few pixels.)
#define JOIN_PX 10
static void join_actors(void) {
    int i, j, k, x, y;
    for (i = 0; i < sNActors; i++)
        sActors[i].of = i;
    for (i = 0; i < sNActors; i++)
        for (j = 0; j < sNActors; j++) {
            const struct Actor *a = &sActors[i], *b = &sActors[j];
            int n = 0, p = b->of, q = a->of;
            if (a->shadow || b->shadow || p == q)
                continue;
            if (a->y1 == b->y0) { // b under a
                for (x = a->x0 > b->x0 ? a->x0 : b->x0; x < a->x1 && x < b->x1; x++)
                    n += seen(a, x, a->y1 - 1) && seen(b, x, b->y0);
            } else if (a->x1 == b->x0) { // b at a's right
                for (y = a->y0 > b->y0 ? a->y0 : b->y0; y < a->y1 && y < b->y1; y++)
                    n += seen(a, a->x1 - 1, y) && seen(b, b->x0, y);
            }
            for (k = 0; n >= JOIN_PX && k < sNActors; k++)
                if (sActors[k].of == p)
                    sActors[k].of = q;
        }
    for (i = 0; i < sNActors; i++) {
        struct Actor *a = &sActors[i];
        a->gx0 = a->x0, a->gx1 = a->x1, a->foot = a->y1;
        for (j = 0; j < sNActors; j++)
            if (sActors[j].of == a->of) {
                a->gx0 = sActors[j].x0 < a->gx0 ? sActors[j].x0 : a->gx0;
                a->gx1 = sActors[j].x1 > a->gx1 ? sActors[j].x1 : a->gx1;
                a->foot = sActors[j].y1 > a->foot ? sActors[j].y1 : a->foot;
            }
    }
}

static void actors(void) {
    int i, j;
    join_actors();
    for (i = sNActors - 1; i >= 0; i--) { // the GBA's order, from the back
        struct Actor *a = &sActors[i];
        if (a->shadow)
            continue;
        a->key = actor_key((float)a->gx0, (float)a->gx1, (float)a->foot);
        for (j = i + 1; j < sNActors; j++) { // one over another in the picture stays over it (a mark over a head)
            const struct Actor *b = &sActors[j];
            if (!b->shadow && a->x0 < b->x1 && b->x0 < a->x1 && a->y0 < b->y1 && b->y0 < a->y1 && a->key < b->key + 0.01f)
                a->key = b->key + 0.01f;
        }
        {
            float x0 = (float)a->x0, x1 = (float)a->x1, z = (float)a->foot, top = (float)(a->foot - a->y0), low = (float)(a->foot - a->y1);
            float u0 = (float)a->u, u1 = u0 + x1 - x0, v0 = (float)a->v, v1 = v0 + top - low;
            const float c[4][3] = {{x0, top, z}, {x1, top, z}, {x1, low, z}, {x0, low, z}};
            const float uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
            piece(a->key, c, uv, 255);
        }
    }
}

// ---------------------------------------------------------------- the field's effects: blobs of their frame
#define MAX_BLOBS 96
static uint16_t sLabel[PORT_WIDE_W * GBA_H];
static uint16_t sParent[PORT_WIDE_W * GBA_H / 2];

static int find(int a) {
    while (sParent[a] != a)
        a = sParent[a] = sParent[sParent[a]];
    return a;
}

static void effects(int scroll_x, int scroll_y) {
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
        float foot = (float)(box[i].y1 + 1 + scroll_y), h = (float)(box[i].y1 + 1 - box[i].y0);
        card(actor_key(mx0, mx1, foot), mx0, mx1, foot, h, (float)box[i].x0, (float)(box[i].x1 + 1),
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

// the shadow drawn on the ground along the sides of a cave's walls: the wall's top leans away from it, which would leave
// it as a dark stripe apart. The same ground a tile further, where that is the same colour, lighter
static void floor_shadow(void) {
    int x, y, s, k;
    for (y = 0; y < sMapH; y++)
        for (x = 0; x < sMapW; x++) {
            int at = y * sMapW + x, done = 0;
            if (sStand[at])
                continue;
            for (s = -1; s <= 1 && !done; s += 2) // the wall on the left, on the right
                for (k = 1; k <= SHADOW_W && x + s * k >= 0 && x + s * k < sMapW; k++)
                    if (sStand[at + s * k] == 3) {
                        int from = x - s * 16, c, lo = 255, hi = -255;
                        if (from < 0 || from >= sMapW || sStand[at - s * 16])
                            break;
                        for (c = 0; c < 24; c += 8) {
                            int d = (int)((sFloor[at - s * 16] >> c) & 255) - (int)((sFloor[at] >> c) & 255);
                            lo = d < lo ? d : lo, hi = d > hi ? d : hi;
                        }
                        if (lo >= -8 && hi > 0 && hi - lo < 80)
                            sFloor[at] = sFloor[at - s * 16], done = 1;
                        break;
                    }
        }
}

// the floor where the ground layer is clear under a piece that stands (it was never seen in 2D): the ground behind it,
// a whole number of tiles away so its pattern goes on; else before it, else beside it. Outside the level it is the
// backdrop, and stays so.
static void floor_behind(void) {
    static const int kStep[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    int x, y, d, k, i;
    for (y = 0; y < sMapH; y++)
        for (x = 0; x < sMapW; x++) {
            int at = y * sMapW + x, found = 0;
            if (!sStand[at] || (sBg3Buf[at] && sStand[at] != 3) || (sPlate && y >= sRail + 16)) // (under a room's front: none)
                continue;
            for (k = 1; sWhole && k <= RIM_DEEP && !found; k++) // by a cave's wall: the ground at its foot, mirrored (its
                for (d = 0; d < 4 && !found; d++) {              // shadow goes on under the wall, no stripe apart)
                    int m;
                    for (m = 2 * k - 1; m >= k && !found; m -= k > 1 ? k - 1 : 1) { // (no room to mirror: the edge's own)
                        int nx = x + kStep[d][0] * m, ny = y + kStep[d][1] * m, n = ny * sMapW + nx;
                        int ex = x + kStep[d][0] * k, ey = y + kStep[d][1] * k, e = ey * sMapW + ex;
                        if (ex < 0 || ey < 0 || ex >= sMapW || ey >= sMapH || sStand[e] || !(sBg3Buf[e] || sAtlas[e] >> 24))
                            break;
                        if (nx < 0 || ny < 0 || nx >= sMapW || ny >= sMapH || sStand[n] || !(sBg3Buf[n] || sAtlas[n] >> 24))
                            continue;
                        sFloor[at] = sFloor[n], found = 1;
                    }
                }
            for (i = 0; i < 4 * 23 && !found; i++) { // straight back first; under terrain the nearest ground
                d = sStand[at] == 3 ? i % 4 : i / 23, k = sStand[at] == 3 ? i / 4 + 1 : i % 23 + 1;
                int nx = x + kStep[d][0] * 16 * k, ny = y + kStep[d][1] * 16 * k, n = ny * sMapW + nx;
                if (nx < 0 || ny < 0 || nx >= sMapW || ny >= sMapH)
                    continue;
                if ((sWhole && !sBg3Buf[n] && !(sAtlas[n] >> 24)) || (sPlate && x >= 16 && x < sMapW - 16 && !(sFloor[n] & 0xF8F8F8))) // (outside a cave, a room: black)
                    continue;
                if (!sStand[n] || (sBg3Buf[n] && sStand[n] != 3))
                    sFloor[at] = sFloor[n], found = 1;
            }
        }
}

// The game's camera stops at the map's edges and the player walks on towards the screen's edge; seen nearer here (ZOOM),
// they would leave it. So past the FOLLOW_ pixels from the edge of what is seen, this camera goes on with them.
// Only where the game's camera has stopped: one that a scene moves stays where the scene puts it.
static void follow(int scroll_x, int scroll_y, int mw, int mh, int fw) {
    static int lastX, lastY, lastW, lastH;
    static float ox, oz;
    float wx = 0.0f, wz = 0.0f, half = (float)fw / 2.0f / ZOOM - FOLLOW_X, dx, dz;
    int x, y, snap = mw != lastW || mh != lastH || abs(scroll_x - lastX) > 32 || abs(scroll_y - lastY) > 32;
    if (port_voxel_player(&x, &y)) {
        dx = (float)x - sTx, dz = (float)y - sTz;
        if ((dx < -half && sTx <= (float)fw / 2.0f + 0.5f) || (dx > half && sTx >= (float)(mw - fw / 2) - 0.5f))
            wx = dx < 0.0f ? dx + half : dx - half;
        if ((dz < -FOLLOW_UP && scroll_y <= 0) || (dz > FOLLOW_DOWN && scroll_y >= mh - GBA_H))
            wz = dz < 0.0f ? dz + FOLLOW_UP : dz - FOLLOW_DOWN;
    }
    if (snap)
        ox = wx, oz = wz;
    ox += wx - ox > FOLLOW_STEP ? FOLLOW_STEP : wx - ox < -FOLLOW_STEP ? -FOLLOW_STEP : wx - ox; // no jump
    oz += wz - oz > FOLLOW_STEP ? FOLLOW_STEP : wz - oz < -FOLLOW_STEP ? -FOLLOW_STEP : wz - oz;
    sTx += ox, sTz += oz;
    lastX = scroll_x, lastY = scroll_y, lastW = mw, lastH = mh;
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
        for (i = 0; i < mw * mh; i++) // the art on free ground: painted on the floor (not the black over the end of a
            if (!sStand[i] && (sAtlas[i] >> 24) &&                               // bottom wall's top: the outside's)
                !(sPlate && sBg3Buf[i] && !(sAtlas[i] & 0xF8F8F8) && i / mw >= sRail - 2 && i / mw < sRail + 8))
                sFloor[i] = sAtlas[i];
        if (sWhole)
            floor_shadow();
        floor_behind();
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
    read_actors(scroll_x - gPortWideShift, scroll_y);
    for (i = 0; i < GBA_H; i++) // the effects' frame in the last rows
        memcpy(sObj + (sObjH - GBA_H + i) * sObjW, sPass[0] + i * PORT_WIDE_W, PORT_WIDE_W * 4);
    if (sObjDirty) {
        SDL_UpdateTexture(sTexObj, NULL, sObj, sObjW * 4);
        sObjDirty = 0;
    } else {
        SDL_Rect ar = {0, sObjH - GBA_H - ACTOR_ROWS, sObjW, GBA_H + ACTOR_ROWS};
        SDL_UpdateTexture(sTexObj, &ar, sObj + ar.y * sObjW, sObjW * 4);
    }
    SDL_UpdateTexture(sTexShadow, NULL, sPass[1], PORT_WIDE_W * 4);
    SDL_UpdateTexture(sTexUi, NULL, sPass[2], PORT_WIDE_W * 4);

    // the camera: on the floor at the GBA screen's middle (the wide frame's: the same), looking down from the south
    sSin = sinf(PITCH_DEG * (float)M_PI / 180.0f);
    sCos = cosf(PITCH_DEG * (float)M_PI / 180.0f);
    sTx = (float)(scroll_x + GBA_W / 2);
    sTz = (float)(scroll_y + GBA_H / 2);
    follow(scroll_x, scroll_y, mw, mh, fw);
    sCx = px + pw / 2;
    sCy = py + ph / 2;
    sF = s * ZOOM * CAM_DIST;
    sClipX0 = px, sClipY0 = py, sClipX1 = px + pw, sClipY1 = py + ph;
    clip.x = (int)px, clip.y = (int)py, clip.w = (int)pw, clip.h = (int)ph;
    SDL_RenderSetClipRect(r, &clip);

    // what the camera can see of the map (generous; quads off the picture are dropped)
    cz0 = (int)sTz - GBA_H / 2 - 160, cz1 = (int)sTz + GBA_H / 2 + 120;
    cx0 = (int)sTx - GBA_W / 2 - PORT_WIDE_PAD - 160, cx1 = (int)sTx + GBA_W / 2 + PORT_WIDE_PAD + 160;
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
    if (sRock == 3) { // the tile inside the edge again, else black shows between a side wall's top and the floor
        floor_picture(r, sTexFloor, -16, 0, mw, mh, cx0 - FLOOR_EDGE, cz0, cx0, cz1, 0.0f);
        floor_picture(r, sTexFloor, 16, 0, mw, mh, cx1, cz0, cx1 + FLOOR_EDGE, cz1, 0.0f);
    }
    { // the shadows, where the GBA screen is (the effects' frame's place on the map)
        int fx0 = scroll_x - PORT_WIDE_PAD, fz0 = scroll_y;
        floor_picture(r, sTexShadow, (float)fx0, (float)fz0, PORT_WIDE_W, GBA_H, fx0, fz0, fx0 + PORT_WIDE_W,
                      fz0 + GBA_H, 0.05f);
    }
    actor_shadows(r);
    sNVerts = 0;
    sNPieces = 0;
    standing_art(cx0, cx1 - 1);
    effects(scroll_x, scroll_y);
    actors();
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
