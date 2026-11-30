# CHiP-FM1

**Chiptune drum machine and synth firmware for the M-VAVE FM-1**

![License: GPL-3.0-only](https://img.shields.io/badge/license-GPL--3.0--only-blue)
![Platform: M-VAVE FM-1](https://img.shields.io/badge/platform-M--VAVE%20FM--1-555)

CHiP-FM1 is a fork of [DWNLO](https://github.com/jeffwebb-to/dwnlo) that swaps its analogue-modelled parts for
8-bit sound-chip voices. It keeps DWNLO's sequencer and everything around it: five parts, each with its own
pattern and step length (up to 64 steps), songs, motion recording, p-locks and probability, undo, autosave,
USB MIDI and audio, the shared reverb, delay and master compressor.

**Use at your own risk.** This is unofficial, unsupported firmware, and there is no release build yet: build it
from source (below). If it fails to boot repeatedly it starts in a safe mode with USB on, for reinstalling;
`tools/fm1_rescue.sh` puts the stock M-VAVE firmware back on an FM-1 that won't start.

## Parts

| Part | What it is |
|---|---|
| DRUMS | An 11-voice chiptune/demoscene kit made from noise and pitch-drop oscillators (in the 909's place) |
| DMG | A Game Boy-flavoured 11-voice kit: duty-cycle pulses, the APU's 15/7-bit LFSR noise, a kit-wide PWM LFO and a "coin chirp" arpeggio voice (in the 808's place) |
| SID | A C64-flavoured mono bass/lead: triangle, saw, pulse and LFSR noise, a swept resonant lowpass, PWM and a built-in arpeggiator, with TB-3PO's line generator (in the 303's place) |
| ADLIB | A 2-operator FM voice with OPL2-style waveforms and carrier feedback (in the 808 Bassline's place) |
| MOD | DWNLO's BLIP FM pluck plus the ProTracker 0xy arpeggio effect |

The boot splash is a procedural VGA-demo scene: a palette-cycled fire, a glowing logo and a sine scrolltext.

The newer FM-1s (sold since autumn 2026, with the UC25HQ80 memory chip and a screen that needs M-VAVE's own
setup) are supported, as in DWNLO 0.1.1-beta.

## Building and testing

[BUILDING.md](BUILDING.md) explains the toolchain. In short:

```sh
X0X_FONTSET=terminus sh tests/run_tests.sh     # the maths, the sequencer, the engines, the app in a simulator
X0X_FONTSET=terminus ./build.sh                # build/dwnlo.fwsc (the package keeps DWNLO's file name)
```

`host/x0x_host` runs the whole firmware on a computer from a script (`tests/scenarios/*.x0x`), with
screenshots and audio.

## Installing

```sh
pip3 install mido python-rtmidi
python3 tools/fm1_install.py build/dwnlo.fwsc
python3 tools/fm1_install.py --info          # what the connected FM-1 is running
```

The manual (`docs/MANUAL.md`) is still DWNLO's: the controls are the same, the parts are the ones above.

## Licence and credits

CHiP-FM1 is a fork of DWNLO, itself a fork of [X0X](https://github.com/charlesvestal/fm1-x0x) and
[Felucca](https://github.com/hugelton/Felucca); GPL-3.0-only like them. [LICENSING.md](LICENSING.md) has the
per-file table.
