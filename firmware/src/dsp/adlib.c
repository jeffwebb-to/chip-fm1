/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Jeff Webb */
/* See adlib.h. */
#include "adlib.h"

static const char *const adlib_wave_names[4] = { "Sine", "Half", "Abs", "Sqr" };
static const char *const adlib_dist_names[7] = { "Diode", "Clip", "SAT", "BFZ", "PDIST", "Fold", "Crush" };

static const x0x_param_t params[ADLIB_NPARAMS] = {
    { "Tune", 127, 64, 0 },        /* A4 = 440 + (pot - 64) * 0.625 Hz, same range as the other parts */
    { "Decay", 127, 70, 0 },       /* 50 .. 6000 ms: a melodic bass sustains, not a pluck
                                    * (bass808m.h's m808, which this replaces, held around -5 dB
                                    * a full second in; this range/default aims for the same) */
    { "FmDpth", 127, 70, 0 },      /* modulator peak index, 0 .. ~8 */
    { "Ratio", 127, 42, 0 },       /* modulator : carrier, 0.25 .. 8x, exponential */
    { "Fdback", 127, 20, 0 },      /* 0 .. ~0.5 turns of self-phase-mod on the carrier */
    { "CWave", 3, 0, adlib_wave_names },
    { "MWave", 3, 0, adlib_wave_names },
    { "Glide", 127, 0, 0 },        /* 2 .. 500 ms portamento */
    { "Drive", 127, 35, 0 },
    { "DrvType", 6, 0, adlib_dist_names },
};

int adlib_nparams(void) { return ADLIB_NPARAMS; }
const x0x_param_t *adlib_param(int i) { return (i >= 0 && i < ADLIB_NPARAMS) ? &params[i] : 0; }
int adlib_get(const adlib_t *a, int i) { return (i >= 0 && i < ADLIB_NPARAMS) ? a->pot[i] : 0; }

void adlib_set(adlib_t *a, int i, int v)
{
    float n;
    if (i < 0 || i >= ADLIB_NPARAMS)
        return;
    if (v < 0) v = 0;
    if (v > params[i].max) v = params[i].max;
    a->pot[i] = (uint8_t)v;
    n = (float)v * (1.0f / 127.0f);
    switch (i) {
    case ADLIB_TUNE: a->tuning = 440.0f + (float)(v - 64) * 0.625f; break;
    case ADLIB_DECAY: a->decay_c = 50.0f + 5950.0f * n; break;
    case ADLIB_FMDEPTH: a->fm_depth = n * 8.0f; break;
    case ADLIB_RATIO: a->ratio = 0.25f * fm_exp2f(n * 5.0f); break;         /* 0.25 .. 8x */
    case ADLIB_FEEDBACK: a->feedback = n * 0.5f; break;
    case ADLIB_CWAVE: a->cwave = v; break;
    case ADLIB_MWAVE: a->mwave = v; break;
    case ADLIB_GLIDE: a->slew_c = 1.0f - fm_exp2f(-1000.0f / ((2.0f + 498.0f * n) * ADLIB_SR * 1.4427f)); break;
    case ADLIB_DRIVE: a->drv_amt = n * 6.0f < 0.05f ? 0.05f : n * 6.0f; d9_shape_prep(&a->shape, a->drv_amt, a->drv_type); break;
    case ADLIB_DRVTYPE: a->drv_type = v; d9_shape_prep(&a->shape, a->drv_amt, a->drv_type); break;
    default: break;
    }
}

void adlib_init(adlib_t *a)
{
    uint8_t *p = (uint8_t *)a;
    unsigned k;
    int i;
    for (k = 0; k < sizeof(*a); k++)
        p[k] = 0;
    for (i = 0; i < ADLIB_NPARAMS; i++)
        adlib_set(a, i, params[i].def);
    a->target_hz = a->freq = a->tuning;
    a->idle = 1;
}

void adlib_note_on(adlib_t *a, int note, int accent, int slide)
{
    (void)accent;                        /* no separate accent shaping yet: kept simple, honest
                                           * (bass808m.h's m808_note_on, which this replaces, is
                                           * the same way) */
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    a->target_hz = a->tuning * fm_exp2f((float)(note - 69) * (1.0f / 12.0f));
    if (!(slide && a->gate)) {
        a->freq = a->target_hz;          /* no portamento into this note */
        d9_env_set(&a->amp, 1.0f);
        d9_env_exp(&a->amp, 0.00001f, a->decay_c * D9_MS);
        a->phase_c = a->phase_m = 0.0f;
        a->fb_hist = 0.0f;
    }
    if (!a->started)
        a->freq = a->target_hz;
    a->gate = 1;
    a->idle = 0;
    a->quiet = 0;
    a->started = 1;
}

void adlib_note_off(adlib_t *a) { a->gate = 0; }

static inline float adlib_wave(float turns, int type)
{
    float frac = turns - fm_floorf(turns);
    switch (type) {
    case ADLIB_WAVE_HALF: { float s = fm_sin_turns(frac); return s > 0.0f ? s : 0.0f; }
    case ADLIB_WAVE_ABS: return fm_fabsf(fm_sin_turns(frac));
    case ADLIB_WAVE_SQUARE: return frac < 0.5f ? 1.0f : -1.0f;
    default: return fm_sin_turns(frac);
    }
}

void adlib_render(adlib_t *a, float *out, int n)
{
    int i;
    if (a->idle) {
        for (i = 0; i < n; i++)
            out[i] = 0.0f;
        return;
    }
    d9_env_anchor(&a->amp);
    float phase_c = a->phase_c, phase_m = a->phase_m, freq = a->freq, fb = a->fb_hist;
    for (i = 0; i < n; i++) {
        freq += (a->target_hz - freq) * a->slew_c;
        phase_m += freq * a->ratio * (1.0f / ADLIB_SR);
        phase_m -= fm_floorf(phase_m);
        float mod = adlib_wave(phase_m, a->mwave) * a->fm_depth;
        phase_c += freq * (1.0f / ADLIB_SR);
        phase_c -= fm_floorf(phase_c);
        float amp = d9_env_tick(&a->amp);
        float carrier = adlib_wave(phase_c + mod * (1.0f / 8.0f) + fb * a->feedback, a->cwave);
        fb = carrier;
        float y = d9_shape(&a->shape, carrier, a->crush_st) * amp;
        out[i] = y;
    }
    a->phase_c = phase_c; a->phase_m = phase_m; a->freq = fm_flush(freq); a->fb_hist = fb;

    if (!a->gate && a->amp.cur < 1e-4f) {
        a->quiet += n;
        if (a->quiet >= ADLIB_IDLE_HOLD)
            a->idle = 1;
    } else {
        a->quiet = 0;
    }
}
