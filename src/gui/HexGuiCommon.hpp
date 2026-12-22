// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include "HexGui.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif

namespace ambience
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kArc = 2.35619449;
constexpr double kPbx = 54;
const char* const kVersion = NUMINOUS960_VERSION;
double clampd (double v, double a, double b) { return std::max (a, std::min (b, v)); }
std::string upper (std::string s)
{
    for (char& c : s) if (c >= 'a' && c <= 'z') c = (char) (c - 32);
    return s;
}

enum Fonts { fKnobBig = 1, fLabel, fValue, fCaps, fTick, fPill, fLcd, fBig, fSmall, fUi, fTab, fLcdSmall, fLcdTiny };

enum Pages { kAdvTab = 0, kEqTab };
enum Groups { kGroupDecay = 0, kGroupDuck, kGroupSurround, kGroupMotion };
constexpr int kMeterBase = GuiMeters::kBase;
struct KeepGroup { int group; const char* name; };
const KeepGroup kKeepGroups[] = { { 0, "Decay" }, { 1, "Pre-delay" }, { 2, "Early / Late and VLF" }, { 3, "Mix and output" },
                                  { 4, "Pattern and roll-offs" }, { 5, "Decay multipliers" }, { 6, "Delay" }, { 7, "Motion" }, { 8, "Ducker" }, { 9, "Master EQ" } };
AmbienceGui::Rgb mixc (AmbienceGui::Rgb a, AmbienceGui::Rgb b, double t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }; }
AmbienceGui::Rgb mulc (AmbienceGui::Rgb a, double m) { return { std::min (1.0, a.r * m), std::min (1.0, a.g * m), std::min (1.0, a.b * m) }; }
double sstep (double t) { t = clampd (t, 0, 1); return t * t * (3 - 2 * t); }
double kind0 (double sgn, double s, double edge) { return sgn > 0 ? edge + (3.5 - edge) * s : 3.5 + (edge - 3.5) * s; }

constexpr int kDots = 25;
const char* const kRowNames[GuiSurround::kNumRows] = { "FRONT", "CENTRE", "WIDE", "SIDE", "REAR", "HEIGHT" };
const char* const kMeterViewNames[5] = { "Input Meters", "Output Meters", "Wet Mix Trim", "Wet Mix Delay", "Wet Mix Width" };
const char* const kMeterViewShort[5] = { "INPUT", "OUTPUT", "WET TRIM", "WET DELAY", "WET WIDTH" };
}
}

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
