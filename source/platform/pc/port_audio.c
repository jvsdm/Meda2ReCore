// GBA sound hardware for the PC build, mixed at 48 kHz.
//
// The game's sound driver (src/audio/sound_driver.c) programs the hardware: the PSG channels 1-4 through their
// registers, and the two Direct Sound channels by pointing DMA 1 / 2 at an 8-bit sample and setting timer 0 / 1 to
// its rate. Each timer overflow plays the next byte of the FIFO; when the FIFO is half empty the DMA refills it with
// 16 bytes and raises its interrupt, whose handler (dma1_irq_sound / dma2_irq_sound) follows the sample (loop, end).
// This file plays that part once per frame, right after the VBlank handler, which is where the driver writes.
//
// PSG register writes are picked up once a frame: a set trigger bit (bit 15 of the frequency register) starts the
// note and is cleared again, as on the GBA where it reads back as 0.
#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port_game.h"
#include "port.h"
#include "port_options.h"
#include "port_music.h"

#define RATE 48000
#define CPU_HZ 16777216.0
#define CYCLES_PER_SAMPLE (CPU_HZ / RATE)
#define FRAME_CYCLES 280896.0 // 228 lines of 1232 cycles

#define IO16(o) (*(volatile u16 *)(uintptr_t)(0x04000000 + (o)))
#define IO32(o) (*(volatile u32 *)(uintptr_t)(0x04000000 + (o)))

// ---- Direct Sound ----

struct Fifo {
    s8 q[32];
    int rd, len;
    s8 cur; // byte being played
};

static struct Fifo sFifo[2];
static u32 sDmaSrc[4];
static double sTimerCount[2];
static int sTimerOn[2];

static void fifo_push(struct Fifo *f, s8 v) {
    if (f->len < 32) {
        f->q[(f->rd + f->len) & 31] = v;
        f->len++;
    }
}

void port_sound_fifo_preload(int n, const void *src) {
    struct Fifo *f = &sFifo[n - 1];
    const s8 *s = src;
    int i;
    f->rd = f->len = 0;
    for (i = 0; i < 32; i++)
        fifo_push(f, s[i]);
}

void port_audio_dma_start(int ch) {
    sDmaSrc[ch] = IO32(0xB0 + ch * 12);
}

// The DMA channel that feeds FIFO f, or -1.
static int fifo_dma(int f) {
    int ch;
    for (ch = 1; ch <= 2; ch++) {
        u32 ctrl = IO32(0xB0 + ch * 12 + 8);
        if ((ctrl & 0x80000000u) && ((ctrl >> 28) & 3) == 3 && IO32(0xB0 + ch * 12 + 4) == 0x040000A0u + f * 4)
            return ch;
    }
    return -1;
}

static void fifo_pop(int f) {
    struct Fifo *fi = &sFifo[f];
    if (fi->len > 0) {
        fi->cur = fi->q[fi->rd];
        fi->rd = (fi->rd + 1) & 31;
        fi->len--;
    }
    if (fi->len <= 16) {
        int ch = fifo_dma(f), i;
        if (ch < 0)
            return;
        for (i = 0; i < 16; i++)
            fifo_push(fi, *(const s8 *)(uintptr_t)(sDmaSrc[ch] + i));
        sDmaSrc[ch] += 16;
        if ((IO32(0xB0 + ch * 12 + 8) & 0x40000000u) && REG_IME && (REG_IE & (0x100 << ch)))
            gIntrTable[4 + ch]();
    }
}

static void run_timers(double cycles) {
    static const int kPrescale[4] = {1, 64, 256, 1024};
    int t;
    for (t = 0; t < 2; t++) {
        u16 ctl = IO16(0x102 + t * 4), reload = IO16(0x100 + t * 4);
        double period = 0x10000 - reload;
        if (!(ctl & 0x80)) {
            sTimerOn[t] = 0;
            continue;
        }
        if (!sTimerOn[t]) {
            sTimerOn[t] = 1;
            sTimerCount[t] = 0;
        }
        sTimerCount[t] += cycles / kPrescale[ctl & 3];
        while (sTimerCount[t] >= period) {
            u16 h = IO16(0x82);
            sTimerCount[t] -= period;
            if (((h >> 10) & 1) == t)
                fifo_pop(0);
            if (((h >> 14) & 1) == t)
                fifo_pop(1);
        }
    }
}

// ---- PSG ----

struct Psg {
    int on, vol, envDir, envPeriod, envTimer, len, lenEn, duty, freq;
    double phase;
    int sweepPeriod, sweepTimer, sweepShift, sweepNeg;
    int volCode, force, dim, bank; // wave
    int width7, ratio, shift;      // noise
    u16 lfsr;
};

static struct Psg sPsg[4];
static u8 sWave[2][16];
static double sSeqCycles;
static int sSeqStep;

void port_sound_wave_loaded(void) {
    int bank = (IO16(0x70) >> 6) & 1;
    memcpy(sWave[bank], (const void *)(uintptr_t)0x04000090, 16);
}

static void env_load(struct Psg *p, u16 env) {
    p->vol = env >> 12;
    p->envDir = (env >> 11) & 1;
    p->envPeriod = (env >> 8) & 7;
    p->envTimer = p->envPeriod;
    if (!(env & 0xF800))
        p->on = 0; // DAC off
}

static void poll_square(int i, u16 env, volatile u16 *xreg) {
    struct Psg *p = &sPsg[i];
    u16 x = *xreg;
    p->freq = x & 0x7FF;
    p->lenEn = (x >> 14) & 1;
    p->duty = (env >> 6) & 3;
    if (x & 0x8000) {
        p->on = 1;
        p->len = 64 - (env & 63);
        p->phase = 0;
        env_load(p, env);
        if (i == 0) {
            u16 sw = IO16(0x60);
            p->sweepShift = sw & 7;
            p->sweepNeg = (sw >> 3) & 1;
            p->sweepPeriod = (sw >> 4) & 7;
            p->sweepTimer = p->sweepPeriod ? p->sweepPeriod : 8;
        }
        *xreg = x & 0x7FFF;
    } else if (!(env & 0xF800)) {
        p->on = 0;
    }
}

static void poll_psg(void) {
    struct Psg *w = &sPsg[2], *n = &sPsg[3];
    u16 l, h, x;
    if (getenv("MEDABOTS_AUDIO_TRACE") && gPortFrame % 30 == 0)
        fprintf(stderr, "f%d 60:%04X %04X %04X 68:%04X %04X 70:%04X %04X %04X 78:%04X %04X 80:%04X %04X %04X\n",
                gPortFrame, IO16(0x60), IO16(0x62), IO16(0x64), IO16(0x68), IO16(0x6C), IO16(0x70), IO16(0x72),
                IO16(0x74), IO16(0x78), IO16(0x7C), IO16(0x80), IO16(0x82), IO16(0x84));
    poll_square(0, IO16(0x62), &IO16(0x64));
    poll_square(1, IO16(0x68), &IO16(0x6C));

    l = IO16(0x70);
    h = IO16(0x72);
    x = IO16(0x74);
    w->freq = x & 0x7FF;
    w->lenEn = (x >> 14) & 1;
    w->volCode = (h >> 13) & 3;
    w->force = (h >> 15) & 1;
    w->dim = (l >> 5) & 1;
    w->bank = (l >> 6) & 1;
    if (x & 0x8000) {
        w->on = 1;
        w->len = 256 - (h & 0xFF);
        w->phase = 0;
        IO16(0x74) = x & 0x7FFF;
    }
    if (!(l & 0x80))
        w->on = 0;

    l = IO16(0x78);
    h = IO16(0x7C);
    n->ratio = h & 7;
    n->width7 = (h >> 3) & 1;
    n->shift = (h >> 4) & 15;
    n->lenEn = (h >> 14) & 1;
    if (h & 0x8000) {
        n->on = 1;
        n->len = 64 - (l & 63);
        n->lfsr = n->width7 ? 0x40 : 0x4000;
        n->phase = 0;
        env_load(n, l);
        IO16(0x7C) = h & 0x7FFF;
    } else if (!(l & 0xF800)) {
        n->on = 0;
    }
}

// 512 Hz: length at 256 Hz, sweep at 128 Hz, envelope at 64 Hz.
static void sequencer_step(void) {
    int i;
    if (!(sSeqStep & 1))
        for (i = 0; i < 4; i++)
            if (sPsg[i].on && sPsg[i].lenEn && sPsg[i].len > 0 && --sPsg[i].len == 0)
                sPsg[i].on = 0;
    if (sSeqStep == 2 || sSeqStep == 6) {
        struct Psg *p = &sPsg[0];
        if (p->on && --p->sweepTimer <= 0) {
            p->sweepTimer = p->sweepPeriod ? p->sweepPeriod : 8;
            if (p->sweepPeriod && p->sweepShift) {
                int d = p->freq >> p->sweepShift, nf = p->sweepNeg ? p->freq - d : p->freq + d;
                if (nf > 0x7FF) {
                    p->on = 0;
                } else if (nf >= 0) {
                    p->freq = nf;
                    IO16(0x64) = (IO16(0x64) & ~0x7FF) | nf;
                }
            }
        }
    }
    if (sSeqStep == 7)
        for (i = 0; i < 4; i++) {
            struct Psg *p = &sPsg[i];
            if (i == 2 || !p->envPeriod || --p->envTimer > 0)
                continue;
            p->envTimer = p->envPeriod;
            if (p->envDir && p->vol < 15)
                p->vol++;
            else if (!p->envDir && p->vol > 0)
                p->vol--;
        }
    sSeqStep = (sSeqStep + 1) & 7;
}

static int psg_sample(int i) {
    static const double kDuty[4] = {0.125, 0.25, 0.5, 0.75};
    struct Psg *p = &sPsg[i];
    if (!p->on)
        return 0;
    if (i < 2) {
        p->phase += 131072.0 / (2048 - p->freq) / RATE;
        p->phase -= floor(p->phase);
        return p->phase < kDuty[p->duty] ? p->vol : 0;
    }
    if (i == 2) {
        static const int kShift[4] = {4, 0, 1, 2};
        int n = p->dim ? 64 : 32, pos, b, s;
        p->phase += 2097152.0 / (2048 - p->freq) / RATE;
        p->phase = fmod(p->phase, n);
        pos = (int)p->phase;
        b = p->dim ? (p->bank ^ (pos >> 5)) : p->bank;
        s = sWave[b][(pos & 31) >> 1];
        s = (pos & 1) ? (s & 15) : (s >> 4);
        return p->force ? s * 3 / 4 : (s >> kShift[p->volCode]);
    }
    {
        double clock = 524288.0 / (p->ratio ? p->ratio : 0.5) / (1 << (p->shift + 1));
        p->phase += clock / RATE;
        while (p->phase >= 1) {
            int bit = (p->lfsr ^ (p->lfsr >> 1)) & 1;
            p->phase -= 1;
            p->lfsr = (u16)((p->lfsr >> 1) | (bit << 14));
            if (p->width7)
                p->lfsr = (u16)((p->lfsr & ~0x40) | (bit << 6));
        }
        return (p->lfsr & 1) ? 0 : p->vol;
    }
}

// ---- Output ----

static SDL_AudioDeviceID sDev;
static int sSolo = 0x3F; // debug: MEDABOTS_AUDIO_SOLO = hex mask of the channels heard (PSG 1-4, A, B)
static FILE *sWav;
static u32 sWavBytes;
static double sCycleDebt;
static double sDcInL, sDcOutL, sDcInR, sDcOutR, sLpL, sLpR;

static void mix_one(s16 *out) {
    u16 l = IO16(0x80), h = IO16(0x82);
    int psg[4], i, left = 0, right = 0, dsA, dsB;
    double L, R;
    for (i = 0; i < 4; i++)
        psg[i] = (sSolo >> i) & 1 ? psg_sample(i) : (psg_sample(i), 0);
    if (!(IO16(0x84) & 0x80)) {
        out[0] = out[1] = 0;
        return;
    }
    for (i = 0; i < 4; i++) {
        if ((l >> (12 + i)) & 1)
            left += psg[i];
        if ((l >> (8 + i)) & 1)
            right += psg[i];
    }
    left *= ((l >> 4) & 7) + 1;
    right *= (l & 7) + 1;
    if ((h & 3) == 0) {
        left >>= 2;
        right >>= 2;
    } else if ((h & 3) == 1) {
        left >>= 1;
        right >>= 1;
    }
    dsA = (sSolo & 0x10) ? sFifo[0].cur * ((h & 4) ? 4 : 2) : 0;
    dsB = (sSolo & 0x20) ? sFifo[1].cur * ((h & 8) ? 4 : 2) : 0;
    if (h & 0x200)
        left += dsA;
    if (h & 0x100)
        right += dsA;
    if (h & 0x2000)
        left += dsB;
    if (h & 0x1000)
        right += dsB;

    // DC blocker (the PSG only goes up from 0), then a gentle low-pass.
    sDcOutL = left - sDcInL + 0.995 * sDcOutL;
    sDcInL = left;
    sDcOutR = right - sDcInR + 0.995 * sDcOutR;
    sDcInR = right;
    sLpL += (sDcOutL - sLpL) * 0.75;
    sLpR += (sDcOutR - sLpR) * 0.75;
    L = sLpL * 28 * gPortVolume / 10; // the options' volume (0-10)
    R = sLpR * 28 * gPortVolume / 10;
    out[0] = (s16)(L > 32767 ? 32767 : L < -32768 ? -32768 : L);
    out[1] = (s16)(R > 32767 ? 32767 : R < -32768 ? -32768 : R);
}

static void wav_header(u32 dataBytes) {
    u32 v;
    fseek(sWav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, sWav);
    v = 36 + dataBytes;
    fwrite(&v, 4, 1, sWav);
    fwrite("WAVEfmt ", 1, 8, sWav);
    v = 16;
    fwrite(&v, 4, 1, sWav);
    {
        u16 fmt = 1, chans = 2, bits = 16, align = 4;
        u32 rate = RATE, bps = RATE * 4;
        fwrite(&fmt, 2, 1, sWav);
        fwrite(&chans, 2, 1, sWav);
        fwrite(&rate, 4, 1, sWav);
        fwrite(&bps, 4, 1, sWav);
        fwrite(&align, 2, 1, sWav);
        fwrite(&bits, 2, 1, sWav);
    }
    fwrite("data", 1, 4, sWav);
    fwrite(&dataBytes, 4, 1, sWav);
    fseek(sWav, 0, SEEK_END);
}

int port_audio_init(const char *wavPath, int quiet) {
    const char *solo = getenv("MEDABOTS_AUDIO_SOLO");
    if (solo)
        sSolo = (int)strtol(solo, NULL, 16);
    if (wavPath) {
        sWav = fopen(wavPath, "wb");
        if (sWav)
            wav_header(0);
    }
    if (!quiet && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want, have;
        memset(&want, 0, sizeof(want));
        want.freq = RATE;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 1024;
        sDev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
        if (sDev) {
            static s16 silence[RATE / 20 * 2];
            SDL_QueueAudio(sDev, silence, sizeof(silence));
            SDL_PauseAudioDevice(sDev, 0);
        }
    }
    return 1;
}

void port_audio_frame(void) {
    static s16 buf[2 * 1024];
    int n = 0;
    poll_psg();
    sCycleDebt += FRAME_CYCLES;
    while (sCycleDebt >= CYCLES_PER_SAMPLE && n < 1024) {
        sCycleDebt -= CYCLES_PER_SAMPLE;
        run_timers(CYCLES_PER_SAMPLE);
        sSeqCycles += CYCLES_PER_SAMPLE;
        while (sSeqCycles >= 32768) {
            sSeqCycles -= 32768;
            sequencer_step();
        }
        mix_one(&buf[n * 2]);
        n++;
    }
    port_music_mix(buf, n); // a mod's .ogg in place of the song (port_music.c)
    if (sWav) {
        fwrite(buf, 4, n, sWav);
        sWavBytes += n * 4;
    }
    // Keep at most ~120 ms queued; when running fast, sound is dropped instead of piling up.
    if (sDev && SDL_GetQueuedAudioSize(sDev) < RATE * 4 * 12 / 100)
        SDL_QueueAudio(sDev, buf, n * 4);
}

// With sound on, the sound card's clock sets the pace: wait while more than ~60 ms is queued. Returns 0 when
// there is no sound device (the frame timer paces instead).
int port_audio_pace(void) {
    if (!sDev)
        return 0;
    while (SDL_GetQueuedAudioSize(sDev) > RATE * 4 * 6 / 100)
        SDL_Delay(1);
    return 1;
}

void port_audio_close(void) {
    if (sWav) {
        wav_header(sWavBytes);
        fclose(sWav);
        sWav = NULL;
    }
}
