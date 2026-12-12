#pragma once
// A pair of doubles [L, R] in one SIMD register (SSE2 / NEON / scalar). The semantics repeat the scalar code
// byte for byte: no fused multiply-add, max/min/clamp behave like std::max/std::min/std::clamp (via compare and
// select, including the sign of zero), abs clears the sign bit.

#if defined(_M_X64) || defined(__SSE2__)
    #include <emmintrin.h>
    #define PTEQ_SIMD2_SSE2 1
#elif defined(__ARM_NEON) || defined(__aarch64__)
    #include <arm_neon.h>
    #define PTEQ_SIMD2_NEON 1
#endif

namespace pteq::simd
{
struct D2
{
#if PTEQ_SIMD2_SSE2
    __m128d v;
    using M = __m128d;
#elif PTEQ_SIMD2_NEON
    float64x2_t v;
    using M = uint64x2_t;
#else
    double a[2];
    struct M
    {
        bool b[2];
    };
#endif
};

#if PTEQ_SIMD2_SSE2
inline D2 load (const double* p) noexcept { return { _mm_loadu_pd (p) }; }
inline void store (double* p, D2 x) noexcept { _mm_storeu_pd (p, x.v); }
inline D2 set1 (double a) noexcept { return { _mm_set1_pd (a) }; }
inline D2 set2 (double l, double r) noexcept { return { _mm_set_pd (r, l) }; }
inline double lane (D2 x, int i) noexcept
{
    alignas (16) double t[2];
    _mm_store_pd (t, x.v);
    return t[i];
}
inline D2 operator+ (D2 a, D2 b) noexcept { return { _mm_add_pd (a.v, b.v) }; }
inline D2 operator- (D2 a, D2 b) noexcept { return { _mm_sub_pd (a.v, b.v) }; }
inline D2 operator* (D2 a, D2 b) noexcept { return { _mm_mul_pd (a.v, b.v) }; }
inline D2 operator/ (D2 a, D2 b) noexcept { return { _mm_div_pd (a.v, b.v) }; }
inline D2 operator- (D2 a) noexcept { return { _mm_xor_pd (a.v, _mm_set1_pd (-0.0)) }; }
inline D2::M operator< (D2 a, D2 b) noexcept { return _mm_cmplt_pd (a.v, b.v); }
inline D2::M operator> (D2 a, D2 b) noexcept { return _mm_cmpgt_pd (a.v, b.v); }
inline D2::M operator>= (D2 a, D2 b) noexcept { return _mm_cmpge_pd (a.v, b.v); }
inline D2 select (D2::M m, D2 a, D2 b) noexcept { return { _mm_or_pd (_mm_and_pd (m, a.v), _mm_andnot_pd (m, b.v)) }; }
inline D2 abs (D2 a) noexcept { return { _mm_andnot_pd (_mm_set1_pd (-0.0), a.v) }; }
/** [a0, b0] and [a1, b1] */
inline D2 zipLo (D2 a, D2 b) noexcept { return { _mm_unpacklo_pd (a.v, b.v) }; }
inline D2 zipHi (D2 a, D2 b) noexcept { return { _mm_unpackhi_pd (a.v, b.v) }; }
#elif PTEQ_SIMD2_NEON
inline D2 load (const double* p) noexcept { return { vld1q_f64 (p) }; }
inline void store (double* p, D2 x) noexcept { vst1q_f64 (p, x.v); }
inline D2 set1 (double a) noexcept { return { vdupq_n_f64 (a) }; }
inline D2 set2 (double l, double r) noexcept { return { vsetq_lane_f64 (r, vdupq_n_f64 (l), 1) }; }
inline double lane (D2 x, int i) noexcept { return i == 0 ? vgetq_lane_f64 (x.v, 0) : vgetq_lane_f64 (x.v, 1); }
inline D2 operator+ (D2 a, D2 b) noexcept { return { vaddq_f64 (a.v, b.v) }; }
inline D2 operator- (D2 a, D2 b) noexcept { return { vsubq_f64 (a.v, b.v) }; }
inline D2 operator* (D2 a, D2 b) noexcept { return { vmulq_f64 (a.v, b.v) }; }
inline D2 operator/ (D2 a, D2 b) noexcept { return { vdivq_f64 (a.v, b.v) }; }
inline D2 operator- (D2 a) noexcept { return { vnegq_f64 (a.v) }; }
inline D2::M operator< (D2 a, D2 b) noexcept { return vcltq_f64 (a.v, b.v); }
inline D2::M operator> (D2 a, D2 b) noexcept { return vcgtq_f64 (a.v, b.v); }
inline D2::M operator>= (D2 a, D2 b) noexcept { return vcgeq_f64 (a.v, b.v); }
inline D2 select (D2::M m, D2 a, D2 b) noexcept { return { vbslq_f64 (m, a.v, b.v) }; }
inline D2 abs (D2 a) noexcept { return { vabsq_f64 (a.v) }; }
/** [a0, b0] and [a1, b1] */
inline D2 zipLo (D2 a, D2 b) noexcept { return { vzip1q_f64 (a.v, b.v) }; }
inline D2 zipHi (D2 a, D2 b) noexcept { return { vzip2q_f64 (a.v, b.v) }; }
#else
inline D2 load (const double* p) noexcept { return { { p[0], p[1] } }; }
inline void store (double* p, D2 x) noexcept
{
    p[0] = x.a[0];
    p[1] = x.a[1];
}
inline D2 set1 (double a) noexcept { return { { a, a } }; }
inline D2 set2 (double l, double r) noexcept { return { { l, r } }; }
inline double lane (D2 x, int i) noexcept { return x.a[i]; }
inline D2 operator+ (D2 a, D2 b) noexcept { return { { a.a[0] + b.a[0], a.a[1] + b.a[1] } }; }
inline D2 operator- (D2 a, D2 b) noexcept { return { { a.a[0] - b.a[0], a.a[1] - b.a[1] } }; }
inline D2 operator* (D2 a, D2 b) noexcept { return { { a.a[0] * b.a[0], a.a[1] * b.a[1] } }; }
inline D2 operator/ (D2 a, D2 b) noexcept { return { { a.a[0] / b.a[0], a.a[1] / b.a[1] } }; }
inline D2 operator- (D2 a) noexcept { return { { -a.a[0], -a.a[1] } }; }
inline D2::M operator< (D2 a, D2 b) noexcept { return { { a.a[0] < b.a[0], a.a[1] < b.a[1] } }; }
inline D2::M operator> (D2 a, D2 b) noexcept { return { { a.a[0] > b.a[0], a.a[1] > b.a[1] } }; }
inline D2::M operator>= (D2 a, D2 b) noexcept { return { { a.a[0] >= b.a[0], a.a[1] >= b.a[1] } }; }
inline D2 select (D2::M m, D2 a, D2 b) noexcept { return { { m.b[0] ? a.a[0] : b.a[0], m.b[1] ? a.a[1] : b.a[1] } }; }
inline D2 abs (D2 a) noexcept { return { { a.a[0] < 0.0 || (a.a[0] == 0.0 && 1.0 / a.a[0] < 0.0) ? -a.a[0] : a.a[0],
                                           a.a[1] < 0.0 || (a.a[1] == 0.0 && 1.0 / a.a[1] < 0.0) ? -a.a[1] : a.a[1] } }; }
/** [a0, b0] and [a1, b1] */
inline D2 zipLo (D2 a, D2 b) noexcept { return { { a.a[0], b.a[0] } }; }
inline D2 zipHi (D2 a, D2 b) noexcept { return { { a.a[1], b.a[1] } }; }
#endif

inline D2 operator+ (D2 a, double b) noexcept { return a + set1 (b); }
inline D2 operator+ (double a, D2 b) noexcept { return set1 (a) + b; }
inline D2 operator- (D2 a, double b) noexcept { return a - set1 (b); }
inline D2 operator- (double a, D2 b) noexcept { return set1 (a) - b; }
inline D2 operator* (D2 a, double b) noexcept { return a * set1 (b); }
inline D2 operator* (double a, D2 b) noexcept { return set1 (a) * b; }
inline D2 operator/ (D2 a, double b) noexcept { return a / set1 (b); }
/** std::max (a, b): a < b ? b : a */
inline D2 max (D2 a, D2 b) noexcept { return select (a < b, b, a); }
/** std::min (a, b): b < a ? b : a */
inline D2 min (D2 a, D2 b) noexcept { return select (b < a, b, a); }
/** std::clamp (v, lo, hi): v < lo ? lo : (hi < v ? hi : v) */
inline D2 clamp (D2 v, D2 lo, D2 hi) noexcept { return select (v < lo, lo, select (hi < v, hi, v)); }
/** A scalar function per lane (tables). */
template <typename F>
inline D2 perLane (D2 x, F&& f) noexcept
{
    return set2 (f (lane (x, 0)), f (lane (x, 1)));
}
} // namespace pteq::simd
