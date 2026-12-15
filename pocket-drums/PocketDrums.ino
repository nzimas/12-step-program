#include <Arduino.h>
#include <MIDIUSB.h>
#include <SMCPad.h>

#include "Drums.h"
#include "Sequencer.h"

static constexpr unsigned shiftPad = 15;
static constexpr unsigned playPad = 11;
// Third row from the top, immediately left of Play.
static constexpr unsigned mutePad = 10;
static constexpr unsigned trackPad = 12;
static constexpr unsigned shufflePad = 3;
#if !POCKET_DRUM_LEGACY
static constexpr unsigned trackSpringPad = 4;
static constexpr unsigned tonePreviewPad = 7;
// Second row from the top, second from the right: hold for temporary track levels and pans.
static constexpr unsigned levelPad = 6;
#endif
// Second row from the top, second from the left: hold to gate the tracks rhythmically.
static constexpr unsigned gatePad = 5;
#if !POCKET_DRUM_LEGACY
// Third row from the top. Leftmost: tap for pattern slots, Shift + tap for
// session slots. Second from the left: tap for kit slots. The slots are the top two rows.
static constexpr unsigned patternPad = 8;
static constexpr unsigned kitPad = 9;
static constexpr unsigned slotCount = 8;
static constexpr uint32_t slotHoldMillis = 600;
static constexpr uint32_t slotFlashMillis = 400;
#endif
static constexpr uint32_t shiftTapMillis = 250;
static constexpr uint32_t muteTapMillis = 250;
// Mute pad colors before brightness(). Idle matches stopped Play's level.
static constexpr uint32_t muteIdleColor = 0x381C00;
static constexpr uint32_t muteLatchedColor = 0xFF7000;
static constexpr uint32_t muteHeldColor = 0xFFB838;
static constexpr unsigned framesPerPacket = 24;
// Tempo in tenths of a BPM. Hold Shift and tap Play to set it.
static unsigned tempoTenths = 1380;
static constexpr unsigned minTempoTenths = 300, maxTempoTenths = 3000;
static constexpr uint32_t colors[] = {
    0xFF3008, 0x3088FF, 0xFFD008, 0xAA28FF, 0x00C070, 0xFF4880
};

static Sequencer sequencer;
static unsigned selectedTrack;
static bool shiftHeld;
static bool shiftUsed;
static bool stepView;
static bool shufflePadHeld;
#if !POCKET_DRUM_LEGACY
static bool tonePreviewHeld;
static bool levelHeld;
#endif
static bool ledsDirty = true;
static bool playPulse;
static uint32_t lastDraw;
static uint32_t lastClock;
static void tapTempo();
static uint64_t phase;
static uint32_t lastTapMicros, tapFlashMillis;
static uint32_t tapIntervals[3];
static unsigned tapCount;
static uint32_t randomState;
static uint32_t shiftPressedAt;
// Mute: a tap latches mute mode, a hold opens it only while held. While it is
// open the track pads toggle mutes (tracks 1-3, or 4-6 with Shift held).
// A mute stays until the track is unmuted, whichever way it was made.
static uint8_t muteMask;
static bool muteBlink;
static bool muteLatched;
static bool muteHeld;
static bool muteUsed;
static uint32_t mutePressedAt;

#if !POCKET_DRUM_LEGACY
// Track mixer: hold a track pad in performance view (with Shift for tracks
// 4-6) and the top row sets its level in quarters, the second row its pan.
// The middle pan pads together, or one held and the other tapped, centre it.
static constexpr uint32_t mixerOpenMillis = 200;
static int mixerPad = -1;          /* position of the held track pad */
static unsigned mixerTrack;
static uint32_t mixerPressedAt;
static bool mixerOpen;
static uint8_t centreHeld;         /* bit 0: second pan pad, bit 1: third */
static uint8_t mixerPressed;       /* pads 0-7 pressed for the mixer, still down */
#endif

#if !POCKET_DRUM_LEGACY
// Kit, pattern and session slots, kept in the platform's settings store
// across power cycles and firmware updates. In a slot mode, a tap on a slot
// loads it and a hold saves to it. Eight sessions each hold eight patterns:
// the pattern slots always show the current session's. The kit slots are a
// shared library for reuse; a session keeps its own kit as well.
enum SlotMode : uint8_t { SlotsOff, SlotsKits, SlotsPatterns, SlotsSessions, SlotModes };
// Store keys: kits 0-7, sessions 16-23, each session's patterns 32-39, the
// current session 40. Keys 8-15 held the patterns before they belonged to a
// session; they are read once, into session 1, and never written again.
// Key 30 is the platform's Bluetooth speaker.
static constexpr uint8_t slotKeyBase[SlotModes] = {0, 0, 8, 16};
static constexpr uint8_t bankKeyBase = 32, currentSessionKey = 40;
static constexpr uint32_t slotColors[SlotModes] = {0, 0x00C0FF, 0x80FF20, 0xD050FF};
static SlotMode slotMode;
static uint8_t slotFilled[SlotModes];
static int8_t slotCurrent[SlotModes] = {-1, -1, -1, -1};
static int slotPressed = -1;
static uint32_t slotPressedAt;
static bool slotSaved;
static int slotFlash = -1;
static uint32_t slotFlashAt;

struct PatternTrack {
    uint16_t steps, division;
    uint8_t length, reserved;
};
struct PatternRecord {
    uint8_t magic, version, reserved[2];
    PatternTrack tracks[Sequencer::trackCount];
};
struct SessionRecord {
    uint8_t magic, version, muteMask, selectedTrack;
    uint16_t tempoTenths, kitLength;
    PatternTrack tracks[Sequencer::trackCount];
    uint8_t kit[POCKET_DRUMS_KIT_BYTES];
};
static constexpr uint8_t patternMagic = 0x50, sessionMagic = 0x53, recordVersion = 1;
// One session's eight patterns, kept in RAM for the current session.
struct PatternBank {
    uint8_t magic, version, filled, reserved;
    PatternTrack patterns[slotCount][Sequencer::trackCount];
};
struct CurrentSession {
    uint8_t magic, index;
};
static constexpr uint8_t bankMagic = 0x42, currentMagic = 0x43;
static PatternBank bank;
static uint8_t sessionIndex;
// One buffer serves every slot record; slots are only touched from the loop.
static union {
    uint8_t kit[POCKET_DRUMS_KIT_BYTES];
    PatternRecord pattern;
    SessionRecord session;
} slotRecord;
#endif

static uint32_t randomWord() {
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return randomState;
}

static uint32_t brightness(uint32_t color) {
    return (color >> 2) & 0x3F3F3F;
}

static uint32_t dim(uint32_t color) {
    return (color >> 3) & 0x1F1F1F;
}

// Muted tracks glow dim white. The selected track, if muted, glows a little
// brighter and alternates between white and a lowered version of its color.
static constexpr uint32_t mutedWhite = 0x0A0A0A;
static constexpr uint32_t mutedSelectedWhite = 0x121212;
static constexpr uint32_t muteBlinkMillis = 800;

static uint32_t mutedSelectedColor(uint32_t color) {
    return (color >> 4) & 0x0F0F0F;
}

// Gate: while the gate pad is held, the tracks with steps are muted and opened
// in slices of a sixteenth, an eighth or a beat. Slices never cross a beat, and
// each keeps at least one track open and, with two or more, silences one.
// Each hold draws a new feel and density. Nothing is kept on release.
static bool gateHeld;
static uint8_t gateMask;
static uint8_t gateFeel;
static uint8_t gateOpenPercent;
static uint16_t gateRemaining;
static uint32_t clockTicks;

static bool muteMode() {
    return !stepView && (muteLatched || muteHeld);
}

static void playTracks(uint8_t tracks) {
    const uint8_t silent = muteMask | (gateHeld ? gateMask : 0);
    pocket_drums_trigger(tracks & uint8_t(~silent));
}

static uint8_t gateCandidates() {
    uint8_t candidates = 0;
    for (unsigned index = 0; index < Sequencer::trackCount; ++index) {
        const auto &track = sequencer.track(index);
        if (track.steps & ((1u << track.length) - 1u)) candidates |= uint8_t(1u << index);
    }
    return candidates & uint8_t(~muteMask);
}

static uint8_t randomTrack(uint8_t tracks) {
    unsigned pick = randomWord() % unsigned(__builtin_popcount(tracks));
    for (; pick; --pick) tracks &= uint8_t(tracks - 1);
    return uint8_t(tracks & -tracks);
}

static void drawGateSlice() {
    static constexpr unsigned sixteenth = Sequencer::defaultStepTicks;
    const unsigned inBeat = (clockTicks / sixteenth) & 3u;
    // Feel 0: sixteenths. Feel 1: sixteenths and eighths. Feel 2: up to a beat.
    unsigned lengths[3] = {1, 0, 0};
    unsigned count = 1;
    if (gateFeel >= 1 && !(inBeat & 1u)) lengths[count++] = 2;
    if (gateFeel >= 2 && inBeat == 0) lengths[count++] = 4;
    gateRemaining = uint16_t(lengths[randomWord() % count] * sixteenth);

    const uint8_t candidates = gateCandidates();
    uint8_t open = 0;
    for (unsigned index = 0; index < Sequencer::trackCount; ++index) {
        const uint8_t bit = uint8_t(1u << index);
        if ((candidates & bit) && randomWord() % 100 < gateOpenPercent) open |= bit;
    }
    if (candidates && !open) open = randomTrack(candidates);
    if (__builtin_popcount(candidates) >= 2 && open == candidates) open &= uint8_t(~randomTrack(candidates));
    const uint8_t mask = candidates & uint8_t(~open);
    if (mask != gateMask) ledsDirty = true;
    gateMask = mask;
}

// Run before the sequencer's hits for the current clock tick.
static void gateBeforeTick() {
    if (!gateHeld) return;
    if (gateRemaining) --gateRemaining;
    if (!gateRemaining) drawGateSlice();
}

static void setGate(bool held) {
    gateHeld = held;
    gateMask = 0;
    if (held) {
        gateFeel = uint8_t(randomWord() % 3);
        gateOpenPercent = uint8_t(40 + randomWord() % 26);
        // Start the first slice on the next sixteenth.
        gateRemaining = uint16_t(Sequencer::defaultStepTicks - clockTicks % Sequencer::defaultStepTicks);
    }
}

static void setTransport(bool play) {
    if (play) {
        phase = 0;
        lastClock = micros();
        clockTicks = 0;
        if (gateHeld) gateRemaining = 0;
        gateBeforeTick();
        playTracks(sequencer.start());
    } else {
        sequencer.stop();
    }
    ledsDirty = true;
}

static unsigned differentValue(unsigned current, unsigned count) {
    unsigned candidate = randomWord() % (count - 1);
    return candidate + (candidate >= current);
}

// A new clock division for one track, never the one it has.
static void redrawDivision(unsigned track) {
    static constexpr uint16_t divisions[] = {12, 16, 24, 32, 48, 64, 96};
    static constexpr unsigned count = sizeof(divisions) / sizeof(*divisions);
    unsigned current = 0;
    while (current < count && divisions[current] != sequencer.track(track).division) ++current;
    const unsigned slot = current < count ? differentValue(current, count) : randomWord() % count;
    sequencer.setDivision(track, divisions[slot]);
}

static void modifierAction(unsigned pad) {
    if (pad == 0) {
        pocket_drums_randomize(selectedTrack, randomWord());
        pocket_drums_audition(selectedTrack);
    } else if (pad == 1) {
        const auto length = sequencer.track(selectedTrack).length;
        sequencer.setLength(selectedTrack, 1 + differentValue(length - 1, Sequencer::stepCount));
    } else if (pad == 2) {
        redrawDivision(selectedTrack);
#if !POCKET_DRUM_LEGACY
    } else if (pad == trackSpringPad) {
        pocket_drums_randomize_track_spring(selectedTrack, randomWord());
    } else if (pad == tonePreviewPad) {
        tonePreviewHeld = true;
        pocket_drums_set_tone_preview(true, randomWord());
    } else if (pad == levelPad) {
        levelHeld = true;
        pocket_drums_set_mix_shuffle(true, randomWord());
        pocket_drums_set_envelope_shuffle(true, randomWord());
#endif
    }
}

#if !POCKET_DRUM_LEGACY
static bool slotsActive() {
    return !stepView && slotMode != SlotsOff;
}

static void capturePattern(PatternTrack *tracks) {
    for (unsigned index = 0; index < Sequencer::trackCount; ++index) {
        const auto &track = sequencer.track(index);
        tracks[index] = {track.steps, track.division, track.length, 0};
    }
}

static void applyPattern(const PatternTrack *tracks) {
    for (unsigned index = 0; index < Sequencer::trackCount; ++index)
        sequencer.setPattern(index, tracks[index].steps, tracks[index].length, tracks[index].division);
}

// Bytes of the record for a kit or a session, filled from the current state.
static int buildRecord(SlotMode mode) {
    memset(&slotRecord, 0, sizeof(slotRecord));
    if (mode == SlotsKits) return int(pocket_drums_save_kit(slotRecord.kit));
    SessionRecord &session = slotRecord.session;
    session.magic = sessionMagic;
    session.version = recordVersion;
    session.muteMask = muteMask;
    session.selectedTrack = uint8_t(selectedTrack);
    session.tempoTenths = uint16_t(tempoTenths);
    capturePattern(session.tracks);
    session.kitLength = uint16_t(pocket_drums_save_kit(session.kit));
    return sizeof(SessionRecord);
}

static bool recordValid(SlotMode mode, int length) {
    if (length <= 0) return false;
    if (mode == SlotsKits) return slotRecord.kit[0] == 0x4b;
    if (mode == SlotsPatterns)
        return length >= int(sizeof(PatternRecord)) && slotRecord.pattern.magic == patternMagic && slotRecord.pattern.version == recordVersion;
    return length >= int(sizeof(SessionRecord)) && slotRecord.session.magic == sessionMagic && slotRecord.session.version == recordVersion;
}

// Reads a session's patterns into the bank; an empty bank if it has none yet.
static bool readBank(unsigned session) {
    const int length = smcpad_store_read(bankKeyBase + session, &bank, sizeof(bank));
    if (length >= int(sizeof(bank)) && bank.magic == bankMagic && bank.version == recordVersion) return true;
    memset(&bank, 0, sizeof(bank));
    bank.magic = bankMagic;
    bank.version = recordVersion;
    return false;
}

static bool writeBank(unsigned session) {
    return smcpad_store_write(bankKeyBase + session, &bank, sizeof(bank)) == int(sizeof(bank));
}

static void rememberSession(unsigned session) {
    sessionIndex = uint8_t(session);
    slotCurrent[SlotsSessions] = int8_t(session);
    CurrentSession current = {0, 0};
    if (smcpad_store_read(currentSessionKey, &current, sizeof(current)) == int(sizeof(current)) &&
        current.magic == currentMagic && current.index == session)
        return;
    current = {currentMagic, uint8_t(session)};
    smcpad_store_write(currentSessionKey, &current, sizeof(current));
}

static bool saveSlot(SlotMode mode, unsigned slot) {
    if (mode == SlotsPatterns) {
        // Into the current session's patterns.
        capturePattern(bank.patterns[slot]);
        bank.filled |= uint8_t(1u << slot);
        if (!writeBank(sessionIndex)) {
            readBank(sessionIndex);
            slotFilled[SlotsPatterns] = bank.filled;
            return false;
        }
        slotFilled[SlotsPatterns] = bank.filled;
        slotCurrent[SlotsPatterns] = int8_t(slot);
        return true;
    }
    // Saving the session in another slot takes its patterns along.
    if (mode == SlotsSessions && slot != sessionIndex && !writeBank(slot)) return false;
    const int length = buildRecord(mode);
    if (smcpad_store_write(slotKeyBase[mode] + slot, &slotRecord, length) != length) return false;
    slotFilled[mode] |= uint8_t(1u << slot);
    slotCurrent[mode] = int8_t(slot);
    if (mode == SlotsSessions) rememberSession(slot);
    return true;
}

static bool loadSlot(SlotMode mode, unsigned slot) {
    if (mode == SlotsPatterns) {
        if (!(bank.filled & (1u << slot))) return false;
        applyPattern(bank.patterns[slot]);
        slotCurrent[mode] = int8_t(slot);
        return true;
    }
    const int length = smcpad_store_read(slotKeyBase[mode] + slot, &slotRecord, sizeof(slotRecord));
    if (!recordValid(mode, length)) return false;
    if (mode == SlotsKits) {
        if (!pocket_drums_load_kit(slotRecord.kit, unsigned(length))) return false;
    } else {
        const SessionRecord &session = slotRecord.session;
        if (!pocket_drums_load_kit(session.kit, session.kitLength)) return false;
        applyPattern(session.tracks);
        muteMask = session.muteMask & 0x3F;
        if (session.selectedTrack < Sequencer::trackCount) selectedTrack = session.selectedTrack;
        if (session.tempoTenths >= minTempoTenths && session.tempoTenths <= maxTempoTenths) {
            tempoTenths = session.tempoTenths;
            pocket_drums_set_tempo(tempoTenths);
        }
        // The pattern slots now show this session's patterns.
        readBank(slot);
        slotFilled[SlotsPatterns] = bank.filled;
        slotCurrent[SlotsPatterns] = -1;
        rememberSession(slot);
    }
    slotCurrent[mode] = int8_t(slot);
    return true;
}

// Learn which slots hold data, once at start, and open the last session.
static void scanSlots() {
    for (unsigned mode = SlotsKits; mode < SlotModes; ++mode) {
        if (mode == SlotsPatterns) continue;
        for (unsigned slot = 0; slot < slotCount; ++slot) {
            const int length = smcpad_store_read(slotKeyBase[mode] + slot, &slotRecord, sizeof(slotRecord));
            if (recordValid(SlotMode(mode), length)) slotFilled[mode] |= uint8_t(1u << slot);
        }
    }
    // Patterns saved before sessions held patterns become session 1's.
    if (!readBank(0)) {
        for (unsigned slot = 0; slot < slotCount; ++slot) {
            const int length = smcpad_store_read(slotKeyBase[SlotsPatterns] + slot, &slotRecord, sizeof(slotRecord));
            if (!recordValid(SlotsPatterns, length)) continue;
            memcpy(bank.patterns[slot], slotRecord.pattern.tracks, sizeof(bank.patterns[slot]));
            bank.filled |= uint8_t(1u << slot);
        }
        if (bank.filled) writeBank(0);
    }
    CurrentSession current = {0, 0};
    if (smcpad_store_read(currentSessionKey, &current, sizeof(current)) == int(sizeof(current)) &&
        current.magic == currentMagic && current.index < slotCount)
        sessionIndex = current.index;
    if (!(slotFilled[SlotsSessions] & (1u << sessionIndex)) || !loadSlot(SlotsSessions, sessionIndex)) {
        readBank(sessionIndex);
        slotFilled[SlotsPatterns] = bank.filled;
        slotCurrent[SlotsSessions] = int8_t(sessionIndex);
    }
}

// A held slot saves once it has been held long enough, and a held track pad
// opens its mixer.
static void serviceSlots() {
    const uint32_t now = millis();
    if (mixerPad >= 0 && !mixerOpen && now - mixerPressedAt >= mixerOpenMillis) {
        mixerOpen = true;
        ledsDirty = true;
    }
    if (slotPressed >= 0 && !slotSaved && now - slotPressedAt >= slotHoldMillis) {
        slotSaved = true;
        if (slotMode != SlotsOff && saveSlot(slotMode, unsigned(slotPressed))) {
            slotFlash = slotPressed;
            slotFlashAt = now;
        }
        ledsDirty = true;
    }
    if (slotFlash >= 0 && now - slotFlashAt >= slotFlashMillis) {
        slotFlash = -1;
        ledsDirty = true;
    }
}
#endif

static void onPad(int pad, int velocity) {
    if (pad < 0 || pad > int(shiftPad)) return;
    randomState ^= (micros() << 1) ^ uint32_t(velocity);
    if (!randomState) randomState = 1;
    // SMCPad numbers rows from the bottom. The sequencer numbers rows from the top.
    const unsigned position = unsigned(pad) ^ 12u;
    if (position == shiftPad) {
        shiftHeld = true;
        // Shift pressed during a mute hold only changes the track bank.
        shiftUsed = muteHeld;
        shiftPressedAt = millis();
        ledsDirty = true;
        return;
    }
    if (shiftHeld) shiftUsed = true;
#if !POCKET_DRUM_LEGACY
    if (mixerPad >= 0 && position < 8) {
        mixerOpen = true;
        mixerPressed |= uint8_t(1u << position);
        if (position < 4) {
            pocket_drums_set_track_level(mixerTrack, position + 1);
        } else {
            const unsigned pan = position - 4;
            if (pan == 1 || pan == 2) {
                const uint8_t bit = uint8_t(pan == 1 ? 1 : 2);
                // The other middle pad already down: back to the centre.
                const bool centre = centreHeld & uint8_t(3 - bit);
                centreHeld |= bit;
                pocket_drums_set_track_pan(mixerTrack, centre ? 0 : (pan == 1 ? -1 : 1));
            } else {
                pocket_drums_set_track_pan(mixerTrack, pan == 0 ? -2 : 2);
            }
        }
        ledsDirty = true;
        return;
    }
#endif
    if (position == mutePad && !stepView) {
        muteHeld = true;
        muteUsed = false;
        mutePressedAt = millis();
    } else if (position >= trackPad) {
        const unsigned track = position - trackPad + (shiftHeld ? 3 : 0);
        if (muteMode()) {
            const uint8_t bit = uint8_t(1u << track);
            muteMask ^= bit;
            if (muteHeld) muteUsed = true;
        } else {
            selectedTrack = track;
#if !POCKET_DRUM_LEGACY
            if (!stepView) {
                mixerPad = int(position);
                mixerTrack = track;
                mixerPressedAt = millis();
                mixerOpen = false;
                centreHeld = 0;
            }
#endif
        }
#if !POCKET_DRUM_LEGACY
    } else if (!stepView && position == kitPad) {
        slotMode = slotMode == SlotsKits ? SlotsOff : SlotsKits;
    } else if (!stepView && position == patternPad) {
        // A tap opens the pattern slots, Shift + tap the session slots. Tapping
        // the open kind again closes it.
        const SlotMode mode = shiftHeld ? SlotsSessions : SlotsPatterns;
        slotMode = slotMode == mode ? SlotsOff : mode;
    } else if (slotsActive() && position < slotCount) {
        slotPressed = int(position);
        slotPressedAt = millis();
        slotSaved = false;
#endif
    } else if (shiftHeld && stepView) {
        // Step view: Shift plus a step pad ends the selected track's loop there.
        sequencer.setLengthKeepingSteps(selectedTrack, position + 1);
    } else if (shiftHeld) {
        // Performance view secondary functions.
        if (position == playPad) tapTempo();
        if (position == 1) {
            // Every track gets a new length, as the plain tap gives the selected one.
            for (unsigned index = 0; index < Sequencer::trackCount; ++index) {
                const auto length = sequencer.track(index).length;
                sequencer.setLength(index, 1 + differentValue(length - 1, Sequencer::stepCount));
            }
        }
        if (position == 2) {
            for (unsigned index = 0; index < Sequencer::trackCount; ++index) redrawDivision(index);
        }
#if !POCKET_DRUM_LEGACY
        if (position == trackSpringPad) pocket_drums_randomize_spring_settings(randomWord());
#endif
    } else if (stepView) {
        sequencer.toggleStep(selectedTrack, position);
    } else if (position == playPad) {
        setTransport(!sequencer.running());
    } else if (position == gatePad) {
        setGate(true);
    } else if (position == shufflePad) {
        shufflePadHeld = true;
        sequencer.setShuffle(true, randomWord());
    } else {
        modifierAction(position);
    }
    ledsDirty = true;
}

static void onRelease(int pad) {
#if !POCKET_DRUM_LEGACY
    if (mixerPad >= 0) {
        if (pad == int(unsigned(mixerPad) ^ 12u)) {
            mixerPad = -1;
            mixerOpen = false;
            centreHeld = 0;
            ledsDirty = true;
            return;
        }
        if (pad == int(5u ^ 12u)) centreHeld &= uint8_t(~1u);
        if (pad == int(6u ^ 12u)) centreHeld &= uint8_t(~2u);
    }
    // A pad pressed for the mixer started nothing else, so its release ends nothing.
    {
        const unsigned position = unsigned(pad) ^ 12u;
        if (position < 8 && (mixerPressed & (1u << position))) {
            mixerPressed &= uint8_t(~(1u << position));
            return;
        }
    }
    if (slotPressed >= 0 && pad == int(unsigned(slotPressed) ^ 12u)) {
        // A tap loads the slot; a hold has already saved it.
        if (!slotSaved && slotMode != SlotsOff) loadSlot(slotMode, unsigned(slotPressed));
        slotPressed = -1;
        ledsDirty = true;
        return;
    }
#endif
    if (pad == int(mutePad ^ 12u) && muteHeld) {
        muteHeld = false;
        if (!muteUsed && millis() - mutePressedAt < muteTapMillis) muteLatched = !muteLatched;
    } else if (pad == int(gatePad ^ 12u) && gateHeld) {
        setGate(false);
    } else if (pad == int(shufflePad ^ 12u) && shufflePadHeld) {
        shufflePadHeld = false;
        sequencer.setShuffle(false);
    } else if (pad == int(shiftPad ^ 12u) && shiftHeld) {
        shiftHeld = false;
        if (!shiftUsed && millis() - shiftPressedAt < shiftTapMillis) stepView = !stepView;
#if !POCKET_DRUM_LEGACY
    } else if (pad == int(tonePreviewPad ^ 12u) && tonePreviewHeld) {
        tonePreviewHeld = false;
        pocket_drums_set_tone_preview(false, 0);
    } else if (pad == int(levelPad ^ 12u) && levelHeld) {
        levelHeld = false;
        pocket_drums_set_mix_shuffle(false, 0);
        pocket_drums_set_envelope_shuffle(false, 0);
#endif
    } else {
        return;
    }
    ledsDirty = true;
}

// Shift + Play: each tap sets the tempo from the average of the last three
// intervals. A pause over two seconds, or a tap far off the average, starts
// a new count.
static void tapTempo() {
    const uint32_t now = micros();
    const uint32_t interval = now - lastTapMicros;
    lastTapMicros = now;
    tapFlashMillis = millis();
    const uint32_t shortest = 600000000u / maxTempoTenths, longest = 600000000u / minTempoTenths;
    if (!tapCount || interval > 2000000u || interval < shortest || interval > longest) {
        tapCount = 1;
        return;
    }
    unsigned count = tapCount - 1 < 3 ? tapCount - 1 : 3;
    if (count) {
        uint32_t sum = 0;
        for (unsigned i = 0; i < count; ++i) sum += tapIntervals[i];
        const uint32_t average = sum / count;
        if (interval * 10 < average * 7 || interval * 10 > average * 13) count = 0;
    }
    tapIntervals[2] = tapIntervals[1];
    tapIntervals[1] = tapIntervals[0];
    tapIntervals[0] = interval;
    if (count < 3) ++count;
    tapCount = count + 1;
    uint32_t sum = 0;
    for (unsigned i = 0; i < count; ++i) sum += tapIntervals[i];
    const uint32_t average = sum / count;
    unsigned tenths = (600000000u + average / 2) / average;
    if (tenths < minTempoTenths) tenths = minTempoTenths;
    if (tenths > maxTempoTenths) tenths = maxTempoTenths;
    tempoTenths = tenths;
#if !POCKET_DRUM_LEGACY
    pocket_drums_set_tempo(tempoTenths);
#endif
}

static void draw() {
    const uint32_t now = millis();
    // Play pulses on every beat, and flashes on each tempo tap.
    const bool tapped = now - tapFlashMillis < 90;
    const bool pulse = tapped || (!stepView && sequencer.running() && clockTicks % Sequencer::ticksPerQuarter < 14);
    if (pulse != playPulse) {
        playPulse = pulse;
        ledsDirty = true;
    }
    const bool blink = muteMask && now % muteBlinkMillis < muteBlinkMillis / 2;
    if (blink != muteBlink) {
        muteBlink = blink;
        ledsDirty = true;
    }
    if (!ledsDirty || now - lastDraw < 9) return;
    const auto &track = sequencer.track(selectedTrack);
    for (unsigned pad = 0; pad < Sequencer::stepCount; ++pad) {
        uint32_t color = 0;
        if (stepView) {
            const bool enabled = track.steps & (1u << pad);
            color = pad >= track.length ? (enabled ? dim(colors[selectedTrack]) : 0)
                : (enabled ? colors[selectedTrack] : 0x080808);
            if (shiftHeld) {
                // Shift shows the loop: its steps in a dim track color, the
                // last one white. Tap a pad to end the loop there.
                if (pad < track.length && !enabled) color = dim(colors[selectedTrack]);
                if (pad + 1 == track.length) color = 0xE0E0E0;
            } else if (sequencer.running() && track.step == pad) {
                color = 0xE0E0E0;
            }
        } else {
            static constexpr uint32_t actions[] = {0xFF3480, 0xA040FF, 0x00C8BF, 0xDF6508};
            color = pad <= shufflePad ? actions[pad] : 0;
#if !POCKET_DRUM_LEGACY
            if (pad == trackSpringPad) color = 0x368CFF;
            if (pad == gatePad) color = gateHeld ? 0xFFFFFF : 0x8CE020;
            if (pad == tonePreviewPad) color = tonePreviewHeld ? 0xFFFFFF : 0xDE5938;
            if (pad == levelPad) color = levelHeld ? 0xFFFFFF : 0xE8B020;
#endif
            if (pad == shufflePad && sequencer.shuffling()) color = 0xFFFFFF;
#if !POCKET_DRUM_LEGACY
            // Modifiers glow dim while off, like Mute, and bright while open.
            if (pad == kitPad) color = slotMode == SlotsKits ? slotColors[SlotsKits] : 0x00202C;
            if (pad == patternPad)
                color = slotMode == SlotsPatterns || slotMode == SlotsSessions ? slotColors[slotMode] : 0x1E2C08;
            if (slotMode != SlotsOff && pad < slotCount) {
                // Empty slots are faint, saved slots dim, the last used slot bright.
                // A slot flashes white when saved.
                const uint32_t slotColor = slotColors[slotMode];
                const bool filled = slotFilled[slotMode] & (1u << pad);
                color = int(pad) == slotCurrent[slotMode] ? slotColor : (filled ? (slotColor >> 2) & 0x3F3F3F : 0x060606);
                if (int(pad) == slotFlash) color = 0xFFFFFF;
            }
#endif
        }
#if !POCKET_DRUM_LEGACY
        if (shiftHeld && !stepView && pad == trackSpringPad && !slotsActive()) color = 0x6C46D4;
        if (shiftHeld && !stepView && pad == 1 && !slotsActive()) color = 0xE060FF;
        if (shiftHeld && !stepView && pad == 2 && !slotsActive()) color = 0x60FFE8;
#endif
        if (pad == mutePad && !stepView)
            color = muteHeld && !muteLatched ? muteHeldColor : (muteLatched ? muteLatchedColor : muteIdleColor);
        if (pad == playPad && !stepView)
            color = sequencer.running() ? (playPulse ? 0x008800 : 0x005400) : (playPulse ? 0xA0A0A0 : 0x380000);
#if !POCKET_DRUM_LEGACY
        if (mixerOpen && pad < 8) {
            // Level as a bar of quarters; pan as a lit position, both middle
            // pads for the centre.
            const uint32_t on = colors[mixerTrack], off = 0x080808;
            if (pad < 4) {
                color = pad < pocket_drums_track_level(mixerTrack) ? on : off;
            } else {
                const int pan = pocket_drums_track_pan(mixerTrack);
                static constexpr int8_t shown[] = {-2, -1, 1, 2};
                const int at = shown[pad - 4];
                color = at == pan || (pan == 0 && (at == -1 || at == 1)) ? on : off;
            }
        }
#endif
        SMCPad.padColor(pad ^ 12u, brightness(color));
    }
    for (unsigned pad = 0; pad < 3; ++pad) {
        const unsigned trackIndex = pad + (shiftHeld ? 3 : 0);
        const uint32_t color = colors[trackIndex];
        uint32_t value;
        const bool selected = trackIndex == selectedTrack;
        if (muteMask & (1u << trackIndex)) {
            value = !selected ? mutedWhite : (muteBlink ? mutedSelectedColor(color) : mutedSelectedWhite);
        } else if (gateHeld && (gateMask & (1u << trackIndex))) {
            value = 0;
        } else if (muteMode()) value = brightness(color);
        else value = brightness(selected ? color : dim(color));
        SMCPad.padColor((trackPad + pad) ^ 12u, value);
    }
    SMCPad.padColor(shiftPad ^ 12u, shiftHeld ? 0x303030 : (stepView ? 0x152438 : 0x080808));
    SMCPad.show();
    lastDraw = now;
    ledsDirty = false;
}

static void serviceClock() {
    const uint32_t now = micros();
    const uint32_t elapsed = now - lastClock;
    if (!sequencer.running() || elapsed < 125) return;
    lastClock = now;
    // At 138 BPM one tick is about 4.5 ms. Bound catch-up after a stall.
    phase += uint64_t(elapsed > 50000 ? 50000 : elapsed) * (tempoTenths * Sequencer::ticksPerQuarter);
    const unsigned step = sequencer.track(selectedTrack).step;
    while (phase >= 600000000u) {
        phase -= 600000000u;
        ++clockTicks;
        gateBeforeTick();
        playTracks(sequencer.tick());
    }
    if (stepView && sequencer.track(selectedTrack).step != step) ledsDirty = true;
}

#if !POCKET_DRUM_LEGACY
// While the USB audio stream runs, each track's pan goes out as CC 10 on MIDI channels 1 to 6,
// so a host mixing the separate tracks can place them as the Pocket does: when it changes
// (the temporary mix too), when the stream starts, and every few seconds for a late listener.
static void servicePans() {
    static bool streaming;
    static uint8_t sent[Sequencer::trackCount];
    static uint32_t lastCheck, lastAll;
    const uint32_t now = millis();
    if (!smcpad_audio_active()) {
        streaming = false;
        return;
    }
    if (streaming && now - lastCheck < 20) return;
    lastCheck = now;
    const bool all = !streaming || now - lastAll >= 4000;
    if (all) lastAll = now;
    streaming = true;
    bool any = false;
    for (unsigned track = 0; track < Sequencer::trackCount; ++track) {
        const uint8_t value = uint8_t(pocket_drums_track_pan_cc(track));
        if (!all && value == sent[track]) continue;
        sent[track] = value;
        MidiUSB.sendMIDI({0x0B, uint8_t(0xB0 | track), 10, value});
        any = true;
    }
    if (any) MidiUSB.flush();
}
#endif

static void serviceMidi() {
    for (unsigned count = 0; count < 16; ++count) {
        const auto packet = MidiUSB.read();
        if (!packet.header) return;
        if (packet.byte1 == 0xFA) setTransport(true);
        if (packet.byte1 == 0xFC) setTransport(false);
        if (packet.byte1 == 0x90 && packet.byte3 != 0 && packet.byte2 >= 36 && packet.byte2 < 42) {
            playTracks(uint8_t(1u << (packet.byte2 - 36)));
        }
    }
}

#if SMCPAD_DRUM_BT
// The reference Bluetooth stack uses the SDK's static task table.
extern "C" const int config_btstask_use_malloc = 0;
extern "C" int smcpad_reset_record(uint32_t *record);
extern "C" int smcpad_fault_get(uint32_t *registers, uint32_t *vector);

static bool traceAudio;
static bool bluetoothClockActive;
static uint32_t nextBluetoothBlock;
static struct {
    uint32_t blocks, renderUs, maxRenderUs, outputUs, maxOutputUs;
    uint32_t lastBlock, maxGapUs, late, prepared, maxPrepareUs, prepareUs;
} audioTiming;

static void servicePairing() {
    // The bring-up console accepts `bt AABBCCDDEEFF` for a sink in pairing mode.
    static char line[15];
    static unsigned used;
    static bool overflow;
    const int value = smcpad_serial_read();
    if (value < 0) return;
    if (value == '\n' || value == '\r') {
        if (!overflow && used == 3 && memcmp(line, "bt!", 3) == 0) {
            Serial.println("Starting Bluetooth");
            Serial.flush();
            smcpad_a2dp_begin();
        } else if (!overflow && used == 3 && memcmp(line, "bt^", 3) == 0) {
            Serial.println(smcpad_a2dp_prepare_reset() ? "Bluetooth link released" : "Bluetooth release timed out");
            Serial.flush();
            delay(40);
            smcpad_reset();
        } else if (!overflow && used == 3 && memcmp(line, "bt?", 3) == 0) {
            uint32_t values[22];
            smcpad_a2dp_stats(values);
            Serial.print("ready status hci rate encoded sent statusValue hciValue channel link responses found: ");
            for (const auto value : values) {
                Serial.print((unsigned long)value);
                Serial.print(' ');
            }
            Serial.println();
        } else if (!overflow && used == 4 && memcmp(line, "aud+", 4) == 0) {
            audioTiming = {};
            traceAudio = true;
            Serial.println("Audio timing started");
        } else if (!overflow && used == 4 && memcmp(line, "aud?", 4) == 0) {
            const uint32_t count = audioTiming.blocks;
            const uint32_t values[] = {count, count ? audioTiming.renderUs / count : 0,
                audioTiming.maxRenderUs, count ? audioTiming.outputUs / count : 0,
                audioTiming.maxOutputUs, audioTiming.maxGapUs, audioTiming.late,
                audioTiming.prepared, audioTiming.maxPrepareUs,
                audioTiming.prepared ? audioTiming.prepareUs / audioTiming.prepared : 0};
            Serial.print("blocks renderAvg renderMax outputAvg outputMax gapMax late prepared prepareMax prepareAvg: ");
            for (const auto value : values) {
                Serial.print((unsigned long)value);
                Serial.print(' ');
            }
            Serial.println();
            traceAudio = false;
        } else if (!overflow && used == 3 && (memcmp(line, "fx+", 3) == 0 || memcmp(line, "fx-", 3) == 0)) {
            // Test hook: hold or release the temporary kit from the console.
            tonePreviewHeld = line[2] == '+';
            pocket_drums_set_tone_preview(tonePreviewHeld, randomWord());
            Serial.println(tonePreviewHeld ? "Temporary kit held" : "Temporary kit released");
            ledsDirty = true;
        } else if (!overflow && used == 4 && memcmp(line, "mix", 3) == 0 && (line[3] == '+' || line[3] == '-')) {
            // Test hook: hold or release the level and pan modifier.
            levelHeld = line[3] == '+';
            pocket_drums_set_mix_shuffle(levelHeld, randomWord());
            pocket_drums_set_envelope_shuffle(levelHeld, randomWord());
            Serial.println(levelHeld ? "Mix shuffle held" : "Mix shuffle released");
            ledsDirty = true;
        } else if (!overflow && used == 3 && memcmp(line, "tap", 3) == 0) {
            // Test hook: one Shift + Play tap; prints the tempo in BPM.
            tapTempo();
            Serial.print("Tempo ");
            Serial.print(tempoTenths / 10);
            Serial.print('.');
            Serial.println(tempoTenths % 10);
        } else if (!overflow && used == 3 && (line[0] == 'k' || line[0] == 'p' || line[0] == 's') &&
                   (line[1] == 's' || line[1] == 'l') && line[2] >= '1' && line[2] <= '8') {
            // Test hook: ks1 saves kit slot 1, kl1 loads it; p for patterns, s for sessions.
            const SlotMode mode = line[0] == 'k' ? SlotsKits : line[0] == 'p' ? SlotsPatterns : SlotsSessions;
            const unsigned slot = unsigned(line[2] - '1');
            const uint32_t start = micros();
            const bool ok = line[1] == 's' ? saveSlot(mode, slot) : loadSlot(mode, slot);
            Serial.print(ok ? "Slot ok in " : "Slot failed in ");
            Serial.print((unsigned long)(micros() - start));
            Serial.println(" us");
            ledsDirty = true;
        } else if (!overflow && used == 3 && memcmp(line, "sl?", 3) == 0) {
            // Test hook: saved kit slots, the current session's patterns and the
            // session slots as bit masks, then the current session and the tempo.
            Serial.print("Slots ");
            Serial.print(slotFilled[SlotsKits], HEX);
            Serial.print(' ');
            Serial.print(slotFilled[SlotsPatterns], HEX);
            Serial.print(' ');
            Serial.print(slotFilled[SlotsSessions], HEX);
            Serial.print(" session ");
            Serial.print(sessionIndex + 1);
            Serial.print(" tempo ");
            Serial.println(tempoTenths);
        } else if (!overflow && used == 3 && memcmp(line, "sl!", 3) == 0) {
            // Test hook: empty every slot. A one-byte record reads as empty.
            const uint8_t empty = 0;
            for (unsigned mode = SlotsKits; mode < SlotModes; ++mode) {
                for (unsigned slot = 0; slot < slotCount; ++slot) smcpad_store_write(slotKeyBase[mode] + slot, &empty, 1);
                slotFilled[mode] = 0;
                slotCurrent[mode] = -1;
            }
            for (unsigned slot = 0; slot < slotCount; ++slot) smcpad_store_write(bankKeyBase + slot, &empty, 1);
            smcpad_store_write(currentSessionKey, &empty, 1);
            readBank(0);
            sessionIndex = 0;
            Serial.println("Slots cleared");
            ledsDirty = true;
        } else if (!overflow && used == 3 && memcmp(line, "pt?", 3) == 0) {
            // Test hook: every track's steps, length and division.
            for (unsigned index = 0; index < Sequencer::trackCount; ++index) {
                const auto &track = sequencer.track(index);
                Serial.print(track.steps, HEX);
                Serial.print('/');
                Serial.print(track.length);
                Serial.print('/');
                Serial.print(track.division);
                Serial.print(' ');
            }
            Serial.println();
        } else if (!overflow && used == 3 && memcmp(line, "pt!", 3) == 0) {
            // Test hook: a random pattern on every track.
            for (unsigned index = 0; index < Sequencer::trackCount; ++index)
                sequencer.setPattern(index, uint16_t(randomWord()), 4 + randomWord() % 9, 24);
            Serial.println("Random patterns");
        } else if (!overflow && used == 3 && memcmp(line, "rnd", 3) == 0) {
            // Test hook: draw new sounds on all six tracks.
            for (unsigned track = 0; track < Sequencer::trackCount; ++track) pocket_drums_randomize(track, randomWord());
            Serial.println("Randomized all tracks");
        } else if (!overflow && used == 3 && memcmp(line, "bt#", 3) == 0) {
            uint32_t record[28];
            uint32_t vector;
            int count = smcpad_reset_record(record);
            Serial.print("Reset ");
            for (int i = 0; i < count; ++i) {
                Serial.print((unsigned long)record[i], HEX);
                Serial.print(' ');
            }
            if (smcpad_fault_get(record, &vector)) {
                Serial.print(" Exception ");
                Serial.print((unsigned long)vector);
                for (unsigned i = 0; i < 5; ++i) {
                    Serial.print(' ');
                    Serial.print((unsigned long)record[i], HEX);
                }
            }
            Serial.println();
        } else if (!overflow && used == sizeof(line) && line[0] == 'b' && line[1] == 't' && line[2] == ' ') {
            uint8_t address[6] = {};
            bool valid = true;
            for (unsigned i = 0; i < 12; ++i) {
                const int c = line[3 + i];
                int digit = -1;
                if (c >= '0' && c <= '9') digit = c - '0';
                if ((c | 32) >= 'a' && (c | 32) <= 'f') digit = (c | 32) - 'a' + 10;
                if (digit < 0) {
                    valid = false;
                    break;
                }
                address[i / 2] = uint8_t(address[i / 2] * 16 + digit);
            }
            const char *reply = valid && smcpad_a2dp_connect(address) ? "Searching for the selected receiver\r\n" : "Cannot start inquiry\r\n";
            Serial.print(reply);
        }
        used = 0;
        overflow = false;
    } else if (used < sizeof(line)) {
        line[used++] = char(value);
    } else {
        overflow = true;
    }
}
#endif

static void serviceAudio() {
    const bool usbReady = smcpad_audio_space() >= framesPerPacket;
#if SMCPAD_DRUM_BT
    static uint32_t lastFrame;
    static bool wasBluetoothClock;
    static constexpr uint32_t frameMicros = 1000;
    static constexpr uint32_t maxBacklog = 16000;
    static constexpr int bluetoothHighWater = 18;
    const uint32_t now = micros();
    const bool bluetooth = smcpad_a2dp_active();
#if !POCKET_DRUM_LEGACY
    static bool previousBluetooth;
    if (bluetooth != previousBluetooth) {
        pocket_drums_set_bluetooth_audio(bluetooth);
        previousBluetooth = bluetooth;
    }
#endif
    const bool bluetoothClock = bluetooth && !smcpad_audio_active();
    if (!wasBluetoothClock) lastFrame = now;
    wasBluetoothClock = bluetoothClock;
    // Let brief radio stalls catch up without losing the elapsed PCM frames.
    if (now - lastFrame > maxBacklog) lastFrame = now - maxBacklog;
    bool bluetoothReady = bluetoothClock && now - lastFrame >= frameMicros;
    if (bluetoothReady) {
        lastFrame += frameMicros;
        // The radio sends about 1% slower than this clock. Skip a block while
        // 18 SBC frames (52 ms) already wait, so the audio follows the radio
        // instead of overflowing its queue.
        if (smcpad_a2dp_queued() >= bluetoothHighWater) bluetoothReady = false;
    }
    bluetoothClockActive = bluetoothClock;
    nextBluetoothBlock = lastFrame + frameMicros;
    if (!usbReady && !bluetoothReady) return;
#else
    if (!usbReady) return;
#endif
    // Interleaved stereo frames, left then right.
    int16_t samples[2 * framesPerPacket];
#if !POCKET_DRUM_LEGACY
    // The six tracks, one mono sample each a frame, for USB only.
    int16_t tracks[Sequencer::trackCount * framesPerPacket];
#endif
#if SMCPAD_DRUM_BT
    const uint32_t renderStart = traceAudio ? micros() : 0;
#endif
#if POCKET_DRUM_LEGACY
    // The FM engine renders mono: spread it to both sides.
    pocket_drums_render(samples, framesPerPacket);
    for (unsigned i = framesPerPacket; i-- > 0;) samples[2 * i] = samples[2 * i + 1] = samples[i];
#else
    pocket_drums_render_tracks(samples, usbReady ? tracks : nullptr, framesPerPacket);
#endif
#if SMCPAD_DRUM_BT
    const uint32_t renderEnd = traceAudio ? micros() : 0;
#endif
    if (usbReady) {
        // USB frames: the stereo mix, then the six tracks.
        static_assert(SMCPAD_USB_AUDIO_CHANNELS == 2 + Sequencer::trackCount, "USB channel layout");
        int16_t frames[SMCPAD_USB_AUDIO_CHANNELS * framesPerPacket];
        for (unsigned i = 0; i < framesPerPacket; ++i) {
            int16_t *frame = frames + SMCPAD_USB_AUDIO_CHANNELS * i;
            frame[0] = samples[2 * i];
            frame[1] = samples[2 * i + 1];
            for (unsigned t = 0; t < Sequencer::trackCount; ++t) {
#if POCKET_DRUM_LEGACY
                frame[2 + t] = 0;
#else
                frame[2 + t] = tracks[Sequencer::trackCount * i + t];
#endif
            }
        }
        smcpad_audio_write(frames, framesPerPacket);
    }
#if SMCPAD_DRUM_BT
    if (bluetooth) smcpad_a2dp_write(samples, framesPerPacket);
    if (traceAudio) {
        const uint32_t render = renderEnd - renderStart;
        const uint32_t output = micros() - renderEnd;
        if (audioTiming.blocks) {
            const uint32_t gap = renderStart - audioTiming.lastBlock;
            if (gap > audioTiming.maxGapUs) audioTiming.maxGapUs = gap;
            if (gap > 2000) ++audioTiming.late;
        }
        audioTiming.lastBlock = renderStart;
        ++audioTiming.blocks;
        audioTiming.renderUs += render;
        audioTiming.outputUs += output;
        if (render > audioTiming.maxRenderUs) audioTiming.maxRenderUs = render;
        if (output > audioTiming.maxOutputUs) audioTiming.maxOutputUs = output;
    }
#endif
}

void setup() {
    pocket_drums_init();
#if !POCKET_DRUM_LEGACY || SMCPAD_DRUM_BT
    while (pocket_drums_prepare()) smcpad_yield();
#endif
    randomState = 0xBAC8793Eu ^ micros();
    if (!randomState) randomState = 1;
#if !POCKET_DRUM_LEGACY
    scanSlots();
#endif
    SMCPad.onPadPress(onPad);
    SMCPad.onPadRelease(onRelease);
#if SMCPAD_DRUM_BT
    smcpad_a2dp_begin();
#endif
}

void loop() {
    SMCPad.update();
    serviceMidi();
    serviceClock();
    serviceAudio();
#if !POCKET_DRUM_LEGACY
    servicePans();
#endif
#if SMCPAD_DRUM_BT
    servicePairing();
#endif
#if !POCKET_DRUM_LEGACY || SMCPAD_DRUM_BT
    static uint32_t lastPrepare;
    const uint32_t now = micros();
    // Patch generation works in eight-sample slices. Four per millisecond
    // matches the old pace. With the Bluetooth clock, a slice runs only with
    // spare time before the next audio block, so generation never takes
    // time that rendering and the encoder need: builds slow down instead.
    bool prepareTime = now - lastPrepare >= 250;
#if SMCPAD_DRUM_BT
    if (bluetoothClockActive) prepareTime = (int32_t)(nextBluetoothBlock - now) > 350;
#endif
    if (prepareTime) {
        lastPrepare = now;
#if POCKET_DRUM_LEGACY
        pocket_drums_prepare();
#else
        const int prepared = pocket_drums_prepare_slice();
#if SMCPAD_DRUM_BT
        if (traceAudio && prepared) {
            const uint32_t elapsed = micros() - now;
            ++audioTiming.prepared;
            audioTiming.prepareUs += elapsed;
            if (elapsed > audioTiming.maxPrepareUs) audioTiming.maxPrepareUs = elapsed;
        }
#else
        (void)prepared;
#endif
#endif
    }
#endif
#if !POCKET_DRUM_LEGACY
    serviceSlots();
#endif
    draw();
}
