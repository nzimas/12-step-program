# SID flavour: a dark, sinister 12-step motif generator

Scope: the SID flavour keeps the ZX generator's mechanics (`research/zx-spectrum/recipes.md` §7, `pocket-drums/Zx.c`). Only the musical tables, templates and scoring change, so that the result sounds darker and more sinister.

Conventions:
- **[D]** marks a design choice. Tune it by listening.
- **[unverified]** marks a claim I could not confirm from a primary or solid secondary source.
- **[Mn]** points to the source list at the end.

---

## 0. What is fixed, and what changes from ZX

Fixed (same as ZX):
- A scale and root are drawn at boot. The user cannot change them.
- Track 5 (bass) and track 6 (lead) each hold 12 notes, one per step, as scale degrees.
- The generator returns a suggested 12-bit step mask. The user only toggles steps on or off.
- Best-of-N candidates, xorshift RNG, integer only, tens of bytes of RAM.

Changed for SID **[D]**:

| Area | ZX (`Zx.c`) | SID |
|---|---|---|
| Scale storage | `uint8_t pc[7]`, `n ≤ 7` | `uint16_t` pitch-class mask (bit *i* = semitone *i*), `n ≤ 8`, because the octatonic scales have 8 notes |
| Scale pool | Pentatonics weigh most; Locrian excluded | Phrygian family weighs most; Locrian, octatonic and Iwato included; major modes excluded |
| Strong-step weights | Krumhansl–Kessler (K–K) major or minor | A "sinister" profile built from K–K minor: ♭2 and ♭5 raised; 3, 6 and 7 cut (§4.2) |
| Interval treatment | Tritone, ♭9 and maj7 always penalised | Semitones and tritones are rewarded up to a density cap; major 3rds and 6ths are penalised |
| Form | Free cell A, then AA'BA'' and so on | Role templates (pedal, Jaws, lament, tritone, Carpenter, call/answer, ostinato, …), then free cells |
| Subset robustness | Pairwise distance weighting | The same pairwise term, plus an explicit replay under 8 fixed step masks plus the suggested mask (§4.5) |
| Cadence | Last note within 2 degrees of the tonic | Last note is ♭2, tonic or the 5th/♭5 anchor. A leading-tone 7→1 close is penalised |

---

## 1. Scales and draw weights

### 1.1 What the research says about mode and valence

- **Temperley & Tan (2013).** Listeners compared melodies in the diatonic modes. Rated happiness fell as scale degrees were lowered. Ionian was happiest, Lydian and Mixolydian next, and Aeolian and Phrygian lowest, with Phrygian the least happy [M1][M2].
  - The exact middle of the ranking is [unverified]: I could only read secondary summaries.
  - Locrian was, as far as I can tell, not in the study [unverified].
- **Rule of thumb [D].** Count the degrees lowered relative to major and use that count as a darkness index. Phrygian (♭2 ♭3 ♭6 ♭7, index 4) is darker than Aeolian (index 3), and Locrian (index 5) is darker still.
- **Pitch height and interval size.** Huron (2008) analysed 9,788 themes. Minor-key themes sit about 1 semitone lower on average and use slightly smaller intervals [M3]. Huron links both to sad speech prosody: lower F0 and narrower pitch range [M3].
  - **Design consequences [D]:** pitch the lead lower than in ZX and prefer small intervals.
- **The tritone.** Its association with evil ("diabolus in musica") dates from the 18th century rather than the Middle Ages. Liszt and Berlioz used it deliberately to evoke Hell [M4].
  - The phrase "mi contra fa" originally referred to the minor second [M4].
- **The ♭2 and the Phrygian colour.**
  - Guitar-pedagogy sources put Phrygian's "moody" sound down to the root–♭2 movement [M5].
  - In Phrygian the ♭2 and the 5 also form a tritone [M5].
  - Metal uses it heavily [M5][M6]. These are pedagogy sources, so treat the artist examples as weak evidence.
- **Locrian.** The tritone above the tonic is its defining feature. It is rare in rock and pop, and occasional in metal [M7][M8].
  - **Why Locrian is back in [D]:** ZX excluded it because it cannot cadence. For SID, a tonic that never settles is a feature. It is drawn with the ♭5 as its anchor (§4.3).
- **Black metal.** Wikipedia describes tremolo picking, dissonance chosen to create dread, and frequent use of the tritone [M9].
- **Octatonic scale.** It is symmetric under transposition by minor thirds (0, 3, 6 and 9 semitones), which makes it tonally ambiguous. Progressive metal uses it for a dissonant, ambiguous sound [M10].
- **Pentatonics with ♭2.** In (0 1 5 7 8) and Iwato (0 1 5 6 10) carry the ♭2. Iwato also carries the ♭5. Neither has a 3rd [M11][M12].
  - They are safe under any subset of steps (no 3rd to clash) and still dark.

### 1.2 Scale table **[D weights; intervals from M1, M7, M10–M15]**

The draw weights below sum to 100. "Anchor" is the strong-step pitch other than the tonic: the 5th (7) if the scale has one, else the ♭5 (6).

| # | Scale | Semitones | Mask | Weight | Anchor | Notes |
|---|---|---|---|---|---|---|
| 0 | Phrygian | 0 1 3 5 7 8 10 | `0x5AB` | **18** | 7 | Core sound: ♭2→1, ♭6→5 |
| 1 | Aeolian (natural minor) | 0 2 3 5 7 8 10 | `0x5AD` | 13 | 7 | Safe base; the ♭6→5 "sigh" is the only semitone pull |
| 2 | Harmonic minor | 0 2 3 5 7 8 11 | `0x9AD` | 12 | 7 | Gothic; uses the ♭6–7 augmented 2nd, but the 7→1 close is penalised (§5) |
| 3 | Phrygian dominant | 0 1 4 5 7 8 10 | `0x5B3` | 10 | 7 | Metal/"evil Spanish" colour [M6]; the major 3rd is kept off strong steps |
| 4 | In (Japanese) | 0 1 5 7 8 | `0x1A3` | 7 | 7 | Pentatonic with ♭2 and ♭6; very subset-safe |
| 5 | Hungarian minor | 0 2 3 6 7 8 11 | `0x9CD` | 7 | 7 | Two augmented 2nds; ♯4/♭5 next to 5 gives a second semitone pull |
| 6 | Neapolitan minor | 0 1 3 5 7 8 11 | `0x9AB` | 6 | 7 | ♭2 and a raised 7: the tonic is enclosed by semitones on both sides |
| 7 | Locrian | 0 1 3 5 6 8 10 | `0x56B` | 6 | **6** | No perfect 5th; tritone pedal; never resolves |
| 8 | Hirajōshi | 0 2 3 7 8 | `0x18D` | 5 | 7 | Dark pentatonic without ♭2, for when the colour is the ♭6 |
| 9 | Octatonic half–whole | 0 1 3 4 6 7 9 10 | `0x6DB` | 5 | 7 | Minor-third chains and ♭2; Herrmann/horror diminished sound [unverified as a Herrmann idiom] |
| 10 | Iwato | 0 1 5 6 10 | `0x463` | 4 | **6** | ♭2, ♭5, 4, ♭7, no 3rd: the most sinister pentatonic |
| 11 | Double harmonic | 0 1 4 5 7 8 11 | `0x9B3` | 3 | 7 | Very exotic; the major 3rd needs the strong-step penalty |
| 12 | Octatonic whole–half | 0 2 3 5 6 8 9 11 | `0xB6D` | 2 | **6** | No perfect 5th, which makes it floaty; rare |
| 13 | Persian | 0 1 4 5 6 8 11 | `0x973` | 1 | **6** | Four semitones, two augmented 2nds [M14]; easily sounds "cartoon" |
| 14 | Whole-tone | 0 2 4 6 8 10 | `0x555` | 1 | **6** | Eerie and dreamlike rather than menacing; kept as a rarity |
| — | Enigmatic | 0 1 4 6 8 10 11 | `0xD53` | 0 | — | Excluded: no 5th, and the whole-tone upper part sounds "floaty", not dark [D]. Crescentini's scale [M15] |
| — | Ionian, Lydian, Mixolydian, Dorian, major pentatonic | — | — | 0 | — | Excluded: read as happy [M1] |

Storage: 15 × (`uint16_t` mask + `uint8_t` weight) = 45 bytes of flash. The anchor, `n`, `hasB2` (bit 1), `hasTT` (bit 6), `hasM3` (bit 4) and `has7` (bit 11) are all derived from the mask at draw time, so they are not stored.

### 1.3 Roots and registers **[D]**

SID has no low-pitch limit (16-bit frequency register), so register is chosen for sound alone.

**Bass.** The root is the lowest instance of the drawn pitch class at or above MIDI 28 (E1). That gives a root from E1 to D♯2 (MIDI 28–39).
- Span: root −2 semitones (the ♭7/7 lower neighbour) up to root +13 (the octave plus ♭2).
- Top capped at MIDI 52 (E3).
- On a small speaker, E1–G1 roots lose their fundamental. Optionally lift roots below A1 (33) by an octave for the speaker output only [D].

**Lead.** The root is the first instance of the pitch class at or above MIDI 55 (G3). That gives G3–F♯4 (MIDI 55–66), about a fourth lower than the ZX lead's C4 [M3].
- Span: root −5 up to root +15. Cap at MIDI 79 (G5).

**Register gap.** Lead root minus bass root is 2 or 3 octaves (24–36 semitones). That keeps the lead from masking the bass's ♭2.

---

## 2. Melodic devices that read as sinister

| Device | What it is | Evidence | Generator role (§4.3) |
|---|---|---|---|
| ♭2→1 (Phrygian semitone) | The upper semitone falls onto the tonic | Root–♭2 movement as the Phrygian "mood" [M5] | `N` (upper neighbour), the `A` answer and the loop close |
| ♭6→5 "sigh" | The upper semitone falls onto the 5th | Upper tetrachord of the Phrygian/Aeolian lament [M16] | `U`/`S` around the `D` anchor in `L_ORBIT` |
| Tritone pedal / tritone leap | Root ↔ ♭5, or ♭2 ↔ 5 | "Diabolus in musica"; Liszt and Berlioz [M4]; black metal [M9]; Locrian [M7] | `X` role, and a reward in the interval table |
| Lament bass | A descending tetrachord from tonic to dominant (0, ♭7, ♭6, 5). The chromatic form fills every semitone | Associated with tragedy and sorrow; Purcell, Monteverdi [M16][M17] | `B_LAMENT`. Only the diatonic form is possible, because notes must stay in the scale. Scales such as Neapolitan, Locrian and octatonic make it semitone-rich |
| Semitone ostinato ("Jaws") | Two notes a semitone apart, repeated. Menace comes from changing tempo and loudness, not from changing the notes | E–F, with a D in the full motif; "absence of tonality" [M18][M19][M20] | `B_JAWS`. Ideal for this sequencer, because toggling steps only changes the rhythm of the same two pitches |
| Pedal ostinato with upper neighbour | Root, root, ♭2, root | Thrash: a root power chord under minor-2nd colours [M5] | `B_PEDAL` |
| Minor-third chain | 0-3-6-9 (diminished arpeggio) | Octatonic symmetry [M10] | `M` role, `L_DIM` |
| Octave displacement | The same pitch class jumps an octave | Common bass idiom; Carpenter's octave piano [M21] [unverified detail] | `O` role (bass); one random ±12 move in the lead |
| Carpenter, *Halloween* | 5/4, often grouped 3+3+2+2. Right hand uses only the tonic, 5th and ♭6. The bass moves by a minor 3rd and a semitone | Berklee [M21]; Hack Music Theory via Goodreads [M22]; Davidson College [M23]. These are popular analyses, not musicology | `B_CARP` template, plus the 3+3+2+2+2 step mask (§4.6) |
| Carpenter, *Assault on Precinct 13* | A driving 16th-note synth bass ostinato with a minimal lead. A review of the re-recording describes the main theme as a 5-note ostinato over eerie chord changes | [M24][M25] [unverified at note level] | Bass at the 16th-note division with a dense mask (E(7,12) or E(9,12)); lead sparse |
| Goblin, *Suspiria* | A 13-note celesta-and-bells theme recurring as an ostinato, with layers added around it | [M26] | `L_OST`: a cell repeated with small variations |
| Herrmann, *Psycho* | The "Hitchcock chord", a minor triad plus major 7th; patterns spun around the chord tones | Royal Holloway teaching notes [M27]; Murphy, MTO [M28] | The lead's 7 against the bass root is allowed once per motif in harmonic and Neapolitan minor (§4.5, vertical term) |
| Hubbard / Galway C64 tunes | Fast arpeggiation, minor tonality, a bass ostinato under an arpeggiated lead | General C64 style [M29] [unverified for specific tunes: I found no note-level analysis of *Commando*] | Contrast only: the lead may use `M` chains at the 16th-note division |
| Doom / black-metal riffs | ♭2, ♭5, tremolo, slow pedal with semitone moves | [M9][M5] | Tremolo is a voice (SID) feature, not a motif feature. In the motif: `B_TRITONE`, `B_PEDAL`, and the all-on mask for the lead |

Two general principles carry over from ZX and still hold:
- Skips tend to be followed by reversals, a consequence of regression to the middle of the range [ZX S32].
- Euclidean rhythms are traditional rhythms [ZX S34].

**Huron, *Sweet Anticipation* (2006).** It is the standard reference for expectation built from statistical exposure: tendency, closure, and the "qualia" of scale degrees [M30].
- Its survey data on scale-degree qualia covers the major mode only [M30].
- So the sinister strong-step profile below is a [D] adaptation of K–K minor, not a measured result.

---

## 3. Bass and lead roles **[D]**

**Bass**
- Pitches are mostly the tonic, the octave, the anchor (5th or ♭5), and ♭2 (or the degree above the tonic if there is no ♭2).
- Moves are root-centred: ±1 degree, octave jumps, and the tritone.
- Strong steps are tonic or anchor about 70% of the time.
- The bass carries the rhythm and the pedal: it is the line that has to survive heavy step removal.

**Lead**
- Register is higher. Motion is mostly by step (±1 degree), with semitone neighbours, minor-third chains, and rare leaps of 5 or more semitones.
- A leap is always followed by a step back (gap-fill, as in ZX).
- One octave displacement at most per motif.

**Interlock between the lines**
- At strong steps (cell starts), the lead's pitch class relative to the bass:
  - Unison, octave, 4th, 5th, minor 3rd, ♭6: fine.
  - **Major 3rd or major 6th: penalised.** They are too sweet.
  - **♭2 (minor 9th): allowed once per motif**, never on step 0. This is the deliberate tension clash.
  - **Tritone: allowed once.**
  - **Maj7: allowed once, only in scales with both ♭3 and 7** (the Hitchcock-chord colour).
  - Every extra clash beyond its allowance costs heavily.
- **Rhythm.** The lead's suggested mask should leave at least one bass cell start empty, as in ZX. Prefer the lead to enter on step 0 or one step after it.
- **Never stack ♭2 in both lines on the same step.** It smears into a cluster and stops reading as tension.

---

## 4. Generator design

### 4.1 Data (all `const`, flash)

```c
typedef struct { uint16_t mask; uint8_t weight; } SidScale;       // 3 bytes
static const SidScale SCALES[15] = {
  {0x5AB,18},{0x5AD,13},{0x9AD,12},{0x5B3,10},{0x1A3,7},{0x9CD,7},{0x9AB,6},
  {0x56B,6},{0x18D,5},{0x6DB,5},{0x463,4},{0x9B3,3},{0xB6D,2},{0x973,1},{0x555,1}};

// Strong-step stability per pitch class (0..63) [D]: K-K minor x10 [ZX S30], then
// b2 34 (was 27), b5 30 (25), 2 -> 14, M3 -> 6, M6 -> 6, M7 -> 10.
static const uint8_t SW[12] = {63,34,14,54, 6,35,30,48,40, 6,33,10};

// Melodic interval multiplier by |semitones| 0..12, Q4 (16 = x1) [D].
//                              0  1  2  3  4  5  6  7  8  9 10 11 12
static const uint8_t IV_LEAD[13]={12,32,16,22, 8,12,20,14,10, 4, 4, 3,10};
static const uint8_t IV_BASS[13]={20,32,12,14, 6,14,22,20, 6, 3, 3, 3,24};

// Degree moves for free cells, as in ZX, before the interval multiplier.
static const int8_t  MV[7] = {0, 1,-1, 2,-2, 3,-3};
static const uint8_t MW[7] = {15,25,25,11,11, 7, 6};
```

### 4.2 Runtime scale state (RAM: 12 bytes)

```c
static uint8_t pcs[8], nDeg, anchorPc, flags;   // flags: B2=1, TT=2, M3=4, L7=8, MIN3=16
static uint8_t scaleIdx, rootPc;

static void loadScale(uint8_t idx){
  uint16_t m = SCALES[idx].mask; nDeg = 0;
  for (uint8_t i = 0; i < 12; i++) if (m >> i & 1) pcs[nDeg++] = i;
  anchorPc = (m >> 7 & 1) ? 7 : 6;                  // every scale in the pool has 7 or 6
  flags = (m>>1&1) | (m>>6&1)<<1 | (m>>4&1)<<2 | (m>>11&1)<<3 | (m>>3&1)<<4;
}
static int8_t deg2semi(int8_t d){                   // as ZX, n <= 8
  int8_t o = 0; while (d < 0){ d += nDeg; o -= 12; } while (d >= nDeg){ d -= nDeg; o += 12; }
  return o + pcs[d];
}
static int8_t pc2deg(uint8_t pc){                   // exact degree, or -1 if pc not in scale
  for (uint8_t i = 0; i < nDeg; i++) if (pcs[i] == pc) return i; return -1;
}
```

### 4.3 Role templates **[D]**

Each template is 12 roles of 4 bits each, packed into 6 bytes. A role is resolved to a scale degree from the previous note and the scale flags.

| Code | Role | Resolves to (degree) |
|---|---|---|
| 0 `R` | free | A weighted move from the previous note (`MW` × `IV`) |
| 1 `T` | tonic | 0 |
| 2 `O` | octave | Bass: `nDeg` (tonic +12). Lead: previous note ±`nDeg`, if within range |
| 3 `N` | upper neighbour | The ♭2 if `B2`, else degree 1 |
| 4 `D` | anchor | `pc2deg(anchorPc)` |
| 5 `X` | tritone | `pc2deg(6)` if `TT`, else `D` |
| 6 `S` | step down | Previous note −1 |
| 7 `U` | step up | Previous note +1 |
| 8 `C` | copy | The note one cell earlier (`i − cellLen`). This builds ostinati |
| 9 `M` | minor 3rd up | The degree whose pc is previous +3, if in the scale; else +2 degrees |
| 10 `L` | lower neighbour | −1 (♭7 or 7 below the tonic) |
| 11 `H` | hold | Previous note |
| 12 `Q` | question | Weighted among {`N` 3, `D` 3, `X` 2}: an open ending |
| 13 `A` | answer | `T`, unless the previous note is the tonic, in which case `N`. That way the loop or phrase closes ♭2→1 |
| 14 `P` | sequence | The note one cell earlier minus 1 degree (descending sequence) |
| 15 `V` | octave-varied copy | `C`, with +`nDeg` on a coin flip (bass) or 1 in 4 (lead) |

Bass templates (written in 4-step groups for reading; they apply equally to 3-step cells):

```
B_PEDAL    T T N T  T O N T  T T N D     pedal with b2 upper neighbour (thrash/doom) [M5]
B_JAWS     T N T N  T N T N  T N O N     semitone ostinato; step 11 = N closes b2->1 over the loop [M18]
B_TRITONE  T T O X  T T O X  T T O N     tritone pedal (black metal / Locrian) [M9][M7]
B_LAMENT   T S S S  T S S S  T S S N     diatonic lament 0,-1,-2,-3 (0 b7 b6 5 in Phrygian/Aeolian) [M16]
B_CARP     T O D  T O D  T O  T O  N O   3+3+2+2+2 groups (Halloween-style grouping) [M21][M22]
B_FREE     T R R R  D R R R  T R R A     ZX-style free line with sinister weights
```

Lead templates:

```
L_CALL     T R R R R Q  T R R R R A      6+6 call and answer; open (b2/5/b5) then closed (1)
L_SEQ      R R R R  P P P P  P P P A      4+4+4 descending sequence
L_OST      T R R  C C C  V V V  C C A     3+3+3+3 ostinato cell with variation (Goblin-like) [M26]
L_ORBIT    D U D R  D U D R  D S S A      orbit the anchor with b6->5 sighs
L_DIM      T M M S  T M M S  T M S A      minor-third chain (octatonic; elsewhere M falls back to +2 degrees)
L_FREE     T R R R  R R R R  D R R A      ZX-style free line, sinister weights
```

Template weights by scale **[D]** (bass, then lead):

| Scale family | B_PEDAL | B_JAWS | B_TRITONE | B_LAMENT | B_CARP | B_FREE | L_CALL | L_SEQ | L_OST | L_ORBIT | L_DIM | L_FREE |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Has ♭2 (Phrygian, Phr. dominant, In, Neapolitan, double harmonic, Persian, Iwato) | 24 | 22 | 10 | 16 | 14 | 14 | 22 | 14 | 22 | 18 | 4 | 20 |
| Has tritone, no ♭2 (Hungarian, octatonic W–H, whole-tone) | 18 | 8 | 22 | 14 | 18 | 20 | 22 | 16 | 20 | 14 | 10 | 18 |
| Octatonic H–W, Locrian (♭2 and tritone) | 18 | 18 | 24 | 12 | 14 | 14 | 18 | 12 | 18 | 12 | 24 | 16 |
| Neither (Aeolian, harmonic minor, Hirajōshi) | 22 | 6 | 0 | 26 | 22 | 24 | 26 | 18 | 22 | 22 | 0 | 12 |

That is 4 rows × 12 bytes = 48 bytes of flash.

After filling the template:
- **Mutation.** 1 to 2 non-anchor `R`, `C` or `V` slots are re-rolled as `R` (ZX's A′/A″ variation). This keeps the templates from sounding canned.
- **Range clamp.** As in ZX: if a note leaves the span, move it by ±`nDeg` (an octave) rather than by 2 degrees. This keeps the pitch class.

### 4.4 Free-move draw

```c
static int8_t freeMove(uint32_t *r, int8_t d, int8_t center, int8_t span, int8_t lastLeap, uint8_t bass){
  const uint8_t *iv = bass ? IV_BASS : IV_LEAD;
  uint8_t w[7]; int8_t s0 = deg2semi(d);
  for (uint8_t k = 0; k < 7; k++){
    int8_t nd = d + MV[k], a = deg2semi(nd) - s0; if (a < 0) a = -a; if (a > 12) a = 12;
    uint16_t x = (uint16_t)MW[k] * iv[a] >> 4;                       // interval colour
    if (nd > center + span/2 || nd < center - span/2) x = 0;         // range clamp (ZX)
    else if (iabs(d-center) > span/3 && iabs(nd-center) < iabs(d-center)) x <<= 1; // regression
    if (lastLeap && (MV[k]==0 || (MV[k]>0)==(lastLeap>0) || iabs(MV[k])>1)) x >>= 2;  // gap fill
    w[k] = x > 255 ? 255 : (uint8_t)x;
  }
  return d + MV[pickWeighted(r, w, 7)];
}
```

Span in degrees: bass 8, centre 1. Lead 10, centre 2. For the octatonic scales (`nDeg` = 8), use bass 9 and lead 11 so the same pitch range is covered.

### 4.5 Score: cost under step subsets (lower is better)

ZX's closed-form pairwise term approximates "any subset". SID adds a literal replay under a fixed set of masks, because the colour budget depends on which notes actually end up adjacent.

```c
// Test masks: suggested mask (weight 3) + these 8 (weight 1) [D].
static const uint16_t TEST_MASKS[8] = {
  0xFFF,  // all steps
  0x111,  // E(3,12)
  0x249,  // E(4,12)  3+3+3+3
  0x529,  // E(5,12)
  0x549,  // 3+3+2+2+2
  0xAD5,  // E(7,12)
  0xDDD,  // E(9,12)
  0x0C3   // 0,1,6,7: doom pairs
};
#define STRONG(i,cl) ((i) % (cl) == 0)

static uint16_t costMask(const int8_t *semi, uint16_t m, uint8_t cl, uint8_t bass){
  int8_t p[12]; uint8_t st[12], k = 0; uint16_t c = 0;
  for (uint8_t i = 0; i < 12; i++) if (m >> i & 1){ p[k] = semi[i]; st[k++] = i; }
  if (k < 2) return 0;
  uint8_t colour = 0;
  for (uint8_t j = 0; j < k; j++){
    uint8_t jn = (j+1 == k) ? 0 : j+1;                  // cyclic: the loop wraps
    int8_t iv = p[jn] - p[j]; uint8_t a = iv < 0 ? -iv : iv, mo = a % 12;
    uint8_t gap = (uint8_t)((st[jn] + 12 - st[j]) % 12); if (!gap) gap = 12;
    if (a > 12) c += 6;                                 // beyond an octave: incoherent
    if (a >= 8 && gap == 1) c += 4;                     // long leap after a short note
    if (mo == 1 || mo == 11 || mo == 6) colour++;       // sinister colour
    if (mo == 4 || mo == 9) c += 2;                     // sweet M3 / M6 adjacency
    uint8_t pa = (uint8_t)((p[j] % 12 + 12) % 12), pb = (uint8_t)((p[jn] % 12 + 12) % 12);
    if (pa == 11 && pb == 0 && iv == 1)  c += 6;        // leading-tone cadence: major-sounding
    if (pa == 1  && pb == 0 && iv == -1 && c) c -= 1;   // b2 -> 1 descending: reward
  }
  for (uint8_t j = 0; j < k; j++) if (STRONG(st[j], cl))
    c += (63 - SW[(p[j] % 12 + 12) % 12]) >> 3;         // 0..7: stability on strong steps
  // Colour density in Q4: lead 20-45 %, bass 12-35 % of the joins [D]
  uint8_t dens = (uint8_t)((colour << 4) / k), lo = bass ? 2 : 3, hi = bass ? 6 : 7;
  if (dens < lo) c += (lo - dens) * 3;                  // too bland
  if (dens > hi) c += (dens - hi) * 4;                  // too noisy: no centre left
  // Runs: 4+ identical played notes, except in a pedal or Jaws template (role flag)
  return c;
}

static uint16_t costLine(const int8_t *semi, uint16_t suggested, uint8_t cl, uint8_t bass,
                         const int8_t *other){
  uint16_t c = 3 * costMask(semi, suggested, cl, bass);
  for (uint8_t t = 0; t < 8; t++) c += costMask(semi, TEST_MASKS[t], cl, bass);
  // ZX pairwise term, kept for d <= 5 but only for |iv| > 12 (the colour is now handled above)
  for (uint8_t i = 0; i < 12; i++) for (uint8_t j = i+1; j < 12 && j-i <= 5; j++)
    if (iabs(semi[j]-semi[i]) > 12) c += 6 * (6 - (j-i));
  if (other){                                           // vertical check at strong steps
    uint8_t b2 = 0, tt = 0, m7 = 0;
    for (uint8_t i = 0; i < 12; i += cl){
      uint8_t v = (uint8_t)(iabs(semi[i] - other[i]) % 12);
      if (v == 4 || v == 9) c += 3;
      if (v == 1 || v == 11){ if (i == 0) c += 30; else if (v == 1 ? b2++ : m7++) c += 20; }
      if (v == 6 && tt++) c += 20;
      if (v == 11 && !((flags & 8) && (flags & 16))) c += 20; // maj7 only in minor+7 scales
    }
  }
  return c;
}
```

Strong steps are every 4th step, or every 3rd for 3-step cells (`cl` = 3), as in ZX.

Costs per candidate: 9 masks × 12 joins plus ~50 pair checks, roughly 200 small operations. With 24 candidates that is about 5,000 operations per motif, on demand. RAM on the stack: `p[12]` + `st[12]` + `deg[12]` + `semi[12]` + `best[12]` + locals ≈ 70 bytes.

### 4.6 Suggested steps **[D]**

The mask is chosen after the line, as in ZX, and then fed into the cost of the next candidate draw if the caller iterates. In practice, draw the mask first from the template's rhythm family, then the line.

| Template | Bass mask choices | Lead mask choices |
|---|---|---|
| `B_PEDAL`, `B_TRITONE` | E(4) `0x249`, E(5) `0x529`, doom pairs `0x0C3` | — |
| `B_JAWS` | E(7) `0xAD5`, E(9) `0xDDD`, all `0xFFF` (the menace is density) | — |
| `B_LAMENT` | E(4) `0x249`, E(3) `0x111` | — |
| `B_CARP` | 3+3+2+2+2 `0x549`, E(5) `0x529` | — |
| `B_FREE` | E(k) k ∈ {3, 4, 5}, rotated, bit 0 on | — |
| `L_CALL`, `L_SEQ` | — | E(5), E(7), rotated so bit 0 is on and one bass cell start is off |
| `L_OST` | — | E(7), E(9), or `0xFFF` for a tremolo voice |
| `L_ORBIT`, `L_DIM`, `L_FREE` | — | E(5), E(7) |

Notes on the masks:
- E(4,12) is exactly 3+3+3+3.
- The 3+3+2+2+2 grouping is not Euclidean. E(5,12)'s cyclic gaps are 3, 2, 3, 2, 2, and no rotation of those gives 3, 3, 2, 2, 2. So it is stored as its own mask `0x549`.
- Halloween's 3+3+2+2 grouping spans 10 eighths [M21][M22]. Stretched to 12 steps it becomes 3+3+2+2+2.

Rules carried over from ZX:
- Bit 0 is always on.
- Turn step 11 on when its note is ♭2 or the anchor and k ≥ 5. Those are the open ends that pull back into step 0.

### 4.7 Top level

```c
void sid_new_motif(uint8_t track, uint32_t seed, uint8_t cl, uint16_t *maskOut){
  uint32_t r = seed * 2654435761u + 0x5EED51D1u;
  uint8_t bass = (track == BASS), fam = family(flags);         // row of the template table
  int8_t best[12]; uint16_t bestC = 0xFFFF, bestMask = 1;
  for (uint8_t cand = 0; cand < 24; cand++){
    uint8_t t = pickWeighted(&r, TPL_W[fam] + (bass ? 0 : 6), 6);
    uint16_t m = pickMaskFor(&r, bass, t, cl);                  // §4.6, bit 0 forced
    int8_t deg[12]; fillTemplate(&r, deg, bass ? BASS_TPL[t] : LEAD_TPL[t], cl, bass);
    mutate(&r, deg, 1 + (rnd(&r) & 1), bass);                   // 1-2 slots -> R
    int8_t semi[12]; for (uint8_t i = 0; i < 12; i++) semi[i] = deg2semi(deg[i]);
    uint16_t c = costLine(semi, m, cl, bass, otherSemi(track)); // other line offset by register gap
    if (c < bestC){ bestC = c; memcpy(best, deg, 12); bestMask = m; }
  }
  memcpy(motif[track - MELODIC], best, 12); *maskOut = bestMask;
}
void sid_draw_scale(uint32_t seed){
  uint32_t r = seed ? seed : 1; uint8_t w[15];
  for (uint8_t i = 0; i < 15; i++) w[i] = SCALES[i].weight;
  scaleIdx = pickWeighted(&r, w, 15); loadScale(scaleIdx); rootPc = rnd(&r) % 12;
  sid_new_motif(BASS, rnd(&r), 4, &m5); sid_new_motif(LEAD, rnd(&r), 4, &m6);  // bass first
}
```

Saved sounds store `scaleIdx`, `rootPc` and the degree motifs, as `Zx.c` does. The scale table is flavour-specific, so a SID save must not load in ZX or the reverse: use its own magic and version, per "Flavours are separate firmwares".

### 4.8 Audition check **[D]**

Before freezing the weights:
- Render 40 seeds × {suggested mask, 3 random masks with 3–9 steps on} for each scale family.
- Listen for:
  - a "happy" sound: a major 3rd or 6th on a strong step, or a 7→1 close;
  - mush: too much ♭2, so the tonic is lost;
  - awkward octave jumps in the lead.

The main tuning knobs are the colour band `lo`/`hi`, `IV_*[1]` and `IV_*[6]`, and the template weights.

---

## 5. What not to do

1. **No major-sounding resolutions.**
   - No major 3rd on a strong step, even in Phrygian dominant or double harmonic. There the 3 is a passing colour only.
   - No 5→1 bass under a lead 7→1.
   - Do not end a motif on the 3rd of a scale that has a major 3rd.
2. **No leading-tone cadences.**
   - In scales with a raised 7 (harmonic, Neapolitan or Hungarian minor), let the 7 sit against the tonic as colour, or fall 7→♭6→5. Do not use it to rise into the tonic: 7→1 sounds classical and resolving.
   - Dorian is not in the pool. Its major 6th with a 7→1 close is the brightest minor sound there is [M1].
3. **Do not saturate the dissonance.**
   - If every join is a semitone or tritone, there is no tonal centre left to be threatened. Menace needs a pedal to lean against.
   - Hence the density cap (lead ≤ 45%) and the "once only" vertical clashes.
4. **Not too much randomness.**
   - Sinister cues (Jaws, Halloween, Suspiria) are ostinati with few pitches [M18][M21][M26].
   - Prefer templates with `C`/`V`/`H` over free lines.
   - Under subset playback a repeated cell still reads as a figure, whereas a random 12-note line reads as noise.
5. **No wide, fast lead leaps.**
   - Minor-mode themes use smaller intervals [M3].
   - Leaps of 8 semitones or more between adjacent played steps cost extra (§4.5).
6. **Do not exceed an octave between adjacent played notes.** As in ZX: with any subset of steps, the line falls apart.
7. **Avoid "exotic cartoon" scales.** Persian, double harmonic and Enigmatic quickly sound like a snake charmer, so they get low weight (Enigmatic gets 0).
8. **Do not use whole-tone as a main scale.** It reads as dreamlike, not menacing: weight 1.
9. **Do not put ♭2 in both lines at once,** and **do not put the bass ♭2 on step 0.** The tonic must be heard first for the ♭2 to read as tension.

---

## Sources

- [M1] Temperley & Tan (2013), "Emotional connotations of diatonic modes", *Music Perception* 30(3). Seen only as secondary summaries:
  - UCA 2018 study: https://research.uca.ac.uk/7016/1/2018%20-%20The%20Effects%20of%20Mode%2C%20Pitch%2C%20and%20Dynamics%20on%20Valence%20in%20Piano%20Scales%20and%20Chord%20Progressions.pdf
  - arXiv: https://web3.arxiv.org/pdf/2103.09709
- [M2] Eerola & Schutz (citing Temperley & Tan): Phrygian rated sadder than Aeolian. Durham repository: https://durham-repository.worktribe.com/OutputFile/3948119
- [M3] Huron (2008), "A Comparison of Average Pitch Height and Interval Size in Major- and Minor-key Themes", *Empirical Musicology Review* 3(2): https://kb.osu.edu/items/308f09b1-3516-58e1-b152-386addea7b46
- [M4] Wikipedia, Tritone: https://en.wikipedia.org/wiki/Tritone
- [M5] MusicRadar, Easy guitar theory: Phrygian: https://www.musicradar.com/how-to/easy-guitar-theory-phrygian-mode ; Guitar World, dark Phrygian intervals: https://guitarworld.com/lessons/metal-life-how-use-dark-sound-phrygian-mode-s-flatted-intervals
- [M6] Guitar World, Phrygian dominant metal riffs: https://www.guitarworld.com/lessons/building-metal-riffs-phrygian-dominant-scale
- [M7] Wikipedia, Locrian mode: https://en.wikipedia.org/wiki/Locrian_mode
- [M8] MusicRadar, Easy guitar theory: Locrian: https://musicradar.com/how-to/easy-guitar-theory-locrian-mode
- [M9] Wikipedia, Black metal: https://en.wikipedia.org/wiki/Black_metal
- [M10] Wikipedia, Octatonic scale: https://en.wikipedia.org/wiki/Octatonic_scale
- [M11] Wikipedia, Iwato scale: https://en.wikipedia.org/wiki/Iwato_scale
- [M12] Wikipedia, In scale: https://en.wikipedia.org/wiki/In_scale
- [M13] Wikipedia, Hungarian minor scale: https://en.wikipedia.org/wiki/Hungarian_minor_scale ; Double harmonic scale: https://en.wikipedia.org/wiki/Double_harmonic_scale ; Neapolitan scale: https://en.wikipedia.org/wiki/Neapolitan_scale ; Phrygian dominant scale: https://en.wikipedia.org/wiki/Phrygian_dominant_scale ; Harmonic minor: https://en.wikipedia.org/wiki/Harmonic_minor_scale ; Hirajōshi scale: https://en.wikipedia.org/wiki/Hirajōshi_scale ; Whole-tone scale: https://en.wikipedia.org/wiki/Whole-tone_scale. These are standard interval sets; I did not fetch these pages this session.
- [M14] Wikipedia, Persian scale: https://en.wikipedia.org/wiki/Persian_scale
- [M15] Wikipedia, Enigmatic scale: https://en.wikipedia.org/wiki/Enigmatic_scale
- [M16] Wikipedia, Lament bass: https://en.wikipedia.org/wiki/Lament_bass
- [M17] W. Caplin, lament topic: https://www.music.mcgill.ca/~caplin/lament-topic-and-formal.pdf
- [M18] Wikipedia, Jaws (soundtrack): https://en.wikipedia.org/wiki/Jaws_(soundtrack)
- [M19] OUP blog, the two notes: https://blog.oup.com/2025/08/john-williams-and-the-two-notes-that-changed-cinema/
- [M20] University of Sydney, "Jaws at 50": https://www.sydney.edu.au/news-opinion/news/2025/06/20/jaws-at-50-how-two-notes-terrified-the-world.html
- [M21] Berklee Online, the Halloween theme: https://online.berklee.edu/takenote/the-halloween-theme-what-makes-the-music-so-scary/
- [M22] Hack Music Theory (via Goodreads), Halloween theme: https://www.goodreads.com/author_blog_posts/24193206-how-to-write-a-modulating-melody-music-theory-from-john-carpenter-hal
- [M23] Davidson College, the music of Halloween: https://davidson.edu/news/2021/10/15/somethings-not-right-here-how-music-halloween-rattles-listeners
- [M24] Wikipedia, Assault on Precinct 13 (soundtrack): https://en.wikipedia.org/wiki/Assault_on_Precinct_13_(soundtrack)
- [M25] Contains Moderate Peril, Assault on Precinct 13 theme: https://www.containsmoderateperil.com/blog/2017/3/24/classic-movie-themes-assault-on-precinct-13 ; No Film School: https://nofilmschool.com/best-john-carpenter-scores
- [M26] Wikipedia, Suspiria (1977 soundtrack): https://en.wikipedia.org/wiki/Suspiria_(1977_soundtrack) ; Progarchives review: https://progarchives.com/Review.asp?id=104911
- [M27] Royal Holloway Teacher Hub, Herrmann's film music: https://royalholloway.ac.uk/media/19436/herrmann%20teachinghub.pdf
- [M28] S. Murphy, "Three Audiovisual Correspondences in the Main Title for Vertigo", *Music Theory Online*: https://mtosmt.org/ojs/index.php/mto/article/view/833/184
- [M29] C64-Wiki, Rob Hubbard: https://www.c64-wiki.com/wiki/Rob_Hubbard ; c64audio, Commando: https://c64audio.com/blogs/rob-hubbard-master-of-magic/the-high-cs-comets-commando-chimera
- [M30] Huron (2006), *Sweet Anticipation*, MIT Press. Its role, and the limits of its survey data, as discussed in: https://scholarworks.umass.edu/server/api/core/bitstreams/511c7a6d-6582-4e8e-8438-3e7b20d5f422/content
- [ZX S30, S32, S34] Krumhansl–Kessler profiles, von Hippel & Huron, Toussaint Euclidean rhythms: see `research/zx-spectrum/recipes.md` Sources.
