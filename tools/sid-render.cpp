// SPDX-License-Identifier: GPL-3.0-only
// Offline renders of the SID engine on a computer, driven through the real
// sequencer and pattern generator the way the sketch drives them.
// Build from the project root:
//   cc -std=gnu11 -O2 -DPOCKET_SID=1 -DPOCKET_DRUM_LEGACY=0 -Ipocket-drums -c pocket-drums/Sid.c -o sid.o
//   c++ -std=gnu++14 -O2 -DPOCKET_SID=1 -DPOCKET_DRUM_LEGACY=0 -Ipocket-drums tools/sid-render.cpp sid.o -o sid-render
//   ./sid-render out-folder
//
//   c++ -std=gnu++14 -O2 -DPOCKET_SID=1 -DPOCKET_DRUM_LEGACY=0 -Ipocket-drums \
//       tools/sid-render.cpp -x c pocket-drums/Sid.c -o sid-render
//   ./sid-render out-dir
#include "Drums.h"
#include "Sequencer.h"
#include "PatternGen.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static const unsigned Rate = 24000;

struct Wav {
    std::vector<int16_t> samples;   // stereo interleaved
    void write(const std::string &path) const {
        FILE *f = fopen(path.c_str(), "wb");
        if (!f) { perror(path.c_str()); exit(1); }
        const uint32_t data = uint32_t(samples.size() * 2), rate = Rate, bytes = Rate * 4;
        auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
        auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
        fwrite("RIFF", 1, 4, f); u32(36 + data); fwrite("WAVEfmt ", 1, 8, f);
        u32(16); u16(1); u16(2); u32(rate); u32(bytes); u16(4); u16(16);
        fwrite("data", 1, 4, f); u32(data);
        fwrite(samples.data(), 2, samples.size(), f);
        fclose(f);
    }
    void stats(const char *name) const {
        double sum = 0; int peak = 0; size_t hot = 0;
        for (auto s : samples) {
            sum += double(s) * s;
            peak = std::max(peak, std::abs(int(s)));
            hot += std::abs(int(s)) > 22000;   // past the soft knee
        }
        const double rms = std::sqrt(sum / std::max<size_t>(1, samples.size()));
        printf("%-20s rms %6.1f dBFS  peak %6.1f dBFS  past knee %.2f%%\n", name, 20 * std::log10(rms / 32768 + 1e-9),
               20 * std::log10(peak / 32768.0 + 1e-9), 100.0 * hot / std::max<size_t>(1, samples.size()));
    }
};

static double renderSeconds;
static unsigned long renderBlocks;

static void render(Wav &wav, unsigned ms) {
    for (unsigned i = 0; i < ms; ++i) {
        int16_t block[48];
        auto t0 = std::chrono::steady_clock::now();
        pocket_drums_render_tracks(block, nullptr, 24);
        renderSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        ++renderBlocks;
        wav.samples.insert(wav.samples.end(), block, block + 48);
    }
}

static Sequencer sequencer;
static uint32_t state = 0x1234567u;
static uint32_t word() { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }

static void play(uint8_t tracks) {
    for (unsigned rest = tracks; rest; rest &= rest - 1) {
        const unsigned t = __builtin_ctz(rest);
        pocket_drums_set_step(t, sequencer.firedStep(t), sequencer.track(t).division);
    }
    pocket_drums_trigger(tracks);
}

// Plays the sequencer for ms milliseconds at tempo, as serviceClock does.
static void groove(Wav &wav, unsigned ms, unsigned tenths) {
    uint64_t phase = 0;
    play(sequencer.start());
    for (unsigned i = 0; i < ms; ++i) {
        phase += uint64_t(1000) * (tenths * Sequencer::ticksPerQuarter);
        while (phase >= 600000000u) { phase -= 600000000u; play(sequencer.tick()); }
        render(wav, 1);
    }
    sequencer.stop();
}

// A whole pattern as Shift + the mix pad draws it, with motifs on 5 and 6.
static int newPattern(int style, unsigned tenths) {
    const uint32_t seed = word();
    const patterngen::Pattern p = patterngen::generate(seed, tenths, style);
    patterngen::apply(sequencer, p, seed ^ 0xA5A5A5A5u);
    for (unsigned t = 4; t < 6; ++t) {
        uint16_t division = 24;
        const uint16_t steps = pocket_drums_new_motif(t, word(), p.style, &division);
        sequencer.setPattern(t, steps, 12, division);
        sequencer.setLate(t, 0);
        sequencer.setVariant(t, Sequencer::VariantNone, 0, 0);
    }
    return p.style;
}

static void silence(Wav &wav, unsigned ms) { render(wav, ms); }

static const char *scaleNames[] = {"phrygian", "aeolian", "harmonic minor", "phrygian dominant", "In (Japanese)",
                                   "hungarian minor", "neapolitan minor", "locrian", "hirajoshi",
                                   "octatonic half-whole", "iwato", "double harmonic", "octatonic whole-half",
                                   "persian", "whole tone"};
static const char *noteNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *styleNames[] = {"rhythmic noise", "industrial techno", "breakbeat", "breakcore", "IDM"};

int main(int argc, char **argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    pocket_drums_init();
    pocket_drums_draw_scale(0xC0FFEEu, false);
    pocket_drums_set_tempo(1380);
    printf("scale %s, root %s\n", scaleNames[pocket_drums_scale() >> 4], noteNames[pocket_drums_scale() & 15]);

    // 1. Every family of every track, three draws each, hits a quarter second apart.
    static const unsigned counts[6] = {4, 4, 3, 5, 6, 6};
    static const char *trackNames[6] = {"kick", "snare", "hat", "perc", "bass", "lead"};
    for (unsigned t = 0; t < 6; ++t) {
        Wav wav;
        for (unsigned family = 0; family < counts[t]; ++family) {
            Wav part;
            for (unsigned draw = 0; draw < 3; ++draw) {
                // Draws walk the bag; force each family by drawing until it comes up.
                for (unsigned guard = 0; guard < 64; ++guard) {
                    pocket_drums_randomize(t, word());
                    uint8_t kit[POCKET_DRUMS_KIT_BYTES];
                    pocket_drums_save_kit(kit);
                    if (kit[4 + t] == family) break;
                }
                for (unsigned hit = 0; hit < 4; ++hit) {
                    pocket_drums_set_step(t, hit * 3, 24);
                    pocket_drums_trigger(uint8_t(1u << t));
                    silence(part, t >= 4 ? 300 : 250);
                }
                silence(part, 250);
            }
            char label[48];
            snprintf(label, sizeof label, "  %s family %u", trackNames[t], family);
            part.stats(label);
            wav.samples.insert(wav.samples.end(), part.samples.begin(), part.samples.end());
        }
        wav.write(out + "/sid-" + trackNames[t] + "-families.wav");
        wav.stats(trackNames[t]);
    }

    // 2. A groove in every style: two patterns each, 4 bars at the style's tempo.
    static const unsigned tempos[5] = {1300, 1380, 1700, 1740, 1200};
    for (unsigned style = 0; style < 5; ++style) {
        Wav wav;
        pocket_drums_set_tempo(tempos[style]);
        // As a fresh boot would: a new scale and root.
        pocket_drums_draw_scale(word(), false);
        printf("CUE sid-groove-%u.wav: %s at %u BPM, %s in %s; two patterns, 4 bars each, new sounds for the second\n",
               style, styleNames[style], tempos[style] / 10, noteNames[pocket_drums_scale() & 15],
               scaleNames[pocket_drums_scale() >> 4]);
        for (unsigned draw = 0; draw < 2; ++draw) {
            for (unsigned t = 0; t < 6; ++t) pocket_drums_randomize(t, word());
            newPattern(int(style), tempos[style]);
            groove(wav, unsigned(4 * 4 * 60000.0 / (tempos[style] / 10.0)), tempos[style]);
        }
        char name[64];
        snprintf(name, sizeof name, "/sid-groove-%u.wav", style);
        wav.write(out + name);
        wav.stats(styleNames[style]);
    }

    // 3. One motif, its steps changing: the suggested ones, all twelve, then random subsets.
    {
        Wav wav;
        pocket_drums_set_tempo(1380);
        pocket_drums_draw_scale(word(), false);
        newPattern(1, 1380);
        printf("CUE sid-motif-subsets.wav: one lead motif in %s %s over its bass, 2 bars per mask: suggested steps, all 12, four random subsets\n",
               noteNames[pocket_drums_scale() & 15], scaleNames[pocket_drums_scale() >> 4]);
        for (unsigned t = 0; t < 4; ++t) sequencer.setPattern(t, 0, 12, 24);
        const uint16_t suggested = sequencer.track(5).steps;
        const uint16_t division = sequencer.track(5).division;
        const uint16_t masks[] = {suggested, 0xFFF, uint16_t(word() & 0xFFF), uint16_t(word() & 0xFFF),
                                  uint16_t(word() & word() & 0xFFF), uint16_t((word() | word()) & 0xFFF)};
        for (auto m : masks) {
            sequencer.setPattern(5, m | 1, 12, division);
            groove(wav, 2 * 4 * 60000 / 138, 1380);
            silence(wav, 300);
        }
        wav.write(out + "/sid-motif-subsets.wav");
        wav.stats("motif subsets");
    }

    // 4. A kit through the SID's own record.
    {
        uint8_t kit[POCKET_DRUMS_KIT_BYTES], again[POCKET_DRUMS_KIT_BYTES];
        const unsigned kitLength = pocket_drums_save_kit(kit);
        const unsigned scaleBefore = pocket_drums_scale();
        for (unsigned t = 0; t < 6; ++t) pocket_drums_randomize(t, word());
        pocket_drums_draw_scale(word(), false);
        const bool kitOk = pocket_drums_load_kit(kit, kitLength);
        pocket_drums_save_kit(again);
        printf("kit %u bytes load %d, same kit %d, same scale %d\n", kitLength, kitOk,
               memcmp(again, kit, kitLength) == 0, pocket_drums_scale() == scaleBefore);
    }

    const double blockMs = renderSeconds / renderBlocks * 1000;
    printf("render: %.4f ms per 1 ms block on this computer (%lu blocks)\n", blockMs, renderBlocks);
    return 0;
}
