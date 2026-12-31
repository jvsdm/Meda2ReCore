// Medachange paid by the Drive (EXP_MEDACHANGE_DRIVE): the ruleset's switch and each Drive's Medaforce cost.
// The costs are ours, not the Medarot Navi's: docs/superpowers/specs/2026-12-29-medachange-drive-mf-design.md says how
// each one was reached (tools/native/tests/test_medachange_drive.py compares them with its table).
#include <stddef.h>
#include "gba/types.h"
#include "config/expansion.h"
#include "structs.h"
#include "port_mods.h"
#include "port_rulesets.h"

const char *port_ruleset(void); // port_save.c

// By form (gNaviMedachange - 1): Drives A, B, C. A passive Drive has none.
const u8 gPortDriveMf[PORT_FORM_COUNT][3] = {
    {0, 0, 0}, // 1 Cut Sparrow
    {0, 0, 0}, // 2 Tri-Ptera
    {20, 0, 20}, // 3 Longleg
    {0, 20, 20}, // 4 Blazer-Multi
    {20, 0, 0}, // 5 Misty Tail
    {0, 20, 0}, // 6 Pupa Beetle
    {0, 20, 0}, // 7 Pupa Stag
    {40, 20, 20}, // 8 Mistral
    {0, 0, 0}, // 9 Scythe Cutter
    {20, 0, 0}, // 10 Mono-Cruziana
    {20, 0, 0}, // 11 Capricorn
    {20, 0, 0}, // 12 Dreitheist
    {0, 0, 0}, // 13 Sonic Stag
    {20, 0, 0}, // 14 Pegasus Rider
    {0, 0, 0}, // 15 Beelzebubbler
    {0, 0, 0}, // 16 Taurus
    {0, 0, 0}, // 17 Silvarion
    {0, 0, 0}, // 18 Granbeetle
    {0, 0, 0}, // 19 Super Exp
    {20, 0, 0}, // 20 Dreiguous
    {20, 0, 0}, // 21 Luminous Stag
    {0, 0, 20}, // 22 Domestic
    {60, 20, 40}, // 23 Goldoran
    {20, 0, 0}, // 24 Kaiser Beetle
    {40, 0, 0}, // 25 Di-Tyranno
    {0, 0, 40}, // 26 San-Ninja
    {0, 0, 0}, // 27 Circred
    {0, 0, 0}, // 28 Passionate
    {0, 0, 0}, // 29 Ptolemic
    {40, 0, 0}, // 30 Noel
    {0, 0, 0}, // 31 Navi Commu
    {0, 40, 20}, // 32 Ophinichus
    {20, 0, 0}, // 33 Landracer
    {20, 0, 0}, // 34 Home Carry
    {0, 20, 20}, // 35 Dip
    {0, 0, 0}, // 36 Virgo
    {0, 0, 0}, // 37 Drimogera
    {20, 0, 0}, // 38 Bug Shield
    {20, 0, 0}, // 39 Dumpster
    {0, 0, 0}, // 40 Raccoon
    {0, 0, 0}, // 41 All-Head
    {0, 0, 20}, // 42 Quar-Brachio
    {0, 0, 0}, // 43 Pisces
    {40, 0, 0}, // 44 Dorcus
    {20, 0, 0}, // 45 Excise
    {0, 0, 0}, // 46 Straywolf
    {0, 0, 0}, // 47 Saikachis
    {20, 0, 0}, // 48 Unitris
    {60, 0, 0}, // 49 Brownbison
    {60, 0, 0}, // 50 Tyrrellbeetle
    {40, 0, 0}, // 51 Arcbeetle D
    {40, 0, 0}, // 52 Darkpanther
    {20, 20, 20}, // 53 Blossomail
};

int port_medachange_drive_rule(void) {
    const struct PortModRuleset *r = port_ruleset_mod(port_ruleset());
    return r && r->medachange_drive;
}

// Drive k (0-2) of the form of the bot whose legs are legs_id: a mod bot's own cost, else the form's
u32 port_drive_mf(u32 form, u32 legs_id, u32 k) {
    const u8 *own = port_mods_form_mf(legs_id);
    if (k > 2 || form == 0 || form > PORT_FORM_COUNT)
        return 0;
    return own ? own[k] : gPortDriveMf[form - 1][k];
}
