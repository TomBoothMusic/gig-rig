#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace gigrig::fx
{

/** "studiodelay": the fuller delay (Tom's wanted-later list, built 18 Dec 2026; docs/effects.md, "The studio delay").
    Meant for the mixer's four effect slots, usable in a chain like any other. A vocal delay the way a big
    desk or a studio plug-in does it:

      - Sync and Div follow the song's tempo in note values (or Time in ms with Sync off, or before any tempo
        is known), up to two seconds. A new time crossfades in 40 ms, so the repeats never bend.
      - HPF and LPF sit inside the repeats, so each one comes back thinner and darker than the last.
      - Drive saturates the repeats a little more each time round (0 = clean, exactly).
      - Diff smears each repeat into a soft wash, half way to a reverb (0 = clean repeats, exactly).
      - Mod wobbles the repeats a touch, as a tape or a chorus would.
      - Duck turns the repeats down while the sound coming in is loud and lets them up in the gaps, so a
        delay can be big between lines and never muddy the words. It is how far, in dB (0 = off): full depth
        from about -20 dB on the way in, none under -40 dB.

    Mix is the amount; the dry sound always passes at full level, so the mixer can take it away and keep
    only the repeats. No delay on the dry sound.

    Width (second round, 18 Dec 2026, Tom: "Lets do stereo verbs and delays"): 0, where it starts, is the mono
    delay exactly as it was. Turned up, the repeats go left, right, left (a ping-pong), further apart the
    higher it is. The two sides together are always the mono repeats, so a wedge, a fill or a mono main mix
    never changes with Width (Effect::side). Only a mixer effect slot uses it; in an instrument chain (mono)
    Width does nothing but cost a little. */
class StudioDelay final : public Effect
{
public:
    StudioDelay();
    std::string typeId() const override                 { return "studiodelay"; }
    bool hasTail() const noexcept override              { return true; }
    double cpuBudgetPercent() const noexcept override   { return 6.0; }
    /** How far Duck is holding the repeats down just now, in dB (0 or less). */
    bool hasMeter() const noexcept override             { return true; }

    static constexpr double maxSeconds = 2.0;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    double targetSamples() const noexcept;

    struct AllPass
    {
        DelayLine line;
        int length = 1;
        float run (float x, float g) noexcept
        {
            const float d = line.readWhole (length - 1);
            const float v = x - g * d;
            line.write (v);
            return d + g * v;
        }
    };

    int pFollow, pDivision, pTime, pFeedback, pMix, pLowCut, pHighCut, pMod, pModRate, pDrive, pDiff, pDuck, pWidth;
    DelayLine line;
    Lfo lfo;
    /** The repeats' two filters: the kind that stays smooth while its frequency moves (a state variable filter), 12 dB per octave. */
    struct Cut
    {
        double g = 1.0, s1 = 0.0, s2 = 0.0;
        void set (double rate, double hz) noexcept      { g = std::tan (3.14159265358979 * std::clamp (hz, 5.0, rate * 0.45) / rate); }
        void clear() noexcept                           { s1 = s2 = 0.0; }
        /** low = true gives what is under the frequency, false what is over it. */
        float run (float x, bool low) noexcept
        {
            constexpr double k = 1.41421356;
            const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const double v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0 * v1 - s1;
            s2 = 2.0 * v2 - s2;
            return (float) (low ? v2 : x - k * v1 - v2);
        }
    };
    Cut loopLow, loopHigh;
    std::array<AllPass, 3> smear;
    double tapA = 0.0, tapB = 0.0;   // samples: the echo now, and the one being faded to
    int fadeLeft = 0, fadeLength = 1;
    float lastLowCut = -1.0f, lastHighCut = -1.0f;
    double env = 0.0;                // how loud the sound coming in is (for Duck)
    float duckGain = 1.0f;

    // Width: the second set of repeats (see processChunk).
    DelayLine lineSide;
    Cut loopLowSide, loopHighSide;
    std::array<AllPass, 3> smearSide;
    bool sideOn = false;
    int sideClearAt = -1;            // emptying the side's line: how far it has got (-1 = not emptying)
};

} // namespace gigrig::fx
