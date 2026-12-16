// SPDX-License-Identifier: GPL-3.0-only
// Checks of the ZX engine's internals on a computer: aliasing of the
// band-limited tone, the envelope shapes and the motif generator.
// Build from the project root:
//   cc -std=gnu11 -O2 -DPOCKET_ZX=1 -DPOCKET_DRUM_LEGACY=0 -Ipocket-drums tools/zx-check.c -o zx-check
//   cc -std=gnu11 -O2 -DPOCKET_ZX=1 -DPOCKET_DRUM_LEGACY=0 -Ipocket-drums tools/zx-check.c -lm -o zx-check
#include "../pocket-drums/Zx.c"

#include <math.h>
#include <stdio.h>

static double goertzel(const int32_t *x, unsigned n, double hz)
{
    const double w = 2 * M_PI * hz / ZxRate, c = 2 * cos(w);
    double s1 = 0, s2 = 0;
    for (unsigned i = 0; i < n; ++i) {
        const double win = 0.5 - 0.5 * cos(2 * M_PI * i / (n - 1));
        const double s0 = x[i] * win + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return sqrt(s1 * s1 + s2 * s2 - c * s1 * s2);
}

/* A steady AY square at period tp, through one voice, for n samples. */
static void tone(int32_t *out, unsigned n, unsigned tp, bool pointSampled)
{
    Voice *v = &voices[0];
    memset(v, 0, sizeof(*v));
    v->on = 1;
    v->patch.gain = 64;
    v->toneBit = 1;
    v->noiseLeft = v->envLeft = Big;
    setTone(v, tp);
    v->mix = MixTone;
    v->vol = 15;
    if (!pointSampled) {
        for (unsigned i = 0; i < n; i += 24) renderVoice(v, out + i, 24);
        return;
    }
    /* The same tone sampled at each output sample, as most embedded AY cores do. */
    const double period = 16.0 * tp / ZxClock * ZxRate;
    for (unsigned i = 0; i < n; ++i) out[i] = fmod(i, period) < period / 2 ? 16384 : -16384;
}

int main(void)
{
    enum { N = 24000 };
    static int32_t x[N];
    printf("tone aliasing, worst alias against the fundamental (dB), BLEP vs point sampling,\n"
           "over the whole band and below 10 kHz:\n");
    const unsigned periods[] = {120, 60, 40, 30, 24};
    for (unsigned k = 0; k < sizeof(periods) / sizeof(*periods); ++k) {
        const unsigned tp = periods[k];
        const double f = (double)ZxClock / (16 * tp);
        double worst[2] = {-200, -200}, audible[2] = {-200, -200};
        for (unsigned mode = 0; mode < 2; ++mode) {
            tone(x, N, tp, mode == 1);
            const double base = goertzel(x + 2400, N - 2400, f);
            for (unsigned h = 3; h < 60; h += 2) {
                double a = fmod(h * f, ZxRate);
                if (a > ZxRate / 2.0) a = ZxRate - a;
                if (h * f < ZxRate / 2.0) continue;   /* a true harmonic, not an alias */
                if (a < 40) continue;
                const double db = 20 * log10(goertzel(x + 2400, N - 2400, a) / base + 1e-12);
                if (db > worst[mode]) worst[mode] = db;
                if (a < 10000 && db > audible[mode]) audible[mode] = db;
            }
        }
        printf("  TP %4u (%6.0f Hz): BLEP %6.1f  point %6.1f   below 10 kHz: BLEP %6.1f  point %6.1f\n",
               tp, f, worst[0], worst[1], audible[0], audible[1]);
    }

    /* Envelope shapes: the level after each step over two ramps. */
    printf("envelope shapes, 34 steps each:\n");
    for (unsigned shape = 0; shape < 16; ++shape) {
        Voice v;
        memset(&v, 0, sizeof(v));
        envRestart(&v, shape, 10);
        printf("  %2u ", shape);
        for (unsigned i = 0; i < 34; ++i) {
            printf("%x", v.envLevel);
            if (v.envLeft < Big) {
                v.envLeft = 0;
                envAdvance(&v);
            }
        }
        printf("\n");
    }

    /* Motifs: a few scales, both tracks, with their suggested steps. */
    static const char *notes[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    printf("motifs (note names, * marks a suggested step):\n");
    for (unsigned draw = 0; draw < 6; ++draw) {
        drawScaleFrom(0x1000u + draw * 977u);
        printf("  scale %u root %s\n", scaleIndex, notes[scaleRoot]);
        for (unsigned track = Bass; track <= Lead; ++track) {
            uint16_t division = 0;
            const uint16_t steps = pocket_drums_new_motif(track, 0x777u * draw + track, (int)(draw % 5), &division);
            printf("    %s /%2u: ", track == Bass ? "bass" : "lead", division);
            for (unsigned i = 0; i < 12; ++i) {
                const int midi = rootMidi(track) + deg2semi(motif[track - Melodic][i]);
                printf("%s%s%d ", steps & (1u << i) ? "*" : " ", notes[midi % 12], midi / 12 - 1);
            }
            printf("\n");
        }
    }
    return 0;
}
