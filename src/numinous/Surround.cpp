// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Surround.h"
#include <algorithm>
#include <cmath>

namespace numinous
{
using CT = juce::AudioChannelSet::ChannelType;
using Set = juce::AudioChannelSet;

bool channelCountOnly (const Set& s)
{
    const int n = s.size();
    if (n != 4 && n != 8 && n != 10 && n != 12 && n != 14 && n != 16) return false;
    for (int c = 0; c < n; ++c)
        if ((int) s.getTypeOfChannel (c) != (int) CT::left + c) return false;
    return true;
}

namespace
{
constexpr double kPi = 3.14159265358979323846;

struct SpkPos { CT type; double az, el; int row; };
const SpkPos kPos[] = {
    { CT::left, 30, 0, kRowFront }, { CT::right, -30, 0, kRowFront }, { CT::leftCentre, 15, 0, kRowFront },
    { CT::rightCentre, -15, 0, kRowFront }, { CT::centre, 0, 0, kRowCentre }, { CT::wideLeft, 60, 0, kRowWide },
    { CT::wideRight, -60, 0, kRowWide }, { CT::leftSurround, 110, 0, kRowRear }, { CT::rightSurround, -110, 0, kRowRear },
    { CT::leftSurroundSide, 90, 0, kRowSide }, { CT::rightSurroundSide, -90, 0, kRowSide },
    { CT::leftSurroundRear, 150, 0, kRowRear }, { CT::rightSurroundRear, -150, 0, kRowRear }, { CT::centreSurround, 180, 0, kRowRear },
    { CT::topFrontLeft, 45, 45, kRowHeight }, { CT::topFrontRight, -45, 45, kRowHeight }, { CT::topFrontCentre, 0, 45, kRowHeight },
    { CT::topSideLeft, 90, 45, kRowHeight }, { CT::topSideRight, -90, 45, kRowHeight }, { CT::topMiddle, 0, 90, kRowHeight },
    { CT::topRearLeft, 135, 45, kRowHeight }, { CT::topRearRight, -135, 45, kRowHeight }, { CT::topRearCentre, 180, 45, kRowHeight } };
const CT kPairs[][2] = { { CT::left, CT::right }, { CT::leftCentre, CT::rightCentre }, { CT::wideLeft, CT::wideRight },
                         { CT::leftSurround, CT::rightSurround }, { CT::leftSurroundSide, CT::rightSurroundSide },
                         { CT::leftSurroundRear, CT::rightSurroundRear }, { CT::topFrontLeft, CT::topFrontRight },
                         { CT::topSideLeft, CT::topSideRight }, { CT::topRearLeft, CT::topRearRight } };
const CT kSingles[] = { CT::centre, CT::centreSurround, CT::topFrontCentre, CT::topMiddle, CT::topRearCentre };

const SpkPos* position (CT t)
{
    for (const auto& p : kPos)
        if (p.type == t) return &p;
    return nullptr;
}

void unit (double az, double el, double* u)
{
    const double a = az * kPi / 180.0, e = el * kPi / 180.0;
    u[0] = std::cos (e) * std::cos (a);
    u[1] = std::cos (e) * std::sin (a);
    u[2] = std::sin (e);
}

double angleDistance (double az1, double el1, double az2, double el2)
{
    double a[3], b[3];
    unit (std::abs (az1), el1, a);
    unit (std::abs (az2), el2, b);
    const double c = std::max (-1.0, std::min (1.0, a[0] * b[0] + a[1] * b[1] + a[2] * b[2]));
    return std::acos (c) / (0.5 * kPi);
}

double planeAz (const SurroundLayout& lay, int p, bool flip)
{
    const auto& P = lay.planes[(size_t) p];
    if (P.swappable && flip) return P.row == kRowSide ? 150.0 : P.row == kRowRear ? 90.0 : P.az;
    return P.az;
}

Set layoutForCount (int n)
{
    return n == 4 ? Set::quadraphonic() : n == 8 ? Set::create7point1() : n == 10 ? Set::create5point1point4()
         : n == 12 ? Set::create7point1point4() : n == 14 ? Set::create7point1point6() : Set::create9point1point6();
}

int hostRank (CT t)
{
    static const CT order[] = { CT::left, CT::right, CT::centre, CT::LFE, CT::leftSurround, CT::rightSurround,
                                CT::leftSurroundSide, CT::rightSurroundSide, CT::topFrontLeft, CT::topFrontRight,
                                CT::topRearLeft, CT::topRearRight, CT::topSideLeft, CT::topSideRight,
                                CT::leftSurroundRear, CT::rightSurroundRear, CT::wideLeft, CT::wideRight };
    return (int) (std::find (std::begin (order), std::end (order), t) - std::begin (order));
}

std::vector<CT> speakersOf (const Set& s)
{
    const bool count = channelCountOnly (s);
    const Set named = count ? layoutForCount (s.size()) : s;
    std::vector<CT> v;
    for (int c = 0; c < named.size(); ++c) v.push_back (named.getTypeOfChannel (c));
    if (count) std::stable_sort (v.begin(), v.end(), [] (CT a, CT b) { return hostRank (a) < hostRank (b); });
    return v;
}

int indexOf (const std::vector<CT>& v, CT t)
{
    const auto it = std::find (v.begin(), v.end(), t);
    return it == v.end() ? -1 : (int) (it - v.begin());
}

int swapRow (int r) { return r == kRowSide ? kRowRear : r == kRowRear ? kRowSide : r; }
}

const char* surroundRowName (int row)
{
    static const char* const n[kNumRows] = { "Front", "Centre", "Wide", "Side", "Rear", "Height" };
    return n[juce::jlimit (0, kNumRows - 1, row)];
}

juce::StringArray surroundModeNames()
{
    return { "Full Surround", "True-Stereo Planes", "True-Stereo Planes + LCR", "All Except L/R", "Clustered Natural",
             "Clustered Strong", "Clustered Localise", "Propagation Off" };
}

bool surroundOutputSupported (const Set& s)
{
    static const Set sets[] = { Set::createLCR(), Set::quadraphonic(), Set::create5point0(), Set::create5point1(), Set::create6point0(),
                                Set::create6point0Music(), Set::create7point0(), Set::create7point1(), Set::create5point1point2(),
                                Set::create5point0point4(), Set::create5point1point4(), Set::create7point0point2(), Set::create7point1point2(),
                                Set::create7point0point4(), Set::create7point1point4(), Set::create7point0point6(), Set::create7point1point6(),
                                Set::create9point0point4(), Set::create9point1point4(), Set::create9point0point6(), Set::create9point1point6() };
    for (const auto& x : sets)
        if (s == x) return true;
    return false;
}

bool surroundInputFits (const Set& in, const Set& out)
{
    if (in == Set::mono() || in == Set::stereo() || in == out) return true;
    if (in.size() >= out.size() || ! surroundOutputSupported (in)) return false;
    for (int c = 0; c < in.size(); ++c)
        if (out.getChannelIndexForType (in.getTypeOfChannel (c)) < 0) return false;
    return true;
}

SurroundLayout makeSurroundLayout (const Set& in, const Set& out)
{
    SurroundLayout lay;
    lay.numIn = in.size();
    lay.numOut = out.size();
    lay.monoIn = in.size() == 1;
    lay.surround = out.size() > 2;
    if (! lay.surround)
    {
        SurroundPlane p;
        p.outA = 0; p.outB = 1; p.inA = 0; p.inB = in.size() > 1 ? 1 : 0;
        p.az = 30; p.front = true;
        lay.planes.push_back (p);
        lay.dryFrom = { 0, in.size() > 1 ? 1 : 0 };
        lay.outRow = { kRowFront, kRowFront };
        lay.inRow.assign ((size_t) in.size(), kRowFront);
        lay.leftOut = 0; lay.rightOut = 1;
        return lay;
    }
    const auto ins = speakersOf (in), outs = speakersOf (out);
    auto inIndex = [&] (CT t) { return in.size() == 1 ? -1 : indexOf (ins, t); };
    const bool sides = indexOf (outs, CT::leftSurroundSide) >= 0, rears = indexOf (outs, CT::leftSurroundRear) >= 0;
    for (const auto& pr : kPairs)
    {
        const int a = indexOf (outs, pr[0]), b = indexOf (outs, pr[1]);
        if (a < 0 || b < 0) continue;
        SurroundPlane p;
        p.outA = a; p.outB = b; p.inA = inIndex (pr[0]); p.inB = inIndex (pr[1]);
        if (const SpkPos* sp = position (pr[0])) { p.az = sp->az; p.el = sp->el; p.row = sp->row; }
        p.front = pr[0] == CT::left;
        p.swappable = sides && rears && (pr[0] == CT::leftSurroundSide || pr[0] == CT::leftSurroundRear);
        lay.planes.push_back (p);
    }
    for (CT t : kSingles)
    {
        const int c = indexOf (outs, t);
        if (c < 0) continue;
        SurroundPlane p;
        p.outA = c; p.inA = inIndex (t);
        if (const SpkPos* sp = position (t)) { p.az = sp->az; p.el = sp->el; p.row = sp->row; }
        p.centre = t == CT::centre;
        lay.planes.push_back (p);
    }
    lay.dryFrom.assign ((size_t) lay.numOut, -1);
    lay.outRow.assign ((size_t) lay.numOut, -1);
    lay.inRow.assign ((size_t) lay.numIn, -1);
    for (int ch = 0; ch < lay.numOut; ++ch)
    {
        const CT t = outs[(size_t) ch];
        if (const SpkPos* sp = position (t)) lay.outRow[(size_t) ch] = sp->row;
        if (t == CT::LFE) lay.lfeOut = ch;
        if (t == CT::centre) lay.centreOut = ch;
        if (t == CT::left) lay.leftOut = ch;
        if (t == CT::right) lay.rightOut = ch;
        if (in.size() > 1) lay.dryFrom[(size_t) ch] = indexOf (ins, t);
    }
    for (int ch = 0; ch < lay.numIn; ++ch)
    {
        const SpkPos* sp = position (ins[(size_t) ch]);
        lay.inRow[(size_t) ch] = in.size() == 1 ? kRowFront : sp != nullptr ? sp->row : -1;
    }
    return lay;
}

int planeRow (const SurroundLayout& lay, int p, bool flip)
{
    const auto& P = lay.planes[(size_t) p];
    return P.swappable && flip ? swapRow (P.row) : P.row;
}

int outputRow (const SurroundLayout& lay, int ch, bool flip)
{
    if (ch < 0 || ch >= (int) lay.outRow.size()) return -1;
    for (int p = 0; p < (int) lay.planes.size(); ++p)
        if (lay.planes[(size_t) p].outA == ch || lay.planes[(size_t) p].outB == ch) return planeRow (lay, p, flip);
    return lay.outRow[(size_t) ch];
}

int inputRow (const SurroundLayout& lay, int ch, bool flip)
{
    if (ch < 0 || ch >= (int) lay.inRow.size()) return -1;
    const int r = lay.inRow[(size_t) ch];
    if (flip)
        for (const auto& P : lay.planes)
            if (P.swappable && (P.inA == ch || P.inB == ch)) return swapRow (r);
    return r;
}

bool surroundPlaneCrossfeed (int mode)
{
    return mode != kSurAllExceptLR && mode != kSurOff;
}

std::vector<SurroundEdge> surroundEdges (const SurroundLayout& lay, int mode, bool toCentre, bool flip)
{
    std::vector<SurroundEdge> edges;
    const int np = (int) lay.planes.size();
    if (! lay.surround || np < 2) return edges;
    auto edge = [&] (int dst, int src, double g) { if (g > 0.0) edges.push_back ({ dst, src, g }); };
    auto dist = [&] (int p, int q) {
        return angleDistance (planeAz (lay, p, flip), lay.planes[(size_t) p].el, planeAz (lay, q, flip), lay.planes[(size_t) q].el);
    };
    auto layer = [&] (int p) { return lay.planes[(size_t) p].el > 20.0 ? 1 : 0; };
    auto adjacent = [&] (int p, int q) {
        const double ap = std::abs (planeAz (lay, p, flip)), aq = std::abs (planeAz (lay, q, flip));
        if (layer (p) == layer (q))
        {
            for (int o = 0; o < np; ++o)
            {
                if (o == p || o == q || layer (o) != layer (p)) continue;
                const double ao = std::abs (planeAz (lay, o, flip));
                if (ao > std::min (ap, aq) + 1e-6 && ao < std::max (ap, aq) - 1e-6) return false;
            }
            return true;
        }
        double best = 1e9;
        for (int o = 0; o < np; ++o)
            if (layer (o) == layer (q)) best = std::min (best, std::abs (std::abs (planeAz (lay, o, flip)) - ap));
        return std::abs (aq - ap) <= best + 1e-6;
    };
    if (mode == kSurAllExceptLR)
    {
        auto side = [&] (int p, int s) { return lay.planes[(size_t) p].mono() ? 0 : (s == 0 ? 1 : -1); };
        for (int p = 0; p < np; ++p)
            for (int s = 0; s < 2; ++s)
            {
                if (s == 1 && lay.planes[(size_t) p].mono()) continue;
                if (lay.planes[(size_t) p].centre && ! toCentre) continue;
                for (int q = 0; q < np; ++q)
                    for (int t = 0; t < 2; ++t)
                    {
                        if (t == 1 && lay.planes[(size_t) q].mono()) continue;
                        if (p == q || side (p, s) == 0 || side (p, s) != side (q, t)) continue;
                        edge (p * 2 + s, q * 2 + t, 1.0);
                    }
            }
        return edges;
    }
    if (mode == kSurOff || mode == kSurPlanes) return edges;
    double nearest = 1e9;
    for (int p = 0; p < np; ++p)
        for (int q = 0; q < np; ++q)
            if (p != q) nearest = std::min (nearest, dist (p, q));
    for (int p = 0; p < np; ++p)
        for (int q = 0; q < np; ++q)
        {
            if (p == q) continue;
            const auto& P = lay.planes[(size_t) p];
            const auto& Q = lay.planes[(size_t) q];
            if (P.centre && ! toCentre) continue;
            const double rel = std::max (1.0, dist (p, q) / std::max (1e-6, nearest));
            double db = -1000;
            switch (mode)
            {
                case kSurFull: db = 0; break;
                case kSurPlanesLcr: if ((P.centre && Q.front) || (P.front && Q.centre)) db = 0; break;
                case kSurNatural: db = -6.0 * std::log2 (rel); break;
                case kSurStrong: db = -12.0 * std::log2 (rel) - 1.0; break;
                case kSurLocalise: if (adjacent (p, q) || adjacent (q, p)) db = 0; break;
                default: break;
            }
            if (db <= -999) continue;
            const double g = std::pow (10.0, db / 20.0);
            const bool pm = P.mono(), qm = Q.mono();
            if (! pm && ! qm) { edge (p * 2, q * 2, g); edge (p * 2 + 1, q * 2 + 1, g); }
            else if (! pm && qm) { edge (p * 2, q * 2, g); edge (p * 2 + 1, q * 2, g); }
            else if (pm && ! qm) { edge (p * 2, q * 2, 0.5 * g); edge (p * 2, q * 2 + 1, 0.5 * g); }
            else edge (p * 2, q * 2, g);
        }
    return edges;
}
}
