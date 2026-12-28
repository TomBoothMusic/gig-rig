#include "AirLift.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace gigrig::fx
{

AirLift::AirLift()
{
    pMid  = addParam ("mid", "Mid Air", "%", 0.0f, 100.0f, 25.0f);
    pHigh = addParam ("high", "High Air", "%", 0.0f, 100.0f, 25.0f);
    pLink = addToggle ("link", "Link", false);
    pTrim = addParam ("trim", "Trim", "dB", -12.0f, 6.0f, 0.0f);
}

void AirLift::HighPass::set (double rate, double hz, double q) noexcept
{
    const double w = 2.0 * std::numbers::pi * std::min (hz, rate * 0.45) / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = (1.0 + cw) * 0.5 / a0;
    b1 = -(1.0 + cw) / a0;
    b2 = b0;
    a1 = -2.0 * cw / a0;
    a2 = (1.0 - alpha) / a0;
}

double AirLift::HighPass::run (double x, int c) noexcept
{
    const double y = b0 * x + z1[(size_t) c];
    z1[(size_t) c] = b1 * x - a1 * y + z2[(size_t) c];
    z2[(size_t) c] = b2 * x - a2 * y;
    return y;
}

double AirLift::liftFor (double levelDb, double top) noexcept
{
    const double t = std::clamp ((-10.0 - levelDb) / 40.0, 0.0, 1.0);
    return top * t * t * (3.0 - 2.0 * t);      // a smooth turn from all of it to none
}

void AirLift::onPrepare (double rate, int)
{
    midBand.set (rate, 3000.0, 0.6);
    highBand.set (rate, 9000.0, 0.6);
    sheenBand.set (rate, 6000.0, 0.7071);
    onReset();
}

void AirLift::onReset() noexcept
{
    midBand.clear(); highBand.clear(); sheenBand.clear();
    midEnv = highEnv = 0.0;
    midG = highG = 0.0;
    setMeter (0.0f);
}

void AirLift::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double mid = value (pMid) * 0.01;
    const double high = (value (pLink) >= 0.5f ? value (pMid) : value (pHigh)) * 0.01;
    const double trim = dbToGain (value (pTrim));
    const double attack = 1.0 - std::exp (-1.0 / (0.002 * rate)), release = 1.0 - std::exp (-1.0 / (0.08 * rate));
    const double glide = 1.0 - std::exp (-1.0 / (0.005 * rate));
    double most = 0.0;

    if (mid <= 0.0 && high <= 0.0 && midG == 0.0 && highG == 0.0)
    {
        // Both knobs at 0: the sound untouched (the bands keep listening, so a turn of a knob starts from where the sound is).
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < numCh; ++c)
            {
                midBand.run ((double) ch[c][i], c);
                highBand.run ((double) ch[c][i], c);
                ch[c][i] = (float) ((double) ch[c][i] * trim);
            }
        setMeter (0.0f);
        return;
    }

    for (int i = 0; i < n; ++i)
    {
        double bm[maxChannels] {}, bh[maxChannels] {};
        double pm = 0.0, ph = 0.0;
        for (int c = 0; c < numCh; ++c)
        {
            bm[c] = midBand.run ((double) ch[c][i], c);
            bh[c] = highBand.run ((double) ch[c][i], c);
            pm = std::max (pm, std::abs (bm[c]));
            ph = std::max (ph, std::abs (bh[c]));
        }
        midEnv += (pm - midEnv) * (pm > midEnv ? attack : release);
        highEnv += (ph - highEnv) * (ph > highEnv ? attack : release);

        // Both sides lifted together, by how quiet each band is now.
        const double wantMid = mid > 0.0 ? std::pow (10.0, liftFor (20.0 * std::log10 (midEnv + 1.0e-12), 8.0 * mid) * 0.05) - 1.0 : 0.0;
        const double wantHigh = high > 0.0 ? std::pow (10.0, liftFor (20.0 * std::log10 (highEnv + 1.0e-12), 10.0 * high) * 0.05) - 1.0 : 0.0;
        midG += (wantMid - midG) * glide;
        highG += (wantHigh - highG) * glide;
        if (std::abs (midG) < 1.0e-9 && wantMid == 0.0) midG = 0.0;
        if (std::abs (highG) < 1.0e-9 && wantHigh == 0.0) highG = 0.0;
        most = std::max (most, std::max (midG, highG));

        for (int c = 0; c < numCh; ++c)
        {
            // The sheen: an even harmonic of the mid band at the band's own level, only its part above 6 kHz, a fifth of Mid Air's lift.
            const double sheen = sheenBand.run (bm[c] * std::min (std::abs (bm[c]), midEnv) / (midEnv + 1.0e-6), c) * 0.2 * midG;
            ch[c][i] = (float) (((double) ch[c][i] + bm[c] * midG + bh[c] * highG + sheen) * trim);
        }
    }

    setMeter (gainToDb ((float) (1.0 + most)));
}

//==============================================================================
void airLiftChecks (const std::function<void (bool, const std::string&)>& check)
{
    constexpr double rate = 48000.0;
    const int len = 48000;
    const auto run = [&] (AirLift& a, std::vector<float>& v) { a.prepare (rate, 64); for (int s = 0; s < len; s += 64) { float* p[1] { v.data() + s }; a.process (p, 1, 64); } };
    const auto tone = [&] (double amp, double hz) { std::vector<float> v ((size_t) len); for (int i = 0; i < len; ++i) v[(size_t) i] = (float) (amp * std::sin (2 * std::numbers::pi * hz * i / rate)); return v; };
    const auto rms = [&] (const std::vector<float>& v) { double s = 0; for (int i = len / 2; i < len; ++i) s += (double) v[(size_t) i] * v[(size_t) i]; return std::sqrt (s / (len / 2)); };

    {
        AirLift a; a.setParam ("mid", 0.0f); a.setParam ("high", 0.0f);
        auto v = tone (0.3, 5000);
        const auto v0 = v;
        run (a, v);
        check (v == v0, "air: Mid Air and High Air at 0 leave every sample as it came");
    }
    {
        // A quiet 12 kHz tone comes up by most of High Air's 10 dB; a loud one by little; a 200 Hz tone not at all.
        const auto lift = [&] (double amp, double hz) { AirLift a; a.setParam ("mid", 0.0f); a.setParam ("high", 100.0f); auto v = tone (amp, hz); const double b = rms (v); run (a, v); return 20.0 * std::log10 (rms (v) / b); };
        const double quiet = lift (0.003, 12000), loud = lift (0.5, 12000), low = lift (0.003, 200);
        check (quiet > 7.0 && loud < 1.0 && std::abs (low) < 0.1,
               "air: High Air lifts a quiet top a lot and a loud one little, and leaves the lows ("
               + std::to_string (quiet) + ", " + std::to_string (loud) + ", " + std::to_string (low) + " dB)");
    }
}

} // namespace gigrig::fx
