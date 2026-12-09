#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters.h"

namespace
{
    constexpr const char* kStateVersionKey = "stateVersion";
    constexpr const char* kPluginVersionKey = "pluginVersion";
    constexpr const char* kUiScaleKey = "uiScale";
    constexpr const char* kAnalyzerKey = "analyzer";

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

SubmarinAudioProcessor::SubmarinAudioProcessor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SUBMARIN", sbm::createParameterLayout())
{
    using namespace sbm;
    const auto raw = [this] (const juce::ParameterID& id) { return apvts.getRawParameterValue (id.getParamID()); };
    pDrive = raw (ids::drive);
    pMix = raw (ids::mix);
    pOutput = raw (ids::output);
    pType = raw (ids::type);
    pMode = raw (ids::mode);
    pStereo = raw (ids::stereo);
    pPlace = raw (ids::eqPlace);
    pOversampling = raw (ids::oversampling);
    pAutoGain = raw (ids::autoGain);
    pBypass = raw (ids::bypass);
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        pFreq[(size_t) b] = raw (ids::bandFreq (b));
        pGain[(size_t) b] = raw (ids::bandGain (b));
        pQ[(size_t) b] = raw (ids::bandQ (b));
    }
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter (ids::bypass.getParamID()));
    apvts.addParameterListener (ids::oversampling.getParamID(), this);
    setLatencySamples (engine.latencySamples (kDefaultOversampling));
}

SubmarinAudioProcessor::~SubmarinAudioProcessor()
{
    apvts.removeParameterListener (sbm::ids::oversampling.getParamID(), this);
    cancelPendingUpdate();
}

bool SubmarinAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void SubmarinAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const int channels = juce::jlimit (1, sbm::dsp::kMaxChannels, getMainBusNumInputChannels());
    stereo.store (channels > 1);
    engine.prepare (sampleRate, samplesPerBlock, channels);
    setLatencySamples (engine.latencySamples ((int) pOversampling->load()));
}

void SubmarinAudioProcessor::parameterChanged (const juce::String& id, float)
{
    if (id == sbm::ids::oversampling.getParamID())
        triggerAsyncUpdate();                                  // may arrive on the audio thread
}

void SubmarinAudioProcessor::handleAsyncUpdate()
{
    setLatencySamples (engine.latencySamples ((int) pOversampling->load()));
}

void SubmarinAudioProcessor::run (juce::AudioBuffer<float>& buffer, bool forceBypass) noexcept
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    auto main = getBusBuffer (buffer, true, 0);
    const int nc = juce::jmin (main.getNumChannels(), sbm::dsp::kMaxChannels);

    // a host can send anything (NaN included): the engine only ever sees legal values
    const auto value = [] (const std::atomic<float>* a, float lo, float hi, float def)
    {
        const float v = a->load();
        return std::isfinite (v) ? juce::jlimit (lo, hi, v) : def;
    };
    const auto index = [] (const std::atomic<float>* a, int count)
    {
        const float v = a->load();
        return std::isfinite (v) ? juce::jlimit (0, count - 1, juce::roundToInt (v)) : 0;
    };

    sbm::dsp::Settings s;
    s.drive = value (pDrive, 0.0f, 100.0f, 25.0f);
    s.mix = value (pMix, 0.0f, 100.0f, 100.0f);
    s.outputDb = value (pOutput, -24.0f, 24.0f, 0.0f);
    s.type = (sbm::dsp::Type) index (pType, sbm::dsp::kNumTypes);
    s.harmonic = index (pMode, 2) == 1;
    s.midSide = index (pStereo, 2) == 1;
    s.eqPlace = (sbm::dsp::EqPlace) index (pPlace, 3);
    s.oversampling = index (pOversampling, sbm::dsp::kNumOversampling);
    s.autoGain = pAutoGain->load() > 0.5f;
    s.bypass = forceBypass || pBypass->load() > 0.5f;
    for (int b = 0; b < sbm::dsp::kNumBands; ++b)
    {
        auto& band = s.bands[(size_t) b];
        band.freq = value (pFreq[(size_t) b], sbm::kMinFreq, sbm::kMaxFreq, sbm::kBandFreq[b]);
        band.gainDb = value (pGain[(size_t) b], -sbm::kBandGainRange, sbm::kBandGainRange, 0.0f);
        band.q = value (pQ[(size_t) b], sbm::kMinQ, sbm::kMaxQ, sbm::kBandQ[b]);
    }

    if (nc > 0 && n > 0)
        engine.process (main.getArrayOfWritePointers(), nc, n, s);

    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, n);
}

void SubmarinAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    run (buffer, false);
}

void SubmarinAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    run (buffer, true);
}

juce::AudioProcessorEditor* SubmarinAudioProcessor::createEditor()
{
    return new SubmarinAudioProcessorEditor (*this);
}

void SubmarinAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty (kStateVersionKey, kStateVersion, nullptr);
    state.setProperty (kPluginVersionKey, SBM_VERSION_STRING, nullptr);
    state.setProperty (kUiScaleKey, (double) uiScale.load(), nullptr);
    state.setProperty (kAnalyzerKey, analyzerOn.load(), nullptr);
    state.appendChild (sounds.toTree(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void SubmarinAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml (*xml);
    const auto soundsTree = tree.getChildWithName ("Sounds").createCopy();
    const double scale = (double) tree.getProperty (kUiScaleKey, 1.0);
    const bool analyzer = (bool) tree.getProperty (kAnalyzerKey, true);
    for (const char* key : { kStateVersionKey, kPluginVersionKey, kUiScaleKey, kAnalyzerKey })
        tree.removeProperty (key, nullptr);
    sanitizeParameters (tree, getParameters());
    apvts.replaceState (tree);
    sounds.fromTree (soundsTree);
    if (std::isfinite (scale))
        setUiScale ((float) scale);
    analyzerOn.store (analyzer);
    triggerAsyncUpdate();                                     // the latency of the loaded setting
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SubmarinAudioProcessor();
}
