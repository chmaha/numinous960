// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"

namespace numinous
{
inline constexpr const char* kPluginName = "Numinous960";

namespace SkyID
{
    inline constexpr const char* duckOn       = "duckOn";
    inline constexpr const char* duckRatio    = "duckRatio";
    inline constexpr const char* duckTrim     = "duckTrim";
    inline constexpr const char* duckAttack   = "duckAttack";
    inline constexpr const char* duckMode     = "duckMode";
    inline constexpr const char* motionSpin   = "motionSpin";
    inline constexpr const char* motionWander = "motionWander";
    inline constexpr const char* motionDepth  = "motionDepth";
    inline constexpr const char* vlfLevel     = "vlfLevel";
    inline constexpr const char* eqOn         = "meqOn";
    inline constexpr const char* eqLoCutOn    = "meqLoCutOn";
    inline constexpr const char* eqLoCutFreq  = "meqLoCutFreq";
    inline constexpr const char* eqLowOn      = "meqLowOn";
    inline constexpr const char* eqLowShelf   = "meqLowShelf";
    inline constexpr const char* eqLowFreq    = "meqLowFreq";
    inline constexpr const char* eqLowGain    = "meqLowGain";
    inline constexpr const char* eqLowQ       = "meqLowQ";
    inline constexpr const char* eqMidOn      = "meqMidOn";
    inline constexpr const char* eqMidFreq    = "meqMidFreq";
    inline constexpr const char* eqMidGain    = "meqMidGain";
    inline constexpr const char* eqMidQ       = "meqMidQ";
    inline constexpr const char* eqHighOn     = "meqHighOn";
    inline constexpr const char* eqHighShelf  = "meqHighShelf";
    inline constexpr const char* eqHighFreq   = "meqHighFreq";
    inline constexpr const char* eqHighGain   = "meqHighGain";
    inline constexpr const char* eqHighQ      = "meqHighQ";
    inline constexpr const char* eqHiCutOn    = "meqHiCutOn";
    inline constexpr const char* eqHiCutFreq  = "meqHiCutFreq";
}

namespace SurID
{
    inline constexpr const char* mode       = "surMode";
    inline constexpr const char* xfeed      = "surXfeed";
    inline constexpr const char* xdelay     = "surXDelay";
    inline constexpr const char* toCentre   = "surToCentre";
    inline constexpr const char* hardCentre = "surHardCentre";
    inline constexpr const char* flip       = "surFlip";
    inline constexpr const char* trim[6]  = { "surTrimFront", "surTrimCentre", "surTrimWide", "surTrimSide", "surTrimRear", "surTrimHeight" };
    inline constexpr const char* delay[6] = { "surDelayFront", "surDelayCentre", "surDelayWide", "surDelaySide", "surDelayRear", "surDelayHeight" };
    inline constexpr const char* width[6] = { "surWidthFront", "surWidthCentre", "surWidthWide", "surWidthSide", "surWidthRear", "surWidthHeight" };
}

inline bool isSurroundParameter (const juce::String& id) { return id.startsWith ("sur"); }

namespace ProgID
{
    inline constexpr const char* bank   = "progBank";
    inline constexpr const char* number = "progNumber";
}
inline bool isProgramParameter (const juce::String& id) { return id.startsWith ("prog"); }
inline const juce::StringArray& programBankNames()
{
    static const juce::StringArray names { "Halls 1", "Halls 2", "Stage and Hall", "Chambers", "Stage and Chamber", "Rooms",
                                           "Plates 1", "Plates 2", "Ambience", "Effect Spaces", "Real Places 1", "Real Places 2" };
    return names;
}
inline constexpr int kMaxProgramNumber = 10;

inline constexpr float kMinDecay = 0.02f, kMaxDecay = 30.0f;
inline constexpr float kVlfOffDb = -21.0f, kVlfMaxDb = 10.0f;
inline constexpr float kXfeedOffDb = -30.0f;
inline constexpr float kTrimOffDb = -24.0f;

enum class DuckMode { Late = 0, Wet };
inline constexpr float kDuckAttackMs[] = { 0.0f, 1.0f, 5.0f, 10.0f, 25.0f, 50.0f, 100.0f, 250.0f };
inline constexpr int kDuckAttackDefault = 3;

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
concert7::ParamGroup groupOf (const juce::String& paramID);
bool isIRParameter (const juce::String& paramID);
}
