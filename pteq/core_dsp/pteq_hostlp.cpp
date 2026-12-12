#include "pteq_hostlp.h"

#include <algorithm>
#include <cmath>

#include "simd2.h"

namespace pteq
{
namespace
{
    // shape of the reference LPF (pink noise at 96 kHz, cross-spectrum; dB relative to 20 kHz) — `reference-fit`, iteration 169
    constexpr double kHz[] = { 20000, 20500, 21000, 21500, 22000, 22500, 23000, 23500, 24000, 24500, 25000, 25500, 26000,
                               26500, 27000, 27500, 28000, 28500, 29000, 29500, 30000, 30500, 31000, 31500, 32000 };
    constexpr double kDb[] = { -0.13, -0.23, -0.27, -0.26, -0.25, -0.36, -0.47, -0.71, -1.21, -2.03, -3.30, -4.96, -7.39,
                               -10.67, -14.70, -19.75, -25.95, -33.50, -42.49, -53.45, -66.64, -82.78, -104.05, -132.30,
                               -146.58 };
    constexpr int kPts = static_cast<int> (sizeof (kHz) / sizeof (kHz[0]));

    double besselI0 (double x) noexcept
    {
        double s = 1.0, t = 1.0;
        for (int k = 1; k < 64; ++k)
        {
            t *= (x / (2.0 * k)) * (x / (2.0 * k));
            s += t;
            if (t < 1e-17 * s)
                break;
        }
        return s;
    }
} // namespace

double HostLowpass::targetGain (double hz) noexcept
{
    if (hz <= kHz[0])
        return 1.0;
    if (hz >= kHz[kPts - 1])
        return std::pow (10.0, -150.0 / 20.0);
    int i = 0;
    while (kHz[i + 1] < hz)
        ++i;
    const double t = (hz - kHz[i]) / (kHz[i + 1] - kHz[i]);
    const double db = (kDb[i] + t * (kDb[i + 1] - kDb[i])) - kDb[0];
    return std::pow (10.0, db / 20.0);
}

void HostLowpass::prepare (double sampleRate, int maxBlockSize, int numChannels)
{
    taps.clear();
    hist.clear();
    maxBlock = maxBlockSize;
    if (sampleRate <= 50000.0)
        return;
    // length ~2.67 ms (96 kHz — 257 taps), Kaiser window β = 6: passband to 20 kHz ±0.03 dB, shape down to −40 dB ±0.9 dB
    int N = static_cast<int> (std::lround (sampleRate * 257.0 / 96000.0));
    N |= 1;
    const int M = (N - 1) / 2;
    constexpr double beta = 6.0;
    const double i0b = besselI0 (beta);
    // h[k] = (2/fs)·∫0^{fs/2} A(f)·cos(2π f k / fs) df — trapezoids on a 1 Hz grid up to the last table node (above that a −150 dB floor)
    const double fTop = std::min (sampleRate / 2.0, kHz[kPts - 1]);
    const int G = static_cast<int> (fTop);
    std::vector<double> A (static_cast<size_t> (G) + 1);
    for (int g = 0; g <= G; ++g)
        A[static_cast<size_t> (g)] = targetGain (g);
    taps.assign (static_cast<size_t> (N), 0.0);
    constexpr double pi = 3.14159265358979323846;
    for (int k = 0; k <= M; ++k)
    {
        const double w = 2.0 * pi * k / sampleRate;
        double s = 0.5 * (A[0] + A[static_cast<size_t> (G)] * std::cos (w * G));
        for (int g = 1; g < G; ++g)
            s += A[static_cast<size_t> (g)] * std::cos (w * g);
        const double r = static_cast<double> (k) / M;
        const double win = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
        taps[static_cast<size_t> (M + k)] = taps[static_cast<size_t> (M - k)] = s * 2.0 / sampleRate * win;
    }
    double sum = 0.0;
    for (double t : taps)
        sum += t;
    for (double& t : taps)
        t /= sum;
    hist.assign (static_cast<size_t> (numChannels), std::vector<double> (static_cast<size_t> (N - 1 + maxBlockSize), 0.0));
}

void HostLowpass::reset() noexcept
{
    for (auto& h : hist)
        std::fill (h.begin(), h.end(), 0.0);
}

void HostLowpass::process (float* x, int ch, int n) noexcept
{
    if (taps.empty())
        return;
    auto& h = hist[static_cast<size_t> (ch)];
    const int N = static_cast<int> (taps.size()), M = (N - 1) / 2;
    double* b = h.data();
    for (int i = 0; i < n; ++i)
        b[N - 1 + i] = x[i];
    const double* c = taps.data();
    (void) M;
    using namespace simd;
    const int N8 = (N - 1) & ~7; // convolution over all taps: 4 accumulators of 2 doubles (SIMD), the tail in scalar
    for (int i = 0; i < n; ++i)
    {
        const double* p = b + i; // p[0..N-1] — the window, p[N-1] — the current sample
        D2 a0 = set1 (0.0), a1 = a0, a2 = a0, a3 = a0;
        for (int k = 0; k < N8; k += 8)
        {
            a0 = a0 + load (c + k) * load (p + k);
            a1 = a1 + load (c + k + 2) * load (p + k + 2);
            a2 = a2 + load (c + k + 4) * load (p + k + 4);
            a3 = a3 + load (c + k + 6) * load (p + k + 6);
        }
        const D2 a = (a0 + a1) + (a2 + a3);
        double s = lane (a, 0) + lane (a, 1);
        for (int k = N8; k < N; ++k)
            s += c[k] * p[k];
        x[i] = static_cast<float> (s);
    }
    std::copy (b + n, b + n + N - 1, b);
}
} // namespace pteq
