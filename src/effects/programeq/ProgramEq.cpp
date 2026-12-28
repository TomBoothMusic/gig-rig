#include "ProgramEq.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    // The parts, from the original's circuit diagram and parts list.
    constexpr double sourceOhms = 300.0;            // the input transformer's winding and its 620 ohm load, as the network sees them
    constexpr double coilOhms = 150.0;              // the coil's own resistance
    constexpr double boostPot = 10.0e3, cutPot = 100.0e3, bellPot = 10.0e3, widthPot = 2.5e3, shelfPot = 1.0e3;

    constexpr std::array<double, 4> cpsList      { 20.0, 30.0, 60.0, 100.0 };
    constexpr std::array<double, 4> boostCaps    { 1.83e-6, 1.15e-6, 550.0e-9, 330.0e-9 };
    constexpr std::array<double, 4> cutCaps      { 68.0e-9, 39.0e-9, 20.2e-9, 12.0e-9 };
    constexpr std::array<double, 7> kcsList      { 3000.0, 4000.0, 5000.0, 8000.0, 10000.0, 12000.0, 16000.0 };
    constexpr std::array<double, 7> bellCaps     { 18.0e-9, 18.0e-9, 15.0e-9, 8.2e-9, 8.2e-9, 5.6e-9, 3.3e-9 };
    constexpr std::array<double, 7> bellCoils    { 150.0e-3, 82.0e-3, 68.0e-3, 47.0e-3, 33.0e-3, 33.0e-3, 27.0e-3 };
    constexpr std::array<double, 3> selList      { 5000.0, 10000.0, 20000.0 };
    constexpr std::array<double, 3> shelfCaps    { 288.0e-9, 136.0e-9, 68.0e-9 };

    // The two low pots are "audio" pots. These are each one's share of its resistance at dial 0, 1 ... 10, worked
    // out so that the circuit gives what the factory's dial charts give (boost 1, 2, 3.2, 4.6, 6.5, 8.5, 10.5, 12,
    // 12.9, 13.5 dB; cut 0.2, 0.4, 0.8, 2, 4.2, 7, 9.8, 12.8, 15.5, 17.5 dB), at 30 cycles on the 30 CPS place.
    constexpr std::array<double, 11> boostTaper { 0.0, 0.0109, 0.0233, 0.0408, 0.0657, 0.1106, 0.1810, 0.3012, 0.4789, 0.6982, 1.0 };
    constexpr std::array<double, 11> cutTaper   { 0.0, 0.0028, 0.0056, 0.0116, 0.0311, 0.0748, 0.1502, 0.2575, 0.4299, 0.6809, 1.0 };

    double along (const std::array<double, 11>& taper, double dial) noexcept
    {
        const double d = std::clamp (dial, 0.0, 10.0);
        const int i = std::min (9, (int) d);
        return taper[(size_t) i] + (taper[(size_t) i + 1] - taper[(size_t) i]) * (d - i);
    }

    // The amplifier. Full scale is +24 dBu, so +10 dBm is 0.2 and +21 dBm about 0.71.
    constexpr double valveEven = 0.015;             // 0.15% second harmonic at +10 dBm
    constexpr double valveLimit = 0.75;

    // The network's nodes.
    enum { nSource = 1, nIn, nWiper, nBellA, nBellB, nA, nShelfWiper, nShelfCap, nCutWiper, nOut, nX, numNodes = nX };
}

double ProgramEq::cpsHz (int place) noexcept        { return cpsList[(size_t) std::clamp (place, 0, numCps - 1)]; }
double ProgramEq::kcsHz (int place) noexcept        { return kcsList[(size_t) std::clamp (place, 0, numKcs - 1)]; }

ProgramEq::Values ProgramEq::valuesFor (const Dials& d) noexcept
{
    Values v;
    const auto cps = (size_t) std::clamp (d.cps, 0, numCps - 1);
    const auto kcs = (size_t) std::clamp (d.kcs, 0, numKcs - 1);
    const auto sel = (size_t) std::clamp (d.attenSel, 0, numSel - 1);
    v.lowBoost = along (boostTaper, d.lowBoost);
    v.lowAtten = along (cutTaper, d.lowAtten);
    v.highBoost = std::clamp (d.highBoost, 0.0, 10.0) / 10.0;
    v.bandwidth = std::clamp (d.bandwidth, 0.0, 10.0) / 10.0;
    v.highAtten = std::clamp (d.highAtten, 0.0, 10.0) / 10.0;
    v.boostCap = boostCaps[cps];
    v.cutCap = cutCaps[cps];
    v.bellCap = bellCaps[kcs];
    v.bellCoil = bellCoils[kcs];
    v.bellHz = kcsList[kcs];
    v.shelfCap = shelfCaps[sel];
    v.shelfHz = 0.5 * selList[sel];
    return v;
}

void ProgramEq::describe (circuit::Net& net, const Values& v, double rate) noexcept
{
    const double bellCapK = rate > 0.0 ? circuit::warpCap (v.bellHz, rate) : 1.0;
    const double bellCoilK = rate > 0.0 ? circuit::warpCoil (v.bellHz, rate) : 1.0;
    const double shelfK = rate > 0.0 ? circuit::warp (v.shelfHz, rate) : 1.0;

    net.begin (numNodes);
    net.input (nSource);
    net.output (nOut);
    net.resistor (nSource, nIn, sourceOhms);
    // High BOOST: a pot from the input to A; from its wiper a capacitor, the coil and BANDWIDTH back to A.
    net.resistor (nIn, nWiper, bellPot * (1.0 - v.highBoost));
    net.resistor (nWiper, nA, bellPot * v.highBoost);
    net.capacitor (nWiper, nBellA, v.bellCap, bellCapK);
    net.coil (nBellA, nBellB, v.bellCoil, bellCoilK);
    net.resistor (nBellB, nA, widthPot * v.bandwidth + coilOhms);
    // High ATTEN: a pot from A to X; from its wiper 75 ohms and a capacitor to X.
    net.resistor (nA, nShelfWiper, shelfPot * (1.0 - v.highAtten));
    net.resistor (nShelfWiper, nX, shelfPot * v.highAtten);
    net.resistor (nShelfWiper, nShelfCap, 75.0);
    net.capacitor (nShelfCap, nX, v.shelfCap, shelfK);
    // Low ATTEN: a pot in line, with a capacitor across it; then 1 k to the output.
    net.resistor (nA, nCutWiper, cutPot * v.lowAtten);
    net.capacitor (nA, nCutWiper, v.cutCap);
    net.resistor (nCutWiper, nOut, 1.0e3);
    net.resistor (nOut, nX, 10.0e3);
    // Low BOOST: a pot from X to ground, with a capacitor across it.
    net.resistor (nX, 0, boostPot * v.lowBoost);
    net.capacitor (nX, 0, v.boostCap);
}

double ProgramEq::circuitDb (const Dials& d, double hz)
{
    circuit::Net flat, set;
    describe (flat, valuesFor (Dials {}), 0.0);
    describe (set, valuesFor (d), 0.0);
    return 20.0 * std::log10 (std::max (1.0e-12, std::abs (set.response (hz)) / std::abs (flat.response (1000.0))));
}

ProgramEq::ProgramEq()
{
    lowBoostAt  = addParam ("lowboost", "BOOST", "", 0.0f, 10.0f, 0.0f);
    lowAttenAt  = addParam ("lowatten", "ATTEN", "", 0.0f, 10.0f, 0.0f);
    cpsAt       = addChoice ("cps", "CPS", { "20", "30", "60", "100" }, 2);
    highBoostAt = addParam ("highboost", "BOOST", "", 0.0f, 10.0f, 0.0f);
    bandwidthAt = addParam ("bandwidth", "BANDWIDTH", "", 0.0f, 10.0f, 5.0f);
    kcsAt       = addChoice ("kcs", "KCS", { "3", "4", "5", "8", "10", "12", "16" }, 4);
    highAttenAt = addParam ("highatten", "ATTEN", "", 0.0f, 10.0f, 0.0f);
    attenSelAt  = addChoice ("attensel", "ATTEN SEL", { "5", "10", "20" }, 2);
    inAt        = addToggle ("eqin", "IN", true);

    ParamInfo hpf;
    hpf.id = "hpf"; hpf.label = "HPF"; hpf.unit = "Hz";
    hpf.min = 20.0f; hpf.max = 400.0f; hpf.def = 20.0f; hpf.minText = "Off";
    hpfAt       = addParam (hpf);
    driveAt     = addParam ("drive", "Drive", "dB", -12.0f, 12.0f, 0.0f);
    outAt       = addParam ("out", "Out", "dB", -12.0f, 12.0f, 0.0f);

    circuit::Net flat;
    describe (flat, valuesFor (Dials {}), 0.0);
    madeUp = 1.0 / std::max (1.0e-6, std::abs (flat.response (1000.0)));
}

void ProgramEq::onPrepare (double rate, int)
{
    ironIn.set (5.0, 25.0, rate);
    ironOut.set (6.0, 25.0, rate);
    built = false;
    lastHpf = -1.0f;
    onReset();
}

void ProgramEq::onReset() noexcept
{
    net.clear();
    ironIn.clear();
    ironOut.clear();
    lowCut.clear();
    inMix = value (inAt) > 0.5f ? 1.0 : 0.0;
    cutMix = value (hpfAt) > 20.5f ? 1.0 : 0.0;
}

void ProgramEq::copyStateTo (Effect& twin) const noexcept
{
    // Everything the circuit remembers and everything worked out from the dials: a twin then carries on as this one would.
    auto& t = static_cast<ProgramEq&> (twin);
    t.net = net;
    t.ironIn = ironIn;
    t.ironOut = ironOut;
    t.lowCut = lowCut;
    t.now = now;
    t.madeUp = madeUp;
    t.inMix = inMix;
    t.cutMix = cutMix;
    t.lastHpf = lastHpf;
    t.built = built;
}

void ProgramEq::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();

    Dials d;
    d.lowBoost = value (lowBoostAt);
    d.lowAtten = value (lowAttenAt);
    d.cps = (int) std::lround (value (cpsAt));
    d.highBoost = value (highBoostAt);
    d.bandwidth = value (bandwidthAt);
    d.kcs = (int) std::lround (value (kcsAt));
    d.highAtten = value (highAttenAt);
    d.attenSel = (int) std::lround (value (attenSelAt));
    const Values want = valuesFor (d);

    // A switch swaps one capacitor for another. Here the value slides there in a few milliseconds instead: the
    // same place a moment later, and no click.
    const double step = 1.0 - std::exp (-(double) n / (0.004 * rate));
    bool moved = ! built;
    const auto slide = [&moved, step, this] (double& have, double to)
    {
        if (have == to) return;
        if (! built || std::abs (have - to) <= 1.0e-4 * std::abs (to)) have = to;
        else have += step * (to - have);
        moved = true;
    };
    slide (now.boostCap, want.boostCap);
    slide (now.cutCap, want.cutCap);
    slide (now.bellCap, want.bellCap);
    slide (now.bellCoil, want.bellCoil);
    slide (now.bellHz, want.bellHz);
    slide (now.shelfCap, want.shelfCap);
    slide (now.shelfHz, want.shelfHz);
    const auto take = [&moved] (double& have, double to) { if (have != to) { have = to; moved = true; } };
    take (now.lowBoost, want.lowBoost);
    take (now.lowAtten, want.lowAtten);
    take (now.highBoost, want.highBoost);
    take (now.bandwidth, want.bandwidth);
    take (now.highAtten, want.highAtten);
    if (moved)
    {
        describe (net, now, rate);
        net.finish (1.0 / rate);
        built = true;
    }

    const float hpf = value (hpfAt);
    const bool cutWanted = hpf > 20.5f;
    if (cutWanted && hpf != lastHpf)
    {
        lowCut.highPass (rate, hpf, 0.7071);
        lastHpf = hpf;
    }
    if (! cutWanted && cutMix <= 0.0)
        lowCut.clear();

    const double drive = std::pow (10.0, 0.05 * value (driveAt));
    const double level = std::pow (10.0, 0.05 * value (outAt)) / drive;
    const double inWanted = value (inAt) > 0.5f ? 1.0 : 0.0;
    const double fade = 1.0 / (0.010 * rate);

    for (int i = 0; i < n; ++i)
    {
        inMix += std::clamp (inWanted - inMix, -fade, fade);
        cutMix += std::clamp ((cutWanted ? 1.0 : 0.0) - cutMix, -fade, fade);
        for (int c = 0; c < numCh; ++c)
        {
            double x = ch[c][i];
            if (cutMix > 0.0)
                x += cutMix * ((double) lowCut.run ((float) x, c) - x);
            x = ironIn.tick (x * drive, c);
            const double shaped = net.tick (c, x) * madeUp;
            double y = x + inMix * (shaped - x);
            y = circuit::stage (y, valveEven, valveLimit);
            y = ironOut.tick (y, c);
            ch[c][i] = (float) (y * level);
        }
    }
    net.settle();
}

} // namespace gigrig::fx
