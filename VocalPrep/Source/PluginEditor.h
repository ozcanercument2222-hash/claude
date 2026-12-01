#pragma once

#include "PluginProcessor.h"
#include "UI/Theme.h"

#include <memory>

/** Vocal Prep editor: the approved mockup.

    Every control is bound to a real parameter through JUCE attachments; every display shows real
    data (the engine's atomic meters): the bars under the knobs are what each stage removes now, the
    segmented meter is the staged vocal's RMS. The editor never touches audio buffers.

    Layout: designed on a 960 x 540 canvas (vp::ui::dims, measured from the mockup) and scaled as a
    whole (70 - 160 %, fixed aspect ratio). The UI refreshes at 30 Hz and repaints only what changed. */
class VocalPrepAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer
{
public:
    static constexpr int kWidth = vp::ui::dims::width, kHeight = vp::ui::dims::height;

    explicit VocalPrepAudioProcessorEditor (VocalPrepAudioProcessor&);
    ~VocalPrepAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** For screenshots and tests: run one UI refresh now; set the size as a factor of the design size. */
    void refreshNow();
    void setUiScale (float);

    class Content;

private:
    void timerCallback() override;

    VocalPrepAudioProcessor& processorRef;
    vp::ui::Look look;
    std::unique_ptr<Content> content;
    std::unique_ptr<juce::TooltipWindow> tooltips;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalPrepAudioProcessorEditor)
};
