# Interface style

The interface uses a late-1970s studio tape-machine finish: dark brushed metal,
ivory labels, amber indicators and ribbed black knobs with metal rims.
[The generated reference](design/vintage-reference.png) guides materials and tone.
The plugin keeps its own control layout, parameter ranges and labels.

## Layout

`EditorContent` uses fixed 800x824 coordinates. The editor scales it with one
`AffineTransform`. Zoom and corner resizing change the editor size.

The header ends at y=38. The transport panel occupies x=16 to 784 and y=44 to
217. The controls below it use the original coordinates plus 184 on the y-axis.

Section boundaries:

- Horizontal rules at y=38, 262, 468 and 608.
- Delay/Speed/Feedback dividers at x=286 and 556, from y=44 to 258.
- EQ/Output divider at x=392, from y=268 to 462.
- EQ centers at x=52+48i. Value fields start at y=297, faders at y=318,
  frequency labels at baseline 418, axis labels at baseline 440.
- Tape controls occupy y=468 to 608. Six knobs center at x=58+114i, with
  labels at y=495, values at y=506 and knobs at y=528. Saturation centers at x=738.
- The footer controls start at y=616.

Keep switch groups centered on the knob above them. Place static labels directly
in `paint()` and interactive components in `resized()`.

## Materials and colors

Colors live in `leday::col` in `LookAndFeel.h`. Drawing belongs in LookAndFeel.cpp;
the editor publishes control state.

| Token | Hex | Use |
|---|---|---|
| background | #28241F | faceplate base |
| panel | #353029 | unlit control face |
| panelEdge | #796950 | control borders and highlights |
| divider | #75634B | section rules |
| accent | #E6AC53 | active controls and value arcs |
| onAccent | #251B0F | text on amber |
| heading | #E6D6B6 | section titles |
| warn | #EC7353 | loop gain and clip activity |
| text | #F5E7CC | primary values |
| mid | #D1C1A4 | captions and control labels |
| dim | #A99A80 | secondary values and footer |
| track | #171613 | recessed tracks and text editors |
| knobFace | #24231F | black knob center |
| knobTop / knobBot | #C6B48F / #766247 | metal gradient |
| knobEdge / shadow | #100F0D / #080705 | rims and shadows |
| metalLight | #D7C6A4 | metal highlights |
| pointer | #FFF0CE | knob and fader index lines |

`assets/faceplate.png` is embedded with `LedayTapeAssets` and drawn at 65%
opacity over the faceplate gradient. Dark header and footer strips separate
utility controls from the main surface. Screw heads and the outer rim are drawn
in code. Use restrained gradients for physical depth; keep texture behind text.

Amber means an active state or value. Red means a signal warning. Disabled
controls use reduced opacity. Avoid decorative indicators that imply audio state.

## Type and controls

Use `uiFont(pt)` and `monoFont(pt)`, both based on `withPointHeight`.
Use `juce::FontOptions`; the float Font constructor is deprecated.

- Product name: 10 pt bold, tracking 2.8.
- Section titles: 12 pt bold, tracking 2.0. Graphic EQ: 10 pt, tracking 2.4.
- Captions: 9.5 pt. Values: 14-15 pt, units 8.5 pt.
- Switch labels: 8.5 pt; button labels: 9 pt.
- Secondary readouts: 7-9.5 pt mono. Footer: 8 pt mono.

Tracked text uses `drawTracked` or `drawTrackedCentred`. String literals must
be ASCII; draw symbols such as the sync note as paths.

Rotary controls use a 270-degree sweep from `kRotaryStart` to `kRotaryEnd`.
The value arc is 3.5 px thick. The face radius is 0.77 times the arc radius,
with a shaded metal rim, 48 grip marks and a cream pointer.
Twenty scale intervals surround the arc, with longer ticks every fifth interval.

The `"split"` property marks where feedback's value arc becomes red.
The `"alert"` property turns the arc red while clipping is active.
Keep these state properties independent of the drawing colors.

`drawControlFace` draws recessed, beveled buttons, switch segments and combo
faces. Switch segments have a 3 px gap. Standard height is 16 px; tempo controls
use 22 px. Text and active state must remain readable at 75% zoom.

Vertical faders have a 4 px recessed slot and an 18x10 px metal cap with grip
lines. Bipolar EQ fills start at the center; Dry/Wet fills start at the bottom.

## Editing and repainting

Use ValueField for editable numbers. Its label text includes the unit because
that text seeds the editor. Supply `onEdit` when the parameter cannot parse the
unit; delay time and speed already do this.

- Click a value to type it.
- Shift-drag for fine control.
- Double-click to restore the default.
- Hover for help in the single-line footer.

The time knob uses custom attachments. In sync mode, `snapValue` selects the
note division while the knob stays on a millisecond scale. Incoming parameter
updates are ignored during dragging.

Paint the controls from the snapshot refreshed by the 30 Hz timer and repaint
when it changes. The transport uses its own audio snapshot and repaints within
its panel at up to 60 Hz while visible. Every control needs a `"help"` property.
Check new drawing with the offscreen screenshot tool at 75%, 100% and 200% sizes.
