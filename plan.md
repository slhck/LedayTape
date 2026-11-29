# Engine reference

Varispeed Delay has two processing paths. Grid and Tape use a generation ring
with recycling voices. Chain reads independent sequences from an input-history ring.
`DelayEngine` has no AudioProcessor dependency. `PluginProcessor` supplies parameters
and transport state once per block.

## Generation path: Grid and Tape

A period is the current delay time `T` in samples. At each boundary the engine
opens a generation buffer and starts a voice. That voice reads the previous
generation at the effective playback rate and writes the recycle signal into
the new generation. Dry input is added to the newest generation for one period.
The first period only records input; playback starts at the next boundary.

Each voice has separate audible and recycle positions:

- Raw recycles the resampled audible tap. At constant speed `r`, successive
  generations have pitch ratios `r^N` and natural durations `T/r^N`.
- Stable recycles a unity-rate copy with independent EQ state. Audible repeats
  have duration `T/r`; gain and EQ accumulate without repeated resampling.
- The recycle write applies feedback, then optional soft clipping.
- The output sums audible voices and applies Wet, independently of Dry.

Grid opens a generation every `T`. Tape uses the latched voice duration for its
next period. Slow Grid voices can outlive their period and overlap later voices.

The ring has six generation buffers and five voice slots. Repeat duration is
capped at `min(4T, 20 s)` in Grid and 20 s in Tape. Generation storage uses about 46 MB at 48 kHz stereo,
allocated during preparation. Readers may never pass the source's written length.
A faster reader chasing an unfinished source is clamped to the write head.

Buffers are reused without clearing. Each generation has one writer; its position
advances with the period counter. Input is added to a slot just written by that
voice, or assigned directly when there is no active writer. Reads are bounded by
written length, which excludes stale samples.

## Chain path

Chain records dry input in a 60 s stereo ring. Each non-silent window starts its
own sequence at the grid boundary. Raw repetition `j` reads the original window
at `r^j`, with gain `feedback^(j-1)`. Stable keeps the read rate at `r`.
Nothing is recycled between windows.

A sequence ends at 12 repeats, below gain 0.001, or when its next repeat would
be shorter than 5 ms (or half its window if that is shorter). There are 26 pool
slots; allocation reserves two for launch and fade transitions and displaces
the quietest chain when needed. Windows below `kChainSilence` start no sequence.
The period floor is one sample. Reset invalidates history without clearing the ring.

At forward unity playback with equal window lengths, neighboring chains hand
off without a fade. `alignPrev` and `alignNext` require matching seams, including
the newest chain's open neighbor. Reverse playback, fractional sync periods,
regridding and recent direction changes require fades.

A free window within the current Splice maximum of closing locks `windowEnd` once another chain
relies on that seam. A speed change permanently disables unity bypass for existing
chains. `nonUnityClock` permits new chains to recover it only after their neighbors
also started after the change.

Chain applies clipping and EQ from repetition two onward. A coefficient set per
repetition index approximates repeated EQ passes. It matches the cascade at band
centers, with differences in the skirts.

## Continuous tape path: unity forward Bend

At unity speed (`1.0x`), forward direction, Bend time mode and Grid or Tape
spacing, `DelayEngine` runs `TapeDelayLine` from `TapeDSP.h`. It implements the
Zavalishin & Parker (DAFx-18) speed-type tape equation `V(t) - V(t - T(t)) = L = 1`
using a power-of-2 stereo ringbuffer, a 2.61 fixed-point coordinate buffer `V[n]`
(stored in `uint64_t` modulo 8), exponential+binary read-head search, split
read/write feedback processing, and `PlaybackResampler` + `PlaybackPyramid` for
antialiased speedups.

Motor speed `v = 1 / T` glides multiplicatively with Motor Glide and clamps its
ratio to the recorded speed at the read head within `[0.25, 4.0]` so extreme
jumps stay musical and bounded. Lengthening Delay Time slows the motor and
pitches all audio currently on the tape down by `v_now / v_recorded` for the
full transit time; shortening pitches it up; both persist through feedback.
Wow and flutter modulate `v[n]` directly without window splices.

Transitions between `TapeDelayLine` and the generation path (when leaving or
returning to unity speed, changing direction, or switching to Regrid) use an
8 ms complementary raised-cosine input crossfade so neither tail clicks or cuts.

## Time, speed and transport

Regrid changes the period immediately. Existing voices keep their source and
rate; new voices use the new grid. The boundary follows the current effective
period rather than the duration latched when the window opened. Tape is the
exception: it uses the latched voice duration.

In generation and Chain paths, Bend smooths the target over 50 ms and rate-limits
the effective period with Doppler multiplier `1 - dT`. At unity forward playback
in Grid/Tape, Bend runs `TapeDelayLine` above.
Speed uses a multiplicative glide set by Motor Glide (20 ms by default). Feedback, clip threshold and mix gains
are also smoothed. Feedback topology latches at period boundaries.

Sync uses host PPQ crossings anchored at zero. The processor splits blocks at
grid crossings. Dotted and triplet divisions continue across bar lines.
Without a running host transport, timing runs freely at the last available tempo.
Starting, locating, rewinding or looping resets the delay with a 2 ms output ramp.
Stopping leaves the tail sounding.

The processor reports zero added latency. Its tail estimate is ten times the
longest allowed repeat. That estimate can be shorter than a high-feedback decay.

## Seams and direction

Fades depend on current voice position and rate. They are recomputed each sample;
a rate change during fade-out can restore the envelope. The fade is 5% of duration,
bounded by 0.25 ms and the Splice maximum (8 ms by default), with additional short-window constraints.

Unity playback skips fades only for contiguous forward seams. Rate equality alone
is insufficient: a source left over from slower playback can exceed one period.
`Voice::contiguous` gates bypass. A voice inherits fade-in policy from its
predecessor's fade-out policy to keep both sides of the seam consistent.

A slow generation has a second join where recorded input ends and the recycled
tail continues. `Gen::inputTaper` crossfades that join at `periodLen`. It is zero
at unity and faster rates to preserve exact unity playback.

Direction affects the audible tap. The recycle tap determines whether the stored
buffer flips, which distinguishes Reverse from Alternate. Reverse latches one
period of source at the boundary; forward reads source length live. Reverse voices
always fade both ends.

## Playback resampling and tape controls

`TapeDSP.h` builds 13 octave levels with streaming 63-tap half-band FIR filters.
Each level decimates by two. A 32-tap Blackman-windowed sinc reads the chosen
level with rate-dependent bandwidth and interpolated phase/rate tables. Its
work per output sample is bounded even at high Raw Chain rates. FIR delays are
compensated in read positions; unavailable samples at window ends are clamped.
Unity reads at integer positions bypass the resampler exactly.

The octave buffers add about 69 MB at 48 kHz stereo, and `TapeDelayLine` adds
about 24 MB (power-of-2 stereo ring, 64-bit coordinates and pyramid), bringing
total audio storage to about 162 MB. Preparation allocates them; reset invalidates
counters. Generation levels update only after both recycling and dry input have
finalized each sample. Ring levels use an absolute sample clock and reset their
epoch with the input ring.

Low/high cut are first-order filters in the recycle path. Chain keeps separate
states for each simulated pass. Coefficients and modulation depths glide over
50 ms. Wow (0.55 / 1.17 Hz) and flutter (6.3 / 10.7 Hz) use two incommensurate
sine components each, shared between channels. Their depths are cents, applied
to tape motor speed in `TapeDelayLine` and to playback ratio in generation/Chain.

Tape saturation uses 4x FIR oversampling with 49 taps for reconstruction and
49 for decimation. It adds 12 samples per generation feedback pass; Chain applies
one stage to each recycled repetition. Classic preserves the original clip path.
A 50 ms blend changes saturation mode while the oversampler stays warm.
CLIP off bypasses saturation. Neither mode delays the dry signal or first repeat.

## EQ and clipping

`GraphicEQ` uses seven stereo RBJ peaking biquads, Q about 1.4, in transposed
direct form II. Coefficients are plain data, computed per block without allocation.
Each voice owns filter state. Stable has separate states for audible and recycle
taps; Raw shares the filtered tap. Grid/Tape filter repetition one, then accumulate
a pass per generation. EQ gains are not smoothed.

The clipper follows feedback gain in the recycle path. For threshold `t` and
ceiling `c = 1`, its transfer is:

```text
abs(x) <= t: y = x
abs(x) >  t: y = sign(x) * (t + (c-t) * tanh((abs(x)-t)/(c-t)))
```

Value and slope are continuous at the threshold. A safety clamp at +/-8 remains
active with soft clipping bypassed. Clipping does not limit the summed wet output.
The UI holds clip activity for 120 ms.

## Parameters (APVTS)

| ID | Type | Range / choices | Notes |
|---|---|---|---|
| `time_ms` | Float | 0.1 – 20000 ms, skew ~0.3 | free mode; Grid/Tape floor at one buffer; Chain at one sample |
| `time_sync` | Bool | off / on | |
| `time_div` | Choice | 1/32 … 1/4 … 1/1 … 2 bars (straight/dotted/triplet) | sync mode |
| `time_mode` | Choice | Regrid / Bend | default Bend; how the tail reacts to a time change |
| `speed` | Float | 0.25 – 4.0, log2-symmetric skew (centre 1.0) | |
| `feedback` | Float | 0 – 2 | >1 = runaway |
| `fb_type` | Choice | Raw / Stable | |
| `clip_on` | Bool | default on | soft clip in the recycle path |
| `clip_thresh` | Float | -36 - -1 dBFS, default -6 | where the clip's knee starts; ceiling stays 0 dBFS |
| `spacing` | Choice | Grid / Tape / Chain | when the next repetition starts |
| `direction` | Choice | Forward / Reverse / Alternate | which way the audible tap reads; appended after the original parameters so earlier indices do not move |
| `eq_on` | Bool | | |
| `eq_b1` … `eq_b7` | Float | −12 … +12 dB | 63, 160, 400, 1k, 2.5k, 6.3k, 16k |
| `dry` | Float | 0 – 1 (gain) | |
| `wet` | Float | 0 – 1 (gain) | |
| `low_cut` | Float | 0 - 500 Hz | zero bypasses feedback high-pass |
| `high_cut` | Float | 0 - 20000 Hz | zero bypasses feedback low-pass |
| `wow` | Float | 0 - 100 cents, skew 0.55 | slow tape-speed modulation |
| `flutter` | Float | 0 - 50 cents, skew 0.55 | fast tape-speed modulation |
| `motor_ms` | Float | 1 - 1000 ms | speed glide, default 20 ms |
| `splice_ms` | Float | 0.25 - 50 ms | maximum fade, default 8 ms |
| `saturation` | Choice | Classic / Tape | default Tape; Tape uses 4x oversampling |

Speed shortcuts write the existing speed parameter. They add no automation parameters.
Chain is appended to the Spacing choice list. Saved choice indices retain their
meaning; normalized automation changes as described in README.md.

## Presets and state

`Presets` embeds XML files from `presets/` at configure time. Applying a preset
resets all parameters before overlaying its values. Host state uses APVTS.
Preset tests check registered IDs, reset behavior, capture/apply round trips and
audio output from each factory program. Numbered filenames define factory program
order; Default occupies program zero and matches parameter startup values.

## Real-time rules and validation

- Allocate buffers in preparation; keep voice and chain pools fixed.
- No allocations, locks or I/O in processing or EQ coefficient updates.
- Pass parameters through APVTS raw pointers and UI state through atomics.
- Keep the engine independent of AudioProcessor.

Run both CTest targets after changes. Engine tests cover timing, unity equivalence,
feedback, fades, speed/time changes, transport, clipping, EQ and Chain limits.
Preset tests cover parameter/state round trips and preset consistency.
Host validation and listening checks remain separate from unit tests.
