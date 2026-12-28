#pragma once

// "air": the high lift of the recording mix's master chain (Tom, 28 Dec 2026: a well-known two-knob plug-in he puts on now and
// then, "fairly sparingly because it sounds pretty bad when it's turned up loud. But at low settings it can actually make a dull
// sounding mix noticeably better"). Its manual says it is a DYNAMIC high-frequency processor, after the old exciters made from a
// noise-reduction unit's encoder, with two knobs, Mid Air (the presence of the high mids) and High Air (the brightness of the very
// top), a Link button that turns both together, and Trim. No maker's name here: Tom's Gear names.txt has it.
//
// What this does (our own working, from that description and the noise-reduction encoder it names): the band above 3 kHz (Mid
// Air) and the band above 9 kHz (High Air) are each added back on top of the sound, turned UP the most where that band is quiet
// (up to +8 and +10 dB at 100 %) and less and less as it gets loud, so quiet detail and air come up and a loud, already bright
// moment is left nearly alone: that is why it lifts without turning harsh. Mid Air also adds a faint even harmonic of its own
// band above 6 kHz (the exciter's sheen), held to the band's own level. Both at 0 is the sound untouched, every sample.
// No delay. Setting ids (on Tom's disk: never rename, only add at the end): mid, high, link, trim.

#include "../Effect.h"

#include <array>
#include <functional>

namespace gigrig::fx
{

class AirLift final : public Effect
{
public:
    AirLift();
    std::string typeId() const override         { return "air"; }
    bool hasMeter() const noexcept override     { return true; }       // how far the bands are lifted now, dB

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    struct HighPass
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<double, maxChannels> z1 {}, z2 {};
        void set (double rate, double hz, double q) noexcept;
        double run (double x, int c) noexcept;
        void clear() noexcept { z1 = {}; z2 = {}; }
    };

    /** The lift in dB at most `top` for a band at `levelDb`: all of it at -50 dB and under, none at -10 dB and over. */
    static double liftFor (double levelDb, double top) noexcept;

    int pMid = 0, pHigh = 0, pLink = 0, pTrim = 0;
    HighPass midBand, highBand, sheenBand;
    double midEnv = 0.0, highEnv = 0.0;
    double midG = 0.0, highG = 0.0;     // added gain now (linear, 0 = nothing added)
};

void airLiftChecks (const std::function<void (bool, const std::string&)>& check);

} // namespace gigrig::fx
