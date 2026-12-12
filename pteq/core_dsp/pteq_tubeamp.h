#pragma once
// pteq: physical model of the make-up amplifier (iteration 12).
// Topology (from public descriptions of the unit): gain stage (12AX7) -> interstage transformer -> push-pull
// output stage (12AU7, one half per side) -> centre-tapped output transformer; overall negative
// feedback from the output to the input of the gain stage. Component values are unknown — the parameters are fitted to measurements
// (fitting script fit_tubeamp.py in the private part). The loop is solved implicitly at every sample (Newton, no delay in the loop).
//
// Units: input/output in the units of the model's tube node (like y in Network::nonlinear); internally — normalised
// "grid volts" of a side. At small signals and mid frequencies the amplifier is the identity (input = output).

namespace pteq
{
struct TubeAmpParams
{
    double gin = 0.08;     // scale: input -> "grid volts" (u = gin·x)
    double loop = 10.0;    // loop gain at mid frequencies (Aβ)
    double fi = 5.0;       // LF pole of the interstage transformer, Hz (inside the loop)
    double fo = 5.0;       // magnetising inductance of the output transformer: Lm = R/(2π fo), R — load (=1)
    double vb = 0.5;       // side bias (headroom to cutoff), in "grid volts"
    double gam = 1.5;      // exponent of the plate current
    double sg = 0.05;      // softness of the cutoff
    double vgc = 0.5;      // grid current threshold (above the bias)
    double sgc = 0.05;     // softness of the grid current onset
    double rg = 0.1;       // residual slope with grid current
    double imb = 0.0;      // transconductance imbalance between sides (relative difference)
    double tk = 0.2;       // cathode bias time constant, s
    double kk = 0.0;       // bias shift from excess side current (class AB rectification)
    double asat = 1.0e3;   // saturation of the gain stage (in "grid volts" after the interstage), large = linear
    double comp = 0.0;     // 1 — pre-compensation of the small-signal LF loop response (identity above ~1 Hz); 0 — the loop gives the LF roll-off
    double kp = 0.5;       // plate reaction (1/μ·transconductance·load): internal resistance of a side
    double dk = 0.0;       // plate reaction imbalance between sides (magnetising current × side sign -> even sawtooth during clipping)

    static constexpr int kCount = 17;
    /** From a flat array in declaration order (for fitting through the DLL). */
    static TubeAmpParams fromArray (const double* p, int n) noexcept;
};

class TubeAmp
{
public:
    void prepare (double sampleRate, const TubeAmpParams& p) noexcept;
    void reset() noexcept;
    double process (double x) noexcept;

private:
    double current (double v, double& dI) const noexcept; // side current and its derivative with respect to grid voltage
    double gridLimit (double v, double& dv) const noexcept; // grid current: soft upper limit

    TubeAmpParams p;
    double fs = 192000.0;
    double A = 1.0, outScale = 1.0, I0 = 0.0;
    // interstage transformer — a one-pole HPF (bilinear): g = b0 a + b1 a1 - a1 g1
    double bi0 = 1, bi1 = -1, ai1 = 0;
    double ai_x1 = 0, ai_y1 = 0;
    // output stage: sides with plate reaction, magnetising current im = ∫v/Lm (trapezoidal)
    double cm = 0.0, im = 0.0, vprev = 0.0;
    double Gp = 1.0, Gn = 1.0, kpp = 0.5, kpn = 0.5;
    double vk = 0.0, gk = 0.0; // cathode bias and the coefficient of its one-pole filter
    // pre-compensation: small-signal LF loop response s^2/(s^2 + b1 s + b0) -> 0.3 Hz HPF (identity above ~1 Hz)
    double c_b0 = 1, c_b1 = 0, c_b2 = 0, c_a1 = 0, c_a2 = 0, c_x1 = 0, c_x2 = 0, c_y1 = 0, c_y2 = 0;
    double yo = 0.0;           // loop output at the previous sample (Newton's initial guess)
};
} // namespace pteq
