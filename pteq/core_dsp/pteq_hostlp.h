#pragma once
// pteq: linear-phase output LPF at host rates > 50 kHz (iteration 169).
// At 96 kHz the reference removes everything above ~25 kHz (internal resampling): relative to 20 kHz −1.1 dB at 24 kHz,
// −3.2 at 25, −14.6 at 27, −66.5 at 30, −146 at 32 kHz. The shape is given as a table in hertz; the filter is built in prepare()
// for the host rate (FIR, frequency-sampling window method, Kaiser window). Below 50 kHz there is no filter (latency 0).
// Real-time rules: process() does not allocate; buffers are created in prepare().

#include <vector>

namespace pteq
{
class HostLowpass
{
public:
    /** Builds the filter (allocates memory). sampleRate ≤ 50 kHz — the filter is off. */
    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;
    /** In place; ch < numChannels from prepare(). No allocations. */
    void process (float* x, int ch, int n) noexcept;
    bool active() const noexcept { return ! taps.empty(); }
    /** Latency in host samples ((N − 1) / 2). */
    int latencySamples() const noexcept { return active() ? (static_cast<int> (taps.size()) - 1) / 2 : 0; }
    /** Magnitude response of the target shape, for tests. */
    static double targetGain (double hz) noexcept;
    const std::vector<double>& coefficients() const noexcept { return taps; }

private:
    std::vector<double> taps; // symmetric FIR, odd length
    std::vector<std::vector<double>> hist; // per channel: (N − 1) past + maxBlock new
    int maxBlock = 0;
};
} // namespace pteq
