// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include <cstring>
#include "AmbienceGui.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <cstdio>

namespace ambience
{

namespace
{
constexpr double kPi = 3.14159265358979323846;

double clampd (double x, double a, double b) { return std::min (b, std::max (a, x)); }


}

AmbienceGui::AmbienceGui (const Bank& b, GuiHost& h) : bank (b), host (h)
{
    auto ctl = [this] (int k, double x, double y, double c, const char* l) { kx[k] = wx (x); ky[k] = y; kc[k] = c; kl[k] = l; };
    const double r1 = 316, r2 = 446;
    ctl (2, 335, r1, 0, "TIME"); ctl (7, 407, r1, 0, "SIZE"); ctl (20, 479, r1, 0, "DIFFUSION");
    ctl (8, 551, r1, 0, "QUALITY"); ctl (15, 623, r1, 0, "SEED");
    ctl (10, 708, r1, 0, "PRE-DELAY"); ctl (9, 780, r1, 0, "WIDTH"); ctl (0, 852, r1, 0, "DRY");
    ctl (1, 924, r1, 0, "WET"); ctl (16, 996, r1, 0, "HOLD");
    ctl (3, 327, r2, 0, "LOW FREQ"); ctl (4, 393, r2, 0.6241961, "LOW MULT");
    ctl (5, 459, r2, 0, "HIGH FREQ"); ctl (6, 525, r2, 0.6241961, "HIGH MULT");
    ctl (11, 605, r2, 0, "LOW FREQ"); ctl (12, 671, r2, 0.75, "LOW CUT");
    ctl (13, 737, r2, 0, "HIGH FREQ"); ctl (14, 803, r2, 0.75, "HIGH CUT");
    ctl (17, 878, r2, 0, "AMOUNT"); ctl (18, 942, r2, 0, "ATTACK"); ctl (19, 1006, r2, 0, "RELEASE");
    if (bank.variant == 1)
    {
        kl[0] = "MIX"; kl[1] = "LEVEL"; kl[15] = "VARIATION";
        kc[1] = 2.0 / 3.0;
        lock = true;
    }
    if (bank.variant == 2)
    {
        const double r3y = 576;
        ctl (10, 744, r1, 0, "PRE-DELAY"); ctl (9, 816, r1, 0, "WIDTH"); ctl (0, 888, r1, 0, "MIX");
        ctl (1, 960, r1, 2.0 / 3.0, "LEVEL"); ctl (15, 623, r1, 0, "VARIATION");
        ctl (3, 371, r2, 0, "LOW FREQ"); ctl (4, 443, r2, 0.6241961, "LOW MULT");
        ctl (5, 515, r2, 0, "HIGH FREQ"); ctl (6, 587, r2, 0.8120944, "HIGH MULT");
        ctl (11, 744, r2, 0, "LOW FREQ"); ctl (12, 816, r2, 0.5, "LOW GAIN");
        ctl (13, 888, r2, 0, "HIGH FREQ"); ctl (14, 960, r2, 0.5, "HIGH GAIN");
        ctl (17, 360, r3y, 0, "AMOUNT"); ctl (18, 426, r3y, 0, "ATTACK"); ctl (19, 492, r3y, 0, "RELEASE");
        ctl (21, 671, r3y, 0, "DEPTH"); ctl (22, 737, r3y, 0, "RATE");
        ctl (16, 942, r3y, 0, "FREEZE");
        const double r4y = 706;
        ctl (24, 352, r4y, 0, "DELAY"); ctl (25, 440, r4y, 0, "SIZE"); ctl (26, 528, r4y, 0, "SHAPE");
        ctl (33, 616, r4y, 0, "SPACING"); ctl (28, 704, r4y, 0, "WIDTH"); ctl (32, 792, r4y, 0, "HIGH CUT");
        ctl (37, 942, r4y, 0.5, "EARLY / LATE");
        lock = true;
    }
    pbx = std::max (376.0, std::ceil (24 + titleWidth (0, 26) + 14 + titleWidth (1, 13) + 18));
    visibleCats();
    filter();
}

void AmbienceGui::menuGeom (int n, int menuRow, double& x0, double& top, int& cols, int& rows, double& cw) const
{
    const int rowsMax = std::max (1, (designHeight() - 56) / 20);
    cols = std::max (1, std::min (3, (n + rowsMax - 1) / rowsMax));
    rows = (n + cols - 1) / cols;
    cw = cols == 1 ? 210 : 165;
    x0 = std::min (pbx + 170, kWidth - 8 - cols * cw);
    top = clampd (48 + (menuRow - 1) * 22, 48, designHeight() - 8 - rows * 20);
}

void AmbienceGui::visibleCats()
{
    nvc = 0;
    vc[nvc++] = 0;
    for (int c = 1; c < bank.numCats && nvc < 64; ++c)
        if (! bank.catSet || bank.catSet[c] == set) vc[nvc++] = c;
}

// Theme

namespace
{
constexpr AmbienceGui::Rgb hex (unsigned v) { return { (v >> 16 & 255) / 255.0, (v >> 8 & 255) / 255.0, (v & 255) / 255.0 }; }
struct Accent { const char* section; const char* name; AmbienceGui::Rgb dark, light; };
constexpr Accent kAccents[] = {
    { "Halls",             "Blue",    hex (0x70b8ff), hex (0x0d74ce) },
    { "Stage and Hall",    "Iris",    hex (0xb1a9ff), hex (0x5753c6) },
    { "Chambers",          "Purple",  hex (0xd19dff), hex (0x8145b5) },
    { "Stage and Chamber", "Crimson", hex (0xff92ad), hex (0xcb1d63) },
    { "Rooms",             "Green",   hex (0x3dd68c), hex (0x218358) },
    { "Plates",            "Slate",   hex (0xb0b4ba), hex (0x60646c) },
    { "Ambience",          "Teal",    hex (0x0bd8b6), hex (0x008573) },
    { "Effect Spaces",     "Red",     hex (0xff9592), hex (0xce2c31) },
    { "Real Places",       "Brown",   hex (0xdbb594), hex (0x815e46) } };
static_assert (std::size (kAccents) == AmbienceGui::kNumAccents);
}

const char* AmbienceGui::accentName (int accent) { return kAccents[std::clamp (accent, 1, kNumAccents) - 1].name; }

int AmbienceGui::sectionAccent() const
{
    if (! bank.ready || prog < 0 || prog >= bank.numPrograms) return 1;
    std::string section = bank.cats[bank.programs[prog].cat];
    section.erase (section.find_last_not_of (" 0123456789") + 1);
    for (int i = 0; i < kNumAccents; ++i)
        if (section == kAccents[i].section) return i + 1;
    return 1;
}

void AmbienceGui::menuColours (uint32_t& bg, uint32_t& fg, uint32_t& hiBg, uint32_t& hiFg, uint32_t& head) const
{
    AmbienceGui& self = const_cast<AmbienceGui&> (*this);
    const Theme saved = th;
    self.applyTheme();
    const auto pack = [] (Rgb c) {
        const auto q = [] (double v) { return (uint32_t) std::lround (std::clamp (v, 0.0, 1.0) * 255.0); };
        return 0xff000000u | (q (c.r) << 16) | (q (c.g) << 8) | q (c.b);
    };
    bg = pack (th.pn); fg = pack (th.t1); hiBg = pack (th.ac); hiFg = pack (th.bg1); head = pack (th.ac);
    self.th = saved;
}

void AmbienceGui::applyTheme()
{
    const Accent& a = kAccents[std::clamp (colour, 1, kNumAccents) - 1];
    const Rgb ac = light ? a.light : a.dark;
    const double mean = (ac.r + ac.g + ac.b) / 3.0;
    const auto tint = [&] (double grey, double amount) {
        return Rgb { grey + (ac.r - mean) * amount, grey + (ac.g - mean) * amount, grey + (ac.b - mean) * amount };
    };
    const auto towards = [&] (double v, double t) { return Rgb { ac.r + (v - ac.r) * t, ac.g + (v - ac.g) * t, ac.b + (v - ac.b) * t }; };
    if (light)
    {
        th = { tint (0.86, 0.05), { 1, 1, 1 }, { 1, 1, 1 }, { 0.55, 0.55, 0.59 },
               { 1, 1, 1 }, ac, towards (0, 0.3), { 0.15, 0.15, 0.17 },
               { 0.22, 0.22, 0.25 }, { 0.37, 0.37, 0.41 }, { 0.1, 0.1, 0.11 }, { 0.24, 0.24, 0.25 },
               { 0.3, 0.3, 0.31 }, { 0.18, 0.18, 0.19 }, { 0.15, 0.15, 0.17 }, ac,
               { 1, 1, 1 }, tint (0.86, 0.08) };
        return;
    }
    th = { tint (0.171, 0.044), tint (0.068, 0.05), tint (0.098, 0.058), tint (0.46, 0.2),
           tint (0.077, 0.063), ac, towards (1, 0.45), { 0.91, 0.906, 0.918 },
           { 0.78, 0.776, 0.784 }, { 0.522, 0.518, 0.537 }, { 0.063, 0.063, 0.078 }, { 0.2, 0.2, 0.2 },
           { 0.26, 0.26, 0.27 }, { 0.14, 0.14, 0.15 }, { 0.91, 0.906, 0.918 }, ac,
           tint (0.075, 0.15), tint (0.233, 0.18) };
}

// Primitives

void AmbienceGui::rspan (double x0, double y0, double x1, double y1, double rad, double yc)
{
    double d = yc < y0 + rad ? y0 + rad - yc : yc > y1 - rad ? yc - (y1 - rad) : 0;
    rcov = std::max (0.0, std::min (1.0, rad - d + 0.5));
    d = std::min (rad, d);
    const double ins = rad - std::sqrt (std::max (0.0, rad * rad - d * d));
    rl = x0 + ins; rr = x1 - ins;
}

void AmbienceGui::span (double lx, double rx, int j, double a)
{
    Gfx& g = *gfx;
    const double lc = std::ceil (lx), rc = std::floor (rx);
    if (rc >= lc)
    {
        g.a = a; if (rc > lc) g.rect (lc, j, rc - lc, 1);
        if (lc - lx > 0) { g.a = a * (lc - lx); g.rect (lc - 1, j, 1, 1); }
        if (rx - rc > 0) { g.a = a * (rx - rc); g.rect (rc, j, 1, 1); }
    }
    else if (rx > lx) { g.a = a * (rx - lx); g.rect (std::floor (lx), j, 1, 1); }
}

void AmbienceGui::frr (double x0, double y0, double x1, double y1, double rad, Rgb c, double a0)
{
    x0 = std::floor (x0 + 0.5); y0 = std::floor (y0 + 0.5); x1 = std::floor (x1 + 0.5); y1 = std::floor (y1 + 0.5);
    rad = std::max (0.0, std::min (rad, std::min (y1 - y0, x1 - x0) * 0.5));
    gfx->set (c.r, c.g, c.b, a0);
    for (int j = (int) y0; j < (int) y1; ++j)
    {
        rspan (x0, y0, x1, y1, rad, j + 0.5);
        if (rcov > 0) span (rl, rr, j, a0 * rcov);
    }
    gfx->a = 1;
}

void AmbienceGui::bord (double x0, double y0, double x1, double y1, double rad, double t, Rgb c, double a0)
{
    x0 = std::floor (x0 + 0.5); y0 = std::floor (y0 + 0.5); x1 = std::floor (x1 + 0.5); y1 = std::floor (y1 + 0.5);
    rad = std::max (0.0, std::min (rad, std::min (y1 - y0, x1 - x0) * 0.5));
    gfx->set (c.r, c.g, c.b, a0);
    for (int j = (int) y0; j < (int) y1; ++j)
    {
        rspan (x0, y0, x1, y1, rad, j + 0.5);
        const double ol = rl, orr = rr, oc = rcov;
        double il = 0, ir = 0, ic = 0;
        if (j + 0.5 > y0 + t && j + 0.5 < y1 - t)
        {
            rspan (x0 + t, y0 + t, x1 - t, y1 - t, std::max (0.0, rad - t), j + 0.5);
            il = rl; ir = rr; ic = rcov;
        }
        if (oc > 0)
        {
            if (ic <= 0) span (ol, orr, j, a0 * oc);
            else
            {
                span (ol, il, j, a0 * oc);
                span (ir, orr, j, a0 * oc);
                if (oc - ic > 0.004) span (il, ir, j, a0 * (oc - ic));
            }
        }
    }
    gfx->a = 1;
}

void AmbienceGui::text (double x, double y, const std::string& s, int fnt, Rgb c, double a, int ctr)
{
    Gfx& g = *gfx;
    g.useFont (fnt);
    g.set (c.r, c.g, c.b, a);
    double tw, tht;
    g.measure (s, tw, tht);
    g.x = ctr == 1 ? gsx (x) - tw * 0.5 : ctr == 2 ? gsx (x) - tw : gsx (x);
    g.y = gsy (y) - tht * 0.5;
    g.drawString (s);
}

void AmbienceGui::ann (double cx, double cy, double ri, double ro, double aa, double ab, Rgb c, double al)
{
    Gfx& g = *gfx;
    int py = (int) std::floor (cy - ro - 1);
    const int rows = (int) std::ceil (2 * ro + 3);
    for (int n = 0; n < rows; ++n, ++py)
    {
        const double ddy = py + 0.5 - cy;
        const double hwo = std::sqrt (std::max (0.0, (ro + 0.5) * (ro + 0.5) - ddy * ddy));
        if (hwo <= 0) continue;
        const double hwi = ri > 0.5 ? std::sqrt (std::max (0.0, (ri - 0.5) * (ri - 0.5) - ddy * ddy)) : 0;
        const int x0 = (int) std::floor (cx - hwo), x2 = (int) std::floor (cx + hwi), x3 = (int) std::ceil (cx + hwo);
        int x1 = (int) std::ceil (cx - hwi);
        if (hwi <= 0) x1 = x3 + 1;
        int px = x0;
        while (px <= x3)
        {
            const double ddx = px + 0.5 - cx;
            const double d = std::sqrt (ddx * ddx + ddy * ddy);
            const double cv = std::min (1.0, std::min (ro - d + 0.5, d - ri + 0.5));
            if (cv > 0)
            {
                const double t = std::atan2 (ddx, -ddy);
                const double ca = std::min (1.0, std::min ((t - aa) * d + 0.5, (ab - t) * d + 0.5));
                if (ca > 0) { g.set (c.r, c.g, c.b, al * cv * ca); g.rect (px, py, 1, 1); }
            }
            px += 1;
            if (px > x1 && px < x2) px = x2;
        }
    }
    g.a = 1;
}

void AmbienceGui::bar (double x0, double y0, double x1, double y1, double w)
{
    Gfx& g = *gfx;
    const double ca = g.a;
    const double ddx = x1 - x0, ddy = y1 - y0, ll = std::max (0.000001, ddx * ddx + ddy * ddy), hw = w * 0.5;
    const int bx0 = (int) std::floor (std::min (x0, x1) - hw - 1), bx1 = (int) std::ceil (std::max (x0, x1) + hw + 1);
    const int by0 = (int) std::floor (std::min (y0, y1) - hw - 1), by1 = (int) std::ceil (std::max (y0, y1) + hw + 1);
    for (int py = by0; py <= by1; ++py)
        for (int px = bx0; px <= bx1; ++px)
        {
            const double qx = px + 0.5, qy = py + 0.5;
            const double t = std::max (0.0, std::min (1.0, ((qx - x0) * ddx + (qy - y0) * ddy) / ll));
            const double ex = qx - (x0 + t * ddx), ey = qy - (y0 + t * ddy);
            const double cv = std::min (1.0, hw - std::sqrt (ex * ex + ey * ey) + 0.5);
            if (cv > 0) { g.a = ca * cv; g.rect (px, py, 1, 1); }
        }
    g.a = ca;
}

void AmbienceGui::title (int sid, double x, double y, double cap, Rgb c, double splitAt, Rgb after, double fadeAt)
{
    Gfx& g = *gfx;
    const TitleData& td = *bank.title;
    const double s = cap * sc / td.cap;
    const double x0 = gsx (x), yb = gsy (y);
    const double bx = std::floor (x0);
    const int w = (int) std::ceil (td.w[sid] * s) + 3;
    int py = (int) std::floor (yb - td.y1[sid] * s) - 1;
    const int py1 = (int) std::ceil (yb - td.y0[sid] * s) + 1;
    std::vector<double> cov ((size_t) w + 2, 0.0), xs, ds;
    const float* e0 = td.edges + 4 * td.off[sid];
    for (; py <= py1; ++py)
    {
        for (int k = 0; k < 8; ++k)
        {
            const double ye = (yb - (py + (k + 0.5) / 8)) / s;
            xs.clear(); ds.clear();
            for (int i = 0; i < td.num[sid]; ++i)
            {
                const float* e = e0 + 4 * i;
                const double ey0 = e[1], ey1 = e[3];
                if ((ey0 <= ye) != (ey1 <= ye))
                {
                    const double t = x0 + (e[0] + (ye - ey0) * (e[2] - e[0]) / (ey1 - ey0)) * s - bx;
                    const double d = ey1 > ey0 ? 1 : -1;
                    size_t j = xs.size();
                    xs.push_back (t); ds.push_back (d);
                    while (j > 0 && xs[j - 1] > t) { xs[j] = xs[j - 1]; ds[j] = ds[j - 1]; --j; }
                    xs[j] = t; ds[j] = d;
                }
            }
            double wd = 0, xa = 0;
            for (size_t j = 0; j < xs.size(); ++j)
            {
                const double wp = wd;
                wd += ds[j];
                if (wp == 0 && wd != 0) xa = xs[j];
                if (wp != 0 && wd == 0)
                {
                    const double a = std::max (0.0, xa), bb = std::min ((double) w, xs[j]);
                    if (bb > a)
                    {
                        const int ia = (int) std::floor (a), ib = (int) std::floor (bb);
                        if (ia == ib) cov[ia] += (bb - a) * 0.125;
                        else
                        {
                            cov[ia] += (ia + 1 - a) * 0.125;
                            for (int i = ia + 1; i < ib; ++i) cov[i] += 0.125;
                            cov[ib] += (bb - ib) * 0.125;
                        }
                    }
                }
            }
        }
        for (int i = 0; i <= w; ++i)
        {
            if (cov[i] > 0.004)
            {
                const double at = bx + i + 0.5;
                Rgb k = splitAt >= 0.0 && at >= gsx (x + splitAt) ? after : c;
                if (at >= gsx (x + fadeAt))
                {
                    const double t = std::clamp ((py + 0.5 - (yb - cap * sc)) / (cap * sc), 0.0, 1.0);
                    k = { c.r + (after.r - c.r) * t, c.g + (after.g - c.g) * t, c.b + (after.b - c.b) * t };
                }
                g.set (k.r, k.g, k.b, std::min (1.0, cov[i]));
                g.rect (bx + i, py, 1, 1);
            }
            cov[i] = 0;
        }
    }
}

void AmbienceGui::panel (double x, double y, double w, double h, const char* ttl)
{
    const double xx = std::floor (gsx (x)), yy = std::floor (gsy (y)), ww = std::ceil (w * sc), hh = std::ceil (h * sc);
    const double rad = std::max (2.0, std::floor (10 * sc));
    frr (xx + 2, yy + 3, xx + ww + 2, yy + hh + 3, rad, { 0, 0, 0 }, 0.3);
    frr (xx, yy, xx + ww, yy + hh, rad, th.pn, 0.95);
    bord (xx, yy, xx + ww, yy + hh, rad, std::max (1.0, std::floor (sc + 0.5)), th.pe, 0.4);
    if (ttl && *ttl) text (x + w * 0.5, y + 16, ttl, 3, th.t2, 1, 1);
}

void AmbienceGui::section (double x0, double x1, double y, const char* ttl)
{
    Gfx& g = *gfx;
    double tw, tht;
    g.useFont (3); g.measure (ttl, tw, tht);
    const double cx = (x0 + x1) * 0.5;
    text (cx, y, ttl, 3, th.t2, 1, 1);
    g.set (th.pe.r, th.pe.g, th.pe.b, 0.55);
    const double lw = std::max (1.0, std::floor (sc + 0.4));
    g.rect (std::floor (gsx (x0)), std::floor (gsy (y)), std::max (1.0, std::floor (gsx (cx) - tw * 0.5 - 10 * sc) - std::floor (gsx (x0))), lw);
    const double rx = std::ceil (gsx (cx) + tw * 0.5 + 10 * sc);
    g.rect (rx, std::floor (gsy (y)), std::max (1.0, std::floor (gsx (x1)) - rx), lw);
}






// Widgets

void AmbienceGui::knob (int k, bool hov)
{
    Gfx& g = *gfx;
    const double cx = gsx (kx[k]), cy = gsy (ky[k]), r = krad * sc;
    const double a0 = -140 * kPi / 180, a1 = 140 * kPi / 180;
    const double t = clampd (get (k), 0, 1);
    g.set (0, 0, 0, 0.4); g.circle (cx, cy + 2 * sc, r + 2 * sc);
    g.set (th.kr.r, th.kr.g, th.kr.b, 1); g.circle (cx, cy, r - 4 * sc);
    const Rgb body = hov ? th.kh : th.kb;
    g.set (body.r, body.g, body.b, 1); g.circle (cx, cy, r - 6 * sc);
    g.set (th.kc.r, th.kc.g, th.kc.b, 1); g.circle (cx, cy + 1.2 * sc, r - 8 * sc);
    ann (cx, cy, r - 1.2 * sc, r + 1.2 * sc, a0, a1, { 0, 0, 0 }, 0.45);
    const double sa = a0 + (a1 - a0) * t, c = a0 + (a1 - a0) * kc[k];
    if (std::abs (sa - c) > 0.001)
    {
        ann (cx, cy, r - 3.5 * sc, r + 3.5 * sc, std::min (c, sa), std::max (c, sa), th.ac, 0.2);
        ann (cx, cy, r - 1.5 * sc, r + 1.5 * sc, std::min (c, sa), std::max (c, sa), th.ac, 1);
    }
    g.set (0.98, 0.96, 0.95, hov ? 1 : 0.9);
    bar (cx + std::sin (sa) * r * 0.2, cy - std::cos (sa) * r * 0.2, cx + std::sin (sa) * (r - 7 * sc), cy - std::cos (sa) * (r - 7 * sc),
         std::max (1.5, 2.2 * sc));
    text (kx[k], ky[k] + krad + 29, valueText (k, get (k)), 2, th.ac, 1, 1);
}

void AmbienceGui::holdButton (bool hov)
{
    const bool on = get (16) >= 0.5;
    const double xx = std::floor (gsx (kx[16] - 30)), yy = std::floor (gsy (ky[16] - 15)), ww = std::ceil (60 * sc), hh = std::ceil (30 * sc);
    const double rad = std::floor (15 * sc);
    frr (xx + 1, yy + 2, xx + ww + 1, yy + hh + 2, rad, { 0, 0, 0 }, 0.35);
    if (on)
    {
        frr (xx, yy, xx + ww, yy + hh, rad, th.ac, hov ? 1 : 0.92);
        text (kx[16], ky[16], "ON", 3, th.dk, 1, 1);
    }
    else
    {
        frr (xx, yy, xx + ww, yy + hh, rad, hov ? th.kh : th.kb, 1);
        bord (xx, yy, xx + ww, yy + hh, rad, std::max (1.0, std::floor (sc + 0.5)), th.pe, hov ? 0.8 : 0.5);
        text (kx[16], ky[16], "OFF", 3, th.t2, 1, 1);
    }
}

void AmbienceGui::lockIcon (bool hov)
{
    Gfx& g = *gfx;
    const bool on = lock;
    const double lkx = (kx[0] + kx[1]) * 0.5, lky = ky[0] + 43;
    const double cx = gsx (lkx), cy = gsy (lky);
    if (hov)
        frr (std::floor (gsx (lkx - 11)), std::floor (gsy (lky - 12)), std::floor (gsx (lkx - 11)) + std::ceil (22 * sc), std::floor (gsy (lky - 12)) + std::ceil (24 * sc),
             std::floor (5 * sc), th.hv, 0.9);
    const Rgb c = on ? th.ac : th.t3;
    const double lift = on ? 0 : 3.5, top = cy - (2.5 + lift) * sc;
    ann (cx, top, 2.8 * sc, 4.4 * sc, -1.5708, 1.5708, c, 1);
    g.set (c.r, c.g, c.b, 1);
    g.rect (std::floor (cx - 4.4 * sc), std::floor (top), std::ceil (1.6 * sc), std::ceil ((on ? 2.5 : 1.5) * sc));
    g.rect (std::floor (cx + 2.8 * sc), std::floor (top), std::ceil (1.6 * sc), std::ceil ((2.5 + lift) * sc) + 1);
    const double xx = std::floor (cx - 6 * sc), yy = std::floor (cy - 0.5 * sc);
    frr (xx, yy, xx + std::ceil (12 * sc), yy + std::ceil (9 * sc), std::floor (2 * sc), c, 1);
    g.set (th.pn.r, th.pn.g, th.pn.b, 1);
    g.rect (std::floor (cx - 0.8 * sc), std::floor (cy + 2.2 * sc), std::max (1.0, std::ceil (1.6 * sc)), std::ceil (3 * sc));
}

std::string AmbienceGui::valueText (int k, double v) const { return host.valueText (k, v); }

bool AmbienceGui::update (const GuiInput&) { return false; }

void AmbienceGui::draw (Gfx&, int, int) {}

// Programs

void AmbienceGui::setValue (int k, float v)
{
    host.beginEdit (k);
    host.setParam (k, v);
    host.endEdit (k);
}

void AmbienceGui::load (int p)
{
    if (p < 0 || p >= bank.numPrograms) return;
    for (int k = 0; k < bank.numParams; ++k)
        if (! lockedParam (k)) host.beginEdit (k);
    for (int k = 0; k < bank.numParams; ++k)
        if (! lockedParam (k)) host.setParam (k, bank.programs[p].v[k]);
    for (int k = 0; k < bank.numParams; ++k)
        if (! lockedParam (k)) host.endEdit (k);
    prog = p;
    host.programChanged (p);
}

int AmbienceGui::currentProgram() const
{
    const int p = std::max (0, std::min (bank.numPrograms - 1, prog));
    for (int k = 0; k < bank.numParams; ++k)
        if (! lockedParam (k) && get (k) != bank.programs[p].v[k]) return -1;
    return p;
}

void AmbienceGui::thumb (double& y0, double& h) const
{
    const double H = ln * lrow;
    h = std::min (H, std::max (16.0, H * ln / std::max (1, nfl)));
    y0 = ly0 + (nfl > ln ? (H - h) * scr / (nfl - ln) : 0.0);
}

void AmbienceGui::filter()
{
    nfl = 0;
    for (int i = 0; i < bank.numPrograms && nfl < 1024; ++i)
        if ((cat == 0 && setOf (i) == set) || bank.programs[i].cat == cat) fl[nfl++] = i;
}

// Interaction

bool AmbienceGui::wantsTimer() const { return tid >= 0 && ! tipShown; }



}
