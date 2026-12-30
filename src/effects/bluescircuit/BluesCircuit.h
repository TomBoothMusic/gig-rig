#pragma once

#include "../Effect.h"
#include "../Oversampler.h"
#include "../circuit/Circuit.h"
#include "Works.h"

#include <array>
#include <complex>

namespace gigrig::fx
{

/** "bluescircuit": the blue overdrive of 1995, worked out from its circuit (30 Dec 2026, Tom: the first copy, `bd`,
    clipped well but sounded muddy, and he was mending it with an EQ; docs/effects.md, "The blue overdrive, from the
    circuit").

    The pedal, in the order the sound meets it:
      - two capacitors on the way in (far below the guitar's lowest note);
      - the first gain stage: an amplifier made of three transistors, not a chip, whose gain is full only above about
        700 Hz (1.5k and 0.15 uF in its feedback), so low notes reach the clipping much weaker than high ones;
      - a fixed tone network like a guitar amplifier's between the stages, and two pairs of diodes to ground;
      - the second gain stage, the same three transistors, with full gain down to 70 Hz;
      - a treble cut, the Tone control (it works only above about 1 kHz and never adds bass) and Level;
      - an output amplifier with a narrow lift of about 6 dB near 125 Hz, made by one transistor acting as a coil.
    Gain is two pots on one shaft, one in each stage's feedback.

    The overdrive is the two three-transistor amplifiers running out of room: each can swing nearly from 0 to its
    8 volts, has little gain to spare, and bends before it flattens. They are not replaced by a curve here. Each
    stage is its three transistors with every part round them AND everything that hangs on its output, solved together
    every sample (bluescircuit::Works: the capacitors by the trapezoid rule, the transistors and diodes by Newton's
    method). Both stages run at twice the rig's rate (four times at 44.1 or 48 kHz); the parts before and after them,
    which bend nothing, are circuit::Net at the rig's rate.

    Where every value comes from, and which are ours, is at the top of Works.h.
    Volts: 0.5 of full scale is a volt at the input, as every drive here.

    Settings, the pedal's own words, ranges and order: Level, Tone, Gain, 0 to 10 like its knobs. Ids: never rename. */
class BluesCircuit final : public Effect
{
public:
    BluesCircuit();
    std::string typeId() const override             { return "bluescircuit"; }
    int latencySamples() const noexcept override    { return os.latencySamples(); }
    double cpuBudgetPercent() const noexcept override   { return 14.0; }

    /** For the checks: the whole circuit's true analog answer to a sound too small to bend anything, at one
        frequency (knobs 0 to 1), and each piece of it. Not for the sound thread. */
    enum class Part { input, firstStage, secondStage, output, whole,
                      firstAmp, secondAmp };      // the two three-transistor amplifiers alone, at their own outputs
    static std::complex<double> analogResponse (Part part, double hz, double level, double tone, double gain);
    /** The most steps of Newton's method any sample has taken since the last reset (the checks watch it). */
    int worstSteps() const noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void update();

    static void describeInput (circuit::Net& net);
    static void describeOutput (circuit::Net& net, double rate);

    int pLevel, pTone, pGain;
    Oversampler os;
    circuit::Net in, out;
    bluescircuit::first::Worked firstWorked;
    bluescircuit::second::Worked secondWorked;
    bluescircuit::Rest<bluescircuit::StageAndDiodes, bluescircuit::first::N, bluescircuit::first::S> firstRest;
    bluescircuit::Rest<bluescircuit::StageOnly, bluescircuit::second::N, bluescircuit::second::S> secondRest;
    std::array<bluescircuit::FirstStage, 2> firstStage {};
    std::array<bluescircuit::SecondStage, 2> secondStage {};
};

} // namespace gigrig::fx
