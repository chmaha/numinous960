// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "VaporPack.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>

using namespace juce;

namespace numinous
{
namespace
{
constexpr char kMagic[] = "IRPACK01";
constexpr int kBlockHead = 16, kFoot = 16;
constexpr int64 kLargestBlock = (int64) 1 << 30;
constexpr double kPeak = 0.966;

struct Block { String kind; MemoryBlock content; bool ok = false; };

Block readBlock (InputStream& in, int64 left)
{
    Block b;
    char kind[5] {};
    if (left < kBlockHead || in.read (kind, 4) != 4) return b;
    b.kind = kind;
    const auto length = in.readInt64();
    const auto sum = (uint32) in.readInt();
    if (length < 0 || length > left - kBlockHead || length > kLargestBlock) return b;
    b.content.setSize ((size_t) length);
    if (in.read (b.content.getData(), (int) length) != (int) length) return b;
    b.ok = crc32 (b.content.getData(), b.content.getSize()) == sum;
    return b;
}

void writeText (OutputStream& out, const String& s)
{
    out.writeShort ((short) s.getNumBytesAsUTF8());
    out.write (s.toRawUTF8(), s.getNumBytesAsUTF8());
}

String readText (InputStream& in)
{
    MemoryBlock text;
    const int n = (uint16) in.readShort();
    in.readIntoMemoryBlock (text, n);
    return text.toString();
}

bool readMagic (InputStream& in)
{
    char magic[8] {};
    return in.read (magic, 8) == 8 && std::memcmp (magic, kMagic, 8) == 0;
}

bool readHeader (const MemoryBlock& content, PackHeader& h)
{
    MemoryInputStream in (content, false);
    h.dataSum = (uint32) in.readInt();
    const int codec = (uint8) in.readByte();
    h.rate = in.readInt();
    h.takes = (uint8) in.readByte();
    const int channels = (uint8) in.readByte();
    h.programs = (uint16) in.readShort();
    return content.getSize() == 13 && codec == 1 && channels == 4 && h.rate >= 8000 && h.rate <= 384000 && h.takes > 0 && h.programs > 0;
}

MemoryBlock encode (const Channels& channels, int rate, double gain)
{
    MemoryBlock made;
    const int frames = (int) channels[0].size();
    std::array<std::vector<int>, 4> pcm;
    for (size_t c = 0; c < 4; ++c)
    {
        pcm[c].resize ((size_t) frames);
        for (size_t i = 0; i < pcm[c].size(); ++i)
            pcm[c][i] = (int) jlimit (-8388608.0, 8388607.0, std::nearbyint ((double) channels[c][i] * gain * 8388607.0)) * 256;
    }
    const int* pointers[] = { pcm[0].data(), pcm[1].data(), pcm[2].data(), pcm[3].data(), nullptr };
    FlacAudioFormat flac;
    std::unique_ptr<OutputStream> stream = std::make_unique<MemoryOutputStream> (made, false);
    auto writer = flac.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (4)
                                                          .withBitsPerSample (24).withQualityOptionIndex (8));
    if (writer == nullptr) return {};
    const bool ok = writer->write (pointers, frames);
    writer.reset();
    return ok ? made : MemoryBlock();
}

bool decode (const void* data, size_t size, Channels& channels)
{
    FlacAudioFormat flac;
    std::unique_ptr<AudioFormatReader> reader (flac.createReaderFor (new MemoryInputStream (data, size, false), true));
    if (reader == nullptr || reader->numChannels != 4 || reader->lengthInSamples <= 0 || reader->lengthInSamples > (int64) (60.0 * reader->sampleRate)) return false;
    for (auto& c : channels) c.resize ((size_t) reader->lengthInSamples);
    float* pointers[] = { channels[0].data(), channels[1].data(), channels[2].data(), channels[3].data() };
    return reader->read (pointers, 4, 0, (int) reader->lengthInSamples);
}
}

uint32 crc32 (const void* data, size_t size, uint32 c)
{
    static const auto table = [] {
        std::array<uint32, 256> t {};
        for (uint32 i = 0; i < 256; ++i)
        {
            uint32 v = i;
            for (int b = 0; b < 8; ++b) v = (v >> 1) ^ ((v & 1) != 0 ? 0xedb88320u : 0u);
            t[i] = v;
        }
        return t;
    }();
    const auto* p = static_cast<const uint8*> (data);
    c = ~c;
    for (size_t i = 0; i < size; ++i) c = table[(c ^ p[i]) & 255] ^ (c >> 8);
    return ~c;
}

MemoryBlock PackHeader::bytes() const
{
    MemoryOutputStream out;
    out.writeInt ((int) dataSum);
    out.writeByte (1);
    out.writeInt (rate);
    out.writeByte ((char) takes);
    out.writeByte (4);
    out.writeShort ((short) programs);
    return out.getMemoryBlock();
}

// ---- reading

std::shared_ptr<VaporPack> VaporPack::open (const File& file, String& error)
{
    const auto fail = [&] (const String& why) { error = file.getFileName() + " " + why; return nullptr; };
    FileInputStream in (file);
    if (in.failedToOpen()) return fail ("cannot be read.");
    const String damaged = "is damaged or incomplete.";
    const int64 size = in.getTotalLength();
    auto pack = std::make_shared<VaporPack>();
    pack->source = file;
    if (size < 8 + kBlockHead + kFoot || ! readMagic (in)) return fail ("is not a Vapor IR pack.");
    const auto head = readBlock (in, size - 8 - kFoot);
    if (! head.ok || head.kind != "HEAD") return fail (damaged);
    if (! readHeader (head.content, pack->header)) return fail ("was made for another version of Numinous960.");
    in.setPosition (size - kFoot);
    const auto at = in.readInt64();
    if (! readMagic (in) || at < 8 || at > size - kFoot - kBlockHead || ! in.setPosition (at)) return fail (damaged);
    const auto index = readBlock (in, size - kFoot - at);
    if (! index.ok || index.kind != "INDX") return fail (damaged);
    MemoryInputStream list (index.content, false);
    while (! list.isExhausted())
    {
        const auto where = list.readInt64();
        if (where < 8 || where > at - kBlockHead) return fail (damaged);
        pack->positions.push_back (where);
        pack->names.add (readText (list));
    }
    if (pack->names.size() != pack->header.programs) return fail (damaged);
    return pack;
}

std::shared_ptr<const VaporPack::Entry> VaporPack::load (int index, String& error)
{
    std::lock_guard<std::mutex> lk (lock);
    if (recent != nullptr && recentIndex == index) return recent;
    const auto fail = [&] { error = source.getFileName() + " is damaged at " + names[index] + "."; return nullptr; };
    if (! isPositiveAndBelow (index, names.size())) return fail();
    FileInputStream in (source);
    if (in.failedToOpen())
    {
        error = source.getFileName() + " can no longer be read.";
        return nullptr;
    }
    in.setPosition (positions[(size_t) index]);
    auto b = readBlock (in, in.getTotalLength() - positions[(size_t) index]);
    if (! b.ok || b.kind != "PROG") return fail();
    auto entry = std::make_shared<Entry>();
    entry->data = std::move (b.content);
    MemoryInputStream list (entry->data, false);
    if (readText (list) != names[index]) return fail();
    entry->gainDb = list.readFloat();
    list.skipNextBytes (12);
    for (int i = 0; i < 2 * header.takes; ++i)
    {
        list.readInt();
        const auto length = (int64) (uint32) list.readInt();
        if (length == 0 || length > list.getNumBytesRemaining()) return fail();
        entry->streams.push_back ({ (size_t) list.getPosition(), (size_t) length });
        list.skipNextBytes (length);
    }
    recent = entry;
    recentIndex = index;
    return recent;
}

bool VaporPack::read (int index, int take, Channels& head, Channels& tail, float& gainDb, String& error)
{
    if (take < 1 || take > header.takes) return false;
    const auto entry = load (index, error);
    if (entry == nullptr) return false;
    gainDb = entry->gainDb;
    const auto* data = static_cast<const char*> (entry->data.getData());
    const auto& h = entry->streams[(size_t) (2 * take - 2)];
    const auto& t = entry->streams[(size_t) (2 * take - 1)];
    if (decode (data + h.at, h.size, head) && decode (data + t.at, t.size, tail)) return true;
    error = source.getFileName() + " is damaged at " + names[index] + ".";
    return false;
}

String VaporPack::check (const File& file)
{
    String error;
    const auto pack = open (file, error);
    if (pack == nullptr) return error;
    for (int i = 0; i < pack->names.size(); ++i)
        if (pack->load (i, error) == nullptr) return error;
    return {};
}

// ---- writing

bool PackWriter::canCarryOn (const File& target, const PackHeader& header)
{
    FileInputStream in (unfinished (target));
    if (! in.openedOk() || ! readMagic (in)) return false;
    const auto head = readBlock (in, in.getTotalLength() - 8);
    return head.ok && head.kind == "HEAD" && head.content == header.bytes();
}

String PackWriter::open (const File& to, const PackHeader& wanted)
{
    target = to;
    header = wanted;
    names.clear();
    positions.clear();
    position = 0;
    const auto part = unfinished (target);
    const String cannot = "Cannot write to " + part.getParentDirectory().getFullPathName() + ".";
    if (! part.getParentDirectory().createDirectory()) return cannot;
    if (part.existsAsFile())
    {
        FileInputStream in (part);
        const int64 size = in.getTotalLength();
        if (in.openedOk() && readMagic (in))
            if (const auto head = readBlock (in, size - 8); head.ok && head.kind == "HEAD" && head.content == header.bytes())
            {
                position = in.getPosition();
                for (;;)
                {
                    const auto b = readBlock (in, size - position);
                    if (! b.ok || b.kind != "PROG") break;
                    MemoryInputStream list (b.content, false);
                    names.add (readText (list));
                    positions.push_back (position);
                    position += kBlockHead + (int64) b.content.getSize();
                }
            }
    }
    if (position == 0) part.deleteFile();
    out = std::make_unique<FileOutputStream> (part);
    if (out->failedToOpen()) return cannot;
    if (position > 0)
    {
        if (! out->setPosition (position) || out->truncate().failed()) return cannot;
        return {};
    }
    out->write (kMagic, 8);
    position = 8;
    return block ("HEAD", header.bytes()) ? String() : cannot;
}

bool PackWriter::block (const char* kind, const MemoryBlock& content)
{
    const bool ok = out->write (kind, 4) && out->writeInt64 ((int64) content.getSize())
                    && out->writeInt ((int) crc32 (content.getData(), content.getSize())) && out->write (content.getData(), content.getSize());
    out->flush();
    position += kBlockHead + (int64) content.getSize();
    return ok && out->getStatus().wasOk();
}

bool PackWriter::add (const String& name, const std::array<float, 3>& levels, const std::vector<Channels>& heads, const std::vector<Channels>& tails, int threads)
{
    float peak = 1.0e-9f;
    for (auto* group : { &heads, &tails })
        for (const auto& take : *group)
            for (const auto& c : take)
                for (float v : c) peak = std::max (peak, std::abs (v));
    const double trim = std::min (1.0, kPeak / peak);
    const int count = 2 * (int) heads.size();
    std::vector<MemoryBlock> streams ((size_t) count);
    std::atomic<int> next { 0 };
    auto work = [&] {
        for (int i; (i = next++) < count;)
            streams[(size_t) i] = encode ((i % 2 == 0 ? heads : tails)[(size_t) i / 2], header.rate, trim);
    };
    std::vector<std::thread> pool;
    for (int i = 1; i < threads; ++i) pool.emplace_back (work);
    work();
    for (auto& t : pool) t.join();

    MemoryOutputStream entry;
    writeText (entry, name);
    entry.writeFloat ((float) (20.0 * std::log10 (48000.0 / header.rate / trim)));
    for (float v : levels) entry.writeFloat (v);
    for (int i = 0; i < count; ++i)
    {
        const auto& s = streams[(size_t) i];
        if (s.isEmpty()) return false;
        entry.writeInt ((int) (i % 2 == 0 ? heads : tails)[(size_t) i / 2][0].size());
        entry.writeInt ((int) s.getSize());
        entry << s;
    }
    const auto at = position;
    if (! block ("PROG", entry.getMemoryBlock())) return false;
    names.add (name);
    positions.push_back (at);
    return true;
}

String PackWriter::finish()
{
    MemoryOutputStream list;
    for (int i = 0; i < names.size(); ++i)
    {
        list.writeInt64 (positions[(size_t) i]);
        writeText (list, names[i]);
    }
    const auto at = position;
    const bool ok = block ("INDX", list.getMemoryBlock()) && out->writeInt64 (at) && out->write (kMagic, 8);
    out->flush();
    const bool written = ok && out->getStatus().wasOk();
    out.reset();
    const auto part = unfinished (target);
    if (! written) return "Writing the IR pack failed. Is the disk full?";
    if (const auto problem = VaporPack::check (part); problem.isNotEmpty())
    {
        part.deleteFile();
        return "The finished IR pack did not pass its check. Please build it again.";
    }
    return part.moveFileTo (target) ? String() : "Cannot write " + target.getFullPathName() + ".";
}
}
