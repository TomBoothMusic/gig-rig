#pragma once

#include "../Effect.h"
#include "../Oversampler.h"
#include "../circuit/Circuit.h"

#include <array>

namespace gigrig::fx
{

/** "horseman": the early-1990s "transparent" overdrive with the gold case, worked out from its circuit (29 Dec 2026,
    Tom: our first copy, `klon`, never sounded right to him; docs/effects.md, "The gold overdrive, from the circuit").

    The circuit, part by part with the values of the published schematic and of an open analysis of it (sources in
    the guide): an input buffer; then three roads from the same point, summed by an inverting amplifier that runs on
    27 volts:
      - the gain stage: a network before an amplifier on 9 volts (C3, R6 with C5, the first half of the dual Gain pot,
        R10, R11 with C7, R12 with C8), then two germanium diodes to ground behind 1k (R13), fed and taken through
        1 uF capacitors (C9, C10) and 47k into the summing point;
      - feed-forward 1: R7 and C16 off the gain stage's input, through 15k (R19): the low end, clean;
      - feed-forward 2: a clean copy through a network round the second half of the Gain pot (R5 with C4, R8, R9 with
        C6, R15 to R18, C11, C12), which turns down as the first half turns the drive up: the "two knobs on one shaft".
    The summing amplifier (R20 392k with C13 820p) rolls the top off above 495 Hz; then the active Treble control (an
    inverting shelf round a 10k pot, R21 to R24, C14) and the Output pot (10k, after C15, into 100k).

    The linear parts are solved as circuits (circuit::Net); the diodes and both capacitors round them are solved
    exactly every sample (Newton's method on the one node between them); the two amplifiers give out at their supply
    rails, gently. Everything up to the summing amplifier runs at twice the rate (four times at 44.1 or 48 kHz), the
    tone and output stages at the rig's rate. Volts: 0.5 of full scale is a volt at the input, as every drive here.

    Settings, the pedal's own words and ranges: Gain, Treble, Output, 0 to 10 like its knobs. Ids: never rename. */
class Horseman final : public Effect
{
public:
    Horseman();
    std::string typeId() const override             { return "horseman"; }
    int latencySamples() const noexcept override    { return os.latencySamples(); }

    /** For the checks: the true analog answer of each linear part at one frequency, at the settings now held
        (gain, treble and output 0 to 1). Not for the sound thread. */
    enum class Part { gainStage, feedForward1, feedForward2, tone, output };
    std::complex<double> analogResponse (Part part, double hz, double gain, double treble, double output) const;
    /** One sample of the diode stage alone, from a fresh start, for the checks (volts in, current out). */
    static double diodeCurrentAtDc (double volts);

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void update();

    static void describeGainStage (circuit::Net& net, double gain, double inner, bool takeFeedForward1);
    static void describeFeedForward2 (circuit::Net& net, double gain);
    static void describeTone (circuit::Net& net, double treble, double rate);
    static void describeOutput (circuit::Net& net, double level);

    int pGain, pTreble, pOutput;
    Oversampler os;
    circuit::Net amp, ff1, ff2, tone, out;

    // The diode stage's two capacitors, per channel (trapezoid rule: what each carries over to the next sample).
    struct Clip { double j9 = 0.0, j10 = 0.0, vx = 0.0; };
    std::array<Clip, 2> clip {};
    double g9 = 1.0, g10 = 1.0;                         // 2C/T for C9 and C10 at the inner rate
    // The summing amplifier: R20 with C13, one pole, at the inner rate.
    std::array<double, 2> sumZ {};
    double sumB = 0.0, sumA = 0.0;
};

} // namespace gigrig::fx
