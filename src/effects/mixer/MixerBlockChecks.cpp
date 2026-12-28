#include "MixerBlocks.h"
#include "EqCurveMath.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

// The mixer blocks' own checks (the standard checks in EffectChecks.cpp run on them too).

namespace gigrig::fx
{

using namespace test;

void mixerBlockChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.3 * rate);

    /** How much louder or quieter a steady note comes out, in dB. */
    const auto gainAt = [&] (Effect& fx, double hz, double level = 0.1)
    {
        fx.reset();
        const auto x = sine (hz, 0.6, level, rate);
        return 20.0 * std::log10 (std::max (strength (run (fx, x), from, hz, rate), 1.0e-12) / strength (x, from, hz, rate));
    };

    // ---- the EQ ----
    {
        auto fx = makeEffect ("mixeq");
        fx->prepare (rate, 64);

        double worst = 0.0;
        for (double hz : { 40.0, 100.0, 1000.0, 5000.0, 15000.0 })
            worst = std::max (worst, std::abs (gainAt (*fx, hz)));
        check (worst < 0.1, "mixeq: with everything at its starting point it changes nothing (within " + num (worst, 2) + " dB from 40 Hz to 15 kHz)");

        fx->setParam ("b2g", 6.0f);
        const double at = gainAt (*fx, 800.0), low = gainAt (*fx, 80.0), high = gainAt (*fx, 8000.0);
        check (std::abs (at - 6.0) < 0.5 && std::abs (low) < 0.5 && std::abs (high) < 0.5,
               "mixeq: Band 2 up 6 dB lifts 800 Hz by " + num (at) + " dB and leaves 80 Hz (" + num (low) + ") and 8 kHz (" + num (high) + ") alone");

        fx->setParam ("b2q", 8.0f);
        const double narrow = gainAt (*fx, 500.0);
        fx->setParam ("b2q", 0.5f);
        const double wide = gainAt (*fx, 500.0);
        check (wide > narrow + 2.0, "mixeq: a band's width works (500 Hz is lifted " + num (narrow) + " dB narrow, " + num (wide) + " dB wide)");
        fx->setParam ("b2g", 0.0f);

        fx->setParam ("b2f", 2000.0f);
        fx->setParam ("b2g", -9.0f);
        fx->setParam ("b2q", 1.0f);
        const double moved = gainAt (*fx, 2000.0);
        check (std::abs (moved + 9.0) < 0.5, "mixeq: a band can be moved and cut (2 kHz down " + num (-moved) + " dB)");
        fx->setParam ("b2g", 0.0f);

        fx->setParam ("lowcut", 120.0f);
        const double rumble = gainAt (*fx, 40.0), voice = gainAt (*fx, 400.0);
        check (rumble < -12.0 && std::abs (voice) < 0.7, "mixeq: Low cut at 120 Hz takes 40 Hz down " + num (-rumble) + " dB and leaves 400 Hz alone (" + num (voice) + ")");
        fx->setParam ("lowcut", 20.0f);

        fx->setParam ("lsg", 6.0f);
        fx->setParam ("hsg", -6.0f);
        const double shelfLow = gainAt (*fx, 40.0), shelfHigh = gainAt (*fx, 15000.0), middle = gainAt (*fx, 900.0);
        check (std::abs (shelfLow - 6.0) < 1.0 && std::abs (shelfHigh + 6.0) < 1.0 && std::abs (middle) < 1.0,
               "mixeq: the shelves work (40 Hz " + num (shelfLow) + " dB, 15 kHz " + num (shelfHigh) + " dB, 900 Hz " + num (middle) + " dB)");

        // ---- the curve the screens draw ----
        // The phone and tablet page (remote/eq-curve.js) and the laptop's Mixer tab draw the EQ's
        // curve from sums, not from sound. The sums are in EqCurveMath.h, and the real EQ is held
        // to them here: if the EQ ever changes, this fails, and EqCurveMath.h and
        // remote/eq-curve.js must both be changed to match.
        {
            EqCurveValues cv;
            cv.lowcut = 90.0;  cv.highcut = 14000.0;
            cv.lsf = 150.0;    cv.lsg = 4.0;
            cv.hsf = 6000.0;   cv.hsg = 5.0;
            cv.bf = { 300.0, 1200.0, 3500.0, 60.0, 650.0, 9000.0 };     // Band 4 down at 60 Hz: any band may go anywhere now
            cv.bg = { -6.0, 5.0, -8.0, 3.0, -12.0, 4.0 };               // Bands 5 and 6 (7 Dec 2026): 5 as a tight cut, the notch filters' old job
            cv.bq = { 2.0, 0.7, 6.0, 1.5, 10.0, 1.2 };

            fx->setParam ("lsg", 0.0f);
            fx->setParam ("hsg", 0.0f);
            fx->setParam ("lowcut", (float) cv.lowcut);   fx->setParam ("highcut", (float) cv.highcut);
            fx->setParam ("lsf", (float) cv.lsf);         fx->setParam ("lsg", (float) cv.lsg);
            fx->setParam ("hsf", (float) cv.hsf);         fx->setParam ("hsg", (float) cv.hsg);

            for (int b = 0; b < MixEq::numBells; ++b)
            {
                const auto n = std::to_string (b + 1);
                fx->setParam ("b" + n + "f", (float) cv.bf[(size_t) b]);
                fx->setParam ("b" + n + "g", (float) cv.bg[(size_t) b]);
                fx->setParam ("b" + n + "q", (float) cv.bq[(size_t) b]);
            }

            const bool reached = std::abs (fx->getParam (fx->paramIndex ("b4f")) - 60.0f) < 0.01f;
            double off = 0.0, biggest = 0.0;

            for (double hz : { 40.0, 60.0, 100.0, 180.0, 300.0, 650.0, 1200.0, 2400.0, 3500.0, 5000.0, 9000.0, 16000.0 })
            {
                const double drawn = eqCurveDb (cv, hz, rate);

                off = std::max (off, std::abs (gainAt (*fx, hz) - drawn));
                biggest = std::max (biggest, std::abs (drawn));
            }

            check (reached && off < 0.25 && biggest > 6.0,
                   "mixeq: the curve the screen draws is the EQ's real response, with all six bands in use, Band 4 moved down to 60 Hz and Band 5 a tight 12 dB cut (within "
                   + num (off, 2) + " dB at twelve notes from 40 Hz to 16 kHz)");

            for (const char* id : { "lsg", "hsg", "b1g", "b2g", "b3g", "b4g", "b5g", "b6g" })
                fx->setParam (id, 0.0f);
            fx->setParam ("lowcut", 20.0f);
            fx->setParam ("highcut", 20000.0f);
            fx->setParam ("b1f", 250.0f);          // back where Band 1 starts, for the check below
            fx->setParam ("b1q", 1.0f);
        }

        // ---- dynamic bands (18 Dec 2026, Tom's wanted-later list) ----
        {
            // Range at 0 (where every band starts, and what every file saved before reads as) is the plain bell, sample for sample,
            // whatever Thresh, Att, Rel and Ratio say.
            auto plain = makeEffect ("mixeq");
            auto still = makeEffect ("mixeq");
            plain->prepare (rate, 64);
            still->prepare (rate, 64);
            for (auto* e : { plain.get(), still.get() })
            {
                e->setParam ("b3g", 4.0f);
                e->setParam ("b5f", 180.0f);
                e->setParam ("b5g", -6.0f);
            }
            for (int b = 1; b <= MixEq::numBells; ++b)
            {
                const auto n = "b" + std::to_string (b);
                still->setParam (n + "thr", -55.0f);
                still->setParam (n + "atk", 1.0f);
                still->setParam (n + "rel", 40.0f);
                still->setParam (n + "rat", 10.0f);
            }

            std::vector<float> x ((size_t) (0.5 * rate));
            std::mt19937 noise (7);
            std::normal_distribution<float> d (0.0f, 0.3f);
            for (auto& v : x) v = d (noise);
            const auto a = run (*plain, x), b = run (*still, x);
            float apart = 0.0f;
            for (size_t i = 0; i < a.size(); ++i) apart = std::max (apart, std::abs (a[i] - b[i]));
            check (apart == 0.0f, "mixeq: with every Range at 0 the dynamic settings change nothing, to the last sample (Thresh, Att, Rel and Ratio all moved)");

            // B3 at 2.5 kHz, Range -9, Thresh -30: a loud note there is cut about 9 dB, a quiet one not at all, a loud low note is let be.
            fx->setParam ("b3f", 2500.0f);
            fx->setParam ("b3thr", -30.0f);
            fx->setParam ("b3rng", -9.0f);
            const double loud = gainAt (*fx, 2500.0, 0.3), quiet = gainAt (*fx, 2500.0, 0.002), low = gainAt (*fx, 250.0, 0.3);
            const auto* eq = dynamic_cast<const MixEq*> (fx.get());
            gainAt (*fx, 2500.0, 0.3);
            const double told = eq != nullptr ? eq->dynamicDb (2) : 0.0;
            check (loud < -7.0 && loud > -10.0 && std::abs (quiet) < 0.5 && std::abs (low) < 0.5 && std::abs (told - loud) < 1.0,
                   "mixeq: a dynamic band (B3, Range -9, Thresh -30) cuts a loud note in its band " + num (-loud) + " dB, a quiet one " + num (quiet, 2)
                   + " dB, and leaves a loud note two octaves under alone (" + num (low, 2) + " dB); it says how far it moved (" + num (told) + " dB)");

            fx->setParam ("b3rng", 6.0f);
            const double lift = gainAt (*fx, 2500.0, 0.3), stays = gainAt (*fx, 2500.0, 0.002);
            check (lift > 4.5 && lift < 6.5 && std::abs (stays) < 0.5,
                   "mixeq: a positive Range lifts the band only while it is loud (" + num (lift) + " dB loud, " + num (stays, 2) + " dB quiet)");

            fx->setParam ("b3rng", 0.0f);
            const double back = gainAt (*fx, 2500.0, 0.3);
            check (std::abs (back) < 0.05 && (eq == nullptr || eq->dynamicDb (2) == 0.0f),
                   "mixeq: Range back at 0 is the plain band again (" + num (back, 2) + " dB on the loud note)");
            fx->setParam ("b3f", 2500.0f);
            fx->setParam ("b3thr", -24.0f);
        }

        // ---- a band as a notch (Tom, 7 Dec 2026: the notch filters left the screens, the EQ does their job) ----
        {
            fx->setParam ("b5f", 1000.0f);
            fx->setParam ("b5g", -15.0f);
            fx->setParam ("b5q", 10.0f);
            const double at = gainAt (*fx, 1000.0), below = gainAt (*fx, 500.0), above = gainAt (*fx, 2000.0);
            check (at < -13.0 && std::abs (below) < 1.0 && std::abs (above) < 1.0,
                   "mixeq: Band 5 with its Q fully up is a notch: 1 kHz down " + num (-at) + " dB and under 1 dB an octave either side (" + num (below) + ", " + num (above) + ")");
            fx->setParam ("b5g", 0.0f);
            const double flatAgain = std::max ({ std::abs (gainAt (*fx, 1000.0)), std::abs (gainAt (*fx, 500.0)), std::abs (gainAt (*fx, 4000.0)) });
            check (flatAgain < 0.05, "mixeq: Bands 5 and 6 at 0 dB change nothing, so every EQ saved before them sounds as it did (within " + num (flatAgain, 2) + " dB)");
            fx->setParam ("b5q", 1.0f);
            fx->setParam ("b5f", 500.0f);
        }

        // ---- a band at 0 dB is left out of the work, and not one sample changes (28 Dec 2026) ----
        {
            std::mt19937 rng (2812);
            std::uniform_real_distribution<float> hiss (-0.5f, 0.5f);
            std::vector<float> x ((size_t) rate);
            for (auto& v : x) v = hiss (rng);

            // The filter itself: a bell or a shelf at 0 dB, its memory full of old sound, gives back every sample to the last bit.
            int wrong = 0, notResting = 0, restingWithGain = 0;
            for (int kind = 0; kind < 3; ++kind)
            {
                MixSvf f;
                const auto set = [&] (double db)
                {
                    if (kind == 0)      f.bell (rate, 700.0, 2.0, db);
                    else if (kind == 1) f.lowShelf (rate, 120.0, db);
                    else                f.highShelf (rate, 6000.0, db);
                };
                set (9.0);
                for (size_t i = 0; i < 4800; ++i) f.run (x[i], 0);         // old sound in its memory
                restingWithGain += f.passes() ? 1 : 0;
                set (0.01);
                restingWithGain += f.passes() ? 1 : 0;
                set (0.0);
                notResting += f.passes() ? 0 : 1;
                for (size_t i = 4800; i < 9600; ++i)
                    wrong += f.run (x[i], 0) == x[i] ? 0 : 1;
            }
            check (wrong == 0 && notResting == 0 && restingWithGain == 0,
                   "mixeq: a bell, a low shelf and a high shelf at 0 dB each give back every sample exactly as it came, even with old sound in their memory, and one with any Gain at all does not count as flat ("
                     + std::to_string (wrong) + " samples changed)");

            // The whole EQ with three of its eight bands in use against the same ten filters run one after another, none left out.
            auto part = makeEffect ("mixeq");
            part->prepare (rate, 64);
            const float freqs[6] { 180.0f, 450.0f, 900.0f, 2200.0f, 5000.0f, 9000.0f }, gains[6] { 4.0f, 0.0f, -6.0f, 0.0f, 0.0f, 0.0f };
            part->setParam ("lowcut", 120.0f);
            part->setParam ("highcut", 12000.0f);
            part->setParam ("lsf", 100.0f);
            part->setParam ("lsg", 0.0f);
            part->setParam ("hsf", 8000.0f);
            part->setParam ("hsg", 3.0f);
            for (int b = 0; b < 6; ++b)
            {
                const std::string id = "b" + std::to_string (b + 1);
                part->setParam (id + "f", freqs[b]);
                part->setParam (id + "g", gains[b]);
                part->setParam (id + "q", 1.5f);
            }
            part->reset();
            const auto got = run (*part, x);

            MixSvf lowCut, lowShelf, highShelf, highCut, bells[6];
            lowCut.highPass (rate, 120.0, 0.7071);
            lowShelf.lowShelf (rate, 100.0, 0.0);
            for (int b = 0; b < 6; ++b)
                bells[b].bell (rate, freqs[b], 1.5, gains[b]);
            highShelf.highShelf (rate, 8000.0, 3.0);
            highCut.lowPass (rate, 12000.0, 0.7071);

            size_t apart = 0;
            for (size_t i = 0; i < got.size(); ++i)
            {
                float v = lowShelf.run (lowCut.run (x[i], 0), 0);
                for (auto& b : bells)
                    v = b.run (v, 0);
                v = highCut.run (highShelf.run (v, 0), 0);
                apart += v == got[i] ? 0 : 1;
            }
            check (apart == 0 && got.size() == x.size() && rms (got) > 0.01,
                   "mixeq: with five of its eight bands at 0 dB and left out of the work, the EQ gives to the last sample what all ten of its filters give run one after another ("
                     + std::to_string (apart) + " samples apart)");
        }

        // Two channels are filtered apart from each other.
        fx->setParam ("lsg", 0.0f);
        fx->setParam ("hsg", 0.0f);
        fx->setParam ("b1g", 9.0f);
        fx->reset();
        auto left = sine (250.0, 0.4, 0.1, rate);
        std::vector<float> right (left.size(), 0.0f);
        for (size_t i = 0; i + 64 <= left.size(); i += 64)
        {
            float* both[2] { left.data() + i, right.data() + i };
            fx->process (both, 2, 64);
        }
        check (rms (right) == 0.0 && rms (left, from) > 0.15, "mixeq: on two channels, a silent side stays silent while the other is boosted");
    }

    // ---- the compressor ----
    {
        auto fx = makeEffect ("mixcomp");
        fx->prepare (rate, 64);
        fx->setParam ("auto", 0.0f);            // Manual: the compressor every build before 28 Dec 2026 had
        fx->setParam ("threshold", -20.0f);
        fx->setParam ("ratio", 4.0f);
        fx->setParam ("knee", 0.0f);

        const auto levelDb = [&] (double inDb)
        {
            fx->reset();
            const auto x = sine (196.0, 1.0, std::pow (10.0, inDb / 20.0), rate);
            return 20.0 * std::log10 (std::max (rms (run (*fx, x), (size_t) (0.5 * rate)), 1.0e-12)) - 20.0 * std::log10 (rms (x, (size_t) (0.5 * rate)));
        };

        const double quiet = levelDb (-40.0);
        check (std::abs (quiet) < 0.1 && fx->meterValue() > -0.1f, "mixcomp: a note under the threshold passes untouched (" + num (quiet, 2) + " dB)");

        const double a = levelDb (-10.0), b = levelDb (0.0);
        const double growth = 10.0 + b - a;
        check (std::abs (growth - 2.5) < 0.6 && fx->meterValue() < -12.0f,
               "mixcomp: at ratio 4, 10 dB more in gives 2.5 dB more out (" + num (growth) + " dB; the meter shows " + num (fx->meterValue()) + " dB)");

        fx->setParam ("makeup", 6.0f);
        const double made = levelDb (-40.0);
        check (std::abs (made - 6.0) < 0.1, "mixcomp: make-up gain of 6 dB lifts a quiet note by " + num (made) + " dB");
        fx->setParam ("makeup", 0.0f);

        fx->setParam ("ratio", 1.0f);
        const double one = levelDb (0.0);
        check (std::abs (one) < 0.1, "mixcomp: at ratio 1 nothing is turned down (" + num (one, 2) + " dB)");

        // Two channels are turned down together: a loud left side turns a quiet right side down too.
        fx->setParam ("ratio", 4.0f);
        fx->reset();
        auto left = sine (196.0, 0.6, 0.8, rate);
        auto right = sine (330.0, 0.6, 0.01, rate);
        const double before = rms (right, from);
        for (size_t i = 0; i + 64 <= left.size(); i += 64)
        {
            float* both[2] { left.data() + i, right.data() + i };
            fx->process (both, 2, 64);
        }
        const double linked = 20.0 * std::log10 (rms (right, from) / before);
        check (linked < -6.0, "mixcomp: on two channels both sides are turned down together (the quiet side fell " + num (-linked) + " dB)");
    }

    // ---- the compressor, Manual: the compressor of before, to the last sample ----
    {
        // The compressor as every build before 28 Dec 2026 had it, written out again here. Older acts read
        // as Manual, so this is what keeps every mix Tom has saved sounding as it did.
        const auto before = [] (std::vector<float> x, double threshold, double ratio, double attackMs, double releaseMs, double knee, double makeup)
        {
            const auto coeff = [] (double seconds) { return 1.0 - std::exp (-1.0 / std::max (1.0, seconds * rate)); };
            const double slope = 1.0 - 1.0 / std::max (1.0, ratio);
            const double attackC = coeff (attackMs * 0.001), releaseC = coeff (releaseMs * 0.001), ripple = coeff (0.002);
            double env = 0.0, gr = 0.0;

            for (auto& v : x)
            {
                const double level = std::abs (v);
                env = level > env ? level : env + ripple * (level - env);
                const double levelDb = env > 1.0e-9 ? 20.0 * std::log10 (env) : -180.0;
                const double over = levelDb - threshold;
                double target = 0.0;
                if (knee <= 0.01 || over >= knee * 0.5)     target = std::max (0.0, over) * slope;
                else if (over > -knee * 0.5)                target = slope * (over + knee * 0.5) * (over + knee * 0.5) / (2.0 * knee);
                gr += (target > gr ? attackC : releaseC) * (target - gr);
                if (gr < 1.0e-9) gr = 0.0;
                v *= dbToGain ((float) (makeup - gr));
            }

            return x;
        };

        // A note that swells and dies away three times, with hiss: over the knee, through it and under it.
        std::vector<float> x ((size_t) (1.5 * rate));
        std::mt19937 dice (2812);
        std::uniform_real_distribution<float> hiss (-0.01f, 0.01f);
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / rate;
            x[i] = (float) (0.7 * std::pow (std::sin (3.14159265358979 * std::fmod (t, 0.5) / 0.5), 4.0) * std::sin (6.283185307179586 * 147.0 * t)) + hiss (dice);
        }

        double worst = 0.0;
        for (const auto& set : { std::array<float, 6> { -24.0f, 4.0f, 5.0f, 120.0f, 6.0f, 3.0f }, std::array<float, 6> { -18.0f, 3.0f, 10.0f, 150.0f, 6.0f, 0.0f },
                                 std::array<float, 6> { -30.0f, 8.0f, 1.0f, 50.0f, 0.0f, 0.0f }, std::array<float, 6> { -26.0f, 20.0f, 0.5f, 80.0f, 3.0f, 6.0f } })
        {
            auto fx = makeEffect ("mixcomp");
            fx->prepare (rate, 64);
            fx->setParam ("auto", 0.0f);
            fx->setParam ("threshold", set[0]);
            fx->setParam ("ratio", set[1]);
            fx->setParam ("attack", set[2]);
            fx->setParam ("release", set[3]);
            fx->setParam ("knee", set[4]);
            fx->setParam ("makeup", set[5]);
            fx->reset();
            const auto now = run (*fx, x);
            const auto then = before (x, set[0], set[1], set[2], set[3], set[4], set[5]);
            for (size_t i = 0; i < x.size(); ++i)
                worst = std::max (worst, (double) std::abs (now[i] - then[i]));
        }
        check (worst == 0.0, "mixcomp: with Auto off (Manual) it is the compressor of every build before, to the last sample, at four settings, 20 to 1 among them (furthest apart " + num (worst, 9) + ")");
    }

    // ---- the compressor, Auto: the original VCA unit, from its specification ----
    {
        auto fx = makeEffect ("mixcomp");
        fx->prepare (rate, 64);
        fx->setParam ("threshold", -20.0f);
        fx->setParam ("ratio", 4.0f);
        fx->setParam ("knee", 0.0f);
        const bool startsAuto = fx->getParam (fx->paramIndex ("auto")) >= 0.5f;

        const auto levelDb = [&] (double rmsDb, double hz = 1000.0)
        {
            fx->reset();
            const auto x = sine (hz, 1.0, std::sqrt (2.0) * std::pow (10.0, rmsDb / 20.0), rate);
            return 20.0 * std::log10 (std::max (rms (run (*fx, x), (size_t) (0.5 * rate)), 1.0e-12)) - 20.0 * std::log10 (rms (x, (size_t) (0.5 * rate)));
        };

        // Its detector reads the true RMS level: a note whose RMS level is just under the threshold is left
        // alone (its peaks are 3 dB over), and one 10 dB over is turned down by three quarters of that.
        const double under = levelDb (-20.5), over = levelDb (-10.0);
        check (startsAuto && std::abs (under) < 0.05 && std::abs (over + 7.5) < 0.3,
               "mixcomp: it starts on Auto, the original's own detector: the threshold is the note's true RMS level (half a dB under it: " + num (under, 2)
                   + " dB; 10 dB over at 4 to 1: " + num (over, 2) + " dB, 7.5 by the sums) with a hard knee");

        // Compression fully up is infinity to 1: the output stays where it is whatever comes in.
        fx->setParam ("ratio", 21.0f);
        const double flatA = levelDb (-10.0), flatB = levelDb (0.0 - 3.1);
        const double growth = 6.9 + flatB - flatA;
        check (std::abs (growth) < 0.15, "mixcomp: Compression fully up is infinity to 1: 6.9 dB more in gives " + num (growth, 2) + " dB more out");

        // Release: 120 dB a second, whatever came before. A loud note (30 dB over) stops and a quiet one,
        // under the threshold, carries on: how far it is turned down is read 50 and 150 ms later.
        fx->setParam ("threshold", -40.0f);
        const auto fallAfter = [&] (double loudRmsDb, double seconds, double hz)
        {
            fx->reset();
            auto x = sine (hz, 1.0, std::sqrt (2.0) * std::pow (10.0, loudRmsDb / 20.0), rate);
            const auto quiet = sine (hz, 1.0, std::sqrt (2.0) * std::pow (10.0, -52.0 / 20.0), rate);
            const size_t stop = (size_t) (0.5 * rate);
            for (size_t i = stop; i < x.size(); ++i)
                x[i] = quiet[i];
            const auto y = run (*fx, x);
            const size_t at = stop + (size_t) (seconds * rate), half = (size_t) (0.002 * rate);
            double in = 0.0, out = 0.0;
            for (size_t i = at - half; i < at + half; ++i)
            {
                in += (double) x[i] * x[i];
                out += (double) y[i] * y[i];
            }
            return -10.0 * std::log10 (std::max (out, 1.0e-30) / in);
        };
        const double at50 = fallAfter (-10.0, 0.05, 1000.0), at150 = fallAfter (-10.0, 0.15, 1000.0);
        const double perSecond = (at50 - at150) / 0.1;
        check (std::abs (perSecond - 120.0) < 4.0 && std::abs (at50 - 24.0) < 1.0,
               "mixcomp: Auto lets go at the original's 120 dB a second (" + num (perSecond) + " dB a second; 30 dB of reduction is " + num (at50) + " dB 50 ms after the note stops)");

        // Attack: the manual gives 15 ms for 10 dB over the threshold, 5 ms for 20 dB and 3 ms for 30 dB.
        // Those are one RMS detector seen three ways: at each of those times the reduction is over half-way there.
        const auto riseAt = [&] (double overDb, double seconds)
        {
            fx->reset();
            auto x = sine (4000.0, 0.5, std::sqrt (2.0) * std::pow (10.0, (-40.0 + overDb) / 20.0), rate);
            const size_t start = (size_t) (0.1 * rate);
            for (size_t i = 0; i < start; ++i)
                x[i] = 0.0f;
            const auto y = run (*fx, x);
            const size_t at = start + (size_t) (seconds * rate), half = (size_t) (0.0005 * rate);
            double in = 0.0, out = 0.0;
            for (size_t i = at - half; i < at + half; ++i)
            {
                in += (double) x[i] * x[i];
                out += (double) y[i] * y[i];
            }
            return -10.0 * std::log10 (std::max (out, 1.0e-30) / in) / overDb;
        };
        const double a10 = riseAt (10.0, 0.015), a20 = riseAt (20.0, 0.005), a30 = riseAt (30.0, 0.003);
        check (a10 > 0.48 && a10 < 0.68 && a20 > 0.48 && a20 < 0.68 && a30 > 0.48 && a30 < 0.68,
               "mixcomp: Auto's attack is the original's, quicker the harder it is hit: 15 ms after a note 10 dB over the threshold, 5 ms after one 20 dB over and 3 ms after one 30 dB over, "
                   "the reduction is " + num (100.0 * a10, 0) + ", " + num (100.0 * a20, 0) + " and " + num (100.0 * a30, 0) + "% of the way there");

        // The Attack, Release and Knee of Manual are not this unit's: on Auto the first two do nothing.
        fx->setParam ("threshold", -24.0f);
        fx->setParam ("ratio", 4.0f);
        fx->reset();
        std::vector<float> x ((size_t) (0.8 * rate));
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / rate;
            x[i] = (float) (0.6 * std::pow (std::sin (3.14159265358979 * std::fmod (t, 0.4) / 0.4), 4.0) * std::sin (6.283185307179586 * 196.0 * t));
        }
        const auto usual = run (*fx, x);
        fx->setParam ("attack", 0.1f);
        fx->setParam ("release", 1000.0f);
        fx->reset();
        const auto moved = run (*fx, x);
        double apart = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
            apart = std::max (apart, (double) std::abs (usual[i] - moved[i]));
        check (apart == 0.0, "mixcomp: on Auto the Attack and Release knobs change nothing, to the last sample (they are Manual's)");

        // Its colour: a trace of second harmonic from the VCA, and at infinity to 1 a little third harmonic
        // on low notes from the detector's own ripple (the original: 0.075% second, 0.5% third typical).
        fx->setParam ("threshold", -30.0f);
        fx->setParam ("ratio", 21.0f);
        fx->setParam ("makeup", 15.0f);
        const auto harmonic = [&] (double hz, int which)
        {
            fx->reset();
            const auto y = run (*fx, sine (hz, 1.0, 0.25, rate));
            return 100.0 * strength (y, (size_t) (0.5 * rate), hz * which, rate) / strength (y, (size_t) (0.5 * rate), hz, rate);
        };
        const double second = harmonic (1000.0, 2), thirdLow = harmonic (110.0, 3), thirdHigh = harmonic (1000.0, 3);
        check (second > 0.03 && second < 0.2 && thirdLow > 0.15 && thirdLow < 1.2 && thirdHigh < 0.1,
               "mixcomp: Auto has the original's colour at infinity to 1: " + num (second, 3) + "% second harmonic on a 1 kHz note at about -15 dB, " + num (thirdLow, 2)
                   + "% third harmonic on a 110 Hz note and " + num (thirdHigh, 3) + "% on the 1 kHz note");

        // With a key the mixer reads its gain from a row of ones: nothing but the gain may come out.
        auto keyed = makeEffect ("mixcomp");
        keyed->prepare (rate, 64);
        keyed->setParam ("threshold", -30.0f);
        keyed->setParam ("ratio", 8.0f);
        keyed->reset();
        auto* comp = dynamic_cast<MixComp*> (keyed.get());
        const auto silentKey = std::vector<float> ((size_t) (0.3 * rate), 0.0f);
        const auto loudKey = sine (220.0, 0.3, 0.3, rate);
        const auto gainUnder = [&] (const std::vector<float>& k)
        {
            std::vector<float> ones (k.size(), 1.0f);
            keyed->reset();
            for (size_t i = 0; i + 64 <= ones.size(); i += 64)
            {
                comp->setKey (k.data() + i);
                float* one[1] { ones.data() + i };
                keyed->process (one, 1, 64);
            }
            comp->setKey (nullptr);
            return ones;
        };
        const auto rest = gainUnder (silentKey), duck = gainUnder (loudKey);
        const bool onesStay = std::all_of (rest.begin(), rest.end(), [] (float v) { return v == 1.0f; });
        const size_t late = (size_t) (0.2 * rate);
        const float top = *std::max_element (duck.begin() + (std::ptrdiff_t) late, duck.begin() + (std::ptrdiff_t) (duck.size() / 64 * 64));
        const float bottom = *std::min_element (duck.begin() + (std::ptrdiff_t) late, duck.begin() + (std::ptrdiff_t) (duck.size() / 64 * 64));
        check (comp != nullptr && onesStay && top < 0.25f && bottom > 0.1f,
               "mixcomp: with a key, on Auto, what comes out is the gain and nothing else: a silent key leaves a row of ones exactly as it was, a loud one holds it between "
                   + num (bottom, 3) + " and " + num (top, 3) + " (no colour is added to a gain)");
    }

    // ---- the compressor and a stereo part carried beside the sound (Effect::SideRule, 28 Dec 2026) ----
    // The standard checks try this on the compressor as it starts, which is on Auto. Manual has its own road, so it is
    // tried here: the compressor hears the sound alone, and the stereo part beside it changes no sample of the sound.
    {
        const size_t len = (size_t) rate;
        std::vector<float> x (len), sd (len);
        for (size_t i = 0; i < len; ++i)
        {
            const double t = (double) i / rate;
            const double pluck = 0.25 + 0.75 * std::exp (-3.0 * std::fmod (t, 0.5));
            x[i] = (float) (0.5 * pluck * std::sin (6.283185307179586 * 220.0 * t));
            sd[i] = (float) (0.4 * pluck * std::sin (6.283185307179586 * 331.0 * t + 0.7));      // loud, so a compressor that heard it would show
        }

        bool same = true;
        double sideDb = 0.0, soundDb = 0.0;
        for (const float automatic : { 0.0f, 1.0f })
        {
            auto alone = makeEffect ("mixcomp"), beside = makeEffect ("mixcomp");
            for (auto* fx : { alone.get(), beside.get() })
            {
                fx->prepare (rate, 64);
                fx->setParam ("auto", automatic);
                fx->setParam ("threshold", -30.0f);
                fx->setParam ("ratio", 4.0f);
                fx->reset();
            }
            const auto plain = run (*alone, x);
            auto sound = x, side = sd;
            for (size_t i = 0; i < len; i += 64)
                beside->processCarrying (sound.data() + i, side.data() + i, (int) std::min<size_t> (64, len - i));
            same = same && plain == sound;
            if (automatic < 0.5f)
            {
                soundDb = gainToDb ((float) (rms (plain, len / 4) / rms (x, len / 4)));
                sideDb = gainToDb ((float) (rms (side, len / 4) / rms (sd, len / 4)));
            }
        }
        check (same && std::abs (sideDb - soundDb) < 1.5,
               "mixcomp: on Manual and on Auto a stereo part carried beside the sound is not listened to (the sound is the same to the last sample) and is turned down as the sound is (Manual: sound "
                   + num (soundDb, 2) + " dB, stereo part " + num (sideDb, 2) + " dB)");
    }

    // ---- the notches ----
    {
        auto fx = makeEffect ("notches");
        fx->prepare (rate, 64);
        double flat = 0.0;
        for (double hz : { 125.0, 1000.0, 4000.0 })
            flat = std::max (flat, std::abs (gainAt (*fx, hz)));
        check (flat < 0.05, "notches: every notch at 0 dB changes nothing (within " + num (flat, 2) + " dB)");

        // With no cut the notches are left out of the work (28 Dec 2026) and the sound passes to the last bit.
        {
            fx->reset();
            const auto x = sine (330.0, 0.3, 0.2, rate);
            check (run (*fx, x) == x, "notches: with every notch at 0 dB the sound passes exactly as it was, to the last sample");
        }

        fx->setParam ("n4f", 1000.0f);
        fx->setParam ("n4g", -12.0f);
        const double at = gainAt (*fx, 1000.0), below = gainAt (*fx, 500.0), above = gainAt (*fx, 2000.0);
        check (std::abs (at + 12.0) < 0.6 && below > -1.0 && above > -1.0,
               "notches: a 12 dB notch at 1 kHz takes " + num (-at) + " dB out there and under 1 dB an octave either side (" + num (below) + ", " + num (above) + ")");

        fx->setParam ("n1f", 180.0f);
        fx->setParam ("n1g", -24.0f);
        const double boom = gainAt (*fx, 180.0);
        check (boom < -22.0 && std::abs (gainAt (*fx, 1000.0) + 12.0) < 0.8, "notches: two notches work side by side (180 Hz down " + num (-boom) + " dB)");
    }

    // ---- the limiter ----
    {
        auto fx = makeEffect ("limiter");
        fx->prepare (rate, 64);
        fx->setParam ("ceiling", -6.0f);
        fx->reset();
        const float ceiling = dbToGain (-6.0f);

        std::mt19937 random (5);
        std::uniform_real_distribution<float> u (-2.0f, 2.0f);
        std::vector<float> loud ((size_t) rate);
        for (auto& v : loud) v = u (random);
        float top = 0.0f;
        for (auto v : run (*fx, loud))
            top = std::max (top, std::abs (v));
        check (top <= ceiling * 1.0001f, "limiter: noise at twice full level never gets past a -6 dB ceiling (loudest sample " + num (gainToDb (top), 2) + " dB)");

        fx->reset();
        const auto quiet = sine (440.0, 0.3, 0.2, rate);
        const auto out = run (*fx, quiet);
        double diff = 0.0;
        for (size_t i = 0; i < out.size(); ++i)
            diff = std::max (diff, (double) std::abs (out[i] - quiet[i]));
        check (diff < 1.0e-6 && fx->meterValue() > -0.01f, "limiter: a note under the ceiling passes exactly as it was");

        // A drum hit over the ceiling is held to it, then the limiter lets go within the release time.
        fx->setParam ("release", 100.0f);
        fx->reset();
        run (*fx, sine (100.0, 0.05, 1.0, rate));
        const float during = fx->meterValue();
        run (*fx, std::vector<float> ((size_t) (0.5 * rate), 0.0f));
        const auto after = run (*fx, quiet);
        double late = 0.0;
        for (size_t i = 0; i < after.size(); ++i)
            late = std::max (late, (double) std::abs (after[i] - quiet[i]));
        check (during < -5.0f && late < 0.002, "limiter: it turns a full-level hit down (" + num (during) + " dB) and has let go half a second later");

        check (fx->latencySamples() == 0, "limiter: adds no delay");
    }

    // ---- the line delay ----
    {
        auto fx = makeEffect ("linedelay");
        fx->prepare (rate, 64);
        const auto x = sine (440.0, 0.2, 0.3, rate);
        check (run (*fx, x) == x, "linedelay: at 0 ms the sound passes exactly as it was");

        fx->setParam ("ms", 100.0f);
        fx->reset();
        std::vector<float> click ((size_t) (0.3 * rate), 0.0f);
        click[100] = 1.0f;
        const auto out = run (*fx, click);
        size_t at = 0;
        for (size_t i = 0; i < out.size(); ++i)
            if (std::abs (out[i]) > std::abs (out[at]))
                at = i;
        check (at == 100 + 9600 && out[at] == 1.0f && fx->latencySamples() == 9600,
               "linedelay: at 100 ms a click comes out exactly 9600 samples later (it took " + std::to_string ((long) at - 100) + ")");
    }

    // ---- the wet filter ----
    {
        auto fx = makeEffect ("wetfilter");
        fx->prepare (rate, 64);
        double flat = 0.0;
        for (double hz : { 60.0, 1000.0, 12000.0 })
            flat = std::max (flat, std::abs (gainAt (*fx, hz)));
        check (flat < 0.3, "wetfilter: with both cuts at their ends it changes nothing (within " + num (flat, 2) + " dB from 60 Hz to 12 kHz)");

        fx->setParam ("lowcut", 300.0f);
        fx->setParam ("highcut", 4000.0f);
        const double low = gainAt (*fx, 75.0), mid = gainAt (*fx, 1100.0), high = gainAt (*fx, 16000.0);
        check (low < -18.0 && high < -18.0 && std::abs (mid) < 1.0,
               "wetfilter: Low cut 300 Hz and High cut 4 kHz take 75 Hz down " + num (-low) + " dB and 16 kHz down " + num (-high) + " dB, and leave 1.1 kHz alone (" + num (mid) + ")");
    }
}

} // namespace gigrig::fx
