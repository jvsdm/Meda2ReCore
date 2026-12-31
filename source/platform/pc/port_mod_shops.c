// Shops in mods: shops/NN.json over the game's shop NN (port_mod_shops.h).
//
// src/shop/shop_list.c builds the buy list: the game's stock (4 rows of gShopStockWide), then the mod bots whose
// "shop" names this shop. A file replaces the game's rows (or goes after them, "game_stock": true); the list scrolls,
// so the rows are not 4. A row is a bot (the game's, by number or name, or one of the mod's, by key): the shop sells
// the part the player picked (head, arms, legs) of that bot, at the file's price or the part's.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "third_party/cJSON.h"
#include "port_os.h"
#include "port_mod_shops.h"
#include "port_mods.h"
#include "port_rulesets.h"

#define MAX_MODS 64

struct Row {
    int bot;      // the game's bot, -1 a bot of the mod (key)
    char key[32]; // bots/<key>.json
    int price;    // 0: the part's
};

struct Shop {
    int id, game, count, keeper; // keeper -1: the shop's own (a new shop: 0)
    struct Row rows[PORT_SHOP_ROWS];
};

struct ModShops {
    char id[64];
    int count;
    struct Shop *s[256];
};

static struct ModShops *sMods[MAX_MODS];
static int sNMods;
static struct ModShops *sApplied;

static struct ModShops *mod_of(const char *id) {
    int i;
    for (i = 0; i < sNMods; i++)
        if (!strcmp(sMods[i]->id, id))
            return sMods[i];
    return NULL;
}

// "03.json", "120.json": 2 or 3 digits, 0-255; the number or -1
static int shop_number(const char *name) {
    size_t n = strlen(name), k;
    int v = 0;
    if (n < 7 || n > 8 || strcmp(name + n - 5, ".json"))
        return -1;
    for (k = 0; k < n - 5; k++) {
        if (name[k] < '0' || name[k] > '9')
            return -1;
        v = v * 10 + (name[k] - '0');
    }
    if (n == 8 && name[0] == '0')
        return -1;
    return v < 256 ? v : -1;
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

static int read_row(const char *mod_dir, const char *file, int n, const cJSON *e, struct Row *r, char *err,
                    int errlen) {
    const cJSON *bot = cJSON_IsObject(e) ? cJSON_GetObjectItemCaseSensitive(e, "bot") : e;
    char path[1200];
    memset(r, 0, sizeof(*r));
    if (!bot) {
        snprintf(err, errlen, "%s: stock[%d] needs a bot", file, n);
        return -1;
    }
    if ((r->bot = port_mods_resolve_bot(bot)) < 0) {
        FILE *f;
        if (!cJSON_IsString(bot) || strlen(bot->valuestring) >= sizeof(r->key)) {
            snprintf(err, errlen, "%s: stock[%d] is not a bot of the game nor of the mod", file, n);
            return -1;
        }
        snprintf(path, sizeof(path), "%s/bots/%s.json", mod_dir, bot->valuestring);
        if (!(f = fopen(path, "rb"))) {
            snprintf(err, errlen, "%s: stock[%d] \"%s\" is not a bot of the game nor of the mod", file, n,
                     bot->valuestring);
            return -1;
        }
        fclose(f);
        snprintf(r->key, sizeof(r->key), "%s", bot->valuestring);
    }
    if (cJSON_IsObject(e)) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(e, "price");
        if (p && (!cJSON_IsNumber(p) || p->valuedouble != p->valueint || p->valueint < 1 || p->valueint > 99999)) {
            snprintf(err, errlen, "%s: stock[%d].price must be 1-99999", file, n);
            return -1;
        }
        if (p)
            r->price = p->valueint;
    }
    return 0;
}

static int read_shop(const char *mod_dir, const char *file, int id, const char *text, struct Shop *s, char *err,
                     int errlen) {
    cJSON *j = cJSON_Parse(text);
    const cJSON *stock, *g, *e;
    int n = 0;
    memset(s, 0, sizeof(*s));
    s->id = id;
    if (!cJSON_IsObject(j)) {
        snprintf(err, errlen, "%s: not a JSON object", file);
        cJSON_Delete(j);
        return -1;
    }
    g = cJSON_GetObjectItemCaseSensitive(j, "game_stock");
    if (g && !cJSON_IsBool(g)) {
        snprintf(err, errlen, "%s: game_stock must be true or false", file);
        cJSON_Delete(j);
        return -1;
    }
    s->game = g && cJSON_IsTrue(g);
    s->keeper = -1;
    {
        const cJSON *k = cJSON_GetObjectItemCaseSensitive(j, "keeper");
        if (k && (!cJSON_IsNumber(k) || k->valuedouble != k->valueint || k->valueint < 0 ||
                  k->valueint >= PORT_GAME_SHOPS)) {
            snprintf(err, errlen, "%s: keeper must be a shop of the game, 0-%d", file, PORT_GAME_SHOPS - 1);
            cJSON_Delete(j);
            return -1;
        }
        if (k)
            s->keeper = k->valueint;
    }
    if (s->game && id >= PORT_GAME_SHOPS) {
        snprintf(err, errlen, "%s: game_stock: the game's shops are 00-%02d", file, PORT_GAME_SHOPS - 1);
        cJSON_Delete(j);
        return -1;
    }
    stock = cJSON_GetObjectItemCaseSensitive(j, "stock");
    if (!cJSON_IsArray(stock) || (!cJSON_GetArraySize(stock) && !s->game)) {
        snprintf(err, errlen, "%s: stock must be a list of bots (1 at least)", file);
        cJSON_Delete(j);
        return -1;
    }
    if (cJSON_GetArraySize(stock) > PORT_SHOP_ROWS) {
        snprintf(err, errlen, "%s: stock has %d rows; %d at most", file, cJSON_GetArraySize(stock), PORT_SHOP_ROWS);
        cJSON_Delete(j);
        return -1;
    }
    cJSON_ArrayForEach(e, stock) {
        if (read_row(mod_dir, file, n, e, &s->rows[n], err, errlen)) {
            cJSON_Delete(j);
            return -1;
        }
        n++;
    }
    s->count = n;
    cJSON_Delete(j);
    return 0;
}

int port_mod_shops_load(const char *mod_dir, const char *mod_id, char *err, int errlen) {
    char path[1200], file[64];
    struct ModShops *m;
    struct PortDirent *d;
    PortDir *dir;
    port_mod_shops_drop(mod_id);
    snprintf(path, sizeof(path), "%s/shops", mod_dir);
    if (!(dir = port_opendir(path)))
        return 0;
    if (!(m = mod_of(mod_id))) {
        if (sNMods == MAX_MODS) {
            port_closedir(dir);
            return 0;
        }
        m = sMods[sNMods++] = calloc(1, sizeof(struct ModShops));
        snprintf(m->id, sizeof(m->id), "%s", mod_id);
    }
    while ((d = port_readdir(dir))) {
        int id;
        char *text;
        struct Shop *s;
        if (d->d_name[0] == '.' || !strstr(d->d_name, ".json"))
            continue;
        snprintf(file, sizeof(file), "shops/%.40s", d->d_name);
        if ((id = shop_number(d->d_name)) < 0) {
            snprintf(err, errlen, "%s: the name is the shop, 00 to 255 (\"03.json\", \"120.json\")", file);
            port_closedir(dir);
            port_mod_shops_drop(mod_id);
            return -1;
        }
        snprintf(path, sizeof(path), "%s/shops/%s", mod_dir, d->d_name);
        if (!(text = read_file(path))) {
            snprintf(err, errlen, "%s: cannot be read", file);
            port_closedir(dir);
            port_mod_shops_drop(mod_id);
            return -1;
        }
        s = calloc(1, sizeof(*s));
        if (!s || read_shop(mod_dir, file, id, text, s, err, errlen)) {
            if (!s)
                snprintf(err, errlen, "%s: out of memory", file);
            free(s);
            free(text);
            port_closedir(dir);
            port_mod_shops_drop(mod_id);
            return -1;
        }
        free(text);
        if (!m->s[id])
            m->count++;
        free(m->s[id]);
        m->s[id] = s;
    }
    port_closedir(dir);
    return 0;
}

int port_mod_shops_count(const char *mod_id) {
    const struct ModShops *m = mod_of(mod_id);
    return m ? m->count : 0;
}

void port_mod_shops_drop(const char *mod_id) {
    struct ModShops *m = mod_of(mod_id);
    int i;
    if (m) {
        if (sApplied == m)
            sApplied = NULL;
        for (i = 0; i < 256; i++)
            free(m->s[i]), m->s[i] = NULL;
        m->count = 0;
    }
}

void port_mod_shops_apply(const char *ruleset) {
    struct ModShops *m = NULL;
    if (ruleset && !strncmp(ruleset, "mod:", 4) && port_ruleset_mod(ruleset)) {
        char id[64];
        const char *c = strchr(ruleset + 4, ':');
        int n = c ? (int)(c - ruleset - 4) : (int)strlen(ruleset + 4);
        snprintf(id, sizeof(id), "%.*s", n < 63 ? n : 63, ruleset + 4);
        m = mod_of(id);
    }
    sApplied = m && m->count ? m : NULL;
    if (sApplied)
        fprintf(stderr, "port: shops %s: %d\n", ruleset, sApplied->count);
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

int port_mod_shop_rows(uint32_t shop, int *game, uint16_t *ids, uint32_t *prices, int max) {
    const struct Shop *s;
    int i, n = 0;
    *game = 1;
    if (!sApplied || shop > 255 || !(s = sApplied->s[shop]))
        return -1;
    *game = s->game;
    for (i = 0; i < s->count && n < max; i++) {
        int bot = s->rows[i].key[0] ? mod_bot_id(s->rows[i].key) : s->rows[i].bot;
        if (bot < 0) {
            fprintf(stderr, "port: shops/%02u.json: \"%s\" has no slot in this save; left out\n", shop,
                    s->rows[i].key);
            continue;
        }
        ids[n] = (uint16_t)bot;
        prices[n++] = (uint32_t)s->rows[i].price;
    }
    return n;
}

uint32_t port_mod_shop_keeper(uint32_t shop) {
    const struct Shop *s = sApplied && shop < 256 ? sApplied->s[shop] : NULL;
    if (s && s->keeper >= 0)
        return (uint32_t)s->keeper;
    return shop < PORT_GAME_SHOPS ? shop : 0;
}
