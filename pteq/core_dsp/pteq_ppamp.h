#pragma once
// pteq, iteration 19: circuit model of the amplifier from the factory schematic.
//
//   interstage transformer (centre-tapped secondary) -> 12AX7 grids in antiphase (differential stage)
//   12AX7: 200k plate loads to B1 (+250 V), common cathode 820 Ω to ground; feedback from the tertiary winding of the output transformer
//          arrives at the cathodes in antiphase (through 360 Ω) -> in the model: cathodes Vk1 ± Vfb/2, Vfb = beta·Vout
//   coupling: 0.25 µF, 1M grid leak to the +31 V bias node; the 12AU7 grid current through the source
//          resistance rsrc (the 12AX7 output) charges the coupling capacitor
//   12AU7: push-pull output, each side has a 4.7k‖50 µF cathode (separate self-bias, τ = 0.235 s),
//          plates to the output transformer primary (centre tap B2 = +290 V), ideal N:1 transformer into 600 Ω
//   Tubes — Koren model (plate current), grid current — a power law at Vgk > 0.
// Unknown from the schematic (fitted): input scale gin, feedback fraction beta, turns ratio N, rsrc.
// The small signal at mid frequencies is normalised to 1 (outScale).

namespace pteq
{
struct PPAmpParams
{
    double gin = 0.05;    // input (model node units) -> differential voltage on the 12AX7 grids, V
    double beta = 0.05;   // fraction of the output voltage in the feedback path (to the 12AX7 cathodes, differential)
    double N = 6.0;       // output transformer turns ratio (primary, plate-to-plate : secondary)
    double rsrc = 50e3;   // source resistance for the 12AU7 grid current, Ω
    double B1 = 250.0, B2 = 290.0, Rl = 200e3, Rk1 = 820.0, Rk2 = 4700.0, Ck2 = 50e-6, Cc = 0.25e-6, Rg = 1.0e6;
    double Vbias = 31.0, RL = 600.0;
    double Rkd = 820.0, Rfb = 360.0, Rc = 1000.0; // 12AX7 cathodes: 820 between the cathodes, 360 to the feedback winding, 1k from its centre to ground
    // tube parameters (Koren): 12AX7 (ax_*) and 12AU7 (au_*), 12AU7 grid current kgr·Vgk^1.5
    double ax_mu = 100.0, ax_ex = 1.4, ax_kg1 = 1060.0, ax_kp = 600.0, ax_kvb = 300.0;
    double au_mu = 21.5, au_ex = 1.3, au_kg1 = 1180.0, au_kp = 84.0, au_kvb = 300.0, au_kgr = 5e-4;
    double fm = 0.0; // iteration 19: magnetising inductance of the output transformer inside the loop, Lm = N^2·RL/(2π fm); 0 — none
    double imb = 0.0;     // 12AU7 side imbalance (relative difference of kg1)
    static constexpr int kCount = 31;
    static PPAmpParams fromArray (const double* p, int n) noexcept;
};

struct Triode
{
    double mu, ex, kg1, kp, kvb, kgr; // Koren + grid current Ig = kgr·Vgk^1.5 at Vgk > 0
    double plate (double vgk, double vpk, double& dIdVg, double& dIdVp) const noexcept;
    double grid (double vgk, double& dIg) const noexcept;
};

class PPAmp
{
public:
    void prepare (double sampleRate, const PPAmpParams& p) noexcept;
    void reset() noexcept;
    double process (double x) noexcept;
    /** operating point (for checking): Vk1, Vpa, Vpb, vk2a, vk2b, Vg2a, outScale */
    void idle (double* o) const noexcept { o[0] = s1.vka; o[1] = s1.vpa; o[2] = s1.vpb; o[3] = vk2a; o[4] = vk2b; o[5] = s1.vpa - vca; o[6] = outScale; }

private:
    struct Stage1 { double vk1 = 1.3, vpa = 140.0, vpb = 140.0, vka = 1.3, vkb = 1.3, vc = 1.1; };
    // 12AX7 stage with input vin and feedback vfb: solves Vk1, Vpa, Vpb (3x3 Newton)
    void solveStage1 (double vin, double vfb, Stage1& s) const noexcept;
    void solveAll (double vin, double* x) const noexcept; // the whole circuit as one Newton system
    // output for a given Vout (for the outer Newton): returns the residual f = Vout − RL·N·(Ib − Ia)
    double loopResidual (double vin, double vout, Stage1& s1, double& iga, double& igb, double& ipa, double& ipb,
                         double& vga, double& vgb) const noexcept;

    PPAmpParams p;
    Triode t1, t2a, t2b;
    double fs = 384000.0, dt = 1.0 / 384000.0;
    double vca = 0, vcb = 0;   // coupling capacitor voltages (12AX7 plate − 12AU7 grid)
    double vk2a = 40, vk2b = 40; // 12AU7 cathodes
    double vout = 0;
    double vca0 = 0, vcb0 = 0, ila = 0, ilb = 0, glp = 0;
    double phi = 0, Lm = 0; // primary flux (V·s) and magnetising inductance // quiescent coupling capacitors; LPF of side currents for the cathodes
    Stage1 s1;
    double outScale = 1.0;
};
} // namespace pteq
