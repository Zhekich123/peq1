#include "oversampler.h"

#include <algorithm>
#include <cmath>

#if defined(_M_X64) || defined(__SSE2__)
    #include <emmintrin.h>
    #define PTEQ_V2_SSE2 1
#elif defined(__ARM_NEON) || defined(__aarch64__)
    #include <arm_neon.h>
    #define PTEQ_V2_NEON 1
#endif

namespace pteq
{
namespace
{
    constexpr double kPi = 3.14159265358979323846;

    double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 64; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1e-20 * sum)
                break;
        }
        return sum;
    }

    /** LPF, Kaiser window. rate — the rate the filter runs at; length N: (N - 1) is a multiple of multiple. */
    std::vector<double> designLowpass (double rate, double passHz, double stopHz, double attDb, int multiple)
    {
        const double dw = 2.0 * kPi * (stopHz - passHz) / rate;
        int N = static_cast<int> (std::ceil ((attDb - 8.0) / (2.285 * dw))) + 1;
        N = ((N - 1 + multiple - 1) / multiple) * multiple + 1; // (N - 1) is a multiple of multiple, N odd
        if ((N - 1) % 2 != 0)
            N += multiple;
        const double beta = attDb > 50.0 ? 0.1102 * (attDb - 8.7) : 0.5842 * std::pow (attDb - 21.0, 0.4) + 0.07886 * (attDb - 21.0);
        const double fc = 0.5 * (passHz + stopHz) / rate; // normalised cutoff frequency
        const double M = 0.5 * (N - 1);
        std::vector<double> h (static_cast<size_t> (N));
        double sum = 0.0;
        for (int n = 0; n < N; ++n)
        {
            const double t = n - M;
            const double sinc = t == 0.0 ? 2.0 * fc : std::sin (2.0 * kPi * fc * t) / (kPi * t);
            const double r = t / M;
            const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / besselI0 (beta);
            h[static_cast<size_t> (n)] = sinc * w;
            sum += h[static_cast<size_t> (n)];
        }
        for (auto& v : h)
            v /= sum; // unity gain at DC
        return h;
    }
    /** Convolution with a symmetric kernel of length n (c[k] = c[n−1−k]): pairs are added before multiplying, 4 accumulators.
        The same result as a direct sum up to rounding order (~1e-16). */
    inline double symDot (const double* c, const double* x, int n) noexcept
    {
        const int half = n / 2;
        double a0 = 0.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;
        int k = 0;
        for (; k + 4 <= half; k += 4)
        {
            a0 += c[k] * (x[k] + x[n - 1 - k]);
            a1 += c[k + 1] * (x[k + 1] + x[n - 2 - k]);
            a2 += c[k + 2] * (x[k + 2] + x[n - 3 - k]);
            a3 += c[k + 3] * (x[k + 3] + x[n - 4 - k]);
        }
        for (; k < half; ++k)
            a0 += c[k] * (x[k] + x[n - 1 - k]);
        if (n & 1)
            a1 += c[half] * x[half];
        return (a0 + a1) + (a2 + a3);
    }

    /** Stage filters (shared by mono and stereo): stage j runs at baseRate * 2^(j+1). */
    std::vector<std::vector<double>> designStages (double baseRate, int numStages, double passbandHz, double stopbandDb)
    {
        std::vector<std::vector<double>> hs;
        const double pass = std::min (passbandHz, 0.45 * baseRate);
        for (int j = 0; j < numStages; ++j)
        {
            const double rate = baseRate * (1 << (j + 1)); // rate after this stage
            // start of the first image; for the first stage exactly the Nyquist of the base rate (iteration 18): otherwise nonlinearity
            // products at 24–28 kHz (at 48 kHz) fold into 20–24 kHz when downsampling (aliasing −79 dBFS)
            const double stop = j == 0 ? 0.5 * baseRate : baseRate * (1 << j) - pass;
            // passband of the first stage up to 0.458·fs (22 kHz at 48 kHz): content at 20–22 kHz is not rolled off
            const double passJ = j == 0 ? std::max (pass, 0.458 * baseRate) : pass;
            const int mult = 1 << (j + 1); // (N - 1) / 2^(j+1) * 2 is an integer
            hs.push_back (designLowpass (rate, passJ, stop, stopbandDb, mult));
        }
        return hs;
    }

    /** An [L, R] pair in one register; operations without fused multiply-add (as in the scalar version). */
    struct V2
    {
#if PTEQ_V2_SSE2
        __m128d v;
        static V2 load (const double* p) noexcept { return { _mm_loadu_pd (p) }; }
        static V2 zero() noexcept { return { _mm_setzero_pd() }; }
        static V2 set1 (double a) noexcept { return { _mm_set1_pd (a) }; }
        void store (double* p) const noexcept { _mm_storeu_pd (p, v); }
        friend V2 operator+ (V2 a, V2 b) noexcept { return { _mm_add_pd (a.v, b.v) }; }
        friend V2 operator* (V2 a, V2 b) noexcept { return { _mm_mul_pd (a.v, b.v) }; }
        /** a + x · c[lane] */
        static V2 fmaL0 (V2 a, V2 x, V2 c) noexcept { return { _mm_add_pd (a.v, _mm_mul_pd (x.v, _mm_unpacklo_pd (c.v, c.v))) }; }
        static V2 fmaL1 (V2 a, V2 x, V2 c) noexcept { return { _mm_add_pd (a.v, _mm_mul_pd (x.v, _mm_unpackhi_pd (c.v, c.v))) }; }
#elif PTEQ_V2_NEON
        float64x2_t v;
        static V2 load (const double* p) noexcept { return { vld1q_f64 (p) }; }
        static V2 zero() noexcept { return { vdupq_n_f64 (0.0) }; }
        static V2 set1 (double a) noexcept { return { vdupq_n_f64 (a) }; }
        void store (double* p) const noexcept { vst1q_f64 (p, v); }
        friend V2 operator+ (V2 a, V2 b) noexcept { return { vaddq_f64 (a.v, b.v) }; }
        friend V2 operator* (V2 a, V2 b) noexcept { return { vmulq_f64 (a.v, b.v) }; }
        static V2 fmaL0 (V2 a, V2 x, V2 c) noexcept { return { vfmaq_laneq_f64 (a.v, x.v, c.v, 0) }; }
        static V2 fmaL1 (V2 a, V2 x, V2 c) noexcept { return { vfmaq_laneq_f64 (a.v, x.v, c.v, 1) }; }
#else
        double a0, a1;
        static V2 load (const double* p) noexcept { return { p[0], p[1] }; }
        static V2 zero() noexcept { return { 0.0, 0.0 }; }
        static V2 set1 (double a) noexcept { return { a, a }; }
        void store (double* p) const noexcept { p[0] = a0; p[1] = a1; }
        friend V2 operator+ (V2 a, V2 b) noexcept { return { a.a0 + b.a0, a.a1 + b.a1 }; }
        friend V2 operator* (V2 a, V2 b) noexcept { return { a.a0 * b.a0, a.a1 * b.a1 }; }
        static V2 fmaL0 (V2 a, V2 x, V2 c) noexcept { return { a.a0 + x.a0 * c.a0, a.a1 + x.a1 * c.a0 }; }
        static V2 fmaL1 (V2 a, V2 x, V2 c) noexcept { return { a.a0 + x.a0 * c.a1, a.a1 + x.a1 * c.a1 }; }
#endif
    };

    /** symDot for two channels: x is [L, R] pairs (x + 2k — the sample k back). Same summation order as in symDot. */
    inline V2 symDot2 (const double* c, const double* x, int n) noexcept
    {
        const int half = n / 2;
        V2 a0 = V2::zero(), a1 = V2::zero(), a2 = V2::zero(), a3 = V2::zero();
        auto X = [x] (int k) { return V2::load (x + 2 * k); };
        int k = 0;
        for (; k + 4 <= half; k += 4)
        {
            a0 = a0 + V2::set1 (c[k]) * (X (k) + X (n - 1 - k));
            a1 = a1 + V2::set1 (c[k + 1]) * (X (k + 1) + X (n - 2 - k));
            a2 = a2 + V2::set1 (c[k + 2]) * (X (k + 2) + X (n - 3 - k));
            a3 = a3 + V2::set1 (c[k + 3]) * (X (k + 3) + X (n - 4 - k));
        }
        for (; k < half; ++k)
            a0 = a0 + V2::set1 (c[k]) * (X (k) + X (n - 1 - k));
        if (n & 1)
            a1 = a1 + V2::set1 (c[half]) * X (half);
        return (a0 + a1) + (a2 + a3);
    }

    /** ×2 interpolator in blocks of 4 inputs (CPU load, 05.12): each sample is read once for 8 outputs, coefficients
        are grouped g[q] = {2he[d+r], 2ho[d+r]}_{r=0..3}, d = Lh−1−q. The two partial sums per output are chosen by the
        parity of the tap index (q − r), so the result does not depend on where the host block boundary falls. */
    inline void upBlock4 (const double* g, int Q, const double* xp, double* dst) noexcept
    {
        V2 e[2][4], o[2][4];
        for (int r = 0; r < 4; ++r)
            e[0][r] = e[1][r] = o[0][r] = o[1][r] = V2::zero();
        int q = 0;
        for (; q + 2 <= Q; q += 2)
        {
            const V2 x0 = V2::load (xp + 2 * q), x1 = V2::load (xp + 2 * q + 2);
            const double* g0 = g + 8 * q;
            for (int r = 0; r < 4; ++r)
            {
                const V2 c0 = V2::load (g0 + 2 * r), c1 = V2::load (g0 + 8 + 2 * r);
                const int s0 = r & 1, s1 = 1 - (r & 1);
                e[s0][r] = V2::fmaL0 (e[s0][r], x0, c0);
                o[s0][r] = V2::fmaL1 (o[s0][r], x0, c0);
                e[s1][r] = V2::fmaL0 (e[s1][r], x1, c1);
                o[s1][r] = V2::fmaL1 (o[s1][r], x1, c1);
            }
        }
        for (; q < Q; ++q)
        {
            const V2 x0 = V2::load (xp + 2 * q);
            for (int r = 0; r < 4; ++r)
            {
                const V2 c0 = V2::load (g + 8 * q + 2 * r);
                const int s = (q - r) & 1;
                e[s][r] = V2::fmaL0 (e[s][r], x0, c0);
                o[s][r] = V2::fmaL1 (o[s][r], x0, c0);
            }
        }
        for (int r = 0; r < 4; ++r)
        {
            (e[0][r] + e[1][r]).store (dst + 4 * r);
            (o[0][r] + o[1][r]).store (dst + 4 * r + 2);
        }
    }
    /** One input (block remainder): the same groups (r = 0), the same partial-sum layout — byte-identical to the block path. */
    inline void upOne (const double* g, int Q, const double* xp, double* dst) noexcept
    {
        V2 e[2] = { V2::zero(), V2::zero() }, o[2] = { V2::zero(), V2::zero() };
        for (int q = 0; q < Q; ++q)
        {
            const V2 x = V2::load (xp + 2 * q), c = V2::load (g + 8 * q);
            e[q & 1] = V2::fmaL0 (e[q & 1], x, c);
            o[q & 1] = V2::fmaL1 (o[q & 1], x, c);
        }
        (e[0] + e[1]).store (dst);
        (o[0] + o[1]).store (dst + 2);
    }
    /** ×2 decimator in blocks of 4 outputs: g[q] = {h[d], h[d+2], h[d+4], h[d+6]}, d = N−1−q; 4 partial sums per output by
        (q − 2r) mod 4 — the tap index, not the position in the block. */
    inline void downBlock4 (const double* g, int Q, const double* xp, double* dst) noexcept
    {
        V2 a[4][4];
        for (int u = 0; u < 4; ++u)
            for (int r = 0; r < 4; ++r)
                a[u][r] = V2::zero();
        int q = 0;
        for (; q + 4 <= Q; q += 4)
            for (int u = 0; u < 4; ++u)
            {
                const V2 x = V2::load (xp + 2 * (q + u));
                const double* gg = g + 4 * (q + u);
                const V2 c01 = V2::load (gg), c23 = V2::load (gg + 2);
                a[u & 3][0] = V2::fmaL0 (a[u & 3][0], x, c01);
                a[(u + 2) & 3][1] = V2::fmaL1 (a[(u + 2) & 3][1], x, c01);
                a[u & 3][2] = V2::fmaL0 (a[u & 3][2], x, c23);
                a[(u + 2) & 3][3] = V2::fmaL1 (a[(u + 2) & 3][3], x, c23);
            }
        for (; q < Q; ++q)
        {
            const V2 x = V2::load (xp + 2 * q);
            const double* gg = g + 4 * q;
            const V2 c01 = V2::load (gg), c23 = V2::load (gg + 2);
            a[q & 3][0] = V2::fmaL0 (a[q & 3][0], x, c01);
            a[(q + 2) & 3][1] = V2::fmaL1 (a[(q + 2) & 3][1], x, c01);
            a[q & 3][2] = V2::fmaL0 (a[q & 3][2], x, c23);
            a[(q + 2) & 3][3] = V2::fmaL1 (a[(q + 2) & 3][3], x, c23);
        }
        for (int r = 0; r < 4; ++r)
            ((a[0][r] + a[1][r]) + (a[2][r] + a[3][r])).store (dst + 2 * r);
    }
    /** One output (block remainder): r = 0, partial sum q mod 4 — byte-identical to the block path. */
    inline void downOne (const double* g, int Q, const double* xp, double* dst) noexcept
    {
        V2 a[4] = { V2::zero(), V2::zero(), V2::zero(), V2::zero() };
        for (int q = 0; q < Q; ++q)
            a[q & 3] = V2::fmaL0 (a[q & 3], V2::load (xp + 2 * q), V2::load (g + 4 * q));
        ((a[0] + a[1]) + (a[2] + a[3])).store (dst);
    }
} // namespace

// Mono is the same stereo oversampling with a zero right lane (CPU load, 05.12): lanes are computed independently,
// so the mono result is byte-identical to the left channel of the stereo path, and the block convolution is faster than the old mono one.
void Oversampler::prepare (double baseRate, int factorLog2, int maxBlock, double passbandHz, double stopbandDb)
{
    st2.prepare (baseRate, factorLog2, maxBlock, passbandHz, stopbandDb);
    numStages = std::clamp (factorLog2, 0, 4);
    latency = st2.latencySamples();
    const size_t maxN = static_cast<size_t> (maxBlock) << numStages;
    zeros.assign (static_cast<size_t> (maxBlock), 0.0f);
    scratch.assign (static_cast<size_t> (maxBlock), 0.0f);
    mono.assign (maxN, 0.0);
    pairs.assign (2 * maxN, 0.0);
}

void Oversampler::reset() { st2.reset(); }

double* Oversampler::upsample (const float* in, int n) noexcept
{
    const double* p = st2.upsample (in, zeros.data(), n);
    const int len = n << numStages;
    for (int i = 0; i < len; ++i)
        mono[static_cast<size_t> (i)] = p[2 * i];
    return mono.data();
}

void Oversampler::downsample (double* buf, float* out, int n) noexcept
{
    const int len = n << numStages;
    for (int i = 0; i < len; ++i)
    {
        pairs[static_cast<size_t> (2 * i)] = buf[i];
        pairs[static_cast<size_t> (2 * i + 1)] = 0.0;
    }
    st2.downsample (pairs.data(), out, scratch.data(), n);
}

void StereoOversampler::prepare (double baseRate, int factorLog2, int maxBlock, double passbandHz, double stopbandDb)
{
    numStages = std::clamp (factorLog2, 0, 4);
    stages.assign (static_cast<size_t> (numStages), {});
    const auto hs = designStages (baseRate, numStages, passbandHz, stopbandDb);
    latency = 0;
    for (int j = 0; j < numStages; ++j)
    {
        auto& st = stages[static_cast<size_t> (j)];
        st.h = hs[static_cast<size_t> (j)];
        const size_t N = st.h.size();
        st.he.clear();
        st.ho.clear();
        for (size_t k = 0; k < N; ++k)
            (k % 2 == 0 ? st.he : st.ho).push_back (st.h[k]);
        const int Nn = static_cast<int> (N), Lh = static_cast<int> (st.he.size());
        auto at = [] (const std::vector<double>& v, int i) { return i >= 0 && i < static_cast<int> (v.size()) ? v[static_cast<size_t> (i)] : 0.0; };
        st.gUp.assign (static_cast<size_t> (8 * (Lh + 3)), 0.0);
        for (int q = 0; q < Lh + 3; ++q)
            for (int r = 0; r < 4; ++r)
            {
                const int d = Lh - 1 - q + r;
                st.gUp[static_cast<size_t> (8 * q + 2 * r)] = 2.0 * at (st.he, d);
                st.gUp[static_cast<size_t> (8 * q + 2 * r + 1)] = 2.0 * at (st.ho, d);
            }
        st.gDown.assign (static_cast<size_t> (4 * (Nn + 6)), 0.0);
        for (int q = 0; q < Nn + 6; ++q)
            for (int r = 0; r < 4; ++r)
                st.gDown[static_cast<size_t> (4 * q + r)] = at (st.h, Nn - 1 - q + 2 * r);
        st.linUp.assign (static_cast<size_t> (2 * (Lh - 1 + (maxBlock << j))), 0.0);
        st.linDown.assign (static_cast<size_t> (2 * (Nn - 1 + (maxBlock << (j + 1)))), 0.0);
        latency += static_cast<int> (N - 1) / (1 << (j + 1));
    }
    const size_t maxN = (static_cast<size_t> (maxBlock) << numStages) * 2;
    bufA.assign (maxN, 0.0);
    bufB.assign (maxN, 0.0);
    reset();
}

void StereoOversampler::reset()
{
    for (auto& st : stages)
    {
        std::fill (st.linUp.begin(), st.linUp.end(), 0.0);
        std::fill (st.linDown.begin(), st.linDown.end(), 0.0);
    }
}

double* StereoOversampler::upsample (const float* l, const float* r, int n) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        bufA[static_cast<size_t> (2 * i)] = l[i];
        bufA[static_cast<size_t> (2 * i + 1)] = r[i];
    }
    double* src = bufA.data();
    double* dst = bufB.data();
    int len = n;
    for (auto& st : stages)
    {
        const int Lh = static_cast<int> (st.he.size()), P = Lh - 1, Q = Lh + 3;
        double* lin = st.linUp.data();
        std::copy (src, src + 2 * len, lin + 2 * P);
        int i = 0;
        for (; i + 4 <= len; i += 4)
            upBlock4 (st.gUp.data(), Q, lin + 2 * (P + i - (Lh - 1)), dst + 4 * i);
        for (; i < len; ++i) // block remainder
            upOne (st.gUp.data(), Lh, lin + 2 * (P + i - (Lh - 1)), dst + 4 * i);
        std::copy (lin + 2 * len, lin + 2 * (len + P), lin);
        len *= 2;
        std::swap (src, dst);
    }
    return src;
}

void StereoOversampler::downsample (double* buf, float* outL, float* outR, int n) noexcept
{
    int len = n << numStages;
    for (int j = numStages - 1; j >= 0; --j)
    {
        auto& st = stages[static_cast<size_t> (j)];
        const int N = static_cast<int> (st.h.size()), P = N - 1, Q = N + 6;
        double* lin = st.linDown.data();
        std::copy (buf, buf + 2 * len, lin + 2 * P);
        const int nOut = len / 2;
        int i = 0;
        for (; i + 4 <= nOut; i += 4)
            downBlock4 (st.gDown.data(), Q, lin + 2 * (P + 2 * i - (N - 1)), buf + 2 * i);
        for (; i < nOut; ++i)
            downOne (st.gDown.data(), N, lin + 2 * (P + 2 * i - (N - 1)), buf + 2 * i);
        std::copy (lin + 2 * len, lin + 2 * (len + P), lin);
        len /= 2;
    }
    for (int i = 0; i < n; ++i)
    {
        outL[i] = static_cast<float> (buf[2 * i]);
        outR[i] = static_cast<float> (buf[2 * i + 1]);
    }
}
} // namespace pteq
