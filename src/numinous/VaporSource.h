// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "dsp/IRDesigner.h"
#include "vapor/vapor.h"
#include "VaporPack.h"

namespace numinous
{
using StopCheck = std::function<bool()>;

class VaporBank
{
public:
    static std::shared_ptr<VaporBank> open (const juce::File& data, const juce::File& pack, juce::String& error);

    juce::StringArray programNames() const;
    juce::uint32 seedOf (int index) const { return generator.program (index).seed; }
    std::shared_ptr<VaporPack> getPack() const;
    bool usePack (std::shared_ptr<VaporPack> finished);
    bool packIsOutdated() const { return outdated.load(); }
    juce::uint32 packSum (int programs) const;
    PackHeader packHeader (int programs) const;
    double programSeconds (int index) const;
    std::array<float, 3> levelsOf (int index) const;

    bool render (int index, int take, double hostRate, const StopCheck& stop,
                 Channels& head, Channels& tail, double& rate, juce::String& error);
    bool renderForPack (int index, int take, int rate, const StopCheck& stop, Channels& head, Channels& tail);
    void setPlaying() { playedAt = juce::Time::getMillisecondCounter(); }

    static int takesAtOnce();

private:
    enum class Order { First, Others, Pack };
    bool generate (int index, int take, int rate, int threads, Order order, const StopCheck& stop, vapor::Pair& made);

    vapor::Generator generator;
    juce::uint32 dataSum = 0;
    std::shared_ptr<VaporPack> pack;
    mutable std::mutex packLock;
    std::atomic<bool> outdated { false };
    std::atomic<juce::uint32> playedAt { 0 };
    std::mutex gate;
    std::condition_variable freed;
    int running = 0, packing = 0, urgent = 0, waiting = 0;
    bool urgentRunning = false;
};

class VaporTakes
{
public:
    ~VaporTakes() { cancel(); }

    void start (std::shared_ptr<VaporBank> bank, int index, std::shared_ptr<const concert7::SourceIR> first);
    void cancel();
    bool isFor (const concert7::SourceIR* source) const { return source != nullptr && first.get() == source; }
    bool finished() const { return first != nullptr && remaining.load (std::memory_order_acquire) == 0; }
    std::shared_ptr<concert7::SourceIR> result();

private:
    void join();

    std::shared_ptr<const concert7::SourceIR> first;
    std::vector<Channels> early, late;
    std::vector<std::thread> workers;
    std::atomic<int> next { 0 }, remaining { 0 };
    std::atomic<bool> stopping { false };
};
}
