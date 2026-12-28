#pragma once

#include "../Effect.h"
#include "../circuit/Circuit.h"

#include <array>

namespace gigrig::fx
{

/** "consoleeq": the console channel equaliser (28 Dec 2026, Tom's ask for a second and third kind of channel EQ;
    docs/effects.md, "The two studio equalisers"). A copy of the three-band equaliser of the British transistor
    recording console of 1970: every stage a single-ended (class A) transistor amplifier, a transformer at each end,
    and coils in the middle band and the high-pass filter.

    Built from the unit's published figures and from an open drawing of its equaliser made "as close to the original
    schematics as possible", with the original's coil values. The circuit itself is played (circuit::Net):

      - HIGH: a shelf at 12 kHz, 16 dB each way.
      - MID (the "presence" band): a bell at 0.36, 0.7, 1.6, 3.2, 4.8 or 7.2 kHz, 18 dB each way, made by a coil and
        a capacitor. It is broad at small settings and narrows as it is turned up, and the two top places are
        narrower than the rest: both are the unit's own.
      - LOW: a shelf at 35, 60, 110 or 220 Hz. Full is 16 on the knob and 18 to 21 dB right at the bottom, as the
        circuit gives; a shelf turned up dips a little just above itself, and a cut lifts a little there.
      - A high-pass filter at 50, 80, 160 or 300 Hz, 18 dB an octave, with the small lift above the corner its coil
        gives it at 300.
      - Each frequency switch has an Off place, which is that band's knob at its middle. EQL takes the equaliser
        and the filter out and leaves the amplifiers and transformers in; the phase key turns the signal over.
      - The red knob is the line input's sensitivity in 5 dB steps, marked as the unit marks it: -20 is 20 dB of
        gain, +10 is 10 dB less. It is how hard the unit is driven.

    The knobs read in dB: HIGH at 12 kHz and MID at the top of its bell are true dB; the pots' law (little happens
    near the middle, most near the ends) is taken out so a figure means what it says.

    The amplifiers and transformers: circuit::Iron at each end and circuit::stage for the output amplifier, set to
    the published figures with full scale taken as +24 dBu: under 0.1% distortion at +20 dBu in the middle of the
    spectrum, more at the bottom where the transformers work, and giving way gently from about +26 dBu.

    Not the unit's (they sit on the strip under its face): Auto (on: the output takes back what the red knob adds,
    so the knob changes the colour and not the level) and Out.

    It adds no delay. Ids are saved in acts, presets and songs: never rename, only add at the end. */
class ConsoleEq final : public Effect
{
public:
    ConsoleEq();
    std::string typeId() const override                 { return "consoleeq"; }

    /** A chain's stereo part goes through it on two more copies of the circuit, left and right (Effect.h, makeSideTwin):
        the sound itself is the samples it always was. */
    SideRule sideRule() const noexcept override         { return SideRule::rides; }

    struct Knobs
    {
        double high = 0.0, mid = 0.0, low = 0.0;        // dB as the screen has them
        int midPlace = 3, lowPlace = 3, cutPlace = 0;   // 0 = Off
    };

    /** What the real circuit does at one frequency with the knobs so, in dB. Not for the sound thread. */
    static double circuitDb (const Knobs&, double hz);

    static constexpr int numMid = 6, numLow = 4, numCut = 4;
    static double midHz (int place) noexcept;           // place 1 ... numMid
    static double lowHz (int place) noexcept;
    static double cutHz (int place) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    std::unique_ptr<Effect> makeSideTwin() const override   { return std::make_unique<ConsoleEq>(); }
    void copyStateTo (Effect& twin) const noexcept override;

    struct Values
    {
        double high = 0.5, low = 0.5, mid = 0.5;                    // each pot's wiper, 0 to 1 (0.5 = flat)
        double lowCap = 47.0e-9;
        double midCoil = 0.45, midOhms = 35.0, midCap = 22.0e-9, midHz = 1600.0;
        double cutCoil = 7.0, cutOhms = 800.0, cutCap = 0.47e-6;
    };
    static Values valuesFor (const Knobs&, double midOn, double lowOn) noexcept;
    static void describeShelves (circuit::Net&, const Values&, double rate) noexcept;
    static void describeMid (circuit::Net&, const Values&, double rate) noexcept;
    static void describeCut (circuit::Net&, const Values&) noexcept;

    int gainAt, highAt, midAt, midFreqAt, lowAt, lowFreqAt, hpfAt, eqlAt, phaseAt, autoAt, outAt;

    circuit::Net shelves, presence, cut;
    circuit::Iron ironIn, ironOut;
    Values now;
    double midOn = 1.0, lowOn = 1.0;                    // gliding: 0 at a switch's Off place
    double eqMix = 1.0, cutMix = 0.0, turn = 1.0;       // gliding: EQL, the filter in, the phase key
    double gainNow = 1.0;
    bool built = false;
};

} // namespace gigrig::fx
