// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Banks.hpp"

#include <cstddef>

namespace ambience
{

namespace
{
#include "fonts_Regular.inc"
#include "fonts_Bold.inc"
#include "fonts_FiraRegular.inc"
#include "fonts_FiraMedium.inc"
#include "fonts_FiraSemiBold.inc"
#include "fonts_Lcd.inc"
}

void loadGuiFonts (Gfx& g)
{
    g.setFontData (0, kFontRegular, kFontRegularSize);
    g.setFontData (1, kFontBold, kFontBoldSize);
    g.setFontData (2, kFontFiraRegular, kFontFiraRegularSize);
    g.setFontData (3, kFontFiraMedium, kFontFiraMediumSize);
    g.setFontData (4, kFontFiraSemiBold, kFontFiraSemiBoldSize);
    g.setFontData (5, kFontLcd, kFontLcdSize);
}

}
