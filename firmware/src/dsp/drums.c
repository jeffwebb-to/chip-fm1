/* SPDX-License-Identifier: GPL-3.0-only */
/* CHiP-FM1's DRUMS engine. See drums.h for the voices and the approach.
 *
 * The shared tanh / pot-curve tables (x0x_drum_tables.h, via drum909_dsp.h)
 * need exactly one defining translation unit; drum909.c used to be it, and
 * fxbus.c has always just declared them extern. This is that one TU now. */
#define X0X_DRUM_TABLES_DEFINE
#include "drums.h"

#define DK_PH_QUARTER 0x40000000u   /* every hit starts the oscillator a quarter-turn in */

/* ===================================================================== */
/* Parameters                                                             */
/* ===================================================================== */
enum { CV_LIN, CV_SW };
enum {
    F_TUNE, F_DECAY, F_PDEPTH, F_CLICK, F_LEVEL, F_DRIVE, F_DIST, F_REV, F_DLY, F_PAN,
    F_TONE, F_SNAPPY, F_SPREAD, F_CRUSH, F_ACCENT, F_VEL
};

typedef struct {
    x0x_param_t ui;
    uint8_t field, curve;
    float lo, hi;
} dk_pspec_t;

static const char *const dk_dist_names[7] = { "Diode", "Clip", "SAT", "BFZ", "PDIST", "Fold", "Crush" };

#define LIN(nm, f, d, lo, hi) { { nm, 127, d, 0 }, f, CV_LIN, lo, hi }
#define DRIVE(d)  LIN("Drive", F_DRIVE, d, 0.05f, 6.0f)
#define DIST      { { "Dist", 6, 0, dk_dist_names }, F_DIST, CV_SW, 0.0f, 0.0f }
#define SENDS     LIN("Rev", F_REV, 0, 0.0f, 1.0f), LIN("Dly", F_DLY, 0, 0.0f, 1.0f)
#define LEVELP(d) LIN("Level", F_LEVEL, d, 0.0f, 1.3f)
#define PANP      { { "Pan", 127, 64, 0 }, F_PAN, CV_SW, 0.0f, 0.0f }

static const dk_pspec_t dk_kick_p[] = {
    LIN("Tune", F_TUNE, 34, 40.0f, 90.0f), LIN("Decay", F_DECAY, 70, 120.0f, 900.0f),
    LIN("Pitch", F_PDEPTH, 70, 0.0f, 1.0f), LIN("Click", F_CLICK, 40, 0.0f, 1.0f),
    LEVELP(100), DRIVE(50), DIST, SENDS, PANP,
};
static const dk_pspec_t dk_snare_p[] = {
    LIN("Tune", F_TUNE, 60, 120.0f, 280.0f), LIN("Tone", F_TONE, 64, 800.0f, 4000.0f),
    LIN("Snappy", F_SNAPPY, 90, 0.0f, 1.3f), LIN("Decay", F_DECAY, 55, 80.0f, 400.0f),
    LEVELP(100), DRIVE(50), DIST, SENDS, PANP,
};
static const dk_pspec_t dk_clhat_p[] = {
    LIN("Decay", F_DECAY, 35, 20.0f, 180.0f), LIN("Tone", F_TONE, 70, 2000.0f, 9000.0f),
    LEVELP(90), SENDS, PANP,
};
static const dk_pspec_t dk_ophat_p[] = {
    LIN("Decay", F_DECAY, 80, 80.0f, 700.0f), LIN("Tone", F_TONE, 60, 1800.0f, 8000.0f),
    LEVELP(85), SENDS, PANP,
};
static const dk_pspec_t dk_tomlo_p[] = {
    LIN("Tune", F_TUNE, 55, 50.0f, 150.0f), LIN("Decay", F_DECAY, 60, 120.0f, 500.0f),
    LIN("Pitch", F_PDEPTH, 45, 0.0f, 1.0f), LEVELP(95), DRIVE(50), DIST, SENDS, PANP,
};
static const dk_pspec_t dk_tomhi_p[] = {
    LIN("Tune", F_TUNE, 60, 90.0f, 260.0f), LIN("Decay", F_DECAY, 55, 100.0f, 450.0f),
    LIN("Pitch", F_PDEPTH, 45, 0.0f, 1.0f), LEVELP(95), DRIVE(50), DIST, SENDS, PANP,
};
static const dk_pspec_t dk_rim_p[] = {
    LIN("Tune", F_TUNE, 60, 800.0f, 3200.0f), LIN("Decay", F_DECAY, 25, 20.0f, 150.0f),
    LEVELP(105), DRIVE(50), DIST, SENDS, PANP,
};
static const dk_pspec_t dk_clap_p[] = {
    LIN("Tune", F_TUNE, 55, 800.0f, 2600.0f), LIN("Spread", F_SPREAD, 35, 6.0f, 40.0f),
    LIN("Decay", F_DECAY, 60, 120.0f, 600.0f), LEVELP(105), DRIVE(50), DIST, SENDS, PANP,
};
static const dk_pspec_t dk_metal_p[] = {
    LIN("Tune", F_TUNE, 60, 250.0f, 1400.0f), LIN("Decay", F_DECAY, 40, 40.0f, 400.0f),
    LEVELP(95), DRIVE(50), DIST, SENDS, PANP,
};
static const dk_pspec_t dk_laser_p[] = {
    LIN("Tune", F_TUNE, 50, 150.0f, 900.0f), LIN("Decay", F_DECAY, 40, 60.0f, 400.0f),
    LIN("Pitch", F_PDEPTH, 110, 0.0f, 1.0f), LEVELP(90), DRIVE(50), DIST, SENDS, PANP,
};
static const dk_pspec_t dk_glitch_p[] = {
    LIN("Decay", F_DECAY, 45, 30.0f, 300.0f), LIN("Crush", F_CRUSH, 50, 1.0f, 40.0f),
    LEVELP(90), SENDS, PANP,
};
static const dk_pspec_t dk_kit_p[] = {
    LIN("Accent", F_ACCENT, 42, 1.0f, 4.0f), LIN("Veloc", F_VEL, 127, 0.0f, 1.0f),
};

#define NP(a) ((int)(sizeof(a) / sizeof(a[0])))
static const dk_pspec_t *const dk_specs[DK_NUM + 1] = {
    dk_kick_p, dk_snare_p, dk_clhat_p, dk_ophat_p, dk_tomlo_p, dk_tomhi_p,
    dk_rim_p, dk_clap_p, dk_metal_p, dk_laser_p, dk_glitch_p, dk_kit_p,
};
#define FITS(a) _Static_assert(NP(a) <= DK_MAX_PARAMS, #a " has more params than DK_MAX_PARAMS")
FITS(dk_kick_p); FITS(dk_snare_p); FITS(dk_clhat_p); FITS(dk_ophat_p); FITS(dk_tomlo_p); FITS(dk_tomhi_p);
FITS(dk_rim_p); FITS(dk_clap_p); FITS(dk_metal_p); FITS(dk_laser_p); FITS(dk_glitch_p); FITS(dk_kit_p);
static const uint8_t dk_nspec[DK_NUM + 1] = {
    NP(dk_kick_p), NP(dk_snare_p), NP(dk_clhat_p), NP(dk_ophat_p), NP(dk_tomlo_p), NP(dk_tomhi_p),
    NP(dk_rim_p), NP(dk_clap_p), NP(dk_metal_p), NP(dk_laser_p), NP(dk_glitch_p), NP(dk_kit_p),
};

int drums_nparams(int voice) { return voice >= 0 && voice <= DK_KIT ? dk_nspec[voice] : 0; }

const x0x_param_t *drums_param(int voice, int i)
{
    if (voice < 0 || voice > DK_KIT || i < 0 || i >= dk_nspec[voice])
        return 0;
    return &dk_specs[voice][i].ui;
}

int drums_get(const drums_t *d, int voice, int i)
{
    if (voice < 0 || voice > DK_KIT || i < 0 || i >= dk_nspec[voice])
        return 0;
    return d->pots[voice][i];
}

static float dk_pot_value(const dk_pspec_t *s, int pot)
{
    if (s->curve == CV_SW)
        return (float)pot;
    const float t = (float)pot / 127.0f;
    return s->lo + (s->hi - s->lo) * t;
}

/* ===================================================================== */
/* Apply one parameter                                                    */
/* ===================================================================== */
static void dk_apply(drums_t *d, int voice, int field, float v)
{
    if (field == F_PAN) {
        if (voice < DK_NUM)
            x0x_pan_gains((int)v, &d->pan_l[voice], &d->pan_r[voice]);
        return;
    }
    if (field == F_REV || field == F_DLY) {
        float *a = field == F_DLY ? d->send_dly : d->send_rev;
        a[voice] = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        return;
    }
    if (voice == DK_KIT) {
        if (field == F_ACCENT) d->accent = v;
        else d->vel_depth = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        return;
    }
    switch (voice) {
    case DK_KICK: case DK_TOMLO: case DK_TOMHI: case DK_LASER: {
        dk_drop_t *b = voice == DK_KICK ? &d->kick : voice == DK_TOMLO ? &d->tomlo
                     : voice == DK_TOMHI ? &d->tomhi : &d->laser;
        switch (field) {
        case F_TUNE: b->tune = v; break;
        case F_DECAY: b->decay = v; break;
        case F_PDEPTH: b->pdepth = v; break;
        case F_CLICK: b->click = v; break;
        case F_LEVEL: b->level = v; break;
        case F_DRIVE: b->drive = v; break;
        case F_DIST: b->dist_type = (int32_t)v; break;
        default: break;
        }
        d9_shape_prep(&b->shape, b->drive, b->dist_type);
        break;
    }
    case DK_SNARE: {
        dk_snare_t *s = &d->snare;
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
    case DK_CLHAT: case DK_OPHAT: {
        dk_hat_t *h = voice == DK_CLHAT ? &d->clhat : &d->ophat;
        switch (field) {
        case F_DECAY: h->decay = v; break;
        case F_TONE: h->tone = v; break;
        case F_LEVEL: h->level = v; break;
        default: break;
        }
        break;
    }
    case DK_RIM: {
        dk_rim_t *r = &d->rim;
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
    case DK_CLAP: {
        dk_clap_t *c = &d->clap;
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
    case DK_METAL: {
        dk_metal_t *m = &d->metal;
        switch (field) {
        case F_TUNE: m->tune = v; break;
        case F_DECAY: m->decay = v; break;
        case F_LEVEL: m->level = v; break;
        case F_DRIVE: m->drive = v; break;
        case F_DIST: m->dist_type = (int32_t)v; break;
        default: break;
        }
        d9_shape_prep(&m->shape, m->drive, m->dist_type);
        break;
    }
    case DK_GLITCH: {
        dk_glitch_t *g = &d->glitch;
        switch (field) {
        case F_DECAY: g->decay = v; break;
        case F_CRUSH: g->crush = v; break;
        case F_LEVEL: g->level = v; break;
        default: break;
        }
        break;
    }
    default: break;
    }
}

void drums_set(drums_t *d, int voice, int i, int value)
{
    if (voice < 0 || voice > DK_KIT || i < 0 || i >= dk_nspec[voice])
        return;
    const dk_pspec_t *s = &dk_specs[voice][i];
    if (value < 0) value = 0;
    if (value > s->ui.max) value = s->ui.max;
    d->pots[voice][i] = (uint8_t)value;
    dk_apply(d, voice, s->field, dk_pot_value(s, value));
}

/* ===================================================================== */
/* Init                                                                   */
/* ===================================================================== */
void drums_init(drums_t *d)
{
    uint8_t *p = (uint8_t *)d;
    for (unsigned i = 0; i < sizeof(*d); ++i)
        p[i] = 0;
    for (int v = 0; v < DK_NUM; ++v)
        d->pan_l[v] = d->pan_r[v] = d->pan_lc[v] = d->pan_rc[v] = 1.0f;   /* centre */
    d->noise = 0xD12B00Fu;
    d->nz_pos = DK_NZ_HIST;
    d->kick.wave = 0; d->kick.has_click = 1;
    d->tomlo.wave = 0; d->tomlo.has_click = 0;
    d->tomhi.wave = 0; d->tomhi.has_click = 0;
    d->laser.wave = 1; d->laser.has_click = 0;
}

/* ===================================================================== */
/* Trigger                                                                */
/* ===================================================================== */
static void dk_drop_trigger(dk_drop_t *v, float vgain, float ptime_ms)
{
    v->ph = DK_PH_QUARTER;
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

static void dk_snare_trigger(dk_snare_t *v, float vgain)
{
    v->ph = DK_PH_QUARTER;
    d9_env_set(&v->pitch, v->tune * 2.2f);
    d9_env_exp(&v->pitch, v->tune, 35.0f * D9_MS);
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, (v->decay * 0.45f) * D9_MS);
    d9_env_set(&v->noise_env, vgain);
    d9_env_exp(&v->noise_env, 0.00001f, v->decay * D9_MS);
    d9_biquad_set(&v->noise_bp, D9_BP, v->tone, 1.3f);
    v->mute = d9_ceil((v->decay + 20.0f) * D9_MS);
}

static void dk_hat_trigger(dk_hat_t *v, dk_hat_t *other, float vgain)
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

static void dk_rim_trigger(dk_rim_t *v, float vgain)
{
    d9_biquad_set(&v->bp, D9_BP, v->tune, 10.0f);
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, v->decay * D9_MS);
    v->impulse = 2;
    v->mute = d9_ceil((v->decay + 10.0f) * D9_MS);
}

static void dk_clap_trigger(dk_clap_t *v, float vgain)
{
    d9_biquad_set(&v->bp, D9_BP, v->tune, 7.0f);
    v->pulse_index = 0;
    v->next_pulse = 0.0f;
    v->vgain = vgain;
    d9_env_set(&v->burst, 0.0f);
    d9_env_set(&v->tail, 0.0f);
    v->mute = d9_ceil((v->decay + v->spread * 3.0f + 40.0f) * D9_MS);
}

static void dk_metal_trigger(dk_metal_t *v, float vgain)
{
    v->ph[0] = v->ph[1] = v->ph[2] = DK_PH_QUARTER;
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, v->decay * D9_MS);
    v->mute = d9_ceil((v->decay + 15.0f) * D9_MS);
}

static void dk_glitch_trigger(dk_glitch_t *v, float vgain)
{
    v->hold_ctr = 0;
    d9_env_set(&v->amp, vgain);
    d9_env_exp(&v->amp, 0.00001f, v->decay * D9_MS);
    v->mute = d9_ceil((v->decay + 10.0f) * D9_MS);
}

void drums_trigger(drums_t *d, int voice, float vel)
{
    if (voice < 0 || voice >= DK_NUM)
        return;
    if (!(vel >= 0.0f)) vel = 0.0f;
    if (vel > 1.0f) vel = 1.0f;
    const float vgain = d->accent * (1.0f - d->vel_depth * (1.0f - vel));

    switch (voice) {
    case DK_KICK: dk_drop_trigger(&d->kick, vgain, 55.0f); break;
    case DK_TOMLO: dk_drop_trigger(&d->tomlo, vgain, 70.0f); break;
    case DK_TOMHI: dk_drop_trigger(&d->tomhi, vgain, 55.0f); break;
    case DK_LASER: dk_drop_trigger(&d->laser, vgain, 140.0f); break;
    case DK_SNARE: dk_snare_trigger(&d->snare, vgain); break;
    case DK_CLHAT: dk_hat_trigger(&d->clhat, &d->ophat, vgain); break;
    case DK_OPHAT: dk_hat_trigger(&d->ophat, &d->clhat, vgain); break;
    case DK_RIM: dk_rim_trigger(&d->rim, vgain); break;
    case DK_CLAP: dk_clap_trigger(&d->clap, vgain); break;
    case DK_METAL: dk_metal_trigger(&d->metal, vgain); break;
    case DK_GLITCH: dk_glitch_trigger(&d->glitch, vgain); break;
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
} dk_bus_t;

static inline void dk_emit(const dk_bus_t *b, int i, float y)
{
    if (b->dry_r) {
        b->dry[i] += y * (b->pl + b->dpl * (float)i);
        b->dry_r[i] += y * (b->pr + b->dpr * (float)i);
    } else
        b->dry[i] += y;
    if (b->rev) b->rev[i] += y * b->srev;
    if (b->dly) b->dly[i] += y * b->sdly;
}

static void dk_render_drop(dk_drop_t *v, const float *nz, const dk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->pitch);
    d9_env_anchor(&v->amp);
    d9_env_anchor(&v->click_env);
    for (int i = 0; i < m; ++i) {
        const float f = d9_env_tick(&v->pitch);
        const float amp = d9_env_tick(&v->amp);
        v->ph += d9_inc(f);
        float o = v->wave ? (d9_tri(v->ph) >= 0.0f ? 1.0f : -1.0f) : d9_tri(v->ph);
        float y = d9_shape(&v->shape, o, v->crush_st) * amp;
        if (v->has_click && (v->impulse > 0 || v->click_env.left)) {
            float click = 0.0f;
            if (v->impulse > 0) { click = 1.0f; v->impulse--; }
            click += nz[i];
            click *= d9_env_tick(&v->click_env) * v->click;
            y += click;
        }
        dk_emit(bus, i, y * v->level);
    }
}

static void dk_render_snare(dk_snare_t *v, const float *nz, const dk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->pitch);
    d9_env_anchor(&v->amp);
    d9_env_anchor(&v->noise_env);
    for (int i = 0; i < m; ++i) {
        const float f = d9_env_tick(&v->pitch);
        const float amp = d9_env_tick(&v->amp);
        v->ph += d9_inc(f);
        float body = d9_tri(v->ph) * amp;
        float ne = d9_env_tick(&v->noise_env);
        float noiz = d9_biquad_tick(&v->noise_bp, nz[i]) * ne * v->snappy;
        float y = d9_shape(&v->shape, body + noiz, v->crush_st);
        dk_emit(bus, i, y * v->level);
    }
}

static void dk_render_hat(dk_hat_t *v, const float *nz, const dk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->amp);
    for (int i = 0; i < m; ++i) {
        float amp = d9_env_tick(&v->amp);
        float y = d9_biquad_tick(&v->hp2, d9_biquad_tick(&v->hp1, nz[i])) * amp;
        dk_emit(bus, i, y * v->level);
    }
}

static void dk_render_rim(dk_rim_t *v, const float *nz, const dk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->amp);
    for (int i = 0; i < m; ++i) {
        float exc = 0.0f;
        if (v->impulse > 0) { exc = nz[i]; v->impulse--; }
        float amp = d9_env_tick(&v->amp);
        float y = d9_shape(&v->shape, d9_biquad_tick(&v->bp, exc) * 40.0f * amp, v->crush_st);
        dk_emit(bus, i, y * v->level);
    }
}

static void dk_render_clap(dk_clap_t *v, const float *nz, const dk_bus_t *bus, int n)
{
    static const float amp3[3] = { 1.0f, 1.2f, 1.4f };
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->burst);
    d9_env_anchor(&v->tail);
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
        float y = d9_shape(&v->shape, d9_biquad_tick(&v->bp, nz[i]) * e, v->crush_st);
        dk_emit(bus, i, y * v->level);
    }
}

static const float dk_metal_ratio[3] = { 1.0f, 1.482f, 2.246f };   /* inharmonic: cowbell-ish, not a chord */

static void dk_render_metal(dk_metal_t *v, const dk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->amp);
    const uint32_t inc0 = d9_inc(v->tune * dk_metal_ratio[0]);
    const uint32_t inc1 = d9_inc(v->tune * dk_metal_ratio[1]);
    const uint32_t inc2 = d9_inc(v->tune * dk_metal_ratio[2]);
    for (int i = 0; i < m; ++i) {
        float amp = d9_env_tick(&v->amp);
        v->ph[0] += inc0; v->ph[1] += inc1; v->ph[2] += inc2;
        float o = (d9_tri(v->ph[0]) >= 0.0f ? 1.0f : -1.0f)
                + (d9_tri(v->ph[1]) >= 0.0f ? 1.0f : -1.0f)
                + (d9_tri(v->ph[2]) >= 0.0f ? 1.0f : -1.0f);
        o *= (1.0f / 3.0f);
        float y = d9_shape(&v->shape, o, v->crush_st) * amp;
        dk_emit(bus, i, y * v->level);
    }
}

static void dk_render_glitch(dk_glitch_t *v, const float *nz, const dk_bus_t *bus, int n)
{
    const int m = n < v->mute ? n : v->mute;
    v->mute -= m;
    d9_env_anchor(&v->amp);
    const int hold = v->crush > 1.0f ? (int)v->crush : 1;
    for (int i = 0; i < m; ++i) {
        if (v->hold_ctr <= 0) { v->held = nz[i]; v->hold_ctr = hold; }
        v->hold_ctr--;
        float amp = d9_env_tick(&v->amp);
        dk_emit(bus, i, v->held * amp * v->level);
    }
}

static float *dk_dry_r;
static float dk_pl0[DK_NUM], dk_pr0[DK_NUM];

static inline void dk_bus(dk_bus_t *b, drums_t *d, int voice, float *dry, float *rev, float *dly)
{
    b->dry = dry;
    b->dry_r = dk_dry_r;
    b->pl = dk_pl0[voice];
    b->pr = dk_pr0[voice];
    b->dpl = d->pan_dl[voice];
    b->dpr = d->pan_dr[voice];
    b->srev = d->send_rev[voice];
    b->sdly = d->send_dly[voice];
    b->rev = b->srev != 0.0f ? rev : 0;
    b->dly = b->sdly != 0.0f ? dly : 0;
}

static void dk_render(drums_t *d, float *dry, float *rev, float *dly, int n)
{
    dk_bus_t bus;
    if (n > 256) n = 256;
    if (d->nz_pos + n > DK_NZ_BUF) {
        for (int i = 0; i < DK_NZ_HIST; ++i)
            d->nz_buf[i] = d->nz_buf[d->nz_pos - DK_NZ_HIST + i];
        d->nz_pos = DK_NZ_HIST;
    }
    float *const nz = d->nz_buf + d->nz_pos;
    d->nz_pos += n;
    for (int i = 0; i < n; ++i)
        nz[i] = d9_noise(&d->noise);

    if (d->kick.mute > 0) { dk_bus(&bus, d, DK_KICK, dry, rev, dly); dk_render_drop(&d->kick, nz, &bus, n); }
    if (d->snare.mute > 0) { dk_bus(&bus, d, DK_SNARE, dry, rev, dly); dk_render_snare(&d->snare, nz, &bus, n); }
    if (d->clhat.mute > 0) { dk_bus(&bus, d, DK_CLHAT, dry, rev, dly); dk_render_hat(&d->clhat, nz, &bus, n); }
    if (d->ophat.mute > 0) { dk_bus(&bus, d, DK_OPHAT, dry, rev, dly); dk_render_hat(&d->ophat, nz, &bus, n); }
    if (d->tomlo.mute > 0) { dk_bus(&bus, d, DK_TOMLO, dry, rev, dly); dk_render_drop(&d->tomlo, nz, &bus, n); }
    if (d->tomhi.mute > 0) { dk_bus(&bus, d, DK_TOMHI, dry, rev, dly); dk_render_drop(&d->tomhi, nz, &bus, n); }
    if (d->rim.mute > 0) { dk_bus(&bus, d, DK_RIM, dry, rev, dly); dk_render_rim(&d->rim, nz, &bus, n); }
    if (d->clap.mute > 0) { dk_bus(&bus, d, DK_CLAP, dry, rev, dly); dk_render_clap(&d->clap, nz, &bus, n); }
    if (d->metal.mute > 0) { dk_bus(&bus, d, DK_METAL, dry, rev, dly); dk_render_metal(&d->metal, &bus, n); }
    if (d->laser.mute > 0) { dk_bus(&bus, d, DK_LASER, dry, rev, dly); dk_render_drop(&d->laser, nz, &bus, n); }
    if (d->glitch.mute > 0) { dk_bus(&bus, d, DK_GLITCH, dry, rev, dly); dk_render_glitch(&d->glitch, nz, &bus, n); }
}

void drums_render(drums_t *d, float *dry, float *rev, float *dly, int n)
{
    dk_dry_r = 0;
    dk_render(d, dry, rev, dly, n);
}

void drums_render_st(drums_t *d, float *dry_l, float *dry_r, float *rev, float *dly, int n)
{
    dk_dry_r = dry_r;
    for (int v = 0; v < DK_NUM; ++v) {
        dk_pl0[v] = d->pan_lc[v];
        dk_pr0[v] = d->pan_rc[v];
        d->pan_dl[v] = x0x_glide_block(&d->pan_lc[v], d->pan_l[v], n > 256 ? 256 : n);
        d->pan_dr[v] = x0x_glide_block(&d->pan_rc[v], d->pan_r[v], n > 256 ? 256 : n);
    }
    dk_render(d, dry_l, rev, dly, n);
    dk_dry_r = 0;
}

void drums_pan_settle(drums_t *d)
{
    for (int v = 0; v < DK_NUM; ++v) {
        d->pan_lc[v] = d->pan_l[v];
        d->pan_rc[v] = d->pan_r[v];
    }
}

int drums_active(const drums_t *d)
{
    if (d->kick.mute > 0 || d->tomlo.mute > 0 || d->tomhi.mute > 0 || d->laser.mute > 0)
        return 1;
    if (d->snare.mute > 0 || d->clhat.mute > 0 || d->ophat.mute > 0)
        return 1;
    if (d->rim.mute > 0 || d->clap.mute > 0 || d->metal.mute > 0 || d->glitch.mute > 0)
        return 1;
    return 0;
}
