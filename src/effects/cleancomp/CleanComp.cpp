#include "CleanComp.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace gigrig::fx
{

CleanComp::CleanComp()
{
    pThreshold = addParam ("threshold", "Threshold", "dB", -60.0f, 0.0f, -20.0f);
    pCrest     = addParam ("crest", "Peak Crest", "dB", crestLeast, crestMost, 6.0f);
    pKnee      = addParam ("knee", "Soft Knee", "dB", 0.0f, 24.0f, 6.0f);
    pRatio     = addParam ("ratio", "Ratio", ":1", 1.1f, 7.0f, 2.0f);
    pAttack    = addParam ("attack", "Attack", "ms", 0.1f, 100.0f, 10.0f);
    pRelPeak   = addParam ("relpeak", "Release Peak", "ms", 10.0f, 1000.0f, 50.0f);
    pRelRms    = addParam ("relrms", "Release RMS", "ms", 40.0f, 5000.0f, 300.0f);
    pRelax     = addParam ("relax", "Low Freq Relax", "Hz", 25.0f, 500.0f, 80.0f);
    pSlope     = addChoice ("slope", "Slope", { "Off", "3 dB", "6 dB", "12 dB" }, 1);
    pDiff      = addParam ("diff", "Stereo Diff", "%", 0.0f, 100.0f, 50.0f);
    pMakeup    = addParam ("makeup", "Makeup", "dB", -60.0f, 24.0f, 0.0f);
    pDry       = addParam ("dry", "Dry Mix", "dB", -60.0f, 0.0f, -60.0f);      // fully down is off
    pOutput    = addParam ("output", "Output", "dB", -24.0f, 12.0f, 0.0f);
}

double CleanComp::reductionFor (double over, double knee, double ratio) noexcept
{
    const double slope = 1.0 - 1.0 / std::max (1.0, ratio);
    if (knee > 1.0e-6 && 2.0 * std::abs (over) <= knee)
    {
        const double t = over + knee * 0.5;
        return slope * t * t / (2.0 * knee);
    }
    return over > 0.0 ? slope * over : 0.0;
}

void CleanComp::Shelf::set (double rate, double zeroHz, double poleHz) noexcept
{
    const double K = 2.0 * rate;
    const auto warp = [rate] (double hz) { return hz <= 0.0 ? 0.0 : 2.0 * rate * std::tan (std::numbers::pi * std::min (hz, rate * 0.45) / rate); };
    const double wz = warp (zeroHz), wp = warp (poleHz);
    b0 = (K + wz) / (K + wp);
    b1 = (wz - K) / (K + wp);
    a1 = (wp - K) / (K + wp);
}

double CleanComp::Shelf::run (double x, int c) noexcept
{
    const double y = b0 * x + b1 * x1[(size_t) c] - a1 * y1[(size_t) c];
    x1[(size_t) c] = x;
    y1[(size_t) c] = y;
    return y;
}

void CleanComp::HighPass2::set (double rate, double hz) noexcept
{
    const double w = 2.0 * std::numbers::pi * hz / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * 0.70710678);
    const double a0 = 1.0 + alpha;
    b0 = (1.0 + cw) * 0.5 / a0;
    b1 = -(1.0 + cw) / a0;
    b2 = b0;
    a1 = -2.0 * cw / a0;
    a2 = (1.0 - alpha) / a0;
}

double CleanComp::HighPass2::run (double x, int c) noexcept
{
    const double y = b0 * x + z1[(size_t) c];
    z1[(size_t) c] = b1 * x - a1 * y + z2[(size_t) c];
    z2[(size_t) c] = b2 * x - a2 * y;
    return y;
}

void CleanComp::setFilter() noexcept
{
    const float hz = value (pRelax);
    const int slope = (int) std::lround (value (pSlope));
    if (std::abs (hz - filterHz) < 0.05f && slope == filterSlope)
        return;

    filterHz = hz;
    filterSlope = slope;
    const double rate = sampleRate();

    // 3 dB an octave: four shelves, each a whole 6 dB step over one octave, two octaves apart, so the steps average out to a
    // slope of 3 dB an octave below the corner (to 24 dB down, eight octaves under it).
    for (int k = 0; k < 4; ++k)
    {
        const double pole = hz / std::pow (4.0, k);
        pink[(size_t) k].set (rate, pole * 0.5, pole);
    }
    first.set (rate, 0.0, hz);
    second.set (rate, hz);
}

double CleanComp::listen (double x, int c) noexcept
{
    switch (filterSlope)
    {
        case 1:  for (auto& s : pink) x = s.run (x, c); return x;
        case 2:  return first.run (x, c);
        case 3:  return second.run (x, c);
        default: return x;
    }
}

void CleanComp::onPrepare (double, int)
{
    filterHz = -1.0f;
    onReset();
}

void CleanComp::onReset() noexcept
{
    for (auto& s : pink) s.clear();
    first.clear();
    second.clear();
    peakEnv = msFast = rmsEnv = 0.0;
    gr = 0.0;
    setMeter (0.0f);
    setLamp (false);
}

void CleanComp::processChunk (float* const* ch, int numCh, int n) noexcept
{
    setFilter();

    const double rate = sampleRate();
    const auto coef = [rate] (double ms) { return 1.0 - std::exp (-1.0 / (std::max (0.001, ms) * 0.001 * rate)); };

    const double threshold = value (pThreshold), crest = value (pCrest), knee = value (pKnee), ratio = value (pRatio);
    const double attackMs = value (pAttack);
    const double atkPeak = coef (attackMs), atkRms = coef (attackMs * 5.0 + 3.0);
    const double relPeakMs = value (pRelPeak), relRms = coef (value (pRelRms)), relFrozen = coef (value (pRelRms) * 8.0);
    const double window = coef (10.0);
    const double diff = value (pDiff) * 0.01;
    const bool rmsOn = crest > crestLeast + 0.01, peakOn = crest < crestMost - 0.01;
    const double makeup = dbToGain (value (pMakeup)), output = dbToGain (value (pOutput));
    const double dry = value (pDry) <= -59.95f ? 0.0 : (double) dbToGain (value (pDry));
    const int sides = std::min (listened (numCh), 2);        // a chain's side signal, if one rides along, is never listened to

    double most = 0.0;
    bool rmsHasSay = false;

    for (int i = 0; i < n; ++i)
    {
        // What it listens to: both sides through Low Freq Relax, then their sum or the louder, as Stereo Diff says.
        const double l = listen ((double) ch[0][i], 0);
        const double r = sides > 1 ? listen ((double) ch[1][i], 1) : l;
        const double mid = 0.5 * (l + r);
        const double peak = (1.0 - diff) * std::abs (mid) + diff * std::max (std::abs (l), std::abs (r));
        const double energy = (1.0 - diff) * mid * mid + diff * std::max (l * l, r * r);

        // The RMS path: the energy over about 10 ms, its level followed with a slower attack; a sudden pause (the 10 ms
        // level 24 dB under the path's) holds it nearly still, so no gap in the playing lets the noise swell up.
        msFast += (energy - msFast) * window;
        const double rmsNow = std::sqrt (std::max (0.0, msFast));
        const bool pause = rmsNow < rmsEnv * 0.063;
        rmsEnv += (rmsNow - rmsEnv) * (rmsNow > rmsEnv ? atkRms : pause ? relFrozen : relRms);

        // The peak path: the waveform itself. After a short sharp hit (the peak well over the RMS level) it lets go quicker.
        double relPeak = relPeakMs;
        if (peakEnv > rmsEnv * 2.0 && rmsEnv > 1.0e-9)
            relPeak /= std::min (4.0, 1.0 + (20.0 * std::log10 (peakEnv / rmsEnv) - 6.0) / 6.0);
        peakEnv += (peak - peakEnv) * (peak > peakEnv ? atkPeak : coef (relPeak));

        const double grRms = rmsOn && rmsEnv > 1.0e-9 ? reductionFor (20.0 * std::log10 (rmsEnv) - threshold, knee, ratio) : 0.0;
        const double grPeak = peakOn && peakEnv > 1.0e-9 ? reductionFor (20.0 * std::log10 (peakEnv) - (threshold + crest), knee, ratio) : 0.0;
        gr = std::max (grRms, grPeak);
        if (gr > 0.05 && grRms >= grPeak)
            rmsHasSay = true;
        most = std::max (most, gr);

        // Both sides turned down together. No reduction is gain 1 exactly, so the sound passes untouched.
        const double g = gr > 0.0 ? std::pow (10.0, -gr * 0.05) : 1.0;
        for (int c = 0; c < numCh; ++c)
        {
            const double x = (double) ch[c][i];
            ch[c][i] = (float) ((x * g * makeup + x * dry) * output);
        }
    }

    setMeter ((float) -most);
    setLamp (rmsHasSay);
}

//==============================================================================
void cleanCompChecks (const std::function<void (bool, const std::string&)>& check)
{
    constexpr double rate = 48000.0;
    const int len = 96000;

    const auto run = [&] (CleanComp& c, std::vector<float>& l, std::vector<float>& r)
    {
        c.prepare (rate, 64);
        for (int a = 0; a < len; a += 64) { float* p[2] { l.data() + a, r.data() + a }; c.process (p, 2, 64); }
    };
    const auto sine = [&] (double amp, double hz) { std::vector<float> v ((size_t) len); for (int i = 0; i < len; ++i) v[(size_t) i] = (float) (amp * std::sin (2 * std::numbers::pi * hz * i / rate)); return v; };
    const auto rmsOf = [&] (const std::vector<float>& v, int from) { double s = 0; for (int i = from; i < len; ++i) s += (double) v[(size_t) i] * v[(size_t) i]; return std::sqrt (s / (len - from)); };

    // Under Threshold and its knee: every sample exactly as it came.
    {
        CleanComp c;
        auto l = sine (0.01, 440), r = sine (0.008, 660);
        const auto l0 = l, r0 = r;
        run (c, l, r);
        check (l == l0 && r == r0, "clean compressor: with nothing over Threshold it passes every sample exactly as it came");
    }

    // RMS path alone (Peak Crest full right): a steady sine with an RMS level of -10 dB against -20, 2:1, hard knee, turned down 5 dB.
    {
        CleanComp c; c.setParam ("crest", CleanComp::crestMost); c.setParam ("knee", 0.0f); c.setParam ("slope", 0.0f);
        auto l = sine (std::sqrt (2.0) * 0.3162, 1000), r = l;
        const double before = rmsOf (l, len / 2);
        run (c, l, r);
        const double down = 20.0 * std::log10 (before / rmsOf (l, len / 2));
        check (std::abs (down - 5.0) < 0.4, "clean compressor: the RMS path, 10 dB over at 2:1, turns down 5 dB (" + std::to_string (down) + ")");
    }

    // Peak path alone (Peak Crest full left, so at Threshold - 6): a sine peaking at -10 dB against -26, 3:1, turned down about 10.7 dB.
    {
        CleanComp c; c.setParam ("crest", CleanComp::crestLeast); c.setParam ("knee", 0.0f); c.setParam ("ratio", 3.0f); c.setParam ("slope", 0.0f);
        c.setParam ("attack", 0.1f); c.setParam ("relpeak", 1000.0f);         // so the peak path sits on the peaks
        auto l = sine (0.3162, 1000), r = l;
        const double before = rmsOf (l, len / 2);
        run (c, l, r);
        const double down = 20.0 * std::log10 (before / rmsOf (l, len / 2)), want = 16.0 * (1.0 - 1.0 / 3.0);
        check (std::abs (down - want) < 0.8, "clean compressor: the peak path, 16 dB over at 3:1, turns down about 10.7 dB (" + std::to_string (down) + ")");
    }

    // Left and right always together, even with only one side loud.
    {
        CleanComp c; c.setParam ("diff", 100.0f); c.setParam ("threshold", -30.0f);
        auto l = sine (0.5, 200), r = sine (0.05, 3000);
        const auto l0 = l, r0 = r;
        run (c, l, r);
        double apart = 0.0;
        for (int i = len / 2; i < len; ++i)
            if (std::abs (l0[(size_t) i]) > 0.1 && std::abs (r0[(size_t) i]) > 0.01)
                apart = std::max (apart, std::abs ((double) l[(size_t) i] / l0[(size_t) i] - (double) r[(size_t) i] / r0[(size_t) i]));
        check (apart < 1.0e-4, "clean compressor: both sides are turned down by the same gain (the stereo picture stays put)");
    }

    // Dry Mix full and Makeup fully down: the untouched sound (parallel compression's two-channel mixer).
    {
        CleanComp c; c.setParam ("threshold", -40.0f); c.setParam ("dry", 0.0f); c.setParam ("makeup", -60.0f);
        auto l = sine (0.5, 500), r = l;
        const auto l0 = l;
        run (c, l, r);
        double worst = 0.0;
        for (int i = len / 2; i < len; ++i) worst = std::max (worst, (double) std::abs (l[(size_t) i] - l0[(size_t) i]));
        check (worst < 0.002, "clean compressor: Dry Mix at 0 dB with Makeup fully down is the untouched sound");
    }

    // Low Freq Relax at 3 dB an octave: far under the corner, each octave down is heard about 3 dB less (two octaves, about 6).
    {
        const auto heard = [&] (double hz)
        {
            CleanComp c; c.setParam ("relax", 400.0f); c.setParam ("slope", 1.0f); c.setParam ("crest", CleanComp::crestMost);
            c.setParam ("knee", 0.0f); c.setParam ("threshold", -40.0f); c.setParam ("ratio", 2.0f);
            auto l = sine (0.5, hz), r = l;
            const double before = rmsOf (l, len / 2);
            run (c, l, r);
            return 20.0 * std::log10 (before / rmsOf (l, len / 2)) * 2.0;      // at 2:1 the reduction is half of what is over
        };
        const double at = heard (3200.0), a = heard (100.0), b = heard (25.0);
        check (at > a && std::abs ((a - b) - 6.0) < 1.5,
               "clean compressor: Low Freq Relax at 3 dB an octave hears the lows about 6 dB less two octaves further down (" + std::to_string (a - b) + ")");
    }
}

} // namespace gigrig::fx
