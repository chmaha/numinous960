// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include "AmbienceGui.hpp"

#include <memory>
#include <string>
#include <vector>

namespace ambience
{

namespace GuiOptions { enum { kLowCpu = 0, kHalfRate = 1, kLight = 2, kStartCurrent = 3, kStartBuiltIn = 4, kWet = 5, kLargeBlocks = 6, kWeaveSmooth = 7, kWeaveFast = 8, kColour0 = 20, kKeep0 = 100 }; }
namespace GuiMeters { enum { kBase = 150, kIn = 0, kOut, kEarly, kLate, kVlf, kLevels, kOutRow0 = kLevels, kInRow0 = kOutRow0 + 6, kMask = kInRow0 + 6, kChannels, kGr, kNum }; }
namespace GuiSurround { enum { kMode = 7, kXfeed = 8, kXdelay = 15, kToCentre = 16, kHardCentre = 30, kFlip = 66, kTrim0 = 82, kDelay0 = 88, kWidth0 = 94, kNumRows = 6 }; }
namespace GuiParams { enum { kEarlyLate = 37, kEqOn = 47, kCount = 150 }; }

class HexGui : public AmbienceGui
{
public:
    static constexpr int kW = 1061;
    static constexpr int kCollapsedH = 412;
    static constexpr int kExpandedH = 580;

    HexGui (const Bank& bank, GuiHost& host);

    int designWidth() const override { return kW; }
    int designHeight() const override { return expanded ? kExpandedH : kCollapsedH; }
    bool update (const GuiInput& in) override;
    void draw (Gfx& g, int width, int height) override;
    bool wantsTimer() const override { return (tipId >= 0 && ! tipOn) || setupOpen || packOpen; }
    void openSetup() { setupOpen = true; }
    void closeSetup() { setupOpen = false; }
    bool setupShown() const { return setupOpen; }
    void openOptionsMenu();
    bool offersPack() const { return bank.canBuildPack; }
    void openAbout() { aboutOpen = true; }
    bool aboutShown() const { return aboutOpen; }
    void openPack() { packOpen = true; }
    bool packShown() const { return packOpen; }
    void setLookStyle (int s) override { look = s; bgKey[0] = -1; }
#if NUMINOUS960_DEVTOOL
    void devShow (bool e, int tab, int group = 0) { setExpanded (e); panelTab = tab; groupTab = group; }
    bool devExpanded() const { return expanded; }
    void devMeterView (int v) { meterView = v; }
#endif

private:
    struct KnobDef { int k; double x, y, r, ring, labelY, valueY; const char* label; int labelFont; };
    struct SliderDef { int k; double x0, x1, y; const char* label; bool twoSided; };
    struct Hit { double x0, y0, x1, y1; int id; };
    struct Palette
    {
        Rgb main, mainEdge, mainLow, rim, hdrTop, hdrBot, foot, advBar, panel, panelBot, sepLine, pill, pillSel, vsep;
        Rgb track, trackPanel, bodyTop, bodyBot, bezel, pointer, lcd, dotOff, dotOffHi, dotLine, sliderTrack, label, dim;
        Rgb card, cardEdge, panelCard, panelEdge, hdrPill, hdrPillHot, mark, tip;
        double rule;
    };

    void layout();
    void layoutFlow();
    struct Section { double x0, x1; const char* name; };
    std::vector<Section> sections() const;
    void layoutPanel (double dy);
    void layoutAdvanced (double dy);
    void drawAdvanced (double dy);
    void drawMetronome (double cx, double cy, bool on, bool hov);
    int syncedKnob (int timeK, int syncK, int noteK) const { return get (syncK) >= 0.5f ? noteK : timeK; }
    void openDuckMenu();
    void drawReduction (double cx, double labelY, double y0, double y1);
    void drawTray (double cx, double cy, bool up, bool hov);
    const char* groupName (int i) const;
    void drawFlow();
    void drawFlowBackground (int width, int height);
    void drawFlowMeter (int r, double x0, double y0, double x1, double y1, bool vertical);
    void drawStage (double x0, const char* name);
    bool surroundView() const;
    unsigned rowMaskNow() const;
    int wetParam (int row) const;
    void openMeterMenu();
    void layoutSurround();
    void drawSurroundLevels();
    void glowText (double x, double y, const std::string& s, int font, Rgb c, double a, int align);
    void drawPanelBody (double dy);
    void layoutEqFlow();
    void drawEqFlow();
    void drawEqShape (double cx, double cy, int kind, Rgb c);
    void layoutDropdown();
    void makePalette();
    void makeLightPalette();
    double curveY (double x) const;
    double meterY (int r, int j) const;
    double dbRowY() const;
    void drawBackground (int width, int height);
    void fillRect (double x0, double y0, double x1, double y1, Rgb c, double a);
    void roundRect (double x0, double y0, double x1, double y1, double rad, Rgb c, double a);
    void hline (double x0, double x1, double y, Rgb c, double a);
    void vline (double x, double y0, double y1, Rgb c, double a);
    void disc (double cx, double cy, double r, Rgb top, Rgb bot, double a);
    void line (double x0, double y0, double x1, double y1, double w, Rgb c, double a);
    void drawKnob (const KnobDef& d, bool hov, bool inPanel, double alpha);
    void drawSlider (const SliderDef& d, bool hov);
    void drawButton (double x0, double y0, double x1, double y1, const char* label, bool on, bool hov);
    void drawPower (double cx, double cy, double r, bool on, bool hov);
    void drawChevron (double cx, double cy, int dir, Rgb c, double a, double size);
    void drawShapeIcon (double cx, double cy, int kind, bool on, bool hov);
    void drawEqIcon (double cx, double cy, Rgb c, double a);
    void drawKnobIcon (double cx, double cy, Rgb c, double a);
    void drawLcd (double x0, double y0, double x1, double y1, const std::string& s, int idBase);
    void drawMeters();
    void drawPanel();
    void drawDropdown();
    void stepCategory (int dir);
    void stepPreset (int dir);
    void setExpanded (bool e);
    void toggleParam (int k);
    std::string categoryLabel() const;
    void realCats();
    void syncCategory();
    void openCategoryMenu();
    void openPresetMenu();
    bool popup (const std::vector<MenuItem>& items, double x, double y, double w, double h, std::function<void (int)> done);
    bool menuUp = false;
    void drawGear (double cx, double cy, bool hov);
    void openChoiceMenu (int k);
    float defaultOf (int k) const { return host.defaultValue (k); }
    double knobCentre (int k) const { return host.centre (k); }
    std::string tipFor (int id) const;
    void layoutSetup();
    void drawSetup();
    double wrapText (double x, double y, double width, const std::string& s, int font, Rgb c, double lineH);
    bool setupOpen = false;
    void layoutAbout();
    void drawAbout();
    bool aboutOpen = false, packOpen = false;
    std::string packKey;
    void layoutPack();
    void drawPack();
    std::string setupKey;
    void drawHexTip();
    int tipId = -1, tipLast = -1;
    double tipT0 = 0;
    bool tipOn = false;

    bool expanded = false;
    int panelTab = 0, groupTab = 0;
    int dropdown = 0, ddScroll = 0, ddCols = 1, ddRows = 1;
    double ddX0 = 0, ddY0 = 0, ddX1 = 0, ddY1 = 0;
    int hot = -1, dragK = -1, dragType = 0;
    double dragX = 0, dragY = 0, dragV = 0;
    std::vector<KnobDef> knobs;
    std::vector<SliderDef> sliders;
    std::vector<Hit> hits;
    double lastPress = -10;
    int lastPressId = -1;
    Palette pal {};
    int meterView = 1;
    int look = 1;
    size_t nFace = 3;
    int bgKey[5] = { -1, -1, -1, -1, -1 };
};

std::unique_ptr<AmbienceGui> makeGui (const Bank& bank, GuiHost& host);
int guiWidthFor (const Bank& bank);
int guiHeightFor (const Bank& bank);

}
