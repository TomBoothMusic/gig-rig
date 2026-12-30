#pragma once

#include "../Effect.h"

namespace gigrig::fx
{

/** The parts of the 1997 compact tremolo pedal, from its factory drawing: every figure below is on the drawing (two
    copies of it and a part-by-part write-up agree) or is said to be ours. docs/effects.md, "The tremolo pedal, from the
    circuit".

    How the pedal works:
      - The sound goes through a follower, a resistor that turns it into a current (10k), a gain cell whose output
        current is that current times its control voltage over 2 volts, and an amplifier that turns the current back
        into a voltage through 22k: the level is 2.2 times the control voltage over 2 volts.
      - The oscillator is an integrator and a comparator: a triangle between two switch points. Rate (100k, linear) is a
        divider on the comparator's output into the integrator's 56k, with 10k under it.
      - Wave (100k, audio) is the feedback of an inverting stage after the triangle: gain 0.83 with the knob down (the
        triangle passes), 9.2 with it up (the triangle is driven into the amplifier's limits: a square). The triangle
        does not sit round that stage's middle, so the square is longer up than down.
      - A last stage shrinks the wave to 0.15 and places it; Depth (100k, linear) picks a point between that wave and
        a steady 5.5 volt line; 100k and 0.1 uF (with 1M to the middle line) round the edges on the way to the gain
        cell's control pin, which is why a square does not click, and why at the fastest Rate it never quite reaches
        silence.
      - A 0.027 uF capacitor after the gain cell makes the pedal's low cut, about 83 Hz. */
namespace wavetrem
{
    // ---- the lines the stages stand on (the drawing's dividers) ----
    constexpr double middleVolts    = 4.49;         // half the 9 volt supply: the sound's middle and the gain cell's zero
    constexpr double steadyVolts    = 5.525;        // the "5.5 V" line the Depth pot hangs from

    // ---- the oscillator ----
    constexpr double timingFarads   = 0.5e-6;       // two 1 uF back to back
    constexpr double integratorOhms = 56.0e3;
    constexpr double ratePotOhms    = 100.0e3;      // linear
    constexpr double rateStopOhms   = 10.0e3;       // under the pot: it sets the slowest speed
    constexpr double triangleLow    = 3.2;          // the comparator's two switch points (the write-up's figures for the
    constexpr double triangleHigh   = 7.8;          // drawing's 33k, 47k, 330k and 100k round it)
    constexpr double comparatorSwing = 2.576;       // OURS: the comparator's output either side of the middle line, set so the
                                                    // fastest speed is the write-up's ten a second (the amplifier's own limits decide it)

    // ---- the wave stage and the one after it ----
    constexpr double waveInOhms     = 12.0e3;
    constexpr double waveStopOhms   = 10.0e3;       // in series with the Wave pot in the feedback
    constexpr double wavePotOhms    = 100.0e3;      // audio
    constexpr double ampLowVolts    = 1.3;          // OURS: how near its supply this kind of amplifier swings (typical of the type)
    constexpr double ampHighVolts   = 7.7;
    constexpr double shrink         = 0.15;         // 1.5k over 10k
    constexpr double placeVolts     = 4.904;        // the last stage's own divider (15k and 10k between the two lines)

    // ---- Depth and the control pin ----
    constexpr double depthPotOhms   = 100.0e3;      // linear
    constexpr double controlOhms    = 100.0e3;      // from the Depth wiper to the control pin
    constexpr double controlLeakOhms = 1.0e6;       // from the pin to the middle line
    constexpr double controlFarads  = 100.0e-9;

    // ---- the sound's own road ----
    constexpr double cellVolts      = 2.0;          // the gain cell passes its input current times control volts over this
    constexpr double inOhms         = 10.0e3;       // the sound into a current
    constexpr double backOhms       = 22.0e3;       // and back into a voltage
    constexpr double followers      = 0.861;        // OURS: what the two followers lose, set so Depth at 0 is the write-up's 1 dB under the guitar
    constexpr double lowCutFarads   = 27.0e-9;
    constexpr double lowCutOhms     = 71.4e3;       // 100k, 1M and 330k side by side after it
    constexpr double inCutHz        = 3.4;          // the input capacitor (0.047 uF and 1M)

    /** An audio pot's law (ours: a tenth of the track at half way). */
    double audioLaw (double turn) noexcept;
    /** The oscillator's speed at a Rate setting (0 to 10): about 0.8 to 10 times a second. */
    double hertzAt (double rateKnob) noexcept;
    /** The wave stage's gain at a Wave setting (0 to 10): 0.83 to 9.2. */
    double waveGainAt (double waveKnob) noexcept;
    /** The oscillator's output for a triangle voltage: through the wave stage and the one that shrinks and places it. */
    double waveVolts (double triangleVolts, double waveGain) noexcept;
    /** What the control pin settles at for a voltage on the oscillator's output and a Depth setting (0 to 10), over the middle line. */
    double controlVolts (double oscillatorVolts, double depthKnob) noexcept;
    /** How long the control pin takes to follow, at a Depth setting. */
    double controlSeconds (double depthKnob) noexcept;
    /** The level for a control voltage (1 = as loud as the guitar came in). */
    double levelFor (double control) noexcept;
    /** The low cut's corner. */
    double lowCutHz() noexcept;
}

/** "wavetrem": the 1997 compact tremolo pedal, from its circuit (30 Dec 2026, Tom: a second tremolo flavour beside the
    amp's own Vibrato, for the acoustic chain and anywhere else). Controls are the pedal's own: Rate, Wave, Depth
    (0 to 10). Level is ours (the pedal has none, and is known for sounding quieter when it is on): it sits on the
    plain strip, and at 0 dB the pedal is as its circuit makes it. No delay. */
class WaveTrem final : public Effect
{
public:
    WaveTrem();
    std::string typeId() const override         { return "wavetrem"; }
    SideRule sideRule() const noexcept override { return SideRule::rides; }     // a level and a filter: a side signal goes through as a second channel

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pRate, pWave, pDepth, pLevel;
    double triangle = wavetrem::triangleHigh;   // the integrator's output, volts
    double direction = -1.0;                    // which way it is ramping
    double control = 0.0;                       // the control pin, volts over the middle line
    bool settled = false;                       // false until the control pin has been put where it rests
    OnePole lowCut, inCut;
};

} // namespace gigrig::fx
