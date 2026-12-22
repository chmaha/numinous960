// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <memory>
#include <mutex>
#include <vector>

namespace numinous
{
using Channels = std::array<std::vector<float>, 4>;

juce::uint32 crc32 (const void* data, size_t size, juce::uint32 start = 0);

struct PackHeader
{
    juce::uint32 dataSum = 0;
    int rate = 48000, takes = 8, programs = 0;
    juce::MemoryBlock bytes() const;
};

class VaporPack
{
public:
    static std::shared_ptr<VaporPack> open (const juce::File& file, juce::String& error);

    const PackHeader& getHeader() const { return header; }
    const juce::StringArray& programNames() const { return names; }
    juce::File getFile() const { return source; }

    bool read (int index, int take, Channels& head, Channels& tail, float& gainDb, juce::String& error);

    static juce::String check (const juce::File& file);

private:
    struct Stream { size_t at = 0, size = 0; };
    struct Entry { juce::MemoryBlock data; float gainDb = 0.0f; std::vector<Stream> streams; };
    std::shared_ptr<const Entry> load (int index, juce::String& error);

    juce::File source;
    PackHeader header;
    juce::StringArray names;
    std::vector<juce::int64> positions;
    std::mutex lock;
    std::shared_ptr<const Entry> recent;
    int recentIndex = -1;
};

class PackWriter
{
public:
    static juce::File unfinished (const juce::File& target) { return target.getSiblingFile (target.getFileName() + ".part"); }

    static bool canCarryOn (const juce::File& target, const PackHeader& header);
    juce::String open (const juce::File& target, const PackHeader& header);
    bool has (const juce::String& name) const { return names.contains (name); }
    int numPrograms() const { return names.size(); }
    juce::int64 size() const { return position; }
    bool add (const juce::String& name, const std::array<float, 3>& levels, const std::vector<Channels>& heads, const std::vector<Channels>& tails, int threads);
    juce::String finish();

private:
    bool block (const char* kind, const juce::MemoryBlock& content);

    juce::File target;
    PackHeader header;
    std::unique_ptr<juce::FileOutputStream> out;
    juce::int64 position = 0;
    juce::StringArray names;
    std::vector<juce::int64> positions;
};
}
