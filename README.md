# Leday Tape

[![build](https://github.com/slhck/LedayTape/actions/workflows/build.yml/badge.svg)](https://github.com/slhck/LedayTape/actions/workflows/build.yml)

A VST3, AU and standalone delay that changes the playback speed of each repeat.
Pitch and duration change together. Slow repeats overlap; fast repeats get shorter.

![Leday Tape interface](docs/leday-tape.jpg)

Features:

- Delay time from 0.1 ms to 20 s, with tempo sync and tap tempo.
- Speed from 0.25x to 4x, with octave, fourth and fifth shortcuts.
- Forward, reverse and alternating playback.
- Raw feedback for cumulative pitch changes; Stable for a fixed pitch on each repeat.
- Grid, Tape and Chain spacing, plus Regrid and Bend time changes.
- Animated tape reels and an automatable Tape Pull gesture that bends the repeats.
- Band-limited playback, seven-band EQ and feedback low/high cut.
- Optional wow/flutter, adjustable motor glide and splice fades.
- Oversampled Tape saturation by default, with a Classic option and separate dry/wet levels.
- Nine factory programs, including warm tape, slapback, dark dub and reverse echoes.
- Resizable interface with editable values and hover help.

See [USAGE.md](USAGE.md) for controls, timing and tail behavior.

## Build

Requires CMake 3.22 or later and a C++20 toolchain. JUCE is included as a submodule.

```bash
git clone --recurse-submodules https://github.com/slhck/LedayTape.git
cd LedayTape
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 8
ctest --test-dir build -C Release --output-on-failure
```

Builds go to `build/LedayTape_artefacts/Release/`, grouped by format.
The standalone app runs without a DAW. On macOS, start it with:

```bash
open build/LedayTape_artefacts/Release/Standalone/LedayTape.app
```

On Windows, run `build\LedayTape_artefacts\Release\Standalone\LedayTape.exe`.

Select the audio interface and input channels under Options > Audio/MIDI Settings.
If the input and output are the same device, JUCE mutes the input to prevent
feedback. Use headphones and click Unmute in the banner to hear the delay.
On macOS, allow microphone access when the system asks for it.

`./install-au.sh` signs and installs the AU to
`~/Library/Audio/Plug-Ins/Components`, then runs `auval`.
Use `--system` for a system-wide installation, which requires sudo.

Download macOS universal builds and Windows builds from the
[releases page](https://github.com/slhck/LedayTape/releases).
The [release guide](AGENTS.md#releases) covers GitHub Actions and manual uploads.

The upstream project was tested in Logic Pro (AU, macOS), FL Studio (VST3, Windows)
and Ableton Live (VST3, Windows).

## Development

- [AGENTS.md](AGENTS.md): build, screenshot and preset workflows; coding rules.
- [plan.md](plan.md): engine architecture and parameter reference.
- [STYLE.md](STYLE.md): layout, materials, colors and control drawing.

## License

Leday Tape is a fork of [Valentine Silvansky's VarispeedDelay](https://github.com/silvansky/VarispeedDelay), but with a better tape delay engine that just sounds — at least in my opinion — way more realistic. It's based on "Efficient emulation of tape-like delay modulation behavior" by Vadim Zavalishin and Julian Parker.

Plugin binaries built with this repository's AGPL-licensed JUCE are covered by
[AGPLv3](LICENSE). Distribution requires the complete corresponding source.
The project's own code is also available under [MIT](LICENSE-MIT) when used
independently of JUCE. See [COPYRIGHT.md](COPYRIGHT.md) for scope and attribution.
