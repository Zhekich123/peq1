// pteq: CPU load breakdown by parts (CPU load plan, step 0): oversampling, linear WDF part, nonlinearity,
// the whole processor. Stereo, 48 kHz, buffer 128; ns per 48 kHz stereo sample and % of a core.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

#include "oversampler.h"
#include "pteq_network.h"
#include "pteq_processor.h"

// dump mode: pteq_prof dump <folder> — sines through the processor at internal rates 96/192/352.8 kHz,
// output (latency-aligned) as raw float32 <folder>/<f0>_<level>_<rate>.f32 for analysing the error spectrum
static int dump (const char* dir)
{
    constexpr double sr = 48000.0;
    constexpr int block = 128, n = 48000 * 3;
    for (const double f0 : { 100.0, 1000.0 })
        for (const double amp : { 0.1, 0.5, 1.0, 2.0 })
            for (const double rate : { 96000.0, 192000.0, 352800.0 })
            {
                pteq::Settings s;
                s.lowFreq = 3;
                s.lfBoost = 1.0;
                pteq::Processor p;
                p.setMinInternalRate (rate);
                p.prepare (sr, block);
                p.setSettings (s);
                std::vector<float> o (n + 4096);
                for (size_t i = 0; i < (size_t) n; ++i)
                    o[i] = (float) (amp * std::sin (2.0 * 3.141592653589793 * f0 * i / sr));
                for (size_t b = 0; b + block <= o.size(); b += block)
                {
                    float* ch[1] = { o.data() + b };
                    p.process (ch, 1, block);
                }
                const int lat = p.latencySamples();
                char path[512];
                std::snprintf (path, sizeof path, "%s/%g_%g_%g.f32", dir, f0, amp, rate);
                if (FILE* f = std::fopen (path, "wb"))
                {
                    std::fwrite (o.data() + lat, sizeof (float), n, f);
                    std::fclose (f);
                }
            }
    return 0;
}

template <typename T>
static void writeRaw (const char* dir, const char* name, const std::vector<T>& v)
{
    char path[512];
    std::snprintf (path, sizeof path, "%s/%s", dir, name);
    if (FILE* f = std::fopen (path, "wb"))
    {
        std::fwrite (v.data(), sizeof (T), v.size(), f);
        std::fclose (f);
    }
}

// ir mode: impulse responses by parts for analysing the Live-mode error (linear part):
//   proc_<s>_<rate>.f32 — the whole processor, impulse 1e-4 (almost linear), 48 kHz, latency-aligned; s: 0 — default
//   knobs, 1 — lf100 b10;  os_<lg>.f64 — oversampling up+down;  net_<s>_<rate>.f64 — the linear WDF part
//   (processLinearOnly) at the internal rate
static int irs (const char* dir)
{
    constexpr double sr = 48000.0;
    constexpr int block = 128, n = 48000;
    char nm[128];
    for (int si = 0; si < 2; ++si)
    {
        pteq::Settings s;
        if (si == 1)
        {
            s.lowFreq = 3;
            s.lfBoost = 1.0;
        }
        for (const double rate : { 96000.0, 192000.0, 352800.0 })
        {
            pteq::Processor p;
            p.setMinInternalRate (rate);
            p.prepare (sr, block);
            p.setSettings (s);
            std::vector<float> o (n + 4096, 0.0f);
            o[0] = 1.0e-4f;
            for (size_t b = 0; b + block <= o.size(); b += block)
            {
                float* ch[1] = { o.data() + b };
                p.process (ch, 1, block);
            }
            std::vector<float> r (o.begin() + p.latencySamples(), o.begin() + p.latencySamples() + n);
            std::snprintf (nm, sizeof nm, "proc_%d_%g.f32", si, rate);
            writeRaw (dir, nm, r);

            pteq::Network w;
            w.prepare (rate);
            w.setSettings (s);
            std::vector<double> h ((size_t) (rate / 2));
            for (size_t i = 0; i < h.size(); ++i)
                h[i] = w.processLinearOnly (i == 0 ? 1.0 : 0.0);
            std::snprintf (nm, sizeof nm, "net_%d_%g.f64", si, rate);
            writeRaw (dir, nm, h);
        }
    }
    for (int lg : { 1, 2, 3 })
    {
        pteq::Oversampler os;
        os.prepare (sr, lg, block);
        std::vector<float> x (8192, 0.0f), y (8192);
        x[0] = 1.0f;
        for (size_t b = 0; b + block <= x.size(); b += block)
        {
            double* u = os.upsample (x.data() + b, block);
            os.downsample (u, y.data() + b, block);
        }
        std::vector<double> yd (y.begin(), y.end());
        yd.insert (yd.begin(), (double) os.latencySamples());
        std::snprintf (nm, sizeof nm, "os_%d.f64", lg);
        writeRaw (dir, nm, yd);
    }
    return 0;
}

// file mode: pteq_prof file <input.f32 (mono, 48 kHz)> <output prefix> — render at 96/192 kHz and the reference rate,
// knobs: 0 — default, 1 — lf100 b10, 2 — hf10 b10 q10; output <prefix>_<s>_<rate>.f32 is latency-aligned;
// optional 4th argument — decay frequency of the flux constant, Hz (Processor::setFluxDecayHz; 0 — the model)
static int renderFile (const char* in, const char* outPrefix, double fluxDecayHz = 0.0)
{
    constexpr double sr = 48000.0;
    constexpr int block = 128;
    std::vector<float> x;
    if (FILE* f = std::fopen (in, "rb"))
    {
        float v;
        while (std::fread (&v, sizeof v, 1, f) == 1)
            x.push_back (v);
        std::fclose (f);
    }
    if (x.empty())
        return 1;
    for (int si = 0; si < 3; ++si)
        for (const double rate : { 48000.0, 96000.0, 192000.0, 352800.0 })
        {
            pteq::Settings s;
            if (si == 1)
            {
                s.lowFreq = 3;
                s.lfBoost = 1.0;
            }
            if (si == 2)
            {
                s.hfBoost = 1.0;
            }
            pteq::Processor p;
            p.setMinInternalRate (rate);
            p.setFluxDecayHz (fluxDecayHz);
            p.prepare (sr, block);
            p.setSettings (s);
            std::vector<float> o (x);
            o.resize ((x.size() / block + 40) * block, 0.0f);
            for (size_t b = 0; b + block <= o.size(); b += block)
            {
                float* ch[1] = { o.data() + b };
                p.process (ch, 1, block);
            }
            std::vector<float> r (o.begin() + p.latencySamples(), o.begin() + p.latencySamples() + (long) x.size());
            char path[600];
            std::snprintf (path, sizeof path, "%s_%d_%g.f32", outPrefix, si, rate);
            if (FILE* f = std::fopen (path, "wb"))
            {
                std::fwrite (r.data(), sizeof (float), r.size(), f);
                std::fclose (f);
            }
        }
    return 0;
}

int main (int argc, char** argv)
{
    if (argc > 3 && std::string (argv[1]) == "file")
        return renderFile (argv[2], argv[3], argc > 4 ? std::atof (argv[4]) : 0.0);
    if (argc > 2 && std::string (argv[1]) == "dump")
        return dump (argv[2]);
    if (argc > 2 && std::string (argv[1]) == "ir")
        return irs (argv[2]);
    constexpr double sr = 48000.0;
    constexpr int block = 128, nBlocks = 3000; // 8 s
    std::mt19937 rng (1);
    std::normal_distribution<double> nd (0.0, 0.3);
    std::vector<float> in (block * nBlocks);
    for (auto& v : in)
        v = (float) nd (rng);
    auto report = [&] (const char* name, double sec)
    {
        const double perSample = sec / (block * (double) nBlocks) * 1e9;
        std::printf ("%-34s %8.1f ns/stereo sample  %6.2f %% core\n", name, perSample, sec / (block * nBlocks / sr) * 100.0);
    };
    using clk = std::chrono::steady_clock;
    {
        pteq::Processor p;
        p.prepare (sr, block);
        std::vector<float> l (block), r (block);
        float* ch[2] = { l.data(), r.data() };
        auto t0 = clk::now();
        for (int b = 0; b < nBlocks; ++b)
        {
            std::copy_n (in.data() + b * block, block, l.data());
            std::copy_n (in.data() + b * block, block, r.data());
            p.process (ch, 2, block);
        }
        report ("whole processor", std::chrono::duration<double> (clk::now() - t0).count());
    }
    for (int lg : { 1, 2, 3 })
    {
        pteq::Oversampler os[2];
        for (auto& o : os)
            o.prepare (sr, lg, block);
        std::vector<float> out (block);
        auto t0 = clk::now();
        for (int b = 0; b < nBlocks; ++b)
            for (auto& o : os)
            {
                double* u = o.upsample (in.data() + b * block, block);
                o.downsample (u, out.data(), block);
            }
        char nm[64];
        std::snprintf (nm, sizeof nm, "oversampling x%d (up+down)", 1 << lg);
        report (nm, std::chrono::duration<double> (clk::now() - t0).count());
    }
    for (int lg : { 1, 3 })
    {
        pteq::StereoOversampler os2;
        os2.prepare (sr, lg, block);
        std::vector<float> l (block), r (block);
        auto t0 = clk::now();
        for (int b = 0; b < nBlocks; ++b)
        {
            double* u = os2.upsample (in.data() + b * block, in.data() + b * block, block);
            os2.downsample (u, l.data(), r.data(), block);
        }
        char nm[64];
        std::snprintf (nm, sizeof nm, "stereo oversampling x%d", 1 << lg);
        report (nm, std::chrono::duration<double> (clk::now() - t0).count());
    }
    {
        // Live mode 96 kHz: the whole network (pre-correction, IIR, nonlinearity, output FIR) — two channels
        pteq::Network n[2];
        for (auto& x : n)
            x.prepare (96000.0, 0.0, 384000.0);
        volatile double sink = 0;
        auto t0 = clk::now();
        for (int i = 0; i < block * nBlocks * 2; ++i)
            for (auto& x : n)
                sink = sink + x.process (in[(size_t) (i / 2)] * 2.0);
        report ("whole Live 96 kHz network", std::chrono::duration<double> (clk::now() - t0).count());
    }
    {
        // Live mode 96 kHz, the processor's stereo path by parts: input (correction + IIR), nonlinearity, output (HPF + FIR)
        pteq::Network a, b;
        a.prepare (96000.0, 0.0, 384000.0);
        b.prepare (96000.0, 0.0, 384000.0);
        a.setSettings (pteq::Settings {});
        b.setSettings (pteq::Settings {}, &a);
        pteq::Network::StereoNl snl;
        pteq::Network::StereoLin slin;
        const int N = block * nBlocks * 2;
        std::vector<double> ul (N), ur (N);
        for (int i = 0; i < N; ++i)
            ul[(size_t) i] = ur[(size_t) i] = in[(size_t) (i / 2)] * 2.0;
        auto run = [&] (const char* name, int parts)
        {
            a.initStereoNl (snl);
            slin.reset();
            volatile double sink = 0;
            auto t0 = clk::now();
            for (int i = 0; i < N; ++i)
            {
                double l = ul[(size_t) i], r = ur[(size_t) i];
                if (parts & 1)
                    pteq::Network::processInStereo (a, b, slin, l, r);
                if (parts & 2)
                    pteq::Network::processStereoNl (snl, l, r);
                if (parts & 4)
                    pteq::Network::processOutStereo (a, slin, l, r);
                sink = sink + l + r;
            }
            report (name, std::chrono::duration<double> (clk::now() - t0).count());
        };
        run ("Live stereo: input", 1);
        run ("Live stereo: nonlinearity", 2);
        run ("Live stereo: output", 4);
        run ("Live stereo: all", 7);
        {
            // "latency or throughput" check: two independent nonlinearity states interleaved
            pteq::Network::StereoNl s2;
            a.initStereoNl (snl);
            a.initStereoNl (s2);
            volatile double sink = 0;
            auto t0 = clk::now();
            for (int i = 0; i < N; i += 2)
            {
                double l = ul[(size_t) i], r = ur[(size_t) i], l2 = ul[(size_t) i + 1], r2 = ur[(size_t) i + 1];
                pteq::Network::processStereoNl (snl, l, r);
                pteq::Network::processStereoNl (s2, l2, r2);
                sink = sink + l + r + l2 + r2;
            }
            report ("Live stereo: nonlin. 2 independent", std::chrono::duration<double> (clk::now() - t0).count());
        }
        {
            a.initStereoNl (snl);
            slin.reset();
            std::vector<double> buf (2 * 256);
            std::vector<pteq::Network::NlMid> mid (256);
            volatile double sink = 0;
            auto t0 = clk::now();
            for (int i = 0; i + 256 <= N; i += 256)
            {
                for (int j = 0; j < 256; ++j)
                    buf[(size_t) (2 * j)] = buf[(size_t) (2 * j + 1)] = ul[(size_t) (i + j)];
                pteq::Network::processLiveStereo (a, b, slin, snl, buf.data(), 256, mid.data());
                sink = sink + buf[0];
            }
            report ("Live stereo: block", std::chrono::duration<double> (clk::now() - t0).count());
        }
    }
    for (int f : { 1, 2, 8 })
    {
        pteq::Network n[2];
        for (auto& x : n)
            x.prepare (sr * f);
        volatile double sink = 0;
        auto t0 = clk::now();
        for (int i = 0; i < block * nBlocks * f; ++i)
            for (auto& x : n)
                sink = sink + x.processLinearOnly (in[(size_t) (i / f)]);
        char nm[64];
        std::snprintf (nm, sizeof nm, "linear WDF part at x%d", f);
        report (nm, std::chrono::duration<double> (clk::now() - t0).count());
        t0 = clk::now();
        for (int i = 0; i < block * nBlocks * f; ++i)
            for (auto& x : n)
                sink = sink + x.processNonlinearOnly (in[(size_t) (i / f)] * 4.0);
        std::snprintf (nm, sizeof nm, "nonlinearity at x%d", f);
        report (nm, std::chrono::duration<double> (clk::now() - t0).count());
    }
    {
        // cost of a knob change in Live mode (FIR pre-correction design on the audio thread)
        pteq::Network w;
        w.prepare (96000.0, 0.0, 384000.0);
        pteq::Settings a, b;
        b.hfBoost = 1.0;
        b.lfBoost = 0.7;
        auto t0 = clk::now();
        for (int i = 0; i < 2000; ++i)
            w.setSettings (i & 1 ? a : b);
        std::printf ("knob change (Live 96 kHz): %.1f us\n", std::chrono::duration<double> (clk::now() - t0).count() / 2000 * 1e6);
    }
    for (const double amp : { 0.01, 0.1, 0.3, 0.6, 1.0 })
    {
        std::printf ("level x%g:\n", amp);
        // loud "material": a decaying 55 Hz kick + noise; lf100 b10, +12 dB — clipping
        std::vector<float> m (block * 1500);
        for (size_t i = 0; i < m.size(); ++i)
        {
            const double t = i / sr, tk = std::fmod (t, 0.25);
            m[i] = (float) (amp * (0.05 * nd (rng) + 2.5 * std::exp (-tk * 12.0) * std::sin (2.0 * 3.141592653589793 * 55.0 * tk)));
        }
        pteq::Settings s;
        s.lowFreq = 3;
        s.lfBoost = 1.0;
        auto render = [&] (double minRate, int& lat, double cpuOut[1])
        {
            pteq::Processor p;
            p.setMinInternalRate (minRate);
            p.prepare (sr, block);
            p.setSettings (s);
            std::vector<float> o (m), o2 (m);
            auto t0 = clk::now();
            for (size_t b = 0; b + block <= o.size(); b += block)
            {
                float* ch[2] = { o.data() + b, o2.data() + b };
                p.process (ch, 2, block);
            }
            cpuOut[0] = std::chrono::duration<double> (clk::now() - t0).count() / (o.size() / sr) * 100.0; // stereo
            lat = p.latencySamples();
            return o;
        };
        int latR = 0;
        double c = 0;
        auto ref = render (352800.0, latR, &c);
        std::printf ("reference x8: %.2f %% core (stereo)\n", c);
        for (double r : { 48000.0, 96000.0, 192000.0 })
        {
            int lat = 0;
            auto o = render (r, lat, &c);
            double e = 0, p2 = 0;
            for (size_t i = 48000; i + 48000 < o.size(); ++i)
            {
                const double a = o[i + (size_t) lat - (size_t) latR], b2 = ref[i];
                e += (a - b2) * (a - b2);
                p2 += b2 * b2;
            }
            std::printf ("internal %.0f kHz: difference from reference %.1f dB, %.2f %% core (stereo)\n", r / 1000, 10 * std::log10 (e / p2), c);
        }
    }
    return 0;
}
