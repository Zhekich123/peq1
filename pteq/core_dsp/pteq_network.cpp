#include "pteq_network.h"

#include <complex>

#include <algorithm>
#include <cmath>
#include <vector>

#include "pteq_constants.h"
#include "simd2.h"

namespace pteq
{
namespace
{
    // iteration 20: fourth power of the flux (as a factor on z^2), bounded by the NL_z4 scale
    inline double k4Term (double z) noexcept
    {
        if constexpr (k::NL_k4 == 0.0)
            return 0.0;
        else if constexpr (k::NL_z4 > 0.0)
        {
            const double r = z / k::NL_z4, r2 = r * r;
            return k::NL_k4 * z * z / (1.0 + r2 * r2);
        }
        else
            return k::NL_k4 * z * z;
    }
} // namespace
namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kLn2 = 0.69314718055994530942;
    constexpr double kRmin = 1.0e-3; // pot "zero": WDF does not allow R = 0

    /** Pot taper: monotonic cubic interpolation (Fritsch–Carlson) over 11 nodes 0..1.
        An exact copy of pchip() from the fitting script fit_linear.py (private part). */
    double taper (double knob, const double (&y)[11]) noexcept
    {
        if (knob <= 0.0)
            return 0.0;
        constexpr int n = 10;
        constexpr double h = 1.0 / n;
        const double x = std::min (knob, 1.0);
        const int k = std::min (static_cast<int> (x / h), n - 1);
        auto slope = [&] (int i) { return (y[i + 1] - y[i]) / h; };
        auto deriv = [&] (int i)
        {
            if (i == 0)
                return slope (0);
            if (i == n)
                return slope (n - 1);
            const double d0 = slope (i - 1), d1 = slope (i);
            return d0 * d1 <= 0.0 ? 0.0 : 2.0 / (1.0 / d0 + 1.0 / d1);
        };
        const double t = (x - k * h) / h, t2 = t * t, t3 = t2 * t;
        return (2 * t3 - 3 * t2 + 1) * y[k] + (t3 - 2 * t2 + t) * h * deriv (k)
               + (-2 * t3 + 3 * t2) * y[k + 1] + (t3 - t2) * h * deriv (k + 1);
    }

    double atLeast (double r) noexcept { return std::max (r, kRmin); }
} // namespace

Network::Network() = default;


namespace
{
    // ---- the nonlinearity as functions of one variable (exact) — shared by the exact path and the tables (CPU load plan) ----
    constexpr double kZmax = 12.0;
    double fnXc (double x) noexcept { return kZmax * std::tanh (x / kZmax); }
    /** even part of the tube; V is the model version (2: its own t2, t4, te — iteration 69) */
    template <int V>
    double fnTubeEvenV (double x) noexcept
    {
        constexpr double t2 = V >= 2 ? k::V2_NL_t2 : k::NL_t[0], t4 = V >= 2 ? k::V2_NL_t4 : k::NL_t[2];
        constexpr const double (&te)[4] = V >= 2 ? k::V2_NL_te : k::NL_te;
        const double xc = fnXc (x), u = xc / k::NL_zs, u2 = u * u, u4 = u2 * u2;
        double even = k::NL_tabs * std::abs (xc) + k::NL_zs * (t2 * u2 + t4 * u4 + k::NL_t6 * u4 * u2);
        constexpr double ts[4] = { 0.5, 1.0, 2.0, 4.0 };
        for (int j = 0; j < 4; ++j)
            if (te[j] != 0.0)
            {
                const double au = std::abs (u / ts[j]);
                even += k::NL_zs * te[j] * ts[j] * (au + std::log1p (std::exp (-2.0 * au)) - kLn2);
            }
        return even;
    }
    /** modelVersion 8 (iteration 110): the even part of the tube is piecewise linear with step V8_NL_lerp_h and a node at 0. Piecewise minus smooth
        curve ≈ c2·h²·fr(1 − fr), c2 = f''(0)/2 (exact for the quadratic part): the |x| kink at zero gives a level-independent
        quiet H2; at amplitudes much larger than the step the addition is negligible (~1e−7). Version 8 has no |x| terms (NL_tabs, NL_tabs_hp). */
    constexpr double v8C2()
    {
        constexpr double ts[4] = { 0.5, 1.0, 2.0, 4.0 };
        double c = k::V2_NL_t2 / k::NL_zs;
        for (int j = 0; j < 4; ++j)
            c += k::V2_NL_te[j] / (2.0 * ts[j] * k::NL_zs);
        return c;
    }
    inline constexpr double kV8C2h2 = v8C2() * k::V8_NL_lerp_h * k::V8_NL_lerp_h, kV8InvH = 1.0 / k::V8_NL_lerp_h;
    inline double lerpEven8 (double xc) noexcept
    {
        const double g = xc * kV8InvH, fr = g - std::floor (g);
        return kV8C2h2 * fr * (1.0 - fr) - k::NL_tabs * std::abs (xc);
    }
    double fnTubeEven (double x) noexcept { return fnTubeEvenV<1> (x); }
    double fnTubeEven2 (double x) noexcept { return fnTubeEvenV<2> (x); }
    double fnTubeOdd (double x) noexcept
    {
        const double xc = fnXc (x), u = xc / k::NL_zs, u2 = u * u, u3 = u2 * u, u5 = u3 * u2;
        const double us = u / k::NL_t3s_us;
        return k::NL_zs * (k::NL_t[1] * u3 + k::NL_t[3] * u5 + k::NL_tx * u * std::abs (u) + k::NL_t3s * u3 / (1.0 + us * us));
    }
    /** limiter shape g(r) = r / (1 + |r|^p)^(1/p) */
    double fnClipG (double r) noexcept
    {
        if constexpr (k::CLIP_p == 16.0)
        {
            const double r2 = r * r, r4 = r2 * r2, r8 = r4 * r4;
            return r / std::sqrt (std::sqrt (std::sqrt (std::sqrt (1.0 + r8 * r8))));
        }
        else
            return r / std::pow (1.0 + std::pow (std::abs (r), k::CLIP_p), 1.0 / k::CLIP_p);
    }
    /** same, modelVersion 5 (iteration 85: harder knee) */
    double fnClipG5 (double r) noexcept
    {
        return r / std::pow (1.0 + std::pow (std::abs (r), k::V5_CLIP_p), 1.0 / k::V5_CLIP_p);
    }
    /** magnetisation curve without high orders (B) and the high orders (Hi): curve(z, hiw) = B(z) + hiw·Hi(z);
        V is the model version (4: the even part is the even part of a biased saturation instead of kq + me, iteration 80) */
    template <int V>
    double fnCurveBV (double z) noexcept
    {
        const double zs = k::NL_zsat, b = k::NL_bias;
        double fsat;
        if constexpr (k::NL_satp > 0.0)
        {
            constexpr double p = k::NL_satp;
            auto S = [] (double u) { return u / std::pow (1.0 + std::pow (std::abs (u), p), 1.0 / p); };
            const double u0 = b / zs;
            const double d0 = std::pow (1.0 + std::pow (std::abs (u0), p), -1.0 / p - 1.0);
            fsat = zs * (S ((z + b) / zs) - S (u0)) / d0;
        }
        else
        {
            const double sb = 1.0 / std::cosh (b / zs);
            fsat = zs * (std::tanh ((z + b) / zs) - std::tanh (b / zs)) / (sb * sb);
        }
        const double grow = k::NL_ke * z * z * z / (k::NL_ze * k::NL_ze + z * z);
        const double zq = z / k::NL_zq;
        double evenFlux = V >= 4 ? 0.0 : k::NL_kq * z * z / (1.0 + zq * zq);
        if constexpr (V >= 4)
        {
            constexpr double s = k::V4_NL_eb_s, b = k::V4_NL_eb_b;
            evenFlux = k::V4_NL_eb * 0.5 * s * (std::tanh ((z + b) / s) + std::tanh ((b - z) / s) - 2.0 * std::tanh (b / s));
        }
        double powers = 0.0;
        {
            const double r = z / k::NL_zb;
            double zn = z * z, rn = r * r;
            for (int n = 0; n < 5; ++n)
            {
                zn *= z;
                rn *= r;
                powers += (V >= 18 && n == 3 ? k::V18_NL_kf6 : k::NL_kf[n]) * zn / (1.0 + std::abs (rn)); // 18 — iteration 245
            }
        }
        double mix = 0.0;
        if constexpr (k::NL_mix)
            for (int j = 0; j < (int) (sizeof (k::NL_ms) / sizeof (k::NL_ms[0])); ++j)
            {
                const double s = k::NL_ms[j], um = z / s, au = std::abs (um);
                mix += k::NL_mo[j] * (s * std::tanh (um) - z)
                       + (V >= 4 ? 0.0 : k::NL_me[j] * s * (au + std::log1p (std::exp (-2.0 * au)) - kLn2));
            }
        constexpr double k2 = V >= 4 ? k::V4_NL_k2 : k::NL_k2;
        double six = 0.0;
        if constexpr (V >= 7) // iteration 109: a bounded z^6 cancels the H6 of the biased main curve below clipping
        {
            const double z3 = z * z * z, r = z / k::V7_NL_z6, r3 = r * r * r;
            six = (V >= 19 ? k::V19_NL_k6 : V >= 12 ? k::V12_NL_k6 : V >= 9 ? k::V9_NL_k6 : k::V7_NL_k6) * z3 * z3 / (1.0 + r3 * r3);
        }
        return k::NL_kc * (fsat - z) + (k2 + k4Term (z)) * z * z + grow + evenFlux + powers + mix + six;
    }
    double fnCurveB (double z) noexcept { return fnCurveBV<1> (z); }
    double fnCurveB4 (double z) noexcept { return fnCurveBV<4> (z); }
    double fnCurveB7 (double z) noexcept { return fnCurveBV<7> (z); }
    double fnCurveB9 (double z) noexcept { return fnCurveBV<9> (z); }
    double fnCurveB12 (double z) noexcept { return fnCurveBV<12> (z); }
    double fnCurveB18 (double z) noexcept { return fnCurveBV<18> (z); }
    double fnCurveB19 (double z) noexcept { return fnCurveBV<19> (z); }
    double fnCurveHi (double z) noexcept
    {
        double hi = 0.0;
        if constexpr (k::NL_ho[0] != 0.0 || k::NL_he[0] != 0.0)
            for (int j = 0; j < (int) (sizeof (k::NL_hs) / sizeof (k::NL_hs[0])); ++j)
            {
                const double s = k::NL_hs[j], u = z / s, au = std::abs (u), u2 = u * u;
                hi += k::NL_ho[j] * s * (std::tanh (u) - u / (1.0 + u2 / 3.0))
                      + k::NL_he[j] * s * (au + std::log1p (std::exp (-2.0 * au)) - kLn2 - std::log1p (0.5 * u2));
            }
        return hi;
    }
    double fnTanh (double x) noexcept { return std::tanh (x); }

    /** Table of a function of one variable: cubic Hermite interpolation (values and derivatives at the nodes, derivatives by a
        central difference of the exact function); outside [lo, hi] — the exact function. Built once, read-only afterwards. */
#if defined(_MSC_VER)
    #define PTEQ_INLINE __forceinline
    #define PTEQ_NOINLINE __declspec (noinline)
#else
    #define PTEQ_INLINE inline __attribute__ ((always_inline))
    #define PTEQ_NOINLINE __attribute__ ((noinline, cold))
#endif
    /** Cubic Hermite over the nodes (value and derivative), stored as a polynomial on each interval:
        p(s) = (a0 + s·a1) + s²·(a2 + s·a3) (Estrin's scheme: a shorter dependency chain), s ∈ [0, 1) — four coefficients in a row (two vector loads).
        The scalar and two-lane paths compute identically (byte-exact). */
    inline void hermiteCoefs (double y0, double d0, double y1, double d1, double* c) noexcept
    {
        c[0] = y0;
        c[1] = d0;
        c[2] = -3.0 * y0 - 2.0 * d0 + 3.0 * y1 - d1;
        c[3] = 2.0 * y0 + d0 - 2.0 * y1 + d1;
    }
    struct Table
    {
        double (*f) (double) noexcept = nullptr;
        double lo = 0, hi = 0, invH = 0, h = 0;
        int nInt = 0;            // intervals
        std::vector<double> cf; // per interval: a0..a3
        void build (double (*fn) (double) noexcept, double a, double b, int n)
        {
            f = fn;
            lo = a;
            hi = b;
            h = (b - a) / (n - 1);
            invH = 1.0 / h;
            nInt = n - 1;
            std::vector<double> y ((size_t) n), d ((size_t) n);
            const double e = h * 1e-3;
            for (int i = 0; i < n; ++i)
            {
                const double x = a + i * h;
                y[(size_t) i] = fn (x);
                d[(size_t) i] = (fn (x + e) - fn (x - e)) / (2.0 * e) * h; // derivative with respect to the normalised variable
            }
            cf.resize ((size_t) nInt * 4);
            for (int i = 0; i < nInt; ++i)
                hermiteCoefs (y[(size_t) i], d[(size_t) i], y[(size_t) i + 1], d[(size_t) i + 1], cf.data() + (size_t) i * 4);
        }
        double operator() (double x) const noexcept
        {
            if (! (x > lo && x < hi))
                return f (x);
            const double t = (x - lo) * invH;
            const int i = std::min (static_cast<int> (t), nInt - 1);
            const double s = t - i, s2 = s * s;
            const double* c = cf.data() + (size_t) i * 4;
            return (c[0] + s * c[1]) + s2 * (c[2] + s * c[3]);
        }
        PTEQ_NOINLINE simd::D2 eval2Slow (double xl, double xr) const noexcept { return simd::set2 ((*this) (xl), (*this) (xr)); }
        /** same for two lanes at once (byte-exact with operator() for each) */
        PTEQ_INLINE simd::D2 eval2 (simd::D2 x) const noexcept
        {
            using namespace simd;
            const double xl = lane (x, 0), xr = lane (x, 1);
            if (! (xl > lo && xl < hi) || ! (xr > lo && xr < hi)) [[unlikely]]
                return eval2Slow (xl, xr);
            const D2 t = (x - set1 (lo)) * set1 (invH);
            const int il = std::min (static_cast<int> (lane (t, 0)), nInt - 1), ir = std::min (static_cast<int> (lane (t, 1)), nInt - 1);
            const D2 s = t - set2 (il, ir), s2 = s * s;
            const double *cl = cf.data() + (size_t) il * 4, *cr = cf.data() + (size_t) ir * 4;
            const D2 l01 = load (cl), l23 = load (cl + 2), r01 = load (cr), r23 = load (cr + 2);
            return (zipLo (l01, r01) + s * zipHi (l01, r01)) + s2 * (zipLo (l23, r23) + s * zipHi (l23, r23));
        }
    };
    // even/odd parts of the curve: curve(±z) = (Bo ± ...) — one table for 4 functions (one index computation)
    double fnBo (double z) noexcept { return 0.5 * (fnCurveB (z) - fnCurveB (-z)); }
    double fnBe (double z) noexcept { return 0.5 * (fnCurveB (z) + fnCurveB (-z)); }
    double fnBo4 (double z) noexcept { return 0.5 * (fnCurveB4 (z) - fnCurveB4 (-z)); }
    double fnBe4 (double z) noexcept { return 0.5 * (fnCurveB4 (z) + fnCurveB4 (-z)); }
    double fnBo7 (double z) noexcept { return 0.5 * (fnCurveB7 (z) - fnCurveB7 (-z)); }
    double fnBe7 (double z) noexcept { return 0.5 * (fnCurveB7 (z) + fnCurveB7 (-z)); }
    double fnBo9 (double z) noexcept { return 0.5 * (fnCurveB9 (z) - fnCurveB9 (-z)); }
    double fnBe9 (double z) noexcept { return 0.5 * (fnCurveB9 (z) + fnCurveB9 (-z)); }
    double fnBo12 (double z) noexcept { return 0.5 * (fnCurveB12 (z) - fnCurveB12 (-z)); }
    double fnBe12 (double z) noexcept { return 0.5 * (fnCurveB12 (z) + fnCurveB12 (-z)); }
    double fnBo18 (double z) noexcept { return 0.5 * (fnCurveB18 (z) - fnCurveB18 (-z)); }
    double fnBe18 (double z) noexcept { return 0.5 * (fnCurveB18 (z) + fnCurveB18 (-z)); }
    double fnBo19 (double z) noexcept { return 0.5 * (fnCurveB19 (z) - fnCurveB19 (-z)); }
    double fnBe19 (double z) noexcept { return 0.5 * (fnCurveB19 (z) + fnCurveB19 (-z)); }
    double fnHo (double z) noexcept { return 0.5 * (fnCurveHi (z) - fnCurveHi (-z)); }
    double fnHe (double z) noexcept { return 0.5 * (fnCurveHi (z) + fnCurveHi (-z)); }

    /** Table of K functions of one argument (one index computation for all): K × (a0..a3) per interval. */
    template <int K>
    struct TableN
    {
        using Fn = double (*) (double) noexcept;
        Fn f[K] {};
        double lo = 0, hi = 0, invH = 0;
        int nInt = 0;
        std::vector<double> cf;
        void build (const Fn (&fn)[K], double a, double b, int n)
        {
            for (int j = 0; j < K; ++j)
                f[j] = fn[j];
            lo = a;
            hi = b;
            nInt = n - 1;
            const double h = (b - a) / (n - 1), e = h * 1e-3;
            invH = 1.0 / h;
            std::vector<double> y ((size_t) n), d ((size_t) n);
            cf.resize ((size_t) nInt * 4 * K);
            for (int j = 0; j < K; ++j)
            {
                for (int i = 0; i < n; ++i)
                {
                    const double x = a + i * h;
                    y[(size_t) i] = fn[j] (x);
                    d[(size_t) i] = (fn[j] (x + e) - fn[j] (x - e)) / (2.0 * e) * h;
                }
                for (int i = 0; i < nInt; ++i)
                    hermiteCoefs (y[(size_t) i], d[(size_t) i], y[(size_t) i + 1], d[(size_t) i + 1],
                                  cf.data() + (size_t) (i * K + j) * 4);
            }
        }
        void operator() (double x, double* out) const noexcept
        {
            if (! (x > lo && x < hi))
            {
                for (int j = 0; j < K; ++j)
                    out[j] = f[j] (x);
                return;
            }
            const double t = (x - lo) * invH;
            const int i = std::min (static_cast<int> (t), nInt - 1);
            const double s = t - i, s2 = s * s;
            const double* c = cf.data() + (size_t) i * 4 * K;
            for (int j = 0; j < K; ++j, c += 4)
                out[j] = (c[0] + s * c[1]) + s2 * (c[2] + s * c[3]);
        }
        PTEQ_NOINLINE void eval2Slow (double xl, double xr, simd::D2* out) const noexcept
        {
            double a[K], b[K];
            (*this) (xl, a);
            (*this) (xr, b);
            for (int j = 0; j < K; ++j)
                out[j] = simd::set2 (a[j], b[j]);
        }
        /** same for two lanes at once (byte-exact with operator() for each) */
        PTEQ_INLINE void eval2 (simd::D2 x, simd::D2* out) const noexcept
        {
            using namespace simd;
            const double xl = lane (x, 0), xr = lane (x, 1);
            if (! (xl > lo && xl < hi) || ! (xr > lo && xr < hi)) [[unlikely]]
                return eval2Slow (xl, xr, out);
            const D2 t = (x - set1 (lo)) * set1 (invH);
            const int il = std::min (static_cast<int> (lane (t, 0)), nInt - 1), ir = std::min (static_cast<int> (lane (t, 1)), nInt - 1);
            const D2 s = t - set2 (il, ir), s2 = s * s;
            const double* cl = cf.data() + (size_t) il * 4 * K;
            const double* cr = cf.data() + (size_t) ir * 4 * K;
            for (int j = 0; j < K; ++j, cl += 4, cr += 4)
            {
                const D2 l01 = load (cl), l23 = load (cl + 2), r01 = load (cr), r23 = load (cr + 2);
                out[j] = (zipLo (l01, r01) + s * zipHi (l01, r01)) + s2 * (zipLo (l23, r23) + s * zipHi (l23, r23));
            }
        }
    };

    struct Tables
    {
        Table clipG, tanh;
        Table clipG5; // modelVersion 5
        TableN<3> tube;  // xc, even and odd parts of the tube (modelVersion 1)
        TableN<3> tube2; // same, modelVersion 2
        TableN<4> curve; // Bo, Be, Ho, He
        TableN<4> curve4; // same, modelVersion 4
        TableN<4> curve7; // same, modelVersion 7
        TableN<4> curve9; // same, modelVersion 9
        TableN<4> curve12; // same, modelVersion 12
        TableN<4> curve18; // same, modelVersion 18
        TableN<4> curve19; // same, modelVersion 19
        Tables()
        {
            // ranges are powers of two with 2^k + 1 nodes: the step is exactly representable and 0 is an exact node (error ~ x² near zero, silence
            // stays silence, small signals stay linear)
            constexpr int n = (1 << 15) + 1;
            clipG.build (fnClipG, -4.0, 4.0, n);
            clipG5.build (fnClipG5, -4.0, 4.0, n);
            tanh.build (fnTanh, -8.0, 8.0, (1 << 13) + 1);
            const TableN<3>::Fn ft[3] = { fnXc, fnTubeEven, fnTubeOdd };
            tube.build (ft, -64.0, 64.0, n);
            const TableN<3>::Fn ft2[3] = { fnXc, fnTubeEven2, fnTubeOdd };
            tube2.build (ft2, -64.0, 64.0, n);
            const TableN<4>::Fn fc[4] = { fnBo, fnBe, fnHo, fnHe };
            curve.build (fc, -4.0, 4.0, n);
            const TableN<4>::Fn fc4[4] = { fnBo4, fnBe4, fnHo, fnHe };
            curve4.build (fc4, -4.0, 4.0, n);
            const TableN<4>::Fn fc7[4] = { fnBo7, fnBe7, fnHo, fnHe };
            curve7.build (fc7, -4.0, 4.0, n);
            const TableN<4>::Fn fc9[4] = { fnBo9, fnBe9, fnHo, fnHe };
            curve9.build (fc9, -4.0, 4.0, n);
            const TableN<4>::Fn fc12[4] = { fnBo12, fnBe12, fnHo, fnHe };
            curve12.build (fc12, -4.0, 4.0, n);
            const TableN<4>::Fn fc18[4] = { fnBo18, fnBe18, fnHo, fnHe };
            curve18.build (fc18, -4.0, 4.0, n);
            const TableN<4>::Fn fc19[4] = { fnBo19, fnBe19, fnHo, fnHe };
            curve19.build (fc19, -4.0, 4.0, n);
        }
    };
    /** shared by all instances; first initialised from prepare() (not on the audio thread) */
    const Tables& tables()
    {
        static const Tables t;
        return t;
    }
} // namespace

double Network::nonlinear (double x) noexcept
{
    return exactNl ? nonlinearT<true> (x) : nonlinearT<false> (x);
}

/** multiplier of the curve's even part from a slow envelope: v1/v2 — from z^2 (iteration 22), v3 — from (xt/10)^2 (iteration 73) */
double Network::geFactor (double z, double xt) noexcept
{
    if (modelVersion >= 3)
        return 1.0 + k::V3_NL_ge * nlGeEnv3.process (xt * xt * 0.01);
    const double e = nlGeEnv.process (z * z);
    const double w = k::NL_ges > 0.0 ? e / (1.0 + e / k::NL_ges) : e;
    return 1.0 + k::NL_ge * w;
}

template <bool Exact>
double Network::nonlinearT (double x) noexcept
{
    // Exact — exact functions (reference, tests); otherwise the tables() (difference ≤ −100 dB, CPU load plan)
    const Tables& T = tables();
    const bool v5 = modelVersion >= 5;
    auto G = [&T, v5] (double r) { return Exact ? (v5 ? fnClipG5 (r) : fnClipG (r)) : (v5 ? T.clipG5 : T.clipG) (r); };
    auto Th = [&T] (double v) { return Exact ? std::tanh (v) : T.tanh (v); };
    auto clipT = [&G] (double yy, double m) { const double L = (yy >= 0.0 ? k::CLIP_Lp : k::CLIP_Ln) * m; return L * G (yy / L); };
    // tube: memoryless polynomial; the soft input limit is far beyond the measured range (+21 dBFS)
    double tv[3];
    if constexpr (Exact)
    {
        tv[0] = fnXc (x);
        tv[1] = modelVersion >= 2 ? fnTubeEven2 (x) : fnTubeEven (x);
        tv[2] = fnTubeOdd (x);
    }
    else
        (modelVersion >= 2 ? T.tube2 : T.tube) (x, tv);
    const double xc = tv[0], odd = tv[2];
    const bool v8 = modelVersion >= 8;
    const double even = v8 ? tv[1] + lerpEven8 (xc) : tv[1];
    const double absHp = nlAbsHp.process (std::abs (xc));
    double y = x + nlDc.process (even) + odd + (v8 ? 0.0 : k::NL_tabs_hp * absHp);
    // iteration 6: limiting in the tube, before the output transformer; the flux is computed from the clipped signal
    double xt = x;
    double clipState = 0.0; // iteration 9: signed clipping flag, tanh(excess over the knee / ez)
    double mGate = 1.0;     // iteration 29: window expansion state (output stage bias) — for the curve
    if constexpr (k::CLIP_on)
    {
        double m = 1.0;
        if constexpr (k::CLIP_kw > 0.0)
        {
            // iteration 8: the window expands under a long loud signal (envelope of |clip(y)|/Lp, attack/release)
            const double d = clipT (std::abs (y), 1.0) / k::CLIP_Lp; // as in sim_clone.clip_widen: both polarities relative to Lp
            if constexpr (k::CLIP_pre)
            {
                // iteration 28: the clipping level is smoothed over ~ one period, the threshold comes BEFORE the envelope
                clipPre += clipGp * (d - clipPre);
                const double s = clipKw * std::max (clipPre - clipE0, 0.0);
                clipEnv = s + (s > clipEnv ? clipGa : clipGr) * (clipEnv - s);
                m = 1.0 + clipEnv / (1.0 + clipEnv * clipMcInv); // iteration 140: saturation (with clipMcInv = 0 exactly as before)
                if (modelVersion >= 16)
                    m = 1.0 + (m - 1.0) * clipGate.push (y); // iteration 236: continuous clipping gate
            }
            else
            {
                clipEnv = d + (d > clipEnv ? clipGa : clipGr) * (clipEnv - d);
                const double e = clipKw * std::max (clipEnv - clipE0, 0.0);
                m = 1.0 + e / (1.0 + e * clipMcInv);
            }
        }
        // iteration 31: per-half cathode charge — narrows the window of its half
        double win = 1.0;
        if constexpr (k::CLIP_sph)
        {
            const double Ls = y >= 0.0 ? k::CLIP_Lp : k::CLIP_Ln;
            double zs = sagFlux.process (y) * (50.0 / k::NL_fa);
            zs -= sagFluxSlow.process (zs);
            const double ys = sagLpOn && ! sagLpRect ? sagLp.process (y) : y; // modelVersion 6: charge from the smoothed signal
            const double cur = std::clamp (ys / Ls, -1.0, 1.0) + k::CLIP_sz * zs / k::CLIP_Lp;
            double dP = sagK * std::max (cur - sagS0, 0.0);
            double dN = sagK * std::max (-cur - sagS0, 0.0);
            if (sagLpRect) // lab: LPF after rectification
            {
                dP = sagLp.process (dP);
                dN = sagLpN.process (dN);
            }
            sagP = dP + (dP > sagP ? sagGa : sagGr) * (sagP - dP);
            sagN = dN + (dN > sagN ? sagGa : sagGr) * (sagN - dN);
            win = 1.0 - k::CLIP_smax * Th ((y >= 0.0 ? sagP : sagN) / k::CLIP_smax);
        }
        const double yc0 = clipT (y, win);
        double ycShape = yc0;
        if constexpr (k::CLIP_p1 > 0.0)
        {
            const double w = std::clamp (k::CLIP_pw0 + k::CLIP_kpw * (m - 1.0), 0.0, 1.0);
            if (w > 0.0)
            {
                const double L = y >= 0.0 ? k::CLIP_Lp : k::CLIP_Ln;
                const double r = y / L;
                const double soft = L * r / std::pow (1.0 + std::pow (std::abs (r), k::CLIP_p1), 1.0 / k::CLIP_p1);
                ycShape = (1.0 - w) * yc0 + w * soft;
            }
        }
        if constexpr (k::CLIP_sp != 0.0 || k::CLIP_sn != 0.0) // iteration 30: slope after the knee
            ycShape += (y >= 0.0 ? k::CLIP_sp : k::CLIP_sn) * (y - yc0);
        mGate = m;
        const double yc = k::CLIP_scale ? m * ycShape : clipT (y, m);
        if constexpr (k::CLIP_kz != 0.0)
        {
            const double L = y >= 0.0 ? k::CLIP_Lp : k::CLIP_Ln;
            if constexpr (k::CLIP_zformY)
                clipState = yc0 / (L * win);
            else
                clipState = Th ((y - yc0) / (L * k::CLIP_ez));
            if constexpr (k::CLIP_kzm)
            {
                if constexpr (k::CLIP_mz > 0.0)
                    clipState *= k::CLIP_mz * Th ((m - 1.0) / k::CLIP_mz);
                else
                    clipState *= m - 1.0;
            }
        }
        xt = x + (yc - y);
        y = yc;
    }
    // transformer: flux saturation with bias, output ~ derivative of the flux
    const double z = nlFlux.process (xt) * fluxScale;
    const bool v4 = modelVersion >= 4, v7 = modelVersion >= 7, v9 = modelVersion >= 9, v12 = modelVersion >= 12, v18 = modelVersion >= 18, v19 = modelVersion >= 19;
    auto curve = [v4, v7, v9, v12, v18, v19] (double zz, double hiw)
    { return (v19 ? fnCurveB19 (zz) : v18 ? fnCurveB18 (zz) : v12 ? fnCurveB12 (zz) : v9 ? fnCurveB9 (zz) : v7 ? fnCurveB7 (zz) : v4 ? fnCurveB4 (zz) : fnCurveB (zz)) + hiw * fnCurveHi (zz); };
    // iteration 21: square of the flux weighted by a slow z^2 envelope (H2 only)
    double k2w = 0.0;
    if constexpr (k::NL_k2e != 0.0)
    {
        const double e = nlK2Env.process (z * z);
        k2w = k::NL_k2e * (k::NL_k2s > 0.0 ? e / (1.0 + e / k::NL_k2s) : e) * z * z;
    }
    const double hiw = k::NL_hg > 0.0 ? 1.0 - Th (std::max (mGate - 1.0, 0.0) / k::NL_hg) : 1.0;
    // modelVersion 15 (iteration 219c): the odd part of the curve is attenuated at large flux — only on short hits
    double oddW = 1.0;
    if (modelVersion >= 15)
    {
        const double t = std::min (std::max ((std::abs (z) - k::V15_NL_hoz0) / (k::V15_NL_hoz1 - k::V15_NL_hoz0), 0.0), 1.0);
        const double g = std::min (std::max (1.0 - (mGate - 1.0) / k::V15_NL_hom, 0.0), 1.0);
        oddW = 1.0 - k::V15_NL_hoc * (t * t * (3.0 - 2.0 * t)) * g;
    }
    double h;
    if constexpr (Exact)
    {
        h = curve (z, hiw) + k2w;
        if constexpr (k::NL_ge != 0.0)
        {
            // iteration 22: the even part of the curve is scaled by a slow z^2 envelope (v3 — by (xt/10)^2)
            const double hn = curve (-z, hiw) + k2w;
            h = 0.5 * (h - hn) * oddW + 0.5 * (h + hn) * geFactor (z, xt);
        }
    }
    else
    {
        // same via even/odd parts: h = (Bo + hiw·Ho) + (Be + hiw·He + k2w)·(1 + ge·w)
        double cv[4];
        (modelVersion >= 19 ? T.curve19 : modelVersion >= 18 ? T.curve18 : modelVersion >= 12 ? T.curve12 : modelVersion >= 9 ? T.curve9 : v7 ? T.curve7 : v4 ? T.curve4 : T.curve) (z, cv);
        const double odd2 = (cv[0] + hiw * cv[2]) * oddW, even2 = cv[1] + hiw * cv[3] + k2w;
        if constexpr (k::NL_ge != 0.0)
            h = odd2 + even2 * geFactor (z, xt);
        else
            h = odd2 + even2;
    }
    y += nlDeriv.process (h);
    // iteration 9: during clipping the magnetising current (~ flux) flows through a different source impedance
    if constexpr (k::CLIP_kz != 0.0)
        y += clipKz * (z - nlFluxSlow.process (z)) * clipState;
    return y;
}

void Network::designPost (double referenceRate, double refDelay) noexcept
{
    // target: response of the output LPF (matched at 10 kHz) and the Thiran delay at the reference rate, shifted by postCenter
    const int factor = std::max (1, static_cast<int> (std::lround (fs / 48000.0)));
    postCenter = 4 * factor;                     // +4 host samples (at 48 kHz): the latency stays an integer
    postLen = std::min (2 * postCenter, kPostMax);
    Biquad ref;
    const double w = 2.0 * kPi * k::fl;
    ref.design (0.0, 0.0, 1.0, 1.0 / (w * w), 1.0 / (w * k::ql), 1.0, referenceRate, 10000.0);
    FracDelay fd;
    fd.design (refDelay);
    auto target = [&] (double f, double& re, double& im)
    {
        const double wr = 2.0 * kPi * f / referenceRate;
        const std::complex<double> z1 = std::polar (1.0, -wr), z2 = z1 * z1;
        std::complex<double> H = (ref.b0 + ref.b1 * z1 + ref.b2 * z2) / (1.0 + ref.a1 * z1 + ref.a2 * z2);
        H *= std::pow (z1, static_cast<double> (fd.n)) * (fd.a + z1) / (1.0 + fd.a * z1);
        H *= std::polar (1.0, -2.0 * kPi * f * postCenter / fs);
        re = H.real();
        im = H.imag();
    };
    // least-squares normal equations: 0–22 kHz band with weight 1, above that up to fs/2 with weight 1e-3 (the same reference response)
    double A[kPostMax][kPostMax] {}, b[kPostMax] {};
    const int M = postLen;
    auto addPoint = [&] (double f, double wgt)
    {
        double tr, ti;
        target (f, tr, ti);
        double cr[kPostMax], ci[kPostMax];
        for (int k = 0; k < M; ++k)
        {
            cr[k] = std::cos (2.0 * kPi * f * k / fs);
            ci[k] = -std::sin (2.0 * kPi * f * k / fs);
        }
        const double w2 = wgt * wgt;
        for (int i = 0; i < M; ++i)
        {
            b[i] += w2 * (cr[i] * tr + ci[i] * ti);
            for (int j = 0; j < M; ++j)
                A[i][j] += w2 * (cr[i] * cr[j] + ci[i] * ci[j]);
        }
    };
    const double band = std::min (22000.0, 0.45 * fs);
    for (int i = 0; i <= 800; ++i)
        addPoint (band * i / 800.0, 1.0);
    for (int i = 1; i <= 200; ++i)
        addPoint (band + (0.5 * fs - band) * i / 200.0, 1e-3);
    // Gaussian elimination with partial pivoting
    for (int col = 0; col < M; ++col)
    {
        int piv = col;
        for (int r = col + 1; r < M; ++r)
            if (std::abs (A[r][col]) > std::abs (A[piv][col]))
                piv = r;
        for (int j = 0; j < M; ++j)
            std::swap (A[col][j], A[piv][j]);
        std::swap (b[col], b[piv]);
        for (int r = col + 1; r < M; ++r)
        {
            const double m = A[r][col] / A[col][col];
            for (int j = col; j < M; ++j)
                A[r][j] -= m * A[col][j];
            b[r] -= m * b[col];
        }
    }
    for (int i = M - 1; i >= 0; --i)
    {
        double sum = b[i];
        for (int j = i + 1; j < M; ++j)
            sum -= A[i][j] * postH[j];
        postH[i] = sum / A[i][i];
    }
}


void Network::initStereoNl (StereoNl& st) const noexcept
{
    auto cp = [] (StereoNl::Pole& p, const OnePole& f)
    {
        p = {};
        p.b0 = f.b0;
        p.b1 = f.b1;
        p.a1 = f.a1;
    };
    cp (st.dc, nlDc);
    cp (st.absHp, nlAbsHp);
    cp (st.flux, nlFlux);
    st.fluxScale = fluxScale;
    st.modelVersion = modelVersion;
    cp (st.fluxSlow, nlFluxSlow);
    cp (st.k2Env, nlK2Env);
    cp (st.geEnv, nlGeEnv);
    cp (st.geEnv3, nlGeEnv3);
    cp (st.sagFlux, sagFlux);
    cp (st.sagFluxSlow, sagFluxSlow);
    cp (st.deriv, nlDeriv);
    for (int i = 0; i < 2; ++i)
    {
        st.clipEnv[i] = st.clipPre[i] = st.sagP[i] = st.sagN[i] = 0.0;
        st.gate[i] = clipGate;
        st.gate[i].reset();
    }
    st.clipGa = clipGa;
    st.clipGr = clipGr;
    st.clipGp = clipGp;
    st.sagGa = sagGa;
    st.sagGr = sagGr;
    syncStereoNl (st);
    for (int i = 0; i < 2; ++i)
        st.sagLp.z1[i] = st.sagLp.z2[i] = 0.0;
    st.on = nlEnabled;
}

void Network::syncStereoNl (StereoNl& st) const noexcept
{
    st.modelVersion = modelVersion;
    st.dc.b0 = nlDc.b0; // modelVersion 9: a different HPF frequency for the even part (the state is kept)
    st.dc.b1 = nlDc.b1;
    st.dc.a1 = nlDc.a1;
    st.clipGa = clipGa;
    st.clipGr = clipGr; // modelVersion 15: the window release depends on the version
    st.clipGp = clipGp;
    st.sagGa = sagGa;
    st.clipKw = clipKw;
    st.clipE0 = clipE0;
    st.clipMcInv = clipMcInv;
    st.clipKz = clipKz;
    st.sagK = sagK;
    st.sagS0 = sagS0;
    st.sagLpOn = sagLpOn;
    st.sagLp.b0 = sagLp.b0;
    st.sagLp.b1 = sagLp.b1;
    st.sagLp.b2 = sagLp.b2;
    st.sagLp.a1 = sagLp.a1;
    st.sagLp.a2 = sagLp.a2;
}

PTEQ_INLINE void Network::stereoNlA (StereoNl& st, double l, double r, NlMid& o) noexcept
{
    // literally the table path nonlinearT<false>, for two channels at once (same order of operations)
    using namespace simd;
    const Tables& T = tables();
    auto pole = [] (StereoNl::Pole& p, D2 x)
    {
        const D2 y = set1 (p.b0) * x + set1 (p.b1) * load (p.x1) - set1 (p.a1) * load (p.y1);
        store (p.x1, x);
        store (p.y1, y);
        return y;
    };
    const Table& clipTab = st.modelVersion >= 5 ? T.clipG5 : T.clipG;
    auto G = [&clipTab] (D2 v) { return clipTab.eval2 (v); };
    auto Th = [&T] (D2 v) { return T.tanh.eval2 (v); };
    const D2 zero = set1 (0.0), one = set1 (1.0);
    auto clipT = [&G, zero] (D2 yy, D2 m)
    {
        const D2 L = select (yy >= zero, set1 (k::CLIP_Lp), set1 (k::CLIP_Ln)) * m;
        return L * G (yy / L);
    };
    const D2 x = set2 (l, r);
    D2 tv[3];
    (st.modelVersion >= 2 ? T.tube2 : T.tube).eval2 (x, tv);
    const D2 xc = tv[0], odd = tv[2];
    const D2 even = st.modelVersion >= 8 ? tv[1] + set2 (lerpEven8 (lane (xc, 0)), lerpEven8 (lane (xc, 1))) : tv[1];
    const D2 absHp = pole (st.absHp, abs (xc));
    D2 y = x + pole (st.dc, even) + odd + set1 (st.modelVersion >= 8 ? 0.0 : k::NL_tabs_hp) * absHp;
    D2 xt = x;
    D2 clipState = zero;
    D2 mGate = one;
    if constexpr (k::CLIP_on)
    {
        static_assert (k::CLIP_kw > 0.0 && k::CLIP_pre && k::CLIP_sph && ! (k::CLIP_p1 > 0.0) && k::CLIP_scale
                           && k::CLIP_zformY && k::CLIP_kzm && k::CLIP_mz > 0.0,
                       "the stereo nonlinearity reproduces only the enabled branches — update processStereoNl");
        const D2 d = clipT (abs (y), one) / set1 (k::CLIP_Lp);
        D2 clipPre = load (st.clipPre), clipEnv = load (st.clipEnv);
        clipPre = clipPre + set1 (st.clipGp) * (d - clipPre);
        const D2 s = set1 (st.clipKw) * max (clipPre - set1 (st.clipE0), zero);
        clipEnv = s + select (s > clipEnv, set1 (st.clipGa), set1 (st.clipGr)) * (clipEnv - s);
        store (st.clipPre, clipPre);
        store (st.clipEnv, clipEnv);
        D2 m = one + clipEnv / (one + clipEnv * set1 (st.clipMcInv));
        if (st.modelVersion >= 16)
            m = one + (m - one) * set2 (st.gate[0].push (lane (y, 0)), st.gate[1].push (lane (y, 1)));
        const auto pos = y >= zero;
        const D2 Ls = select (pos, set1 (k::CLIP_Lp), set1 (k::CLIP_Ln));
        D2 zs = pole (st.sagFlux, y) * set1 (50.0 / k::NL_fa);
        zs = zs - pole (st.sagFluxSlow, zs);
        D2 ys = y;
        if (st.sagLpOn)
        {
            auto& q = st.sagLp;
            const D2 z1 = load (q.z1), z2 = load (q.z2);
            ys = set1 (q.b0) * y + z1;
            store (q.z1, set1 (q.b1) * y - set1 (q.a1) * ys + z2);
            store (q.z2, set1 (q.b2) * y - set1 (q.a2) * ys);
        }
        const D2 cur = clamp (ys / Ls, set1 (-1.0), one) + set1 (k::CLIP_sz) * zs / set1 (k::CLIP_Lp);
        const D2 dP = set1 (st.sagK) * max (cur - set1 (st.sagS0), zero);
        const D2 dN = set1 (st.sagK) * max (-cur - set1 (st.sagS0), zero);
        D2 sagP = load (st.sagP), sagN = load (st.sagN);
        sagP = dP + select (dP > sagP, set1 (st.sagGa), set1 (st.sagGr)) * (sagP - dP);
        sagN = dN + select (dN > sagN, set1 (st.sagGa), set1 (st.sagGr)) * (sagN - dN);
        store (st.sagP, sagP);
        store (st.sagN, sagN);
        const D2 win = one - set1 (k::CLIP_smax) * Th (select (pos, sagP, sagN) / set1 (k::CLIP_smax));
        const D2 yc0 = clipT (y, win);
        D2 ycShape = yc0;
        if constexpr (k::CLIP_sp != 0.0 || k::CLIP_sn != 0.0)
            ycShape = ycShape + select (pos, set1 (k::CLIP_sp), set1 (k::CLIP_sn)) * (y - yc0);
        mGate = m;
        const D2 yc = m * ycShape;
        if constexpr (k::CLIP_kz != 0.0)
        {
            const D2 L = select (pos, set1 (k::CLIP_Lp), set1 (k::CLIP_Ln));
            clipState = yc0 / (L * win);
            clipState = clipState * (set1 (k::CLIP_mz) * Th ((m - one) / set1 (k::CLIP_mz)));
        }
        xt = x + (yc - y);
        y = yc;
    }
    store (o.y, y);
    store (o.xt, xt);
    store (o.m, mGate);
    store (o.cs, clipState);
}

PTEQ_INLINE void Network::stereoNlB (StereoNl& st, const NlMid& o, double& l, double& r) noexcept
{
    // literally the table path nonlinearT<false>, for two channels at once (same order of operations)
    using namespace simd;
    const Tables& T = tables();
    auto pole = [] (StereoNl::Pole& p, D2 x)
    {
        const D2 y = set1 (p.b0) * x + set1 (p.b1) * load (p.x1) - set1 (p.a1) * load (p.y1);
        store (p.x1, x);
        store (p.y1, y);
        return y;
    };
    auto Th = [&T] (D2 v) { return T.tanh.eval2 (v); };
    const D2 zero = set1 (0.0), one = set1 (1.0);
    D2 y = load (o.y);
    const D2 xt = load (o.xt), mGate = load (o.m), clipState = load (o.cs);
    (void) zero; (void) one;
    const D2 z = pole (st.flux, xt) * set1 (st.fluxScale);
    static_assert (k::NL_k2e == 0.0, "stereo nonlinearity: the k2e term is not ported");
    const D2 k2w = zero;
    const D2 hiw = k::NL_hg > 0.0 ? one - Th (max (mGate - one, zero) / set1 (k::NL_hg)) : one;
    D2 cv[4];
    (st.modelVersion >= 19 ? T.curve19 : st.modelVersion >= 18 ? T.curve18 : st.modelVersion >= 12 ? T.curve12 : st.modelVersion >= 9 ? T.curve9 : st.modelVersion >= 7 ? T.curve7 : st.modelVersion >= 4 ? T.curve4 : T.curve).eval2 (z, cv);
    D2 oddW = one;
    if (st.modelVersion >= 15) // iteration 219c — as in nonlinear()
    {
        const D2 t = min (max ((abs (z) - set1 (k::V15_NL_hoz0)) / set1 (k::V15_NL_hoz1 - k::V15_NL_hoz0), zero), one);
        const D2 g = min (max (one - (mGate - one) / set1 (k::V15_NL_hom), zero), one);
        oddW = one - set1 (k::V15_NL_hoc) * (t * t * (set1 (3.0) - set1 (2.0) * t)) * g;
    }
    const D2 odd2 = (cv[0] + hiw * cv[2]) * oddW;
    const D2 even2 = cv[1] + hiw * cv[3] + k2w;
    D2 h;
    if constexpr (k::NL_ge != 0.0)
    {
        if (st.modelVersion >= 3) // iteration 73: envelope from the signal amplitude
        {
            const D2 e = pole (st.geEnv3, xt * xt * set1 (0.01));
            h = odd2 + even2 * (one + set1 (k::V3_NL_ge) * e);
        }
        else
        {
            const D2 e = pole (st.geEnv, z * z);
            const D2 w = k::NL_ges > 0.0 ? e / (one + e / set1 (k::NL_ges)) : e;
            h = odd2 + even2 * (one + set1 (k::NL_ge) * w);
        }
    }
    else
        h = odd2 + even2;
    y = y + pole (st.deriv, h);
    if constexpr (k::CLIP_kz != 0.0)
        y = y + set1 (st.clipKz) * (z - pole (st.fluxSlow, z)) * clipState;
    l = lane (y, 0);
    r = lane (y, 1);
}

PTEQ_INLINE void Network::stereoNlImpl (StereoNl& st, double& l, double& r) noexcept
{
    NlMid o;
    stereoNlA (st, l, r, o);
    stereoNlB (st, o, l, r);
}

PTEQ_INLINE void Network::inStereoImpl (Network& a, Network& b, StereoLin& st, double& l, double& r) noexcept
{
    // literally processIn() in Live mode for a pair of channels (same order of operations)
    using namespace simd;
    D2 x = set2 (l, r);
    {
        const int L = a.preLen;
        st.prePos = (st.prePos == 0 ? L : st.prePos) - 1;
        store (st.preHist[st.prePos], x);
        store (st.preHist[st.prePos + L], x);
        const double (*v)[2] = st.preHist + st.prePos;
        D2 a0 = set1 (0.0), a1 = set1 (0.0);
        for (int k = 0; k + 1 < L; k += 2)
        {
            a0 = a0 + set1 (a.preH[k]) * load (v[k]);
            a1 = a1 + set1 (a.preH[k + 1]) * load (v[k + 1]);
        }
        x = a0 + a1;
    }
    if (! a.enabled)
    {
        l = a.bypassGain * a.bypassEq.process (lane (x, 0));
        r = b.bypassGain * b.bypassEq.process (lane (x, 1));
        return;
    }
    const int n = a.iirOrder;
    const D2 yi = set1 (a.iirB[0]) * x + load (st.iirZ[0]);
    for (int i = 1; i < n; ++i)
        store (st.iirZ[i - 1], set1 (a.iirB[i]) * x - set1 (a.iirA[i]) * yi + load (st.iirZ[i]));
    store (st.iirZ[n - 1], set1 (a.iirB[n]) * x - set1 (a.iirA[n]) * yi);
    auto onePole = [] (const OnePole& f, double* x1, double* y1, D2 in)
    {
        const D2 y = set1 (f.b0) * in + set1 (f.b1) * load (x1) - set1 (f.a1) * load (y1);
        store (x1, in);
        store (y1, y);
        return y;
    };
    D2 y = onePole (a.shelfA, st.shAx1, st.shAy1, yi);
    y = onePole (a.shelfB, st.shBx1, st.shBy1, y);
    {
        const Biquad& q = a.kbell;
        const D2 in = y;
        y = set1 (q.b0) * in + set1 (q.b1) * load (st.bx1) + set1 (q.b2) * load (st.bx2) - set1 (q.a1) * load (st.by1)
            - set1 (q.a2) * load (st.by2);
        store (st.bx2, load (st.bx1));
        store (st.bx1, in);
        store (st.by2, load (st.by1));
        store (st.by1, y);
    }
    l = lane (y, 0);
    r = lane (y, 1);
}

PTEQ_INLINE void Network::outStereoImpl (const Network& a, StereoLin& st, double& l, double& r) noexcept
{
    using namespace simd;
    const D2 in = set2 (l, r);
    const D2 y = set1 (a.hp.b0) * in + set1 (a.hp.b1) * load (st.hpx1) - set1 (a.hp.a1) * load (st.hpy1);
    store (st.hpx1, in);
    store (st.hpy1, y);
    const int L = a.postLen;
    st.postPos = (st.postPos == 0 ? L : st.postPos) - 1;
    store (st.postHist[st.postPos], y);
    store (st.postHist[st.postPos + L], y);
    const double (*v)[2] = st.postHist + st.postPos;
    D2 a0 = set1 (0.0), a1 = set1 (0.0);
    for (int k = 0; k + 1 < L; k += 2)
    {
        a0 = a0 + set1 (a.postH[k]) * load (v[k]);
        a1 = a1 + set1 (a.postH[k + 1]) * load (v[k + 1]);
    }
    const D2 o = a0 + a1;
    l = lane (o, 0);
    r = lane (o, 1);
}

void Network::processStereoNl (StereoNl& st, double& l, double& r) noexcept { stereoNlImpl (st, l, r); }
void Network::processInStereo (Network& a, Network& b, StereoLin& st, double& l, double& r) noexcept { inStereoImpl (a, b, st, l, r); }
void Network::processOutStereo (const Network& a, StereoLin& st, double& l, double& r) noexcept { outStereoImpl (a, st, l, r); }

void Network::processLiveStereo (Network& a, Network& b, StereoLin& sl, StereoNl& sn, double* up, int n, NlMid* mid) noexcept
{
    // same as processInStereo + processStereoNl + processOutStereo per sample (constants outside the loop);
    // states are local copies and the buffer is __restrict: the compiler keeps them in registers (same arithmetic — byte-exact)
    StereoNl nl = sn;
    double* __restrict u = up;
    if (mid != nullptr)
    {
        NlMid* __restrict m = mid;
        for (int i = 0; i < n; ++i)
            inStereoImpl (a, b, sl, u[2 * i], u[2 * i + 1]);
        for (int i = 0; i < n; ++i)
            stereoNlA (nl, u[2 * i], u[2 * i + 1], m[i]);
        for (int i = 0; i < n; ++i)
            stereoNlB (nl, m[i], u[2 * i], u[2 * i + 1]);
        for (int i = 0; i < n; ++i)
            outStereoImpl (a, sl, u[2 * i], u[2 * i + 1]);
        sn = nl;
        return;
    }
    for (int i = 0; i < n; ++i)
    {
        double l = u[2 * i], r = u[2 * i + 1];
        inStereoImpl (a, b, sl, l, r);
        stereoNlImpl (nl, l, r);
        outStereoImpl (a, sl, l, r);
        u[2 * i] = l;
        u[2 * i + 1] = r;
    }
    sn = nl;
}

void Network::Biquad::design (double B2, double B1, double B0, double A2, double A1, double A0, double fs, double fm, bool clear) noexcept
{
    designC (B2, B1, B0, A2, A1, A0, 2.0 * kPi * fm / std::tan (kPi * fm / fs), clear); // matched at fm
}

void Network::Biquad::designC (double B2, double B1, double B0, double A2, double A1, double A0, double c, bool clear) noexcept
{
    const double c2 = c * c;
    const double n0 = B2 * c2 + B1 * c + B0, n1 = 2.0 * (B0 - B2 * c2), n2 = B2 * c2 - B1 * c + B0;
    const double d0 = A2 * c2 + A1 * c + A0, d1 = 2.0 * (A0 - A2 * c2), d2 = A2 * c2 - A1 * c + A0;
    b0 = n0 / d0;
    b1 = n1 / d0;
    b2 = n2 / d0;
    a1 = d1 / d0;
    a2 = d2 / d0;
    if (clear)
        reset();
}

void Network::designShelf (OnePole& f, double g, double fc) noexcept
{
    // H(s) = (g s + w) / (s + w): 1 at LF, g at HF; bilinear with pre-warping at fc. The state is not touched.
    const double K = std::tan (kPi * std::min (fc, 0.45 * fs) / fs);
    f.b0 = (g + K) / (1.0 + K);
    f.b1 = (K - g) / (1.0 + K);
    f.a1 = (K - 1.0) / (1.0 + K);
}

void Network::FracDelay::design (double D) noexcept
{
    D = std::clamp (D, 0.0, static_cast<double> (kMax - 2));
    // keep the fractional part in [0.5, 1.5): the 1st-order Thiran allpass is most accurate there
    n = static_cast<int> (std::floor (D - 0.5));
    double d = D - n;
    if (n < 0)
    {
        n = 0;
        d = D;
    }
    a = (1.0 - d) / (1.0 + d);
    reset();
}

double Network::FracDelay::process (double x) noexcept
{
    double v = x;
    if (n > 0)
    {
        v = buf[pos]; // read the oldest sample first, then write the new one: the delay is exactly n
        buf[pos] = x;
        pos = (pos + 1) % n;
    }
    const double y = a * v + x1 - a * y1;
    x1 = v;
    y1 = y;
    return y;
}

void Network::FracDelay::reset() noexcept
{
    for (auto& b : buf)
        b = 0.0;
    pos = 0;
    x1 = y1 = 0.0;
}

void Network::prepare (double internalRate, double extraDelay, double referenceRate)
{
    fs = internalRate;
    clipGate.prepare (fs);
    for (auto* c : { &chf, &cha, &clc, &clb })
        c->prepare (fs);
    lhf.prepare (fs);

    // output stage: HPF fh, LPF fl (bilinear, pre-warped at the cutoff frequency)
    {
        const double K = std::tan (kPi * k::fh / fs);
        hp = {};
        hp.b0 = 1.0 / (1.0 + K);
        hp.b1 = -hp.b0;
        hp.a1 = (K - 1.0) / (1.0 + K);
    }
    {
        // 2nd-order output LPF: 1 / (1 + s / (w Q) + s^2 / w^2), matched at 10 kHz
        const double w = 2.0 * kPi * k::fl;
        lp.design (0.0, 0.0, 1.0, 1.0 / (w * w), 1.0 / (w * k::ql), 1.0, fs, 10000.0);
    }
    {
        // network bypass (Enable = Out): (s^2/wz^2 + s/(wz Qz) + 1) / (s^2/wp^2 + s/(wp Qp) + 1)
        const double wz = 2.0 * kPi * k::byp_fz, wp = 2.0 * kPi * k::byp_fp;
        bypassEq.design (1.0 / (wz * wz), 1.0 / (wz * k::byp_qz), 1.0, 1.0 / (wp * wp), 1.0 / (wp * k::byp_qp), 1.0, fs, 10000.0);
    }
    delay.design (extraDelay);
    postOn = referenceRate > fs * 1.5;
    preOn = postOn;
    iirOn = postOn && useIirInLive;
    preRefRate = referenceRate;
    preBase = fs; // the FIR correction runs at the internal rate (at the host rate the ratio near Nyquist is too steep)
    preCenter = 4 * std::max (1, static_cast<int> (std::lround (fs / 48000.0))); // +4 host samples
    preLen = std::min (8 * preCenter, kPreMax);
    if (postOn)
        designPost (referenceRate, extraDelay * referenceRate / fs);
    {
        // filters of the nonlinear part: bilinear, pre-warped at the cutoff frequency
        auto lowpass = [this] (OnePole& f, double fc)
        {
            const double K = std::tan (kPi * std::min (fc, 0.45 * fs) / fs);
            f = {};
            f.b0 = f.b1 = K / (1.0 + K);
            f.a1 = (K - 1.0) / (1.0 + K);
        };
        auto highpass = [this] (OnePole& f, double fc)
        {
            const double K = std::tan (kPi * std::min (fc, 0.45 * fs) / fs);
            f = {};
            f.b0 = 1.0 / (1.0 + K);
            f.b1 = -f.b0;
            f.a1 = (K - 1.0) / (1.0 + K);
        };
        highpass (nlDcV1, k::NL_fdc);
        highpass (nlDcV9, k::V9_NL_fdc);
        applyDcVersion();
        highpass (nlAbsHp, k::NL_f_abs_hp);
        {
            const double fa = fluxFa > 0.0 ? fluxFa : k::NL_fa;
            lowpass (nlFlux, fa);
            fluxScale = fluxFa > 0.0 ? k::NL_fa / fa : 1.0;
        }
        lowpass (nlFluxSlow, k::CLIP_fz);
        lowpass (nlK2Env, 1.0 / (2.0 * kPi * k::NL_k2t));
        lowpass (nlGeEnv, 1.0 / (2.0 * kPi * k::NL_get));
        lowpass (nlGeEnv3, 1.0 / (2.0 * kPi * k::V3_NL_get));
        // B2 = s / (s + wb); with fb above half the sample rate — matched at 10 kHz (like the output LPF)
        {
            constexpr double fm = 10000.0;
            double K = std::tan (kPi * fm / fs) * k::NL_fb / fm;
            if (referenceRate > fs)
            {
                // Live mode: at LF the response is ~ jw / (2 K fs) — choose K so that the slope matches the reference rate
                // (otherwise the transformer saturation branch is 3.4 % louder at 96 kHz: the H1 error grows with level)
                K = std::tan (kPi * fm / referenceRate) * k::NL_fb / fm * referenceRate / fs;
            }
            nlDeriv = {};
            nlDeriv.b0 = 1.0 / (1.0 + K);
            nlDeriv.b1 = -nlDeriv.b0;
            nlDeriv.a1 = (K - 1.0) / (1.0 + K);
        }
        lowpass (sagFlux, k::NL_fa);
        lowpass (sagFluxSlow, 3.0);
        clipDynVersion = -1;
        setClipDynamics();
        (void) tables(); // shared nonlinearity tables — built here, outside the audio thread
        nlEnabled = k::NL_kc != 0.0 || k::NL_tabs != 0.0 || k::NL_t[0] != 0.0 || k::NL_t[1] != 0.0;
    }
    gain = k::G;
    bypassGain = k::byp_g;
    setSettings (Settings {});
    reset();
}


// ---------------------------------------------------------------- ClipGate (modelVersion 16)
void ClipGate::prepare (double fs) noexcept
{
    dtb = kBlk / fs;
    wb = std::clamp ((int) std::lround (k::V16_CLIP_cdw * fs / kBlk), 1, kRing);
    rp = std::exp (-dtb / k::V16_CLIP_cdt);
    reset();
}

void ClipGate::reset() noexcept
{
    std::fill (std::begin (ring), std::end (ring), 0.0);
    ringPos = cnt = 0;
    clipAny = false;
    depMax = pk = T = g = 0.0;
    gap = 1.0e9;
}

double ClipGate::push (double y) noexcept
{
    const double L = y >= 0.0 ? k::CLIP_Lp : k::CLIP_Ln;
    const double a = std::abs (y);
    if (a > L)
        clipAny = true;
    depMax = std::max (depMax, a / L - 1.0);
    const double gOut = g;
    if (++cnt == kBlk)
    {
        ring[ringPos] = depMax;
        ringPos = ringPos + 1 == wb ? 0 : ringPos + 1;
        double dw = 0.0;
        for (int i = 0; i < wb; ++i)
            dw = std::max (dw, ring[i]);
        pk = std::max (dw, pk * rp);
        const bool drop = dw < k::V16_CLIP_cd * pk;
        if (drop)
        {
            pk = dw;
            T = 0.0;
            gap = 1.0e9;
        }
        else if (clipAny)
        {
            T = gap <= k::V16_CLIP_cg ? T + dtb : dtb;
            gap = 0.0;
        }
        else
        {
            gap += dtb;
            if (gap > k::V16_CLIP_cg)
                T = 0.0;
        }
        const double t = std::clamp ((T - k::V16_CLIP_c0) / k::V16_CLIP_ct, 0.0, 1.0);
        g = t * t * (3.0 - 2.0 * t);
        cnt = 0;
        clipAny = false;
        depMax = 0.0;
    }
    return gOut;
}

void Network::setClipDynamics() noexcept
{
    // clipping window constants and thresholds per model version; called from prepare() and setSettings() (no memory allocation)
    const bool v6 = modelVersion == 6; // clipping window dynamics of iteration 95 — only for candidate 6 (7 is built on 5)
    const int ver = clipOv.on ? 100 : (v6 ? 6 : (modelVersion >= 15 ? 15 : modelVersion >= 14 ? 14 : modelVersion >= 12 ? 12 : modelVersion >= 10 ? 10 : 1));
    sagS0 = modelVersion >= 17 && ! clipOv.on ? k::V17_CLIP_s0 : k::CLIP_s0; // iteration 244 (outside the dynamics version cache)
    if (ver == clipDynVersion)
        return;
    clipDynVersion = ver;
    const bool v15 = ver == 15; // iteration 204: dynamics of the clipping window and the cathode charge
    const double ta = clipOv.on ? clipOv.ta : (v6 ? k::V6_CLIP_ta : v15 ? k::V15_CLIP_ta : k::CLIP_ta);
    const double tp = clipOv.on ? clipOv.tp : (v6 ? k::V6_CLIP_tp : v15 ? k::V15_CLIP_tp : k::CLIP_tp);
    const double sa = clipOv.on ? clipOv.sa : (v6 ? k::V6_CLIP_sa : v15 ? k::V15_CLIP_sa : k::CLIP_sa);
    const double slp = clipOv.on ? clipOv.slp : (v6 ? k::V6_CLIP_slp : 0.0);
    clipGa = std::exp (-1.0 / (ta * fs));
    clipGr = std::exp (-1.0 / ((v15 ? k::V15_CLIP_tr : k::CLIP_tr) * fs));
    clipGp = 1.0 - std::exp (-1.0 / (tp * fs));
    sagGa = std::exp (-1.0 / (sa * fs));
    sagGr = std::exp (-1.0 / (k::CLIP_st * fs));
    clipKw = clipOv.on ? clipOv.kw : (v6 ? k::V6_CLIP_kw : k::CLIP_kw);
    clipE0 = clipOv.on ? clipOv.e0 : (v6 ? k::V6_CLIP_e0 : ver >= 14 && ver != 100 ? k::V14_CLIP_e0 : k::CLIP_e0); // 14 — iteration 188
    clipMcInv = (ver == 10 || ver == 12 || ver == 14 || ver == 15) ? 1.0 / k::V10_CLIP_mc : 0.0;
    clipKz = ver >= 12 && ver != 100 ? k::V12_CLIP_kz : k::CLIP_kz; // iterations 164–166
    sagK = clipOv.on ? clipOv.sk : (v6 ? k::V6_CLIP_sk : v15 ? k::V15_CLIP_sk : k::CLIP_sk);
    sagLpOn = slp > 0.0;
    sagLpRect = sagLpOn && clipOv.on && clipOv.lpAfterRect != 0;
    sagLp = {};
    if (sagLpOn)
    {
        // 2nd-order Butterworth LPF, bilinear with pre-warping (like scipy butter)
        const double K = std::tan (kPi * std::min (slp, 0.45 * fs) / fs), r2 = std::sqrt (2.0);
        const double nrm = 1.0 / (1.0 + r2 * K + K * K);
        sagLp.b0 = K * K * nrm;
        sagLp.b1 = 2.0 * sagLp.b0;
        sagLp.b2 = sagLp.b0;
        sagLp.a1 = 2.0 * (K * K - 1.0) * nrm;
        sagLp.a2 = (1.0 - r2 * K + K * K) * nrm;
    }
    sagLpN = sagLp;
}

void Network::reset()
{
    for (auto* c : { &chf, &cha, &clc, &clb })
        c->reset();
    lhf.reset();
    hp.reset();
    shelfA.reset();
    shelfB.reset();
    kbell.reset();
    lp.reset();
    bypassEq.reset();
    delay.reset();
    std::fill (std::begin (postHist), std::end (postHist), 0.0);
    std::fill (std::begin (preHist), std::end (preHist), 0.0);
    std::fill (std::begin (iirZ), std::end (iirZ), 0.0);
    prePos = 0;
    postPos = 0;
    nlDc.reset();
    nlAbsHp.reset();
    nlFlux.reset();
    nlFluxSlow.reset();
    nlK2Env.reset();
    nlGeEnv.reset();
    nlGeEnv3.reset();
    nlDeriv.reset();
    clipEnv = 0.0;
    clipPre = 0.0;
    clipGate.reset();
    sagFlux.reset();
    sagFluxSlow.reset();
    sagLp.reset();
    sagLpN.reset();
    sagP = sagN = 0.0;
}

Network::LinValues Network::linValues (const Settings& s, double rate) noexcept
{
    LinValues v;
    // HF boost: pot divider Rhb, LC tank with the resonance pre-warped for the bilinear transform
    const double tb = taper (s.hfBoost, k::TaperHfBoost);
    v.rhb1 = atLeast ((1.0 - tb) * k::Rhb);
    v.rhb2 = atLeast (tb * k::Rhb);
    v.rq = atLeast (k::Rq_min + k::Rq_max * taper (s.hfQ, k::TaperHfQ));
    const int hi = std::clamp (s.highFreq, 0, 6);
    const double f0 = k::f0[hi], z0 = k::Z0[hi];
    // The tank reactance is matched to the analog one at two points: at resonance f0 (X = 0) and at f0/2.
    // Digital reactance with the bilinear transform: X_d(f) = T(f) L' - 1 / (T(f) C'), T(f) = 2 fs tan(pi f / fs).
    {
        const double L = z0 / (2.0 * kPi * f0), C = 1.0 / (2.0 * kPi * f0 * z0);
        const double f1 = 0.5 * f0;
        const double Xa1 = 2.0 * kPi * f1 * L - 1.0 / (2.0 * kPi * f1 * C);
        const double T0 = 2.0 * rate * std::tan (kPi * std::min (f0, 0.45 * rate) / rate);
        const double T1 = 2.0 * rate * std::tan (kPi * f1 / rate);
        v.lhf = Xa1 / (T1 - T0 * T0 / T1);
        v.chf = 1.0 / (T0 * T0 * v.lhf);
    }

    // HF cut: pot divider Rch, the capacitor + R75 bypass the lower part
    const double tc = taper (s.hfAtten, k::TaperHfAtten);
    v.rch1 = atLeast ((1.0 - tc) * k::Rch);
    v.rch2 = atLeast (tc * k::Rch);
    v.r75 = k::R75;
    {
        const int ha = std::clamp (s.hfAttenFreq, 0, 2);
        const double fc = std::min (1000.0 * kHfAttenFreqs[ha], 12000.0); // matched no higher than 12 kHz: the cut is audible below 15 kHz
        v.cha = k::Chf[ha] * fc / ((rate / kPi) * std::tan (kPi * fc / rate));
    }

    // LF cut and output divider
    v.lo = std::clamp (s.lowFreq, 0, 3);
    v.rclv = k::Rcl_max * taper (s.lfAtten, k::TaperLfAtten);
    v.rcl = atLeast (v.rclv);
    v.clc = k::Clc[v.lo];
    v.r1k = k::R1k;
    v.r10k = k::R10k;

    // LF boost
    v.rblv = k::Rbl_max * taper (s.lfBoost, k::TaperLfBoost);
    v.rbl = atLeast (v.rblv);
    v.clb = k::Clb[v.lo];
    v.rs = atLeast (k::Rs);
    // shelves and bell (digital filters at rate) — for computing the response in Live mode
    auto shelf = [rate] (double (&q)[3], double g, double fc)
    {
        const double K = std::tan (kPi * std::min (fc, 0.45 * rate) / rate);
        q[0] = (g + K) / (1.0 + K);
        q[1] = (K - g) / (1.0 + K);
        q[2] = (K - 1.0) / (1.0 + K);
    };
    shelf (v.shA, 1.0 + (k::sha_g - 1.0) * (1.0 - std::exp (-v.rclv / k::sha_r0)), k::sha_fc);
    shelf (v.shB, 1.0 + (k::shb_g - 1.0) * (1.0 - std::exp (-v.rblv / k::shb_r0)), k::shb_fc);
    designBell (v.bell, v, rate);
    return v;
}

void Network::applyDcVersion() noexcept
{
    const OnePole& c = modelVersion >= 9 ? nlDcV9 : nlDcV1; // coefficients only, the filter state is kept
    nlDc.b0 = c.b0;
    nlDc.b1 = c.b1;
    nlDc.a1 = c.a1;
}

void Network::setSettings (const Settings& s, const Network* preFrom, bool redesignPre) noexcept
{
    enabled = s.enable;
    modelVersion = s.modelVersion;
    applyDcVersion();
    if (fs > 0.0)
        setClipDynamics();
    const LinValues v = linValues (s, fs);
    rhb1.setResistanceValue (v.rhb1);
    rhb2.setResistanceValue (v.rhb2);
    rq.setResistanceValue (v.rq);
    lhf.setInductanceValue (v.lhf);
    chf.setCapacitanceValue (v.chf);
    rch1.setResistanceValue (v.rch1);
    rch2.setResistanceValue (v.rch2);
    r75.setResistanceValue (v.r75);
    cha.setCapacitanceValue (v.cha);
    rcl.setResistanceValue (v.rcl);
    designShelf (shelfA, 1.0 + (k::sha_g - 1.0) * (1.0 - std::exp (-v.rclv / k::sha_r0)), k::sha_fc);
    clc.setCapacitanceValue (v.clc);
    r1k.setResistanceValue (v.r1k);
    r10k.setResistanceValue (v.r10k);
    rbl.setResistanceValue (v.rbl);
    designShelf (shelfB, 1.0 + (k::shb_g - 1.0) * (1.0 - std::exp (-v.rblv / k::shb_r0)), k::shb_fc);
    clb.setCapacitanceValue (v.clb);

    // iteration 30: a gentle bell at kb_kf·LF; its depth saturates with R of the LF boost and cut pots (state not reset)
    designBell (kbell, v, fs);

    rs.setResistanceValue (v.rs);

    if (iirOn)
        designIir (v);
    if (preOn && redesignPre)
    {
        if (preFrom != nullptr && preFrom->preOn && preFrom->preLen == preLen)
            std::copy (preFrom->preH, preFrom->preH + preLen, preH); // the same design as the first channel
        else
            designPre (s);
    }
}

namespace
{
    /** Polynomial in s (or in q = z^-1) of degree < 8: c[0] + c[1] x + ... */
    struct Poly
    {
        double c[8] {};
        int deg = 0;
    };
    Poly pconst (double a) noexcept
    {
        Poly p;
        p.c[0] = a;
        return p;
    }
    Poly pmono (double a0, double a1) noexcept // a0 + a1 x
    {
        Poly p;
        p.c[0] = a0;
        p.c[1] = a1;
        p.deg = 1;
        return p;
    }
    Poly operator+ (const Poly& a, const Poly& b) noexcept
    {
        Poly r;
        r.deg = std::max (a.deg, b.deg);
        for (int i = 0; i <= r.deg; ++i)
            r.c[i] = a.c[i] + b.c[i];
        return r;
    }
    Poly operator* (const Poly& a, const Poly& b) noexcept
    {
        Poly r;
        r.deg = a.deg + b.deg;
        for (int i = 0; i <= a.deg; ++i)
            for (int j = 0; j <= b.deg; ++j)
                r.c[i + j] += a.c[i] * b.c[j];
        return r;
    }
    Poly operator* (double k, const Poly& a) noexcept
    {
        Poly r = a;
        for (int i = 0; i <= r.deg; ++i)
            r.c[i] *= k;
        return r;
    }
    /** Impedance — a ratio of polynomials in s. */
    struct Rat
    {
        Poly n, d;
    };
    Rat rR (double r) noexcept { return { pconst (r), pconst (1.0) }; }
    Rat rL (double l) noexcept { return { pmono (0.0, l), pconst (1.0) }; }
    Rat rC (double c) noexcept { return { pconst (1.0), pmono (0.0, c) }; }
    Rat series (const Rat& a, const Rat& b) noexcept { return { a.n * b.d + b.n * a.d, a.d * b.d }; }
    Rat parallel (const Rat& a, const Rat& b) noexcept { return { a.n * b.n, a.n * b.d + b.n * a.d }; }
} // namespace

void Network::designIir (const LinValues& v) noexcept
{
    // H(s) of the network — the same decomposition as linResponse, but with polynomials; common factors cancelled analytically:
    // H = gain · zHb.d · X.n / Ztot.n, where X = r10k · zA / (zA + zB) + zLb (current divider into branch zB)
    const Rat zLC = series (rL (v.lhf), rC (v.chf));
    const Rat zHb = series (rR (v.rhb1), parallel (rR (v.rhb2), series (rR (v.rq), zLC)));
    const Rat zA = series (rR (v.rch1), parallel (rR (v.rch2), series (rR (v.r75), rC (v.cha))));
    const Rat zB = series (parallel (rR (v.rcl), rC (v.clc)), rR (v.r1k + v.r10k));
    const Rat zLb = parallel (rR (v.rbl), rC (v.clb));
    const Poly midD = zA.n * zB.d + zB.n * zA.d;          // denominator of zMid = zA || zB (and of the current divider)
    const Poly midN = zA.n * zB.n;
    const Poly xN = v.r10k * (zA.n * zB.d * zLb.d) + zLb.n * midD;
    const Poly D = zHb.d * midD * zLb.d;
    const Poly totN = v.rs * D + zHb.n * midD * zLb.d + midN * zHb.d * zLb.d + zLb.n * zHb.d * midD;
    const Poly num = gain * (zHb.d * xN); // sign: in the WDF the port voltages oppose the source (hence -gain there), here it is physical
    const Poly& den = totN;
    // bilinear transform s = c (1 - q) / (1 + q), c = 2 fs (element values already pre-warped, as in the WDF)
    const int order = std::max (num.deg, den.deg);
    const double c = 2.0 * fs;
    Poly bq, aq;
    bq.deg = aq.deg = order;
    double ck = 1.0;
    for (int k = 0; k <= order; ++k)
    {
        // (1 - q)^k (1 + q)^(order - k)
        Poly t = pconst (1.0);
        for (int i = 0; i < k; ++i)
            t = t * pmono (1.0, -1.0);
        for (int i = k; i < order; ++i)
            t = t * pmono (1.0, 1.0);
        for (int i = 0; i <= order; ++i)
        {
            bq.c[i] += (k <= num.deg ? num.c[k] : 0.0) * ck * t.c[i];
            aq.c[i] += (k <= den.deg ? den.c[k] : 0.0) * ck * t.c[i];
        }
        ck *= c;
    }
    iirOrder = order;
    for (int i = 0; i <= order; ++i)
    {
        iirB[i] = bq.c[i] / aq.c[0];
        iirA[i] = aq.c[i] / aq.c[0];
    }
}

void Network::glidePreStart (const Settings& s) noexcept
{
    // knob glide (Live mode): the FIR correction is designed for the new knob values once per glide segment, and the taps
    // move from the current ones to the new design in small steps (glidePreStep), instead of a full design at every step
    if (! preOn)
        return;
    std::copy (preH, preH + preLen, preOld);
    designPre (s, preNew);
}

void Network::glidePreStep (double frac, const Network* from) noexcept
{
    if (! preOn)
        return;
    if (from != nullptr)
    {
        std::copy (from->preH, from->preH + preLen, preH);
        return;
    }
    for (int k = 0; k < preLen; ++k)
        preH[k] = preOld[k] + (preNew[k] - preOld[k]) * frac;
}

void Network::designBell (Biquad& b, const LinValues& v, double rate) noexcept
{
    const double g = 1.0 + (k::kb_gb - 1.0) * (1.0 - std::exp (-v.rblv / k::kb_rb)) + (k::kb_ga - 1.0) * (1.0 - std::exp (-v.rclv / k::kb_ra));
    const double A = std::sqrt (g);
    const double fc = std::min (k::kb_kf * kLowFreqs[v.lo], 0.45 * rate);
    const double w = 2.0 * kPi * fc;
    b.design (1.0, A * w / k::kb_q, w * w, 1.0, w / (A * k::kb_q), w * w, rate, fc, false);
}

std::complex<double> Network::linResponse (const LinValues& v, double f, double rate) noexcept
{
    // a digital WDF network = the analog one at s = j 2 rate tan(pi f / rate) (bilinear transform, c = 2 fs)
    using C = std::complex<double>;
    const C s (0.0, 2.0 * rate * std::tan (kPi * f / rate));
    auto par = [] (C a, C b) { return a * b / (a + b); };
    const C zLC = s * v.lhf + 1.0 / (s * v.chf);
    const C zHb = v.rhb1 + par (v.rhb2, v.rq + zLC);
    const C zA = v.rch1 + par (v.rch2, v.r75 + 1.0 / (s * v.cha));
    const C zB = par (v.rcl, 1.0 / (s * v.clc)) + v.r1k + v.r10k;
    const C zMid = par (zA, zB);
    const C zLb = par (v.rbl, 1.0 / (s * v.clb));
    const C I = 1.0 / (v.rs + zHb + zMid + zLb);
    const C y = -gain * (I * zMid / zB * v.r10k + I * zLb);
    // shelves and bell — digital filters at the same rate (coefficients in linValues)
    const C z1 = std::polar (1.0, -2.0 * kPi * f / rate), z2 = z1 * z1;
    const C ha = (v.shA[0] + v.shA[1] * z1) / (1.0 + v.shA[2] * z1);
    const C hbs = (v.shB[0] + v.shB[1] * z1) / (1.0 + v.shB[2] * z1);
    const C hb = (v.bell.b0 + v.bell.b1 * z1 + v.bell.b2 * z2) / (1.0 + v.bell.a1 * z1 + v.bell.a2 * z2);
    return y * ha * hbs * hb;
}

void Network::designPre (const Settings& s, double* out) noexcept
{
    double* const h = out != nullptr ? out : preH;
    // Live mode: FIR correction before the network C = H_reference / H_Live (linear part before the nonlinearity), least squares over 0–22 kHz
    const int M = preLen;
    const LinValues vl = linValues (s, fs), vr = linValues (s, preRefRate);
    // network bypass (Enable = Out): correction for the bypass biquad (matched at 10 kHz) instead of the network
    Biquad bl, br;
    if (! s.enable)
    {
        const double wz = 2.0 * kPi * k::byp_fz, wp = 2.0 * kPi * k::byp_fp;
        bl.design (1.0 / (wz * wz), 1.0 / (wz * k::byp_qz), 1.0, 1.0 / (wp * wp), 1.0 / (wp * k::byp_qp), 1.0, fs, 10000.0);
        br.design (1.0 / (wz * wz), 1.0 / (wz * k::byp_qz), 1.0, 1.0 / (wp * wp), 1.0 / (wp * k::byp_qp), 1.0, preRefRate, 10000.0);
    }
    auto biq = [] (const Biquad& q, double f, double rate)
    {
        const std::complex<double> z1 = std::polar (1.0, -2.0 * kPi * f / rate), z2 = z1 * z1;
        return (q.b0 + q.b1 * z1 + q.b2 * z2) / (1.0 + q.a1 * z1 + q.a2 * z2);
    };
    double A[kPreMax][kPreMax], b[kPreMax] {}, row[kPreMax] {};
    auto addPoint = [&] (double f, double wgt)
    {
        std::complex<double> c = s.enable ? linResponse (vr, f, preRefRate) / linResponse (vl, f, fs)
                                          : biq (br, f, preRefRate) / biq (bl, f, fs);
        c *= std::polar (1.0, -2.0 * kPi * f * preCenter / preBase);
        // A is Toeplitz: A_ij = sum w^2 cos(w (i - j)); b_i = sum w^2 Re(c e^{j w i})
        const std::complex<double> step = std::polar (1.0, 2.0 * kPi * f / preBase);
        std::complex<double> zk (1.0, 0.0);
        const double w2 = wgt * wgt;
        for (int k = 0; k < M; ++k)
        {
            row[k] += w2 * zk.real();
            b[k] += w2 * (c * zk).real();
            zk *= step;
        }
    };
    const double band = std::min (22000.0, 0.45 * preBase);
    constexpr int nBand = 100;
    for (int i = 0; i < nBand; ++i)
        addPoint (20.0 * std::pow (band / 20.0, i / (nBand - 1.0)), 1.0);
    for (int i = 0; i < 80; ++i) // narrow HF boost resonances: a uniform 1–22 kHz grid
        addPoint (1000.0 + (band - 1000.0) * (i + 0.5) / 80.0, 1.0);
    addPoint (1.0e-3, 1.0);
    for (int i = 1; i <= 24; ++i) // above the band — a small weight (no signal there: the resampling removed it)
        addPoint (band + (0.5 * preBase - band) * i / 25.0, 1e-3);
    // symmetric positive-definite Toeplitz system: Levinson recursion, O(M^2)
    double fwd[kPreMax], tmp[kPreMax];
    fwd[0] = 1.0 / row[0];
    h[0] = b[0] / row[0];
    for (int n = 1; n < M; ++n)
    {
        double ef = 0.0;
        for (int i = 0; i < n; ++i)
            ef += row[n - i] * fwd[i];
        const double den = 1.0 - ef * ef;
        // new forward (and, by symmetry, the mirrored backward) vectors
        for (int i = 0; i <= n; ++i)
            tmp[i] = ((i < n ? fwd[i] : 0.0) - ef * (i > 0 ? fwd[n - i] : 0.0)) / den;
        std::copy (tmp, tmp + n + 1, fwd);
        double ex = 0.0;
        for (int i = 0; i < n; ++i)
            ex += row[n - i] * h[i];
        h[n] = 0.0;
        const double d = b[n] - ex;
        for (int i = 0; i <= n; ++i)
            h[i] += d * fwd[n - i];
    }
    (void) A;
}

void Network::solveSmall (double (&A)[kPreMax][kPreMax], double (&b)[kPreMax], double* x, int M) noexcept
{
    // Gaussian elimination with partial pivoting (M <= kPreMax), no allocations
    for (int col = 0; col < M; ++col)
    {
        int piv = col;
        for (int r = col + 1; r < M; ++r)
            if (std::abs (A[r][col]) > std::abs (A[piv][col]))
                piv = r;
        for (int j = 0; j < M; ++j)
            std::swap (A[col][j], A[piv][j]);
        std::swap (b[col], b[piv]);
        for (int r = col + 1; r < M; ++r)
        {
            const double m = A[r][col] / A[col][col];
            for (int j = col; j < M; ++j)
                A[r][j] -= m * A[col][j];
            b[r] -= m * b[col];
        }
    }
    for (int i = M - 1; i >= 0; --i)
    {
        double sum = b[i];
        for (int j = i + 1; j < M; ++j)
            sum -= A[i][j] * x[j];
        x[i] = sum / A[i][i];
    }
}

double Network::processLinearOnly (double x) noexcept
{
    vin.setVoltage (x);
    vin.incident (s3.reflected());
    s3.incident (vin.reflected());
    const double y = -gain * (chowdsp::wdft::voltage<double> (r10k) + chowdsp::wdft::voltage<double> (pLb));
    return kbell.process (shelfB.process (shelfA.process (y)));
}

double Network::processIn (double x) noexcept
{
    double y;
    if (preOn)
        x = processPre (x); // Live mode: correction of the linear part towards the reference response (same latency in bypass too)
    if (enabled && iirOn)
    {
        // Live mode: the same network as a 5th-order IIR (bilinear transform of its H(s)), transposed direct form II
        const double yi = iirB[0] * x + iirZ[0];
        for (int i = 1; i < iirOrder; ++i)
            iirZ[i - 1] = iirB[i] * x - iirA[i] * yi + iirZ[i];
        iirZ[iirOrder - 1] = iirB[iirOrder] * x - iirA[iirOrder] * yi;
        y = kbell.process (shelfB.process (shelfA.process (yi)));
    }
    else if (enabled)
    {
        vin.setVoltage (x);
        vin.incident (s3.reflected());
        s3.incident (vin.reflected());
        // in chowdsp_wdf the port voltages under a series adaptor are oriented against the source,
        // so the output relative to ground has a minus sign (checked by a phase test against the analog model)
        y = -gain * (chowdsp::wdft::voltage<double> (r10k) + chowdsp::wdft::voltage<double> (pLb));
        y = kbell.process (shelfB.process (shelfA.process (y)));
    }
    else
    {
        y = bypassGain * bypassEq.process (x);
    }
    return y;
}

double Network::processOut (double y) noexcept
{
    return postOn ? processPost (hp.process (y)) : delay.process (lp.process (hp.process (y)));
}

double Network::process (double x) noexcept
{
    double y = processIn (x);
    if (nlEnabled)
        y = nonlinear (y);
    return processOut (y);
}
} // namespace pteq
