#pragma once

// Keep the attack at 24 kHz. The quieter second half uses half-rate samples and
// linear interpolation, which leaves enough RAM for six clips and one replacement.
enum {
    cacheAttack = FS * 256 / 1000,
    cacheSamples = cacheAttack * 2,
    cacheBytes = (cacheAttack + (cacheSamples - cacheAttack) / 2) / 2,
    cacheTracks = 6,
};
_Static_assert(cacheAttack % CTL == 0, "cache attack must end on a render block");
_Static_assert(CTL % 4 == 0, "cache blocks must contain complete bytes");

typedef struct {
    uint8_t bytes[cacheBytes];
    uint8_t scale[cacheSamples / CTL];
    uint16_t length;
} DrumClip;

typedef struct {
    unsigned position;
    unsigned nibble;
    int32_t sample;
} DrumPlayback;

static DrumClip clips[cacheTracks + 1];
static DrumClip *trackClips[cacheTracks], *replacement;
static DrumPlayback playback[cacheTracks];
static uint16_t scaleValues[160];
static uint8_t cachePending, cacheAuditions, playingTracks;
static unsigned cacheTrack, cacheNibble;
static uint32_t cacheSeeds[cacheTracks];
static fdv_t cacheSource;
static fdck_t cachePatch;

static void resetCache(void)
{
    // Five significant bits for each block's scale, from 1 through 31.
    for (unsigned i = 0; i < 16; ++i) scaleValues[i] = i;
    for (unsigned i = 16; i < sizeof(scaleValues) / sizeof(*scaleValues); ++i)
        scaleValues[i] = (16 + (i & 15)) << ((i >> 4) - 1);
    replacement = &clips[cacheTracks];
    for (unsigned track = 0; track < cacheTracks; ++track) {
        trackClips[track] = &clips[track];
        trackClips[track]->length = 0;
    }
    cacheTrack = cacheTracks;
    cacheAuditions = cachePending = playingTracks = 0;
}

static void startReplacement(unsigned track, const fdck_t *patch)
{
    cacheTrack = track;
    cachePatch = *patch;
    fd_on(&cacheSource, &cachePatch, 1, cacheSeeds[track]);
    cachePending &= ~(1u << track);
    replacement->length = 0;
    cacheNibble = 0;
}

static void encodeCacheBlock(const int32_t *audio)
{
    const unsigned position = replacement->length;
    const unsigned stride = position < cacheAttack ? 1 : 2;
    int32_t samples[CTL];
    int32_t peak = 0;
    for (unsigned i = 0; i < CTL; i += stride) {
        int32_t sample = stride == 1 ? audio[i] / 4 : (audio[i] + audio[i + 1]) / 8;
        // The last 16 ms fades to zero if the original voice is still sounding.
        if (position + i >= cacheSamples - 384u) {
            sample = (sample * (int32_t)(cacheSamples - position - i)) / 384;
        }
        samples[i] = clampi(sample, -32768, 32767);
        peak = maxi(peak, absi(samples[i]));
    }

    // Block-scaled PCM avoids smoothing noisy attacks through a predictor.
    unsigned mantissa = maxi(1, (peak + 6) / 7);
    unsigned shift = 0;
    while (mantissa > 31) {
        mantissa = (mantissa + 1) >> 1;
        ++shift;
    }
    const unsigned scale = mantissa + 16 * shift;
    replacement->scale[position / CTL] = scale;
    const int32_t quantum = scaleValues[scale];

    for (unsigned i = 0; i < CTL; i += stride) {
        const int32_t sample = samples[i];
        const int32_t rounded = (absi(sample) + quantum / 2) / quantum;
        const unsigned code = (sample < 0 ? -rounded : rounded) & 15u;
        if (cacheNibble & 1) replacement->bytes[cacheNibble / 2] |= code << 4;
        else replacement->bytes[cacheNibble / 2] = code;
        ++cacheNibble;
    }
    replacement->length += CTL;
}

AINL int32_t nextCachedSample(const DrumClip *clip, DrumPlayback *voice)
{
    const unsigned position = voice->position++;
    if (position < cacheAttack || !(position & 1)) {
        const unsigned nibble = voice->nibble++;
        const unsigned code = (clip->bytes[nibble / 2] >> ((nibble & 1) * 4)) & 15;
        const int32_t previous = voice->sample;
        const int32_t signedCode = (int32_t)(code ^ 8) - 8;
        voice->sample = signedCode * scaleValues[clip->scale[position / CTL]];
        return position < cacheAttack ? voice->sample : (previous + voice->sample) >> 1;
    }
    return voice->sample;
}

static void triggerCached(uint8_t tracks)
{
    for (unsigned track = 0; track < cacheTracks; ++track) {
        if (!(tracks & (1u << track)) || !trackClips[track]->length) continue;
        playback[track] = (DrumPlayback){0};
        playingTracks |= 1u << track;
    }
}
