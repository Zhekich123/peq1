#pragma once
// pteq, iteration 36: REFERENCE circuit model of the output stage as a single network ("change the structure instead of
// adding patches", "reference and realtime model"). Exact and slow: fitting and diagnostics run on it; the plug-in
// (core_dsp/realtime) is to be its fast approximation (≤ −80 dB Live).
//
// Factory schematic of the unit (component values — docs/model.md):
//   input (after the passive EQ and the interstage transformer) -> 12AX7 grids in antiphase, vin = gin·x (differential);
//   12AX7: 200k plate loads to B1 (+250 V), 820 Ω between the cathodes, each cathode through 360 Ω to an end of the tertiary winding
//          of the output transformer (feedback), its centre through 1 kΩ to ground;
//   coupling: 0.25 µF to the 12AU7 grids, 1M leaks to the +31 V bias node;
//   12AU7: push-pull output, each side has a 4.7k ‖ 50 µF cathode, plates to the output transformer primary (centre tap B2);
//   output transformer: primary (plate-to-plate) with a NONLINEAR magnetising current i_m(φ), secondary into the load RL (referred:
//          N²·RL), tertiary (feedback) — EMF nt·e, its current also loads the core.
// One Newton system: 6 unknowns (12AX7 cathodes and feedback centre, 12AX7 plates, primary EMF), analytic
// Jacobian; the flux is integrated with trapezoids.
// Measurement (iteration 36, diag_lf): the original's LF roll-off is an exact first order at 1.0006 Hz; nominal Cc and Ck2 as
// linear loop elements give 2nd–3rd order with a bump. So the coupling and cathode capacitors are STATES driven
// only by the nonlinear part of the currents: coupling — the 12AU7 grid current (return through Rg), cathodes — the common-mode part
// of the side currents (the small signal of a push-pull stage is differential; class AB rectification is common-mode). The small signal does not
// see them; the only LF element of the loop is Lm, chosen so that the loop pole is exactly fh (159 ms).
// Core: φ' = e (V·s of the primary), i_m = φ/Lm·(1 + |φ/φs|^q) + a2·φ²/(φs·Lm).
// Normalisation: small-signal gain at mid frequencies = 1 (as in the linear model).

namespace pteq
{
struct CircuitParams
{
    double gin = 0.25;     // model units -> differential voltage on the 12AX7 grids, V
    double nt = 0.1;       // tertiary / primary (feedback); > 0 — negative feedback
    double N = 6.0;        // primary (plate-to-plate) / secondary
    double RL = 600.0;     // secondary load, Ω
    double Lm = 0.0;       // magnetising inductance of the primary (small-signal), H; <= 0 — from fh
    double phis = 0.5;     // flux saturation scale, V·s (primary)
    double q = 4.0;        // saturation steepness
    double imb = 0.0;      // 12AU7 side imbalance (relative difference of kg1)
    double B1 = 250.0, B2 = 290.0, Rl = 200e3, Rkd = 820.0, Rfb = 360.0, Rc = 1000.0;
    double Cc = 0.25e-6, Rg = 1.0e6, Vbias = 31.0, Rk2 = 4700.0, Ck2 = 50e-6;
    // Koren: 12AX7 and 12AU7; grid current Ig = kgr·Vgk^1.5 (Vgk > 0)
    double ax_mu = 100.0, ax_ex = 1.4, ax_kg1 = 1060.0, ax_kp = 600.0, ax_kvb = 300.0, ax_kgr = 2e-4;
    double au_mu = 21.5, au_ex = 1.3, au_kg1 = 1180.0, au_kp = 84.0, au_kvb = 300.0, au_kgr = 5e-4;
    double a2 = 0.0;       // even part of the magnetisation curve
    double fh = 1.0006;    // LF pole of the whole loop, Hz (measured: 159 ms)
    double b2imb = 0.0;    // iteration 38 (diagnostics): different effective plate supply of the 12AU7 sides (asymmetric ceilings)
    double aximb = 0.0;    // iteration 38: spread of the 12AX7 halves (relative difference of kg1) — unequal drive of the sides
    double rlimb = 0.0;    // iteration 38: spread of the 12AX7 plate loads (200k, carbon): RlA = Rl(1+rlimb/2), RlB = Rl(1−rlimb/2)
    double kgrimb = 0.0;   // iteration 38: different grid current of the 12AU7 halves: kgrA = kgr(1+kgrimb/2), kgrB = kgr(1−kgrimb/2)
    // iteration 38: input through the interstage transformer and the 12AX7 grid current
    double Rs = 1.0;       // source resistance per half of the interstage transformer secondary, Ω (1 — nearly ideal, as before)
    double R43 = 43000.0;  // between the 12AX7 grids (DWG: 43k ‖ 270 pF)
    double vcp = 0.0;      // contact potential: 12AX7 grid current at Vgk > −vcp, V
    double vcpimb = 0.0;   // its spread between halves, V
    double B2A() const noexcept { return B2 * (1.0 + 0.5 * b2imb); }
    double B2B() const noexcept { return B2 * (1.0 - 0.5 * b2imb); }
    static constexpr int kCount = 41;
    static CircuitParams fromArray (const double* a, int n) noexcept;
};

class Circuit
{
public:
    static constexpr int kN = 8;
    void prepare (double sampleRate, const CircuitParams& p) noexcept;
    void reset() noexcept;
    double process (double x) noexcept;
    /** diagnostics: 0 vka,1 vkb,2 vc,3 vpa,4 vpb,5 e,6 φ,7 vga,8 vgb,9 vk2a,10 vk2b,11 ipa,12 ipb,13 iga,14 igb,15 outScale,16 iterations,17 Lm,18/19 12AX7 grids */
    static constexpr int kProbe = 20;
    void probe (double* o) const noexcept;

private:
    enum Mode { kTransient, kDC, kMid };
    bool solve (double vin, double* x, Mode mode, int maxIt) const noexcept;
    void residual (double vin, const double* x, Mode mode, double* f, double (*J)[kN]) const noexcept;
    double im (double phi, double& d) const noexcept;

    CircuitParams p;
    double fs = 384000.0, dt = 1.0 / 384000.0, h = 0.5 / 384000.0;
    double x[kN] {};
    double ucA = 0, ucB = 0, uc0A = 0, uc0B = 0;   // coupling capacitors (12AX7 plate − 12AU7 grid) and their rest values
    double vkA = 40, vkB = 40;                      // 12AU7 cathodes
    double vk0A = 40, vk0B = 40, icm0 = 0;          // their rest values (each side has its own with imbalance) and the quiescent common-mode current
    double g0A = 0, p0A = 0, g0B = 0, p0B = 0;     // transconductance and conductance of the sides at rest (small-signal part)
    double phi = 0, ePrev = 0;
    double outScale = 1.0;
    mutable int lastIt = 0;
};
} // namespace pteq
