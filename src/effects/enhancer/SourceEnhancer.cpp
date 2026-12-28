#include "SourceEnhancer.h"
#include "../EffectChecks.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>

namespace gigrig::fx
{

namespace
{
    double coeffFor (double seconds, double rate) noexcept
    {
        return 1.0 - std::exp (-1.0 / std::max (1.0, seconds * rate));
    }

    // The specification's time constants (RMS: attack and release; Peak: release, with a fixed 20 ms attack).
    constexpr double rmsSeconds[]  { 0.05, 0.1, 0.2, 0.75, 1.5, 3.0 };
    constexpr double peakRelease[] { 0.02, 0.2, 1.0, 2.0, 5.0, 30.0 };
    constexpr double peakAttack = 0.02;
    constexpr double kneeDb = 6.0;
    constexpr double dbuAtFullScale = 24.0;     // 0 dBFS = +24 dBu: how Threshold is shown (an assumption: see the header)

    std::string sayDbu (float dbfs)
    {
        char text[24];
        const double dbu = std::round ((double) dbfs + dbuAtFullScale);
        std::snprintf (text, sizeof (text), dbu > 0.0 ? "+%.0f dBu" : "%.0f dBu", dbu);
        return text;
    }

    std::string sayDepth (float db)
    {
        char text[24];
        std::snprintf (text, sizeof (text), db < 0.05f ? "0 dB" : "-%.1f dB", (double) db);
        return text;
    }
}

SourceEnhancer::SourceEnhancer()
{
    {
        // The unit's knob runs -18 to +12 dBu. Kept in dBFS (saved acts hold it so): -42 to -12 dBFS.
        ParamInfo p;
        p.id = "threshold"; p.label = "Threshold"; p.unit = "dB";
        p.min = (float) (-18.0 - dbuAtFullScale); p.max = (float) (12.0 - dbuAtFullScale); p.def = -38.0f;
        p.say = sayDbu;
        pThreshold = addParam (std::move (p));
    }
    {
        ParamInfo p;
        p.id = "depth"; p.label = "Depth"; p.unit = "dB";
        p.min = 0.0f; p.max = 20.0f; p.def = 8.0f;
        p.say = sayDepth;
        pDepth = addParam (std::move (p));
    }
    pTime   = addChoice ("time", "Time Constant", { "A (fast)", "B", "C", "D", "E", "F (slow)" }, 2);
    pMode   = addChoice ("mode", "RMS / Peak", { "RMS", "Peak" }, 0);
    pListen = addToggle ("listen", "SC Filter", false);       // ours, not the unit's: on the strip under the face
}

void SourceEnhancer::onPrepare (double, int)    { onReset(); }

void SourceEnhancer::onReset() noexcept
{
    hp = lp = power = peak = 0.0;
    reduction = 0.0;
    setMeter (0.0f);
    setLamp (false);
}

void SourceEnhancer::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double thresholdDb = value (pThreshold), depth = value (pDepth);
    const bool usePeak = value (pMode) >= 0.5f, filtered = value (pListen) >= 0.5f;
    const int time = std::clamp ((int) std::lround (value (pTime)), 0, 5);
    const double hpC = coeffFor (1.0 / (6.283185307179586 * 150.0), rate), lpC = coeffFor (1.0 / (6.283185307179586 * 5000.0), rate);
    const double rmsC = coeffFor (rmsSeconds[time], rate);
    const double riseC = coeffFor (peakAttack, rate), fallC = coeffFor (peakRelease[time], rate);
    const int ears = listened (numCh);       // a carried side signal is not listened to (Effect.h, SideRule)
    double level = 0.0;

    for (int i = 0; i < n; ++i)
    {
        double x = 0.0;
        for (int c = 0; c < ears; ++c)
            x += (double) ch[c][i];
        x /= (double) std::max (1, ears);

        // Ours (SC Filter): under 150 Hz and over 5 kHz count for less, so a kick drum or a cymbal by the
        // microphone opens it less than a voice does. The filters always run, so switching it makes no jump.
        hp += hpC * (x - hp);
        lp += lpC * ((x - hp) - lp);
        const double heard = filtered ? lp : x;

        // The detector, with the Time Constant as its own time: RMS averages the power over it, up and down alike;
        // Peak rises in 20 ms and falls at the chosen pace.
        power += rmsC * (heard * heard - power);
        const double mag = std::abs (heard);
        peak += (mag > peak ? riseC : fallC) * (mag - peak);

        level = usePeak ? peak : std::sqrt (std::max (power, 0.0)) * 1.41421356;      // a steady note reads the same both ways
        const double under = thresholdDb - (level > 1.0e-9 ? 20.0 * std::log10 (level) : -180.0);

        double target = 0.0;
        if (under >= kneeDb * 0.5)          target = under;
        else if (under > -kneeDb * 0.5)     target = (under + kneeDb * 0.5) * (under + kneeDb * 0.5) / (2.0 * kneeDb);
        reduction = std::min (target, depth);       // the detector's time is the whole timing, as on the unit

        const float g = (float) std::pow (10.0, -reduction * 0.05);

        for (int c = 0; c < numCh; ++c)
            ch[c][i] *= g;
    }

    setMeter ((float) -reduction);
    setLamp (level > 1.0e-9 && 20.0 * std::log10 (level) >= thresholdDb);
}

//==============================================================================
void sourceEnhancerChecks (const Check& check)
{
    using namespace test;
    constexpr double rate = 96000.0;
    constexpr int block = 64;

    const auto changeDb = [&] (Effect& fx, double inDb, double hz = 440.0)
    {
        fx.reset();
        const auto x = sine (hz, 2.0, std::pow (10.0, inDb / 20.0), rate);
        const size_t from = (size_t) (1.5 * rate);
        return 20.0 * std::log10 (std::max (rms (run (fx, x), from), 1.0e-12) / rms (x, from));
    };

    // How far down, block by block, and the Active lamp at the end.
    struct Track { std::vector<double> down; bool lit = false; };
    const auto track = [&] (Effect& fx, std::vector<float> x)
    {
        Track t;
        for (size_t i = 0; i < x.size(); i += (size_t) block)
        {
            float* p = x.data() + i;
            fx.process (&p, 1, (int) std::min<size_t> ((size_t) block, x.size() - i));
            t.down.push_back (-(double) fx.meterValue());
        }
        t.lit = fx.lampLit();
        return t;
    };
    const auto secondsTo = [&] (const std::vector<double>& down, size_t fromBlock, double db)
    {
        for (size_t b = fromBlock; b < down.size(); ++b)
            if (down[b] > db)
                return (double) ((b - fromBlock) * block) / rate;
        return -1.0;
    };

    auto fx = makeEffect ("enhancer");
    fx->prepare (rate, block);
    fx->setParam ("time", 0.0f);

    const double voice = changeDb (*fx, -20.0);
    check (std::abs (voice) < 0.1 && fx->meterValue() > -0.1f && fx->lampLit(),
           "enhancer: a voice over the threshold passes untouched with the Active lamp lit (" + num (voice, 2) + " dB)");

    const double spill = changeDb (*fx, -60.0);
    check (std::abs (spill + 8.0) < 0.5 && ! fx->lampLit(),
           "enhancer: spill well under the threshold is turned down by the Depth and no further, the Active lamp dark (" + num (spill, 1) + " dB with Depth at 8)");

    const double edge = changeDb (*fx, -41.0);
    check (edge < -1.0 && edge > -6.0, "enhancer: just under the threshold it eases down, it does not snap shut (" + num (edge, 1) + " dB at 3 dB under)");

    fx->setParam ("depth", 0.0f);
    const double none = changeDb (*fx, -60.0);
    check (std::abs (none) < 0.1, "enhancer: with Depth at 0 it does nothing (" + num (none, 2) + " dB)");
    fx->setParam ("depth", 8.0f);

    // The unit's scales: Threshold -18 to +12 dBu (0 dBFS = +24 dBu), Depth 0 to -20 dB.
    {
        const auto& ps = fx->params();
        const auto& t = ps[(size_t) fx->paramIndex ("threshold")];
        const auto& d = ps[(size_t) fx->paramIndex ("depth")];
        check (t.format (t.min) == "-18 dBu" && t.format (t.max) == "+12 dBu" && t.format (-27.0f) == "-3 dBu" && d.format (d.max) == "-20.0 dB" && d.format (0.0f) == "0 dB",
               "enhancer: Threshold reads -18 to +12 dBu and Depth 0 to -20 dB, as the unit's panel prints them (" + t.format (t.min) + " to " + t.format (t.max) + ", " + d.format (d.max) + ")");
    }

    // The Time Constant is the detector's own time, as the specification gives it. A steady -20 dB note 6 dB over a
    // -26 dB threshold, then silence: the turn-down passes 1 dB once the detector has fallen 6.46 dB, which is
    // 1.49 time constants for RMS (power falls 4.34 dB in one) and 0.74 for Peak (the level falls 8.69 dB in one; at A the
    // detector's 20 ms fall rides it a few dB under the note's top, so it starts sooner).
    fx->setParam ("threshold", -26.0f);
    const auto closeAfter = [&] (int time, bool usePeak)
    {
        fx->setParam ("time", (float) time);
        fx->setParam ("mode", usePeak ? 1.0f : 0.0f);
        fx->reset();
        const double settle = 0.5 + 6.0 * (usePeak ? 0.02 : rmsSeconds[time]);      // long enough for the detector to settle
        auto x = sine (440.0, settle, 0.1, rate);
        const size_t stop = x.size() / (size_t) block;
        x.resize (x.size() + (size_t) (5.0 * rate), 0.0f);
        const auto t = track (*fx, x);
        return secondsTo (t.down, stop, 1.0);
    };
    const double rmsA = closeAfter (0, false), rmsD = closeAfter (3, false), peakA = closeAfter (0, true), peakC = closeAfter (2, true), peakE = closeAfter (4, true);
    const auto near = [] (double got, double want) { return got > 0.0 && std::abs (got - want) < want * 0.15; };
    check (near (rmsA, 1.49 * 0.05) && near (rmsD, 1.49 * 0.75) && peakA > 0.0 && peakA < 0.02 && near (peakC, 0.74 * 1.0) && near (peakE, 0.74 * 5.0),
           "enhancer: the Time Constant is the specification's: after a phrase it starts to turn down at RMS A in " + num (rmsA * 1000.0, 0) + " ms (75 wanted), RMS D in "
           + num (rmsD, 2) + " s (1.12), Peak A in " + num (peakA * 1000.0, 1) + " ms (under 20: at 20 ms each way the detector rides under the note's top), Peak C in "
           + num (peakC, 2) + " s (0.74), Peak E in " + num (peakE, 2) + " s (3.7)");

    // Coming back: RMS averages up as slowly as down, so a slow setting fades a phrase in (the manual's warning);
    // Peak always rises in 20 ms.
    const auto downAfterStart = [&] (int time, bool usePeak, double seconds)
    {
        fx->setParam ("time", (float) time);
        fx->setParam ("mode", usePeak ? 1.0f : 0.0f);
        fx->reset();
        std::vector<float> x ((size_t) rate, 0.0f);
        const auto word = sine (440.0, seconds, 0.1, rate);
        x.insert (x.end(), word.begin(), word.end());
        return track (*fx, x).down.back();
    };
    const double rmsFastIn = downAfterStart (0, false, 0.06), rmsSlowIn = downAfterStart (5, false, 0.2), peakSlowIn = downAfterStart (5, true, 0.06);
    check (rmsFastIn < 0.5 && rmsSlowIn > 3.0 && peakSlowIn < 0.5,
           "enhancer: a phrase opens it within 60 ms at RMS A (" + num (rmsFastIn, 1) + " dB down), is still " + num (rmsSlowIn, 1)
           + " dB down 200 ms in at RMS F, and opens within 60 ms at Peak F (" + num (peakSlowIn, 1) + " dB down)");

    // The Active lamp follows the detector, not the switch: dark once the phrase has gone.
    {
        fx->setParam ("time", 0.0f);
        fx->setParam ("mode", 0.0f);
        fx->reset();
        auto x = sine (440.0, 0.5, 0.1, rate);
        const bool litSinging = track (*fx, x).lit;
        x.assign ((size_t) rate, 0.0f);
        const bool litAfter = track (*fx, x).lit;
        check (litSinging && ! litAfter, "enhancer: the Active lamp is lit while the voice is over the threshold and goes dark in the gap after it");
    }

    // SC Filter (ours, off to start): with it on, a kick drum's thump by the microphone opens it less than a voice at
    // the same level; off, as on the unit, the detector hears everything alike.
    fx->setParam ("threshold", -38.0f);
    fx->setParam ("time", 0.0f);
    const double thumpOff = changeDb (*fx, -34.0, 50.0);
    fx->setParam ("listen", 1.0f);
    const double thump = changeDb (*fx, -34.0, 50.0), sung = changeDb (*fx, -34.0, 440.0);
    fx->setParam ("listen", 0.0f);
    check (std::abs (thumpOff) < 0.3 && sung > -0.3 && thump < -3.0,
           "enhancer: SC Filter on, a 50 Hz thump at -34 dB is still turned down (" + num (thump, 1) + " dB) and a sung note at the same level is not (" + num (sung, 1)
           + " dB); off, the thump passes like a voice (" + num (thumpOff, 1) + " dB)");
}

} // namespace gigrig::fx
