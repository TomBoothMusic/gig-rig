#pragma once

// "mseq": the mid-side equaliser of the recording mix's master chain (Tom, 28 Dec 2026: the free equaliser he uses in Reaper,
// "I can keep the low end down the middle and the stuff that's hard panned takes more of the high end. As well as having access
// to just standard stereo bands for just tone shaping ... it's really handy to have all of that in one place").
//
// Six bands, each with its own shape (Bell, Lo Shelf, Hi Shelf, Lo Cut, Hi Cut) and its own place in the stereo picture:
// Stereo (both sides alike), Left, Right, Mid (what the two sides share: the centre) or Side (what differs: the edges). Then
// Width, the side's level, and Out. Each band works on the sound as the bands before it left it. A band that is off, or a
// Bell or shelf at 0 dB, is left out of the work. With every band off, Width 100 and Out 0, it gives back every sample as it
// came. Fed one channel only (a mono chain), the Side and its Width have nothing to work on and Stereo, Left, Right and Mid
// bands all work on that channel. It adds no delay.
//
// Setting ids (on Tom's disk: never rename, only add at the end): bNon, bNtype, bNst, bNf, bNg, bNq for N = 1 to 6, width, out.

#include "../Effect.h"

#include <functional>
#include "../mixer/MixerBlocks.h"

#include <array>

namespace gigrig::fx
{

class MidSideEq final : public Effect
{
public:
    MidSideEq();
    std::string typeId() const override         { return "mseq"; }

    static constexpr int numBands = 6;
    enum Shape { bell, loShelf, hiShelf, loCut, hiCut };
    enum Place { stereo, left, right, mid, side };

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void update() noexcept;

    struct Band
    {
        int on = 0, shape = 0, place = 0, f = 0, g = 0, q = 0;
        MixSvf filter;
        bool works = false;     // on, and not a flat bell or shelf
        int placeNow = 0;
    };

    std::array<Band, numBands> bands;
    int pWidth = 0, pOut = 0;
    double width = 1.0, out = 1.0;
    bool ready = false;
};

void midSideEqChecks (const std::function<void (bool, const std::string&)>& check);

} // namespace gigrig::fx
