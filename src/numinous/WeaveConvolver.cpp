// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "WeaveConvolver.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace numinous
{
namespace
{
    size_t nextPow2 (size_t v)
    {
        size_t p = 1;
        while (p < v) p <<= 1;
        return p;
    }

    void multiplyAdd (float* accRe, float* accIm, const float* aRe, const float* aIm, const float* bRe, const float* bIm,
                      size_t n)
    {
        for (size_t i = 0; i < n; ++i)
        {
            accRe[i] += aRe[i] * bRe[i] - aIm[i] * bIm[i];
            accIm[i] += aRe[i] * bIm[i] + aIm[i] * bRe[i];
        }
    }

    size_t trimmedLength (const std::vector<float>& v)
    {
        size_t n = v.size();
        while (n > 0 && std::fabs (v[n - 1]) < 0.000001f) --n;
        return n;
    }
}

void MatrixStage::reset()
{
    block = segCount = bins = current = fill = 0;
    sources = {};
    paths = {};
    fftBuf = {};
    for (auto* v : { &preRe, &preIm, &convRe, &convIm, &overlap })
        for (auto& x : *v) x = {};
    preLive = overlapLive = {};
}

void MatrixStage::init (size_t blockSize, int numSources, const std::vector<Path>& list)
{
    reset();
    size_t longest = 0;
    for (const auto& p : list) longest = std::max (longest, p.length);
    if (blockSize == 0 || longest == 0) return;

    block = nextPow2 (blockSize);
    segCount = (longest + block - 1) / block;
    bins = audiofft::AudioFFT::ComplexSize (2 * block);
    fft.init (2 * block);
    fftBuf.assign (2 * block, 0.0f);

    sources.resize ((size_t) numSources);
    for (auto& s : sources)
    {
        s.input.assign (block, 0.0f);
        s.re.assign (segCount * bins, 0.0f);
        s.im.assign (segCount * bins, 0.0f);
        s.live.assign (segCount, 0);
    }

    for (const auto& p : list)
    {
        if (p.length == 0) continue;
        PathData d;
        d.source = p.source;
        d.output = p.output;
        d.cross = p.cross;
        d.segs = (p.length + block - 1) / block;
        d.re.assign (d.segs * bins, 0.0f);
        d.im.assign (d.segs * bins, 0.0f);
        for (size_t s = 0; s < d.segs; ++s)
        {
            std::fill (fftBuf.begin(), fftBuf.end(), 0.0f);
            const size_t n = std::min (block, p.length - s * block);
            std::memcpy (fftBuf.data(), p.ir + s * block, n * sizeof (float));
            fft.fft (fftBuf.data(), d.re.data() + s * bins, d.im.data() + s * bins);
        }
        paths.push_back (std::move (d));
    }

    for (int o = 0; o < 2; ++o)
    {
        preRe[(size_t) o].assign (bins, 0.0f); preIm[(size_t) o].assign (bins, 0.0f);
        convRe[(size_t) o].assign (bins, 0.0f); convIm[(size_t) o].assign (bins, 0.0f);
        overlap[(size_t) o].assign (block, 0.0f);
    }
}

void MatrixStage::process (const float* const* src, float* outL, float* outR, size_t len, bool crossfeed)
{
    if (segCount == 0) return;
    float* out[2] = { outL, outR };

    for (size_t done = 0; done < len;)
    {
        const bool blockStart = fill == 0;
        const size_t n = std::min (len - done, block - fill);

        for (size_t s = 0; s < sources.size(); ++s)
        {
            auto& S = sources[s];
            if (src[s] != nullptr)
            {
                std::memcpy (S.input.data() + fill, src[s] + done, n * sizeof (float));
                S.filled = true;
            }
            S.live[current] = S.filled ? 1 : 0;
            if (S.filled)
            {
                std::memcpy (fftBuf.data(), S.input.data(), block * sizeof (float));
                std::fill (fftBuf.begin() + (long) block, fftBuf.end(), 0.0f);
                fft.fft (fftBuf.data(), S.re.data() + current * bins, S.im.data() + current * bins);
            }
        }

        if (blockStart)
        {
            preLive = {};
            for (int o = 0; o < 2; ++o)
            {
                std::fill (preRe[(size_t) o].begin(), preRe[(size_t) o].end(), 0.0f);
                std::fill (preIm[(size_t) o].begin(), preIm[(size_t) o].end(), 0.0f);
            }
            for (const auto& p : paths)
            {
                if (p.cross && ! crossfeed) continue;
                const auto& S = sources[(size_t) p.source];
                for (size_t i = 1; i < p.segs; ++i)
                {
                    const size_t a = (current + i) % segCount;
                    if (! S.live[a]) continue;
                    multiplyAdd (preRe[(size_t) p.output].data(), preIm[(size_t) p.output].data(),
                                 p.re.data() + i * bins, p.im.data() + i * bins,
                                 S.re.data() + a * bins, S.im.data() + a * bins, bins);
                    preLive[(size_t) p.output] = true;
                }
            }
        }

        std::array<bool, 2> live = preLive;
        for (int o = 0; o < 2; ++o)
        {
            convRe[(size_t) o] = preRe[(size_t) o];
            convIm[(size_t) o] = preIm[(size_t) o];
        }
        for (const auto& p : paths)
        {
            if (p.cross && ! crossfeed) continue;
            const auto& S = sources[(size_t) p.source];
            if (! S.live[current]) continue;
            multiplyAdd (convRe[(size_t) p.output].data(), convIm[(size_t) p.output].data(),
                         S.re.data() + current * bins, S.im.data() + current * bins, p.re.data(), p.im.data(), bins);
            live[(size_t) p.output] = true;
        }

        const bool blockEnd = fill + n == block;
        for (int o = 0; o < 2; ++o)
        {
            float* dst = out[o] + done;
            auto& ov = overlap[(size_t) o];
            if (live[(size_t) o])
            {
                fft.ifft (fftBuf.data(), convRe[(size_t) o].data(), convIm[(size_t) o].data());
                for (size_t i = 0; i < n; ++i)
                    dst[i] += fftBuf[fill + i] + ov[fill + i];
                if (blockEnd)
                {
                    std::memcpy (ov.data(), fftBuf.data() + block, block * sizeof (float));
                    overlapLive[(size_t) o] = true;
                }
            }
            else
            {
                if (overlapLive[(size_t) o])
                    for (size_t i = 0; i < n; ++i)
                        dst[i] += ov[fill + i];
                if (blockEnd && overlapLive[(size_t) o])
                {
                    std::fill (ov.begin(), ov.end(), 0.0f);
                    overlapLive[(size_t) o] = false;
                }
            }
        }

        fill += n;
        if (blockEnd)
        {
            for (auto& S : sources)
                if (S.filled)
                {
                    std::fill (S.input.begin(), S.input.end(), 0.0f);
                    S.filled = false;
                }
            fill = 0;
            current = current > 0 ? current - 1 : segCount - 1;
        }
        done += n;
    }
}

class WeaveConvolver::Worker : public juce::Thread
{
public:
    explicit Worker (WeaveConvolver& c) : juce::Thread ("WeaveConvolver"), owner (c) { startThread (Priority::high); }
    ~Worker() override
    {
        signalThreadShouldExit();
        notify();
        stopThread (1000);
    }
    void run() override
    {
        while (! threadShouldExit())
        {
            wait (-1);
            if (threadShouldExit()) return;
            owner.runTail();
            owner.bgDone.signal();
        }
    }

private:
    WeaveConvolver& owner;
};

WeaveConvolver::WeaveConvolver()
{
    bgDone.signal();
}

WeaveConvolver::~WeaveConvolver()
{
    waitIdle();
    worker = nullptr;
}

void WeaveConvolver::waitIdle()
{
    bgDone.wait();
}

void WeaveConvolver::reset()
{
    waitIdle();
    tails = 0;
    hb = tb = 0;
    head.reset();
    tail0.reset();
    tail.reset();
    gated = {};
    tailInput = {};
    bgInput = {};
    tailLive = {};
    bgLive = {};
    for (auto* v : { &out0, &pre0, &outT, &preT })
        for (auto& x : *v) x = {};
    hasTail0 = hasTail = false;
    tailFill = precalcPos = 0;
}

void WeaveConvolver::init (size_t headBlock, size_t tailBlock, const std::vector<const Response*>& list, bool trueStereo)
{
    reset();
    tails = (int) list.size();
    if (tails == 0) return;
    hb = nextPow2 (std::max<size_t> (1, headBlock));
    tb = nextPow2 (std::max (tailBlock, hb));
    const int numSources = 2 * tails;

    size_t longest = 0;
    for (const auto* r : list)
        for (const auto& c : *r)
            longest = std::max (longest, trimmedLength (c));

    auto pathsFor = [&] (size_t from, size_t to) {
        std::vector<MatrixStage::Path> v;
        for (int k = 0; k < tails; ++k)
        {
            const auto& r = *list[(size_t) k];
            const struct { int c, source, output; bool cross; } routes[] = {
                { 0, 2 * k, 0, false }, { 3, 2 * k + 1, 1, false }, { 1, 2 * k, 1, true }, { 2, 2 * k + 1, 0, true } };
            for (const auto& route : routes)
            {
                if (route.cross && ! trueStereo) continue;
                const auto& d = r[(size_t) route.c];
                const size_t len = std::min (trimmedLength (d), to);
                if (len <= from) continue;
                v.push_back ({ route.source, route.output, route.cross, d.data() + from, len - from });
            }
        }
        return v;
    };

    head.init (hb, numSources, pathsFor (0, tb));
    hasTail0 = longest > tb;
    hasTail = longest > 2 * tb;
    if (hasTail0) tail0.init (hb, numSources, pathsFor (tb, 2 * tb));
    if (hasTail) tail.init (tb, numSources, pathsFor (2 * tb, longest));

    gated.assign ((size_t) numSources, std::vector<float> (hb, 0.0f));
    sourcePtr.assign ((size_t) numSources, nullptr);
    tail0Ptr.assign ((size_t) numSources, nullptr);
    tailPtr.assign ((size_t) numSources, nullptr);
    if (hasTail0 || hasTail)
    {
        tailInput.assign ((size_t) numSources, std::vector<float> (tb, 0.0f));
        tailLive.assign ((size_t) numSources, std::vector<char> (tb / hb, 0));
    }
    for (int o = 0; o < 2; ++o)
    {
        out0[(size_t) o].assign (hasTail0 ? tb : 0, 0.0f);
        pre0[(size_t) o].assign (hasTail0 ? tb : 0, 0.0f);
        outT[(size_t) o].assign (hasTail ? tb : 0, 0.0f);
        preT[(size_t) o].assign (hasTail ? tb : 0, 0.0f);
    }
    if (hasTail)
    {
        bgInput.assign ((size_t) numSources, std::vector<float> (tb, 0.0f));
        bgLive.assign ((size_t) numSources, 0);
        if (worker == nullptr)
            worker = std::make_unique<Worker> (*this);
    }
}

void WeaveConvolver::runTail()
{
    for (size_t s = 0; s < bgInput.size(); ++s)
        tailPtr[s] = bgLive[s] ? bgInput[s].data() : nullptr;
    std::fill (outT[0].begin(), outT[0].end(), 0.0f);
    std::fill (outT[1].begin(), outT[1].end(), 0.0f);
    tail.process (tailPtr.data(), outT[0].data(), outT[1].data(), tb, bgCrossfeed);
}

void WeaveConvolver::process (const float* inL, const float* inR, const float* const* gains, float* outL, float* outR,
                             size_t n, bool crossfeed)
{
    std::fill (outL, outL + n, 0.0f);
    std::fill (outR, outR + n, 0.0f);
    if (tails == 0) return;
    const bool tailing = hasTail0 || hasTail;

    for (size_t done = 0; done < n;)
    {
        const size_t len = std::min (n - done, hb - (tailFill % hb));
        for (int k = 0; k < tails; ++k)
        {
            const float* g = gains[k];
            auto& gl = gated[(size_t) (2 * k)];
            auto& gr = gated[(size_t) (2 * k + 1)];
            if (g == nullptr)
            {
                sourcePtr[(size_t) (2 * k)] = sourcePtr[(size_t) (2 * k + 1)] = nullptr;
                continue;
            }
            for (size_t i = 0; i < len; ++i)
            {
                gl[i] = inL[done + i] * g[done + i];
                gr[i] = inR[done + i] * g[done + i];
            }
            sourcePtr[(size_t) (2 * k)] = gl.data();
            sourcePtr[(size_t) (2 * k + 1)] = gr.data();
        }

        head.process (sourcePtr.data(), outL + done, outR + done, len, crossfeed);
        if (! tailing)
        {
            done += len;
            continue;
        }

        for (int o = 0; o < 2; ++o)
        {
            float* dst = (o == 0 ? outL : outR) + done;
            if (hasTail0)
                for (size_t i = 0; i < len; ++i) dst[i] += pre0[(size_t) o][precalcPos + i];
            if (hasTail)
                for (size_t i = 0; i < len; ++i) dst[i] += preT[(size_t) o][precalcPos + i];
        }
        precalcPos += len;

        const size_t sub = tailFill / hb;
        for (size_t s = 0; s < sourcePtr.size(); ++s)
            if (sourcePtr[s] != nullptr)
            {
                std::memcpy (tailInput[s].data() + tailFill, sourcePtr[s], len * sizeof (float));
                tailLive[s][sub] = 1;
            }
        tailFill += len;

        if (hasTail0 && tailFill % hb == 0)
        {
            const size_t off = tailFill - hb;
            for (size_t s = 0; s < tail0Ptr.size(); ++s)
                tail0Ptr[s] = tailLive[s][sub] ? tailInput[s].data() + off : nullptr;
            std::fill (out0[0].begin() + (long) off, out0[0].begin() + (long) (off + hb), 0.0f);
            std::fill (out0[1].begin() + (long) off, out0[1].begin() + (long) (off + hb), 0.0f);
            tail0.process (tail0Ptr.data(), out0[0].data() + off, out0[1].data() + off, hb, crossfeed);
            if (tailFill == tb)
                for (int o = 0; o < 2; ++o) std::swap (pre0[(size_t) o], out0[(size_t) o]);
        }

        if (tailFill == tb)
        {
            if (hasTail)
            {
                bgDone.wait();
                for (int o = 0; o < 2; ++o) std::swap (preT[(size_t) o], outT[(size_t) o]);
                for (size_t s = 0; s < tailInput.size(); ++s)
                {
                    bool any = false;
                    for (char c : tailLive[s]) any = any || c;
                    bgLive[s] = any ? 1 : 0;
                    if (any) bgInput[s] = tailInput[s];
                }
                bgCrossfeed = crossfeed;
                bgDone.reset();
                worker->notify();
            }
            for (size_t s = 0; s < tailInput.size(); ++s)
            {
                bool any = false;
                for (char c : tailLive[s]) any = any || c;
                if (any)
                {
                    std::fill (tailInput[s].begin(), tailInput[s].end(), 0.0f);
                    std::fill (tailLive[s].begin(), tailLive[s].end(), 0);
                }
            }
            tailFill = 0;
            precalcPos = 0;
        }
        done += len;
    }
}
}
