// Robattles in mods: battles/NNN.json over the game's battle NNN (port_mod_battles.h).
//
// The game copies a battle's 0x28 bytes into gBattleWork (setup_random_encounter_enemies, src/battle/prebattle.c):
// the message, the Rubberobo reward, the opponent count, the fixed-parts flag, then 3 opponents of 12 bytes: 4 part
// ids (the low byte; byte 11 is the high byte of a wide id, the same for the 4), the Medal, its level, the AI's
// rotation (4 bytes, 2 entries each) and its length. A mod's file is read once at start; the bytes are made when the
// battle starts, so a bot of the mod gets the slot the open save gave it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "third_party/cJSON.h"
#include "port_os.h"
#include "port_mod_battles.h"
#include "port_mods.h"
#include "port_mod_text.h"
#include "port_mod_medals.h"
#include "port_rulesets.h"

#define MAX_MODS 64

struct Opponent {
    int bot;          // the game's bot (or a plan bot), -1 a bot of the mod (key) or none
    char key[32];     // a bot of the mod: bots/<key>.json
    int parts[4];     // the game's bots per part (-1: the bot's)
    int medal, level; // -1: the game's
    int rot[8];       // the AI's rotation, 0-7 per action (kActions); rot_len -1: the game's
    int rot_len;      // after the 8th action the rotation goes back to this one (0-7)
};

struct Battle {
    int id, used;
    char before[64], after[64], name[64]; // "speaker": keys of the mod's messages.txt ("" the game's, by message)
    int portrait, face, after_face;       // the speaker's portrait (0-254, -1 none) and faces (0-8)
    int message, rubberobo, fixed; // -1: the game's
    int count;                     // opponents the file gives (0: the game's)
    struct Opponent opp[3];
    int medalia_type, medalia_level; // "medalia": the prize after a win (port_medalia.h); type -1 none
};

struct ModBattles {
    char id[64];
    int count, cap;
    struct Battle *b; // the files read, by id (a list: ids go up to 65535)
};

static struct ModBattles *sMods[MAX_MODS];
static int sNMods;
static struct ModBattles *sApplied;
static const struct Battle *sLine; // the battle that started last, when it has a speaker of the mod
static const struct Battle *sPrize; // the battle that started last, when it has a Medalia prize
static int sWide = -1;              // a battle past 255 to start (port_battle_wide)
static int sOppMedal[3] = {-1, -1, -1}; // the last battle's opponents' whole Medal id (a mod's, -1 the record's byte)

uint32_t port_opp_medal(uint32_t i, uint32_t low) {
    return i < 3 && sOppMedal[i] >= 0 && (uint32_t)(sOppMedal[i] & 0xFF) == low ? (uint32_t)sOppMedal[i] : low;
}

void port_opp_medal_set(uint32_t i, int id) {
    if (i < 3)
        sOppMedal[i] = id;
}

void port_battle_wide_set(int id) {
    sWide = id;
}

int port_battle_wide(void) {
    return sWide;
}

static const struct Battle *find(const struct ModBattles *m, uint32_t id) {
    int i;
    for (i = 0; m && i < m->count; i++)
        if (m->b[i].id == (int)id)
            return &m->b[i];
    return NULL;
}
static uint8_t sRecord[PORT_BATTLE_BYTES];
static struct ModBattles *mod_of(const char *id);

// 1 when mod mod_id has battles/NNN.json for battle id (port_mod_maps.c checks its areas' lists with it)
int port_mod_battles_has(const char *mod_id, uint32_t id) {
    const struct Battle *b = find(mod_of(mod_id), id);
    return b && b->used;
}

static struct ModBattles *mod_of(const char *id) {
    int i;
    for (i = 0; i < sNMods; i++)
        if (!strcmp(sMods[i]->id, id))
            return sMods[i];
    return NULL;
}

// "007.json", "1200.json": 3 digits at least (no leading zero past 3), 0-65535; the number or -1.
static int battle_number(const char *name) {
    size_t n = strlen(name), k;
    long v = 0;
    if (n < 8 || n > 10 || strcmp(name + n - 5, ".json") || (n > 8 && name[0] == '0'))
        return -1;
    for (k = 0; k < n - 5; k++) {
        if (name[k] < '0' || name[k] > '9')
            return -1;
        v = v * 10 + (name[k] - '0');
    }
    return v < PORT_BATTLES ? (int)v : -1;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    char *s;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    s = malloc((size_t)n + 1);
    if (s && fread(s, 1, (size_t)n, f) != (size_t)n)
        free(s), s = NULL;
    fclose(f);
    if (s)
        s[n] = 0;
    return s;
}

// an optional whole number lo-hi (or a bool, as 0/1, when bool_ok); 0 ok, -1 error in err
static int opt_int(const cJSON *o, const char *key, int lo, int hi, int bool_ok, int *out, const char *file, char *err,
                   int errlen) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!v)
        return 0;
    if (bool_ok && cJSON_IsBool(v)) {
        *out = cJSON_IsTrue(v);
        return 0;
    }
    if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint || v->valueint < lo || v->valueint > hi) {
        snprintf(err, errlen, "%s: %s must be %d-%d", file, key, lo, hi);
        return -1;
    }
    *out = v->valueint;
    return 0;
}

static const char *const kParts[4] = {"head", "right_arm", "left_arm", "legs"};
// the rotation's actions, as the Medal screen names them (gRotationActionMessages, ROM 0x3B825C)
static const char *const kActions[8] = {"random",     "head",       "right_arm",  "left_arm",
                                        "charge",     "medaforce1", "medaforce2", "medaforce3"};

// "rotation": up to 8 actions (0-7 or kActions' names; the rest are "random"), "rotation_loop": where it goes on
// after the 8th (0-7, default 0)
static int read_rotation(const cJSON *e, struct Opponent *o, const char *where, char *err, int errlen) {
    const cJSON *rot = cJSON_GetObjectItemCaseSensitive(e, "rotation"), *a;
    int n = 0, k;
    if (!rot) {
        if (cJSON_GetObjectItemCaseSensitive(e, "rotation_loop")) {
            snprintf(err, errlen, "%s.rotation_loop goes only with a rotation", where);
            return -1;
        }
        return 0;
    }
    if (!cJSON_IsArray(rot) || cJSON_GetArraySize(rot) < 1 || cJSON_GetArraySize(rot) > 8) {
        snprintf(err, errlen, "%s.rotation must be a list of 1 to 8 actions", where);
        return -1;
    }
    cJSON_ArrayForEach(a, rot) {
        int v = -1;
        if (cJSON_IsNumber(a) && a->valuedouble == a->valueint && a->valueint >= 0 && a->valueint <= 7)
            v = a->valueint;
        else if (cJSON_IsString(a))
            for (k = 0; k < 8; k++)
                if (!strcmp(a->valuestring, kActions[k]))
                    v = k;
        if (v < 0) {
            snprintf(err, errlen,
                     "%s.rotation[%d]: 0-7 or random, head, right_arm, left_arm, charge, medaforce1-3", where, n);
            return -1;
        }
        o->rot[n++] = v;
    }
    o->rot_len = 0;
    {
        const cJSON *l = cJSON_GetObjectItemCaseSensitive(e, "rotation_loop");
        if (l && (!cJSON_IsNumber(l) || l->valuedouble != l->valueint || l->valueint < 0 || l->valueint > 7)) {
            snprintf(err, errlen, "%s.rotation_loop must be 0-7", where);
            return -1;
        }
        if (l)
            o->rot_len = l->valueint;
    }
    return 0;
}

static int read_opponent(const char *mod_dir, const char *file, int n, const cJSON *e, struct Opponent *o, char *err,
                         int errlen) {
    const cJSON *bot = cJSON_GetObjectItemCaseSensitive(e, "bot");
    char where[80], path[1200];
    int k;
    memset(o, 0, sizeof(*o));
    o->bot = -1, o->medal = -1, o->level = -1, o->rot_len = -1;
    for (k = 0; k < 4; k++)
        o->parts[k] = -1;
    snprintf(where, sizeof(where), "%s: opponents[%d]", file, n);
    if (!cJSON_IsObject(e)) {
        snprintf(err, errlen, "%s must be an object", where);
        return -1;
    }
    if (bot) {
        if ((o->bot = port_mods_resolve_bot(bot)) < 0) {
            // a bot of this mod, by its key
            if (!cJSON_IsString(bot) || strlen(bot->valuestring) >= sizeof(o->key)) {
                snprintf(err, errlen, "%s.bot is not a bot of the game nor of the mod", where);
                return -1;
            }
            snprintf(path, sizeof(path), "%s/bots/%s.json", mod_dir, bot->valuestring);
            FILE *f = fopen(path, "rb");
            if (!f) {
                snprintf(err, errlen, "%s.bot \"%s\" is not a bot of the game nor of the mod", where, bot->valuestring);
                return -1;
            }
            fclose(f);
            snprintf(o->key, sizeof(o->key), "%s", bot->valuestring);
        }
    }
    for (k = 0; k < 4; k++) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(e, kParts[k]);
        if (!p)
            continue;
        if ((o->parts[k] = port_mods_resolve_bot(p)) < 0 || o->parts[k] > 255) {
            snprintf(err, errlen, "%s.%s: a bot of the game (0-255, or its name)", where, kParts[k]);
            return -1;
        }
        if (o->key[0] || (o->bot > 255)) {
            snprintf(err, errlen, "%s.%s: a part of another bot goes only with a bot of the game", where, kParts[k]);
            return -1;
        }
    }
    if (!bot && o->parts[0] < 0 && o->parts[1] < 0 && o->parts[2] < 0 && o->parts[3] < 0 &&
        !cJSON_GetObjectItemCaseSensitive(e, "medal") && !cJSON_GetObjectItemCaseSensitive(e, "level") &&
        !cJSON_GetObjectItemCaseSensitive(e, "rotation")) {
        snprintf(err, errlen, "%s: give a bot, parts, a medal, a level or a rotation (or leave the opponent out)",
                 where);
        return -1;
    }
    {
        const cJSON *m = cJSON_GetObjectItemCaseSensitive(e, "medal");
        if (m && (o->medal = port_mods_resolve_medal(m)) < 0) {
            // the record keeps the low byte; a new Medal's (030 on) whole id goes by port_opp_medal
            snprintf(err, errlen, "%s.medal is not a Medal (0-593, or its name)", where);
            return -1;
        }
    }
    if (read_rotation(e, o, where, err, errlen))
        return -1;
    snprintf(where, sizeof(where), "%s: opponents[%d]", file, n);
    return opt_int(e, "level", 1, 99, 0, &o->level, where, err, errlen);
}

// "speaker": the opponent's portrait, name and lines, the mod's own (keys of its lang/*/messages.txt).
static int read_speaker(const cJSON *j, const char *file, struct Battle *b, char *err, int errlen) {
    static const char *const kKeys[] = {"name", "before", "after"};
    char *const outs[] = {b->name, b->before, b->after};
    const cJSON *sp = cJSON_GetObjectItemCaseSensitive(j, "speaker");
    char where[80];
    int k;
    b->portrait = b->after_face = -1;
    if (!sp)
        return 0;
    snprintf(where, sizeof(where), "%s: speaker", file);
    if (!cJSON_IsObject(sp)) {
        snprintf(err, errlen, "%s must be an object", where);
        return -1;
    }
    for (k = 0; k < 3; k++) {
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(sp, kKeys[k]);
        if (!v)
            continue;
        if (!cJSON_IsString(v) || !v->valuestring[0] || strlen(v->valuestring) >= sizeof(b->name)) {
            snprintf(err, errlen, "%s.%s: a key of the mod's lang/*/messages.txt", where, kKeys[k]);
            return -1;
        }
        snprintf(outs[k], sizeof(b->name), "%s", v->valuestring);
    }
    if (opt_int(sp, "portrait", 0, 254, 0, &b->portrait, where, err, errlen) ||
        opt_int(sp, "face", 0, 8, 0, &b->face, where, err, errlen) ||
        opt_int(sp, "after_face", 0, 8, 0, &b->after_face, where, err, errlen))
        return -1;
    if (b->portrait < 0 && (b->before[0] || b->after[0])) {
        snprintf(err, errlen, "%s: a line needs a portrait (0-175 the game's, 176-254 the mod's)", where);
        return -1;
    }
    if (b->after_face < 0)
        b->after_face = b->face;
    return 0;
}

// "medalia": {"type": name or 0-7, "level": 0-80}: given after a win (the ruleset must turn Medalia on: port_mods.c)
static int read_medalia(const cJSON *j, const char *file, struct Battle *b, char *err, int errlen) {
    static const char *const kTypes[8] = {"strike", "berserk", "shoot", "aim", "defend", "heal", "support",
                                          "interrupt"};
    const cJSON *md = cJSON_GetObjectItemCaseSensitive(j, "medalia"), *t, *l, *f;
    int i;
    if (!md)
        return 0;
    if (!cJSON_IsObject(md)) {
        snprintf(err, errlen, "%s: \"medalia\" must be an object {\"type\", \"level\"}", file);
        return -1;
    }
    cJSON_ArrayForEach(f, md)
        if (strcmp(f->string, "type") && strcmp(f->string, "level")) {
            snprintf(err, errlen, "%s: medalia: \"%s\" is not a key (type, level)", file, f->string);
            return -1;
        }
    t = cJSON_GetObjectItemCaseSensitive(md, "type");
    l = cJSON_GetObjectItemCaseSensitive(md, "level");
    if (cJSON_IsNumber(t) && t->valuedouble >= 0 && t->valuedouble <= 7 && t->valuedouble == (int)t->valuedouble)
        b->medalia_type = (int)t->valuedouble;
    for (i = 0; cJSON_IsString(t) && i < 8; i++)
        if (!strcmp(t->valuestring, kTypes[i]))
            b->medalia_type = i;
    if (b->medalia_type < 0) {
        snprintf(err, errlen, "%s: medalia: \"type\" must be one of strike, berserk, shoot, aim, defend, heal, "
                              "support, interrupt (or 0-7)", file);
        return -1;
    }
    if (l && (!cJSON_IsNumber(l) || l->valuedouble < 0 || l->valuedouble > 80 || l->valuedouble != (int)l->valuedouble)) {
        snprintf(err, errlen, "%s: medalia: \"level\" must be 0-80", file);
        return -1;
    }
    b->medalia_level = l ? (int)l->valuedouble : 0;
    return 0;
}

int port_mod_battles_has_medalia(const char *mod_id) {
    int i, k;
    for (i = 0; i < sNMods; i++)
        if (!strcmp(sMods[i]->id, mod_id))
            for (k = 0; k < sMods[i]->count; k++)
                if (sMods[i]->b[k].medalia_type >= 0)
                    return sMods[i]->b[k].id + 1;
    return 0;
}

int port_mod_battle_prize(int *type, int *level) {
    if (!sPrize)
        return 0;
    *type = sPrize->medalia_type;
    *level = sPrize->medalia_level;
    return 1;
}

static int read_battle(const char *mod_dir, const char *file, int id, const char *text, struct Battle *b, char *err,
                       int errlen) {
    cJSON *j = cJSON_Parse(text);
    const cJSON *opps, *e;
    int n = 0;
    memset(b, 0, sizeof(*b));
    b->id = id;
    b->message = b->rubberobo = b->fixed = -1;
    b->medalia_type = -1;
    if (!cJSON_IsObject(j)) {
        snprintf(err, errlen, "%s: not a JSON object", file);
        cJSON_Delete(j);
        return -1;
    }
    if (opt_int(j, "message", 0, 95, 0, &b->message, file, err, errlen) ||
        opt_int(j, "rubberobo", 0, 255, 1, &b->rubberobo, file, err, errlen) ||
        opt_int(j, "fixed_parts", 0, 1, 1, &b->fixed, file, err, errlen)) {
        cJSON_Delete(j);
        return -1;
    }
    if (read_speaker(j, file, b, err, errlen) || read_medalia(j, file, b, err, errlen)) {
        cJSON_Delete(j);
        return -1;
    }
    opps = cJSON_GetObjectItemCaseSensitive(j, "opponents");
    if (opps) {
        if (!cJSON_IsArray(opps) || cJSON_GetArraySize(opps) < 1 || cJSON_GetArraySize(opps) > 3) {
            snprintf(err, errlen, "%s: opponents must be a list of 1 to 3", file);
            cJSON_Delete(j);
            return -1;
        }
        cJSON_ArrayForEach(e, opps) {
            if (read_opponent(mod_dir, file, n, e, &b->opp[n], err, errlen)) {
                cJSON_Delete(j);
                return -1;
            }
            n++;
        }
        b->count = n;
    }
    cJSON_Delete(j);
    if (id >= PORT_GAME_BATTLES) { // a new battle: nothing of the game's to start from
        if (!n) {
            snprintf(err, errlen, "%s: a new battle (%d-%d) needs its opponents", file, PORT_GAME_BATTLES,
                     PORT_BATTLES - 1);
            return -1;
        }
        for (n = 0; n < b->count; n++)
            if (b->opp[n].bot < 0 && !b->opp[n].key[0]) {
                snprintf(err, errlen, "%s: opponents[%d] needs a bot (a new battle has no opponent of the game's)",
                         file, n);
                return -1;
            }
    }
    b->used = 1;
    return 0;
}

int port_mod_battles_load(const char *mod_dir, const char *mod_id, char *err, int errlen) {
    char path[1200], file[64];
    struct ModBattles *m;
    struct PortDirent *d;
    PortDir *dir;
    port_mod_battles_drop(mod_id);
    snprintf(path, sizeof(path), "%s/battles", mod_dir);
    if (!(dir = port_opendir(path)))
        return 0;
    if (!(m = mod_of(mod_id))) {
        if (sNMods == MAX_MODS) {
            port_closedir(dir);
            return 0;
        }
        m = sMods[sNMods++] = calloc(1, sizeof(struct ModBattles));
        snprintf(m->id, sizeof(m->id), "%s", mod_id);
    }
    while ((d = port_readdir(dir))) {
        int id;
        char *text;
        if (d->d_name[0] == '.' || !strstr(d->d_name, ".json"))
            continue;
        snprintf(file, sizeof(file), "battles/%.40s", d->d_name);
        if ((id = battle_number(d->d_name)) < 0) {
            snprintf(err, errlen, "%s: the name is the battle, 000 to 65535 (\"012.json\", \"1200.json\")", file);
            port_closedir(dir);
            port_mod_battles_drop(mod_id);
            return -1;
        }
        snprintf(path, sizeof(path), "%s/battles/%s", mod_dir, d->d_name);
        if (!(text = read_file(path))) {
            snprintf(err, errlen, "%s: cannot be read", file);
            port_closedir(dir);
            port_mod_battles_drop(mod_id);
            return -1;
        }
        if (m->count == m->cap) {
            int cap = m->cap ? m->cap * 2 : 16;
            struct Battle *nb = realloc(m->b, (size_t)cap * sizeof(*nb));
            if (!nb) {
                free(text);
                port_closedir(dir);
                port_mod_battles_drop(mod_id);
                snprintf(err, errlen, "%s: out of memory", file);
                return -1;
            }
            m->b = nb, m->cap = cap;
        }
        if (read_battle(mod_dir, file, id, text, &m->b[m->count], err, errlen)) {
            free(text);
            port_closedir(dir);
            port_mod_battles_drop(mod_id);
            return -1;
        }
        free(text);
        m->count++;
    }
    port_closedir(dir);
    return 0;
}

int port_mod_battles_check_medals(const char *mod_id, char *err, int errlen) {
    const struct ModBattles *m = mod_of(mod_id);
    int i, k;
    for (i = 0; m && i < m->count; i++)
        for (k = 0; k < m->b[i].count; k++) {
            int medal = m->b[i].opp[k].medal;
            if (medal >= PORT_GAME_MEDALS && !port_mod_medals_has(mod_id, medal)) {
                snprintf(err, errlen, "battles/%03d.json: opponents[%d].medal %d: the mod has no medals/%03d.json",
                         m->b[i].id, k, medal, medal);
                return -1;
            }
        }
    return 0;
}

int port_mod_battles_count(const char *mod_id) {
    const struct ModBattles *m = mod_of(mod_id);
    return m ? m->count : 0;
}

void port_mod_battles_drop(const char *mod_id) {
    struct ModBattles *m = mod_of(mod_id);
    if (m) {
        if (sApplied == m)
            sApplied = NULL;
        m->count = m->cap = 0;
        free(m->b);
        m->b = NULL;
    }
}

void port_mod_battles_apply(const char *ruleset) {
    struct ModBattles *m = NULL;
    if (ruleset && !strncmp(ruleset, "mod:", 4) && port_ruleset_mod(ruleset)) {
        char id[64];
        const char *c = strchr(ruleset + 4, ':');
        int n = c ? (int)(c - ruleset - 4) : (int)strlen(ruleset + 4);
        snprintf(id, sizeof(id), "%.*s", n < 63 ? n : 63, ruleset + 4);
        m = mod_of(id);
    }
    sApplied = m && m->count ? m : NULL;
    if (sApplied)
        fprintf(stderr, "port: battles %s: %d\n", ruleset, sApplied->count);
}

// a bot of the applied mod by key: its id in this save (-1: not placed)
static int mod_bot_id(const char *key) {
    int i, k;
    for (i = 0; i < gPortModCount; i++)
        if (!strcmp(gPortMods[i].id, sApplied->id))
            for (k = 0; k < gPortMods[i].bot_count; k++)
                if (!strcmp(gPortMods[i].bots[k].key, key))
                    return gPortMods[i].bots[k].slot;
    return -1;
}

const uint8_t *port_mod_battle(uint32_t id, const uint8_t *game) {
    static const uint8_t blank[PORT_BATTLE_BYTES] = {4}; // a new battle: line 4 (the one most battles use), Medal 0, level 0, the AI
    const struct Battle *b;
    int i, k;
    sLine = NULL;
    sPrize = NULL;
    sOppMedal[0] = sOppMedal[1] = sOppMedal[2] = -1;
    if (!sApplied || !(b = find(sApplied, id)))
        return game;
    if (b->medalia_type >= 0)
        sPrize = b;
    if (b->before[0] || b->after[0] || b->name[0])
        sLine = b;
    if (!game)
        game = blank;
    memcpy(sRecord, game, PORT_BATTLE_BYTES);
    if (b->message >= 0)
        sRecord[0] = (uint8_t)b->message;
    if (b->rubberobo >= 0)
        sRecord[1] = (uint8_t)b->rubberobo;
    if (b->count) {
        int had = game[2] ? game[2] : 1;
        sRecord[2] = (uint8_t)b->count;
        sRecord[3] = 1; // a mod's opponents keep the parts it gives (the game re-rolls them otherwise)
        for (i = 0; i < b->count; i++) {
            const struct Opponent *o = &b->opp[i];
            uint8_t *r = sRecord + 4 + 12 * i;
            int bot = o->key[0] ? mod_bot_id(o->key) : o->bot;
            memcpy(r, game + 4 + 12 * (i < had ? i : 0), 12); // the game's opponent in that place (or its first)
            if (o->key[0] && bot < 0)
                fprintf(stderr, "port: battle %u: the mod's bot %s has no slot in this save; the game's opponent\n", id,
                        o->key);
            if (bot >= 0) {
                memset(r, bot & 0xFF, 4);
                r[11] = (uint8_t)(bot >> 8);
            }
            for (k = 0; k < 4; k++)
                if (o->parts[k] >= 0)
                    r[k] = (uint8_t)o->parts[k];
            if (o->medal >= 0) {
                r[4] = (uint8_t)o->medal;
                sOppMedal[i] = o->medal;
            }
            if (o->level >= 0)
                r[5] = (uint8_t)o->level;
            if (o->rot_len >= 0) {
                for (k = 0; k < 4; k++)
                    r[6 + k] = (uint8_t)(o->rot[k * 2] << 4 | o->rot[k * 2 + 1]);
                r[10] = (uint8_t)o->rot_len;
            }
        }
    }
    if (b->fixed >= 0)
        sRecord[3] = (uint8_t)b->fixed;
    return sRecord;
}

// the mod's text bank (the applied mod's), -1 none
static int applied_bank(void) {
    int i;
    for (i = 0; sApplied && i < gPortModCount; i++)
        if (!strcmp(gPortMods[i].id, sApplied->id) && gPortMods[i].lua)
            return gPortMods[i].text_bank;
    return -1;
}

// line key of bank: its bytes up to (not with) FF, in out; the count, or -1 (no such line, or it does not fit)
static int line_bytes(int bank, const char *key, uint8_t *out, int cap) {
    const uint8_t *src;
    int id, i = 0, n = 0;
    if (bank < 0 || (id = port_mod_text_find(bank, key)) < 0 || !(src = port_mod_text_bytes(bank, id)))
        return -1;
    while (src[i] != 0xFF) {
        uint8_t c = src[i];
        int len = c == 0xF7 || c == 0xF9 || c == 0xFA ? 2 : c == 0xFB ? 4 : 1;
        if (n + len > cap)
            return -1;
        while (len--)
            out[n++] = src[i++];
    }
    return n;
}

int port_mod_battles_check_lines(const char *mod_id, int bank, char *err, int errlen) {
    const struct ModBattles *m = mod_of(mod_id);
    uint8_t buf[PORT_MOD_LINE_MAX];
    int i, id, k, n;
    for (i = 0; m && i < m->count; i++) {
        const struct Battle *b = &m->b[i];
        id = b->id;
        const char *keys[] = {b->name, b->before, b->after};
        if (!b->used)
            continue;
        for (k = 0; k < 3; k++)
            if (keys[k][0] && port_mod_text_find(bank, keys[k]) < 0) {
                snprintf(err, errlen, "battles/%03d.json: speaker line \"%s\" is not in the mod's lang/*/messages.txt",
                         id, keys[k]);
                return -1;
            }
        if (b->name[0]) { // the name plate: one line of the font's characters, 17 at most (the game's longest)
            n = line_bytes(bank, b->name, buf, sizeof(buf));
            for (k = 0; k < n && buf[k] < 0xF0; k++)
                ;
            if (n < 1 || n > 17 || k < n) {
                snprintf(err, errlen, "battles/%03d.json: speaker name \"%s\": 1 to 17 characters, one line", id,
                         b->name);
                return -1;
            }
        }
    }
    return 0;
}

// FB 00 portrait face, the line, FF 04 (the game's lines end so)
static const void *speaker_line(const char *key, int face, const void *game) {
    static uint8_t buf[PORT_MOD_LINE_MAX + 8];
    int n;
    if (!sLine || !key[0])
        return game;
    if ((n = line_bytes(applied_bank(), key, buf + 4, PORT_MOD_LINE_MAX)) < 0) {
        fprintf(stderr, "port: the battle's line \"%s\" is not a line of the mod; the game's\n", key);
        return game;
    }
    buf[0] = 0xFB, buf[1] = 0, buf[2] = (uint8_t)sLine->portrait, buf[3] = (uint8_t)face;
    buf[4 + n] = 0xFF, buf[5 + n] = 0x04;
    return buf;
}

const void *port_mod_battle_line(const void *game) {
    return sLine ? speaker_line(sLine->before, sLine->face, game) : game;
}

const void *port_mod_battle_after(const void *game) {
    return sLine ? speaker_line(sLine->after, sLine->after_face, game) : game;
}

const uint8_t *port_mod_battle_name(const uint8_t *game) {
    static uint8_t buf[20];
    int n;
    if (!sLine || !sLine->name[0])
        return game;
    if ((n = line_bytes(applied_bank(), sLine->name, buf, 17)) < 0)
        return game;
    memset(buf + n, 0xFE, sizeof(buf) - n); // names end FE
    return buf;
}

void port_log_battle_missing(uint32_t id) {
    fprintf(stderr, "port: battle %u is not a battle of the game nor of the mod; battle 0\n", id);
}
