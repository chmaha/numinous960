// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <atomic>
#include <mutex>
#include "Parameters.h"
#include "numinous/Library.h"
#include "numinous/PackBuilder.h"

namespace numinous
{
class Shared
{
public:
    Shared();

    static juce::Array<juce::File> dataLocations();
    static juce::File userFolder();
    static juce::File findVapor (const juce::File& saved, const char* fileName, const char* variable);

    bool hasPrograms() const { return ready.load (std::memory_order_acquire); }
    juce::String addVapor (const juce::File& file);
    juce::String getVaporError() const;
    std::shared_ptr<VaporBank> getVaporBank() const { return hasPrograms() ? vaporBank : nullptr; }
    PackBuilder& getPackBuilder() { return packBuilder; }
    juce::String buildPack();
    static juce::File packTarget();
    bool canCarryOnPack() const;
    void setPlaying() { if (packBuilder.isBusy()) packBuilder.setPlaying(); }
    const Library& getLibrary() const { return hasPrograms() ? vapor : none; }
    juce::String getDefaultProgramId() const;

    concert7::GroupMask getKeptGroups() const;
    void setKeptGroups (concert7::GroupMask mask);
    bool isLightTheme() const { return lightTheme.load (std::memory_order_relaxed); }
    void setLightTheme (bool on);
    int getColour() const { return colour.load (std::memory_order_relaxed); }
    void setColour (int c);
    bool isKept (concert7::ParamGroup g) const { return (getKeptGroups() & concert7::groupBit (g)) != 0; }
    juce::String getStartProgramId() const;
    void setStartProgramId (const juce::String& id);
    bool isWetByDefault() const { return wetByDefault.load (std::memory_order_relaxed); }
    void setWetByDefault (bool on);

private:
    void useBank (std::shared_ptr<VaporBank> bank);
    void remember (const char* key, const juce::File& file);

    Library none, vapor;
    juce::File vaporFile, packFile;
    std::shared_ptr<VaporBank> vaporBank;
    std::atomic<bool> newDataWaiting { false };
    juce::String vaporError;
    std::atomic<bool> ready { false }, lightTheme { false }, wetByDefault { false };
    std::atomic<int> colour { 0 };
    PackBuilder packBuilder;
    std::unique_ptr<juce::PropertiesFile> settings;
    mutable std::mutex lock;
};
}
