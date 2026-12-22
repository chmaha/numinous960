// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include <AudioFFT.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace numinous
{
class MatrixStage
{
public:
    struct Path
    {
        int source = 0;
        int output = 0;
        bool cross = false;
        const float* ir = nullptr;
        size_t length = 0;
    };

    void init (size_t blockSize, int numSources, const std::vector<Path>& paths);
    void reset();
    bool isEmpty() const { return segCount == 0; }

    void process (const float* const* sources, float* outL, float* outR, size_t len, bool crossfeed);

private:
    struct Source
    {
        std::vector<float> input, re, im;
        std::vector<char> live;
        bool filled = false;
    };
    struct PathData
    {
        int source = 0, output = 0;
        bool cross = false;
        size_t segs = 0;
        std::vector<float> re, im;
    };

    size_t block = 0, segCount = 0, bins = 0, current = 0, fill = 0;
    audiofft::AudioFFT fft;
    std::vector<float> fftBuf;
    std::vector<Source> sources;
    std::vector<PathData> paths;
    std::array<std::vector<float>, 2> preRe, preIm, convRe, convIm, overlap;
    std::array<bool, 2> preLive {}, overlapLive {};
};

class WeaveConvolver
{
public:
    using Response = std::array<std::vector<float>, 4>;

    WeaveConvolver();
    ~WeaveConvolver();

    void init (size_t headBlock, size_t tailBlock, const std::vector<const Response*>& tails, bool trueStereo);
    void reset();
    void waitIdle();
    int numTails() const { return tails; }

    void process (const float* inL, const float* inR, const float* const* gains, float* outL, float* outR, size_t n,
                  bool crossfeed);

private:
    class Worker;
    friend class Worker;
    void runTail();

    int tails = 0;
    size_t hb = 0, tb = 0;
    MatrixStage head, tail0, tail;
    std::vector<std::vector<float>> gated;
    std::vector<const float*> sourcePtr, tail0Ptr, tailPtr;
    std::vector<std::vector<float>> tailInput, bgInput;
    std::vector<std::vector<char>> tailLive;
    std::vector<char> bgLive;
    std::array<std::vector<float>, 2> out0, pre0, outT, preT;
    size_t tailFill = 0, precalcPos = 0;
    bool hasTail0 = false, hasTail = false, bgCrossfeed = true;
    std::unique_ptr<Worker> worker;
    juce::WaitableEvent bgDone { true };
};
}
