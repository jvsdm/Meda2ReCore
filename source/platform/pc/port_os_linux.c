// port_os.h on Linux (x86-64, linked at a fixed address below 2 GB: tools/native/build.py).
#ifdef __linux__
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/personality.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>

#include "port.h"
#include "port_os.h"

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

// ---- start ----

#define STACK_AT 0x0C000000u // between the ROM and the program, out of the heap's way
#define STACK_BYTES (16u << 20)
static ucontext_t sBack, sRun;
static int (*sMain)(int, char **);
static int sArgc, sCode;
static char **sArgv;

static void run_main(void) {
    sCode = sMain(sArgc, sArgv);
}

// The system puts the stack and the big allocations near the top of the 64-bit space. Here the heap is only the
// program's own (brk, which grows from the program's end: 1 GB of room or more), and the main thread moves to a low stack.
int port_os_main(int (*run)(int argc, char **argv), int argc, char **argv) {
    char *stack;
    if ((uintptr_t)sbrk(0) > 0x40000000u && !(personality(0xFFFFFFFF) & ADDR_NO_RANDOMIZE)) {
        // the heap was given a random start too high (up to 1 GB on new kernels): again, without that
        personality(personality(0xFFFFFFFF) | ADDR_NO_RANDOMIZE);
        execv("/proc/self/exe", argv);
    }
    mallopt(M_MMAP_MAX, 0);
    mallopt(M_ARENA_MAX, 1);
    stack = mmap((void *)(uintptr_t)STACK_AT, STACK_BYTES, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (stack != (char *)(uintptr_t)STACK_AT || (uintptr_t)sbrk(0) > 0x40000000u) {
        fprintf(stderr, "port: no memory below 2 GB (%s)\n", strerror(errno));
        return 1;
    }
    mprotect(stack, 0x10000, PROT_NONE); // a stack that overflows faults
    getcontext(&sRun);
    sRun.uc_stack.ss_sp = stack;
    sRun.uc_stack.ss_size = STACK_BYTES;
    sRun.uc_link = &sBack;
    sMain = run, sArgc = argc, sArgv = argv;
    makecontext(&sRun, run_main, 0);
    swapcontext(&sBack, &sRun);
    return sCode;
}

// ---- memory ----

// Nothing is at the GBA's addresses in a new process (the program is above them, the libraries and the stack near the
// top), so they are mapped straight away. PROT_EXEC is left out: a call into the ROM must fault (port_mem.c).
int port_os_map(const struct PortRegion *r, int n) {
    int i;
    for (i = 0; i < n; i++) {
        uint32_t size = (r[i].size + 0xFFFF) & ~0xFFFFu, k;
        int fd = -1, flags = MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE;
        if (r[i].copies > 1) { // one file in memory, seen at each copy's address
            fd = memfd_create(r[i].name, MFD_CLOEXEC);
            if (fd < 0 || ftruncate(fd, size)) {
                fprintf(stderr, "port: cannot make %s's memory (%s)\n", r[i].name, strerror(errno));
                return 0;
            }
            flags = MAP_SHARED;
        }
        for (k = 0; k < r[i].copies; k++) {
            void *at = (void *)(uintptr_t)(r[i].base + k * size);
            void *p = mmap(at, size, PROT_READ | PROT_WRITE, flags | MAP_FIXED_NOREPLACE, fd, 0);
            if (p != at) {
                fprintf(stderr, "port: cannot map %s at %08X (%s)\n", r[i].name, (unsigned)(uintptr_t)at,
                        p == MAP_FAILED ? strerror(errno) : "another address came back");
                return 0;
            }
        }
        if (fd >= 0)
            close(fd);
    }
    return 1;
}

// Asks the kernel for the bytes, so a bad address is an error and not a fault; safe in a signal handler.
int port_os_readable(uintptr_t addr, uint32_t n) {
    char buf[16];
    struct iovec to = {buf, n < sizeof(buf) ? n : sizeof(buf)}, from = {(void *)addr, to.iov_len};
    return process_vm_readv(getpid(), &to, 1, &from, 1, 0) == (ssize_t)to.iov_len;
}

#define PF_WRITE 2 // the page fault's error code bits
#define PF_EXEC 16

static void on_fault(int sig, siginfo_t *si, void *uc) {
    greg_t *g = ((ucontext_t *)uc)->uc_mcontext.gregs;
    uintptr_t pc = (uintptr_t)g[REG_RIP], addr = (uintptr_t)si->si_addr;
    if (sig == SIGFPE && si->si_code == FPE_INTDIV) {
        // The GBA's division routines (libgcc.s __divsi3 / __udivsi3 / ...) return 0 for a division by zero.
        int len = port_fault_div_length((const uint8_t *)pc);
        if (len) {
            g[REG_RAX] = g[REG_RDX] = 0;
            g[REG_RIP] += len;
            return;
        }
    }
    if (sig == SIGSEGV && addr == pc) {
        uintptr_t sp = (uintptr_t)g[REG_RSP];
        uint32_t to = port_fault_call(addr, port_os_readable(sp, 8) ? *(uintptr_t *)sp : 0);
        if (to) {
            g[REG_RIP] = (greg_t)to;
            return;
        }
    } else if (sig == SIGSEGV || sig == SIGBUS) {
        port_fault_report(g[REG_ERR] & PF_EXEC ? "exec" : g[REG_ERR] & PF_WRITE ? "write" : "read", addr, pc,
                          (uintptr_t)g[REG_RBP]);
    } else {
        uint32_t off = 0;
        fprintf(stderr, "port: signal %d in %s+0x%X (frame %d)\n", sig, port_native_name(pc, &off),
                port_native_off(pc), gPortFrame);
    }
    fflush(stderr);
    signal(sig, SIG_DFL); // the instruction runs again and ends the program as the system does
}

void port_os_fault_handler(void) {
    static const int kSignals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL};
    struct sigaction sa;
    unsigned i;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    for (i = 0; i < sizeof(kSignals) / sizeof(kSignals[0]); i++)
        sigaction(kSignals[i], &sa, NULL);
}

// ---- watchdog ----

#define STACK_MAX 32
static pthread_t sGame;
static volatile uintptr_t sStack[STACK_MAX];
static volatile int sStackN; // 0 while the game thread has not answered

// Runs on the game's thread: where it was.
static void on_ask(int sig, siginfo_t *si, void *uc) {
    greg_t *g = ((ucontext_t *)uc)->uc_mcontext.gregs;
    uintptr_t frame = (uintptr_t)g[REG_RBP];
    int n = 1, err = errno;
    (void)sig, (void)si;
    sStack[0] = (uintptr_t)g[REG_RIP];
    while (n < STACK_MAX && frame > 0x10000 && !(frame & 7) && port_os_readable(frame, 16)) {
        uintptr_t up = ((uintptr_t *)frame)[0];
        sStack[n++] = ((uintptr_t *)frame)[1];
        if (up <= frame)
            break;
        frame = up;
    }
    sStackN = n;
    errno = err;
}

int port_os_game_stack(uintptr_t *out, int max) {
    int i, n;
    sStackN = 0;
    pthread_kill(sGame, SIGUSR2);
    for (i = 0; i < 100 && !sStackN; i++)
        usleep(10000);
    n = sStackN < max ? sStackN : max;
    for (i = 0; i < n; i++)
        out[i] = sStack[i];
    return n;
}

static void *watch(void *second) {
    for (;;) {
        sleep(1);
        ((void (*)(void))second)();
    }
    return NULL;
}

void port_os_watch(void (*second)(void)) {
    struct sigaction sa;
    pthread_t t;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_ask;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGUSR2, &sa, NULL);
    sGame = pthread_self();
    if (!pthread_create(&t, NULL, watch, (void *)second))
        pthread_detach(t);
}

// ---- files ----

void port_os_mkdir(const char *dir) {
    mkdir(dir, 0755);
}

int port_os_replace(const char *from, const char *to) {
    return rename(from, to) == 0;
}

// Runs a picker program (no shell) and reads the path it prints. The window's events are kept moving meanwhile, or the
// desktop would call the game stuck. -1: the program is not there.
static int run_picker(char *const argv[], char *out, size_t n) {
    int fd[2], status = 0;
    size_t len = 0;
    pid_t pid;
    if (pipe2(fd, O_CLOEXEC))
        return -1;
    pid = fork();
    if (pid == 0) {
        dup2(fd[1], 1);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(fd[1]);
    if (pid < 0) {
        close(fd[0]);
        return -1;
    }
    for (;;) {
        struct pollfd p = {fd[0], POLLIN, 0};
        char buf[512];
        ssize_t got;
        SDL_PumpEvents();
        if (poll(&p, 1, 16) <= 0)
            continue;
        got = read(fd[0], buf, sizeof(buf));
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
            break;
        if (len + got < n)
            memcpy(out + len, buf, got), len += got;
    }
    close(fd[0]);
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    SDL_FlushEvents(SDL_KEYDOWN, SDL_MOUSEWHEEL); // what was pressed on the game while the picker was open
    out[len] = 0;
    out[strcspn(out, "\r\n")] = 0;
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127)
        return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 && out[0] != 0;
}

int port_os_pick(int kind, const char *title, char *out, size_t n) {
    char t[256];
    const char *home = getenv("HOME"), *desk = getenv("XDG_CURRENT_DESKTOP");
    char *zenity[] = {"zenity", "--file-selection", t, kind == PORT_PICK_SAVE ? "--file-filter=Medabots | *.sav *.srm *.SAV *.SRM"
                                                                              : "--file-filter=Game Boy Advance | *.gba *.GBA",
                      "--file-filter=* | *", NULL};
    char *kdialog[] = {"kdialog", "--title", t + 8, "--getopenfilename", (char *)(home ? home : "/"),
                       kind == PORT_PICK_SAVE ? "Medabots (*.sav *.srm *.SAV *.SRM)\nAll (*)" : "Game Boy Advance (*.gba *.GBA)\nAll (*)", NULL};
    int kde = desk && strstr(desk, "KDE") != NULL, r;
    snprintf(t, sizeof(t), "--title=%s", title && *title ? title : "Meda2 ReCore");
    out[0] = 0;
    r = run_picker(kde ? kdialog : zenity, out, n);
    return r >= 0 ? r : run_picker(kde ? zenity : kdialog, out, n);
}
#endif
