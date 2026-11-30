# DWNLO licensing

DWNLO is free software under the GNU General Public License, version 3 only
(`GPL-3.0-only`, full text in `LICENSE`). It is a fork of X0X, itself a fork of Felucca, and
keeps Felucca's licence. If you distribute DWNLO, or firmware derived from it, you must give
your recipients its complete corresponding source under the same licence.

## Where the code comes from

| What | Origin | Licence |
| --- | --- | --- |
| Platform: `firmware/hal/`, `firmware/loader/`, `firmware/src/{libc,lcd,gfx,usb,storage,ota}.c`, `tools/` (build, package, install, upload), `web/` (installer) | [Felucca](https://github.com/hugelton/Felucca), Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments; `usb.c` and `storage.c` changed for X0X | GPL-3.0-only |
| `firmware/src/app/{slots,editor,panel,main_fm1}.c` | adapted from Felucca's `eng_sample.c`, `editor.c`, `panel.c`, `main.c` / `audio.c` | GPL-3.0-only |
| `dsp/fxbus*` (the send reverb / delay and master drive, and the shared tanh / pot-curve tables `dsp/drum909_dsp.h` builds from `tools/gen_drum_samples.py`'s non-sample half) | ported from [9W9](https://github.com/athousanddetails/schwung-9W9) (athousanddetails), itself after [ER-99](https://github.com/matthewcieplak/er-99) (Matthew Cieplak) | GPL-3.0 |
| DRUMS, the chiptune/demoscene drum kit (`dsp/drums*`), in the 909's old slot | CHiP-FM1, Jeff Webb; a from-scratch 11-voice kit built from noise and pitch-drop oscillators (the technique 8-bit sound chips and their trackers used for drums) instead of modelled analogue circuits - kick/tom/laser share one pitch-drop voice shape, snare/rim/clap shape noise through a bandpass, hats are cascaded highpasses, metal is three inharmonic square partials, glitch is sample-and-hold noise. Reuses `drum909_dsp.h`'s envelope / biquad / noise / shape helpers (still GPL-3.0, 9W9-derived) rather than reinventing them | GPL-3.0-only |
| DMG, the Game Boy-flavoured drum kit (`dsp/dmg*`), in the 808's old slot | CHiP-FM1, Jeff Webb; a from-scratch 11-voice kit using duty-cycle pulse oscillators and a real 15-bit/7-bit LFSR noise generator (the GB APU's own noise channel, not white noise), plus a kit-wide PWM LFO and an arpeggiated "coin chirp" voice. Reuses `drum909_dsp.h`'s envelope / biquad / shape helpers (still GPL-3.0, 9W9-derived) | GPL-3.0-only |
| SID, the C64-flavoured acid/bass voice (`dsp/sid*`), in 303 A's old slot | CHiP-FM1, Jeff Webb; a from-scratch monosynth with the SID's four waveforms (triangle/saw/pulse/LFSR noise), a resonant lowpass swept by its own decay envelope, pulse-width modulation (its own LFO), and a built-in arpeggiator (octave/major/minor/fifth) - the two tricks a one-voice SID tune leans on to fake a chord. Reuses `drum909_dsp.h`'s envelope / biquad / shape helpers | GPL-3.0-only |
| TB-3PO (`seq/tb3po*`) | ported from [schwung-tb3po](https://github.com/charlesvestal/schwung-tb3po), itself a port of the Phazerville Hemisphere Suite `TB_3PO` applet (djphazer and contributors) | GPL-3.0 |
| The second core's start-up and job hand-off (`firmware/hal/fm1_cpu1.*`) | X0X, after what [Melodee](https://github.com/keremimo/melodee) (keremimo)'s dual-core audio found, with [Jangada](https://github.com/zednaked/jangada) (zednaked)'s measurements and mailbox layout | GPL-3.0-only |
| The idea of a browser emulator for FM-1 firmware (`web/emu/`) | [Groove OS](https://www.groove-os.com/) by Peter Gombos, whose site runs its firmware in the browser; no code from it | credit only |
| The boot splash (`firmware/src/boot_splash.c`) | CHiP-FM1, Jeff Webb; a real-time procedural VGA-demo scene (a palette-cycled fire buffer, a glowing logo, a sine-wave scrolltext marquee) replacing DWNLO's old baked outside-the-club scene (`firmware/src/dwnlo_splash.c`, `tools/gen_dwnlo_splash.py`, both deleted) - no baked art, no RLE asset, nothing of SLOOP's convention carried over | GPL-3.0-only |
| ADLIB, the 2-operator FM voice (`dsp/adlib*`), in the melodic 808 bass's old slot ("303 B") | CHiP-FM1, Jeff Webb; a from-scratch monophonic FM voice with four OPL2-ish waveforms (Sine/HalfSine/AbsSine/Square) on each operator and a feedback path from the carrier's own last sample into its phase - the classic cheap-FM-chip trick | GPL-3.0-only |
| MOD, the tracker-arpeggio pluck (`dsp/mod*`), in BREAK's old slot | CHiP-FM1, Jeff Webb; keeps blip.c's 2-op FM pluck and filter-LFO wobble (DWNLO, Jeff Webb - Planet Rock's riff was the reference for the "blip" attack) and adds the Amiga ProTracker arpeggio effect (command 0xy: root / +X / +Y semitones, cycling fast) | GPL-3.0-only |
| The 909/808 drum grid's recolouring and step-page dots (`firmware/src/app/ui.c`'s `draw_drum`) | DWNLO, Jeff Webb; one fixed colour per track row and a distinct accent row, on top of X0X's existing grid | GPL-3.0-only |
| The knob page's per-part colour themes (`firmware/src/app/ui.c`'s `arc`/`draw_knobs`) | DWNLO, Jeff Webb; a themed pointer colour (white, except the second drum kit's own orange line, kept when DMG replaced the 808) added to X0X's existing knob-arc drawing - the panel itself stays black on every part, since the existing palette's dim tones are calibrated for contrast against black and a grey "silver box" panel would wash them out on the real screen | GPL-3.0-only |
| The flash parts the storage may use: `firmware/hal/fm1_flash_ok.h`, `tests/host/flash_ok_test.c` | [fm1-base](https://github.com/charlesvestal/fm1-base) (`device/fm1_flash_ok.h`, `tests/flash_ok_test.c`, fm1-base#35), Copyright (C) 2026 Laurens (@profikid), via X0X a02727b | MPL-2.0 (compatible with the GPL: MPL-2.0 section 3.3) |
| Everything else in `firmware/src/{app,dsp,seq}`, `host/`, `tests/` | X0X | GPL-3.0-only |

DWNLO removed the BREAK part entirely (its generator, loop playback, and user sample-upload
slots) to make static RAM room for blip above - there is no break engine, built-in
loop, or loop-upload tooling left in this tree.

CHiP-FM1 removed the 909 engine entirely (`dsp/drum909.c/.h`) in favour of DRUMS above - there is no
circuit-modelled 909 and no sampled hi-hat/ride/crash playback left in this tree. The 909's old
hi-hat/ride/crash sample assets (`assets/909/`) and `tools/gen_drum_samples.py`'s sample half are
no longer included in a build (nothing includes the header they generate); the tool's pot-curve
and tanh-table half is still used, by `drums.c` and `dmg.c` (and `fxbus.c`).

CHiP-FM1 also removed the 808 engine (`dsp/drum808.c/.h`, the 8W8 port), the TB-303 engine
(`dsp/bass303.c/.h`, the Open303/schwung-303 port), the melodic 808 bass (`dsp/bass808m.c/.h`)
and blip (`dsp/blip.c/.h`) in favour of DMG, SID, ADLIB and MOD above - there is no circuit-modelled
808, no Open303 port, and no oversampling or control-rate interpolation left in this tree (DMG/SID/
ADLIB/MOD are plain-sample-rate synthesis, not oversampled circuit models, so the overload guard in
`engine.c` that used to lighten the 303s and the 808's tails under CPU load is now a no-op - its
state machine, and the GUARD indicator it drives, are unchanged).

## Felucca Assets

Felucca's non-GPL assets — the icon atlas, the panel photo and the Hügelton drum pack —
are **not** part of this fork and are not used by it. Felucca's section 7 additional
permission concerns those assets only, so it is not needed here.

## Third-party material

| What | Licence | Where |
| --- | --- | --- |
| Barlow Semi Condensed (The Barlow Project Authors), the default UI face | SIL OFL 1.1 | `assets/fonts/BarlowSemiCondensed-*.ttf`, `assets/fonts/Barlow-OFL.txt` |
| Terminus (Dimitar Toshkov Zhekov), the `terminus` font set | SIL OFL 1.1 | `assets/fonts/ter-u*.bdf`, `assets/fonts/Terminus-LICENSE.txt` |
| Fukiai icon font (Hügelton Instruments), web pages only | MIT | `web/fukiai.ttf`, `web/FUKIAI-LICENSE.txt` |
| JieLi AC79 SDK: `uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin` are read from your SDK checkout at build time and placed in the package; no SDK files are in this tree | Apache-2.0 | <https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK> |

## Radio

Neither X0X nor DWNLO ever enables the Bluetooth / Wi-Fi radio of the hardware.
