#include "pteq_processor.h"

#include <algorithm>
#include <cmath>

#include "pteq_constants.h"

namespace pteq
{
void Processor::prepare (double sampleRate, int maxBlockSize)
{
    int log2f = 0;
    while (sampleRate * (1 << log2f) < minInternalRate - 1.0 && log2f < 4)
        ++log2f;
    factor = 1 << log2f;
    fsInternal = sampleRate * factor;
    int log2r = 0; // internal rate of the reference mode (Render) for the same host rate
    while (sampleRate * (1 << log2r) < kMinInternalRate - 1.0 && log2r < 4)
        ++log2r;
    const double referenceRate = sampleRate * (1 << log2r);
    maxBlock = maxBlockSize;
    // Latency correction towards the original k::tau (either sign): with tau < 0 we report extra samples more
    // and delay internally by extra - |tau| (in samples of the internal rate).
    const int extra = k::tau < 0.0 ? static_cast<int> (std::ceil (-k::tau * sampleRate)) : 0;
    const double internalDelay = extra * factor + k::tau * fsInternal;
    for (int c = 0; c < kMaxChannels; ++c)
    {
        os[static_cast<size_t> (c)].prepare (sampleRate, log2f, maxBlockSize);

        net[static_cast<size_t> (c)].prepare (fsInternal, internalDelay, referenceRate);
    }
    os2.prepare (sampleRate, log2f, maxBlockSize);
    nlMid.assign (static_cast<size_t> (maxBlockSize) * static_cast<size_t> (factor), Network::NlMid {});
    hostLp.prepare (sampleRate, maxBlockSize, kMaxChannels);
    {
        // modelVersion 13: coefficients of the output term (bilinear transform with pre-warping, like scipy butter/onepole)
        const double pi = 3.14159265358979323846;
        const double K = std::tan (pi * std::min (k::V13_OUT_f, 0.45 * sampleRate) / sampleRate);
        const double r2 = std::sqrt (2.0), nrm = 1.0 / (1.0 + r2 * K + K * K);
        oLb0 = K * K * nrm;
        oLb1 = 2.0 * oLb0;
        oLb2 = oLb0;
        oLa1 = 2.0 * (K * K - 1.0) * nrm;
        oLa2 = (1.0 - r2 * K + K * K) * nrm;
        const double Ke = std::tan (pi * (1.0 / (2.0 * pi * k::V13_OUT_te)) / sampleRate);
        oEb = Ke / (1.0 + Ke);
        oEa1 = (Ke - 1.0) / (1.0 + Ke);
        const double Kh = std::tan (pi * k::V13_OUT_hp / sampleRate);
        oHb = 1.0 / (1.0 + Kh);
        oHa1 = (Kh - 1.0) / (1.0 + Kh);
        const double Kz = std::tan (pi * std::min (k::V19_OUT_fz, 0.45 * sampleRate) / sampleRate);
        oZb = Kz / (1.0 + Kz);
        oZa1 = (Kz - 1.0) / (1.0 + Kz);
        const double Ka = std::tan (pi * k::V19_OUT_fa / sampleRate); // AP1 (s − wa)/(s + wa), bilinear with pre-warping
        oApb0 = (1.0 - Ka) / (1.0 + Ka);
        oApa1 = (Ka - 1.0) / (1.0 + Ka);
        // inverse bilinear coupling HPF fh: term 253 is computed from the output BEFORE the coupling (with the DC of asymmetric clipping),
        // as in the simulator; the 0.002 Hz leak only counters rounding error accumulation
        const double Kf = std::tan (pi * k::fh / sampleRate);
        oIb = 1.0 / (1.0 + Kf);
        oIa1 = (Kf - 1.0) / (1.0 + Kf);
        oIleak = 1.0 - 2.0 * pi * k::V20_OUT_leak / sampleRate;
    }
    latency = os[0].latencySamples() + extra + (net[0].postLatency() + net[0].preLatency()) / factor + hostLp.latencySamples();
    for (auto& d : delay)
        d.assign (static_cast<size_t> (latency + 1), 0.0f);
    hostRate = sampleRate;
    for (auto& d : dryLine)
        d.assign (static_cast<size_t> (latency + 1), 0.0f);
    for (auto& d : dry)
        d.assign (static_cast<size_t> (maxBlockSize), 0.0f);
    driveComp.assign (static_cast<size_t> (maxBlockSize), 1.0);
    driveHist.assign (static_cast<size_t> (latency + 1), 1.0);
    first = true;
    reset();
}

void Processor::reset()
{
    resetModelState();
    for (auto& d : delay)
        std::fill (d.begin(), d.end(), 0.0f);
    delayPos.fill (0);
    for (auto& d : dryLine)
        std::fill (d.begin(), d.end(), 0.0f);
    dryPos.fill (0);
    snapExtras();
}

void Processor::snapExtras() noexcept
{
    // extra features: straight to the target, no transitions
    mixCur = extrasTarget.mix;
    driveCur = std::pow (10.0, extrasTarget.driveDb / 20.0);
    std::fill (driveHist.begin(), driveHist.end(), driveCur);
    driveHistPos = 0;
    driveTail = driveCur == 1.0 ? 0 : 1;
    modeCur = modePrev = extrasTarget.mode;
    fadeState = 0;
    fade = 0.0;
    encA = 1.0;
}

void Processor::resetModelState() noexcept
{
    for (auto& o : os)
        o.reset();
    os2.reset();
    hostLp.reset();
    outH2.fill (OutH2State {});
    net[0].initStereoNl (snl);
    slin.reset();
    for (auto& n : net)
        n.reset();
}

void Processor::pushDelay (const float* x, float* outOrNull, int ch, int n) noexcept
{
    auto& d = delay[static_cast<size_t> (ch)];
    const int L = static_cast<int> (d.size());
    int& p = delayPos[static_cast<size_t> (ch)];
    for (int i = 0; i < n; ++i)
    {
        d[static_cast<size_t> (p)] = x[i];
        p = (p + 1) % L; // now p points to the oldest sample: delay L - 1 = latency
        if (outOrNull != nullptr)
            outOrNull[i] = d[static_cast<size_t> (p)];
    }
}

void Processor::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, kMaxChannels);
    // a non-finite input sample (from a broken source upstream) is taken as silence: in the model's memory it would stay for
    // good and nothing but NaN would come out from then on
    for (int c = 0; c < numChannels; ++c)
        for (int i = 0; i < numSamples; ++i)
            if (! std::isfinite (channels[c][i]))
                channels[c][i] = 0.0f;
    const bool pass = bypassed || ! pending.power;
    if (first)
        snapExtras(); // nothing heard yet (a project just loaded): the saved values from the first sample, no glide
    for (int done = 0; done < numSamples;)
    {
        const int n = std::min (maxBlock, numSamples - done);
        float* x[kMaxChannels] {};
        for (int c = 0; c < numChannels; ++c)
        {
            x[c] = channels[c] + done;
            // dry signal (the input delayed by latency): the line is always up to date — enabling mix brings no garbage
            auto& d = dryLine[static_cast<size_t> (c)];
            const int L = static_cast<int> (d.size());
            int& pp = dryPos[static_cast<size_t> (c)];
            float* out = dry[static_cast<size_t> (c)].data();
            for (int i = 0; i < n; ++i)
            {
                d[static_cast<size_t> (pp)] = x[c][i];
                pp = pp + 1 == L ? 0 : pp + 1;
                out[i] = d[static_cast<size_t> (pp)];
            }
        }
        const bool need = ! pass
                          && (! (extrasTarget == Extras {}) || mixCur != 1.0 || driveCur != 1.0 || driveTail > 0
                              || modeCur != StereoMode::Stereo || fadeState != 0);
        if (need)
            extrasIn (x, numChannels, n);
        processMain (x, numChannels, n);
        if (need)
            extrasOut (x, numChannels, n);
        done += n;
    }
    // numbers that overflowed inside (an absurdly loud input): start again from empty memory with this block silent
    bool finite = true;
    for (int c = 0; c < numChannels; ++c)
        for (int i = 0; i < numSamples; ++i)
            finite &= std::isfinite (channels[c][i]);
    if (! finite)
    {
        reset();
        first = true; // the knob values too are taken anew
        glideStep = 0;
        for (int c = 0; c < numChannels; ++c)
            std::fill (channels[c], channels[c] + numSamples, 0.0f);
    }
}

void Processor::extrasIn (float* const* x, int nc, int n) noexcept
{
    const bool st = nc == 2;
    if (! st)
        modeCur = modePrev = StereoMode::Stereo;
    if (st && fadeState == 1 && fade >= 1.0)
    {
        modePrev = modeCur;
        modeCur = extrasTarget.mode;
        encA = 0.0;
        fadeState = 2;
    }
    if (st && (fadeState == 0 || fadeState == 3) && extrasTarget.mode != modeCur)
        fadeState = 1;
    auto isMs = [] (StereoMode m) { return m == StereoMode::Mid || m == StereoMode::Side; };
    if (st && fadeState == 2)
    {
        // input: (1 − a)·encoding of the old mode + a·the new one; meanwhile the output is dry
        const bool msPrev = isMs (modePrev), msCur = isMs (modeCur);
        const double da = 1.0 / (0.03 * hostRate);
        for (int i = 0; i < n; ++i)
        {
            encA = std::min (1.0, encA + da);
            const double l = x[0][i], r = x[1][i], m = (l + r) * 0.5, s = (l - r) * 0.5;
            const double a0 = msPrev ? m : l, b0 = msPrev ? s : r, a1 = msCur ? m : l, b1 = msCur ? s : r;
            x[0][i] = static_cast<float> (a0 + (a1 - a0) * encA);
            x[1][i] = static_cast<float> (b0 + (b1 - b0) * encA);
        }
        if (encA >= 1.0)
            fadeState = 3;
    }
    else if (st && isMs (modeCur))
        for (int i = 0; i < n; ++i)
        {
            const float l = x[0][i], r = x[1][i];
            x[0][i] = (l + r) * 0.5f;
            x[1][i] = (l - r) * 0.5f;
        }
    // drive: a factor at the input (smoothed, step limited) and the inverse at the output, delayed by the latency
    const double target = std::pow (10.0, std::clamp (extrasTarget.driveDb, kDriveMinDb, kDriveMaxDb) / 20.0);
    const double dmax = 4.0 / (0.05 * hostRate); // the whole range in ~50 ms
    const int L = static_cast<int> (driveHist.size());
    for (int i = 0; i < n; ++i)
    {
        driveCur += std::clamp (target - driveCur, -dmax, dmax);
        driveHist[static_cast<size_t> (driveHistPos)] = driveCur;
        driveHistPos = driveHistPos + 1 == L ? 0 : driveHistPos + 1;
        driveComp[static_cast<size_t> (i)] = 1.0 / driveHist[static_cast<size_t> (driveHistPos)];
        if (driveCur != 1.0)
            for (int c = 0; c < nc; ++c)
                x[c][i] = static_cast<float> (x[c][i] * driveCur);
    }
    if (driveCur != 1.0)
        driveTail = L;
    else
        driveTail = std::max (0, driveTail - n);
}

void Processor::extrasOut (float* const* x, int nc, int n) noexcept
{
    const bool st = nc == 2;
    for (int c = 0; c < nc; ++c)
        for (int i = 0; i < n; ++i)
            if (driveComp[static_cast<size_t> (i)] != 1.0)
                x[c][i] = static_cast<float> (x[c][i] * driveComp[static_cast<size_t> (i)]);
    const float* dl = dry[0].data();
    const float* dr = st ? dry[1].data() : nullptr;
    if (st)
        switch (modeCur)
        {
            case StereoMode::Stereo: break;
            case StereoMode::Left: std::copy (dr, dr + n, x[1]); break;
            case StereoMode::Right: std::copy (dl, dl + n, x[0]); break;
            case StereoMode::Mid:
                for (int i = 0; i < n; ++i)
                {
                    const float m = x[0][i], s = (dl[i] - dr[i]) * 0.5f;
                    x[0][i] = m + s;
                    x[1][i] = m - s;
                }
                break;
            case StereoMode::Side:
                for (int i = 0; i < n; ++i)
                {
                    const float m = (dl[i] + dr[i]) * 0.5f, s = x[1][i];
                    x[0][i] = m + s;
                    x[1][i] = m - s;
                }
                break;
        }
    // mix and the mode transition: y = dry + (processed − dry) · mix · (1 − fade)
    const double mt = std::clamp (extrasTarget.mix, 0.0, 1.0);
    const double mmax = 1.0 / (0.02 * hostRate);
    const double fStep = fadeState == 1 ? 1.0 / (0.01 * hostRate) : fadeState == 3 ? -1.0 / (0.02 * hostRate) : 0.0;
    for (int i = 0; i < n; ++i)
    {
        mixCur += std::clamp (mt - mixCur, -mmax, mmax);
        fade = std::clamp (fade + fStep, 0.0, 1.0);
        const double w = mixCur * (1.0 - fade);
        if (w == 1.0)
            continue;
        for (int c = 0; c < nc; ++c)
        {
            const double d = dry[static_cast<size_t> (c)][static_cast<size_t> (i)];
            x[c][i] = static_cast<float> (d + (x[c][i] - d) * w);
        }
    }
    if (fadeState == 3 && fade <= 0.0)
        fadeState = 0;
}

void Processor::applyCurrent (bool redesignPre) noexcept
{
    if (redesignPre)
        ++fullDesigns;
    net[0].setSettings (current, nullptr, redesignPre);
    for (size_t c = 1; c < net.size(); ++c)
        net[c].setSettings (current, &net[0], redesignPre); // the Live-mode correction is computed once
    outGain = current.outputOff ? 0.0 : std::pow (10.0, current.outputDb / 20.0);
    net[0].syncStereoNl (snl); // model version and the coefficients that depend on it (states as they were)
}

namespace
{
    /** Knob values that glide (switches, the model version and on/off jump). */
    double* glideField (Settings& s, int i) noexcept
    {
        switch (i)
        {
            case 0: return &s.lfBoost;
            case 1: return &s.lfAtten;
            case 2: return &s.hfBoost;
            case 3: return &s.hfQ;
            case 4: return &s.hfAtten;
            default: return &s.outputDb;
        }
    }
    constexpr int kGlideFields = 6;
} // namespace

void Processor::processMain (float* const* channels, int numChannels, int numSamples) noexcept
{
    if (first)
    {
        current = pending; // a new instance or after reset: straight to the target
        applyCurrent();
        outGainCur = outGain;
        first = false;
    }
    else if (! (pending == current))
    {
        // switches jump; the knobs keep their current values and glide below
        Settings t = pending;
        for (int k = 0; k < kGlideFields; ++k)
            *glideField (t, k) = *glideField (current, k);
        if (! (t == current))
        {
            current = t;
            applyCurrent();
        }
    }
    if (pending == current)
    {
        processChunk (channels, numChannels, numSamples);
        return;
    }
    // knob moves: the network values follow the knob in steps of kGlideBlock host samples, each step an exponential approach
    // (time constant kGlideMs); the last step lands exactly on the target, so at rest the sound is the same as before
    for (int done = 0; done < numSamples;)
    {
        int n = std::min (kGlideBlock, numSamples - done);
        const double a = 1.0 - std::exp (-n / (kGlideMs * 1e-3 * hostRate));
        for (int k = 0; k < kGlideFields; ++k)
        {
            double& c = *glideField (current, k);
            const double tg = *glideField (pending, k), span = k == 5 ? 24.0 : 1.0;
            c += (tg - c) * a;
            if (std::abs (tg - c) < 1e-4 * span)
                c = tg;
        }
        if (pending == current)
        {
            applyCurrent(); // the exact design for the target (at rest the sound is as before)
            glideStep = 0;
            n = numSamples - done; // arrived: the rest of the block in one piece, not a full design every two samples
        }
        else
        {
            // the FIR correction (Live mode) is designed once per kGlidePreSteps steps; its taps move in between
            if (glideStep % kGlidePreSteps == 0)
            {
                Settings end = current; // the knob values at the end of this segment
                for (int k = 0; k < kGlideFields; ++k)
                {
                    double& c = *glideField (end, k);
                    const double tg = *glideField (pending, k);
                    c = tg + (c - tg) * std::pow (1.0 - a, kGlidePreSteps - 1);
                }
                net[0].glidePreStart (end);
            }
            ++glideStep;
            const int st = (glideStep - 1) % kGlidePreSteps + 1;
            applyCurrent (false);
            net[0].glidePreStep (static_cast<double> (st) / kGlidePreSteps);
            for (size_t c = 1; c < net.size(); ++c)
                net[c].glidePreStep (0.0, &net[0]);
        }
        float* x[kMaxChannels] {};
        for (int c = 0; c < numChannels; ++c)
            x[c] = channels[c] + done;
        processChunk (x, numChannels, n);
        done += n;
    }
}

void Processor::processChunk (float* const* channels, int numChannels, int numSamples) noexcept
{
    const bool passThrough = bypassed || ! current.power;

    if (numChannels == 2 && ! passThrough)
    {
        // stereo: resampling of both channels in one SIMD pass, the network per channel on interleaved pairs
        for (int done = 0; done < numSamples;)
        {
            const int n = std::min (maxBlock, numSamples - done);
            float* l = channels[0] + done;
            float* r = channels[1] + done;
            pushDelay (l, nullptr, 0, n);
            pushDelay (r, nullptr, 1, n);
            inputStage (l, n);
            inputStage (r, n);
            double* up = os2.upsample (l, r, n);
            const int N = n * factor;
            if (snl.on && net[0].stereoNlUsable() && net[0].liveStereoUsable())
            {
                // Live mode: input, nonlinearity and output of both channels in SIMD passes
                Network::processLiveStereo (net[0], net[1], slin, snl, up, N, nlMid.data());
            }
            else if (snl.on && net[0].stereoNlUsable())
            {
                // nonlinearity of both channels in one SIMD pass (byte-identical to per-channel)
                for (int i = 0; i < N; ++i)
                {
                    double a = net[0].processIn (up[2 * i]), b = net[1].processIn (up[2 * i + 1]);
                    Network::processStereoNl (snl, a, b);
                    up[2 * i] = net[0].processOut (a);
                    up[2 * i + 1] = net[1].processOut (b);
                }
            }
            else
                for (int i = 0; i < N; ++i)
                {
                    up[2 * i] = net[0].process (up[2 * i]);
                    up[2 * i + 1] = net[1].process (up[2 * i + 1]);
                }
            os2.downsample (up, l, r, n);
            outputStage2 (l, r, n);
            if (outGainCur == outGain)
                for (int i = 0; i < n; ++i)
                {
                    l[i] = static_cast<float> (l[i] * outGain);
                    r[i] = static_cast<float> (r[i] * outGain);
                }
            else
            {
                // the output level glides linearly across the block to its new value
                const double g0 = outGainCur, dg = (outGain - g0) / n;
                for (int i = 0; i < n; ++i)
                {
                    const double g = g0 + dg * (i + 1);
                    l[i] = static_cast<float> (l[i] * g);
                    r[i] = static_cast<float> (r[i] * g);
                }
                outGainCur = outGain;
            }
            hostLp.process (l, 0, n);
            hostLp.process (r, 1, n);
            done += n;
        }
        return;
    }

    for (int c = 0; c < numChannels; ++c)
    {
        float* x = channels[c];
        for (int done = 0; done < numSamples;)
        {
            const int n = std::min (maxBlock, numSamples - done);
            float* blk = x + done;
            if (passThrough)
            {
                // bypass and power off: an exact copy of the input with the same latency
                pushDelay (blk, blk, c, n);
            }
            else
            {
                pushDelay (blk, nullptr, c, n); // the delay line is always up to date — switching brings no garbage
                inputStage (blk, n);
                double* up = os[static_cast<size_t> (c)].upsample (blk, n);
                auto& nw = net[static_cast<size_t> (c)];
                const int N = n * factor;
                for (int i = 0; i < N; ++i)
                    up[i] = nw.process (up[i]);
                os[static_cast<size_t> (c)].downsample (up, blk, n);
                outputStage (blk, c, n);
                if (outGainCur == outGain)
                    for (int i = 0; i < n; ++i)
                        blk[i] = static_cast<float> (blk[i] * outGain);
                else
                {
                    const double g0 = outGainCur, dg = (outGain - g0) / n;
                    for (int i = 0; i < n; ++i)
                        blk[i] = static_cast<float> (blk[i] * (g0 + dg * (i + 1)));
                    if (c + 1 == numChannels)
                        outGainCur = outGain;
                }
                hostLp.process (blk, c, n);
            }
            done += n;
        }
    }
}
void Processor::inputStage (float* x, int n) const noexcept
{
    // modelVersion 11 (iteration 150): the input stage before the EQ — an odd addition above a threshold
    // c·sign(x)·max(|x| − a0, 0)²; material does not reach the threshold. Versions 1–10 unchanged (the input is not touched).
    if (current.modelVersion < 11)
        return;
    constexpr double a0 = k::V11_IN_a0, c = k::V11_IN_c;
    for (int i = 0; i < n; ++i)
    {
        const double v = x[i];
        const double e = std::abs (v) - a0;
        if (e > 0.0)
            x[i] = static_cast<float> (v + c * (v >= 0.0 ? 1.0 : -1.0) * e * e);
    }
}

double Processor::outKpa (OutH2State& s, double y, bool pre) const noexcept
{
    // modelVersion 19 (iteration 253): LF H2 with the clipping phase from the output flux. y is the output after the fh coupling with the v13 addition.
    // modelVersion 20 (iteration 254): flux from the output BEFORE the coupling, with the DC of asymmetric clipping, as in the simulator:
    // y_pre[n] = y_pre[n−1] + (y[n] + a1·y[n−1]) / b (inverse HPF). In 19 — from the output after the coupling (no DC).
    if (pre)
    {
        s.ipre = oIleak * s.ipre + (y + oIa1 * s.iprev) / oIb;
        s.iprev = y;
        y = s.ipre;
    }
    const double zq = (oZb * y + s.zz) * (50.0 / k::V19_OUT_fz);
    s.zz = oZb * y - oZa1 * (zq * (k::V19_OUT_fz / 50.0));
    const double az = std::abs (zq);
    const double e = oEb * az + s.zez;
    s.zez = oEb * az - oEa1 * e;
    const double ec = std::min (e, k::V19_OUT_c);
    const double u = ec * ec * zq * zq;
    const double ap = oApb0 * u - s.apx - oApa1 * s.apy;
    s.apx = u;
    s.apy = ap;
    const double d = k::V19_OUT_ka * ap;
    const double h = oHb * d + s.zh2;
    s.zh2 = -oHb * d - oHa1 * h;
    return h;
}

void Processor::outputStage (float* x, int ch, int n) noexcept
{
    // modelVersion 13 (iteration 185): after the limiter (before the output gain) — y += HPF(k·E·q²), q = 200 Hz LPF of the output,
    // E = envelope of |q| (τ 0.5 s). A pure LF second harmonic that grows as level³ and saturates together with the output;
    // small on short hits. Versions 1–12 unchanged.
    if (current.modelVersion < 13)
        return;
    auto& s = outH2[static_cast<size_t> (ch)];
    const double kk = k::V13_OUT_k;
    const bool v19 = current.modelVersion >= 19;
    const bool v20 = current.modelVersion >= 20;
    for (int i = 0; i < n; ++i)
    {
        const double y = x[i];
        const double q = oLb0 * y + s.z1;
        s.z1 = oLb1 * y - oLa1 * q + s.z2;
        s.z2 = oLb2 * y - oLa2 * q;
        const double aq = std::abs (q);
        const double e = oEb * aq + s.ze;
        s.ze = oEb * aq - oEa1 * e;
        const double d = kk * e * q * q;
        const double h = oHb * d + s.zh;
        s.zh = -oHb * d - oHa1 * h;
        x[i] = static_cast<float> (y + (v19 ? h + outKpa (s, y + h, v20) : h));
    }
}

void Processor::outputStage2 (float* l, float* r, int n) noexcept
{
    // same as outputStage for channels 0 and 1 in one loop (two independent chains — byte-identical result)
    if (current.modelVersion < 13)
        return;
    auto& a = outH2[0];
    auto& b = outH2[1];
    const double kk = k::V13_OUT_k;
    const bool v19 = current.modelVersion >= 19;
    const bool v20 = current.modelVersion >= 20;
    for (int i = 0; i < n; ++i)
    {
        const double ya = l[i], yb = r[i];
        const double qa = oLb0 * ya + a.z1, qb = oLb0 * yb + b.z1;
        a.z1 = oLb1 * ya - oLa1 * qa + a.z2;
        b.z1 = oLb1 * yb - oLa1 * qb + b.z2;
        a.z2 = oLb2 * ya - oLa2 * qa;
        b.z2 = oLb2 * yb - oLa2 * qb;
        const double aqa = std::abs (qa), aqb = std::abs (qb);
        const double ea = oEb * aqa + a.ze, eb = oEb * aqb + b.ze;
        a.ze = oEb * aqa - oEa1 * ea;
        b.ze = oEb * aqb - oEa1 * eb;
        const double da = kk * ea * qa * qa, db = kk * eb * qb * qb;
        const double ha = oHb * da + a.zh, hb = oHb * db + b.zh;
        a.zh = -oHb * da - oHa1 * ha;
        b.zh = -oHb * db - oHa1 * hb;
        l[i] = static_cast<float> (ya + (v19 ? ha + outKpa (a, ya + ha, v20) : ha));
        r[i] = static_cast<float> (yb + (v19 ? hb + outKpa (b, yb + hb, v20) : hb));
    }
}
} // namespace pteq
