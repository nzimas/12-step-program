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
    };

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
        tracks[index].steps ^= uint16_t(1u << step);
        return true;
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
        state.step = uint8_t(scaleStep(state.step, oldLength, length));
        state.steps = steps;
        state.length = uint8_t(length);
        return true;
    }

    // Set a length by hand. Steps keep their positions: steps past the new end
    // stay stored and play again when the loop is lengthened.
    bool setLengthKeepingSteps(unsigned index, unsigned length) {
        if (index >= trackCount || length == 0 || length > stepCount) return false;
        Track &state = tracks[index];
        state.length = uint8_t(length);
        if (state.step >= length) state.step = uint8_t(state.step % length);
        return true;
    }

    // One division is the number of shared clock ticks between steps.
    // 24 = 16th note, 16 = 16th-note triplet, 48 = eighth note.
    bool setDivision(unsigned index, unsigned ticks) {
        if (index >= trackCount || ticks == 0 || ticks > 4 * ticksPerQuarter) return false;
        tracks[index].division = uint16_t(ticks);
        return true;
    }

    // Replace a track's pattern. A running track keeps its place, wrapped into
    // the new length, and waits at most one new step for its next hit.
    bool setPattern(unsigned index, uint16_t steps, unsigned length, unsigned division) {
        if (index >= trackCount || length == 0 || length > stepCount) return false;
        if (division == 0 || division > 4 * ticksPerQuarter) return false;
        Track &state = tracks[index];
        // Steps past the loop end stay stored, as with a length set by hand.
        state.steps = uint16_t(steps & ((1u << stepCount) - 1u));
        state.length = uint8_t(length);
        state.division = uint16_t(division);
        if (state.step >= length) state.step = uint8_t(state.step % length);
        if (state.remaining > division) state.remaining = uint16_t(division);
        return true;
    }

    uint8_t start() {
        playing = true;
        for (auto &state : tracks) {
            state.step = 0;
            state.remaining = state.division;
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
        return tracks[index].steps & ((1u << tracks[index].length) - 1u);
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
        if (!(tracks[source].steps & (1u << step))) return 0;
        return uint8_t(1u << index);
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
};
