# Granular Drums

Granular Drums is a JUCE-based granular drum sampler plugin. It analyzes dropped audio and maps slices across 16 pads with drum roles (kicks, snares, hats, toms and percussion). Any pad can play a one-shot file of your own instead.

- **Per pad:** granular playback controls, an envelope and a filter, moved by five modulation sources.
- **Sequencer:** 16 steps with velocity, chance, ratchets and locks.
- **Kits:** eight factory kits, an empty Init and your own kit files.
- **Mixer:** two send channels, and a DAW channel for any pad.
- **Sound:** a Source mode that keeps more of the recording's own pitch and tone, master character processing, and up to five kit effects (DIODE, PHASER, CHORUS, DELAY, REVERB).
- **Drag out:** the pattern as MIDI, a seamless WAV loop or a WAV per pad, and any pad as a one-shot.

![Granular Drums with the Boom Bap kit: the waveform with numbered pads, the kit and output knobs, the 16 pads (four with one-shots, marked by a folded corner), the pad panel and the steps](docs/screenshot.png)

![Files: your sample folders beside the pads, each sound with its wave](docs/screenshot-one-shots.png)

![Modulation: Envelope, LFO 1, LFO 2, Random and Velocity over the chosen pad's knobs](docs/screenshot-modulation.png)

![All pads view: every pad's row of steps in its own colour](docs/screenshot-all-pads.png)

![Mixer: a strip per pad with its DAW channel, sends A and B with their effects, the returns and Out](docs/screenshot-mixer.png)

![Kit effects: five slots after Out, here DIODE, PHASER, CHORUS, DELAY and REVERB](docs/screenshot-effects.png)

Watch and listen: [Granular Drums turning recordings into drum kits](https://www.youtube.com/watch?v=LrACvah7EgM).

## Install

You need a Mac with macOS 11 or later (Apple Silicon or Intel) and a DAW that hosts VST3, CLAP or AU instruments (AU is for Logic Pro and GarageBand).

1. Download `Granular-Drums-<version>-universal.pkg` from [Releases](https://github.com/SpacekidLabs/granular-drums/releases).
2. Open it. The installer is signed and notarized by Apple, so it opens like any other.
3. Restart your DAW or rescan its plug-ins. Granular Drums shows up as an instrument.

It installs these three plug-ins, and the factory sounds once for all three:

- `/Library/Audio/Plug-Ins/VST3/Granular Drums.vst3`
- `/Library/Audio/Plug-Ins/CLAP/Granular Drums.clap`
- `/Library/Audio/Plug-Ins/Components/Granular Drums.component` (AU)
- `/Library/Application Support/SpaceKidLabs/Granular Drums/Sounds` (the 40 factory sounds)

**To uninstall**, delete those three plug-ins and the `/Library/Application Support/SpaceKidLabs/Granular Drums` folder, then restart your DAW. Your own kits are in `~/Library/Application Support/SpaceKidLabs/Granular Drums/Kits`.

## Build

You need CMake 3.22 or newer, the Xcode Command Line Tools, and network access on the first configure (CMake fetches pinned versions of JUCE 8.0.17 and clap-juce-extensions).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The VST3, CLAP and AU are written under `build/GranularDrums_artefacts/Release/`. A build like this finds the factory sounds in this repository's `Sounds/` folder; the installer turns that off (`-DGRANULARDRUMS_DEV_SOUNDS=OFF`) and installs them into the shared folder above.

To build the universal installer, run `scripts/make-pkg.sh`. It writes `build/pkg/Granular-Drums-<version>-universal.pkg`.

### Tests

The tests render the plugin's processor offline. They are off by default, and nothing in the plugin or installer build depends on them.

```sh
cmake -S . -B build/tests -DCMAKE_BUILD_TYPE=Release -DGRANULARDRUMS_BUILD_TESTS=ON
cmake --build build/tests --target GranularDrumsTests
ctest --test-dir build/tests --output-on-failure
```

## Source Layout

- `Source/PluginProcessor.*` contains plugin state, parameters, sequencing, analysis, and audio processing.
- `Source/PluginEditor.*` contains the main UI.
- `Source/DSP/` contains analysis, slicing, playback, granular, and character processing.
- `Source/UI/` contains reusable UI components.

## Notes

The factory sounds in `Sounds/` are SpaceKidLabs' own, from their sample packs: DataBend Process Pack, Raw Sessions, Cybernetics, Shlims, and Trap & Tape.

The source and the factory sounds are MIT licensed. See [LICENSE](LICENSE). The released plug-ins use JUCE under its free Starter licence. The plug-ins contain other software under its own licences: see [THIRD_PARTY.md](THIRD_PARTY.md).
