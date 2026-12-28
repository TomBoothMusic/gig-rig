#pragma once

// "masterlimit": the last thing on the recording mix (Tom, 28 Dec 2026: "a limiter at the end, just to get that LUFS level a bit
// higher, make it sound a little bit more polished"). A mastering limiter the way the best-known one works: Threshold pulls the
// mix up into it (Threshold -6 = 6 dB louder), Ceiling is the most any sample may reach, Release how soon it lets go, and Auto
// (on to start) lets go sooner after a single peak and slower under steady limiting, so a loud passage does not pump.
//
// Unlike the outputs' limiter it looks ahead: it sees each peak 1.5 ms before it plays and turns down smoothly into it, so a
// peak is held at the Ceiling with no click and no added grit. That costs 1.5 ms of delay, which is why it is only on the
// recording mix (a file, the phone feed and Hear), never on a speaker. Linked: on two channels both sides turn down together,
// so the stereo picture stays put. Its meter is the reduction now, in dB.
//
// Setting ids (on Tom's disk: never rename, only add at the end): threshold, ceiling, release, auto.

#include "../Effect.h"

#include <functional>

#include <vector>

namespace gigrig::fx
{

class MasterLimiter final : public Effect
{
public:
    MasterLimiter();
    std::string typeId() const override         { return "masterlimit"; }
    bool hasMeter() const noexcept override     { return true; }
    int latencySamples() const noexcept override { return look - 1; }

    static constexpr double lookMs = 1.5;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pThreshold = 0, pCeiling = 0, pRelease = 0, pAuto = 0;
    int look = 1;                               // samples looked ahead (and the length of the smoothing)
    std::vector<float> held[maxChannels];       // the sound, held back by look - 1
    std::vector<double> need;                   // the gain each of the last `look` samples needs
    std::vector<double> minRing;                // the lowest of those, per sample (for the smoothing)
    int at = 0, heldAt = 0;
    double sum = 0.0;                           // of the last `look` lows
    double gain = 1.0, slowDb = 0.0;
};

void masterLimiterChecks (const std::function<void (bool, const std::string&)>& check);

} // namespace gigrig::fx
