#pragma once

#include "DSP/VocalPrepEngine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

/** Vocal Prep audio processor: parameters, buses, latency, state; the DSP is vp::dsp::Engine.

    Buses
      main      mono or stereo in = out (the vocal)
      sidechain mono or stereo, optional (the beat): route the beat's track to it in the DAW and
                switch SC on; De-bleed then cancels the beat that leaked into the vocal mic

    Threads
      parameters    atomics inside the APVTS: read by the audio thread once per block
      meters        audio thread writes atomics (Engine::meters), the editor reads them
      latency       ZERO LATENCY changes it; the host is told from the message thread
      staging state learned on the audio thread, published through atomics; saved with the session */
class VocalPrepAudioProcessor final : public juce::AudioProcessor,
                                      private juce::AudioProcessorValueTreeState::Listener,
                                      private juce::AsyncUpdater
{
public:
    static constexpr float kMinUiScale = 0.7f, kMaxUiScale = 1.6f;
    /** Written into every saved state; raise it (and convert older states on load) if the meaning of a
        saved value ever changes. A state without it is read as version 1. */
    static constexpr int kStateVersion = 1;

    VocalPrepAudioProcessor();
    ~VocalPrepAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Vocal Prep"; }      // = PRODUCT_NAME (also built into the tests)
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    /** The Bypass parameter is the host's bypass; bypassed audio stays latency-compensated. */
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    const vp::dsp::Meters& getMeters() const noexcept { return engine.meters; }

    /** Vocal staging: forget what was learned and learn again from the singing that plays next. */
    void relearnStaging() noexcept { engine.resetStaging(); }
    /** Is the sidechain bus connected by the host (it may still be silent: see Meters::sidechainDb). */
    bool isSidechainConnected() const noexcept { return sidechainConnected.load(); }
    /** The latency the host was told, in samples. */
    int getReportedLatency() const noexcept { return getLatencySamples(); }

    float getUiScale() const noexcept { return uiScale.load(); }
    void setUiScale (float s) noexcept { uiScale.store (juce::jlimit (kMinUiScale, kMaxUiScale, s)); }

private:
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override;
    void run (juce::AudioBuffer<float>&, bool forceBypass) noexcept;

    juce::AudioProcessorValueTreeState apvts;
    vp::dsp::Engine engine;
    juce::AudioParameterBool* bypassParam = nullptr;
    std::atomic<float>* pDenoise = nullptr, *pDereverb = nullptr, *pDebreath = nullptr, *pDebleed = nullptr,
                      *pSidechain = nullptr, *pZeroLatency = nullptr, *pStaging = nullptr, *pTarget = nullptr, *pBypass = nullptr;
    std::atomic<bool> sidechainConnected { false }, prepared { false };
    std::atomic<float> uiScale { 1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalPrepAudioProcessor)
};
