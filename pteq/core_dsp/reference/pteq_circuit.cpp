#include "pteq_circuit.h"

#include <algorithm>
#include <cmath>

namespace pteq
{
CircuitParams CircuitParams::fromArray (const double* a, int n) noexcept
{
    CircuitParams q;
    double* f[] = { &q.gin, &q.nt, &q.N, &q.RL, &q.Lm, &q.phis, &q.q, &q.imb,
                    &q.B1, &q.B2, &q.Rl, &q.Rkd, &q.Rfb, &q.Rc, &q.Cc, &q.Rg, &q.Vbias, &q.Rk2, &q.Ck2,
                    &q.ax_mu, &q.ax_ex, &q.ax_kg1, &q.ax_kp, &q.ax_kvb, &q.ax_kgr,
                    &q.au_mu, &q.au_ex, &q.au_kg1, &q.au_kp, &q.au_kvb, &q.au_kgr, &q.a2, &q.fh, &q.b2imb, &q.aximb, &q.rlimb, &q.kgrimb, &q.Rs, &q.R43, &q.vcp, &q.vcpimb };
    static_assert (sizeof (f) / sizeof (f[0]) == kCount);
    for (int i = 0; i < std::min (n, kCount); ++i)
        *f[i] = a[i];
    return q;
}

namespace
{
    constexpr int N = Circuit::kN;
    constexpr double kPi = 3.14159265358979323846;

    struct Tube
    {
        double mu, ex, kg1, kp, kvb, kgr;
        // plate current (Koren) and its derivatives with respect to Vgk, Vpk — analytic
        double plate (double vgk, double vpk, double& dg, double& dp) const noexcept
        {
            dg = dp = 0.0;
            if (vpk <= 0.0)
                return 0.0;
            const double r = std::sqrt (kvb + vpk * vpk);
            const double arg = kp * (1.0 / mu + vgk / r);
            double sp, sig;
            if (arg > 30.0)
            {
                sp = arg;
                sig = 1.0;
            }
            else
            {
                const double e = std::exp (arg);
                sp = std::log1p (e);
                sig = e / (1.0 + e);
            }
            const double E1 = vpk / kp * sp;
            if (E1 <= 0.0)
                return 0.0;
            const double I = 2.0 * std::pow (E1, ex) / kg1;
            const double dIdE = ex * I / E1;
            dg = dIdE * vpk * sig / r;
            dp = dIdE * (sp / kp - vpk * vpk * sig * vgk / (r * r * r));
            return I;
        }
        double grid (double vgk, double& d) const noexcept
        {
            if (vgk <= 0.0)
            {
                d = 0.0;
                return 0.0;
            }
            const double s = std::sqrt (vgk);
            d = 1.5 * kgr * s;
            return kgr * vgk * s;
        }
    };

    Tube axA (const CircuitParams& p) { return { p.ax_mu, p.ax_ex, p.ax_kg1 * (1.0 + 0.5 * p.aximb), p.ax_kp, p.ax_kvb, p.ax_kgr }; }
    Tube axB (const CircuitParams& p) { return { p.ax_mu, p.ax_ex, p.ax_kg1 * (1.0 - 0.5 * p.aximb), p.ax_kp, p.ax_kvb, p.ax_kgr }; }
    Tube auA (const CircuitParams& p) { return { p.au_mu, p.au_ex, p.au_kg1 * (1.0 + 0.5 * p.imb), p.au_kp, p.au_kvb, p.au_kgr * (1.0 + 0.5 * p.kgrimb) }; }
    Tube auB (const CircuitParams& p) { return { p.au_mu, p.au_ex, p.au_kg1 * (1.0 - 0.5 * p.imb), p.au_kp, p.au_kvb, p.au_kgr * (1.0 - 0.5 * p.kgrimb) }; }

    // Gaussian elimination with pivoting; returns the determinant (0 — singular); with f != nullptr solves J·d = f
    double eliminate (double (*J)[N], double* f, double* d, int n) noexcept
    {
        double M[N][N + 1];
        for (int i = 0; i < n; ++i)
        {
            for (int j = 0; j < n; ++j)
                M[i][j] = J[i][j];
            M[i][n] = f != nullptr ? f[i] : 0.0;
        }
        double det = 1.0;
        for (int c = 0; c < n; ++c)
        {
            int piv = c;
            for (int r = c + 1; r < n; ++r)
                if (std::abs (M[r][c]) > std::abs (M[piv][c]))
                    piv = r;
            if (std::abs (M[piv][c]) < 1e-300)
                return 0.0;
            if (piv != c)
            {
                for (int j = c; j <= n; ++j)
                    std::swap (M[c][j], M[piv][j]);
                det = -det;
            }
            det *= M[c][c];
            for (int r = c + 1; r < n; ++r)
            {
                const double k = M[r][c] / M[c][c];
                if (k != 0.0)
                    for (int j = c; j <= n; ++j)
                        M[r][j] -= k * M[c][j];
            }
        }
        if (d != nullptr)
            for (int i = n - 1; i >= 0; --i)
            {
                double s = M[i][n];
                for (int j = i + 1; j < n; ++j)
                    s -= M[i][j] * d[j];
                d[i] = s / M[i][i];
            }
        return det;
    }
} // namespace

double Circuit::im (double ph, double& d) const noexcept
{
    const double u = std::abs (ph / p.phis);
    const double uq = std::pow (u, p.q);
    d = (1.0 + (p.q + 1.0) * uq + 2.0 * p.a2 * ph / p.phis) / p.Lm;
    return (ph * (1.0 + uq) + p.a2 * ph * ph / p.phis) / p.Lm;
}

// Unknowns: 0 vka, 1 vkb, 2 vc, 3 vpa, 4 vpb, 5/6 12AX7 grids (iteration 38), 7 e (primary plate-to-plate EMF; in
// kDC mode — the flux φ at e = 0). E is the last index (the minor for Lm is taken over it). States (constant within Newton):
// ucA/ucB (coupling), vkA/vkB (12AU7 cathodes), φ. Residuals are currents in mA.
// Iteration 38: the input is a ±vin/2 source through the resistance of half the interstage transformer secondary (Rs), 43k between the grids; the 12AX7 grid
// current with contact potential vcp (starts at Vgk > −vcp; for the halves — vcp ± vcpimb/2). With Rs → 0 — as before.
void Circuit::residual (double vin, const double* v, Mode mode, double* f, double (*J)[N]) const noexcept
{
    constexpr int E = N - 1, GA = 5, GB = 6;
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j)
            J[i][j] = 0.0;
    const Tube t1 = axA (p), t1b = axB (p), ta = auA (p), tb = auB (p);
    const double vka = v[0], vkb = v[1], vc = v[2], vpa = v[3], vpb = v[4], vg1a = v[GA], vg1b = v[GB];
    const bool dc = mode == kDC;
    const double e = dc ? 0.0 : v[E];
    const double de = dc ? 0.0 : 1.0;
    const double gfb = 1.0 / p.Rfb, gkd = 1.0 / p.Rkd, gg = 1.0 / p.Rg;
    const double gs = 1.0 / std::max (p.Rs, 1e-3), g43 = 1.0 / p.R43;
    const double RlA = p.Rl * (1.0 + 0.5 * p.rlimb), RlB = p.Rl * (1.0 - 0.5 * p.rlimb);
    const double e3 = p.nt * e;
    const double A = vc - 0.5 * e3, B = vc + 0.5 * e3;
    double gA, pA, gB, pB, dIgA, dIgB;
    const double Ia = t1.plate (vg1a - vka, vpa - vka, gA, pA);
    const double Ib = t1b.plate (vg1b - vkb, vpb - vkb, gB, pB);
    const double IgA = t1.grid (vg1a - vka + p.vcp + 0.5 * p.vcpimb, dIgA);
    const double IgB = t1b.grid (vg1b - vkb + p.vcp - 0.5 * p.vcpimb, dIgB);
    const double iA = (vka - A) * gfb, iB = (vkb - B) * gfb;
    // 12AX7 cathodes: plate + grid current
    f[0] = Ia + IgA - iA - (vka - vkb) * gkd;
    J[0][0] = -gA - pA - dIgA - gfb - gkd; J[0][3] = pA; J[0][1] = gkd; J[0][2] = gfb; J[0][E] = -0.5 * p.nt * gfb * de;
    J[0][GA] = gA + dIgA;
    f[1] = Ib + IgB - iB - (vkb - vka) * gkd;
    J[1][1] = -gB - pB - dIgB - gfb - gkd; J[1][4] = pB; J[1][0] = gkd; J[1][2] = gfb; J[1][E] = 0.5 * p.nt * gfb * de;
    J[1][GB] = gB + dIgB;
    f[2] = iA + iB - vc / p.Rc;
    J[2][0] = gfb; J[2][1] = gfb; J[2][2] = -2.0 * gfb - 1.0 / p.Rc;
    // 12AX7 grids: source through Rs, 43k between the grids, grid current
    f[GA] = (0.5 * vin - vg1a) * gs - (vg1a - vg1b) * g43 - IgA;
    J[GA][GA] = -gs - g43 - dIgA; J[GA][GB] = g43; J[GA][0] = dIgA;
    f[GB] = (-0.5 * vin - vg1b) * gs - (vg1b - vg1a) * g43 - IgB;
    J[GB][GB] = -gs - g43 - dIgB; J[GB][GA] = g43; J[GB][1] = dIgB;
    // 12AU7 grids: vg = vp − uc (the coupling is a voltage source for the signal)
    const double vga = vpa - ucA, vgb = vpb - ucB;
    double dga, dgb;
    const double iga = ta.grid (vga - vkA, dga), igb = tb.grid (vgb - vkB, dgb);
    f[3] = (p.B1 - vpa) / RlA - Ia - (vga - p.Vbias) * gg - iga;
    J[3][3] = -1.0 / RlA - pA - gg - dga; J[3][0] = gA + pA; J[3][GA] = -gA;
    f[4] = (p.B1 - vpb) / RlB - Ib - (vgb - p.Vbias) * gg - igb;
    J[4][4] = -1.0 / RlB - pB - gg - dgb; J[4][1] = gB + pB; J[4][GB] = -gB;
    // 12AU7 and the core: primary ampere-turns = magnetising + load + tertiary (referred to plate-to-plate)
    double g2a, p2a, g2b, p2b;
    const double Pa = ta.plate (vga - vkA, p.B2A() - 0.5 * e - vkA, g2a, p2a);
    const double Pb = tb.plate (vgb - vkB, p.B2B() + 0.5 * e - vkB, g2b, p2b);
    const double Rld = p.N * p.N * p.RL;
    double dim = 0.0, imv = 0.0;
    if (dc)
        imv = im (v[E], dim);
    else if (mode == kTransient)
        imv = im (phi + h * (e + ePrev), dim);
    f[E] = 0.5 * (Pa - Pb) - e / Rld - imv - 0.5 * p.nt * (iA - iB);
    J[E][3] = 0.5 * g2a; J[E][4] = -0.5 * g2b;
    J[E][0] = -0.5 * p.nt * gfb; J[E][1] = 0.5 * p.nt * gfb;
    if (dc)
        J[E][E] = -dim;
    else
        J[E][E] = -0.25 * (p2a + p2b) - 1.0 / Rld - dim * h - 0.5 * p.nt * p.nt * gfb;
    for (int i = 0; i < N; ++i)
    {
        f[i] *= 1e3;
        for (int j = 0; j < N; ++j)
            J[i][j] *= 1e3;
    }
}

bool Circuit::solve (double vin, double* v, Mode mode, int maxIt) const noexcept
{
    for (int it = 0; it < maxIt; ++it)
    {
        double f[N], J[N][N], d[N];
        residual (vin, v, mode, f, J);
        if (eliminate (J, f, d, N) == 0.0)
            return false;
        double nrm = 0.0;
        for (int i = 0; i < N; ++i)
        {
            v[i] -= std::clamp (d[i], -20.0, 20.0);
            nrm = std::max (nrm, std::abs (d[i]));
        }
        lastIt = it + 1;
        if (nrm < 1e-11)
            return true;
    }
    return false;
}

void Circuit::reset() noexcept
{
    // rest: coupling and 12AU7 cathodes to equilibrium (grid at bias, cathode = Rk2·side current), bias flux
    const Tube ta = auA (p), tb = auB (p);
    double v[N] = { 1.3, 1.3, 1.0, 140.0, 140.0, 0.0, 0.0, 0.0 };
    ucA = ucB = 140.0 - p.Vbias;
    auto settle = [this] (const Tube& t, double& vk, double b2)
    {
        double lo = 0.0, hi = p.Vbias + 30.0;
        for (int i = 0; i < 100; ++i)
        {
            vk = 0.5 * (lo + hi);
            double a, b;
            const double I = t.plate (p.Vbias - vk, b2 - vk, a, b);
            if (vk - p.Rk2 * I > 0.0)
                hi = vk;
            else
                lo = vk;
        }
    };
    settle (ta, vkA, p.B2A());
    settle (tb, vkB, p.B2B());
    for (int k = 0; k < 6; ++k)
    {
        solve (0.0, v, kDC, 200);
        ucA = v[3] - p.Vbias;
        ucB = v[4] - p.Vbias;
    }
    uc0A = ucA;
    uc0B = ucB;
    phi = v[N - 1];
    v[N - 1] = 0.0;
    std::copy (v, v + N, x);
    ePrev = 0.0;
    double a, b;
    ta.plate (p.Vbias - vkA, p.B2A() - vkA, g0A, p0A);
    tb.plate (p.Vbias - vkB, p.B2B() - vkB, g0B, p0B);
    vk0A = vkA;
    vk0B = vkB;
    icm0 = 0.5 * (vkA + vkB) / p.Rk2;
    (void) a;
    (void) b;
}

void Circuit::prepare (double sampleRate, const CircuitParams& params) noexcept
{
    p = params;
    fs = sampleRate;
    dt = 1.0 / fs;
    h = 0.5 * dt;
    const bool autoLm = p.Lm <= 0.0;
    if (autoLm)
        p.Lm = 1.0;
    reset();
    double f[N], J[N][N];
    if (autoLm)
    {
        // loop pole: det(M − dim·1e3/s·E55) = 0 -> s = dim·1e3·minor55 / det M; we need s = −2π·fh
        residual (0.0, x, kMid, f, J);
        const double det = eliminate (J, nullptr, nullptr, N);
        const double minor = eliminate (J, nullptr, nullptr, N - 1);
        double d1;
        im (phi, d1); // with Lm = 1: d1 = k0 (curve shape at the operating point)
        const double dimReq = -2.0 * kPi * p.fh * det / (1e3 * minor);
        p.Lm = d1 / dimReq;
    }
    // normalisation: small-signal gain at mid frequencies (Lm open) = 1
    const double d = 1e-4;
    double vp[N], vm[N];
    std::copy (x, x + N, vp);
    std::copy (x, x + N, vm);
    solve (p.gin * d, vp, kMid, 100);
    solve (-p.gin * d, vm, kMid, 100);
    const double G = (vp[N - 1] - vm[N - 1]) / p.N / (2.0 * d);
    outScale = G != 0.0 ? 1.0 / G : 1.0;
}

double Circuit::process (double xin) noexcept
{
    const double vin = p.gin * xin;
    double v[N];
    std::copy (x, x + N, v);
    if (! solve (vin, v, kTransient, 60))
    {
        std::copy (x, x + N, v);
        solve (vin, v, kTransient, 400);
    }
    std::copy (v, v + N, x);
    const double e = v[N - 1];
    // states (explicit; τ >> dt): coupling — grid current with return through Rg
    const Tube ta = auA (p), tb = auB (p);
    const double vga = v[3] - ucA, vgb = v[4] - ucB;
    double a, b;
    const double iga = ta.grid (vga - vkA, a), igb = tb.grid (vgb - vkB, b);
    const double vpa2 = p.B2A() - 0.5 * e, vpb2 = p.B2B() + 0.5 * e;
    const double Pa = ta.plate (vga - vkA, vpa2 - vkA, a, b);
    const double Pb = tb.plate (vgb - vkB, vpb2 - vkB, a, b);
    // cathodes: the common-mode part of the side currents (the small signal of a push-pull stage is differential and does not get here,
    // class AB rectification does); the old "current minus linear part" variant gave a false charge in cutoff
    const double icm = 0.5 * (Pa + iga + Pb + igb);
    ucA += dt * (iga - (ucA - uc0A) / p.Rg) / p.Cc;
    ucB += dt * (igb - (ucB - uc0B) / p.Rg) / p.Cc;
    // iteration 37: the cathodes move RELATIVE TO THEIR OWN REST by a common shift (with imbalance the sides rest differently; the old
    // common charge pulled both cathodes to one potential — the operating point drifted from the one Lm and the
    // normalisation were computed at, and the LF roll-off stopped being first order). With imb = 0 identical to before.
    const double ddk = dt * ((icm - icm0) - (vkA - vk0A) / p.Rk2) / p.Ck2;
    vkA += ddk;
    vkB += ddk;
    phi += h * (e + ePrev);
    ePrev = e;
    return e / p.N * outScale;
}

void Circuit::probe (double* o) const noexcept
{
    for (int i = 0; i < 5; ++i)
        o[i] = x[i];
    o[5] = x[N - 1]; // e
    o[6] = phi;
    o[7] = x[3] - ucA;
    o[8] = x[4] - ucB;
    o[9] = vkA;
    o[10] = vkB;
    const Tube ta = auA (p), tb = auB (p);
    double a, b;
    o[11] = ta.plate (o[7] - vkA, p.B2A() - 0.5 * x[N - 1] - vkA, a, b);
    o[12] = tb.plate (o[8] - vkB, p.B2B() + 0.5 * x[N - 1] - vkB, a, b);
    o[13] = ta.grid (o[7] - vkA, a);
    o[14] = tb.grid (o[8] - vkB, a);
    o[15] = outScale;
    o[16] = lastIt;
    o[17] = p.Lm;
    o[18] = x[5]; // 12AX7 grids (iteration 38)
    o[19] = x[6];
}
} // namespace pteq
