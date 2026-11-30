# Using Leday Tape

Set Delay Time, choose a Speed, then raise Wet to hear the repeats.
At 1x, pitch stays unchanged. At 2x, playback is an octave higher and half as long.
At 0.5x, it is an octave lower and twice as long.

## Time and speed

- **Delay Time** sets the target period from 0.1 ms to 20 s. Grid and Tape have
  a minimum of one host audio buffer; Chain can go down to one sample.
- **Tempo Sync** locks the period to the host's quarter-note position grid.
  **Note** selects a straight, dotted or triplet division from 1/32 to two bars.
  The ticks around the time knob show divisions at the current tempo.
- **TAP** sets delay time in free mode. In sync mode it sets the fallback tempo
  used when the host supplies none.
- **Speed** ranges from 0.25x to 4x and changes all sounding repeats.
  The nine shortcut buttons select octaves, fourths and fifths.
- **FWD** plays forward. **REV** plays every repeat backward.
  **ALT** alternates backward, forward, backward.

The value above the time knob is the target. The **period** below it is the
engine's current period, including buffer limits, Bend glide and Tape spacing.

Direction changes let existing voices finish in their original direction.
Reverse playback uses the complete window available at its start and fades both
ends. Leaving ALT can take one repeat to settle because flipped buffers remain
in the feedback path.

## Feedback and tone

- **Feedback** ranges from 0 to 2. Values above 1 grow on each pass in Grid and Tape.
- **RAW** feeds the resampled signal back into the loop. Each pass changes pitch again.
- **STABLE** feeds back a unity-rate copy. Each repeat has the same speed and pitch;
  gain and EQ still accumulate.
- **GRAPHIC EQ** has seven bands at 63, 160, 400, 1k, 2.5k, 6.3k and 16k Hz,
  each with a range of +/-12 dB. You can adjust the curve while it is bypassed.
- **CLIP** applies soft clipping to the feedback path. **Clip Threshold** ranges
  from -36 to -1 dBFS. Below the threshold the signal is unchanged; above it the
  curve approaches a 0 dBFS ceiling. The knob arc turns red when clipping is active.
- **Dry / Wet** set the output levels independently.

**Loop Gain** estimates feedback multiplied by the largest EQ boost. Its warning
color marks values at or above unity. EQ boost can sustain a loop even with
Feedback below 1. Clipping limits the recycle path; overlapping voices can still
raise the output level. Use Wet to trim the sum.

Chain applies EQ and clipping from the second repeat onward. Grid and Tape apply
EQ to the first repeat too. Chain approximates repeated EQ passes with a filter
set for each repetition; its response matches a cascade at band centers but
can differ between bands.

## Tape controls

The bottom row shapes the feedback and speed changes:

- **Low Cut** removes feedback rumble, from 0 to 500 Hz. Zero bypasses it.
- **High Cut** darkens each feedback pass, from 0 to 20 kHz. Zero bypasses it.
  Chain applies one filter pass per simulated recycle, starting at repeat two.
- **Wow** adds slow tape-speed drift, from 0 to 100 cents.
- **Flutter** adds faster tape-speed variation, from 0 to 50 cents.
  Both depths default to zero. Modulation is shared between channels and modulates
  the tape speed continuously.
- **Motor Glide** sets the speed and tape-motor transition time from 1 to 1000 ms, default 20 ms.
- **Splice** sets the maximum window fade from 0.25 to 50 ms, default 8 ms.
  Fades remain limited to 5% of the shorter period/repetition and half a short window.
  This setting affects new repetitions.
- **Saturation** selects Classic or Tape. With CLIP on, Tape uses 4x oversampling
  and adds 12 samples to each generation's feedback path. Chain applies it once
  to each recycled repetition. Classic keeps the previous clip curve and timing.
  The dry path and first repeat keep their timing. CLIP off bypasses saturation.

Start with Low Cut at 80 Hz, High Cut at 6000 Hz, Wow at 12 cents, Flutter at
5 cents, Motor Glide at 150 ms, Splice at 20 ms, and Tape saturation. Reduce
the clip threshold to drive the feedback harder. These are listening suggestions;
the tone and modulation controls default to off, and saturation defaults to Tape.

## Tape Pull

Drag the exposed tape between the heads downward to add up to 120 ms of delay
and bend the repeats down. Move back up or release to bend them up as the delay
returns to its baseline. Pull works at 1x speed with Forward, Bend, and Grid or
Tape spacing. The delay ceiling limits how far the tape can move.

Delay Time or the synced note division sets the baseline throughout the gesture.
Automate **Pull** in the host and return it to 0 ms to release. Presets and saved
plugin settings open with the tape released.

## Time changes

- **REGRID** uses the new period immediately. Existing repeats keep their rate
  and length; new repeats use the new grid. Crossfades cover the transition.
- **BEND** (default) glides toward the new period and changes the pitch of the sounding tail.
  At 1x forward playback in Grid or Tape spacing, BEND uses a continuous speed-type
  tape delay line: shortening Delay Time speeds up the tape motor and shifts repeats up;
  lengthening slows the motor and shifts repeats down for the full transit time, and
  the feedback loop preserves the pitch shift. Motor Glide sets the motor inertia.
  Extreme jumps are rate limited to +/-2 octaves: a 20 s to 200 ms change takes about 6.8 s.

## Spacing

- **GRID** starts a repeat every delay period, regardless of speed.
  Slow repeats overlap; fast ones leave gaps.
- **TAPE** starts the next repeat when the previous one ends. With Raw feedback,
  durations follow `T/r`, `T/r^2`, and so on. Above 1x they shrink; below 1x they
  grow until the limits apply. The time knob sets the first period.
  At slow speeds, the 20 s ceiling eventually truncates repeats.
- **CHAIN** starts a separate sequence for each recorded window on the delay grid.
  Each sequence accelerates with Raw feedback or keeps a fixed speed with Stable.
  At 2x Raw, an ideal unlimited sequence lasts one delay period; slower sequences
  overlap and faster ones leave gaps. Actual sequences end at the limits below.

At 1x with forward playback and equal windows, all three modes act as an ordinary delay.

A Chain sequence ends after 12 repeats, below -60 dB gain, or when a repeat would
be shorter than 5 ms (or half the input window if that is shorter).
The pool has 26 slots, with two reserved for launch/fade transitions.
Silent windows start no sequence. Chain tails are finite even at high feedback.
Below 1x, sequences grow and overlap until these limits end them.

## Editing controls

Click a value to type it. Delay time accepts milliseconds or seconds with an `s`
suffix. Speed accepts decimals such as `1.5`, fractions such as `1/2`, or semitones
such as `+7s` and `-1.5s`. Invalid speed entries leave the value unchanged.
Hold Shift while dragging for fine control. Double-click to reset a control.
Use the footer zoom menu or drag the lower-right corner to resize the window.

Hover a control for help. Hover `?` for sample rate, block size, device and build details.

## Timing and tail limits

- The grid controls repeat starts. Material inside each window shifts with speed.
  An event at offset `n` returns after `T + n(1/r - 1)`.
- In Grid and Tape, a 2048-sample buffer at 44.1 kHz limits the period to about
  46 ms. The period readout shows this limit even if the target is lower.
- Grid repeats are capped at four times the period or 20 s. At 0.25x the
  first repeat fits; later generations can be truncated with a fade. Tape uses
  the 20 s cap.
- Playback uses windowed-sinc interpolation and filtered octave buffers. Speeding
  up removes frequencies that would fold back into the audible range. This also
  applies to integer speeds and the higher effective rates in Raw Chain repeats.
  Window edges can still soften, and Raw repeats progressively lose bandwidth.
- EQ gains are not smoothed. Fast fader moves can produce zipper noise.
- Lengthening the period in Regrid or non-unity generation mode can leave a
  silent gap before the next repeat; unity forward Bend stretches the tape continuously.
- Starting playback, locating, rewinding or wrapping a loop clears the delay
  with a short ramp. Stopping lets the tail ring out.
- The reported host tail is ten times the longest allowed repeat, rather than
  a decay estimate. High-feedback tails can outlast it and be cut on an offline
  bounce. Record the wet output when you need the full tail.

## Presets

Factory programs include:

- **Default** resets every control to its startup value, including Tape saturation.
- **Warm Tape** uses a 380 ms echo, gentle drift and a 4.2 kHz high cut.
- **Slapback** adds a short 105 ms echo with low feedback and a 5.2 kHz high cut.
- **Dark Dub** uses a 620 ms delay, long feedback and a 2.2 kHz high cut.
- **Dotted Eighth** syncs to dotted eighth notes with a 4.8 kHz high cut.
- **Worn Tape** adds stronger wow/flutter and a 2.5 kHz high cut.
- **Half Speed Wash** layers half-speed repeats with a 3.6 kHz high cut.
- **Rising Fifths** uses Raw Chain repetitions that rise by a fifth each time.
- **Reverse Bloom** combines reverse playback with a 3.8 kHz high cut.

The effect presets select BEND: shortening Delay Time raises the pitch of the
sounding tail during the move; lengthening lowers it. BEND is also the startup
default. The TAPE spacing switch controls repeat starts and is independent of BEND.

Release plugins expose factory programs through the host. The standalone and all
Debug builds show a preset menu and Save button. A release plugin can show them
when built with `-DLEDAY_PRESET_AUTHORING=ON`.

Save writes to `LEDAY_PRESET_DIR` when set, otherwise to
`~/Documents/LedayTape/Presets`. Loading a preset resets all parameters to
their defaults before applying its values.
