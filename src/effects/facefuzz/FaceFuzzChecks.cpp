#include "FaceFuzz.h"
#include "../EffectChecks.h"

#include <array>
#include <cmath>
#include <complex>
#include <chrono>
#include <random>

// The round fuzz's own checks (30 Dec 2026): a quiet sound against the circuit's true analog answer at both sample
// rates and across the Fuzz knob, the Fuzz knob's own law (ours: even steps of gain), where the circuit rests and what the guitar sees looking into it against the
// published figures, the gain at full Fuzz, a soft note against a hard one (the way the pedal cleans up), which side
// of the wave bends at which level, the squared-off note at full, and what a drive must do (more Fuzz, more drive;
// about as loud as the guitar went in at its starting settings).

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;

    double measuredDb (FaceFuzz& f, double hz, double sampleRate)
    {
        constexpr double level = 1.0e-5;                // 20 millionths of a volt: far below any bend
        f.reset();
        const auto y = run (f, sine (hz, 0.6, level, sampleRate));
        return 20.0 * std::log10 (strength (y, (size_t) (0.4 * sampleRate), hz, sampleRate) / level);
    }

    // The harmonics of a 196 Hz note (2nd to 8th) against the note itself, and the 2nd and 3rd alone.
    struct Bend { double all = 0.0, second = 0.0, third = 0.0; };

    Bend harmonics (float fuzz, double level)
    {
        FaceFuzz f;
        f.setParam ("fuzz", fuzz);
        f.setParam ("volume", 10.0f);
        f.prepare (rate, 64);
        const auto y = run (f, sine (196.0, 0.8, level, rate));
        const size_t from = (size_t) (0.4 * rate);
        const double first = std::max (strength (y, from, 196.0, rate), 1.0e-12);
        double sum = 0.0;
        for (int k = 2; k <= 8; ++k) sum += std::pow (strength (y, from, 196.0 * k, rate), 2.0);
        return { std::sqrt (sum) / first, strength (y, from, 392.0, rate) / first, strength (y, from, 588.0, rate) / first };
    }
}

void faceFuzzChecks (const Check& check)
{
    // A quiet sound goes through exactly as the circuit does: the Fuzz knob at its ends and middle, both rates.
    for (double sampleRate : { 96000.0, 48000.0 })
    {
        double worst = 0.0;
        std::string where;
        for (double fz : { 0.0, 0.5, 1.0 })
        {
            FaceFuzz f;
            f.setParam ("fuzz", (float) (fz * 10.0));
            f.setParam ("volume", 10.0f);
            f.prepare (sampleRate, 64);
            for (double hz : { 40.0, 100.0, 300.0, 1000.0, 3000.0, 6000.0 })
            {
                const double want = 20.0 * std::log10 (std::abs (FaceFuzz::analogResponse (hz, FaceFuzz::fuzzTaper (fz), 1.0)));
                const double d = std::abs (measuredDb (f, hz, sampleRate) - want);
                if (d > worst) { worst = d; where = "Fuzz " + num (fz * 10.0) + ", " + num (hz, 0) + " Hz"; }
            }
        }
        check (worst < 0.3, "facefuzz: a quiet sound follows the circuit's true answer at " + num (sampleRate / 1000.0, 0) + " kHz (worst "
                            + num (worst, 3) + " dB, at " + where + ")");
    }

    // Where it rests, against the published analysis of a good one.
    {
        const auto r = FaceFuzz::restingVolts();
        check (r.collector1 < -0.5 && r.collector1 > -0.75 && r.collector2 < -4.0 && r.collector2 > -5.0,
               "facefuzz: with no sound Q1's collector rests at " + num (r.collector1, 2) + " V and Q2's at " + num (r.collector2, 2)
               + " V (published for a well-chosen pair: -0.5 to -0.7 V, and -4.5 V, half the battery)");
        check (r.base1 < -0.08 && r.base1 > -0.25,
               "facefuzz: Q1's base rests at " + num (r.base1, 3) + " V (germanium: a tenth to a quarter of a volt, where silicon needs 0.6)");
    }

    // What the guitar sees, and the gain.
    {
        const double full = FaceFuzz::inputOhms (1000.0, 1.0), none = FaceFuzz::inputOhms (1000.0, 0.0);
        check (full > 5000.0 && full < 8500.0 && none < full * 0.25,
               "facefuzz: the guitar sees " + num (full / 1000.0, 2) + "k looking in at full Fuzz (published: 5.2k to 8.4k) and "
               + num (none, 0) + " ohms with Fuzz down, where the feedback is at its strongest");

        const double socket = 20.0 * std::log10 (std::abs (FaceFuzz::socketResponse (1000.0, 1.0, 1.0)));
        const double played = 20.0 * std::log10 (std::abs (FaceFuzz::analogResponse (1000.0, 1.0, 1.0)));
        check (socket > 44.0 && socket < 52.0 && played < socket - 3.0,
               "facefuzz: at full Fuzz and Volume a small sound at the input socket comes out " + num (socket) + " dB up (published, measured: about 48 dB); "
               "from the guitar itself " + num (played) + " dB, because the pedal's low input loads the guitar");

        const double down = 20.0 * std::log10 (std::abs (FaceFuzz::analogResponse (1000.0, 0.0, 1.0)));
        check (down < played - 20.0, "facefuzz: with Fuzz down the same sound from the guitar comes out " + num (down) + " dB up: the Fuzz knob is the gain");

        check (std::abs (FaceFuzz::volumeTaper (0.5) - 0.1) < 0.005 && std::abs (FaceFuzz::volumeTaper (1.0) - 1.0) < 1.0e-12 && std::abs (FaceFuzz::volumeTaper (0.0)) < 1.0e-12,
               "facefuzz: the Volume pot is logarithmic (a tenth of its track at half way: " + num (FaceFuzz::volumeTaper (0.5), 3) + ")");
    }

    // The Fuzz knob's law, which is ours: its ends are the pot's ends, it only ever goes up, and each number on the
    // knob raises the gain by about the same amount (on a plain pot the first half of the turn is 6 dB and the
    // second 24, most of it in the last tenth). Then the same on a played note at a guitar's level: the middle of
    // the knob is a middling fuzz.
    {
        const auto gainDb = [] (double k) { return 20.0 * std::log10 (std::abs (FaceFuzz::analogResponse (1000.0, FaceFuzz::fuzzTaper (k), 1.0))); };
        const double bottom = gainDb (0.0), top = gainDb (1.0), even = (top - bottom) / 10.0;
        bool rises = true;
        double smallest = 1.0e9, biggest = 0.0, before = FaceFuzz::fuzzTaper (0.0);
        for (int k = 1; k <= 100; ++k)
        {
            const double now = FaceFuzz::fuzzTaper (k / 100.0);
            rises = rises && now > before;
            before = now;
        }
        for (int k = 1; k <= 10; ++k)
        {
            const double step = gainDb (k / 10.0) - gainDb ((k - 1) / 10.0);
            smallest = std::min (smallest, step);
            biggest = std::max (biggest, step);
        }
        check (FaceFuzz::fuzzTaper (0.0) == 0.0 && FaceFuzz::fuzzTaper (1.0) == 1.0 && rises,
               "facefuzz: the Fuzz knob's law leaves Fuzz 0 and Fuzz 10 the pot's two ends, exactly, and only ever goes up between them");
        check (smallest > 0.8 * even && biggest < 1.2 * even && std::abs (20.0 * std::log10 (FaceFuzz::fuzzSpread) - (top - bottom)) < 0.5,
               "facefuzz: each number on the Fuzz knob raises the gain by about the same (" + num (bottom) + " dB at 0, " + num (top) + " dB at 10; steps of "
               + num (smallest, 2) + " to " + num (biggest, 2) + " dB, even would be " + num (even, 2) + "; at 5 " + num (gainDb (0.5)) + " dB, where a plain pot gives "
               + num (20.0 * std::log10 (std::abs (FaceFuzz::analogResponse (1000.0, 0.5, 1.0)))) + ")");

        // A note where Tom's take of his electric sits.
        std::array<double, 5> bent {};
        for (int k = 0; k < 5; ++k) bent[(size_t) k] = harmonics ((float) (2.5 * k), 0.007).all;
        const double span = bent[4] - bent[0];
        check (bent[1] > bent[0] && bent[2] > bent[1] && bent[3] > bent[2] && bent[4] > bent[3]
               && bent[2] - bent[0] > 0.3 * span && bent[2] - bent[0] < 0.7 * span,
               "facefuzz: a note at a guitar's own level has " + num (bent[0] * 100.0) + "%, " + num (bent[1] * 100.0) + "%, " + num (bent[2] * 100.0) + "%, "
               + num (bent[3] * 100.0) + "% and " + num (bent[4] * 100.0) + "% harmonics at Fuzz 0, 2.5, 5, 7.5 and 10: the middle of the knob is a middling fuzz");
    }

    // How it cleans up: the same note played softer, as with the guitar's volume turned back.
    {
        const auto hard = harmonics (5.0f, 0.1), soft = harmonics (5.0f, 0.003), softer = harmonics (5.0f, 0.001);
        check (hard.all > 0.3 && soft.all < hard.all * 0.25 && softer.all < 0.01,
               "facefuzz: at Fuzz 5 a full note has " + num (hard.all * 100.0) + "% harmonics, the same note 30 dB softer " + num (soft.all * 100.0, 2)
               + "% and 40 dB softer " + num (softer.all * 100.0, 2) + "%: it cleans up as the guitar is turned back");

        const auto fullHard = harmonics (10.0f, 0.1), fullSoft = harmonics (10.0f, 0.0003);
        check (fullHard.all > 0.3 && fullSoft.all < 0.1,
               "facefuzz: at Fuzz 10 a full note has " + num (fullHard.all * 100.0) + "% harmonics and one 50 dB softer " + num (fullSoft.all * 100.0, 2) + "%");

        // The first bend is on one side of the wave (the second harmonic leads); a middling note is squared off
        // evenly, because Q2 rests half way up the battery; a hard one comes out lopsided again, the two halves of
        // the wave no longer the same length.
        const auto first = harmonics (10.0f, 0.0003), middle = harmonics (10.0f, 0.01);
        check (first.second > first.third * 4.0 && middle.third > 0.25 && middle.second < 0.05 && fullHard.second > 0.15,
               "facefuzz: the first bend is on one side (2nd harmonic " + num (first.second * 100.0, 2) + "%, 3rd " + num (first.third * 100.0, 2)
               + "%), a middling note is squared evenly (2nd " + num (middle.second * 100.0) + "%, 3rd " + num (middle.third * 100.0)
               + "%), a hard one lopsided (2nd " + num (fullHard.second * 100.0) + "%)");
    }

    // Full Fuzz squares a note off, and unevenly: the two halves of the wave are not the same height.
    {
        FaceFuzz f;
        f.setParam ("fuzz", 10.0f);
        f.setParam ("volume", 10.0f);
        f.prepare (rate, 64);
        const auto y = run (f, sine (196.0, 0.8, 0.1, rate));
        const size_t from = (size_t) (0.4 * rate);
        double up = 0.0, down = 0.0;
        for (size_t i = from; i < y.size(); ++i) { up = std::max (up, (double) y[i]); down = std::min (down, (double) y[i]); }
        const double crestDb = 20.0 * std::log10 (std::max (up, -down) / rms (y, from));
        check (crestDb < 6.5, "facefuzz: full Fuzz squares the note off (peak " + num (crestDb) + " dB over average)");
        check (up < 0.3 && -down < 0.3,
               "facefuzz: the most it can put out is " + num (2.0 * up, 2) + " V up and " + num (-2.0 * down, 2) + " V down (R2 over R2 + R3 of the battery's 9 V is 0.49 V)");
    }

    // What a drive must do.
    {
        const auto lo = harmonics (0.0f, 0.005), hi = harmonics (10.0f, 0.005);
        check (hi.all > lo.all * 2.0 && hi.all > 0.1,
               "facefuzz: more Fuzz gives more drive (a soft note: harmonics " + num (lo.all * 100.0, 2) + "% at 0, " + num (hi.all * 100.0) + "% at 10)");

        // A fuzz puts out the same level whatever goes in, so "as loud as the guitar" is true for one level of
        // playing only: a note at 0.02 of full scale, where Tom's takes of his electric sit.
        FaceFuzz f;
        f.prepare (rate, 64);
        const auto x = sine (196.0, 0.8, 0.02, rate);
        const size_t from = (size_t) (0.4 * rate);
        const double ratioDb = 20.0 * std::log10 (rms (run (f, x), from) / rms (x, from));
        check (std::abs (ratioDb) < 9.0, "facefuzz: at its defaults a note at a guitar's own level comes out within 9 dB of how it went in (" + num (ratioDb) + " dB)");
    }

    // A start is silent at every place of the Fuzz knob, its ends too (review, 1 Jan 2027: the resting point was
    // always the one for the pot's 1k, and at either end, where each half is held to 1 ohm, the track is 1001: a
    // thump of about -80 dB after every start and reset at Fuzz 10, where it starts).
    {
        double loudest = 0.0;
        std::string where;
        for (float fz : { 0.0f, 5.0f, 9.99f, 10.0f })
            for (double sampleRate : { 96000.0, 48000.0 })
            {
                FaceFuzz f;
                f.setParam ("fuzz", fz);
                f.setParam ("volume", 10.0f);
                f.prepare (sampleRate, 64);
                for (float v : run (f, std::vector<float> ((size_t) (0.5 * sampleRate), 0.0f)))
                    if (std::abs (v) > loudest) { loudest = std::abs (v); where = "Fuzz " + num (fz, 2) + " at " + num (sampleRate / 1000.0, 0) + " kHz"; }
            }
        check (loudest < 1.0e-7, "facefuzz: silence after a start stays silent at Fuzz 0, 5, 9.99 and 10 (loudest " + num (20.0 * std::log10 (loudest + 1.0e-30))
                                     + " dBFS, " + where + ")");
    }

    // Broadband sound (white noise, hiss with the guitar's volume down) swings the circuit far between samples: it is
    // the fuzz's hardest work. Newton's method must not creep (review, 1 Jan 2027: 7 steps a sample on noise 40 dB down
    // at full Fuzz, 16% of a block), and the whole stays inside four times the effect's budget, the margin a sine has.
    {
        std::mt19937 gen (5);
        std::normal_distribution<float> hiss (0.0f, 1.0f);
        double mostSteps = 0.0;
        std::string where;
        for (double db : { -60.0, -40.0, -20.0 })
        {
            std::vector<float> x ((size_t) (0.5 * rate));
            for (auto& v : x) v = (float) std::pow (10.0, db / 20.0) * hiss (gen);
            FaceFuzz f;
            f.prepare (rate, 64);
            run (f, x);
            if (f.meanSteps() > mostSteps) { mostSteps = f.meanSteps(); where = num (db, 0) + " dB"; }
        }
        check (mostSteps < 5.5, "facefuzz: on white noise at full Fuzz Newton's method takes " + num (mostSteps, 2) + " steps a sample on average (most at " + where
                                    + "; 5.5 allowed, it took 7 before it was taught to come down a junction's curve)");

        std::vector<float> x ((size_t) (2.0 * rate));
        for (auto& v : x) v = 0.01f * hiss (gen);
        double best = 1.0e9, budget = 0.0;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            FaceFuzz f;
            f.prepare (rate, 64);
            budget = 4.0 * f.cpuBudgetPercent();
            auto y = x;
            const auto start = std::chrono::steady_clock::now();
            for (size_t i = 0; i + 64 <= y.size(); i += 64)
            {
                float* p = y.data() + i;
                f.process (&p, 1, 64);
            }
            best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() / ((double) y.size() / rate) * 100.0);
        }
        check (best <= budget, "facefuzz: on white noise 40 dB down at full Fuzz it uses " + num (best, 2) + "% of each block at 96 kHz / 64 (allowed " + num (budget, 0)
                                   + "%, four times its budget for a note)");
    }
}

} // namespace gigrig::fx
