/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Jeff Webb */
/* CHiP-FM1's SID: a C64-flavoured monophonic acid/bass voice, in bass303's old
 * slot (303 A). Four SID-style waveforms (triangle, sawtooth, a duty-cycle
 * pulse, and the SID's own 15-bit LFSR noise -- not white noise), a resonant
 * lowpass with an envelope sweep (the acid "wow"), and two things real SID
 * tunes lean on hard because the chip only had three voices for a whole
 * track:
 *   - PWM: the pulse waveform's duty cycle is swept by its own LFO
 *     (PwmRate/PwmDepth) -- the classic SID pulse-width-modulated bass/lead.
 *   - An arpeggiator (ArpMode/ArpRate): while a note is held, the oscillator
 *     retriggers through a small interval table (octave bounce, a major or
 *     minor triad, a power-chord fifth) fast enough to read as a chord, the
 *     way a one-voice SID tune fakes harmony. It rides the same portamento
 *     the SLIDE pot already drives, so a slid arp glides between its notes
 *     too.
 *
 * Not a port of Open303 / the TB-303 (bass303.c, which this replaces, was);
 * no oversampling, no polyBLEP, no control-rate interpolation -- a stepped
 * filter sweep and a slightly aliased saw/pulse are correct for this chip,
 * not a compromise, so the whole engine runs at plain sample rate.
 *
 * Mono, 44.1 kHz, float, no libm, no allocation. Same calling convention as
 * the engine it replaces, minus bass303_set_lite (nothing here needs an
 * overload-guard mode: there is no oversampling to drop). */
#pragma once
#include <stdint.h>
#include "x0x_param.h"
#include "drum909_dsp.h"

#define SID_SR 44100.0f
#define SID_IDLE_HOLD 4410           /* 100 ms of near-silence before render idles */

enum {
    SID_CUTOFF, SID_RESO, SID_ENVMOD, SID_DECAY,          /* page 1: TONE */
    SID_ACCENT, SID_WAVE, SID_DRIVE, SID_SLIDE,           /* page 2: VOICE */
    SID_TUNE, SID_VOLUME, SID_DRVTYPE, SID_ACCDEC,        /* MORE */
    SID_PWMRATE, SID_PWMDEPTH, SID_ARPMODE, SID_ARPRATE,  /* MORE */
    SID_NPARAMS
};
enum { SID_WAVE_TRI, SID_WAVE_SAW, SID_WAVE_PULSE, SID_WAVE_NOISE };
enum { SID_ARP_OFF, SID_ARP_OCT, SID_ARP_MAJ, SID_ARP_MIN, SID_ARP_5TH, SID_ARP_N };

typedef struct sid {
    uint8_t pot[SID_NPARAMS];

    /* derived from the pots (sid_set) */
    float cutoff, reso, env_scaler;
    float decay_c, accdec_c;      /* the filter-envelope decay multiplier, normal / accented */
    float accent;
    int wave;
    int drv_type;
    float drv_amt;
    d9_shape_t shape;
    float tuning, amp_scaler, slew_c;
    float pwm_rate, pwm_depth;    /* turns/sample; duty swing 0..0.45 */
    int arp_mode;
    float arp_rate;               /* steps/sample (a step's own increment, 1 = one per sample) */

    /* voice */
    int gate, idle, started, quiet;
    float target_hz, root_hz, freq;   /* portamento target (with any arp offset), the plain held
                                        * note's own Hz, and the slewed, currently-sounding pitch */
    uint32_t ph;
    uint16_t lfsr;
    d9_env_t env_y;                /* filter-sweep decay envelope, 1 at trigger */
    d9_env_t amp_y;                /* a short declick envelope, not a full ADSR */
    d9_biquad_t filt;
    int ctrl_ctr;                 /* samples left before the filter's coefficients are recomputed
                                    * (every SID_CTRL samples: a stepped sweep is correct here, not
                                    * a compromise -- see sid.h's header comment) */
    float pwm_phase;
    float arp_phase;
    int arp_step;
    float crush_st[2];
} sid_t;

void sid_init(sid_t *s);
void sid_note_on(sid_t *s, int note, int accent, int slide);
void sid_note_off(sid_t *s);
void sid_render(sid_t *s, float *out, int n);
int sid_nparams(void);
const x0x_param_t *sid_param(int i);
void sid_set(sid_t *s, int i, int value);
int sid_get(const sid_t *s, int i);
