// The four DMA channels. Immediate transfers run when the game writes the control word (DMA_KICK in io_reg.h);
// HBlank and VBlank transfers are latched at each VBlank and run by the frame loop. Sound FIFO transfers (timing 3)
// are left to the audio code.

#include "port_game.h"
#include "port.h"

struct DmaState {
    int active;
    u32 src, dst, ctrl, dstStart;
};

static struct DmaState sDma[4];

static volatile u32 *dma_regs(int ch) {
    return (volatile u32 *)(0x040000B0 + ch * 12);
}

static void transfer(int ch, struct DmaState *st) {
    u32 ctrl = st->ctrl;
    u32 count = ctrl & 0xFFFF;
    int wide = (ctrl >> 26) & 1, step = wide ? 4 : 2;
    int dmode = (ctrl >> 21) & 3, smode = (ctrl >> 23) & 3;
    u32 s = st->src, d = st->dst;
    if (count == 0)
        count = ch == 3 ? 0x10000 : 0x4000;
    {
        // the BG2 / BG3 reference registers this transfer writes (fixed destination: only the first one)
        u32 end = d + (dmode == 2 ? step : count * step), r;
        for (r = 0; r < 4; r++) {
            u32 at = 0x04000028 + (r >> 1) * 0x10 + (r & 1) * 4;
            if (d < at + 4 && end > at)
                gPortAffineReload |= 1 << r;
        }
    }
    while (count--) {
        if (wide)
            *(u32 *)(uintptr_t)(d & ~3u) = *(const u32 *)(uintptr_t)(s & ~3u);
        else
            *(u16 *)(uintptr_t)(d & ~1u) = *(const u16 *)(uintptr_t)(s & ~1u);
        if (smode == 0)
            s += step;
        else if (smode == 1)
            s -= step;
        if (dmode == 0 || dmode == 3)
            d += step;
        else if (dmode == 1)
            d -= step;
    }
    st->src = s;
    st->dst = dmode == 3 ? st->dstStart : d;
}

static void latch(int ch) {
    volatile u32 *r = dma_regs(ch);
    struct DmaState *st = &sDma[ch];
    st->src = r[0];
    st->dst = st->dstStart = r[1];
    st->ctrl = r[2];
    st->active = 1;
}

static void finish(int ch) {
    volatile u32 *r = dma_regs(ch);
    if (!((sDma[ch].ctrl >> 25) & 1)) {
        r[2] &= ~0x80000000u;
        sDma[ch].active = 0;
    }
}

void port_dma_kick(int ch) {
    volatile u32 *r = dma_regs(ch);
    u32 ctrl = r[2];
    if (!(ctrl & 0x80000000u))
        return;
    if (((ctrl >> 28) & 3) == 3) {
        port_audio_dma_start(ch);
        return;
    }
    if (((ctrl >> 28) & 3) == 0) {
        latch(ch);
        transfer(ch, &sDma[ch]);
        r[2] &= ~0x80000000u;
        sDma[ch].active = 0;
    }
}

void port_dma_vblank(void) {
    int ch;
    for (ch = 0; ch < 4; ch++) {
        u32 ctrl = dma_regs(ch)[2];
        int timing = (ctrl >> 28) & 3;
        if (!(ctrl & 0x80000000u) || timing == 0 || timing == 3) {
            sDma[ch].active = 0;
            continue;
        }
        latch(ch);
        if (timing == 1) {
            transfer(ch, &sDma[ch]);
            finish(ch);
        }
    }
}

void port_dma_hblank(void) {
    int ch;
    for (ch = 0; ch < 4; ch++) {
        struct DmaState *st = &sDma[ch];
        u32 ctrl = dma_regs(ch)[2];
        if (!(ctrl & 0x80000000u)) {
            st->active = 0;
            continue;
        }
        if (((ctrl >> 28) & 3) != 2)
            continue;
        if (!st->active)
            latch(ch);
        transfer(ch, st);
        finish(ch);
    }
}
