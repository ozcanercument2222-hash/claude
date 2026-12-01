#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace vp
{
/** All parameters with their ranges, defaults and the text the host shows for automation. */
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
}
