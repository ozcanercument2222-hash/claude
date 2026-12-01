#include "UI/Theme.h"

#include "BinaryData.h"

namespace vp::ui
{
juce::Font font (float height, Weight weight)
{
    static const juce::Typeface::Ptr faces[] = {
        juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize),
        juce::Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize),
        juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize)
    };
    return juce::Font (juce::FontOptions (faces[(int) weight]).withHeight (height));
}

void drawTracked (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, float size, juce::Colour colour,
                  juce::Justification just, float tracking, Weight weight)
{
    auto f = font (size, weight).withExtraKerningFactor (tracking);
    g.setColour (colour);
    g.setFont (f);
    g.drawText (text, area, just, false);
}

//==============================================================================
namespace
{
    juce::TextLayout tooltipLayout (const juce::String& text, float maxWidth)
    {
        juce::AttributedString s;
        s.setJustification (juce::Justification::topLeft);
        s.append (text, font (13.0f, Weight::regular), col::text);
        juce::TextLayout tl;
        tl.createLayoutWithBalancedLineLengths (s, maxWidth);
        return tl;
    }
}

Look::Look()
{
    setColour (juce::PopupMenu::backgroundColourId, col::frameTop);
    setColour (juce::PopupMenu::textColourId, col::text);
    setColour (juce::PopupMenu::headerTextColourId, col::textDim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, col::accent.withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId, col::text);
    setColour (juce::TooltipWindow::backgroundColourId, col::bodyHi);
    setColour (juce::TooltipWindow::textColourId, col::text);
    setColour (juce::TooltipWindow::outlineColourId, col::edge);
}

void Look::drawCornerResizer (juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging)
{
    // three short diagonal strokes inside the frame's rounded corner
    g.setColour ((isMouseOver || isMouseDragging) ? col::accentHot : col::textFaint.withAlpha (0.6f));
    const float s = (float) std::min (w, h);
    for (int i = 1; i <= 3; ++i)
    {
        const float d = s * (0.22f * (float) i);
        g.drawLine ((float) w - d - 5.0f, (float) h - 5.0f, (float) w - 5.0f, (float) h - d - 5.0f, 1.2f);
    }
}

juce::Rectangle<int> Look::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea)
{
    const auto tl = tooltipLayout (tipText, 320.0f);
    const int w = (int) std::ceil (tl.getWidth()) + 20, h = (int) std::ceil (tl.getHeight()) + 14;
    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6, w, h)
        .constrainedWithin (parentArea);
}

void Look::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto b = juce::Rectangle<float> ((float) width, (float) height);
    g.setColour (col::bodyHi);
    g.fillRoundedRectangle (b, 5.0f);
    g.setColour (col::edge);
    g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, 1.0f);
    tooltipLayout (text, 320.0f).draw (g, b.reduced (10.0f, 7.0f));
}

juce::Font Look::getPopupMenuFont()
{
    return font (14.0f, Weight::regular);
}
}
