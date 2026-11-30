/* SPDX-License-Identifier: GPL-3.0-only */
/* CHiP-FM1's DMG engine. See dmg.h for the voices and the approach. */
#include "dmg.h"

#define GK_PH_QUARTER 0x40000000u   /* every hit starts the oscillator a quarter-turn in */

/* duty-cycle pulse: ph as a signed turn (as d9_tri reads it), compared against duty 0..1 */
static inline float gk_pulse(uint32_t ph, float duty)
{
    const float t = (float)(int32_t)ph * (1.0f / 4294967296.0f) + 0.5f;
    return t < duty ? 1.0f : -1.0f;
}

/* the GB APU's noise channel: a 15-bit LFSR, or a 7-bit one in "short" mode (tap at bit 6
 * as well as the usual bit 14) -- a periodic, metallic noise, not white. */
static inline float gk_lfsr_tick(uint16_t *reg, int short_mode)
{
    uint16_t r = *reg;
    uint16_t bit = (uint16_t)((r ^ (r >> 1)) & 1u);
    r = (uint16_t)(r >> 1);
    r = (uint16_t)(r | (uint16_t)(bit << 14));
    if (short_mode) {
        r = (uint16_t)(r & (uint16_t)~(1u << 6));
        r = (uint16_t)(r | (uint16_t)(bit << 6));
    }
    *reg = r == 0 ? 1u : r;    /* never let it lock at all-zero */
    return (r & 1u) ? -1.0f : 1.0f;
}

/* the LFSR clocked slower than the sample rate (sample-and-hold): real GB noise steps, it
 * doesn't smoothly alias. nph/inc are a phase accumulator exactly like an oscillator's. */
static inline float gk_noise_tick(uint32_t *nph, uint32_t inc, uint16_t *lfsr, float *held, int short_mode)
{
    const uint32_t old = *nph;
    *nph = old + inc;
    if (*nph < old)
        *held = gk_lfsr_tick(lfsr, short_mode);
    return *held;
}

/* ===================================================================== */
/* Parameters                                                             */
/* ===================================================================== */
enum { CV_LIN, CV_SW };
enum {
    F_TUNE, F_DECAY, F_PDEPTH, F_DUTY, F_CLICK, F_LEVEL, F_DRIVE, F_DIST, F_REV, F_DLY, F_PAN,
    F_TONE, F_SNAPPY, F_SPREAD, F_DETUNE, F_STEP, F_ACCENT, F_VEL, F_PWMRATE, F_PWMDEPTH
};

typedef struct {
    x0x_param_t ui;
    uint8_t field, curve;
    float lo, hi;
} gk_pspec_t;

static const char *const gk_dist_names[7] = { "Diode", "Clip", "SAT", "BFZ", "PDIST", "Fold", "Crush" };

#define LIN(nm, f, d, lo, hi) { { nm, 127, d, 0 }, f, CV_LIN, lo, hi }
#define DRIVE(d)  LIN("Drive", F_DRIVE, d, 0.05f, 6.0f)
#define DIST      { { "Dist", 6, 0, gk_dist_names }, F_DIST, CV_SW, 0.0f, 0.0f }
#define SENDS     LIN("Rev", F_REV, 0, 0.0f, 1.0f), LIN("Dly", F_DLY, 0, 0.0f, 1.0f)
#define LEVELP(d) LIN("Level", F_LEVEL, d, 0.0f, 1.3f)
#define PANP      { { "Pan", 127, 64, 0 }, F_PAN, CV_SW, 0.0f, 0.0f }
#define DUTYP(d)  LIN("Duty", F_DUTY, d, 0.08f, 0.92f)

static const gk_pspec_t gk_kick_p[] = {
    LIN("Tune", F_TUNE, 40, 40.0f, 95.0f), LIN("Decay", F_DECAY, 68, 110.0f, 850.0f),
    LIN("Pitch", F_PDEPTH, 75, 0.0f, 1.0f), DUTYP(35), LIN("Click", F_CLICK, 42, 0.0f, 1.0f),
    LEVELP(100), DRIVE(45), DIST, SENDS, PANP,
};
static const gk_pspec_t gk_snare_p[] = {
    LIN("Tune", F_TUNE, 60, 120.0f, 280.0f), LIN("Tone", F_TONE, 64, 900.0f, 4200.0f),
    LIN("Snappy", F_SNAPPY, 95, 0.0f, 1.4f), LIN("Decay", F_DECAY, 52, 70.0f, 380.0f),
    LEVELP(100), DRIVE(45), DIST, SENDS, PANP,
};
static const gk_pspec_t gk_clhat_p[] = {
    LIN("Decay", F_DECAY, 30, 18.0f, 150.0f), LIN("Tone", F_TONE, 72, 2200.0f, 9500.0f),
    LEVELP(88), SENDS, PANP,
};
static const gk_pspec_t gk_ophat_p[] = {
    LIN("Decay", F_DECAY, 75, 90.0f, 650.0f), LIN("Tone", F_TONE, 58, 1600.0f, 7800.0f),
    LEVELP(85), SENDS, PANP,
};
static const gk_pspec_t gk_tomlo_p[] = {
    LIN("Tune", F_TUNE, 55, 50.0f, 150.0f), LIN("Decay", F_DECAY, 58, 110.0f, 480.0f),
    LIN("Pitch", F_PDEPTH, 50, 0.0f, 1.0f), DUTYP(50), LEVELP(95), DRIVE(45), DIST, SENDS, PANP,
};
static const gk_pspec_t gk_tomhi_p[] = {
    LIN("Tune", F_TUNE, 60, 90.0f, 260.0f), LIN("Decay", F_DECAY, 52, 95.0f, 420.0f),
    LIN("Pitch", F_PDEPTH, 50, 0.0f, 1.0f), DUTYP(50), LEVELP(95), DRIVE(45), DIST, SENDS, PANP,
};
static const gk_pspec_t gk_rim_p[] = {
    LIN("Tune", F_TUNE, 60, 800.0f, 3200.0f), LIN("Decay", F_DECAY, 22, 15.0f, 130.0f),
    LEVELP(100), DRIVE(45), DIST, SENDS, PANP,
};
static const gk_pspec_t gk_clap_p[] = {
    LIN("Tune", F_TUNE, 55, 800.0f, 2600.0f), LIN("Spread", F_SPREAD, 35, 6.0f, 40.0f),
    LIN("Decay", F_DECAY, 58, 110.0f, 580.0f), LEVELP(100), DRIVE(45), DIST, SENDS, PANP,
};
static const gk_pspec_t gk_bleep_p[] = {
    LIN("Tune", F_TUNE, 60, 300.0f, 1600.0f), LIN("Detune", F_DETUNE, 40, 0.0f, 0.08f),
    LIN("Decay", F_DECAY, 42, 50.0f, 420.0f), LEVELP(90), DRIVE(30), DIST, SENDS, PANP,
};
static const gk_pspec_t gk_zap_p[] = {
    LIN("Tune", F_TUNE, 50, 150.0f, 950.0f), LIN("Decay", F_DECAY, 38, 55.0f, 380.0f),
    LIN("Pitch", F_PDEPTH, 118, 0.0f, 1.0f), DUTYP(50), LEVELP(90), DRIVE(45), DIST, SENDS, PANP,
};
static const gk_pspec_t gk_arpchirp_p[] = {
    LIN("Tune", F_TUNE, 64, 300.0f, 1400.0f), LIN("Step", F_STEP, 52, 1.0f, 12.0f),
    LIN("Decay", F_DECAY, 50, 60.0f, 260.0f), LEVELP(92), SENDS, PANP,
};
static const gk_pspec_t gk_kit_p[] = {
    LIN("Accent", F_ACCENT, 42, 1.0f, 4.0f), LIN("Veloc", F_VEL, 127, 0.0f, 1.0f),
    LIN("PwmRate", F_PWMRATE, 25, 0.1f, 6.0f), LIN("PwmDepth", F_PWMDEPTH, 0, 0.0f, 0.42f),
};

#define NP(a) ((int)(sizeof(a) / sizeof(a[0])))
static const gk_pspec_t *const gk_specs[GK_NUM + 1] = {
    gk_kick_p, gk_snare_p, gk_clhat_p, gk_ophat_p, gk_tomlo_p, gk_tomhi_p,
    gk_rim_p, gk_clap_p, gk_bleep_p, gk_zap_p, gk_arpchirp_p, gk_kit_p,
};
#define FITS(a) _Static_assert(NP(a) <= GK_MAX_PARAMS, #a " has more params than GK_MAX_PARAMS")
FITS(gk_kick_p); FITS(gk_snare_p); FITS(gk_clhat_p); FITS(gk_ophat_p); FITS(gk_tomlo_p); FITS(gk_tomhi_p);
FITS(gk_rim_p); FITS(gk_clap_p); FITS(gk_bleep_p); FITS(gk_zap_p); FITS(gk_arpchirp_p); FITS(gk_kit_p);
static const uint8_t gk_nspec[GK_NUM + 1] = {
    NP(gk_kick_p), NP(gk_snare_p), NP(gk_clhat_p), NP(gk_ophat_p), NP(gk_tomlo_p), NP(gk_tomhi_p),
    NP(gk_rim_p), NP(gk_clap_p), NP(gk_bleep_p), NP(gk_zap_p), NP(gk_arpchirp_p), NP(gk_kit_p),
};

int dmg_nparams(int voice) { return voice >= 0 && voice <= GK_KIT ? gk_nspec[voice] : 0; }

const x0x_param_t *dmg_param(int voice, int i)
{
    if (voice < 0 || voice > GK_KIT || i < 0 || i >= gk_nspec[voice])
        return 0;
    return &gk_specs[voice][i].ui;
}

int dmg_get(const dmg_t *d, int voice, int i)
{
    if (voice < 0 || voice > GK_KIT || i < 0 || i >= gk_nspec[voice])
        return 0;
    return d->pots[voice][i];
}

static float gk_pot_value(const gk_pspec_t *s, int pot)
{
    if (s->curve == CV_SW)
        return (float)pot;
    const float t = (float)pot / 127.0f;
    return s->lo + (s->hi - s->lo) * t;
}

/* ===================================================================== */
/* Apply one parameter                                                    */
/* ===================================================================== */
static void gk_apply(dmg_t *d, int voice, int field, float v)
{
    if (field == F_PAN) {
        if (voice < GK_NUM)
            x0x_pan_gains((int)v, &d->pan_l[voice], &d->pan_r[voice]);
        return;
    }
    if (field == F_REV || field == F_DLY) {
        float *a = field == F_DLY ? d->send_dly : d->send_rev;
        a[voice] = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        return;
    }
    if (voice == GK_KIT) {
        switch (field) {
        case F_ACCENT: d->accent = v; break;
        case F_VEL: d->vel_depth = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); break;
        case F_PWMRATE: d->pwm_rate = v / D9_SR; break;
        case F_PWMDEPTH: d->pwm_depth = v; break;
        default: break;
        }
        return;
    }
    switch (voice) {
    case GK_KICK: case GK_TOMLO: case GK_TOMHI: case GK_ZAP: {
        gk_drop_t *b = voice == GK_KICK ? &d->kick : voice == GK_TOMLO ? &d->tomlo
                     : voice == GK_TOMHI ? &d->tomhi : &d->zap;
        switch (field) {
        case F_TUNE: b->tune = v; break;
        case F_DECAY: b->decay = v; break;
        case F_PDEPTH: b->pdepth = v; break;
        case F_DUTY: b->duty = v; break;
        case F_CLICK: b->click = v; break;
        case F_LEVEL: b->level = v; break;
        case F_DRIVE: b->drive = v; break;
        case F_DIST: b->dist_type = (int32_t)v; break;
        default: break;
        }
        d9_shape_prep(&b->shape, b->drive, b->dist_type);
        break;
    }
    case GK_SNARE: {
        gk_snare_t *s = &d->snare;
        switch (field) {
        case F_TUNE: s->tune = v; break;
        case F_TONE: s->tone = v; break;
        case F_SNAPPY: s->snappy = v; break;
        case F_DECAY: s->decay = v; break;
        case F_LEVEL: s->level = v; break;
        case F_DRIVE: s->drive = v; break;
        case F_DIST: s->dist_type = (int32_t)v; break;
        default: break;
        }
        d9_shape_prep(&s->shape, s->drive, s->dist_type);
        break;
    }
    case GK_CLHAT: case GK_OPHAT: {
        gk_hat_t *h = voice == GK_CLHAT ? &d->clhat : &d->ophat;
        switch (field) {
        case F_DECAY: h->decay = v; break;
        case F_TONE: h->tone = v; break;
        case F_LEVEL: h->level = v; break;
        default: break;
        }
        break;
    }
    case GK_RIM: {
        gk_rim_t *r = &d->rim;
        switch (field) {
        case F_TUNE: r->tune = v; break;
        case F_DECAY: r->decay = v; break;
        case F_LEVEL: r->level = v; break;
        case F_DRIVE: r->drive = v; break;
        case F_DIST: r->dist_type = (int32_t)v; break;
        default: break;
        }
        d9_shape_prep(&r->shape, r->drive, r->dist_type);
        break;
    }
    case GK_CLAP: {
        gk_clap_t *c = &d->clap;
        switch (field) {
        case F_TUNE: c->tune = v; break;
        case F_SPREAD: c->spread = v; break;
        case F_DECAY: c->decay = v; break;
        case F_LEVEL: c->level = v; break;
        case F_DRIVE: c->drive = v; break;
        case F_DIST: c->dist_type = (int32_t)v; break;
        default: break;
        }
        d9_shape_prep(&c->shape, c->drive, c->dist_type);
        break;
    }
    case GK_BLEEP: {
        gk_bleep_t *m = &d->bleep;
        switch (field) {
        case F_TUNE: m->tune = v; break;
        case F_DETUNE: m->detune = v; break;
        case F_DECAY: m->decay = v; break;
        case F_LEVEL: m->level = v; break;
        case F_DRIVE: m->drive = v; break;
        case F_DIST: m->dist_type = (int32_t)v; break;
        default: break;
        }
        d9_shape_prep(&m->shape, m->drive, m->dist_type);
        break;
    }
    case GK_ARPCHIRP: {
        gk_arpchirp_t *a = &d->arpchirp;
        switch (field) {
        case F_TUNE: a->tune = v; break;
        case F_STEP: a->step_st = v; break;
        case F_DECAY: a->decay = v; break;
        case F_LEVEL: a->level = v; break;
        default: break;
        }
        break;
    }
    default: break;
    }
}

void dmg_set(dmg_t *d, int voice, int i, int value)
{
    if (voice < 0 || voice > GK_KIT || i < 0 || i >= gk_nspec[voice])
        return;
    const gk_pspec_t *s = &gk_specs[voice][i];
    if (value < 0) value = 0;
    if (value > s->ui.max) value = s->ui.max;
    d->pots[voice][i] = (uint8_t)value;
    gk_apply(d, voice, s->field, gk_pot_value(s, value));
}

/* ===================================================================== */
/* Init                                                                   */
/* ===================================================================== */
void dmg_init(dmg_t *d)
{
    uint8_t *p = (uint8_t *)d;
    for (unsigned i = 0; i < sizeof(*d); ++i)
        p[i] = 0;
    for (int v = 0; v < GK_NUM; ++v)
        d->pan_l[v] = d->pan_r[v] = d->pan_lc[v] = d->pan_rc[v] = 1.0f;   /* centre */
    d->click_rng = 0xC0FFEEu;
    d->snare.lfsr = 0xACE1u;
    d->clhat.lfsr = 0xBEEFu;
    d->clhat.short_mode = 1;
    d->ophat.lfsr = 0xFEEDu;
    d->ophat.short_mode = 0;
    d->rim.lfsr = 0x1234u;
    d->clap.lfsr = 0x5678u;
    d->kick.has_click = 1;
}

/* ===================================================================== */
/* Trigger                                                                */
/* ===================================================================== */
static void gk_drop_trigger(gk_drop_t *v, float vgain, float ptime_ms)
{
    v->ph = GK_PH_QUARTER;
    const float f0 = v->tune * (1.0f + v->pdepth * 8.0f);
    d9_env_set(&v->pitch, f0);
    d9_env_exp(&v->pitch, v->tune, ptime_ms * D9_MS);
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, v->decay * D9_MS);
    v->mute = d9_ceil((v->decay + 20.0f) * D9_MS);
    if (v->has_click) {
        d9_env_set(&v->click_env, 1.0f);
        d9_env_exp(&v->click_env, 0.00001f, 6.0f * D9_MS);
        v->impulse = 1;
    }
}

static void gk_snare_trigger(gk_snare_t *v, float vgain)
{
    v->ph = GK_PH_QUARTER;
    d9_env_set(&v->pitch, v->tune * 2.1f);
    d9_env_exp(&v->pitch, v->tune, 32.0f * D9_MS);
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, (v->decay * 0.45f) * D9_MS);
    d9_env_set(&v->noise_env, vgain);
    d9_env_exp(&v->noise_env, 0.00001f, v->decay * D9_MS);
    d9_biquad_set(&v->noise_bp, D9_BP, v->tone, 1.3f);
    v->mute = d9_ceil((v->decay + 20.0f) * D9_MS);
}

static void gk_hat_trigger(gk_hat_t *v, gk_hat_t *other, float vgain)
{
    if (other) {
        d9_env_exp(&other->amp, 0.00001f, 3.0f * D9_MS);
        other->mute = d9_ceil(6.0f * D9_MS);
    }
    d9_biquad_set(&v->hp1, D9_HP, v->tone, 0.7071f);
    d9_biquad_set(&v->hp2, D9_HP, v->tone * 1.4f, 0.7071f);
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, v->decay * D9_MS);
    v->mute = d9_ceil((v->decay + 20.0f) * D9_MS);
}

static void gk_rim_trigger(gk_rim_t *v, float vgain)
{
    d9_biquad_set(&v->bp, D9_BP, v->tune, 10.0f);
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, v->decay * D9_MS);
    v->impulse = 2;
    v->mute = d9_ceil((v->decay + 10.0f) * D9_MS);
}

static void gk_clap_trigger(gk_clap_t *v, float vgain)
{
    static const float amp3[3] = { 1.0f, 1.2f, 1.4f };
    (void)amp3;
    d9_biquad_set(&v->bp, D9_BP, v->tune, 7.0f);
    v->pulse_index = 0;
    v->next_pulse = 0.0f;
    v->vgain = vgain;
    d9_env_set(&v->burst, 0.0f);
    d9_env_set(&v->tail, 0.0f);
    v->mute = d9_ceil((v->decay + v->spread * 3.0f + 40.0f) * D9_MS);
}

static void gk_bleep_trigger(gk_bleep_t *v, float vgain)
{
    v->ph[0] = v->ph[1] = GK_PH_QUARTER;
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, v->decay * D9_MS);
    v->mute = d9_ceil((v->decay + 15.0f) * D9_MS);
}

static void gk_arpchirp_trigger(gk_arpchirp_t *v, float vgain)
{
    v->ph = GK_PH_QUARTER;
    v->note_ctr = 0;
    v->hold = d9_ceil((v->decay * D9_MS) / 3.0f);
    v->freq[0] = v->tune;
    v->freq[1] = v->tune * fm_exp2f(v->step_st * (1.0f / 12.0f));
    v->freq[2] = v->tune * fm_exp2f(v->step_st * (2.0f / 12.0f));
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, v->decay * D9_MS);
    v->mute = d9_ceil((v->decay + 15.0f) * D9_MS);
}

void dmg_trigger(dmg_t *d, int voice, float vel)
{
    if (voice < 0 || voice >= GK_NUM)
        return;
    if (!(vel >= 0.0f)) vel = 0.0f;
    if (vel > 1.0f) vel = 1.0f;
    const float vgain = d->accent * (1.0f - d->vel_depth * (1.0f - vel));

    switch (voice) {
    case GK_KICK: gk_drop_trigger(&d->kick, vgain, 50.0f); break;
    case GK_TOMLO: gk_drop_trigger(&d->tomlo, vgain, 65.0f); break;
    case GK_TOMHI: gk_drop_trigger(&d->tomhi, vgain, 50.0f); break;
    case GK_ZAP: gk_drop_trigger(&d->zap, vgain, 130.0f); break;
    case GK_SNARE: gk_snare_trigger(&d->snare, vgain); break;
    case GK_CLHAT: gk_hat_trigger(&d->clhat, &d->ophat, vgain); break;
    case GK_OPHAT: gk_hat_trigger(&d->ophat, &d->clhat, vgain); break;
    case GK_RIM: gk_rim_trigger(&d->rim, vgain); break;
    case GK_CLAP: gk_clap_trigger(&d->clap, vgain); break;
    case GK_BLEEP: gk_bleep_trigger(&d->bleep, vgain); break;
    case GK_ARPCHIRP: gk_arpchirp_trigger(&d->arpchirp, vgain); break;
    default: break;
    }
}

/* ===================================================================== */
/* Rendering                                                              */
/* ===================================================================== */
typedef struct {
    float *dry, *rev, *dly;
    float srev, sdly;
    float *dry_r, pl, pr;
    float dpl, dpr;
} gk_bus_t;

static inline void gk_emit(const gk_bus_t *b, int i, float y)
{
    if (b->dry_r) {
        b->dry[i] += y * (b->pl + b->dpl * (float)i);
        b->dry_r[i] += y * (b->pr + b->dpr * (float)i);
    } else
        b->dry[i] += y;
    if (b->rev) b->rev[i] += y * b->srev;
    if (b->dly) b->dly[i] += y * b->sdly;
}

static void gk_render_drop(gk_drop_t *v, uint32_t *click_rng, float pwm_now, const gk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->pitch);
    d9_env_anchor(&v->amp);
    d9_env_anchor(&v->click_env);
    const float duty = v->duty + pwm_now < 0.06f ? 0.06f : (v->duty + pwm_now > 0.94f ? 0.94f : v->duty + pwm_now);
    for (int i = 0; i < m; ++i) {
        const float f = d9_env_tick(&v->pitch);
        const float amp = d9_env_tick(&v->amp);
        v->ph += d9_inc(f);
        float o = gk_pulse(v->ph, duty);
        float y = d9_shape(&v->shape, o, v->crush_st) * amp;
        if (v->has_click && (v->impulse > 0 || v->click_env.left)) {
            float click = 0.0f;
            if (v->impulse > 0) { click = 1.0f; v->impulse--; }
            click += d9_noise(click_rng);
            click *= d9_env_tick(&v->click_env) * v->click;
            y += click;
        }
        gk_emit(bus, i, y * v->level);
    }
}

static void gk_render_snare(gk_snare_t *v, const gk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->pitch);
    d9_env_anchor(&v->amp);
    d9_env_anchor(&v->noise_env);
    const uint32_t ninc = d9_inc(16000.0f);
    for (int i = 0; i < m; ++i) {
        const float f = d9_env_tick(&v->pitch);
        const float amp = d9_env_tick(&v->amp);
        v->ph += d9_inc(f);
        float body = gk_pulse(v->ph, 0.5f) * amp;
        float ne = d9_env_tick(&v->noise_env);
        float nz = gk_noise_tick(&v->nph, ninc, &v->lfsr, &v->held, 0);
        float noiz = d9_biquad_tick(&v->noise_bp, nz) * ne * v->snappy;
        float y = d9_shape(&v->shape, body + noiz, v->crush_st);
        gk_emit(bus, i, y * v->level);
    }
}

static void gk_render_hat(gk_hat_t *v, const gk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->amp);
    const uint32_t ninc = d9_inc(v->short_mode ? 20000.0f : 9500.0f);
    for (int i = 0; i < m; ++i) {
        float amp = d9_env_tick(&v->amp);
        float nz = gk_noise_tick(&v->nph, ninc, &v->lfsr, &v->held, v->short_mode);
        float y = d9_biquad_tick(&v->hp2, d9_biquad_tick(&v->hp1, nz)) * amp;
        gk_emit(bus, i, y * v->level);
    }
}

static void gk_render_rim(gk_rim_t *v, const gk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->amp);
    for (int i = 0; i < m; ++i) {
        /* the impulse is only 1-2 samples: tick the LFSR directly, not through the
         * slow-clocked accumulator (gk_noise_tick), which wouldn't wrap in time */
        float exc = 0.0f;
        if (v->impulse > 0) { exc = gk_lfsr_tick(&v->lfsr, 1); v->impulse--; }
        float amp = d9_env_tick(&v->amp);
        float y = d9_shape(&v->shape, d9_biquad_tick(&v->bp, exc) * 40.0f * amp, v->crush_st);
        gk_emit(bus, i, y * v->level);
    }
}

static void gk_render_clap(gk_clap_t *v, const gk_bus_t *bus, int n)
{
    static const float amp3[3] = { 1.0f, 1.2f, 1.4f };
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->burst);
    d9_env_anchor(&v->tail);
    const uint32_t ninc = d9_inc(15000.0f);
    for (int i = 0; i < m; ++i) {
        if (v->pulse_index < 3 && v->next_pulse <= 0.0f) {
            d9_env_set(&v->burst, amp3[v->pulse_index] * v->vgain);
            d9_env_exp(&v->burst, 0.00001f, 14.0f * D9_MS);
            if (v->pulse_index == 2) {
                d9_env_set(&v->tail, 1.1f * v->vgain);
                d9_env_exp(&v->tail, 0.00001f, v->decay * D9_MS);
            }
            v->pulse_index++;
            v->next_pulse = v->spread * D9_MS;
        }
        v->next_pulse -= 1.0f;
        float e = d9_env_tick(&v->burst) + d9_env_tick(&v->tail);
        float nz = gk_noise_tick(&v->nph, ninc, &v->lfsr, &v->held, 0);
        float y = d9_shape(&v->shape, d9_biquad_tick(&v->bp, nz) * e, v->crush_st);
        gk_emit(bus, i, y * v->level);
    }
}

static void gk_render_bleep(gk_bleep_t *v, float pwm_now, const gk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->amp);
    const uint32_t inc0 = d9_inc(v->tune);
    const uint32_t inc1 = d9_inc(v->tune * (1.0f + v->detune));
    const float duty = 0.5f + pwm_now < 0.1f ? 0.1f : (0.5f + pwm_now > 0.9f ? 0.9f : 0.5f + pwm_now);
    for (int i = 0; i < m; ++i) {
        float amp = d9_env_tick(&v->amp);
        v->ph[0] += inc0; v->ph[1] += inc1;
        float o = (gk_pulse(v->ph[0], duty) + gk_pulse(v->ph[1], duty)) * 0.5f;
        float y = d9_shape(&v->shape, o, v->crush_st) * amp;
        gk_emit(bus, i, y * v->level);
    }
}

static void gk_render_arpchirp(gk_arpchirp_t *v, const gk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->amp);
    for (int i = 0; i < m; ++i) {
        if (v->hold <= 0 && v->note_ctr < 2) {
            v->note_ctr++;
            v->hold = d9_ceil((v->decay * D9_MS) / 3.0f);
        }
        v->hold--;
        float amp = d9_env_tick(&v->amp);
        v->ph += d9_inc(v->freq[v->note_ctr]);
        float o = gk_pulse(v->ph, 0.5f);
        gk_emit(bus, i, o * amp * v->level);
    }
}

static float *gk_dry_r;
static float gk_pl0[GK_NUM], gk_pr0[GK_NUM];

static inline void gk_bus(gk_bus_t *b, dmg_t *d, int voice, float *dry, float *rev, float *dly)
{
    b->dry = dry;
    b->dry_r = gk_dry_r;
    b->pl = gk_pl0[voice];
    b->pr = gk_pr0[voice];
    b->dpl = d->pan_dl[voice];
    b->dpr = d->pan_dr[voice];
    b->srev = d->send_rev[voice];
    b->sdly = d->send_dly[voice];
    b->rev = b->srev != 0.0f ? rev : 0;
    b->dly = b->sdly != 0.0f ? dly : 0;
}

static void gk_render(dmg_t *d, float *dry, float *rev, float *dly, int n)
{
    gk_bus_t bus;
    if (n > 256) n = 256;

    d->pwm_phase += d->pwm_rate * (float)n;
    d->pwm_phase -= fm_floorf(d->pwm_phase);
    d->pwm_now = fm_sinf(d->pwm_phase * (2.0f * FM_PI)) * d->pwm_depth;

    if (d->kick.mute > 0) { gk_bus(&bus, d, GK_KICK, dry, rev, dly); gk_render_drop(&d->kick, &d->click_rng, d->pwm_now, &bus, n); }
    if (d->snare.mute > 0) { gk_bus(&bus, d, GK_SNARE, dry, rev, dly); gk_render_snare(&d->snare, &bus, n); }
    if (d->clhat.mute > 0) { gk_bus(&bus, d, GK_CLHAT, dry, rev, dly); gk_render_hat(&d->clhat, &bus, n); }
    if (d->ophat.mute > 0) { gk_bus(&bus, d, GK_OPHAT, dry, rev, dly); gk_render_hat(&d->ophat, &bus, n); }
    if (d->tomlo.mute > 0) { gk_bus(&bus, d, GK_TOMLO, dry, rev, dly); gk_render_drop(&d->tomlo, &d->click_rng, d->pwm_now, &bus, n); }
    if (d->tomhi.mute > 0) { gk_bus(&bus, d, GK_TOMHI, dry, rev, dly); gk_render_drop(&d->tomhi, &d->click_rng, d->pwm_now, &bus, n); }
    if (d->rim.mute > 0) { gk_bus(&bus, d, GK_RIM, dry, rev, dly); gk_render_rim(&d->rim, &bus, n); }
    if (d->clap.mute > 0) { gk_bus(&bus, d, GK_CLAP, dry, rev, dly); gk_render_clap(&d->clap, &bus, n); }
    if (d->bleep.mute > 0) { gk_bus(&bus, d, GK_BLEEP, dry, rev, dly); gk_render_bleep(&d->bleep, d->pwm_now, &bus, n); }
    if (d->zap.mute > 0) { gk_bus(&bus, d, GK_ZAP, dry, rev, dly); gk_render_drop(&d->zap, &d->click_rng, d->pwm_now, &bus, n); }
    if (d->arpchirp.mute > 0) { gk_bus(&bus, d, GK_ARPCHIRP, dry, rev, dly); gk_render_arpchirp(&d->arpchirp, &bus, n); }
}

void dmg_render(dmg_t *d, float *dry, float *rev, float *dly, int n)
{
    gk_dry_r = 0;
    gk_render(d, dry, rev, dly, n);
}

void dmg_render_st(dmg_t *d, float *dry_l, float *dry_r, float *rev, float *dly, int n)
{
    gk_dry_r = dry_r;
    for (int v = 0; v < GK_NUM; ++v) {
        gk_pl0[v] = d->pan_lc[v];
        gk_pr0[v] = d->pan_rc[v];
        d->pan_dl[v] = x0x_glide_block(&d->pan_lc[v], d->pan_l[v], n > 256 ? 256 : n);
        d->pan_dr[v] = x0x_glide_block(&d->pan_rc[v], d->pan_r[v], n > 256 ? 256 : n);
    }
    gk_render(d, dry_l, rev, dly, n);
    gk_dry_r = 0;
}

void dmg_pan_settle(dmg_t *d)
{
    for (int v = 0; v < GK_NUM; ++v) {
        d->pan_lc[v] = d->pan_l[v];
        d->pan_rc[v] = d->pan_r[v];
    }
}

int dmg_active(const dmg_t *d)
{
    if (d->kick.mute > 0 || d->tomlo.mute > 0 || d->tomhi.mute > 0 || d->zap.mute > 0)
        return 1;
    if (d->snare.mute > 0 || d->clhat.mute > 0 || d->ophat.mute > 0)
        return 1;
    if (d->rim.mute > 0 || d->clap.mute > 0 || d->bleep.mute > 0 || d->arpchirp.mute > 0)
        return 1;
    return 0;
}
