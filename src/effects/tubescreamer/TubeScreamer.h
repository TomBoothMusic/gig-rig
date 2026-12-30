#pragma once

#include "../Effect.h"
#include "../Oversampler.h"
#include "../circuit/Circuit.h"

#include <complex>

namespace gigrig::fx
{

/** "ts": in the style of the Ibanez TS808 / TS9 Tube Screamer.

    How it works, as in the pedal: the clipping amp only boosts what is above about 720 Hz
    (the 4.7k resistor and 0.047 uF capacitor), and its diodes round that boosted part off.
    The clean signal is added back underneath, which gives the famous mid hump with a tight
    low end. Then a fixed 723 Hz roll-off and the tone control, then the level.

    Settings: drive, tone, level, plus "low end" (the 720 Hz corner moved down towards
    250 Hz for a fuller sound, a common modification; 0 = stock).

    The tone stage from the circuit (30 Dec 2026, Tom: every pedal as close to the original as it can be;
    docs/effects.md, "The green overdrive's tone stage, from the circuit"). The clipping stage above follows the
    circuit; the tone stage after it was a fixed roll-off and a shelf picked by ear. The switch "circuit" (Circuit)
    puts the pedal's own in its place, part by part with the values of the published schematic (circuit::Net):
    1k from the clipping stage to the second amplifier's + input with 0.22 uF to ground there (the 723 Hz roll-off)
    and 10k to the bias; the 20k Tone pot strung between the amplifier's two inputs, its wiper to ground through
    220 ohms and 0.22 uF; 1k from the output back to the - input; then 1 uF into the 100k Level pot. Tone down, the
    wiper's network is one more roll-off across the + input; Tone up, it is in the feedback and lifts the top back.
    **Off (how it starts, and how every preset and song saved before it reads) is the tone stage of every build
    before, sample for sample** (a check against a kept copy of that code). The switch dips the sound for a few
    milliseconds as it changes, so it never clicks. Level stays in dB; +11.4 dB is where the real Level knob is
    full up. Ids: never rename, only add at the end. */
class TubeScreamer final : public Effect
{
public:
    TubeScreamer();
    std::string typeId() const override             { return "ts"; }
    int latencySamples() const noexcept override    { return os.latencySamples(); }

    /** For the checks, never the sound thread: the circuit tone stage's true analog answer at one frequency, from
        the clipping stage's output to the top of the Level pot (the Tone knob 0 to 1). */
    static std::complex<double> toneResponse (double hz, double toneKnob);
    /** How far along its track the Tone pot's wiper is with the knob at 0 to 1 (slow near both ends, quick through the middle). */
    static double toneTaper (double knob) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void update();

    static void describeTone (circuit::Net& net, double wiper, double rate);
    static void describeOutput (circuit::Net& net);

    int pDrive, pTone, pLevel, pLow, pCircuit;
    Oversampler os;
    OnePole clipHp, clipLp;     // inner rate
    OnePole fixedLp;            // base rate
    Biquad toneShelf, outHp;
    float level = 1.0f, gain = 1.0f;
    // The circuit tone stage (base rate), and the short dip that covers a change of the switch.
    circuit::Net toneNet, outNet;
    bool byCircuit = false;
    float dip = 1.0f, dipStep = 0.0f;
    int dipping = 0;                // 0 steady, 1 on the way down (the old road still playing), 2 on the way back up
};

} // namespace gigrig::fx
