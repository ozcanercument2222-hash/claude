#include "UI/Controls.h"

#include <algorithm>
#include <cmath>

namespace vp::ui
{
namespace
{
    constexpr float kStartAngle = juce::MathConstants<float>::pi * 1.25f;     // 7:30
    constexpr float kEndAngle   = juce::MathConstants<float>::pi * 2.75f;     // 4:30

    juce::Point<float> polar (juce::Point<float> c, float r, float angle)
    {
        return { c.x + r * std::sin (angle), c.y - r * std::cos (angle) };
    }

    /** Inline value editor: a small text box placed over its owner. */
    class InlineEditor final : public juce::TextEditor
    {
    public:
        explicit InlineEditor (juce::RangedAudioParameter& p) : param (p)
        {
            setJustification (juce::Justification::centred);
            setFont (font (14.0f, Weight::medium));
            setColour (juce::TextEditor::backgroundColourId, col::bodyLo);
            setColour (juce::TextEditor::textColourId, col::text);
            setColour (juce::TextEditor::outlineColourId, col::accent);
            setColour (juce::TextEditor::focusedOutlineColourId, col::accentHot);
            setColour (juce::TextEditor::highlightColourId, col::accent.withAlpha (0.4f));
            setColour (juce::CaretComponent::caretColourId, col::accentHot);
            setText (p.getCurrentValueAsText(), false);
            selectAll();
            onReturnKey = [this] { commit(); };
            onEscapeKey = [this] { close(); };
            onFocusLost = [this] { commit(); };
        }

    private:
        void commit()
        {
            if (done)
                return;
            const auto text = getText().trim();
            if (text.isNotEmpty())
            {
                const float v = param.getValueForText (text);
                if (std::isfinite (v))
                {
                    param.beginChangeGesture();
                    param.setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
                    param.endChangeGesture();
                }
            }
            close();
        }

        void close()
        {
            if (done)
                return;
            done = true;
            juce::Component::SafePointer<juce::Component> self (this);
            juce::MessageManager::callAsync ([self]
            {
                if (auto* c = self.getComponent())
                {
                    if (auto* parent = c->getParentComponent())
                        parent->removeChildComponent (c);
                    delete c;
                }
            });
        }

        juce::RangedAudioParameter& param;
        bool done = false;
    };
}

void editParameterText (juce::Component& owner, juce::RangedAudioParameter& param, juce::Rectangle<int> where)
{
    auto* host = owner.getParentComponent();
    if (host == nullptr)
        return;
    auto* ed = new InlineEditor (param);
    ed->setBounds (host->getLocalArea (&owner, where).withSizeKeepingCentre (juce::jmax (84, where.getWidth() / 2), 26));
    host->addAndMakeVisible (ed);
    ed->grabKeyboardFocus();
}

void showParameterMenu (juce::Component& owner, juce::RangedAudioParameter& param)
{
    juce::PopupMenu menu;
    menu.addSectionHeader (param.getName (64) + ": " + param.getCurrentValueAsText());
    juce::Component::SafePointer<juce::Component> safe (&owner);
    if (dynamic_cast<juce::AudioParameterBool*> (&param) == nullptr)
        menu.addItem ("Enter value...", [safe, &param]
        {
            if (auto* c = safe.getComponent())
                editParameterText (*c, param, c->getLocalBounds());
        });
    menu.addItem ("Default (" + param.getText (param.getDefaultValue(), 64) + ")", [&param]
    {
        param.beginChangeGesture();
        param.setValueNotifyingHost (param.getDefaultValue());
        param.endChangeGesture();
    });
    if (auto* editor = owner.findParentComponentOfClass<juce::AudioProcessorEditor>())
        if (auto* context = editor->getHostContext())
            if (auto hostMenu = context->getContextMenuForParameter (&param))
            {
                menu.addSeparator();
                menu.addSubMenu ("Host", hostMenu->getEquivalentPopupMenu());
            }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&owner));
}

//==============================================================================
ParamSlider::ParamSlider (juce::RangedAudioParameter& p, juce::Slider::SliderStyle style)
    : juce::Slider (style, juce::Slider::NoTextBox), param (p)
{
    attachment = std::make_unique<juce::SliderParameterAttachment> (param, *this);
    setDoubleClickReturnValue (true, param.convertFrom0to1 (param.getDefaultValue()));
    setScrollWheelEnabled (true);
    setWantsKeyboardFocus (false);
    setPopupMenuEnabled (false);
    setRotaryParameters (kStartAngle, kEndAngle, true);
    setSliderSnapsToMousePosition (false);
}

ParamSlider::~ParamSlider() = default;

void ParamSlider::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showParameterMenu (*this, param);
        return;
    }
    dragging = e.mods.isLeftButtonDown();
    lastPos = e.position;
    juce::Slider::mouseDown (e);                // begins the gesture
}

void ParamSlider::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging || ! isEnabled())
        return;
    const auto delta = e.position - lastPos;
    lastPos = e.position;
    const float travel = isRotary() ? (delta.x - delta.y) : delta.x;
    const float pixels = pixelsForFullRange * (e.mods.isShiftDown() ? 8.0f : 1.0f);
    const double pos = juce::jlimit (0.0, 1.0, valueToProportionOfLength (getValue()) + (double) (travel / pixels));
    setValue (proportionOfLengthToValue (pos), juce::sendNotificationSync);
}

void ParamSlider::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging)
        return;
    dragging = false;
    juce::Slider::mouseUp (e);                  // ends the gesture
}

//==============================================================================
Knob::Knob (juce::RangedAudioParameter& p) : ParamSlider (p, juce::Slider::RotaryHorizontalVerticalDrag)
{
    pixelsForFullRange = 260.0f;
}

void Knob::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const float d = std::min (b.getWidth(), b.getHeight());
    const auto c = b.getCentre();
    const float arcW = std::max (3.0f, d * 0.036f);
    const float arcR = d * 0.5f - arcW * 0.5f - 1.0f;
    const float bodyR = arcR - arcW * 0.5f - d * 0.052f;
    const float pos = (float) valueToProportionOfLength (getValue());
    const float angle = kStartAngle + pos * (kEndAngle - kStartAngle);
    const bool hot = isMouseButtonDown(), hover = isMouseOverOrDragging();
    const float alpha = dimmed ? 0.38f : 1.0f;

    // track and value arc
    juce::Path track;
    track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, kStartAngle, kEndAngle, true);
    g.setColour (col::track.withMultipliedAlpha (alpha));
    g.strokePath (track, juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (pos > 0.002f)
    {
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, kStartAngle, angle, true);
        g.setColour ((hot ? col::accentHot : col::accent).withMultipliedAlpha (alpha));
        g.strokePath (arc, juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // body: a dark disc, lit from above, a faint rim
    const auto body = juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (c);
    g.setGradientFill (juce::ColourGradient (col::bodyHi, c.x, body.getY(), col::bodyLo, c.x, body.getBottom(), false));
    g.fillEllipse (body);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (hover ? 0.10f : 0.06f), c.x, body.getY(),
                                             juce::Colours::transparentWhite, c.x, c.y, false));
    g.drawEllipse (body.reduced (0.5f), 1.0f);

    // pointer dot
    const float dotR = std::max (2.5f, d * 0.042f);
    const auto p = polar (c, bodyR * 0.77f, angle);
    g.setColour (col::text.withMultipliedAlpha (dimmed ? 0.5f : 1.0f));
    g.fillEllipse (juce::Rectangle<float> (dotR * 2.0f, dotR * 2.0f).withCentre (p));

    // the value, while hovered or dragged
    if (hover)
        drawText (g, param.getCurrentValueAsText(), body.withSizeKeepingCentre (bodyR * 1.4f, bodyR * 0.5f), d * 0.11f,
                  (hot ? col::text : col::textDim).withMultipliedAlpha (alpha), juce::Justification::centred, Weight::medium);
}

//==============================================================================
Switch::Switch (juce::RangedAudioParameter& p)
    : param (p), attachment (p, [this] (float v) { on = v > 0.5f; repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
    setRepaintsOnMouseActivity (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Switch::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (1.0f);
    const float r = b.getHeight() * 0.5f;
    const bool hover = isMouseOver();
    g.setColour (on ? col::accent : juce::Colour (0xff16161b));
    g.fillRoundedRectangle (b, r);
    g.setColour (on ? col::accentHot.withAlpha (hover ? 0.9f : 0.6f) : (hover ? juce::Colour (0xff3a3a44) : juce::Colour (0xff2a2a32)));
    g.drawRoundedRectangle (b, r, 1.0f);
    const float tr = r - 3.0f;
    const float cx = on ? b.getRight() - r : b.getX() + r;
    g.setColour (on ? col::text : juce::Colour (hover ? 0xffa2a2ac : 0xff8c8c96));
    g.fillEllipse (juce::Rectangle<float> (tr * 2.0f, tr * 2.0f).withCentre ({ cx, b.getCentreY() }));
}

void Switch::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showParameterMenu (*this, param);
        return;
    }
    attachment.setValueAsCompleteGesture (on ? 0.0f : 1.0f);
}

//==============================================================================
void ReductionBar::setValue (float db, const juce::String& st, bool warn)
{
    const float v = std::round (std::min (0.0f, db) * 10.0f) / 10.0f;
    if (juce::exactlyEqual (v, valueDb) && st == status && warn == warning)
        return;
    valueDb = v;
    status = st;
    warning = warn;
    repaint();
}

void ReductionBar::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const float textW = 62.0f, gap = 11.0f, h = 7.0f;
    const auto bar = juce::Rectangle<float> (b.getX(), b.getCentreY() - h * 0.5f, b.getWidth() - textW - gap, h);
    g.setColour (col::track);
    g.fillRoundedRectangle (bar, h * 0.5f);
    const float frac = status.isEmpty() ? juce::jlimit (0.0f, 1.0f, -valueDb / kRangeDb) : 0.0f;
    if (frac > 0.0f)
    {
        g.setColour (col::accent);
        g.fillRoundedRectangle (bar.withWidth (std::max (h, bar.getWidth() * frac)), h * 0.5f);
    }
    const auto textArea = juce::Rectangle<float> (bar.getRight() + gap, b.getY(), textW, b.getHeight());
    if (status.isNotEmpty())
        drawText (g, status, textArea, 13.0f, warning ? col::warn : col::textDim, juce::Justification::centredLeft, Weight::medium);
    else
        drawText (g, formatDb (valueDb), textArea, 15.0f, col::textDim, juce::Justification::centredLeft, Weight::regular);
}

//==============================================================================
StagingButton::StagingButton (juce::RangedAudioParameter& p)
    : param (p), attachment (p, [this] (float v) { on = v > 0.5f; repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
    setRepaintsOnMouseActivity (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void StagingButton::setStatus (float learnedSeconds, float gainDb, double t)
{
    const float newPulse = on && learnedSeconds < kLearnSeconds ? 0.55f + 0.45f * (float) (0.5 + 0.5 * std::cos (t * 2.0 * juce::MathConstants<double>::pi * 1.2)) : 1.0f;
    const float g = std::round (gainDb * 10.0f) / 10.0f;
    if (std::abs (learnedSeconds - learned) < 0.05f && juce::exactlyEqual (g, gain) && std::abs (newPulse - pulse) < 0.01f)
        return;
    learned = learnedSeconds;
    gain = g;
    pulse = newPulse;
    repaint();
}

void StagingButton::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (1.0f);
    const bool hover = isMouseOver();
    if (on)
    {
        g.setColour (col::accent.withAlpha (hover ? 0.12f : 0.08f));
        g.fillRoundedRectangle (b, dims::buttonCorner);
    }
    else if (hover)
    {
        g.setColour (juce::Colours::white.withAlpha (0.03f));
        g.fillRoundedRectangle (b, dims::buttonCorner);
    }
    g.setColour (on ? col::accent : (hover ? col::accent.withAlpha (0.55f) : col::accentDim));
    g.drawRoundedRectangle (b.reduced (1.0f), dims::buttonCorner, 2.0f);

    // the dot: grey (off), pulsing (learning), lit (staged)
    const float dotR = 7.5f;
    const juce::Point<float> dc { b.getX() + 37.0f, b.getCentreY() };
    if (on)
    {
        g.setColour (col::accent.withAlpha (0.18f * pulse));
        g.fillEllipse (juce::Rectangle<float> (dotR * 4.0f, dotR * 4.0f).withCentre (dc));
        g.setColour (col::accent.withAlpha (pulse));
    }
    else
        g.setColour (juce::Colour (0xff3c3c46));
    g.fillEllipse (juce::Rectangle<float> (dotR * 2.0f, dotR * 2.0f).withCentre (dc));

    const auto textArea = juce::Rectangle<float> (b.getX() + 66.0f, b.getY(), b.getWidth() - 66.0f, b.getHeight());
    drawTracked (g, "VOCAL STAGING", textArea, 20.0f, on ? col::text : col::textDim, juce::Justification::centredLeft, 0.06f, Weight::semibold);

    if (on)
    {
        const auto right = b.withTrimmedRight (14.0f);
        if (learned < kLearnSeconds)
            drawText (g, "LEARN", right, 11.0f, col::textDim, juce::Justification::centredRight, Weight::semibold);
        else
            drawText (g, formatDb (gain, true), right, 14.0f, col::accentHot, juce::Justification::centredRight, Weight::medium);
    }
}

void StagingButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu menu;
        menu.addItem ("Learn again", on, false, [this] { if (onRelearn) onRelearn(); });
        menu.addItem (on ? "Turn off" : "Turn on", [this] { attachment.setValueAsCompleteGesture (on ? 0.0f : 1.0f); });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        return;
    }
    if (e.getNumberOfClicks() == 1)
        attachment.setValueAsCompleteGesture (on ? 0.0f : 1.0f);
}

void StagingButton::mouseDoubleClick (const juce::MouseEvent&)
{
    // the first click of the double-click toggled it: put that back and learn again
    attachment.setValueAsCompleteGesture (1.0f);
    if (onRelearn)
        onRelearn();
}

//==============================================================================
RmsMeter::RmsMeter (juce::RangedAudioParameter& t)
    : target (t), attachment (t, [this] (float v) { targetDb = v; repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
}

juce::Rectangle<float> RmsMeter::segmentsArea() const
{
    const auto b = getLocalBounds().toFloat();
    return { b.getX() + 4.0f, b.getY() + 30.0f, b.getWidth() - 4.0f - 62.0f, 22.0f };
}

float RmsMeter::xForDb (float db) const
{
    const auto a = segmentsArea();
    return a.getX() + juce::jlimit (0.0f, 1.0f, (db - kMinDb) / -kMinDb) * a.getWidth();
}

float RmsMeter::dbForX (float x) const
{
    const auto a = segmentsArea();
    return kMinDb + (x - a.getX()) / a.getWidth() * -kMinDb;
}

bool RmsMeter::nearMarker (juce::Point<float> p) const
{
    return std::abs (p.x - xForDb (targetDb)) < 9.0f;
}

void RmsMeter::setLevel (float db)
{
    const float v = std::round (std::max (db, -120.0f) * 4.0f) / 4.0f;
    if (juce::exactlyEqual (v, levelDb))
        return;
    levelDb = v;
    repaint();
}

void RmsMeter::paint (juce::Graphics& g)
{
    const auto a = segmentsArea();
    const float pitch = a.getWidth() / (float) kSegments, gap = std::max (2.0f, pitch * 0.34f);
    for (int i = 0; i < kSegments; ++i)
    {
        const float lo = kMinDb + (float) i;
        const bool lit = levelDb > lo + 0.5f;
        auto c = col::segOff;
        if (lit)
            c = i >= kSegments - 1 ? col::danger : (i >= kSegments - 6 ? col::warn : col::accent);   // amber from -6, red from -1 dBFS
        g.setColour (c);
        g.fillRoundedRectangle (a.getX() + pitch * (float) i, a.getY(), pitch - gap, a.getHeight(), 1.5f);
    }

    // the staging target: a white marker with its value above
    const float mx = xForDb (targetDb);
    const bool hot = draggingMarker || hoverMarker;
    g.setColour (hot ? col::accentHot : col::text);
    g.fillRoundedRectangle (mx - 1.5f, a.getY() - 11.0f, 3.0f, a.getHeight() + 17.0f, 1.5f);
    drawText (g, formatDb (targetDb), { mx - 40.0f, 0.0f, 80.0f, 20.0f }, 16.0f, hot ? col::accentHot : col::text, juce::Justification::centred, Weight::medium);

    const float labelX = a.getRight() + 8.0f;
    drawTracked (g, "RMS", { labelX, a.getY() - 6.0f, (float) getWidth() - labelX, a.getHeight() + 12.0f }, 15.0f, col::textDim,
                 juce::Justification::centredRight, 0.04f, Weight::medium);
}

void RmsMeter::mouseMove (const juce::MouseEvent& e)
{
    const bool h = nearMarker (e.position);
    if (h != hoverMarker)
    {
        hoverMarker = h;
        setMouseCursor (h ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void RmsMeter::mouseExit (const juce::MouseEvent&)
{
    if (hoverMarker)
    {
        hoverMarker = false;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void RmsMeter::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showParameterMenu (*this, target);
        return;
    }
    if (! nearMarker (e.position))
        return;
    draggingMarker = true;
    attachment.beginGesture();
    repaint();
}

void RmsMeter::mouseDrag (const juce::MouseEvent& e)
{
    if (! draggingMarker)
        return;
    const float db = juce::jlimit (-30.0f, -10.0f, std::round (dbForX (e.position.x) * 2.0f) / 2.0f);
    attachment.setValueAsPartOfGesture (db);
}

void RmsMeter::mouseUp (const juce::MouseEvent&)
{
    if (! draggingMarker)
        return;
    draggingMarker = false;
    attachment.endGesture();
    repaint();
}

void RmsMeter::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (nearMarker (e.position))
        attachment.setValueAsCompleteGesture (-18.0f);
}
}
