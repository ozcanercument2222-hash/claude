#include "PluginEditor.h"
#include "Parameters/ParameterIDs.h"
#include "UI/Controls.h"

#include <array>

using namespace vp::ui;

namespace
{
    // Measured from the mockup (1672 x 941) and scaled to the 960 x 540 canvas.
    constexpr float kKnobX[4] = { 131.0f, 366.0f, 598.0f, 831.0f };
    constexpr float kKnobY = 205.0f, kKnobSize = 150.0f;
    constexpr float kLabelY = 303.0f, kBarY = 339.0f;
    constexpr float kHeaderLine = 80.0f, kSectionLine = 409.0f;
    const juce::Rectangle<float> kFrame { 6.0f, 6.0f, 948.0f, 528.0f };

    const char* const kLabels[4] = { "DE-NOISE", "DE-REVERB", "DE-BREATH", "DE-BLEED" };
    const char* const kTips[4] = {
        "De-noise: removes steady background noise (hiss, hum, room tone). The bar shows what it removes now.",
        "De-reverb: shortens the room's reverb tail after each note; sustained notes stay.",
        "De-breath: turns the breaths between phrases down.",
        "De-bleed: removes the beat that leaked into the vocal mic. Needs SC: route the beat's track to Vocal Prep's sidechain input in your DAW."
    };
}

//==============================================================================
class VocalPrepAudioProcessorEditor::Content final : public juce::Component
{
public:
    explicit Content (VocalPrepAudioProcessor& p)
        : proc (p),
          knobs { Knob (param (vp::ids::denoise)), Knob (param (vp::ids::dereverb)), Knob (param (vp::ids::debreath)), Knob (param (vp::ids::debleed)) },
          scSwitch (param (vp::ids::sidechain)),
          zlSwitch (param (vp::ids::zeroLatency)),
          staging (param (vp::ids::staging)),
          rms (param (vp::ids::stagingTarget))
    {
        setSize (dims::width, dims::height);
        for (int i = 0; i < 4; ++i)
        {
            knobs[(size_t) i].setTooltip (kTips[i]);
            knobs[(size_t) i].setTitle (kLabels[i]);
            addAndMakeVisible (knobs[(size_t) i]);
            bars[(size_t) i].setTooltip ("What " + juce::String (kLabels[i]).toLowerCase() + " removes now");
            addAndMakeVisible (bars[(size_t) i]);
        }
        scSwitch.setTooltip ("SC: De-bleed uses the sidechain input (the beat). Route the beat's track to Vocal Prep's sidechain in your DAW.");
        zlSwitch.setTooltip ("Zero latency for live tracking (a little less clean). Off: best quality, about 23 ms latency, which the DAW compensates.");
        staging.setTooltip ("Vocal staging: click, then play the vocal. It learns the singing's level and sets it to the target RMS "
                            "(the white marker), before the cleaning. Double-click or right-click: learn again.");
        rms.setTooltip ("RMS of the staged vocal (300 ms). Drag the marker to change the staging target; double-click it for -18 dB.");
        staging.onRelearn = [this] { proc.relearnStaging(); };
        addAndMakeVisible (scSwitch);
        addAndMakeVisible (zlSwitch);
        addAndMakeVisible (staging);
        addAndMakeVisible (rms);
    }

    void resized() override
    {
        for (int i = 0; i < 4; ++i)
        {
            knobs[(size_t) i].setBounds (juce::Rectangle<float> (kKnobSize, kKnobSize).withCentre ({ kKnobX[i], kKnobY }).toNearestInt());
            bars[(size_t) i].setBounds (juce::Rectangle<float> (kKnobX[i] - 92.0f, kBarY - 12.0f, 185.0f, 24.0f).toNearestInt());
        }
        scSwitch.setBounds (664, 34, 40, 22);
        zlSwitch.setBounds (782, 34, 40, 22);
        staging.setBounds (32, 440, 300, 54);
        rms.setBounds (364, 426, 570, 62);                 // right edge = ZERO LATENCY's
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (col::bg);
        g.setGradientFill (juce::ColourGradient (col::frameTop, 0.0f, kFrame.getY(), col::frameBot, 0.0f, kFrame.getBottom(), false));
        g.fillRoundedRectangle (kFrame, dims::frameCorner);
        g.setColour (col::edge);
        g.drawRoundedRectangle (kFrame.reduced (0.5f), dims::frameCorner, 1.0f);

        // header: wordmark, switch labels, dividers
        drawTracked (g, "VOCAL PREP", { 33.0f, 20.0f, 420.0f, 48.0f }, 40.0f, col::text, juce::Justification::centredLeft, 0.07f, Weight::semibold);
        if (bypassed)                                   // the host (or automation) bypasses the plug-in
        {
            const juce::Rectangle<float> tag { 332.0f, 33.0f, 96.0f, 22.0f };
            g.setColour (col::warn.withAlpha (0.12f));
            g.fillRoundedRectangle (tag, 4.0f);
            g.setColour (col::warn.withAlpha (0.7f));
            g.drawRoundedRectangle (tag.reduced (0.5f), 4.0f, 1.0f);
            drawTracked (g, "BYPASSED", tag, 12.0f, col::warn, juce::Justification::centred, 0.08f, Weight::semibold);
        }
        drawTracked (g, "SC", { 714.0f, 30.0f, 36.0f, 30.0f }, 15.0f, scWarn ? col::warn : col::textDim, juce::Justification::centredLeft, 0.04f, Weight::medium);
        drawTracked (g, "ZERO LATENCY", { 830.0f, 30.0f, 104.0f, 30.0f }, 15.0f, col::textDim, juce::Justification::centredRight, 0.04f, Weight::medium);
        g.setColour (col::divider);
        g.fillRect (761.0f, 25.0f, 1.0f, 38.0f);
        g.fillRect (kFrame.getX() + 1.0f, kHeaderLine, kFrame.getWidth() - 2.0f, 1.0f);
        g.fillRect (kFrame.getX() + 1.0f, kSectionLine, kFrame.getWidth() - 2.0f, 1.0f);

        for (int i = 0; i < 4; ++i)
        {
            const bool dim = i == 3 && ! scOn;
            drawTracked (g, kLabels[i], { kKnobX[i] - 100.0f, kLabelY - 13.0f, 200.0f, 26.0f }, 17.5f,
                         (dim ? col::textFaint : col::text).withMultipliedAlpha (bypassed ? kBypassAlpha : 1.0f),
                         juce::Justification::centred, 0.05f, Weight::medium);
        }
    }

    void refresh (double t)
    {
        const auto& m = proc.getMeters();
        scOn = param (vp::ids::sidechain).getValue() > 0.5f;
        const bool connected = proc.isSidechainConnected();
        const float scDb = m.sidechainDb.load();
        if (scOn && connected && scDb > -70.0f)
            lastBeat = t;
        const bool noBeat = scOn && (! connected || t - lastBeat > 1.5);

        const std::array<float, 4> red = { m.denoiseDb.load(), m.dereverbDb.load(), m.debreathDb.load(), m.debleedDb.load() };
        for (int i = 0; i < 4; ++i)
        {
            juce::String status;
            if (i == 3 && ! scOn)
                status = "SC OFF";
            else if (i == 3 && noBeat)
                status = "NO BEAT";
            bars[(size_t) i].setValue (red[(size_t) i], status, i == 3 && scOn && noBeat);
        }
        knobs[3].setDimmed (! scOn);
        staging.setStatus (m.learnedSeconds.load(), m.stagingGainDb.load(), t);
        rms.setLevel (m.rmsDb.load());

        const bool byp = param (vp::ids::bypass).getValue() > 0.5f;
        if (byp != bypassed)
        {
            bypassed = byp;
            for (auto& k : knobs) k.setAlpha (byp ? kBypassAlpha : 1.0f);
            for (auto& b : bars) b.setAlpha (byp ? kBypassAlpha : 1.0f);
            staging.setAlpha (byp ? kBypassAlpha : 1.0f);
            rms.setAlpha (byp ? kBypassAlpha : 1.0f);
            repaint();
        }

        if (noBeat != scWarn || scOn != lastScOn)
        {
            scWarn = noBeat;
            lastScOn = scOn;
            scSwitch.setTooltip (noBeat ? "SC is on but no beat arrives: route the beat's track to Vocal Prep's sidechain input in your DAW."
                                        : "SC: De-bleed uses the sidechain input (the beat). Route the beat's track to Vocal Prep's sidechain in your DAW.");
            repaint();
        }
    }

private:
    juce::RangedAudioParameter& param (const juce::ParameterID& id) const
    {
        return *proc.getState().getParameter (id.getParamID());
    }

    VocalPrepAudioProcessor& proc;
    std::array<Knob, 4> knobs;
    std::array<ReductionBar, 4> bars;
    Switch scSwitch, zlSwitch;
    StagingButton staging;
    RmsMeter rms;
    bool scOn = false, scWarn = false, lastScOn = false, bypassed = false;
    static constexpr float kBypassAlpha = 0.45f;        // bypassed: dimmed, still readable and operable
    double lastBeat = -100.0;
};

//==============================================================================
VocalPrepAudioProcessorEditor::VocalPrepAudioProcessorEditor (VocalPrepAudioProcessor& p)
    : juce::AudioProcessorEditor (&p), processorRef (p)
{
    setLookAndFeel (&look);
    content = std::make_unique<Content> (p);
    addAndMakeVisible (*content);
    tooltips = std::make_unique<juce::TooltipWindow> (this, 700);

    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio ((double) kWidth / (double) kHeight);
        c->setSizeLimits (juce::roundToInt (kWidth * VocalPrepAudioProcessor::kMinUiScale), juce::roundToInt (kHeight * VocalPrepAudioProcessor::kMinUiScale),
                          juce::roundToInt (kWidth * VocalPrepAudioProcessor::kMaxUiScale), juce::roundToInt (kHeight * VocalPrepAudioProcessor::kMaxUiScale));
    }
    const float s = p.getUiScale();
    setSize (juce::roundToInt (kWidth * s), juce::roundToInt (kHeight * s));
    refreshNow();
    startTimerHz (30);
}

VocalPrepAudioProcessorEditor::~VocalPrepAudioProcessorEditor()
{
    stopTimer();
    tooltips.reset();
    content.reset();
    setLookAndFeel (nullptr);
}

void VocalPrepAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (col::bg);
}

void VocalPrepAudioProcessorEditor::resized()
{
    const float scale = (float) getWidth() / (float) kWidth;
    content->setTransform (juce::AffineTransform::scale (scale));
    content->setBounds (0, 0, kWidth, kHeight);
    processorRef.setUiScale (scale);
}

void VocalPrepAudioProcessorEditor::setUiScale (float s)
{
    s = juce::jlimit (VocalPrepAudioProcessor::kMinUiScale, VocalPrepAudioProcessor::kMaxUiScale, s);
    setSize (juce::roundToInt (kWidth * s), juce::roundToInt (kHeight * s));
}

void VocalPrepAudioProcessorEditor::refreshNow()
{
    content->refresh (juce::Time::getMillisecondCounterHiRes() * 0.001);
}

void VocalPrepAudioProcessorEditor::timerCallback()
{
    refreshNow();
}
