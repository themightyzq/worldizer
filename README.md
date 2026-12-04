# Worldizer

Worldizer is a plugin that simulates worldizing: the technique, pioneered by Walter
Murch and Ben Burtt, of re-recording a sound through a loudspeaker into a real physical
space and capturing it with microphones, which film sound uses to make an effect or a
line of dialogue sit believably in a place. Instead of dialing in abstract reverb
parameters, you place a source and a microphone in a room drawn in a 2D top-down
editor, and a geometric acoustics engine computes how the sound actually travels.
Built with JUCE for macOS, Windows, and Linux.

Worldizer is built for two ways of working. These are approaches, not a switch in the
plugin: the same controls serve both. In the spirit of Murch, you place dialogue or
effects believably in a space, where distance and the mic's placement are the main
cues. In the spirit of Burtt, you treat the space as a creative instrument, pushing
impossible geometries into sounds that never existed.

Mics can be omnidirectional or shotgun, and you can choose a single mic, a coincident
stereo XY pair, or a spaced pair, the last two producing a genuine stereo impulse
response. The geometry editor lets you draw your own space vertex by vertex, set floor
and ceiling heights and per-surface materials, and hear the space update live as you
edit. Worldizer adds no sound of its own: with nothing playing, it is silent. 25 rooms
ship as presets, from a closet and a tiled bathroom to a
cathedral and a canyon, alongside a 20-material acoustic library whose absorption
figures are approximations modelled on published architectural-acoustics tables.

## Screenshot

![Worldizer browse mode](Docs/images/screenshot.png)

Browse mode: the preset browser with top-down thumbnails and Prev / Next, Rename,
Delete and Save As, the room view with a draggable source and mic, the gain/mix/audition
row with the IN and OUT meters, and the mic array row.

## Install

This source tree is version 0.0.12 (changes in `CHANGELOG.md`). The newest published
download is the
[v0.0.11 release](https://github.com/themightyzq/worldizer/releases/tag/v0.0.11)
(Worldizer-VST3-macOS.zip, Worldizer-macOS-AU-Standalone.zip, Worldizer-VST3-Windows.zip,
Worldizer-VST3-Linux.zip). The built plugin is unsigned, so on macOS the first launch
needs right-click, Open.

The v0.0.8 downloads were built without the preset rooms, so their preset browser is
empty. v0.0.9 and later include them.

Alternatively, build from source (below).

## Use

1. Pick a room from the preset browser, or switch to Edit mode to draw your own space.
2. Drag the source and the microphone into position in the top-down view.
3. Choose a mic pattern (omni, shotgun, stereo XY, or spaced pair) and, if shotgun,
   rotate it toward or away from the source.
4. Adjust gain, mix, and audition to hear the worldized result against the dry signal.
   The IN and OUT meters show the level going in and coming out.

Prev and Next step through the presets. Your own presets can be renamed or deleted
(Delete moves them to the Trash). Right-click any knob to type an exact value or reset
it; double-click also resets it. Click the ZQ SFX mark for the About box: version, the
delay Worldizer reports to your host, credits, and the update notice. Worldizer works on
stereo tracks and on mono tracks (mono out, or mono in to stereo out).

## Known limitations

For 0.0.12. "Measured" numbers come from the test suite; "computed" ones from the
distance model's constants.

- **Delay reported to the host: 0 samples** at 44.1, 48 and 96 kHz and every block size
  from 64 to 1024 (measured by `ProcessorAudioTest`). Host bypass keeps the same timing.
- **The worldized sound arrives later than the dry sound, on purpose** (computed). It is
  delayed by the travel time from source to mic: about 2.2 ms per metre of spacing (the full speed
  of sound gives 2.9 ms; Worldizer uses 76 % of it, for less slap), up to 1 second. The
  default room (hallway, 12 m) adds about 27 ms. This is part of the effect, so it is
  not reported to the host; at 100 % Mix the whole output is that much later. Move the
  source and mic closer for less.
- **Rooms with more than 4000 surfaces are refused** (render and save), and a room's
  response is cut at 6 seconds. Rooms are rendered at 48 kHz and resampled to the
  session rate.
- **Mono track with a stereo mic pair:** on a mono output, Stereo XY and Spaced Pair play
  the left mic only. Stereo in / mono out is not offered.
- **Sessions saved with 0.0.11 or earlier** open with their room, positions, gain and
  mix intact; their Speaker, Drive, Microphone, Self-Noise and Ambient settings are
  dropped, because those layers were removed in 0.0.12 (see `CHANGELOG.md`). Automation
  on those five controls no longer does anything.
- **Undo (Cmd+Z) covers room-shape edits only,** not knob moves or preset changes.
- **User presets live in** `~/Library/Application Support/ZQ SFX/Worldizer/Presets/`
  (see below), not the ZQ SFX shared preset folder other products use.
- **Pro Tools is not supported and will not be** (it needs AAX, which is not built).

## Build from source

Requirements: CMake 3.22+, a C++17 toolchain, and JUCE 8.x (added as a git submodule).

```bash
git clone --recurse-submodules https://github.com/themightyzq/worldizer.git
cd worldizer
# If you already cloned without --recurse-submodules:
git submodule update --init --recursive

cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# First-time setup only: bake the shipped presets, then rebuild to embed them. A fresh
# checkout builds fine without this step, it just has no preset rooms yet.
./build/BakePresets_artefacts/Release/BakePresets
cmake --build build --config Release
```

Built artefacts land in `build/Worldizer_artefacts/Release/`. The build also copies the
VST3 and AU bundles into your user plug-in folders.

The bake step renders the shipped preset rooms from in-repo definitions and embeds them
into the plugin.
They are not committed to the repo, so a fresh checkout needs the bake step once;
rebuilds after that pick them up automatically.

User presets live under your OS user-data directory:
`~/Library/Application Support/ZQ SFX/Worldizer/Presets/` on macOS,
`%APPDATA%\ZQ SFX\Worldizer\Presets\` on Windows,
`~/.config/ZQ SFX/Worldizer/Presets/` on Linux. Drop a `.wzpreset` directory there and
restart the plugin.

Platform requirements:

- macOS 11.0+, Xcode Command Line Tools (builds a Universal Binary: arm64 + x86_64)
- Windows: Visual Studio 2022 (MSVC) build tools
- Linux: GCC/Clang and the JUCE dev packages (ALSA, X11, FreeType, Mesa/GL; see the
  Install Linux dependencies step in `.github/workflows/build.yml`)

Formats: VST3, AU, and Standalone on macOS; VST3 and Standalone on Windows and Linux.
Logic works via AU. Pro Tools is not supported and will not be: it requires AAX, which
is not built.

## Licence

GPL-3.0-or-later. See `LICENSE`. Built with JUCE.

ZQ SFX, https://www.zq-sfx.com, connect@zq-sfx.com.
