// Extra features (the reference does not have them): Mix, Drive, stereo modes. The main rule — at the default values
// the sound is byte-identical to before; the dry signal is exactly latency-aligned; lossless M/S; click-free transitions.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

#include "alloc_guard.h"
#include "test_helpers.h"

using namespace pteqtest;
using Mode = pteq::Processor::StereoMode;

namespace
{
std::vector<float> noise (int n, unsigned seed, float amp = 0.25f)
{
    std::mt19937 g (seed);
    std::normal_distribution<float> d (0.0f, amp);
    std::vector<float> v (static_cast<size_t> (n));
    for (auto& x : v)
        x = d (g);
    return v;
}

pteq::Settings boosted()
{
    pteq::Settings s;
    s.modelVersion = 20;
    s.lowFreq = 3;
    s.lfBoost = 1.0;
    s.hfBoost = 0.8;
    s.hfAtten = 0.3;
    s.outputDb = 3.0;
    return s;
}

/** Stereo render in blocks; extrasAt(i) — extra features before block i. */
template <typename F>
void render (pteq::Processor& p, std::vector<float>& l, std::vector<float>& r, int block, F extrasAt)
{
    const int n = static_cast<int> (l.size());
    for (int i = 0, b = 0; i < n; i += block, ++b)
    {
        p.setExtras (extrasAt (b));
        float* ch[2] = { l.data() + i, r.data() + i };
        p.process (ch, 2, std::min (block, n - i));
    }
}

double maxAbsDiffDb (const std::vector<float>& a, const std::vector<double>& b, size_t from, double ref)
{
    double m = 0.0;
    for (size_t i = from; i < a.size(); ++i)
        m = std::max (m, std::abs (a[i] - b[i]));
    return dB (m / ref);
}
} // namespace

TEST_CASE ("extras at defaults: sound byte-identical to before", "[extras]")
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        pteq::Processor a, b;
        a.prepare (sr, 256);
        b.prepare (sr, 256);
        a.setSettings (boosted());
        b.setSettings (boosted());
        auto l1 = noise (20000, 1, 0.5f), r1 = noise (20000, 2, 0.5f);
        auto l2 = l1, r2 = r1;
        {
            float* ch[2] = { l1.data(), r1.data() };
            for (int i = 0; i < 20000; i += 256)
            {
                float* c2[2] = { ch[0] + i, ch[1] + i };
                a.process (c2, 2, std::min (256, 20000 - i));
            }
        }
        render (b, l2, r2, 256, [] (int) { return pteq::Processor::Extras {}; });
        CHECK (l1 == l2);
        CHECK (r1 == r2);
    }
}

TEST_CASE ("Mix 0 %: output = input delayed by latency (<= -120 dB), in every stereo mode", "[extras]")
{
    for (int mode = 0; mode < 5; ++mode)
    {
        pteq::Processor p;
        p.prepare (48000.0, 512);
        p.setSettings (boosted());
        pteq::Processor::Extras e;
        e.mix = 0.0;
        e.driveDb = 6.0;
        e.mode = static_cast<Mode> (mode);
        p.setExtras (e);
        p.reset(); // straight to the target
        auto l = noise (30000, 3), r = noise (30000, 4);
        const auto l0 = l, r0 = r;
        render (p, l, r, 333, [&] (int) { return e; });
        const int L = p.latencySamples();
        std::vector<double> dl (l.size(), 0.0), dr (r.size(), 0.0);
        for (size_t i = static_cast<size_t> (L); i < l.size(); ++i)
        {
            dl[i] = l0[i - static_cast<size_t> (L)];
            dr[i] = r0[i - static_cast<size_t> (L)];
        }
        CHECK (maxAbsDiffDb (l, dl, 0, 0.25) <= -120.0);
        CHECK (maxAbsDiffDb (r, dr, 0, 0.25) <= -120.0);
    }
}

TEST_CASE ("Mix 50 %: dry and processed are aligned — no comb filtering (±0.05 dB of the prediction)", "[extras]")
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        pteq::Processor wet, half;
        for (auto* p : { &wet, &half })
        {
            p->prepare (sr, 512);
            pteq::Settings s;
            s.modelVersion = 20;
            p->setSettings (s);
        }
        pteq::Processor::Extras e;
        e.mix = 0.5;
        half.setExtras (e);
        half.reset();
        const int n = 1 << 15;
        const auto hw = impulseResponse (wet, n), hh = impulseResponse (half, n);
        const int L = wet.latencySamples();
        for (double f : { 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 19000.0 })
        {
            const auto w = dft (hw, sr, f, L);
            const auto expect = 0.5 * w + 0.5; // a perfectly aligned dry signal
            const auto got = dft (hh, sr, f, L);
            CHECK (std::abs (dB (std::abs (got)) - dB (std::abs (expect))) < 0.05);
            // and dry and processed are almost in phase: a comb notch is ruled out
            CHECK (std::abs (std::arg (w)) < 0.35);
        }
    }
}

TEST_CASE ("Drive: small signal unchanged, saturation grows to the right and falls to the left", "[extras]")
{
    // small signal: the level compensation is exact
    pteq::Processor a, b;
    for (auto* p : { &a, &b })
    {
        p->prepare (48000.0, 512);
        p->setSettings (boosted());
    }
    pteq::Processor::Extras e;
    e.driveDb = 12.0;
    b.setExtras (e);
    b.reset();
    const auto ha = impulseResponse (a, 1 << 14), hb = impulseResponse (b, 1 << 14);
    double err = 0.0, ref = 0.0;
    for (size_t i = 0; i < ha.size(); ++i)
    {
        err += (ha[i] - hb[i]) * (ha[i] - hb[i]);
        ref += ha[i] * ha[i];
    }
    CHECK (10.0 * std::log10 (err / ref) < -60.0);

    // 100 Hz, 0 dBFS, flat: distortion level (residual after removing the fundamental) versus drive
    auto thd = [] (double driveDb) {
        pteq::Processor p;
        p.prepare (48000.0, 512);
        pteq::Settings s;
        s.modelVersion = 20;
        p.setSettings (s);
        pteq::Processor::Extras x;
        x.driveDb = driveDb;
        p.setExtras (x);
        p.reset();
        const int n = 48000;
        std::vector<float> l (static_cast<size_t> (n)), r;
        for (int i = 0; i < n; ++i)
            l[static_cast<size_t> (i)] = static_cast<float> (std::sin (2.0 * 3.14159265358979 * 100.0 * i / 48000.0));
        r = l;
        render (p, l, r, 512, [&] (int) { return x; });
        // fundamental over the last 0.5 s (an integer number of periods), the residual is everything else
        double c = 0.0, s2 = 0.0, tot = 0.0;
        for (int i = n / 2; i < n; ++i)
        {
            const double w = 2.0 * 3.14159265358979 * 100.0 * i / 48000.0;
            c += l[static_cast<size_t> (i)] * std::cos (w);
            s2 += l[static_cast<size_t> (i)] * std::sin (w);
            tot += static_cast<double> (l[static_cast<size_t> (i)]) * l[static_cast<size_t> (i)];
        }
        const double m = n / 2;
        const double amp = 2.0 / m * std::sqrt (c * c + s2 * s2); // fundamental amplitude; DC and the rest are the residual
        const double fundE = amp * amp / 2.0 * m;
        return 10.0 * std::log10 (std::max (1e-30, tot - fundE) / tot);
    };
    const double t0 = thd (0.0), tp = thd (12.0), tm = thd (-12.0), tpp = thd (24.0);
    CHECK (tp > t0 + 6.0);
    CHECK (tm < t0 - 6.0);
    CHECK (tpp > tp + 6.0); // +24 limit (12.12): saturation keeps growing
    CHECK (std::isfinite (tpp));
}

TEST_CASE ("stereo modes: the unprocessed part passes unchanged (<= -120 dB)", "[extras]")
{
    for (int mode = 1; mode < 5; ++mode)
    {
        pteq::Processor p;
        p.prepare (48000.0, 512);
        p.setSettings (boosted());
        pteq::Processor::Extras e;
        e.mode = static_cast<Mode> (mode);
        p.setExtras (e);
        p.reset();
        auto l = noise (30000, 5), r = noise (30000, 6);
        const auto l0 = l, r0 = r;
        render (p, l, r, 512, [&] (int) { return e; });
        const size_t L = static_cast<size_t> (p.latencySamples());
        std::vector<double> want (l.size(), 0.0);
        std::vector<float> got (l.size(), 0.0f);
        for (size_t i = L; i < l.size(); ++i)
        {
            const double dl = l0[i - L], dr = r0[i - L];
            switch (static_cast<Mode> (mode))
            {
                case Mode::Mid: want[i] = (dl - dr) * 0.5; got[i] = (l[i] - r[i]) * 0.5f; break;
                case Mode::Side: want[i] = (dl + dr) * 0.5; got[i] = (l[i] + r[i]) * 0.5f; break;
                case Mode::Left: want[i] = dr; got[i] = r[i]; break;
                case Mode::Right: want[i] = dl; got[i] = l[i]; break;
                default: break;
            }
        }
        CHECK (maxAbsDiffDb (got, want, L, 0.25) <= -120.0);
        // the processed part is really processed
        double diff = 0.0;
        for (size_t i = L; i < l.size(); ++i)
        {
            const double proc = static_cast<Mode> (mode) == Mode::Mid ? (l[i] + r[i]) * 0.5 - (l0[i - L] + r0[i - L]) * 0.5
                                : static_cast<Mode> (mode) == Mode::Side ? (l[i] - r[i]) * 0.5 - (l0[i - L] - r0[i - L]) * 0.5
                                : static_cast<Mode> (mode) == Mode::Left ? l[i] - l0[i - L]
                                                                          : r[i] - r0[i - L];
            diff = std::max (diff, std::abs (proc));
        }
        CHECK (diff > 0.01);
    }
}

TEST_CASE ("Mid mode: mono input stays mono; lossless M/S at Mix 0", "[extras]")
{
    pteq::Processor p;
    p.prepare (48000.0, 512);
    p.setSettings (boosted());
    pteq::Processor::Extras e;
    e.mode = Mode::Mid;
    p.setExtras (e);
    p.reset();
    auto l = noise (20000, 7), r = l;
    render (p, l, r, 512, [&] (int) { return e; });
    CHECK (l == r);
}

TEST_CASE ("Mix, Drive and stereo mode transitions — no clicks", "[extras]")
{
    pteq::Processor p;
    p.prepare (48000.0, 256);
    p.setSettings (boosted());
    const int n = 48000;
    std::vector<float> l (static_cast<size_t> (n)), r (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
    {
        l[static_cast<size_t> (i)] = static_cast<float> (0.3 * std::sin (2.0 * 3.14159265358979 * 80.0 * i / 48000.0));
        r[static_cast<size_t> (i)] = static_cast<float> (0.2 * std::sin (2.0 * 3.14159265358979 * 120.0 * i / 48000.0 + 1.0));
    }
    render (p, l, r, 256, [] (int b) {
        pteq::Processor::Extras e;
        if (b >= 30) e.mix = 0.2;
        if (b >= 60) e.driveDb = 12.0;
        if (b >= 90) e.mode = Mode::Mid;
        if (b >= 120) e.mode = Mode::Left;
        if (b >= 150) e.mode = Mode::Stereo, e.mix = 1.0, e.driveDb = -12.0;
        return e;
    });
    // the largest jump between neighbouring samples is no larger than for a steady signal with LF boost (with a ×2 margin)
    double maxStep = 0.0, ref = 0.0;
    for (int i = 4000; i < n; ++i)
    {
        maxStep = std::max (maxStep, (double) std::abs (l[static_cast<size_t> (i)] - l[static_cast<size_t> (i - 1)]));
        maxStep = std::max (maxStep, (double) std::abs (r[static_cast<size_t> (i)] - r[static_cast<size_t> (i - 1)]));
        if (i >= 5000 && i < 7600)
            ref = std::max (ref, (double) std::abs (l[static_cast<size_t> (i)] - l[static_cast<size_t> (i - 1)]));
    }
    for (int b0 = 15; b0 < 187; b0 += 15)
    {
        double m = 0.0;
        for (int i = b0 * 256; i < std::min (n, (b0 + 15) * 256); ++i)
            m = std::max ({ m, (double) std::abs (l[static_cast<size_t> (i)] - l[static_cast<size_t> (i - 1)]),
                            (double) std::abs (r[static_cast<size_t> (i)] - r[static_cast<size_t> (i - 1)]) });
        UNSCOPED_INFO ("blocks " << b0 << "…" << b0 + 15 << ": " << m);
    }
    CHECK (maxStep < 2.0 * ref);
}

TEST_CASE ("extras set before the first sound apply from the first sample", "[extras]")
{
    // a project just loaded: prepare, then the saved values, then sound; no glide from the defaults
    pteq::Processor::Extras e;
    e.driveDb = 9.6;
    e.mix = 0.8;
    e.mode = Mode::Mid;
    auto run = [&] (bool known)
    {
        pteq::Processor p;
        p.setSettings (boosted());
        if (known)
            p.setExtras (e); // known before prepare: the reference
        p.prepare (48000.0, 512);
        auto l = noise (24000, 5), r = noise (24000, 6);
        render (p, l, r, 512, [&] (int) { return e; });
        return l;
    };
    const auto cold = run (false), known = run (true);
    float d = 0.0f;
    for (size_t i = 0; i < cold.size(); ++i)
        d = std::max (d, std::abs (cold[i] - known[i]));
    CHECK (d == 0.0f);
}

TEST_CASE ("extras: process() does not allocate", "[extras][realtime]")
{
    pteq::Processor p;
    p.prepare (48000.0, 512);
    p.setSettings (boosted());
    auto l = noise (4096, 8), r = noise (4096, 9);
    allocguard::violations = 0;
    {
        allocguard::ScopedForbid guard;
        for (int i = 0; i < 64; ++i)
        {
            pteq::Processor::Extras e;
            e.mix = (i % 3) * 0.5;
            e.driveDb = (i % 5) * 6.0 - 12.0;
            e.mode = static_cast<Mode> (i % 5);
            p.setExtras (e);
            const int n = 1 + (i * 97) % 512;
            float* ch[2] = { l.data(), r.data() };
            p.process (ch, 2, n);
            p.process (ch, 1, n);
        }
    }
    CHECK (allocguard::violations.load() == 0);
}
