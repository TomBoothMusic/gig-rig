#pragma once

#include "../Effect.h"
#include "FetLimiterCircuit.h"

namespace gigrig::fx
{

/** "comp": a studio FET compressor in the spirit of the 1176 Rev E "blackface", the one Tom
    knows from the Purified Audio 1176.

    Like the real one, the threshold is fixed: turning Input up pushes the guitar harder into
    the compressor, and Output sets the level after it. Attack and Release are numbered 1 to 7
    as on the front panel, and 7 is the FASTEST (attack 20 microseconds to 800, release 50 ms
    to 1.1 s). Ratio buttons 4, 8, 12, 20 and "All" (all four buttons in: harder, with the
    aggressive, slightly dirty character that trick is known for). Mix blends the dry guitar
    back in (parallel compression); 100% is the plain 1176.

    The release is program dependent, as on the hardware: it lets go quickly after a short
    peak and more slowly after a long squeeze. A little FET colour comes in with the gain
    reduction. Its meter shows the gain reduction in dB, like the 1176's VU in GR mode.

    The switch "circuit" (Circuit, on the strip; 30 Dec 2026, Tom: as close to the real unit as it can be;
    docs/effects.md, "The FET limiter, from the circuit"). On, everything above is replaced by the unit's own
    gain reduction loop (FetLimiterCircuit.h): the sound through a 27k resistor and a field-effect transistor to
    ground, the detector fed from AFTER the transistor (feedback), its two diodes charging one 0.22 uF capacitor
    through the Attack control and Release emptying it. The ratio buttons no longer pick a curve: they pick how
    much the detector hears and how far its diodes are held back, and the curve, the knee, the way the attack is
    quicker for a bigger jump and the release slower from deep reduction are what the loop then does. The
    transistor's own colour (a second harmonic, more the harder it works, and a third when Release is fast enough
    to follow single swings of a low note), the output stage's and the output transformer's low end come with it.
    OFF, HOW IT STARTS AND HOW EVERY PRESET AND SONG SAVED BEFORE IT READS, IS THE COMPRESSOR OF EVERY BUILD
    BEFORE, SAMPLE FOR SAMPLE (a check holds it against a kept copy of the old code). A compressor newly added
    to a chain is given the switch on in so many words (SlotModel::fresh). */
class Comp1176 final : public Effect
{
public:
    Comp1176();
    std::string typeId() const override         { return "comp"; }
    SideRule sideRule() const noexcept override { return SideRule::follows; }     // Effect.h: a side signal from an earlier stereo effect in the chain
    bool hasMeter() const noexcept override     { return true; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    float runBefore (float* const* ch, int numCh, int n) noexcept;      // the compressor of every build before: never change it
    float runCircuit (float* const* ch, int numCh, int n) noexcept;
    void clearCircuit() noexcept;

    int pInput, pOutput, pAttack, pRelease, pRatio, pMix, pListenCut, pCircuit;
    ListenCut listen;          // SC HPF: a low cut on what the detector hears, never on the sound
    double env = 0.0;          // detected level, linear
    double grFast = 0.0, grSlow = 0.0;   // gain reduction in dB (positive = turned down), two release stages
    double meterDb = 0.0;
    std::array<double, maxChannels> dcX {}, dcY {};
    double dcCoeff = 0.0;

    // The circuit (only worked on while the switch is on, or while the two fade over).
    fetlimiter::Loop loop;
    ListenCut listenLoop;                           // SC HPF inside the loop: on what the detector hears after the transistor
    double heardLess = 0.0;                         // what that low cut took off, a sample ago (volts at the diodes)
    double hears = 0.0;                             // volts at the diodes per volt on the transistor (this button's)
    std::array<double, maxChannels> ironX {}, ironY {};     // the output transformer's low end
    double ironCoeff = 0.0;
    float blend = 0.0f, blendStep = 0.0f;           // 0 = the compressor of before, 1 = the circuit; moves only at a change of the switch
};

} // namespace gigrig::fx
