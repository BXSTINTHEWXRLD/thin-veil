# THIN VEIL

Drop in a sample, get playable MIDI. A VST3 / AU plugin for FL Studio on Mac.

Version 0.2. v0.1 built and ran in FL Studio. v0.2 (phrase-based melodies, built-in sounds, sample/SFZ loading, audition) has not been compiled yet, so expect a possible compile fix.

## Build with no local tools (GitHub Actions)

1. Create a new GitHub repo and push this folder to it.
2. Open the repo's **Actions** tab, run **build-mac** (it also runs on every push).
3. When it finishes, download the **THINVEIL-mac** artifact and unzip it.
4. Copy `THIN VEIL.vst3` to `~/Library/Audio/Plug-Ins/VST3/`
   and `THIN VEIL.component` to `~/Library/Audio/Plug-Ins/Components/`
5. Builds are unsigned, so clear the download quarantine flag:
   `xattr -cr ~/Library/Audio/Plug-Ins/VST3/"THIN VEIL.vst3"` (same for the .component)
6. In FL Studio: Options > Manage plugins > Find installed plugins. THIN VEIL appears as a generator.

## Build locally (optional)

Needs Xcode command line tools and CMake.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

JUCE is downloaded automatically. With the default options the plugin is copied into `~/Library/Audio/Plug-Ins` after the build.

## Using it

1. Add THIN VEIL as a generator in FL Studio.
2. Drag a sample onto it (from CHOPPED or anywhere), or click the drop area to browse.
3. It shows tempo, loop length in bars, and key guesses. Click another key if the first guess is wrong.
4. Pick a part (bass / chords / melody) and a vibe (soulful / dark / dreamy / lifted / tense).
5. Click one of the four candidate tiles. Shuffle makes new ones.
6. **shift** moves the MIDI up or down in semitones (dots mark close keys: same, fourth, fifth) and tells you how far to pitch the sample to match.
7. **feel** switches the rhythm to half-time, straight or double-time.
8. Get the MIDI out:
   - drag the pink bar into the Piano Roll or Playlist, or
   - route THIN VEIL's MIDI output to a synth in FL (set an output port in THIN VEIL's wrapper settings and the same port as input on the synth). It plays in sync with the transport.

## v0.2: hearing it inside the plugin

- **audition** loops your dropped sample together with the generated part, so you can judge a candidate without dragging anything into FL. Click a different tile, vibe or key while it plays. It runs at the sample's own tempo. If FL's transport is playing, the transport takes over and audition pauses.
- **sound** row: five built-in sounds (pad, pluck, keys, bass, lead). Picking a part switches to a sensible default.
- **load sfz** loads an `.sfz` file, or any single audio file (it becomes a one-sample instrument, centred on middle C). The bank is saved with your project.
- **mix** sliders set the sample and sound levels for audition.
- **play in project** makes THIN VEIL also play its own sound while FL's transport runs. Leave it off if you route the MIDI to another synth, or you will hear both.

SFZ support is the common subset: sample, key / lokey / hikey / pitch_keycenter, lovel / hivel (one velocity layer is kept per key range), default_path. Looping, round robins, filters and effects inside an SFZ are ignored. Big commercial libraries may not load.

## Known limits

- It analyses triads only; chord detection on dense or noisy samples will be wrong sometimes. Use the key buttons and shift to correct.
- It assumes the sample starts on bar 1.
- It does not play sound itself; the MIDI drives your synths.
