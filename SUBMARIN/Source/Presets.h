#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <map>
#include <vector>

/** Presets, A/B and undo for SUBMARIN (message thread only).

    A "sound" is the value of every parameter in sbm::soundParameterIds(): Oversampling and Bypass are
    session settings and are never changed by a preset, A/B or undo.

    Undo history is made of what the user does in the editor (each gesture is one step: a knob drag, a
    node drag, a click, a preset, A/B). Host automation never enters it. */
namespace sbm
{
struct Sound
{
    std::map<juce::String, float> values;     // parameter id -> plain value

    bool operator== (const Sound& o) const noexcept;
    bool operator!= (const Sound& o) const noexcept { return ! (*this == o); }
};

struct FactoryPreset
{
    juce::String name;
    Sound sound;
};

/** The built-in presets; the first is "Default Preset" (every parameter at its default). */
const std::vector<FactoryPreset>& factoryPresets();

class SoundManager
{
public:
    explicit SoundManager (juce::AudioProcessorValueTreeState&);

    Sound capture() const;
    /** Sets every sound parameter (each change is a host gesture, so automation write and the host's
        own undo see it); ids missing from `s` take their default. */
    void apply (const Sound& s);

    //==============================================================================
    struct Entry
    {
        juce::String name;
        bool factory = true;
        juce::File file;
    };

    /** Factory presets, then the user's (sorted by name). */
    std::vector<Entry> presets() const;
    juce::String presetName() const { return loadedName; }
    /** The current sound differs from the preset that was loaded. */
    bool isModified() const;
    bool load (const Entry&);
    /** Previous / next preset (wraps around). */
    void step (int delta);
    /** Saves the current sound as a user preset; false (and nothing written) if the name is unusable. */
    bool saveUserPreset (const juce::String& name);
    static juce::File userFolder();
    static juce::String presetExtension() { return ".sbmpreset"; }

    //==============================================================================
    /** 0 = A, 1 = B. */
    int activeSlot() const noexcept { return active; }
    /** Stores the current sound in the active slot and switches to the other one. */
    void toggleAB();
    /** Copies the current sound into the other slot. */
    void copyToOther();

    //==============================================================================
    /** Call before a change made in the editor. `source` (e.g. the control's id) groups repeated
        calls within 0.6 s into one step (mouse wheel). */
    void checkpoint (const juce::String& source = {});
    bool canUndo() const noexcept { return ! undoStack.empty(); }
    bool canRedo() const noexcept { return ! redoStack.empty(); }
    void undo();
    void redo();

    //==============================================================================
    juce::ValueTree toTree() const;
    void fromTree (const juce::ValueTree&);
    /** Back to "Default Preset", A/B and history cleared (keeps Oversampling and Bypass). */
    void resetToDefault();

    /** Counts changes to what the header shows (name, A/B, undo): the editor's timer compares it. */
    int getChangeCount() const noexcept { return changeCount.load(); }

    static Sound defaultSound();
    static bool readPresetFile (const juce::File&, Sound&, juce::String& name);

private:
    struct Snapshot
    {
        Sound sound, loaded;
        juce::String name;
    };

    Snapshot snapshot() const;
    void restore (const Snapshot&);
    void changed();

    juce::AudioProcessorValueTreeState& state;
    juce::String loadedName = "Default Preset";
    Sound loadedSound;
    std::array<Sound, 2> slots {};
    std::array<bool, 2> slotUsed { false, false };
    int active = 0;

    std::vector<Snapshot> undoStack, redoStack;
    juce::String lastSource;
    juce::uint32 lastSourceTime = 0;
    std::atomic<int> changeCount { 0 };
    static constexpr size_t kMaxHistory = 100;
};
}
