# IDM / glitch percussion: synthesis techniques for the BR25 engine

These are 13 techniques, most valuable first. Each one is integer-only, renders offline in 32-sample slices, and plays back as an ordinary sample. I've left out what the engine already does (KS strings, 2-op phase modulation, LFSR noise, folding, crushing, pulse-network hats and so on), except where something new builds on it.

**How I verified the links.** "Read" means I opened the source file or page during this research. "Located" means I confirmed the paper or page exists through search results but did not read it in full.

**One shared building block.** Techniques 1, 3, 10 and 13 all use the same resonator. It is a "magic circle" (modified coupled-form) two-state oscillator:

```c
// per mode: int32 x, y;  int16 f_q14 (= 2*sin(pi*F/fs) in Q14, so f < 2.0)
x += (f_q14 * y) >> 14;
y -= (f_q14 * x) >> 14;
y += in;                       // excitation
out += (x * amp_q15) >> 15;
// once per 32-sample slice: x = (x*d32)>>15; y = (y*d32)>>15;  d32 = r^32 in Q15
```

Why this one rather than a direct-form biquad:
- It stays stable for any `f` below 2.
- Its tuning resolution is linear in frequency. A 50 Hz mode at 12 kHz is about 427 LSB in Q14, so tuning error is around 0.2%. A Q14 biquad has about 2% error at that pitch.
- `f` can be changed every sample without blowing up, so pitch glides and FM of individual modes are free.
- Applying decay once per 32-sample slice fits your rendering scheme and costs 2 multiplies per block instead of per sample.

Keep the states within about ±2^16 (saturate the input) so the 32-bit products don't overflow. A 256-entry int16 sine table in flash gives you `f_q14` for high modes. Below about fs/8, the approximation `f ≈ 2πF/fs` is close enough.

---

## 1. Modal resonator bank with randomised inharmonic ratio sets
**Sound and fit.** 4 to 12 decaying sinusoids, each with its own decay, driven by a click, a noise burst or the existing phase-modulation strike. Depending on the ratio set it sounds like a gong, a bell, a struck plate, a tuned tom, a glass bottle or a "broken cowbell". Randomising the ratios per hit gives Monolake-style metal, and the clean partials make good material for the folding and crushing stages you already have. This adds more variety than anything else on the list. Your current KS loops are harmonic or near-harmonic. Modal banks reach any spectrum.

**Algorithm.**
- One magic-circle resonator per mode: `f_i = f0 * ratio_i`, amplitude `a_i`, per-mode `d32_i`.
- Ratio sets, stored in flash as Q12:
  - Circular membrane (Bessel zeros over 2.405): 1, 1.593, 2.136, 2.295, 2.653, 2.917, 3.155, 3.500
  - Free bar: 1, 2.756, 5.404, 8.933, 13.34
  - Approximate bell: 0.5, 1, 1.2, 1.5, 2.0, 2.5, 3.0
  - Rings-style "stiffness" recursion, generated at draw time: `stretch += stiffness; stiffness *= (stiffness < 0 ? 0.93 : 0.98); f_i = i * f0 * stretch`. Positive stiffness spreads partials apart like a bar or bell. Negative stiffness squashes them together into clusters.
  - Random cluster: `ratio_i = ratio_{i-1} * (1 + U(0.05, 0.6))`
- Make higher modes decay faster (Rings uses `q *= q_loss` per mode): `T_i = T0 * loss^i`, with `loss` in 0.6 to 0.95.
- Strike position: `a_i = |cos(i * pos * π)|`, or a random sign and level per mode.
- The new twist is energy-dependent pitch. Each slice, compute `env = max|x|` (or use the excitation envelope) and set `f_i = f_i0 * (1 + k*env)`. This gives tabla and tom-style downward pitch bends and "boing" gongs. Draw k from 0 to 0.15.

**Random ranges.** f0 from 60 to 900 Hz on the 12 kHz tracks, or 2 to 9 kHz for hat-band clusters. T0 from 30 to 600 ms. Modes: 4 to 6 on the 12 kHz tracks, 8 to 12 on hats (24 kHz render).

**Cost.** 8 B state plus about 6 B of parameters per mode, so 12 modes is about 170 B. Per sample: 3 multiplies and 3 adds per mode. Tables: ratio sets (about 60 B) and a sine table (512 B) in flash.

**Tracks.** Struck metal (primary), metallic hat, snare (membrane set mixed with your noise wires), mechanical (bar and wood sets with short T).

**Links.**
- Read: [Rings resonator.cc](https://github.com/pichenettes/eurorack/blob/master/rings/dsp/resonator.cc)
- Read: [Plaits modal_voice.cc](https://github.com/pichenettes/eurorack/blob/master/plaits/dsp/physical_modelling/modal_voice.cc)
- Read: [Braids digital_oscillator.cc](https://github.com/pichenettes/eurorack/blob/master/braids/digital_oscillator.cc). Its `RenderStruckBell` uses 11 additive partials.
- Read: [Faust physmodels.lib](https://faustlibraries.grame.fr/libs/physmodels/). It has `modeFilter(freq, t60, gain)` plus bell, marimba and djembe modal models whose mode tables you can copy.

## 2. Micro-edit "segment table" playback (stutter, ratchet, reverse, tape-stop, freeze)
**Sound and fit.** This is the core of the drill'n'bass and Venetian Snares idiom: one hit becomes a roll that speeds up and rises in pitch, a reversed tail, a tape-stop dive, or a short frozen grain that turns into a pitched buzz. Freezing is also the time-domain "spectral freeze" you asked about. It multiplies the variety of every other voice without adding a new synthesis algorithm.

**Algorithm.** Keep playback trivial by driving it from a list of up to 8 segments: `{src_start, len, step_q8 (signed), dstep, gain}`. Per sample:
```c
idx += step; step += dstep; if (--n == 0) next_segment();
s = pcm[idx >> 8] * scale[(idx >> 8) >> 5];   // block-scaled 8-bit
```
Use nearest-sample lookup: the aliasing it causes fits the style. Recipes:
- **Ratchet.** Repeat `[0, L)` N times (N from 3 to 12), with `L_k = L_0 * 0.75^k` and step rising by about 1.06 each repeat.
- **Reverse tail.** Play `[mid, end)` with a negative step.
- **Tape-stop.** Set `dstep` so step ramps from 256 to 0 over 30 to 200 ms.
- **Freeze.** Loop a 16 to 96-sample grain, taken from the attack or the body, for the rest of the clip with a decaying gain. It produces a tone at fs/len.

If you'd rather bake the edits into the clip at render time, you can do it in place. Iterate front to back when the read pointer leads the write pointer (pitch-up, repeats). Iterate back to front when it lags (slow-down). That way you never read a sample you have already overwritten.

**Cost.** 64 B per track for the segment list. Playback adds 1 add and 1 compare per sample. No synthesis cost.

**Tracks.** All of them. It suits snare, hat and mechanical best.

**Links.**
- Located: BBCut by Nick Collins, an algorithmic breakbeat splicing library for jungle and drum'n'bass-style cutting: [GA2001 paper PDF](https://www.generativeart.com/on/cic/ga2001_PDF/collins.pdf) and [SC BBCut overview](https://repo.fo.am/zzkt/rsc3/raw/branch/main/doc-schelp/Help-3.12.2/Overviews/BBCut.html).

## 3. Particle / dust grains into retuned resonators
**Sound and fit.** Sparse random impulses, each of which retunes 2 or 3 resonant filters, so every grain has a different pitch. The result is crackle, a Geiger counter, rain on tin or the Autechre "fizz" textures. At low density it gives scattered clicks. At high density it becomes coloured, glittering noise.

**Algorithm** (Braids `RenderParticleNoise`):
- Each sample, draw `noise = LFSR32`.
- If `(noise & 0x7fffff) < density`: set `amp = 65535`, and retune each of the 3 resonators to `f0 * 2^(spread * U(-1, 1))` using a small exponent table.
- Then `exc = ((int16)noise * amp) >> 16; amp = (amp * decay) >> 16;`
- Feed `exc` into 3 magic-circle resonators (or Braids' two-pole) and sum them.
- Plaits' version uses a per-sample firing probability and normalises gain by `1/sqrt(q * f * sqrt(density))`. It sends the raw impulses to a second output, which you could mix in for extra grit.

**Random ranges.** Density envelope that decays over the hit, starting from 1 to 200 grains per 100 ms. Spread from 0 to 3 octaves. Resonator decay from 5 to 40 ms. f0 from 400 Hz to 6 kHz.

**Cost.** About 40 B. About 12 operations per sample. Needs a 64-entry exponent table in flash.

**Tracks.** Industrial noise/circuit (primary), metallic hat (24 kHz, bright, dense), snare (as a wire layer).

**Links.**
- Read: [Braids digital_oscillator.cc](https://github.com/pichenettes/eurorack/blob/master/braids/digital_oscillator.cc)
- Read: [Plaits particle.h](https://github.com/pichenettes/eurorack/blob/master/plaits/dsp/noise/particle.h)
- Read: [Plaits particle_engine.cc](https://github.com/pichenettes/eurorack/blob/master/plaits/dsp/engine/particle_engine.cc)

## 4. Self-oscillating nonlinear SVF "zap" ping
**Sound and fit.** A resonant filter pushed past self-oscillation, with a clipper inside its loop and a very fast exponential frequency sweep. It gives laser "pew" sounds, Aphex-style sweeping toms, square-ish blips and "zapped" kicks. Because the clipper sets the amplitude, the timbre changes from sine to square depending on how hard it is driven.

**Algorithm.** Chamberlin SVF with Q14 integer coefficients:
```c
lp += (f * bp) >> 14;
hp  = in - lp - ((q * bp) >> 14);
bp += (f * hp) >> 14;
bp  = softclip(bp);   // or hard clamp to ±L
```
- Set `q` below 0 for growing oscillation, or near 0.05 for long ringing.
- `f` follows an exponential envelope: start at 2 to 6 kHz, end at 40 to 300 Hz, time 3 to 40 ms.
- Nonlinear damping: `q_eff = q + k * |bp| >> s`, so loud passages are damped more. This gives a bright attack and a clean tail.
- Ping it with a 1-sample impulse or a 1 to 3 ms noise burst.
- Keep `f` below about 1.0 (in Q14 units) at 12 kHz, or use the TPT/trapezoidal form from Cytomic, which needs a `tan` table.

**Cost.** 8 B state. About 8 operations per sample.

**Tracks.** Kick (zap kicks), mechanical, industrial.

**Links.**
- Located: [Cytomic, "SVF linear trap optimised 2" PDF](https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf). The PDF was fetched but its text could not be extracted.

## 5. Small feedback delay network (4-line Hadamard) metallic resonator
**Sound and fit.** Four short delay lines with mutually prime lengths, mixed through a Hadamard matrix. The result is dense, inharmonic ringing: tuned boxes, springs, sheet metal, "server rack" resonance. This is the Monolake and Richard Devine metallic sound, and it is much denser than your two KS loops. Modulating a delay length mid-render makes clean glitch jumps.

**Algorithm.**
- Read `o_i = d_i[(w - L_i) & mask]`.
- Mix with an orthonormal H4 using only adds and subtracts:
  ```
  a = o0 + o1; b = o0 - o1; c = o2 + o3; d = o2 - o3;
  m0 = (a + c) >> 1; m1 = (b + d) >> 1; m2 = (a - c) >> 1; m3 = (b - d) >> 1;
  ```
- Damp with a one-pole lowpass per line: `lp_i += ((m_i - lp_i) * c) >> 15`.
- Write back `d_i = in * sign_i + (lp_i * g) >> 15`, with `g` from 0.85 to 0.995.
- Optionally saturate inside the loop for nonlinear bloom.
- Lengths: random in 13 to 250 samples at 12 kHz (5 to 60 at 24 kHz for hats). Choosing all four as multiples of one length gives pitched results.
- Glitch: every N slices, jump `L_k` to a new random value.

**Cost.** Delay RAM is the sum of the lengths. With int16 at about 512 samples total that's 1 KiB. Use int8 lines to halve it, which adds grit. About 20 operations per sample.

**Tracks.** Struck metal, metallic hat, industrial.

**Links.**
- Read: [JOS, Physical Audio Signal Processing: FDN](https://ccrma.stanford.edu/~jos/pasp/Feedback_Delay_Networks_FDN.html). It covers the structure with an orthogonal feedback matrix and diagonal gain.

## 6. Chaotic feedback FM and cross-modulation
**Sound and fit.** The output sample feeds back into the modulator's frequency, not just its phase. It sounds like screaming metal, a broken modem, or a chirp that tips into noise. Your current 2-op phase modulation is well-behaved. This one is deliberately unstable.

**Algorithm** (Braids `RenderChaoticFeedbackFm`):
```c
pm  = (sin_lut(mod_phase) * p0) << 1;
out = sin_lut(car_phase + pm);
mod_phase += (mod_inc >> 8) * (129 + (out >> 9));   // output bends modulator rate
car_phase += car_inc;
```
Variants:
- Plain feedback FM: `pm = sin_lut(mod_phase + (prev << 14)) * p`.
- Mutual frequency modulation between two oscillators, Buchla-style "X-mod": `inc_a += out_b * k`, `inc_b += out_a * k`.
- Square/triangle oscillators instead of sines, which is cheaper and harsher.

**Random ranges.** Feedback depth `p0` follows an envelope; ramp it up over the hit for a "tips into chaos" sound. Carrier from 80 Hz to 3 kHz. Modulator ratio from 0.5 to 7.

**Cost.** About 12 B state. About 10 operations per sample. Uses the sine table.

**Tracks.** Industrial, struck metal, snare body.

**Links.**
- Read: [Braids digital_oscillator.cc](https://github.com/pichenettes/eurorack/blob/master/braids/digital_oscillator.cc). See `RenderChaoticFeedbackFm` and `RenderFeedbackFm`.

## 7. Clocked chaotic maps (logistic, Henon) as oscillators and exciters
**Sound and fit.** A chaotic map is advanced at an audio-rate "clock" whose rate follows a pitch envelope. Inside the map's periodic windows you get pitched buzzes. In its chaotic regions you get grainy noise with structure. Sweeping the clock or the parameter makes noise turn into tones, which is a distinctive circuit-bent sound. You can also use the map output as the exciter for 1, 4 or 5.

**Algorithm.** A phase accumulator triggers each iteration. Hold or linearly interpolate the output between iterations.
- **Logistic map** (Q15): `x = (r_q12 * ((x * (32768 - x)) >> 15)) >> 12`. Draw r from 3.56 to 3.99. Never let r reach 4, or the map can escape its range. Values around 3.83 give period-3 tones. Output `2x - 1`.
- **Henon map** (Q13 in int32): `xn = 8192 - ((a * ((x*x) >> 13)) >> 13) + y; y = (b * x) >> 13; x = xn`.
  - SuperCollider's defaults are a = 1.4 and b = 0.3. Its examples sweep a from 1 to 1.4 and b from 0 to 0.3.
  - If |x| goes above 2.0, clamp and reseed.
- The clock rate envelope runs from 50 Hz to 6 kHz.

**Cost.** 8 to 12 B. About 6 to 8 operations per iteration.

**Tracks.** Industrial (primary), mechanical, and the hat as an exciter.

**Links.**
- Read: [SuperCollider HenonN](https://doc.sccode.org/Classes/HenonN.html). Core SuperCollider also has LinCongN, StandardN, CuspN and GbmanN in the same family.

## 8. Small 2-D mesh / finite-difference plate
**Sound and fit.** A genuine 2-D membrane or plate: inharmonic, but more "physical" than a modal bank, with a hollow, boxy, tom-like or tin-can character. Making the grid non-square or moving the strike point changes the sound a lot. Running the mesh below the output rate adds stepped, aliased grit that suits the style.

**Algorithm.** The rectilinear mesh is equivalent to the lossless finite-difference scheme (Van Duyne & Smith), so:
```c
un[i][j] = ((u[i-1][j] + u[i+1][j] + u[i][j-1] + u[i][j+1]) >> 1) - up[i][j];
un[i][j] -= un[i][j] >> damp_shift;     // damp_shift 6..10
```
- Edges are fixed at zero.
- Swap two buffers: write `un` over `up`.
- Strike by adding a short pulse at a random (i, j). Read the output from a different node.
- Grid: N and M random from 3 to 10.
- Pitch is roughly `fs/(2√2) * sqrt(1/N² + 1/M²)`. That's about 750 Hz for 8×8 at 12 kHz. For lower pitches, update the mesh only every k-th output sample (k from 1 to 6) and hold or interpolate between updates.
- Adding a clipper on one node gives a rattle.

**Cost.** 2 × N × M int16. An 8×8 grid is 256 B. About 8 operations per node per update, so about 500 operations per sample for 8×8. That's the most expensive item here, roughly 3 M operations per 5760-frame hit. Use a sub-rate k above 1 or small grids.

**Tracks.** Snare and tom body, mechanical (wood, boxes), kick (sub-rate).

**Links.**
- Read: [ChucK Mesh2D.ck example](https://chuck.cs.princeton.edu/doc/examples/special/Mesh2D.ck). It draws random x and y sizes from 2 to 12 and random strike positions, which is effectively a recipe bank already.
- Located: [Van Duyne & Smith, ICMC-93 mesh paper PDF](https://ccrma.stanford.edu/~jos/pdf/mesh.pdf).

## 9. Phase distortion (CZ) with a resonant window
**Sound and fit.** A hard-synced sine multiplied by a decaying window. It sounds like a resonant filter sweep without using any filter. You get "bwow" tonal kicks, vocal-ish "tonk" sounds and squelchy blips. It is very cheap and very characterful.

**Algorithm.**
- Master phase `p` (u32) at f0. `w = 0xFFFF - (p >> 16)` (saw window) or a triangle window.
- Slave phase `sp = ((p >> 16) * ratio_q8) << 8`, which resets every master cycle.
- `out = (sin_lut(sp) * w) >> 16`.
- Sweep `ratio` from a start value down to 1 (or 0.5) on an exponential envelope.

**Random ranges.** f0 from 40 to 400 Hz. Ratio start from 2 to 32. Ratio sweep time from 5 to 80 ms. A pulse-width style phase kink (as in pdhalf) for extra colour.

**Cost.** 8 B. About 6 operations per sample.

**Tracks.** Kick (an alternative body to the swept sine), snare tone, mechanical.

**Links.**
- Located: [Wikipedia, phase distortion synthesis](https://en.wikipedia.org/wiki/Phase_distortion_synthesis).
- Located: [Hudnott PD gist](https://gist.github.com/ElizabethHudnott/77388d81d0367722149447db872917de).
- Located: [sndkit phasewarp](https://paulbatchelor.github.io/sndkit/phasewarp).
- Located only by name, no link: Csound's `pdhalf` opcode.

## 10. Bouncing-ball / accelerating impulse trains (ratchet into tone)
**Sound and fit.** Clicks whose spacing shrinks geometrically until the train becomes a pitch. It sounds like a pinball, a dropped coin, a buzz-roll that turns into a tone, or a "zipper". It's a signature gesture in Autechre and Richard Devine tracks, and it sounds best driving a resonator.

**Algorithm.**
- `interval_k = interval_0 * r^k`, using a Q8 multiply each bounce.
- Amplitude `a_k = a0 * q^k`.
- Once the interval falls below `I_min`, hold it there so the buzz has a pitch of fs/I_min, then decay.
- Setting r above 1 gives a slowing ratchet.
- Each impulse feeds technique 1, 4 or 13.
- A naive single-sample impulse aliases in a way that suits the style. For a cleaner version, use an 8-phase × 8-tap windowed-sinc table (128 B in flash).

**Random ranges.** interval_0 from 400 to 3000 samples. r from 0.55 to 0.92. I_min from 6 to 60 samples. q from 0.8 to 1.0.

**Cost.** About 12 B. Effectively free per sample.

**Tracks.** Mechanical (primary), snare (roll into the body), industrial.

**Links.** None verified. This is a standard technique, not tied to one codebase.

## 11. Vactrol low-pass gate ping
**Sound and fit.** Cutoff and level are coupled and both follow a vactrol-like envelope: very fast attack and a long tail whose speed depends on level. The result is the round "bongo", woodblock and plucked-rubber sound of Buchla-style percussion. It also takes the edge off harsh sources like technique 6 and FM.

**Algorithm.**
- Control state `v` (Q15). Target `t` is 1 for 1 to 4 ms, then 0.
- If `t > v`: `v += ((t - v) * a_att) >> 15`, with `a_att` large.
- Otherwise: `v += ((t - v) * (a_rel_base + ((v * k) >> 15))) >> 15`. Release slows as v falls, which gives the long vactrol tail.
- Audio path: a 1- or 2-pole lowpass with `g = (v*v) >> 15` scaled to cutoff, output `y * v`. Adding a little resonance in the 2-pole gives "Lowpass mode" ping. The paper says that mode's topology resembles a Sallen-Key filter.

**Cost.** 8 to 12 B. About 10 operations per sample.

**Tracks.** Mechanical, snare, kick (soft knocks). It also works as a post-stage on any track.

**Links.**
- Located: [Parker & D'Angelo, "A Digital Model of the Buchla Lowpass-Gate", DAFx-13](https://dafx.de/paper-archive/details/uqLQLFI9j52bBmv10UKKMg).
- Located: [SuperCollider LPG UGen](https://doc.sccode.org/Classes/LPG.html).

## 12. Integer-function voices: bytebeat, Walsh parity, cellular automata, Kastle tricks
**Sound and fit.** Pure bit arithmetic. It gives 8-bit chip stabs, raspy fizz, and stepped timbres that jump from one 32-sample slice to the next. This is the drukqs-era and circuit-bent sound. It's the cheapest code of anything here and covers a very wide range of timbres.

**Algorithm.** A counter `t` advances by a step that follows a pitch envelope. Variants:
- **Bytebeat templates** with random shifts k (from 1 to 12) and a random constant c:
  - `t*(t>>k1 | t>>k2) & c`
  - `(t>>k1 | t*k2) ^ (t>>k3)`
  - `t & (t>>k1) & (t>>k2)`
  - Output `(s & 0xFF) - 128`, scaled by the amplitude envelope.
- **Walsh/Rademacher parity:** `out = parity(phase_hi & mask) ? +A : -A`. This is a ring modulation of octave-related squares. Re-draw `mask` (2 to 5 bits) every N slices for stepped timbre glitches.
- **Rule 30 CA noise:** `s = (s >> 1 | s << 31) ^ (s | (s << 1 | s >> 31))` on 32 bits, clocked at a variable rate, outputting one bit or a byte. It gives structured noise that's different from an LFSR.
- **Kastle Drum tricks:**
  - Add the amplitude envelope to the phase increment (`phase += freq + decayVolume`), so pitch is tied to loudness.
  - Track-and-hold gated by a second oscillator: `if ((phase2 >> 8) < thr) hold = phase >> 8`.
  - Absolute difference of successive samples: `|x - x_prev|`.

**Cost.** 4 to 8 B. 3 to 8 operations per sample. A popcount table of 16 B, or compute parity with XOR folds.

**Tracks.** Industrial (primary), hat (24 kHz Walsh or CA), kick click layer.

**Links.**
- Read: [Bastl Kastle repo](https://github.com/bastl-instruments/kastle) and [kastleDrum.ino](https://raw.githubusercontent.com/bastl-instruments/kastle/master/kastleDrum/kastleDrum.ino). That firmware runs on an ATtiny with FM, noise, track-and-hold and sample modes; it's a close match for your constraints.
- Located: [Heikkilä (viznut), arXiv:1112.1368](https://arxiv.org/pdf/1112.1368) and [viznut-music code collection](https://github.com/kragen/viznut-music).

## 13. Formant bursts and VOSIM "consonant" hits
**Sound and fit.** Noise bursts or pulses filtered through 2 or 3 formant resonators that glide between vowels in 10 to 60 ms. They sound like "tsk", "ka" or "chk", or like vocal-ish snares. This is Richard Devine's half-vocal glitch character, and nothing in your current engine sounds like it.

**Algorithm.**
- Formants: reuse the shared resonator. F1, F2 and F3 come from a small vowel table in flash (5 vowels × 3 × 2 B). Glide `f_i` from vowel A to vowel B with linear interpolation.
- Excitation: noise burst (2 to 15 ms), or a pulse train at 80 to 300 Hz for a voiced sound.
- VOSIM alternative (Braids): two formant sine oscillators summed, `sin(fp0) >> 1 + sin(fp1) >> 2`, multiplied by a bell-shaped window over each fundamental period.

**Cost.** About 30 B. About 10 operations per sample. 30 B of vowel table.

**Tracks.** Snare (primary), industrial, mechanical.

**Links.**
- Read: [Braids digital_oscillator.cc](https://github.com/pichenettes/eurorack/blob/master/braids/digital_oscillator.cc). See `RenderVosim`.

---

### Suggested order of implementation
1. Implement the shared magic-circle resonator, then techniques 1, 3, 10 and 13 on top of it. That's one small core feeding four voice families.
2. Add segment-table playback (2), which applies to every track.
3. Add the zap ping (4) and phase distortion (9) for the tonal tracks.
4. Add the FDN (5) and chaotic FM or maps (6, 7) for metal and industrial.
5. Leave the mesh (8) for last because of its CPU cost.

**Related work I left out because it overlaps what you have.**
- **Werner/Abel/Smith's circuit-bendable 808 cymbal model.** Your paired pulse networks already cover this. The paper is a good source of ideas for "bends", such as different bandpass tunings and odd oscillator detunings: [CCRMA paper page](https://ccrma.stanford.edu/papers/tr-808-cymbal-physically-informed-circuit-bendable-digital-model) and [its companion cowbell paper](https://ccrma.stanford.edu/papers/more-cowbell-physically-informed-circuit-bendable-digital-model-of-tr-808-cowbell).
- **Braids "TwinPeaks" noise.** White noise through two resonant peaks is cheap and easy to add as a recipe. The source is in [Braids digital_oscillator.cc](https://github.com/pichenettes/eurorack/blob/master/braids/digital_oscillator.cc).