#pragma once

// "inflate": the loudness and life shaper of the recording mix's master chain (Tom, 28 Dec 2026: "an inflator ... it seems to
// bring certain instruments out of the mix a little bit more and brings everything to life in a way that makes it sound a bit
// more three-dimensional"). Made as the well-known studio plug-in of that name, with its own controls and ranges so its manual
// works as a guide: Input (-6 to +12 dB), Effect (0 to 100 %), Curve (-50 to +50), Clip 0 dB, Band Split and Output (-12 to 0 dB).
// The switch on the block is the plug-in's Effect In.
//
// What it does: one smooth curve, the same for every sample, that lifts the level of everything under full scale while
// leaving full scale itself where it is, so the quiet detail and the body come up and the peaks do not. Effect blends the
// curve with the untouched sound. Curve 0 is the plug-in's own; up gives more low-level lift, down a harder, odd-harmonic
// shape. Clip 0 dB holds anything over full level at full level before the curve; off, the part over full level folds back
// down (as the original does). Band Split shapes three bands apart (below 240 Hz, 240 Hz to 2.4 kHz, above), so the bass
// does not pull the top about. Effect 0 % is the sound untouched (at Input and Output 0 dB, every sample as it came).
//
// The curve, its numbers and the band split are as the open-source copies worked out by measuring the original (the
// open "RC" copy worked out on a recording software maker's user forum); this is our own code. No delay.
//
// Setting ids (on Tom's disk: never rename, only add at the end): input, effect, curve, clip, split, output.

#include "../Effect.h"

#include <functional>

#include <array>

namespace gigrig::fx
{

class Inflator final : public Effect
{
public:
    Inflator();
    std::string typeId() const override         { return "inflate"; }
    bool hasMeter() const noexcept override     { return true; }       // how far the curve is lifting the sound, in dB

    /** The curve itself, for one sample's size (0 and up) at a Curve setting: exactly 1 at 1, 0 at 0. */
    static double shape (double y, double curve) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    struct Split
    {
        double c = 0.5;
        std::array<double, maxChannels> s {};
        void set (double rate, double hz) noexcept;
        double low (double x, int ch) noexcept;
        double high (double x, int ch) noexcept;
    };

    double wave (double x) const noexcept;

    int pInput = 0, pEffect = 0, pCurve = 0, pClip = 0, pSplit = 0, pOutput = 0;
    double a = 1.5, b = 0, c = -0.5, d = 0.0625, wet = 0, dry = 1;
    Split lowSplit, highSplit;
    double midGain = 1.0;
    float liftIn = 0.0f, liftOut = 0.0f;
};

void inflatorChecks (const std::function<void (bool, const std::string&)>& check);

} // namespace gigrig::fx
