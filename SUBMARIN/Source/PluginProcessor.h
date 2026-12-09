#pragma once

#include "DSP/Engine.h"
#include "Presets.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

/** SUBMARIN audio processor: parameters, buses, latency, state; the DSP is sbm::dsp::Engine.

    Threads
      parameters  atomics in the APVTS, read once per block by the audio thread
      latency     follows Oversampling; the host is told from the message thread
      sounds      presets, A/B and undo (SoundManager): message thread
      analyzer    lock-free FIFO, audio thread -> editor */
class SubmarinAudioProcessor final : public juce::AudioProcessor,
                                     private juce::AudioProcessorValueTreeState::Listener,
                                     private juce::AsyncUpdater
{
public:
    static constexpr float kMinUiScale = 0.75f, kMaxUiScale = 2.0f;
    /** Written into every saved state; raise it (and convert older states on load) if the meaning of a
        saved value ever changes. */
    static constexpr int kStateVersion = 1;

    SubmarinAudioProcessor();
    ~SubmarinAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SUBMARIN"; }       // = PRODUCT_NAME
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
    sbm::SoundManager& getSounds() noexcept { return sounds; }
    sbm::dsp::AnalyzerFifo& getAnalyzer() noexcept { return engine.analyzer; }
    double getEngineSampleRate() const noexcept { return engine.sampleRate(); }
    int latencyFor (int oversamplingIndex) const noexcept { return engine.latencySamples (oversamplingIndex); }
    bool isStereo() const noexcept { return stereo.load(); }

    float getUiScale() const noexcept { return uiScale.load(); }
    void setUiScale (float s) noexcept { uiScale.store (juce::jlimit (kMinUiScale, kMaxUiScale, s)); }
    bool isAnalyzerOn() const noexcept { return analyzerOn.load(); }
    void setAnalyzerOn (bool on) noexcept { analyzerOn.store (on); }

private:
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override;
    void run (juce::AudioBuffer<float>&, bool forceBypass) noexcept;

    juce::AudioProcessorValueTreeState apvts;
    sbm::SoundManager sounds { apvts };
    sbm::dsp::Engine engine;
    juce::AudioParameterBool* bypassParam = nullptr;

    std::atomic<float>* pDrive = nullptr, *pMix = nullptr, *pOutput = nullptr, *pType = nullptr, *pMode = nullptr,
                      *pStereo = nullptr, *pPlace = nullptr, *pOversampling = nullptr, *pAutoGain = nullptr, *pBypass = nullptr;
    std::array<std::atomic<float>*, sbm::dsp::kNumBands> pFreq {}, pGain {}, pQ {};

    std::atomic<bool> stereo { true }, analyzerOn { true };
    std::atomic<float> uiScale { 1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SubmarinAudioProcessor)
};
