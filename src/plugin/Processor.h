// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later
// Processor adapted from Concert7 (pschopen, GPL-3.0-or-later)

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include "Params.h"
#include "Shared.h"
#include "dsp/ConvolutionEngine.h"
#include "dsp/Halfband.h"
#include "dsp/IRDesigner.h"
#include "dsp/PostProcessing.h"
#include "numinous/Ducker.h"
#include "numinous/Motion.h"
#include "numinous/Post.h"
#include "numinous/Surround.h"

namespace numinous
{
class NuminousProcessor : public juce::AudioProcessor,
                         public juce::ChangeBroadcaster,
                         private juce::AudioProcessorValueTreeState::Listener,
                         private juce::AsyncUpdater
{
public:
    NuminousProcessor();
    ~NuminousProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return kPluginName; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    Shared& getShared() { return *shared; }

    void selectPreset (const juce::String& programId, bool userAction);
    const Library& library() const { return shared->getLibrary(); }
    void selectPresetByOffset (int delta);
    juce::String getPresetId() const;

    struct Status
    {
        juce::String presetName, category;
        int number = 0;
        juce::String message;
        bool loading = false;
        bool hasIR = false;
        float nativeRT = 0.0f;
        int fileRate = 0;
        bool lowCpu = false, halfRate = false;
    };
    Status getStatus() const;
    std::shared_ptr<const concert7::BuiltIR> getCurrentIR() const { return planes.empty() ? nullptr : planes.front()->engine.getActiveIR(); }

    concert7::PeakMeter inMeterL, inMeterR, outMeterL, outMeterR, earlyMeter, lateMeter, vlfMeter;
    std::array<concert7::PeakMeter, kNumRows> inRowMeter, outRowMeter;
    std::atomic<int> outputChannels { 2 }, rowMask { 0 };
    std::atomic<float> vlfShare { 1.0f };
    int numPlanes() const { return (int) planes.size(); }
    float takeDuckReductionDb() { return ducker.takeReductionDb(); }
    void setMetersShown (bool shown);

    juce::String savePreset (const juce::File& file);
    juce::String loadPreset (const juce::File& file);
    static juce::File presetFolder();
    static constexpr const char* kPresetExtension = ".numinous960";

    static constexpr int kLowCpuBlock = 4096;
    bool isLowCpu() const { return lowCpu.load(); }
    void setLowCpu (bool on);
    static constexpr int kLargeBlock = 2048;
    int getLargeBlock() const { return largeBlock.load(); }
    void setLargeBlock (int samples);
    bool isLargeBlocks() const { return largeBlock.load() > 0; }
    bool isWeaveFast() const { return weaveFast.load(); }
    void setWeaveFast (bool on) { weaveFast = on; }
    int getChunkSize() const { return chunkSize.load(); }
    void setWeaveForChecks (bool on);
    static inline std::atomic<bool> motionForChecks { true };
    bool isUnderSampling() const { return underSampling.load(); }
    void setUnderSampling (bool on);

    bool waitUntilIdle (int timeoutMs);

    float getEffectivePredelayMs() const;
    float getEffectiveDelayMs() const;

    float getVlfTime() const;

    float factoryValue (const juce::String& paramID) const;

private:
    class Builder;
    friend class Builder;

    void parameterChanged (const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    struct Plane
    {
        concert7::ConvolutionEngine engine;
        Post post;
        TailMotion motion;
        juce::AudioBuffer<float> wet, wetLate, send, delayed;
        juce::AudioBuffer<float> halfSend, halfWet, chunkIn, chunkOut;
        std::array<concert7::HalfbandDecimator, 2> decimators;
        std::array<concert7::HalfbandInterpolator, 2 * concert7::WetStreams::kNumStreams> interpolators;
        juce::int64 silentSamples = 0;
        int delayPos = 0;
        double trim = 1.0, width = 1.0;
        std::shared_ptr<const concert7::BuiltIR> derivedFrom, derived;
        concert7::WetStreams streams();
    };

    void convolve (Plane& plane, const float* inL, const float* inR, const concert7::WetStreams& out, int n, bool crossfeed);
    void configurePlanes (int block, int convBlock, int chunk, bool half);
    void ensureCapacity (int n);
    bool loadPlanes (const std::shared_ptr<const concert7::BuiltIR>& built);
    void requestRebuild();
    void resetParameters();
    void applyFactorySettings (const juce::String& programId, concert7::GroupMask keep);
    void applyParameters (const juce::ValueTree& tree, concert7::GroupMask keep, bool skipDecay);
    void applyStateTree (juce::ValueTree tree);
    juce::ValueTree currentState();
    void updateLateLayout();
    DuckSettings readDuckSettings() const;
    void buildNow();
    bool otherTakesReady();
    concert7::DesignParams readDesignParams() const;
    bool lateSplitWanted() const;
    std::atomic<int> requestedLateSplit { -1 }, metersShown { 0 };
    PostSettings readPostSettings() const;
    bool lateDuckActive() const;
    MotionSettings readMotionSettings() const;
    float motionDepth() const { return motionForChecks.load() ? param (SkyID::motionDepth) * 0.01f : 0.0f; }
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    juce::SharedResourcePointer<Shared> shared;
    juce::AudioProcessorValueTreeState apvts;

    Ducker ducker;
    SurroundLayout lay;
    std::vector<std::unique_ptr<Plane>> planes;
    std::vector<SurroundEdge> edges;
    int edgeMode = -1, edgeFlags = -1;
    std::vector<std::vector<float>> hist;
    int histPos = 0, histMask = 0;
    juce::AudioBuffer<float> inBuf, dryOut, wetSum, keyBuf, duckGain;
    int capacity = 0;
    juce::SmoothedValue<float> dryGainSmooth, wetGainSmooth, gainSmooth;

    std::atomic<bool> lowCpu { false }, underSampling { false }, modesChanged { false }, weaveAllowed { true };
    std::atomic<bool> lowCpuActive { false }, underSamplingActive { false }, convolutionPaused { false };
    std::atomic<double> convolutionRate { 0.0 };
    int hostBlockSize = 512;
    juce::AudioBuffer<float> delayLine;
    int chunkPos = 0;
    std::atomic<bool> weaveFast { false };
    std::atomic<int> largeBlock { 0 }, chunkSize { 0 };
    std::atomic<juce::int64> silenceLimit { std::numeric_limits<juce::int64>::max() };
    static constexpr float kSilence = 1.0e-5f;

    std::atomic<double> currentSampleRate { 0.0 };
    std::atomic<double> bpm { 120.0 };
    std::atomic<bool> prepared { false };

    std::unique_ptr<Builder> builder;
    std::mutex buildMutex;
    std::atomic<bool> abortBuild { false };
    std::atomic<bool> rebuildRequested { false };
    std::atomic<bool> building { false };
    static constexpr double kSettleMs = 150.0;
    std::atomic<double> lastRequestMs { 0.0 };
    std::atomic<bool> upgradePending { false };
    std::atomic<bool> waitingForData { false }, dataArrived { false };
    std::atomic<bool> pendingDefaults { false };
    void startPrograms();
    void syncProgramParameters();
    void applyProgramParameters();
    std::atomic<int> syncingProgram { 0 };
    std::atomic<bool> programAutomationPending { false };

    mutable juce::CriticalSection statusLock;
    juce::String presetId;
    Status status;
    std::shared_ptr<concert7::SourceIR> source, patternSource;
    const Program* sourceProgram = nullptr;
    VaporTakes vaporTakes;
    std::atomic<bool> interimBuild { false };
    struct RecentBuild
    {
        juce::String sourceId, patternId;
        double rate = 0.0;
        concert7::DesignParams params;
        std::shared_ptr<const concert7::BuiltIR> ir;
    };
    std::vector<std::shared_ptr<concert7::SourceIR>> recentSources;
    std::vector<RecentBuild> recentBuilds;
    static constexpr size_t kRecentSources = 3, kRecentBuilds = 2;
    concert7::DesignParams lastBuiltParams;
    juce::String lastBuiltSource, lastBuiltPattern;
    double lastBuiltRate = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NuminousProcessor)
};
}
