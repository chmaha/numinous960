// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>

namespace numinous
{
struct DuckSettings
{
    bool on = false;
    float thresholdDb = -30.0f, ratio = 4.0f, attackMs = 10.0f, releaseMs = 300.0f, trimDb = 0.0f;
};

class Ducker
{
public:
    void prepare (double rate) { fs = rate; reset(); }
    void reset() { level = reduction = 0.0; trim = 1.0; peakDb = 0.0f; }

    bool gains (const float* keyL, const float* keyR, float* gain, int n, const DuckSettings& s) noexcept
    {
        const double trimTo = s.on ? std::pow (10.0, s.trimDb / 20.0) : 1.0;
        if (! s.on && reduction < 1e-3 && std::abs (trim - 1.0) < 1e-4)
        {
            level = reduction = 0.0;
            trim = 1.0;
            std::fill (gain, gain + n, 1.0f);
            return false;
        }
        const double attack = coefficient (s.attackMs), release = coefficient (kReleaseScale * s.releaseMs);
        const double detect = coefficient (kDetectAttackMs), ramp = coefficient (10.0);
        const double slope = 1.0 - 1.0 / std::max (1.0f, s.ratio);
        const double floor = std::pow (10.0, (s.thresholdDb - kKneeDb / 2) / 20.0);
        double peak = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double x = std::abs ((double) keyL[i] + (double) keyR[i]);
            level = x > level ? detect * level + (1.0 - detect) * x : release * level;
            double want = 0.0;
            if (s.on && level > floor)
            {
                const double over = 20.0 * std::log10 (level) - s.thresholdDb, knee = over + kKneeDb / 2;
                want = slope * (over < kKneeDb / 2 ? knee * knee / (2 * kKneeDb) : over);
            }
            if (! s.on) reduction *= ramp;
            else reduction = want > reduction ? attack * reduction + (1.0 - attack) * want : want;
            trim = ramp * trim + (1.0 - ramp) * trimTo;
            peak = std::max (peak, reduction);
            gain[i] = (float) (trim * std::exp (reduction * -0.11512925464970229));
        }
        if (peak > peakDb.load()) peakDb = (float) peak;
        return true;
    }

    float takeReductionDb() noexcept { return peakDb.exchange (0.0f); }

private:
    static constexpr double kKneeDb = 6.0, kDetectAttackMs = 3.0, kReleaseScale = 2.0;
    double coefficient (double ms) const { return ms <= 0.0 ? 0.0 : std::exp (-1.0 / (std::max (0.1, ms) * 0.001 * fs)); }

    double fs = 48000.0, level = 0.0, reduction = 0.0, trim = 1.0;
    std::atomic<float> peakDb { 0.0f };
};
}
