// Concert7 - open source true stereo convolution reverb
// Copyright (C) 2026 pschopen, GPL-3.0-or-later

#include "IRDesigner.h"
#include "../Parameters.h"
#include "AudioFFT.h"
#include "Distance.h"
#include "PostProcessing.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <cstdlib>
#include <future>
#include <tuple>
#include <algorithm>
#include <limits>
#include <atomic>
#include <mutex>
#include <numeric>

namespace concert7
{
using namespace juce;


namespace
{
    constexpr float kSplitMaxSeconds  = 0.08f;  // early/late crossover after the onset
    constexpr float kSplitFadeSeconds = 0.02f;
    constexpr float kOffsetFadeSeconds = 0.002f; // fade-in where a negative offset cuts the response
    constexpr double kVlfCrossoverHz  = 76.0;   // Very Low Freq's band (weight 1 / (1 + (f / fc)^4))
    constexpr float kNormTargetPower  = 0.25f;  // white noise in -> -6 dB wet out (at kNormRate)
    constexpr double kNormRate        = 48000.0; // the same frequency response at every host rate
    constexpr float kDirectSeconds    = 0.006f; // the level is that of the reverb: the direct sound (1 ms before the
                                                // first sound to 5 ms after) is left out of the normalisation
    constexpr double kMinReverbShare  = 0.1;    // ... at most 10 dB louder than with the whole response
    constexpr int   kCrossfadeFrames  = 4;      // measured -> synthesised tail, at least
    constexpr float kCrossfadeSeconds = 0.2f;   // measured -> synthesised tail
    constexpr float kMaxBoostDb       = 120.0f; // numeric guard only, the band cap does the real limiting
    constexpr float kLateFitStart     = 0.06f;  // RT is fitted on the late reverb, after the early reflections
    constexpr float kTailDb           = 90.0f;  // the response ends where its slowest bin has decayed by this much
    constexpr float kCapMarginDb      = 6.0f;   // allowed excess over the target decay line
    constexpr float kEndToleranceDb   = 1.5f;   // the valid range ends where the level leaves the decay line by more
    constexpr float kEndWindowSeconds = 0.08f;  // ... averaged over +- this
    constexpr float kEndBackoffSeconds = 0.5f;  // ... and at most this much (or half the late range) earlier than the
                                                //     fade / floor detection
    constexpr double kFloorFlatness   = 0.1;    // a noise floor before a fade-out changes by less than this share of the decay rate
    constexpr float kSmoothCutDb      = 9.0f;   // Smooth: largest cut of a resonance / envelope bump
    constexpr float kSmoothBoostDb    = 3.0f;   // Smooth: largest lift of a dip
    constexpr float kSmoothRampSeconds = 0.05f; // Smooth: envelope correction fades in after the split
    constexpr float kSmoothLowHz      = 40.0f;  // Smooth: frequency range of the resonance correction
    constexpr float kSmoothHighHz     = 16000.0f;
    constexpr float kBinFitStart      = 0.12f;  // decay of every bin: fitted from here on (after the early part)
    constexpr int   kMinBinFrames     = 6;
    constexpr float kBinRTRange       = 3.0f;   // a bin's reverb time stays within this factor of its band's

    /** Decay Time: a small damping of the highs in 1/s that the rebuild keeps the same at every decay,
        1/RT = (1/RT0 - a) / k + a: up to 2 kHz the reverb time scales with the decay exactly, above it a little less,
        most in the top octave. Tuned values. */
    float fixedDamping (float f)
    {
        const float o = jlimit (0.0f, 3.0f, std::log2 (f / 2000.0f));
        return 0.00084f * (std::exp (1.775f * o) - 1.0f);
    }

    /** Start level the rebuild gives the late reverb (dB) at a decay setting of rt seconds, against 2.37 s: it lets the
        late energy grow about with the decay from 1 to 5.6 s and less above, and starts short decays a little louder.
        The reflections keep their level. Tuned values, one curve for the first banks, one for the second banks
        (Halls2, Plates2, ...). */
    float lateStartDb (float rt, bool secondBank)
    {
        static constexpr float c[2][5] = { { -1.094f, 0.01287f, -0.4444f, -0.01412f, 0.02422f },
                                           { -1.252f, 0.2821f, -0.4944f, -0.02001f, 0.02449f } };
        const float x = jlimit (-3.19f, 3.53f, std::log2 (rt / 2.37f));
        const auto& k = c[secondBank ? 1 : 0];
        return x * (k[0] + x * (k[1] + x * (k[2] + x * (k[3] + x * k[4]))));
    }

    /** Factor on the reverb time of a band over the Decay Time factor (the setting against the factory one), on top of
        the fixed damping: the rebuild lets short decays keep more of their highs and long ones a little less, centred on
        the top octaves; below x0.2 and above x7.5 the whole band moves as well. Tuned values, one shape for the first
        banks, one for the second banks.
        At the shortest settings the bass that rings on is that of the reflection block, which limitBlockTail shortens. */
    float bandCorrection (float f, float factor, bool secondBank)
    {
        struct Shape { float centre, width, tau, ramp, c[8]; };
        static constexpr Shape shapes[2] = {
            { 2.8f, 1.0f, 0.3f, 0.22f, { -0.203f, -0.009051f, -0.03936f, -0.02191f, 0.1335f, 0.03913f, 0.06807f, 0.217f } },
            { 3.5f, 1.2f, 0.2f, 0.1f, { -0.1976f, -0.02432f, -0.03397f, -0.003947f, 0.1267f, 0.05907f, 0.1302f, 0.1998f } } };
        const auto& s = shapes[secondBank ? 1 : 0];
        const auto& c = s.c;
        const float u = jlimit (std::log2 (0.063f), 4.0f, std::log2 (f / 1000.0f));
        const float v = jlimit (std::log (0.1f), std::log (40.0f), std::log (factor));
        const float w = std::exp (-0.5f * (u - s.centre) * (u - s.centre) / (s.width * s.width));
        const float neg = std::min (v, 0.0f), pos = std::tanh (std::max (v, 0.0f) / s.tau);
        const float lo = std::max (std::log (0.2f) - v, 0.0f);
        const float hi = jlimit (0.0f, std::log (2.0f), v - std::log (7.5f));
        const float all = std::min (std::abs (v) / s.ramp, 1.0f);
        return std::exp (w * (c[0] * neg + c[1] * pos + c[2] * neg * neg + c[5] * lo + c[7] * hi)
                         + c[3] * all + c[4] * lo + c[6] * hi);
    }

    /** The roll-off filters when opened above the factory value, |H|^2 = (1 + (f / (a fs))^(2 p))^-q. Early and the
        second banks' reverb: the same shape as below the factory value (RolloffMove: q first-order poles at a x fs), so
        one filter moves both ways. The first banks' reverb: a shape of its own above the factory value. Both are 0 dB
        at the factory value. Lift of opening from fs to to (to >= kRolloffBypassHz: no filter). */
    struct RolloffShape { float a, p, q; };
    constexpr RolloffShape kLateRolloffFirst { 0.95f, 1.1f, 4.0f };
    constexpr RolloffShape kLateRolloffSecond { 0.82f, 1.0f, 2.0f };    // = RolloffMove::late (true)
    constexpr RolloffShape kEarlyRolloff  { 1.0f, 1.0f, 1.0f };     // = RolloffMove::early()

    float rolloffDb (const RolloffShape& r, float f, float fs)
    {
        return -10.0f * r.q * std::log10 (1.0f + std::pow (f / (r.a * fs), 2.0f * r.p));
    }

    float rolloffLiftDb (const RolloffShape& r, float f, float from, float to)
    {
        if (from <= 0.0f) return 0.0f;
        const float lift = (to >= kRolloffBypassHz ? 0.0f : rolloffDb (r, f, to)) - rolloffDb (r, f, from);
        return jlimit (0.0f, 48.0f, lift);
    }

    constexpr double kCoherenceRidge  = 1e-3;
    constexpr int   kPhaseTableSize   = 4096;   // synthesised tail: random phases from a table
    constexpr float kVariantMatchSeconds = 0.01f; // late variant: block length of its energy match
    constexpr float kVariantMaxGain   = 4.0f;
    constexpr int64 kVariantSeed      = 0x7a11;
    constexpr int64 kWeaveSeed         = 0x3a7e0000;
    constexpr double kOwnTakeCorrelation = 0.5; // split captures: a take below this correlation is a variant of its own
    constexpr double kSameTakeCorrelation = 0.9999; // ... reflections above it are the same as the first take's
    constexpr float kShapeSmoothing   = 0.125f; // shape of a decay: smoothed over +- this share of the band's RT,
    constexpr float kShapeMinSeconds  = 0.085f; // ... at least +- this
    constexpr float kShapeNoiseSigmas = 3.0f;   // ... 0 within this many standard deviations of the smoothed level
    constexpr float kMaxShapeDb       = 12.0f;  // ... at most this far from the decay line
    constexpr int   kMinShapeFrames   = 8;      // ... only in bands with a valid range at least this long
    constexpr float kMinShapeDb       = 1.0f;   // ... and a shape at least this large
    constexpr double kPi = MathConstants<double>::pi;

    int stftSizeFor (double sr) { return sr <= 50000.0 ? 2048 : (sr <= 100000.0 ? 4096 : 8192); }


    /** Short-time Fourier transform with a periodic Hann window and 75 % overlap.
        Frame m is centred on sample m * hop. */
    struct Stft
    {
        explicit Stft (int size) : N (size), hop (size / 4), bins (size / 2 + 1), window ((size_t) size), frame ((size_t) size)
        {
            for (int n = 0; n < N; ++n)
                window[(size_t) n] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * n / N));
            fft.init ((size_t) N);
        }

        int numFrames (int len) const { return (len + N / 2) / hop + 2; }

        void forward (const float* x, int len, int m, float* re, float* im)
        {
            const int start = m * hop - N / 2;
            for (int n = 0; n < N; ++n)
            {
                const int idx = start + n;
                frame[(size_t) n] = (idx >= 0 && idx < len) ? x[idx] * window[(size_t) n] : 0.0f;
            }
            fft.fft (frame.data(), re, im);
        }

        void inverseAccumulate (const float* re, const float* im, int m, float* y, float* norm, int len)
        {
            fft.ifft (frame.data(), re, im);
            const int start = m * hop - N / 2;
            for (int n = 0; n < N; ++n)
            {
                const int idx = start + n;
                if (idx >= 0 && idx < len)
                {
                    const float w = window[(size_t) n];
                    y[idx] += frame[(size_t) n] * w;
                    norm[idx] += w * w;
                }
            }
        }

        int N, hop, bins;
        std::vector<float> window, frame;
        audiofft::AudioFFT fft;
    };

    std::vector<float> thirdOctaveCentres (double sr)
    {
        std::vector<float> f;
        for (int k = -16; k <= 12; ++k)
        {
            const double fc = 1000.0 * std::pow (2.0, k / 3.0);
            if (fc * std::pow (2.0, 1.0 / 6.0) < 0.48 * sr)
                f.push_back ((float) fc);
        }
        return f;
    }

    /** Linear interpolation over log frequency, clamped at both ends. */
    float interpLogFreq (const std::vector<float>& freqs, const std::vector<float>& values, float f)
    {
        if (freqs.empty()) return 0.0f;
        if (f <= freqs.front()) return values.front();
        if (f >= freqs.back()) return values.back();
        auto it = std::upper_bound (freqs.begin(), freqs.end(), f);
        const size_t i = (size_t) (it - freqs.begin());
        const float a = std::log (freqs[i - 1]), b = std::log (freqs[i]);
        const float t = (std::log (f) - a) / (b - a);
        return values[i - 1] + t * (values[i] - values[i - 1]);
    }

    /** RT60 from a frame energy series via Schroeder integration and a T20 (or T10) fit.
        Integration stops at endFrame (exclusive); tailEnergy accounts for the decay that
        continues below the noise floor (Lundeby style compensation). */
    float fitRT (const std::vector<double>& energy, int m0, double frameSeconds, int endFrame = -1, double tailEnergy = 0.0)
    {
        const int M = endFrame < 0 ? (int) energy.size() : std::min ((int) energy.size(), endFrame);
        if (m0 < 0 || m0 >= M - 3) return std::numeric_limits<float>::quiet_NaN();

        std::vector<double> S ((size_t) M + 1, 0.0);
        S[(size_t) M] = tailEnergy;
        for (int m = M - 1; m >= 0; --m)
            S[(size_t) m] = S[(size_t) m + 1] + energy[(size_t) m];
        const double ref = S[(size_t) m0];
        if (ref <= 1e-30) return std::numeric_limits<float>::quiet_NaN();

        auto edc = [&] (int m) { return 10.0 * std::log10 (std::max (S[(size_t) m] / ref, 1e-30)); };

        int m5 = -1, mEnd = -1;
        for (int m = m0; m < M; ++m)
            if (edc (m) <= -5.0) { m5 = m; break; }
        if (m5 < 0) return std::numeric_limits<float>::quiet_NaN();

        for (const double limit : { -25.0, -15.0 })
        {
            for (int m = m5; m < M; ++m)
                if (edc (m) <= limit) { mEnd = m; break; }
            if (mEnd >= 0) break;
        }
        if (mEnd < 0 || mEnd - m5 < 2) return std::numeric_limits<float>::quiet_NaN();

        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        const int n = mEnd - m5 + 1;
        for (int m = m5; m <= mEnd; ++m)
        {
            const double x = (m - m5) * frameSeconds, y = edc (m);
            sx += x; sy += y; sxx += x * x; sxy += x * y;
        }
        const double slope = (n * sxy - sx * sy) / std::max (1e-12, n * sxx - sx * sx);
        if (slope >= -1e-3) return std::numeric_limits<float>::quiet_NaN();
        return (float) (-60.0 / slope);
    }

    int detectOnset (const std::array<std::vector<float>, 4>& ch, double sr)
    {
        float peak = 0.0f;
        for (auto& c : ch)
            for (float v : c)
                peak = std::max (peak, std::abs (v));
        if (peak <= 0.0f) return 0;

        const float thr = peak * 0.05f; // -26 dB
        int first = std::numeric_limits<int>::max();
        for (auto& c : ch)
            for (size_t i = 0; i < c.size(); ++i)
                if (std::abs (c[i]) >= thr) { first = std::min (first, (int) i); break; }
        if (first == std::numeric_limits<int>::max()) return 0;
        return std::max (0, first - (int) (0.001 * sr));
    }

    /** Frame energies (sum over channels) per third-octave band. */
    struct BandEnergies
    {
        std::vector<float> centres;
        std::vector<std::vector<double>> energy; // [band][frame]
        int hop = 512;
        int frames = 0;
    };

    BandEnergies computeBandEnergies (const std::vector<const std::vector<float>*>& channels, double sr,
                                      const std::vector<std::pair<float, float>>& bands)
    {
        BandEnergies be;
        const int len = channels.empty() ? 0 : (int) channels.front()->size();
        Stft stft (stftSizeFor (sr));
        be.hop = stft.hop;
        be.frames = stft.numFrames (len);
        be.energy.assign (bands.size(), std::vector<double> ((size_t) be.frames, 0.0));

        std::vector<std::pair<int, int>> binRanges;
        for (auto& [lo, hi] : bands)
        {
            int a = (int) std::ceil (lo * stft.N / sr), b = (int) std::floor (hi * stft.N / sr);
            a = jlimit (1, stft.bins - 1, a);
            b = jlimit (a, stft.bins - 1, b);
            binRanges.push_back ({ a, b });
        }

        std::vector<float> re ((size_t) stft.bins), im ((size_t) stft.bins), power ((size_t) stft.bins);
        for (int m = 0; m < be.frames; ++m)
        {
            std::fill (power.begin(), power.end(), 0.0f);
            for (auto* c : channels)
            {
                if (c->empty()) continue;
                stft.forward (c->data(), len, m, re.data(), im.data());
                for (int k = 0; k < stft.bins; ++k)
                    power[(size_t) k] += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
            }
            for (size_t b = 0; b < bands.size(); ++b)
            {
                double e = 0.0;
                for (int k = binRanges[b].first; k <= binRanges[b].second; ++k)
                    e += power[(size_t) k];
                be.energy[b][(size_t) m] = e;
            }
        }
        return be;
    }

    std::vector<const std::vector<float>*> activeChannels (const std::array<std::vector<float>, 4>& ch, bool trueStereo)
    {
        if (trueStereo) return { &ch[0], &ch[1], &ch[2], &ch[3] };
        return { &ch[0], &ch[3] };
    }

    /** RBJ low pass, Butterworth Q, applied in place. */
    void lowPassInPlace (std::vector<float>& x, double sr, double fc)
    {
        if (fc >= std::min ((double) kRolloffBypassHz, 0.45 * sr)) return;
        const double w0 = 2.0 * kPi * fc / sr, cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * 0.7071067811865476);
        const double a0 = 1.0 + alpha;
        const double b0 = (1.0 - cw) * 0.5 / a0, b1 = (1.0 - cw) / a0, b2 = b0;
        const double a1 = -2.0 * cw / a0, a2 = (1.0 - alpha) / a0;
        double z1 = 0, z2 = 0;
        for (auto& v : x)
        {
            const double in = v, out = b0 * in + z1;
            z1 = b1 * in - a1 * out + z2;
            z2 = b2 * in - a2 * out;
            v = (float) out;
        }
    }

    /** The roll-off moved down from fromHz to toHz (the capture holds the filter at fromHz): n equal first-order
        low passes at k x toHz over the same at k x fromHz. Early: n 1, k 1; reverb: n 3, k 0.64; reverb of the
        second banks: n 2, k 0.82. */
    struct RolloffMove
    {
        int stages; float k;
        static RolloffMove early() { return { 1, 1.0f }; }
        static RolloffMove late (bool secondBank) { return secondBank ? RolloffMove { 2, 0.82f } : RolloffMove { 3, 0.64f }; }
        float power (float f, float toHz, float fromHz) const   // |H|^2
        {
            const float a = f / (k * toHz), b = f / (k * fromHz);
            return std::pow ((1.0f + b * b) / (1.0f + a * a), (float) stages);
        }
    };

    /** RolloffMove on the early reflections: first-order sections (bilinear, pre-warped), zero at k x fromHz, pole at
        k x toHz. */
    void rolloffMoveInPlace (std::vector<float>& x, double sr, RolloffMove r, double toHz, double fromHz)
    {
        if (std::abs (toHz - fromHz) < 0.5) return;  // either way: a pattern's head may be darker than this program's
        const auto c = [&] (double f) { return 1.0 / std::tan (kPi * std::min (r.k * f, 0.49 * sr) / sr); };
        const double az = c (fromHz), ap = c (toHz);
        const double b0 = (1.0 + az) / (1.0 + ap), b1 = (1.0 - az) / (1.0 + ap), a1 = (1.0 - ap) / (1.0 + ap);
        for (int s = 0; s < r.stages; ++s)
        {
            double xm = 0, ym = 0;
            for (auto& v : x)
            {
                const double in = v, out = b0 * in + b1 * xm - a1 * ym;
                xm = in; ym = out;
                v = (float) out;
            }
        }
    }

    void earlyRolloffInPlace (std::vector<float>& x, double sr, const DesignParams& p)
    {
        if (p.erRolloffFromHz > 0.0f) rolloffMoveInPlace (x, sr, RolloffMove::early(), p.erRolloffHz, p.erRolloffFromHz);
        else lowPassInPlace (x, sr, p.erRolloffHz);
    }


    /** Zero-phase (forward-backward) 2nd-order Butterworth low-pass at fc: weight 1 / (1 + (f / fc)^4). */
    std::vector<double> lowBandZeroPhase (const std::vector<float>& x, double sr, double fc)
    {
        const double w0 = 2.0 * kPi * fc / sr, cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * 0.7071067811865476);
        const double a0 = 1.0 + alpha;
        const double b0 = (1.0 - cw) * 0.5 / a0, b1 = (1.0 - cw) / a0, b2 = b0;
        const double a1 = -2.0 * cw / a0, a2 = (1.0 - alpha) / a0;
        std::vector<double> y (x.begin(), x.end());
        for (int pass = 0; pass < 2; ++pass)
        {
            double z1 = 0, z2 = 0;
            for (size_t i = 0; i < y.size(); ++i)
            {
                const size_t n = pass == 0 ? i : y.size() - 1 - i;
                const double in = y[n], out = b0 * in + z1;
                z1 = b1 * in - a1 * out + z2;
                z2 = b2 * in - a2 * out;
                y[n] = out;
            }
        }
        return y;
    }

    constexpr double kVlfMinGainDb = -30.0, kVlfMaxGainDb = 24.0;
    constexpr double kVlfCutKnee = 0.3;   // a timed cut's soft floor, as a share of its mean power ratio

    /** Very Low Freq on the finished response, early and late alike (all its parts: linear in the
        response): the low band (weight 1 / (1 + (f / kVlfCrossoverHz)^4)) gets the power ratio p.vlfDb,
        static or (p.vlfTimed) along the program's time course, r(t) = 1 + (ratio - 1) p.vlfCourse.share (t), a cut
        with a soft floor (kVlfCutKnee). */
    void vlfFinal (BuiltIR& out, const DesignParams& p)
    {
        if (out.sampleRate <= 0.0) return;
        const double ratio = p.vlfDb <= kVlfOffDb + 0.01f ? 0.0 : std::pow (10.0, p.vlfDb / 10.0);
        if (std::abs (ratio - 1.0) < 1e-4) return;
        const double sr = out.sampleRate, fc = kVlfCrossoverHz;

        std::vector<std::vector<float>*> bufs;
        auto addAll = [&] (std::array<std::vector<float>, 4>& a) { for (auto& v : a) if (! v.empty()) bufs.push_back (&v); };
        addAll (out.ch); addAll (out.late); addAll (out.variant);
        for (auto* list : { &out.chStrands, &out.lateStrands, &out.earlyTakes, &out.lateTakes })
            for (auto& a : *list) addAll (a);

        const int onset = std::max (0, (int) std::lround (out.onsetMs * 0.001 * sr));
        std::vector<float> amp;      // per sample (timed), else empty
        if (p.vlfTimed)
        {
            const double lo = std::pow (10.0, kVlfMinGainDb / 20.0), hi = std::pow (10.0, kVlfMaxGainDb / 20.0);
            const int len = out.length();
            // time zero: the first sample where the
            // response's energy (all paths, 48-sample mean) comes within 20 dB of its peak. With Weave, ch / late
            // hold only the part that stays, so the response is ch + late plus a strand (energy: their mean)
            std::vector<double> e ((size_t) len, 0.0), s ((size_t) len);
            auto addEnergy = [&] (const std::array<std::vector<float>, 4>* a, const std::array<std::vector<float>, 4>* b, double w) {
                for (size_t c = 0; c < 4; ++c)
                {
                    std::fill (s.begin(), s.end(), 0.0);
                    for (auto* x : { a, b })
                        if (x != nullptr)
                            for (size_t n = 0; n < (*x)[c].size() && n < (size_t) len; ++n) s[n] += (double) (*x)[c][n];
                    for (int n = 0; n < len; ++n) e[(size_t) n] += w * s[(size_t) n] * s[(size_t) n];
                }
            };
            addEnergy (&out.ch, &out.late, 1.0);
            const size_t strands = std::max (out.chStrands.size(), out.lateStrands.size());
            for (size_t k = 0; k < strands; ++k)
                addEnergy (k < out.chStrands.size() ? &out.chStrands[k] : nullptr,
                           k < out.lateStrands.size() ? &out.lateStrands[k] : nullptr, 1.0 / (double) strands);
            std::vector<double> k ((size_t) len, 0.0);
            double run = 0.0, peak = 0.0;
            for (int n = 0; n < len + 24; ++n)
            {
                if (n < len) run += e[(size_t) n];
                if (n >= 48) run -= e[(size_t) (n - 48)];
                if (n >= 24) { k[(size_t) (n - 24)] = run; peak = std::max (peak, run); }
            }
            int start = onset;
            for (int n = 0; n < len; ++n)
                if (k[(size_t) n] > peak * 0.01) { start = n; break; }
            // A cut: where the course asks for more than the low band holds (1 + (ratio - 1) s near or below 0), the
            // power ratio leaves that line smoothly instead of emptying the low band there, eps ln (1 + e^(r / eps)) with
            // eps = kVlfCutKnee x ratio: no moment is cut much deeper than the program's own cut.
            const double eps = ratio < 1.0 ? kVlfCutKnee * ratio : 0.0;
            amp.resize ((size_t) len);
            for (int n = 0; n < len; ++n)
            {
                double r = 1.0 + (ratio - 1.0) * p.vlfCourse.share ((n - start) / sr);
                if (eps > 0.0) r = eps * std::log1p (std::exp (std::min (50.0, r / eps)));
                amp[(size_t) n] = (float) jlimit (lo, hi, std::sqrt (std::max (0.0, r)));
            }
        }
        const double aStatic = std::sqrt (ratio);
        for (auto* x : bufs)
        {
            const auto y = lowBandZeroPhase (*x, sr, fc);
            for (size_t n = 0; n < x->size(); ++n)
            {
                const double g = amp.empty() ? aStatic : (n < amp.size() ? amp[n] : amp.back());
                (*x)[n] += (float) ((g - 1.0) * y[n]);
            }
        }
    }

    double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1e-12 * sum) break;
        }
        return sum;
    }

    /** The LF / HF multipliers (first and second banks alike). The multiplied band's weight is 1 / (1 + (f / (c xover))^(2 n)) (LF; mirrored
        for HF), c and n per side and direction: a longer bass reaches above its crossover, a shorter one only well
        below it; longer highs set in below the crossover, shorter ones only above it. */
    struct MultShape { float c, n; };
    constexpr MultShape kLowUp { 1.5f, 2.2f }, kLowDown { 0.45f, 1.2f },
                        kHighUp { 0.75f, 1.5f }, kHighDown { 2.0f, 0.875f };

    float decayMultiplier (float f, const DesignParams& p)
    {
        const auto& l = p.lowMult >= 1.0f ? kLowUp : kLowDown;
        const auto& h = p.highMult >= 1.0f ? kHighUp : kHighDown;
        const float wl = 1.0f / (1.0f + std::pow (f / (l.c * p.lowFreq), 2.0f * l.n));
        const float wh = 1.0f / (1.0f + std::pow (h.c * p.highFreq / f, 2.0f * h.n));
        return std::pow (p.lowMult, wl) * std::pow (p.highMult, wh);
    }

    /** Native band RT -> target RT for Decay Time (before the multi-band multipliers): every frequency with the same
        factor but for a small fixed damping of the highs (fixedDamping) and the corrections per band
        (bandCorrection). */
    struct DecayScaling
    {
        DecayScaling (const SourceIR& src, float decay, bool second)
            : ratio (decay / std::max (0.01f, src.nativeRT)), secondBank (second)
        {
            // wall factor k so that the mid bands (as in nativeRT) still give the decay on average
            auto midRT = [&] (float kk) {
                double logSum = 0.0; int count = 0;
                for (size_t b = 0; b < src.bandFreq.size(); ++b)
                    if (src.bandFreq[b] >= 490.0f && src.bandFreq[b] <= 2100.0f)
                    { logSum += std::log (target (src.bandRT[b], src.bandFreq[b], kk)); ++count; }
                return count > 0 ? (float) std::exp (logSum / count) : src.nativeRT / kk;
            };
            float lo = 1e-3f, hi = 1e3f;
            for (int i = 0; i < 50; ++i)
            {
                k = std::sqrt (lo * hi);
                (midRT (k) > decay ? lo : hi) = k;
            }
        }

        float operator() (float rn, float f) const
        {
            return target (rn, f, k) * bandCorrection (f, ratio, secondBank);
        }

    private:
        float target (float rn, float f, float kk) const
        {
            const float a = std::min (fixedDamping (f), 0.9f / rn);
            return 1.0f / ((1.0f / rn - a) * kk + a);
        }

        float ratio, k = 1.0f;
        bool secondBank;
    };

    /** Energy of x in the 500 Hz - 2 kHz band, including the ringing of the filters after its end. */
    double midBandEnergy (const std::vector<float>& x, double sr)
    {
        std::array<Biquad, 4> f;
        f[0].highPass (sr, 500.0, 0.7071); f[1].highPass (sr, 500.0, 0.7071);
        f[2].lowPass (sr, 2000.0, 0.7071); f[3].lowPass (sr, 2000.0, 0.7071);
        double e = 0.0;
        for (float v : x)
        {
            for (auto& b : f) v = b.process (v, 0);
            e += (double) v * v;
        }
        for (int n = 0; n < (int) (0.05 * sr); ++n)
        {
            float v = 0.0f;
            for (auto& b : f) v = b.process (v, 0);
            e += (double) v * v;
        }
        return e;
    }

    std::vector<float> envelopeDb (const std::vector<const std::vector<float>*>& channels, int points, int totalSamples,
                                   double refPower)
    {
        std::vector<float> env ((size_t) points, -120.0f);
        const int seg = std::max (1, totalSamples / points);
        for (int p = 0; p < points; ++p)
        {
            double acc = 0.0;
            const int a = p * seg;
            for (auto* c : channels)
                for (int i = a; i < std::min ((int) c->size(), a + seg); ++i)
                    acc += (double) (*c)[(size_t) i] * (*c)[(size_t) i];
            acc /= seg;
            env[(size_t) p] = (float) (10.0 * std::log10 (std::max (acc / refPower, 1e-12)));
        }
        return env;
    }

    double maxSegmentPower (const std::vector<const std::vector<float>*>& channels, int points, int totalSamples)
    {
        const int seg = std::max (1, totalSamples / points);
        double best = 1e-30;
        for (int p = 0; p < points; ++p)
        {
            double acc = 0.0;
            for (auto* c : channels)
                for (int i = p * seg; i < std::min ((int) c->size(), (p + 1) * seg); ++i)
                    acc += (double) (*c)[(size_t) i] * (*c)[(size_t) i];
            best = std::max (best, acc / seg);
        }
        return best;
    }

    /** Seed of the random phases of STFT frame m (the same for every channel, so their relation stays). Hashed:
        seeds that differ by a multiple of m give phases that advance by the same step from frame to frame (a linear
        congruential generator is linear in its seed), a coherent tone that the overlapping frames add up or cancel,
        not noise. */
    int64 frameSeed (int64 base, int m)
    {
        uint64 z = (uint64) base + 0x9e3779b97f4a7c15ULL * (uint64) (m + 1); // splitmix64
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return (int64) (z ^ (z >> 31));
    }

    /** The late reverb with an independent fine structure: every STFT frame gets new random phases (the same
        for all channels, so their relation stays), then a short-time energy match restores the envelope. */
    std::array<std::vector<float>, 4> makeVariant (const std::array<std::vector<float>, 4>& late,
                                                   const std::vector<int>& chans, double sr,
                                                   int64 seed = kVariantSeed, int stftSize = 0)
    {
        std::array<std::vector<float>, 4> out;
        const int len = (int) late[(size_t) chans.front()].size();
        if (len == 0) return out;

        Stft stft (stftSize > 0 ? stftSize : stftSizeFor (sr));
        const int bins = stft.bins, frames = stft.numFrames (len);
        const float synthGain = std::sqrt ((float) stft.N / (float) stft.hop); // incoherent overlap-add compensation
        std::vector<float> re ((size_t) bins), im ((size_t) bins), norm ((size_t) len);
        for (int c : chans)
        {
            auto& y = out[(size_t) c];
            y.assign ((size_t) len, 0.0f);
            std::fill (norm.begin(), norm.end(), 0.0f);
            for (int m = 0; m < frames; ++m)
            {
                stft.forward (late[(size_t) c].data(), len, m, re.data(), im.data());
                Random rng (frameSeed (seed, m)); // per frame: the same phases for every channel
                for (int k = 0; k < bins; ++k)
                {
                    const float phase = rng.nextFloat() * MathConstants<float>::twoPi;
                    const float g = (k == 0 || k == bins - 1) ? 0.0f : synthGain;
                    const float c0 = std::cos (phase) * g, s0 = std::sin (phase) * g;
                    const float r = re[(size_t) k], i = im[(size_t) k];
                    re[(size_t) k] = r * c0 - i * s0;
                    im[(size_t) k] = r * s0 + i * c0;
                }
                stft.inverseAccumulate (re.data(), im.data(), m, y.data(), norm.data(), len);
            }
            for (int n = 0; n < len; ++n)
                y[(size_t) n] = norm[(size_t) n] > 1e-3f ? y[(size_t) n] / norm[(size_t) n] : 0.0f;
        }

        // energy match in short blocks (all channels together), interpolated between the block centres
        const int block = std::max (16, (int) (kVariantMatchSeconds * sr));
        const int numBlocks = (len + block - 1) / block;
        std::vector<float> gain ((size_t) numBlocks);
        for (int b = 0; b < numBlocks; ++b)
        {
            double eL = 0.0, eV = 0.0;
            for (int c : chans)
                for (int n = b * block; n < std::min (len, (b + 1) * block); ++n)
                {
                    eL += (double) late[(size_t) c][(size_t) n] * late[(size_t) c][(size_t) n];
                    eV += (double) out[(size_t) c][(size_t) n] * out[(size_t) c][(size_t) n];
                }
            gain[(size_t) b] = eV > 1e-30 ? std::min (kVariantMaxGain, (float) std::sqrt (eL / eV)) : 0.0f;
        }
        for (int n = 0; n < len; ++n)
        {
            const float pos = jlimit (0.0f, (float) (numBlocks - 1), ((float) n + 0.5f) / (float) block - 0.5f);
            const int b0 = (int) pos, b1 = std::min (numBlocks - 1, b0 + 1);
            const float g = gain[(size_t) b0] + (pos - (float) b0) * (gain[(size_t) b1] - gain[(size_t) b0]);
            for (int c : chans)
                out[(size_t) c][(size_t) n] *= g;
        }
        return out;
    }

    int shortStftSizeFor (double sr) { return sr <= 50000.0 ? 256 : (sr <= 100000.0 ? 512 : 1024); }

    std::vector<int> channelsOf (const BuiltIR& ir) { return ir.trueStereo ? std::vector<int> { 0, 1, 2, 3 } : std::vector<int> { 0, 3 }; }
} // namespace

float weaveShare (double t)
{
    if (t <= 0.0 || t >= kWeaveEndSeconds) return 0.0f;
    if (t < kWeaveRiseSeconds)
    {
        const double s = std::sin (0.5 * kPi * t / kWeaveRiseSeconds);
        return (float) (kWeaveShare * s * s);
    }
    if (t < kWeaveHoldSeconds) return kWeaveShare;
    return (float) (kWeaveShare * std::exp (-(t - kWeaveHoldSeconds) / kWeaveFallSeconds));
}

static void decorrelateStrands (const BuiltIR& ir, BuiltIR& out, const std::vector<int>& chans, int64 seed)
{
    const int small = shortStftSizeFor (ir.sampleRate);
    std::vector<std::future<void>> jobs;
    for (auto [from, to, salt] : { std::tuple { &ir.chStrands, &out.chStrands, (int64) 0x2f1 },
                                   std::tuple { &ir.lateStrands, &out.lateStrands, (int64) 0x51ed } })
        for (size_t k = 0; k < from->size(); ++k)
            jobs.push_back (std::async (std::launch::async, [=, &ir] {
                (*to)[k] = makeVariant ((*from)[k], chans, ir.sampleRate, seed + salt + 104729 * (int64) (k + 1), small);
            }));
    for (auto& j : jobs) j.get();
}

std::shared_ptr<BuiltIR> decorrelateIR (const BuiltIR& ir, int64 seed)
{
    auto out = std::make_shared<BuiltIR> (ir);
    const auto chans = channelsOf (ir);
    const double sr = ir.sampleRate;
    const int small = shortStftSizeFor (sr);
    if (ir.hasLate())
    {
        out->ch = makeVariant (ir.ch, chans, sr, seed, small);
        out->late = makeVariant (ir.late, chans, sr, seed + 0x51ed, 0);
        if (ir.hasVariant())
            out->variant = makeVariant (ir.variant, chans, sr, seed + 0x2b7d, 0);
        decorrelateStrands (ir, *out, chans, seed);
        return out;
    }
    const int len = (int) ir.ch[(size_t) chans.front()].size();
    if (len == 0) return out;
    const int split = (int) (ir.splitSeconds * sr), fade = std::max (1, (int) (0.01 * sr));
    std::array<std::vector<float>, 4> early, late;
    for (int c : chans)
    {
        early[(size_t) c].assign ((size_t) len, 0.0f);
        late[(size_t) c].assign ((size_t) len, 0.0f);
        for (int n = 0; n < len; ++n)
        {
            const double t = jlimit (0.0, 1.0, (n - (split - fade)) / (2.0 * fade));
            const double a = std::cos (0.5 * kPi * t), b = std::sin (0.5 * kPi * t);
            early[(size_t) c][(size_t) n] = (float) (a * ir.ch[(size_t) c][(size_t) n]);
            late[(size_t) c][(size_t) n] = (float) (b * ir.ch[(size_t) c][(size_t) n]);
        }
    }
    const auto e = makeVariant (early, chans, sr, seed, small);
    const auto l = makeVariant (late, chans, sr, seed + 0x51ed, 0);
    for (int c : chans)
        for (int n = 0; n < len; ++n)
            out->ch[(size_t) c][(size_t) n] = e[(size_t) c][(size_t) n] + l[(size_t) c][(size_t) n];
    decorrelateStrands (ir, *out, chans, seed);
    return out;
}

std::shared_ptr<BuiltIR> monoIR (const BuiltIR& ir)
{
    auto out = std::make_shared<BuiltIR> (ir);
    const auto chans = channelsOf (ir);
    const float g = 0.70710678f;
    std::vector<std::pair<std::array<std::vector<float>, 4>*, const std::array<std::vector<float>, 4>*>> sets {
        { &out->ch, &ir.ch }, { &out->late, &ir.late }, { &out->variant, &ir.variant } };
    for (size_t k = 0; k < ir.chStrands.size(); ++k)
        sets.push_back ({ &out->chStrands[k], &ir.chStrands[k] });
    for (size_t k = 0; k < ir.lateStrands.size(); ++k)
        sets.push_back ({ &out->lateStrands[k], &ir.lateStrands[k] });
    for (auto [set, src] : sets)
    {
        const auto& from = *src;
        if (from[(size_t) chans.front()].empty()) continue;
        size_t len = 0;
        for (int c : chans) len = std::max (len, from[(size_t) c].size());
        std::vector<float> m (len, 0.0f);
        for (int c : chans)
            for (size_t n = 0; n < from[(size_t) c].size(); ++n)
                m[n] += g * from[(size_t) c][n];
        (*set)[0] = m;
        (*set)[1].clear();
        (*set)[2].clear();
        (*set)[3] = std::move (m);
    }
    out->trueStereo = false;
    return out;
}

bool DesignParams::operator== (const DesignParams& o) const
{
    return decay == o.decay && decayReference == o.decayReference && predelayMs == o.predelayMs && offsetMs == o.offsetMs && earlyDb == o.earlyDb && lateDb == o.lateDb
        && vlfDb == o.vlfDb && vlfTimed == o.vlfTimed && vlfCourse == o.vlfCourse && erRolloffHz == o.erRolloffHz && lateRolloffHz == o.lateRolloffHz
        && erRolloffFromHz == o.erRolloffFromHz && lateRolloffFromHz == o.lateRolloffFromHz && secondBank == o.secondBank
        && patternRolloffFromHz == o.patternRolloffFromHz && patternRolloffToHz == o.patternRolloffToHz
        && delayMs == o.delayMs && delayDb == o.delayDb && lowFreq == o.lowFreq && lowMult == o.lowMult
        && highFreq == o.highFreq && highMult == o.highMult && smooth == o.smooth
        && splitLate == o.splitLate && lateVariant == o.lateVariant && strandCount == o.strandCount && takes == o.takes && lateOffsetMs == o.lateOffsetMs
        && nonlinPlateau == o.nonlinPlateau && nonlinTail == o.nonlinTail && nonlinPlateauRef == o.nonlinPlateauRef
        && nonlinTailRef == o.nonlinTailRef && nonlinLevelDb == o.nonlinLevelDb
        && erLiftFromHz == o.erLiftFromHz && erLiftToHz == o.erLiftToHz && lateLiftFromHz == o.lateLiftFromHz
        && lateLiftToHz == o.lateLiftToHz;
}

//==============================================================================
std::vector<float> resample (const std::vector<float>& in, double srcRate, double dstRate)
{
    if (in.empty() || srcRate <= 0.0 || dstRate <= 0.0 || std::abs (srcRate - dstRate) < 1e-6)
        return in;

    const double ratio = dstRate / srcRate;
    const double fc = 0.5 * std::min (1.0, ratio) * (ratio < 1.0 ? 0.92 : 0.95); // cycles per input sample
    const int zeroCrossings = 48;
    const double halfWidth = zeroCrossings / (2.0 * fc);           // in input samples
    const int oversample = 512;
    const int tableSize = (int) std::ceil (halfWidth * oversample) + 2;
    const double beta = 9.0, i0beta = besselI0 (beta);

    std::vector<float> table ((size_t) tableSize);
    for (int i = 0; i < tableSize; ++i)
    {
        const double t = (double) i / oversample;
        const double x = 2.0 * fc * t;
        const double sinc = x == 0.0 ? 1.0 : std::sin (kPi * x) / (kPi * x);
        const double r = t / halfWidth;
        const double w = r >= 1.0 ? 0.0 : besselI0 (beta * std::sqrt (1.0 - r * r)) / i0beta;
        table[(size_t) i] = (float) (2.0 * fc * sinc * w);
    }

    const int n = (int) in.size();
    const int outLen = (int) std::floor (n * ratio);
    std::vector<float> out ((size_t) outLen);

    // a whole-number decimation: every output sample sits on an input sample, so the taps are the same for all
    const double factor = 1.0 / ratio;
    if (ratio < 1.0 && std::abs (factor - std::round (factor)) < 1e-9)
    {
        const int d = (int) std::round (factor);
        const int reach = (int) std::floor (halfWidth);
        std::vector<double> taps ((size_t) (2 * reach + 1), 0.0);
        for (int k = -reach; k <= reach; ++k)
        {
            const int ip = std::abs (k) * oversample;
            if (ip + 1 < tableSize) taps[(size_t) (k + reach)] = table[(size_t) ip];
        }
        for (int j = 0; j < outLen; ++j)
        {
            const int c = j * d;
            double acc = 0.0;
            for (int k = std::max (-reach, -c); k <= std::min (reach, n - 1 - c); ++k)
                acc += in[(size_t) (c + k)] * taps[(size_t) (k + reach)];
            out[(size_t) j] = (float) acc;
        }
        return out;
    }

    for (int j = 0; j < outLen; ++j)
    {
        const double x = j / ratio;
        const int k0 = (int) std::ceil (x - halfWidth), k1 = (int) std::floor (x + halfWidth);
        double acc = 0.0;
        for (int k = std::max (0, k0); k <= std::min (n - 1, k1); ++k)
        {
            const double pos = std::abs (x - k) * oversample;
            const int ip = (int) pos;
            const double frac = pos - ip;
            if (ip + 1 >= tableSize) continue;
            acc += in[(size_t) k] * (table[(size_t) ip] + frac * (table[(size_t) ip + 1] - table[(size_t) ip]));
        }
        out[(size_t) j] = (float) acc;
    }
    return out;
}

//==============================================================================
void analyseSourceIR (SourceIR& src)
{
    const double sr = src.sampleRate;
    // the late reverb: the recording of it alone where there is one (split captures), else the whole response, whose
    // reverb times are fitted from the start of the late reverb on. The onset is the whole response's.
    auto channels = activeChannels (src.hasBlocks() ? src.lateBlock : src.ch, src.trueStereo);
    src.onset = detectOnset (src.ch, sr);

    const auto centres = thirdOctaveCentres (sr);
    std::vector<std::pair<float, float>> bands;
    for (float fc : centres)
        bands.push_back ({ fc * std::pow (2.0f, -1.0f / 6.0f), fc * std::pow (2.0f, 1.0f / 6.0f) });

    auto be = computeBandEnergies (channels, sr, bands);
    const double frameSeconds = be.hop / sr;
    const int m0 = (int) std::lround ((double) src.onset / be.hop);
    // Direct sound and early reflections would dominate the Schroeder curve of weak (high) bands,
    // so reverb times are fitted from the start of the late reverb on.
    const int mLate = (int) std::lround ((src.onset + kLateFitStart * sr) / be.hop);
    const int lastFull = std::max (m0 + 1, (src.length() - stftSizeFor (sr) / 2) / be.hop);

    src.bandFreq = centres;
    src.bandRT.assign (centres.size(), std::numeric_limits<float>::quiet_NaN());
    src.bandValidEnd.assign (centres.size(), 0.0f);
    src.bandIntercept.assign (centres.size(), 0.0f);
    src.bandLevelDb.assign (centres.size(), {});
    std::vector<std::pair<int, int>> fitRange (centres.size(), { 0, 0 });

    auto lineFit = [] (const std::vector<float>& y, int a, int b) {
        // least squares line through y[a..b]: returns (offset at a, slope per frame)
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        const int n = b - a + 1;
        for (int m = a; m <= b; ++m)
        {
            const double x = m - a;
            sx += x; sy += y[(size_t) m]; sxx += x * x; sxy += x * y[(size_t) m];
        }
        const double slope = n > 1 ? (n * sxy - sx * sy) / std::max (1e-12, n * sxx - sx * sx) : 0.0;
        return std::pair<double, double> ((sy - slope * sx) / std::max (1, n), slope);
    };

    for (size_t b = 0; b < centres.size(); ++b)
    {
        const auto& e = be.energy[b];
        const int last = std::min (lastFull, be.frames - 1);

        // smoothed level in dB
        std::vector<float> level ((size_t) be.frames);
        for (int m = 0; m < be.frames; ++m)
        {
            double acc = 0.0; int cnt = 0;
            for (int j = std::max (0, m - 2); j <= std::min (be.frames - 1, m + 2); ++j) { acc += e[(size_t) j]; ++cnt; }
            level[(size_t) m] = (float) (10.0 * std::log10 (acc / cnt + 1e-30));
        }
        int peakFrame = m0;
        for (int m = m0; m <= last; ++m)
            if (level[(size_t) m] > level[(size_t) peakFrame]) peakFrame = m;
        const float peakDb = level[(size_t) peakFrame];
        const int span = last - peakFrame;

        const int mFit = std::min (mLate, std::max (m0, last - 8));
        float rt = fitRT (e, mFit, frameSeconds, last + 1);
        int validEnd = last;
        bool noiseOnly = false;   // never 20 dB above its floor: no decay to measure, the neighbours give it
        for (int iteration = 0; iteration < 2 && span >= 8; ++iteration)
        {
            const double reverbSlope = std::isfinite (rt) ? -60.0 / rt * frameSeconds : -1.0; // dB per frame

            // Recordings either end in a noise floor (flat tail) or are cut / faded while still decaying. The late
            // reverb recorded on its own (split captures) reaches its floor and is faded out after it: then the floor is
            // the flat part before the fade. (Not looked for in the other recordings, whose analysis stays as it was.)
            int w0 = last - std::max (4, span / 5), w1 = last;
            bool hasFloor = false;
            if (src.hasBlocks())
            {
                // the latest level stretch, well below the peak, in the second half of the range: flat compared with the
                // band's own first 20 dB of decay (the reverb time of a band that runs into its floor is still too long
                // here, and a long recording is mostly floor)
                int m20 = peakFrame + 1;
                while (m20 < last && level[(size_t) m20] > peakDb - 20.0f) ++m20;
                noiseOnly = m20 > peakFrame + span / 2; // (or only in the fade at the end)
                const double decayRate = 20.0 / std::max (1, m20 - peakFrame); // dB per frame
                const int win = std::max (4, span / 6);
                for (int b1 = last - std::max (2, span / 20); ! noiseOnly && b1 - win > peakFrame + span / 2 && ! hasFloor; --b1)
                    if (level[(size_t) (b1 - win)] < peakDb - 20.0f
                        && std::abs (lineFit (level, b1 - win, b1).second) < kFloorFlatness * decayRate)
                    {
                        hasFloor = true;
                        w0 = b1 - win;
                        w1 = b1;
                    }
            }
            if (! hasFloor)
                hasFloor = lineFit (level, w0, last).second > 0.3 * reverbSlope;
            double noisePower = 0.0;
            validEnd = last;
            if (hasFloor)
            {
                std::vector<float> t (level.begin() + w0, level.begin() + w1 + 1);
                std::nth_element (t.begin(), t.begin() + (long) t.size() / 2, t.end());
                const float floorDb = t[t.size() / 2];
                noisePower = std::pow (10.0, floorDb / 10.0);
                for (int m = peakFrame + 1; m <= last; ++m)
                    if (level[(size_t) m] < floorDb + 8.0f) { validEnd = std::max (peakFrame, m - 1); break; }
            }
            else
            {
                // trend before the end, then cut where the level falls clearly below it (fade-out)
                const int a = peakFrame + (int) (span * 0.45), bEnd = peakFrame + (int) (span * 0.8);
                const auto trend = lineFit (level, a, bEnd);
                for (int m = bEnd; m <= last; ++m)
                    if (level[(size_t) m] < trend.first + trend.second * (m - a) - 4.0) { validEnd = std::max (peakFrame, m - 1); break; }
            }
            for (int m = peakFrame + 1; m <= validEnd; ++m)
                if (level[(size_t) m] < peakDb - 85.0f) { validEnd = m - 1; break; }

            // noise compensated Schroeder integration with the extrapolated tail beyond validEnd
            std::vector<double> clean ((size_t) validEnd + 1);
            for (int m = 0; m <= validEnd; ++m)
                clean[(size_t) m] = std::max (0.0, e[(size_t) m] - noisePower);
            const double q = std::pow (10.0, reverbSlope / 10.0);
            const double tailEnergy = q < 1.0 ? clean[(size_t) validEnd] * q / (1.0 - q) : 0.0;
            const float refined = fitRT (clean, std::min (mFit, std::max (m0, validEnd - 4)), frameSeconds, validEnd + 1, tailEnergy);
            if (std::isfinite (refined)) rt = refined;
        }
        // The decay the designer modifies is the slope of the band level over the usable late range.
        // A straight line fit of the level gives a slope and an intercept that are consistent with each
        // other (the Schroeder value above is only used to locate the noise floor / end of the data).
        int fitA = std::max (mFit, peakFrame), fitB = validEnd;
        while (fitB > fitA && level[(size_t) fitB] < peakDb - 65.0f) --fitB;
        if (fitB - fitA >= 4)
        {
            const auto line = lineFit (level, fitA, fitB);
            if (line.second < -1e-4)
                rt = (float) (-60.0 / (line.second / frameSeconds));
        }
        fitRange[b] = { fitA, std::max (fitA, validEnd) };
        src.bandRT[b] = noiseOnly ? std::numeric_limits<float>::quiet_NaN() : rt;
        src.bandValidEnd[b] = (float) ((validEnd * be.hop - src.onset) / sr);
        src.bandLevelDb[b] = std::move (level);
    }

    // bands with a decay of their own (the others take their reverb time from the neighbours)
    std::vector<bool> ownRT (centres.size());
    for (size_t b = 0; b < centres.size(); ++b)
        ownRT[b] = std::isfinite (src.bandRT[b]);

    // fill gaps, smooth, clamp
    const float broadband = estimateRT (channels, sr);
    for (size_t b = 0; b < src.bandRT.size(); ++b)
    {
        if (std::isfinite (src.bandRT[b])) continue;
        float lo = NAN, hi = NAN;
        for (size_t j = b; j-- > 0;) if (std::isfinite (src.bandRT[j])) { lo = src.bandRT[j]; break; }
        for (size_t j = b + 1; j < src.bandRT.size(); ++j) if (std::isfinite (src.bandRT[j])) { hi = src.bandRT[j]; break; }
        src.bandRT[b] = std::isfinite (lo) && std::isfinite (hi) ? 0.5f * (lo + hi)
                      : std::isfinite (lo) ? lo : std::isfinite (hi) ? hi
                      : (std::isfinite (broadband) ? broadband : 1.0f);
    }
    auto raw = src.bandRT;
    for (size_t b = 1; b + 1 < raw.size(); ++b)
    {
        float v[3] = { raw[b - 1], raw[b], raw[b + 1] };
        std::sort (v, v + 3);
        src.bandRT[b] = v[1];
    }
    for (auto& rt : src.bandRT)
        rt = jlimit (0.05f, 60.0f, rt);

    double sum = 0.0; int count = 0;
    for (size_t b = 0; b < centres.size(); ++b)
        if (centres[b] >= 350.0f && centres[b] <= 1420.0f) { sum += src.bandRT[b]; ++count; }
    src.nativeRT = count > 0 ? (float) (sum / count) : (std::isfinite (broadband) ? broadband : 1.0f);

    // bands with little energy can produce implausible values: keep them within a sane ratio to the mids
    for (auto& rt : src.bandRT)
        rt = jlimit (0.25f * src.nativeRT, 4.0f * src.nativeRT, rt);

    // intercept of each band's decay line (median: robust against build-up and fluctuations)
    for (size_t b = 0; b < centres.size(); ++b)
    {
        std::vector<float> icept;
        const auto& level = src.bandLevelDb[b];
        for (int m = fitRange[b].first; m <= fitRange[b].second && m < (int) level.size(); ++m)
        {
            const float tau = (float) ((m * be.hop - src.onset) / sr);
            icept.push_back (level[(size_t) m] + 60.0f * tau / src.bandRT[b]);
        }
        if (icept.empty())
            icept.push_back (level.empty() ? 0.0f : *std::max_element (level.begin(), level.end()));
        std::nth_element (icept.begin(), icept.begin() + (long) icept.size() / 2, icept.end());
        src.bandIntercept[b] = icept[icept.size() / 2];
    }

    // The last part of the valid range can already leave the decay line (the start of a fade-out or of the
    // noise floor, a few dB only). A longer decay would keep that dip and the synthesised tail would start on
    // the line again: the level sinks and swells. So the valid range ends where the level still follows the line.
    // In the bass of these recordings that is often much earlier (a slower or faster second slope from about
    // half the range on): the range may end as early as half way, the synthesis follows the line from there.
    const int endWindow = std::max (1, (int) std::lround (kEndWindowSeconds / frameSeconds));
    const int minBackoff = (int) std::lround (kEndBackoffSeconds / frameSeconds);
    for (size_t b = 0; b < centres.size(); ++b)
    {
        const auto& level = src.bandLevelDb[b];
        auto deviation = [&] (int m) {
            double acc = 0.0; int cnt = 0;
            for (int j = std::max (0, m - endWindow); j <= std::min ((int) level.size() - 1, m + endWindow); ++j)
            {
                const float tau = (float) ((j * be.hop - src.onset) / sr);
                acc += level[(size_t) j] - (src.bandIntercept[b] - 60.0f * tau / src.bandRT[b]);
                ++cnt;
            }
            return cnt > 0 ? (float) (acc / cnt) : 0.0f;
        };
        int validEnd = (int) std::lround ((src.onset + src.bandValidEnd[b] * sr) / be.hop);
        const int maxBackoff = std::max (minBackoff, (validEnd - fitRange[b].first) / 2);
        const int limit = std::max (fitRange[b].first + 4, validEnd - maxBackoff);
        while (validEnd > limit && std::abs (deviation (validEnd)) > kEndToleranceDb)
            --validEnd;
        src.bandValidEnd[b] = (float) ((validEnd * be.hop - src.onset) / sr);
    }

    // The shape of every band's decay: the slow deviation of its level from the decay line within the valid range
    // (a faster start, a bend to a second slope). A room with more or less absorption keeps the shape of its decay,
    // stretched in time, so Decay Time stretches it too, instead of keeping it at its absolute time. Only the bend: the
    // deviation without its own straight line (the slope belongs to the reverb times of the bins). Smoothed over a
    // quarter of the reverb time (at least 170 ms), so the fine structure (echoes, beats) stays where it is. What lies
    // within three times the scatter of the smoothed level counts as on the line, and so does a shape below 1 dB: a
    // decay that is a straight line has no shape at all.
    src.bandShapeDb.assign (centres.size(), {});
    for (size_t b = 0; b < centres.size(); ++b)
    {
        const auto& level = src.bandLevelDb[b];
        const int a = fitRange[b].first;
        const int e = std::min ((int) level.size() - 1, (int) std::lround ((src.onset + src.bandValidEnd[b] * sr) / be.hop));
        if (! ownRT[b] || e - a < kMinShapeFrames) continue;

        const int n = e - a + 1;
        std::vector<float> dev ((size_t) n);
        for (int m = a; m <= e; ++m)
        {
            const float tau = (float) ((m * be.hop - src.onset) / sr);
            dev[(size_t) (m - a)] = level[(size_t) m] - (src.bandIntercept[b] - 60.0f * tau / src.bandRT[b]);
        }
        const auto line = lineFit (dev, 0, n - 1);
        for (int j = 0; j < n; ++j)
            dev[(size_t) j] -= (float) (line.first + line.second * j);

        const int w = (int) std::lround (std::max (kShapeSmoothing * src.bandRT[b], kShapeMinSeconds) / frameSeconds);
        // a straight line through the window around every frame (also at the ends of the range, where a mean would
        // flatten a steep start)
        std::vector<float> smooth ((size_t) n), leverage ((size_t) n);
        double scatter = 0.0;
        for (int j = 0; j < n; ++j)
        {
            const int q0 = std::max (0, j - w), q1 = std::min (n - 1, j + w);
            const auto local = lineFit (dev, q0, q1);
            smooth[(size_t) j] = (float) (local.first + local.second * (j - q0));
            scatter += (dev[(size_t) j] - smooth[(size_t) j]) * (dev[(size_t) j] - smooth[(size_t) j]);
            // how much of the level's scatter the line keeps at j: 1 / count in the middle, up to 4 times that at an end
            const double points = q1 - q0 + 1, fromMiddle = j - 0.5 * (q0 + q1);
            leverage[(size_t) j] = (float) (1.0 / points + fromMiddle * fromMiddle * 12.0 / (points * (points * points - 1.0)));
        }
        // the scatter of the smoothed level: that of the level around it, with the leverage of the line, where every
        // sixth frame is independent (the level is smoothed over 5 frames of 75 % overlap already)
        const double levelScatter = std::sqrt (scatter / n);
        auto thresholdAt = [&] (int j) {
            return std::max (kEndToleranceDb, kShapeNoiseSigmas * (float) (levelScatter * std::sqrt (std::min (1.0, 6.0 * leverage[(size_t) j]))));
        };

        auto& shape = src.bandShapeDb[b];
        shape.assign (level.size(), 0.0f);
        const int fadeLen = std::min (n, 2 * w);
        float largest = 0.0f;
        for (int j = 0; j < n; ++j)
        {
            // within the threshold 0, above it continuous and soon close to the value (non-negative garrote)
            const float v = smooth[(size_t) j], threshold = thresholdAt (j);
            float d = std::abs (v) > threshold ? v - threshold * threshold / v : 0.0f;
            d = jlimit (-kMaxShapeDb, kMaxShapeDb, d);
            // towards the end of the range, where the synthesis carries on on the line, back to the line
            if (j > n - 1 - fadeLen)
                d *= (float) (0.5 - 0.5 * std::cos (kPi * (n - 1 - j) / fadeLen));
            shape[(size_t) (a + j)] = d;
            largest = std::max (largest, std::abs (d));
        }
        for (int m = 0; m < a; ++m)
            shape[(size_t) m] = shape[(size_t) a];
        // a shape this small is the noise of the level, not a bend of the decay
        if (largest < kMinShapeDb)
            shape.clear();
    }

    // colouration of the late reverb (for Smooth): mean level of every STFT bin over its valid late range with
    // the native decay removed, so long ringing counts as much as loud, relative to its third-octave neighbourhood
    Stft stft (stftSizeFor (sr));
    const int len = src.length(), bins = stft.bins;
    const int lastFullFrame = std::max (1, (len - stft.N / 2) / stft.hop);
    std::vector<float> rn ((size_t) bins);
    std::vector<int> validFrame ((size_t) bins);
    int lastFrame = 0;
    for (int k = 0; k < bins; ++k)
    {
        const float f = std::max (1.0f, (float) (k * sr / stft.N));
        rn[(size_t) k] = interpLogFreq (src.bandFreq, src.bandRT, f);
        const float tv = interpLogFreq (src.bandFreq, src.bandValidEnd, f);
        validFrame[(size_t) k] = jlimit (1, lastFullFrame, (int) std::floor ((src.onset + tv * sr) / stft.hop));
        lastFrame = std::max (lastFrame, validFrame[(size_t) k]);
    }

    // the bins' own decay is fitted from where the early part has surely faded out (or from the start of the
    // late reverb on, where that leaves too few frames)
    const int mBin = std::max (mLate, (int) std::lround ((src.onset + kBinFitStart * sr) / stft.hop));
    std::vector<int> binStart ((size_t) bins);
    for (int k = 0; k < bins; ++k)
        binStart[(size_t) k] = std::min (validFrame[(size_t) k] - mBin >= kMinBinFrames ? mBin : std::max (0, mLate),
                                         std::max (0, validFrame[(size_t) k] - kMinBinFrames));

    std::vector<double> levelSum ((size_t) bins, 0.0);
    std::vector<int> levelCount ((size_t) bins, 0);
    std::vector<std::array<double, 5>> fitSums ((size_t) bins, { 0.0, 0.0, 0.0, 0.0, 0.0 }); // n, t, y, tt, ty
    std::vector<float> re ((size_t) bins), im ((size_t) bins), power ((size_t) bins);
    for (int m = std::max (0, mLate); m <= lastFrame; ++m)
    {
        std::fill (power.begin(), power.end(), 0.0f);
        for (auto* c : channels)
        {
            if (c->empty()) continue;
            stft.forward (c->data(), len, m, re.data(), im.data());
            for (int k = 0; k < bins; ++k)
                power[(size_t) k] += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
        }
        const double tau = (m * stft.hop - src.onset) / sr;
        for (int k = 0; k < bins; ++k)
            if (m <= validFrame[(size_t) k])
            {
                const double y = 10.0 * std::log10 ((double) power[(size_t) k] + 1e-30);
                levelSum[(size_t) k] += y + 60.0 * tau / rn[(size_t) k];
                ++levelCount[(size_t) k];
                if (m >= binStart[(size_t) k])
                {
                    auto& s = fitSums[(size_t) k];
                    s[0] += 1.0; s[1] += tau; s[2] += y; s[3] += tau * tau; s[4] += tau * y;
                }
            }
    }

    // reverb time of every bin: the slope of its level, the decay rates averaged over 1/16 octave. The band
    // values keep it within reason (bins with little energy, the ends of the spectrum).
    {
        std::vector<double> rate ((size_t) bins, 0.0);
        std::vector<bool> fitted ((size_t) bins, false);
        for (int k = 1; k < bins - 1; ++k)
        {
            const auto& s = fitSums[(size_t) k];
            const double det = s[0] * s[3] - s[1] * s[1];
            if (s[0] < kMinBinFrames || det <= 1e-12) continue;
            const double slope = (s[0] * s[4] - s[1] * s[2]) / det; // dB per second
            if (slope >= -1e-3) continue;
            rate[(size_t) k] = -slope / 60.0;
            fitted[(size_t) k] = true;
        }
        src.binRT.assign ((size_t) bins, 0.0f);
        for (int k = 0; k < bins; ++k)
        {
            const int w = std::max (1, (int) (k * 0.0217)); // 2^(1/32) - 1
            double acc = 0.0; int cnt = 0;
            for (int j = std::max (0, k - w); j <= std::min (bins - 1, k + w); ++j)
                if (fitted[(size_t) j]) { acc += rate[(size_t) j]; ++cnt; }
            const float band = rn[(size_t) k];
            src.binRT[(size_t) k] = cnt > 0 ? jlimit (band / kBinRTRange, band * kBinRTRange, (float) (cnt / acc)) : band;
        }
    }

    // power of every channel on its bin's decay line at the onset, and the channels' cross spectra: each frame
    // with the bin's decay removed, so the late frames count as much as the early ones
    {
        const int nch = (int) channels.size();
        std::vector<std::array<std::complex<double>, 10>> cross ((size_t) bins);
        for (auto& sums : cross) sums.fill ({ 0.0, 0.0 });
        std::vector<int> frames ((size_t) bins, 0);
        std::array<std::vector<float>, 4> xr, xi;
        for (int i = 0; i < nch; ++i) { xr[(size_t) i].resize ((size_t) bins); xi[(size_t) i].resize ((size_t) bins); }
        const int first = *std::min_element (binStart.begin(), binStart.end());
        for (int m = first; m <= lastFrame; ++m)
        {
            for (int i = 0; i < nch; ++i)
                stft.forward (channels[(size_t) i]->data(), len, m, xr[(size_t) i].data(), xi[(size_t) i].data());
            const double tau = (m * stft.hop - src.onset) / sr;
            for (int k = 0; k < bins; ++k)
            {
                if (m < binStart[(size_t) k] || m > validFrame[(size_t) k]) continue;
                const double w = std::pow (10.0, std::min (250.0, 6.0 * tau / src.binRT[(size_t) k]));
                auto& cr = cross[(size_t) k];
                for (int i = 0; i < nch; ++i)
                {
                    const std::complex<double> a (xr[(size_t) i][(size_t) k], xi[(size_t) i][(size_t) k]);
                    for (int j = 0; j <= i; ++j)
                        cr[(size_t) (i * (i + 1) / 2 + j)] += w * a * std::conj (std::complex<double> (xr[(size_t) j][(size_t) k], xi[(size_t) j][(size_t) k]));
                }
                ++frames[(size_t) k];
            }
        }

        for (auto& p : src.binPower) p.clear();
        src.binMix.assign ((size_t) bins * 10, { 0.0f, 0.0f });
        for (int i = 0; i < nch; ++i)
        {
            const int c = src.trueStereo ? i : (i == 0 ? 0 : 3);
            src.binPower[(size_t) c].assign ((size_t) bins, 0.0f);
            for (int k = 0; k < bins; ++k)
                if (frames[(size_t) k] > 0)
                    src.binPower[(size_t) c][(size_t) k] = (float) (cross[(size_t) k][(size_t) (i * (i + 3) / 2)].real() / frames[(size_t) k]);
        }

        // coherence, averaged over 1/16 octave (a few frames alone would overstate it), then its Cholesky factor.
        // A little added to the diagonal keeps it positive definite.
        for (int k = 0; k < bins; ++k)
        {
            const int w = std::max (1, (int) (k * 0.0217));
            std::array<std::complex<double>, 10> s;
            s.fill ({ 0.0, 0.0 });
            for (int j = std::max (0, k - w); j <= std::min (bins - 1, k + w); ++j)
                for (size_t q = 0; q < s.size(); ++q) s[q] += cross[(size_t) j][q];

            std::array<std::complex<double>, 10> g;
            bool ok = true;
            for (int i = 0; i < nch && ok; ++i)
                ok = s[(size_t) (i * (i + 3) / 2)].real() > 1e-30;
            for (int i = 0; i < nch && ok; ++i)
                for (int j = 0; j <= i; ++j)
                {
                    const double norm = std::sqrt (s[(size_t) (i * (i + 3) / 2)].real() * s[(size_t) (j * (j + 3) / 2)].real());
                    g[(size_t) (i * (i + 1) / 2 + j)] = i == j ? std::complex<double> (1.0 + kCoherenceRidge, 0.0)
                                                               : s[(size_t) (i * (i + 1) / 2 + j)] / norm;
                }

            std::array<std::complex<double>, 10> L;
            L.fill ({ 0.0, 0.0 });
            for (int i = 0; i < nch && ok; ++i)
                for (int j = 0; j <= i && ok; ++j)
                {
                    std::complex<double> acc = g[(size_t) (i * (i + 1) / 2 + j)];
                    for (int q = 0; q < j; ++q)
                        acc -= L[(size_t) (i * (i + 1) / 2 + q)] * std::conj (L[(size_t) (j * (j + 1) / 2 + q)]);
                    if (i == j)
                    {
                        ok = acc.real() > 1e-9;
                        if (ok) L[(size_t) (i * (i + 3) / 2)] = std::sqrt (acc.real());
                    }
                    else
                        L[(size_t) (i * (i + 1) / 2 + j)] = acc / L[(size_t) (j * (j + 3) / 2)].real();
                }

            // rows of unit power (the ridge made them a little larger), or independent channels
            const double unit = 1.0 / std::sqrt (1.0 + kCoherenceRidge);
            for (int i = 0; i < nch; ++i)
                for (int j = 0; j <= i; ++j)
                    src.binMix[(size_t) k * 10 + (size_t) (i * (i + 1) / 2 + j)]
                        = ok ? std::complex<float> (L[(size_t) (i * (i + 1) / 2 + j)] * unit)
                             : std::complex<float> (i == j ? 1.0f : 0.0f, 0.0f);
        }
    }

    const int kLo = (int) std::ceil (kSmoothLowHz * stft.N / sr);
    const int kHi = std::min (bins - 2, (int) std::floor (std::min (kSmoothHighHz, (float) (0.45 * sr)) * stft.N / sr));
    std::vector<double> prefix ((size_t) bins + 1, 0.0);
    std::vector<int> prefixCount ((size_t) bins + 1, 0);
    for (int k = 0; k < bins; ++k)
    {
        const bool use = k >= kLo && k <= kHi && levelCount[(size_t) k] >= 4;
        prefix[(size_t) k + 1] = prefix[(size_t) k] + (use ? levelSum[(size_t) k] / levelCount[(size_t) k] : 0.0);
        prefixCount[(size_t) k + 1] = prefixCount[(size_t) k] + (use ? 1 : 0);
    }
    src.binColourDb.assign ((size_t) bins, 0.0f);
    for (int k = kLo; k <= kHi; ++k)
    {
        if (levelCount[(size_t) k] < 4) continue;
        const int w = std::max (2, (int) (k * 0.1225)); // 2^(1/6) - 1
        const int a = std::max (kLo, k - w), b = std::min (kHi, k + w);
        const int n = prefixCount[(size_t) b + 1] - prefixCount[(size_t) a];
        if (n < 3) continue;
        const double mean = (prefix[(size_t) b + 1] - prefix[(size_t) a]) / n;
        src.binColourDb[(size_t) k] = (float) (levelSum[(size_t) k] / levelCount[(size_t) k] - mean);
    }
}

float estimateRT (const std::vector<const std::vector<float>*>& channels, double sr, float lowHz, float highHz)
{
    if (channels.empty() || channels.front()->empty()) return NAN;
    if (highHz <= 0.0f) highHz = (float) (0.48 * sr);
    if (lowHz <= 0.0f) lowHz = 20.0f;

    std::array<std::vector<float>, 4> tmp;
    for (size_t i = 0; i < channels.size() && i < 4; ++i)
        tmp[i] = *channels[i];
    const int onset = detectOnset (tmp, sr);

    auto be = computeBandEnergies (channels, sr, { { lowHz, highHz } });
    return fitRT (be.energy[0], (int) std::lround ((double) onset / be.hop), be.hop / sr);
}

//==============================================================================
namespace
{
/** makeSourceIR of one response (parts[0]) or of its blocks (parts: early, late and, if any, another take of the
    late reverb). All parts are trimmed and resampled alike and get the same gain, the whole response's. */
std::shared_ptr<SourceIR> makeSource (std::vector<std::array<std::vector<float>, 4>> parts, bool trueStereo,
                                      double sourceRate, double hostRate, const String& name, float gainDb,
                                      float directScale, bool normalise = true)
{
    auto src = std::make_shared<SourceIR>();
    src->name = name;
    src->fileRate = roundToInt (sourceRate);
    src->sampleRate = hostRate;
    src->trueStereo = trueStereo;

    for (auto& channels : parts)
        if (! trueStereo)
        {
            channels[1].clear();
            channels[2].clear();
            if (channels[3].empty()) channels[3] = channels[0];
        }

    size_t maxLen = 0;
    for (auto& channels : parts)
        for (auto& c : channels)
            maxLen = std::max (maxLen, c.size());

    // trim trailing silence (-120 dB re. peak) to save convolution time
    float peak = 0.0f;
    for (auto& channels : parts)
        for (auto& c : channels) for (float v : c) peak = std::max (peak, std::abs (v));
    size_t used = 0;
    for (auto& channels : parts)
        for (auto& c : channels)
            for (size_t i = c.size(); i-- > 0;)
                if (std::abs (c[i]) > peak * 1e-6f) { used = std::max (used, i + 1); break; }
    maxLen = std::min (maxLen, std::max<size_t> (used, 64));
    src->blockFileRate = sourceRate;
    src->blockFileLength = maxLen;

    const int numUsed = trueStereo ? 4 : 2;
    const int idx[4] = { 0, 3, 1, 2 };
    {
        std::vector<std::vector<float>*> todo;
        for (auto& channels : parts)
            for (int i = 0; i < numUsed; ++i)
                todo.push_back (&channels[(size_t) idx[i]]);
        std::atomic<size_t> next { 0 };
        auto work = [&] {
            for (size_t i; (i = next++) < todo.size();)
            {
                todo[i]->resize (maxLen, 0.0f);
                *todo[i] = resample (*todo[i], sourceRate, hostRate);
            }
        };
        const size_t workers = std::abs (sourceRate - hostRate) < 1e-6 ? 1
                             : std::min<size_t> (todo.size(), std::max (1u, std::thread::hardware_concurrency() / 2));
        std::vector<std::future<void>> pool;
        for (size_t w = 1; w < workers; ++w) pool.push_back (std::async (std::launch::async, work));
        work();
        for (auto& f : pool) f.get();
    }

    const bool blocks = parts.size() >= 2;
    if (blocks)
        for (int i = 0; i < numUsed; ++i)
        {
            const auto c = (size_t) idx[i];
            src->ch[c].resize (parts[0][c].size());
            for (size_t n = 0; n < src->ch[c].size(); ++n)
                src->ch[c][n] = parts[0][c][n] + parts[1][c][n];
        }
    else
        src->ch = parts[0];

    // equal loudness for all presets: average output power of the reverb for white noise input. The direct sound
    // is left out: in a room measured with a loudspeaker it can hold most of the energy and would make the reverb
    // quieter the closer the microphones were. The sum of squares of the same response grows with the rate it is
    // sampled at; scaled to kNormRate the level is the same at every rate.
    const auto reverbStart = (size_t) (detectOnset (src->ch, hostRate) + (int) std::lround (kDirectSeconds * directScale * hostRate));
    double whole = 0.0, reverb = 0.0;
    for (auto* c : activeChannels (src->ch, trueStereo))
        for (size_t n = 0; n < c->size(); ++n)
        {
            const double e = (double) (*c)[n] * (*c)[n];
            whole += e;
            if (n >= reverbStart) reverb += e;
        }
    double power = std::max (reverb, kMinReverbShare * whole) * 0.5 * hostRate / kNormRate;
    if (power > 1e-20 || ! normalise)
    {
        // without normalise the response keeps the level of its file (gainDb on top), at every rate: the samples
        // scale with sourceRate / hostRate like the normalised gain does
        const float g = normalise ? (float) std::sqrt (kNormTargetPower / power * std::pow (10.0, gainDb / 10.0))
                                  : (float) (std::pow (10.0, gainDb / 20.0) * sourceRate / hostRate);
        src->blockGain = g;
        if (blocks)
        {
            // the blocks are scaled, their sum is formed again: early + late gives ch exactly
            for (auto& channels : parts)
                for (auto& c : channels) for (auto& v : c) v *= g;
            for (int i = 0; i < numUsed; ++i)
            {
                const auto c = (size_t) idx[i];
                for (size_t n = 0; n < src->ch[c].size(); ++n)
                    src->ch[c][n] = parts[0][c][n] + parts[1][c][n];
            }
        }
        else
            for (auto& c : src->ch) for (auto& v : c) v *= g;
    }
    if (blocks)
    {
        src->earlyBlock = std::move (parts[0]);
        src->lateBlock = std::move (parts[1]);
        if (parts.size() >= 3)
            src->lateTake = std::move (parts[2]);
    }

    analyseSourceIR (*src);
    return src;
}
} // namespace

std::shared_ptr<SourceIR> makeSourceIR (std::array<std::vector<float>, 4> early, std::array<std::vector<float>, 4> late,
                                        std::array<std::vector<float>, 4> lateTake, bool trueStereo, double sourceRate,
                                        double hostRate, const String& name, float gainDb, float directScale,
                                        bool normalise)
{
    std::vector<std::array<std::vector<float>, 4>> parts;
    parts.push_back (std::move (early));
    parts.push_back (std::move (late));
    if (! lateTake[0].empty())
        parts.push_back (std::move (lateTake));
    return makeSource (std::move (parts), trueStereo, sourceRate, hostRate, name, gainDb, directScale, normalise);
}

namespace
{
/** Correlation of two responses over all their channels (1 when one is silent). */
double takeCorrelation (const std::array<std::vector<float>, 4>& a, const std::array<std::vector<float>, 4>& b)
{
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (size_t c = 0; c < 4; ++c)
    {
        const size_t n = std::min (a[c].size(), b[c].size());
        for (size_t i = 0; i < n; ++i)
        {
            ab += (double) a[c][i] * b[c][i];
            aa += (double) a[c][i] * a[c][i];
            bb += (double) b[c][i] * b[c][i];
        }
    }
    return aa > 0.0 && bb > 0.0 ? ab / std::sqrt (aa * bb) : 1.0;
}

/** A take at the rate of dst's files made like dst's blocks: trimmed, resampled and scaled alike, their length. */
bool prepareTake (std::array<std::vector<float>, 4>& take, const SourceIR& dst, const std::function<bool()>& stop = {})
{
    for (auto& c : take)
    {
        if (stop && stop()) return false;
        if (c.empty()) continue;
        c.resize (dst.blockFileLength, 0.0f);
        c = resample (c, dst.blockFileRate, dst.sampleRate);
        for (auto& v : c) v *= dst.blockGain;
        c.resize ((size_t) dst.length(), 0.0f);
    }
    return true;
}
} // namespace

bool prepareSourceTake (std::array<std::vector<float>, 4>& take, const SourceIR& src, const std::function<bool()>& stop)
{
    return prepareTake (take, src, stop);
}

//==============================================================================
namespace
{
/** designIR on src, in named steps: the decay model of every STFT bin, the early part, the late reverb (the measured
    part modified, the continuation synthesised), the assembly, then the data for the display and the parts for the
    modulation. */
class ResponseBuilder
{
public:
    ResponseBuilder (const SourceIR& source, const SourceIR* patternSource, const DesignParams& params, BuiltIR& result,
                     const std::function<bool()>& stopCheck)
        : src (source), pattern (patternSource), p (params), out (result), stop (stopCheck)
    {
    }

    struct Stopped {};

    void build()
    {
        out.splitSeconds = splitSec;
        planDecay();
        proceed();
        buildEarly();
        proceed();
        buildLate();
        proceed();
        shapeNonlin();
        planAssembly();
        for (int c : chans)
            assemble (out.ch[(size_t) c], early[(size_t) c], gE, late[(size_t) c], gL);
        proceed();
        measureMidEnergy();
        proceed();
        fillDisplay();
        proceed();
        if (p.splitLate)
            splitForModulation();
        else if (captureWeave)
            assembleTakes();
        proceed();
        if (captureWeave)
            weaveCaptures();
        else if (p.strandCount > 0)
            weaveStrands();
    }

private:
    const SourceIR& src;
    const SourceIR* pattern;
    const DesignParams& p;
    BuiltIR& out;
    const std::function<bool()>& stop;

    bool stopped() const { return stop && stop(); }
    void proceed() const { if (stopped()) throw Stopped(); }

    const double sr = src.sampleRate;
    const int len = src.length();
    const int shift = (int) std::lround (p.offsetMs * 0.001 * src.sampleRate);

    const std::vector<int> chans = src.trueStereo ? std::vector<int> { 0, 1, 2, 3 } : std::vector<int> { 0, 3 };
    const bool blocks = src.hasBlocks();
    // the other takes, as responses of their own (the reflections only where they are the preset's own)
    // Weave on split captures with takes: the strands are the takes themselves
    const bool captureWeave = p.strandCount > 0 && blocks && ! src.lateTakes.empty();
    const bool earlyTakes = blocks && pattern == nullptr && ! src.earlyTakes.empty()
                         && ((p.splitLate && p.takes == TakeMode::EarlyAndLate) || captureWeave);
    const bool lateTakes = blocks && ! src.lateTakes.empty() && ((p.splitLate && p.takes != TakeMode::Off) || captureWeave);

    // ---- early / late crossover
    const float splitSec = jlimit (0.015f, kSplitMaxSeconds, 0.25f * src.nativeRT);
    const int fade = std::max (8, (int) (kSplitFadeSeconds * sr));
    const int splitA = src.onset + (int) (splitSec * sr) - fade / 2;
    const int splitB = splitA + fade;

    float earlyWeight (int n) const
    {
        if (n < splitA) return 1.0f;
        if (n >= splitB) return 0.0f;
        return (float) (0.5 + 0.5 * std::cos (kPi * (n - splitA) / (double) fade));
    }

    // ---- decay model of every STFT bin
    // Each bin keeps its own reverb time (a ringing frequency stays relatively longer); Decay Time scales it.
    const float scale = p.decay / std::max (0.01f, src.nativeRT);
    const DecayScaling decayScaling { src, p.decay, p.secondBank };

    // The late reverb runs until its slowest bin has decayed by kTailDb (the fade-out over its last 10 % starts below
    // -80 dB), after the pre-delay, DELAY's voices and the offset's leading silence. Where that would not fit into
    // kMaxBuiltIRSeconds, the slowest bins decay faster: a cut tail would end audibly.
    const int pd = (int) std::lround (p.predelayMs * 0.001 * sr);
    const bool delayOn = p.delayDb > kDelayOffDb + 0.01f;
    const int dd = (int) std::lround (p.delayMs * 0.001 * sr);
    const int voices = delayOn ? 3 : 0;
    const int lateOffset = blocks ? std::max (0, (int) std::lround (p.lateOffsetMs * 0.001 * sr)) : 0;
    const int tailBudget = (int) (kMaxBuiltIRSeconds * sr) - std::max (0, shift) - std::max (0, pd) - lateOffset
                         - voices * std::max (0, dd) - src.onset - stftSizeFor (sr);
    const float maxRT = std::max (0.05f, (float) (tailBudget / sr) * 60.0f / kTailDb);

    // target reverb time of a band
    float bandTarget (size_t b) const
    {
        const float f = src.bandFreq[b];
        return jlimit (0.05f, maxRT, decayScaling (src.bandRT[b], f) * decayMultiplier (f, p));
    }

    const bool neutralLate = std::abs (scale - 1.0f) < 0.005f && std::abs (p.lowMult - 1.0f) < 0.005f
                          && std::abs (p.highMult - 1.0f) < 0.005f
                          && p.lateRolloffHz >= kRolloffBypassHz && p.smooth < 0.005f
                          && p.lateLiftFromHz <= 0.0f;

    Stft stft { stftSizeFor (sr) };
    const int N = stft.N, hop = stft.hop, bins = stft.bins;
    float frameTime (int m) const { return (float) ((m * hop - src.onset) / sr); }
    // working memory of the STFT frames (the early part and the resynthesis)
    std::vector<float> re = std::vector<float> ((size_t) bins), im = std::vector<float> ((size_t) bins);
    // native and target reverb time of every bin and the gain slope between them (zero where the late part stays)
    std::vector<float> rtNat = std::vector<float> ((size_t) bins), rtTgt = std::vector<float> ((size_t) bins),
                       slopeDb = std::vector<float> ((size_t) bins);
    const bool perBin = (int) src.binRT.size() == bins;
    bool shorter = false;

    // Decay Time and level: the early reflections keep their level, the late reverb starts at the level of lateStartDb at
    // this decay against the capture's, over the decay settings. Inside the early part (a response that is not split)
    // the change fades in from the first reflection to the crossover.
    const float factoryReference = p.decayReference > 0.0f ? p.decayReference : src.nativeRT;
    const float lateLevelDb = neutralLate ? 0.0f
                            : lateStartDb (factoryReference * scale, p.secondBank) - lateStartDb (factoryReference, p.secondBank);
    const int rampLength = std::max (1, splitA - src.onset);

    void planDecay()
    {
        for (int k = 0; k < bins && ! neutralLate; ++k)
        {
            const float f = std::max (1.0f, (float) (k * sr / N));
            const float rn = perBin ? src.binRT[(size_t) k] : interpLogFreq (src.bandFreq, src.bandRT, f);
            const float rt = jlimit (0.05f, maxRT, decayScaling (rn, f) * decayMultiplier (f, p));
            rtNat[(size_t) k] = rn;
            rtTgt[(size_t) k] = rt;
            slopeDb[(size_t) k] = 60.0f * (1.0f / rn - 1.0f / rt);
            shorter = shorter || (k > 0 && slopeDb[(size_t) k] < -0.01f);
        }
    }

    // ---- early part (own or from the selected pattern). Recorded on its own (split captures) it is that block as it
    // is, the late reverb is the other block; otherwise it is cut out of the response at the crossover.
    std::array<std::vector<float>, 4> early;
    std::vector<std::array<std::vector<float>, 4>> earlyOfTake;

    /** A shorter decay: the reflection block of a split capture rings on in the low bass
        (about 0.7 s in every program, the reverb hides it at the factory decay), so it is shortened with the reverb:
        from blockTailStart after the first sound every bin decays at its own rate or the late reverb's target
        there, whichever is faster. */
    static constexpr float blockTailStart = 0.12f;

    void limitBlockTail (std::vector<float>& e)
    {
        if (! (blocks && shorter) || e.empty())
            return;
        const int el = (int) e.size();
        const int frames = stft.numFrames (el);
        // the block's own decay rate per bin (dB/s), from its level after blockTailStart down to 50 dB below
        std::vector<float> ownRate ((size_t) bins, 1e6f);
        {
            std::vector<std::vector<float>> lev ((size_t) frames, std::vector<float> ((size_t) bins));
            for (int m = 0; m < frames; ++m)
            {
                stft.forward (e.data(), el, m, re.data(), im.data());
                for (int k = 0; k < bins; ++k)
                {
                    double pw = 0.0;
                    for (int j = std::max (0, k - 1); j <= std::min (bins - 1, k + 1); ++j)
                        pw += (double) re[(size_t) j] * re[(size_t) j] + (double) im[(size_t) j] * im[(size_t) j];
                    lev[(size_t) m][(size_t) k] = (float) (10.0 * std::log10 (pw + 1e-30));
                }
            }
            for (int k = 0; k < bins; ++k)
            {
                int m0 = 0;
                while (m0 < frames && frameTime (m0) < blockTailStart) ++m0;
                float top = -400.0f;
                for (int m = m0; m < frames; ++m) top = std::max (top, lev[(size_t) m][(size_t) k]);
                double st = 0, sl = 0, stt = 0, stl = 0; int cnt = 0;
                for (int m = m0; m < frames && lev[(size_t) m][(size_t) k] > top - 50.0f; ++m)
                {
                    const double t = frameTime (m), l = lev[(size_t) m][(size_t) k];
                    st += t; sl += l; stt += t * t; stl += t * l; ++cnt;
                }
                if (cnt >= 4)
                {
                    const double slope = (cnt * stl - st * sl) / std::max (1e-12, cnt * stt - st * st);
                    ownRate[(size_t) k] = (float) std::max (0.0, -slope);
                }
            }
        }
        std::vector<float> y ((size_t) el, 0.0f), norm ((size_t) el, 0.0f);
        for (int m = 0; m < frames; ++m)
        {
            stft.forward (e.data(), el, m, re.data(), im.data());
            const float t = std::max (0.0f, frameTime (m) - blockTailStart);
            for (int k = 0; k < bins; ++k)
            {
                const float extra = std::max (0.0f, 60.0f / rtTgt[(size_t) k] - ownRate[(size_t) k]);
                const float g = Decibels::decibelsToGain (-extra * t, -400.0f);
                re[(size_t) k] *= g;
                im[(size_t) k] *= g;
            }
            stft.inverseAccumulate (re.data(), im.data(), m, y.data(), norm.data(), el);
        }
        for (int n = 0; n < el; ++n)
            e[(size_t) n] = norm[(size_t) n] > 1e-3f ? y[(size_t) n] / norm[(size_t) n] : 0.0f;
    }

    /** The early roll-off opened above the factory value: a static lift (the reflections are far above the
        capture's noise). */
    void liftEarly (std::vector<float>& e)
    {
        if (p.erLiftFromHz <= 0.0f || e.empty()) return;
        std::vector<float> g ((size_t) bins);
        bool any = false;
        for (int k = 0; k < bins; ++k)
        {
            const float db = rolloffLiftDb (kEarlyRolloff, std::max (1.0f, (float) (k * sr / N)), p.erLiftFromHz, p.erLiftToHz);
            g[(size_t) k] = Decibels::decibelsToGain (db);
            any = any || db > 0.01f;
        }
        if (! any) return;
        const int el = (int) e.size();
        std::vector<float> y ((size_t) el, 0.0f), norm ((size_t) el, 0.0f);
        for (int m = 0; m < stft.numFrames (el); ++m)
        {
            stft.forward (e.data(), el, m, re.data(), im.data());
            for (int k = 0; k < bins; ++k) { re[(size_t) k] *= g[(size_t) k]; im[(size_t) k] *= g[(size_t) k]; }
            stft.inverseAccumulate (re.data(), im.data(), m, y.data(), norm.data(), el);
        }
        for (int n = 0; n < el; ++n)
            e[(size_t) n] = norm[(size_t) n] > 1e-3f ? y[(size_t) n] / norm[(size_t) n] : 0.0f;
    }

    void buildEarly()
    {
        const SourceIR& es = pattern != nullptr ? *pattern : src;
        const bool earlyBlock = blocks && es.hasBlocks();
        int earlyLen = std::max (0, splitB);
        if (earlyBlock)
        {
            // up to the end of the reflections (the block is padded to the length of the response)
            earlyLen = 1;
            for (int c : chans)
            {
                const int esChan = ! es.trueStereo && (c == 1 || c == 2) ? -1 : c;
                if (esChan < 0) continue;
                std::vector<const std::array<std::vector<float>, 4>*> scanned { &es.earlyBlock };
                if (earlyTakes)
                    for (const auto& take : src.earlyTakes) scanned.push_back (&take);
                for (const auto* block : scanned)
                {
                    const auto& x = (*block)[(size_t) esChan];
                    for (int n = (int) x.size(); n-- > earlyLen;)
                        if (x[(size_t) n] != 0.0f) { earlyLen = n + 1; break; }
                }
            }
            earlyLen = std::max (1, earlyLen - (pattern != nullptr ? pattern->onset - src.onset : 0));
        }
        for (int c : chans)
        {
            auto& e = early[(size_t) c];
            e.assign ((size_t) earlyLen, 0.0f);
            const int patternShift = pattern != nullptr ? pattern->onset - src.onset : 0;
            int esChan = c;
            if (! es.trueStereo && (c == 1 || c == 2)) esChan = -1;
            if (esChan >= 0)
            {
                const auto& x = earlyBlock ? es.earlyBlock[(size_t) esChan] : es.ch[(size_t) esChan];
                for (int n = 0; n < (int) e.size(); ++n)
                {
                    const int idx = n + patternShift;
                    if (idx >= 0 && idx < (int) x.size())
                        e[(size_t) n] = earlyBlock ? x[(size_t) idx] : x[(size_t) idx] * earlyWeight (n);
                }
            }

            // A shorter decay is a room that absorbs more: its early reflections fade with the same decay as the
            // late reverb, from the onset on (otherwise they keep their level and the response drops at the
            // crossover). A longer decay leaves them as they are. Reflections recorded on their own are a block of their
            // own: the reverb time does not change them.
            if (shorter && ! blocks && ! e.empty())
            {
                const int el = (int) e.size();
                std::vector<float> y ((size_t) el, 0.0f), norm ((size_t) el, 0.0f);
                for (int m = 0; m < stft.numFrames (el); ++m)
                {
                    stft.forward (e.data(), el, m, re.data(), im.data());
                    const float t = std::max (0.0f, frameTime (m));
                    for (int k = 0; k < bins; ++k)
                    {
                        const float g = Decibels::decibelsToGain (std::min (0.0f, slopeDb[(size_t) k] * t), -400.0f);
                        re[(size_t) k] *= g;
                        im[(size_t) k] *= g;
                    }
                    stft.inverseAccumulate (re.data(), im.data(), m, y.data(), norm.data(), el);
                }
                for (int n = 0; n < el; ++n)
                    e[(size_t) n] = norm[(size_t) n] > 1e-3f ? y[(size_t) n] / norm[(size_t) n] : 0.0f;
            }
            limitBlockTail (e);
            liftEarly (e);
            if (std::abs (lateLevelDb) > 1e-3f && ! blocks)
                for (int n = std::max (0, src.onset); n < (int) e.size(); ++n)
                    e[(size_t) n] *= Decibels::decibelsToGain (lateLevelDb * std::min (1.0f, (float) (n - src.onset) / (float) rampLength));
            if (pattern != nullptr && p.patternRolloffFromHz > 0.0f && p.patternRolloffToHz > 0.0f)
            {
                // the pattern's head at this program's roll-off, at its own energy
                double before = 0, after = 0;
                for (float v : e) before += (double) v * v;
                rolloffMoveInPlace (e, sr, RolloffMove::early(), p.patternRolloffToHz, p.patternRolloffFromHz);
                for (float v : e) after += (double) v * v;
                if (after > 1e-30) for (auto& v : e) v *= (float) std::sqrt (before / after);
            }
            earlyRolloffInPlace (e, sr, p);
        }
        // the other takes of the reflections, like the first (a block of their own: only the roll-off)
        earlyOfTake.resize (earlyTakes ? src.earlyTakes.size() : 0);
        for (size_t t = 0; t < earlyOfTake.size(); ++t)
            for (int c : chans)
            {
                auto& e = earlyOfTake[t][(size_t) c];
                e.assign ((size_t) earlyLen, 0.0f);
                const auto& x = src.earlyTakes[t][(size_t) c];
                std::copy (x.begin(), x.begin() + std::min (earlyLen, (int) x.size()), e.begin());
                limitBlockTail (e);
                liftEarly (e);
                earlyRolloffInPlace (e, sr, p);
            }
    }

    // ---- late part (and the modulation's variant from another take, where the recording has one)
    std::array<std::vector<float>, 4> late, variantLate;
    std::vector<std::array<std::vector<float>, 4>> lateOfTake;
    // the variant moves the late reverb where it has no takes of its own
    const bool lateVariant = p.lateVariant && ! lateTakes;
    const bool takeVariant = p.splitLate && lateVariant && src.hasLateTake();

    void lateInput (const std::array<std::vector<float>, 4>& from, int c, std::vector<float>& x) const
    {
        x.assign ((size_t) len, 0.0f);
        if (blocks)
            std::copy (from[(size_t) c].begin(), from[(size_t) c].begin() + std::min (len, (int) from[(size_t) c].size()), x.begin());
        else
            for (int n = std::max (0, splitA); n < len; ++n)
                x[(size_t) n] = from[(size_t) c][(size_t) n] * (1.0f - earlyWeight (n));
    }

    void buildLate()
    {
        lateOfTake.resize (lateTakes ? src.lateTakes.size() : 0);
        if (neutralLate)
        {
            for (int c : chans)
            {
                lateInput (blocks ? src.lateBlock : src.ch, c, late[(size_t) c]);
                if (takeVariant)
                    lateInput (src.lateTake, c, variantLate[(size_t) c]);
                for (size_t t = 0; t < lateOfTake.size(); ++t, proceed())
                    lateInput (src.lateTakes[t], c, lateOfTake[t][(size_t) c]);
            }
            return;
        }

        planLate();
        struct Job
        {
            size_t ci;
            const std::array<std::vector<float>, 4>* from;
            int64 seed;
            std::vector<float>* to;
        };
        std::vector<Job> jobs;
        std::vector<int64> takeSeed (lateOfTake.size());
        for (size_t t = 0; t < lateOfTake.size(); ++t)
        {
            // every take with a fine structure of its own continues with noise of its own
            const bool own = ! captureWeave || std::abs (takeCorrelation (src.lateTakes[t], src.lateBlock)) < kOwnTakeCorrelation;
            takeSeed[t] = own ? 0x3a00 + (int64) t : 0x5eed;
        }
        for (size_t ci = 0; ci < chans.size(); ++ci)
        {
            const auto c = (size_t) chans[ci];
            jobs.push_back ({ ci, blocks ? &src.lateBlock : &src.ch, 0x5eed, &late[c] });
            if (takeVariant)
                jobs.push_back ({ ci, &src.lateTake, 0x7a4e, &variantLate[c] });
            for (size_t t = 0; t < lateOfTake.size(); ++t)
                jobs.push_back ({ ci, &src.lateTakes[t], takeSeed[t], &lateOfTake[t][c] });
        }
        auto run = [this] (const Job& j, Scratch& scratch) {
            lateInput (*j.from, chans[j.ci], scratch.lateIn);
            *j.to = resynthesise (j.ci, j.seed, scratch);
        };
        if (jobs.size() <= chans.size() + 1)
        {
            Scratch scratch (stft.N);
            for (const auto& j : jobs) { proceed(); run (j, scratch); }
        }
        else
        {
            // half the cores: the host and its user interface keep the others
            const int workers = (int) std::min<size_t> (jobs.size(), std::max (1u, std::thread::hardware_concurrency() / 2));
            std::atomic<size_t> next { 0 };
            std::vector<std::future<void>> pool;
            for (int w = 0; w < workers; ++w)
                pool.push_back (std::async (std::launch::async, [&] {
                    Scratch scratch (stft.N);
                    for (size_t i; (i = next++) < jobs.size() && ! stopped();) run (jobs[i], scratch);
                }));
            for (auto& f : pool) f.get();
        }
    }

    // ---- plan of the modified late reverb (not used where it stays as recorded)
    std::vector<float> staticAmp;      // roll-off and Smooth's colour per bin
    std::vector<int> validFrame;       // last frame of every bin's measured data
    int srcFrames = 0, synthLen = 0, outFrames = 0, firstFrame = 0;
    size_t numBands = 0;
    std::vector<std::pair<int, float>> binBand; // lower band of every bin and the weight of the upper one
    int capFrames = 0;
    std::vector<float> capDb, smoothDb; // per frame and band
    // the shape of the decay, stretched in time like the decay: per frame and band, the change of the measured
    // part's level, and the shape the synthesised continuation follows (empty where no band has a shape)
    std::vector<float> shapeCorrDb, shapeLineDb;
    int fadeFrames = 0;
    bool haveLines = false;
    std::vector<std::complex<float>> phasor;
    float synthGain = 0.0f;

    void planLate()
    {
        staticAmp.resize ((size_t) bins);
        validFrame.resize ((size_t) bins);
        const auto& validEnds = src.bandValidEnd;
        float tailSeconds = splitSec + 0.05f;
        srcFrames = stft.numFrames (len);
        const int lastFullFrame = std::max (1, (len - N / 2) / hop);

        for (int k = 0; k < bins; ++k)
        {
            const float f = std::max (1.0f, (float) (k * sr / N));
            float amp = 1.0f;
            if (p.lateRolloffFromHz > 0.0f && p.lateRolloffHz < p.lateRolloffFromHz)
                amp *= std::sqrt (RolloffMove::late (p.secondBank).power (f, p.lateRolloffHz, p.lateRolloffFromHz));
            else if (p.lateRolloffFromHz <= 0.0f && p.lateRolloffHz < kRolloffBypassHz)
                amp /= std::sqrt (1.0f + std::pow (f / p.lateRolloffHz, 4.0f));
            amp *= Decibels::decibelsToGain (rolloffLiftDb (p.secondBank ? kLateRolloffSecond : kLateRolloffFirst,
                                                            f, p.lateLiftFromHz, p.lateLiftToHz));
            if (p.smooth > 0.0f && (size_t) k < src.binColourDb.size())
                amp *= Decibels::decibelsToGain (-p.smooth * jlimit (-kSmoothBoostDb, kSmoothCutDb, src.binColourDb[(size_t) k]));
            staticAmp[(size_t) k] = amp;

            const float tv = interpLogFreq (src.bandFreq, validEnds, f);
            validFrame[(size_t) k] = jlimit (1, lastFullFrame, (int) std::floor ((src.onset + tv * sr) / hop));

            if (f >= 40.0f && f <= 16000.0f)
                tailSeconds = std::max (tailSeconds, rtTgt[(size_t) k] * kTailDb / 60.0f);
        }

        // never beyond the budget, also where the reverb times were rounded up: the assembled response is not cut
        synthLen = std::min ((int) (kMaxBuiltIRSeconds * sr),
                             src.onset + std::min ((int) (tailSeconds * sr), std::max (0, tailBudget)) + N);
        outFrames = stft.numFrames (synthLen);
        firstFrame = blocks ? 0 : std::max (0, (splitA - N / 2) / hop - 1);

        // per band and frame: largest gain that keeps the level at most kCapMarginDb above the target line
        numBands = src.bandFreq.size();
        binBand.assign ((size_t) bins, { 0, 0.0f });
        for (int k = 0; k < bins; ++k)
        {
            const float f = std::max (1.0f, (float) (k * sr / N));
            auto it = std::upper_bound (src.bandFreq.begin(), src.bandFreq.end(), f);
            const int i1 = jlimit (0, (int) numBands - 1, (int) (it - src.bandFreq.begin()));
            const int i0 = std::max (0, i1 - 1);
            float t = 0.0f;
            if (i1 != i0 && f > src.bandFreq[(size_t) i0])
                t = jlimit (0.0f, 1.0f, std::log (f / src.bandFreq[(size_t) i0]) / std::log (src.bandFreq[(size_t) i1] / src.bandFreq[(size_t) i0]));
            binBand[(size_t) k] = { i0, i1 == i0 ? 0.0f : t };
        }
        capFrames = numBands > 0 && ! src.bandLevelDb.empty() ? (int) src.bandLevelDb[0].size() : 0;
        capDb.assign ((size_t) capFrames * numBands, kMaxBoostDb);
        for (size_t b = 0; b < numBands && capFrames > 0; ++b)
        {
            const float rtT = bandTarget (b);
            for (int m = 0; m < capFrames; ++m)
            {
                const float tau = std::max (0.0f, (float) ((m * hop - src.onset) / sr));
                const float target = src.bandIntercept[b] - 60.0f * tau / rtT + kCapMarginDb;
                capDb[(size_t) m * numBands + b] = target - src.bandLevelDb[b][(size_t) m];
            }
        }
        // Smooth: per band and frame, pull the measured level towards the fitted decay line (bumps, late echoes)
        if (p.smooth > 0.0f && capFrames > 0)
        {
            smoothDb.assign ((size_t) capFrames * numBands, 0.0f);
            for (size_t b = 0; b < numBands; ++b)
            {
                const int vb = jlimit (0, capFrames - 1, (int) std::floor ((src.onset + src.bandValidEnd[b] * sr) / hop));
                for (int m = 0; m <= vb; ++m)
                {
                    const float tau = (float) ((m * hop - src.onset) / sr);
                    const float ramp = jlimit (0.0f, 1.0f, (tau - splitSec) / kSmoothRampSeconds);
                    const float line = src.bandIntercept[b] - 60.0f * tau / src.bandRT[b];
                    smoothDb[(size_t) m * numBands + b] = p.smooth * ramp
                        * jlimit (-kSmoothCutDb, kSmoothBoostDb, line - src.bandLevelDb[b][(size_t) m]);
                }
            }
        }

        planShape();

        fadeFrames = std::max (kCrossfadeFrames, (int) std::lround (kCrossfadeSeconds * sr / hop));

        haveLines = perBin && src.binMix.size() == (size_t) bins * 10;
        jassert (haveLines);
        phasor.resize ((size_t) kPhaseTableSize);
        for (int i = 0; i < kPhaseTableSize; ++i)
            phasor[(size_t) i] = std::polar (1.0f, MathConstants<float>::twoPi * (float) i / (float) kPhaseTableSize);

        synthGain = std::sqrt ((float) N / (float) hop); // incoherent overlap-add compensation
    }

    // The decay keeps its shape (a faster start, a bend to a second slope), stretched in time by the band's change of
    // its reverb time, as in a room with more or less absorption: the gain slope moves the straight line, this moves
    // the bend from its time t to t times the factor. Smooth takes it out along with the bumps.
    void planShape()
    {
        if (capFrames <= 0 || src.bandShapeDb.size() != numBands
            || std::all_of (src.bandShapeDb.begin(), src.bandShapeDb.end(), [] (const auto& d) { return d.empty(); }))
            return;

        // the shape of band b at time tau after the onset (the first value before it, 0 after its range)
        auto shapeAt = [this] (size_t b, float tau) {
            const auto& d = src.bandShapeDb[b];
            const float x = std::max (0.0f, (float) ((src.onset + tau * sr) / hop));
            const int j = (int) x;
            if (j + 1 >= (int) d.size()) return 0.0f;
            return d[(size_t) j] + (x - (float) j) * (d[(size_t) j + 1] - d[(size_t) j]);
        };
        shapeCorrDb.assign ((size_t) capFrames * numBands, 0.0f);
        shapeLineDb.assign ((size_t) outFrames * numBands, 0.0f);
        const float keep = 1.0f - p.smooth;
        for (size_t b = 0; b < numBands; ++b)
        {
            if (src.bandShapeDb[b].empty()) continue;
            const float factor = bandTarget (b) / src.bandRT[b];
            for (int m = 0; m < outFrames; ++m)
            {
                const float tau = frameTime (m);
                const float stretched = keep * shapeAt (b, std::max (0.0f, tau) / factor);
                shapeLineDb[(size_t) m * numBands + b] = stretched;
                if (m >= capFrames) continue;
                // after the crossover, faded in like Smooth (the early part keeps its time)
                const float ramp = jlimit (0.0f, 1.0f, (tau - splitSec) / kSmoothRampSeconds);
                shapeCorrDb[(size_t) m * numBands + b] = ramp * (stretched - keep * shapeAt (b, tau));
                // the cap follows the target decay with its shape
                capDb[(size_t) m * numBands + b] += stretched;
            }
        }
    }

    // gain of the measured part in frame m, bin k
    float gainAt (int m, int k) const
    {
        float db = std::min (kMaxBoostDb, slopeDb[(size_t) k] * std::max (0.0f, frameTime (m)));
        if (! capDb.empty() && m < capFrames)
        {
            const auto& bw = binBand[(size_t) k];
            const size_t i0 = (size_t) m * numBands + (size_t) bw.first;
            const size_t i1 = (size_t) m * numBands + (size_t) std::min (bw.first + 1, (int) numBands - 1);
            if (! smoothDb.empty())
                db += smoothDb[i0] * (1.0f - bw.second) + smoothDb[i1] * bw.second;
            if (! shapeCorrDb.empty())
                db += shapeCorrDb[i0] * (1.0f - bw.second) + shapeCorrDb[i1] * bw.second;
            // never lift the measured band level above the target decay line (noise floor, fades)
            const float cap = capDb[i0] * (1.0f - bw.second) + capDb[i1] * bw.second;
            db = std::min (db, std::max (cap, std::min (db, 0.0f)));
        }
        return Decibels::decibelsToGain (db, -400.0f) * staticAmp[(size_t) k];
    }

    // The synthesised continuation starts where each bin's measured data ends and carries on with the target
    // decay. Its random phases are mixed per bin so that the channels keep the coherence they have in the
    // recording. It starts on the bin's own decay line (fitted over the whole late range, so neither the last noisy
    // frames nor the neighbours set its level) with the modification of that frame; the cap of the measured part
    // does not apply to it (it keeps the recording's noise floor down, the line has none). The crossfade is long
    // enough not to be heard as a step where the recording ends a little off its line.
    float lineGainAt (int m, int k) const
    {
        float db = std::min (kMaxBoostDb, slopeDb[(size_t) k] * std::max (0.0f, frameTime (m)));
        if (! smoothDb.empty() && m < capFrames)
        {
            const auto& bw = binBand[(size_t) k];
            db += smoothDb[(size_t) m * numBands + (size_t) bw.first] * (1.0f - bw.second)
                + smoothDb[(size_t) m * numBands + (size_t) std::min (bw.first + 1, (int) numBands - 1)] * bw.second;
        }
        return Decibels::decibelsToGain (db, -400.0f) * staticAmp[(size_t) k];
    }

    // the late reverb of channel ci from lateIn: the measured part modified, the continuation synthesised with
    // random phases drawn from seed (another seed for the variant: its continuation has its own fine structure)
    struct Scratch
    {
        explicit Scratch (int size) : stft (size), re ((size_t) stft.bins), im ((size_t) stft.bins), refAmp ((size_t) stft.bins),
                                      refTime ((size_t) stft.bins) {}
        Stft stft;
        std::vector<float> lateIn, re, im, refAmp, refTime;
    };

    std::vector<float> resynthesise (size_t ci, int64 seed, Scratch& scratch)
    {
        const int c = chans[ci];
        auto& stft = scratch.stft;
        const auto& lateIn = scratch.lateIn;
        auto& re = scratch.re;
        auto& im = scratch.im;
        auto& refAmp = scratch.refAmp;
        auto& refTime = scratch.refTime;

        // analysis of the measured late part
        const int storedFrames = std::max (0, srcFrames - firstFrame);
        std::vector<float> Xre ((size_t) storedFrames * (size_t) bins), Xim ((size_t) storedFrames * (size_t) bins);
        for (int m = firstFrame; m < srcFrames; ++m)
        {
            const size_t off = (size_t) (m - firstFrame) * (size_t) bins;
            stft.forward (lateIn.data(), len, m, Xre.data() + off, Xim.data() + off);
        }

        for (int k = 0; k < bins; ++k)
        {
            const int mv = validFrame[(size_t) k];
            const float tv = frameTime (mv);
            const float power = haveLines ? src.binPower[(size_t) c][(size_t) k] : 0.0f;
            refAmp[(size_t) k] = std::sqrt (power * std::pow (10.0f, std::max (-30.0f, -6.0f * tv / rtNat[(size_t) k])))
                               * lineGainAt (mv, k);
            refTime[(size_t) k] = tv;
        }

        // resynthesis
        std::vector<float> y ((size_t) synthLen, 0.0f), norm ((size_t) synthLen, 0.0f);
        for (int m = firstFrame; m < outFrames; ++m)
        {
            const float t = frameTime (m);
            const bool haveMeasured = m < srcFrames;
            const size_t off = haveMeasured ? (size_t) (m - firstFrame) * (size_t) bins : 0;
            Random rng (frameSeed (seed, m)); // per frame: the same draws for every channel

            for (int k = 0; k < bins; ++k)
            {
                const int mv = validFrame[(size_t) k];
                float yr = 0.0f, yi = 0.0f;
                float measuredWeight = 0.0f, synthWeight = 1.0f;
                if (haveMeasured && m <= mv)
                {
                    const int fadeStart = mv - fadeFrames;
                    const float alpha = m <= fadeStart ? 0.0f : (float) (m - fadeStart) / (float) fadeFrames;
                    measuredWeight = std::sqrt (1.0f - alpha);
                    synthWeight = std::sqrt (alpha);
                }
                if (measuredWeight > 0.0f)
                {
                    const float g = gainAt (m, k) * measuredWeight;
                    yr += Xre[off + (size_t) k] * g;
                    yi += Xim[off + (size_t) k] * g;
                }
                if (synthWeight > 0.0f && k > 0 && k < bins - 1)
                {
                    const float dt = t - refTime[(size_t) k];
                    float a = synthGain * synthWeight * refAmp[(size_t) k] * std::pow (10.0f, -3.0f * dt / rtTgt[(size_t) k]);
                    if (! shapeLineDb.empty())
                    {
                        // the stretched shape carries on beyond the recording's own (refAmp is on the line)
                        const auto& bw = binBand[(size_t) k];
                        const size_t i0 = (size_t) m * numBands + (size_t) bw.first;
                        const size_t i1 = (size_t) m * numBands + (size_t) std::min (bw.first + 1, (int) numBands - 1);
                        a *= Decibels::decibelsToGain (shapeLineDb[i0] * (1.0f - bw.second) + shapeLineDb[i1] * bw.second);
                    }
                    std::complex<float> z;
                    const size_t row = (size_t) k * 10 + ci * (ci + 1) / 2;
                    for (size_t j = 0; j < chans.size(); ++j)
                    {
                        const auto& ph = phasor[(size_t) rng.nextInt (kPhaseTableSize)];
                        if (j <= ci) z += (haveLines ? src.binMix[row + j] : std::complex<float> (j == ci ? 1.0f : 0.0f)) * ph;
                    }
                    yr += a * z.real();
                    yi += a * z.imag();
                }
                re[(size_t) k] = yr;
                im[(size_t) k] = yi;
            }
            stft.inverseAccumulate (re.data(), im.data(), m, y.data(), norm.data(), synthLen);
        }
        for (int n = 0; n < synthLen; ++n)
            y[(size_t) n] = norm[(size_t) n] > 1e-3f ? y[(size_t) n] / norm[(size_t) n] : 0.0f;

        // gentle fade over the last 10 % (the level of the slowest bin there is already ~ -80 dB)
        const int fadeLen = std::max (1, synthLen / 10);
        for (int n = 0; n < fadeLen; ++n)
            y[(size_t) (synthLen - 1 - n)] *= (float) (0.5 - 0.5 * std::cos (kPi * n / fadeLen));
        return y;
    }

    // ---- Nonlin Length (DesignParams::nonlinPlateau): the late block has a plateau up to nonlinPlateauRef after its
    // first sound and decays with nonlinTailRef after it; the target moves both. Shorter: a gain envelope. Longer:
    // the plateau is continued with grains of itself (equal power, the same positions in every channel) and the
    // recorded decay follows later.
    void shapeNonlin()
    {
        if (p.nonlinPlateau <= 0.0f || p.nonlinPlateauRef <= 0.0f || p.nonlinTailRef <= 0.0f) return;
        float peak = 0.0f;
        for (int c : chans) for (float v : late[(size_t) c]) peak = std::max (peak, std::abs (v));
        if (peak <= 0.0f) return;
        int first = (int) late[(size_t) chans.front()].size();
        for (int c : chans)
        {
            const auto& x = late[(size_t) c];
            for (int n = 0; n < std::min (first, (int) x.size()); ++n)
                if (std::abs (x[(size_t) n]) > peak * 1e-3f) { first = n; break; }
        }
        const int p0 = (int) std::lround (p.nonlinPlateauRef * sr), p1 = (int) std::lround (p.nonlinPlateau * sr);
        const int delta = p1 - p0;
        const bool extend = delta > (int) (0.002 * sr);
        const float tail = std::max (0.02f, p.nonlinTail), tailRef = p.nonlinTailRef;

        // grains for a longer plateau: hop h, sine windows of 2 h, sources inside the recorded plateau
        std::vector<int> grainSrc;
        int h = 0;
        if (extend)
        {
            const int nominal = (int) (0.02 * sr);
            const int count = std::max (1, (int) std::lround ((double) delta / nominal));
            h = std::max (1, delta / count);
            const int lo = first + p0 / 4, hi = std::max (lo + 1, first + p0 - 2 * h);
            Random rng (0x6e6f6e6c);
            for (int i = 0; i < count; ++i)
                grainSrc.push_back (lo + rng.nextInt (std::max (1, hi - lo)));
        }
        auto shape = [&] (std::vector<float>& x)
        {
            if (x.empty()) return;
            if (extend)
            {
                const int a = first + p0, total = (int) x.size() + delta;
                std::vector<float> y ((size_t) total, 0.0f);
                auto at = [&] (int n) { return n >= 0 && n < (int) x.size() ? x[(size_t) n] : 0.0f; };
                const int s0 = a - h;
                for (int n = 0; n < s0; ++n) y[(size_t) n] = x[(size_t) n];
                for (int j = 0; j < h; ++j)                     // the recorded plateau fades out
                    y[(size_t) (s0 + j)] += at (s0 + j) * (float) std::cos (0.5 * kPi * j / h);
                for (size_t g = 0; g < grainSrc.size(); ++g)    // grains of 2 h every h
                    for (int j = 0; j < 2 * h; ++j)
                    {
                        const int n = s0 + (int) g * h + j;
                        if (n < total) y[(size_t) n] += at (grainSrc[g] + j) * (float) std::sin (kPi * j / (2 * h));
                    }
                const int e0 = s0 + (int) grainSrc.size() * h; // = a + delta - h: the recorded rest, later
                for (int n = e0; n < total; ++n)
                {
                    const float w = n < e0 + h ? (float) std::sin (0.5 * kPi * (n - e0) / h) : 1.0f;
                    y[(size_t) n] += at (n - delta) * w;
                }
                x.swap (y);
            }
            // gain: target envelope minus the capture's (as it is now), plus the level
            const int pc = extend ? p1 : p0;   // where the response's own decay now starts
            for (int n = 0; n < (int) x.size(); ++n)
            {
                const float t = (float) (n - first) / (float) sr;
                const float target = t > p.nonlinPlateau ? -60.0f * (t - p.nonlinPlateau) / tail : 0.0f;
                const float own = t > pc / (float) sr ? -60.0f * (t - pc / (float) sr) / tailRef : 0.0f;
                x[(size_t) n] *= Decibels::decibelsToGain (std::min (70.0f, p.nonlinLevelDb + target - own), -400.0f);
            }
        };
        for (int c : chans)
        {
            shape (late[(size_t) c]);
            shape (variantLate[(size_t) c]);
            for (auto& take : lateOfTake) shape (take[(size_t) c]);
        }

        // the reflection block too: in Nonlin B and D it carries the plateau up to 0.16 s (-11 dB), longer than the
        // shortest Length. Shorter: the same gain, timed from the block's own first sound; longer: the level only
        // (the late grains carry the plateau).
        float epk = 0.0f;
        for (int c : chans) for (float v : early[(size_t) c]) epk = std::max (epk, std::abs (v));
        if (epk <= 0.0f) return;
        int efirst = (int) early[(size_t) chans.front()].size();
        for (int c : chans)
        {
            const auto& x = early[(size_t) c];
            for (int n = 0; n < std::min (efirst, (int) x.size()); ++n)
                if (std::abs (x[(size_t) n]) > epk * 1e-3f) { efirst = n; break; }
        }
        auto shapeEarly = [&] (std::vector<float>& x)
        {
            for (int n = 0; n < (int) x.size(); ++n)
            {
                float db = p.nonlinLevelDb;
                if (! extend)
                {
                    const float t = (float) (n - efirst) / (float) sr;
                    const float target = t > p.nonlinPlateau ? -60.0f * (t - p.nonlinPlateau) / tail : 0.0f;
                    const float own = t > p0 / (float) sr ? -60.0f * (t - p0 / (float) sr) / tailRef : 0.0f;
                    db += target - own;
                }
                x[(size_t) n] *= Decibels::decibelsToGain (std::min (70.0f, db), -400.0f);
            }
        };
        for (int c : chans)
        {
            shapeEarly (early[(size_t) c]);
            for (auto& take : earlyOfTake) shapeEarly (take[(size_t) c]);
        }
    }

    // ---- assembly
    float gE = 0.0f, gL = 0.0f, gD = 0.0f;
    int lateStart = 0;
    int assembleLength = 0;  // of every part before the offset (what assemble writes, then cuts and pads)
    int builtLength = 0;     // of the response after the offset
    int pad = 0, cut = 0, fadeIn = 0;
    bool capped = false;

    void planAssembly()
    {
        gE = p.earlyDb <= kLevelOffDb + 0.01f ? 0.0f : Decibels::decibelsToGain (p.earlyDb);
        gL = p.lateDb <= kLevelOffDb + 0.01f ? 0.0f : Decibels::decibelsToGain (p.lateDb + lateLevelDb);
        gD = delayOn ? Decibels::decibelsToGain (p.delayDb) : 0.0f;

        const int lateLength = (int) late[(size_t) chans.front()].size();
        // the late offset (split captures): the late block moves against the reflections, earlier at most up to its
        // first sound (-60 dB re. its peak), so nothing of it is cut
        lateStart = pd;
        if (blocks && std::abs (p.lateOffsetMs) > 1e-3f)
        {
            float peak = 0.0f;
            for (int c : chans) for (float v : late[(size_t) c]) peak = std::max (peak, std::abs (v));
            int first = lateLength;
            for (int c : chans)
            {
                const auto& x = late[(size_t) c];
                for (int n = 0; n < std::min (first, (int) x.size()); ++n)
                    if (std::abs (x[(size_t) n]) > peak * 1e-3f) { first = n; break; }
            }
            lateStart = std::max (pd + (int) std::lround (p.lateOffsetMs * 0.001 * sr), -first);
        }
        const int maxLen = (int) (kMaxBuiltIRSeconds * sr);
        int total = std::max ((int) early[(size_t) chans.front()].size(), std::max (1, lateStart + lateLength + voices * dd));
        // offset: leading silence, or the start is cut (keeping at least one sample)
        pad = std::max (0, shift);
        cut = std::min (std::max (0, -shift), total - 1);
        capped = total - cut + pad > maxLen;
        total = std::min (total, maxLen + cut - pad);
        fadeIn = std::min (total - cut, std::max (8, (int) (kOffsetFadeSeconds * sr)));
        assembleLength = total;
        builtLength = total - cut + pad;
    }

    // early part plus late reverb with its delay voices, then the offset. Linear, so the early part and the
    // late reverb assembled on their own add up to the whole response.
    void assemble (std::vector<float>& o, const std::vector<float>& e, float earlyGain,
                   const std::vector<float>& l, float lateGain) const
    {
        const int total = assembleLength;
        o.assign ((size_t) total, 0.0f);
        for (int n = 0; n < std::min (total, (int) e.size()); ++n)
            o[(size_t) n] = e[(size_t) n] * earlyGain;

        float g = lateGain;
        for (int v = 0; v <= voices; ++v)
        {
            const int offset = lateStart + v * dd;
            for (int n = std::max (0, -offset); n < (int) l.size() && n + offset < total; ++n)
                o[(size_t) (n + offset)] += l[(size_t) n] * g;
            g *= gD;
        }
        if (capped)
        {
            const int fadeLen = total / 20;
            for (int n = 0; n < fadeLen; ++n)
                o[(size_t) (total - 1 - n)] *= (float) n / fadeLen;
        }

        if (cut > 0)
        {
            o.erase (o.begin(), o.begin() + cut);
            for (int n = 0; n < fadeIn; ++n)
                o[(size_t) n] *= (float) (0.5 - 0.5 * std::cos (kPi * n / fadeIn));
        }
        o.insert (o.begin(), (size_t) pad, 0.0f);
    }

    // mid band energy for the distance mode (the level of the reverb against the direct sound)
    void measureMidEnergy()
    {
        std::vector<float> impulse ((size_t) (0.05 * sr), 0.0f);
        impulse[0] = 1.0f;
        const double ref = midBandEnergy (impulse, sr);
        std::array<double, 4> e {};
        for (int c : chans)
            e[(size_t) c] = midBandEnergy (out.ch[(size_t) c], sr) / ref;
        // each output channel receives two paths (L->L + R->L, L->R + R->R)
        out.midEnergy = (float) ((e[0] + e[1] + e[2] + e[3]) * 0.5);
        out.midEnergyDiagonal = (float) ((e[0] + e[3]) * 0.5);
    }

    // ---- display data
    void fillDisplay()
    {
        const int points = 400;
        auto builtChans = activeChannels (out.ch, out.trueStereo);
        auto srcChans = activeChannels (src.ch, src.trueStereo);
        const int span = std::max (builtLength, src.length());
        const double refPower = maxSegmentPower (srcChans, points, span);
        out.envelopeDb = envelopeDb (builtChans, points, span, refPower);
        out.nativeEnvelopeDb = envelopeDb (srcChans, points, span, refPower);
        out.seconds = (float) (span / sr);
        out.rtFreqs = src.bandFreq;
        out.rtNative = src.bandRT;
        out.rtTarget.resize (src.bandRT.size());
        for (size_t b = 0; b < src.bandRT.size(); ++b)
            out.rtTarget[b] = bandTarget (b);
    }

    // ---- Weave: the moving part of the response in versions of its own
    int responseOnset() const
    {
        const int len = out.length();
        std::vector<double> power ((size_t) len, 0.0);
        for (const auto* part : { &out.ch, &out.late })
            for (int c : chans)
            {
                const auto& x = (*part)[(size_t) c];
                for (size_t n = 0; n < x.size(); ++n)
                    power[n] += (double) x[n] * x[n];
            }
        const double peak = power.empty() ? 0.0 : *std::max_element (power.begin(), power.end());
        for (int n = 0; n < len; ++n)
            if (power[(size_t) n] > 0.01 * peak) return n;
        return 0;
    }

    void weaveStrands()
    {
        const int onset = responseOnset();
        const int end = onset + (int) std::ceil (kWeaveEndSeconds * sr);
        std::vector<float> keep ((size_t) end), move ((size_t) end);
        for (int n = 0; n < end; ++n)
        {
            const float share = weaveShare ((n - onset) / sr);
            keep[(size_t) n] = std::sqrt (1.0f - share);
            move[(size_t) n] = std::sqrt (share);
        }
        auto weave = [&] (std::array<std::vector<float>, 4>& part, std::vector<std::array<std::vector<float>, 4>>& strands,
                          int64 seed) {
            const int len = std::min (end, (int) part[(size_t) chans.front()].size());
            strands.clear();
            if (len <= onset) return;
            std::array<std::vector<float>, 4> head;
            for (int c : chans)
                head[(size_t) c].assign (part[(size_t) c].begin(), part[(size_t) c].begin() + len);
            strands.assign ((size_t) p.strandCount, {});
            std::vector<std::future<void>> jobs;
            for (int k = 0; k < p.strandCount; ++k)
                jobs.push_back (std::async (std::launch::async, [&, k] {
                    auto v = makeVariant (head, chans, sr, seed + 7919 * (k + 1), shortStftSizeFor (sr));
                    for (int c : chans)
                        for (int n = 0; n < len; ++n)
                            v[(size_t) c][(size_t) n] *= move[(size_t) n];
                    strands[(size_t) k] = std::move (v);
                }));
            for (auto& j : jobs) j.get();
            for (int c : chans)
                for (int n = 0; n < len; ++n)
                    part[(size_t) c][(size_t) n] *= keep[(size_t) n];
        };
        weave (out.ch, out.chStrands, kWeaveSeed);
        if (out.hasLate())
            weave (out.late, out.lateStrands, kWeaveSeed + 0x1d3);
    }

    // ---- Weave on split captures: every take as a whole response (ch), the mean stays and the takes' differences move
    std::vector<std::array<std::vector<float>, 4>> wholeTakes;

    void assembleTakes()
    {
        const size_t n = lateOfTake.size();
        wholeTakes.assign (n, {});
        for (size_t t = 0; t < n; ++t, proceed())
            for (int c : chans)
                assemble (wholeTakes[t][(size_t) c], t < earlyOfTake.size() ? earlyOfTake[t][(size_t) c] : early[(size_t) c], gE,
                          lateOfTake[t][(size_t) c], gL);
    }

    void weaveCaptures()
    {
        auto weave = [&] (std::array<std::vector<float>, 4>& part, const std::vector<std::array<std::vector<float>, 4>>& others,
                          std::vector<std::array<std::vector<float>, 4>>& strands) {
            strands.clear();
            const int count = 1 + (int) others.size();
            auto take = [&] (int k) -> const std::array<std::vector<float>, 4>& { return k == 0 ? part : others[(size_t) (k - 1)]; };
            std::array<std::vector<float>, 4> mean;
            float peak = 0.0f;
            for (int c : chans)
            {
                auto& m = mean[(size_t) c];
                m.assign (part[(size_t) c].size(), 0.0f);
                for (int k = 0; k < count; ++k, proceed())
                {
                    const auto& x = take (k)[(size_t) c];
                    for (size_t i = 0; i < std::min (m.size(), x.size()); ++i) m[i] += x[i];
                }
                for (auto& v : m) { v /= (float) count; peak = std::max (peak, std::abs (v)); }
            }
            std::vector<std::array<std::vector<float>, 4>> diffs ((size_t) count);
            for (int k = 0; k < count; ++k, proceed())
            {
                size_t end = 0;
                for (int c : chans)
                {
                    const auto& x = take (k)[(size_t) c];
                    auto& d = diffs[(size_t) k][(size_t) c];
                    d.assign (mean[(size_t) c].size(), 0.0f);
                    for (size_t i = 0; i < d.size(); ++i)
                    {
                        d[i] = (i < x.size() ? x[i] : 0.0f) - mean[(size_t) c][i];
                        if (std::abs (d[i]) > peak * 1e-5f) end = i + 1;
                    }
                }
                for (int c : chans) diffs[(size_t) k][(size_t) c].resize (std::max<size_t> (end, 1));
            }
            for (int s = 0; s < p.strandCount; ++s, proceed())
                strands.push_back (diffs[(size_t) (s % count)]);
            part = std::move (mean);
        };
        if (p.splitLate)
        {
            std::vector<std::array<std::vector<float>, 4>> earlyOthers = out.earlyTakes;
            while (earlyOthers.size() < out.lateTakes.size()) earlyOthers.push_back (out.ch);
            earlyOthers.resize (out.lateTakes.size());
            weave (out.ch, earlyOthers, out.chStrands);
            weave (out.late, out.lateTakes, out.lateStrands);
        }
        else
            weave (out.ch, wholeTakes, out.chStrands);
        out.earlyTakes.clear();
        out.lateTakes.clear();
        out.earlyTakeRho.clear();
        out.lateTakeRho.clear();
        wholeTakes.clear();
    }

    // ---- modulation: early part, late reverb and its variant as responses of their own
    void splitForModulation()
    {
        // the variant: the same late reverb from another take, else with new random phases
        if (lateVariant && ! takeVariant)
            variantLate = makeVariant (late, chans, sr);
        const std::vector<float> none;
        out.earlyTakes.resize (earlyOfTake.size());
        out.lateTakes.resize (lateOfTake.size());
        for (int c : chans)
        {
            assemble (out.late[(size_t) c], none, 0.0f, late[(size_t) c], gL);
            if (lateVariant)
                assemble (out.variant[(size_t) c], none, 0.0f, variantLate[(size_t) c], gL);
            assemble (out.ch[(size_t) c], early[(size_t) c], gE, none, 0.0f);
            for (size_t t = 0; t < earlyOfTake.size(); ++t)
                assemble (out.earlyTakes[t][(size_t) c], earlyOfTake[t][(size_t) c], gE, none, 0.0f);
            for (size_t t = 0; t < lateOfTake.size(); ++t, proceed())
                assemble (out.lateTakes[t][(size_t) c], none, 0.0f, lateOfTake[t][(size_t) c], gL);
        }

        // the early part ends long before the late reverb: drop its trailing zeros (saves convolution)
        std::vector<std::array<std::vector<float>, 4>*> earlyParts { &out.ch };
        for (auto& take : out.earlyTakes) earlyParts.push_back (&take);
        int end = 1;
        for (auto* part : earlyParts)
            for (int c : chans)
            {
                const auto& e = (*part)[(size_t) c];
                for (int n = (int) e.size() - 1; n >= end; --n)
                    if (e[(size_t) n] != 0.0f) { end = n + 1; break; }
            }
        for (auto* part : earlyParts)
            for (int c : chans)
                (*part)[(size_t) c].resize ((size_t) end);

        // the sequence of the takes: how alike neighbours are (the convolution keeps the level while it fades)
        auto neighbours = [this] (const std::array<std::vector<float>, 4>& first,
                              const std::vector<std::array<std::vector<float>, 4>>& others) {
            std::vector<float> rho;
            if (others.empty()) return rho;
            std::vector<const std::array<std::vector<float>, 4>*> all { &first };
            for (const auto& t : others) all.push_back (&t);
            for (size_t k = 0; k < all.size(); ++k, proceed())
                rho.push_back ((float) jlimit (-1.0, 1.0, takeCorrelation (*all[k], *all[(k + 1) % all.size()])));
            return rho;
        };
        out.earlyTakeRho = neighbours (out.ch, out.earlyTakes);
        out.lateTakeRho = neighbours (out.late, out.lateTakes);
    }
};

/** designIR on src. */
std::shared_ptr<BuiltIR> designFrom (const SourceIR& src, const SourceIR* pattern, const DesignParams& p,
                                     const std::function<bool()>& stop)
{
    auto out = std::make_shared<BuiltIR>();
    out->sampleRate = src.sampleRate;
    out->trueStereo = src.trueStereo;
    out->presetId = src.presetId;
    out->name = src.name;
    out->nativeRT = src.nativeRT;
    out->targetRT = p.decay;
    const int shift = (int) std::lround (p.offsetMs * 0.001 * src.sampleRate);
    out->onsetMs = (float) (1000.0 * std::max (0, src.onset + shift) / src.sampleRate);
    if (src.length() <= 0) return out;

    try { ResponseBuilder (src, pattern, p, *out, stop).build(); }
    catch (const ResponseBuilder::Stopped&) { return nullptr; }
    if (stop && stop()) return nullptr;
    vlfFinal (*out, p);
    return out;
}

} // namespace

std::shared_ptr<BuiltIR> designIR (const SourceIR& src, const SourceIR* pattern, const DesignParams& p,
                                   const std::function<bool()>& stop)
{
    return designFrom (src, pattern, p, stop);
}
} // namespace concert7
