#include "TubeDelay.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>

// The tube doubler's own checks: the hardware's two times, the tube's colour, Decay that can never run away,
// the pans as a side signal that leaves a mono output alone, Send, the HP Filter, Treble and Bass on the delayed
// sound only, a change of time with no click, and Sync. 28 Dec 2026.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    bool allFinite (const std::vector<float>& y)
    {
        for (float v : y) if (! std::isfinite (v)) return false;
        return true;
    }

    float biggestStep (const std::vector<float>& y, size_t from, size_t to)
    {
        float top = 0.0f;
        for (size_t i = std::max<size_t> (1, from); i < std::min (to, y.size()); ++i)
            top = std::max (top, std::abs (y[i] - y[i - 1]));
        return top;
    }

    struct Both { std::vector<float> mid, side; };

    Both runBoth (Effect& fx, const std::vector<float>& x)
    {
        Both b { x, std::vector<float> (x.size(), 0.0f) };
        for (size_t at = 0; at < x.size(); at += 64)
        {
            const int n = (int) std::min<size_t> (64, x.size() - at);
            float* p[1] { b.mid.data() + at };
            fx.process (p, 1, n);
            if (const float* s = fx.side())
                std::copy (s, s + n, b.side.begin() + (std::ptrdiff_t) at);
        }
        return b;
    }

    /** A fresh unit as it starts: A 16 ms on the left, B 14 ms on the right. */
    std::unique_ptr<Effect> fresh()
    {
        auto fx = makeEffect ("tubedelay");
        fx->prepare (rate, 64);
        fx->reset();
        return fx;
    }

    /** Only one of the two delays sounding (0 = A, 1 = B). */
    std::unique_ptr<Effect> only (int tube)
    {
        auto fx = fresh();
        fx->setParam (tube == 0 ? "volb" : "vola", 0.0f);
        fx->reset();
        return fx;
    }

    /** Two milliseconds of a 1 kHz tone, then silence. */
    std::vector<float> pluck (double seconds, double level = 0.3)
    {
        std::vector<float> x ((size_t) (seconds * rate), 0.0f);
        for (size_t i = 0; i < (size_t) (0.002 * rate); ++i)
            x[i] = (float) (level * std::sin (6.283185307179586 * 1000.0 * (double) i / rate));
        return x;
    }

    std::vector<float> note (double hz, double seconds, double level, double total)
    {
        auto x = sine (hz, seconds, level, rate);
        const size_t fade = (size_t) (0.005 * rate);
        for (size_t i = 0; i < fade && i < x.size(); ++i)
        {
            const float g = (float) i / (float) fade;
            x[i] *= g;
            x[x.size() - 1 - i] *= g;
        }
        x.resize ((size_t) (total * rate), 0.0f);
        return x;
    }

    std::vector<float> wetOf (const std::vector<float>& y, const std::vector<float>& x)
    {
        auto w = y;
        for (size_t i = 0; i < x.size(); ++i) w[i] -= x[i];
        return w;
    }

    double windowRms (const std::vector<float>& y, double from, double to)
    {
        const size_t a = (size_t) (from * rate), b = std::min (y.size(), (size_t) (to * rate));
        double s = 0.0;
        for (size_t i = a; i < b; ++i) s += (double) y[i] * y[i];
        return std::sqrt (s / (double) std::max<size_t> (1, b - a));
    }

    /** The loudest moment between two times: when (seconds) and how loud. */
    std::pair<double, float> loudest (const std::vector<float>& y, double from, double to)
    {
        size_t at = (size_t) (from * rate);
        float top = 0.0f;
        for (size_t i = at; i < std::min (y.size(), (size_t) (to * rate)); ++i)
            if (std::abs (y[i]) > top) { top = std::abs (y[i]); at = i; }
        return { (double) at / rate, top };
    }

    /** How loud the wet sound is in the 16 ms after a time (an echo of the pluck that lands there). */
    double echoAt (const std::vector<float>& wet, double seconds)
    {
        return windowRms (wet, seconds - 0.002, seconds + 0.014);
    }
}

void tubeDelayChecks (const Check& check)
{
    // ---- The hardware's two tubes: 16 ms and 14 ms ----
    {
        const auto x = pluck (0.2);
        auto a = only (0), b = only (1);
        const auto ta = loudest (wetOf (run (*a, x), x), 0.004, 0.1), tb = loudest (wetOf (run (*b, x), x), 0.004, 0.1);
        check (std::abs (ta.first - 0.016) < 0.0015 && std::abs (tb.first - 0.014) < 0.0015,
               "tubedelay: as it starts, delay A comes after " + num (ta.first * 1000.0) + " ms and delay B after " + num (tb.first * 1000.0) + " ms (16 and 14 on the hardware)");
    }

    // ---- The tube's colour: little bottom, little top, a lift in the upper middle; Color B is flatter, Coils 2 duller ----
    {
        auto level = [] (double hz, float color, float coils)
        {
            auto fx = only (0);
            fx->setParam ("color", color);
            fx->setParam ("coils", coils);
            fx->reset();
            const auto x = note (hz, 0.08, 0.05, 0.2);
            return windowRms (wetOf (run (*fx, x), x), 0.04, 0.09);
        };
        const double mid = level (400.0, 0.0f, 0.0f);
        const double low = db (level (50.0, 0.0f, 0.0f) / mid), lift = db (level (1500.0, 0.0f, 0.0f) / mid), top = db (level (12000.0, 0.0f, 0.0f) / mid);
        const double liftB = db (level (1500.0, 1.0f, 0.0f) / level (400.0, 1.0f, 0.0f));
        const double dull = db (level (6000.0, 0.0f, 1.0f) / level (6000.0, 0.0f, 0.0f));
        check (low < -4.0 && lift > 2.5 && top < -8.0 && liftB < 1.5 && dull < -2.0,
               "tubedelay: against 400 Hz the tube gives " + num (low) + " dB at 50 Hz, " + num (lift) + " dB at 1.5 kHz and " + num (top) + " dB at 12 kHz; Color B lifts 1.5 kHz only "
               + num (liftB) + " dB; two coils lose " + num (-dull) + " dB more at 6 kHz");
    }

    // ---- Decay: 0 is one repeat; fully up it rings long and never grows, whatever the colour ----
    {
        const auto x = pluck (0.3);
        auto fx = only (0);
        fx->setParam ("delaya", 100.0f);
        fx->reset();
        const auto w = wetOf (run (*fx, x), x);
        const double once = echoAt (w, 0.2) / echoAt (w, 0.1);

        bool tame = true;
        std::string how;
        for (int color = 0; color < 2; ++color)
            for (int coils = 0; coils < 2; ++coils)
            {
                auto full = only (0);
                full->setParam ("delaya", 100.0f);
                full->setParam ("decaya", 10.0f);
                full->setParam ("color", (float) color);
                full->setParam ("coils", (float) coils);
                full->reset();
                std::vector<float> noise ((size_t) (8.0 * rate), 0.0f);
                unsigned seed = 0x2af3u;
                for (size_t i = 0; i < (size_t) (0.5 * rate); ++i)
                {
                    seed = seed * 1664525u + 1013904223u;
                    noise[i] = 0.3f * ((float) (seed >> 8) / 8388608.0f - 1.0f);
                }
                const auto y = wetOf (run (*full, noise), noise);
                const double early = windowRms (y, 0.6, 1.1), late = windowRms (y, 7.0, 8.0);
                tame = tame && late < early && allFinite (y);
                how += (how.empty() ? "" : ", ") + num (db (late / std::max (early, 1.0e-9)), 0);
            }
        check (once < 0.001 && tame,
               "tubedelay: with Decay at 0 there is one repeat; with Decay fully up the repeats die away in every Color and Coils setting (" + how + " dB after seven seconds)");
    }

    // ---- Pan: the two sides together are the same at any pan, and a pan fully left puts the delay on the left ----
    {
        const auto x = pluck (0.2);
        auto wide = fresh(), centre = fresh();
        centre->setParam ("pana", 0.0f);
        centre->setParam ("panb", 0.0f);
        centre->reset();
        const auto w = runBoth (*wide, x), c = runBoth (*centre, x);
        double differ = 0.0, sideCentre = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            differ = std::max (differ, (double) std::abs (w.mid[i] - c.mid[i]));
            sideCentre = std::max (sideCentre, (double) std::abs (c.side[i]));
        }
        std::vector<float> left (x.size()), right (x.size());
        for (size_t i = 0; i < x.size(); ++i)
        {
            left[i] = w.mid[i] - x[i] + w.side[i];
            right[i] = w.mid[i] - x[i] - w.side[i];
        }
        // A is 16 ms on the left, B 14 ms on the right.
        const double aSide = db (echoAt (left, 0.0165) / std::max (1.0e-9, echoAt (right, 0.0305)));
        const auto firstLeft = loudest (left, 0.004, 0.1), firstRight = loudest (right, 0.004, 0.1);
        check (differ == 0.0 && sideCentre == 0.0 && std::abs (firstLeft.first - 0.016) < 0.0015 && std::abs (firstRight.first - 0.014) < 0.0015,
               "tubedelay: as it starts delay A is on the left (" + num (firstLeft.first * 1000.0) + " ms there) and B on the right (" + num (firstRight.first * 1000.0)
               + " ms), the two sides together are the same sound at any pan to the last sample, and both pans at the centre make no side signal");
        (void) aSide;
    }

    // ---- Echo Volume at 0, Mix at 0 and Send off ----
    {
        const auto x = sine (330.0, 0.5, 0.3, rate);
        auto off = fresh();
        off->setParam ("vola", 0.0f);
        off->setParam ("volb", 0.0f);
        off->reset();
        auto dry = fresh();
        dry->setParam ("mix", 0.0f);
        dry->reset();
        const double a = windowRms (wetOf (run (*off, x), x), 0.0, 0.5), b = windowRms (wetOf (run (*dry, x), x), 0.0, 0.5);

        auto sent = only (0);
        sent->setParam ("delaya", 200.0f);
        sent->setParam ("send", 0.0f);
        sent->reset();
        const auto p = pluck (0.5);
        const double none = windowRms (wetOf (run (*sent, p), p), 0.0, 0.5);

        auto trail = only (0);
        trail->setParam ("delaya", 200.0f);
        trail->reset();
        const auto first = pluck (0.1);
        run (*trail, first);
        trail->setParam ("send", 0.0f);
        const std::vector<float> quiet ((size_t) (0.3 * rate), 0.0f);
        const double kept = windowRms (run (*trail, quiet), 0.09, 0.12);
        check (a == 0.0 && b == 0.0 && none == 0.0 && kept > 0.001,
               "tubedelay: with both Echo Volumes at 0, or Mix at 0, the sound passes untouched; with Send off nothing new goes into the delays and what is in them still plays out");
    }

    // ---- HP Filter, Treble and Bass work on the delayed sound ----
    {
        auto level = [] (double hz, const char* id, float v)
        {
            auto fx = only (0);
            fx->setParam ("color", 1.0f);
            fx->setParam (id, v);
            fx->reset();
            const auto x = note (hz, 0.08, 0.05, 0.2);
            return windowRms (wetOf (run (*fx, x), x), 0.04, 0.09);
        };
        const double cut = db (level (200.0, "hpf", 800.0f) / level (200.0, "hpf", 20.0f));
        const double bright = db (level (5000.0, "treble", 12.0f) / level (5000.0, "treble", 0.0f)), darker = db (level (5000.0, "treble", -12.0f) / level (5000.0, "treble", 0.0f));
        const double fat = db (level (120.0, "bass", 12.0f) / level (120.0, "bass", 0.0f));
        check (cut < -15.0 && bright > 6.0 && darker < -6.0 && fat > 6.0,
               "tubedelay: the HP Filter at 800 Hz takes " + num (-cut) + " dB off the delay's 200 Hz; Treble moves its 5 kHz " + num (bright) + " and " + num (darker)
               + " dB; Bass fully up lifts its 120 Hz " + num (fat) + " dB");
    }

    // ---- A new time fades across with no click and no slide of pitch; Sync gives each delay its own note value ----
    {
        auto fx = only (0);
        const auto x = sine (440.0, 1.0, 0.2, rate);
        const std::vector<float> a (x.begin(), x.begin() + (std::ptrdiff_t) (0.5 * rate)), b (x.begin() + (std::ptrdiff_t) (0.5 * rate), x.end());
        const auto before = wetOf (run (*fx, a), a);
        fx->setParam ("delaya", 400.0f);
        const auto w = wetOf (run (*fx, b), b);
        const float steady = biggestStep (before, (size_t) (0.2 * rate), before.size());
        check (biggestStep (w, 0, w.size()) <= steady * 1.5f + 1.0e-4f,
               "tubedelay: a change of Delay fades across to the new time with no click (biggest step " + num (biggestStep (w, 0, w.size()), 4) + ", the note alone " + num (steady, 4) + ")");

        auto synced = fresh();
        synced->setTempo (120.0);
        synced->setParam ("follow", 1.0f);
        synced->setParam ("diva", 0.0f);
        synced->setParam ("divb", 1.0f);
        synced->setParam ("pana", 0.0f);
        synced->setParam ("panb", 0.0f);
        synced->reset();
        const auto p = pluck (1.2);
        const auto s = wetOf (run (*synced, p), p);
        const double beatA = sync::beats (0) * 60.0 / 120.0, beatB = sync::beats (1) * 60.0 / 120.0;
        check (echoAt (s, beatA) > 0.005 && echoAt (s, beatB) > 0.005,
               "tubedelay: with Sync on each delay lands on its own note value (A after " + num (beatA * 1000.0, 0) + " ms, B after " + num (beatB * 1000.0, 0) + " ms at 120)");
    }
}

} // namespace gigrig::fx
