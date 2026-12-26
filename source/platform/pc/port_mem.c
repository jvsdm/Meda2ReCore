// The GBA memory map inside a 32-bit Windows process, and the bridge for calls into the ROM.
//
// Function pointers stored in the ROM data (gIntrTableTemplate, handler tables, ...) still hold the GBA address of
// the function. The ROM is mapped without execute rights, so such a call faults; the fault handler looks the
// address up in funcs.txt (GBA address -> native address, written by tools/native/build.py from the GBA ELF and
// the PC executable) and resumes at the native function. Arguments and the return address are already on the
// stack, so the call simply continues there.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"

struct Region {
    uint32_t base, size;
    const char *name;
    uint32_t copies; // > 1: the same memory seen again right after it (the GBA mirrors EWRAM every 256 KB; the
                     // game writes its item / shop lists at 0x02040000 and reads them at 0x02000000)
};

static const struct Region sRegions[] = {
    {0x02000000, 0x40000, "EWRAM", 2}, {0x03000000, 0x8000, "IWRAM", 1},   {0x04000000, 0x1000, "IO", 1},
    {0x05000000, 0x400, "PLTT", 1},    {0x06000000, 0x18000, "VRAM", 1},   {0x07000000, 0x400, "OAM", 1},
    {0x08000000, 0x2000000, "ROM", 1},
};

#define NREGIONS (sizeof(sRegions) / sizeof(sRegions[0]))

// Windows hands out memory in 64 KB steps.
static SIZE_T region_size(unsigned i) {
    return (sRegions[i].size + 0xFFFF) & ~0xFFFFu;
}

// A mirrored region: one shared section, mapped at each copy's address (the reservation is dropped first).
static int map_mirrored(unsigned i) {
    SIZE_T size = region_size(i);
    uint32_t k;
    HANDLE h;
    VirtualFree((void *)(uintptr_t)sRegions[i].base, 0, MEM_RELEASE);
    h = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)size, NULL);
    if (!h)
        return 0;
    for (k = 0; k < sRegions[i].copies; k++) {
        void *at = (void *)(uintptr_t)(sRegions[i].base + k * size);
        if (MapViewOfFileEx(h, FILE_MAP_ALL_ACCESS, 0, 0, size, at) != at)
            return 0;
    }
    return 1;
}

// Windows maps some files of its own into a new process before main() (the 0x02000000 area included), so the
// executable starts a suspended copy of itself, reserves the GBA areas in it while nothing else is there yet, and
// lets it run. Returns only in that copy.
static void relaunch_with_reserved_memory(void) {
    char exe[MAX_PATH];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    unsigned i;
    if (GetEnvironmentVariableA("MEDABOTS_PORT_CHILD", NULL, 0))
        return;
    SetEnvironmentVariableA("MEDABOTS_PORT_CHILD", "1");
    GetModuleFileNameA(NULL, exe, sizeof(exe));
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    if (!CreateProcessA(exe, GetCommandLineA(), NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "port: cannot start the game process (error %lu)\n", GetLastError());
        exit(1);
    }
    for (i = 0; i < NREGIONS; i++)
        if (!VirtualAllocEx(pi.hProcess, (void *)(uintptr_t)sRegions[i].base, region_size(i) * sRegions[i].copies,
                            MEM_RESERVE, PAGE_READWRITE))
            fprintf(stderr, "port: cannot reserve %s (error %lu)\n", sRegions[i].name, GetLastError());
    {
        // The game process goes away with this one.
        HANDLE job = CreateJobObjectA(NULL, NULL);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        memset(&li, 0, sizeof(li));
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li));
        AssignProcessToJobObject(job, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    exit((int)code);
}

int port_mem_map(void) {
    unsigned i;
    relaunch_with_reserved_memory();
    for (i = 0; i < NREGIONS; i++) {
        SIZE_T size = region_size(i);
        void *p;
        if (sRegions[i].copies > 1) {
            if (map_mirrored(i))
                continue;
            fprintf(stderr, "port: cannot map %s and its mirror (error %lu)\n", sRegions[i].name, GetLastError());
            return 0;
        }
        p = VirtualAlloc((void *)(uintptr_t)sRegions[i].base, size, MEM_COMMIT, PAGE_READWRITE);
        if (p != (void *)(uintptr_t)sRegions[i].base)
            p = VirtualAlloc((void *)(uintptr_t)sRegions[i].base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p != (void *)(uintptr_t)sRegions[i].base) {
            MEMORY_BASIC_INFORMATION m;
            fprintf(stderr, "port: cannot map %s at %08X (error %lu)\n", sRegions[i].name, sRegions[i].base,
                    GetLastError());
            VirtualQuery((void *)(uintptr_t)sRegions[i].base, &m, sizeof(m));
            fprintf(stderr, "port: taken by %08X..%08X (allocation %08X, type %lX)\n", (unsigned)(uintptr_t)m.BaseAddress,
                    (unsigned)((uintptr_t)m.BaseAddress + m.RegionSize), (unsigned)(uintptr_t)m.AllocationBase,
                    (unsigned long)m.Type);
            return 0;
        }
    }
    return 1;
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
        sFuncs[sFuncCount].name = _strdup(name);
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

// Length of the x86 div / idiv at p (F6 / F7 with a ModRM operand, maybe a 0x66 prefix), 0 if it is not one.
static int div_length(const uint8_t *p) {
    int n = 0, mod, rm;
    if (p[n] == 0x66)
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

// The callers of a fault, from the frame pointers (the PC build keeps them: -fno-omit-frame-pointer).
static void port_fault_backtrace(uint32_t ebp) {
    int n;
    for (n = 0; n < 12 && ebp >= 0x10000 && (ebp & 3) == 0 && !IsBadReadPtr((void *)(uintptr_t)ebp, 8); n++) {
        uint32_t off = 0, ret = ((uint32_t *)(uintptr_t)ebp)[1];
        fprintf(stderr, "port:   from %08X %s+0x%X\n", ret, port_native_name(ret, &off), port_native_off(ret));
        ebp = ((uint32_t *)(uintptr_t)ebp)[0];
    }
}

static LONG CALLBACK fault_handler(EXCEPTION_POINTERS *ep) {
    EXCEPTION_RECORD *er = ep->ExceptionRecord;
    CONTEXT *ctx = ep->ContextRecord;
    if (er->ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO) {
        // The GBA's division routines (libgcc.s __divsi3 / __udivsi3 / ...) return 0 for a division by zero.
        int len = div_length((const uint8_t *)(uintptr_t)ctx->Eip);
        if (len) {
            ctx->Eax = 0;
            ctx->Edx = 0;
            ctx->Eip += len;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2) {
        uint32_t kind = (uint32_t)er->ExceptionInformation[0];
        uint32_t addr = (uint32_t)er->ExceptionInformation[1];
        if (kind == 8 && addr == ctx->Eip) {
            const struct Func *fn;
            if (addr >= 0x08000000 && addr < 0x0A000000 && (fn = find_func(addr)) != NULL) {
                ctx->Eip = fn->native;
                return EXCEPTION_CONTINUE_EXECUTION;
            }
            if ((addr & ~1u) == 0x03005250) {
                ctx->Eip = (uint32_t)(uintptr_t)link_buffer_swap_stub;
                return EXCEPTION_CONTINUE_EXECUTION;
            }
            {
                uint32_t off = 0, caller = *(uint32_t *)(uintptr_t)ctx->Esp;
                fprintf(stderr, "port: call to %08X with no native function (frame %d, from %s+0x%X)\n", addr,
                        gPortFrame, port_native_name(caller, &off), port_native_off(caller));
            }
        } else {
            uint32_t off = 0;
            fprintf(stderr, "port: %s of %08X at %08X %s+0x%X (frame %d)\n",
                    kind == 0 ? "read" : kind == 1 ? "write" : "exec", addr, (unsigned)ctx->Eip, port_native_name(ctx->Eip, &off), port_native_off(ctx->Eip),
                    gPortFrame);
            port_fault_backtrace(ctx->Ebp);
        }
        fflush(stderr);
    } else if (er->ExceptionCode >= 0xC0000000u) {
        uint32_t off = 0;
        fprintf(stderr, "port: exception %08lX in %s+0x%X (frame %d)\n", (unsigned long)er->ExceptionCode,
                port_native_name(ctx->Eip, &off), port_native_off(ctx->Eip), gPortFrame);
        fflush(stderr);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void port_install_fault_handler(void) {
    // 32-bit processes need DEP switched on, or the ROM pages would run as x86 code.
    SetProcessDEPPolicy(PROCESS_DEP_ENABLE);
    AddVectoredExceptionHandler(1, fault_handler);
}
