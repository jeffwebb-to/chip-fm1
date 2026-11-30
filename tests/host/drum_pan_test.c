/* SPDX-License-Identifier: GPL-3.0-only */
/* Drum voice pans (X0X / CHiP-FM1): every voice centred, drums_render_st / dmg_render_st give both sides
 * exactly the mono render's dry (and the same sends); a voice panned hard left leaves the right empty. */
#include <stdio.h>
#include <string.h>
#include "drums.h"
#include "dmg.h"

#define N 256
static int fails;
static void check(int ok, const char *what)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    fails += !ok;
}
static drums_t a9, b9;
static dmg_t a8, b8;

int main(void)
{
    static float d[N], r[N], y[N], l[N], rr[N], r2[N], y2[N];
    int b, i, v, same = 1, quiet = 1, loud = 0;
    drums_init(&a9);
    drums_init(&b9);
    for (b = 0; b < 300; b++) {
        if (b % 25 == 0)
            for (v = 0; v < DK_NUM; v++) {
                drums_trigger(&a9, v, 1.0f);
                drums_trigger(&b9, v, 1.0f);
            }
        memset(d, 0, sizeof d); memset(r, 0, sizeof r); memset(y, 0, sizeof y);
        memset(l, 0, sizeof l); memset(rr, 0, sizeof rr); memset(r2, 0, sizeof r2); memset(y2, 0, sizeof y2);
        drums_render(&a9, d, r, y, N);
        drums_render_st(&b9, l, rr, r2, y2, N);
        same &= !memcmp(d, l, sizeof d) && !memcmp(d, rr, sizeof d) && !memcmp(r, r2, sizeof r) && !memcmp(y, y2, sizeof y);
    }
    check(same, "DRUMS: every voice centred: stereo == mono, bit for bit");
    dmg_init(&a8);
    dmg_init(&b8);
    same = 1;
    for (b = 0; b < 300; b++) {
        if (b % 25 == 0)
            for (v = 0; v < GK_NUM; v++) {
                dmg_trigger(&a8, v, 1.0f);
                dmg_trigger(&b8, v, 1.0f);
            }
        memset(d, 0, sizeof d); memset(r, 0, sizeof r); memset(y, 0, sizeof y);
        memset(l, 0, sizeof l); memset(rr, 0, sizeof rr); memset(r2, 0, sizeof r2); memset(y2, 0, sizeof y2);
        dmg_render(&a8, d, r, y, N);
        dmg_render_st(&b8, l, rr, r2, y2, N);
        same &= !memcmp(d, l, sizeof d) && !memcmp(d, rr, sizeof d) && !memcmp(r, r2, sizeof r) && !memcmp(y, y2, sizeof y);
    }
    check(same, "DMG: every track centred: stereo == mono, bit for bit");
    /* hard left: the snare (drums) and the clap (dmg), the right stays empty. Unlike the circuit
     * models these replaced, DRUMS and DMG are entirely pot-driven - init() alone leaves a voice's
     * level/decay/tune at 0 (the real firmware's engine_apply_sound() is what sets a project's
     * pots after init), so this needs its own defaults applied to actually make a sound here. */
    drums_init(&b9);
    for (v = 0; v < drums_nparams(DK_KIT); v++)        /* Accent/Veloc too: drums_trigger's vgain
                                                         * is 0 without them, as init() leaves it */
        drums_set(&b9, DK_KIT, v, drums_param(DK_KIT, v)->def);
    for (v = 0; v < drums_nparams(DK_SNARE); v++)
        drums_set(&b9, DK_SNARE, v, drums_param(DK_SNARE, v)->def);
    drums_set(&b9, DK_SNARE, drums_nparams(DK_SNARE) - 1, 0);
    dmg_init(&b8);
    for (v = 0; v < dmg_nparams(GK_KIT); v++)
        dmg_set(&b8, GK_KIT, v, dmg_param(GK_KIT, v)->def);
    for (v = 0; v < dmg_nparams(GK_CLAP); v++)
        dmg_set(&b8, GK_CLAP, v, dmg_param(GK_CLAP, v)->def);
    dmg_set(&b8, GK_CLAP, dmg_nparams(GK_CLAP) - 1, 0);
    drums_pan_settle(&b9);                           /* as the engine does while the kit is silent */
    dmg_pan_settle(&b8);
    for (b = 0; b < 40; b++) {
        if (b == 0) {
            drums_trigger(&b9, DK_SNARE, 1.0f);
            dmg_trigger(&b8, GK_CLAP, 1.0f);
        }
        memset(l, 0, sizeof l); memset(rr, 0, sizeof rr); memset(r2, 0, sizeof r2); memset(y2, 0, sizeof y2);
        drums_render_st(&b9, l, rr, r2, y2, N);
        dmg_render_st(&b8, l, rr, r2, y2, N);
        for (i = 0; i < N; i++) {
            quiet &= rr[i] == 0.0f;
            loud |= l[i] > 0.01f || l[i] < -0.01f;
        }
    }
    check(quiet && loud, "pan hard left: all on the left, nothing on the right");
    printf(fails ? "drum pan: %d FAILED\n" : "drum pan: ok\n", fails);
    return fails != 0;
}
