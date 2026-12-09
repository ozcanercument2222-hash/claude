#pragma once

#include "DSP/Engine.h"
#include "Presets.h"
#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <vector>

/** The EQ / analyzer display (the mockup's large screen).

    - The curve is the digital response of the five bands as the engine applies it (same filter
      design, at the session's sample rate), on a true log-frequency / dB grid.
    - Nodes: drag = frequency and gain, Shift = fine, wheel = Q (width), double-click = reset the
      band, right-click = menu (values, Q, reset).
    - The analyzer is the plug-in's output (mono sum), Hann-windowed FFT, 4.5 dB/octave slope around
      1 kHz (pink noise reads flat), instant rise, 36 dB/s fall. Its height is relative: the dB labels
      belong to the EQ curve. */
namespace sbm::ui
{
class EqDisplay final : public juce::Component
{
public:
    EqDisplay (juce::AudioProcessorValueTreeState&, SoundManager&, dsp::AnalyzerFifo&);
    ~EqDisplay() override;

    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Called by the editor's timer (30 Hz). */
    void refresh (double sampleRate, bool analyzerOn);
    /** Sets every band to its default (one undo step). */
    void resetEq();

    // geometry, in local coordinates (the panel is 934.8 x 249.8 on the design canvas)
    static constexpr float kPlotLeft = 22.0f, kPlotRight = 893.5f, kZeroY = 133.0f, kPxPerDb = 6.2f;
    static constexpr float kPlotTop = 8.0f, kPlotBottom = 228.0f, kFreqLabelY = 236.5f;
    static float xForFreq (float hz);
    static float freqForX (float x);
    static float yForDb (float db) { return kZeroY - db * kPxPerDb; }

private:
    class Grid;

    struct BandParams
    {
        juce::RangedAudioParameter* freq = nullptr;
        juce::RangedAudioParameter* gain = nullptr;
        juce::RangedAudioParameter* q = nullptr;
    };

    float bandFreq (int b) const;
    float bandGain (int b) const;
    float bandQ (int b) const;
    juce::Point<float> nodePos (int b) const;
    int nodeAt (juce::Point<float>) const;
    void rebuildCurve();
    void updateAnalyzer (double sampleRate);
    void showBandMenu (int band);
    void resetBand (int band);
    juce::String bandText (int band) const;

    juce::AudioProcessorValueTreeState& state;
    SoundManager& sounds;
    dsp::AnalyzerFifo& fifo;
    std::unique_ptr<Grid> grid;
    std::array<BandParams, dsp::kNumBands> bands {};
    juce::RangedAudioParameter* place = nullptr;

    // curve cache
    std::array<float, dsp::kNumBands * 3 + 1> lastValues {};
    double curveRate = 0.0;
    juce::Path curve, curveFill;
    bool curveDirty = true;

    // interaction
    int hoverNode = -1, dragNode = -1;
    juce::Point<float> dragStart;
    float dragFreq0 = 0.0f, dragGain0 = 0.0f;

    // analyzer
    int fftOrder = 0, fftSize = 0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> history, fftData, window;
    int historyWrite = 0;
    std::vector<float> levels;               // dB per column (2 px)
    bool analyzerVisible = false;
    juce::Path spectrum;
    bool hasSpectrum = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EqDisplay)
};
}
