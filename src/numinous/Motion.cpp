// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Motion.h"

namespace numinous
{
namespace
{
constexpr int kTaps = 16;
constexpr int kPhases = 512;
constexpr double kStageMs[2][TailMotion::kStages] = { { 1.31, 1.97, 2.63, 3.41 }, { 1.49, 1.79, 2.87, 3.19 } };
constexpr double kStillCoef = 0.88;
constexpr double kWarmUpSeconds = 0.06;
constexpr double kMovingCoef = 0.45;

struct SincTable
{
    std::array<std::array<float, kTaps>, kPhases + 1> rows {};

    SincTable()
    {
        const double pi = juce::MathConstants<double>::pi;
        for (int p = 0; p <= kPhases; ++p)
        {
            const double frac = (double) p / kPhases;
            std::array<double, kTaps> h {};
            double sum = 0.0;
            for (int t = 0; t < kTaps; ++t)
            {
                const double x = t - (kTaps / 2 - 1) - frac;
                const double w = std::cos (pi * x / (kTaps + 1));
                h[(size_t) t] = (std::abs (x) < 1e-9 ? 1.0 : std::sin (pi * x) / (pi * x)) * w * w;
                sum += h[(size_t) t];
            }
            for (int t = 0; t < kTaps; ++t) rows[(size_t) p][(size_t) t] = (float) (h[(size_t) t] / sum);
        }
    }
};

const SincTable sinc;
}

void TailMotion::prepare (double sr, int variant, bool link)
{
    sampleRate = sr;
    seed = 0x960a + 64 * (juce::int64) variant;
    linked = link;
    double longest = 0.0;
    for (const auto& ch : kStageMs)
        for (double ms : ch) longest = std::max (longest, ms);
    const int size = juce::nextPowerOfTwo ((int) std::ceil ((longest + kMaxWanderMs) * 0.001 * sr) + 2 * kTaps);
    mask = size - 1;
    for (size_t c = 0; c < 2; ++c)
        for (size_t i = 0; i < (size_t) kStages; ++i)
        {
            auto& s = stages[c][i];
            s.line.assign ((size_t) size, 0.0f);
            s.base = kStageMs[linked ? 0 : c][i] * 0.001 * sr;
        }
    mix = 0.0;
    reset();
}

void TailMotion::reset()
{
    for (size_t c = 0; c < 2; ++c)
        for (size_t i = 0; i < (size_t) kStages; ++i)
        {
            auto& s = stages[c][i];
            std::fill (s.line.begin(), s.line.end(), 0.0f);
            s.walk.reset (seed + (juce::int64) i + (linked ? 0 : 16 * (juce::int64) c));
        }
    pos = 0;
    idle = true;
}

float TailMotion::read (const Stage& stage, double delay) const noexcept
{
    const int whole = (int) delay;
    const double at = (delay - whole) * kPhases;
    const int row = (int) at;
    const float between = (float) (at - row);
    const auto& a = sinc.rows[(size_t) row];
    const auto& b = sinc.rows[(size_t) std::min (row + 1, kPhases)];
    float sum = 0.0f;
    for (int t = 0; t < kTaps; ++t)
    {
        const float h = a[(size_t) t] + between * (b[(size_t) t] - a[(size_t) t]);
        sum += h * stage.line[(size_t) ((pos - whole + (kTaps / 2 - 1) - t) & mask)];
    }
    return sum;
}

void TailMotion::process (float* l, float* r, int n, const MotionSettings& s) noexcept
{
    const double depth = juce::jlimit (0.0, 1.0, (double) s.depth);
    if (depth <= 0.0 && idle) return;

    const double mixTo = depth > 0.0 ? 1.0 : 0.0;
    const double coefTo = depth > 0.0 ? kStillCoef + (kMovingCoef - kStillCoef) * depth : coef;
    const double wanderTo = juce::jlimit (0.0, kMaxWanderMs, (double) s.wanderMs) * 0.001 * sampleRate;
    const double spinTo = s.spinHz / sampleRate;
    if (idle)
    {
        mix = 0.0;
        coef = coefTo;
        wander = wanderTo;
        spin = spinTo;
        idle = false;
        warmUp = (int) (kWarmUpSeconds * sampleRate);
    }
    const double fast = 1.0 - std::exp (-1.0 / (0.02 * sampleRate));
    const double slow = 1.0 - std::exp (-1.0 / (0.15 * sampleRate));

    float* out[2] = { l, r };
    for (int k = 0; k < n; ++k)
    {
        if (warmUp > 0) --warmUp;
        else mix += fast * (mixTo - mix);
        coef += slow * (coefTo - coef);
        wander += slow * (wanderTo - wander);
        spin += slow * (spinTo - spin);
        const float c = (float) coef;
        const float g = (float) std::sqrt (1.0 - coef * coef);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const float x = out[ch][k];
            float y = x;
            for (auto& stage : stages[ch])
            {
                const double delay = stage.base + wander * 0.5 * (1.0 + (double) stage.walk.next (spin));
                const float d = read (stage, delay);
                stage.line[(size_t) pos] = g * y - c * d;
                y = c * y + g * d;
            }
            out[ch][k] = x + (float) mix * (y - x);
        }
        pos = (pos + 1) & mask;
    }
    if (depth <= 0.0 && mix < 1.0e-5) reset();
}
}
