#include "Inflator.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace gigrig::fx
{

Inflator::Inflator()
{
    pInput  = addParam ("input", "Input", "dB", -6.0f, 12.0f, 0.0f);
    pEffect = addParam ("effect", "Effect", "%", 0.0f, 100.0f, 50.0f);
    pCurve  = addParam ("curve", "Curve", "", -50.0f, 50.0f, 0.0f);
    pClip   = addToggle ("clip", "Clip 0 dB", true);
    pSplit  = addToggle ("split", "Band Split", false);
    pOutput = addParam ("output", "Output", "dB", -12.0f, 0.0f, 0.0f);
}

double Inflator::shape (double y, double curve) noexcept
{
    const double A = 1.5 + curve * 0.01, B = -curve * 0.02, C = curve * 0.01 - 0.5, D = 0.0625 - curve * 0.0025 + curve * curve * 0.000025;
    if (y < 1.0)
    {
        const double y2 = y * y;
        return A * y + B * y2 + C * y2 * y - D * (y2 - 2.0 * y2 * y + y2 * y2);
    }
    return y < 2.0 ? 2.0 * y - y * y : 0.0;
}

// The band split: two first-order filters of the trapezoidal kind, one low at 240 Hz and one high at 2.4 kHz; the middle is
// what is left. The three add up to the sound exactly.
void Inflator::Split::set (double rate, double hz) noexcept
{
    c = std::tan (std::numbers::pi * (hz / rate - 0.25)) * 0.5 + 0.5;
}

double Inflator::Split::low (double x, int ch) noexcept
{
    auto& i = s[(size_t) ch];
    const double y = i + c * (x - i);
    i = 2.0 * y - i;
    return y;
}

double Inflator::Split::high (double x, int ch) noexcept
{
    auto& i = s[(size_t) ch];
    const double r = (1.0 - c) * i + c * x;
    i = 2.0 * r - i;
    return x - r;
}

void Inflator::onPrepare (double rate, int)
{
    lowSplit.set (rate, 240.0);
    highSplit.set (rate, 2400.0);
    // The middle band peaks a little under full level; it is shaped as if it reached it, then put back (as the original).
    midGain = highSplit.c * (1.0 - lowSplit.c) / (highSplit.c - lowSplit.c);
    onReset();
}

void Inflator::onReset() noexcept
{
    lowSplit.s = {};
    highSplit.s = {};
    setMeter (0.0f);
}

double Inflator::wave (double x) const noexcept
{
    const double y = std::abs (x);
    double s;
    if (y < 1.0)
    {
        const double y2 = y * y;
        s = a * y + b * y2 + c * y2 * y - d * (y2 - 2.0 * y2 * y + y2 * y2);
    }
    else
        s = y < 2.0 ? 2.0 * y - y * y : 0.0;
    return (x < 0.0 ? -s : s) * wet + x * dry;
}

void Inflator::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double curve = value (pCurve);
    a = 1.5 + curve * 0.01;
    b = -curve * 0.02;
    c = curve * 0.01 - 0.5;
    d = 0.0625 - curve * 0.0025 + curve * curve * 0.000025;
    wet = value (pEffect) * 0.01;
    dry = 1.0 - wet;

    const double pre = dbToGain (value (pInput)), post = dbToGain (value (pOutput));
    const double limit = value (pClip) >= 0.5f ? 1.0 : 2.0;
    const bool split = value (pSplit) >= 0.5f;

    double inSq = 0.0, outSq = 0.0;

    for (int k = 0; k < numCh; ++k)
    {
        float* x = ch[k];
        for (int i = 0; i < n; ++i)
        {
            const double in = std::clamp ((double) x[i] * pre, -limit, limit);
            double y;
            if (split)
            {
                const double lo = lowSplit.low (in, k), hi = highSplit.high (in, k), mid = in - lo - hi;
                y = wave (lo) + wave (mid * midGain) / midGain + wave (hi);
            }
            else
                y = wave (in);

            inSq += in * in;
            outSq += y * y;
            x[i] = (float) (y * post);
        }
    }

    // The lift: how much louder the curve made this piece than the sound fed in (0 dB with Effect at 0).
    liftIn = 0.9f * liftIn + 0.1f * (float) inSq;
    liftOut = 0.9f * liftOut + 0.1f * (float) outSq;
    setMeter (liftIn > 1.0e-12f ? 10.0f * std::log10 (std::max (1.0e-12f, liftOut) / liftIn) : 0.0f);
}

//==============================================================================
void inflatorChecks (const std::function<void (bool, const std::string&)>& check)
{
    // The curve: 0 stays 0, full level stays full level, and everything under it is lifted; never past full level.
    bool ends = true, lifts = true, under = true;
    for (double curve = -50.0; curve <= 50.0; curve += 10.0)
    {
        ends = ends && std::abs (Inflator::shape (0.0, curve)) < 1.0e-12 && std::abs (Inflator::shape (1.0, curve) - 1.0) < 1.0e-9;
        for (double y = 0.05; y < 1.0; y += 0.05)
        {
            const double s = Inflator::shape (y, curve);
            lifts = lifts && (curve < -20.0 || s >= y - 1.0e-12);
            under = under && s <= 1.0 + 1.0e-9;
        }
    }
    check (ends, "inflator: its curve leaves silence and full level where they are, at every Curve");
    check (lifts && under, "inflator: under full level the curve lifts the sound and never takes it past full level");

    // Curve 0 at -12 dB: the known lift of the original's curve (1.5x - 0.5x^3 - 0.0625(x^2 - 2x^3 + x^4)).
    const double x = 0.25, want = 1.5 * x - 0.5 * x * x * x - 0.0625 * (x * x - 2 * x * x * x + x * x * x * x);
    check (std::abs (Inflator::shape (x, 0.0) - want) < 1.0e-12, "inflator: Curve 0 is the original's own curve");

    // Effect 0 %: every sample as it came, in both modes.
    constexpr double rate = 48000.0;
    for (int split = 0; split < 2; ++split)
    {
        Inflator inf; inf.setParam ("effect", 0.0f); inf.setParam ("split", (float) split); inf.prepare (rate, 64);
        std::vector<float> l (4800), r (4800);
        for (size_t i = 0; i < l.size(); ++i) { l[i] = (float) (0.7 * std::sin (2 * std::numbers::pi * 110 * (double) i / rate)); r[i] = (float) (0.4 * std::sin (2 * std::numbers::pi * 3000 * (double) i / rate)); }
        auto l0 = l, r0 = r;
        for (size_t at = 0; at < l.size(); at += 64) { float* c[2] { l.data() + at, r.data() + at }; inf.process (c, 2, 64); }
        double most = 0; for (size_t i = 0; i < l.size(); ++i) most = std::max ({ most, std::abs ((double) l[i] - l0[i]), std::abs ((double) r[i] - r0[i]) });
        check (most < 1.0e-6, std::string ("inflator: Effect 0 % gives the sound back as it came") + (split ? " (Band Split)" : ""));
    }

    // Effect 100 % on a sound at -12 dB: louder (about 3 dB), its peak no higher than full level.
    {
        Inflator inf; inf.setParam ("effect", 100.0f); inf.prepare (rate, 64);
        std::vector<float> l (9600), r (9600);
        for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = (float) (0.25 * std::sin (2 * std::numbers::pi * 220 * (double) i / rate));
        double inSq = 0; for (auto v : l) inSq += (double) v * v;
        for (size_t at = 0; at < l.size(); at += 64) { float* c[2] { l.data() + at, r.data() + at }; inf.process (c, 2, 64); }
        double outSq = 0, peak = 0; for (auto v : l) { outSq += (double) v * v; peak = std::max (peak, (double) std::abs (v)); }
        const double up = 10 * std::log10 (outSq / inSq);
        check (up > 2.5 && up < 4.0 && peak <= 1.0, "inflator: Effect 100 % lifts a sound at -12 dB by about 3 dB (" + std::to_string (up) + " dB) and its peak stays under full level");
    }
}

} // namespace gigrig::fx
