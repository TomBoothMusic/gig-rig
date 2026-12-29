#include "LampVibe.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>
#include <complex>

// The photocell vibe's own checks (29 Dec 2026): the model held to the figures it was built from (each cell's measured
// average, lowest and highest resistance; each stage's measured answer; the mixer's resistors), and its character
// (Chorus swells and dips at the Speed, Vibrato bends the pitch with the level nearly steady, a cell falls fast and
// recovers slowly, the sweep shrinks as the lamp is asked to move faster, Intensity at 0 is still, a loud note is
// flattened and nothing runs away).

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;
    constexpr double pi = 3.14159265358979323846;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    std::unique_ptr<Effect> fresh (float speed, float intensity, int mode, float volume = 8.5f)
    {
        auto fx = makeEffect ("lampvibe");
        fx->setParam ("speed", speed);
        fx->setParam ("intensity", intensity);
        fx->setParam ("mode", (float) mode);
        fx->setParam ("volume", volume);
        fx->prepare (rate, 64);
        fx->reset();
        return fx;
    }

    /** The level in 10 ms pieces from one second on: loudest, quietest (dB apart) and how many dips there were. */
    struct Swing { double top = 0.0, bottom = 1.0e9, apartDb = 0.0; int dips = 0; std::vector<double> levels; };

    Swing swingOf (const std::vector<float>& y)
    {
        Swing s;
        const size_t w = (size_t) (0.01 * rate);
        auto& levels = s.levels;
        for (size_t i = (size_t) rate; i + w <= y.size(); i += w)
        {
            const double level = rms (std::vector<float> (y.begin() + (long) i, y.begin() + (long) (i + w)));
            levels.push_back (level);
            s.top = std::max (s.top, level);
            s.bottom = std::min (s.bottom, level);
        }
        s.apartDb = db (s.top / std::max (s.bottom, 1.0e-12));
        // A dip: the level crosses the middle (in dB) on its way down.
        const double middle = std::sqrt (s.top * s.bottom);
        for (size_t i = 1; i < levels.size(); ++i)
            if (levels[i - 1] >= middle && levels[i] < middle)
                ++s.dips;
        return s;
    }

    /** The oscillator's wave as the effect makes it (for working the lamp and cells by themselves). */
    double waveAt (double phase)
    {
        const double s = std::sin (2.0 * pi * phase);
        return (s - 0.15 * s * s * s) / 0.85;
    }

    struct Range { std::array<double, lampvibe::numCells> least, most; double dimmest = 9.0, brightest = 0.0; };

    /** The cells' resistances over the last turn of the oscillator, once settled. */
    Range rangeAt (double hz, double intensity)
    {
        lampvibe::Works w;
        w.rest();
        Range r;
        r.least.fill (1.0e12);
        r.most.fill (0.0);
        const double dt = 1.0 / 6000.0;
        const int total = (int) (6000.0 * (8.0 / hz + 6.0)), from = total - (int) (6000.0 / hz);
        double phase = 0.0;
        for (int i = 0; i < total; ++i)
        {
            w.step (dt, waveAt (phase), hz, intensity);
            phase += hz * dt;
            phase -= std::floor (phase);
            if (i >= from)
            {
                for (int c = 0; c < lampvibe::numCells; ++c)
                {
                    r.least[(size_t) c] = std::min (r.least[(size_t) c], w.ohms (c));
                    r.most[(size_t) c] = std::max (r.most[(size_t) c], w.ohms (c));
                }
                r.dimmest = std::min (r.dimmest, w.glow);
                r.brightest = std::max (r.brightest, w.glow);
            }
        }
        return r;
    }
}

void lampVibeChecks (const Check& check)
{
    using namespace lampvibe;

    // ---- the lamp and the cells, held to the measured figures ----
    {
        Works w;
        w.rest();
        double worst = 0.0;
        for (int c = 0; c < numCells; ++c)
            worst = std::max (worst, std::abs (w.ohms (c) / restOhms[c] - 1.0));
        // Left alone at Intensity 0 for ten seconds it must still be there.
        for (int i = 0; i < 60000; ++i)
            w.step (1.0 / 6000.0, waveAt (i / 3000.0), 2.0, 0.0);
        for (int c = 0; c < numCells; ++c)
            worst = std::max (worst, std::abs (w.ohms (c) / restOhms[c] - 1.0));
        check (worst < 0.001 && std::abs (w.glow - restGlow) < 0.001,
               "lampvibe: with the lamp at its resting glow each cell sits at its measured average (405 k, 233 k, 290 k, 240 k), and stays there with Intensity at 0");

        const bool laws = Works::cellLaw (0) > 0.6 && Works::cellLaw (3) < 0.9;
        check (laws, "lampvibe: each cell's power law, worked out from its own measured average and lowest resistance, is a cadmium sulphide cell's ("
                         + num (Works::cellLaw (0), 2) + ", " + num (Works::cellLaw (1), 2) + ", " + num (Works::cellLaw (2), 2) + ", " + num (Works::cellLaw (3), 2) + "; 0.6 to 0.9)");

        const auto full = rangeAt (0.5, 1.0);
        double off = 0.0;
        bool underDark = true;
        for (int c = 0; c < numCells; ++c)
        {
            off = std::max (off, std::abs (full.least[(size_t) c] / leastOhms[c] - 1.0));
            underDark = underDark && full.most[(size_t) c] <= darkOhms[c] && full.most[(size_t) c] > 0.5 * darkOhms[c];
        }
        check (off < 0.1 && underDark,
               "lampvibe: Intensity full at the slowest speed takes each cell down to its measured lowest (12.7 k, 6.9 k, 7.7 k, 6.2 k; within "
                   + num (100.0 * off) + "%) and up towards, never past, its measured highest");
        check (full.brightest < 0.9 && full.dimmest > 300.0 / ratedKelvin,
               "lampvibe: flat out the lamp never reaches its rated heat (" + num (full.brightest * ratedKelvin, 0) + " K of " + num (ratedKelvin, 0)
                   + ": a 28 volt bulb on a 22 volt rail) and never goes cold (" + num (full.dimmest * ratedKelvin, 0) + " K at its dimmest)");

        const auto played = rangeAt (2.0, 0.7);
        check (played.least[1] > 5.0e3 && played.least[1] < 20.0e3 && played.most[1] > 250.0e3,
               "lampvibe: at Intensity 7 and 2 Hz the second cell swings from " + num (played.least[1] / 1000.0) + " k to " + num (played.most[1] / 1000.0)
                   + " k (a working unit was measured at about 10 k to 250 k or more)");

        // The sweep shrinks as the lamp is asked to move faster, though the oscillator swings wider.
        const auto slow = rangeAt (1.0, 0.7), fast = rangeAt (7.6, 0.7);
        const double slowOctaves = std::log2 (slow.most[1] / slow.least[1]), fastOctaves = std::log2 (fast.most[1] / fast.least[1]);
        check (swingAt (7.6) > swingAt (1.0) && fastOctaves < 0.7 * slowOctaves && fastOctaves > 1.5,
               "lampvibe: the filament cannot keep up at speed: the second cell sweeps " + num (slowOctaves) + " octaves at 1 Hz and " + num (fastOctaves)
                   + " at 7.6 Hz, though the oscillator swings wider the faster it runs");

        // More Intensity, more sweep, all the way up the knob.
        double last = 0.0, first = 0.0;
        bool grows = true;
        std::string steps;
        for (double intensity : { 0.1, 0.3, 0.5, 0.7, 0.9, 1.0 })
        {
            const auto r = rangeAt (2.0, intensity);
            const double octaves = std::log2 (r.most[1] / r.least[1]);
            grows = grows && octaves > last;
            last = octaves;
            if (first == 0.0) first = octaves;
            steps += (steps.empty() ? "" : ", ") + num (octaves);
        }
        check (grows && last > 3.0 * first, "lampvibe: every step up the Intensity knob widens the sweep at 2 Hz (the second cell's octaves at 1, 3, 5, 7, 9 and 10: " + steps + ")");
    }

    // ---- a cell falls fast and recovers slowly; the lamp heats faster than it cools ----
    {
        const double dt = 1.0 / 6000.0;
        Works w;
        w.rest();
        // The lamp is flashed: how long until the cell is half way (in octaves) to where it ends up?
        const double start = w.ohms (1);
        Works settle = w;
        for (int i = 0; i < 12000; ++i) settle.stepCurrent (dt, 9.0);
        const double low = settle.ohms (1), hotGlow = settle.glow;
        double fallMs = 0.0, heatMs = 0.0;
        for (int i = 0; i < 12000; ++i)
        {
            w.stepCurrent (dt, 9.0);
            if (fallMs == 0.0 && w.ohms (1) < std::sqrt (start * low)) fallMs = 1000.0 * (i + 1) * dt;
            if (heatMs == 0.0 && w.glow > 0.5 * (restGlow + hotGlow)) heatMs = 1000.0 * (i + 1) * dt;
        }
        // And let go, back to the resting current.
        double riseMs = 0.0, coolMs = 0.0;
        for (int i = 0; i < 60000; ++i)
        {
            w.stepCurrent (dt, Works::restCurrent());
            if (riseMs == 0.0 && w.ohms (1) > std::sqrt (start * low)) riseMs = 1000.0 * (i + 1) * dt;
            if (coolMs == 0.0 && w.glow < 0.5 * (restGlow + hotGlow)) coolMs = 1000.0 * (i + 1) * dt;
        }
        check (fallMs > 1.0 && riseMs > 2.0 * fallMs && riseMs < 500.0,
               "lampvibe: a cell's resistance is quick to fall and slow to recover (half way down " + num (fallMs) + " ms after the lamp is flashed, half way back "
                   + num (riseMs) + " ms after it is let go)");
        check (heatMs > 1.0 && coolMs > 1.5 * heatMs,
               "lampvibe: the filament heats faster than it cools (half way up in " + num (heatMs) + " ms, half way back in " + num (coolMs) + " ms)");
    }

    // ---- the four stages and the mixer, against the measured stage's formula ----
    {
        const double in = (47.0 / 69.0) * (1.0 + 3.9 / 1.2);                // the input resistors and the preamp
        const double chorus = 1.0 / 3.0;                                    // two 100 k into the 100 k Volume pot
        const double vibrato = (220.0 * 100.0 / 320.0) / (47.0 + 220.0 * 100.0 / 320.0);
        const double volume = LampVibe::volumeShare (8.5);

        double worstVibrato = 0.0, worstChorus = 0.0, low = 0.0, high = 0.0;
        for (double hz : { 60.0, 150.0, 400.0, 1000.0, 2500.0, 6000.0 })
        {
            std::complex<double> h (1.0, 0.0);
            for (int k = 0; k < numCells; ++k)
            {
                double re = 0.0, im = 0.0;
                stageAnswer (k, restOhms[k], hz, re, im);
                h *= std::complex<double> (re, im);
            }
            const auto x = sine (hz, 1.5, 0.01, rate);
            for (int mode = 0; mode < 2; ++mode)
            {
                auto fx = fresh (2.0f, 0.0f, mode);
                const auto y = run (*fx, x);
                const double got = strength (y, (size_t) (0.5 * rate), hz, rate) / 0.01;
                const double want = volume * in * (mode == 0 ? chorus * std::abs (1.0 + h) : vibrato * std::abs (h));
                (mode == 0 ? worstChorus : worstVibrato) = std::max (mode == 0 ? worstChorus : worstVibrato, std::abs (db (got / want)));
            }
            if (hz == 60.0)   low = std::abs (h);
            if (hz == 6000.0) high = std::abs (h);
        }
        check (worstVibrato < 0.1, "lampvibe: with the cells at rest, Vibrato is the four measured stages one after the other (within " + num (worstVibrato, 3) + " dB from 60 Hz to 6 kHz)");
        check (worstChorus < 0.15, "lampvibe: Chorus is the dry sound and the four stages through the mixer's two equal resistors, phase and all (within " + num (worstChorus, 3) + " dB)");
        check (db (high / low) > 1.5 && db (high / low) < 9.0,
               "lampvibe: the stages are not all-pass: with the cells at rest 6 kHz comes through " + num (db (high / low)) + " dB stronger than 60 Hz (each splitter's two sides are unequal and a capacitor sits in series with each cell)");
    }

    // ---- the character ----
    {
        const auto x = sine (1000.0, 5.0, 0.05, rate);

        auto fx = fresh (2.0f, 7.0f, 0);
        const auto c = swingOf (run (*fx, x));
        // The same shape comes round every turn of the oscillator: half a second at 2 Hz, 50 of the 10 ms pieces.
        double unlike = 0.0;
        for (size_t i = 100; i + 50 < c.levels.size(); ++i)
            unlike = std::max (unlike, std::abs (db (c.levels[i + 50] / c.levels[i])));
        check (c.apartDb > 6.0 && c.dips >= 7 && c.dips <= 17 && unlike < 1.0,
               "lampvibe: in Chorus a steady note swells and dips by " + num (c.apartDb) + " dB, the same shape every turn of the oscillator (" + std::to_string (c.dips)
                   + " dips in 4 seconds at 2 Hz: a notch passes the note on its way up and again on its way down)");

        fx = fresh (2.0f, 7.0f, 1);
        const auto vy = run (*fx, x);
        const auto v = swingOf (vy);
        // The pitch moves: the note's phase against a steady 1 kHz wanders.
        double least = 1.0e9, most = -1.0e9, before = 0.0, turns = 0.0;
        const size_t w = (size_t) (0.005 * rate);
        for (size_t i = (size_t) rate; i + w <= vy.size(); i += w)
        {
            double re = 0.0, im = 0.0;
            for (size_t j = 0; j < w; ++j)
            {
                const double a = 2.0 * pi * 1000.0 * (double) (i + j) / rate;
                re += vy[i + j] * std::cos (a);
                im += vy[i + j] * std::sin (a);
            }
            double angle = std::atan2 (im, re) / (2.0 * pi);
            if (i > (size_t) rate)
            {
                while (angle + turns - before > 0.5)  turns -= 1.0;
                while (angle + turns - before < -0.5) turns += 1.0;
            }
            before = angle + turns;
            least = std::min (least, before);
            most = std::max (most, before);
        }
        check (v.apartDb < 0.5 * c.apartDb && v.apartDb < 5.0 && most - least > 0.25,
               "lampvibe: in Vibrato the note's phase swings through " + num (360.0 * (most - least), 0) + " degrees (the pitch bends) while its level moves only "
                   + num (v.apartDb) + " dB (the stages' own throb)");

        fx = fresh (2.0f, 0.0f, 0);
        const auto still = swingOf (run (*fx, x));
        check (still.apartDb < 0.01, "lampvibe: Intensity at 0 is still (a steady note holds its level within " + num (still.apartDb, 3) + " dB)");

        // Unity: where the Volume knob starts, a guitar's low notes come out about as loud as they went in.
        fx = fresh (2.0f, 0.0f, 0);
        const auto u = run (*fx, sine (110.0, 2.0, 0.02, rate));
        const double unity = db (rms (u, (size_t) rate) / (0.02 / std::sqrt (2.0)));
        check (std::abs (unity) < 1.5, "lampvibe: where the Volume knob starts (8.5) a low note leaves Chorus about as loud as it went in (" + num (unity) + " dB)");
        check (LampVibe::volumeShare (0.0) == 0.0 && std::abs (LampVibe::volumeShare (10.0) - 1.0) < 1.0e-9 && LampVibe::volumeShare (5.0) < 0.25,
               "lampvibe: Volume is a log pot: silent at 0, everything the unit has at 10, about a sixth at half way");
    }

    // ---- loud notes and the extremes ----
    {
        // A quiet note comes through clean; a very loud one is flattened by the stages, more one way than the other.
        auto fx = fresh (2.0f, 0.0f, 1, 10.0f);
        const auto quiet = run (*fx, sine (220.0, 2.0, 0.05, rate));
        const double third = strength (quiet, (size_t) rate, 660.0, rate) / strength (quiet, (size_t) rate, 220.0, rate);
        const double second = strength (quiet, (size_t) rate, 440.0, rate) / strength (quiet, (size_t) rate, 220.0, rate);
        check (third < 0.005 && second < 0.005, "lampvibe: a guitar-sized note (0.4 volts) comes through nearly clean (harmonics " + num (db (std::max (second, third)), 0) + " dB down)");

        fx = fresh (2.0f, 0.0f, 1, 10.0f);
        const auto loud = run (*fx, sine (220.0, 2.0, 1.0, rate));
        const double loud2 = strength (loud, (size_t) rate, 440.0, rate) / strength (loud, (size_t) rate, 220.0, rate);
        const double loud3 = strength (loud, (size_t) rate, 660.0, rate) / strength (loud, (size_t) rate, 220.0, rate);
        float top = 0.0f;
        for (size_t i = (size_t) rate; i < loud.size(); ++i) top = std::max (top, std::abs (loud[i]));
        check (loud3 > 0.05 && loud2 > 0.005 && top < 0.5f,
               "lampvibe: a note far too loud for it is flattened by the stages (third harmonic " + num (db (loud3), 0) + " dB, second " + num (db (loud2), 0)
                   + " dB: the two ways are not alike), and never leaves louder than " + num (gainToDb (top)) + " dB");

        bool safe = true;
        float worst = 0.0f;
        for (float speed : { 0.5f, 7.6f })
            for (float intensity : { 0.0f, 10.0f })
                for (int mode = 0; mode < 2; ++mode)
                {
                    auto f = fresh (speed, intensity, mode, 10.0f);
                    const auto y = run (*f, sine (82.0, 3.0, 1.0, rate));
                    for (float s : y)
                    {
                        safe = safe && std::isfinite (s);
                        worst = std::max (worst, std::abs (s));
                    }
                }
        check (safe && worst < 0.6f, "lampvibe: nothing runs away at any setting with a full-scale note (never over " + num (gainToDb (worst)) + " dB)");
    }
}

} // namespace gigrig::fx
