// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Library.h"
#include "PresetTable.h"
#include <chrono>
#include <thread>

using namespace juce;

namespace numinous
{
String Library::idOf (uint32 seed)
{
    return "V960/" + String::toHexString ((int) seed).paddedLeft ('0', 8);
}

void Library::use (std::shared_ptr<VaporBank> bank)
{
    programs.clear();
    const auto names = bank->programNames();
    for (int i = 0; i < names.size(); ++i)
    {
        const auto title = names[i].fromFirstOccurrenceOf ("/", false, false);
        Program p;
        p.seed = bank->seedOf (i);
        p.id = idOf (p.seed);
        p.category = names[i].upToFirstOccurrenceOf ("/", false, false);
        p.number = title.getIntValue();
        p.name = p.number > 0 ? title.fromFirstOccurrenceOf (" ", false, false).trim() : title;
        p.decay = presetDecay (p.seed);
        p.bank = bank;
        p.index = i;
        programs.push_back (std::move (p));
    }
}

const Program* Library::find (const String& id) const
{
    const int i = indexOf (id);
    return i >= 0 ? &programs[(size_t) i] : nullptr;
}

int Library::indexOf (const String& id) const
{
    for (int i = 0; i < (int) programs.size(); ++i)
        if (programs[(size_t) i].id == id) return i;
    return -1;
}

StringArray Library::getCategories() const
{
    StringArray cats;
    for (const auto& p : programs) cats.addIfNotAlreadyThere (p.category);
    return cats;
}

std::shared_ptr<concert7::SourceIR> loadProgram (const Program& program, double hostRate, String& error,
                                                 bool allTakes, const StopCheck& stop)
{
    Channels head, tail;
    double rate = 0.0;
    if (! program.bank->render (program.index, 1, hostRate, stop, head, tail, rate, error))
    {
        if (error.isEmpty()) error = "Could not generate " + program.name;
        return nullptr;
    }
    auto src = concert7::makeSourceIR (std::move (head), std::move (tail), {}, true, rate, hostRate, program.name,
                                       kSetLevelDb + presetLevelDb (program.seed), 1.0f, false);
    src->presetId = program.id;
    if (! allTakes) return src;
    VaporTakes takes;
    takes.start (program.bank, program.index, src);
    while (! takes.finished())
    {
        if (stop && stop()) return nullptr;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    return takes.result();
}
}
