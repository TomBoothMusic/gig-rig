#pragma once

#include "../Effect.h"
#include "../circuit/Circuit.h"

#include <array>

namespace gigrig::fx
{

/** "programeq": the passive program equaliser (28 Dec 2026, Tom's ask for a second and third kind of channel EQ;
    docs/effects.md, "The two studio equalisers"). A copy of the valve program equaliser of the 1950s that every
    studio has had since: a network of resistors, capacitors and one coil that only ever LOSES level, and a valve
    amplifier after it that puts back what the network takes (about 22 dB) and adds a little of itself.

    Built from the original's own manual: its circuit diagram and parts list, the factory's dial charts (how many dB
    each number on a dial gives) and its family of curves. The circuit itself is played (circuit::Net), not a set of
    filters made to look like it, so everything the unit is known for comes by itself:

      - LOW FREQUENCY: BOOST and ATTEN are two knobs on one frequency switch (CPS 20, 30, 60, 100), and they are
        not opposites. The cut reaches higher than the boost, so both turned up together give a lift at the bottom
        with a dip above it: the well-known trick for a kick or a bass.
      - HIGH FREQUENCY: BOOST is a bell made by the coil (KCS 3, 4, 5, 8, 10, 12, 16), BANDWIDTH takes it from sharp
        (0) to broad (10); broad is also about 8 dB lower, as on the unit, because the knob is a resistor in line
        with the coil.
      - ATTEN is a high shelf cut, with ATTEN SEL (5, 10, 20) choosing where it starts.
      - IN / OUT takes the network out and leaves the amplifier in, as the unit's switch does.

    The dials run 0 to 10 like the unit's. The two low knobs follow the factory's charts (they are "audio" pots:
    most of their work is in the top half of the dial); the others are plain pots, and the circuit then gives the
    charts' figures by itself (a check).

    The amplifier: an input and an output transformer (circuit::Iron) and a valve stage (circuit::stage), set to
    the manual's figures with full scale taken as +24 dBu: 0.15% distortion at +10 dBm, mostly second harmonic,
    growing with level, and no more than about +21 dBm out.

    Not the unit's (they sit on the strip under its face): HPF, Drive (how hard the amplifier is driven, given back
    after it, so only the colour changes) and Out.

    It adds no delay. Ids are saved in acts, presets and songs: never rename, only add at the end. */
class ProgramEq final : public Effect
{
public:
    ProgramEq();
    std::string typeId() const override                 { return "programeq"; }

    /** A chain's stereo part goes through it on two more copies of the circuit, left and right (Effect.h, makeSideTwin):
        the sound itself is the samples it always was. */
    SideRule sideRule() const noexcept override         { return SideRule::rides; }

    /** The dials, as the screen has them. */
    struct Dials
    {
        double lowBoost = 0.0, lowAtten = 0.0;          // 0 to 10
        int cps = 1;                                    // place in 20, 30, 60, 100
        double highBoost = 0.0, bandwidth = 5.0;        // 0 to 10
        int kcs = 2;                                    // place in 3, 4, 5, 8, 10, 12, 16
        double highAtten = 0.0;                         // 0 to 10
        int attenSel = 1;                               // place in 5, 10, 20
    };

    /** What the real circuit does at one frequency with the dials so, in dB against the unit set flat: the truth
        the checks hold the sound to. Not for the sound thread. */
    static double circuitDb (const Dials&, double hz);

    static constexpr int numCps = 4, numKcs = 7, numSel = 3;
    static double cpsHz (int place) noexcept;
    static double kcsHz (int place) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    std::unique_ptr<Effect> makeSideTwin() const override   { return std::make_unique<ProgramEq>(); }
    void copyStateTo (Effect& twin) const noexcept override;

    /** The parts' values for one moment: what the dials and switches come to. */
    struct Values
    {
        double lowBoost = 0.0, lowAtten = 0.0, highBoost = 0.0, bandwidth = 0.5, highAtten = 0.0;   // each pot's share of its resistance
        double boostCap = 0.0, cutCap = 0.0, bellCap = 0.0, bellCoil = 0.0, shelfCap = 0.0, bellHz = 5000.0, shelfHz = 5000.0;
    };
    static Values valuesFor (const Dials&) noexcept;
    static void describe (circuit::Net&, const Values&, double rate) noexcept;

    int lowBoostAt, lowAttenAt, cpsAt, highBoostAt, bandwidthAt, kcsAt, highAttenAt, attenSelAt, inAt, hpfAt, driveAt, outAt;

    circuit::Net net;
    circuit::Iron ironIn, ironOut;
    Biquad lowCut;
    Values now;
    double madeUp = 1.0;                // what the amplifier puts back: the network's loss when flat
    double inMix = 1.0, cutMix = 0.0;   // gliding: the network in, the strip's HPF in
    float lastHpf = -1.0f;
    bool built = false;
};

} // namespace gigrig::fx
