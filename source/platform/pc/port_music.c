// Music in mods: music/NNN.ogg in place of the game's song NNN (port_music.h).
//
// The .ogg is streamed: stb_vorbis decodes a block at a time in port_audio_frame (the main thread, as is the sound
// driver that starts and fades songs), and each 48 kHz sample is read between two of the song's samples (linear).
// Loop points come from the file's LOOPSTART and LOOPLENGTH (or LOOPEND) comments, in samples, the way RPG Maker
// reads them; without them the whole song loops.
#define STB_VORBIS_HEADER_ONLY
#include "third_party/stb_vorbis.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "port_os.h"
#include "port_music.h"
#include "port_options.h"
#include "port_rulesets.h"

#define MAX_MODS 64
#define OUT_RATE 48000.0
#define FRAME_SAMPLES (OUT_RATE / 59.7275) // samples of one game frame (fades count frames)
#define BLOCK 2048

struct ModMusic {
    char id[64];
    char dir[1024];
    int count;
    uint8_t has[PORT_MUSIC_IDS];
};

static struct ModMusic sMods[MAX_MODS];
static int sNMods;
static struct ModMusic *sApplied;
static int sLocked; // port_music_use: port_music_apply keeps it
int gPortSongLock = -1; // --song ID (src/audio/sound_driver.c)

static struct ModMusic *mod_of(const char *id) {
    int i;
    for (i = 0; i < sNMods; i++)
        if (!strcmp(sMods[i].id, id))
            return &sMods[i];
    return NULL;
}

// 3+ digits, no leading zero past 3 ("007", "123", "1000"), then ".ogg" (any case); the number or -1.
static int song_number(const char *name) {
    int len = (int)strlen(name), digits = len - 4, i, v = 0;
    if (len < 7 || strcasecmp(name + digits, ".ogg"))
        return -1;
    for (i = 0; i < digits; i++) {
        if (name[i] < '0' || name[i] > '9')
            return -1;
        if (v < 100000)
            v = v * 10 + (name[i] - '0');
    }
    if (digits > 3 && name[0] == '0')
        return -1;
    return v;
}

struct Loop {
    unsigned start, end; // samples of the song; end = its length when it loops whole
};

static unsigned comment_value(stb_vorbis *v, const char *key, int *found) {
    stb_vorbis_comment c = stb_vorbis_get_comment(v);
    size_t n = strlen(key);
    int i;
    for (i = 0; i < c.comment_list_length; i++)
        if (!strncasecmp(c.comment_list[i], key, n) && c.comment_list[i][n] == '=') {
            *found = 1;
            return (unsigned)strtoul(c.comment_list[i] + n + 1, NULL, 10);
        }
    return 0;
}

// The song's loop, or a message (NULL = ok).
static const char *read_loop(stb_vorbis *v, struct Loop *lp) {
    unsigned len = stb_vorbis_stream_length_in_samples(v);
    int hasStart = 0, hasLen = 0, hasEnd = 0;
    unsigned start = comment_value(v, "LOOPSTART", &hasStart);
    unsigned length = comment_value(v, "LOOPLENGTH", &hasLen);
    unsigned end = comment_value(v, "LOOPEND", &hasEnd);
    if (!len)
        return "it has no samples";
    lp->start = start;
    lp->end = hasLen ? start + length : hasEnd ? end : len;
    if (lp->end > len)
        lp->end = len; // a LOOPLENGTH a little past the end, as some tools write it
    if (lp->start >= lp->end)
        return "LOOPSTART is past the loop's end";
    return NULL;
}

int port_music_load(const char *mod_dir, const char *mod_id, char *err, int errlen) {
    char path[1200];
    struct stat st;
    struct ModMusic *m;
    PortDir *d;
    struct PortDirent *e;
    int rc = 0;
    snprintf(path, sizeof(path), "%s/music", mod_dir);
    if ((m = mod_of(mod_id)) != NULL) {
        if (sApplied == m)
            port_music_stop();
        m->count = 0;
        memset(m->has, 0, sizeof(m->has));
    }
    if (stat(path, &st) || !S_ISDIR(st.st_mode))
        return 0;
    if (!m) {
        if (sNMods == MAX_MODS) {
            snprintf(err, errlen, "music: more than %d mods with music", MAX_MODS);
            return -1;
        }
        m = &sMods[sNMods++];
        memset(m, 0, sizeof(*m));
    }
    snprintf(m->id, sizeof(m->id), "%s", mod_id);
    snprintf(m->dir, sizeof(m->dir), "%s/music", mod_dir);
    if (!(d = port_opendir(path)))
        return 0;
    while (!rc && (e = port_readdir(d)) != NULL) {
        int id, error = 0;
        size_t n = strlen(e->d_name);
        stb_vorbis *v;
        struct Loop lp;
        const char *why;
        if (n < 4 || strcasecmp(e->d_name + n - 4, ".ogg"))
            continue; // not a song (a readme, the sources ...)
        if ((id = song_number(e->d_name)) < 0) {
            snprintf(err, errlen, "music/%s: a song is named by its number, 3 digits at least (music/005.ogg)",
                     e->d_name);
            rc = -1;
            break;
        }
        if (id == 0) {
            snprintf(err, errlen, "music/%s: song 0 is the game's silence (it stops the music): 001-%d", e->d_name,
                     PORT_MUSIC_IDS - 1);
            rc = -1;
            break;
        }
        if (id >= PORT_MUSIC_IDS) {
            snprintf(err, errlen, "music/%s: a song id is 0-%d (%d and up: new songs)", e->d_name, PORT_MUSIC_IDS - 1,
                     PORT_GAME_SONGS);
            rc = -1;
            break;
        }
        snprintf(path, sizeof(path), "%s/%s", m->dir, e->d_name);
        if (!(v = stb_vorbis_open_filename(path, &error, NULL))) {
            snprintf(err, errlen, "music/%s: not an Ogg Vorbis file (stb_vorbis error %d)", e->d_name, error);
            rc = -1;
            break;
        }
        {
            stb_vorbis_info info = stb_vorbis_get_info(v);
            why = info.sample_rate < 8000 || info.sample_rate > 192000 ? "its sample rate is not 8000-192000 Hz"
                                                                        : read_loop(v, &lp);
        }
        stb_vorbis_close(v);
        if (why) {
            snprintf(err, errlen, "music/%s: %s", e->d_name, why);
            rc = -1;
            break;
        }
        if (!m->has[id])
            m->count++;
        m->has[id] = 1;
    }
    port_closedir(d);
    if (rc) {
        m->count = 0;
        memset(m->has, 0, sizeof(m->has));
    }
    return rc;
}

int port_music_count(const char *mod_id) {
    struct ModMusic *m = mod_of(mod_id);
    return m ? m->count : 0;
}

int port_music_has(const char *mod_id, int id) {
    struct ModMusic *m = mod_of(mod_id);
    return m && id >= 0 && id < PORT_MUSIC_IDS && m->has[id];
}

void port_music_drop(const char *mod_id) {
    struct ModMusic *m = mod_of(mod_id);
    if (m) {
        if (sApplied == m)
            port_music_stop(), sApplied = NULL;
        m->count = 0;
        memset(m->has, 0, sizeof(m->has));
    }
}

void port_music_apply(const char *ruleset) {
    struct ModMusic *m = NULL;
    if (sLocked)
        return;
    if (ruleset && !strncmp(ruleset, "mod:", 4) && port_ruleset_mod(ruleset)) {
        char id[64];
        const char *c = strchr(ruleset + 4, ':');
        int n = c ? (int)(c - ruleset - 4) : (int)strlen(ruleset + 4);
        snprintf(id, sizeof(id), "%.*s", n < 63 ? n : 63, ruleset + 4);
        m = mod_of(id);
    }
    if (m && !m->count)
        m = NULL;
    if (m != sApplied)
        port_music_stop();
    sApplied = m;
    if (m)
        fprintf(stderr, "port: music %s: %d songs\n", ruleset, m->count);
}

void port_music_use(const char *mod_id) {
    struct ModMusic *m = mod_of(mod_id);
    port_music_stop();
    sApplied = m && m->count ? m : NULL;
    sLocked = 1;
}

// ---------------------------------------------------------------- playing
static struct {
    stb_vorbis *v;
    int ch;            // channels decoded (1 or 2)
    double step;       // song samples per output sample
    double t;          // between a and b
    float a[2], b[2];  // the two song samples the output is read between
    float block[BLOCK * 2];
    int blen, bpos;    // decoded samples in block, next one
    unsigned at;       // song sample the next decode starts at
    struct Loop loop;
    double vol, fadeStep;
} sPlay;

void port_music_stop(void) {
    if (sPlay.v)
        stb_vorbis_close(sPlay.v);
    memset(&sPlay, 0, sizeof(sPlay));
}

int port_music_start(unsigned id) {
    char path[1200];
    int error = 0;
    stb_vorbis *v;
    stb_vorbis_info info;
    port_music_stop();
    if (!sApplied || id >= PORT_MUSIC_IDS || !sApplied->has[id])
        return 0;
    snprintf(path, sizeof(path), "%s/%03u.ogg", sApplied->dir, id);
    if (!(v = stb_vorbis_open_filename(path, &error, NULL))) {
        fprintf(stderr, "port: music %s: cannot open (error %d)\n", path, error);
        return 0;
    }
    info = stb_vorbis_get_info(v);
    if (read_loop(v, &sPlay.loop)) {
        stb_vorbis_close(v);
        return 0;
    }
    sPlay.v = v;
    sPlay.ch = info.channels >= 2 ? 2 : 1;
    sPlay.step = info.sample_rate / OUT_RATE;
    sPlay.t = 1.0; // the first output sample pulls the song's first two samples
    sPlay.vol = 1.0;
    fprintf(stderr, "port: music song %u from %s\n", id, path);
    return 1;
}

int port_music_playing(void) {
    return sPlay.v != NULL;
}

void port_music_fade(unsigned frames) {
    if (!sPlay.v)
        return;
    if (!frames) {
        port_music_stop();
        return;
    }
    sPlay.fadeStep = sPlay.vol / (frames * FRAME_SAMPLES);
}

int port_music_fading(void) {
    return sPlay.v && sPlay.fadeStep > 0;
}

// The song's next sample into s[2]; 0 when the song cannot go on.
static int next_sample(float *s) {
    if (sPlay.bpos >= sPlay.blen) {
        int want = BLOCK, got;
        if (sPlay.at >= sPlay.loop.end) {
            if (!stb_vorbis_seek(sPlay.v, sPlay.loop.start))
                return 0;
            sPlay.at = sPlay.loop.start;
        }
        if ((unsigned)want > sPlay.loop.end - sPlay.at)
            want = (int)(sPlay.loop.end - sPlay.at);
        got = stb_vorbis_get_samples_float_interleaved(sPlay.v, sPlay.ch, sPlay.block, want * sPlay.ch);
        if (got <= 0) { // the stream ended before the length it gave: loop from here
            if (sPlay.at == sPlay.loop.start || !stb_vorbis_seek(sPlay.v, sPlay.loop.start))
                return 0;
            sPlay.at = sPlay.loop.start;
            got = stb_vorbis_get_samples_float_interleaved(sPlay.v, sPlay.ch, sPlay.block, want * sPlay.ch);
            if (got <= 0)
                return 0;
        }
        sPlay.blen = got;
        sPlay.bpos = 0;
        sPlay.at += (unsigned)got;
    }
    s[0] = sPlay.block[sPlay.bpos * sPlay.ch];
    s[1] = sPlay.ch == 2 ? sPlay.block[sPlay.bpos * 2 + 1] : s[0];
    sPlay.bpos++;
    return 1;
}

void port_music_mix(int16_t *buf, int n) {
    int i;
    double gain;
    if (!sPlay.v)
        return;
    gain = 20000.0 * gPortVolume / 10;
    for (i = 0; i < n; i++) {
        double l, r;
        int L, R;
        sPlay.t += sPlay.step;
        while (sPlay.t >= 1.0) {
            sPlay.a[0] = sPlay.b[0], sPlay.a[1] = sPlay.b[1];
            if (!next_sample(sPlay.b)) {
                port_music_stop();
                return;
            }
            sPlay.t -= 1.0;
        }
        l = (sPlay.a[0] + (sPlay.b[0] - sPlay.a[0]) * sPlay.t) * gain * sPlay.vol;
        r = (sPlay.a[1] + (sPlay.b[1] - sPlay.a[1]) * sPlay.t) * gain * sPlay.vol;
        L = buf[i * 2] + (int)l;
        R = buf[i * 2 + 1] + (int)r;
        buf[i * 2] = (int16_t)(L > 32767 ? 32767 : L < -32768 ? -32768 : L);
        buf[i * 2 + 1] = (int16_t)(R > 32767 ? 32767 : R < -32768 ? -32768 : R);
        if (sPlay.fadeStep > 0) {
            sPlay.vol -= sPlay.fadeStep;
            if (sPlay.vol <= 0) {
                port_music_stop();
                return;
            }
        }
    }
}
