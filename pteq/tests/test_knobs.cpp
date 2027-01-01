// Knob moves must be click-free: a 1 kHz tone through the processor while a knob is dragged (a new value every block, as a host
// sends it). Clicks are broadband: the energy above 6 kHz in short frames must stay near the level with the knob at rest.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>

#include "test_helpers.h"

using namespace pteqtest;

namespace
{
constexpr double kFs = 48000.0;

pteq::Settings base()
{
    pteq::Settings s;
    s.modelVersion = 20;
    s.lowFreq = 3;
    s.highFreq = 3;
    return s;
}

/** Peak over 128-sample frames of the energy above 6 kHz (4th-order HPF), in dB re the tone, after 0.3 s. */
double clickDb (const std::vector<float>& y, double tone)
{
    // two cascaded 2nd-order Butterworth HPF sections at 6 kHz
    const double w = std::tan (3.14159265358979323846 * 6000.0 / kFs), q = 0.7071, n = 1.0 / (1.0 + w / q + w * w);
    const double b0 = n, b1 = -2.0 * n, b2 = n, a1 = 2.0 * (w * w - 1.0) * n, a2 = (1.0 - w / q + w * w) * n;
    std::vector<double> h (y.begin(), y.end());
    for (int pass = 0; pass < 2; ++pass)
    {
        double z1 = 0.0, z2 = 0.0;
        for (auto& v : h)
        {
            const double o = b0 * v + z1;
            z1 = b1 * v - a1 * o + z2;
            z2 = b2 * v - a2 * o;
            v = o;
        }
    }
    double peak = 0.0;
    for (size_t i = static_cast<size_t> (0.3 * kFs); i + 128 <= h.size(); i += 128)
    {
        double e = 0.0;
        for (size_t k = i; k < i + 128; ++k)
            e += h[k] * h[k];
        peak = std::max (peak, std::sqrt (e / 128.0));
    }
    return dB (peak / (tone / std::sqrt (2.0)));
}

/** 1.6 s of 100 Hz + 1 kHz tones at -24 dBFS each; at 0.4 s the knob is dragged 0 -> 1 -> 0 over dragS seconds (a new value each 128-sample block). */
/** fixed < 0: the knob is dragged; otherwise it stays at `fixed`. */
double dragClicks (const std::function<void (pteq::Settings&, double)>& set, double fixed, bool live, double dragS)
{
    pteq::Processor p;
    if (live)
        p.setMinInternalRate (96000.0);
    p.prepare (kFs, 128);
    const int n = static_cast<int> (1.6 * kFs);
    const double amp = std::pow (10.0, -24.0 / 20.0);
    std::vector<float> l (static_cast<size_t> (n)), r;
    for (int i = 0; i < n; ++i)
        l[static_cast<size_t> (i)] = static_cast<float> (amp * (std::sin (2.0 * 3.14159265358979323846 * 1000.0 * i / kFs) + std::sin (2.0 * 3.14159265358979323846 * 100.0 * i / kFs)));
    r = l;
    for (int i = 0; i < n; i += 128)
    {
        const double t = i / kFs, u = std::clamp ((t - 0.4) / dragS, 0.0, 1.0);
        pteq::Settings s = base();
        set (s, fixed < 0.0 ? (u < 0.5 ? 2.0 * u : 2.0 - 2.0 * u) : fixed);
        p.setSettings (s);
        float* ch[2] = { l.data() + i, r.data() + i };
        p.process (ch, 2, std::min (128, n - i));
    }
    return clickDb (l, amp);
}
} // namespace

TEST_CASE ("dragging any knob is click-free", "[knobs]")
{
    const std::pair<const char*, std::function<void (pteq::Settings&, double)>> knobs[] = {
        { "lfBoost", [] (pteq::Settings& s, double v) { s.lfBoost = v; } },
        { "lfAtten", [] (pteq::Settings& s, double v) { s.lfAtten = v; } },
        { "hfBoost", [] (pteq::Settings& s, double v) { s.hfBoost = v; } },
        { "hfQ", [] (pteq::Settings& s, double v) { s.hfBoost = 0.8; s.hfQ = v; } },
        { "hfAtten", [] (pteq::Settings& s, double v) { s.hfAtten = v; } },
        { "outputDb", [] (pteq::Settings& s, double v) { s.outputDb = -12.0 + 24.0 * v; } },
    };
    for (const bool live : { true, false })
        for (const double dragS : { 0.8, 0.1 })
            for (const auto& [name, set] : knobs)
            {
                double still = -300.0; // the knob at rest anywhere along the path: the tube harmonics above 6 kHz are there anyway
                for (const double v : { 0.0, 0.25, 0.5, 0.75, 1.0 })
                    still = std::max (still, dragClicks (set, v, live, dragS));
                const double moving = dragClicks (set, -1.0, live, dragS);
                std::printf ("%s drag %.1f s  knob %-9s at rest %7.1f dB, dragged %7.1f dB\n", live ? "Live  " : "Render", dragS, name, still, moving);
                INFO ((live ? "Live " : "Render ") << dragS << " s " << name << ": at rest " << still << " dB, dragged " << moving << " dB");
                CHECK (moving < std::max (still, -100.0) + 6.0);
            }
}

// When a gliding knob arrives in the middle of a block, the network is designed for the target once. It used to be designed
// again every two samples up to the end of the block: with 2048 samples such a block took twice the time there is for it.
TEST_CASE ("a knob arriving at its target costs one design", "[knobs]")
{
    for (const int block : { 128, 512, 2048, 8192 })
        for (const double step : { 0.001, 0.05, 1.0 })
        {
            pteq::Processor p;
            p.setMinInternalRate (96000.0);
            p.prepare (kFs, block);
            std::vector<float> l (static_cast<size_t> (block)), r (l);
            float* ch[2] = { l.data(), r.data() };
            pteq::Settings s = base();
            s.lfBoost = 0.0;
            p.setSettings (s);
            p.process (ch, 2, block);
            const int before = p.fullDesignCount();
            s.lfBoost = step;
            p.setSettings (s);
            for (int i = 0; i < 24000; i += block)
                p.process (ch, 2, block);
            INFO ("block " << block << ", step " << step);
            CHECK (p.fullDesignCount() - before == 1);
        }
}

// A broken plug-in upstream can send NaN or infinity for a moment, or an absurd level: the model must play normally afterwards.
TEST_CASE ("a non-finite or absurd input does not stay in the model", "[knobs]")
{
    for (const bool live : { true, false })
        for (const float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), 3.0e38f })
            for (const double driveDb : { 0.0, 24.0 })
            {
                pteq::Processor p, clean;
                std::vector<float> a (256), b (256), ca (256), cb (256);
                double err = 0.0, sig = 0.0;
                bool finite = true;
                for (auto* q : { &p, &clean })
                {
                    if (live)
                        q->setMinInternalRate (96000.0);
                    q->prepare (kFs, 256);
                    pteq::Settings s = base();
                    s.lfBoost = 0.5;
                    q->setSettings (s);
                    pteq::Processor::Extras e;
                    e.driveDb = driveDb;
                    q->setExtras (e);
                }
                for (int k = 0; k < 800; ++k)
                {
                    for (int i = 0; i < 256; ++i)
                        a[(size_t) i] = b[(size_t) i] = ca[(size_t) i] = cb[(size_t) i] = 0.1f * (float) std::sin (0.05 * (k * 256 + i));
                    if (k == 20)
                        a[100] = b[7] = bad;
                    float* x[2] = { a.data(), b.data() };
                    float* y[2] = { ca.data(), cb.data() };
                    p.process (x, 2, 256);
                    clean.process (y, 2, 256);
                    for (int i = 0; i < 256; ++i)
                    {
                        finite = finite && std::isfinite (a[(size_t) i]) && std::isfinite (b[(size_t) i]);
                        if (k > 700)
                            err += std::pow (a[(size_t) i] - ca[(size_t) i], 2), sig += std::pow (ca[(size_t) i], 2);
                    }
                }
                INFO ("live " << live << ", input " << bad << ", drive " << driveDb);
                CHECK (finite);
                CHECK (10.0 * std::log10 (err / sig + 1e-30) < -60.0);
            }
}
