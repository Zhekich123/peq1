#pragma once
// Analog (s-domain) model of the same network with the same component values — the reference for checking the WDF implementation.
#include <algorithm>
#include <cmath>
#include <complex>

#include "pteq_constants.h"
#include "pteq_settings.h"

namespace pteqtest
{
using cd = std::complex<double>;
constexpr double kPi = 3.14159265358979323846;

/** An independent implementation of the same interpolation (Fritsch–Carlson), for cross-checking C++ and Python. */
inline double taper (double x, const double (&y)[11])
{
    if (x <= 0)
        return 0.0;
    const double h = 0.1;
    double m[11];
    for (int i = 0; i <= 10; ++i)
    {
        const double dl = i > 0 ? (y[i] - y[i - 1]) / h : (y[1] - y[0]) / h;
        const double dr = i < 10 ? (y[i + 1] - y[i]) / h : (y[10] - y[9]) / h;
        m[i] = (i == 0) ? dr : (i == 10) ? dl : (dl * dr <= 0 ? 0.0 : 2.0 / (1.0 / dl + 1.0 / dr));
    }
    x = std::min (x, 1.0);
    const int k = std::min (static_cast<int> (x / h), 9);
    const double t = (x - k * h) / h;
    return (2 * t * t * t - 3 * t * t + 1) * y[k] + (t * t * t - 2 * t * t + t) * h * m[k]
           + (-2 * t * t * t + 3 * t * t) * y[k + 1] + (t * t * t - t * t) * h * m[k + 1];
}
inline cd par (cd a, cd b) { return (std::abs (a) == 0.0 || std::abs (b) == 0.0) ? cd (0) : a * b / (a + b); }

inline cd analogResponse (const pteq::Settings& st, double f)
{
    namespace k = pteq::k;
    const cd s (0.0, 2.0 * kPi * f);
    const double wl = 2.0 * kPi * k::fl;
    const cd hout = (s / (s + 2.0 * kPi * k::fh)) / (1.0 + s / (wl * k::ql) + s * s / (wl * wl)) * std::exp (-s * k::tau);
    if (! st.enable)
    {
        const double wz = 2.0 * kPi * k::byp_fz, wp = 2.0 * kPi * k::byp_fp;
        return k::byp_g * (s * s / (wz * wz) + s / (wz * k::byp_qz) + 1.0) / (s * s / (wp * wp) + s / (wp * k::byp_qp) + 1.0) * hout;
    }
    const double tb = taper (st.hfBoost, k::TaperHfBoost), tc = taper (st.hfAtten, k::TaperHfAtten);
    const double f0 = k::f0[st.highFreq], z0 = k::Z0[st.highFreq];
    const double L = z0 / (2 * kPi * f0), C = 1 / (2 * kPi * f0 * z0);
    const double rq = k::Rq_min + k::Rq_max * taper (st.hfQ, k::TaperHfQ);
    const cd zhb = (1 - tb) * k::Rhb + par (tb * k::Rhb, rq + s * L + 1.0 / (s * C));
    const cd za = (1 - tc) * k::Rch + par (tc * k::Rch, k::R75 + 1.0 / (s * k::Chf[st.hfAttenFreq]));
    const double rclv = k::Rcl_max * taper (st.lfAtten, k::TaperLfAtten), rblv = k::Rbl_max * taper (st.lfBoost, k::TaperLfBoost);
    const cd zcl = par (rclv, 1.0 / (s * k::Clc[st.lowFreq]));
    const cd zb = zcl + k::R1k + k::R10k;
    const cd z5 = par (k::Rbl_max * taper (st.lfBoost, k::TaperLfBoost), 1.0 / (s * k::Clb[st.lowFreq]));
    const cd zmid = par (za, zb);
    const cd i = 1.0 / (k::Rs + zhb + zmid + z5);
    const cd vout = i * z5 + i * zmid / zb * k::R10k;
    // HF shelves that depend on the LF knobs (iteration 6)
    auto shelf = [&] (double gmax, double r, double r0, double fc)
    {
        const double g = 1.0 + (gmax - 1.0) * (1.0 - std::exp (-r / r0));
        const double w = 2.0 * kPi * fc;
        return 1.0 + (g - 1.0) * s / (s + w);
    };
    // iteration 30: bell at kb_kf·LF, depth from the LF knobs (as fit_linear.knob_bell)
    const double gb = 1.0 + (k::kb_gb - 1.0) * (1.0 - std::exp (-rblv / k::kb_rb)) + (k::kb_ga - 1.0) * (1.0 - std::exp (-rclv / k::kb_ra));
    const double Ab = std::sqrt (gb), wb = 2.0 * kPi * k::kb_kf * pteq::kLowFreqs[st.lowFreq];
    const cd bell = (s * s + s * (Ab * wb / k::kb_q) + wb * wb) / (s * s + s * (wb / (Ab * k::kb_q)) + wb * wb);
    return k::G * vout * shelf (k::sha_g, rclv, k::sha_r0, k::sha_fc) * shelf (k::shb_g, rblv, k::shb_r0, k::shb_fc) * bell * hout;
}
} // namespace pteqtest
