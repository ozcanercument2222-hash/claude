#pragma once

#include "Presets.h"
#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>

/** SUBMARIN controls. Every control is bound to a real parameter (host gestures, automation) and
    records one undo step per user gesture through SoundManager::checkpoint. Interaction is the same
    everywhere: drag (up / right increases), Shift = fine, mouse wheel, double-click = default,
    right-click = menu (enter a value, default, the host's own parameter menu). */
namespace sbm::ui
{
void showParameterMenu (juce::Component& owner, juce::RangedAudioParameter&, SoundManager&);
void editParameterText (juce::Component& owner, juce::RangedAudioParameter&, juce::Rectangle<int> where, SoundManager&);
/** Sets a parameter as one complete host gesture. */
void setParameter (juce::RangedAudioParameter&, float plainValue);

//==============================================================================
/** The mockup's knob: dark body, glowing blue value arc, white pointer; the label and the value
    ("6.0 %") sit under it. Bipolar knobs (Output) draw the arc from the centre. */
class Knob final : public juce::Slider
{
public:
    Knob (juce::RangedAudioParameter&, SoundManager&, const juce::String& label, bool bipolar);
    ~Knob() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    /** Size of the component on the design canvas; the knob's centre is at (kWidth / 2, kCentreY). */
    static constexpr float kWidth = 150.0f, kHeight = 156.0f, kCentreY = 62.0f;

    juce::RangedAudioParameter& param;

private:
    SoundManager& sounds;
    juce::String label;
    bool bipolar;
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
    juce::Point<float> lastPos;
    bool dragging = false;
};

//==============================================================================
/** Two (or more) segments for a choice parameter; the selected one is a lit blue pill. */
class Segmented final : public juce::Component, public juce::SettableTooltipClient
{
public:
    /** `indices[i]` is the parameter's choice index shown by segment i (left to right). */
    Segmented (juce::RangedAudioParameter&, SoundManager&, juce::StringArray labels, std::vector<int> indices);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void setDimmed (bool d) { if (dimmed != d) { dimmed = d; repaint(); } }

private:
    int segmentAt (juce::Point<float>) const;

    juce::RangedAudioParameter& param;
    SoundManager& sounds;
    juce::StringArray labels;
    std::vector<int> indices;
    juce::ParameterAttachment attachment;
    int value = 0, hover = -1;
    bool dimmed = false;
};

//==============================================================================
/** ‹ Classic ›: steps through a choice parameter; the name opens the full list. */
class Selector final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Selector (juce::RangedAudioParameter&, SoundManager&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void step (int delta);
    int zoneAt (juce::Point<float>) const;   // -1 left arrow, 0 name, 1 right arrow

    juce::RangedAudioParameter& param;
    SoundManager& sounds;
    juce::ParameterAttachment attachment;
    int value = 0, hover = -2;
};

//==============================================================================
/** Header item: a text or an icon that does something when clicked. */
class Action final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Icon { none, undo, redo, menu };

    Action (const juce::String& text, Icon icon = Icon::none);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void enablementChanged() override { repaint(); }

    /** For "A/B": the letter of the active slot is lit. */
    void setHighlight (int index) { if (highlight != index) { highlight = index; repaint(); } }
    void setText (const juce::String& t) { if (text != t) { text = t; repaint(); } }

    std::function<void()> onClick;

private:
    juce::String text;
    Icon icon;
    int highlight = -1;
};

//==============================================================================
/** ◀ Default Preset ▶ : previous / next, the name opens the preset menu (factory, user, save). */
class PresetBar final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit PresetBar (SoundManager&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void refresh();

    /** Opens the "save preset" dialog. */
    void savePresetDialog();

private:
    int zoneAt (juce::Point<float>) const;
    void showMenu();

    SoundManager& sounds;
    juce::String name;
    bool modified = false;
    int hover = -2;
};

//==============================================================================
/** A pill with an icon, a text and an on/off dot (Analyzer), or a text with a dot (Auto Gain). */
class Toggle final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Style { analyzer, plain };

    Toggle (const juce::String& text, Style);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void setOn (bool o) { if (on != o) { on = o; repaint(); } }
    bool isOn() const noexcept { return on; }

    std::function<void()> onClick;

private:
    juce::String text;
    Style style;
    bool on = false;
};

/** Toggle bound to a bool parameter. */
class ParamToggle final : public juce::Component, public juce::SettableTooltipClient
{
public:
    ParamToggle (juce::RangedAudioParameter&, SoundManager&, const juce::String& text);
    void resized() override { toggle.setBounds (getLocalBounds()); }

private:
    juce::RangedAudioParameter& param;
    SoundManager& sounds;
    Toggle toggle;
    juce::ParameterAttachment attachment;
};

//==============================================================================
/** "∿ EQ Pre ⌄": the EQ's placement (Pre / Post / Off) and Reset EQ. */
class EqMenuPill final : public juce::Component, public juce::SettableTooltipClient
{
public:
    EqMenuPill (juce::RangedAudioParameter& place, SoundManager&, std::function<void()> resetEq);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    juce::RangedAudioParameter& param;
    SoundManager& sounds;
    std::function<void()> resetEq;
    juce::ParameterAttachment attachment;
    int value = 0;
};
}
