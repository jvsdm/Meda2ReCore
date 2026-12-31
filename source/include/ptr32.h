#ifndef GUARD_PTR32_H
#define GUARD_PTR32_H
// PTR32: a pointer kept in memory as the GBA's 4 bytes. The PC build is a 64-bit program (PORT_PTR32, set by
// tools/native/build.py; Clang only), but the game's data, its structs and the addresses inside the ROM image are the
// GBA's: every pointer that is a struct's field, a global, an array's element or another pointer's target has it
// (`struct Foo *PTR32 next;`, `u8 *PTR32 *list`). A local variable or a parameter holding a pointer needs none. The
// program, its heap and its stack stay below 2 GB, so nothing is lost. Nothing on the GBA build.
// Clang 23.1 stops at `c ? local : stored` (one pointer of each width): written as an if.
#ifdef PORT_PTR32
#ifdef _WIN32
#include <_mingw.h> // it defines __ptr32 as nothing: included first, then undone
#undef __ptr32
#endif
#define PTR32 __ptr32
typedef char ptr32_is_4_bytes[sizeof(char *PTR32) == 4 ? 1 : -1];
#else
#define PTR32
#endif
#endif
