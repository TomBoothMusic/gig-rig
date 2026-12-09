#pragma once

// A made-up but realistic raw guitar for checks, shared by the bass (bass9) and the chord
// bass (chordbass), which is the same bass following only the lowest note. Checks only:
// nothing here runs in the rig.

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace gigrig::fx::bass9::made
{
    constexpr double rate = 96000.0;
    constexpr double twoPi = 6.283185307179586;

    // ---- a made-up but realistic raw guitar, to catch what plain tones do not ----
    // Stiff strings (harmonics a little sharp), every harmonic dying at its own rate and
    // beating slowly against a twin, a pick click, hiss and mains hum. The first version of
    // the bass passed every plain-tone check and still ticked about 100 times a second on this.
    struct Played { double start, hz, level, stop; };

    inline void addPlayed (std::vector<float>& x, const Played& n, unsigned seed)
    {
        std::mt19937 random (seed);
        std::uniform_real_distribution<double> any (0.0, 1.0);
        const size_t from = (size_t) (n.start * rate);

        for (int h = 1; h <= 40; ++h)
        {
            const double f = h * n.hz * std::sqrt (1.0 + 1.2e-4 * h * h);
            if (f > 9000.0)
                break;

            const double a = n.level * std::abs (std::sin (3.14159265 * h * 0.13)) * (std::abs (std::sin (3.14159265 * h * 0.22)) + 0.15)
                             / std::pow ((double) h, 1.1);
            const double dying = 0.7 + 0.22 * h, phase = twoPi * any (random), twin = (any (random) - 0.5) * 0.3;

            for (size_t i = from; i < x.size(); ++i)
            {
                const double t = (double) (i - from) / rate;
                double env = std::exp (-dying * t) * std::min (1.0, t / 0.0015);
                if (t > n.stop - n.start)
                    env *= std::exp (-(t - (n.stop - n.start)) / 0.012);
                if (env < 1.0e-6 && t > 0.01)
                    break;

                x[i] += (float) (a * env * (std::sin (twoPi * f * t + phase) + 0.25 * std::sin (twoPi * (f + twin) * t + 1.3 * phase)));
            }
        }

        std::normal_distribution<double> noise (0.0, 1.0);
        double click = 0.0;
        for (size_t i = from; i < std::min (x.size(), from + (size_t) (0.003 * rate)); ++i)
        {
            click += 0.2 * (noise (random) - click);
            x[i] += (float) (0.25 * n.level * click * std::exp (-(double) (i - from) / rate / 0.0008));
        }
    }

    inline std::vector<float> played (const std::vector<Played>& notes, double seconds, bool hissAndHum)
    {
        std::vector<float> x ((size_t) (seconds * rate), 0.0f);
        unsigned seed = 11;
        for (const auto& n : notes)
            addPlayed (x, n, seed++);

        if (hissAndHum)
        {
            std::mt19937 random (5);
            std::normal_distribution<double> hiss (0.0, 0.0004);
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double t = (double) i / rate;
                x[i] += (float) (hiss (random) + 0.0006 * (std::sin (twoPi * 50.0 * t) + 0.5 * std::sin (twoPi * 150.0 * t + 1.0)
                                                           + 0.25 * std::sin (twoPi * 250.0 * t + 2.0)));
            }
        }

        return x;
    }
}
