#pragma once

#include <algorithm>
#include <cmath>

namespace gigrig::stomp
{

/*  The stomp page's tone and punch (Tom, 21 Dec 2026; docs/kick-pad.md, "The Stomp page"): a small EQ and a
    compressor inside the kick itself, so they are heard with the mixer off and on a festival direct out.

    Tuned for a kick, not a vocal: Low is a shelf under 90 Hz (the thump), Mid a bell anywhere from 150 to 800 Hz
    (Tom: "the cardboardy, weird kind of part of a kick drum", where a cut usually helps), High a shelf over 4 kHz
    (the beater). Punch is a compressor that holds the hit down and makes up the level, so the body's ring comes up
    under the hit: a fatter, more even thump that carries further on a small PA.

    All flat and Punch 0 is no shaping at all: KickPad does not call this, so the kick is sample for sample what
    every build before it made (a check, part kick). Plain C++, no JUCE; the audio thread only. */
struct Shaper
{
    static constexpr double lowHz = 90.0, highHz = 4000.0;
    static constexpr double midQ = 1.0;
    static constexpr float minMidHz = 150.0f, maxMidHz = 800.0f, maxDb = 12.0f;
    static constexpr double attackMs = 1.0, releaseMs = 40.0;       // quick enough to catch the hit, slow enough not to bend the 50 Hz wave

    struct Settings
    {
        float lowDb = 0.0f, midDb = 0.0f, midHz = 350.0f, highDb = 0.0f, punch = 0.0f;
        bool operator== (const Settings&) const = default;
        bool flat() const noexcept   { return lowDb == 0.0f && midDb == 0.0f && highDb == 0.0f && punch <= 0.0f; }
    };

    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        float run (float x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return (float) y;
        }

        void set (double nb0, double nb1, double nb2, double a0, double na1, double na2) noexcept
        {
            b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
        }

        // The cookbook's shelves (slope 1) and bell.
        void shelf (bool high, double hz, double db, double rate) noexcept
        {
            const double A = std::pow (10.0, db / 40.0), w = 6.283185307179586 * hz / rate;
            const double c = std::cos (w), alpha = std::sin (w) / 2.0 * std::sqrt (2.0), r = 2.0 * std::sqrt (A) * alpha;
            if (high)
                set (A * ((A + 1) + (A - 1) * c + r), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - r),
                     (A + 1) - (A - 1) * c + r, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - r);
            else
                set (A * ((A + 1) - (A - 1) * c + r), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - r),
                     (A + 1) + (A - 1) * c + r, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - r);
        }

        void bell (double hz, double db, double q, double rate) noexcept
        {
            const double A = std::pow (10.0, db / 40.0), w = 6.283185307179586 * hz / rate, alpha = std::sin (w) / (2.0 * q), c = std::cos (w);
            set (1 + alpha * A, -2 * c, 1 - alpha * A, 1 + alpha / A, -2 * c, 1 - alpha / A);
        }
    };

    /** Call when the settings or the rate change (cheap; KickPad checks once a block). Keeps the filters' memory. */
    void setUp (const Settings& s, double rate) noexcept
    {
        now = s;
        low.shelf (false, lowHz, s.lowDb, rate);
        mid.bell (std::clamp ((double) s.midHz, (double) minMidHz, (double) maxMidHz), s.midDb, midQ, rate);
        high.shelf (true, highHz, s.highDb, rate);
        attack = (float) std::exp (-1.0 / (attackMs * 0.001 * rate));
        release = (float) std::exp (-1.0 / (releaseMs * 0.001 * rate));

        // Punch 0..1: the threshold comes down from -6 to -30 dB of full scale at 4 : 1, and the level is made up
        // by about a third of what a hit at full scale loses, so a hard hit comes out a little quieter and the ring comes up under it.
        const float p = std::clamp (s.punch, 0.0f, 1.0f);
        thresholdDb = -6.0f - 24.0f * p;
        makeUp = std::pow (10.0f, (0.35f * -thresholdDb * (1.0f - 1.0f / ratio) * (p > 0.0f ? 1.0f : 0.0f)) / 20.0f);
        usePunch = p > 0.0f;
    }

    void reset() noexcept  { low.z1 = low.z2 = mid.z1 = mid.z2 = high.z1 = high.z2 = 0.0; env = 0.0f; }

    float run (float x) noexcept
    {
        if (now.lowDb != 0.0f)   x = low.run (x);
        if (now.midDb != 0.0f)   x = mid.run (x);
        if (now.highDb != 0.0f)  x = high.run (x);

        if (usePunch)
        {
            const float level = std::abs (x);
            env = level > env ? level + attack * (env - level) : level + release * (env - level);
            const float overDb = env > 1.0e-6f ? 20.0f * std::log10 (env) - thresholdDb : -200.0f;
            const float cutDb = overDb > 0.0f ? overDb * (1.0f - 1.0f / ratio) : 0.0f;
            lastCutDb = std::max (lastCutDb, cutDb);
            x *= std::pow (10.0f, -cutDb / 20.0f) * makeUp;
        }

        return x;
    }

    Settings now;
    Biquad low, mid, high;
    float attack = 0, release = 0, env = 0, thresholdDb = -6, makeUp = 1, lastCutDb = 0;
    static constexpr float ratio = 4.0f;
    bool usePunch = false;
};

} // namespace gigrig::stomp
