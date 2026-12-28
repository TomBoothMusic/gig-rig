#pragma once

// "clipper": a clipper before the mastering limiter (Tom, 28 Dec 2026: "I sometimes use a clipper before the limiter if it seems
// appropriate or sounds right"). It shaves the very tops of the loudest peaks flat, so the limiter after it has less to do and
// pumps less. Input (into it), Ceiling (where it shaves), Knee (0 % a hard corner, up to a soft rounded shoulder of 6 dB),
// Output. The lamp lights while it shaves; its meter says how much it took off the highest peak, in dB. No delay and no
// oversampling (the mixer may add no delay), so it is meant for a dB or two on the peaks: driven hard it adds harshness.
// Setting ids (on Tom's disk: never rename, only add at the end): input, ceiling, knee, output.

#include "../Effect.h"

#include <functional>

namespace gigrig::fx
{

class Clipper final : public Effect
{
public:
    Clipper();
    std::string typeId() const override         { return "clipper"; }
    bool hasMeter() const noexcept override     { return true; }
    bool hasLamp() const noexcept override      { return true; }

    /** The curve for a sample `u` against a ceiling of 1, knee k (0 to 1 of the ceiling): exactly u under 1 - k, 1 at 1 + k and over. */
    static double shape (double u, double k) noexcept;

private:
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void onPrepare (double, int) override {}
    void onReset() noexcept override { setMeter (0.0f); setLamp (false); }

    int pInput = 0, pCeiling = 0, pKnee = 0, pOutput = 0;
};

void clipperChecks (const std::function<void (bool, const std::string&)>& check);

} // namespace gigrig::fx
