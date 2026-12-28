#include "ConsoleEq.h"

#include "../circuit/EqCheckTools.h"

// The console channel equaliser's own checks: flat is flat, the sound against the circuit's true curves at both
// sample rates, knobs that read true dB, the bell that narrows as it is turned up, the steep high-pass filter, the
// Off places, EQL and the phase key, the amplifiers' figures, the red knob with and without Auto, and a switch
// turned with no click. 28 Dec 2026.

namespace gigrig::fx
{

using namespace test;
using namespace eqcheck;

namespace
{
    const char* const id = "consoleeq";

    Settings settingsFor (const ConsoleEq::Knobs& k)
    {
        return { { "high", (float) k.high }, { "mid", (float) k.mid }, { "low", (float) k.low },
                 { "midfreq", (float) k.midPlace }, { "lowfreq", (float) k.lowPlace }, { "hpf", (float) k.cutPlace } };
    }

    double heardDb (const ConsoleEq::Knobs& k, double hz, double rate)
    {
        return gainDb (id, settingsFor (k), hz, rate) - gainDb (id, {}, hz, rate);
    }

    double worst (const ConsoleEq::Knobs& k, const std::vector<double>& hz, double rate)
    {
        double w = 0.0;
        for (double f : hz)
            w = std::max (w, std::abs (heardDb (k, f, rate) - ConsoleEq::circuitDb (k, f)));
        return w;
    }
}

void consoleEqChecks (const Check& check)
{
    const double rate = 96000.0;

    // 1. Flat.
    {
        double worstIn = 0.0, worstFlat = 0.0;
        for (double f : { 20.0, 40.0, 100.0, 1000.0, 10000.0, 20000.0 })
        {
            const double in = gainDb (id, {}, f, rate), out = gainDb (id, { { "eql", 0.0f } }, f, rate);
            worstIn = std::max (worstIn, std::abs (in - out));
            worstFlat = std::max (worstFlat, std::abs (in));
        }
        check (worstIn < 0.02, "consoleeq: every knob at its middle is the equaliser switched out (EQL), to " + num (worstIn, 3) + " dB");
        check (worstFlat < 1.0, "consoleeq: set flat it is within 1 dB from 20 Hz to 20 kHz (the transformers take " + num (worstFlat, 2) + " dB at the very bottom)");
    }

    // 2. The sound is the circuit, at 96 kHz.
    {
        double wHigh = 0.0;
        for (double v : { 16.0, 8.0, -8.0, -16.0 })
        {
            ConsoleEq::Knobs k;
            k.high = v;
            wHigh = std::max (wHigh, worst (k, { 300.0, 1000.0, 5000.0, 12000.0, 16000.0 }, rate));
        }
        check (wHigh < 0.5, "consoleeq: HIGH follows the circuit, boost and cut, to " + num (wHigh, 2) + " dB");

        double wLow = 0.0;
        for (int place = 1; place <= ConsoleEq::numLow; ++place)
            for (double v : { 16.0, -16.0, 7.0 })
            {
                ConsoleEq::Knobs k;
                k.lowPlace = place; k.low = v;
                wLow = std::max (wLow, worst (k, { 20.0, 60.0, 110.0, 220.0, 500.0, 2000.0 }, rate));
            }
        check (wLow < 0.3, "consoleeq: LOW follows the circuit on all four places, to " + num (wLow, 2) + " dB");

        double wMid = 0.0;
        for (int place = 1; place <= ConsoleEq::numMid; ++place)
            for (double v : { 18.0, -18.0, 6.0 })
            {
                ConsoleEq::Knobs k;
                k.midPlace = place; k.mid = v;
                const double f = ConsoleEq::midHz (place);
                wMid = std::max (wMid, worst (k, { f / 2.0, f, std::min (20000.0, f * 2.0) }, rate));
            }
        check (wMid < 0.5, "consoleeq: MID follows the circuit on all six places, to " + num (wMid, 2) + " dB");

        double wCut = 0.0;
        for (int place = 1; place <= ConsoleEq::numCut; ++place)
        {
            ConsoleEq::Knobs k;
            k.cutPlace = place;
            const double f = ConsoleEq::cutHz (place);
            wCut = std::max (wCut, worst (k, { f / 2.0, f, f * 2.0, f * 8.0 }, rate));
        }
        check (wCut < 0.3, "consoleeq: the high-pass filter follows the circuit on all four places, to " + num (wCut, 2) + " dB");

        ConsoleEq::Knobs all;
        all.high = 9.0; all.mid = -7.0; all.midPlace = 4; all.low = 11.0; all.lowPlace = 2; all.cutPlace = 1;
        const double wAll = worst (all, { 30.0, 60.0, 200.0, 1000.0, 3200.0, 10000.0, 16000.0 }, rate);
        check (wAll < 0.5, "consoleeq: every knob turned at once still follows the circuit, to " + num (wAll, 2) + " dB");
    }

    // 3. At 48 kHz the bell is still on its number.
    {
        double w = 0.0;
        for (int place = 1; place <= ConsoleEq::numMid; ++place)
        {
            ConsoleEq::Knobs k;
            k.midPlace = place; k.mid = 18.0;
            const double f = ConsoleEq::midHz (place);
            w = std::max (w, std::abs (heardDb (k, f, 48000.0) - ConsoleEq::circuitDb (k, f)));
        }
        check (w < 0.6, "consoleeq: at 48 kHz the MID bell is still on its number at full height, to " + num (w, 2) + " dB");
        ConsoleEq::Knobs k;
        k.high = 16.0;
        const double shelf = std::abs (heardDb (k, 10000.0, 48000.0) - ConsoleEq::circuitDb (k, 10000.0));
        check (shelf < 1.0, "consoleeq: at 48 kHz HIGH is within " + num (shelf, 2) + " dB of the circuit at 10 kHz");
    }

    // 4. The knobs read true dB.
    {
        double w = 0.0;
        for (double v : { 4.0, 8.0, 12.0, 16.0, -8.0, -16.0 })
        {
            ConsoleEq::Knobs k;
            k.high = v;
            w = std::max (w, std::abs (ConsoleEq::circuitDb (k, 12000.0) - v));
        }
        for (double v : { 3.0, 9.0, 13.0, 18.0, -9.0, -18.0 })
            for (int place : { 1, 3, 6 })
            {
                ConsoleEq::Knobs k;
                k.midPlace = place; k.mid = v;
                double top = 0.0;
                const double f = ConsoleEq::midHz (place);
                for (double m = 0.94; m <= 1.061; m += 0.01)
                {
                    const double g = ConsoleEq::circuitDb (k, f * m);
                    if (std::abs (g) > std::abs (top)) top = g;
                }
                w = std::max (w, std::abs (top - v));
            }
        check (w < 0.35, "consoleeq: HIGH's figure is the dB at 12 kHz and MID's the dB at the top of its bell, to " + num (w, 2) + " dB");

        ConsoleEq::Knobs k;
        k.lowPlace = 1; k.low = 16.0;
        const double deep = ConsoleEq::circuitDb (k, 20.0);
        k.lowPlace = 4;
        const double shallow = ConsoleEq::circuitDb (k, 20.0);
        check (deep > 20.0 && deep < 22.5 && shallow > 17.5 && shallow < 19.5,
               "consoleeq: LOW at full gives " + num (deep) + " dB at 20 Hz on 35 and " + num (shallow) + " dB on 220 (measured on a copy of the unit: 21 and 18.3)");
    }

    // 5. The unit's own character: the bell narrows as it is turned up; a shelf dips just beyond itself.
    {
        ConsoleEq::Knobs little, lots;
        little.mid = 6.0; lots.mid = 18.0;
        const double f = 1600.0;
        const double littleSide = heardDb (little, 2400.0, rate) / heardDb (little, f, rate);
        const double lotsSide = heardDb (lots, 2400.0, rate) / heardDb (lots, f, rate);
        check (lotsSide < littleSide - 0.08, "consoleeq: the MID bell narrows as it is turned up (half an octave out it keeps "
                   + num (100.0 * littleSide, 0) + "% of its dB at 6 and " + num (100.0 * lotsSide, 0) + "% at 18)");
        ConsoleEq::Knobs shelf;
        shelf.high = 16.0;
        const double dip = heardDb (shelf, 350.0, rate);
        check (dip < -0.5 && dip > -2.5, "consoleeq: HIGH turned right up dips the low middle a little (" + num (dip, 2) + " dB at 350 Hz), as the unit does");
    }

    // 6. The high-pass filter is steep: 18 dB an octave.
    {
        ConsoleEq::Knobs k;
        k.cutPlace = 2;
        const double at80 = heardDb (k, 80.0, rate), at40 = heardDb (k, 40.0, rate), at20 = heardDb (k, 20.0, rate);
        check (std::abs (at80 + 1.0) < 1.0 && at20 - at40 < -14.0 && at20 - at40 > -20.0,
               "consoleeq: the 80 Hz filter is " + num (-at80) + " dB down at 80 Hz, " + num (-at40) + " at 40 and " + num (-at20) + " at 20");
    }

    // 7. The Off places, and the phase key.
    {
        const Settings offs { { "mid", 18.0f }, { "midfreq", 0.0f }, { "low", -16.0f }, { "lowfreq", 0.0f } };
        double w = 0.0;
        for (double f : { 40.0, 110.0, 1600.0, 8000.0 })
            w = std::max (w, std::abs (gainDb (id, offs, f, rate) - gainDb (id, {}, f, rate)));
        check (w < 0.02, "consoleeq: a band whose switch is at Off does nothing, wherever its knob is");

        auto plain = made (id, { { "high", 6.0f } }, rate), turned = made (id, { { "high", 6.0f }, { "phase", 1.0f } }, rate);
        const auto x = sine (440.0, 0.2, 0.1, rate);
        const auto a = run (*plain, x), b = run (*turned, x);
        float diff = 0.0f;
        for (size_t i = 0; i < a.size(); ++i) diff = std::max (diff, std::abs (a[i] + b[i]));
        check (diff < 1.0e-6f, "consoleeq: the phase key turns the sound over and changes nothing else");
    }

    // 8. The amplifiers and transformers.
    {
        const auto at20 = distortion (id, {}, 1000.0, 0.63, rate);
        check (at20.total > 0.01 && at20.total < 0.12, "consoleeq: at +20 dBu and 1 kHz it adds " + num (at20.total, 3) + "% distortion (the unit: not more than 0.07%)");
        const auto low = distortion (id, {}, 30.0, 0.63, rate);
        const auto at50 = distortion (id, {}, 50.0, 0.63, rate);
        check (low.total > 3.0 * at20.total && at50.total < 0.2, "consoleeq: the transformers add more at the very bottom (" + num (low.total, 2) + "% at 30 Hz, "
                   + num (at50.total, 2) + "% at 50 Hz)");
        const double quiet = gainDb (id, {}, 1000.0, rate, 0.001);
        check (std::abs (quiet) < 0.02, "consoleeq: a quiet note comes out at the level it went in");
    }

    // 9. The red knob.
    {
        const Settings hot { { "gain", 6.0f } };                         // the -20 place: 20 dB of gain
        const double same = gainDb (id, hot, 1000.0, rate, 0.005) - gainDb (id, {}, 1000.0, rate, 0.005);
        const auto rest = distortion (id, {}, 1000.0, 0.2, rate);
        const auto driven = distortion (id, hot, 1000.0, 0.2, rate);
        check (std::abs (same) < 0.3 && driven.total > 10.0 * rest.total,
               "consoleeq: the red knob at -20 with Auto on leaves a quiet note's level (" + num (same, 2) + " dB) and drives a loud one hard ("
                   + num (rest.total, 3) + "% to " + num (driven.total, 1) + "% distortion)");
        const double up = gainDb (id, { { "gain", 6.0f }, { "auto", 0.0f } }, 1000.0, rate, 0.005) - gainDb (id, {}, 1000.0, rate, 0.005);
        const double down = gainDb (id, { { "gain", 0.0f }, { "auto", 0.0f } }, 1000.0, rate, 0.005) - gainDb (id, {}, 1000.0, rate, 0.005);
        check (std::abs (up - 20.0) < 0.3 && std::abs (down + 10.0) < 0.1,
               "consoleeq: with Auto off the red knob is the unit's gain: 20 dB up at -20, 10 dB down at +10");
    }

    // 10. A switch turned while a note sounds: no click.
    {
        auto fx = made (id, { { "mid", 18.0f }, { "midfreq", 6.0f }, { "low", 16.0f }, { "lowfreq", 1.0f }, { "hpf", 0.0f } }, rate);
        std::vector<float> x = sine (60.0, 2.0, 0.1, rate);
        const auto top = sine (700.0, 2.0, 0.05, rate);
        for (size_t i = 0; i < x.size(); ++i) x[i] += top[i];
        std::vector<float> y = x;
        const size_t half = y.size() / 2;
        for (size_t at = 0; at < y.size(); at += 64)
        {
            if (at == half) { fx->setParam ("midfreq", 5.0f); fx->setParam ("lowfreq", 4.0f); fx->setParam ("hpf", 4.0f); fx->setParam ("gain", 4.0f); }
            float* p = y.data() + at;
            fx->process (&p, 1, 64);
        }
        const float before = biggestStep (y, half - 9600, half), across = biggestStep (y, half, half + 9600);
        check (across < 1.5f * before, "consoleeq: turning every switch while a note sounds makes no click (biggest step "
                   + num (across, 4) + " against " + num (before, 4) + " before)");
    }
}

} // namespace gigrig::fx
