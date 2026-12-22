// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include "VaporSource.h"

namespace numinous
{
class PackBuilder : private juce::Thread
{
public:
    enum class Phase { Idle, Building, Checking, Stopped, Done, Failed };

    PackBuilder() : Thread ("Numinous960 IR pack") {}
    ~PackBuilder() override { stopThread (20000); }

    void start (std::shared_ptr<VaporBank> bank, const juce::File& target, int limit = 0);
    void setPlaying() { if (auto* b = active.load()) b->setPlaying(); }
    void stop() { signalThreadShouldExit(); }
    bool isBusy() const { return isThreadRunning(); }

    Phase getPhase() const { return phase.load(); }
    int getDone() const { return done.load(); }
    int getTotal() const { return total.load(); }
    juce::int64 getSize() const { return size.load(); }
    int getSecondsLeft() const { return secondsLeft.load(); }
    juce::String getMessage() const;

    static constexpr juce::int64 kPackBytes = 520000000;

private:
    void run() override;
    void finish (Phase to, const juce::String& text);

    std::shared_ptr<VaporBank> bank;
    std::atomic<VaporBank*> active { nullptr };
    juce::File target;
    int limit = 0;
    std::atomic<Phase> phase { Phase::Idle };
    std::atomic<int> done { 0 }, total { 0 }, secondsLeft { -1 };
    std::atomic<juce::int64> size { 0 };
    juce::String message;
    juce::CriticalSection lock;
};
}
