#include "Comp1176.h"
#include "../Chain.h"
#include "../EffectChecks.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <random>

// The FET limiter from its circuit (30 Dec 2026; docs/effects.md, "The FET limiter, from the circuit"): the checks.
//  - With the Circuit switch off it is the samples of every build before: held against a copy of that code, kept
//    here and never to be changed (it is in about a hundred of Tom's saved chains).
//  - With it on, the loop is held to the figures the maker published (each button's ratio, thresholds 1 dB apart,
//    attack and release times, under 0.5% of distortion while limiting) and to the distortion measured on a real
//    unit (a 2017 conference paper's tables: a 1 kHz note held 10 dB down, at 4 to 1 and with all buttons in).

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double pi = 3.14159265358979;

    // THE COMPRESSOR AS IT WAS BEFORE THE CIRCUIT SWITCH: a copy of Comp1176's sums as they stood in every build up
    // to 30 Dec 2026. Never change this: it is what "off" is held to.
    struct Before
    {
        float input = 0.0f, output = 0.0f, attack = 3.0f, release = 5.0f, mix = 100.0f, listenCut = 20.0f;
        int ratio = 0;
    };

    struct Curve { double ratio, thresholdDb, kneeDb; };

    Curve curveBefore (int choice) noexcept
    {
        switch (choice)
        {
            case 0:  return { 4.0,  -24.0, 6.0 };
            case 1:  return { 8.0,  -22.5, 5.0 };
            case 2:  return { 12.0, -21.0, 4.0 };
            case 3:  return { 20.0, -19.0, 3.0 };
            default: return { 16.0, -24.0, 6.0 };
        }
    }

    double knobToSecondsBefore (double knob, double slowest, double fastest) noexcept
    {
        const double t = (std::clamp (knob, 1.0, 7.0) - 1.0) / 6.0;
        return slowest * std::pow (fastest / slowest, t);
    }

    double coeffBefore (double seconds, double rate) noexcept
    {
        return 1.0 - std::exp (-1.0 / std::max (1.0, seconds * rate));
    }

    std::vector<float> asBefore (std::vector<float> x, const Before& s, double rate)
    {
        ListenCut listen;
        listen.set (rate, s.listenCut);
        double env = 0.0, grFast = 0.0, grSlow = 0.0, dcX = 0.0, dcY = 0.0;
        const double dcCoeff = 1.0 - (2.0 * 3.14159265358979 * 5.0 / rate);

        const bool allButtons = s.ratio >= 4;
        const auto curve = curveBefore (s.ratio);
        const double slope = 1.0 - 1.0 / curve.ratio;
        const double thresholdDb = curve.thresholdDb, kneeDb = curve.kneeDb;

        const double attackS = knobToSecondsBefore (s.attack, 800.0e-6, 20.0e-6) * (allButtons ? 3.0 : 1.0);
        const double releaseS = knobToSecondsBefore (s.release, 1.1, 0.05);
        const double attackC = coeffBefore (attackS, rate);
        const double releaseFastC = coeffBefore (releaseS * 0.35, rate);
        const double releaseSlowC = coeffBefore (releaseS * 2.0, rate);
        const double detectRelease = coeffBefore (0.002, rate);

        const double inGain = dbToGain (s.input);
        const double outGain = dbToGain (s.output);
        const double wet = s.mix * 0.01;
        const double colour = allButtons ? 0.10 : 0.03;

        for (auto& sample : x)
        {
            double level = std::max (0.0, std::abs ((double) listen.run (sample, 0) * inGain));

            env = level > env ? level : env + detectRelease * (level - env);
            const double levelDb = env > 1.0e-9 ? 20.0 * std::log10 (env) : -180.0;

            const double over = levelDb - thresholdDb;
            double target = 0.0;
            if (over >= kneeDb * 0.5)        target = over * slope;
            else if (over > -kneeDb * 0.5)   target = slope * (over + kneeDb * 0.5) * (over + kneeDb * 0.5) / (2.0 * kneeDb);
            if (allButtons && target > 0.0)  target *= 1.0 + 0.15 * std::min (1.0, target / 12.0);

            if (target > grFast)  grFast += attackC * (target - grFast);
            else                  grFast += releaseFastC * (target - grFast);
            if (target > grSlow)  grSlow += attackC * 0.5 * (target - grSlow);
            else                  grSlow += releaseSlowC * (target - grSlow);
            const double gr = std::max (grFast * 0.7 + grSlow * 0.3, 0.0);
            const double g = dbToGain ((float) -gr);

            const double squeeze = std::min (1.0, gr / 20.0) * colour;
            const double dry = sample;
            double y = dry * inGain * g;
            y += squeeze * y * std::abs (y) * 4.0;
            const double blocked = y - dcX + dcCoeff * dcY;
            dcX = y;
            dcY = blocked;

            sample = (float) ((blocked * wet + dry * (1.0 - wet)) * outGain);
        }
        return x;
    }

    // Something like a guitar: a chord of decaying notes with their overtones and a little hiss, struck three times.
    std::vector<float> strummed (double rate, double level = 0.35)
    {
        std::vector<float> x ((size_t) (0.9 * rate));
        std::mt19937 gen (11);
        std::uniform_real_distribution<float> hiss (-0.002f, 0.002f);
        const double notes[] { 82.4, 123.5, 164.8, 220.0, 277.2, 329.6 };
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / rate, since = std::fmod (t, 0.3);
            double v = 0.0;
            for (double hz : notes)
                for (int k = 1; k <= 5; ++k)
                    v += level / (k * 3.0) * std::exp (-since * (2.0 + k)) * std::sin (2.0 * pi * hz * k * t);
            x[i] = (float) v + hiss (gen);
        }
        return x;
    }

    std::unique_ptr<Comp1176> circuit (double rate, int ratio, float attack, float release, float input = 0.0f)
    {
        auto fx = std::make_unique<Comp1176>();
        fx->setParam ("circuit", 1.0f);
        fx->setParam ("ratio", (float) ratio);
        fx->setParam ("attack", attack);
        fx->setParam ("release", release);
        fx->setParam ("input", input);
        fx->prepare (rate, 64);
        return fx;
    }

    struct Held { double outDb, changeDb, thd, second, third; float meter; };

    // A steady note through it: its level out, how far it was turned down, and its harmonics in percent.
    Held held (Effect& fx, double inDb, double hz = 1000.0, double rate = 96000.0, double seconds = 1.2)
    {
        fx.reset();
        const double level = std::pow (10.0, inDb / 20.0);
        const auto y = run (fx, sine (hz, seconds, level, rate));
        // Whole swings of the note only, so one harmonic does not leak into another's sum.
        const size_t from = y.size() - (size_t) std::lround (std::floor (0.25 * hz) * rate / hz);
        const double f = strength (y, from, hz, rate);
        double sum = 0.0, second = 0.0, third = 0.0;
        for (int k = 2; k <= 7 && hz * k < 0.45 * rate; ++k)
        {
            const double m = strength (y, from, hz * k, rate);
            sum += m * m;
            if (k == 2) second = m;
            if (k == 3) third = m;
        }
        return { 20.0 * std::log10 (f), 20.0 * std::log10 (f / level), 100.0 * std::sqrt (sum) / f, 100.0 * second / f, 100.0 * third / f, fx.meterValue() };
    }

    // The level in (dB) at which a steady 1 kHz note is turned down by `downDb`.
    // `outputDb` is where the Output knob stands, which is not part of the reduction.
    double levelFor (Effect& fx, double downDb, double seconds = 1.2, double outputDb = 0.0)
    {
        double low = -70.0, high = 6.0;
        for (int k = 0; k < 14; ++k)
        {
            const double mid = 0.5 * (low + high);
            (outputDb - held (fx, mid, 1000.0, 96000.0, seconds).changeDb >= downDb ? high : low) = mid;
        }
        return high;
    }
}

void compCircuitChecks (const Check& check)
{
    constexpr double rate = 96000.0;

    // ---- Off is the compressor of every build before, to the last sample ----
    {
        struct Named { Before s; const char* name; };
        Before electric;    electric.input = 4.4f; electric.output = -4.5f; electric.attack = 2.55f; electric.mix = 82.7f;
        Before vocal;       vocal.input = -2.0f; vocal.output = 2.0f; vocal.attack = 5.25f; vocal.release = 5.65f;
        Before ends;        ends.input = 18.0f; ends.output = -12.0f; ends.attack = 7.0f; ends.release = 1.0f; ends.ratio = 4; ends.listenCut = 300.0f;
        Before twenty;      twenty.ratio = 3; twenty.input = 10.0f;
        const Named settings[] { { Before {}, "its starting settings" }, { electric, "Tom's electric sound" }, { vocal, "Tom's vocal sound" },
                                 { twenty, "20 to 1" }, { ends, "all buttons in with the knobs at their ends" } };
        size_t different = 0, compared = 0;
        for (double r : { 96000.0, 48000.0 })
            for (const auto& named : settings)
            {
                const auto& s = named.s;
                const auto x = strummed (r);
                for (int how = 0; how < 2; ++how)
                {
                    // Once with the switch never touched (a preset saved before it has no line for it), once set to off.
                    Comp1176 fx;
                    fx.setParam ("input", s.input);
                    fx.setParam ("output", s.output);
                    fx.setParam ("attack", s.attack);
                    fx.setParam ("release", s.release);
                    fx.setParam ("ratio", (float) s.ratio);
                    fx.setParam ("mix", s.mix);
                    fx.setParam ("listencut", s.listenCut);
                    if (how == 1) fx.setParam ("circuit", 0.0f);
                    fx.prepare (r, 64);
                    const auto now = run (fx, x);
                    const auto then = asBefore (x, s, r);
                    for (size_t i = 0; i < now.size(); ++i)
                    {
                        ++compared;
                        if (std::memcmp (&now[i], &then[i], sizeof (float)) != 0) ++different;
                    }
                }
            }
        check (different == 0 && compared > 500000,
               "comp: with Circuit off it is the compressor of every build before, sample for sample (" + std::to_string (compared)
               + " samples at 96 and 48 kHz, at its starting settings, Tom's electric and vocal sounds, 20 to 1 and all buttons in: " + std::to_string (different) + " differ)");

        // A preset saved before the switch has no line for it, and reads as off. A compressor added by hand says on.
        const auto old = ChainModel::fromText ("slot=comp\non=1\ninput=4.4\noutput=-4.5\nattack=2.55\nrelease=5\nratio=0\nmix=82.7\n");
        Comp1176 fresh;
        const int at = fresh.paramIndex ("circuit");
        const bool last = at == (int) fresh.params().size() - 1;
        const auto added = SlotModel::fresh ("comp");
        const auto again = ChainModel::fromText (ChainModel { { added } }.toText());
        check (old.slots.size() == 1 && old.slots[0].param ("circuit", -1.0f) < 0.0f && at >= 0 && fresh.getParam (at) < 0.5f && last
                   && added.on && added.param ("circuit", 0.0f) > 0.5f && again.slots.size() == 1 && again.slots[0].param ("circuit", 0.0f) > 0.5f
                   && added.param ("input", 0.0f) == 4.4f && added.param ("output", 0.0f) == -3.75f && added.param ("attack", 0.0f) == 2.55f
                   && added.param ("release", 0.0f) == 5.0f && added.param ("ratio", -1.0f) == 0.0f && added.param ("mix", 0.0f) == 82.7f
                   && std::abs (again.slots[0].param ("output", 0.0f) + 3.75f) < 0.002f && std::abs (again.slots[0].param ("mix", 0.0f) - 82.7f) < 0.002f
                   && fresh.getParam (fresh.paramIndex ("input")) == 0.0f && fresh.getParam (fresh.paramIndex ("output")) == 0.0f
                   && fresh.getParam (fresh.paramIndex ("attack")) == 3.0f && fresh.getParam (fresh.paramIndex ("mix")) == 100.0f
                   && SlotModel::fresh ("gate").params.empty(),       // (an effect with nothing to say; until 31 Dec 2026 this named a drive, which now gets its bypass level)
               "comp: Circuit starts off in the effect, is the last setting in the list, and a preset saved before it has no line for it, so every saved sound keeps the old compressor and the effect's own starting knobs are as they were; one added to a chain by hand says Circuit on at Tom's setting (Input 4.4, Attack 2.55, Release 5, Ratio 4, Mix 82.7, Output -3.75: as loud as switched off), and keeps saying so when saved and read back");
    }

    // ---- On: under the threshold it passes at its own level ----
    {
        auto fx = circuit (rate, 0, 3.0f, 5.0f);
        const auto quiet = held (*fx, -60.0);
        const auto low = held (*fx, -60.0, 20.0, rate, 2.0);
        check (std::abs (quiet.changeDb) < 0.1 && quiet.meter > -0.1f && low.changeDb < -0.3 && low.changeDb > -1.3,
               "comp circuit: a quiet note passes at its own level (" + num (quiet.changeDb, 2) + " dB, meter " + num (quiet.meter, 2)
               + "), and 20 Hz is within the manual's 1 dB (" + num (low.changeDb, 2) + " dB: the output transformer)");
    }

    // ---- The buttons: each ratio is its own number, and each starts 1 dB later than the one before ----
    {
        const double wanted[] { 4.0, 8.0, 12.0, 20.0 };
        double starts[5] {}, ratios[5] {};
        bool good = true;
        std::string said;
        for (int b = 0; b < 5; ++b)
        {
            auto fx = circuit (rate, b, 4.0f, 4.0f);
            starts[b] = levelFor (*fx, 1.0, 1.6);
            ratios[b] = 10.0 / (held (*fx, starts[b] + 20.0, 1000.0, rate, 1.6).outDb - held (*fx, starts[b] + 10.0, 1000.0, rate, 1.6).outDb);
            if (b < 4)
            {
                good = good && std::abs (ratios[b] / wanted[b] - 1.0) < 0.08 && std::abs (starts[b] - starts[0] - b) < 0.3;
                said += num (wanted[b], 0) + " to 1 starts at " + num (starts[b]) + " dB and is " + num (ratios[b], 2) + " to 1; ";
            }
        }
        check (good && std::abs (starts[0] + 25.5) < 0.3,
               "comp circuit: each button's curve has its own number between 10 and 20 dB over where it starts, and each starts 1 dB later than the one before, as the manual's table has them ("
               + said + "4 to 1 starts where the old one's bend does, with Input at 0)");

        // All buttons in: the manual's "somewhere between 12 and 20 to 1", starting later than any single button.
        check (ratios[4] > 12.0 && ratios[4] < 20.0 && starts[4] > starts[3],
               "comp circuit: all buttons in is between 12 and 20 to 1 (" + num (ratios[4], 1) + ") and starts later than 20 to 1 (" + num (starts[4]) + " dB against " + num (starts[3]) + " dB)");

        // The lower the ratio the softer the bend: 5 dB over its start, 4 to 1 has given up far less than 20 to 1.
        auto four = circuit (rate, 0, 4.0f, 4.0f), twenty = circuit (rate, 3, 4.0f, 4.0f);
        const double soft = -held (*four, starts[0] + 5.0).changeDb, hard = -held (*twenty, starts[3] + 5.0).changeDb;
        check (soft < hard - 1.0, "comp circuit: the bend is softer at 4 to 1 than at 20 to 1 (5 dB over the start: " + num (soft) + " dB down against " + num (hard) + " dB)");
    }

    // ---- Feedback: the detector hears the sound after the reduction, and never the Output knob ----
    {
        auto fx = circuit (rate, 0, 3.0f, 5.0f);
        const auto a = held (*fx, -10.0);
        fx->setParam ("output", -15.0f);
        fx->prepare (rate, 64);
        const auto b = held (*fx, -10.0);
        check (std::abs (a.meter - b.meter) < 0.05 && std::abs (a.outDb - b.outDb - 15.0) < 0.1 && a.meter < -5.0f,
               "comp circuit: Output is after the detector's tap, as in the unit: 15 dB less Output leaves the reduction where it was (" + num (a.meter, 2) + " and " + num (b.meter, 2) + " dB)");
    }

    // ---- Timing: the unit's own resistors and capacitor ----
    {
        using namespace fetlimiter;

        // Release: the capacitor through 270k and through 270k + 5M, the manual's 50 ms to 1.1 s "for 63% recovery".
        const auto recovery = [] (double knob)
        {
            Loop loop;
            loop.set (rate, 0, 7.0, knob);
            for (int i = 0; i < 9600; ++i) loop.tick (0.2);
            const double full = loop.volts();
            int n = 0;
            while (loop.volts() > full * std::exp (-1.0) && n < 400000) { loop.tick (0.0); ++n; }
            return n / rate;
        };
        const double quick = recovery (7.0), slow = recovery (1.0);
        check (std::abs (quick - 0.0594) < 0.002 && std::abs (slow - 1.159) < 0.02,
               "comp circuit: Release empties the 0.22 uF capacitor through 270k at 7 and 5.27M at 1: 63% of the way back in " + num (quick * 1000.0, 1) + " ms and "
               + num (slow, 2) + " s (the manual: 50 ms to 1.1 s)");

        // Attack: a note that jumps 20 dB over the 20 to 1 threshold. The time until the gain has come down to within
        // 3 dB of where it settles, at 96 and at 48 kHz.
        const auto caught = [] (double r, double knob, int button)
        {
            Loop loop;
            loop.set (r, button, knob, 4.0);
            const double u = drainAtThreshold * (1.0 + steep * restOver) * std::pow (10.0, 23.0 / 20.0);
            Loop settled = loop;
            for (int i = 0; i < (int) r; ++i) settled.tick (u);
            const double end = 1.0 + steep * settled.over();
            int n = 0;
            while ((1.0 + steep * std::max (loop.tick (u), 0.0)) < end * 0.708 && n < 100000) ++n;
            return (n + 1) / r;
        };
        const double fast96 = caught (96000.0, 7.0, 3), fast48 = caught (48000.0, 7.0, 3), slow96 = caught (96000.0, 1.0, 3), slow48 = caught (48000.0, 1.0, 3);
        // The manual gives "less than 20 millionths of a second to 800" and no yardstick; ours is the time to within 3 dB
        // of where the gain settles. At 7 the model is as quick as its samples allow (two of them).
        check (fast96 < 25.0e-6 && fast48 < 45.0e-6 && slow96 > 150.0e-6 && slow96 < 900.0e-6 && std::abs (slow48 / slow96 - 1.0) < 0.15,
               "comp circuit: Attack is the unit's 470 ohms (at 7) to 25.5k (at 1) into the capacitor, and the loop makes that quick: a note 20 dB over is caught in "
               + num (fast96 * 1.0e6, 0) + " millionths of a second at 7 and " + num (slow96 * 1.0e6, 0) + " at 1 (the manual: 20 to 800); at 48 kHz " + num (fast48 * 1.0e6, 0) + " and " + num (slow48 * 1.0e6, 0));

        // The loop never overshoots, however fast: the reduction only ever climbs toward where it settles.
        bool climbs = true;
        for (double r : { 96000.0, 48000.0, 44100.0 })
        {
            Loop loop;
            loop.set (r, 3, 7.0, 7.0);
            double before = 0.0, most = 0.0;
            for (int i = 0; i < (int) (0.05 * r); ++i)
            {
                const double now = loop.tick (0.5);
                climbs = climbs && now >= before - 1.0e-9;
                before = now;
                most = std::max (most, now);
            }
            for (int i = 0; i < (int) (0.5 * r); ++i) loop.tick (0.5);
            climbs = climbs && most <= loop.over() * 1.0001;
        }
        check (climbs, "comp circuit: at the fastest Attack a sudden loud note is turned down smoothly, never past where it settles and back, at 96, 48 and 44.1 kHz");

        // All buttons in: the gate rests under pinch-off, so the first samples of a loud note are solved across the point where the
        // transistor starts to work. Each sample's new charge is held to the same sample solved by halving (review, 1 Jan 2027: the
        // three Newton steps ended on an overshoot there, 10.3 V in one sample at 96 kHz and Attack 7 where 1.6 V was right, and the
        // sound ducked about 20 dB too far).
        double worstAll = 0.0;
        for (double r : { 96000.0, 48000.0, 44100.0 })
            for (double attack : { 1.0, 4.0, 7.0 })
            {
                Loop loop;
                loop.set (r, 4, attack, 5.0);
                const Place place = placeFor (4);
                DiodeRoad road;
                road.set (attackOhms (attack));
                const double step = 1.0 / (r * timingFarads), leak = 1.0 / releaseOhms (5.0), rest = restOver + place.restShift;
                for (int i = 0; i < (int) (0.01 * r); ++i)
                {
                    const double was = loop.volts(), drive = place.hears * 0.5;
                    loop.tick (0.5);
                    const auto error = [&] (double e)
                    {
                        double amps, perVolt;
                        road.at (drive / (1.0 + steep * std::max (rest + e, 0.0)) - place.biasVolts - e, amps, perVolt);
                        return e - was - step * (amps - e * leak);
                    };
                    double lo = 0.0, hi = 50.0;
                    for (int k = 0; k < 100; ++k)
                        (error (0.5 * (lo + hi)) < 0.0 ? lo : hi) = 0.5 * (lo + hi);
                    worstAll = std::max (worstAll, std::abs (loop.volts() - lo));
                }
            }
        check (worstAll < 0.02, "comp circuit: with all buttons in, a sudden loud note's every sample is solved as halving solves it (worst " + num (worstAll, 4)
                                    + " V on the capacitor at 96, 48 and 44.1 kHz and Attack 1, 4 and 7), never overshooting where the transistor starts to work");

        // A louder hit is turned down sooner, and a deep squeeze lets go more slowly at first (in dB): what makes it follow the playing.
        const auto firstSix = [] (double jumpDb)
        {
            Loop loop;
            loop.set (rate, 0, 1.0, 4.0);
            const double rest = 1.0 + steep * restOver;
            const double u = drainAtThreshold * rest * std::pow (10.0, jumpDb / 20.0);
            int n = 0;
            while ((1.0 + steep * std::max (loop.tick (u), 0.0)) < rest * 1.9953 && n < 100000) ++n;
            return (n + 1) / rate;
        };
        const double small = firstSix (10.0), big = firstSix (20.0);
        const auto halfBack = [] (double downDb)
        {
            Loop loop;
            loop.set (rate, 0, 7.0, 5.0);
            const double rest = 1.0 + steep * restOver;
            double u = 0.001;
            for (int k = 0; k < 60; ++k)
            {
                Loop trial = loop;
                for (int i = 0; i < 48000; ++i) trial.tick (u);
                if (20.0 * std::log10 ((1.0 + steep * trial.over()) / rest) >= downDb) { loop = trial; break; }
                u *= 1.25;
            }
            const double start = 20.0 * std::log10 ((1.0 + steep * loop.over()) / rest);
            int n = 0;
            while (20.0 * std::log10 ((1.0 + steep * loop.tick (0.0)) / rest) > start * 0.5 && n < 400000) ++n;
            return n / rate;
        };
        const double shallow = halfBack (4.0), deep = halfBack (20.0);
        check (big < small * 0.25 && deep > shallow * 1.3,
               "comp circuit: the timing follows the playing, with nothing added to make it: at 4 to 1 and Attack 1 a note 20 dB over is 6 dB down in " + num (big * 1.0e6, 0) + " millionths of a second against "
               + num (small * 1.0e6, 0) + " for a note 10 dB over, and half of a 20 dB squeeze takes " + num (deep * 1000.0, 0) + " ms to come back against " + num (shallow * 1000.0, 0) + " ms for half of 4 dB (Release 5)");
    }

    // ---- The transistor's colour, against a real unit's measured distortion ----
    {
        // The paper's way: a 1 kHz note, the level set for 10 dB of reduction at each setting.
        const auto measured = [&] (int button, float attack, float release)
        {
            auto fx = circuit (rate, button, attack, release);
            fx->setParam ("output", -20.0f);            // keep the output stage's own trace out of the figure
            fx->prepare (rate, 64);
            const double seconds = release < 2.0f ? 6.0 : release < 4.5f ? 2.5 : 1.2;
            return held (*fx, levelFor (*fx, 10.0, seconds, -20.0), 1000.0, rate, seconds);
        };
        const auto fourSlow = measured (0, 7.0f, 1.0f), fourMid = measured (0, 7.0f, 5.0f), fourFast = measured (0, 7.0f, 7.0f);
        check (std::abs (fourSlow.thd - 0.150) < 0.03 && fourSlow.second > 3.0 * fourSlow.third && fourMid.thd > fourSlow.thd && fourMid.thd < 0.23
                   && fourFast.thd > fourMid.thd && fourFast.thd > 0.19 && fourFast.thd < 0.33,
               "comp circuit: a 1 kHz note held 10 dB down at 4 to 1 has the distortion measured on a real unit: " + num (fourSlow.thd, 3) + "% at Release 1 (measured 0.150%), "
               + num (fourMid.thd, 3) + "% at Release 5 (0.170%), " + num (fourFast.thd, 3) + "% at Release 7 (0.275%); at the slow end it is nearly all second harmonic ("
               + num (fourSlow.second, 3) + "% against " + num (fourSlow.third, 3) + "% third)");

        const auto allSlow = measured (4, 7.0f, 1.0f), allMid = measured (4, 7.0f, 5.0f), allFast = measured (4, 7.0f, 7.0f);
        check (allSlow.thd > fourSlow.thd && allSlow.thd < 0.5 && allMid.thd > 0.4 && allMid.thd < 1.0 && allFast.thd > 1.5 && allFast.thd < 3.0
                   && allFast.thd > 6.0 * fourFast.thd && allFast.third > allFast.second,
               "comp circuit: all buttons in distorts far more, and more the faster Release is, as measured: " + num (allSlow.thd, 2) + "% at Release 1 (measured 0.32%), "
               + num (allMid.thd, 2) + "% at Release 5 (0.65%), " + num (allFast.thd, 2) + "% at Release 7 (2.22%)");

        // The manual: under 0.5% while limiting at the slowest Release, low notes and high.
        double worst = 0.0;
        std::string where;
        for (int button : { 0, 3 })
            for (double hz : { 50.0, 100.0, 1000.0, 5000.0 })
            {
                auto fx = circuit (rate, button, 4.0f, 1.0f);
                fx->setParam ("output", -20.0f);
                fx->prepare (rate, 64);
                for (double over : { 3.0, 10.0, 20.0 })
                {
                    const double thd = held (*fx, -25.5 + button + over, hz, rate, 6.0).thd;
                    if (thd > worst) { worst = thd; where = num (hz, 0) + " Hz, " + num (over, 0) + " dB over"; }
                }
            }
        check (worst < 0.5, "comp circuit: limiting at the slowest Release it stays under the manual's 0.5% of distortion from 50 Hz to 5 kHz at 4 and 20 to 1 (worst " + num (worst, 3) + "% at " + where + ")");

        // A fast Release follows the single swings of a low note: the unit's own low-note grit.
        auto fx = circuit (rate, 0, 7.0f, 7.0f);
        const double low = held (*fx, -8.0, 60.0, rate, 2.0).thd, mid = held (*fx, -8.0, 1000.0).thd;
        check (low > 3.0 * mid && low > 1.0, "comp circuit: at the fastest Release a 60 Hz note is bent far more than a 1 kHz one (" + num (low, 2) + "% against " + num (mid, 2) + "%), as the manual says of low notes");
    }

    // ---- All buttons in: the first moment of a loud note gets through ----
    {
        const auto firstMoment = [&] (int button)
        {
            auto fx = circuit (rate, button, 3.0f, 5.0f);
            run (*fx, std::vector<float> ((size_t) (0.2 * rate), 0.0f));
            const auto y = run (*fx, sine (1000.0, 0.05, 0.5, rate));
            double start = 0.0, later = 0.0;
            for (size_t i = 0; i < 192; ++i)               start = std::max (start, (double) std::abs (y[i]));
            for (size_t i = y.size() - 960; i < y.size(); ++i) later = std::max (later, (double) std::abs (y[i]));
            return 20.0 * std::log10 (start / later);
        };
        const double twenty = firstMoment (3), all = firstMoment (4);
        check (all > twenty + 2.0, "comp circuit: with all buttons in the first 2 ms of a sudden loud note stand " + num (all) + " dB over where it settles, against " + num (twenty)
                                       + " dB at 20 to 1: the lag the manual describes");
    }

    // ---- SC HPF, Mix, the switch, bad input, and the time it takes ----
    {
        auto fx = circuit (rate, 0, 3.0f, 5.0f);
        const double bassOff = held (*fx, -12.0, 50.0, rate, 2.0).changeDb, midOff = held (*fx, -12.0).changeDb;
        fx->setParam ("listencut", 300.0f);
        fx->prepare (rate, 64);
        const double bassCut = held (*fx, -12.0, 50.0, rate, 2.0).changeDb, midCut = held (*fx, -12.0).changeDb;
        const double quietBass = held (*fx, -60.0, 50.0, rate, 2.0).changeDb;
        check (bassOff < -5.0 && std::abs (bassOff - midOff) < 1.5 && bassCut > bassOff + 4.0 && std::abs (midCut - midOff) < 0.5 && std::abs (quietBass) < 0.25,
               "comp circuit: SC HPF works inside the loop: off, a 50 Hz note is turned down like a 1 kHz one (" + num (bassOff) + " and " + num (midOff) + " dB); at 300 Hz the low note is left nearly alone ("
               + num (bassCut) + " dB), 1 kHz is squeezed as before (" + num (midCut) + " dB) and the lows themselves are not cut (" + num (quietBass, 2) + " dB)");

        auto dry = circuit (rate, 0, 3.0f, 5.0f, 10.0f);
        dry->setParam ("mix", 0.0f);
        dry->prepare (rate, 64);
        const double mixed = held (*dry, -6.0).changeDb;
        check (std::abs (mixed) < 0.05, "comp circuit: Mix at 0% gives the dry sound (" + num (mixed, 2) + " dB)");

        // The switch thrown while playing: no step bigger than the note's own.
        Comp1176 sw;
        sw.setParam ("input", 6.0f);
        sw.prepare (rate, 64);
        auto x = sine (220.0, 2.0, 0.3, rate);
        double biggest = 0.0, last = 0.0;
        bool on = false, finite = true;
        for (size_t at = 0; at + 64 <= x.size(); at += 64)
        {
            if (at > 0 && (at / 64) % 300 == 0) sw.setParam ("circuit", (on = ! on) ? 1.0f : 0.0f);
            float* p = x.data() + at;
            sw.process (&p, 1, 64);
            for (int i = 0; i < 64; ++i)
            {
                finite = finite && std::isfinite (p[i]);
                if (at > 9600) biggest = std::max (biggest, std::abs ((double) p[i] - last));
                last = p[i];
            }
        }
        const double ownStep = 0.3 * 2.0 * 2.0 * pi * 220.0 / rate;      // the most a 220 Hz note at twice the level moves in a sample
        check (finite && biggest < ownStep * 1.5, "comp circuit: the switch thrown back and forth while a note plays makes no click (biggest step " + num (biggest, 4) + ", the note's own up to " + num (ownStep, 4) + ")");

        // Full-level noise, silence, and every button with the knobs at their ends: finite, and silence stays silence.
        bool sound = true;
        std::mt19937 gen (5);
        std::uniform_real_distribution<float> any (-1.0f, 1.0f);
        for (int button = 0; button < 5; ++button)
            for (float knob : { 1.0f, 7.0f })
                for (double r : { 96000.0, 48000.0 })
                {
                    auto f = circuit (r, button, knob, 8.0f - knob, 30.0f);
                    std::vector<float> noise ((size_t) (0.2 * r));
                    for (auto& v : noise) v = any (gen);
                    for (float v : run (*f, noise)) sound = sound && std::isfinite (v) && std::abs (v) < 4.0f;
                    for (float v : run (*f, std::vector<float> ((size_t) (0.5 * r), 0.0f))) sound = sound && std::isfinite (v);
                    const auto tail = run (*f, std::vector<float> (4800, 0.0f));
                    sound = sound && rms (tail) < 1.0e-6;
                }
        check (sound, "comp circuit: full-level noise with Input all the way up, at every button and both ends of Attack and Release, at 96 and 48 kHz, gives finite sound, and silence after it stays silence");

        // Time: it is in nearly every chain. Loud, busy sound (the loop works hardest then), 96 kHz in blocks of 64.
        auto timed = circuit (rate, 4, 7.0f, 7.0f, 12.0f);
        auto busy = strummed (rate, 0.6);
        double best = 1.0e9;
        for (int pass = 0; pass < 5; ++pass)
        {
            auto copy = busy;
            const auto t0 = std::chrono::steady_clock::now();
            for (size_t at = 0; at + 64 <= copy.size(); at += 64)
            {
                float* p = copy.data() + at;
                timed->process (&p, 1, 64);
            }
            best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
        }
        const double percent = 100.0 * best / ((double) busy.size() / rate);
        check (percent < timed->cpuBudgetPercent(), "comp circuit: at its hardest (all buttons in, fastest knobs, loud playing) it takes " + num (percent, 2) + "% of a block at 96 kHz / 64 (budget "
                                                        + num (timed->cpuBudgetPercent(), 0) + "%)");
    }
}

} // namespace gigrig::fx
