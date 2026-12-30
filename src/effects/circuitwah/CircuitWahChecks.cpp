#include "CircuitWah.h"
#include "../EffectChecks.h"
#include "../chordbass/RealTake.h"

#include <cmath>
#include <complex>

// The circuit wah's own checks (30 Dec 2026): a quiet sound against the circuit's true analog answer along the whole
// travel, for each model at both sample rates; each model's sweep against its published figures; what Q and Range
// (the pedal's own parts) do; the foot's road to the pot (stops, gear, taper); a loud note held as the real pedal
// holds it; and a pedal rocked in silence making no sound.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double pi = 3.14159265358979323846;
    const char* const modelNames[] = { "Classic", "Sixties" };

    double measuredDb (Effect& fx, double hz, double rate, double level = 1.0e-4)
    {
        fx.reset();
        const auto y = run (fx, sine (hz, 0.5, level, rate));
        return 20.0 * std::log10 (std::max (strength (y, (size_t) (0.3 * rate), hz, rate), 1.0e-12) / level);
    }

    double circuitDb (const circuitwah::Parts& p, double wiper, double hz)
    {
        return 20.0 * std::log10 (std::abs (circuitwah::response (p, wiper, hz)));
    }
}

void circuitWahChecks (const Check& check)
{
    using circuitwah::wiperAt;

    // 1. A quiet sound goes through exactly as the circuit does: heel to toe, each model, both rates; and once more with
    //    Q and Range off their starting parts.
    for (double rate : { 96000.0, 48000.0 })
        for (int model = 0; model < (int) circuitwah::numModels; ++model)
        {
            double worst = 0.0;
            std::string where;
            for (int alt = 0; alt < 2; ++alt)
            {
                const double q = alt == 0 ? 33.0 : 68.0, range = alt == 0 ? 10.0 : 22.0;
                const auto parts = CircuitWah::partsFor (model, q, range);
                CircuitWah fx;
                fx.setParam ("model", (float) model);
                fx.setParam ("level", (float) -CircuitWah::evenDb (model));         // the circuit's own volts
                fx.setParam ("q", (float) q);
                fx.setParam ("range", (float) range);
                fx.prepare (rate, 64);
                for (double pedal : { 0.0, 25.0, 50.0, 75.0, 100.0 })
                {
                    if (alt == 1 && pedal != 0.0 && pedal != 100.0) continue;
                    fx.setParam ("pedal", (float) pedal);
                    const double wiper = wiperAt (pedal * 0.01, 0.0, 1.0, 0.0, 0.15);
                    const double peak = circuitwah::peakAt (parts, wiper).hz;
                    for (double hz : { 80.0, 250.0, peak, 1000.0, 2500.0, 5000.0 })
                    {
                        const double d = std::abs (measuredDb (fx, hz, rate) - circuitDb (parts, wiper, hz));
                        if (d > worst) { worst = d; where = "Pedal " + num (pedal, 0) + ", Q " + num (q, 0) + ", Range " + num (range, 0) + ", " + num (hz, 0) + " Hz"; }
                    }
                }
            }
            check (worst < 0.3, std::string ("circuitwah: ") + modelNames[model] + ", a quiet sound follows the circuit's true answer at "
                                + num (rate / 1000.0, 0) + " kHz, heel to toe (worst " + num (worst, 3) + " dB, at " + where + ")");
        }

    // 2. Each model's sweep against its published figures.
    {
        const auto p = circuitwah::partsFor (circuitwah::classic);
        const auto heel = circuitwah::peakAt (p, circuitwah::wiperMost), toe = circuitwah::peakAt (p, circuitwah::wiperLeast);
        const auto mid = circuitwah::peakAt (p, wiperAt (0.5, 0.0, 1.0, 0.0, 0.15));
        check (heel.hz > 350.0 && heel.hz < 450.0 && toe.hz > 1500.0 && toe.hz < 2500.0,
               "circuitwah: Classic, the peak sits at " + num (heel.hz, 0) + " Hz heel down and " + num (toe.hz, 0) + " Hz toe down ("
               + num (mid.hz, 0) + " Hz half way; the maker's manual: 350 to 450 Hz and 1.5 to 2.5 kHz)");
        check (std::abs (heel.db - 19.5) < 1.0 && std::abs (toe.db - 19.0) < 1.0,
               "circuitwah: Classic, the peak stands " + num (heel.db, 2) + " dB up heel down and " + num (toe.db, 2) + " dB toe down (the maker's manual: +19.5 and +19 dB)");
        check (toe.q > 2.0 && toe.q < 4.5 && heel.q > 2.0 * toe.q && heel.q < 20.0,
               "circuitwah: Classic, the peak is wide toe down (Q " + num (toe.q) + ") and narrows toward the heel (Q " + num (heel.q)
               + "): a measured pedal's digital fit, published, runs about 2 to 8");
        const double low = circuitDb (p, circuitwah::wiperMost, 100.0);
        check (low < -8.0 && low > -15.0, "circuitwah: Classic, under the peak the guitar is turned down (" + num (low) + " dB at 100 Hz): the published curves show about 10 dB");
        const auto rest = circuitwah::restingPoint (p);
        check (rest.collector1 > 3.0 && rest.collector1 < 5.0 && rest.vbe1 > 0.5 && rest.vbe1 < 0.7,
               "circuitwah: Classic, at rest the first transistor's collector sits at " + num (rest.collector1, 2) + " V (measured on real pedals: 3.0 to 5.0 V)");
    }
    {
        const auto p = circuitwah::partsFor (circuitwah::sixties);
        const auto heel = circuitwah::peakAt (p, circuitwah::wiperMost), toe = circuitwah::peakAt (p, circuitwah::wiperLeast);
        const auto classicHeel = circuitwah::peakAt (circuitwah::partsFor (circuitwah::classic), circuitwah::wiperMost);
        check (heel.hz > 380.0 && heel.hz < 480.0 && toe.hz > 1600.0 && toe.hz < 2400.0 && heel.hz > classicHeel.hz,
               "circuitwah: Sixties, the peak sits at " + num (heel.hz, 0) + " Hz heel down and " + num (toe.hz, 0) + " Hz toe down (a little above the Classic heel down: its "
               "bigger emitter resistor gives the first transistor less gain)");
        check (heel.db < classicHeel.db - 1.0 && heel.db > 14.0 && heel.q < classicHeel.q,
               "circuitwah: Sixties, the peak is lower and broader than the Classic's heel down (" + num (heel.db, 2) + " dB, Q " + num (heel.q) + " against "
               + num (classicHeel.db, 2) + " dB, Q " + num (classicHeel.q) + ")");
        const auto rest = circuitwah::restingPoint (p);
        check (rest.collector1 > 3.0 && rest.collector1 < 5.0, "circuitwah: Sixties, at rest the first transistor's collector sits at " + num (rest.collector1, 2) + " V (3.0 to 5.0 V)");
    }

    // 3. Q and Range are the pedal's own two parts.
    {
        const auto stock = circuitwah::peakAt (CircuitWah::partsFor (0, 33.0, 10.0), 0.15);
        const auto vocal = circuitwah::peakAt (CircuitWah::partsFor (0, 68.0, 10.0), 0.15);
        const auto mellow = circuitwah::peakAt (CircuitWah::partsFor (0, 15.0, 10.0), 0.15);
        check (vocal.db > stock.db + 2.0 && vocal.q > stock.q * 1.2 && mellow.db < stock.db - 2.0 && mellow.q < stock.q && std::abs (vocal.hz / stock.hz - 1.0) < 0.03,
               "circuitwah: Q is the resistor across the coil: 68k for 33k lifts and narrows the peak (" + num (vocal.db - stock.db) + " dB, Q " + num (stock.q) + " to "
               + num (vocal.q) + "), 15k lowers and widens it (" + num (mellow.db - stock.db) + " dB), and the peak stays on its note");
        const auto low = circuitwah::peakAt (CircuitWah::partsFor (0, 33.0, 22.0), circuitwah::wiperMost);
        const auto std10 = circuitwah::peakAt (CircuitWah::partsFor (0, 33.0, 10.0), circuitwah::wiperMost);
        const auto high = circuitwah::peakAt (CircuitWah::partsFor (0, 33.0, 4.7), circuitwah::wiperLeast);
        const double want = std::sqrt (10.0 / 22.0);
        check (std::abs (low.hz / std10.hz / want - 1.0) < 0.06 && high.hz > 2600.0,
               "circuitwah: Range is the sweep capacitor: 22 nF for 10 moves the heel from " + num (std10.hz, 0) + " to " + num (low.hz, 0)
               + " Hz (the square root of the capacitors' ratio), 4.7 nF takes the toe up to " + num (high.hz, 0) + " Hz");
    }

    // 4. The foot's road to the pot.
    {
        const bool ends = std::abs (wiperAt (0.0, 0.0, 1.0, 0.0, 0.15) - circuitwah::wiperMost) < 1.0e-9
                       && std::abs (wiperAt (1.0, 0.0, 1.0, 0.0, 0.15) - circuitwah::wiperLeast) < 1.0e-9;
        const double audio = wiperAt (0.5, 0.0, 1.0, 0.0, 0.15), linear = wiperAt (0.5, 0.0, 1.0, 0.0, 0.5);
        bool falls = true;
        for (double taper : { 0.05, 0.15, 0.3, 0.5 })
            for (int i = 1; i <= 100; ++i)
                falls = falls && wiperAt (i * 0.01, 0.0, 1.0, 0.0, taper) < wiperAt ((i - 1) * 0.01, 0.0, 1.0, 0.0, taper);
        check (ends && falls && std::abs (audio - 0.157) < 0.005 && std::abs (linear - 0.5035) < 0.001,
               "circuitwah: the pot goes from all of its track heel down to none toe down, falling all the way; Taper is the share reached half way ("
               + num (audio * 100.0, 1) + "% at 15, " + num (linear * 100.0, 1) + "% at 50, a linear pot)");

        // Gear: the same travel on another part of the track. Toward the toe, the last of the travel is past the end of
        // the track (it stays there) and the heel no longer reaches the bottom.
        const bool shifted = std::abs (wiperAt (0.3, 0.0, 1.0, 0.2, 0.15) - wiperAt (0.5, 0.0, 1.0, 0.0, 0.15)) < 1.0e-12
                          && wiperAt (0.8, 0.0, 1.0, 0.2, 0.15) == wiperAt (1.0, 0.0, 1.0, 0.2, 0.15)
                          && wiperAt (0.0, 0.0, 1.0, 0.2, 0.15) < circuitwah::wiperMost - 0.3
                          && wiperAt (0.2, 0.0, 1.0, -0.2, 0.15) == wiperAt (0.0, 0.0, 1.0, -0.2, 0.15)
                          && wiperAt (1.0, 0.0, 1.0, -0.2, 0.15) > circuitwah::wiperLeast + 0.01;
        // The stops: the foot's whole travel between two points of the rocker's.
        const bool stops = std::abs (wiperAt (0.0, 0.2, 0.9, 0.0, 0.15) - wiperAt (0.2, 0.0, 1.0, 0.0, 0.15)) < 1.0e-12
                        && std::abs (wiperAt (1.0, 0.2, 0.9, 0.0, 0.15) - wiperAt (0.9, 0.0, 1.0, 0.0, 0.15)) < 1.0e-12
                        && std::abs (wiperAt (0.5, 0.2, 0.9, 0.0, 0.15) - wiperAt (0.55, 0.0, 1.0, 0.0, 0.15)) < 1.0e-12;
        check (shifted && stops, "circuitwah: Gear moves the same travel along the pot's track (what runs off the end stays at the end), and the two stops set where the foot's travel ends");

        // And through the effect itself: Gear toward the toe lifts the heel's note; Toe Stop short of the end lowers the toe's.
        constexpr double rate = 96000.0;
        CircuitWah fx;
        fx.setParam ("model", 0.0f);
        fx.prepare (rate, 64);
        const auto loudest = [&] (double from, double to)
        {
            double bestHz = 0.0, bestDb = -200.0;
            for (double hz = from; hz < to; hz *= std::pow (2.0, 1.0 / 12.0))
            {
                const double db = measuredDb (fx, hz, rate);
                if (db > bestDb) { bestDb = db; bestHz = hz; }
            }
            return bestHz;
        };
        fx.setParam ("pedal", 0.0f);
        const double heel = loudest (300.0, 900.0);
        fx.setParam ("gear", 20.0f);
        const double heelGeared = loudest (300.0, 900.0);
        fx.setParam ("gear", 0.0f);
        fx.setParam ("pedal", 100.0f);
        const double toe = loudest (900.0, 2600.0);
        fx.setParam ("toestop", 70.0f);
        const double toeStopped = loudest (500.0, 2600.0);
        check (std::abs (heel / 415.0 - 1.0) < 0.06 && heelGeared > heel * 1.08 && std::abs (toe / 1981.0 - 1.0) < 0.06 && toeStopped < toe * 0.75,
               "circuitwah: played, the heel's note is " + num (heel, 0) + " Hz (" + num (heelGeared, 0) + " with Gear at +20) and the toe's " + num (toe, 0)
               + " Hz (" + num (toeStopped, 0) + " with Toe Stop at 70)");
    }

    // 5. A loud note on the peak is held, as the real pedal holds it; a quiet one is clean.
    {
        constexpr double rate = 96000.0;
        CircuitWah fx;
        fx.setParam ("model", 0.0f);
        fx.setParam ("level", (float) -CircuitWah::evenDb (0));                    // the circuit's own volts
        fx.setParam ("pedal", 40.0f);
        fx.prepare (rate, 64);
        const double wiper = wiperAt (0.4, 0.0, 1.0, 0.0, 0.15);
        const double hz = circuitwah::peakAt (circuitwah::partsFor (0), wiper).hz;
        const auto played = [&] (double dbv, double& thd)
        {
            const double level = 0.5 * std::sqrt (2.0) * std::pow (10.0, dbv / 20.0);      // full scale for volts RMS
            fx.reset();
            const auto y = run (fx, sine (hz, 0.6, level, rate));
            const size_t from = (size_t) (0.3 * rate);
            double sum = 0.0;
            for (int k = 2; k <= 9; ++k) sum += std::pow (strength (y, from, hz * k, rate), 2.0);
            thd = std::sqrt (sum) / strength (y, from, hz, rate);
            return 20.0 * std::log10 (2.0 * rms (y, from));                                 // dBV
        };
        double thdQuiet = 0.0, thdLoud = 0.0;
        const double quiet = played (-46.0, thdQuiet), loud = played (0.0, thdLoud);
        const double held = (quiet + 46.0) - loud;
        check (thdQuiet < 0.01 && loud > 2.0 && loud < 10.0 && held > 9.0 && held < 18.0 && thdLoud > 0.03,
               "circuitwah: a loud note on the peak is held at " + num (loud) + " dBV (" + num (held) + " dB under what a quiet one gets; measured on a real pedal, published: "
               "it saturates smoothly near +6 dB, about 13 dB under) and a quiet one is clean (" + num (thdQuiet * 100.0, 2) + "% harmonics)");
    }

    // 6. Glide: the pedal travels, it does not jump; and rocking it in silence makes no sound.
    {
        constexpr double rate = 96000.0;
        CircuitWah fx;
        fx.setParam ("model", 0.0f);
        fx.setParam ("glide", 400.0f);
        fx.prepare (rate, 64);
        fx.setParam ("pedal", 100.0f);
        const auto y = run (fx, sine (1981.0, 0.8, 1.0e-3, rate));
        const double early = strength (std::vector<float> (y.begin(), y.begin() + (long) (0.1 * rate)), 0, 1981.0, rate);
        const double late = strength (y, (size_t) (0.6 * rate), 1981.0, rate);
        check (late > 4.0 * early, "circuitwah: with Glide at 400 ms the pedal takes its time to the toe (the toe's note is "
                                   + num (20.0 * std::log10 (late / std::max (early, 1.0e-12))) + " dB quieter in the first tenth of a second)");

        CircuitWah still;
        still.prepare (rate, 64);
        std::vector<float> silence ((size_t) rate / 2, 0.0f);
        float worst = 0.0f;
        for (size_t at = 0; at < silence.size(); at += 64)
        {
            still.setParam ("pedal", (at / 64) % 40 < 20 ? 100.0f : 0.0f);
            still.setParam ("gear", (at / 64) % 90 < 45 ? 30.0f : -30.0f);
            float* one[] = { silence.data() + at };
            still.process (one, 1, (int) std::min<size_t> (64, silence.size() - at));
            for (size_t i = at; i < std::min (at + 64, silence.size()); ++i) worst = std::max (worst, std::abs (silence[i]));
        }
        check (worst == 0.0f, "circuitwah: rocking the pedal with nothing playing makes no sound at all (the pot carries no steady voltage)");
    }
    // A jumped Range makes no click: the peak crosses a held note on its way between the ends, and the steepest the
    // sound then gets is no steeper than the peak held still on that note.
    {
        constexpr double rate = 96000.0;
        const auto steepest = [] (const std::vector<float>& y, size_t from)
        {
            float most = 0.0f;
            for (size_t i = std::max<size_t> (from, 1); i < y.size(); ++i) most = std::max (most, std::abs (y[i] - y[i - 1]));
            return most;
        };
        const auto note = sine (220.0, 1.2, 0.1, rate);
        float held = 0.0f;
        for (float nf = 4.7f; nf <= 68.0f; nf *= 1.04f)
        {
            CircuitWah fx;
            fx.setParam ("range", nf);
            fx.prepare (rate, 64);
            held = std::max (held, steepest (run (fx, note), (size_t) (0.2 * rate)));
        }
        CircuitWah fx;
        fx.prepare (rate, 64);
        auto y = note;
        bool high = false;
        for (size_t at = 0; at < y.size(); at += 64)
        {
            if (at % (size_t) (0.1 * rate) < 64) fx.setParam ("range", (high = ! high) ? 68.0f : 4.7f);
            float* one[] = { y.data() + at };
            fx.process (one, 1, (int) std::min<size_t> (64, y.size() - at));
        }
        const float jumped = steepest (y, (size_t) (0.2 * rate));
        check (jumped <= held * 1.1f, "circuitwah: Range jumped between its ends under a 220 Hz note makes no click (steepest "
                                      + num (jumped, 4) + ", the peak held on the note " + num (held, 4) + ")");
    }
    // 7. Level 0 is as loud as the pedal switched off (Tom, 30 Dec 2026: "keep it even"), on his own guitar with the foot
    //    sweeping heel to toe and back every 4 seconds, for each model.
    {
        namespace take = chordbass::take;
        constexpr double rate = 96000.0;
        const int up = (int) std::lround (rate / take::rate);
        std::vector<float> dry ((size_t) take::count * (size_t) up);
        for (int i = 0; i < take::count; ++i)
        {
            const double a = take::samples[i], b = take::samples[std::min (i + 1, take::count - 1)];
            for (int j = 0; j < up; ++j)
                dry[(size_t) i * (size_t) up + (size_t) j] = (float) ((a + (b - a) * j / up) / (32768.0 * take::gain));
        }
        const size_t from = (size_t) (take::restSeconds * rate);
        for (int model = 0; model < (int) circuitwah::numModels; ++model)
        {
            CircuitWah fx;
            fx.setParam ("model", (float) model);
            fx.prepare (rate, 64);
            auto y = dry;
            for (size_t at = 0; at < y.size(); at += 64)
            {
                fx.setParam ("pedal", (float) (50.0 - 50.0 * std::cos (2.0 * pi * std::fmod ((double) at / rate, 4.0) / 4.0)));
                float* one[] = { y.data() + at };
                fx.process (one, 1, (int) std::min<size_t> (64, y.size() - at));
            }
            const double db = 20.0 * std::log10 (rms (y, from) / rms (dry, from));
            // Matched by how loud it sounds (evenDb), which by plain level is about 4 dB over dry.
            check (db > 2.5 && db < 6.0, std::string ("circuitwah: ") + modelNames[model] + " at Level 0, swept on Tom's own guitar, comes out "
                                        + num (db) + " dB by plain level against the pedal switched off (2.5 to 6: as loud to the ear)");
        }
    }
}

} // namespace gigrig::fx
