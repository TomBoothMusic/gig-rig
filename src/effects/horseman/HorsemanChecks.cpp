#include "Horseman.h"
#include "../EffectChecks.h"

#include <cmath>
#include <complex>

// The gold overdrive's own checks (29 Dec 2026): a quiet sound against the circuit's true analog answer at both sample
// rates and every knob's ends, the published figures of its parts (the gain stage's peak, the treble control's
// limits, the germanium diodes), clean at no gain and driven at full, and a knob turned with no click.

namespace gigrig::fx
{

using namespace test;

void driveChecks (const std::string& id, const Check&);

namespace
{
    constexpr double pi = 3.14159265358979323846;

    // The whole pedal for a sound too small to clip anything: the three roads summed into the summing amplifier,
    // then treble and output. The diodes are a small conductance there (their slope at no voltage).
    double quietCircuitDb (const Horseman& h, double hz, double g, double t, double o)
    {
        using cd = std::complex<double>;
        const cd s (0.0, 2.0 * pi * hz);
        const cd amp = h.analogResponse (Horseman::Part::gainStage, hz, g, t, o);
        const cd ff1 = h.analogResponse (Horseman::Part::feedForward1, hz, g, t, o) / 15.0e3;
        const cd ff2 = h.analogResponse (Horseman::Part::feedForward2, hz, g, t, o) / 47.0e3;
        const double gd = 2.0 * Horseman::diodeCurrentAtDc (1.0e-6) / 2.0e-6;
        const cd za = 1.0e3 + 1.0 / (s * 1.0e-6), zb = 47.0e3 + 1.0 / (s * 1.0e-6);
        const cd zx = 1.0 / (gd + 1.0 / zb);
        const cd clip = amp * zx / (za + zx) / zb;
        const cd sum = -(ff1 + clip + ff2) * 392.0e3 / (1.0 + s * 392.0e3 * 820.0e-12);
        return 20.0 * std::log10 (std::abs (sum * h.analogResponse (Horseman::Part::tone, hz, g, t, o)
                                                * h.analogResponse (Horseman::Part::output, hz, g, t, o)));
    }

    double measuredDb (Horseman& h, double hz, double rate)
    {
        constexpr double level = 3.0e-4;
        h.reset();
        const auto y = run (h, sine (hz, 0.5, level, rate));
        return 20.0 * std::log10 (strength (y, (size_t) (0.3 * rate), hz, rate) / level);
    }

    double harmonics (float gain, double level)
    {
        constexpr double rate = 96000.0;
        Horseman h;
        h.setParam ("gain", gain);
        h.prepare (rate, 64);
        const auto y = run (h, sine (196.0, 0.8, level, rate));
        const size_t from = (size_t) (0.4 * rate);
        double sum = 0.0;
        for (int k = 2; k <= 8; ++k) sum += std::pow (strength (y, from, 196.0 * k, rate), 2.0);
        return std::sqrt (sum) / strength (y, from, 196.0, rate);
    }
}

void horsemanChecks (const Check& check)
{
    driveChecks ("horseman", check);

    // A quiet sound goes through exactly as the circuit does: every knob at its ends and middle, both rates.
    for (double rate : { 96000.0, 48000.0 })
    {
        double worst = 0.0;
        std::string where;
        for (double g : { 0.0, 0.5, 1.0 })
            for (double t : { 0.0, 0.5, 1.0 })
            {
                Horseman h;
                h.setParam ("gain", (float) (g * 10.0));
                h.setParam ("treble", (float) (t * 10.0));
                h.setParam ("output", 10.0f);
                h.prepare (rate, 64);
                for (double hz : { 60.0, 200.0, 700.0, 2000.0, 6000.0 })
                {
                    const double d = std::abs (measuredDb (h, hz, rate) - quietCircuitDb (h, hz, g, t, 1.0));
                    if (d > worst) { worst = d; where = "Gain " + num (g * 10.0) + ", Treble " + num (t * 10.0) + ", " + num (hz, 0) + " Hz"; }
                }
            }
        check (worst < 0.3, "horseman: a quiet sound follows the circuit's true answer at " + num (rate / 1000.0, 0) + " kHz (worst "
                            + num (worst, 3) + " dB, at " + where + ")");
    }

    // The parts against their published figures.
    {
        Horseman h;
        double best = -1.0e9, at = 0.0;
        for (double hz = 50.0; hz < 10000.0; hz *= 1.02)
        {
            const double d = 20.0 * std::log10 (std::abs (h.analogResponse (Horseman::Part::gainStage, hz, 1.0, 0.5, 1.0)));
            if (d > best) { best = d; at = hz; }
        }
        check (best > 34.0 && best < 43.0 && at > 700.0 && at < 2500.0,
               "horseman: at full Gain the gain stage peaks at " + num (best) + " dB near " + num (at, 0) + " Hz (published: about 40 dB around 1 kHz)");

        const double up = 20.0 * std::log10 (std::abs (h.analogResponse (Horseman::Part::tone, 300.0e3, 0.0, 1.0, 1.0)));
        const double down = 20.0 * std::log10 (std::abs (h.analogResponse (Horseman::Part::tone, 300.0e3, 0.0, 0.0, 1.0)));
        const double low = 20.0 * std::log10 (std::abs (h.analogResponse (Horseman::Part::tone, 60.0, 0.0, 1.0, 1.0)));
        // The published -8 and +18.24 dB leave out R22 and R24 (100k each) beside the shelf's own resistors; with them
        // the limits are R24 || (R23 + pot) over R22 || (R21 + pot).
        const auto par = [] (double a, double b) { return a * b / (a + b); };
        const double wantUp = 20.0 * std::log10 (par (100.0e3, 14.7e3) / par (100.0e3, 1.8e3));
        const double wantDown = 20.0 * std::log10 (par (100.0e3, 4.7e3) / par (100.0e3, 11.8e3));
        check (std::abs (up - wantUp) < 0.1 && std::abs (down - wantDown) < 0.1 && std::abs (low) < 0.5,
               "horseman: Treble's shelf runs from " + num (down, 2) + " to +" + num (up, 2) + " dB (the resistors' own " + num (wantDown, 2) + " and +"
               + num (wantUp, 2) + "; published without R22 and R24: -8 and +18.24), the lows unmoved (" + num (low, 2) + " dB)");

        const double ma = Horseman::diodeCurrentAtDc (0.25) * 1.0e3;
        check (ma > 0.5 && ma < 2.0, "horseman: the germanium diodes carry " + num (ma, 2) + " mA at 0.25 V (germanium: about a quarter volt at a milliamp)");
    }

    // Clean with the knob down, driven with it up (a guitar-level note: 0.1 V).
    {
        const double clean = harmonics (0.0f, 0.05), driven = harmonics (10.0f, 0.05);
        check (clean < 0.03 && driven > 0.15, "horseman: a guitar-level note is clean at Gain 0 (" + num (clean * 100.0, 2) + "% harmonics) and driven at 10 ("
                                             + num (driven * 100.0) + "%)");
    }
}

} // namespace gigrig::fx
