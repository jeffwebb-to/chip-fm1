/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Jeff Webb */
/* See mod.h. */
#include "mod.h"

#define MOD_FM_RATIO 1.41f                /* modulator : carrier, close to root 2 -- an INHARMONIC
                                           * ratio on purpose (blip.h's reasoning: a plain octave read
                                           * as tonal, like a tom, instead of a "blip" edge) */
#define MOD_IDLE_HOLD 4410                /* 100 ms of near-silence before render idles */
#define MOD_MOD_FRAC 0.22f
#define MOD_MOD_FLOOR_MS 4.0f

static const x0x_param_t params[MOD_NPARAMS] = {
    { "Tune", 127, 64, 0 },
    { "Decay", 127, 18, 0 },
    { "Bright", 127, 85, 0 },
    { "Glide", 127, 0, 0 },
    { "LRate", 127, 50, 0 },
    { "LDepth", 127, 20, 0 },
    { "Cutoff", 127, 100, 0 },
    { "ArpX", 24, 0, 0 },          /* semitones, ProTracker 0xy's x -- 0 = off */
    { "ArpY", 24, 0, 0 },          /* semitones, ProTracker 0xy's y -- 0 = off */
    { "ArpSpd", 127, 70, 0 },      /* 3 .. 30 Hz: how fast a held note cycles root/+X/+Y */
};

int mod_nparams(void) { return MOD_NPARAMS; }
const x0x_param_t *mod_param(int i) { return (i >= 0 && i < MOD_NPARAMS) ? &params[i] : 0; }
int mod_get(const mod_t *b, int i) { return (i >= 0 && i < MOD_NPARAMS) ? b->pot[i] : 0; }

static float rc_coeff(float tau_ms, float fs)
{
    return tau_ms > 0.0f ? fm_expf(-1000.0f / (tau_ms * fs)) : 0.0f;
}

/* target_hz from the held note's root and the arp's current step (always recomputed together,
 * same pattern as sid.c's sid_retarget) */
static void mod_retarget(mod_t *b, float root_hz)
{
    const int semis = b->arp_step == 1 ? b->arp_x : b->arp_step == 2 ? b->arp_y : 0;
    b->root_hz = root_hz;
    b->target_hz = root_hz * fm_exp2f((float)semis * (1.0f / 12.0f));
}

void mod_set(mod_t *b, int i, int v)
{
    float n;
    if (i < 0 || i >= MOD_NPARAMS)
        return;
    if (v < 0) v = 0;
    if (v > params[i].max) v = params[i].max;
    b->pot[i] = (uint8_t)v;
    n = (float)v * (1.0f / 127.0f);
    switch (i) {
    case MOD_TUNE:
        b->tuning = 440.0f + (float)(v - 64) * 0.625f;
        break;
    case MOD_DECAY: {
        float tau = 15.0f + 885.0f * n;
        b->decay_c = rc_coeff(tau, MOD_SR);
        b->mdecay_c = rc_coeff(fm_maxf(MOD_MOD_FLOOR_MS, tau * MOD_MOD_FRAC), MOD_SR);
        break;
    }
    case MOD_BRIGHT:
        b->fm_depth = n * 8.0f;
        break;
    case MOD_GLIDE:
        b->glide_c = rc_coeff(2.0f + 498.0f * n, MOD_SR);
        break;
    case MOD_LRATE:
        b->lfo_rate = (0.05f * fm_exp2f(n * 7.3219f)) * (1.0f / MOD_SR);
        break;
    case MOD_LDEPTH:
        b->lfo_depth_oct = n * 1.5f;
        break;
    case MOD_CUTOFF:
        b->base_cutoff = 300.0f * fm_exp2f(n * 4.7370f);
        break;
    case MOD_ARPX: b->arp_x = v; break;
    case MOD_ARPY: b->arp_y = v; break;
    case MOD_ARPSPEED: b->arp_rate = (3.0f * fm_exp2f(n * 3.3219f)) * (1.0f / MOD_SR); break;   /* 3 .. 30 Hz */
    default: break;
    }
}

void mod_init(mod_t *b)
{
    uint8_t *p = (uint8_t *)b;
    unsigned k;
    int i;
    for (k = 0; k < sizeof(*b); k++)
        p[k] = 0;
    for (i = 0; i < MOD_NPARAMS; i++)
        mod_set(b, i, params[i].def);
    b->target_hz = b->freq = b->root_hz = b->tuning;
    b->idle = 1;
}

void mod_note_on(mod_t *b, int note, int accent, int slide)
{
    (void)accent;                        /* no separate accent shaping yet: kept simple, honest
                                           * (blip.h's blip_note_on, which this replaces, is the
                                           * same way) */
    (void)slide;                         /* spart_t carries no tie bit (pattern.h), so unlike a
                                           * sequenced legato, GLIDE here always slews pitch toward
                                           * the new note - a monosynth portamento, not a tie */
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    b->arp_step = 0;
    b->arp_phase = 0.0f;
    mod_retarget(b, b->tuning * fm_exp2f((float)(note - 69) * (1.0f / 12.0f)));
    if (!b->started)
        b->freq = b->target_hz;          /* the very first note: no glide in from silence */
    b->env_y = 1.0f;                     /* always hard-retrigger: instant attack, no rising stage */
    b->menv_y = 1.0f;
    b->gate = 1;
    b->idle = 0;
    b->quiet = 0;
    b->started = 1;
}

void mod_note_off(mod_t *b) { b->gate = 0; }

void mod_render(mod_t *b, float *out, int n)
{
    int i;
    float phase, phase_m, freq, target, env_y, menv_y, filt_z;
    float glide_c, decay_c, mdecay_c, fm_depth, lfo_a;
    if (b->idle) {
        for (i = 0; i < n; i++)
            out[i] = 0.0f;
        return;
    }

    /* the filter LFO, block-rate (blip.h's reasoning: slow by design, so a per-block update is
     * inaudibly different from a per-sample one, and spares a transcendental call per sample) */
    {
        float ph = b->lfo_phase + b->lfo_rate * (float)n;
        float lfo_val, cutoff_hz;
        ph -= fm_floorf(ph);
        b->lfo_phase = ph;
        lfo_val = fm_sin_turns(ph);
        cutoff_hz = fm_clampf(b->base_cutoff * fm_exp2f(lfo_val * b->lfo_depth_oct), 60.0f, 16000.0f);
        lfo_a = fm_expf(-FM_TWO_PI * cutoff_hz * (1.0f / MOD_SR));
    }

    phase = b->phase; phase_m = b->phase_m; freq = b->freq; target = b->target_hz;
    env_y = b->env_y; menv_y = b->menv_y; filt_z = b->filt_z;
    glide_c = b->glide_c; decay_c = b->decay_c; mdecay_c = b->mdecay_c; fm_depth = b->fm_depth;
    for (i = 0; i < n; i++) {
        float fm_, mod, y;
        /* the ProTracker arpeggio: while held, cycle root / +ArpX / +ArpY at ArpSpeed -- glides
         * through the same portamento recurrence below, same reasoning as sid.c's SID arp */
        if (b->gate && (b->arp_x || b->arp_y)) {
            b->arp_phase += b->arp_rate;
            if (b->arp_phase >= 1.0f) {
                b->arp_phase -= 1.0f;
                b->arp_step = (b->arp_step + 1) % 3;
                mod_retarget(b, b->root_hz);
                target = b->target_hz;
            }
        }
        freq += (target - freq) * glide_c;
        fm_ = freq * MOD_FM_RATIO;
        phase_m += fm_ * (1.0f / MOD_SR);
        if (phase_m >= 1.0f) phase_m -= 1.0f;
        mod = fm_sinf(FM_TWO_PI * phase_m) * (fm_depth * menv_y);
        phase += freq * (1.0f / MOD_SR);
        if (phase >= 1.0f) phase -= 1.0f;
        y = fm_sinf(FM_TWO_PI * phase + mod) * env_y;
        filt_z += (y - filt_z) * (1.0f - lfo_a);         /* one-pole lowpass, also the output smoothing */
        out[i] = filt_z;
        env_y *= decay_c;
        menv_y *= mdecay_c;
    }
    b->phase = phase; b->phase_m = phase_m; b->freq = fm_flush(freq); b->target_hz = target;
    b->env_y = fm_flush(env_y); b->menv_y = fm_flush(menv_y); b->filt_z = fm_flush(filt_z);

    if (!b->gate && b->env_y < 1e-4f) {
        b->quiet += n;
        if (b->quiet >= MOD_IDLE_HOLD) {
            b->filt_z = 0.0f;
            b->idle = 1;
        }
    } else {
        b->quiet = 0;
    }
}
