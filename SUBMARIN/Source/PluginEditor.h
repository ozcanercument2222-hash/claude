#pragma once

#include "PluginProcessor.h"
#include "UI/Theme.h"

#include <memory>

/** SUBMARIN editor: the approved mockup.

    Every control is bound to a real parameter through JUCE attachments; the display shows the EQ's
    real response and the plug-in's real output spectrum. The editor never touches audio buffers.

    Layout: designed on a 960 x 540 canvas (sbm::ui::dims) and scaled as a whole (75 - 200 %, fixed
    aspect ratio). The UI refreshes at 30 Hz and repaints only what changed. */
class SubmarinAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                           private juce::Timer
{
public:
    static constexpr int kWidth = sbm::ui::dims::width, kHeight = sbm::ui::dims::height;

    explicit SubmarinAudioProcessorEditor (SubmarinAudioProcessor&);
    ~SubmarinAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** For screenshots and tests: run one UI refresh now; set the size as a factor of the design size. */
    void refreshNow();
    void setUiScale (float);

    class Content;

private:
    void timerCallback() override;

    SubmarinAudioProcessor& processorRef;
    sbm::ui::Look look;
    std::unique_ptr<Content> content;
    std::unique_ptr<juce::TooltipWindow> tooltips;
    bool ready = false;                                  // until then, resizes are not the user's size

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SubmarinAudioProcessorEditor)
};
