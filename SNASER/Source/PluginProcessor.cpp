#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr int kStateVersion = 1;
    constexpr const char* kStateVersionKey = "stateVersion";
    constexpr const char* kPluginVersionKey = "pluginVersion";
    constexpr const char* kUiScaleKey = "uiScale";

    template <typename T>
    T& param (juce::AudioProcessorValueTreeState& s, const char* id)
    {
        auto* p = dynamic_cast<T*> (s.getParameter (id));
        jassert (p != nullptr);
        return *p;
    }

    /** A loaded state gives every parameter exactly one usable value: a missing, NaN, infinite or
        non-numeric value takes the default, a repeated id keeps its first value, and the parameter
        itself clamps what is out of range. */
    void sanitizeParameters (juce::ValueTree& tree, const juce::Array<juce::AudioProcessorParameter*>& params)
    {
        static const juce::Identifier paramType ("PARAM"), idKey ("id"), valueKey ("value");
        juce::StringArray seen;
        for (int i = 0; i < tree.getNumChildren();)
        {
            const auto child = tree.getChild (i);
            if (child.hasType (paramType))
            {
                const auto id = child.getProperty (idKey).toString();
                if (seen.contains (id))
                {
                    tree.removeChild (i, nullptr);
                    continue;
                }
                seen.add (id);
                ++i;
            }
            else
                tree.removeChild (i, nullptr);            // only parameters belong here
        }
        for (auto* p : params)
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                auto child = tree.getChildWithProperty (idKey, rp->getParameterID());
                if (! child.isValid())
                {
                    child = juce::ValueTree (paramType);
                    child.setProperty (idKey, rp->getParameterID(), nullptr);
                    tree.appendChild (child, nullptr);
                }
                const auto text = child.getProperty (valueKey).toString().trim();
                const bool numeric = text.isNotEmpty() && text.containsOnly ("0123456789+-.eE")
                                  && text.containsAnyOf ("0123456789") && std::isfinite (text.getDoubleValue());
                if (! numeric)
                    child.setProperty (valueKey, rp->convertFrom0to1 (rp->getDefaultValue()), nullptr);
            }
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout SnaserAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const auto percentText = [] (float v, int) { return juce::String (juce::roundToInt (v)) + " %"; };
    const auto percentValue = [] (const juce::String& t) { return juce::jlimit (0.0f, 100.0f, t.retainCharacters ("0123456789.,-").replaceCharacter (',', '.').getFloatValue()); };
    const auto onOff = [] (bool v, int) { return juce::String (v ? "On" : "Off"); };
    const auto onOffValue = [] (const juce::String& t)
    {
        const auto s = t.trim().toLowerCase();
        return s == "on" || s == "1" || s == "true" || s == "yes";
    };

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { sns::kAmountId, 1 }, "Amount",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), sns::kDefaultAmount,
        juce::AudioParameterFloatAttributes().withLabel ("%")
                                             .withStringFromValueFunction (percentText)
                                             .withValueFromStringFunction (percentValue)));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { sns::kListenId, 1 }, "Listen", false,
        juce::AudioParameterBoolAttributes().withStringFromValueFunction (onOff).withValueFromStringFunction (onOffValue)));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { sns::kBypassId, 1 }, "Bypass", false,
        juce::AudioParameterBoolAttributes().withStringFromValueFunction (onOff).withValueFromStringFunction (onOffValue)));

    return layout;
}

SnaserAudioProcessor::SnaserAudioProcessor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SNASER", createParameterLayout()),
      amountParam (param<juce::RangedAudioParameter> (apvts, sns::kAmountId)),
      listenParam (param<juce::AudioParameterBool> (apvts, sns::kListenId)),
      bypassParam (param<juce::AudioParameterBool> (apvts, sns::kBypassId))
{
}

bool SnaserAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void SnaserAudioProcessor::prepareToPlay (double sampleRate, int)
{
    engine.setAmount (amountParam.getValue());              // normalised 0..1 == 0..100 %
    engine.setListen (listenParam.get());
    engine.setBypass (bypassParam.get());
    engine.prepare (sampleRate, juce::jmax (1, getTotalNumInputChannels()));
    meters.inPeak = meters.outPeak = meters.grDb = 0.0f;
}

void SnaserAudioProcessor::raise (std::atomic<float>& meter, float value) noexcept
{
    float current = meter.load (std::memory_order_relaxed);
    while (value > current && ! meter.compare_exchange_weak (current, value, std::memory_order_relaxed))
    {
    }
}

void SnaserAudioProcessor::run (juce::AudioBuffer<float>& buffer, bool hostBypassed)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels(), numOut = getTotalNumOutputChannels();
    for (int c = numIn; c < numOut; ++c)
        buffer.clear (c, 0, numSamples);

    engine.setAmount (amountParam.getValue());              // normalised 0..1 == 0..100 %
    engine.setListen (listenParam.get());
    engine.setBypass (bypassParam.get() || hostBypassed);

    const auto m = engine.process (buffer.getArrayOfWritePointers(), juce::jmin (numIn, buffer.getNumChannels()), numSamples);
    raise (meters.inPeak, m.inPeak);
    raise (meters.outPeak, m.outPeak);
    raise (meters.grDb, m.grDb);
}

void SnaserAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    run (buffer, false);
}

void SnaserAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    run (buffer, true);
}

juce::AudioProcessorEditor* SnaserAudioProcessor::createEditor()
{
    return new SnaserAudioProcessorEditor (*this);
}

void SnaserAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty (kStateVersionKey, kStateVersion, nullptr);
    state.setProperty (kPluginVersionKey, SNS_VERSION_STRING, nullptr);
    state.setProperty (kUiScaleKey, (double) uiScale.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void SnaserAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml (*xml);
    const double scale = (double) tree.getProperty (kUiScaleKey, 1.0);
    for (const char* key : { kStateVersionKey, kPluginVersionKey, kUiScaleKey })
        tree.removeProperty (key, nullptr);
    sanitizeParameters (tree, getParameters());
    apvts.replaceState (tree);
    if (std::isfinite (scale))
        setUiScale ((float) scale);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SnaserAudioProcessor();
}
