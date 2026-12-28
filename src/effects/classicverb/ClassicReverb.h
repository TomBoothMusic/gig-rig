#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

#include <array>
#include <cstdint>

namespace gigrig::fx
{

/** "classicverb": the classic 1978 studio digital reverb (Tom's idea, 27 Dec 2026; docs/effects.md, "The classic digital
    reverb"). The famous unit's code was never published, so this is not its code: it is built the way that unit is
    known to have been built and set out the way its remote is, with its eight programs and its controls.

    What is copied, and from where (all public: the unit's own manual and later write-ups of it):
      - The tank: a figure-of-eight of two halves, each a wobbled smearing all-pass, a delay, a second all-pass and a
        second delay, each half feeding the other (the design its designer let be published, in the form Jon Dattorro
        wrote down in 1997). Four smearing all-passes in front of it.
      - Split decay: Bass and Mid are reverb times in real seconds, with Xover (Hz) between them; Treble is where the
        highs start dying away sooner. These four are the unit's own faders.
      - Depth: how far away the sound seems: at 0 the first smeared sound is strong (close), at 10 only the tail.
      - Pre: pre-delay up to 200 ms. Diff: how dense the start is. Mod: the slow wobble in the tail that keeps it
        from ringing on one note (the unit's "mode enhancement").
      - The programs: Small hall B, Vocal plate, Large hall B, Chamber, Perc plate, Small hall A, Room, Const plate.
        Each sets the tank's size, how dense it starts and builds, how bright and how it wobbles; the knobs stay
        where they are when the program changes (the unit's IMMED button held down).
      - Vintage (on to start): the old machine's grit. Its converters were 12 bits with gain ranging, and it heard
        nothing over about 10 kHz: the sound into the tank and out of it is cut to 12 bits at its own range and
        filtered at 10 kHz. Off, the tank is clean and as bright as the program is.
      - Freeze (not on the unit; for Tom's over-the-top electric sounds): the tail is held for ever and nothing new
        goes in. Let go, it dies away at the Bass and Mid times.

      - E/L and Early (not on the unit; Tom, 28 Dec 2026, for his front, back and room reverbs in a mix): with E/L on, the
        reverb is two parts, early reflections (a pattern of taps, as long as the program's room is big, then a light
        smear; Depth moves the pattern's weight later and softens its start, so the source sits further back) and the late
        tail (the tank alone), and Early is the share of the early part in per cent: 95 is nearly all early, 5 nearly all
        tail. The two parts are matched in loudness at Early 50. Off (to start), the reverb is as before, to the last sample.

    Reverb is the amount; the dry sound always passes at full level (the mixer takes it away). No delay on the dry sound.
    Width as on the hall: 0 is mono and makes no side signal; up, the tank's left and right taps differ, and the
    two sides together are always the mono reverb, sample for sample. */
class ClassicReverb final : public Effect
{
public:
    ClassicReverb();
    std::string typeId() const override                 { return "classicverb"; }
    bool hasTail() const noexcept override              { return true; }
    double cpuBudgetPercent() const noexcept override   { return 10.0; }

    static constexpr int programs = 9;
    static constexpr int reverbPrograms = 8;            // the eight reverbs; after them the unit's Chorus A
    static constexpr int chorusProgram = 8;
    /** The tank's size against the published design's, for a program (for the checks and the docs). */
    static double sizeOf (int program) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void setProgram (int program) noexcept;
    void chorusChunk (float* const* ch, int numCh, int n, float amount, bool vintage) noexcept;

    struct AllPass
    {
        DelayLine line;
        double length = 2.0;
        float run (float x, float g, double wobble = 0.0) noexcept
        {
            const float d = wobble == 0.0 ? line.readWhole ((int) length - 1) : line.read (length - 1.0 + wobble);
            const float v = x - g * d;
            line.write (v);
            return d + g * v;
        }
    };

    int pReverb, pProgram, pBass, pMid, pXover, pTreble, pDepth, pPre, pDiff, pMod, pVintage, pFreeze, pLowCut, pWidth, pDecayOpt, pSplit, pEarly;

    std::array<AllPass, 4> inDiff;                      // in front of the tank
    std::array<AllPass, 4> tankAp;                      // left 1, left 2, right 1, right 2
    std::array<DelayLine, 4> tankLine;                  // left 1, left 2, right 1, right 2
    std::array<double, 4> tankLen {};
    std::array<float, 2> damp {};                       // the treble decay, one per half
    std::array<float, 4> low {};                        // the bass decay's split, one per delay
    float feedLeft = 0.0f, feedRight = 0.0f;            // what each half hands the other

    DelayLine pre;
    double preNow = 0.0;
    double lfo = 0.0;                                   // the wobble's phase, 0..1
    double scale = 1.0;                                 // samples per sample of the published design
    std::array<int, 7> tapL {}, tapR {};                // where the outputs are read, in the order of tapFrom

    Biquad bandIn, grainIn, grainOut, grainOut2;                   // the input's top end; the old machine's 10 kHz, in and out (L and R)
    Biquad lowCut;                                      // HPF on the wet sound (L and R)
    int programNow = -1, programWanted = 0;
    float duck = 1.0f, frozen = 0.0f;
    int clearPart = 99, clearAt = 0;                    // after a change of program the lines are emptied a piece per chunk
    float lastLowCut = -1.0f, lastBand = -1.0f;

    // Decay Opt: the input now (falls in about 80 ms) and its recent peak (about 3 s), how far it says "playing" (0..1),
    // and the shortening now, which comes in over about 20 ms and lets go over about 250 ms (per chunk).
    static constexpr float optLoss = 0.7f;              // fully playing, the times ring 30% as long
    float inNow = 0.0f, inPeak = 0.0f, playing = 0.0f, optNow = 0.0f;
    float inFall = 1.0f, peakFall = 1.0f;
    std::array<float, 4> gMidWas {}, gLowWas {};          // last chunk's losses: the new ones glide in over the chunk
    bool gainsKnown = false;
    float compNow = 0.0f;                               // log of Mid against 2.2 s, gliding: the level correction
    bool compKnown = false;

    // E/L (28 Dec 2026): the pre-delayed sound, read by the early reflections' taps, then a light smear a side.
    static constexpr int erTaps = 18;
    DelayLine erLine;
    std::array<int, erTaps> erAtL {}, erAtR {};         // where each tap reads, in samples (set with the program)
    std::array<float, erTaps> erSignL {}, erSignR {};
    std::array<float, erTaps> erGainL {}, erGainR {};   // sign and level, set with the program and Depth
    std::array<AllPass, 4> erDiff;                      // left 1, left 2, right 1, right 2
    float lastErDepth = -1.0f;
    float splitNow = 0.0f, earlyNow = 0.5f;             // gliding: E/L in or out, and the early share
    void setEarlyTaps() noexcept;

    // Chorus A (Tom, 28 Dec 2026): eight voices, four a side, read from the pre-delay line, each wandering on its own.
    struct Voice { double cur = 0.0, mid = 0.0, target = 0.0; int left = 0; };
    std::array<Voice, 8> voices {};                     // L1 R1 L2 R2 L3 R3 L4 R4: pair n is the nth slider
    std::array<float, 4> pairGain {};                   // gliding, from the four sliders
    bool pairKnown = false;
    std::uint32_t seed = 22422u;
    double nextRandom() noexcept;                       // -1 .. 1
};

} // namespace gigrig::fx
