// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later
// Parameter helpers and the Concert7 controls adapted from Concert7 (pschopen, GPL-3.0-or-later)

#include "Params.h"
#include "numinous/Surround.h"
#include <map>

namespace numinous
{
using namespace juce;
using namespace concert7;

namespace
{
    struct TypedValue
    {
        bool ok = false;
        double number = 0.0;
        String unit;
        bool is (const char* u) const { return unit == u; }
        bool kilo() const { return unit.startsWithChar ('k'); }
    };

    TypedValue parseTyped (const String& text)
    {
        TypedValue t;
        auto s = text.toLowerCase().removeCharacters (" \t'").replaceCharacter (',', '.');
        int i = 0;
        if (s[0] == '+' || s[0] == '-') ++i;
        const int digitsStart = i;
        while (CharacterFunctions::isDigit (s[i]) || s[i] == '.') ++i;
        if (i == digitsStart) return t;
        t.ok = true;
        t.number = s.substring (0, i).getDoubleValue();
        t.unit = s.substring (i);
        return t;
    }

    bool isOffText (const String& text)
    {
        const auto s = text.trim().toLowerCase();
        return s == "off" || s == "-inf" || s == "inf";
    }

    float parseMs (const String& text)
    {
        const auto t = parseTyped (text);
        return (float) (t.is ("s") || t.is ("sec") ? t.number * 1000.0 : t.number);
    }

    float parseSeconds (const String& text)
    {
        const auto t = parseTyped (text);
        return (float) (t.is ("ms") ? t.number / 1000.0 : t.number);
    }

    float parseHz (const String& text)
    {
        const auto t = parseTyped (text);
        return (float) (t.kilo() ? t.number * 1000.0 : t.number);
    }

    float parseNumber (const String& text) { return (float) parseTyped (text).number; }

    float clampToRange (const NormalisableRange<float>& r, float v)
    {
        return std::isfinite (v) ? r.snapToLegalValue (jlimit (r.start, r.end, v)) : r.start;
    }

    NormalisableRange<float> logRange (float lo, float hi)
    {
        return NormalisableRange<float> (lo, hi,
            [] (float start, float end, float v) { return start * std::pow (end / start, v); },
            [] (float start, float end, float v) { return std::log (v / start) / std::log (end / start); },
            [] (float start, float end, float v) { return jlimit (start, end, v); });
    }

    NormalisableRange<float> skewedRange (float lo, float hi, float centre, float step = 0.0f)
    {
        NormalisableRange<float> r (lo, hi, step);
        r.setSkewForCentre (centre);
        return r;
    }

    NormalisableRange<float> powRange (float a, float b)
    {
        return NormalisableRange<float> (a, a * b,
            [a, b] (float, float, float v) { return a * std::pow (b, v); },
            [a, b] (float, float, float x) { return std::log (std::max (x, a) / a) / std::log (b); },
            [a, b] (float, float, float x) { return jlimit (a, a * b, x); });
    }

    StringArray noteNames()
    {
        StringArray s;
        for (auto& n : kNoteValues)
            s.add (n.name);
        return s;
    }

    std::unique_ptr<AudioParameterFloat> floatParam (const char* id, const String& name, NormalisableRange<float> range,
                                                     float def, const String& label,
                                                     std::function<String (float, int)> toText,
                                                     std::function<float (const String&)> fromText)
    {
        auto parse = [range, def, read = std::move (fromText)] (const String& text) {
            return parseTyped (text).ok || isOffText (text) ? clampToRange (range, read (text)) : def;
        };
        return std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
            AudioParameterFloatAttributes().withLabel (label).withStringFromValueFunction (std::move (toText))
                                           .withValueFromStringFunction (std::move (parse)));
    }

    std::unique_ptr<AudioParameterBool> boolParam (const char* id, const String& name, bool def)
    {
        return std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def);
    }
}

AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto ms   = [] (float v, int) {
        if (v >= 1000.0f || v < 10.0f) return formatMs (v);
        return String (roundToInt (v)) + " ms";
    };
    auto sec  = [] (float v, int) { return formatSeconds (v); };
    auto hz   = [] (float v, int) { return formatHz (v); };
    auto roll = [] (float v, int) { return formatRolloff (v); };
    auto db   = [] (float v, int) { return formatDb (v); };
    auto pct  = [] (float v, int) { return String (roundToInt (v)) + " %"; };
    auto mult = [] (float v, int) { return String (v, 2) + "x"; };
    auto q    = [] (float v, int) { return String (v, 2); };

    auto msIn   = [] (const String& t) { return parseMs (t); };
    auto secIn  = [] (const String& t) { return parseSeconds (t); };
    auto hzIn   = [] (const String& t) { return parseHz (t); };
    auto rollIn = [] (const String& t) { return isOffText (t) ? kRolloffBypassHz + 2000.0f : parseHz (t); };
    auto numIn  = [] (const String& t) { return parseNumber (t); };
    auto offIn  = [] (float off) { return [off] (const String& t) { return isOffText (t) ? off : parseNumber (t); }; };

    // ---- main
    layout.add (floatParam (ParamID::predelay, "Pre-Delay", skewedRange (0.0f, 500.0f, 80.0f), 0.0f, "ms", ms, msIn));
    layout.add (boolParam (ParamID::predelaySync, "Pre-Delay Sync", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::predelayNote, 1 }, "Pre-Delay Note", noteNames(), 4));
    layout.add (floatParam (ParamID::decay, "Decay", skewedRange (kMinDecay, kMaxDecay, 3.0f), 2.0f, "s", sec, secIn));
    layout.add (floatParam (ParamID::early, "Early", NormalisableRange<float> (kLevelOffDb, 6.0f, 0.0f), 0.0f, "dB",
                            [] (float v, int) { return formatDb (v, kLevelOffDb); }, offIn (kLevelOffDb)));
    layout.add (floatParam (ParamID::late, "Late", NormalisableRange<float> (kLevelOffDb, 6.0f, 0.0f), 0.0f, "dB",
                            [] (float v, int) { return formatDb (v, kLevelOffDb); }, offIn (kLevelOffDb)));
    layout.add (floatParam (ParamID::mix, "Mix", NormalisableRange<float> (0.0f, 100.0f), 35.0f, "%", pct, numIn));
    layout.add (floatParam (ParamID::gain, "Output", NormalisableRange<float> (-24.0f, 12.0f), 0.0f, "dB", db, numIn));

    // ---- reverb
    layout.add (floatParam (ParamID::erRolloff, "Early Roll-Off", logRange (80.0f, 22000.0f), 22000.0f, "Hz", roll, rollIn));
    layout.add (floatParam (ParamID::lateRolloff, "Late Roll-Off", logRange (80.0f, 22000.0f), 22000.0f, "Hz", roll, rollIn));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ParamID::erPattern, 1 }, "Early Pattern", 0, kNumErPatterns, 0,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return v == 0 ? String ("Preset") : String (v - 1); })
                                      .withValueFromStringFunction ([] (const String& t) {
                                          return t.trim().startsWithIgnoreCase ("p") ? 0 : jlimit (0, kNumErPatterns, roundToInt (parseNumber (t)) + 1); })));
    layout.add (floatParam (ParamID::delayTime, "Delay Time", skewedRange (100.0f, 1000.0f, 400.0f), 250.0f, "ms", ms, msIn));
    layout.add (boolParam (ParamID::delaySync, "Delay Sync", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::delayNote, 1 }, "Delay Note", noteNames(), 7));
    layout.add (floatParam (ParamID::delayLevel, "Delay Level", NormalisableRange<float> (kDelayOffDb, 0.0f), kDelayOffDb, "dB",
                            [] (float v, int) { return formatDb (v, kDelayOffDb); }, offIn (kDelayOffDb)));

    // ---- multi-band decay
    layout.add (floatParam (ParamID::lowFreq, "Low Freq", logRange (80.0f, 4800.0f), 400.0f, "Hz", hz, hzIn));
    layout.add (floatParam (ParamID::lowMult, "Low Mult", logRange (0.2f, 4.0f), 1.0f, "x", mult, numIn));
    layout.add (floatParam (ParamID::highFreq, "High Freq", logRange (200.0f, 16000.0f), 4000.0f, "Hz", hz, hzIn));
    layout.add (floatParam (ParamID::highMult, "High Mult", logRange (0.2f, 4.0f), 1.0f, "x", mult, numIn));

    // ---- VLF reverb
    layout.add (floatParam (SkyID::vlfLevel, "Very Low Freq", NormalisableRange<float> (kVlfOffDb, kVlfMaxDb, 1.0f), 0.0f, "dB",
                            [] (float v, int) { return formatDb (v, kVlfOffDb + 0.03f); }, offIn (kVlfOffDb)));

    // ---- ducker
    layout.add (boolParam (SkyID::duckOn, "Ducker", false));
    layout.add (floatParam (ParamID::duckThreshold, "Duck Threshold", NormalisableRange<float> (-60.0f, 0.0f), -30.0f, "dB", db, numIn));
    layout.add (floatParam (ParamID::duckRelease, "Duck Release", skewedRange (20.0f, 3000.0f, 300.0f), 300.0f, "ms", ms, msIn));
    layout.add (floatParam (SkyID::duckRatio, "Duck Ratio", skewedRange (1.0f, 20.0f, 4.0f), 4.0f, ":1",
                            [] (float v, int) { return String (v, 2) + ":1"; }, [] (const String& t) { return parseNumber (t.upToFirstOccurrenceOf (":", false, false)); }));
    layout.add (floatParam (SkyID::duckTrim, "Duck Trim", NormalisableRange<float> (-12.0f, 12.0f), 0.0f, "dB", db, numIn));
    StringArray attacks;
    for (float a : kDuckAttackMs) attacks.add (String (roundToInt (a)) + " ms");
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { SkyID::duckAttack, 1 }, "Duck Attack", attacks, kDuckAttackDefault));
    layout.add (boolParam (ParamID::duckSidechain, "Duck Sidechain", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { SkyID::duckMode, 1 }, "Duck Mode",
                                                        StringArray { "Late (reverb and VLF)", "Wet (whole reverb)" }, 0));

    // ---- motion
    layout.add (floatParam (SkyID::motionSpin, "Spin", logRange (0.05f, 8.0f), 0.5f, "Hz", [] (float v, int) { return String (v, 2) + " Hz"; }, numIn));
    layout.add (floatParam (SkyID::motionWander, "Wander", skewedRange (0.0f, 5.0f, 1.5f), 1.0f, "ms", [] (float v, int) { return String (v, 2) + " ms"; }, msIn));
    layout.add (floatParam (SkyID::motionDepth, "Depth", NormalisableRange<float> (0.0f, 100.0f), 25.0f, "%",
                            [] (float v, int) { return v <= 0.0f ? String ("Off") : String (v, v < 10.0f ? 1 : 0) + " %"; }, offIn (0.0f)));

    // ---- master EQ
    layout.add (boolParam (SkyID::eqOn, "Master EQ", false));
    layout.add (boolParam (SkyID::eqLoCutOn, "EQ Lo Cut On", false));
    layout.add (floatParam (SkyID::eqLoCutFreq, "EQ Lo Cut", powRange (20.0f, 600.0f), 600.0f, "Hz", hz, hzIn));
    layout.add (boolParam (SkyID::eqLowOn, "EQ Low On", false));
    layout.add (boolParam (SkyID::eqLowShelf, "EQ Low Shelf", true));
    layout.add (floatParam (SkyID::eqLowFreq, "EQ Low Freq", powRange (20.0f, 1000.0f), 400.0f, "Hz", hz, hzIn));
    layout.add (floatParam (SkyID::eqLowGain, "EQ Low Gain", NormalisableRange<float> (-18.0f, 18.0f), 0.0f, "dB", db, numIn));
    layout.add (floatParam (SkyID::eqLowQ, "EQ Low Q", powRange (0.1f, 40.0f), 0.5f, "", q, numIn));
    layout.add (boolParam (SkyID::eqMidOn, "EQ Mid On", false));
    layout.add (floatParam (SkyID::eqMidFreq, "EQ Mid Freq", powRange (20.0f, 1000.0f), 3000.0f, "Hz", hz, hzIn));
    layout.add (floatParam (SkyID::eqMidGain, "EQ Mid Gain", NormalisableRange<float> (-18.0f, 18.0f), 0.0f, "dB", db, numIn));
    layout.add (floatParam (SkyID::eqMidQ, "EQ Mid Q", powRange (0.1f, 40.0f), 0.5f, "", q, numIn));
    layout.add (boolParam (SkyID::eqHighOn, "EQ High On", false));
    layout.add (boolParam (SkyID::eqHighShelf, "EQ High Shelf", true));
    layout.add (floatParam (SkyID::eqHighFreq, "EQ High Freq", powRange (20.0f, 1000.0f), 7250.0f, "Hz", hz, hzIn));
    layout.add (floatParam (SkyID::eqHighGain, "EQ High Gain", NormalisableRange<float> (-18.0f, 18.0f), 0.0f, "dB", db, numIn));
    layout.add (floatParam (SkyID::eqHighQ, "EQ High Q", powRange (0.1f, 40.0f), 0.5f, "", q, numIn));
    layout.add (boolParam (SkyID::eqHiCutOn, "EQ Hi Cut On", false));
    layout.add (floatParam (SkyID::eqHiCutFreq, "EQ Hi Cut", powRange (200.0f, 100.0f), 10000.0f, "Hz", hz, hzIn));

    // ---- program choice (automation only, no control)
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ProgID::bank, 1 }, "Program Bank", programBankNames(), 0));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ProgID::number, 1 }, "Program Number", 1, kMaxProgramNumber, 1,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return String (v).paddedLeft ('0', 2); })));

    // ---- surround
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { SurID::mode, 1 }, "Surround Propagation", surroundModeNames(), 0));
    layout.add (floatParam (SurID::xfeed, "Surround Crossfeed", NormalisableRange<float> (kXfeedOffDb, 3.0f), -3.0f, "dB",
                            [] (float v, int) { return formatDb (v, kXfeedOffDb + 0.05f); }, offIn (kXfeedOffDb)));
    layout.add (floatParam (SurID::xdelay, "Surround Crossfeed Delay", skewedRange (0.0f, 100.0f, 20.0f), 10.0f, "ms", ms, msIn));
    layout.add (boolParam (SurID::toCentre, "Surround Crossfeed To Centre", true));
    layout.add (boolParam (SurID::hardCentre, "Surround Mono To Centre", false));
    layout.add (boolParam (SurID::flip, "Surround Flip Side / Rear", false));
    for (int r = 0; r < kNumRows; ++r)
    {
        const String row = surroundRowName (r);
        layout.add (floatParam (SurID::trim[r], row + " Wet Trim", NormalisableRange<float> (kTrimOffDb, 12.0f), 0.0f, "dB",
                                [] (float v, int) { return formatDb (v, kTrimOffDb + 0.05f); }, offIn (kTrimOffDb)));
        layout.add (floatParam (SurID::delay[r], row + " Wet Delay", skewedRange (0.0f, 50.0f, 12.0f), 0.0f, "ms", ms, msIn));
        layout.add (floatParam (SurID::width[r], row + " Wet Width", NormalisableRange<float> (0.0f, 200.0f), 100.0f, "%", pct, numIn));
    }


    return layout;
}

ParamGroup groupOf (const String& id)
{
    using G = ParamGroup;
    static const std::map<String, G> own {
        { SkyID::duckOn, G::Ducker }, { SkyID::duckRatio, G::Ducker }, { SkyID::duckTrim, G::Ducker },
        { SkyID::duckAttack, G::Ducker }, { SkyID::duckMode, G::Ducker }, { SkyID::vlfLevel, G::Levels },
        { SkyID::motionSpin, G::Modulation }, { SkyID::motionWander, G::Modulation }, { SkyID::motionDepth, G::Modulation },
    };
    if (const auto it = own.find (id); it != own.end()) return it->second;
    if (id.startsWith ("meq")) return G::EQ;
    if (isSurroundParameter (id)) return G::Output;
    return concert7::groupOf (id);
}

bool isIRParameter (const String& id)
{
    return concert7::isIRParameter (id) || id == SkyID::vlfLevel;
}
}
