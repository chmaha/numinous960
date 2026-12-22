// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Gfx.hpp"

#include <string>

namespace ambience
{

struct BankProgram
{
    const char* name;
    int cat;
    float v[69];
};

struct TitleData
{
    const int* off;
    const int* num;
    const float* w;
    const float* y0;
    const float* y1;
    const float* edges;
    float cap;
};

struct Bank
{
    const BankProgram* programs;
    int numPrograms;
    const char* const* cats;
    int numCats;
    const TitleData* title;
    int variant;
    int numParams;
    int numSets;
    const char* const* setNames;
    const int* catSet;
    bool ready, canBuildPack;
};

namespace SetupAction { enum { kChooseFile, kOpenWebsite, kBuildPack, kStopPack }; }

struct PackState
{
    enum { kIdle, kBuilding, kChecking, kStopped, kDone, kFailed };
    int phase = kIdle;
    int done = 0, total = 0;
    std::string size, left, message, file;
    bool started = false, outdated = false;
};

struct MenuItem
{
    std::string text;
    int id = 0;
    bool checked = false;
    bool header = false;
    bool newColumn = false;
    std::vector<MenuItem> children = {};
};

class GuiHost
{
public:
    virtual ~GuiHost() = default;
    virtual float param (int k) const = 0;
    virtual void beginEdit (int k) = 0;
    virtual void setParam (int k, float v) = 0;
    virtual void endEdit (int k) = 0;
    virtual void programChanged (int p) = 0;
    virtual void lockChanged (bool on) = 0;
    virtual double sampleRate() const = 0;
    virtual void setCursorHidden (bool hidden) = 0;
    virtual void requestSize (int, int) {}
    virtual bool hasNativeMenus() const { return false; }
    virtual bool showMenu (const std::vector<MenuItem>&, double, double, double, double, std::function<void (int)>) { return false; }
    virtual bool globalFlag (int) const { return false; }
    virtual void setGlobalFlag (int, bool) {}
    virtual std::string valueText (int, double) const { return {}; }
    virtual float defaultValue (int) const { return 0; }
    virtual double centre (int) const { return 0; }
    virtual std::vector<std::string> choiceNames (int) const { return {}; }
    virtual bool option (int) const { return false; }
    virtual void setOption (int, bool) {}
    virtual std::string statusText() const { return {}; }
    virtual std::string setupMessage() const { return {}; }
    virtual void setupAction (int) {}
    virtual PackState packState() const { return {}; }
    virtual void presetAction (bool) {}
};

struct GuiInput
{
    double mouseX = -1000, mouseY = -1000;
    bool left = false;
    bool right = false;
    bool ctrl = false;
    double wheel = 0;
    double now = 0;
};

class AmbienceGui
{
public:
    static constexpr int kWidth = 1060;
    static constexpr int kHeight = 540;
    static int heightFor (const Bank& b) { return b.variant == 2 ? 800 : 540; }
    virtual int designHeight() const { return heightFor (bank); }
    virtual int designWidth() const { return kWidth; }

    AmbienceGui (const Bank& bank, GuiHost& host);
    virtual ~AmbienceGui() = default;

    void setProgram (int p) { prog = p; }
    void bankChanged() { lprog = -1; cat = 0; }
    bool wide() const { return bank.variant == 0; }
    double wx (double x) const { return wide() ? 14 + (x - 286) * (1032.0 / 760.0) : x; }
    void setLock (bool on) { lock = on; }
    int program() const { return prog; }
    bool locked() const { return lock; }
    void menuColours (uint32_t& bg, uint32_t& fg, uint32_t& hiBg, uint32_t& hiFg, uint32_t& head) const;

    virtual bool update (const GuiInput& in);
    virtual void draw (Gfx& g, int width, int height);
    virtual bool wantsTimer() const;
    virtual void setLookStyle (int) {}

    struct Rgb { double r, g, b; };
    static constexpr int kNumAccents = 9;
    static const char* accentName (int accent);
    int accent() const { return colour; }

protected:
    struct Theme
    {
        Rgb bg0, bg1, pn, pe, bx, ac, a2, t1, t2, t3, kr, kb, kh, kc, ti, su, dk, hv;
    };

    double gsx (double x) const { return ox + x * sc; }
    double gsy (double y) const { return y * sc; }
    float get (int k) const { return host.param (k); }

    void applyTheme();
    int sectionAccent() const;
    void rspan (double x0, double y0, double x1, double y1, double rad, double yc);
    void span (double lx, double rx, int j, double a);
    void frr (double x0, double y0, double x1, double y1, double rad, Rgb c, double a);
    void bord (double x0, double y0, double x1, double y1, double rad, double t, Rgb c, double a);
    void text (double x, double y, const std::string& s, int fnt, Rgb c, double a, int ctr);
    void ann (double cx, double cy, double ri, double ro, double aa, double ab, Rgb c, double al);
    void bar (double x0, double y0, double x1, double y1, double w);
    void title (int sid, double x, double y, double cap, Rgb c, double splitAt = -1.0, Rgb after = {}, double fadeAt = 1e9);
    double titleWidth (int sid, double cap) const { return bank.title->w[sid] * cap / bank.title->cap; }
    void panel (double x, double y, double w, double h, const char* ttl);
    void section (double x0, double x1, double y, const char* ttl);
    void knob (int k, bool hov);
    void holdButton (bool hov);
    void lockIcon (bool hov);

    std::string valueText (int k, double v) const;

    void load (int p);
    int currentProgram() const;
    void filter();
    void setValue (int k, float v);
    bool lockedParam (int k) const { return (bank.variant == 2 && k >= 44 && k < 66) || (lock && (k == 0 || (k == 1 && bank.variant == 0))); }

    const Bank& bank;
    GuiHost& host;
    Gfx* gfx = nullptr;
    Theme th {};

    int prog = 0;
    bool lock = false;

    double sc = 1, ox = 0;
    int cw0 = -1, ch0 = -1;
    bool themeReady = false, light = false;
    int colour = 1;
    bool staticDirty = true;
    int fontScaleKey = -1;

    double mx = -1000, my = -1000, rawX = 0, rawY = 0;
    bool md = false, lmd = false;
    double lastClick = -10, lcx = 0, lcy = 0;
    int hk = -1, hc = -1, hl = -1;
    bool hpb = false, hpl = false, hpr = false, hlk = false, hth = false, inList = false, hsb = false;
    double sbGrab = 0;
    int drag = 0, dk = -1;
    double dy = 0, dt = 0;
    int cat = 0, scr = 0, lprog = -1;
    int fl[1024] = {};
    int nfl = 0;
    int ly0 = 0, lrow = 20, ln = 0;
    void thumb (double& y0, double& h) const;
    int cur = 0;
    int tid = -1, tlast = -1;
    double tt0 = 0, now = 0;
    bool tipShown = false;

    int menu = 0, menuAuthor = -1, menuHover = -1;

    double kx[160] = {}, ky[160] = {}, kc[160] = {};
    const char* kl[160] = {};
    int set = 0, hs = -1;
    double pbx = 376;
    int vc[64] = {};
    int nvc = 0;
    void visibleCats();
    void menuGeom (int n, int menuRow, double& x0, double& top, int& cols, int& rows, double& cw) const;
    int setOf (int p) const { return bank.catSet ? bank.catSet[bank.programs[p].cat] : 0; }
    double pillTop() const { return bank.numSets > 1 ? 120 : 94; }
    double krad = 21;
    double rl = 0, rr = 0, rcov = 0;
};

}
