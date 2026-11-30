#pragma once

#include "PluginProcessor.h"

class TapeTransport : public juce::Component,
                      private juce::Timer
{
public:
    explicit TapeTransport (LedayTapeProcessor&);
    ~TapeTransport() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool hitTest (int x, int y) override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void focusLost (FocusChangeType) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void refreshMotion();
    void updateTimer();
    bool canAnimate() const;
    void finishPull();
    bool pullWasReset() const;

    LedayTapeProcessor& processor;
    juce::RangedAudioParameter& parameter;
    leday::DelayEngine::TapeMotion motion;
    juce::Image hardware;
    bool hovered = false, dragging = false;
    float mouseStartY = 0.0f, startPull = 0.0f, loopX = 384.0f;
    unsigned presetReset = 0, engineReset = 0;
};
