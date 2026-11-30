#include "TapeTransport.h"
#include "LookAndFeel.h"

using namespace leday;

namespace
{
constexpr float tapeY = 121.0f;
constexpr float dragTravel = 42.0f;
constexpr juce::Point<float> supply { 142.0f, 79.0f }, takeup { 626.0f, 79.0f };
const juce::Rectangle<int> grabArea { 276, 106, 216, 63 };

void drawGuide (juce::Graphics& g, float x)
{
    const juce::Rectangle<float> outer { x - 11.0f, tapeY - 20.0f, 22.0f, 22.0f };
    g.setColour (juce::Colour (col::shadow));
    g.fillEllipse (outer.expanded (2.0f));
    g.setGradientFill ({ juce::Colour (col::knobTop), x, outer.getY(),
                         juce::Colour (col::knobBot), x, outer.getBottom(), false });
    g.fillEllipse (outer);
    g.setColour (juce::Colour (col::knobEdge));
    g.fillEllipse (outer.reduced (7.5f));
}

void drawHead (juce::Graphics& g, float x, const juce::String& label)
{
    const juce::Rectangle<float> mount { x - 22.0f, 81.0f, 44.0f, 39.0f };
    g.setColour (juce::Colour (col::shadow));
    g.fillRoundedRectangle (mount.expanded (2.0f), 5.0f);
    g.setGradientFill ({ juce::Colour (col::panelEdge), x, mount.getY(),
                         juce::Colour (col::panel), x, mount.getBottom(), false });
    g.fillRoundedRectangle (mount, 4.0f);
    g.setColour (juce::Colour (col::metalLight));
    g.fillRoundedRectangle (mount.withTop (mount.getBottom() - 14.0f).reduced (8.0f, 0.0f), 2.0f);
    g.setColour (juce::Colour (col::knobEdge));
    g.drawVerticalLine ((int) x, 107.0f, 119.0f);
    g.setColour (juce::Colour (col::dim));
    drawTrackedCentred (g, monoFont (8.0f), label, x, 73.0f, 0.9f);
}

void drawHardware (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto face = area.reduced (1.0f);
    g.setColour (juce::Colour (col::panelEdge));
    g.drawRoundedRectangle (face, 6.0f, 1.0f);
    g.setGradientFill ({ juce::Colour (col::shadow), 0.0f, face.getY(),
                         juce::Colour (col::background), 0.0f, face.getBottom(), false });
    g.fillRoundedRectangle (face.reduced (1.0f), 5.0f);

    g.setColour (juce::Colour (col::heading));
    drawTrackedCentred (g, uiFont (10.0f, true), "TAPE TRANSPORT", 384.0f, 35.0f, 2.2f);
    for (const auto centre : { supply, takeup })
    {
        const auto well = juce::Rectangle<float> (134.0f, 134.0f).withCentre (centre);
        g.setColour (juce::Colour (col::track));
        g.fillEllipse (well);
        g.setColour (juce::Colour (col::panelEdge).withAlpha (0.65f));
        g.drawEllipse (well, 1.0f);
    }

    drawGuide (g, 216.0f);
    drawGuide (g, 552.0f);
    drawHead (g, 253.0f, "RECORD");
    drawHead (g, 515.0f, "PLAY");
}

void drawReel (juce::Graphics& g, juce::Point<float> centre, float angle, float packRadius)
{
    const auto reel = juce::Rectangle<float> (124.0f, 124.0f).withCentre (centre);
    g.setGradientFill ({ juce::Colour (col::knobTop), centre.x, reel.getY(),
                         juce::Colour (col::knobBot), centre.x, reel.getBottom(), false });
    g.fillEllipse (reel);
    g.setColour (juce::Colour (col::metalLight));
    g.drawEllipse (reel.reduced (1.0f), 0.75f);
    g.setColour (juce::Colour (col::track));
    g.fillEllipse (reel.reduced (5.0f));
    const auto pack = juce::Rectangle<float> (2.0f * packRadius, 2.0f * packRadius).withCentre (centre);
    g.setColour (juce::Colour (col::knobBot).darker (0.7f));
    g.fillEllipse (pack);
    g.setColour (juce::Colour (col::panelEdge).withAlpha (0.45f));
    for (const unsigned inset : { 1u, 3u, 6u })
        g.drawEllipse (pack.reduced ((float) inset), 0.75f);

    juce::Path flange;
    flange.addEllipse (reel.reduced (3.0f));
    flange.setUsingNonZeroWinding (false);
    for (int spoke = 0; spoke < 3; ++spoke)
    {
        const float rotation = angle + (float) spoke * juce::MathConstants<float>::twoPi / 3.0f;
        juce::Path window;
        window.startNewSubPath (centre.translated (-12.0f, -21.0f));
        window.quadraticTo (centre.translated (-30.0f, -35.0f), centre.translated (-19.0f, -47.0f));
        window.quadraticTo (centre.translated (0.0f, -57.0f), centre.translated (19.0f, -47.0f));
        window.quadraticTo (centre.translated (30.0f, -35.0f), centre.translated (12.0f, -21.0f));
        window.quadraticTo (centre.translated (0.0f, -16.0f), centre.translated (-12.0f, -21.0f));
        window.closeSubPath();
        flange.addPath (window, juce::AffineTransform::rotation (rotation, centre.x, centre.y));
    }
    g.setGradientFill ({ juce::Colour (col::knobTop).darker (0.08f), centre.x, reel.getY(),
                         juce::Colour (col::knobBot).darker (0.4f), centre.x, reel.getBottom(), false });
    g.fillPath (flange);
    g.setColour (juce::Colour (col::knobEdge).withAlpha (0.7f));
    g.strokePath (flange, juce::PathStrokeType (0.75f));
    g.setColour (juce::Colour (col::knobEdge));
    g.fillEllipse (reel.reduced (47.0f));
    g.setColour (juce::Colour (col::knobTop));
    g.fillEllipse (reel.reduced (52.0f));
    const auto rotation = juce::AffineTransform::rotation (angle, centre.x, centre.y);
    g.setColour (juce::Colour (col::knobEdge));
    g.drawLine ({ centre.translated (-5.0f, 0.0f).transformedBy (rotation),
                  centre.translated (5.0f, 0.0f).transformedBy (rotation) }, 2.0f);
}
}

TapeTransport::TapeTransport (LedayTapeProcessor& p)
    : processor (p), parameter (*p.getAPVTS().getParameter (pid::pull))
{
    setOpaque (true);
    setTitle ("Tape Pull");
    setWantsKeyboardFocus (true);
    refreshMotion();
}

TapeTransport::~TapeTransport()
{
    finishPull();
}

void TapeTransport::resized()
{
    if (getLocalBounds().isEmpty()) return;
    hardware = juce::Image (juce::Image::RGB, 2 * getWidth(), 2 * getHeight(), true);
    juce::Graphics g (hardware);
    g.addTransform (juce::AffineTransform::scale (2.0f));
    if (const auto* parent = getParentComponent())
    {
        juce::Graphics::ScopedSaveState save (g);
        g.setOrigin (-getX(), -getY());
        drawFaceplate (g, parent->getLocalBounds());
    }
    drawHardware (g, getLocalBounds().toFloat());
}

void TapeTransport::paint (juce::Graphics& g)
{
    g.drawImage (hardware, getLocalBounds().toFloat());

    const float angle = motion.phase * juce::MathConstants<float>::twoPi;
    drawReel (g, supply, angle, 48.0f);
    drawReel (g, takeup, angle + 0.6f, 39.0f);

    const float depth = motion.pull * dragTravel;
    juce::Path span;
    span.startNewSubPath (274.0f, tapeY);
    span.cubicTo (loopX - 40.0f, tapeY, loopX - 32.0f, tapeY + depth, loopX, tapeY + depth);
    span.cubicTo (loopX + 32.0f, tapeY + depth, loopX + 40.0f, tapeY, 494.0f, tapeY);

    juce::Path tape;
    tape.startNewSubPath (171.0f, 133.0f);
    tape.quadraticTo (194.0f, tapeY, 216.0f, tapeY);
    tape.lineTo (274.0f, tapeY);
    tape.addPath (span);
    tape.startNewSubPath (494.0f, tapeY);
    tape.lineTo (552.0f, tapeY);
    tape.quadraticTo (574.0f, tapeY, 597.0f, 133.0f);
    g.setColour (juce::Colour (col::shadow));
    g.strokePath (tape, juce::PathStrokeType (7.0f));
    g.setColour (juce::Colour (col::knobBot));
    g.strokePath (tape, juce::PathStrokeType (4.0f));

    const bool highlight = motion.canPull && (hovered || dragging);
    if (highlight || depth > 0.0f)
    {
        g.setColour (juce::Colour (col::accent).withAlpha (highlight ? 0.92f : 0.65f));
        g.strokePath (span, juce::PathStrokeType (2.0f));
    }

    g.setColour (juce::Colour (col::metalLight).withAlpha (highlight ? 0.75f : 0.5f));
    constexpr int marks = 10;
    const float length = tape.getLength();
    const float shift = motion.phase * marks - std::floor (motion.phase * marks);
    for (int i = 0; i < marks; ++i)
    {
        const float along = length * ((float) i + shift) / marks;
        g.drawLine ({ tape.getPointAlongPath (along), tape.getPointAlongPath (std::min (along + 3.0f, length)) },
                    1.0f);
    }
}

bool TapeTransport::hitTest (int x, int y)
{
    return grabArea.contains (x, y);
}

void TapeTransport::visibilityChanged() { updateTimer(); }
void TapeTransport::parentHierarchyChanged() { updateTimer(); }

bool TapeTransport::canAnimate() const
{
    const auto* peer = getPeer();
    return peer != nullptr && isShowing() && peer->isShowing();
}

void TapeTransport::updateTimer()
{
    if (canAnimate())
    {
        refreshMotion();
        startTimerHz (60);
    }
    else
    {
        finishPull();
        if (isVisible() && getParentComponent() != nullptr)
            startTimerHz (5);
        else
            stopTimer();
    }
}

void TapeTransport::timerCallback()
{
    const bool showing = canAnimate();
    const int interval = 1000 / (showing ? 60 : 5);
    if (getTimerInterval() != interval) startTimer (interval);

    if (showing) refreshMotion();
    if (dragging && (! showing || ! motion.canPull || pullWasReset()
                     || ! juce::ModifierKeys::getCurrentModifiersRealtime().isLeftButtonDown()))
        finishPull();
}

void TapeTransport::refreshMotion()
{
    const auto next = processor.getEngine().getTapeMotion();
    if (next.canPull != motion.canPull || ! getProperties().contains ("help"))
    {
        setMouseCursor (next.canPull ? juce::MouseCursor::DraggingHandCursor
                                    : juce::MouseCursor::NormalCursor);
        getProperties().set ("help", next.canPull ? "Pull the exposed tape down to bend the repeats"
            : "Tape Pull needs 1x speed, Forward, Bend and Grid or Tape spacing");
    }
    if (next != motion)
    {
        motion = next;
        repaint();
    }
}

void TapeTransport::mouseEnter (const juce::MouseEvent&) { hovered = true; repaint(); }
void TapeTransport::mouseExit (const juce::MouseEvent&) { hovered = false; repaint(); }

void TapeTransport::mouseDown (const juce::MouseEvent& event)
{
    refreshMotion();
    if (! motion.canPull || ! event.mods.isLeftButtonDown() || dragging) return;

    mouseStartY = event.position.y;
    startPull = parameter.getValue();
    loopX = juce::jlimit (315.0f, 453.0f, event.position.x);
    presetReset = processor.getPullResetCount();
    engineReset = processor.getEngine().getResetCount();
    dragging = true;
    parameter.beginChangeGesture();
    repaint();
}

void TapeTransport::mouseDrag (const juce::MouseEvent& event)
{
    if (! dragging) return;
    if (pullWasReset() || ! processor.getEngine().getTapeMotion().canPull)
    {
        finishPull();
        return;
    }

    loopX = juce::jlimit (315.0f, 453.0f, event.position.x);
    const float pull = juce::jlimit (0.0f, 1.0f, startPull + (event.position.y - mouseStartY) / dragTravel);
    if (! juce::exactlyEqual (pull, parameter.getValue())) parameter.setValueNotifyingHost (pull);
    repaint();
}

void TapeTransport::mouseUp (const juce::MouseEvent&) { finishPull(); }
void TapeTransport::focusLost (FocusChangeType) { finishPull(); }

bool TapeTransport::keyPressed (const juce::KeyPress& key)
{
    if (! dragging || key != juce::KeyPress::escapeKey) return false;
    finishPull();
    return true;
}

bool TapeTransport::pullWasReset() const
{
    return presetReset != processor.getPullResetCount() || engineReset != processor.getEngine().getResetCount();
}

void TapeTransport::finishPull()
{
    if (! dragging) return;
    dragging = false;
    if (parameter.getValue() != 0.0f) parameter.setValueNotifyingHost (0.0f);
    parameter.endChangeGesture();
    repaint();
}
