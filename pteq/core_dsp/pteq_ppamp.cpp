#include "pteq_ppamp.h"

#include <algorithm>
#include <cmath>

namespace pteq
{
PPAmpParams PPAmpParams::fromArray (const double* a, int n) noexcept
{
    PPAmpParams q;
    double* f[] = { &q.gin, &q.beta, &q.N, &q.rsrc, &q.B1, &q.B2, &q.Rl, &q.Rk1, &q.Rk2, &q.Ck2, &q.Cc, &q.Rg, &q.Vbias, &q.RL, &q.imb, &q.Rkd, &q.Rfb, &q.Rc,
                     &q.ax_mu, &q.ax_ex, &q.ax_kg1, &q.ax_kp, &q.ax_kvb, &q.au_mu, &q.au_ex, &q.au_kg1, &q.au_kp, &q.au_kvb, &q.au_kgr, &q.fm, nullptr };
    for (int i = 0; i < std::min (n, kCount) && f[i] != nullptr; ++i)
        *f[i] = a[i];
    return q;
}

namespace
{
    inline double korenI (const Triode& t, double vgk, double vpk) noexcept
    {
        if (vpk <= 0.0)
            return 0.0;
        const double arg = t.kp * (1.0 / t.mu + vgk / std::sqrt (t.kvb + vpk * vpk));
        const double sp = arg > 30.0 ? arg : std::log1p (std::exp (arg)); // softplus
        const double e1 = vpk / t.kp * sp;
        return e1 > 0.0 ? 2.0 * std::pow (e1, t.ex) / t.kg1 : 0.0;
    }
} // namespace

double Triode::plate (double vgk, double vpk, double& dIdVg, double& dIdVp) const noexcept
{
    const double I = korenI (*this, vgk, vpk);
    const double h = 1e-4;
    dIdVg = (korenI (*this, vgk + h, vpk) - korenI (*this, vgk - h, vpk)) / (2 * h);
    dIdVp = (korenI (*this, vgk, vpk + h) - korenI (*this, vgk, vpk - h)) / (2 * h);
    return I;
}

double Triode::grid (double vgk, double& dIg) const noexcept
{
    if (vgk <= 0.0)
    {
        dIg = 0.0;
        return 0.0;
    }
    dIg = 1.5 * kgr * std::sqrt (vgk);
    return kgr * vgk * std::sqrt (vgk);
}

void PPAmp::solveStage1 (double vin, double vfb, Stage1& s) const noexcept
{
    // unknowns: Vka, Vkb, Vc (centre of the feedback winding), Vpa, Vpb.
    // Feedback winding: EMF vfb between the ends A = Vc + vfb/2 and B = Vc − vfb/2; the ends go through Rfb to the cathodes; Vc through Rc to ground;
    // Rkd between the cathodes. Plates: Rl to B1, the load is the 12AU7 grid leak (through the coupling capacitor) and its grid current.
    double x[5] = { s.vka, s.vkb, s.vc, s.vpa, s.vpb };
    auto F = [&] (const double* v, double* f)
    {
        const double vka = v[0], vkb = v[1], vc = v[2], vpa = v[3], vpb = v[4];
        double d1, d2, dg;
        const double ia = t1.plate (0.5 * vin - vka, vpa - vka, d1, d2);
        const double ib = t1.plate (-0.5 * vin - vkb, vpb - vkb, d1, d2);
        const double A = vc - 0.5 * vfb, B = vc + 0.5 * vfb; // sign: negative feedback
        const double vga = vpa - vca, vgb = vpb - vcb;
        const double iga = t2a.grid (vga - vk2a, dg), igb = t2b.grid (vgb - vk2b, dg);
        f[0] = ia - (vka - A) / p.Rfb - (vka - vkb) / p.Rkd;
        f[1] = ib - (vkb - B) / p.Rfb - (vkb - vka) / p.Rkd;
        f[2] = (vka - A) / p.Rfb + (vkb - B) / p.Rfb - vc / p.Rc;
        f[3] = (p.B1 - vpa) / p.Rl - ia - (vga - p.Vbias) / p.Rg - iga;
        f[4] = (p.B1 - vpb) / p.Rl - ib - (vgb - p.Vbias) / p.Rg - igb;
    };
    for (int it = 0; it < 40; ++it)
    {
        double f[5], J[5][5];
        F (x, f);
        for (int j = 0; j < 5; ++j)
        {
            double xp[5];
            std::copy (x, x + 5, xp);
            const double h = 1e-6 * (1.0 + std::abs (x[j]));
            xp[j] += h;
            double fp[5];
            F (xp, fp);
            for (int i = 0; i < 5; ++i)
                J[i][j] = (fp[i] - f[i]) / h;
        }
        // Gaussian elimination with pivoting
        double M[5][6];
        for (int i = 0; i < 5; ++i)
        {
            for (int j = 0; j < 5; ++j)
                M[i][j] = J[i][j];
            M[i][5] = f[i];
        }
        for (int c = 0; c < 5; ++c)
        {
            int piv = c;
            for (int r = c + 1; r < 5; ++r)
                if (std::abs (M[r][c]) > std::abs (M[piv][c]))
                    piv = r;
            for (int j = 0; j < 6; ++j)
                std::swap (M[c][j], M[piv][j]);
            if (std::abs (M[c][c]) < 1e-300)
                return;
            for (int r = c + 1; r < 5; ++r)
            {
                const double k = M[r][c] / M[c][c];
                for (int j = c; j < 6; ++j)
                    M[r][j] -= k * M[c][j];
            }
        }
        double d[5];
        for (int i = 4; i >= 0; --i)
        {
            double sum = M[i][5];
            for (int j = i + 1; j < 5; ++j)
                sum -= M[i][j] * d[j];
            d[i] = sum / M[i][i];
        }
        double nrm = 0.0;
        for (int i = 0; i < 5; ++i)
        {
            x[i] -= d[i];
            nrm += std::abs (d[i]);
        }
        if (nrm < 1e-10)
            break;
    }
    s.vka = x[0];
    s.vkb = x[1];
    s.vc = x[2];
    s.vpa = x[3];
    s.vpb = x[4];
    s.vk1 = 0.5 * (x[0] + x[1]);
}

double PPAmp::loopResidual (double vin, double v, Stage1& s, double& iga, double& igb, double& ipa, double& ipb,
                            double& vga, double& vgb) const noexcept
{
    solveStage1 (vin, p.beta * v, s);
    vga = s.vpa - vca;
    vgb = s.vpb - vcb;
    double d1, d2;
    iga = t2a.grid (vga - vk2a, d1);
    igb = t2b.grid (vgb - vk2b, d2);
    const double vpa2 = p.B2 - 0.5 * p.N * v, vpb2 = p.B2 + 0.5 * p.N * v;
    ipa = t2a.plate (vga - vk2a, vpa2 - vk2a, d1, d2);
    ipb = t2b.plate (vgb - vk2b, vpb2 - vk2b, d1, d2);
    return v - p.RL * 0.5 * p.N * (ipa - ipb);
}

void PPAmp::reset() noexcept
{
    // quiescent operating point: stage 1 without signal, 12AU7 grids at bias, 12AU7 cathodes from self-bias
    vout = 0.0;
    phi = 0.0;
    vca = vcb = 140.0 - p.Vbias; // initial guess: 12AU7 grids at bias (otherwise the grid current drags the solution away)
    vk2a = vk2b = 40.0;
    s1 = {};
    for (int k = 0; k < 4; ++k)
    {
        solveStage1 (0.0, 0.0, s1);
        vca = s1.vpa - p.Vbias;
        vcb = s1.vpb - p.Vbias;
    }
    auto settleK = [this] (const Triode& t, double& vk)
    {
        double lo = 0.0, hi = p.Vbias + 30.0;
        for (int i = 0; i < 80; ++i)
        {
            vk = 0.5 * (lo + hi);
            double a, b;
            const double I = t.plate (p.Vbias - vk, p.B2 - vk, a, b);
            if (vk - p.Rk2 * I > 0.0)
                hi = vk;
            else
                lo = vk;
        }
    };
    settleK (t2a, vk2a);
    settleK (t2b, vk2b);
    vca0 = vca;
    vcb0 = vcb;
    ila = vk2a / p.Rk2;
    ilb = vk2b / p.Rk2;
}

void PPAmp::prepare (double sampleRate, const PPAmpParams& params) noexcept
{
    fs = sampleRate;
    dt = 1.0 / fs;
    p = params;
    glp = 1.0 - std::exp (-2.0 * 3.14159265358979 * 1.0 / fs); // 1 Hz LPF of side currents for the cathodes
    Lm = p.fm > 0.0 ? p.N * p.N * p.RL / (2.0 * 3.14159265358979 * p.fm) : 0.0;
    t1 = { p.ax_mu, p.ax_ex, p.ax_kg1, p.ax_kp, p.ax_kvb, 2e-4 };                                  // 12AX7
    t2a = { p.au_mu, p.au_ex, p.au_kg1 * (1.0 + 0.5 * p.imb), p.au_kp, p.au_kvb, p.au_kgr };     // 12AU7
    t2b = { p.au_mu, p.au_ex, p.au_kg1 * (1.0 - 0.5 * p.imb), p.au_kp, p.au_kvb, p.au_kgr };
    reset();
    // small-signal gain with frozen states -> normalised to 1
    const double d = 1e-4;
    double xp[6] = { s1.vka, s1.vkb, s1.vc, s1.vpa, s1.vpb, 0.0 }, xm[6] = { s1.vka, s1.vkb, s1.vc, s1.vpa, s1.vpb, 0.0 };
    solveAll (d, xp);
    solveAll (-d, xm);
    const double G = (xp[5] - xm[5]) / (2 * d); // dVout/dVin
    outScale = (G != 0.0) ? 1.0 / G : 1.0;
}

void PPAmp::solveAll (double vin, double* x) const noexcept
{
    // x = { Vka, Vkb, Vc, Vpa, Vpb, Vout } — one Newton system (numerical Jacobian), warm start from the previous sample
    auto F = [&] (const double* v, double* f)
    {
        const double vka = v[0], vkb = v[1], vc = v[2], vpa = v[3], vpb = v[4], vo = v[5];
        double d1, d2, dg;
        const double ia = t1.plate (0.5 * vin - vka, vpa - vka, d1, d2);
        const double ib = t1.plate (-0.5 * vin - vkb, vpb - vkb, d1, d2);
        const double A = vc - 0.5 * p.beta * vo, B = vc + 0.5 * p.beta * vo;
        const double vga = vpa - vca, vgb = vpb - vcb;
        const double iga = t2a.grid (vga - vk2a, dg), igb = t2b.grid (vgb - vk2b, dg);
        const double ipa = t2a.plate (vga - vk2a, p.B2 - 0.5 * p.N * vo - vk2a, d1, d2);
        const double ipb = t2b.plate (vgb - vk2b, p.B2 + 0.5 * p.N * vo - vk2b, d1, d2);
        f[0] = ia - (vka - A) / p.Rfb - (vka - vkb) / p.Rkd;
        f[1] = ib - (vkb - B) / p.Rfb - (vkb - vka) / p.Rkd;
        f[2] = (vka - A) / p.Rfb + (vkb - B) / p.Rfb - vc / p.Rc;
        f[3] = ((p.B1 - vpa) / p.Rl - ia - (vga - p.Vbias) / p.Rg - iga) * 1e3; // mA — equation scaling
        f[4] = ((p.B1 - vpb) / p.Rl - ib - (vgb - p.Vbias) / p.Rg - igb) * 1e3;
        // magnetising current (referred to the plate current difference): im = phi / Lm, phi — integral of the plate-to-plate voltage (trapezoidal)
        const double im = Lm > 0.0 ? (phi + 0.5 * dt * p.N * (vo + vout)) / Lm : 0.0;
        f[5] = (vo - p.RL * 0.5 * p.N * (ipa - ipb - im)) * 1e-3;
        f[0] *= 1e3;
        f[1] *= 1e3;
        f[2] *= 1e3;
    };
    for (int it = 0; it < 30; ++it)
    {
        double f[6], M[6][7];
        F (x, f);
        for (int j = 0; j < 6; ++j)
        {
            double xp[6];
            std::copy (x, x + 6, xp);
            const double h = 1e-7 * (1.0 + std::abs (x[j]));
            xp[j] += h;
            double fp[6];
            F (xp, fp);
            for (int i = 0; i < 6; ++i)
                M[i][j] = (fp[i] - f[i]) / h;
        }
        for (int i = 0; i < 6; ++i)
            M[i][6] = f[i];
        for (int c = 0; c < 6; ++c)
        {
            int piv = c;
            for (int r = c + 1; r < 6; ++r)
                if (std::abs (M[r][c]) > std::abs (M[piv][c]))
                    piv = r;
            for (int j = 0; j < 7; ++j)
                std::swap (M[c][j], M[piv][j]);
            if (std::abs (M[c][c]) < 1e-300)
                return;
            for (int r = c + 1; r < 6; ++r)
            {
                const double k = M[r][c] / M[c][c];
                for (int j = c; j < 7; ++j)
                    M[r][j] -= k * M[c][j];
            }
        }
        double d[6], nrm = 0.0;
        for (int i = 5; i >= 0; --i)
        {
            double sum = M[i][6];
            for (int j = i + 1; j < 6; ++j)
                sum -= M[i][j] * d[j];
            d[i] = sum / M[i][i];
        }
        for (int i = 0; i < 6; ++i)
        {
            const double lim = i == 5 ? 100.0 : 50.0;
            x[i] -= std::clamp (d[i], -lim, lim);
            nrm += std::abs (d[i]);
        }
        if (nrm < 1e-9)
            break;
    }
}

double PPAmp::process (double x) noexcept
{
    const double vin = p.gin * x;
    double v[6] = { s1.vka, s1.vkb, s1.vc, s1.vpa, s1.vpb, vout };
    solveAll (vin, v);
    s1.vka = v[0];
    s1.vkb = v[1];
    s1.vc = v[2];
    s1.vpa = v[3];
    s1.vpb = v[4];
    if (Lm > 0.0)
        phi += 0.5 * dt * p.N * (v[5] + vout);
    vout = v[5];
    // currents at the found solution -> state update (explicit Euler; τ >> dt)
    double d1, d2, dg;
    const double vga = s1.vpa - vca, vgb = s1.vpb - vcb;
    const double iga = t2a.grid (vga - vk2a, dg), igb = t2b.grid (vgb - vk2b, dg);
    const double ipa = t2a.plate (vga - vk2a, p.B2 - 0.5 * p.N * vout - vk2a, d1, d2);
    const double ipb = t2b.plate (vgb - vk2b, p.B2 + 0.5 * p.N * vout - vk2b, d1, d2);
    // Capacitors — nonlinear dynamics only (the linear LF roll-off is given by the linear model's output HPF, fh ~ 1 Hz):
    // coupling: charge by grid current, return to rest with τ = Rg·Cc; cathodes: side current through a 1 Hz LPF (class AB bias shift)
    vca += dt * (iga - (vca - vca0) / p.Rg) / p.Cc;
    vcb += dt * (igb - (vcb - vcb0) / p.Rg) / p.Cc;
    ila += glp * (ipa + iga - ila);
    ilb += glp * (ipb + igb - ilb);
    vk2a += dt * (ila - vk2a / p.Rk2) / p.Ck2;
    vk2b += dt * (ilb - vk2b / p.Rk2) / p.Ck2;
    return vout * outScale / p.gin;
}
} // namespace pteq
