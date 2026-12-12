// Reference circuit model of the output stage (core_dsp/reference/pteq_circuit, iteration 36):
// operating point from the factory schematic, gain normalisation, LF roll-off exactly first order at fh (measured on the original).
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <vector>

#include "pteq_circuit.h"

using Catch::Matchers::WithinAbs;

namespace
{
constexpr double kPi = 3.14159265358979323846;

std::complex<double> response (pteq::Circuit& c, double f, double fs, double amp)
{
    const int per = static_cast<int> (std::lround (fs / f));
    const int n = per * 8;
    std::complex<double> acc { 0.0, 0.0 }, ref { 0.0, 0.0 };
    for (int i = 0; i < n; ++i)
    {
        const double x = amp * std::sin (2.0 * kPi * f * i / fs);
        const double y = c.process (x);
        if (i >= per * 6)
        {
            const std::complex<double> w = std::polar (1.0, -2.0 * kPi * f * i / fs);
            acc += y * w;
            ref += x * w;
        }
    }
    return acc / ref;
}
} // namespace

TEST_CASE ("reference circuit: operating point from the factory schematic", "[reference]")
{
    pteq::Circuit c;
    c.prepare (192000.0, {});
    double o[pteq::Circuit::kProbe];
    c.probe (o);
    CHECK_THAT (o[0], WithinAbs (1.3, 0.2));    // 12AX7 cathode (+1.3 V per schematic)
    CHECK_THAT (o[3], WithinAbs (145.0, 10.0)); // 12AX7 plate (+140 V)
    CHECK_THAT (o[9], WithinAbs (40.0, 1.0));   // 12AU7 cathode (+40 V)
    CHECK_THAT (o[7], WithinAbs (31.0, 0.1));   // 12AU7 grid (+31 V)
}

TEST_CASE ("reference circuit: mid-band gain = 1, LF is first order at fh", "[reference]")
{
    pteq::CircuitParams p;
    p.gin = 1.0;
    // iteration 37: also with 12AU7 side imbalance (different cathode rest values) — the cathodes used to be pulled to a common potential
    p.imb = GENERATE (0.0, 0.1);
    p.nt = 0.015; // weak feedback, as in the original (measured: ~9–13 dB)
    {
        pteq::Circuit c;
        c.prepare (96000.0, p);
        const auto h = response (c, 1000.0, 96000.0, 0.01);
        CHECK_THAT (std::abs (h), WithinAbs (1.0, 2e-3));
    }
    for (const double f : { 0.25, 1.0, 4.0 })
    {
        pteq::Circuit c;
        c.prepare (2000.0, p);
        const auto h = response (c, f, 2000.0, 0.01);
        const auto hp = std::complex<double> (0.0, f) / std::complex<double> (p.fh, f); // jf / (fh + jf)
        CHECK_THAT (20.0 * std::log10 (std::abs (h) / std::abs (hp)), WithinAbs (0.0, 0.08)); // 0.25 Hz: 8 periods — ~0.06 dB of incomplete settling
        CHECK_THAT (std::arg (h / hp) * 180.0 / kPi, WithinAbs (0.0, 0.2));
    }
}
