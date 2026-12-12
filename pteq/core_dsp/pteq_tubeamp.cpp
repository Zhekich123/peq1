#include "pteq_tubeamp.h"

#include <algorithm>
#include <cmath>

namespace pteq
{
namespace
{
    constexpr double kPi = 3.14159265358979323846;

    inline double softplus (double x) noexcept { return x > 0.0 ? x + std::log1p (std::exp (-x)) : std::log1p (std::exp (x)); }
    inline double sigmoid (double x) noexcept
    {
        if (x >= 0.0)
            return 1.0 / (1.0 + std::exp (-x));
        const double e = std::exp (x);
        return e / (1.0 + e);
    }
    inline void highpass (double fc, double fs, double& b0, double& b1, double& a1) noexcept
    {
        const double K = std::tan (kPi * std::min (fc, 0.45 * fs) / fs);
        b0 = 1.0 / (1.0 + K);
        b1 = -b0;
        a1 = (K - 1.0) / (1.0 + K);
    }
} // namespace

TubeAmpParams TubeAmpParams::fromArray (const double* a, int n) noexcept
{
    TubeAmpParams q;
    double* f[] = { &q.gin, &q.loop, &q.fi, &q.fo, &q.vb, &q.gam, &q.sg, &q.vgc, &q.sgc, &q.rg, &q.imb, &q.tk, &q.kk, &q.asat, &q.comp, &q.kp, &q.dk };
    static_assert (sizeof (f) / sizeof (f[0]) == kCount);
    for (int i = 0; i < std::min (n, kCount); ++i)
        *f[i] = a[i];
    return q;
}

double TubeAmp::current (double v, double& dI) const noexcept
{
    // side plate current: (sg·softplus(v/sg))^gam — a power law with a soft cutoff at v = 0
    const double s = p.sg * softplus (v / p.sg);
    const double I = std::pow (s, p.gam);
    dI = p.gam * (s > 0.0 ? I / s : 0.0) * sigmoid (v / p.sg);
    return I;
}

double TubeAmp::gridLimit (double v, double& dv) const noexcept
{
    // grid current: above vb + vgc the grid loads the interstage transformer — the grid voltage rises more slowly
    const double t = (v - (p.vb + p.vgc)) / p.sgc;
    dv = 1.0 - (1.0 - p.rg) * sigmoid (t);
    return v - (1.0 - p.rg) * p.sgc * softplus (t);
}

void TubeAmp::prepare (double sampleRate, const TubeAmpParams& params) noexcept
{
    fs = sampleRate;
    p = params;
    highpass (p.fi, fs, bi0, bi1, ai1);
    cm = kPi * p.fo / fs; // dt / (2 Lm), Lm = 1 / (2π fo) with load 1
    gk = std::exp (-1.0 / (std::max (p.tk, 1.0e-6) * fs));
    Gp = 1.0 + 0.5 * p.imb;
    Gn = 1.0 - 0.5 * p.imb;
    kpp = p.kp * (1.0 + 0.5 * p.dk);
    kpn = p.kp * (1.0 - 0.5 * p.dk);
    double dv, dI;
    const double vr = gridLimit (p.vb, dv);
    I0 = current (vr, dI);
    // quiescent: v = (Ip - In), di_d = dI (Gp + Gn)(g·dv - kp v)  ->  v = D g / (1 + D kp), D = dI dv (Gp + Gn)
    const double D = dI * (Gp + Gn);
    const double gain = D * dv / (1.0 + D * p.kp); // output per unit of grid voltage
    A = p.loop / std::max (gain, 1.0e-12);
    outScale = (1.0 + p.loop) / p.loop;
    c_b0 = 1.0;
    c_b1 = c_b2 = c_a1 = c_a2 = 0.0;
    if (p.comp > 0.5)
    {
        // small-signal LF loop response (2 poles: interstage and magnetising) -> 0.3 Hz HPF
        const double Reff = 1.0 / (1.0 + D * p.kp);
        const double wi = 2.0 * kPi * p.fi, wo = 2.0 * kPi * p.fo * Reff, wc = 2.0 * kPi * 0.3;
        const double B1 = (wi + wo) / (1.0 + p.loop), B0 = wi * wo / (1.0 + p.loop);
        const double C1 = std::sqrt (2.0) * wc, C0 = wc * wc;
        const double c = 2.0 * fs, c2 = c * c;
        const double n0 = c2 + B1 * c + B0, n1 = 2.0 * (B0 - c2), n2 = c2 - B1 * c + B0;
        const double d0 = c2 + C1 * c + C0, d1 = 2.0 * (C0 - c2), d2 = c2 - C1 * c + C0;
        c_b0 = n0 / d0;
        c_b1 = n1 / d0;
        c_b2 = n2 / d0;
        c_a1 = d1 / d0;
        c_a2 = d2 / d0;
    }
    reset();
}

void TubeAmp::reset() noexcept
{
    ai_x1 = ai_y1 = 0.0;
    im = vprev = 0.0;
    vk = 0.0;
    yo = 0.0;
    c_x1 = c_x2 = c_y1 = c_y2 = 0.0;
}

double TubeAmp::process (double x) noexcept
{
    const double xc = c_b0 * x + c_b1 * c_x1 + c_b2 * c_x2 - c_a1 * c_y1 - c_a2 * c_y2;
    c_x2 = c_x1;
    c_x1 = x;
    c_y2 = c_y1;
    c_y1 = xc;
    const double u = p.gin * xc;
    const double Si = bi1 * ai_x1 - ai1 * ai_y1; // g = bi0·a + Si
    const double im0 = im + cm * vprev;          // im(v) = im0 + cm·v
    double a = 0.0, g = 0.0, Ip = 0.0, In = 0.0;
    double v = yo;
    for (int it = 0; it < 20; ++it)
    {
        const double th = std::tanh (A * (u - v) / p.asat);
        a = p.asat * th;
        const double dade = A * (1.0 - th * th);
        g = bi0 * a + Si;
        double dlp, dln, dIp, dIn;
        const double lp = gridLimit (p.vb + g - vk, dlp);
        const double ln = gridLimit (p.vb - g - vk, dln);
        Ip = Gp * current (lp - kpp * v, dIp);
        In = Gn * current (ln + kpn * v, dIn);
        const double f = v - (Ip - In - (im0 + cm * v));
        // dIp/dv = Gp I'(·)(-dlp bi0 dade - kpp), dIn/dv = Gn I'(·)(dln bi0 dade + kpn)  ->  df/dv >= 1
        const double df = 1.0 + Gp * dIp * (dlp * bi0 * dade + kpp) + Gn * dIn * (dln * bi0 * dade + kpn) + cm;
        const double step = f / df;
        v -= step;
        if (std::abs (step) < 1.0e-12 * (1.0 + std::abs (v)))
            break;
    }
    {
        // values at the found v — for the states
        const double th = std::tanh (A * (u - v) / p.asat);
        a = p.asat * th;
        g = bi0 * a + Si;
        double d1, d2;
        Ip = Gp * current (gridLimit (p.vb + g - vk, d1) - kpp * v, d2);
        In = Gn * current (gridLimit (p.vb - g - vk, d1) + kpn * v, d2);
    }
    ai_x1 = a;
    ai_y1 = g;
    im = im0 + cm * v;
    vprev = v;
    yo = v;
    // cathode bias: rectified excess side current (class AB) through an RC
    const double target = p.kk * (Ip / Gp + In / Gn - 2.0 * I0);
    vk = target + gk * (vk - target);
    return v * outScale / p.gin;
}
} // namespace pteq
