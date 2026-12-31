// Move scripts and poses in mods (port_mod_seq.h).
#include "ptr32.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port_os.h"
#include "port_mod_seq.h"
#include "third_party/cJSON.h"

extern const int16_t *PTR32 const gBattleSeqScripts[]; // the game's, by move id
extern const uint8_t gBattleSeqOperandCounts[];  // operands per command (0x00-0x3A); labels 0x80-0xFF: what a jump skips

// The commands' names (battle_seq_cmd_* without the prefix), by opcode: tools/anim_seq.py OPS.
static const char *const kCmd[] = {
    "nop", "end", "goto", "branch", "test_missed", "test_reaction", "test_nullified", "test_absorbed", "actor_pose",
    "yield", "target_pose", "actor_dash", "wait_pose", "bg_effect", "wait_frames", "sound", "leg_sound", "actor_move",
    "test_evaded", "bg_effect_fixed", "actor_home", "camera_track", "wait_camera", "load_effect_gfx", "spawn_effect",
    "wait_sprite_x", "clear_sprites", "play_anim", "camera_track_all", "bg0_wide", "bg_sweep", "bg_effect_at",
    "bg_effect_end", "actor_pose_loop", "target_pose_loop", "bg_sweep_stop", "trail", "sprite_motion", "sprite_flip",
    "palette_fade", "backup_bot_palettes", "spawn_effect_wave", "backup_palette", "clear_trails", "bg_effect_keep",
    "spawn_orbit", "spawn_effect_set", "load_effect_gfx_ewram", "spawn_effect_tiles", "set_tile_anim", "load_skill_gfx",
    "load_effect_gfx_at", "scale_sprite", "spawn_ring", "armor_panel", "wait_armor_panel", "bg_effect_clear",
    "bg_effect_noflip", "show_rolls"};
#define CMD_ACTOR_POSE 8
#define CMD_TARGET_POSE 10
#define CMD_ACTOR_POSE_LOOP 33
#define CMD_TARGET_POSE_LOOP 34
#define NCMD ((int)(sizeof(kCmd) / sizeof(kCmd[0])))
#define CMD_END 1
#define CMD_GOTO 2
#define CMD_BRANCH 3

struct ModSeq {
    char mod[32], name[32];
    int id;
    int16_t *ops;
};
static struct ModSeq sSeq[20 + 124];
static int sCount;
static const int16_t *sById[256];
static FILE *sLog;

#define POSE_ROWS 63 // a pose's rows: nodes 1-63 of the Medabot's sprite tree (node 0 is not stepped)
#define POSE_KEYS 64
struct ModPose {
    char mod[32], name[32];
    int line, keys;
    uint8_t ends[POSE_KEYS + 1];       // 0-terminated
    int16_t *angles;                   // [row][key]
    int8_t *offsets;                   // [row][key][down, right]
};
static struct ModPose sPose[PORT_POSE_LINES - PORT_GAME_POSES];
static int sPoseCount;
extern uint8_t *PTR32 gPoseKeyframeEnds[];
extern int16_t *PTR32 gPoseKeyframeAngles[];
extern int8_t *PTR32 gPoseKeyframeOffsets[];
#define GAME_POSE_SCRIPTS 59
extern int gPortFrame;

static int fail(char *err, int errlen, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, (size_t)errlen, fmt, ap);
    va_end(ap);
    return -1;
}

static int free_id(void) {
    int id;
    for (id = 60; id < 256; id = id == 79 ? PORT_GAME_MOVES : id + 1)
        if (!sById[id])
            return id;
    return -1;
}

static int safe_label(int v) {
    return v >= 0x80 && v <= 0xFF && gBattleSeqOperandCounts[v] == 0;
}

// The row the Navi's mold of `row` (49-62: nodes 50-63) moves as: the game's mold whose row is the same in every pose of
// the game (the packs' molds were made so), or -1.
static int navi_row_like(int row) {
    int r, s, k, any = 0;
    for (r = 0; r < 49; r++) {
        for (s = 0; s < GAME_POSE_SCRIPTS; s++) {
            int keys = 0;
            while (gPoseKeyframeEnds[s][keys])
                keys++;
            for (k = 0; k < keys; k++) {
                const int8_t *a = &gPoseKeyframeOffsets[s][(row * keys + k) * 2], *b =
                    &gPoseKeyframeOffsets[s][(r * keys + k) * 2];
                if (gPoseKeyframeAngles[s][row * keys + k] != gPoseKeyframeAngles[s][r * keys + k] || a[0] != b[0] ||
                    a[1] != b[1])
                    break;
                any |= gPoseKeyframeAngles[s][row * keys + k] || a[0] || a[1];
            }
            if (k < keys)
                break;
        }
        if (s == GAME_POSE_SCRIPTS)
            return any ? r : -1;
        any = 0;
    }
    return -1;
}

// "angles" / "offsets" of a pose: {"core/NN": one value per keyframe}
static int pose_rows(const char *file, const cJSON *j, struct ModPose *p, int offsets, uint8_t *has, char *err,
                     int errlen) {
    const char *what = offsets ? "offsets" : "angles";
    const cJSON *rows = cJSON_GetObjectItemCaseSensitive(j, what), *row, *v;
    if (rows && !cJSON_IsObject(rows))
        return fail(err, errlen, "%s: \"%s\" must be an object of \"core/NN\" rows", file, what);
    cJSON_ArrayForEach(row, rows) {
        int n = 0, k = 0, used = 0;
        if (sscanf(row->string, "core/%d%n", &n, &used) != 1 || row->string[used] || n < 1 || n > POSE_ROWS)
            return fail(err, errlen, "%s: %s.%s: not a mold (core/01-core/63)", file, what, row->string);
        if (!cJSON_IsArray(row) || cJSON_GetArraySize(row) != p->keys)
            return fail(err, errlen, "%s: %s.%s needs %d value%s, one per keyframe", file, what, row->string, p->keys,
                        p->keys == 1 ? "" : "s");
        cJSON_ArrayForEach(v, row) {
            int at = (n - 1) * p->keys + k;
            if (!offsets) {
                if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint || v->valueint < -32768 || v->valueint > 32767)
                    return fail(err, errlen, "%s: %s.%s[%d] out of range -32768 to 32767", file, what, row->string, k);
                p->angles[at] = (int16_t)v->valueint;
            } else {
                int c;
                for (c = 0; c < 2; c++) {
                    const cJSON *o = cJSON_GetArrayItem(v, c);
                    if (cJSON_GetArraySize(v) != 2 || !cJSON_IsNumber(o) || o->valuedouble != o->valueint ||
                        o->valueint < -128 || o->valueint > 127)
                        return fail(err, errlen, "%s: %s.%s[%d] must be [down, right], each -128 to 127", file, what,
                                    row->string, k);
                    p->offsets[at * 2 + c] = (int8_t)o->valueint;
                }
            }
            k++;
        }
        has[n - 1] = 1;
    }
    return 0;
}

static int read_pose(const char *file, const cJSON *j, struct ModPose *p, char *err, int errlen) {
    const cJSON *ends = cJSON_GetObjectItemCaseSensitive(j, "ends"), *v;
    uint8_t has[POSE_ROWS] = {0};
    int r, k = 0, like, ok = cJSON_IsArray(ends) && cJSON_GetArraySize(ends) >= 1 && cJSON_GetArraySize(ends) <= POSE_KEYS;
    if (ok)
        cJSON_ArrayForEach(v, ends) {
            ok &= cJSON_IsNumber(v) && v->valuedouble == v->valueint && v->valueint >= 1 && v->valueint <= 255;
            p->ends[k++] = (uint8_t)v->valueint;
        }
    if (!ok)
        return fail(err, errlen, "%s: \"ends\" must be a list of 1-%d keyframes (frames each, 1-255)", file, POSE_KEYS);
    p->ends[k] = 0, p->keys = k;
    p->angles = calloc((size_t)(POSE_ROWS * k), sizeof(*p->angles));
    p->offsets = calloc((size_t)(POSE_ROWS * k), 2);
    if (!p->angles || !p->offsets)
        return fail(err, errlen, "%s: out of memory", file);
    if (pose_rows(file, j, p, 0, has, err, errlen) || pose_rows(file, j, p, 1, has, err, errlen))
        return -1;
    for (r = 49; r < POSE_ROWS; r++) // the Navi's molds the file says nothing of: as the game's they move like
        if (!has[r] && (like = navi_row_like(r)) >= 0) {
            memcpy(&p->angles[r * k], &p->angles[like * k], (size_t)k * sizeof(*p->angles));
            memcpy(&p->offsets[r * k * 2], &p->offsets[like * k * 2], (size_t)k * 2);
        }
    return 0;
}

static int pose_line_of(const char *mod_id, const char *name) {
    int i;
    for (i = 0; i < sPoseCount; i++)
        if (!strcmp(sPose[i].mod, mod_id) && !strcasecmp(sPose[i].name, name))
            return sPose[i].line;
    return -1;
}

// One anim/seq file -> its entries (malloc'd, *n of them). 0 ok.
static int assemble(const char *mod_id, const char *file, const cJSON *j, int16_t **out, int *n, char *err, int errlen) {
    const cJSON *ops = cJSON_GetObjectItemCaseSensitive(j, "ops"), *op;
    int16_t *e;
    int at = 0, cap, i, last = -1;
    uint8_t has[256] = {0};
    if (!cJSON_IsArray(ops) || !cJSON_GetArraySize(ops))
        return fail(err, errlen, "%s: \"ops\" must be a list of commands", file);
    cap = 0;
    cJSON_ArrayForEach(op, ops) cap += cJSON_GetArraySize(op) + 1;
    e = malloc((size_t)cap * sizeof(*e));
    if (!e)
        return fail(err, errlen, "%s: out of memory", file);
    i = 0;
    cJSON_ArrayForEach(op, ops) { // labels first: a goto may go forward
        const cJSON *a = cJSON_GetArrayItem(op, 0), *v = cJSON_GetArrayItem(op, 1);
        if (cJSON_IsString(a) && !strcmp(a->valuestring, "label") && cJSON_IsNumber(v) && v->valueint >= 0 &&
            v->valueint < 256)
            has[v->valueint] = 1;
    }
    cJSON_ArrayForEach(op, ops) {
        const cJSON *a = cJSON_GetArrayItem(op, 0), *v;
        int c, k, nargs = cJSON_GetArraySize(op) - 1, want;
        if (!cJSON_IsArray(op) || !cJSON_IsString(a)) {
            free(e);
            return fail(err, errlen, "%s: ops[%d] must be [\"command\", operands...]", file, i);
        }
        if (!strcmp(a->valuestring, "label")) {
            v = cJSON_GetArrayItem(op, 1);
            if (nargs != 1 || !cJSON_IsNumber(v) || !safe_label(v->valueint)) {
                free(e);
                return fail(err, errlen, "%s: ops[%d]: label %g is not one of the safe labels (128-255 that skip "
                            "nothing)", file, i, cJSON_IsNumber(v) ? v->valuedouble : -1.0);
            }
            e[at++] = (int16_t)v->valueint;
            last = -1, i++;
            continue;
        }
        if (!strcmp(a->valuestring, "op")) { // ["op", N, operands...]: a command by number
            v = cJSON_GetArrayItem(op, 1);
            c = cJSON_IsNumber(v) ? v->valueint : -1;
            if (c < 0 || c >= NCMD) {
                free(e);
                return fail(err, errlen, "%s: ops[%d]: op %d is not a command (0-%d)", file, i, c, NCMD - 1);
            }
            k = 2, nargs--;
        } else {
            for (c = 0; c < NCMD && strcmp(kCmd[c], a->valuestring); c++)
                ;
            if (c == NCMD) {
                free(e);
                return fail(err, errlen, "%s: ops[%d]: \"%s\" is not a command", file, i, a->valuestring);
            }
            k = 1;
        }
        want = gBattleSeqOperandCounts[c];
        if (nargs != want) {
            free(e);
            return fail(err, errlen, "%s: ops[%d]: %s takes %d operand%s, not %d", file, i, kCmd[c], want,
                        want == 1 ? "" : "s", nargs);
        }
        e[at++] = (int16_t)c;
        for (; k < cJSON_GetArraySize(op); k++) {
            int pose = (c == CMD_ACTOR_POSE || c == CMD_TARGET_POSE || c == CMD_ACTOR_POSE_LOOP ||
                        c == CMD_TARGET_POSE_LOOP) && k > cJSON_GetArraySize(op) - want; // past the delay
            v = cJSON_GetArrayItem(op, k);
            if (cJSON_IsString(v)) { // a pose of the mod's anim/poses, by name
                int line = pose ? pose_line_of(mod_id, v->valuestring) : -1;
                if (line < 0) {
                    free(e);
                    return pose ? fail(err, errlen, "%s: ops[%d]: the mod has no anim/poses/%s.json", file, i,
                                       v->valuestring)
                                : fail(err, errlen, "%s: ops[%d]: %s takes numbers", file, i, kCmd[c]);
                }
                e[at++] = (int16_t)line;
                continue;
            }
            if (pose && cJSON_IsNumber(v) && (v->valueint < 0 || v->valueint >= PORT_GAME_POSES)) {
                free(e);
                return fail(err, errlen, "%s: ops[%d]: pose %d out of range 0-%d", file, i, v->valueint,
                            PORT_GAME_POSES - 1);
            }
            if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint || v->valuedouble < -32768 ||
                v->valuedouble > 32767) {
                free(e);
                return fail(err, errlen, "%s: ops[%d]: operand %g out of range -32768 to 32767", file, i,
                            cJSON_IsNumber(v) ? v->valuedouble : 0.0);
            }
            if ((c == CMD_GOTO || c == CMD_BRANCH) && (v->valueint < 0 || v->valueint > 255 || !has[v->valueint])) {
                free(e);
                return fail(err, errlen, "%s: ops[%d]: %s %d: the script has no label %d", file, i, kCmd[c],
                            v->valueint, v->valueint);
            }
            e[at++] = (int16_t)v->valueint;
        }
        last = c, i++;
    }
    if (last != CMD_END) {
        free(e);
        return fail(err, errlen, "%s: the last command must be end", file);
    }
    *out = e, *n = at;
    return 0;
}

void port_mod_seq_drop(const char *mod_id) {
    int i, k;
    for (i = k = 0; i < sCount; i++) {
        if (!strcmp(sSeq[i].mod, mod_id)) {
            sById[sSeq[i].id] = NULL;
            free(sSeq[i].ops);
        } else
            sSeq[k++] = sSeq[i];
    }
    sCount = k;
    for (i = k = 0; i < sPoseCount; i++) {
        if (!strcmp(sPose[i].mod, mod_id))
            free(sPose[i].angles), free(sPose[i].offsets);
        else
            sPose[k++] = sPose[i];
    }
    sPoseCount = k;
}

static int add_pose(const char *mod_id, const char *file, const char *name, const cJSON *j, char *err, int errlen) {
    struct ModPose p = {0};
    int i, line;
    for (line = PORT_GAME_POSES; line < PORT_POSE_LINES; line++) {
        for (i = 0; i < sPoseCount && sPose[i].line != line; i++)
            ;
        if (i == sPoseCount)
            break;
    }
    if (line == PORT_POSE_LINES)
        return fail(err, errlen, "%s: no pose line left (the mods on have %d poses)", file, sPoseCount);
    if (read_pose(file, j, &p, err, errlen)) {
        free(p.angles), free(p.offsets);
        return -1;
    }
    snprintf(p.mod, sizeof(p.mod), "%s", mod_id);
    snprintf(p.name, sizeof(p.name), "%s", name);
    p.line = line;
    sPose[sPoseCount++] = p;
    return 0;
}

static int add_move(const char *mod_id, const char *file, const char *name, const cJSON *j, char *err, int errlen) {
    int16_t *ops;
    int count, id;
    if (assemble(mod_id, file, j, &ops, &count, err, errlen))
        return -1;
    if ((id = free_id()) < 0) {
        free(ops);
        return fail(err, errlen, "%s: no move id left (the mods on have %d moves)", file, sCount);
    }
    snprintf(sSeq[sCount].mod, sizeof(sSeq[sCount].mod), "%s", mod_id);
    snprintf(sSeq[sCount].name, sizeof(sSeq[sCount].name), "%s", name);
    sSeq[sCount].id = id;
    sSeq[sCount].ops = ops;
    sById[id] = ops;
    sCount++;
    return 0;
}

typedef int (*AddFile)(const char *mod_id, const char *file, const char *name, const cJSON *j, char *err, int errlen);

// Each <name>.json of mod_dir/sub (if any) to add
static int read_dir(const char *mod_dir, const char *mod_id, const char *sub, AddFile add, char *err, int errlen) {
    char path[1100];
    PortDir *d;
    struct PortDirent *de;
    int r = 0;
    snprintf(path, sizeof(path), "%s/%s", mod_dir, sub);
    if (!(d = port_opendir(path)))
        return 0;
    while (!r && (de = port_readdir(d))) {
        char file[300], name[32], *text;
        size_t n = strlen(de->d_name), k;
        long size;
        FILE *f;
        cJSON *j;
        if (n <= 5 || strcmp(de->d_name + n - 5, ".json"))
            continue;
        snprintf(file, sizeof(file), "%s/%s", sub, de->d_name);
        if (n - 5 >= sizeof(name)) {
            r = fail(err, errlen, "%s: the file name is longer than %d characters", file, (int)sizeof(name) - 1);
            break;
        }
        for (k = 0; k < n - 5; k++) {
            char c = de->d_name[k];
            if (!isalnum((unsigned char)c) && c != '_' && c != '-')
                break;
            name[k] = (char)tolower((unsigned char)c);
        }
        if (k < n - 5) {
            r = fail(err, errlen, "%s: the file name must be letters, digits, _ or -", file);
            break;
        }
        name[k] = 0;
        snprintf(path, sizeof(path), "%s/%s", mod_dir, file);
        if (!(f = fopen(path, "rb")))
            continue;
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
        text = malloc((size_t)size + 1);
        if (!text || fread(text, 1, (size_t)size, f) != (size_t)size) {
            fclose(f), free(text);
            r = fail(err, errlen, "%s: could not be read", file);
            break;
        }
        fclose(f);
        text[size] = 0;
        j = cJSON_Parse(text + (strncmp(text, "\xEF\xBB\xBF", 3) ? 0 : 3));
        free(text);
        r = j ? add(mod_id, file, name, j, err, errlen) : fail(err, errlen, "%s: invalid JSON", file);
        cJSON_Delete(j);
    }
    port_closedir(d);
    return r;
}

int port_mod_seq_load(const char *mod_dir, const char *mod_id, char *err, int errlen) {
    port_mod_seq_drop(mod_id);
    if (!read_dir(mod_dir, mod_id, "anim/poses", add_pose, err, errlen) && // first: the moves name them
        !read_dir(mod_dir, mod_id, "anim/seq", add_move, err, errlen))
        return 0;
    port_mod_seq_drop(mod_id);
    return -1;
}

int port_mod_seq_count(const char *mod_id) {
    int i, n = 0;
    for (i = 0; i < sCount; i++)
        n += !strcmp(sSeq[i].mod, mod_id);
    return n;
}

int port_mod_pose_count(const char *mod_id) {
    int i, n = 0;
    for (i = 0; i < sPoseCount; i++)
        n += !strcmp(sPose[i].mod, mod_id);
    return n;
}

int port_pose_line(uint32_t line, int16_t **angles, int8_t **offsets, uint8_t **ends) {
    int i;
    if (line < PORT_GAME_POSES)
        return 0;
    for (i = 0; i < sPoseCount; i++)
        if (sPose[i].line == (int)line) {
            *angles = sPose[i].angles, *offsets = sPose[i].offsets, *ends = sPose[i].ends;
            return 1;
        }
    return 0;
}

void port_pose_log(uint32_t line, int key, int angle) {
    int i;
    for (i = 0; sLog && i < sPoseCount; i++)
        if (sPose[i].line == (int)line)
            fprintf(sLog, "pose %s %d %d @%d\n", sPose[i].name, key, angle, gPortFrame), fflush(sLog);
}

int port_mod_seq_id(const char *mod_id, const char *name) {
    int i;
    for (i = 0; i < sCount; i++)
        if (!strcmp(sSeq[i].mod, mod_id) && !strcasecmp(sSeq[i].name, name))
            return sSeq[i].id;
    return -1;
}

const int16_t *port_seq_script(uint32_t id) {
    if (id < 256 && sById[id])
        return sById[id];
    return gBattleSeqScripts[id < PORT_GAME_MOVES ? id : 0];
}

void port_seq_log_open(const char *path) {
    sLog = fopen(path, "w");
}

void port_seq_log(uint32_t id, uint32_t offset) {
    static uint32_t last_id = 0xFFFF, last_off = 0xFFFF;
    const int16_t *s;
    int c, k;
    if (!sLog || (id == last_id && offset == last_off))
        return;
    last_id = id, last_off = offset;
    s = port_seq_script(id);
    c = s[offset];
    if (c < 0 || c >= NCMD)
        return;
    fprintf(sLog, "%u %u %s", id, offset, kCmd[c]);
    for (k = 0; k < gBattleSeqOperandCounts[c]; k++)
        fprintf(sLog, " %d", s[offset + 1 + k]);
    fprintf(sLog, " @%d\n", gPortFrame); // the frame, last: the operands stay where they are
    fflush(sLog);
}
