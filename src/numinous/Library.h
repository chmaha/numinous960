// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include <memory>
#include <vector>
#include "dsp/IRDesigner.h"
#include "VaporSource.h"

namespace numinous
{
inline constexpr float kSetLevelDb = -19.3f;

struct Program
{
    juce::String id;
    juce::String category;
    juce::String name;
    int number = 0;
    juce::uint32 seed = 0;
    float decay = 0.0f;
    std::shared_ptr<VaporBank> bank;
    int index = -1;
};

class Library
{
public:
    void use (std::shared_ptr<VaporBank> bank);

    const std::vector<Program>& getPrograms() const { return programs; }
    const Program* find (const juce::String& id) const;
    int indexOf (const juce::String& id) const;
    juce::StringArray getCategories() const;

    static juce::String idOf (juce::uint32 seed);

private:
    std::vector<Program> programs;
};

std::shared_ptr<concert7::SourceIR> loadProgram (const Program& program, double hostRate, juce::String& error,
                                                 bool allTakes = true, const StopCheck& stop = {});
}
