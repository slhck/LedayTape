# Contributor guide

## Build and test

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 8
ctest --test-dir build -C Release --output-on-failure
```

Reconfigure after changing CMakeLists.txt or adding presets. Outputs are in
`build/LedayTape_artefacts/Release/{Standalone,AU,VST3}/`.
Run the standalone with `open build/LedayTape_artefacts/Release/Standalone/LedayTape.app`.
`./install-au.sh` installs the AU for the current user and runs auval; `--system` needs sudo.

## Releases

Set the version in `CMakeLists.txt` and push a matching tag such as `v1.2.3`
for the release commit. Set `tag` to that value for the commands below.

- **GitHub Actions.** The [build workflow](.github/workflows/build.yml) builds,
  tests and packages macOS and Windows. After both builds pass on a version
  tag, it creates or updates the GitHub Release and attaches the ZIPs. If the
  tag push does not start a run, dispatch it with
  `gh workflow run build.yml --ref "$tag"`. A branch run also produces
  downloadable workflow artifacts and skips the release job.
- **Manual upload.** Use ZIPs from successful Actions jobs, local builds of the
  tagged commit, or both. Follow the workflow's build, test and package steps
  on each platform you build locally. For macOS, configure with
  `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` and
  `-DCMAKE_OSX_DEPLOYMENT_TARGET=10.15`, then ad-hoc sign the bundles before
  archiving them with `ditto`, as in the workflow. Make sure any workflow run
  for the tag has stopped before uploading, since its release job can replace
  existing assets with the same names.

For a manual release, collect the five ZIPs in `dist/` and create a draft with
`gh release create "$tag" --verify-tag --draft --generate-notes dist/*.zip`.
If the release already exists, attach any missing ZIPs with
`gh release upload "$tag" FILE...`. Verify archive integrity, the version and
the executable architectures. Confirm the release contains macOS AU, VST3
and Standalone plus Windows VST3 and Standalone before publishing a draft.

## Screenshots

`LedayTapeShot` renders the plugin editor offscreen without opening a window.
It works across macOS Spaces and does not take focus.

```bash
cmake --build build --config Release --target LedayTapeShot
build/LedayTapeShot --list
build/LedayTapeShot --out /tmp/leday-tape.png --scale 2
build/LedayTapeShot --out rev.png --scale 1 --param speed=0.5 --param direction=1
```

- `--scale 1` renders 800x824 and `--scale 2` renders 1600x1648.
- `--out` is relative to the working directory.
- Repeated `--param id=value` options use plain values; choices use indices.
- `--preset "name"` applies a preset through APVTS before rendering.
- `--audio ms` runs silence before capture (default 250 ms) to update engine readouts.
- `--settle ms` pumps the message loop (default 400 ms) for UI attachments and snapshots.

The console tool hides the standalone preset row in Release builds.

## Architecture

JUCE 8, C++20, VST3/AU/Standalone. JUCE is a submodule in `libs/JUCE`.
See [plan.md](plan.md) for engine design and [USAGE.md](USAGE.md) for user behavior.

- `DelayEngine`: generation and Chain processing, periods, fades, bend, sync, clip.
- `Voice.h`: per-voice state.
- `GraphicEQ`: seven stereo biquads with plain-data coefficients.
- `TapeDSP.h`: octave playback buffers, sinc interpolation, damping and oversampling.
- `Presets`: embedded/user presets, reset-then-overlay loading.
- `LookAndFeel`: materials, palette, controls and fonts.
- `PluginProcessor`: APVTS, playhead and host programs.
- `PluginEditor`: fixed 800x824 content, scaling and hover help.
- `tests/EngineTests.cpp`: engine tests without AudioProcessor.
- `tests/PresetTests.cpp`: preset and parameter round trips.

Engine invariants worth knowing before changing it:

- Generation buffers are never memset. Each has one writing voice whose `w` advances in
  lockstep with the period counter `n`, so the input `+=` lands on a slot just written and
  `=` otherwise. Readers are bounded by `written`.
- The period ends at the *current* effective T, not the length latched at the boundary —
  that is what makes a 20 s to 200 ms shrink react in 200 ms. TAPE spacing is the one
  exception, where the latched voice duration is the period.
- The shortest period is the host's buffer size, not `kMinTimeParamMs` — that constant is only
  the `time_ms` parameter floor. The UI shows the real period when the clamp binds.
- A generation records input for one period but its writing voice recycles past that at
  any rate below 1, so the buffer has a join at index `periodLen` that no voice envelope
  covers. `Gen::inputTaper` crossfades the recorded input into the recycled-only tail
  there. It is zero at rate 1 and above, which keeps unity sample-exact.
- The unity bypass needs more than `rEff == 1`. It assumes the repetition tiles the grid,
  which is false once a source buffer is longer than a period (left over from a slower
  setting) — `Voice::contiguous` gates it. And the policy either side of a join must
  agree: a voice inherits `fadeIn` from its predecessor's `fadeOut`, otherwise a fading
  voice hands over to a bypassing one and the seam is a cliff.
- Fades are positional (computed from the voice's state each sample), never latched
  countdowns, so a rate change mid-fade un-fades correctly.
- Raw's recycle write ends with the audible tap; Stable's is a unity copy exactly as long
  as its source, so it outlives the audible tap at speeds above 1.
- CHAIN does not use any of the above. It records the dry input into one 60 s ring and gives
  every window that closes on the grid its own chain: repetition j is that window read at
  `r^j` with gain `fb^(j-1)`, so nothing is recycled and nothing can run away. A chain ends
  at `kMaxChainReps`, at `kMinChainRepMs` (or half its window, if that is shorter), or at
  `kChainGainFloor`. A window below `kChainSilence` launches no chain, so silence never
  displaces a sounding one. `kMaxChains` holds every repetition down to 0.5x Stable, and
  `allocChain` keeps two slots free so a launch can always displace the quietest chain and
  still let it fade. The period floor is one sample, not the host buffer (`periodFloor`).
  `reset()` deliberately does not clear the ring - the first window after a reset is
  recorded from scratch, and clearing 23 MB on the audio thread is not free.
- At `r = 1` CHAIN is sample-identical to GRID, and the test asserts it. That works because a
  repetition is handed over between *chains*, not within one: repetition j of one window ends
  on the sample where the next window's repetition j starts, so neither end is faded. That
  holds only for a forward seam between two equally long windows - `alignPrev`/`alignNext`,
  and for the newest chain the length the open window will close at. Reversed repetitions, a
  fractional sync period, a regrid and a recent direction change all fade instead. A free
  window within `kXfadeMaxMs` of closing locks its end (`windowEnd`), because a seam that
  has already skipped its fade is counting on it. A speed change permanently disqualifies
  existing chains from the unity bypass; `nonUnityClock` lets new chains recover it only
  when their neighbouring windows also started after the change.
- The clip and the EQ belong to the recycle path, so CHAIN applies neither to repetition 1.
  The EQ's j passes become one coefficient set per repetition index (`kNumEqStages`), which
  matches a cascade at each band centre but not in the skirts.
- Direction changes only the audible tap; what the *recycle* tap reads is what decides
  whether the buffer flips, and that is the whole difference between REV and ALT. Reverse
  latches its source at the boundary, where the generation is always exactly `periodLen`
  long, while forward reads `sourceLength` live. Reverse voices always fade both ends.

## UI

Read [STYLE.md](STYLE.md) before changing drawing code.

- Layout uses fixed 800x824 coordinates and one editor AffineTransform.
- Use `uiFont`/`monoFont` with `withPointHeight`.
- Publish knob state through `"split"` and `"alert"`; the look and feel selects colors.
- Paint from the 30 Hz snapshot. Repaint only when it changes.
- The time knob uses custom attachments and `snapValue` for sync divisions.
  Ignore incoming updates during dragging; do not call `setValue` mid-drag.
- ValueField text includes its unit. Add `onEdit` if the parameter cannot parse it.

## Conventions

- Zero warnings. Verify a Release build before committing.
- No allocation, locks or I/O on the audio thread.
- Keep diffs small and code self-documenting. Comment only critical details.
- Do not commit unless asked. Use short, imperative conventional commit subjects.
- Use `juce::FontOptions` rather than the deprecated float constructor.
- Append Spacing choices to preserve saved indices. Normalized host automation
  compatibility differs; see README.md.
- Use ASCII in string literals. `juce::String(const char*)` decodes Latin-1.
  Draw special symbols as paths or use an explicit encoding API.

## Preset authoring

The preset row appears in every Debug build and the Release standalone.
Release plugins use the host menu unless `-DLEDAY_PRESET_AUTHORING=ON` is set.

```bash
LEDAY_PRESET_DIR="$PWD/presets" \
  build/LedayTape_artefacts/Release/Standalone/LedayTape.app/Contents/MacOS/LedayTape
```

Run the binary directly to pass environment variables. Finder-launched DAWs use
`~/Documents/LedayTape/Presets` unless launched from a shell with
`LEDAY_PRESET_DIR`. The Save dialog shows the destination. Copy authored XML files
into `presets/` and reconfigure to embed them.

For DAW authoring, build Debug and load its VST3:

```bash
cmake -B build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug --parallel 8
```
