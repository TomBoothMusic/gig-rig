#include "BluesCircuit.h"
#include "../EffectChecks.h"

#include <cmath>
#include <complex>
#include <random>

// The blue overdrive's own checks (30 Dec 2026): a quiet sound against the circuit's true analog answer at both sample
// rates and every knob's ends; the published figures of its parts (each gain stage's gain and where its low end
// starts, the 125 Hz lift, what Tone does, the pots' tracks); where the two three-transistor amplifiers rest and how
// far they swing; the solving itself (never given up, as right as a far finer one); clean with the knob down
// and a soft note, driven with it up, the harmonics mostly odd.

namespace gigrig::fx
{

using namespace test;
using namespace bluescircuit;

void driveChecks (const std::string& id, const Check&);

namespace
{
    using Part = BluesCircuit::Part;

    double db (std::complex<double> c)     { return 20.0 * std::log10 (std::abs (c)); }
    double truth (Part part, double hz, double level, double tone, double gain)   { return db (BluesCircuit::analogResponse (part, hz, level, tone, gain)); }

    double measuredDb (BluesCircuit& b, double hz, double rate)
    {
        constexpr double level = 3.0e-5;            // 60 millionths of a volt: nothing bends, even at full Gain
        b.reset();
        const auto y = run (b, sine (hz, 0.5, level, rate));
        return 20.0 * std::log10 (strength (y, (size_t) (0.3 * rate), hz, rate) / level);
    }

    // A 196 Hz note: the harmonics over the note itself, odd ones and even ones apart.
    void harmonics (float gain, double level, double& odd, double& even)
    {
        constexpr double rate = 96000.0;
        BluesCircuit b;
        b.setParam ("gain", gain);
        b.prepare (rate, 64);
        const auto y = run (b, sine (196.0, 0.8, level, rate));
        const size_t from = (size_t) (0.4 * rate);
        double o = 0.0, e = 0.0;
        for (int k = 2; k <= 9; ++k)
            (k % 2 == 1 ? o : e) += std::pow (strength (y, from, 196.0 * k, rate), 2.0);
        const double f = strength (y, from, 196.0, rate);
        odd = std::sqrt (o) / f;
        even = std::sqrt (e) / f;
    }
}

void bluesCircuitChecks (const Check& check)
{
    driveChecks ("bluescircuit", check);

    // A quiet sound goes through exactly as the circuit does: every knob at its ends and middle, both rates.
    for (double rate : { 96000.0, 48000.0 })
    {
        double worst = 0.0, worstTop = 0.0;
        std::string where;
        for (double g : { 0.0, 0.5, 1.0 })
            for (double t : { 0.0, 0.5, 1.0 })
                for (double l : { 1.0, 0.5 })
                {
                    if (l < 1.0 && t != 0.5) continue;
                    BluesCircuit b;
                    b.setParam ("gain", (float) (g * 10.0));
                    b.setParam ("tone", (float) (t * 10.0));
                    b.setParam ("level", (float) (l * 10.0));
                    b.prepare (rate, 64);
                    for (double hz : { 60.0, 125.0, 200.0, 700.0, 2000.0, 6000.0 })
                    {
                        const double d = std::abs (measuredDb (b, hz, rate) - truth (Part::whole, hz, l, t, g));
                        if (d > worst) { worst = d; where = "Gain " + num (g * 10.0) + ", Tone " + num (t * 10.0) + ", Level " + num (l * 10.0) + ", " + num (hz, 0) + " Hz"; }
                    }
                    worstTop = std::max (worstTop, std::abs (measuredDb (b, 10000.0, rate) - truth (Part::whole, 10000.0, l, t, g)));
                }
        check (worst < 0.3, "bluescircuit: a quiet sound follows the circuit's true answer at " + num (rate / 1000.0, 0) + " kHz (worst "
                            + num (worst, 3) + " dB, at " + where + ")");
        check (worstTop < 0.4, "bluescircuit: and at 10 kHz within " + num (worstTop, 3) + " dB at " + num (rate / 1000.0, 0) + " kHz");
    }

    // The parts against their published figures.
    {
        // The first amplifier: 1 + (22k + the pot) / 1.5k, with 0.15 uF under the 1.5k: full gain only above 707 Hz.
        double best = -1.0e9, at = 0.0;
        for (double hz = 100.0; hz < 15000.0; hz *= 1.02)
        {
            const double d = truth (Part::firstAmp, hz, 1.0, 0.5, 1.0);
            if (d > best) { best = d; at = hz; }
        }
        check (best > 40.0 && best < 45.0 && at > 1500.0 && at < 4000.0,
               "bluescircuit: at full Gain the first stage's gain peaks at " + num (best) + " dB near " + num (at, 0)
               + " Hz (a builder's measurement: a little over 40 dB, peaking between 2 and 3 kHz)");
        const double low = truth (Part::firstAmp, 100.0, 1.0, 0.5, 0.5), high = truth (Part::firstAmp, 3000.0, 1.0, 0.5, 0.5);
        const double corner = truth (Part::firstAmp, 707.0, 1.0, 0.5, 0.5);
        check (high - low > 10.0 && high - low < 18.0 && high - corner > 2.0 && high - corner < 4.0,
               "bluescircuit: the first stage holds the lows back before the clipping: 100 Hz is " + num (high - low) + " dB under 3 kHz, 707 Hz "
               + num (high - corner) + " dB under (1.5k and 0.15 uF: 3 dB at 707 Hz)");
        const double bottom = truth (Part::firstAmp, 3000.0, 1.0, 0.5, 0.0);
        const double ideal = 20.0 * std::log10 (1.0 + r29 / r31);
        check (std::abs (bottom - ideal) < 1.0, "bluescircuit: with Gain at 0 the first stage's gain is " + num (bottom, 2) + " dB (1 + 22k / 1.5k is "
                                                + num (ideal, 2) + " dB; the three transistors fall a little short of a perfect amplifier)");

        // The second: 1 + (33k + the pot) / 2.2k, flat down to 72 Hz.
        const double two = truth (Part::secondAmp, 1000.0, 1.0, 0.5, 1.0), twoLow = truth (Part::secondAmp, 100.0, 1.0, 0.5, 1.0);
        const double twoHigh = truth (Part::secondAmp, 6000.0, 1.0, 0.5, 1.0);
        check (two > 38.0 && two < 42.5 && two - twoLow < 1.5 && two - twoHigh < 4.0,
               "bluescircuit: at full Gain the second stage's gain is " + num (two) + " dB at 1 kHz, " + num (twoLow) + " at 100 Hz and "
               + num (twoHigh) + " at 6 kHz (measured: just under 40 dB, flat from 100 Hz to 6 kHz)");

        // The tone network between the stages only takes away, and the diodes do nothing to a quiet sound.
        const double between = truth (Part::firstStage, 1000.0, 1.0, 0.5, 0.5) - truth (Part::firstAmp, 1000.0, 1.0, 0.5, 0.5);
        check (between < -14.0 && between > -20.0, "bluescircuit: the network between the stages takes " + num (-between) + " dB at 1 kHz (100k into 15k: 17.7)");

        // The lift after the clipping.
        double lift = -1.0e9, liftAt = 0.0;
        for (double hz = 60.0; hz < 300.0; hz += 0.5)
        {
            const double d = truth (Part::output, hz, 1.0, 0.5, 0.5);
            if (d > lift) { lift = d; liftAt = hz; }
        }
        const double flat = truth (Part::output, 1000.0, 1.0, 0.5, 0.5), under = truth (Part::output, 40.0, 1.0, 0.5, 0.5);
        check (lift > 5.0 && lift < 7.0 && liftAt > 115.0 && liftAt < 135.0 && std::abs (flat) < 1.0 && std::abs (under) < 1.0,
               "bluescircuit: the output amplifier lifts " + num (lift, 2) + " dB at " + num (liftAt) + " Hz and leaves 1 kHz ("
               + num (flat, 2) + " dB) and 40 Hz (" + num (under, 2) + " dB) alone (published: about 6 dB near 125 Hz)");

        // Tone: clockwise is brighter, it works on the highs only and never adds bass.
        const auto after = [] (double hz, double tone) { return truth (Part::secondStage, hz, 1.0, tone, 0.5) - truth (Part::secondAmp, hz, 1.0, tone, 0.5); };
        const double bass = after (100.0, 1.0) - after (100.0, 0.0), top = after (5000.0, 1.0) - after (5000.0, 0.0);
        const double mid = after (5000.0, 0.5) - after (5000.0, 0.0);
        check (std::abs (bass) < 0.5 && top > 10.0 && mid > 0.0 && mid < top,
               "bluescircuit: Tone from 0 to 10 moves 5 kHz by " + num (top) + " dB (brighter clockwise) and 100 Hz by " + num (bass, 2) + " dB");

        // The pots.
        check (std::abs (audioTaper (0.5) - 0.15) < 1.0e-9 && audioTaper (0.0) == 0.0 && std::abs (audioTaper (1.0) - 1.0) < 1.0e-12,
               "bluescircuit: the Gain and Level pots' tracks are at 15% half way round (the makers' A curve)");
        const double halfLevel = truth (Part::whole, 1000.0, 0.5, 0.5, 0.5) - truth (Part::whole, 1000.0, 1.0, 0.5, 0.5);
        check (halfLevel < -15.0 && halfLevel > -18.0, "bluescircuit: Level at 5 is " + num (-halfLevel) + " dB under Level at 10 (15% of the track: 16.5)");
    }

    // Where the two amplifiers rest, and how far they swing.
    {
        const auto rest = findRest<StageAndDiodes, first::N, first::S> (first::wiring (0.5));
        const double out = rest.ports[StageParts::out], collector = rest.currents[3], pair = rest.currents[0] + rest.currents[1];
        check (rest.found && std::abs (out - bias) < 0.3 && collector > 1.0e-3 && collector < 3.0e-3 && pair > 0.5e-3 && pair < 1.5e-3
               && rest.currents[1] > rest.currents[0],
               "bluescircuit: with no sound a gain stage's output rests at " + num (out, 2) + " V (the bias is 4), its PNP carries " + num (collector * 1000.0, 2)
               + " mA and its two JFETs share " + num (pair * 1000.0, 2) + " mA, the feedback's the larger part");

        constexpr double rate = 192000.0;
        first::Worked worked;
        reduce (first::wiring (1.0), rate, worked);
        FirstStage stage;
        stage.rest (rest, worked);
        double top = 0.0, bottom = 99.0;
        for (int i = 0; i < 19200; ++i)
        {
            stage.tick (worked, bias + 0.3 * std::sin (2.0 * pi * 400.0 * (double) i / rate));
            if (i > 9600) { top = std::max (top, stage.u[StageParts::out]); bottom = std::min (bottom, stage.u[StageParts::out]); }
        }
        check (top > 7.6 && top < supply && bottom < 0.5 && bottom > 0.0,
               "bluescircuit: driven hard a gain stage swings from " + num (bottom, 2) + " to " + num (top, 2) + " V (nearly the whole of its 8 V supply)");
    }

    // The solving: never given up, and as right as a far finer solving of every sample.
    {
        constexpr double rate = 192000.0;
        const auto restOne = findRest<StageAndDiodes, first::N, first::S> (first::wiring (0.5));
        const auto restTwo = findRest<StageOnly, second::N, second::S> (second::wiring (0.5, 0.5, 0.5));
        first::Worked one;
        second::Worked two;
        reduce (first::wiring (0.7), rate, one);
        reduce (second::wiring (0.7, 0.5, 0.5), rate, two);
        FirstStage a, exactA;
        SecondStage b, exactB;
        a.rest (restOne, one);  exactA.rest (restOne, one);
        b.rest (restTwo, two);  exactB.rest (restTwo, two);
        exactA.newton.care = 1.0e-5;                // a last step a hundred-thousandth the size of the ordinary one
        exactB.newton.care = 1.0e-5;
        double error = 0.0, size = 0.0, mean = 0.0;
        const int n = 96000;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / rate;
            // Three strings and a high one, loud enough to clip both stages, swelling and dying.
            const double x = (0.5 - 0.5 * std::cos (2.0 * pi * 2.0 * t))
                             * (0.3 * std::sin (2.0 * pi * 196.0 * t) + 0.08 * std::sin (2.0 * pi * 247.0 * t) + 0.06 * std::sin (2.0 * pi * 330.0 * t) + 0.02 * std::sin (2.0 * pi * 2100.0 * t));
            const double y = b.tick (two, a.tick (one, bias + x));
            const double between = exactA.tick (one, bias + x);
            const double exact = exactB.tick (two, between);
            error += (y - exact) * (y - exact);
            size += exact * exact;
            mean += exact;
        }
        size = size / n - (mean / n) * (mean / n);
        const double under = 10.0 * std::log10 (error / n / size);
        check (under < -90.0, "bluescircuit: a loud chord through both stages comes out as when every sample is solved a hundred thousand times finer (the difference is "
                              + num (-under, 0) + " dB under the sound)");
        check (a.worst < 40 && b.worst < 40, "bluescircuit: on that chord no sample took more than " + std::to_string (std::max (a.worst, b.worst)) + " steps of Newton's method");

        BluesCircuit pedal;
        pedal.setParam ("gain", 10.0f);
        pedal.setParam ("level", 10.0f);
        pedal.prepare (96000.0, 64);
        std::mt19937 rng (7);
        std::uniform_real_distribution<float> any (-1.0f, 1.0f);
        std::vector<float> noise (48000);
        for (auto& v : noise) v = any (rng);
        const auto out = run (pedal, noise);
        bool fine = true;
        for (float v : out) fine = fine && std::isfinite (v) && std::abs (v) < 2.0f;
        check (fine && pedal.worstSteps() < 80, "bluescircuit: full-scale noise at full Gain is solved at every sample (the most steps one took: "
                                                + std::to_string (pedal.worstSteps()) + ", given up at 80)");

        // Far too hot (boosts stacked in front: 40 and 100 dB over full scale): every sample is still solved, the sound stays
        // inside the output amplifier's reach, and after it the pedal comes back to silence and plays a note as a fresh one does
        // (review, 1 Jan 2027: the stages gave up on many samples, came out at thousands of volts and were not back 2 s later).
        // "As a fresh one" within 0.05: after 100 dB over, the input's coupling capacitors (a plain network that never clips)
        // still hold a little charge 3 s later, which moves the stage's resting point a touch; after 40 dB over it is 0.00003.
        bool hotFine = true;
        int hotWorst = 0;
        double hotAfter = 0.0, noteDiff = 0.0;
        for (double db : { 40.0, 100.0 })
        {
            BluesCircuit hot;
            hot.setParam ("gain", 10.0f);
            hot.setParam ("level", 10.0f);
            hot.prepare (96000.0, 64);
            auto x = sine (110.0, 0.5, std::pow (10.0, db / 20.0), 96000.0);
            for (float v : run (hot, x)) hotFine = hotFine && std::isfinite (v) && std::abs (v) < 2.0f;
            hotWorst = std::max (hotWorst, hot.worstSteps());
            const auto quiet = run (hot, std::vector<float> (3 * 96000, 0.0f));
            for (size_t i = quiet.size() - 9600; i < quiet.size(); ++i) hotAfter = std::max (hotAfter, (double) std::abs (quiet[i]));

            BluesCircuit fresh;
            fresh.setParam ("gain", 10.0f);
            fresh.setParam ("level", 10.0f);
            fresh.prepare (96000.0, 64);
            run (fresh, std::vector<float> (3 * 96000, 0.0f));
            const auto hotNote = run (hot, sine (440.0, 0.2, 0.1, 96000.0)), freshNote = run (fresh, sine (440.0, 0.2, 0.1, 96000.0));
            for (size_t i = 0; i < hotNote.size(); ++i) noteDiff = std::max (noteDiff, (double) std::abs (hotNote[i] - freshNote[i]));
        }
        check (hotFine && hotWorst < 40 && hotAfter < 1.0e-4 && noteDiff < 0.05,
               "bluescircuit: a sound 40 and 100 dB over full scale is solved at every sample (most steps " + std::to_string (hotWorst) + "), stays in reach,"
               + " is silent 3 s after (" + num (hotAfter * 1.0e6, 2) + " millionths) and a note then plays as on a fresh pedal (within " + num (noteDiff, 4) + ")");
    }

    // Clean with the knob down and a soft note, driven with it up, and the harmonics mostly odd.
    {
        double cleanOdd, cleanEven, odd, even;
        harmonics (0.0f, 0.01, cleanOdd, cleanEven);
        harmonics (10.0f, 0.05, odd, even);
        check (cleanOdd + cleanEven < 0.02 && odd > 0.2,
               "bluescircuit: a soft note is clean at Gain 0 (" + num ((cleanOdd + cleanEven) * 100.0, 2) + "% harmonics) and a guitar-level note driven at 10 ("
               + num (odd * 100.0) + "%)");
        check (odd > 4.0 * even, "bluescircuit: driven, its harmonics are mostly the odd ones (odd " + num (odd * 100.0) + "%, even " + num (even * 100.0)
                                 + "%: each stage clips nearly evenly at both ends)");
    }
}

} // namespace gigrig::fx
