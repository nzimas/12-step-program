<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/logo/12step-logotype-white.svg">
    <img src="assets/logo/12step-logotype-black.svg" alt="12-Step Program" width="420">
  </picture>
</p>

# 12-Step Program

**Alternative firmware for the M-VAVE SMC-PAD Pocket: a six-track groovebox with its own synthesized sounds, in three
flavours (the Commodore 64's SID chip, the ZX Spectrum's AY chip, and a spring-reverb drum machine), 12 steps per
track, polymeters, and performance pads that reshuffle, gate and remix the beat while you hold them.**

Website and browser installer: <https://nzimas.github.io/12-step-program/>

> [!WARNING]
> Installing 12-Step Program replaces the firmware M-VAVE ships with the SMC-PAD Pocket. It is unofficial, is not
> made, endorsed or supported by M-VAVE, and installing it **may void any warranty that applies to your device**.
> M-VAVE's firmware is not kept on the Pocket. You install it at your own risk; read the [disclaimer](#disclaimer)
> first.

## What it is

The SMC-PAD Pocket is a tiny pad controller with 16 pads. 12-Step Program turns it into a self-contained drum
machine that makes its own sound, over Bluetooth to a speaker or headphones and over USB to a computer.

- **Three flavours**: SID, ZX and Tank, each a firmware of its own with its own sound engine and its own saved
  kits, patterns and sessions. See [Flavours](#flavours).
- **6 tracks**, each synthesized on the Pocket. A tap draws a new sound from the track's bank of recipes, never the
  same twice. In SID and ZX, tracks 5 and 6 are a bass and a lead playing dark melodies.
- **12 steps per track**, each track with its own length (1 to 12 steps) and clock division, so loops of different
  lengths cycle against each other.
- **Performance pads**, held to play: a shuffle with drum fills, a rhythmic gate, a temporary mix with new levels,
  pans and envelopes, and a temporary kit with treated sounds. Let go and the beat comes back as it was.
- **Generators**: a new pattern for every track, or a new phrase for one, in one of several styles, plus per-step
  pans, levels, drive, crush, sends and holds.
- **A spring reverb** (Tank) or **a ping-pong echo** (SID, ZX) on every track, and a master stage that keeps the
  mix loud and clean.
- **8 sessions of 8 patterns each, and 8 kits**, saved on the Pocket.
- **Bluetooth audio** to a speaker or headphones: it pairs by itself.
- **USB audio** with 8 channels (the stereo mix and each track on its own), and USB MIDI.

## Installing

Open <https://nzimas.github.io/12-step-program/install.html> in desktop Chrome, Edge or Opera, connect the Pocket
with a USB cable that carries data, and follow the steps. From M-VAVE's firmware it takes about a minute and one
power cycle. The same page updates a Pocket that already runs 12-Step Program, and switches it to another flavour.

# Manual

## Flavours

12-Step Program comes in three flavours. Each is a firmware of its own: only one fits on the Pocket at a time, and
the installer asks which one you want.

- **SID**: the Commodore 64's sound chip. Tracks 1 to 4 are drums (kick, snare, hi-hat, percussion) made from
  filtered pulse waves, noise, hard sync and ring modulation; track 5 is a bass and track 6 a lead.
- **ZX**: the ZX Spectrum's AY sound chip and its beeper. Tracks 1 to 4 are drums, track 5 a bass and track 6 a
  lead.
- **Tank**: six drum tracks synthesized from struck strings, metal and noise (kick, snare, hi-hat, metal, noise,
  impacts), through a spring-reverb tank.

In SID and ZX, a scale and root note are drawn each time the Pocket starts, always a dark one: Phrygian, harmonic
minor, Locrian, diminished and the like. Every melodic pattern is a 12-note motif in that scale: you choose which
steps play, the notes stay as drawn. A ping-pong echo synced to the tempo takes the place of the spring.

Each flavour keeps its own kits, patterns and sessions. Installing another flavour leaves the others' saved data on
the Pocket, and it is there again when you switch back.

## The pads

The Pocket's 16 pads form a 4 x 4 grid. 12-Step Program has two views: **performance view**, where you play, and
**step view**, where you write the steps. The bottom row works the same in both.

| Pads | Performance view | Step view |
|---|---|---|
| Top row, 1st | New sound for the selected track | Step 1 |
| Top row, 2nd | New length for the selected track | Step 2 |
| Top row, 3rd | New clock division for the selected track | Step 3 |
| Top row, 4th | Hold: shuffle with fills | Step 4 |
| Second row, 1st | New spring balance (Tank) or echo send (SID, ZX) for the selected track | Step 5 |
| Second row, 2nd | Hold: rhythmic gate | Step 6 |
| Second row, 3rd | Hold: temporary mix (levels, pans, envelopes) | Step 7 |
| Second row, 4th | Hold: temporary kit | Step 8 |
| Third row, 1st | Pattern slots (Shift: session slots) | Step 9 |
| Third row, 2nd | Kit slots | Step 10 |
| Third row, 3rd | Mute (with Shift in SID and ZX: pitch rows) | Step 11 |
| Third row, 4th | Play / stop | Step 12 |
| Bottom row, 1st–3rd | Select track 1–3 (Shift: 4–6); hold for the track mixer | Select track 1–3 (Shift: 4–6) |
| Bottom row, 4th | **Shift**; tap to switch views | **Shift**; tap to switch views |

Each track has a colour: 1 red, 2 blue, 3 yellow, 4 violet, 5 green, 6 pink. In Tank they are kick, snare, hi-hat,
metal, noise and impacts; in SID and ZX kick, snare, hi-hat, percussion, bass and lead.
The track pads glow in the colours of tracks 1–3, or 4–6 while Shift is held. The selected track's pad is brightest.

## Starting

Switch the Pocket on. It starts at 138 BPM with every pattern empty and a fresh kit, and in SID and ZX a new scale.
Play is dim red while stopped; tap it and it pulses green on every beat. Patterns, kits and sessions you saved are
still there.

## Step view

Tap **Shift** (bottom-right) to open step view, and tap it again to go back. The top three rows are the selected
track's 12 steps: tap a pad to switch its step on or off. A white pad shows the playhead. Steps past the track's
length are dark.

- **Shift + a step pad** ends the selected track's loop on that step. Steps past the end are kept, and play again
  when the loop gets longer.
- Hold **Shift** to see the loop: its steps in a dim track colour, the last one white.
- Select another track with the bottom row (Shift for tracks 4–6) and keep writing.
- Half-bright steps are generated variations: a late hit half a step after the step, or a step that plays only on
  some bars. Tap them like any other step.

**Hold the track pad** (with Shift for tracks 4–6) and the first seven pads become that track's generators. They
pulse while the track pad is held:

| Pad | While the track pad is held |
|---|---|
| Top row, 1st | A new phrase for this track, in the style of the last pattern drawn. In SID and ZX, on tracks 5 and 6: a new motif |
| Top row, 2nd | New per-step pans |
| Top row, 3rd | New per-step levels |
| Top row, 4th | New per-step drive |
| Second row, 1st | New per-step crush |
| Second row, 2nd | New per-step reverb or echo sends |
| Second row, 3rd | New per-step holds |

Each press draws the next set of values, step by step. Pans and levels stay within the track's own pan and level:
the track sets the ceiling. Drive and crush are off on about a third of the steps. A hold freezes a hit after its
attack and lets it ring out. Patterns and sessions save these per-step values.

## Sounds, lengths and divisions

In performance view the top row's first three pads redraw the selected track:

- **Sound** (1st): a new sound from the track's recipes, played once so you hear it. Each track cycles through its
  recipe bank in a shuffled order before repeating a family. In Tank, about a third of draws add a micro-edit: a
  ratchet, a rewind, a tape stop or a freeze.
- **Length** (2nd): a new loop length from 1 to 12, never the one it had. The steps are scaled to the new length.
- **Clock division** (3rd): a new step rate, never the one it had: 1/32, 1/16 triplet, 1/16, 1/8 triplet, 1/8,
  1/4 triplet or 1/4.

With **Shift**, the sound pad draws a whole new kit, and the length and division pads redraw every track at once.
That is the quickest way to polymeters.

**Shift + the second row's 3rd pad** draws a whole new pattern for every track, in one of the generator's styles.
In SID and ZX the bass and lead get new motifs with it. New material always lands on the beat, wherever the
playhead is.

## Tempo

**Shift + Play** taps the tempo: two taps set it, later taps average the last three. A pause over two seconds starts
a new count. Tempos run from 30 to 300 BPM. USB MIDI Start and Stop also start and stop the Pocket.

## Track mixer

Hold a track pad in performance view (with Shift for tracks 4–6). After a moment the top two rows become its mixer:

- **Top row: level**, in quarters: 25%, 50%, 75%, full.
- **Second row: pan**: hard left, half left, half right, hard right. Press both middle pads together to centre it.

Let go of the track pad to close the mixer. Kits save levels and pans.

## Spring reverb and echo

In Tank, the second row's first pad draws a new spring balance for the selected track, from all dry to all wet.
**Shift +** that pad draws new spring settings for the whole kit: tank lengths, feedback, damping, dispersion and
drive. The tank keeps ringing while it changes.

In SID and ZX the same pads draw a new echo send for the selected track, and with Shift new echo settings: delay
time in sixteenths, feedback and darkening. The echo is synced to the tempo and bounces between left and right: a
track panned to one side sends its first repeat to the other.

## Performance pads

These act only while held. Let go and everything returns as it was.

- **Shuffle with fills** (top row, 4th): the tracks trade material in new groupings of two, three and four steps
  every bar, and most bars end in a fill: a build, a cascade around the kit, a unison hit or a break, then a landing
  on the next downbeat. Every hold draws a new sequence. While it is held, every track also gets a temporary
  envelope: some cut short, some sustained.
- **Gate** (second row, 2nd): the tracks are muted and opened in rhythm, a sixteenth, an eighth or a beat at a time.
  Each hold draws a new feel. Your own mutes stay as they are.
- **Temporary mix** (second row, 3rd): new levels and pans for every track: one or two drop out, one pushes forward,
  and the pans spread wide. With it come new envelopes.
- **Temporary kit** (second row, 4th): in Tank, every track plays a treated version of its sound, one treatment for
  the whole kit: warm, tight, dark, bright, driven or sampler; the next kit is prepared after each release. In SID
  and ZX, every track plays another sound from its recipes, drawn anew with each hold.

Hold several at once: they combine.

## Mute

The third row's third pad opens mute mode. **Tap** it to latch mute mode, tap again to leave; or **hold** it to
mute only while held. In mute mode the track pads mute and unmute tracks 1–3, or 4–6 with Shift. A muted track
stays muted after you leave mute mode and glows dim white in every view. Mutes silence the hits but keep the
patterns running.

## Pitch rows (SID and ZX)

Hold **Shift and Mute** together in performance view. The top two rows become pitch rows, and the two middle pads
of each are lit for the pitch as drawn:

- **Top row: octave** of the selected track, for the bass and lead (tracks 5 and 6). Pads 1 to 4 are two octaves
  down, one down, one up and two up. The row stays dark on a drum track.
- **Second row: transpose** the whole composition, whichever track is selected: two semitones down, one down, one
  up, two up. The scale and the motifs keep their shape.

Press both middle pads together, or hold one and tap the other, to go back to the pitch as drawn. Sessions save
both rows.

## Kits, patterns and sessions

The Pocket keeps 8 sessions, each with its own 8 patterns, and 8 kits, through power cycles and firmware updates.
Each flavour has slots of its own.

- A **session** holds a kit, the beat playing, the tempo, the mutes, the selected track and its own 8 pattern slots.
- A **pattern** holds each track's steps, length, clock division and per-step values. The pattern slots always belong to the
  session you are in: load another session and you see its patterns. Saving a session in another slot takes its
  patterns along.
- A **kit** holds each track's sound, spring balance or echo send, level and pan, and the spring or echo settings.
  In SID and ZX it also holds the scale and the motifs. The kit slots are
  shared by every session, to reuse a kit in a new one.

The Pocket starts in the session you used last.

Tap the third row's **2nd** pad for kit slots (cyan), its **1st** pad for pattern slots (lime), and **Shift +** its
1st pad for session slots (violet). The top two rows become slots 1–8. **Hold** a slot for about half a second to
save to it: it flashes white. **Tap** a slot to load it. Empty slots are faint, saved ones dim, the last one used
bright. Tap the same pad again to close the slots. The beat keeps playing while you save and load: a pattern takes
effect at once, a kit swaps each sound as soon as it is ready.

## Bluetooth audio

12-Step Program plays over Bluetooth to a speaker or headphones. **Put the speaker in pairing mode and switch the
Pocket on**: the Pocket finds it, connects and remembers it. From then on it reconnects by itself whenever both are
on. To pair a different speaker, switch the old one off and put the new one in pairing mode: the Pocket looks for a
new speaker every few attempts while the saved one does not answer.

## USB audio and MIDI

Over USB the Pocket is an audio interface called **12-Step Program**, with 8 input channels at 24 kHz:

- **Channels 1–2**: the stereo mix, exactly as Bluetooth plays it.
- **Channels 3–8**: tracks 1–6, one mono track each, dry (no spring, no pan), sample-aligned with the mix. Each
  track's pan is sent as MIDI CC 10 on MIDI channels 1 to 6.

USB MIDI notes 36–41 on channel 1 play tracks 1–6.

# Making a beat

A first beat, step by step, in about five minutes. A step is a sixteenth note, so 8 steps are half a bar of 4/4.

1. **Start.** Switch the Pocket on, with a Bluetooth speaker in pairing mode, or plugged into a computer that
   records its USB audio. Tap **Play** (third row, 4th pad): it pulses green.
2. **Open step view.** Tap **Shift** (bottom-right). Track 1, the kick, is selected (bottom row, 1st).
3. **Half a bar.** Hold **Shift** and tap step **8** (second row, 4th): the kick's loop is now 8 steps.
4. **Kick.** Tap steps **1** and **5** (top row 1st, second row 1st): a kick on every beat.
5. **Snare.** Tap the bottom row's **2nd** pad to select the snare. **Shift + step 8**, then tap step **5**: the
   backbeat.
6. **Hi-hat.** Tap the bottom row's **3rd** pad. **Shift + step 8**, then tap steps **3** and **7**: the offbeats.
7. **Listen.** Tap **Shift** to go back to performance view.
8. **Find the sounds.** Select the snare and tap the **Sound** pad (top row, 1st) until you like it. Do the same
   for the kick and the hi-hat.
9. **A polymeter.** Hold **Shift** and tap the bottom row's **1st** pad: track 4 (metal in Tank, percussion in SID and ZX). Tap **Shift** for step
   view and switch on steps **1, 4, 7** and **10**. Leave its loop at 12: it plays three against the beat's two and
   lines up again every 24 steps. Tap **Shift** to go back.
10. **Wet it.** With track 4 selected, tap the spring or echo pad (second row, 1st) until it rings out.
11. **Balance.** Hold the kick's track pad and tap the top row's **3rd** pad: the kick drops to 75%. Let go.
12. **Play it.** Hold the **shuffle** pad (top row, 4th) for a few bars, then let go. Hold the **gate** pad (second
    row, 2nd). Try the **temporary kit** (second row, 4th) and the **temporary mix** (second row, 3rd). Combine
    them.
13. **A melody** (SID and ZX). Tap **Shift** for step view, then hold **Shift** and the bottom row's **3rd** pad:
    track 6, the lead. Keep holding them and tap the top row's **1st** pad: a new motif in the scale drawn at start.
    Let go, and switch steps off and on to shape it. Tap **Shift** to go back.
14. **Save it.** Hold **Shift** and tap the third row's **1st** pad: the session slots light violet. Hold slot
    **1** (top row, 1st) until it flashes white. Tap Shift + that pad again to close. The beat, its kit and its
    tempo are saved.

Next time: Shift + the third row's 1st pad, tap slot 1, and the beat is back.

# Building from source

12-Step Program is an Arduino-style sketch (`pocket-drums/`) on top of
[open-smc-pad-pocket](https://github.com/DRCRecoveryData/open-smc-pad-pocket), an open platform for the SMC-PAD
Pocket's JieLi BR25 chip. The platform needs the changes in `platform/open-smc-pad-pocket.patch`: the eight-channel
USB audio, stereo Bluetooth audio with automatic pairing, the larger heap budget and the USB names.

```sh
git clone https://github.com/DRCRecoveryData/open-smc-pad-pocket
cd open-smc-pad-pocket
git checkout f84ab27447431dfa19af9b9e7159e613cd7f7736
git submodule update --init sdk/AC696N_SDK_V1.7.0 sdk/fw-AC63_BT_SDK third_party/tinyusb third_party/ArduinoCore-API
git apply /path/to/12-step-program/platform/open-smc-pad-pocket.patch
```

Build the platform core with its JieLi toolchain (see that project's README), from the folder that holds the
checkout, then the sketch from this repository's root:

```sh
SMCPAD_DRUM_USB=1 SMCPAD_DRUM_BT=1 SMCPAD_DRUM_BT_FULL_STACK=1 \
  SMCPAD_ARDUINO=1 SMCPAD_TINYUSB=1 TEXT_BASE=0x1E08120 open-smc-pad-pocket/fw/build.sh
SMCPAD_REPO=/path/to/open-smc-pad-pocket SMCPAD_DRUM_BT=1 ./build-pocket-drums.sh
```

That builds Tank. `POCKET_DRUM_ENGINE=sid` or `POCKET_DRUM_ENGINE=zx` before `./build-pocket-drums.sh` builds SID or
ZX instead; each flavour counts its own builds (`pocket-drums/build-number`, `build-number-zx`, `build-number-sid`).
The image is `pocket-drums/build/bluetooth/pocket-drums.bin`, or under `build/sid/bluetooth/` and
`build/zx/bluetooth/`. `./flash-pocket-drums.sh` writes it to a Pocket that
runs 12-Step Program or the open bootloader, over DFU (it needs `dfu-util`). Without `SMCPAD_DRUM_BT` the build is
USB only. `pocket-drums/NOTES.md` has the engineering notes: the sound engine, the master stage, the Bluetooth and
USB details, and the console commands.

The website is generated: `tools/gen_logo.py` draws the logo, `tools/make_site.py` writes `docs/` from `site/`, this
README and `CHANGELOG.md`, and copies the firmware the browser installer writes. `node docs/tests/simulate.mjs` runs
the installer against a simulated stock Pocket.

# Disclaimer

12-Step Program is unofficial firmware. It is not made, endorsed or supported by M-VAVE, and M-VAVE is a trademark of
its owner, used here only to name the hardware it runs on. Installing it replaces the firmware the Pocket ships
with and may void any warranty that applies to your device. An interrupted install can leave the Pocket waiting in
its bootloader until the install is run again. The software is provided "as is", without warranty of any kind; you
install and use it entirely at your own risk.

# Licence

The firmware is free software under the GNU General Public License, version 3 only (`LICENSE`). The browser
installer's protocol code (`docs/js/pocketinstall.js`, `docs/js/smcpad.js`) and the platform patch are MIT, after
open-smc-pad-pocket. See `LICENSING.md`.
