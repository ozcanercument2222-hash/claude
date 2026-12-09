#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** SUBMARIN design tokens: colours, type, sizes. The layout is designed on a 960 x 540 canvas
    (measured from the approved mockup, 1672 x 941, scale 0.5742) and the whole canvas is scaled. */
namespace sbm::ui
{
namespace col
{
    inline const juce::Colour bg          { 0xff010612 };
    inline const juce::Colour header      { 0xff020713 };
    inline const juce::Colour headerTab   { 0xff030a19 };
    inline const juce::Colour displayTop  { 0xff01040c };
    inline const juce::Colour displayBot  { 0xff04173f };
    inline const juce::Colour panelTop    { 0xff050f28 };
    inline const juce::Colour panelBot    { 0xff020818 };
    inline const juce::Colour edge        { 0xff13244a };   // panel outlines
    inline const juce::Colour edgeGlow    { 0xff0b49d6 };   // the bottom panel's lit rim
    inline const juce::Colour divider     { 0xff1b2649 };
    inline const juce::Colour gridFaint   { 0xff0b1833 };
    inline const juce::Colour gridMajor   { 0xff182a55 };
    inline const juce::Colour zeroLine    { 0xff12347e };
    inline const juce::Colour well        { 0xff02050d };   // pill / selector fill
    inline const juce::Colour wellEdge    { 0xff1a2a52 };

    inline const juce::Colour accent      { 0xff1a7dff };
    inline const juce::Colour accentHot   { 0xff3fb6ff };
    inline const juce::Colour accentCyan  { 0xff38d0ff };
    inline const juce::Colour accentDeep  { 0xff0b3fb8 };
    inline const juce::Colour nodeRing    { 0xffe1f8ff };

    inline const juce::Colour text        { 0xffe6edf8 };
    inline const juce::Colour textSoft    { 0xffc3cde2 };
    inline const juce::Colour textDim     { 0xff8496b8 };
    inline const juce::Colour textFaint   { 0xff566a92 };   // 3:1 or more on every surface (graphics, off states)

    inline const juce::Colour knobTrack   { 0xff07102a };
    inline const juce::Colour knobTop     { 0xff1c2436 };
    inline const juce::Colour knobBot     { 0xff04060c };
    inline const juce::Colour pointer     { 0xffeaf0fa };
}

namespace dims
{
    constexpr int width = 960, height = 540;
}

enum class Weight { regular = 0, medium, semibold };

juce::Font font (float height, Weight = Weight::regular);

/** Text with letter spacing (tracking in em). */
void drawTracked (juce::Graphics&, const juce::String&, juce::Rectangle<float>, float size, juce::Colour,
                  juce::Justification = juce::Justification::centred, float tracking = 0.0f, Weight = Weight::regular);

/** A line or shape drawn with a soft glow: wide faint strokes under the solid one. */
void strokeWithGlow (juce::Graphics&, const juce::Path&, float width, juce::Colour core, juce::Colour glow, float glowAmount = 1.0f);

/** Popup menus, tooltips and dialogs in the plug-in's colours and font. */
class Look final : public juce::LookAndFeel_V4
{
public:
    Look();
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
    juce::Font getAlertWindowTitleFont() override { return font (16.0f, Weight::semibold); }
    juce::Font getAlertWindowMessageFont() override { return font (14.0f); }
    juce::Font getAlertWindowFont() override { return font (13.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (13.0f, Weight::medium); }
    void drawCornerResizer (juce::Graphics&, int w, int h, bool isMouseOver, bool isMouseDragging) override;
};
}
