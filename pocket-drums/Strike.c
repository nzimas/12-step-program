/* SPDX-License-Identifier: GPL-3.0-only */
#include "Drums.h"

#include <stdbool.h>
#include <string.h>
#include <stddef.h>

enum {
    Tracks = 6, Quantum = 32, ClipFrames = 5760, OutputBlock = 24,
    DelayFrames = 256, StringFrames = 256, PreviewFrames = 4096,
    /* Clip frames stored at 24 kHz before the tail drops to 12 kHz: 100 ms. */
    HybridHead = 2400,
    PrepareStep = 8, /* samples per real-time preparation slice */
};
enum { Kick, Snare, Hat, Plate, Circuit, Impact };
// Extra voice families on the shared resonator core, and their flavors.
enum { VoiceClassic, VoiceModal, VoiceParticle, VoiceBounce, VoiceFormant, VoiceDigital };
enum {
    FlavorMembrane, FlavorBar, FlavorBell, FlavorStiff, FlavorCluster, FlavorWood,
    FlavorHatCluster, FlavorBoing, FlavorDense, FlavorBright, FlavorWires, FlavorBall,
    FlavorRoll, FlavorZipper, FlavorSub, FlavorConsonant, FlavorVoiced,
    FlavorFM, FlavorRing, FlavorAlias, FlavorStatic,
    FlavorPulse, FlavorWave, FlavorSizzle,
};

#if POCKET_DIGITAL_DRIVE
typedef struct {
    uint16_t attackHz, tailHz;
    uint8_t bits, drive, wet, damping;
    int8_t bias, emphasis;
} DigitalPatch;

#if POCKET_DIGITAL_DRIVE == 1
static const DigitalPatch digitalPatches[Tracks] = {
    {5400, 3400, 8, 24, 23, 4,   7,  8},
    {6900, 4100, 7, 22, 21, 3,  -8,  6},
    {9900, 7100, 8, 15, 20, 2,   4,  3},
    {6900, 3250, 7, 21, 22, 2, -11,  2},
    {4850, 2150, 6, 32, 24, 8,  12,  9},
    {6100, 3400, 7, 23, 20, 6,  -7,  8},
};
#else
static const DigitalPatch digitalPatches[Tracks] = {
    {4400, 2100, 6, 44, 26, 6,  12, 11},
    {5300, 2550, 6, 39, 26, 5, -12,  8},
    {8600, 4600, 6, 32, 26, 4,   9,  4},
    {5100, 2250, 6, 32, 26, 3, -14,  5},
    {3650, 1350, 5, 47, 28, 8,  16, 10},
    {4850, 2350, 6, 38, 25, 6, -13, 10},
};
#endif

typedef struct {
    int32_t low, held, filtered, bias, zero;
    uint16_t clock, step, sweep;
    uint8_t quantize, drive, wet;
} DigitalDrive;
#endif

#if POCKET_WAVEFOLD
typedef struct {
    uint8_t drive, curve;
    int8_t bias;
} FoldPatch;

static const FoldPatch foldPatches[Tracks] = {
    {35, 18,   7}, {48, 23, -10}, {39, 21,  14},
    {55, 24,  -8}, {68, 29,  16}, {46, 22, -13},
};
#endif

#if POCKET_SHORT_DELAYS
typedef struct {
    uint8_t first, second, sweep, feedback, wet;
} ShortDelayPatch;

// Delay lengths in 12 kHz samples. The full-rate hat scales both taps by two.
static const ShortDelayPatch shortDelayPatches[Tracks] = {
    { 9, 17, 1, 27, 31}, // steel beater
    {13, 27, 2, 25, 21}, // wire and shell
    { 4,  9, 1, 25, 19}, // tight foil and plate edges
    {17, 30, 2, 26, 23}, // ringing cavities
    { 7, 23, 2, 27, 24}, // driven surfaces
    {12, 32, 2, 25, 23}, // sprung housing
};

typedef struct {
    int16_t samples[StringFrames];
    int32_t low, loopLow;
    uint32_t motionPhase, motionStep;
    unsigned firstQ8, secondQ8;
} ShortDelay;
#endif

typedef struct {
    uint16_t hz, ms, level;
} Mode;

typedef struct {
    Mode body;
    uint16_t startDrop, bendDrop, tokHz, tokLevel;
    uint8_t dropShift, bendShift, tokMs, drive, crunch;
} KickPatch;

// Sub pulse, short IDM knock, gabber tail, hard-techno punch, soft deep kick,
// stepped pitch, overdriven hollow kick, and a short crunchy kick.
static const KickPatch kicks[] = {
    {{52, 340, 22100}, 105,  8,  990, 5100, 5, 7, 10,  4, 0},
    {{74, 103, 21000}, 195,  0, 1720, 7200, 5, 7,  7,  2, 0},
    {{49, 510, 22500}, 224, 18, 1230, 7200, 6, 8, 12, 31, 0},
    {{53, 360, 23200}, 242, 28,  690, 7900, 6, 8, 15, 21, 0},
    {{44, 315, 21800},  52,  6,  710, 3000, 6, 7,  9,  0, 0},
    {{68, 208, 22300}, 145, 21, 2110, 6900, 6, 7, 11,  6, 2},
    {{60, 385, 21200}, 275, 11,  890, 9000, 5, 8, 13, 26, 0},
    {{82, 155, 21800}, 159,  5, 1430, 7600, 5, 7,  9, 13, 1},
};

typedef struct {
    Mode skin[2];
    uint16_t wireMs, wireLevel, clockHz;
    uint8_t wireColor, grit, flamMs, gated;
} SnarePatch;

static const SnarePatch snares[] = {
    {{{183, 145, 7200}, {327,  88, 3850}}, 255, 19500, 5400,  7, 0,  0, 0},
    {{{236,  72, 6200}, {486,  97, 5100}}, 124, 21900, 3280, 21, 2,  0, 0},
    {{{163, 128, 5150}, {298,  91, 4750}}, 180, 21800, 5120,  8, 1, 21, 0},
    {{{208, 114, 8400}, {518,  64, 4200}}, 213, 23000, 4220, 13, 3,  0, 1},
    {{{297,  91, 7500}, {448,  75, 7100}}, 139, 17300, 5720, 23, 0,  0, 0},
    {{{153, 170, 6600}, {269, 111, 3700}}, 363, 20000, 3700, 12, 2,  0, 2},
};

typedef struct {
    uint16_t hz[6];
    uint16_t ms, level;
    uint8_t noise, brightness, pairLogic, pedalMs;
} HatPatch;

static const HatPatch hats[] = {
    {{317, 479, 617,  829, 1061, 1487}, 106, 17500, 10, 22, 0,  0},
    {{463, 599, 751, 1049, 1481, 2083},  52, 18400,  5, 27, 1,  0},
    {{281, 389, 569,  881, 1277, 1723}, 389, 12600, 19, 17, 0,  0},
    {{563, 811, 953, 1259, 1733, 2311}, 488, 14100,  6, 11, 1,  0},
    {{397, 557, 647,  769, 1103, 1867}, 106, 16500, 15, 18, 0, 13},
    {{509, 659, 977, 1097, 1493, 2489}, 170, 15800, 22, 29, 1,  0},
};

typedef struct {
    Mode modes[4];
    uint8_t bend, doubleMs;
} PlatePatch;

static const PlatePatch plates[] = {
    {{{541, 510, 9200}, { 947, 412, 6700}, {1631, 296, 5000}, {2879, 168, 2380}},  5,  0},
    {{{365, 565, 8200}, { 781, 476, 6190}, { 831, 411, 5190}, {2497, 269, 4500}},  2,  0},
    {{{842, 262, 6600}, {1319, 201, 7400}, {2129, 144, 5800}, {3782, 107, 4300}}, 18,  0},
    {{{283, 601, 8200}, { 409, 573, 7300}, {1107, 389, 5800}, {1676, 206, 4200}},  7, 28},
    {{{688, 424, 6900}, { 709, 390, 6100}, {2041, 305, 5300}, {3061, 163, 4800}}, 12,  0},
    {{{463, 402, 7900}, {1043, 381, 7500}, {1451, 175, 4500}, {2679, 136, 4100}}, 30, 17},
};

typedef struct {
    uint16_t clockHz, ms, level;
    uint8_t tap, sweep, feedback, contact, pattern, bias;
} CircuitPatch;

// Contact behavior switches the feedback topology and how it sags under load.
static const CircuitPatch circuits[] = {
    {2550, 335, 15500, 34,  8, 24, 0, 11,  2},
    {4620, 388, 18100, 19,  5, 23, 1, 29,  8},
    {1420, 419, 17800, 78, 18, 25, 2, 19,  7},
    {2180, 451, 19600, 52, 16, 22, 3, 25, 11},
    {5780, 219, 18000, 23,  3, 25, 4, 15,  1},
    {3410, 478, 15900, 46, 16, 25, 5, 35,  6},
};

typedef struct {
    Mode solid, edge;
    uint8_t springA, springB, feedback, secondMs, thirdMs;
    uint16_t strike;
} ImpactPatch;

static const ImpactPatch impacts[] = {
    {{288, 224, 11100}, { 697, 140, 5400}, 17, 31, 18,  8,  0, 13400},
    {{411, 181,  8800}, {2017, 101, 6500}, 13, 20, 20,  0,  0, 16800},
    {{268, 266, 12300}, { 481, 222, 4800}, 48, 73, 21, 25, 53, 14500},
    {{513, 195,  8900}, {1633, 174, 4400}, 19, 51, 24, 16, 36, 14900},
    {{294, 150, 10000}, {1139, 121, 7200}, 38, 41, 22,  0,  0, 19800},
    {{254, 345,  8600}, { 879, 315, 5900}, 57, 91, 23, 31,  0, 14800},
};

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))
static const uint8_t recipeCount[Tracks] = {
    COUNT_OF(kicks), COUNT_OF(snares), COUNT_OF(hats),
    COUNT_OF(plates), COUNT_OF(circuits), COUNT_OF(impacts),
};

#if POCKET_RECIPE_BANK
enum { Materials = 4 };

typedef struct {
    uint16_t hz, ms, level, sweepHz, tokHz, tokLevel;
    uint8_t tokMs, drop, drive, bias, transient;
} KickCharacter;

static const KickCharacter kickCharacters[] = {
    {53, 295, 26100, 127, 1230,  8600, 12, 5,  0,  0, 0},
    {59, 227, 27700, 182, 1980, 10700, 10, 5,  0,  0, 1},
    {47, 352, 27800, 145,  960,  7400, 14, 6,  0,  0, 2},
    {48, 549, 27200, 194, 1120, 10200, 16, 6, 47,  9, 0},
    {54, 505, 26300, 217, 1530, 11100, 14, 5, 53, 21, 1},
    {45, 645, 25800, 176,  872,  9300, 19, 6, 59, 15, 2},
};

// Reserve these draws inside the existing 32-kick bank.
static const uint8_t kickCharacterIds[Materials][COUNT_OF(kicks)] = {
    [1] = {[0] = 1, [1] = 2, [4] = 3},
    [2] = {[2] = 4, [3] = 5, [6] = 6},
};

typedef struct {
    uint8_t bodyTime, strikeTime, ringTime, pitch, clock;
    int8_t crush, drive, wet;
} Material;

// Times, pitch and clocks are relative to the selected voice recipe.
static const Material materials[Tracks][Materials - 1] = {
    { // Tight knock, long driven pressure, granular kick.
        { 52,  66, 100, 118, 126, -1,  -9, -6},
        {143, 115, 100,  91,  85,  0,  12,  3},
        { 89, 125, 100, 102,  66,  1,   5,  2},
    }, { // Dry rim, split shell, crushed wire.
        { 52,  57,  64, 116, 121, -1,  -6, -5},
        { 87, 100, 124,  93, 113,  0,  -4,  0},
        {110, 142, 135,  86,  69,  1,   9,  3},
    }, { // Shut foil, opening alloy, loose-pedal chatter.
        {100,  44,  64, 119, 131, -1,  -9, -5},
        {100, 169, 156,  94, 116,  0,  -3, -2},
        {100, 118, 106, 106,  71,  1,   4,  2},
    }, { // Glass shard, flexing sheet, double gong.
        { 51,  61,  54, 127, 132, -1,  -8, -4},
        {117, 129, 158,  91, 104,  0,  -5, -2},
        {136, 106, 187,  84,  78,  1,   6,  2},
    }, { // Relay, unstable arc, starved motor.
        {100,  63,  63, 129, 128, -1,  -7, -3},
        {100, 144, 121, 104,  91,  0,  10,  2},
        {100, 161, 157,  84,  64,  1,   9,  2},
    }, { // Solenoid, double piston, collapsing spring.
        { 61,  68,  56, 120, 122, -1,  -6, -3},
        {106,  97,  95, 102, 101,  0,   2,  0},
        {117, 132, 150,  88,  73,  1,  10,  2},
    },
};
#else
enum { Materials = 1 };
#endif

_Static_assert(COUNT_OF(kicks) * Materials <= 32 && COUNT_OF(snares) * Materials <= 32 &&
               COUNT_OF(hats) * Materials <= 32 && COUNT_OF(plates) * Materials <= 32 &&
               COUNT_OF(circuits) * Materials <= 32 && COUNT_OF(impacts) * Materials <= 32,
               "recipe bag must fit its bit mask");

typedef struct {
    uint8_t family, flavor;
} ExtraVoice;

// Extra recipes after each track's classic bank. Each draw redraws all of
// a family's parameters, so one entry covers a wide range of tones.
// Digital voices come last: two-operator FM with feedback, ring-modulated
// square and saw pairs, aliasing saw clusters into a folder, and pitched
// static; from build 26, chip pulses with metallic noise, random 4-bit
// waveforms, and sample-and-hold sizzle. Appended, so saved kits keep their
// recipe numbers.
static const ExtraVoice kickExtras[] = {
    {VoiceModal, FlavorBoing}, {VoiceBounce, FlavorSub}, {VoiceDigital, FlavorFM}, {VoiceDigital, FlavorAlias},
    {VoiceDigital, FlavorPulse}, {VoiceDigital, FlavorWave},
};
static const ExtraVoice snareExtras[] = {
    {VoiceFormant, FlavorConsonant}, {VoiceModal, FlavorMembrane},
    {VoiceParticle, FlavorWires}, {VoiceBounce, FlavorRoll},
    {VoiceDigital, FlavorFM}, {VoiceDigital, FlavorRing}, {VoiceDigital, FlavorStatic},
    {VoiceDigital, FlavorPulse}, {VoiceDigital, FlavorWave}, {VoiceDigital, FlavorSizzle},
};
static const ExtraVoice hatExtras[] = {
    {VoiceModal, FlavorHatCluster}, {VoiceParticle, FlavorBright},
    {VoiceDigital, FlavorFM}, {VoiceDigital, FlavorRing}, {VoiceDigital, FlavorStatic},
    {VoiceDigital, FlavorPulse}, {VoiceDigital, FlavorWave}, {VoiceDigital, FlavorSizzle},
};
static const ExtraVoice plateExtras[] = {
    {VoiceModal, FlavorBar}, {VoiceModal, FlavorBell}, {VoiceModal, FlavorStiff}, {VoiceModal, FlavorCluster},
    {VoiceDigital, FlavorFM}, {VoiceDigital, FlavorRing},
    {VoiceDigital, FlavorPulse}, {VoiceDigital, FlavorWave}, {VoiceDigital, FlavorSizzle},
};
static const ExtraVoice circuitExtras[] = {
    {VoiceParticle, FlavorDense}, {VoiceFormant, FlavorVoiced}, {VoiceBounce, FlavorZipper},
    {VoiceDigital, FlavorFM}, {VoiceDigital, FlavorStatic}, {VoiceDigital, FlavorAlias},
    {VoiceDigital, FlavorPulse}, {VoiceDigital, FlavorWave}, {VoiceDigital, FlavorSizzle},
};
static const ExtraVoice impactExtras[] = {
    {VoiceBounce, FlavorBall}, {VoiceModal, FlavorWood}, {VoiceFormant, FlavorConsonant},
    {VoiceDigital, FlavorFM}, {VoiceDigital, FlavorAlias},
    {VoiceDigital, FlavorPulse}, {VoiceDigital, FlavorWave}, {VoiceDigital, FlavorSizzle},
};
static const ExtraVoice *const extraVoices[Tracks] = {
    kickExtras, snareExtras, hatExtras, plateExtras, circuitExtras, impactExtras,
};
/* Level trims, Q8, for voices that came out louder or quieter when they
 * moved to 24 kHz: noise-excited resonators gain about 3 dB at twice the rate.
 * Measured against the 12 kHz versions over several seeds. */
/* The digital voices are trimmed to their track's median classic level, by
 * the loudest 50 ms, over four seeds each. */
static const uint16_t extraTrims[Tracks][10] = {
    {256, 256, 256, 256, 256, 256}, {191, 188, 126, 256, 194, 192, 256, 256, 256, 194},
    {256, 256, 167, 256, 171, 333, 362, 230},
    {203, 205, 221, 235, 122, 181, 156, 215, 156}, {147, 253, 256, 405, 413, 424, 271, 405, 297},
    {227, 184, 156, 147, 199, 156, 271, 196},
};
static const uint16_t impactTrims[] = {256, 256, 256, 331, 418, 323};

static const uint8_t extraCount[Tracks] = {
#if POCKET_RECIPE_BANK
    0, // The expanded kick bank already fills its 32-recipe mask.
#else
    COUNT_OF(kickExtras),
#endif
    COUNT_OF(snareExtras), COUNT_OF(hatExtras),
    COUNT_OF(plateExtras), COUNT_OF(circuitExtras), COUNT_OF(impactExtras),
};

static inline unsigned classicRecipes(unsigned track) { return Materials * recipeCount[track]; }
static inline unsigned recipeTotal(unsigned track) { return classicRecipes(track) + extraCount[track]; }

_Static_assert(COUNT_OF(snares) * Materials + COUNT_OF(snareExtras) <= 32 &&
               COUNT_OF(hats) * Materials + COUNT_OF(hatExtras) <= 32 &&
               COUNT_OF(plates) * Materials + COUNT_OF(plateExtras) <= 32 &&
               COUNT_OF(circuits) * Materials + COUNT_OF(circuitExtras) <= 32 &&
               COUNT_OF(impacts) * Materials + COUNT_OF(impactExtras) <= 32 &&
               COUNT_OF(kicks) + COUNT_OF(kickExtras) <= 32,
               "extra recipes must fit the recipe mask");

typedef struct {
    uint16_t carrier, modulator, loopHz[2], strikeMs, ringMs;
    uint8_t index, damping, cross, input, wet;
} MetalPatch;

// Non-integer FM ratios and independently tuned loops for each material.
static const MetalPatch metalPatches[][COUNT_OF(snares)] = {
    { // Snare wires, from a glassy buzz to a short winding spring.
        {1492,  887, { 620, 1093}, 48, 119, 17, 7, 3,  4,  5},
        {2411, 1423, { 871, 1387}, 28,  86, 23, 8, 2,  4,  7},
        {1793, 2179, { 491,  823}, 61, 110, 20, 6, 4,  5,  7},
        {2719, 1087, {1139, 1471}, 33,  77, 29, 8, 3,  7,  6},
        {1249, 2879, { 661, 1223}, 39,  91, 13, 5, 2,  4,  6},
        { 857, 1319, { 430,  733}, 63, 165, 21, 7, 5,  6,  8},
    }, { // Hat loops are short and the return is high-passed.
        {4691, 2819, {1811, 2617}, 39,  96, 17, 6, 3,  3,  6},
        {7027, 3373, {2309, 3163}, 17,  53, 12, 8, 2,  3,  6},
        {3581, 4973, {1609, 2179}, 90, 167, 21, 5, 4,  3,  7},
        {5369, 2767, {1171, 1427}, 77, 188, 19, 4, 6,  4,  8},
        {6029, 3181, {2003, 2801}, 28,  80, 14, 7, 3,  3,  6},
        {3319, 6779, {1921, 2897}, 54, 118, 26, 5, 3,  5,  7},
    }, { // Steel plate, bent bell, thin shard, gong, split bar, and pipe.
        {1831,  967, { 379,  641}, 67, 340, 24, 4, 4,  5, 17},
        { 967, 1777, { 253,  481}, 80, 415, 19, 3, 3,  6, 18},
        {2939, 1789, { 619, 1169}, 34, 168, 28, 5, 4,  7, 18},
        {1171,  713, { 202,  313}, 94, 440, 26, 3, 6,  8, 19},
        {2077, 2393, { 496,  519}, 64, 283, 32, 4, 3,  5, 19},
        {1301, 2213, { 413,  711}, 51, 293, 22, 6, 5,  6, 18},
    }, { // Driven feedback, changing from tight rails to wide resonances.
        {2203,  951, { 408,  726}, 99, 211, 34, 6, 4, 10, 12},
        {2711, 1723, { 839,  971}, 75, 182, 38, 4, 5, 12, 13},
        { 983, 1931, { 273,  557}, 88, 247, 31, 5, 7, 11, 14},
        {1621, 2503, { 461,  609}, 93, 225, 28, 5, 4, 12, 13},
        {2821,  627, {1133, 1379}, 53, 149, 36, 7, 3, 11, 14},
        {1117, 2621, { 343,  671}, 78, 312, 39, 4, 6, 12, 13},
    }, { // Short contact strikes and loose, uneven spring pairs.
        {1321,  853, { 263,  683}, 43, 162, 20, 7, 5,  8, 13},
        {2441, 1801, { 719, 1019}, 29, 105, 23, 8, 4,  9, 12},
        { 927, 1381, { 237,  399}, 59, 227, 17, 5, 6,  9, 15},
        {1607, 2111, { 571,  853}, 39, 142, 25, 6, 4,  9, 14},
        {2183,  607, { 401, 1193}, 37, 203, 30, 7, 5,  9, 14},
        { 773, 1507, { 221,  496}, 55, 267, 24, 4, 6, 10, 15},
    },
};

typedef struct {
    int8_t pcm[ClipFrames];
    uint8_t gain[ClipFrames / Quantum];
    /* Frames stored at 24 kHz; the rest of the clip is at 12 kHz. */
    uint16_t head;
} Clip;

typedef struct {
    uint8_t pcm[PreviewFrames / 2];
    uint8_t header[PreviewFrames / Quantum];  /* predictor << 5 | step index */
} PreviewClip; /* block predictive 4-bit coding, two frames per byte, low nibble first */

typedef struct {
    uint32_t phase, step;
    int32_t env;
    uint16_t loss;
} Tone;

typedef struct {
    int16_t samples[StringFrames];
    int32_t previousTap;
    uint16_t delayQ8, gainQ8;
#if POCKET_RECIPE_BANK
    int32_t dispersionState;
    int16_t dispersion;
#endif
} StringLoop;

typedef struct {
    const MetalPatch *patch;
    StringLoop loop[2];
    uint32_t carrierPhase, modPhase, carrierStep, modStep;
    int32_t envelope, previousReturn;
    uint16_t loss;
#if POCKET_RECIPE_BANK
    int16_t strikeHistory[16];
    int32_t modEnvelope;
    uint16_t modLoss;
    uint8_t strikePosition, coupling;
#endif
} MetalVoice;

/* Shared resonator core for the extra voice families: a bank of "magic
 * circle" (modified coupled-form) oscillators. Each stays stable for any
 * coefficient below 2, tunes linearly, and can be retuned every sample. */
enum { ResonatorModes = 10 };

typedef struct {
    int32_t x[ResonatorModes], y[ResonatorModes], base[ResonatorModes];
    int16_t inGain[ResonatorModes], outGain[ResonatorModes];
    uint16_t loss[ResonatorModes];
    int32_t bend, gain;
    uint16_t bendLoss;
    uint8_t count, flavor;
    /* Excitation: impulse plus a filtered noise burst. */
    int32_t burstLevel, burstLow;
    uint16_t burstLoss;
    uint8_t burstColour, grit;
    /* Snare and hat noise layer. */
    int32_t hissLevel, hissLow;
    uint16_t hissLoss;
    /* Particles. */
    uint32_t density, centre;
    int32_t grainLevel;
    uint16_t densityLoss, grainLoss;
    uint8_t spread;
    /* Accelerating impulse trains. */
    int32_t bounceLevel;
    uint32_t intervalQ8, minimumQ8;
    uint16_t countdown, ratioQ8, levelQ8;
    /* Formant glides and voiced pulses. */
    int32_t glide[3], glideStep[3];
    uint32_t pulsePhase, pulseStep;
    uint16_t glideFrames, pulseDrop;
} Resonator;

/* The digital voices. Phases are full-turn Q32; levels Q12 unless noted. */
typedef struct {
    uint32_t phase[6], step[6];
    int32_t amp, index, indexFloor, feedback, previous, previous2;
    int32_t drop, sub, subAmp, noiseAmp;
    int32_t wander, wanderDepth, held, low, band, highLow, drive;
    int32_t svfF, svfQ, toneMix, noiseMix;
    uint16_t ampLoss, indexLoss, dropLoss, subLoss, noiseLoss;
    uint16_t clockFrames, clockCount, burstGap, burstCount;
    uint8_t flavor, xorPairs, highPass, burstsLeft, wanderShift;
} DigitalVoice;

/* Micro-edits: a drawn sound can be played back as a ratchet roll, a
 * rewind, a tape stop or a frozen grain. They are drawn with the sound and
 * applied at playback, so the stored clip stays as it was rendered. */
enum { EditNone, EditRatchet, EditRewind, EditTapeStop, EditFreeze };

typedef struct {
    uint8_t type, repeats;
    uint16_t length, point, span, hold; /* source frames, except hold: output samples */
    uint16_t shrinkQ8, riseQ8, rateQ8;
} ClipEdit;

typedef struct {
    uint32_t position, mark;    /* Q16 source frames */
    int32_t step, stepChange;   /* Q16 source frames per output sample */
    uint16_t counter, gain, gainChange;
    uint8_t phase, repeat;
} EditState;

/* Digital stage, drawn per sound: a sample-and-hold clock that can jitter,
 * bit reduction that coarsens as the hit decays (its tail breaks into steps,
 * then silence), and bit mangling (the magnitude XORed with itself shifted).
 * The kick keeps its low end out of it. Every step maps silence to silence. */
typedef struct {
    int32_t held, follow, low, bias, zero;
    uint32_t phase, step, rng;
    uint16_t jitter, driveQ4, makeupQ8;
    uint8_t on, bits, crumble, mangle, mangleWet, wet, keepLow;
    /* Time treatment: a hard gate, a stepped decay, or a stutter or a
     * reversal of the attack, replayed from a grain of the first frames. */
    uint8_t timeMode, steps, repeats, grainPhase;
    uint16_t holdFrames, stepFrames, ramp, gainQ12;
    uint16_t grainLength, grainFill, grainPos, repeatLength;
} DigitalStage;
enum { TimePlain, TimeGate, TimeSteps, TimeStutter, TimeReverse };
enum { GrainFrames = 256, GateRamp = 24 };
static int16_t grainBuffer[GrainFrames];

typedef struct {
    Tone tone[6];
    MetalVoice metal;
    DigitalStage digit;
#if POCKET_DIGITAL_DRIVE
    DigitalDrive digital;
#endif
#if POCKET_WAVEFOLD
    int32_t foldTone;
#if POCKET_WAVEFOLD >= 3
    uint32_t foldSweep, foldSweepStep;
#endif
#endif
#if POCKET_SHORT_DELAYS
    ShortDelay edge;
#endif
    uint32_t rng, clockPhase, clockStep, phaseDrop, bendDrop, tick;
    int32_t env, low, high, last, held, sag, dc;
    union {
        int16_t delay[DelayFrames]; /* circuit and impact recipes */
        Resonator res;              /* extra voice families */
        DigitalVoice dv;            /* digital voice families */
    };
    uint16_t frame, envLoss, shiftRegister, eventA, eventB;
    uint16_t stored;            /* clip frames written */
    uint16_t outFrame;          /* frames handed to the clip, grain repeats included */
    uint16_t trimQ8;            /* output level of this build */
    int16_t decimA, decimB;     /* last two 24 kHz samples, for the 12 kHz tail */
    /* Widening (sounds drawn from build 26 on): the recipe played at another
     * speed, like tape, then coloured by a resonant filter. */
    uint16_t speedQ12, speedPhase;
    int16_t speedPrev, speedNext;
    int32_t tintLow, tintBand;
    int16_t tintF, tintDamp, tintBoost;
    uint8_t tintMode;
    uint16_t cutHold, cutLoss;  /* frames before the cut, Q16 loss per frame */
    int32_t cutGain;            /* Q16 */
    uint8_t rate, colour, variant, voice;
    bool couple;
    ClipEdit edit;
#if POCKET_RECIPE_BANK
    uint8_t material;
    const KickCharacter *kickCharacter;
    int32_t collision;
#endif
} Generator;
static void drawDigital(Generator *g, unsigned track, unsigned recipe, uint32_t seed);
static void drawWidening(Generator *g, unsigned track, uint32_t seed);

static inline unsigned clipLength(const Clip *clip)
{
    return clip->head + 2u * (ClipFrames - clip->head);
}

static Clip clips[Tracks + 1];
static Clip *trackClips[Tracks], *replacement;
static uint16_t positions[Tracks];
static int16_t next[Tracks];
static uint8_t choice[Tracks], pending, audition, active;
static uint32_t remainingRecipes[Tracks];
static uint32_t seeds[Tracks];
static unsigned building;
static PreviewClip previewClips[Tracks];
static uint32_t previewSeeds[Tracks], nextPreviewSeed;
static uint8_t previewChoice[Tracks], previewInstalled[Tracks], previewPending, previewReady, previewVoices;
static uint8_t previewColour[Tracks];
static bool previewHeld, previewBuild;

/* Treatment for a temporary sound, drawn when the next kit is queued and
 * rendered into it while it is prepared. */
typedef struct {
    uint32_t position;                     /* Q12 source frames played */
    int32_t low1, low2, high, envelope;    /* filter and envelope state */
    uint16_t step;                         /* Q12 source frames per output sample */
    uint16_t loopStart, span;              /* repeated section, in source frames */
    uint16_t gate, fade, fadeRecip, elapsed;
    uint16_t lowA, highA;                  /* Q15 one-pole coefficients; 0 is off */
    uint16_t drive, makeup;                /* Q8 saturation drive and level after it */
    uint16_t envelopeHold, envelopeMul;    /* frames before the decay; Q15 per frame */
    uint8_t lowPoles, crush, repeats, repeatsLeft, decayQ8, jumped;
    uint16_t level, gain;                  /* Q8: the treatment's level, and that times the repeat decay */
} PreviewFx;
static PreviewFx previewFx[Tracks];

/* Playback state of a temporary hit: the ADPCM decoder and the tilt filter. */
typedef struct {
    int16_t history[2], last, previous;
    uint16_t nextFrame;
} PreviewPlay;
static PreviewPlay previewPlay[Tracks];
static ClipEdit clipEdits[Tracks];
static EditState editStates[Tracks];
static uint8_t editRequested;
static Generator generator;
static int16_t wave[512];

static inline __attribute__((always_inline)) int32_t abs32(int32_t sample) { return sample < 0 ? -sample : sample; }
static inline __attribute__((always_inline)) int32_t clip16(int32_t sample)
{
    return sample < -32768 ? -32768 : sample > 32767 ? 32767 : sample;
}

#include "Spring.h"
static Spring masterSpring;

void pocket_drums_set_bluetooth_audio(bool enabled)
{
    springSetBluetooth(&masterSpring, enabled);
}

typedef struct {
    uint16_t dry, send, dryTarget, sendTarget;
    uint8_t amount;
} TrackSpring;

static TrackSpring trackSpring[Tracks];

typedef struct {
    uint16_t a, b, drive, returnLevel;
    uint8_t feedback, cross, damping, lowAmount, highAmount;
    int8_t dispersion;
} SpringPatch;

static const SpringPatch springPatches[] = {
    {197, 271, 258, 260, 151, 34,  86,  15,  55,  20},
    {229, 347, 295, 304, 178, 39, 193,  35,  86,  -8},
    {294, 402, 320, 340, 205, 24, 132,  53, 105, -28},
    {175, 394, 492, 352, 217, 19, 170,  70, 120, -41},
    {352, 483, 352, 432, 222, 20, 118, 102, 127, -50},
    {271, 458, 540, 482, 227, 15, 200, 105, 127, -34},
};

void pocket_drums_set_spring_amount(uint8_t amount)
{
    masterSpring.amount = amount > SpringMaxAmount ? SpringMaxAmount : amount;
    if (masterSpring.patch != SpringFactoryPatch) {
        const unsigned mix = masterSpring.amount;
        masterSpring.target.dry = 256 - (mix * mix * 256) / (SpringMaxAmount * SpringMaxAmount);
        masterSpring.settingsChanging = true;
    }
}

static inline int32_t clamp(int32_t sample, int32_t limit)
{
    return sample < -limit ? -limit : sample > limit ? limit : sample;
}

static inline uint32_t randomWord(uint32_t *state)
{
    uint32_t word = *state;
    word ^= word << 13;
    word ^= word >> 17;
    word ^= word << 5;
    return *state = word;
}

static const SpringPatch *nextSpringPatch(Spring *spring, uint32_t *seed)
{
    const unsigned count = COUNT_OF(springPatches);
    unsigned index;
    if (spring->patch == SpringFactoryPatch) index = randomWord(seed) % count;
    else {
        index = randomWord(seed) % (count - 1);
        if (index >= spring->patch) ++index;
    }
    spring->patch = index;
    return &springPatches[index];
}

static void setSpringPatch(Spring *spring, const SpringPatch *patch, uint32_t *seed)
{
    SpringSettings *target = &spring->target;
    target->delayA = (patch->a + (int32_t)(randomWord(seed) % 25) - 12) * 256;
    target->delayB = (patch->b + (int32_t)(randomWord(seed) % 31) - 15) * 256;
    target->feedback = patch->feedback + (int32_t)(randomWord(seed) % 7) - 3;
    target->cross = patch->cross;
    target->damping = patch->damping + (int32_t)(randomWord(seed) % 23) - 11;
    target->dispersion = patch->dispersion + (int32_t)(randomWord(seed) % 9) - 4;
    target->drive = patch->drive + (int32_t)(randomWord(seed) % 41) - 20;
    target->returnLevel = patch->returnLevel;
    target->routing = 256;
    spring->settingsChanging = true;
}

void pocket_drums_randomize_spring_settings(uint32_t seed)
{
    if (!seed) seed = 1;
    const SpringPatch *patch = nextSpringPatch(&masterSpring, &seed);
    setSpringPatch(&masterSpring, patch, &seed);
}

uint8_t pocket_drums_randomize_spring(uint32_t seed)
{
    if (!seed) seed = 1;
    Spring *spring = &masterSpring;
    const SpringPatch *patch = nextSpringPatch(spring, &seed);
    uint8_t amount = patch->lowAmount + randomWord(&seed) % (patch->highAmount - patch->lowAmount + 1);
    if (amount == spring->amount) amount += amount == patch->highAmount ? -1 : 1;
    setSpringPatch(spring, patch, &seed);
    pocket_drums_set_spring_amount(amount);
    return amount;
}

void pocket_drums_set_track_spring_amount(unsigned track, uint8_t amount)
{
    if (track >= Tracks) return;
    TrackSpring *route = &trackSpring[track];
    route->amount = amount > SpringMaxAmount ? SpringMaxAmount : amount;
    const unsigned belowDry = route->amount > SpringDefaultAmount ? route->amount - SpringDefaultAmount : 0;
    const unsigned range = SpringMaxAmount - SpringDefaultAmount;
    route->dryTarget = 256 - (belowDry * belowDry * 256) / (range * range);
    route->sendTarget = route->amount * 8;
    if (!(active & (1u << track))) {
        route->dry = route->dryTarget;
        route->send = route->sendTarget;
    }
}

uint8_t pocket_drums_randomize_track_spring(unsigned track, uint32_t seed)
{
    if (track >= Tracks) return 0;
    if (!seed) seed = 1;
    const unsigned candidate = randomWord(&seed) % SpringMaxAmount;
    const uint8_t amount = candidate + (candidate >= trackSpring[track].amount);
    pocket_drums_set_track_spring_amount(track, amount);
    return amount;
}

static uint32_t allRecipes(unsigned track)
{
    return UINT32_MAX >> (32 - recipeTotal(track));
}

/* Recipes new draws leave out: the boing kick, the vowel-gliding formant
 * voices and the bouncing ball read as cartoon sounds. Saved kits that use
 * them still load and play them. */
static uint32_t drawableRecipes(unsigned track)
{
#if POCKET_RECIPE_BANK
    uint32_t out = 0;
#else
    uint32_t out = track == Kick ? 1u << classicRecipes(Kick) : 0;
#endif
    const ExtraVoice *extras = extraVoices[track];
    for (unsigned i = 0; i < extraCount[track]; ++i)
        if (extras[i].family == VoiceFormant || extras[i].flavor == FlavorBall) out |= 1u << (classicRecipes(track) + i);
    return allRecipes(track) & ~out;
}

/* The digital voices' recipes. Draws take one of them half the time. */
static uint32_t digitalRecipes(unsigned track)
{
    uint32_t out = 0;
    const ExtraVoice *extras = extraVoices[track];
    for (unsigned i = 0; i < extraCount[track]; ++i)
        if (extras[i].family == VoiceDigital) out |= 1u << (classicRecipes(track) + i);
    return out;
}

/* Keeps only the digital voices, or only the rest, by a coin toss; both
 * when the chosen half has nothing left to draw. */
static uint32_t pickHalf(unsigned track, uint32_t available, uint32_t *seed)
{
    const uint32_t digital = available & digitalRecipes(track);
    const uint32_t other = available & ~digitalRecipes(track);
    if (randomWord(seed) & 1u) return digital ? digital : available;
    return other ? other : available;
}

/* Which tracks' sounds go through the digital stage. Sounds drawn on this
 * engine do; sounds from kits saved before it do not, so they play as saved. */
static uint8_t digitalTracks = (1u << 6) - 1;
/* Which tracks' sounds are widened (speed and colour); likewise only sounds
 * drawn since build 26, so older kits play as saved. */
static uint8_t widenedTracks = (1u << 6) - 1;

/* Sixteenth-note length in tenths of a millisecond, from the sketch's tempo. */
static uint16_t sixteenthTenthsMs = 1087; /* 138 BPM */

/* Each kit draws one flavour, so the treatments of a hold belong together. */
enum { FlavourWarm, FlavourTight, FlavourDark, FlavourBright, FlavourDriven, FlavourSampler, Flavours };
static unsigned kitFlavour, kitStutterTrack, kitPlainTrack;

/* Q15 coefficient of a one-pole low-pass at hz, for a 12 or 24 kHz bake.
 * Only called while a kit is drawn, so the divide is off the audio path. */
static uint16_t onePole(unsigned hz, unsigned rateKhz)
{
    const uint64_t w = 205887ull * hz / (rateKhz * 1000u);  /* 2 pi f / fs, Q15 */
    return (uint16_t)((w << 15) / (32768u + w));
}

static unsigned between(uint32_t *seed, unsigned low, unsigned high)
{
    return low + randomWord(seed) % (high - low + 1);
}

static void drawPreviewFx(unsigned track, uint32_t *seed)
{
    /* Q8 pitch ratios from -3 to +2 semitones. */
    static const uint16_t down[] = {242, 228, 215}, up[] = {271, 287};
    PreviewFx *fx = &previewFx[track];
    const unsigned rateKhz = track == Hat ? 24 : 12;
    // The hat lives above the other tracks' cutoffs: its filters sit three times higher.
    const unsigned octave = track == Hat ? 3 : 1;
    *fx = (PreviewFx){.level = 256, .drive = 256, .makeup = 256, .decayQ8 = 180};
    unsigned ratio = 256;
    // Half the kits leave one track's temporary sound untouched.
    const bool treated = track != kitPlainTrack;
    if (treated) switch (kitFlavour) {
    case FlavourWarm:
        // Rounded top, a little weight.
        fx->lowA = onePole(octave * between(seed, 2200, 4000), rateKhz);
        fx->lowPoles = 1;
        fx->drive = (uint16_t)between(seed, 380, 560);
        if (randomWord(seed) % 2) ratio = down[0];
        break;
    case FlavourTight:
        // Shorter, punchier hits.
        fx->envelopeHold = (uint16_t)(rateKhz * between(seed, 8, 25));
        fx->envelopeMul = (uint16_t)(32768u - 32768u / (rateKhz * between(seed, 25, 70)));
        fx->drive = (uint16_t)between(seed, 256, 360);
        if (randomWord(seed) % 3 == 0) ratio = up[0];
        break;
    case FlavourDark:
        // Low and dubby: down a little, with the top rolled away.
        fx->lowA = onePole(octave * between(seed, 1200, 2600), rateKhz);
        fx->lowPoles = track == Hat ? 1 : 2;
        ratio = down[randomWord(seed) % 3];
        fx->level = 300;  /* the filter takes some level with it */
        break;
    case FlavourBright:
        // Thinner and crisper. The kick keeps its body and only lifts.
        if (track != Kick) {
            fx->highA = onePole(octave * between(seed, 180, 650), rateKhz);
            fx->level = 330;  /* make up what the high-pass takes */
        }
        ratio = up[randomWord(seed) % 2];
        break;
    case FlavourDriven:
        // Saturated like a hot desk channel, not a fuzz box.
        fx->drive = (uint16_t)between(seed, 480, 900);
        fx->lowA = onePole(octave * between(seed, 3500, 4500), rateKhz);
        fx->lowPoles = 1;
        break;
    case FlavourSampler:
        // An old 12-bit sampler: coarse bits, soft top, a slight retune.
        fx->crush = 4;
        fx->lowA = onePole(octave * between(seed, 3000, 4200), rateKhz);
        fx->lowPoles = 2;
        fx->level = 290;
        ratio = randomWord(seed) % 2 ? down[0] : up[0];
        break;
    }
    // A hat's energy is all high: give back what its low-pass takes.
    if (track == Hat && fx->lowPoles) fx->level = (uint16_t)(fx->level * 3 / 2);
    if (fx->drive > 256) {
        // Hold the level roughly where it was: about 1 / sqrt(drive).
        const unsigned d = fx->drive;
        fx->makeup = (uint16_t)((256u * 256u / d + 256u) / 2u);
    }
    // At most one track per kit gets a single repeat on the grid: a ghost
    // double, quieter than the hit.
    if (track == kitStutterTrack) {
        const uint32_t gridFrames = (uint32_t)sixteenthTenthsMs * rateKhz / 10u / 2u;
        const uint32_t sourceGrid = gridFrames * ratio >> 8;
        if (sourceGrid < 4000) {
            fx->span = (uint16_t)sourceGrid;
            fx->repeats = 1;
            fx->decayQ8 = (uint8_t)between(seed, 120, 170);
        }
    }
    fx->step = (uint16_t)(4096u * ratio >> 8);
    fx->repeatsLeft = fx->repeats;
}


static void queuePreview(uint32_t seed)
{
    // About a third of kits are clean, two in five lo-fi on a few tracks,
    // the rest crushed throughout.
    // Flavours in the order of the enum, as percentages: warm, tight, dark,
    // bright, driven, 12-bit sampler.
    static const uint8_t odds[Flavours] = {22, 20, 16, 16, 14, 12};
    unsigned roll = randomWord(&seed) % 100;
    kitFlavour = 0;
    while (kitFlavour < Flavours - 1 && roll >= odds[kitFlavour]) roll -= odds[kitFlavour++];
    kitStutterTrack = randomWord(&seed) % 4 == 0 ? 1 + randomWord(&seed) % (Tracks - 1) : Tracks;
    kitPlainTrack = randomWord(&seed) % 2 ? randomWord(&seed) % Tracks : Tracks;
    for (unsigned track = 0; track < Tracks; ++track) {
        const unsigned total = recipeTotal(track);
        const unsigned original = choice[track];
        const unsigned previous = previewInstalled[track];
        uint32_t available = drawableRecipes(track) & ~(1u << original) & ~(1u << previous);
        available = pickHalf(track, available, &seed);
        (void)total;
        unsigned index = randomWord(&seed) % __builtin_popcount(available);
        for (; index; --index) available &= available - 1;
        previewChoice[track] = __builtin_ctz(available);
        previewSeeds[track] = randomWord(&seed);
        // The next hold's treatment is drawn now and baked into the clip.
        drawPreviewFx(track, &seed);
    }
    previewPending = (1u << Tracks) - 1;
}



void pocket_drums_set_tone_preview(bool held, uint32_t seed)
{
    if (held == previewHeld) return;
    previewHeld = held;
    if (held) {
        nextPreviewSeed = seed ? seed : 1;
        uint32_t draw = nextPreviewSeed;
        for (unsigned track = 0; track < Tracks; ++track) {
            // Give fast re-presses a fresh spectral variation even while the
            // next set of temporary patches is still being prepared.
            const unsigned colour = randomWord(&draw) % 3;
            previewColour[track] = colour + (colour >= previewColour[track]);
        }
        return;
    }

    // Restore the saved tones on release, including a drum already ringing.
    for (unsigned remaining = previewVoices & active; remaining; remaining &= remaining - 1) {
        const unsigned track = __builtin_ctz(remaining);
        const Clip *clip = trackClips[track];
        // A slowed or stuttered temporary hit can outlast the saved clip.
        if (positions[track] >= clipLength(clip)) {
            active &= ~(1u << track);
            continue;
        }
    }
    previewVoices = 0;
    if (previewBuild) {
        building = Tracks;
        previewBuild = false;
    }
    queuePreview(nextPreviewSeed);
}

// Temporary per-track levels and pans, in Q8, for the mix modifier pad.
// Pan gains are a balance law: the centre is 256 on both sides. Everything
// glides in render so a press or release never clicks.
static int16_t trackLevel[Tracks] = {256, 256, 256, 256, 256, 256};
static int16_t levelTarget[Tracks] = {256, 256, 256, 256, 256, 256};
static int16_t panLeft[Tracks] = {256, 256, 256, 256, 256, 256};
static int16_t panRight[Tracks] = {256, 256, 256, 256, 256, 256};
static int16_t panLeftTarget[Tracks] = {256, 256, 256, 256, 256, 256};
static int16_t panRightTarget[Tracks] = {256, 256, 256, 256, 256, 256};

/* Each track's own level, in quarters (1-4), and pan, from -2 (hard left) to
 * +2 (hard right). The temporary mix scales the level and replaces the pan
 * while held; on release every track returns to these. */
static uint8_t mixLevel[Tracks] = {4, 4, 4, 4, 4, 4};
static int8_t mixPan[Tracks];
static bool mixShuffleHeld;

static void panGains(int position, int16_t *left, int16_t *right)
{
    // Balance law: the far side falls to half, then to silence.
    *left = position <= 0 ? 256 : position == 1 ? 128 : 0;
    *right = position >= 0 ? 256 : position == -1 ? 128 : 0;
}

static void applyTrackMix(unsigned track)
{
    levelTarget[track] = (int16_t)(64 * mixLevel[track]);
    panGains(mixPan[track], &panLeftTarget[track], &panRightTarget[track]);
}

/* Silent tracks take their new level and pan at once; sounding ones glide. */
static void settleSilentMix(void)
{
    for (unsigned track = 0; track < Tracks; ++track) {
        if (active & (1u << track)) continue;
        trackLevel[track] = levelTarget[track];
        panLeft[track] = panLeftTarget[track];
        panRight[track] = panRightTarget[track];
    }
}

void pocket_drums_set_mix_shuffle(bool held, uint32_t seed)
{
    mixShuffleHeld = held;
    if (!held) {
        for (unsigned track = 0; track < Tracks; ++track) applyTrackMix(track);
        settleSilentMix();
        return;
    }
    // Deal the tracks into roles in a random order: one or two drop out
    // almost completely, one or two sit far back, one jumps forward, and the
    // rest move around unity. Pans favour the sides, with at least one track
    // hard left and one hard right.
    uint32_t draw = seed ? seed : 1;
    uint8_t order[Tracks] = {0, 1, 2, 3, 4, 5};
    for (unsigned i = Tracks - 1; i; --i) {
        const unsigned j = randomWord(&draw) % (i + 1);
        const uint8_t t = order[i];
        order[i] = order[j];
        order[j] = t;
    }
    const unsigned gone = 1 + randomWord(&draw) % 2;
    const unsigned back = 1 + randomWord(&draw) % 2;
    for (unsigned i = 0; i < Tracks; ++i) {
        const unsigned track = order[i];
        int16_t level;
        if (i < gone) level = (int16_t)(randomWord(&draw) % 14);             /* below -25 dB */
        else if (i < gone + back) level = (int16_t)(40 + randomWord(&draw) % 50); /* -16 to -9 dB */
        else if (i == gone + back) level = (int16_t)(420 + randomWord(&draw) % 90); /* +4 to +6 dB */
        else level = (int16_t)(150 + randomWord(&draw) % 160);               /* -5 to +2 dB */
        // Relative to the track's own level.
        levelTarget[track] = (int16_t)((level * 64 * mixLevel[track]) >> 8);
    }
    // Positions 0..8 from hard left to hard right, 4 the centre.
    static const uint8_t positions[] = {0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 8};
    static const int16_t sides[] = {0, 64, 128, 192, 256};
    for (unsigned i = 0; i < Tracks; ++i) {
        const unsigned track = order[(i + 3) % Tracks];
        unsigned position = positions[randomWord(&draw) % sizeof(positions)];
        if (i == 0) position = 0;
        if (i == 1) position = 8;
        panLeftTarget[track] = position <= 4 ? 256 : sides[8 - position];
        panRightTarget[track] = position >= 4 ? 256 : sides[position];
    }
    settleSilentMix();
}

/* Per-step locks from the step sequencer, set just before a hit and kept for
 * that hit. A locked level and pan are relative to the track's: the level
 * scales the track's (so the track's is the ceiling) and the pan moves the hit
 * from the track's position, both following the track as it changes. A locked
 * reverb send replaces the track's own; drive
 * and crush are added at playback, over whatever the sound has baked in; a
 * hold freezes the hit after its attack and lets the frozen sound ring on as
 * a voice of its own, so later hits of the track play over it. */
typedef struct {
    uint8_t locks, drive, crush, hold;
    int8_t pan;                          /* positions from the track's, -4..4 */
    int16_t level;                       /* Q8 of the track's level, to 256 */
    uint16_t dry, send;
} Hit;

/* A hit's pan gains: the track's position (0..8, 4 the centre, read back from
 * its gains) moved by the hit's lock, up to the hard sides. */
static void hitPan(unsigned track, const Hit *hit, int16_t *left, int16_t *right)
{
    static const int16_t sides[] = {0, 64, 128, 192, 256};
    const int trackLeft = panLeftTarget[track], trackRight = panRightTarget[track];
    int position = trackRight < 256 ? trackRight / 64 : trackLeft < 256 ? 8 - trackLeft / 64 : 4;
    position += hit->pan;
    if (position < 0) position = 0;
    if (position > 8) position = 8;
    *left = position <= 4 ? 256 : sides[8 - position];
    *right = position >= 4 ? 256 : sides[position];
}
static Hit hits[Tracks];
static uint8_t hitArmed, hitHanded;
static uint16_t hitAge[Tracks];          /* output frames since the strike, to 65535 */
static int32_t crushHeld[Tracks];
static uint8_t crushLeft[Tracks];

void pocket_drums_set_hit(unsigned track, unsigned locks, unsigned levelQ8, int pan, unsigned sendAmount,
    unsigned drive, unsigned crush, unsigned hold)
{
    if (track >= Tracks) return;
    if (pan < -4) pan = -4;
    if (pan > 4) pan = 4;
    if (sendAmount > SpringMaxAmount) sendAmount = SpringMaxAmount;
    const unsigned belowDry = sendAmount > SpringDefaultAmount ? sendAmount - SpringDefaultAmount : 0;
    const unsigned range = SpringMaxAmount - SpringDefaultAmount;
    hits[track] = (Hit){
        .locks = (uint8_t)locks,
        .drive = (uint8_t)(drive > 3 ? 3 : drive),
        .crush = (uint8_t)(crush > 3 ? 3 : crush),
        .hold = (uint8_t)(hold > 3 ? 3 : hold),
        .level = (int16_t)(levelQ8 > 256 ? 256 : levelQ8),
        .pan = (int8_t)pan,
        .dry = (uint16_t)(256 - (belowDry * belowDry * 256) / (range * range)),
        .send = (uint16_t)(sendAmount * 8),
    };
    hitArmed |= (uint8_t)(1u << track);
}

void pocket_drums_set_track_level(unsigned track, unsigned quarters)
{
    if (track >= Tracks || quarters < 1 || quarters > 4) return;
    mixLevel[track] = (uint8_t)quarters;
    if (!mixShuffleHeld) applyTrackMix(track);
    settleSilentMix();
}

void pocket_drums_set_track_pan(unsigned track, int position)
{
    if (track >= Tracks || position < -2 || position > 2) return;
    mixPan[track] = (int8_t)position;
    if (!mixShuffleHeld) applyTrackMix(track);
    settleSilentMix();
}

unsigned pocket_drums_track_level(unsigned track)
{
    return track < Tracks ? mixLevel[track] : 4;
}

/* Temporary envelopes, drawn with the temporary mix while the mix pad is
 * held. Each hit can fade in, holds for a while from the strike, then either
 * closes down early or sustains: its tail is lifted until it sits at a
 * drawn fraction of the strike's peak, and rings there until the stored
 * sound runs low, then releases. Gains are Q24; one multiply per sample and
 * no divide. */
typedef struct {
    uint16_t attack;        /* samples of fade-in, 0 for none */
    uint16_t hold;          /* samples from the strike before the shape starts */
    uint16_t rate;          /* Q15 fraction of the gain lost (cut) or gained (sustain) per sample */
    uint16_t sustainQ8;     /* sustain level as a fraction of the strike's peak */
    uint8_t lift;           /* 0: cut, else the lift ceiling in dB */
    uint8_t release;        /* sustain: release time constant, 2^release samples */
    int32_t attackStep;     /* Q24 per sample */
    int32_t ceiling;        /* Q24 lift ceiling */
} EnvelopeShape;

typedef struct {
    EnvelopeShape shape;    /* copied at the strike, so a redraw never jumps a ringing hit */
    uint32_t elapsed;
    int32_t gain;           /* Q24 */
    int32_t attackGain;     /* Q24 */
    int32_t peak;           /* the strike's peak, measured during the hold */
    bool closing;           /* the sustained tail is releasing */
} EnvelopePlay;

/* A sustained tail releases once its stored sound falls under ReleaseLevel
 * (about -46 dBFS before the lift), above the 8-bit clip's noise floor
 * (about -54 dBFS peak), so the floor's hiss is barely raised. */
enum { EnvelopeUnity = 1 << 24, EnvelopeSilent = EnvelopeUnity >> 12, EnvelopeFade = 480, ReleaseLevel = 160 };
/* The drawn shapes, each track's playing hit, and which tracks take a
 * shape: tracks for new hits while held, voices for hits still ringing. */
static struct {
    EnvelopeShape shapes[Tracks];
    EnvelopePlay play[Tracks];
    uint8_t tracks, voices;
} envelopes;

static void drawCut(EnvelopeShape *shape, uint32_t *draw, unsigned holdLow, unsigned holdHigh,
                    unsigned tauLow, unsigned tauHigh)
{
    shape->lift = 0;
    shape->hold = (uint16_t)(24 * between(draw, holdLow, holdHigh));
    // Time constant in ms: the gain falls 1/e every tau.
    shape->rate = (uint16_t)(32768u / (24 * between(draw, tauLow, tauHigh)));
}

typedef struct {
    uint8_t holdLow, holdHigh, riseLow, riseHigh, dbLow, dbHigh, sustainLow, sustainHigh, releaseLow, releaseHigh;
} SustainRange;

static void drawSustain(EnvelopeShape *shape, uint32_t *draw, const SustainRange *r)
{
    // Ceilings from +3 to +30 dB.
    static const uint16_t liftQ8[] = {362, 406, 455, 511, 573, 643, 722, 810, 908, 1019, 1144, 1283, 1440, 1615, 1812, 2033, 2282, 2560, 2872, 3223, 3616, 4057, 4552, 5108, 5731, 6430, 7215, 8095};
    const unsigned db = between(draw, r->dbLow, r->dbHigh);
    shape->lift = (uint8_t)db;
    shape->ceiling = (int32_t)liftQ8[db - 3] << 16;
    shape->hold = (uint16_t)(24 * between(draw, r->holdLow, r->holdHigh));
    // The gain grows by e every rise ms until the tail reaches the sustain level.
    shape->rate = (uint16_t)(32768u / (24 * between(draw, r->riseLow, r->riseHigh)));
    shape->sustainQ8 = (uint16_t)between(draw, r->sustainLow, r->sustainHigh);
    shape->release = (uint8_t)between(draw, r->releaseLow, r->releaseHigh);
}

void pocket_drums_set_envelope_shuffle(bool held, uint32_t seed)
{
    if (!held) {
        // Hits already ringing keep their shape to the end.
        envelopes.tracks = 0;
        return;
    }
    // Each hold is gentle (a quarter of holds), clear (over a third) or bold.
    // The tracks are dealt into roles in a random order: some cut short,
    // some sustained, one closed a little early, and the rest nudged either
    // way. Bold holds choke two or three tracks hard, sustain two close to
    // their strike, and give the rest clear shapes. The attack is at most
    // 4 ms, so every hit still starts at once.
    // Sustain ranges: hold ms, rise ms, ceiling dB, level Q8, release 2^n samples.
    static const SustainRange sustains[3] = {
        {40, 80, 40, 80, 6, 10, 40, 70, 7, 8},       /* gentle: -16 to -11 dB */
        {20, 50, 20, 40, 12, 22, 60, 110, 7, 9},     /* clear: -12 to -7 dB */
        {10, 30, 10, 25, 20, 30, 100, 170, 8, 10},   /* bold: -8 to -3.5 dB */
    };
    static const SustainRange nudge = {40, 100, 50, 150, 4, 9, 30, 50, 7, 8};
    // Cut ranges: hold ms, kick hold ms, time constant ms.
    static const uint8_t cuts[3][6] = {
        {30, 70, 40, 80, 20, 45},
        {10, 35, 25, 45, 10, 30},
        {4, 14, 15, 28, 4, 12},
    };
    uint32_t draw = seed ? seed : 1;
    uint8_t order[Tracks] = {0, 1, 2, 3, 4, 5};
    for (unsigned i = Tracks - 1; i; --i) {
        const unsigned j = randomWord(&draw) % (i + 1);
        const uint8_t t = order[i];
        order[i] = order[j];
        order[j] = t;
    }
    const unsigned roll = randomWord(&draw) % 100;
    const unsigned strength = roll < 25 ? 0 : roll < 60 ? 1 : 2;
    const unsigned shortCount = strength == 0 ? 1 : strength == 1 ? 1 + randomWord(&draw) % 2 : 2 + randomWord(&draw) % 2;
    const unsigned longCount = strength == 0 ? 1 : strength == 1 ? 1 + randomWord(&draw) % 2 : 2;
    const uint8_t *cut = cuts[strength];
    for (unsigned i = 0; i < Tracks; ++i) {
        const unsigned track = order[i];
        EnvelopeShape *shape = &envelopes.shapes[track];
        *shape = (EnvelopeShape){0};
        if (i < shortCount) {
            // A kick keeps its first thump.
            drawCut(shape, &draw, track == Kick ? cut[2] : cut[0], track == Kick ? cut[3] : cut[1], cut[4], cut[5]);
        } else if (i < shortCount + longCount) {
            drawSustain(shape, &draw, &sustains[strength]);
        } else if (strength == 2) {
            // A bold hold leaves nothing as stored: the rest get clear shapes.
            if (randomWord(&draw) % 2) drawSustain(shape, &draw, &sustains[1]);
            else drawCut(shape, &draw, track == Kick ? cuts[1][2] : cuts[1][0], track == Kick ? cuts[1][3] : cuts[1][1],
                         cuts[1][4], cuts[1][5]);
        } else if (i == shortCount + longCount) {
            drawCut(shape, &draw, 60, 140, 40, 100);
        } else if (randomWord(&draw) % 2) {
            drawSustain(shape, &draw, &nudge);
        } else {
            drawCut(shape, &draw, 120, 220, 60, 150);
        }
        const unsigned fade = randomWord(&draw) % 20;
        if (fade >= 18) shape->attack = (uint16_t)between(&draw, 48, 96);      /* 2-4 ms */
        else if (fade >= 11) shape->attack = (uint16_t)between(&draw, 8, 48); /* 0.3-2 ms */
        if (shape->attack) shape->attackStep = EnvelopeUnity / shape->attack;
    }
    envelopes.tracks = (1u << Tracks) - 1;
}

/* Apply a shaped hit's envelope to one block. Returns true once a cut hit
 * has faded out. length is the frames the hit lasts, for a sustained tail's
 * last 20 ms fade. */
#ifdef ARDUINO_ARCH_BR25
__attribute__((noinline))
#endif
static bool shapeBlock(unsigned track, int32_t *samples, unsigned size, unsigned position, unsigned length)
{
    EnvelopePlay *play = &envelopes.play[track];
    const EnvelopeShape *shape = &play->shape;
    int32_t gain = play->gain, attackGain = play->attackGain;
    uint32_t elapsed = play->elapsed;
    const int32_t rate = shape->rate;
    bool grow = false;
    if (shape->lift) {
        int32_t peak = 0;
        for (unsigned i = 0; i < size; ++i) if (abs32(samples[i]) > peak) peak = abs32(samples[i]);
        if (elapsed < shape->hold) {
            if (peak > play->peak) play->peak = peak;
        } else if (!play->closing) {
            if (peak < ReleaseLevel) play->closing = true;
            // Grow only while the lifted tail is under the sustain level, so
            // the gain never pumps down within a low drum's cycle.
            const int32_t target = (play->peak * shape->sustainQ8) >> 8;
            grow = ((peak * (gain >> 14)) >> 10) < target;
        }
    }
    const bool closing = play->closing;
    for (unsigned i = 0; i < size; ++i, ++elapsed) {
        if (elapsed >= shape->hold) {
            if (closing) {
                gain -= (gain - EnvelopeUnity) >> shape->release;
            } else if (shape->lift) {
                if (grow) {
                    gain += ((gain >> 8) * rate) >> 7;
                    if (gain > shape->ceiling) gain = shape->ceiling;
                }
            } else {
                const int32_t change = ((gain >> 8) * rate) >> 7;
                gain -= change > 0 ? change : 1;
                if (gain < EnvelopeSilent) {
                    for (; i < size; ++i) samples[i] = 0;
                    play->gain = 0;
                    return true;
                }
            }
        }
        int32_t total = gain;
        if (attackGain < EnvelopeUnity) {
            attackGain += shape->attackStep;
            if (attackGain > EnvelopeUnity) attackGain = EnvelopeUnity;
            total = (total >> 12) * (attackGain >> 12);
        }
        // Lifted gains reach 31.6: Q10 keeps the product in range.
        int32_t sample = total > EnvelopeUnity ? (samples[i] * (total >> 14)) >> 10 : (samples[i] * (total >> 12)) >> 12;
        if (shape->lift) {
            const unsigned at = position + i;
            const unsigned left = at < length ? length - at : 0;
            if (left < EnvelopeFade) sample = (sample * (int32_t)((left * 137u) >> 4)) >> 12;
        }
        samples[i] = sample;
    }
    play->gain = gain;
    play->attackGain = attackGain;
    play->elapsed = elapsed;
    return false;
}

int pocket_drums_track_pan(unsigned track)
{
    return track < Tracks ? mixPan[track] : 0;
}

unsigned pocket_drums_track_pan_cc(unsigned track)
{
    if (track >= Tracks) return 64;
    const int left = panLeftTarget[track], right = panRightTarget[track];
    if (right < 256) return (unsigned)(right >> 2);                 /* 0 hard left, 64 centre */
    if (left < 256) return 64u + (unsigned)((63 * (256 - left)) >> 8); /* 127 hard right */
    return 64;
}

static unsigned spread(uint32_t *seed, unsigned nominal, unsigned percent)
{
    const unsigned span = nominal * percent / 100u;
    return nominal - span + randomWord(seed) % (2 * span + 1);
}

static inline uint32_t phaseStep(unsigned hz, unsigned rate)
{
    return hz * (rate == 24 ? 178957u : 357914u);
}

static inline uint16_t loss(unsigned ms, unsigned rate) { return (rate == 24 ? 18864u : 37728u) / ms; }
static inline int32_t oscillator(uint32_t phase) { return wave[phase >> 23]; }
static inline int32_t decay(int32_t level, uint16_t loss)
{
    return level - ((level * loss + 65535) >> 16);
}

#if POCKET_WAVEFOLD
static inline int32_t foldTransfer(int32_t sample)
{
    const int32_t segment = (int32_t)(((uint32_t)sample + 4096u) & 16383u) - 8192;
    return 4096 - abs32(segment);
}

static int32_t foldVoice(const Generator *g, int32_t sample, int32_t envelope, int32_t motion)
{
    const FoldPatch *patch = &foldPatches[building];
#if POCKET_WAVEFOLD >= 3
    // Sweep across several turns of the transfer while the strike rings.
    const int32_t sweep = oscillator(g->foldSweep);
    const int32_t bias = (motion >> 1) + (sweep >> 1) + patch->bias * 104;
    const int32_t drive = 6400 + ((envelope * (48 + patch->drive)) >> 4) + (sweep + 4096) * 3;
    const int32_t first = foldTransfer(((sample * drive) >> 12) + bias) - foldTransfer(bias);
    const int32_t skew = (motion >> 1) - (bias >> 2);
    const int32_t second = ((first * (32 + patch->curve)) >> 4) - (sample >> 1);
    return foldTransfer(second + skew) - foldTransfer(skew);
#else
    const int32_t accent = envelope + (motion >> 2);
    const int32_t contour = accent < 0 ? 0 : accent;
    const int32_t bias = patch->bias * 73 + (int32_t)(g->variant & 3u) * 467 - 620 + (motion >> 3);
    const int32_t drive = 3968 + (((patch->drive + 3 * g->variant) * contour) >> 4);
    const int32_t folded = foldTransfer(((sample * drive) >> 12) + bias) - foldTransfer(bias);
#if POCKET_WAVEFOLD >= 2
    // Offset the second transfer so the first stage's turning points cross
    // its thresholds at different points in the modulation cycle.
    const int32_t skew = (motion >> 1) - (bias >> 1);
    const int32_t second = ((folded * (patch->curve + (contour >> 9))) >> 4) + (sample >> 1);
    return foldTransfer(second + skew) - foldTransfer(skew);
#else
    return folded;
#endif
#endif
}
#endif

static void setTone(Generator *g, unsigned index, Mode p, unsigned tune)
{
    Tone *t = &g->tone[index];
    t->step = phaseStep(p.hz * tune / 100, g->rate);
    t->loss = loss(spread(&g->rng, p.ms, 14), g->rate);
    t->env = p.level;
}

static inline int32_t tone(Tone *t, uint32_t bend)
{
    const int32_t sample = (oscillator(t->phase) * t->env) >> 12;
    t->phase += t->step + bend;
    t->env = decay(t->env, t->loss);
    return sample;
}

// u / (1 + 2u) in Q12 for u = extra / limit in sixteenths, from 0 to 4.
static const uint16_t softKnee[65] = {
    0, 228, 410, 559, 683, 788, 878, 956, 1024, 1084, 1138, 1186, 1229,
    1268, 1303, 1336, 1365, 1393, 1418, 1441, 1463, 1483, 1502, 1519, 1536, 1552,
    1566, 1580, 1593, 1605, 1617, 1628, 1638, 1648, 1658, 1667, 1676, 1684, 1692,
    1699, 1707, 1714, 1720, 1727, 1733, 1739, 1745, 1750, 1755, 1761, 1766, 1770,
    1775, 1779, 1784, 1788, 1792, 1796, 1800, 1803, 1807, 1811, 1814, 1817, 1820,
};

static inline __attribute__((always_inline)) int32_t shaped(int32_t sample, int32_t limit)
{
    // Pass the middle of the wave at full slope, then round the driven peaks:
    // limit + extra * limit / (limit + 2 * extra), without a hardware divide.
    // The reciprocal folds to a constant because every caller passes one.
    const int32_t magnitude = abs32(sample);
    if (magnitude <= limit) return sample;
    const uint32_t extra = (uint32_t)(magnitude - limit);
    const uint32_t reciprocal = (1u << 20) / (uint32_t)limit;
    uint32_t u = (extra * reciprocal) >> 12; /* Q8 */
    if (u > (64u << 4) - 1) u = (64u << 4) - 1;
    const unsigned index = u >> 4, fraction = u & 15u;
    const int32_t knee = softKnee[index] + (((softKnee[index + 1] - softKnee[index]) * (int32_t)fraction) >> 4);
    const int32_t value = limit + ((limit * knee) >> 12);
    return sample < 0 ? -value : value;
}

#if POCKET_DIGITAL_DRIVE
static void setDigitalDrive(Generator *g, const DigitalPatch *p)
{
    DigitalDrive *d = &g->digital;
    const unsigned rate = 1000u * g->rate;
    const unsigned fine = (g->variant * 137u) % 491u;
    d->step = (p->tailHz + fine) * 65536u / rate;
    d->sweep = (p->attackHz - p->tailHz) * 65536u / rate;
    d->clock = UINT16_MAX;
    d->quantize = 14 - p->bits + (g->variant & 1u);
    d->drive = p->drive;
    d->wet = p->wet;
    d->bias = p->bias * 280;
    d->zero = shaped(d->bias, 8500);
}

static int32_t digitalSample(Generator *g, int32_t sample, int32_t envelope)
{
    DigitalDrive *d = &g->digital;
    const DigitalPatch *p = &digitalPatches[building];
    d->low += (sample - d->low) >> 3;
    const unsigned contour = (unsigned)clamp(envelope, 4096);
    const unsigned clock = d->clock + d->step + ((d->sweep * contour) >> 12);
    d->clock = (uint16_t)clock;
    if (clock >= 65536u) {
        const int32_t edge = sample + (((sample - d->low) * p->emphasis) >> 4);
        const int32_t excitation = ((clamp(edge, 24000) * (16 + d->drive)) >> 4) + d->bias;
        const int32_t driven = shaped(excitation, 8500) - d->zero;
        // Center the digital steps around zero so the crusher can fall silent.
        const int32_t quantum = 1 << d->quantize;
        const int32_t rounded = ((abs32(driven) + (quantum >> 1)) >> d->quantize) * quantum;
        d->held = driven < 0 ? -rounded : rounded;
    }
    d->filtered += (d->held - d->filtered) >> 2;
    const int32_t colour = d->held + (((d->filtered - d->held) * p->damping) >> 4);
    return sample + (((colour - sample) * d->wet) >> 5);
}
#endif

static inline int32_t clockNoise(Generator *g)
{
    g->clockPhase += g->clockStep;
    if (g->clockPhase < g->clockStep) {
        g->held = (int32_t)(randomWord(&g->rng) >> 19) - 4096;
        ++g->tick;
    }
    return g->held;
}

static void setMetal(Generator *g, const MetalPatch *patch)
{
    MetalVoice *v = &g->metal;
    uint32_t seed = g->rng ^ 0x741d9b21u;
    if (!seed) seed = 1;
    v->patch = patch;
#if POCKET_RECIPE_BANK
    v->coupling = patch->cross;
#endif
    v->carrierStep = phaseStep(spread(&seed, patch->carrier, 9), g->rate);
    v->modStep = phaseStep(spread(&seed, patch->modulator, 14), g->rate);
    v->modPhase = randomWord(&seed);
    v->envelope = 4096;
    v->loss = loss(spread(&seed, patch->strikeMs, 12), g->rate);
#if POCKET_WAVEFOLD >= 3
    v->carrierStep = (v->carrierStep / 8) * 5;
    v->modStep = (v->modStep / 5) * 3;
    const unsigned strikeMs = building == Hat ? patch->strikeMs : patch->strikeMs * 3;
    v->loss = loss(strikeMs, g->rate);
#endif
    for (unsigned i = 0; i < 2; ++i) {
        StringLoop *loop = &v->loop[i];
        const unsigned hz = spread(&seed, patch->loopHz[i], 9);
        // Compensate for the fractional delay introduced by loop averaging.
        loop->delayQ8 = g->rate * 256000u / hz - patch->damping * 8;
        const unsigned ms = spread(&seed, patch->ringMs, 13);
        const unsigned lossQ8 = (1770u * (loop->delayQ8 >> 8)) / (g->rate * ms);
        loop->gainQ8 = 255 - lossQ8;
    }
}

static inline int32_t fractionalTap(const int16_t *samples, unsigned delayQ8, unsigned frame)
{
    const unsigned i = (frame - (delayQ8 >> 8)) & (StringFrames - 1);
    const int32_t a = samples[i];
    const int32_t b = samples[(i - 1) & (StringFrames - 1)];
    return a + (((b - a) * (int32_t)(delayQ8 & 255)) >> 8);
}

#if POCKET_RECIPE_BANK
static inline int32_t disperse(StringLoop *loop, int32_t sample)
{
    const int32_t output = loop->dispersionState + ((loop->dispersion * sample) >> 8);
    loop->dispersionState = sample - ((loop->dispersion * output) >> 8);
    return output;
}

static inline int32_t collision(Generator *g, int32_t impulse, int32_t threshold)
{
    if (impulse > threshold) g->collision = 4096;
    g->collision = decay(g->collision, g->rate == 24 ? 1684 : 2600);
    return g->collision;
}
#endif

static int32_t metalSample(Generator *g, int32_t struck)
{
    MetalVoice *v = &g->metal;
    const MetalPatch *p = v->patch;
    int32_t a = fractionalTap(v->loop[0].samples, v->loop[0].delayQ8, g->frame);
    int32_t b = fractionalTap(v->loop[1].samples, v->loop[1].delayQ8, g->frame);
#if POCKET_RECIPE_BANK
    if (v->loop[0].dispersion) {
        a = disperse(&v->loop[0], a);
        b = disperse(&v->loop[1], b);
    }
#endif
    const int32_t returnSignal = a - b;
    const int32_t delta = returnSignal - v->previousReturn;
    v->previousReturn = returnSignal;

    // The evolving FM spectrum excites both strings. Their motion also bends
    // the carrier while the strike is active.
    const int32_t mod = oscillator(v->modPhase);
    int32_t modEnvelope = v->envelope;
#if POCKET_RECIPE_BANK
    if (v->modLoss) {
        modEnvelope = v->modEnvelope;
        v->modEnvelope = decay(v->modEnvelope, v->modLoss);
    }
#endif
    const int32_t index = (p->index * modEnvelope) >> 12;
    const uint32_t modulation = (uint32_t)(mod * index) * 32768u;
    const uint32_t returnMod = (uint32_t)clamp(a - b, 8192) * 16384u;
    int32_t carrier = oscillator(v->carrierPhase + modulation + returnMod);
#if POCKET_WAVEFOLD
    const int32_t bend = clamp(mod + (returnSignal >> 1), 6144);
    const int32_t folded = foldVoice(g, carrier, v->envelope, bend);
    // A gate darkens the folded source as the strike releases.
    g->foldTone += ((folded - g->foldTone) * (8 + (v->envelope >> 8))) >> 5;
#if POCKET_WAVEFOLD >= 3
    carrier = folded + (g->foldTone >> 1);
#else
    carrier = ((2 * g->foldTone + folded) * 5461) >> 14;
#endif
#endif
    const int32_t fm = (carrier * v->envelope) >> 12;
    v->carrierPhase += v->carrierStep;
    v->modPhase += v->modStep;
    v->envelope = decay(v->envelope, v->loss);

    const int32_t smoothedA = a + (((v->loop[0].previousTap - a) * p->damping) >> 5);
    const int32_t smoothedB = b + (((v->loop[1].previousTap - b) * p->damping) >> 5);
    v->loop[0].previousTap = a;
    v->loop[1].previousTap = b;
    // Coupling trades energy between the loops. The sum of the two weights
    // stays at unity, and each loop has its own loss.
#if POCKET_RECIPE_BANK
    const unsigned coupling = v->coupling;
#else
    const unsigned coupling = p->cross;
#endif
    const int32_t cross = ((smoothedB - smoothedA) * (int32_t)coupling) >> 7;
    const int32_t feedbackA = ((smoothedA + cross) * v->loop[0].gainQ8) >> 8;
    const int32_t feedbackB = ((smoothedB - cross) * v->loop[1].gainQ8) >> 8;
    const int32_t contact = clamp(struck, 16000) >> (p->input >= 8 ? 4 : 5);
    int32_t excitation = (fm * p->input) >> 4;
#if POCKET_WAVEFOLD >= 2
    // The string return also drives folds in the exciter, under the strike
    // envelope, so the two resonators break up differently as they settle.
    const int32_t crossed = foldVoice(g, (returnSignal >> 1) + (fm >> 1), v->envelope, mod >> 1);
    excitation += (crossed * v->envelope) >> 13;
#endif
#if POCKET_RECIPE_BANK
    if (v->strikePosition) {
        const unsigned history = g->frame & (COUNT_OF(v->strikeHistory) - 1);
        const unsigned tap = (history - v->strikePosition) & (COUNT_OF(v->strikeHistory) - 1);
        const int32_t delayed = v->strikeHistory[tap];
        v->strikeHistory[history] = (int16_t)clamp(excitation, 16000);
        excitation -= (3 * delayed) >> 2;
    }
#endif
    const unsigned write = g->frame & (StringFrames - 1);
    v->loop[0].samples[write] = (int16_t)clamp(feedbackA + excitation + contact, 12000);
    v->loop[1].samples[write] = (int16_t)clamp(feedbackB - (excitation >> 1) + contact, 12000);

    const int32_t returnMix = building == Hat ? 2 * delta : 2 * returnSignal + delta;
#if POCKET_WAVEFOLD >= 3
    const int32_t voice = building == Hat ? 4 * (fm - ((g->foldTone * v->envelope) >> 12)) : 5 * fm;
    return ((returnMix + voice) * (p->wet + 7)) >> 4;
#else
    return ((returnMix + 2 * fm) * p->wet) >> 4;
#endif
}

#if POCKET_SHORT_DELAYS
static int32_t shortDelaySample(Generator *g, int32_t input)
{
    ShortDelay *edge = &g->edge;
    const ShortDelayPatch *p = &shortDelayPatches[building];
    edge->low += (input - edge->low) >> (building == Kick ? 2 : 3);
    const int32_t source = input - edge->low;

    const int32_t motion = (oscillator(edge->motionPhase) * p->sweep) >> (g->rate == 24 ? 3 : 4);
    edge->motionPhase += edge->motionStep;
    const unsigned sweptQ8 = (unsigned)((int32_t)edge->firstQ8 + motion);
    const int32_t first = fractionalTap(edge->samples, sweptQ8, g->frame);
    const int32_t second = fractionalTap(edge->samples, edge->secondQ8, g->frame);
    edge->loopLow += (first - edge->loopLow) >> 3;
    const int32_t feedback = ((first - (edge->loopLow >> 1)) * p->feedback) >> 5;
    edge->samples[g->frame & (StringFrames - 1)] = (int16_t)shaped(source + feedback, 11500);

    const int32_t comb = first - ((second * (building == Circuit ? -18 : 18)) >> 5);
    return (comb * p->wet) >> 5;
}
#endif

void pocket_drums_init(void)
{
    springReset(&masterSpring);
    for (unsigned i = 0; i < 512; ++i) {
        const unsigned p = (i + 128) & 511u;
        const int32_t t = ((p < 256 ? (int32_t)p : 512 - (int32_t)p) - 128) * 32;
        wave[i] = (t * (8192 - abs32(t))) >> 12;
    }
    for (unsigned i = 0; i < Tracks; ++i) {
        trackSpring[i] = (TrackSpring){256, 256, 256, 256, SpringDefaultAmount};
        trackClips[i] = &clips[i];
        choice[i] = 0;
        previewChoice[i] = 0;
        previewInstalled[i] = 0;
        previewColour[i] = 0;
        previewFx[i] = (PreviewFx){.step = i == Hat ? 4096 : 2048, .level = 256, .gain = 256};
        remainingRecipes[i] = drawableRecipes(i) & ~1u;
        seeds[i] = 0x9f30c8abu + i * 0x12f57u;
    }
    replacement = &clips[Tracks];
    building = Tracks;
    active = audition = 0;
    previewReady = previewVoices = 0;
    previewHeld = previewBuild = false;
    pending = (1u << Tracks) - 1;
    queuePreview(0x826af541u);
}

void pocket_drums_randomize(unsigned track, uint32_t seed)
{
    if (track >= Tracks) return;
    if (!seed) seed = 1;
    const uint32_t previous = 1u << choice[track];
    // A coin picks the digital voices or the rest. Each half is its own bag:
    // no recipe repeats until its half has been drawn through.
    const uint32_t digital = digitalRecipes(track) & drawableRecipes(track);
    const uint32_t half = (randomWord(&seed) & 1u) && digital ? digital : drawableRecipes(track) & ~digital;
    uint32_t available = remainingRecipes[track] & half & ~previous;
    if (!available) {
        remainingRecipes[track] |= half;
        available = remainingRecipes[track] & half & ~previous;
    }
    if (!available) available = drawableRecipes(track) & ~previous;
    unsigned draw = randomWord(&seed) % __builtin_popcount(available);
    for (; draw; --draw) available &= available - 1;
    choice[track] = __builtin_ctz(available);
    remainingRecipes[track] &= ~(1u << choice[track]);
    // The widening's speed band (bits 0-2) and colour (bits 3-5) step far
    // from the last draw's, so consecutive draws do not land side by side.
    static uint8_t drawCount[Tracks];
    const unsigned count = ++drawCount[track];
    seed = (seed & ~0x3Fu) | ((count * 5u) & 7u) | (((count * 3u + (seed >> 29)) & 7u) << 3);
    if (!seed) seed = 1;
    seeds[track] = seed;
    digitalTracks |= 1u << track;
    widenedTracks |= 1u << track;
    pending |= 1u << track;
    editRequested |= 1u << track;
}

void pocket_drums_trigger(uint8_t tracks)
{
    tracks &= (1u << Tracks) - 1;
    previewVoices &= ~tracks;
    if (previewHeld) previewVoices |= tracks & previewReady;
    for (unsigned remaining = tracks; remaining; remaining &= remaining - 1) {
        const unsigned track = __builtin_ctz(remaining);
        positions[track] = 0;
        next[track] = 0;
        if (!(hitArmed & (1u << track))) hits[track] = (Hit){0};
        hitAge[track] = 0;
        crushLeft[track] = 0;
        editStates[track] = (EditState){.step = 65536, .gain = 4096};
        // Only playback state: the treatment may be mid-bake for this track.
        previewPlay[track] = (PreviewPlay){0};
        if (envelopes.tracks & (1u << track)) {
            EnvelopePlay *play = &envelopes.play[track];
            play->shape = envelopes.shapes[track];
            play->elapsed = 0;
            play->gain = EnvelopeUnity;
            play->attackGain = play->shape.attack ? 0 : EnvelopeUnity;
            play->peak = 0;
            play->closing = false;
        }
    }
    envelopes.voices = (envelopes.voices & ~tracks) | (tracks & envelopes.tracks);
    hitArmed &= (uint8_t)~tracks;
    hitHanded &= (uint8_t)~tracks;
    active |= tracks;
}

void pocket_drums_audition(unsigned track)
{
    if (track >= Tracks) return;
    const unsigned bit = 1u << track;
    if ((pending & bit) || (!previewBuild && building == track)) audition |= bit;
    else pocket_drums_trigger(bit);
}

#if POCKET_RECIPE_BANK
static void setKickCharacter(Generator *g, const KickCharacter *p)
{
    g->kickCharacter = p;
    // Keep pitch, length and edge inside each character's useful range.
    const int32_t draw = (int32_t)spread(&g->rng, 100, 8) - 100;
    const unsigned bodyPitch = (unsigned)(100 + draw);
    const unsigned length = p->ms * (unsigned)(100 - draw) / 100u;
    setTone(g, 0, (Mode){p->hz, length, p->level}, bodyPitch);
    setTone(g, 1, (Mode){p->tokHz, p->tokMs, p->tokLevel}, (unsigned)(100 + 2 * draw));
    g->tone[1].phase = 0xc0000000u;
    g->phaseDrop = phaseStep(spread(&g->rng, p->sweepHz, 10), g->rate);
    g->bendDrop = phaseStep(p->drive ? 17 : 10, g->rate);
}

static void setMaterial(Generator *g, unsigned track)
{
    const Material *m = &materials[track][g->material - 1];
    // A brighter draw also shortens the strike, within the material's range.
    const unsigned tilt = spread(&g->rng, 100, 5);
    const unsigned pitch = m->pitch * tilt / 100u;
    const unsigned strikeTime = m->strikeTime * 100u / tilt;
    for (unsigned i = 0; i < COUNT_OF(g->tone); ++i) {
        Tone *tone = &g->tone[i];
        tone->step = (tone->step / 100) * pitch;
        tone->loss = tone->loss * 100u / m->bodyTime;
    }
    g->envLoss = g->envLoss * 100u / strikeTime;
    g->clockStep = (g->clockStep / 100) * m->clock;
    if (track != Kick) {
        MetalVoice *v = &g->metal;
        v->carrierStep = (v->carrierStep / 100) * pitch;
        v->modStep = (v->modStep / 100) * m->clock;
        v->loss = v->loss * 100u / strikeTime;
        v->modEnvelope = 4096;
        v->modLoss = loss(v->patch->strikeMs * (3 + g->material) / 4, g->rate);
        for (unsigned i = 0; i < 2; ++i) {
            StringLoop *loop = &v->loop[i];
            const unsigned lossQ8 = (255 - loop->gainQ8) * 100u / m->ringTime;
            loop->gainQ8 = 255 - lossQ8;
            loop->delayQ8 = loop->delayQ8 * 100u / pitch;
        }
        if (track == Plate || track == Impact) {
            v->strikePosition = 3 + 2 * g->material + (g->variant & 3u);
            v->loop[0].dispersion = 31 + 23 * g->material + 5 * g->variant;
            v->loop[1].dispersion = -(19 + 17 * g->material + 4 * g->variant);
            v->coupling += g->material * 2;
        }
    }
#if POCKET_DIGITAL_DRIVE
    DigitalDrive *d = &g->digital;
    d->step = d->step * m->clock / 100u;
    d->sweep = d->sweep * m->clock / 100u;
    d->quantize = (int)d->quantize + m->crush;
    d->drive = (int)d->drive + m->drive;
    d->wet = (int)d->wet + m->wet;
#endif
    switch (track) {
    case Kick: {
        g->tone[1].loss = g->tone[1].loss * m->bodyTime / strikeTime;
        if (g->material == 3) g->bendDrop += phaseStep(23, g->rate);
        const unsigned character = kickCharacterIds[g->material][g->variant];
        if (character) setKickCharacter(g, &kickCharacters[character - 1]);
        break;
    }
    case Snare:
        if (g->material == 2) g->eventA = (14 + 2 * g->variant) * g->rate;
        break;
    case Hat:
        if (g->material == 1) g->eventA = 0;
        if (g->material == 2) g->eventA = (18 + 2 * g->variant) * g->rate;
        if (g->material == 3) g->eventA = (11 + 3 * g->variant) * g->rate;
        break;
    case Plate:
        if (g->material == 3) g->eventA = (27 + 3 * g->variant) * g->rate;
        break;
    case Circuit:
        if (g->material == 2) g->shiftRegister = (g->shiftRegister & 0x7fffu) | 1u;
        if (g->material == 3) g->shiftRegister = (g->shiftRegister & 0x7fu) | 1u;
        break;
    default:
        if (g->material == 1) g->eventA = g->eventB = 0;
        else g->eventA = (10 + 3 * g->variant) * g->rate;
        if (g->material == 3) g->eventB = (30 + 6 * g->variant) * g->rate;
        break;
    }
}
#endif

/* ---- Extra voice families on the shared resonator core ---- */

// 2*sin(pi*F/fs) in Q14 from the cubic series. Modes above about a third of
// the sample rate return zero and stay silent.
static int32_t modeCoefficient(uint32_t hz, unsigned rate)
{
    const int32_t w = (int32_t)(hz * 51472u / (rate * 1000u));
    if (w > 17000 || w < 1) return 0;
    const int32_t w3 = (((w * w) >> 14) * w) >> 14;
    return 2 * w - w3 / 3;
}

// 2^(step/16) in Q12 for step in [-48, 48]: three octaves either way.
static uint32_t octaveRatio(int step)
{
    static const uint16_t fraction[16] = {
        4096, 4277, 4467, 4664, 4871, 5087, 5312, 5547,
        5793, 6049, 6317, 6597, 6889, 7194, 7512, 7845,
    };
    int octave = step >> 4;
    const uint32_t value = fraction[step & 15];
    return octave >= 0 ? value << octave : value >> -octave;
}

static void setMode(Generator *g, unsigned index, uint32_t hz, unsigned ms, int inGain, int outGain)
{
    Resonator *r = &g->res;
    r->base[index] = modeCoefficient(hz, g->rate);
    r->loss[index] = loss(ms < 2 ? 2 : ms, g->rate);
    r->inGain[index] = (int16_t)inGain;
    r->outGain[index] = (int16_t)(r->base[index] ? outGain : 0);
}

static inline int32_t resonate(Resonator *r, int32_t input)
{
    int32_t out = 0;
    for (unsigned i = 0; i < r->count; ++i) {
        int32_t f = r->base[i];
        if (r->bend) {
            f += (f * r->bend) >> 12;
            if (f > 30000) f = 30000;
        }
        int32_t x = r->x[i], y = r->y[i];
        y += (input * r->inGain[i]) >> 12;
        x += (f * y) >> 14;
        y -= (f * x) >> 14;
        x -= (x * r->loss[i]) >> 16;
        y -= (y * r->loss[i]) >> 16;
        r->x[i] = clamp(x, 32767);
        r->y[i] = clamp(y, 32767);
        out += (r->x[i] * r->outGain[i]) >> 12;
    }
    return out;
}

static int32_t whiteNoise(Generator *g) { return (int32_t)(randomWord(&g->rng) >> 16) - 32768; }

/* Mode ratio sets in Q12. */
static const uint16_t membraneRatios[] = {4096, 6525, 8749, 9400, 10867, 11948, 12923, 14336};
static const uint16_t barRatios[] = {4096, 11288, 22135, 36590, 54641};
static const uint16_t bellRatios[] = {2048, 4096, 4915, 6144, 8192, 10240, 12288, 17203};

// Draw a modal bank. Higher modes decay faster; the strike position shapes
// how strongly each mode is excited.
static void drawModes(Generator *g, unsigned hz, unsigned ms, unsigned count, unsigned flavor)
{
    Resonator *r = &g->res;
    uint32_t *seed = &g->rng;
    const unsigned lossPercent = between(seed, 60, 95);
    const uint32_t position = randomWord(seed);
    int32_t stretch = 4096, stiffness = (int32_t)between(seed, 0, 900) - (flavor == FlavorStiff ? 300 : 0);
    uint32_t cluster = 4096;
    unsigned time = ms;
    r->count = (uint8_t)count;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t ratio;
        switch (flavor) {
        case FlavorMembrane: case FlavorBoing: ratio = membraneRatios[i % COUNT_OF(membraneRatios)]; break;
        case FlavorBar: case FlavorWood: ratio = barRatios[i % COUNT_OF(barRatios)] << (i / COUNT_OF(barRatios)); break;
        case FlavorBell: ratio = bellRatios[i % COUNT_OF(bellRatios)]; break;
        case FlavorStiff:
            // Rings-style stiffness: positive spreads partials like a bar,
            // negative squeezes them into clusters.
            ratio = (uint32_t)((int32_t)(i + 1) * stretch);
            stretch += stiffness;
            if (stretch < 2048) stretch = 2048;
            stiffness = stiffness * (stiffness < 0 ? 93 : 98) / 100;
            break;
        default: // Random inharmonic cluster.
            ratio = cluster;
            cluster += cluster * between(seed, 5, 60) / 100;
            break;
        }
        // Small per-draw detune keeps two draws of one set apart.
        ratio = ratio * spread(seed, 100, 3) / 100;
        const int strike = 1024 + ((abs32(oscillator(position * (i + 1) + 0x40000000u)) * 3) >> 2);
        const int sign = (randomWord(seed) & 7u) == 0 ? -1 : 1;
        setMode(g, i, (uint32_t)((uint64_t)hz * ratio >> 12), time, strike, sign * (4096 - (int)i * 220));
        time = time * lossPercent / 100;
    }
    r->gain = 4096 * 3 / (count + 2);
}

static void startDigitalVoice(Generator *g, unsigned track, unsigned flavor);

static void startVoice(Generator *g, unsigned track, const ExtraVoice *voice)
{
    if (voice->family == VoiceDigital) {
        startDigitalVoice(g, track, voice->flavor);
        return;
    }
    Resonator *r = &g->res;
    uint32_t *seed = &g->rng;
    g->voice = voice->family;
    g->variant = 0;
#if POCKET_RECIPE_BANK
    g->material = 0;
#endif
    r->flavor = voice->flavor;
    // Burst defaults: a short click into the resonators.
    r->burstLevel = (int32_t)between(seed, 9000, 20000);
    r->burstLoss = loss(between(seed, 1, 6), g->rate);
    r->burstColour = (uint8_t)between(seed, 1, 6);
    switch (voice->flavor) {
    case FlavorBoing:
        drawModes(g, between(seed, 42, 92), between(seed, 220, 460), between(seed, 3, 5), FlavorBoing);
        r->bend = (int32_t)between(seed, 1600, 5200);
        r->bendLoss = loss(between(seed, 14, 70), g->rate);
        r->gain = 4096;
        break;
    case FlavorMembrane:
        drawModes(g, between(seed, 140, 330), between(seed, 70, 260), between(seed, 5, 8), FlavorMembrane);
        r->bend = (int32_t)between(seed, 0, 700);
        r->bendLoss = loss(between(seed, 10, 40), g->rate);
        r->hissLevel = (int32_t)between(seed, 6000, 16000);
        r->hissLoss = loss(between(seed, 50, 220), g->rate);
        r->gain = r->gain * 3 / 2;
        break;
    case FlavorHatCluster:
        drawModes(g, between(seed, 2400, 6200), between(seed, 30, 380), between(seed, 7, 10), FlavorCluster);
        r->hissLevel = (int32_t)between(seed, 2000, 9000);
        r->hissLoss = loss(between(seed, 20, 160), g->rate);
        r->burstColour = 0;
        break;
    case FlavorBar: case FlavorBell: case FlavorStiff: case FlavorCluster:
        drawModes(g, between(seed, 170, 920), between(seed, 160, 470), between(seed, 6, 10), voice->flavor);
        r->bend = (randomWord(seed) & 3u) == 0 ? (int32_t)between(seed, 100, 650) : 0;
        r->bendLoss = loss(between(seed, 20, 120), g->rate);
        break;
    case FlavorWood:
        drawModes(g, between(seed, 260, 1250), between(seed, 25, 160), between(seed, 3, 5), FlavorWood);
        r->burstColour = (uint8_t)between(seed, 3, 7);
        r->gain *= 3;
        break;
    case FlavorDense: case FlavorBright: case FlavorWires: {
        // Dust: sparse grains, each retuning three resonators.
        const bool bright = voice->flavor == FlavorBright;
        r->count = 3;
        r->centre = bright ? between(seed, 3000, 9000) : voice->flavor == FlavorWires ? between(seed, 1500, 4500)
                                                                                      : between(seed, 350, 5000);
        r->spread = (uint8_t)between(seed, 0, 48);
        const unsigned grains = between(seed, 4, bright ? 260 : 180); // per 100 ms
        r->density = (uint32_t)(grains * 65536u / (g->rate * 100u));
        r->densityLoss = loss(between(seed, 60, 400), g->rate);
        r->grainLoss = loss(between(seed, 1, 6), g->rate);
        r->grit = (uint8_t)between(seed, 0, 8);
        const unsigned ring = between(seed, 4, 40);
        for (unsigned i = 0; i < 3; ++i) setMode(g, i, r->centre, ring, 4096, 4096 - (int)i * 900);
        r->burstLevel = voice->flavor == FlavorWires ? (int32_t)between(seed, 9000, 16000) : 0;
        if (voice->flavor == FlavorWires) {
            // A short membrane under the wires keeps it a snare.
            r->count = 4;
            setMode(g, 3, between(seed, 160, 300), between(seed, 50, 140), 4096, 4096);
        }
        r->gain = bright ? 900 : voice->flavor == FlavorWires ? 1150 : 5300;
        break;
    }
    case FlavorBall: case FlavorRoll: case FlavorZipper: case FlavorSub: {
        // Accelerating impulses that speed up into a pitch.
        const unsigned flavor = voice->flavor;
        if (flavor == FlavorSub) {
            r->count = 2;
            const unsigned hz = between(seed, 42, 76);
            setMode(g, 0, hz, between(seed, 200, 420), 4096, 4096);
            setMode(g, 1, hz * 11288u / 4096u, between(seed, 20, 70), 2600, 2000);
            r->gain = 4096;
        } else {
            drawModes(g, flavor == FlavorRoll ? between(seed, 150, 320) : flavor == FlavorBall ? between(seed, 300, 1400)
                                                                                                : between(seed, 500, 3000),
                      between(seed, 25, 140), between(seed, 3, 5),
                      flavor == FlavorRoll ? FlavorMembrane : flavor == FlavorBall ? FlavorBar : FlavorCluster);
        }
        const unsigned ratio = (randomWord(seed) % 6u) == 0 ? between(seed, 268, 307) : between(seed, 141, 235);
        r->ratioQ8 = (uint16_t)ratio;
        unsigned first = between(seed, 300, 2600) * g->rate / 12;
        if (ratio < 256) {
            const unsigned ceiling = (256 - ratio) * 4400u / 256u * g->rate / 12;
            if (first > ceiling) first = ceiling;
        } else {
            first = between(seed, 80, 400) * g->rate / 12;
        }
        r->intervalQ8 = first << 8;
        r->minimumQ8 = (uint32_t)between(seed, 6, flavor == FlavorSub ? 90 : 60) << 8;
        r->levelQ8 = (uint16_t)between(seed, 205, 252);
        r->bounceLevel = (int32_t)between(seed, 9000, 18000);
        r->countdown = 1;
        r->burstLevel = 0;
        if (flavor == FlavorZipper) r->gain = r->gain * 9 / 4;
        break;
    }
    default: { // FlavorConsonant, FlavorVoiced: three formants gliding between vowels.
        static const uint16_t vowels[][3] = {
            {800, 1150, 2900}, {400, 1600, 2700}, {350, 2300, 3000}, {450, 800, 2830},
            {325, 700, 2530}, {600, 1040, 2250}, {270, 2290, 3010}, {660, 1720, 2410},
        };
        const unsigned a = randomWord(seed) % COUNT_OF(vowels);
        const unsigned b = (a + 1 + randomWord(seed) % (COUNT_OF(vowels) - 1)) % COUNT_OF(vowels);
        const unsigned shift = spread(seed, 100, 25);
        const bool voiced = voice->flavor == FlavorVoiced;
        r->count = 3;
        r->glideFrames = (uint16_t)(between(seed, 10, 60) * g->rate);
        for (unsigned i = 0; i < 3; ++i) {
            const int32_t from = modeCoefficient(vowels[a][i] * shift / 100u, g->rate);
            const int32_t to = modeCoefficient(vowels[b][i] * shift / 100u, g->rate);
            setMode(g, i, vowels[a][i] * shift / 100u, between(seed, 3, 11), 4096, 4096 - (int)i * 1100);
            r->glide[i] = from * 256;
            r->glideStep[i] = (to - from) * 256 / r->glideFrames;
        }
        if (voiced) {
            r->pulseStep = phaseStep(between(seed, 70, 320), g->rate);
            r->pulseDrop = (uint16_t)between(seed, 0, 40);
            r->burstLevel = (int32_t)between(seed, 14000, 22000);
            r->burstLoss = loss(between(seed, 30, 160), g->rate);
        } else {
            r->burstLevel = (int32_t)between(seed, 16000, 26000);
            r->burstLoss = loss(between(seed, 6, 45), g->rate);
            r->burstColour = (uint8_t)between(seed, 0, 3);
        }
        r->gain = voiced ? 15000 : 6144;
        break;
    }
    }
    // Half the non-kick draws also drive the classic Karplus-Strong loops.
    g->couple = track != Kick && (randomWord(seed) & 1u);
    if (g->couple) setMetal(g, &metalPatches[track - 1][randomWord(seed) % COUNT_OF(snares)]);
}

static int32_t digitalVoiceSample(Generator *g);

static int32_t voiceSample(Generator *g)
{
    if (g->voice == VoiceDigital) return digitalVoiceSample(g);
    Resonator *r = &g->res;
    int32_t excitation = 0;
    // Filtered noise burst. Colour 0 is white; higher colours are darker.
    if (r->burstLevel > 16) {
        const int32_t noise = whiteNoise(g);
        r->burstLow += (noise - r->burstLow) >> r->burstColour;
        int32_t burst = r->burstColour ? r->burstLow : noise;
        if (g->voice == VoiceFormant && r->pulseStep) {
            // Voiced: a falling pulse train instead of noise.
            const uint32_t before = r->pulsePhase;
            r->pulsePhase += r->pulseStep;
            r->pulseStep -= (r->pulseStep >> 16) * r->pulseDrop;
            burst = r->pulsePhase < before ? 32767 : 0;
        }
        excitation += (burst * r->burstLevel) >> 15;
        r->burstLevel -= (r->burstLevel * r->burstLoss) >> 16;
    }
    if (g->frame == 0 && g->voice == VoiceModal) excitation += 14000;

    if (g->voice == VoiceParticle) {
        if ((randomWord(&g->rng) & 0xffffu) < r->density) {
            r->grainLevel = 32767;
            const int step = (int)(randomWord(&g->rng) % (2u * r->spread + 1u)) - (int)r->spread;
            const uint32_t hz = (uint32_t)((uint64_t)r->centre * octaveRatio(step) >> 12);
            for (unsigned i = 0; i < 3; ++i) r->base[i] = modeCoefficient(hz * (4 + i) / 4, g->rate);
        }
        r->density -= (r->density * r->densityLoss) >> 16;
        const int32_t grain = (whiteNoise(g) * r->grainLevel) >> 17;
        r->grainLevel -= (r->grainLevel * r->grainLoss) >> 16;
        excitation += grain;
    } else if (g->voice == VoiceBounce) {
        if (r->bounceLevel > 64 && --r->countdown == 0) {
            excitation += r->bounceLevel;
            r->bounceLevel = (r->bounceLevel * r->levelQ8) >> 8;
            uint32_t next = (r->intervalQ8 >> 8) * r->ratioQ8;
            if (next < r->minimumQ8) next = r->minimumQ8;
            r->intervalQ8 = next;
            r->countdown = (uint16_t)((next >> 8) ? next >> 8 : 1);
        }
    } else if (g->voice == VoiceFormant && g->frame < r->glideFrames) {
        for (unsigned i = 0; i < 3; ++i) {
            r->glide[i] += r->glideStep[i];
            r->base[i] = r->glide[i] >> 8;
        }
    }
    if (r->bend) r->bend -= (r->bend * r->bendLoss) >> 16;

    int32_t sample = (resonate(r, excitation) * r->gain) >> 12;
    if (r->grit) sample += (excitation * r->grit) >> 4;
    if (r->hissLevel > 16) {
        // Bright noise layer: a one-pole high-pass under its own envelope.
        const int32_t noise = whiteNoise(g) >> 1;
        r->hissLow += (noise - r->hissLow) >> 2;
        sample += ((noise - r->hissLow) * r->hissLevel) >> 15;
        r->hissLevel -= (r->hissLevel * r->hissLoss) >> 16;
    }
    return sample;
}


/* ---- Digital voices ---------------------------------------------------
 * None of them sweeps a pitch slowly: the kick's drop is over in 15 ms, FM
 * index envelopes in under 12 ms, and the static's pitch wanders at audio
 * rate. Slow, wide pitch motion is what reads as a cartoon. */
static const uint16_t fmRatios[] = { /* Q12: 1.41 1.47 1.73 2.31 2.76 3.53 3.73 4.24 5.19 7.13 */
    5775, 6021, 7086, 9462, 11305, 14459, 15278, 17367, 21258, 29204,
};
/* A value in tenths of a radian times a Q12 signal, as a phase offset. */
enum { TenthRadian = 260 };
static inline uint32_t phaseOffset(int32_t signal, int32_t tenthsQ) { return (uint32_t)(signal * tenthsQ) << 6; }
static inline int32_t squareWave(uint32_t phase) { return (int32_t)phase < 0 ? -4096 : 4096; }
static inline int32_t sawWave(uint32_t phase) { return (int32_t)(phase >> 19) - 4096; }
static inline uint32_t ratioStep(uint32_t step, unsigned ratioQ12) { return (uint32_t)(((uint64_t)step * ratioQ12) >> 12); }

static void setBandPass(DigitalVoice *v, unsigned hz, unsigned q10, unsigned rate)
{
    // Chamberlin coefficient 2 sin(pi f / fs), kept below fs / 7 for stability.
    const unsigned ceiling = rate * 1000u / 7u;
    if (hz > ceiling) hz = ceiling;
    v->svfF = 2 * oscillator(phaseStep(hz, rate) >> 1);
    if (v->svfF < 64) v->svfF = 64;
    v->svfQ = (int32_t)(40960u / q10); /* q10: Q in tenths */
}

static void startDigitalVoice(Generator *g, unsigned track, unsigned flavor)
{
    DigitalVoice *v = &g->dv;
    uint32_t *seed = &g->rng;
    const unsigned rate = g->rate;
    memset(v, 0, sizeof(*v));
    g->voice = VoiceDigital;
    g->variant = 0;
#if POCKET_RECIPE_BANK
    g->material = 0;
#endif
    g->couple = false;
    v->flavor = (uint8_t)flavor;
    switch (flavor) {
    case FlavorFM: {
        unsigned hz, ampMs, index, indexMs, floor, feedback, ratio;
        switch (track) {
        case Kick:
            hz = between(seed, 38, 68); ampMs = between(seed, 160, 420); index = between(seed, 30, 80);
            indexMs = between(seed, 2, 8); floor = 0; feedback = between(seed, 0, 10); ratio = between(seed, 0, 5);
            v->drop = (int32_t)phaseStep(between(seed, 60, 160), rate);
            v->dropLoss = loss(between(seed, 6, 15), rate);
            break;
        case Snare:
            hz = between(seed, 160, 420); ampMs = between(seed, 70, 220); index = between(seed, 40, 100);
            indexMs = between(seed, 3, 9); floor = between(seed, 4, 14); feedback = between(seed, 4, 20);
            ratio = between(seed, 1, 9);
            v->noiseAmp = (int32_t)between(seed, 5000, 13000);
            v->noiseLoss = loss(between(seed, 40, 160), rate);
            break;
        case Hat:
            hz = between(seed, 2500, 6000); ampMs = between(seed, 18, 240); index = between(seed, 20, 60);
            indexMs = between(seed, 4, 12); floor = between(seed, 12, 30); feedback = between(seed, 10, 28);
            ratio = between(seed, 4, 9);
            v->highPass = 1;
            break;
        case Plate:
            hz = between(seed, 300, 1500); ampMs = between(seed, 150, 450); index = between(seed, 25, 70);
            indexMs = between(seed, 3, 8); floor = between(seed, 8, 25); feedback = between(seed, 0, 12);
            ratio = between(seed, 4, 9);
            break;
        case Circuit:
            hz = between(seed, 800, 4000); ampMs = between(seed, 30, 200); index = between(seed, 60, 120);
            indexMs = between(seed, 2, 10); floor = between(seed, 10, 40); feedback = between(seed, 14, 30);
            ratio = between(seed, 0, 9);
            break;
        default:
            hz = between(seed, 120, 600); ampMs = between(seed, 40, 180); index = between(seed, 30, 80);
            indexMs = between(seed, 2, 6); floor = between(seed, 0, 10); feedback = between(seed, 0, 14);
            ratio = between(seed, 0, 9);
            break;
        }
        v->step[0] = phaseStep(hz, rate);
        v->step[1] = ratioStep(v->step[0], fmRatios[ratio]);
        v->amp = 20000;
        v->ampLoss = loss(ampMs, rate);
        v->index = (int32_t)(index - floor) * TenthRadian;
        v->indexFloor = (int32_t)floor * TenthRadian;
        v->indexLoss = loss(indexMs, rate);
        v->feedback = (int32_t)feedback * TenthRadian;
        break;
    }
    case FlavorRing: {
        // Square times saw, or two squares XORed: three fixed, unrelated pairs.
        static const uint16_t pairs[3][2] = {{200, 7530}, {510, 8075}, {730, 10500}};
        const unsigned scale = track == Hat ? spread(seed, 100, 30) : track == Plate ? spread(seed, 50, 30)
                                                                                    : spread(seed, 62, 25);
        for (unsigned i = 0; i < 3; ++i) {
            v->step[2 * i] = phaseStep(pairs[i][0] * scale / 100u, rate);
            v->step[2 * i + 1] = phaseStep(pairs[i][1] * scale / 100u, rate);
            v->phase[2 * i] = randomWord(seed);
            v->phase[2 * i + 1] = randomWord(seed);
        }
        v->xorPairs = (uint8_t)(randomWord(seed) & 7u);
        const unsigned ampMs = track == Hat ? between(seed, 15, 200) : track == Plate ? between(seed, 120, 400)
                             : track == Snare ? between(seed, 60, 180) : between(seed, 30, 150);
        v->amp = 7000;
        v->ampLoss = loss(ampMs, rate);
        v->highPass = track == Hat || track == Snare;
        if (track == Snare) {
            // Three or four bursts a few milliseconds apart, then the decay: a clap.
            v->burstsLeft = (uint8_t)between(seed, 2, 3);
            v->burstGap = (uint16_t)(between(seed, 6, 12) * rate);
            v->burstCount = v->burstGap;
        }
        break;
    }
    case FlavorAlias: {
        // Six naive saws, unfiltered so they alias, summed into the folder.
        // The envelope comes after the fold, so heavy folding stays a hit.
        static const uint16_t ratios[6] = {4096, 5341, 6005, 7319, 7913, 10388}; /* 1 1.304 1.466 1.787 1.932 2.536 */
        const bool cluster = randomWord(seed) & 1u;
        const unsigned hz = track == Kick ? between(seed, 40, 90) : track == Impact ? between(seed, 90, 400)
                                                                                    : between(seed, 200, 1200);
        const uint32_t base = phaseStep(hz, rate);
        for (unsigned i = 0; i < 6; ++i) {
            // Either the cluster of fixed ratios, or six saws detuned by up to 6%.
            const unsigned ratio = cluster ? ratios[i] : 4096u + (unsigned)((int)between(seed, 0, 490) - 245);
            v->step[i] = ratioStep(base, ratio);
            v->phase[i] = randomWord(seed);
        }
        v->drive = (int32_t)between(seed, 16, 72);
        const unsigned ampMs = track == Kick ? between(seed, 150, 380) : track == Impact ? between(seed, 40, 160)
                                                                                         : between(seed, 30, 150);
        v->amp = 20000;
        v->ampLoss = loss(ampMs, rate);
        if (track == Kick) {
            v->drop = (int32_t)(4096u * between(seed, 1, 3)); /* starts two to four times higher */
            v->dropLoss = loss(between(seed, 5, 14), rate);
            // A clean sine under the fold keeps the kick's weight.
            v->subAmp = (int32_t)between(seed, 9000, 16000);
            v->subLoss = loss(ampMs, rate);
        }
        break;
    }
    case FlavorPulse: {
        // A pulse wave with a falling pitch and a drifting duty cycle, trilled
        // between two pitches on some draws, over a 15-bit shift-register
        // noise whose short mode (a 93-step loop) rings metallic.
        unsigned hz, ampMs, noiseMs = 0, noise = 0, clock = 1;
        unsigned drop = 0, dropMs = 10, trill = 0, trillMs = 0;
        switch (track) {
        case Kick:
            hz = between(seed, 38, 75); ampMs = between(seed, 120, 380); drop = between(seed, 3, 8); dropMs = between(seed, 4, 18);
            if (randomWord(seed) & 1u) { noise = between(seed, 3000, 9000); noiseMs = between(seed, 3, 9); clock = 1; }
            v->subAmp = (int32_t)(randomWord(seed) & 1u ? between(seed, 8000, 15000) : 0);
            v->subLoss = loss(ampMs, rate);
            break;
        case Snare:
            hz = between(seed, 140, 420); ampMs = between(seed, 25, 100); drop = between(seed, 1, 3); dropMs = between(seed, 3, 12);
            noise = between(seed, 9000, 16000); noiseMs = between(seed, 60, 220); clock = between(seed, 1, 3);
            break;
        case Hat:
            hz = between(seed, 3000, 7000); ampMs = between(seed, 4, 30);
            noise = between(seed, 9000, 16000); noiseMs = between(seed, 15, 260); clock = between(seed, 1, 2);
            v->highPass = 1;
            break;
        case Plate:
            hz = between(seed, 400, 1600); ampMs = between(seed, 80, 380);
            if (randomWord(seed) % 3u) { trill = between(seed, 4870, 8192); trillMs = between(seed, 15, 45); }
            noise = between(seed, 0, 4000); noiseMs = between(seed, 10, 40); clock = 1;
            break;
        case Circuit:
            hz = between(seed, 200, 2500); ampMs = between(seed, 40, 260); drop = between(seed, 0, 12); dropMs = between(seed, 6, 60);
            if (randomWord(seed) & 1u) { trill = between(seed, 2048, 12288); trillMs = between(seed, 4, 20); }
            noise = between(seed, 0, 9000); noiseMs = between(seed, 20, 120); clock = between(seed, 1, 6);
            break;
        default:
            hz = between(seed, 70, 320); ampMs = between(seed, 70, 300); drop = between(seed, 1, 4); dropMs = between(seed, 8, 40);
            noise = between(seed, 0, 7000); noiseMs = between(seed, 5, 40); clock = between(seed, 1, 3);
            break;
        }
        v->step[0] = phaseStep(hz, rate);
        v->step[1] = trill ? ratioStep(v->step[0], trill) : v->step[0];
        v->step[4] = (uint32_t)between(seed, 1u << 30, 1u << 31);              /* duty, as a phase threshold */
        v->step[5] = (uint32_t)((int32_t)between(seed, 0, 4000) - 2000) << 8;  /* duty drift per frame */
        v->drop = (int32_t)(4096u * drop);
        v->dropLoss = loss(dropMs, rate);
        v->burstGap = (uint16_t)(trillMs * rate);
        v->burstCount = v->burstGap;
        v->amp = 16000;
        v->ampLoss = loss(ampMs, rate);
        v->noiseAmp = (int32_t)noise;
        v->noiseLoss = loss(noiseMs ? noiseMs : 1, rate);
        v->clockFrames = (uint16_t)clock;
        v->xorPairs = (uint8_t)(randomWord(seed) % 3u == 0); /* short, metallic mode */
        v->held = 1;
        break;
    }
    case FlavorWave: {
        // A 16-step, 4-bit waveform drawn for this sound alone, morphing into
        // a second one as the hit decays, with a falling pitch.
        unsigned hz, ampMs, drop = 0, dropMs = 10, morphMs;
        switch (track) {
        case Kick: hz = between(seed, 40, 85); ampMs = between(seed, 140, 400); drop = between(seed, 2, 6); dropMs = between(seed, 5, 18); break;
        case Snare: hz = between(seed, 150, 500); ampMs = between(seed, 50, 160); drop = between(seed, 0, 2); dropMs = between(seed, 4, 15); break;
        case Hat: hz = between(seed, 1800, 6500); ampMs = between(seed, 15, 200); v->highPass = 1; break;
        case Plate: hz = between(seed, 250, 1500); ampMs = between(seed, 100, 420); break;
        case Circuit: hz = between(seed, 300, 3500); ampMs = between(seed, 30, 220); drop = between(seed, 0, 8); dropMs = between(seed, 8, 80); break;
        default: hz = between(seed, 80, 450); ampMs = between(seed, 60, 280); drop = between(seed, 0, 3); dropMs = between(seed, 8, 30); break;
        }
        morphMs = between(seed, 20, 300);
        // Each waveform: random, or smoothed random, or few-harmonic.
        for (unsigned w = 0; w < 2; ++w) {
            uint32_t packed[2] = {0, 0};
            const unsigned kind = randomWord(seed) % 3u;
            unsigned value = randomWord(seed) & 15u;
            for (unsigned i = 0; i < 16; ++i) {
                if (kind == 0) value = randomWord(seed) & 15u;
                else if (kind == 1) value = (value + (randomWord(seed) % 7u) + 13u) & 15u; /* steps of -3..+3 */
                else value = (unsigned)(7 + ((oscillator((uint32_t)i << 28) + oscillator((uint32_t)i * between(seed, 2, 5) << 28) / 2) * 7) / 6200);
                if (value > 15) value = 15;
                packed[i >> 3] |= (uint32_t)value << ((i & 7u) * 4u);
            }
            v->step[2 + 2 * w] = packed[0];
            v->step[3 + 2 * w] = packed[1];
        }
        v->step[0] = phaseStep(hz, rate);
        v->drop = (int32_t)(4096u * drop);
        v->dropLoss = loss(dropMs, rate);
        v->index = 4096;
        v->indexLoss = loss(morphMs, rate);
        v->amp = track == Kick ? 22600 : 16000;  /* the kick's 12 kHz build takes no trim */
        v->ampLoss = loss(ampMs, rate);
        if (track == Kick) {
            v->subAmp = (int32_t)between(seed, 7000, 14000);
            v->subLoss = loss(ampMs, rate);
        }
        if (track == Snare) {
            v->noiseAmp = (int32_t)between(seed, 6000, 14000);
            v->noiseLoss = loss(between(seed, 50, 200), rate);
        }
        break;
    }
    case FlavorSizzle: {
        // Noise held for a few frames at a time, through a resonant filter
        // whose cutoff falls from high to low as the hit decays.
        unsigned clock, top, bottom, q, ampMs, sweepMs;
        switch (track) {
        case Snare: clock = between(seed, 1, 5); top = between(seed, 2500, 3400); bottom = between(seed, 400, 1500); q = between(seed, 8, 30); ampMs = between(seed, 60, 220); break;
        case Hat: clock = between(seed, 1, 3); top = 3400; bottom = between(seed, 1800, 3200); q = between(seed, 6, 25); ampMs = between(seed, 15, 220); v->highPass = 1; break;
        case Plate: clock = between(seed, 1, 6); top = between(seed, 900, 3000); bottom = top * 2u / 3u; q = between(seed, 40, 120); ampMs = between(seed, 80, 400); break;
        case Circuit: clock = between(seed, 2, 40); top = between(seed, 1500, 3400); bottom = between(seed, 150, 800); q = between(seed, 10, 80); ampMs = between(seed, 30, 260); break;
        default: clock = between(seed, 2, 16); top = between(seed, 500, 2500); bottom = between(seed, 100, 500); q = between(seed, 10, 60); ampMs = between(seed, 60, 300); break;
        }
        sweepMs = between(seed, 10, 200);
        setBandPass(v, bottom, q, rate);
        const int32_t floorF = v->svfF;
        setBandPass(v, top, q, rate);
        v->indexFloor = floorF;
        v->index = v->svfF - floorF;
        v->indexLoss = loss(sweepMs, rate);
        v->clockFrames = (uint16_t)clock;
        v->amp = 16000;
        v->ampLoss = loss(ampMs, rate);
        v->toneMix = (int32_t)between(seed, 0, 1) ? 4096 : 2048;  /* band alone, or band and raw */
        break;
    }
    default: { // FlavorStatic: a tone smeared by audio-rate random pitch, plus clocked noise rung through a band-pass.
        const unsigned hz = track == Hat ? between(seed, 3000, 8000) : track == Snare ? between(seed, 300, 1400)
                                                                                      : between(seed, 600, 3000);
        v->step[0] = phaseStep(hz, rate);
        v->wanderShift = (uint8_t)between(seed, 1, 4);
        v->wanderDepth = (int32_t)(v->step[0] >> 15) * (int32_t)between(seed, 25, 70) / 100;
        const unsigned clocks = between(seed, 8, 32);
        v->clockFrames = (uint16_t)(rate * 1000u / (hz * clocks / 4u + 1u) + 1u); /* noise held at clocks/4 times the tone */
        setBandPass(v, hz * between(seed, 8, 24) / 8u, between(seed, 30, 60), rate);
        v->toneMix = (int32_t)between(seed, 1200, 3200);
        v->noiseMix = 4096 - v->toneMix;
        const unsigned ampMs = track == Hat ? between(seed, 20, 220) : track == Snare ? between(seed, 60, 200)
                                                                                      : between(seed, 30, 180);
        v->amp = 16000;
        v->ampLoss = loss(ampMs, rate);
        v->highPass = track == Hat;
        break;
    }
    }
}

static int32_t digitalVoiceSample(Generator *g)
{
    DigitalVoice *v = &g->dv;
    int32_t out;
    switch (v->flavor) {
    case FlavorFM: {
        const int32_t feedback = (v->previous + v->previous2) >> 1;
        const int32_t modulator = oscillator(v->phase[1] + phaseOffset(feedback, v->feedback));
        v->phase[1] += v->step[1];
        v->previous2 = v->previous;
        v->previous = modulator;
        const int32_t index = v->indexFloor + v->index;
        v->index = decay(v->index, v->indexLoss);
        const int32_t carrier = oscillator(v->phase[0] + phaseOffset(modulator, index));
        v->phase[0] += v->step[0] + (uint32_t)v->drop;
        if (v->drop) v->drop = decay(v->drop >> 10, v->dropLoss) << 10;
        out = (carrier * v->amp) >> 12;
        if (v->noiseAmp > 16) {
            out += (whiteNoise(g) * v->noiseAmp) >> 15;
            v->noiseAmp = decay(v->noiseAmp, v->noiseLoss);
        }
        break;
    }
    case FlavorRing: {
        int32_t sum = 0;
        for (unsigned i = 0; i < 3; ++i) {
            const uint32_t a = v->phase[2 * i], b = v->phase[2 * i + 1];
            sum += (v->xorPairs & (1u << i)) ? squareWave(a ^ b) : (squareWave(a) * sawWave(b)) >> 12;
            v->phase[2 * i] = a + v->step[2 * i];
            v->phase[2 * i + 1] = b + v->step[2 * i + 1];
        }
        if (v->burstsLeft && --v->burstCount == 0) {
            v->amp = 7000;
            --v->burstsLeft;
            v->burstCount = v->burstGap;
        }
        out = (sum * v->amp) >> 12;
        break;
    }
    case FlavorAlias: {
        // drop is a Q12 pitch multiplier above unity, falling to zero.
        const uint32_t scale = 4096u + (uint32_t)v->drop;
        int32_t sum = 0;
        for (unsigned i = 0; i < 6; ++i) {
            sum += sawWave(v->phase[i]);
            v->phase[i] += ((v->step[i] >> 8) * scale) >> 4;
        }
        // Triangle fold: period 16384 in, +-4096 out.
        const int32_t segment = (int32_t)(((uint32_t)((sum * v->drive) >> 5) + 4096u) & 16383u) - 8192;
        const int32_t folded = 4096 - abs32(segment);
        out = (folded * v->amp) >> 12;
        if (v->subAmp > 16) {
            const uint32_t subPhase = (uint32_t)v->previous;
            out += (oscillator(subPhase) * v->subAmp) >> 12;
            v->previous = (int32_t)(subPhase + (((v->step[0] >> 8) * scale) >> 4));
            v->subAmp = decay(v->subAmp, v->subLoss);
        }
        if (v->drop) v->drop = decay(v->drop, v->dropLoss);
        break;
    }
    case FlavorPulse: {
        const uint32_t scale = 4096u + (uint32_t)v->drop;
        if (v->burstGap && --v->burstCount == 0) {
            const uint32_t other = v->step[1];
            v->step[1] = v->step[0];
            v->step[0] = other;
            v->burstCount = v->burstGap;
        }
        out = v->phase[0] < v->step[4] ? 4096 : -4096;
        v->phase[0] += ((v->step[0] >> 8) * scale) >> 4;
        v->step[4] += v->step[5];
        if (v->step[4] < (1u << 29)) v->step[5] = (uint32_t)(-(int32_t)v->step[5]), v->step[4] = 1u << 29;
        if (v->step[4] > (7u << 29)) v->step[5] = (uint32_t)(-(int32_t)v->step[5]), v->step[4] = 7u << 29;
        out = (out * v->amp) >> 12;
        if (v->noiseAmp > 16) {
            if (++v->clockCount >= v->clockFrames) {
                v->clockCount = 0;
                const uint32_t r = (uint32_t)v->held;
                const uint32_t bit = (r ^ (r >> (v->xorPairs ? 6 : 1))) & 1u;
                v->held = (int32_t)((r >> 1) | (bit << 14));
            }
            out += (v->held & 1 ? v->noiseAmp : -v->noiseAmp) >> 1;
            v->noiseAmp = decay(v->noiseAmp, v->noiseLoss);
        }
        if (v->subAmp > 16) {
            const uint32_t subPhase = (uint32_t)v->previous;
            out += (oscillator(subPhase) * v->subAmp) >> 12;
            v->previous = (int32_t)(subPhase + (((v->step[0] >> 8) * scale) >> 4));
            v->subAmp = decay(v->subAmp, v->subLoss);
        }
        if (v->drop) v->drop = decay(v->drop, v->dropLoss);
        break;
    }
    case FlavorWave: {
        const uint32_t scale = 4096u + (uint32_t)v->drop;
        const unsigned at = v->phase[0] >> 28, word = at >> 3, shift = (at & 7u) * 4u;
        const int32_t a = (int32_t)((v->step[2 + word] >> shift) & 15u) * 1092 - 8190;
        const int32_t b = (int32_t)((v->step[4 + word] >> shift) & 15u) * 1092 - 8190;
        const int32_t sample = b + (((a - b) * v->index) >> 12);
        v->index = decay(v->index, v->indexLoss);
        v->phase[0] += ((v->step[0] >> 8) * scale) >> 4;
        out = (sample * v->amp) >> 13;
        if (v->subAmp > 16) {
            const uint32_t subPhase = (uint32_t)v->previous;
            out += (oscillator(subPhase) * v->subAmp) >> 12;
            v->previous = (int32_t)(subPhase + (((v->step[0] >> 8) * scale) >> 4));
            v->subAmp = decay(v->subAmp, v->subLoss);
        }
        if (v->noiseAmp > 16) {
            out += (whiteNoise(g) * v->noiseAmp) >> 15;
            v->noiseAmp = decay(v->noiseAmp, v->noiseLoss);
        }
        if (v->drop) v->drop = decay(v->drop, v->dropLoss);
        break;
    }
    case FlavorSizzle: {
        if (++v->clockCount >= v->clockFrames) {
            v->clockCount = 0;
            v->noiseAmp = whiteNoise(g) >> 2;
        }
        v->svfF = v->indexFloor + v->index;
        v->index = decay(v->index, v->indexLoss);
        v->low += (v->svfF * v->band) >> 12;
        const int32_t high = v->noiseAmp - v->low - ((v->svfQ * v->band) >> 12);
        v->band = clamp(v->band + ((v->svfF * high) >> 12), 32767);
        const int32_t mixed = v->toneMix == 4096 ? v->band : (v->band + v->noiseAmp) >> 1;
        out = (mixed * v->amp) >> 12;
        break;
    }
    default: {
        v->wander += (whiteNoise(g) - v->wander) >> v->wanderShift;
        const int32_t tone = oscillator(v->phase[0]);
        v->phase[0] += v->step[0] + (uint32_t)(v->wander * v->wanderDepth);
        if (++v->clockCount >= v->clockFrames) {
            v->clockCount = 0;
            v->noiseAmp = whiteNoise(g) >> 3;
        }
        v->low += (v->svfF * v->band) >> 12;
        const int32_t high = v->noiseAmp - v->low - ((v->svfQ * v->band) >> 12);
        v->band += (v->svfF * high) >> 12;
        const int32_t band = clamp(v->band, 32767);
        v->band = band;
        out = ((tone * v->toneMix + band * v->noiseMix) >> 12) * v->amp >> 12;
        break;
    }
    }
    v->amp = decay(v->amp, v->ampLoss);
    if (v->highPass) {
        v->highLow += (out - v->highLow) >> 2;
        out -= v->highLow;
    }
    return out;
}

// Draw a micro-edit for a newly randomized sound. Most sounds stay plain.
static void drawEdit(ClipEdit *edit, unsigned track, uint32_t seed)
{
    *edit = (ClipEdit){0};
    if (!seed) seed = 1;
    randomWord(&seed);
    if (randomWord(&seed) % 100 >= (track == Kick ? 15u : 35u)) return;
    // Lengths and points count 24 kHz output frames.
    const unsigned scale = 2;
    const unsigned frames = track == Kick ? 2 * ClipFrames : HybridHead + 2 * (ClipFrames - HybridHead);
    edit->type = (uint8_t)(1 + randomWord(&seed) % 4);
    switch (edit->type) {
    case EditRatchet:
        // Repeat the opening, shorter and higher each time, then play the hit.
        edit->repeats = (uint8_t)(2 + randomWord(&seed) % 7);
        edit->length = (uint16_t)(scale * (260 + randomWord(&seed) % 1000));
        edit->shrinkQ8 = (uint16_t)(150 + randomWord(&seed) % 81);
        edit->riseQ8 = (uint16_t)(256 + randomWord(&seed) % 36);
        break;
    case EditRewind:
        // Play forward, then scrub back to the strike.
        edit->point = (uint16_t)(frames * (25 + randomWord(&seed) % 36) / 100);
        edit->rateQ8 = (uint16_t)(128 + randomWord(&seed) % 641);
        break;
    case EditTapeStop:
        edit->point = (uint16_t)(frames * (5 + randomWord(&seed) % 36) / 100);
        edit->hold = (uint16_t)(24 * (40 + randomWord(&seed) % 211));
        break;
    default:
        // Freeze a short grain into a decaying pitched buzz.
        edit->point = (uint16_t)(64 + frames * (randomWord(&seed) % 36) / 100);
        edit->span = (uint16_t)(scale * (16 + randomWord(&seed) % 105));
        edit->hold = (uint16_t)(24 * (60 + randomWord(&seed) % 261));
        break;
    }
}

__attribute__((noinline)) static void startReplacement(unsigned track, bool temporary)
{
    building = track;
    previewBuild = temporary;
    if (!temporary) pending &= ~(1u << track);
    memset(&generator, 0, sizeof(generator));
    Generator *g = &generator;
    if (!temporary && (editRequested & (1u << track))) drawEdit(&g->edit, track, seeds[track] ^ 0x5bd1e995u);
    const unsigned recipe = temporary ? previewChoice[track] : choice[track];
    g->variant = recipe % recipeCount[track];
#if POCKET_RECIPE_BANK
    g->material = recipe / recipeCount[track];
#endif
    g->rng = temporary ? previewSeeds[track] : seeds[track];
    // The kick has little above 6 kHz and keeps its long 12 kHz clip. The
    // other tracks generate at 24 kHz and keep that for the clip's head.
    g->rate = track == Kick ? 12 : 24;
    replacement->head = track == Kick ? 0 : HybridHead;
    g->clockPhase = UINT32_MAX;
    g->trimQ8 = 256;
    if (g->rate == 24 && recipe >= classicRecipes(track)) g->trimQ8 = extraTrims[track][recipe - classicRecipes(track)];
    else if (g->rate == 24 && track == Impact) g->trimQ8 = impactTrims[g->variant];
    if (temporary || (digitalTracks & (1u << track))) drawDigital(g, track, recipe, g->rng);
    if (temporary || (widenedTracks & (1u << track))) drawWidening(g, track, g->rng);
    if (recipe >= classicRecipes(track)) {
        startVoice(g, track, &extraVoices[track][recipe - classicRecipes(track)]);
        return;
    }
    const unsigned pitch = spread(&g->rng, 100, track == Kick ? 9 : 18);
    switch (track) {
    case Kick: {
        const KickPatch *p = &kicks[g->variant];
        setTone(g, 0, p->body, pitch);
        setTone(g, 1, (Mode){p->tokHz, p->tokMs, p->tokLevel}, spread(&g->rng, 100, 19));
        g->phaseDrop = phaseStep(spread(&g->rng, p->startDrop, 16), g->rate);
        g->bendDrop = phaseStep(p->bendDrop, g->rate);
        g->tone[1].phase = 0xc0000000u;
        break;
    }
    case Snare: {
        const SnarePatch *p = &snares[g->variant];
        setTone(g, 0, p->skin[0], pitch);
        setTone(g, 1, p->skin[1], spread(&g->rng, pitch, 12));
        g->clockStep = phaseStep(spread(&g->rng, p->clockHz, 12), g->rate);
        g->env = p->wireLevel;
        g->envLoss = loss(spread(&g->rng, p->wireMs, 19), g->rate);
        g->eventA = p->flamMs * g->rate;
        break;
    }
    case Hat: {
        const HatPatch *p = &hats[g->variant];
        for (unsigned i = 0; i < 6; ++i) {
            g->tone[i].step = phaseStep(p->hz[i] * spread(&g->rng, pitch, 12) / 100, g->rate);
            g->tone[i].phase = randomWord(&g->rng);
        }
        g->env = p->level;
        g->envLoss = loss(spread(&g->rng, p->ms, 17), g->rate);
        g->eventA = p->pedalMs * g->rate;
        break;
    }
    case Plate: {
        const PlatePatch *p = &plates[g->variant];
        for (unsigned i = 0; i < 4; ++i) setTone(g, i, p->modes[i], pitch);
        g->phaseDrop = phaseStep(p->bend, g->rate);
        g->eventA = p->doubleMs * g->rate;
        break;
    }
    case Circuit: {
        const CircuitPatch *p = &circuits[g->variant];
        g->env = p->level;
        g->envLoss = loss(spread(&g->rng, p->ms, 14), g->rate);
        g->clockStep = phaseStep(spread(&g->rng, p->clockHz, 15), g->rate);
        g->tone[0].step = phaseStep(3 + g->variant * 2, g->rate);
        g->shiftRegister = 1 | (uint16_t)randomWord(&g->rng);
        g->colour = spread(&g->rng, p->tap, 12) * (g->rate / 12);
        break;
    }
    default: {
        const ImpactPatch *p = &impacts[g->variant];
        // Through the digital stage, the tuned bodies ring half as long: a
        // knock, not a boop.
        const unsigned shorten = g->digit.on ? 1 : 0;
        setTone(g, 0, (Mode){p->solid.hz, p->solid.ms >> shorten, p->solid.level}, pitch);
        setTone(g, 1, (Mode){p->edge.hz, p->edge.ms >> shorten, p->edge.level}, spread(&g->rng, pitch, 10));
        g->env = p->strike;
        g->envLoss = loss(17, g->rate);
        g->eventA = p->secondMs * g->rate;
        g->eventB = p->thirdMs * g->rate;
        g->colour = spread(&g->rng, p->springA, 10) * (g->rate / 12);
        break;
    }
    }
    if (track != Kick) setMetal(g, &metalPatches[track - 1][g->variant]);
#if POCKET_DIGITAL_DRIVE
    setDigitalDrive(g, &digitalPatches[track]);
#endif
#if POCKET_WAVEFOLD >= 3
    g->foldSweepStep = phaseStep(9 + g->variant * 3 + track * 2, g->rate);
    g->foldSweep = (g->variant & 1u) ? 0x80000000u : 0u;
#endif
#if POCKET_SHORT_DELAYS
    const ShortDelayPatch *edge = &shortDelayPatches[track];
    const unsigned scale = g->rate / 12;
    g->edge.firstQ8 = (edge->first * 256u + 96u * (g->variant % 4)) * scale;
    g->edge.secondQ8 = (edge->second * 256u - 119u * (g->variant % 5)) * scale;
    g->edge.motionStep = phaseStep(6 + 2 * g->variant, g->rate);
#endif
#if POCKET_RECIPE_BANK
    if (g->material) setMaterial(g, track);
#endif
}

#if POCKET_RECIPE_BANK
static int32_t characterKickSample(Generator *g)
{
    const KickCharacter *p = g->kickCharacter;
    Tone *body = &g->tone[0];
    const uint32_t phase = body->phase;
    const int32_t wave = oscillator(phase);
    const int32_t sub = (wave * body->env) >> 12;
    body->phase += body->step + g->phaseDrop + g->bendDrop;
    g->phaseDrop -= g->phaseDrop >> p->drop;
    g->bendDrop -= g->bendDrop >> 8;

    const int32_t envelope = g->tone[1].env;
    int32_t attack = tone(&g->tone[1], g->phaseDrop >> 1);
    if (p->transient == 1) {
        const int32_t n = (int32_t)(randomWord(&g->rng) >> 19) - 4096;
        attack += ((n - g->last) * envelope) >> 14;
        g->last = n;
    } else if (p->transient == 2) {
        const int32_t upper = oscillator(g->tone[1].phase * 2u + 0x40000000u);
        attack += (upper * envelope) >> 14;
    }

    int32_t sample = sub + attack + ((oscillator(phase * 2u) * body->env) >> 16);
    if (p->drive) {
        // Drive the pitched middle layer and keep the phase-locked sub dry.
        const int32_t harmonic = oscillator(phase * 3u + 0x10000000u);
        const int32_t bias = p->bias * 160;
        const int32_t push = ((wave * p->drive) >> 3) + harmonic + bias;
        const int32_t driven = shaped(push, 5000) - shaped(bias, 5000);
        g->low += (driven - g->low) >> 4;
        const int32_t bark = ((driven - g->low) * body->env) >> 12;
#if POCKET_DIGITAL_DRIVE
        const int32_t colour = digitalSample(g, bark, body->env >> 2);
#else
        const int32_t colour = bark;
#endif
        sample = ((3 * sub) >> 2) + attack + ((5 * colour) >> 2);
    }
    body->env = decay(body->env, body->loss);
    const int32_t ramp = g->frame < 5 ? g->frame : 5;
    return ramp < 5 ? sample * ramp / 5 : sample;
}
#endif

static int32_t kickSample(Generator *g)
{
#if POCKET_RECIPE_BANK
    if (g->kickCharacter) return characterKickSample(g);
#endif
    const KickPatch *p = &kicks[g->variant];
    Tone *body = &g->tone[0];
    const int32_t fundamental = oscillator(body->phase);
    uint32_t drop = g->phaseDrop + g->bendDrop;
    if (p->crunch == 2) drop &= ~0x3fffffu;
    body->phase += body->step + drop;
    g->phaseDrop -= g->phaseDrop >> p->dropShift;
    g->bendDrop -= g->bendDrop >> p->bendShift;

    // Drive a phase-locked copy. The clean fundamental owns the low end.
    int32_t saturated = fundamental;
    if (p->drive) {
        const int32_t push = (fundamental * (8 + p->drive)) >> 3;
        const int32_t ceiling = 4700 - 57 * p->drive;
        saturated = clamp(push + ((push * abs32(push)) >> 18) + p->drive * 40, ceiling);
        if (p->drive >= 26) {
            // Carve a phase-locked upper layer into the long, driven tails.
            const int32_t harmonic = oscillator(body->phase * (p->drive == 31 ? 5u : 3u));
            saturated += (harmonic * p->drive) >> 7;
        }
        if (p->crunch == 1) saturated &= ~511;
    }
    const unsigned wet = p->drive < 5 ? p->drive * 2 : 8 + p->drive / 2;
    const int32_t voicing = (fundamental * (32 - (int32_t)wet) + saturated * (int32_t)wet) >> 5;
    const int32_t weight = (voicing * body->env) >> 12;
    body->env = decay(body->env, body->loss);
    // A pitched, independently damped beater lasts only the first few ms.
    const int32_t tok = tone(&g->tone[1], g->phaseDrop * 2u);
    const unsigned ramp = g->frame < 7 ? g->frame : 7;
    int32_t attack = tok;
    int32_t upper = 0;
#if POCKET_WAVEFOLD
    const int32_t bodyControl = body->env >> 2;
    const int32_t partner = oscillator(body->phase * (3u + (g->variant & 1u)));
    const int32_t bend = ((partner >> 1) * bodyControl) >> 12;
    const int32_t folded = foldVoice(g, fundamental + (bend >> 1), bodyControl, bend);
    g->foldTone += (folded - g->foldTone) >> 4;
#if POCKET_WAVEFOLD >= 3
    upper = ((folded - g->foldTone) * body->env) >> 12;
#else
    upper = ((folded - g->foldTone) * body->env) >> (POCKET_WAVEFOLD >= 2 ? 13 : 14);
#endif
    attack = (tok + 3 * foldVoice(g, tok >> 1, g->tone[1].env >> 1, bend)) >> 1;
#endif
    int32_t sample = weight + attack + upper;
    if (ramp < 7) sample = sample * (int32_t)ramp / 7;
#if POCKET_DIGITAL_DRIVE
    int32_t bark = digitalSample(g, upper, body->env >> 2);
#if POCKET_RECIPE_BANK
    if (g->material == 1) bark >>= 1;
    if (g->material == 2 && g->frame >= 16u * g->rate) bark = (3 * bark) >> 1;
    if (g->material == 3 && ((g->frame / 41u) & 3u) == 2) bark >>= 2;
#endif
    sample += ramp < 7 ? (bark - upper) * (int32_t)ramp / 7 : bark - upper;
#endif
#if POCKET_SHORT_DELAYS
    sample += shortDelaySample(g, ramp < 7 ? 3 * attack * (int32_t)ramp / 7 : (3 * attack * 2341) >> 14);
#endif
    return sample;
}

static int32_t snareSample(Generator *g)
{
    const SnarePatch *p = &snares[g->variant];
    if (g->eventA && g->frame == g->eventA) {
        g->env = p->wireLevel * 3 / 5;
#if POCKET_RECIPE_BANK
        if (g->material == 2) g->metal.envelope = 1880;
#endif
    }
    const int32_t drum = tone(&g->tone[0], 0) + tone(&g->tone[1], 0);
    int32_t noise = clockNoise(g);
    if (p->grit) noise &= ~((1 << (5 + p->grit)) - 1);
    g->low += (noise - g->low) >> 3;
    g->high += ((noise - g->low - g->high) * p->wireColor) >> 5;
    int32_t wire = g->high + ((noise - g->low - g->high) >> (p->grit ? 1 : 2));
    if (p->gated && ((g->tick >> (p->gated + 2)) & 3u) == 2) wire >>= 3;
#if POCKET_RECIPE_BANK
    if (g->material == 3) wire = (wire >> 1) + ((wire * collision(g, noise, 3990)) >> 12);
#endif
#if POCKET_WAVEFOLD
    const int32_t folded = foldVoice(g, wire + (drum >> 2), g->env >> 2, drum >> 1);
    wire = ((wire + 2 * folded) * 5461) >> 14;
#endif
    const int32_t sample = drum + ((wire * g->env) >> 12);
    g->env = decay(g->env, g->envLoss);
    return sample;
}

static int32_t hatSample(Generator *g)
{
    const HatPatch *p = &hats[g->variant];
    uint32_t phase[6];
    for (unsigned n = 0; n < 6; ++n) {
        g->tone[n].phase += g->tone[n].step;
        phase[n] = g->tone[n].phase;
    }
    const int32_t a = (int32_t)((phase[0] ^ phase[3]) >> 31) * 2 - 1;
    const int32_t b = (int32_t)((phase[1] ^ phase[4]) >> 31) * 2 - 1;
    const int32_t c = (int32_t)((phase[2] ^ phase[5]) >> 31) * 2 - 1;
    const int32_t pulse = p->pairLogic ? (a * 3 + b * 2 + c) * 720 : (a + b + c) * 1370;
    const int32_t dust = (int32_t)(randomWord(&g->rng) >> 19) - 4096;
    int32_t raw = (pulse * (32 - p->noise) + dust * p->noise) >> 5;
#if POCKET_RECIPE_BANK
    if (g->material == 3) {
        // Sparse collisions excite the loose foil while the pulse bank keeps
        // the hat's metallic pitch. No extra broadband source is introduced.
        raw += (dust * collision(g, dust, 4070)) >> 13;
    }
#endif
#if POCKET_WAVEFOLD
    const int32_t bend = oscillator(phase[0] + phase[5]);
    raw = foldVoice(g, raw + (bend >> 2), g->env >> 2, bend);
#endif
#if POCKET_DIGITAL_DRIVE
    raw = digitalSample(g, raw, g->env >> 2);
#endif
    if (g->frame == g->eventA && g->eventA) g->env = p->level * 3 / 7;
    // Two high-pass zeros keep low fundamentals out of the hat.
    const int32_t delta = raw - g->last;
    const int32_t bright = (delta - g->low) >> 1;
    g->low = delta;
    g->last = raw;
    const int32_t top = (bright * p->brightness + delta * (32 - p->brightness)) >> 5;
    const int32_t sample = (top * g->env) >> 12;
    g->env = decay(g->env, g->envLoss);
    return sample;
}

static int32_t plateSample(Generator *g)
{
    const PlatePatch *p = &plates[g->variant];
    if (g->eventA && g->frame == g->eventA) {
        for (unsigned i = 1; i < 4; ++i) g->tone[i].env += p->modes[i].level / 3;
#if POCKET_RECIPE_BANK
        if (g->material == 3) g->metal.envelope = 1570;
#endif
    }
    int32_t sample = 0;
    for (unsigned i = 0; i < 4; ++i)
        sample += tone(&g->tone[i], g->phaseDrop * (i + 1));
    g->phaseDrop -= g->phaseDrop >> 7;
    return sample;
}

static int32_t circuitSample(Generator *g)
{
    const CircuitPatch *p = &circuits[g->variant];
    const uint32_t lastTick = g->tick;
    const int32_t noise = clockNoise(g);
    if (g->tick != lastTick) {
        const unsigned bit = g->shiftRegister & 1u;
        unsigned taps = 0xb400u;
#if POCKET_RECIPE_BANK
        if (g->material == 2) taps = 0x6000u;
        if (g->material == 3) taps = 0x0060u;
#endif
        g->shiftRegister = (g->shiftRegister >> 1) ^ (bit ? taps : 0);
    }
    const uint32_t word = (g->tick * p->pattern) ^ (g->tick >> 2) ^ (g->shiftRegister >> 5);
    const int32_t chip = (int32_t)(word & 127) * 64 - 4096;
    const int32_t motion = oscillator(g->tone[0].phase);
    g->tone[0].phase += g->tone[0].step;
    const int32_t touch = (g->shiftRegister & 3u) == 0 ? 1680 : 4096;
    int32_t excitation = p->contact & 1 ? chip : ((noise * touch) >> 12);
#if POCKET_RECIPE_BANK
    if (g->material == 2 && ((g->tick >> 3) & 7u) >= 5) excitation >>= 3;
    if (g->material == 3) {
        const unsigned slope = (g->tick >> 2) & 31u;
        const int32_t pressure = (int32_t)(slope < 16 ? slope : 31 - slope);
        if (g->variant & 1u) {
            // Build force until each contact slips. The changing threshold
            // breaks up an otherwise fixed pulse without adding a noise layer.
            g->collision += 43 + pressure * 6;
            const int32_t threshold = 3300 + (chip >> 2);
            if (g->collision > threshold) g->collision = 0;
            excitation = g->collision - (threshold >> 1);
        } else {
            excitation = ((chip + (noise >> 2)) * (pressure + 3)) >> 5;
        }
    }
#endif
    // Taps and smoothing count frames: at 24 kHz they double to keep the
    // same times.
    const unsigned wide = g->rate == 24;
    const int32_t lag = (g->colour << 5) + ((motion * p->sweep) >> (7 - wide));
    const unsigned tap = (g->frame - (unsigned)(lag >> 5)) & (DelayFrames - 1);
    const int32_t a = g->delay[tap], b = g->delay[(tap - 1) & (DelayFrames - 1)];
    const int32_t loop = a + (((b - a) * (lag & 31)) >> 5);
    const int32_t crossed = g->delay[(g->frame - ((3u * g->colour) >> 1) - (7u << wide)) & (DelayFrames - 1)];
    g->sag += (abs32(loop) - g->sag) >> (6 + wide);
    const int32_t gain = p->feedback - (g->sag >> (p->bias < 5 ? 10 : 9));
    const int32_t route = p->contact & 2 ? loop - (crossed >> 1) : loop + (crossed >> 2);
    const int32_t input = excitation + ((route * gain) >> 5);
    const int32_t ceiling = 4608 - (g->sag >> 2);
    const int32_t rail = clamp(input * (p->contact >= 4 ? 3 : 2), ceiling);
    g->delay[g->frame & (DelayFrames - 1)] = (int16_t)rail;
    g->low += (rail - g->low) >> ((p->contact & 2 ? 3 : 5) + wide);
    const int32_t sample = ((rail - g->low + (loop >> 1)) * g->env) >> 12;
    g->env = decay(g->env, g->envLoss);
    return sample;
}

static int32_t impactSample(Generator *g)
{
    const ImpactPatch *p = &impacts[g->variant];
    if (g->eventA && g->frame == g->eventA) {
        g->tone[1].env += p->edge.level / 2;
        g->env = p->strike / 2;
#if POCKET_RECIPE_BANK
        if (g->material >= 2) g->metal.envelope = 1800;
#endif
    }
    if (g->eventB && g->frame == g->eventB) g->env = p->strike / 3;
    const int32_t solid = tone(&g->tone[0], 0);
    const int32_t snap = tone(&g->tone[1], 0);
    const int32_t noise = (int32_t)(randomWord(&g->rng) >> 19) - 4096;
    const int32_t struck = ((noise + g->last) * g->env) >> 13;
    g->last = noise;
    const int32_t first = g->delay[(g->frame - g->colour) & (DelayFrames - 1)];
    const int32_t second = g->delay[(g->frame - ((unsigned)p->springB << (g->rate == 24))) & (DelayFrames - 1)];
    const int32_t ring = first - (second >> 1);
    // Through the digital stage the loop rings shorter, so it never sustains a tone.
    const int32_t feedback = g->digit.on ? p->feedback - 5 : p->feedback;
    const int32_t drive = struck + (snap >> 1) + ((ring * feedback) >> 5);
    g->delay[g->frame & (DelayFrames - 1)] = (int16_t)clamp(drive, 8800);
    g->env = decay(g->env, g->envLoss);
    return solid + snap + ((3 * ring) >> 2) + (struck >> 1);
}


typedef struct {
    uint16_t holdLow, holdHigh;   /* sample-and-hold clock range, Hz */
    uint8_t bitsLow, bitsHigh;    /* bits kept at full level */
    uint8_t crumble, manglePct, keepLow;
} DigitalRange;
/* Two characters, per track: kick, snare, hat, metal, circuit, impact.
 * Grit keeps more bits and a higher clock; shatter is coarser and mangles
 * more often. Each recipe has one of them, fixed for that recipe. */
enum { DigitalGrit, DigitalShatter };
static const DigitalRange digitalRanges[2][Tracks] = {
    {
        {2600, 9000, 7, 9, 2, 15, 4},
        {3500, 15000, 6, 9, 3, 35, 0},
        {6000, 22000, 6, 9, 2, 25, 0},
        {3000, 13000, 5, 8, 3, 45, 0},
        {2000, 11000, 4, 8, 3, 55, 0},
        {3000, 11000, 5, 8, 3, 40, 0},
    }, {
        {1800, 6000, 6, 8, 3, 30, 4},
        {2200, 9000, 5, 7, 3, 55, 0},
        {4000, 14000, 5, 8, 2, 45, 0},
        {1800, 8000, 4, 7, 3, 65, 0},
        {1200, 7000, 4, 6, 3, 75, 0},
        {1800, 7000, 4, 7, 3, 60, 0},
    },
};

/* A fixed hash of the recipe, separate from the drive tier's: about 40%
 * of recipes are grit, 60% shatter. */
static unsigned digitalCharacter(unsigned track, unsigned recipe)
{
    const unsigned roll = ((track * 53u + recipe * 11u + 7u) * 2246822519u >> 24) % 100u;
    return roll < 40 ? DigitalGrit : DigitalShatter;
}

/* Overdrive before the crusher. Each recipe has its own drive tier, fixed
 * for that recipe; a draw moves it up to a quarter either way. Gains in Q4,
 * level in Q8, applied after the crusher so the bits see the hot signal. */
enum { DriveNone, DriveWarm, DriveHot, DriveFuzz };
static const uint16_t driveGains[4] = {16, 36, 72, 150};
/* Measured: each tier's level after the clipper matches the undriven hit's
 * RMS within about 1 dB, averaged over draws of every track. */
static const uint16_t driveMakeups[4] = {256, 177, 119, 82};

static unsigned driveTier(unsigned track, unsigned recipe)
{
    // A fixed hash of the recipe: about 20% clean, 35% warm, 30% hot, 15% fuzz.
    const unsigned roll = ((track * 37u + recipe) * 2654435761u >> 24) % 100u;
    return roll < 20 ? DriveNone : roll < 55 ? DriveWarm : roll < 85 ? DriveHot : DriveFuzz;
}

static void drawDigital(Generator *g, unsigned track, unsigned recipe, uint32_t seed)
{
    DigitalStage *d = &g->digit;
    memset(d, 0, sizeof(*d));
    seed = (seed ^ 0x2545f491u) * 0x9e3779b1u;
    if (!seed) seed = 1;
    const DigitalRange *r = &digitalRanges[digitalCharacter(track, recipe)][track];
    d->on = 1;
    d->rng = seed | 1u;
    d->wet = 32;
    d->keepLow = r->keepLow;
    const unsigned tier = driveTier(track, recipe);
    d->driveQ4 = (uint16_t)(tier ? spread(&seed, driveGains[tier], 25) : 16);
    d->makeupQ8 = driveMakeups[tier];
    if (tier == DriveFuzz) {
        // Fuzz clips one side earlier: even harmonics.
        d->bias = (int32_t)between(&seed, 1500, 4000);
        d->zero = shaped(d->bias, 12000);
    }
    const unsigned light = randomWord(&seed) % 10 == 0;
    if (light) {
        // One draw in ten stays nearly clean, for contrast within a kit.
        d->bits = 16 - (10 + randomWord(&seed) % 2);
        return;
    }
    d->bits = 16 - between(&seed, r->bitsLow, r->bitsHigh);
    d->crumble = (uint8_t)between(&seed, 0, r->crumble);
    // A quarter of the draws keep every sample; the rest hold at a lower clock.
    if (randomWord(&seed) % 4) {
        const unsigned hz = between(&seed, r->holdLow, r->holdHigh);
        const unsigned rate = 1000u * g->rate;
        if (hz < rate) d->step = (uint32_t)(((uint64_t)hz << 32) / rate);
        // A third of the held clocks wander, so the aliasing turns to grit.
        if (randomWord(&seed) % 3 == 0) d->jitter = (uint16_t)between(&seed, 8, 40);
    }
    if (randomWord(&seed) % 100 < r->manglePct) {
        d->mangle = (uint8_t)between(&seed, 1, 3);
        d->mangleWet = (uint8_t)between(&seed, 10, 28);
    }
    // Time: 35% plain, 25% gated, 15% stepped, 15% stuttered, 10% reversed.
    const unsigned roll = randomWord(&seed) % 100;
    const unsigned rate = g->rate;
    d->gainQ12 = 4096;
    if (roll < 35) {
        d->timeMode = TimePlain;
    } else if (roll < 60) {
        d->timeMode = TimeGate;
        d->holdFrames = (uint16_t)(rate * (track == Kick ? between(&seed, 60, 200) : between(&seed, 20, 90)));
    } else if (roll < 75) {
        d->timeMode = TimeSteps;
        d->holdFrames = (uint16_t)(rate * between(&seed, 10, 50));
        d->stepFrames = (uint16_t)(rate * between(&seed, 10, 40));
        d->steps = 0;
    } else {
        d->timeMode = roll < 90 ? TimeStutter : TimeReverse;
        unsigned frames = rate * between(&seed, 2, 8);
        if (frames > GrainFrames) frames = GrainFrames;
        d->grainLength = (uint16_t)frames;
        d->repeats = (uint8_t)between(&seed, 2, 4);
        d->repeatLength = (uint16_t)frames;
    }
}

/* Next sample of a stutter or reversal, from the grain; false once it is done. */
static bool grainSample(DigitalStage *d, int32_t *sample)
{
    if (d->timeMode == TimeStutter) {
        // The grain, then shorter and shorter repeats of it, then the hit goes on.
        *sample = grainBuffer[d->grainPos++];
        if (d->grainPos >= d->repeatLength) {
            if (!d->repeats) {
                d->grainLength = 0;
                return true;
            }
            --d->repeats;
            d->grainPos = 0;
            d->repeatLength = (uint16_t)(d->repeatLength * 3u / 4u);
            if (d->repeatLength < 16) d->repeatLength = 16;
        }
        return true;
    }
    // Reversal: the grain backwards, then forwards, then the hit goes on.
    if (d->grainPhase == 0) {
        *sample = grainBuffer[d->grainLength - 1u - d->grainPos];
        if (++d->grainPos >= d->grainLength) {
            d->grainPhase = 1;
            d->grainPos = 0;
        }
        return true;
    }
    *sample = grainBuffer[d->grainPos];
    if (++d->grainPos >= d->grainLength) d->grainLength = 0;
    return true;
}

static int32_t digitalStage(Generator *g, int32_t x)
{
    DigitalStage *d = &g->digit;
    if (!d->on) return x;
    if (d->driveQ4 > 16) {
        const int32_t driven = ((clamp(x, 32767) * (int32_t)d->driveQ4) >> 4) + d->bias;
        x = shaped(driven, 12000) - d->zero;
    }
    int32_t low = 0, source = x;
    if (d->keepLow) {
        d->low += (x - d->low) >> d->keepLow;
        low = d->low;
        source = x - low;
    }
    const int32_t magnitude = abs32(x);
    if (magnitude > d->follow) d->follow = magnitude;
    else d->follow -= d->follow >> 9;
    bool take = true;
    if (d->step) {
        uint32_t step = d->step;
        if (d->jitter) {
            d->rng ^= d->rng << 13;
            d->rng ^= d->rng >> 17;
            d->rng ^= d->rng << 5;
            // Up to jitter/64 of a step either way.
            const int32_t wobble = (int32_t)((d->rng >> 16) & 0xffffu) - 32768;
            step += (uint32_t)(((int64_t)(step >> 6) * d->jitter * wobble) >> 15);
        }
        const uint32_t before = d->phase;
        d->phase += step;
        take = d->phase < before;
    }
    if (take) {
        int32_t v = source;
        if (d->mangle) {
            const int32_t m = abs32(v);
            int32_t mangled = m ^ (m >> d->mangle);
            if (v < 0) mangled = -mangled;
            v += ((mangled - v) * d->mangleWet) >> 5;
        }
        // Coarser steps as the hit decays.
        unsigned q = d->bits;
        if (d->crumble) {
            if (d->follow < 6000) ++q;
            if (d->crumble >= 2 && d->follow < 1500) ++q;
            if (d->crumble >= 3 && d->follow < 400) ++q;
        }
        const int32_t rounded = ((abs32(v) + ((1 << q) >> 1)) >> q) << q;
        d->held = v < 0 ? -rounded : rounded;
    }
    const int32_t wet = d->held + low;
    int32_t out = ((x + (((wet - x) * d->wet) >> 5)) * (int32_t)d->makeupQ8) >> 8;
    if (d->timeMode == TimeGate || d->timeMode == TimeSteps) {
        // After the hold the gate shuts in a millisecond; steps halve the
        // level every step, four times, then shut.
        if (g->frame >= d->holdFrames) {
            if (d->timeMode == TimeGate) {
                if (d->gainQ12) d->gainQ12 = d->gainQ12 > 4096 / GateRamp ? (uint16_t)(d->gainQ12 - 4096 / GateRamp) : 0;
            } else {
                // ramp counts down to the next step, so no divide per sample.
                if (d->ramp == 0) {
                    d->ramp = d->stepFrames;
                    d->gainQ12 = ++d->steps > 4 ? 0 : (uint16_t)(d->gainQ12 >> 1);
                }
                --d->ramp;
            }
        }
        out = (out * (int32_t)d->gainQ12) >> 12;
    }
    return out;
}

static int32_t makeSample(Generator *g)
{
#if POCKET_WAVEFOLD >= 3
    g->foldSweep += g->foldSweepStep;
#endif
    int32_t sample;
    if (g->voice) sample = voiceSample(g);
    else switch (building) {
    case Kick: sample = kickSample(g); break;
    case Snare: sample = snareSample(g); break;
    case Hat: sample = hatSample(g); break;
    case Plate: sample = plateSample(g); break;
    case Circuit: sample = circuitSample(g); break;
    default: sample = impactSample(g); break;
    }
    if (building != Kick && (!g->voice || g->couple)) {
        int32_t metal = metalSample(g, sample);
#if POCKET_DIGITAL_DRIVE
        if (building != Hat) metal = digitalSample(g, metal, g->metal.envelope);
#endif
#if POCKET_WAVEFOLD >= 3
        sample >>= building >= Plate ? 3 : 1;
#else
        if (building == Plate) sample >>= 3;
        else if (building >= Circuit) sample = (sample * 5) >> 3;
#endif
        sample += metal;
    }
    if (building != Kick) {
        if (g->frame < 9) sample = sample * g->frame / 9;
#if POCKET_SHORT_DELAYS
        if (!g->voice) sample += shortDelaySample(g, sample);
#endif
    }
    g->dc += (sample * 32 - g->dc) >> 9;
    return digitalStage(g, shaped(sample - (g->dc >> 5), 22000));
}

enum { TintLow = 1, TintHigh, TintPeak, TintNotch };

/* The widening, drawn from the sound's seed without touching the recipe's
 * own draws: a speed (pitch and length together) and a filter colour. */
static void drawWidening(Generator *g, unsigned track, uint32_t seed)
{
    const unsigned band = seed & 7u, colour = (seed >> 3) & 7u;
    seed ^= 0x7f4a7c15u;
    if (!seed) seed = 1;
    // Speed ranges in Q12 per track: kick, snare, hat, plate, circuit, impact.
    static const uint16_t slowest[Tracks] = {2660, 2870, 2460, 2250, 2250, 2250};
    static const uint16_t fastest[Tracks] = {6140, 6140, 5730, 6550, 6550, 6550};
    {
        // Even in log steps: the band picks an eighth of the range, the
        // seed a place in it.
        const uint32_t steps = band * 8u + randomWord(&seed) % 9u;
        uint32_t speed = slowest[track];
        const uint32_t ratio = (uint32_t)(((uint64_t)fastest[track] << 12) / slowest[track]);
        // speed * ratio^(steps/64), by repeated square roots of the ratio.
        uint32_t root = ratio;
        uint32_t roots[6];
        for (unsigned i = 0; i < 6; ++i) {
            // Integer square root of root << 12, a Q12 value.
            uint32_t x = root << 12, r = 0, bit = 1u << 30;
            while (bit > x) bit >>= 2;
            while (bit) {
                if (x >= r + bit) { x -= r + bit; r = (r >> 1) + bit; }
                else r >>= 1;
                bit >>= 2;
            }
            roots[i] = root = r;
        }
        for (unsigned i = 0; i < 6; ++i)
            if (steps & (32u >> i)) speed = (speed * roots[i]) >> 12;
        if (steps == 64) speed = fastest[track];
        g->speedQ12 = (uint16_t)speed;
        g->speedPhase = 4096;
    }
    // Colours 0-2 leave the sound as it is; 3-7 filter it.
    static const uint8_t modes[8] = {0, 0, 0, TintLow, TintHigh, TintPeak, TintNotch, TintPeak};
    if (modes[colour]) {
        const unsigned rate = g->rate;
        unsigned mode = modes[colour], hz;
        if (track == Kick) mode = colour & 1u ? TintLow : TintPeak;
        if (track == Kick) hz = mode == TintLow ? between(&seed, 500, 1800) : between(&seed, 60, 400);
        else if (mode == TintLow) hz = between(&seed, 1200, rate * 160u);
        else if (mode == TintHigh) hz = between(&seed, 200, 1800);
        else hz = between(&seed, 250, rate * 170u);
        // Chamberlin state variable filter: f = 2 sin(pi hz / rate), Q12.
        const uint32_t f = (uint32_t)((25736u * hz) / (rate * 1000u));   /* 2 pi hz / rate, Q12 */
        g->tintF = (int16_t)(f - ((f * f / 4096u) * f / 4096u) / 6u);
        // Damping 1/Q: Q 0.7 to 4 (peaks narrower, up to 5).
        g->tintDamp = (int16_t)(mode == TintPeak ? between(&seed, 820, 2900) : between(&seed, 1020, 5800));
        g->tintBoost = (int16_t)between(&seed, 1200, 3600);
        g->tintMode = (uint8_t)mode;
    }
    if (randomWord(&seed) & 1u) {
        // A cut: the sound holds 12-140 ms, then falls by 60 dB in 25-400 ms.
        const unsigned rate = g->rate;
        g->cutHold = (uint16_t)(between(&seed, 12, 140) * rate);
        const unsigned fall = between(&seed, 25, 400) * rate;     /* frames */
        // e^(-6.9 / fall) in Q16, near 1 - 6.9 / fall.
        g->cutLoss = (uint16_t)(65536u - (452200u / fall < 65535u ? 452200u / fall : 65535u));
        g->cutGain = 65536;
    }
}

static inline int32_t tintSample(Generator *g, int32_t x)
{
    const int32_t high = x - g->tintLow - ((g->tintDamp * g->tintBand) >> 12);
    g->tintBand += (g->tintF * high) >> 12;
    g->tintLow += (g->tintF * g->tintBand) >> 12;
    switch (g->tintMode) {
    case TintLow: return g->tintLow;
    case TintHigh: return high;
    case TintPeak: return x + ((g->tintBand * g->tintBoost) >> 12);
    default: return g->tintLow + high;
    }
}

/* A sample of the drawn sound, the generator stepping one frame per sample
 * it makes: played at another speed, it reads between two of them. */
static int32_t drawnSample(Generator *g)
{
    int32_t sample;
    if (!g->speedQ12) {
        sample = makeSample(g);
        ++g->frame;
    } else {
        while (g->speedPhase >= 4096) {
            g->speedPrev = g->speedNext;
            g->speedNext = (int16_t)clip16(makeSample(g));
            ++g->frame;
            g->speedPhase -= 4096;
        }
        sample = g->speedPrev + (((g->speedNext - g->speedPrev) * (int32_t)g->speedPhase) >> 12);
        g->speedPhase += g->speedQ12;
    }
    if (g->tintMode) sample = shaped(tintSample(g, sample), 26000);
    if (g->cutLoss) {
        if (g->cutHold) --g->cutHold;
        else g->cutGain = (int32_t)(((int64_t)g->cutGain * g->cutLoss) >> 16);
        sample = (int32_t)(((int64_t)sample * g->cutGain) >> 16);
    }
    return sample;
}

/* Temporary sounds keep four bits a frame. Each 32-frame block picks one
 * of four predictors (those of the SNES BRR format) and a step on a
 * half-octave scale, choosing the pair with the least error after decoding.
 * Tonal sounds and decays come out 4-24 dB cleaner than plain block scaling;
 * noise gains least. */
static const uint16_t codeSteps[26] = {
    1, 1, 2, 3, 4, 6, 8, 11, 16, 23, 32, 45, 64, 91, 128, 181, 256, 362, 512, 724,
    1024, 1448, 2048, 2896, 4096, 5793,
};

/* Q16 reciprocals of codeSteps, so the encoder does not divide. */
static const uint16_t codeReciprocals[26] = {
    65535, 65535, 32768, 21845, 16384, 10923, 8192, 5958, 4096, 2849, 2048, 1456, 1024, 720,
    512, 362, 256, 181, 128, 91, 64, 45, 32, 23, 16, 11,
};

static inline __attribute__((always_inline)) int32_t codePredict(unsigned filter, int32_t s1, int32_t s2)
{
    switch (filter) {
    case 1: return (s1 * 15) >> 4;
    case 2: return ((s1 * 61) >> 5) - ((s2 * 15) >> 4);
    case 3: return ((s1 * 115) >> 6) - ((s2 * 13) >> 4);
    default: return 0;
    }
}

static inline __attribute__((always_inline)) int32_t codeDecode(unsigned header, unsigned code, int32_t *history)
{
    const int32_t residual = (int32_t)(code ^ 8u) - 8;
    const int32_t value = clip16(codePredict(header >> 5, history[0], history[1]) + residual * codeSteps[header & 31u]);
    history[1] = history[0];
    history[0] = value;
    return value;
}

/* The encoder searches one predictor per bake slice, while the next block
 * is being rendered, so no slice runs the whole search. */
typedef struct {
    int16_t samples[Quantum];
    uint8_t codes[Quantum];
    int32_t history[2], bestHistory[2];
    uint32_t best;
    uint16_t base;
    uint8_t header, filter;
    bool pending;
} Encoder;
static Encoder encoder;

static void encodeStart(const int16_t *samples, unsigned base)
{
    memcpy(encoder.samples, samples, sizeof(encoder.samples));
    encoder.base = (uint16_t)base;
    encoder.best = UINT32_MAX;
    encoder.filter = 0;
    encoder.pending = true;
}

/* Try one predictor on the pending block; after the last, store the block. */
static void encodeStep(PreviewClip *clip)
{
    const int16_t *x = encoder.samples;
    const unsigned filter = encoder.filter;
    // Start the search near the step that fits the open-loop residual.
    int32_t s1 = encoder.history[0], s2 = encoder.history[1], peak = 0;
    for (unsigned i = 0; i < Quantum; ++i) {
        const int32_t r = abs32(x[i] - codePredict(filter, s1, s2));
        if (r > peak) peak = r;
        s2 = s1;
        s1 = x[i];
    }
    unsigned first = 0;
    while (first < 25 && codeSteps[first] * 7 < peak) ++first;
    first = first > 2 ? first - 2 : 0;
    uint8_t codes[Quantum];
    for (unsigned k = first; k < first + 4 && k < 26; ++k) {
        const int32_t step = codeSteps[k];
        const int32_t reciprocal = codeReciprocals[k];
        const int32_t reach = 9 * step;
        int32_t history[2] = {encoder.history[0], encoder.history[1]};
        uint32_t error = 0;
        unsigned i = 0;
        for (; i < Quantum; ++i) {
            const int32_t prediction = codePredict(filter, history[0], history[1]);
            int32_t r = x[i] - prediction;
            r = r > reach ? reach : r < -reach ? -reach : r;
            int32_t q = (r * reciprocal + 32768) >> 16;   /* r / step, rounded */
            q = q > 7 ? 7 : q < -8 ? -8 : q;
            const int32_t value = clip16(prediction + q * step);
            const int32_t d = (value - x[i]) >> 2;
            error += (uint32_t)(d * d);
            codes[i] = (uint8_t)(q & 15);
            history[1] = history[0];
            history[0] = value;
            if (error >= encoder.best) break;
        }
        if (i == Quantum && error < encoder.best) {
            encoder.best = error;
            encoder.header = (uint8_t)(filter << 5 | k);
            memcpy(encoder.codes, codes, sizeof(codes));
            encoder.bestHistory[0] = history[0];
            encoder.bestHistory[1] = history[1];
        }
    }
    if (++encoder.filter < 4) return;
    uint8_t *pcm = &clip->pcm[encoder.base >> 1];
    for (unsigned i = 0; i < Quantum; i += 2) pcm[i >> 1] = (uint8_t)(encoder.codes[i] | (encoder.codes[i + 1] << 4));
    clip->header[encoder.base >> 5] = encoder.header;
    encoder.history[0] = encoder.bestHistory[0];
    encoder.history[1] = encoder.bestHistory[1];
    encoder.pending = false;
}

static unsigned baking = Tracks, bakeFrame;
// The block being generated or baked: one build runs at a time.
static int16_t blockSamples[Quantum];
static int32_t blockPeak;
static void queuePreview(uint32_t seed);
static int32_t bakePreviewFrame(PreviewFx *fx, const Clip *source);

static void bakeSlice(unsigned count)
{
    PreviewFx *fx = &previewFx[baking];
    PreviewClip *clip = &previewClips[baking];
    if (encoder.pending) encodeStep(clip);
    for (unsigned n = 0; n < count && bakeFrame < PreviewFrames; ++n) {
        int32_t sample = bakePreviewFrame(fx, replacement);
        if (bakeFrame >= PreviewFrames - 128) sample = (sample * (int32_t)(PreviewFrames - bakeFrame)) >> 7;
        blockSamples[bakeFrame & (Quantum - 1)] = (int16_t)clip16(sample);
        if ((++bakeFrame & (Quantum - 1)) == 0) {
            // Slices bigger than eight frames reach here before the search ends.
            while (encoder.pending) encodeStep(clip);
            encodeStart(blockSamples, bakeFrame - Quantum);
        }
    }
    if (bakeFrame >= PreviewFrames)
        while (encoder.pending) encodeStep(clip);
    if (bakeFrame >= PreviewFrames) {
        const unsigned mask = 1u << baking;
        previewInstalled[baking] = previewChoice[baking];
        previewPending &= ~mask;
        previewReady |= mask;
        baking = Tracks;
    }
}

static int prepare(unsigned count)
{
    if (baking != Tracks) {
        // A saved sound draw needs the spare buffer: drop the bake and redo it later.
        if (pending) baking = Tracks;
        else if (previewHeld) return 0;
        else {
            bakeSlice(count);
            return 1;
        }
    }
    if (previewBuild && previewHeld) {
        if (!pending) return 0;
        // A saved patch edit can proceed while the temporary kit is frozen.
        building = Tracks;
        previewBuild = false;
    }
    if (building == Tracks) {
        // Setting up a patch is a slice of its own, so no slice does both.
        if (pending) startReplacement(__builtin_ctz((unsigned)pending), false);
        else if (previewPending && !previewHeld) startReplacement(__builtin_ctz((unsigned)previewPending), true);
        else return 0;
        blockPeak = 0;
        return 1;
    }
    Generator *g = &generator;
    const unsigned frames = ClipFrames;
    const unsigned head = replacement->head;
    // Work in steps of a few samples; each 32-sample block is scaled and
    // stored once it is complete.
    for (unsigned n = 0; n < count && g->stored < frames; ++n) {
        DigitalStage *d = &g->digit;
        int32_t sample;
        if (d->grainLength && d->grainFill < d->grainLength) {
            // A stutter or reversal first renders its grain, unheard.
            sample = drawnSample(g);
            if (g->trimQ8 != 256) sample = (sample * (int32_t)g->trimQ8) >> 8;
            grainBuffer[d->grainFill++] = (int16_t)clip16(sample);
            continue;
        }
        if (!d->grainLength || !grainSample(d, &sample)) {
            sample = drawnSample(g);
            if (g->trimQ8 != 256) sample = (sample * (int32_t)g->trimQ8) >> 8;
        }
        sample = clip16(sample);
        const unsigned generated = g->outFrame++;
        // decimA and decimB hold the two 24 kHz samples before this one.
        const int32_t before = g->decimA, centre = g->decimB;
        g->decimA = g->decimB;
        g->decimB = (int16_t)sample;
        if (head && generated >= head) {
            // The tail keeps every second 24 kHz sample, low-passed
            // (1, 2, 1) / 4 so it does not alias. Each is stored once the
            // sample after it exists.
            if (!((generated - head) & 1u)) continue;
            sample = (before + 2 * centre + sample) >> 2;
        }
        if (g->stored >= frames - 256)
            sample = (sample * ((int32_t)frames - (int32_t)g->stored)) >> 8;
        blockSamples[g->stored & (Quantum - 1)] = (int16_t)sample;
        if (abs32(sample) > blockPeak) blockPeak = abs32(sample);
        if ((++g->stored & (Quantum - 1)) == 0) {
            const unsigned base = g->stored - Quantum;
            unsigned shift = 0;
            while ((blockPeak >> shift) > 126) ++shift;
            replacement->gain[base / Quantum] = shift;
            const int32_t rounding = (1 << shift) >> 1;
            for (unsigned i = 0; i < Quantum; ++i) {
                const int32_t magnitude = (abs32(blockSamples[i]) + rounding) >> shift;
                replacement->pcm[base + i] = (int8_t)(blockSamples[i] < 0 ? -magnitude : magnitude);
            }
            blockPeak = 0;
        }
    }
    if (g->stored == frames) {
        const unsigned mask = 1u << building;
        if (previewBuild) {
            // Source rendered: bake the treatment in later slices. The track
            // plays its saved sound if a hold starts before the bake ends.
            PreviewFx *fx = &previewFx[building];
            fx->position = 0;
            fx->elapsed = 0;
            fx->low1 = fx->low2 = fx->high = 0;
            fx->envelope = 32767;
            fx->repeatsLeft = fx->repeats;
            fx->gain = fx->level;
            previewReady &= ~mask;
            baking = building;
            bakeFrame = 0;
            encoder.history[0] = encoder.history[1] = 0;
            encoder.pending = false;
            previewBuild = false;
        } else if (!(pending & mask)) {
            Clip *old = trackClips[building];
            trackClips[building] = replacement;
            if (editRequested & mask) {
                clipEdits[building] = generator.edit;
                editRequested &= ~mask;
            }
            replacement = old;
            if (audition & mask) pocket_drums_trigger(mask);
            else active &= ~mask;
            audition &= ~mask;
        }
        building = Tracks;
    }
    return 1;
}

void pocket_drums_set_tempo(unsigned tenthsBpm)
{
    if (tenthsBpm < 200) tenthsBpm = 200;
    if (tenthsBpm > 3000) tenthsBpm = 3000;
    // A sixteenth is 60000 / 4 / bpm ms: 150000 / tenths, in tenths of a ms.
    const uint16_t length = (uint16_t)(1500000u / tenthsBpm);
    if (length == sixteenthTenthsMs) return;
    sixteenthTenthsMs = length;
    // Prepare a kit whose repeats and gates fit the new tempo.
    if (!previewHeld) {
        if (previewBuild) {
            building = Tracks;
            previewBuild = false;
        }
        baking = Tracks;
        queuePreview(nextPreviewSeed ^ length);
    }
}

/* Saved kit layout. Version 1; fields only ever get appended. */
typedef struct {
    uint8_t magic, version, springPatch, springAmount;
    uint8_t choice[Tracks], trackAmount[Tracks];
    uint32_t seeds[Tracks];
    SpringSettings spring;
    /* Version 2 */
    uint8_t level[Tracks];
    int8_t pan[Tracks];
    /* Version 3: tracks whose sound goes through the digital stage. */
    uint8_t digital;
    /* Version 4: tracks whose sound is widened. */
    uint8_t widened;
} SavedKit;
_Static_assert(sizeof(SavedKit) <= POCKET_DRUMS_KIT_BYTES, "kit outgrew its record");
enum { KitMagic = 0x4b, KitVersion = 4 };
/* Version 1 ended before the levels and pans. */
#define KIT_V1_BYTES offsetof(SavedKit, level)
_Static_assert(sizeof(SavedKit) <= POCKET_DRUMS_KIT_BYTES, "kit record too large");

unsigned pocket_drums_save_kit(uint8_t *out)
{
    SavedKit kit;
    memset(&kit, 0, sizeof(kit));
    kit.magic = KitMagic;
    kit.version = KitVersion;
    kit.springPatch = masterSpring.patch;
    kit.springAmount = masterSpring.amount;
    for (unsigned track = 0; track < Tracks; ++track) {
        kit.choice[track] = choice[track];
        kit.trackAmount[track] = trackSpring[track].amount;
        kit.seeds[track] = seeds[track];
    }
    kit.spring = masterSpring.target;
    for (unsigned track = 0; track < Tracks; ++track) {
        kit.level[track] = mixLevel[track];
        kit.pan[track] = mixPan[track];
    }
    kit.digital = digitalTracks;
    kit.widened = widenedTracks;
    memcpy(out, &kit, sizeof(kit));
    return sizeof(kit);
}

bool pocket_drums_load_kit(const uint8_t *data, unsigned length)
{
    SavedKit kit;
    if (length < KIT_V1_BYTES) return false;
    memset(&kit, 0, sizeof(kit));
    memcpy(&kit, data, length < sizeof(kit) ? length : sizeof(kit));
    if (kit.magic != KitMagic || kit.version < 1 || kit.version > KitVersion) return false;
    if (kit.version < 2 || length < offsetof(SavedKit, digital)) {
        // Kits saved before levels and pans play at full level, centred.
        for (unsigned track = 0; track < Tracks; ++track) {
            kit.level[track] = 4;
            kit.pan[track] = 0;
        }
    }
    for (unsigned track = 0; track < Tracks; ++track)
        if (kit.choice[track] >= recipeTotal(track)) return false;
    // Kits saved before the digital stage play without it, as they were saved.
    const uint8_t digital = kit.version >= 3 && length > offsetof(SavedKit, digital) ? kit.digital : 0;
    // Likewise kits saved before the widening play without it.
    const uint8_t widened = kit.version >= 4 && length > offsetof(SavedKit, widened) ? kit.widened : 0;
    for (unsigned track = 0; track < Tracks; ++track) {
        const unsigned bit = 1u << track;
        if (kit.choice[track] != choice[track] || kit.seeds[track] != seeds[track] ||
            ((digital ^ digitalTracks) & bit) || ((widened ^ widenedTracks) & bit)) {
            digitalTracks = (uint8_t)((digitalTracks & ~bit) | (digital & bit));
            widenedTracks = (uint8_t)((widenedTracks & ~bit) | (widened & bit));
            choice[track] = kit.choice[track];
            seeds[track] = kit.seeds[track];
            remainingRecipes[track] &= ~(1u << choice[track]);
            if (!remainingRecipes[track]) remainingRecipes[track] = drawableRecipes(track) & ~(1u << choice[track]);
            pending |= bit;
            editRequested |= bit;
        }
        pocket_drums_set_track_spring_amount(track, kit.trackAmount[track]);
        pocket_drums_set_track_level(track, kit.level[track] >= 1 && kit.level[track] <= 4 ? kit.level[track] : 4);
        pocket_drums_set_track_pan(track, kit.pan[track] >= -2 && kit.pan[track] <= 2 ? kit.pan[track] : 0);
    }
    // The amount sets the dry level from a formula; the saved level wins, so
    // the kit sounds exactly as it did when saved.
    pocket_drums_set_spring_amount(kit.springAmount);
    masterSpring.patch = kit.springPatch;
    masterSpring.target = kit.spring;
    masterSpring.settingsChanging = true;
    return true;
}

int pocket_drums_prepare(void)
{
    return prepare(64);
}

int pocket_drums_prepare_slice(void)
{
    return prepare(PrepareStep);
}

static inline __attribute__((always_inline)) int32_t clipSample(const Clip *clip, unsigned frame)
{
    return clip->pcm[frame] * (1 << clip->gain[frame >> 5]);
}

/* A clip's sample at a 24 kHz output frame: the head is stored at 24 kHz,
 * the tail at 12 kHz and interpolated. */
static inline __attribute__((always_inline)) int32_t clipAt(const Clip *clip, unsigned frame)
{
    const unsigned head = clip->head;
    if (frame < head) return clipSample(clip, frame);
    const unsigned tail = frame - head;
    const unsigned index = head + (tail >> 1);
    const int32_t a = clipSample(clip, index);
    if (!(tail & 1u)) return a;
    return index + 1 < ClipFrames ? (a + clipSample(clip, index + 1)) >> 1 : a >> 1;
}


/* Bake one frame of a temporary hit through its treatment, reading the
 * 8-bit source clip just rendered into the spare clip buffer. */
/* The temporary kit plays the hat at 24 kHz and the rest at 12 kHz. */
static inline int32_t previewSource(const Clip *source, unsigned frame, bool fullRate)
{
    if (fullRate) return clipAt(source, frame);
    const unsigned at = 2 * frame;
    return (clipAt(source, at) + clipAt(source, at + 1)) >> 1;
}

static int32_t bakePreviewFrame(PreviewFx *fx, const Clip *source)
{
    enum { Edge = 32 };  /* source frames of fade on each side of a loop jump */
    const bool fullRate = baking == Hat;
    const unsigned frames = fullRate ? clipLength(source) : clipLength(source) >> 1;
    const uint32_t limit = (uint32_t)frames << 12;
    const uint32_t loopEnd = (uint32_t)(fx->loopStart + fx->span) << 12;
    if (fx->repeatsLeft && fx->position >= loopEnd) {
        fx->position -= (uint32_t)fx->span << 12;
        --fx->repeatsLeft;
        fx->gain = (uint16_t)((fx->gain * fx->decayQ8) >> 8);
        fx->jumped = 0;
    }
    if (fx->position >= limit || (fx->gate && fx->elapsed >= fx->gate)) return 0;
    const uint32_t at = fx->position;
    const unsigned frame = at >> 12;
    const int32_t a = previewSource(source, frame, fullRate);
    const int32_t b = frame + 1 < frames ? previewSource(source, frame + 1, fullRate) : 0;
    int32_t sample = a + (((b - a) * (int32_t)((at >> 4) & 255u)) >> 8);
    if (fx->highA) {
        fx->high += ((sample - fx->high) * fx->highA) >> 15;
        sample -= fx->high;
    }
    if (fx->drive > 256) sample = (shaped((sample * fx->drive) >> 8, 14000) * fx->makeup) >> 8;
    if (fx->lowPoles) {
        fx->low1 += ((sample - fx->low1) * fx->lowA) >> 15;
        sample = fx->low1;
        if (fx->lowPoles > 1) {
            fx->low2 += ((sample - fx->low2) * fx->lowA) >> 15;
            sample = fx->low2;
        }
    }
    if (fx->crush) sample = (int32_t)((uint32_t)sample & ~((1u << fx->crush) - 1u));
    if (fx->envelopeMul) {
        if (fx->elapsed >= fx->envelopeHold) fx->envelope = (fx->envelope * fx->envelopeMul) >> 15;
        sample = (sample * fx->envelope) >> 15;
    }
    if (fx->gain != 256) sample = (sample * fx->gain) >> 8;
    // Fade out into each loop jump and back in after it, so repeats do not click.
    if (fx->repeatsLeft) {
        const uint32_t left = (loopEnd - at) >> 12;
        if (left < Edge) sample = (sample * (int32_t)left) >> 5;
    }
    if (fx->jumped < Edge) {
        if (fx->repeats != fx->repeatsLeft) sample = (sample * (int32_t)fx->jumped) >> 5;
        ++fx->jumped;
    }
    if (fx->gate) {
        const unsigned remaining = fx->gate - fx->elapsed;
        if (remaining < fx->fade) sample = (sample * (int32_t)((remaining * fx->fadeRecip) >> 8)) >> 8;
    }
    if (fx->elapsed < UINT16_MAX) ++fx->elapsed;
    fx->position += fx->step;
    return clip16(sample);
}

static inline __attribute__((always_inline)) int32_t previewSample(const PreviewClip *clip, unsigned track, unsigned frame)
{
    // Frames decode in order from the strike; a repeated frame reuses the last value.
    PreviewPlay *play = &previewPlay[track];
    if (frame + 1 == play->nextFrame) return play->last;
    if (frame != play->nextFrame) return 0;
    const unsigned code = (clip->pcm[frame >> 1] >> ((frame & 1u) * 4)) & 15u;
    int32_t history[2] = {play->history[0], play->history[1]};
    const int32_t sample = codeDecode(clip->header[frame >> 5], code, history);
    play->history[0] = (int16_t)history[0];
    play->history[1] = (int16_t)history[1];
    ++play->nextFrame;
    // A per-press spectral tilt keeps quick re-presses apart.
    const int32_t difference = sample - play->previous;
    play->previous = (int16_t)sample;
    play->last = (int16_t)clip16(sample + ((difference * (2 * (int32_t)previewColour[track] - 3)) >> 3));
    return play->last;
}

/* Play a baked temporary hit. Returns true when done. */
#ifdef ARDUINO_ARCH_BR25
__attribute__((section(".volatile_ram_code"), noinline))
#endif
static bool mixPreview(unsigned track, const PreviewClip *clip, int32_t *destination, unsigned size)
{
    const bool fullRate = track == Hat;
    const unsigned length = fullRate ? PreviewFrames : 2 * PreviewFrames;
    unsigned position = positions[track];
    if (size > length - position) size = length - position;
    int32_t right = next[track];
    if (fullRate) {
        for (unsigned i = 0; i < size; ++i) destination[i] += previewSample(clip, track, position + i);
    } else {
        unsigned i = 0;
        if (size && (position & 1u)) destination[i++] += right;
        unsigned frame = (position + 1) >> 1;
        for (; i + 1 < size; i += 2) {
            const int32_t left = right;
            right = frame < PreviewFrames ? previewSample(clip, track, frame++) : 0;
            destination[i] += (left + right) >> 1;
            destination[i + 1] += right;
        }
        if (i < size) {
            const int32_t left = right;
            right = frame < PreviewFrames ? previewSample(clip, track, frame) : 0;
            destination[i] += (left + right) >> 1;
        }
    }
    next[track] = (int16_t)right;
    positions[track] = position + size;
    return positions[track] >= length;
}

/* Play a saved hit through its micro-edit. Returns true when done. */
#ifdef ARDUINO_ARCH_BR25
__attribute__((section(".volatile_ram_code"), noinline))
#endif
static bool mixEdited(unsigned track, const Clip *clip, int32_t *destination, unsigned size)
{
    const ClipEdit *edit = &clipEdits[track];
    EditState *st = &editStates[track];
    const uint32_t end = (uint32_t)clipLength(clip) << 16;
    const int32_t base = 65536;
    bool done = false;
    for (unsigned i = 0; i < size; ++i) {
        switch (edit->type) {
        case EditRatchet:
            if (st->phase == 0) {
                if (!st->mark) st->mark = (uint32_t)edit->length << 16;
                if (st->position >= st->mark) {
                    if (st->repeat < edit->repeats) {
                        ++st->repeat;
                        st->position = 0;
                        st->mark = (uint32_t)(((uint64_t)st->mark * edit->shrinkQ8) >> 8);
                        if (st->mark < (32u << 16)) st->mark = 32u << 16;
                        st->step = (int32_t)(((int64_t)st->step * edit->riseQ8) >> 8);
                        st->gain = (uint16_t)((st->gain * 235u) >> 8);
                    } else {
                        st->phase = 1;
                        st->position = 0;
                    }
                }
            }
            break;
        case EditRewind:
            if (st->phase == 0 && st->position >= ((uint32_t)edit->point << 16)) {
                st->phase = 1;
                st->step = -(int32_t)(((int64_t)base * edit->rateQ8) >> 8);
            } else if (st->phase == 1 && st->position < (uint32_t)-st->step) {
                done = true;
            }
            break;
        case EditTapeStop:
            if (st->phase == 0 && st->position >= ((uint32_t)edit->point << 16)) {
                st->phase = 1;
                st->stepChange = st->step / edit->hold;
                if (!st->stepChange) st->stepChange = 1;
            } else if (st->phase == 1) {
                st->step -= st->stepChange;
                if (st->step <= 0) done = true;
            }
            break;
        default: /* EditFreeze */
            if (st->phase == 0 && st->position >= ((uint32_t)edit->point << 16)) {
                st->phase = 1;
                st->mark = st->position;
                st->counter = edit->hold;
                st->gainChange = (uint16_t)(st->gain / edit->hold + 1);
            } else if (st->phase == 1) {
                if (st->position >= st->mark + ((uint32_t)edit->span << 16)) st->position -= (uint32_t)edit->span << 16;
                st->gain = st->gain > st->gainChange ? st->gain - st->gainChange : 0;
                if (!--st->counter || !st->gain) done = true;
            }
            break;
        }
        if (done || st->position >= end) {
            done = true;
            break;
        }
        const unsigned frame = st->position >> 16;
        const int32_t a = clipAt(clip, frame);
        const int32_t b = frame + 1 < (end >> 16) ? clipAt(clip, frame + 1) : 0;
        int32_t sample = a + (((b - a) * (int32_t)((st->position >> 8) & 255u)) >> 8);
        if (st->gain != 4096) sample = (sample * st->gain) >> 12;
        destination[i] += sample;
        st->position += (uint32_t)st->step;
    }
    positions[track] += size;
    return done;
}

#ifdef ARDUINO_ARCH_BR25
__attribute__((section(".volatile_ram_code"), noinline))
#endif
static void mixClip(unsigned track, const Clip *clip, int32_t *destination, unsigned size)
{
    unsigned position = positions[track];
    const unsigned head = clip->head;
    unsigned i = 0;
    for (; i < size && position < head; ++i, ++position)
        destination[i] += clipSample(clip, position);
    if (i < size) {
        unsigned tail = position - head;
        unsigned index = head + (tail >> 1);
        int32_t a = clipSample(clip, index);
        for (; i < size; ++i, ++tail) {
            if (!(tail & 1u)) {
                destination[i] += a;
            } else {
                const int32_t b = index + 1 < ClipFrames ? clipSample(clip, index + 1) : 0;
                destination[i] += (a + b) >> 1;
                a = b;
                ++index;
            }
        }
        position = head + tail;
    }
    positions[track] = position;
}

/* Output stage. Makeup gain lifts the mix 9 dB above the earlier fixed 5/8,
 * and a soft knee rounds transients above about -4.7 dBFS. It never exceeds
 * 1.5 times the knee, so peaks stay under the ceiling. A stereo-linked
 * look-ahead limiter is the safety: the output is delayed by one 1 ms block,
 * so each block's peak is known before those samples leave. The gain ramps
 * down ahead of them, holds until they are out, then recovers over about
 * 60 ms. One divide per block. */
enum { MakeupQ8 = 724, Knee = 19000, LimitCeiling = 29000, LookAhead = OutputBlock };
static int32_t aheadLeft[LookAhead], aheadRight[LookAhead];
static unsigned aheadPosition, limitHold;
static int32_t limitGain = 16384;   /* Q14 */
static uint32_t limitReductionBlocks, limitBlocks; /* how often the limiter works */
static int32_t limitMinimumGain = 16384;

/* Separate tracks for USB: each track after its level and envelope, before its pan and the
 * master spring, with the mix's own headroom, makeup gain and soft knee, so the six together
 * sound as loud as the mix. They wait in the same one-block look-ahead as the mix, so every
 * channel leaves sample-aligned. */
static int16_t stemAhead[LookAhead][Tracks];
static bool stemsRunning;

static inline __attribute__((always_inline)) int16_t stemSample(int32_t sample)
{
    return (int16_t)clip16(shaped((((sample * 5) >> 3) * MakeupQ8) >> 8, Knee));
}

void pocket_drums_render(int16_t *output, unsigned count)
{
    pocket_drums_render_tracks(output, NULL, count);
}

/* Render count stereo frames, interleaved left and right, and when tracks is not NULL,
 * count frames of Tracks mono samples there. */
static inline __attribute__((always_inline)) int32_t hitStage(const Hit *hit, int32_t *held, uint8_t *left, int32_t sample)
{
    static const int16_t gains[] = {16, 32, 64, 128};      /* Q4: x1, x2, x4, x8 */
    static const int16_t makeups[] = {256, 142, 90, 70};    /* measured: each tier's rise undone */
    static const uint8_t holds[] = {1, 2, 3, 5};
    static const uint8_t drops[] = {0, 8, 10, 12};          /* bits dropped */
    const unsigned drive = hit->drive, crush = hit->crush;
    if (drive) sample = (shaped((sample * gains[drive]) >> 4, 16000) * makeups[drive]) >> 8;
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

/* Hold: from FreezeAt into the hit, two read heads loop a grain of the sound
 * under crossfading triangle windows that always sum to one, each moving its
 * grain a little each time round so the frozen sound shimmers rather than
 * buzzes. It starts at the level the sound has there, lifted toward its
 * attack if it has already faded, and dies away over the hold's time. It
 * reads the track's clip in place: no buffer. */
enum { FreezeAt = 768, Grain = 1024, GrainHalf = 512, GrainWander = 255 };
typedef struct {
    const Clip *clip;
    int32_t gain;                 /* Q16 */
    int32_t fadeStep;             /* Q16 per sample over the handoff block, then 0 */
    int32_t crushHeld;
    uint16_t decay;               /* Q16 per block */
    uint16_t base, startA, startB, phase;
    int16_t level, panLeft, panRight;
    uint16_t dry, send;
    uint8_t drive, crush, crushLeft, track;
    bool on;
} Freeze;
/* One frozen voice per track, and one slot for a voice being replaced to fade
 * out in (RAM is tight: the Bluetooth stack needs the heap this would take). */
static Freeze freezes[Tracks], retiring;
static uint32_t freezeDraw = 0x51F15EEDu;

static bool startFreeze(unsigned track, const Clip *clip, unsigned at, int16_t level, int16_t panLeft, int16_t panRight,
    uint16_t dry, uint16_t send, unsigned size)
{
    // Per hold: about 0.4, 1 and 2.5 s to fall 60 dB.
    static const uint16_t decays[] = {0, 64414, 65085, 65355};
    Freeze *f = &freezes[track];
    if (f->on && !retiring.on) retiring = *f;
    const unsigned base = at - GrainHalf;
    // Lift a grain that has already faded toward half the attack's level.
    int32_t attack = 0, grain = 0;
    for (unsigned i = 0; i < at; i += 4) attack += abs32(clipAt(clip, i));
    for (unsigned i = 0; i < Grain; i += 4) grain += abs32(clipAt(clip, base + i));
    attack = attack / (int32_t)(at / 4);
    grain = grain / (Grain / 4);
    int32_t lift = 256;
    if (grain > 0 && attack / 2 > grain) lift = (attack / 2) * 256 / grain;
    if (grain <= 0) return false;
    if (lift > 2048) lift = 2048;
    *f = (Freeze){
        .clip = clip,
        .gain = 0,
        .fadeStep = (int32_t)((lift << 8) / (int32_t)size),
        .decay = decays[hits[track].hold],
        .base = (uint16_t)base,
        .startA = (uint16_t)base,
        .startB = (uint16_t)(base + (randomWord(&freezeDraw) & GrainWander)),
        .phase = GrainHalf,
        .level = level, .panLeft = panLeft, .panRight = panRight, .dry = dry, .send = send,
        .drive = hits[track].drive, .crush = hits[track].crush, .track = (uint8_t)track,
        .on = true,
    };
    return true;
}

/* One frozen sample; the window weights are in [0, GrainHalf]. */
static inline __attribute__((always_inline)) int32_t freezeSample(Freeze *f)
{
    const unsigned a = f->phase, b = (a + GrainHalf) & (Grain - 1);
    const int32_t wa = a < GrainHalf ? (int32_t)a : (int32_t)(Grain - a);
    const int32_t sa = clipAt(f->clip, f->startA + a);
    const int32_t sb = clipAt(f->clip, f->startB + b);
    int32_t sample = (sa * wa + sb * (GrainHalf - wa)) >> 9;
    f->phase = (uint16_t)((a + 1) & (Grain - 1));
    // A head whose window has closed moves to a new grain.
    if (f->phase == 0) f->startA = (uint16_t)(f->base + (randomWord(&freezeDraw) & GrainWander));
    if (f->phase == GrainHalf) f->startB = (uint16_t)(f->base + (randomWord(&freezeDraw) & GrainWander));
    const Hit shape = {.drive = f->drive, .crush = f->crush};
    sample = hitStage(&shape, &f->crushHeld, &f->crushLeft, sample);
    return ((sample >> 4) * (f->gain >> 4)) >> 8;
}

/* Mix the frozen voices into the routed sums; fade the ones being replaced. */
static bool renderFreezes(int32_t *left, int32_t *right, int32_t *send, int16_t (*fresh)[Tracks], bool tapped, unsigned size)
{
    bool any = false;
    for (unsigned voice = 0; voice <= Tracks; ++voice) {
        {
            const unsigned which = voice == Tracks;
            Freeze *f = which ? &retiring : &freezes[voice];
            const unsigned track = f->track;
            if (!f->on) continue;
            if (f->clip != trackClips[track]) f->on = false;   /* the sound was redrawn */
            if (!f->on) continue;
            any = true;
            const int32_t out = which ? -(f->gain / (int32_t)size) : f->fadeStep;
            for (unsigned i = 0; i < size; ++i) {
                f->gain += out;
                if (f->gain < 0) f->gain = 0;
                int32_t sample = freezeSample(f);
                sample = (sample * f->level) >> 8;
                const int32_t dry = (sample * f->dry) >> 8;
                left[i] += (dry * f->panLeft) >> 8;
                right[i] += (dry * f->panRight) >> 8;
                send[i] += (sample * f->send) >> 8;
                if (tapped) fresh[i][track] = (int16_t)clip16(fresh[i][track] + stemSample(sample));
            }
            if (which) {
                f->on = false;
                continue;
            }
            f->fadeStep = 0;
            f->gain -= ((f->gain * (int32_t)(65536u - f->decay)) >> 16) + 1;
            if (f->gain < 64) f->on = false;
        }
    }
    return any;
}

void pocket_drums_render_tracks(int16_t *output, int16_t *tracks, unsigned count)
{
    const bool tapped = tracks != NULL;
    if (tapped && !stemsRunning) memset(stemAhead, 0, sizeof(stemAhead));
    stemsRunning = tapped;
    while (count) {
        const unsigned block = count < OutputBlock ? count : OutputBlock;
        // Centred, unrouted tracks go to mix, which feeds both sides and the
        // spring. Routed tracks add their panned dry parts to extraLeft and
        // extraRight and their spring send to send.
        int32_t mix[OutputBlock] = {0};
        int32_t extraLeft[OutputBlock] = {0};
        int32_t extraRight[OutputBlock] = {0};
        int32_t send[OutputBlock] = {0};
        int16_t fresh[OutputBlock][Tracks];
        if (tapped) memset(fresh, 0, sizeof(fresh));
        bool routedAny = false;
        for (unsigned remaining = active; remaining; remaining &= remaining - 1) {
            const unsigned track = __builtin_ctz(remaining);
            const Clip *clip = trackClips[track];
            const PreviewClip *preview = (previewVoices & (1u << track)) ? &previewClips[track] : NULL;
            TrackSpring *route = &trackSpring[track];
            const bool levelled = trackLevel[track] != 256 || levelTarget[track] != 256;
            const bool panned = panLeft[track] != 256 || panRight[track] != 256 ||
                panLeftTarget[track] != 256 || panRightTarget[track] != 256;
            const bool enveloped = envelopes.voices & (1u << track);
            const Hit *hit = &hits[track];
            const bool hitShaped = hit->drive || hit->crush;
            const bool locked = hit->locks || hit->hold;
            const bool routed = enveloped || levelled || panned || hitShaped || locked || route->dry != 256 ||
                route->send != 256 || route->amount != SpringDefaultAmount;
            const unsigned startPosition = positions[track];
            // A held hit hands over to its frozen voice once past the attack.
            const unsigned age = hitAge[track];
            hitAge[track] = (uint16_t)(age + block > 65535u ? 65535u : age + block);
            bool fading = false;
            int16_t lockLeft = 256, lockRight = 256;
            if (hit->locks & HitPan) hitPan(track, hit, &lockLeft, &lockRight);
            if (hit->hold && !(hitHanded & (1u << track)) && age >= FreezeAt) {
                hitHanded |= (uint8_t)(1u << track);
                const unsigned at = preview || clipEdits[track].type ? age : startPosition;
                const bool sendLocked = hit->locks & HitSend;
                if (at + GrainHalf + GrainWander < clipLength(clip))
                    fading = startFreeze(track, clip, at,
                        (hit->locks & HitLevel) ? (int16_t)((levelTarget[track] * hit->level) >> 8) : levelTarget[track],
                        (hit->locks & HitPan) ? lockLeft : panLeftTarget[track],
                        (hit->locks & HitPan) ? lockRight : panRightTarget[track],
                        sendLocked ? hit->dry : route->dryTarget, sendLocked ? hit->send : route->sendTarget, block);
            }
            int32_t isolated[OutputBlock];
            int32_t *destination = routed || tapped ? isolated : mix;
            unsigned size = block;
            bool finished;
            if (routed || tapped) memset(isolated, 0, block * sizeof(*isolated));
            if (preview) {
#ifdef ARDUINO_ARCH_BR25
                bool (*volatile renderPreview)(unsigned, const PreviewClip *, int32_t *, unsigned) = mixPreview;
                finished = renderPreview(track, preview, destination, size);
#else
                finished = mixPreview(track, preview, destination, size);
#endif
            } else if (clipEdits[track].type) {
#ifdef ARDUINO_ARCH_BR25
                bool (*volatile renderEdited)(unsigned, const Clip *, int32_t *, unsigned) = mixEdited;
                finished = renderEdited(track, clip, destination, size);
#else
                finished = mixEdited(track, clip, destination, size);
#endif
            } else {
                const unsigned length = clipLength(clip);
                const unsigned available = length - positions[track];
                if (size > available) size = available;
#ifdef ARDUINO_ARCH_BR25
                void (*volatile renderClip)(unsigned, const Clip *, int32_t *, unsigned) = mixClip;
                renderClip(track, clip, destination, size);
#else
                mixClip(track, clip, destination, size);
#endif
                finished = positions[track] == length;
            }
            if (enveloped) {
                const unsigned length = preview ? (track == Hat ? PreviewFrames : 2 * PreviewFrames) : clipLength(clip);
#ifdef ARDUINO_ARCH_BR25
                bool (*volatile shapeHit)(unsigned, int32_t *, unsigned, unsigned, unsigned) = shapeBlock;
                if (shapeHit(track, isolated, size, startPosition, length)) finished = true;
#else
                if (shapeBlock(track, isolated, size, startPosition, length)) finished = true;
#endif
            }
            if (fading) finished = true;
            const int32_t fadeQ16 = fading ? 65536 / (int32_t)size : 0;
            if (routed) {
                routedAny = true;
                const bool changing = route->dry != route->dryTarget || route->send != route->sendTarget;
                for (unsigned i = 0; i < size; ++i) {
                    if (changing) {
                        route->dry = springApproach(route->dry, route->dryTarget, 5);
                        route->send = springApproach(route->send, route->sendTarget, 5);
                    }
                    if (!(i & 3)) {
                        // About 8 ms to settle: fast enough to hear on the next hit.
                        trackLevel[track] = (int16_t)springApproach(trackLevel[track], levelTarget[track], 4);
                        panLeft[track] = (int16_t)springApproach(panLeft[track], panLeftTarget[track], 4);
                        panRight[track] = (int16_t)springApproach(panRight[track], panRightTarget[track], 4);
                    }
                    int32_t sample = isolated[i];
                    if (hitShaped) sample = hitStage(hit, &crushHeld[track], &crushLeft[track], sample);
                    if (fading) sample = ((sample >> 4) * (((int32_t)(size - i) * fadeQ16) >> 4)) >> 8;
                    // A locked level and pan act within the track's; a locked send replaces its own.
                    if (hit->locks & HitLevel) sample = (((sample * trackLevel[track]) >> 8) * hit->level) >> 8;
                    else if (levelled) sample = (sample * trackLevel[track]) >> 8;
                    const bool sendLocked = hit->locks & HitSend;
                    const int32_t dry = (sample * (sendLocked ? hit->dry : route->dry)) >> 8;
                    if (hit->locks & HitPan) {
                        extraLeft[i] += (dry * lockLeft) >> 8;
                        extraRight[i] += (dry * lockRight) >> 8;
                    } else {
                        extraLeft[i] += panned ? (dry * panLeft[track]) >> 8 : dry;
                        extraRight[i] += panned ? (dry * panRight[track]) >> 8 : dry;
                    }
                    send[i] += (sample * (sendLocked ? hit->send : route->send)) >> 8;
                    if (tapped) fresh[i][track] = stemSample(sample);
                }
            } else if (tapped) {
                for (unsigned i = 0; i < size; ++i) {
                    mix[i] += isolated[i];
                    fresh[i][track] = stemSample(isolated[i]);
                }
            }
            if (finished) {
                active &= ~(1u << track);
                previewVoices &= ~(1u << track);
                envelopes.voices &= ~(1u << track);
                route->dry = route->dryTarget;
                route->send = route->sendTarget;
                trackLevel[track] = levelTarget[track];
                panLeft[track] = panLeftTarget[track];
                panRight[track] = panRightTarget[track];
            }
        }
        if (renderFreezes(extraLeft, extraRight, send, fresh, tapped, block)) routedAny = true;
        // Mix down with fixed headroom into the spring, then add makeup gain.
        // mix and extraLeft are free once read, so they hold the new samples.
        int32_t peak = 0;
        for (unsigned i = 0; i < block; ++i) {
            int32_t left = mix[i], right = mix[i], feed = mix[i];
            if (routedAny) {
                left += extraLeft[i];
                right += extraRight[i];
                feed += send[i];
            }
            const int32_t wet = springWet(&masterSpring, (feed * 5) >> 3);
            left = (springDry(&masterSpring, (left * 5) >> 3) + wet) * MakeupQ8 >> 8;
            right = (springDry(&masterSpring, (right * 5) >> 3) + wet) * MakeupQ8 >> 8;
            // Round the first milliseconds of loud transients: drums keep
            // their punch, and the limiter seldom has to turn the tail down.
            left = shaped(left, Knee);
            right = shaped(right, Knee);
            left = clamp(left, 98000);
            right = clamp(right, 98000);
            if (abs32(left) > peak) peak = abs32(left);
            if (abs32(right) > peak) peak = abs32(right);
            mix[i] = left;
            extraLeft[i] = right;
        }
        // The gain these new samples need, reached before they are output.
        // They leave in a later block, so this block ramps there.
        const int32_t start = limitGain;
        int32_t gain = start;
        if (peak > LimitCeiling) {
            const int32_t needed = (int32_t)(((uint32_t)LimitCeiling << 14) / (uint32_t)peak);
            if (needed < gain) gain = needed;
            limitHold = LookAhead + block;
            if (gain < limitMinimumGain) limitMinimumGain = gain;
            ++limitReductionBlocks;
        } else if (limitHold > block) {
            limitHold -= block;  /* a held peak is still waiting to go out */
        } else {
            // Recover toward unity over about 60 ms.
            limitHold = 0;
            gain = start + (((16384 - start) * (int32_t)block) >> 10);
        }
        ++limitBlocks;
        const int32_t step = gain == start ? 0 : (gain - start) / (int32_t)block;
        int32_t current = start;
        for (unsigned i = 0; i < block; ++i) {
            current = i + 1 == block ? gain : current + step;
            const int32_t outLeft = aheadLeft[aheadPosition], outRight = aheadRight[aheadPosition];
            aheadLeft[aheadPosition] = mix[i];
            aheadRight[aheadPosition] = extraLeft[i];
            if (tapped) {
                for (unsigned t = 0; t < Tracks; ++t) {
                    tracks[t] = stemAhead[aheadPosition][t];
                    stemAhead[aheadPosition][t] = fresh[i][t];
                }
                tracks += Tracks;
            }
            if (++aheadPosition == LookAhead) aheadPosition = 0;
            output[2 * i] = (int16_t)clip16((outLeft * current) >> 14);
            output[2 * i + 1] = (int16_t)clip16((outRight * current) >> 14);
        }
        limitGain = gain;
        output += 2 * block;
        count -= block;
    }
}
