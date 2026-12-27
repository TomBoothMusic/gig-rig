#pragma once

#include "../DelayLine.h"
#include "../Effect.h"
#include "../SideLine.h"

#include <array>

namespace gigrig::fx
{

/** "tapeecho": the tape echo with three playback heads and a spring reverb (28 Dec 2026, Tom's delay table;
    docs/effects.md, "The three-head tape echo"). A copy of the best known tape echo machine of the 1970s, built from
    its owner's manual: the control names, the twelve places of the MODE SELECTOR and the 0 to 10 scales are the
    machine's own (Tom's rule, 27 Dec 2026), so its manual is this effect's manual. The older `tapedelay` (one head, a
    time in milliseconds) stays as it is, so everything saved with it loads and sounds as before.

    How the machine works, and so how this does:

      - One loop of tape runs past a record head and then three playback heads, one after the other. REPEAT RATE is
        the tape's speed: turned up, the tape runs faster and every head's echo comes sooner (head 1 from 177 ms down
        to 69 ms, head 2 about 1.9 times that, head 3 about 2.75 times: the heads are not quite evenly spaced). The
        motor has weight, so a turn of the knob bends the pitch of what is on the tape.
      - MODE SELECTOR picks which heads are heard and whether the spring reverb is in: 1 to 4 are echo alone (head 1,
        head 2, head 3, heads 2 and 3), 5 to 11 echo with reverb (head 1, 2, 3, 1 + 2, 2 + 3, 1 + 3, all three) and
        the last is the reverb alone.
      - INTENSITY sends the heads' sound back to the record head. Past about 6 or 7 the echoes grow instead of dying
        away (the manual says so) until the tape can take no more: the machine sings by itself.
      - BASS and TREBLE work on the echo only, flat at 5, and are inside that loop, so they shape how it sings.
      - ECHO VOLUME and REVERB VOLUME are how much of each is added to the sound, which itself passes untouched.
      - The spring reverb has three springs and hears what goes to the record head (the playing and the echoes fed back).

    What is not the machine's: Input as one knob (it has two microphone knobs and an instrument knob; this one is
    how hard the tape is hit, 5 being as it comes, and the echo's loudness is evened out after), Tape (New, Used,
    Old: wow, flutter, darkness and dirt together, as the well-known plug-in copy has it), Sync and Div (the tape's
    speed set so the LAST head heard lands on the note value), Width and Mix.

    Stereo: chains are mono. With Width up, a second length of tape carries every other trip round the loop turned
    upside down as the side signal (Effect::side), so echoes fall left, right, left, and the outer springs lean left
    and right. The two sides together are the mono echo to the last sample. */
class TapeEcho final : public Effect
{
public:
    TapeEcho();
    std::string typeId() const override                 { return "tapeecho"; }
    bool hasTail() const noexcept override              { return true; }
    bool hasMeter() const noexcept override             { return true; }
    bool singsByItself() const noexcept override        { return true; }
    double cpuBudgetPercent() const noexcept override   { return 8.0; }

    static constexpr int numHeads = 3;
    /** Each head's distance from the record head against head 1's. */
    static constexpr double headRatio[numHeads] { 1.0, 1.9, 2.75 };
    /** Head 1's echo time in seconds for a place of REPEAT RATE (0 to 10). */
    static double headOneSeconds (double repeatRate) noexcept;
    /** Which heads a place of the MODE SELECTOR (0 = "1" ... 11 = "Reverb only") plays, and whether the reverb is in. */
    static bool headPlays (int mode, int head) noexcept;
    static bool reverbIn (int mode) noexcept            { return mode >= 4; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    double targetHeadOne() const noexcept;
    void setFilters (double rate) noexcept;

    static constexpr int numSprings = 3, stages = 12;

    /** What the tape's sound goes through between the heads and the record head. */
    struct Path
    {
        Biquad low, bass, treble;
        OnePole high;
        void clear() noexcept       { low.clear(); bass.clear(); treble.clear(); high.clear(); }
        float run (float x) noexcept    { return treble.run (bass.run (high.run (low.run (x, 0), 0), 0), 0); }
    };

    struct Spring
    {
        std::array<float, stages> ap {};
        DelayLine line;
        OnePole low;
        double length = 0.0;
        float gain = 0.0f, last = 0.0f;
    };

    int pMode, pBass, pTreble, pReverb, pRate, pIntensity, pEcho, pInput, pFollow, pDivision, pTape, pWidth, pMix;
    DelayLine line;
    SideLine sideLine;
    Path path, sidePath;
    float back = 0.0f, sideBack = 0.0f;             // what the heads gave last sample, through the path
    std::array<Spring, numSprings> springs;
    OnePole springDrive, springHigh, springSideHigh;
    Lfo wow, drift, flutter, flutterTwo, wobble;
    double headOneNow = 0.11;                       // seconds
    std::array<float, numHeads> headNow {};         // each head's level, gliding
    float reverbNow = 0.0f;
    int springsLeft = 0;                            // samples the springs still run for after the reverb goes out
    float ageNow = 0.0f, level = 0.0f;
    float lastBass = -1.0f, lastTreble = -1.0f, lastAge = -1.0f;
    double lastCut = -1.0;
};

} // namespace gigrig::fx
