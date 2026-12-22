// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include "../concert7/dsp/PostProcessing.h"

#include <array>
#include <vector>

namespace numinous
{
struct MotionSettings
{
    float spinHz = 0.6f;
    float wanderMs = 1.5f;
    float depth = 0.0f;
};

class TailMotion
{
public:
    static constexpr int kStages = 4;
    static constexpr double kMaxWanderMs = 5.0;

    void prepare (double sampleRate, int variant, bool linked);
    void reset();
    void process (float* l, float* r, int n, const MotionSettings& s) noexcept;

private:
    struct Stage
    {
        std::vector<float> line;
        concert7::RandomLfo walk;
        double base = 0.0;
    };

    float read (const Stage& stage, double delay) const noexcept;

    std::array<std::array<Stage, kStages>, 2> stages;
    double sampleRate = 48000.0;
    juce::int64 seed = 0;
    bool linked = false, idle = true;
    int pos = 0, mask = 0, warmUp = 0;
    double mix = 0.0, coef = 0.0, wander = 0.0, spin = 0.0;
};
}
