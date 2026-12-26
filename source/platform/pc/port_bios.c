// BIOS calls, the assembly library routines and the EEPROM, written in C for the PC build
// (asm/lib/syscall.s, libgcc.s, eeprom.s and crt0.s in the GBA build).
#include <math.h>
#include <string.h>

#include "port_game.h"
#include "port.h"

void port_icon_copied(const void *src, void *dst, unsigned int bytes); // port_mod_medals.c: Medal icons into VRAM

void CpuSet(const void *src, void *dest, u32 control) {
    u32 count = control & 0x1FFFFF;
    int fill = (control >> 24) & 1;
    if ((control >> 26) & 1) {
        const u32 *s = src;
        u32 *d = dest;
        u32 v = *s;
        while (count--)
            *d++ = fill ? v : *s++;
    } else {
        const u16 *s = src;
        u16 *d = dest;
        u16 v = *s;
        while (count--)
            *d++ = fill ? v : *s++;
    }
    port_icon_copied(fill ? NULL : src, dest, (control & 0x1FFFFF) * ((control >> 26) & 1 ? 4 : 2));
}

void CpuFastSet(const void *src, void *dest, u32 control) {
    u32 count = ((control & 0x1FFFFF) + 7) & ~7u;
    int fill = (control >> 24) & 1;
    const u32 *s = src;
    u32 *d = dest;
    u32 v = *s;
    u32 bytes = count * 4;
    while (count--)
        *d++ = fill ? v : *s++;
    port_icon_copied(fill ? NULL : src, dest, bytes);
}

s32 Div(s32 num, s32 denom) {
    return denom ? num / denom : 0;
}

s32 DivArm(s32 denom, s32 num) {
    return denom ? num / denom : 0;
}

s32 Mod(s32 num, s32 denom) {
    return denom ? num % denom : 0;
}

u32 Sqrt(u32 n) {
    u32 r = (u32)sqrt((double)n);
    while (r * r > n)
        r--;
    while ((r + 1) * (r + 1) <= n)
        r++;
    return r;
}

const u8 *port_art_override(const void *src, u32 *size);

static void lz77(const void *src, void *dst) {
    const u8 *s = src;
    u8 *d = dst;
    {   // the language's version of this graphic (port_game_text.c)
        u32 n;
        const u8 *own = port_art_override(src, &n);
        if (own) {
            memcpy(dst, own, n);
            return;
        }
    }
    u32 size = (s[1] | (s[2] << 8) | (s[3] << 16)), out = 0;
    s += 4;
    while (out < size) {
        u8 flags = *s++;
        int i;
        for (i = 0; i < 8 && out < size; i++, flags <<= 1) {
            if (flags & 0x80) {
                u32 len = (s[0] >> 4) + 3, disp = (((s[0] & 0xF) << 8) | s[1]) + 1;
                s += 2;
                while (len-- && out < size) {
                    d[out] = d[out - disp];
                    out++;
                }
            } else {
                d[out++] = *s++;
            }
        }
    }
}

void LZ77UnCompWram(const void *src, void *dst) {
    lz77(src, dst);
}

void LZ77UnCompVram(const void *src, void *dst) {
    lz77(src, dst);
}

void ObjAffineSet(struct ObjAffineSrcData *src, void *dest, s32 count, s32 offset) {
    u8 *d = dest;
    while (count-- > 0) {
        double a = (src->rotation >> 8) * (2.0 * 3.14159265358979323846 / 256.0);
        s32 c = (s32)floor(cos(a) * 0x4000 + 0.5), s = (s32)floor(sin(a) * 0x4000 + 0.5);
        *(s16 *)d = (s16)((src->xScale * c) >> 14);
        d += offset;
        *(s16 *)d = (s16)(-(src->xScale * s) >> 14);
        d += offset;
        *(s16 *)d = (s16)((src->yScale * s) >> 14);
        d += offset;
        *(s16 *)d = (s16)((src->yScale * c) >> 14);
        d += offset;
        src++;
    }
}

void *memcpy_optimized(void *dst, const void *src, u32 n) {
    return memmove(dst, src, n);
}

void *custom_memset(void *dst, int c, u32 n) {
    return memset(dst, c, n);
}

// Called only through their copies in IWRAM (see port_mem.c); kept so the CpuSet copies have a source.
void irq_dispatch_arm(void) {
}

void link_buffer_swap_arm(void) {
}
