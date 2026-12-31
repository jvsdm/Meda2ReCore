// What the PC build asks of the operating system, one file for each: port_os_win.c, port_os_linux.c. The rest of
// platform/pc is the same C on both (SDL2 does the window, the sound and the controllers).
#ifndef GUARD_PORT_OS_H
#define GUARD_PORT_OS_H

#include <stddef.h>
#include <stdint.h>

// Runs the program with its stack and its heap below 2 GB, where the game can keep their addresses in 4 bytes
// (include/ptr32.h). The first thing main() does.
int port_os_main(int (*run)(int argc, char **argv), int argc, char **argv);

// ---- memory (port_mem.c) ----
struct PortRegion {
    uint32_t base, size;
    const char *name;
    uint32_t copies; // > 1: the same memory seen again right after it (the GBA mirrors EWRAM every 256 KB; the
                     // game writes its item / shop lists at 0x02040000 and reads them at 0x02000000)
};
// Maps the GBA's areas at their own addresses, readable and writable, never executable. 0: could not (said on stderr).
int port_os_map(const struct PortRegion *r, int n);
// Sends a faulting call, a division by zero and the crash report to port_mem.c (below).
void port_os_fault_handler(void);
int port_os_readable(uintptr_t addr, uint32_t n);

// port_mem.c, for the fault handlers
uint32_t port_fault_call(uintptr_t addr, uintptr_t caller); // the native function of a call to addr; 0: none (said)
int port_fault_div_length(const uint8_t *p);              // the x86 div / idiv at p, 0 if it is not one
void port_fault_report(const char *what, uintptr_t addr, uintptr_t pc, uintptr_t frame);

// ---- watchdog (port_watchdog.c) ----
void port_os_watch(void (*second)(void)); // calls it every second in a thread; called on the game's thread
// The game thread's place now: out[0] its instruction, then the callers (frame pointers). Returns how many.
int port_os_game_stack(uintptr_t *out, int max);

// ---- files ----
void port_os_mkdir(const char *dir);
int port_os_replace(const char *from, const char *to); // renames over to; 1 done
enum { PORT_PICK_ROM, PORT_PICK_SAVE };
// The system's file picker; out: the path in UTF-8, as SDL_LoadFile reads it. 1 chosen, 0 cancelled, -1 no picker
// on this system (Linux without zenity or kdialog).
int port_os_pick(int kind, const char *title, char *out, size_t n);

// port_os.c: a folder's names, always in the same order (letters without case, as Windows gives them): Linux gives
// them in any order, and the order decides which of a mod's files gets a slot first.
struct PortDirent {
    char *d_name;
};
typedef struct PortDir PortDir;
PortDir *port_opendir(const char *dir);
struct PortDirent *port_readdir(PortDir *d);
void port_rewinddir(PortDir *d);
void port_closedir(PortDir *d);

#endif
