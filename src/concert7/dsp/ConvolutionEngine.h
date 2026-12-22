// Concert7 - open source true stereo convolution reverb
// Copyright (C) 2026 pschopen, GPL-3.0-or-later

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <functional>
#include <vector>
#include <memory>
#include "Convolver.h"
#include "IRDesigner.h"
#include "numinous/WeaveConvolver.h"

namespace concert7
{
/** Output of the convolution, one stereo pair per stream: the response (only its early part when the late
    reverb is split off, see BuiltIR::late), the late reverb and its variant. Streams the response does not
    have come out silent. */
struct WetStreams
{
    static constexpr int kNumStreams = 3;   // main, late, variant
    std::array<float*, 2 * kNumStreams> ch {};

    float* l (int stream) const { return ch[(size_t) (2 * stream)]; }
    float* r (int stream) const { return ch[(size_t) (2 * stream + 1)]; }
    WetStreams operator+ (int offset) const
    {
        WetStreams s;
        for (size_t i = 0; i < ch.size(); ++i) s.ch[i] = ch[i] + offset;
        return s;
    }
};

/** Where the convolution is in the sequence of the takes (BuiltIR::earlyTakes, lateTakes): position in takes at the
    first sample (take 0 at 0, take 1 at 1 ...; between them it fades), and its step per sample. */
struct TakeClock
{
    double position = 0.0;
    double increment = 0.0;
};

/** fast: an equal-gain cos^2 / sin^2 fade over the whole period of
    48 blocks of 512 samples of the host rate (0.512 s at 48 kHz, 0.256 s at 96 kHz; gains sum to 1, so with the takes as strands
    every instant is a mix of two captures), the next take drawn from all of them, the current one included.
    Otherwise Numinous960's own: equal power cos / sin at rate, never the same take twice. rate is in periods per second
    either way (fastRate for fast). */
struct WeaveControl
{
    static constexpr double kFastPeriodSamples = 48.0 * 512.0;
    static double fastRate (double hostRate) { return hostRate / kFastPeriodSamples; }
    double rate = 1.0;
    bool fast = false;
};

struct WeaveClock
{
    static constexpr int kTails = 9;
    double phase = 0.0;
    juce::int64 period = 0;
    int current = 1, next = 2;
    bool fast = false;    // WeaveControl::fast: equal gain, the next take may repeat
    void advance (double periods);
    static int step (juce::int64 period, bool repeats);
};

/** Four zero latency partitioned convolvers forming a true stereo reverb, per stream of the response. */
class TrueStereoConvolver
{
public:
    TrueStereoConvolver();

    /** Not real-time safe: allocates. Must not run while the audio thread uses this object. */
    void load (std::shared_ptr<const BuiltIR> ir, size_t headBlock, size_t tailBlock);
    void unload();

    static constexpr int kScratchPerSample = 10;

    /** Real-time safe. scratch must hold kScratchPerSample * numSamples floats. With takes, the early part and the
        late reverb come out as the mix of their takes at clock (take 0 without a clock; all takes are convolved). */
    void process (const float* inL, const float* inR, const WetStreams& out, int numSamples,
                  bool crossfeed, float* scratch, const TakeClock* clock = nullptr, const float* const* weaveGains = nullptr);

    bool isLoaded() const { return loaded; }
    bool isTrueStereo() const { return trueStereo; }
    bool hasTakes() const { return numEarlyTakes > 0 || numLateTakes > 0; }
    bool hasStrands() const { return woven[0] || woven[1]; }
    std::shared_ptr<const BuiltIR> getIR() const { return ir; }

private:
    using Set = std::array<std::unique_ptr<Convolver>, 4>;
    void loadSet (Set& set, const std::array<std::vector<float>, 4>& data, size_t headBlock, size_t tailBlock);
    void processSet (Set& set, const float* inL, const float* inR, float* outL, float* outR, int n,
                     bool crossfeed, float* scratch);
    /** Convolves the other takes and mixes them with take 0 (in outL / outR) at clock. */
    void processTakes (std::vector<Set>& takes, int numTakes, const std::vector<float>& rho, const float* inL,
                       const float* inR, float* outL, float* outR, int n, bool crossfeed, float* scratch,
                       const TakeClock* clock);

    std::array<Set, WetStreams::kNumStreams> sets;   // late and variant are created when first needed
    std::array<bool, WetStreams::kNumStreams> used {};
    // the other takes (BuiltIR::earlyTakes, lateTakes): the first numEarlyTakes / numLateTakes sets are in use, the
    // others are kept for the next response (every convolver has a thread of its own)
    std::vector<Set> earlyTakes, lateTakes;
    int numEarlyTakes = 0, numLateTakes = 0;
    std::vector<float> earlyRho, lateRho;
    std::array<std::unique_ptr<numinous::WeaveConvolver>, 2> weaves;   // ch and late with their strands
    std::array<bool, 2> woven {};
    std::shared_ptr<const BuiltIR> ir;
    bool loaded = false;
    bool trueStereo = false;
};

/**
    Owns an active and a pending convolver. A background thread loads a new IR into
    the pending convolver and warms it up with the most recent input (kept in a
    ring buffer) so that the new reverb tail is already "ringing". The audio thread
    then crossfades from the active to the pending convolver.

    Threading: prepare()/process() are called from the audio side (prepare never
    concurrently with process). loadIR() is called from a single worker thread.
*/
class ConvolutionEngine
{
public:
    ConvolutionEngine();
    ~ConvolutionEngine();

    /** headBlockSize 0: chosen from the block size. Fixed blocks of a larger size (low CPU) use less CPU. */
    void prepare (double sampleRate, int maxBlockSize, int headBlockSize = 0);

    /** Worker thread: blocks until the engine can take a new IR (or timeout).
        Returns false if it gave up (e.g. shouldAbort returned true). */
    bool loadIR (std::shared_ptr<const BuiltIR> ir, const std::function<bool()>& shouldAbort);

    /** Audio thread. Inputs may alias each other. Outputs are overwritten. takesPerSecond: how fast the convolution
        moves through the takes of a response that has them (0: it stays). */
    void process (const float* inL, const float* inR, const WetStreams& out, int numSamples, bool crossfeed,
                  double takesPerSecond = 0.0, const WeaveControl& weave = {});

    /** Audio thread: n samples of silent input, without convolving. The convolvers hold only silence by
        then (the input was silent for longer than the response), so they simply pause. Returns false while a
        new response is being handed over: then the samples must be processed. */
    bool skipSilence (int n);

    void releaseRetired();

    /** Audio thread. The streams summed without modulation: the whole response (variants are left out). */
    void process (const float* inL, const float* inR, float* outL, float* outR, int numSamples, bool crossfeed);

    std::shared_ptr<const BuiltIR> getActiveIR() const;
    bool isCrossfading() const { return state.load() == Fading; }
    bool isIdle() const { return state.load() == Idle; }
    /** True when a new IR is ready for, or being crossfaded by, the audio thread. */
    bool hasHandover() const { const int s = state.load(); return s == Ready || s == Fading; }
    bool isFading() const { return state.load() == Fading; }
    int getCrossfadeSamples() const { return crossfadeLength; }

    static constexpr double kCrossfadeSeconds = 0.08;
    static constexpr double kHistorySeconds   = 8.0;
    static constexpr double kWarmupSeconds    = 3.0;
    static constexpr double kTakeCycle        = 840.0;  // the position in the takes wraps here (any number of takes up to 8 divides it)

private:
    enum State { Idle, Preparing, Ready, Fading };

    struct FeedBuffers
    {
        void resize (int n)
        {
            l.assign ((size_t) n, 0.0f);
            r = l;
            sc.assign ((size_t) n * TrueStereoConvolver::kScratchPerSample, 0.0f);
            out.assign ((size_t) n * 2 * WetStreams::kNumStreams, 0.0f);
            for (size_t i = 0; i < streams.ch.size(); ++i)
                streams.ch[i] = out.data() + i * (size_t) n;
            gain.assign ((size_t) n * WeaveClock::kTails, 0.0f);
        }
        std::vector<float> l, r, sc, out, gain;
        WetStreams streams;
        std::array<const float*, WeaveClock::kTails> gains {};
    };
    void feedHistory (TrueStereoConvolver& c, juce::int64 from, juce::int64 to, bool crossfeed, FeedBuffers& buf,
                      WeaveClock& clock);
    static void fillGains (WeaveClock& clock, double increment, int n, FeedBuffers& buf);

    struct ClockShot
    {
        juce::int64 at = 0;
        WeaveClock clock;
        double increment = 0.0;
    };

    std::unique_ptr<TrueStereoConvolver> active, pending;
    std::atomic<int> state { Idle };
    std::atomic<bool> lastCrossfeed { true };
    std::atomic<bool> retired { false };

    // input history for warming up the pending convolver
    juce::AudioBuffer<float> history;
    std::atomic<juce::int64> written { 0 };
    juce::int64 pendingFedUpTo = 0;

    std::vector<float> scratch;
    FeedBuffers crossfade;  // output of the pending convolver while fading (audio thread)
    FeedBuffers summed;     // streams for the summing process() (audio thread)
    FeedBuffers audioFeed;  // used by the audio thread only
    double sampleRate = 44100.0;
    int maxBlock = 512;
    size_t headBlock = 256, tailBlock = 8192;
    int crossfadeLength = 1, crossfadePos = 0;
    double takePosition = 0.0;  // in the sequence of the takes, shared by both convolvers (audio thread)
    WeaveClock weaveClock, pendingClock;
    double weaveIncrement = 0.0;
    FeedBuffers weaveFeed;
    mutable juce::SpinLock clockLock;
    ClockShot clockShot;

    mutable juce::SpinLock irLock;
    std::shared_ptr<const BuiltIR> activeIR;
    std::shared_ptr<const BuiltIR> pendingIR;
};
} // namespace concert7
