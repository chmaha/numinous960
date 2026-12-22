// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Banks.hpp"

namespace ambience
{

namespace
{
#include "title.inc"

const TitleData kTitle = { kTitleOff, kTitleNum, kTitleW, kTitleY0, kTitleY1, kTitleEdges, kTitleCap };
}

const TitleData& numinousTitle() { return kTitle; }

}
