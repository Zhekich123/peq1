#pragma once
// pteq: block processing for one plug-in instance (up to 2 channels). No JUCE.
// Real-time rules: process() has no allocations, locks or system calls.

#include <array>
#include <vector>

#include "oversampler.h"
#include "pteq_hostlp.h"
#include "pteq_network.h"
#include "pteq_settings.h"

namespace pteq
{
class Processor
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr double kMinInternalRate = 352800.0; // the network runs at >= 352.8 kHz: bilinear transform error < 0.05 dB

    void prepare (double sampleRate, int maxBlockSize);
    /** Minimum internal rate (quality mode; default kMinInternalRate — the reference). Call before prepare(). */
    void setMinInternalRate (double r) noexcept { minInternalRate = r; }
    /** Decay frequency of the flux constant (0 — the model constant), see Network::setFluxDecayHz. Call before prepare(). */
    void setFluxDecayHz (double f) noexcept
    {
        for (auto& n : net)
            n.setFluxDecayHz (f);
    }
    /** Lab: see Network::setClipDynOverride. */
    void setClipDynOverride (const Network::ClipDynOverride& o) noexcept
    {
        for (auto& n : net)
            n.setClipDynOverride (o);
    }
    void reset();

    /** Applied at the start of the next process(). Call from the audio thread. */
    void setSettings (const Settings& s) noexcept { pending = s; }
    /** Host bypass: the signal passes with the same latency. */
    void setBypassed (bool b) noexcept { bypassed = b; }
    /** Exact nonlinearity (reference) instead of tables — for "realtime vs reference" tests (CPU load plan). */
    void setExactNonlinear (bool e) noexcept
    {
        for (auto& n : net)
            n.setExactNonlinear (e);
    }

    /** Extra features (the reference does not have them). At the default values (Stereo, mix 1, drive 0 dB) the sound is byte-identical
        to before: the processing path does not change. Call from the audio thread before process(); changes are smoothed. */
    enum class StereoMode { Stereo = 0, Mid, Side, Left, Right };
    struct Extras
    {
        double mix = 1.0;     // share of the processed signal 0..1 (the dry one is the input delayed by latencySamples())
        double driveDb = 0.0; // gain before the whole nonlinear chain and the inverse after it (the level does not change)
        StereoMode mode = StereoMode::Stereo;
        bool operator== (const Extras&) const = default;
    };
    void setExtras (const Extras& e) noexcept { extrasTarget = e; }
    static constexpr double kDriveMinDb = -12.0; // to the left — cleaner
    static constexpr double kDriveMaxDb = 24.0;  // to the right — more saturation (it was +12 before 12.12)

    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    int latencySamples() const noexcept { return latency; }
    int oversamplingFactor() const noexcept { return factor; }
    double internalRate() const noexcept { return fsInternal; }
    /** How many times the whole network has been designed (it is costly) — for the load tests. */
    int fullDesignCount() const noexcept { return fullDesigns; }

private:
    void pushDelay (const float* x, float* outOrNull, int ch, int n) noexcept;
    void processMain (float* const* channels, int numChannels, int numSamples) noexcept;
    void processChunk (float* const* channels, int numChannels, int numSamples) noexcept; // fixed settings
    void applyCurrent (bool redesignPre = true) noexcept; // network values from `current`
    static constexpr int kGlidePreSteps = 128;      // knob glide: the Live FIR correction is designed every 128 steps (256 samples)
    int glideStep = 0;
    int fullDesigns = 0;
    static constexpr int kGlideBlock = 2;        // knob glide: network values updated every 2 host samples
    static constexpr double kGlideMs = 15.0;      // knob glide time constant
    void resetModelState() noexcept; // everything except the delay lines (stereo mode change)
    void snapExtras() noexcept; // mix, drive and stereo mode straight to the target
    /** Block input (n <= maxBlock): the delayed dry signal goes to dry[c], stereo mode and drive are applied in place. */
    void extrasIn (float* const* x, int nc, int n) noexcept;
    /** Block output: drive compensation, stereo mode decoding, mix, transition between modes. */
    void extrasOut (float* const* x, int nc, int n) noexcept;
    void inputStage (float* x, int n) const noexcept; // modelVersion 11: odd addition above a threshold before the EQ
    void outputStage (float* x, int ch, int n) noexcept; // modelVersion 13: pure H2 from the LF part of the output after the limiter
    void outputStage2 (float* l, float* r, int n) noexcept; // same for two channels in one loop

    struct OutH2State
    {
        double z1 = 0.0, z2 = 0.0; // LPF q (DF2T)
        double ze = 0.0;           // envelope E
        double zh = 0.0;           // HPF of the addition
        double zz = 0.0, zez = 0.0, apx = 0.0, apy = 0.0, zh2 = 0.0; // modelVersion 19: flux, envelope, AP1, HPF
        double ipre = 0.0, iprev = 0.0; // modelVersion 19: reconstruction of the output before the fh coupling HPF (inverse filter)
    };
    std::array<OutH2State, kMaxChannels> outH2 {};
    double outKpa (OutH2State& s, double y, bool pre) const noexcept;
    double oLb0 = 0.0, oLb1 = 0.0, oLb2 = 0.0, oLa1 = 0.0, oLa2 = 0.0; // LPF q
    double oEb = 0.0, oEa1 = 0.0;                                     // envelope (one-pole LPF)
    double oHb = 0.0, oHa1 = 0.0;                                     // HPF of the addition
    double oZb = 0.0, oZa1 = 0.0, oApb0 = 0.0, oApa1 = 0.0;           // modelVersion 19: flux LPF, AP1
    double oIb = 1.0, oIa1 = 0.0, oIleak = 1.0;                       // modelVersion 19: inverse HPF fh

    std::array<Oversampler, kMaxChannels> os;
    StereoOversampler os2;
    Network::StereoNl snl; // nonlinearity of two channels (SIMD)
    std::vector<Network::NlMid> nlMid; // Live mode: intermediate values of the nonlinearity stages (maxBlock · factor)
    Network::StereoLin slin; // Live mode: linear part of two channels (SIMD) // stereo: both channels in one SIMD pass (same result as os[0], os[1])
    std::array<Network, kMaxChannels> net;
    HostLowpass hostLp; // iteration 169: the reference's output LPF at host rates > 50 kHz (all model versions)
    std::array<std::vector<float>, kMaxChannels> delay; // ring delay buffer for bypass
    std::array<int, kMaxChannels> delayPos {};
    Settings pending, current;
    Extras extrasTarget;
    StereoMode modeCur = StereoMode::Stereo;
    double mixCur = 1.0, driveCur = 1.0;          // smoothed (drive is a linear factor)
    double mixStep = 0.0, driveStep = 0.0;        // per-sample smoothing coefficients
    std::vector<double> driveHist;                // drive factor delayed by the latency (compensation at the output)
    int driveHistPos = 0, driveTail = 0;          // driveTail: samples until the whole history becomes 1
    std::array<std::vector<float>, kMaxChannels> dry;  // delayed dry signal of the current block
    std::array<std::vector<float>, kMaxChannels> dryLine; // dry signal delay lines (always up to date)
    std::array<int, kMaxChannels> dryPos {};
    std::vector<double> driveComp; // per-sample drive compensation of the current block
    double hostRate = 48000.0;
    // stereo mode change: 0 — none; 1 — the output fades to dry (10 ms); 2 — the model input is smoothly re-encoded from the old
    // mode to the new one (30 ms, the model is not reset — no transient bursts); 3 — the output returns (20 ms)
    int fadeState = 0;
    StereoMode modePrev = StereoMode::Stereo;
    double fade = 0.0, encA = 1.0; // share of dry at the output; share of the new encoding at the input
    bool extrasActive = false;
    bool bypassed = false;
    double minInternalRate = kMinInternalRate;
    bool first = true;
    int latency = 0, factor = 1, maxBlock = 0;
    double fsInternal = 0.0;
    double outGain = 1.0, outGainCur = 1.0; // output level: target and the value reached (glides within a block)
};
} // namespace pteq
