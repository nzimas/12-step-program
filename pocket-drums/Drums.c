/* SPDX-License-Identifier: GPL-3.0-only
 * The three-operator DRUM renderer is adapted from Bigorna by Nuno Zimas.
 */
#include "Drums.h"

#include <stdbool.h>
#include <string.h>

#include "DrumTables.generated.h"
#define FAST_RAM 0
#include "vendor/dsp.h"
#ifdef ARDUINO_ARCH_BR25
#undef FAST
#define FAST __attribute__((section(".volatile_ram_code"), noinline))
#endif

enum {
    FD_TUNE, FD_STIM, FD_SDEP, FD_ALGO, FD_OPC, FD_OPAB, FD_FDBK, FD_FOLD,
    FD_RATA, FD_DECA, FD_ENDA, FD_MODA, FD_RATB, FD_DECB, FD_ENDB, FD_MODB,
    FD_HOLD, FD_DEC, FD_PHC, FD_LEV, FD_ABN, FD_P3F, FD_NRST, FD_NRM,
    FD_NHLD, FD_NDEC, FD_TRAN, FD_TLEV, FD_NBAS, FD_NWID, FD_GRAN, FD_NLEV
};
typedef struct { int16_t syn[32]; } sound_t;
typedef struct { int32_t hp, lp; } bwc_t;
typedef struct { const int16_t *a, *b; int32_t x; } morph_t;

static int16_t drum_waves[sizeof(SC_DATA) / sizeof(*SC_DATA)];
static int16_t sine[sizeof(SINE) / sizeof(*SINE)];

static int32_t band_pitch(int32_t value)
{
    return hz_of_oct(152170 + clampi(value, 0, 127) * 6691);
}

static void bw_cook(bwc_t *band, int32_t base, int32_t width)
{
    const int32_t top = clampi(base, 0, 127) + clampi(width, 0, 127);
    band->hp = base > 0 ? lp1_coef(band_pitch(base)) : 0;
    band->lp = top < 127 ? lp1_coef(band_pitch(top)) : 0;
}

AINL int32_t bw_run(int32_t *sh, int32_t *sl, const bwc_t *band, int32_t x)
{
    if (band->hp) x -= lp8(sh, x, band->hp);
    if (band->lp) x = lp8(sl, x, band->lp);
    return x;
}

AINL void morph_sc(morph_t *wave, unsigned first, unsigned wave_count, int32_t x)
{
    const uint32_t phase = clampi(x, 0, Q15) * (wave_count - 1);
    const unsigned wave_index = phase >> 15;
    const unsigned following = wave_index + (wave_index + 1 < wave_count);
    wave->a = &drum_waves[(first + wave_index) * (SC_LEN + 1)];
    wave->b = &drum_waves[(first + following) * (SC_LEN + 1)];
    wave->x = phase & (Q15 - 1);
}

AINL int32_t wave_sample(const int16_t *wave, uint32_t phase)
{
    const unsigned i = phase >> 24;
    const int32_t frac = (phase >> 9) & 0x7fff;
    return wave[i] + (((wave[i + 1] - wave[i]) * frac) >> 15);
}

AINL int32_t morph_rd(const morph_t *wave, uint32_t phase)
{
    const int32_t sample = wave_sample(wave->a, phase);
    if (!wave->x) return sample;
    return sample + (((wave_sample(wave->b, phase) - sample) * wave->x) >> 15);
}

AINL int32_t sinr(uint32_t phase)
{
    const int16_t *samples = &sine[phase >> 22];
    return samples[0] + (((samples[1] - samples[0]) * (int32_t)((phase >> 7) & 0x7fff)) >> 15);
}

#include "vendor/fmd.c"

enum { TRACKS = 6 };
static fdck_t patches[TRACKS];

#if SMCPAD_DRUM_BT
#include "DrumCache.h"
_Static_assert((int)TRACKS == (int)cacheTracks, "one clip per track");
#else
typedef struct {
    fdv_t state;
    fdck_t patch;
    uint32_t age;
    bool active;
} Voice;

static Voice voices[TRACKS];
static uint32_t hit_count;
static int16_t mixed[CTL];
static unsigned read_sample = CTL;
#endif

static unsigned between(rnd_t *rng, unsigned lo, unsigned hi)
{
    return lo + rnd_next(rng) % (hi - lo + 1);
}

void pocket_drums_randomize(unsigned track, uint32_t seed)
{
    if (track >= TRACKS) return;
    rnd_t rng;
    rnd_seed(&rng, seed);
    sound_t sound = {0};
    int16_t *p = sound.syn;
    p[FD_RATA] = between(&rng, 2, 35);
    p[FD_RATB] = between(&rng, 4, 50);
    p[FD_PHC] = 0;
    p[FD_NWID] = 127;
    p[FD_DECA] = between(&rng, 8, 48);
    p[FD_DECB] = between(&rng, 12, 45);
    p[FD_DEC] = between(&rng, 22, 56);
    p[FD_NDEC] = between(&rng, 16, 45);
    p[FD_TLEV] = between(&rng, 35, 83);
    p[FD_LEV] = between(&rng, 70, 113);
    p[FD_OPC] = between(&rng, 0, 90);
    p[FD_OPAB] = between(&rng, 0, 115);
    p[FD_FDBK] = between(&rng, 14, 78);
    p[FD_FOLD] = between(&rng, 0, 70);
    p[FD_MODA] = between(&rng, 30, 106);
    p[FD_MODB] = between(&rng, 15, 106);
    p[FD_ALGO] = between(&rng, 0, 6);
    p[FD_STIM] = between(&rng, 6, 43);
    p[FD_GRAN] = between(&rng, 7, 100);
    p[FD_TRAN] = between(&rng, 0, 127);
    if (track == 0) { // Pitched impact with a generally stable fundamental.
        p[FD_TUNE] = between(&rng, 32, 46);
        p[FD_OPC] = between(&rng, 0, 20);
        p[FD_SDEP] = between(&rng, 62, 114);
        p[FD_LEV] = 120;
        p[FD_MODB] = between(&rng, 4, 32);
        p[FD_NLEV] = between(&rng, 1, 21);
    } else if (track == 1) {
        p[FD_TUNE] = between(&rng, 55, 74);
        p[FD_SDEP] = between(&rng, 10, 48);
        p[FD_NLEV] = between(&rng, 63, 107);
        p[FD_NBAS] = between(&rng, 13, 61);
    } else if (track == 2) {
        p[FD_TUNE] = between(&rng, 78, 105);
        p[FD_DEC] = between(&rng, 12, 35);
        p[FD_NBAS] = between(&rng, 69, 108);
        p[FD_NLEV] = between(&rng, 59, 101);
        p[FD_ABN] = between(&rng, 15, 70);
    } else { // Feedback, crackle and choke-like attacks inspired by Circuits recipe families.
        p[FD_TUNE] = between(&rng, 47, 105);
        p[FD_SDEP] = between(&rng, 38, 119);
        p[FD_FDBK] = between(&rng, 49, 119);
        p[FD_FOLD] = between(&rng, 30, 111);
        p[FD_NLEV] = between(&rng, 25, 83);
        p[FD_NBAS] = between(&rng, 22, 81);
        p[FD_NRM] = between(&rng, 0, 1);
        p[FD_ABN] = between(&rng, 0, 103);
    }
    fd_cook(&patches[track], &sound);
#if SMCPAD_DRUM_BT
    cacheSeeds[track] = seed ^ 0x2def8d53u;
    cachePending |= 1u << track;
#endif
}

void pocket_drums_init(void)
{
    memcpy(drum_waves, SC_DATA, sizeof(drum_waves));
    memcpy(sine, SINE, sizeof(sine));
#if SMCPAD_DRUM_BT
    resetCache();
#endif
    for (unsigned i = 0; i < TRACKS; ++i) pocket_drums_randomize(i, 0x749c30c3u + i * 0x13d7u);
#if SMCPAD_DRUM_BT
    for (unsigned i = 0; i < TRACKS; ++i) cacheSeeds[i] = 0x2def8d53u * (i + 1);
#else
    for (unsigned i = 0; i < TRACKS; ++i) voices[i].active = false;
    hit_count = 0;
    read_sample = CTL;
#endif
}

void pocket_drums_audition(unsigned track)
{
    if (track >= TRACKS) return;
#if SMCPAD_DRUM_BT
    if ((cachePending & (1u << track)) || cacheTrack == track) {
        cacheAuditions |= 1u << track;
        return;
    }
#endif
    pocket_drums_trigger(1u << track);
}

#if SMCPAD_DRUM_BT
int pocket_drums_prepare(void)
{
    if (cacheTrack == TRACKS) {
        if (!cachePending) return 0;
        const unsigned track = __builtin_ctz((unsigned)cachePending);
        startReplacement(track, &patches[track]);
    }
    int32_t audio[CTL];
    FAR(fd_render)(&cacheSource, &cachePatch, audio);
    encodeCacheBlock(audio);
    if (replacement->length == cacheSamples || (cacheSource.be < 512 && cacheSource.ne < 512)) {
        const uint8_t mask = 1u << cacheTrack;
        if (!(cachePending & mask)) {
            DrumClip *old = trackClips[cacheTrack];
            trackClips[cacheTrack] = replacement;
            replacement = old;
            playingTracks &= ~mask;
            if (cacheAuditions & mask) triggerCached(mask);
            cacheAuditions &= ~mask;
        }
        cacheTrack = TRACKS;
    }
    return 1;
}

void pocket_drums_trigger(uint8_t tracks)
{
    triggerCached(tracks);
}

void pocket_drums_render(int16_t *output, unsigned count)
{
    while (count) {
        const unsigned block = count < CTL ? count : CTL;
        int32_t sum[CTL] = {0};
        for (unsigned track = 0; track < TRACKS; ++track) {
            if (!(playingTracks & (1u << track))) continue;
            DrumPlayback voice = playback[track];
            const DrumClip *clip = trackClips[track];
            const unsigned remaining = clip->length - voice.position;
            const unsigned size = block < remaining ? block : remaining;
            for (unsigned i = 0; i < size; ++i) sum[i] += nextCachedSample(clip, &voice);
            playback[track] = voice;
            if (voice.position == clip->length) playingTracks &= ~(1u << track);
        }
        for (unsigned i = 0; i < block; ++i) output[i] = (int16_t)clampi(sum[i], -32768, 32767);
        count -= block;
        output += block;
    }
}
#else
void pocket_drums_trigger(uint8_t tracks)
{
    for (unsigned track = 0; track < TRACKS; ++track) {
        if (!(tracks & (1u << track))) continue;
        Voice *voice = &voices[track];
        voice->active = true;
        voice->age = 0;
        voice->patch = patches[track];
        hit_count++;
        fd_on(&voice->state, &voice->patch, 1, 0x2def8d53u * hit_count);
    }
}

static void render_block(void)
{
    int32_t sum[CTL] = {0};
    for (unsigned slot = 0; slot < TRACKS; ++slot) {
        Voice *voice = &voices[slot];
        if (!voice->active) continue;
        int32_t audio[CTL];
        FAR(fd_render)(&voice->state, &voice->patch, audio);
        for (unsigned i = 0; i < CTL; ++i) sum[i] += audio[i];
        voice->age++;
        if ((voice->state.be < 512 && voice->state.ne < 512) || voice->age >= FS / CTL * 3)
            voice->active = false;
    }
    for (unsigned i = 0; i < CTL; ++i) mixed[i] = (int16_t)clampi(sum[i] / 4, -32768, 32767);
    read_sample = 0;
}

void pocket_drums_render(int16_t *output, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        if (read_sample == CTL) render_block();
        output[i] = mixed[read_sample++];
    }
}
#endif
