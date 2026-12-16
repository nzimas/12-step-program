# Commodore 64 SID (MOS 6581 / 8580): research notes for a cheap "SID-style" engine

Groundwork for a SID-flavoured voice in 12-Step Program: a fixed-point engine on a 96-192 MHz MCU with no FPU,
rendering at 24 kHz. This file covers the chip itself: registers, oscillators, waveforms, envelope, filter and
output stage. It gives the numbers and formulas an implementer needs and ends with what a cheap emulation must keep.

Conventions: every claim carries a source. **[unverified]** marks claims I could not confirm from a primary or
code source. **[estimate]** marks my own arithmetic, not a measurement. Code references point to the upstream
files. None of that code is saved locally by this note.

### Sources and licences (code)

| Code | What it is | Licence (as stated in the file headers) |
|---|---|---|
| reSID 1.0 (Dag Lem), https://github.com/libsidplayfp/resid (`wave.h/.cc`, `envelope.h/.cc`, `filter.h/.cc`, `extfilt.cc`, `sid.cc`) | Cycle-exact reference emulator | GPL-2.0-or-later ("version 2 of the License, or (at your option) any later version") |
| reSID 0.16-era code in sidplay-libs 2.1.1, https://sources.debian.org/src/sidplay-libs/2.1.1-16/resid/ (`filter.cc`, `filter.h`, `voice.cc`, `extfilt.cc`) | The older, simpler filter model: ideal SVF plus a cutoff spline | GPL-2.0-or-later |
| libresidfp (reSIDfp: Leandro Nini, Antti Lankila, Dag Lem), https://github.com/libsidplayfp/libresidfp (`src/WaveformGenerator.*`, `WaveformCalculator.cpp`, `EnvelopeGenerator.*`, `Filter6581/8580.cpp`, `FilterModelConfig6581/8580.cpp`, `ExternalFilter.cpp`) | Today's most accurate emulator. It has moved out of libsidplayfp into its own repo. | GPL-2.0-or-later (headers). GitHub's licence field says "GPL-2.0". |
| sidlite in libsidplayfp, https://github.com/libsidplayfp/libsidplayfp/tree/master/src/builders/sidlite-builder/sidlite | A "lightweight SID emulation based on cRSID by Hermit (Mihaly Horvath)" (its README), integer-oriented | GPL-2.0-or-later (headers, © 2025-2026 Leandro Nini) |
| cRSID (Hermit) | Upstream of sidlite | Licence not found. **[unverified]** |

The project is GPL-3.0-only. GPL-2.0-*or-later* code may be used under GPL-3.0, so all of the code above is
reusable. My reading of the "or later" clause, not legal advice. **[unverified]**

Non-code sources: the MOS 6581 datasheet, transcribed at https://www.waitingforfriday.com/?p=661; the Bob Yannes
interview by Andreas Varga, August 1996, http://sidmusic.org/sid/yannes.html; https://www.c64-wiki.com/wiki/SID;
https://c64-wiki.com/wiki/ADSR; https://en.wikipedia.org/wiki/MOS_Technology_6581. codebase64.org (the ADSR and
hard-restart articles) was unreachable from here: a TLS failure, then an ISP block page, and archive.org returned
HTTP 429. Hard-restart facts below therefore come from other pages.

---

## 1. Clocks, registers, oscillator

### 1.1 Clocks

- PAL C64: **985248 Hz**. NTSC: **1022727 Hz** (c64-wiki ADSR page: "985.248 kHz (PAL) or 1.022727 MHz
  (NTSC)", https://c64-wiki.com/wiki/ADSR). reSID's comment rounds NTSC to 1022730 Hz (`sid.cc`: "Use a clock
  freqency of 985248Hz for PAL C64, 1022730Hz for NTSC C64").
- The datasheet's tables (note values, ADSR times) assume a nominal **1.0 MHz** Ø2. "For other Ø2 frequencies,
  multiply the given rate by 1 Mhz / Ø2" (https://www.waitingforfriday.com/?p=661).
- A PAL frame is 312 × 63 = 19656 cycles, so 50.12 Hz. **[estimate]** (The frame layout is not from a source
  fetched here.) Players update the SID once per frame, like AY players.

### 1.2 Register map ($D400-$D418 write-only, $D419-$D41C read-only)

Source: https://www.c64-wiki.com/wiki/SID, cross-checked against reSID `sid.cc` `write()` and the datasheet.

| Offset | Voice 1 / 2 / 3 | Function |
|---|---|---|
| $00/$07/$0E | FREQ LO | 16-bit frequency Fn, low byte |
| $01/$08/$0F | FREQ HI | high byte |
| $02/$09/$10 | PW LO | 12-bit pulse width, low 8 bits |
| $03/$0A/$11 | PW HI | bits 0-3 = PW bits 8-11 |
| $04/$0B/$12 | CONTROL | b7 noise, b6 pulse, b5 saw, b4 triangle, b3 TEST, b2 RING, b1 SYNC, b0 GATE |
| $05/$0C/$13 | AD | attack (high nibble), decay (low nibble) |
| $06/$0D/$14 | SR | sustain (high nibble), release (low nibble) |
| $15 | FC LO | bits 0-2 = cutoff bits 0-2 |
| $16 | FC HI | cutoff bits 3-10 (11-bit cutoff: `fc = (hi<<3) | (lo&7)`, reSID `writeFC_HI/LO`) |
| $17 | RES/FILT | b7-4 resonance, b3 EXT IN to filter, b2 voice 3, b1 voice 2, b0 voice 1 to filter |
| $18 | MODE/VOL | b7 3OFF (voice 3 off), b6 HP, b5 BP, b4 LP, b3-0 master volume |
| $19/$1A | POTX/POTY | paddles (read) |
| $1B | OSC3 | upper 8 bits of voice 3 waveform output (read) |
| $1C | ENV3 | voice 3 envelope counter (read) |

The registers mirror through $D500-$D7FF on the C64 (c64-wiki).

### 1.3 Frequency formula and accumulator

- Datasheet: **Fout = Fn × Fclk / 16777216 Hz** (2^24), "where Fn is the 16-bit number in the Frequency
  registers" (https://www.waitingforfriday.com/?p=661).
- Yannes: "a 24-bit phase-accumulating design of which the lower 16-bits are programmable"
  (http://sidmusic.org/sid/yannes.html). reSID: `accumulator = (accumulator + freq) & 0xffffff` once per Ø2 cycle
  (`wave.h` `clock()`). The waveforms use the top 12 bits (`accumulator >> 12`).
- Range: PAL step 0.0587 Hz, max (Fn=65535) **3848.6 Hz**; NTSC max 3995.0 Hz. **[estimate]** (Wikipedia gives
  "0.0625–4095.9375 Hz" for a 1 MHz clock, https://en.wikipedia.org/wiki/MOS_Technology_6581.)
- The accumulator powers up as 0x555555 (reSID `wave.cc` constructor: "Accumulator's even bits are high on
  powerup"). This does not matter musically.

**At 24 kHz [estimate]:** 985248 / 24000 = 41.052 SID cycles per output sample. Keep a 32-bit phase whose top 24
bits are the SID accumulator: `phase += Fn * 10509` (985248 × 256 / 24000 = 10509.3, an error of 0.003%). The
maximum increment, 65535 × 10509 = 6.9e8, fits in 32 bits and wraps naturally. NTSC: × 10909 (42.61 cycles/sample).

---

## 2. Waveforms

All waveforms are 12-bit digital values, 0x000-0xFFF, fed to a 12-bit waveform DAC (Yannes; reSID `wave.h`).
`a12 = accumulator >> 12` below.

### 2.1 Sawtooth, triangle, pulse

- **Sawtooth** = `a12`. "The Sawtooth waveform was created by sending the upper 12-bits of the accumulator to the
  12-bit Waveform D/A" (Yannes).
- **Triangle**: the MSB inverts the next 11 bits through XOR gates, then the result is shifted left by one. "the
  resolution of the triangle waveform was half that of the sawtooth, but the amplitude and frequency were the
  same" (Yannes). reSID builds the table as `((acc ^ -!!msb) >> 11) & 0xffe` (`wave.cc`). So the LSB is always
  0, 11 bits of resolution.
- **Pulse**: a 12-bit comparator. reSID: `pulse_output = (accumulator >> 12) >= pw ? 0xfff : 0x000`
  (`wave.h` `clock()`). The output is all-ones or all-zeros, "sent to all 12 bits of the Waveform D/A" (Yannes).
  The datasheet gives **PWout = (PWn / 40.95) %** (waitingforfriday). By reSID's compare, the high fraction is
  (4096 − PW) / 4096. Because the result is just a polarity flip, it sounds the same. PW = 0 is a constant high (DC,
  silent). PW = 0x800 is a 50% square. **[estimate]** reSID notes the pulse setting is delayed one cycle after
  the compare, which a 24 kHz engine can ignore.

### 2.2 Noise: 23-bit LFSR

- Feedback, from reSID `clock_shift_register()`: `bit0 = ((sr >> 22) ^ (sr >> 17)) & 1;
  sr = ((sr << 1) | bit0) & 0x7fffff`, so the taps are bits 22 and 17. The code comment adds "bit0 = (bit22 |
  test) ^ bit17".
- **Clock**: the register shifts "once for each time accumulator bit 19 is set high", with a 2-cycle pipeline
  delay (`wave.h`). Bit 19 rises once per 2^20 of phase, which is **16 shifts per oscillator period**. So the
  noise "pitch" tracks Fn: Yannes says the clock comes from an intermediate accumulator bit "to keep the frequency
  content of the noise waveform relatively the same as the pitched waveforms".
- **Output bits**: the 8 bits are SR bits 20, 18, 14, 11, 9, 5, 2, 0, which drive waveform bits 11..4. Bits 3..0
  are 0 (reSID `set_noise_output()`: `(sr&0x100000)>>9 | (sr&0x040000)>>8 | (sr&0x004000)>>5 | (sr&0x000800)>>3 |
  (sr&0x000200)>>2 | (sr&0x000020)<<1 | (sr&0x000004)<<3 | (sr&0x000001)<<4`). Yannes recalled "the upper 12-bits
  of the shift register". The die-accurate emulator code shows otherwise.
- **At 24 kHz [estimate]:** at Fn = 65535 (PAL) the shift rate is 16 × 3848 = 61.6 kHz. That is up to 3 shifts per
  output sample, so count rising edges of phase bit 19 with `(new>>20) - (old>>20)` in 24-bit units, or the
  equivalent bit in the 32-bit phase, and loop.

### 2.3 Test bit

- Setting TEST resets the accumulator to 0 and holds it there. It forces the pulse output to 0xFFF and pre-charges
  the LFSR. While TEST is held, the shift-register cells "slowly rise up towards one" and reach 0x7fffff after
  roughly 0x8000 cycles (reSID `writeCONTROL_REG`). reSID uses `SHIFT_REGISTER_RESET_START_6581 = 35000` and
  `..._8580 = 2519864` cycles (`wave.cc`). So a 6581 recovers in about 35 ms, an 8580 in about 2.5 s. **[estimate]**
  (cycles / 1 MHz)
- Clearing TEST restarts the oscillator from phase 0. Players use this for a phase reset or hard restart (sec. 5.4).
  The test bit "has no influence on the envelope generator whatsoever" (reSID `envelope.cc` comment).

### 2.4 Noise lockup with combined waveforms

- The waveform selector is "a logical ANDing of the bits of each waveform … it could lock up the pseudo-random
  sequence generator by filling it with zeroes" (Yannes).
- Mechanism (reSID `write_shift_register()`): when noise is combined with another waveform, the ANDed output is
  written *back* into the 8 tap bits (`shift_register &= ~(...) | (waveform_output bit 11 → SR bit 20, …)`). Zeros
  accumulate, and once the register is all zeros, `0 ^ 0` keeps it there: the noise is silent for good. Only the
  TEST bit refills it, see 2.3.
- Noise + pulse has its own models: `noise_pulse6581: (noise < 0xf00) ? 0 : noise & (noise<<1) & (noise<<2)`,
  `noise_pulse8580: (noise < 0xfc0) ? noise & (noise<<1) : 0xfc0` (reSID `wave.h`).
- **For our engine:** never AND noise with other waves, or emulate the lockup only as an opt-in "glitch" mode.

---

## 3. Combined waveforms

### 3.1 What happens

- Selecting several waveform bits connects several sources to the DAC inputs without "lock-out". The result is a
  digital AND plus analog effects: "a zero bit in one waveform may also affect the neighboring bits" (Yannes;
  reSID `wave.h` comment). So the result is *not* a plain AND and differs per chip and revision.
- On the 6581, a combination that includes saw can also pull the accumulator MSB low (reSID: "the top bit of the
  accumulator may be driven low by combined waveforms when the sawtooth is selected").
- "The 8580's combined waveforms are louder and clearer" (https://en.wikipedia.org/wiki/MOS_Technology_6581).

### 3.2 How emulators model them

- **reSID: sampled tables.** One 4096-entry table per model for each of `__ST`, `_P_T`, `_PS_`, `_PST`
  (`wave6581__ST.dat` … `wave8580_PST.dat` in https://github.com/libsidplayfp/resid). Each entry is 8 bits,
  indexed by `a12` (with the ring-mod MSB substituted), and the output is `wave[ix] & pulse_output`
  (`set_waveform_output()`). That is **4 × 4 KB per chip model**, or 32 KB for both models at 8 bits.
  **[estimate]**
- **reSIDfp: a parametric model.** `WaveformCalculator.cpp` builds the tables at start-up from a "pull-down"
  model (threshold, topbit, pulsestrength, distance1/2, plus an exponential, linear or quadratic distance
  function). The parameters were "derived with the Monte Carlo method based on samplings from real machines". It
  ships "average", "weak" and "strong" chip sets, for example a 6581 R3 0486S and an 8580 R5 1088
  (https://github.com/libsidplayfp/combined-waveforms).

### 3.3 What the reSID tables contain [estimate: my analysis of the 8 `.dat` files]

Computed over a full period with pulse held high. In use, any `P` combination is also gated by the pulse
comparator, so a **low PW (pulse high for most of the cycle) is needed to hear the whole shape**.

| Combo | 6581: non-zero part of cycle, peak | 8580: non-zero part, peak | Character (from the shape) |
|---|---|---|---|
| saw+tri (`_ST`) | 5%, peak 127. Short spikes at the end of each half (0x7E0-0x7FF, 0xFE0-0xFFF) | 13%, peak 255. Adds a long ramp 0xE7E-0xFFF | Thin, buzzy pulse train. Nearly inaudible on 6581, usable on 8580 |
| pulse+tri (`P_T`) | 22%, peak 255. A bump centred on the triangle peak (≈0x5E0-0xA1C) | 42%, peak 255 (0x545-0xABA solid) | Narrow, nasal pulse. Usable on both. AC level ≈ a saw's |
| pulse+saw (`PS_`) | 35%, peak 255. Stepped upper half of the saw ramp | 37%, peak 255. Upper ramp 0xC19-0xFFF solid | Bright, "hollow" saw. Usable on both |
| pulse+saw+tri (`PST`) | 0.4%, peak 127 | 11%, peak 255 (0xE8A-0xFFF) | Very quiet on 6581 (≈ −21 dB vs saw AC RMS). Usable on 8580 |

AC RMS against a full-scale saw, 8-bit: 6581 ST −18 dB, PT +0.4, PS +0.9, PST −21.2. 8580 ST −1.9, PT +1.7,
PS +1.5, PST −2.1. Sparse waveforms have high RMS for their peak, so judge these by ear. **[estimate]**

**Cheap path:** ship the 4 tables for one model at 8 bits (16 KB). Or keep 1024-entry versions (index `a12>>2`)
at 4 KB, a lossy resampling that is audibly fine for most notes **[unverified]**. Store the 8580 set as the
"clean" flavour and optionally the 6581 set as "dirty".

---

## 4. Ring modulation and hard sync

### 4.1 Chaining

- reSID `sid.cc`: `voice[0].set_sync_source(&voice[2]); voice[1].set_sync_source(&voice[0]);
  voice[2].set_sync_source(&voice[1]);`. So **voice 1 ← voice 3, voice 2 ← voice 1, voice 3 ← voice 2**, for both
  ring mod and sync (c64-wiki register descriptions agree).

### 4.2 Ring modulation

- Yannes: "substituting the accumulator MSB of an oscillator in the EXOR function of the triangle waveform
  generator with the accumulator MSB of the previous oscillator. That is why the triangle waveform must be
  selected".
- reSID's exact form: `ix = (accumulator ^ (~sync_source->accumulator & ring_msb_mask)) >> 12`, with
  `ring_msb_mask = ((~control >> 5) & (control >> 2) & 1) << 23`, active only when RING=1 and SAW=0
  (`wave.h`, `wave.cc`). The triangle's fold bit becomes **MSB_self XOR NOT MSB_source**. Compared with a plain
  XOR, that is a constant inversion and inaudible. **[estimate]**
- The result is a triangle whose slope flips sign at every half-cycle of the source. Its spectrum is close to the
  product of two triangles: classic bell and metal tones. **[estimate]** Ring mod only affects waveforms that use
  the triangle path (tri, and the tri combos without saw).

### 4.3 Hard sync

- "clearing the accumulator of an Oscillator based on the accumulator MSB of the previous oscillator" (Yannes).
  reSID: on `msb_rising` of the source (the accumulator bit 23 went 0→1 this cycle), if the destination has SYNC set,
  `sync_dest->accumulator = 0`. There is a special case: a source that is itself being synced on the same cycle does
  not sync its destination (`wave.h` `synchronize()`, "verified by sampling OSC3").
- **At 24 kHz [estimate]:** detect the source MSB rising edge within the sample. Reset the destination phase to
  `frac × inc_dest`, where frac is the part of the sample after the edge, rather than 0, or the sync edge jitters by up
  to 1/24000 s. The jitter is audible as roughness on high sync sweeps. A polyBLEP step at the reset point removes
  most of the aliasing.

---

## 5. Envelope (ADSR)

### 5.1 Structure

- An 8-bit up/down counter: 0→255 at the attack rate, 255→sustain at the decay rate, hold, then →0 at the release
  rate. The attack is linear. Decay and release are piecewise "exponential" (Yannes).
- The rate comes from a prescaler compared against a 16-entry table. reSIDfp implements it, after kevtris, as a
  **15-bit LFSR** matched against `adsrtable[]` = {0x007f, 0x3000, 0x1e00, 0x0660, 0x0182, 0x5573, 0x000e, 0x3805,
  0x2424, 0x2220, 0x090c, 0x0ecd, 0x010e, 0x23f7, 0x5237, 0x64a8} (libresidfp `EnvelopeGenerator.cpp`, which cites
  http://blog.kevtris.org/?p=13). reSID models the same thing as a counter with comparison values.

### 5.2 Rate periods (cycles per envelope step)

reSID's comparison values are {8, 31, 62, 94, 148, 219, 266, 312, 391, 976, 1953, 3125, 3906, 11719, 19531, 31250}
(`envelope.cc`). The comment explains the "actual period of comparison value + 1", measured by sampling ENV3. So
the true **periods** are:

| Rate | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Period (cycles) | 9 | 32 | 63 | 95 | 149 | 220 | 267 | 313 | 392 | 977 | 1954 | 3126 | 3907 | 11720 | 19532 | 31251 |
| Attack (datasheet, 1 MHz) | 2 ms | 8 | 16 | 24 | 38 | 56 | 68 | 80 | 100 | 250 | 500 | 800 | 1 s | 3 s | 5 s | 8 s |
| Decay/Release (datasheet) | 6 ms | 24 | 48 | 72 | 114 | 168 | 204 | 240 | 300 | 750 | 1.5 s | 2.4 s | 3 s | 9 s | 15 s | 24 s |

Datasheet times from https://c64-wiki.com/wiki/ADSR and https://www.waitingforfriday.com/?p=661. Attack time =
255 × period / Fclk. For example, rate 0 on PAL is 255 × 9 / 985248 = 2.33 ms. **[estimate]**

### 5.3 Exponential decay and sustain

- In decay and release, a second counter divides the step clock by **1, 2, 4, 8, 16, 30**. The divisor changes at
  envelope values **255 (÷1), 93 (÷2), 54 (÷4), 26 (÷8), 14 (÷16), 6 (÷30), 0 (÷1)**. In hex, `case 0xff/0x5d/
  0x36/0x1a/0x0e/0x06` (reSID `envelope.cc` and `set_exponential_counter()`; libresidfp `EnvelopeGenerator.h`).
- A full fall from 255 therefore takes 162×1 + 39×2 + 28×4 + 12×8 + 8×16 + 6×30 = **756 rate periods**, 2.96 times
  the attack. That matches the datasheet's 3:1 ratio. **[estimate]** reSID quotes the same terms in its timing proof
  "(255 + 162*1 + 39*2 + 28*4 + 12*8 + 8*16 + 6*30)*32".
- **Sustain**: compared against both nibbles. `sustain_level[s] = s × 0x11`, so 0x00, 0x11 … 0xFF (reSID
  `envelope.cc`, "verified by sampling ENV3"). Yannes: if sustain is lowered during sustain, the envelope follows it
  down, "however, it would not count UP if the Sustain level were set higher".
- The envelope stops at 0 (`hold_zero`) and does not wrap during decay or release. Odd state changes can flip it
  0x00↔0xFF (reSID comments). These are edge cases to ignore.

### 5.4 The ADSR delay bug and hard restart

- **Cause**: the rate counter is never reset on a gate or rate change. If the new comparison value is *below* the
  counter's current value, the counter "will continue counting up until it wraps around to zero at 2^15 = 0x8000,
  and then count rate_period - 1 before the envelope can constly be stepped. This has been verified by sampling
  ENV3" (libresidfp `EnvelopeGenerator.h`). The worst case is about 32768 cycles, **33 ms, or 1.67 PAL frames**
  (32768 / 19656) **[estimate]**. Linus Åkesson reports the same "1.67 frames" on real hardware in
  https://sourceforge.net/p/vice-emu/bugs/1024/. The audible effect is notes that start late or not at all,
  depending on the previous note's state.
- **Hard restart** (the tracker workaround): about 2 frames before the next note, zero the voice registers, for
  example $D400-$D406 = 0, or set TEST via control = $08. This brings the counters to a known state, and the new
  note's gate-on then gets a clean attack. The page gives the "2/50 second (2 frames) before next attack" figure and
  a minimum of "33 ms = 2^15 cycles" attributed to Dag Lem (https://df.lth.se/~triad/krad/sidmidi.html). That page
  says the problem affects the 6581 and not the 8580 "or so I am told" **[unverified]**. Both reSID and reSIDfp
  model the bug for both chips, with no model check in the envelope code.
- **Deliberate use**: "double hard-restart" sets ADSR = 0000 for two frames, then switches to a slow rate long
  enough for the counter to overflow, then to the target attack. That shifts the onset by a controlled 1.67 frames
  and leaves "about 0.33 frames" for a short noise burst (https://sourceforge.net/p/vice-emu/bugs/1024/).
- MIDI or real-time players cannot see the next note 2 frames ahead. The SIDstation hard-restarts on key-press,
  which adds a 1-frame delay, or on note-off, which kills the release (https://df.lth.se/~triad/krad/sidmidi.html).
- **For our engine:** a sequencer knows the next step in advance, so it can do an implicit hard restart, or simply
  reset the rate counter on gate-on so there is no bug at all. Offering "ADSR bug" as an opt-in humaniser is
  possible but low priority.

### 5.5 Envelope DAC and voice output

- The 8-bit envelope value drives a multiplying DAC: the waveform DAC output is its reference, so voice = wave ×
  env (Yannes).
- reSID DAC models: 6581 "2R/R ~ 2.20, missing termination resistor"; 8580 "2R/R ~ 2.00, correct termination"
  (`build_dac_table(...)` in `wave.cc` and `envelope.cc`, for both the 12-bit waveform and 8-bit envelope DACs).
  The 6581's non-ideal ladder gives small non-monotonic steps: a subtle grit that a cheap engine can skip.
- reSID 0.16 voice formula (sidplay-libs `voice.h`): `out = (wave − wave_zero) × env + voice_DC`. 6581:
  `wave_zero = 0x380`, `voice_DC = 0x800 × 0xff`. 8580: `wave_zero = 0x800`, `voice_DC = 0` ("No DC offsets in the
  MOS8580"). The 6581 numbers come from measured voltages: one voice's DC offset is about half its dynamic range
  (`voice.cc`).
- **At 24 kHz [estimate]:** 41.05 cycles per sample, so advance a Q16 cycle counter by 41.052 × 65536 and take
  `steps = counter / period` per sample. Rate 0 needs up to 5 steps per sample. Precompute `period << 16`.

---

## 6. The filter

### 6.1 Topology and registers

- "a classic multi-mode (state variable) VCF design… FETs as voltage-controlled resistors to control the cutoff
  frequency. An 11-bit D/A converter generates the control voltage… (it's actually a 12-bit D/A, but the LSB had no
  audible affect so I disconnected it!)" (Yannes). Resonance is "a 4-bit weighted resistor ladder". "a notch filter
  was created by enabling both the high and low-pass outputs" (Yannes).
- Slopes: LP and HP 12 dB/oct, BP 6 dB/oct (datasheet, waitingforfriday).
- reSID models it as "a two-integrator-loop biquadratic filter, which has been confirmed by Bob Yannes" (`filter.h`).
  Outputs are summed unweighted: "The sum is not weighted, this can be confirmed by sampling" (reSID 0.16
  `filter.h` `output()`).
- Routing: $17 b0-b3 sends voices 1-3 and EXT through the filter. The rest bypass it and are summed after it. Then
  everything × volume (sec. 7).
- **3OFF** ($18 b7) mutes voice 3's *direct* path only: "Voice 3 is not silenced by voice3off if it is routed through
  the filter" (reSID 0.16 `filter.h`). It exists so voice 3 can be a silent modulator via OSC3/ENV3 (Yannes).

### 6.2 Cutoff curves

- **Datasheet:** an 11-bit number "which linearly controls the Cutoff", "approximately 30Hz and 10KHz with the
  recommended capacitor values of 2200pF". Elsewhere it says "approximately – 30 Hz-12 KHz" and the range "extends
  approximately 9 octaves below the maximum" (waitingforfriday). The C64 actually fits 470 pF on the 6581 (c64-wiki
  SID; reSIDfp `CAPS_NEW = 470e-12`, `CAPS_OLD = 2200e-12` for board ASSY 326298).
- **8580: roughly linear.** reSID 0.16: "the MOS8580 almost perfectly corresponds with the specification of a linear
  mapping from 30Hz to 12kHz". Its spline points run 0 → 0 Hz, 0x10 HI (fc 128) → 800, 0x40 → 3300, 0x80 → 6500,
  0xC0 → 9800, 0xFF → 12500 Hz (`filter.cc` `f0_points_8580`). reSID 1.0's interim 8580 code uses
  `w0 = 82355*(fc+1) >> 11`, where 82355 = 1.048576 × 2π × 12500. That is **fc_Hz = 12500 × (fc + 1) / 2048**.
- **6581: non-linear, chip-dependent.** reSID 0.16: "approximately 220Hz - 18kHz on a MOS6581 fitted with 470pF
  capacitors… the shape of the tanh function, with a discontinuity at FCHI = 0x80" and "Cutoff frequency
  characteristics may vary". Measured points from `f0_points_6581`:

| FC (11-bit) | 0 | 128 | 256 | 384 | 512 | 640 | 768 | 896 | 1023 | 1024 | 1152 | 1280 | 1536 | 1792 | 2047 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Hz | 220 | 230 | 250 | 300 | 420 | 780 | 1600 | 3200 | 6000 | 4600 | 7200 | 9500 | 14500 | 17100 | 18000 |

  The **dead zone**: FC 0-384, about a fifth of the range, moves the cutoff only 220→300 Hz. Sweeps there do
  almost nothing, then the curve takes off. The 0x80 discontinuity drops 6000→4600 Hz. **[estimate from the table]**
- **6581 physical model (sidlite/cRSID, cheap):** the VCR FET is open below a threshold of `VCR_FET_TRESHOLD = 192`
  (on the 0..2047 scale). Above it, `rDS = 22 × (2048 − 192) / (fc − 192)` kΩ, in parallel with a 1.5 MΩ shunt
  ("causing 220Hz bottom cutoff with 470pF"), with C = 0.470 nF. Then `ω = 1e6 / (R_kΩ × C_nF)`. The table stores
  `(1 − exp(−ω/fs)) × 4096` (sidlite `Filter.cpp` `rebuildCutoffTables`). That gives 226 Hz up to FC 192, then
  757 Hz @256, 2.9 kHz @512, 7.1 kHz @1024, 11.4 kHz @1536, 15.6 kHz @2047. **[estimate, my evaluation of the
  formula]**. A smooth model has no 0x80 kink. `FILTER_DARKNESS_6581 = 22.0` is the "darker chip" knob.
- **reSIDfp 6581**: a full VCR/op-amp model with a measured op-amp transfer curve ("MOS 6581R4AR 0687 14", 33
  points) and a "filter curve" user parameter that picks the DAC mapping (`FilterModelConfig6581.cpp`,
  `Filter6581::setFilterCurve`). Too heavy for us. Its value is as a reference for listening tests.
- Wikipedia: "The 6581's filter has a non-linear cutoff range, varies wildly between chips, and often distorts". The
  8580 is linear, consistent, "nearly distortion-free" and "can achieve higher resonances"
  (https://en.wikipedia.org/wiki/MOS_Technology_6581).

**Building a cutoff table [estimate]:** for 2048 entries of Q15 Chamberlin `f = 2·sin(π·fc_Hz/fs)`:
- 8580: `fc_Hz = 12500·(n+1)/2048`, or `30 + n·(12000−30)/2047` for the datasheet line.
- 6581: piecewise-linear interpolation of the 15 points above, or the sidlite formula with C, threshold and
  darkness as "chip" parameters.
Clamp before the table, see 6.5.

### 6.3 Resonance

- **6581**: "1/Q ~ ~res/8", so Q runs from 0.533 (res 0) to 8 (res 14), and res 15 is "theoretically unlimited".
  In practice, "Q as low as 0.707 is not achievable because of low gain op-amps; res = 0 should yield the flattest
  possible frequency response at Q ~ 0.8 - 1.0" (reSID 1.0 `filter.cc` `set_Q`). Yannes: the weak NMOS op-amps
  hurt "achieving high resonance". The 6581 resonance is mild and distorting.
- **8580**: a split ladder. The measured ladder gives **1/Q = 2^((4 − res)/8)**, so Q = 0.707 (res 0) to 2.6
  (res 15) (reSID 1.0 `filter.cc`, with the resistor table). reSIDfp `resGain[16]` = 1.4, 1.283, 1.175, 1.079, 1,
  0.916, 0.839, 0.770, 0.7, 0.641, 0.587, 0.539, 0.5, 0.458, 0.420, 0.385 (`FilterModelConfig8580.cpp`). sidlite
  stores `2^((4−i)/8) × 4096` (`filt_tables.h`).
- **reSID 0.16 generic formula**: `_1024_div_Q = 1024 / (0.707 + res/15)`, with "Q has approximate range [0.707,
  1.7]" (`filter.cc`). sidlite's 6581 table: `1/Q = (i > 5) ? 8/i : 1.41`.

| res | 0 | 2 | 4 | 6 | 8 | 10 | 12 | 14 | 15 |
|---|---|---|---|---|---|---|---|---|---|
| 1/Q, reSID 0.16 | 1.414 | 1.190 | 1.027 | 0.903 | 0.806 | 0.728 | 0.664 | 0.610 | 0.586 |
| 1/Q, 8580 2^((4−r)/8) | 1.414 | 1.189 | 1.000 | 0.841 | 0.707 | 0.595 | 0.500 | 0.420 | 0.386 |
| Q, 6581 8/(~r&15) | 0.53 | 0.62 | 0.73 | 0.89 | 1.14 | 1.6 | 2.67 | 8 | ∞ |

(computed from the formulas above **[estimate]**)

### 6.4 Filter difference equations (reSID 0.16, 1 MHz Euler)

From sidplay-libs `filter.h` `clock()`, with w0 = 2π·fc·1.048576 so that `>>20` divides by 1e6:
```
dVbp = (w0 * Vhp) >> 20;   dVlp = (w0 * Vbp) >> 20;
Vbp -= dVbp;               Vlp -= dVlp;
Vhp  = ((Vbp * _1024_div_Q) >> 10) - Vlp - Vi;
```
reSID clamps w0 to 16 kHz for 1-cycle stepping and 4 kHz when stepping several cycles at once, "to keep the filter
stable" (`set_w0`). This is exactly the Chamberlin SVF with `f = w0·dt` and `q = 1/Q`. sidlite does the same
per output sample, with table-derived coefficients scaled by 4096 (`Filter.cpp` `clock`).

### 6.5 Stability at 24 kHz [estimate]

The Chamberlin SVF at fs = 24 kHz becomes inaccurate, then unstable, as fc approaches fs/4..fs/3. The 8580 tops out
at 12.5 kHz and the 6581 model at 15-18 kHz, both at or above Nyquist (12 kHz). Options, cheapest first:
1. Clamp fc at about 6-7 kHz. Cheap, and loses only the top of an "open" filter, which is masked by the
   24 kHz-rate source anyway.
2. Run the filter 2× oversampled at 48 kHz: 2 SVF iterations per sample.
3. A TPT/"trapezoidal" SVF with g = tan(π·fc/fs) from the table. It is stable to Nyquist. Reference: A. Simper,
   https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf (not fetched for this note) **[unverified]**.

### 6.6 6581 distortion, cheaply

sidlite adds the filter input into the cutoff control: `Cutoff += (FilterInput*105) >> 16`, clamped, before the table
lookup. It is labelled "MOSFET-VCR control-voltage calculation (resistance-modulation aka 6581 filter distortion)
emulation" (`Filter.cpp`). That is one multiply-add per sample for the signal-dependent cutoff "growl". A soft
clip on Vbp/Vlp would add the op-amp saturation that reSID describes for "high resonance… combined with high sustain
levels" (`filter.h`). **[estimate]**

---

## 7. Mixer, volume, DC offsets and the output stage

### 7.1 Mixer and master volume

- The final stage "was a 4-bit multiplying D/A converter" (Yannes). reSID 0.16: `out = (Vnf + Vf + mixer_DC) × vol`,
  where Vnf is the unfiltered voice sum and Vf the selected filter outputs summed (`filter.h` `output()`). 16
  *linear* steps, unlike the AY's log table.
- **6581 DC and volume "digis"**: every 6581 voice carries a DC offset (sec. 5.5), and the mixer adds
  `mixer_DC = −0xfff*0xff/18 >> 7` ("about −1/18 of the dynamic range of one voice", measured 5.50 V vs 5.44 V). Since
  DC × vol changes with $D418, **every volume write makes a step**. That gives clicks on volume changes, and 4-bit
  sample playback by writing $D418 rapidly. "By stopping an Oscillator, it was possible to apply a DC voltage to this
  D/A… Game programs often used this method to synthesize speech" (Yannes).
- **8580**: "No DC offsets in the MOS8580" (reSID). Volume-register digis are nearly silent unless a resistor
  pulls EXT IN, 330-470 kΩ to ground; c64-wiki gives both values inconsistently (https://www.c64-wiki.com/wiki/SID).
- sidlite splits $D418 into a low-passed part (the real volume) and a high-passed "digi" channel. That removes the
  clicks in fades and keeps digis working (`Filter.cpp` comments, `PrevVolume += (Tmp - PrevVolume)/1024`).

### 7.2 External (board) filter

- reSID: "Low-pass: R = 10kOhm, C = 1000pF; w0l = 1/RC = 100000" (≈ **15.9 kHz**). "High-pass: R = 1kOhm, C =
  10uF; w0h = 100" (≈ **15.9 Hz**) (sidplay-libs `extfilt.cc`). reSIDfp makes the HP resistor 1-10 kΩ, so 1.59-15.9
  Hz (libresidfp `ExternalFilter.cpp`).
- **At 24 kHz [estimate]:** the 16 kHz LP is above our Nyquist, so it does not matter. Keep a one-pole DC-blocking
  HP at about 16 Hz, coefficient `1 − 2π·16/24000 ≈ 0.99581`, which is ≈ 32631/32768 in Q15. It removes the 6581
  DC offsets after volume. If we model 6581 DC, we *need* it, or the volume clicks become DC steps that never decay.

### 7.3 Output level budget [estimate]

Voice = 12-bit wave × 8-bit env ≈ 20 bits. With 3 voices plus the filter sum, then × 4-bit volume, that is about
26 bits worst case. In Q-format: keep voices as signed 16-bit (wave centred and scaled to ±2^11, × env/256), sum in
int32, run the SVF in int32 with Q15 coefficients, then × vol/15 and shift to 16-bit. At high resonance, clip Vbp
before it overflows.

---

## 8. Implications for a cheap emulation

### 8.1 What carries the SID character (in rough order of audible importance) [estimate, informed by the sources]

1. **Pulse with a 12-bit PW, slowly modulated (PWM)**. The defining lead and bass sound. It costs a compare per
   sample and needs a band-limited edge (polyBLEP) at 24 kHz.
2. **The resonant multimode filter, swept**. 11-bit cutoff, LP/BP/HP/notch, per-voice routing. The 8580 is the
   "clean" curve and resonance up to Q ≈ 2.6. The 6581 is "dark" with a dead zone and mild resonance. One SVF shared
   by all routed voices is authentic, and cheaper than per-voice filters.
3. **Hard sync** and **ring modulation**, needing exact chaining (1←3, 2←1, 3←2). They are cheap: one MSB edge test
   and one XOR.
4. **The envelope's shape**: linear attack, the 6-segment pseudo-exponential decay with its audible "steps" at slow
   rates, and sustain in 1/16 steps. Use the true periods and breakpoints, which costs nothing.
5. **Noise tied to pitch** (16 LFSR shifts per period, 8 scattered output bits). Its spectrum shifts with Fn, which is
   how SID drums ("noise → pulse" wavetable hits) work.
6. **Combined waveforms**. Table lookup (sec. 3.3), cheap in CPU, 4-16 KB of flash.
7. **Frame-rate (50 Hz) wavetable/arpeggio style**: a sequencer feature, not a chip feature. It is the same as the
   ZX engine's "frame rate" knob.

### 8.2 What can be approximated or dropped [estimate]

- Per-cycle effects: the pulse 1-cycle delay, the noise 2-cycle pipeline, the 8580 tri/saw half-cycle delay, the
  floating-DAC fade (reSID `FLOATING_OUTPUT_TTL_*`), the envelope 1-cycle exponential quirk. All inaudible at 24 kHz.
- Non-ideal DAC ladders: optional grit.
- The ADSR delay bug: drop it, or offer it as an opt-in.
- Noise lockup: drop it, never AND noise in.
- The 6581 op-amp model: replace with table cutoff + sidlite's input-to-cutoff modulation + soft clip.
- Aliasing: the SID's own output is effectively 1 MHz. At 24 kHz, saw and pulse need polyBLEP (2 corrections per
  edge, as in the ZX notes, `research/zx-spectrum/engine.md` 3.3). Triangle aliasing is mild. Combined waves and
  noise are best left naive.

### 8.3 SID vs AY-3-8912: what you hear

| | SID 6581/8580 | AY-3-8912 |
|---|---|---|
| Voices | 3, each with its own 24-bit oscillator (Fn 16-bit) | 3 square tones, 12-bit period counters (`research/zx-spectrum/engine.md` 1.3) |
| Waveforms | tri, saw, **variable pulse**, noise, combinations | **50% square only** ("always 50% duty", engine.md 1.3; MAME `ay8910.cpp`) |
| Noise | per voice, 23-bit LFSR clocked by that voice's pitch | **one shared** 17-bit LFSR, 5-bit period (engine.md 1.2-1.3) |
| Envelope | 3 independent ADSRs, 8-bit | one shared shape generator, or 4-bit fixed volume (engine.md 1.2) |
| Filter | resonant 12 dB SVF, LP/BP/HP/notch | **none** (https://en.wikipedia.org/wiki/General_Instrument_AY-3-8910) |
| Inter-voice | ring mod, hard sync | none (only shared noise/envelope) |
| Volume law | linear 8-bit env × 4-bit master | logarithmic 16-step DAC (engine.md 1.5) |

So, audibly, a SID-style engine is distinguished by PWM, the filter sweep (with resonance), saw and triangle
timbres, sync/ring metal, and per-voice pitched noise. An "AY with a filter" would miss most of that, and a "SID
without the filter" still sounds SID-like thanks to PWM, sync and ring. **[estimate]**

### 8.4 Open items

- cRSID licence (sidlite's upstream).
- The codebase64 hard-restart and ADSR articles (unreachable here). Confirm the usual tracker sequence: gate off
  plus ADSR = $0000 or $0F00 two frames ahead. **[unverified]**
- Whether the 6581-only claim for the ADSR bug holds (sec. 5.4).
- A listening test of the cutoff clamp, 2× SVF or TPT SVF at 24 kHz with high resonance.
- Whether 1024-entry combined-wave tables are audibly identical to 4096-entry ones.
