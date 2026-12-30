#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

namespace gigrig::fx
{

/** "vibrato": true pitch vibrato (a gently wobbling delay), in the spirit of a Boss VB-2 or
    the vibrato channel of a Magnatone. Only the wobbled sound comes out, no dry.

    Rise Time (`rise`, 30 Dec 2026, the original's third knob): after the pedal is switched on the depth grows from
    nothing to the set Depth over this many seconds, in a straight line, as the original's manual describes it
    ("the time it takes for the vibrato to reach maximum once the pedal is pressed"). The original's knob runs from
    150 ms to 5 s (its published specification); ours starts at 0, which is the vibrato of every build before, to the
    last sample (a check), so no saved sound changes. The straight line is our assumption. */
class Vibrato final : public Effect
{
public:
    Vibrato();
    std::string typeId() const override         { return "vibrato"; }
    int latencySamples() const noexcept override { return centre; }
    void switchedOn() noexcept override          { risen = 0.0; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pSpeed, pDepth, pRise;
    double risen = 1.0;     // how far the depth has grown in since the pedal was switched on (Rise Time), 0 to 1
    DelayLine line;
    Lfo lfo;
    int centre = 0;     // samples: the shortest delay of the wobble (what it reports)
};

} // namespace gigrig::fx
