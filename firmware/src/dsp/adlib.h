/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Jeff Webb */
/* CHiP-FM1's ADLIB: a 2-operator FM bass/lead, in bass808m's old slot (the
 * melodic 808 bass, "303 B"). A carrier and a modulator, four OPL2-ish
 * waveforms each (Sine, HalfSine, AbsSine, Square -- not the full eight: this
 * is the flavour, not a clone), and a feedback path from the carrier's own
 * last sample back into its phase, the classic cheap-FM-chip trick for
 * turning a sine into something gnarlier without more operators.
 *
 * Not a port of anything -- a from-scratch lean voice in the spirit of
 * bass808m.h's melodic 808 (which this replaces): one decay envelope, no
 * sustain stage, hard-retriggered like blip.c unless legato (SLIDE held into
 * a note already gated). Mono, 44.1 kHz, float, no libm beyond fastmath's,
 * no allocation. Same calling convention as the engine it replaces. */
#pragma once
#include <stdint.h>
#include "x0x_param.h"
#include "drum909_dsp.h"

#define ADLIB_SR 44100.0f
#define ADLIB_IDLE_HOLD 4410         /* 100 ms of near-silence before render idles */

enum {
    ADLIB_TUNE, ADLIB_DECAY, ADLIB_FMDEPTH, ADLIB_RATIO,
    ADLIB_FEEDBACK, ADLIB_CWAVE, ADLIB_MWAVE, ADLIB_GLIDE,
    ADLIB_DRIVE, ADLIB_DRVTYPE, ADLIB_NPARAMS
};
enum { ADLIB_WAVE_SINE, ADLIB_WAVE_HALF, ADLIB_WAVE_ABS, ADLIB_WAVE_SQUARE };

typedef struct adlib {
    uint8_t pot[ADLIB_NPARAMS];

    /* derived from the pots */
    float tuning;
    float decay_c;             /* ms, fed to d9_env_exp at trigger */
    float fm_depth;            /* modulator peak index, 0 .. ~8 */
    float ratio;                /* modulator : carrier frequency */
    float feedback;             /* 0 .. ~0.5 turns of self-phase-mod */
    int cwave, mwave;
    float slew_c;
    float drv_amt;
    int drv_type;
    d9_shape_t shape;

    /* voice */
    int gate, idle, started, quiet;
    float target_hz, freq;      /* portamento target and the slewed, currently-sounding pitch */
    float phase_c, phase_m;     /* turns, 0..1 */
    float fb_hist;              /* the carrier's last output, fed back into its own phase */
    d9_env_t amp;
    float crush_st[2];
} adlib_t;

void adlib_init(adlib_t *a);
void adlib_note_on(adlib_t *a, int note, int accent, int slide);
void adlib_note_off(adlib_t *a);
void adlib_render(adlib_t *a, float *out, int n);
int adlib_nparams(void);
const x0x_param_t *adlib_param(int i);
void adlib_set(adlib_t *a, int i, int value);
int adlib_get(const adlib_t *a, int i);
