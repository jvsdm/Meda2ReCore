// The 3D field (platform/pc/port_voxel.c) drawn from map dumps (MB_VOXEL_DUMP; tools/native/voxel_report.py makes
// them), without playing: the same C code, a software renderer, many cameras a second. For a look at every map after a
// change to the shapes. No people in the pictures.
//
// voxel_view OUT_DIR WIDTH dump.bin [@x,y ...] [dump.bin ...]: a BMP per camera (map pixels: the screen's middle);
// without cameras, enough of them to cover the map. WIDTH: the picture's (its height 160 / 360 of it).
#include <windows.h>
#include "../../platform/pc/port_voxel.c"

int gPortPpuPass, gPortVoxel = 1, gPortWideShift;
static int32_t sHd[6];
static uint8_t *sCol;
static uint32_t *sL1, *sL2, *sL3, sStamp;
static int sCamX, sCamY;

void port_ppu_bg_area(int n, int w, int h, uint32_t *out) {
    memcpy(out, n == 3 ? sL3 : n == 2 ? sL2 : sL1, (size_t)w * h * 4);
}
uint32_t port_ppu_bg_stamp(void) { return sStamp; }
void port_ppu_obj_size(uint16_t a0, uint16_t a1, int *w, int *h) { *w = *h = 0; } // (no people)
void port_ppu_obj(uint16_t a0, uint16_t a1, uint16_t a2, const uint16_t *pal, uint32_t *out, int stride) {}
void port_voxel_view(int *x, int *y, int *w, int *h) { *x = sCamX, *y = sCamY, *w = sHd[0], *h = sHd[1]; }
int port_voxel_player(int *x, int *y) { *x = *y = 0; return 0; } // (the camera stays where it is put)
const uint8_t *port_voxel_collision(int *tw, int *th, int *ox, int *oy) {
    *tw = sHd[2], *th = sHd[3], *ox = sHd[4], *oy = sHd[5];
    return sCol;
}

static int load(const char *path) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f || fread(sHd, 4, 6, f) != 6)
        return 0;
    n = (size_t)sHd[0] * sHd[1];
    free(sCol), free(sL1), free(sL2), free(sL3);
    sCol = malloc((size_t)sHd[2] * sHd[3]);
    sL1 = malloc(n * 4), sL2 = malloc(n * 4), sL3 = malloc(n * 4);
    fread(sCol, 1, (size_t)sHd[2] * sHd[3], f);
    fread(sL2, 4, n, f); // BG2 with BG1 over it
    fseek(f, (long)(sHd[0] * 4 + sHd[0] * MAX_RUNS * sizeof(struct Run)), SEEK_CUR);
    fread(sL1, 4, n, f);
    n = fread(sL3, 4, n, f) == n;
    fclose(f);
    sStamp += 0x9E3779B9u;
    return (int)n;
}

// VV_LINT: a side wall set in from its box's edge; art left beside a box (its outline outside the columns written down) would stand or lie as a thread
static void lint(const char *name) {
    int i, s, y;
    for (i = 0; i < sNBoxes; i++) {
        const struct Box *b = &sBoxes[i];
        for (s = 0; s < 2 && !b->lies && !b->cut; s++) { // a side wall set in from the box's edge
            int dv = b->over ? sMapH + 1 : 0, x = s ? b->x1 - 1 : b->x0, d = 0;
            while (b->sides & (1 << s) && x >= b->x0 && x < b->x1 && box_front(b, x, dv) < 0.7f)
                x += s ? -1 : 1, d++;
            if (d > 1)
                printf("%s: box %d %d %d %d: its %s side %d columns in\n", name, b->x0, b->x1, b->top, b->foot, s ? "right" : "left", d);
        }
        if (b->lies || b->over)
            continue;
        for (s = 0; s < 2; s++) {
            int x = s ? b->x1 : b->x0 - 1, x2 = s ? x + 3 : x - 3, n = 0, in = 0;
            if (x2 < 0 || x2 >= sMapW)
                continue;
            for (y = b->top; y < b->foot; y++)
                n += art(x, y), in += art(x2, y);
            if (n > 3 && n > in * 2)
                printf("%s: box %d %d %d %d: %d rows of art left in column %d\n", name, b->x0, b->x1, b->top, b->foot, n, x);
        }
    }
}

int main(int argc, char **argv) {
    int i, w = argc > 2 ? atoi(argv[2]) : 960, h = w * GBA_H / PORT_WIDE_W;
    char base[64] = "";
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(s);
    if (!VirtualAlloc((void *)0x04000000, 0x2000000 + 0x20000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))
        return puts("no GBA memory at 0x04000000"), 1;
    for (i = 3; i < argc; i++) {
        int x, y, one = 0;
        if (argv[i][0] != '@') {
            const char *b = argv[i], *q;
            for (q = b; *q; q++)
                if (*q == '/' || *q == '\\')
                    b = q + 1;
            if (!load(argv[i])) {
                printf("%s: not a dump with the floor layer\n", b), *base = 0;
                continue;
            }
            snprintf(base, sizeof(base), "%.*s", (int)strcspn(b, "."), b);
            if (i + 1 < argc && argv[i + 1][0] == '@')
                continue;
        } else
            one = sscanf(argv[i] + 1, "%d,%d", &x, &y) == 2;
        if (!*base)
            continue;
        for (y = one ? y : sHd[1] <= 170 ? sHd[1] / 2 : 80;; y += 130) {
            int x0 = one ? x : sHd[2] * 16 <= 330 ? sHd[4] + sHd[2] * 8 : 150;
            for (x = x0;; x += 260) {
                char path[512];
                sCamX = x - GBA_W / 2, sCamY = y - GBA_H / 2;
                SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
                SDL_RenderClear(r);
                port_voxel_draw(r, 0, 0, (float)w, (float)h, PORT_WIDE_W);
                SDL_RenderPresent(r);
                snprintf(path, sizeof(path), "%s/%s_%03d_%03d.bmp", argv[1], base, x, y);
                SDL_SaveBMP(s, path);
                if (getenv("VV_LINT") && y <= 80 + 90 && x == x0)
                    lint(base);
                if (one || x + 150 >= sHd[4] + sHd[2] * 16)
                    break;
            }
            if (one || y + 90 >= sHd[5] + sHd[3] * 16)
                break;
        }
    }
    return 0;
}
