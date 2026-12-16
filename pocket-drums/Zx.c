/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * The ZX flavour's sound engine: six AY-3-8912-style voices, one per track,
 * each with its own tone, 17-bit noise and envelope generators, the AY mixer
 * rule and the AY's logarithmic DAC, plus a 48K beeper mode (1-bit pulses
 * with a duty and a loop-rate pitch grid). Instruments run at the tracker
 * frame rate (50 Hz, or 100/200 Hz for some drums), as ProTracker and Vortex
 * Tracker instruments do. Every level change goes out as a band-limited step
 * (a windowed-sinc impulse into a per-voice buffer, integrated with a leak),
 * so the AY's squares alias no more than a 16-tap kernel allows.
 *
 * Tracks 1-4 are percussion, 5 and 6 melodic. A scale and root are drawn at
 * boot; each melodic track holds a 12-note motif in that scale, one note per
 * step. Only the steps that play change, so the motif is drawn to work with
 * any subset of its steps.
 *
 * The behaviour follows ayumi (MIT, Peter Sovietov) and MAME's ay8910 notes
 * (BSD-3, Couriersud); the DAC table is ayumi's. See research/zx-spectrum.
 */
#include "Drums.h"

/* The render path runs from RAM on the Pocket, as the tank's spring does, and
 * its two hot tables live there too. */
#if defined(__APPLE__) || defined(__linux__)
#define RAM_CODE
#define ZX_RAM_TABLE const
#else
#define RAM_CODE __attribute__((section(".volatile_ram_code"), noinline))
#define ZX_RAM_TABLE __attribute__((section(".data")))
#endif
#include "ZxTables.generated.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

enum { Tracks = 6, Melodic = 4, OutputBlock = 24, Ring = 32, Big = 0x40000000 };
enum { Kick, Snare, Hat, Perc, Bass, Lead };
enum { MixTone = 1, MixNoise = 2, MixEnv = 4 };

/* Q16 sample units per AY count: tone half-period = TP * 8 / clock. */
#define TONE_UNITS_Q4 ((uint32_t)((8ull * ZxRate * 65536 * 16 + ZxClock / 2) / ZxClock))
/* Noise shift and envelope step: 16 clocks per count. */
#define STEP_UNITS ((uint32_t)((16ull * ZxRate * 65536 + ZxClock / 2) / ZxClock))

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
static bool chance(uint32_t *s, unsigned percent) { return rnd(s) % 100 < percent; }

/* ---------------------------------------------------------------- scale and motifs */

typedef struct {
    uint8_t n, weight, dark;   /* dark: the scale a sound saved in this one plays in */
    uint8_t pc[8];
} Scale;
/* Only dark scales: no major, Lydian, Mixolydian, Dorian or major pentatonic
 * is ever drawn. Saved sounds name their scale by its place in this table,
 * so ZX build 1's bright scales keep their places, and a sound saved in one
 * plays in the dark scale beside it (its motif is in degrees, so it keeps
 * its shape). */
static const Scale scales[] = {
    {5, 6, 0, {0, 3, 5, 7, 10}},              /* minor pentatonic */
    {7, 14, 1, {0, 2, 3, 5, 7, 8, 10}},       /* aeolian (natural minor) */
    {7, 0, 1, {0, 2, 3, 5, 7, 9, 10}},        /* dorian: plays as aeolian */
    {7, 16, 3, {0, 1, 3, 5, 7, 8, 10}},       /* phrygian */
    {5, 0, 0, {0, 2, 4, 7, 9}},               /* major pentatonic: as minor pentatonic */
    {7, 0, 1, {0, 2, 4, 5, 7, 9, 11}},        /* ionian: as aeolian */
    {7, 0, 3, {0, 2, 4, 5, 7, 9, 10}},        /* mixolydian: as phrygian */
    {5, 9, 7, {0, 1, 5, 7, 8}},               /* In scale */
    {7, 0, 1, {0, 2, 4, 6, 7, 9, 11}},        /* lydian: as aeolian */
    {7, 14, 9, {0, 2, 3, 5, 7, 8, 11}},       /* harmonic minor */
    {7, 10, 10, {0, 1, 4, 5, 7, 8, 10}},      /* Phrygian dominant */
    {7, 8, 11, {0, 1, 3, 5, 6, 8, 10}},       /* Locrian */
    {8, 7, 12, {0, 1, 3, 4, 6, 7, 9, 10}},    /* diminished, half-whole */
    {7, 6, 13, {0, 2, 3, 6, 7, 8, 11}},       /* Hungarian minor */
};
enum { ScaleCount = sizeof(scales) / sizeof(scales[0]), LegacyScales = 9 };

static uint8_t scaleIndex, scaleRoot;   /* root pitch class, 0 = C */
static int8_t motif[2][12];             /* scale degrees from the root, bass then lead */
static bool melodicPlayed;

static int deg2semi(int d)
{
    const Scale *s = &scales[scaleIndex];
    int o = 0;
    while (d < 0) { d += s->n; o -= 12; }
    while (d >= s->n) { d -= s->n; o += 12; }
    return o + s->pc[d];
}

/* The scale's degree holding pitch class pc, or -1. */
static int degreeOf(int pc)
{
    const Scale *s = &scales[scaleIndex];
    for (unsigned i = 0; i < s->n; ++i)
        if (s->pc[i] == pc) return (int)i;
    return -1;
}

/* The fifth, or in Locrian the flat sixth above it; the minor or major third. */
static int fifthDegree(void)
{
    int d = degreeOf(7);
    if (d < 0) d = degreeOf(8);
    return d < 0 ? 0 : d;
}

/* The minor third; in a scale without one (Phrygian dominant), the flat
 * sixth or the flat second: never the major third. */
static int thirdDegree(void)
{
    int d = degreeOf(3);
    if (d < 0) d = degreeOf(8);
    if (d < 0) d = degreeOf(1);
    return d < 0 ? 1 : d;
}

/* The pitch classes that sound major over the root: the major third and
 * sixth. Phrygian dominant and the diminished scale pass through them, but a
 * line never stands on them. */
static bool brightPc(int semis)
{
    const int m = ((semis % 12) + 12) % 12;
    return m == 4 || m == 9;
}

static unsigned pickWeighted(uint32_t *rng, const uint8_t *w, unsigned n)
{
    unsigned sum = 0;
    for (unsigned i = 0; i < n; ++i) sum += w[i];
    if (!sum) return 0;
    unsigned r = rnd(rng) % sum;
    for (unsigned i = 0; i < n; ++i) {
        if (r < w[i]) return i;
        r -= w[i];
    }
    return n - 1;
}

static int iabs(int x) { return x < 0 ? -x : x; }

/* One cell of the line: mostly scale steps, pulled toward the centre, a leap followed by a step back. */
static void makeCell(uint32_t *rng, int8_t *cell, unsigned len, int start, int center, int span)
{
    static const int8_t moves[7] = {0, 1, -1, 2, -2, 3, -3};
    /* Falling a little more often than rising: dark lines sink. */
    static const uint8_t weights[7] = {12, 20, 28, 9, 12, 6, 7};
    int d = start, lastLeap = 0;
    for (unsigned i = 0; i < len; ++i) {
        cell[i] = (int8_t)d;
        uint8_t w[7];
        for (unsigned k = 0; k < 7; ++k) {
            const int nd = d + moves[k];
            w[k] = weights[k];
            /* A step that is a semitone, or a leap that is a tritone, weighs double. */
            const int semis = iabs(deg2semi(nd) - deg2semi(d));
            if ((iabs(moves[k]) == 1 && semis == 1) || (iabs(moves[k]) >= 2 && semis == 6)) w[k] = (uint8_t)(w[k] * 3 / 2);
            if (nd > center + span / 2 || nd < center - span / 2) w[k] = 0;
            else if (iabs(d - center) > span / 3 && iabs(nd - center) < iabs(d - center)) w[k] *= 2;
            if (lastLeap && (moves[k] == 0 || (moves[k] > 0) == (lastLeap > 0) || iabs(moves[k]) > 1)) w[k] >>= 2;
        }
        const int mv = moves[pickWeighted(rng, w, 7)];
        lastLeap = iabs(mv) >= 3 ? mv : 0;
        d += mv;
    }
}

/* Lower is better. The line must hold together under any subset of its steps,
 * so leaps past an octave and clusters of tritones count against it; a dark
 * line wants semitone motion, the odd tritone and falling resolutions, which
 * count for it. */
static int scoreLine(const int8_t *semi, unsigned cellLen, const int8_t *other)
{
    int c = 0;
    unsigned semitones = 0, tritones = 0;
    for (unsigned i = 0; i < 12; ++i)
        for (unsigned j = i + 1; j < 12 && j - i <= 5; ++j) {
            const int a = iabs(semi[j] - semi[i]), m = a % 12, w = 6 - (int)(j - i);
            if (m == 6) c += 3 * w;
            if (a > 12) c += 6 * w;
            if (j == i + 1) {
                if (m == 1 || m == 11) ++semitones;
                if (m == 6) ++tritones;
            }
        }
    /* Semitone motion, up to a point; one or two tritones, not more. */
    c -= 8 * (int)(semitones < 3 ? semitones : 3);
    /* Not a trill: a note and its neighbour taking turns. */
    unsigned turns = 0;
    for (unsigned i = 2; i < 12; ++i) turns += semi[i] == semi[i - 2] && semi[i] != semi[i - 1];
    if (turns > 2) c += 8 * (int)(turns - 2);
    /* Enough notes to be a line. */
    unsigned distinct = 0;
    for (unsigned i = 0; i < 12; ++i) {
        bool seen = false;
        for (unsigned j = 0; j < i; ++j) seen |= semi[j] == semi[i];
        distinct += !seen;
    }
    if (distinct < 5) c += 14 * (int)(5 - distinct);
    c += tritones == 0 ? 12 : tritones <= 2 ? -8 : 10 * (int)tritones;
    for (unsigned i = 0; i < 12; i += cellLen) {
        const int m = ((semi[i] % 12) + 12) % 12;
        if (m == 6) c += 12;
        if (other) {
            const int x = iabs(semi[i] - other[i]) % 12;
            if (x == 6 || x == 1 || x == 11) c += 10;
            /* A major third between bass and lead is a major chord: out. */
            if (x == 4) c += 400;
        }
    }
    for (unsigned i = 3; i < 12; ++i)
        if (semi[i] == semi[i - 1] && semi[i] == semi[i - 2] && semi[i] == semi[i - 3]) c += 18;
    /* The loop closes, the last note into the first: down a semitone (the
     * flat second onto the root), up from a leading tone, or down from the
     * flat sixth to the fifth is dark; a rising whole tone or more is bright. */
    const int close = semi[0] - semi[11];
    if (close == -1 || close == 1) c -= 20;
    else if (close >= 2 && close <= 5) c += 10;
    /* A major triad spelled anywhere in a cell sounds major: out. */
    for (unsigned i = 0; i < 12; i += cellLen) {
        unsigned has = 0;
        for (unsigned k = 0; k < cellLen; ++k) has |= 1u << (((semi[i + k] % 12) + 12) % 12);
        for (unsigned root = 0; root < 12; ++root)
            if ((has >> root & 1) && (has >> ((root + 4) % 12) & 1) && (has >> ((root + 7) % 12) & 1)) c += 400;
    }
    /* Falling more than rising over the motif. */
    int fall = 0;
    for (unsigned i = 1; i < 12; ++i) fall += semi[i] < semi[i - 1] ? 1 : semi[i] > semi[i - 1] ? -1 : 0;
    if (fall > 0) c -= 3 * (fall < 4 ? fall : 4);
    return c;
}

/* A 12-note motif in scale degrees: a cell, then a form from it (AA'BA'',
 * AA'A''B or ABAB'), anchors on the strong steps, best of 24 candidates. */
static void genLine(int8_t out[12], uint32_t seed, bool bass, unsigned cellLen, const int8_t *otherDegrees)
{
    uint32_t rng = seed | 1u;
    const int span = bass ? 7 : 9, center = bass ? 1 : 2;
    int8_t otherSemi[12];
    if (otherDegrees)
        for (unsigned i = 0; i < 12; ++i) otherSemi[i] = (int8_t)(deg2semi(otherDegrees[i]) - (bass ? -24 : 24));
    int bestScore = 0x7FFFFFFF;
    for (unsigned cand = 0; cand < 24; ++cand) {
        int8_t deg[12];
        const unsigned cells = 12 / cellLen;
        makeCell(&rng, deg, cellLen, 0, center, span);
        const unsigned form = rnd(&rng) % 3;
        const int t = (rnd(&rng) & 1) ? 1 : ((rnd(&rng) & 1) ? 2 : -1);
        for (unsigned c = 1; c < cells; ++c) {
            int8_t *dst = deg + c * cellLen;
            const bool isB = (form == 0 && c == 2) || (form == 1 && c == cells - 1) || (form == 2 && (c & 1));
            if (isB) makeCell(&rng, dst, cellLen, deg[c * cellLen - 1] + ((rnd(&rng) & 1) ? 1 : -1), center, span);
            else
                for (unsigned k = 0; k < cellLen; ++k) {
                    int d = deg[k] + (c == 1 ? t : 0);
                    if (d > center + span / 2) d -= 2;
                    if (d < center - span / 2) d += 2;
                    dst[k] = (int8_t)d;
                }
        }
        const unsigned mid = (cells / 2) * cellLen;
        static const uint8_t anchorWeights[3] = {45, 30, 25};
        static const int8_t anchors[3] = {4, 0, 2};
        const int fifth = fifthDegree(), third = thirdDegree();
        int a = anchors[pickWeighted(&rng, anchorWeights, 3)];
        a = a == 4 ? fifth : a == 2 ? third : 0;
        deg[mid] = (int8_t)a;
        deg[0] = 0;
        if (deg[11] > 2) deg[11] = (int8_t)(1 + (rnd(&rng) & 1));
        if (deg[11] < -2) deg[11] = -1;
        /* Often a dark way back to the root: the flat second above it, or the
         * leading tone below it. */
        if (rnd(&rng) % 100 < 45) {
            const int flatTwo = degreeOf(1), leading = degreeOf(11);
            if (flatTwo >= 0 && (leading < 0 || (rnd(&rng) & 1))) deg[11] = (int8_t)flatTwo;
            else if (leading >= 0) deg[11] = (int8_t)(leading - scales[scaleIndex].n);
        }
        if (bass)
            for (unsigned i = cellLen; i < 12; i += cellLen)
                if (rnd(&rng) & 1) deg[i] = (int8_t)((rnd(&rng) & 1) ? 0 : fifth);
        /* No major-sounding place to stand: a cell's first note, the middle
         * anchor or the last note on the major third or sixth steps down. */
        for (unsigned i = 0; i < 12; ++i)
            if ((i % cellLen == 0 || i == 11) && brightPc(deg2semi(deg[i]))) --deg[i];
        int8_t semi[12];
        for (unsigned i = 0; i < 12; ++i) semi[i] = (int8_t)deg2semi(deg[i]);
        const int sc = scoreLine(semi, cellLen, otherDegrees ? otherSemi : NULL);
        if (sc < bestScore) {
            bestScore = sc;
            memcpy(out, deg, 12);
        }
    }
}

static uint16_t euclid12(unsigned k, unsigned rot)
{
    uint16_t m = 0;
    for (unsigned i = 0; i < 12; ++i)
        if ((i * k) % 12 < k) m |= (uint16_t)(1u << ((i + rot) % 12));
    return m;
}

/* The pattern generator's styles (PatternGen.h): rhythmic noise, industrial
 * techno, breakbeat, breakcore, IDM. */
enum { StyleNoise, StyleTechno, StyleBreakbeat, StyleBreakcore, StyleIdm, StyleCount };

uint16_t pocket_drums_new_motif(unsigned track, uint32_t seed, int style, uint16_t *division)
{
    if (track != Bass && track != Lead) return 0;
    uint32_t rng = seed * 2654435761u + 0x68E31DA4u;
    if (style < 0 || style >= StyleCount) style = (int)(rnd(&rng) % StyleCount);
    const bool bass = track == Bass;
    /* 32 ticks a step: the 12 notes fill one 4/4 bar in triplet eighths, three
     * a beat; 24: sixteenths, a 3/4 phrase turning over the bar; 48: eighths,
     * a bar and a half; 16: triplet sixteenths. */
    static const uint16_t bassDivisions[StyleCount][3] = {
        {48, 24, 32}, {24, 32, 24}, {32, 24, 32}, {24, 16, 24}, {24, 32, 16}};
    static const uint16_t leadDivisions[StyleCount][3] = {
        {24, 32, 24}, {32, 24, 32}, {24, 32, 24}, {16, 24, 16}, {32, 16, 24}};
    const uint16_t d = (bass ? bassDivisions : leadDivisions)[style][rnd(&rng) % 3];
    const unsigned cellLen = (d == 32 || d == 16) ? 3 : 4;
    genLine(motif[track - Melodic], rnd(&rng), bass, cellLen, motif[bass ? 1 : 0]);
    if (division) *division = d;
    /* The suggested steps: an even spread, the first step on. */
    static const uint8_t bassK[StyleCount][3] = {{3, 3, 4}, {4, 4, 5}, {5, 4, 5}, {5, 7, 5}, {7, 5, 4}};
    static const uint8_t leadK[StyleCount][3] = {{5, 5, 7}, {5, 7, 9}, {7, 5, 9}, {7, 9, 7}, {7, 9, 5}};
    const unsigned k = (bass ? bassK : leadK)[style][rnd(&rng) % 3];
    uint16_t steps = 0;
    for (unsigned attempt = 0; attempt < 12; ++attempt) {
        steps = euclid12(k, rnd(&rng) % 12);
        if (!(steps & 1u)) continue;
        if (!bass) {
            /* Leave at least one cell start for the bass. */
            bool offStart = false;
            for (unsigned i = cellLen; i < 12; i += cellLen) offStart |= !(steps & (1u << i));
            if (!offStart) continue;
        }
        break;
    }
    steps |= 1u;
    if (k >= 5 && iabs(deg2semi(motif[track - Melodic][11])) <= 2) steps |= 1u << 11;   /* the way home sounds */
    return steps;
}

static void drawScaleFrom(uint32_t seed)
{
    uint32_t rng = seed ? seed : 1u;
    uint8_t w[ScaleCount];
    for (unsigned i = 0; i < ScaleCount; ++i) w[i] = scales[i].weight;
    scaleIndex = (uint8_t)pickWeighted(&rng, w, ScaleCount);
    scaleRoot = (uint8_t)(rnd(&rng) % 12);
    pocket_drums_new_motif(Bass, rnd(&rng), -1, NULL);
    pocket_drums_new_motif(Lead, rnd(&rng), -1, NULL);
}

void pocket_drums_draw_scale(uint32_t seed, bool onlyIfUnheard)
{
    if (onlyIfUnheard && melodicPlayed) return;
    drawScaleFrom(seed);
}

unsigned pocket_drums_scale(void) { return scaleIndex << 4 | scaleRoot; }

/* The session's pitch offsets: octaves per melodic track, semitones for all. */
static int8_t trackOctave[Tracks - Melodic], transposeSemis;

void pocket_drums_set_octave(unsigned track, int octaves)
{
    if (track < Melodic || track >= Tracks) return;
    trackOctave[track - Melodic] = (int8_t)(octaves < -2 ? -2 : octaves > 2 ? 2 : octaves);
}

int pocket_drums_octave(unsigned track) { return track >= Melodic && track < Tracks ? trackOctave[track - Melodic] : 0; }

void pocket_drums_set_transpose(int semitones) { transposeSemis = (int8_t)(semitones < -2 ? -2 : semitones > 2 ? 2 : semitones); }

int pocket_drums_transpose(void) { return transposeSemis; }

/* Bass: the lowest root at or above A1 (MIDI 33), buzzer-safe below B2.
 * Lead: the first root at or above C4. */
static int rootMidi(unsigned track) { return track == Bass ? 33 + (scaleRoot + 3) % 12 : 60 + scaleRoot; }

/* ---------------------------------------------------------------- recipes */

typedef struct {
    uint8_t family;
    uint8_t len;          /* frames; melodic voices play until their gate closes */
    uint8_t tick;         /* 1 ms blocks per frame: 20 is the 50 Hz frame */
    uint8_t vol;          /* 0-15 */
    uint8_t decay;        /* volume fall per frame, Q4 */
    uint8_t split;        /* frames with mixA, then mixB */
    uint8_t mixA, mixB;
    uint16_t tp;          /* drums: starting tone period */
    int16_t tpAdd;        /* per frame */
    uint8_t tpMul;        /* per frame, Q8 */
    uint8_t tpAlt;        /* odd frames play tp * tpAlt / 128 (0: off) */
    uint8_t np;           /* noise period 1-31 */
    int8_t npAdd;         /* per frame */
    uint8_t npJump;       /* noise period jumps every frame */
    uint8_t envShape;
    uint16_t ep;
    uint8_t epMul;        /* envelope period growth per frame, Q8 */
    uint8_t tailShape;    /* last frame or note end: this shape, tailEp */
    uint16_t tailEp;
    uint16_t gate;        /* frames whose bit is clear drop gateDrop levels */
    uint8_t gateDrop, gateFrames;
    uint8_t duty;         /* beeper: high part of the period of 256; 0: AY voice */
    int8_t dutyAdd;       /* per frame */
    uint8_t grid;         /* beeper: pitch periods snap to this many samples */
    uint8_t linear;       /* beeper volume law */
    int8_t orn[4];        /* melodic: scale-degree ornament; drums: unused */
    uint8_t ornLen, ornSpeed;
    uint8_t ratioNum, ratioDen;   /* auto-envelope: ep from tp */
    uint8_t attack, sustain, release;
    uint8_t vibDepth, vibRate, vibDelay;
    uint8_t chiff;        /* frames of noise at the note's start */
    uint8_t chiffNp;
    uint8_t gateQ;        /* melodic note length, in quarters of a step */
    int8_t octave;
    uint8_t gain;         /* Q6 loudness trim */
} Patch;

enum {
    /* kick */ KSweep, KBuzz, KClick,
    /* snare */ SNoise, SClap, SBeep,
    /* hat */ HNoise, HGated, HBeep,
    /* perc */ PTom, PSweep, PMetal, PGlitch,
    /* bass, lead */ MSquare, MBuzz, MTne, MPluck, MVibrato, MArp, MBeep,
};
static const uint8_t trackFamilies[Tracks][6] = {
    {KSweep, KBuzz, KClick}, {SNoise, SClap, SBeep}, {HNoise, HGated, HBeep},
    {PTom, PSweep, PMetal, PGlitch}, {MBuzz, MSquare, MTne, MPluck, MVibrato, MBeep},
    {MSquare, MArp, MVibrato, MPluck, MTne, MBeep}};
static const uint8_t familyCounts[Tracks] = {3, 3, 3, 4, 6, 6};

/* A pitch in the scale for the tuned percussion: root, fifth or third, octave 2 or 3. */
static uint16_t scalePeriod(uint32_t *s)
{
    int d;
    if (scaleIndex < LegacyScales) {
        /* As ZX build 1 chose, so saved sounds keep their pitches. */
        static const int8_t degrees[3] = {0, 4, 2};
        d = degrees[rnd(s) % 3];
        if (scales[scaleIndex].n == 5 && d) --d;
    } else {
        const int degrees[3] = {0, fifthDegree(), thirdDegree()};
        d = degrees[rnd(s) % 3];
    }
    const int midi = 36 + scaleRoot + 12 * (int)(rnd(s) & 1) + deg2semi(d);
    return ayPeriod[midi > 127 ? 127 : midi];
}

/* Faster frames: per-frame rates scaled down, lengths up. */
static void fastTick(Patch *p, unsigned m)
{
    p->tick = (uint8_t)(20 / m);
    p->len = (uint8_t)(p->len * m > 255 ? 255 : p->len * m);
    p->decay = (uint8_t)((p->decay + m / 2) / m);
    p->tpMul = (uint8_t)(p->tpMul / m);
    p->tpAdd = (int16_t)(p->tpAdd / (int)m);
    p->epMul = (uint8_t)(p->epMul / m);
    p->split = (uint8_t)(p->split * m);
    p->chiff = (uint8_t)(p->chiff * m);
}

static void drawPatch(Patch *p, unsigned track, unsigned family, uint32_t seed)
{
    uint32_t s = seed * 2246822519u + family * 0x9E3779B9u + track;
    memset(p, 0, sizeof(*p));
    p->family = (uint8_t)family;
    p->tick = 20;
    p->gain = 64;
    switch (family) {
    case KSweep: {
        /* The Vortex Tracker kick: tone only, the period growing every frame. */
        for (unsigned attempt = 0; attempt < 8; ++attempt) {
            p->tp = (uint16_t)between(&s, 150, 500);
            if (chance(&s, 50)) p->tpMul = (uint8_t)between(&s, 38, 154);
            else p->tpAdd = (int16_t)between(&s, 96, 320);
            p->vol = (uint8_t)between(&s, 13, 15);
            p->decay = (uint8_t)between(&s, 16, 40);
            p->len = (uint8_t)between(&s, 5, 12);
            /* A kick, not a zap: low before it fades. */
            uint32_t tp = p->tp;
            unsigned f = 0;
            for (; f < p->len && (int)p->vol * 16 - (int)(f * p->decay) >= 6 * 16; ++f) tp += (tp * p->tpMul >> 8) + p->tpAdd;
            if (tp >= 1500) break;
        }
        p->mixA = p->mixB = MixTone;
        if (chance(&s, 50)) {
            p->chiff = 1;
            p->chiffNp = (uint8_t)between(&s, 1, 3);
        }
        if (chance(&s, 50)) fastTick(p, chance(&s, 50) ? 2 : 4);
        p->gain = 80;
        break;
    }
    case KBuzz: {
        /* The envelope as the oscillator: a saw or triangle falling in pitch, then a decay. */
        static const uint8_t shapes[3] = {8, 10, 12};
        p->envShape = shapes[rnd(&s) % 3];
        p->ep = (uint16_t)between(&s, 3, 12);
        p->epMul = (uint8_t)between(&s, 51, 128);
        p->tailShape = 0;
        p->tailEp = (uint16_t)between(&s, 150, 500);
        p->len = (uint8_t)between(&s, 4, 10);
        p->mixA = p->mixB = MixEnv;
        if (chance(&s, 40)) fastTick(p, 2);
        p->gain = 46;
        break;
    }
    case KClick: {
        /* utz's click kick: a pulse swept down in pitch, its volume 1-bit PWM. */
        p->duty = 128;
        p->grid = (uint8_t)between(&s, 1, 2);
        p->linear = 1;
        p->tp = (uint16_t)between(&s, 140, 550);
        p->tpMul = (uint8_t)between(&s, 90, 220);
        p->vol = (uint8_t)(2 * between(&s, 5, 7) + 1);
        static const uint8_t decays[4] = {0, 24, 48, 80};
        p->decay = decays[rnd(&s) & 3];
        p->len = (uint8_t)between(&s, 2, 4);
        p->mixA = p->mixB = MixTone;
        fastTick(p, 4);
        p->gain = 64;
        break;
    }
    case SNoise: {
        p->tp = (uint16_t)between(&s, 200, 500);
        p->np = (uint8_t)between(&s, 3, 10);
        p->npAdd = (int8_t)(rnd(&s) & 1);
        p->vol = 15;
        p->decay = (uint8_t)between(&s, 16, 34);
        p->len = (uint8_t)between(&s, 5, 14);
        p->split = 2;
        p->mixA = MixTone | MixNoise;
        p->mixB = MixNoise;
        const unsigned variant = rnd(&s) % 3;
        if (variant == 1) {
            /* Body: tone and noise all through, the tone falling: a gated, crunchy tone. */
            p->mixB = MixTone | MixNoise;
            p->tpAdd = (int16_t)between(&s, 20, 60);
        } else if (variant == 2) {
            /* The hardware decay: a smooth tail. */
            p->mixB = MixNoise | MixEnv;
            p->envShape = 0;
            p->ep = (uint16_t)between(&s, 200, 700);
            p->decay = 0;
            p->len = (uint8_t)(p->ep / 138 + 3);
        }
        if (chance(&s, 35)) fastTick(p, 2);
        p->gain = 70;
        break;
    }
    case SClap: {
        p->np = (uint8_t)between(&s, 3, 8);
        p->vol = 15;
        const unsigned bursts = between(&s, 2, 3);
        p->gate = bursts == 2 ? 0x5 : 0x15;
        p->gateFrames = (uint8_t)(2 * bursts - 1);
        p->gateDrop = 10;
        p->decay = (uint8_t)between(&s, 16, 32);
        p->len = (uint8_t)(p->gateFrames + between(&s, 5, 10));
        p->mixA = p->mixB = MixNoise;
        if (chance(&s, 60)) {
            /* Bursts 5 ms apart at 200 Hz frames; the tail keeps its time. */
            const uint8_t frames = p->gateFrames, len = p->len;
            fastTick(p, 4);
            p->gateFrames = frames;
            p->len = (uint8_t)(frames + (len - frames) * 4);
        }
        p->gain = 64;
        break;
    }
    case SBeep: {
        /* utz's kick-and-noise drum, as a snare: a falling pulse gated by noise. */
        p->duty = (uint8_t)between(&s, 64, 128);
        p->grid = 2;
        p->linear = 1;
        p->tp = (uint16_t)between(&s, 120, 300);
        p->tpMul = (uint8_t)between(&s, 30, 80);
        p->np = (uint8_t)between(&s, 2, 8);
        p->vol = (uint8_t)between(&s, 11, 15);
        p->decay = (uint8_t)between(&s, 14, 30);
        p->len = (uint8_t)between(&s, 5, 10);
        p->mixA = MixTone | MixNoise;
        p->mixB = MixNoise;
        p->split = (uint8_t)between(&s, 1, 3);
        fastTick(p, 2);
        p->gain = 64;
        break;
    }
    case HNoise: {
        p->np = (uint8_t)between(&s, 1, 3);
        p->mixA = p->mixB = MixNoise;
        const unsigned kind = rnd(&s) % 4;
        if (kind == 0 || kind == 1) {
            p->vol = (uint8_t)between(&s, 11, 15);
            p->len = (uint8_t)between(&s, 1, 3);
            p->decay = (uint8_t)between(&s, 48, 96);
            fastTick(p, 4);
        } else if (kind == 2) {
            /* Open hat or cymbal: slow decay, with a shimmer on some. */
            p->vol = 15;
            p->np = (uint8_t)between(&s, 1, 5);
            p->len = (uint8_t)between(&s, 8, 16);
            p->decay = (uint8_t)between(&s, 12, 20);
            if (chance(&s, 50)) p->npJump = 1;
        } else {
            /* The envelope's own decay, short. */
            p->vol = 15;
            p->mixA = p->mixB = MixNoise | MixEnv;
            p->envShape = 0;
            p->ep = (uint16_t)between(&s, 20, 110);
            p->len = 2;
        }
        if (chance(&s, 30)) {
            /* A pitched edge on the first frame. */
            p->mixA = (uint8_t)(p->mixA | MixTone);
            p->tp = (uint16_t)between(&s, 20, 60);
            p->split = 1;
        }
        p->gain = 96;
        break;
    }
    case HGated:
    case PGlitch: {
        /* Gated noise: an on/off pattern over the frames, noise jumping between periods. */
        p->np = (uint8_t)between(&s, 1, family == HGated ? 5 : 17);
        p->npJump = (uint8_t)(chance(&s, 60) ? 1 : 0);
        p->vol = (uint8_t)between(&s, 12, 15);
        p->len = (uint8_t)between(&s, 8, 16);
        p->decay = (uint8_t)between(&s, 4, 14);
        for (unsigned tries = 0; tries < 8; ++tries) {
            p->gate = (uint16_t)(rnd(&s) | 1u);
            if (__builtin_popcount(p->gate & ((1u << p->len) - 1u)) * 10 >= p->len * 4) break;
        }
        p->gateFrames = p->len;
        p->gateDrop = 15;
        p->mixA = p->mixB = MixNoise;
        if (family == PGlitch || chance(&s, 30)) {
            p->mixA = p->mixB = MixTone | MixNoise;
            p->tp = (uint16_t)between(&s, 30, 120);
        }
        fastTick(p, family == HGated ? 4 : 2);
        p->gateFrames = p->len;
        p->gain = family == HGated ? 75 : 100;
        break;
    }
    case HBeep: {
        /* Click noise: the noise bit straight to the pin, short. */
        p->linear = 1;
        p->duty = 0;
        p->np = (uint8_t)between(&s, 1, 4);
        p->vol = (uint8_t)(2 * between(&s, 5, 7) + 1);
        p->len = (uint8_t)between(&s, 1, 3);
        p->decay = (uint8_t)between(&s, 40, 90);
        p->mixA = p->mixB = MixNoise;
        fastTick(p, 4);
        p->gain = 40;
        break;
    }
    case PTom: {
        p->tp = scalePeriod(&s);
        p->tpMul = (uint8_t)between(&s, 8, 26);
        p->vol = (uint8_t)between(&s, 13, 15);
        p->decay = (uint8_t)between(&s, 14, 20);
        p->len = (uint8_t)between(&s, 6, 14);
        p->mixA = p->mixB = MixTone;
        if (chance(&s, 50)) {
            p->chiff = 1;
            p->chiffNp = (uint8_t)between(&s, 4, 8);
        }
        if (chance(&s, 50)) fastTick(p, 2);
        p->gain = 72;
        break;
    }
    case PSweep: {
        /* The "Defender" sweep: the noise period stepping every frame. */
        const bool riser = chance(&s, 35);
        p->np = riser ? 31 : 1;
        p->npAdd = (int8_t)(riser ? -(int)between(&s, 1, 3) : (int)between(&s, 1, 3));
        p->vol = 15;
        p->decay = (uint8_t)between(&s, 0, 16);
        p->len = (uint8_t)between(&s, 8, 16);
        p->mixA = p->mixB = MixNoise;
        if (chance(&s, 50)) fastTick(p, 2);
        p->gain = 40;
        break;
    }
    case PMetal: {
        p->tp = (uint16_t)between(&s, 100, 400);
        p->len = (uint8_t)between(&s, 3, 8);
        if (chance(&s, 60)) {
            /* Tone against the envelope at an inharmonic ratio: ring-mod metal. */
            static const uint8_t ratios[5][2] = {{3, 2}, {5, 4}, {7, 4}, {5, 3}, {9, 8}};
            const unsigned r = rnd(&s) % 5;
            p->ratioNum = ratios[r][0];
            p->ratioDen = ratios[r][1];
            p->envShape = (rnd(&s) & 1) ? 8 : 10;
            p->mixA = p->mixB = MixTone | MixEnv;
            p->tailShape = 0;
            p->tailEp = (uint16_t)between(&s, 100, 300);
            p->gain = 62;
        } else {
            /* Two periods alternating every frame under a fast decay. */
            p->tpAlt = (uint8_t)between(&s, 166, 205);
            p->vol = 15;
            p->decay = (uint8_t)between(&s, 24, 40);
            p->mixA = p->mixB = MixTone;
            fastTick(p, 4);
            p->gain = 93;
        }
        break;
    }
    default: {
        /* Melodic voices. */
        p->len = 0;
        p->gateQ = (uint8_t)between(&s, 2, 8);
        p->vol = (uint8_t)between(&s, 13, 15);
        p->attack = (uint8_t)between(&s, 0, 2);
        p->sustain = (uint8_t)between(&s, 8, 13);
        p->decay = 16;
        p->release = (uint8_t)between(&s, 24, 48);
        p->mixA = p->mixB = MixTone;
        p->gain = track == Bass ? 56 : 48;
        /* Loudness per family, measured: the buzzers and beeper carry less energy than a square. */
        static const uint8_t factorsQ4[2][MBeep + 1] = {
            {[MSquare] = 14, [MBuzz] = 15, [MTne] = 15, [MPluck] = 23, [MVibrato] = 15, [MArp] = 16, [MBeep] = 17},
            {[MSquare] = 16, [MBuzz] = 18, [MTne] = 18, [MPluck] = 23, [MVibrato] = 17, [MArp] = 20, [MBeep] = 13}};
        p->gain = (uint8_t)((p->gain * factorsQ4[track == Lead][family]) >> 4);
        switch (family) {
        case MBuzz:
            p->mixA = p->mixB = MixEnv;
            p->envShape = (rnd(&s) & 1) ? 8 : 12;
            if (chance(&s, 35)) p->envShape = (rnd(&s) & 1) ? 10 : 14;
            p->ratioNum = p->ratioDen = 1;
            p->tailShape = 0;
            p->tailEp = (uint16_t)between(&s, 60, 250);
            break;
        case MTne: {
            static const uint8_t ratios[5][2] = {{1, 1}, {2, 1}, {1, 2}, {3, 2}, {4, 3}};
            const unsigned r = rnd(&s) % 5;
            p->ratioNum = ratios[r][0];
            p->ratioDen = ratios[r][1];
            p->envShape = (uint8_t)(8 + 2 * (rnd(&s) & 3));
            p->mixA = p->mixB = MixTone | MixEnv;
            p->octave = (int8_t)(chance(&s, 30) ? 12 : 0);
            p->tailShape = 0;
            p->tailEp = (uint16_t)between(&s, 60, 250);
            break;
        }
        case MPluck:
            p->chiff = 1;
            p->chiffNp = (uint8_t)between(&s, 1, 3);
            p->vol = 15;
            p->attack = 0;
            p->sustain = 0;
            p->decay = (uint8_t)between(&s, 32, 48);
            /* The orchestral-hit drop: octaves down to the note, a frame each. */
            p->ornLen = (uint8_t)between(&s, 2, 3);
            p->ornSpeed = 1;
            p->orn[0] = (int8_t)(p->ornLen == 3 ? 24 : 12);
            p->orn[1] = (int8_t)(p->ornLen == 3 ? 12 : 0);
            p->orn[2] = 0;
            p->orn[3] = 0;
            p->ornLen |= 0x80;   /* semitones, played once */
            break;
        case MVibrato:
            p->vibDepth = (uint8_t)between(&s, 6, 24);
            p->vibRate = (uint8_t)between(&s, 1, 3);
            p->vibDelay = (uint8_t)between(&s, 2, 8);
            break;
        case MArp: {
            /* A chord from the scale, not from fixed semitones: always diatonic. */
            static const int8_t stacks[4][4] = {{0, 2, 4, 0}, {0, 2, 4, 6}, {0, 4, 0, 0}, {0, 7, 0, 0}};
            static const uint8_t sizes[4] = {3, 4, 2, 2};
            const unsigned k = rnd(&s) % 4;
            memcpy(p->orn, stacks[k], 4);
            p->ornLen = sizes[k];
            p->ornSpeed = (uint8_t)between(&s, 1, 2);
            if (chance(&s, 40) && p->ornLen >= 3) {
                /* Up and down. */
                p->orn[3] = p->orn[1];
                p->ornLen = 4;
            }
            p->sustain = (uint8_t)between(&s, 10, 13);
            break;
        }
        case MBeep: {
            /* Beeper colours: clarinet 50%, reed 12.5%, a pluck narrowing, a swell. */
            p->linear = 1;
            p->grid = (uint8_t)between(&s, 1, 2);
            const unsigned colour = rnd(&s) % 4;
            static const uint8_t duties[4] = {128, 32, 128, 16};
            static const int8_t dutyAdds[4] = {0, 0, -16, 6};
            p->duty = duties[colour];
            p->dutyAdd = dutyAdds[colour];
            p->vol = 13;
            p->sustain = 11;
            if (chance(&s, 35)) {
                static const int8_t stacks[2][4] = {{0, 2, 4, 0}, {0, 4, 7, 4}};
                memcpy(p->orn, stacks[rnd(&s) & 1], 4);
                p->ornLen = (uint8_t)(p->orn[3] ? 4 : 3);
                p->ornSpeed = 1;
            }
            break;
        }
        default:   /* MSquare */
            if (chance(&s, 40)) {
                p->chiff = 1;
                p->chiffNp = (uint8_t)between(&s, 1, 4);
            }
            break;
        }
        break;
    }
    }
    if (!p->tick) p->tick = 1;
}

/* ---------------------------------------------------------------- voices */

typedef struct {
    /* audio rate */
    int32_t toneLeft, noiseLeft, envLeft;   /* Q16 samples to the next event */
    uint32_t toneHigh, toneLow, noisePeriod, envStep;
    uint32_t lfsr;
    int32_t y;                /* output now, DAC units */
    int32_t integ;            /* the running sum, Q8, leaking */
    int32_t acc[Ring];
    uint8_t pos, quiet;       /* quiet: samples since the last step */
    uint8_t toneBit, noiseBit, envLevel, envSeg, envShape;
    uint8_t mix, vol, linear, duty;
    uint8_t toneFast;         /* tone above the output's Nyquist */
    /* control rate */
    Patch patch;
    uint32_t tpRun;           /* Q4 */
    uint32_t epRun;           /* Q8 */
    uint16_t frame, gateFrames, holdFrames;
    uint8_t blocksLeft, on, released;
    uint8_t lastVol;
    int16_t volRun;           /* Q4 */
    int16_t level;            /* Q8: track level x hit level x recipe gain */
    int16_t panLeft, panRight;
    uint16_t send;            /* Q8 */
    uint8_t note, degreeStep, drive, crush;
    int8_t degree;
} Voice;

static Voice voices[Tracks];
static Patch patches[Tracks], previewPatches[Tracks];
static uint8_t families[Tracks], previewFamilies[Tracks];
static uint32_t seeds[Tracks];
static uint8_t remaining[Tracks];
static uint8_t stepFor[Tracks];
static uint16_t stepTicks[Tracks] = {24, 24, 24, 24, 24, 24};
static bool previewHeld;
static uint16_t sixteenthTenthsMs = 1087;

/* Levels and pans. */
static uint8_t mixLevel[Tracks] = {4, 4, 4, 4, 4, 4};
static int8_t mixPan[Tracks];
static bool mixShuffled;
static uint8_t shuffleLevel[Tracks];
static int8_t shufflePan[Tracks];
static bool envelopeShuffled;
static uint8_t shuffleLength[Tracks];   /* Q4 length scale */

typedef struct {
    unsigned locks;
    uint16_t level;
    int8_t pan;
    uint8_t send, drive, crush, hold;
    bool armed;
} HitLock;
static HitLock hitLocks[Tracks];

/* Echo, in place of the tank's spring: a tempo-synced delay at 12 kHz. */
/* A ping-pong echo: two lines at a quarter of the output rate (6 kHz), each
 * the delay long, the left one's repeats feeding the right one and back, so
 * the repeats alternate sides, each one fed back and darkened again. A
 * sixteenth at 138 BPM is 109 ms; at 12 kHz two lines in this RAM would end
 * at 85 ms, at 6 kHz they reach 170 ms, as the one line at 12 kHz did. */
enum { EchoFrames = 1024, EchoStep = 4 };
static int16_t echoLine[2][EchoFrames];
static uint16_t echoWrite, echoDelay = 650;
static int32_t echoLows[2], echoFrom[2], echoTo[2], echoIn[2];
static uint8_t echoPhase, echoFirst, echoDamp6 = 192;
static uint8_t echoAmount = 32, echoPatch;
static uint8_t trackSend[Tracks];
static uint8_t echoFeedback = 110, echoDamp = 128, echoMultiple = 2;

static const uint8_t envSegments[16][2] = {
    /* 0 slide down, 1 slide up, 2 hold top, 3 hold bottom */
    {0, 3}, {0, 3}, {0, 3}, {0, 3}, {1, 3}, {1, 3}, {1, 3}, {1, 3},
    {0, 0}, {0, 3}, {0, 1}, {0, 2}, {1, 1}, {1, 2}, {1, 0}, {1, 3}};

static void envResetSegment(Voice *v)
{
    const uint8_t kind = envSegments[v->envShape][v->envSeg];
    v->envLevel = (kind == 0 || kind == 2) ? 15 : 0;
    if (kind >= 2) v->envLeft = Big;
}

static void envRestart(Voice *v, unsigned shape, uint32_t ep)
{
    if (ep < 1) ep = 1;
    v->envShape = (uint8_t)(shape & 15);
    v->envSeg = 0;
    v->envStep = ep * STEP_UNITS;
    v->envLeft = (int32_t)v->envStep;
    envResetSegment(v);
}

static inline void envAdvance(Voice *v)
{
    const uint8_t kind = envSegments[v->envShape][v->envSeg];
    if (kind == 1) {
        if (++v->envLevel > 15) {
            v->envSeg ^= 1;
            envResetSegment(v);
        }
    } else if (kind == 0) {
        if (v->envLevel-- == 0) {
            v->envSeg ^= 1;
            envResetSegment(v);
        }
    }
}

static inline int32_t voiceLevel(const Voice *v)
{
    const unsigned mix = v->mix;
    if (!mix && !v->vol) return 0;
    const unsigned pass = (v->toneBit | !(mix & MixTone)) & (v->noiseBit | !(mix & MixNoise));
    if (!pass) return 0;
    const unsigned l = (mix & MixEnv) ? v->envLevel : v->vol;
    const int32_t y = v->linear ? (int32_t)l * 2184 : ayDac[l];
    /* A tone too fast to hear averages out on the chip's output to about 60%
     * of its level, as Game_Music_Emu's Ay_Apu notes; 5/8 here. */
    return (mix & MixTone) && v->toneFast ? (y * 5) >> 3 : y;
}

static inline void emit(Voice *v, int32_t at, int32_t delta)
{
    const int16_t *row = blepKernel[(at >> 11) & (BlepPhases - 1)];
    int32_t *acc = v->acc;
    const unsigned pos = v->pos;
    for (unsigned j = 0; j < BlepTaps; ++j) acc[(pos + j) & (Ring - 1)] += delta * row[j];
    v->quiet = 0;
}

/* Registers from the instrument's frame. */
static void setTone(Voice *v, uint32_t tp)
{
    if (tp < 1) tp = 1;
    if (tp > 4095) tp = 4095;
    const Patch *p = &v->patch;
    uint32_t period = (tp * TONE_UNITS_Q4) >> 3;   /* full period, Q16 samples */
    if (p->grid) {
        const uint32_t g = (uint32_t)p->grid << 16;
        period = (period + g / 2) / g * g;
        if (period < g) period = g;
    }
    uint32_t high = period >> 1;
    if (v->duty) {
        const unsigned duty = v->duty;
        high = (uint32_t)(((uint64_t)period * duty) >> 8);
        if (p->grid) {
            const uint32_t g = (uint32_t)p->grid << 16;
            high = (high + g / 2) / g * g;
            if (!high) high = g;
            if (high >= period) high = period - g;
        }
    }
    const uint32_t low = period - high;
    /* Above the output's Nyquist the AY's tone is inaudible: hold it at its average. */
    if (period < (2u << 16) || !high || !low) {
        v->toneHigh = v->toneLow = 0;
        v->toneBit = 1;
        v->toneFast = 1;
        v->toneLeft = Big;
        return;
    }
    v->toneFast = 0;
    const bool was = v->toneHigh != 0;
    v->toneHigh = high;
    v->toneLow = low;
    if (!was) v->toneLeft = (int32_t)(v->toneBit ? high : low);
    else if (v->toneLeft > (int32_t)(v->toneBit ? high : low)) v->toneLeft = (int32_t)(v->toneBit ? high : low);
}

static void setNoise(Voice *v, int np)
{
    if (np < 1) np = 1;
    if (np > 31) np = 31;
    uint32_t period = (uint32_t)np * STEP_UNITS;
    if (v->patch.grid) period = (period + 0x8000u) & ~0xFFFFu;
    if (period < 0x800) period = 0x800;
    const bool was = v->noisePeriod != 0 && v->noiseLeft < Big;
    v->noisePeriod = period;
    if (!was || v->noiseLeft > (int32_t)period) v->noiseLeft = (int32_t)period;
}

static int tpForMidi(int midi)
{
    if (midi < 0) midi = 0;
    if (midi > 127) midi = 127;
    return ayPeriod[midi];
}

/* A note's length, q quarters of the track's step, in frames. */
static uint16_t gateFramesFor(const Voice *v, unsigned q, unsigned ticks)
{
    const unsigned frameTenths = v->patch.tick * 10u;
    const unsigned step = sixteenthTenthsMs * ticks / 24u;
    unsigned frames = (q * step + 2 * frameTenths) / (4 * frameTenths);
    return (uint16_t)(frames < 1 ? 1 : frames > 400 ? 400 : frames);
}

static void voiceOff(Voice *v)
{
    v->on = 0;
    v->mix = 0;
    v->vol = 0;
    v->toneLeft = v->noiseLeft = v->envLeft = Big;
}

static void frameTick(unsigned track)
{
    Voice *v = &voices[track];
    const Patch *p = &v->patch;
    const unsigned f = v->frame;
    const bool melodic = track >= Melodic;
    if (!melodic && f >= p->len) {
        voiceOff(v);
        return;
    }
    /* Mixer. */
    unsigned mix = f < p->split ? p->mixA : p->mixB;
    if (f < p->chiff) mix |= MixNoise;
    /* Tone. */
    uint32_t tp;
    if (melodic) {
        int semis = 0;
        if (p->ornLen & 0x7F) {
            const unsigned n = p->ornLen & 0x7F, i = f / (p->ornSpeed ? p->ornSpeed : 1);
            if (p->ornLen & 0x80) semis = i < n ? p->orn[i] : 0;
            else {
                semis = deg2semi(v->degree + p->orn[i % n]) - deg2semi(v->degree);
                /* A chord on a scale degree can be major (III, VI, VII in
                 * minor): its major third and seventh come down a semitone,
                 * so every chord is minor or diminished. */
                const int m = ((semis % 12) + 12) % 12;
                if (m == 4 || m == 11) --semis;
            }
        }
        int midi = v->note + p->octave + semis;
        tp = (uint32_t)tpForMidi(midi);
        if (p->vibDepth && f >= p->vibDelay) {
            const uint32_t d = (tp * p->vibDepth) >> 10;
            const unsigned rate = p->vibRate ? p->vibRate : 1;
            tp = ((f - p->vibDelay) / rate) & 1 ? tp + d : tp - d;
        }
    } else {
        if (f) {
            v->tpRun += (v->tpRun * p->tpMul) >> 8;
            v->tpRun = (uint32_t)((int32_t)v->tpRun + p->tpAdd * 16);
            if ((int32_t)v->tpRun < 16) v->tpRun = 16;
            if (v->tpRun > 4095u << 4) v->tpRun = 4095u << 4;
        }
        tp = v->tpRun >> 4;
        if (p->tpAlt && (f & 1)) tp = tp * p->tpAlt >> 7;
    }
    if (v->crush) tp &= ~((1u << (v->crush + 2)) - 1u);
    if (p->duty && p->dutyAdd) {
        int d = p->duty + p->dutyAdd * (int)f;
        v->duty = (uint8_t)(d < 8 ? 8 : d > 128 ? 128 : d);
    }
    if (mix & MixTone) setTone(v, tp);
    /* Noise. */
    if (mix & MixNoise) {
        int np = f < p->chiff && !(p->mixA & MixNoise) ? p->chiffNp : p->np + p->npAdd * (int)f;
        if (p->npJump) {
            static const uint8_t jumps[6] = {1, 2, 5, 9, 17, 31};
            np = jumps[(f * 7 + p->np) % 6] + p->np - 1;
        }
        if (v->crush) np |= 1 << (v->crush - 1);
        setNoise(v, np);
    } else {
        v->noiseLeft = Big;
    }
    /* Envelope. */
    const bool envStarts = !(v->mix & MixEnv);
    if ((mix & MixEnv) && !v->released) {
        uint32_t ep;
        if (p->ratioNum) {
            /* Auto-envelope: the envelope runs at tone / ratio; triangles take half the period. */
            const unsigned div = (p->envShape == 10 || p->envShape == 14) ? 32 : 16;
            ep = (tp * p->ratioDen + (p->ratioNum * div) / 2) / (p->ratioNum * div);
            if (ep < 1) ep = 1;
            if (envStarts) envRestart(v, p->envShape, ep);
            else v->envStep = ep * STEP_UNITS;
        } else {
            if (envStarts) {
                v->epRun = (uint32_t)p->ep << 8;
                envRestart(v, p->envShape, p->ep);
            } else if (p->epMul) {
                v->epRun += (v->epRun * p->epMul) >> 8;
                if (v->epRun > 65535u << 8) v->epRun = 65535u << 8;
                v->envStep = (v->epRun >> 8) * STEP_UNITS;
            }
        }
        if (p->tailEp && !melodic && f + 1 == p->len) envRestart(v, p->tailShape, p->tailEp);
    }
    /* Volume. */
    int vol;
    if (melodic) {
        const int peak = p->vol * 16;
        if (!v->released && v->gateFrames && f >= v->gateFrames) v->released = 1;
        if (v->released) {
            if (mix & MixEnv) {
                /* A buzzer can't fade: a decay envelope written once ends it. */
                if (v->released == 1) {
                    envRestart(v, p->tailShape, p->tailEp ? p->tailEp : 120);
                    v->released = 2;
                } else if (v->envLevel == 0 && v->envLeft >= Big) {
                    voiceOff(v);
                    return;
                }
            }
            v->volRun = (int16_t)(v->volRun - p->release);
        } else if (f < p->attack) {
            v->volRun = (int16_t)(peak * (int)(f + 1) / (p->attack + 1));
        } else if (f == p->attack) {
            v->volRun = (int16_t)peak;
        } else if (v->volRun > p->sustain * 16) {
            v->volRun = (int16_t)(v->volRun - p->decay);
            if (v->volRun < p->sustain * 16) v->volRun = (int16_t)(p->sustain * 16);
        }
        if (v->volRun <= 0 && !(mix & MixEnv)) {
            voiceOff(v);
            return;
        }
        vol = v->volRun >> 4;
    } else {
        /* Clap bursts hold their level; the tail decays after them. */
        const bool bursting = p->gate && p->gateDrop < 15 && f < p->gateFrames;
        if (f == 0) v->volRun = (int16_t)(p->vol * 16);
        else if (!bursting) v->volRun = (int16_t)(v->volRun - p->decay);
        vol = v->volRun >> 4;
        if (p->gate && f < p->gateFrames && !((p->gate >> (f & 15)) & 1u)) vol -= p->gateDrop;
        if (vol <= 0 && !(mix & MixEnv) && !(p->gate && f + 1 < p->gateFrames)) {
            voiceOff(v);
            return;
        }
    }
    vol += v->drive * 2;
    if (vol < 0) vol = 0;
    if (vol > 15) vol = 15;
    if (v->crush) vol &= ~((1 << v->crush) - 1);
    v->mix = (uint8_t)mix;
    v->vol = (uint8_t)vol;
    v->linear = p->linear;
    if (!(mix & MixTone)) v->toneLeft = Big;
    if (!(mix & MixEnv)) v->envLeft = Big;
    /* Hold: the hit stops moving after its attack and fades slowly. */
    if (v->holdFrames && f >= 1) {
        --v->holdFrames;
        if (!(v->holdFrames & 3) && v->volRun > 16) v->volRun = (int16_t)(v->volRun - 4);
        return;
    }
    ++v->frame;
}

static void startVoice(unsigned track, const Patch *p)
{
    Voice *v = &voices[track];
    v->patch = *p;
    if (transposeSemis && p->family == PTom) {
        /* The toms are tuned to the scale: they move with it. 2^(-s/12), Q12. */
        static const uint16_t ratio[5] = {4598, 4340, 4096, 3866, 3649};
        const uint32_t tp = ((uint32_t)p->tp * ratio[transposeSemis + 2] + 2048) >> 12;
        v->patch.tp = (uint16_t)(tp < 1 ? 1 : tp > 4095 ? 4095 : tp);
    }
    v->frame = 0;
    v->released = 0;
    v->on = 1;
    v->blocksLeft = 0;
    v->mix = 0;
    v->duty = p->duty;
    v->tpRun = (uint32_t)v->patch.tp << 4;
    v->toneHigh = 0;
    v->toneFast = 0;
    v->noisePeriod = 0;
    v->toneLeft = v->noiseLeft = v->envLeft = Big;
    v->toneBit = 1;
    if (!v->lfsr) v->lfsr = 1;
    v->holdFrames = 0;
    v->gateFrames = 0;
    if (track >= Melodic) {
        const unsigned step = stepFor[track] % 12;
        v->degree = motif[track - Melodic][step];
        int midi = rootMidi(track) + deg2semi(v->degree);
        /* Buzzers are only in tune low down: an octave down above B2. */
        if (p->family == MBuzz || (p->family == MTne && track == Bass))
            while (midi + p->octave > 47) midi -= 12;
        /* The session's offsets after the buzzers' fold, so an octave up is one. */
        midi += 12 * trackOctave[track - Melodic] + transposeSemis;
        /* The AY has no tone below A0 (MIDI 21): lower notes come up an
         * octave rather than all sounding as its lowest. */
        while (midi + p->octave < 21) midi += 12;
        v->note = (uint8_t)(midi > 127 ? 127 : midi);
        v->gateFrames = gateFramesFor(v, p->gateQ, stepTicks[track]);
        melodicPlayed = true;
    }
}

/* ---------------------------------------------------------------- the mix */

static int16_t panGain(int position, bool right)
{
    /* -4 hard left .. +4 hard right; both sides full at the centre. */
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
    v->panLeft = panGain(pan, false);
    v->panRight = panGain(pan, true);
    v->send = (uint16_t)(send * 2);
}

enum { MasterQ8 = 180, Ceiling = 29000 };
static int32_t limitGain = 65536;   /* Q16 */
static int32_t aheadLeft[OutputBlock], aheadRight[OutputBlock], aheadPeak;
static int16_t aheadStems[OutputBlock][Tracks];
static inline int32_t clip16(int32_t x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }

/* A soft knee that rounds transients, without the final clamp. */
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

/* One voice's block: events in time order, each level change a band-limited step. */
RAM_CODE static void renderVoice(Voice *v, int32_t *out, unsigned count)
{
    if (!v->on && v->quiet >= Ring && v->integ > -4096 && v->integ < 4096) {
        v->integ = 0;
        memset(out, 0, count * sizeof(*out));
        return;
    }
    int32_t tl = v->toneLeft, nl = v->noiseLeft, el = v->envLeft;
    const bool fastNoise = v->noisePeriod && v->noisePeriod < 0x10000u && nl < Big;
    for (unsigned i = 0; i < count; ++i) {
        if (fastNoise) {
            /* Faster than the output: shift through, sample the bit once. */
            while (nl < 0x10000) {
                v->lfsr = (v->lfsr >> 1) | (((v->lfsr ^ (v->lfsr >> 3)) & 1u) << 16);
                nl += (int32_t)v->noisePeriod;
            }
            v->noiseBit = (uint8_t)(v->lfsr & 1u);
            const int32_t ny = voiceLevel(v);
            if (ny != v->y) {
                emit(v, 0, ny - v->y);
                v->y = ny;
            }
        }
        for (unsigned guard = 0; guard < 24; ++guard) {
            int32_t t = tl;
            if (!fastNoise && nl < t) t = nl;
            if (el < t) t = el;
            if (t >= 0x10000) break;
            if (tl == t) {
                v->toneBit ^= 1;
                tl += (int32_t)(v->toneBit ? v->toneHigh : v->toneLow);
            }
            if (!fastNoise && nl == t) {
                v->lfsr = (v->lfsr >> 1) | (((v->lfsr ^ (v->lfsr >> 3)) & 1u) << 16);
                v->noiseBit = (uint8_t)(v->lfsr & 1u);
                nl += (int32_t)v->noisePeriod;
            }
            if (el == t) {
                v->envLeft = 0;
                envAdvance(v);
                el = v->envLeft >= Big ? Big : el + (int32_t)v->envStep;
            }
            const int32_t ny = voiceLevel(v);
            if (ny != v->y) {
                emit(v, t, ny - v->y);
                v->y = ny;
            }
        }
        if (tl < Big) tl -= 0x10000;
        if (nl < Big) nl -= 0x10000;
        if (el < Big) el -= 0x10000;
        const unsigned pos = v->pos;
        v->integ += v->acc[pos] >> 6;
        v->integ -= v->integ >> 11;
        v->acc[pos] = 0;
        v->pos = (uint8_t)((pos + 1) & (Ring - 1));
        if (v->quiet < 255) ++v->quiet;
        out[i] = v->integ >> 8;
    }
    v->toneLeft = tl;
    v->noiseLeft = nl;
    v->envLeft = el;
}

static void controlBlock(void)
{
    for (unsigned track = 0; track < Tracks; ++track) {
        Voice *v = &voices[track];
        if (!v->on) continue;
        if (v->blocksLeft) {
            --v->blocksLeft;
            continue;
        }
        frameTick(track);
        v->blocksLeft = (uint8_t)(v->patch.tick - 1);
        if (!v->on) {
            const int32_t ny = 0;
            if (ny != v->y) {
                emit(v, 0, ny - v->y);
                v->y = 0;
            }
        } else {
            /* A register write changes the level at the block's start. */
            const int32_t ny = voiceLevel(v);
            if (ny != v->y) {
                emit(v, 0, ny - v->y);
                v->y = ny;
            }
        }
    }
}

RAM_CODE void pocket_drums_render_tracks(int16_t *output, int16_t *tracks, unsigned count)
{
    while (count) {
        const unsigned block = count < OutputBlock ? count : OutputBlock;
        controlBlock();
        int32_t left[OutputBlock] = {0}, right[OutputBlock] = {0};
        int32_t send[2][OutputBlock] = {{0}};     /* into the left line, into the right one */
        int16_t stems[OutputBlock][Tracks];
        for (unsigned track = 0; track < Tracks; ++track) {
            Voice *v = &voices[track];
            int32_t buffer[OutputBlock];
            renderVoice(v, buffer, block);
            const int32_t level = v->level;
            /* The first repeat comes from the side away from the track; from
             * the drawn side for a track in the centre. */
            const unsigned side = v->panLeft > v->panRight ? 1u : v->panLeft < v->panRight ? 0u : echoFirst;
            int32_t *into = send[side];
            for (unsigned i = 0; i < block; ++i) {
                const int32_t sample = (buffer[i] * level) >> 8;
                left[i] += (sample * v->panLeft) >> 8;
                right[i] += (sample * v->panRight) >> 8;
                into[i] += (sample * v->send) >> 8;
                stems[i][track] = (int16_t)softClip((sample * 3) >> 1);
            }
        }
        /* The ping-pong lines: the input averaged over four samples going
         * in, the returns eased from one line sample to the next coming out. */
        const int32_t amount = echoAmount * 2;
        int32_t peak = 0;
        for (unsigned i = 0; i < block; ++i) {
            echoIn[0] += send[0][i];
            echoIn[1] += send[1][i];
            if (++echoPhase == EchoStep) {
                echoPhase = 0;
                const unsigned read = (echoWrite + EchoFrames - echoDelay) & (EchoFrames - 1);
                for (unsigned k = 0; k < 2; ++k) echoLows[k] += ((echoLine[k][read] - echoLows[k]) * echoDamp6) >> 8;
                for (unsigned k = 0; k < 2; ++k) {
                    const int32_t in = (echoIn[k] >> 3) + ((echoLows[k ^ 1] * echoFeedback) >> 8);
                    echoLine[k][echoWrite] = (int16_t)softClip(in);
                    echoIn[k] = 0;
                    echoFrom[k] = echoTo[k];
                    echoTo[k] = echoLows[k];
                }
                echoWrite = (uint16_t)((echoWrite + 1) & (EchoFrames - 1));
            }
            const int32_t wetLeft = echoFrom[0] + (((echoTo[0] - echoFrom[0]) * (int32_t)(echoPhase + 1)) >> 2);
            const int32_t wetRight = echoFrom[1] + (((echoTo[1] - echoFrom[1]) * (int32_t)(echoPhase + 1)) >> 2);
            left[i] = shaped(((left[i] * MasterQ8) >> 8) + ((wetLeft * amount) >> 8));
            right[i] = shaped(((right[i] * MasterQ8) >> 8) + ((wetRight * amount) >> 8));
            const int32_t m = left[i] < 0 ? -left[i] : left[i], n = right[i] < 0 ? -right[i] : right[i];
            if (m > peak) peak = m;
            if (n > peak) peak = n;
        }
        /* The limiter looks one block ahead: the block before this one
         * leaves now, its gain moving to what both blocks' peaks need, so
         * no peak passes the ceiling; it recovers over about 60 ms. */
        int32_t worst = peak > aheadPeak ? peak : aheadPeak;
        const int32_t needed = worst > Ceiling ? (int32_t)(((int64_t)Ceiling << 16) / worst) : 65536;
        const int32_t from = limitGain;
        int32_t to = from + ((65536 - from) >> 6);
        if (needed < to) to = needed;
        for (unsigned i = 0; i < block; ++i) {
            /* 2731 / 65536 is 1/24: no divide per sample. */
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
    memset(hitLocks, 0, sizeof(hitLocks));
    mixShuffled = envelopeShuffled = false;
    for (unsigned track = 0; track < Tracks; ++track) {
        voices[track].lfsr = 1u + track * 0x1F35u;
        voiceOff(&voices[track]);
        remaining[track] = (uint8_t)(((1u << familyCounts[track]) - 1u) & ~1u);
        mixLevel[track] = 4;
        trackSend[track] = 0;
    }
    /* The 128K's stereo ABC, two chips: hats and perc left, kick and bass
     * centre, snare and lead right. */
    static const int8_t abc[Tracks] = {0, 1, -1, -1, 0, 1};
    memcpy(mixPan, abc, sizeof(mixPan));
    drawScaleFrom(0x5EED1234u);
    for (unsigned track = 0; track < Tracks; ++track) setSound(track, 0, 0x9f30c8abu + track * 0x12f57u);
    echoAmount = 24;
    memset(echoLine, 0, sizeof(echoLine));
    memset(echoLows, 0, sizeof(echoLows));
    memset(echoFrom, 0, sizeof(echoFrom));
    memset(echoTo, 0, sizeof(echoTo));
    memset(echoIn, 0, sizeof(echoIn));
    echoPhase = 0;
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

void pocket_drums_trigger(uint8_t tracks)
{
    tracks &= (1u << Tracks) - 1;
    for (unsigned rest = tracks; rest; rest &= rest - 1) {
        const unsigned track = (unsigned)__builtin_ctz(rest);
        HitLock *h = &hitLocks[track];
        if (!h->armed) memset(h, 0, sizeof(*h));
        Patch p = *patchFor(track);
        if (envelopeShuffled) {
            /* Temporary lengths: the hit's frames, its fall and its note length, scaled together. */
            const unsigned scale = shuffleLength[track];
            if (p.len) p.len = (uint8_t)scaled(p.len, scale, 255);
            p.decay = (uint8_t)((p.decay * 16 + scale / 2) / scale);
            p.gateQ = (uint8_t)scaled(p.gateQ, scale, 255);
            if (p.ep && !p.epMul) p.ep = (uint16_t)scaled(p.ep, scale, 65535);
        }
        startVoice(track, &p);
        Voice *v = &voices[track];
        v->drive = h->armed ? h->drive : 0;
        v->crush = h->armed ? h->crush : 0;
        if (h->armed && h->hold) {
            static const uint16_t holds[4] = {0, 20, 50, 125};
            if (track >= Melodic) v->gateFrames = (uint16_t)(v->gateFrames << h->hold);
            else v->holdFrames = holds[h->hold];
        }
        applyMix(track);
        h->armed = false;
    }
}

void pocket_drums_release_notes(void)
{
    for (unsigned track = Melodic; track < Tracks; ++track) {
        Voice *v = &voices[track];
        /* The gate closes now; the release runs as at a note's end. */
        if (v->on && !v->released) v->gateFrames = v->frame ? v->frame : 1;
    }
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

/* The echo, where the tank has its spring. */
static void echoTime(void)
{
    /* Sixteenths at 6 kHz: tenths of a ms x 0.6. */
    unsigned multiple = echoMultiple;
    unsigned d;
    for (;;) {
        d = sixteenthTenthsMs * 3u * multiple / 5u;
        if (d < EchoFrames - 1 || multiple <= 1) break;
        --multiple;
    }
    if (d > EchoFrames - 1) d = EchoFrames - 1;
    echoDelay = (uint16_t)d;
    /* The damping was set for 12 kHz: the same corner at 6 kHz. */
    const unsigned damp6 = 2u * echoDamp - (unsigned)echoDamp * echoDamp / 256u;
    echoDamp6 = (uint8_t)(damp6 > 255 ? 255 : damp6);
}

void pocket_drums_set_spring_amount(uint8_t amount) { echoAmount = amount > 127 ? 127 : amount; }

void pocket_drums_randomize_spring_settings(uint32_t seed)
{
    uint32_t s = seed | 1u;
    echoPatch = (uint8_t)(rnd(&s) % 6);
    static const uint8_t multiples[6] = {1, 2, 3, 1, 2, 3};
    static const uint8_t feedbacks[6] = {90, 120, 80, 150, 100, 130};
    echoMultiple = multiples[echoPatch];
    echoFeedback = (uint8_t)(feedbacks[echoPatch] + rnd(&s) % 24);
    echoDamp = (uint8_t)(60 + rnd(&s) % 190);
    echoFirst = (uint8_t)(rnd(&s) >> 31);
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
        for (unsigned track = 0; track < Tracks; ++track) {
            previewFamilies[track] = (uint8_t)(rnd(&s) % familyCounts[track]);
            drawPatch(&previewPatches[track], track, trackFamilies[track][previewFamilies[track]], rnd(&s));
        }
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

/* The kit record stays the tank's: a ZX build keeps the tank kit it loaded
 * and writes it back unchanged, so a session saved on either flavour keeps
 * its tank sound. The ZX sound goes in a record of its own (save_sound). A
 * ZX build that never loaded a tank kit writes the tank's own boot kit. */
static const uint8_t tankBootKit[POCKET_DRUMS_KIT_BYTES] = {
    0x4b, 0x04, 0xff, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
    0xab, 0xc8, 0x30, 0x9f, 0x02, 0xf8, 0x31, 0x9f, 0x59, 0x27, 0x33, 0x9f, 0xb0, 0x56, 0x34, 0x9f,
    0x07, 0x86, 0x35, 0x9f, 0x5e, 0xb5, 0x36, 0x9f, 0x00, 0x33, 0x01, 0x00, 0x00, 0xaf, 0x01, 0x00,
    0x8e, 0x00, 0x00, 0x00, 0x3d, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3f, 0x3f, 0x00, 0x00};
static uint8_t tankKit[POCKET_DRUMS_KIT_BYTES];
static uint8_t tankKitLength;

static uint32_t kitCheck(void)
{
    const uint8_t *kit = tankKitLength ? tankKit : tankBootKit;
    const unsigned length = tankKitLength ? tankKitLength : sizeof(tankBootKit);
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < length; ++i) h = (h ^ kit[i]) * 16777619u;
    return h;
}

/* The tank's layout (Strike.c SavedKit), only as far as the ZX reads it. */
enum { TankChoice = 4, TankAmount = 10, TankSeeds = 16, TankLevel = 80, TankPan = 86, TankV1Bytes = 80 };

unsigned pocket_drums_save_kit(uint8_t *out)
{
    if (!tankKitLength) {
        memcpy(out, tankBootKit, sizeof(tankBootKit));
        return sizeof(tankBootKit);
    }
    memcpy(out, tankKit, tankKitLength);
    return tankKitLength;
}

bool pocket_drums_load_kit(const uint8_t *data, unsigned length)
{
    if (length < TankV1Bytes || data[0] != 0x4b || data[1] < 1 || data[1] > 4) return false;
    if (length > sizeof(tankKit)) length = sizeof(tankKit);
    memcpy(tankKit, data, length);
    tankKitLength = (uint8_t)length;
    /* Until a ZX sound record says otherwise: sounds from the tank's draws. */
    for (unsigned track = 0; track < Tracks; ++track) {
        uint32_t seed;
        memcpy(&seed, data + TankSeeds + 4 * track, 4);
        setSound(track, data[TankChoice + track] % familyCounts[track], seed);
        trackSend[track] = data[TankAmount + track] > 127 ? 127 : data[TankAmount + track];
        if (data[1] >= 2 && length > TankPan + Tracks) {
            const uint8_t level = data[TankLevel + track];
            const int8_t pan = (int8_t)data[TankPan + track];
            mixLevel[track] = level >= 1 && level <= 4 ? level : 4;
            mixPan[track] = pan >= -2 && pan <= 2 ? pan : 0;
        }
        applyMix(track);
    }
    echoAmount = data[3] > 127 ? 127 : data[3];
    return true;
}

typedef struct {
    uint8_t magic, version, scale, root;
    uint8_t family[Tracks], level[Tracks];
    int8_t pan[Tracks];
    uint8_t send[Tracks];
    uint32_t seed[Tracks];
    int8_t motif[2][12];
    uint8_t echoAmount, echoPatch, echoFeedback, echoDamp;
    uint8_t echoMultiple, echoFirst;     /* echoFirst: 0 in sounds saved before the ping-pong */
    uint8_t reserved[2];
    uint32_t kitCheck;    /* the tank kit saved beside it: a sound for another kit is not this one's */
} SavedSound;
_Static_assert(sizeof(SavedSound) <= POCKET_DRUMS_SOUND_BYTES, "sound outgrew its record");
enum { SoundMagic = 0x5a, SoundVersion = 1 };

unsigned pocket_drums_save_sound(uint8_t *out)
{
    SavedSound s;
    memset(&s, 0, sizeof(s));
    s.magic = SoundMagic;
    s.version = SoundVersion;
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
    s.echoFirst = echoFirst;
    s.kitCheck = kitCheck();
    memcpy(out, &s, sizeof(s));
    return sizeof(s);
}

bool pocket_drums_load_sound(const uint8_t *data, unsigned length)
{
    SavedSound s;
    if (length < sizeof(s)) return false;
    memcpy(&s, data, sizeof(s));
    if (s.magic != SoundMagic || s.version != SoundVersion || s.scale >= ScaleCount || s.root >= 12) return false;
    /* Saved beside another kit (a tank build saved over the slot since): the kit's own sounds stay. */
    if (s.kitCheck != kitCheck()) return false;
    for (unsigned track = 0; track < Tracks; ++track)
        if (s.family[track] >= familyCounts[track]) return false;
    /* A saved sound brings its own scale and motifs: it plays as it was saved. */
    scaleIndex = scales[s.scale].dark;
    scaleRoot = s.root;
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
    echoMultiple = s.echoMultiple >= 1 && s.echoMultiple <= 3 ? s.echoMultiple : 2;
    echoFirst = s.echoFirst & 1;
    echoTime();
    return true;
}
