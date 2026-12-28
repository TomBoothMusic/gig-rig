#include "Clipper.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace gigrig::fx
{

Clipper::Clipper()
{
    pInput   = addParam ("input", "Input", "dB", 0.0f, 12.0f, 0.0f);
    pCeiling = addParam ("ceiling", "Ceiling", "dB", -12.0f, 0.0f, -2.0f);
    pKnee    = addParam ("knee", "Knee", "%", 0.0f, 100.0f, 30.0f);
    pOutput  = addParam ("output", "Output", "dB", -12.0f, 6.0f, 0.0f);
}

double Clipper::shape (double u, double k) noexcept
{
    const double a = std::abs (u), s = u < 0.0 ? -1.0 : 1.0;
    if (a <= 1.0 - k) return u;
    if (a >= 1.0 + k) return s;
    const double d = a - (1.0 - k);
    return s * (a - d * d / (4.0 * k));        // a smooth shoulder: the slope runs from 1 down to 0 across the knee
}

void Clipper::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double input = dbToGain (value (pInput)), ceiling = dbToGain (value (pCeiling)), output = dbToGain (value (pOutput));
    // Knee 100 % is a shoulder from 3 dB under the Ceiling to 3 dB over it (in the curve's own measure, about 0.3 of the ceiling).
    const double k = value (pKnee) * 0.01 * 0.29;
    double most = 0.0;

    for (int c = 0; c < numCh; ++c)
        for (int i = 0; i < n; ++i)
        {
            const double x = (double) ch[c][i] * input;
            const double y = ceiling * shape (x / ceiling, k);
            if (std::abs (x) > 1.0e-9 && y != x)
                most = std::max (most, std::abs (x) / std::max (1.0e-9, std::abs (y)));
            ch[c][i] = (float) (y * output);
        }

    setMeter (most > 1.0 ? -(float) (20.0 * std::log10 (most)) : 0.0f);
    setLamp (most > 1.0001);
}

//==============================================================================
void clipperChecks (const std::function<void (bool, const std::string&)>& check)
{
    constexpr double rate = 48000.0;
    Clipper c; c.setParam ("ceiling", -6.0f); c.prepare (rate, 64);
    std::vector<float> v (4800), quiet (4800);
    for (int i = 0; i < 4800; ++i) { v[(size_t) i] = (float) (0.9 * std::sin (2 * std::numbers::pi * 100 * i / rate)); quiet[(size_t) i] = v[(size_t) i] * 0.3f; }
    const auto q0 = quiet;
    for (int a = 0; a < 4800; a += 64) { float* p[1] { v.data() + a }; c.process (p, 1, 64); }
    double most = 0.0;
    for (float x : v) most = std::max (most, (double) std::abs (x));
    check (most <= dbToGain (-6.0f) + 1.0e-6, "clipper: nothing passes the Ceiling");

    Clipper d; d.setParam ("ceiling", -6.0f); d.prepare (rate, 64);
    for (int a = 0; a < 4800; a += 64) { float* p[1] { quiet.data() + a }; d.process (p, 1, 64); }
    check (quiet == q0, "clipper: a sound under the knee passes every sample exactly as it came");

    double jump = 0.0;
    for (double u = 0.0; u < 2.0; u += 0.001) jump = std::max (jump, std::abs (Clipper::shape (u + 0.001, 0.2) - Clipper::shape (u, 0.2)));
    check (jump <= 0.0011, "clipper: the soft knee's curve has no step in it");
}

} // namespace gigrig::fx
