// Concert7 - open source true stereo convolution reverb
// Copyright (C) 2026 pschopen, GPL-3.0-or-later

#include "Parameters.h"
#include <map>

namespace concert7
{
using namespace juce;

String formatMs (float ms)
{
    if (ms >= 1000.0f)
        return String (ms / 1000.0f, 2) + " s";
    return String (ms, ms < 10.0f ? 1 : 0) + " ms";
}

String formatSeconds (float s)
{
    if (s < 1.0f)
        return String (roundToInt (s * 1000.0f)) + " ms";
    return String (s, s < 10.0f ? 2 : 1) + " s";
}

String formatRolloff (float hz)
{
    return hz >= kRolloffBypassHz ? String ("Off") : formatHz (hz);
}

String formatHz (float hz)
{
    if (hz >= 1000.0f)
        return String (hz / 1000.0f, hz < 10000.0f ? 2 : 1) + " kHz";
    return String (roundToInt (hz)) + " Hz";
}

String formatDb (float db, float offBelowOrAt)
{
    if (db <= offBelowOrAt + 0.01f)
        return "Off";
    return (db > 0.05f ? "+" : "") + String (db, 1) + " dB";
}

ParamGroup groupOf (const String& id)
{
    using G = ParamGroup;
    static const std::map<String, G> groups {
        { ParamID::decay, G::Decay },
        { ParamID::predelay, G::Predelay }, { ParamID::predelaySync, G::Predelay }, { ParamID::predelayNote, G::Predelay },
        { ParamID::early, G::Levels }, { ParamID::late, G::Levels },
        { ParamID::mix, G::Output }, { ParamID::gain, G::Output },
        { ParamID::erRolloff, G::Character }, { ParamID::lateRolloff, G::Character }, { ParamID::erPattern, G::Character },
        { ParamID::lowFreq, G::MultiBand }, { ParamID::lowMult, G::MultiBand }, { ParamID::highFreq, G::MultiBand },
        { ParamID::highMult, G::MultiBand },
        { ParamID::delayTime, G::Delay }, { ParamID::delaySync, G::Delay }, { ParamID::delayNote, G::Delay },
        { ParamID::delayLevel, G::Delay },
        { ParamID::duckAmount, G::Ducker }, { ParamID::duckThreshold, G::Ducker }, { ParamID::duckRelease, G::Ducker },
        { ParamID::duckSidechain, G::Ducker },
    };
    const auto it = groups.find (id);
    if (it != groups.end()) return it->second;
    jassert (id.startsWith ("eq"));
    return G::EQ;
}

bool isIRParameter (const String& id)
{
    static const StringArray irParams {
        ParamID::predelay, ParamID::predelaySync, ParamID::predelayNote, ParamID::decay,
        ParamID::early, ParamID::late, ParamID::erRolloff, ParamID::lateRolloff,
        ParamID::erPattern, ParamID::delayTime, ParamID::delaySync, ParamID::delayNote,
        ParamID::delayLevel, ParamID::lowFreq, ParamID::lowMult, ParamID::highFreq, ParamID::highMult
    };
    return irParams.contains (id);
}
} // namespace concert7
