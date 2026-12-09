#pragma once
//==============================================================================
//  Vektorel ikonlar ve VOXERA logosu (her olcekte keskin; emoji / font glifi yok)
//==============================================================================
#include "Theme.h"

namespace vui::icons
{
inline juce::PathStrokeType stroke (float w)
{
    return juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
}

/** "VOXERA" wordmark: centre-lines on a kLogoW x kLogoH grid, stroked 5.4 px (mitred, butt caps). drawLogo()
    clips the stroke to the 0..26 band, so the diagonals end flat on the cap line and the baseline, and V / A
    get a flat point. */
constexpr float kLogoW = 178.0f, kLogoH = 26.0f;

inline juce::Path logoPath()
{
    juce::Path p;
    float x = 0.0f;
    // V (flat point 13..17 after the clip)
    p.startNewSubPath (x + 1.02f, -4.0f);
    p.lineTo (x + 15.0f, 23.96f);
    p.lineTo (x + 28.98f, -4.0f);
    x += 30.0f + 3.5f;
    // O: a circle, outer diameter 26
    p.addEllipse (x + 2.7f, 2.7f, 20.6f, 20.6f);
    x += 26.0f + 3.5f;
    // X
    p.startNewSubPath (x + 0.39f, -4.0f);
    p.lineTo (x + 25.61f, 30.0f);
    p.startNewSubPath (x + 25.61f, -4.0f);
    p.lineTo (x + 0.39f, 30.0f);
    x += 26.0f + 6.0f;
    // E
    p.startNewSubPath (x + 20.0f, 2.7f);
    p.lineTo (x + 2.7f, 2.7f);
    p.lineTo (x + 2.7f, 23.3f);
    p.lineTo (x + 20.0f, 23.3f);
    p.startNewSubPath (x + 2.7f, 13.0f);
    p.lineTo (x + 18.0f, 13.0f);
    x += 20.0f + 6.0f;
    // R: bowl with the same corner radius on both sides, straight leg
    const float r = 5.0f;
    p.startNewSubPath (x + 2.7f, 30.0f);
    p.lineTo (x + 2.7f, 2.7f);
    p.lineTo (x + 20.3f - r, 2.7f);
    p.quadraticTo (x + 20.3f, 2.7f, x + 20.3f, 2.7f + r);
    p.lineTo (x + 20.3f, 13.0f - r);
    p.quadraticTo (x + 20.3f, 13.0f, x + 20.3f - r, 13.0f);
    p.lineTo (x + 2.7f, 13.0f);
    p.startNewSubPath (x + 11.5f, 13.0f);
    p.lineTo (x + 20.3f, 30.0f);
    x += 23.0f + 4.0f;
    // A: the V turned over, crossbar below the middle
    p.startNewSubPath (x + 1.02f, 30.0f);
    p.lineTo (x + 15.0f, 2.04f);
    p.lineTo (x + 28.98f, 30.0f);
    p.startNewSubPath (x + 7.0f, 17.5f);
    p.lineTo (x + 23.0f, 17.5f);
    return p;
}

/** Metallic VOXERA wordmark; `area` gives the top-left corner and the height (width follows: kLogoW / kLogoH). */
inline void drawLogo (juce::Graphics& g, juce::Rectangle<float> area, float brightness = 1.0f)
{
    const float s = area.getHeight() / kLogoH;
    juce::Path outline;
    juce::PathStrokeType (5.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt).createStrokedPath (outline, logoPath());
    outline.applyTransform (juce::AffineTransform::scale (s).translated (area.getX(), area.getY()));
    // cap line and baseline: every stroke ends flat on them
    const juce::Rectangle<float> band (area.getX() - 2.0f * s, area.getY(), (kLogoW + 4.0f) * s, area.getHeight());
    auto fillInside = [&g, &outline] (juce::Rectangle<float> clip, float dy)
    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path c;
        c.addRectangle (clip);
        g.reduceClipRegion (c);
        g.fillPath (outline, juce::AffineTransform::translation (0.0f, dy));
    };

    if (brightness > 0.6f)
    {
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        fillInside (band.translated (0.0f, 1.5f), 1.5f);
    }

    juce::ColourGradient grad (juce::Colour (0xffdcdbe1).withMultipliedBrightness (brightness), band.getX(), band.getY(),
                               juce::Colour (0xff86858d).withMultipliedBrightness (brightness), band.getX(), band.getBottom(), false);
    grad.addColour (0.45, juce::Colour (0xffbab9c1).withMultipliedBrightness (brightness));
    grad.addColour (0.56, juce::Colour (0xff9c9ba3).withMultipliedBrightness (brightness));
    g.setGradientFill (grad);
    fillInside (band, 0.0f);
}

inline juce::Path chevron (bool right, float size = 8.0f)
{
    juce::Path p;
    const float d = right ? 1.0f : -1.0f;
    p.startNewSubPath (-0.5f * size * d, -size);
    p.lineTo (0.5f * size * d, 0.0f);
    p.lineTo (-0.5f * size * d, size);
    return p;
}

inline juce::Path chevronDown (float w = 7.0f, float h = 4.5f)
{
    juce::Path p;
    p.startNewSubPath (-w, -h * 0.5f);
    p.lineTo (0.0f, h * 0.5f + 0.5f);
    p.lineTo (w, -h * 0.5f);
    return p;
}

inline juce::Path download()
{
    juce::Path p;
    p.startNewSubPath (0.0f, -12.0f);
    p.lineTo (0.0f, 4.0f);
    p.startNewSubPath (-6.5f, -2.5f);
    p.lineTo (0.0f, 4.0f);
    p.lineTo (6.5f, -2.5f);
    p.startNewSubPath (-12.0f, 3.5f);
    p.lineTo (-12.0f, 10.5f);
    p.lineTo (12.0f, 10.5f);
    p.lineTo (12.0f, 3.5f);
    return p;
}

inline juce::Path windowIcon()
{
    juce::Path p;
    p.addRoundedRectangle (-15.0f, -12.0f, 30.0f, 24.0f, 5.0f);
    p.startNewSubPath (8.5f, -6.5f);
    p.lineTo (8.5f, 6.5f);
    return p;
}

inline juce::Path gear()
{
    juce::Path p;
    const int teeth = 8;
    const int steps = 160;
    for (int i = 0; i <= steps; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * (float) i / (float) steps;
        const float wave = 0.5f + 0.5f * std::cos (a * (float) teeth);
        const float r = 10.6f + 3.0f * std::pow (wave, 2.2f);
        const auto pt = juce::Point<float> (r * std::sin (a), -r * std::cos (a));
        if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
    }
    p.closeSubPath();
    return p;
}

inline juce::Path pulse()
{
    juce::Path p;
    p.startNewSubPath (-9.0f, 0.5f);
    p.lineTo (-4.5f, 0.5f);
    p.lineTo (-2.0f, -5.0f);
    p.lineTo (1.5f, 5.5f);
    p.lineTo (3.5f, -0.5f);
    p.lineTo (9.0f, -0.5f);
    return p;
}

/** Padlock (stroked): a locked automatic key. About 12 x 15 units, centred on 0. */
inline juce::Path padlock()
{
    juce::Path p;
    p.addRoundedRectangle (-6.0f, -1.5f, 12.0f, 9.0f, 1.8f);
    p.startNewSubPath (-3.6f, -1.5f);
    p.lineTo (-3.6f, -4.0f);
    p.addCentredArc (0.0f, -4.0f, 3.6f, 3.4f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
    p.lineTo (3.6f, -1.5f);
    return p;
}

inline void drawCentred (juce::Graphics& g, const juce::Path& p, juce::Point<float> c, juce::Colour colour, float width, float scale = 1.0f)
{
    g.setColour (colour);
    g.strokePath (p, stroke (width), juce::AffineTransform::scale (scale).translated (c));
}
} // namespace vui::icons
