/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * The SID flavour's scales and motif generator, included by Sid.c. The design
 * is research/sid/melody.md: dark scales only, role templates (pedal, Jaws
 * ostinato, tritone pedal, lament, Carpenter grouping, call and answer,
 * sequences, minor-third chains), semitone and tritone motion rewarded up to
 * a density cap, and every candidate scored by replaying it under the
 * suggested steps and eight fixed step patterns.
 */
#pragma once

typedef struct {
    uint16_t mask;     /* bit i: semitone i */
    uint8_t weight;
} Scale;
static const Scale scales[] = {
    {0x5AB, 18}, /* phrygian */
    {0x5AD, 13}, /* aeolian */
    {0x9AD, 12}, /* harmonic minor */
    {0x5B3, 10}, /* phrygian dominant */
    {0x1A3, 7},  /* in */
    {0x9CD, 7},  /* hungarian minor */
    {0x9AB, 6},  /* neapolitan minor */
    {0x56B, 6},  /* locrian */
    {0x18D, 5},  /* hirajoshi */
    {0x6DB, 5},  /* octatonic, half-whole */
    {0x463, 4},  /* iwato */
    {0x9B3, 3},  /* double harmonic */
    {0xB6D, 2},  /* octatonic, whole-half */
    {0x973, 1},  /* persian */
    /* Never drawn (no happy or bright scales, the user's ruling); kept so a
     * kit saved by build 1 keeps its index, and read as Phrygian. */
    {0x555, 0},  /* whole tone */
};
enum { RetiredScale = 14 };
enum { ScaleCount = sizeof(scales) / sizeof(scales[0]) };
enum { HasFlat2 = 1, HasTritone = 2, HasMajor3 = 4, HasMajor7 = 8, HasMinor3 = 16 };

static uint8_t scaleIndex, scaleRoot;
static uint8_t pcs[8], nDeg = 7, anchorPc = 7, scaleFlags;
static int8_t motif[2][12];
static bool melodicPlayed;

static void loadScale(unsigned index)
{
    const uint16_t m = scales[index].mask;
    nDeg = 0;
    for (unsigned i = 0; i < 12; ++i)
        if (m >> i & 1) pcs[nDeg++] = (uint8_t)i;
    anchorPc = (m >> 7 & 1) ? 7 : 6;
    scaleFlags = (uint8_t)((m >> 1 & 1) | (m >> 6 & 1) << 1 | (m >> 4 & 1) << 2 | (m >> 11 & 1) << 3 | (m >> 3 & 1) << 4);
}

static int deg2semi(int d)
{
    int o = 0;
    while (d < 0) { d += nDeg; o -= 12; }
    while (d >= nDeg) { d -= nDeg; o += 12; }
    return o + pcs[d];
}

/* The degree of a pitch class, or -1. */
static int pc2deg(unsigned pc)
{
    for (unsigned i = 0; i < nDeg; ++i)
        if (pcs[i] == pc) return (int)i;
    return -1;
}

/* The degree of the scale's first pitch at or above semis. */
static int degreeOf(int semis)
{
    int o = 0;
    while (semis < 0) { semis += 12; o -= nDeg; }
    while (semis >= 12) { semis -= 12; o += nDeg; }
    for (unsigned i = 0; i < nDeg; ++i)
        if (pcs[i] >= semis) return o + (int)i;
    return o + nDeg;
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

/* Strong-step stability per pitch class, 0-63: Krumhansl-Kessler minor with
 * the flat second and flat fifth raised, the major third, sixth and seventh cut. */
static const uint8_t strongWeight[12] = {63, 34, 14, 54, 6, 35, 30, 48, 40, 6, 33, 10};
/* Melodic interval colour by |semitones| 0-12, Q4. */
static const uint8_t intervalLead[13] = {12, 32, 16, 22, 8, 12, 20, 14, 10, 4, 4, 3, 10};
static const uint8_t intervalBass[13] = {20, 32, 12, 14, 6, 14, 22, 20, 6, 3, 3, 3, 24};
static const int8_t moves[7] = {0, 1, -1, 2, -2, 3, -3};
static const uint8_t moveWeights[7] = {15, 25, 25, 11, 11, 7, 6};

enum { RFree, RTonic, ROctave, RNeighbour, RAnchor, RTritone, RDown, RUp, RCopy, RMinor3, RLower, RHold,
       RQuestion, RAnswer, RSequence, RVaried };
#define T4(a, b, c, d) ((a) | (b) << 4 | (uint16_t)(c) << 8 | (uint16_t)(d) << 12)
typedef struct { uint16_t q[3]; } Template;   /* 12 roles, four bits each */
static const Template bassTemplates[6] = {
    {{T4(RTonic, RTonic, RNeighbour, RTonic), T4(RTonic, ROctave, RNeighbour, RTonic), T4(RTonic, RTonic, RNeighbour, RAnchor)}},
    {{T4(RTonic, RNeighbour, RTonic, RNeighbour), T4(RTonic, RNeighbour, RTonic, RNeighbour), T4(RTonic, RNeighbour, ROctave, RNeighbour)}},
    {{T4(RTonic, RTonic, ROctave, RTritone), T4(RTonic, RTonic, ROctave, RTritone), T4(RTonic, RTonic, ROctave, RNeighbour)}},
    {{T4(RTonic, RDown, RDown, RDown), T4(RTonic, RDown, RDown, RDown), T4(RTonic, RDown, RDown, RNeighbour)}},
    {{T4(RTonic, ROctave, RAnchor, RTonic), T4(ROctave, RAnchor, RTonic, ROctave), T4(RTonic, ROctave, RNeighbour, ROctave)}},
    {{T4(RTonic, RFree, RFree, RFree), T4(RAnchor, RFree, RFree, RFree), T4(RTonic, RFree, RFree, RAnswer)}},
};
static const Template leadTemplates[6] = {
    {{T4(RTonic, RFree, RFree, RFree), T4(RFree, RQuestion, RTonic, RFree), T4(RFree, RFree, RFree, RAnswer)}},
    {{T4(RFree, RFree, RFree, RFree), T4(RSequence, RSequence, RSequence, RSequence), T4(RSequence, RSequence, RSequence, RAnswer)}},
    {{T4(RTonic, RFree, RFree, RCopy), T4(RCopy, RCopy, RVaried, RVaried), T4(RVaried, RCopy, RCopy, RAnswer)}},
    {{T4(RAnchor, RUp, RAnchor, RFree), T4(RAnchor, RUp, RAnchor, RFree), T4(RAnchor, RDown, RDown, RAnswer)}},
    {{T4(RTonic, RMinor3, RMinor3, RDown), T4(RTonic, RMinor3, RMinor3, RDown), T4(RTonic, RMinor3, RDown, RAnswer)}},
    {{T4(RTonic, RFree, RFree, RFree), T4(RFree, RFree, RFree, RFree), T4(RAnchor, RFree, RFree, RAnswer)}},
};
enum { BPedal, BJaws, BTritone, BLament, BCarpenter, BFreeLine };
/* Template weights per scale family: has flat 2; tritone only; both; neither. Bass six, lead six. */
static const uint8_t templateWeights[4][12] = {
    {24, 22, 10, 16, 14, 14, 22, 14, 22, 18, 4, 20},
    {18, 8, 22, 14, 18, 20, 22, 16, 20, 14, 10, 18},
    {18, 18, 24, 12, 14, 14, 18, 12, 18, 12, 24, 16},
    {22, 6, 0, 26, 22, 24, 26, 18, 22, 22, 0, 12},
};

static unsigned scaleFamily(void)
{
    const bool b2 = scaleFlags & HasFlat2, tt = scaleFlags & HasTritone;
    return b2 && tt && (scales[scaleIndex].mask == 0x56B || scales[scaleIndex].mask == 0x6DB) ? 2
         : b2 ? 0 : tt ? 1 : 3;
}

static int freeMove(uint32_t *r, int d, int center, int span, int lastLeap, bool bass)
{
    const uint8_t *iv = bass ? intervalBass : intervalLead;
    uint8_t w[7];
    const int s0 = deg2semi(d);
    for (unsigned k = 0; k < 7; ++k) {
        const int nd = d + moves[k];
        int a = iabs(deg2semi(nd) - s0);
        if (a > 12) a = 12;
        unsigned x = (unsigned)moveWeights[k] * iv[a] >> 4;
        if (nd > center + span / 2 || nd < center - span / 2) x = 0;
        else if (iabs(d - center) > span / 3 && iabs(nd - center) < iabs(d - center)) x <<= 1;
        if (lastLeap && (moves[k] == 0 || (moves[k] > 0) == (lastLeap > 0) || iabs(moves[k]) > 1)) x >>= 2;
        w[k] = (uint8_t)(x > 255 ? 255 : x);
    }
    return d + moves[pickWeighted(r, w, 7)];
}

static int neighbourDegree(void) { return (scaleFlags & HasFlat2) ? pc2deg(1) : 1; }
static int anchorDegree(void) { const int d = pc2deg(anchorPc); return d < 0 ? 0 : d; }

static void fillTemplate(uint32_t *r, int8_t *deg, const Template *t, unsigned cellLen, bool bass, unsigned mutations)
{
    const int span = (bass ? 8 : 10) + (nDeg == 8), center = bass ? 1 : 2;
    int prev = 0, lastLeap = 0;
    /* One to two free slots break the canned shape. */
    unsigned mutate = 0;
    for (unsigned m = 0; m < mutations; ++m) mutate |= 1u << (1 + rnd(r) % 11);
    for (unsigned i = 0; i < 12; ++i) {
        unsigned role = (t->q[i >> 2] >> ((i & 3) * 4)) & 15;
        if ((mutate >> i & 1) && role != RTonic && role != RAnchor && role != RAnswer) role = RFree;
        int d;
        switch (role) {
        case RTonic: d = 0; break;
        case ROctave: d = bass ? nDeg : (prev + nDeg <= center + span / 2 ? prev + nDeg : prev - nDeg); break;
        case RNeighbour: d = neighbourDegree(); break;
        case RAnchor: d = anchorDegree(); break;
        case RTritone: d = (scaleFlags & HasTritone) ? pc2deg(6) : anchorDegree(); break;
        case RDown: d = prev - 1; break;
        case RUp: d = prev + 1; break;
        case RCopy: d = i >= cellLen ? deg[i - cellLen] : prev; break;
        case RMinor3: {
            const int up = ((deg2semi(prev) + 3) % 12 + 12) % 12, k = pc2deg((unsigned)up);
            const int at = ((prev % nDeg) + nDeg) % nDeg;
            d = k >= 0 ? prev + (k - at + nDeg) % nDeg : prev + 2;
            break;
        }
        case RLower: d = -1; break;
        case RHold: d = prev; break;
        case RQuestion: {
            static const uint8_t w[3] = {3, 3, 2};
            const unsigned k = pickWeighted(r, w, 3);
            d = k == 0 ? neighbourDegree() : k == 1 ? anchorDegree()
              : (scaleFlags & HasTritone) ? pc2deg(6) : anchorDegree();
            break;
        }
        case RAnswer: d = prev % nDeg == 0 ? neighbourDegree() : 0; break;
        case RSequence: d = i >= cellLen ? deg[i - cellLen] - 1 : prev - 1; break;
        case RVaried: d = (i >= cellLen ? deg[i - cellLen] : prev) + ((rnd(r) & (bass ? 1 : 3)) ? 0 : nDeg); break;
        default: d = i ? freeMove(r, prev, center, span, lastLeap, bass) : 0; break;
        }
        /* Out of range: an octave back, keeping the pitch class. */
        while (d > center + span / 2 + (bass ? nDeg : 0)) d -= nDeg;
        while (d < center - span / 2) d += nDeg;
        const int mv = d - prev;
        lastLeap = iabs(mv) >= 3 ? mv : 0;
        deg[i] = (int8_t)d;
        prev = d;
    }
}

static const uint16_t testMasks[8] = {0xFFF, 0x111, 0x249, 0x529, 0x549, 0xAD5, 0xDDD, 0x0C3};

static unsigned costMask(const int8_t *semi, uint16_t m, unsigned cellLen, bool bass)
{
    int p[12];
    unsigned st[12], k = 0, c = 0, colour = 0;
    for (unsigned i = 0; i < 12; ++i)
        if (m >> i & 1) {
            p[k] = semi[i];
            st[k++] = i;
        }
    if (k < 2) return 0;
    for (unsigned j = 0; j < k; ++j) {
        const unsigned jn = j + 1 == k ? 0 : j + 1;
        const int iv = p[jn] - p[j];
        const unsigned a = (unsigned)iabs(iv), mo = a % 12;
        unsigned gap = (st[jn] + 12 - st[j]) % 12;
        if (!gap) gap = 12;
        if (a > 12) c += 6;
        if (a >= 8 && gap == 1) c += 4;
        if (mo == 1 || mo == 11 || mo == 6) ++colour;
        if (mo == 4 || mo == 9) c += 2;
        const int pa = (p[j] % 12 + 12) % 12, pb = (p[jn] % 12 + 12) % 12;
        if (pa == 11 && pb == 0 && iv == 1) c += 6;          /* the leading-tone close */
        if (pa == 1 && pb == 0 && iv == -1 && c) c -= 1;     /* flat two to one */
    }
    /* Whichever steps play, the line never comes to rest on a major third. */
    if ((p[k - 1] % 12 + 12) % 12 == 4) c += 300;
    for (unsigned j = 0; j < k; ++j)
        if (st[j] % cellLen == 0) c += (63u - strongWeight[(p[j] % 12 + 12) % 12]) >> 3;
    const unsigned dens = (colour << 4) / k, lo = bass ? 2 : 3, hi = bass ? 6 : 7;
    if (dens < lo) c += (lo - dens) * 3;
    if (dens > hi) c += (dens - hi) * 4;
    return c;
}

static unsigned costLine(const int8_t *semi, uint16_t suggested, unsigned cellLen, bool bass, const int8_t *other,
                         bool pedal)
{
    unsigned c = 3 * costMask(semi, suggested, cellLen, bass);
    for (unsigned t = 0; t < 8; ++t) c += costMask(semi, testMasks[t], cellLen, bass);
    for (unsigned i = 0; i < 12; ++i)
        for (unsigned j = i + 1; j < 12 && j - i <= 5; ++j)
            if (iabs(semi[j] - semi[i]) > 12) c += 6 * (6 - (j - i));
    if (!pedal)
        for (unsigned i = 3; i < 12; ++i)
            if (semi[i] == semi[i - 1] && semi[i] == semi[i - 2] && semi[i] == semi[i - 3]) c += 12;
    /* The motif ends on flat two, the tonic or the anchor. */
    const int last = (semi[11] % 12 + 12) % 12;
    if (last != 0 && last != 1 && last != anchorPc && last != 6) c += 8;
    /* Nothing that sounds major: never ending on the major third, never the
     * major third on a strong step, never the tonic's major triad spelled out,
     * and other major triads (III, VI, the Neapolitan) only sparingly. */
    if (last == 4) c += 1000;
    for (unsigned i = 0; i + 2 < 12; ++i) {
        const int a = (semi[i] % 12 + 12) % 12, b = (semi[i + 1] % 12 + 12) % 12, d = (semi[i + 2] % 12 + 12) % 12;
        if (a == b || b == d || a == d) continue;
        for (unsigned r = 0; r < 3; ++r) {
            const int root = r == 0 ? a : r == 1 ? b : d;
            const unsigned set = 1u << a | 1u << b | 1u << d;
            const unsigned triad = 1u << root | 1u << (root + 4) % 12 | 1u << (root + 7) % 12;
            if (set == triad) c += root == 0 ? 1000 : 25;
        }
    }
    if (other) {
        unsigned b2 = 0, tt = 0, m7 = 0;
        for (unsigned i = 0; i < 12; i += cellLen) {
            const unsigned v = (unsigned)iabs(semi[i] - other[i]) % 12;
            if (v == 4 || v == 9) c += 3;
            if ((semi[i] - other[i]) % 12 == 4 || (other[i] - semi[i]) % 12 == 4) c += 12;   /* a major third against the other line */
            if (v == 1 || v == 11) {
                if (i == 0) c += 30;
                else if (v == 1 ? b2++ : m7++) c += 20;
            }
            if (v == 6 && tt++) c += 20;
            if (v == 11 && !((scaleFlags & HasMajor7) && (scaleFlags & HasMinor3))) c += 20;
        }
    }
    /* No major third on a strong step. */
    for (unsigned i = 0; i < 12; i += cellLen)
        if ((semi[i] % 12 + 12) % 12 == 4) c += 1000;
    return c;
}

static uint16_t euclid12(unsigned k, unsigned rot)
{
    uint16_t m = 0;
    for (unsigned i = 0; i < 12; ++i)
        if ((i * k) % 12 < k) m |= (uint16_t)(1u << ((i + rot) % 12));
    return m;
}

static uint16_t rotateToStart(uint16_t m, uint32_t *r)
{
    /* A rotation with step 0 on. */
    for (unsigned tries = 0; tries < 12; ++tries) {
        const unsigned rot = rnd(r) % 12;
        const uint16_t x = (uint16_t)(((m << rot) | (m >> (12 - rot))) & 0xFFF);
        if (x & 1) return x;
    }
    return (uint16_t)(m | 1);
}

/* The pattern generator's styles (PatternGen.h). */
enum { StyleNoise, StyleTechno, StyleBreakbeat, StyleBreakcore, StyleIdm, StyleCount };

static uint16_t suggestSteps(uint32_t *r, bool bass, unsigned tpl, int style, unsigned cellLen)
{
    uint16_t m;
    if (bass) {
        switch (tpl) {
        case BPedal:
        case BTritone: {
            static const uint16_t c[3] = {0x249, 0x529, 0x0C3};
            m = c[rnd(r) % 3];
            break;
        }
        case BJaws: {
            static const uint16_t c[3] = {0xAD5, 0xDDD, 0xFFF};
            m = c[rnd(r) % 3];
            break;
        }
        case BLament: m = (rnd(r) & 1) ? 0x249 : 0x111; break;
        case BCarpenter: m = (rnd(r) & 1) ? 0x549 : 0x529; break;
        default: m = euclid12(3 + rnd(r) % 3, 0); break;
        }
        if (style == StyleBreakcore && m != 0xFFF) m |= euclid12(5, 0);
    } else {
        static const uint8_t ks[StyleCount][3] = {{5, 5, 7}, {5, 7, 7}, {5, 7, 9}, {7, 9, 7}, {7, 5, 9}};
        m = tpl == 2 ? ((rnd(r) % 3) ? euclid12((rnd(r) & 1) ? 7 : 9, 0) : 0xFFF)
                     : euclid12(ks[style][rnd(r) % 3], 0);
    }
    for (unsigned tries = 0; tries < 12; ++tries) {
        const uint16_t x = m == 0xFFF ? m : rotateToStart(m, r);
        if (bass) return (uint16_t)(x | 1);
        /* Leave at least one bass cell start for the bass. */
        bool offStart = false;
        for (unsigned i = cellLen; i < 12; i += cellLen) offStart |= !(x & (1u << i));
        if (offStart || x == 0xFFF) return (uint16_t)(x | 1);
    }
    return (uint16_t)(m | 1);
}

uint16_t pocket_drums_new_motif(unsigned track, uint32_t seed, int style, uint16_t *division)
{
    if (track != 4 && track != 5) return 0;
    uint32_t rng = seed * 2654435761u + 0x5EED51D1u;
    if (style < 0 || style >= StyleCount) style = (int)(rnd(&rng) % StyleCount);
    const bool bass = track == 4;
    /* As the ZX: 32 ticks a step fits 12 triplet eighths in a bar, 24 is
     * sixteenths over a 3/4 phrase, 48 eighths, 16 triplet sixteenths. */
    static const uint16_t bassDivisions[StyleCount][3] = {
        {48, 24, 32}, {24, 32, 24}, {32, 24, 32}, {24, 16, 24}, {24, 32, 16}};
    static const uint16_t leadDivisions[StyleCount][3] = {
        {24, 32, 24}, {32, 24, 32}, {24, 32, 24}, {16, 24, 16}, {32, 16, 24}};
    const uint16_t d = (bass ? bassDivisions : leadDivisions)[style][rnd(&rng) % 3];
    const unsigned cellLen = (d == 32 || d == 16) ? 3 : 4;
    const int8_t *otherDegrees = motif[bass ? 1 : 0];
    int8_t otherSemi[12];
    for (unsigned i = 0; i < 12; ++i) otherSemi[i] = (int8_t)(deg2semi(otherDegrees[i]) + (bass ? 24 : -24));
    const uint8_t *w = templateWeights[scaleFamily()] + (bass ? 0 : 6);
    unsigned best = ~0u;
    uint16_t bestSteps = 1;
    int8_t bestDeg[12];
    memcpy(bestDeg, motif[track - 4], 12);
    for (unsigned cand = 0; cand < 24; ++cand) {
        const unsigned t = pickWeighted(&rng, w, 6);
        const uint16_t steps = suggestSteps(&rng, bass, t, style, cellLen);
        int8_t deg[12], semi[12];
        fillTemplate(&rng, deg, bass ? &bassTemplates[t] : &leadTemplates[t], cellLen, bass, 1 + (rnd(&rng) & 1));
        for (unsigned i = 0; i < 12; ++i) semi[i] = (int8_t)deg2semi(deg[i]);
        const bool pedal = bass && (t == BPedal || t == BJaws || t == BTritone);
        unsigned c = costLine(semi, steps, cellLen, bass, otherSemi, pedal);
        /* The bass must not open on the flat two. */
        if (bass && (semi[0] % 12 + 12) % 12 == 1) c += 40;
        if (c < best) {
            best = c;
            memcpy(bestDeg, deg, 12);
            bestSteps = steps;
        }
    }
    /* And to be sure: a major third left on any step that can fall strong
     * (every third and fourth) or on the last step falls a degree, to the flat
     * two or the minor third. Elsewhere it only passes. */
    for (unsigned i = 0; i < 12; ++i)
        if ((deg2semi(bestDeg[i]) % 12 + 12) % 12 == 4 && (i % 3 == 0 || i % 4 == 0 || i == 11)) --bestDeg[i];
    memcpy(motif[track - 4], bestDeg, 12);
    /* An open end pulls back into step 0: play it. */
    const int last = (deg2semi(bestDeg[11]) % 12 + 12) % 12;
    if (__builtin_popcount(bestSteps) >= 5 && (last == 1 || last == anchorPc)) bestSteps |= 1u << 11;
    if (division) *division = d;
    return bestSteps;
}

static void drawScaleFrom(uint32_t seed)
{
    uint32_t rng = seed ? seed : 1u;
    uint8_t w[ScaleCount];
    for (unsigned i = 0; i < ScaleCount; ++i) w[i] = scales[i].weight;
    scaleIndex = (uint8_t)pickWeighted(&rng, w, ScaleCount);
    loadScale(scaleIndex);
    scaleRoot = (uint8_t)(rnd(&rng) % 12);
    memset(motif, 0, sizeof(motif));
    pocket_drums_new_motif(4, rnd(&rng), -1, NULL);
    pocket_drums_new_motif(5, rnd(&rng), -1, NULL);
}

void pocket_drums_draw_scale(uint32_t seed, bool onlyIfUnheard)
{
    if (onlyIfUnheard && melodicPlayed) return;
    drawScaleFrom(seed);
}

unsigned pocket_drums_scale(void) { return scaleIndex << 4 | scaleRoot; }
