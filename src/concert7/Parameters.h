// Concert7 - open source true stereo convolution reverb
// Copyright (C) 2026 pschopen, GPL-3.0-or-later

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace concert7
{
namespace ParamID
{
    // main
    inline constexpr const char* predelay      = "predelay";
    inline constexpr const char* predelaySync  = "predelaySync";
    inline constexpr const char* predelayNote  = "predelayNote";
    inline constexpr const char* decay         = "decay";
    inline constexpr const char* early         = "early";
    inline constexpr const char* late          = "late";
    inline constexpr const char* mix           = "mix";
    inline constexpr const char* gain          = "gain";

    // reverb (advanced)
    inline constexpr const char* erRolloff     = "erRolloff";
    inline constexpr const char* lateRolloff   = "lateRolloff";
    inline constexpr const char* erPattern     = "erPattern";
    inline constexpr const char* delayTime     = "delayTime";
    inline constexpr const char* delaySync     = "delaySync";
    inline constexpr const char* delayNote     = "delayNote";
    inline constexpr const char* delayLevel    = "delayLevel";

    // multi-band decay
    inline constexpr const char* lowFreq       = "lowFreq";
    inline constexpr const char* lowMult       = "lowMult";
    inline constexpr const char* highFreq      = "highFreq";
    inline constexpr const char* highMult      = "highMult";

    // ducker
    inline constexpr const char* duckAmount    = "duckAmount";
    inline constexpr const char* duckThreshold = "duckThreshold";
    inline constexpr const char* duckRelease   = "duckRelease";
    inline constexpr const char* duckSidechain = "duckSidechain";
}

// Level controls use their minimum value as "off"
inline constexpr float kLevelOffDb      = -24.0f;   // early / late
inline constexpr float kVlfOffDb        = -21.0f;   // vlf
inline constexpr float kDelayOffDb      = -21.0f;   // delay voices
inline constexpr float kRolloffBypassHz = 20000.0f; // roll-off at or above is bypassed
inline constexpr int   kNumErPatterns   = 32;

enum class Crossfeed { TrueStereo = 0, NoCrossfeed, MonoIn };

/** Note values available for tempo synced pre-delay / delay, in quarter notes. */
struct NoteValue { const char* name; double quarters; };
inline constexpr NoteValue kNoteValues[] = {
    { "1/64", 1.0 / 16.0 }, { "1/32T", 1.0 / 12.0 }, { "1/32", 1.0 / 8.0 }, { "1/16T", 1.0 / 6.0 },
    { "1/16", 1.0 / 4.0 },  { "1/8T", 1.0 / 3.0 },   { "1/16D", 3.0 / 8.0 }, { "1/8", 1.0 / 2.0 },
    { "1/4T", 2.0 / 3.0 },  { "1/8D", 3.0 / 4.0 },   { "1/4", 1.0 },         { "1/2T", 4.0 / 3.0 },
    { "1/4D", 3.0 / 2.0 },  { "1/2", 2.0 },
};
inline constexpr int kNumNoteValues = (int) (sizeof (kNoteValues) / sizeof (kNoteValues[0]));

/** Groups of parameters that belong together: they can be kept when another preset is chosen. */
enum class ParamGroup
{
    Decay = 0, Predelay, Levels, Output, Character, MultiBand, Delay, Modulation, Ducker, EQ, Space,
    NumGroups
};
inline constexpr int kNumParamGroups = (int) ParamGroup::NumGroups;
using GroupMask = juce::uint32;
inline constexpr GroupMask groupBit (ParamGroup g) { return GroupMask (1) << (int) g; }

ParamGroup groupOf (const juce::String& paramID);

/** True for parameters that change the impulse response (and therefore need a rebuild). */
bool isIRParameter (const juce::String& paramID);

/** Human readable value strings shared by parameters, the display and tests. */
juce::String formatMs (float ms);
juce::String formatSeconds (float s);
juce::String formatHz (float hz);
juce::String formatRolloff (float hz);
juce::String formatDb (float db, float offBelowOrAt = -1000.0f);
} // namespace concert7
