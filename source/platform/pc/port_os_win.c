// port_os.h on Windows.
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <commdlg.h>
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port.h"
#include "port_os.h"

// Linked without high-entropy ASLR (tools/native/build.py), the program gets its stack and its heap from the bottom of
// the address space up: here only the check, for a system set to do otherwise.
int port_os_main(int (*run)(int argc, char **argv), int argc, char **argv) {
    void *big = malloc(1 << 20), *small = malloc(16);
    int low = (uintptr_t)&low < 0x80000000u && (uintptr_t)big < 0x80000000u && (uintptr_t)small < 0x80000000u;
    free(big), free(small);
    if (!low) {
        MessageBoxA(NULL, "Windows gave this program memory above 2 GB, where the game cannot run.\n\nIn Windows Security, "
                          "Exploit protection, Program settings, add this program and turn High-entropy ASLR off.",
                    "Meda2 ReCore", MB_ICONERROR);
        return 1;
    }
    return run(argc, argv);
}

// ---- memory ----

// Windows hands out memory in 64 KB steps.
static SIZE_T region_size(const struct PortRegion *r) {
    return (r->size + 0xFFFF) & ~0xFFFFu;
}

// A mirrored region: one shared section, mapped at each copy's address (the reservation is dropped first).
static int map_mirrored(const struct PortRegion *r) {
    SIZE_T size = region_size(r);
    uint32_t k;
    HANDLE h;
    VirtualFree((void *)(uintptr_t)r->base, 0, MEM_RELEASE);
    h = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)size, NULL);
    if (!h)
        return 0;
    for (k = 0; k < r->copies; k++) {
        void *at = (void *)(uintptr_t)(r->base + k * size);
        if (MapViewOfFileEx(h, FILE_MAP_ALL_ACCESS, 0, 0, size, at) != at)
            return 0;
    }
    return 1;
}

// Windows maps some files of its own into a new process before main() (the 0x02000000 area included), so the
// executable starts a suspended copy of itself, reserves the GBA areas in it while nothing else is there yet, and
// lets it run. Returns only in that copy.
static void relaunch_with_reserved_memory(const struct PortRegion *r, int n) {
    char exe[MAX_PATH];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    int i;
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
    for (i = 0; i < n; i++)
        if (!VirtualAllocEx(pi.hProcess, (void *)(uintptr_t)r[i].base, region_size(&r[i]) * r[i].copies, MEM_RESERVE,
                            PAGE_READWRITE))
            fprintf(stderr, "port: cannot reserve %s (error %lu)\n", r[i].name, GetLastError());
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

int port_os_map(const struct PortRegion *r, int n) {
    int i;
    relaunch_with_reserved_memory(r, n);
    for (i = 0; i < n; i++) {
        SIZE_T size = region_size(&r[i]);
        void *at = (void *)(uintptr_t)r[i].base, *p;
        if (r[i].copies > 1) {
            if (map_mirrored(&r[i]))
                continue;
            fprintf(stderr, "port: cannot map %s and its mirror (error %lu)\n", r[i].name, GetLastError());
            return 0;
        }
        p = VirtualAlloc(at, size, MEM_COMMIT, PAGE_READWRITE);
        if (p != at)
            p = VirtualAlloc(at, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p != at) {
            MEMORY_BASIC_INFORMATION m;
            fprintf(stderr, "port: cannot map %s at %08X (error %lu)\n", r[i].name, r[i].base, GetLastError());
            VirtualQuery(at, &m, sizeof(m));
            fprintf(stderr, "port: taken by %08X..%08X (allocation %08X, type %lX)\n",
                    (unsigned)(uintptr_t)m.BaseAddress, (unsigned)((uintptr_t)m.BaseAddress + m.RegionSize),
                    (unsigned)(uintptr_t)m.AllocationBase, (unsigned long)m.Type);
            return 0;
        }
    }
    return 1;
}

int port_os_readable(uintptr_t addr, uint32_t n) {
    return !IsBadReadPtr((void *)addr, n);
}

static LONG CALLBACK fault_handler(EXCEPTION_POINTERS *ep) {
    EXCEPTION_RECORD *er = ep->ExceptionRecord;
    CONTEXT *ctx = ep->ContextRecord;
    if (er->ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO) {
        // The GBA's division routines (libgcc.s __divsi3 / __udivsi3 / ...) return 0 for a division by zero.
        int len = port_fault_div_length((const uint8_t *)ctx->Rip);
        if (len) {
            ctx->Rax = 0;
            ctx->Rdx = 0;
            ctx->Rip += len;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2) {
        uint32_t kind = (uint32_t)er->ExceptionInformation[0];
        uintptr_t addr = er->ExceptionInformation[1];
        if (kind == 8 && addr == ctx->Rip) {
            uint32_t to = port_fault_call(addr, *(uintptr_t *)ctx->Rsp);
            if (to) {
                ctx->Rip = to;
                return EXCEPTION_CONTINUE_EXECUTION;
            }
        } else {
            port_fault_report(kind == 0 ? "read" : kind == 1 ? "write" : "exec", addr, ctx->Rip, ctx->Rbp);
        }
        fflush(stderr);
    } else if (er->ExceptionCode >= 0xC0000000u) {
        uint32_t off = 0;
        fprintf(stderr, "port: exception %08lX in %s+0x%X (frame %d)\n", (unsigned long)er->ExceptionCode,
                port_native_name(ctx->Rip, &off), port_native_off(ctx->Rip), gPortFrame);
        fflush(stderr);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void port_os_fault_handler(void) {
    // (a 64-bit process never runs a page that is not executable: the ROM's calls always fault)
    AddVectoredExceptionHandler(1, fault_handler);
}

// ---- watchdog ----

static HANDLE sGameThread;

int port_os_game_stack(uintptr_t *out, int max) {
    CONTEXT c;
    uintptr_t frame;
    int n = 1;
    memset(&c, 0, sizeof(c));
    c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    SuspendThread(sGameThread);
    GetThreadContext(sGameThread, &c);
    out[0] = c.Rip;
    frame = c.Rbp;
    while (n < max && frame > 0x10000 && !(frame & 7)) {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery((void *)frame, &m, sizeof(m)) || m.State != MEM_COMMIT)
            break;
        out[n++] = ((uintptr_t *)frame)[1];
        frame = ((uintptr_t *)frame)[0];
    }
    ResumeThread(sGameThread);
    return n;
}

static DWORD WINAPI watch(LPVOID second) {
    for (;;) {
        Sleep(1000);
        ((void (*)(void))second)();
    }
    return 0;
}

void port_os_watch(void (*second)(void)) {
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &sGameThread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    CreateThread(NULL, 0, watch, (LPVOID)second, 0, NULL);
}

// ---- files ----

void port_os_mkdir(const char *dir) {
    _mkdir(dir);
}

int port_os_replace(const char *from, const char *to) {
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0;
}

// Any name: accents and Japanese included.
int port_os_pick(int kind, const char *title, char *out, size_t n) {
    OPENFILENAMEW ofn;
    wchar_t path[1024] = L"", t[128] = L"";
    memset(&ofn, 0, sizeof(ofn));
    out[0] = 0;
    if (title)
        MultiByteToWideChar(CP_UTF8, 0, title, -1, t, 128);
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = kind == PORT_PICK_SAVE ? L"Medabots (*.sav, *.srm)\0*.sav;*.srm\0*.*\0*.*\0"
                                             : L"Game Boy Advance (*.gba)\0*.gba\0*.*\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = 1024;
    ofn.lpstrTitle = title ? t : NULL;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn))
        return 0;
    return WideCharToMultiByte(CP_UTF8, 0, path, -1, out, (int)n, NULL, NULL) > 0;
}
#endif
