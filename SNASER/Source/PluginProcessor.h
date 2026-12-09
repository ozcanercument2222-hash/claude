#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

#include "DSP/DeEsser.h"

namespace sns
{
    // Parameter ids: part of every saved session and automation lane. Never rename them.
    inline constexpr const char* kAmountId = "amount";
    inline constexpr const char* kListenId = "listen";
    inline constexpr const char* kBypassId = "bypass";

    inline constexpr float kDefaultAmount = 50.0f;   // percent
    inline constexpr float kMinUiScale = 1.0f, kMaxUiScale = 2.0f;
}

class SnaserAudioProcessor final : public juce::AudioProcessor
{
public:
    SnaserAudioProcessor();
    ~SnaserAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SNASER"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return &bypassParam; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::AudioProcessorValueTreeState apvts;
    juce::RangedAudioParameter& amountParam;
    juce::AudioParameterBool& listenParam;
    juce::AudioParameterBool& bypassParam;

    /** Meters for the editor: the largest value since the editor last took it (take = exchange 0). */
    struct Meters
    {
        std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }, grDb { 0.0f };
    } meters;

    /** Editor size, 1.0 = 300 x 300. Saved with the session. */
    float getUiScale() const noexcept { return uiScale.load(); }
    void setUiScale (float s) noexcept { uiScale.store (juce::jlimit (sns::kMinUiScale, sns::kMaxUiScale, s)); }

private:
    void run (juce::AudioBuffer<float>&, bool hostBypassed);
    static void raise (std::atomic<float>& meter, float value) noexcept;

    snaser::DeEsser engine;
    std::atomic<float> uiScale { 1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SnaserAudioProcessor)
};
