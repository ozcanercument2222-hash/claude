#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** Parameter IDs: part of every saved session and automation lane. Never rename or reuse one; a new
    parameter gets a new ID (and a higher version hint). */
namespace vp::ids
{
inline constexpr int kVersion = 1;

inline const juce::ParameterID denoise       { "denoise", kVersion };        // 0 .. 100 %
inline const juce::ParameterID dereverb      { "dereverb", kVersion };       // 0 .. 100 %
inline const juce::ParameterID debreath      { "debreath", kVersion };       // 0 .. 100 %
inline const juce::ParameterID debleed       { "debleed", kVersion };        // 0 .. 100 %
inline const juce::ParameterID sidechain     { "sidechain", kVersion };      // SC: the beat on the sidechain drives De-bleed
inline const juce::ParameterID zeroLatency   { "zerolatency", kVersion };    // ZERO LATENCY
inline const juce::ParameterID staging       { "staging", kVersion };        // VOCAL STAGING
inline const juce::ParameterID stagingTarget { "stagingtarget", kVersion };  // -30 .. -10 dB RMS
inline const juce::ParameterID bypass        { "bypass", kVersion };         // the host's bypass
}
