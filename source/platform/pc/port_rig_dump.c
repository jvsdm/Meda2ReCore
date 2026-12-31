// --rig-dump H,R,L,G FILE: what draws (and moves) a Medabot of those four part ids, from the game image as this run
// has it (packs applied): for Meda2Studio, which reads only the player's Rokusho ROM and so cannot draw a bot of a
// pack, or a Medachange form (MEDACHANGE_FORM_ID). JSON:
//   "parts": [h, r, l, g], "legs_column": gLegPartPoseSets[g],
//   "core" / "navi": {"<node>": {frames, pv, ph, jv, jh, depth, sibling, child, pal, h, w, div, flags}} for nodes 1-63
//     (the molds, gMedabotSpriteNodeDescs / gNaviSpriteNodeDescs; nodes 3-6 of core = the part layers' templates);
//   "lists": [[{node, frame, affine, alt, navi, lift}, ...] x4] (g*PartSpriteNodes of each part; lift: px the whole
//     bot goes up, on the first legs entry of a Navi bot),
//   "tiles": {"core|navi/<node>/<frame>": "hex 4bpp"}, "palettes": {"core|navi/<node>/<frame>": [16 GBA colours]}.
// The field names are the screen's: h vertical, w horizontal (the engine's width / height, swapped).
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port_game.h"
#include "engine/sprite_engine.h"

static const struct SpriteTileRef *part_row(int k, int id) {
    switch (k) {
    case 0:
        return gHeadPartSpriteNodes[id];
    case 1:
        return gRightArmPartSpriteNodes[id];
    case 2:
        return gLeftArmPartSpriteNodes[id];
    default:
        return gLegPartSpriteNodes[id];
    }
}

static const struct PartSpriteLayer *const kLayers[4] = {&gHeadPartLayerTemplate, &gLeftArmPartLayerTemplate,
                                                         &gRightArmPartLayerTemplate, &gLegPartLayerTemplate};

// The mold of node n in a table, NULL none; layers (nodes pointing at IWRAM) as their ROM template
static const struct SpriteNodeDesc *mold(const u8 *table, int n, int *layer) {
    const struct SpriteNodeDesc *d = ((const struct SpriteNodeDesc *PTR32 const *)table)[n];
    uintptr_t a = (uintptr_t)d;
    *layer = -1;
    if (a >> 24 == 0x03) { // a part layer: gHeadPartLayer, ... (IWRAM), its template in the ROM
        if (a == (uintptr_t)&gHeadPartLayer)
            *layer = 0;
        else if (a == (uintptr_t)&gLeftArmPartLayer)
            *layer = 1;
        else if (a == (uintptr_t)&gRightArmPartLayer)
            *layer = 2;
        else if (a == (uintptr_t)&gLegPartLayer)
            *layer = 3;
        return *layer >= 0 ? (const struct SpriteNodeDesc *)kLayers[*layer] : NULL;
    }
    return a >> 24 == 0x08 || a >> 24 == 0x09 ? d : NULL;
}

static void put_mold(FILE *f, const struct SpriteNodeDesc *d, int n, int *first) {
    const u8 *b = (const u8 *)d;
    fprintf(f, "%s\"%d\": {\"pv\": %d, \"ph\": %d, \"jv\": %d, \"jh\": %d, \"depth\": %d, \"sibling\": %d, \"child\": %d, "
               "\"pal\": %d, \"h\": %d, \"w\": %d, \"div\": %d, \"flags\": %d}",
            *first ? "" : ", ", n, (int)d->pivotX, (int)d->pivotY, d->jointX, d->jointY, d->depthOffset, d->sibling,
            d->child, d->paletteNum, b[18], b[19], b[20], b[21]);
    *first = 0;
}

static void put_table(FILE *f, const char *name, const u8 *table) {
    int n, first = 1, layer;
    fprintf(f, "\"%s\": {", name);
    for (n = 1; n < 64; n++) {
        const struct SpriteNodeDesc *d = mold(table, n, &layer);
        if (d != NULL)
            put_mold(f, d, n, &first);
    }
    fprintf(f, "}");
}

// a key written already (a node twice in the four lists, as a form's head and arms)
static int seen(const char (*keys)[24], int n, const char *key) {
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(keys[i], key))
            return 1;
    return 0;
}

int port_rig_dump(const char *ids_arg, const char *path) {
    static u8 buf[0x8000];
    static char keys[32][24];
    int nkeys = 0;
    char key[24];
    int ids[4], k, i, first = 1;
    FILE *f;
    if (sscanf(ids_arg, "%d,%d,%d,%d", &ids[0], &ids[1], &ids[2], &ids[3]) != 4) {
        fprintf(stderr, "--rig-dump: H,R,L,G part ids\n");
        return 2;
    }
    for (k = 0; k < 4; k++)
        if (ids[k] < 0 || ids[k] > MEDAPART_COUNT + 64) { // the Medachange forms are past the bots
            fprintf(stderr, "--rig-dump: part id %d out of range\n", ids[k]);
            return 2;
        }
    if (!(f = fopen(path, "w")))
        return 1;
    fprintf(f, "{\"parts\": [%d, %d, %d, %d], \"legs_column\": %d,\n", ids[0], ids[1], ids[2], ids[3],
            gLegPartPoseSets[ids[3]]);
    put_table(f, "core", gMedabotSpriteNodeDescs);
    { // the part layers: node -> part kind (0 head, 1 right arm, 2 left arm, 3 legs); its child is that part's root
        static const int kKind[4] = {0, 2, 1, 3}; // mold()'s layer order: head, left arm, right arm, legs
        int n, layer, firstl = 1;
        fprintf(f, ",\n\"layers\": {");
        for (n = 1; n < 64; n++)
            if (mold(gMedabotSpriteNodeDescs, n, &layer) && layer >= 0)
                fprintf(f, "%s\"%d\": %d", firstl ? "" : ", ", n, kKind[layer]), firstl = 0;
        fprintf(f, "}");
    }
    fprintf(f, ",\n");
#if EXP_NAVI_SPRITES
    put_table(f, "navi", gNaviSpriteNodeDescs);
#else
    fprintf(f, "\"navi\": {}");
#endif
    fprintf(f, ",\n\"lists\": [");
    for (k = 0; k < 4; k++) {
        const struct SpriteTileRef *r = part_row(k, ids[k]);
        fprintf(f, "%s[", k ? ", " : "");
        for (i = 0; i < (k == 3 ? 8 : 4) && r[i].node; i++)
#if EXP_NAVI_SPRITES
            fprintf(f, "%s{\"node\": %d, \"frame\": %d, \"affine\": %d, \"alt\": %d, \"navi\": %d, \"lift\": %d}",
                    i ? ", " : "", r[i].node, r[i].frame, r[i].affine, r[i].alt, r[i].navi, (s8)r[i].lift);
#else
            fprintf(f, "%s{\"node\": %d, \"frame\": %d, \"affine\": %d, \"alt\": %d, \"navi\": 0}", i ? ", " : "",
                    r[i].node, r[i].frame, r[i].affine, r[i].alt);
#endif
        fprintf(f, "]");
    }
    fprintf(f, "],\n\"tiles\": {");
    for (k = 0; k < 4; k++) {
        const struct SpriteTileRef *r = part_row(k, ids[k]);
        for (i = 0; i < (k == 3 ? 8 : 4) && r[i].node; i++) {
            int layer, navi = 0, n, j, h, w;
            const struct SpriteNodeDesc *d;
#if EXP_NAVI_SPRITES
            navi = r[i].navi;
#endif
            d = mold(navi ? gNaviSpriteNodeDescs : gMedabotSpriteNodeDescs, r[i].node, &layer);
            if (d == NULL || layer >= 0 || d->frames[r[i].frame * 2] == NULL)
                continue;
            snprintf(key, sizeof(key), "%s/%d/%d", navi ? "navi" : "core", r[i].node, r[i].frame);
            if (seen(keys, nkeys, key) || nkeys == 32)
                continue;
            snprintf(keys[nkeys++], 24, "%s", key);
            h = d->wDiv > 1 ? d->width / d->wDiv : d->width;
            w = d->hDiv > 1 ? d->height / d->hDiv : d->height;
            n = (int)dma3_copy_or_decompress(d->frames[r[i].frame * 2], buf);
            if (n <= 0 || n > (int)sizeof(buf))
                n = h * w / 2;
            fprintf(f, "%s\"%s\": \"", first ? "" : ",\n", key);
            for (j = 0; j < n; j++)
                fprintf(f, "%02x", buf[j]);
            fprintf(f, "\"");
            first = 0;
        }
    }
    fprintf(f, "},\n\"palettes\": {");
    first = 1;
    nkeys = 0;
    for (k = 0; k < 4; k++) {
        const struct SpriteTileRef *r = part_row(k, ids[k]);
        for (i = 0; i < (k == 3 ? 8 : 4) && r[i].node; i++) {
            int layer, navi = 0, j;
            const struct SpriteNodeDesc *d;
            const u16 *p;
#if EXP_NAVI_SPRITES
            navi = r[i].navi;
#endif
            d = mold(navi ? gNaviSpriteNodeDescs : gMedabotSpriteNodeDescs, r[i].node, &layer);
            // a palette pointer equal to the tiles' = the part's first piece's palette (load_sprite_tree_recursive)
            if (d == NULL || layer >= 0 || !(p = (const u16 *)d->frames[r[i].frame * 2 + 1]) ||
                (const void *)p == (const void *)d->frames[r[i].frame * 2])
                continue;
            snprintf(key, sizeof(key), "%s/%d/%d", navi ? "navi" : "core", r[i].node, r[i].frame);
            if (seen(keys, nkeys, key) || nkeys == 32)
                continue;
            snprintf(keys[nkeys++], 24, "%s", key);
            fprintf(f, "%s\"%s\": [", first ? "" : ", ", key);
            for (j = 0; j < 16; j++)
                fprintf(f, "%s%d", j ? ", " : "", p[j]);
            fprintf(f, "]");
            first = 0;
        }
    }
    fprintf(f, "}}\n");
    fclose(f);
    return 0;
}

// --poses-dump FILE: the battle poses of the image as this run has it (the Navi's molds 50-63 have rows here, the
// Rokusho ROM's tables stop at 49): {"anim_ids": [[7 scripts] per line], "scripts": [{"ends": [...], "angles":
// [[keys] per node 1-63], "offsets": [[[down, right] per key] per node 1-63]}]}.
int port_poses_dump(const char *path) {
    int s, n, k, count, lines;
    FILE *f;
    for (count = 0; count < 255; count++) {
        uintptr_t e = (uintptr_t)gPoseKeyframeEnds[count], a = (uintptr_t)gPoseKeyframeAngles[count],
                  o = (uintptr_t)gPoseKeyframeOffsets[count];
        if (e >> 24 < 0x08 || e >> 24 > 0x09 || a >> 24 < 0x08 || a >> 24 > 0x09 || o >> 24 < 0x08 || o >> 24 > 0x09)
            break;
    }
    if (!(f = fopen(path, "w")))
        return 1;
    fprintf(f, "{\"anim_ids\": [");
    for (lines = 0; lines < 255; lines++) {
        for (k = 0; k < 7 && gPoseAnimIds[lines][k] < (u32)count; k++)
            ;
        if (k < 7)
            break;
        fprintf(f, "%s[", lines ? ", " : "");
        for (k = 0; k < 7; k++)
            fprintf(f, "%s%u", k ? ", " : "", gPoseAnimIds[lines][k]);
        fprintf(f, "]");
    }
    fprintf(f, "],\n\"scripts\": [");
    for (s = 0; s < count; s++) {
        const u8 *ends = gPoseKeyframeEnds[s];
        int keys = 0;
        while (ends[keys])
            keys++;
        fprintf(f, "%s\n{\"ends\": [", s ? "," : "");
        for (k = 0; k < keys; k++)
            fprintf(f, "%s%d", k ? ", " : "", ends[k]);
        fprintf(f, "], \"angles\": [");
        for (n = 1; n < 64; n++) {
            fprintf(f, "%s[", n > 1 ? ", " : "");
            for (k = 0; k < keys; k++)
                fprintf(f, "%s%d", k ? ", " : "", gPoseKeyframeAngles[s][(n - 1) * keys + k]);
            fprintf(f, "]");
        }
        fprintf(f, "], \"offsets\": [");
        for (n = 1; n < 64; n++) {
            fprintf(f, "%s[", n > 1 ? ", " : "");
            for (k = 0; k < keys; k++)
                fprintf(f, "%s[%d, %d]", k ? ", " : "", gPoseKeyframeOffsets[s][((n - 1) * keys + k) * 2],
                        gPoseKeyframeOffsets[s][((n - 1) * keys + k) * 2 + 1]);
            fprintf(f, "]");
        }
        fprintf(f, "]}");
    }
    fprintf(f, "]}\n");
    fclose(f);
    return 0;
}
