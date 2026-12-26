// The widescreen's scenes (port_wide_scenes.h): each edit is written only where the image has the byte it was made
// from; a script that differs keeps all of its own bytes (its edits are checked together first).
#include <stdio.h>
#include "port_wide_scenes.h"

static uint8_t *script_at(uint8_t *data, int script) {
    unsigned offsets = (unsigned)((data[0] | data[1] << 8) - 0x4000), banks = (unsigned)((data[2] | data[3] << 8) - 0x4000);
    uint8_t *h = data + 0x4000;
    unsigned start = (unsigned)((h[offsets + script * 2] | h[offsets + script * 2 + 1] << 8) - 0x4000);
    return data + (h[banks + script] << 14) + start;
}

int port_wide_scenes_apply(uint8_t *scripts) {
    int i = 0, n = 0;
    while (i < gPortWideEditCount) {
        int s = gPortWideEdits[i].script, j, ok = 1;
        uint8_t *p = script_at(scripts, s);
        for (j = i; j < gPortWideEditCount && gPortWideEdits[j].script == s; j++)
            if (p[gPortWideEdits[j].off] != gPortWideEdits[j].old && p[gPortWideEdits[j].off] != gPortWideEdits[j].new_)
                ok = 0;
        if (!ok)
            fprintf(stderr, "port: widescreen scene %d: not the script measured, left as it is\n", s);
        for (; i < j; i++)
            if (ok) {
                p[gPortWideEdits[i].off] = gPortWideEdits[i].new_;
                n++;
            }
    }
    return n;
}
