// Map scripts in text: the .evt assembler (port_evt.h), a port of ../Medabots/tools/events_text.py's asm().
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "third_party/cJSON.h"
#include "port_os.h"
#include "port_evt.h"

#define MULTI 0x2F // Switch_Event_Counter: a jump table, one byte a counter value
#define GOTO 0x19  // Goto_Event: the event id, u16 big-endian
#define MAX_ARGS 12

enum { T_PLAIN, T_DIRECTION, T_PART, T_MOVE, T_BANK, T_TEXTBANK };
#define ROBATTLE 0x33      // Robattle: battle, mode, post; a battle past 255 is written as the port's 0x89
#define ROBATTLE_WIDE 0x89 // (src/field/map_script.c): 2-byte battle (big-endian), mode, post
#define WARP_A 0x0B // Warp_A / Warp_B: map, unused1, unused2, x, y
#define WARP_B 0x0C

struct EvtArg {
    char name[32];
    int type, size; // size 1 or 2 (Short, Label16)
    int jump;       // a branch: "@label" (type Label / Label16, or the name "jump")
};

struct EvtOp {
    int known;
    char name[48];
    int nargs;
    struct EvtArg args[MAX_ARGS];
};

struct PortEvtOps {
    struct EvtOp op[256];
};

static const char *const kDirs[] = {"north", "south", "west", "east"};
static const char *const kParts[] = {"head", "right", "left", "legs"};

static char *read_text(const char *path, long *len) {
    FILE *f = fopen(path, "rb");
    char *buf;
    long n;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)n + 1);
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    if (buf)
        buf[n] = 0;
    if (len)
        *len = n;
    return buf;
}

struct PortEvtOps *port_evt_ops_load(const char *path, char *err, int errlen) {
    char *text = read_text(path, NULL);
    cJSON *j, *ops, *o;
    struct PortEvtOps *t;
    if (!text) {
        snprintf(err, errlen, "%s: missing", path);
        return NULL;
    }
    j = cJSON_Parse(text);
    free(text);
    ops = j ? cJSON_GetObjectItemCaseSensitive(j, "opcodes") : NULL;
    if (!cJSON_IsObject(ops)) {
        snprintf(err, errlen, "%s: no \"opcodes\" object", path);
        cJSON_Delete(j);
        return NULL;
    }
    t = calloc(1, sizeof(*t));
    cJSON_ArrayForEach(o, ops) {
        long code = strtol(o->string, NULL, 0);
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(o, "name");
        const cJSON *args = cJSON_GetObjectItemCaseSensitive(o, "args"), *a;
        struct EvtOp *op;
        if (code < 0 || code > 255 || !cJSON_IsString(name) || !cJSON_IsArray(args) ||
            cJSON_GetArraySize(args) > MAX_ARGS) {
            snprintf(err, errlen, "%s: opcode \"%s\" is not {name, args}", path, o->string);
            cJSON_Delete(j);
            free(t);
            return NULL;
        }
        op = &t->op[code];
        op->known = 1;
        snprintf(op->name, sizeof(op->name), "%s", name->valuestring);
        cJSON_ArrayForEach(a, args) {
            const cJSON *an = cJSON_GetObjectItemCaseSensitive(a, "name");
            const cJSON *at = cJSON_GetObjectItemCaseSensitive(a, "type");
            struct EvtArg *arg = &op->args[op->nargs++];
            const char *ty = cJSON_IsString(at) ? at->valuestring : "";
            snprintf(arg->name, sizeof(arg->name), "%s", cJSON_IsString(an) ? an->valuestring : "");
            arg->size = !strcmp(ty, "Short") || !strcmp(ty, "Label16") ? 2 : 1;
            arg->jump = !strcmp(ty, "Label") || !strcmp(ty, "Label16") || !strcmp(arg->name, "jump");
            arg->type = !strcmp(ty, "Direction") ? T_DIRECTION
                        : !strcmp(ty, "Part")    ? T_PART
                        : !strcmp(ty, "Move")    ? T_MOVE
                        : !strcmp(ty, "EventBank") ? T_BANK
                        : !strcmp(ty, "TextBank")  ? T_TEXTBANK
                                                   : T_PLAIN;
        }
    }
    cJSON_Delete(j);
    return t;
}

void port_evt_ops_free(struct PortEvtOps *ops) {
    free(ops);
}

static int op_size(const struct EvtOp *o) {
    int n = 1, i;
    for (i = 0; i < o->nargs; i++)
        n += o->args[i].size;
    return n;
}

static int by_name(const struct PortEvtOps *ops, const char *name) {
    int i;
    for (i = 0; i < 256; i++)
        if (ops->op[i].known && !strcmp(ops->op[i].name, name))
            return i;
    return -1;
}

// Python's str.strip(): in place
static char *strip(char *s) {
    char *e;
    while (*s && isspace((unsigned char)*s))
        s++;
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1]))
        *--e = 0;
    return s;
}

// Python's int(s, 0): decimal, 0x / 0o / 0b, a sign, '_' between digits. 0 = ok.
static int num(const char *s0, long *v) {
    char buf[64], *s, *d;
    int neg = 0, base = 10;
    long r = 0;
    snprintf(buf, sizeof(buf), "%s", s0);
    s = strip(buf);
    if (*s == '+' || *s == '-')
        neg = *s++ == '-';
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        base = 16, s += 2;
    else if (s[0] == '0' && (s[1] == 'o' || s[1] == 'O'))
        base = 8, s += 2;
    else if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B'))
        base = 2, s += 2;
    if (!*s)
        return -1;
    if (base == 10 && s[0] == '0') // "007" is not a Python int; "0" and "000" are
        for (d = s; *d; d++)
            if (*d != '0' && *d != '_')
                return -1;
    for (d = s; *d; d++) {
        int c = *d, k;
        if (c == '_' && d > s && d[1] && d[1] != '_')
            continue;
        k = isdigit(c) ? c - '0' : isalpha(c) ? tolower(c) - 'a' + 10 : 99;
        if (k >= base)
            return -1;
        r = r * base + k;
        if (r > 0x7FFFFFFFL)
            return -1;
    }
    *v = neg ? -r : r;
    return 0;
}

struct Label {
    char *name;
    int pos;
};

struct Item {
    int at, line;
    int kind; // 0 .db, 1 multi, 2 op
    int op;
    char *rest; // the line's text after the name (args), or the .db list
};

struct Asm {
    const struct PortEvtOps *ops;
    const char *where;
    char *err;
    int errlen;
    struct Label *labels;
    int nlabels, caplabels;
    uint8_t *out;
    int len, cap;
};

static int fail(struct Asm *a, int line, const char *fmt, ...) {
    char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    snprintf(a->err, a->errlen, "%s:%d: %s", a->where, line, msg);
    return -1;
}

static void put(struct Asm *a, int b) {
    if (a->len == a->cap) {
        a->cap = a->cap ? a->cap * 2 : 256;
        a->out = realloc(a->out, (size_t)a->cap);
    }
    a->out[a->len++] = (uint8_t)b;
}

static int find_label(const struct Asm *a, const char *name) {
    int i;
    for (i = 0; i < a->nlabels; i++)
        if (!strcmp(a->labels[i].name, name))
            return a->labels[i].pos;
    return -1;
}

// "@label": the jump from at + 1 (*v); 1 = a label, 0 = not one, -1 = an unknown label
static int target(struct Asm *a, const char *s, int at, int line, long *v) {
    int p;
    long abs;
    if (s[0] != '@')
        return 0;
    if (!num(s + 1, &abs) && s[1] >= '0' && s[1] <= '9') { // "@0x0012": a position in the script
        *v = abs - (at + 1);
        return 1;
    }
    if ((p = find_label(a, s + 1)) < 0)
        return fail(a, line, "label %s does not exist", s + 1);
    *v = p - (at + 1);
    return 1;
}

// splits "a, b, c" in place (Python's [x.strip() for x in rest.split(",")] when rest.strip() is not empty)
static int split_args(char *rest, char **args, int max) {
    int n = 0;
    char *p = rest, *c;
    if (!*strip(rest))
        return 0;
    for (;;) {
        c = strchr(p, ',');
        if (c)
            *c = 0;
        if (n < max)
            args[n] = strip(p);
        n++;
        if (!c)
            break;
        p = c + 1;
    }
    return n;
}

static int parse_arg(struct Asm *a, const struct EvtArg *arg, const char *s, int mod_bank, int line, long *v) {
    int i;
    if (arg->type == T_DIRECTION)
        for (i = 0; i < 4; i++)
            if (!strcmp(s, kDirs[i]))
                return *v = i, 0;
    if (arg->type == T_PART)
        for (i = 0; i < 4; i++)
            if (!strcmp(s, kParts[i]))
                return *v = i, 0;
    if (arg->type == T_MOVE) {
        if (!strcmp(s, "unused"))
            return *v = 0xFF, 0;
        for (i = 0; i < 4; i++) {
            size_t n = strlen(kDirs[i]);
            const char *d = s + n + 1;
            if (!strncmp(s, kDirs[i], n) && s[n] == '+' && *d) {
                long k = 0;
                for (; *d && isdigit((unsigned char)*d); d++)
                    k = k * 10 + (*d - '0');
                if (!*d && k < 0x10000000L)
                    return *v = (long)i << 4 | k, 0;
            }
        }
    }
    if (arg->type == T_BANK || arg->type == T_TEXTBANK) {
        if (!strcmp(s, "mod")) {
            if (mod_bank < 0)
                return fail(a, line, "bank=mod: the mod has no lines (lang/<code>/messages.txt)");
            return *v = mod_bank, 0;
        }
        if (num(s, v))
            return fail(a, line, "%s: not a number (%s)", arg->name, s);
        if (arg->type == T_BANK)
            *v += 2; // the Toolkit's value: byte - 2
        return 0;
    }
    if (num(s, v))
        return fail(a, line, "%s: not a number (%s)", arg->name, s);
    return 0;
}

// Robattle's battle (its first argument, "battle=300" or "300"), or -1 when it is not a plain number.
static long wide_battle(const char *rest) {
    char buf[1024], *args[MAX_ARGS + 8], *s, *eq;
    long v;
    snprintf(buf, sizeof(buf), "%s", rest);
    if (split_args(buf, args, MAX_ARGS + 8) < 1)
        return -1;
    s = args[0];
    if ((eq = strchr(s, '=')))
        s = eq + 1;
    return num(strip(s), &v) ? -1 : v;
}

static int emit_op(struct Asm *a, const struct Item *it, int mod_bank) {
    const struct EvtOp *o = &a->ops->op[it->op];
    char buf[1024], *args[MAX_ARGS + 8];
    int n, i, wide = it->op == ROBATTLE && wide_battle(it->rest) > 255;
    snprintf(buf, sizeof(buf), "%s", it->rest);
    n = split_args(buf, args, MAX_ARGS + 8);
    put(a, wide ? ROBATTLE_WIDE : it->op);
    if (it->op == GOTO) { // num(args[0].split("=")[-1]), big-endian
        const char *s = n ? args[0] : "", *eq = strrchr(s, '=');
        long v;
        if (num(eq ? eq + 1 : s, &v) || v < 0 || v > 0xFFFF)
            return fail(a, it->line, "Goto_Event: the event id must be 0-65535");
        put(a, (int)(v >> 8));
        put(a, (int)(v & 0xFF));
        return 0;
    }
    if (n != o->nargs)
        return fail(a, it->line, "%s needs %d arguments, got %d", o->name, o->nargs, n);
    // Warp_A / Warp_B to an area past 255: map_id the low byte, unused1 the mark 0xFE, unused2 the high byte
    // (AREA_HIGH_MARK, include/variables.h)
    int warp = it->op == WARP_A || it->op == WARP_B, high = -1;
    for (i = 0; i < n; i++) {
        const struct EvtArg *arg = &o->args[i];
        char *s = args[i], *eq = strchr(s, '=');
        long v = 0;
        int sz = arg->size, t = 0;
        if (eq) {
            *eq = 0;
            if (strcmp(strip(s), arg->name))
                return fail(a, it->line, "argument %s out of order (expected %s)", strip(s), arg->name);
            s = strip(eq + 1);
        }
        if (arg->jump && (t = target(a, s, it->at, it->line, &v)) < 0)
            return -1;
        if (!t && parse_arg(a, arg, s, mod_bank, it->line, &v))
            return -1;
        if (arg->jump) {
            if (sz == 1 && !(v >= 0 && v <= 0xFF))
                return fail(a, it->line, "short jump out of range (%ld); use Relative_Long_Jump", v);
            if (sz == 2 && !(v >= -0x8000 && v <= 0xFFFF))
                return fail(a, it->line, "jump out of range (%ld)", v);
            v &= sz == 2 ? 0xFFFF : 0xFF;
        }
        if (wide && i == 0) { // the port's Robattle: the battle in 2 bytes
            if (v > 65535)
                return fail(a, it->line, "battle %ld: 0-65535", v);
            put(a, (int)(v >> 8));
            put(a, (int)(v & 0xFF));
            continue;
        }
        if (warp && i == 0 && v > 255 && v <= 65534)
            high = (int)(v >> 8), v &= 0xFF;
        else if (warp && high >= 0 && i == 1)
            v = 0xFE;
        else if (warp && high >= 0 && i == 2)
            v = high;
        if (v < 0 || v >= (1L << 8 * sz))
            return fail(a, it->line, "value %ld does not fit in %d byte(s)", v, sz);
        if (sz == 2)
            put(a, (int)(v >> 8));
        put(a, (int)(v & 0xFF));
    }
    return 0;
}

int port_evt_asm(const struct PortEvtOps *ops, const char *text, const char *where, int mod_bank, uint8_t **out,
                 char *err, int errlen) {
    struct Asm a;
    struct Item *items = NULL;
    int nitems = 0, capitems = 0, pos = 0, line = 0, ret = -1, i;
    char *copy = malloc(strlen(text) + 1), *p, *next;
    memset(&a, 0, sizeof(a));
    a.ops = ops, a.where = where, a.err = err, a.errlen = errlen;
    *out = NULL;
    strcpy(copy, text);
    // first pass: sizes and labels
    for (p = copy; p; p = next) {
        char *raw = p, *ln, *sc, *sp, *name, *rest;
        line++;
        next = strchr(p, '\n');
        if (next)
            *next++ = 0;
        if ((sc = strchr(raw, ';')))
            *sc = 0;
        ln = strip(raw);
        if (!*ln)
            continue;
        if (ln[strlen(ln) - 1] == ':' && !strchr(ln, ' ')) {
            if (a.nlabels == a.caplabels) {
                a.caplabels = a.caplabels ? a.caplabels * 2 : 32;
                a.labels = realloc(a.labels, (size_t)a.caplabels * sizeof(*a.labels));
            }
            ln[strlen(ln) - 1] = 0;
            for (i = 0; i < a.nlabels && strcmp(a.labels[i].name, ln); i++)
                ;
            if (i < a.nlabels) // a dict: the last one wins
                a.labels[i].pos = pos;
            else {
                a.labels[a.nlabels].name = ln;
                a.labels[a.nlabels++].pos = pos;
            }
            continue;
        }
        if (nitems == capitems) {
            capitems = capitems ? capitems * 2 : 64;
            items = realloc(items, (size_t)capitems * sizeof(*items));
        }
        if (!strncmp(ln, ".db", 3)) {
            char buf[1024], *args[256];
            int n, k;
            snprintf(buf, sizeof(buf), "%s", ln + 3);
            n = split_args(buf, args, 256);
            for (k = 0; k < n && k < 256; k++)
                if (!*args[k]) // Python skips the empty ones: "if x.strip()"
                    n--, memmove(&args[k], &args[k + 1], (size_t)(n - k) * sizeof(args[0])), k--;
            items[nitems++] = (struct Item){pos, line, 0, 0, ln + 3};
            pos += n;
            continue;
        }
        name = ln;
        sp = strchr(ln, ' ');
        rest = "";
        if (sp) {
            *sp = 0;
            rest = sp + 1;
        }
        if (!strcmp(name, "Switch_Event_Counter") || by_name(ops, name) == MULTI) {
            char buf[1024], *args[256];
            snprintf(buf, sizeof(buf), "%s", rest);
            items[nitems++] = (struct Item){pos, line, 1, MULTI, rest};
            pos += 1 + split_args(buf, args, 256);
            continue;
        }
        if (!strcmp(name, "Goto_Event") && !ops->op[GOTO].known) {
            items[nitems++] = (struct Item){pos, line, 2, GOTO, rest};
            pos += 3;
            continue;
        }
        if ((i = by_name(ops, name)) < 0) {
            fail(&a, line, "unknown command %s", name);
            goto done;
        }
        items[nitems++] = (struct Item){pos, line, 2, i, rest};
        pos += i == GOTO ? 3 : op_size(&ops->op[i]) + (i == ROBATTLE && wide_battle(rest) > 255);
    }
    // second pass: the bytes
    for (i = 0; i < nitems; i++) {
        const struct Item *it = &items[i];
        char buf[1024], *args[256];
        int n, k;
        if (a.len != it->at) {
            fail(&a, it->line, "internal: position %d, expected %d", a.len, it->at);
            goto done;
        }
        snprintf(buf, sizeof(buf), "%s", it->rest);
        if (it->kind == 0) {
            n = split_args(buf, args, 256);
            for (k = 0; k < n && k < 256; k++) {
                long v;
                if (!*args[k])
                    continue;
                if (num(args[k], &v) || v < 0 || v > 255) {
                    fail(&a, it->line, ".db: %s is not a byte", args[k]);
                    goto done;
                }
                put(&a, (int)v);
            }
        } else if (it->kind == 1) {
            n = split_args(buf, args, 256);
            put(&a, MULTI);
            for (k = 0; k < n && k < 256; k++) {
                long d;
                int t = target(&a, args[k], it->at, it->line, &d);
                if (t < 0)
                    goto done;
                if (!t && num(args[k], &d)) {
                    fail(&a, it->line, "jump table: %s is not a label or a number", args[k]);
                    goto done;
                }
                if (d < 0 || d > 0xFF) {
                    fail(&a, it->line, "jump table entry out of range (%ld)", d);
                    goto done;
                }
                put(&a, (int)d);
            }
        } else if (emit_op(&a, it, mod_bank))
            goto done;
    }
    *out = a.out ? a.out : malloc(1);
    a.out = NULL;
    ret = a.len;
done:
    free(a.out);
    free(a.labels);
    free(items);
    free(copy);
    return ret;
}

int port_evt_asm_file(const struct PortEvtOps *ops, const char *path, const char *where, int mod_bank, uint8_t **out,
                      char *err, int errlen) {
    char *text = read_text(path, NULL);
    int n;
    if (!text) {
        snprintf(err, errlen, "%s: cannot be read", where);
        *out = NULL;
        return -1;
    }
    n = port_evt_asm(ops, text, where, mod_bank, out, err, errlen);
    free(text);
    return n;
}

int port_evt_asm_dir(const char *dir, const char *outdir) {
    char path[1100], err[300];
    struct PortEvtOps *ops;
    PortDir *d;
    struct PortDirent *e;
    int count = 0, bad = 0;
    snprintf(path, sizeof(path), "%s/_opcodes.json", dir);
    if (!(ops = port_evt_ops_load(path, err, sizeof(err)))) {
        printf("error: %s\n", err);
        return 1;
    }
    if (!(d = port_opendir(dir))) {
        printf("error: %s: no such folder\n", dir);
        port_evt_ops_free(ops);
        return 1;
    }
    while ((e = port_readdir(d)) && !bad) {
        size_t n = strlen(e->d_name);
        uint8_t *bytes;
        int len;
        FILE *f;
        if (n <= 4 || strcmp(e->d_name + n - 4, ".evt"))
            continue;
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        len = port_evt_asm_file(ops, path, e->d_name, 0xE0, &bytes, err, sizeof(err));
        if (len < 0) {
            printf("error: %s\n", err);
            bad = 1;
            break;
        }
        snprintf(path, sizeof(path), "%s/%.*s.bin", outdir, (int)n - 4, e->d_name);
        if ((f = fopen(path, "wb"))) {
            fwrite(bytes, 1, (size_t)len, f);
            fclose(f);
        }
        free(bytes);
        count++;
    }
    port_closedir(d);
    port_evt_ops_free(ops);
    if (!bad)
        printf("ok: %d scripts\n", count);
    return bad;
}
