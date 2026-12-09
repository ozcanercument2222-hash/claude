#include "Presets.h"
#include "Parameters.h"

#include <cmath>

namespace sbm
{
bool Sound::operator== (const Sound& o) const noexcept
{
    if (values.size() != o.values.size())
        return false;
    for (const auto& [id, v] : values)
    {
        const auto it = o.values.find (id);
        if (it == o.values.end() || std::abs (it->second - v) > 1.0e-4f * std::max (1.0f, std::abs (v)))
            return false;
    }
    return true;
}

//==============================================================================
namespace
{
    // plain values of the parameter defaults (kept here so that presets do not need a processor)
    Sound defaults()
    {
        Sound s;
        s.values[ids::drive.getParamID()] = 25.0f;
        s.values[ids::mix.getParamID()] = 100.0f;
        s.values[ids::output.getParamID()] = 0.0f;
        s.values[ids::type.getParamID()] = 0.0f;
        s.values[ids::mode.getParamID()] = 0.0f;
        s.values[ids::stereo.getParamID()] = 0.0f;
        s.values[ids::eqPlace.getParamID()] = 0.0f;
        s.values[ids::autoGain.getParamID()] = 1.0f;
        for (int b = 0; b < dsp::kNumBands; ++b)
        {
            s.values[ids::bandFreq (b).getParamID()] = kBandFreq[b];
            s.values[ids::bandGain (b).getParamID()] = 0.0f;
            s.values[ids::bandQ (b).getParamID()] = kBandQ[b];
        }
        return s;
    }

    struct Band { int band; float freq, gain, q; };

    FactoryPreset make (const char* name, float drive, float mix, float out, int type, int mode, int stereo, int place,
                        std::initializer_list<Band> bands)
    {
        FactoryPreset p { name, defaults() };
        auto& v = p.sound.values;
        v[ids::drive.getParamID()] = drive;
        v[ids::mix.getParamID()] = mix;
        v[ids::output.getParamID()] = out;
        v[ids::type.getParamID()] = (float) type;
        v[ids::mode.getParamID()] = (float) mode;
        v[ids::stereo.getParamID()] = (float) stereo;
        v[ids::eqPlace.getParamID()] = (float) place;
        for (const auto& b : bands)
        {
            v[ids::bandFreq (b.band).getParamID()] = b.freq;
            v[ids::bandGain (b.band).getParamID()] = b.gain;
            v[ids::bandQ (b.band).getParamID()] = b.q;
        }
        return p;
    }

    enum { classic, tape, tube, diode, transistor, fuzz, clip };
    enum { saturation, harmonic };
    enum { stereoLR, midSide };
    enum { pre, post, off };
}

const std::vector<FactoryPreset>& factoryPresets()
{
    static const std::vector<FactoryPreset> list {
        { "Default Preset", defaults() },
        make ("Blue Glow",      6.0f, 100.0f,  0.0f, classic,    saturation, midSide,  pre,
              { { 0, 35.0f, -3.0f, 0.71f }, { 1, 150.0f, 2.7f, 0.8f }, { 2, 1300.0f, 9.4f, 0.6f }, { 3, 5000.0f, 2.7f, 0.9f }, { 4, 15000.0f, -1.0f, 0.71f } }),
        make ("Warm Vocal",    32.0f,  75.0f,  0.0f, tube,       saturation, stereoLR, pre,
              { { 0, 80.0f, -2.0f, 0.71f }, { 1, 300.0f, -1.5f, 1.0f }, { 3, 3500.0f, 2.0f, 0.8f }, { 4, 12000.0f, 2.0f, 0.71f } }),
        make ("Tape Glue",     38.0f, 100.0f,  0.0f, tape,       saturation, stereoLR, post,
              { { 0, 60.0f, 1.0f, 0.71f }, { 4, 14000.0f, -1.0f, 0.71f } }),
        make ("Tube Bass",     48.0f,  65.0f,  0.0f, tube,       saturation, stereoLR, pre,
              { { 0, 80.0f, 3.0f, 0.71f }, { 1, 400.0f, -2.5f, 1.2f }, { 4, 8000.0f, -4.0f, 0.71f } }),
        make ("Drum Crunch",   62.0f,  50.0f,  0.0f, transistor, saturation, stereoLR, pre,
              { { 1, 180.0f, 3.0f, 0.8f }, { 3, 4000.0f, 2.0f, 0.9f } }),
        make ("Fuzz Lead",     72.0f, 100.0f, -2.0f, fuzz,       saturation, stereoLR, pre,
              { { 0, 120.0f, -6.0f, 0.71f }, { 2, 1200.0f, 3.0f, 0.7f } }),
        make ("Gentle Master", 14.0f, 100.0f,  0.0f, tape,       saturation, midSide,  pre, {}),
        make ("Lo-Fi Clip",    78.0f,  85.0f,  0.0f, clip,       saturation, stereoLR, pre,
              { { 0, 200.0f, -8.0f, 0.71f }, { 4, 5000.0f, -10.0f, 0.71f } }),
        make ("Harmonic Air",  40.0f,  35.0f,  0.0f, classic,    harmonic,   stereoLR, pre,
              { { 0, 2000.0f, -12.0f, 0.71f }, { 4, 9000.0f, 3.0f, 0.71f } }),
        make ("Diode Grit",    55.0f,  70.0f,  0.0f, diode,      saturation, stereoLR, pre,
              { { 2, 900.0f, 2.0f, 0.9f } }),
        make ("Punchy Harmonics", 45.0f, 60.0f, 0.0f, transistor, harmonic,  stereoLR, pre, {}),
    };
    return list;
}

//==============================================================================
SoundManager::SoundManager (juce::AudioProcessorValueTreeState& s) : state (s)
{
    loadedSound = defaultSound();
}

Sound SoundManager::defaultSound()
{
    return defaults();
}

Sound SoundManager::capture() const
{
    Sound s;
    for (const auto& id : soundParameterIds())
        if (auto* p = state.getParameter (id))
            s.values[id] = p->convertFrom0to1 (p->getValue());
    return s;
}

void SoundManager::apply (const Sound& s)
{
    const auto def = defaultSound();
    for (const auto& id : soundParameterIds())
        if (auto* p = state.getParameter (id))
        {
            auto it = s.values.find (id);
            float v = it != s.values.end() ? it->second : def.values.at (id);
            if (! std::isfinite (v))
                v = def.values.at (id);
            const float norm = p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue (v));
            if (std::abs (norm - p->getValue()) > 1.0e-6f)
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (norm);
                p->endChangeGesture();
            }
        }
}

bool SoundManager::isModified() const
{
    return capture() != loadedSound;
}

//==============================================================================
juce::File SoundManager::userFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Dript Audio").getChildFile ("SUBMARIN").getChildFile ("Presets");
}

std::vector<SoundManager::Entry> SoundManager::presets() const
{
    std::vector<Entry> list;
    for (const auto& f : factoryPresets())
        list.push_back ({ f.name, true, {} });
    auto files = userFolder().findChildFiles (juce::File::findFiles, false, "*" + presetExtension());
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
    for (const auto& f : files)
        list.push_back ({ f.getFileNameWithoutExtension(), false, f });
    return list;
}

bool SoundManager::readPresetFile (const juce::File& file, Sound& sound, juce::String& name)
{
    if (file.getSize() > 256 * 1024)
        return false;
    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName ("SUBMARINPreset"))
        return false;
    sound = defaultSound();
    for (auto* e : xml->getChildWithTagNameIterator ("Param"))
    {
        const auto id = e->getStringAttribute ("id");
        const double v = e->getDoubleAttribute ("value", std::nan (""));
        if (sound.values.count (id) > 0 && std::isfinite (v))
            sound.values[id] = (float) v;
    }
    name = xml->getStringAttribute ("name", file.getFileNameWithoutExtension());
    return true;
}

bool SoundManager::load (const Entry& e)
{
    Sound s;
    juce::String name = e.name;
    if (e.factory)
    {
        bool found = false;
        for (const auto& f : factoryPresets())
            if (f.name == e.name)
            {
                s = f.sound;
                found = true;
                break;
            }
        if (! found)
            return false;
    }
    else if (! readPresetFile (e.file, s, name))
        return false;

    checkpoint();
    apply (s);
    loadedSound = capture();          // as the parameters hold it (snapped and clamped)
    loadedName = e.factory ? e.name : e.file.getFileNameWithoutExtension();
    changed();
    return true;
}

void SoundManager::step (int delta)
{
    const auto list = presets();
    if (list.empty())
        return;
    int index = -1;
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].name == loadedName)
        {
            index = i;
            break;
        }
    const int n = (int) list.size();
    const int next = index < 0 ? (delta > 0 ? 0 : n - 1) : ((index + delta) % n + n) % n;
    load (list[(size_t) next]);
}

bool SoundManager::saveUserPreset (const juce::String& rawName)
{
    const auto name = juce::File::createLegalFileName (rawName.trim()).trim();
    if (name.isEmpty() || name.startsWithChar ('.'))
        return false;
    const auto folder = userFolder();
    if (! folder.createDirectory())
        return false;
    juce::XmlElement xml ("SUBMARINPreset");
    xml.setAttribute ("name", name);
    xml.setAttribute ("version", 1);
    xml.setAttribute ("plugin", "SUBMARIN " SBM_VERSION_STRING);
    for (const auto& [id, v] : capture().values)
    {
        auto* e = xml.createNewChildElement ("Param");
        e->setAttribute ("id", id);
        e->setAttribute ("value", (double) v);
    }
    const auto file = folder.getChildFile (name + presetExtension());
    if (! xml.writeTo (file))
        return false;
    loadedName = name;
    loadedSound = capture();
    changed();
    return true;
}

//==============================================================================
void SoundManager::toggleAB()
{
    checkpoint();
    slots[(size_t) active] = capture();
    slotUsed[(size_t) active] = true;
    active = 1 - active;
    if (slotUsed[(size_t) active])
        apply (slots[(size_t) active]);
    else
    {
        slots[(size_t) active] = slots[(size_t) (1 - active)];
        slotUsed[(size_t) active] = true;
    }
    changed();
}

void SoundManager::copyToOther()
{
    const int other = 1 - active;
    slots[(size_t) other] = capture();
    slotUsed[(size_t) other] = true;
    changed();
}

//==============================================================================
SoundManager::Snapshot SoundManager::snapshot() const
{
    return { capture(), loadedSound, loadedName };
}

void SoundManager::restore (const Snapshot& s)
{
    apply (s.sound);
    loadedSound = s.loaded;
    loadedName = s.name;
}

void SoundManager::checkpoint (const juce::String& source)
{
    const auto now = juce::Time::getMillisecondCounter();
    if (source.isNotEmpty() && source == lastSource && now - lastSourceTime < 600)
    {
        lastSourceTime = now;
        return;
    }
    lastSource = source;
    lastSourceTime = now;

    auto s = snapshot();
    if (! undoStack.empty() && undoStack.back().sound == s.sound && undoStack.back().name == s.name)
        return;
    undoStack.push_back (std::move (s));
    if (undoStack.size() > kMaxHistory)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
    changed();
}

void SoundManager::undo()
{
    const auto now = snapshot();
    // steps that changed nothing (a click on what was already selected) are skipped
    while (! undoStack.empty() && undoStack.back().sound == now.sound && undoStack.back().name == now.name)
        undoStack.pop_back();
    if (undoStack.empty())
    {
        changed();
        return;
    }
    redoStack.push_back (now);
    const auto target = undoStack.back();
    undoStack.pop_back();
    restore (target);
    lastSource.clear();
    changed();
}

void SoundManager::redo()
{
    if (redoStack.empty())
        return;
    undoStack.push_back (snapshot());
    const auto target = redoStack.back();
    redoStack.pop_back();
    restore (target);
    lastSource.clear();
    changed();
}

void SoundManager::changed()
{
    ++changeCount;
}

//==============================================================================
namespace
{
    juce::ValueTree soundToTree (const juce::Identifier& type, const Sound& s)
    {
        juce::ValueTree t (type);
        for (const auto& [id, v] : s.values)
            t.setProperty (id, (double) v, nullptr);
        return t;
    }

    Sound treeToSound (const juce::ValueTree& t)
    {
        auto s = SoundManager::defaultSound();
        for (auto& [id, v] : s.values)
            if (t.hasProperty (id))
            {
                const double x = (double) t.getProperty (id);
                if (std::isfinite (x))
                    v = (float) x;
            }
        return s;
    }
}

juce::ValueTree SoundManager::toTree() const
{
    juce::ValueTree t ("Sounds");
    t.setProperty ("preset", loadedName, nullptr);
    t.setProperty ("abActive", active, nullptr);
    t.appendChild (soundToTree ("Loaded", loadedSound), nullptr);
    for (int i = 0; i < 2; ++i)
        if (slotUsed[(size_t) i])
            t.appendChild (soundToTree (i == 0 ? "SlotA" : "SlotB", slots[(size_t) i]), nullptr);
    return t;
}

void SoundManager::fromTree (const juce::ValueTree& t)
{
    undoStack.clear();
    redoStack.clear();
    slotUsed = { false, false };
    active = 0;
    loadedName = "Default Preset";
    loadedSound = defaultSound();
    if (t.isValid() && t.hasType ("Sounds"))
    {
        const auto name = t.getProperty ("preset").toString().substring (0, 128);
        if (name.isNotEmpty())
            loadedName = name;
        active = juce::jlimit (0, 1, (int) t.getProperty ("abActive", 0));
        if (const auto l = t.getChildWithName ("Loaded"); l.isValid())
            loadedSound = treeToSound (l);
        for (int i = 0; i < 2; ++i)
            if (const auto c = t.getChildWithName (i == 0 ? "SlotA" : "SlotB"); c.isValid())
            {
                slots[(size_t) i] = treeToSound (c);
                slotUsed[(size_t) i] = true;
            }
    }
    changed();
}

void SoundManager::resetToDefault()
{
    checkpoint();
    apply (defaultSound());
    loadedSound = capture();
    loadedName = "Default Preset";
    changed();
}
}
