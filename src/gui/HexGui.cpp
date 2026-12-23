// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "HexGui.hpp"
#include "HexGuiCommon.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>

namespace ambience
{

namespace
{
constexpr double kSetupX0 = 170, kSetupY0 = 16, kSetupX1 = 891, kSetupY1 = 396;
}

HexGui::HexGui (const Bank& b, GuiHost& h) : AmbienceGui (b, h) {}

// Palette

void HexGui::makeLightPalette()
{
    const Rgb low { 0.74, 0.75, 0.79 }, control { 0.79, 0.79, 0.83 }, pressed { 0.72, 0.72, 0.77 };
    pal.main = pal.mainEdge = th.bg0;
    pal.mainLow = mixc (th.bg0, low, 0.5);
    pal.hdrTop = { 0.87, 0.87, 0.9 };
    pal.hdrBot = th.bg0;
    pal.advBar = mixc (th.bg0, low, 0.6);
    pal.panel = mixc (th.bg0, low, 0.6);
    pal.panelBot = low;
    pal.card = pal.panelCard = th.pn;
    pal.cardEdge = pal.panelEdge = mixc (th.pn, th.pe, 0.45);
    pal.pill = pal.hdrPill = pal.mark = control;
    pal.pillSel = pal.hdrPillHot = pressed;
    pal.sepLine = pal.vsep = pressed;
    pal.track = pal.trackPanel = pal.sliderTrack = { 0.74, 0.73, 0.77 };
    pal.bodyTop = th.kb;
    pal.bodyBot = th.kc;
    pal.bezel = th.kr;
    pal.pointer = { 0.94, 0.95, 0.96 };
    pal.lcd = th.bx;
    pal.dotOff = { 0.79, 0.79, 0.83 };
    pal.dotOffHi = { 0.75, 0.75, 0.79 };
    pal.label = th.t1;
    pal.dim = th.t3;
    pal.tip = { 0.97, 0.97, 0.98 };
    pal.rule = 0.12;
}

void HexGui::makePalette()
{
    const Rgb grey { 0.5, 0.5, 0.5 };
    pal.main = mulc (th.bg0, 0.66);
    pal.mainEdge = mulc (th.bg0, 0.5);
    pal.mainLow = mulc (th.bg0, 0.32);
    pal.rim = mixc (pal.main, th.ac, 0.22);
    pal.hdrTop = mulc (th.pn, 1.06);
    pal.hdrBot = mulc (th.pn, 0.97);
    pal.foot = mulc (th.pn, 0.93);
    pal.advBar = mulc (th.pn, 0.77);
    pal.panel = mulc (th.pn, 0.9);
    pal.panelBot = mulc (th.pn, 0.83);
    pal.sepLine = mulc (th.pn, 1.55);
    pal.pill = mulc (th.pn, 1.13);
    pal.pillSel = mulc (th.pn, 1.45);
    pal.vsep = mulc (th.pn, 1.2);
    pal.track = mixc (pal.main, th.ac, 0.07);
    pal.trackPanel = mixc (pal.panel, th.ac, 0.1);
    pal.bodyTop = mixc (mulc (th.kb, 1.07), grey, 0.04);
    pal.bodyBot = mulc (th.kb, 0.9);
    pal.bezel = mulc (th.kb, 0.55);
    pal.pointer = th.t2;
    pal.lcd = mixc (pal.main, th.ac, 0.045);
    pal.dotOff = mixc (pal.main, th.ac, 0.13);
    pal.dotOffHi = mixc (pal.main, th.t3, 0.1);
    pal.dotLine = mixc (pal.main, th.t3, 0.16);
    pal.sliderTrack = mixc (pal.main, th.ac, 0.12);
    pal.label = mulc (th.t1, 0.95);
    pal.dim = th.t3;
    {
        const double mean = (pal.dim.r + pal.dim.g + pal.dim.b) / 3.0;
        if (mean > 0 && mean < 0.56) pal.dim = mulc (pal.dim, 0.56 / mean);
    }
    pal.card = mixc (mulc (th.bg0, 0.42), { 0, 0, 0 }, 0.1);
    pal.cardEdge = mixc (pal.card, th.ac, 0.16);
    pal.panelCard = mixc (pal.panel, { 0, 0, 0 }, 0.28);
    pal.panelEdge = mixc (pal.panelCard, th.ac, 0.12);
    pal.hdrPill = mulc (pal.hdrTop, 1.25);
    pal.hdrPillHot = mulc (pal.hdrTop, 1.5);
    pal.mark = mulc (th.pn, 1.6);
    pal.tip = mulc (th.pn, 1.25);
    pal.rule = 0.45;
    if (light) makeLightPalette();
}




// Primitives (design coordinates, drawn with exact pixel coverage)

void HexGui::fillRect (double x0, double y0, double x1, double y1, Rgb c, double a)
{
    Gfx& g = *gfx;
    const double X0 = gsx (x0), X1 = gsx (x1), Y0 = gsy (y0), Y1 = gsy (y1);
    const int px0 = (int) std::floor (X0), px1 = (int) std::ceil (X1), py0 = (int) std::floor (Y0), py1 = (int) std::ceil (Y1);
    for (int py = py0; py < py1; ++py)
    {
        const double cy = std::min (py + 1.0, Y1) - std::max ((double) py, Y0);
        if (cy <= 0) continue;
        const double fx0 = std::min (px0 + 1.0, X1) - X0, fx1 = X1 - std::max (px1 - 1.0, X0);
        g.set (c.r, c.g, c.b, 1);
        if (px1 - px0 <= 1) { g.pixel (px0, py, a * cy * (X1 - X0)); continue; }
        g.pixel (px0, py, a * cy * fx0);
        g.pixel (px1 - 1, py, a * cy * fx1);
        if (px1 - px0 > 2)
        {
            g.set (c.r, c.g, c.b, a * cy);
            g.rect (px0 + 1, py, px1 - px0 - 2, 1);
        }
    }
    g.a = 1;
}

void HexGui::roundRect (double x0, double y0, double x1, double y1, double rad, Rgb c, double a)
{
    Gfx& g = *gfx;
    const double X0 = gsx (x0), X1 = gsx (x1), Y0 = gsy (y0), Y1 = gsy (y1), R = std::min (rad * sc, std::min (X1 - X0, Y1 - Y0) * 0.5);
    const int py0 = (int) std::floor (Y0), py1 = (int) std::ceil (Y1);
    for (int py = py0; py < py1; ++py)
    {
        const double yc = py + 0.5;
        const double cy = std::min (py + 1.0, Y1) - std::max ((double) py, Y0);
        if (cy <= 0) continue;
        double inset = 0;
        if (yc < Y0 + R) { const double d = Y0 + R - yc; inset = R - std::sqrt (std::max (0.0, R * R - d * d)); }
        else if (yc > Y1 - R) { const double d = yc - (Y1 - R); inset = R - std::sqrt (std::max (0.0, R * R - d * d)); }
        const double L = X0 + inset, Rr = X1 - inset;
        if (Rr <= L) continue;
        const int px0 = (int) std::floor (L), px1 = (int) std::ceil (Rr);
        g.set (c.r, c.g, c.b, 1);
        for (int px = px0; px < px1; ++px)
        {
            const double cov = std::min (px + 1.0, Rr) - std::max ((double) px, L);
            if (cov <= 0) continue;
            if (cov >= 1 && cy >= 1 && px > px0 && px < px1 - 1)
            {
                g.set (c.r, c.g, c.b, a);
                g.rect (px, py, px1 - 1 - px, 1);
                px = px1 - 2;
                continue;
            }
            g.set (c.r, c.g, c.b, 1);
            g.pixel (px, py, a * cov * cy);
        }
    }
    g.a = 1;
}

void HexGui::hline (double x0, double x1, double y, Rgb c, double a)
{
    Gfx& g = *gfx;
    const double t = std::max (1.0, std::floor (sc + 0.25));
    g.set (c.r, c.g, c.b, a);
    g.rect (std::floor (gsx (x0)), std::floor (gsy (y)), std::ceil (gsx (x1)) - std::floor (gsx (x0)), t);
    g.a = 1;
}

void HexGui::vline (double x, double y0, double y1, Rgb c, double a)
{
    Gfx& g = *gfx;
    const double t = std::max (1.0, std::floor (sc + 0.25));
    g.set (c.r, c.g, c.b, a);
    g.rect (std::floor (gsx (x)), std::floor (gsy (y0)), t, std::ceil (gsy (y1)) - std::floor (gsy (y0)));
    g.a = 1;
}

void HexGui::disc (double cx, double cy, double r, Rgb top, Rgb bot, double a)
{
    Gfx& g = *gfx;
    const double X = gsx (cx), Y = gsy (cy), R = r * sc;
    const int py0 = (int) std::floor (Y - R - 1), py1 = (int) std::ceil (Y + R + 1);
    for (int py = py0; py <= py1; ++py)
    {
        const double yc = py + 0.5, dy = yc - Y;
        const int px0 = (int) std::floor (X - R - 1), px1 = (int) std::ceil (X + R + 1);
        const Rgb c = mixc (top, bot, clampd ((yc - (Y - R)) / (2 * R), 0, 1));
        g.set (c.r, c.g, c.b, 1);
        for (int px = px0; px <= px1; ++px)
        {
            const double dx = px + 0.5 - X;
            const double cov = clampd (R - std::sqrt (dx * dx + dy * dy) + 0.5, 0, 1);
            if (cov > 0) g.pixel (px, py, a * cov);
        }
    }
    g.a = 1;
}

void HexGui::line (double x0, double y0, double x1, double y1, double w, Rgb c, double a)
{
    Gfx& g = *gfx;
    g.set (c.r, c.g, c.b, a);
    bar (gsx (x0), gsy (y0), gsx (x1), gsy (y1), std::max (1.0, w * sc));
    g.a = 1;
}

// Background (cached per size / state)


// Layout

void HexGui::setExpanded (bool e)
{
    if (e == expanded) return;
    expanded = e;
    dropdown = 0;
    host.requestSize (kW, designHeight());
}

void HexGui::layout()
{
    knobs.clear();
    sliders.clear();
    hits.clear();
    layoutFlow();
}

void HexGui::layoutPanel (double dy)
{
    if (panelTab == kAdvTab) layoutAdvanced (dy);
    else layoutEqFlow();
}

void HexGui::layoutDropdown()
{
    const double H = designHeight();
    if (dropdown == 1)
    {
        int rows = 0;
        for (int st = 0; st < std::max (1, bank.numSets); ++st)
        {
            int n = 0;
            for (int c = 1; c < bank.numCats; ++c) if (! bank.catSet || bank.catSet[c] == st) ++n;
            rows = std::max (rows, n + (bank.numSets > 1 ? 1 : 0));
        }
        ddX0 = 400; ddY0 = 62; ddX1 = 400 + 110 * std::max (1, bank.numSets); ddY1 = ddY0 + rows * 20 + 8;
        if (ddX1 > 1047) { ddX0 -= ddX1 - 1047; ddX1 = 1047; }
        for (int st = 0; st < std::max (1, bank.numSets); ++st)
        {
            double y = ddY0 + 4 + (bank.numSets > 1 ? 20 : 0);
            const double x0 = ddX0 + 4 + 110 * st;
            for (int c = 1; c < bank.numCats; ++c)
                if (! bank.catSet || bank.catSet[c] == st) { hits.push_back ({ x0, y, x0 + 102, y + 20, 3000 + st * 64 + c }); y += 20; }
        }
    }
    else if (dropdown == 2)
    {
        ddX0 = 14; ddY0 = 62; ddX1 = 1047; ddY1 = H - 8;
        ddRows = std::max (1, (int) ((ddY1 - ddY0 - 26) / 18));
        ddCols = 5;
        const int colsTotal = (nfl + ddRows - 1) / ddRows;
        ddScroll = std::max (0, std::min (ddScroll, std::max (0, colsTotal - ddCols)));
        for (int c = 0; c < ddCols; ++c)
            for (int r = 0; r < ddRows; ++r)
            {
                const int i = (ddScroll + c) * ddRows + r;
                if (i >= nfl) break;
                const double x0 = ddX0 + 6 + c * 206.0, y0 = ddY0 + 6 + r * 18;
                hits.push_back ({ x0, y0, x0 + 200, y0 + 17, 10000 + fl[i] });
            }
    }
}

// Presets

void HexGui::realCats()
{
    visibleCats();
    if (nvc > 0 && vc[0] == 0) { for (int i = 1; i < nvc; ++i) vc[i - 1] = vc[i]; --nvc; }
}

void HexGui::syncCategory()
{
    const int p = std::max (0, std::min (bank.numPrograms - 1, prog));
    set = setOf (p);
    realCats();
    cat = bank.programs[p].cat;
    filter();
}

void HexGui::openCategoryMenu()
{
    std::vector<MenuItem> items;
    for (int st = 0; st < std::max (1, bank.numSets); ++st)
    {
        if (bank.numSets > 1) items.push_back ({ bank.setNames[st], 0, false, true, st > 0 });
        for (int c = 1; c < bank.numCats; ++c)
            if (! bank.catSet || bank.catSet[c] == st) items.push_back ({ bank.cats[c], 1 + st * 64 + c, st == set && c == cat, false });
    }
    const bool native = host.hasNativeMenus() && popup (items, gsx (396 + kPbx), gsy (50), (318 + (bank.ready ? 125 : 0)) * sc, 0, [this] (int id) {
        if (id <= 0) return;
        set = (id - 1) / 64; realCats();
        cat = (id - 1) % 64; filter();
        if (nfl > 0) load (fl[0]);
    });
    if (! native) dropdown = 1;
}

void HexGui::openPresetMenu()
{
    std::vector<MenuItem> items;
    for (int i = 0; i < nfl; ++i) items.push_back ({ bank.programs[fl[i]].name, 1 + fl[i], fl[i] == prog, false });
    popup (items, gsx (396 + kPbx), gsy (50), (318 + (bank.ready ? 125 : 0)) * sc, 0, [this] (int id) { if (id > 0) load (id - 1); });
}

bool HexGui::popup (const std::vector<MenuItem>& items, double x, double y, double w, double h, std::function<void (int)> done)
{
    menuUp = true;
    tipOn = false;
    const bool ok = host.showMenu (items, x, y, w, h, [this, done] (int id) { menuUp = false; if (done) done (id); });
    if (! ok) menuUp = false;
    return ok;
}

std::string HexGui::categoryLabel() const
{
    std::string s = bank.numSets > 1 ? std::string (bank.setNames[set]) + " \xc2\xb7 " : std::string();
    return s + bank.cats[cat];
}

void HexGui::stepCategory (int dir)
{
    int i = 0;
    for (int j = 0; j < nvc; ++j) if (vc[j] == cat) i = j;
    i += dir;
    if (i < 0 || i >= nvc)
    {
        if (bank.numSets > 1) { set = (set + bank.numSets + dir) % bank.numSets; realCats(); }
        i = dir > 0 ? 0 : nvc - 1;
    }
    cat = vc[std::max (0, std::min (nvc - 1, i))];
    filter();
    if (nfl > 0) load (fl[0]);
}

void HexGui::stepPreset (int dir)
{
    if (nfl <= 0) return;
    int i = -1;
    for (int j = 0; j < nfl; ++j) if (fl[j] == prog) i = j;
    i = i < 0 ? 0 : (i + dir + nfl) % nfl;
    load (fl[i]);
}

void HexGui::toggleParam (int k)
{
    host.beginEdit (k);
    host.setParam (k, get (k) >= 0.5f ? 0.0f : 1.0f);
    host.endEdit (k);
}

// Input

bool HexGui::update (const GuiInput& in)
{
    const double pmx = mx, pmy = my;
    now = in.now;
    mx = (in.mouseX - ox) / sc;
    my = in.mouseY / sc;
    md = in.left;
    const bool press = md && ! lmd, rel = ! md && lmd;
    lmd = md;
    bool changed = press || rel || (mx != pmx || my != pmy);
    if (prog != lprog)
    {
        lprog = prog;
        syncCategory();
        changed = true;
    }
    if (! gfx) return changed;
    layout();
    if (dropdown) { hits.clear(); knobs.clear(); sliders.clear(); layoutDropdown(); }
    if (setupOpen) { hits.clear(); knobs.clear(); sliders.clear(); layoutSetup(); }
    if (aboutOpen) { hits.clear(); knobs.clear(); sliders.clear(); layoutAbout(); }
    if (packOpen)
    {
        hits.clear(); knobs.clear(); sliders.clear(); layoutPack();
        const auto st = host.packState();
        const std::string key = std::to_string (st.phase) + "/" + std::to_string (st.done) + "/" + st.size + "/" + st.left + "/" + st.message;
        if (key != packKey) { packKey = key; changed = true; }
    }
    if (setupOpen)
        if (const auto key = host.setupMessage(); key != setupKey) { setupKey = key; changed = true; }

    if (dragType != 0)
    {
        if (md)
        {
            double v = dragV;
            if (dragType == 1) v = dragV + (dragY - in.mouseY) * (in.ctrl ? 0.0005 : 0.005) / sc;
            else
                for (const SliderDef& s : sliders)
                    if (s.k == dragK) v = dragV + (in.mouseX - dragX) / ((s.x1 - s.x0) * sc) * (in.ctrl ? 0.1 : 1.0);
            v = clampd (v, 0, 1);
            if ((float) v != get (dragK)) { host.setParam (dragK, (float) v); changed = true; }
        }
        else
        {
            host.endEdit (dragK);
            if (dragType == 1) host.setCursorHidden (false);
            dragType = 0;
            dragK = -1;
            changed = true;
        }
        return changed;
    }

    int nh = -1;
    {
        for (const KnobDef& d : knobs) if ((mx - d.x) * (mx - d.x) + (my - d.y) * (my - d.y) <= (d.r + 3) * (d.r + 3)) nh = d.k;
        for (const SliderDef& s : sliders) if (mx >= s.x0 - 8 && mx <= s.x1 + 8 && my >= s.y - 9 && my <= s.y + 9) nh = 100 + s.k;
        for (const Hit& h : hits) if (mx >= h.x0 && mx < h.x1 && my >= h.y0 && my < h.y1) nh = h.id;
    }
    if (nh != hot) { hot = nh; changed = true; }
    rawX = in.mouseX; rawY = in.mouseY;
    {
        const int nt = (dropdown || setupOpen || aboutOpen || packOpen) ? -1 : hot;
        if (nt != tipLast || md || in.wheel != 0) { tipLast = nt; tipT0 = now; }
        tipId = nt;
        const bool show = tipId >= 0 && ! md && ! menuUp && now - tipT0 >= 0.6 && ! tipFor (tipId).empty();
        if (show != tipOn) changed = true;
        tipOn = show;
    }


    if (press)
    {
        const bool dbl = hot == lastPressId && now - lastPress < 0.35;
        lastPress = now; lastPressId = hot;
        if (aboutOpen)
        {
            if (hot == 961) host.setupAction (SetupAction::kOpenWebsite);
            else if (hot == 960 || ! (mx >= kSetupX0 && mx < kSetupX1 && my >= kSetupY0 && my < kSetupY1)) aboutOpen = false;
            return true;
        }
        if (packOpen)
        {
            if (hot == 971) host.setupAction (SetupAction::kBuildPack);
            else if (hot == 972) host.setupAction (SetupAction::kStopPack);
            else if (hot == 970 || ! (mx >= kSetupX0 && mx < kSetupX1 && my >= kSetupY0 && my < kSetupY1)) packOpen = false;
            return true;
        }
        if (setupOpen)
        {
            if (hot == 950) setupOpen = false;
            else if (hot == 951) host.setupAction (SetupAction::kChooseFile);
            else if (! (mx >= kSetupX0 && mx < kSetupX1 && my >= kSetupY0 && my < kSetupY1)) setupOpen = false;
            return true;
        }
        if (dropdown)
        {
            if (hot >= 10000) load (hot - 10000);
            else if (hot >= 3000 && hot < 4000)
            {
                set = (hot - 3000) / 64; realCats();
                cat = (hot - 3000) % 64; filter();
                if (nfl > 0) load (fl[0]);
            }
            if (! (mx >= ddX0 && mx < ddX1 && my >= ddY0 && my < ddY1) || hot >= 3000) dropdown = 0;
            return true;
        }
        if (hot >= 0 && hot < 100)
        {
            if (dbl) { host.beginEdit (hot); host.setParam (hot, defaultOf (hot)); host.endEdit (hot); }
            else { dragType = 1; dragK = hot; dragY = in.mouseY; dragV = get (hot); host.beginEdit (hot); host.setCursorHidden (true); }
        }
        else if (hot >= 100 && hot < 200)
        {
            const int k = hot - 100;
            if (dbl) { host.beginEdit (k); host.setParam (k, defaultOf (k)); host.endEdit (k); }
            else
                for (const SliderDef& s : sliders)
                    if (s.k == k)
                    {
                        host.beginEdit (k);
                        const double v = clampd ((mx - s.x0) / (s.x1 - s.x0), 0, 1);
                        host.setParam (k, (float) v);
                        dragType = 2; dragK = k; dragX = in.mouseX; dragV = v;
                    }
        }
        else if (hot >= 200 && hot < 300) toggleParam (hot - 200);
        else if (hot >= 700 && hot < 900)
        {
            const int k = (hot - 700) / 2, v = (hot - 700) % 2;
            host.beginEdit (k); host.setParam (k, v == 0 ? 1.0f : 0.0f); host.endEdit (k);
        }
        else if (hot == 330) setExpanded (! expanded);
        else if (hot == 331) { panelTab = kEqTab; setExpanded (true); }
        else if (hot == 332) { panelTab = kAdvTab; setExpanded (true); }
        else if (hot == 310 || hot == 311) stepCategory (hot == 310 ? -1 : 1);
        else if (hot == 313 || hot == 314) stepPreset (hot == 313 ? -1 : 1);
        else if ((hot == 312 || hot == 315) && ! bank.ready) setupOpen = true;
        else if (hot == 312) openCategoryMenu();
        else if (hot == 315 && host.hasNativeMenus()) openPresetMenu();
        else if (hot == 315) { dropdown = 2; ddScroll = 0; int i = 0; for (int j = 0; j < nfl; ++j) if (fl[j] == prog) i = j; ddRows = std::max (1, (int) ((designHeight() - 96) / 18)); ddScroll = std::max (0, i / ddRows - 2); }
        else if (hot >= 420 && hot < 424) groupTab = hot - 420;
        else if (hot == 416) panelTab = kEqTab;
        else if (hot == 417) panelTab = kAdvTab;
        else if (hot == 901) setupOpen = true;
        else if (hot == 920) { lock = ! lock; host.lockChanged (lock); }
        else if (hot == 6100) openOptionsMenu();
        else if (hot == 6101 || hot == 6102) host.presetAction (hot == 6101);
        else if (hot == 6200) openDuckMenu();
        else if (hot == 6000) openMeterMenu();
        else if (hot >= 7000 && hot < 7100) openChoiceMenu (hot - 7000);
        changed = true;
    }
    if (in.wheel != 0)
    {
        if (dropdown == 2) ddScroll = std::max (0, ddScroll - (in.wheel > 0 ? 1 : -1));
        else if (hot >= 0 && hot < 200)
        {
            const int k = hot % 100;
            host.beginEdit (k);
            const size_t choices = host.choiceNames (k).size();
            const double step = choices > 1 ? 1.0 / (double) (choices - 1) : in.ctrl ? 0.001 : 0.01;
            host.setParam (k, (float) clampd (get (k) + (in.wheel > 0 ? step : -step), 0, 1));
            host.endEdit (k);
        }
        changed = true;
    }
    return changed;
}

// Controls

void HexGui::drawKnob (const KnobDef& d, bool hov, bool inPanel, double alpha)
{
    kx[d.k] = d.x; ky[d.k] = d.y; kc[d.k] = knobCentre (d.k);
    krad = d.r;
    const double v = clampd (get (d.k), 0, 1), c = knobCentre (d.k);
    const double X = gsx (d.x), Y = gsy (d.y), R = d.r * sc, ring = d.ring * sc;
    const double body = d.r - d.ring - (d.r > 40 ? 3 : 2.5);
    ann (X, Y, R - ring, R, -kArc, kArc, inPanel ? pal.trackPanel : pal.track, alpha);
    const double av = -kArc + 2 * kArc * v, ac0 = -kArc + 2 * kArc * c;
    if (std::abs (av - ac0) > 1e-4) ann (X, Y, R - ring, R, std::min (av, ac0), std::max (av, ac0), th.ac, alpha * (hov ? 1 : 0.94));
    disc (d.x, d.y + body * 0.08, body + 1.5, { 0, 0, 0 }, { 0, 0, 0 }, 0.28 * alpha);
    disc (d.x, d.y, body, pal.bodyTop, pal.bodyBot, alpha);
    ann (X, Y, std::max (0.0, body * sc - std::max (1.0, sc)), body * sc, -kPi, kPi, pal.bezel, 0.55 * alpha);
    ann (X, Y, std::max (0.0, body * sc - 2 * sc), body * sc - std::max (1.0, sc), -1.1, 1.1, { 1, 1, 1 }, 0.05 * alpha);
    const double pr0 = body * 0.7, pr1 = body * 0.87, pw = clampd (body * 0.075, 2.4, 3.8);
    line (d.x + std::sin (av) * pr0, d.y - std::cos (av) * pr0, d.x + std::sin (av) * pr1, d.y - std::cos (av) * pr1, pw, pal.pointer, alpha);
    text (d.x, d.labelY, d.label, d.labelFont, pal.label, alpha, 1);
    text (d.x, d.valueY, valueText (d.k, v), fValue, th.ac, alpha, 1);
}

void HexGui::drawSlider (const SliderDef& s, bool hov)
{
    const double v = clampd (get (s.k), 0, 1), c = knobCentre (s.k);
    const std::string val = valueText (s.k, v);
    if (s.twoSided)
    {
        const double mid = (s.x0 + s.x1) / 2;
        text (mid, s.y - 19, s.label, fCaps, pal.label, 1, 1);
        if (v <= 0.5) text (s.x0 - 2, s.y - 19, val, fValue, th.ac, 1, 0);
        if (v >= 0.5) text (s.x1 + 5, s.y - 19, val, fValue, th.ac, 1, 2);
    }
    else
    {
        text (s.x0 + 3, s.y - 19, s.label, fCaps, pal.label, 1, 0);
        text (s.x1 + 3, s.y - 19, val, fValue, th.ac, 1, 2);
    }
    roundRect (s.x0, s.y - 2, s.x1, s.y + 2, 2, pal.sliderTrack, 1);
    const double xa = s.x0 + (s.x1 - s.x0) * std::min (v, c), xb = s.x0 + (s.x1 - s.x0) * std::max (v, c);
    if (xb - xa > 0.5) roundRect (xa, s.y - 2, xb, s.y + 2, 2, mulc (th.ac, 0.9), 1);
    const double tx = s.x0 + (s.x1 - s.x0) * v;
    disc (tx, s.y + 1, 7, { 0, 0, 0 }, { 0, 0, 0 }, 0.3);
    disc (tx, s.y, hov ? 6.8 : 6.2, mixc (th.ac, { 1, 1, 1 }, 0.08), mulc (th.ac, 0.92), 1);
}

void HexGui::drawButton (double x0, double y0, double x1, double y1, const char* label, bool on, bool hov)
{
    roundRect (x0, y0, x1, y1, (y1 - y0) / 2, on ? th.ac : (hov ? pal.pillSel : pal.pill), 1);
    text ((x0 + x1) / 2, (y0 + y1) / 2, label, fPill, on ? th.dk : th.t2, 1, 1);
}

void HexGui::drawPower (double cx, double cy, double r, bool on, bool hov)
{
    const Rgb c = on ? th.ac : th.t3;
    const double a = on ? 1 : (hov ? 1 : 0.8);
    const double lw = std::max (1.0, 1.35 * sc);
    ann (gsx (cx), gsy (cy), r * sc - lw, r * sc, 0.62, kPi, c, a);
    ann (gsx (cx), gsy (cy), r * sc - lw, r * sc, -kPi, -0.62, c, a);
    line (cx, cy - r - 0.4, cx, cy - r * 0.25, lw / sc, c, a);
}

void HexGui::drawChevron (double cx, double cy, int dir, Rgb c, double a, double size)
{
    const double w = size * 0.55, h = size;
    line (cx - dir * w * 0.5, cy - h * 0.5, cx + dir * w * 0.5, cy, 2.0, c, a);
    line (cx + dir * w * 0.5, cy, cx - dir * w * 0.5, cy + h * 0.5, 2.0, c, a);
}

void HexGui::drawShapeIcon (double cx, double cy, int kind, bool on, bool hov)
{
    const Rgb c = on ? th.ac : th.t3;
    const double a = on ? 1 : (hov ? 0.95 : 0.7), lw = 1.6;
    auto curve = [&] (auto fn, bool dotted) {
        const int n = 24;
        for (int i = 0; i < n; ++i)
        {
            if (dotted && (i % 2)) continue;
            const double u0 = i / (double) n, u1 = (i + 1) / (double) n;
            line (cx - 14 + 28 * u0, cy + fn (u0), cx - 14 + 28 * u1, cy + fn (u1), dotted ? 1.2 : lw, c, a * (dotted ? 0.8 : 1));
        }
    };
    if (kind == 0 || kind == 1)
    {
        const double sgn = kind == 0 ? 1 : -1;
        auto shelf = [sgn] (double u) { const double s = sstep ((u - 0.3) / 0.4); return kind0 (sgn, s, -3.5); };
        auto alt = [sgn] (double u) { const double s = sstep ((u - 0.3) / 0.4); return kind0 (sgn, s, 4.5); };
        curve (shelf, false);
        curve (alt, true);
    }
    else
    {
        curve ([] (double u) { const double t = (u - 0.5) / 0.22; return 3.5 - 8.5 * std::exp (-t * t); }, false);
        curve ([] (double u) { const double t = (u - 0.5) / 0.22; return 3.5 + 3.5 * std::exp (-t * t); }, true);
    }
}

void HexGui::drawEqIcon (double cx, double cy, Rgb c, double a)
{
    const int n = 20;
    for (int i = 0; i < n; ++i)
    {
        const double u0 = i / (double) n, u1 = (i + 1) / (double) n;
        auto f = [] (double u) { const double t = (u - 0.5) / 0.2; return 3 - 7 * std::exp (-t * t); };
        line (cx - 10 + 20 * u0, cy + f (u0), cx - 10 + 20 * u1, cy + f (u1), 1.2, c, a);
        if (i % 2 == 0)
        {
            auto gdn = [] (double u) { const double t = (u - 0.5) / 0.2; return 3 + 4 * std::exp (-t * t); };
            line (cx - 10 + 20 * u0, cy + gdn (u0), cx - 10 + 20 * u1, cy + gdn (u1), 1.0, c, a * 0.8);
        }
    }
}

void HexGui::drawKnobIcon (double cx, double cy, Rgb c, double a)
{
    const double lw = std::max (1.0, 1.2 * sc);
    ann (gsx (cx), gsy (cy), 7 * sc - lw, 7 * sc, -kPi, kPi, c, a);
    line (cx, cy - 6.2, cx, cy - 2.5, 1.3, c, a);
}


void HexGui::glowText (double x, double y, const std::string& s, int font, Rgb c, double a, int align)
{
    const double d1 = 1.0 / sc, d2 = 2.0 / sc;
    for (int i = 0; i < 8; ++i)
    {
        const double ang = i * kPi / 4;
        text (x + d2 * std::cos (ang), y + d2 * std::sin (ang), s, font, c, a * 0.07, align);
        text (x + d1 * std::cos (ang), y + d1 * std::sin (ang), s, font, c, a * 0.14, align);
    }
    text (x, y, s, font, mixc (c, { 1, 1, 1 }, 0.06), a, align);
}



void HexGui::drawPanelBody (double dy)
{
    if (panelTab == kAdvTab) { drawAdvanced (dy); return; }
    drawEqFlow();
}

void HexGui::drawDropdown()
{
    roundRect (ddX0, ddY0, ddX1, ddY1, 6, mulc (th.pn, 1.05), 0.98);
    if (dropdown == 1 && bank.numSets > 1)
        for (int st = 0; st < bank.numSets; ++st) text (ddX0 + 12 + 110 * st, ddY0 + 14, bank.setNames[st], fCaps, th.ac, 1, 0);
    for (const Hit& h : hits)
    {
        if (h.id >= 10000)
        {
            const int p = h.id - 10000;
            if (p == prog) roundRect (h.x0, h.y0, h.x1, h.y1, 3, th.ac, 0.9);
            else if (hot == h.id) roundRect (h.x0, h.y0, h.x1, h.y1, 3, th.hv, 0.9);
            text (h.x0 + 8, (h.y0 + h.y1) / 2, bank.programs[p].name, fUi, p == prog ? th.dk : th.t1, 1, 0);
        }
        else if (h.id >= 3000 && h.id < 4000)
        {
            const int st = (h.id - 3000) / 64, c = (h.id - 3000) % 64;
            const bool sel = st == set && c == cat;
            if (sel) roundRect (h.x0, h.y0, h.x1, h.y1, 3, th.ac, 0.9);
            else if (hot == h.id) roundRect (h.x0, h.y0, h.x1, h.y1, 3, th.hv, 0.9);
            text (h.x0 + 8, (h.y0 + h.y1) / 2, bank.cats[c], fUi, sel ? th.dk : th.t1, 1, 0);
        }
    }
}

void HexGui::draw (Gfx& g, int width, int height)
{
    gfx = &g;
    if (g.width() != width || g.height() != height) g.resize (width, height);
    sc = std::max (0.45, width / (double) kW);
    ox = 0;
    const int key = (int) std::lround (sc * 10000);
    if (key != fontScaleKey)
    {
        fontScaleKey = key;
        g.setFontFace (fKnobBig, 18.5 * sc, 3);
        g.setFontFace (fLabel, 18 * sc, 2);
        g.setFontFace (fValue, 16 * sc, 2);
        g.setFontFace (fCaps, 14 * sc, 3);
        g.setFontFace (fTick, 13 * sc, 2);
        g.setFontFace (fPill, 15 * sc, 3);
        g.setFontFace (fLcd, 24.5 * sc, 5);
        g.setFontFace (fLcdSmall, 20.5 * sc, 5);
        g.setFontFace (fLcdTiny, 17.5 * sc, 5);
        g.setFontFace (fBig, 21.5 * sc, 3);
        g.setFontFace (fSmall, 12.5 * sc, 3);
        g.setFontFace (fUi, 14.5 * sc, 2);
        g.setFontFace (fTab, 17 * sc, 2);
    }
    const bool wantLight = host.option (GuiOptions::kLight);
    int wantColour = sectionAccent();
    for (int i = 1; i <= kNumAccents; ++i) if (host.option (GuiOptions::kColour0 + i)) wantColour = i;
    if (! themeReady || wantLight != light || wantColour != colour)
    {
        light = wantLight;
        colour = wantColour;
        applyTheme();
        makePalette();
        themeReady = true;
    }
    if (prog != lprog || cat == 0) { syncCategory(); lprog = prog; }
    layout();
    drawFlow();
    if (aboutOpen)
    {
        hits.clear();
        layoutAbout();
        drawAbout();
    }
    else if (packOpen)
    {
        hits.clear();
        layoutPack();
        drawPack();
    }
    else if (setupOpen)
    {
        hits.clear();
        layoutSetup();
        drawSetup();
    }
    else if (dropdown)
    {
        hits.clear();
        layoutDropdown();
        drawDropdown();
    }
    else drawHexTip();
}


std::string HexGui::tipFor (int id) const
{
    const int k = id >= 0 && id < 100 ? id : (id >= 100 && id < 200 ? id - 100 : (id >= 7000 && id < 7100 ? id - 7000 : (id >= 200 && id < 300 && id != 247 ? id - 200 : -1)));
    if (id == 6000) return "Meter view: input or output levels per speaker row, or the wet trim, delay and width of each row";
    if (k >= GuiSurround::kTrim0 && k < GuiSurround::kWidth0 + GuiSurround::kNumRows)
    {
        const int r = (k - GuiSurround::kTrim0) % GuiSurround::kNumRows, v = (k - GuiSurround::kTrim0) / GuiSurround::kNumRows;
        static const char* const rn[6] = { "front", "centre", "wide", "side", "rear", "height" };
        return std::string (v == 0 ? "Wet Trim: reverb level of the " : v == 1 ? "Wet Delay: extra delay of the reverb in the " : "Wet Width: width of the reverb in the ")
               + rn[r] + " speakers";
    }
    switch (k)
    {
        case 0: return "Mix: balance between the dry signal and the reverb";
        case 2: return "Decay Time: length of the reverb tail";
        case 3: return "Low Freq: crossover of the low decay band";
        case 4: return "Low Mult: decay time of the low band relative to Decay Time";
        case 5: return "High Freq: crossover of the high decay band";
        case 6: return "High Mult: decay time of the high band relative to Decay Time";
        case 10: return "Pre-delay: delay before the reverb";
        case 23: return "Pattern: early reflections from another program (Preset: this program's own, 0 the shortest to 31 the longest)";
        case 24: return "Reflections: high cut on the early reflections";
        case 25: return "Reverb: high cut on the reverb tail";
        case 26: return "Delay Time: spacing of the delayed copies fed into the late reverb";
        case 27: return "Delay Level: level of the delayed copies (Off at the minimum)";
        case 28: return "Lock the delay time to the host tempo";
        case 29: return "Delay Time: note value at the host tempo";
        case 35: return "Lock the pre-delay to the host tempo";
        case 36: return "Pre-delay: note value at the host tempo";
        case 37: return "Early / Late: cut the tail (left) or the early reflections (right)";
        case 39: return "Output: level of the whole plug-in output";
        case 40: return "Early: level of the early reflections";
        case 41: return "Late: level of the reverb tail";
        case 42: return "Very Low Freq: level of the reverb below about 80 Hz (0 dB: as the program has it)";
        case 31: return "Ducker on / off";
        case 32: return "Trim: level of the ducked reverb, to make up for the ducking";
        case 44: return "Ratio: how strongly the reverb is turned down above the threshold";
        case GuiSurround::kMode: return "Propagation: how the reverb of each speaker pair spreads into the others (surround tracks)";
        case GuiSurround::kXfeed: return "Crossfeed: level of the reverb sent between speaker pairs (surround tracks)";
        case GuiSurround::kXdelay: return "Crossfeed Delay: delay of the reverb sent between speaker pairs (surround tracks)";
        case GuiSurround::kToCentre: return "Feed Centre: the crossfeed also reaches the centre speaker (surround tracks)";
        case GuiSurround::kHardCentre: return "Mono To Centre: a mono source plays from the centre speaker, not a phantom centre in L / R";
        case GuiSurround::kFlip: return "Flip Side / Rear: swap the side and rear speaker pairs";
        case 45: return "Threshold: input level where ducking starts";
        case 46: return "Release: how fast the reverb returns after the input stops";
        case 49: return "Lo Cut frequency";
        case 52: case 56: case 61: return "Band frequency";
        case 53: case 57: case 62: return "Band gain";
        case 54: case 58: case 63: return "Band width (Q)";
        case 65: return "Hi Cut frequency";
        case 6100: return "Options";
        case 420: return "Decay time of the low and high bands relative to Decay Time";
        case 421: return "Ducker: the reverb dips while the input is playing";
        case 78: return "Spin: how fast the reverb tail moves";
        case 79: return "Wander: time range of the movement. High Spin and Wander together make the pitch waver";
        case 80: return "Depth: how strongly the movement is applied (Off at the minimum)";
        case 423: return "Motion: slow random movement in the reverb tail";
        case 422: return "How the reverb spreads between the speakers";
        case 6101: return "Save the settings as a preset file";
        case 6102: return "Load a preset file";
        case 6200: return std::string ("Gain reduction. Click for the ducker options (now ") + (get (81) >= 0.5f ? "Wet, " : "Late, ") + host.valueText (33, get (33))
                          + " attack, " + (get (34) >= 0.5f ? "sidechain" : "main input") + ")";
        case 247: return "Master EQ on / off";
        case 248: return "Lo Cut on / off"; case 250: return "Low band on / off"; case 255: return "Mid band on / off";
        case 259: return "High band on / off"; case 264: return "Hi Cut on / off";
        case 802: case 820: return "Shelf shape"; case 803: case 821: return "Bell shape";
        case 310: case 311: return "Previous / next category";
        case 312: return "Choose a category";
        case 313: case 314: return "Previous / next program";
        case 315: return "Choose a program";
        case 901: return "Add the data file Vapor960.irdata: the 115 programs Numinous960 plays";
        case 920: return lock ? "Mix locked: program changes keep Mix and Output" : "Lock Mix: keep Mix and Output when changing program";
        default: return "";
    }
}

// Data file

void HexGui::layoutSetup()
{
    hits.push_back ({ kSetupX0 + 32, kSetupY1 - 46, kSetupX0 + 192, kSetupY1 - 18, 951 });
    hits.push_back ({ kSetupX1 - 122, kSetupY1 - 46, kSetupX1 - 32, kSetupY1 - 18, 950 });
}

double HexGui::wrapText (double x, double y, double width, const std::string& s, int font, Rgb c, double lineH)
{
    Gfx& g = *gfx;
    g.useFont (font);
    std::string lineNow, word;
    auto fits = [&] (const std::string& t) { double tw, tht; g.measure (t, tw, tht); return tw / sc <= width; };
    auto flush = [&] { if (! lineNow.empty()) { text (x, y, lineNow, font, c, 1, 0); y += lineH; lineNow.clear(); } };
    for (size_t i = 0; i <= s.size(); ++i)
    {
        if (i == s.size() || s[i] == ' ')
        {
            const std::string next = lineNow.empty() ? word : lineNow + " " + word;
            if (! lineNow.empty() && ! fits (next)) { flush(); lineNow = word; }
            else lineNow = next;
            word.clear();
        }
        else word += s[i];
    }
    flush();
    return y;
}

void HexGui::drawSetup()
{
    fillRect (0, 0, kW, designHeight(), { 0, 0, 0 }, 0.55);
    roundRect (kSetupX0 - 1, kSetupY0 - 1, kSetupX1 + 1, kSetupY1 + 1, 11, th.pe, 1);
    roundRect (kSetupX0, kSetupY0, kSetupX1, kSetupY1, 10, mulc (th.pn, 1.05), 1);
    const double x = kSetupX0 + 32, x1 = kSetupX1 - 32, y0 = kSetupY1 - 46, y1 = kSetupY1 - 18;
    text (x, kSetupY0 + 34, "VAPOR960 DATA NEEDED", fCaps, th.ac, 1, 0);
    const double y = wrapText (x, kSetupY0 + 62, x1 - x, "Numinous960 generates its 115 programs from one data file, Vapor960.irdata (11 MB). "
                               "Drop it on this window or choose it.", fUi, th.t1, 20);
    const double z = wrapText (x, y + 8, x1 - x, "You do this once: every instance uses the same file.", fUi, th.t3, 20);
    wrapText (x, z + 20, x1 - x, host.setupMessage(), fUi, th.ac, 20);
    drawButton (x, y0, x + 160, y1, "CHOOSE FILE", true, hot == 951);
    drawButton (kSetupX1 - 122, y0, x1, y1, "CLOSE", false, hot == 950);
}

// Vapor960 IR pack

void HexGui::layoutPack()
{
    const auto st = host.packState();
    const double y0 = kSetupY1 - 46, y1 = kSetupY1 - 18;
    if (st.phase == PackState::kBuilding) hits.push_back ({ kSetupX0 + 32, y0, kSetupX0 + 192, y1, 972 });
    else if (st.phase != PackState::kChecking && st.file.empty()) hits.push_back ({ kSetupX0 + 32, y0, kSetupX0 + 192, y1, 971 });
    hits.push_back ({ kSetupX1 - 122, y0, kSetupX1 - 32, y1, 970 });
}

void HexGui::drawPack()
{
    const auto st = host.packState();
    const bool busy = st.phase == PackState::kBuilding, checking = st.phase == PackState::kChecking;
    fillRect (0, 0, kW, designHeight(), { 0, 0, 0 }, 0.55);
    roundRect (kSetupX0 - 1, kSetupY0 - 1, kSetupX1 + 1, kSetupY1 + 1, 11, th.pe, 1);
    roundRect (kSetupX0, kSetupY0, kSetupX1, kSetupY1, 10, mulc (th.pn, 1.05), 1);
    const double x = kSetupX0 + 32, x1 = kSetupX1 - 32, y0 = kSetupY1 - 46, y1 = kSetupY1 - 18;
    text (x, kSetupY0 + 34, "VAPOR960 IR PACK", fCaps, th.ac, 1, 0);
    double y = wrapText (x, kSetupY0 + 62, x1 - x, "Numinous960 generates each Vapor960 program when you choose it, so you do not need the IR pack. "
                         "With it, programs load faster.", fUi, th.t1, 20);
    wrapText (x, y + 6, x1 - x, "All 115 programs with eight takes each: 520 MB, ten minutes or more. You can keep playing while it is built, stop at any time and carry on later.", fUi, th.t3, 20);
    const double sy = kSetupY0 + 200;
    if (busy || checking || (st.phase == PackState::kStopped && st.total > 0 && st.file.empty()))
    {
        const double f = checking ? 1.0 : st.total > 0 ? (double) st.done / st.total : 0.0;
        roundRect (x, sy - 4, x1, sy + 4, 4, pal.mark, 1);
        if (f > 0) roundRect (x, sy - 4, x + std::max (8.0, (x1 - x) * f), sy + 4, 4, th.ac, 1);
        const std::string count = std::to_string (st.done) + " of " + std::to_string (st.total) + " programs, " + st.size;
        text (x, sy + 24, checking ? "Checking the finished IR pack ..." : busy ? count + (st.left.empty() ? "" : ", " + st.left) : "Stopped at " + count, fUi, th.t1, 1, 0);
    }
    else if (st.phase == PackState::kFailed && st.file.empty()) wrapText (x, sy, x1 - x, st.message, fUi, th.ac, 20);
    else if (! st.file.empty()) wrapText (x, sy, x1 - x, "In use: " + st.file, fUi, th.t1, 20);
    else if (st.outdated) wrapText (x, sy, x1 - x, "Your IR pack was made from other Vapor960 data, so it is not used. Build it again for faster loading.", fUi, th.ac, 20);
    if (busy) drawButton (x, y0, x + 160, y1, "STOP", false, hot == 972);
    else if (! checking && st.file.empty()) drawButton (x, y0, x + 160, y1, st.started ? "CARRY ON" : "BUILD IR PACK", true, hot == 971);
    drawButton (kSetupX1 - 122, y0, x1, y1, "CLOSE", false, hot == 970);
}

// About

void HexGui::layoutAbout()
{
    const double y0 = kSetupY1 - 46, y1 = kSetupY1 - 18;
    hits.push_back ({ kSetupX0 + 32, y0, kSetupX0 + 142, y1, 961 });
    hits.push_back ({ kSetupX1 - 122, y0, kSetupX1 - 32, y1, 960 });
}

void HexGui::drawAbout()
{
    static const char* const credits[][2] = {
        { "Concert7", "pschopen, GPL-3.0-or-later: convolution, decay rebuilding, roll-offs, delay" },
        { "Vapor960", "chmaha: based on measurements of 960L impulses, no audio stored" },
        { "FFTConvolver, AudioFFT", "HiFi-LoFi, MIT licence" },
        { "JUCE 8", "Raw Material Software, AGPL-3.0" },
        { "CLAP, clap-juce-extensions", "free-audio, MIT licence" },
        { "stb_truetype", "Sean Barrett, public domain or MIT licence" },
        { "Fonts", "Fira Sans, Doto, Liberation Sans, League Spartan, SIL Open Font License 1.1" },
        { "Colours", "Radix Colors, MIT licence" } };
    fillRect (0, 0, kW, designHeight(), { 0, 0, 0 }, 0.55);
    roundRect (kSetupX0 - 1, kSetupY0 - 1, kSetupX1 + 1, kSetupY1 + 1, 11, th.pe, 1);
    roundRect (kSetupX0, kSetupY0, kSetupX1, kSetupY1, 10, mulc (th.pn, 1.05), 1);
    const double x = kSetupX0 + 32, x1 = kSetupX1 - 32, y0 = kSetupY1 - 46, y1 = kSetupY1 - 18;
    text (x, kSetupY0 + 34, "ABOUT NUMINOUS960", fCaps, th.ac, 1, 0);
    text (x1, kSetupY0 + 34, std::string ("Version ") + kVersion, fUi, th.t3, 1, 2);
    text (x, kSetupY0 + 62, "By chmaha", fValue, th.t1, 1, 0);
    text (x, kSetupY0 + 86, "Free software under the GNU General Public License, version 3 or later, without any warranty.", fUi, th.t3, 1, 0);
    hline (x, x1, kSetupY0 + 106, th.pe, 1);
    double y = kSetupY0 + 126;
    for (const auto& c : credits)
    {
        text (x, y, c[0], fUi, th.t1, 1, 0);
        text (x + 180, y, c[1], fUi, th.t3, 1, 0);
        y += 19;
    }
    text (x, kSetupY0 + 304, "Not affiliated with or endorsed by Lexicon or Harman.", fSmall, th.t3, 1, 0);
    drawButton (x, y0, x + 110, y1, "VAPOR", false, hot == 961);
    drawButton (kSetupX1 - 122, y0, x1, y1, "CLOSE", false, hot == 960);
}

void HexGui::drawHexTip()
{
    if (! tipOn) return;
    const std::string s = tipFor (tipId);
    if (s.empty()) return;
    Gfx& g = *gfx;
    double tw, tht;
    g.useFont (fUi); g.measure (s, tw, tht);
    const double tpw = tw + std::floor (16 * sc), tph = tht + std::floor (10 * sc);
    double tpx = rawX + std::floor (14 * sc), tpy = rawY + std::floor (20 * sc);
    if (tpx + tpw > g.width() - 2) tpx = std::max (2.0, g.width() - 2 - tpw);
    if (tpy + tph > g.height() - 2) tpy = std::max (2.0, rawY - std::floor (8 * sc) - tph);
    frr (tpx + 2, tpy + 3, tpx + tpw + 2, tpy + tph + 3, std::floor (5 * sc), { 0, 0, 0 }, 0.35);
    frr (tpx, tpy, tpx + tpw, tpy + tph, std::floor (5 * sc), pal.tip, 0.98);
    bord (tpx, tpy, tpx + tpw, tpy + tph, std::floor (5 * sc), std::max (1.0, std::floor (sc + 0.5)), th.pe, 0.6);
    g.set (th.t1.r, th.t1.g, th.t1.b, 1);
    g.x = tpx + std::floor (8 * sc); g.y = tpy + std::floor (5 * sc);
    g.drawString (s);
}

// Signal-flow layout

namespace
{
constexpr double kCardX0[4] = { 801.75, 24, 283.25, 542.5 };
constexpr double kCardX1[4] = { 1037, 259.25, 518.5, 777.75 };
constexpr double kPillX0 = 899, kGearX = 1026, kSaveX = 847, kLoadX = 874, kNoPill = 125;
constexpr double kLockX = 704, kLockY = 266, kLockDx = kLockX - (542.5 + 777.75) / 2;
constexpr double kCardY0 = 78, kCardY1 = 350, kBarY0 = 368, kBarY1 = 412, kPanelDy = 101;
}

void HexGui::layoutFlow()
{
    const double ce = (kCardX0[1] + kCardX1[1]) / 2, cl = (kCardX0[2] + kCardX1[2]) / 2, co = (kCardX0[3] + kCardX1[3]) / 2;
    knobs.push_back ({ 2, cl, 196, 56, 7, 127, 266, "Decay Time", fKnobBig });
    knobs.push_back ({ 0, co, 196, 56, 7, 127, 266, "Mix", fKnobBig });
    knobs.push_back ({ syncedKnob (10, 35, 36), ce, 196, 56, 7, 127, 266, "Pre-delay", fKnobBig });
    hits.push_back ({ ce + kLockDx - 11, kLockY - 12, ce + kLockDx + 11, kLockY + 12, 235 });
    nFace = knobs.size();
    sliders.push_back ({ 37, kCardX0[1] + 18, kCardX1[1] - 18, 322, "EARLY / LATE", false });
    sliders.push_back ({ 42, kCardX0[2] + 18, kCardX1[2] - 18, 322, "VERY LOW FREQ", false });
    sliders.push_back ({ 39, kCardX0[3] + 18, kCardX1[3] - 18, 322, "OUTPUT", false });
    hits.push_back ({ 352 + kPbx, 10, 390 + kPbx, 50, 313 });
    const double wide = bank.ready ? kNoPill : 0;
    hits.push_back ({ 720 + kPbx + wide, 10, 758 + kPbx + wide, 50, 314 });
    double cw = 120;
    if (gfx)
    {
        double tw, tht;
        gfx->useFont (fCaps);
        gfx->measure (categoryLabel(), tw, tht);
        cw = std::min (170.0, tw / sc);
    }
    hits.push_back ({ 396 + kPbx, 10, 396 + kPbx + cw + 28, 50, 312 });
    hits.push_back ({ 396 + kPbx + cw + 28, 10, 714 + kPbx + wide, 50, 315 });
    if (! bank.ready) hits.push_back ({ kPillX0, 16, kPillX0 + 108, 40, 901 });
    hits.push_back ({ kGearX - 12, 16, kGearX + 12, 40, 6100 });
    hits.push_back ({ kSaveX + wide - 12, 16, kSaveX + wide + 12, 40, 6101 });
    hits.push_back ({ kLoadX + wide - 12, 16, kLoadX + wide + 12, 40, 6102 });
    hits.push_back ({ kLockX - 11, kLockY - 12, kLockX + 11, kLockY + 12, 920 });
    const double by = (kBarY0 + kBarY1) / 2;
    hits.push_back ({ 515, by - 12, 545, by + 12, 330 });
    hits.push_back ({ 18, by - 12, 200, by + 12, expanded ? 417 : 332 });
    hits.push_back ({ 850, by - 12, 1026, by + 12, expanded ? 416 : 331 });
    hits.push_back ({ 1028, by - 12, 1050, by + 12, 247 });
    layoutSurround();
    if (expanded) layoutPanel (kPanelDy);
}

void HexGui::openChoiceMenu (int k)
{
    const auto names = host.choiceNames (k);
    if (names.size() < 2) return;
    const int n = (int) names.size(), cur = (int) std::lround (get (k) * (n - 1));
    if (! host.hasNativeMenus()) { host.beginEdit (k); host.setParam (k, (float) ((cur + 1) % n) / (float) (n - 1)); host.endEdit (k); return; }
    std::vector<MenuItem> items;
    items.push_back ({ "Propagation", 0, false, true });
    for (int i = 0; i < n; ++i) items.push_back ({ names[(size_t) i], 1 + i, i == cur, false });
    double x0 = 0, y1 = 0, w = 0;
    for (const Hit& h : hits) if (h.id == 7000 + k) { x0 = h.x0; y1 = h.y1; w = h.x1 - h.x0; }
    popup (items, gsx (x0), gsy (y1), std::max (w, 180.0) * sc, 0, [this, k, n] (int id) {
        if (id <= 0) return;
        host.beginEdit (k); host.setParam (k, (float) (id - 1) / (float) (n - 1)); host.endEdit (k);
    });
}

void HexGui::openDuckMenu()
{
    if (! host.hasNativeMenus()) return;
    const bool wet = get (81) >= 0.5f, sidechain = get (34) >= 0.5f;
    const auto attacks = host.choiceNames (33);
    const int attack = (int) std::lround (get (33) * (double) (attacks.size() - 1));
    std::vector<MenuItem> items;
    items.push_back ({ "Duck", 0, false, true });
    items.push_back ({ "Late (reverb and VLF)", 1, ! wet, false });
    items.push_back ({ "Wet (whole reverb)", 2, wet, false });
    items.push_back ({ "Triggered By", 0, false, true });
    items.push_back ({ "Main Input", 3, ! sidechain, false });
    items.push_back ({ "Sidechain Input", 4, sidechain, false });
    items.push_back ({ "Attack", 0, false, true });
    for (int i = 0; i < (int) attacks.size(); ++i) items.push_back ({ attacks[(size_t) i], 10 + i, i == attack, false });
    double x0 = 0, y1 = 0;
    for (const Hit& h : hits) if (h.id == 6200) { x0 = h.x0; y1 = h.y1; }
    popup (items, gsx (x0), gsy (y1), 180 * sc, 0, [this] (int id) {
        if (id <= 0) return;
        const int k = id >= 10 ? 33 : id <= 2 ? 81 : 34;
        const float v = id >= 10 ? (float) (id - 10) / (float) (host.choiceNames (33).size() - 1) : id == 2 || id == 4 ? 1.0f : 0.0f;
        host.beginEdit (k); host.setParam (k, v); host.endEdit (k);
    });
}

void HexGui::openOptionsMenu()
{
    if (! host.hasNativeMenus()) return;
    static constexpr int kOptionId = 2000, kParamId = 3000, kAboutId = 4001, kPackId = 4002;
    auto choice = [this] (const std::string& name, int which) { return MenuItem { name, kOptionId + which, host.option (which) }; };
    auto group = [] (const std::string& name, std::vector<MenuItem> children) { return MenuItem { name, 0, false, false, false, std::move (children) }; };
    std::vector<MenuItem> items;
    items.push_back ({ "All Instances", 0, false, true });
    {
        items.push_back (choice ("Light Theme", GuiOptions::kLight));
        std::vector<MenuItem> colours { choice ("Auto: Follows The Category", GuiOptions::kColour0) };
        std::string current = "Auto";
        for (int i = 1; i <= kNumAccents; ++i)
        {
            colours.push_back (choice (accentName (i), GuiOptions::kColour0 + i));
            if (colours.back().checked) current = accentName (i);
        }
        items.push_back (group ("Colour: " + current, std::move (colours)));
    }
    std::vector<MenuItem> fresh;
    if (bank.ready)
    {
        const std::string current = bank.programs[std::max (0, std::min (bank.numPrograms - 1, prog))].name;
        fresh.push_back (choice ("Start With " + current, GuiOptions::kStartCurrent));
        fresh.push_back (choice ("Start With The Default Program", GuiOptions::kStartBuiltIn));
    }
    fresh.push_back (choice ("Mix 100 % Wet", GuiOptions::kWet));
    items.push_back (group ("New Instances", std::move (fresh)));
    std::vector<MenuItem> keep;
    for (const auto& g : kKeepGroups) keep.push_back ({ g.name, 1 + g.group, host.option (GuiOptions::kKeep0 + g.group) });
    items.push_back (group ("Keep On Program Change", std::move (keep)));
    items.push_back ({ "This Instance", 0, false, true });
    items.push_back (group (host.option (GuiOptions::kWeaveFast) ? "Weave: Fast" : "Weave: Smooth",
                            { choice ("Smooth: 1.0", GuiOptions::kWeaveSmooth), choice ("Fast: 0.5", GuiOptions::kWeaveFast) }));
    items.push_back (group ("CPU", { choice ("Large Blocks (adds latency, keeps Weave)", GuiOptions::kLargeBlocks),
                                     choice ("Low CPU (adds latency, no Weave)", GuiOptions::kLowCpu),
                                     choice ("Half Rate Convolution", GuiOptions::kHalfRate) }));
    if (surroundView())
        items.push_back (group ("Surround", { { "Crossfeed To Centre", kParamId + GuiSurround::kToCentre, get (GuiSurround::kToCentre) >= 0.5f },
                                              { "Mono Input To Centre", kParamId + GuiSurround::kHardCentre, get (GuiSurround::kHardCentre) >= 0.5f },
                                              { "Flip Side / Rear", kParamId + GuiSurround::kFlip, get (GuiSurround::kFlip) >= 0.5f } }));
    items.push_back ({ "Numinous960", 0, false, true });
    if (offersPack()) items.push_back ({ "Vapor960 IR Pack ...", kPackId });
    items.push_back ({ "About Numinous960 ...", kAboutId });
    popup (items, gsx (785), gsy (40), 200 * sc, 0, [this] (int id) {
        if (id == kAboutId) aboutOpen = true;
        else if (id == kPackId) packOpen = true;
        else if (id >= kParamId) toggleParam (id - kParamId);
        else if (id == kOptionId + GuiOptions::kStartCurrent || id == kOptionId + GuiOptions::kStartBuiltIn
                 || id == kOptionId + GuiOptions::kWeaveSmooth || id == kOptionId + GuiOptions::kWeaveFast
                 || (id >= kOptionId + GuiOptions::kColour0 && id <= kOptionId + GuiOptions::kColour0 + kNumAccents))
            host.setOption (id - kOptionId, true);
        else if (id >= kOptionId) host.setOption (id - kOptionId, ! host.option (id - kOptionId));
        else if (id > 0) host.setOption (GuiOptions::kKeep0 + id - 1, ! host.option (GuiOptions::kKeep0 + id - 1));
    });
}


namespace
{
struct EqBand { const char* name; int on; int shapeK; int knobs[3]; const char* labels[3]; int n; };
const EqBand kEqBands[5] = {
    { "LO CUT", 48, -1, { 49, -1, -1 }, { "Frequency", "", "" }, 1 },
    { "LOW", 50, 51, { 53, 52, 54 }, { "Gain", "Frequency", "Q" }, 3 },
    { "MID", 55, -1, { 57, 56, 58 }, { "Gain", "Frequency", "Q" }, 3 },
    { "HIGH", 59, 60, { 62, 61, 63 }, { "Gain", "Frequency", "Q" }, 3 },
    { "HI CUT", 64, -1, { 65, -1, -1 }, { "Frequency", "", "" }, 1 } };
constexpr double kEqY0 = 426, kEqY1 = 568, kEqHy = 443;

void eqBandX (int b, double& x0, double& x1)
{
    const double gap = 10, total = 1040 - 22 - 4 * gap, unit = total / 11.8;
    double x = 22;
    for (int i = 0; i < 5; ++i)
    {
        const double w = (kEqBands[i].n == 1 ? 1.4 : 3.0) * unit;
        if (i == b) { x0 = x; x1 = x + w; return; }
        x += w + gap;
    }
}
}

void HexGui::layoutEqFlow()
{
    for (int b = 0; b < 5; ++b)
    {
        const EqBand& e = kEqBands[b];
        double x0, x1;
        eqBandX (b, x0, x1);
        const double slot = (x1 - x0) / e.n;
        for (int i = 0; i < e.n; ++i)
            knobs.push_back ({ e.knobs[i], x0 + slot * (i + 0.5), 510, 24, 4, 471, 549, e.labels[i], fLabel });
        hits.push_back ({ x1 - 48, kEqHy - 9, x1 - 10, kEqHy + 9, 200 + e.on });
        if (e.shapeK >= 0)
        {
            const double sx1 = x1 - 56, sx0 = sx1 - 60;
            const int base = 700 + 2 * e.shapeK;
            hits.push_back ({ sx0, kEqHy - 9, sx0 + 30, kEqHy + 9, base });
            hits.push_back ({ sx0 + 30, kEqHy - 9, sx1, kEqHy + 9, base + 1 });
        }
    }
}

void HexGui::drawEqShape (double cx, double cy, int kind, Rgb c)
{
    const double w = 9, h = 4;
    if (kind == 2)
    {
        line (cx - w, cy + h, cx - 3.5, cy + h, 1.6, c, 1);
        line (cx - 3.5, cy + h, cx, cy - h, 1.6, c, 1);
        line (cx, cy - h, cx + 3.5, cy + h, 1.6, c, 1);
        line (cx + 3.5, cy + h, cx + w, cy + h, 1.6, c, 1);
        return;
    }
    const double s = kind == 0 ? -1 : 1;
    line (cx - w, cy - s * h, cx - 2.5, cy - s * h, 1.6, c, 1);
    line (cx - 2.5, cy - s * h, cx + 2.5, cy + s * h, 1.6, c, 1);
    line (cx + 2.5, cy + s * h, cx + w, cy + s * h, 1.6, c, 1);
}

void HexGui::drawEqFlow()
{
    const bool master = get (47) >= 0.5f;
    const Rgb card = pal.panelCard, edge = pal.panelEdge;
    for (int b = 0; b < 5; ++b)
    {
        const EqBand& e = kEqBands[b];
        double x0, x1;
        eqBandX (b, x0, x1);
        roundRect (x0, kEqY0, x1, kEqY1, 10, edge, 1);
        roundRect (x0 + 1, kEqY0 + 1, x1 - 1, kEqY1 - 1, 9, card, 1);
        const bool on = get (e.on) >= 0.5f;
        text (x0 + 14, kEqHy, e.name, fCaps, on && master ? th.t1 : pal.dim, 1, 0);
        const int hid = 200 + e.on;
        drawButton (x1 - 48, kEqHy - 9, x1 - 10, kEqHy + 9, on ? "ON" : "OFF", on, hot == hid);
        if (e.shapeK >= 0)
        {
            const double sx1 = x1 - 56, sx0 = sx1 - 60, xm = sx0 + 30;
            const bool shelf = get (e.shapeK) >= 0.5f;
            const int base = 700 + 2 * e.shapeK;
            roundRect (sx0, kEqHy - 9, sx1, kEqHy + 9, 9, pal.pill, 1);
            if (shelf) roundRect (sx0, kEqHy - 9, xm, kEqHy + 9, 9, th.ac, 1);
            else roundRect (xm, kEqHy - 9, sx1, kEqHy + 9, 9, th.ac, 1);
            drawEqShape ((sx0 + xm) / 2, kEqHy, b == 1 ? 1 : 0, shelf ? th.dk : (hot == base ? th.t1 : th.t2));
            drawEqShape ((xm + sx1) / 2, kEqHy, 2, shelf ? (hot == base + 1 ? th.t1 : th.t2) : th.dk);
        }
    }
}

void HexGui::drawFlowBackground (int width, int height)
{
    Gfx& g = *gfx;
    const int key[5] = { width, height, expanded ? 1 : 0, light ? 1 : 0, colour };
    if (std::equal (key, key + 5, bgKey))
    {
        g.blit (7);
        return;
    }
    std::copy (key, key + 5, bgKey);
    g.setImage (7, width, height);
    g.setDest (7);
    const double hb = 60;
    for (int py = 0; py < (int) std::ceil (gsy (hb)); ++py)
    {
        const Rgb c = mixc (pal.hdrTop, pal.hdrBot, (py + 0.5) / gsy (hb));
        g.set (c.r, c.g, c.b, 1);
        g.rect (0, py, width, 1);
    }
    for (int py = (int) std::floor (gsy (hb)); py < (int) std::ceil (gsy (kBarY0)); ++py)
    {
        const double y = (py + 0.5) / sc;
        for (int px = 0; px < width; px += 1)
        {
            const double x = (px + 0.5 - ox) / sc;
            const double dx = (x - 530) / 470, dy = (y - 200) / 230;
            Rgb c = mixc (pal.mainEdge, pal.main, std::exp (-(dx * dx + dy * dy)));
            c = mixc (c, pal.mainLow, sstep ((y - 300) / 160));
            g.set (c.r, c.g, c.b, 1);
            g.pixel (px, py, 1);
        }
    }
    hline (0, kW, hb, { 0, 0, 0 }, pal.rule);
    const Rgb card = pal.card, edge = pal.cardEdge;
    for (int i = 0; i < 4; ++i)
    {
        roundRect (kCardX0[i], kCardY0, kCardX1[i], kCardY1, 12, edge, 1);
        roundRect (kCardX0[i] + 1, kCardY0 + 1, kCardX1[i] - 1, kCardY1 - 1, 11, card, 1);
    }
    fillRect (0, kBarY0, kW, kBarY1, pal.advBar, 1);
    hline (0, kW, kBarY0, { 0, 0, 0 }, pal.rule);
    if (expanded)
    {
        for (int py = (int) std::floor (gsy (kBarY1)); py < height; ++py)
        {
            const Rgb c = mixc (pal.panel, pal.panelBot, clampd (((py + 0.5) / sc - kBarY1) / 160, 0, 1));
            g.set (c.r, c.g, c.b, 1);
            g.rect (0, py, width, 1);
        }
        hline (0, kW, kBarY1, { 0, 0, 0 }, pal.rule * 2 / 3);
    }
    g.setDest (-1);
    g.blit (7);
}

void HexGui::drawStage (double x0, const char* name)
{
    text (x0 + 16, 100, name, fCaps, th.t2, 1, 0);
}

void HexGui::drawFlowMeter (int r, double x0, double y0, double x1, double y1, bool vertical)
{
    const double t = clampd (get (kMeterBase + r), 0, 1), pos = t * (kDots - 1);
    const double len = vertical ? y1 - y0 : x1 - x0, seg = len / kDots, gap = std::min (2.0, seg * 0.3);
    for (int j = 0; j < kDots; ++j)
    {
        const Rgb off = j < 18 ? pal.dotOff : pal.dotOffHi;
        const Rgb lit = j < 18 ? mixc (mixc (pal.main, th.ac, 0.55), th.ac, j / 17.0) : th.a2;
        const double f = t > 1e-4 ? clampd (pos - j + 1, 0, 1) : 0;
        const Rgb c = mixc (off, lit, f);
        if (vertical) roundRect (x0, y1 - (j + 1) * seg + gap / 2, x1, y1 - j * seg - gap / 2, 1.5, c, 1);
        else roundRect (x0 + j * seg + gap / 2, y0, x0 + (j + 1) * seg - gap / 2, y1, 1.5, c, 1);
    }
}

void HexGui::drawFlow()
{
    Gfx& g = *gfx;
    drawFlowBackground (g.width(), g.height());
    title (0, 24, 42, 24, th.su, 0, th.ti, 101.3);
    title (1, 24 + titleWidth (0, 24) + 13, 30, 12, th.su);
    double tagX = 24 + titleWidth (0, 24) + 13;
    const auto tag = [&] (const char* s)
    {
        text (tagX, 39, s, fCaps, th.ti, 1, 0);
        double tw, tht;
        g.measure (s, tw, tht);
        tagX += tw / sc;
    };
    tag ("VAPOR");
    vline (tagX + 4, 34, 44, th.ti, 0.5);
    tagX += 9;
    tag ("WEAVE TECHNOLOGY");

    const double wide = bank.ready ? kNoPill : 0;
    if (! bank.ready)
    {
        roundRect (kPillX0, 16, kPillX0 + 108, 40, 12, hot == 901 ? pal.hdrPillHot : pal.hdrPill, 1);
        line (kPillX0 + 10, 28, kPillX0 + 18, 28, 1.6, th.t3, 1);
        line (kPillX0 + 14, 24, kPillX0 + 14, 32, 1.6, th.t3, 1);
        text (kPillX0 + 26, 28, "ADD DATA", fCaps, th.t3, 1, 0);
    }
    drawGear (kGearX, 28, hot == 6100);
    drawTray (kSaveX + wide, 28, true, hot == 6101);
    drawTray (kLoadX + wide, 28, false, hot == 6102);
    for (int id : { 313, 314 })
    {
        const double x0 = (id == 313 ? 352 : 720 + wide) + kPbx;
        roundRect (x0, 10, x0 + 38, 50, 8, hot == id ? pal.pillSel : pal.pill, 1);
        drawChevron (x0 + 19, 30, id == 313 ? -1 : 1, th.ac, hot == id ? 1 : 0.85, 12);
    }
    roundRect (396 + kPbx, 10, 714 + kPbx + wide, 50, 8, pal.lcd, 1);
    double cx1 = 532 + kPbx;
    for (const Hit& h : hits) if (h.id == 312) cx1 = h.x1;
    if (hot == 312) roundRect (396 + kPbx, 10, cx1, 50, 8, mixc (pal.lcd, th.t1, 0.06), 1);
    vline (cx1, 18, 42, mixc (pal.lcd, th.t3, 0.35), 1);
    text ((396 + kPbx + cx1) / 2, 30, categoryLabel(), fCaps, hot == 312 ? th.t1 : th.t2, 1, 1);
    {
        cur = currentProgram();
        std::string pn = bank.programs[std::max (0, std::min (bank.numPrograms - 1, prog))].name;
        if (cur < 0) pn += " *";
        const double room = 714 + kPbx + wide - cx1 - 28;
        auto width = [this] (const std::string& t, int f) { double tw, tht; gfx->useFont (f); gfx->measure (t, tw, tht); return tw / sc; };
        int f = fLcdSmall;
        for (int cand : { fLcdSmall, fLcdTiny }) { f = cand; if (width (pn, cand) <= room) break; }
        if (width (pn, f) > room)
        {
            while (pn.size() > 1 && width (pn + "\xe2\x80\xa6", f) > room) pn.pop_back();
            pn += "\xe2\x80\xa6";
        }
        glowText ((cx1 + 714 + kPbx + wide) / 2, 31, pn, f, th.ac, hot == 315 ? 1 : 0.95, 1);
    }

    drawStage (kCardX0[0], "LEVELS");
    drawStage (kCardX0[1], "EARLY");
    drawStage (kCardX0[2], "LATE TAIL");
    drawStage (kCardX0[3], "OUTPUT");
    for (int i = 1; i < 3; ++i) drawChevron ((kCardX1[i] + kCardX0[i + 1]) / 2, (kCardY0 + kCardY1) / 2, 1, pal.dim, 0.8, 12);

    static const char* const ticks[6] = { "-60", "-24", "-12", "-6", "0", "+6" };
    static const int tickIdx[6] = { 0, 2, 3, 4, 6, 8 };
    static const char* const names[GuiMeters::kLevels] = { "IN", "OUT", "EARLY", "LATE", "VLF" };
    static const int order[GuiMeters::kLevels] = { GuiMeters::kIn, GuiMeters::kEarly, GuiMeters::kLate, GuiMeters::kVlf, GuiMeters::kOut };
    const double my0 = 130, my1 = 312, mseg = (my1 - my0) / kDots, step = 34;
    const double cm = (kCardX0[0] + kCardX1[0]) / 2 + 14;
    if (surroundView()) drawSurroundLevels();
    for (int i = 0; i < (surroundView() ? 0 : 6); ++i)
    {
        const double y = my1 - (tickIdx[i] * 3 + 0.5) * mseg;
        text (cm - 2 * step - 14, y, ticks[i], fTick, pal.dim, 0.9, 2);
    }
    for (int i = 0; i < (surroundView() ? 0 : (int) GuiMeters::kLevels); ++i)
    {
        const double cx = cm + (i - 2) * step;
        drawFlowMeter (order[i], cx - 7, my0, cx + 7, my1, true);
        text (cx, 332, names[order[i]], fTick, pal.dim, 1, 1);
    }

    for (const SliderDef& s : sliders) if (s.label) drawSlider (s, hot == 100 + s.k || dragK == s.k);

    const bool eq = panelTab == kEqTab;
    const double by = (kBarY0 + kBarY1) / 2;
    const Rgb advC = expanded && ! eq ? th.ac : (hot == 332 || hot == 417 ? th.t1 : pal.dim);
    const Rgb eqC = expanded && eq ? th.ac : (hot == 331 || hot == 416 ? th.t1 : pal.dim);
    text (24, by, "ADVANCED CONTROLS", fTab, advC, 1, 0);
    text (1022, by, "MASTER EQUALISER", fTab, eqC, 1, 2);
    drawPower (1039, by, 6, get (47) >= 0.5f, hot == 247);
    {
        const Rgb ac = hot == 330 ? th.a2 : (expanded ? th.ac : pal.dim);
        g.set (ac.r, ac.g, ac.b, 1);
        if (expanded) g.triangle (gsx (525), gsy (by + 2.5), gsx (535), gsy (by + 2.5), gsx (530), gsy (by - 2.5));
        else g.triangle (gsx (525), gsy (by - 2.5), gsx (535), gsy (by - 2.5), gsx (530), gsy (by + 2.5));
    }
    if (expanded) drawPanelBody (kPanelDy);

    const bool eqOff = get (47) < 0.5f;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const KnobDef& d = knobs[i];
        const bool idle = i >= nFace && eq && eqOff;
        drawKnob (d, hot == d.k || dragK == d.k, i >= nFace, idle ? 0.55 : 1.0);
    }
    {
        const double k1 = kx[1], y0 = ky[0];
        kx[1] = 2 * kLockX - kx[0];
        ky[0] = kLockY - 43;
        lockIcon (hot == 920);
        drawMetronome ((kCardX0[1] + kCardX1[1]) / 2 + kLockDx, kLockY, get (35) >= 0.5f, hot == 235);
        kx[1] = k1; ky[0] = y0;
    }
}

std::unique_ptr<AmbienceGui> makeGui (const Bank& bank, GuiHost& host)
{
    if (bank.variant == 2) return std::make_unique<HexGui> (bank, host);
    return std::make_unique<AmbienceGui> (bank, host);
}

int guiWidthFor (const Bank& bank) { return bank.variant == 2 ? HexGui::kW : AmbienceGui::kWidth; }
int guiHeightFor (const Bank& bank) { return bank.variant == 2 ? HexGui::kCollapsedH : AmbienceGui::heightFor (bank); }

// Surround

bool HexGui::surroundView() const { return get (kMeterBase + GuiMeters::kChannels) > 2.5f; }
unsigned HexGui::rowMaskNow() const { return (unsigned) std::lround (get (kMeterBase + GuiMeters::kMask)); }
int HexGui::wetParam (int row) const
{
    return (meterView == 2 ? GuiSurround::kTrim0 : meterView == 3 ? GuiSurround::kDelay0 : GuiSurround::kWidth0) + row;
}

void HexGui::openMeterMenu()
{
    if (! host.hasNativeMenus()) { meterView = (meterView + 1) % 5; return; }
    std::vector<MenuItem> items;
    items.push_back ({ "Audio Meters", 0, false, true });
    for (int i = 0; i < 5; ++i) items.push_back ({ kMeterViewNames[i], 1 + i, meterView == i, false });
    double x0 = 0, y1 = 0, w = 0;
    for (const Hit& h : hits) if (h.id == 6000) { x0 = h.x0; y1 = h.y1; w = h.x1 - h.x0; }
    popup (items, gsx (x0), gsy (y1), std::max (w, 150.0) * sc, 0, [this] (int id) { if (id > 0) meterView = id - 1; });
}

namespace
{
int rowCount (unsigned mask)
{
    int n = 0;
    for (int r = 0; r < GuiSurround::kNumRows; ++r) n += (mask >> r) & 1u;
    return std::max (1, n);
}
double flowStep (int n) { return std::min (44.0, 176.0 / (n + 3.75)); }
double flowY (int n, double u) { return 154 + u * flowStep (n); }
double flowBar (int n) { return clampd (flowStep (n) * 0.2, 6, 9) / 2; }
}

void HexGui::layoutSurround()
{
    if (! surroundView()) return;
    const double x0 = kCardX0[0], x1 = kCardX1[0];
    hits.push_back ({ x1 - 106, 90, x1 - 14, 110, 6000 });
    if (meterView < 2) return;
    const unsigned mask = rowMaskNow();
    int i = 0;
    for (int r = 0; r < GuiSurround::kNumRows; ++r)
    {
        if (! (mask & (1u << r))) continue;
        const double y = flowY (rowCount (mask), i);
        ++i;
        if (meterView == 4 && r == 1) continue;
        sliders.push_back ({ wetParam (r), x0 + 74, x1 - 62, y, nullptr, false });
    }
}


void HexGui::drawSurroundLevels()
{
    const double x0 = kCardX0[0], x1 = kCardX1[0], mx0 = x0 + 74, mx1 = x1 - 16;
    for (const Hit& h : hits)
        if (h.id == 6000)
        {
            roundRect (h.x0, h.y0, h.x1, h.y1, 10, hot == 6000 ? pal.pillSel : pal.pill, 1);
            text ((h.x0 + h.x1) / 2 - 5, (h.y0 + h.y1) / 2, kMeterViewShort[meterView], fTick, th.t2, 1, 1);
            const Rgb c = th.t3;
            gfx->set (c.r, c.g, c.b, 1);
            gfx->triangle (gsx (h.x1 - 16), gsy (98), gsx (h.x1 - 8), gsy (98), gsx (h.x1 - 12), gsy (103));
        }
    const unsigned mask = rowMaskNow();
    const int n = rowCount (mask);
    const double bh = flowBar (n);
    int i = 0;
    for (int r = 0; r < GuiSurround::kNumRows; ++r)
    {
        if (! (mask & (1u << r))) continue;
        const double y = flowY (n, i++);
        text (x0 + 16, y, kRowNames[r], fTick, pal.label, 1, 0);
        if (meterView < 2)
        {
            drawFlowMeter ((meterView == 0 ? GuiMeters::kInRow0 : GuiMeters::kOutRow0) + r, mx0, y - bh, mx1, y + bh, false);
            continue;
        }
        if (meterView == 4 && r == 1) { text (x1 - 14, y, "N/A", fTick, pal.dim, 1, 2); continue; }
        const int k = wetParam (r);
        const double v = clampd (get (k), 0, 1), sx0 = mx0, sx1 = x1 - 62;
        const bool hv = hot == 100 + k || dragK == k;
        roundRect (sx0, y - 2, sx1, y + 2, 2, pal.sliderTrack, 1);
        if (v > 0.002) roundRect (sx0, y - 2, sx0 + (sx1 - sx0) * v, y + 2, 2, mulc (th.ac, 0.9), 1);
        disc (sx0 + (sx1 - sx0) * v, y, hv ? 5.6 : 5, mixc (th.ac, { 1, 1, 1 }, 0.08), mulc (th.ac, 0.92), 1);
        text (x1 - 14, y, host.valueText (k, v), fTick, th.ac, 1, 2);
    }
    static const char* const heads[5] = { "INPUT \xc2\xb7 BY SPEAKER ROW", "OUTPUT \xc2\xb7 BY SPEAKER ROW", "WET TRIM \xc2\xb7 BY SPEAKER ROW",
                                          "WET DELAY \xc2\xb7 BY SPEAKER ROW", "WET WIDTH \xc2\xb7 BY SPEAKER ROW" };
    text (x0 + 16, 125, heads[meterView], fTick, pal.dim, 1, 0);
    text (x0 + 16, flowY (n, n + 0.05), "WET \xc2\xb7 ALL SPEAKERS", fTick, pal.dim, 1, 0);
    static const char* const dn[3] = { "EARLY", "LATE", "VLF" };
    for (int j = 0; j < 3; ++j)
    {
        const double y = flowY (n, n + 1 + j);
        text (x0 + 16, y, dn[j], fTick, pal.label, 1, 0);
        drawFlowMeter (GuiMeters::kEarly + j, mx0, y - bh, mx1, y + bh, false);
    }
    static const char* const ticks[5] = { "-60", "-24", "-6", "0", "+6" };
    static const int tickIdx[5] = { 0, 2, 4, 6, 8 };
    const double seg = (mx1 - mx0) / kDots, ty = flowY (n, n + 3.7);
    text (x0 + 16, ty, "dB", fTick, pal.dim, 0.75, 0);
    for (int t = 0; t < 5; ++t)
        text (mx0 + (tickIdx[t] * 3 + 0.5) * seg, ty, ticks[t], fTick, pal.dim, 0.9, 1);
}

// Advanced controls

std::vector<HexGui::Section> HexGui::sections() const
{
    struct Part { double slots; const char* name; };
    const std::vector<Part> parts { { 1.25, "REFLECTIONS" }, { 2, "DELAY" }, { 2, "ROLL-OFF" }, { 4, "" } };
    const double left = 22, right = 1040, gap = 10;
    double total = 0;
    for (const auto& p : parts) total += p.slots;
    const double slot = (right - left - gap * (double) (parts.size() - 1)) / total;
    std::vector<Section> out;
    double x = left;
    for (const auto& p : parts)
    {
        out.push_back ({ x, x + p.slots * slot, p.name });
        x += p.slots * slot + gap;
    }
    return out;
}

const char* HexGui::groupName (int i) const
{
    if (i == kGroupDecay) return "DECAY MULTIPLIERS";
    if (i == kGroupMotion) return "MOTION";
    return i == kGroupDuck ? "DUCKER" : "SURROUND";
}

void HexGui::layoutAdvanced (double)
{
    if (groupTab == kGroupSurround && ! surroundView()) groupTab = kGroupDecay;
    const double ky0 = 510, kr = 24, ly = 471, vy = 549, hy = kEqHy;
    auto knobAt = [&] (int k, double x, const char* label) { knobs.push_back ({ k, x, ky0, kr, 4, ly, vy, label, fLabel }); };
    auto syncAt = [&] (int k, double x) { hits.push_back ({ x - 11, vy - 11, x + 11, vy + 11, 200 + k }); };
    const auto parts = sections();
    auto at = [&] (size_t s, double slot, double slots) { return parts[s].x0 + (parts[s].x1 - parts[s].x0) * (slot + 0.5) / slots; };
    size_t s = 0;
    knobAt (23, at (s++, 0, 1), "Pattern");
    knobAt (syncedKnob (26, 28, 29), at (s, 0, 2), "Time");
    syncAt (28, at (s, 0, 2) - 39);
    knobAt (27, at (s++, 1, 2), "Level");
    knobAt (24, at (s, 0, 2), "Reflections");
    knobAt (25, at (s++, 1, 2), "Reverb");

    static const int order[] = { kGroupDecay, kGroupDuck, kGroupMotion, kGroupSurround };
    const int n = surroundView() ? 4 : 3;
    const double x0 = parts[s].x0;
    double w[4] = {};
    for (int i = 0; i < n; ++i)
    {
        double tw, th0;
        gfx->useFont (fCaps);
        gfx->measure (groupName (order[i]), tw, th0);
        w[i] = tw / sc + (order[i] == kGroupDuck ? 42 : 24);
    }
    double x = x0 + 2;
    for (int i = 0; i < n; ++i)
    {
        hits.push_back ({ x, hy - 10, x + w[i], hy + 10, 420 + order[i] });
        if (order[i] == kGroupDuck)
        {
            const double px = x + w[i] - 19;
            hits.push_back ({ px - 9, hy - 10, px + 9, hy + 10, 231 });
        }
        x += w[i];
    }

    if (groupTab == kGroupDecay)
    {
        knobAt (3, at (s, 0, 4), "Low Freq");
        knobAt (4, at (s, 1, 4), "Multiplier");
        knobAt (5, at (s, 2, 4), "High Freq");
        knobAt (6, at (s, 3, 4), "Multiplier");
    }
    else if (groupTab == kGroupMotion)
    {
        knobAt (78, at (s, 0, 3), "Spin");
        knobAt (79, at (s, 1, 3), "Wander");
        knobAt (80, at (s, 2, 3), "Depth");
    }
    else if (groupTab == kGroupDuck)
    {
        knobAt (45, at (s, 0, 5), "Threshold");
        knobAt (44, at (s, 1, 5), "Ratio");
        knobAt (46, at (s, 2, 5), "Release");
        knobAt (32, at (s, 3, 5), "Trim");
        hits.push_back ({ at (s, 4, 5) - 26, ly - 10, at (s, 4, 5) + 26, ly + 10, 6200 });
    }
    else
    {
        hits.push_back ({ at (s, 0, 3) - 64, ky0 - 12, at (s, 0, 3) + 64, ky0 + 12, 7000 + GuiSurround::kMode });
        knobAt (GuiSurround::kXfeed, at (s, 1, 3), "Crossfeed");
        knobAt (GuiSurround::kXdelay, at (s, 2, 3), "Crossfeed Delay");
    }
}

void HexGui::drawAdvanced (double)
{
    const double hy = kEqHy, ly = 471;
    const auto parts = sections();
    for (const auto& p : parts)
    {
        roundRect (p.x0, kEqY0, p.x1, kEqY1, 10, pal.panelEdge, 1);
        roundRect (p.x0 + 1, kEqY0 + 1, p.x1 - 1, kEqY1 - 1, 9, pal.panelCard, 1);
        text (p.x0 + 14, hy, p.name, fCaps, th.t1, 1, 0);
    }
    for (const Hit& h : hits)
    {
        const double cx = (h.x0 + h.x1) / 2, cy = (h.y0 + h.y1) / 2;
        const bool hov = hot == h.id;
        if (h.id >= 420 && h.id < 424)
        {
            const bool sel = h.id - 420 == groupTab;
            const double tx = cx - (h.id - 420 == kGroupDuck ? 9 : 0);
            text (tx, cy, groupName (h.id - 420), fCaps, sel ? th.ac : hov ? th.t1 : pal.dim, 1, 1);
        }
        else if (h.id == 231) drawPower (cx, cy, 5.5, get (31) >= 0.5f, hov);
        else if (h.id == 6200) drawReduction (cx, ly, ly + 17, 551);
        else if (h.id == 7000 + GuiSurround::kMode)
        {
            text (cx, ly, "Propagation", fLabel, pal.label, 1, 1);
            static const char* const modes[] = { "FULL SURROUND", "TS PLANES", "TS PLANES + LCR", "ALL EXCEPT L/R", "NATURAL", "STRONG", "LOCALISE", "OFF" };
            const int last = (int) std::size (modes) - 1;
            drawButton (h.x0, h.y0, h.x1, h.y1, modes[(int) std::lround (get (GuiSurround::kMode) * last)], false, hov);
        }
        else if (h.id == 228) drawMetronome (cx, cy, get (h.id - 200) >= 0.5f, hov);
    }
}

void HexGui::drawReduction (double cx, double labelY, double y0, double y1)
{
    const Rgb c = hot == 6200 ? th.t1 : pal.label;
    text (cx - 5, labelY, "GR", fLabel, c, 1, 1);
    gfx->set (c.r, c.g, c.b, 1);
    gfx->triangle (gsx (cx + 9), gsy (labelY - 2), gsx (cx + 17), gsy (labelY - 2), gsx (cx + 13), gsy (labelY + 2.5));
    static const char* const ticks[6] = { "0", "-6", "-12", "-18", "-24", "-30" };
    for (int i = 0; i < 6; ++i) text (cx + 3, y0 + (y1 - y0) * i / 5, ticks[i], fTick, pal.dim, 0.9, 2);
    roundRect (cx + 11, y0, cx + 15, y1, 2, pal.trackPanel, 1);
    const double v = clampd (get (kMeterBase + GuiMeters::kGr), 0, 1);
    if (v > 0.01) roundRect (cx + 11, y0, cx + 15, y0 + (y1 - y0) * v, 2, th.ac, 1);
}

void HexGui::drawTray (double cx, double cy, bool up, bool hov)
{
    const Rgb c = hov ? th.t1 : th.t3;
    const double d = up ? -1 : 1, tip = cy - 2 + d * 4.5;
    line (cx - 3.5, cy - 1, cx - 7, cy - 1, 1.4, c, 1);
    line (cx + 3.5, cy - 1, cx + 7, cy - 1, 1.4, c, 1);
    line (cx - 7, cy - 1, cx - 7, cy + 7, 1.4, c, 1);
    line (cx + 7, cy - 1, cx + 7, cy + 7, 1.4, c, 1);
    line (cx - 7, cy + 7, cx + 7, cy + 7, 1.4, c, 1);
    line (cx, cy - 6.5, cx, cy + 2.5, 1.4, c, 1);
    line (cx - 3, tip - d * 3, cx, tip, 1.4, c, 1);
    line (cx + 3, tip - d * 3, cx, tip, 1.4, c, 1);
}

void HexGui::drawMetronome (double cx, double cy, bool on, bool hov)
{
    const Rgb c = on ? th.ac : hov ? th.t1 : th.t3;
    line (cx - 2.2, cy - 6, cx + 2.2, cy - 6, 1.3, c, 1);
    line (cx - 2.2, cy - 6, cx - 5.2, cy + 6, 1.3, c, 1);
    line (cx + 2.2, cy - 6, cx + 5.2, cy + 6, 1.3, c, 1);
    line (cx - 5.2, cy + 6, cx + 5.2, cy + 6, 1.3, c, 1);
    line (cx, cy + 3, cx + 5.6, cy - 5, 1.3, c, 1);
}

void HexGui::drawGear (double cx, double cy, bool hov)
{
    const Rgb c = hov ? th.t1 : th.t3;
    const double lw = std::max (1.0, 1.4 * sc);
    ann (gsx (cx), gsy (cy), 3.2 * sc - lw, 3.2 * sc, -kPi, kPi, c, 1);
    for (int i = 0; i < 8; ++i)
    {
        const double a = i * kPi / 4;
        line (cx + 5 * std::cos (a), cy + 5 * std::sin (a), cx + 7.6 * std::cos (a), cy + 7.6 * std::sin (a), 2.2, c, 1);
    }
    ann (gsx (cx), gsy (cy), 5.2 * sc - lw, 5.2 * sc, -kPi, kPi, c, 1);
}

}
