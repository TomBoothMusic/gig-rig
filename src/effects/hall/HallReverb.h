#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

#include <array>

namespace gigrig::fx
{

/** "hall": the fuller reverb (Tom's wanted-later list, built 18 Dec 2026; docs/effects.md, "The hall reverb").
    Meant for the mixer's four effect slots, where the plate and room were "simple ones to try now", and
    usable in a chain like any other.

    What makes it fuller than the room and plate:
      - Early reflections: the first few bounces off the walls, heard before the tail, which tell the
        ear how big the space is. Early sets how loud they are.
      - A dense tail: eight delay lines mixed into each other every time round (a Hadamard matrix,
        the even-handed kind), fed through four smearing all-passes (Diff sets how much they smear),
        each line slowly wobbled (Mod), so the tail never rings on one note or flutters.
      - Two decays: Decay is the middle's time in real seconds, Low x how much longer (or shorter)
        the lows ring than the middle, Tone where the highs start dying away sooner.
      - Space picks the kind of room (Hall, Chamber, Church) and Size how big within it. A change of
        either fades the tail out in 20 ms and starts a fresh one about 10 ms later, so it never clicks or bends in pitch.
      - Pre-delay up to 250 ms keeps the words clear; HPF keeps the reverb out of the bass.

    Reverb is the amount; the dry sound always passes at full level, so the mixer can take it away and
    keep only the wet sound. No delay on the dry sound.

    Width (second round, 18 Dec 2026, Tom: "Lets do stereo verbs and delays"): 0, where it starts, is the mono
    reverb exactly as it was. Turned up, the effect also makes a side signal (Effect::side): the early bounces
    come from the left and the right in turn and each side hears four of the eight lines, so the tail is
    different in each ear. The sum of the two sides is always the mono reverb, sample for sample, so a wedge,
    a fill or a mono main mix never changes with Width. Only a mixer effect slot uses the side signal; in an
    instrument chain (mono) Width does nothing. */
class HallReverb final : public Effect
{
public:
    HallReverb();
    std::string typeId() const override                 { return "hall"; }
    bool hasTail() const noexcept override              { return true; }
    double cpuBudgetPercent() const noexcept override   { return 10.0; }

    /** How much longer than Size 5 in a Hall the delay lines are, for a Space and a Size (for the checks and the docs). */
    static double scaleFor (int space, float size) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void setLengths (double scale) noexcept;

    static constexpr int lines = 8, reflections = 10, smears = 4;

    int pReverb, pDecay, pPre, pSpace, pSize, pEarly, pLowX, pTone, pLowCut, pMod, pDiff, pWidth;

    std::array<DelayLine, lines> line;
    std::array<double, lines> length {};
    std::array<float, lines> damp {}, low {};          // each line's own two one-pole filters
    std::array<double, lines> lfoRe {}, lfoIm {}, lfoStepRe {}, lfoStepIm {};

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
    std::array<AllPass, smears> smear;

    DelayLine pre;                                      // the pre-delay, and the early reflections read from it
    double preNow = 0.0;
    std::array<double, reflections> erAt {};            // samples after the pre-delay
    OnePole bandwidth, erTone, lowCut;
    OnePole erToneSide, lowCutSide;                     // the same two filters for the side signal (Width)
    bool sideWas = false;

    double scaleNow = -1.0, scaleWanted = 1.0;
    float duck = 1.0f;                                  // the tail's own fader, down and up around a change of size
    int clearLine = lines, clearAt = 0;                 // after a change of size the lines are emptied a piece per chunk (clearLine == lines: not clearing)
    float lastTone = -1.0f, lastLowCut = -1.0f;
    float dampCoeff = 0.5f, lowCoeff = 0.02f;
};

} // namespace gigrig::fx
