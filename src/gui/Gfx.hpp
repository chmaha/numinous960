// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ambience
{

struct FontFace;

class Gfx
{
public:
    Gfx();
    ~Gfx();

    void setFontData (int face, const unsigned char* data, size_t size);

    void resize (int width, int height);
    int width() const { return w; }
    int height() const { return h; }
    const uint32_t* pixels() const { return images.at (-1).data(); }

    void setImage (int id, int width, int height);
    void setDest (int id);
    void blit (int id);

    void set (double cr, double cg, double cb, double ca = 1.0) { r = cr; g = cg; b = cb; a = ca; }
    void rect (double x, double y, double rw, double rh);
    void pixel (int x, int y, double alpha);
    void circle (double cx, double cy, double radius);
    void triangle (double x1, double y1, double x2, double y2, double x3, double y3);
    void gradrect (double x, double y, double rw, double rh, double cr, double cg, double cb, double ca,
                   double drdx, double dgdx, double dbdx, double dadx, double drdy, double dgdy, double dbdy, double dady);

    void setFont (int index, double sizePx, bool bold);
    void setFontFace (int index, double sizePx, int faceIndex);
    static constexpr int kMaxFaces = 8;
    void useFont (int index) { font = index; }
    void measure (const std::string& s, double& tw, double& th);
    void drawString (const std::string& s);

    double r = 1, g = 1, b = 1, a = 1;
    double x = 0, y = 0;

private:
    struct Glyph
    {
        int w = 0, h = 0, ox = 0, oy = 0;
        std::vector<unsigned char> bits;
    };
    struct FontSlot
    {
        double size = 12;
        int face = 0;
    };

    void blend (uint32_t& d, double cr, double cg, double cb, double alpha);
    FontFace* face (int index);
    const Glyph& glyph (FontFace& f, double scale, int cp, int sub);

    int w = 0, h = 0;
    int dest = -1;
    std::map<int, std::vector<uint32_t>> images;
    std::map<int, int> imageW, imageH;
    std::vector<uint32_t>* target = nullptr;
    int tw_ = 0, th_ = 0;
    FontSlot fonts[16];
    int font = 1;
    std::unique_ptr<FontFace> faces[kMaxFaces];
    std::map<uint64_t, Glyph> cache;
};

}
