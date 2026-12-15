# Pocket Drums

Six percussion tracks share a 138 BPM clock. Each track has its own pattern, length (1–12 steps), clock division and patch. Each track has one voice, so all six can sound together.

| Physical pads | Performance view | Step view |
|---|---|---|
| Top row | Sound, length, clock division, hold to shuffle | Steps 1–4 |
| Second row, leftmost | Selected track spring balance | Step 5 |
| Second row, second from left | Hold to gate the tracks rhythmically | Step 6 |
| Second row, second from right | Hold for temporary track levels, pans and envelopes | Step 7 |
| Second row, rightmost | Hold for temporary sounds on all six tracks | Step 8 |
| Third row, leftmost | Tap for pattern slots, Shift + tap for session slots | Step 9 |
| Third row, second from left | Tap for kit slots | Step 10 |
| Third row, second from right | Mute: tap to latch, or hold | Step 11 |
| Third row, right | Play or stop | Step 12 |
| Bottom row, left three | Select tracks 1–3 | Select tracks 1–3 |
| Bottom-right | Tap to open Step view | Tap to return to performance view |

Hold bottom-right Shift for secondary functions. The current view stays visible. In performance view, pads with secondary functions change color. In step view, Shift shows the selected track's loop: its steps in a dim track color and the last step white. Shift plus a step pad ends the loop on that step. Steps past the end are kept and play again when the loop is lengthened. No performance-view function works in step view. In performance view, Shift plus the second row's leftmost pad redraws the shared spring settings. Shift plus the length pad, second from left in the top row, gives every track a new length at once, each scaled as with the plain tap. Shift plus the clock division pad, third from left, gives every track a new division at once, never the one it had. Shift plus Play taps the tempo in performance view: two taps set it, and later taps average the last three intervals. A pause of over two seconds, or a tap far off the beat, starts a new count. Play flashes on each tap and pulses on every beat. Tempos run from 30 to 300 BPM, and the Pocket starts at 138. The bottom track pads select tracks 4–6 while Shift is held. A chord or a long hold leaves the view where it is.

Sound randomization auditions the newly generated patch. Length randomization scales enabled steps to the nearest position in the new loop. Hits that land on the same step merge, and a nonempty pattern always retains a hit. Out-of-range pads are dark and disabled. A white pad marks the playhead in the step editor. In performance view, Play is dim red when stopped and softly pulses green when running. The step editor uses that pad for step 12.

In performance view, hold a track pad to open that track's mixer; hold Shift as well for tracks 4–6. The top row sets the level in quarters: the first pad is 25%, the second 50%, the third 75% and the fourth full. The lit pads show it as a bar. The second row sets the pan. Its outer pads are hard left and hard right, and the inner pads are halfway to their side. The lit pad shows the position, and both inner pads light for the centre. To centre a track, press both inner pads together, or hold one and tap the other. The mixer opens after 0.2 s, or at once when a level or pan pad is pressed. Releasing the track pad closes it. Levels and pans glide over about 8 ms. Kits and sessions save them. Kits saved before this load at full level, centred.

In performance view, the pad left of Play opens mute mode. Tap it to latch mute mode, and tap again to leave. Or hold it to stay in mute mode only while held. In mute mode the track pads mute and unmute tracks 1–3, or tracks 4–6 while Shift is held. A muted track stays muted after you leave mute mode, until you unmute it. In mute mode, playing tracks show at full brightness. In every view, a muted track glows dim white. If the muted track is also the selected track, its pad glows a little brighter and alternates between white and a lowered version of the track's color.

The Pocket keeps eight kits, eight patterns and eight sessions. They survive power cycles and firmware updates. A kit holds each track's sound, spring balance, level and pan, and the shared spring settings. A pattern holds each track's steps, length and clock division. A session holds a kit, a pattern, the tempo, the mutes and the selected track. The temporary mix and temporary sounds are not saved.

Tap the third row's second pad from the left to open the kit slots, and tap it again to close them. Tap the third row's leftmost pad to open the pattern slots. Hold Shift and tap it to open the session slots. Tap it the same way again to close them, or the other way to switch. Both pads glow dim while closed, like Mute, and bright while open: cyan for kits, lime for patterns, violet for sessions. While slots are open, the top two rows are slots 1–8. Hold a slot for 0.6 s to save to it; it flashes white. Tap a slot to load it. Empty slots are faint, saved slots dim, and the slot last saved or loaded is bright. Track pads, Mute, Play and Shift work as usual, and Step view shows steps. Saving does not interrupt the audio: 300 saves in a row each took at most 2.3 ms.

A loaded pattern takes effect at once. Each running track keeps its place, wrapped into the new length. A loaded kit rebuilds only the tracks whose sound differs. Each plays its previous sound until its new one is ready, up to about 2.5 seconds for all six. The spring settings glide to the saved ones.

Hold the second pad from the left in the second row to gate the tracks. While it is held, the tracks with steps are muted and opened rhythmically, in time with the clock. Slices last a sixteenth, an eighth or a beat and never cross a beat. Each slice keeps at least one track playing and, with two or more tracks, silences at least one. Each hold draws a new feel, from all sixteenths to a broken mix up to quarter notes, and how often the tracks are open, from 40 to 65 percent. Gated tracks go dark on the track pads. On release, every track plays as before, and the gate leaves your mutes alone. Tracks you have muted stay muted, and the gate does not use them. The Mute pad is dim amber at the same level as stopped Play, bright orange when latched and pale yellow while held. Mutes silence sequencer and MIDI hits and keep the patterns running.

In performance view, hold the rightmost pad in the second row to use a temporary kit on incoming hits. Releasing it restores the saved tones without changing their patches, draw history, or patterns. After each release the Pocket prepares the next kit in the background, about 2.5 seconds for all six tracks. Each hold draws one flavour for the whole kit, so the treatments belong together:

- **Warm:** a rounded top and gentle saturation, sometimes a semitone down.
- **Tight:** the hits are shortened after 8–25 ms, with a little drive.
- **Dark:** a two-pole low-pass at 1.2–2.6 kHz, one to three semitones down.
- **Bright:** a high-pass at 180–650 Hz, one or two semitones up. The kick keeps its body.
- **Driven:** saturation like a hot mixer channel, with a soft top.
- **Sampler:** 12-bit quantization with a soft top and a one-semitone retune.

Pitch never moves more than three semitones down or two up. Saturation and filtering are level-matched, so a treated track stays within about 3 dB of the untreated one, and the hat within about 5 dB. The hat's filters sit three times higher than the other tracks'. Half the kits leave one track untouched. One kit in four gives one track other than the kick a single quieter repeat a 1/32 note later. Nothing plays backwards, and there is no ring modulation, micro-looping or sample-rate reduction. A track whose next temporary sound is not ready yet plays its saved sound during a hold. A new tempo prepares a new kit, so the repeat stays on the grid.

Temporary sounds are stored at four bits per frame. Each block of 32 frames picks one of four predictors and a step size, whichever decodes with the least error. Compared with the earlier plain block scaling, the signal-to-noise ratio rose from 22 to 46 dB on kicks and by 4–7 dB on the other tracks, in the same RAM.

The treatments are rendered into the temporary sounds while they are prepared, so a hold costs no more to play than the saved kit. Rendering them at playback cost three times the normal mix time per audio block and caused dropouts on Bluetooth. [Hear eight consecutive holds after the saved kit](build/pocket-fx-variety.wav).

Hold the second pad from the right in the second row to give each track a temporary level and pan. Each hold drops one or two tracks below −25 dB, pulls one or two back to between −16 and −9 dB, pushes one forward by 4–6 dB, and moves the rest between −5 and +2 dB. Pans favour the sides, with at least one track hard left and one hard right. Each hold draws a new mix. The drawn levels scale each track's own level from its mixer, and on release every track returns to its own level and pan. Tracks that are not sounding take the new mix at once. Sounding tracks glide to it in about 8 ms, and every track returns to normal on release. Earlier versions glided slowly enough that the next hit often played at the old level, so changes were hard to hear. The master spring is shared, so its return stays centred. [Hear four holds](build/pocket-mix-shuffle.wav) (stereo).

The performance shuffle blends a shuffle with drum fills. It phrases with the longest programmed loop, called the bar here; with polymeters, the other loops cycle against it. Each pass of the bar splits into a new grouping of two-, three- and four-step groups, such as 3+3+2, 2+3+2+3 or 4+3. At each group start the tracks trade material: each programmed track plays another's steps, wrapped within that track's loop. Some tracks chop the material inside groups of two to four of the donor's steps, rotated or reversed. Tracks keep their sounds, loop lengths, clock divisions and playhead positions.

Most passes end in an event on the bar's grid, in its last group or last two:

- **Build:** the tracks other than the hat get denser toward the end of the bar.
- **Cascade:** one track per step moves around the kit, like a run down the toms.
- **Unison:** everything hits together on its own grouping of the window, with one track answering in between.
- **Break:** everything stops but one track, sometimes with a pickup into the next bar.

After an event the next bar lands on its first step with the kick and a crash on the impact track, or on the plate. One landing in three adds a single flam to the crash. The shuffle never ratchets: apart from that flam, no track hits twice within a 32nd note. Each hold draws its own sequence, and in 300 test holds no shuffled bar repeated. Release the top-right pad to restore normal playback on the next step. With one programmed track, the shuffle chops that track's material. Hear the shuffle in [a 4/4 groove](build/pocket-shuffle-fills-44.wav) and in [a 7-against-5-against-12 polymeter](build/pocket-shuffle-fills-poly.wav): four bars plain, four shuffled, four plain and four shuffled with another draw.

The same hold gives every track a temporary envelope, drawn with a new seed each time. Its duration is what changes most. A quarter of holds are gentle, over a third clear and the rest bold. Each deals the tracks into roles:
- **Cut short:** one to three tracks hold briefly, then close. A bold hold chokes them after 4–14 ms with a 4–12 ms time constant. The kick keeps at least 15 ms, enough for its thump.
- **Sustained:** one or two tracks have their tail lifted until it sits at a drawn level under the strike, then ring there. Bold holds sustain them 3.5–8 dB under the strike, and a sustained kick stays near its strike level for about 140 ms. The lift only grows while the tail is under that level, so the gain never pumps within a low drum's cycle.
- **Release:** once the stored sound falls to about −46 dBFS, the sustain releases over 3–43 ms. That stays above the 8-bit clip's noise floor at about −54 dBFS, so its hiss is barely raised. The sustain can last only as long as the stored sound, about 120–200 ms for most sounds.
- **The rest:** gentle and clear holds close one more track a little early and nudge the others either way. Bold holds give the rest clear-strength shapes, so nothing plays as stored.
- **Attack:** about a third of hits fade in, for at most 4 ms, so every hit still starts at once.

Measured 20 dB under the peak over 600 holds, 25% of hits come out under 0.8 times their stored length and 20% over 1.25 times. 53% of holds have a track under half or over twice its length, and peaks rise at most 1.4 dB. On release, new hits play as stored, and hits already ringing finish their shape. The envelopes also shape the temporary kit. Holding the mix pad takes render to about 0.27 ms per 1 ms block, against 0.12 ms without. [Hear alternating plain and envelope bars](build/pocket-envelopes.wav), each envelope pass with a new seed.

USB-C carries one 24 kHz, 16-bit stream of eight channels. Select **Pocket Drums Audio** as a recording input. USB MIDI channel 1 notes 36–41 audition the six tracks. MIDI Start and Stop also control the sequencer.

- **Channels 1–2, the stereo mix**, exactly as Bluetooth plays it: master spring, soft knee and limiter included. Tracks stay centred unless the mix pad is held.
- **Channels 3–8, tracks 1–6**, one mono track each. Each is taken after its level, edits and temporary envelope, before its pan, its spring send and the master spring, so it is dry. Each gets the mix's own makeup gain and soft knee, so the six together are about as loud as the mix (2 dB louder summed, as the mix's knee and limiter work on the sum), and each peaks under −2 dBFS. They are sample-aligned with the mix. A muted track is silent on its channel.
- **Pans as MIDI CC 10.** While the stream runs, each track's pan goes out on MIDI channels 1 to 6, so a host mixing the separate tracks can place them as the Pocket does: 0 hard left, 64 centre, 127 hard right. They are sent when the stream starts, whenever a pan changes (the temporary mix's too), and again every 4 seconds.
- The channels are named Mix L, Mix R and Track 1 to Track 6 in the USB descriptor, and have no speaker positions.
- Amalthea's LIFEBLOOD (build 205 on) reads this layout: the mix pair first, then the tracks.

With the tracks on, render takes about 0.13 ms per 1 ms block, against 0.12 ms without, and 0.33 ms with the mix pad and temporary kit held. The USB descriptor changed, so a Mac may ask once to allow the accessory again.

## Sound engine

| Track | Synthesis | Recipe families |
|---|---|---|
| 1 · Kick | Downward pitch transient, low body, separate beater and recipe-dependent phase-locked drive | 8 |
| 2 · Snare | Two membrane modes, clocked wires and a light FM-driven spring return | 6 |
| 3 · Metallic hi-hat | Paired pulse networks and a high-passed return from two short FM-driven loops | 6 |
| 4 · Struck metal | Inharmonic FM striking two detuned loops, with a quiet modal body | 6 |
| 5 · Industrial noise | Clocked noise or bit patterns in a driven, sagging feedback loop coupled to the FM strike | 6 |
| 6 · Mechanical impacts | One or more contact strikes with a damped FM-driven spring response | 6 |

A sound draw redraws parameters within its recipe and cycles through each track's recipe bank in a shuffled order without repeats inside a pass. The Pocket synthesizes each patch in small chunks and keeps the hit in RAM for retriggers. Every track except the kick generates at 24 kHz. Each clip keeps its first 100 ms at 24 kHz. The tail is low-passed and stored at 12 kHz, so clips last 380 ms in the same RAM. The kick has almost nothing above 6 kHz, so it keeps a full 480 ms clip at 12 kHz. Before this change, five tracks rendered at 12 kHz and were linearly interpolated, which removed everything above 6 kHz and rolled off from about 2 kHz. Snares, plates, circuits and impacts now carry 4–9 dB more energy between 5 and 12 kHz. Delay taps and smoothing in the circuit and impact recipes are scaled so the timing stays the same at the higher rate. Voices that changed level at 24 kHz are trimmed back to within about 10% of their earlier loudness. [Before](build/pocket-clarity-before.wav) and [after](build/pocket-clarity-after.wav): one draw of every snare, plate, circuit and impact recipe. [Hear the hybrid kit](build/pocket-ks-fm-kit.wav). [Hear a level-matched A/B of tracks 4–6, previous first in every pair](build/pocket-metal-ab.wav). [Hear the eight kick families](build/pocket-kick-families.wav).

Each hybrid voice uses two damped fractional-delay Karplus–Strong loops. A short inharmonic phase-modulated strike excites the loops, and their differential return modulates the carrier during the strike. [Karplus–Strong reference](https://theory.stanford.edu/~blynn/sound/karplusstrong.html), [Chowning's FM paper](https://people.ece.cornell.edu/land/courses/ece4760/Math/GCC644/FM_synth/Chowning.pdf).

The `POCKET_SHORT_DELAYS=1` audition adds two short feedback taps to each voice during patch generation. The kick sends only the beater to the delay. [Six voices, delay off then on](build/pattern-auditions/04-short-delay-voices-ab.wav), [same breakbeat, delay off then on](build/pattern-auditions/05-short-delay-breakbeat-ab.wav).

The wavefold audition compares three builds with the same short delays. `POCKET_WAVEFOLD=0` is the reference, `1` enables envelope-controlled folding, and `2` adds an offset second stage and folds the coupled string return back into the FM excitation. [Individual voices](build/pattern-auditions/06-wavefolder-voices-abc.wav), [same breakbeat](build/pattern-auditions/07-wavefolder-breakbeat-abc.wav), [Buchla 259 wavefolder research](https://www.dafx.de/paper-archive/details/zmNQ8s5sZVhM_ObMB_D8tg).

The 174 BPM audition uses heavy folding (`POCKET_WAVEFOLD=3`) in all three renders. `POCKET_DIGITAL_DRIVE=1` adds asymmetric drive and moderate decimation and quantization. `2` uses a slower sample-hold clock, coarser quantization and more drive. Processing runs during patch generation and uses separate profiles for the kick's upper layer, the hat's source before its high-pass stage, and the metallic returns. [Reference](build/pattern-auditions/11-174bpm-heavy-fold.wav), [driven](build/pattern-auditions/12-174bpm-driven.wav), [crushed](build/pattern-auditions/13-174bpm-crushed.wav), [individual voices](build/pattern-auditions/14-crusher-voices-abc.wav).

The expanded audition bank combines heavy folding and the crushed profile with `POCKET_RECIPE_BANK=1`. Each base recipe has four material treatments, giving the kick 32 combinations and each other voice 24. Treatments can change the strike pattern, damping, tuning and crusher clock together. The draw visits all combinations before repeating one. [Individual recipe examples](build/pattern-auditions/15-recipe-bank-voices.wav), [174 BPM break](build/pattern-auditions/16-recipe-break-174bpm.wav), [186 BPM break](build/pattern-auditions/17-recipe-break-186bpm.wav). References for the collision and register-based treatments include [STK Shakers](https://github.com/thestk/stk/blob/master/src/Shakers.cpp) and [Furnace PowerNoise](https://github.com/tildearrow/furnace/blob/master/doc/4-instrument/powernoise.md).

Six of the kick draws use dedicated synthesis paths. Three use a fast downward pitch sweep, a separate short beater and a low body in the 909 tradition. Three use a longer body with a protected sub and a separate distorted midrange. [Six solo kicks](build/pattern-auditions/18-909-and-gabber-kicks.wav), [174 BPM break with only the kick changing halfway](build/pattern-auditions/19-kick-switch-174bpm.wav).

The researched material treatments use bounded, correlated pitch and decay draws, independent FM and amplitude envelopes, collision bursts in selected hats and snares, and a strike-position comb with dispersive, coupled strings on plate and impact recipes. Circuit recipes switch between long and short LFSRs, slope modulation, and a stick-slip exciter. [Material examples](build/pattern-auditions/20-research-materials.wav). [Dead Man’s Catch](https://github.com/timchurches/Mutated-Mutables/releases), [Felucca](https://github.com/eldontyrellcorp/Mini-Tone), [Rings XY](https://github.com/Lapin/open-xy-rings-xy/blob/main/strings.h), [Furnace PowerNoise](https://github.com/tildearrow/furnace/blob/master/doc/4-instrument/powernoise.md), [Kaos](https://github.com/kwehage/kaos-engine), [Machinedrum-style verification notes](https://github.com/universalsequences/eseq/blob/main/docs/machinedrum.md#9-verification-plan-per-engine-c-harness).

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

The resonator state shares the circuit and impact delay line, so these voices add no RAM. On the Mac, a new voice takes up to about 1.6 times as long to generate as a classic recipe. [Hear each new recipe three times, after two classic recipes per track](build/pocket-new-voices.wav). The expanded crushed bank keeps its 32 kicks and adds the other tracks' resonator voices. References are in [docs/synthesis-research.md](docs/synthesis-research.md).

## Micro-edits

When you randomize a sound, it can also get a micro-edit. About a third of draws get one, or about one in seven for the kick. The edit is applied at playback, so the stored sound is unchanged, and it stays with the sound until the next draw. The boot kit is plain.

- **Ratchet:** the opening repeats two to eight times. Each repeat is shorter, a little higher and a little quieter, and then the full hit plays. This gives drill-style rolls.
- **Rewind:** the hit plays forward to a point 25 to 60% of the way in, then scrubs back to the strike at half to three times speed.
- **Tape stop:** after the attack, playback slows to a halt over 40 to 250 ms.
- **Freeze:** a grain of 16 to 120 samples, taken from the attack or the body, loops into a decaying pitched buzz for 60 to 320 ms.

Edited hits use the same per-hit playback as the temporary kit, and plain hits are unaffected. [Hear two draws of each edit on all six tracks](build/pocket-micro-edits.wav).

## Master spring

The output stage lifts the mix 9 dB above the earlier fixed headroom. A soft knee rounds transients above about −4.7 dBFS and never exceeds 1.5 times the knee. A peak 3 dB over the knee gets about 5% distortion, only for the first milliseconds of a loud hit. A stereo-linked look-ahead limiter at −1 dBFS is the safety net: the output is delayed by 1 ms, so each peak is known before it leaves, and the gain recovers over about 60 ms. Peaks never clip. A six-track groove at 138 BPM now plays at −11.5 dBFS RMS, up from −19.4 dBFS, with peaks at −1.7 dBFS. About 8% of its samples touch the knee, and the limiter never acts. Before this change, the old clipper flattened anything over −2.7 dBFS at a slope of 1/8. Six tracks retriggered every 60 ms, as in the Bluetooth stress tests, ran 8 dB louder than a groove and pushed into that clipper. That gap is now 6 dB, the natural difference of hitting every track 16 times a second. [Before](build/pocket-loudness-before.wav) and [after](build/pocket-loudness-after.wav): the same groove, plain and shuffled.

The master spring uses four dispersive all-pass stages and two damped, coupled delays. The wet path runs at 12 kHz and takes about 2.3 KiB of state. In performance view, the leftmost pad in the second row redraws the selected track's balance, from all dry to all wet. Hold Shift with that pad to redraw the shared tank lengths, feedback, damping, dispersion, and input drive from six tank families. The tank draw keeps every track's balance. Controls are smoothed while the tank continues to ring. This compiler emits a hardware divide for every signed constant division, even by 256. The tank and mixer use shifts and multiplies instead. That halved render time on the Pocket: with Bluetooth streaming, about 0.10 ms per 1 ms block at idle and 0.16 ms with all six tracks retriggered every 60 ms, down from 0.19 ms and 0.24 ms. Patch generation runs in eight-sample slices, and with Bluetooth only when the next audio block is more than 0.35 ms away. The soft clipper and kick ramps no longer divide per sample. [Earlier joint-randomizer auditions](build/pattern-auditions/27-random-spring-wet-only.wav), [Parker spring-dispersion reference](https://research.spa.aalto.fi/publications/papers/jasp-spring/).

Amalthea's Circuits informed the contact, clipping and sag on track 5. Mekanos informed the use of distinct synthesis paths and bounded recipe draws. References for the individual voices include [Plaits' kick](https://github.com/pichenettes/eurorack/blob/master/plaits/dsp/drums/synthetic_bass_drum.h), [Plaits' snare](https://github.com/pichenettes/eurorack/blob/master/plaits/dsp/drums/synthetic_snare_drum.h), [Plaits' hi-hat](https://github.com/pichenettes/eurorack/blob/master/plaits/dsp/drums/hi_hat.h), [Hard Dance Synthesis Engine](https://github.com/igoingtodevx/hard-dance-engine), and [modal cymbal synthesis research](https://www.dafx.de/paper-archive/2019/DAFx2019_paper_48.pdf).

## Stereo output and the platform core

Stereo and the Bluetooth changes are in the SMC Pad platform core, `~/code/smc-pad-pocket-feedback/open-smc-pad-pocket`. They apply only to builds with `SMCPAD_DRUM_USB` or `SMCPAD_DRUM_BT`. The mono core's sources and system files are saved in `platform-backup-mono.tar.gz` in the project root. Those changes are not committed in that repository.

- USB audio is an eight-channel, 24 kHz, 16-bit stream, 384 bytes a packet (`SMCPAD_AUDIO_CHANNELS` in `tusb_config.h`). In the BR25 USB driver the isochronous IN endpoint has a 384-byte transmit buffer of its own, and bulk endpoints keep 64 bytes. MaxP stays 0xFF: the count register sets the packet length, as in the vendor SDK's 192 kHz microphone, which also sends 384 bytes.
- The audio interfaces come first in the USB configuration (audio control 0, streaming 1, then the CDC console and MIDI). Linux before about 5.x, such as the 4.9 kernel on Amalthea's Brick, keeps one Audio Control interface per card, the first it meets, and with MIDI's first it dropped the audio stream. The console therefore moved from `/dev/cu.usbmodem00011` to `/dev/cu.usbmodem00013` on a Mac; `flash-pocket-drums.sh` finds either.
- `smcpad_audio_write()` takes frames of `SMCPAD_USB_AUDIO_CHANNELS` (8) samples: the mix's left and right, then the six tracks. `smcpad_a2dp_write()` takes interleaved left and right frames.
- Bluetooth sends real stereo. Conversion from 24 kHz to 44.1 kHz uses Catmull-Rom cubic interpolation instead of linear. It is flat to 5 kHz and 3.3 dB down at 10 kHz, against 5.3 dB for linear, with far smaller images.
- The SBC bitpool is 48, up from 35, at about 300 kbit/s. Six 109-byte frames fill the stack's 654-byte packet. At 53, only five fit and the queue overflowed.
- The radio takes frames about 1% slower than the Pocket's clock. The sketch skips a block while 18 frames (52 ms) are waiting, so audio follows the radio and no frames are dropped. `smcpad_a2dp_queued()` reports the queue level.
- The Bluetooth build runs at 192 MHz, up from 96 MHz. That is the highest clock the AC696N SDK uses on this chip. Busy-wait loops scale from the configured clock, so pad scanning keeps its timing. With six tracks retriggered every 60 ms, render takes about 0.12–0.19 ms per 1 ms block and Bluetooth output about 0.39 ms. At 96 MHz stereo needed just over 1 ms per block and fell behind real time. Battery use rises with the clock.
- The stack could settle into asking for audio as soon as one SBC frame was ready. Every packet then carried one frame, the queue never built a cushion, and each hiccup underran, about three times a second. Whether a given image settled there depended on its startup timing, so unrelated firmware changes could switch it on or off. Changing a single static array in the drum engine was enough. The encoder now sends a full packet of six frames only while six more stay queued behind it, unless its oldest frame has waited 40 ms. The queue holds about 12 frames, 35 ms. Measured with the Edifier: 0 underruns from the first window after a flash, idle and with temporary kits, mixes and envelopes toggling under six-track hits every 60 ms. The worst gap between audio blocks fell from 14–19 ms to 2.4 ms.
- The Bluetooth stack allocates from a heap of about 20 KiB. When that ran short, the Pocket restarted every minute or so while paging the speaker, without a crash record. Queue slots of 256 bytes, down from 512, keep the heap clear. `bt?` reports four more fields: packet capacity, frames per packet, peak queue depth since the last query, and frame size.

The console commands `mix+` and `mix-` hold and release the mix pad, with its envelopes. `fx+`, `fx-` and `rnd` hold the temporary kit, release it, and redraw all six tracks. `tap` acts as one Shift plus Play tap and prints the tempo. `ks1`–`ks8` save a kit slot and `kl1`–`kl8` load one; `p` and `s` in place of `k` do the same for patterns and sessions. `sl?` prints the saved slots as bit masks, `sl!` empties every slot, `pt?` prints the patterns, and `pt!` draws random ones.

## Flashing

With the Pocket connected over USB, run `./flash-pocket-drums.sh` from the project root to install the Bluetooth, USB audio and MIDI image. Pass `usb` for the USB-only image, or a path to another `.bin`. The script asks the running firmware into the bootloader and writes the image over DFU. It then waits for Pocket Drums to come back. An interrupted transfer leaves the Pocket in the bootloader, so run it again. It needs `dfu-util`.

## Firmware images

- [USB audio and MIDI](build/pocket-drums.bin)
- [Bluetooth audio, USB audio and MIDI](build/bluetooth/pocket-drums.bin)
- [Crushed audition build with spring, Bluetooth and USB](build/crushed/bluetooth/pocket-drums.bin)
- [Previous dedicated percussion voices](build/previous/dedicated/bluetooth/pocket-drums.bin)
- [Previous digital percussion draft](build/previous/digital/bluetooth/pocket-drums.bin)
- [First Pocket percussion draft](build/previous/bluetooth/pocket-drums.bin)
- [Previous cached FM Bluetooth firmware](build/legacy/bluetooth/pocket-drums.bin)
- [Previous Pocket MIDI feedback firmware](~/code/smc-pad-pocket-feedback/firmware/pocket-feedback.bin)

Build the core with the local JieLi Docker toolchain, then link the sketch from the project root.

The SMC Pad platform and toolchain stay in `~/code/smc-pad-pocket-feedback/open-smc-pad-pocket`. Set `SMCPAD_REPO` to use another checkout. Run the commands below from that repository's parent folder for the core, then run `build-pocket-drums.sh` from this project's root.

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
