/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Jeff Webb */
/* CHiP-FM1's MOD: a short, bright, percussive synth pluck, in blip's old slot
 * (BREAK's original slot before that). Same 2-operator FM pluck as blip.h
 * (a carrier and a faster-decaying modulator makes the bright-to-pure "blip"
 * burst) and the same genuinely optional filter-cutoff LFO wobble -- that
 * design already earned its place, so it isn't being thrown out.
 *
 * What's new, and what makes this "MOD" rather than another blip: the
 * Amiga ProTracker arpeggio effect (command 0xy) -- while a note is held,
 * the pitch cycles root / +X semitones / +Y semitones, fast, the exact
 * trick trackers used to fake a chord from one sample channel. ArpX/ArpY
 * are semitone offsets (0 = off for that step), ArpSpeed how fast it cycles.
 *
 * Monophonic, always hard-retriggered. No sample buffers, no per-voice
 * envelope banks. Mono, 44.1 kHz, float, no libm beyond fastmath's, no
 * allocation. Same calling convention as the engine it replaces. */
#pragma once
#include <stdint.h>
#include "x0x_param.h"
#include "drum909_dsp.h"

#define MOD_SR 44100.0f

enum {
    MOD_TUNE, MOD_DECAY, MOD_BRIGHT, MOD_GLIDE,
    MOD_LRATE, MOD_LDEPTH, MOD_CUTOFF,
    MOD_ARPX, MOD_ARPY, MOD_ARPSPEED, MOD_NPARAMS
};

typedef struct mod {
    uint8_t pot[MOD_NPARAMS];

    /* derived from the pots */
    float tuning;
    float decay_c, mdecay_c;         /* carrier / modulator envelope coefficients (mdecay_c is
                                       * always the faster of the two - the "blip" burst) */
    float fm_depth;                  /* modulator's peak index, 0..~8 (MOD_BRIGHT) */
    float glide_c;                   /* portamento coefficient (MOD_GLIDE) */
    float lfo_rate;                  /* turns per sample (MOD_LRATE) */
    float lfo_depth_oct;             /* cutoff LFO swing, +/- octaves (MOD_LDEPTH) */
    float base_cutoff;               /* filter cutoff before the LFO, Hz (MOD_CUTOFF) */
    int arp_x, arp_y;                 /* semitone offsets, 0..24 (0 = off for that step) */
    float arp_rate;                   /* steps/sample */

    /* voice */
    int gate, idle, started, quiet;
    float target_hz, root_hz, freq;  /* portamento target (with any arp offset), the plain
                                       * held note's own Hz, and the slewed, sounding pitch */
    float phase, phase_m;            /* carrier / modulator phase, turns, 0..1 */
    float env_y, menv_y;              /* carrier amplitude / modulator depth envelopes, 1 at trigger */
    float lfo_phase;                  /* filter LFO phase, turns, 0..1 - advanced once per render() block */
    float filt_z;                     /* one-pole lowpass state (also the output smoothing) */
    float arp_phase;
    int arp_step;                     /* 0 root, 1 +ArpX, 2 +ArpY */
} mod_t;

void mod_init(mod_t *b);
void mod_note_on(mod_t *b, int note, int accent, int slide);
void mod_note_off(mod_t *b);
void mod_render(mod_t *b, float *out, int n);
int mod_nparams(void);
const x0x_param_t *mod_param(int i);
void mod_set(mod_t *b, int i, int value);
int mod_get(const mod_t *b, int i);
