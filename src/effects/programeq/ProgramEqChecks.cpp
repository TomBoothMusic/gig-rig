#include "ProgramEq.h"

#include "../circuit/EqCheckTools.h"

// The passive program equaliser's own checks: flat is flat, the sound against the circuit's true curves at both
// sample rates, the factory's dial charts, the boost-and-cut trick, the valve amplifier's figures from the manual,
// Drive, the HPF, and a switch turned with no click. 28 Dec 2026.

namespace gigrig::fx
{

using namespace test;
using namespace eqcheck;

namespace
{
    const char* const id = "programeq";

    Settings settingsFor (const ProgramEq::Dials& d)
    {
        return { { "lowboost", (float) d.lowBoost }, { "lowatten", (float) d.lowAtten }, { "cps", (float) d.cps },
                 { "highboost", (float) d.highBoost }, { "bandwidth", (float) d.bandwidth }, { "kcs", (float) d.kcs },
                 { "highatten", (float) d.highAtten }, { "attensel", (float) d.attenSel } };
    }

    /** The sound against the unit set flat, at one frequency. */
    double heardDb (const ProgramEq::Dials& d, double hz, double rate)
    {
        return gainDb (id, settingsFor (d), hz, rate) - gainDb (id, {}, hz, rate);
    }

    /** The furthest the sound is from the circuit over a list of frequencies. */
    double worst (const ProgramEq::Dials& d, const std::vector<double>& hz, double rate)
    {
        double w = 0.0;
        for (double f : hz)
            w = std::max (w, std::abs (heardDb (d, f, rate) - ProgramEq::circuitDb (d, f)));
        return w;
    }
}

void programEqChecks (const Check& check)
{
    const double rate = 96000.0;

    // 1. Flat.
    {
        double worstIn = 0.0, worstFlat = 0.0;
        for (double f : { 20.0, 40.0, 100.0, 1000.0, 10000.0, 20000.0 })
        {
            const double in = gainDb (id, {}, f, rate), out = gainDb (id, { { "eqin", 0.0f } }, f, rate);
            worstIn = std::max (worstIn, std::abs (in - out));
            worstFlat = std::max (worstFlat, std::abs (in));
        }
        check (worstIn < 0.02, "programeq: every dial at 0 is the unit switched OUT, to " + num (worstIn, 3) + " dB (the network loses 22 dB and the amplifier puts it back)");
        check (worstFlat < 1.0, "programeq: set flat it is within 1 dB from 20 Hz to 20 kHz (the transformers take " + num (worstFlat, 2) + " dB at the very bottom)");
        check (std::abs (ProgramEq::circuitDb ({}, 20.0)) < 0.001 && std::abs (ProgramEq::circuitDb ({}, 20000.0)) < 0.001,
               "programeq: the circuit itself is flat to a thousandth of a dB with every dial at 0");
    }

    // 2. The sound is the circuit, at 96 kHz.
    {
        const std::vector<double> lows { 20.0, 30.0, 60.0, 100.0, 200.0, 400.0, 1000.0 };
        double w = 0.0;
        for (int cps = 0; cps < ProgramEq::numCps; ++cps)
        {
            ProgramEq::Dials boost, cut, both;
            boost.cps = cut.cps = both.cps = cps;
            boost.lowBoost = 10.0;
            cut.lowAtten = 10.0;
            both.lowBoost = 6.0; both.lowAtten = 6.0;
            w = std::max ({ w, worst (boost, lows, rate), worst (cut, lows, rate), worst (both, lows, rate) });
        }
        check (w < 0.3, "programeq: the low BOOST, ATTEN and both together follow the circuit on all four CPS places, to " + num (w, 2) + " dB");

        double wHigh = 0.0;
        for (int kcs = 0; kcs < ProgramEq::numKcs; ++kcs)
        {
            ProgramEq::Dials sharp, broad;
            sharp.kcs = broad.kcs = kcs;
            sharp.highBoost = 10.0; sharp.bandwidth = 0.0;
            broad.highBoost = 7.0; broad.bandwidth = 10.0;
            const double f = ProgramEq::kcsHz (kcs);
            std::vector<double> hz { 1000.0, f / 2.0, f };
            if (f * 1.5 <= 20000.0) hz.push_back (f * 1.5);
            wHigh = std::max ({ wHigh, worst (sharp, hz, rate), worst (broad, hz, rate) });
        }
        check (wHigh < 0.6, "programeq: the high BOOST, sharp and broad, follows the circuit on all seven KCS places, to " + num (wHigh, 2) + " dB");

        double wShelf = 0.0;
        for (int sel = 0; sel < ProgramEq::numSel; ++sel)
        {
            ProgramEq::Dials d;
            d.attenSel = sel;
            d.highAtten = 10.0;
            wShelf = std::max (wShelf, worst (d, { 1000.0, 2000.0, 5000.0, 10000.0, 16000.0 }, rate));
            d.highAtten = 5.0;
            wShelf = std::max (wShelf, worst (d, { 1000.0, 5000.0, 10000.0, 16000.0 }, rate));
        }
        check (wShelf < 0.6, "programeq: the high ATTEN follows the circuit on all three ATTEN SEL places, to " + num (wShelf, 2) + " dB");

        ProgramEq::Dials all;
        all.lowBoost = 7.0; all.lowAtten = 4.0; all.cps = 2; all.highBoost = 6.0; all.bandwidth = 3.0; all.kcs = 4; all.highAtten = 4.0; all.attenSel = 2;
        const double wAll = worst (all, { 20.0, 60.0, 200.0, 1000.0, 5000.0, 10000.0, 16000.0 }, rate);
        check (wAll < 0.5, "programeq: every dial turned at once still follows the circuit, to " + num (wAll, 2) + " dB");
    }

    // 3. And at 48 kHz, where the top of the spectrum is squeezed: the bell still lands on its number.
    {
        double w = 0.0;
        for (int kcs = 0; kcs < ProgramEq::numKcs; ++kcs)
        {
            ProgramEq::Dials d;
            d.kcs = kcs; d.highBoost = 10.0; d.bandwidth = 0.0;
            const double f = ProgramEq::kcsHz (kcs);
            w = std::max (w, std::abs (heardDb (d, f, 48000.0) - ProgramEq::circuitDb (d, f)));
        }
        check (w < 0.6, "programeq: at 48 kHz the high bell is still on its KCS number at full height, to " + num (w, 2) + " dB");
        ProgramEq::Dials low;
        low.lowBoost = 8.0; low.lowAtten = 5.0;
        const double wLow = worst (low, { 20.0, 60.0, 200.0, 1000.0, 4000.0 }, 48000.0);
        check (wLow < 0.3, "programeq: at 48 kHz the low end follows the circuit, to " + num (wLow, 2) + " dB");
    }

    // 4. The factory's figures.
    {
        ProgramEq::Dials d;
        d.cps = 1;
        d.lowBoost = 10.0;
        const double boost = ProgramEq::circuitDb (d, 30.0);
        d.lowBoost = 5.0;
        const double half = ProgramEq::circuitDb (d, 30.0);
        check (std::abs (boost - 13.5) < 0.7 && std::abs (half - 6.5) < 0.6,
               "programeq: low BOOST gives " + num (boost) + " dB at 10 and " + num (half) + " dB at 5 (the factory's chart: 13.5 and 6.5)");
        d = {};
        d.cps = 1; d.lowAtten = 10.0;
        const double cut = ProgramEq::circuitDb (d, 30.0);
        d.lowAtten = 5.0;
        const double halfCut = ProgramEq::circuitDb (d, 30.0);
        check (std::abs (cut + 17.5) < 0.7 && std::abs (halfCut + 4.2) < 0.6,
               "programeq: low ATTEN gives " + num (cut) + " dB at 10 and " + num (halfCut) + " dB at 5 (the chart: -17.5 and -4.2)");

        d = {};
        d.kcs = 2; d.highBoost = 10.0; d.bandwidth = 0.0;
        const double sharp = ProgramEq::circuitDb (d, 5000.0);
        d.bandwidth = 10.0;
        const double broad = ProgramEq::circuitDb (d, 5000.0);
        d.bandwidth = 0.0; d.highBoost = 5.0;
        const double sharpHalf = ProgramEq::circuitDb (d, 5000.0);
        check (std::abs (sharp - 18.0) < 1.0 && std::abs (broad - 10.5) < 1.0 && std::abs (sharpHalf - 4.6) < 0.8,
               "programeq: high BOOST gives " + num (sharp) + " dB sharp and " + num (broad) + " dB broad at full, " + num (sharpHalf)
                   + " dB sharp at 5 (the manual: 18 dB, the chart: 10.5 broad, about 4.5 at 5)");
        d = {};
        d.attenSel = 1; d.highAtten = 10.0;
        const double shelf = ProgramEq::circuitDb (d, 10000.0);
        check (std::abs (shelf + 16.0) < 1.0, "programeq: high ATTEN gives " + num (shelf) + " dB at 10 kHz on the 10 place (the manual: 16 dB)");
    }

    // 5. The trick: BOOST and ATTEN together lift the bottom and dip above it.
    {
        ProgramEq::Dials d;
        d.cps = 2; d.lowBoost = 7.0; d.lowAtten = 7.0;
        const double bottom = heardDb (d, 40.0, rate), dip = heardDb (d, 400.0, rate), top = heardDb (d, 4000.0, rate);
        check (bottom > 2.0 && dip < -1.5 && std::abs (top) < 0.5,
               "programeq: BOOST and ATTEN both at 7 on 60 CPS lift 40 Hz by " + num (bottom) + " dB and dip 400 Hz by " + num (-dip) + " dB, with 4 kHz left alone");
    }

    // 6. The valve amplifier, by the manual: 0.15% at +10 dBm, mostly second harmonic, more with level, +21 dBm at most.
    {
        const auto at10 = distortion (id, {}, 1000.0, 0.2, rate);
        const auto hot = distortion (id, {}, 1000.0, 0.5, rate);
        check (at10.total > 0.08 && at10.total < 0.25 && at10.second > at10.third,
               "programeq: at +10 dBm the amplifier adds " + num (at10.total, 2) + "% distortion, mostly second harmonic (the manual: 0.15%)");
        check (hot.total > 1.5 * at10.total, "programeq: it adds more as the level rises (" + num (hot.total, 2) + "% at +18 dBu)");
        const auto low = distortion (id, {}, 30.0, 0.2, rate);
        const auto mid = distortion (id, {}, 300.0, 0.2, rate);
        check (low.third > 2.0 * mid.third, "programeq: the transformers round a loud low note (" + num (low.third, 2) + "% third harmonic at 30 Hz, " + num (mid.third, 2) + "% at 300 Hz)");

        auto fx = made (id, {}, rate);
        const auto y = run (*fx, sine (1000.0, 0.5, 2.0, rate));
        float peak = 0.0f;
        for (size_t i = y.size() / 2; i < y.size(); ++i) peak = std::max (peak, std::abs (y[i]));
        check (peak < 0.85f && peak > 0.6f, "programeq: driven far too hard it gives way at about +21 dBm (a peak of " + num (peak, 2) + " of full scale)");
        const double quiet = gainDb (id, {}, 1000.0, rate, 0.001);
        check (std::abs (quiet) < 0.02, "programeq: a quiet note comes out at the level it went in");
    }

    // 7. Drive: the colour and not the level.
    {
        const auto rest = distortion (id, {}, 1000.0, 0.05, rate);
        const auto driven = distortion (id, { { "drive", 12.0f } }, 1000.0, 0.05, rate);
        const auto eased = distortion (id, { { "drive", -12.0f } }, 1000.0, 0.05, rate);
        check (std::abs (driven.levelDb - rest.levelDb) < 0.3 && driven.total > 2.0 * rest.total && eased.total < 0.5 * rest.total,
               "programeq: Drive up 12 dB leaves the level (" + num (driven.levelDb - rest.levelDb, 2) + " dB) and adds colour ("
                   + num (rest.total, 3) + "% to " + num (driven.total, 3) + "%); down 12 dB takes it away (" + num (eased.total, 3) + "%)");
        const double out = gainDb (id, { { "out", 6.0f } }, 1000.0, rate) - gainDb (id, {}, 1000.0, rate);
        check (std::abs (out - 6.0) < 0.05, "programeq: Out is a plain level");
    }

    // 8. The HPF on the strip.
    {
        const Settings cutAt100 { { "hpf", 100.0f } };
        const double at50 = gainDb (id, cutAt100, 50.0, rate) - gainDb (id, {}, 50.0, rate);
        const double at100 = gainDb (id, cutAt100, 100.0, rate) - gainDb (id, {}, 100.0, rate);
        const double at1k = gainDb (id, cutAt100, 1000.0, rate) - gainDb (id, {}, 1000.0, rate);
        check (at50 < -10.0 && std::abs (at100 + 3.0) < 0.5 && std::abs (at1k) < 0.1,
               "programeq: HPF at 100 Hz is 3 dB down there, " + num (-at50) + " dB down at 50 Hz and out of the way at 1 kHz");
    }

    // 9. A switch turned while a note sounds: no click.
    {
        auto fx = made (id, { { "lowboost", 10.0f }, { "highboost", 10.0f }, { "bandwidth", 0.0f }, { "cps", 0.0f }, { "kcs", 0.0f } }, rate);
        std::vector<float> x = sine (60.0, 2.0, 0.1, rate);
        const auto top = sine (3000.0, 2.0, 0.05, rate);
        for (size_t i = 0; i < x.size(); ++i) x[i] += top[i];
        std::vector<float> y = x;
        const size_t half = y.size() / 2;
        for (size_t at = 0; at < y.size(); at += 64)
        {
            if (at == half) { fx->setParam ("cps", 3.0f); fx->setParam ("kcs", 6.0f); fx->setParam ("attensel", 0.0f); }
            float* p = y.data() + at;
            fx->process (&p, 1, 64);
        }
        const float before = biggestStep (y, half - 9600, half), across = biggestStep (y, half, half + 9600);
        check (across < 1.5f * before, "programeq: turning CPS, KCS and ATTEN SEL while a note sounds makes no click (biggest step "
                   + num (across, 4) + " against " + num (before, 4) + " before)");
    }

    // 10. Two channels: each has its own circuit.
    {
        auto fx = made (id, { { "lowboost", 8.0f }, { "highboost", 6.0f } }, rate);
        std::vector<float> l = sine (80.0, 0.3, 0.2, rate), r = sine (2500.0, 0.3, 0.2, rate);
        auto mono = made (id, { { "lowboost", 8.0f }, { "highboost", 6.0f } }, rate);
        const auto alone = run (*mono, r);
        for (size_t at = 0; at + 64 <= l.size(); at += 64)
        {
            float* p[2] { l.data() + at, r.data() + at };
            fx->process (p, 2, 64);
        }
        float diff = 0.0f;
        for (size_t i = 0; i + 64 <= r.size(); ++i) diff = std::max (diff, std::abs (r[i] - alone[i]));
        check (diff < 1.0e-6f, "programeq: the right side of a stereo pair sounds exactly as it does alone");
    }
}

} // namespace gigrig::fx
