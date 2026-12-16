# Changelog

## 0.3 (2026-12-16)

- Three flavours, each a firmware of its own with its own kits, patterns and sessions. The installer asks which:
  - **SID**: the Commodore 64's SID chip. Drums from filtered pulse waves, noise, sync and ring modulation, a bass
    and a lead.
  - **ZX**: the ZX Spectrum's AY chip and beeper, with a bass and a lead.
  - **Tank**: the drum machine of 0.2, with its spring-reverb tank.
- SID and ZX draw a dark scale and root at every start. The bass and lead play 12-note motifs in it: you choose
  which steps play. Shift + Mute held opens the pitch rows: octave of the selected track, and transpose of the whole
  composition. A ping-pong echo synced to the tempo takes the place of the spring.
- Pattern generator: Shift + the temporary-mix pad draws a whole new pattern in one of several styles. In step view,
  hold a track pad and tap the top-left pad for a new phrase on that track alone.
- Per-step values: in step view, hold a track pad and tap pads 2 to 7 for new per-step pans, levels, drive, crush,
  sends and holds. Pans and levels stay within the track's own. Patterns and sessions save them.
- Shift + Sound draws a whole new kit.
- More sounds per track in Tank, and phrases that repeat themselves less.
- New phrases, new patterns and pattern changes now land on the beat while playing.
- Saving a session no longer risks freezing the Pocket: slots are kept in a store of the firmware's own.

## 0.2 (2026-12-15)

- Each session now holds its own 8 patterns: 8 sessions, 64 pattern slots. The pattern slots show the current
  session's patterns. Patterns saved before this update belong to session 1.
- Saving a session in another slot takes its patterns along.
- The Pocket starts in the session you used last.

## 0.1 — first public release (2026-12-15)

- Six synthesized drum tracks, 12 steps each, with their own lengths and clock divisions.
- Performance pads: shuffle with fills, rhythmic gate, temporary mix with envelopes, temporary kit.
- Spring reverb per track, master stage with soft knee and look-ahead limiter.
- 8 kits, 8 patterns and 8 sessions on the Pocket.
- Bluetooth audio in stereo, pairing by itself with the first speaker or headphones in pairing mode.
- USB audio with 8 channels (the stereo mix and the six tracks) and USB MIDI, as "12-Step Program".
- Browser installer: from M-VAVE's firmware without extra hardware, and updates.
