#pragma once
// pteq: the passive LC network of the equalizer as a WDF (chowdsp_wdf), running at the internal (oversampled) rate.
// Topology and component fitting — docs/model.md, fitting script fit_linear.py (private part).

#include <chowdsp_wdf/chowdsp_wdf.h>
#include <complex>

#include "pteq_settings.h"

namespace pteq
{
/** modelVersion 16: "continuous clipping" gate (sim_clone: CLIP_ct232/cg232/cd233/cdt233/c0233, CLIP_gc236).
    No memory allocation; push() on every sample returns the gate computed at the end of the previous block. */
struct ClipGate
{
    static constexpr int kBlk = 32, kRing = 512;
    double ring[kRing] {};
    int ringPos = 0, wb = 1, cnt = 0;
    bool clipAny = false;
    double depMax = 0.0, pk = 0.0, T = 0.0, gap = 1.0e9, g = 0.0, dtb = 0.0, rp = 0.0;
    void prepare (double fs) noexcept;
    void reset() noexcept;
    double push (double y) noexcept;
};

/** The whole linear part of one channel: the passive network, the network bypass (Enable = Out) and the output stage (HPF + 1st-order LPF). */
class Network
{
public:
    Network();

    /** extraDelay — extra delay in samples of the internal rate (latency correction towards the original, >= 0).
        referenceRate — internal rate of the reference mode (Render); if it is higher than internalRate (Live mode),
        filters with cutoffs above the audio band are matched to the reference response rather than the analog prototype. */
    void prepare (double internalRate, double extraDelay = 0.0, double referenceRate = 0.0);
    /** Decay frequency of the transformer flux constant, Hz (0 — the model constant NL_fa). The flux gain at audio
        frequencies does not change (scale NL_fa / f). Call before prepare(). For diagnostics and a future model version. */
    void setFluxDecayHz (double f) noexcept { fluxFa = f; }
    /** Lab (fitting through tools/render_dll): clipping window dynamics parameters instead of the version constants.
        on = false — version constants. slp <= 0 — no cathode charge LPF. Call before prepare() or between blocks. */
    struct ClipDynOverride
    {
        bool on = false;
        double ta = 0.0, tp = 0.0, kw = 0.0, e0 = 0.0, sk = 0.0, sa = 0.0, slp = 0.0;
        int lpAfterRect = 0; // 1 — LPF after rectification (charge from the smoothed half current), scalar path only
    };
    void setClipDynOverride (const ClipDynOverride& o) noexcept
    {
        clipOv = o;
        clipDynVersion = -1;
        if (fs > 0.0)
            setClipDynamics();
    }
    void reset();
    /** Recomputes the component values. No allocations — may be called from the audio thread. */
    /** preFrom — a network with an already computed Live-mode correction for the same knobs (the other channel): copied. */
    /** redesignPre = false keeps the Live-mode FIR correction as it is (knob glide: it is moved by glidePre*). */
    void setSettings (const Settings& s, const Network* preFrom = nullptr, bool redesignPre = true) noexcept;
    /** Knob glide, Live mode: design the FIR correction for `s` as the end of a segment (the current taps are its start). */
    void glidePreStart (const Settings& s) noexcept;
    /** Taps at the share `frac` of the segment; with `from` — a copy of that network's taps (the same design). */
    void glidePreStep (double frac, const Network* from = nullptr) noexcept;
    double process (double x) noexcept;
    /** process() = processOut (nonlinear (processIn (x))): the input before the nonlinearity (Live correction, network, shelves, bell)
        and the output after it (HPF, LPF/delay or Live FIR) — for the stereo path with a shared SIMD nonlinearity. */
    double processIn (double x) noexcept;
    double processOut (double y) noexcept;

    /** Nonlinearity state of two channels at once: pairs [L, R]; coefficients are a copy from the network (same for both channels). */
    struct StereoNl
    {
        struct Pole
        {
            double b0 = 1.0, b1 = 0.0, a1 = 0.0;
            double x1[2] {}, y1[2] {};
        };
        Pole dc, absHp, flux, fluxSlow, k2Env, geEnv, geEnv3, sagFlux, sagFluxSlow, deriv; // geEnv3 — modelVersion 3
        double clipEnv[2] {}, clipPre[2] {}, sagP[2] {}, sagN[2] {};
        ClipGate gate[2]; // modelVersion 16
        double clipGa = 0.0, clipGr = 0.0, clipGp = 0.0, sagGa = 0.0, sagGr = 0.0;
        double clipKw = 0.0, clipE0 = 0.0, sagK = 0.0; // per model version (6 — iteration 95)
        double sagS0 = 0.0; // cathode charge threshold (17 — iteration 244)
        double clipMcInv = 0.0; // 1/mc, saturation of the window expansion (10 — iteration 140); 0 — no saturation
        double clipKz = 0.0; // "flux × clipping" term (12 — iterations 164–166)
        struct Bq
        {
            double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
            double z1[2] {}, z2[2] {};
        } sagLp; // modelVersion 6: LPF of the cathode charge signal
        bool sagLpOn = false;
        double fluxScale = 1.0; // flux scale NL_fa / fluxFa (Network::setFluxDecayHz)
        int modelVersion = 1;   // Settings::modelVersion (tube table)
        bool on = false;
    };
    /** Coefficients from this network, states are zero (as after reset()). */
    void initStereoNl (StereoNl& st) const noexcept;
    /** Only the coefficients that depend on the model version (after setSettings); states are not touched. */
    void syncStereoNl (StereoNl& st) const noexcept;
    /** Nonlinearity (tables) for a pair of channels; the result for each channel is byte-identical to nonlinear(). */
    static void processStereoNl (StereoNl& st, double& l, double& r) noexcept;
    bool stereoNlUsable() const noexcept { return ! exactNl; }

    /** Live mode: the linear part of two channels in one SIMD pass (shared coefficients — from channel 0). */
    struct StereoLin
    {
        double preHist[2 * 64][2] {}, postHist[2 * 64][2] {};
        int prePos = 0, postPos = 0;
        double iirZ[8][2] {};
        double shAx1[2] {}, shAy1[2] {}, shBx1[2] {}, shBy1[2] {};
        double bx1[2] {}, bx2[2] {}, by1[2] {}, by2[2] {};
        double hpx1[2] {}, hpy1[2] {};
        void reset() noexcept { *this = StereoLin {}; }
    };
    bool liveStereoUsable() const noexcept { return preOn && postOn && iirOn; }
    /** Input: Live correction and network (IIR) of both channels; with the EQ section off — bypass per channel (a, b). */
    static void processInStereo (Network& a, Network& b, StereoLin& st, double& l, double& r) noexcept;
    /** Output: HPF and Live FIR of both channels. */
    static void processOutStereo (const Network& a, StereoLin& st, double& l, double& r) noexcept;
    /** Live mode, stereo: a block of [L, R] pairs in place — input, nonlinearity and output (byte-identical to the three calls above). */
    struct NlMid;
    /** Live mode, both channels. mid is a buffer of n samples (preallocated): the loop runs in stages (input, nonlinearity up to and
        including clipping, rest of the nonlinearity, output) — the same arithmetic byte for byte, but the CPU overlaps neighbouring samples
        (CPU load, 05.12). mid == nullptr — a single loop. */
    static void processLiveStereo (Network& a, Network& b, StereoLin& sl, StereoNl& sn, double* up, int n, NlMid* mid = nullptr) noexcept;
    /** Load profiling: only the linear part before the nonlinearity (WDF + shelves + bell), without the nonlinearity and the output. */
    double processLinearOnly (double x) noexcept;
    /** Load profiling: only the nonlinearity. */
    double processNonlinearOnly (double x) noexcept { return nonlinear (x); }
    /** Extra latency of Live mode (FIR instead of the output LPF and fractional delay), in samples of the internal rate. */
    int postLatency() const noexcept { return postOn ? postCenter : 0; }
    /** Live mode: latency of the FIR correction of the linear part, in samples of the internal rate. */
    int preLatency() const noexcept { return preOn ? preCenter : 0; }
    double processPre (double x) noexcept
    {
        prePos = (prePos == 0 ? preLen : prePos) - 1;
        preHist[prePos] = preHist[prePos + preLen] = x;
        const double* v = preHist + prePos;
        double a0 = 0.0, a1 = 0.0;
        for (int k = 0; k + 1 < preLen; k += 2)
        {
            a0 += preH[k] * v[k];
            a1 += preH[k + 1] * v[k + 1];
        }
        return a0 + a1;
    }
    /** Exact nonlinearity (reference) instead of tables — for "realtime vs reference" tests. */
    void setExactNonlinear (bool e) noexcept { exactNl = e; }
    /** Live mode: the linear network as an IIR (default) or as a WDF tree — for comparison. Call before prepare(). */
    void setIirInLive (bool on) noexcept { useIirInLive = on; }

    /** Intermediate nonlinearity values between stages (after clipping): y, xt, m, clipping flag — per [L, R]. */
    struct NlMid
    {
        double y[2], xt[2], m[2], cs[2];
    };

private:
    static void stereoNlImpl (StereoNl& st, double& l, double& r) noexcept;
    static void stereoNlA (StereoNl& st, double l, double r, NlMid& o) noexcept;
    static void stereoNlB (StereoNl& st, const NlMid& o, double& l, double& r) noexcept;
    static void inStereoImpl (Network& a, Network& b, StereoLin& st, double& l, double& r) noexcept;
    static void outStereoImpl (const Network& a, StereoLin& st, double& l, double& r) noexcept;
    template <typename T>
    using R = chowdsp::wdft::ResistorT<T>;

    // leaves (declaration order matters: children before adaptors)
    R<double> rs { 100.0 };
    R<double> rhb1 { 1.0e4 }, rhb2 { 1.0e-3 }, rq { 1.0e3 };
    chowdsp::wdft::InductorT<double> lhf { 0.035 };
    chowdsp::wdft::CapacitorT<double> chf { 10.0e-9 };
    R<double> rch1 { 1.0e3 }, rch2 { 1.0e-3 }, r75 { 75.0 };
    chowdsp::wdft::CapacitorT<double> cha { 47.0e-9 };
    R<double> rcl { 1.0e-3 };
    chowdsp::wdft::CapacitorT<double> clc { 47.0e-9 };
    R<double> r1k { 1.0e3 }, r10k { 1.0e4 };
    R<double> rbl { 1.0e-3 };
    chowdsp::wdft::CapacitorT<double> clb { 1.0e-6 };

    // HF boost: rhb1 + (rhb2 || (rq + L + C))
    chowdsp::wdft::WDFSeriesT<double, decltype (lhf), decltype (chf)> sLC { lhf, chf };
    chowdsp::wdft::WDFSeriesT<double, decltype (rq), decltype (sLC)> sLegHb { rq, sLC };
    chowdsp::wdft::WDFParallelT<double, decltype (rhb2), decltype (sLegHb)> pHb2 { rhb2, sLegHb };
    chowdsp::wdft::WDFSeriesT<double, decltype (rhb1), decltype (pHb2)> sHb { rhb1, pHb2 };
    // branch a (HF cut): rch1 + (rch2 || (r75 + Cha))
    chowdsp::wdft::WDFSeriesT<double, decltype (r75), decltype (cha)> sLegHa { r75, cha };
    chowdsp::wdft::WDFParallelT<double, decltype (rch2), decltype (sLegHa)> pHa2 { rch2, sLegHa };
    chowdsp::wdft::WDFSeriesT<double, decltype (rch1), decltype (pHa2)> sA { rch1, pHa2 };
    // branch b (LF cut and output divider): (rcl || Clc) + r1k + r10k
    chowdsp::wdft::WDFParallelT<double, decltype (rcl), decltype (clc)> pCl { rcl, clc };
    chowdsp::wdft::WDFSeriesT<double, decltype (pCl), decltype (r1k)> sB1 { pCl, r1k };
    chowdsp::wdft::WDFSeriesT<double, decltype (sB1), decltype (r10k)> sB { sB1, r10k };
    chowdsp::wdft::WDFParallelT<double, decltype (sA), decltype (sB)> pMid { sA, sB };
    // LF boost to ground: rbl || Clb
    chowdsp::wdft::WDFParallelT<double, decltype (rbl), decltype (clb)> pLb { rbl, clb };
    // whole path: rs + HF boost + middle + LF boost
    chowdsp::wdft::WDFSeriesT<double, decltype (rs), decltype (sHb)> s1 { rs, sHb };
    chowdsp::wdft::WDFSeriesT<double, decltype (s1), decltype (pMid)> s2 { s1, pMid };
    chowdsp::wdft::WDFSeriesT<double, decltype (s2), decltype (pLb)> s3 { s2, pLb };
    chowdsp::wdft::IdealVoltageSourceT<double, decltype (s3)> vin { s3 };

    /** Analog biquad (b2 s^2 + b1 s + b0) / (a2 s^2 + a1 s + a0) -> digital, bilinear, matched at fm. */
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        void design (double B2, double B1, double B0, double A2, double A1, double A0, double fs, double fm, bool clear = true) noexcept;
        /** Same with an explicit bilinear transform constant s -> c (1 - z^-1) / (1 + z^-1). */
        void designC (double B2, double B1, double B0, double A2, double A1, double A0, double c, bool clear = true) noexcept;
        double process (double x) noexcept
        {
            const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1;
            x1 = x;
            y2 = y1;
            y1 = y;
            return y;
        }
        void reset() noexcept { x1 = x2 = y1 = y2 = 0; }
    };

    /** Delay of D >= 0 samples at the internal rate: the integer part is a ring buffer, the fractional part a 1st-order Thiran allpass. */
    struct FracDelay
    {
        static constexpr int kMax = 64;
        double buf[kMax] {};
        int pos = 0, n = 0;
        double a = 0, x1 = 0, y1 = 0;
        void design (double D) noexcept;
        double process (double x) noexcept;
        void reset() noexcept;
    };

    struct OnePole // 1st-order bilinear filter: y = b0 x + b1 x1 - a1 y1
    {
        double b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
        double process (double x) noexcept
        {
            const double y = b0 * x + b1 * x1 - a1 * y1;
            x1 = x;
            y1 = y;
            return y;
        }
        void reset() noexcept { x1 = y1 = 0; }
    };

    OnePole hp;
    OnePole shelfA, shelfB; // HF shelves that depend on the LF knobs (iteration 6)
    void designShelf (OnePole& f, double g, double fc) noexcept;
    Biquad lp, bypassEq;
    Biquad kbell; // iteration 30: bell at kb_kf·LF, depth from the LF knobs (grey box)
    // nonlinearity (fitting script fit_nonlinear.py in the private part, model v4):
    //   tube: tabs |x| + ZS sum t_n (x/ZS)^n; the even part goes through a 5 Hz HPF (no DC component)
    //   transformer: kc * B2 [ Fsat(A2 x) - A2 x ], A2 — flux (LPF fa), B2 — derivative (HPF fb)
    OnePole nlDc, nlFlux, nlDeriv, nlAbsHp;
    OnePole nlDcV1, nlDcV9; // HPF coefficients of the tube's even part: versions 1–8 and 9+ (iteration 128)
    void applyDcVersion() noexcept;
    double fluxFa = 0.0, fluxScale = 1.0; // flux constant decay (0 — NL_fa) and the scale NL_fa / fluxFa
    OnePole nlGeEnv; // iteration 22: z^2 envelope for scaling the curve's even part
    OnePole nlGeEnv3; // iteration 73 (modelVersion 3): (xt/10)^2 envelope — even part scale from the signal amplitude
    OnePole nlK2Env; // iteration 21: slow z^2 envelope for the k2e term
    OnePole nlFluxSlow; // LPF fz: flux constant for the "flux × clipping" term (iteration 9)
    double clipEnv = 0.0, clipGa = 0.0, clipGr = 0.0; // envelope of the limiter window expansion (iteration 8)
    double clipPre = 0.0, clipGp = 0.0; // iteration 28: smoothed clipping level before the threshold
    ClipGate clipGate; // modelVersion 16: continuous clipping gate
    // iteration 31: per-half cathode charge of the 12AU7 — narrows the clipping window of its half (sim_clone.clip_sag, CLIP_sph)
    OnePole sagFlux, sagFluxSlow;
    double sagP = 0.0, sagN = 0.0, sagGa = 0.0, sagGr = 0.0;
    // iteration 95 (modelVersion 6): clipping window dynamics parameters per version; cathode charge from the smoothed signal
    double clipKw = 0.0, clipE0 = 0.0, sagK = 0.0;
    double sagS0 = 0.74571; // cathode charge threshold per version (17 — iteration 244)
    double clipMcInv = 0.0; // 1/mc (modelVersion 10); 0 — the old expansion without saturation
    double clipKz = 0.0; // "flux × clipping" term per model version (setClipDynamics)
    struct Bq2
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
        double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() noexcept { z1 = z2 = 0.0; }
    } sagLp, sagLpN;
    bool sagLpOn = false, sagLpRect = false;
    int clipDynVersion = -1;
    ClipDynOverride clipOv;
    void setClipDynamics() noexcept;
    bool nlEnabled = false;
    double nonlinear (double x) noexcept;
    template <bool Exact>
    double nonlinearT (double x) noexcept;
    double geFactor (double z, double xt) noexcept;
    bool exactNl = false; // exact nonlinearity (reference) instead of tables
    int modelVersion = 1; // Settings::modelVersion
    FracDelay delay;
    // Live mode: the output LPF and fractional delay of the reference rate in one FIR (least squares on the complex reference response
    // over 0–22 kHz; decimation removes everything above) — without the frequency warping of the bilinear transform
    static constexpr int kPostMax = 64;
    double postH[kPostMax] {}, postHist[2 * kPostMax] {};
    int postLen = 0, postCenter = 0, postPos = 0;
    bool postOn = false;
    void designPost (double referenceRate, double extraDelay) noexcept;
    // Live mode: FIR correction before the network — response of the linear part (WDF, shelves, bell) as at the reference rate
    struct LinValues
    {
        double rhb1, rhb2, rq, lhf, chf, rch1, rch2, r75, cha, rclv, rcl, clc, r1k, r10k, rblv, rbl, clb, rs;
        int lo;
        double shA[3], shB[3]; // shelves: b0, b1, a1
        Biquad bell;
    };
    static LinValues linValues (const Settings& s, double rate) noexcept;
    static void designBell (struct Biquad& b, const LinValues& v, double rate) noexcept;
    std::complex<double> linResponse (const LinValues& v, double f, double rate) noexcept;
    static constexpr int kPreMax = 64;
    static void solveSmall (double (&A)[kPreMax][kPreMax], double (&b)[kPreMax], double* x, int M) noexcept;
    void designPre (const Settings& s, double* out = nullptr) noexcept;
    // Live mode: the linear network as an IIR (instead of traversing the WDF tree) — the same response
    void designIir (const LinValues& v) noexcept;
    double iirB[8] {}, iirA[8] {}, iirZ[8] {};
    int iirOrder = 1;
    bool iirOn = false, useIirInLive = true;
    double preH[kPreMax] {}, preHist[2 * kPreMax] {};
    double preOld[kPreMax] {}, preNew[kPreMax] {}; // knob glide: start and end of the FIR correction segment
    int preLen = 0, preCenter = 0, prePos = 0;
    double preRefRate = 0.0, preBase = 48000.0;
    bool preOn = false;

    double processPost (double x) noexcept
    {
        postPos = (postPos == 0 ? postLen : postPos) - 1;
        postHist[postPos] = postHist[postPos + postLen] = x;
        const double* v = postHist + postPos;
        double a0 = 0.0, a1 = 0.0;
        for (int k = 0; k + 1 < postLen; k += 2)
        {
            a0 += postH[k] * v[k];
            a1 += postH[k + 1] * v[k + 1];
        }
        return a0 + a1;
    }
    double fs = 192000.0;
    double gain = 1.0, bypassGain = 1.0;
    bool enabled = true;
};
} // namespace pteq
