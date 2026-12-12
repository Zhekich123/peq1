#pragma once
// pteq: control state. Knobs 0..1 (0..10 on the panel), frequencies are switch indices.

namespace pteq
{
inline constexpr int kLowFreqs[] = { 20, 30, 60, 100 };          // Hz
inline constexpr int kHighFreqs[] = { 3, 4, 5, 8, 10, 12, 16 };  // kHz, HF boost
inline constexpr int kHfAttenFreqs[] = { 5, 10, 20 };            // kHz, HF cut

struct Settings
{
    int lowFreq = 1;       // index into kLowFreqs
    int highFreq = 3;      // index into kHighFreqs
    int hfAttenFreq = 1;   // index into kHfAttenFreqs
    double lfBoost = 0.0;  // 0..1
    double lfAtten = 0.0;
    double hfBoost = 0.0;
    double hfQ = 0.5;      // 0 — narrow, 1 — wide
    double hfAtten = 0.0;
    bool enable = true;    // EQ section on (otherwise the network is bypassed)
    bool power = true;     // off -> clean signal with the same latency
    bool outputOff = false;
    double outputDb = 0.0; // -12..+12
    /** Sound model version (backward compatibility): 1 — iteration 31; 2 — iteration 69 (even part of the tube); 3 — iteration 73 (envelope of the curve's even part from the amplitude); 4 — iteration 80 (even part of the flux — biased saturation); 5 — iteration 85 (harder limiter knee); 6 — iteration 95 (clipping window dynamics, cathode charge through an LPF; candidate, not given out); 7 — iteration 109 (bounded z^6 term of the magnetisation curve, on top of 5); 8 — iteration 110 (even part of the tube — piecewise linear with step h, node at 0; on top of 7).
        Default 1 — the old sound; the plug-in gives new instances the latest version and projects the saved one. */
    int modelVersion = 1;

    bool operator== (const Settings&) const = default;
};
} // namespace pteq
