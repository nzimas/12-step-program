#include <Arduino.h>
#include <MIDIUSB.h>
#include <SMCPad.h>

#include "Drums.h"
#include "Sequencer.h"
#include "PatternGen.h"

#ifndef POCKET_BUILD
#define POCKET_BUILD 0
#endif
// The ZX and SID flavours have the pitch rows (Shift + Mute held); the tank has none.
#if POCKET_ZX || POCKET_SID
#define POCKET_PITCH_ROWS 1
#else
#define POCKET_PITCH_ROWS 0
#endif
#ifndef POCKET_ZX
#define POCKET_ZX 0
#endif
#ifndef POCKET_SID
#define POCKET_SID 0
#endif
// ZX and SID share the melodic tracks: a scale drawn at boot, and a motif in it on tracks 5 and 6.
#define POCKET_MELODIC (POCKET_ZX || POCKET_SID)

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
// While Shift is held, pads with a second function pulse gently in their own colour.
static bool shiftFlash;
static constexpr uint32_t shiftFlashMillis = 600, shiftPulseMillis = 90;
// The same, faster, for the step view gesture pads while the track pad is held.
static bool gestureFlash;
static constexpr uint32_t gestureFlashMillis = 180, gesturePulseMillis = 45;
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
// Step view: the held track pad, while held. Step pads pressed meanwhile are
// gestures on that track (the top-left one draws a new phrase), not edits.
static int stepTrackPad = -1;
static unsigned mixerTrack;
static uint32_t mixerPressedAt;
static bool mixerOpen;
static uint8_t centreHeld;         /* bit 0: second pan pad, bit 1: third */
static uint8_t mixerPressed;       /* pads 0-7 pressed for the mixer, still down */
#endif

#if POCKET_PITCH_ROWS
// Pitch rows: hold Shift and Mute together in performance view. The top row
// moves the selected melodic track by octaves, the second row the whole
// composition by semitones: pads 1-4 are -2, -1, +1, +2, both middle pads
// lit as drawn. As the pan row, the middle pads together, or one held and the
// other tapped, go back to it. The rows stay dark on a drum track's octave.
static constexpr unsigned firstMelodicTrack = 4;
static uint8_t pitchCentreHeld[2];  /* per row, bit 0: second pad, bit 1: third */
static uint8_t pitchPressed;        /* pads 0-7 pressed for the pitch rows, still down */
static bool pitchRowsOpen();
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
enum { LockPan, LockLevel, LockDrive, LockCrush, LockSend, LockHold, LockKinds };
// Per-step locks: per track, a 5-bit draw number for each kind (0 = none),
// kind k in bits 5k-5k+4. A step's value comes from the draw, the track, the
// step and the kind, so a press of a gesture pad is one increment.
struct StepLocks {
    uint32_t tracks[Sequencer::trackCount];
};
struct SessionRecord {
    uint8_t magic, version, muteMask, selectedTrack;
    uint16_t tempoTenths, kitLength;
    PatternTrack tracks[Sequencer::trackCount];
    uint8_t kit[POCKET_DRUMS_KIT_BYTES];
    StepLocks locks;    // build 13 on; older records end before it and have none
#if POCKET_PITCH_ROWS
    // ZX build 2 on: the pitch rows. Older records end before them and play as drawn.
    int8_t octave[2], transpose, reserved;
#endif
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
// Bar variants of generated patterns, under keys of their own so records
// saved before them stay as they were: per track, the variant's steps in bits
// 0-11, its late steps in bits 12-23, its mode in bits 24-25.
struct PatternVariants {
    uint32_t tracks[Sequencer::trackCount];
};
// Per-step locks (build 13) follow the variants; records written before
// them end where the locks begin and read as having none.
struct VariantBank {
    uint8_t magic, version, reserved[2];
    PatternVariants patterns[slotCount];
    StepLocks locks[slotCount];
};
// All eight session slots' current-pattern variants share one key (key 30
// is the platform's speaker pairing; 24-29, 31 and 41-48 are free).
struct SessionVariants {
    uint8_t magic, version, reserved[2];
    PatternVariants slots[slotCount];
};
static constexpr uint8_t sessionVariantKey = 24, variantBankKeyBase = 41, variantMagic = 0x56;
// The ZX flavour's sound for each kit slot (keys 64-71) and session slot
// (72-79), beside its kit records. Only ZX's own store holds them.
static constexpr int kitSoundKeyBase = 64, sessionSoundKeyBase = 72;
#if POCKET_ZX
static constexpr int storeKeys = 80;
// ZX's store: how far the move of its first session out of the tank's store
// has got (absent: not looked at yet).
static constexpr int moveStateKey = 25;
enum : uint8_t { MoveCopied = 1, MoveDone = 2 };
#else
static constexpr int storeKeys = 64;
#endif
static VariantBank variantBank;
static SessionVariants sessionVariants;
static PatternVariants currentVariants;
// Startup opens no session: a blank one, saved only when saved into a slot.
static constexpr uint8_t noSession = slotCount;
static uint8_t sessionIndex = noSession;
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

// Per-step changes, drawn in step view (hold the track pad, then a top-row
// pad): for each track a seed per kind, 0 for none. Each step's value comes
// from the seed and the step, so a seed is the whole draw and saves small.
static StepLocks stepLocks;

static uint32_t lockValue(uint16_t seed, unsigned step, unsigned kind) {
    uint32_t x = (uint32_t(seed) << 16) ^ (step * 0x9E3779B1u) ^ (kind * 0x85EBCA6Bu);
    x ^= x >> 15;
    x *= 0x2C1B3C6Du;
    x ^= x >> 12;
    x *= 0x297A2D39u;
    x ^= x >> 15;
    return x;
}

#if !POCKET_DRUM_LEGACY
static unsigned lockDraw(unsigned track, unsigned kind) { return (stepLocks.tracks[track] >> (5 * kind)) & 31u; }

static void armStepLocks(unsigned track) {
    if (!stepLocks.tracks[track]) return;
    const unsigned step = sequencer.firedStep(track);
    const auto value = [&](unsigned kind, unsigned range) {
        return lockValue(uint16_t(lockDraw(track, kind) << 3 | track), step, kind) % range;
    };
    // Pans anywhere from hard left to hard right; levels from full down to a
    // ghost, full the likeliest; drive and crush off a third of the time;
    // sends from dry to drowned; holds on about one step in three.
    static constexpr uint16_t levels[] = {256, 256, 256, 216, 180, 144, 110, 80};
    static constexpr uint8_t amounts[] = {0, 0, 0, 1, 1, 2, 2, 3, 3};
    static constexpr uint8_t sends[] = {0, 0, 32, 64, 96, 127};
    static constexpr uint8_t holds[] = {0, 0, 0, 0, 0, 0, 1, 2, 3};
    const bool level = lockDraw(track, LockLevel), pan = lockDraw(track, LockPan), send = lockDraw(track, LockSend);
    const unsigned locks = (level ? HitLevel : 0) | (pan ? HitPan : 0) | (send ? HitSend : 0);
    pocket_drums_set_hit(track, locks,
        level ? levels[value(LockLevel, 8)] : 256,
        pan ? int(value(LockPan, 9)) - 4 : 0,
        send ? sends[value(LockSend, 6)] : 0,
        lockDraw(track, LockDrive) ? amounts[value(LockDrive, 9)] : 0,
        lockDraw(track, LockCrush) ? amounts[value(LockCrush, 9)] : 0,
        lockDraw(track, LockHold) ? holds[value(LockHold, 9)] : 0);
}
#endif

static void playTracks(uint8_t tracks) {
    const uint8_t silent = muteMask | (gateHeld ? gateMask : 0);
    tracks &= uint8_t(~silent);
#if !POCKET_DRUM_LEGACY
    for (unsigned remaining = tracks; remaining; remaining &= remaining - 1) armStepLocks(__builtin_ctz(remaining));
#endif
#if POCKET_MELODIC
    // The melodic tracks play the motif's note for the step that fired.
    for (unsigned remaining = tracks; remaining; remaining &= remaining - 1) {
        const unsigned track = __builtin_ctz(remaining);
        pocket_drums_set_step(track, sequencer.firedStep(track), sequencer.track(track).division);
    }
#endif
    pocket_drums_trigger(tracks);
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
#if POCKET_PITCH_ROWS
        // A melodic note still sounding would ring on to the end of its gate.
        pocket_drums_release_notes();
#endif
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

// Patterns saved before ratchets and fills keep zeros where they now go:
// ratchets in the steps' top four bits and the spare byte, the fill code in
// the top four bits of the first two tracks' divisions.
static void capturePattern(PatternTrack *tracks, PatternVariants *variants, StepLocks *locks) {
    *locks = stepLocks;
    for (unsigned index = 0; index < Sequencer::trackCount; ++index) {
        const auto &track = sequencer.track(index);
        variants->tracks[index] = track.variant == Sequencer::VariantNone ? 0 :
            uint32_t(track.variantSteps & 0xFFF) | uint32_t(track.variantLate & 0xFFF) << 12 | uint32_t(track.variant & 3) << 24;
    }
    const uint8_t fills = sequencer.fillCode();
    for (unsigned index = 0; index < Sequencer::trackCount; ++index) {
        const auto &track = sequencer.track(index);
        uint16_t division = track.division;
        if (index < 2) division |= uint16_t(((fills >> (4 * index)) & 0xF) << 12);
        tracks[index] = {uint16_t(track.steps | ((track.late & 0xF) << 12)), division, track.length,
                         uint8_t(track.late >> 4)};
    }
}

static void applyPattern(const PatternTrack *tracks, const PatternVariants *variants, const StepLocks *locks) {
    if (locks) stepLocks = *locks;
    else memset(&stepLocks, 0, sizeof(stepLocks));
    uint8_t fills = 0;
    for (unsigned index = 0; index < Sequencer::trackCount; ++index) {
        const PatternTrack &t = tracks[index];
        sequencer.setPattern(index, t.steps & 0xFFF, t.length, t.division & 0xFFF);
        sequencer.setLate(index, uint16_t((t.steps >> 12) | (unsigned(t.reserved) << 4)));
        const uint32_t v = variants ? variants->tracks[index] : 0;
        sequencer.setVariant(index, (v >> 24) & 3, uint16_t(v & 0xFFF), uint16_t((v >> 12) & 0xFFF));
        if (index < 2) fills |= uint8_t(((t.division >> 12) & 0xF) << (4 * index));
    }
    sequencer.setFills(fills, randomWord());
}

// Shift + the mix pad: a whole new pattern in one of the generator's styles.
static uint8_t lastStyle = patterngen::Styles;
#if POCKET_MELODIC
// Tracks 5 and 6 are melodic: a new motif, in the boot scale, and the steps it suggests.
static constexpr unsigned firstMelodic = 4;
static void generateMotif(unsigned track, int style) {
    uint16_t division = Sequencer::defaultStepTicks;
    const uint16_t steps = pocket_drums_new_motif(track, randomWord(), style, &division);
    sequencer.setPattern(track, steps, Sequencer::stepCount, division);
    sequencer.setLate(track, 0);
    sequencer.setVariant(track, Sequencer::VariantNone, 0, 0);
}
#endif

static void generatePattern() {
    const uint32_t seed = randomWord();
    const patterngen::Pattern pattern = patterngen::generate(seed, tempoTenths);
    patterngen::apply(sequencer, pattern, seed ^ 0xA5A5A5A5u);
    lastStyle = pattern.style;
#if POCKET_MELODIC
    for (unsigned track = firstMelodic; track < Sequencer::trackCount; ++track) generateMotif(track, pattern.style);
#endif
}

// Track pad held in step view + the top-left pad: a new phrase for that track
// alone, in the style of the last pattern drawn (any style before the first).
static void generatePhrase(unsigned track) {
    const uint32_t seed = randomWord();
    const int style = lastStyle < patterngen::Styles ? int(lastStyle) : -1;
#if POCKET_MELODIC
    if (track >= firstMelodic) {
        generateMotif(track, style);
        return;
    }
#endif
    const auto &playing = sequencer.track(track);
    const patterngen::Track current = {playing.steps, playing.late, playing.division, playing.length,
                                       playing.variant, playing.variantSteps, playing.variantLate};
    const patterngen::Track phrase = patterngen::phrase(seed, tempoTenths, track, style, &current);
    patterngen::applyTrack(sequencer, track, phrase);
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
    capturePattern(session.tracks, &currentVariants, &session.locks);
    session.kitLength = uint16_t(pocket_drums_save_kit(session.kit));
#if POCKET_PITCH_ROWS
    for (unsigned i = 0; i < 2; ++i) session.octave[i] = int8_t(pocket_drums_octave(firstMelodicTrack + i));
    session.transpose = int8_t(pocket_drums_transpose());
#endif
    return sizeof(SessionRecord);
}

// A kit record's first byte: the tank's kit, which ZX keeps too, or SID's own.
#if POCKET_SID
static constexpr uint8_t kitMagic = 0x53;
#else
static constexpr uint8_t kitMagic = 0x4b;
#endif

static bool recordValid(SlotMode mode, int length) {
    if (length <= 0) return false;
    if (mode == SlotsKits) return slotRecord.kit[0] == kitMagic;
    if (mode == SlotsPatterns)
        return length >= int(sizeof(PatternRecord)) && slotRecord.pattern.magic == patternMagic && slotRecord.pattern.version == recordVersion;
    return length >= int(offsetof(SessionRecord, locks)) && slotRecord.session.magic == sessionMagic &&
        slotRecord.session.version == recordVersion;
}

// Each flavour is a firmware of its own with data of its own: the tank's slots
// live in the user flash (0x77000-0x7CFFF), the ZX flavour's in the top of the
// application area (0x6B000-0x70FFF). The areas below it, 0x6000 each, are
// for the flavours to come (the next one, SID, at 0x65000); the platform
// allows 0x59000-0x71000 there, and the build refuses an image that reaches
// 0x59000. Both are written through the
// platform's own flash driver, whose every wait is bounded and retried. The
// SDK's settings store (the VM) that held them up to build 23 can hang on this
// chip, and its malloc spins when memory runs short: a save could freeze the
// Pocket until the watchdog reset it. Three groups of records, each in a 4 KB
// sector with a spare: a write fills the spare with the group's records, the
// new ones in place of the old, and commits it by writing its header last, so
// a cut leaves the previous copy in force. Each group is copied from the VM
// once, the first time it is missing; the VM itself is never written again,
// so an older build still finds the slots as they were.
namespace store {
constexpr uint32_t tankBase = 0x77000, zxBase = 0x6B000, sidBase = 0x65000, sectorSize = 0x1000;
constexpr uint32_t tankMagic = 0x50533231;  // "12SP"
constexpr uint32_t zxMagic = 0x585A3231;    // "12ZX"
constexpr uint32_t sidMagic = 0x44533231;   // "12SD"
#if POCKET_ZX
static uint32_t base = zxBase, magic = zxMagic;
static int keyLimit = storeKeys;
#elif POCKET_SID
// SID's own area, 0x65000-0x6AFFF, below ZX's: it never reads the tank's or ZX's.
static uint32_t base = sidBase, magic = sidMagic;
static int keyLimit = storeKeys;
#else
static uint32_t base = tankBase, magic = tankMagic;
static int keyLimit = storeKeys;
#endif
// Points the store at another flavour's area while it lives (the ZX
// flavour's one-time move out of the tank's store).
struct Area {
    uint32_t savedBase, savedMagic;
    int savedLimit;
    Area(uint32_t newBase, uint32_t newMagic, int newLimit) : savedBase(base), savedMagic(magic), savedLimit(keyLimit) {
        base = newBase;
        magic = newMagic;
        keyLimit = newLimit;
    }
    ~Area() {
        base = savedBase;
        magic = savedMagic;
        keyLimit = savedLimit;
    }
};
constexpr uint16_t layout = 1;
constexpr unsigned groups = 3, sessionsPerGroup = 4;
struct Header {
    uint32_t magic;
    uint16_t group, layout;
    uint32_t sequence, check;
};
struct Entry {
    uint16_t length, check;  // length 0xFFFF: none
};
// Room for each record, with some to spare for later growth.
constexpr uint16_t recordRoom = 224, bankRoom = 296, variantRoom = 420, kitRoom = 100, variantsRoom = 224, currentRoom = 4,
                   soundRoom = 96;
static_assert(sizeof(SessionRecord) <= recordRoom && sizeof(PatternBank) <= bankRoom && sizeof(VariantBank) <= variantRoom &&
                  POCKET_DRUMS_KIT_BYTES <= kitRoom && sizeof(SessionVariants) <= variantsRoom && sizeof(CurrentSession) <= currentRoom,
              "a record outgrew its room in the store");
constexpr uint32_t entry = sizeof(Entry), first = sizeof(Header);
constexpr uint32_t sessionSpan = 3 * entry + recordRoom + bankRoom + variantRoom;
constexpr uint32_t kitSpan = entry + kitRoom;
constexpr uint32_t soundFirst = first + slotCount * kitSpan + entry + variantsRoom + entry + currentRoom;
constexpr uint32_t soundSpan = entry + soundRoom;
static_assert(first + sessionsPerGroup * sessionSpan <= sectorSize, "sessions overflow a sector");
static_assert(first + slotCount * kitSpan + 2 * entry + variantsRoom + currentRoom <= sectorSize, "kits overflow a sector");
constexpr uint32_t moveFirst = soundFirst + 2 * slotCount * soundSpan;
constexpr uint16_t moveRoom = 4;
static_assert(moveFirst + entry + moveRoom <= sectorSize, "sounds overflow a sector");
static_assert(sessionSpan % 4 == 0 && kitSpan % 4 == 0 && soundFirst % 4 == 0 && soundSpan % 4 == 0, "entries stay aligned");
#if POCKET_ZX
static_assert(POCKET_DRUMS_SOUND_BYTES <= soundRoom, "a sound outgrew its room in the store");
#endif

struct Place {
    uint8_t group;
    uint16_t offset, room;
};

// Where a key lives; false for keys the store does not hold (the legacy
// pattern keys 8-15 and the platform's own), which stay in the VM.
static bool place(int key, Place &where) {
    if (key >= 0 && key < int(slotCount)) {
        where = {2, uint16_t(first + key * kitSpan), kitRoom};
        return true;
    }
    if (key == sessionVariantKey) {
        where = {2, uint16_t(first + slotCount * kitSpan), variantsRoom};
        return true;
    }
    if (key == currentSessionKey) {
        where = {2, uint16_t(first + slotCount * kitSpan + entry + variantsRoom), currentRoom};
        return true;
    }
    if (key >= kitSoundKeyBase && key < kitSoundKeyBase + 2 * int(slotCount)) {
        where = {2, uint16_t(soundFirst + (key - kitSoundKeyBase) * soundSpan), soundRoom};
        return true;
    }
#if POCKET_ZX
    if (key == moveStateKey) {
        where = {2, uint16_t(moveFirst), moveRoom};
        return true;
    }
#endif
    int session = -1, part = 0;
    if (key >= slotKeyBase[SlotsSessions] && key < slotKeyBase[SlotsSessions] + int(slotCount)) session = key - slotKeyBase[SlotsSessions];
    else if (key >= bankKeyBase && key < bankKeyBase + int(slotCount)) session = key - bankKeyBase, part = 1;
    else if (key >= variantBankKeyBase && key < variantBankKeyBase + int(slotCount)) session = key - variantBankKeyBase, part = 2;
    if (session < 0) return false;
    uint32_t offset = first + (session % sessionsPerGroup) * sessionSpan;
    if (part >= 1) offset += entry + recordRoom;
    if (part >= 2) offset += entry + bankRoom;
    where = {uint8_t(session / sessionsPerGroup), uint16_t(offset), part == 0 ? recordRoom : part == 1 ? bankRoom : variantRoom};
    return true;
}

static uint32_t sectorOf(unsigned group, unsigned copy) { return base + (2 * group + copy) * sectorSize; }

// The copy of a group in force (0 or 1) and its sequence; -1 if neither is.
static int current(unsigned group, uint32_t &sequence) {
    int found = -1;
    for (unsigned copy = 0; copy < 2; ++copy) {
        Header header;
        if (smcpad_flash_read(sectorOf(group, copy), &header, sizeof(header)) != int(sizeof(header))) continue;
        if (header.magic != magic || header.group != group || header.layout != layout || header.check != (header.sequence ^ ~magic)) continue;
        if (found < 0 || header.sequence > sequence) {
            found = int(copy);
            sequence = header.sequence;
        }
    }
    return found;
}

// An entry's length if it holds a record, else -1.
static int entryLength(uint32_t address, uint16_t room) {
    Entry stored;
    if (smcpad_flash_read(address, &stored, sizeof(stored)) != int(sizeof(stored))) return -1;
    if (stored.length == 0xFFFF || stored.check != uint16_t(~stored.length) || stored.length == 0 || stored.length > room) return -1;
    return stored.length;
}

int read(int key, void *buffer, int length) {
    Place where;
#if POCKET_ZX || POCKET_SID
    if (!place(key, where)) return -1;  // the VM's keys are the tank's
#else
    if (!place(key, where)) return smcpad_store_read(key, buffer, length);
#endif
    uint32_t sequence;
    const int copy = current(where.group, sequence);
    if (copy < 0 || length <= 0) return -1;
    const uint32_t address = sectorOf(where.group, unsigned(copy)) + where.offset;
    const int stored = entryLength(address, where.room);
    if (stored < 0) return -1;
    const int count = stored < length ? stored : length;
    return smcpad_flash_read(address + entry, buffer, uint32_t(count)) == count ? count : -1;
}

// An item of length 0 drops its key from the group.
struct Item {
    int key;
    int length;
    const void *data;
};
enum Source : uint8_t { FromStore, FromVM, Cleared };

static bool writeEntry(uint32_t address, const void *data, int length) {
    const Entry header = {uint16_t(length), uint16_t(~uint16_t(length))};
    return smcpad_flash_write(address, &header, sizeof(header)) == int(sizeof(header)) &&
           smcpad_flash_write(address + entry, data, uint32_t(length)) == length;
}

// A record copied from the VM into the spare copy (once per group).
static bool copyFromVM(int key, uint32_t address, uint16_t room) {
    uint8_t buffer[variantRoom];
    const int length = smcpad_store_read(key, buffer, room);
    if (length <= 0) return true;
    return writeEntry(address, buffer, length);
}

// Rewrites a group into its spare copy, with the given records in place of
// the ones it held, and commits it. Every item must belong to one group.
static bool commit(unsigned group, const Item *items, unsigned count, Source source) {
    uint32_t sequence = 0;
    const int old = current(group, sequence);
    const unsigned target = old == 0 ? 1 : 0;
    const uint32_t sector = sectorOf(group, target);
    if (smcpad_flash_erase(sector) != 0) return false;
    for (int key = 0; key < keyLimit; ++key) {
        Place where;
        if (!place(key, where) || where.group != group) continue;
        const uint32_t address = sector + where.offset;
        const Item *item = nullptr;
        for (unsigned i = 0; i < count; ++i)
            if (items[i].key == key) item = &items[i];
        bool ok = true;
        if (item) {
            if (item->length > 0) ok = item->length <= where.room && writeEntry(address, item->data, item->length);
        } else if (source == Cleared) {
            const uint8_t empty = 0;
            ok = writeEntry(address, &empty, 1);
        } else if (source == FromVM) {
            ok = copyFromVM(key, address, where.room);
        } else if (old >= 0) {
            const uint32_t from = sectorOf(group, unsigned(old)) + where.offset;
            const int length = entryLength(from, where.room);
            // Read first: below the VM the mapped flash is not what is stored.
            uint8_t buffer[variantRoom];
            if (length > 0)
                ok = smcpad_flash_read(from + entry, buffer, uint32_t(length)) == length && writeEntry(address, buffer, length);
        }
        if (!ok) return false;
    }
    const Header header = {magic, uint16_t(group), layout, sequence + 1, (sequence + 1) ^ ~magic};
    if (smcpad_flash_write(sector, &header, sizeof(header)) != int(sizeof(header))) return false;
    uint32_t now;
    return current(group, now) == int(target);
}

// Writes records of one group in one go.
bool write(const Item *items, unsigned count) {
    Place where;
    if (!count || !place(items[0].key, where)) return false;
    const unsigned group = where.group;
    for (unsigned i = 1; i < count; ++i) {
        Place other;
        if (!place(items[i].key, other) || other.group != group) return false;
    }
    return commit(group, items, count, FromStore);
}

bool write(int key, const void *data, int length) {
    const Item item = {key, length, data};
    return write(&item, 1);
}

// At start: each group the tank's store lacks is copied from the VM. The VM's
// slots are the tank's, so the ZX flavour starts empty instead.
void adopt() {
    if (base != tankBase) return;
    for (unsigned group = 0; group < groups; ++group) {
        uint32_t sequence;
        if (current(group, sequence) < 0) commit(group, nullptr, 0, FromVM);
    }
}

// Test hook: every slot empty.
void clear() {
    for (unsigned group = 0; group < groups; ++group) commit(group, nullptr, 0, Cleared);
}
}  // namespace store

// Reads a session's patterns into the bank; an empty bank if it has none yet.
static void readVariantBank(unsigned session) {
    const int length = store::read(variantBankKeyBase + session, &variantBank, sizeof(variantBank));
    if (length >= int(offsetof(VariantBank, locks)) && variantBank.magic == variantMagic && variantBank.version == recordVersion) {
        if (length < int(sizeof(variantBank))) memset(variantBank.locks, 0, sizeof(variantBank.locks));
        return;
    }
    memset(&variantBank, 0, sizeof(variantBank));
    variantBank.magic = variantMagic;
    variantBank.version = recordVersion;
}

static bool readBank(unsigned session) {
    readVariantBank(session);
    const int length = store::read(bankKeyBase + session, &bank, sizeof(bank));
    if (length >= int(sizeof(bank)) && bank.magic == bankMagic && bank.version == recordVersion) return true;
    memset(&bank, 0, sizeof(bank));
    bank.magic = bankMagic;
    bank.version = recordVersion;
    return false;
}

// A session's patterns and their variants, written together.
static bool writeBank(unsigned session) {
    const store::Item items[2] = {{variantBankKeyBase + int(session), int(sizeof(variantBank)), &variantBank},
                                  {bankKeyBase + int(session), int(sizeof(bank)), &bank}};
    return store::write(items, 2);
}

// The current pattern's variants for a session slot, saved beside its record.
static void readSessionVariants() {
    const int length = store::read(sessionVariantKey, &sessionVariants, sizeof(sessionVariants));
    if (length >= int(sizeof(sessionVariants)) && sessionVariants.magic == variantMagic && sessionVariants.version == recordVersion) return;
    memset(&sessionVariants, 0, sizeof(sessionVariants));
    sessionVariants.magic = variantMagic;
    sessionVariants.version = recordVersion;
}

static void rememberSession(unsigned session) {
    sessionIndex = uint8_t(session);
    slotCurrent[SlotsSessions] = int8_t(session);
    CurrentSession current = {0, 0};
    if (store::read(currentSessionKey, &current, sizeof(current)) == int(sizeof(current)) &&
        current.magic == currentMagic && current.index == session)
        return;
    current = {currentMagic, uint8_t(session)};
    store::write(currentSessionKey, &current, sizeof(current));
}

static bool saveSlot(SlotMode mode, unsigned slot) {
    if (mode == SlotsPatterns) {
        // Into the current session's patterns.
        capturePattern(bank.patterns[slot], &variantBank.patterns[slot], &variantBank.locks[slot]);
        bank.filled |= uint8_t(1u << slot);
        // A blank session keeps its patterns in RAM until the session is saved.
        if (sessionIndex != noSession && !writeBank(sessionIndex)) {
            readBank(sessionIndex);
            slotFilled[SlotsPatterns] = bank.filled;
            return false;
        }
        slotFilled[SlotsPatterns] = bank.filled;
        slotCurrent[SlotsPatterns] = int8_t(slot);
        return true;
    }
    const int length = buildRecord(mode);
#if POCKET_ZX
    uint8_t sound[POCKET_DRUMS_SOUND_BYTES];
    const int soundLength = int(pocket_drums_save_sound(sound));
#endif
    if (mode == SlotsKits) {
#if POCKET_ZX
        // The kit and its ZX sound, in one go.
        const store::Item items[2] = {{slotKeyBase[mode] + int(slot), length, &slotRecord},
                                      {kitSoundKeyBase + int(slot), soundLength, sound}};
        if (!store::write(items, 2)) return false;
#else
        if (!store::write(slotKeyBase[mode] + int(slot), &slotRecord, length)) return false;
#endif
    } else {
        // The session, and, saved in another slot, its patterns along with it.
        store::Item items[3];
        unsigned count = 0;
        if (slot != sessionIndex) {
            items[count++] = {variantBankKeyBase + int(slot), int(sizeof(variantBank)), &variantBank};
            items[count++] = {bankKeyBase + int(slot), int(sizeof(bank)), &bank};
        }
        items[count++] = {slotKeyBase[mode] + int(slot), length, &slotRecord};
        if (!store::write(items, count)) return false;
        // Its current pattern's variants, and the session to open next time.
        readSessionVariants();
        sessionVariants.slots[slot] = currentVariants;
        const CurrentSession current = {currentMagic, uint8_t(slot)};
#if POCKET_ZX
        const store::Item more[3] = {{sessionVariantKey, int(sizeof(sessionVariants)), &sessionVariants},
                                     {currentSessionKey, int(sizeof(current)), &current},
                                     {sessionSoundKeyBase + int(slot), soundLength, sound}};
        if (!store::write(more, 3)) return false;
#else
        const store::Item more[2] = {{sessionVariantKey, int(sizeof(sessionVariants)), &sessionVariants},
                                     {currentSessionKey, int(sizeof(current)), &current}};
        if (!store::write(more, 2)) return false;
#endif
        sessionIndex = uint8_t(slot);
    }
    slotFilled[mode] |= uint8_t(1u << slot);
    slotCurrent[mode] = int8_t(slot);
    return true;
}

#if POCKET_ZX
// A slot's ZX sound, if it has one saved beside its kit; without one the kit's
// tank draws stand in.
static void loadSound(int key) {
    uint8_t sound[POCKET_DRUMS_SOUND_BYTES];
    const int length = store::read(key, sound, sizeof(sound));
    if (length > 0) pocket_drums_load_sound(sound, unsigned(length));
}
#endif

static bool loadSlot(SlotMode mode, unsigned slot) {
    if (mode == SlotsPatterns) {
        if (!(bank.filled & (1u << slot))) return false;
        applyPattern(bank.patterns[slot], &variantBank.patterns[slot], &variantBank.locks[slot]);
        slotCurrent[mode] = int8_t(slot);
        return true;
    }
    const int length = store::read(slotKeyBase[mode] + slot, &slotRecord, sizeof(slotRecord));
    if (!recordValid(mode, length)) return false;
    if (mode == SlotsKits) {
        if (!pocket_drums_load_kit(slotRecord.kit, unsigned(length))) return false;
#if POCKET_ZX
        loadSound(kitSoundKeyBase + int(slot));
#endif
    } else {
        const SessionRecord &session = slotRecord.session;
        if (!pocket_drums_load_kit(session.kit, session.kitLength)) return false;
#if POCKET_ZX
        loadSound(sessionSoundKeyBase + int(slot));
#endif
        readSessionVariants();
        if (length < int(offsetof(SessionRecord, locks) + sizeof(StepLocks)))
            memset(&slotRecord.session.locks, 0, sizeof(slotRecord.session.locks));
#if POCKET_PITCH_ROWS
        if (length < int(sizeof(SessionRecord))) {
            memset(slotRecord.session.octave, 0, sizeof(slotRecord.session.octave));
            slotRecord.session.transpose = 0;
        }
        for (unsigned i = 0; i < 2; ++i) pocket_drums_set_octave(firstMelodicTrack + i, session.octave[i]);
        pocket_drums_set_transpose(session.transpose);
#endif
        applyPattern(session.tracks, &sessionVariants.slots[slot], &session.locks);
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

#if POCKET_ZX
// ZX build 1 kept its data in the tank's store: the one session saved there
// went into session slot 8, beside the tank's own, with ZX sounds under keys
// 64-79. Once, at the first start of a build with a store of its own, that
// session moves into ZX session 1 (record, patterns, variants and sound) and
// then leaves the tank's store, along with the ZX sounds; the rest of the
// tank's store is rewritten as it was. Each step commits as a whole and can
// run again after a cut. ZX reads the tank's store for nothing else, and
// never again once the move is done.
enum : uint8_t { MoveCopiedSession = 1, MoveCopiedNothing = 3 };
static constexpr unsigned movedFrom = 7;

static void moveFromTank() {
    uint8_t state = 0;
    if (store::read(moveStateKey, &state, 1) != 1) state = 0;
    if (state == MoveDone) return;
    if (state != MoveCopiedSession && state != MoveCopiedNothing) {
        uint8_t sound[store::soundRoom];
        int recordLength, bankLength = -1, variantLength = -1, variantsLength = -1, soundLength;
        bool anySound = false, session;
        {
            const store::Area tank(store::tankBase, store::tankMagic, storeKeys);
            for (int key = kitSoundKeyBase; key < storeKeys && !anySound; ++key) anySound = store::read(key, sound, 1) > 0;
            soundLength = store::read(sessionSoundKeyBase + int(movedFrom), sound, sizeof(sound));
            recordLength = store::read(slotKeyBase[SlotsSessions] + int(movedFrom), &slotRecord, sizeof(slotRecord));
            session = soundLength > 0 && recordValid(SlotsSessions, recordLength);
            if (session) {
                bankLength = store::read(bankKeyBase + int(movedFrom), &bank, sizeof(bank));
                variantLength = store::read(variantBankKeyBase + int(movedFrom), &variantBank, sizeof(variantBank));
                variantsLength = store::read(sessionVariantKey, &sessionVariants, sizeof(sessionVariants));
            }
        }
        if (!anySound) {
            state = MoveDone;  // nothing of ZX's in the tank's store
            store::write(moveStateKey, &state, 1);
            return;
        }
        if (session) {
            store::Item items[3];
            unsigned count = 0;
            items[count++] = {slotKeyBase[SlotsSessions], recordLength, &slotRecord};
            if (bankLength > 0) items[count++] = {bankKeyBase, bankLength, &bank};
            if (variantLength > 0) items[count++] = {variantBankKeyBase, variantLength, &variantBank};
            if (!store::write(items, count)) return;
            const bool variantsValid = variantsLength >= int(sizeof(sessionVariants)) &&
                                       sessionVariants.magic == variantMagic && sessionVariants.version == recordVersion;
            const PatternVariants moved = sessionVariants.slots[movedFrom];
            memset(&sessionVariants, 0, sizeof(sessionVariants));
            sessionVariants.magic = variantMagic;
            sessionVariants.version = recordVersion;
            if (variantsValid) sessionVariants.slots[0] = moved;
            state = MoveCopiedSession;
            const store::Item more[3] = {{sessionVariantKey, int(sizeof(sessionVariants)), &sessionVariants},
                                         {sessionSoundKeyBase, soundLength, sound},
                                         {moveStateKey, 1, &state}};
            if (!store::write(more, 3)) return;
        } else {
            state = MoveCopiedNothing;
            if (!store::write(moveStateKey, &state, 1)) return;
        }
    }
    {
        // The tank's store without them: its own layout ends before key 64,
        // so rewriting a group drops the ZX sounds.
        const store::Area tank(store::tankBase, store::tankMagic, 64);
        if (state == MoveCopiedSession) {
            const store::Item drop[3] = {{slotKeyBase[SlotsSessions] + int(movedFrom), 0, nullptr},
                                         {bankKeyBase + int(movedFrom), 0, nullptr},
                                         {variantBankKeyBase + int(movedFrom), 0, nullptr}};
            if (!store::write(drop, 3)) return;
        }
        const int length = store::read(sessionVariantKey, &sessionVariants, sizeof(sessionVariants));
        if (length > 0) {
            if (state == MoveCopiedSession && length >= int(sizeof(sessionVariants)))
                memset(&sessionVariants.slots[movedFrom], 0, sizeof(sessionVariants.slots[movedFrom]));
            if (!store::write(sessionVariantKey, &sessionVariants, length)) return;
        } else {
            const store::Item none = {sessionVariantKey, 0, nullptr};
            if (!store::write(&none, 1)) return;
        }
    }
    state = MoveDone;
    store::write(moveStateKey, &state, 1);
}
#endif

// Learn which slots hold data, once at start, and open the last session.
static void scanSlots() {
    for (unsigned mode = SlotsKits; mode < SlotModes; ++mode) {
        if (mode == SlotsPatterns) continue;
        for (unsigned slot = 0; slot < slotCount; ++slot) {
            const int length = store::read(slotKeyBase[mode] + slot, &slotRecord, sizeof(slotRecord));
            if (recordValid(SlotMode(mode), length)) slotFilled[mode] |= uint8_t(1u << slot);
        }
    }
    // Patterns saved before sessions held patterns become session 1's (the
    // tank's; the ZX and SID flavours never had any).
    if (!POCKET_ZX && !POCKET_SID && !readBank(0)) {
        for (unsigned slot = 0; slot < slotCount; ++slot) {
            const int length = smcpad_store_read(slotKeyBase[SlotsPatterns] + slot, &slotRecord, sizeof(slotRecord));
            if (!recordValid(SlotsPatterns, length)) continue;
            memcpy(bank.patterns[slot], slotRecord.pattern.tracks, sizeof(bank.patterns[slot]));
            bank.filled |= uint8_t(1u << slot);
        }
        if (bank.filled) writeBank(0);
    }
    // Start blank: no session open, no patterns, nothing written. Saving
    // the session into a slot takes the patterns saved meanwhile along.
    memset(&bank, 0, sizeof(bank));
    bank.magic = bankMagic;
    bank.version = recordVersion;
    memset(&variantBank, 0, sizeof(variantBank));
    variantBank.magic = variantMagic;
    variantBank.version = recordVersion;
    sessionIndex = noSession;
    slotFilled[SlotsPatterns] = 0;
    slotCurrent[SlotsPatterns] = -1;
    slotCurrent[SlotsSessions] = -1;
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
#if POCKET_MELODIC
    // Startup timing alone draws much the same scale every boot. The first
    // touch's time is random, so the scale and root are drawn again from it,
    // as long as no melodic note has played yet: to the ear, still at boot.
    static bool touched;
    if (!touched) {
        touched = true;
        pocket_drums_draw_scale(randomWord(), true);
    }
#endif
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
#if POCKET_PITCH_ROWS
    if (pitchRowsOpen() && position < 8) {
        pitchPressed |= uint8_t(1u << position);
        muteUsed = true;
        const unsigned row = position / 4, at = position % 4;
        int value;
        if (at == 1 || at == 2) {
            const uint8_t bit = uint8_t(at == 1 ? 1 : 2);
            // The other middle pad already down: back to as drawn.
            const bool centre = pitchCentreHeld[row] & uint8_t(3 - bit);
            pitchCentreHeld[row] |= bit;
            value = centre ? 0 : (at == 1 ? -1 : 1);
        } else {
            value = at == 0 ? -2 : 2;
        }
        if (row == 0) pocket_drums_set_octave(selectedTrack, value);
        else pocket_drums_set_transpose(value);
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
            if (stepView) stepTrackPad = int(position);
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
#if !POCKET_DRUM_LEGACY
    } else if (stepView && stepTrackPad >= 0 && position < Sequencer::stepCount) {
        // Holding the track pad (Shift too for tracks 4-6), the top row:
        // a new phrase, then new per-step pans, levels, drive, crush, reverb sends and holds.
        if (position == 0) generatePhrase(selectedTrack);
        if (position >= 1 && position <= LockKinds) {
            // The first draw is anywhere in the 31; each press after moves to the next.
            const unsigned kind = position - 1, last = lockDraw(selectedTrack, kind);
            const unsigned draw = last ? last % 31u + 1u : randomWord() % 31u + 1u;
            uint32_t &locks = stepLocks.tracks[selectedTrack];
            locks = (locks & ~(31u << (5 * kind))) | (draw << (5 * kind));
        }
#endif
    } else if (shiftHeld && stepView) {
        // Step view: Shift plus a step pad ends the selected track's loop there.
        sequencer.setLengthKeepingSteps(selectedTrack, position + 1);
    } else if (shiftHeld) {
        // Performance view secondary functions.
        if (position == playPad) tapTempo();
        if (position == 0) {
            // A whole new kit: every track draws a new sound, as the plain tap draws the selected one's.
            for (unsigned track = 0; track < Sequencer::trackCount; ++track) pocket_drums_randomize(track, randomWord());
            pocket_drums_audition(selectedTrack);
        }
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
        if (position == levelPad) generatePattern();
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
#if POCKET_PITCH_ROWS
    {
        const unsigned position = unsigned(pad) ^ 12u;
        if (position < 8 && (position % 4 == 1 || position % 4 == 2))
            pitchCentreHeld[position / 4] &= uint8_t(~(position % 4 == 1 ? 1u : 2u));
        if (position < 8 && (pitchPressed & (1u << position))) {
            pitchPressed &= uint8_t(~(1u << position));
            return;
        }
    }
#endif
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
    if (stepTrackPad >= 0 && pad == int(unsigned(stepTrackPad) ^ 12u)) {
        stepTrackPad = -1;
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
    const bool gesture = stepView && stepTrackPad >= 0 && now % gestureFlashMillis < gesturePulseMillis;
    if (gesture != gestureFlash) {
        gestureFlash = gesture;
        ledsDirty = true;
    }
    const bool flash = shiftHeld && now % shiftFlashMillis < shiftPulseMillis;
    if (flash != shiftFlash) {
        shiftFlash = flash;
        ledsDirty = true;
    }
    if (!ledsDirty || now - lastDraw < 9) return;
    const auto &track = sequencer.track(selectedTrack);
    for (unsigned pad = 0; pad < Sequencer::stepCount; ++pad) {
        uint32_t color = 0;
        if (stepView) {
            // Special steps from the generator (late, ratchets, steps on some
            // bars only) glow at half; a tap clears them like any step.
            const bool enabled = sequencer.stepUsed(selectedTrack, pad);
            const bool special = sequencer.specialStep(selectedTrack, pad);
            const uint32_t full = colors[selectedTrack];
            color = pad >= track.length ? (enabled ? dim(full) : 0)
                : (enabled ? (special ? (full >> 1) & 0x7F7F7F : full) : 0x080808);
            if (shiftHeld) {
                // Shift shows the loop: its steps in a dim track color, the
                // last one white. Tap a pad to end the loop there.
                if (pad < track.length && !enabled) color = dim(colors[selectedTrack]);
                if (pad + 1 == track.length) color = 0xE0E0E0;
            } else if (sequencer.running() && track.step == pad) {
                color = 0xE0E0E0;
            }
#if !POCKET_DRUM_LEGACY
            if (stepTrackPad >= 0 && pad <= LockKinds) {
                // Holding the track pad: its gestures glow dim, with a fast pulse.
                color = gestureFlash ? (full >> 1) & 0x7F7F7F : (full >> 3) & 0x1F1F1F;
            }
#endif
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
        if (shiftHeld && !stepView && !slotsActive() && shiftFlash &&
            (pad == 0 || pad == trackSpringPad || pad == 1 || pad == 2 || pad == levelPad)) {
            // A short brighter pulse over the pad's own colour, as Play's on the beat.
            uint32_t bright = 0;
            for (unsigned shift = 0; shift < 24; shift += 8) {
                const uint32_t channel = (color >> shift) & 0xFF, up = channel + channel / 2;
                bright |= (up > 0xFF ? 0xFF : up) << shift;
            }
            color = bright;
        }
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
#if POCKET_PITCH_ROWS
        if (pitchRowsOpen() && pad < 8) {
            // As the pan row: the offset's pad lit, both middle pads for as drawn.
            static constexpr int8_t shown[] = {-2, -1, 1, 2};
            const int at = shown[pad % 4];
            const bool melodic = selectedTrack >= firstMelodicTrack;
            const int value = pad < 4 ? pocket_drums_octave(selectedTrack) : pocket_drums_transpose();
            const uint32_t on = pad < 4 ? colors[selectedTrack] : 0xE0E0E0;
            const bool lit = at == value || (value == 0 && (at == -1 || at == 1));
            color = pad < 4 && !melodic ? 0 : (lit ? on : 0x080808);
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
        else if (selected && stepView)
            // A little below the steps' full colour, so the track pad reads apart from them.
            value = brightness(((color >> 1) & 0x7F7F7F) + ((color >> 3) & 0x1F1F1F));
        else value = brightness(selected ? color : dim(color));
        SMCPad.padColor((trackPad + pad) ^ 12u, value);
    }
    SMCPad.padColor(shiftPad ^ 12u, shiftHeld ? 0x303030 : (stepView ? 0x152438 : 0x080808));
    SMCPad.show();
    lastDraw = now;
    ledsDirty = false;
}

#if POCKET_PITCH_ROWS
static bool pitchRowsOpen() {
    return shiftHeld && muteHeld && !stepView;
}
#endif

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
            Serial.print(sessionIndex == noSession ? 0 : sessionIndex + 1);
            Serial.print(" tempo ");
            Serial.println(tempoTenths);
        } else if (!overflow && used == 3 && memcmp(line, "st?", 3) == 0) {
            // Test hook: per store group, the copy in force and its sequence.
            Serial.print("Store");
            for (unsigned group = 0; group < store::groups; ++group) {
                uint32_t sequence = 0;
                const int copy = store::current(group, sequence);
                Serial.print(' ');
                Serial.print(copy);
                Serial.print('/');
                Serial.print((unsigned long)sequence);
            }
            Serial.println();
        } else if (!overflow && used == 3 && memcmp(line, "sl!", 3) == 0) {
            // Test hook: empty every slot. A one-byte record reads as empty.
            store::clear();
            for (unsigned mode = SlotsKits; mode < SlotModes; ++mode) {
                slotFilled[mode] = 0;
                slotCurrent[mode] = -1;
            }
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
                Serial.print('r');
                Serial.print(track.late, HEX);
                Serial.print('v');
                Serial.print(track.variant);
                Serial.print(' ');
            }
            Serial.print("fills ");
            Serial.println(sequencer.fillCode(), HEX);
        } else if (!overflow && used == 3 && line[0] == 'g' && line[1] == 'n' && (line[2] == 'r' || line[2] == '0' || line[2] == '1')) {
            // Test hook: gnr draws a pattern as Shift + the mix pad does; gn0 forces rhythmic noise, gn1 industrial techno.
            const uint32_t seed = randomWord();
            const patterngen::Pattern pattern = patterngen::generate(seed, tempoTenths, line[2] == 'r' ? -1 : line[2] - '0');
            patterngen::apply(sequencer, pattern, seed ^ 0xA5A5A5A5u);
            lastStyle = pattern.style;
#if POCKET_MELODIC
            for (unsigned track = firstMelodic; track < Sequencer::trackCount; ++track) generateMotif(track, pattern.style);
#endif
            Serial.print("Pattern style ");
            Serial.print(lastStyle);
            Serial.print(" fills ");
            Serial.println(sequencer.fillCode(), HEX);
        } else if (!overflow && used == 4 && line[0] == 'p' && line[1] == 'd' && (line[3] == '+' || line[3] == '-')) {
            // Test hook: press (+) or release (-) a pad by its position, 0-f, top-left first.
            const int position = line[2] >= 'a' ? line[2] - 'a' + 10 : line[2] - '0';
            if (position >= 0 && position <= int(shiftPad)) {
                if (line[3] == '+') onPad(position ^ 12, 100);
                else onRelease(position ^ 12);
                Serial.print("Pad ");
                Serial.print(position);
                Serial.println(line[3] == '+' ? " down" : " up");
            }
        } else if (!overflow && used == 3 && memcmp(line, "ver", 3) == 0) {
            // Test hook: the build number this image was built as.
#if POCKET_ZX
            // ZX builds count on their own; the flavour comes first.
            Serial.print("12-Step Program ZX build ");
            Serial.print(POCKET_BUILD);
            Serial.print(", scale ");
            Serial.print(pocket_drums_scale() >> 4);
            Serial.print(" root ");
            Serial.println(pocket_drums_scale() & 15);
#elif POCKET_SID
            // SID builds count on their own too.
            Serial.print("12-Step Program SID build ");
            Serial.print(POCKET_BUILD);
            Serial.print(", scale ");
            Serial.print(pocket_drums_scale() >> 4);
            Serial.print(" root ");
            Serial.println(pocket_drums_scale() & 15);
#else
            Serial.print("12-Step Program build ");
            Serial.print(POCKET_BUILD);
            Serial.println(" tank");
#endif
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
#if POCKET_MELODIC
    pocket_drums_draw_scale(randomWord(), false);
#endif
#if !POCKET_DRUM_LEGACY
    store::adopt();
#if POCKET_ZX
    moveFromTank();
#endif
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
