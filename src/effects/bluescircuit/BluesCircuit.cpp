#include "BluesCircuit.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

using namespace bluescircuit;

namespace
{
    inline double knob (float v) noexcept   { return std::clamp ((double) v / 10.0, 0.0, 1.0); }

    // The lift's transistor where it rests: its base at the bias through 470k, 10k under its emitter.
    constexpr double liftAmps = (bias - 0.6) / (r20 + r10 / (liftBeta + 1.0));
    constexpr double liftRe = thermal / liftAmps;

    // The output amplifier is straight until close to its supply, then bends over within about a tenth of it.
    inline double rail (double u) noexcept
    {
        const double a = std::abs (u) / outSwing;
        if (a < 0.5) return u;
        const double a2 = a * a, a6 = a2 * a2 * a2;
        return u / std::pow (1.0 + a6 * a2, 0.125);
    }
}

BluesCircuit::BluesCircuit()
{
    pLevel = addParam ("level", "Level", "", 0.0f, 10.0f, 2.0f);
    pTone  = addParam ("tone",  "Tone",  "", 0.0f, 10.0f, 5.0f);
    pGain  = addParam ("gain",  "Gain",  "", 0.0f, 10.0f, 5.0f);
    firstRest = findRest<StageAndDiodes, first::N, first::S> (first::wiring (0.5));
    secondRest = findRest<StageOnly, second::N, second::S> (second::wiring (0.5, 0.5, 0.5));
}

// ---------------------------------------------------------------------------------------------------------------
// The parts that bend nothing (reference designators of the factory drawing).

void BluesCircuit::describeInput (circuit::Net& net)
{
    // 1 the socket, 2 after R18, 3 the follower's gate, 4 the follower's output, 5 after C15 (the bypass switch),
    // 6 the first stage's input.
    net.begin (6);
    net.input (1);
    net.output (6);
    net.resistor (1, 2, r18);
    net.capacitor (2, 3, c14);
    net.resistor (3, 0, r15);
    net.amp (3, 4, 4);                                           // the JFET follower
    net.capacitor (4, 5, c15);
    net.resistor (5, 0, r17);
    net.resistor (5, 0, r22);
    net.capacitor (5, 6, c18);
    net.resistor (6, 0, r23);
}

void BluesCircuit::describeOutput (circuit::Net& net, double rate)
{
    // 1 in (the amplifier's + input, after C10 and R13), 2 its - input, 3 its output, 4 between C9, R21 and C16,
    // 5 the transistor's base, 6 its emitter, 7 a copy of the base that supplies the collector's current.
    net.begin (7);
    net.input (1);
    net.output (3);
    net.amp (1, 2, 3);
    net.resistor (3, 2, r8);
    net.capacitor (3, 2, c8, circuit::warp (1.0 / (2.0 * pi * r8 * c8), rate));
    net.capacitor (2, 4, c9);
    net.resistor (4, 6, r21);
    net.capacitor (4, 5, c16);
    net.resistor (5, 0, r10);
    net.resistor (6, 0, r20);
    net.resistor (5, 6, (liftBeta + 1.0) * liftRe);              // what the base itself gives the emitter
    net.amp (5, 7, 7);
    net.resistor (7, 6, liftRe * (liftBeta + 1.0) / liftBeta);   // and what the collector gives it
}

// ---------------------------------------------------------------------------------------------------------------

void BluesCircuit::onPrepare (double rate, int maxBlock)
{
    os.prepare (rate, maxBlock);
    describeInput (in);
    in.finish (1.0 / rate);
    describeOutput (out, rate);
    out.finish (1.0 / rate);
    update();
    onReset();
}

void BluesCircuit::onReset() noexcept
{
    os.clear();
    in.clear();
    out.clear();
    for (auto& s : firstStage)  s.rest (firstRest, firstWorked);
    for (auto& s : secondStage) s.rest (secondRest, secondWorked);
}

void BluesCircuit::update()
{
    const double inner = sampleRate() * os.getFactor();
    const double g = knob (value (pGain));
    reduce (first::wiring (g), inner, firstWorked);
    reduce (second::wiring (g, knob (value (pTone)), knob (value (pLevel))), inner, secondWorked);
    for (auto& s : firstStage)  s.changed (firstWorked);
    for (auto& s : secondStage) s.changed (secondWorked);
}

int BluesCircuit::worstSteps() const noexcept
{
    int worst = 0;
    for (const auto& s : firstStage)  worst = std::max (worst, s.worst);
    for (const auto& s : secondStage) worst = std::max (worst, s.worst);
    return worst;
}

void BluesCircuit::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
        update();

    const int channels = std::min (numCh, 2);
    for (int c = 0; c < channels; ++c)
    {
        float* x = ch[c];
        for (int i = 0; i < n; ++i)
            x[i] = (float) in.tick (c, 2.0 * x[i]);                      // volts (0.5 of full scale = 1 V at the socket)

        float* u = os.up (x, n, c);
        const int m = n * os.getFactor();
        auto& one = firstStage[(size_t) c];
        auto& two = secondStage[(size_t) c];
        for (int i = 0; i < m; ++i)
        {
            const double between = one.tick (firstWorked, bias + (double) u[i]);
            u[i] = (float) (two.tick (secondWorked, between) - bias);
        }
        os.down (x, n, c);

        for (int i = 0; i < n; ++i)
            x[i] = (float) (0.5 * rail (out.tick (c, x[i])));            // back to the rig's scale
    }
    in.settle();
    out.settle();

    for (int c = channels; c < numCh; ++c)
        std::copy (ch[0], ch[0] + n, ch[c]);
}

// ---------------------------------------------------------------------------------------------------------------

std::complex<double> BluesCircuit::analogResponse (Part part, double hz, double level, double tone, double gain)
{
    const auto input = [hz]
    {
        circuit::Net net;
        describeInput (net);
        return net.response (hz);
    };
    const auto output = [hz]
    {
        circuit::Net net;
        describeOutput (net, 1.0e9);        // no correction: the true circuit
        return net.response (hz);
    };
    const auto one = [&] { return quietAnswer<StageAndDiodes, first::N, first::S> (first::wiring (gain), hz); };
    const auto two = [&] { return quietAnswer<StageOnly, second::N, second::S> (second::wiring (gain, tone, level), hz); };
    const auto ampOnly = [&] (bool firstOne)
    {
        if (firstOne)
        {
            auto w = first::wiring (gain);
            w.outNode = first::out;
            return quietAnswer<StageAndDiodes, first::N, first::S> (w, hz);
        }
        auto w = second::wiring (gain, tone, level);
        w.outNode = second::out;
        return quietAnswer<StageOnly, second::N, second::S> (w, hz);
    };
    switch (part)
    {
        case Part::firstAmp:    return ampOnly (true);
        case Part::secondAmp:   return ampOnly (false);
        case Part::input:       return input();
        case Part::firstStage:  return one();
        case Part::secondStage: return two();
        case Part::output:      return output();
        case Part::whole:       return input() * one() * two() * output();
    }
    return {};
}

} // namespace gigrig::fx
