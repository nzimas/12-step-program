#pragma once

#include <stdint.h>

class Sequencer {
public:
    static constexpr unsigned trackCount = 6;
    static constexpr unsigned stepCount = 12;
    static constexpr unsigned ticksPerQuarter = 96;
    static constexpr unsigned defaultStepTicks = ticksPerQuarter / 4;

    struct Track {
        uint16_t steps = 0;
        uint16_t division = defaultStepTicks;
        uint8_t length = stepCount;
        uint8_t step = 0;
        uint16_t remaining = defaultStepTicks;
        // Late steps hit half a step after the step: on a step that is set
        // as well, that is a ratchet; alone, it reaches the in-between 16th
        // of an 8th-note loop.
        uint16_t late = 0;
        uint16_t lateLeft = 0;      // ticks to a pending late hit
        // A second set of steps played on some bars: every second bar, every
        // fourth bar (a turnaround), or the loop turned one step every four bars.
        uint16_t variantSteps = 0, variantLate = 0;
        uint8_t variant = VariantNone;
    };
    enum : uint8_t { VariantNone, VariantEvenBars, VariantFourthBars, VariantRotate, Variants };

    // Fills, set by the pattern generator. Bits 0-4: the fill styles allowed
    // (FillRoll and on); bit 5: a fill may take two beats instead of one;
    // bit 6: a fill every 8 bars instead of every 4; bit 7: every 2 bars.
    // Zero: no fills.
    enum : uint8_t { FillRoll, FillDoubleRoll, FillStutter, FillCascade, FillBreak, FillStyles };
    static constexpr uint8_t fillTwoBeats = 1u << 5, fillEightBars = 1u << 6, fillTwoBars = 1u << 7;
    uint8_t fillCode() const { return fills; }
    void setFills(uint8_t code, uint32_t seed = 1) {
        fills = code;
        fillRandom = seed | 1u;
        fillActive = false;
    }
    bool setLate(unsigned index, uint16_t mask) {
        if (index >= trackCount) return false;
        tracks[index].late = uint16_t(mask & ((1u << stepCount) - 1u));
        return true;
    }
    bool setVariant(unsigned index, unsigned mode, uint16_t steps, uint16_t late) {
        if (index >= trackCount || mode >= Variants) return false;
        Track &state = tracks[index];
        state.variant = uint8_t(mode);
        state.variantSteps = uint16_t(steps & ((1u << stepCount) - 1u));
        state.variantLate = uint16_t(late & ((1u << stepCount) - 1u));
        return true;
    }

    const Track &track(unsigned index) const { return tracks[index]; }
    bool running() const { return playing; }
    bool shuffling() const { return shuffleHeld; }

    // The shuffle phrases with the longest programmed loop, the bar. Each
    // pass of the bar splits into groups of two to four of its steps, and the
    // tracks trade material at group starts. Most passes end in a fill or a
    // break on the bar's own grid, and the next pass lands on its first step.
    void setShuffle(bool held, uint32_t seed = 0) {
        if (held == shuffleHeld) return;
        shuffleHeld = held;
        shuffleRandom = seed | 1u;
        inWindow = false;
        landing = false;
        flamTicks = 0;
        if (held) {
            chooseReference();
            drawPass(tracks[refTrack].step);
        }
    }

    bool toggleStep(unsigned index, unsigned step) {
        if (index >= trackCount || step >= stepCount) return false;
        if (step >= tracks[index].length) return false;
        // A plain step toggles on every bar, the variant bars included. A
        // special step (late, a ratchet, or one that plays only on some bars)
        // is cleared whole: every tap leaves the pad plain on or plain off.
        Track &t = tracks[index];
        const uint16_t bit = uint16_t(1u << step);
        if (specialStep(index, step)) {
            t.steps &= uint16_t(~bit);
            t.late &= uint16_t(~bit);
            t.variantSteps &= uint16_t(~bit);
            t.variantLate &= uint16_t(~bit);
        } else if (t.steps & bit) {
            t.steps &= uint16_t(~bit);
            t.variantSteps &= uint16_t(~bit);
        } else {
            t.steps |= bit;
            t.variantSteps |= bit;
        }
        return true;
    }

    // The step a track's latest hit came from (its late hit's too), for per-step changes.
    unsigned firedStep(unsigned index) const { return index < trackCount ? firedSteps[index] : 0; }

    // A step that does more than play once on every bar: shown dimmer in step view.
    bool specialStep(unsigned index, unsigned step) const {
        if (index >= trackCount || step >= stepCount) return false;
        const Track &t = tracks[index];
        const uint16_t bit = uint16_t(1u << step);
        if (t.late & bit) return true;
        if (t.variant == VariantEvenBars || t.variant == VariantFourthBars)
            return ((t.steps ^ t.variantSteps) | t.variantLate) & bit;
        return false;
    }
    // Something plays on this step on some bar.
    bool stepUsed(unsigned index, unsigned step) const {
        if (index >= trackCount || step >= stepCount) return false;
        const Track &t = tracks[index];
        const bool variantBars = t.variant == VariantEvenBars || t.variant == VariantFourthBars;
        return ((t.steps | t.late | (variantBars ? t.variantSteps | t.variantLate : 0)) >> step) & 1u;
    }

    bool setLength(unsigned index, unsigned length) {
        if (index >= trackCount || length == 0 || length > stepCount) return false;
        Track &state = tracks[index];
        const unsigned oldLength = state.length;
        if (length == oldLength) return true;
        uint16_t steps = 0;
        for (unsigned step = 0; step < oldLength; ++step) {
            if (state.steps & (1u << step))
                steps |= uint16_t(1u << scaleStep(step, oldLength, length));
        }
        state.steps = steps;
        state.length = uint8_t(length);
        realign(index);
        // Late steps and bar variants don't survive the rescale.
        state.late = 0;
        state.variant = VariantNone;
        return true;
    }

    // Set a length by hand. Steps keep their positions: steps past the new end
    // stay stored and play again when the loop is lengthened.
    bool setLengthKeepingSteps(unsigned index, unsigned length) {
        if (index >= trackCount || length == 0 || length > stepCount) return false;
        Track &state = tracks[index];
        state.length = uint8_t(length);
        realign(index);
        return true;
    }

    // One division is the number of shared clock ticks between steps.
    // 24 = 16th note, 16 = 16th-note triplet, 48 = eighth note.
    bool setDivision(unsigned index, unsigned ticks) {
        if (index >= trackCount || ticks == 0 || ticks > 4 * ticksPerQuarter) return false;
        tracks[index].division = uint16_t(ticks);
        realign(index);
        return true;
    }

    // Replace a track's pattern. A running track takes the place it would have
    // had if the pattern had been playing since start, so it stays on the beat
    // and in step with every other track.
    bool setPattern(unsigned index, uint16_t steps, unsigned length, unsigned division) {
        if (index >= trackCount || length == 0 || length > stepCount) return false;
        if (division == 0 || division > 4 * ticksPerQuarter) return false;
        Track &state = tracks[index];
        // Steps past the loop end stay stored, as with a length set by hand.
        state.steps = uint16_t(steps & ((1u << stepCount) - 1u));
        state.length = uint8_t(length);
        state.division = uint16_t(division);
        realign(index);
        return true;
    }

    uint8_t start() {
        playing = true;
        elapsed = 0;
        clock = 0;
        bar = 0;
        barTick = 0;
        fillActive = false;
        fillWindow = ticksPerQuarter;
        for (auto &state : tracks) {
            state.step = 0;
            state.remaining = state.division;
            state.lateLeft = 0;
        }
        if (shuffleHeld) {
            chooseReference();
            inWindow = landing = false;
            flamTicks = 0;
            drawPass(0);
        }
        uint8_t hits = 0;
        for (unsigned index = 0; index < trackCount; ++index) hits |= hit(index);
        return hits;
    }

    void stop() {
        playing = false;
    }

    // Advance exactly one shared clock tick. Each set bit triggers one track.
    uint8_t tick() {
        if (!playing) return 0;
        ++elapsed;
        // The bar clock always runs, over 8 bars from the start, so a pattern
        // drawn while playing fills and varies on the bar.
        if (++clock >= 8u * 4u * ticksPerQuarter) clock = 0;
        if (++barTick >= 4u * ticksPerQuarter) {
            barTick = 0;
            bar = uint8_t((bar + 1) & 7u);
        }
        // Late hits fall due before this tick's steps.
        uint8_t late = 0;
        for (unsigned index = 0; index < trackCount; ++index) {
            Track &state = tracks[index];
            if (state.lateLeft && --state.lateLeft == 0) late |= uint8_t(1u << index);
        }
        const uint8_t played = tickSteps() | late;
        if (!fills) return played;
        if (shuffleHeld) {
            fillActive = false;
            return played;
        }
        return applyFills(played);
    }

private:
    uint8_t tickSteps() {
        // The bar moves first, so a fill knows where it is before the others play.
        const unsigned reference = shuffleHeld ? refTrack : trackCount;
        const bool barStep = reference < trackCount && advance(reference);
        uint8_t extra = 0;
        if (barStep) extra = onBarStep(tracks[reference].step);
        uint8_t hits = 0;
        for (unsigned index = 0; index < trackCount; ++index) {
            const bool stepped = index == reference ? barStep : advance(index);
            if (stepped) hits |= hit(index);
        }
        if (!shuffleHeld) return hits;
        if (inWindow) hits &= uint8_t(~replaced);
        hits |= extra;
        // No track hits twice within a 32nd note: fills on the bar's grid can
        // fall just before a track's own step. The one flam is the exception.
        uint8_t flam = 0;
        if (flamTicks && --flamTicks == 0) flam = uint8_t(1u << flamTrack);
        for (unsigned index = 0; index < trackCount; ++index) {
            const uint8_t bit = uint8_t(1u << index);
            if (sinceHit[index] < 0xFFFF) ++sinceHit[index];
            if ((hits & bit) && sinceHit[index] < minimumGap) hits &= uint8_t(~bit);
            hits |= flam & bit;
            if (hits & bit) sinceHit[index] = 0;
        }
        return hits;
    }

private:
    // A track's place follows from the ticks since start alone: step n of a
    // loop falls on tick n * division, as it does from start(). A new length,
    // division or pattern therefore lands on the shared grid, never at an
    // offset left over from what the track played before.
    void realign(unsigned index) {
        if (!playing) return;
        Track &state = tracks[index];
        const uint32_t into = elapsed % state.division;
        state.step = uint8_t((elapsed / state.division) % state.length);
        state.remaining = uint16_t(state.division - into);
        state.lateLeft = 0;
    }

    static unsigned scaleStep(unsigned step, unsigned from, unsigned to) {
        const unsigned scaled = (step * to + from / 2) / from;
        return scaled < to ? scaled : to - 1;
    }

    // A 32nd note, and a flam's spacing: about 18 ms at 138 BPM.
    static constexpr unsigned minimumGap = ticksPerQuarter / 8, flamDelay = 4;
    static constexpr unsigned kickTrack = 0, snareTrack = 1, hatTrack = 2, plateTrack = 3, impactTrack = 5;
    enum : uint8_t { EventNone, EventBuild, EventCascade, EventUnison, EventBreak };

    struct Slice {
        uint8_t source;
        uint8_t rotation;
        uint8_t size;   /* steps in a chopped group; 0 plays the source in order */
        bool reverse;
    };

    unsigned draw(unsigned count) {
        shuffleRandom = shuffleRandom * 1664525u + 1013904223u;
        return (shuffleRandom >> 16) % count;
    }

    bool advance(unsigned index) {
        Track &state = tracks[index];
        if (--state.remaining != 0) return false;
        const unsigned next = state.step + 1;
        state.step = next >= state.length ? 0 : uint8_t(next);
        state.remaining = state.division;
        return true;
    }

    bool programmed(unsigned index) const {
        const Track &t = tracks[index];
        return (t.steps | t.late | (t.variant ? t.variantSteps | t.variantLate : 0)) & ((1u << t.length) - 1u);
    }

    uint8_t programmedTracks() const {
        uint8_t mask = 0;
        for (unsigned i = 0; i < trackCount; ++i)
            if (programmed(i)) mask |= uint8_t(1u << i);
        return mask;
    }

    // The bar is the longest programmed loop; with no pattern, track 1's.
    void chooseReference() {
        unsigned best = 0;
        refTrack = 0;
        for (unsigned i = 0; i < trackCount; ++i) {
            const unsigned ticks = unsigned(tracks[i].length) * tracks[i].division;
            if (programmed(i) && ticks > best) {
                best = ticks;
                refTrack = uint8_t(i);
            }
        }
    }

    // Split a run of steps into groups of two, three and four; bit n marks a
    // group starting at step n. Threes are drawn most often, so groupings
    // like 3+3+2 and 2+3+2 come up as often as square ones.
    uint16_t drawGroups(unsigned length) {
        static constexpr uint8_t sizes[] = {2, 3, 3, 4};
        uint16_t starts = 0;
        unsigned at = 0;
        while (at < length) {
            starts |= uint16_t(1u << at);
            const unsigned left = length - at;
            unsigned size;
            if (left <= 3 || (left == 4 && draw(2))) {
                size = left;
            } else {
                size = sizes[draw(4)];
                if (left - size == 1) size = size == 4 ? 3 : size + 1;
            }
            at += size;
        }
        return starts;
    }

    static unsigned lastStart(uint16_t starts, unsigned below) {
        unsigned found = 0;
        for (unsigned step = 0; step < below; ++step)
            if (starts & (1u << step)) found = step;
        return found;
    }

    // Who plays whose steps until the next group start.
    void drawSlices() {
        uint8_t lanes[trackCount], sources[trackCount];
        unsigned count = 0;
        for (unsigned i = 0; i < trackCount; ++i) {
            slices[i] = {uint8_t(i), 0, 0, false};
            if (programmed(i)) {
                lanes[count] = sources[count] = uint8_t(i);
                ++count;
            }
        }
        if (!count) return;
        for (unsigned i = count - 1; i > 0; --i) {
            const unsigned j = draw(i + 1);
            const uint8_t save = sources[i];
            sources[i] = sources[j];
            sources[j] = save;
        }
        bool identical = true;
        for (unsigned i = 0; i < count; ++i) identical &= lanes[i] == sources[i];
        for (unsigned i = 0; i < count; ++i) {
            const unsigned source = identical ? lanes[(i + 1) % count] : sources[i];
            const bool chop = count == 1 || draw(4) == 0;
            const uint8_t size = uint8_t(chop ? 2 + draw(3) : 0);
            slices[lanes[i]] = {uint8_t(source), uint8_t(chop ? 1 + draw(size - 1) : 0), size, chop && draw(2) != 0};
        }
    }

    // A new pass of the bar: its grouping, its slices and how it ends.
    void drawPass(unsigned from) {
        const unsigned length = tracks[refTrack].length;
        groupStarts = drawGroups(length);
        drawSlices();
        const uint8_t played = programmedTracks();
        const unsigned roll = draw(20);
        event = roll < 9 ? uint8_t(EventBuild + draw(3)) : roll < 13 ? EventBreak : EventNone;
        if (!played || length < 2) event = EventNone;
        // The event takes the last group, sometimes the last two.
        const unsigned last = lastStart(groupStarts, length);
        windowStart = uint8_t(last);
        if (event != EventNone && event != EventBreak && last > 0 && draw(3) == 0)
            windowStart = uint8_t(lastStart(groupStarts, last));
        if (windowStart < from) windowStart = uint8_t(from + 1 < length ? from + 1 : length);
        // Fills use every programmed track but the hat; it carries on or stops.
        fillSet = played & uint8_t(~(1u << hatTrack));
        if (!fillSet) fillSet = played;
        orderCount = 0;
        for (unsigned i = 0; i < trackCount; ++i)
            if (fillSet & (1u << i)) order[orderCount++] = uint8_t(i);
        for (unsigned i = orderCount; i > 1; --i) {
            const unsigned j = draw(i);
            const uint8_t save = order[i - 1];
            order[i - 1] = order[j];
            order[j] = save;
        }
        lead = 0;
        // Unison fills hit together on their own grouping of the window.
        accents = uint16_t(drawGroups(length - windowStart) << windowStart);
        // A break keeps one track going on its own.
        soloTrack = played ? pick(played) : uint8_t(trackCount);
    }

    uint8_t pick(uint8_t mask) {
        unsigned index = draw(unsigned(__builtin_popcount(mask)));
        for (; index; --index) mask &= uint8_t(mask - 1);
        return uint8_t(__builtin_ctz(mask));
    }

    // Runs when the bar reaches a step. Returns the hits the shuffle adds.
    uint8_t onBarStep(unsigned step) {
        uint8_t extra = 0;
        if (step == 0) {
            const bool land = event != EventNone;
            drawPass(0);
            if (land) {
                // Land on the one: kick, and a crash on the impact or plate.
                const uint8_t played = programmedTracks();
                if (played & (1u << kickTrack)) extra |= 1u << kickTrack;
                const unsigned crash = played & (1u << impactTrack) ? impactTrack
                    : played & (1u << plateTrack) ? plateTrack : unsigned(trackCount);
                if (crash < trackCount) {
                    extra |= uint8_t(1u << crash);
                    // Now and then a single flam on the crash, never more.
                    if (draw(3) == 0) {
                        flamTrack = uint8_t(crash);
                        flamTicks = flamDelay + 1;
                    }
                }
            }
        } else if (groupStarts & (1u << step)) {
            drawSlices();
        }
        inWindow = event != EventNone && step >= windowStart;
        replaced = 0;
        if (!inWindow) return extra;
        const unsigned into = step - windowStart, span = tracks[refTrack].length - windowStart;
        switch (event) {
        case EventBuild:
            // Denser toward the one; the hat keeps its shuffled part.
            replaced = fillSet;
            for (unsigned i = 0; i < orderCount; ++i)
                if (draw(100) < 30 + 70 * (into + 1) / span) extra |= uint8_t(1u << order[i]);
            break;
        case EventCascade:
            // Around the kit one track per step, like a run down the toms.
            replaced = programmedTracks();
            extra |= uint8_t(1u << order[lead % orderCount]);
            if (draw(3) != 0) ++lead;
            break;
        case EventUnison:
            // Everything together on the window's own grouping, with the
            // first track of the fill answering in between now and then.
            replaced = programmedTracks();
            if (accents & (1u << step)) extra |= fillSet;
            else if (draw(2)) extra |= uint8_t(1u << order[0]);
            break;
        case EventBreak:
            // Everything stops but one track; sometimes a pickup into the one.
            replaced = programmedTracks() & uint8_t(~(soloTrack < trackCount ? 1u << soloTrack : 0u));
            if (into + 1 == span && draw(2)) extra |= uint8_t(1u << order[0]);
            break;
        }
        return extra;
    }

    uint8_t hit(unsigned index) {
        const auto &destination = tracks[index];
        unsigned step = destination.step;
        unsigned source = index;
        if (shuffleHeld) {
            const auto &slice = slices[index];
            source = slice.source;
            const unsigned length = tracks[source].length;
            step %= length;
            if (slice.size) {
                // Chop within a group of the donor's loop, counted from its first step.
                const unsigned base = step - step % slice.size;
                const unsigned size = length - base < slice.size ? length - base : slice.size;
                unsigned local = step - base;
                if (slice.reverse) local = size - 1 - local;
                step = base + (local + slice.rotation) % size;
            }
        }
        const Track &from = tracks[source];
        uint16_t on = from.steps, late = from.late;
        if ((from.variant == VariantEvenBars && (bar & 1u)) || (from.variant == VariantFourthBars && (bar & 3u) == 3)) {
            on = from.variantSteps;
            late = from.variantLate;
        } else if (from.variant == VariantRotate && from.length) {
            // Autechre-style process: one step further round every four bars.
            step = (step + (bar >> 2)) % from.length;
        }
        firedSteps[index] = uint8_t(step);
        if (late & (1u << step)) {
            const unsigned half = tracks[index].division / 2;
            tracks[index].lateLeft = uint16_t(half < 3 ? 3 : half);
        }
        if (!(on & (1u << step))) return 0;
        return uint8_t(1u << index);
    }

    // Fills on a 4/4 bar of 384 ticks, counted from start: the last beat of
    // every fourth (or eighth) bar, sometimes the last two beats, replaces
    // the pattern with a fill; the next bar lands with the kick and a crash.
    uint8_t applyFills(uint8_t hits) {
        const unsigned period = fillPeriod();
        unsigned position = clock;
        while (position >= period) position -= period;
        const uint8_t programmedMask = programmedTracks();
        if (position == 0) {
            // How long this cycle's fill is, drawn once per cycle.
            fillWindow = uint16_t(((fills & fillTwoBeats) && fillDraw(3) == 0 ? 2u : 1u) * ticksPerQuarter);
            if (fillActive) {
                fillActive = false;
                hits |= programmedMask & uint8_t((1u << kickTrack) | (1u << impactTrack));
            }
            return hits;
        }
        if (!fillActive && position == period - fillWindow) {
            fillActive = true;
            fillStart = uint16_t(position);
            // A style from those the pattern allows.
            uint8_t styles = fills & ((1u << FillStyles) - 1u);
            if (!styles) styles = 1u << FillRoll;
            unsigned index = fillDraw(unsigned(__builtin_popcount(styles)));
            for (; index; --index) styles &= uint8_t(styles - 1);
            fillStyle = uint8_t(__builtin_ctz(styles));
            fillLead = 0;
            fillOrderCount = 0;
            static constexpr uint8_t cascade[] = {snareTrack, impactTrack, plateTrack, 4, kickTrack};
            for (uint8_t track : cascade)
                if (programmedMask & (1u << track)) fillOrder[fillOrderCount++] = track;
        }
        if (!fillActive) return hits;
        const unsigned into = position - fillStart, span = period - fillStart;
        const uint8_t snare = uint8_t(1u << snareTrack), hat = uint8_t(1u << hatTrack);
        const uint8_t circuit = uint8_t(1u << 4), kick = uint8_t(1u << kickTrack);
        uint8_t fill = 0;
        switch (fillStyle) {
        case FillRoll:
            // 32nd notes on the snare, the kick on the first.
            if (into % 12 == 0) fill |= snare;
            if (into == 0) fill |= kick;
            return (hits & hat) | fill;
        case FillDoubleRoll:
            // 32nds, then 64ths for the last half.
            if (into % (into * 2 < span ? 12u : 6u) == 0) fill |= snare;
            if (into == 0) fill |= kick;
            return (hits & hat) | fill;
        case FillStutter:
            // Snare and circuit trade 32nds.
            if (into % 12 == 0) fill |= (into / 12) % 2 ? circuit : snare;
            return (hits & hat) | fill;
        case FillCascade:
            // Around the kit one track per 16th, like a run down the toms.
            if (into % 24 == 0 && fillOrderCount) fill |= uint8_t(1u << fillOrder[fillLead++ % fillOrderCount]);
            return (hits & hat) | fill;
        default:
            // A break: silence, then a snare pickup on the last 16th.
            return into + 24 == span ? snare : 0;
        }
    }

    unsigned fillPeriod() const {
        return 4u * ticksPerQuarter * ((fills & fillTwoBars) ? 2u : (fills & fillEightBars) ? 8u : 4u);
    }

    unsigned fillDraw(unsigned count) {
        fillRandom = fillRandom * 1664525u + 1013904223u;
        return (fillRandom >> 16) % count;
    }

    Track tracks[trackCount];
    bool playing = false;
    bool shuffleHeld = false;
    uint32_t shuffleRandom = 1;
    Slice slices[trackCount] = {};
    uint16_t groupStarts = 1, accents = 0;
    uint8_t refTrack = 0, event = EventNone, windowStart = stepCount, fillSet = 0, replaced = 0;
    uint8_t order[trackCount] = {}, orderCount = 0, lead = 0, soloTrack = trackCount;
    uint8_t flamTrack = 0, flamTicks = 0;
    uint16_t sinceHit[trackCount] = {0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
    bool inWindow = false, landing = false;
    uint8_t fills = 0, fillStyle = 0, fillLead = 0, fillOrderCount = 0, fillOrder[trackCount] = {};
    uint8_t firedSteps[trackCount] = {};
    uint32_t elapsed = 0;   // ticks since start
    uint16_t clock = 0, fillStart = 0, fillWindow = ticksPerQuarter, barTick = 0;
    uint8_t bar = 0;
    uint32_t fillRandom = 1;
    bool fillActive = false;
};
