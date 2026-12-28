#pragma once

#include "../Effect.h"

#include <array>

namespace gigrig::fx
{

/** "buscomp": the mix-bus compressor from the centre section of the classic British large-format desk, the
    "glue" that makes a mix sound like one thing. Since 28 Dec 2026 (Tom: rework it from the original) it is
    worked out from a published drawing of that circuit, part by part, and no longer a plain compressor with the
    same knobs:

    - The detector hears the mix AFTER the gain reduction (a copy of it, turned down by its own VCA), full-wave
      rectified and not smoothed at all: the only smoothing is the timing capacitor itself. That is why the unit
      is gentle at the threshold and firmer the harder it works (the ratio on the knob is true at the threshold
      and grows by 1 for every 8.7 dB of reduction), and why a slow attack with a quick release lets a mix
      through nearly untouched.
    - Ratio moves the threshold as well, as the switch does in the circuit: 2 starts 6.7 dB lower than 4, 10
      starts 3.5 dB higher.
    - Attack and Release are the circuit's resistors on its 0.47 uF capacitor. The times on the knobs are what
      the loop makes of them at 4 to 1.
    - Auto is the circuit's own network: two capacitors in a row, each with its own resistor, so a short peak
      lets go quickly and what a long squeeze has built up lets go slowly.
    - Both sides are added for the detector (one compressor for the whole mix), and the VCA leaves a trace of
      second harmonic, about 75 dB under the mix.

    The 1.5, 3 and 5 ratios and the 0.2, 0.4, 0.8 and 1.6 s releases are the later rack module's (the one Tom's
    Wing and his reference photo show); they are worked out between the desk unit's own. Choices only ever get
    added at the END of their lists (their numbers are in saved mixes); the face draws them in the unit's order.

    Additions under or beside the original's: a low cut on what it listens to (the module's HPF), Mix, and Auto
    make-up (Tom, 28 Dec 2026: "may be useful but usually off"): a switch, off to start, that gives back what the
    loud parts of the mix have lost on average over the last few seconds, so the mix stays as loud as it was
    while Threshold and Ratio are turned, whatever level the mix runs at. It only counts while the mix is within
    12 dB of the threshold, so it stands still through a quiet passage or a silence; after a turn of a knob it
    is back in about a second. Make Up is added on top. Off, it is not there at all: the same samples as a
    unit without the switch.
    No delay. Its meter shows how far it is turning down. docs/mixer.md, "The bus compressor". */
class BusComp final : public Effect
{
public:
    BusComp();
    std::string typeId() const override         { return "buscomp"; }
    bool hasMeter() const noexcept override     { return true; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pThreshold, pRatio, pAttack, pRelease, pMakeup, pListenCut, pMix, pAutoMakeup;
    OnePole listen;
    bool listenOff = false;
    double g1 = 0.0, g2 = 0.0;                      // the reduction in dB held by the timing capacitor (Auto: by its two)
    std::array<double, maxChannels> dc {};          // what the VCA's second harmonic adds that is no sound
    double autoDb = 0.0, autoEnv = 0.0;             // Auto make-up: the dB it gives back (exactly 0 while off) and the mix's level as it judges "loud"
    double autoLoudCount = 0.0, autoSettings = -1.0e9;   // ...how much loud mix its average has heard since a knob moved, and where the knobs stood
};

} // namespace gigrig::fx
