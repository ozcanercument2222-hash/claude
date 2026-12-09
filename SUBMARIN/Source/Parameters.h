#pragma once

#include "DSP/Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

/** SUBMARIN parameters. The ids are saved in sessions and automation: never rename or remove one after
    a release (add new ones instead). */
namespace sbm
{
namespace ids
{
    inline const juce::ParameterID drive        { "drive", 1 };
    inline const juce::ParameterID mix          { "mix", 1 };
    inline const juce::ParameterID output       { "output", 1 };
    inline const juce::ParameterID type         { "type", 1 };
    inline const juce::ParameterID mode         { "mode", 1 };
    inline const juce::ParameterID stereo       { "stereo", 1 };
    inline const juce::ParameterID eqPlace      { "eqPlace", 1 };
    inline const juce::ParameterID oversampling { "oversampling", 1 };
    inline const juce::ParameterID autoGain     { "autoGain", 1 };
    inline const juce::ParameterID bypass       { "bypass", 1 };

    /** EQ band b (0 .. 4): "eq1Freq", "eq1Gain", "eq1Q", ... */
    juce::ParameterID bandFreq (int b);
    juce::ParameterID bandGain (int b);
    juce::ParameterID bandQ (int b);
}

namespace choices
{
    inline const juce::StringArray type { "Classic", "Tape", "Tube", "Diode", "Transistor", "Fuzz", "Clip" };
    inline const juce::StringArray mode { "Saturation", "Harmonic" };
    inline const juce::StringArray stereo { "Stereo", "M/S" };
    inline const juce::StringArray eqPlace { "Pre", "Post", "Off" };
    inline const juce::StringArray oversampling { "Off", "2x", "4x", "8x" };
}

/** Band defaults: low shelf, three bells, high shelf. */
constexpr float kBandFreq[dsp::kNumBands] = { 50.0f, 200.0f, 1000.0f, 5000.0f, 12000.0f };
constexpr float kBandQ[dsp::kNumBands] = { 0.71f, 0.9f, 0.9f, 0.9f, 0.71f };
constexpr float kBandGainRange = 12.0f;
constexpr float kMinFreq = 20.0f, kMaxFreq = 20000.0f, kMinQ = 0.3f, kMaxQ = 6.0f;
constexpr int kDefaultOversampling = 2;          // 4x

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** Text helpers shared by the parameters and the editor. */
juce::String formatPercent (float v);
juce::String formatDb (float v, bool plusSign = true);
juce::String formatFreq (float hz);
juce::String formatQ (float q);
float parseNumber (const juce::String& text);
float parseFreq (const juce::String& text);

/** The ids that make up a sound (presets, A/B and undo carry these; Oversampling and Bypass are
    session settings and stay as they are). */
const juce::StringArray& soundParameterIds();
}
