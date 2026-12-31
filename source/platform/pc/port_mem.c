// The GBA memory map inside the process, and the bridge for calls into the ROM.
//
// Function pointers stored in the ROM data (gIntrTableTemplate, handler tables, ...) still hold the GBA address of
// the function. The ROM is mapped without execute rights, so such a call faults; the fault handler looks the
// address up in funcs.txt (GBA address -> native address, written by tools/native/build.py from the GBA ELF and
// the PC executable) and resumes at the native function. Arguments and the return address are already in place, so
// the call simply continues there. The mapping and the handler are the system's: port_os_win.c,
// port_os_linux.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "port_os.h"

static const struct PortRegion sRegions[] = {
    {0x02000000, 0x40000, "EWRAM", 2}, {0x03000000, 0x8000, "IWRAM", 1},   {0x04000000, 0x1000, "IO", 1},
    {0x05000000, 0x400, "PLTT", 1},    {0x06000000, 0x18000, "VRAM", 1},   {0x07000000, 0x400, "OAM", 1},
    {0x08000000, 0x2000000, "ROM", 1},
};

int port_mem_map(void) {
    return port_os_map(sRegions, sizeof(sRegions) / sizeof(sRegions[0]));
}

uint32_t gPortImageSize; // the game image's bytes (port_load_rom)

int port_load_rom(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    if (!f) {
        fprintf(stderr, "port: cannot open ROM %s\n", path);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 0x2000000) {
        fclose(f);
        return 0;
    }
    fread((void *)0x08000000, 1, n, f);
    fclose(f);
    gPortImageSize = (uint32_t)n;
    return 1;
}

// ---- GBA address -> native function ----

struct Func {
    uint32_t arm, native;
    char *name;
};

static struct Func *sFuncs;
static int sFuncCount;

static int cmp_func(const void *a, const void *b) {
    uint32_t x = ((const struct Func *)a)->arm, y = ((const struct Func *)b)->arm;
    return x < y ? -1 : x > y;
}

int port_load_funcs(const char *path) {
    FILE *f = fopen(path, "r");
    char line[256], name[200];
    unsigned arm, native;
    int cap = 8192;
    if (!f) {
        fprintf(stderr, "port: cannot open %s\n", path);
        return 0;
    }
    sFuncs = malloc(cap * sizeof(*sFuncs));
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%x %x %199s", &arm, &native, name) != 3)
            continue;
        if (sFuncCount == cap)
            sFuncs = realloc(sFuncs, (cap *= 2) * sizeof(*sFuncs));
        sFuncs[sFuncCount].arm = arm & ~1u;
        sFuncs[sFuncCount].native = native;
        sFuncs[sFuncCount].name = strdup(name);
        sFuncCount++;
    }
    fclose(f);
    qsort(sFuncs, sFuncCount, sizeof(*sFuncs), cmp_func);
    return 1;
}

static const struct Func *find_func(uint32_t arm) {
    int lo = 0, hi = sFuncCount - 1;
    arm &= ~1u;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (sFuncs[mid].arm == arm)
            return &sFuncs[mid];
        if (sFuncs[mid].arm < arm)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return NULL;
}

const char *port_func_name(uint32_t arm) {
    const struct Func *fn = find_func(arm);
    return fn ? fn->name : "?";
}

// The IWRAM copy of link_buffer_swap_arm is called through its address (serial.c); no link on PC.
static uint8_t link_buffer_swap_stub(void) {
    return 0;
}

// Length of the x86 div / idiv at p (F6 / F7 with a ModRM operand, maybe 0x66 and REX prefixes), 0 if it is not one.
int port_fault_div_length(const uint8_t *p) {
    int n = 0, mod, rm;
    if (p[n] == 0x66)
        n++;
    if ((p[n] & 0xF0) == 0x40)
        n++;
    if (p[n] != 0xF6 && p[n] != 0xF7)
        return 0;
    n++;
    mod = p[n] >> 6;
    rm = p[n] & 7;
    if (((p[n] >> 3) & 7) < 6)
        return 0;
    n++;
    if (mod != 3 && rm == 4) {
        if (mod == 0 && (p[n] & 7) == 5)
            n += 4;
        n++;
    }
    if (mod == 0 && rm == 5)
        n += 4;
    else if (mod == 1)
        n += 1;
    else if (mod == 2)
        n += 4;
    return n;
}

// The native function a call to addr stands for; 0: there is none (said on stderr). caller: the return address.
uint32_t port_fault_call(uintptr_t addr, uintptr_t caller) {
    const struct Func *fn;
    uint32_t off = 0;
    if (addr >= 0x08000000 && addr < 0x0A000000 && (fn = find_func((uint32_t)addr)) != NULL)
        return fn->native;
    if ((addr & ~1u) == 0x03005250)
        return (uint32_t)(uintptr_t)link_buffer_swap_stub;
    fprintf(stderr, "port: call to %08llX with no native function (frame %d, from %s+0x%X)\n", (unsigned long long)addr, gPortFrame,
            port_native_name(caller, &off), port_native_off(caller));
    return 0;
}

// A fault that ends the game: what, where, and the callers, from the frame pointers (the PC build keeps them:
// -fno-omit-frame-pointer).
void port_fault_report(const char *what, uintptr_t addr, uintptr_t pc, uintptr_t frame) {
    uint32_t off = 0;
    int n;
    fprintf(stderr, "port: %s of %08llX at %08llX %s+0x%X (frame %d)\n", what, (unsigned long long)addr,
            (unsigned long long)pc, port_native_name(pc, &off), port_native_off(pc), gPortFrame);
    for (n = 0; n < 12 && frame >= 0x10000 && !(frame & 7) && port_os_readable(frame, 16); n++) {
        uintptr_t ret = ((uintptr_t *)frame)[1];
        fprintf(stderr, "port:   from %08llX %s+0x%X\n", (unsigned long long)ret, port_native_name(ret, &off),
                port_native_off(ret));
        frame = ((uintptr_t *)frame)[0];
    }
}

void port_install_fault_handler(void) {
    port_os_fault_handler();
}
