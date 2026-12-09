#include "UI/Theme.h"

#include "BinaryData.h"

namespace sbm::ui
{
juce::Font font (float height, Weight weight)
{
    static const juce::Typeface::Ptr faces[] = {
        juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize),
        juce::Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize),
        juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize) };
    return juce::Font (juce::FontOptions (faces[(int) weight]).withHeight (height));
}

void drawTracked (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, float size, juce::Colour colour,
                  juce::Justification just, float tracking, Weight weight)
{
    g.setColour (colour);
    g.setFont (font (size, weight).withExtraKerningFactor (tracking));
    g.drawText (text, area, just, false);
}

void strokeWithGlow (juce::Graphics& g, const juce::Path& p, float width, juce::Colour core, juce::Colour glow, float amount)
{
    const juce::PathStrokeType::JointStyle joint = juce::PathStrokeType::curved;
    g.setColour (glow.withMultipliedAlpha (0.06f * amount));
    g.strokePath (p, juce::PathStrokeType (width * 6.0f, joint, juce::PathStrokeType::rounded));
    g.setColour (glow.withMultipliedAlpha (0.12f * amount));
    g.strokePath (p, juce::PathStrokeType (width * 3.4f, joint, juce::PathStrokeType::rounded));
    g.setColour (glow.withMultipliedAlpha (0.28f * amount));
    g.strokePath (p, juce::PathStrokeType (width * 1.9f, joint, juce::PathStrokeType::rounded));
    g.setColour (core);
    g.strokePath (p, juce::PathStrokeType (width, joint, juce::PathStrokeType::rounded));
}

Look::Look()
{
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff060d1f));
    setColour (juce::PopupMenu::textColourId, col::text);
    setColour (juce::PopupMenu::headerTextColourId, col::textDim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, col::accent.withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff081127));
    setColour (juce::TooltipWindow::textColourId, col::text);
    setColour (juce::TooltipWindow::outlineColourId, col::wellEdge);
    setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xff060d1f));
    setColour (juce::AlertWindow::textColourId, col::text);
    setColour (juce::AlertWindow::outlineColourId, col::wellEdge);
    setColour (juce::TextEditor::backgroundColourId, col::well);
    setColour (juce::TextEditor::textColourId, col::text);
    setColour (juce::TextEditor::outlineColourId, col::wellEdge);
    setColour (juce::TextEditor::focusedOutlineColourId, col::accent);
    setColour (juce::TextEditor::highlightColourId, col::accent.withAlpha (0.4f));
    setColour (juce::CaretComponent::caretColourId, col::accentHot);
    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0b1a3c));
    setColour (juce::TextButton::buttonOnColourId, col::accent);
    setColour (juce::TextButton::textColourOffId, col::text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::ComboBox::outlineColourId, col::wellEdge);
}

juce::Font Look::getPopupMenuFont()
{
    return font (14.0f);
}

void Look::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
    g.setColour (col::wellEdge);
    g.drawRect (0, 0, width, height, 1);
}

juce::Rectangle<int> Look::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea)
{
    juce::AttributedString s;
    s.append (tipText, font (13.0f), col::text);
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (s, 320.0f);
    const int w = (int) layout.getWidth() + 22, h = (int) layout.getHeight() + 14;
    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6, w, h)
        .constrainedWithin (parentArea);
}

void Look::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto b = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    g.setColour (findColour (juce::TooltipWindow::backgroundColourId));
    g.fillRoundedRectangle (b, 5.0f);
    g.setColour (findColour (juce::TooltipWindow::outlineColourId));
    g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, 1.0f);
    juce::AttributedString s;
    s.append (text, font (13.0f), col::text);
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (s, 320.0f);
    layout.draw (g, b.reduced (11.0f, 7.0f));
}

void Look::drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool dragging)
{
    const float s = (float) juce::jmin (w, h);
    g.setColour ((over || dragging ? col::textSoft : col::textFaint).withAlpha (0.8f));
    for (float i = 0.3f; i < 1.0f; i += 0.3f)
        g.drawLine ((float) w - s * i, (float) h - 2.0f, (float) w - 2.0f, (float) h - s * i, 1.2f);
}
}
