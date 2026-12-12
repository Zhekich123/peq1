// pteq: C interface of the amplifier model (core_dsp/pteq_tubeamp) for fitting from Python (ctypes).
// Lab only; not part of the plug-in.
#include "pteq_tubeamp.h"
#include "pteq_ppamp.h"
#include "pteq_circuit.h"

#if defined(_WIN32)
#define PTEQ_EXPORT extern "C" __declspec(dllexport)
#else
#define PTEQ_EXPORT extern "C" __attribute__((visibility("default")))
#endif

PTEQ_EXPORT int tubeamp_param_count() { return pteq::TubeAmpParams::kCount; }

PTEQ_EXPORT void tubeamp_process (const double* x, double* y, int n, double fs, const double* params, int np)
{
    pteq::TubeAmp amp;
    amp.prepare (fs, pteq::TubeAmpParams::fromArray (params, np));
    for (int i = 0; i < n; ++i)
        y[i] = amp.process (x[i]);
}

PTEQ_EXPORT void ppamp_process (const double* x, double* y, int n, double fs, const double* params, int np)
{
    static pteq::PPAmp amp; // not thread-safe between calls in one process — fitting calls sequentially
    amp.prepare (fs, pteq::PPAmpParams::fromArray (params, np));
    for (int i = 0; i < n; ++i)
        y[i] = amp.process (x[i]);
}

PTEQ_EXPORT void ppamp_idle (double fs, const double* params, int np, double* out)
{
    pteq::PPAmp amp;
    amp.prepare (fs, pteq::PPAmpParams::fromArray (params, np));
    amp.idle (out);
}

// iteration 36: reference circuit model of the output stage (core_dsp/reference/pteq_circuit)
PTEQ_EXPORT int circuit_param_count() { return pteq::CircuitParams::kCount; }

PTEQ_EXPORT void circuit_process (const double* x, double* y, int n, double fs, const double* params, int np, double* probe)
{
    pteq::Circuit c;
    c.prepare (fs, pteq::CircuitParams::fromArray (params, np));
    const int stride = pteq::Circuit::kProbe;
    for (int i = 0; i < n; ++i)
    {
        y[i] = c.process (x[i]);
        if (probe != nullptr)
            c.probe (probe + static_cast<long long> (i) * stride);
    }
}

PTEQ_EXPORT void circuit_idle (double fs, const double* params, int np, double* out)
{
    pteq::Circuit c;
    c.prepare (fs, pteq::CircuitParams::fromArray (params, np));
    c.probe (out);
}
