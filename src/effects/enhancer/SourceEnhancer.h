#pragma once

#include "../Effect.h"

namespace gigrig::fx
{

/** "enhancer": a source enhancer for a microphone, made as the well-known live source enhancer rack unit from its
    manual and specification (28 Dec 2026; built from memory on 27 Nov 2026 before that). It is the gentle alternative to a gate on a
    voice: while the singer sings the channel is untouched; between phrases it is turned down by Depth (0 to 20 dB), never
    shut, so the stage spill and the feedback that live in the gaps drop.

    The panel, as the unit's: Engage, Time Constant A to F, RMS/Peak, Threshold, the Active lamp, Depth.
      - Threshold is the unit's knob, -18 to +12 dBu, read with 0 dBFS = +24 dBu (a digital desk's usual line-up: our
        assumption, the unit is analog). Stored in dBFS as it always was (id "threshold"), shown in dBu.
      - Depth 0 to 20 dB of turning down (the panel prints 0 to -20).
      - Time Constant is the level detector's own time, as the specification gives it. RMS: attack AND release
        A 50 ms, B 100 ms, C 200 ms, D 750 ms, E 1.5 s, F 3 s (a true RMS average over that time). Peak: attack 20 ms
        fixed, release A 20 ms, B 200 ms, C 1 s, D 2 s, E 5 s, F 30 s. The turn-down follows the detector, so a slow
        setting also fades the start of a phrase in, as the manual warns. There is no hold and no quicker opening.
      - Active is lit while the detector reads over Threshold (the manual's way to set it: lit on words, dark between).
    Not published, so ours: the curve under Threshold (2 dB down for every dB under, a 6 dB soft knee, down to Depth),
    and the unit's transformer colour is left out. "SC Filter" (id "listen", on the strip, off to start) is ours too: the
    detector then hears only about 150 Hz to 5 kHz, so a kick by the microphone opens it less than a voice does (the
    enhancer before 28 Dec 2026 always listened that way).

    No delay. Its meter shows how far it is turning down; lampLit() is the Active lamp. */
class SourceEnhancer final : public Effect
{
public:
    SourceEnhancer();
    std::string typeId() const override         { return "enhancer"; }
    SideRule sideRule() const noexcept override { return SideRule::follows; }     // Effect.h: a side signal from an earlier stereo effect in the chain
    bool hasMeter() const noexcept override     { return true; }
    bool hasLamp() const noexcept override      { return true; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pThreshold, pDepth, pTime, pMode, pListen;
    double hp = 0.0, lp = 0.0, power = 0.0, peak = 0.0;     // what it listens to
    double reduction = 0.0;                                 // dB it is turning down now
};

} // namespace gigrig::fx
