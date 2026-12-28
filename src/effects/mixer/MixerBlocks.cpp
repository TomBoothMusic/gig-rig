#include "MixerBlocks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gigrig::fx
{

namespace
{
    constexpr double pi = 3.14159265358979323846;
    double warp (double rate, double hz)    { return std::tan (pi * std::clamp (hz, 5.0, rate * 0.45) / rate); }

    /** "20 Hz" on a low cut and "20 kHz" on a high cut mean off: at the ends of their knobs
        the cuts move right out of what can be heard. */
    double lowCutHz (double knob)           { return knob * std::clamp (0.25 + 0.075 * (knob - 20.0), 0.25, 1.0); }
    double highCutHz (double knob)          { return knob * (1.0 + std::max (0.0, (knob - 18000.0) / 2000.0)); }

    double coeffFor (double seconds, double rate) noexcept
    {
        return 1.0 - std::exp (-1.0 / std::max (1.0, seconds * rate));
    }
}

void MixSvf::highPass (double rate, double hz, double q) noexcept
{
    const double k = 1.0 / q;
    set (warp (rate, hz), k);
    m0 = 1.0; m1 = -k; m2 = -1.0;
}

void MixSvf::lowPass (double rate, double hz, double q) noexcept
{
    set (warp (rate, hz), 1.0 / q);
    m0 = 0.0; m1 = 0.0; m2 = 1.0;
}

void MixSvf::bandPass (double rate, double hz, double q) noexcept
{
    const double k = 1.0 / q;
    set (warp (rate, hz), k);
    m0 = 0.0; m1 = k; m2 = 0.0;
}

void MixSvf::bell (double rate, double hz, double q, double db) noexcept
{
    const double a = std::pow (10.0, db / 40.0);
    const double k = 1.0 / (q * a);
    set (warp (rate, hz), k);
    m0 = 1.0; m1 = k * (a * a - 1.0); m2 = 0.0;
}

void MixSvf::lowShelf (double rate, double hz, double db) noexcept
{
    const double a = std::pow (10.0, db / 40.0);
    const double k = 1.0 / 0.7071;
    set (warp (rate, hz) / std::sqrt (a), k);
    m0 = 1.0; m1 = k * (a - 1.0); m2 = a * a - 1.0;
}

void MixSvf::highShelf (double rate, double hz, double db) noexcept
{
    const double a = std::pow (10.0, db / 40.0);
    const double k = 1.0 / 0.7071;
    set (warp (rate, hz) * std::sqrt (a), k);
    m0 = a * a; m1 = k * (1.0 - a) * a; m2 = 1.0 - a * a;
}

//==============================================================================
MixEq::MixEq()
{
    // Ids never change: they are saved in the mixer's presets.
    pLowCut  = addParam ("lowcut",  "HPF",           "Hz", 20.0f, 400.0f, 20.0f);
    // Since 28 Nov 2026 every band can go anywhere from 20 Hz to 20 kHz, so a point on the EQ curve
    // can be dragged to wherever it is needed, as on the CQ12T and the Wing. Only the ranges grew:
    // every value saved before means what it did.
    pLsf     = addParam ("lsf",     "LS Freq",       "Hz", 20.0f, 2000.0f, 100.0f);
    pLsg     = addParam ("lsg",     "LS Gain",       "dB", -15.0f, 15.0f, 0.0f);

    static const struct { const char* f; const char* g; const char* q; const char* name; float lo, hi, def; } bands[4] {
        { "b1f", "b1g", "b1q", "B1", 20.0f, 20000.0f, 250.0f },
        { "b2f", "b2g", "b2q", "B2", 20.0f, 20000.0f, 800.0f },
        { "b3f", "b3g", "b3q", "B3", 20.0f, 20000.0f, 2500.0f },
        { "b4f", "b4g", "b4q", "B4", 20.0f, 20000.0f, 6000.0f } };

    for (int b = 0; b < 4; ++b)
    {
        const auto& band = bands[b];
        pF[(size_t) b] = addParam (band.f, std::string (band.name) + " Freq",   "Hz", band.lo, band.hi, band.def);
        pG[(size_t) b] = addParam (band.g, std::string (band.name) + " Gain",  "dB", -15.0f, 15.0f, 0.0f);
        pQ[(size_t) b] = addParam (band.q, std::string (band.name) + " Q", "", 0.3f, 10.0f, 1.0f);
    }

    pHsf     = addParam ("hsf",     "HS Freq",      "Hz", 500.0f, 20000.0f, 8000.0f);
    pHsg     = addParam ("hsg",     "HS Gain",       "dB", -15.0f, 15.0f, 0.0f);
    pHighCut = addParam ("highcut", "LPF",           "Hz", 2000.0f, 20000.0f, 20000.0f);

    // Two more bells (Tom, 7 Dec 2026: the notch filters went, so the EQ needs the bands to do their job).
    // Added after every older setting, and flat until moved, so every file saved before sounds as it did.
    static const struct { const char* f; const char* g; const char* q; const char* name; float def; } more[numBells - 4] {
        { "b5f", "b5g", "b5q", "B5", 500.0f },
        { "b6f", "b6g", "b6q", "B6", 4000.0f } };

    for (int b = 4; b < numBells; ++b)
    {
        const auto& band = more[b - 4];
        pF[(size_t) b] = addParam (band.f, std::string (band.name) + " Freq",   "Hz", 20.0f, 20000.0f, band.def);
        pG[(size_t) b] = addParam (band.g, std::string (band.name) + " Gain",  "dB", -15.0f, 15.0f, 0.0f);
        pQ[(size_t) b] = addParam (band.q, std::string (band.name) + " Q", "", 0.3f, 10.0f, 1.0f);
    }

    // Dynamic bands (18 Dec 2026, Tom's wanted-later list): Thresh, Range, Att, Rel and Ratio for each bell (Tom: per band).
    // Added after every older setting; Range starts at 0, which is the plain bell, so every file saved before (which has
    // none of these) sounds exactly as it did.
    for (int b = 0; b < numBells; ++b)
    {
        const auto name = "B" + std::to_string (b + 1);
        const auto id = "b" + std::to_string (b + 1);
        const auto i = (size_t) b;
        pThr[i]     = addParam (id + "thr", name + " Thresh", "dB", -60.0f, 0.0f, -24.0f);
        pRange[i]   = addParam (id + "rng", name + " Range",  "dB", -15.0f, 15.0f, 0.0f);
        pAttack[i]  = addParam (id + "atk", name + " Att",    "ms", 0.5f, 100.0f, 5.0f);
        pRelease[i] = addParam (id + "rel", name + " Rel",    "ms", 10.0f, 1000.0f, 120.0f);
        pRatio[i]   = addParam (id + "rat", name + " Ratio",  ":1", 1.2f, 10.0f, 3.0f);
    }
}

void MixEq::onPrepare (double, int)     { onReset(); }

void MixEq::onReset() noexcept
{
    lowCut.clear(); lowShelf.clear(); highShelf.clear(); highCut.clear();
    for (auto& b : bell) b.clear();
    for (auto& e : ear) e.clear();
    env = {};
    listening = {};
    for (auto& m : moved) m.store (0.0f, std::memory_order_relaxed);
}

void MixEq::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();

    // ---- the dynamic bells: each one that has a Range listens to its own band of what comes in ----
    // A bell with Range at 0 does none of this, and its coefficients are the plain bell's: the EQ is then the one it
    // always was, sample for sample (a check). One that has just stopped listening is set back to its plain bell here.
    bool anyDynamic = false;
    std::array<double, numBells> offset {};

    for (int b = 0; b < numBells; ++b)
    {
        const auto i = (size_t) b;
        const double range = value (pRange[i]);
        const bool dynamic = range != 0.0;

        if (! dynamic)
        {
            if (listening[i])
            {
                listening[i] = false;
                env[i] = 0.0;
                ear[i].clear();
                moved[i].store (0.0f, std::memory_order_relaxed);
                anyDynamic = true;      // (sets the plain bell again below)
            }
            continue;
        }

        if (! listening[i])
        {
            listening[i] = true;
            ear[i].clear();
            env[i] = 0.0;
        }

        anyDynamic = true;
        ear[i].bandPass (rate, value (pF[i]), std::max (0.5, (double) value (pQ[i])));

        const double attack  = 1.0 - std::exp (-1.0 / std::max (1.0, value (pAttack[i])  * 0.001 * rate));
        const double release = 1.0 - std::exp (-1.0 / std::max (1.0, value (pRelease[i]) * 0.001 * rate));
        const bool both = listened (numCh) > 1;      // a carried side signal is not listened to (Effect.h, SideRule)
        const float half = both ? 0.5f : 1.0f;
        double e = env[i];

        for (int s = 0; s < n; ++s)
        {
            float x = ch[0][s];
            if (both) x = (x + ch[1][s]) * half;
            const double level = std::abs ((double) ear[i].run (x, 0));
            e += (level - e) * (level > e ? attack : release);
        }

        if (e < 1.0e-12) e = 0.0;
        env[i] = e;

        // How far over Thresh, times (1 - 1/Ratio), never further than Range. A level, so sqrt(2) up for a sine's peak.
        const double levelDb = 20.0 * std::log10 (std::max (e * 1.4142, 1.0e-9));
        const double over = levelDb - value (pThr[i]);
        const double slope = 1.0 - 1.0 / std::max (1.01, (double) value (pRatio[i]));
        const double amount = std::clamp (over * slope, 0.0, std::abs (range));
        offset[i] = range < 0.0 ? -amount : amount;
        moved[i].store ((float) offset[i], std::memory_order_relaxed);
    }

    if (anyChanged() || anyDynamic)
    {
        lowCut.highPass (rate, lowCutHz (value (pLowCut)), 0.7071);
        lowShelf.lowShelf (rate, value (pLsf), value (pLsg));
        for (int b = 0; b < numBells; ++b)
            bell[(size_t) b].bell (rate, value (pF[(size_t) b]), value (pQ[(size_t) b]), std::clamp (value (pG[(size_t) b]) + offset[(size_t) b], -30.0, 30.0));
        highShelf.highShelf (rate, value (pHsf), value (pHsg));
        highCut.lowPass (rate, highCutHz (value (pHighCut)), 0.7071);
    }

    // A band at 0 dB is left out of the work (28 Dec 2026, the review's look at the W1: nineteen of these EQs run in a
    // duo's act, ten filters each, and most of their bands sit at 0 dB). Such a band gives back every sample exactly as it
    // came (MixSvf::passes), so the sound is the same to the last bit with it or without it; only the work goes. Its memory
    // is emptied while it rests, so when its Gain next moves it starts from silence and never from old sound.
    // The two cuts always run: at 20 Hz and 20 kHz they are as good as off, but not exactly nothing. So does a dynamic
    // bell, even while it is still: it is about to move, and it moves as it always did only if it has been listening.
    std::array<MixSvf*, numBells + 4> work {};
    int used = 0;
    const auto take = [&work, &used] (MixSvf& f, bool always)
    {
        if (! always && f.passes())     f.clear();
        else                            work[(size_t) used++] = &f;
    };

    take (lowCut, true);
    take (lowShelf, false);
    for (int b = 0; b < numBells; ++b)
        take (bell[(size_t) b], listening[(size_t) b]);
    take (highShelf, false);
    take (highCut, true);

    for (int c = 0; c < numCh; ++c)
        for (int i = 0; i < n; ++i)
        {
            float x = ch[c][i];
            for (int k = 0; k < used; ++k)
                x = work[(size_t) k]->run (x, c);
            ch[c][i] = x;
        }
}

//==============================================================================
MixComp::MixComp()
{
    pThreshold = addParam ("threshold", "Thresh",    "dB", -60.0f, 0.0f, -18.0f);
    {
        // The original's Compression knob: 1 to 20, and a last stretch that runs on up to infinity to 1 at the end.
        // Up to 20 the value is the ratio, as it always was (saved mixes hold it); 21 is infinity.
        ParamInfo p;
        p.id = "ratio"; p.label = "Ratio"; p.unit = ":1";
        p.min = 1.0f; p.max = 21.0f; p.def = 3.0f;
        p.say = [] (float v) -> std::string
        {
            if (v >= 20.995f)
                return "\xe2\x88\x9e :1";

            char text[32];
            if (v > 20.0f)      std::snprintf (text, sizeof (text), "%.0f :1", 20.0 / (21.0 - (double) v));
            else                std::snprintf (text, sizeof (text), "%.1f :1", (double) v);
            return text;
        };
        pRatio = addParam (std::move (p));
    }
    pAttack    = addParam ("attack",    "Attack",    "ms", 0.1f, 100.0f, 10.0f);
    pRelease   = addParam ("release",   "Release",   "ms", 20.0f, 1000.0f, 150.0f);
    pKnee      = addParam ("knee",      "Knee", "dB", 0.0f, 12.0f, 6.0f);
    pMakeup    = addParam ("makeup",    "Makeup", "dB", -20.0f, 24.0f, 0.0f);      // the original's Output Gain goes 20 dB down too (0 to 24 until 28 Dec 2026)
    pListenCut = addListenCut();
    pAuto      = addToggle ("auto", "Auto", true);     // the original's own timing; off = Attack and Release by hand (the compressor of before)
}

namespace
{
    /** How much of what is over the threshold is taken off, for a place of the Compression knob: 1 - 1 / ratio up
        to 20, then straight on to all of it (infinity to 1) at 21. */
    double slopeFor (double knob) noexcept
    {
        return knob <= 20.0 ? 1.0 - 1.0 / std::max (1.0, knob) : std::min (1.0, 1.0 - (21.0 - knob) / 20.0);
    }
}

void MixComp::onPrepare (double, int)   { onReset(); }

void MixComp::onReset() noexcept
{
    listen.clear();
    env = 0.0;
    gr = 0.0;
    ms = 0.0;
    blend = -1.0;
    dc = {};
    setMeter (0.0f);
}

/** Auto off: the compressor as it was before 28 Dec 2026, line for line (a check holds it to the last sample). */
void MixComp::runManual (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double threshold = value (pThreshold);
    const double ratio = value (pRatio);
    const double slope = slopeFor (ratio);
    const double knee = value (pKnee);
    const double attackC = coeffFor (value (pAttack) * 0.001, rate);
    const double releaseC = coeffFor (value (pRelease) * 0.001, rate);
    const double ripple = coeffFor (0.002, rate);       // the detector's own smoothing, so bass notes do not wobble the gain
    const double makeup = value (pMakeup);
    double deepest = 0.0;

    for (int i = 0; i < n; ++i)
    {
        double level = 0.0;
        if (key != nullptr)
            level = std::abs (listen.run (key[i], 0));
        else
            for (int c = 0; c < listened (numCh); ++c)      // a carried side signal is not listened to (Effect.h, SideRule)
                level = std::max (level, (double) std::abs (listen.run (ch[c][i], c)));

        env = level > env ? level : env + ripple * (level - env);
        const double levelDb = env > 1.0e-9 ? 20.0 * std::log10 (env) : -180.0;

        const double over = levelDb - threshold;
        double target = 0.0;
        if (knee <= 0.01 || over >= knee * 0.5)     target = std::max (0.0, over) * slope;
        else if (over > -knee * 0.5)                target = slope * (over + knee * 0.5) * (over + knee * 0.5) / (2.0 * knee);

        gr += (target > gr ? attackC : releaseC) * (target - gr);
        if (gr < 1.0e-9) gr = 0.0;
        deepest = std::max (deepest, gr);

        const float g = dbToGain ((float) (makeup - gr));
        for (int c = 0; c < numCh; ++c)
            ch[c][i] *= g;
    }

    setMeter ((float) -deepest);
}

void MixComp::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const bool wantAuto = value (pAuto) >= 0.5f;

    if (anyChanged())
        listen.set (rate, value (pListenCut));

    if (blend < 0.0)
        blend = wantAuto ? 1.0 : 0.0;

    if (blend == 0.0 && ! wantAuto)
    {
        runManual (ch, numCh, n);

        if (key != nullptr)
            key += n;
        return;
    }

    // The switch has just been moved: the side coming in starts from where the other one is, so nothing jumps,
    // and the two fade over in 20 ms.
    if (blend == 0.0)                           ms = 0.5 * env * env;
    if (blend == 1.0 && ! wantAuto)             env = std::sqrt (2.0 * ms);
    const bool both = blend != (wantAuto ? 1.0 : 0.0);
    const double blendStep = (wantAuto ? 1.0 : -1.0) / std::max (1.0, 0.020 * rate);

    const double threshold = value (pThreshold);
    const double ratio = value (pRatio);
    const double slope = slopeFor (ratio);
    const double knee = value (pKnee);
    const double makeup = value (pMakeup);
    const double makeupGain = dbToGain ((float) makeup);
    const double rmsC = coeffFor (rmsSeconds, rate);
    const double quiet = std::pow (10.0, (threshold - 0.5 * knee) * 0.1);      // a mean square under this is under the knee: nothing to work out
    const double dcC = coeffFor (0.03, rate);

    // Manual's side, only while the two fade over.
    const double attackC = coeffFor (value (pAttack) * 0.001, rate);
    const double releaseC = coeffFor (value (pRelease) * 0.001, rate);
    const double ripple = coeffFor (0.002, rate);
    double deepest = 0.0;

    for (int i = 0; i < n; ++i)
    {
        double sq = 0.0, level = 0.0;
        if (key != nullptr)
        {
            level = std::abs (listen.run (key[i], 0));
            sq = level * level;
        }
        else
            for (int c = 0; c < listened (numCh); ++c)      // a carried side signal is not listened to (Effect.h, SideRule)
            {
                const double s = std::abs (listen.run (ch[c][i], c));
                level = std::max (level, s);
                sq = std::max (sq, s * s);
            }

        // The original's detector: the mean of the square. That one filter is its whole timing.
        ms += rmsC * (sq - ms);

        double grAuto = 0.0;
        if (ms > quiet)
        {
            const double over = 10.0 * std::log10 (ms) - threshold;
            if (knee <= 0.01 || over >= knee * 0.5)     grAuto = std::max (0.0, over) * slope;
            else if (over > -knee * 0.5)                grAuto = slope * (over + knee * 0.5) * (over + knee * 0.5) / (2.0 * knee);
        }

        double now = grAuto;

        if (both)
        {
            env = level > env ? level : env + ripple * (level - env);
            const double over = (env > 1.0e-9 ? 20.0 * std::log10 (env) : -180.0) - threshold;
            double target = 0.0;
            if (knee <= 0.01 || over >= knee * 0.5)     target = std::max (0.0, over) * slope;
            else if (over > -knee * 0.5)                target = slope * (over + knee * 0.5) * (over + knee * 0.5) / (2.0 * knee);
            gr += (target > gr ? attackC : releaseC) * (target - gr);
            if (gr < 1.0e-9) gr = 0.0;

            blend = std::clamp (blend + blendStep, 0.0, 1.0);
            now = blend * grAuto + (1.0 - blend) * gr;
        }
        else
            gr = grAuto;        // so Manual starts from here if the switch is moved

        deepest = std::max (deepest, now);
        const double g = now > 0.0 ? (double) dbToGain ((float) (makeup - now)) : makeupGain;

        if (key != nullptr)
        {
            // Keyed, the mixer hands it a row of ones to read the gain from: no sound passes, so no colour.
            for (int c = 0; c < numCh; ++c)
                ch[c][i] = (float) (ch[c][i] * g);
            continue;
        }

        for (int c = 0; c < numCh; ++c)
        {
            // The VCA: a trace of second harmonic, and what that adds that is no sound taken out again.
            const double y = ch[c][i] * g;
            const double d = vcaSecond * y * y;
            dc[(size_t) c] += dcC * (d - dc[(size_t) c]);
            ch[c][i] = (float) (y + blend * (d - dc[(size_t) c]));
        }
    }

    if (key != nullptr)
        key += n;

    setMeter ((float) -deepest);
}

//==============================================================================
Notches::Notches()
{
    static const float starts[count] { 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f };

    for (int k = 0; k < count; ++k)
    {
        const auto number = std::to_string (k + 1);
        pF[(size_t) k]   = addParam ("n" + number + "f", "N" + number + " Freq", "Hz", 40.0f, 12000.0f, starts[k]);
        pCut[(size_t) k] = addParam ("n" + number + "g", "N" + number + " Cut",        "dB", -24.0f, 0.0f, 0.0f);
    }

    pWidth = addParam ("width", "Q", "", 2.0f, 30.0f, 10.0f);
}

void Notches::onPrepare (double, int)   { onReset(); }

void Notches::onReset() noexcept
{
    for (auto& f : notch) f.clear();
}

void Notches::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
        for (int k = 0; k < count; ++k)
            notch[(size_t) k].bell (sampleRate(), value (pF[(size_t) k]), value (pWidth), value (pCut[(size_t) k]));

    // A notch with no cut is left out of the work, as a flat band of the EQ is (MixEq::processChunk, 28 Dec 2026): it
    // gives back every sample exactly as it came, so nothing that is heard changes. All six at 0 dB is how they start.
    std::array<MixSvf*, count> work {};
    int used = 0;
    for (auto& f : notch)
    {
        if (f.passes())     f.clear();
        else                work[(size_t) used++] = &f;
    }

    if (used == 0)
        return;

    for (int c = 0; c < numCh; ++c)
        for (int i = 0; i < n; ++i)
        {
            float x = ch[c][i];
            for (int k = 0; k < used; ++k)
                x = work[(size_t) k]->run (x, c);
            ch[c][i] = x;
        }
}

//==============================================================================
Limiter::Limiter()
{
    pCeiling = addParam ("ceiling", "Ceiling", "dB", -24.0f, 0.0f, -1.0f);
    pRelease = addParam ("release", "Release", "ms", 20.0f, 1000.0f, 120.0f);
}

void Limiter::onPrepare (double, int)   { onReset(); }

void Limiter::onReset() noexcept
{
    gain = 1.0;
    setMeter (0.0f);
}

void Limiter::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double ceiling = dbToGain (value (pCeiling));
    const double releaseC = coeffFor (value (pRelease) * 0.001, sampleRate());
    double lowest = 1.0;

    for (int i = 0; i < n; ++i)
    {
        double peak = 0.0;
        for (int c = 0; c < numCh; ++c)
            peak = std::max (peak, (double) std::abs (ch[c][i]));

        // Letting go is gradual; turning down is at once, so not one sample gets past the ceiling.
        gain += releaseC * (1.0 - gain);
        if (peak * gain > ceiling)
            gain = ceiling / peak;

        lowest = std::min (lowest, gain);

        for (int c = 0; c < numCh; ++c)
            ch[c][i] = (float) (ch[c][i] * gain);
    }

    setMeter (gainToDb ((float) lowest));
}

//==============================================================================
LineDelay::LineDelay()
{
    pMs = addParam ("ms", "Delay", "ms", 0.0f, (float) maxMs, 0.0f, 0.0f);      // fades on its own
}

int LineDelay::latencySamples() const noexcept
{
    return (int) std::lround ((double) getParam (pMs) * 0.001 * sampleRate());
}

void LineDelay::onPrepare (double rate, int)
{
    size = (int) (rate * (maxMs + 20.0) * 0.001) + 8;
    for (auto& l : line)
        l.assign ((size_t) size, 0.0f);
    fadeStep = (float) (1.0 / std::max (1.0, 0.020 * rate));
    primed = false;
    onReset();
}

void LineDelay::onReset() noexcept
{
    for (auto& l : line)
        std::fill (l.begin(), l.end(), 0.0f);
    writeAt = 0;
    fading = false;
    fade = 0.0f;
    delayNow = delayNext = std::clamp ((int) std::lround ((double) value (pMs) * 0.001 * sampleRate()), 0, std::max (0, size - 1));
    primed = true;
}

void LineDelay::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const int target = std::clamp ((int) std::lround ((double) value (pMs) * 0.001 * sampleRate()), 0, size - 1);

    if (! fading && target != delayNow)
    {
        delayNext = target;
        fading = true;
        fade = 0.0f;
    }

    for (int i = 0; i < n; ++i)
    {
        int a = writeAt - delayNow;     if (a < 0) a += size;
        int b = writeAt - delayNext;    if (b < 0) b += size;

        for (int c = 0; c < numCh; ++c)
        {
            auto& l = line[(size_t) c];
            l[(size_t) writeAt] = ch[c][i];
            const float old = l[(size_t) a];
            ch[c][i] = fading ? old + (l[(size_t) b] - old) * fade : old;
        }

        if (fading)
        {
            fade += fadeStep;
            if (fade >= 1.0f)
            {
                delayNow = delayNext;
                fading = false;
            }
        }

        if (++writeAt >= size)
            writeAt = 0;
    }
}

//==============================================================================
WetFilter::WetFilter()
{
    pLowCut  = addParam ("lowcut",  "HPF",      "Hz", 20.0f, 1000.0f, 20.0f);
    pHighCut = addParam ("highcut", "LPF",      "Hz", 1000.0f, 20000.0f, 20000.0f);
}

void WetFilter::onPrepare (double, int) { onReset(); }

void WetFilter::onReset() noexcept
{
    lowCut.clear();
    highCut.clear();
}

void WetFilter::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
    {
        lowCut.highPass (sampleRate(), lowCutHz (value (pLowCut)), 0.7071);
        highCut.lowPass (sampleRate(), highCutHz (value (pHighCut)), 0.7071);
    }

    for (int c = 0; c < numCh; ++c)
        for (int i = 0; i < n; ++i)
            ch[c][i] = highCut.run (lowCut.run (ch[c][i], c), c);
}

} // namespace gigrig::fx
