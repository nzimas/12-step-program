#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void pocket_drums_init(void);
void pocket_drums_randomize(unsigned track, uint32_t seed);
void pocket_drums_audition(unsigned track);
void pocket_drums_trigger(uint8_t tracks);
// Strike engine: count interleaved stereo frames. FM engine: count mono samples.
void pocket_drums_render(int16_t *output, unsigned count);
#if !POCKET_DRUM_LEGACY
/* The same, and when tracks is not NULL, count frames of six mono tracks there (USB). */
void pocket_drums_render_tracks(int16_t *output, int16_t *tracks, unsigned count);
#endif
#if !POCKET_DRUM_LEGACY
/* Master spring wet amount, from 0 (dry) to 127. */
void pocket_drums_set_spring_amount(uint8_t amount);
/* Redraw the mix and tank, and return the new amount. */
uint8_t pocket_drums_randomize_spring(uint32_t seed);
/* Redraw the shared tank while leaving master and track amounts alone. */
void pocket_drums_randomize_spring_settings(uint32_t seed);
void pocket_drums_set_track_spring_amount(unsigned track, uint8_t amount);
uint8_t pocket_drums_randomize_track_spring(unsigned track, uint32_t seed);
void pocket_drums_set_tone_preview(bool held, uint32_t seed);
// Hold: draw new temporary per-track levels and pans. Release: back to normal.
void pocket_drums_set_mix_shuffle(bool held, uint32_t seed);
// Hold: draw new temporary attacks, lengths and tails per track (with the
// temporary mix on the mix pad). Release:
// new hits play as stored, and hits already ringing finish their shape.
void pocket_drums_set_envelope_shuffle(bool held, uint32_t seed);
// Tempo in tenths of a BPM, for the temporary kit's repeats and gates.
void pocket_drums_set_tempo(unsigned tenthsBpm);
// A kit is every track's sound (recipe and seed), spring balance, level and
// pan, and the shared spring settings.
// A track's own level in quarters of full (1-4) and pan from -2 (hard left)
// to +2 (hard right). Kits save both; the temporary mix works on top.
void pocket_drums_set_track_level(unsigned track, unsigned quarters);
void pocket_drums_set_track_pan(unsigned track, int position);
unsigned pocket_drums_track_level(unsigned track);
int pocket_drums_track_pan(unsigned track);
/* The pan heard now, the temporary mix's included, as MIDI CC 10 (0 left, 64 centre, 127 right). */
unsigned pocket_drums_track_pan_cc(unsigned track);
#define POCKET_DRUMS_KIT_BYTES 96
// Writes the current kit; returns its length, at most POCKET_DRUMS_KIT_BYTES.
unsigned pocket_drums_save_kit(uint8_t *out);
// Installs a kit. Tracks whose sound changes are rebuilt in the background and
// play their previous sound until then. Returns false for data it cannot read.
bool pocket_drums_load_kit(const uint8_t *data, unsigned length);
void pocket_drums_set_bluetooth_audio(bool enabled);
/* Render one short patch-generation slice during real-time playback. */
int pocket_drums_prepare_slice(void);
#endif
#if !POCKET_DRUM_LEGACY || SMCPAD_DRUM_BT
int pocket_drums_prepare(void);
#endif

#ifdef __cplusplus
}
#endif
