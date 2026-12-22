#include "vapor.h"
#include "fft.h"
#include "inflate.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <map>
#include <thread>

#ifndef VAPOR_OVERSAMPLE
 #define VAPOR_OVERSAMPLE 3.0
#endif

namespace vapor
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kFadeCycles = 0.5, kOctaveCycles = 5.0, kOctaveEnd = 0.6;
using Vec = std::vector<double>;
struct Smoothing { double divisor, longest; };
constexpr double kDamping[] = { 0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.88 };
constexpr int kEchoBefore = 16, kEchoLength = 96, kEchoSteps = 64, kLoopSize = 1 << 18;
constexpr Smoothing kSlow { 1.0, 1.0 };
constexpr Smoothing kSmoothing[] = { { 2.0, 0.2 }, { 4.0, 0.1 }, { 8.0, 0.1 } };

// ---- data file

struct Reader
{
    const uint8_t* p;
    const uint8_t* end;
    bool ok = true;

    template <typename T> T get()
    {
        T v {};
        if ((size_t) (end - p) < sizeof (T)) { ok = false; p = end; return v; }
        std::memcpy (&v, p, sizeof (T));
        p += sizeof (T);
        return v;
    }
    std::vector<float> floats (int n) { std::vector<float> v ((size_t) n); for (auto& x : v) x = get<float>(); return v; }
};

Band readBand (Reader& r, size_t rhoPoints, bool rho, size_t crossPoints, bool crossOnGrid)
{
    Band b;
    b.grid.resize (r.get<uint16_t>());
    uint32_t at = 0;
    for (auto& g : b.grid) g = at += r.get<uint32_t>();
    for (auto& q : b.path)
    {
        q.rate = r.get<float>(); q.end = r.get<float>(); q.energyDb = r.get<float>();
        q.db.resize (b.grid.size());
        int16_t v = 0;
        for (auto& x : q.db) { v = (int16_t) (v + r.get<int16_t>()); x = 0.01f * v; }
        if (rho) { q.rho.resize (rhoPoints); for (auto& x : q.rho) x = r.get<uint8_t>() / 255.0f; }
        q.cross.resize (crossOnGrid ? b.grid.size() : crossPoints);
        for (auto& x : q.cross) x = r.get<int8_t>() / 127.0f;
    }
    if (b.grid.empty()) r.ok = false;
    return b;
}

Part readPart (Reader& r)
{
    Part a;
    a.fs = r.get<uint32_t>(); a.frames = r.get<uint32_t>();
    const int bands = r.get<uint8_t>();
    for (auto& o : a.onset) o = r.get<uint32_t>();
    a.rhoT = r.floats (r.get<uint8_t>());
    a.crossT = r.floats (r.get<uint8_t>());
    for (int k = 0; k < bands && r.ok; ++k) a.thirds.push_back (readBand (r, a.rhoT.size(), true, a.crossT.size(), false));
    const int octaves = r.get<uint8_t>();
    const bool cross = r.get<uint8_t>() != 0;
    for (int k = 0; k < octaves && r.ok; ++k) a.octaves.push_back (readBand (r, 0, false, 0, cross));
    if (a.fs == 0 || a.frames == 0 || a.thirds.empty()) r.ok = false;
    return a;
}

void readDetails (Reader& r, Part& a)
{
    a.bandLimited = true;
    a.details.resize (r.get<uint8_t>());
    for (auto& d : a.details)
        for (size_t p = 0; p < kPaths && r.ok; ++p)
        {
            const float scale = r.get<float>() / 32767.0f;
            const size_t echoes = r.get<uint16_t>();
            uint32_t at = 0;
            for (size_t i = 0; i < echoes && r.ok; ++i)
            {
                at += r.get<uint16_t>();
                const int damping = r.get<uint8_t>();
                if (damping >= (int) std::size (kDamping)) { r.ok = false; break; }
                d.echoes[p].push_back ({ 0.25f * (float) at, scale * r.get<int16_t>(), damping });
            }
            const size_t loops = r.get<uint16_t>();
            for (size_t i = 0; i < loops && r.ok; ++i)
            {
                const int lag = r.get<uint16_t>();
                d.loops[p].push_back ({ lag, r.get<int16_t>() / 32767.0f });
            }
        }
}

// ---- noise

struct Random
{
    uint64_t s[4];
    explicit Random (uint64_t seed)
    {
        for (auto& x : s)
        {
            uint64_t z = (seed += 0x9e3779b97f4a7c15ull);
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
            x = z ^ (z >> 31);
        }
    }
    static uint64_t rotl (uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
    double uniform()
    {
        const uint64_t out = rotl (s[0] + s[3], 23) + s[0], t = s[1] << 17;
        s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3]; s[2] ^= t; s[3] = rotl (s[3], 45);
        return (double) (out >> 11) * 0x1.0p-52 - 1.0;
    }
    void normals (double& a, double& b)
    {
        double q;
        do { a = uniform(); b = uniform(); q = a * a + b * b; } while (q >= 1.0 || q == 0.0);
        q = std::sqrt (-2.0 * std::log (q) / q);
        a *= q; b *= q;
    }
};

uint32_t crc32 (const std::string& text)
{
    uint32_t c = 0xffffffffu;
    for (unsigned char ch : text)
    {
        c ^= ch;
        for (int i = 0; i < 8; ++i) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}

// ---- bands

double centre (int k) { return 1000.0 * std::pow (2.0, (k - 15) / 3.0); }

struct Plan
{
    int first = 0, bins = 0, step = 1, size = 0, rate = 0;
    Vec gain;
    const RealFft* fft = nullptr;
    double window = 0, fade = 0;
};

struct Local
{
    int n = 0, span = 2;
    Vec cosine, sine, late;
    std::vector<int> half;

    void prepare (int frames, double rate, double w, Smoothing m, double start)
    {
        n = frames;
        span = std::max ((int) (w * rate), 3) - 1;
        cosine.resize ((size_t) span); sine.resize ((size_t) span);
        for (int i = 0; i < span; ++i) { cosine[(size_t) i] = std::cos (2 * kPi * i / span); sine[(size_t) i] = std::sin (2 * kPi * i / span); }
        late.resize ((size_t) n); half.resize ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double t = std::max (i / rate - start, 0.0);
            late[(size_t) i] = std::clamp (t / (m.divisor * w) - 1.0, 0.0, 1.0);
            half[(size_t) i] = std::max ((int) (std::clamp (t / m.divisor, w, std::max (w, m.longest)) * rate / 2), 1);
        }
    }

    void operator() (const Vec& e, Vec& out, Vec& s0, Vec& sc, Vec& ss) const
    {
        s0.resize ((size_t) n + 1); sc.resize ((size_t) n + 1); ss.resize ((size_t) n + 1);
        double a = 0, b = 0, c = 0;
        s0[(size_t) n] = sc[(size_t) n] = ss[(size_t) n] = 0;
        int j = (n - 1) % span;
        for (int i = n - 1; i >= 0; --i)
        {
            const double x = e[(size_t) i];
            s0[(size_t) i] = a += x; sc[(size_t) i] = b += x * cosine[(size_t) j]; ss[(size_t) i] = c += x * sine[(size_t) j];
            if (--j < 0) j = span - 1;
        }
        const int ahead = span / 2, behind = span - ahead;
        const double norm = 1.0 / span;
        j = (span - behind % span) % span;
        for (int i = 0; i < n; ++i)
        {
            const size_t lo = (size_t) std::max (i - behind, 0), hi = (size_t) std::min (i + ahead + 1, n);
            const double near = norm * (s0[lo] - s0[hi] - cosine[(size_t) j] * (sc[lo] - sc[hi]) - sine[(size_t) j] * (ss[lo] - ss[hi]));
            const double l = late[(size_t) i];
            double v = near;
            if (l > 0)
            {
                const size_t p = (size_t) std::max (i - half[(size_t) i], 0), q = (size_t) std::min (i + half[(size_t) i] + 1, n);
                v = (1 - l) * near + l * (s0[p] - s0[q]) / (double) (q - p);
            }
            out[(size_t) i] = v;
            if (++j == span) j = 0;
        }
    }
};

template <typename X> double interpolate (const std::vector<X>& xs, const std::vector<float>& ys, double x, size_t& at, double right)
{
    if (x > xs.back()) return right;
    if (x <= xs.front()) return ys.front();
    while (at + 1 < xs.size() && xs[at + 1] < x) ++at;
    const double x0 = xs[at], x1 = xs[at + 1];
    return ys[at] + (ys[at + 1] - ys[at]) * (x - x0) / (x1 - x0);
}

struct Grid
{
    int rate, size, bins;
    Smoothing smoothing;
    std::map<int, std::unique_ptr<RealFft>> ffts;
    std::vector<Plan> thirds, octaves;

    Grid (const Part& part, int sampleRate, int smooth) : rate (sampleRate), size (Generator::fftSize (part, sampleRate)), bins (size / 2 + 1), smoothing (kSmoothing[smooth])
    {
        int count = 0;
        while (count < (int) part.thirds.size() && centre (count) < 0.85 * rate / 2) ++count;
        const double df = (double) rate / size;
        std::vector<Vec> g ((size_t) count, Vec ((size_t) bins));
        for (int i = 0; i < bins; ++i)
        {
            const double f = i * df;
            if (part.bandLimited && f >= 0.5 * part.fs) break;
            if (f <= centre (0)) { g[0][(size_t) i] = 1; continue; }
            if (f >= centre (count - 1)) { g[(size_t) count - 1][(size_t) i] = 1; continue; }
            const double pos = 3.0 * std::log2 (f / 1000.0) + 15.0;
            const int k = std::clamp ((int) pos, 0, count - 2);
            const double c = std::cos (0.5 * kPi * (pos - k));
            g[(size_t) k][(size_t) i] = c * c;
            g[(size_t) k + 1][(size_t) i] = 1 - c * c;
        }
        for (int k = 0; k < count; ++k)
            thirds.push_back (plan (g[(size_t) k], k == count - 1 ? rate : centre (k), std::clamp (4.3 / centre (k), 0.001, 0.2), centre (k)));
        for (int j = 0; j < (int) part.octaves.size(); ++j)
        {
            Vec sum ((size_t) bins);
            for (int k = 2 + 3 * j; k < std::min (5 + 3 * j, count); ++k)
                for (int i = 0; i < bins; ++i) sum[(size_t) i] += g[(size_t) k][(size_t) i];
            const double c = 62.5 * std::pow (2.0, j);
            octaves.push_back (plan (sum, 1.6 * c, std::max (kOctaveCycles / c, 0.001), c));
        }
    }

    Plan plan (const Vec& g, double top, double window, double lowest)
    {
        Plan p;
        while (p.step < 1024 && rate / (2.0 * p.step) / 2 >= VAPOR_OVERSAMPLE * top) p.step *= 2;
        p.size = size / p.step; p.rate = rate; p.window = window; p.fade = kFadeCycles / lowest;
        int lo = 0, hi = p.size / 2;
        while (lo < hi && g[(size_t) lo] == 0) ++lo;
        while (hi > lo && g[(size_t) hi] == 0) --hi;
        p.first = lo; p.bins = hi - lo + 1;
        p.gain.assign (g.begin() + lo, g.begin() + hi + 1);
        auto& f = ffts[p.size];
        if (! f) f = std::make_unique<RealFft> (p.size);
        p.fft = f.get();
        return p;
    }
};

// ---- one path

struct Spectrum { Vec re, im; explicit Spectrum (int bins) : re ((size_t) bins), im ((size_t) bins) {} };

struct PathRender
{
    const Part& part;
    const Grid& grid;
    int path, frames, onset;
    RealFft::Work work;
    Vec re, im, time, s0, sc, ss, e, wide, scratch;

    struct State { Local local, slow; Vec amplitude, head, link, rest, weight, early; int n = 0, on = 0; double energy = 0; };

    PathRender (const Part& a, const Grid& g, int p) : part (a), grid (g), path (p)
    {
        const double scale = (double) g.rate / a.fs;
        frames = Generator::framesAt (a, g.rate);
        onset = (int) std::nearbyint (a.onset[(size_t) p] * scale);
    }

    void band (const Spectrum& X, const Plan& p, Vec& out, int n)
    {
        const size_t bins = (size_t) p.size / 2 + 1;
        re.assign (bins, 0); im.assign (bins, 0); time.resize ((size_t) p.size);
        for (int i = 0; i < p.bins; ++i)
        {
            const size_t b = (size_t) (p.first + i);
            re[b] = X.re[b] * p.gain[(size_t) i]; im[b] = X.im[b] * p.gain[(size_t) i];
        }
        p.fft->inverse (re.data(), im.data(), time.data(), 1.0 / grid.size, work);
        out.assign (time.begin(), time.begin() + n);
    }

    void add (const Vec& b, const Plan& p, Spectrum& Y)
    {
        time.assign ((size_t) p.size, 0);
        std::copy (b.begin(), b.end(), time.begin());
        const size_t bins = (size_t) p.size / 2 + 1;
        re.resize (bins); im.resize (bins);
        p.fft->forward (time.data(), re.data(), im.data(), work);
        for (size_t i = 0; i < bins; ++i) { Y.re[i] += p.step * re[i]; Y.im[i] += p.step * im[i]; }
    }

    void localMean (const State& s, const Vec& x, Vec& out) { out.resize (x.size()); s.local (x, out, s0, sc, ss); }

    void unit (const State& s, Vec& b, bool natural)
    {
        scratch.resize (b.size());
        for (size_t i = 0; i < b.size(); ++i) scratch[i] = b[i] * b[i];
        localMean (s, scratch, e);
        if (natural && ! s.early.empty())
        {
            wide.resize (b.size());
            s.slow (scratch, wide, s0, sc, ss);
            for (size_t i = 0; i < b.size(); ++i) e[i] = wide[i] + s.early[i] * (e[i] - wide[i]);
        }
        for (size_t i = 0; i < b.size(); ++i) b[i] /= std::sqrt (std::max (e[i], 1e-30));
    }

    State prepare (const Plan& p, const Band& d, const Spectrum* head, bool octave)
    {
        State s;
        const double rate = (double) p.rate / p.step;
        s.n = (frames + p.step - 1) / p.step;
        s.on = (onset + p.step - 1) / p.step;
        s.local.prepare (s.n, rate, p.window, grid.smoothing, (double) part.onset[(size_t) path] / part.fs);
        if (part.correctUntil > 0)
        {
            s.slow.prepare (s.n, rate, p.window, kSlow, (double) part.onset[(size_t) path] / part.fs);
            s.early.resize ((size_t) s.n);
            for (int i = 0; i < s.n; ++i) s.early[(size_t) i] = std::clamp (2.0 - i / rate / part.correctUntil, 0.0, 1.0);
        }
        const auto& q = d.path[(size_t) path];
        s.energy = std::pow (10.0, q.energyDb / 10.0) * grid.rate / part.fs / p.step;
        s.amplitude.resize ((size_t) s.n);
        const double toGrid = part.fs / rate, last = d.grid.back();
        size_t at = 0;
        for (int i = 0; i < s.n; ++i)
        {
            const double x = i * toGrid;
            const double db = x > last ? q.db.back() + q.rate * (x - last) / part.fs : interpolate (d.grid, q.db, x, at, q.db.back());
            s.amplitude[(size_t) i] = db;
        }
        for (auto& x : s.amplitude) x = std::exp (x * 0.11512925464970228);
        for (int i = s.on; i < s.n; ++i)
        {
            const double u = (i * p.step - onset) / (p.fade * p.rate);
            if (u >= 1) break;
            const double a = std::sin (0.5 * kPi * std::max (u, 0.0));
            s.amplitude[(size_t) i] *= a * a;
        }
        if (octave)
        {
            s.weight.resize ((size_t) s.n);
            for (int i = 0; i < s.n; ++i) s.weight[(size_t) i] = std::clamp ((kOctaveEnd - i / rate) / (kOctaveEnd / 2), 0.0, 1.0);
        }
        if (head != nullptr && ! q.cross.empty())
        {
            band (*head, p, s.head, s.n);
            std::fill (s.head.begin(), s.head.begin() + std::min (s.on, s.n), 0.0);
            scratch.resize ((size_t) s.n);
            for (int i = 0; i < s.n; ++i) scratch[(size_t) i] = s.head[(size_t) i] * s.head[(size_t) i];
            localMean (s, scratch, e);
            const double least = 1e-9 * *std::max_element (e.begin(), e.end()) + 1e-30;
            s.link.resize ((size_t) s.n); s.rest.resize ((size_t) s.n);
            at = 0;
            for (int i = 0; i < s.n; ++i)
            {
                const size_t u = (size_t) i;
                const bool ok = e[u] > least;
                s.head[u] = ok ? s.head[u] / std::sqrt (e[u]) : 0.0;
                const double r = ! ok ? 0.0 : octave ? interpolate (d.grid, q.cross, i * toGrid, at, 0.0) : interpolate (part.crossT, q.cross, i / rate, at, 0.0);
                s.link[u] = r; s.rest[u] = std::sqrt (std::max (1 - r * r, 0.0));
            }
        }
        return s;
    }

    void fit (const State& s, Vec& b, bool natural = false)
    {
        std::fill (b.begin(), b.begin() + std::min (s.on, s.n), 0.0);
        if (! s.head.empty())
        {
            scratch.resize (b.size());
            for (size_t i = 0; i < b.size(); ++i) scratch[i] = s.head[i] * b[i];
            localMean (s, scratch, e);
            for (size_t i = 0; i < b.size(); ++i) b[i] -= s.head[i] * e[i];
            unit (s, b, natural);
            for (size_t i = 0; i < b.size(); ++i) b[i] = s.link[i] * s.head[i] + s.rest[i] * b[i];
        }
        unit (s, b, natural);
        double sum = 0;
        for (size_t i = 0; i < b.size(); ++i) { b[i] *= s.amplitude[i]; sum += b[i] * b[i]; }
        const double g = std::sqrt (s.energy / std::max (sum, 1e-30));
        for (auto& x : b) x *= g;
    }

    Vec run (const Spectrum& fixed, const Spectrum& varied, const Spectrum* head, const StopCheck& stopped)
    {
        std::vector<State> thirds, octaves;
        for (size_t k = 0; k < grid.thirds.size(); ++k)
        {
            if (stopped()) return {};
            thirds.push_back (prepare (grid.thirds[k], part.thirds[k], head, false));
        }
        for (size_t k = 0; k < grid.octaves.size(); ++k)
        {
            if (stopped()) return {};
            octaves.push_back (prepare (grid.octaves[k], part.octaves[k], head, true));
        }
        Spectrum Y (grid.bins);
        Vec b, other;
        for (int pass = 0; pass <= kPasses; ++pass)
        {
            Spectrum next (grid.bins);
            for (size_t k = 0; k < grid.thirds.size(); ++k)
            {
                if (stopped()) return {};
                const auto& p = grid.thirds[k];
                const auto& s = thirds[k];
                if (pass == 0)
                {
                    band (fixed, p, b, s.n);
                    const auto& rho = part.thirds[k].path[(size_t) path].rho;
                    if (! rho.empty())
                    {
                        band (varied, p, other, s.n);
                        size_t at = 0;
                        const double rate = (double) p.rate / p.step;
                        for (int i = 0; i < s.n; ++i)
                        {
                            const double r = std::clamp (interpolate (part.rhoT, rho, i / rate, at, rho.back()), 0.0, 1.0);
                            b[(size_t) i] = std::sqrt (r) * b[(size_t) i] + std::sqrt (1 - r) * other[(size_t) i];
                        }
                    }
                }
                else band (Y, p, b, s.n);
                if (pass > 0 && part.correctUntil > 0)
                {
                    other = b;
                    fit (s, other);
                    for (size_t i = 0; i < b.size() && s.early[i] > 0; ++i) b[i] += s.early[i] * (other[i] - b[i]);
                }
                else fit (s, b, pass == 0);
                add (b, p, next);
            }
            std::vector<Vec> change (grid.octaves.size());
            for (size_t k = 0; k < grid.octaves.size(); ++k)
            {
                if (stopped()) return {};
                const auto& s = octaves[k];
                band (next, grid.octaves[k], b, s.n);
                other = b;
                fit (s, other);
                for (size_t i = 0; i < b.size(); ++i) other[i] = s.weight[i] * (other[i] - b[i]);
                change[k] = other;
            }
            for (size_t k = 0; k < change.size(); ++k) add (change[k], grid.octaves[k], next);
            std::swap (Y, next);
        }
        Vec out ((size_t) grid.size);
        RealFft (grid.size).inverse (Y.re.data(), Y.im.data(), out.data(), 1.0 / grid.size, work);
        out.resize ((size_t) frames);
        std::fill (out.begin(), out.begin() + std::min (onset, frames), 0.0);
        return out;
    }
};

Spectrum noiseSpectrum (const Generator& g, uint64_t seed, const Grid& grid, int clicks, int part, int path, int kind)
{
    const int bins = grid.bins;
    Spectrum x (bins);
    if (g.noise != nullptr) { g.noise (g.noiseContext, part, path, kind, x.re.data(), x.im.data(), bins); return x; }
    Random random (seed);
    if (clicks > 0)
    {
        const double gap = (double) grid.rate / clicks;
        const int count = (int) (grid.size / gap);
        Vec time ((size_t) grid.size);
        for (int i = 0; i < count; ++i)
        {
            double a, b;
            random.normals (a, b);
            const double at = 0.5 * (random.uniform() + 1.0) * grid.size;
            time[std::min ((size_t) at, time.size() - 1)] += a;
        }
        RealFft::Work work;
        RealFft (grid.size).forward (time.data(), x.re.data(), x.im.data(), work);
        return x;
    }
    const double scale = std::sqrt ((double) (bins - 1));
    for (size_t i = 0; i < (size_t) bins; ++i) { random.normals (x.re[i], x.im[i]); x.re[i] *= scale; x.im[i] *= scale; }
    x.im.front() = x.im.back() = 0;
    return x;
}

void recirculate (Spectrum& x, const Grid& grid, const std::vector<Loop>& loops, double fs)
{
    if (loops.empty()) return;
    Vec time ((size_t) kLoopSize), re ((size_t) kLoopSize / 2 + 1), im (re.size());
    time[0] = 1;
    for (const auto& l : loops) if (l.lag < kLoopSize) time[(size_t) l.lag] -= l.gain;
    RealFft::Work work;
    RealFft (kLoopSize).forward (time.data(), re.data(), im.data(), work);
    for (size_t i = 0; i < re.size(); ++i) re[i] = std::clamp (-10 * std::log10 (re[i] * re[i] + im[i] * im[i] + 1e-12), -30.0, 30.0);
    for (int i = 0; i < grid.bins; ++i)
    {
        const double at = (double) i * grid.rate / grid.size * kLoopSize / fs;
        const size_t k = (size_t) at;
        if (k + 1 >= re.size()) break;
        const double g = std::exp ((re[k] + (re[k + 1] - re[k]) * (at - (double) k)) * 0.11512925464970228);
        x.re[(size_t) i] *= g; x.im[(size_t) i] *= g;
    }
}

const std::vector<Vec>& echoShapes()
{
    static const std::vector<Vec> shapes = [] {
        constexpr int size = 1024, fine = size * kEchoSteps;
        std::vector<Vec> all;
        const RealFft fft (fine);
        RealFft::Work work;
        for (const double d : kDamping)
        {
            Vec re ((size_t) fine / 2 + 1), im (re.size()), y ((size_t) fine);
            for (int i = 0; i <= size / 2; ++i)
            {
                const double w = 2 * kPi * i / size, hz = 48000.0 * i / size;
                const double cr = 1 - d * std::cos (w), ci = d * std::sin (w), q = (1 - d) * (1 - d) / ((cr * cr + ci * ci) * (cr * cr + ci * ci));
                double a = q * (cr * cr - ci * ci), b = -2 * q * cr * ci;
                const double edge = 0.5 * (1 + std::cos (kPi * std::clamp ((hz - 18000) / 5000, 0.0, 1.0))), turn = -w * kEchoBefore, c = std::cos (turn), s = std::sin (turn);
                re[(size_t) i] = edge * (a * c - b * s); im[(size_t) i] = edge * (a * s + b * c);
            }
            fft.inverse (re.data(), im.data(), y.data(), 1.0, work);
            y.resize ((size_t) (kEchoLength * kEchoSteps + 1));
            double sum = 0;
            for (int i = 0; i < kEchoLength; ++i) sum += y[(size_t) (i * kEchoSteps)] * y[(size_t) (i * kEchoSteps)];
            for (auto& v : y) v /= std::sqrt (sum);
            all.push_back (std::move (y));
        }
        return all;
    }();
    return shapes;
}

void addEchoes (Vec& y, const std::vector<Echo>& echoes, double fs, int rate)
{
    const auto& shapes = echoShapes();
    const double step = fs / rate;
    for (const auto& e : echoes)
    {
        const auto& shape = shapes[(size_t) e.damping];
        const double start = e.time - kEchoBefore;
        const int first = std::max ((int) std::ceil (start / step), 0), last = std::min ((int) std::floor ((start + kEchoLength - 1) / step), (int) y.size() - 1);
        for (int i = first; i <= last; ++i)
        {
            const double at = (i * step - start) * kEchoSteps;
            const size_t k = std::min ((size_t) at, shape.size() - 2);
            y[(size_t) i] += e.gain * (shape[k] + (shape[k + 1] - shape[k]) * (at - (double) k));
        }
    }
}
}

// ---- generator

int Generator::framesAt (const Part& part, int rate) { return (int) std::nearbyint (part.frames * ((double) rate / part.fs)); }

int Generator::headFrames (const Program& p, int rate)
{
    return p.split ? std::min (framesAt (p.tail, rate), (int) std::ceil (p.splitEnd * rate)) : framesAt (p.head, rate);
}

int Generator::fftSize (const Part& part, int rate)
{
    const int need = framesAt (part, rate) + (int) (0.4 * rate);
    int n = 4096;
    while (n < need) n *= 2;
    return n;
}

bool Generator::loadFile (const void* data, size_t size)
{
    Reader r { (const uint8_t*) data, (const uint8_t*) data + size };
    const bool magic = size > 14 && std::memcmp (r.p, "VAPR", 4) == 0;
    if (! magic) return false;
    r.p += 4;
    const int version = r.get<uint16_t>();
    const size_t length = r.get<uint32_t>();
    const float gain = r.get<float>();
    std::vector<uint8_t> raw;
    if (version < 1 || version > 2 || length > (1u << 30) || ! Inflate::zlib (r.p, (size_t) (r.end - r.p), raw, length) || ! loadRaw (raw.data(), raw.size())) return false;
    setGain = gain;
    return true;
}

bool Generator::loadRaw (const void* data, size_t size)
{
    Reader r { (const uint8_t*) data, (const uint8_t*) data + size };
    std::vector<Program> list;
    int count = r.get<uint16_t>();
    const bool extended = count == 0xffff;
    if (extended)
    {
        if (r.get<uint16_t>() != 2) return false;
        count = r.get<uint16_t>();
    }
    for (int i = 0; i < count && r.ok; ++i)
    {
        Program p;
        const size_t length = r.get<uint16_t>();
        if ((size_t) (r.end - r.p) < length) return false;
        p.name.assign ((const char*) r.p, length);
        r.p += length;
        p.variant = r.get<uint8_t>();
        p.smooth = r.get<uint8_t>();
        if (p.smooth >= (int) std::size (kSmoothing)) return false;
        for (auto& c : p.clicks) c = r.get<uint16_t>();
        for (auto* v : { &p.earlyDb, &p.lateDb, &p.masterDb }) *v = r.get<float>();
        float correctUntil = 0;
        if (extended)
        {
            p.seed = r.get<uint32_t>();
            p.split = r.get<uint8_t>() != 0;
            p.splitStart = r.get<float>(); p.splitEnd = r.get<float>();
            correctUntil = r.get<float>();
        }
        if (! p.split)
        {
            p.head = readPart (r);
            if (extended && r.ok) readDetails (r, p.head);
        }
        if (r.ok) p.tail = readPart (r);
        if (extended && r.ok)
        {
            p.head.correctUntil = p.tail.correctUntil = correctUntil;
            readDetails (r, p.tail);
        }
        list.push_back (std::move (p));
    }
    if (! r.ok || r.p != r.end) return false;
    for (const auto& p : list) if (p.split && ! (p.splitEnd > p.splitStart && p.splitStart >= 0)) return false;
    programs = std::move (list);
    return true;
}

int Generator::find (const std::string& name) const
{
    for (size_t i = 0; i < programs.size(); ++i) if (programs[i].name == name) return (int) i;
    return -1;
}

Impulse Generator::mixed (int index, const Pair& pair) const
{
    const auto& p = programs[(size_t) index];
    const auto gain = [&] (float db) { return db <= -20.0f ? 0.0 : std::pow (10.0, (db + p.masterDb) / 20.0); };
    const double early = gain (p.earlyDb), late = gain (p.lateDb);
    Impulse out;
    out.rate = pair.head.rate;
    out.frames = std::max (pair.head.frames, pair.tail.frames);
    for (size_t c = 0; c < kPaths; ++c)
    {
        auto& y = out.path[c];
        y.assign ((size_t) out.frames, 0.0f);
        for (size_t i = 0; i < pair.head.path[c].size(); ++i) y[i] += (float) (early * pair.head.path[c][i]);
        for (size_t i = 0; i < pair.tail.path[c].size(); ++i) y[i] += (float) (late * pair.tail.path[c][i]);
    }
    return out;
}

Pair Generator::render (int index, int take, int rate, int threads, int variant, const StopCheck& stop) const
{
    const auto& program = programs[(size_t) index];
    const Part* parts[2] = { &program.head, &program.tail };
    std::unique_ptr<Grid> grids[2];
    for (int i = program.split ? 1 : 0; i < 2; ++i) grids[i] = std::make_unique<Grid> (*parts[i], rate, program.smooth);
    const int v = variant < 0 ? program.variant : variant;
    uint64_t seeds[2];
    for (int i = 0; i < 2; ++i) seeds[i] = (uint64_t) ((program.seed != 0 ? program.seed + (i == 0 ? 0u : 0x9e3779b9u) : crc32 (program.name + (i == 0 ? "/head" : "/tail"))) | 1u) + 15838ull * (uint64_t) v;
    Pair out;
    Impulse* impulses[2] = { &out.head, &out.tail };
    std::atomic<int> next { 0 };
    std::atomic<bool> halted { false };
    const StopCheck stopped = [&] {
        if (! halted.load() && stop && stop()) halted = true;
        return halted.load();
    };
    auto worker = [&] {
        for (int p; (p = next++) < kPaths;)
        {
            Vec head;
            for (int i = program.split ? 1 : 0; i < 2; ++i)
            {
                if (stopped()) return;
                const auto& g = *grids[i];
                const uint64_t fixedSeed = seeds[i] * 31 + (uint64_t) p, variedSeed = (uint64_t) take * 131 + 7919ull * (uint64_t) p + 17 + (seeds[i] & 0xffff) * 1000003ull;
                auto fixed = noiseSpectrum (*this, fixedSeed, g, program.clicks[(size_t) i], i, p, 0);
                auto varied = noiseSpectrum (*this, variedSeed, g, program.clicks[(size_t) i], i, p, 1);
                const auto* detail = parts[i]->details.empty() ? nullptr : &parts[i]->details[(size_t) (take - 1) % parts[i]->details.size()];
                if (detail != nullptr) for (auto* x : { &fixed, &varied }) recirculate (*x, g, detail->loops[(size_t) p], parts[i]->fs);
                PathRender r (*parts[i], g, p);
                std::unique_ptr<Spectrum> link;
                if (i == 1 && ! program.split && ! parts[1]->crossT.empty())
                {
                    link = std::make_unique<Spectrum> (g.bins);
                    Vec x ((size_t) g.size);
                    std::copy (head.begin(), head.begin() + (std::ptrdiff_t) std::min (head.size(), (size_t) r.frames), x.begin());
                    RealFft (g.size).forward (x.data(), link->re.data(), link->im.data(), r.work);
                }
                auto y = r.run (fixed, varied, link.get(), stopped);
                if (halted.load()) return;
                if (i == 0) head = y;
                if (detail != nullptr) addEchoes (y, detail->echoes[(size_t) p], parts[i]->fs, rate);
                impulses[i]->path[(size_t) p].assign (y.begin(), y.end());
            }
        }
    };
    std::vector<std::thread> pool;
    for (int i = 1; i < std::min (threads, kPaths); ++i) pool.emplace_back (worker);
    worker();
    for (auto& t : pool) t.join();
    if (halted.load()) return {};
    if (program.split)
    {
        const int frames = headFrames (program, rate);
        for (size_t p = 0; p < kPaths; ++p)
        {
            auto& head = out.head.path[p];
            auto& tail = out.tail.path[p];
            head.resize ((size_t) frames);
            for (int i = 0; i < frames; ++i)
            {
                const double u = std::clamp (((double) i / rate - program.splitStart) / (program.splitEnd - program.splitStart), 0.0, 1.0);
                const float whole = tail[(size_t) i];
                tail[(size_t) i] = (float) (whole * 0.5 * (1 - std::cos (kPi * u)));
                head[(size_t) i] = whole - tail[(size_t) i];
            }
        }
    }
    for (auto* i : impulses) { i->rate = rate; i->frames = (int) i->path[0].size(); }
    return out;
}
}
