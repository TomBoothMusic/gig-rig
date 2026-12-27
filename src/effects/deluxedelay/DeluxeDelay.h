#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

namespace gigrig::fx
{

/** "deluxedelay": the big analog delay pedal with chorus and vibrato (28 Dec 2026, Tom's delay table;
    docs/effects.md, "The deluxe analog delay"). A copy of the best-known bucket-brigade delay pedal of the late
    1970s, built from its owner's sheet: the control names are the pedal's own (Tom's rule, 27 Dec 2026). A stomp
    box, so it is for the guitar chains and is not offered in a mixer slot (Tom, 28 Dec 2026).

    How the pedal works, and so how this does:

      - The sound is handed down a chain of some thousands of small capacitors, one step at each tick of a clock.
        DELAY sets the clock: a slow clock is a long delay (to 550 ms) and a duller one, because the filters round
        the chain must keep the clock out of the sound. A turn of DELAY while a note is in the chain bends its
        pitch, as any change of the clock does.
      - LEVEL is the preamp in front of the chain: set so the OVERLOAD lamp blinks on the loudest notes. Past that
        the chain runs out of room and the echo distorts, softly.
      - BLEND is the mix of the direct and the delayed sound: equal levels at the centre, the direct sound alone
        fully left and the delayed sound alone fully right.
      - FEEDBACK is the repeats. Set very high the pedal runs away into oscillation (it sings by itself); here it is
        held in hand so it never gets louder than the rig can take. Each time round the repeats get duller and a
        little rougher: that is the pedal's sound.
      - CHORUS/VIBRATO: the switch picks a slow wobble of the clock (chorus) or a faster one (vibrato), the knob
        how deep. It is heard only in the delayed sound.

    What is not the pedal's: Sync and Div (the delay on a note value of the tempo), on the plain strip under the face.

    Mono, as the pedal is. */
class DeluxeDelay final : public Effect
{
public:
    DeluxeDelay();
    std::string typeId() const override                 { return "deluxedelay"; }
    bool hasTail() const noexcept override              { return true; }
    bool hasMeter() const noexcept override             { return true; }
    bool singsByItself() const noexcept override        { return true; }

    static constexpr double shortest = 0.03, longest = 0.55;       // seconds, the pedal's own range
    static constexpr double chorusHz = 0.8, vibratoHz = 5.0;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    double targetTime() const noexcept;

    int pLevel, pBlend, pFeedback, pDelay, pDepth, pMode, pFollow, pDivision;
    DelayLine line;
    Biquad before[2], after[2];         // the filters each side of the chain: they follow the clock
    OnePole thin;                       // the coupling capacitors: no rumble goes round
    Lfo wobble;
    double timeNow = 0.3, rateNow = chorusHz;
    float level = 0.0f, levelNow = 5.0f, lastCut = -1.0f;
};

} // namespace gigrig::fx
