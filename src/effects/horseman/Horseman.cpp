#include "Horseman.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    constexpr double pi = 3.14159265358979323846;

    // Two 1N34A-type germanium diodes back to back (Shockley: saturation current and emission coefficient times
    // the thermal voltage). Our assumption from published models of the part: about 0.25 V at 1 mA, 0.15 V at
    // 0.1 mA, a much softer knee than silicon.
    constexpr double diodeIs = 2.6e-6, diodeNvt = 1.6 * 0.02585;
    constexpr double r13 = 1.0e3, r16clip = 47.0e3, c9 = 1.0e-6, c10 = 1.0e-6;
    constexpr double r20 = 392.0e3, c13 = 820.0e-12;
    // Where the two amplifiers give out (volts either side of the 4.5 V the circuit sits on). The gain stage's
    // TL072 has 9 V; the summing amplifier 27 V (+18, -9), so it leaves the bias unevenly. Assumed from the rails
    // and the op-amp's usual swing.
    constexpr double ampRail = 4.0, sumUp = 11.7, sumDown = 13.1;

    // Straight until close to the rail, then bends over within about a tenth of it.
    inline double rail (double u, double up, double down) noexcept
    {
        const double v = u >= 0.0 ? up : down;
        const double a = std::abs (u) / v;
        if (a < 0.5) return u;
        const double a2 = a * a, a6 = a2 * a2 * a2;
        return u / std::pow (1.0 + a6 * a2, 0.125);
    }

    inline double knob (float v) noexcept   { return std::clamp ((double) v / 10.0, 0.0, 1.0); }

    // The 2 kHz-wide region where the treble control works, for the trapezoid's correction (circuit::warp).
    constexpr double toneWorkHz = 2000.0;
}

Horseman::Horseman()
{
    pGain   = addParam ("gain",   "Gain",   "", 0.0f, 10.0f, 3.0f);
    pTreble = addParam ("treble", "Treble", "", 0.0f, 10.0f, 5.0f);
    pOutput = addParam ("output", "Output", "", 0.0f, 10.0f, 1.5f);
}

// ---------------------------------------------------------------------------------------------------------------
// The circuit, part by part (reference designators of the published schematic).

void Horseman::describeGainStage (circuit::Net& net, double gain, double inner, bool takeFeedForward1)
{
    // 1 in (the buffer's output), 2 after C3 (the amplifier's + input), 3 between R6/C5 and the Gain pot,
    // 4 R7/C16/R19, 5 the amplifier's - input, 6 its output, 7 between R10 + pot and R11/C7.
    net.begin (7);
    net.input (1);
    net.output (takeFeedForward1 ? 4 : 6);
    net.capacitor (1, 2, 0.1e-6);                                // C3
    net.resistor (2, 3, 10.0e3);                                 // R6
    net.capacitor (2, 3, 68.0e-9);                               // C5
    net.resistor (3, 0, std::max (gain * 100.0e3, 1.0));         // Gain, first half, one side of the wiper
    net.resistor (2, 4, 1.5e3);                                  // R7
    net.capacitor (4, 0, 1.0e-6);                                // C16
    net.resistor (4, 0, 15.0e3);                                 // R19, into the summing point
    net.amp (2, 5, 6);
    net.resistor (6, 5, 422.0e3);                                // R12
    net.capacitor (6, 5, 390.0e-12, circuit::warp (1.0 / (2.0 * pi * 422.0e3 * 390.0e-12), inner));   // C8
    net.resistor (5, 7, (1.0 - gain) * 100.0e3 + 2.0e3);         // R10 and the other side of the wiper
    net.resistor (7, 0, 15.0e3);                                 // R11
    net.capacitor (7, 0, 82.0e-9);                               // C7
}

void Horseman::describeFeedForward2 (circuit::Net& net, double gain)
{
    // 1 in, 2 after R5/C4, 3 C6/R9, 4 the second half's wiper, 5 C12/R18, 6 C11/R15, 7 R15/R16 (R16 into the summing point).
    net.begin (7);
    net.input (1);
    net.output (7);
    net.resistor (1, 2, 5.1e3);                                  // R5
    net.capacitor (1, 2, 68.0e-9);                               // C4
    net.resistor (2, 0, 1.5e3);                                  // R8
    net.capacitor (2, 3, 390.0e-9);                              // C6
    net.resistor (3, 0, 1.0e3);                                  // R9
    net.resistor (2, 4, std::max (gain * 100.0e3, 1.0));         // Gain, second half
    net.resistor (4, 0, std::max ((1.0 - gain) * 100.0e3, 1.0));
    net.resistor (4, 0, 27.0e3);                                 // R17
    net.capacitor (4, 5, 27.0e-9);                               // C12
    net.resistor (5, 0, 12.0e3);                                 // R18
    net.capacitor (4, 6, 2.2e-9);                                // C11
    net.resistor (6, 7, 22.0e3);                                 // R15
    net.resistor (7, 0, 47.0e3);                                 // R16
}

void Horseman::describeTone (circuit::Net& net, double treble, double rate)
{
    // 1 in, 2 R21/pot, 3 wiper, 4 pot/R23, 5 - input, 6 output. Treble up moves the wiper toward R21.
    net.begin (6);
    net.input (1);
    net.output (6);
    net.resistor (1, 2, 1.8e3);                                  // R21
    net.resistor (2, 3, std::max ((1.0 - treble) * 10.0e3, 1.0));
    net.resistor (3, 4, std::max (treble * 10.0e3, 1.0));
    net.resistor (4, 6, 4.7e3);                                  // R23
    net.resistor (1, 5, 100.0e3);                                // R22
    net.resistor (5, 6, 100.0e3);                                // R24
    net.capacitor (3, 5, 3.9e-9, circuit::warp (toneWorkHz, rate));   // C14
    net.amp (0, 5, 6);
}

void Horseman::describeOutput (circuit::Net& net, double level)
{
    // 1 in, 2 after C15, 3 the Output pot's wiper, into 100k (R28).
    net.begin (3);
    net.input (1);
    net.output (3);
    net.capacitor (1, 2, 4.7e-6);                                // C15
    net.resistor (2, 3, 560.0 + (1.0 - level) * 10.0e3);         // R25 and the top of the pot
    net.resistor (3, 0, std::max (level * 10.0e3, 1.0e-3));
    net.resistor (3, 0, 100.0e3);                                // R28
}

// ---------------------------------------------------------------------------------------------------------------

void Horseman::onPrepare (double rate, int maxBlock)
{
    os.prepare (rate, maxBlock);
    const double inner = rate * os.getFactor();
    g9 = 2.0 * c9 * inner;
    g10 = 2.0 * c10 * inner;
    const double k = std::tan (pi * std::min (1.0 / (2.0 * pi * r20 * c13), 0.45 * inner) / inner);
    sumB = k / (1.0 + k);
    sumA = (k - 1.0) / (1.0 + k);
    update();
    onReset();
}

void Horseman::onReset() noexcept
{
    os.clear();
    amp.clear(); ff1.clear(); ff2.clear(); tone.clear(); out.clear();
    clip = {};
    sumZ = {};
}

void Horseman::update()
{
    const double rate = sampleRate(), inner = rate * os.getFactor();
    const double g = knob (value (pGain));
    describeGainStage (amp, g, inner, false);
    amp.finish (1.0 / inner);
    describeGainStage (ff1, g, inner, true);
    ff1.finish (1.0 / inner);
    describeFeedForward2 (ff2, g);
    ff2.finish (1.0 / inner);
    describeTone (tone, knob (value (pTreble)), rate);
    tone.finish (1.0 / rate);
    describeOutput (out, knob (value (pOutput)));
    out.finish (1.0 / rate);
}

void Horseman::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
        update();

    const int channels = std::min (numCh, 2);
    for (int c = 0; c < channels; ++c)
    {
        float* x = ch[c];
        float* u = os.up (x, n, c);
        const int m = n * os.getFactor();
        Clip& s = clip[(size_t) c];

        for (int i = 0; i < m; ++i)
        {
            const double vin = 2.0 * u[i];                               // volts at the jack (0.5 of full scale = 1 V)

            const double vamp = rail (amp.tick (c, vin), ampRail, ampRail);
            const double iff1 = ff1.tick (c, vin) / 15.0e3;
            const double iff2 = ff2.tick (c, vin) / 47.0e3;

            // The diodes' node: (A - v)/Ra = diodes(v) + (v - B)/Rb, with C9 and C10 as the trapezoid rule has them.
            const double ra = r13 + 1.0 / g9, rb = r16clip + 1.0 / g10;
            const double a = vamp - s.j9 / g9, b = s.j10 / g10;
            double v = s.vx;
            for (int it = 0; it < 12; ++it)
            {
                const double e = std::exp (std::clamp (v / diodeNvt, -40.0, 40.0)), ie = 1.0 / e;
                const double f = (a - v) / ra - diodeIs * (e - ie) - (v - b) / rb;
                const double d = -1.0 / ra - (diodeIs / diodeNvt) * (e + ie) - 1.0 / rb;
                const double step = std::clamp (f / d, -0.05, 0.05);
                v -= step;
                if (std::abs (step) < 1.0e-10) break;
            }
            s.vx = v;
            const double i1 = (a - v) / ra, i2 = (v - b) / rb;
            s.j9 += 2.0 * i1;
            s.j10 += 2.0 * i2;

            // The summing amplifier: inverting, R20 with C13 across it.
            const double sum = iff1 + i2 + iff2;
            const double y = sumB * sum + sumZ[(size_t) c];
            sumZ[(size_t) c] = sumB * sum - sumA * y;
            u[i] = (float) rail (-r20 * y, sumUp, sumDown);
        }

        os.down (x, n, c);

        for (int i = 0; i < n; ++i)
        {
            const double t = tone.tick (c, x[i]);                       // inverting again: the pedal's polarity is the guitar's
            x[i] = (float) (0.5 * out.tick (c, t));                      // back to the rig's scale
        }

        if (std::abs (s.vx) < 1.0e-20) s.vx = 0.0;
    }
    amp.settle(); ff1.settle(); ff2.settle(); tone.settle(); out.settle();

    for (int c = channels; c < numCh; ++c)
        std::copy (ch[0], ch[0] + n, ch[c]);
}

// ---------------------------------------------------------------------------------------------------------------

std::complex<double> Horseman::analogResponse (Part part, double hz, double gain, double treble, double output) const
{
    using cd = std::complex<double>;
    circuit::Net net;
    const double rate = 1.0e9;      // no correction: the true circuit
    switch (part)
    {
        case Part::gainStage:    describeGainStage (net, gain, rate, false); return net.response (hz);
        case Part::feedForward1: describeGainStage (net, gain, rate, true);  return net.response (hz);
        case Part::feedForward2: describeFeedForward2 (net, gain);           return net.response (hz);
        case Part::tone:         describeTone (net, treble, rate);           return net.response (hz);
        case Part::output:       describeOutput (net, output);               return net.response (hz);
    }
    (void) cd {};
    return {};
}

double Horseman::diodeCurrentAtDc (double volts)
{
    return 2.0 * diodeIs * std::sinh (volts / diodeNvt);
}

} // namespace gigrig::fx
