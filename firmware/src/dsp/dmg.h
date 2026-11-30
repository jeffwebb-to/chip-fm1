/* SPDX-License-Identifier: GPL-3.0-only */
/* CHiP-FM1's DMG: an 11-voice chiptune drum kit built the way a Game Boy's APU
 * would play drums if it had to -- duty-cycle pulse oscillators (not plain
 * square/triangle) on a pitch-drop envelope for kick/tom/zap, and a real
 * 15-bit/7-bit linear-feedback-shift-register noise generator (not white
 * noise) for snare/hat/rim/clap, clocked slower than the sample rate so it
 * steps and aliases the way the real hardware's noise channel does.
 *
 * Two voices lean further into the chip side on purpose: BLEEP is two
 * slightly detuned pulses beating against each other (the GB has no third
 * oscillator for a kit, so this stands in for its wave channel's bell/clang
 * character), and ARPCHIRP is a tiny 3-note rising arpeggio fired as one
 * drum hit -- the classic coin/powerup chip-chirp, not a melodic feature but
 * unmistakably an arpeggiator technique borrowed into a percussion voice.
 * The kit also carries a PWM LFO (DK_KIT's PwmRate/PwmDepth) that slowly
 * sweeps every pulse voice's duty cycle in sync, for the wobble real PWM
 * basslines use, here applied kit-wide to percussion instead.
 *
 * Shares drum909_dsp.h's envelope / biquad / shape helpers (ported from 9W9,
 * GPL-3.0) -- generic DSP, not 909-specific. The pulse oscillator and LFSR
 * noise below are DMG-specific and live only here.
 *
 * Mono, 44.1 kHz, float, no libm, no allocation. Same calling convention as
 * the engine it replaces (drum808.h): init / trigger / render(_st) /
 * pan_settle / the param accessors / active. */
#pragma once
#include <stdint.h>
#include "x0x_param.h"
#include "drum909_dsp.h"

enum {
    GK_KICK, GK_SNARE, GK_CLHAT, GK_OPHAT, GK_TOMLO, GK_TOMHI,
    GK_RIM, GK_CLAP, GK_BLEEP, GK_ZAP, GK_ARPCHIRP, GK_NUM, GK_KIT = GK_NUM
};

#define GK_MAX_PARAMS 11       /* most params any voice (or the kit) has */

/* KICK / TOM LO / TOM HI / ZAP: a duty-cycle pulse on a pitch-drop envelope.
 * Kick alone also gets a short noise click (the beater). */
typedef struct {
    float tune, decay, pdepth, ptime, duty, click, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    uint32_t ph;
    d9_env_t pitch, amp, click_env;
    float crush_st[2];
    int32_t impulse, mute;
    uint8_t has_click;
} gk_drop_t;

typedef struct {
    float tune, tone, snappy, decay, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    uint32_t ph;
    uint32_t nph;           /* noise clock phase (LFSR step rate) */
    uint16_t lfsr;
    float held;
    d9_env_t pitch, amp, noise_env;
    d9_biquad_t noise_bp;
    float crush_st[2];
    int32_t mute;
} gk_snare_t;

/* CL-HAT / OP-HAT: the LFSR noise channel, short mode (7-bit, metallic/
 * periodic) on CL-HAT and long mode (15-bit, fuller) on OP-HAT -- the GB's
 * own two noise-channel modes. Open and closed choke each other, same as a
 * real 808/909's one-pair-of-cymbals wiring. */
typedef struct {
    float decay, tone, level;
    uint32_t nph;
    uint16_t lfsr;
    uint8_t short_mode;
    float held;
    d9_biquad_t hp1, hp2;
    d9_env_t amp;
    int32_t mute;
} gk_hat_t;

typedef struct {
    float tune, decay, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    d9_biquad_t bp;
    uint16_t lfsr;           /* ticked directly each impulse sample, not sample-and-held */
    d9_env_t amp;
    float crush_st[2];
    int32_t impulse, mute;
} gk_rim_t;

/* CLAP: three staggered LFSR-noise bursts through a bandpass, then a tail. */
typedef struct {
    float tune, spread, decay, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    d9_biquad_t bp;
    uint32_t nph;
    uint16_t lfsr;
    float held;
    d9_env_t burst, tail;
    float crush_st[2];
    float next_pulse, vgain;
    int32_t pulse_index, mute;
} gk_clap_t;

/* BLEEP: two duty-cycle pulses a few cents apart, beating -- a GB-flavoured
 * bell/clang standing in for a third oscillator the kit doesn't have. */
typedef struct {
    float tune, detune, decay, level, drive;
    int32_t dist_type;
    d9_shape_t shape;
    uint32_t ph[2];
    d9_env_t amp;
    float crush_st[2];
    int32_t mute;
} gk_bleep_t;

/* ARPCHIRP: three square blips stepping up by `step` semitones, fired as one
 * hit -- an arpeggio played fast enough to read as a single percussive
 * "chirp" (the classic coin/powerup sound), not a sustained melodic arp. */
typedef struct {
    float tune, step_st, decay, level;
    float freq[3];           /* the three notes' Hz, computed once at trigger */
    uint32_t ph;
    d9_env_t amp;
    int32_t note_ctr, hold, mute;
} gk_arpchirp_t;

struct dmg {
    gk_drop_t kick, tomlo, tomhi, zap;
    gk_snare_t snare;
    gk_hat_t clhat, ophat;
    gk_rim_t rim;
    gk_clap_t clap;
    gk_bleep_t bleep;
    gk_arpchirp_t arpchirp;
    float send_rev[GK_NUM], send_dly[GK_NUM];
    float pan_l[GK_NUM], pan_r[GK_NUM];     /* each voice's pan (x0x_pan_gains) */
    float pan_lc[GK_NUM], pan_rc[GK_NUM];   /* where each voice's pan gains are now, gliding to pan_l/r */
    float pan_dl[GK_NUM], pan_dr[GK_NUM];   /* this block's glide per sample */
    float accent, vel_depth;                /* kit */
    float pwm_rate, pwm_depth;               /* kit-wide PWM LFO: turns/sample, duty swing 0..0.45 */
    float pwm_phase, pwm_now;                /* advanced once per render() block */
    uint32_t click_rng;                      /* white noise, kick's beater click only (not LFSR) */
    uint8_t pots[GK_NUM + 1][GK_MAX_PARAMS];
};
typedef struct dmg dmg_t;

void dmg_init(dmg_t *d);
void dmg_trigger(dmg_t *d, int voice, float vel);
void dmg_render(dmg_t *d, float *dry, float *rev, float *dly, int n);
void dmg_render_st(dmg_t *d, float *dry_l, float *dry_r, float *rev, float *dly, int n);
void dmg_pan_settle(dmg_t *d);
int dmg_nparams(int voice);
const x0x_param_t *dmg_param(int voice, int i);
void dmg_set(dmg_t *d, int voice, int i, int value);
int dmg_get(const dmg_t *d, int voice, int i);
int dmg_active(const dmg_t *d);
