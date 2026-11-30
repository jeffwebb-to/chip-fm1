/* SPDX-License-Identifier: GPL-3.0-only */
/* CHiP-FM1's DRUMS: an 11-voice chiptune/demoscene drum kit, built from noise and
 * pitch-drop oscillators instead of modelled analogue circuits -- the technique
 * real 8-bit sound chips (SID, AY-3-8910, the NES APU) and their trackers used
 * for drums: a square/triangle sweeping down fast for kick/tom/laser, shaped
 * noise for snare/hat/rim/clap, a few inharmonic square partials for a metallic
 * hit, and a sample-and-hold "crush" on noise for a glitch stab.
 *
 * Shares drum909_dsp.h's envelope / biquad / noise / shape / triangle helpers
 * (ported from 9W9, GPL-3.0) -- that header is generic DSP, not 909-specific;
 * fxbus.c depends on it too, so it stays even though drum909.c is gone.
 *
 * Mono, 44.1 kHz, float, no libm, no allocation. Same calling convention as
 * the engine it replaces: init / trigger / render(_st) / pan_settle / the
 * param accessors / active. */
#pragma once
#include <stdint.h>
#include "x0x_param.h"
#include "drum909_dsp.h"

enum {
    DK_KICK, DK_SNARE, DK_CLHAT, DK_OPHAT, DK_TOMLO, DK_TOMHI,
    DK_RIM, DK_CLAP, DK_METAL, DK_LASER, DK_GLITCH, DK_NUM, DK_KIT = DK_NUM
};

#define DK_MAX_PARAMS 10        /* most params any voice (or the kit) has */
#define DK_NZ_HIST 256          /* noise history kept across blocks (filter warm-up) */
#define DK_NZ_BUF (DK_NZ_HIST + 2 * 256)

/* KICK / TOM LO / TOM HI / LASER: one oscillator on a pitch-drop envelope.
 * Kick alone also gets a short noise click (the beater). */
typedef struct {
    float tune, decay, pdepth, ptime, click, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    uint32_t ph;
    d9_env_t pitch, amp, click_env;
    float crush_st[2];
    int32_t impulse, mute;
    uint8_t wave;           /* 0 = triangle, 1 = square (a harder, laser-ish edge) */
    uint8_t has_click;
} dk_drop_t;

typedef struct {
    float tune, tone, snappy, decay, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    uint32_t ph;
    d9_env_t pitch, amp, noise_env;
    d9_biquad_t noise_bp;
    float crush_st[2];
    int32_t mute;
} dk_snare_t;

/* CL-HAT / OP-HAT: two cascaded highpasses on noise. Open and closed choke
 * each other, same as a real 808/909's one-pair-of-cymbals wiring. */
typedef struct {
    float decay, tone, level;
    d9_biquad_t hp1, hp2;
    d9_env_t amp;
    int32_t mute;
} dk_hat_t;

typedef struct {
    float tune, decay, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    d9_biquad_t bp;
    d9_env_t amp;
    float crush_st[2];
    int32_t impulse, mute;
} dk_rim_t;

/* CLAP: three staggered noise bursts through a bandpass, then a tail -- the
 * same shape a real clap circuit (and most clones) use. */
typedef struct {
    float tune, spread, decay, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    d9_biquad_t bp;
    d9_env_t burst, tail;
    float crush_st[2];
    float next_pulse, vgain;
    int32_t pulse_index, mute;
} dk_clap_t;

/* METAL: three square partials at inharmonic ratios -- a cowbell/metallic
 * chiptune hit, in the spirit of the SID's sync-buzzer tricks. */
typedef struct {
    float tune, decay, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    uint32_t ph[3];
    d9_env_t amp;
    float crush_st[2];
    int32_t mute;
} dk_metal_t;

/* GLITCH: sample-and-hold noise (the CRUSH knob sets the hold length, so it
 * aliases harder) through a decay envelope -- a stepped, bitcrushed stab. */
typedef struct {
    float decay, crush, level;
    d9_env_t amp;
    float held;
    int32_t hold_ctr, mute;
} dk_glitch_t;

struct drums {
    dk_drop_t kick, tomlo, tomhi, laser;
    dk_snare_t snare;
    dk_hat_t clhat, ophat;
    dk_rim_t rim;
    dk_clap_t clap;
    dk_metal_t metal;
    dk_glitch_t glitch;
    float send_rev[DK_NUM], send_dly[DK_NUM];
    float pan_l[DK_NUM], pan_r[DK_NUM];     /* each voice's pan (x0x_pan_gains) */
    float pan_lc[DK_NUM], pan_rc[DK_NUM];   /* where each voice's pan gains are now, gliding to pan_l/r */
    float pan_dl[DK_NUM], pan_dr[DK_NUM];   /* this block's glide per sample */
    float accent, vel_depth;                /* kit */
    uint32_t noise;
    float nz_buf[DK_NZ_BUF];                /* noise, linear; the block plus >= DK_NZ_HIST before it */
    int32_t nz_pos;
    uint8_t pots[DK_NUM + 1][DK_MAX_PARAMS];
};
typedef struct drums drums_t;

void drums_init(drums_t *d);
void drums_trigger(drums_t *d, int voice, float vel);
void drums_render(drums_t *d, float *dry, float *rev, float *dly, int n);
void drums_render_st(drums_t *d, float *dry_l, float *dry_r, float *rev, float *dly, int n);
void drums_pan_settle(drums_t *d);
int drums_nparams(int voice);
const x0x_param_t *drums_param(int voice, int i);
void drums_set(drums_t *d, int voice, int i, int value);
int drums_get(const drums_t *d, int voice, int i);
int drums_active(const drums_t *d);
