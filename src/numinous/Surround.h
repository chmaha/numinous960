// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace numinous
{
enum SurroundRow { kRowFront, kRowCentre, kRowWide, kRowSide, kRowRear, kRowHeight, kNumRows };

enum SurroundMode { kSurFull, kSurPlanes, kSurPlanesLcr, kSurAllExceptLR, kSurNatural, kSurStrong, kSurLocalise, kSurOff, kNumSurroundModes };

const char* surroundRowName (int row);
juce::StringArray surroundModeNames();

struct SurroundPlane
{
    int outA = -1, outB = -1;
    int inA = -1, inB = -1;
    double az = 0, el = 0;
    int row = kRowFront;
    bool centre = false, front = false, swappable = false;
    bool mono() const { return outB < 0; }
};

struct SurroundLayout
{
    int numIn = 2, numOut = 2;
    std::vector<SurroundPlane> planes;
    std::vector<int> dryFrom, outRow, inRow;
    int lfeOut = -1, centreOut = -1, leftOut = -1, rightOut = -1;
    bool monoIn = false, surround = false;
};

struct SurroundEdge { int dst = 0, src = 0; double gain = 1.0; };

bool channelCountOnly (const juce::AudioChannelSet& set);
bool surroundOutputSupported (const juce::AudioChannelSet& out);
bool surroundInputFits (const juce::AudioChannelSet& in, const juce::AudioChannelSet& out);
SurroundLayout makeSurroundLayout (const juce::AudioChannelSet& in, const juce::AudioChannelSet& out);
int planeRow (const SurroundLayout& lay, int plane, bool flip);
int outputRow (const SurroundLayout& lay, int channel, bool flip);
int inputRow (const SurroundLayout& lay, int channel, bool flip);
std::vector<SurroundEdge> surroundEdges (const SurroundLayout& lay, int mode, bool toCentre, bool flip);
bool surroundPlaneCrossfeed (int mode);
}
