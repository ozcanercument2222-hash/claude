#include "Parameters.h"

#include <cmath>

namespace sbm
{
namespace ids
{
    juce::ParameterID bandFreq (int b) { return { "eq" + juce::String (b + 1) + "Freq", 1 }; }
    juce::ParameterID bandGain (int b) { return { "eq" + juce::String (b + 1) + "Gain", 1 }; }
    juce::ParameterID bandQ (int b)    { return { "eq" + juce::String (b + 1) + "Q", 1 }; }
}

juce::String formatPercent (float v)
{
    if (v >= 99.95f)
        return "100 %";
    return juce::String (std::max (0.0f, v), 1) + " %";
}

juce::String formatDb (float v, bool plusSign)
{
    if (std::abs (v) < 0.05f)
        return "0.0 dB";
    return (plusSign && v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB";
}

juce::String formatFreq (float hz)
{
    if (hz < 999.5f)
        return juce::String (juce::roundToInt (hz)) + " Hz";
    if (hz < 9995.0f)
        return juce::String (hz / 1000.0f, 2) + " kHz";
    return juce::String (hz / 1000.0f, 1) + " kHz";
}

juce::String formatQ (float q)
{
    return juce::String (q, 2);
}

float parseNumber (const juce::String& text)
{
    return text.retainCharacters ("0123456789.,-+").replaceCharacter (',', '.').getFloatValue();
}

float parseFreq (const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    const float v = parseNumber (t);
    return t.containsChar ('k') ? v * 1000.0f : v;
}

namespace
{
    juce::NormalisableRange<float> logRange (float lo, float hi)
    {
        return { lo, hi,
                 [] (float s, float e, float t) { return s * std::pow (e / s, t); },
                 [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
                 [] (float s, float e, float v) { return juce::jlimit (s, e, v); } };
    }

    std::unique_ptr<juce::AudioParameterChoice> choice (const juce::ParameterID& id, const juce::String& name,
                                                        const juce::StringArray& items, int def, bool automatable = true)
    {
        return std::make_unique<juce::AudioParameterChoice> (id, name, items, def,
                                                             juce::AudioParameterChoiceAttributes().withAutomatable (automatable));
    }

    std::unique_ptr<juce::AudioParameterBool> toggle (const juce::ParameterID& id, const juce::String& name, bool def)
    {
        return std::make_unique<juce::AudioParameterBool> (
            id, name, def, juce::AudioParameterBoolAttributes()
                               .withStringFromValueFunction ([] (bool v, int) { return v ? juce::String ("On") : juce::String ("Off"); })
                               .withValueFromStringFunction ([] (const juce::String& t)
                               {
                                   const auto s = t.trim().toLowerCase();
                                   return s == "on" || s == "1" || s == "true" || s == "yes";
                               }));
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const auto percent = [] (const juce::ParameterID& id, const juce::String& name, float def)
    {
        return std::make_unique<juce::AudioParameterFloat> (
            id, name, juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), def,
            juce::AudioParameterFloatAttributes()
                .withLabel ("%")
                .withStringFromValueFunction ([] (float v, int) { return formatPercent (v); })
                .withValueFromStringFunction ([] (const juce::String& t) { return parseNumber (t); }));
    };

    layout.add (percent (ids::drive, "Drive", 25.0f));
    layout.add (percent (ids::mix, "Mix", 100.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ids::output, "Output", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes()
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float v, int) { return formatDb (v); })
            .withValueFromStringFunction ([] (const juce::String& t) { return parseNumber (t); })));
    layout.add (choice (ids::type, "Saturation Type", choices::type, 0));
    layout.add (choice (ids::mode, "Mode", choices::mode, 0));
    layout.add (choice (ids::stereo, "Stereo Mode", choices::stereo, 0));
    layout.add (choice (ids::eqPlace, "EQ Placement", choices::eqPlace, 0));

    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        const juce::String n = "EQ " + juce::String (b + 1) + " ";
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            ids::bandFreq (b), n + "Freq", logRange (kMinFreq, kMaxFreq), kBandFreq[b],
            juce::AudioParameterFloatAttributes()
                .withLabel ("Hz")
                .withStringFromValueFunction ([] (float v, int) { return formatFreq (v); })
                .withValueFromStringFunction ([] (const juce::String& t) { return parseFreq (t); })));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            ids::bandGain (b), n + "Gain", juce::NormalisableRange<float> (-kBandGainRange, kBandGainRange, 0.01f), 0.0f,
            juce::AudioParameterFloatAttributes()
                .withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return formatDb (v); })
                .withValueFromStringFunction ([] (const juce::String& t) { return parseNumber (t); })));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            ids::bandQ (b), n + "Q", logRange (kMinQ, kMaxQ), kBandQ[b],
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([] (float v, int) { return formatQ (v); })
                .withValueFromStringFunction ([] (const juce::String& t) { return parseNumber (t); })));
    }

    // a quality setting, not part of the sound: not automatable (it changes the latency)
    layout.add (choice (ids::oversampling, "Oversampling", choices::oversampling, kDefaultOversampling, false));
    layout.add (toggle (ids::autoGain, "Auto Gain", true));
    layout.add (toggle (ids::bypass, "Bypass", false));
    return layout;
}

const juce::StringArray& soundParameterIds()
{
    static const juce::StringArray list = []
    {
        juce::StringArray l { ids::drive.getParamID(), ids::mix.getParamID(), ids::output.getParamID(), ids::type.getParamID(),
                              ids::mode.getParamID(), ids::stereo.getParamID(), ids::eqPlace.getParamID(), ids::autoGain.getParamID() };
        for (int b = 0; b < dsp::kNumBands; ++b)
            l.addArray ({ ids::bandFreq (b).getParamID(), ids::bandGain (b).getParamID(), ids::bandQ (b).getParamID() });
        return l;
    }();
    return list;
}
}
