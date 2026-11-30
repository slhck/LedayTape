# Interactive tape transport

The first release is v0.6.0. Drag the exposed tape to change the delay and bend
the pitch of the repeats.

## Appearance and layout

- Show two rotating reels, guides, record/playback heads and an exposed tape span.
- Animate tape travel and reel rotation from the engine's actual motion, including
  motor glide and wow/flutter. Motion continues while the engine processes silence.
- Let the exposed span form a loop around the mouse during a pull, then settle
  under tension after release.
- Add a transport panel above the controls and increase the editor height. Preserve
  the materials, colors and typography in [STYLE.md](../STYLE.md). Keep controls
  readable at 75% zoom.
- Give the draggable span a generous hit area, a grab cursor and hover help.

## Pull interaction

- Drag downward to lengthen the effective delay. Returning toward the resting
  position shortens it. The corresponding pitch bends must be audible in the tail.
- Apply the pull as a momentary offset over the current delay setting. Keep the
  Delay Time knob and tempo division as the baseline.
- On release, return the offset to zero with a short, damped recovery. The visible
  tape and audible recovery follow the same motion.
- Support sharp gestures with a faster response than ordinary Motor Glide, while
  smoothing enough to avoid clicks. Bound the effective delay and pull travel.
- In sync mode, allow temporary movement away from the selected division and
  return to that division on release. Follow host tempo and baseline automation
  throughout the gesture.
- Expose Pull to host automation with proper gesture boundaries. Playback must
  reproduce the pull and recovery without an open editor.
- Cancel a mouse-held pull safely on editor closure or interrupted interaction.
  Preset loading and engine reset clear residual pull state.

The first version enables pulling at 1x speed, forward direction and BEND mode,
with Grid or Tape spacing. Other configurations keep the transport visible and
explain the restriction through hover help. Changing to an unsupported mode during
a gesture releases the pull smoothly. Holding a changed delay, reel braking,
scrubbing and pulling in Chain mode remain future work.

## Implementation boundaries

- Draw a dedicated JUCE component with cached static hardware and an animated
  tape path. Use a few curve control points and a damped return model.
- Publish engine motion through a thread-safe snapshot. Keep allocation, locks
  and drawing off the audio thread.
- Aim for 60 Hz animation within the transport panel. Retain the existing 30 Hz
  control readouts and stop animation updates when the editor is hidden.
- Keep existing parameter IDs and saved-state behavior compatible. Finalize the
  pull range, drag sensitivity and recovery time through listening tests.

## Acceptance criteria

- A sharp pull produces a clear delay/pitch gesture; release restores the baseline
  with an audible recovery and matching tape movement.
- Repeated fast gestures remain bounded and produce no clicks or non-finite
  output. Ordinary playback is unchanged when Pull is neutral.
- Automation reproduces the gesture in real-time and offline renders with the
  editor closed. Cover sync, tempo changes and baseline automation.
- Closing the editor, loading a preset or changing modes cannot leave a stuck
  pull. Existing sessions and presets still load correctly.
- Verify layout at 75%, 100% and 200% zoom. Check animation and dragging live;
  use offscreen screenshots for static layout review.
- Release builds and engine/preset tests pass on macOS and Windows. Check CPU
  usage with the editor open, hidden and closed.
