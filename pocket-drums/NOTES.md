# 12-Step Program: engineering notes

How the firmware works inside: the sound engine, the master stage, the platform changes for stereo and USB audio,
Bluetooth, the console and the build variants. The user manual is in the top-level `README.md`. Measurements were
taken on the Pocket and in host tests during development; the audition recordings mentioned are not in the
repository.

## Sound engine

| Track | Synthesis | Recipe families |
|---|---|---|
| 1 · Kick | Downward pitch transient, low body, separate beater and recipe-dependent phase-locked drive | 8 |
| 2 · Snare | Two membrane modes, clocked wires and a light FM-driven spring return | 6 |
| 3 · Metallic hi-hat | Paired pulse networks and a high-passed return from two short FM-driven loops | 6 |
| 4 · Struck metal | Inharmonic FM striking two detuned loops, with a quiet modal body | 6 |
| 5 · Industrial noise | Clocked noise or bit patterns in a driven, sagging feedback loop coupled to the FM strike | 6 |
| 6 · Mechanical impacts | One or more contact strikes with a damped FM-driven spring response | 6 |

A sound draw redraws parameters within its recipe and cycles through each track's recipe bank in a shuffled order without repeats inside a pass. The Pocket synthesizes each patch in small chunks and keeps the hit in RAM for retriggers. Every track except the kick generates at 24 kHz. Each clip keeps its first 100 ms at 24 kHz. The tail is low-passed and stored at 12 kHz, so clips last 380 ms in the same RAM. The kick has almost nothing above 6 kHz, so it keeps a full 480 ms clip at 12 kHz. Before this change, five tracks rendered at 12 kHz and were linearly interpolated, which removed everything above 6 kHz and rolled off from about 2 kHz. Snares, plates, circuits and impacts now carry 4–9 dB more energy between 5 and 12 kHz. Delay taps and smoothing in the circuit and impact recipes are scaled so the timing stays the same at the higher rate. Voices that changed level at 24 kHz are trimmed back to within about 10% of their earlier loudness. Before and after: one draw of every snare, plate, circuit and impact recipe. Hear the hybrid kit. Hear a level-matched A/B of tracks 4–6, previous first in every pair. Hear the eight kick families.

Each hybrid voice uses two damped fractional-delay Karplus–Strong loops. A short inharmonic phase-modulated strike excites the loops, and their differential return modulates the carrier during the strike. [Karplus–Strong reference](https://theory.stanford.edu/~blynn/sound/karplusstrong.html), [Chowning's FM paper](https://people.ece.cornell.edu/land/courses/ece4760/Math/GCC644/FM_synth/Chowning.pdf).

The `POCKET_SHORT_DELAYS=1` audition adds two short feedback taps to each voice during patch generation. The kick sends only the beater to the delay. Six voices, delay off then on, same breakbeat, delay off then on.

The wavefold audition compares three builds with the same short delays. `POCKET_WAVEFOLD=0` is the reference, `1` enables envelope-controlled folding, and `2` adds an offset second stage and folds the coupled string return back into the FM excitation. Individual voices, same breakbeat, [Buchla 259 wavefolder research](https://www.dafx.de/paper-archive/details/zmNQ8s5sZVhM_ObMB_D8tg).

The 174 BPM audition uses heavy folding (`POCKET_WAVEFOLD=3`) in all three renders. `POCKET_DIGITAL_DRIVE=1` adds asymmetric drive and moderate decimation and quantization. `2` uses a slower sample-hold clock, coarser quantization and more drive. Processing runs during patch generation and uses separate profiles for the kick's upper layer, the hat's source before its high-pass stage, and the metallic returns. Reference, driven, crushed, individual voices.

The expanded audition bank combines heavy folding and the crushed profile with `POCKET_RECIPE_BANK=1`. Each base recipe has four material treatments, giving the kick 32 combinations and each other voice 24. Treatments can change the strike pattern, damping, tuning and crusher clock together. The draw visits all combinations before repeating one. Individual recipe examples, 174 BPM break, 186 BPM break. References for the collision and register-based treatments include [STK Shakers](https://github.com/thestk/stk/blob/master/src/Shakers.cpp) and [Furnace PowerNoise](https://github.com/tildearrow/furnace/blob/master/doc/4-instrument/powernoise.md).

Six of the kick draws use dedicated synthesis paths. Three use a fast downward pitch sweep, a separate short beater and a low body in the 909 tradition. Three use a longer body with a protected sub and a separate distorted midrange. Six solo kicks, 174 BPM break with only the kick changing halfway.

The researched material treatments use bounded, correlated pitch and decay draws, independent FM and amplitude envelopes, collision bursts in selected hats and snares, and a strike-position comb with dispersive, coupled strings on plate and impact recipes. Circuit recipes switch between long and short LFSRs, slope modulation, and a stick-slip exciter. Material examples. [Dead Man’s Catch](https://github.com/timchurches/Mutated-Mutables/releases), [Felucca](https://github.com/eldontyrellcorp/Mini-Tone), [Rings XY](https://github.com/Lapin/open-xy-rings-xy/blob/main/strings.h), [Furnace PowerNoise](https://github.com/tildearrow/furnace/blob/master/doc/4-instrument/powernoise.md), [Kaos](https://github.com/kwehage/kaos-engine), [Machinedrum-style verification notes](https://github.com/universalsequences/eseq/blob/main/docs/machinedrum.md#9-verification-plan-per-engine-c-harness).

## Resonator voices

Each track's recipe bank also holds voices built on a shared resonator core: a bank of up to ten "magic circle" oscillators. These are coupled-form resonators that stay stable at any tuning, tune linearly, and can be retuned every sample. Every draw redraws all of a family's parameters, so each entry covers a wide range of tones. About half the non-kick draws also drive the classic Karplus–Strong loops.

| Track | Extra recipes |
|---|---|
| 1 · Kick | Boing (low membrane modes with a falling pitch bend), sub zipper (accelerating impulses into a low mode) |
| 2 · Snare | Formant consonant ("tsk", "chk"), modal membrane with wires, particle wires, roll into the membrane |
| 3 · Hat | High inharmonic mode cluster with hiss, bright particle dust |
| 4 · Struck metal | Modal free bar, bell, Rings-style stiffness, random cluster |
| 5 · Industrial noise | Dense particle dust, voiced formant glide, zipper |
| 6 · Mechanical impacts | Bouncing ball, short wood bar, formant consonant |

- **Modal banks** use membrane (Bessel), free-bar and bell ratio sets, a stiffness recursion, or a random cluster. Upper modes decay faster. A strike position weights each mode, and an optional pitch bend gives the falling "boing".
- **Particle dust** fires sparse noise grains. Each grain retunes three resonators within up to three octaves. Density thins out over the hit.
- **Bouncing impulses** shrink their spacing geometrically until they buzz at a pitch, or occasionally slow down instead.
- **Formants** glide three resonators between two vowels in 10 to 60 ms. They are driven by a noise burst or a falling pulse train.

The resonator state shares the circuit and impact delay line, so these voices add no RAM. On the Mac, a new voice takes up to about 1.6 times as long to generate as a classic recipe. Hear each new recipe three times, after two classic recipes per track. The expanded crushed bank keeps its 32 kicks and adds the other tracks' resonator voices. References are in [docs/synthesis-research.md](docs/synthesis-research.md).

## Micro-edits

When you randomize a sound, it can also get a micro-edit. About a third of draws get one, or about one in seven for the kick. The edit is applied at playback, so the stored sound is unchanged, and it stays with the sound until the next draw. The boot kit is plain.

- **Ratchet:** the opening repeats two to eight times. Each repeat is shorter, a little higher and a little quieter, and then the full hit plays. This gives drill-style rolls.
- **Rewind:** the hit plays forward to a point 25 to 60% of the way in, then scrubs back to the strike at half to three times speed.
- **Tape stop:** after the attack, playback slows to a halt over 40 to 250 ms.
- **Freeze:** a grain of 16 to 120 samples, taken from the attack or the body, loops into a decaying pitched buzz for 60 to 320 ms.

Edited hits use the same per-hit playback as the temporary kit, and plain hits are unaffected. Hear two draws of each edit on all six tracks.

## Master spring

The output stage lifts the mix 9 dB above the earlier fixed headroom. A soft knee rounds transients above about −4.7 dBFS and never exceeds 1.5 times the knee. A peak 3 dB over the knee gets about 5% distortion, only for the first milliseconds of a loud hit. A stereo-linked look-ahead limiter at −1 dBFS is the safety net: the output is delayed by 1 ms, so each peak is known before it leaves, and the gain recovers over about 60 ms. Peaks never clip. A six-track groove at 138 BPM now plays at −11.5 dBFS RMS, up from −19.4 dBFS, with peaks at −1.7 dBFS. About 8% of its samples touch the knee, and the limiter never acts. Before this change, the old clipper flattened anything over −2.7 dBFS at a slope of 1/8. Six tracks retriggered every 60 ms, as in the Bluetooth stress tests, ran 8 dB louder than a groove and pushed into that clipper. That gap is now 6 dB, the natural difference of hitting every track 16 times a second. Before and after: the same groove, plain and shuffled.

The master spring uses four dispersive all-pass stages and two damped, coupled delays. The wet path runs at 12 kHz and takes about 2.3 KiB of state. In performance view, the leftmost pad in the second row redraws the selected track's balance, from all dry to all wet. Hold Shift with that pad to redraw the shared tank lengths, feedback, damping, dispersion, and input drive from six tank families. The tank draw keeps every track's balance. Controls are smoothed while the tank continues to ring. This compiler emits a hardware divide for every signed constant division, even by 256. The tank and mixer use shifts and multiplies instead. That halved render time on the Pocket: with Bluetooth streaming, about 0.10 ms per 1 ms block at idle and 0.16 ms with all six tracks retriggered every 60 ms, down from 0.19 ms and 0.24 ms. Patch generation runs in eight-sample slices, and with Bluetooth only when the next audio block is more than 0.35 ms away. The soft clipper and kick ramps no longer divide per sample. Earlier joint-randomizer auditions, [Parker spring-dispersion reference](https://research.spa.aalto.fi/publications/papers/jasp-spring/).

Amalthea's Circuits informed the contact, clipping and sag on track 5. Mekanos informed the use of distinct synthesis paths and bounded recipe draws. References for the individual voices include [Plaits' kick](https://github.com/pichenettes/eurorack/blob/master/plaits/dsp/drums/synthetic_bass_drum.h), [Plaits' snare](https://github.com/pichenettes/eurorack/blob/master/plaits/dsp/drums/synthetic_snare_drum.h), [Plaits' hi-hat](https://github.com/pichenettes/eurorack/blob/master/plaits/dsp/drums/hi_hat.h), [Hard Dance Synthesis Engine](https://github.com/igoingtodevx/hard-dance-engine), and [modal cymbal synthesis research](https://www.dafx.de/paper-archive/2019/DAFx2019_paper_48.pdf).

## Stereo output and the platform core

Stereo and the Bluetooth changes are in the SMC Pad platform core, open-smc-pad-pocket with `platform/open-smc-pad-pocket.patch` applied. They apply only to builds with `SMCPAD_DRUM_USB` or `SMCPAD_DRUM_BT`.

- USB audio is an eight-channel, 24 kHz, 16-bit stream, 384 bytes a packet (`SMCPAD_AUDIO_CHANNELS` in `tusb_config.h`). In the BR25 USB driver the isochronous IN endpoint has a 384-byte transmit buffer of its own, and bulk endpoints keep 64 bytes. MaxP stays 0xFF: the count register sets the packet length, as in the vendor SDK's 192 kHz microphone, which also sends 384 bytes.
- The audio interfaces come first in the USB configuration (audio control 0, streaming 1, then the CDC console and MIDI). Linux before about 5.x, such as the 4.9 kernel on Amalthea's Brick, keeps one Audio Control interface per card, the first it meets, and with MIDI's first it dropped the audio stream. The console therefore moved from `/dev/cu.usbmodem00011` to `/dev/cu.usbmodem00013` on a Mac; `flash-pocket-drums.sh` finds either.
- `smcpad_audio_write()` takes frames of `SMCPAD_USB_AUDIO_CHANNELS` (8) samples: the mix's left and right, then the six tracks. `smcpad_a2dp_write()` takes interleaved left and right frames.
- Bluetooth sends real stereo. Conversion from 24 kHz to 44.1 kHz uses Catmull-Rom cubic interpolation instead of linear. It is flat to 5 kHz and 3.3 dB down at 10 kHz, against 5.3 dB for linear, with far smaller images.
- The SBC bitpool is 48, up from 35, at about 300 kbit/s. Six 109-byte frames fill the stack's 654-byte packet. At 53, only five fit and the queue overflowed.
- The radio takes frames about 1% slower than the Pocket's clock. The sketch skips a block while 18 frames (52 ms) are waiting, so audio follows the radio and no frames are dropped. `smcpad_a2dp_queued()` reports the queue level.
- The Bluetooth build runs at 192 MHz, up from 96 MHz. That is the highest clock the AC696N SDK uses on this chip. Busy-wait loops scale from the configured clock, so pad scanning keeps its timing. With six tracks retriggered every 60 ms, render takes about 0.12–0.19 ms per 1 ms block and Bluetooth output about 0.39 ms. At 96 MHz stereo needed just over 1 ms per block and fell behind real time. Battery use rises with the clock.
- The stack could settle into asking for audio as soon as one SBC frame was ready. Every packet then carried one frame, the queue never built a cushion, and each hiccup underran, about three times a second. Whether a given image settled there depended on its startup timing, so unrelated firmware changes could switch it on or off. Changing a single static array in the drum engine was enough. The encoder now sends a full packet of six frames only while six more stay queued behind it, unless its oldest frame has waited 40 ms. The queue holds about 12 frames, 35 ms. Measured with the Edifier: 0 underruns from the first window after a flash, idle and with temporary kits, mixes and envelopes toggling under six-track hits every 60 ms. The worst gap between audio blocks fell from 14–19 ms to 2.4 ms.
- The Bluetooth stack allocates from a heap of about 20 KiB. When that ran short, the Pocket restarted every minute or so while paging the speaker, without a crash record. Queue slots of 128 bytes, down from 512, keep the heap clear: an SBC frame is 109 bytes. When the eight-channel USB stream's buffers took about 1.5 KiB more, the Pocket restarted again at each connection attempt, every 80 seconds; the 128-byte slots gave back 3 KiB. `bt?` reports four more fields: packet capacity, frames per packet, peak queue depth since the last query, and frame size.

The console commands `mix+` and `mix-` hold and release the mix pad, with its envelopes. `fx+`, `fx-` and `rnd` hold the temporary kit, release it, and redraw all six tracks. `tap` acts as one Shift plus Play tap and prints the tempo. `ks1`–`ks8` save a kit slot and `kl1`–`kl8` load one; `p` and `s` in place of `k` do the same for patterns and sessions. `sl?` prints the saved slots as bit masks, `sl!` empties every slot, `pt?` prints the patterns, and `pt!` draws random ones.

## ZX flavour

`POCKET_DRUM_ENGINE=zx` builds `Zx.c` in place of `Strike.c`, into `build/zx`, as `12-step-program-zx-build-N.bin`. The sequencer, gestures and slot store are the tank flavour's.

Each track has its own emulated AY-3-8912 voice at 1.7734 MHz, with its own noise generator and envelope. The 16 envelope shapes follow the chip, and levels use ayumi's DAC table. Edges are band-limited with a 16-tap, 32-phase step kernel at 24 kHz; aliases below 10 kHz stay 60 to 80 dB under the tone. A tone above the output's Nyquist sounds at 5/8 of its level, as Game_Music_Emu does. Instruments step at 20 ms tracker frames, or 10 and 5 ms for fast effects. Some draws use 48K beeper colours instead: duty, linear volume and a period grid. `make-zx-tables.py` writes `ZxTables.generated.h`, and the kernel and DAC table sit in RAM.

Tracks 1 to 4 draw percussive recipes. Tracks 5 and 6 are bass and lead. A scale and root are drawn at boot, and again from the first pad press if no melodic note has played yet. Each new melodic pattern is one 12-note motif in that scale, length 12, with Euclidean suggested steps. Steps can be toggled but never re-pitched, so the generator scores motifs over random subsets of their steps and keeps the best of 24.

Hold Shift and Mute together in performance view for the pitch rows (ZX and SID, not the tank). The top row moves the selected melodic track (5 or 6) by octaves, and stays dark for a drum track. The second row moves the whole composition by semitones: both melodic tracks and the toms tuned to the scale. Pads 1 to 4 are -2, -1, +1 and +2, and both middle pads are lit for as drawn; as on the pan row, the middle pads together, or one held and the other tapped, go back to it. Both offsets are saved with the session; records from before them play as drawn. Shift with a latched mute keeps the plain Shift actions on these pads. The AY has no tone below A0, so a bass note that would go lower comes up an octave; the bass at -2 octaves mostly sounds as at -1. Offsets apply from the next note. On stop, every melodic note still sounding goes into its release, which ends it in under 150 ms; before, a note with a hold lock could ring for up to 10 s.

A ping-pong echo synced to the tempo replaces the spring. It runs two lines, one per side, each feeding the other, so repeats alternate left and right and each is fed back and darkened again. A track panned to one side sends its first repeat to the other; a centred track sends it to the side the echo draw picked (saved with the sound, left in sounds from before the ping-pong). The two lines fit in the 4 KB the one line used by running at 6 kHz instead of 12, so the longest delay stays at 170 ms (a sixteenth down to 88 BPM). Two 12 kHz lines of half length would stop at 85 ms, and one line with two taps needs twice the delay. The echo's bandwidth is 3 kHz, below the darkening it already had at most settings. The master is a soft knee followed by a one-block look-ahead limiter with a ceiling of 29000.

Each flavour is a firmware of its own, with its own build number (`pocket-drums/build-number` for tank, `build-number-zx` for ZX) and its own slots. Tank's store stays in the user flash at 0x77000 to 0x7CFFF. ZX's is in the top of the application area, 0x6B000 to 0x70FFF, with its own header magic. The flavours to come take the 24 KB below, from the top down (SID at 0x65000). The platform allows 0x59000 to 0x71000 there and reads it raw over SPI0, since the SFC descrambles mapped reads below the VM. DFU erases only the sectors an image covers, so the build refuses an image that reaches 0x59000. ZX starts with no kits and never reads the VM.

ZX build 1 kept its data in tank's store. At its first start, ZX build 2 moves the session that build 1 saved into slot 8 to ZX session 1 (record, patterns, variants and sound). It then rewrites tank's groups 1 and 2 without slot 8 and without keys 64 to 79. A state record in ZX's store makes each step repeatable after a power cut, and once it reads done, ZX never looks at tank's store again.

Within ZX's store, a kit keeps tank's 96-byte record format, and the ZX sound is a separate record under keys 64 to 71 (kit slots) and 72 to 79 (session slots), tied to its kit by a checksum.

Only dark scales are drawn: Phrygian, harmonic minor, aeolian, Phrygian dominant, Locrian, the In scale, half-whole diminished, minor pentatonic and Hungarian minor. Major pentatonic, ionian, Mixolydian, Lydian and Dorian are never drawn. They keep their places in the table, so a sound saved in one by build 1 still loads, but it plays in a dark scale instead (Dorian, ionian and Lydian as aeolian, Mixolydian as Phrygian, major pentatonic as minor pentatonic); the motif is in degrees, so it keeps its shape. No motif stands on a major third or sixth (a cell's first note, the middle anchor, the last note), spells a major triad within a cell or puts a major third between bass and lead at a cell start. Arpeggio chords built on a scale degree lower a major third or seventh by a semitone, so every chord is minor or diminished. Motif scoring rewards semitone steps, one or two tritones, falling lines and closing onto the root by a semitone; it penalises trills, lines of fewer than five notes and leaps past an octave. The pitch rows' transpose moves the root only: the scale, motif and chords stay as they are.

`tools/zx-render.cpp` renders families and grooves on the host with the real sequencer, and `tools/zx-check.c` checks aliasing, envelope shapes and motifs. Build them as in their header comments.

## SID flavour

`POCKET_DRUM_ENGINE=sid` builds `Sid.c` in place of `Strike.c`, into `build/sid`, as `12-step-program-sid-build-N.bin`, with its own build number in `build-number-sid`. The sequencer, gestures and melodic mechanics are ZX's: tracks 1 to 4 are percussion, tracks 5 and 6 a bass and a lead, a scale and root drawn at boot (and again from the first pad press), and one 12-note motif per melodic pattern whose steps can be toggled but never re-pitched.

Each track has its own voice in the manner of the MOS 6581/8580 at 24 kHz. A 32-bit phase accumulator gives the chip's 12-bit triangle, sawtooth, pulse (12-bit width) and the 23-bit noise LFSR, clocked and tapped as the chip does; combined waves AND the selected outputs. A hidden second oscillator per voice drives ring modulation and hard sync. Wraps, pulse edges, sync resets and ring flips are band-limited with a two-sample polyBLEP. The ADSR uses the chip's rate table and its piecewise-exponential decay, stepped per millisecond and interpolated per sample. Each voice has a Chamberlin state-variable filter in Q15 (low, band, high pass and notch), run twice per sample, with either reSID's measured 6581 cutoff curve, an input soft knee and a signal-dependent cutoff, or the 8580's linear curve. `make-sid-tables.py` writes `SidTables.generated.h`, and `renderVoice` sits in RAM.

Instruments are tracker instruments, as GoatTracker's: a wavetable of up to 8 rows (waveform byte and note, absolute, in semitones or in scale degrees) stepping at 50 Hz or multispeed, a pulse-width sweep, a filter glide, slides, bends, glides and delayed vibrato. Only dark scales are drawn (14): Phrygian, aeolian, harmonic minor, Phrygian dominant, In, Hungarian minor, Neapolitan minor, Locrian, hirajoshi, both octatonics, iwato, double harmonic and Persian. Whole tone, drawn rarely by build 1, is never drawn; a kit saved in it loads as Phrygian. No motif ends on a major third, under its suggested steps or any of the eight test subsets, or puts one on a step that can fall strong (every third and fourth step); none spells the tonic's major triad, other major triads are penalised, and so is a major third between bass and lead. Arpeggio chords are minor or diminished only, and tuned drums move with the transpose. The bass draws pedal, Jaws, tritone, lament and Carpenter templates; the lead call and answer, sequences, ostinatos, orbits and diminished runs. Each motif is scored under its suggested steps and 8 other subsets of them, with a cap on colour notes, weight on strong steps and rules against clashes with the bass. The echo and master are ZX's.

SID's store is its own: 0x65000 to 0x6AFFF, magic "12SD", 64 keys. It never reads the VM, tank's store or ZX's, and starts with no slots. A kit is SID's own 84-byte record (first byte 0x53) holding the scale, root, families, levels, pans, sends, seeds, motifs and echo, so there is no separate sound record. `ver` prints "12-Step Program SID build N, scale S root R".

Step locks act as in tank: drive and crush are tank's per-hit stage (drive x2, x4 or x8 into the soft knee with tank's makeups; crush dropping 8, 10 or 12 bits with a 1-, 2- or 3-sample hold), applied to the track after its voice and before its level. A hold freezes the envelope after the attack and lets it die away 60 dB over about 0.4, 1 or 2.5 s, faster if the note releases first. Build 1's hold froze the level for good, so a held note hung after Stop. Stop now also closes every gate, ends every hold and caps releases at rate 8 (`pocket_drums_release_notes`, which in SID covers the drums too).

The pitch rows (Shift and Mute held) are ZX's, described above, with the same code. In SID the transpose moves the melodic tracks and the drums tuned to the scale (some snares, toms, bells, sync and drip sounds). Melodic notes have no floor to fold at.

`tools/sid-render.cpp` renders families, grooves and a kit round trip on the host with the real sequencer, and `tools/sid-check.c` checks aliasing, filter response, envelope timing, motif colour and family loudness (`loud`). `research/sid/engine.md` records the design and measurements.

## Flashing

With the Pocket connected over USB, run `./flash-pocket-drums.sh` from the project root to install the Bluetooth, USB audio and MIDI image. Pass `usb` for the USB-only image, or a path to another `.bin`. The script asks the running firmware into the bootloader and writes the image over DFU. It then waits for 12-Step Program to come back. An interrupted transfer leaves the Pocket in the bootloader, so run it again. It needs `dfu-util`.

## Building

Build the core with the local JieLi Docker toolchain, then link the sketch from the project root.

The SMC Pad platform and toolchain stay in open-smc-pad-pocket with `platform/open-smc-pad-pocket.patch` applied. Set `SMCPAD_REPO` to use another checkout. Run the commands below from that repository's parent folder for the core, then run `build-pocket-drums.sh` from this project's root.

```sh
SMCPAD_DRUM_USB=1 SMCPAD_ARDUINO=1 SMCPAD_TINYUSB=1 TEXT_BASE=0x1E08120 \
  open-smc-pad-pocket/fw/build.sh
./build-pocket-drums.sh
```

Build the combined Bluetooth and USB image with the reference Bluetooth stack from the `sdk/AC696N_SDK_V1.7.0` submodule.

```sh
SMCPAD_DRUM_USB=1 SMCPAD_DRUM_BT=1 SMCPAD_DRUM_BT_FULL_STACK=1 \
  SMCPAD_ARDUINO=1 SMCPAD_TINYUSB=1 TEXT_BASE=0x1E08120 open-smc-pad-pocket/fw/build.sh
SMCPAD_DRUM_BT=1 ./build-pocket-drums.sh
```

The console accepts `bt AABBCCDDEEFF` to enroll a receiver and `bt?` for diagnostics. The final two diagnostic fields report whether the speaker record was stored and how many direct page attempts were made this boot.

The console command `aud+` starts audio timing and `aud?` prints the results and stops timing. The timing fields are in microseconds, apart from the block, late-gap and preparation counts. The spring tank runs from RAM on BR25, and patch generation runs in short slices during playback.

Set `POCKET_DRUM_ENGINE=crushed` on the sketch build to include the audition's short delays, heavier wavefolder, crusher and expanded recipe bank. Artifacts for this profile go in `build/crushed`.

Set `POCKET_DRUM_ENGINE=fm` on the sketch build to compile the previous Bigorna-based engine into `build/legacy`. That Bluetooth variant prerenders and caches its hits. The USB-only FM variant renders its hits live.

In the earlier FM tests, the cached build delivered 343.93 SBC frames per second to the Bluetooth stack over a 22.1-second Edifier test with six voices retriggered every 125 ms. The original live FM renderer delivered about 162 frames per second under the same load.

The Bluetooth audio clock catches up after brief radio stalls, with up to 16 ms of backlog.

Bluetooth now starts on boot. Once a speaker opens an audio channel, the Pocket saves its address in the SDK's persistent storage. Later boots and dropped links page that address directly. The retry delay backs off when the speaker is off, out of range, or busy. First-time enrollment still requires the speaker to be in pairing mode.

A software reboot, including entry into USB DFU, stops Bluetooth audio and uses the SDK's transmitter shutdown command before resetting. The Pocket waits briefly for the radio to release the link. The console's `bt^` command reports the release and performs a normal software reboot. Two consecutive tests with the Edifier left on confirmed link release and automatic streaming after about 5.5 seconds, using the saved address on the first attempt. Abrupt power loss relies on the speaker releasing the previous link and the Pocket retrying after startup.

With no speaker saved, the Pocket runs an inquiry and pages the first device that answers with the audio/video major class and the rendering or audio service bit: speakers and headphones, never phones or computers. While a saved speaker does not answer, every third retry is such an inquiry, so a new speaker in pairing mode replaces it. The address is saved once the audio channel opens.
