#pragma once

#include "../Effect.h"
#include "../bass9/BassMachine.h"
#include "LowestNote.h"

#include <array>
#include <atomic>

namespace gigrig::fx
{

/** "chordbass": one bass note under a strummed chord (Tom's ask, 9 Dec 2026; rebuilt 10 Dec
    after his first real guitar showed the first version up).

    Two parts in a row. LowestNote (this folder) listens to the guitar, finds the lowest note
    that was struck and lets only that note's own harmonics through. The Bass9 copy's own
    BassMachine, untouched, then turns that one note into bass: Tom wants exactly that sound,
    so this is the one effect that uses another effect's folder, on purpose.
    docs/effects.md, "The chord bass", has the story and what Tom's real take taught.

    Settings: every setting of bass9 with the same ids, in the same order, then its own:
      low    the lowest note followed, Hz (70: Tom tunes a semitone down, and a dropped D fits)
      high   the highest note followed, Hz (a tune picked on the top strings leaves the bass silent)
      floor  dB: a tone this far under the loudest low tone is not taken for a played note
      hold   dB: how far the held note must have died away from its strike before a higher one may take over
      pure   %: how far the harmonics the chord's other notes share are turned down
      clean  %: how closely every harmonic, octaves too, is held to what the low string alone would give (0 = not at all)
      stay   on: a string picked alone above the bass note never takes the bass; only a strum or a fresh start does
      tilt   dB: favours lower notes when the bass note is picked (0 = not at all)
      change 0 to 10: while the held note rings, a lower note takes over only if it is nearly as loud (0 = any)
      swell  ms: each new bass note dips out in 3 ms and swells back in over this long, so a late note joins
             softly instead of plucking out of time (Tom, 27 Dec 2026; 0 = the plucked start, as before)
      even   %: how far each bass note is pulled to one level, whatever its string's strike (Tom, 27 Dec 2026; 0 = as played)
    Ids are saved in presets and songs: never rename them, only add at the END.

    Mono: on a stereo chain both sides get the bass made from the left. */
class ChordBass final : public Effect
{
public:
    ChordBass();
    std::string typeId() const override                 { return "chordbass"; }
    double cpuBudgetPercent() const noexcept override   { return 25.0; }
    bool answersAClick() const noexcept override        { return false; }   // a click is no note: nothing comes out
    double checkToneHz() const noexcept override        { return 155.6; }  // it follows notes up to High (160 Hz): the D string open, Tom's tuning

    /** The note followed now, in Hz at the guitar's pitch (0 = none). Audio thread writes, any thread reads. */
    float followedHz() const noexcept                   { return followed.load (std::memory_order_relaxed); }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    chordbass::LowestNote lowest;
    bass9::BassMachine machine;
    std::array<float, 256> scratch {};
    bass9::BassSettings settings;
    int bassParams = 0, pLow = 0, pHigh = 0, pFloor = 0, pHold = 0, pPure = 0, pClean = 0, pStay = 0, pTilt = 0, pChange = 0, pSwell = 0, pEven = 0;
    std::atomic<float> followed { 0.0f };
    // Tone glides to a new setting over a few ms (27 Dec 2026): the Bass9 copy's tone filter, untouched, steps when
    // its knob jumps, and the chord bass's quieter note starts left that step at the edge of a click.
    float toneNow = -1.0f;
    double rate = 48000.0;
    // Swell: samples since the last note began (-1 = none yet), and the level the dip starts from.
    int swellAt = -1, swellRise = 1;
    float swellFrom = 1.0f, swellGain = 1.0f;
    float swellGainAt (int pos, int dip, int rise) const noexcept;
    // Even's make-up after the bass: +5 dB at 100% (scaled with Even), gliding.
    static constexpr double evenMakeUpDb = 5.0;
    float makeUpNow = -1.0f;
};

} // namespace gigrig::fx
