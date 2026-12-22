// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "VaporSource.h"
#include "PresetTable.h"
#include <juce_audio_basics/juce_audio_basics.h>

using namespace juce;

namespace numinous
{
namespace
{
constexpr double kSetRate = 48000.0;
constexpr int64 kLargestFile = 256 << 20;
}

// ---- data file and pack

std::shared_ptr<VaporBank> VaporBank::open (const File& data, const File& packFile, String& error)
{
    auto bank = std::make_shared<VaporBank>();
    MemoryBlock content;
    if (data.getSize() > kLargestFile || ! data.loadFileAsData (content))
    {
        error = "Cannot read " + data.getFileName() + ".";
        return nullptr;
    }
    bool ok = false;
    try { ok = bank->generator.loadFile (content.getData(), content.getSize()) && bank->generator.size() > 0; }
    catch (const std::exception&) {}
    if (! ok)
    {
        error = data.getFileName() + " is damaged or made for another version of Numinous960.";
        return nullptr;
    }
    bool known = false;
    for (int i = 0; i < bank->generator.size(); ++i) known = known || bank->seedOf (i) == kDefaultPresetSeed;
    if (! known)
    {
        error = data.getFileName() + " holds another set. Numinous960 plays Vapor960.";
        return nullptr;
    }
    bank->dataSum = crc32 (content.getData(), content.getSize());
    if (packFile != File())
    {
        String problem;
        if (const auto found = VaporPack::open (packFile, problem)) bank->outdated = ! bank->usePack (found);
    }
    return bank;
}

StringArray VaporBank::programNames() const
{
    StringArray names;
    for (int i = 0; i < generator.size(); ++i) names.add (String::fromUTF8 (generator.program (i).name.c_str()));
    return names;
}

std::shared_ptr<VaporPack> VaporBank::getPack() const
{
    std::lock_guard<std::mutex> lk (packLock);
    return pack;
}

bool VaporBank::usePack (std::shared_ptr<VaporPack> finished)
{
    if (finished == nullptr || finished->getHeader().dataSum != packSum (generator.size())) return false;
    std::lock_guard<std::mutex> lk (packLock);
    pack = std::move (finished);
    outdated = false;
    return true;
}

PackHeader VaporBank::packHeader (int programs) const
{
    PackHeader header;
    header.programs = programs;
    header.takes = vapor::kTakes;
    header.dataSum = packSum (programs);
    return header;
}

uint32 VaporBank::packSum (int programs) const
{
    auto sum = dataSum;
    for (int i = 0; i < programs; ++i)
    {
        const auto& name = generator.program (i).name;
        sum = crc32 (name.data(), name.size(), sum);
    }
    return sum;
}

double VaporBank::programSeconds (int index) const
{
    const auto& p = generator.program (index);
    return vapor::Generator::headFrames (p, (int) kSetRate) / kSetRate + (double) p.tail.frames / p.tail.fs;
}

std::array<float, 3> VaporBank::levelsOf (int index) const
{
    const auto& p = generator.program (index);
    return { p.earlyDb, p.lateDb, p.masterDb };
}

// ---- one take

int VaporBank::takesAtOnce()
{
    return jlimit (1, 4, (int) std::thread::hardware_concurrency() / 2);
}

bool VaporBank::generate (int index, int take, int rate, int threads, Order order, const StopCheck& stop, vapor::Pair& made)
{
    auto& active = order == Order::Pack ? packing : running;
    auto free = [&] {
        if (order == Order::First) return ! urgentRunning;
        if (urgent > 0 || running + packing >= takesAtOnce()) return false;
        if (order == Order::Others) return true;
        const bool playing = Time::getMillisecondCounter() - playedAt.load() < 2000;
        return waiting == 0 && packing < (playing ? std::max (1, takesAtOnce() / 2) : takesAtOnce());
    };
    auto enter = [&] (int change) {
        if (order == Order::First) urgent += change;
        if (order == Order::Others) waiting += change;
    };
    {
        std::unique_lock<std::mutex> lk (gate);
        enter (1);
        while (! free())
        {
            if (stop && stop())
            {
                enter (-1);
                lk.unlock();
                freed.notify_all();
                return false;
            }
            freed.wait_for (lk, std::chrono::milliseconds (10));
        }
        if (order == Order::First) urgentRunning = true;
        else ++active;
        if (order == Order::Others) --waiting;
    }
    made = generator.render (index, take, rate, threads, -1, stop);
    {
        std::lock_guard<std::mutex> lk (gate);
        if (order == Order::First) { urgentRunning = false; --urgent; }
        else --active;
    }
    freed.notify_all();
    return made.head.frames > 0 && made.tail.frames > 0;
}

bool VaporBank::renderForPack (int index, int take, int rate, const StopCheck& stop, Channels& head, Channels& tail)
{
    vapor::Pair made;
    if (! generate (index, take, rate, 1, Order::Pack, stop, made)) return false;
    head = std::move (made.head.path);
    tail = std::move (made.tail.path);
    return true;
}

bool VaporBank::render (int index, int take, double hostRate, const StopCheck& stop,
                        Channels& head, Channels& tail, double& rate, String& error)
{
    float unit = 0.0f;
    if (const auto from = getPack(); from != nullptr && std::min (hostRate, kSetRate) <= from->getHeader().rate)
    {
        float gainDb = 0.0f;
        const int at = from->programNames().indexOf (String::fromUTF8 (generator.program (index).name.c_str()));
        String problem;
        if (at >= 0 && from->read (at, take, head, tail, gainDb, problem))
        {
            rate = from->getHeader().rate;
            unit = Decibels::decibelsToGain (gainDb, -200.0f);
        }
    }
    if (unit == 0.0f)
    {
        const bool first = take == 1;
        vapor::Pair made;
        if (! generate (index, take, roundToInt (std::min (hostRate, kSetRate)),
                        first ? jlimit (1, vapor::kPaths, (int) std::thread::hardware_concurrency()) : 1,
                        first ? Order::First : Order::Others, stop, made))
        {
            if (! (stop && stop())) error = "Could not generate " + String::fromUTF8 (generator.program (index).name.c_str()) + ".";
            return false;
        }
        head = std::move (made.head.path);
        tail = std::move (made.tail.path);
        rate = std::min (hostRate, kSetRate);
        unit = (float) (kSetRate / rate);
    }
    const auto& program = generator.program (index);
    const auto longest = (size_t) (concert7::kMaxIRSeconds * rate);
    auto finish = [&] (Channels& part, float partDb) {
        const float gain = unit * Decibels::decibelsToGain (program.masterDb + partDb, -200.0f);
        for (auto& c : part)
        {
            c.resize (std::min (c.size(), longest));
            for (auto& v : c) v *= gain;
        }
    };
    finish (head, program.earlyDb);
    finish (tail, program.lateDb);
    return true;
}

// ---- the other takes, in the background

void VaporTakes::start (std::shared_ptr<VaporBank> bank, int index, std::shared_ptr<const concert7::SourceIR> source)
{
    cancel();
    static constexpr int count = vapor::kTakes - 1;
    first = std::move (source);
    early.assign ((size_t) count, {});
    late.assign ((size_t) count, {});
    next = 0;
    remaining = count;
    stopping = false;
    for (int w = 0; w < VaporBank::takesAtOnce(); ++w)
        workers.emplace_back ([this, bank, index] {
            for (int i; (i = next++) < count;)
            {
                double rate = 0.0;
                auto& head = early[(size_t) i];
                auto& tail = late[(size_t) i];
                String error;
                const StopCheck stop = [this] { return stopping.load(); };
                if (bank->render (index, i + 2, first->sampleRate, stop, head, tail, rate, error)
                    && std::abs (rate - first->blockFileRate) < 0.5)
                {
                    if (! concert7::prepareSourceTake (head, *first, stop) || ! concert7::prepareSourceTake (tail, *first, stop)) return;
                }
                else if (stopping) return;
                else head[0].clear();
                remaining.fetch_sub (1, std::memory_order_release);
            }
        });
}

void VaporTakes::join()
{
    for (auto& w : workers) w.join();
    workers.clear();
}

void VaporTakes::cancel()
{
    stopping = true;
    join();
    first.reset();
    early.clear();
    late.clear();
}

std::shared_ptr<concert7::SourceIR> VaporTakes::result()
{
    if (! finished()) return nullptr;
    join();
    auto full = std::make_shared<concert7::SourceIR> (*first);
    for (size_t i = 0; i < early.size(); ++i)
        if (! early[i][0].empty())
        {
            full->earlyTakes.push_back (std::move (early[i]));
            full->lateTakes.push_back (std::move (late[i]));
        }
    full->takesLoaded = true;
    cancel();
    return full;
}
}
