// The WDF implementation of pteq against an analog model of the same network (identical component values).
// Checks the discretisation (WDF + oversampling + LC pre-warping), not closeness to the original —
// that is the job of the measurement pipeline (tools/compare.py).
#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <string>

#include "analog_model.h"
#include "test_helpers.h"

using namespace pteqtest;

namespace
{
struct Case
{
    std::string name;
    pteq::Settings s;
};

std::vector<Case> cases()
{
    std::vector<Case> c;
    const pteq::Settings flat;
    c.push_back ({ "flat", flat });
    for (int lf = 0; lf < 4; ++lf)
    {
        auto s = flat;
        s.lowFreq = lf;
        s.lfBoost = 1.0;
        c.push_back ({ "lf boost 10 @" + std::to_string (lf), s });
        s.lfAtten = 1.0;
        c.push_back ({ "lf boost 10 + atten 10 @" + std::to_string (lf), s });
        s.lfBoost = 0.0;
        c.push_back ({ "lf atten 10 @" + std::to_string (lf), s });
    }
    for (int hf = 0; hf < 7; ++hf)
        for (double q : { 0.0, 1.0 })
        {
            auto s = flat;
            s.highFreq = hf;
            s.hfBoost = 1.0;
            s.hfQ = q;
            c.push_back ({ "hf boost 10 @" + std::to_string (hf) + " q" + std::to_string (q), s });
        }
    for (int ha = 0; ha < 3; ++ha)
    {
        auto s = flat;
        s.hfAttenFreq = ha;
        s.hfAtten = 1.0;
        c.push_back ({ "hf atten 10 @" + std::to_string (ha), s });
    }
    auto byp = flat;
    byp.enable = false;
    c.push_back ({ "enable out", byp });
    return c;
}

/** Maximum |H| deviation in dB: in the 30 Hz – 15 kHz band and at the edges 20–30 Hz, 15–20 kHz. */
std::pair<double, double> maxError (double sr, const pteq::Settings& s)
{
    pteq::Processor p;
    p.prepare (sr, 512);
    p.setSettings (s);
    const auto h = impulseResponse (p, 1 << 17);
    double core = 0, edge = 0;
    for (double f = 20.0; f <= 20000.0; f *= std::pow (2.0, 1.0 / 24.0))
    {
        const auto hd = dft (h, sr, f, p.latencySamples());
        const auto ha = analogResponse (s, f);
        // the phase must match too: an inverted polarity is invisible in the magnitude
        const double phaseDeg = std::abs (std::arg (hd / ha)) * 180.0 / 3.14159265358979323846;
        INFO ("f " << f << " Hz, phase diff " << phaseDeg << " deg");
        REQUIRE (phaseDeg < 2.0);
        const double e = std::abs (dB (std::abs (hd)) - dB (std::abs (ha)));
        if (f >= 30.0 && f <= 15000.0)
            core = std::max (core, e);
        else
            edge = std::max (edge, e);
    }
    return { core, edge };
}
} // namespace

TEST_CASE ("WDF network matches the analog model", "[network]")
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        double worstCore = 0, worstEdge = 0;
        std::string worstName;
        for (const auto& c : cases())
        {
            const auto [core, edge] = maxError (sr, c.s);
            if (core > worstCore)
                worstName = c.name;
            worstCore = std::max (worstCore, core);
            worstEdge = std::max (worstEdge, edge);
            INFO (c.name << " @ " << sr << ": 30-15k " << core << " dB, edges " << edge << " dB");
            CHECK (core <= 0.05);
            CHECK (edge <= 0.1);
        }
        std::printf ("sr %.0f: worst 30-15k %.4f dB (%s), edges %.4f dB\n", sr, worstCore, worstName.c_str(), worstEdge);
    }
}

TEST_CASE ("debug: error curve", "[.debug]")
{
    pteq::Settings s;
    s.highFreq = 6;
    s.hfBoost = 1.0;
    s.hfQ = 0.0;
    for (double sr : { 48000.0 })
    {
        pteq::Processor p;
        p.prepare (sr, 512);
        p.setSettings (s);
        const auto h = impulseResponse (p, 1 << 16);
        for (double f : { 1000.0, 4000.0, 8000.0, 10000.0, 12000.0, 14000.0, 15000.0, 16000.0, 17000.0, 18000.0, 20000.0 })
        {
            const double d = dB (std::abs (dft (h, sr, f, p.latencySamples())));
            const double a = dB (std::abs (analogResponse (s, f)));
            std::printf ("f %6.0f  wdf %8.3f  analog %8.3f  diff %+.3f\n", f, d, a, d - a);
        }
    }
}
