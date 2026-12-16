/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * The SID flavour's sound engine: six voices in the manner of the Commodore
 * 64's MOS 6581/8580, one per track. Each voice has the SID's oscillator
 * (a phase accumulator read as triangle, sawtooth, pulse with a 12-bit width,
 * the 23-bit noise LFSR, or their AND-combinations), a hidden second
 * oscillator for ring modulation and hard sync, the SID's ADSR with its rate
 * table and piecewise-exponential decay, and its own resonant state-variable
 * filter (low, band, high pass and notch) with a 6581 or 8580 cutoff curve.
 *
 * Instruments are tracker instruments: a wavetable stepping at the frame rate
 * (50 Hz, or 100/200 Hz multispeed) with waveform and note per step, and a
 * pulse table, a filter table, slides and vibrato updated every millisecond.
 * Edges (wrap, pulse, sync reset, ring flip) are band-limited with a
 * two-sample polyBLEP; the filter runs twice per output sample.
 *
 * Tracks 1-4 are percussion, 5 and 6 melodic. A scale and root are drawn at
 * boot; each melodic track holds a 12-note motif in that scale, one note per
 * step. Only the steps that play change, so the motif is drawn to work with
 * any subset of its steps. The scales and motifs lean dark: Phrygian,
 * harmonic minor, Locrian, diminished; semitone and tritone motion.
 *
 * Behaviour follows reSID (GPL-2.0-or-later, Dag Lem) and the MOS 6581
 * datasheet, with reSID's measured 6581 cutoff points and sidlite's 6581
 * cutoff growl (both GPL-2.0-or-later); no code is copied. See research/sid.
 */
#include "Drums.h"

#if defined(__APPLE__) || defined(__linux__)
#define RAM_CODE
#define HOT static inline
#else
#define RAM_CODE __attribute__((section(".volatile_ram_code"), noinline))
/* Helpers of the render loop: always inlined, so nothing it calls runs from flash. */
#define HOT static inline __attribute__((always_inline))
#endif
#include "SidTables.generated.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

enum { Tracks = 6, Melodic = 4, OutputBlock = 24 };
enum { Kick, Snare, Hat, Perc, Bass, Lead };
/* Waveform bytes, as the SID's control register: gate 1 (unused), sync 2,
 * ring 4, test 8, triangle 0x10, saw 0x20, pulse 0x40, noise 0x80. */
enum { WSync = 0x02, WRing = 0x04, WTest = 0x08, WTri = 0x10, WSaw = 0x20, WPulse = 0x40, WNoise = 0x80 };
enum { FLow = 1, FBand = 2, FHigh = 4, F6581 = 8 };
enum { Hold = -128 };          /* wavetable note: keep the pitch */
enum { NoteAbs, NoteSemis, NoteDegrees };

static uint32_t rnd(uint32_t *s)
{
    uint32_t x = *s ? *s : 0x2545F491u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}
static unsigned between(uint32_t *s, unsigned lo, unsigned hi) { return lo + rnd(s) % (hi - lo + 1); }
static int sbetween(uint32_t *s, int lo, int hi) { return lo + (int)(rnd(s) % (unsigned)(hi - lo + 1)); }
static bool chance(uint32_t *s, unsigned percent) { return rnd(s) % 100 < percent; }
HOT int iabs(int x) { return x < 0 ? -x : x; }

/* ---------------------------------------------------------------- scale and motifs */

#include "SidMelody.h"

/* ---------------------------------------------------------------- recipes */

/* research/sid/recipes.md: GoatTracker-style instruments, values calibrated
 * from GoatTracker 2's example songs and Hubbard's Monty on the Run driver. */
typedef struct {
    uint8_t family;
    uint8_t tick;          /* ms per wavetable frame: 20 is the 50 Hz frame */
    uint8_t ad, sr;        /* SID attack/decay and sustain/release nibbles */
    uint8_t gate;          /* drums: frames with the gate on */
    uint8_t gateQ;         /* melodic: note length, quarters of a step */
    uint8_t waveN, waveLoop;   /* steps; loop back to waveLoop (waveN: hold the last) */
    uint8_t wave[8];
    int8_t note[8];        /* drums: absolute MIDI; melodic: by noteMode; Hold keeps it */
    uint8_t noteMode;
    uint8_t tuned;         /* drums: pitched to the scale, so they move with the transpose */
    uint8_t filter;        /* FLow/FBand/FHigh, F6581 for the 6581 curve; 0 bypass */
    uint8_t res;           /* 0-15 */
    uint8_t drive;         /* 6581 input drive, 0-3 */
    uint16_t cut, cutEnd;  /* 11-bit cutoff, start and target */
    uint8_t cutRate;       /* Q8 glide toward cutEnd per ms */
    int8_t cutEnv;         /* cutoff follows the envelope: x16 per level/256 */
    uint8_t cutKey;        /* melodic: cutoff tracks the note, x8 per semitone */
    uint16_t pw;           /* 12-bit */
    int8_t pwSpeed;        /* per ms */
    uint16_t pwLo, pwHi;
    int16_t slide;         /* pitch units (1/64 semitone) per ms */
    uint16_t slideMul;     /* Q8 per ms: below 256 the slide slows, above it speeds up */
    int16_t bend;          /* melodic: start this far from the note, back in bendMs */
    uint8_t bendMs;
    uint8_t glide;         /* melodic: from the previous note in this many ms (0: off) */
    int8_t modSemis;       /* ring/sync modulator against the voice's pitch */
    int8_t modFine;        /* 1/64 semitones */
    int16_t modSlide;      /* modulator glide, pitch units per ms (sync sweeps) */
    uint8_t vibDelay, vibDepth, vibSpeed;   /* ms/4, pitch units, period (8 x + 8 ms) */
    int8_t octave;
    uint8_t gain;          /* Q6 loudness trim */
} Patch;

enum {
    /* kick */ KStep, KSlide, KFilter, KSub,
    /* snare */ SWave, SFilter, SClap, SRing,
    /* hat */ HNoise, HMetal, HGlitch,
    /* perc */ PTom, PBell, PSync, PDrip, PZap,
    /* bass */ BFilter, BPulse, BSync, BRing, BOctave, BCombo,
    /* lead */ LPulse, LSync, LArp, LBell, LFilter, LPluck,
};
static const uint8_t trackFamilies[Tracks][6] = {
    {KStep, KSlide, KFilter, KSub}, {SWave, SFilter, SClap, SRing}, {HNoise, HMetal, HGlitch},
    {PTom, PBell, PSync, PDrip, PZap}, {BFilter, BPulse, BSync, BRing, BOctave, BCombo},
    {LPulse, LSync, LArp, LBell, LFilter, LPluck}};
static const uint8_t familyCounts[Tracks] = {4, 4, 3, 5, 6, 6};

/* Bass: the lowest root at or above E1 (MIDI 28). Lead: at or above G3 (55). */
static int rootMidi(unsigned track) { return track == Bass ? 28 + (scaleRoot + 8) % 12 : 55 + (scaleRoot + 5) % 12; }

/* A pitch in the scale for tuned percussion: root, fifth, flat second or the tritone. */
static int scaleNote(uint32_t *s, int base)
{
    static const int8_t semis[4] = {0, 7, 1, 6};
    static const uint8_t w[4] = {40, 25, 20, 15};
    const int x = deg2semi(degreeOf(semis[pickWeighted(s, w, 4)]));
    return base + scaleRoot + x;
}

/* An ADSR nibble pair. */
static uint8_t nib(unsigned hi, unsigned lo) { return (uint8_t)((hi & 15) << 4 | (lo & 15)); }

/* A filter on some draws: mode, the 6581 or 8580 curve, resonance, cutoff. */
static void addFilter(Patch *p, bool old, unsigned mode, unsigned resLo, unsigned resHi, unsigned cut, unsigned cutEnd,
                      unsigned rate, uint32_t *s)
{
    p->filter = (uint8_t)(mode | (old ? F6581 : 0));
    p->res = (uint8_t)between(s, resLo, resHi);
    /* The 6581's dead zone: below 384 its cutoff barely moves. */
    if (old && cut < 384 && cutEnd < 384) cut += 256, cutEnd += 256;
    p->cut = (uint16_t)cut;
    p->cutEnd = (uint16_t)cutEnd;
    p->cutRate = (uint8_t)rate;
}

static void drawPatch(Patch *p, unsigned track, unsigned family, uint32_t seed)
{
    uint32_t s = seed * 2246822519u + family * 0x9E3779B9u + track;
    memset(p, 0, sizeof(*p));
    p->family = (uint8_t)family;
    p->tick = 20;
    p->gain = 64;
    p->pw = 2048;
    p->pwHi = 3840;
    p->pwLo = 256;
    p->slideMul = 256;
    p->cut = p->cutEnd = 2047;
    p->gate = 1;
    const bool old = chance(&s, 60);   /* the 6581's curve and grit, or the 8580's */
    switch (family) {
    case KStep: {
        /* P1, GoatTracker's kick: a noise frame, then pulse or triangle on
         * absolute notes falling 2-8 semitones a frame, to 82 Hz or below. */
        const bool tri = chance(&s, 55);
        unsigned n = between(&s, 4, 7);
        int note = sbetween(&s, 48, 56);
        p->wave[0] = WNoise;
        p->note[0] = (int8_t)between(&s, 96, 106);
        const int end = sbetween(&s, 26, 36);
        const int step = (note - end + (int)n - 2) / (int)(n - 1);
        for (unsigned i = 1; i <= n; ++i) {
            const bool tail = tri || (chance(&s, 40) && i > n / 2);
            p->wave[i] = tail ? WTri : WPulse;
            p->note[i] = (int8_t)(note < end ? end : note);
            note -= step;
        }
        p->waveN = (uint8_t)(n + 1);
        p->waveLoop = p->waveN;
        p->pw = (uint16_t)between(&s, 0x600, 0x900);
        p->ad = nib(0, between(&s, 6, 9));
        p->sr = chance(&s, 50) ? 0 : nib(between(&s, 8, 11), between(&s, 6, 8));
        p->gate = (uint8_t)(n - 1);
        if (chance(&s, 40)) p->tick = 10;   /* 2x multispeed: a smoother fall */
        p->gain = tri ? 120 : 74;
        break;
    }
    case KSlide: {
        /* P2, Hubbard's drum: noise for one frame, then pulse or triangle
         * falling linearly in Hz, so ever faster in pitch. */
        p->waveN = 2;
        p->wave[0] = WNoise;
        p->note[0] = (int8_t)between(&s, 90, 104);
        p->wave[1] = chance(&s, 60) ? WPulse : WTri;
        p->note[1] = (int8_t)between(&s, 46, 58);
        p->waveLoop = 2;
        p->slide = (int16_t)-sbetween(&s, 4, 10);
        p->slideMul = (uint16_t)between(&s, 258, 262);
        p->ad = nib(0, between(&s, 6, 9));
        p->sr = nib(0, between(&s, 6, 9));
        p->gate = 1;
        p->gain = p->wave[1] == WTri ? 120 : 74;
        break;
    }
    case KFilter: {
        /* P4: a saw or pulse thud through a closing resonant low pass. */
        p->waveN = 2;
        p->wave[0] = WNoise;
        p->note[0] = (int8_t)between(&s, 90, 100);
        p->wave[1] = chance(&s, 50) ? WSaw : WPulse;
        p->note[1] = (int8_t)between(&s, 40, 48);
        p->waveLoop = 2;
        p->pw = (uint16_t)between(&s, 600, 1600);
        p->slide = (int16_t)-sbetween(&s, 15, 30);
        p->slideMul = (uint16_t)between(&s, 246, 251);
        addFilter(p, old, FLow, 6, 12, between(&s, 900, 1500), between(&s, 0, 120), between(&s, 8, 24), &s);
        p->drive = old ? (uint8_t)between(&s, 1, 3) : 0;
        p->ad = nib(0, between(&s, 7, 9));
        p->sr = nib(0, between(&s, 7, 9));
        p->gain = 92;
        break;
    }
    case KSub: {
        /* A triangle swept smoothly down from high, at 4x: the long sub drop. */
        p->waveN = 2;
        p->wave[0] = WNoise;
        p->note[0] = (int8_t)between(&s, 96, 106);
        p->wave[1] = WTri;
        p->note[1] = (int8_t)between(&s, 52, 64);
        p->waveLoop = 2;
        p->tick = 5;
        p->slide = (int16_t)-sbetween(&s, 30, 60);
        p->slideMul = (uint16_t)between(&s, 244, 250);
        p->ad = nib(0, between(&s, 8, 10));
        p->sr = nib(between(&s, 4, 8), between(&s, 7, 9));
        p->gate = 8;
        p->gain = 120;
        break;
    }
    case SWave: {
        /* P3: noise crack, a pulse or triangle body, then noise with the
         * gate off, falling and darkening. */
        p->waveN = 5;
        p->wave[0] = WNoise;
        p->note[0] = (int8_t)between(&s, 100, 107);
        p->wave[1] = chance(&s, 65) ? WPulse : WTri;
        p->note[1] = (int8_t)scaleNote(&s, 48);
        p->tuned = 1;
        p->wave[2] = p->wave[1];
        p->note[2] = (int8_t)(p->note[1] + (chance(&s, 30) ? 3 : -sbetween(&s, 2, 6)));
        p->wave[3] = WNoise;
        p->note[3] = (int8_t)between(&s, 94, 104);
        p->wave[4] = WNoise;
        p->note[4] = (int8_t)(p->note[3] - (int)between(&s, 3, 12));
        p->waveLoop = 5;
        p->pw = 0x800;
        p->ad = nib(0, between(&s, 0, 5));
        p->sr = chance(&s, 50) ? nib(between(&s, 14, 15), between(&s, 5, 9)) : nib(0, 9);
        p->gate = 3;
        if (chance(&s, 30)) p->tick = 10;
        p->gain = 60;
        break;
    }
    case SFilter: {
        /* P4: the wavetable snare through a resonant band or high pass, or a
         * closing low pass: a sinister "tssk". */
        p->waveN = 3;
        p->wave[0] = WNoise;
        p->note[0] = (int8_t)between(&s, 100, 107);
        p->wave[1] = WPulse;
        p->note[1] = (int8_t)scaleNote(&s, 48);
        p->tuned = 1;
        p->wave[2] = WNoise;
        p->note[2] = (int8_t)between(&s, 92, 104);
        p->waveLoop = 3;
        p->pw = 0x800;
        const unsigned kind = rnd(&s) % 4;
        if (kind == 0) addFilter(p, old, FLow, 4, 8, between(&s, 1500, 2000), between(&s, 300, 700), between(&s, 6, 18), &s);
        else if (kind == 1) addFilter(p, old, FHigh, 10, 15, between(&s, 1000, 1500), 1000, 0, &s);
        else if (kind == 2) addFilter(p, old, FBand, 8, 15, between(&s, 700, 1100), between(&s, 1500, 1900), between(&s, 4, 12), &s);
        else addFilter(p, old, FLow | FBand, 6, 12, between(&s, 1200, 1800), between(&s, 500, 900), between(&s, 4, 12), &s);
        p->ad = nib(0, between(&s, 7, 9));
        p->sr = nib(0, between(&s, 7, 9));
        p->gate = 2;
        p->gain = kind == 1 ? 96 : 80;
        break;
    }
    case SClap: {
        /* P7: two or three noise bursts 5-15 ms apart, test-bit silences
         * between, then a tail; a band pass on some. */
        const unsigned bursts = between(&s, 2, 3);
        unsigned i = 0;
        int note = sbetween(&s, 100, 106);
        for (unsigned b = 0; b < bursts; ++b) {
            p->wave[i] = WNoise;
            p->note[i++] = (int8_t)note;
            p->wave[i] = WTest;
            p->note[i++] = Hold;
            note -= sbetween(&s, 1, 4);
        }
        p->wave[i] = WNoise;
        p->note[i++] = (int8_t)note;
        p->waveN = (uint8_t)i;
        p->waveLoop = (uint8_t)i;
        p->tick = (uint8_t)between(&s, 4, 8);
        p->ad = nib(0, 0);
        p->sr = nib(15, between(&s, 6, 8));
        p->gate = (uint8_t)i;
        if (chance(&s, 50)) addFilter(p, old, FBand, 6, 10, between(&s, 1100, 1600), 0, 0, &s), p->cutEnd = p->cut;
        p->gain = 54;
        break;
    }
    case SRing: {
        /* A ring-modulated triangle body at a tritone or flat-ninth ratio,
         * then noise: a clangy metal snare. */
        p->waveN = 4;
        p->wave[0] = WNoise;
        p->note[0] = (int8_t)between(&s, 100, 107);
        p->wave[1] = WTri | WRing;
        p->note[1] = (int8_t)between(&s, 60, 72);
        p->wave[2] = WNoise;
        p->note[2] = (int8_t)between(&s, 94, 104);
        p->wave[3] = WNoise;
        p->note[3] = (int8_t)(p->note[2] - 5);
        p->waveLoop = 4;
        p->modSemis = (int8_t)(chance(&s, 50) ? 6 : 13);
        p->modFine = (int8_t)sbetween(&s, -20, 20);
        p->tick = 10;
        p->ad = nib(0, between(&s, 7, 9));
        p->sr = nib(0, between(&s, 7, 9));
        p->gate = 2;
        p->gain = 64;
        break;
    }
    case HNoise: {
        /* P5: noise at the top, closed (gate one frame, release 0-2), open
         * (gate held, sustain 1-4) or a cymbal (sustain 8-12, shimmering). */
        p->waveN = 1;
        p->wave[0] = WNoise;
        p->note[0] = (int8_t)between(&s, 100, 107);
        p->waveLoop = 1;
        const unsigned kind = rnd(&s) % 10;
        if (kind < 6) {
            p->ad = nib(0, between(&s, 0, 2));
            p->sr = nib(0, between(&s, 0, 3));
            p->tick = 10;
            p->gate = (uint8_t)between(&s, 1, 2);
        } else if (kind < 9) {
            p->ad = nib(0, between(&s, 4, 6));
            p->sr = nib(between(&s, 1, 4), between(&s, 6, 8));
            p->gate = (uint8_t)between(&s, 4, 10);
        } else {
            p->waveN = 2;
            p->wave[1] = WNoise;
            p->note[1] = (int8_t)(p->note[0] - (int)between(&s, 1, 2));
            p->waveLoop = 0;
            p->ad = nib(0, 8);
            p->sr = nib(between(&s, 8, 12), between(&s, 9, 10));
            p->gate = (uint8_t)between(&s, 3, 6);
        }
        if (chance(&s, 40)) addFilter(p, old, FHigh, 0, 8, between(&s, 1100, 1700), 0, 0, &s), p->cutEnd = p->cut;
        p->gain = 56;
        break;
    }
    case HMetal: {
        /* P8 as a hat: a ring-modulated triangle way up at an inharmonic
         * ratio, then noise; 4x frames, high passed. */
        static const int16_t ratios[7] = {384, 448, 573, 959, 1124, 1269, 1384};   /* 1.41-3.5x, in 1/64 semis */
        p->waveN = 2;
        p->wave[0] = WTri | WRing;
        p->note[0] = (int8_t)between(&s, 88, 100);
        p->wave[1] = WNoise;
        p->note[1] = (int8_t)between(&s, 100, 107);
        p->waveLoop = chance(&s, 50) ? 0 : 2;   /* alternate the two: a sizzle */
        const int16_t r = ratios[rnd(&s) % 7];
        p->modSemis = (int8_t)(r / 64);
        p->modFine = (int8_t)(r % 64);
        p->tick = 5;
        addFilter(p, old, FHigh, 2, 10, between(&s, 1000, 1500), 0, 0, &s);
        p->cutEnd = p->cut;
        p->ad = nib(0, between(&s, 2, 6));
        p->sr = nib(0, between(&s, 2, 6));
        p->gate = (uint8_t)between(&s, 1, 3);
        p->gain = 70;
        break;
    }
    case HGlitch: {
        /* P11: rows of noise, test-bit silence, pulse bursts and noise with
         * pulse (the LFSR emptying), 4x frames: industrial ticks. */
        static const uint8_t rows[5] = {WNoise, WTest, WPulse, WNoise | WPulse, WNoise};
        p->waveN = (uint8_t)between(&s, 5, 8);
        unsigned audible = 0;
        for (unsigned i = 0; i < p->waveN; ++i) {
            p->wave[i] = rows[rnd(&s) % 5];
            if (!i) p->wave[i] = WNoise;
            audible += p->wave[i] != WTest;
            p->note[i] = (int8_t)(p->wave[i] & WPulse ? between(&s, 80, 96) : between(&s, 98, 107));
        }
        p->waveLoop = p->waveN;
        p->pw = (uint16_t)between(&s, 0x200, 0x600);
        p->tick = (uint8_t)between(&s, 4, 6);
        p->ad = 0;
        p->sr = nib(between(&s, 8, 12), between(&s, 2, 5));
        p->gate = p->waveN;
        if (chance(&s, 40)) addFilter(p, old, FHigh, 4, 12, between(&s, 900, 1400), 0, 0, &s), p->cutEnd = p->cut;
        p->gain = audible * 2 > p->waveN ? 48 : 60;
        break;
    }
    case PTom: {
        /* P6: a tom on relative notes falling from +12-+24 to the scale
         * note, triangle or pulse, a noise frame first. */
        const bool tri = chance(&s, 55);
        p->noteMode = NoteAbs;
        const int base = scaleNote(&s, chance(&s, 50) ? 36 : 48);
        p->tuned = 1;
        int rel = sbetween(&s, 12, 20);
        const int step = sbetween(&s, 2, 6);
        p->wave[0] = WNoise;
        p->note[0] = (int8_t)between(&s, 92, 104);
        unsigned i = 1;
        for (; i < 7 && rel > 0; ++i, rel -= step) {
            p->wave[i] = tri ? WTri : WPulse;
            p->note[i] = (int8_t)(base + rel);
        }
        p->wave[i] = tri ? WTri : WPulse;
        p->note[i++] = (int8_t)base;
        p->waveN = (uint8_t)i;
        p->waveLoop = (uint8_t)i;
        p->tick = chance(&s, 50) ? 10 : 20;
        p->ad = nib(between(&s, 0, 1), between(&s, 8, 10));
        p->sr = nib(0, between(&s, 8, 10));
        p->gate = (uint8_t)(i > 3 ? i - 2 : 1);
        p->gain = tri ? 110 : 68;
        break;
    }
    case PBell: {
        /* P8: a ring-modulated triangle bell at a tritone or flat-ninth
         * ratio, decay only; a warping gong on some. */
        static const int8_t ratios[5] = {6, 13, 18, -6, 11};
        p->waveN = 1;
        p->wave[0] = WTri | WRing;
        p->note[0] = (int8_t)scaleNote(&s, chance(&s, 50) ? 60 : 72);
        p->tuned = 1;
        p->waveLoop = 1;
        p->modSemis = ratios[rnd(&s) % 5];
        p->modFine = (int8_t)sbetween(&s, -12, 12);
        if (chance(&s, 30)) p->modSlide = (int16_t)sbetween(&s, -3, 3);
        p->ad = nib(0, between(&s, 9, 11));
        p->sr = nib(0, between(&s, 9, 11));
        if (chance(&s, 35)) addFilter(p, old, FBand, 4, 10, between(&s, 800, 1500), 0, 0, &s), p->cutEnd = p->cut;
        p->gain = 84;
        break;
    }
    case PSync: {
        /* P9: hard sync, the voice's pitch sweeping against the modulator:
         * a falling formant "zoww", or rising like an alarm. */
        p->waveN = 1;
        p->wave[0] = (chance(&s, 50) ? WSaw : WPulse) | WSync;
        p->note[0] = (int8_t)scaleNote(&s, 36);
        p->tuned = 1;
        p->waveLoop = 1;
        const bool down = chance(&s, 70);
        p->octave = (int8_t)(down ? 24 : 0);
        p->modSemis = (int8_t)(down ? -24 : 0);
        p->slide = (int16_t)(down ? -sbetween(&s, 8, 24) : sbetween(&s, 6, 16));
        p->slideMul = 255;
        p->pw = 2048;
        p->ad = nib(0, between(&s, 8, 9));
        p->sr = nib(0, between(&s, 8, 9));
        p->gate = 2;
        if (chance(&s, 40)) addFilter(p, old, FLow, 6, 12, between(&s, 1300, 1900), between(&s, 200, 600), between(&s, 3, 10), &s);
        p->gain = 50;
        break;
    }
    case PDrip: {
        /* A falling (or rising) resonant band pass on a thin pulse: a drip in a dark room. */
        p->waveN = 1;
        p->wave[0] = chance(&s, 50) ? WPulse : WSaw;
        p->note[0] = (int8_t)scaleNote(&s, 36);
        p->tuned = 1;
        p->waveLoop = 1;
        p->pw = (uint16_t)between(&s, 300, 900);
        addFilter(p, old, FBand, 12, 15, between(&s, 1300, 1800), between(&s, 300, 800), between(&s, 2, 8), &s);
        if (chance(&s, 35)) {
            const uint16_t c = p->cut;
            p->cut = p->cutEnd;
            p->cutEnd = c;
        }
        p->ad = nib(0, between(&s, 8, 10));
        p->sr = nib(0, between(&s, 8, 10));
        p->gain = 84;
        break;
    }
    case PZap: {
        /* P10: a thin pulse or triangle falling 6-12 semitones a frame, or
         * sweeping up and cut; ring on some. */
        const bool up = chance(&s, 30);
        p->waveN = 1;
        p->wave[0] = (chance(&s, 60) ? WPulse : WTri) | (chance(&s, 25) ? WRing : 0);
        if (p->wave[0] & WRing) p->wave[0] = WTri | WRing, p->modSemis = 6;
        p->note[0] = (int8_t)(up ? between(&s, 56, 66) : between(&s, 86, 100));
        p->waveLoop = 1;
        p->pw = (uint16_t)between(&s, 0x200, 0x400);
        p->slide = (int16_t)(up ? sbetween(&s, 16, 30) : -sbetween(&s, 20, 40));
        p->ad = nib(0, between(&s, 6, 8));
        p->sr = nib(0, between(&s, 5, 7));
        p->gate = (uint8_t)between(&s, 1, 3);
        p->tick = 10;
        p->gain = p->wave[0] & WTri ? 90 : 56;
        break;
    }
    default: {
        /* Melodic voices. */
        p->waveN = 1;
        p->waveLoop = 1;
        p->noteMode = NoteSemis;
        p->gateQ = (uint8_t)between(&s, 2, 7);
        p->ad = nib(between(&s, 0, 2), between(&s, 6, 9));
        p->sr = nib(between(&s, 7, 11), between(&s, 6, 9));
        p->gain = track == Bass ? 64 : 48;
        if (chance(&s, 30)) {
            /* The sinister bend: in from a semitone above or below. */
            p->bend = (int16_t)(chance(&s, 60) ? 64 : -64);
            p->bendMs = (uint8_t)between(&s, 20, 70);
        } else if (chance(&s, 20)) {
            /* M9: glide from the last note. */
            p->glide = (uint8_t)between(&s, 20, 80);
        }
        switch (family) {
        case BFilter:
        case LFilter: {
            /* M3: a noise click, then saw or pulse through a resonant low pass,
             * plucked (cutoff falling with the envelope) or growling. */
            p->waveN = 2;
            p->wave[0] = WNoise;
            p->note[0] = 48;
            p->wave[1] = chance(&s, 65) ? WSaw : WPulse;
            p->note[1] = 0;
            p->waveLoop = 1;
            if (chance(&s, 40)) p->waveN = 1, p->wave[0] = p->wave[1], p->note[0] = 0;
            p->pw = (uint16_t)between(&s, 0x200, 0x800);
            p->pwSpeed = (int8_t)(p->wave[1] == WPulse ? between(&s, 0, 2) : 0);
            p->pwLo = 0x100;
            p->pwHi = 0xA00;
            const unsigned mode = family == LFilter && chance(&s, 30) ? FBand : FLow;
            addFilter(p, old, mode, 6, 12, between(&s, 64, family == LFilter ? 600 : 400), 0, 0, &s);
            p->cutEnd = p->cut;
            p->drive = old ? (uint8_t)between(&s, 0, 2) : 0;
            p->cutEnv = (int8_t)between(&s, 24, 80);
            p->cutKey = 2;
            if (chance(&s, 35)) {
                /* The growl: a slow sweep instead of a pluck. */
                p->cutEnv = (int8_t)between(&s, 0, 16);
                p->cutEnd = (uint16_t)(p->cut + between(&s, 300, 700));
                p->cutRate = 1;
            }
            p->ad = nib(0, between(&s, 6, 9));
            p->sr = nib(between(&s, 2, 8), between(&s, 5, 8));
            p->gain = (uint8_t)(family == BFilter ? 72 : 52);
            break;
        }
        case BPulse:
        case LPulse:
            /* M1 and M7: pulse-width modulation, slow and narrow, the lead
             * with a late, shallow vibrato and a one-frame triangle chiff. */
            p->wave[0] = WPulse;
            p->pw = (uint16_t)between(&s, 0x080, 0x600);
            p->pwSpeed = (int8_t)(chance(&s, 50) ? between(&s, 1, 2) : -(int)between(&s, 1, 2));
            p->pwLo = (uint16_t)between(&s, 0x080, 0x300);
            p->pwHi = (uint16_t)between(&s, 0x700, 0xE00);
            if (family == LPulse) {
                p->vibDelay = (uint8_t)between(&s, 30, 90);
                p->vibDepth = (uint8_t)between(&s, 8, 24);
                p->vibSpeed = (uint8_t)between(&s, 8, 16);
                if (chance(&s, 50)) {
                    p->waveN = 2;
                    p->wave[0] = WTri;
                    p->note[0] = 12;
                    p->wave[1] = WPulse;
                    p->note[1] = 0;
                    p->waveLoop = 1;
                }
            }
            if (chance(&s, 45)) {
                addFilter(p, old, FLow, 2, 8, between(&s, 500, 1300), 0, 0, &s);
                p->cutEnd = p->cut;
                p->cutKey = 2;
            }
            p->sr = nib(between(&s, 5, 8), between(&s, 10, 12));
            p->gain = (uint8_t)(family == BPulse ? 60 : 44);
            break;
        case BSync:
        case LSync:
            /* M5: the voice at 1.5-4x a hidden modulator that plays the note,
             * the ratio sweeping: a tearing growl or scream. */
            p->wave[0] = (chance(&s, 60) ? WSaw : WPulse) | WSync;
            p->pw = 2048;
            p->modSemis = (int8_t)-sbetween(&s, 7, 24);
            p->modSlide = (int16_t)sbetween(&s, -2, 4);
            if (chance(&s, 50)) {
                /* The carrier falls a semitone a frame after note-on. */
                p->slide = (int16_t)-sbetween(&s, 2, 4);
                p->slideMul = 250;
            }
            if (family == LSync) {
                p->vibDelay = (uint8_t)between(&s, 40, 90);
                p->vibDepth = (uint8_t)between(&s, 8, 20);
                p->vibSpeed = (uint8_t)between(&s, 8, 14);
            }
            p->octave = (int8_t)-p->modSemis;   /* the modulator on the note, the voice above it */
            if (chance(&s, 50)) {
                addFilter(p, old, FLow, 3, 10, between(&s, 500, 1200), 0, 0, &s);
                p->cutEnd = p->cut;
                p->cutEnv = (int8_t)between(&s, 0, 50);
                p->cutKey = 2;
            }
            p->ad = nib(0, between(&s, 2, 8));
            p->sr = nib(between(&s, 7, 10), between(&s, 9, 12));
            p->gain = (uint8_t)(family == BSync ? 52 : 38);
            break;
        case BRing:
        case LBell: {
            /* M6: ring modulation at a dark ratio, bell (decay only) or pad (slow attack). */
            static const int8_t ratios[5] = {6, 1, 13, -11, 18};
            p->wave[0] = WTri | WRing;
            p->modSemis = ratios[rnd(&s) % 5];
            p->modFine = (int8_t)sbetween(&s, -6, 6);
            if (family == LBell) {
                const bool pad = chance(&s, 30);
                p->ad = pad ? nib(between(&s, 8, 11), 9) : nib(0, between(&s, 9, 10));
                p->sr = pad ? nib(between(&s, 8, 12), 10) : nib(between(&s, 0, 4), between(&s, 8, 10));
            }
            p->gain = (uint8_t)(family == BRing ? 92 : 64);
            break;
        }
        case BOctave: {
            /* M10: the Hubbard/Gray octave hop, every frame (a buzz) or every few. */
            const unsigned hold = between(&s, 1, 4);
            p->waveN = (uint8_t)(2 * hold);
            const uint8_t w = chance(&s, 60) ? WPulse : WSaw;
            for (unsigned i = 0; i < p->waveN; ++i) {
                p->wave[i] = w;
                p->note[i] = (int8_t)(i < hold ? 0 : 12);
            }
            p->waveLoop = 0;
            p->pw = (uint16_t)between(&s, 0x300, 0x800);
            p->pwSpeed = (int8_t)between(&s, 0, 2);
            p->pwLo = 0x200;
            p->pwHi = 0xB00;
            if (chance(&s, 40)) {
                addFilter(p, old, FLow, 4, 8, between(&s, 400, 900), 0, 0, &s);
                p->cutEnd = p->cut;
                p->cutKey = 2;
            }
            p->ad = nib(0, between(&s, 6, 9));
            p->sr = nib(between(&s, 10, 15), between(&s, 6, 9));
            p->gain = w == WPulse ? 56 : 62;
            break;
        }
        case BCombo: {
            /* M4 and M8: a noise click and a kick body that turns into the
             * note, on pulse-and-triangle or saw-and-triangle. */
            static const uint8_t combos[3] = {WPulse | WTri, WSaw | WTri, WPulse | WSaw};
            const uint8_t w = combos[rnd(&s) % 3];
            p->waveN = 3;
            p->wave[0] = WNoise;
            p->note[0] = 48;
            p->wave[1] = w;
            p->note[1] = 12;
            p->wave[2] = w;
            p->note[2] = 0;
            p->waveLoop = 2;
            p->pw = (uint16_t)between(&s, 0x200, 0x700);
            p->pwSpeed = (int8_t)between(&s, 1, 3);
            p->pwLo = 0x100;
            p->pwHi = 0x900;
            p->ad = nib(0, between(&s, 4, 8));
            p->sr = nib(between(&s, 8, 13), between(&s, 6, 9));
            p->gain = w == (WSaw | WTri) ? 140 : 120;
            break;
        }
        case LArp: {
            /* M2: a chord at the frame rate from the dark set: minor,
             * diminished, the phrygian cluster, tritone, minor flat six, m7b5.
             * Every one minor or diminished: no major triad, inverted or not. */
            static const int8_t chords[9][4] = {
                {0, 3, 7, 12}, {0, 3, 6, 12}, {0, 1, 7, 12}, {0, 6, 12, 6}, {0, 3, 7, 8},
                {0, 3, 6, 10}, {0, 3, 5, 7}, {0, 3, 14, 3}, {0, 7, 12, 7}};
            static const uint8_t weights[9] = {25, 15, 12, 10, 10, 8, 5, 5, 10};
            const unsigned k = pickWeighted(&s, weights, 9);
            const bool upDown = chance(&s, 35);
            p->waveN = upDown ? 6 : 4;
            const uint8_t w = chance(&s, 60) ? WPulse : WSaw;
            static const uint8_t order[6] = {0, 1, 2, 3, 2, 1};
            for (unsigned i = 0; i < p->waveN; ++i) {
                p->wave[i] = w;
                p->note[i] = chords[k][order[i]];
            }
            p->waveLoop = 0;
            p->tick = chance(&s, 60) ? 20 : 40;
            p->pw = (uint16_t)between(&s, 0x300, 0x900);
            p->pwSpeed = (int8_t)between(&s, 0, 1);
            p->pwLo = 0x200;
            p->pwHi = 0xA00;
            p->ad = nib(0, between(&s, 0, 7));
            p->sr = nib(between(&s, 4, 6), between(&s, 8, 11));
            if (chance(&s, 35)) {
                addFilter(p, old, FLow, 4, 10, between(&s, 700, 1400), 0, 0, &s);
                p->cutEnd = p->cut;
            }
            p->gain = 40;
            break;
        }
        default: {   /* LPluck */
            /* M8 and M4: a noise frame, then saw-and-triangle, pulse-and-saw or
             * saw, decaying with no sustain; a low pass closing on some. */
            static const uint8_t waves[3] = {WSaw | WTri, WPulse | WSaw, WSaw};
            const uint8_t w = waves[rnd(&s) % 3];
            p->waveN = 2;
            p->wave[0] = WNoise;
            p->note[0] = 24;
            p->wave[1] = w;
            p->note[1] = 0;
            p->waveLoop = 1;
            p->pw = (uint16_t)between(&s, 0x100, 0x500);
            p->tick = 10;
            p->ad = nib(0, between(&s, 8, 10));
            p->sr = nib(0, between(&s, 6, 9));
            if (chance(&s, 55)) {
                addFilter(p, old, FLow, 6, 12, between(&s, 300, 800), 0, 0, &s);
                p->cutEnd = p->cut;
                p->cutEnv = (int8_t)between(&s, 40, 100);
                p->cutKey = 2;
            }
            p->gain = w == WSaw ? 48 : 110;
            break;
        }
        }
        break;
    }
    }
    if (!p->tick) p->tick = 1;
    /* Loudness per family, measured by tools/sid-check loud (the loudest
     * 20 ms over 16 draws): kick -12, snare -15, hat -19, perc -16, bass -14
     * and lead -18 dB. */
    static const uint8_t familyTrim[] = {68, 72, 50, 63, 74, 57, 115, 88, 75, 87, 104, 43, 65, 69, 142, 60, 55, 72, 100, 71, 69, 49, 63, 87, 89, 61, 66, 39};
    const unsigned g = (unsigned)p->gain * familyTrim[family] >> 6;
    p->gain = (uint8_t)(g > 255 ? 255 : g);
}

/* ---------------------------------------------------------------- voices */

enum { EnvAttack, EnvDecay, EnvRelease };

typedef struct {
    /* audio rate */
    uint32_t phase, inc, recip;      /* recip: 0xFFFF0000 / (inc >> 16), for edge fractions */
    uint32_t mphase, minc, mrecip;   /* the modulator */
    uint32_t lfsr;
    uint16_t noise;                  /* 12-bit noise output */
    uint16_t pwPhase;                /* pulse width as the top 12 bits of the phase */
    uint8_t wave;                    /* the waveform byte now */
    uint8_t mode;                    /* filter outputs */
    uint8_t sat;                     /* 6581: 1 plus its drive; 0 on the 8580 */
    uint8_t on, silent;
    int32_t prevW;                   /* the previous sample's waveform, delayed for polyBLEP */
    int32_t envFrom, envTo;          /* Q16 levels 0-255, interpolated over a block */
    int32_t lp, bp, dc;              /* dc: Q8 */
    int32_t f, damp;                 /* Q15 */
    /* control rate */
    Patch patch;
    int32_t env;                     /* Q16, 0 to 255 << 16 */
    uint8_t envState, gateOn;
    uint16_t frame, frameLeft;
    uint16_t ms, gateMs;
    int32_t pitch;                   /* 1/64 semitones */
    int32_t slide;                   /* Q8 pitch units per ms */
    int32_t slideAcc;                /* Q8 */
    int32_t modAcc;
    int32_t cutRun;                  /* Q8 of the 11-bit cutoff */
    int32_t pwRun;
    int8_t pwDir;
    int16_t bendLeft, bendBy;
    uint8_t bendMs;
    uint8_t lastNote;
    uint8_t note, drive, crush, hold;
    int8_t degree;
    int16_t level;                   /* Q8: track level x hit level x recipe gain */
    int16_t tone, mix;               /* Q8: the recipe gain, and the track and hit levels */
    int32_t crushHeld;               /* the tank's crusher: the held sample, */
    uint8_t crushLeft;               /* and how many more output samples it holds */
    int16_t panLeft, panRight;
    uint16_t send;
} Voice;

static Voice voices[Tracks];
/* Shift + mute: each melodic track's octave, and the motifs' transposition
 * in semitones, both -2 to 2; the session keeps them. */
static int8_t octaveShift[Tracks - Melodic], transposeShift;
static Patch patches[Tracks], previewPatches[Tracks];
static uint8_t families[Tracks];
static uint32_t seeds[Tracks];
static uint8_t remaining[Tracks];
static uint8_t stepFor[Tracks];
static uint16_t stepTicks[Tracks] = {24, 24, 24, 24, 24, 24};
static bool previewHeld;
static uint16_t sixteenthTenthsMs = 1087;

static uint8_t mixLevel[Tracks] = {4, 4, 4, 4, 4, 4};
static int8_t mixPan[Tracks];
static bool mixShuffled;
static uint8_t shuffleLevel[Tracks];
static int8_t shufflePan[Tracks];
static bool envelopeShuffled;
static uint8_t shuffleLength[Tracks];

typedef struct {
    unsigned locks;
    uint16_t level;
    int8_t pan;
    uint8_t send, drive, crush, hold;
    bool armed;
} HitLock;
static HitLock hitLocks[Tracks];

/* Echo, in place of the tank's spring: a tempo-synced delay at 12 kHz with a
 * darkening low pass in the loop. */
enum { EchoFrames = 2048 };
static int16_t echoLine[EchoFrames];
static uint16_t echoWrite, echoDelay = 1300;
static uint8_t echoAmount = 24, echoPatch;
static uint8_t trackSend[Tracks];
static int32_t echoLow, echoHeld;
static uint8_t echoFeedback = 110, echoDamp = 128, echoMultiple = 2;
static bool echoHalf;

static uint32_t incFor(int32_t pitch)
{
    if (pitch < 0) pitch = 0;
    if (pitch > 120 * 64) pitch = 120 * 64;
    const unsigned n = (unsigned)pitch >> 6, frac = (unsigned)pitch & 63;
    const uint32_t a = noteInc[n], b = noteInc[n + 1];
    return a + (((b - a) >> 6) * frac);
}

static uint32_t recipFor(uint32_t inc)
{
    const uint32_t hi = inc >> 16;
    return hi ? 0xFFFF0000u / hi : 0xFFFF0000u;
}

/* SID decay and release: the level falls one step per rate period, slower
 * below 93, 54, 26, 14 and 6 (reSID envelope.cc exponential_counter_period). */
static unsigned expDivider(int32_t level)
{
    const int l = level >> 16;
    return l > 93 ? 1 : l > 54 ? 2 : l > 26 ? 4 : l > 14 ? 8 : l > 6 ? 16 : 30;
}

static void envelopeBlock(Voice *v)
{
    const Patch *p = &v->patch;
    int32_t e = v->env;
    if (v->envState == EnvAttack) {
        e += (int32_t)adsrRate[p->ad >> 4];
        if (e >= 255 << 16) {
            e = 255 << 16;
            v->envState = EnvDecay;
        }
    } else {
        const bool release = v->envState == EnvRelease;
        const int32_t floor = release ? 0 : (int32_t)((p->sr >> 4) * 17) << 16;
        if (e > floor) {
            const uint32_t r = adsrRate[release ? (p->sr & 15) : (p->ad & 15)];
            e -= (int32_t)(r / expDivider(e));
            if (e < floor) e = floor;
        }
    }
    v->env = e;
}

static int32_t clampCut(int32_t c) { return c < 0 ? 0 : c > 2047 ? 2047 : c; }

static void filterCoefficients(Voice *v)
{
    const Patch *p = &v->patch;
    if (!p->filter) return;
    int32_t c = v->cutRun >> 8;
    if (p->cutEnv) c += (int32_t)(((int64_t)(v->env >> 16) * p->cutEnv * 16) >> 8);
    if (p->cutKey && v->note) c += ((int)v->note - 48) * p->cutKey * 8;
    c = clampCut(c);
    const uint16_t *curve = (p->filter & F6581) ? cut6581 : cut8580;
    const unsigned i = (unsigned)c >> 5, frac = (unsigned)c & 31;
    v->f = curve[i] + (((int32_t)curve[i + 1] - curve[i]) * (int32_t)frac >> 5);
    v->damp = ((p->filter & F6581) ? damp6581 : damp8580)[p->res];
}

static void voiceOff(Voice *v)
{
    v->on = 0;
    v->gateOn = 0;
}

static void setWave(Voice *v, unsigned w)
{
    if (w & WTest) {
        /* Test bit: the oscillator held at zero, the noise refilled. */
        v->phase = 0;
        v->lfsr = 0x7FFFFF;
    }
    v->wave = (uint8_t)w;
}

/* One wavetable frame. */
static void frameTick(unsigned track)
{
    Voice *v = &voices[track];
    const Patch *p = &v->patch;
    const unsigned f = v->frame;
    if (p->waveN) {
        unsigned i = f;
        if (i >= p->waveN) {
            if (p->waveLoop < p->waveN) i = p->waveLoop + (f - p->waveN) % (p->waveN - p->waveLoop);
            else i = p->waveN - 1;
        }
        setWave(v, p->wave[i]);
        const int n = p->note[i];
        if (n != Hold && (f < p->waveN || p->waveLoop < p->waveN)) {
            int midi;
            if (p->noteMode == NoteAbs) midi = n + (p->tuned ? transposeShift : 0);
            else if (p->noteMode == NoteDegrees) midi = v->note + deg2semi(v->degree + n) - deg2semi(v->degree);
            else midi = v->note + n;
            v->pitch = (midi + p->octave) * 64;
            if (p->noteMode == NoteAbs && f) v->slideAcc = 0;
        }
    }
    if (track < Melodic && v->gateOn && f >= (p->gate ? p->gate : 1u) && !v->hold) {
        v->gateOn = 0;
        v->envState = EnvRelease;
    }
    ++v->frame;
}

static void controlBlock(void)
{
    for (unsigned track = 0; track < Tracks; ++track) {
        Voice *v = &voices[track];
        const Patch *p = &v->patch;
        v->envFrom = v->envTo;
        if (!v->on) {
            v->envTo = 0;
            continue;
        }
        if (!v->frameLeft) {
            frameTick(track);
            v->frameLeft = p->tick;
        }
        --v->frameLeft;
        ++v->ms;
        if (track >= Melodic && v->gateOn && v->ms >= v->gateMs) {
            v->gateOn = 0;
            v->envState = EnvRelease;
        }
        if (v->hold && v->ms > 40) {
            /* Hold, as the tank's: the sound frozen after its attack, then
             * dying away 60 dB over about 0.4, 1 or 2.5 s, faster if the
             * note's own release is faster. It always ends: build 1's hold
             * froze the level for good and the note hung. */
            static const uint16_t holdDecay[4] = {0, 64414, 65085, 65355};
            if (v->envState == EnvRelease) envelopeBlock(v);
            v->env = (int32_t)(((int64_t)v->env * holdDecay[v->hold]) >> 16);
            if (v->env < (1 << 16)) {
                v->env = 0;
                v->gateOn = 0;
                v->envState = EnvRelease;
            }
        } else {
            envelopeBlock(v);
        }
        /* Pitch: wavetable note, slide, bend, vibrato. */
        v->slideAcc += v->slide;
        v->slide = (int32_t)(((int64_t)v->slide * p->slideMul) >> 8);
        if (v->slide > 64 << 8) v->slide = 64 << 8;
        if (v->slide < -(64 << 8)) v->slide = -(64 << 8);
        int32_t pitch = v->pitch + (v->slideAcc >> 8);
        if (v->bendLeft) {
            pitch += v->bendBy * v->bendLeft / v->bendMs;
            --v->bendLeft;
        }
        if (p->vibDepth && v->ms >= p->vibDelay * 4u) {
            const unsigned period = p->vibSpeed * 8u + 8u;
            const unsigned t = (v->ms - p->vibDelay * 4u) % period;
            const int tri = t < period / 2 ? (int)t * 4 - (int)period : (int)period * 3 - (int)t * 4;
            pitch += tri * p->vibDepth / (int)period;
        }
        const uint32_t inc = incFor(pitch);
        if (inc != v->inc) {
            v->inc = inc;
            v->recip = recipFor(inc);
        }
        if (v->wave & (WSync | WRing)) {
            v->modAcc += p->modSlide;
            const uint32_t minc = incFor(pitch + p->modSemis * 64 + p->modFine + v->modAcc);
            if (minc != v->minc) {
                v->minc = minc;
                v->mrecip = recipFor(minc);
            }
        }
        /* Pulse width sweep, bouncing between the limits. */
        if (p->pwSpeed) {
            v->pwRun += v->pwDir * p->pwSpeed;
            if (v->pwRun > p->pwHi) { v->pwRun = p->pwHi; v->pwDir = (int8_t)-v->pwDir; }
            if (v->pwRun < p->pwLo) { v->pwRun = p->pwLo; v->pwDir = (int8_t)-v->pwDir; }
        }
        v->pwPhase = (uint16_t)(v->pwRun < 1 ? 1 : v->pwRun > 4095 ? 4095 : v->pwRun);
        /* Filter table. */
        if (p->filter) {
            v->cutRun += (((int32_t)p->cutEnd << 8) - v->cutRun) * p->cutRate >> 8;
            filterCoefficients(v);
        }
        v->envTo = v->env;
        if (v->envState == EnvRelease && v->env == 0) voiceOff(v);
    }
}

static void startVoice(unsigned track, const Patch *p)
{
    Voice *v = &voices[track];
    const bool melodic = track >= Melodic;
    v->patch = *p;
    v->on = 1;
    v->silent = 0;
    v->gateOn = 1;
    v->envState = EnvAttack;
    /* Drums: a hard restart, the level from zero over a block. Melodic
     * voices attack from where the last note left off, as the SID does. */
    if (!melodic) v->env = 0;
    v->frame = 0;
    v->frameLeft = 0;
    v->ms = 0;
    v->slide = p->slide * 256;
    v->slideAcc = 0;
    v->modAcc = 0;
    v->cutRun = (int32_t)p->cut << 8;
    v->pwRun = p->pw;
    v->pwDir = p->pwSpeed < 0 ? -1 : 1;
    v->mode = p->filter & 7;
    v->sat = (p->filter & F6581) ? (uint8_t)(p->drive + 1) : 0;   /* every 6581 grows a little */
    if (!melodic) {
        v->phase = 0;
        v->mphase = 0;
    }
    if (melodic) {
        const unsigned step = stepFor[track] % 12;
        v->degree = motif[track - Melodic][step];
        v->note = (uint8_t)(rootMidi(track) + deg2semi(v->degree) + transposeShift + 12 * octaveShift[track - Melodic]);
        const unsigned stepTenths = sixteenthTenthsMs * stepTicks[track] / 24u;
        unsigned ms = (p->gateQ * stepTenths + 20) / 40;
        v->gateMs = (uint16_t)(ms < 8 ? 8 : ms > 4000 ? 4000 : ms);
        melodicPlayed = true;
        v->bendLeft = 0;
        if (p->bend) {
            v->bendBy = p->bend;
            v->bendMs = p->bendMs ? p->bendMs : 1;
            v->bendLeft = v->bendMs;
        } else if (p->glide && v->lastNote && v->lastNote != v->note) {
            v->bendBy = (int16_t)(((int)v->lastNote - (int)v->note) * 64);
            v->bendMs = p->glide;
            v->bendLeft = v->bendMs;
        }
        v->lastNote = v->note;
    } else {
        v->note = 0;
    }
    v->pitch = (v->note + p->octave) * 64;
    frameTick(track);
    v->frameLeft = p->tick;
    v->inc = incFor(v->pitch);
    v->recip = recipFor(v->inc);
    v->minc = incFor(v->pitch + p->modSemis * 64 + p->modFine);
    v->mrecip = recipFor(v->minc);
    v->pwPhase = (uint16_t)p->pw;
    filterCoefficients(v);
}

/* ---------------------------------------------------------------- the oscillator */

/* The waveform at 12-bit phase a, as the SID combines them: an AND of the
 * selected outputs. Centred: -2048 to 2047. */
HOT int32_t waveAt(unsigned w, uint32_t a, unsigned msb, unsigned pw, unsigned noise)
{
    if (!(w & 0xF0)) return 0;   /* no waveform: the DAC at its middle */
    unsigned out = 0xFFF;
    if (w & WTri) out &= ((a << 1) ^ (msb ? 0xFFFu : 0u)) & 0xFFFu;
    if (w & WSaw) out &= a;
    if (w & WPulse) out &= a >= pw ? 0xFFFu : 0u;
    if (w & WNoise) out &= noise;
    return (int32_t)out - 2048;
}

/* Time since an event, Q16 of a sample: x / inc. */
HOT uint32_t since(uint32_t x, uint32_t recip)
{
    uint32_t d = ((x >> 16) * recip) >> 16;
    return d > 0xFFFF ? 0xFFFF : d;
}

HOT uint32_t noise12(uint32_t r)
{
    return ((r >> 9) & 0x800) | ((r >> 8) & 0x400) | ((r >> 5) & 0x200) | ((r >> 3) & 0x100) |
           ((r >> 2) & 0x080) | ((r << 1) & 0x040) | ((r << 3) & 0x020) | ((r << 4) & 0x010);
}

RAM_CODE static void renderVoice(Voice *v, int32_t *out, unsigned count)
{
    if (!v->on && !v->envFrom) {
        /* Silent once the filter, the DC blocker and the delayed sample have
         * settled; until then they run on, so nothing steps. */
        if (v->silent || (iabs(v->lp) < 8 && iabs(v->bp) < 8 && iabs(v->dc) < (8 << 8))) {
            v->silent = 1;
            v->lp = v->bp = v->dc = 0;
            memset(out, 0, count * sizeof(*out));
            return;
        }
    }
    uint32_t ph = v->phase, mph = v->mphase;
    const uint32_t inc = v->inc, minc = v->minc, recip = v->recip, mrecip = v->mrecip;
    const unsigned w = v->wave, pw = v->pwPhase;
    const uint32_t pwAt = (uint32_t)pw << 20;
    const bool modulated = (w & (WSync | WRing)) != 0;
    const bool test = (w & WTest) != 0;
    uint32_t lfsr = v->lfsr;
    unsigned noise = v->noise;
    int32_t prev = v->prevW;
    int32_t env = v->envFrom;
    const int32_t envStep = count == OutputBlock ? (int32_t)(((int64_t)(v->envTo - v->envFrom) * 2731) >> 16)
                                                 : (v->envTo - v->envFrom) / (int32_t)count;
    int32_t lp = v->lp, bp = v->bp, dc = v->dc;
    const int32_t f = v->f, damp = v->damp;
    const unsigned mode = v->mode, sat = v->sat;
    for (unsigned i = 0; i < count; ++i) {
        int32_t corrPrev = 0, corrNow = 0;
        const uint32_t before = ph;
        if (!test) ph += inc;
        unsigned msb = ph >> 31;
        bool reset = false;
        if (modulated) {
            const uint32_t mbefore = mph;
            mph += minc;
            if ((w & WSync) && mph < mbefore) {
                /* Hard sync: the voice restarts where the modulator wrapped. */
                const uint32_t d = since(mph, mrecip);
                const uint32_t back = (inc >> 16) * d;
                const uint32_t at = ph - back;
                const int32_t h = waveAt(w, 0, 0, pw, noise) - waveAt(w, at >> 20, at >> 31, pw, noise);
                const uint32_t e = 0x10000u - d;
                corrPrev += (h * (int32_t)((d * d) >> 17)) >> 16;
                corrNow -= (h * (int32_t)((e * e) >> 17)) >> 16;
                ph = back;
                msb = 0;
                reset = true;
            }
            if (w & WRing) {
                /* Ring: the triangle's top bit flips with the modulator's. */
                const unsigned m = mph >> 31, mb = mbefore >> 31;
                if (m != mb) {
                    const uint32_t d = since(m ? mph - 0x80000000u : mph, mrecip);
                    const uint32_t a = ph >> 20;
                    const int32_t h = waveAt(w, a, msb ^ m, pw, noise) - waveAt(w, a, msb ^ mb, pw, noise);
                    const uint32_t e = 0x10000u - d;
                    corrPrev += (h * (int32_t)((d * d) >> 17)) >> 16;
                    corrNow -= (h * (int32_t)((e * e) >> 17)) >> 16;
                }
                msb ^= m;
            }
        }
        if (w & WNoise) {
            /* The LFSR shifts when phase bit 28 (the SID's bit 19) rises. */
            unsigned c = ((ph >> 28) - (before >> 28)) & 15u;
            if (reset) c = 1;
            if (c) {
                do lfsr = ((lfsr << 1) | (((lfsr >> 22) ^ (lfsr >> 17)) & 1u)) & 0x7FFFFFu;
                while (--c);
                noise = noise12(lfsr);
            }
        }
        if (!reset && ph < before && (w & (WSaw | WPulse))) {
            /* The wrap: saw falls, pulse falls. */
            const uint32_t d = since(ph, recip);
            const int32_t h = waveAt(w, 0, msb, pw, noise) - waveAt(w, 0xFFF, msb, pw, noise);
            const uint32_t e = 0x10000u - d;
            corrPrev += (h * (int32_t)((d * d) >> 17)) >> 16;
            corrNow -= (h * (int32_t)((e * e) >> 17)) >> 16;
        }
        if ((w & WPulse) && !reset) {
            const bool crossed = ph >= before ? (before < pwAt && ph >= pwAt) : (before < pwAt || ph >= pwAt);
            if (crossed) {
                const uint32_t d = since(ph - pwAt, recip);
                const int32_t h = waveAt(w, pw, msb, pw, noise) - waveAt(w, pw - 1, msb, pw, noise);
                const uint32_t e = 0x10000u - d;
                corrPrev += (h * (int32_t)((d * d) >> 17)) >> 16;
                corrNow -= (h * (int32_t)((e * e) >> 17)) >> 16;
            }
        }
        const int32_t now = waveAt(w, ph >> 20, msb, pw, noise) + corrNow;
        prev += corrPrev;
        /* The envelope multiplies before the filter, as on the chip. */
        int32_t x = (prev * (env >> 8)) >> 14;   /* +-8192 at full level */
        prev = now;
        env += envStep;
        if (mode) {
            if (sat) {
                /* The 6581's grit: the input driven into a soft knee. */
                x = x * (1 + (int32_t)sat) >> 1;
                if (x > 9000) x = 9000 + ((x - 9000) >> 2);
                else if (x < -9000) x = -9000 + ((x + 9000) >> 2);
            }
            /* Chamberlin state-variable filter, twice per sample. On the
             * 6581 the signal moves the cutoff (sidlite's VCR growl). */
            int32_t fe = f;
            if (sat) {
                fe += ((f >> 4) * x * (int32_t)sat) >> 13;
                if (fe < (f >> 1)) fe = f >> 1;
                if (fe > 30802) fe = 30802;
            }
            int32_t hp;
            lp += (fe * bp) >> 15;
            hp = x - lp - ((damp * bp) >> 15);
            bp += (fe * hp) >> 15;
            lp += (fe * bp) >> 15;
            hp = x - lp - ((damp * bp) >> 15);
            bp += (fe * hp) >> 15;
            if (bp > 32767) bp = 32767;
            if (bp < -32767) bp = -32767;
            if (lp > 32767) lp = 32767;
            if (lp < -32767) lp = -32767;
            int32_t y = 0;
            if (mode & FLow) y += lp;
            if (mode & FBand) y += bp;
            if (mode & FHigh) y += hp;
            x = y;
        }
        /* A 7 Hz DC blocker, Q8 so that no remainder sticks. */
        dc += ((x << 8) - dc) >> 9;
        out[i] = x - (dc >> 8);
    }
    v->phase = ph;
    v->mphase = mph;
    v->lfsr = lfsr;
    v->noise = (uint16_t)noise;
    v->prevW = prev;
    v->lp = lp;
    v->bp = bp;
    v->dc = dc;
}

/* ---------------------------------------------------------------- the mix */

static int16_t panGain(int position, bool right)
{
    static const int16_t side[9] = {256, 256, 256, 256, 256, 200, 140, 72, 0};
    const int i = right ? 4 - position : 4 + position;
    return side[i < 0 ? 0 : i > 8 ? 8 : i];
}

static void applyMix(unsigned track)
{
    Voice *v = &voices[track];
    const unsigned level = mixShuffled ? shuffleLevel[track] : mixLevel[track] * 64u;
    int pan = mixShuffled ? shufflePan[track] : mixPan[track] * 2;
    unsigned hitLevel = 256;
    unsigned send = trackSend[track];
    const HitLock *h = &hitLocks[track];
    if (h->armed && (h->locks & HitLevel)) hitLevel = h->level;
    if (h->armed && (h->locks & HitPan)) pan = h->pan;
    if (h->armed && (h->locks & HitSend)) send = h->send;
    v->level = (int16_t)((level * hitLevel >> 8) * v->patch.gain >> 6);
    v->tone = (int16_t)(v->patch.gain << 2);
    v->mix = (int16_t)(level * hitLevel >> 8);
    v->panLeft = panGain(pan, false);
    v->panRight = panGain(pan, true);
    v->send = (uint16_t)(send * 2);
}

enum { MasterQ8 = 300, Ceiling = 29000 };
static int32_t limitGain = 65536;
static int32_t aheadLeft[OutputBlock], aheadRight[OutputBlock], aheadPeak;
static int16_t aheadStems[OutputBlock][Tracks];
static inline int32_t clip16(int32_t x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }

static inline int32_t shaped(int32_t x)
{
    enum { Knee = 20000 };
    if (x > Knee) x = Knee + ((x - Knee) >> 1);
    else if (x < -Knee) x = -Knee + ((x + Knee) >> 1);
    return x;
}

static inline int32_t softClip(int32_t x)
{
    enum { Knee = 22000 };
    if (x > Knee) x = Knee + ((x - Knee) >> 2);
    else if (x < -Knee) x = -Knee + ((x + Knee) >> 2);
    return clip16(x);
}

/* The tank's per-hit drive and crush (Strike.c hitStage), on each track's
 * signal after its voice and before its level, as the tank applies them:
 * drive x2, x4 or x8 into a soft knee with the rise undone, and crush
 * dropping 8, 10 or 12 bits while holding each sample for 1, 2 or 3 more. */
static const uint16_t softKnee[65] = {
    0, 228, 410, 559, 683, 788, 878, 956, 1024, 1084, 1138, 1186, 1229,
    1268, 1303, 1336, 1365, 1393, 1418, 1441, 1463, 1483, 1502, 1519, 1536, 1552,
    1566, 1580, 1593, 1605, 1617, 1628, 1638, 1648, 1658, 1667, 1676, 1684, 1692,
    1699, 1707, 1714, 1720, 1727, 1733, 1739, 1745, 1750, 1755, 1761, 1766, 1770,
    1775, 1779, 1784, 1788, 1792, 1796, 1800, 1803, 1807, 1811, 1814, 1817, 1820,
};

HOT int32_t driveKnee(int32_t sample, int32_t limit)
{
    /* limit + extra * limit / (limit + 2 extra), from the table. */
    const int32_t magnitude = iabs(sample);
    if (magnitude <= limit) return sample;
    const uint32_t extra = (uint32_t)(magnitude - limit);
    const uint32_t reciprocal = (1u << 20) / (uint32_t)limit;
    uint32_t u = (extra * reciprocal) >> 12;
    if (u > (64u << 4) - 1) u = (64u << 4) - 1;
    const unsigned index = u >> 4, fraction = u & 15u;
    const int32_t knee = softKnee[index] + (((softKnee[index + 1] - softKnee[index]) * (int32_t)fraction) >> 4);
    const int32_t value = limit + ((limit * knee) >> 12);
    return sample < 0 ? -value : value;
}

HOT int32_t hitStage(unsigned drive, unsigned crush, int32_t *held, uint8_t *left, int32_t sample)
{
    static const int16_t gains[] = {16, 32, 64, 128};      /* Q4: x1, x2, x4, x8 */
    static const int16_t makeups[] = {256, 142, 90, 70};    /* the tank's: each tier's rise undone */
    static const uint8_t holds[] = {1, 2, 3, 5};
    static const uint8_t drops[] = {0, 8, 10, 12};          /* bits dropped */
    if (drive) sample = (driveKnee((sample * gains[drive]) >> 4, 16000) * makeups[drive]) >> 8;
    if (crush) {
        if (!*left) {
            *held = (sample >> drops[crush]) << drops[crush];
            *left = holds[crush];
        }
        --*left;
        sample = crush == 3 ? (*held * 212) >> 8 : *held;
    }
    return sample;
}

RAM_CODE void pocket_drums_render_tracks(int16_t *output, int16_t *tracks, unsigned count)
{
    while (count) {
        const unsigned block = count < OutputBlock ? count : OutputBlock;
        controlBlock();
        int32_t left[OutputBlock] = {0}, right[OutputBlock] = {0}, send[OutputBlock] = {0};
        int16_t stems[OutputBlock][Tracks];
        for (unsigned track = 0; track < Tracks; ++track) {
            Voice *v = &voices[track];
            int32_t buffer[OutputBlock];
            renderVoice(v, buffer, block);
            const int32_t level = v->level;
            if (v->drive || v->crush) {
                const int32_t tone = v->tone, mix = v->mix;
                for (unsigned i = 0; i < block; ++i) {
                    const int32_t staged = hitStage(v->drive, v->crush, &v->crushHeld, &v->crushLeft, (buffer[i] * tone) >> 8);
                    buffer[i] = (staged * mix) >> 8;
                }
            } else {
                for (unsigned i = 0; i < block; ++i) buffer[i] = (buffer[i] * level) >> 8;
            }
            for (unsigned i = 0; i < block; ++i) {
                const int32_t sample = buffer[i];
                left[i] += (sample * v->panLeft) >> 8;
                right[i] += (sample * v->panRight) >> 8;
                send[i] += (sample * v->send) >> 8;
                stems[i][track] = (int16_t)softClip((sample * 3) >> 1);
            }
        }
        const int32_t amount = echoAmount * 2;
        int32_t peak = 0;
        for (unsigned i = 0; i < block; ++i) {
            if (!echoHalf) {
                const unsigned read = (echoWrite + EchoFrames - echoDelay) & (EchoFrames - 1);
                const int32_t delayed = echoLine[read];
                echoLow += ((delayed - echoLow) * echoDamp) >> 8;
                const int32_t in = ((send[i] + send[i + 1 < block ? i + 1 : i]) >> 2) + ((echoLow * echoFeedback) >> 8);
                echoLine[echoWrite] = (int16_t)softClip(in);
                echoWrite = (uint16_t)((echoWrite + 1) & (EchoFrames - 1));
                echoHeld = echoLow;
            }
            echoHalf = !echoHalf;
            const int32_t wet = (echoHeld * amount) >> 8;
            left[i] = shaped(((left[i] * MasterQ8) >> 8) + wet);
            right[i] = shaped(((right[i] * MasterQ8) >> 8) + wet);
            const int32_t m = left[i] < 0 ? -left[i] : left[i], n = right[i] < 0 ? -right[i] : right[i];
            if (m > peak) peak = m;
            if (n > peak) peak = n;
        }
        int32_t worst = peak > aheadPeak ? peak : aheadPeak;
        const int32_t needed = worst > Ceiling ? (int32_t)(((int64_t)Ceiling << 16) / worst) : 65536;
        const int32_t from = limitGain;
        int32_t to = from + ((65536 - from) >> 6);
        if (needed < to) to = needed;
        for (unsigned i = 0; i < block; ++i) {
            const int32_t g = block == OutputBlock ? from + (int32_t)(((int64_t)(to - from) * (int32_t)(i + 1) * 2731) >> 16)
                                                   : from + (int32_t)(((int64_t)(to - from) * (int32_t)(i + 1)) / (int32_t)block);
            output[2 * i] = (int16_t)clip16((int32_t)(((int64_t)aheadLeft[i] * g) >> 16));
            output[2 * i + 1] = (int16_t)clip16((int32_t)(((int64_t)aheadRight[i] * g) >> 16));
            aheadLeft[i] = left[i];
            aheadRight[i] = right[i];
            if (tracks)
                for (unsigned t = 0; t < Tracks; ++t) {
                    const int16_t later = stems[i][t];
                    tracks[i * Tracks + t] = aheadStems[i][t];
                    aheadStems[i][t] = later;
                }
        }
        limitGain = to;
        aheadPeak = peak;
        output += 2 * block;
        if (tracks) tracks += Tracks * block;
        count -= block;
    }
}

void pocket_drums_render(int16_t *output, unsigned count) { pocket_drums_render_tracks(output, NULL, count); }

/* ---------------------------------------------------------------- the API */

static const Patch *patchFor(unsigned track) { return previewHeld ? &previewPatches[track] : &patches[track]; }

static void setSound(unsigned track, unsigned family, uint32_t seed)
{
    families[track] = (uint8_t)family;
    seeds[track] = seed;
    drawPatch(&patches[track], track, trackFamilies[track][family], seed);
}

void pocket_drums_init(void)
{
    memset(voices, 0, sizeof(voices));
    for (unsigned track = 0; track < Tracks; ++track) {
        voices[track].lfsr = 0x7FFFF8u ^ (track * 0x1F35u);
        voiceOff(&voices[track]);
        voices[track].silent = 1;
        remaining[track] = (uint8_t)(((1u << familyCounts[track]) - 1u) & ~1u);
        mixLevel[track] = 4;
        trackSend[track] = 0;
    }
    /* Kick and bass centre, snare and lead a little right, hat and perc left. */
    static const int8_t pans[Tracks] = {0, 1, -1, -1, 0, 1};
    memcpy(mixPan, pans, sizeof(mixPan));
    drawScaleFrom(0x51D6581u);
    for (unsigned track = 0; track < Tracks; ++track) setSound(track, 0, 0x6581c64u + track * 0x12f57u);
    trackSend[Lead] = 32;
    trackSend[Perc] = 32;
    echoAmount = 24;
    for (unsigned track = 0; track < Tracks; ++track) applyMix(track);
}

void pocket_drums_randomize(unsigned track, uint32_t seed)
{
    if (track >= Tracks) return;
    if (!seed) seed = 1;
    uint32_t s = seed;
    const unsigned all = (1u << familyCounts[track]) - 1u, previous = 1u << families[track];
    unsigned available = remaining[track] & ~previous;
    if (!available) {
        remaining[track] = (uint8_t)all;
        available = all & ~previous;
    }
    unsigned draw = rnd(&s) % (unsigned)__builtin_popcount(available);
    for (; draw; --draw) available &= available - 1;
    const unsigned family = (unsigned)__builtin_ctz(available);
    remaining[track] &= (uint8_t)~(1u << family);
    setSound(track, family, rnd(&s));
}

void pocket_drums_set_step(unsigned track, unsigned step, unsigned divisionTicks)
{
    if (track >= Tracks) return;
    stepFor[track] = (uint8_t)step;
    stepTicks[track] = (uint16_t)(divisionTicks ? divisionTicks : 24);
}

static unsigned scaled(unsigned x, unsigned scaleQ4, unsigned top)
{
    x = (x * scaleQ4 + 8) >> 4;
    return x < 1 ? 1 : x > top ? top : x;
}

/* A rate nibble moved by a length scale: each step of the SID's rate table is
 * about 1.5x longer. */
static unsigned rateScaled(unsigned rate, unsigned scaleQ4)
{
    int r = (int)rate;
    if (scaleQ4 >= 28) r += 2;
    else if (scaleQ4 >= 20) r += 1;
    else if (scaleQ4 <= 6) r -= 2;
    else if (scaleQ4 <= 12) r -= 1;
    return (unsigned)(r < 0 ? 0 : r > 15 ? 15 : r);
}

void pocket_drums_trigger(uint8_t tracks)
{
    tracks &= (1u << Tracks) - 1;
    for (unsigned rest = tracks; rest; rest &= rest - 1) {
        const unsigned track = (unsigned)__builtin_ctz(rest);
        HitLock *h = &hitLocks[track];
        if (!h->armed) memset(h, 0, sizeof(*h));
        Patch p = *patchFor(track);
        if (envelopeShuffled) {
            /* Temporary lengths: decay, release and note length together. */
            const unsigned scale = shuffleLength[track];
            p.ad = (uint8_t)((p.ad & 0xF0) | rateScaled(p.ad & 15, scale));
            p.sr = (uint8_t)((p.sr & 0xF0) | rateScaled(p.sr & 15, scale));
            p.gateQ = (uint8_t)scaled(p.gateQ, scale, 255);
            if (p.gate) p.gate = (uint8_t)scaled(p.gate, scale, 30);
        }
        Voice *v = &voices[track];
        v->drive = h->armed ? h->drive : 0;
        v->crush = h->armed ? h->crush : 0;
        v->hold = h->armed ? h->hold : 0;
        startVoice(track, &p);
        if (v->hold && track >= Melodic) v->gateMs = (uint16_t)(v->gateMs << v->hold);
        applyMix(track);
        h->armed = false;
    }
}

/* Transport stop (SID: every voice, drums too): every gate closes and every hold lets go, and no release
 * runs longer than rate 8 (300 ms), so nothing rings on after Play. */
void pocket_drums_release_notes(void)
{
    for (unsigned track = 0; track < Tracks; ++track) {
        Voice *v = &voices[track];
        hitLocks[track].armed = false;
        if (!v->on) continue;
        v->hold = 0;
        v->gateOn = 0;
        v->envState = EnvRelease;
        if ((v->patch.sr & 15) > 8) v->patch.sr = (uint8_t)((v->patch.sr & 0xF0) | 8);
    }
}

void pocket_drums_set_octave(unsigned track, int octaves)
{
    if (track < Melodic || track >= Tracks) return;
    octaveShift[track - Melodic] = (int8_t)(octaves < -2 ? -2 : octaves > 2 ? 2 : octaves);
}

int pocket_drums_octave(unsigned track)
{
    return track >= Melodic && track < Tracks ? octaveShift[track - Melodic] : 0;
}

void pocket_drums_set_transpose(int semitones)
{
    transposeShift = (int8_t)(semitones < -2 ? -2 : semitones > 2 ? 2 : semitones);
}

int pocket_drums_transpose(void)
{
    return transposeShift;
}

void pocket_drums_audition(unsigned track)
{
    if (track >= Tracks) return;
    pocket_drums_trigger((uint8_t)(1u << track));
}

void pocket_drums_set_hit(unsigned track, unsigned locks, unsigned levelQ8, int pan, unsigned sendAmount,
    unsigned drive, unsigned crush, unsigned hold)
{
    if (track >= Tracks) return;
    hitLocks[track] = (HitLock){
        .locks = locks, .level = (uint16_t)levelQ8, .pan = (int8_t)pan, .send = (uint8_t)sendAmount,
        .drive = (uint8_t)(drive > 3 ? 3 : drive), .crush = (uint8_t)(crush > 3 ? 3 : crush),
        .hold = (uint8_t)(hold > 3 ? 3 : hold), .armed = true};
}

static void echoTime(void)
{
    unsigned multiple = echoMultiple;
    unsigned d;
    for (;;) {
        d = sixteenthTenthsMs * 6u * multiple / 5u;
        if (d < EchoFrames - 1 || multiple <= 1) break;
        --multiple;
    }
    if (d > EchoFrames - 1) d = EchoFrames - 1;
    echoDelay = (uint16_t)d;
}

void pocket_drums_set_spring_amount(uint8_t amount) { echoAmount = amount > 127 ? 127 : amount; }

void pocket_drums_randomize_spring_settings(uint32_t seed)
{
    uint32_t s = seed | 1u;
    echoPatch = (uint8_t)(rnd(&s) % 6);
    /* Dotted and triplet times among them: 3 and 6 sixteenths. */
    static const uint8_t multiples[6] = {3, 2, 6, 3, 4, 1};
    static const uint8_t feedbacks[6] = {120, 100, 90, 150, 110, 140};
    echoMultiple = multiples[echoPatch];
    echoFeedback = (uint8_t)(feedbacks[echoPatch] + rnd(&s) % 24);
    echoDamp = (uint8_t)(40 + rnd(&s) % 150);   /* darker than the ZX's */
    echoTime();
}

uint8_t pocket_drums_randomize_spring(uint32_t seed)
{
    uint32_t s = seed | 1u;
    pocket_drums_randomize_spring_settings(rnd(&s));
    echoAmount = (uint8_t)(rnd(&s) % 80);
    return echoAmount;
}

void pocket_drums_set_track_spring_amount(unsigned track, uint8_t amount)
{
    if (track >= Tracks) return;
    trackSend[track] = amount > 127 ? 127 : amount;
    applyMix(track);
}

uint8_t pocket_drums_randomize_track_spring(unsigned track, uint32_t seed)
{
    if (track >= Tracks) return 0;
    uint32_t s = seed | 1u;
    static const uint8_t sends[6] = {0, 0, 32, 64, 96, 127};
    pocket_drums_set_track_spring_amount(track, sends[rnd(&s) % 6]);
    return trackSend[track];
}

void pocket_drums_set_tone_preview(bool held, uint32_t seed)
{
    if (held && !previewHeld) {
        uint32_t s = seed | 1u;
        for (unsigned track = 0; track < Tracks; ++track)
            drawPatch(&previewPatches[track], track, trackFamilies[track][rnd(&s) % familyCounts[track]], rnd(&s));
    }
    previewHeld = held;
}

void pocket_drums_set_mix_shuffle(bool held, uint32_t seed)
{
    mixShuffled = held;
    if (held) {
        uint32_t s = seed | 1u;
        for (unsigned track = 0; track < Tracks; ++track) {
            shuffleLevel[track] = (uint8_t)(128 + rnd(&s) % 128);
            shufflePan[track] = (int8_t)((int)(rnd(&s) % 9) - 4);
        }
    }
    for (unsigned track = 0; track < Tracks; ++track) applyMix(track);
}

void pocket_drums_set_envelope_shuffle(bool held, uint32_t seed)
{
    envelopeShuffled = held;
    if (held) {
        uint32_t s = seed | 1u;
        static const uint8_t scales16[6] = {6, 8, 12, 20, 28, 36};
        for (unsigned track = 0; track < Tracks; ++track) shuffleLength[track] = scales16[rnd(&s) % 6];
    }
}

void pocket_drums_set_tempo(unsigned tenthsBpm)
{
    if (tenthsBpm < 200) tenthsBpm = 200;
    if (tenthsBpm > 3000) tenthsBpm = 3000;
    sixteenthTenthsMs = (uint16_t)(1500000u / tenthsBpm);
    echoTime();
}

void pocket_drums_set_track_level(unsigned track, unsigned quarters)
{
    if (track >= Tracks || quarters < 1 || quarters > 4) return;
    mixLevel[track] = (uint8_t)quarters;
    applyMix(track);
}

void pocket_drums_set_track_pan(unsigned track, int position)
{
    if (track >= Tracks || position < -2 || position > 2) return;
    mixPan[track] = (int8_t)position;
    applyMix(track);
}

unsigned pocket_drums_track_level(unsigned track) { return track < Tracks ? mixLevel[track] : 4; }
int pocket_drums_track_pan(unsigned track) { return track < Tracks ? mixPan[track] : 0; }

unsigned pocket_drums_track_pan_cc(unsigned track)
{
    if (track >= Tracks) return 64;
    const int pan = mixShuffled ? shufflePan[track] : mixPan[track] * 2;
    const int cc = 64 + pan * 16;
    return (unsigned)(cc > 127 ? 127 : cc < 0 ? 0 : cc);
}

void pocket_drums_set_bluetooth_audio(bool enabled) { (void)enabled; }
int pocket_drums_prepare(void) { return 0; }
int pocket_drums_prepare_slice(void) { return 0; }

/* ---------------------------------------------------------------- saved kits */

/* The SID's own kit record. It is never a tank or ZX record and is kept only
 * in the SID flavour's own store. */
typedef struct {
    uint8_t magic, version, scale, root;
    uint8_t family[Tracks], level[Tracks];
    int8_t pan[Tracks];
    uint8_t send[Tracks];
    uint32_t seed[Tracks];
    int8_t motif[2][12];
    uint8_t echoAmount, echoPatch, echoFeedback, echoDamp;
    uint8_t echoMultiple, reserved[3];
} SavedKit;
_Static_assert(sizeof(SavedKit) <= POCKET_DRUMS_KIT_BYTES, "kit outgrew its record");
enum { KitMagic = 0x53, KitVersion = 1 };

unsigned pocket_drums_save_kit(uint8_t *out)
{
    SavedKit s;
    memset(&s, 0, sizeof(s));
    s.magic = KitMagic;
    s.version = KitVersion;
    s.scale = scaleIndex;
    s.root = scaleRoot;
    for (unsigned track = 0; track < Tracks; ++track) {
        s.family[track] = families[track];
        s.level[track] = mixLevel[track];
        s.pan[track] = mixPan[track];
        s.send[track] = trackSend[track];
        s.seed[track] = seeds[track];
    }
    memcpy(s.motif, motif, sizeof(motif));
    s.echoAmount = echoAmount;
    s.echoPatch = echoPatch;
    s.echoFeedback = echoFeedback;
    s.echoDamp = echoDamp;
    s.echoMultiple = echoMultiple;
    memcpy(out, &s, sizeof(s));
    return sizeof(s);
}

bool pocket_drums_load_kit(const uint8_t *data, unsigned length)
{
    SavedKit s;
    if (length < sizeof(s)) return false;
    memcpy(&s, data, sizeof(s));
    if (s.magic != KitMagic || s.version != KitVersion || s.scale >= ScaleCount || s.root >= 12) return false;
    for (unsigned track = 0; track < Tracks; ++track)
        if (s.family[track] >= familyCounts[track]) return false;
    scaleIndex = s.scale == RetiredScale ? 0 : s.scale;
    scaleRoot = s.root;
    loadScale(scaleIndex);   /* build 1 kept the boot scale's notes here */
    memcpy(motif, s.motif, sizeof(motif));
    melodicPlayed = true;
    for (unsigned track = 0; track < Tracks; ++track) {
        setSound(track, s.family[track], s.seed[track]);
        mixLevel[track] = s.level[track] >= 1 && s.level[track] <= 4 ? s.level[track] : 4;
        mixPan[track] = s.pan[track] >= -2 && s.pan[track] <= 2 ? s.pan[track] : 0;
        trackSend[track] = s.send[track] > 127 ? 127 : s.send[track];
        applyMix(track);
    }
    echoAmount = s.echoAmount > 127 ? 127 : s.echoAmount;
    echoPatch = s.echoPatch;
    echoFeedback = s.echoFeedback;
    echoDamp = s.echoDamp;
    echoMultiple = s.echoMultiple >= 1 && s.echoMultiple <= 6 ? s.echoMultiple : 3;
    echoTime();
    return true;
}

/* The ZX keeps a separate sound record beside the tank's kit; the SID's kit
 * record is its own, so there is nothing beside it. */
unsigned pocket_drums_save_sound(uint8_t *out) { (void)out; return 0; }
bool pocket_drums_load_sound(const uint8_t *data, unsigned length) { (void)data; (void)length; return false; }
