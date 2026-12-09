#pragma once

#include "../Effect.h"
#include "../bass9/BassMachine.h"

namespace gigrig::fx
{

/** "chordbass": one bass note under a strummed chord (Tom's ask, 9 Dec 2026).

    The same bass as "bass9" (it runs the very same BassMachine, on purpose: Tom wants exactly
    that sound, so this is the one effect that reaches into another effect's folder), but of
    everything played only the LOWEST note is turned into bass. Strum six strings and one
    note comes out, an octave under the chord's lowest. How the note is found is in
    BassMachine.h, "Lowest note only"; docs/effects.md, "The chord bass", has the story.

    Settings: every setting of bass9 with the same ids, in the same order, then its own four:
      low    the lowest note followed, Hz (just under the low E; lower it for a dropped D)
      high   the highest note followed, Hz (a tune picked on the top strings leaves the bass silent)
      floor  dB: a tone this far under the loudest one is not taken for a played note
      hold   dB: how much louder a higher note must be to take over from the note held
    Ids are saved in presets and songs: never rename them, only add at the END.

    Mono: on a stereo chain both sides get the bass made from the left. */
class ChordBass final : public Effect
{
public:
    ChordBass();
    std::string typeId() const override                 { return "chordbass"; }
    double cpuBudgetPercent() const noexcept override   { return 25.0; }

    /** The note followed now, in Hz at the guitar's pitch (0 = none). Audio thread writes, any thread reads. */
    float followedHz() const noexcept                   { return followed.load (std::memory_order_relaxed); }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    bass9::BassMachine machine;
    bass9::BassSettings settings;
    int bassParams = 0, pLow = 0, pHigh = 0, pFloor = 0, pHold = 0;
    std::atomic<float> followed { 0.0f };
};

} // namespace gigrig::fx
