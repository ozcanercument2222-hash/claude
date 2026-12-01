#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Vocal Prep design tokens and drawing helpers (from the approved mockup).

    Design brief
      Concept     a calm, precise vocal-cleaning tool: near-black surfaces, one violet accent for
                  everything live (value arcs, reduction bars, the RMS meter, the staging button),
                  white for the pointer dots and the target marker.
      Hero        the four cleaning knobs (equal rank); second tier the VOCAL STAGING button and its
                  RMS meter; third tier the SC / ZERO LATENCY switches.
      Canvas      960 x 540 logical pixels (16:9, the mockup's proportions, measured from it), scaled
                  as a whole (70 - 160 %); sizes below are logical pixels on a 4 px grid.
      Type        Inter (SIL OFL, embedded): title 40 px SemiBold tracked, labels 17 px Medium,
                  values 14 px Regular with tabular digits. */
namespace vp::ui
{
namespace col
{
    inline const juce::Colour bg        { 0xff060608 };   // around the frame
    inline const juce::Colour frameTop  { 0xff101014 };
    inline const juce::Colour frameBot  { 0xff0b0b0e };
    inline const juce::Colour edge      { 0xff24242c };   // frame border
    inline const juce::Colour divider   { 0xff1d1d24 };   // section lines
    inline const juce::Colour bodyHi    { 0xff222229 };   // knob body (top)
    inline const juce::Colour bodyLo    { 0xff141418 };   // knob body (bottom)
    inline const juce::Colour track     { 0xff26262e };   // unfilled arcs, bar tracks, switch tracks
    inline const juce::Colour segOff    { 0xff1f1f27 };   // unlit meter segments
    inline const juce::Colour accent    { 0xff7c5cff };   // value arcs, fills, lit state
    inline const juce::Colour accentHot { 0xff9d86ff };   // dragging / hover
    inline const juce::Colour accentDim { 0xff3a2f72 };   // the staging button when off
    inline const juce::Colour text      { 0xfff1f1f5 };   // primary text, pointer dots
    inline const juce::Colour textDim   { 0xffa0a0ac };   // values, secondary labels
    inline const juce::Colour textFaint { 0xff6e6e7a };   // disabled / hints
    inline const juce::Colour warn      { 0xffffb547 };   // SC on but no beat arriving; hot RMS
    inline const juce::Colour danger    { 0xffff5468 };   // RMS near 0 dBFS
}

namespace dims
{
    constexpr int width = 960, height = 540;
    constexpr float frameCorner = 10.0f, buttonCorner = 6.0f;
}

enum class Weight { regular, medium, semibold };

/** Embedded Inter faces (loaded once, message thread). */
juce::Font font (float height, Weight weight = Weight::regular);

/** Text with extra letter spacing. */
void drawTracked (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, float size, juce::Colour colour,
                  juce::Justification just = juce::Justification::centredLeft, float tracking = 0.06f, Weight weight = Weight::semibold);

inline void drawText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, float size, juce::Colour colour,
                      juce::Justification just = juce::Justification::centred, Weight weight = Weight::regular)
{
    g.setColour (colour);
    g.setFont (font (size, weight));
    g.drawFittedText (text, area.getSmallestIntegerContainer(), just, 1, 0.85f);
}

/** The plug-in's look for what JUCE draws itself: tooltips, pop-up menus, the resize corner. */
class Look final : public juce::LookAndFeel_V4
{
public:
    Look();
    void drawCornerResizer (juce::Graphics&, int w, int h, bool isMouseOver, bool isMouseDragging) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
    juce::Font getPopupMenuFont() override;
};

/** Gain / reduction as text: "-12.6 dB", "0.0 dB", "+3.5 dB". */
inline juce::String formatDb (float db, bool plus = false)
{
    const float v = std::abs (db) < 0.05f ? 0.0f : db;
    return (plus && v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB";
}
}
