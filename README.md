# THIN VEIL

Drop in a sample, get playable MIDI. A VST3 / AU plugin for FL Studio on Mac.

Status: first draft (milestones 1-3 in one pass). It has not been compiled or tested yet, so expect a few compile fixes on the first build.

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

## Known limits

- It analyses triads only; chord detection on dense or noisy samples will be wrong sometimes. Use the key buttons and shift to correct.
- It assumes the sample starts on bar 1.
- It does not play sound itself; the MIDI drives your synths.
