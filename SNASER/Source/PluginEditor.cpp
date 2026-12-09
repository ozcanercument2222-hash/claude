#include "PluginEditor.h"
#include "BinaryData.h"

namespace
{
    juce::Rectangle<float> box (float l, float t, float r, float b) { return juce::Rectangle<float>::leftTopRightBottom (l, t, r, b); }

    // Geometry of the mockup, in its own pixels (1254 x 1254)
    constexpr float kArtSize = 1254.0f;
    constexpr float kKnobX = 626.9f, kKnobY = 654.5f;                       // pointer pivot
    constexpr float kArcX = 628.5f, kArcY = 670.4f, kArcR = 256.0f;          // the arc's own circle
    constexpr float kArcStartDeg = -136.346f, kArcEndDeg = 138.199f;
    constexpr float kPointerInner = 103.0f, kPointerOuter = 206.0f, kPointerWidth = 14.0f;
    constexpr float kKnobHitRadius = 292.0f;
    constexpr float kLabelCentreX = 628.5f, kLabelBaseline = 1002.0f, kLabelCap = 26.0f, kLabelWidth = 173.0f, kLabelMaxWidth = 226.0f;
    constexpr float kInLeft = 95.0f, kOutRight = 1165.0f, kReadoutBaseline = 1110.0f, kReadoutCap = 28.0f, kReadoutWidth = 137.0f;
    const juce::Point<float> kWaveCentre { 105.5f, 78.5f }, kPowerCentre { 1143.0f, 83.5f };

    const juce::Colour kGreen { 0xff5afd05 }, kGreenSoft { 0xffb8ff8a }, kTip { 0xfff4fff0 }, kPointerOff { 0xff8a8f88 };
    const juce::Colour kText { 0xffe0e0e0 }, kTextValue { 0xfff6f6f6 }, kTextListen { 0xff76ff45 }, kTextBypass { 0xff8e8e8e }, kClip { 0xffff5a4e };

    constexpr float kTextNarrowing = 0.80f, kTextEmbolden = 0.06f;      // Michroma -> the mockup's lettering
    constexpr float kMeterFloorDb = -60.0f;
    constexpr double kHoldSeconds = 1.5, kClipSeconds = 2.0;

    float pointerAngle (float v) { return juce::degreesToRadians (-135.0f + 270.0f * v); }

    /** Where the pointer's ray meets the arc's circle, as an angle around the arc's own centre
        (the painted arc is not concentric with the knob). */
    float rayToArcAngle (float theta)
    {
        const float dx = std::sin (theta), dy = -std::cos (theta);
        const float ox = kKnobX - kArcX, oy = kKnobY - kArcY;
        const float b = ox * dx + oy * dy, c = ox * ox + oy * oy - kArcR * kArcR;
        const float t = -b + std::sqrt (juce::jmax (0.0f, b * b - c));
        return std::atan2 (ox + t * dx, -(oy + t * dy));
    }

    /** End of the lit arc for a value, stretched so that 0 and 1 land exactly on the art's arc ends. */
    float arcAngle (float v)
    {
        const float a0 = rayToArcAngle (pointerAngle (0.0f)), a1 = rayToArcAngle (pointerAngle (1.0f));
        const float t = (rayToArcAngle (pointerAngle (v)) - a0) / (a1 - a0);
        return juce::degreesToRadians (kArcStartDeg + t * (kArcEndDeg - kArcStartDeg));
    }

    juce::Image loadImage (const void* data, int size) { return juce::ImageCache::getFromMemory (data, size); }

    //==========================================================================
    // Area-average downscaling (bilinear when enlarging), done once per size: JUCE's own resampler
    // would alias when the 1200 px art is drawn at 300 px.
    struct Tap { int index; float weight; };

    std::vector<std::vector<Tap>> makeTaps (int from, int to)
    {
        std::vector<std::vector<Tap>> taps ((size_t) to);
        const double scale = (double) from / to;
        for (int i = 0; i < to; ++i)
        {
            auto& t = taps[(size_t) i];
            if (scale >= 1.0)
            {
                const double a = i * scale, b = (i + 1) * scale;
                for (int j = (int) std::floor (a); j < (int) std::ceil (b) && j < from; ++j)
                {
                    const double w = std::min (b, j + 1.0) - std::max (a, (double) j);
                    if (w > 0.0)
                        t.push_back ({ j, (float) (w / scale) });
                }
            }
            else
            {
                const double p = (i + 0.5) * scale - 0.5;
                const int j0 = (int) std::floor (p);
                const float f = (float) (p - j0);
                t.push_back ({ juce::jlimit (0, from - 1, j0), 1.0f - f });
                t.push_back ({ juce::jlimit (0, from - 1, j0 + 1), f });
            }
        }
        return taps;
    }

    juce::Image scaleImage (const juce::Image& src, int dw, int dh)
    {
        dw = juce::jmax (1, dw);
        dh = juce::jmax (1, dh);
        const int sw = src.getWidth(), sh = src.getHeight();
        if (sw <= 0 || sh <= 0)
            return {};

        std::vector<float> in ((size_t) sw * (size_t) sh * 4);       // premultiplied RGBA
        {
            const juce::Image::BitmapData bd (src, juce::Image::BitmapData::readOnly);
            for (int y = 0; y < sh; ++y)
                for (int x = 0; x < sw; ++x)
                {
                    const auto c = bd.getPixelColour (x, y);
                    const float a = c.getFloatAlpha();
                    float* p = &in[((size_t) y * (size_t) sw + (size_t) x) * 4];
                    p[0] = c.getFloatRed() * a;
                    p[1] = c.getFloatGreen() * a;
                    p[2] = c.getFloatBlue() * a;
                    p[3] = a;
                }
        }

        const auto tx = makeTaps (sw, dw), ty = makeTaps (sh, dh);
        std::vector<float> mid ((size_t) dw * (size_t) sh * 4, 0.0f);
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < dw; ++x)
            {
                float* o = &mid[((size_t) y * (size_t) dw + (size_t) x) * 4];
                for (const auto& t : tx[(size_t) x])
                {
                    const float* p = &in[((size_t) y * (size_t) sw + (size_t) t.index) * 4];
                    for (int c = 0; c < 4; ++c)
                        o[c] += t.weight * p[c];
                }
            }

        std::vector<float> out ((size_t) dw * (size_t) dh * 4, 0.0f);
        for (int y = 0; y < dh; ++y)
            for (const auto& t : ty[(size_t) y])
            {
                const float* p = &mid[(size_t) t.index * (size_t) dw * 4];
                float* o = &out[(size_t) y * (size_t) dw * 4];
                for (size_t i = 0; i < (size_t) dw * 4; ++i)
                    o[i] += t.weight * p[i];
            }

        juce::Image dst (juce::Image::ARGB, dw, dh, true);
        juce::Image::BitmapData bd (dst, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < dh; ++y)
            for (int x = 0; x < dw; ++x)
            {
                const float* p = &out[((size_t) y * (size_t) dw + (size_t) x) * 4];
                const float a = juce::jlimit (0.0f, 1.0f, p[3]);
                if (a <= 1.0e-4f)
                    bd.setPixelColour (x, y, juce::Colours::transparentBlack);
                else
                    bd.setPixelColour (x, y, juce::Colour::fromFloatRGBA (juce::jlimit (0.0f, 1.0f, p[0] / a),
                                                                          juce::jlimit (0.0f, 1.0f, p[1] / a),
                                                                          juce::jlimit (0.0f, 1.0f, p[2] / a), a));
            }
        return dst;
    }

    juce::Rectangle<float> inkBounds (const juce::Font& font, const juce::String& text)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (font, text, 0.0f, 0.0f);
        juce::Path p;
        ga.createPath (p);
        return p.getBounds();
    }

    juce::String formatDb (float db)
    {
        if (db <= kMeterFloorDb)
            return juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e dB"));       // "-inf dB"
        const float shown = std::abs (db) < 0.05f ? 0.0f : db;
        return (shown > 0.0f ? "+" : "") + juce::String (shown, 1) + " dB";
    }
}

namespace sns::ui
{
//==============================================================================
AmountKnob::AmountKnob (juce::RangedAudioParameter& p)
    : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox),
      param (p),
      attachment (p, *this)
{
    setDoubleClickReturnValue (true, (double) p.convertFrom0to1 (p.getDefaultValue()));
    setScrollWheelEnabled (true);
    setPopupMenuEnabled (false);
    setWantsKeyboardFocus (false);
    setSliderSnapsToMousePosition (false);
    setTitle ("Amount");
    setTooltip ("De-ess amount. Drag, Shift for fine steps, double-click to reset, right-click for more.");
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

bool AmountKnob::hitTest (int x, int y)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    return c.getDistanceFrom ({ (float) x, (float) y }) <= getWidth() * 0.5f;
}

void AmountKnob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (onRightClick)
            onRightClick();
        return;
    }
    dragging = e.mods.isLeftButtonDown();
    lastPos = e.position;
    juce::Slider::mouseDown (e);                    // begins the host gesture
}

void AmountKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging || ! isEnabled())
        return;
    const auto delta = e.position - lastPos;
    lastPos = e.position;
    const float pixels = 220.0f * (e.mods.isShiftDown() ? 8.0f : 1.0f);
    const double pos = juce::jlimit (0.0, 1.0, valueToProportionOfLength (getValue()) + (double) ((delta.x - delta.y) / pixels));
    setValue (proportionOfLengthToValue (pos), juce::sendNotificationSync);
}

void AmountKnob::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging)
        return;
    dragging = false;
    juce::Slider::mouseUp (e);                      // ends the host gesture
    if (onHoverChange)
        onHoverChange();
}

void AmountKnob::mouseEnter (const juce::MouseEvent& e)
{
    juce::Slider::mouseEnter (e);
    if (onHoverChange)
        onHoverChange();
}

void AmountKnob::mouseExit (const juce::MouseEvent& e)
{
    juce::Slider::mouseExit (e);
    if (onHoverChange)
        onHoverChange();
}

//==============================================================================
HotSpot::HotSpot (const juce::String& name, juce::RangedAudioParameter& p, const juce::String& tip)
    : juce::Button (name),
      attachment (p, *this)
{
    setClickingTogglesState (true);
    setTitle (name);
    setTooltip (tip);
    setWantsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void HotSpot::mouseEnter (const juce::MouseEvent& e)
{
    juce::Button::mouseEnter (e);
    if (auto* parent = getParentComponent())
        parent->repaint();
}

void HotSpot::mouseExit (const juce::MouseEvent& e)
{
    juce::Button::mouseExit (e);
    if (auto* parent = getParentComponent())
        parent->repaint();
}
} // namespace sns::ui

//==============================================================================
SnaserAudioProcessorEditor::SnaserAudioProcessorEditor (SnaserAudioProcessor& p)
    : juce::AudioProcessorEditor (p),
      processorRef (p),
      knob (p.amountParam),
      listenButton ("Listen", p.listenParam, "Listen: hear only what is being removed"),
      bypassButton ("Bypass", p.bypassParam, "Bypass")
{
    plate = { loadImage (BinaryData::plate_jpg, BinaryData::plate_jpgSize), box (0, 0, kArtSize, kArtSize), {}, {} };
    arcLit = { loadImage (BinaryData::arc_lit_png, BinaryData::arc_lit_pngSize), box (338, 380, 918, 960), {}, {} };
    emblem = { loadImage (BinaryData::emblem_lit_png, BinaryData::emblem_lit_pngSize), box (521, 552, 738, 792), {}, {} };
    waveDim = { loadImage (BinaryData::wave_dim_jpg, BinaryData::wave_dim_jpgSize), box (26, 16, 170, 143), {}, {} };
    powerOff = { loadImage (BinaryData::power_off_jpg, BinaryData::power_off_jpgSize), box (1076, 30, 1188, 143), {}, {} };

    typeface = juce::Typeface::createSystemTypefaceFor (BinaryData::MichromaRegular_ttf, (size_t) BinaryData::MichromaRegular_ttfSize);
    {
        // Size and letter spacing that reproduce the mockup's texts
        const juce::Font probe (juce::FontOptions (typeface).withHeight (100.0f));
        capRatio = juce::jmax (0.1f, inkBounds (probe, "H").getHeight() / 100.0f);
        const auto solveTracking = [this] (const juce::String& text, float cap, float width)
        {
            const float w0 = inkBounds (fontFor (cap, 0.0f), text).getWidth();
            const float w1 = inkBounds (fontFor (cap, 0.2f), text).getWidth();
            return w1 > w0 ? juce::jlimit (-0.1f, 0.6f, 0.2f * (width - w0) / (w1 - w0)) : 0.0f;
        };
        labelTracking = solveTracking ("DE-ESS", kLabelCap, kLabelWidth);
        readoutTracking = solveTracking ("0.0 dB", kReadoutCap, kReadoutWidth);
    }

    knob.onRightClick = [this] { showMenu(); };
    knob.onHoverChange = [this] { repaint(); };
    knob.onValueChange = [this] { repaint(); };
    listenButton.onStateChange = [this] { repaint(); };
    bypassButton.onStateChange = [this] { repaint(); };
    addAndMakeVisible (knob);
    addAndMakeVisible (listenButton);
    addAndMakeVisible (bypassButton);

    setOpaque (true);
    setResizable (true, false);                    // no corner grip over the art; sizes in the right-click menu
    setResizeLimits (kBaseSize, kBaseSize, kBaseSize * 2, kBaseSize * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio (1.0);
    const int size = juce::roundToInt (kBaseSize * p.getUiScale());
    setSize (size, size);
    ready = true;

    lastTimerMs = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (30);
}

SnaserAudioProcessorEditor::~SnaserAudioProcessorEditor()
{
    stopTimer();
}

void SnaserAudioProcessorEditor::setScale (float scale)
{
    const int size = juce::roundToInt (kBaseSize * juce::jlimit (sns::kMinUiScale, sns::kMaxUiScale, scale));
    setSize (size, size);
}

juce::Font SnaserAudioProcessorEditor::fontFor (float capHeightPx, float tracking) const
{
    // Michroma is wider than the mockup's lettering: narrowed, then spaced out to the mockup's widths
    return juce::Font (juce::FontOptions (typeface).withHeight (capHeightPx / capRatio)
                                                   .withHorizontalScale (kTextNarrowing)
                                                   .withKerningFactor (tracking));
}

void SnaserAudioProcessorEditor::resized()
{
    const float k = artToPx();
    const auto toPx = [k] (juce::Rectangle<float> r) { return (r * k).toNearestInt(); };
    knob.setBounds (toPx (juce::Rectangle<float> (kKnobX - kKnobHitRadius, kKnobY - kKnobHitRadius, 2 * kKnobHitRadius, 2 * kKnobHitRadius)));
    listenButton.setBounds (toPx (box (30, 22, 176, 138)));
    bypassButton.setBounds (toPx (box (1082, 30, 1196, 140)));
    if (entry != nullptr)
        entry->setBounds (toPx (box (470, 962, 788, 1016)));
    if (ready)
        processorRef.setUiScale ((float) getWidth() / (float) kBaseSize);
}

//==============================================================================
void SnaserAudioProcessorEditor::refreshLayers (float physicalScale)
{
    const float k = (float) getWidth() * physicalScale / kArtSize;          // physical pixels per art pixel
    for (auto* l : { &plate, &arcLit, &emblem, &waveDim, &powerOff })
    {
        const auto r = l->box * k;
        l->physical = juce::Rectangle<int>::leftTopRightBottom (juce::roundToInt (r.getX()), juce::roundToInt (r.getY()),
                                                                 juce::roundToInt (r.getRight()), juce::roundToInt (r.getBottom()));
        l->scaled = scaleImage (l->source, l->physical.getWidth(), l->physical.getHeight());
    }
    layersWidth = getWidth();
    layersScale = physicalScale;
}

void SnaserAudioProcessorEditor::drawLayer (juce::Graphics& g, const Layer& l, float physicalScale, float opacity) const
{
    if (! l.scaled.isValid() || opacity <= 0.0f)
        return;
    g.setOpacity (opacity);
    g.drawImageTransformed (l.scaled, juce::AffineTransform::translation ((float) l.physical.getX(), (float) l.physical.getY())
                                                               .scaled (1.0f / physicalScale));
    g.setOpacity (1.0f);
}

void SnaserAudioProcessorEditor::drawArcAndPointer (juce::Graphics& g, float physicalScale) const
{
    const float k = artToPx();
    const float v = processorRef.amountParam.getValue();
    const bool bypassed = processorRef.bypassParam.get();

    // Lit part of the arc: the art's own lit arc, shown through a wedge from the arc's centre
    const float a0 = juce::degreesToRadians (kArcStartDeg), a1 = arcAngle (v);
    if (a1 > a0 + 0.002f)
    {
        juce::Path wedge;
        const float r = 300.0f * k;
        wedge.addPieSegment (kArcX * k - r, kArcY * k - r, 2 * r, 2 * r, a0, a1, 0.0f);
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (wedge);
        drawLayer (g, arcLit, physicalScale, bypassed ? 0.32f : 1.0f);
    }

    // Pointer: glow, body, highlight, bright tip
    const float th = pointerAngle (v);
    const juce::Point<float> c (kKnobX * k, kKnobY * k), d (std::sin (th), -std::cos (th));
    const auto seg = [&] (float r0, float r1) { juce::Path p; p.startNewSubPath (c + d * (r0 * k)); p.lineTo (c + d * (r1 * k)); return p; };
    const auto stroke = [&] (const juce::Path& p, float widthArt, juce::Colour col)
    {
        g.setColour (col);
        g.strokePath (p, juce::PathStrokeType (juce::jmax (0.6f, widthArt * k), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    const auto body = seg (kPointerInner, kPointerOuter);
    if (bypassed)
    {
        stroke (body, kPointerWidth, kPointerOff);
        return;
    }
    stroke (body, kPointerWidth * 2.4f, kGreen.withAlpha (0.10f));
    stroke (body, kPointerWidth * 1.6f, kGreen.withAlpha (0.20f));
    stroke (body, kPointerWidth, kGreen);
    stroke (seg (kPointerInner + 8.0f, kPointerOuter - 14.0f), kPointerWidth * 0.36f, kGreenSoft.withAlpha (0.55f));
    stroke (seg (kPointerOuter - 13.0f, kPointerOuter - 1.0f), kPointerWidth * 0.92f, kTip);
}

void SnaserAudioProcessorEditor::drawMeter (juce::Graphics& g, juce::Rectangle<float> slotArt, float barDb, float holdDb) const
{
    const float k = artToPx();
    const auto groove = box (slotArt.getX() + 5.0f, 1138.5f, slotArt.getRight() - 5.0f, 1151.5f) * k;
    const auto toPos = [] (float db) { return juce::jlimit (0.0f, 1.0f, (db - kMeterFloorDb) / -kMeterFloorDb); };
    const float radius = groove.getHeight() * 0.5f;

    const float pos = toPos (barDb);
    if (pos > 0.0f)
    {
        const auto fill = groove.withWidth (juce::jmax (groove.getHeight(), groove.getWidth() * pos));
        g.setColour (kGreen.withAlpha (0.18f));
        g.fillRoundedRectangle (fill.expanded (radius * 0.9f), radius * 1.9f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d8a0c), groove.getX(), 0.0f,
                                                 juce::Colour (0xff98ff5e), groove.getRight(), 0.0f, false));
        g.fillRoundedRectangle (fill, radius);
    }
    if (holdDb > kMeterFloorDb)
    {
        const float x = groove.getX() + groove.getWidth() * toPos (holdDb);
        g.setColour (kGreenSoft.withAlpha (0.95f));
        g.fillRect (juce::Rectangle<float> (juce::jmax (0.8f, 2.4f * k), groove.getHeight() + 0.6f)
                        .withCentre ({ juce::jlimit (groove.getX() + 1.0f, groove.getRight() - 1.0f, x), groove.getCentreY() }));
    }
}

void SnaserAudioProcessorEditor::drawText (juce::Graphics& g, const juce::String& text, float capHeightArt, float tracking,
                                           float anchorXArt, float baselineArt, juce::Justification just, juce::Colour colour,
                                           float maxWidthArt) const
{
    const float k = artToPx();
    const auto layout = [&] (float cap)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (fontFor (cap * k, tracking), text, 0.0f, 0.0f);       // baseline at y = 0
        juce::Path p;
        ga.createPath (p);
        return p;
    };
    auto path = layout (capHeightArt);
    if (maxWidthArt > 0.0f && path.getBounds().getWidth() > maxWidthArt * k)  // e.g. "BYPASSED" between the rules
    {
        capHeightArt *= maxWidthArt * k / path.getBounds().getWidth();
        path = layout (capHeightArt);
    }
    const auto ink = path.getBounds();
    float x = anchorXArt * k;
    if (just.testFlags (juce::Justification::horizontallyCentred))
        x -= ink.getCentreX();
    else if (just.testFlags (juce::Justification::right))
        x -= ink.getRight();
    else
        x -= ink.getX();
    const auto t = juce::AffineTransform::translation (x, baselineArt * k);
    g.setColour (colour);
    g.fillPath (path, t);
    g.strokePath (path, juce::PathStrokeType (capHeightArt * k * kTextEmbolden, juce::PathStrokeType::curved), t);   // the mockup's weight
}

juce::String SnaserAudioProcessorEditor::getLabelText() const
{
    if (entry != nullptr)
        return {};
    if (knob.isDragging() || knob.isMouseOver())
        return processorRef.amountParam.getCurrentValueAsText();
    if (processorRef.bypassParam.get())
        return "BYPASSED";
    if (processorRef.listenParam.get())
        return "LISTEN";
    return "DE-ESS";
}

juce::String SnaserAudioProcessorEditor::getReadoutText (bool output) const
{
    return formatDb (output ? holdOut : holdIn);
}

void SnaserAudioProcessorEditor::paint (juce::Graphics& g)
{
    const float phys = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (layersWidth != getWidth() || ! juce::approximatelyEqual (layersScale, phys))
        refreshLayers (phys);

    const float k = artToPx();
    const bool bypassed = processorRef.bypassParam.get(), listening = processorRef.listenParam.get();

    g.fillAll (juce::Colours::black);
    drawLayer (g, plate, phys);
    drawArcAndPointer (g, phys);

    if (! bypassed && grShown > 0.05f)                        // the snake emblem lights up while de-essing
        drawLayer (g, emblem, phys, juce::jlimit (0.0f, 1.0f, grShown / 8.0f));

    const auto halo = [&] (juce::Point<float> centreArt, float radiusArt, juce::Colour col)
    {
        const auto c = centreArt * k;
        const float r = radiusArt * k;
        g.setGradientFill (juce::ColourGradient (col, c.x, c.y, col.withAlpha (0.0f), c.x + r, c.y, true));
        g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (c));
    };
    if (listening || listenButton.isOver())
        halo (kWaveCentre, 78.0f, kGreen.withAlpha (listening ? (listenButton.isOver() ? 0.36f : 0.28f) : 0.13f));
    if (! listening)
        drawLayer (g, waveDim, phys);
    if (bypassed)
        drawLayer (g, powerOff, phys);
    if (bypassButton.isOver())
        halo (kPowerCentre, 70.0f, bypassed ? juce::Colours::white.withAlpha (0.07f) : kGreen.withAlpha (0.13f));

    drawMeter (g, box (75, 1133, 301, 1159), barIn, holdIn);
    drawMeter (g, box (953, 1133, 1179, 1159), barOut, holdOut);

    const auto label = getLabelText();
    if (label.isNotEmpty())
    {
        const bool value = label != "DE-ESS" && label != "LISTEN" && label != "BYPASSED";
        const auto colour = value ? kTextValue : (bypassed ? kTextBypass : (listening ? kTextListen : kText));
        drawText (g, label, kLabelCap, labelTracking, kLabelCentreX, kLabelBaseline, juce::Justification::horizontallyCentred, colour, kLabelMaxWidth);
    }
    drawText (g, getReadoutText (false), kReadoutCap, readoutTracking, kInLeft, kReadoutBaseline, juce::Justification::left,
              clock - clipInAt < kClipSeconds ? kClip : kText);
    drawText (g, getReadoutText (true), kReadoutCap, readoutTracking, kOutRight, kReadoutBaseline, juce::Justification::right,
              clock - clipOutAt < kClipSeconds ? kClip : kText);
}

//==============================================================================
void SnaserAudioProcessorEditor::updateMeters (double dt)
{
    clock += dt;
    const auto toDb = [] (float lin) { return lin > 1.0e-6f ? 20.0f * std::log10 (lin) : -120.0f; };
    const float in = processorRef.meters.inPeak.exchange (0.0f), out = processorRef.meters.outPeak.exchange (0.0f);
    const float gr = processorRef.meters.grDb.exchange (0.0f);
    const float inDb = toDb (in), outDb = toDb (out);
    const float fall = (float) (24.0 * dt);

    barIn = juce::jmax (inDb, barIn - fall);
    barOut = juce::jmax (outDb, barOut - fall);
    // Readouts: the peak is held for 1.5 s, then falls with the bar
    const auto hold = [&] (float db, float& held, double& heldAt)
    {
        if (db >= held)
        {
            held = db;
            heldAt = clock;
        }
        else if (clock - heldAt > kHoldSeconds)
        {
            held = juce::jmax (db, held - fall, -120.0f);
        }
    };
    hold (inDb, holdIn, holdInAt);
    hold (outDb, holdOut, holdOutAt);
    if (in >= 0.9999f) clipInAt = clock;
    if (out >= 0.9999f) clipOutAt = clock;
    grShown = juce::jmax (gr, grShown - (float) (30.0 * dt));
}

void SnaserAudioProcessorEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = juce::jlimit (0.0, 0.25, (now - lastTimerMs) * 0.001);
    lastTimerMs = now;
    updateMeters (dt);

    // Repaint only when something visible changed
    const float amount = processorRef.amountParam.getValue();
    const bool listening = processorRef.listenParam.get(), bypassed = processorRef.bypassParam.get();
    const auto texts = getReadoutText (false) + "|" + getReadoutText (true) + "|" + juce::String (juce::roundToInt (barIn * 4))
                     + "|" + juce::String (juce::roundToInt (barOut * 4)) + "|" + juce::String (juce::roundToInt (grShown * 10))
                     + "|" + juce::String ((int) (clock - clipInAt < kClipSeconds)) + juce::String ((int) (clock - clipOutAt < kClipSeconds));
    if (! juce::approximatelyEqual (amount, paintedAmount) || listening != paintedListen || bypassed != paintedBypass || texts != paintedTexts)
    {
        paintedAmount = amount;
        paintedListen = listening;
        paintedBypass = bypassed;
        paintedTexts = texts;
        repaint();
    }
}

//==============================================================================
void SnaserAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        showMenu();
}

void SnaserAudioProcessorEditor::showMenu()
{
    juce::PopupMenu menu, size;
    auto& amount = processorRef.amountParam;
    menu.addItem ("Reset amount to " + amount.getText (amount.getDefaultValue(), 0), [this]
    {
        auto& a = processorRef.amountParam;
        a.beginChangeGesture();
        a.setValueNotifyingHost (a.getDefaultValue());
        a.endChangeGesture();
    });
    menu.addItem ("Enter amount...", [this] { beginTextEntry(); });
    menu.addSeparator();
    for (const int percent : { 100, 150, 200 })
        size.addItem (juce::String (percent) + " %  (" + juce::String (kBaseSize * percent / 100) + " x " + juce::String (kBaseSize * percent / 100) + ")",
                      true, getWidth() == kBaseSize * percent / 100, [this, percent] { setScale ((float) percent / 100.0f); });
    menu.addSubMenu ("Window size", size);
    menu.addSeparator();
    menu.addItem ("SNASER " SNS_VERSION_STRING "  -  Dript Audio", false, false, nullptr);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void SnaserAudioProcessorEditor::beginTextEntry()
{
    entry = std::make_unique<juce::TextEditor> ("Amount entry");
    entry->setJustification (juce::Justification::centred);
    entry->setFont (fontFor (kLabelCap * artToPx() * 1.25f, 0.05f));
    entry->setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xe0050805));
    entry->setColour (juce::TextEditor::textColourId, kTextValue);
    entry->setColour (juce::TextEditor::outlineColourId, kGreen.withAlpha (0.6f));
    entry->setColour (juce::TextEditor::focusedOutlineColourId, kGreen);
    entry->setColour (juce::TextEditor::highlightColourId, kGreen.withAlpha (0.35f));
    entry->setColour (juce::CaretComponent::caretColourId, kGreen);
    entry->setInputRestrictions (6, "0123456789.,");
    entry->setText (juce::String (juce::roundToInt (processorRef.amountParam.convertFrom0to1 (processorRef.amountParam.getValue()))), false);
    entry->selectAll();
    entry->onReturnKey = [this] { finishTextEntry (true); };
    entry->onEscapeKey = [this] { finishTextEntry (false); };
    entry->onFocusLost = [this] { finishTextEntry (false); };
    addAndMakeVisible (*entry);
    resized();
    entry->grabKeyboardFocus();
    repaint();
}

void SnaserAudioProcessorEditor::finishTextEntry (bool apply)
{
    if (entry == nullptr)
        return;
    const auto text = entry->getText();
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SnaserAudioProcessorEditor> (this)]
    {
        if (safe != nullptr)
        {
            safe->entry.reset();
            safe->repaint();
        }
    });
    if (apply && text.trim().isNotEmpty())
    {
        auto& a = processorRef.amountParam;
        const float plain = juce::jlimit (0.0f, 100.0f, text.replaceCharacter (',', '.').getFloatValue());
        a.beginChangeGesture();
        a.setValueNotifyingHost (a.convertTo0to1 (plain));
        a.endChangeGesture();
    }
    entry->onFocusLost = nullptr;
    entry->setVisible (false);
}
