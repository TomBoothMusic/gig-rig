#pragma once

#include "../DelayLine.h"
#include "../Effect.h"
#include "../Oversampler.h"

#include <array>
#include <vector>

namespace gigrig::fx
{

/** "steelplate": the plate reverb rebuilt as a real plate (28 Dec 2026, Tom: "do your absolute best to mimic the original
    equipment or the best plugin version available"; docs/effects.md, "The steel plate reverb"). The studio reverb plate
    of the late 1950s: a sheet of cold-rolled steel, 2 m by 1 m and half a millimetre thick, hung in a frame, shaken by
    a coil and heard by two pickups, with a damping plate beside it that is moved nearer to shorten the reverb.
    The old "plate" is untouched and still loads; it is no longer offered for a mixer slot.

    How it is made (the method the makers of the best-known plug-in copy published in 2009: a short convolution for the
    start, a network of delay lines for the tail):

      - The start, 60 ms: what each pickup hears after a click on the driver, added up from every way the sheet can
        ring below 22.5 kHz (about 29,000 modes), by tools/make_plate_onset.py into PlateOnset.h. A thin sheet carries
        high notes much faster than low ones, so each arrival is a quick downward chirp, and within a few thousandths
        of a second the sound is a dense wash: that is what makes a plate a plate, and it is played here exactly.
      - The tail: 32 delay lines mixed into each other (a Hadamard matrix), each with the plate's own loss once round:
        a level and two shelves, set from the plate's measured decay at every pitch. It is fed the first 31 ms of the
        start, so it is made of the plate's own sound, and its level, tone and decay meet the start's where it takes over.
      - The damper: Reverberation Time is the time at 500 Hz, as the plate's gauge reads. A real plate's damper shortens
        the lows far more than the highs (at 1 s the lows and the middle ring about alike; with the damper far away the
        lows ring more than 10 s and the top under 1 s): both the start and the tail follow the measured figures.

    The controls are the plug-in's, by its own words and ranges, so its manual is a guide to ours: Plate Select A B C
    (three plates, each with its own Reverberation Time), Input Filter (a low cut at one of six places, or a shelf cut at
    80 Hz), Width and Balance, Mod Rate and Depth, the two-band Equalizer with its In switch, Pre Delay and Mix.

    Mix is the amount; the dry sound always passes at full level and with no delay, so the mixer can take it away and keep
    only the wet sound (in a mixer slot that is the plug-in's Wet Solo, always).

    Stereo: the chain's sound is the two pickups together; half their difference is the side signal (Effect::side), made
    only while Width or Balance is off zero. The sum of the two sides is always the mono reverb, sample for sample, so a
    wedge, a fill or a mono main mix never changes with Width or Balance. Balance leans the reverb left or right without
    touching that sum.

    The plate works at 48 kHz (44.1 kHz) whatever the rig's rate: at 96 kHz the reverb alone goes down to half the rate and
    back (nothing of a plate is above 20 kHz). */
class SteelPlate final : public Effect
{
public:
    SteelPlate();
    std::string typeId() const override                 { return "steelplate"; }
    bool hasTail() const noexcept override              { return true; }
    bool hasMeter() const noexcept override             { return true; }      // the panel's VU: the reverb leaving the unit
    double cpuBudgetPercent() const noexcept override   { return 8.0; }

    /** The level the VU calls 0: a steady reverb of this size (root mean square) leaving the unit, 18 dB under full scale. */
    static constexpr float meterZero = 0.1259f;

    static constexpr int numPlates = 3;
    static constexpr float timeMin = 0.5f, timeMax = 5.5f;

    /** For the checks and the guide: how fast the sound of a plate dies away at a pitch, in dB per second, at a
        Reverberation Time (seconds at 500 Hz). */
    static double decayRate (int plate, double seconds, double hz) noexcept;
    /** The Reverberation Time a plate has with its damper far away (about 4 s): the setting its start was worked out at. */
    static double sheetTime (int plate) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    void core (const float* in, int m, float* mid, float* side, bool wantSide) noexcept;
    void runBlock() noexcept;
    void setPlate (int plate) noexcept;
    void setDamping() noexcept;
    void scaleStart() noexcept;
    void setFilter (int choice) noexcept;
    void setEq() noexcept;

    static constexpr int block = 32, fftSize = 64, lines = 32, wobbled = 8;

    int pPlate, pTimeA, pTimeB, pTimeC, pFilter, pWidth, pBalance, pRate, pDepth, pEq, pLoFreq, pLoGain, pHiFreq, pHiGain, pPre, pMix;

    // ---- the rate the plate works at ----
    double coreRate = 48000.0;
    int factor = 1;
    HalfBand down, upMid, upSide;
    float carry = 0.0f;
    bool haveCarry = false;
    std::array<float, 2 * chunk + 4> hereMid {}, hereSide {};
    int hereCount = 0;

    // ---- the start: a convolution in pieces of 32 samples ----
    int parts = 0, feedParts = 0;
    std::array<std::vector<float>, numPlates> baseRe, baseIm;      // each plate's start, piece by piece, as spectra (damper far away)
    std::vector<float> startRe, startIm;                            // the plate in use, at the damper's setting
    std::vector<float> pastRe, pastIm;                              // the spectra of the last `parts` pieces of the input
    int head = 0, at = 0;
    std::array<float, block> before {}, now {};
    std::array<float, block> outMid {}, outSide {}, feedMid {}, feedSide {};

    // ---- the tail ----
    std::array<DelayLine, lines> line;
    std::array<int, lines> length {};
    std::array<float, lines> g0 {}, a0 {}, a1 {}, a2 {}, b0 {}, b1 {}, b2 {};      // each line's loss once round: a level and two shelves
    std::array<float, lines> xa {}, ya {}, xb {}, yb {};
    std::array<double, wobbled> lfoRe {}, lfoIm {}, lfoStepRe {}, lfoStepIm {};
    float tailLevel = 0.3f;
    double shelfTan[2] { 0.03, 0.5 };

    // ---- round it ----
    DelayLine pre;
    double preNow = 0.0;
    Biquad filter, eqLow, eqHigh;
    bool filterOn = false, eqRuns = false, sideWas = false;
    float eqAmount = 0.0f;

    int plateNow = -1, filterNow = -1;
    float meterSquare = 0.0f;                               // the VU's own slow average of the reverb leaving the unit
    float timeNow = -1.0f, duck = 1.0f, feedIn = 1.0f;      // the reverb's own fader and the one on what goes into the plate, both for a change of plate
    int hold = 0, changing = 0;
    float lastRate = -1.0f, lastLoF = -1.0f, lastLoG = -100.0f, lastHiF = -1.0f, lastHiG = -100.0f, lastEqAmount = -1.0f;
};

} // namespace gigrig::fx
