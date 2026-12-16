# SID (MOS 6581/8580) emulators: survey for the SID flavour of 12-Step Program

Groundwork for a SID flavour of 12-Step Program on the SMC-PAD Pocket (BR25, pi32v2, 96-192 MHz, no FPU). Target:
six independent SID-style voices at 24 kHz, rendered in 1 ms blocks, in about 2-4 KB of RAM for the whole engine.
This file covers existing emulator code, its licences and costs, the code saved locally, and a recommendation. The
chip itself (registers, envelope, filter numbers) is in `research/sid/chip.md`.

Conventions: every claim carries a source. A path such as `code/crsid-1.0/SID.c` is relative to `research/sid/`
and points at a local copy (section 3). **[unverified]** marks claims I could not confirm from a primary or code
source. **[estimate]** marks my own arithmetic, not a measurement. Licences were checked on 2026-12-16 against the
file headers and licence files of the copies fetched that day. `Zx.c` and `tools/zx-check.c` are the ZX flavour's
engine and alias checker, as described in `research/zx-spectrum/engine.md`. Neither is in this branch.

**Licence rule.** 12-Step Program is GPL-3.0-only (`LICENSE`, SPDX headers). Code under GPL-3.0, GPL-2.0-or-later,
LGPL or a permissive licence (MIT, BSD, zlib, WTFPL) may be used, with credit in `LICENSING.md`. GPL-2.0-only code,
non-commercial (CC BY-NC*) code and code with no licence may not.

---

## 1. Candidates

### 1.1 Summary table

"Per-cycle" means the engine steps at the SID clock (~1 MHz) and then resamples. "Per-sample" means it steps once
per output sample.

| Project | Licence (exact) | Lang, size | Arithmetic | Waveforms | Combined-waveform data | Filter | Band-limiting | Usable? |
|---|---|---|---|---|---|---|---|---|
| **reSID 1.0** (Dag Lem) | **GPL-2.0-or-later** | C++; `wave.cc` 301 + `wave.h` 721 + `filter.h` 1567 + `envelope.cc` 258 lines | Integer at run time; tables built with `double` at init | Per cycle (or `clock(delta_t)`) | Eight sampled 4096-B `.dat` files (6581/8580 × ST, P_T, PS_, PST), expanded to `model_wave[2][8][4096]` u16 = **128 KB RAM** | Circuit model: op-amp, VCR and integrator tables; `gain[16][65536]` u16 alone is 2 MB per model | `SAMPLE_FAST` (point), interpolate, or a 125-tap FIR at 1 MHz | Licence yes; size and cost no |
| **reSID 0.16** (Dag Lem), as in Teensy-reSID and SIDKick-pico | **GPL-2.0-or-later** (`reSID/sid.cc` header) | C++, ~8.5 k lines including tables | Integer | Per cycle, `clock(delta_t)` fast path | Eight const tables × 4096 B (reg8) = **32 KB** | **Two-integrator state-variable loop**, w0 from a 2048-entry FC curve | `SAMPLE_FAST` / `SAMPLE_INTERPOLATE` in the Teensy copy | Licence yes; the filter code is the useful part |
| **reSIDfp** (libresidfp: Antti Lankila, Leandro Nini, after Dag Lem) | **GPL-2.0-or-later** | C++, ~9.2 k lines | `float`/`double` in model setup; integer per cycle | Per cycle | Built at init by `WaveformCalculator` from a few float parameters per model (threshold, pulse strength, bit distance) | 6581/8580 circuit models; `opamp_rev[65536]` u16 = 128 KB per model, plus mixer, summer, volume and resonance tables | Kaiser-windowed sinc resampler (`SincResampler.cpp`) from 1 MHz | Licence yes; size and cost no |
| **SIDLite** (Leandro Nini, in libsidplayfp, 2025-26) | **GPL-2.0-or-later** | C++, 2.6 k lines | Integer per sample; `double` only to build tables | Per sample (a port of cRSID) | 4 × 4096 B, cRSID's | cRSID's | cRSID's | Yes; a cleaner C++ cRSID |
| **VICE resid** | **GPL-2.0-or-later** (reSID 1.0 plus `filter8580new`; mirror at libsidplayfp/resid) | C++ | As reSID 1.0 | Per cycle | As reSID 1.0 | As reSID 1.0 | As reSID 1.0 | As reSID 1.0 |
| **VICE fastsid** (Teemu Rantanen et al.) | **GPL-2.0-or-later** | C, 1408 lines | `float` filter (`vreal_t`), integer oscillators | Per sample | u16 tables 0x10-0x70: 3×8 KB + 16 KB + 3×32 KB ≈ **136 KB RAM** | Per-voice SVF on 8-bit signed I/O, float coefficients | None | Licence yes; nothing to take |
| **cRSID 1.0** (Hermit, Mihaly Horvath, 2022) | **WTF-style**: "Do what the fuck you want with this code, but it would be nice mentioning me as the original author" (`README.txt`; `libcRSID.c` header). No LICENSE file | C; `SID.c` 276 + `SID.h` 824 lines (tables) | **Integer only** | **Per sample**; cycle-exact ADSR | 4 × 4096 B (u8) = **16 KB flash**, shared by both models | Two-integrator SVF at fs; cutoff and 1/Q tables; 6581 cutoff modulated by the filter input | Trapezoid pulse and an "asymmetric triangle" saw, both sized by the phase increment; noise clocked every sample when faster than fs | **Yes; the best model to copy** |
| **cRSID 1.56** (Hermit, 2025; GitHub fork by mdodkins) | Same WTF-style text (`README.txt`, `libcRSID/README.txt`) | C; `SID_*.c` ~640 lines + tables | Integer only | Per sample, or oversampled at **246 312 Hz** (its table headers) | 4 × 4096 B | Same SVF; a second cutoff table for the oversampled rate | **HQ path: oversample, then a 6-lobe Hanning-windowed sinc FIR** (`SincWindow.h`, 1536 × s16) | Yes; the HQ path costs too much for 6 voices |
| **tinySID** (Tammo Hinrichs, Rainer Sinsch, 1998-99) | Original: **no licence found** (Aminet; linuxunderground mirror). **Rockbox port: GPL-2.0-or-later** (`code/tinysid-rockbox/sid.c` header) | C, 1352 lines with the 6510 CPU | Rockbox port: integer at run time ("Removed all time critical floating point operations") | Per sample | None: combined waveforms are a bitwise AND, which the source itself calls "completely wrong" | Chamberlin SVF, "3 MULs and 4 ADDs" | None | Rockbox port only; the filter structure, nothing else |
| **jsSID** (Hermit, 2016) | No licence in `jssid.js` 0.9.1 **[unverified]**; the C++ port (TheDeadFish/jsSID-CppPort) is **WTFPL** | JS, 503 lines | `double` | Per sample | Generated at load from three float parameters (`createCombinedWF`) | Same two-integrator SVF as cRSID; cutoff `1 − exp(...)` | Pulse/saw edge smoothing | Algorithm only; the port is WTFPL |
| **jsSID** (Joe Hohertz, 2013) | "GPL V2", no "or later" stated (`LICENSE.md`): treat as **GPL-2.0-only, not usable** | JS ports of tinySID, reSID, fastsid | — | — | — | — | — | No |
| **dSID** (DefleMask team, in Furnace) | **MIT** (`code/dsid/LICENSE`) | C, 375 lines | `double` | Per sample; a "very careful port from jsSID" (`README.md`) | Generated, as in jsSID | jsSID's | jsSID's | Yes, but `double`; cRSID is the integer form of the same thing |
| **websid** (Jürgen Wothke) | **CC BY-NC-SA 4.0** (every source header): **not usable** | C++, ~6.4 k lines | `double` filter | Per sample (filter at the output rate, its own "Known limitation") | — | Based on Hermit's | Optional `USE_HERMIT_ANTIALIAS` | No |
| **Frodo 4** (Christian Bauer) | **GPL-2.0-or-later** (`src/SID.cpp`) | C++; `SID.cpp` 1262 + `SID_wave_tables.h` 4155 lines | `double` filter (`using filter_t = double`) | Per sample | 8 × 4096 × u16 = **64 KB** | IIR biquads for LP, BP, HP | None | Licence yes; nothing to take |
| robn/tinysid (Frodo's SID in fixed point) | `sid.c` GPL-2.0-or-later, but it needs Ivo van Poorten's fixed-point library, "Licensed under version 2 of the GPL" = **GPL-2.0-only** | C | Fixed point | Per sample | As Frodo | Frodo's biquad in 8.24 | None | **No** (the dependency) |
| **sidplay2** (Simon White) | **GPL-2.0-or-later** (`libsidplay/src/player.cpp`) | C++ | — | Uses reSID through `resid-builder` | — | — | — | Nothing of its own to take |
| **SIDKick-pico** (Carsten Dachsbacher) | Code **GPL-3.0-or-later**; PCB CC BY-NC-ND 4.0 (`LICENSE`; `Source/reSIDWrapper.h`) | C/C++; reSID 0.16 modified ("I strongly recommend to not work from this version", `Source/reSID16/SKpico_readme.txt`) | Integer | Per cycle: `sid16->clock(cyclesToEmulate)` | reSID 0.16's | reSID 0.16 plus `filterLUT6581[20 × 2048]` s16 = 80 KB in flash | `SAMPLE_INTERPOLATE` at 44.1 kHz | Licence yes; use upstream reSID instead |
| **SIDKick** (Teensy 4.1) | Code GPL-3.0-or-later; PCB CC BY-NC-SA 4.0 | reSID 0.16 or 1.0 | — | — | — | — | — | As above |
| **Teensy-reSID / AudioPlaySID** (Frank Bösing, 2015) | Wrapper **GPL-3.0-or-later** (`reSID.cpp`); reSID inside GPL-2.0-or-later | C++, reSID 0.16 | Integer | Per cycle: `sid.clock(delta_t, buf, 128)` with `SAMPLE_FAST` | 32 KB const | reSID 0.16, with the 6581 FC curve made a **const 2048 × s16 table (4 KB)** (`filter6581.h`) and the 8580 curve removed | Point sampling | Yes; the best fixed-point filter reference |
| **SIDPod** (RP2040, Henrik Enblom) | **No licence at repo level** | Uses Teensy-reSID | — | — | — | — | — | No |
| ESP32: **C64SidPlayer** (TomaszOp) | No licence (GitHub API: none) | reSID 0.16 or a "lightweight built-in engine" (README) | — | — | — | — | — | No |
| ESP32: esp32_tinysid_reference (Henrik Enblom) | No licence | tinySID | — | — | — | — | — | No |
| ESP32: SIDapticus | MIT software, but it drives **real** SID chips; no emulator | — | — | — | — | — | — | Not relevant |
| **AVR SID** (Christoph Haberer 2007; Arduino library by Mario Patino) | **GPL-2.0-or-later** (`SID.cpp` header) | C, 420 lines | 8/16-bit integer on ATmega8/168 | Per sample at **16 kHz** (`SAMPLEFREQ 16000L`); envelope at 1 kHz | None | **None**: "no real filter implemeted yet" | None | Yes; it shows the floor, nothing to take |
| SwinSID (Swinkels, ATmega88 asm; reconstruction by D. Mantione) | **No licence** | AVR asm | — | — | — | — | — | No |
| **MAME `mos6581`** | Wrapper BSD-3-Clause (Curt Coder). The sound is **reSIDfp** ("The actual sound generation is provided by the reSIDfp engine", `mos6581.cpp`), GPL-2.0-or-later | — | — | — | — | — | — | As reSIDfp. Older MAME had its own SIDplay-derived `sid.cpp` **[unverified]** |
| **ARMSID / ARM2SID** (Nobomi) | Firmware not published; only the configurator is open (nobomi/Arduino-ARMSID-configurator, MIT) | ARM MCU **[unverified]** | — | — | — | — | — | No |
| **FPGASID** | No published source found **[unverified]** | FPGA | — | — | — | — | — | No |

Sources, in table order:
- reSID 1.0: https://github.com/daglem/reSID (commit ef7873f, 2023-05-20), `src/COPYING` (GPL-2 text), file headers;
  `code/resid-1.0/wave.h` (`model_wave[2][8][1 << 12]`), `filter.h` lines 420-448 (`gain[16][1 << 16]`,
  `opamp_rev[1 << 16]`, `vcr_kVg[1 << 16]`), `sid.h` (`FIR_N = 125`).
- reSID 0.16: `code/teensy-resid-0.16/reSID/` (`NEWS`: "Changes in reSID version 0.16"; `filter.h` lines 450-473).
- reSIDfp: https://github.com/libsidplayfp/libresidfp `COPYING`, `src/Integrator6581.h` header,
  `src/FilterModelConfig.h` line 101, `src/WaveformCalculator.h` lines 36-44, `src/resample/SincResampler.cpp`.
- SIDLite: https://github.com/libsidplayfp/libsidplayfp `src/builders/sidlite-builder/sidlite/` (headers: "Based on
  cRSID lightweight RealSID by Hermit"; `README`); `code/sidlite/`.
- VICE: https://github.com/VICE-Team/svn-mirror `vice/src/sid/fastsid.c` (header; tables at lines 108-125;
  `vreal_t` filter tables at 264-266; `dofilter()` at 291-345). VICE resid: https://github.com/libsidplayfp/resid
  (`README`).
- cRSID 1.0: https://github.com/r-moeritz/crsid-by-hermit (`code/crsid-1.0/`). Table sizes counted from `SID.h`.
- cRSID 1.56: https://github.com/mdodkins/cRSID (commit fdcfcac, 2026-12-08); `README.txt` says "cRSID-1.56 by Hermit
  … Year 2025"; `code/crsid-1.56/Config.h`, `SincWindow.h` ("PartCount:6,PartLengths:256 -> Size:1536"),
  `SID_FilterCurves.h` ("for 246312 samplerate").
- tinySID: https://github.com/linuxunderground/tinysid (README; no licence). Rockbox:
  https://github.com/Rockbox/rockbox `lib/rbcodec/codecs/sid.c` at commit 022dfe7 (2020), the last tinySID version
  before Rockbox switched to cRSID in 70ce734 (2023-01-19). `code/tinysid-rockbox/`.
- jsSID (Hermit): the copy in https://github.com/demozoo/cowbell `cowbell/jssid.js` (lines 237, 355-361, 415-425);
  https://github.com/TheDeadFish/jsSID-CppPort (`jsSID.h` holds the WTFPL text; GitHub API: WTFPL).
- jsSID (Hohertz): https://github.com/jhohertz/jsSID `LICENSE.md`.
- dSID: https://github.com/tildearrow/furnace `src/engine/platform/sound/c64_d/` (`LICENSE`, `README.md`).
- websid: https://github.com/wothke/websid `src/filter.cpp` lines 1-25, `src/wavegenerator.cpp`.
- Frodo: https://github.com/cebix/frodo4 `src/SID.cpp` (header, line 37, lines 520-522), `src/SID_wave_tables.h`.
- robn/tinysid: https://github.com/robn/tinysid, headers of `sid.c` and `fixedpointmath.h`.
- sidplay2: https://github.com/cybern0id/sidplay2 (mirror of the SourceForge svn), `libsidplay/src/player.cpp`.
- SIDKick-pico: https://github.com/frntc/SIDKick-pico `LICENSE`, `README.md` ("based on an extended version of
  reSID 0.16"), `Source/reSIDWrapper.cc` lines 164 and 322, `Source/filterLUTs.h` line 29, `Source/SKpico.c`
  line 205. SIDKick: https://github.com/frntc/SIDKick `README.md`, `LICENSE`.
- Teensy-reSID: https://github.com/FrankBoesing/Teensy-reSID (commit 928f7b8, 2018-05-06), `reSID.cpp` lines 1-72,
  `reSID/filter.h` lines 25 and 194-198, `reSID/filter6581.h` (128 lines × 16 entries).
- SIDPod: https://github.com/henrikenblom/SIDPod README ("based on the SID emulator found in Teensy-reSID").
- ESP32: https://github.com/TomaszOp/C64SidPlayer README; https://github.com/henrikenblom/esp32_tinysid_reference;
  https://github.com/hankdraco/sidapticus README.
- AVR SID: https://github.com/cybernesto/sid-arduino-lib `SID.cpp` (header; line 195), `SID.h` line 32, `LICENSE`.
- SwinSID: https://github.com/dmantione/swinsid README (GitHub API: no licence).
- MAME: https://github.com/mamedev/mame `src/devices/sound/mos6581.cpp` lines 1-14 and 83-109; `3rdparty/residfp`.
- ARMSID, FPGASID: https://github.com/nobomi/Arduino-ARMSID-configurator (GitHub API: MIT);
  https://hackaday.com/2016/11/24/giving-the-world-a-better-sid ; https://c64-wiki.com/wiki/SID_replacement .
  Neither firmware's source was found, so "proprietary" is my reading **[unverified]**.

### 1.2 Notes on the ones that matter

**cRSID 1.0** (`code/crsid-1.0/SID.c`) is the closest existing thing to what we need.
- *Oscillator:* a 28-bit phase accumulator stepped once per sample by `freq × SampleClockRatio`. The ratio is
  `(985248 << 4) / samplerate` (`C64/C64.c` line 17 upstream).
- *Envelope:* `cRSID_emulateADSRs()` is clocked with the CPU's cycle count. It uses the real rate periods
  (9 … 31251) and the exponential period table (1, 30, 16, 8, 4, 2). It keeps the rate counter's 15-bit wrap, so the
  "ADSR delay bug" survives (`SID.c` lines 30-80). A sample-only engine adds `cycles_per_sample` instead: ≈41 at
  24 kHz, ≈22 at 44.1 kHz.
- *Noise:* the 23-bit LFSR with SID's taps (bits 22 and 17) and output bits 20, 18, 14, 11, 9, 5, 2, 0. It steps on
  a change of accumulator bit 24 of the 28-bit register, or once every sample when the step is larger than that
  period (lines 151-158).
- *Pulse and saw:* the pulse is a trapezoid. Its edge slope is `0xFFFFFFF / PhaseAccuStep`, and the pulse width is
  clamped to what the sample rate can show. The saw is an "asymmetric triangle" whose falling edge lasts about one
  sample (lines 172-198). The triangle is left alone, because it has no step. These are cheap per-sample
  band-limiting tricks, not BLEPs. Their two per-sample divisions can be hoisted into a per-note reciprocal.
- *Combined waveforms:* 4 tables × 4096 B, indexed by the top 12 bits. A one-pole whose coefficient depends on
  pitch smooths them (`combinedWF()`). On the 6581, bit 15 of the index is masked, except for pulse+tri.
- *Envelope DAC:* a 256-B `ADSR_DAC_6581` table for the 6581's nonlinear envelope DAC. The 8580 is linear.
- *Filter:* one two-integrator SVF per chip at fs:
  `hp = in + bp·R + lp; bp −= hp·C; lp += bp·C`, with C and R from 12-bit tables. C is `1 − exp(−2π f / fs)`. On
  the 6581, C comes through a model of the VCR FET with a 1.5 MΩ shunt (`resources/curvegen.c`). R = 1/Q is
  2^((4−r)/8) on the 8580, and 8/r (for r > 5) or 1.41 on the 6581. **6581 distortion:** `Cutoff += (FilterInput·105)
  >> 16` before the table lookup (line 249), so loud input raises the cutoff.
- *Output:* the $D418 volume is low-passed so volume writes do not click. Its high-passed part is mixed in as "digi"
  (lines 265-273).
- *Cost per chip per sample:* three voices of branches, one or two table reads, and one SVF of 3 multiplies.
  Tables: 2 × 2048 × u16 cutoff curves (one per model, at one sample rate) + 16 KB combined waveforms + 256 B
  envelope DAC ≈ 24.3 KB of flash **[estimate, from the array sizes]**. State: a few dozen bytes per voice.

**cRSID 1.56** (`code/crsid-1.56/`) keeps the same model and adds a high-quality path. Waveforms and filter run at
246 kHz (4 cycles per step), then a 6-lobe windowed-sinc decimator with a 1536-entry s16 window brings them down. For
one chip that is ~5-10× the per-sample work **[estimate]**. That is right for a desktop and wrong for six voices on
BR25.

**reSID 0.16 filter** (`code/teensy-resid-0.16/reSID/filter.h` lines 320-340 and 450-480):
```
// Vhp = Vbp/Q - Vlp - Vi;  dVbp = -w0*Vhp*dt;  dVlp = -w0*Vbp*dt;
sound_sample w0_delta_t = w0_ceil_dt * delta_t_flt >> 6;
dVbp = (w0_delta_t*Vhp >> 14);  dVlp = (w0_delta_t*Vbp >> 14);
Vbp -= dVbp;  Vlp -= dVlp;  Vhp = (Vbp*_1024_div_Q >> 10) - Vlp - Vi;
```
- This is a Chamberlin state-variable filter in fixed point.
- reSID steps it every cycle (the single-cycle clock) or every 8 cycles (`delta_t_flt = 8`, ≈123 kHz). For the
  8-cycle step it clamps w0 to 2π·4 kHz (`w0_max_dt`), because the integrator is not stable or accurate at a larger
  w0·dt (`filter.cc` lines 270-281).
- The cutoff map is a spline through measured points (`f0_points_6581`, `f0_points_8580` in `filter.cc`). The 6581
  curve runs from ~220 Hz to ~18 kHz; the 8580 is near linear up to ~12 kHz **[unverified, read off the point
  tables]**.
- Q is `1/(0.707 + res/15)`, stored as `_1024_div_Q` (`set_Q()`).
- The Teensy port turns the 6581 curve into `const short filter6581[2048]`, 4 KB in flash. That saves 16 KB of RAM
  (two `int[2048]`).

So "reSID's two-integrator model" (0.16, not 1.0) and "a Chamberlin SVF with a cutoff table" are the same structure.
They differ only in step size, cutoff curve and Q law. cRSID and tinySID run the same loop at the output rate.

**reSID 1.0 / reSIDfp** model the 6581 at circuit level: op-amp transfer functions inverted through 64 k tables,
the VCR's gate voltage and n·Ids term, and the integrator capacitor's charge, all at 1 MHz. This is the most
accurate 6581 filter in software. It needs megabytes of tables and per-cycle evaluation, so it is a reference for
behaviour (what the 6581 distortion does), not for porting.

**fastsid** filters each voice separately, on 8-bit signed I/O, in float (`dofilter()`). That is closer to "a filter
per voice" than the chip is, but coarser, and float.

**AVR SID** (Haberer) shows the floor: 16 kHz and 3 voices on an 8-bit AVR, with no filter, no combined waveforms,
and a 16-bit Galois LFSR instead of SID's 23-bit one (`SID.cpp` lines 143-157). It is "SID-like" and not much more.

### 1.3 Cost of per-cycle emulation on BR25

Platform facts from `pocket-drums/vendor/dsp.h` and `pocket-drums/NOTES.md`: no FPU and no 64-bit divide; 32-bit
divides are in hardware; 64-bit products are fine. The Bluetooth build runs at 192 MHz, and Bluetooth output takes
about 0.39 ms of each 1 ms block.

Six voices means two 3-voice chips at 985 248 Hz: about **1.97 M SID cycles/s**.
- **reSID single-cycle `clock()`:** 3 × (wave ~10 + envelope ~15) + filter ~20 + external filter ~10 + mix ~10
  ≈ **100-120 cycles per SID cycle** **[estimate]**. That is **≈200-240 M cycles/s**, more than the whole 192 MHz
  core. It is also the only mode that band-limits properly, because the FIR needs the 1 MHz stream, plus a 16 KB
  ring and 125 taps per output sample.
- **reSID `clock(delta_t)` with `SAMPLE_FAST`** (what Teensy-reSID does): one call per sample, the filter in 8-cycle
  steps (~5 iterations per 24 kHz sample), the envelope in rate-period steps. That is ≈250-400 cycles per chip per
  sample, so 2 chips × 24 kHz ≈ **12-19 M cycles/s, 6-20% of 96-192 MHz** **[estimate]**. Affordable, but it
  **point-samples** a 1 MHz waveform that is not band-limited, down to 24 kHz: the worst aliasing case.
  `research/zx-spectrum/engine.md` 3.4 measured point sampling at −14 to −25 dB of alias against the fundamental.
- **Data point:** SIDKick-pico runs two reSID 0.16 instances on an RP2040 clocked at 300 MHz
  (`set_sys_clock_pll(1500000000, 5, 1)`, `SKpico.c` line 205), with `SAMPLE_INTERPOLATE` at 44.1 kHz. The other
  core serves the C64 bus. I found no figure for the share of the core that reSID uses **[unverified]**.
- **RAM:** reSID 0.16 holds two `int[2048]` FC curves (16 KB) unless they are made const, as Teensy did. reSID 1.0
  builds 128 KB of waveforms and megabytes of filter tables. Neither fits "2-4 KB for the whole engine" without
  surgery.
- **Structure:** these are register-level 3-voice chips with **one shared filter**. We want 6 independent voices,
  each with its own envelope and probably its own filter. A port would have to split the chip anyway.

---

## 2. Methods compared

### 2.1 Waveforms and band-limiting at 24 kHz

| Method | Cost per voice per sample | Quality | Used by |
|---|---|---|---|
| Point-sample the ideal waveform | ~5-10 | Saw and pulse alias badly above ~1 kHz | tinySID, fastsid, AVR SID, reSID `SAMPLE_FAST` |
| cRSID's trapezoid pulse and one-sample saw reset | ~15-25 (divisions hoisted) | Clearly better; first-order, not a BLEP **[estimate]** | cRSID, jsSID, dSID, SIDLite |
| PolyBLEP on saw and pulse edges | ~10 per sample + ~15 per edge | Good for tones; well known from VA synths | None of the SID cores |
| BLEP ring (as in `Zx.c`) | ~60-90 per edge | Best; already built and measured for ZX | None of the SID cores |
| Oversample + FIR decimation | ×5-40 | Excellent | cRSID 1.56 HQ, reSID, reSIDfp |

- **Triangle:** needs no help. It has no steps, and its harmonics fall at 12 dB/octave.
- **Noise:** is white anyway. When the LFSR steps faster than fs, cRSID steps it once per sample (`SID.c` line 152).
  The cheap improvement is to average the output bits over the sample, as the ZX notes suggest for AY noise.
- **Combined waveforms** (saw+tri, pulse+saw, pulse+tri, pulse+saw+tri) come either from sampled tables or from a
  parametric bit-interaction model:
  - Sampled tables: reSID's 8 × 4 KB, measured per model.
  - Parametric model: jsSID, cRSID's generator, reSIDfp's `WaveformCalculator`, and SIDLite's `cw_tables.h`
    `createCombinedWF(bitmul, bitstrength, threshold)`. It can run offline in a Python script that writes
    4 × 4096 B per model, or 4 × 1024 B with a 10-bit index **[estimate]**.
  - Combined waveforms have steps too, so they alias. cRSID's pitch-dependent one-pole smoothing is the cheap fix.

### 2.2 Filter models

| Model | Character | Cost per filter per sample (pi32v2) | State / tables |
|---|---|---|---|
| reSID 1.0 / reSIDfp circuit model | The most accurate 6581: VCR distortion, bias, op-amp clipping | Hundreds of cycles × 1 MHz. **Out** | MB of tables |
| **Two-integrator SVF (Chamberlin form)**, as in reSID 0.16, cRSID and tinySID | The SID's own topology: 12 dB/oct LP, BP, HP and their sums (notch = LP+HP), resonance from the 1/Q DAC | 2 multiplies, ~5 adds and the mode mux ≈ **10-14 cycles** at fs; twice that when run twice per sample **[estimate]** | 8 B state. Cutoff table 2048 × u16 = 4 KB per model, or 64 entries with interpolation (130 B). 1/Q table 16 × u16 |
| SVF + 6581 extras | Adds cRSID's `cutoff += in·k` (louder = brighter, the 6581 "dirt") and a soft clip on BP/LP | +4-8 cycles: one table read, one clamp or a 256-B tanh lookup **[estimate]** | +256-512 B table |
| Zero-delay-feedback (TPT) SVF | Same topology; cutoff exact up to Nyquist, stable at any Q | ~20 cycles, plus coefficients once per block (one hardware divide per 1 ms block). Per-sample cutoff modulation needs a divide or a 2-D table | 12 B state |
| One-pole cascade (2 × 6 dB) | No resonance peak; only the 12 dB/oct slope | ~6-8 cycles | 4 B |

The SID filter is a 2-pole multimode filter with resonance (`research/sid/chip.md` section 6; reSID's model). A
one-pole cascade cannot resonate, and the resonant sweep is the sound people expect, so it is rejected. A 4-pole
ladder would have the wrong slope.

The Chamberlin form at 24 kHz has two problems:
1. **Cutoff warp and range.** f = 2 sin(π fc / fs) maps 12 kHz, the 8580's top, to fs/2 at 24 kHz. cRSID's
   `1 − exp(−2π fc / fs)` mapping saturates gently instead of blowing up, but it compresses the top of the sweep.
2. **Stability.** The loop is stable roughly while f < 2 − 1/Q, and much less accurate above fs/6 **[unverified;
   standard SVF analysis]**.

Running the SVF twice per output sample (48 kHz) fixes both, at about twice the cost. The in-progress
`pocket-drums/make-sid-tables.py` in this worktree already does this ("Chamberlin coefficients at twice the output
rate", `F_MAX = 0.94`). A ZDF SVF avoids the doubling, but then per-sample 6581 cutoff modulation needs a divide or
a 2-D table on every sample.

---

## 3. Saved source (GPL-3.0-compatible only)

All under `research/sid/code/`. Fetched 2026-12-16 with `git clone --depth 1` into empty scratch directories and
copied without `.git`, or with `curl` from raw.githubusercontent.com. None of it was built or run.

| Folder | Upstream | Licence file | What to read |
|---|---|---|---|
| `crsid-1.0/` | https://github.com/r-moeritz/crsid-by-hermit: `C64/SID.c`, `C64/SID.h`, `resources/curvegen.c`, `README.txt` | None upstream. The licence is the WTF-style statement in `README.txt` (credit Hermit) | All of `SID.c`: the whole per-sample engine in 276 lines |
| `crsid-1.56/` | https://github.com/mdodkins/cRSID: `libcRSID/C64/SID*.c`, `SID_CombiWaves.h`, `SID_FilterCurves.h`, `SincWindow.h`, `C64.h`, `Config.h`, `Optimize.h`, `tools/curvegen.c`, `README.txt` | As above (`README.txt`, `README-libcRSID.txt`) | `SID_OscWaves.c`, `SID_Outputs.c` (the filter and the HQ path), `curvegen.c` |
| `sidlite/` | libsidplayfp `src/builders/sidlite-builder/sidlite/` | `COPYING` (GPL-2); headers GPL-2.0-or-later | `cw_tables.h` (parametric combined waveforms), `Filter.cpp` |
| `tinysid-rockbox/` | Rockbox `lib/rbcodec/codecs/sid.c` at 022dfe7 | `COPYING` (Rockbox `docs/COPYING`, GPL-2); header GPL-2.0-or-later | The integer SVF in `synth_render()` |
| `resid-1.0/` | https://github.com/daglem/reSID `src/`: `wave.cc/.h`, `envelope.cc/.h`, `filter.h/.cc`, `dac.h`, `spline.h`, `voice.*`, `extfilt.h`, `siddefs.h.in`, the 8 `wave*.dat` | `COPYING` (GPL-2); headers GPL-2.0-or-later | `envelope.cc` (rate periods, exponential counter, the delay bug); `wave.h` (noise, combined waveforms). The `.dat` files are the measured combined waveforms, 4096 B each |
| `teensy-resid-0.16/` | https://github.com/FrankBoesing/Teensy-reSID: all of `reSID/`, plus `reSID.cpp/.h` | `reSID/COPYING` (GPL-2) for reSID. `LICENSE-GPL-3.0-wrapper` (GPL-3 text, copied from this repo's `LICENSE`) for the GPL-3.0-or-later wrapper | `reSID/filter.h` (the fixed-point two-integrator loop), `reSID/filter.cc` (the FC point tables), `filter6581.h` |
| `residfp-wavecalc/` | https://github.com/libsidplayfp/libresidfp `src/WaveformCalculator.{cpp,h}` | `COPYING` (GPL-2); headers GPL-2.0-or-later | The parametric combined-waveform model; run it offline |
| `vice-fastsid/` | VICE svn mirror `vice/src/sid/fastsid.{c,h}` | `COPYING` (VICE, GPL-2); header GPL-2.0-or-later | The per-voice filter (`dofilter()`) |
| `dsid/` | Furnace `src/engine/platform/sound/c64_d/` | `LICENSE` (MIT, DefleMask Team) | jsSID's behaviour in readable C (double) |
| `avr-sid-haberer/` | https://github.com/cybernesto/sid-arduino-lib: `SID.cpp/.h`, `readme.txt` | `LICENSE` (GPL-2); header GPL-2.0-or-later | The 8-bit floor; little to take |

Not saved:
- Not usable: websid (CC BY-NC-SA 4.0), Hohertz's jsSID (GPL-2 without "or later"), robn/tinysid (GPL-2.0-only
  dependency), and, for having no licence, the original tinySID, SIDPod, the ESP32 players and SwinSID.
- Usable, but too large or covered by what is saved: reSIDfp, the rest of reSID 1.0, SIDKick-pico, Frodo, sidplay2,
  VICE resid.

Before any code (as opposed to behaviour) goes into the firmware, add the credit to `LICENSING.md`:
- cRSID: "Hermit (Mihaly Horvath)".
- reSID: Dag Lem, GPL-2.0-or-later.
- SIDLite and reSIDfp: Leandro Nini, Antti Lankila, Dag Lem.

---

## 4. Recommendation

### 4.1 Write our own per-sample core; do not port per-cycle code

1. **Real band-limiting is too slow per cycle.** Per-cycle reSID with real band-limiting costs about
   **200-240 M cycles/s** for six voices **[estimate]**. That is more than the whole 192 MHz core, before Bluetooth
   (1.3).
2. **The affordable per-cycle mode sounds bad and does not fit.** Per-cycle reSID with `clock(delta_t)` point sampling
   fits the budget (6-20%), but it aliases as badly as point sampling can. It also brings 16-32 KB of tables, C++,
   and a register-level 3-voice chip with one shared filter.
3. **A small per-sample core already exists.** cRSID is per-sample, integer-only and small (276 lines plus tables),
   and its licence is permissive. SIDLite (GPL-2.0-or-later) is a tidy C++ restatement of it. Our core should take
   its behaviour, restructured as six independent voices:
   - ADSR periods and the exponential table
   - the 23-bit LFSR
   - the 6581 envelope DAC
   - the combined-waveform tables
   - the filter curves and the 6581 cutoff modulation
4. **Reuse the ZX band-limiting.** Use the per-voice BLEP ring of `Zx.c` (`research/zx-spectrum/engine.md` 3.3-3.4),
   or polyBLEP if cycles run short. A SID saw has one step per period and a pulse two, exactly like the AY square, so
   the same edge-time machinery applies.
   - The triangle needs nothing.
   - Noise gets output-bit averaging.
   - Combined waveforms get cRSID's pitch-dependent smoothing.
   - Caveat: when the filter comes after the BLEP, the BLEP has to sit in each voice before its filter, not in one
     shared output ring. `Zx.c` already keeps its voices separate this way.

### 4.2 Filter: a two-integrator SVF (Chamberlin) in Q15/Q16, 2× oversampled, with per-model cutoff tables

- **Topology:** reSID 0.16's loop, which is also cRSID's and tinySID's: `hp = in − lp − bp·(1/Q); bp += f·hp;
  lp += f·bp`. Modes LP, BP and HP and their sums, as SID's $D418 bits select them.
- **Cutoff tables:** from reSID 0.16's measured FC points (6581 and 8580, `filter.cc`) or cRSID's `curvegen.c`
  formulae. Write them offline as Chamberlin `f` in Q15 at 48 kHz: 2048 × u16 = 4 KB per model in flash, or 64-129
  points with linear interpolation (~130-260 B), which is what `make-sid-tables.py` does.
- **Q:** 16 entries per model. 8580: cRSID's 2^((4−r)/8). 6581: reSID's 1/(0.707 + r/15), or cRSID's 8/r.
- **6581 character, cheaply:**
  - (a) the higher floor and the threshold-shaped curve, from the table;
  - (b) cRSID's input-dependent cutoff shift, `idx += (in·105) >> 16`: one add and a clamp per sample;
  - (c) optionally, soft clipping of `bp`/`lp` through a 256-entry table, standing in for the op-amp saturation
    that reSID 1.0 and reSIDfp model.

  Together these should give most of the "dirty 6581" impression for a few cycles **[unverified by listening; A/B
  against reSIDfp renders]**.
- **Why not the others:** reSID 1.0's model is per-cycle and bound to its tables. A one-pole cascade has no
  resonance. A ZDF SVF is the upgrade if two SVF steps per sample cost too much, or alias audibly at high cutoff with
  high Q. It costs about as much as two Chamberlin steps, and per-sample cutoff modulation is harder in it.

### 4.3 Cycle estimate per output sample at 24 kHz [estimate, to be measured]

Same basis as `research/zx-spectrum/engine.md` 5.4: ~7 cycles per loop step, the hardware 32-bit divide kept out of
the loop, 64-bit products fine.

| Part (per voice per sample) | Cycles |
|---|---|
| Phase accumulator, waveform select, saw/tri/pulse value | 10-15 |
| PolyBLEP corrections (a compare per sample; ~15 more when an edge falls in the sample) | 8-15 |
| Noise (LFSR step on the clock bit's change, bit gather, averaging when faster than fs) | 0-15 (only when noise is on) |
| Combined-waveform lookup and smoothing | 0-10 (only when selected) |
| SID envelope: rate counter += 41, compare, exponential counter, 6581 DAC lookup | 12-18 |
| Wave × envelope, pan to L/R, route to filter or dry | 6-10 |
| **Voice subtotal** | **≈ 40-75** |
| SVF, 2 steps per sample, plus the 6581 cutoff shift and the soft clip | 25-40 |
| **Per voice, with its own filter** | **≈ 65-115** |

- **Six voices:** ≈ **390-690 cycles per sample**. × 24 000 = **9.4-16.6 M cycles/s**, which is **≈ 10-17% of
  96 MHz, or 5-9% of 192 MHz**.
- **Full BLEP instead of polyBLEP:** with the BLEP ring of `Zx.c`, add the edge cost from engine.md 5.4 (typically
  1-2%, at worst ~11% at 24 kHz).
- **RAM:** ~50-60 B per voice, ≈ 350 B for six. That covers phase, increment, pulse width, LFSR, envelope state, rate
  counter, BLEP/polyBLEP state, SVF state and coefficients, and pans. Add the block buffers and, if `Zx.c`'s BLEP is
  reused, its 32-word rings. That fits in 2-4 KB.
- **Tables:** the combined waveforms (4-16 KB) and the cutoff curves (0.3-8 KB) stay in flash. Whether BR25's flash
  reads are fast enough for per-sample lookups is **[unverified]**. Measure it, or move the hot tables (the cutoff
  curve and the envelope DAC) to FAST RAM.
- **For comparison:** a straight cRSID-style 3-voice chip with one shared filter at fs costs about half as much per
  voice. Two such chips would land at ~6-10% of 96 MHz, but with one filter per three voices **[estimate]**.

### 4.4 Open items
- **Filter A/B:** renders of our SVF (6581 and 8580 tables, with and without the cutoff shift and the soft clip)
  against reSIDfp (sidplayfp on the desktop), on sweeps at resonance 0, 8 and 15.
- **PolyBLEP vs BLEP:** polyBLEP against the `Zx.c` BLEP ring on a 2-4 kHz saw and pulse, measured the way
  `tools/zx-check.c` does.
- **Combined-waveform tables:** 4096 entries against 1024, by ear.
- **Measurements on BR25:** flash-read latency inside the 1 ms render loop, and the whole engine inside the
  Bluetooth build.
