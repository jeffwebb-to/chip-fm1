/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Jeff Webb */
/* See sid.h. */
#include "sid.h"

#define SID_CTRL 64                 /* samples between filter-coefficient recomputes: a stepped
                                      * sweep, not interpolated -- see sid.h's header comment */
#define SID_DECLICK_MS 8.0f

static const char *const sid_wave_names[4] = { "Tri", "Saw", "Pulse", "Noise" };
static const char *const sid_dist_names[7] = { "Diode", "Clip", "SAT", "BFZ", "PDIST", "Fold", "Crush" };
static const char *const sid_arp_names[SID_ARP_N] = { "Off", "Oct", "Maj", "Min", "5th" };
/* three-step interval tables, semitones from the root -- an octave bounce, a major or minor
 * triad, and a power-chord fifth: the small set a one-voice SID tune fakes a chord with */
static const int8_t sid_arp_ivl[SID_ARP_N][3] = {
    { 0, 0, 0 }, { 0, 12, 0 }, { 0, 4, 7 }, { 0, 3, 7 }, { 0, 7, 12 },
};

static const x0x_param_t params[SID_NPARAMS] = {
    { "Cutoff", 127, 40, 0 },      /* 80 .. 6000 Hz, exponential: low by default -- an acid line */
    { "Reso", 127, 100, 0 },       /* Q 0.7 .. 14 */
    { "EnvMod", 127, 85, 0 },      /* 0 .. 6500 Hz of extra sweep from the decay envelope */
    { "Decay", 127, 55, 0 },       /* 30 .. 1500 ms, the filter sweep's own length */
    { "Accent", 127, 100, 0 },     /* 1 .. 4x the accented hit's gain and (via AccDec) its decay */
    { "Wave", 3, 2, sid_wave_names },           /* Tri / Saw / Pulse / Noise */
    { "Drive", 127, 50, 0 },
    { "Slide", 127, 40, 0 },       /* 2 .. 500 ms portamento, when a step's SLIDE flag is on */
    { "Tune", 127, 64, 0 },        /* A4 = 440 + (pot - 64) * 0.625 Hz, same range as the other parts */
    { "Volume", 127, 100, 0 },
    { "DrvType", 6, 0, sid_dist_names },
    { "AccDec", 127, 64, 0 },      /* the accented hit's own decay multiplier, 0.3 .. 3x Decay */
    { "PwmRate", 127, 35, 0 },     /* 0.05 .. 8 Hz, exponential */
    { "PwmDepth", 127, 0, 0 },     /* 0 .. 0.42 of duty swing (Wave: Pulse only) */
    { "ArpMode", SID_ARP_N - 1, 0, sid_arp_names },
    { "ArpRate", 127, 60, 0 },     /* 2 .. 24 Hz: how fast a held note cycles ArpMode's 3 steps */
};

int sid_nparams(void) { return SID_NPARAMS; }
const x0x_param_t *sid_param(int i) { return (i >= 0 && i < SID_NPARAMS) ? &params[i] : 0; }
int sid_get(const sid_t *s, int i) { return (i >= 0 && i < SID_NPARAMS) ? s->pot[i] : 0; }

static float sid_root_hz(const sid_t *s, int note)
{
    return s->tuning * fm_exp2f((float)(note - 69) * (1.0f / 12.0f));
}

/* target_hz from the held note and the arp's current step (always recomputed together) */
static void sid_retarget(sid_t *s, float root_hz)
{
    s->root_hz = root_hz;
    s->target_hz = root_hz * fm_exp2f((float)sid_arp_ivl[s->arp_mode][s->arp_step] * (1.0f / 12.0f));
}

void sid_set(sid_t *s, int i, int v)
{
    float n;
    if (i < 0 || i >= SID_NPARAMS)
        return;
    if (v < 0) v = 0;
    if (v > params[i].max) v = params[i].max;
    s->pot[i] = (uint8_t)v;
    n = (float)v * (1.0f / 127.0f);
    switch (i) {
    case SID_CUTOFF: s->cutoff = 80.0f * fm_exp2f(n * 6.228f); break;        /* 80 .. 6000 Hz */
    case SID_RESO: s->reso = 0.7f + n * 13.3f; break;
    case SID_ENVMOD: s->env_scaler = n * 6500.0f; break;
    case SID_DECAY: s->decay_c = 30.0f + 1470.0f * n; break;                 /* ms */
    case SID_ACCENT: s->accent = 1.0f + n * 3.0f; break;
    case SID_WAVE: s->wave = v; break;
    case SID_DRIVE: s->drv_amt = n * 6.0f < 0.05f ? 0.05f : n * 6.0f; d9_shape_prep(&s->shape, s->drv_amt, s->drv_type); break;
    case SID_SLIDE: s->slew_c = 1.0f - fm_exp2f(-1000.0f / ((2.0f + 498.0f * n) * SID_SR * 1.4427f)); break;
    case SID_TUNE: s->tuning = 440.0f + (float)(v - 64) * 0.625f; break;
    case SID_VOLUME: s->amp_scaler = n * n; break;                           /* square law, as the mixer's */
    case SID_DRVTYPE: s->drv_type = v; d9_shape_prep(&s->shape, s->drv_amt, s->drv_type); break;
    case SID_ACCDEC: s->accdec_c = 0.3f + n * 2.7f; break;                   /* x Decay */
    case SID_PWMRATE: s->pwm_rate = (0.05f * fm_exp2f(n * 7.3219f)) * (1.0f / SID_SR); break;
    case SID_PWMDEPTH: s->pwm_depth = n * 0.42f; break;
    case SID_ARPMODE: s->arp_mode = v; sid_retarget(s, s->root_hz); break;
    case SID_ARPRATE: s->arp_rate = (2.0f * fm_exp2f(n * 3.585f)) * (1.0f / SID_SR); break;   /* 2 .. 24 Hz */
    default: break;
    }
}

void sid_init(sid_t *s)
{
    uint8_t *p = (uint8_t *)s;
    unsigned k;
    int i;
    for (k = 0; k < sizeof(*s); k++)
        p[k] = 0;
    s->lfsr = 0xACE1u;
    for (i = 0; i < SID_NPARAMS; i++)
        sid_set(s, i, params[i].def);
    s->root_hz = s->target_hz = s->freq = s->tuning;
    s->idle = 1;
}

void sid_note_on(sid_t *s, int note, int accent, int slide)
{
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    const float f = sid_root_hz(s, note);
    const int legato = slide && s->gate;
    sid_retarget(s, f);
    if (!legato) {
        s->freq = s->target_hz;                 /* no portamento into this note */
        d9_env_set(&s->env_y, 1.0f);
        d9_env_exp(&s->env_y, 0.00001f, (accent ? s->accdec_c : 1.0f) * s->decay_c * D9_MS);
        d9_env_set(&s->amp_y, accent ? s->accent : 1.0f);
        s->arp_step = 0;
        sid_retarget(s, f);
        s->arp_phase = 0.0f;
    }
    if (s->idle)
        s->filt.x1 = s->filt.x2 = s->filt.y1 = s->filt.y2 = 0.0f;
    s->gate = 1;
    s->idle = 0;
    s->quiet = 0;
    s->started = 1;
}

void sid_note_off(sid_t *s)
{
    s->gate = 0;
    d9_env_exp(&s->amp_y, 0.00001f, SID_DECLICK_MS * D9_MS);
}

void sid_render(sid_t *s, float *out, int n)
{
    int i;
    if (s->idle) {
        for (i = 0; i < n; i++)
            out[i] = 0.0f;
        return;
    }

    /* the PWM LFO, block-rate (the same reasoning blip.c uses for its filter LFO: slow by
     * design, so a per-block update is inaudibly different from a per-sample one) */
    {
        float ph = s->pwm_phase + s->pwm_rate * (float)n;
        ph -= fm_floorf(ph);
        s->pwm_phase = ph;
    }
    const float duty = fm_clampf(0.5f + fm_sin_turns(s->pwm_phase) * s->pwm_depth, 0.08f, 0.92f);

    d9_env_anchor(&s->env_y);
    d9_env_anchor(&s->amp_y);
    for (i = 0; i < n; i++) {
        /* the arp: while held, step through ArpMode's 3 intervals at ArpRate -- always glides
         * through the existing portamento recurrence below, whatever SLIDE is set to */
        if (s->gate && s->arp_mode != SID_ARP_OFF) {
            s->arp_phase += s->arp_rate;
            if (s->arp_phase >= 1.0f) {
                s->arp_phase -= 1.0f;
                s->arp_step = (s->arp_step + 1) % 3;
                sid_retarget(s, s->root_hz);
            }
        }
        s->freq += (s->target_hz - s->freq) * s->slew_c;

        if (--s->ctrl_ctr <= 0) {
            float cutoff_now = fm_clampf(s->cutoff + s->env_scaler * s->env_y.cur, 60.0f, 9000.0f);
            d9_biquad_set(&s->filt, D9_LP, cutoff_now, s->reso);
            s->ctrl_ctr = SID_CTRL;
        }

        s->ph += d9_inc(s->freq);
        float osc;
        switch (s->wave) {
        case SID_WAVE_SAW: osc = (float)(int32_t)s->ph * (1.0f / 2147483648.0f); break;
        case SID_WAVE_PULSE: {
            float t = (float)(int32_t)s->ph * (1.0f / 4294967296.0f) + 0.5f;
            osc = t < duty ? 1.0f : -1.0f;
            break;
        }
        case SID_WAVE_NOISE: {
            uint16_t r = s->lfsr;
            uint16_t bit = (uint16_t)((r ^ (r >> 1)) & 1u);
            r = (uint16_t)((r >> 1) | (uint16_t)(bit << 14));
            s->lfsr = r == 0 ? 1u : r;
            osc = (r & 1u) ? -1.0f : 1.0f;
            break;
        }
        default: osc = d9_tri(s->ph); break;
        }

        float filt_y = d9_biquad_tick(&s->filt, osc);
        float amp = d9_env_tick(&s->amp_y);
        (void)d9_env_tick(&s->env_y);
        float y = d9_shape(&s->shape, filt_y, s->crush_st) * amp;
        out[i] = y * s->amp_scaler;
    }

    if (!s->gate && s->amp_y.cur < 1e-4f) {
        s->quiet += n;
        if (s->quiet >= SID_IDLE_HOLD)
            s->idle = 1;
    } else {
        s->quiet = 0;
    }
}
