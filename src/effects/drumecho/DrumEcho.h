#pragma once

#include "../DelayLine.h"
#include "../Effect.h"
#include "../SideLine.h"

#include <array>

namespace gigrig::fx
{

/** "drumecho": the magnetic drum echo (28 Dec 2026, Tom's delay table; docs/effects.md, "The drum echo"). A copy
    of the Italian valve echo of the 1960s that records on a spinning steel drum instead of a tape, built from its
    owner's booklet and from the manuals of two well-known plug-in copies: the control names are the unit's own
    (Tom's rule, 27 Dec 2026).

    How the unit works, and so how this does:

      - A drum with a magnetic band round its rim turns at one steady speed past a record head and then FOUR
        playback heads, evenly spaced: the echoes come a quarter, a half, three quarters and the whole of the way
        round (about 75, 150, 225 and 300 ms). The drum does not stretch or slip as a tape does, so its echoes are
        steadier than a tape echo's, with a quick, fine shimmer from the rubber wheel that drives it.
      - The SWITCH (the booklet's delay selector, twelve places) picks the heads: 1 to 4 one head each, 5 to 12
        combinations (1+2, 2+3, 3+4, 1+3, 2+4, 1+2+3, 2+3+4, all four).
      - The SELECTOR has three places. ECHO: the heads picked are heard once and nothing goes round again.
        REP: the heads picked are heard and are fed back to the record head, so the echoes repeat. SWELL: all four
        heads are heard and the heads picked are fed back: the echoes pile into something near a reverb (the
        booklet's "cathedral tone").
      - LENGTH OF SWELL is how much goes round again. Past 8 the unit sings by itself (the booklet's own test of a
        clean drum is that it does at 8 or 9).
      - VOLUME is how much echo is added to the sound, which itself passes untouched. BASS/TREBLE is the unit's one
        tone knob, on the echo only: dark to the left, bright to the right, flat at 5.
      - INPUT CONTROL is how hard the valves and the drum are hit: 5 is as it comes. The magic eye shows it.

    What is not the unit's: Delay (the drum's speed: the time of the fourth head, where the unit has one speed),
    Sync and Div (the drum's speed set so the LAST head heard lands on the note value), Drum (New, Used, Old: the
    shimmer, the darkness and the dirt together), Width and Mix.

    Stereo: chains are mono. With Width up a second drum carries every other trip round turned upside down as the
    side signal (Effect::side), so repeats fall left, right, left. The two sides together are the mono echo. */
class DrumEcho final : public Effect
{
public:
    DrumEcho();
    std::string typeId() const override                 { return "drumecho"; }
    bool hasTail() const noexcept override              { return true; }
    bool hasMeter() const noexcept override             { return true; }
    bool singsByItself() const noexcept override        { return true; }
    double cpuBudgetPercent() const noexcept override   { return 6.0; }

    static constexpr int numHeads = 4;
    enum Selector { echo = 0, rep = 1, swell = 2 };
    /** Whether a place of the SWITCH (0 = "1" ... 11 = "12") picks a head (0 to 3). */
    static bool headPicked (int place, int head) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    double targetHeadOne() const noexcept;
    void setFilters (double rate) noexcept;
    void headTargets (std::array<float, numHeads>& play, std::array<float, numHeads>& back) const noexcept;

    /** What the sound goes through on its way onto the drum and off it. */
    struct Path
    {
        Biquad low;
        OnePole high;
        void clear() noexcept           { low.clear(); high.clear(); }
        float run (float x) noexcept    { return high.run (low.run (x, 0), 0); }
    };

    struct Tone
    {
        Biquad bass, treble;
        void clear() noexcept           { bass.clear(); treble.clear(); }
        float run (float x) noexcept    { return treble.run (bass.run (x, 0), 0); }
    };

    int pInput, pSwell, pVolume, pTone, pSelector, pSwitch, pTime, pFollow, pDivision, pDrum, pWidth, pMix;
    DelayLine line;
    SideLine sideLine;
    Path path, sidePath;
    Tone tone, sideTone;
    Lfo wheel, shimmer, shimmerTwo;
    double headOneNow = 0.075;                      // seconds
    std::array<float, numHeads> playNow {}, backNow {};     // each head's level to the output and back to the record head, gliding
    float ageNow = 0.0f, level = 0.0f;
    float lastTone = -1.0f, lastAge = -1.0f;
};

} // namespace gigrig::fx
