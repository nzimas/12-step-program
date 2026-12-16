# ZX Spectrum flavour: sound recipes and melody generation

Groundwork for a ZX Spectrum flavour of 12-Step Program. It covers what to play on an emulated AY-3-8912 (and on a 1-bit beeper), not the emulator itself.

The file uses two tags:

- **[S]** marks a fact that comes from a numbered source in the list at the end, for example [S3].
- **[D]** marks a design proposal: a parameter range, weight or rule picked for this firmware. Each [D] item rests on the [S] facts near it. None of them is a claimed historical practice.

Numbers marked "computed" were worked out from the formulas in section 1 at a clock of 1 773 400 Hz.

---

## 1. Hardware facts the recipes rely on

| Item | Fact | Src |
|---|---|---|
| AY clock (128K) | 1.7734 MHz, half the 3.5469 MHz master clock. Pentagon clones run it at 1.75 MHz (computed: about 23 cents flat). | [S1] |
| Frame tick | The 128K's 50 Hz interrupt runs at about 50.01 Hz (70 908 T-states per frame). Trackers update once per frame. | [S2] |
| Tone | 12-bit period, TP = R0/R1 (R2/R3, R4/R5). f = clock / (16·TP). Period 0 behaves like period 1. | [S3][S4] |
| Noise | One generator per chip. NP = R6 (5 bits, 1–31). LFSR rate = clock / (16·NP) (computed: NP 1 gives 110.8 kHz, NP 8 gives 13.9 kHz, NP 31 gives 3.6 kHz). The LFSR is 17 bits, with input bit0 XOR bit3. | [S3][S5] |
| Mixer | R7 is active low: bits 0–2 are tone A/B/C and bits 3–5 are noise A/B/C, where 0 means on. The channel output is (tone OR tone_off) AND (noise OR noise_off), so tone+noise gives a noise-gated square wave. | [S3][S6] |
| Volume | R8–R10 take 4 bits. Bit 4 = 1 hands the channel's volume to the envelope. Steps are logarithmic, about 3 dB each ("every 2 volume decrements cut the output volume in half"). | [S6][S7] |
| Envelope | One per chip, shared by every channel that sets bit 4. EP = R11/R12 (16 bits). The AY has 16 steps per ramp (the YM has 32). One ramp lasts 256·EP / clock, so a saw (shape 8/12) runs at clock/(256·EP) and a triangle (10/14) at clock/(512·EP) (computed from MAME's counter). EP 0 counts as half of EP 1. | [S3] |
| Envelope shapes (R13) | 0–3 `\___`, 4–7 `/___`, 8 `\\\\`, 9 `\___`, 10 `\/\/`, 11 `\```, 12 `////`, 13 `/```, 14 `/\/\`, 15 `/___`. | [S3] |
| Envelope restart | Writing R13 restarts the envelope, even with the same value. This is the basis of sync-buzzer. | [S8][S9] |
| Shared resources | Only tone can take a different value on each channel. Noise and envelope cannot. | [S10][S11] |
| PCM | Disable tone and noise (TP 0 also works), then write the volume register at sample rate. The result is 4-bit logarithmic, about 2–3-bit linear quality. Three channels summed give 608 levels. | [S7][S6][S11] |

**Constraint for 6 tracks.** One AY has 3 channels, 1 noise generator and 1 envelope. TurboSound (two AYs, used on ZX clones and the Next) is the period-plausible way to get 6 channels [S10][S12]. [D] Model two chips. Chip A carries tracks 1–3 and chip B carries tracks 4–6, and each chip has its own noise and envelope. The kit drawer must then respect two rules per chip: at most one "owner" of the envelope and at most one noise period at any instant (see section 4). If the emulator offers only one AY, the same rules apply across all six tracks, and a drum should take noise only while it sounds ("noise last writer wins").

### Tick table format (used by every recipe)

Vortex Tracker II and ProTracker 3 instruments ("samples") are lists of per-frame lines. Each line has:

- T/N/E flags (tone, noise, envelope on or off)
- a tone offset that is absolute (`_`) or accumulating (`^`)
- a noise/envelope offset, also absolute or accumulating
- a volume of 0–F with an optional per-line slide (`+`/`-`)
- a loop point [S10][S13]

Ornaments are separate per-frame semitone offset lists with a loop point [S11][S14]. PT3 effects include tone slide up/down, portamento, sample/ornament offset, vibrato (periodic sound on/off), envelope slide up/down and speed [S15][S14].

[D] Emulate exactly this model, so every recipe below is a generator that fills a small table:

```c
typedef struct {            // one frame (20 ms at 50 Hz)
  uint8_t  flags;           // bit0 T, bit1 N, bit2 E, bit3 tone-accumulate, bit4 noise-accumulate, bit5 retrigger-env
  int16_t  toneOfs;         // added to the note's TP (or to the running TP if accumulating)
  int8_t   noiseOfs;        // added to the base NP (clamped 1..31)
  uint8_t  vol;             // 0..15 (ignored when E)
} AyLine;

typedef struct {
  AyLine   line[16];        // 16 frames max = 320 ms. Loop pins the last lines.
  uint8_t  len, loop;
  uint8_t  envShape;        // R13, used if any line has E
  uint16_t envPeriod;       // R11/12, or 0 = derive from note (auto-env)
  uint8_t  autoNum, autoDen;// auto-env ratio (Furnace 29xy style) [S11]
  int8_t   orn[8]; uint8_t ornLen, ornLoop;  // semitone offsets
  uint8_t  noiseBase;       // NP
} AyRecipe;                 // about 80 bytes. Rebuild it from (seed, family) on demand, never store it.
```

[D] Store only `(family, 16-bit seed)` per track. The recipe can be regenerated deterministically at any time, so a kit costs 6×3 bytes.

[D] Optional "fast tick". A tone sweep stepped at 50 Hz sounds stepped, and that steppiness is authentic. Allow kick and tom families to tick at 2× or 4× (100 or 200 Hz) as a per-recipe flag, so smoother kicks become possible. Keep melodic voices at 50 Hz.

---

## 2. AY percussion recipes (10 families)

Values are [D] unless tagged. TP is the tone period and NP the noise period. "dv" means volume change per frame, and "len" is in frames.

Useful conversions (computed): TP 100 = 1108 Hz, TP 200 = 554 Hz, TP 400 = 277 Hz, TP 1000 = 111 Hz, TP 2000 = 55 Hz, TP 4095 = 27 Hz. An envelope decay of *t* ms needs EP ≈ 6.93·*t* (one frame ≈ EP 138).

### P1. Tone-sweep kick (the tracker standard)
- Source idiom: the Vortex Tracker beginner kick is a single looping line, `Tne +0D0^ … F-`. Tone is on, the period grows by 0x0D0 (208) every frame (accumulating, so the pitch falls), and the volume drops by 1 each frame [S13].
- Recipe:
  - TP0 = 150–500.
  - Per frame, either add a linear ΔTP of 96–320, or multiply by an exponential factor of 1.15–1.6 (in fixed point, `tp += tp*k>>8` with k = 38–154).
  - Clamp at TP 4095, then mute.
  - vol0 = 13–15, dv = −1 to −3. len = 4–12.
- Click variant: frame 0 adds N with NP 1–3 at full volume (a 20 ms "tick").
- Usable guard: TP must reach ≥ 1500 (≤ 74 Hz) before the volume falls below 6. Otherwise the result is a "zap", not a kick.

### P2. Envelope ("buzzer") kick
- Basis: the hardware envelope at audio rate gives saw or triangle tones [S16][S10], and VT/PT3 have envelope-slide effects [S15][S14]. A rising EP lowers the pitch.
- Recipe:
  - E only. Shape 8 (saw), 10 (triangle) or 12 (inverted saw).
  - EP0 = 3–12 (577–144 Hz for saw), growing per frame by ×1.2–×1.5, up to EP 60–140.
  - The envelope ignores channel volume [S10], so end the note on the last frame by writing shape 0 (decay) with EP 150–500 (22–72 ms tail).
  - len = 4–10.
- Needs the envelope. Exclusive with P2, P5-env, M3–M6 on the same chip.

### P3. Snare (tone + noise)
- Basis: tone and noise can be mixed on one channel, and noise shares the channel's volume [S10]. A snare-style hit uses noise period 5 with a fast envelope decay of about 40 ms [S17].
- Recipe:
  - Frame 0–1: T+N, TP 200–500, NP 3–10, vol 15.
  - Frames 2 and on: N only. NP drifts +0 or +1 per frame (accumulating, so it darkens). dv = −1 to −2. len = 5–14.
  - Body variant: keep T on all frames with a tone sweep of +20 to +60 per frame. Tone AND noise gives a gated, "crunchy" tone [S6].
  - Hardware-decay variant: N with E, shape 0, EP 200–700 (29–100 ms). This gives a smooth tail but needs the envelope.

### P4. Hats and cymbals (noise only)
- Source idiom: the Vortex Tracker beginner hat is a single `tNe` line with volume F sliding down [S13]. NP 1 is the brightest and 1F (31) the darkest [S10].
- Closed hat: N, NP 1–3, vol 11–15, len 1–3, dv −3 to −6.
- Open hat: N, NP 1–4, len 6–16, dv −1. Optional loop on the last line so the hat chokes when the next step on the track arrives.
- Cymbal or crash: N, NP 2–6, vol 15, len 16 (looped), dv −1 every 2 frames. Use an alternating NP offset of ±1 per frame for "shimmer".
- Accent: frame 0 can add T with a very short TP (20–60) to add a pitched edge.

### P5. Noise sweep ("Defender") and risers
- Source idiom: a sample that steps the noise offset by +1 every frame, accumulating, sweeps the noise frequency. The Vortex Tracker tutorial calls it a "Defender" sweep [S10].
- Recipe:
  - N, NP from 1 rising +1 per frame to 10–31 (falling pitch), or from 31 falling (riser).
  - vol 15 then dv −0 to −1. len 8–16.
- Industrial or breakcore variant: NP takes a random value from a 3–4 entry set on each frame.

### P6. Toms and tuned perc
- Recipe:
  - Like P1, but TP0 is tied to the drawn scale. Root, 5th or 3rd in octave 2–3 gives TP 420–1700.
  - Per frame ×1.03–×1.10. dv −1. len 6–14.
  - Optional N on frame 0 (NP 4–8).
- Tie to the boot scale: the tom TP comes from the same note table (section 6), so toms are always "in key".

### P7. Clap (multi-burst noise)
- Recipe:
  - N, NP 3–8, with a volume pattern of 2–3 bursts: `15,5,15,5,14` followed by a decay of dv −1 to −2 (len 8–14).
  - At 50 Hz each burst is 20 ms. With fast tick ×4 the bursts sit 5 ms apart.
- Sources cover only noise plus volume; the burst pattern itself is [D].

### P8. Metallic, bell and cowbell perc (ring/AND textures)
- Basis: a channel with both tone and envelope (`TnE`) gives ring-modulation-like tones. Changing the 1:1 ratio or the tone octave changes the timbre [S10]. Auto-envelope sets EP to the note times a fraction x/y [S11].
- Recipe:
  - T+E, shape 8 or 10. Auto-envelope ratio from {3/2, 5/4, 7/4, 5/3, 9/8}. Non-integer ratios give an inharmonic, metallic sound.
  - TP 100–400. len 3–8. End with shape 0 (EP 100–300).
- Envelope-free variant: alternate two TPs with a ratio of 1.3–1.6 every frame (a 2-entry ornament, see M2) under a fast volume decay.

### P9. Gated noise, glitch and "industrial"
- Basis: PT3 has a "periodical sound on/off" effect that sets how many frames sound and how many stay silent [S14]. Tone+noise is an AND gate [S6].
- Recipe:
  - N (optionally T+N with TP 30–120).
  - Volume gate pattern: an on/off bitmask over 8–16 frames from the PRNG, with at least 40% on.
  - NP can jump per frame within {1, 2, 5, 9, 17, 31}.
  - Optional ornament on the tone of ±12/±24.
- This suits the rhythmic-noise, industrial, breakcore and IDM styles.

### P10. Digidrum (PCM through the volume register)
- Basis: with tone and noise off, the volume register works as a 4-bit DAC [S6][S7]. Software sample playback is possible on all 3 channels at high CPU cost [S11]. Atari ST players call this "digidrums" [S9].
- Recipe:
  - At draw time, synthesize a short waveform such as a sine-sweep kick, a filtered noise snare or a hat.
  - Map each sample through a 256-entry LUT to 4-bit AY volume (log curve) [S7].
  - Rate 8–16 kHz, length ≤ 2048 samples. RAM is 1 KB if two samples are packed per byte.
  - Play it by writing R8/9/10 per sample on a channel with tone and noise disabled.
  - Optional: drive two channels for more levels [S7].
- [D] Mark it as the "digital" family and allow at most one digidrum per kit. It is the least Spectrum-typical, and it costs a whole channel while it plays.

### Per-family randomization summary [D]
| Family | Random params (ranges above) | Needs |
|---|---|---|
| P1 | TP0, sweep mode/amount, dv, len, click on/off | tone |
| P2 | shape, EP0, growth, tail EP, len | envelope |
| P3 | TP, NP0, NP drift, body on/off, dv, len, env-tail on/off | noise |
| P4 | NP, len, dv, shimmer, accent | noise |
| P5 | direction, NP range, random-set | noise |
| P6 | scale degree, octave, sweep, noise click | tone |
| P7 | NP, burst count/spacing, decay | noise |
| P8 | ratio, TP, tail, env/no-env | tone (± envelope) |
| P9 | gate mask, NP set, tone on/off | noise |
| P10 | synth type, pitch, decay, rate | channel PCM |

Default kit draw [D]: track 1 from {P1 70%, P2 20%, P10 10%}, track 2 from {P3 75%, P7 15%, P10 10%}, track 3 from {P4 80%, P9 20%}, track 4 from {P6, P5, P8, P9, P7} (weights by style). For rhythmic-noise and industrial styles, shift weight toward P9, P5 and P2.

---

## 3. AY melodic voices (9 families)

### M1. Square lead with software ADSR
- Basis: the hardware envelope is shared, so many programmers ignored it and shaped volume in software instead [S16].
- Recipe:
  - T, using the note TP.
  - Per-frame volume table: attack 0–2 frames to 13–15, decay at −1/frame to a sustain of 8–13, then hold. On step end, release at −2/frame.
  - Optional first frame T+N (NP 1–4) for a "chiff".

### M2. Arpeggio-chord lead (ornaments)
- Basis: fast arpeggios are the usual way to fake polyphony [S18]. Vortex Tracker ornament examples include a major 7 cycle (+0,+4,+7,+12,+7,+4,+0,−4,−7,−12,−7,−4), a choir-like octave toggle (+12,+0) and an "orchestral hit" (+48,+36,+24,+12,+0) [S10]. Ornaments affect only tone [S10].
- Recipe [D]:
  - Build the chord from the boot scale, not from fixed semitones. Take a stack of scale degrees, such as {0,2,4} (triad), {0,2,4,6} (7th), {0,4} (fifth) or {0,7} (octave), and convert it with the scale table. Every arpeggio is then diatonic.
  - Speed 1 frame per note (50 Hz) or 2. Pattern: up, down, up-down, or root-alternating (0,x,0,y).
  - Volume as M1.
- Usable guard: keep the top arpeggio note ≤ the B5 region so tuning stays within ~6 cents (section 6).

### M3. Buzzer bass (envelope as oscillator)
- Basis: running the envelope above 20 Hz gives saw- or triangle-like bass [S16]. Shapes 8/A/C/E repeat and are the ones used as tones. AutoEnv 1:1 matches the note, as in a saw bass at A-1 with shape 8 [S10]. Some musicians made "cool bases" this way [S19].
- Recipe:
  - E only. Shape 8 or 12 (saw) with EP = (TP+8)>>4. Shape 10 or 14 (triangle, one octave lower for the same EP) with EP = (TP+16)>>5.
  - Volume is fixed by the envelope, so loudness comes only from how many channels use it [S10].
  - Range: saw error is ≤ 13 cents up to B2 and ≤ 27 cents up to B3 (computed). [D] Restrict buzzer notes to MIDI 28–47 and transpose an octave down if needed.
- Exclusive use of the chip's envelope. Only one buzzer voice per chip at a time.

### M4. Buzzer + tone ("TnE", ring-mod bass/lead)
- Basis: tone with envelope gives ring-modulation colours, and changing the ratio or the tone octave changes the result [S10]. Auto-envelope ratio x/y [S11].
- Recipe:
  - T+E, shape 8/10/12/14.
  - EP = TP·y/(16·x) with x/y from {1/1, 2/1, 1/2, 3/2, 4/3}. Integer ratios give harmonic tones. Others belong in P8.
  - Tone at the note or an octave up.

### M5. Sync-buzzer
- Basis: writing R13 restarts the envelope, which gives sync effects [S8]. Atari ST "Sync Buzzer" is an envelope restart synchronized to the tone [S9].
- Recipe [D]:
  - E (± T).
  - Restart R13 at the note frequency. The emulator must provide a per-channel restart timer at TP·16 clocks.
  - Set EP *longer* than the note period (EP = k·TP/16 with k = 1.2–4), so each cycle is a truncated saw with a hard-sync timbre.
  - Sweep k by ±0.05–0.2 per frame for a "filter sweep".
- On a real 128K this needs cycle-timed CPU code, so it is a stretch but a documented scene effect.

### M6. "SID voice" (volume-register modulation)
- Basis: on the YM, toggling the volume register with a timer interferes with the chip's own square wave. Changing the phase offset between the two changes the effective duty cycle [S20].
- Recipe [D]:
  - T at the note.
  - A second timer at the same frequency toggles the volume between V and 0 (or V−6).
  - The phase offset of 5–45% sets a pulse-width-like timbre. Sweep the offset slowly for PWM.
- Needs a sub-frame timer in the emulator. Flag it as "ST-style".

### M7. Vibrato and portamento lead
- Basis: a looped sample alternating +2/−2 tone offset per frame gives vibrato. An accumulating `-001^` gives a slide [S10]. PT3 and VT have tone slides and portamento [S15][S14].
- Recipe [D]:
  - T.
  - Vibrato depth as a ±TP offset scaled to the note: `d = (TP*depth)>>10`, with depth chosen for 10–40 cents. A fixed TP offset would be far deeper in cents on high notes.
  - Rate: switch every 1–3 frames. Delay 4–12 frames.
  - Optional portamento from the previous *active* step's note at 1–3 semitones per frame. Since only active steps sound, glide only between notes that actually play.

### M8. Pluck, stab and hit
- Basis: the orchestral-hit ornament (+48…+0) paired with a fast-fading `TNe` sample [S10].
- Recipe:
  - Frame 0: T+N (NP 1–3), vol 15.
  - Ornament: a drop of +12→0, +24→+12→0 or the orchestral hit, at 1 frame per step.
  - Then T with dv −2 to −3. len 4–8.
- Good for both melodic tracks in IDM and breakcore.

### M9. Detuned unison (two channels)
- Basis: a beeper example detunes two counters slightly (244 vs 245) so their notes beat, about 0.5 Hz in that case [S21]. The same principle works with AY tone periods.
- Recipe [D]:
  - Same note on two channels with TP and TP+1 or +2. The beat rate grows with pitch.
  - Only allowed when a percussion channel on the same chip is idle, so treat it as a "rare" draw.

[D] Melodic draw weights: bass track from {M3 35%, M1 20%, M4 15%, M7 10%, M8 10%, M5 10%}. Lead track from {M1 25%, M2 25%, M7 20%, M8 15%, M4 10%, M6 5%}. When the kit already has an envelope user on the chip, re-draw any family that needs the envelope.

---

## 4. Kit-level rules [D]

1. **Envelope ownership per chip.** At most one family that uses the envelope per chip (P2, P3-env, P8-env, M3, M4, M5). If two would sound on the same frame, the later step wins and the other falls back to its envelope-free variant. This follows from the shared envelope [S10][S11].
2. **Noise ownership per chip.** Noise users share NP [S11]. Per frame, the most recently triggered noise user writes R6. Order the drums so the hat (NP 1–3) and the snare (NP 3–10) sit on different chips when possible.
3. **Tuning.** Toms (P6), metallic perc (P8) and kick end-pitch (P1, P2) pick their TP from the scale, at root or 5th, so the kit stays in key with the boot scale.
4. **Loudness.** The 16 volume levels are logarithmic [S7]. Normalize each recipe so its frame-0 volume is 13–15, and scale only by subtracting from the volume. Never multiply.
5. **Guard tests.** After drawing, check simple invariants such as kick end TP ≥ 1500, hat len ≤ 3 for closed, and ≥ 1 frame with vol ≥ 10. Re-draw with seed+1 on failure. This keeps "thousands of distinct sounds" always usable.

---

## 5. Beeper (48K, 1-bit) recipes

Facts. The beeper is a single bit at port 254 (0xFE, bit 4) driving the speaker [S21]. Multi-voice music comes from software mixing:

- **Pulse interleaving** (PIM) switches between voices at very high rates [S22][S21].
- **The pin pulse method** (PPM) ORs very narrow pulses [S22].

Narrower duty cycles sound quieter and more "reedy/nasal", while 50% sounds "rounded/clarinet-like". Duty doubles as volume control [S22]. Tritone offers 8 duty settings from 50% to about 8% [S23]. Furnace's beeper engines are "6 channels of narrow pulse wave and click drums" and QuadTone with variable duty and 1-bit PCM drums [S24]. Click drums *interrupt* the tone engine while they play [S25].

### B1. Click kick (utz `kick`)
- Parameters [S25]: 8-bit start pitch, sweep speed (a bit mask, so more bits means faster), 4 decay modes (none, linear, linear×2, exponential), 3-bit volume (1–7) and length.
- Draw [D]: pitch 0x40–0xFF, sweep 1–3 bits, decay from the 4 modes, vol 4–7, length short (about 10–40 ms).

### B2. Click noise (utz `noise`)
- Parameters [S25]: volume 1–7, pitch 1–255 (1 = highest) and length.
- Draw [D]: hats with pitch 1–4 and a short length, snares with pitch 6–30 and a longer length.

### B3. Kick+noise drum (utz `ud`)
- Parameters [S25]: separate kick and noise volumes (0–15 each, combined ≤ 255 in its encoding), kick sweep speed, kick start pitch, noise divider and 16-bit length.
- Draw [D]: snare = kick vol 3–6 and noise vol 8–12, kick = kick vol 12–15 and noise 0–3.

### B4. 1-bit PWM sample drum
- Parameters [S25]: utz `pwm` plays PWM data at 31 250 Hz with 3-bit volume. QuadTone has 1-bit PCM drums [S24].
- Draw [D]: synthesize at draw time (as P10) and encode as pulse widths.

### B5. Pulse-width tone colours
- [S22][S23] Duty from 50% to about 6%. A PWM *envelope* that narrows over time acts as a decay that also turns the sound reedier [S22].
- Recipes [D]:
  - "Clarinet" 50% fixed.
  - "Reed" 12.5%.
  - "Pluck" 50%→6% over 6–10 frames.
  - "Swell" 6%→25%.

### B6. Pin-pulse chord
- [S22] OR-mix 2–5 voices with narrow duty (≤ 12.5%). Distortion grows with the number of voices and with width.
- [D] Use it for the lead track's chord stabs, voiced from scale degrees as in M2.

### B7. Sliding-tone drum
- [S23] Tritone users recommend a tone "quickly sliding down" in place of its weak built-in drums.
- [D] Pitch 400–1200 Hz falling to 40–80 Hz over 30–80 ms, duty 25–50%.

### B8. Frame arpeggio
- [S26] Romford fakes chords by switching notes every 1/50 s.
- [D] Identical to M2 on a single beeper voice.

### B9. Detuned beat
- [S21] Two counters one step apart (244/245) beat slowly.
- [D] Use it for "thick" bass.

[D] Emulation note. Generate 1-bit output at a high internal rate and low-pass it. Hackaday points out the Spectrum's output filtering and the frequent obvious aliasing [S21]. Troise notes that emulation and real machines can differ greatly (Follin's *Chronos*) [S22].

---

## 6. Note frequency → AY tone period (1.7734 MHz)

Formula [S3][S4]: `TP = round(clock / (16·f))`, `f = 440·2^((m−69)/12)`. Use rounding, not floor (floor gives A4 = 251 rather than 252).

Base octave C1–B1 (MIDI 24–35), computed:
`3389, 3199, 3019, 2850, 2690, 2539, 2397, 2262, 2135, 2015, 1902, 1795`

The lowest playable tone is 27.07 Hz (TP 4095), roughly A0 (TP 4030). C0–G#0 need TP > 4095 and cannot be played [S4].

Higher octaves with rounding shift (exact to ±1 period of the direct formula, computed):

```c
static const uint16_t TP_C1[12] = {3389,3199,3019,2850,2690,2539,2397,2262,2135,2015,1902,1795};
static inline uint16_t ayPeriod(uint8_t midi) {           // midi 24..119
  uint8_t oct = (midi - 24) / 12, pc = (midi - 24) % 12;
  uint16_t p = TP_C1[pc];
  return oct ? (p + (1u << (oct - 1))) >> oct : p;
}
static inline uint16_t envSaw(uint16_t tp) { return (tp + 8) >> 4; }   // shapes 8/12
static inline uint16_t envTri(uint16_t tp) { return (tp + 16) >> 5; }  // shapes 10/14
```

Accuracy (computed, worst case per octave):

| Octave (MIDI) | Tone error | Saw-buzzer error |
|---|---|---|
| 1 (24–35) | 0.4 c | 5.7 c |
| 2 (36–47) | 0.8 c | 12.9 c |
| 3 (48–59) | 1.7 c | 27 c |
| 4 (60–71) | 3.2 c | 33 c |
| 5 (72–83) | 5.7 c | 103 c |
| 6 (84–95) | 12.9 c | unusable |
| 7 (96–107) | 27 c | unusable |

High-note issue. One period step equals 4 cents at TP 424 (C4), 16 cents at TP 106 (C6) and 32 cents at TP 53 (C7) (computed). Above C6 the scale goes audibly out of tune and arpeggio intervals smear.

[D] Recommendations:
- Keep lead notes ≤ B5 and ornament peaks ≤ B6.
- Keep buzzer bass ≤ B2.
- Envelope triangles lose one more octave.
- PT3 itself shipped several alternative note tables (PT, ST, ASM, REAL) [S14]. If the "real" flavour matters, use the computed equal-tempered table above.
- For a Pentagon mode, use clock 1 750 000. The shift is about 23 cents [S1].

---

## 7. Melody generator for the 12-step motif

### 7.1 Scales (drawn once at boot, with the root) [D weights, S intervals]

Interval sets come from [S27] (modes), [S28] (pentatonics) and [S29] (in scale). Pentatonics leave out the semitones next to the tonic and the tritone [S28]. That makes them the safest for subset playback, so they get the most weight.

| Scale | Semitones | Weight | Fits |
|---|---|---|---|
| Minor pentatonic | 0 3 5 7 10 | 20 | all styles |
| Aeolian (natural minor) | 0 2 3 5 7 8 10 | 16 | techno, breakbeat |
| Dorian | 0 2 3 5 7 9 10 | 14 | breakbeat, IDM |
| Phrygian | 0 1 3 5 7 8 10 | 10 | industrial, rhythmic noise |
| Major pentatonic | 0 2 4 7 9 | 10 | chiptune-bright, IDM |
| Ionian (major) | 0 2 4 5 7 9 11 | 8 | chiptune-bright |
| Mixolydian | 0 2 4 5 7 9 10 | 8 | breakbeat |
| In scale (Japanese) | 0 1 5 7 8 | 7 | industrial, IDM |
| Lydian | 0 2 4 6 7 9 11 | 5 | IDM |
| Locrian | — | 0 | excluded: its diminished tonic triad cannot cadence [S27] |

Stability weights per pitch class come from the Krumhansl–Kessler probe-tone profiles [S30]. The major profile (tonic first) is 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88. The minor profile is 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17. [D] Use them ×10 as `uint8_t`, with minor for scales that have a ♭3 and major otherwise, to weight notes on strong steps.

### 7.2 What the research suggests

- Melodic intervals cluster at small sizes, peaking near 2 semitones (a scale step) [S31].
- The tendency for a skip to be followed by a reversal is explained by range (tessitura) constraints and regression toward the middle [S32]. So **keep a narrow range and pull notes toward the centre**. Contours then stay natural even after steps are removed, because removing steps turns steps into skips but cannot push the line out of its range.
- Arch-shaped and descending phrase contours are commonly reported, though their status as a universal is disputed [S33].
- Euclidean rhythms E(k,12) match traditional patterns, for example E(5,12) (Venda clapping) and E(7,12) (West African bell) [S34]. That makes them a principled default for "which steps play".

### 7.3 Design rules [D]

1. **Grid.** 12 steps = 3 cells of 4 (for "4-feel" styles: techno, breakbeat) or 4 cells of 3 (for "3-feel": IDM, breakcore). Cell starts are strong steps. Step 0 is the strongest.
2. **Anchors.** Step 0 is the tonic. The middle strong step (6, or step 4/8 for 3 cells) is the 5th, tonic or 3rd, weighted by K–K. Step 11 must be ≤ 2 scale steps from the tonic so the loop closes smoothly back into step 0.
3. **Motion.** Moves are measured in scale degrees: 0 (repeat) 15%, ±1 50%, ±2 22%, ±3/±4 13%. A leap ≥ 3 is followed by a ±1 step in the opposite direction.
4. **Range and regression.** Lead span ≤ 9 scale degrees, bass span ≤ 7. If a note sits more than span/3 from the centre, double the probability of moving toward the centre.
5. **Motif development.** Generate cell A, then build the rest from a form chosen from {A A' B A'', A A' A'' B, A B A B'}. Here A' = A transposed by ±1 or ±2 degrees (a sequence), A'' = A with its last note changed toward the cadence, and B = a new cell or A inverted. This keeps 12 notes coherent, and any subset still exposes repetitions of the same shape.
6. **Subset robustness.** Any two notes might become neighbours. Score every pair (i<j) with distance d = j−i ≤ 5, weighted 6−d:
   - interval in semitones mod 12 = 6 (tritone): +8
   - 11 or 1 (major 7th / minor 9th compound): +5
   - |interval| > 12: +6
   - Notes on strong steps that are 1 or 6 semitones from the root: +4. This rule is skipped when the scale contains ♭2, as Phrygian and In do, because there that interval is the colour.
   - More than 3 consecutive identical notes: +3. Repeated cell shape: −2.

   Take the best of N candidates by total score. Candidates are cheap, since only 12 bytes are needed per line.
7. **Bass vs lead.**
   - The bass uses degrees 0, 4 (5th) and 2 more often (×2 weight) and moves at most ±4 degrees.
   - The lead follows the full rules.
   - Their strong-step notes should not form a tritone or a semitone with each other. Check this once after both lines are drawn, and re-draw the lead on failure.
8. **Registers.**
   - Bass root: the lowest instance of the root pitch class ≥ MIDI 28 (E1). This keeps it within the buzzer-safe range up to B2 (section 6).
   - Lead root: the first root ≥ MIDI 60, with a span up to +17 semitones, capped at MIDI 83.
   - [D] One optional octave-up variant per draw.
9. **Default active steps.**
   - Bass: E(k,12) with k ∈ {3,4,5}, rotated so step 0 is on.
   - Lead: E(k,12) with k ∈ {5,7,9}, at a rotation where step 0 is on and at least one cell start is off. That gives interlock with the bass.
   - Style biases: techno → bass k=4 (four-on-floor across 12 = every 3rd step); breakbeat → k=5; IDM/breakcore → k=7 with a random rotation; rhythmic noise → bass k=3, lead k=5.
   - Always set step 11 active if its note is the cadence note and k ≥ 5.

### 7.4 Pseudocode (fixed-point C, tiny RAM)

```c
// State: 12 notes per melodic track (int8 semitone offset from root), 12-bit mask of default steps.
typedef struct { uint8_t n; uint8_t pc[7]; uint8_t minor; } Scale;  // pcs ascending from 0

static uint32_t rng;                        // xorshift32, seeded from track seed
static inline uint32_t rnd(void){ rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; return rng; }
static inline int8_t pick(const uint8_t *w, uint8_t n){        // weighted choice, weights sum <= 255
  uint16_t s=0; for(uint8_t i=0;i<n;i++) s+=w[i];
  uint16_t r = rnd() % s; for(uint8_t i=0;i<n;i++){ if(r<w[i]) return i; r-=w[i]; } return n-1;
}
static const uint8_t KK_MAJ[12]={64,22,35,23,44,41,25,52,24,37,23,29};   // Krumhansl-Kessler x10 [S30]
static const uint8_t KK_MIN[12]={63,27,35,54,26,35,25,48,40,27,33,32};

// degree (may be negative or above n) -> semitone offset from root
static int8_t deg2semi(const Scale *s, int8_t d){
  int8_t o = 0; while(d<0){ d+=s->n; o-=12; } while(d>=s->n){ d-=s->n; o+=12; }
  return o + s->pc[d];
}

static void makeCell(int8_t *cell, uint8_t len, int8_t start, int8_t center, uint8_t span){
  static const int8_t MV[7]={0,1,-1,2,-2,3,-3}; static const uint8_t MW[7]={15,25,25,11,11,7,6};
  int8_t d = start, lastLeap = 0;
  for(uint8_t i=0;i<len;i++){
    cell[i]=d;
    uint8_t w[7]; for(uint8_t k=0;k<7;k++){
      int8_t nd = d + MV[k]; w[k]=MW[k];
      if (nd > center + span/2 || nd < center - span/2) w[k]=0;            // range clamp
      else if ((nd-center)*(d-center) > 0 && (d>center? d-center: center-d) > span/3
               && (nd>center? nd-center: center-nd) < (d>center? d-center: center-d)) w[k]*=2; // regression
      if (lastLeap && (MV[k]==0 || (MV[k]>0)==(lastLeap>0) || MV[k]>1 || MV[k]<-1)) w[k]>>=2; // gap-fill
    }
    int8_t mv = MV[pick(w,7)]; lastLeap = (mv>=3||mv<=-3)? mv:0; d += mv;
  }
}

static uint16_t score(const int8_t *semi, const Scale *s, uint8_t cellLen){
  uint16_t c=0;
  for(uint8_t i=0;i<12;i++) for(uint8_t j=i+1;j<12 && j-i<=5;j++){
    int8_t iv = semi[j]-semi[i]; uint8_t a = iv<0?-iv:iv, m=a%12, w=6-(j-i);
    if(m==6) c+=8*w; else if(m==1||m==11) c+=5*w; if(a>12) c+=6*w;
  }
  for(uint8_t i=0;i<12;i+=cellLen){ uint8_t m=((semi[i]%12)+12)%12;
    if((m==1 && s->pc[1]!=1) || m==6) c+=4*6; }
  for(uint8_t i=3;i<12;i++) if(semi[i]==semi[i-1]&&semi[i]==semi[i-2]&&semi[i]==semi[i-3]) c+=3*6;
  return c;
}

void genLine(int8_t out[12], const Scale *s, uint32_t seed, uint8_t isBass, uint8_t cellLen){
  int8_t best[12]; uint16_t bestScore=0xFFFF; rng = seed|1;
  uint8_t span = isBass? 7: 9; int8_t center = isBass? 1: 2;    // degrees above root
  for(uint8_t cand=0; cand<24; cand++){
    int8_t deg[12]; uint8_t cells = 12/cellLen;
    makeCell(deg, cellLen, 0, center, span);                      // A starts on tonic
    uint8_t form = rnd()%3;                                       // AA'BA'', AA'A''B, ABAB'
    int8_t t = (rnd()&1)? 1: (rnd()&1? 2: -1);                    // sequence transposition
    for(uint8_t c=1;c<cells;c++){
      int8_t *dst=deg+c*cellLen; uint8_t isB = (form==0&&c==2)||(form==1&&c==cells-1)||(form==2&&(c&1));
      if(isB) makeCell(dst, cellLen, deg[c*cellLen-1] + ((rnd()&1)?1:-1), center, span);
      else for(uint8_t k=0;k<cellLen;k++) dst[k]=deg[k]+ (c==1? t: 0);
    }
    // anchors: middle strong step -> 5th/3rd/tonic, last note within 2 degrees of tonic
    uint8_t mid = (cells/2)*cellLen; const uint8_t AW[3]={45,30,25};
    static const int8_t AD[3]={4,0,2}; deg[mid] = AD[pick(AW,3)];
    if(deg[11] > 2) deg[11] = 1 + (rnd()&1); if(deg[11] < -2) deg[11] = -1;
    if(isBass) for(uint8_t i=0;i<12;i+=cellLen) if(rnd()&1) deg[i] = (rnd()&1)? 0: 4;
    int8_t semi[12]; for(uint8_t i=0;i<12;i++) semi[i]=deg2semi(s,deg[i]);
    uint16_t sc = score(semi, s, cellLen);
    if(sc<bestScore){ bestScore=sc; for(uint8_t i=0;i<12;i++) best[i]=semi[i]; }
  }
  for(uint8_t i=0;i<12;i++) out[i]=best[i];
}

uint16_t euclid12(uint8_t k, uint8_t rot){               // Bjorklund-equivalent bucket method [S34]
  uint16_t m=0; for(uint8_t i=0;i<12;i++) if(((i*k)%12) < k) m |= 1u<<((i+rot)%12);
  return m;                                               // rot chosen so bit 0 is set
}
```

The working memory is about 60 bytes on the stack. Candidate count, weights and penalties are the tuning knobs.

[D] Audition check before committing weights: render 50 seeds × {default subset, 3 random subsets} per style, and listen for awkward joins.

---

## 8. Notes on the named musicians and trackers

- **Tim Follin.** His early beeper routines mixed several voices in software; Troise discusses his "ch routine" and *Chronos* [S22]. Forgotten Computer cites a 3-channel Follin routine from 1987 [S21]. A video description of *Agent X II* (128K) says the AY is used for the snare drums alongside the beeper [S35]. I found no accessible primary description of his AY instrument settings.
- **Ben Daglish.** He preferred the AY's timbre over the YM's, as quoted by Sergey Bulba [S19]. I found no accessible primary description of his drum or instrument settings.
- **David Whittaker.** I found nothing citable about his AY instrument techniques, so nothing is claimed here.
- **Trackers.** Sample and ornament semantics come from the Vortex Tracker II tutorials [S10][S13]. The effect list comes from [S15], and the PT3 internals from Weaver's reverse-engineered notes [S14]. Envelope and noise sharing and auto-envelope come from the Furnace docs [S11].
- **Gap.** Per-musician AY drum recipes are poorly documented online. The best primary material would be the instruments inside real `.pt3` files from zxtunes.com, which load in Vortex Tracker [S13]. Analysing a few dozen would let us calibrate the [D] ranges above against real practice.

---

## Sources

- [S1] AY and YM clock speeds: https://maidavale.org/blog/ay-and-ym-clock-speeds/
- [S2] World of Spectrum, 128K ZX Spectrum reference: https://worldofspectrum.org/faq/reference/128kreference.htm
- [S3] MAME `ay8910.cpp` (counter behaviour, period 0, envelope shapes, 16 vs 32 steps): https://raw.githubusercontent.com/mamedev/mame/master/src/devices/sound/ay8910.cpp
- [S4] Tone formula with clock 1773400 / 16 (SuperCollider issue): https://www.github.com/supercollider/sc3-plugins/issues/348 ; Wikipedia, General Instrument AY-3-8910: https://en.wikipedia.org/wiki/General_Instrument_AY-3-8910
- [S5] MAME `ay8910.h` (17-bit LFSR, bit0 XOR bit3): https://raw.githubusercontent.com/mamedev/mame/master/src/devices/sound/ay8910.h
- [S6] CPCWiki, PSG (R7 bits, samples via volume registers): https://cpcwiki.eu/index.php/PSG (also via MAME mixer code [S3])
- [S7] Grauw, Playing samples on the PSG: https://map.grauw.nl/articles/psg_sample.php
- [S8] Alive (Atari), YM sampling and sync tricks: https://alive.atari.org/alive9/ymsamp.php
- [S9] ym2149 Rust crate, architecture (Sync Buzzer = envelope restart, DigiDrum): https://docs.rs/crate/ym2149/0.7.1/source/ARCHITECTURE.md
- [S10] Battle of the Bits, "I am new to Vortex Tracker": https://battleofthebits.com/lyceum/View/I+am+new+to+Vortex+Tracker
- [S11] Furnace docs, AY-3-8910: https://raw.githubusercontent.com/tildearrow/furnace/master/doc/7-systems/ay8910.md
- [S12] Klive IDE book, AY chapter (Next's three AYs, TurboSound, PT3/STC/ASC): https://kliveide.net/en/book/17-ay/
- [S13] Garvalf, Vortex Tracker article (kick `Tne +0D0^`, hat `tNe`, sample line fields): http://garvalf.online.fr/index.php?page=articles_vortex_tracker.en
- [S14] PT3 format notes (V. Weaver, mirrored): https://git.applefritter.com/Apple-2-SW/dos33fsprogs/raw/commit/02bd94e902301b463ee6b3cdb958c70e5a4b5d6b/megademo/music/pt3.notes ; table-name mapping: https://bazaar.launchpad.net/~amaurycarvalho/midi2pt3/trunk/view/head:/pt3_file_format.txt
- [S15] Battle of the Bits, Vortex Tracker II effects commands: https://battleofthebits.com/lyceum/View/Vortex%20Tracker%20II%20Effects%20Commands
- [S16] Wikipedia, AY-3-8910 (envelope above 20 Hz for bass; software volume): https://en.wikipedia.org/wiki/General_Instrument_AY-3-8910
- [S17] zx-kit audio docs (snare noise period 5 with ~40 ms envelope; hobby library, used for one example only): https://raw.githubusercontent.com/zrebec/zx-kit/HEAD/docs/audio.md
- [S18] Wikipedia, Chiptune (quick arpeggios for polyphony): https://en.wikipedia.org/wiki/Chiptune
- [S19] AY vs YM differences (Bulba; Daglish quote; envelope basses): https://maidavale.org/blog/ay-ym-differences/
- [S20] Pouët, YM6 SID-Voice effect thread: https://www.pouet.net/topic.php?which=9380
- [S21] Forgotten Computer, retro sound (ZX beeper, PIM, detune beat, Follin 1987): http://forgottencomputer.com/retro/sound/ ; Hackaday summary: https://hackaday.com/2022/01/20/when-a-single-bit-was-enough-into-the-sound-of-the-zx-spectrum
- [S22] B. Troise, "The 1-Bit Instrument", Journal of Sound and Music in Games 1(1), 2020: https://www.gwern.net/doc/cs/hardware/2020-troise.pdf
- [S23] Battle of the Bits, Tritone: https://battleofthebits.com/lyceum/View/Tritone
- [S24] Furnace docs, ZX Spectrum beeper: https://tildearrow.org/furnace/doc/latest/7-systems/zxbeep.html
- [S25] utz, ZX-Spectrum-1-Bit-Routines, `CLICK_DRUMS` (kick, noise, ud, pwm): https://github.com/utz82/ZX-Spectrum-1-Bit-Routines
- [S26] Romford beeper tracker instructions: https://romford.zxdemo.org/instructions.html
- [S27] Wikipedia, Mode (music): https://en.wikipedia.org/wiki/Mode_(music)
- [S28] Wikipedia, Pentatonic scale: https://en.wikipedia.org/wiki/Pentatonic_scale
- [S29] Wikipedia, In scale: https://en.wikipedia.org/wiki/In_scale
- [S30] Krumhansl–Kessler profiles (as reproduced in MuseScore keyfinder): https://sources.debian.org/src/musescore/2.0.3%2Bdfsg1-2/libmscore/keyfinder.cpp ; AMADS profiles: https://music-computing.github.io/amads/_autosummary/amads.pitch.key.profiles.html
- [S31] Vos & Troost (1989), summarized by R. Parncutt on AUDITORY: https://auditory.org/postings/1998/512.html
- [S32] von Hippel & Huron (2000), "Why do skips precede reversals?", Music Perception 18(1): https://scilit.com/publications/d61da2e28fb69e0f7a57e22fd7fd1969 ; discussion: https://shanahdt.github.io/mus-345-445/emp_methods_workshop/regression_in_music.html
- [S33] Huron (1996), "The Melodic Arch in Western Folksongs" (bibliographic entry): https://bibbase.org/network/publication/huron-themelodicarchinwesternfolksongs-1996 ; critique: https://arxiv.org/abs/2604.13119
- [S34] G. Toussaint, "The Euclidean Algorithm Generates Traditional Musical Rhythms" (2005): https://cgm.cs.mcgill.ca/~godfried/publications/banff.pdf
- [S35] Agent X II (128K) oscilloscope video description: https://www.letsplayindex.com/video/tim-follin-agent-x-ii-zx-spectrum-128-oscilloscope-visualization-F1e2MOeo5eU
