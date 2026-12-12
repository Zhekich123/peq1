// pteq: C interface of the realtime model (Processor, as in the plug-in) for fitting from Python (ctypes) — mono render.
// Lab only; not part of the plug-in.
#include "pteq_processor.h"

#include <vector>

#if defined(_WIN32)
#define PTEQ_EXPORT extern "C" __declspec(dllexport)
#else
#define PTEQ_EXPORT extern "C" __attribute__((visibility("default")))
#endif

/** s[12]: lowFreq, highFreq, hfAttenFreq (indices), lfBoost, lfAtten, hfBoost, hfQ, hfAtten (0..1), enable, power,
    outputDb, modelVersion. minRate: 96000 — Live, 0 — reference (Render). ov[9]: on, ta, tp, kw, e0, sk, sa, slp, lpAfterRect
    (nullptr — version constants). y receives the output without latency compensation; returns the latency in samples. */
PTEQ_EXPORT int pteq_render (const double* x, double* y, int n, double fs, const double* s, double minRate, const double* ov)
{
    pteq::Processor p;
    if (minRate > 0.0)
        p.setMinInternalRate (minRate);
    if (ov != nullptr && ov[0] != 0.0)
    {
        pteq::Network::ClipDynOverride o;
        o.on = true;
        o.ta = ov[1]; o.tp = ov[2]; o.kw = ov[3]; o.e0 = ov[4]; o.sk = ov[5]; o.sa = ov[6]; o.slp = ov[7]; o.lpAfterRect = (int) ov[8];
        p.setClipDynOverride (o);
    }
    constexpr int B = 512;
    p.prepare (fs, B);
    pteq::Settings st;
    st.lowFreq = (int) s[0]; st.highFreq = (int) s[1]; st.hfAttenFreq = (int) s[2];
    st.lfBoost = s[3]; st.lfAtten = s[4]; st.hfBoost = s[5]; st.hfQ = s[6]; st.hfAtten = s[7];
    st.enable = s[8] != 0.0; st.power = s[9] != 0.0; st.outputDb = s[10]; st.modelVersion = (int) s[11];
    p.setSettings (st);
    std::vector<float> buf (B);
    for (int i = 0; i < n; i += B)
    {
        const int m = std::min (B, n - i);
        for (int j = 0; j < m; ++j)
            buf[(size_t) j] = (float) x[i + j];
        float* ch[1] = { buf.data() };
        p.process (ch, 1, m);
        for (int j = 0; j < m; ++j)
            y[i + j] = buf[(size_t) j];
    }
    return p.latencySamples();
}
