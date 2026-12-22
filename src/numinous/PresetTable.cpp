// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "PresetTable.h"
#include <algorithm>
#include <iterator>

namespace numinous
{
namespace
{
struct Decay { juce::uint32 seed; float seconds; };
struct Level { juce::uint32 seed; float db; };

constexpr Decay kDecays[] = {
#include "PresetDecays.inc"
    { 0, 0.0f }
};

constexpr Level kLevels[] = {
#include "PresetLevels.inc"
    { 0, 0.0f }
};

constexpr juce::uint32 kPatternSeeds[kNumEarlyPatterns] = {
    0xb807c869, 0x69ac2a9f, 0x19cf99fd, 0x9699b6e5, 0xe8c46335, 0x064d52d1, 0x8f0dd7ef, 0x14e71e87,
    0x50e8d687, 0x3f5b3ae9, 0xad070419, 0x5f992df1, 0xe8eb39f1, 0xa42a0f87, 0x2b5ae67f, 0x6aa4916b,
    0x4bb9b1f3, 0xecf70cd7, 0x81c4d577, 0x6ad3527f, 0xb50b520b, 0x7a84096f, 0xcb4afe33, 0x83e97891,
    0x4a0b8775, 0xd63cb9df, 0xe7c14489, 0xfd529bdf, 0xbc3925b7, 0x711a384d, 0x0dba4af9, 0x57d8c3b5
};
}

float presetDecay (juce::uint32 seed)
{
    const auto* found = std::find_if (std::begin (kDecays), std::end (kDecays), [seed] (const Decay& d) { return d.seed == seed; });
    return found == std::end (kDecays) ? 0.0f : found->seconds;
}

float presetLevelDb (juce::uint32 seed)
{
    const auto* found = std::find_if (std::begin (kLevels), std::end (kLevels), [seed] (const Level& l) { return l.seed == seed; });
    return found == std::end (kLevels) ? 0.0f : found->db;
}

juce::uint32 earlyPatternSeed (int pattern)
{
    return juce::isPositiveAndBelow (pattern, kNumEarlyPatterns) ? kPatternSeeds[pattern] : 0;
}
}
