// pteq: CPU load benchmark.
// One stereo instance, buffer 128, one thread, no host (core_dsp directly — no host overhead).
// % of a core = processing time / audio duration. Report: per setting and sample rate, the average (minimum over
// repeats) and the worst block (share of the block period — headroom before a dropout), estimated number of instances per PC.
// Exits with code 1 if the average load at 48 kHz exceeds the budget (--budget, % of a core; default 1.0 — the pteq target: ≈ 1 % of an M4 core in Live mode).
//
//   pteq_bench [--budget 1.0] [--seconds 20] [--reps 5] [--version N]
// --version — sound model version (default: the latest, as for new plug-in instances; keep in step with
// kModelVersion in Source/PluginProcessor.h).

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "pteq_processor.h"

namespace
{
struct Preset
{
    const char* name;
    pteq::Settings s;
    float gainDb; // signal level: loud material engages clipping
};

std::vector<float> makeSignal (double sr, double seconds, float gainDb, unsigned seed)
{
    // "material": pink noise −18 dBFS + a 55 Hz kick with decay 4 times a second + a 1 kHz tone
    const auto n = (size_t) (sr * seconds);
    std::vector<float> x (n);
    std::mt19937 rng (seed);
    std::normal_distribution<double> nd (0.0, 1.0);
    double b0 = 0, b1 = 0, b2 = 0;
    const double g = std::pow (10.0, gainDb / 20.0);
    for (size_t i = 0; i < n; ++i)
    {
        const double w = nd (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        const double pink = (b0 + b1 + b2 + w * 0.1848) * 0.05;
        const double t = (double) i / sr;
        const double tk = std::fmod (t, 0.25);
        const double kick = 0.7 * std::exp (-tk * 18.0) * std::sin (2.0 * M_PI * 55.0 * tk);
        const double tone = 0.05 * std::sin (2.0 * M_PI * 1000.0 * t);
        x[i] = (float) (g * (pink + kick + tone));
    }
    return x;
}

struct Result
{
    double avgPct, worstBlockPct;
};

Result runOnce (double sr, const Preset& p, double seconds, int reps, double minRate)
{
    constexpr int block = 128;
    pteq::Processor proc;
    proc.setMinInternalRate (minRate); // quality mode, as in the plug-in (Live 96 kHz, Render 352.8 kHz)
    proc.prepare (sr, block);
    proc.setSettings (p.s);
    auto left = makeSignal (sr, seconds, p.gainDb, 1);
    auto right = makeSignal (sr, seconds, p.gainDb, 2);
    std::vector<float> l (block), r (block);
    float* ch[2] = { l.data(), r.data() };
    const double blockPeriod = block / sr;
    double best = 1e300, worst = 0.0;
    // warm-up
    for (size_t i = 0; i + block <= left.size() / 4; i += block)
    {
        std::copy_n (left.data() + i, block, l.data());
        std::copy_n (right.data() + i, block, r.data());
        proc.process (ch, 2, block);
    }
    for (int rep = 0; rep < reps; ++rep)
    {
        double total = 0.0;
        for (size_t i = 0; i + block <= left.size(); i += block)
        {
            std::copy_n (left.data() + i, block, l.data());
            std::copy_n (right.data() + i, block, r.data());
            const auto t0 = std::chrono::steady_clock::now();
            proc.process (ch, 2, block);
            const double dt = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            total += dt;
            worst = std::max (worst, dt);
        }
        best = std::min (best, total);
    }
    return { 100.0 * best / seconds, 100.0 * worst / blockPeriod };
}
} // namespace

int main (int argc, char** argv)
{
    double budget = 1.0, seconds = 20.0;
    int reps = 5, version = 20;
    bool live = true; // the budget applies to the default mode — Live
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (! std::strcmp (argv[i], "--mode")) live = std::strcmp (argv[i + 1], "render") != 0;
        if (! std::strcmp (argv[i], "--budget")) budget = std::atof (argv[i + 1]);
        if (! std::strcmp (argv[i], "--seconds")) seconds = std::atof (argv[i + 1]);
        if (! std::strcmp (argv[i], "--reps")) reps = std::atoi (argv[i + 1]);
        if (! std::strcmp (argv[i], "--version")) version = std::atoi (argv[i + 1]);
    }
    pteq::Settings flat;
    flat.modelVersion = version;
    pteq::Settings lf = flat;
    lf.lowFreq = 3;
    lf.lfBoost = 1.0;
    pteq::Settings typ = flat;
    typ.lowFreq = 2;
    typ.lfBoost = 0.3;
    typ.lfAtten = 0.7;
    typ.highFreq = 4;
    typ.hfBoost = 0.3;
    typ.hfQ = 0.3;
    const Preset presets[] = { { "flat, −6 dB", flat, -6.0f },
                               { "lf60 b3 a7 + hf10 b3, 0 dB", typ, 0.0f },
                               { "lf100 b10, +12 dB (clipping)", lf, 12.0f } };
    const unsigned cores = std::max (1u, std::thread::hardware_concurrency());
    std::printf ("pteq — CPU load of one stereo instance, buffer 128, one thread (core_dsp, no host)\n");
    const double minRate = live ? 96000.0 : pteq::Processor::kMinInternalRate;
    std::printf ("mode: %s (internal rate >= %.1f kHz), model version %d\n", live ? "Live" : "Render", minRate / 1000.0, version);
    std::printf ("EQ budget: %.2f %% of a core at 48 kHz; CPU threads: %u\n\n", budget, cores);
    std::printf ("%-30s %8s %12s %18s %22s\n", "setting", "kHz", "% core", "worst block, %", "instances per PC*");
    bool ok = true;
    double worst48 = 0.0;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (const auto& p : presets)
        {
            const auto r = runOnce (sr, p, seconds, reps, minRate);
            // estimate: all threads, 30 % headroom for the host and peaks — for reference, not a measurement
            const int inst = (int) (0.7 * 100.0 * cores / std::max (r.avgPct, 1e-9));
            std::printf ("%-30s %8.1f %12.3f %18.1f %22d\n", p.name, sr / 1000.0, r.avgPct, r.worstBlockPct, inst);
            if (sr == 48000.0)
            {
                worst48 = std::max (worst48, r.avgPct);
                ok &= r.avgPct <= budget;
            }
        }
    std::printf ("\n* estimate: 70 %% of all threads / instance load (host and SMT not counted).\n");
    std::printf ("result at 48 kHz: max %.3f %% of a core, budget %.2f %% — %s\n", worst48, budget,
                 ok ? "within budget" : "OVER BUDGET");
    return ok ? 0 : 1;
}
