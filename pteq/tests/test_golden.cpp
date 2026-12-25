// "Golden files" (sound backward compatibility): renders of the clone's current model version on synthetic signals;
// CI checks a match <= -120 dB for EVERY model version. To write the references of one version:
// PTEQ_WRITE_GOLDEN=<version> pteq_tests "[golden]" (do not overwrite older versions' files — they hold the old sound).
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

#include "pteq_processor.h"

namespace
{
constexpr int kModelVersions[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20 };

/** Normal deviates from mt19937 with the polar method, written out so every platform gives the same numbers
    (std::normal_distribution is implementation-defined: the standard libraries of macOS and Linux differ). The order of
    operations is the one the golden files were made with on macOS, so the files stay valid. */
struct PortableNormal
{
    bool hot = false;
    double saved = 0.0;
    static double canonical (std::mt19937& g) // 53-bit uniform in [0, 1) from two 32-bit outputs, low word first
    {
        const double lo = static_cast<double> (g()), hi = static_cast<double> (g());
        return (lo + hi * 4294967296.0) / 18446744073709551616.0;
    }
    double operator() (std::mt19937& g)
    {
        if (hot)
        {
            hot = false;
            return saved;
        }
        double u, v, s;
        do
        {
            u = 2.0 * canonical (g) - 1.0;
            v = 2.0 * canonical (g) - 1.0;
            s = u * u + v * v;
        } while (s > 1.0 || s == 0.0);
        const double f = std::sqrt (-2.0 * std::log (s) / s);
        saved = v * f;
        hot = true;
        return u * f;
    }
};

std::vector<float> goldenInput()
{
    // 1 s at 48 kHz: pink noise (−20 dBFS) + a 55 Hz kick up to clipping + a 7 kHz tone
    constexpr int n = 48000;
    std::mt19937 g (2026);
    PortableNormal d;
    std::vector<float> x (n);
    double b0 = 0, b1 = 0, b2 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double w = d (g);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        const double t = std::fmod (i / 48000.0, 0.25);
        x[(size_t) i] = (float) (0.03 * (b0 + b1 + b2 + w * 0.1848) + 3.0 * std::exp (-t * 14.0) * std::sin (2.0 * M_PI * 55.0 * t)
                                 + 0.05 * std::sin (2.0 * M_PI * 7000.0 * i / 48000.0));
    }
    return x;
}

std::vector<float> render (const pteq::Settings& s, double minRate, const std::vector<float>& in)
{
    pteq::Processor p;
    p.setMinInternalRate (minRate);
    p.prepare (48000.0, 256);
    p.setSettings (s);
    std::vector<float> l (in), r (in);
    for (size_t i = 0; i < l.size(); i += 256)
    {
        const int m = (int) std::min<size_t> (256, l.size() - i);
        float* ch[2] = { l.data() + i, r.data() + i };
        p.process (ch, 2, m);
    }
    l.insert (l.end(), r.begin(), r.end());
    return l;
}
} // namespace

TEST_CASE ("golden files: renders of every model version match (<= -120 dB)", "[golden]")
{
    const auto in = goldenInput();
    pteq::Settings flat, lf, hf;
    lf.lowFreq = 3;
    lf.lfBoost = 1.0;
    lf.lfAtten = 0.2;
    hf.highFreq = 4;
    hf.hfBoost = 0.8;
    hf.hfQ = 0.3;
    hf.hfAttenFreq = 2;
    hf.hfAtten = 0.3;
    const struct
    {
        const char* name;
        pteq::Settings s;
    } sets[] = { { "flat", flat }, { "lf100_b10_a2", lf }, { "hf10_b8_q3_ha3", hf } };
    const char* wenv = std::getenv ("PTEQ_WRITE_GOLDEN");
    const int writeVersion = wenv != nullptr ? std::atoi (wenv) : 0;
    for (const int ver : kModelVersions)
    for (auto st : sets)
        for (const auto& mode : { std::pair<const char*, double> { "render", pteq::Processor::kMinInternalRate },
                                  std::pair<const char*, double> { "live", 96000.0 } })
        {
            st.s.modelVersion = ver;
            const auto y = render (st.s, mode.second, in);
            const std::string path = std::string (PTEQ_GOLDEN_DIR) + "/v" + std::to_string (ver) + "_" + st.name + "_"
                                     + mode.first + ".f32";
            if (writeVersion != 0)
            {
                if (writeVersion != ver)
                    continue;
                if (FILE* f = std::fopen (path.c_str(), "wb"))
                {
                    std::fwrite (y.data(), sizeof (float), y.size(), f);
                    std::fclose (f);
                }
                continue;
            }
            std::vector<float> g (y.size());
            FILE* f = std::fopen (path.c_str(), "rb");
            INFO (path);
            REQUIRE (f != nullptr);
            const size_t got = std::fread (g.data(), sizeof (float), g.size(), f);
            std::fclose (f);
            REQUIRE (got == g.size());
            double e = 0, p = 0;
            for (size_t i = 0; i < y.size(); ++i)
            {
                e += ((double) y[i] - g[i]) * ((double) y[i] - g[i]);
                p += (double) g[i] * g[i];
            }
            const double dB = 10.0 * std::log10 (e / p + 1e-300);
            INFO (dB << " dB");
            CHECK (dB <= -120.0);
        }
}

TEST_CASE ("modelVersion 11: the input stage changes only signals above the threshold", "[golden]")
{
    // 1 kHz sine: amplitude 5 (below the 6.75 threshold) — v11 = v10 byte for byte; amplitude 9 — differs
    auto sine = [] (double a) {
        std::vector<float> x (24000);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = (float) (a * std::sin (2.0 * M_PI * 1000.0 * (double) i / 48000.0));
        return x;
    };
    pteq::Settings v10, v11;
    v10.modelVersion = 10;
    v11.modelVersion = 11;
    const auto lo = sine (5.0), hi = sine (9.0);
    CHECK (render (v10, pteq::Processor::kMinInternalRate, lo) == render (v11, pteq::Processor::kMinInternalRate, lo));
    const auto a = render (v10, pteq::Processor::kMinInternalRate, hi), b = render (v11, pteq::Processor::kMinInternalRate, hi);
    double d = 0.0;
    for (size_t i = 0; i < a.size(); ++i)
        d = std::max (d, (double) std::abs (a[i] - b[i]));
    CHECK (d > 1e-3);
}
