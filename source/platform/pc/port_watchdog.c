// Debug aid: a thread that watches the frame counter. When no frame finishes for 3 seconds it prints where the
// game thread is (instruction pointer and the frame-pointer chain), with names from native.txt (written by
// tools/native/build.py next to the executable). --trace also prints the frame count every 2 seconds.
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "port_os.h"

struct Sym {
    uint32_t addr;
    char *name;
};
static struct Sym *sSyms;
static int sSymCount;

static void load_syms(const char *path) {
    FILE *f = fopen(path, "r");
    char line[256], name[200];
    unsigned a;
    int cap = 8192;
    if (!f)
        return;
    sSyms = malloc(cap * sizeof(*sSyms));
    while (fgets(line, sizeof(line), f))
        if (sscanf(line, "%x %199s", &a, name) == 2) {
            if (sSymCount == cap)
                sSyms = realloc(sSyms, (cap *= 2) * sizeof(*sSyms));
            sSyms[sSymCount].addr = a;
            sSyms[sSymCount].name = strdup(name);
            sSymCount++;
        }
    fclose(f);
}

const char *port_native_name(uintptr_t addr, uint32_t *offset) {
    int lo = 0, hi = sSymCount - 1, best = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (sSyms[mid].addr <= addr) {
            best = mid;
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    if (best < 0 || addr - sSyms[best].addr > 0x100000) { // a library's
        *offset = 0;
        return "?";
    }
    *offset = addr - sSyms[best].addr;
    return sSyms[best].name;
}

// Offset in the function, apart from the name: an fprintf that took both from one call read the offset before it.
uint32_t port_native_off(uintptr_t addr) {
    uint32_t off = 0;
    port_native_name(addr, &off);
    return off;
}

static void dump(void) {
    uintptr_t at[17];
    uint32_t off = 0;
    int i, n = port_os_game_stack(at, 17);
    for (i = 0; i < n; i++)
        if (i)
            fprintf(stderr, "    from %s+0x%X\n", port_native_name(at[i], &off), port_native_off(at[i]));
        else
            fprintf(stderr, "port: stuck at frame %d in %s+0x%X\n", gPortFrame, port_native_name(at[0], &off),
                    port_native_off(at[0]));
    fflush(stderr);
}

// Every second (port_os_watch).
static void watch(void) {
    static int last = -1, still;
    if (gPortFrame == last) {
        if (++still == 3)
            dump();
    } else {
        still = 0;
    }
    last = gPortFrame;
    if (gPortTrace && (SDL_GetTicks() / 1000) % 2 == 0)
        fprintf(stderr, "port: frame %d\n", gPortFrame);
}

void port_watchdog_start(const char *symPath) {
    load_syms(symPath);
    port_os_watch(watch);
}
