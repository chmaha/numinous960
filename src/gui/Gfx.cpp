// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Gfx.hpp"

#include <algorithm>
#include <cmath>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace ambience
{

struct FontFace
{
    stbtt_fontinfo info;
    int ascent = 0, descent = 0, gap = 0;
};

namespace
{
constexpr double kFontScale = 1.0;

int clampByte (double v) { return std::max (0, std::min (255, (int) std::lround (v * 255.0))); }

int decodeUtf8 (const std::string& s, size_t& i)
{
    const unsigned char c = (unsigned char) s[i++];
    if (c < 0x80) return c;
    int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
    int cp = c & (0x3f >> n);
    while (n-- > 0 && i < s.size()) cp = (cp << 6) | ((unsigned char) s[i++] & 0x3f);
    return cp;
}
}

Gfx::Gfx() { setImage (-1, 1, 1); setDest (-1); }
Gfx::~Gfx() = default;

void Gfx::setFontData (int faceIndex, const unsigned char* data, size_t)
{
    auto f = std::make_unique<FontFace>();
    stbtt_InitFont (&f->info, data, stbtt_GetFontOffsetForIndex (data, 0));
    stbtt_GetFontVMetrics (&f->info, &f->ascent, &f->descent, &f->gap);
    faces[faceIndex] = std::move (f);
    cache.clear();
}

void Gfx::resize (int width, int height)
{
    w = std::max (1, width);
    h = std::max (1, height);
    setImage (-1, w, h);
    setDest (-1);
}

void Gfx::setImage (int id, int width, int height)
{
    auto& img = images[id];
    img.assign ((size_t) std::max (1, width) * (size_t) std::max (1, height), 0xff000000u);
    imageW[id] = std::max (1, width);
    imageH[id] = std::max (1, height);
    if (id == dest) setDest (id);
}

void Gfx::setDest (int id)
{
    dest = id;
    target = &images[id];
    tw_ = imageW[id];
    th_ = imageH[id];
}

void Gfx::blit (int id)
{
    auto it = images.find (id);
    if (it == images.end()) return;
    const int sw = imageW[id], sh = imageH[id];
    const int cw = std::min (sw, tw_), ch = std::min (sh, th_);
    for (int j = 0; j < ch; ++j)
        std::copy (it->second.begin() + (size_t) j * sw, it->second.begin() + (size_t) j * sw + cw, target->begin() + (size_t) j * tw_);
}

void Gfx::blend (uint32_t& d, double cr, double cg, double cb, double alpha)
{
    if (alpha <= 0) return;
    alpha = std::min (1.0, alpha);
    const double dr = ((d >> 16) & 255) / 255.0, dg = ((d >> 8) & 255) / 255.0, db = (d & 255) / 255.0;
    const int nr = clampByte (dr + (cr - dr) * alpha);
    const int ng = clampByte (dg + (cg - dg) * alpha);
    const int nb = clampByte (db + (cb - db) * alpha);
    d = 0xff000000u | ((uint32_t) nr << 16) | ((uint32_t) ng << 8) | (uint32_t) nb;
}

void Gfx::pixel (int px, int py, double alpha)
{
    if (px < 0 || py < 0 || px >= tw_ || py >= th_) return;
    blend ((*target)[(size_t) py * tw_ + px], r, g, b, alpha * a);
}

void Gfx::rect (double rx, double ry, double rw, double rh)
{
    const int x0 = std::max (0, (int) std::floor (rx)), y0 = std::max (0, (int) std::floor (ry));
    const int x1 = std::min (tw_, (int) std::floor (rx) + (int) rw), y1 = std::min (th_, (int) std::floor (ry) + (int) rh);
    for (int j = y0; j < y1; ++j)
        for (int i = x0; i < x1; ++i) blend ((*target)[(size_t) j * tw_ + i], r, g, b, a);
}

void Gfx::circle (double cx, double cy, double radius)
{
    const int x0 = (int) std::floor (cx - radius - 1), x1 = (int) std::ceil (cx + radius + 1);
    const int y0 = (int) std::floor (cy - radius - 1), y1 = (int) std::ceil (cy + radius + 1);
    for (int j = y0; j <= y1; ++j)
        for (int i = x0; i <= x1; ++i)
        {
            const double d = std::hypot (i - cx, j - cy);
            const double cv = std::min (1.0, radius - d + 0.5);
            if (cv > 0) pixel (i, j, cv);
        }
}

void Gfx::triangle (double x1, double y1, double x2, double y2, double x3, double y3)
{
    const int ya = (int) std::floor (std::min ({ y1, y2, y3 })), yb = (int) std::ceil (std::max ({ y1, y2, y3 }));
    const double px[3] = { x1, x2, x3 }, py[3] = { y1, y2, y3 };
    for (int j = ya; j <= yb; ++j)
    {
        const double yc = j + 0.5;
        double xs[3];
        int n = 0;
        for (int e = 0; e < 3; ++e)
        {
            const double ax = px[e], ay = py[e], bx = px[(e + 1) % 3], by = py[(e + 1) % 3];
            if ((ay <= yc) != (by <= yc)) xs[n++] = ax + (yc - ay) * (bx - ax) / (by - ay);
        }
        if (n < 2) continue;
        const double l = std::min (xs[0], xs[1]), rr = std::max (xs[0], xs[1]);
        for (int i = (int) std::ceil (l - 0.5); i + 0.5 <= rr; ++i) pixel (i, j, 1.0);
    }
}

void Gfx::gradrect (double rx, double ry, double rw, double rh, double cr, double cg, double cb, double ca,
                    double drdx, double dgdx, double dbdx, double dadx, double drdy, double dgdy, double dbdy, double dady)
{
    const int x0 = (int) std::floor (rx), y0 = (int) std::floor (ry);
    const int nw = (int) rw, nh = (int) rh;
    for (int j = 0; j < nh; ++j)
        for (int i = 0; i < nw; ++i)
        {
            const int px = x0 + i, py = y0 + j;
            if (px < 0 || py < 0 || px >= tw_ || py >= th_) continue;
            blend ((*target)[(size_t) py * tw_ + px], cr + drdx * i + drdy * j, cg + dgdx * i + dgdy * j,
                   cb + dbdx * i + dbdy * j, ca + dadx * i + dady * j);
        }
}

void Gfx::setFont (int index, double sizePx, bool bold)
{
    setFontFace (index, sizePx, bold ? 1 : 0);
}

void Gfx::setFontFace (int index, double sizePx, int faceIndex)
{
    fonts[index].size = sizePx;
    fonts[index].face = faceIndex;
    font = index;
}

FontFace* Gfx::face (int index)
{
    FontFace* f = faces[fonts[index].face].get();
    return f ? f : faces[fonts[index].face == 0 ? 0 : 1].get();
}

const Gfx::Glyph& Gfx::glyph (FontFace& f, double scale, int cp, int sub)
{
    uint64_t fi = 0;
    for (int i = 0; i < kMaxFaces; ++i) if (&f == faces[i].get()) fi = (uint64_t) i;
    const uint64_t key = (fi << 60) | ((uint64_t) std::lround (scale * 1e6) << 24)
                         | ((uint64_t) (cp & 0x1fffff) << 2) | (uint64_t) sub;
    auto it = cache.find (key);
    if (it != cache.end()) return it->second;
    Glyph gl;
    int x0, y0, x1, y1;
    const float sx = (float) (sub * 0.25);
    stbtt_GetCodepointBitmapBoxSubpixel (&f.info, cp, (float) scale, (float) scale, sx, 0, &x0, &y0, &x1, &y1);
    gl.w = x1 - x0; gl.h = y1 - y0; gl.ox = x0; gl.oy = y0;
    if (gl.w > 0 && gl.h > 0)
    {
        gl.bits.assign ((size_t) gl.w * gl.h, 0);
        stbtt_MakeCodepointBitmapSubpixel (&f.info, gl.bits.data(), gl.w, gl.h, gl.w, (float) scale, (float) scale, sx, 0, cp);
    }
    return cache.emplace (key, std::move (gl)).first->second;
}

void Gfx::measure (const std::string& s, double& tw, double& th)
{
    FontFace* f = face (font);
    tw = th = 0;
    if (! f) return;
    const double scale = stbtt_ScaleForPixelHeight (&f->info, (float) (fonts[font].size * kFontScale));
    double adv = 0;
    int prev = 0;
    for (size_t i = 0; i < s.size();)
    {
        const int cp = decodeUtf8 (s, i);
        if (prev) adv += scale * stbtt_GetCodepointKernAdvance (&f->info, prev, cp);
        int aw, lsb;
        stbtt_GetCodepointHMetrics (&f->info, cp, &aw, &lsb);
        adv += scale * aw;
        prev = cp;
    }
    tw = std::ceil (adv);
    th = std::ceil (scale * (f->ascent - f->descent));
}

void Gfx::drawString (const std::string& s)
{
    FontFace* f = face (font);
    if (! f) return;
    const double scale = stbtt_ScaleForPixelHeight (&f->info, (float) (fonts[font].size * kFontScale));
    const double base = std::floor (y + scale * f->ascent + 0.5);
    double pen = x;
    int prev = 0;
    for (size_t i = 0; i < s.size();)
    {
        const int cp = decodeUtf8 (s, i);
        if (prev) pen += scale * stbtt_GetCodepointKernAdvance (&f->info, prev, cp);
        const double fx = std::floor (pen);
        const int sub = std::min (3, (int) ((pen - fx) * 4.0));
        const Glyph& gl = glyph (*f, scale, cp, sub);
        for (int j = 0; j < gl.h; ++j)
            for (int k = 0; k < gl.w; ++k)
            {
                const unsigned char c = gl.bits[(size_t) j * gl.w + k];
                if (c) pixel ((int) fx + gl.ox + k, (int) base + gl.oy + j, c / 255.0);
            }
        int aw, lsb;
        stbtt_GetCodepointHMetrics (&f->info, cp, &aw, &lsb);
        pen += scale * aw;
        prev = cp;
    }
    x = pen;
}

}
