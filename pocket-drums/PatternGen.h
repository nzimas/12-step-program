#pragma once
// SPDX-License-Identifier: GPL-3.0-only
//
// Pattern generator: a whole new pattern on all six tracks, in one of five
// styles. Everything fits the 12-step sequencer.
//
// Rhythmic noise and industrial techno: the kick and snare hold a 4/4 bar in
// quarters, and the noise and metal loops run their own lengths against it.
//
// Breakbeat, breakcore and IDM are built the way the music is (researched
// for build 3; build 1's versions were scrapped): a fixed 4/4 skeleton from
// a documented break (Amen, Apache, Funky Drummer, "The Big Beat"), written
// in 16ths on 8th-note tracks (a step for the odd 16ths, a late step for the
// even ones), every track on the bar, a second bar or a fourth-bar
// turnaround as the break has it, sparse single accents, and the edits kept
// to the fills at phrase ends. At most one track runs off the bar, in IDM.
//
// Tracks: 0 kick, 1 snare, 2 hat, 3 metal, 4 circuit, 5 impact.

#include <stdint.h>
#include "Sequencer.h"

namespace patterngen {

enum Style : uint8_t { RhythmicNoise, IndustrialTechno, Breakbeat, Breakcore, Idm, Styles };

struct Track {
    uint16_t steps, late, division;   // late: hits half a step after the step
    uint8_t length;
    uint8_t variant;                  // Sequencer::Variant*
    uint16_t variantSteps, variantLate;
};

struct Pattern {
    Track tracks[Sequencer::trackCount];
    uint8_t fills, style;
};

class Draw {
public:
    explicit Draw(uint32_t seed) : state(seed ? seed : 1u) {}
    uint32_t word() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    unsigned below(unsigned count) { return word() % count; }
    unsigned between(unsigned low, unsigned high) { return low + below(high - low + 1); }
    bool chance(unsigned percent) { return below(100) < percent; }
    template <unsigned N> unsigned pick(const unsigned (&values)[N]) { return values[below(N)]; }

private:
    uint32_t state;
};

// k hits spread as evenly as possible over n steps, turned by rotate.
inline uint16_t euclid(unsigned k, unsigned n, unsigned rotate) {
    uint16_t steps = 0;
    for (unsigned i = 0; i < n; ++i)
        if (((i + rotate) * k) % n < k) steps |= uint16_t(1u << i);
    return steps;
}

inline uint16_t bits(unsigned a, int b = -1, int c = -1, int d = -1) {
    uint16_t out = uint16_t(1u << a);
    if (b >= 0) out |= uint16_t(1u << b);
    if (c >= 0) out |= uint16_t(1u << c);
    if (d >= 0) out |= uint16_t(1u << d);
    return out;
}

// One of the steps that are set, for a ratchet.
inline uint16_t oneOf(Draw &draw, uint16_t steps) {
    unsigned count = unsigned(__builtin_popcount(steps));
    if (!count) return 0;
    unsigned index = draw.below(count);
    for (; index; --index) steps &= uint16_t(steps - 1);
    return uint16_t(steps & -steps);
}

inline Track off() { return {0, 0, 24, 12, 0, 0, 0}; }

// The sixteenth for a style at a tempo: half-time where a style would run
// too fast, double-time where it would drag. The tempo itself never changes.
inline unsigned sixteenth(Style style, unsigned tempoTenths) {
    (void)style;
    return tempoTenths >= 1650 ? 48 : 24;
}

// A bar of 16ths, "x" for a hit, as an 8th-note track: odd 16ths are steps,
// even ones late steps. Positions past the string are rests.
struct Grid {
    uint16_t steps, late;
};
inline Grid grid(const char *g) {
    Grid out = {0, 0};
    for (unsigned i = 0; i < 16 && g[i]; ++i)
        if (g[i] == 'x') {
            if (i & 1) out.late |= uint16_t(1u << (i / 2));
            else out.steps |= uint16_t(1u << (i / 2));
        }
    return out;
}
inline Track bar(const char *g) {
    const Grid b = grid(g);
    return {b.steps, b.late, 48, 8, 0, 0, 0};
}
inline void vary(Track &t, uint8_t mode, const char *g) {
    const Grid b = grid(g);
    t.variant = mode;
    t.variantSteps = b.steps;
    t.variantLate = b.late;
}
// Some of a grid's hits, each kept with a chance: for ghost notes.
inline const char *some(Draw &draw, const char *g, unsigned percent, char *buffer) {
    bool ended = false;
    for (unsigned i = 0; i < 16; ++i) {
        if (!g[i]) ended = true;
        buffer[i] = !ended && g[i] == 'x' && draw.chance(percent) ? 'x' : '.';
    }
    buffer[16] = 0;
    return buffer;
}
inline const char *join(const char *a, const char *b, char *buffer) {
    for (unsigned i = 0; i < 16; ++i) buffer[i] = (a[i] == 'x' || b[i] == 'x') ? 'x' : '.';
    buffer[16] = 0;
    return buffer;
}

// The documented breaks, as 16-step bars (break grid sheet and the Amen,
// Funky Drummer sources in the build 3 research). Core hits always play;
// ghosts are drawn; a variant bar comes every second or fourth bar.
struct Break {
    const char *kick, *snare, *ghosts;
    uint8_t variant;
    const char *variantKick, *variantSnare;
};
static const Break breaks[] = {
    // Amen, bars 1-2 with the bar-4 turnaround.
    {"x.x.......xx....", "....x.......x...", ".......x.x.....x", Sequencer::VariantFourthBars,
     "..xx......x.....", ".x..x..x.x....x."},
    // The 168 BPM break from the round 3 audition, as liked.
    {"x.........x.....", "....x.......x...", "", Sequencer::VariantEvenBars,
     "x.x........x....", "....x....x..x.x."},
    // Apache, with the later parts' kick on 3 on even bars.
    {"x.........x.....", "....x.......x...", ".........x.....x", Sequencer::VariantEvenBars,
     "x.x.......x.....", "....x....x..x..x"},
    // Funky Drummer.
    {"x.x...x...x..x..", "....x.......x...", ".......x.x.x...x", Sequencer::VariantNone, "", ""},
    // "The Big Beat".
    {"x..x..x.x.......", "....x.......x...", "", Sequencer::VariantNone, "", ""},
};
enum { Amen, Liked, Apache, FunkyDrummer, BigBeat, Breaks };

// One sparse accent on the bar for the metal, circuit or impact track.
inline Track accent(Draw &draw, const char *const *choices, unsigned count) {
    return bar(choices[draw.below(count)]);
}
// Once every four bars, on the downbeat: crashes.
inline Track everyFourBars() { return {1, 0, 192, 8, 0, 0, 0}; }

inline Pattern generate(uint32_t seed, unsigned tempoTenths, int forcedStyle = -1) {
    Draw draw(seed * 2654435761u + 0x9E3779B9u);
    Pattern p;
    p.style = uint8_t(forcedStyle >= 0 && forcedStyle < Styles ? forcedStyle : draw.below(Styles));
    const Style style = Style(p.style);
    const unsigned s = sixteenth(style, tempoTenths), e = 2 * s, q = 4 * s;
    Track &kick = p.tracks[0], &snare = p.tracks[1], &hat = p.tracks[2];
    Track &metal = p.tracks[3], &circuit = p.tracks[4], &impact = p.tracks[5];
    for (auto &t : p.tracks) t = off();
    using F = Sequencer;
    switch (style) {
    case RhythmicNoise: {
        // A heavy pulse, with noise loops grinding against it.
        kick = draw.chance(60) ? Track{0xF, 0, uint16_t(q), 4} : Track{bits(0, 2), 0, uint16_t(q), 4};
        snare = draw.chance(50) ? Track{bits(2), 0, uint16_t(q), 4} : Track{bits(1, 3), 0, uint16_t(q), 4};
        hat = draw.chance(50) ? Track{bits(0), 0, uint16_t(s), 3} : Track{euclid(3, 8, draw.below(8)), 0, uint16_t(s), 8};
        metal = {euclid(5, 12, draw.below(12)), 0, uint16_t(s), 12};
        circuit = {euclid(3, 8, draw.below(8)), 0, uint16_t(s), 8};
        if (draw.chance(25)) circuit.late = oneOf(draw, circuit.steps);
        if (draw.chance(60)) impact = {bits(0), 0, uint16_t(e), 6};
        p.fills = (1u << F::FillBreak) | (1u << F::FillStutter) | F::fillEightBars;
        break;
    }
    case Breakbeat:
    case Breakcore: {
        char a[17], b[17];
        const unsigned which = style == Breakcore ? (draw.chance(60) ? Amen : Liked) : draw.below(Breaks);
        const Break &br = breaks[which];
        kick = bar(br.kick);
        snare = bar(join(br.snare, some(draw, br.ghosts, style == Breakcore ? 90 : 60, a), b));
        if (br.variant != Sequencer::VariantNone) {
            vary(kick, br.variant, br.variantKick);
            vary(snare, br.variant, br.variantSnare);
        }
        if (style == Breakcore) {
            // The break at full tilt: 16th hats, and every second bar a fill.
            hat = draw.chance(50) ? bar("x.x.x.x.x.x.x.x.") : Track{0xFF, 0, 24, 8, 0, 0, 0};
            if (draw.chance(35)) kick = {0xF, 0, 96, 4, 0, 0, 0};   // gabber kick under the break
            metal = everyFourBars();
            static const char *const hits[] = {"...............x", ".............x..", "..............x."};
            if (draw.chance(70)) impact = accent(draw, hits, 3);
            static const char *const noise[] = {"......x.........", "..............x.", "..........x....."};
            if (draw.chance(50)) circuit = accent(draw, noise, 3);
            p.fills = (1u << F::FillRoll) | (1u << F::FillDoubleRoll) | (1u << F::FillStutter) | F::fillTwoBars;
            if (draw.chance(40)) p.fills |= F::fillTwoBeats;
        } else {
            static const char *const hats[] = {"x.x.x.x.x.x.x.x.", "..x...x...x...x.", "x.x.x.x.x.x.x.x."};
            hat = which == FunkyDrummer ? Track{0x7F, 0, 24, 8, 0, 0, 0} : bar(hats[draw.below(3)]);
            static const char *const metals[] = {".......x........", "...............x", ".............x.."};
            if (which == FunkyDrummer) metal = bar(".......x.....x..");   // its open hats
            else metal = draw.chance(50) ? everyFourBars() : accent(draw, metals, 3);
            static const char *const perc[] = {"....x..x.x..x..x", "..............x.", "......x........."};
            if (draw.chance(55)) circuit = accent(draw, perc, which == Apache ? 1 : 3);   // Apache: its bongos
            static const char *const hits[] = {"...............x", "x..............."};
            if (draw.chance(50)) impact = accent(draw, hits, 2);
            p.fills = (1u << F::FillRoll) | (1u << F::FillCascade) | (1u << F::FillBreak);
        }
        break;
    }
    case Idm: {
        // A steady 4/4 skeleton; the oddness in one place only.
        static const char *const kicks[] = {"x.........x.....", "x.......x...x...", "x.........x...x."};
        const unsigned kind = draw.below(4);
        kick = bar(kicks[kind == 1 ? 1 : kind == 3 ? 2 : 0]);
        snare = bar("....x.......x...");
        switch (kind) {
        case 0: { // drill'n'bass: 16th hats with up to two 32nd ratchets, rushes in the fills
            hat = {0xFF, 0, 24, 8, 0, 0, 0};
            hat.late = oneOf(draw, hat.steps);
            if (draw.chance(50)) hat.late |= oneOf(draw, hat.steps);
            impact = bar("...x...x...x...x");   // ghost layer
            if (draw.chance(50)) impact = bar(".......x.......x");
            p.fills = (1u << F::FillDoubleRoll) | (1u << F::FillCascade) | F::fillTwoBars;
            break;
        }
        case 1: { // Autechre: a rule, not a dice roll. One loop turns a step every four bars.
            hat = bar("..x...x...x...x.");
            circuit = {euclid(draw.between(3, 5), 12, draw.below(12)), 0, 24, 12, Sequencer::VariantRotate, 0, 0};
            metal = everyFourBars();
            p.fills = (1u << F::FillStutter) | F::fillEightBars;
            break;
        }
        case 2: { // Boards of Canada: plain, nothing odd.
            hat = bar("x.x.x.x.x.x.x.x.");
            if (draw.chance(40)) impact = bar("...............x");
            p.fills = (1u << F::FillBreak) | F::fillEightBars;
            break;
        }
        default: { // mu-Ziq / Plaid: one melodic-percussive line in three against four.
            hat = draw.chance(50) ? bar("x.x.x.x.x.x.x.x.") : bar("..x...x...x...x.");
            if (draw.chance(50)) metal = {euclid(draw.between(4, 6), 12, draw.below(12)), 0, 16, 12, 0, 0, 0};
            else circuit = {euclid(draw.between(4, 6), 12, draw.below(12)), 0, 24, 12, 0, 0, 0};
            static const char *const hits[] = {"............x...", "...............x"};
            if (draw.chance(50)) impact = accent(draw, hits, 2);
            p.fills = (1u << F::FillCascade) | (1u << F::FillRoll) | F::fillEightBars;
            break;
        }
        }
        break;
    }
    default: { // IndustrialTechno
        kick = {0xF, 0, uint16_t(q), 4};
        hat = {bits(2), 0, uint16_t(s), 4};
        if (draw.chance(30)) hat.steps |= bits(3);
        if (draw.chance(10)) hat.late = bits(2);
        if (draw.chance(65)) snare = {bits(1, 3), 0, uint16_t(q), 4};
        else snare = {bits(3), 0, uint16_t(q), 8};
        metal = {euclid(draw.between(4, 5), 12, draw.below(12)), 0, uint16_t(s), 12};
        if (draw.chance(70)) {
            const unsigned n = draw.chance(50) ? 7 : 12;
            circuit = {euclid(n == 7 ? 3 : 5, n, draw.below(n)), 0, uint16_t(s), uint8_t(n)};
        }
        if (draw.chance(60)) impact = {bits(0), 0, uint16_t(q), 8};
        p.fills = (1u << F::FillBreak) | (1u << F::FillRoll) | F::fillEightBars;
        break;
    }
    }
    return p;
}

// The anchors' parts as a bar of 16ths (bit i: 16th i), if they are one: a
// one-bar loop whose hits all fall on 16ths. A variant bar is left as it is.
inline bool toSixteenths(const Track &t, unsigned s, uint16_t &out) {
    if (!s || t.division % s || unsigned(t.length) * t.division != 16u * s) return false;
    const unsigned per = t.division / s;
    out = 0;
    for (unsigned i = 0; i < t.length; ++i) {
        if (t.steps & (1u << i)) out |= uint16_t(1u << (i * per));
        if (t.late & (1u << i)) {
            if (per != 2) return false;
            out |= uint16_t(1u << (i * per + 1));
        }
    }
    return true;
}
inline Track fromSixteenths(uint16_t g, unsigned s) {
    Track t = {0, 0, uint16_t(2 * s), 8, 0, 0, 0};
    for (unsigned i = 0; i < 16; ++i)
        if (g & (1u << i)) {
            if (i & 1) t.late |= uint16_t(1u << (i / 2));
            else t.steps |= uint16_t(1u << (i / 2));
        }
    return t;
}
// A step drawn from the candidates (bit i: 16th i) that is not set yet.
inline uint16_t addOne(Draw &draw, uint16_t bar, uint16_t candidates) {
    return uint16_t(bar | oneOf(draw, uint16_t(candidates & ~bar)));
}

// The kick and snare vary around the style's part: the downbeat and the
// backbeats stay, the kick gains or loses a syncopated hit or two where the
// style puts them, the snare gains ghosts, pickups and flams.
inline Track embellish(Draw &draw, const Track &t, unsigned track, unsigned style, unsigned s) {
    uint16_t bar;
    if (!toSixteenths(t, s, bar) || draw.chance(20)) return t;
    if (track == 0) {
        static const uint16_t places[Styles] = {
            0xCCCC & ~0x1111u,   // rhythmic noise: the 16ths after each beat's 8th
            0xCCCC & ~0x1111u,   // industrial techno
            0x6EEC & ~0x1011u,   // breakbeat: anywhere but the backbeats
            0xEEEE & ~0x1010u,   // breakcore
            0xEEC8 & ~0x1010u,   // IDM: late in the beat
        };
        const unsigned adds = style == Breakcore ? draw.between(1, 3) : draw.between(1, 2);
        for (unsigned i = 0; i < adds; ++i) bar = addOne(draw, bar, places[style]);
        // Now and then one hit that is not the downbeat drops out.
        if (draw.chance(style == IndustrialTechno ? 15 : 35)) bar &= uint16_t(~oneOf(draw, uint16_t(bar & ~1u)));
    } else {
        const unsigned ghosts = draw.between(1, 3);
        for (unsigned i = 0; i < ghosts; ++i) bar = addOne(draw, bar, draw.chance(60) ? 0xA280 : 0xAAAA);  // 7, 9, 13, 15 most
        if (draw.chance(30)) bar = addOne(draw, bar, 0x0808);   // a flam before a backbeat
        if (draw.chance(25)) bar = addOne(draw, bar, 0x4000);   // a pickup into the next bar
    }
    Track out = fromSixteenths(bar, s);
    out.variant = t.variant;
    out.variantSteps = t.variantSteps;
    out.variantLate = t.variantLate;
    return out;
}

inline bool samePart(const Track &a, const Track &b) {
    return a.steps == b.steps && a.late == b.late && a.length == b.length && a.division == b.division &&
           a.variant == b.variant && (!a.variant || (a.variantSteps == b.variantSteps && a.variantLate == b.variantLate));
}

// A phrase: one track's part, drawn from a style's whole pattern, with more
// room in its length than the pattern generator gives. The anchors keep the
// bar (the kick everywhere, the snare but in rhythmic noise) and vary around
// the style's part; every other track may also take its own loop length, as
// the style allows:
//   rhythmic noise, industrial techno: 5 to 12 steps of 16ths;
//   IDM: an odd length (5, 7, 9, 11), or 12 (three against four);
//   breakbeat, breakcore: 12 sixteenths (a bar of 3/4 over the 4/4) or 6.
// A track the style leaves off draws again, up to eight times.
inline Track phraseOnce(uint32_t seed, unsigned tempoTenths, unsigned track, int style) {
    Draw draw(seed ^ 0x5BD1E995u);
    Pattern p = generate(seed, tempoTenths, style);
    for (unsigned attempt = 0; attempt < 8 && !(p.tracks[track].steps | p.tracks[track].late); ++attempt)
        p = generate(draw.word(), tempoTenths, p.style);
    Track t = p.tracks[track];
    const unsigned hits = unsigned(__builtin_popcount(t.steps | t.late));
    const bool anchor = track == 0 || (track == 1 && p.style != RhythmicNoise);
    if (!hits) {
        // Still nothing: a sparse loop of 16ths.
        const unsigned n = draw.between(5, 12);
        return {euclid(draw.between(2, 4), n, draw.below(n)), 0, 24, uint8_t(n), 0, 0, 0};
    }
    if (anchor) return embellish(draw, t, track, p.style, sixteenth(Style(p.style), tempoTenths));
    if (!draw.chance(50)) return t;
    unsigned length;
    switch (p.style) {
    case RhythmicNoise:
    case IndustrialTechno: length = draw.between(5, 12); break;
    case Idm: { static const unsigned odd[] = {5, 7, 9, 11, 12}; length = draw.pick(odd); break; }
    default: length = draw.chance(70) ? 12 : 6; break;
    }
    // About the same hits per beat in the new loop, spread evenly; any
    // special steps go with the old grid.
    const unsigned span = unsigned(t.length) * t.division;
    unsigned k = (hits * length * 24u + span / 2) / (span ? span : 1);
    if (k < 1) k = 1;
    if (k > length - 1) k = length - 1;
    Track out = {euclid(k, length, draw.below(length)), 0, 24, uint8_t(length), 0, 0, 0};
    if (p.style == Idm && track == 3 && draw.chance(50)) out.division = 16;   // triplets
    if ((p.style == Breakcore || p.style == Idm) && draw.chance(30)) out.late = oneOf(draw, out.steps);
    return out;
}

// A phrase that is not the part the track already plays.
inline Track phrase(uint32_t seed, unsigned tempoTenths, unsigned track, int style, const Track *current = nullptr) {
    Track t = phraseOnce(seed, tempoTenths, track, style);
    Draw draw(seed ^ 0x2545F491u);
    for (unsigned attempt = 0; current && samePart(t, *current) && attempt < 12; ++attempt)
        t = phraseOnce(draw.word(), tempoTenths, track, style);
    return t;
}

inline void applyTrack(Sequencer &sequencer, unsigned index, const Track &t) {
    sequencer.setPattern(index, t.steps, t.length, t.division);
    sequencer.setLate(index, t.late);
    sequencer.setVariant(index, t.variant, t.variantSteps, t.variantLate);
}

inline void apply(Sequencer &sequencer, const Pattern &p, uint32_t seed) {
    for (unsigned i = 0; i < Sequencer::trackCount; ++i) {
        const Track &t = p.tracks[i];
        sequencer.setPattern(i, t.steps, t.length, t.division);
        sequencer.setLate(i, t.late);
        sequencer.setVariant(i, t.variant, t.variantSteps, t.variantLate);
    }
    sequencer.setFills(p.fills, seed);
}

} // namespace patterngen
