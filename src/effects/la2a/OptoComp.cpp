#include "OptoComp.h"
#include "../EffectChecks.h"

#include <algorithm>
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

    // The original's 1966 manual gives the curve of Limit as a table: from where it starts ("breakaway") the
    // output is 1.7 dB down 5 dB further in and 5 dB down 10 dB further in, and from there on it is flat ("the
    // input increases 20 dB, the output less than 1 dB"). That is a bend 10 dB wide and then all but infinity
    // to 1. Compress has the same bend and then about 3 to 1. (12 dB wide and 12 to 1 until 28 Dec 2026.)
    constexpr double kneeDb = 10.0;
    constexpr double limitRatio = 25.0, compressRatio = 3.0;

    // The cell lets half of the reduction go in 0.06 s (the manual), and the rest over seconds.
    constexpr double halfGoneSeconds = 0.060;
}

OptoComp::OptoComp()
{
    pReduction = addParam ("reduction", "Peak reduction", "", 0.0f, 100.0f, 30.0f);
    pGain      = addParam ("gain", "Gain", "dB", -12.0f, 24.0f, 0.0f);
    pMode      = addChoice ("mode", "Mode", { "Compress", "Limit" }, 0);
    pListenCut = addListenCut();
}

void OptoComp::onPrepare (double, int)  { onReset(); }

void OptoComp::onReset() noexcept
{
    listen.clear();
    fast = slow = 0.0;
    setMeter (0.0f);
}

void OptoComp::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double thresholdDb = -0.5 * value (pReduction);          // 0 = never, 100 = from -50 dB
    const double slope = 1.0 - 1.0 / (value (pMode) >= 0.5f ? limitRatio : compressRatio);
    const double attackC = coeffFor (0.010, rate), releaseFastC = coeffFor (halfGoneSeconds / 0.6931471805599453, rate);
    const double chargeC = coeffFor (0.5, rate), releaseSlowC = coeffFor (3.0, rate);
    const double outGain = dbToGain (value (pGain));
    const bool off = value (pReduction) < 0.05f;
    double gr = 0.0;

    if (anyChanged())
        listen.set (rate, value (pListenCut));

    for (int i = 0; i < n; ++i)
    {
        double level = 0.0;
        for (int c = 0; c < listened (numCh); ++c)      // a carried side signal is not listened to (Effect.h, SideRule)
            level = std::max (level, std::abs ((double) listen.run (ch[c][i], c)));

        const double over = (level > 1.0e-9 ? 20.0 * std::log10 (level) : -180.0) - thresholdDb;
        double target = 0.0;
        if (off)                         target = 0.0;
        else if (over >= kneeDb * 0.5)   target = over * slope;
        else if (over > -kneeDb * 0.5)   target = slope * (over + kneeDb * 0.5) * (over + kneeDb * 0.5) / (2.0 * kneeDb);

        // The cell: quick to squeeze and to let half of it go, with a slow memory underneath
        // that builds up while it squeezes and holds the rest for seconds.
        fast += (target > fast ? attackC : releaseFastC) * (target - fast);
        slow += (fast > slow ? chargeC : releaseSlowC) * (fast - slow);
        gr = std::max (fast, 0.5 * slow);
        const double g = std::pow (10.0, -gr * 0.05) * outGain;

        for (int c = 0; c < numCh; ++c)
        {
            // The output valve: clean at normal levels, rounding off gently near full level.
            const double y = (double) ch[c][i] * g;
            ch[c][i] = (float) (y / std::sqrt (1.0 + 0.06 * y * y));
        }
    }

    setMeter ((float) -gr);
}

//==============================================================================
void optoCompChecks (const Check& check)
{
    using namespace test;
    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.6 * rate);

    const auto changeDb = [&] (Effect& fx, double inDb)
    {
        fx.reset();
        const auto x = sine (220.0, 1.0, std::pow (10.0, inDb / 20.0), rate);
        return 20.0 * std::log10 (std::max (rms (run (fx, x), from), 1.0e-12) / rms (x, from));
    };

    auto fx = makeEffect ("la2a");
    fx->prepare (rate, 64);

    const double quiet = changeDb (*fx, -50.0);
    check (std::abs (quiet) < 0.3 && fx->meterValue() > -0.3f, "la2a: a quiet voice passes untouched (" + num (quiet, 2) + " dB)");

    const double loud = changeDb (*fx, -6.0);
    const float meter = fx->meterValue();
    check (loud < -3.0 && loud > -9.0 && meter < -3.0f, "la2a: a loud voice is turned down gently, about 3 to 1 (" + num (loud, 1) + " dB, meter " + num (meter, 1) + " dB)");

    fx->setParam ("mode", 1.0f);
    const double limited = changeDb (*fx, -6.0);
    check (limited < loud - 1.5, "la2a: Limit holds it harder than Compress (" + num (limited, 1) + " dB)");
    fx->setParam ("mode", 0.0f);

    fx->setParam ("reduction", 0.0f);
    const double none = changeDb (*fx, -6.0);
    check (std::abs (none) < 0.3, "la2a: with Peak reduction at 0 nothing is turned down (" + num (none, 2) + " dB)");
    fx->setParam ("reduction", 60.0f);

    // Limit's curve is the manual's table. Peak reduction at 50 starts it at -30 dB: 5 dB over that the note is
    // about 1.5 dB down, 10 dB over it 5 dB down, and from there 10 dB more in gives under 1 dB more out.
    fx->setParam ("reduction", 50.0f);
    fx->setParam ("mode", 1.0f);
    const double starts = changeDb (*fx, -31.0), five = changeDb (*fx, -25.0), ten = changeDb (*fx, -20.0);
    const double flat = 10.0 + changeDb (*fx, -5.0) - changeDb (*fx, -15.0);
    check (std::abs (starts) < 0.2 && five < -0.5 && five > -2.2 && ten < -3.2 && ten > -6.0 && flat < 1.0 && flat > 0.0,
           "la2a: Limit follows the original manual's curve: untouched under where it starts, " + num (-five, 1) + " dB down 5 dB over it (the manual: 1.7), " + num (-ten, 1)
               + " dB down 10 dB over it (5), and from there 10 dB more in gives " + num (flat, 2) + " dB more out (under 1)");
    fx->setParam ("mode", 0.0f);
    const double three = 10.0 / (10.0 + changeDb (*fx, -5.0) - changeDb (*fx, -15.0));
    check (three > 2.6 && three < 3.4, "la2a: Compress is about 3 to 1 past the bend (" + num (three, 2) + " to 1)");

    // After a short loud note half of the reduction is gone 0.06 s later (the manual's figure).
    {
        fx->setParam ("mode", 1.0f);
        fx->reset();
        auto note = sine (2000.0, 0.15, 0.5, rate);
        const auto after = sine (2000.0, 0.3, 0.0005, rate);
        note.insert (note.end(), after.begin(), after.end());
        std::vector<float> meters;
        for (size_t at = 0; at + 64 <= note.size(); at += 64)
        {
            float* p = note.data() + at;
            fx->process (&p, 1, 64);
            meters.push_back (-fx->meterValue());
        }
        const auto when = [&] (double seconds) { return (double) meters[std::min (meters.size() - 1, (size_t) (seconds * rate / 64.0))]; };
        const double left = when (0.15 + 0.060) / when (0.149);
        check (left > 0.42 && left < 0.58, "la2a: 0.06 s after a short loud note stops half of the reduction is gone, as the original's (" + num (100.0 * left, 0) + "% left)");
        fx->setParam ("mode", 0.0f);
    }
    fx->setParam ("reduction", 60.0f);

    // The two-stage release: after a long loud note, half the squeeze goes quickly and the rest hangs on.
    fx->reset();
    auto x = sine (220.0, 3.0, 0.5, rate);
    const auto tail = sine (220.0, 1.5, 0.003, rate);
    x.insert (x.end(), tail.begin(), tail.end());
    std::vector<float> meterAt;
    for (size_t at = 0; at < x.size(); at += 64)
    {
        float* p = x.data() + at;
        fx->process (&p, 1, (int) std::min<size_t> (64, x.size() - at));
        meterAt.push_back (-fx->meterValue());
    }
    const auto at = [&] (double seconds) { return (double) meterAt[std::min (meterAt.size() - 1, (size_t) (seconds * rate / 64.0))]; };
    const double held = at (2.95), soon = at (3.25), later = at (4.4);
    check (held > 6.0 && soon < held * 0.75 && soon > held * 0.2 && later < soon && later > 0.3,
           "la2a: after a long loud note it lets go in two stages: " + num (held, 1) + " dB of squeeze, " + num (soon, 1) + " dB a quarter of a second later, still " + num (later, 1) + " dB after 1.4 seconds");
}

} // namespace gigrig::fx
