#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace vspd
{
namespace col
{
inline constexpr juce::uint32 shadow     = 0xff080705;
inline constexpr juce::uint32 metalLight = 0xffd7c6a4;
inline constexpr juce::uint32 background = 0xff28241f;
inline constexpr juce::uint32 panel      = 0xff353029;
inline constexpr juce::uint32 panelEdge  = 0xff796950;
inline constexpr juce::uint32 divider    = 0xff75634b;
inline constexpr juce::uint32 accent     = 0xffe6ac53;
inline constexpr juce::uint32 onAccent   = 0xff251b0f;
inline constexpr juce::uint32 heading    = 0xffe6d6b6;
inline constexpr juce::uint32 warn       = 0xffec7353;
inline constexpr juce::uint32 text       = 0xfff5e7cc;
inline constexpr juce::uint32 mid        = 0xffd1c1a4;
inline constexpr juce::uint32 dim        = 0xffa99a80;
inline constexpr juce::uint32 track      = 0xff171613;
inline constexpr juce::uint32 knobFace   = 0xff24231f;
inline constexpr juce::uint32 knobTop    = 0xffc6b48f;
inline constexpr juce::uint32 knobBot    = 0xff766247;
inline constexpr juce::uint32 knobEdge   = 0xff100f0d;
inline constexpr juce::uint32 pointer    = 0xfffff0ce;
}

inline constexpr float kRotaryStart = juce::MathConstants<float>::pi * 1.25f;
inline constexpr float kRotaryEnd   = juce::MathConstants<float>::pi * 2.75f;
inline constexpr float kKnobArcThickness = 3.5f;
/** Margin the knob keeps outside its value arc, so the feedback overshoot ring fits. */
inline constexpr float kKnobInset = 7.0f;

/** Point height, not JUCE height, so the sizes match the design sheet one to one. */
juce::Font uiFont (float pt, bool bold = false);
juce::Font monoFont (float pt);

void drawFaceplate (juce::Graphics&, juce::Rectangle<int>);
void drawControlFace (juce::Graphics&, juce::Rectangle<float>, bool on, bool enabled = true);

/** Radius of the value arc a knob of these bounds draws, so callers can ring it. */
float knobArcRadius (juce::Rectangle<int> bounds);

void strokeArc (juce::Graphics&, juce::Point<float> centre, float radius,
                float fromAngle, float toAngle, float thickness);

float trackedWidth (const juce::Font&, const juce::String&, float tracking);
void  drawTracked (juce::Graphics&, const juce::Font&, const juce::String&,
                   float x, float baseline, float tracking);
void  drawTrackedCentred (juce::Graphics&, const juce::Font&, const juce::String&,
                          float centreX, float baseline, float tracking);
} // namespace vspd

class VarispeedLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VarispeedLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle,
                           juce::Slider&) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool highlighted, bool down) override;

    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool down,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;

    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    void drawCornerResizer (juce::Graphics&, int width, int height,
                            bool highlighted, bool down) override;

    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
};
