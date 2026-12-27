#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

namespace gigrig::fx
{

/** "chorus": an analog-style chorus in the spirit of a Boss CE-2: two gently swept, slightly
    dark copies mixed with the dry guitar. Width (27 Dec 2026, 0 = mono as before) puts the two copies
    apart, one to each side, as a side signal: heard only on a stereo output or the recording mix, so it is
    wide only as a mixer effect (a chain stays mono). */
class Chorus final : public Effect
{
public:
    Chorus();
    std::string typeId() const override         { return "chorus"; }
    /** "send" = "1": as a mixer effect, pass the input whole and add the voices (the mixer takes the input away again,
        so the send is the voices alone). Set only by the mixer, never listed in textKeys, so never saved. */
    void setText (const std::string& key, const std::string& value) override   { if (key == "send") asSend = value == "1"; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pSpeed, pDepth, pMix, pWidth;
    DelayLine line;
    Lfo lfo;
    OnePole dark, darkSide;     // darkSide: the same tone on the side signal (Width, 27 Dec 2026)
    bool sideWas = false;
    bool asSend = false;
    static constexpr int chunk = 16;
};

} // namespace gigrig::fx
