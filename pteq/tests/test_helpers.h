#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "pteq_processor.h"

namespace pteqtest
{
/** Impulse response of the processor (channel 0), length n. The impulse is small (1e-4) to test the linear part:
    the tube/transformer nonlinearity at this level is below -150 dB. */
inline std::vector<double> impulseResponse (pteq::Processor& p, int n, int block = 512)
{
    constexpr float amp = 1.0e-4f;
    std::vector<float> left (static_cast<size_t> (n), 0.0f), right (static_cast<size_t> (n), 0.0f);
    left[0] = amp;
    right[0] = amp;
    for (int i = 0; i < n; i += block)
    {
        float* ch[2] = { left.data() + i, right.data() + i };
        p.process (ch, 2, std::min (block, n - i));
    }
    std::vector<double> h (left.begin(), left.end());
    for (auto& v : h)
        v /= amp;
    return h;
}

/** Complex response from the IR at frequency f, latency removed. */
inline std::complex<double> dft (const std::vector<double>& h, double sr, double f, int latency)
{
    const double w = 2.0 * 3.14159265358979323846 * f / sr;
    std::complex<double> acc = 0.0;
    for (size_t n = 0; n < h.size(); ++n)
        acc += h[n] * std::polar (1.0, -w * (static_cast<double> (n) - latency));
    return acc;
}

inline double dB (double x) { return 20.0 * std::log10 (std::max (x, 1e-30)); }
} // namespace pteqtest
