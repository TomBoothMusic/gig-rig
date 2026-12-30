#include "AmpVibrato.h"
#include "NamAmp.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>

// The amp's Vibrato (30 Dec 2026): the model held to the drawing it was built from (the oscillator's speed is where its
// ladder turns the wave upside down; the driver's cathode settles at the drawing's 17 volts), its character (the lamp
// flashes for a small part of each cycle; the cell drops fast and comes back slowly; Intensity at 1 does nothing), and
// on the amp itself: off, or at Intensity 1, it is the amp of every build before, sample for sample.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double pi = 3.14159265358979323846;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    std::unique_ptr<Effect> amp (double rate, bool on, float speed, float intensity)
    {
        auto fx = makeEffect ("amp");
        fx->setParam ("vibrato", on ? 1.0f : 0.0f);
        fx->setParam ("speed", speed);
        fx->setParam ("intensity", intensity);
        fx->prepare (rate, 64);
        fx->reset();
        return fx;
    }

    /** The level in 4 ms pieces from `from` seconds on, and how often it falls through the middle (in dB). */
    struct Pulse { double top = 0.0, bottom = 1.0e9; int dips = 0; double seconds = 0.0; };
    Pulse pulseOf (const std::vector<float>& y, double rate, double from)
    {
        Pulse p;
        std::vector<double> levels;
        const size_t w = (size_t) (0.004 * rate);
        for (size_t i = (size_t) (from * rate); i + w <= y.size(); i += w)
            levels.push_back (rms (std::vector<float> (y.begin() + (long) i, y.begin() + (long) (i + w))));
        for (double l : levels) { p.top = std::max (p.top, l); p.bottom = std::min (p.bottom, l); }
        const double middle = std::sqrt (p.top * std::max (p.bottom, 1.0e-9));
        for (size_t i = 1; i < levels.size(); ++i)
            if (levels[i - 1] >= middle && levels[i] < middle)
                ++p.dips;
        p.seconds = (double) levels.size() * 0.004;
        return p;
    }
}

void ampVibratoChecks (const Check& check)
{
    using namespace ampvibrato;

    // ---- the oscillator: its speed is the one frequency where the ladder turns the wave upside down ----
    {
        bool upsideDown = true, rising = true;
        double before = 0.0;
        for (int k = 1; k <= 10; ++k)
        {
            const double hz = hertzAt (k);
            std::complex<double> grid, middle;
            ladder (hz, speedOhms (k), grid, middle);
            upsideDown = upsideDown && std::abs (std::abs (std::arg (grid)) - pi) < 1.0e-6;
            rising = rising && hz > before;
            before = hz;
        }
        const double slow = hertzAt (1.0), fast = hertzAt (10.0);
        check (upsideDown && rising && slow > 2.5 && slow < 3.6 && fast > 9.5 && fast < 12.5,
               "amp vibrato: the oscillator runs where its ladder of three capacitors turns the wave upside down, " + num (slow, 2) + " times a second at Speed 1 to "
               + num (fast, 2) + " at 10 (the parts of the drawing give about 3 to 11)");

        // By hand, at Speed 10 (100k left in the first leg): the ladder's three legs solved another way round, by
        // node voltages, must turn the wave over at the same speed.
        const double w = 2.0 * pi * fast, source = plateOhms * valveOhms / (plateOhms + valveOhms);
        using C = std::complex<double>;
        const C y1 (0.0, w * ladderCap1), y2 (0.0, w * ladderCap2), y3 (0.0, w * ladderCap3);
        // Unknowns: plate p, first node a, middle b, grid g, with 1 V behind the source resistance.
        // g: (b - g) y3 = g / gridLeak                      -> b = g (1 + 1 / (y3 gridLeak))
        // b: (a - b) y2 = b / middle + (b - g) y3           -> a = b + (b / middle + (b - g) y3) / y2
        // a: (p - a) y1 = a / first + (a - b) y2            -> p = a + (a / first + (a - b) y2) / y1
        const C g = 1.0, b = g * (1.0 + 1.0 / (y3 * gridLeakOhms));
        const C a = b + (b / middleOhms + (b - g) * y3) / y2;
        const C p = a + (a / speedOhms (10.0) + (a - b) * y2) / y1;
        const C behind = p + (p - a) * y1 * source;
        check (std::abs (std::abs (std::arg (g / behind)) - pi) < 1.0e-3,
               "amp vibrato: the same ladder solved node by node turns the wave over at the same speed (" + num (std::arg (g / behind) * 180.0 / pi, 2) + " degrees)");
    }

    // ---- the lamp driver: its cathode settles at the drawing's voltage, and the lamp flashes for a small part of the cycle ----
    {
        Works w;
        w.rest();
        const double dt = 1.0 / 3000.0, hz = hertzAt (5.0), grid = gridSwingAt (5.0);
        for (int i = 0; i < 3000 * 20; ++i) w.step (dt, true, hz, grid);
        int lit = 0, n = 0;
        double most = 0.0;
        for (int i = 0; i < 3000 * 4; ++i) { w.step (dt, true, hz, grid); lit += w.lit ? 1 : 0; most = std::max (most, w.lampAmps); ++n; }
        const double share = (double) lit / n;
        check (std::abs (w.cathodeVolts - drawnCathodeVolts) < 1.0 && share > 0.08 && share < 0.30 && most > 0.3e-3 && most < 4.0e-3,
               "amp vibrato: the lamp driver's cathode settles at " + num (w.cathodeVolts) + " V (the drawing shows 17) and the neon is lit for "
               + num (share * 100.0, 0) + "% of each cycle, at most " + num (most * 1000.0, 2) + " mA");
    }

    // ---- the cell: quick to fall, slow to come back; Intensity at 1 does nothing; the divider's sums ----
    {
        Works w;
        w.rest();
        const double dt = 1.0 / 3000.0, hz = hertzAt (3.0), grid = gridSwingAt (3.0);
        for (int i = 0; i < 3000 * 20; ++i) w.step (dt, true, hz, grid);
        // One cycle: how long the level takes from 90% down to 10%, and from 10% back up to 90%.
        std::vector<double> level;
        for (int i = 0; i < (int) (3.0 * 3000.0 / hz); ++i) { w.step (dt, true, hz, grid); level.push_back (w.level (10.0)); }
        const double top = *std::max_element (level.begin(), level.end()), bottom = *std::min_element (level.begin(), level.end());
        const double hi = bottom + 0.9 * (top - bottom), lo = bottom + 0.1 * (top - bottom);
        double fall = 0.0, back = 0.0;
        for (size_t i = 1; i < level.size(); ++i)
            if (level[i - 1] >= hi && level[i] < hi)
            {
                size_t j = i;
                while (j < level.size() && level[j] > lo) ++j;
                size_t k = j;
                while (k < level.size() && level[k] <= lo) ++k;     // the bottom of the dip
                size_t m = k;
                while (m < level.size() && level[m] < hi) ++m;
                if (m < level.size()) { fall = (double) (j - i) * dt; back = (double) (m - k) * dt; break; }
            }
        check (fall > 0.0 && fall < 0.012 && back > 0.05 && back > 5.0 * fall && db (bottom) < -30.0 && top > 0.9,
               "amp vibrato: at Intensity 10 the light cell pulls the level down in " + num (fall * 1000.0) + " ms and lets it back in " + num (back * 1000.0, 0)
               + " ms (a quick drop and a slow return), to " + num (db (bottom), 0) + " dB at the bottom");

        bool nothing = true;
        for (double ohms : { 100.0, 500.0, 20.0e3, 4.0e6 })
            nothing = nothing && Works::levelWith (ohms, 1.0) == 1.0;
        // By hand, Intensity 10 (the cell straight across the whole pot), the cell at 500 ohms: three resistors side by side
        // against the source, over the same with the cell dark.
        const auto beside = [] (double a, double b, double c) { return 1.0 / (1.0 / a + 1.0 / b + 1.0 / c); };
        const double lit = beside (500.0, intensityPotOhms, onwardOhms), dark = beside (cellDarkOhms, intensityPotOhms, onwardOhms);
        const double byHand = (lit / (sourceOhms + lit)) / (dark / (sourceOhms + dark));
        double before = 1.0;
        bool deeper = true;
        for (int k = 2; k <= 10; ++k) { const double l = Works::levelWith (500.0, k); deeper = deeper && l < before; before = l; }
        check (nothing && deeper && std::abs (Works::levelWith (500.0, 10.0) - byHand) < 1.0e-9,
               "amp vibrato: Intensity at 1 leaves the level alone whatever the cell does, every step up pulls it further down, and at 10 a lit cell leaves "
               + num (db (byHand)) + " dB (the pot's and the cell's resistors by hand)");
    }

    // ---- on the amp ----
    for (double rate : { 96000.0, 48000.0 })
    {
        const std::string at = rate > 50000.0 ? "96 kHz" : "48 kHz";
        // Two notes that each fit a whole number of times into the 4 ms pieces the level is read in.
        std::vector<float> x = sine (250.0, 6.0, 0.05, rate);
        for (size_t i = 0; i < x.size(); ++i) x[i] += 0.02f * (float) std::sin (2.0 * pi * 750.0 * (double) i / rate);

        auto plainAmp = makeEffect ("amp");
        plainAmp->prepare (rate, 64);
        plainAmp->reset();
        const auto plain = run (*plainAmp, x);

        // Off (with its knobs anywhere), and on with Intensity at 1: the amp as before, sample for sample.
        const auto off = run (*amp (rate, false, 9.0f, 10.0f), x);
        const auto atOne = run (*amp (rate, true, 7.0f, 1.0f), x);
        check (off == plain && atOne == plain,
               "amp vibrato: switched off, or on with Intensity at 1, the amp is the amp of before, sample for sample (" + at + ")");

        // On: it pulses at the oscillator's speed, deep at Intensity 10 and gentler at 4.
        const double hz = hertzAt (5.0);
        const auto deep = pulseOf (run (*amp (rate, true, 5.0f, 10.0f), x), rate, 2.0);
        const auto mild = pulseOf (run (*amp (rate, true, 5.0f, 4.0f), x), rate, 2.0);
        const double want = hz * deep.seconds;
        check (std::abs (deep.dips - want) <= 1.5 && std::abs (mild.dips - want) <= 1.5 && db (deep.top / deep.bottom) > 25.0
               && db (mild.top / mild.bottom) > 2.0 && db (mild.top / mild.bottom) < 14.0,
               "amp vibrato: on, the amp pulses " + std::to_string (deep.dips) + " times in " + num (deep.seconds) + " s at Speed 5 (" + num (hz, 2) + " a second), "
               + num (db (deep.top / deep.bottom), 0) + " dB deep at Intensity 10 and " + num (db (mild.top / mild.bottom)) + " dB at 4 (" + at + ")");

        // Switched off while playing: no click, and once the cell is dark again the amp is the amp of before to the sample.
        auto fx = amp (rate, true, 6.0f, 10.0f);
        std::vector<float> y = x;
        const size_t offAt = (size_t) (2.0 * rate) / 64 * 64;
        float biggest = 0.0f, steady = 0.0f;
        for (size_t i = 0; i + 64 <= y.size(); i += 64)
        {
            if (i == offAt) fx->setParam ("vibrato", 0.0f);
            float* c[1] { y.data() + i };
            fx->process (c, 1, 64);
        }
        for (size_t i = 1; i < y.size(); ++i)
        {
            const float step = std::abs (y[i] - y[i - 1]);
            auto& most = i > offAt - 64 && i < offAt + (size_t) (0.05 * rate) ? biggest : steady;
            most = std::max (most, step);
        }
        bool same = true;
        for (size_t i = (size_t) (5.0 * rate); i < y.size() / 64 * 64; ++i)
            same = same && y[i] == plain[i];
        check (same && biggest <= steady * 1.2f,
               "amp vibrato: switched off while playing it lets go without a click, and three seconds later the amp is the amp of before, sample for sample (" + at + ")");
    }

    // ---- what it costs: the lamp and cell are worked 3000 times a second, a small sum beside the model. Timed by themselves
    //      (the amp with and without it differ by less than the timing's own wander on a busy machine) ----
    {
        constexpr double every = 1.0 / 3000.0, seconds = 20.0;
        const double hz = hertzAt (10.0), grid = gridSwingAt (10.0);
        double best = 1.0e9, sum = 0.0;

        for (int go = 0; go < 7; ++go)
        {
            Works w;
            w.rest();
            const auto t0 = std::chrono::steady_clock::now();
            for (double t = 0.0; t < seconds; t += every)
            {
                w.step (every, true, hz, grid);
                sum += w.level (10.0);
            }
            best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
        }

        const double share = best / seconds * 100.0;     // seconds of work per second of sound, in percent
        check (share < 0.5 && sum > 0.0,
               "amp vibrato: the lamp's and the cell's sums at the fastest Speed take " + num (share, 3) + "% of a block (under 0.5%)");
    }
}

} // namespace gigrig::fx
