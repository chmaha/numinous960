#pragma once
#include <cmath>
#include <utility>
#include <vector>

namespace vapor
{
class RealFft
{
public:
    explicit RealFft (int size) : n (size), m (size / 2), rotRe ((size_t) m + 1), rotIm ((size_t) m + 1)
    {
        const double w = -2.0 * 3.14159265358979323846 / n;
        for (int k = 0; k <= m; ++k) { rotRe[(size_t) k] = std::cos (w * k); rotIm[(size_t) k] = std::sin (w * k); }
        if (m < 262144) return;
        while (rows * rows < m) rows *= 2;
        if (rows * rows > m) rows /= 2;
        cols = m / rows;
        nearRe.resize (512); nearIm.resize (512); farRe.resize ((size_t) m / 512); farIm.resize ((size_t) m / 512);
        for (size_t k = 0; k < 512; ++k) { nearRe[k] = std::cos (2 * w * (double) k); nearIm[k] = std::sin (2 * w * (double) k); }
        for (size_t k = 0; k < farRe.size(); ++k) { farRe[k] = std::cos (1024 * w * (double) k); farIm[k] = std::sin (1024 * w * (double) k); }
    }

    struct Work { std::vector<double> a, b, c, d; void fit (size_t k) { if (a.size() < k) { a.resize (k); b.resize (k); c.resize (k); d.resize (k); } } };

    void forward (const double* x, double* re, double* im, Work& work) const
    {
        work.fit ((size_t) m + 1);
        double *ar = work.a.data(), *ai = work.b.data(), *br = work.c.data(), *bi = work.d.data();
        for (int i = 0; i < m; ++i) { ar[i] = x[2 * i]; ai[i] = x[2 * i + 1]; }
        if (complex (ar, ai, br, bi)) { std::swap (ar, br); std::swap (ai, bi); }
        ar[m] = ar[0]; ai[m] = ai[0];
        for (int k = 0; k <= m; ++k)
        {
            const double er = 0.5 * (ar[k] + ar[m - k]), ei = 0.5 * (ai[k] - ai[m - k]);
            const double dr = 0.5 * (ai[k] + ai[m - k]), di = -0.5 * (ar[k] - ar[m - k]);
            const double c = rotRe[(size_t) k], s = rotIm[(size_t) k];
            re[k] = er + c * dr - s * di;
            im[k] = ei + c * di + s * dr;
        }
    }

    void inverse (const double* re, const double* im, double* x, double scale, Work& work) const
    {
        work.fit ((size_t) m + 1);
        double *ar = work.a.data(), *ai = work.b.data(), *br = work.c.data(), *bi = work.d.data();
        for (int k = 0; k < m; ++k)
        {
            const double sr = re[k] + re[m - k], si = im[k] - im[m - k], dr = re[k] - re[m - k], di = im[k] + im[m - k];
            const double c = rotRe[(size_t) k], s = -rotIm[(size_t) k];
            const double tr = c * dr - s * di, ti = c * di + s * dr;
            ar[k] = sr - ti;
            ai[k] = si + tr;
        }
        if (complex (ai, ar, bi, br)) { std::swap (ar, br); std::swap (ai, bi); }
        for (int i = 0; i < m; ++i) { x[2 * i] = scale * ar[i]; x[2 * i + 1] = scale * ai[i]; }
    }

private:
    bool stages (double* xr, double* xi, double* yr, double* yi, int count, int batch) const
    {
        bool swapped = false;
        int len = count, s = batch;
        const int unit = n / count;
        for (; len >= 4; len /= 4, s *= 4)
        {
            const int q = len / 4, step = unit * (s / batch);
            for (int p = 0; p < q; ++p)
            {
                const double w1r = twRe (step * p), w1i = twIm (step * p), w2r = twRe (2 * step * p), w2i = twIm (2 * step * p), w3r = twRe (3 * step * p), w3i = twIm (3 * step * p);
                const double *ar = xr + s * p, *ai = xi + s * p, *br = ar + s * q, *bi = ai + s * q, *cr = br + s * q, *ci = bi + s * q, *dr = cr + s * q, *di = ci + s * q;
                double *o0r = yr + 4 * s * p, *o0i = yi + 4 * s * p, *o1r = o0r + s, *o1i = o0i + s, *o2r = o1r + s, *o2i = o1i + s, *o3r = o2r + s, *o3i = o2i + s;
#if defined(__clang__)
 #pragma clang loop vectorize(enable) interleave(enable)
#elif defined(__GNUC__)
 #pragma GCC ivdep
#endif
                for (int i = 0; i < s; ++i)
                {
                    const double pr = ar[i] + cr[i], pi = ai[i] + ci[i], mr = ar[i] - cr[i], mi = ai[i] - ci[i];
                    const double qr = br[i] + dr[i], qi = bi[i] + di[i], jr = di[i] - bi[i], ji = br[i] - dr[i];
                    o0r[i] = pr + qr; o0i[i] = pi + qi;
                    const double ur = mr - jr, ui = mi - ji, vr = pr - qr, vi = pi - qi, zr = mr + jr, zi = mi + ji;
                    o1r[i] = ur * w1r - ui * w1i; o1i[i] = ur * w1i + ui * w1r;
                    o2r[i] = vr * w2r - vi * w2i; o2i[i] = vr * w2i + vi * w2r;
                    o3r[i] = zr * w3r - zi * w3i; o3i[i] = zr * w3i + zi * w3r;
                }
            }
            std::swap (xr, yr); std::swap (xi, yi); swapped = ! swapped;
        }
        if (len == 2)
        {
            for (int i = 0; i < s; ++i)
            {
                const double ar = xr[i], ai = xi[i], br = xr[i + s], bi = xi[i + s];
                yr[i] = ar + br; yi[i] = ai + bi; yr[i + s] = ar - br; yi[i + s] = ai - bi;
            }
            swapped = ! swapped;
        }
        return swapped;
    }

    bool complex (double* xr, double* xi, double* yr, double* yi) const
    {
        if (m < 262144) return stages (xr, xi, yr, yi, m, 1);
        constexpr int B = 16;
        thread_local std::vector<double> store;
        store.resize ((size_t) (4 * B * cols));
        double *pr = store.data(), *pi = pr + B * cols, *qr = pi + B * cols, *qi = qr + B * cols;
        for (int c = 0; c < cols; c += B)
        {
            for (int r = 0; r < rows; ++r)
                for (int i = 0; i < B; ++i) { pr[r * B + i] = xr[r * cols + c + i]; pi[r * B + i] = xi[r * cols + c + i]; }
            const bool swapped = stages (pr, pi, qr, qi, rows, B);
            const double *fr = swapped ? qr : pr, *fi = swapped ? qi : pi;
            for (int r = 0; r < rows; ++r)
                for (int i = 0; i < B; ++i)
                {
                    const size_t k = (size_t) r * (size_t) (c + i), hi = k >> 9, lo = k & 511;
                    const double wr = farRe[hi] * nearRe[lo] - farIm[hi] * nearIm[lo], wi = farRe[hi] * nearIm[lo] + farIm[hi] * nearRe[lo];
                    const double ur = fr[r * B + i], ui = fi[r * B + i];
                    yr[r * cols + c + i] = ur * wr - ui * wi;
                    yi[r * cols + c + i] = ur * wi + ui * wr;
                }
        }
        for (int r = 0; r < rows; r += B)
        {
            for (int c = 0; c < cols; ++c)
                for (int i = 0; i < B; ++i) { pr[c * B + i] = yr[(r + i) * cols + c]; pi[c * B + i] = yi[(r + i) * cols + c]; }
            const bool swapped = stages (pr, pi, qr, qi, cols, B);
            const double *fr = swapped ? qr : pr, *fi = swapped ? qi : pi;
            for (int c = 0; c < cols; ++c)
                for (int i = 0; i < B; ++i) { xr[c * rows + r + i] = fr[c * B + i]; xi[c * rows + r + i] = fi[c * B + i]; }
        }
        return false;
    }

    double twRe (int k) const { return k <= m ? rotRe[(size_t) k] : -rotRe[(size_t) (k - m)]; }
    double twIm (int k) const { return k <= m ? rotIm[(size_t) k] : -rotIm[(size_t) (k - m)]; }

    int n, m, rows = 1, cols = 1;
    std::vector<double> rotRe, rotIm, nearRe, nearIm, farRe, farIm;
};
}
