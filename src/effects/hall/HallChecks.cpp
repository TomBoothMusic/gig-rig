#include "HallReverb.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>
#include <random>

// The hall reverb's own checks (the standard ones in EffectChecks.cpp run on it too). Written with it, 18 Dec 2026.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;

    std::vector<float> noise (double seconds, double level, int seed = 1)
    {
        std::mt19937 g ((unsigned) seed);
        std::normal_distribution<float> d (0.0f, (float) level);
        std::vector<float> v ((size_t) (seconds * rate));
        for (auto& x : v) x = d (g);
        return v;
    }

    /** The effect's sound with the dry sound taken away. */
    std::vector<float> wetOf (Effect& fx, const std::vector<float>& x)
    {
        auto y = run (fx, x);
        for (size_t i = 0; i < x.size(); ++i) y[i] -= x[i];
        return y;
    }

    double windowRms (const std::vector<float>& y, double from, double to)
    {
        const size_t a = (size_t) (from * rate), b = std::min (y.size(), (size_t) (to * rate));
        double s = 0.0;
        for (size_t i = a; i < b; ++i) s += (double) y[i] * y[i];
        return std::sqrt (s / (double) std::max<size_t> (1, b - a));
    }

    /** Seconds from 'start' until the sound in 10 ms windows has fallen 60 dB under its first window. */
    double ringSeconds (const std::vector<float>& y, double start)
    {
        const double ref = windowRms (y, start, start + 0.01);
        for (double t = start; t + 0.01 < (double) y.size() / rate; t += 0.01)
            if (windowRms (y, t, t + 0.01) < ref * 1.0e-3)
                return t - start;
        return 99.0;
    }

    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    /** When the wet sound of a click first gets within 40 dB of its loudest, in seconds. */
    double firstArrival (Effect& fx)
    {
        fx.reset();
        std::vector<float> x ((size_t) (0.5 * rate), 0.0f);
        x[0] = 0.5f;
        const auto y = wetOf (fx, x);
        float top = 0.0f;
        for (float v : y) top = std::max (top, std::abs (v));
        for (size_t i = 0; i < y.size(); ++i)
            if (std::abs (y[i]) > top * 0.01f)
                return (double) i / rate;
        return 99.0;
    }

    /** Runs the effect in blocks of 64 and gives its two sides: the sound through the chain plus and minus its side signal (Width). */
    struct Sides { std::vector<float> left, right, mid; bool any = false; };
    Sides sidesOf (Effect& fx, const std::vector<float>& x)
    {
        Sides s;
        s.mid = x;
        s.left.resize (x.size());
        s.right.resize (x.size());

        for (size_t at = 0; at < x.size(); at += 64)
        {
            const int n = (int) std::min<size_t> (64, x.size() - at);
            float* p = s.mid.data() + at;
            fx.process (&p, 1, n);
            const float* sd = fx.side();
            s.any = s.any || sd != nullptr;

            for (int i = 0; i < n; ++i)
            {
                s.left[at + (size_t) i] = p[i] + (sd != nullptr ? sd[i] : 0.0f);
                s.right[at + (size_t) i] = p[i] - (sd != nullptr ? sd[i] : 0.0f);
            }
        }

        return s;
    }
}

void hallChecks (const Check& check)
{
    auto fx = makeEffect ("hall");
    fx->prepare (rate, 64);

    // ---- Decay is the time in seconds, near enough, and Low x makes the lows ring longer ----
    const auto ring = [&] (float decay)
    {
        fx->setParam ("reverb", 10.0f);
        fx->setParam ("decay", decay);
        fx->reset();
        auto x = noise (0.3, 0.1);
        x.resize ((size_t) (14.0 * rate), 0.0f);
        return ringSeconds (wetOf (*fx, x), 0.33);
    };

    const double shortRing = ring (1.0f), middle = ring (2.4f), longRing = ring (6.0f);
    check (middle > 2.4 * 0.7 && middle < 2.4 * 1.2 && shortRing < middle * 0.6 && longRing > middle * 1.8,
           "hall: Decay is the tail's time in seconds (1, 2.4 and 6 s ring " + num (shortRing, 2) + ", " + num (middle, 2) + " and " + num (longRing, 2) + " s)");
    fx->setParam ("decay", 2.4f);

    const auto lowRing = [&] (float lowx)
    {
        fx->setParam ("lowx", lowx);
        fx->reset();
        auto x = sine (110.0, 0.4, 0.2, rate);
        x.resize ((size_t) (10.0 * rate), 0.0f);
        return ringSeconds (wetOf (*fx, x), 0.42);
    };

    const double lowShort = lowRing (0.6f), lowLong = lowRing (1.8f);
    fx->setParam ("lowx", 1.2f);
    check (lowLong > lowShort * 1.8, "hall: Low x sets how long the lows ring against the middle (a low note rings " + num (lowShort, 2) + " s at 0.6x and "
                                     + num (lowLong, 2) + " s at 1.8x)");

    // ---- how loud: at its starting setting well under the sound, and about level with it at Reverb 10 ----
    const auto wetDb = [&] (float reverb)
    {
        fx->setParam ("reverb", reverb);
        fx->reset();
        const auto x = noise (4.0, 0.1, 3);
        const auto y = wetOf (*fx, x);
        return db (windowRms (y, 3.0, 4.0) / windowRms (x, 3.0, 4.0));
    };

    const double start = wetDb (3.0f), full = wetDb (10.0f);
    check (start > -20.0 && start < -9.0 && full > -7.0 && full < 2.0,
           "hall: the reverb is " + num (start) + " dB under the sound at its starting setting and " + num (full) + " dB at Reverb 10");

    fx->setParam ("reverb", 0.0f);
    fx->reset();
    {
        const auto x = sine (196.0, 0.6, 0.1, rate);
        const auto y = run (*fx, x);
        double diff = 0.0;
        for (size_t i = 0; i < x.size(); ++i) diff = std::max (diff, (double) std::abs (y[i] - x[i]));
        check (diff == 0.0, "hall: Reverb at 0 leaves the sound exactly as it was");
    }
    fx->setParam ("reverb", 10.0f);

    // ---- Pre-delay: nothing of the reverb comes before it ----
    {
        fx->setParam ("predelay", 120.0f);
        const double arrives = firstArrival (*fx);
        fx->setParam ("predelay", 0.0f);
        const double straight = firstArrival (*fx);
        fx->setParam ("predelay", 25.0f);
        check (arrives > 0.120 && arrives < 0.135 && straight < 0.015,
               "hall: with Pre-delay at 120 ms the reverb starts " + num (arrives * 1000.0) + " ms after the sound (" + num (straight * 1000.0) + " ms at 0)");
    }

    // ---- Space and Size: the first reflections come sooner in a Chamber and later in a Church; Early sets how loud they are ----
    {
        fx->setParam ("predelay", 0.0f);
        fx->setParam ("early", 10.0f);
        double when[3] {};
        for (int s = 0; s < 3; ++s)
        {
            fx->setParam ("space", (float) s);
            when[s] = firstArrival (*fx);
        }
        fx->setParam ("space", 0.0f);
        fx->setParam ("size", 0.0f);
        const double small = firstArrival (*fx);
        fx->setParam ("size", 10.0f);
        const double big = firstArrival (*fx);
        fx->setParam ("size", 5.0f);
        check (when[1] < when[0] && when[0] < when[2] && small < when[0] && big > when[0],
               "hall: the first reflection comes " + num (when[1] * 1000.0) + " ms after the sound in a Chamber, " + num (when[0] * 1000.0) + " ms in a Hall and "
               + num (when[2] * 1000.0) + " ms in a Church; Size 0 to 10 moves a Hall's from " + num (small * 1000.0) + " to " + num (big * 1000.0) + " ms");

        const auto firstPart = [&] (float early)
        {
            fx->setParam ("early", early);
            fx->reset();
            std::vector<float> x ((size_t) (0.3 * rate), 0.0f);
            x[0] = 0.5f;
            return windowRms (wetOf (*fx, x), 0.0, 0.06);
        };
        const double none = firstPart (0.0f), lots = firstPart (10.0f);
        fx->setParam ("early", 4.0f);
        fx->setParam ("predelay", 25.0f);
        check (lots > none * 1.5, "hall: Early brings the first reflections up (the first 60 ms are " + num (db (lots / none)) + " dB louder at 10 than at 0)");
    }

    // ---- a change of Size or Space while it rings: the tail fades out and back in, never a burst ----
    {
        fx->reset();
        auto x = noise (0.5, 0.1, 5);
        x.resize ((size_t) (1.0 * rate), 0.0f);
        auto y = run (*fx, std::vector<float> (x.begin(), x.begin() + (long) (0.7 * rate)));
        fx->setParam ("space", 2.0f);
        fx->setParam ("size", 9.0f);
        const auto after = run (*fx, std::vector<float> (x.begin() + (long) (0.7 * rate), x.end()));
        y.insert (y.end(), after.begin(), after.end());
        float before = 0.0f, during = 0.0f;
        for (size_t i = (size_t) (0.5 * rate); i < (size_t) (0.7 * rate); ++i) before = std::max (before, std::abs (y[i]));
        for (size_t i = (size_t) (0.7 * rate); i < y.size(); ++i) during = std::max (during, std::abs (y[i]));
        check (during <= before && during > 0.0f, "hall: a change of Space and Size while it rings fades the tail round it (loudest after the change "
                                                  + num (db (during / before)) + " dB against just before)");
        fx->setParam ("space", 0.0f);
        fx->setParam ("size", 5.0f);
    }

    // ---- Width (stereo, second round 18 Dec 2026): 0 is the mono reverb with no side signal at all; turned up, the two sides
    //      differ, are as loud as each other, and together are still the mono reverb to the last sample ----
    {
        auto fresh = makeEffect ("hall");       // every setting where it starts
        fresh->prepare (rate, 64);
        auto* const fx = fresh.get();
        fx->setParam ("reverb", 10.0f);
        fx->setParam ("width", 0.0f);
        fx->reset();
        auto x = noise (1.0, 0.1, 7);
        x.resize ((size_t) (2.0 * rate), 0.0f);
        const auto mono = sidesOf (*fx, x);

        // A second reverb for Width up, so both start from the same place in their delay lines: a line read between two samples
        // rounds by where its writing has got to, so one reverb played twice is the same sound only to about 150 dB under
        // (the Windows build of 18 Dec 2026 failed on exactly that; on Linux the two happened to fall alike).
        auto second = makeEffect ("hall");
        second->prepare (rate, 64);
        second->setParam ("reverb", 10.0f);
        second->setParam ("width", 10.0f);
        second->reset();
        const auto wide = sidesOf (*second, x);

        double sumGap = 0.0, lr = 0.0, ll = 0.0, rr = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            sumGap = std::max (sumGap, (double) std::abs (wide.mid[i] - mono.mid[i]));
            const double l = wide.left[i] - x[i], r = wide.right[i] - x[i];
            lr += l * r; ll += l * l; rr += r * r;
        }

        const double alike = lr / std::sqrt (std::max (ll * rr, 1.0e-30));
        check (! mono.any && mono.left == mono.mid, "hall: Width at 0 is the mono reverb and makes no side signal");
        check (wide.any && sumGap == 0.0, "hall: with Width up, the two sides together are the mono reverb to the last sample");
        check (std::abs (alike) < 0.35 && std::abs (db (std::sqrt (ll / rr))) < 2.0,
               "hall: at full Width the left and right reverbs are different sounds, as loud as each other (alike " + num (alike, 2)
               + " where 1 is the same sound, left " + num (db (std::sqrt (ll / rr))) + " dB against right)");

        // Width moved while it rings: no click on either side.
        fx->setParam ("width", 0.0f);
        fx->reset();
        const auto tone = sine (330.0, 1.5, 0.3, rate);
        auto a = sidesOf (*fx, std::vector<float> (tone.begin(), tone.begin() + (long) (0.8 * rate)));
        fx->setParam ("width", 10.0f);
        auto b = sidesOf (*fx, std::vector<float> (tone.begin() + (long) (0.8 * rate), tone.begin() + (long) (1.1 * rate)));
        fx->setParam ("width", 0.0f);
        auto c = sidesOf (*fx, std::vector<float> (tone.begin() + (long) (1.1 * rate), tone.end()));
        a.left.insert (a.left.end(), b.left.begin(), b.left.end());
        a.left.insert (a.left.end(), c.left.begin(), c.left.end());
        double jump = 0.0, usual = 0.0;
        for (size_t i = (size_t) (0.5 * rate); i + 1 < a.left.size(); ++i)
        {
            const double step = std::abs ((a.left[i + 1] - tone[i + 1]) - (a.left[i] - tone[i]));
            (i < (size_t) (0.79 * rate) ? usual : jump) = std::max (i < (size_t) (0.79 * rate) ? usual : jump, step);
        }
        check (jump < usual * 3.0, "hall: Width turned up and down while it rings never clicks (the biggest step in the left reverb is "
                                   + num (jump / usual, 2) + " times the biggest before Width moved)");
    }

    // ---- everything at full with a loud held note stays under control ----
    {
        for (const char* id : { "reverb", "early", "mod", "diff", "size" }) fx->setParam (id, 10.0f);
        fx->setParam ("decay", 12.0f);
        fx->setParam ("lowx", 2.0f);
        fx->setParam ("tone", 10.0f);
        fx->setParam ("space", 2.0f);
        fx->reset();
        auto loud = sine (220.0, 3.0, 0.9, rate);
        loud.resize ((size_t) (5.0 * rate), 0.0f);
        const auto r = run (*fx, loud);
        float top = 0.0f;
        bool finite = true;
        for (float v : r) { top = std::max (top, std::abs (v)); finite = finite && std::isfinite (v); }
        check (finite && top < 4.0f, "hall: everything at full with a loud held note stays under control (peak " + num (db (top)) + " dB)");
    }
}

} // namespace gigrig::fx
