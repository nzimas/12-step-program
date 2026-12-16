// SPDX-License-Identifier: GPL-3.0-only
// Checks of the SID engine's internals on a computer: aliasing of the
// band-limited saw and pulse, sync and ring, the filter's response for both
// chip curves, the envelope's timing against the SID's rate table, and the
// motif generator's colour.
// Build from the project root:
//   cc -std=gnu11 -O2 -DPOCKET_SID=1 -DPOCKET_DRUM_LEGACY=0 -Ipocket-drums tools/sid-check.c -lm -o sid-check
#include "../pocket-drums/Sid.c"
#define SID_HAS_STOP 1

#include <math.h>
#include <stdio.h>

static double goertzel(const int32_t *x, unsigned n, double hz)
{
    const double w = 2 * M_PI * hz / SidRate, c = 2 * cos(w);
    double s1 = 0, s2 = 0, norm = 0;
    for (unsigned i = 0; i < n; ++i) {
        const double win = 0.5 - 0.5 * cos(2 * M_PI * i / (n - 1));
        norm += win;
        const double s0 = x[i] * win + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / norm * 2;
}

enum { N = 24000 };
static int32_t buf[N];

/* A steady voice: waveform w at MIDI pitch (1/64 semitones), full level, no filter. */
static void steady(unsigned w, int32_t pitch, int modSemis, unsigned filter, unsigned cut, unsigned res)
{
    Voice *v = &voices[0];
    memset(v, 0, sizeof(*v));
    v->on = 1;
    v->wave = (uint8_t)w;
    v->inc = incFor(pitch);
    v->recip = recipFor(v->inc);
    v->minc = incFor(pitch + modSemis * 64);
    v->mrecip = recipFor(v->minc);
    v->pwPhase = 2048;
    v->lfsr = 0x7FFFF8;
    v->envFrom = v->envTo = 255 << 16;
    v->mode = (uint8_t)(filter & 7);
    v->patch.filter = (uint8_t)filter;
    v->patch.res = (uint8_t)res;
    v->cutRun = (int32_t)cut << 8;
    filterCoefficients(v);
    for (unsigned i = 0; i < N; i += OutputBlock) renderVoice(v, buf + i, OutputBlock);
}

/* Worst alias below 10 kHz, in dB under the fundamental: energy at
 * frequencies that are not harmonics of f0. */
static double worstAlias(double f0)
{
    const double fund = goertzel(buf, N, f0);
    double worst = 0;
    for (double hz = 50; hz < 10000; hz += 25) {
        const double h = hz / f0, near = fabs(h - round(h)) * f0;
        if (near < 60) continue;
        const double a = goertzel(buf, N, hz);
        if (a > worst) worst = a;
    }
    return 20 * log10(worst / fund + 1e-12);
}

static double midiHz(double m) { return 440 * pow(2, (m - 69) / 12); }

/* Loudness of a family: the loudest 20 ms window's RMS of a voice at unit
 * level, gain included, mean power over draws, dB. */
static double familyLoudness(unsigned track, unsigned family)
{
    double sum = 0;
    unsigned n = 0;
    for (unsigned draw = 0; draw < 16; ++draw) {
        Patch p;
        drawPatch(&p, track, trackFamilies[track][family], 0x1234u + draw * 7717u);
        stepFor[track] = (uint8_t)(draw % 12);
        stepTicks[track] = 96;   /* a long note */
        Voice *v = &voices[track];
        memset(v, 0, sizeof(*v));
        v->lfsr = 0x7FFFF8;
        startVoice(track, &p);
        double e = 0, w = 0, best = 0;
        const unsigned blocks = 300;
        for (unsigned b = 0; b < blocks; ++b) {
            if (b % 20 == 0) { if (w > best) best = w; w = 0; }
            for (unsigned t = 0; t < Tracks; ++t)
                if (t != track) voices[t].on = 0, voices[t].envTo = 0;
            controlBlock();
            int32_t out[OutputBlock];
            renderVoice(v, out, OutputBlock);
            for (unsigned i = 0; i < OutputBlock; ++i) {
                const double x = (double)out[i] * p.gain / 64;
                e += x * x;
                w += x * x;
            }
        }
        (void)e;
        sum += best / (20 * OutputBlock);
        ++n;
    }
    return 10 * log10(sum / n / (32768.0 * 32768.0) + 1e-12);
}


/* Stop: play random patterns with random step locks, stop at a random
 * moment, and time how long each track keeps sounding afterwards. */
static uint32_t stopDraw = 0x5709u;
static unsigned stopRand(unsigned n) { return rnd(&stopDraw) % n; }

static void stopTest(unsigned trials, bool withStop)
{
    unsigned hung = 0, worstMs = 0, over2s = 0;
    unsigned tailHist[6] = {0};
    for (unsigned t = 0; t < trials; ++t) {
        pocket_drums_init();
        pocket_drums_draw_scale(rnd(&stopDraw), false);
        for (unsigned k = 0; k < Tracks; ++k) pocket_drums_randomize(k, rnd(&stopDraw));
        for (unsigned k = Melodic; k < Tracks; ++k) { uint16_t d = 24; pocket_drums_new_motif(k, rnd(&stopDraw), (int)stopRand(5), &d); }
        pocket_drums_set_tempo(800 + stopRand(1000));
        const bool shuffled = stopRand(4) == 0;
        pocket_drums_set_envelope_shuffle(shuffled, rnd(&stopDraw));
        const unsigned stepMs = sixteenthTenthsMs / 10u;
        const unsigned playMs = 1000 + stopRand(8000);
        int16_t out[2 * OutputBlock], stems[OutputBlock * Tracks];
        unsigned step = 0;
        for (unsigned ms = 0; ms < playMs; ++ms) {
            if (ms % stepMs == 0) {
                uint8_t mask = 0;
                for (unsigned k = 0; k < Tracks; ++k) {
                    if (stopRand(100) >= 45) continue;
                    if (stopRand(3) == 0) {
                        static const uint8_t amounts[] = {0, 0, 0, 1, 1, 2, 2, 3, 3};
                        static const uint8_t holds[] = {0, 0, 0, 0, 0, 0, 1, 2, 3};
                        pocket_drums_set_hit(k, 0, 256, 0, 0, amounts[stopRand(9)], amounts[stopRand(9)], holds[stopRand(9)]);
                    }
                    if (k >= Melodic) pocket_drums_set_step(k, step % 12, 24);
                    mask |= (uint8_t)(1u << k);
                }
                pocket_drums_trigger(mask);
                ++step;
            }
            pocket_drums_render_tracks(out, stems, OutputBlock);
        }
#ifdef SID_HAS_STOP
        if (withStop) pocket_drums_release_notes();
#else
        (void)withStop;
#endif
        unsigned last[Tracks] = {0};
        for (unsigned ms = 0; ms < 30000; ++ms) {
            pocket_drums_render_tracks(out, stems, OutputBlock);
            for (unsigned i = 0; i < OutputBlock; ++i)
                for (unsigned k = 0; k < Tracks; ++k)
                    if (stems[i * Tracks + k] > 40 || stems[i * Tracks + k] < -40) last[k] = ms;
        }
        unsigned tail = 0;
        bool stuck = false;
        for (unsigned k = 0; k < Tracks; ++k) {
            if (last[k] > tail) tail = last[k];
            if (voices[k].on || last[k] >= 29999) stuck = true;
        }
        if (stuck) ++hung;
        if (tail > worstMs) worstMs = tail;
        if (tail > 2000) ++over2s;
        tailHist[tail < 250 ? 0 : tail < 500 ? 1 : tail < 1000 ? 2 : tail < 2000 ? 3 : tail < 5000 ? 4 : 5]++;
        if (stuck && hung <= 5) {
            printf("  trial %u: still sounding 30 s after stop:", t);
            for (unsigned k = 0; k < Tracks; ++k)
                if (voices[k].on) printf(" track %u (state %u, gate %u, hold %u, env %d)", k + 1, voices[k].envState,
                    voices[k].gateOn, voices[k].hold, voices[k].env >> 16);
            printf("%s\n", shuffled ? " [envelope shuffle]" : "");
        }
    }
    printf("  %u trials: %u still sounding after 30 s, %u ring past 2 s, worst tail %u ms\n", trials, hung, over2s, worstMs);
    printf("  tails: <0.25 s %u, <0.5 s %u, <1 s %u, <2 s %u, <5 s %u, longer %u\n",
        tailHist[0], tailHist[1], tailHist[2], tailHist[3], tailHist[4], tailHist[5]);
}


/* Drive and crush tiers: each track's loudest 20 ms through the real mix,
 * power mean over 16 draws, dB relative to the same hits clean. */
static double hitLoudness(unsigned track, unsigned drive, unsigned crush)
{
    double sum = 0;
    for (unsigned draw = 0; draw < 16; ++draw) {
        pocket_drums_init();
        loadScale(0);
        pocket_drums_randomize(track, 0x777u + draw * 4111u);
        pocket_drums_set_hit(track, 0, 256, 0, 0, drive, crush, 0);
        if (track >= Melodic) pocket_drums_set_step(track, draw % 12, 48);
        pocket_drums_trigger((uint8_t)(1u << track));
        int16_t out[2 * OutputBlock], stems[OutputBlock * Tracks];
        double w = 0, best = 0;
        for (unsigned b = 0; b < 400; ++b) {
            if (b % 20 == 0) { if (w > best) best = w; w = 0; }
            pocket_drums_render_tracks(out, stems, OutputBlock);
            for (unsigned i = 0; i < OutputBlock; ++i) { const double x = stems[i * Tracks + track]; w += x * x; }
        }
        if (w > best) best = w;
        sum += best;
    }
    return 10 * log10(sum + 1e-9);
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "drive")) {
        static const char *names[] = {"kick", "snare", "hat", "perc", "bass", "lead"};
        printf("dB re clean    drive 1  drive 2  drive 3   crush 1  crush 2  crush 3\n");
        for (unsigned t = 0; t < Tracks; ++t) {
            const double clean = hitLoudness(t, 0, 0);
            printf("  %-6s     ", names[t]);
            for (unsigned d = 1; d <= 3; ++d) printf(" %7.1f", hitLoudness(t, d, 0) - clean);
            printf("  ");
            for (unsigned c = 1; c <= 3; ++c) printf(" %7.1f", hitLoudness(t, 0, c) - clean);
            printf("\n");
        }
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "stop")) {
        printf("Stop with no engine call (build 1's transport)\n");
        stopTest(400, false);
#ifdef SID_HAS_STOP
        printf("Stop with pocket_drums_release_notes()\n");
        stopDraw = 0x5709u;
        stopTest(400, true);
#endif
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "loud")) {
        loadScale(0);
        static const char *names[] = {"kick", "snare", "hat", "perc", "bass", "lead"};
        for (unsigned t = 0; t < Tracks; ++t)
            for (unsigned f = 0; f < familyCounts[t]; ++f)
                printf("%s %u (family %u): %6.1f dB\n", names[t], f, trackFamilies[t][f], familyLoudness(t, f));
        return 0;
    }
    printf("Aliasing (worst non-harmonic line below 10 kHz, dB re fundamental)\n");
    const double notes[] = {57, 69, 81, 88};
    const struct { const char *name; unsigned w; int mod; } waves[] = {
        {"saw", WSaw, 0}, {"pulse", WPulse, 0}, {"triangle", WTri, 0}, {"saw+tri", WSaw | WTri, 0},
        {"sync saw", WSaw | WSync, -7}, {"ring tri", WTri | WRing, -12}};
    for (unsigned k = 0; k < sizeof(waves) / sizeof(waves[0]); ++k) {
        printf("  %-9s", waves[k].name);
        for (unsigned n = 0; n < 4; ++n) {
            steady(waves[k].w, (int32_t)(notes[n] * 64), waves[k].mod, 0, 0, 0);
            /* Sync repeats at the modulator's rate; ring an octave down, at the modulator's. */
            const double f0 = midiHz(notes[n] + (waves[k].mod < 0 ? waves[k].mod : 0));
            printf("  %5.0f Hz %6.1f", f0, worstAlias(f0));
        }
        printf("\n");
    }
    /* A naive saw for comparison: no polyBLEP. */
    {
        const double f0 = midiHz(81);
        uint32_t ph = 0, inc = incFor(81 * 64);
        for (unsigned i = 0; i < N; ++i) { ph += inc; buf[i] = (int32_t)(ph >> 20) - 2048; }
        printf("  naive saw at %.0f Hz: %.1f dB\n", f0, worstAlias(f0));
    }

    printf("\nFilter: low-pass gain of a 100 Hz-spaced sine sweep is not practical here; instead the\n"
           "response to a saw at 55 Hz, harmonic levels at 220, 880, 3520 Hz (dB re unfiltered)\n");
    steady(WSaw, 33 * 64, 0, 0, 0, 0);
    double ref[3];
    const double probes[3] = {220, 880, 3520};
    for (unsigned i = 0; i < 3; ++i) ref[i] = goertzel(buf, N, probes[i]);
    const unsigned cuts[] = {0, 256, 512, 1024, 1536, 2047};
    for (unsigned model = 0; model < 2; ++model)
        for (unsigned res = 0; res <= 15; res += 15) {
            printf("  %s res %2u:", model ? "6581" : "8580", res);
            for (unsigned c = 0; c < 6; ++c) {
                steady(WSaw, 33 * 64, 0, FLow | (model ? F6581 : 0), cuts[c], res);
                printf("  fc%4u", cuts[c]);
                for (unsigned i = 0; i < 3; ++i) printf(" %5.1f", 20 * log10(goertzel(buf, N, probes[i]) / ref[i] + 1e-9));
            }
            printf("\n");
        }

    printf("\nEnvelope: attack to full, decay to zero, per rate (ms), against the SID datasheet\n");
    static const unsigned attackMs[16] = {2, 8, 16, 24, 38, 56, 68, 80, 100, 250, 500, 800, 1000, 3000, 5000, 8000};
    for (unsigned r = 0; r < 16; r += 3) {
        Voice *v = &voices[0];
        memset(v, 0, sizeof(*v));
        v->patch.ad = (uint8_t)(r << 4 | r);
        v->patch.sr = 0;
        v->envState = EnvAttack;
        unsigned ms = 0;
        while (v->envState == EnvAttack && ms < 20000) { envelopeBlock(v); ++ms; }
        unsigned decay = 0;
        while (v->env > (1 << 16) && decay < 60000) { envelopeBlock(v); ++decay; }
        printf("  rate %2u: attack %5u ms (datasheet %u), decay %6u ms (datasheet %u)\n", r, ms, attackMs[r], decay,
               attackMs[r] * 3);
    }

    printf("\nMotifs: share of semitone/tritone joins under the suggested steps, and strong-step major thirds\n");
    for (unsigned sc = 0; sc < ScaleCount; ++sc) {
        unsigned colour = 0, joins = 0, sweet = 0, endM3 = 0, ends = 0, tonicMajor = 0;
        if (!scales[sc].weight) continue;
        for (unsigned seed = 1; seed <= 40; ++seed) {
            scaleIndex = (uint8_t)sc;
            loadScale(sc);
            scaleRoot = 0;
            for (unsigned t = 4; t < 6; ++t) {
                uint16_t div;
                const uint16_t m = pocket_drums_new_motif(t, seed * 7919u + t, -1, &div);
                int prev = -999, first = -999;
                for (unsigned i = 0; i < 12; ++i)
                    if (m >> i & 1) {
                        const int s = deg2semi(motif[t - 4][i]);
                        if (prev != -999) {
                            const int a = iabs(s - prev) % 12;
                            colour += a == 1 || a == 11 || a == 6;
                            ++joins;
                        } else first = s;
                        prev = s;
                        if (i % 4 == 0 && (s % 12 + 12) % 12 == 4) ++sweet;
                    }
                (void)first;
                /* Ends under the suggested steps and the test masks; tonic major triads in the line. */
                int line[12];
                for (unsigned i = 0; i < 12; ++i) line[i] = deg2semi(motif[t - 4][i]);
                const uint16_t masks[9] = {m, 0xFFF, 0x111, 0x249, 0x529, 0x549, 0xAD5, 0xDDD, 0x0C3};
                for (unsigned q = 0; q < 9; ++q) {
                    int lastNote = -999;
                    for (unsigned i = 0; i < 12; ++i) if (masks[q] >> i & 1) lastNote = line[i];
                    if (lastNote == -999) continue;
                    ++ends;
                    if ((lastNote % 12 + 12) % 12 == 4) ++endM3;
                }
                for (unsigned i = 0; i + 2 < 12; ++i) {
                    const unsigned set = 1u << (line[i] % 12 + 12) % 12 | 1u << (line[i + 1] % 12 + 12) % 12 | 1u << (line[i + 2] % 12 + 12) % 12;
                    if (set == (1u | 1u << 4 | 1u << 7)) ++tonicMajor;
                }
            }
        }
        printf("  scale %2u %04X: colour %4.1f%%, strong major thirds %u, ends on the major third %u of %u, tonic major triads %u\n",
            sc, scales[sc].mask, 100.0 * colour / (joins ? joins : 1), sweet, endM3, ends, tonicMajor);
    }
    return 0;
}
