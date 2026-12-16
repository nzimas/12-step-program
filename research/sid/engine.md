# SID engine: design and measurements (Sid.c)

What was built from chip.md, emulators.md, recipes.md and melody.md, and what was measured. **[estimate]** marks
arithmetic, everything else was measured with `tools/sid-check.c` or `tools/sid-render.cpp` on the Mac, or with
the JieLi pi32v2 compiler for sizes. Nothing here has run on the Pocket yet.

## 1. Choices

| Part | Choice | Why |
|---|---|---|
| Core | Our own per-sample core, six independent voices, one per track | Per-cycle reSID for six voices needs ~200 M cycles/s (emulators.md); per-sample cores alias unless band-limited |
| Oscillator | 32-bit phase at 24 kHz, read as 12-bit saw, triangle (MSB fold), pulse (12-bit width), noise (23-bit LFSR, taps 22/17, clocked by phase bit 28 = SID bit 19, output bits 20,18,14,11,9,5,2,0) | chip.md 2-3 |
| Combined waves | AND of the selected 12-bit outputs | Cheap. Real chips are quieter and smoother (reSID's tables are 4 KB each); see 4 |
| Band-limiting | Two-sample polyBLEP on every edge: wrap, pulse edge, sync reset, ring flip; the waveform is delayed one sample | ~40 cycles per edge [estimate], no tables, no 16-tap kernel |
| Ring / sync | A hidden modulator oscillator per voice, at a semitone offset, fine detune and its own glide | One SID voice per track has no neighbour to take |
| Envelope | SID rate table (9 ... 31251 cycles per step) per 1 ms block, decay/release divided by 1/2/4/8/16/30 below 93/54/26/14/6; interpolated per sample | Matches the datasheet within 3% (below). ADSR delay bug not emulated: every note resets the counter (a hard restart) |
| Filter | Per-voice Chamberlin SVF in Q15, two passes per output sample (48 kHz), LP/BP/HP/notch, states clamped to 16 bits | reSID 0.16 and cRSID use the same structure; 2x keeps it stable to ~7 kHz |
| 6581 | reSID 0.16's measured cutoff points (220 Hz floor, dead zone to 384, drop at 1024), Q 0.8-3, input soft knee by drive, sidlite's signal-dependent cutoff ("growl") | chip.md 6.2-6.6 |
| 8580 | Linear cutoff fc = 12500 (n+1)/2048 Hz, 1/Q = 2^((4-res)/8) | chip.md 6.2-6.3 |
| Chip per sound | 60% of filtered draws use the 6581 curve | Darker; the 8580 for clean resonance |
| Instruments | Wavetable (8 rows: waveform byte as $D404, note absolute/relative/scale degrees, loop), pulse sweep, filter glide and envelope/key follow, slide with an accelerating or slowing multiplier, bend, glide, delayed vibrato | GoatTracker's model (recipes.md 1.2) |
| Effect | The ZX echo, tempo-synced, at 12 kHz, darker damping, dotted and triplet times | Same RAM as ZX |
| Master | ZX's soft knee and 1-block look-ahead limiter at 29000 | Shared behaviour |

## 2. Families (Sid.c `drawPatch`)

| Track | Families |
|---|---|
| 1 kick | GoatTracker wavetable kick (P1), Hubbard linear-Hz slide (P2), filtered thud (P4), triangle sub drop at 4x |
| 2 snare | wavetable snare (P3), filtered snare in 4 modes (P4), clap with test-bit gaps (P7), ring-mod metal snare |
| 3 hat | noise hats closed/open/cymbal (P5), ring-mod metal hat (P8), test-bit glitch ticks (P11) |
| 4 perc | scale tom (P6), ring-mod bell (P8), sync sweep (P9), resonant drip, zap (P10) |
| 5 bass | filter-sweep pluck/growl (M3), PWM (M1), sync (M5), ring (M6), octave hop (M10), combined wave with kick body (M4/M8) |
| 6 lead | PWM with late vibrato and chiff (M1/M7), sync (M5), dark chord arp (M2, chord set of recipes.md 4.1), ring bell/pad (M6), filtered, combined pluck (M8) |

Melodic notes may bend in by a semitone (30%) or glide from the last note (M9). Loudness is trimmed per family
(`familyTrim`) so the loudest 20 ms over 16 draws sits at kick -12, snare -15, hat -19, perc -16, bass -14 and
lead -18 dB re full scale (`sid-check loud`).

## 3. Measurements

Aliasing, worst non-harmonic line below 10 kHz, dB re the fundamental (`sid-check`):

| Wave | 220 Hz | 440 Hz | 880 Hz | 1319 Hz |
|---|---|---|---|---|
| saw | -51.6 | -44.8 | -45.7 | -59.6 |
| pulse | -51.6 | -44.8 | -59.5 | -59.6 |
| triangle | -83.5 | -61.7 | -56.0 | -57.6 |
| saw+tri | -46.3 | -29.4 | -24.9 | -28.8 |
| sync saw (at the modulator's pitch) | -61.2 | -58.5 | -69.4 | -46.2 |
| naive saw at 880 Hz, for reference | | | -26.0 | |

Envelope against the datasheet: attack 3/25/70/253/1012/8089 ms at rates 0/3/6/9/12/15 (datasheet 2/24/68/250/1000/8000);
decay 5/71/202/748/2994/24030 ms (datasheet 6/72/204/750/3000/24000).

Filter, saw at 55 Hz, harmonic at 3520 Hz, dB re unfiltered: 8580 fc 256 -13.2, res 15 at fc 512 +6.6 (resonant
peak). 6581 fc 0 still passes 220 Hz at -1.9 dB (the floor); fc 1024 with res 15 peaks +5.3.

Motifs over 40 seeds per scale: 24-33% of joins under the suggested steps are semitones or tritones; no major
third on a strong step in the diatonic minor modes (a few in Phrygian dominant, double harmonic, Persian, which
contain one).

DC: whole-file means within +-20 of zero after the Q8 DC blocker and the settle-before-silence fix.

Sizes (pi32v2 clang -O3, Sid.c alone): .bss+.data 8218 B (ZX's Zx.c: 9666 B; Strike.c: 65315 B), code 26.4 KB
(ZX 19.0 KB; drawPatch is 12 KB), read-only tables 1.4 KB. Echo line 4096 B, voices 1200 B, patches 2 x 372 B.

Mac render: ~0.0005 ms per 1 ms block. **The Pocket's CPU has not been measured**; emulators.md estimates
65-115 cycles per voice per sample with the filter, 5-9% of 192 MHz [estimate]. Measure with `aud+`/`aud?`.

## 4. Open items

- CPU in the Bluetooth build on the device.
- Combined waveforms alias (-25 dB at 880 Hz for saw+tri) and are louder than a real chip's; reSID's 8 measured tables
  (`code/resid-1.0`, GPL-2.0-or-later) at 256 entries each would be 2 KB of RAM or a flash read per sample.
- Noise+other-wave LFSR lockup is not emulated (the LFSR keeps running).
- ADSR delay bug ("sexy start") is not emulated.
- Kit-level budgets of recipes.md 4 (at most 3 filtered tracks, 2 ring/sync) are not enforced; tracks draw on their own.
