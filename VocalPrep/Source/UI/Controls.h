#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "UI/Theme.h"

#include <functional>
#include <memory>

/** Vocal Prep controls. Every control is bound to a real parameter through a JUCE parameter
    attachment (gestures, automation and undo behave as the host expects); every display shows a
    real measurement handed in by the editor's timer. Interaction is the same everywhere:
      drag (up / right increases), Shift + drag = fine, mouse wheel, double-click = default,
      right-click = menu (enter a value, default, and the host's own parameter menu). */
namespace vp::ui
{
void showParameterMenu (juce::Component& owner, juce::RangedAudioParameter& param);
void editParameterText (juce::Component& owner, juce::RangedAudioParameter& param, juce::Rectangle<int> where);

//==============================================================================
/** Slider with relative drag, Shift = fine, wheel, double-click reset, right-click menu. */
class ParamSlider : public juce::Slider
{
public:
    ParamSlider (juce::RangedAudioParameter& p, juce::Slider::SliderStyle style);
    ~ParamSlider() override;

    juce::RangedAudioParameter& param;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

protected:
    float pixelsForFullRange = 260.0f;

private:
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
    juce::Point<float> lastPos;
    bool dragging = false;
};

/** The mockup's knob: dark body, violet value arc over a dark track, white pointer dot. The value
    ("62 %") shows inside the body while the knob is hovered or dragged. */
class Knob final : public ParamSlider
{
public:
    explicit Knob (juce::RangedAudioParameter&);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    /** Drawn dimmed (still operable): De-bleed while SC is off. */
    void setDimmed (bool d) { if (dimmed != d) { dimmed = d; repaint(); } }

private:
    bool dimmed = false;
};

//==============================================================================
/** On / off switch for a bool parameter: a pill track, the thumb left (off, grey) or right (on, white
    on the violet track). Click toggles; right-click opens the parameter menu. */
class Switch final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Switch (juce::RangedAudioParameter&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    bool isOn() const noexcept { return on; }

private:
    juce::RangedAudioParameter& param;
    juce::ParameterAttachment attachment;
    bool on = false;
};

//==============================================================================
/** What a cleaning stage takes away now: a violet bar (0 .. -24 dB) and "-12.6 dB". A status text
    ("SC OFF") replaces the number when the stage cannot work; a warning status ("NO BEAT") is amber. */
class ReductionBar final : public juce::Component, public juce::SettableTooltipClient
{
public:
    void paint (juce::Graphics&) override;
    void setValue (float db, const juce::String& status = {}, bool warning = false);

    static constexpr float kRangeDb = 24.0f;

private:
    float valueDb = 0.0f;
    juce::String status;
    bool warning = false;
};

//==============================================================================
/** VOCAL STAGING: toggles the staging parameter. Off: dim outline, grey dot. Learning: the dot
    pulses. Staged: the dot is lit and the applied gain shows at the right. Double-click: learn again. */
class StagingButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit StagingButton (juce::RangedAudioParameter&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    /** Called by the editor's timer: what staging has measured and the gain it applies now. */
    void setStatus (float learnedSeconds, float gainDb, double timeSeconds);
    std::function<void()> onRelearn;

    static constexpr float kLearnSeconds = 5.0f;     // "learning" until this much singing was measured

private:
    juce::RangedAudioParameter& param;
    juce::ParameterAttachment attachment;
    bool on = false;
    float learned = 0.0f, gain = 0.0f, pulse = 1.0f;
};

//==============================================================================
/** Segmented RMS meter of the staged vocal, -48 .. 0 dB (1 dB per segment), with the staging
    target as a white marker: drag it to set the target, double-click for -18 dB. */
class RmsMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit RmsMeter (juce::RangedAudioParameter& target);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    /** Called by the editor's timer: the staged vocal's RMS (dBFS). */
    void setLevel (float db);

    static constexpr float kMinDb = -48.0f;
    static constexpr int kSegments = 48;

private:
    juce::Rectangle<float> segmentsArea() const;
    float xForDb (float db) const;
    float dbForX (float x) const;
    bool nearMarker (juce::Point<float>) const;

    juce::RangedAudioParameter& target;
    juce::ParameterAttachment attachment;
    float targetDb = -18.0f, levelDb = -120.0f;
    bool draggingMarker = false, hoverMarker = false;
};
}
