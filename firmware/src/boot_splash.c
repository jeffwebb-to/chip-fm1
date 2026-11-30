/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Jeff Webb */
/* CHiP-FM1's boot splash: a real-time procedural VGA-demo scene - a palette-cycled fire buffer,
 * a glowing logo, and a sine-wave scrolltext marquee - replacing DWNLO's old baked outside-the-
 * club scene (dwnlo_splash.c, deleted) entirely. No baked art and no RLE asset: every pixel here
 * is computed live from this canvas's real primitives (cv_rect, cv_text; no circles, no alpha
 * blending beyond what cv_text already does for anti-aliased glyphs). There is no persistent
 * framebuffer (gfx.c's cv_px is at most 240x144), so the screen is drawn in two bands: the fire
 * + logo (240x144, exactly the canvas limit) and the scrolltext (240x56) below it.
 *
 * The fire: a small 40x24 cell buffer, each cell a 6x6 pixel block (40*6 = 240, 24*6 = 144) -
 * the same chunky, deliberately low-res look the drafted HTML mockup used, and a lot cheaper to
 * simulate and draw than a full 240x144 per-pixel buffer would be. Each tick, the bottom row is
 * reseeded with noise and every cell above propagates up and left/right by a small random drift,
 * losing a little heat on the way - the classic DOOM-era VGA fire trick.
 *
 * The scrolltext: characters drawn one at a time (cv_text returns the next pen x, so no separate
 * width table is needed), each offset vertically by a small hand-picked wave table (a true sine
 * isn't worth a libm dependency or a lookup-table generator for a dozen-pixel wobble).
 *
 * Two call shapes, like dwnlo_splash.c had: the real device blocks here for a fixed run of frames
 * (fm1_delay_ms between them, as the old car animation did) with no skip - see the note by
 * boot_splash() below for why skip-on-keypress isn't wired up on that path yet. Host/web can't
 * block (a tick-driven audio render loop, not a sleeping main loop), so it draws one frame here
 * and lets ui.c's ui_frame() call boot_splash_tick() once per real tick instead, for as long as
 * boot_splash_hold_until is in the future - true continuous animation, not one held frame, and
 * ui_frame() already polls input every tick, so any key or button press there ends the hold
 * immediately (see ui.c's ui_frame()). */
#include <stdint.h>

#define BS_FW 40                 /* fire buffer: cells across */
#define BS_FH 24                 /* cells down */
#define BS_CELL 6                /* each cell's pixel size: 40*6 = 240, 24*6 = 144 */
#define BS_FIRE_H (BS_FH * BS_CELL)     /* 144: exactly gfx.c's CV_MAX row limit at 240 wide */
#define BS_SCROLL_H 56                   /* the marquee band below the fire: 144 + 56 = 200 */
#define BS_DEVICE_FRAMES 48
#define BS_FRAME_MS 75u                  /* 48 * 75 ms = 3.6 s, about the old club scene's length */

/* pool, not .bss: this device's static RAM has only a few hundred bytes to spare, and the pool
 * region (where the big per-part DSP state lives) has tens of KB free - gfx.c's cv_px uses the
 * same raw section attribute for the same reason, without needing app/plat.h's X0X_POOL macro */
static uint8_t bs_fire[BS_FW * BS_FH] __attribute__((section(".pool")));
static uint16_t bs_fire_pal[64] __attribute__((section(".pool")));
static int32_t bs_scroll_x;
static uint32_t bs_msg_w;

static uint32_t bs_rng_state = 0xC0FFEEu;
static inline uint32_t bs_rng(void)
{
    bs_rng_state ^= bs_rng_state << 13;
    bs_rng_state ^= bs_rng_state >> 17;
    bs_rng_state ^= bs_rng_state << 5;
    return bs_rng_state;
}

/* a dozen-pixel wobble, hand-picked rather than a true sine - see this file's header comment */
static const int8_t BS_WAVE[16] = {0, 2, 4, 6, 6, 6, 4, 2, 0, -2, -4, -6, -6, -6, -4, -2};

static void bs_fire_pal_init(void)
{
    /* black -> deep red -> orange -> yellow -> near-white: the drafted VGA demo's FIRE_PAL stops */
    static const uint8_t stops[8][4] = {
        {0, 6, 3, 2}, {9, 26, 4, 2}, {19, 80, 6, 2}, {29, 150, 26, 2},
        {38, 205, 80, 4}, {47, 255, 150, 12}, {55, 255, 214, 70}, {63, 255, 250, 220},
    };
    uint32_t i, s;
    for (i = 0; i < 64u; i++) {
        uint32_t t0, t1, f, r, g, b;
        for (s = 0; s < 6u && stops[s + 1][0] < i; s++)
            ;
        t0 = stops[s][0];
        t1 = stops[s + 1][0];
        f = t1 > t0 ? ((i - t0) * 256u) / (t1 - t0) : 0u;
        r = stops[s][1] + (((uint32_t)stops[s + 1][1] - stops[s][1]) * f) / 256u;
        g = stops[s][2] + (((uint32_t)stops[s + 1][2] - stops[s][2]) * f) / 256u;
        b = stops[s][3] + (((uint32_t)stops[s + 1][3] - stops[s][3]) * f) / 256u;
        bs_fire_pal[i] = RGB(r, g, b);
    }
}

/* bottom-up propagation with decay and a little left/right drift - the classic VGA fire trick,
 * matching the drafted mockup's stepFirePropagate exactly (any faithful port of this algorithm
 * looks right; the exact interleaving of reads and writes across columns isn't load-bearing) */
static void bs_fire_propagate(void)
{
    int32_t x, y;
    for (x = 0; x < BS_FW; x++)
        for (y = 1; y < BS_FH; y++) {
            uint32_t src = (uint32_t)y * BS_FW + (uint32_t)x;
            int32_t rnd = (int32_t)(bs_rng() % 3u);
            int32_t dstx = (x - rnd + 1 + BS_FW) % BS_FW;
            uint32_t dst = (uint32_t)(y - 1) * BS_FW + (uint32_t)dstx;
            int32_t v = (int32_t)bs_fire[src] - rnd;
            bs_fire[dst] = (uint8_t)(v < 0 ? 0 : v);
        }
}

static void bs_fire_seed(void)
{
    int32_t x;
    for (x = 0; x < BS_FW; x++)
        bs_fire[(uint32_t)(BS_FH - 1) * BS_FW + (uint32_t)x] = (uint8_t)(52u + bs_rng() % 11u);
}

static void bs_fire_draw(void)
{
    int32_t x, y;
    for (y = 0; y < BS_FH; y++)
        for (x = 0; x < BS_FW; x++)
            cv_rect(x * BS_CELL, y * BS_CELL, BS_CELL, BS_CELL,
                    bs_fire_pal[bs_fire[(uint32_t)y * BS_FW + (uint32_t)x]]);
}

/* no glow primitive on this canvas: a dim pass one pixel off, then a crisp pass on top, is the
 * cheap approximation (dwnlo_splash.c's own trick, carried over) */
static void bs_logo_draw(void)
{
    const char *title = "CHIP-FM1";                /* FONT_M folds lower-case to upper anyway */
    const char *tag = "DROP BEATS NOT BOMBS";
    int32_t tw = text_w(&FONT_M, title), x = (240 - tw) / 2;
    int32_t tw2 = text_w(&FONT_S, tag), x2 = (240 - tw2) / 2;
    cv_text(x + 1, 29, &FONT_M, title, RGB(20, 90, 110));
    cv_text(x, 28, &FONT_M, title, RGB(140, 245, 255));
    cv_text(x2 + 1, 67, &FONT_S, tag, RGB(10, 70, 60));
    cv_text(x2, 66, &FONT_S, tag, RGB(90, 255, 210));
}

#define BS_MSG "   ***  CHIP-FM1  ***   DROP BEATS NOT BOMBS   ***   GRETZ TO ALL TRACKERS, " \
               "MOD MAKERS, BEDROOM MUSICIANS, CODERS, AND HACKERS - SPREAD LOVE AND ASK " \
               "QUESTIONS   ***   GH: JEFFWEBB-TO   ***   "

static void bs_scroll_draw(void)
{
    int32_t x, guard = 400;
    if (!bs_msg_w)
        bs_msg_w = (uint32_t)text_w(&FONT_B, BS_MSG);
    x = -(int32_t)((uint32_t)bs_scroll_x % bs_msg_w);
    cv_begin(240, BS_SCROLL_H, C_BLACK);
    while (x < 240 && guard--) {
        const char *p = BS_MSG;
        for (; *p && x < 240; p++) {
            char one[2];
            int32_t yy;
            one[0] = *p;
            one[1] = 0;
            yy = 24 + BS_WAVE[(uint32_t)((x >> 2) & 15)];
            x = cv_text(x, yy, &FONT_B, one, RGB(90, 240, 255));
        }
    }
    cv_blit(0, BS_FIRE_H);
}

static void bs_advance_and_draw(void)
{
    bs_fire_seed();
    bs_fire_propagate();
    cv_begin(240, BS_FIRE_H, C_BLACK);
    bs_fire_draw();
    bs_logo_draw();
    cv_blit(0, 0);
    bs_scroll_x += 5;
    bs_scroll_draw();
}

uint32_t boot_splash_hold_until;        /* see x0x.h: ui_frame() holds the curtain until this */

/* host/web only: one more animation frame, called once per real tick while the curtain's up
 * (ui.c's ui_frame already polled input and would have ended the hold on any key/button) */
void boot_splash_tick(void) { bs_advance_and_draw(); }

static void boot_splash(void)
{
    bs_fire_pal_init();
    bs_scroll_x = 0;
    bs_msg_w = 0;
    {
        uint32_t i;
        for (i = 0; i < sizeof bs_fire; i++)
            bs_fire[i] = 0;
    }
#ifndef X0X_HOST
    /* the real device: blocks here across a fixed run of frames, the same shape dwnlo_splash.c's
     * car animation used (fm1_delay_ms between frames). No skip-on-keypress yet: that needs
     * fm1_input_init()/panel_init() moved ahead of this call in main_fm1.c's boot sequence, a
     * real hardware init-ordering change nothing in this sandboxed session can verify is safe -
     * host/web gets the full skip experience (see ui.c's ui_frame()); the device doesn't regress
     * either way, since the scene it replaced had no skip here to begin with. */
    {
        uint32_t i;
        for (i = 0; i < BS_DEVICE_FRAMES; i++) {
            bs_advance_and_draw();
            fm1_delay_ms(BS_FRAME_MS);
        }
    }
#else
    {
        extern uint32_t plat_ms(void);          /* declared ahead of plat.h's own include here */
        bs_advance_and_draw();
        boot_splash_hold_until = plat_ms() + (uint32_t)BS_DEVICE_FRAMES * BS_FRAME_MS;
    }
#endif
}
