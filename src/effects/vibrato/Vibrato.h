#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

#include <array>
#include <vector>

namespace gigrig::fx
{

/** "vibrato": true pitch vibrato: only the wobbled sound comes out, no dry.

    Two vibratos in one box, picked by the switch `circuit` (Circuit, on the strip under the face; 30 Dec 2026, Tom:
    "it would be good to make sure the vibrato sounds great ... I don't know how close our emulation is"):

    OFF, how the effect starts and how every preset and song saved before the switch reads: the first vibrato, a
    gently wobbling delay (half a millisecond at the least, up to 5 ms more), the samples of every build before (a
    check against a kept copy of that code in VibratoChecks.cpp).

    ON, which a vibrato newly put into a chain says (SlotModel::fresh): the compact pedal of 1982 as far as its
    published figures go (VibratoCircuit.h says which are published and which are ours). The sound is filtered, taken
    into a 1024-stage delay chip sample by sample at each turn of its clock, and comes out 512 turns later; the sine
    LFO moves the CLOCK, never where the delay is read, so the delay at any moment is whatever those 512 turns took.
    At rest that is 4 ms (which is also what it reports as its delay, plus two samples of our own). Speed is in Hz as
    set: the pedal's own knob runs 2 to 15 Hz and ours also goes slower, down to 0.5, because Tom's saved sounds sit
    under 1 Hz. Depth 100 swings the delay between 2.8 and 6.8 ms.

    Rise Time (`rise`, the original's third knob): after the pedal is switched on the depth grows from nothing to the
    set Depth. The original's knob runs from 150 ms to 5 s; ours starts at 0 (at full depth at once), which with Circuit
    off is the vibrato of every build before, to the last sample. With Circuit off the rise is a straight line (as first
    built); with it on, a capacitor charging, risen to 95% in the time set (VibratoCircuit.h). */
class Vibrato final : public Effect
{
public:
    Vibrato();
    std::string typeId() const override         { return "vibrato"; }
    int latencySamples() const noexcept override;
    void switchedOn() noexcept override          { risen = 0.0; opened = 0.0; }

    /** For the checks, never the sound thread: the delay chip's clock as it stood at the last sample, in Hz. */
    double clockNowHz() const noexcept           { return clockNow; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void clearCircuit() noexcept;
    float runCircuit (float x, double lfoNow, double depth) noexcept;

    int pSpeed, pDepth, pRise, pCircuit;
    double risen = 1.0;     // how far the depth has grown in since the pedal was switched on (Rise Time), 0 to 1: the straight line
    DelayLine line;
    Lfo lfo;
    int centre = 0;     // samples: the shortest delay of the wobble (what it reports with Circuit off)

    // ---- the pedal (Circuit on) ----
    struct OnePole  { double g = 0.0, s = 0.0; double low (double x) noexcept { const double v = (x - s) * g; const double y = v + s; s = y + v; return y; } };
    struct TwoPole  { double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
                      double run (double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
    struct LowPass3 { OnePole one; TwoPole two; double run (double x) noexcept { return two.run (one.low (x)); } };

    bool circuitPlays = false;      // which of the two is sounding now
    float dip = 1.0f;               // the short dip that covers a change of the switch
    double opened = 1.0;            // the amplifier in the LFO's road (Rise Time, the capacitor's curve), 0 to 1
    double clockNow = 0.0;
    LowPass3 before, after;
    OnePole coupling;               // its low side is taken away: the 40 Hz high-pass
    DelayLine taken;                // the filtered sound, to take each bucket's sample from between two of ours
    std::array<float, 2048> buckets {};
    unsigned turns = 0;             // whole turns of the clock so far (the newest bucket)
    double turnPart = 0.0;          // and how far into the next
    int circuitDelay = 0;
};

} // namespace gigrig::fx
