#include "PluginEditor.h"
#include "Parameters.h"
#include "UI/EqDisplay.h"
#include "UI/Widgets.h"

using namespace sbm::ui;

namespace
{
    // Measured from the mockup (1672 x 941) and scaled to the 960 x 540 canvas.
    const juce::Rectangle<float> kHeader { 11.5f, 11.5f, 937.0f, 49.0f };
    const juce::Rectangle<float> kDisplay { 13.0f, 63.0f, 935.0f, 250.0f };
    const juce::Rectangle<float> kPanel { 11.5f, 318.5f, 937.0f, 190.0f };
    const juce::Rectangle<float> kNotch { 369.0f, 316.0f, 218.0f, 40.0f };
    constexpr float kKnobY = 404.8f;
    constexpr float kDriveX = 151.0f, kMixX = 478.3f, kOutputX = 852.7f, kColumnX = 674.7f;
    constexpr float kDividerX[2] = { 268.2f, 772.3f };
    constexpr float kSeparatorX[3] = { 414.6f, 527.1f, 801.0f };

    juce::Rectangle<int> knobBounds (float centreX)
    {
        return juce::Rectangle<float> (centreX - Knob::kWidth * 0.5f, kKnobY - Knob::kCentreY, Knob::kWidth, Knob::kHeight).toNearestInt();
    }

    /** The mockup's "S": a thick stroked S with a blue gradient. */
    void drawLogo (juce::Graphics& g, juce::Rectangle<float> box)
    {
        const float s = box.getWidth() / 36.0f;
        const auto pt = [&] (float x, float y) { return juce::Point<float> (box.getX() + x * s, box.getY() + y * s); };
        juce::Path p;
        p.startNewSubPath (pt (31.0f, 6.5f));
        p.lineTo (pt (12.5f, 6.5f));
        p.quadraticTo (pt (5.0f, 6.5f), pt (5.0f, 12.3f));
        p.quadraticTo (pt (5.0f, 18.0f), pt (12.5f, 18.0f));
        p.lineTo (pt (23.5f, 18.0f));
        p.quadraticTo (pt (31.0f, 18.0f), pt (31.0f, 23.7f));
        p.quadraticTo (pt (31.0f, 29.5f), pt (23.5f, 29.5f));
        p.lineTo (pt (5.0f, 29.5f));
        juce::Path shape;
        juce::PathStrokeType (7.0f * s, juce::PathStrokeType::curved, juce::PathStrokeType::butt).createStrokedPath (shape, p);
        // slanted terminals, as in the mockup
        juce::Path cut;
        cut.startNewSubPath (pt (-2.0f, -2.0f));
        cut.lineTo (pt (37.0f, -2.0f));
        cut.lineTo (pt (37.0f, 3.0f));
        cut.lineTo (pt (33.5f, 10.0f));
        cut.lineTo (pt (37.0f, 10.0f));
        cut.lineTo (pt (37.0f, 38.0f));
        cut.lineTo (pt (-2.0f, 38.0f));
        cut.lineTo (pt (-2.0f, 33.0f));
        cut.lineTo (pt (2.5f, 26.0f));
        cut.lineTo (pt (-2.0f, 26.0f));
        cut.closeSubPath();
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (cut);
        g.setColour (col::accent.withAlpha (0.18f));
        g.strokePath (shape, juce::PathStrokeType (4.0f * s));
        juce::ColourGradient grad (juce::Colour (0xff5cc8ff), box.getX(), box.getY(), juce::Colour (0xff0a55d8), box.getX(), box.getBottom(), false);
        grad.addColour (0.5, juce::Colour (0xff2a8cff));
        g.setGradientFill (grad);
        g.fillPath (shape);
        g.setColour (juce::Colours::white.withAlpha (0.28f));
        g.strokePath (shape, juce::PathStrokeType (0.8f * s));
    }
}

//==============================================================================
class SubmarinAudioProcessorEditor::Content final : public juce::Component
{
public:
    explicit Content (SubmarinAudioProcessor& p)
        : proc (p), state (p.getState()), sounds (p.getSounds()),
          display (state, sounds, p.getAnalyzer()),
          eqPill (param (sbm::ids::eqPlace), sounds, [this] { display.resetEq(); }),
          analyzer ("Analyzer", Toggle::Style::analyzer),
          drive (param (sbm::ids::drive), sounds, "Drive", false),
          mix (param (sbm::ids::mix), sounds, "Mix", false),
          output (param (sbm::ids::output), sounds, "Output", true),
          stereo (param (sbm::ids::stereo), sounds, { "M/S", "Stereo" }, { 1, 0 }),
          mode (param (sbm::ids::mode), sounds, { "Saturation", "Harmonic" }, { 0, 1 }),
          type (param (sbm::ids::type), sounds),
          undo ("Undo", Action::Icon::undo), redo ("Redo", Action::Icon::redo),
          ab ("A/B"), copy ("Copy"), menu ("Menu", Action::Icon::menu),
          presets (sounds),
          autoGain (param (sbm::ids::autoGain), sounds, "Auto Gain")
    {
        setSize (dims::width, dims::height);

        addAndMakeVisible (display);
        addAndMakeVisible (eqPill);
        addAndMakeVisible (analyzer);
        for (auto* k : { &drive, &mix, &output })
            addAndMakeVisible (*k);
        addAndMakeVisible (type);
        addAndMakeVisible (mode);
        addAndMakeVisible (stereo);                       // in front of the Mix knob's top
        for (auto* a : { &undo, &redo, &ab, &copy, &menu })
            addAndMakeVisible (*a);
        addAndMakeVisible (presets);
        addAndMakeVisible (autoGain);

        drive.setTooltip ("Drive: how hard the signal hits the curve (-6 to +36 dB into it). With Auto Gain on it changes "
                          "the colour, not the loudness. Shift + drag: fine; double-click: default; right-click: enter a value.");
        mix.setTooltip ("Mix: the saturated signal blended with the dry one (the dry is latency-aligned, so no phasing).");
        output.setTooltip ("Output: level after everything, -24 to +24 dB.");
        type.setTooltip ("Saturation type (the curve): Classic, Tape, Tube, Diode, Transistor, Fuzz, Clip. "
                         "Arrows or mouse wheel: step; the name: the list.");
        mode.setTooltip ("Saturation: the signal itself drives the curve (louder = more saturation, peaks get rounded).\n"
                         "Harmonic: the curve works on the signal's shape, so the same harmonics are added at any level "
                         "and the peaks keep their height.");
        stereo.setTooltip ("M/S: the curve works on mid and side separately (harmonics of the centre stay in the centre).\n"
                           "Stereo: left and right separately.");
        eqPill.setTooltip ("EQ placement: Pre (before the saturation: shapes what saturates), Post (after the saturation "
                           "and the Mix: the tone of the output) or Off. Drag a node: frequency and gain; wheel: width (Q); "
                           "double-click: reset the band; right-click: values.");
        analyzer.setTooltip ("Analyzer: the spectrum of SUBMARIN's output (4.5 dB/octave slope).");
        autoGain.setTooltip ("Auto Gain: keeps the loudness the same while you change Drive and Type (calibrated at "
                             "-18 dBFS RMS), so you judge the colour, not the level.");
        undo.setTooltip ("Undo");
        redo.setTooltip ("Redo");
        ab.setTooltip ("A/B: switch between two settings (the lit letter is the one you hear).");
        copy.setTooltip ("Copy the current setting to the other slot (A to B, or B to A).");
        presets.setTooltip ("Presets: arrows = previous / next; the name = the list, Save Preset As..., the preset folder.");
        menu.setTooltip ("Oversampling, Auto Gain, EQ, size, presets, about.");

        undo.onClick = [this] { sounds.undo(); };
        redo.onClick = [this] { sounds.redo(); };
        ab.onClick = [this] { sounds.toggleAB(); };
        copy.onClick = [this] { sounds.copyToOther(); };
        menu.onClick = [this] { showMainMenu(); };
        analyzer.onClick = [this] { proc.setAnalyzerOn (! proc.isAnalyzerOn()); refresh(); };
    }

    void resized() override
    {
        display.setBounds (kDisplay.toNearestInt());
        eqPill.setBounds (41, 73, 125, 29);
        analyzer.setBounds (797, 73, 127, 29);

        drive.setBounds (knobBounds (kDriveX));
        mix.setBounds (knobBounds (kMixX));
        output.setBounds (knobBounds (kOutputX));
        stereo.setBounds (376, 322, 204, 30);
        type.setBounds (593, 389, 163, 29);
        mode.setBounds (593, 461, 163, 29);

        undo.setBounds (344, 23, 30, 26);
        redo.setBounds (376, 23, 30, 26);
        ab.setBounds (424, 23, 44, 26);
        copy.setBounds (470, 23, 48, 26);
        presets.setBounds (543, 22, 241, 31);
        autoGain.setBounds (809, 23, 88, 26);
        menu.setBounds (903, 22, 30, 28);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (col::bg);
        paintHeader (g);
        paintPanel (g);
    }

    void refresh()
    {
        undo.setEnabled (sounds.canUndo());
        redo.setEnabled (sounds.canRedo());
        ab.setHighlight (sounds.activeSlot());
        copy.setTooltip (sounds.activeSlot() == 0 ? "Copy A to B" : "Copy B to A");
        presets.refresh();
        stereo.setDimmed (! proc.isStereo());
        analyzer.setOn (proc.isAnalyzerOn());
        display.refresh (proc.getEngineSampleRate(), proc.isAnalyzerOn());
    }

private:
    juce::RangedAudioParameter& param (const juce::ParameterID& id)
    {
        return *state.getParameter (id.getParamID());
    }

    void paintHeader (juce::Graphics& g)
    {
        // the bar, and the logo's tab with its slanted edge
        juce::ColourGradient bar (col::header.brighter (0.06f), 0.0f, kHeader.getY(), col::header, 0.0f, kHeader.getBottom(), false);
        g.setGradientFill (bar);
        g.fillRoundedRectangle (kHeader, 10.0f);
        g.setColour (col::edge);
        g.drawRoundedRectangle (kHeader.reduced (0.5f), 10.0f, 1.0f);

        juce::Path tab;
        tab.startNewSubPath (kHeader.getX() + 10.0f, kHeader.getY());
        tab.lineTo (338.0f, kHeader.getY());
        tab.lineTo (311.0f, kHeader.getBottom());
        tab.lineTo (kHeader.getX() + 10.0f, kHeader.getBottom());
        tab.quadraticTo (kHeader.getX(), kHeader.getBottom(), kHeader.getX(), kHeader.getBottom() - 10.0f);
        tab.lineTo (kHeader.getX(), kHeader.getY() + 10.0f);
        tab.quadraticTo (kHeader.getX(), kHeader.getY(), kHeader.getX() + 10.0f, kHeader.getY());
        tab.closeSubPath();
        juce::ColourGradient tg (col::headerTab.brighter (0.08f), 0.0f, kHeader.getY(), col::headerTab, 0.0f, kHeader.getBottom(), false);
        g.setGradientFill (tg);
        g.fillPath (tab);
        juce::Path slant;
        slant.startNewSubPath (338.0f, kHeader.getY() + 0.5f);
        slant.lineTo (311.0f, kHeader.getBottom() - 0.5f);
        g.setColour (col::edgeGlow.withAlpha (0.45f));
        g.strokePath (slant, juce::PathStrokeType (1.2f));
        g.setColour (col::edgeGlow.withAlpha (0.12f));
        g.strokePath (slant, juce::PathStrokeType (4.0f));

        drawLogo (g, { 34.5f, 17.5f, 36.0f, 36.0f });
        g.setColour (col::divider);
        g.fillRect (86.0f, 21.0f, 1.0f, 30.0f);
        drawTracked (g, "SUBMARIN", { 99.0f, 17.0f, 210.0f, 27.0f }, 21.5f, juce::Colour (0xffe2e9f6), juce::Justification::centredLeft, 0.50f);
        drawTracked (g, "SATURATION", { 101.0f, 42.0f, 200.0f, 14.0f }, 10.5f, juce::Colour (0xffaebbd6), juce::Justification::centredLeft, 1.06f);

        for (float x : kSeparatorX)
        {
            g.setColour (col::divider);
            g.fillRect (x, 25.5f, 1.0f, 21.5f);
        }
    }

    void paintPanel (juce::Graphics& g)
    {
        // the bottom panel: rounded top corners, bevelled bottom corners, lit rim
        const auto b = kPanel;
        const float r = 12.0f, bevel = 24.0f;
        juce::Path shape;
        shape.startNewSubPath (b.getX() + r, b.getY());
        shape.lineTo (b.getRight() - r, b.getY());
        shape.quadraticTo (b.getRight(), b.getY(), b.getRight(), b.getY() + r);
        shape.lineTo (b.getRight(), b.getBottom() - bevel);
        shape.lineTo (b.getRight() - bevel, b.getBottom());
        shape.lineTo (b.getX() + bevel, b.getBottom());
        shape.lineTo (b.getX(), b.getBottom() - bevel);
        shape.lineTo (b.getX(), b.getY() + r);
        shape.quadraticTo (b.getX(), b.getY(), b.getX() + r, b.getY());
        shape.closeSubPath();

        juce::ColourGradient fill (col::panelTop, 0.0f, b.getY(), col::panelBot, 0.0f, b.getBottom(), false);
        g.setGradientFill (fill);
        g.fillPath (shape);
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (shape);
            // faint diagonal sheen bands
            for (int i = 0; i < 3; ++i)
            {
                juce::Path band;
                const float x0 = 300.0f + 26.0f * (float) i;
                band.addQuadrilateral (x0, b.getBottom(), x0 + 14.0f, b.getBottom(), x0 + 150.0f, b.getY(), x0 + 136.0f, b.getY());
                g.setColour (juce::Colours::white.withAlpha (0.012f));
                g.fillPath (band);
            }
            // the rim's inner glow (left, bottom, right)
            juce::ColourGradient glow (col::edgeGlow.withAlpha (0.0f), 0.0f, b.getY() + 40.0f, col::edgeGlow.withAlpha (0.20f), 0.0f, b.getBottom(), false);
            g.setGradientFill (glow);
            g.strokePath (shape, juce::PathStrokeType (10.0f));
        }
        juce::ColourGradient rim (col::edge, 0.0f, b.getY(), col::edgeGlow.withAlpha (0.95f), 0.0f, b.getBottom(), false);
        rim.addColour (0.35, col::edge.brighter (0.2f));
        g.setGradientFill (rim);
        g.strokePath (shape, juce::PathStrokeType (1.4f));

        // the base under the panel
        juce::Path base;
        base.startNewSubPath (b.getX() + 22.0f, b.getBottom() + 4.0f);
        base.lineTo (b.getX() + 36.0f, b.getBottom() + 14.0f);
        base.lineTo (b.getRight() - 36.0f, b.getBottom() + 14.0f);
        base.lineTo (b.getRight() - 22.0f, b.getBottom() + 4.0f);
        g.setColour (col::edgeGlow.withAlpha (0.35f));
        g.strokePath (base, juce::PathStrokeType (1.0f));

        // the notch that holds M/S | Stereo
        g.setColour (col::bg);
        g.fillRoundedRectangle (kNotch, kNotch.getHeight() * 0.5f);
        g.setColour (col::edge.brighter (0.25f));
        g.drawRoundedRectangle (kNotch.reduced (0.5f), kNotch.getHeight() * 0.5f, 1.0f);

        // dividers and the labels of the right column
        for (float x : kDividerX)
        {
            juce::ColourGradient d (col::divider.withAlpha (0.0f), x, 353.0f, col::divider, x, 423.0f, false);
            d.addColour (1.0, col::divider.withAlpha (0.0f));
            g.setGradientFill (juce::ColourGradient (col::divider.withAlpha (0.0f), x, 353.0f, col::divider.withAlpha (0.0f), x, 494.0f, false));
            g.setGradientFill (d);
            g.fillRect (x, 353.0f, 1.0f, 70.0f);
            juce::ColourGradient d2 (col::divider, x, 423.0f, col::divider.withAlpha (0.0f), x, 494.0f, false);
            g.setGradientFill (d2);
            g.fillRect (x, 423.0f, 1.0f, 71.0f);
        }
        drawTracked (g, "Saturation Type", { kColumnX - 90.0f, 363.0f, 180.0f, 21.0f }, 14.5f, col::text, juce::Justification::centred, 0.01f);
        drawTracked (g, "Mode", { kColumnX - 90.0f, 440.0f, 180.0f, 18.0f }, 13.0f, col::textSoft, juce::Justification::centred, 0.01f);
        g.setColour (col::divider.withAlpha (0.7f));
        g.fillRect (kColumnX - 62.0f, 432.0f, 124.0f, 1.0f);
    }

    void showMainMenu()
    {
        juce::PopupMenu m, osMenu, eqMenu, sizeMenu;
        auto& os = param (sbm::ids::oversampling);
        const int osNow = juce::roundToInt (os.convertFrom0to1 (os.getValue()));
        const double fs = proc.getEngineSampleRate();
        for (int i = 0; i < sbm::choices::oversampling.size(); ++i)
        {
            const int lat = proc.latencyFor (i);
            const auto label = sbm::choices::oversampling[i] + (lat > 0 ? "   (latency " + juce::String (1000.0 * lat / fs, 2) + " ms)" : juce::String ("   (no latency)"));
            osMenu.addItem (label, true, i == osNow, [this, i]
            {
                setParameter (param (sbm::ids::oversampling), (float) i);
            });
        }
        m.addSubMenu ("Oversampling", osMenu);
        auto& ag = param (sbm::ids::autoGain);
        m.addItem ("Auto Gain", true, ag.getValue() > 0.5f, [this]
        {
            auto& p = param (sbm::ids::autoGain);
            sounds.checkpoint();
            setParameter (p, p.getValue() > 0.5f ? 0.0f : 1.0f);
        });
        auto& place = param (sbm::ids::eqPlace);
        const int placeNow = juce::roundToInt (place.convertFrom0to1 (place.getValue()));
        for (int i = 0; i < 3; ++i)
            eqMenu.addItem (sbm::choices::eqPlace[i], true, i == placeNow, [this, i]
            {
                sounds.checkpoint();
                setParameter (param (sbm::ids::eqPlace), (float) i);
            });
        eqMenu.addSeparator();
        eqMenu.addItem ("Reset EQ (flat)", [this] { display.resetEq(); });
        m.addSubMenu ("EQ", eqMenu);
        m.addSeparator();
        const float scale = proc.getUiScale();
        for (float s : { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f })
            sizeMenu.addItem (juce::String (juce::roundToInt (s * 100.0f)) + " %", true, std::abs (scale - s) < 0.01f, [this, s]
            {
                if (auto* ed = findParentComponentOfClass<SubmarinAudioProcessorEditor>())
                    ed->setUiScale (s);
            });
        m.addSubMenu ("Size", sizeMenu);
        m.addSeparator();
        m.addItem ("Save Preset As...", [this] { presets.savePresetDialog(); });
        m.addItem ("Open Preset Folder", []
        {
            const auto folder = sbm::SoundManager::userFolder();
            folder.createDirectory();
            folder.startAsProcess();
        });
        m.addItem ("Reset to Default", [this] { sounds.resetToDefault(); });
        m.addSeparator();
        m.addItem ("About SUBMARIN", []
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "SUBMARIN " SBM_VERSION_STRING,
                                                    "Saturation and distortion\nDript Audio\n\nInterface font: Inter (SIL Open Font License 1.1)");
        });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menu));
    }

    SubmarinAudioProcessor& proc;
    juce::AudioProcessorValueTreeState& state;
    sbm::SoundManager& sounds;

    EqDisplay display;
    EqMenuPill eqPill;
    Toggle analyzer;
    Knob drive, mix, output;
    Segmented stereo, mode;
    Selector type;
    Action undo, redo, ab, copy, menu;
    PresetBar presets;
    ParamToggle autoGain;
};

//==============================================================================
SubmarinAudioProcessorEditor::SubmarinAudioProcessorEditor (SubmarinAudioProcessor& p)
    : juce::AudioProcessorEditor (p), processorRef (p)
{
    const float savedScale = p.getUiScale();             // read first: resize limits resize us on the way
    setLookAndFeel (&look);
    content = std::make_unique<Content> (p);
    addAndMakeVisible (*content);
    tooltips = std::make_unique<juce::TooltipWindow> (this, 700);

    setResizable (true, true);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) kWidth / (double) kHeight);
    setResizeLimits (juce::roundToInt (kWidth * SubmarinAudioProcessor::kMinUiScale), juce::roundToInt (kHeight * SubmarinAudioProcessor::kMinUiScale),
                     juce::roundToInt (kWidth * SubmarinAudioProcessor::kMaxUiScale), juce::roundToInt (kHeight * SubmarinAudioProcessor::kMaxUiScale));
    ready = true;
    setSize (juce::roundToInt (kWidth * savedScale), juce::roundToInt (kHeight * savedScale));
    content->refresh();
    startTimerHz (30);
}

SubmarinAudioProcessorEditor::~SubmarinAudioProcessorEditor()
{
    stopTimer();
    content.reset();
    setLookAndFeel (nullptr);
}

void SubmarinAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (col::bg);
}

void SubmarinAudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / (float) kWidth;
    content->setTransform (juce::AffineTransform::scale (s));
    content->setBounds (0, 0, kWidth, kHeight);
    if (ready)
        processorRef.setUiScale (s);
}

void SubmarinAudioProcessorEditor::setUiScale (float s)
{
    s = juce::jlimit (SubmarinAudioProcessor::kMinUiScale, SubmarinAudioProcessor::kMaxUiScale, s);
    setSize (juce::roundToInt (kWidth * s), juce::roundToInt (kHeight * s));
}

void SubmarinAudioProcessorEditor::refreshNow()
{
    content->refresh();
}

void SubmarinAudioProcessorEditor::timerCallback()
{
    content->refresh();
}
