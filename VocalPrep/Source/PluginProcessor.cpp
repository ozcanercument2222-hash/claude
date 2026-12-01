#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters/ParameterIDs.h"
#include "Parameters/ParameterLayout.h"

namespace
{
    constexpr const char* kStateVersionKey = "stateVersion";
    constexpr const char* kPluginVersionKey = "pluginVersion";
    constexpr const char* kStagingSum = "stagingSum";
    constexpr const char* kStagingBlocks = "stagingBlocks";
    constexpr const char* kUiScale = "uiScale";

    /** A loaded state gives every parameter exactly one usable value: a missing, NaN, infinite or
        non-numeric value takes the default, a repeated id keeps its first value, and the parameter
        itself clamps what is out of range. (The APVTS alone would pass NaN on to the audio thread and
        keep the previous value of a parameter the state does not mention.) */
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
            }
            ++i;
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

VocalPrepAudioProcessor::VocalPrepAudioProcessor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VocalPrep", vp::createParameterLayout())
{
    pDenoise = apvts.getRawParameterValue (vp::ids::denoise.getParamID());
    pDereverb = apvts.getRawParameterValue (vp::ids::dereverb.getParamID());
    pDebreath = apvts.getRawParameterValue (vp::ids::debreath.getParamID());
    pDebleed = apvts.getRawParameterValue (vp::ids::debleed.getParamID());
    pSidechain = apvts.getRawParameterValue (vp::ids::sidechain.getParamID());
    pZeroLatency = apvts.getRawParameterValue (vp::ids::zeroLatency.getParamID());
    pStaging = apvts.getRawParameterValue (vp::ids::staging.getParamID());
    pTarget = apvts.getRawParameterValue (vp::ids::stagingTarget.getParamID());
    pBypass = apvts.getRawParameterValue (vp::ids::bypass.getParamID());
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter (vp::ids::bypass.getParamID()));
    apvts.addParameterListener (vp::ids::zeroLatency.getParamID(), this);

    engine.prepare (44100.0, 512, 2);
    setLatencySamples (engine.latencySamples (false));
}

VocalPrepAudioProcessor::~VocalPrepAudioProcessor()
{
    apvts.removeParameterListener (vp::ids::zeroLatency.getParamID(), this);
    cancelPendingUpdate();
}

bool VocalPrepAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out || (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo()))
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void VocalPrepAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const int channels = juce::jlimit (1, vp::dsp::kMaxChannels, getMainBusNumInputChannels());
    const auto staged = engine.stagingState();                 // keep what staging learned
    engine.prepare (sampleRate, samplesPerBlock, channels);
    engine.setStagingState (staged);
    setLatencySamples (engine.latencySamples (pZeroLatency->load() > 0.5f));
    prepared.store (true);
}

void VocalPrepAudioProcessor::parameterChanged (const juce::String& id, float)
{
    if (id == vp::ids::zeroLatency.getParamID())
        triggerAsyncUpdate();                                  // may arrive on the audio thread
}

void VocalPrepAudioProcessor::handleAsyncUpdate()
{
    setLatencySamples (engine.latencySamples (pZeroLatency->load() > 0.5f));
}

void VocalPrepAudioProcessor::run (juce::AudioBuffer<float>& buffer, bool forceBypass) noexcept
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    auto main = getBusBuffer (buffer, true, 0);
    const int nc = juce::jmin (main.getNumChannels(), vp::dsp::kMaxChannels);

    const float* sc[vp::dsp::kMaxChannels] = { nullptr, nullptr };
    int nsc = 0;
    if (getBusCount (true) > 1)
        if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled())
        {
            auto scBuf = getBusBuffer (buffer, true, 1);
            nsc = juce::jmin (scBuf.getNumChannels(), vp::dsp::kMaxChannels);
            for (int c = 0; c < nsc; ++c)
                sc[c] = scBuf.getReadPointer (c);
        }
    sidechainConnected.store (nsc > 0);

    // a host can send anything (NaN included): the engine only ever sees legal values
    const auto amount = [] (const std::atomic<float>* a)
    {
        const float v = a->load();
        return std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v * 0.01f) : 0.0f;
    };
    const float target = pTarget->load();

    vp::dsp::Settings s;
    s.denoise = amount (pDenoise);
    s.dereverb = amount (pDereverb);
    s.debreath = amount (pDebreath);
    s.debleed = amount (pDebleed);
    s.sidechain = pSidechain->load() > 0.5f;
    s.zeroLatency = pZeroLatency->load() > 0.5f;
    s.staging = pStaging->load() > 0.5f;
    s.targetDb = std::isfinite (target) ? juce::jlimit (-30.0f, -10.0f, target) : -18.0f;
    s.bypass = forceBypass || pBypass->load() > 0.5f;

    if (nc > 0 && n > 0)
        engine.process (main.getArrayOfWritePointers(), nc, nsc > 0 ? sc : nullptr, nsc, n, s);

    // outputs without an input (none in the supported layouts, but never leave garbage)
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, n);
}

void VocalPrepAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    run (buffer, false);
}

void VocalPrepAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    run (buffer, true);
}

juce::AudioProcessorEditor* VocalPrepAudioProcessor::createEditor()
{
    return new VocalPrepAudioProcessorEditor (*this);
}

void VocalPrepAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    const auto st = engine.stagingState();
    state.setProperty (kStateVersionKey, kStateVersion, nullptr);
    state.setProperty (kPluginVersionKey, VP_VERSION_STRING, nullptr);
    state.setProperty (kStagingSum, st.sumPower, nullptr);
    state.setProperty (kStagingBlocks, st.blocks, nullptr);
    state.setProperty (kUiScale, (double) uiScale.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void VocalPrepAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml (*xml);
    // Learned staging. Only what staging itself can have learned is accepted: whole 100 ms blocks
    // whose mean power lies between the -50 dBFS gate and the engine's input limit (64^2); anything
    // else (damaged, edited) is forgotten and staging learns again, rather than applying up to 24 dB.
    vp::dsp::StagingState st;
    const double sum = (double) tree.getProperty (kStagingSum, 0.0);
    const double blocks = (double) tree.getProperty (kStagingBlocks, 0.0);
    if (std::isfinite (sum) && std::isfinite (blocks) && blocks >= 1.0 && blocks < 1.0e8 && juce::exactlyEqual (blocks, std::floor (blocks))
        && sum / blocks >= 1.0e-5 && sum / blocks <= 4096.0)
    {
        st.sumPower = sum;
        st.blocks = (int) blocks;
    }
    const double scale = (double) tree.getProperty (kUiScale, 1.0);
    for (const char* key : { kStateVersionKey, kPluginVersionKey, kStagingSum, kStagingBlocks, kUiScale })
        tree.removeProperty (key, nullptr);
    sanitizeParameters (tree, getParameters());
    apvts.replaceState (tree);
    engine.setStagingState (st);
    if (std::isfinite (scale))
        setUiScale ((float) scale);
    triggerAsyncUpdate();                                     // the latency of the loaded mode
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VocalPrepAudioProcessor();
}
