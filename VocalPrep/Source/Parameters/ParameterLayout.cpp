#include "Parameters/ParameterLayout.h"
#include "Parameters/ParameterIDs.h"

namespace vp
{
namespace
{
    std::unique_ptr<juce::AudioParameterFloat> amount (const juce::ParameterID& id, const juce::String& name)
    {
        return std::make_unique<juce::AudioParameterFloat> (
            id, name, juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes()
                .withLabel ("%")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)) + " %"; })
                .withValueFromStringFunction ([] (const juce::String& t) { return t.retainCharacters ("0123456789.,-").replaceCharacter (',', '.').getFloatValue(); }));
    }

    std::unique_ptr<juce::AudioParameterBool> toggle (const juce::ParameterID& id, const juce::String& name, bool def = false)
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
    layout.add (amount (ids::denoise, "De-noise"));
    layout.add (amount (ids::dereverb, "De-reverb"));
    layout.add (amount (ids::debreath, "De-breath"));
    layout.add (amount (ids::debleed, "De-bleed"));
    layout.add (toggle (ids::sidechain, "Sidechain (SC)"));
    layout.add (toggle (ids::zeroLatency, "Zero Latency"));
    layout.add (toggle (ids::staging, "Vocal Staging"));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ids::stagingTarget, "Staging Target", juce::NormalisableRange<float> (-30.0f, -10.0f, 0.5f), -18.0f,
        juce::AudioParameterFloatAttributes()
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " dB"; })
            .withValueFromStringFunction ([] (const juce::String& t) { return t.retainCharacters ("0123456789.,-").replaceCharacter (',', '.').getFloatValue(); })));
    layout.add (toggle (ids::bypass, "Bypass"));
    return layout;
}
}
