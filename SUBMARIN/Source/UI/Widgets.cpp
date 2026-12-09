#include "UI/Widgets.h"
#include "Parameters.h"

#include <cmath>

namespace sbm::ui
{
namespace
{
    constexpr float kPi = juce::MathConstants<float>::pi;
    constexpr float kStartAngle = -0.75f * kPi;     // 7:30
    constexpr float kEndAngle = 0.75f * kPi;        // 4:30

    juce::Point<float> polar (juce::Point<float> c, float r, float angle)
    {
        return { c.x + r * std::sin (angle), c.y - r * std::cos (angle) };
    }

    juce::Path arcPath (juce::Point<float> c, float r, float from, float to)
    {
        juce::Path p;
        p.addCentredArc (c.x, c.y, r, r, 0.0f, from, to, true);
        return p;
    }

    /** Inline value editor: a small text box placed over its owner. */
    class InlineEditor final : public juce::TextEditor
    {
    public:
        InlineEditor (juce::RangedAudioParameter& p, SoundManager& s) : param (p), sounds (s)
        {
            setJustification (juce::Justification::centred);
            setFont (font (14.0f, Weight::medium));
            setColour (juce::TextEditor::backgroundColourId, col::well);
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
                    sounds.checkpoint();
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
        SoundManager& sounds;
        bool done = false;
    };

    void fillPill (juce::Graphics& g, juce::Rectangle<float> b, juce::Colour fill, juce::Colour edge)
    {
        const float r = b.getHeight() * 0.5f;
        g.setColour (fill);
        g.fillRoundedRectangle (b, r);
        g.setColour (edge);
        g.drawRoundedRectangle (b.reduced (0.5f), r - 0.5f, 1.0f);
    }

    void drawChevron (juce::Graphics& g, juce::Point<float> c, bool right, float size, juce::Colour colour, float thickness = 1.7f)
    {
        juce::Path p;
        const float d = right ? 1.0f : -1.0f;
        p.startNewSubPath (c.x - d * size * 0.5f, c.y - size);
        p.lineTo (c.x + d * size * 0.5f, c.y);
        p.lineTo (c.x - d * size * 0.5f, c.y + size);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void drawDot (juce::Graphics& g, juce::Point<float> c, bool on)
    {
        const float r = 4.6f;
        if (on)
        {
            for (int i = 3; i >= 1; --i)
            {
                g.setColour (col::accent.withAlpha (0.10f * (float) (4 - i)));
                g.fillEllipse (juce::Rectangle<float> (2.0f * (r + 1.6f * (float) i), 2.0f * (r + 1.6f * (float) i)).withCentre (c));
            }
            g.setColour (col::accent);
            g.fillEllipse (juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (c));
            g.setColour (col::accentCyan.withAlpha (0.7f));
            g.fillEllipse (juce::Rectangle<float> (r, r).withCentre (c.translated (-0.6f, -0.6f)));
        }
        else
        {
            g.setColour (col::textFaint);
            g.drawEllipse (juce::Rectangle<float> (2.0f * r - 1.0f, 2.0f * r - 1.0f).withCentre (c), 1.4f);
        }
    }
}

void setParameter (juce::RangedAudioParameter& p, float plain)
{
    const float norm = p.convertTo0to1 (plain);
    if (std::abs (norm - p.getValue()) < 1.0e-7f)
        return;
    p.beginChangeGesture();
    p.setValueNotifyingHost (norm);
    p.endChangeGesture();
}

void editParameterText (juce::Component& owner, juce::RangedAudioParameter& param, juce::Rectangle<int> where, SoundManager& sounds)
{
    auto* host = owner.getParentComponent();
    if (host == nullptr)
        return;
    auto* ed = new InlineEditor (param, sounds);
    ed->setBounds (host->getLocalArea (&owner, where).withSizeKeepingCentre (juce::jmax (90, where.getWidth() / 2), 26));
    host->addAndMakeVisible (ed);
    ed->grabKeyboardFocus();
}

void showParameterMenu (juce::Component& owner, juce::RangedAudioParameter& param, SoundManager& sounds)
{
    juce::PopupMenu menu;
    menu.addSectionHeader (param.getName (64) + ": " + param.getCurrentValueAsText());
    juce::Component::SafePointer<juce::Component> safe (&owner);
    if (dynamic_cast<juce::AudioParameterBool*> (&param) == nullptr && dynamic_cast<juce::AudioParameterChoice*> (&param) == nullptr)
        menu.addItem ("Enter value...", [safe, &param, &sounds]
        {
            if (auto* c = safe.getComponent())
                editParameterText (*c, param, c->getLocalBounds(), sounds);
        });
    menu.addItem ("Default (" + param.getText (param.getDefaultValue(), 64) + ")", [&param, &sounds]
    {
        sounds.checkpoint();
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
Knob::Knob (juce::RangedAudioParameter& p, SoundManager& s, const juce::String& l, bool bi)
    : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox),
      param (p), sounds (s), label (l), bipolar (bi)
{
    attachment = std::make_unique<juce::SliderParameterAttachment> (param, *this);
    setDoubleClickReturnValue (true, param.convertFrom0to1 (param.getDefaultValue()));
    setScrollWheelEnabled (true);
    setWantsKeyboardFocus (false);
    setPopupMenuEnabled (false);
    setRotaryParameters (kStartAngle + 2.0f * kPi, kEndAngle + 2.0f * kPi, true);
    setSliderSnapsToMousePosition (false);
    setTitle (label);
    onValueChange = [this] { repaint(); };
}

Knob::~Knob() = default;

void Knob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showParameterMenu (*this, param, sounds);
        return;
    }
    sounds.checkpoint();
    dragging = e.mods.isLeftButtonDown();
    lastPos = e.position;
    juce::Slider::mouseDown (e);                // begins the host gesture
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging || ! isEnabled())
        return;
    const auto delta = e.position - lastPos;
    lastPos = e.position;
    const float pixels = 260.0f * (e.mods.isShiftDown() ? 8.0f : 1.0f);
    const double pos = juce::jlimit (0.0, 1.0, valueToProportionOfLength (getValue()) + (double) ((delta.x - delta.y) / pixels));
    setValue (proportionOfLengthToValue (pos), juce::sendNotificationSync);
}

void Knob::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging)
        return;
    dragging = false;
    juce::Slider::mouseUp (e);                  // ends the host gesture
}

void Knob::mouseDoubleClick (const juce::MouseEvent& e)
{
    sounds.checkpoint();
    juce::Slider::mouseDoubleClick (e);
}

void Knob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    sounds.checkpoint (param.getParameterID());
    juce::Slider::mouseWheelMove (e, w);
}

void Knob::paint (juce::Graphics& g)
{
    const juce::Point<float> c (getWidth() * 0.5f, kCentreY);
    const float rArc = 50.5f, rBody = 42.0f, rTick = 57.5f;
    const float v = (float) valueToProportionOfLength (getValue());
    const float angle = kStartAngle + v * (kEndAngle - kStartAngle);
    const bool hot = isMouseOverOrDragging();

    // ticks: start, 9 o'clock, top, 3 o'clock, end
    g.setColour (juce::Colour (0xff283a66));
    for (float a : { kStartAngle, -0.5f * kPi, 0.0f, 0.5f * kPi, kEndAngle })
        g.drawLine ({ polar (c, rTick - 2.6f, a), polar (c, rTick + 2.6f, a) }, 1.4f);

    // track
    g.setColour (col::knobTrack);
    g.strokePath (arcPath (c, rArc, kStartAngle, kEndAngle), juce::PathStrokeType (5.6f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    g.setColour (juce::Colour (0xff0d1a3c));
    g.strokePath (arcPath (c, rArc + 3.1f, kStartAngle, kEndAngle), juce::PathStrokeType (0.8f));

    // value arc: deep blue at its start, cyan at the value
    const float from = bipolar ? 0.0f : kStartAngle;
    if (std::abs (angle - from) > 0.01f)
    {
        const auto arc = arcPath (c, rArc, std::min (from, angle), std::max (from, angle));
        for (const auto& [w, a] : { std::pair<float, float> { 16.0f, 0.06f }, { 10.0f, 0.12f }, { 7.0f, 0.22f } })
        {
            g.setColour (col::accent.withAlpha (a));
            g.strokePath (arc, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        }
        const auto p0 = polar (c, rArc, from), p1 = polar (c, rArc, angle);
        juce::ColourGradient grad (col::accentDeep.brighter (0.25f), p0, col::accentCyan, p1, false);
        grad.addColour (0.55, col::accent);
        g.setGradientFill (grad);
        g.strokePath (arc, juce::PathStrokeType (4.6f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.strokePath (arcPath (c, rArc, angle > from ? std::max (from, angle - 0.5f) : angle, angle > from ? angle : std::min (from, angle + 0.5f)),
                      juce::PathStrokeType (1.2f));
    }

    // body
    const auto body = juce::Rectangle<float> (2.0f * rBody, 2.0f * rBody).withCentre (c);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (body.expanded (3.0f).translated (0.0f, 2.5f));
    juce::ColourGradient bodyGrad ((hot ? col::knobTop.brighter (0.12f) : col::knobTop), c.x - 14.0f, c.y - 20.0f,
                                   col::knobBot, c.x + 18.0f, c.y + rBody, true);
    g.setGradientFill (bodyGrad);
    g.fillEllipse (body);
    juce::ColourGradient rim (juce::Colour (0xff46536f), c.x, body.getY(), juce::Colour (0xff0a1020), c.x, body.getBottom(), false);
    rim.addColour (0.7, juce::Colour (0xff121a2c));
    g.setGradientFill (rim);
    g.drawEllipse (body.reduced (0.6f), 1.2f);
    g.setColour (juce::Colour (0xff0b49d6).withAlpha (0.25f));
    g.drawEllipse (body.expanded (1.6f), 1.0f);

    // pointer
    juce::Path ptr;
    ptr.startNewSubPath (polar (c, rBody * 0.52f, angle));
    ptr.lineTo (polar (c, rBody * 0.90f, angle));
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.strokePath (ptr, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (col::pointer);
    g.strokePath (ptr, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // label and value
    drawTracked (g, label, { 0.0f, kCentreY + 49.0f, (float) getWidth(), 26.0f }, 16.5f, col::text, juce::Justification::centred, 0.01f, Weight::medium);
    drawTracked (g, param.getCurrentValueAsText(), { 0.0f, kCentreY + 72.0f, (float) getWidth(), 22.0f }, 13.5f,
                 hot ? col::text : col::textSoft, juce::Justification::centred, 0.02f);
}

//==============================================================================
Segmented::Segmented (juce::RangedAudioParameter& p, SoundManager& s, juce::StringArray l, std::vector<int> idx)
    : param (p), sounds (s), labels (std::move (l)), indices (std::move (idx)),
      attachment (p, [this] (float v) { value = juce::roundToInt (v); repaint(); })
{
    attachment.sendInitialUpdate();
    setTitle (p.getName (64));
}

int Segmented::segmentAt (juce::Point<float> pos) const
{
    const int n = labels.size();
    if (n <= 0)
        return -1;
    return juce::jlimit (0, n - 1, (int) (pos.x / (float) getWidth() * (float) n));
}

void Segmented::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showParameterMenu (*this, param, sounds);
        return;
    }
    const int seg = segmentAt (e.position);
    if (seg < 0 || indices[(size_t) seg] == value)
        return;
    sounds.checkpoint();
    attachment.setValueAsCompleteGesture ((float) indices[(size_t) seg]);
}

void Segmented::mouseMove (const juce::MouseEvent& e)
{
    const int seg = segmentAt (e.position);
    if (seg != hover)
    {
        hover = seg;
        repaint();
    }
}

void Segmented::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

void Segmented::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.beginTransparencyLayer (dimmed ? 0.45f : 1.0f);
    fillPill (g, b, col::well, col::wellEdge);
    const int n = labels.size();
    const auto inner = b.reduced (3.0f);
    const float w = inner.getWidth() / (float) n;
    for (int i = 0; i < n; ++i)
    {
        const auto seg = juce::Rectangle<float> (inner.getX() + w * (float) i, inner.getY(), w, inner.getHeight());
        const bool sel = indices[(size_t) i] == value;
        if (sel)
        {
            const float r = seg.getHeight() * 0.5f;
            for (int k = 3; k >= 1; --k)
            {
                g.setColour (col::accent.withAlpha (0.07f * (float) (4 - k)));
                g.drawRoundedRectangle (seg.expanded (1.4f * (float) k), r + 1.4f * (float) k, 1.6f);
            }
            juce::ColourGradient grad (juce::Colour (0xff2b74ff), 0.0f, seg.getY(), juce::Colour (0xff0b37b4), 0.0f, seg.getBottom(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (seg, r);
            g.setColour (juce::Colour (0xff6db0ff).withAlpha (0.85f));
            g.drawRoundedRectangle (seg.reduced (0.5f), r - 0.5f, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.fillRoundedRectangle (seg.withHeight (seg.getHeight() * 0.45f).reduced (4.0f, 1.0f).translated (0.0f, 1.0f), r * 0.6f);
        }
        drawTracked (g, labels[i], seg, 14.5f, sel ? juce::Colours::white : (hover == i ? col::text : col::textSoft),
                     juce::Justification::centred, 0.01f, sel ? Weight::semibold : Weight::regular);
    }
    g.endTransparencyLayer();
}

//==============================================================================
Selector::Selector (juce::RangedAudioParameter& p, SoundManager& s)
    : param (p), sounds (s), attachment (p, [this] (float v) { value = juce::roundToInt (v); repaint(); })
{
    attachment.sendInitialUpdate();
    setTitle (p.getName (64));
}

int Selector::zoneAt (juce::Point<float> pos) const
{
    const float h = (float) getHeight();
    if (pos.x < h * 1.1f)
        return -1;
    if (pos.x > (float) getWidth() - h * 1.1f)
        return 1;
    return 0;
}

void Selector::step (int delta)
{
    const int n = param.getNumSteps();
    if (n <= 1)
        return;
    sounds.checkpoint();
    attachment.setValueAsCompleteGesture ((float) (((value + delta) % n + n) % n));
}

void Selector::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showParameterMenu (*this, param, sounds);
        return;
    }
    const int zone = zoneAt (e.position);
    if (zone != 0)
    {
        step (zone);
        return;
    }
    juce::PopupMenu menu;
    const auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&param);
    if (choice == nullptr)
        return;
    for (int i = 0; i < choice->choices.size(); ++i)
        menu.addItem (choice->choices[i], true, i == value, [this, i]
        {
            if (i == value)
                return;
            sounds.checkpoint();
            attachment.setValueAsCompleteGesture ((float) i);
        });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()));
}

void Selector::mouseMove (const juce::MouseEvent& e)
{
    const int z = zoneAt (e.position);
    if (z != hover)
    {
        hover = z;
        repaint();
    }
}

void Selector::mouseExit (const juce::MouseEvent&)
{
    hover = -2;
    repaint();
}

void Selector::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const float d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX;
    if (std::abs (d) < 1.0e-4f)
        return;
    step (d < 0.0f ? 1 : -1);
}

void Selector::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    fillPill (g, b, col::well, hover > -2 ? col::wellEdge.brighter (0.3f) : col::wellEdge);
    const float h = b.getHeight();
    drawChevron (g, { h * 0.62f, b.getCentreY() }, false, 6.0f, hover == -1 ? juce::Colours::white : col::textSoft);
    drawChevron (g, { b.getWidth() - h * 0.62f, b.getCentreY() }, true, 6.0f, hover == 1 ? juce::Colours::white : col::textSoft);
    drawTracked (g, param.getCurrentValueAsText(), b.reduced (h, 0.0f), 15.0f, hover == 0 ? juce::Colours::white : col::text,
                 juce::Justification::centred, 0.01f);
}

//==============================================================================
Action::Action (const juce::String& t, Icon i) : text (t), icon (i)
{
    setTitle (t);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Action::mouseUp (const juce::MouseEvent& e)
{
    if (isEnabled() && getLocalBounds().contains (e.getPosition()) && ! e.mods.isPopupMenu() && onClick)
        onClick();
}

void Action::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const bool over = isMouseOver() && isEnabled();
    const auto ink = ! isEnabled() ? col::textFaint : (over ? juce::Colours::white : col::textSoft);
    const auto c = b.getCentre();

    if (icon == Icon::undo || icon == Icon::redo)
    {
        const float d = icon == Icon::undo ? 1.0f : -1.0f;
        juce::Path p;
        p.startNewSubPath (c.x - d * 8.0f, c.y - 3.5f);
        p.lineTo (c.x + d * 3.0f, c.y - 3.5f);
        p.cubicTo (c.x + d * 9.0f, c.y - 3.5f, c.x + d * 9.0f, c.y + 6.5f, c.x + d * 3.0f, c.y + 6.5f);
        p.lineTo (c.x - d * 2.0f, c.y + 6.5f);
        juce::Path head;
        head.startNewSubPath (c.x - d * 4.0f, c.y - 7.5f);
        head.lineTo (c.x - d * 8.0f, c.y - 3.5f);
        head.lineTo (c.x - d * 4.0f, c.y + 0.5f);
        g.setColour (ink);
        g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath (head, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }
    if (icon == Icon::menu)
    {
        g.setColour (over ? juce::Colours::white : col::text);
        for (float dy : { -6.5f, 0.0f, 6.5f })
            g.drawLine (c.x - 10.0f, c.y + dy, c.x + 10.0f, c.y + dy, 2.2f);
        return;
    }

    const auto f = font (14.5f).withExtraKerningFactor (0.01f);
    if (highlight < 0)
    {
        g.setColour (ink);
        g.setFont (f);
        g.drawText (text, b, juce::Justification::centred, false);
        return;
    }
    // "A/B": the active letter is lit
    juce::GlyphArrangement ga;
    ga.addLineOfText (f, text, 0.0f, 0.0f);
    const float w = ga.getBoundingBox (0, -1, true).getWidth();
    float x = c.x - w * 0.5f;
    for (int i = 0; i < text.length(); ++i)
    {
        const auto ch = text.substring (i, i + 1);
        const bool lit = (i == 0 && highlight == 0) || (i == 2 && highlight == 1);
        g.setColour (lit ? col::accentHot : ink.withMultipliedAlpha (i == 1 ? 0.6f : 1.0f));
        g.setFont (f);
        const float cw = juce::GlyphArrangement::getStringWidth (f, ch);
        g.drawText (ch, juce::Rectangle<float> (x, b.getY(), cw + 1.0f, b.getHeight()), juce::Justification::centredLeft, false);
        x += cw;
    }
}

//==============================================================================
PresetBar::PresetBar (SoundManager& s) : sounds (s)
{
    setTitle ("Preset");
    refresh();
}

void PresetBar::refresh()
{
    const auto n = sounds.presetName();
    const bool m = sounds.isModified();
    if (n != name || m != modified)
    {
        name = n;
        modified = m;
        repaint();
    }
}

int PresetBar::zoneAt (juce::Point<float> pos) const
{
    if (pos.x < 46.0f)
        return -1;
    if (pos.x > (float) getWidth() - 46.0f)
        return 1;
    return 0;
}

void PresetBar::mouseDown (const juce::MouseEvent& e)
{
    const int z = zoneAt (e.position);
    if (z != 0 && ! e.mods.isPopupMenu())
        sounds.step (z);
    else
        showMenu();
}

void PresetBar::mouseMove (const juce::MouseEvent& e)
{
    const int z = zoneAt (e.position);
    if (z != hover)
    {
        hover = z;
        repaint();
    }
}

void PresetBar::mouseExit (const juce::MouseEvent&)
{
    hover = -2;
    repaint();
}

void PresetBar::showMenu()
{
    juce::PopupMenu menu, factory, user;
    const auto list = sounds.presets();
    const auto current = sounds.presetName();
    for (const auto& entry : list)
    {
        auto& target = entry.factory ? factory : user;
        target.addItem (entry.name, true, entry.name == current, [this, entry] { sounds.load (entry); });
    }
    menu.addSectionHeader ("Factory");
    for (juce::PopupMenu::MenuItemIterator it (factory); it.next();)
        menu.addItem (it.getItem());
    menu.addSectionHeader ("User");
    if (user.getNumItems() == 0)
        menu.addItem ("(none yet)", false, false, [] {});
    for (juce::PopupMenu::MenuItemIterator it (user); it.next();)
        menu.addItem (it.getItem());
    menu.addSeparator();
    menu.addItem ("Save Preset As...", [this] { savePresetDialog(); });
    menu.addItem ("Open Preset Folder", []
    {
        const auto folder = SoundManager::userFolder();
        folder.createDirectory();
        folder.startAsProcess();
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()));
}

void PresetBar::savePresetDialog()
{
    auto* top = findParentComponentOfClass<juce::AudioProcessorEditor>();
    auto* w = new juce::AlertWindow ("Save Preset", "Name of the new preset:", juce::MessageBoxIconType::NoIcon);
    w->setLookAndFeel (&getLookAndFeel());
    w->addTextEditor ("name", sounds.presetName() == "Default Preset" ? juce::String ("My Preset") : sounds.presetName());
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    if (top != nullptr)
    {
        top->addAndMakeVisible (w);
        w->setCentrePosition (top->getLocalBounds().getCentre());
    }
    juce::Component::SafePointer<PresetBar> self (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([self, w] (int result)
    {
        if (result == 1 && self != nullptr)
        {
            const auto nameText = w->getTextEditorContents ("name");
            if (! self->sounds.saveUserPreset (nameText))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save Preset",
                                                        "The preset could not be saved to\n" + SoundManager::userFolder().getFullPathName());
            self->refresh();
        }
    }), true);
}

void PresetBar::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    fillPill (g, b, juce::Colour (0xff02050c), juce::Colour (0xff13213f));
    const float cy = b.getCentreY();
    const auto tri = [&g] (float x, float y, bool right, juce::Colour c)
    {
        juce::Path p;
        const float d = right ? 1.0f : -1.0f;
        p.addTriangle (x + d * 6.0f, y, x - d * 4.5f, y - 7.5f, x - d * 4.5f, y + 7.5f);
        g.setColour (c.withAlpha (0.25f));
        g.strokePath (p, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved));
        g.setColour (c);
        g.fillPath (p);
    };
    tri (23.0f, cy, false, hover == -1 ? col::accentHot : col::accent);
    tri (b.getWidth() - 23.0f, cy, true, hover == 1 ? col::accentHot : col::accent);

    const auto f = font (14.5f).withExtraKerningFactor (0.01f);
    const auto mark = modified ? juce::String (" *") : juce::String();
    const float w = juce::GlyphArrangement::getStringWidth (f, name) + juce::GlyphArrangement::getStringWidth (f, mark);
    const float x0 = b.getCentreX() - w * 0.5f;
    g.setFont (f);
    g.setColour (hover == 0 ? juce::Colours::white : col::text);
    g.drawText (name, juce::Rectangle<float> (x0, b.getY(), w + 2.0f, b.getHeight()), juce::Justification::centredLeft, false);
    if (modified)
    {
        g.setColour (col::textDim);
        g.drawText (mark, juce::Rectangle<float> (x0 + juce::GlyphArrangement::getStringWidth (f, name), b.getY(), 20.0f, b.getHeight()),
                    juce::Justification::centredLeft, false);
    }
}

//==============================================================================
Toggle::Toggle (const juce::String& t, Style s) : text (t), style (s)
{
    setTitle (t);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Toggle::mouseUp (const juce::MouseEvent& e)
{
    if (getLocalBounds().contains (e.getPosition()) && ! e.mods.isPopupMenu() && onClick)
        onClick();
}

void Toggle::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const bool over = isMouseOver();
    if (style == Style::analyzer)
    {
        fillPill (g, b, juce::Colour (0xff030916).withAlpha (0.92f), over ? col::wellEdge.brighter (0.4f) : col::wellEdge);
        const float x0 = 17.0f, base = b.getCentreY() + 7.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float h = 5.0f + 3.4f * (float) i;
            g.setColour (on ? col::accent : col::textFaint);
            g.fillRoundedRectangle (x0 + 4.6f * (float) i, base - h, 3.0f, h, 0.8f);
        }
        drawTracked (g, text, { 44.0f, 0.0f, b.getWidth() - 74.0f, b.getHeight() }, 14.5f, on || over ? col::text : col::textSoft,
                     juce::Justification::centredLeft, 0.01f);
        drawDot (g, { b.getRight() - 19.0f, b.getCentreY() }, on);
        return;
    }
    drawTracked (g, text, b.withTrimmedRight (22.0f), 14.5f, over ? juce::Colours::white : (on ? col::text : col::textSoft),
                 juce::Justification::centredRight, 0.01f);
    drawDot (g, { b.getRight() - 8.0f, b.getCentreY() }, on);
}

ParamToggle::ParamToggle (juce::RangedAudioParameter& p, SoundManager& s, const juce::String& text)
    : param (p), sounds (s), toggle (text, Toggle::Style::plain),
      attachment (p, [this] (float v) { toggle.setOn (v > 0.5f); })
{
    addAndMakeVisible (toggle);
    toggle.onClick = [this]
    {
        sounds.checkpoint();
        attachment.setValueAsCompleteGesture (toggle.isOn() ? 0.0f : 1.0f);
    };
    attachment.sendInitialUpdate();
    setTitle (text);
}

//==============================================================================
EqMenuPill::EqMenuPill (juce::RangedAudioParameter& p, SoundManager& s, std::function<void()> reset)
    : param (p), sounds (s), resetEq (std::move (reset)),
      attachment (p, [this] (float v) { value = juce::roundToInt (v); repaint(); })
{
    attachment.sendInitialUpdate();
    setTitle ("EQ");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void EqMenuPill::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("EQ placement");
    const char* const names[] = { "Pre: before the saturation (shapes what saturates)",
                                  "Post: after the saturation and the Mix (tone of the output)",
                                  "Off" };
    for (int i = 0; i < 3; ++i)
        menu.addItem (names[i], true, i == value, [this, i]
        {
            if (i == value)
                return;
            sounds.checkpoint();
            attachment.setValueAsCompleteGesture ((float) i);
        });
    menu.addSeparator();
    menu.addItem ("Reset EQ (flat)", [this] { if (resetEq) resetEq(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

void EqMenuPill::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const bool over = isMouseOver();
    fillPill (g, b, juce::Colour (0xff030916).withAlpha (0.92f), over ? col::wellEdge.brighter (0.4f) : col::wellEdge);
    juce::Path wave;
    const float x0 = 15.0f, x1 = 39.0f, cy = b.getCentreY();
    for (int i = 0; i <= 32; ++i)
    {
        const float t = (float) i / 32.0f;
        const float x = x0 + (x1 - x0) * t, y = cy - 4.5f * std::sin (t * 2.0f * kPi);
        if (i == 0)
            wave.startNewSubPath (x, y);
        else
            wave.lineTo (x, y);
    }
    strokeWithGlow (g, wave, 2.0f, value == 2 ? col::textFaint : col::accent, col::accent, value == 2 ? 0.0f : 0.6f);
    const auto f = font (14.5f).withExtraKerningFactor (0.01f);
    g.setFont (f);
    g.setColour (value == 2 ? col::textSoft : col::text);
    g.drawText ("EQ", juce::Rectangle<float> (48.0f, 0.0f, 30.0f, b.getHeight()), juce::Justification::centredLeft, false);
    const char* const place[] = { "Pre", "Post", "Off" };
    g.setFont (font (12.5f));
    g.setColour (col::textDim);
    g.drawText (place[juce::jlimit (0, 2, value)], juce::Rectangle<float> (48.0f + juce::GlyphArrangement::getStringWidth (f, "EQ") + 7.0f, 0.0f, 40.0f, b.getHeight()),
                juce::Justification::centredLeft, false);
    juce::Path chev;
    const float cx = b.getRight() - 20.0f;
    chev.startNewSubPath (cx - 5.5f, cy - 2.5f);
    chev.lineTo (cx, cy + 3.0f);
    chev.lineTo (cx + 5.5f, cy - 2.5f);
    g.setColour (over ? juce::Colours::white : col::textSoft);
    g.strokePath (chev, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
}
