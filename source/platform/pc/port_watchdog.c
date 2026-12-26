// Debug aid: a thread that watches the frame counter. When no frame finishes for 3 seconds it prints where the
// game thread is (instruction pointer and the frame-pointer chain), with names from native.txt (written by
// tools/native/build.py next to the executable). --trace also prints the frame count every 2 seconds.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"

struct Sym {
    uint32_t addr;
    char *name;
};
static struct Sym *sSyms;
static int sSymCount;
static HANDLE sGameThread;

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
            sSyms[sSymCount].name = _strdup(name);
            sSymCount++;
        }
    fclose(f);
}

const char *port_native_name(uint32_t addr, uint32_t *offset) {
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
    if (best < 0)
        return "?";
    *offset = addr - sSyms[best].addr;
    return sSyms[best].name;
}

// Offset in the function, apart from the name: an fprintf that took both from one call read the offset before it.
uint32_t port_native_off(uint32_t addr) {
    uint32_t off = 0;
    port_native_name(addr, &off);
    return off;
}

static void dump(void) {
    CONTEXT c;
    uint32_t off = 0, ebp;
    int depth;
    memset(&c, 0, sizeof(c));
    c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    SuspendThread(sGameThread);
    GetThreadContext(sGameThread, &c);
    fprintf(stderr, "port: stuck at frame %d in %s+0x%X\n", gPortFrame, port_native_name(c.Eip, &off), port_native_off(c.Eip));
    ebp = c.Ebp;
    for (depth = 0; depth < 16 && ebp > 0x10000 && ebp < 0x80000000u; depth++) {
        MEMORY_BASIC_INFORMATION m;
        uint32_t ret;
        if (!VirtualQuery((void *)(uintptr_t)ebp, &m, sizeof(m)) || m.State != MEM_COMMIT)
            break;
        ret = ((uint32_t *)(uintptr_t)ebp)[1];
        fprintf(stderr, "    from %s+0x%X\n", port_native_name(ret, &off), port_native_off(ret));
        ebp = ((uint32_t *)(uintptr_t)ebp)[0];
    }
    fflush(stderr);
    ResumeThread(sGameThread);
}

static DWORD WINAPI watch(LPVOID arg) {
    int last = -1, still = 0;
    (void)arg;
    for (;;) {
        Sleep(1000);
        if (gPortFrame == last) {
            if (++still == 3)
                dump();
        } else {
            still = 0;
        }
        last = gPortFrame;
        if (gPortTrace && (GetTickCount() / 1000) % 2 == 0)
            fprintf(stderr, "port: frame %d\n", gPortFrame);
    }
    return 0;
}

void port_watchdog_start(const char *symPath) {
    load_syms(symPath);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &sGameThread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    CreateThread(NULL, 0, watch, NULL, 0, NULL);
}
