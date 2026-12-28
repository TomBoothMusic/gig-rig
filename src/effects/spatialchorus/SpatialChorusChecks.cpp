#include "SpatialChorus.h"

#include "../EffectChecks.h"
#include "../bass9/PlayedGuitar.h"

#include <algorithm>
#include <cmath>

// The spatial chorus's own checks (28 Dec 2026): each mode's sweep against the service notes' table (how short, how
// long, how often, the two sides in opposite directions), the output mix read from the circuit diagram (button 4's
// cross-mix, the dry sound's level and its bass lift), the noise reducer leaving the level alone, the top held to
// about 9 kHz, Width and Mix, the mixer's "send" word, a change of mode with no click, the level lamps, and a
// played guitar.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    struct Both { std::vector<float> mid, side; bool anySide = false; };

    Both runBoth (Effect& fx, const std::vector<float>& x)
    {
        Both b { x, std::vector<float> (x.size(), 0.0f) };
        for (size_t at = 0; at < x.size(); at += 64)
        {
            const int n = (int) std::min<size_t> (64, x.size() - at);
            float* p[1] { b.mid.data() + at };
            fx.process (p, 1, n);
            if (const float* s = fx.side())
            {
                std::copy (s, s + n, b.side.begin() + (std::ptrdiff_t) at);
                b.anySide = true;
            }
        }
        return b;
    }

    /** A fresh unit in one mode (0 = button 1 ... 3 = button 4, 4 = 1+4, 5 = 2+4), in a chain or as the mixer has it. */
    std::unique_ptr<Effect> fresh (int mode, bool asSend, float width = 10.0f, float mix = 100.0f)
    {
        auto fx = makeEffect ("spatialchorus");
        fx->setParam ("mode", (float) mode);
        fx->setParam ("width", width);
        fx->setParam ("mix", mix);
        if (asSend)
            fx->setText ("send", "1");
        fx->prepare (rate, 64);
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

    std::vector<float> less (const std::vector<float>& y, const std::vector<float>& x)
    {
        auto w = y;
        for (size_t i = 0; i < x.size(); ++i) w[i] -= x[i];
        return w;
    }

    /** What each side adds to the dry sound, as the mixer has it: left = the chain's sound + the side signal. */
    struct Sides { std::vector<float> left, right; };
    Sides added (const Both& b, const std::vector<float>& x)
    {
        Sides s { less (b.mid, x), less (b.mid, x) };
        for (size_t i = 0; i < x.size(); ++i)
        {
            s.left[i] += b.side[i];
            s.right[i] -= b.side[i];
        }
        return s;
    }

    float biggestStep (const std::vector<float>& y, size_t from, size_t to)
    {
        float top = 0.0f;
        for (size_t i = std::max<size_t> (1, from); i < std::min (to, y.size()); ++i)
            top = std::max (top, std::abs (y[i] - y[i - 1]));
        return top;
    }

    /** How strong one frequency is in a tenth of a second of sound, under a smooth window, so a note the sweep has bent
        a few Hz off is still caught whole. */
    double near (const std::vector<float>& x, double from, double hz)
    {
        const size_t a = (size_t) (from * rate), n = (size_t) (0.1 * rate);
        double re = 0.0, im = 0.0;
        for (size_t i = 0; i < n && a + i < x.size(); ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (6.283185307179586 * (double) i / (double) n), t = 6.283185307179586 * hz * (double) i / rate;
            re += w * x[a + i] * std::cos (t);
            im += w * x[a + i] * std::sin (t);
        }
        return std::sqrt (re * re + im * im);
    }

    constexpr double burstEvery = 0.05, burstSeconds = 0.002;

    /** Two milliseconds of noise every 50 ms: something whose arrival can be timed to a few hundredths of a millisecond. */
    std::vector<float> bursts (double seconds)
    {
        std::vector<float> x ((size_t) (seconds * rate), 0.0f);
        const size_t len = (size_t) (burstSeconds * rate), every = (size_t) (burstEvery * rate);
        unsigned seed = 0x51d3u;
        for (size_t at = 0; at + len < x.size(); at += every)
            for (size_t i = 0; i < len; ++i)
            {
                seed = seed * 1664525u + 1013904223u;
                x[at + i] = 0.3f * ((float) (seed >> 8) / 8388608.0f - 1.0f);
            }
        return x;
    }

    /** How long after each burst it comes out of one side, in ms: where the burst and that side's added sound line up best. */
    std::vector<double> arrivals (const std::vector<float>& x, const std::vector<float>& wet)
    {
        const size_t len = (size_t) (burstSeconds * rate), every = (size_t) (burstEvery * rate);
        const int first = (int) (0.003 * rate), last = (int) (0.014 * rate);
        std::vector<double> ms;
        for (size_t at = 0; at + len + (size_t) last + 2 < x.size(); at += every)
        {
            std::vector<double> c ((size_t) (last - first + 1), 0.0);
            for (int lag = first; lag <= last; ++lag)
            {
                double sum = 0.0;
                for (size_t i = 0; i < len; ++i)
                    sum += (double) x[at + i] * wet[at + i + (size_t) lag];
                c[(size_t) (lag - first)] = sum;
            }
            const size_t best = (size_t) (std::max_element (c.begin(), c.end()) - c.begin());
            double fine = 0.0;
            if (best > 0 && best + 1 < c.size())
            {
                const double a = c[best - 1], b = c[best], d = c[best + 1], bend = a - 2.0 * b + d;
                fine = std::abs (bend) > 1.0e-12 ? 0.5 * (a - d) / bend : 0.0;
            }
            ms.push_back (((double) (first + (int) best) + fine) * 1000.0 / rate);
        }
        return ms;
    }
}

void spatialChorusChecks (const Check& check)
{
    static const char* const names[SpatialChorus::numModes] { "1", "2", "3", "4", "1+4", "2+4" };

    // ---- Each mode's sweep, against the service notes' table: the shortest and longest delay, one sweep's time, and
    //      the two sides going opposite ways ----
    for (int mode = 0; mode < SpatialChorus::numModes; ++mode)
    {
        const auto want = SpatialChorus::modeAt (mode);
        const auto x = bursts (2.0 * want.seconds + 0.2);
        auto fx = fresh (mode, true);
        const auto s = added (runBoth (*fx, x), x);
        // One side plays the other side's delay whole, so the first delay is timed on the right and the second on the left.
        const auto a = arrivals (x, s.right), b = arrivals (x, s.left);

        const auto ends = [] (const std::vector<double>& v) { return std::pair<double, double> { *std::min_element (v.begin(), v.end()), *std::max_element (v.begin(), v.end()) }; };
        const auto ea = ends (a), eb = ends (b);
        const size_t half = (size_t) (want.seconds / burstEvery);
        const auto shortestIn = [&a] (size_t from, size_t to) { return (double) (std::min_element (a.begin() + (std::ptrdiff_t) from, a.begin() + (std::ptrdiff_t) to) - a.begin()) * burstEvery; };
        const double period = shortestIn (half, std::min (a.size(), 2 * half)) - shortestIn (0, half);

        int against = 0, counted = 0;
        const double centre = 2.0 / (1.0 / want.shortMs + 1.0 / want.longMs);       // where the two delays cross: the sweep moves the clock, not the delay
        for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
            if (std::abs (a[i] - centre) > 0.5)
            {
                ++counted;
                against += (a[i] - centre) * (b[i] - centre) < 0.0 ? 1 : 0;
            }

        const double slack = 0.3;
        check (std::abs (ea.first - want.shortMs) < slack && std::abs (ea.second - want.longMs) < slack
                 && std::abs (eb.first - want.shortMs) < slack && std::abs (eb.second - want.longMs) < slack
                 && std::abs (period - want.seconds) < 0.11 && counted > 10 && against == counted,
               std::string ("spatialchorus: mode ") + names[mode] + " sweeps its delays from " + num (ea.first, 2) + " to " + num (ea.second, 2) + " ms on one side and " + num (eb.first, 2) + " to " + num (eb.second, 2)
               + " ms on the other (" + num (want.shortMs, 0) + " to " + num (want.longMs, 0) + " in the service notes), once every " + num (period, 2) + " s (" + num (want.seconds, 0)
               + "), and while one side's delay is long the other's is short (" + std::to_string (against) + " of " + std::to_string (counted) + " moments)");
    }

    // ---- Button 4's cross-mix: with the two sides added together the delays above about 500 Hz all but cancel, and
    //      heard apart they are wider; the lows are left alone ----
    {
        const auto wetOf = [] (int mode, double hz)
        {
            auto fx = fresh (mode, true);
            const auto x = sine (hz, 2.2, 0.1, rate);
            const auto b = runBoth (*fx, x);
            return std::pair<double, double> { windowRms (less (b.mid, x), 0.2, 2.2), windowRms (b.side, 0.2, 2.2) };
        };
        const auto three = wetOf (2, 2000.0), four = wetOf (3, 2000.0), lowThree = wetOf (2, 100.0), lowFour = wetOf (3, 100.0);
        const double together = db (four.first / three.first), apart = db (four.second / three.second), low = db (lowFour.first / lowThree.first);
        check (std::abs (together + 9.7) < 1.5 && std::abs (apart - 3.55) < 1.0 && std::abs (low) < 0.6,
               "spatialchorus: button 4 against button 3 at 2 kHz: the two sides added together carry " + num (-together) + " dB less of the delays (9.7 by the circuit's resistors) and their difference "
               + num (apart) + " dB more (3.6); at 100 Hz the same (" + num (low, 2) + " dB)");
    }

    // ---- The dry sound in a chain: 3.25 dB down with the effect on, and 1.7 dB of bass put back ----
    {
        auto fx = fresh (0, false);
        std::vector<float> x ((size_t) (0.006 * rate), 0.0f);
        x[0] = 1.0f;
        const auto y = run (*fx, x);
        double all = 0.0;
        for (size_t i = 0; i < (size_t) (0.005 * rate); ++i)
            all += y[i];
        const double top = db (y[0]), bass = db (all) - top;
        check (std::abs (top + 3.25) < 0.1 && std::abs (bass - 1.67) < 0.1,
               "spatialchorus: in a chain the dry sound passes " + num (-top, 2) + " dB down with the effect on (3.25 in the unit) with " + num (bass, 2) + " dB more at the bottom (1.67: the bass put back)");
    }

    // ---- As a mixer effect: the input whole and only the delays added; Mix at 0 is the sound untouched ----
    {
        auto fx = fresh (1, true);
        std::vector<float> x ((size_t) (0.3 * rate), 0.0f);
        x[0] = 1.0f;
        const auto y = run (*fx, x);
        bool whole = y[0] == 1.0f;
        for (size_t i = 1; i < (size_t) (0.004 * rate); ++i)
            whole = whole && y[i] == 0.0f;
        const double later = windowRms (y, 0.0045, 0.02);

        const auto note = sine (330.0, 0.5, 0.3, rate);
        auto dryChain = fresh (0, false, 10.0f, 0.0f), drySend = fresh (0, true, 10.0f, 0.0f);
        const auto c = runBoth (*dryChain, note), s = runBoth (*drySend, note);
        bool silentSide = true;
        for (size_t i = 0; i < note.size(); ++i)
            silentSide = silentSide && c.side[i] == 0.0f && s.side[i] == 0.0f;
        check (whole && later > 1.0e-4 && c.mid == note && s.mid == note && silentSide,
               "spatialchorus: as a mixer effect the input passes whole and nothing is added until the first delay arrives, so a send carries the delays alone; with Mix at 0 the sound passes untouched, in a chain and in the mixer");
    }

    // ---- The noise reducer leaves the level alone, adds little of its own, and the delays' top stops at about 9 kHz ----
    {
        const auto level = [] (double hz, double amount)
        {
            auto fx = fresh (2, true);
            const auto x = sine (hz, 2.2, amount, rate);
            const auto s = added (runBoth (*fx, x), x);
            return std::pair<double, std::vector<float>> { windowRms (s.left, 0.2, 2.2), s.left };
        };
        const auto loud = level (1000.0, 0.3), quiet = level (1000.0, 0.003);
        const double span = db (loud.first / quiet.first), unity = db (loud.first / (0.3 * 0.7071));
        const double third = db (near (loud.second, 1.0, 3000.0) / near (loud.second, 1.0, 1000.0));
        const auto bass = level (100.0, 0.3).second;
        const double thirdLow = db (near (bass, 1.0, 300.0) / near (bass, 1.0, 100.0));
        const double at5k = db (level (5000.0, 0.1).first / level (1000.0, 0.1).first), at12k = db (level (12000.0, 0.1).first / level (1000.0, 0.1).first);
        check (std::abs (span - 40.0) < 1.0 && std::abs (unity) < 1.5 && third < -40.0 && thirdLow < -40.0 && std::abs (at5k) < 3.0 && at12k < -20.0,
               "spatialchorus: a 1 kHz note 40 dB quieter gives delays " + num (span) + " dB quieter (the noise reducer leaves the level alone); each side's delays are within " + num (unity, 2)
               + " dB of the note itself; its third harmonic is " + num (-third, 0) + " dB under it (" + num (-thirdLow, 0) + " dB for a 100 Hz note); 5 kHz comes through at " + num (at5k) + " dB and 12 kHz at " + num (at12k, 0) + " dB");
    }

    // ---- Width: at 0 no side signal is made at all, and the two sides together are the same sound at any Width ----
    {
        const auto x = sine (440.0, 1.0, 0.2, rate);
        auto narrow = fresh (0, false, 0.0f), wide = fresh (0, false, 10.0f), half = fresh (0, false, 5.0f);
        const auto n = runBoth (*narrow, x), w = runBoth (*wide, x), h = runBoth (*half, x);
        const double side = windowRms (w.side, 0.1, 1.0), halfSide = windowRms (h.side, 0.1, 1.0), mid = windowRms (less (w.mid, x), 0.1, 1.0);
        check (! n.anySide && n.mid == w.mid && n.mid == h.mid && side > 0.2 * mid && std::abs (db (halfSide / side) + 6.02) < 0.1,
               "spatialchorus: with Width at 0 no side signal is made; the two sides together are the same to the last sample at any Width; at 10 the sides differ by " + num (db (side / mid))
               + " dB against what they share, and Width 5 is half of that");
    }

    // ---- A change of mode fades across with no click ----
    {
        auto fx = fresh (0, false);
        const auto x = sine (220.0, 1.2, 0.2, rate);
        const std::vector<float> a (x.begin(), x.begin() + (std::ptrdiff_t) (0.6 * rate)), b (x.begin() + (std::ptrdiff_t) (0.6 * rate), x.end());
        const auto before = run (*fx, a);
        fx->setParam ("mode", 1.0f);
        auto after = run (*fx, b);
        fx->setParam ("mode", 3.0f);
        const auto last = run (*fx, a);
        const float steady = biggestStep (before, (size_t) (0.2 * rate), before.size());
        const float moved = std::max (biggestStep (after, 0, after.size()), biggestStep (last, 0, last.size()));
        check (moved <= steady * 1.5f + 1.0e-4f,
               "spatialchorus: another mode fades in with no click (biggest step " + num (moved, 4) + ", the note alone " + num (steady, 4) + ")");
    }

    // ---- The level lamps: 0 dB for a peak a quarter of full scale, and dark after silence ----
    {
        auto fx = fresh (0, true, 10.0f, 0.0f);
        run (*fx, sine (440.0, 0.5, SpatialChorus::meterZero, rate));
        const float lit = fx->meterValue();
        run (*fx, std::vector<float> ((size_t) (3.0 * rate), 0.0f));
        const float dark = fx->meterValue();
        check (std::abs (lit) < 0.5f && dark < -45.0f,
               "spatialchorus: the level meter reads " + num (lit) + " dB for a note peaking a quarter of full scale (its 0 dB mark) and " + num (dark, 0) + " dB three seconds into silence");
    }

    // ---- A played guitar: each side about as loud as the guitar, no clicks, and the sides really differ ----
    {
        using bass9::made::Played;
        const auto x = bass9::made::played ({ Played { 0.10, 110.0, 0.5, 2.6 }, Played { 0.13, 164.8, 0.4, 2.6 }, Played { 0.16, 220.0, 0.4, 2.6 }, Played { 0.19, 277.2, 0.35, 2.6 },
                                              Played { 1.40, 146.8, 0.5, 2.6 }, Played { 1.43, 220.0, 0.4, 2.6 }, Played { 1.46, 293.7, 0.4, 2.6 } }, 3.0, true);
        std::string said;
        bool ok = true;
        for (int mode : { 0, 3 })
        {
            auto fx = fresh (mode, false);
            const auto b = runBoth (*fx, x);
            std::vector<float> left (x.size()), right (x.size());
            bool finite = true;
            for (size_t i = 0; i < x.size(); ++i)
            {
                left[i] = b.mid[i] + b.side[i];
                right[i] = b.mid[i] - b.side[i];
                finite = finite && std::isfinite (left[i]) && std::isfinite (right[i]);
            }
            const double dry = windowRms (x, 0.1, 3.0);
            const double l = db (windowRms (left, 0.1, 3.0) / dry), r = db (windowRms (right, 0.1, 3.0) / dry), m = db (windowRms (b.mid, 0.1, 3.0) / dry);
            const double apart = db (windowRms (b.side, 0.1, 3.0) / windowRms (b.mid, 0.1, 3.0));
            const float step = std::max (biggestStep (left, 0, left.size()), biggestStep (right, 0, right.size())), stepDry = biggestStep (x, 0, x.size());
            ok = ok && finite && std::abs (l) < 2.0 && std::abs (r) < 2.0 && m < 0.5 && m > -5.0 && apart > -14.0 && step < 1.6f * stepDry;
            said += std::string (said.empty() ? "" : "; ") + "mode " + names[mode] + ": left " + num (l) + " dB, right " + num (r) + " dB, the two together " + num (m) + " dB, their difference " + num (apart)
                    + " dB under that, biggest step " + num (step, 3) + " against the guitar's " + num (stepDry, 3);
        }
        check (ok, "spatialchorus: a strummed guitar comes out of each side about as loud as it went in, with no clicks, and the two sides differ (" + said + ")");
    }
}

} // namespace gigrig::fx
