// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Shared.h"
#include "numinous/PresetTable.h"
#include "gui/AmbienceGui.hpp"

using namespace juce;

namespace numinous
{
namespace
{
const char* const kFolderName = "Numinous960";

PropertiesFile::Options settingsOptions()
{
    PropertiesFile::Options o;
    o.applicationName = "Numinous960";
    o.filenameSuffix = ".settings";
    o.folderName = kFolderName;
    o.osxLibrarySubFolder = "Application Support";
    o.commonToAllUsers = false;
    o.storageFormat = PropertiesFile::storeAsXML;
    return o;
}
}

Array<File> Shared::dataLocations()
{
    Array<File> c;
    const auto binary = File::getSpecialLocation (File::currentExecutableFile);
    for (auto dir = binary.getParentDirectory(); dir.exists() && dir != dir.getParentDirectory(); dir = dir.getParentDirectory())
    {
        if (dir.getFileName() == "Contents")
            c.add (dir.getChildFile ("Resources"));
        if (dir.getFileName().endsWithIgnoreCase (".vst3") || dir.getFileName().endsWithIgnoreCase (".clap")
            || dir.getFileName().endsWithIgnoreCase (".component"))
        {
            c.add (dir.getChildFile ("Contents/Resources"));
            c.add (dir.getParentDirectory());
            break;
        }
        if (dir == binary.getParentDirectory()) c.add (dir);
    }

   #if JUCE_MAC
    const Array<File> roots { File ("~/Library/Application Support"), File ("/Library/Application Support") };
   #elif JUCE_WINDOWS
    const Array<File> roots { File::getSpecialLocation (File::userApplicationDataDirectory),
                              File::getSpecialLocation (File::commonApplicationDataDirectory) };
   #else
    const auto xdg = SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
    const Array<File> roots { xdg.isNotEmpty() ? File (xdg) : File ("~/.local/share"), File ("/usr/local/share"), File ("/usr/share") };
   #endif
    for (const auto& r : roots) c.add (r.getChildFile (kFolderName));
    c.addIfNotAlreadyThere (userFolder());
    return c;
}

File Shared::userFolder()
{
   #if JUCE_WINDOWS
    const auto local = SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    const auto base = local.isNotEmpty() ? File (local) : File::getSpecialLocation (File::userApplicationDataDirectory);
   #elif JUCE_MAC
    const auto base = File ("~/Library/Application Support");
   #else
    const auto xdg = SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
    const auto base = xdg.isNotEmpty() ? File (xdg) : File ("~/.local/share");
   #endif
    return base.getChildFile (kFolderName);
}

File Shared::findVapor (const File& saved, const char* fileName, const char* variable)
{
    const auto env = SystemStats::getEnvironmentVariable (variable, {});
    if (env.equalsIgnoreCase ("off")) return {};
    if (env.isNotEmpty()) return File (env).existsAsFile() ? File (env) : File();
    if (saved.existsAsFile()) return saved;
    auto places = dataLocations();
    places.add (File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads"));
    for (const auto& place : places)
        if (const auto f = place.getChildFile (fileName); f.existsAsFile()) return f;
    return {};
}

Shared::Shared()
{
    settings = std::make_unique<PropertiesFile> (settingsOptions());
    lightTheme = settings->getBoolValue ("lightTheme", false);
    colour = jlimit (0, ambience::AmbienceGui::kNumAccents, settings->getIntValue ("colour", 0));
    wetByDefault = settings->getBoolValue ("wetByDefault", false);
    vaporFile = findVapor (File (settings->getValue ("vaporFile")), "Vapor960.irdata", "NUMINOUS960_VAPOR");
    packFile = findVapor (File (settings->getValue ("packFile")), "Vapor960.irpack", "NUMINOUS960_PACK");
    if (vaporFile == File())
    {
        vaporError = "The data file Vapor960.irdata was not found.";
        return;
    }
    auto bank = VaporBank::open (vaporFile, packFile, vaporError);
    if (bank == nullptr) return;
    if (bank->getPack() == nullptr && SystemStats::getEnvironmentVariable ("NUMINOUS960_PACK", {}).isEmpty())
        for (const auto& other : { packTarget(), findVapor ({}, "Vapor960.irpack", "NUMINOUS960_PACK") })
        {
            String problem;
            if (other == packFile || ! other.existsAsFile() || ! bank->usePack (VaporPack::open (other, problem))) continue;
            packFile = other;
            remember ("packFile", other);
            break;
        }
    useBank (std::move (bank));
}

void Shared::useBank (std::shared_ptr<VaporBank> bank)
{
    vapor.use (bank);
    vaporBank = std::move (bank);
    ready.store (true, std::memory_order_release);
}

void Shared::remember (const char* key, const File& file)
{
    std::lock_guard<std::mutex> lk (lock);
    settings->setValue (key, file.getFullPathName());
    settings->saveIfNeeded();
}

String Shared::getVaporError() const
{
    std::lock_guard<std::mutex> lk (lock);
    return vaporError;
}

String Shared::addVapor (const File& file)
{
    String error;
    if (file.hasFileExtension ("irpack"))
    {
        const auto pack = VaporPack::open (file, error);
        if (pack == nullptr) return error;
        if (! hasPrograms()) return "The IR pack needs the data file Vapor960.irdata. Add that first.";
        if (newDataWaiting) return "Restart the host first: the new Vapor960 data is used from then on.";
        if (! vaporBank->usePack (pack)) return file.getFileName() + " was made from other Vapor960 data.";
        packFile = file;
        remember ("packFile", file);
        return {};
    }
    if (hasPrograms() && file == vaporFile) return {};
    auto bank = VaporBank::open (file, hasPrograms() ? File() : packFile, error);
    if (bank == nullptr) return error;
    remember ("vaporFile", file);
    if (hasPrograms())
    {
        newDataWaiting = true;
        return file.getFileName() + " will be used the next time the host starts.";
    }
    vaporFile = file;
    useBank (std::move (bank));
    std::lock_guard<std::mutex> lk (lock);
    vaporError.clear();
    return {};
}

File Shared::packTarget()
{
    const auto env = SystemStats::getEnvironmentVariable ("NUMINOUS960_PACK_TARGET", {});
    return env.isNotEmpty() ? File (env) : userFolder().getChildFile ("Vapor960.irpack");
}

String Shared::buildPack()
{
    if (newDataWaiting) return "Restart the host first: the new Vapor960 data is used from then on.";
    if (! hasPrograms()) return getVaporError();
    packBuilder.start (vaporBank, packTarget());
    return {};
}

bool Shared::canCarryOnPack() const
{
    return hasPrograms() && ! packBuilder.isBusy()
           && PackWriter::canCarryOn (packTarget(), vaporBank->packHeader (vaporBank->programNames().size()));
}

String Shared::getDefaultProgramId() const
{
    const auto& lib = getLibrary();
    if (const auto chosen = getStartProgramId(); chosen.isNotEmpty() && lib.find (chosen) != nullptr)
        return chosen;
    if (const auto standard = Library::idOf (kDefaultPresetSeed); lib.find (standard) != nullptr) return standard;
    return lib.getPrograms().empty() ? String() : lib.getPrograms().front().id;
}

concert7::GroupMask Shared::getKeptGroups() const
{
    std::lock_guard<std::mutex> lk (lock);
    return (concert7::GroupMask) settings->getIntValue ("keptGroups", (int) concert7::groupBit (concert7::ParamGroup::Output));
}

void Shared::setKeptGroups (concert7::GroupMask mask)
{
    std::lock_guard<std::mutex> lk (lock);
    settings->setValue ("keptGroups", (int) mask);
    settings->saveIfNeeded();
}

void Shared::setLightTheme (bool on)
{
    std::lock_guard<std::mutex> lk (lock);
    lightTheme = on;
    settings->setValue ("lightTheme", on);
    settings->saveIfNeeded();
}

void Shared::setColour (int c)
{
    std::lock_guard<std::mutex> lk (lock);
    colour = c;
    settings->setValue ("colour", c);
    settings->saveIfNeeded();
}

String Shared::getStartProgramId() const
{
    std::lock_guard<std::mutex> lk (lock);
    return settings->getValue ("startProgram");
}

void Shared::setStartProgramId (const String& id)
{
    std::lock_guard<std::mutex> lk (lock);
    if (id.isEmpty()) settings->removeValue ("startProgram");
    else settings->setValue ("startProgram", id);
    settings->saveIfNeeded();
}

void Shared::setWetByDefault (bool on)
{
    std::lock_guard<std::mutex> lk (lock);
    wetByDefault = on;
    settings->setValue ("wetByDefault", on);
    settings->saveIfNeeded();
}
}
