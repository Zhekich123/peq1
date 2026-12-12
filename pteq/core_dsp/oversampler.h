#pragma once
// Oversampling by 2^k with a cascade of linear-phase FIR filters (Kaiser window).
// Filter lengths are chosen so that the total latency (up + down) is an integer number of samples at the original rate.
// All buffers are allocated in prepare(); upsample/downsample do not allocate.

#include <vector>


namespace pteq
{
/** The same oversampling for two channels at once: [L, R] samples in one SIMD register (SSE2 / NEON / scalar),
    shared coefficients. Convolution in blocks of 4 (CPU load, 05.12): differs from Oversampler only in rounding order (~1e−16). */
class StereoOversampler
{
public:
    void prepare (double baseRate, int factorLog2, int maxBlock, double passbandHz = 20000.0, double stopbandDb = 110.0);
    void reset();
    int latencySamples() const noexcept { return latency; }
    /** l, r: n samples -> pointer to n * factor [L, R] pairs (interleaved). */
    double* upsample (const float* l, const float* r, int n) noexcept;
    /** buf: n * factor pairs (modified in place) -> outL, outR: n samples. */
    void downsample (double* buf, float* outL, float* outR, int n) noexcept;

private:
    struct Stage
    {
        std::vector<double> h, he, ho;
        std::vector<double> gUp, gDown;     // coefficients grouped for blocks of 4 (CPU load, 05.12)
        std::vector<double> linUp, linDown; // [L, R] pairs: history (filter length − 1) + current block
    };
    std::vector<Stage> stages;
    std::vector<double> bufA, bufB;
    int numStages = 0;
    int latency = 0;
};
} // namespace pteq

namespace pteq
{
class Oversampler
{
public:
    /** factorLog2: 0..4. passbandHz — passband edge (usually 20 kHz). */
    void prepare (double baseRate, int factorLog2, int maxBlock, double passbandHz = 20000.0, double stopbandDb = 110.0);
    void reset();

    int factor() const noexcept { return 1 << numStages; }
    /** Latency up + down, in samples at the original rate (integer). */
    int latencySamples() const noexcept { return latency; }

    /** in: n samples at the original rate -> returns a pointer to n * factor() samples. */
    double* upsample (const float* in, int n) noexcept;
    /** buf: n * factor() samples (the upsample result after processing, modified in place) -> out: n samples. */
    void downsample (double* buf, float* out, int n) noexcept;

private:
    StereoOversampler st2;
    std::vector<float> zeros, scratch;
    std::vector<double> mono, pairs;
    int numStages = 0;
    int latency = 0;
};
} // namespace pteq
