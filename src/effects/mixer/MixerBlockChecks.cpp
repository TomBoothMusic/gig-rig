#include "MixerBlocks.h"
#include "EqCurveMath.h"

#include "../EffectChecks.h"

#include <algorithm>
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
