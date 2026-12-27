#include "DelayProcessor.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>

// The digital delay processor's own checks: what its owner's manual says of each control, held to figures.
// The delay is the figure in the window times MANUAL; X2 doubles it and narrows the band; DEPTH takes MANUAL's
// range over; a slower clock plays what is in the memory lower at once; the sweep's three sources; FEEDBACK
// with its two keys; INF RPT; INPUT's limiter; Sync; and the stereo spread that leaves the mono sound alone.
// 28 Dec 2026.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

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

    std::unique_ptr<Effect> fresh (double timeMs, double feedback = 0.0)
    {
        auto fx = makeEffect ("delayproc");
        fx->prepare (rate, 64);
        fx->setParam ("time", (float) timeMs);
        fx->setParam ("feedback", (float) feedback);
        fx->setParam ("mix", 100.0f);
        fx->reset();
        return fx;
    }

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

    double loudestAt (const std::vector<float>& y, double from, double to)
    {
        size_t at = (size_t) (from * rate);
        float top = 0.0f;
        for (size_t i = at; i < std::min (y.size(), (size_t) (to * rate)); ++i)
            if (std::abs (y[i]) > top) { top = std::abs (y[i]); at = i; }
        return (double) at / rate;
    }

    /** The pitch of a steady tone between two times, from its upward crossings. */
    double pitchOf (const std::vector<float>& y, double from, double to)
    {
        int crossings = 0;
        for (size_t i = (size_t) (from * rate) + 1; i < (size_t) (to * rate); ++i)
            crossings += (y[i - 1] < 0.0f && y[i] >= 0.0f) ? 1 : 0;
        return crossings / (to - from);
    }
}

void delayProcessorChecks (const Check& check)
{
    // ---- The figure in the window, MANUAL and X2 ----
    {
        const auto x = pluck (1.3);
        auto plain = fresh (250.0), half = fresh (250.0), more = fresh (250.0), twice = fresh (250.0);
        half->setParam ("manual", 0.5f); more->setParam ("manual", 1.5f); twice->setParam ("x2", 1.0f);
        half->reset(); more->reset(); twice->reset();
        const double a = loudestAt (wetOf (run (*plain, x), x), 0.05, 1.2), b = loudestAt (wetOf (run (*half, x), x), 0.05, 1.2),
                     c = loudestAt (wetOf (run (*more, x), x), 0.05, 1.2), d = loudestAt (wetOf (run (*twice, x), x), 0.05, 1.2);
        check (std::abs (a - 0.250) < 0.003 && std::abs (b - 0.125) < 0.003 && std::abs (c - 0.375) < 0.003 && std::abs (d - 0.500) < 0.004,
               "delayproc: with 250 ms in the window the echo comes after " + num (a * 1000.0) + " ms; Manual at X.5 makes it " + num (b * 1000.0)
               + ", at X1.5 " + num (c * 1000.0) + ", and X2 " + num (d * 1000.0));
    }

    // ---- The band follows the clock: 16 kHz at full speed, 6 kHz at X2 ----
    {
        auto level = [] (double hz, bool x2)
        {
            auto fx = fresh (100.0);
            fx->setParam ("x2", x2 ? 1.0f : 0.0f);
            fx->reset();
            const auto x = note (hz, 0.15, 0.1, 0.6);
            const double t = x2 ? 0.2 : 0.1;
            return windowRms (wetOf (run (*fx, x), x), t + 0.03, t + 0.12);
        };
        const double full12 = db (level (12000.0, false) / level (1000.0, false)), full20 = db (level (22000.0, false) / level (1000.0, false));
        const double half4 = db (level (4000.0, true) / level (1000.0, true)), half9 = db (level (9000.0, true) / level (1000.0, true));
        check (std::abs (full12) < 1.5 && full20 < -15.0 && std::abs (half4) < 1.5 && half9 < -20.0,
               "delayproc: at full speed the echo keeps 12 kHz (" + num (full12) + " dB) and loses 22 kHz (" + num (full20) + " dB); at X2 it keeps 4 kHz ("
               + num (half4) + " dB) and loses 9 kHz (" + num (half9) + " dB)");
    }

    // ---- The manual's rule: DEPTH takes MANUAL's range over ----
    {
        const bool rule = std::abs (DelayProcessor::multiplier (1.5, 0.0, 1.0) - 1.5) < 1.0e-9 && std::abs (DelayProcessor::multiplier (1.5, 10.0, 0.0) - 1.0) < 1.0e-9
                       && std::abs (DelayProcessor::multiplier (0.5, 10.0, 1.0) - 1.5) < 1.0e-9 && std::abs (DelayProcessor::multiplier (1.0, 10.0, -1.0) - 0.5) < 1.0e-9
                       && std::abs (DelayProcessor::multiplier (1.5, 5.0, 0.0) - 1.25) < 1.0e-9;

        const auto x = pluck (0.8);
        auto fx = fresh (250.0);
        fx->setParam ("manual", 1.5f); fx->setParam ("depth", 10.0f); fx->setParam ("waveform", 5.0f);      // the envelope alone: silence leaves it at X1
        fx->reset();
        const double t = loudestAt (wetOf (run (*fx, std::vector<float> (x.size(), 0.0f)), std::vector<float> (x.size(), 0.0f)), 0.0, 0.1);
        (void) t;
        auto quiet = pluck (0.8, 0.0003);       // too quiet to move the envelope
        const double at = loudestAt (wetOf (run (*fx, quiet), quiet), 0.05, 0.7);
        check (rule && std::abs (at - 0.250) < 0.004,
               "delayproc: Depth takes Manual's range over, as the manual says: at Depth 10 Manual at X1.5 does nothing (the echo after " + num (at * 1000.0) + " ms)");
    }

    // ---- A slower clock plays what is in the memory lower, at once; the sweeps bend the pitch ----
    {
        // A steady 440 Hz note; Manual goes from X1 to X1.5 half way: the echo falls to two thirds of the pitch until the memory has run through.
        auto fx = fresh (400.0);
        const auto x = sine (440.0, 3.0, 0.2, rate);
        const std::vector<float> a (x.begin(), x.begin() + (std::ptrdiff_t) (0.8 * rate)), b (x.begin() + (std::ptrdiff_t) (0.8 * rate), x.end());
        run (*fx, a);
        fx->setParam ("manual", 1.5f);
        const auto w = wetOf (run (*fx, b), b);
        // Manual has a little weight, so the clock is at X1.5 from about 0.5 s in: what went in before the turn then plays low.
        double low = 1.0e9;
        for (double t0 = 0.1; t0 < 0.6; t0 += 0.1) low = std::min (low, pitchOf (w, t0, t0 + 0.1));
        const double after = pitchOf (w, 1.9, 2.1);
        check (low < 400.0 && low > 440.0 / 1.5 - 8.0 && std::abs (after - 440.0) < 6.0,
               "delayproc: slowing the clock to X1.5 plays what is in the memory at " + num (low, 0) + " Hz at its lowest (a 440 Hz note; 293 would be the whole step at once) until it has run through, then at " + num (after, 0) + " Hz again");

        // Sine sweep: the echo's pitch goes up and down round the note.
        auto swept = fresh (20.0);
        swept->setParam ("depth", 3.0f); swept->setParam ("rate", 1.0f);
        swept->reset();
        const auto y = wetOf (run (*swept, x), x);
        double lowest = 1.0e9, highest = 0.0;
        for (double t0 = 0.2; t0 < 1.5; t0 += 0.05) { const double p = pitchOf (y, t0, t0 + 0.05); lowest = std::min (lowest, p); highest = std::max (highest, p); }
        check (highest > 445.0 && lowest < 435.0 && highest < 520.0 && lowest > 360.0,
               "delayproc: a sine sweep at Depth 3 moves a 440 Hz note's echo between " + num (lowest, 0) + " and " + num (highest, 0) + " Hz");

        // Square: two lengths, so the echo of a pluck lands at one of two times.
        auto sq = fresh (200.0);
        sq->setParam ("depth", 10.0f); sq->setParam ("waveform", 10.0f); sq->setParam ("rate", 0.5f);
        sq->reset();
        const auto p1 = pluck (0.6);
        const double first = loudestAt (wetOf (run (*sq, p1), p1), 0.05, 0.55);      // the square is up for the first second: X1.5
        run (*sq, std::vector<float> ((size_t) (0.6 * rate), 0.0f));                 // now 1.2 s in: the square is down: X.5
        const double second = loudestAt (wetOf (run (*sq, p1), p1), 0.05, 0.55);
        check (std::abs (first - 0.300) < 0.006 && std::abs (second - 0.100) < 0.006,
               "delayproc: a square sweep at Depth 10 jumps the delay between two lengths (" + num (first * 1000.0) + " and " + num (second * 1000.0) + " ms from 200 in the window)");

        // Envelope: a loud note pushes the delay longer, so its echo starts flat and comes back up as the note dies.
        auto envd = fresh (150.0);
        envd->setParam ("depth", 6.0f); envd->setParam ("waveform", 5.0f);
        envd->reset();
        auto hit = sine (440.0, 1.0, 0.5, rate);
        for (size_t i = 0; i < hit.size(); ++i) hit[i] *= (float) std::exp (-(double) i / (0.25 * rate));
        const auto e = wetOf (run (*envd, hit), hit);
        const double late = pitchOf (e, 0.5, 0.9);
        check (late > 443.0 && late < 480.0, "delayproc: on the envelope a loud note dying away pulls its echo sharp as the delay comes back (" + num (late, 0) + " Hz late in the note)");
    }

    // ---- Untouched sound at Output Mix 0 ----
    {
        auto fx = fresh (250.0, 5.0);
        fx->setParam ("mix", 0.0f); fx->setParam ("width", 10.0f); fx->setParam ("depth", 5.0f);
        fx->reset();
        const auto x = note (220.0, 0.3, 0.5, 1.0);
        const auto y = runBoth (*fx, x);
        double worst = 0.0, sideTop = 0.0;
        for (size_t i = 0; i < x.size(); ++i) { worst = std::max (worst, (double) std::abs (y.mid[i] - x[i])); sideTop = std::max (sideTop, (double) std::abs (y.side[i])); }
        check (worst == 0.0 && sideTop == 0.0, "delayproc: with Output Mix at 0 the sound passes untouched, to the last sample, and nothing is sent to the sides");
    }

    // ---- FEEDBACK, FDBK INV, HI CUT, DLY INV ----
    {
        const auto x = pluck (1.2);
        auto none = fresh (250.0, 0.0), some = fresh (250.0, 5.0), inv = fresh (250.0, 5.0), turned = fresh (250.0, 0.0);
        inv->setParam ("fbinv", 1.0f); turned->setParam ("dlyinv", 1.0f);
        inv->reset(); turned->reset();
        const auto a = wetOf (run (*none, x), x), b = wetOf (run (*some, x), x), c = wetOf (run (*inv, x), x), d = wetOf (run (*turned, x), x);
        const double second = db (windowRms (b, 0.498, 0.52) / windowRms (b, 0.248, 0.27)), noSecond = db (windowRms (a, 0.498, 0.52) / windowRms (a, 0.248, 0.27));
        double same = 0.0, flipped = 0.0, firstSame = 0.0;
        for (size_t i = (size_t) (0.498 * rate); i < (size_t) (0.52 * rate); ++i) { same += (double) b[i] * c[i]; }
        for (size_t i = (size_t) (0.248 * rate); i < (size_t) (0.27 * rate); ++i) { firstSame += (double) b[i] * c[i]; flipped += (double) a[i] * d[i]; }
        check (noSecond < -60.0 && std::abs (second + 6.0) < 1.0 && same < 0.0 && firstSame > 0.0 && flipped < 0.0,
               "delayproc: Feedback 0 gives one echo; at 5 the second is " + num (second) + " dB under the first; Fdbk Inv turns the second upside down and not the first; Dly Inv turns the echo itself");

        const auto bright = note (9000.0, 0.1, 0.2, 1.0);
        auto open = fresh (250.0, 8.0), dark = fresh (250.0, 8.0);
        dark->setParam ("hicut", 1.0f);
        dark->reset();
        const auto o = wetOf (run (*open, bright), bright), k = wetOf (run (*dark, bright), bright);
        const double first = db (windowRms (k, 0.27, 0.34) / windowRms (o, 0.27, 0.34)), third = db (windowRms (k, 0.77, 0.84) / windowRms (o, 0.77, 0.84));
        check (std::abs (first) < 0.3 && third < -8.0, "delayproc: Hi Cut leaves the first echo of a 9 kHz note alone (" + num (first, 2) + " dB) and darkens the repeats (the third " + num (third) + " dB)");

        auto full = fresh (250.0, 10.0);
        auto loud = note (220.0, 0.5, 0.9, 10.0);
        const auto r = run (*full, loud);
        bool finite = true; float top = 0.0f;
        for (float v : r) { finite = finite && std::isfinite (v); top = std::max (top, std::abs (v)); }
        check (finite && top < 3.0f && windowRms (r, 9.0, 9.9) < 1.0, "delayproc: Feedback at 10 with a loud note goes round and round and stays in hand (peak " + num (db (top)) + " dB)");
    }

    // ---- INF RPT: the phrase is held, nothing is lost, nothing new gets in, and the clock still bends it ----
    {
        auto fx = fresh (300.0, 0.0);
        const auto phrase = note (330.0, 0.25, 0.3, 0.3);
        run (*fx, phrase);                                  // 300 ms in: the phrase is in the memory
        fx->setParam ("rpt", 1.0f);
        const auto other = note (1000.0, 2.0, 0.3, 2.4);    // something new, which must not get in
        const auto w = wetOf (run (*fx, other), other);
        const std::vector<float> early (w.begin(), w.begin() + (std::ptrdiff_t) (0.3 * rate)), late (w.begin() + (std::ptrdiff_t) (1.8 * rate), w.begin() + (std::ptrdiff_t) (2.1 * rate));
        const double kept = db (strength (late, 0, 330.0, rate) / strength (early, 0, 330.0, rate));
        const double leak = db (strength (late, 0, 1000.0, rate) / strength (late, 0, 330.0, rate));

        fx->setParam ("manual", 1.5f);
        run (*fx, std::vector<float> ((size_t) (1.0 * rate), 0.0f));            // Manual's weight
        const auto silence = std::vector<float> ((size_t) (1.0 * rate), 0.0f);
        const auto slow = run (*fx, silence);
        const std::vector<float> part (slow.begin() + (std::ptrdiff_t) (0.3 * rate), slow.end());
        const double bent = db (strength (part, 0, 220.0, rate) / std::max (1.0e-12, strength (part, 0, 330.0, rate)));

        fx->setParam ("rpt", 0.0f);
        const auto gone = run (*fx, std::vector<float> ((size_t) (1.5 * rate), 0.0f));
        check (std::abs (kept) < 1.0 && leak < -40.0 && bent > 10.0 && windowRms (gone, 1.0, 1.4) < 1.0e-4,
               "delayproc: Inf Rpt holds the phrase (" + num (kept, 2) + " dB after six times round), lets nothing new in (" + num (leak) + " dB), plays it a fifth lower with Manual at X1.5, and lets it go when switched off");
    }

    // ---- INPUT leans on the limiter: more dirt, about the same loudness ----
    {
        auto dirt = [] (float input)
        {
            auto fx = fresh (100.0);
            fx->setParam ("input", input);
            fx->reset();
            const auto x = note (300.0, 0.3, 0.3, 0.5);
            const auto w = wetOf (run (*fx, x), x);
            const std::vector<float> part (w.begin() + (std::ptrdiff_t) (0.2 * rate), w.begin() + (std::ptrdiff_t) (0.38 * rate));
            return std::pair<double, double> { strength (part, 0, 900.0, rate) / strength (part, 0, 300.0, rate), strength (part, 0, 300.0, rate) };
        };
        const auto soft = dirt (5.0f), hard = dirt (10.0f);
        check (db (hard.first / soft.first) > 10.0 && std::abs (db (hard.second / soft.second)) < 4.0 && db (soft.first) < -30.0,
               "delayproc: at Input 5 the echo is clean (third harmonic " + num (db (soft.first)) + " dB); at 10 the limiter adds " + num (db (hard.first / soft.first))
               + " dB of it and moves the level " + num (db (hard.second / soft.second)) + " dB");
    }

    // ---- Sync ----
    {
        const auto x = pluck (0.8);
        auto fx = fresh (250.0);
        fx->setParam ("follow", 1.0f); fx->setParam ("division", 1.0f);     // dotted 1/8
        fx->setTempo (120.0);
        fx->reset();
        const double a = loudestAt (wetOf (run (*fx, x), x), 0.05, 0.7);
        fx->setTempo (0.0);
        fx->reset();
        const double b = loudestAt (wetOf (run (*fx, x), x), 0.05, 0.7);
        check (std::abs (a - 0.375) < 0.004 && std::abs (b - 0.250) < 0.004,
               "delayproc: with Sync at 120 bpm a dotted 1/8 comes back after " + num (a * 1000.0) + " ms; with no tempo known it uses the figure in the window (" + num (b * 1000.0) + " ms)");
    }

    // ---- A new figure in the window is crossfaded to: no click ----
    {
        auto fx = fresh (200.0, 3.0);
        const auto x = sine (220.0, 1.2, 0.2, rate);
        const std::vector<float> a (x.begin(), x.begin() + (std::ptrdiff_t) (0.6 * rate)), b (x.begin() + (std::ptrdiff_t) (0.6 * rate), x.end());
        const auto ya = run (*fx, a);
        fx->setParam ("time", 333.0f);
        const auto yb = run (*fx, b);
        float jump = 0.0f, steady = 0.0f;
        for (size_t i = (size_t) (0.4 * rate); i < ya.size(); ++i) steady = std::max (steady, std::abs (ya[i] - ya[i - 1]));
        for (size_t i = 1; i < yb.size(); ++i) jump = std::max (jump, std::abs (yb[i] - yb[i - 1]));
        check (jump < steady * 1.6f, "delayproc: changing the figure in the window while a note sounds does not click (biggest step " + num (jump, 4) + ", music alone " + num (steady, 4) + ")");
    }

    // ---- Width ----
    {
        const auto x = pluck (1.0);
        auto mono = fresh (250.0, 6.0), wide = fresh (250.0, 6.0);
        wide->setParam ("width", 10.0f);
        wide->reset();
        const auto a = runBoth (*mono, x), b = runBoth (*wide, x);
        double worst = 0.0, monoSide = 0.0;
        for (size_t i = 0; i < x.size(); ++i) { worst = std::max (worst, (double) std::abs (a.mid[i] - b.mid[i])); monoSide = std::max (monoSide, (double) std::abs (a.side[i])); }
        auto sides = [&] (double at)
        {
            double l = 0.0, r = 0.0;
            for (size_t i = (size_t) ((at - 0.002) * rate); i < (size_t) ((at + 0.02) * rate); ++i)
            {
                const double m = b.mid[i] - x[i], s = b.side[i];
                l += (m + s) * (m + s); r += (m - s) * (m - s);
            }
            return db (std::sqrt (l / std::max (r, 1.0e-20)));
        };
        const double first = sides (0.25), second = sides (0.5);
        check (worst == 0.0 && monoSide == 0.0 && first > 30.0 && second < -30.0,
               "delayproc: with Width at 10 the first echo is on the left (" + num (first) + " dB over the right), the second on the right (" + num (-second)
               + " dB), and the two sides together are the Width 0 sound to the last sample");
    }
}

} // namespace gigrig::fx
