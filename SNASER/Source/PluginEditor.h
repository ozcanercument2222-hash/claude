#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"

namespace sns::ui
{
/** The single knob. It draws nothing (the editor paints the art, arc and pointer) and only
    handles the mouse: vertical or horizontal drag, Shift for fine steps, double-click to reset,
    scroll wheel, right-click menu. */
class AmountKnob final : public juce::Slider
{
public:
    explicit AmountKnob (juce::RangedAudioParameter&);

    bool hitTest (int x, int y) override;
    void paint (juce::Graphics&) override {}
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    std::function<void()> onRightClick, onHoverChange;
    bool isDragging() const noexcept { return dragging; }

private:
    juce::RangedAudioParameter& param;
    juce::SliderParameterAttachment attachment;
    juce::Point<float> lastPos;
    bool dragging = false;
};

/** An invisible toggle over one of the art's icons (Listen, Bypass). */
class HotSpot final : public juce::Button
{
public:
    HotSpot (const juce::String& name, juce::RangedAudioParameter&, const juce::String& tooltip);
    void paintButton (juce::Graphics&, bool, bool) override {}
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    juce::ButtonParameterAttachment attachment;
};
} // namespace sns::ui

//==============================================================================
/** 300 x 300 (up to 600 x 600) editor drawn from the Dript Audio mockup: the art is the background;
    the lit arc, pointer, emblem glow, icon states, meters and all texts are live. */
class SnaserAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SnaserAudioProcessorEditor (SnaserAudioProcessor&);
    ~SnaserAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int kBaseSize = 300;

    /** Size as a multiple of 300 x 300 (1 to 2). */
    void setScale (float scale);

    // What the timer does (public for the tests)
    void updateMeters (double elapsedSeconds);

    // For tests and accessibility checks
    sns::ui::AmountKnob& getKnob() noexcept { return knob; }
    juce::Button& getListenButton() noexcept { return listenButton; }
    juce::Button& getBypassButton() noexcept { return bypassButton; }
    juce::String getLabelText() const;
    juce::String getReadoutText (bool output) const;
    float getGainReductionShown() const noexcept { return grShown; }
    void beginTextEntry();
    juce::TextEditor* getTextEntry() noexcept { return entry.get(); }

private:
    void timerCallback() override;
    void showMenu();
    void finishTextEntry (bool apply);

    struct Layer
    {
        juce::Image source;
        juce::Rectangle<float> box;            // where it sits, in mockup pixels (1254 x 1254)
        juce::Image scaled;                    // source resampled to the physical pixels it covers
        juce::Rectangle<int> physical;
    };
    void refreshLayers (float physicalScale);
    void drawLayer (juce::Graphics&, const Layer&, float physicalScale, float opacity = 1.0f) const;

    void drawArcAndPointer (juce::Graphics&, float physicalScale) const;
    void drawMeter (juce::Graphics&, juce::Rectangle<float> slotArt, float barDb, float holdDb) const;
    void drawText (juce::Graphics&, const juce::String&, float capHeightArt, float tracking,
                   float anchorXArt, float baselineArt, juce::Justification, juce::Colour, float maxWidthArt = 0.0f) const;
    juce::Font fontFor (float capHeightPx, float tracking) const;
    float artToPx() const noexcept { return (float) getWidth() / 1254.0f; }

    SnaserAudioProcessor& processorRef;
    sns::ui::AmountKnob knob;
    sns::ui::HotSpot listenButton, bypassButton;
    juce::TooltipWindow tooltips { this, 700 };
    std::unique_ptr<juce::TextEditor> entry;

    Layer plate, arcLit, emblem, waveDim, powerOff;
    int layersWidth = 0;
    float layersScale = 0.0f;

    juce::Typeface::Ptr typeface;
    float capRatio = 0.5f, labelTracking = 0.0f, readoutTracking = 0.0f;

    // Meter ballistics on the UI side (dBFS); the readouts show the held peak
    float barIn = -120.0f, barOut = -120.0f, holdIn = -120.0f, holdOut = -120.0f, grShown = 0.0f;
    double clock = 0.0, holdInAt = -10.0, holdOutAt = -10.0, clipInAt = -10.0, clipOutAt = -10.0;
    double lastTimerMs = 0.0;
    float paintedAmount = -1.0f;
    bool paintedListen = false, paintedBypass = false;
    juce::String paintedTexts;
    bool ready = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SnaserAudioProcessorEditor)
};
