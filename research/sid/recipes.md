# C64 SID flavour: sound recipes

Groundwork for a Commodore 64 (SID 6581/8580) flavour of 12-Step Program. It covers what to play on an emulated SID voice, one voice per track, not the emulator itself. It follows the layout of `research/zx-spectrum/recipes.md`: one tick-table format, percussion families P1.., melodic families M1.., a randomization summary and kit-level rules.

The file uses three tags:

- **[S]** marks a fact from a numbered source in the list at the end, for example [S3].
- **[D]** marks a design proposal: a range, weight or rule picked for this firmware. None is a claimed historical practice.
- **[unverified]** marks a claim I could not confirm in a primary source (usually a widely repeated scene belief, or a forum or search-snippet claim).

"Computed" numbers come from the formulas in section 1 at the PAL clock of 985 248 Hz.

**Calibration data.** Besides the docs, I decoded the instruments of the ten example songs shipped with GoatTracker 2 (`examples/*.sng`, 208 instruments, mostly by Cadaver) [S2]. Values quoted as "GT2 example" come from that dump. They are real tracker practice, not my invention.

---

## 1. Hardware facts the recipes rely on

| Item | Fact | Src |
|---|---|---|
| Voice | 3 voices, each with a phase-accumulating oscillator, a waveform selector, an ADSR envelope and a 12-bit pulse width. One multimode filter is shared by all three. | [S9][S5] |
| Pitch | 16-bit frequency register. f = reg × clock / 2^24, so reg ≈ f × 17.03 on PAL (computed), or about 0.0587 Hz per unit. The range is roughly 0.06–3 900 Hz. | [S9] |
| Control register | Bit 0 gate, 1 sync, 2 ring, 3 test, 4 triangle (`$10`), 5 saw (`$20`), 6 pulse (`$40`), 7 noise (`$80`). So `$41` = pulse+gate, `$81` = noise+gate, `$11` = triangle+gate, `$21` = saw+gate. | [S1][S5] |
| Combined waveforms | Triangle, saw and pulse can be selected together (`$31`, `$51`, `$61`, `$71`). The result is not a sum but a wired-AND-like mix, quieter and chip-dependent. 8580 combined waves are louder and clearer. | [S1][S5][S9] |
| Noise | A 23-bit LFSR clocked from the oscillator accumulator, so the frequency register sets noise "pitch"/brightness. Only 8 bits of it reach the output. Combining noise with another waveform can zero the LFSR until it "locks up", and only the test bit restarts it. | [S5] |
| Test bit | Resets the oscillator accumulator to zero and holds it there. It does not touch the envelope. It also refills the noise LFSR. | [S5] |
| Ring modulation | Affects only waveforms that contain triangle. The triangle's fold is XORed with the MSB of the neighbouring oscillator (1→2, 2→3, 3→1). Only the modulator's frequency matters, not its waveform. | [S5][S1] |
| Hard sync | Resets the carrier's accumulator each time the neighbouring oscillator's MSB goes high. Again only the modulator's frequency matters. Ring and sync can be combined. | [S5] |
| ADSR | 4 bits each. Attack times (PAL): 2, 8, 16, 24, 38, 56, 68, 80, 100, 250, 500, 800 ms, 1, 3, 5, 8 s. Decay and release take 3× as long and are exponential-ish (piecewise). Sustain is 16 levels (`$0`–`$F` → envelope `$00`–`$FF`). | [S5][S8] |
| Release/decay in frames | Decay or release 0 ≈ 6 ms, 2 ≈ 48 ms (2 frames), 4 ≈ 114 ms (6 frames), 6 ≈ 204 ms (10), 8 ≈ 300 ms (15), 9 ≈ 750 ms (37), A ≈ 1.5 s (75). (Computed from 3× the attack table.) | [S5] (computed) |
| ADSR delay bug | The envelope's rate counter is never reset. When a new phase has a shorter period than the counter's current value, the counter wraps through 2^15 first, which can delay a note by up to 32.8 ms. Hard restart exists to prevent it. | [S5][S8] |
| Filter | 12 dB/oct LP and HP, 6 dB/oct BP, combinable (LP+HP = notch). 11-bit cutoff, 4-bit resonance, per-voice routing bits. 6581: nonlinear cutoff curve with about a 200 Hz floor, distortion, and resonance that changes little until a point. 8580: near-linear, goes close to 0 Hz but tops out around 12–13 kHz, cleaner, stronger resonance. | [S5][S9] |
| Volume / digis | `$D418` low nibble is master volume. Writing it at audio rate plays 4-bit samples (clicks on the 6581, much quieter on the 8580). | [S5][S13] |
| Frame rate | Players run once per 50 Hz PAL frame. "Multispeed" players run 2×, 4× or more per frame. | [S1] |

**Constraint for 6 tracks.** A real SID has 3 voices and 1 shared filter. [D] The instrument gives each of its 6 tracks one SID-style voice, a private hidden modulator oscillator for ring and sync (so the 1→2→3→1 pairing constraint disappears), and optionally its own filter. Treat that per-track filter as a liberty taken for playability. Rule K3 (section 4) limits how many tracks may use it at once, which keeps the kit plausible and avoids mud.

### 1.1 Hard restart, gate and first-frame tricks

These matter more for SID drums than any single waveform choice, because the SID envelope is what makes or breaks a sharp attack.

- **Classic hard restart.** Set AD and SR to `$00` (or only SR) and clear gate at least 2 frames (40 ms) before the next note. This always works, whatever the previous and next ADSR values [S5]. Codebase64's article writes ADSR and gate-off on frame −2, nothing on frame −1, and the new note's AD/SR + gate on frame 0 [S10].
- **HR ADSR value.** GoatTracker's default HR ADSR is `$0F00` (AD=`$0F`, SR=`$00`). `$0000` is "probably too hard to be useful", `$0F01` is softer, and `$000F` makes "the note start very pronounced" [S1]. SID Factory II's default driver uses `$0F00` "which brings the note down fast", triggered exactly two frames before the note [S7]. Cadaver lists `$0000`, `$0F00` and `$F800` as presets [S4]. A search snippet of the SID-Wizard guide also gives `$0F00` and `$F800` as common values [unverified: I could not open that PDF].
- **Test-bit hard restart (JCH/DMC style).** At least 2 frames before: HR ADSR and gate off. Frame 0 of the note: write AD, SR, then `$09` (test + gate) to the control register. Frame 1: the instrument's real waveform, which is when the note becomes audible. Cadaver says it "works reliably on PAL machines only, but gives a nice sharp sound" [S4]. In GoatTracker this is the instrument's "1st frame wave" parameter, "usually `$09`" [S1].
- **Real practice.** Of 208 GT2-example instruments, 205 use gate timer `$02` (HR + gate-off 2 frames before the next note). 175 use first-frame wave `$09` and 29 use `$19` (test + gate + triangle) [S2].
- **"Sexy start".** Many players write AD+SR before gate and so trigger the delay bug on purpose. Frame 1 is then silent, and only the last 7–8 ms of frame 2 sound, which gives a very short, percussive first wavetable row. "Usually high-pitched white noise is placed here" [S5]. A one-frame SR=`$0F` before the note forces this behaviour [S5].
- **Attack-0 pitfall.** With attack 0 in multispeed tunes, the first wavetable row can be very quiet. The fix is to add `E9 00` (inaudible test+gate) rows at the start of the wavetable [S1].
- **Gate-off inside the table.** Drum tables clear gate mid-sound (`41`→`40`, `81`→`80`) to start the release phase on a chosen frame. This appears in the GoatTracker readme snare [S1] and in nearly every GT2-example drum [S2]. Hubbard's drum routine writes the waveform with gate masked off (`and #$fe`) on every frame after the first [S3].

[D] Emulation choices:

1. Model the delay bug as a switchable "authentic" option, default on, so "sexy start" behaviour comes for free.
2. Always run HR on every track, 2 frames before the next active step (fewer if the step is shorter than 3 frames).
3. Per recipe, draw HR ADSR from {`$0000` 15%, `$0F00` 60%, `$0F01` 15%, `$F800` 10%} and the first-frame wave from {`$09` 85%, `$19` 15%}.

### 1.2 Tick table format (used by every recipe)

GoatTracker 2 instruments have 9 bytes: AD, SR, wavetable pointer, pulsetable pointer, filtertable pointer, vibrato (speedtable pointer), vibrato delay, HR/gate timer, and first-frame wave [S1]. The tables are [S1]:

- **Wavetable.** Left byte: `00` no change, `01`–`0F` delay 1–15 frames, `10`–`DF` waveform (control register value), `E0`–`EF` inaudible waveform `$00`–`$0F`, `FF` jump. Right byte: `00`–`5F` relative note up, `60`–`7F` relative note down, `80` keep frequency, `81`–`DF` absolute note C#0–B-7. The wavetable is never skipped, "so arpeggios/drumsounds should always play OK".
- **Pulsetable.** `8X`–`FX yy` sets pulse width to `$Xyy`. `01`–`7F ss` adds signed `ss` per frame for that many frames. `FF` jump.
- **Filtertable.** `80`–`F0 rc` sets the passband (`$90` LP, `$A0` BP, `$C0` HP, combinable) with r = resonance and c = channel mask. `00 cc` sets the cutoff high byte. `01`–`7F ss` modulates the cutoff. `FF` jump.
- **Speedtable (vibrato).** `XX YY`: XX frames until the direction changes, YY added to pitch per tick. `$80` in XX makes the depth note-independent [S1].

SID-Wizard uses the same idea, with a combined waveform/arpeggio/detune table plus pulse and filter programs. It adds per-instrument HR ADSR, a HR timer (0–2 frames) and a table speed above 1× ("PW-multispeed") [S6].

Absolute note bytes used below (GoatTracker numbering: `$80`+semitones from C-0, A-4 = 440 Hz [S1]):

| byte | note | Hz | byte | note | Hz |
|---|---|---|---|---|---|
| `88` | G#0 | 26 | `B0` | C-4 | 262 |
| `90` | E-1 | 41 | `C0` | E-5 | 659 |
| `94` | G#1 | 52 | `C8` | C-6 | 1047 |
| `98` | C-2 | 65 | `CC` | E-6 | 1319 |
| `A0` | G#2 | 104 | `D0` | G#6 | 1661 |
| `A4` | C-3 | 131 | `D4` | C-7 | 2093 |
| `A6` | D-3 | 147 | `D8` | E-7 | 2637 |
| `A8` | E-3 | 165 | `DC` | G#7 | 3322 |
| `AA` | F#3 | 185 | `DF` | B-7 | 3951 |

For noise rows the note byte only sets brightness. `D0`–`DF` is hat and crack territory, `C0`–`CF` snare body, and `B0` and below dark rumble [S2] (inferred from usage).

[D] Firmware model. Each recipe fills small GT2-style tables, so every recipe below is a generator:

```c
typedef struct { uint8_t wave; uint8_t note; } SidWaveRow;   // GT2 semantics, incl. 01-0F delay, FF jump
typedef struct { uint8_t cmd;  uint8_t val;  } SidModRow;    // pulse or filter row, GT2 semantics

typedef struct {
  uint8_t   ad, sr;            // ADSR
  uint16_t  hrAdsr;            // e.g. 0x0F00
  uint8_t   firstWave;         // 0x09 / 0x19
  uint8_t   gateTimer;         // frames before next step: 2 (or 1 for very short steps)
  SidWaveRow wave[16]; uint8_t waveLen, waveLoop;
  SidModRow  pulse[6]; uint8_t pulseLen, pulseLoop;
  SidModRow  filt[6];  uint8_t filtLen, filtLoop;   // filtLen 0 = unfiltered
  uint8_t   vibSpeed, vibDepth, vibDelay;           // speedtable-like
  uint8_t   modMode;           // 0 none, 1 ring, 2 sync, 3 ring+sync
  uint8_t   modNum, modDen;    // hidden modulator freq = carrier * num/den, or
  uint8_t   modFixedNote;      // != 0: modulator at a fixed absolute note
  int8_t    modSweep;          // modulator pitch change per frame (semitone/8 units)
  uint8_t   tickMul;           // 1, 2 or 4 (multispeed: 50/100/200 Hz table steps)
  int8_t    slide;             // pitch slide per frame (freq-hi units, Hubbard style), 0 = none
} SidRecipe;                   // about 90 bytes. Rebuild from (family, seed), never store.
```

[D] Store only `(family, 16-bit seed)` per track, as in the ZX flavour. With `tickMul` 2 or 4, divide every per-frame speed and multiply every frame count (GT2's multispeed rules: "multiply your tempos and also the gateoff timer", divide pulse/filter speeds) [S1].

---

## 2. SID percussion recipes (12 families)

Values are [D] unless tagged. "len" is in frames (20 ms at 1×). "PW" is pulse width (`$800` = 50%).

### P1. Wavetable kick (noise frame, then pulse/triangle on falling absolute notes)
- **Basis.** This is the canonical GoatTracker kick. Every GT2-example kick follows it [S2]:
  - "BD only": `81 D8 | 41 A6 | 41 A0 | 40 98 | 00 94 | FF 00`, AD=`08` SR=`A8`, PW `$800` [S2].
  - The Consultant "BD+Hihat": `81 CC | 41 00` (noise frame, then bass note) [S2].
  - Sixpack "base", a pulse-to-triangle sub kick: `81 C2 | 41 A2 | 11 A8 | 11 A0 | 11 98 | 11 90 | 11 88 | 10 80` [S2].
  - The noise first frame and pulse after it is exactly what McSweeney calls "the tell-tale" Hubbard bass drum [S3].
- **Recipe:**
  - Row 0: `81`, noise note `C0`–`D8` (the click).
  - Rows 1–n: `41` (pulse, PW `$600`–`$900`) or `11` (triangle, softer and deeper), with absolute notes falling 2–8 semitones per row. Start at `A4`–`AC` (C-3–G#3) and end at `88`–`98` (G#0–C-2).
  - Optionally switch pulse to triangle midway (`41`→`11`) for a round tail.
  - The last 1–2 rows clear gate (`40`/`10`).
  - n = 4–7. ADSR: AD `00`–`09`, SR `00` (decay-only) or `88`–`BB` (gate-off release).
- **Multispeed variant.** `tickMul` 2–4 with half-size semitone steps gives a smooth "808-ish" sweep. At 1× the stepped fall is authentic.
- **Dark bias [D].** Prefer the triangle tail and an end note ≤ `90` (E-1, 41 Hz). It sounds sub and ominous, and avoids AY-like square thumps.
- **Guard.** The end note must be ≤ `9C` (E-2, 82 Hz), and there must be ≥ 3 tonal rows.

### P2. Hubbard slide drum (frequency-high-byte decrement)
- **Basis.** Hubbard's 1985 driver has a per-instrument fx byte. Bit 0 means drum: "a noise channel and also a fast frequency down, with fast decay. Bass drums use a square wave, and only the first 50th of a second is a noise channel... Hihats and other drums use noise all the time" [S3]. The code decrements only the frequency high byte by 1 each frame. That is a linear fall of 256 units, about 15 Hz per frame (computed), from the played note down to zero. After frame 1 it writes the waveform with gate masked off [S3].
  - Monty instruments with the drum bit [S3]: `$00,$08,$41,$06,$0A,…,$01` is the pulse kick (PW `$800`, AD `06`, SR `0A`). `$00,$08,$81,$02,$08,…,$01` is the noise drum. `$00,$00,$11,$0A,$FA,…,$05` is triangle with drum and octave arp.
  - Bit 1 "skydive" is a slower drop of the high byte every 2nd frame [S3].
- **Recipe:**
  - Note C-3–C-4 (reg hi `$08`–`$11`). Frame 0 noise, then `$41` or `$11` with gate off. Hi byte −1 per frame (or −2 for a short punch), stop at 0. len = reg_hi frames, capped at 12.
  - Noise-throughout variant (Hubbard's snare and hat drums): `$81` all frames with the same slide.
- **Note.** The fall is linear in Hz, not exponential, so the pitch accelerates downward in musical terms. That is the "Simmons-like" pew [unverified that it is what reviewers meant by "Simmons drum imitations"]. The c64-wiki notes that pitch bending was new to the driver in Monty [S17].

### P3. Snare (noise crack + pulse body + noise tail)
- **Basis.**
  - GoatTracker readme: `81 D0 | 41 AA | 41 A4 | 80 D4 | 80 D1 | FF 00`, "use pulsewidth 800 for best result", all absolute notes [S1].
  - Unleash "Snare only": `81 D4 | 41 AA | 41 A6 | 80 D8 | 80 D0 | 80 C8`, AD=`00` SR=`E8` [S2].
  - Transylvanian "Snare": `81 D8 | 41 A8 | 41 AC | 80 D4` [S2].
  - Cabrini "snare": `81 DF | 41 AD | 00 AB | 80 DF | 80 C0` [S2].
- **Recipe:**
  - Row 0: noise `D0`–`DF`.
  - Rows 1–2: pulse at `A4`–`AE` (C-3–A#3, the "body"), PW `$800`, optionally rising instead of falling (Transylvanian goes `A8`→`AC`).
  - Rows 3+: noise with gate off, note falling `D8`→`C0` over 2–4 rows (darkening tail).
  - AD `00`–`05`. SR: sustain `E`–`F` with release `5`–`9`, or SR=`00` with decay `9`.
- **Variants.** Triangle body (`11`) for a softer "rim". A triangle body plus a ring modulator at a non-integer ratio gives a "clangy" snare (crosses into P8).
- **Dark bias [D].** Tail end ≤ `C4`, and body notes from the scale's ♭2/♭5 region.

### P4. Filtered drums (HP/BP snare, LP thud, sweeps)
- **Basis.**
  - Cabrini "snare": filter `C0 F1 | 00 80 | 00 02 | 02 01 | 00 80` (HP, resonance F, cutoff `$80` → `$02`, back to `$80`) [S2].
  - Cabrini "drum": HP cutoff `4F`, then LP `20` with `04 FC` sweeps [S2].
  - Ghosttrackers "snare filter": LP+BP `B0 41 | 00 F0…`, then LP `90 81 | 00 1F | 10 E0` [S2].
  - Transylvanian snare: LP `90 82 | 00 FF | 40 F8` (cutoff falls 8/frame) [S2].
  - "hihat filt": HP `C0 F1 | 00 A0` [S2].
- **Recipe.** Any P1/P3/P5 wavetable plus a filter program:
  - (a) LP, resonance 4–8, cutoff `$C0`–`$FF` falling 4–12 per frame. This is a "closing" snare that turns dark fast.
  - (b) HP, resonance A–F, cutoff `$80`–`$C0` for a thin "electro" snare.
  - (c) BP, resonance 8–F, cutoff sweeping up 2–6 per frame for a "zap-snare".
  - (d) LP+BP (notch-ish) for a hollow sound.
- **Rule.** Counts toward the filter budget (K3).

### P5. Hats and cymbals (noise, high note, short decay)
- **Basis.**
  - Hyperspace "Hihat": `81 DF | 80 DF`, AD=`00` SR=`B1` [S2].
  - Ghosttrackers "HIHAT OPEN": `80 DC` with SR=`16` and first-frame wave `$01` (no test bit) [S2].
  - GT readme: noise at `DF` (B-7) as an always-absolute hat-like attack [S1].
  - Hubbard's hats use noise all the time [S3].
- **Recipe:**
  - Closed: `81 D8`–`DF` for 1–2 rows, then `80` (gate off). AD `00`, SR `00`–`A1` (release 0–2, i.e. 6–48 ms). len 2–3.
  - Open: `81 D4`–`DC` with gate held 4–10 rows. SR `16`–`48` (sustain 1–4, release 6–8). Chokes naturally when the next step's HR fires.
  - Cymbal or crash: `81 C8`–`D4` held, sustain `8`–`C`, release `9`–`A`, optionally alternating noise notes ±1–2 per row for shimmer.
- **SID-specific accent.** One row of `D1` would require combined noise+triangle, so avoid it (LFSR lockup [S5]). Instead put one row of ring-modded triangle at a high fixed note before the noise (P8 hybrid).
- **Guard.** Note ≥ `D0`. HP-filtered hats are allowed only if they don't break K3.

### P6. Toms (triangle or pulse on relative falling notes, tunable)
- **Basis.**
  - Unleash "Tomdrum": `81 C8 | 41 10 | 41 0E | 40 0C | 40 0A | 00 08 … 00 00`, relative notes falling 2 semitones per frame from +16 [S2].
  - Ghosttrackers "the stolen tom": `81 B1 | 11 18 | 11 12 | 11 0C | 11 07 | 10 00` [S2].
  - Sixpack "tom": `81 0C | 41 0C | 11 0C | 11 0A … 10 00` [S2].
  - Cabrini "tom": `81 DF | 11 0C | 10 0A | 00 06 | 00 03` [S2].
  - A chipmusic.org forum post names Hubbard's tom sounds as a trademark [S18][unverified].
- **Recipe:**
  - Row 0: noise (`C8`–`DF` absolute, or relative `0C`–`18`).
  - Then `11` or `41` with relative notes from +12–+24 down to 0 in steps of 2–6 (1 row each). Gate off in the last 2–4 rows.
  - Played note = scale degree (root, ♭3, 5, ♭6) in octave 2–3.
  - AD `01`–`04`, SR `99`–`EA`.
- **Because notes are relative, toms follow the boot scale for free [D].**

### P7. Clap (noise bursts via gate and test-bit retriggers)
- **Basis.**
  - Hyperspace "Klapy": `81 D8 | 00 C8 | 80 DF`, with gate timer `$42` (no gate-off) and first-frame wave `$00` [S2].
  - Noise and test-bit refilling are documented [S5]. The multi-burst shape itself is [D].
- **Recipe:**
  - At `tickMul` 4: `81 D0` | `E8 00` (test bit: silence and noise refill) | `81 CC` | `E8 00` | `81 C8`, then `80 C8` with release `6`–`8`.
  - At 1×, use alternating noise notes (`D8`/`C8`) with gate toggles (`81`/`80`/`81`) and AD `00`, SR `F6`.
  - Optional BP filter at `$60`–`$A0`, resonance 6–A.
- 2–3 bursts, 5–20 ms apart.

### P8. Ring-mod metal (cowbell, bell, gong)
- **Basis.**
  - Ring modulation acts on triangle only and XORs with the modulator's MSB [S5].
  - GT readme: ring "most effective with the triangle waveform" [S1].
  - Ghosttrackers "hat+ring": `81 00 | 17 00` (noise then tri+ring+sync+gate) [S2].
  - Cabrini "tri ringmod": `15 00`, and "trpu ringmod": `55 00 | 54 00` [S2].
- **Recipe:**
  - Row 0: optional noise `D0`.
  - Then `15` (tri+ring+gate) or `55` (pulse+tri+ring). The hidden modulator ratio comes from {1.41, 1.5, 1.68, 2.37, 2.76, 3.14, 3.5}. Non-integer ratios give inharmonic, metallic tones.
  - Carrier at an absolute note `B0`–`C8` (cowbell, clank) or a scale note (tuned bell).
  - AD `00`, SR `05`–`0A` (decay-only, 6–37 frames).
  - Optional modulator sweep of ±1–4/8 semitone per frame for a "warping gong".
- **Dark bias [D].** Ratio near a tritone (1.414) or ♭9 (2.12) reads sinister.

### P9. Sync perc ("metal zap", formant hit)
- **Basis.**
  - Sync resets the carrier each modulator cycle and gives formant-like, vocal tones [S5].
  - GT examples: "pulse sync" `43 00`, "trpu sync" `13 00 | 12 00` [S2].
- **Recipe:**
  - Carrier `21` (saw+sync = `$23`) or `41`+sync (`$43`).
  - The modulator plays the note. The carrier is k×modulator, with k sweeping 4→1 over 4–10 frames (a falling formant, so a "zoww" hit) or 1→6 (rising, an alarm-like hit).
  - AD `00`, SR `08`–`0A`.
- This is the most SID-distinct family. The AY has nothing like it.

### P10. Zap drum (fast pitch sweep, often upward or bidirectional)
- **Basis.**
  - GT2 speedtable `4F FF` gives a portamento that "loops the pitch highbyte very fast so that a SEUCK-like 'space' effect is heard" [S1].
  - Hubbard's slide code works on the frequency high byte [S3]. The zap shape is [D].
- **Recipe:**
  - Pulse (PW `$200`–`$400`, thin) or triangle. Start at `C0`–`D4` and fall 6–12 semitones per frame (or the Hubbard hi-byte −4…−16 per frame). len 3–6.
  - Variant: up-sweep from `A0` to `D0` in 3 frames, then cut.
  - Variant: ring-mod enabled during the sweep.

### P11. Test-bit and glitch noise ("industrial")
- **Basis.**
  - The test bit stops and resets the oscillator, and refills the noise LFSR. Noise combined with other waveforms gradually zeroes the LFSR ("locks up") [S5].
  - Wavetable delay rows and inaudible `E0`–`EF` rows exist [S1].
  - The gate-pattern idea mirrors ZX P9 [D].
- **Recipe:**
  - 8–16 rows drawn from {`81 xx` noise at a random note from a 3–4 entry set, `E8 00` test-silence, `41 xx` pulse burst, `C1 xx` noise+pulse}, with ≥ 40% audible rows.
  - Optional HP filter. `C1` rows give "decaying, crunchy" noise as the LFSR empties [S5]. Emulate the lockup faithfully.
- Suits rhythmic-noise and breakcore styles.

### P12. Digi drum ($D418-style 4-bit PCM)
- **Basis.**
  - Writing the master-volume nibble at audio rate plays 4-bit samples [S5][S13].
  - Galway is credited as the first to get samples published on the C64 with Arkanoid. He later added "the digital drums from Game Over" to its title tune [S12][S19].
  - Tognon credits Hülsbeck's *Bad Cat* with "the first real sample-based music" [S13].
- **Recipe.** As ZX P10: synthesize a short kick, snare or "orchestra" hit at draw time, quantize it to 4 bits (linear, not AY-log), and play it at 4–8 kHz.
- [D] At most one per kit, and only on tracks 1–2. Note that on a real SID the digi rides on the master volume and audibly modulates the other voices. Optionally emulate that "ducking" artifact for authenticity.

### Per-family randomization summary [D]
| Family | Random params (ranges above) | Needs |
|---|---|---|
| P1 | click note, start/end note, step size, pulse↔tri switch, PW, ADSR shape, tickMul | wave, pulse |
| P2 | start note, hi-byte step (−1/−2), wave (pulse/tri/noise), skydive on/off | slide |
| P3 | crack note, body notes/wave, tail length/slope, ADSR shape | wave, pulse |
| P4 | base drum (P1/P3/P5), mode LP/HP/BP/LP+BP, res, cutoff0, sweep | filter |
| P5 | closed/open/cymbal, note, len, release, shimmer | noise |
| P6 | degree, octave, rel start (+12…+24), step, wave tri/pulse | wave |
| P7 | bursts 2–3, spacing, notes, BP on/off | noise, test bit |
| P8 | ratio, carrier note, wave `15`/`55`, decay, mod sweep | ring |
| P9 | wave saw/pulse, k sweep direction/range, len | sync |
| P10 | wave, start note, slope, direction, ring on/off | slide |
| P11 | row-set, mask, filter | noise, test bit |
| P12 | synth type, pitch, decay, rate | PCM |

Default kit draw [D]:

| Track | Draw (weights) |
|---|---|
| 1 kick | P1 60%, P2 25%, P12 5%, P4 (on P1) 10% |
| 2 snare | P3 55%, P4 25%, P7 10%, P12 10% |
| 3 hat/metal | P5 70%, P8 15%, P11 15% |
| 4 extra perc | P6 25%, P8 20%, P9 20%, P10 15%, P7 10%, P11 10% |

For dark/industrial styles, shift weight to P8, P9, P11 and the filtered P4.

---

## 3. SID melodic voices (10 families)

### M1. PWM lead (pulse-width sweep)
- **Basis.**
  - Hubbard: "Timbre is created by changing the shape of the waveform each 50th of a second". His pulse routine bounces the width between `$08xx` and `$0Exx`, with the step in the speed byte's top 3 bits and the delay in its bottom 5 bits [S3]. Monty lead: PW `$0980`, AD `48`, SR `60`, vibrato depth 3, pulse byte `$81` [S3].
  - Matt Gray's Driller uses the same `$08`/`$0E` bounce [S11].
  - GT2 examples [S2]:
    - Transylvanian "Lead 2": `80 40 | 38 20 | 38 E0` (from `$040`, +32 for 56 frames, −32 for 56).
    - Sanction "Lead": `80 00 | 10 40 | 30 10 | 30 F0`.
    - Dojo "Long lead": `80 20 | 3F 20 | 28 E0 | 28 20`.
    - GT readme: `80 10 | 20 40 | 40 E0 | 40 20` [S1].
- **Recipe:**
  - `41` (optionally a first row `11 0C` or `51 00`, a one-frame triangle/combined "chiff", as in the GT2 leads `11 0C | 41 00` [S2]).
  - PW start `$040`–`$900`. Speed ±`$10`–`$40` per frame. Half-period 24–64 frames, looping between two sweep rows.
  - AD `00`–`06`, SR `5A`–`8C`.
- **Dark bias [D].** Slow speeds (`$10`–`$20`) and narrow widths (`$080`–`$300`) for a nasal, hollow, uneasy sound. Avoid the wrap from `$FFF` to `$000` ("ugly sound" [S4]).

### M2. Chord arpeggio (3–4 notes at 50 Hz)
- **Basis.**
  - GT readme 4-note loop: `41 00 | 00 04 | 00 07 | 00 0C | 00 00 | FF 02`. Delayed minor: `21 00 | 02 03 | 02 07 | 02 00 | FF 02` [S1].
  - The Consultant "Pulse minor arp": `41 00 | 00 03 | 00 07 | 00 0C | 00 00` [S2].
  - Cabrini has a whole chord bank, e.g. "arp minor 7/5-": `41 00 | 01 03 | 40 06 | 01 0A | 40 0C …` [S2].
  - SID-Wizard has a dedicated chord table [S6], and SID Factory II has an arp table [S7].
  - Hubbard's 1985 routine only had an octave arp (note, note+12 on alternate frames) [S3]. Driller's arp table is `00,0C,18` [S11].
- **Recipe:**
  - `41` or `21` (saw), chord from section 4.1 at 1 frame per note (50 Hz) or with `01`/`02` delay rows (25/16.7 Hz).
  - Pattern: up, up-down, or root-pedal. Loop.
  - Optional slow PWM (M1 table).
  - AD `00`–`07`, SR `4B`–`6A`.
- **Usable guard.** Top note ≤ B-5.

### M3. Filter-sweep bass (LP with resonance)
- **Basis.**
  - Transylvanian "Heavybass": wave `81 D8 | 41 00`, PW `81 00 | 30 20 | 30 E0`, filter `90 82 | 00 A0 | 70 FF | 70 01` (LP, res 8, cutoff `$A0` falling 1/frame for 112 frames, then rising) [S2].
  - Dojo "Bass": LP `90 81 | 00 40 | 7F 01` (opening) [S2].
  - Cabrini "bass filtdown": LP res F `90 F1 | 00 20 | 04 FC | 04 FD | 00 03` [S2].
  - Sanction "Bass": SR `FA`, LP+BP+HP init then LP `00 40 | 60 01` [S2].
- **Recipe:**
  - Wave `81 C8`–`D8` (one noise click) then `41` or `21`. PW `$100`–`$800` with slow PWM.
  - LP, resonance 4–F. Cutoff start `$20`–`$A0`. Envelope: fast drop (−3…−8 per frame for 4–8 frames, a "pluck") or slow sweep (±1 per frame for 64–127 frames, a "growl").
  - AD `00`–`09`, SR `A9`–`FA`. Notes MIDI 28–48.
- **Dark bias [D].** Resonance 6–A with a low cutoff (`$10`–`$40`) gives a growl. Avoid resonance F on the 6581 curve, where it distorts and gets brittle [S5].

### M4. Noise-start pluck and BD+bass combo
- **Basis.**
  - The GT readme example `81 CF | 21 00 | 08 00 | F6 2A` is a short noise then saw, then SR changed to `$2A` after 8 frames [S1].
  - GT2 combos "BD+Bass": `81 C8 | 41 A8 | 41 00` and `81 D8 | 41 A8 | 41 00` play a kick then turn into the played bass note [S2].
  - "base house": `41 AA | 41 A4 | 11 A8 | 11 A4 | 11 A0 | 11 98 | 11 0C` (kick into a triangle note an octave up) [S2].
- **Recipe:**
  - Row 0: noise `C8`–`DF`. Row 1 (optional): absolute `A4`–`AA` (kick body). Then saw/pulse at a relative 0.
  - AD `00`–`03`, SR `2A`–`5A` (short).
- Good for bass-track "kick-sidechain" feels. Rule K5 prevents doubling with track 1.

### M5. Sync lead
- **Basis.**
  - Sync gives formant-like tones [S5].
  - Cabrini "lead 4 sync": `11 0C | 41 00`, and "pulse sync" `43 00` [S2].
  - Hyperspace "Synchro": `43 00` with a PW table [S2].
- **Recipe:**
  - Carrier `23` (saw+sync) or `43`. The hidden modulator sits at the note frequency, and the carrier at k × note with k from 1.5–4.
  - k sweeps over 20–60 frames (the "sync sweep"), or follows a pitch envelope: carrier slide −1 semitone per frame for 6–12 frames after note-on, a classic tearing lead.
  - AD `00`–`02`, SR `79`–`AC`.

### M6. Ring-mod bell / pad
- **Basis.**
  - Ring on triangle [S1][S5].
  - GT2 "tri ringmod l": `15 00`. "ringfade in": `15 00` with AD=`C0` [S2]. "Weird flute 2": `15 00` [S2].
- **Recipe:**
  - `15` (or `55` with PW `$800`). Modulator ratio from {2.0 (octave: hollow, harmonic), 1.5, 3.0, 1.414, 2.12}. Non-integer ratios give a bell.
  - AD `00`–`0A`, SR `05`–`6C`. Bell: decay-only.
  - Pad: attack `8`–`C` (see "ringfade in").
- **Dark bias [D].** Tritone and ♭9 ratios, low register (C-3–C-4).

### M7. Vibrato-with-delay lead ("Hubbard lead")
- **Basis.**
  - Hubbard's instruments carry vibrato depth and pulse speed. The fx bits add "skydive" (a slow drop every 2nd frame) and the octave arp, and McSweeney says "the arpeggio and the skydive when combined... is used alot in Hubbard songs" [S3].
  - GT2 has instrument vibrato with a delay and the speedtable, e.g. `03 40` (old `$34`) or `05 04` ("slow shallow vibrato, suitable for bass") [S1].
  - Cadaver: for vibrato to stay in tune, "the first part of pitch going up must only be half as long" [S4].
- **Recipe:**
  - Pulse with M1 PWM.
  - Vibrato delay 6–20 frames, speed (half-period) 2–5 frames, depth note-independent at 10–40 cents. Start with a half-length first leg.
  - Optional "skydive" on note release, or as a fill: pitch hi-byte −1 every 2nd frame.
  - Optional octave arp at 50 Hz for 2–6 frames at note start.
  - AD `00`–`48`, SR `60`–`8C`.

### M8. Combined-waveform timbres (saw+tri, pulse+tri, pulse+saw)
- **Basis.**
  - Combined waves exist, are model-dependent, and are louder on the 8580 [S1][S5][S9].
  - GT2 examples: Dojo "Koto" and "Bass" start `51 00 | 41 00`, Harpsichord `51 00 | 41 00 | 40 00`, Ghosttrackers "chord51" `51 xx` arp [S2]. The GT readme flute is `41 00 | 11 00` [S1].
- **Recipe:**
  - Wave `31` (saw+tri: thin, reedy, quiet) or `51`/`61` (pulse+tri/saw: PW-dependent, nasal; sweeping PW changes the timbre a lot). Either sustained or as a 1–2-frame attack transient before `41`/`21`.
  - Compensate the level: +2 sustain steps.
- Distinctly SID and impossible on the AY. Keep at least one in every kit's melodic draw at 20% (rule K6).

### M9. Slide and portamento lead/bass
- **Basis.**
  - Hubbard's portamento adds or subtracts a frequency amount per frame [S3]. The c64-wiki says pitch bending was new in Monty on the Run [S17].
  - GT2 speedtable portamento `00 20` and `01 00`, and note-independent "hifi" modes [S1]. Cadaver: toneportamento slides to a target [S4].
- **Recipe:** Tone-portamento from the previous *active* step's note at 1–4 semitones per frame (or a fixed freq add of `$20`–`$100` per frame). The sustained voice is saw, pulse or sync.
- **Dark bias [D].** Glides down by ♭2 or tritone.

### M10. Octave-hop bass (Hubbard/Gray octave arp)
- **Basis.**
  - Hubbard's fx bit 2 alternates note and note+12 every frame [S3].
  - Driller's arp table `00,0C,18` [S11].
  - The GT2 "Weird Sound": `41 0C ×5 | 41 00 ×5` (a 10-frame octave toggle) [S2].
- **Recipe:**
  - Pulse or saw. Alternate 0/+12 every 1 frame (buzz) or every 2–5 frames (pulse-bass bounce). PW sweep slow.
  - Optional LP at resonance 4–8.
  - AD `00`–`09`, SR `A9`–`F9`.

[D] Melodic draw weights:

| Track | Draw (weights) |
|---|---|
| 5 bass | M3 30%, M10 15%, M4 15%, M1 10%, M5 10%, M8 10%, M9 10% |
| 6 lead | M1 20%, M2 20%, M7 15%, M5 15%, M6 15%, M8 10%, M9 5% |

### Per-family randomization summary (melodic) [D]
| Family | Random params | Needs |
|---|---|---|
| M1 | PW0, speed, half-period, chiff row, ADSR | pulse |
| M2 | chord (4.1), speed 1–3, pattern, wave pulse/saw, PWM on/off | wave |
| M3 | wave, LP res, cutoff0, sweep shape (pluck/growl), click | filter |
| M4 | click note, body notes, wave, short SR | wave |
| M5 | k range, sweep time/direction, carrier wave | sync |
| M6 | ratio, wave `15`/`55`, attack (bell/pad) | ring |
| M7 | vib delay/speed/depth, skydive, octave-arp start | pitch |
| M8 | combined wave, sustained vs transient, PW | wave |
| M9 | glide rate, target interval | pitch |
| M10 | hop period, wave, PW sweep, LP | wave |

---

## 4. Kit-level rules [D]

1. **K1 Keep the kick low.** Track 1's final pitch must be ≤ `9C` (82 Hz), and no other track's tonal energy below 100 Hz may overlap a kick step: bass (track 5) notes get AD attack ≥ 1, or the bass uses M4 ducking.
2. **K2 Keep hats bright.** Track 3 noise notes stay ≥ `D0`. Hats are never LP-filtered.
3. **K3 Filter budget.** At most 3 of 6 tracks use the filter (echoing the SID's 3 voices on one filter), and at most 1 of them is a percussion track using LP. Never filter both kick and bass with LP. If the draw violates this, re-draw the lowest-priority track (4, then 6, then 2) without a filter. This avoids "all-tracks-filtered mud".
4. **K4 Modulator budget.** At most 2 tracks use ring or sync at once, so metal stays an accent.
5. **K5 No double-kick.** If track 5 draws M4 with a kick body, track 1 may not also be P2 with a slide, which would clash.
6. **K6 SID-ness guard (difference from the AY flavour).** Every kit must contain at least 3 of: {any filter, ring, sync, PWM sweep, triangle-based voice, combined waveform}. A kit of pure pulse and noise with no PWM would read as AY and gets re-drawn. Also, no family here uses "buzzer" envelopes or square-only tones as its main character.
7. **K7 Loudness.** Normalize by sustain level and HR, not by volume. Drums peak at the envelope maximum. Melodic sustain is ≤ `C` when 2+ drums are filtered, to keep headroom (the 6581 filter distorts at high resonance [S5]).
8. **K8 Guards.** Each recipe has invariants (kick end note, hat note, ≥ 1 audible row, PW never wraps, cutoff stays in `$04`–`$FF`). Re-draw with seed+1 on failure.

### 4.1 Dark/sinister bias [D]

- **Arp chord set** (semitones; weights for the "dark" mood):

| Chord | Semitones | Weight |
|---|---|---|
| minor | 0,3,7 | 25% |
| diminished | 0,3,6 | 15% |
| sus2♭2 / phrygian cluster | 0,1,7 | 12% |
| tritone | 0,6,12 | 10% |
| minor ♭6 | 0,3,8 (GT2 "Mixed Chord" 0,3,8 [S2]) | 10% |
| m7♭5 | 0,3,6,10 (GT2 "arp minor 7/5-" [S2]) | 8% |
| minor add 4 | 0,3,5,7 (GT2 "arp minor 4" [S2]) | 5% |
| min9 no 5 | 0,3,14 | 5% |
| octave+5 | 0,7,12 | 10% |

  Major chords appear only when the drawn scale forces them, at ≤ 10%.
- **Filter.** Prefer LP (70%), then BP (20%), then HP (10%) for melodic voices. Resonance draws mostly 4–A ("low growl"), with F only 10%.
- **PWM.** Slow (`$08`–`$20` per frame, half-periods 32–96 frames), narrow widths.
- **Pitch.** Lead octave 3–4, not 5. Vibrato late and shallow. Glides by ♭2 and tritone.
- **Metal.** Ring ratios near √2 and ♭9.
- **Tempo of tables.** Melodic voices at 1× (stepped arps are part of the sound). Drums may use 2×/4×.

---

## 5. Notes on the named musicians and players

- **Rob Hubbard.** The best-documented case. McSweeney's disassembly of the 1985 Monty on the Run driver (C=Hacking #5, on codebase64) documents:
  - 8-byte instruments with PW, control, AD, SR, vibrato depth, pulse speed and an fx byte.
  - The drum bit: noise first frame, square for bass drums, noise throughout for hats and other drums, with a fast frequency-high-byte drop.
  - The skydive and the octave arp [S3].

  Galway: "never any good at using the SID for drums like Mr. Hubbard" [S12]. Commando-specific drum data was not found. I assume a similar driver generation [unverified].
- **Martin Galway.** Interview facts [S12]:
  - He saw samples as his fix for rhythm and "analysed other software" to learn it.
  - He added Game Over's digi drums to Arkanoid.
  - He discovered a volume-LFO trick via pulse-width modulation, used in the Parallax walking and game-over tunes.
  - He called the ADSR bug "the school band effect" [S7].

  I found no primary text on his Wizball instruments [unverified].
- **Ben Daglish.** His interview only says that players were "written in consultation with the programmers" and mentions "wobbly chords" [S14]. No drum detail [unverified].
- **Chris Hülsbeck vs Jeroen Tel.** These are two different people, which the task brief runs together. Hülsbeck (Rainbow Arts: Giana Sisters, Katakis, To Be on Top) is known for sampled drums [S15]. Tognon credits his *Bad Cat* with the first real sample-based music [S13]. Jeroen Tel co-founded Maniacs of Noise with Charles Deenen. I found no primary description of Tel's drum or filter technique [unverified].
- **Matt Gray.** The codebase64 Driller disassembly shows [S11]:
  - 8-byte instruments, a pulse sweep that reverses at `$0E`/`$08` (like Hubbard's).
  - An arp table `00,0C,18`.
  - A noise drum path writing `$81` with an EOR on the frequency high byte.
  - No filter writes.
- **Cadaver (GoatTracker author).** His example songs provide most of the calibration tables above [S2]. His music-routine rant documents both hard-restart styles [S4].
- **JCH, Laxity, Drax, Jammer, DefMON.**
  - JCH's NewPlayer family is the origin of the test-bit hard restart that Cadaver attributes to "JCH/DMC-style" players [S4].
  - JCH (chordian.net) and Laxity co-wrote SID Factory II. Its default driver triggers HR 2 frames ahead with `$0F00` and uses absolute wavetable notes "great for e.g. drums" [S7].
  - The JCH 20.G4 file-format page lists the arp, filter and pulse tables but not their row formats [S16].
  - I found no citable per-musician drum recipes for Drax, Jammer or DefMON. Any "style" attributions to them would be [unverified]. SID-Wizard (Hermit) and the DefMON editor are tracker-style tools with the same table model [S6] (DefMON: [unverified]).
- **Gap and next step.** As for the ZX flavour, the best primary material is the instrument tables inside real tunes. HVSC `.sid` files are player code, not editable data, but GoatTracker/SID-Wizard/SID Factory II source songs (`.sng`, `.swm`, `.sf2`) on CSDb can be decoded with the same script used here (GTS5 format, readme §6.1 [S1]) to calibrate more [D] ranges. codebase64.org, HVSC and sidmusic.org were not reachable from this network (TLS-intercepting filter). I used a codebase64 mirror instead.

---

## Sources

- [S1] GoatTracker 2 `readme.txt` (Cadaver): instrument parameters, wave/pulse/filter/speed tables, hard-restart option and defaults, playback ticks, multispeed tips, `.sng` format: https://github.com/leafo/goattracker2/blob/master/readme.txt
- [S2] GoatTracker 2 example songs (`examples/*.sng`, mostly Cadaver; also Richard, beek/No-XS), instruments decoded for this document: https://github.com/leafo/goattracker2/tree/master/examples
- [S3] A. McSweeney, "Rob Hubbard's Music: Disassembled, Commented and Explained" (C=Hacking #5; Monty on the Run driver, instrument table, drum/skydive/octave-arp code): http://www.1xn.org/text/C64/rob_hubbards_music.txt ; codebase64 index: https://codebase64.org/doku.php?id=magazines:chacking5
- [S4] Cadaver (Lasse Öörni), Covert Bitops "music routine" rant (old and testbit hard restart, pulse/vibrato/slide practice): https://cadaver.github.io/rants/music.html
- [S5] Hermit (Mihály Horváth), SID-Article (registers, test bit, ring/sync, noise LFSR and lockup, ADSR times, delay bug, hard restart, sexy-start, filter 6581 vs 8580): https://github.com/ImreOlajos/SID-Article/blob/main/SID-Article.md
- [S6] SID-Wizard 1.9 user manual (instrument parameters, HR ADSR/timer/type, WF-ARP/PW/filter tables, chord table): https://github.com/anarkiwi/sid-wizard/blob/master/native/manuals/SID-Wizard-1.9-UserManual.txt
- [S7] SID Factory II user manual (JCH and Laxity; wave table absolute notes for drums, HR table `0F 00`, two frames, Galway "school band effect"): https://github.com/Chordian/sidfactory2/blob/master/dist/documentation/user_manual.pdf
- [S8] reSID envelope (Rust port of Dag Lem's reSID): rate-counter periods, sustain levels, exponential thresholds, delay-bug comment: https://docs.rs/resid-rs/1.1.1/src/resid/envelope.rs.html
- [S9] Wikipedia, MOS Technology 6581: https://en.wikipedia.org/wiki/MOS_Technology_6581
- [S10] Codebase64, "Classic hard-restart and about ADSR in generally" (mirror): https://codebase64.pokefinder.org/doku.php?id=base:classic_hard-restart_and_about_adsr_in_generally
- [S11] Codebase64, Matt Gray – Driller disassembly (mirror): https://codebase64.pokefinder.org/doku.php?id=base:matt_gray_-_driller
- [S12] Remix64, interview with Martin Galway (Claudio Sanchez): https://remix64.com/interviews/interview-martin-galway-by-claudio-sanchez.html
- [S13] Commodore Free #22, interview with Stefano Tognon (ADSR bug, hard restart, digis via volume register, Galway/Hülsbeck): https://discmaster.textfiles.com/view/24482/Commodore_Free_Issue_22_2008_Commodore_Computer_Club.d64/t.iv%20stefano%203
- [S14] Karsmakers, interview with Ben Daglish: https://www.karsmakers.nl/metal-e-zine/benn.htm
- [S15] Jahtari, "Computer music pioneers" (Hülsbeck sampled drums, Galway digis): https://jahtari.org/archive/magazine/sid/pioneers.htm
- [S16] Codebase64, SID programming index and JCH 20.G4 file format (mirror): https://codebase64.pokefinder.org/doku.php?id=base:sid_programming ; https://codebase64.pokefinder.org/doku.php?id=base:jch_20.g4_player_file_format
- [S17] C64-Wiki, Rob Hubbard (pitch bend new in the Monty driver): https://c64-wiki.com/wiki/Rob_Hubbard
- [S18] chipmusic.org forum thread (link to the disassembly; Hubbard tom sounds as trademark, forum opinion): https://chipmusic.org/forums/post/24019
- [S19] Wikipedia, Martin Galway (first published C64 samples, Arkanoid): https://en.wikipedia.org/wiki/Martin_Galway
