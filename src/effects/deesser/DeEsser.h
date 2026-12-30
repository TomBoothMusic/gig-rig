#pragma once

#include "../Effect.h"

namespace gigrig::fx
{

/** "deesser": the classic studio de-esser module of the 1980s with no threshold knob (Tom, 30 Dec 2026: "as bright as that
    with slightly less essing"; docs/effects.md, "The de-esser"). Built from the module's own manual and specification and
    from what has been published about its circuit; no maker's name or model number in the repository.

    What the manual and specification give, and this copy does:
      - The sound is split at Frequency (800 Hz to 8 kHz; 2.5 kHz, twelve o'clock, for an ordinary voice) by a two-pole,
        maximally flat low-pass. The highs are the whole sound less that low-pass ("12 dB/octave, phase coherent"), so the
        two parts always add back up to the sound exactly.
      - Two RMS detectors, one on the highs and one on the whole sound, compared IN dB ("log-domain processing"): how loud the
        highs are against the whole voice, never against a fixed level, so a whisper and a belt are de-essed alike
        ("operates uniformly over -40 dBu to +24 dBu without adjustment").
      - Release 925 dB a second: one detector time of 4.7 ms (a power average falls 4.34 dB per time constant). Attack is
        program dependent, about 2 ms for 10 dB over the point where it starts (the specification's figure; a check holds it).
      - Range 0 to 20 dB: the most it takes away. NORM (about 5 dB, where it starts) catches the s sounds only; turned far past
        it, the manual warns, sibilants are "swallowed" and plain bright vowels are pulled down too.
      - Mode: Normal turns the whole sound down while an s lasts (the manual's way for a voice); HF Only turns down only the
        highs above Frequency (for clicks and edges on instruments).
      - Unity gain, no delay, no colour (the unit's VCA is clean).

    Ours, because nothing published says it exactly (from the readers of its circuit: the two detectors' difference plus an
    offset the Range knob sets, clamped, into the VCA):
      - the law: turning down = (highs against whole, in dB) + Range, never below 0 and never past Range. So Range is both the
        most it takes and how close the highs must come to the whole voice before it starts. Tried on Tom's own vocal take
        (30 Dec 2026): at 5 dB it works about 6% of the singing time, on the s and t sounds alone; at 15 dB about two thirds.
      - the floor: under -64 dBFS (-40 dBu at 0 dBFS = +24 dBu) on the whole sound it does nothing, eased in over 6 dB (the
        circuit's comparator that stops it de-essing hiss between phrases).

    Range 0 (and Mode either way) is the sound untouched, sample for sample. Its meter is how far it turns down (the face's
    ten GAIN REDUCTION lamps: 1, 2, 3, 4, 6, 8, 10, 12, 15, 20 dB). Ids frequency, range, mode: never rename, only add. */
class DeEsser final : public Effect
{
public:
    DeEsser();
    std::string typeId() const override         { return "deesser"; }
    SideRule sideRule() const noexcept override { return SideRule::follows; }     // Effect.h: a carried side signal is turned down with the sound
    bool hasMeter() const noexcept override     { return true; }
    double checkToneHz() const noexcept override { return 220.0; }

    static constexpr double detectorMs = 4.6951;            // 10 log10(e) / 925 dB a second, in ms
    static constexpr double floorDbfs = -64.0;              // -40 dBu at 0 dBFS = +24 dBu
    static constexpr double floorEaseDb = 6.0;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void setSplit (double hz) noexcept;

    int pFrequency, pRange, pMode;
    Biquad split;                   // the low-pass at Frequency, one state per channel
    double splitHz = -1.0;
    double wholePower = 0.0, highPower = 0.0;       // the two RMS detectors (mean square)
};

} // namespace gigrig::fx
