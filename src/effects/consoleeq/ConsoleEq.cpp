#include "ConsoleEq.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    // The parts, from the open drawing of the equaliser, with the original's coils.
    constexpr std::array<double, 4> lowList  { 35.0, 60.0, 110.0, 220.0 };
    constexpr std::array<double, 4> lowCaps  { 200.0e-9, 100.0e-9, 47.0e-9, 15.0e-9 };
    constexpr std::array<double, 6> midList  { 360.0, 700.0, 1600.0, 3200.0, 4800.0, 7200.0 };
    constexpr std::array<double, 6> midCoils { 2.0, 1.1, 0.45, 0.2, 0.2, 0.2 };
    constexpr std::array<double, 6> midOhmsList { 85.0, 59.0, 35.0, 32.0, 32.0, 32.0 };
    constexpr std::array<double, 6> midCaps  { 100.0e-9, 47.0e-9, 22.0e-9, 12.2e-9, 4.7e-9, 2.42e-9 };
    constexpr std::array<double, 4> cutList  { 50.0, 80.0, 160.0, 300.0 };
    constexpr std::array<double, 4> cutCoils { 10.0, 7.0, 3.0, 1.3 };
    constexpr std::array<double, 4> cutOhmsList { 1000.0, 800.0, 490.0, 310.0 };
    constexpr std::array<double, 4> cutCaps  { 1.0e-6, 0.47e-6, 0.22e-6, 0.122e-6 };
    constexpr double cutMakeUp = 6.3 / 5.1;         // the filter's own loss, put back

    // Where a pot's wiper must be for so many dB, worked out from the circuit (the pots are plain ones, and the
    // circuit's law is slow in the middle and quick at the ends). HIGH: 0, 2 ... 16 dB at 12 kHz. MID: 0, 3 ... 18 dB
    // at the top of the bell. LOW: eighths of the way to the pot's end.
    constexpr std::array<double, 9> highLaw { 0.5, 0.5754, 0.6481, 0.7158, 0.7772, 0.8316, 0.8792, 0.9208, 0.9578 };
    constexpr std::array<double, 7> midLaw  { 0.5, 0.6230, 0.7333, 0.8240, 0.8942, 0.9465, 0.9847 };
    constexpr std::array<double, 9> lowLaw  { 0.5, 0.5842, 0.6655, 0.7413, 0.8098, 0.8700, 0.9215, 0.9646, 1.0 };

    template <size_t N>
    double wiperFor (const std::array<double, N>& law, double share) noexcept      // share: -1 ... 1 of the knob's range
    {
        const double x = std::clamp (std::abs (share), 0.0, 1.0) * (double) (N - 1);
        const size_t i = std::min (N - 2, (size_t) x);
        const double up = law[i] + (law[i + 1] - law[i]) * (x - (double) i);
        return share >= 0.0 ? up : 1.0 - up;
    }

    // The amplifiers. Full scale is +24 dBu, so +20 dBu is 0.63.
    constexpr double ampEven = 0.0012;
    constexpr double ampLimit = 2.2;

    template <size_t N>
    size_t placeIn (const std::array<double, N>&, int place) noexcept   { return (size_t) std::clamp (place - 1, 0, (int) N - 1); }
}

double ConsoleEq::midHz (int place) noexcept    { return midList[placeIn (midList, place)]; }
double ConsoleEq::lowHz (int place) noexcept    { return lowList[placeIn (lowList, place)]; }
double ConsoleEq::cutHz (int place) noexcept    { return cutList[placeIn (cutList, place)]; }

ConsoleEq::Values ConsoleEq::valuesFor (const Knobs& k, double midIn, double lowIn) noexcept
{
    Values v;
    v.high = wiperFor (highLaw, k.high / 16.0);
    v.mid = wiperFor (midLaw, midIn * k.mid / 18.0);
    v.low = wiperFor (lowLaw, lowIn * k.low / 16.0);
    const size_t l = placeIn (lowList, k.lowPlace), m = placeIn (midList, k.midPlace), c = placeIn (cutList, k.cutPlace);
    v.lowCap = lowCaps[l];
    v.midCoil = midCoils[m];
    v.midOhms = midOhmsList[m];
    v.midCap = midCaps[m];
    v.midHz = midList[m];
    v.cutCoil = cutCoils[c];
    v.cutOhms = cutOhmsList[c];
    v.cutCap = cutCaps[c];
    return v;
}

void ConsoleEq::describeShelves (circuit::Net& net, const Values& v, double rate) noexcept
{
    enum { in = 1, a, b, h, c, d, out, minus, p1, w, p3, k, nodes = k };
    const double top = rate > 0.0 ? circuit::warp (10000.0, rate) : 1.0;
    net.begin (nodes);
    net.input (in);
    net.output (out);
    // HIGH: a 10 k pot between two 22 nF capacitors, its wiper to the amplifier through 15 nF.
    net.resistor (in, a, 620.0);
    net.capacitor (a, b, 22.0e-9, top);
    net.resistor (b, h, 10.0e3 * (1.0 - v.high));
    net.resistor (h, c, 10.0e3 * v.high);
    net.capacitor (c, d, 22.0e-9, top);
    net.resistor (d, out, 620.0);
    net.capacitor (h, minus, 15.0e-9, top);
    // LOW: a 50 k pot between input and output, the switched capacitors from each end to a common point.
    net.resistor (in, p1, 6.8e3);
    net.resistor (p1, w, 50.0e3 * (1.0 - v.low));
    net.resistor (w, p3, 50.0e3 * v.low);
    net.resistor (p3, out, 6.8e3);
    net.resistor (w, minus, 12.0e3);
    net.capacitor (w, k, 10.0e-9);
    net.capacitor (p1, k, v.lowCap);
    net.capacitor (p3, k, v.lowCap);
    net.resistor (k, 0, 12.0e3);
    net.amp (0, minus, out);
}

void ConsoleEq::describeMid (circuit::Net& net, const Values& v, double rate) noexcept
{
    enum { in = 1, m, out, minus, s, t, u, wiper, nodes = wiper };
    const double capK = rate > 0.0 ? circuit::warpCap (v.midHz, rate) : 1.0;
    const double coilK = rate > 0.0 ? circuit::warpCoil (v.midHz, rate) : 1.0;
    net.begin (nodes);
    net.input (in);
    net.output (out);
    net.resistor (in, m, 6.8e3);
    net.resistor (m, out, 6.8e3);
    net.resistor (m, minus, 8.2e3);
    net.resistor (minus, s, 2.7e3);
    net.capacitor (s, t, v.midCap, capK);
    net.coil (t, u, v.midCoil, coilK);
    net.resistor (u, wiper, v.midOhms);
    net.resistor (in, wiper, 10.0e3 * (1.0 - v.mid));
    net.resistor (wiper, out, 10.0e3 * v.mid);
    net.amp (0, minus, out);
}

void ConsoleEq::describeCut (circuit::Net& net, const Values& v) noexcept
{
    enum { in = 1, e, f, g, out, nodes = out };
    net.begin (nodes);
    net.input (in);
    net.output (out);
    net.resistor (in, e, 1.2e3);
    net.capacitor (e, f, v.cutCap);
    net.coil (f, g, v.cutCoil);
    net.resistor (g, 0, v.cutOhms);
    net.capacitor (f, out, v.cutCap);
    net.resistor (out, 0, 5.1e3);
}

double ConsoleEq::circuitDb (const Knobs& k, double hz)
{
    const Values v = valuesFor (k, k.midPlace > 0 ? 1.0 : 0.0, k.lowPlace > 0 ? 1.0 : 0.0);
    circuit::Net a, b, c;
    describeShelves (a, v, 0.0);
    describeMid (b, v, 0.0);
    double gain = std::abs (a.response (hz)) * std::abs (b.response (hz));
    if (k.cutPlace > 0)
    {
        describeCut (c, v);
        gain *= std::abs (c.response (hz)) * cutMakeUp;
    }
    return 20.0 * std::log10 (std::max (1.0e-12, gain));
}

ConsoleEq::ConsoleEq()
{
    gainAt    = addChoice ("gain", "LINE", { "+10", "+5", "0", "-5", "-10", "-15", "-20" }, 2);
    highAt    = addParam ("high", "HIGH", "dB", -16.0f, 16.0f, 0.0f);
    midAt     = addParam ("mid", "MID", "dB", -18.0f, 18.0f, 0.0f);
    midFreqAt = addChoice ("midfreq", "KHz", { "Off", "0.36", "0.7", "1.6", "3.2", "4.8", "7.2" }, 3);
    lowAt     = addParam ("low", "LOW", "dB", -16.0f, 16.0f, 0.0f);
    lowFreqAt = addChoice ("lowfreq", "Hz", { "Off", "35", "60", "110", "220" }, 3);
    hpfAt     = addChoice ("hpf", "HPF", { "Off", "50", "80", "160", "300" }, 0);
    eqlAt     = addToggle ("eql", "EQL", true);
    phaseAt   = addToggle ("phase", "PHASE", false);
    autoAt    = addToggle ("auto", "Auto", true);
    outAt     = addParam ("out", "Out", "dB", -12.0f, 12.0f, 0.0f);
}

void ConsoleEq::onPrepare (double rate, int)
{
    ironIn.set (4.0, 6.0, rate);
    ironOut.set (5.0, 5.0, rate);
    built = false;
    onReset();
}

void ConsoleEq::onReset() noexcept
{
    shelves.clear();
    presence.clear();
    cut.clear();
    ironIn.clear();
    ironOut.clear();
    midOn = value (midFreqAt) > 0.5f ? 1.0 : 0.0;
    lowOn = value (lowFreqAt) > 0.5f ? 1.0 : 0.0;
    eqMix = value (eqlAt) > 0.5f ? 1.0 : 0.0;
    cutMix = value (hpfAt) > 0.5f ? 1.0 : 0.0;
    turn = value (phaseAt) > 0.5f ? -1.0 : 1.0;
    gainNow = std::pow (10.0, 0.05 * (5.0 * value (gainAt) - 10.0));
}

void ConsoleEq::copyStateTo (Effect& twin) const noexcept
{
    // Everything the circuit remembers and everything worked out from the knobs: a twin then carries on as this one would.
    auto& t = static_cast<ConsoleEq&> (twin);
    t.shelves = shelves;
    t.presence = presence;
    t.cut = cut;
    t.ironIn = ironIn;
    t.ironOut = ironOut;
    t.now = now;
    t.midOn = midOn;
    t.lowOn = lowOn;
    t.eqMix = eqMix;
    t.cutMix = cutMix;
    t.turn = turn;
    t.gainNow = gainNow;
    t.built = built;
}

void ConsoleEq::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double step = 1.0 - std::exp (-(double) n / (0.004 * rate));
    const double fadeChunk = (double) n / (0.010 * rate);

    Knobs k;
    k.high = value (highAt);
    k.mid = value (midAt);
    k.low = value (lowAt);
    k.midPlace = (int) std::lround (value (midFreqAt));
    k.lowPlace = (int) std::lround (value (lowFreqAt));
    k.cutPlace = (int) std::lround (value (hpfAt));

    // A switch's Off place: the band's knob glides to its middle, and back when the switch leaves Off.
    midOn += std::clamp ((k.midPlace > 0 ? 1.0 : 0.0) - midOn, -fadeChunk, fadeChunk);
    lowOn += std::clamp ((k.lowPlace > 0 ? 1.0 : 0.0) - lowOn, -fadeChunk, fadeChunk);
    Values want = valuesFor (k, midOn, lowOn);
    if (k.midPlace == 0) { want.midCoil = now.midCoil; want.midOhms = now.midOhms; want.midCap = now.midCap; want.midHz = now.midHz; }
    if (k.lowPlace == 0) want.lowCap = now.lowCap;
    if (k.cutPlace == 0) { want.cutCoil = now.cutCoil; want.cutOhms = now.cutOhms; want.cutCap = now.cutCap; }
    if (! built) want = valuesFor (k, midOn, lowOn);

    bool movedShelves = ! built, movedMid = ! built, movedCut = ! built;
    const auto slide = [step, this] (double& have, double to, bool& moved)
    {
        if (have == to) return;
        if (! built || std::abs (have - to) <= 1.0e-4 * std::abs (to)) have = to;
        else have += step * (to - have);
        moved = true;
    };
    const auto take = [] (double& have, double to, bool& moved) { if (have != to) { have = to; moved = true; } };
    take (now.high, want.high, movedShelves);
    take (now.low, want.low, movedShelves);
    slide (now.lowCap, want.lowCap, movedShelves);
    take (now.mid, want.mid, movedMid);
    slide (now.midCoil, want.midCoil, movedMid);
    slide (now.midOhms, want.midOhms, movedMid);
    slide (now.midCap, want.midCap, movedMid);
    slide (now.midHz, want.midHz, movedMid);
    slide (now.cutCoil, want.cutCoil, movedCut);
    slide (now.cutOhms, want.cutOhms, movedCut);
    slide (now.cutCap, want.cutCap, movedCut);
    if (movedShelves) { describeShelves (shelves, now, rate); shelves.finish (1.0 / rate); }
    if (movedMid)     { describeMid (presence, now, rate);    presence.finish (1.0 / rate); }
    if (movedCut)     { describeCut (cut, now);               cut.finish (1.0 / rate); }
    built = true;

    const bool cutWanted = k.cutPlace > 0;
    if (! cutWanted && cutMix <= 0.0)
        cut.clear();

    const double gainWanted = std::pow (10.0, 0.05 * (5.0 * value (gainAt) - 10.0));
    const double out = std::pow (10.0, 0.05 * value (outAt));
    const bool autoLevel = value (autoAt) > 0.5f;
    const double eqWanted = value (eqlAt) > 0.5f ? 1.0 : 0.0;
    const double turnWanted = value (phaseAt) > 0.5f ? -1.0 : 1.0;
    const double fade = 1.0 / (0.010 * rate);
    // The red knob's steps glide too (about 5 ms), so a step is never a click.
    const bool gainMoves = std::abs (gainWanted - gainNow) > 1.0e-4 * gainWanted;
    const double gainStep = gainMoves ? std::pow (gainWanted / gainNow, step / (double) n) : 1.0;

    for (int i = 0; i < n; ++i)
    {
        eqMix += std::clamp (eqWanted - eqMix, -fade, fade);
        cutMix += std::clamp ((cutWanted ? 1.0 : 0.0) - cutMix, -fade, fade);
        turn += std::clamp (turnWanted - turn, -2.0 * fade, 2.0 * fade);
        if (gainMoves) gainNow *= gainStep;
        const double level = turn * out * (autoLevel ? 1.0 / gainNow : 1.0);
        for (int c = 0; c < numCh; ++c)
        {
            const double x = ironIn.tick ((double) ch[c][i], c) * gainNow;
            double y = x;
            if (eqMix > 0.0)
            {
                double e = x;
                if (cutMix > 0.0)
                    e += cutMix * (cut.tick (c, e) * cutMakeUp - e);
                e = presence.tick (c, shelves.tick (c, e));
                y += eqMix * (e - x);
            }
            y = circuit::stage (y, ampEven, ampLimit);
            y = ironOut.tick (y, c);
            ch[c][i] = (float) (y * level);
        }
    }
    if (! gainMoves) gainNow = gainWanted;
    shelves.settle();
    presence.settle();
    cut.settle();
}

} // namespace gigrig::fx
