// SPDX-License-Identifier: GPL-3.0-only
// Offline renders of the ZX engine on a computer, driven through the real
// sequencer and pattern generator the way the sketch drives them.
// Build from the project root:
//   cc -std=gnu11 -O2 -DPOCKET_ZX=1 -DPOCKET_DRUM_LEGACY=0 -Ipocket-drums -c pocket-drums/Zx.c -o zx.o
//   c++ -std=gnu++14 -O2 -DPOCKET_ZX=1 -DPOCKET_DRUM_LEGACY=0 -Ipocket-drums tools/zx-render.cpp zx.o -o zx-render
//   ./zx-render out-folder
//
//   c++ -std=gnu++14 -O2 -DPOCKET_ZX=1 -DPOCKET_DRUM_LEGACY=0 -Ipocket-drums \
//       tools/zx-render.cpp -x c pocket-drums/Zx.c -o zx-render
//   ./zx-render out-dir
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
// One hit with only its own echo send, rendered wet and dry from the same
// start; the difference is the echo alone.
static Wav echoHit(unsigned track, int pan, uint8_t amount, uint32_t springSeed, unsigned tenths) {
    pocket_drums_init();
    pocket_drums_set_tempo(tenths);
    pocket_drums_randomize_spring_settings(springSeed);
    pocket_drums_set_spring_amount(amount);
    for (unsigned t = 0; t < 6; ++t) pocket_drums_set_track_spring_amount(t, t == track ? 127 : 0);
    pocket_drums_set_track_pan(track, pan);
    Wav w;
    render(w, 20);
    pocket_drums_trigger(uint8_t(1u << track));
    render(w, 1600);
    return w;
}

// The echo's repeats, each with its side: left minus right energy in dB.
static void echoRepeats(const char *name, unsigned track, int pan, uint32_t springSeed, unsigned tenths, Wav *out) {
    const Wav wet = echoHit(track, pan, 110, springSeed, tenths), dry = echoHit(track, pan, 0, springSeed, tenths);
    const size_t frames = wet.samples.size() / 2, win = Rate / 200;   // 5 ms
    std::vector<double> l, r;
    double top = 0;
    for (size_t f0 = 0; f0 + win <= frames; f0 += win) {
        double el = 0, er = 0;
        for (size_t f = f0; f < f0 + win; ++f) {
            const double a = wet.samples[2 * f] - dry.samples[2 * f], b = wet.samples[2 * f + 1] - dry.samples[2 * f + 1];
            el += a * a; er += b * b;
        }
        l.push_back(el); r.push_back(er); top = std::max(top, el + er);
    }
    printf("echo %-28s", name);
    // The first repeat's start gives the delay; then each delay slot in turn.
    // (From 20 ms after the hit: no delay is shorter than 50 ms, and the
    // limiter makes the dry part differ a little at the hit itself.)
    size_t first = 8;
    double late = 0;
    for (size_t i = 8; i < l.size(); ++i) late = std::max(late, l[i] + r[i]);
    while (first < l.size() && l[first] + r[first] < late * 1e-2) ++first;
    const size_t slot = first > 4 ? first - 4 : 1;   // 20 ms before the hit
    double ref = 0;
    for (int k = 0; k < 6; ++k) {
        double el = 0, er = 0;
        for (size_t i = 4 + (k + 1) * slot; i < 4 + (k + 2) * slot && i < l.size(); ++i) { el += l[i]; er += r[i]; }
        if (!k) ref = el + er;
        printf("  %s %+5.1f dB (%5.1f)", el > er ? "L" : "R", 10 * std::log10((el + 1) / (er + 1)), 10 * std::log10((el + er + 1) / (ref + 1)));
    }
    printf("   delay %zu ms", slot * 5);
    printf("\n");
    if (out) out->samples.insert(out->samples.end(), wet.samples.begin(), wet.samples.end());
}


static const char *scaleNames[] = {"minor pentatonic", "aeolian", "dorian", "phrygian", "major pentatonic",
                                   "ionian", "mixolydian", "In (Japanese)", "lydian", "harmonic minor",
                                   "Phrygian dominant", "Locrian", "diminished", "Hungarian minor"};
static const char *noteNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *styleNames[] = {"rhythmic noise", "industrial techno", "breakbeat", "breakcore", "IDM"};

int main(int argc, char **argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    pocket_drums_init();
    pocket_drums_draw_scale(0xC0FFEEu, false);
    pocket_drums_set_tempo(1380);
    printf("scale %s, root %s\n", scaleNames[pocket_drums_scale() >> 4], noteNames[pocket_drums_scale() & 15]);

    // 1. Every family of every track, three draws each, hits a quarter second apart.
    static const unsigned counts[6] = {3, 3, 3, 4, 6, 6};
    static const char *trackNames[6] = {"kick", "snare", "hat", "perc", "bass", "lead"};
    for (unsigned t = 0; t < 6; ++t) {
        Wav wav;
        for (unsigned family = 0; family < counts[t]; ++family) {
            Wav part;
            for (unsigned draw = 0; draw < 3; ++draw) {
                // Draws walk the bag; force each family by drawing until it comes up.
                for (unsigned guard = 0; guard < 64; ++guard) {
                    pocket_drums_randomize(t, word());
                    uint8_t sound[POCKET_DRUMS_SOUND_BYTES];
                    pocket_drums_save_sound(sound);
                    if (sound[4 + t] == family) break;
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
        wav.write(out + "/zx-" + trackNames[t] + "-families.wav");
        wav.stats(trackNames[t]);
    }

    // 2. A groove in every style: two patterns each, 4 bars at the style's tempo.
    static const unsigned tempos[5] = {1300, 1380, 1700, 1740, 1200};
    for (unsigned style = 0; style < 5; ++style) {
        Wav wav;
        pocket_drums_set_tempo(tempos[style]);
        // As a fresh boot would: a new scale and root.
        pocket_drums_draw_scale(word(), false);
        printf("CUE zx-groove-%u.wav: %s at %u BPM, %s in %s; two patterns, 4 bars each, new sounds for the second\n",
               style, styleNames[style], tempos[style] / 10, noteNames[pocket_drums_scale() & 15],
               scaleNames[pocket_drums_scale() >> 4]);
        for (unsigned draw = 0; draw < 2; ++draw) {
            for (unsigned t = 0; t < 6; ++t) pocket_drums_randomize(t, word());
            newPattern(int(style), tempos[style]);
            groove(wav, unsigned(4 * 4 * 60000.0 / (tempos[style] / 10.0)), tempos[style]);
        }
        char name[64];
        snprintf(name, sizeof name, "/zx-groove-%u.wav", style);
        wav.write(out + name);
        wav.stats(styleNames[style]);
    }

    // 3. One motif, its steps changing: the suggested ones, all twelve, then random subsets.
    {
        Wav wav;
        pocket_drums_set_tempo(1380);
        pocket_drums_draw_scale(word(), false);
        newPattern(1, 1380);
        printf("CUE zx-motif-subsets.wav: one lead motif in %s %s over its bass, 2 bars per mask: suggested steps, all 12, four random subsets\n",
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
        wav.write(out + "/zx-motif-subsets.wav");
        wav.stats("motif subsets");
    }

    // 4. Kits through the tank's record and the ZX sound record.
    {
        uint8_t kit[POCKET_DRUMS_KIT_BYTES], sound[POCKET_DRUMS_SOUND_BYTES];
        const unsigned kitLength = pocket_drums_save_kit(kit), soundLength = pocket_drums_save_sound(sound);
        const unsigned scaleBefore = pocket_drums_scale();
        for (unsigned t = 0; t < 6; ++t) pocket_drums_randomize(t, word());
        pocket_drums_draw_scale(word(), false);
        const bool kitOk = pocket_drums_load_kit(kit, kitLength);
        const bool soundOk = pocket_drums_load_sound(sound, soundLength);
        uint8_t again[POCKET_DRUMS_SOUND_BYTES];
        pocket_drums_save_sound(again);
        printf("kit %u bytes load %d, sound %u bytes load %d, same sound %d, same scale %d\n", kitLength, kitOk,
               soundLength, soundOk, memcmp(again, sound, soundLength) == 0, pocket_drums_scale() == scaleBefore);
    }

    {
        // The ping-pong echo: a snare hit with only its own send, at 120 BPM.
        Wav w;
        echoRepeats("snare centre, draw A", 1, 0, 0x1111u, 1200, &w);
        echoRepeats("snare centre, draw B", 1, 0, 0x2224u, 1200, &w);
        echoRepeats("snare centre, draw C", 1, 0, 0x3333u, 1200, &w);
        {
            unsigned right = 0;
            for (uint32_t k = 1; k <= 1000; ++k) {
                pocket_drums_init();
                pocket_drums_randomize_spring_settings(k * 2654435761u);
                uint8_t saved[POCKET_DRUMS_SOUND_BYTES];
                pocket_drums_save_sound(saved);
                right += saved[4 + 6 * 4 + 6 * 4 + 24 + 5] & 1;   // SavedSound.echoFirst
            }
            printf("echo first repeat right in %u of 1000 draws for centre tracks\n", right);
        }
        echoRepeats("snare hard left", 1, -2, 0x1111u, 1200, &w);
        echoRepeats("snare hard right", 1, 2, 0x1111u, 1200, &w);
        echoRepeats("lead centre, long delay", 5, 0, 0x5555u, 900, &w);
        w.write(out + "/zx-echo-pingpong.wav");
        printf("CUE zx-echo-pingpong.wav: the echo alone on one hit, wet: snare in the centre for three echo draws (first repeat left, right, left), snare hard left (repeats start right), hard right (start left), then a lead note at 90 BPM\n");
    }

    {
        // The pitch rows: one pattern, 2 bars at each setting, then a stop mid-phrase.
        pocket_drums_init();
        const unsigned tenths = 1200;
        pocket_drums_set_tempo(tenths);
        pocket_drums_draw_scale(0xD0A7u, false);
        for (unsigned t = 0; t < 6; ++t) pocket_drums_randomize(t, word());
        pocket_drums_randomize_spring(word());
        newPattern(4, tenths);
        Wav w;
        const unsigned bars2 = 2 * 4 * 600000u / (tenths * 100u) * 10u;   // 2 bars of 4/4, in ms
        struct { int bassOct, leadOct, transpose; } settings[] = {{0, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 2}, {0, 0, -2}, {-1, 1, 1}, {0, 0, 0}};
        for (auto &k : settings) {
            pocket_drums_set_octave(4, k.bassOct);
            pocket_drums_set_octave(5, k.leadOct);
            pocket_drums_set_transpose(k.transpose);
            groove(w, bars2, tenths);
            pocket_drums_release_notes();   // as the sketch does on stop
        }
        silence(w, 1500);
        w.write(out + "/zx-pitch-rows.wav");
        w.stats("pitch rows");
        printf("CUE zx-pitch-rows.wav: one IDM pattern at 120 BPM, 2 bars each: as drawn; lead +1 octave; bass -1 octave; transpose +2; transpose -2; bass -1, lead +1 and +1 semitone; as drawn, then stop (the notes release at once)\n");
    }

    const double blockMs = renderSeconds / renderBlocks * 1000;
    printf("render: %.4f ms per 1 ms block on this computer (%lu blocks)\n", blockMs, renderBlocks);
    return 0;
}
