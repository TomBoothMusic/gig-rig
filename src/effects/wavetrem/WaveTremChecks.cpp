#include "WaveTrem.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>

// The tremolo pedal's own checks (30 Dec 2026): the model held to its circuit (the oscillator's speed from the Rate
// divider, the timing capacitor and the switch points; the wave stage's gain; the level the gain cell's resistors give;
// the low cut's true analog answer), and its character (Depth at 0 is still; Wave at 0 is a smooth triangle, at 10 a
// square that reaches silence and stays up longer than down; at the fastest Rate the control pin's capacitor keeps the
// square from reaching silence).

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double pi = 3.14159265358979323846;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    std::unique_ptr<Effect> fresh (double rate, float rateKnob, float wave, float depth)
    {
        auto fx = makeEffect ("wavetrem");
        fx->setParam ("rate", rateKnob);
        fx->setParam ("wave", wave);
        fx->setParam ("depth", depth);
        fx->prepare (rate, 64);
        fx->reset();
        return fx;
    }

    /** The level in 2 ms pieces from one second on. */
    struct Swing { double top = 0.0, bottom = 1.0e9; int dips = 0; double seconds = 0.0, underHalf = 0.0, silent = 0.0; };
    Swing swingOf (const std::vector<float>& y, double rate)
    {
        Swing s;
        std::vector<double> levels;
        const size_t w = (size_t) (0.002 * rate);
        for (size_t i = (size_t) rate; i + w <= y.size(); i += w)
            levels.push_back (rms (std::vector<float> (y.begin() + (long) i, y.begin() + (long) (i + w))));
        for (double l : levels) { s.top = std::max (s.top, l); s.bottom = std::min (s.bottom, l); }
        const double middle = 0.5 * (s.top + s.bottom);
        int under = 0, quiet = 0;
        for (size_t i = 0; i < levels.size(); ++i)
        {
            if (i > 0 && levels[i - 1] >= middle && levels[i] < middle) ++s.dips;
            under += levels[i] < middle ? 1 : 0;
            quiet += levels[i] < s.top * 0.01 ? 1 : 0;      // 40 dB down
        }
        s.seconds = (double) levels.size() * 0.002;
        s.underHalf = (double) under / (double) levels.size();
        s.silent = (double) quiet / (double) levels.size();
        return s;
    }
}

void waveTremChecks (const Check& check)
{
    using namespace wavetrem;

    // ---- the circuit's sums, by hand ----
    {
        // Rate at 10: the whole of the comparator's swing into 56k charges 0.5 uF, and the triangle has 4.6 volts to cross twice.
        const double fast = comparatorSwing / integratorOhms / timingFarads / (2.0 * (triangleHigh - triangleLow));
        // Rate at 0: a tenth and a bit of the swing (10k under 100k), through 56k and the divider's own 9.09k.
        const double slow = comparatorSwing * (10.0 / 110.0) / (integratorOhms + 100.0e3 * 10.0e3 / 110.0e3) / timingFarads / (2.0 * (triangleHigh - triangleLow));
        check (std::abs (hertzAt (10.0) - fast) < 1.0e-9 && std::abs (hertzAt (0.0) - slow) < 1.0e-9 && fast > 9.5 && fast < 10.5 && slow > 0.7 && slow < 1.1,
               "tremolo pedal: Rate runs the oscillator from " + num (hertzAt (0.0), 2) + " to " + num (hertzAt (10.0), 2)
               + " times a second (the Rate divider, 56k and the timing capacitor by hand; the write-up: about once a second to ten)");

        check (std::abs (waveGainAt (0.0) - 10.0 / 12.0) < 1.0e-9 && std::abs (waveGainAt (10.0) - 110.0 / 12.0) < 1.0e-9,
               "tremolo pedal: the wave stage's gain goes from " + num (waveGainAt (0.0), 2) + " with Wave down to " + num (waveGainAt (10.0), 2) + " with it up (10k and the 100k pot over 12k)");

        // Depth at 0: the control pin sits on the steady line through 100k against 1M, and the level is that over 2 volts, times 2.2.
        const double pin = (steadyVolts - middleVolts) * 1.0e6 / 1.1e6;
        const double still = pin / 2.0 * 2.2 * followers;
        check (std::abs (controlVolts (5.0, 0.0) - pin) < 1.0e-9 && std::abs (levelFor (pin) - still) < 1.0e-9 && std::abs (db (still) + 1.0) < 0.2,
               "tremolo pedal: with Depth at 0 the control pin rests at " + num (pin, 3) + " V and the level at " + num (db (still), 2) + " dB (the write-up: about 1 dB under the guitar)");
    }

    for (double rate : { 96000.0, 48000.0 })
    {
        const std::string at = rate > 50000.0 ? " (96 kHz)" : " (48 kHz)";
        const auto x = sine (1000.0, 5.0, 0.1, rate);     // a whole number of swings in each 2 ms piece the level is read in

        // Depth at 0: still.
        {
            const auto s = swingOf (run (*fresh (rate, 5.0f, 10.0f, 0.0f), x), rate);
            check (db (s.top / s.bottom) < 0.05 && std::abs (db (s.top / (0.1 / std::sqrt (2.0))) + 1.0) < 0.3,
                   "tremolo pedal: Depth at 0 holds the level still, " + num (db (s.top / (0.1 / std::sqrt (2.0))), 2) + " dB against the guitar" + at);
        }

        // The speed heard is the oscillator's.
        for (float knob : { 0.0f, 5.0f, 10.0f })
        {
            const auto s = swingOf (run (*fresh (rate, knob, 3.0f, 10.0f), x), rate);
            const double want = hertzAt (knob) * s.seconds;
            check (std::abs (s.dips - want) <= 1.5,
                   "tremolo pedal: at Rate " + num (knob, 0) + " the level dips " + std::to_string (s.dips) + " times in " + num (s.seconds) + " s (" + num (hertzAt (knob), 2) + " a second)" + at);
        }

        // Wave: a triangle at 0, a square at 10 that reaches silence and is up for longer than it is down.
        {
            const auto tri = swingOf (run (*fresh (rate, 3.0f, 0.0f, 10.0f), x), rate);
            const auto sq = swingOf (run (*fresh (rate, 3.0f, 10.0f, 10.0f), x), rate);
            const double triDb = db (tri.top / tri.bottom);
            check (triDb > 7.0 && triDb < 10.5 && tri.silent == 0.0 && sq.silent > 0.12 && sq.silent < 0.30 && sq.underHalf < 0.40 && sq.underHalf > 0.15,
                   "tremolo pedal: with Depth at 10, Wave at 0 swings the level smoothly by " + num (triDb) + " dB (the write-up: about 8); at 10 it is a square, silent for "
                   + num (sq.silent * 100.0, 0) + "% of each cycle and up for longer than it is down" + at);
        }

        // The fastest Rate: the control pin's capacitor keeps the square from reaching silence.
        {
            const auto s = swingOf (run (*fresh (rate, 10.0f, 10.0f, 10.0f), x), rate);
            const double dip = db (s.top / s.bottom);
            check (dip > 12.0 && dip < 30.0 && s.silent == 0.0,
                   "tremolo pedal: at the fastest Rate the square only dips " + num (dip, 0) + " dB: the control pin's 100k and 0.1 uF round its edges (the write-up: about 17 to 20)" + at);
        }

        // The low cut, against the capacitor's and resistors' true answer.
        {
            double worst = 0.0;
            for (double hz : { 40.0, 82.6, 165.0, 440.0, 2000.0, 8000.0 })
            {
                auto fx = fresh (rate, 5.0f, 5.0f, 0.0f);
                const auto y = run (*fx, sine (hz, 1.0, 0.05, rate));
                const double got = db (strength (y, (size_t) (0.5 * rate), hz, rate) / 0.05);
                const double f1 = hz / lowCutHz(), f2 = hz / inCutHz;
                const double want = db (levelFor (controlVolts (5.0, 0.0)) * (f1 / std::sqrt (1.0 + f1 * f1)) * (f2 / std::sqrt (1.0 + f2 * f2)));
                worst = std::max (worst, std::abs (got - want));
            }
            check (worst < 0.3 && std::abs (lowCutHz() - 82.6) < 0.5,
                   "tremolo pedal: its low cut (0.027 uF into 71k, " + num (lowCutHz()) + " Hz) follows the circuit's true answer within " + num (worst, 2) + " dB from 40 Hz to 8 kHz" + at);
        }
    }

    // Level (ours) at 0 dB is the pedal as its circuit makes it; +6 is twice that.
    {
        constexpr double rate = 96000.0;
        const auto x = sine (440.0, 1.0, 0.1, rate);
        auto up = fresh (rate, 5.0f, 5.0f, 0.0f);
        up->setParam ("level", 6.0f);
        up->prepare (rate, 64);
        up->reset();
        const double a = rms (run (*fresh (rate, 5.0f, 5.0f, 0.0f), x), (size_t) (0.5 * rate)), b = rms (run (*up, x), (size_t) (0.5 * rate));
        check (std::abs (db (b / a) - 6.0) < 0.05, "tremolo pedal: Level, which the pedal never had, adds " + num (db (b / a), 2) + " dB at +6 and nothing at 0");
    }
}

} // namespace gigrig::fx
