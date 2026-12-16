# ZX Spectrum sound engine: research notes for a second 12-Step Program flavour

Groundwork for a ZX Spectrum flavour of 12-Step Program on the SMC-PAD Pocket (BR25, pi32v2, no FPU). It covers the AY/YM
chip, the 48K beeper, existing emulator code and its licences, how to get down to the output rate cheaply, and a
recommended engine design.

Conventions: every claim carries a source. **[unverified]** marks claims I could not confirm from a primary or
code source. **[estimate]** marks my own arithmetic, not a measurement. Code saved locally is under
`research/zx-spectrum/code/` (see section 4).

---

## 1. AY-3-8912 (ZX Spectrum 128) and YM2149

### 1.1 Clock and access

- The 128K/+2/+3 use a GI AY-3-8912. Its clock is **1.7734 MHz "(to 0.01%)"**, and the Z80A runs at 3.5469 MHz.
  Source: +3 manual, ch. 8 part 30, https://www.worldofspectrum.org/ZXSpectrum128+3Manual/chapter8pt30.html
- `OUT (0xFFFD)` selects a register, `IN (0xFFFD)` reads it, and `OUT (0xBFFD)` writes it. The +2A/+3 share the 128K's
  sound chip and timing. Source: https://worldofspectrum.org/faq/reference/128kreference.htm
- The 128K frame is 70908 T-states, and the "50 Hz" interrupt runs at 50.01 Hz. Players update the AY registers once
  per frame, so 50 Hz sets the granularity of tracker instruments. Source: same 128K reference page.
- Emulators use 1773400 Hz: aylet `AY_CLOCK 1773400` (https://sources.debian.org/src/aylet/0.5-3/sound.c) and libayemu
  `AYEMU_DEFAULT_CHIP_FREQ = 1773400` (https://github.com/asashnov/libayemu/blob/master/src/ay8912.c).
- Pentagon-type clones, the Melodik interface and the TC2068 run the AY at 1.75 MHz, per a search-result summary
  of https://scratchpad.fandom.com/wiki/AY-3-8912(a) (the page itself returned HTTP 402). **[unverified]**
- The 8912 is the 8910 in a 28-pin package with I/O port B unconnected. Source:
  https://en.wikipedia.org/wiki/General_Instrument_AY-3-8910

### 1.2 Registers

Source for the layout: +3 manual (link above). Masks are from emu2149 `regmsk[]`
(`code/emu2149/emu2149.c`).

| Reg | Function | Bits |
|---|---|---|
| R0/R1 | Channel A tone period, fine/coarse | 8 + 4 = 12-bit TP |
| R2/R3 | Channel B tone period | 12-bit |
| R4/R5 | Channel C tone period | 12-bit |
| R6 | Noise period NP | 5-bit |
| R7 | Mixer, **active low**: b0-2 tone A/B/C off, b3-5 noise A/B/C off, b6 I/O port A direction | 6 + 1 |
| R8/R9/R10 | Channel A/B/C amplitude: b0-3 level, b4 M = use envelope | 5 |
| R11/R12 | Envelope period EP, fine/coarse | 16-bit |
| R13 | Envelope shape: b3 Continue, b2 Attack, b1 Alternate, b0 Hold | 4 |
| R14(/R15) | I/O port(s). On the 128K the port drives RS232/MIDI/AUX | 8 |

The +3 manual misprints R7 bit 3 as "Channel C noise". It is channel A (emu2149 `nmask[0] = val & 8`).

### 1.3 Generators

All three generators count *up* to the period (">= period"), not down as the datasheet says, and period 0 acts as
period 1 for tone and noise. Source: MAME `ay8910.cpp` header comment, by Couriersud
(`code/mame-ay8910/ay8910.cpp`, https://github.com/mamedev/mame/blob/master/src/devices/sound/ay8910.cpp).

- **Tone**: f = clock / (16 × TP), TP = 1..4095. On the 128K that is 110.84 kHz / TP, from 27 Hz to 55 kHz in theory
  (the +3 manual says "27Hz to 11KHz"). ayumi and MAME implement this as a counter at clock/8 that flips a square at
  50% duty. Sources: ayumi `update_tone`, mixer step `clock_rate / (sr * 8 * DECIMATE_FACTOR)`
  (`code/ayumi/ayumi.c`). The tone is always 50% duty, and there is no duty control on the AY-3-891x (MAME only adds
  duty for the AY8930's expanded mode).
- **Noise**: a 17-bit LFSR, clocked at clock / (16 × NP). The noise frequency comes from "counting down the input
  clock by 16, then by … the 5-bit Noise Period", per a CPC wiki quote in search results; cpcwiki.eu/index.php/PSG
  returned 403 to my fetch.
  - **Exact LFSR** (MAME, "verified on AY-3-8910 and YM2149 chips"):
    `rng = (rng >> 1) | (((rng ^ (rng >> 3)) & 1) << 16);` with output `rng & 1`. The input is bit0 XOR bit3.
    Source: MAME `ay8910.h` `noise_rng_tick()` (`code/mame-ay8910/ay8910.h`). ayumi does the same, starting from
    `noise = 1` (`code/ayumi/ayumi.c`).
  - In MAME and ayumi the LFSR shifts on every *second* prescaler event (MAME `m_prescale_noise`, ayumi
    `noise_period << 1` at clock/8). That gives clock/(16·NP).
  - Older code disagrees. aylet (2001) says the input is "bit 0 XOR bit 2", based on old MAME
    (https://sources.debian.org/src/aylet/0.5-3/sound.c). emu2149 uses a Galois form
    `if (seed & 1) seed ^= 0x24000; seed >>= 1;`. libayemu uses `(seed>>16 ^ seed>>13) & 1`. I believe both describe the
    same x^17+x^14+1 polynomial as MAME, but I have not checked that the sequences match. **[unverified]**
- **Envelope**: one per chip, 16 shapes, period EP (16-bit). On the AY one ramp has 16 levels and lasts
  256 × EP / clock. On the YM it has 32 levels, "twice the steps, happening twice as fast", in the same time. Sources:
  MAME header comment; Wikipedia AY-3-8910. ayumi models both with 32 levels stepped every EP ticks of clock/8,
  using a paired DAC table for the AY.
  - Period 0: ayumi treats EP=0 as 1. MAME says "period = 0 is half as period = 1" for the envelope. The two disagree.
  - **Writing R13 restarts the envelope** at the start of segment 0 (ayumi `ayumi_set_envelope_shape`, emu2149 `case 13`).
    Drum hits rely on this.
  - Shapes, from the MAME header comment:

    | C At Al H | shape |
    |---|---|
    | 0 0 x x | `\___` (0-3) |
    | 0 1 x x | `/___` (4-7) |
    | 1 0 0 0 | `\\\\` (8) |
    | 1 0 0 1 | `\___` (9) |
    | 1 0 1 0 | `\/\/` (10) |
    | 1 0 1 1 | `\‾‾‾` (11) |
    | 1 1 0 0 | `////` (12) |
    | 1 1 0 1 | `/‾‾‾` (13) |
    | 1 1 1 0 | `/\/\` (14) |
    | 1 1 1 1 | `/___` (15) |

    ayumi encodes the same thing as two segments per shape (`Envelopes[16][2]` of slide_up, slide_down, hold_top and
    hold_bottom).
  - Short EP turns the envelope into an audio-rate saw or triangle (the "buzzer" bass). Because the envelope is shared
    per chip, only one channel at a time can have its own envelope pitch. Source: Furnace envelope guide, via search
    summary (https://www.mintlify.com/tildearrow/furnace/guides/envelopes). **[unverified wording]**

### 1.4 Mixer

Per channel: `out = (tone | tone_disable) & (noise | noise_disable)`, then `level = M ? env : vol`, then the DAC.
"if both tone and noise are disabled, the output is 1, not 0, and can be modulated changing the volume". This is how
AY "digidrums" and samples are played: the CPU writes the 4-bit volume register at a high rate. Source: MAME
`sound_stream_update` comment. ayumi computes `out *= e_on ? envelope : volume*2+1` and then indexes the DAC.

### 1.5 DAC volume tables (logarithmic)

**AY-3-8910/12, 16 levels.** ayumi's table, normalised to 1.0 and stored as pairs in a 32-entry table
(`code/ayumi/ayumi.c`, MIT):

```
level: 0     1        2        3        4        5        6        7
       0.0   0.00999  0.01445  0.02106  0.03070  0.04555  0.06450  0.10736
level: 8        9        10       11       12       13       14       15
       0.12659  0.20499  0.29221  0.37284  0.49253  0.63532  0.80558  1.0
Q15:   0, 327, 473, 690, 1006, 1492, 2113, 3518, 4148, 6717, 9575, 12217, 16139, 20818, 26397, 32767
dB:    -inf, -40.0, -36.8, -33.5, -30.3, -26.8, -23.8, -19.4, -18.0, -13.8, -10.7, -8.6, -6.2, -3.9, -1.9, 0
```
(The Q15 and dB rows are my conversions of ayumi's doubles.) The curve is about 2-4 dB per step near the top and not
monotone in step size: 7 to 8 is only 1.4 dB. That matches measured chips, not an ideal log law.

Other AY tables, for comparison:
- Fuse/aylet table, from Matthew Westcott's Dec 2001 measurements, "adjusted" and scaled to 0..0xFFFF:
  `0000 0385 053D 0770 0AD7 0FD5 15B0 230C 2B4C 43C1 5A4B 732F 9204 AFF1 D921 FFFF`.
  Sources: https://sources.debian.org/src/aylet/0.5-3/sound.c; Fuse `sound.c`
  (https://github.com/speccytools/fuse/blob/master/sound.c). Both are GPL-2.0-or-later, so either may be used in
  12-Step Program (GPL-3.0-only). The engine uses ayumi's table.
- The raw Westcott voltages (channel C, levels 0 to 15: 1.147, 1.162, 1.169, 1.178, 1.192, 1.213, 1.238, 1.299, 1.336,
  1.457, 1.573, 1.707, 1.882, 2.06, 2.32, 2.58 V). He put them "in the public domain". They are quoted in MAME
  `ay8910.cpp`. MAME's ZX model fits resistor values to them.
- emu2149's AY table (MIT, 8-bit, paired):
  `00 00 03 03 04 04 06 06 09 09 0D 0D 12 12 1D 1D 22 22 37 37 4D 4D 62 62 82 82 A6 A6 D0 D0 FF FF`
  (`code/emu2149/emu2149.c`).

**YM2149, 32 levels.** ayumi's table:
```
0.0, 0.0, 0.004654, 0.007721, 0.010956, 0.013962, 0.016999, 0.020020,
0.024369, 0.029694, 0.035065, 0.040391, 0.048539, 0.058335, 0.068055, 0.077775,
0.092515, 0.111086, 0.129747, 0.148486, 0.176669, 0.211551, 0.246387, 0.281102,
0.333730, 0.400427, 0.467384, 0.534432, 0.635172, 0.758007, 0.879927, 1.0
Q15: 0,0,152,253,359,457,557,656,798,973,1149,1323,1590,1911,2230,2548,
     3031,3640,4251,4865,5789,6932,8073,9211,10935,13121,15315,17512,20813,24838,28833,32767
```
On the YM a fixed 4-bit volume v maps to entry 2v+1 (ayumi `volume * 2 + 1`). The envelope uses all 32 entries.
emu2149's 8-bit YM table:
`00 01 01 02 02 03 03 04 05 06 07 09 0B 0D 0F 12 16 1A 1F 25 2D 35 3F 4C 5A 6A 7F 97 B4 D6 FF FF`.

libayemu also has "Lion17" and "Hacker KAY" AY/YM tables, marked "(c) by V_Soft and Lion 17" and "(c) by Hacker
KAY" (https://github.com/asashnov/libayemu/blob/master/src/ay8912.c). libayemu's licence is usable (see 3.1), but those
tables carry third-party copyright lines of unclear standing, so they are not copied.

### 1.6 YM2149 vs AY-3-891x

| | AY-3-8910/12 | YM2149 |
|---|---|---|
| Envelope | 16 steps | 32 steps, twice the step rate, same ramp time (MAME header; Wikipedia) |
| DAC | 16 levels | 32 levels (envelope); fixed volume uses 2v+1 (ayumi) |
| Clock divider | none | pin 26 (SEL) low halves the master clock; internal pull-up (Wikipedia; emu2149 `PSG_setClockDivider`) |
| DC at volume 0 | AY "fixed volume 0 = channel off"; offset only with the envelope (MAME) | ~2 V DC offset on all outputs (MAME, "confirmed by measurements") |
| Noise LFSR | bit0 ^ bit3, 17-bit | same ("verified on AY-3-8910 and YM2149", MAME) |

For us the difference is two DAC tables and envelope resolution. Both are cheap to offer as a kit-wide "AY / YM" switch.

### 1.7 Output and stereo layouts

- The original 128K/+2/+3 output the AY in **mono** (through the TV and the sound socket). I found no primary source
  stating this. The +3 manual page above does not cover the output stage. **[unverified, widely assumed]**
- Stereo comes from add-ons, clones and emulators. In Fuse's code, **ACB** puts A left, C centre (to both buffers), B
  right. **ABC** puts A left, B centre, C right (`sound.c`, `SOUND_STEREO_AY_ACB / _ABC`). aylet has the same two
  modes, with ACB as its default.
- Regions: ACB was used in Czechoslovakia and ABC in the former USSR (Pentagon and others), per the search summary
  of scratchpad.fandom. **[unverified]**
- Two chips ("TurboSound", 6 channels) existed on the Spectrum, and Ay_Emul plays "two ordinary sound chips onboard"
  in TS mode (http://bulba.untergrund.net/emulator_e.htm). The ZX Spectrum Next has three AYs, each switchable between
  ABC/ACB and mono (https://kliveide.net/en/book/17-ay/, a placeholder chapter with register notes only).

---

## 2. The 48K beeper (1-bit)

### 2.1 Hardware
- Port 0xFE: bits 0-2 set the border, "a zero in bit 3 activates the MIC output, whilst a one in bit 4 activates the EAR
  output and the internal speaker". The 48K frame is 69888 T-states, and the interrupt runs at 50.08 Hz.
  Source: https://worldofspectrum.org/faq/reference/48kreference.htm
- There is no timer, no volume and no mixer. Everything comes from Z80 timing loops that toggle one bit. Music engines
  run a fixed-length core loop. utz's engines quote their rates: Pindsvin "runs at 11986.3 Hz (292t loop)", Velvet
  "14583 Hz (240 cycles per core loop)". Sources: `utz82/ZX-Spectrum-1-Bit-Routines` `pindsvin/README.md` and
  `velvet/README.md`, https://github.com/utz82/ZX-Spectrum-1-Bit-Routines (BSD-3; archived, now on Codeberg).

### 2.2 Multichannel techniques (from utz's readmes, same repo)
- **Pulse interleaving** (time division): the loop outputs each channel's bit in turn within one loop. Duty and the
  output order set relative volume. Archie "uses the pulse interleaving technique to create 5 tone channels". Ant
  Attack is "probably the first game on the Speccy to use pulse interleaving" (`anteater/readme.txt`). Tritone FX gives
  channel loudness as 40% / 32% / 28% (`tritonefx/readme.txt`).
- **Pin pulse / PFM** (pulse frequency modulation): each channel emits very short, fixed-width pulses at its
  frequency, so many channels can be ORed together without one masking another. Octode, ZX-7 and nanobeep work this
  way. Octode 2k16 has "8 channels with square wave sound … 3 interrupting click drums"; the original Octode is "by
  Shiru in 2011" (`octode2k16/readme.txt`). Accumulating PFM is credited to introspec (`pindsvin/README.md`).
- **Squeeker** method (Zilogat0r), short pulses with configurable width (`pindsvin`, `beepertoy`).
- **Phaser**: two oscillators per channel combined by XOR/OR/AND, invented by Shiru (`phaserX/readme.txt`).
- Engines named in the brief:
  - **Tritone**: Shiru, 03/2011, 3 tone channels with variable duty (`tritonefx/readme.txt`), "eight duties, from the
    nessy 50% tone to a more speccy 8%" plus a drum channel (https://battleofthebits.com/lyceum/View/Tritone).
  - **Octode**: 8 channels at an 8% duty plus a drum channel with "half-a-dozen sounds"
    (https://battleofthebits.com/lyceum/View/Octode).
  - **ZX-7**: as many tone channels as Octode, no drums, per a search summary of the BotB 1tracker page
    (https://battleofthebits.com/lyceum/View/1tracker). **[unverified]**
  - **Savage**: 2 square channels plus a drum channel with 5 effects. **QChan**: 4 channels, a "four-channel version of
    Special FX". Source: https://battleofthebits.com/lyceum/View/Beepola. Authors and years for Savage, QChan and ZX-7
    are **[unverified]**.

### 2.3 Beeper drums
- **Click drums** interrupt the tone loop: the music stops for a few ms while a drum routine runs, and then resumes.
  Tritone's drums "don't exceed 8 ms" (BotB Tritone). utz's reusable click drums (BSD-3, saved in
  `code/utz-click-drums/`):
  - `kick.asm`: "3-bit volume control and configurable 8-bit start pitch, 3-bit sweep speed, and 4 different decay
    modes". The decay modes are none, linear, linear ×2 and exponential (`srl e`). Pitch comes from a 16-bit
    accumulator (`add hl,de`) whose carry triggers a sweep (`srl d`, so the pitch halves).
  - `noise.asm`: a PRNG (`add hl,de; rlc h; inc d`, "el cheapo PRNG with improvements by Shiru") resampled at an 8-bit
    "pitch" rate.
  - **Volume on a 1-bit pin**: within each 112-cycle loop the routine writes the port several times
    (`out (#fe),a; rrca; out (#fe),a; rrca`). Bits 4-6 of a 3-bit-volume mask set how long the pin stays high, which
    makes it PWM at the loop rate (~31 kHz at 3.5 MHz / 112) **[estimate]**.
  - `pwm/drum.asm`: "8-bit PWM sample playback with 3-bit volume". `ud.asm`: noise plus kick, mixed.

### 2.4 Is a 1-bit voice worth offering? Yes, as a colour, and it is nearly free.
The beeper sound comes from three cheap traits, all reusable in the AY engine below:
1. One amplitude level, with duty or pin width standing in for volume.
2. Thin pulses: duties down to ~8%, or fixed-width PFM pins, so several channels ORed onto one pin.
3. Time quantisation to the engine's core-loop rate (~12-15 kHz). That gives a hard, aliased, "grainy" edge.

A "Beeper" voice mode can share the AY voice's tone accumulator and BLEP output. It adds a duty value, an OR-of-2
oscillators option (Phaser/Squeeker), and edge quantisation to a selectable loop rate (8-16 kHz). Click drums are just
utz-style recipes: a swept pulse train with linear or exponential decay, or PRNG noise gated by PWM volume. Cost is
about 20-30 bytes of state and a few branches per sample. **[estimate]**

---

## 3. Existing emulator code

### 3.1 Candidates

**Licence rule.** 12-Step Program is GPL-3.0-only (`LICENSE`, SPDX headers). Code under GPL-3.0, GPL-2.0-or-later,
LGPL (any version with "or later", and LGPL-2.1 itself) or a permissive licence may be used, with credit in
`LICENSING.md`. GPL-2.0-only code and code with no licence may not. An earlier version of these notes treated the
project as MIT and ruled out all GPL and LGPL code; that was wrong. Licences below were checked on 2026-12-16 against
the file headers and licence files.

| Project | Licence | Size | Arithmetic | Band-limiting / resampling | Fit for 96 MHz, no FPU, few KB |
|---|---|---|---|---|---|
| **ayumi** (Peter Sovietov) https://github.com/true-grue/ayumi | **MIT** | `ayumi.c` 338 lines | `double` throughout | Mixer at clock/8; cubic interpolation to 8·fs; **192-tap symmetric FIR, decimate by 8**; 1024-sample moving-average DC filter | Reference quality, the best model to copy *behaviour* from. Not usable as-is: double maths, about 3 KB of FIR history (2×384 doubles) and 16 KB of DC filter |
| **emu2149** (Mitsutaka Okazaki) https://github.com/digital-sound-antiques/emu2149 | **MIT** | 420 lines | Integer (one `double` at setup) | Quality 0: point sampling. Quality 1: steps at clock/8 and averages pairs ("alias noise cannot be completely eliminated"). README recommends running at clock/8 and resampling externally. It mutes tones above Nyquist | Good integer reference for registers and envelope; state ~100 B. Needs a better output stage |
| **MAME ay8910.cpp** (Couriersud) https://github.com/mamedev/mame/blob/master/src/devices/sound/ay8910.cpp | **BSD-3-Clause** (file header) | 1689 + 415 lines, C++ | Integer core; resistor-network DAC model in `double` at init | Runs at the chip rate; MAME's stream system resamples | The most authoritative behaviour notes (LFSR, count-up, mixer, YM DC, envelope period 0). C++ framework code, so mine it, don't port it |
| **pico-zxspectrum** `ZxSpectrumAy.h` (fruit-bat) https://github.com/fruit-bat/pico-zxspectrum | **MIT** (SPDX header, repo LICENSE) | 236 lines | Integer, 32-bit accumulators | None: point sampling, uses an RP2040 multiply intrinsic | Proves a tiny integer AY on a Cortex-M0+. Aliases. **Provenance flag**: its `SNDR_VOL_AY_S` tables say "See https://github.com/retrofw/speccy" (Unreal Speccy Portable, licence NOASSERTION on GitHub), so don't copy the tables from it |
| **SoundCortex PSG.c** (Takashi Toyoshima) https://github.com/toyoshim/SoundCortex | **BSD-3** (file header) | 173 lines plus an ASM update | Integer | Point sampling; **no envelope** ("TODO: support envelope") | Shows the minimum for MCU firmware (LPC810/STM32F0). Too incomplete to port |
| libayemu (Sashnov) https://github.com/asashnov/libayemu | **LGPL-2.0-or-later** by the header of `include/ayemu.h`. `ay8912.c` has no header, and the repo's `COPYING` holds the GPL-2.0 text. Usable on the header's terms | `ay8912.c` 497 lines | Integer | Box-car: sums `clock/fs/8` ticks per sample | Usable, but box-car aliases far more than our BLEP; nothing to take |
| Fuse `sound.c` https://github.com/speccytools/fuse | **GPL-2.0-or-later** (file header) | 747 lines | Integer | Steps every 16 AY clocks for every channel, then **Blip_Buffer** | Usable. The per-tick loop (110 kHz × channels) is far too slow for BR25; its envelope and LFSR match ours |
| Blip_Buffer (Shay Green, "blargg"), as in GME and Fuse's `sound/blipbuffer.c` | **LGPL-2.1-or-later** (file headers) | 617 lines (Fuse's C port) | Integer at run time; kernel built with `double` at init | Band-limited steps, 64 phases, width 8 to 16, treble EQ, bass high-pass | Usable. Same method as `Zx.c` (16 taps × 32 phases, leaky integrator). Measured: more phases change nothing (see 3.4), and its widest kernel equals ours. Its buffer is one shared mono stream, where we need six panned voices and stems. Not adopted |
| Game_Music_Emu `Ay_Apu` https://github.com/libgme/game-music-emu | **LGPL-2.1-or-later** (file header) | 405 lines, C++ | Integer | Blip_Buffer; edge-driven like ours | Usable. One behaviour adopted: a tone above the output's Nyquist sounds at about 60% of its level (its comment), not full level (see 3.4). Its idealised 3 dB/step volume table is less faithful than ayumi's |
| ZEsarUX `src/soundchips/ay38912.c` https://github.com/chernandezba/zesarux | **GPL-3.0-or-later** (file header) | 1614 lines | Integer | Oscillators read from a sine table at the output rate; no band-limiting | Usable, but less faithful (sine, not square) and aliases; nothing to take |
| aylet 0.5 https://sources.debian.org/src/aylet/0.5-3/sound.c | **GPL-2.0-or-later** (`main.c` header; `sound.c` says "See main.c") | 770 lines | Integer | Per-tick stepping; an edge inside a sample is weighted linearly (`AY_GET_SUBVAL`), a first-order box-car | Usable; Fuse's AY code descends from it. Aliases more than BLEP; nothing to take |
| Ay_Emul (S. V. Bulba) http://bulba.untergrund.net/emulator_e.htm | Source published, but no licence found ("don't forget to credit the author"): **not usable** | Pascal | — | — | Link only |
| jt49 (Jotego) https://github.com/jotego/jt49 | Verilog; licence not checked (GPL-3 **[unverified]**) | — | HDL | — | Reference only |
| devfred78/ay8910 https://github.com/devfred78/ay8910 | MIT wrapper (Python) around MAME/Caprice32 cores | — | — | — | Not embedded C |

I found no small, fixed-point, *band-limited* AY core for an MCU under any usable licence. The embedded ones
(pico-zxspectrum, SoundCortex) all point-sample.

### 3.2 Recommendation: write our own minimal fixed-point core

Write it ourselves, modelled on ayumi's and MAME's behaviour, with the MIT tables from ayumi. Reasons:
1. Every permissive candidate fails on at least one hard constraint. ayumi needs double maths and about 20 KB of
   filters. emu2149, pico and SoundCortex alias, and SoundCortex has no envelope. MAME is C++ framework code.
2. The chip is small. Tone, noise, envelope and the mixer come to about 150 lines of C, and the behaviour is fully
   pinned down by the sources above. The cost and quality problem is entirely the output stage. That stage is BLEP
   synthesis. Blip_Buffer is usable, but it mixes into one shared stream and is C++ (or a 617-line C port); a
   per-voice 16-tap ring is shorter and fits six panned voices with stems.
3. We do not want a register-level chip. We want 6 independent AY-style voices (section 5), each with its own noise and
   envelope, plus a beeper mode. None of the cores is structured that way.
4. Licences: the ayumi DAC table is MIT (credit Peter Sovietov). GPL-2.0-or-later and LGPL code may be used too,
   with credit in `LICENSING.md`. Keep `LICENSES/` up to date.

### 3.3 Downsampling cheaply without nasty aliasing

The AY's square, noise and envelope outputs are piecewise constant. The output changes only at discrete edges, and
the internal tick rate is 110.8 kHz (clock/16) or 221.7 kHz (clock/8). Options, from cheapest to best:

| Method | Cost | Quality | Used by |
|---|---|---|---|
| Point sampling | ~0 | Bad: high notes and fast noise fold into inharmonic tones | pico-zxspectrum, SoundCortex, emu2149 q0 |
| Box-car (count high ticks per sample) | ∝ ticks (2.5-5 per sample per generator) | First-order sinc; images only ~13 dB down (sinc's first sidelobe) **[estimate]** | libayemu, emu2149 q1 (2-tap) |
| Oversample, then FIR decimation | 8× interpolation plus 192 taps per channel per sample | Excellent | ayumi |
| **BLEP / band-limited impulse** | ∝ *edges*, not ticks | Very good; set by kernel length | Fuse/GME (Blip_Buffer) |
| PolyBLEP (2-sample polynomial residual) | ~10-15 cycles per edge per channel | Good for tones; weaker than a real BLEP | — |

**Recommended: a band-limited-impulse buffer (Blip_Buffer's idea, our own code)**
- Each voice keeps its current output level `y` (DAC value × on/off). When `y` changes at fractional time `t` inside
  the block, add `Δ = y_new − y_old`, scaled by the voice's pan gains, into an accumulation buffer `acc[L/R][n + k]`,
  `k = 0..K−1`, weighted by `kernel[phase(t)][k]`.
- The kernel is the *band-limited impulse* (a windowed sinc). The buffer holds derivatives, so the output is a running
  sum: `s += acc[n]; out[n] = s`. Make that integrator leaky (`s -= s >> 9` or so) and it removes the AY's large DC
  offset for free (a ~14 Hz high-pass at 44.1 kHz **[estimate]**). No separate DC filter is needed, which avoids
  ayumi's 16 KB moving average.
- Kernel size: K = 16 taps × 16-32 sub-sample phases, int16 Q14. That is 512-1024 B of const table in flash or the FAST
  RAM section. Cutoff ~0.45·fs, Kaiser or Blackman window. Generate it offline with a script; it is never computed
  on the device.
- Fractional edge time: use a per-voice 32-bit phase accumulator at the output rate. On a wrap, the overshoot
  divided by the increment gives the sub-sample position. Do that division once per period change (reciprocal held
  in Q16), not per edge. The repo notes say "32-bit divides are in hardware" and "64-bit products are fine"
  (`pocket-drums/vendor/dsp.h`).
- **Noise faster than fs/2** (NP small, up to 110.8 k shifts/s): don't BLEP every bit. Average the LFSR bit over the
  output sample (box-car over the 2-5 shifts) and emit one Δ per sample. White-ish noise aliases into white-ish
  noise, so the box-car is inaudible there, and it caps noise edges at fs per voice. **[reasoned, not listened]**
- Envelope steps are Δs too, emitted only while the voice's bit is high.
- **Beeper mode**: snap edge times to the emulated loop grid (e.g. 1/12 kHz) before they enter the BLEP. That
  restores the beeper's grain on purpose, and the result is still band-limited at our output rate.

The engine is rate-agnostic: increments derive from `fs`. The current firmware renders at **24 kHz** and resamples to
44.1 kHz for A2DP with Catmull-Rom. USB audio is "an eight-channel, 24 kHz" stream (`pocket-drums/NOTES.md`). Rendering
at 24 kHz with a BLEP cutoff of ~10.8 kHz keeps USB per-track outputs working and halves the per-sample cost. Rendering
at 44.1 kHz keeps more of the AY's top end. Pick by listening; both fit the budget below.

---

### 3.4 The GPL and LGPL cores against `Zx.c` (re-evaluated 2026-12-16)

Measured with `tools/zx-check.c`: worst alias against the fundamental of a square tone at 24 kHz.

| TP (Hz) | `Zx.c` BLEP, whole band | `Zx.c` BLEP, below 10 kHz | point sampling, below 10 kHz |
|---|---|---|---|
| 120 (924) | −33.8 | −70.0 | −24.6 |
| 60 (1847) | −40.4 | −79.9 | −19.1 |
| 40 (2771) | −61.2 | −66.2 | −16.9 |
| 30 (3695) | −62.7 | −62.7 | −14.0 |
| 24 (4618) | −57.2 | −60.3 | −14.0 |

The whole-band worst cases are harmonics folding into the kernel's transition band, at 11-12 kHz. Rebuilding the
kernel with 64 or 128 phases, as Blip_Buffer uses 64, changed no figure by more than 0.1 dB, so phase resolution is not
the limit and the extra 1-3 KB of RAM buys nothing. Blip_Buffer's widest kernel is 16 taps, the same as ours.

- **Blip_Buffer** (LGPL-2.1+): same method; no measurable gain; one shared stream, where `Zx.c` keeps six voices
  with their own pans and stems in 32-word rings. Not adopted.
- **GME `Ay_Apu`** (LGPL-2.1+): edge-driven like `Zx.c`, envelope and noise periods agree (16 AY clocks per step),
  period 0 treated as 1 as in `Zx.c`. Adopted one behaviour, not code: a tone above the output's Nyquist
  now sounds at 5/8 of its level, after GME's note that it "should attenuate output to about 60%"; `Zx.c` used to hold
  it at full level. No drawn recipe reaches such a tone; it matters when a hit lock's crush clears a hat's low period
  bits. **[unverified]** on hardware: the 60% figure is GME's.
- **Fuse** (GPL-2.0+) and **aylet** (GPL-2.0+): step every 16 AY clocks per channel; too slow for BR25 and no better
  in behaviour. Fuse's comment gives the noise input as bit 0 XOR bit 3, as MAME and `Zx.c` have it.
- **libayemu** (LGPL-2.0+ by header): box-car, more aliasing.
- **ZEsarUX** (GPL-3.0+): sine-table oscillators at the output rate, less faithful.

## 4. Saved source (permissive only)

All under `research/zx-spectrum/code/` (not in the repository). Fetched 2026-12-16 from GitHub,
`git clone --depth 1` or `curl` from raw.githubusercontent.com, with `.git` removed.

| Folder | Upstream | Licence file |
|---|---|---|
| `ayumi/` | https://github.com/true-grue/ayumi | `LICENSE` (MIT, Peter Sovietov) |
| `emu2149/` | https://github.com/digital-sound-antiques/emu2149 | `LICENSE` (MIT, Mitsutaka Okazaki) |
| `mame-ay8910/` | `src/devices/sound/ay8910.{cpp,h}` from https://github.com/mamedev/mame | `BSD-3-Clause` (MAME's template from `docs/legal/`; copyright holder per the file header: Couriersud) |
| `utz-click-drums/` | `CLICK_DRUMS/` from https://github.com/utz82/ZX-Spectrum-1-Bit-Routines (Z80 asm) | `LICENSE` (BSD-3, utz/irrlicht project) |
| `pico-zxspectrum-ay/` | `src/ZxSpectrumAy.h` from https://github.com/fruit-bat/pico-zxspectrum | `LICENSE` (MIT). Don't reuse its volume tables (provenance, see 3.1) |
| `soundcortex-psg/` | `src/PSG.c`, `inc/PSG.h` from https://github.com/toyoshim/SoundCortex | BSD-3 text in the `PSG.c` header |

GPL and LGPL code (libayemu, Fuse, ZEsarUX, aylet, GME, Blip_Buffer) is linked above and not saved here; section 3.4
compares it with `Zx.c`.

---

## 5. Recommended engine design

### 5.1 Principle: six independent "AY voices", not one emulated chip

A drum machine plays overlapping hits on 4 percussion tracks. A real AY has **one noise generator and one envelope
per chip** (section 1.3-1.4), so two overlapping noise-and-envelope drums on one chip would cut each other off.
Trackers lived with that by time-sharing at 50 Hz. Strict emulation would therefore make the drum machine misbehave.

- **Recommended:** each of the 6 tracks owns an **AY voice**: one tone generator, its own 17-bit noise LFSR, its own
  envelope generator, the AY mixer rule, the AY/YM DAC table, and the integer TP/NP/EP period grid. That keeps
  everything that makes it sound like an AY (DAC curve, 50% squares, out-of-tune high notes from integer TP, the
  LFSR's colour, the envelope shapes, 50 Hz-stepped instruments) and drops only the sharing.
- **Mapping onto "chips" for stereo and character:** present the six voices as two virtual AYs (TurboSound-style,
  1.7)
  - Chip 1 = percussion: A = track 3 (hat), B = track 1 (kick), C = track 2 (snare).
  - Chip 2 = track 4 (perc) on A, melodic 1 (bass) on B, melodic 2 (lead) on C.
  - In **ABC** mode, B is centre, so kick and bass sit in the middle. **ACB** and **mono** are kit options, each just
    a set of 6 pan-gain pairs.
  - Pan amounts for real ABC hardware: **[unverified]**. Use something like 0.85/0.15 for the sides.
- **Optional "Strict" switch** (character, not default): voices on the same virtual chip share one noise LFSR and NP
  (and optionally the envelope). Lower-numbered tracks win, as a Spectrum player would do it. That costs a few
  branches and no extra state.

### 5.2 Voice structure

```
control rate (per voice, default 50 Hz "frame", option 100/200/300 Hz "fast player"):
    instrument row -> TP (with pitch sweep/ornament), NP, volume or env trigger, mixer bits T/N/E, beeper duty
audio rate (per sample):
    tone:  32-bit phase += inc_tone              -> bit_t (MSB), edge time from overshoot * recip
    noise: 16.16 acc += inc_noise, shift LFSR    -> bit_n (box-car if inc > 0.5 shift per sample)
    env:   16.16 acc += inc_env, step 16/32 lvls -> env_level, per the shape's two segments (ayumi style)
    mix:   on = (bit_t | !T) & (bit_n | !N); y = on ? DAC[E ? env : vol] : 0
    out:   if y changed: BLEP-add (y - y_prev) * {gL, gR} at the edge's sub-sample phase
```

Drum and lead sounds are **instrument tables stepped at the frame rate**, the way PT3/Vortex Tracker samples work:
each line carries a tone offset, noise, volume and T/N/E mask bits (https://git.applefritter.com/Apple-2-SW/dos33fsprogs/src/branch/master/demos/megademo/music/pt3.notes;
https://battleofthebits.com/lyceum/View/I%20am%20new%20to%20Vortex%20Tracker). Exact bit layouts are **[unverified]**
and not needed. For 12-Step Program's "a tap draws a new sound from a recipe", don't store tables in RAM. Generate
each row from a parametric recipe (~12 bytes):
- start TP and sweep per frame (linear or exponential, utz kick-style)
- NP start and slope
- volume start and decay per frame, or an envelope shape and EP
- T/N/E per segment (e.g. 2 frames tone+noise, then noise only)
- length in frames

Typical recipes:
- **Kick**: TP sweeping up, so pitch falls, tone only, volume falling over ~4-8 frames, or env shape 0 with EP ~
  300-1500.
- **Snare**: frame 1 tone+noise, then noise NP ~ 5-12 with decaying volume.
- **Hat**: noise NP 0-2, 1-3 frames, or env shape 0 with short EP.
- **Bass**: square, or YM/AY "buzzer" (env shape 8/10/12/14 with EP ≈ TP/16 for a saw or triangle at the note pitch).
- **Lead**: arpeggio ornaments at 50 Hz, the classic Spectrum chord trick.

A digidrum option (4-bit volume-register samples at 8-16 kHz, through the DAC curve) is possible later. It costs
flash, not RAM.

### 5.3 State per voice (bytes) [estimate]

| Field | Bytes |
|---|---|
| tone phase, inc, recip (u32 ×3) | 12 |
| noise acc, inc (u32 ×2), LFSR (u32) | 12 |
| env acc, inc (u32 ×2) | 8 |
| env level, shape, segment, hold flags (u8 ×4) | 4 |
| vol, mixer T/N/E, mode (AY/Beeper), duty (u8 ×4) | 4 |
| y_prev (i16), pan gL/gR (i16 ×2) | 6 |
| recipe pointer (const*, flash) | 4 |
| frame counter, row, base TP, current TP, current NP/vol (u16/u8) | 10 |
| beeper: second-osc phase/inc, loop-grid acc | 12 |
| **per voice** | **≈ 72** |

| Shared | Bytes |
|---|---|
| 6 voices | ≈ 430 |
| BLEP accumulation L+R: (block + K) × 2 × int32, for 25-45 samples + 16 | ≈ 330-490 |
| Leaky integrators L/R | 8 |
| Kernel 16 phases × 16 taps × int16 (const; 1 KB at 32 phases) | 512 (flash, or FAST RAM) |
| **Total RAM** | **≈ 0.8-1.0 KB**, plus the kernel if it is moved to RAM |

Well within "a few KB", against the ~10 KB freed.

### 5.4 CPU estimate [estimate, to be measured]

Measured platform facts from `pocket-drums/vendor/dsp.h` and `NOTES.md`: a loop step costs ~7 cycles; 64-bit
products are fine; 32-bit divides are in hardware. At 96 MHz a 1 ms block is 96,000 cycles, so 50% is 48,000.

- Per voice per sample: three accumulator adds and compares, the mixer, a table lookup and a compare-on-change.
  That is about 30-45 cycles (branchy). For 6 voices: **~200-270 cycles per sample**.
  - At 24 kHz: 4.8-6.5 M cycles/s, **5-7%**. At 44.1 kHz: 8.8-11.9 M, **9-12%**.
- Per edge: phase calculation, then 16 taps × 2 channels of MAC. That is about 60-90 cycles.
  - Typical pattern (2 melodic voices ~1 kHz, drum sweeps, short noise bursts): ~10-20 k edges/s, **1-2%**.
  - Worst case (all 6 voices high-pitched, noise box-car capped at fs per voice): ≈ 6 × fs edges/s.
    At 24 kHz that is 144 k × 75 cycles ≈ 10.8 M (11%); at 44.1 kHz ≈ 19.8 M (21%).
- Integrator and output: ~10 cycles per sample per channel, under 1%. The control rate (50-300 Hz × 6 voices) is
  negligible.
- **Total: typical ≈ 7-15%, worst ≈ 18-35% of 96 MHz.** That meets "well under 50%". Halve the kernel to 8 taps,
  or use polyBLEP, if measurement disagrees.

**Platform caveat (from the repo, not this research):** `NOTES.md` records that "At 96 MHz stereo needed just over
1 ms per block and fell behind real time". The Bluetooth build runs at 192 MHz, where the Bluetooth output alone takes
about 0.39 ms per 1 ms block. The "50% of 96 MHz" budget may therefore not be what is left once A2DP/SBC runs on the
same core. Measure this engine inside the BT build before committing to 96 MHz.

### 5.5 How the 6 tracks map (summary)

| Track | Role | Voice | Virtual chip/ch | ABC pan |
|---|---|---|---|---|
| 1 | Kick | AY voice (tone sweep, noise click, env decay) | 1B | centre |
| 2 | Snare | AY voice (tone+noise, then noise) | 1C | right |
| 3 | Hat | AY voice (noise NP 0-3, short env) | 1A | left |
| 4 | Perc/metal | AY voice, or Beeper click-drum mode | 2A | left |
| 5 | Melodic 1 (bass) | AY voice (square or buzzer envelope), or Beeper | 2B | centre |
| 6 | Melodic 2 (lead) | AY voice (arpeggio ornaments), or Beeper (Tritone-like duty / Phaser) | 2C | right |

Kit-level switches: **AY / YM** (DAC table and envelope steps), **ABC / ACB / mono**, **frame rate** (50 Hz
authentic … 300 Hz), **Strict chip sharing** off/on, **clock** 1.7734 MHz (128K) or 1.75 MHz (Pentagon). The clock
only shifts the TP grid.

### 5.6 Open items to verify by measurement or listening
- AY vs YM noise sequence equivalence across implementations (1.3).
- Whether EP=0 should be "half of 1" (MAME) or "1" (ayumi).
- ABC side-channel pan ratios on real Russian and Czech hardware.
- Box-car noise above fs/2: an A/B against full BLEP on a hat recipe.
- Kernel length (8 vs 16 taps) and the render rate (24 vs 44.1 kHz), by ear and in the BT build's cycle budget.
