/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once

#define SPRING_INLINE static inline __attribute__((always_inline))

// This core's compiler emits a hardware divide for signed constant division,
// even by a power of two. Real-time paths use shifts and multiplies instead.

// The tank runs at 12 kHz, or 8 kHz during Bluetooth playback. Dry audio stays at 24 kHz.
enum {
    SpringDefaultAmount = 32, SpringMaxAmount = 127,
    SpringDelayFrames = 512, SpringFactoryPatch = 255,
};

typedef struct {
    int32_t delayA, delayB;
    int32_t feedback, cross, damping, dispersion, drive, dry, returnLevel, routing;
} SpringSettings;

typedef struct {
    int16_t dispersion1[5], dispersion2[11], dispersion3[19], dispersion4[29];
    int16_t returnA[SpringDelayFrames], returnB[SpringDelayFrames];
    uint16_t pos1, pos2, pos3, pos4, position;
    int32_t inputLow, lowA, lowB;
    int32_t firstInput, wet, gain;
    int32_t tapA, tapB, inputSum, olderWet;
    SpringSettings settings, target;
    uint8_t amount, patch, controlPhase, wetPhase;
    bool secondHalf, settingsChanging, bluetooth;
} Spring;

SPRING_INLINE void springSetTaps(Spring *spring)
{
    spring->tapA = spring->bluetooth ? spring->settings.delayA * 2 / 3 : spring->settings.delayA;
    spring->tapB = spring->bluetooth ? spring->settings.delayB * 2 / 3 : spring->settings.delayB;
}

static inline void springReset(Spring *spring)
{
    memset(spring, 0, sizeof(*spring));
    spring->amount = SpringDefaultAmount;
    spring->patch = SpringFactoryPatch;
    spring->settings = (SpringSettings){307 * 256, 431 * 256, 142, 61, 128, 0, 256, 256, 256, 0};
    spring->target = spring->settings;
    springSetTaps(spring);
}

static inline void springSetBluetooth(Spring *spring, bool enabled)
{
    if (spring->bluetooth == enabled) return;
    spring->bluetooth = enabled;
    spring->pos1 = spring->pos2 = spring->pos3 = spring->pos4 = 0;
    spring->olderWet = spring->wet;
    spring->inputSum = 0;
    spring->secondHalf = false;
    spring->wetPhase = 0;
    springSetTaps(spring);
}

SPRING_INLINE int32_t springApproach(int32_t now, int32_t target, unsigned shift)
{
    const int32_t diff = target - now;
    if (!diff) return now;
    const int32_t step = (abs32(diff) + ((1 << shift) - 1)) >> shift;
    return now + (diff < 0 ? -step : step);
}

SPRING_INLINE void springUpdateSettings(Spring *spring)
{
    SpringSettings *now = &spring->settings;
    const SpringSettings *target = &spring->target;
    now->delayA = springApproach(now->delayA, target->delayA, 5);
    now->delayB = springApproach(now->delayB, target->delayB, 5);
    now->feedback = springApproach(now->feedback, target->feedback, 4);
    now->cross = springApproach(now->cross, target->cross, 4);
    now->damping = springApproach(now->damping, target->damping, 4);
    now->dispersion = springApproach(now->dispersion, target->dispersion, 4);
    now->drive = springApproach(now->drive, target->drive, 4);
    now->dry = springApproach(now->dry, target->dry, 4);
    now->returnLevel = springApproach(now->returnLevel, target->returnLevel, 4);
    now->routing = springApproach(now->routing, target->routing, 4);
    springSetTaps(spring);
    spring->settingsChanging = now->delayA != target->delayA || now->delayB != target->delayB ||
        now->feedback != target->feedback || now->cross != target->cross || now->damping != target->damping ||
        now->dispersion != target->dispersion || now->drive != target->drive || now->dry != target->dry ||
        now->returnLevel != target->returnLevel || now->routing != target->routing;
}

SPRING_INLINE int32_t springAllpass(int16_t *line, uint16_t *position, unsigned length,
                                    int32_t input, int32_t coefficient)
{
    const unsigned i = *position;
    const int32_t delayed = line[i];
    const int32_t state = clip16(input + ((delayed * coefficient) >> 8));
    line[i] = (int16_t)state;
    *position = i + 1 == length ? 0 : i + 1;
    return delayed - ((state * coefficient) >> 8);
}

SPRING_INLINE int32_t springTap(const int16_t *line, unsigned position, unsigned delayQ8)
{
    const unsigned i = (position - (delayQ8 >> 8)) & (SpringDelayFrames - 1);
    const int32_t a = line[i];
    const unsigned fraction = delayQ8 & 255;
    if (!fraction) return a;
    const int32_t b = line[(i - 1) & (SpringDelayFrames - 1)];
    return a + (((b - a) * (int32_t)fraction) >> 8);
}

#ifdef ARDUINO_ARCH_BR25
__attribute__((section(".volatile_ram_code"), noinline))
#endif
static int32_t springTank(Spring *spring, int32_t input)
{
    if (spring->settingsChanging && (spring->controlPhase++ & 7) == 0) springUpdateSettings(spring);
    const SpringSettings *settings = &spring->settings;
    const unsigned position = spring->position;
    const int32_t left = springTap(spring->returnA, position, spring->tapA);
    const int32_t right = springTap(spring->returnB, position, spring->tapB);
    spring->inputLow += (input * 256 - spring->inputLow) >> 3;
    spring->lowA += ((left - spring->lowA) * settings->damping) >> 8;
    spring->lowB += ((right - spring->lowB) * settings->damping) >> 8;
    int32_t pickup = (input - (spring->inputLow >> 8)) >> 1;
    if (settings->drive != 256) {
        pickup = clip16((pickup * settings->drive) >> 8);
        const int32_t magnitude = abs32(pickup);
        if (settings->drive > 256 && magnitude > 10500) {
            const int32_t limited = 10500 + ((magnitude - 10500) >> 2);
            pickup = pickup < 0 ? -limited : limited;
        }
    }

    // Tilt the diffusion across each traversal. The second tank path moves
    // from the factory reflection to a separately cross-coupled return.
    const int32_t feedback = (spring->lowA * settings->feedback + spring->lowB * settings->cross) >> 8;
    const int32_t dispersion = settings->dispersion;
    const bool shortTaps = spring->bluetooth;
    int32_t dispersed = springAllpass(spring->dispersion1, &spring->pos1, shortTaps ? 3 : 5, pickup + feedback, -178 + dispersion);
    dispersed = springAllpass(spring->dispersion2, &spring->pos2, shortTaps ? 7 : 11, dispersed, -161 + (dispersion >> 1));
    dispersed = springAllpass(spring->dispersion3, &spring->pos3, shortTaps ? 13 : 19, dispersed, -148 + dispersion);
    const int32_t late = springAllpass(spring->dispersion4, &spring->pos4, shortTaps ? 19 : 29, dispersed, -137 + (dispersion >> 1));
    int32_t nextB;
    if (settings->routing == 256) {
        nextB = (pickup >> 1) + ((spring->lowB * settings->feedback - spring->lowA * settings->cross) >> 8);
    } else {
        const int32_t factoryB = ((3 * dispersed) >> 2) + ((spring->lowB * 126 - spring->lowA * 37) >> 8);
        nextB = factoryB;
        if (settings->routing) {
            const int32_t crossB = (pickup >> 1) + ((spring->lowB * settings->feedback - spring->lowA * settings->cross) >> 8);
            nextB += ((crossB - factoryB) * settings->routing) >> 8;
        }
    }
    spring->returnA[position] = (int16_t)clip16(late);
    spring->returnB[position] = (int16_t)clip16(nextB);
    spring->position = (position + 1) & (SpringDelayFrames - 1);
    return 2 * left + right;
}

SPRING_INLINE void springAdvance(Spring *spring, int32_t input)
{
#ifdef ARDUINO_ARCH_BR25
    int32_t (*volatile renderTank)(Spring *, int32_t) = springTank;
    spring->wet = renderTank(spring, input);
#else
    spring->wet = springTank(spring, input);
#endif
    spring->gain += ((int32_t)spring->amount * 256 - spring->gain) >> 6;
}

/* The spring's return for one output frame; the dry path is the caller's. */
static inline int32_t springWet(Spring *spring, int32_t send)
{
    int32_t wet;
    if (spring->bluetooth) {
        // x * 5461 >> 14 is x / 3 without the hardware divide.
        wet = spring->wet + (((spring->olderWet - spring->wet) * (2 - (int32_t)spring->wetPhase) * 5461) >> 14);
        spring->inputSum += clip16(send);
        if (++spring->wetPhase == 3) {
            spring->olderWet = spring->wet;
            springAdvance(spring, (spring->inputSum * 5461) >> 14);
            spring->inputSum = 0;
            spring->wetPhase = 0;
        }
    } else if (spring->secondHalf) {
        const int32_t previous = spring->wet;
        const int32_t input = (spring->firstInput + clip16(send)) >> 1;
        springAdvance(spring, input);
        wet = (previous + spring->wet) >> 1;
        spring->secondHalf = false;
    } else {
        spring->firstInput = clip16(send);
        wet = spring->wet;
        spring->secondHalf = true;
    }
    const int32_t returnSignal = (wet * (spring->gain >> 5)) >> 10;
    int32_t returnLevel = spring->settings.returnLevel == 256 ? returnSignal :
        (returnSignal * spring->settings.returnLevel) >> 8;
    const int32_t magnitude = abs32(returnLevel);
    if (magnitude > 32000) {
        const int32_t limited = 32000 + ((magnitude - 32000) >> 3);
        returnLevel = returnLevel < 0 ? -limited : limited;
    }
    return returnLevel;
}

static inline int32_t springDry(const Spring *spring, int32_t dry)
{
    return spring->settings.dry == 256 ? dry : (dry * spring->settings.dry) >> 8;
}

static inline int32_t springMix(Spring *spring, int32_t dry, int32_t send)
{
    return springDry(spring, dry) + springWet(spring, send);
}

#undef SPRING_INLINE
