// Real-time rules and correctness of the pteq::Processor wrapper.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

#include "alloc_guard.h"
#include "test_helpers.h"

using namespace pteqtest;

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

pteq::Settings extreme (int i)
{
    pteq::Settings s;
    s.lowFreq = i % 4;
    s.highFreq = i % 7;
    s.hfAttenFreq = i % 3;
    s.lfBoost = (i & 1) ? 1.0 : 0.0;
    s.lfAtten = (i & 2) ? 1.0 : 0.0;
    s.hfBoost = (i & 4) ? 1.0 : 0.3;
    s.hfQ = (i & 8) ? 1.0 : 0.0;
    s.hfAtten = (i & 16) ? 1.0 : 0.0;
    s.outputDb = (i & 32) ? 12.0 : -12.0;
    s.enable = (i % 5) != 0;
    return s;
}
} // namespace

TEST_CASE ("process() does not allocate", "[realtime]")
{
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        pteq::Processor p;
        p.prepare (sr, 512);
        auto l = noise (4096, 1), r = noise (4096, 2);
        allocguard::violations = 0;
        {
            allocguard::ScopedForbid guard;
            for (int i = 0; i < 64; ++i)
            {
                p.setSettings (extreme (i));
                p.setBypassed (i % 7 == 3);
                const int n = 1 + (i * 97) % 512;
                float* ch[2] = { l.data(), r.data() };
                p.process (ch, 2, n);
            }
        }
        CHECK (allocguard::violations.load() == 0);
    }
}

TEST_CASE ("bypass and power off: exact copy of input delayed by latency", "[realtime]")
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        for (int mode = 0; mode < 2; ++mode)
        {
            pteq::Processor p;
            p.prepare (sr, 256);
            pteq::Settings s;
            s.lfBoost = 1.0;
            s.power = (mode == 1); // mode 0: power off; mode 1: host bypass
            p.setSettings (s);
            p.setBypassed (mode == 1);
            const auto in = noise (3000, 7);
            auto l = in, r = in;
            for (int i = 0; i < 3000; i += 256)
            {
                float* ch[2] = { l.data() + i, r.data() + i };
                p.process (ch, 2, std::min (256, 3000 - i));
            }
            const int L = p.latencySamples();
            for (int i = 0; i < 3000; ++i)
                REQUIRE (l[static_cast<size_t> (i)] == (i >= L ? in[static_cast<size_t> (i - L)] : 0.0f));
        }
    }
}

TEST_CASE ("silence in -> silence out; extreme settings stay stable", "[realtime]")
{
    pteq::Processor p;
    p.prepare (48000.0, 512);
    std::vector<float> l (512, 0.0f), r (512, 0.0f);
    for (int i = 0; i < 64; ++i)
    {
        p.setSettings (extreme (i));
        float* ch[2] = { l.data(), r.data() };
        p.process (ch, 2, 512);
        for (float v : l)
            REQUIRE (v == 0.0f);
    }
    for (int i = 0; i < 64; ++i)
    {
        p.reset();
        p.setSettings (extreme (i));
        auto a = noise (24000, static_cast<unsigned> (i), 0.9f), b = a;
        for (int k = 0; k < 24000; k += 512)
        {
            float* ch[2] = { a.data() + k, b.data() + k };
            p.process (ch, 2, std::min (512, 24000 - k));
        }
        for (float v : a)
            REQUIRE ((std::isfinite (v) && std::abs (v) < 1000.0f));
    }
}

TEST_CASE ("latency is integer and matches the impulse peak in neutral position", "[realtime]")
{
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        pteq::Processor p;
        p.prepare (sr, 512);
        REQUIRE (p.internalRate() >= pteq::Processor::kMinInternalRate - 1.0);
        const auto h = impulseResponse (p, 8192);
        size_t peak = 0;
        for (size_t i = 1; i < h.size(); ++i)
            if (std::abs (h[i]) > std::abs (h[peak]))
                peak = i;
        INFO ("sr " << sr << " latency " << p.latencySamples() << " peak " << peak);
        CHECK (static_cast<int> (peak) == p.latencySamples());
    }
}

// CPU load plan, "nonlinearity tables" step: realtime (tables) against reference (exact functions) — ≤ −100 dB on
// loud clipping material and on quiet material, at extreme settings.
TEST_CASE ("nonlinearity tables match the exact functions (<= -100 dB)", "[realtime]")
{
    constexpr double sr = 48000.0;
    constexpr int block = 128, n = 48000;
    std::vector<float> x (n);
    {
        auto w = noise (n, 7, 0.1f);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr, tk = std::fmod (t, 0.25);
            x[(size_t) i] = (float) (w[(size_t) i] + 6.0 * std::exp (-tk * 12.0) * std::sin (2.0 * 3.141592653589793 * 55.0 * tk));
        }
    }
    for (int setting = 0; setting < 4; ++setting)
        for (const float gain : { 0.05f, 1.0f, 3.0f })
        {
            pteq::Settings s = extreme (setting * 13);
            s.enable = true;
            s.outputDb = 0.0;
            std::vector<float> out[2];
            for (int exact = 0; exact < 2; ++exact)
            {
                pteq::Processor p;
                p.prepare (sr, block);
                p.setSettings (s);
                p.setExactNonlinear (exact == 1);
                auto& o = out[exact];
                o.resize (x.size());
                for (int i = 0; i < n; ++i)
                    o[(size_t) i] = x[(size_t) i] * gain;
                for (int b = 0; b < n; b += block)
                {
                    float* ch[1] = { o.data() + b };
                    p.process (ch, 1, block);
                }
            }
            double e = 0.0, r = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double d = (double) out[0][(size_t) i] - out[1][(size_t) i];
                e += d * d;
                r += (double) out[1][(size_t) i] * out[1][(size_t) i];
            }
            const double db = 10.0 * std::log10 (e / r + 1e-300);
            INFO ("setting " << setting << ", gain " << gain << ": " << db << " dB");
            CHECK (db < -100.0);
        }
}

TEST_CASE ("Live mode (96 kHz internal) matches the reference mode", "[realtime][live]")
{
    // material: noise with a ~ −3 dB/oct slope + a 55 Hz kick; level up to clipping
    constexpr double sr = 48000.0;
    constexpr int block = 128, n = 48000 * 3;
    std::mt19937 g (7);
    std::normal_distribution<double> d (0.0, 1.0);
    std::vector<float> x (static_cast<size_t> (n));
    double b0 = 0, b1 = 0, b2 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double w = d (g); // pink noise (Kellet, simplified)
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        const double t = std::fmod (i / sr, 0.5);
        x[static_cast<size_t> (i)] = static_cast<float> (0.05 * (b0 + b1 + b2 + w * 0.1848)
                                                         + 1.2 * std::exp (-t * 10.0) * std::sin (2.0 * 3.141592653589793 * 55.0 * t));
    }
    auto render = [&] (double minRate, const pteq::Settings& s, int& lat)
    {
        pteq::Processor p;
        p.setMinInternalRate (minRate);
        p.prepare (sr, block);
        p.setSettings (s);
        std::vector<float> o (x);
        o.resize (o.size() + 4096, 0.0f);
        for (size_t b = 0; b + block <= o.size(); b += block)
        {
            float* ch[1] = { o.data() + b };
            p.process (ch, 1, block);
        }
        lat = p.latencySamples();
        return o;
    };
    auto diffDb = [&] (const pteq::Settings& s)
    {
        int lr = 0, ll = 0;
        const auto ref = render (pteq::Processor::kMinInternalRate, s, lr);
        const auto live = render (96000.0, s, ll);
        double e = 0, p = 0;
        for (int i = 4800; i < n; ++i)
        {
            const double a = live[static_cast<size_t> (i + ll)], r = ref[static_cast<size_t> (i + lr)];
            e += (a - r) * (a - r);
            p += r * r;
        }
        return 10.0 * std::log10 (e / p);
    };
    pteq::Settings flat;
    CHECK (diffDb (flat) < -85.0);
    pteq::Settings lf;
    lf.lowFreq = 3;
    lf.lfBoost = 1.0;
    CHECK (diffDb (lf) < -85.0);
    pteq::Settings hf;
    hf.hfBoost = 1.0;
    CHECK (diffDb (hf) < -80.0);
    // extreme positions: stable, finite, close to the reference
    for (int i = 0; i < 12; ++i)
    {
        const auto s = extreme (i);
        const double dB = diffDb (s);
        INFO ("set " << i << ": " << dB << " dB");
        CHECK (std::isfinite (dB));
        CHECK (dB < -60.0);
    }
}

TEST_CASE ("stereo path (SIMD oversampling) is byte-identical to mono processing of each channel", "[realtime][stereo]")
{
    constexpr double sr = 48000.0;
    constexpr int block = 128, n = 48000;
    for (const int ver : { 1, 2, 3, 4, 5, 6, 7, 8 })
    for (const bool en : { true, false })
    for (const float amp : { 0.5f, 6.0f }) // 6 — deep clipping: envelopes, window, cathode charge
    for (const double rate : { pteq::Processor::kMinInternalRate, 96000.0 })
    {
        const auto a = noise (n, 11, amp), b = noise (n, 12, amp * 0.6f);
        pteq::Settings s = extreme (3);
        s.enable = en;
        s.modelVersion = ver;
        pteq::Processor st, m0, m1;
        for (auto* p : { &st, &m0, &m1 })
        {
            p->setMinInternalRate (rate);
            p->prepare (sr, block);
            p->setSettings (s);
        }
        std::vector<float> l (a), r (b), ml (a), mr (b);
        for (int i = 0; i + block <= n; i += block)
        {
            float* ch[2] = { l.data() + i, r.data() + i };
            st.process (ch, 2, block);
            float* c0[1] = { ml.data() + i };
            m0.process (c0, 1, block);
            float* c1[1] = { mr.data() + i };
            m1.process (c1, 1, block);
        }
        CHECK (l == ml);
        CHECK (r == mr);
    }
}

TEST_CASE ("Live mode: the linear network as an IIR matches the WDF tree (<= -120 dB)", "[realtime][live]")
{
    const auto x = noise (48000, 21, 0.3f);
    for (const double rate : { 96000.0, 192000.0 })
        for (int i = 0; i < 24; ++i)
        {
            auto s = extreme (i);
            s.enable = true;
            pteq::Network a, b;
            b.setIirInLive (false);
            a.prepare (rate, 0.0, 384000.0);
            b.prepare (rate, 0.0, 384000.0);
            a.setSettings (s);
            b.setSettings (s);
            double e = 0, p = 0;
            const int up = static_cast<int> (rate / 48000.0);
            for (size_t k = 0; k < x.size() * static_cast<size_t> (up); ++k)
            {
                const double in = (k % static_cast<size_t> (up)) == 0 ? x[k / static_cast<size_t> (up)] : 0.0;
                const double ya = a.process (in), yb = b.process (in);
                e += (ya - yb) * (ya - yb);
                p += yb * yb;
            }
            const double dB = 10.0 * std::log10 (e / p + 1e-300);
            INFO ("rate " << rate << ", set " << i << ": " << dB << " dB");
            CHECK (dB < -120.0);
        }
}

TEST_CASE ("output does not depend on block size (offline render = real time)", "[realtime][blocks]")
{
    constexpr double sr = 48000.0;
    constexpr int n = 24000;
    const auto a = noise (n, 31, 2.0f), b = noise (n, 32, 1.0f);
    for (const double rate : { pteq::Processor::kMinInternalRate, 96000.0 })
        for (const int chans : { 1, 2 })
        {
            pteq::Settings s = extreme (5);
            s.enable = true;
            std::vector<std::vector<float>> outs;
            for (const int blk : { 128, 1, 37, 1000 })
            {
                pteq::Processor p;
                p.setMinInternalRate (rate);
                p.prepare (sr, 1024);
                p.setSettings (s);
                std::vector<float> l (a), r (b);
                for (int i = 0; i < n; i += blk)
                {
                    const int m = std::min (blk, n - i);
                    float* ch[2] = { l.data() + i, r.data() + i };
                    p.process (ch, chans, m);
                }
                outs.push_back (l);
                if (chans == 2)
                    outs.back().insert (outs.back().end(), r.begin(), r.end());
            }
            for (size_t k = 1; k < outs.size(); ++k)
            {
                INFO ("rate " << rate << ", channels " << chans << ", block variant " << k);
                CHECK (outs[k] == outs[0]);
            }
        }
}

// Iteration 169: the output LPF at host rates > 50 kHz repeats the reference shape; below 50 kHz there is none.
TEST_CASE ("host LPF: reference shape at 96/192 kHz, off at 44.1/48 kHz", "[realtime][hostlp]")
{
    for (double sr : { 44100.0, 48000.0 })
    {
        pteq::HostLowpass f;
        f.prepare (sr, 256, 2);
        CHECK_FALSE (f.active());
        CHECK (f.latencySamples() == 0);
    }
    for (double sr : { 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        pteq::HostLowpass f;
        f.prepare (sr, 256, 2);
        REQUIRE (f.active());
        const auto& h = f.coefficients();
        auto magDb = [&] (double hz)
        {
            double re = 0.0, im = 0.0;
            const int M = (static_cast<int> (h.size()) - 1) / 2;
            for (int k = 0; k < static_cast<int> (h.size()); ++k)
            {
                const double w = 2.0 * 3.14159265358979323846 * hz * (k - M) / sr;
                re += h[static_cast<size_t> (k)] * std::cos (w);
                im -= h[static_cast<size_t> (k)] * std::sin (w);
            }
            return 20.0 * std::log10 (std::hypot (re, im));
        };
        INFO ("sr " << sr);
        for (double hz : { 20.0, 1000.0, 10000.0, 15000.0 })
            CHECK (std::abs (magDb (hz)) < 0.005);
        CHECK (std::abs (magDb (20000.0)) < 0.05);
        for (double hz : { 24000.0, 25000.0, 26000.0, 27000.0 })
            CHECK (std::abs (magDb (hz) - 20.0 * std::log10 (pteq::HostLowpass::targetGain (hz))) < 1.0);
        CHECK (magDb (30000.0) < -60.0);
        CHECK (magDb (40000.0) < -110.0);
    }
}
