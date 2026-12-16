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
// Locks for the next hit of a track only. A locked level (Q8, 256 = full),
// pan (-4 hard left to +4 hard right) or reverb send (0-127, as a track's
// spring amount) replaces the track's own; drive and crush (0 off to 3) are
// added; a hold (0 off to 3) freezes the hit after its attack.
enum { HitLevel = 1, HitPan = 2, HitSend = 4 };
void pocket_drums_set_hit(unsigned track, unsigned locks, unsigned levelQ8, int pan, unsigned sendAmount,
    unsigned drive, unsigned crush, unsigned hold);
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

#if POCKET_ZX || POCKET_SID
/* The ZX flavour (Zx.c). Tracks 5 and 6 (4 and 5 here) are melodic: each
 * holds a 12-note motif in a scale drawn at boot, one note per step. */
/* Before a trigger: the step a track's hit comes from, and its step length in ticks. */
void pocket_drums_set_step(unsigned track, unsigned step, unsigned divisionTicks);
/* A new motif for a melodic track in a pattern style (-1: any). Returns the
 * steps it suggests, and the step length in ticks through division. */
uint16_t pocket_drums_new_motif(unsigned track, uint32_t seed, int style, uint16_t *division);
/* A new scale, root and motifs; with onlyIfUnheard, only while no melodic
 * note has played since boot. */
void pocket_drums_draw_scale(uint32_t seed, bool onlyIfUnheard);
/* The scale's index in bits 4-7, its root (0 = C) in bits 0-3. */
unsigned pocket_drums_scale(void);
/* The ZX sound of a kit, kept beside the kit record, which stays the tank's:
 * a session keeps its tank sound and its ZX sound side by side. Load it
 * after pocket_drums_load_kit. */
#define POCKET_DRUMS_SOUND_BYTES 96
unsigned pocket_drums_save_sound(uint8_t *out);
bool pocket_drums_load_sound(const uint8_t *data, unsigned length);
#endif
#if POCKET_ZX || POCKET_SID
/* The session's pitch offsets (Shift + Mute held, the top two rows). Each
 * melodic track (4 and 5 here) plays -2 to +2 octaves from where its motif
 * was drawn; the whole composition, melodic tracks and every drum tuned to
 * the scale, plays -2 to +2 semitones from it. Both take effect from the
 * next note. */
void pocket_drums_set_octave(unsigned track, int octaves);
int pocket_drums_octave(unsigned track);
void pocket_drums_set_transpose(int semitones);
int pocket_drums_transpose(void);
/* On stop: every melodic note still sounding goes into its release now. */
void pocket_drums_release_notes(void);
#endif

#ifdef __cplusplus
}
#endif
