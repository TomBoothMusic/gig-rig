#include "DynDelay.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>

// The dynamic digital delay's own checks. The time, the repeats and Sync are the delays' shared checks (delayChecks in
// EffectChecks.cpp); these hold what the unit is known for, each as its owner's manual describes it: ducking and
// gating (DYN, TRIG), the feedback filters that leave the first echo alone, the chorus, and the echo's pan. 28 Dec 2026.

namespace gigrig::fx
{

void delayChecks (const std::string& id, const Check&);

using namespace test;

namespace
{
    constexpr double rate = 96000.0;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    struct Both { std::vector<float> mid, side; };

    /** Runs a signal through in blocks of 64 and keeps the side signal too (silence where the effect made none). */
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

    std::unique_ptr<Effect> fresh (double timeMs, double feedback)
    {
        auto fx = makeEffect ("dyndelay");
        fx->prepare (rate, 64);
        fx->setParam ("follow", 0.0f);
        fx->setParam ("time", (float) timeMs);
        fx->setParam ("feedback", (float) feedback);
        fx->setParam ("mix", 100.0f);
        fx->reset();
        return fx;
    }

    double windowRms (const std::vector<float>& y, double from, double to)
    {
        const size_t a = (size_t) (from * rate), b = std::min (y.size(), (size_t) (to * rate));
        double s = 0.0;
        for (size_t i = a; i < b; ++i) s += (double) y[i] * y[i];
        return std::sqrt (s / (double) std::max<size_t> (1, b - a));
    }

    /** A note of `seconds`, then silence up to `total`. */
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
}

void dynDelayChecks (const Check& check)
{
    delayChecks ("dyndelay", check);

    // ---- Mix at 0, and every MOD key off: the sound exactly as it was, and no side signal ----
    {
        auto fx = fresh (250.0, 40.0);
        fx->setParam ("mix", 0.0f);
        fx->reset();
        const auto x = note (220.0, 0.3, 0.5, 1.0);
        const auto y = runBoth (*fx, x);
        double worst = 0.0, sideTop = 0.0;
        for (size_t i = 0; i < x.size(); ++i) { worst = std::max (worst, (double) std::abs (y.mid[i] - x[i])); sideTop = std::max (sideTop, (double) std::abs (y.side[i])); }
        check (worst == 0.0 && sideTop == 0.0, "dyndelay: with Mix at 0 the sound passes untouched, to the last sample, and nothing is sent to the sides");
    }

    // ---- The feedback filters colour the repeats only: the first echo comes back as it went in ----
    {
        const auto x = note (6000.0, 0.1, 0.5, 1.2);
        auto open = fresh (250.0, 60.0), dark = fresh (250.0, 60.0);
        dark->setParam ("fbhigh", 3.0f);        // 2 kHz
        dark->reset();
        const auto a = wetOf (run (*open, x), x), b = wetOf (run (*dark, x), x);
        const double first = db (windowRms (b, 0.26, 0.34) / windowRms (a, 0.26, 0.34));
        const double second = db (windowRms (b, 0.51, 0.59) / windowRms (a, 0.51, 0.59));
        const double third = db (windowRms (b, 0.76, 0.84) / windowRms (a, 0.76, 0.84));
        check (std::abs (first) < 0.2, "dyndelay: HIGH at 2 kHz leaves the first echo of a 6 kHz note alone (" + num (first, 2) + " dB)");
        check (second < -6.0 && third < second - 6.0, "dyndelay: and each repeat after it comes back darker (" + num (second) + " dB, then " + num (third) + " dB)");

        const auto xl = note (60.0, 0.15, 0.5, 1.2);
        auto full = fresh (250.0, 60.0), thin = fresh (250.0, 60.0);
        thin->setParam ("fblow", 3.0f);         // 0.4 kHz
        thin->reset();
        const auto c = wetOf (run (*full, xl), xl), d = wetOf (run (*thin, xl), xl);
        const double firstLow = db (windowRms (d, 0.27, 0.38) / windowRms (c, 0.27, 0.38));
        const double secondLow = db (windowRms (d, 0.52, 0.63) / windowRms (c, 0.52, 0.63));
        check (std::abs (firstLow) < 0.2 && secondLow < -8.0, "dyndelay: LOW at 0.4 kHz does the same to a 60 Hz note (first echo " + num (firstLow, 2) + " dB, second " + num (secondLow) + " dB)");
    }

    // ---- DYN, TRIG: the echo is ducked while playing and comes back in the gap; REVERSE makes it a gate ----
    {
        // A note 1.5 s long, then 2 s of nothing. Echoes of the note's start are heard under the note; echoes of its end in the gap.
        const auto x = note (330.0, 1.5, 0.4, 3.5);
        auto plain = fresh (200.0, 60.0), duck = fresh (200.0, 60.0), gate = fresh (200.0, 60.0);
        duck->setParam ("dynmod", 1.0f); duck->setParam ("dynwave", 3.0f); duck->setParam ("dyndepth", 99.0f); duck->setParam ("dynspeed", 10.0f);
        gate->setParam ("dynmod", 1.0f); gate->setParam ("dynwave", 3.0f); gate->setParam ("dyndepth", 99.0f); gate->setParam ("dynspeed", 10.0f); gate->setParam ("reverse", 1.0f);
        duck->reset(); gate->reset();
        const auto p = wetOf (run (*plain, x), x), d = wetOf (run (*duck, x), x), g = wetOf (run (*gate, x), x);

        const double under = db (windowRms (d, 0.6, 1.4) / windowRms (p, 0.6, 1.4));
        check (under < -30.0, "dyndelay: DYN on TRIG at Depth 99 holds the echo " + num (-under) + " dB down while the note sounds");
        const double after = windowRms (d, 1.75, 2.0);
        check (db (after / 0.4) > -30.0, "dyndelay: and lets it up in the gap after (" + num (db (after / 0.4)) + " dB against the note)");

        const double gateUnder = db (windowRms (g, 0.6, 1.4) / windowRms (p, 0.6, 1.4));
        const double gateAfter = db (windowRms (g, 2.0, 2.4) / windowRms (p, 2.0, 2.4));
        check (std::abs (gateUnder) < 1.0 && gateAfter < -30.0, "dyndelay: with REVERSE it is a gate: the echo as it was while playing (" + num (gateUnder) + " dB), gone in the gap (" + num (gateAfter) + " dB)");

        // SPEED is how soon the echo is back: slow, it is still on its way up half a second into the gap.
        auto slow = fresh (200.0, 60.0);
        slow->setParam ("dynmod", 1.0f); slow->setParam ("dynwave", 3.0f); slow->setParam ("dyndepth", 99.0f); slow->setParam ("dynspeed", 0.5f);
        slow->reset();
        const auto s = wetOf (run (*slow, x), x);
        const double slowAt = db (windowRms (s, 1.75, 2.0) / windowRms (d, 1.75, 2.0));
        check (slowAt < -6.0, "dyndelay: at SPEED 0.5 the echo is still " + num (-slowAt) + " dB down a quarter of a second into the gap (at SPEED 10 it is back)");
    }

    // ---- DELAY MOD: a chorus. Off, or at Depth 0, the echo is steady; on, its pitch moves ----
    {
        const auto x = sine (440.0, 2.0, 0.3, rate);
        auto still = fresh (25.0, 0.0), moving = fresh (25.0, 0.0), none = fresh (25.0, 0.0);
        moving->setParam ("dmod", 1.0f); moving->setParam ("ddepth", 35.0f); moving->setParam ("dspeed", 1.0f);
        none->setParam ("dmod", 1.0f); none->setParam ("ddepth", 0.0f);
        moving->reset(); none->reset();
        const auto a = wetOf (run (*still, x), x), b = wetOf (run (*moving, x), x), c = wetOf (run (*none, x), x);

        double worst = 0.0;
        for (size_t i = 0; i < a.size(); ++i) worst = std::max (worst, (double) std::abs (a[i] - c[i]));
        check (worst == 0.0, "dyndelay: DELAY MOD at Depth 0 is the plain echo, to the last sample");

        // A steady echo of a steady note keeps one level against the note; a swept one beats against it.
        const double pure = strength (a, (size_t) (0.5 * rate), 440.0, rate), swept = strength (b, (size_t) (0.5 * rate), 440.0, rate);
        check (std::abs (db (pure / 0.3)) < 0.1 && db (swept / 0.3) < -1.0 && windowRms (b, 0.5, 2.0) > 0.15,
               "dyndelay: DELAY MOD at Depth 35 moves the echo's pitch (as loud as before, " + num (-db (swept / 0.3)) + " dB of it off the note's own pitch)");
    }

    // ---- PAN: the echo's place is a side signal; the two sides together are the echo with PAN off ----
    {
        const auto x = note (330.0, 0.2, 0.5, 1.5);
        auto centre = fresh (250.0, 50.0), left = fresh (250.0, 50.0), swing = fresh (250.0, 50.0);
        left->setParam ("pandelay", 1.0f); left->setParam ("pan", 99.0f);
        swing->setParam ("pandelay", 1.0f); swing->setParam ("panmod", 1.0f); swing->setParam ("pspeed", 2.0f);
        left->reset(); swing->reset();
        const auto c = runBoth (*centre, x), l = runBoth (*left, x), s = runBoth (*swing, x);

        double midWorst = 0.0, sideWorst = 0.0, centreSide = 0.0, swingMid = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            midWorst = std::max (midWorst, (double) std::abs (l.mid[i] - c.mid[i]));
            swingMid = std::max (swingMid, (double) std::abs (s.mid[i] - c.mid[i]));
            centreSide = std::max (centreSide, (double) std::abs (c.side[i]));
            if (i > (size_t) (0.05 * rate))     // once the pan has glided to its place
                sideWorst = std::max (sideWorst, (double) std::abs (l.side[i] - (c.mid[i] - x[i])));
        }
        check (centreSide == 0.0, "dyndelay: with PAN off nothing is sent to the sides");
        check (midWorst == 0.0 && swingMid == 0.0, "dyndelay: panned hard over or swinging, the two sides together are the echo with PAN off, to the last sample");
        check (sideWorst < 1.0e-4, "dyndelay: with Pan at 99 the whole echo is on the left (the right side's echo is " + num (db (sideWorst / 0.5)) + " dB down)");

        // Swinging at 2 Hz, the echo is on one side, then the other.
        double most = -1.0, least = 1.0;
        for (double t = 0.3; t < 1.2; t += 0.05)
        {
            const size_t a = (size_t) (t * rate), b = (size_t) ((t + 0.05) * rate);
            double m = 0.0, sd = 0.0;
            for (size_t i = a; i < b; ++i) { const double e = s.mid[i] - x[i]; m += e * e; sd += e * s.side[i]; }
            if (m > 1.0e-9) { most = std::max (most, sd / m); least = std::min (least, sd / m); }
        }
        check (most > 0.8 && least < -0.8, "dyndelay: PAN MOD on SINE swings the echo from side to side (as far as " + num (most * 100.0, 0) + "% left and " + num (-least * 100.0, 0) + "% right)");
    }
}

} // namespace gigrig::fx
