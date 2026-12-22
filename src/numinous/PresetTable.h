// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>

namespace numinous
{
float presetDecay (juce::uint32 seed);
float presetLevelDb (juce::uint32 seed);

inline constexpr int kNumEarlyPatterns = 32;
juce::uint32 earlyPatternSeed (int pattern);

inline constexpr juce::uint32 kDefaultPresetSeed = 0x062ccee9;
}
