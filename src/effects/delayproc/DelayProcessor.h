#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

#include <cstdint>
#include <vector>

namespace gigrig::fx
{

/** "delayproc": the digital delay processor (28 Dec 2026, Tom's delay table; docs/effects.md, "The digital delay
    processor"). A copy of the studio digital delay of the early 1980s that players love for its character: the one
    with the sweeping clock and the big red figures. Built from its maker's owner's manuals (this unit's and its
    smaller brother's) and from the manual of the best known plug-in copy; the control names are the unit's own.

    What makes it itself, and so what this does:

      - The delay is a memory read out by a CLOCK, and every control that changes the delay does it by changing
        the clock's speed, never by moving where the memory is read. So a slower clock makes the delay longer AND
        plays what is already in the memory lower and slower, at once, like a tape slowed down; and it narrows the
        bandwidth (16 kHz at full speed). That is the whole sound of its sweeps.
      - X2 halves the clock: twice the delay, 6 kHz bandwidth.
      - VCO SWEEP: MANUAL sets the delay from half (X.5) to one and a half times (X1.5) the figure in the window.
        DEPTH hands that range over to the automatic sweep (at 10 MANUAL does nothing, as the manual says).
        WAVEFORM blends the sweep's source: sine at one end, the playing's own envelope in the middle (a loud note
        pushes the delay longer, so its echo dips in pitch), a square wave at the other end (the delay jumps between
        two lengths, the echoes between two pitches). RATE is the sine's and square's speed, 0.1 to 10 Hz.
      - FEEDBACK 0 to 10, with FDBK INV and HI CUT (a gentle cut from 6 kHz, in the feedback only). At 10 what is in
        the memory goes round at full strength.
      - INF RPT holds what is in the memory and plays it round and round, with nothing lost and nothing new let in;
        the clock still works, so MANUAL and the sweep bend the held phrase.
      - INPUT: the unit's input stage runs into a soft limiter, part of its warmth. 5 is as the sound comes; higher
        leans on the limiter harder. As on the tape echo the echo's loudness is evened out after.
      - OUTPUT MIX is how much of the delay is added; DLY INV turns it upside down. The sound itself passes untouched.

    Not the unit's: Sync and Div (the figure in the window set from the song's tempo; the unit has a metronome
    clock instead) and Width (the repeats fall left, right, left; the two sides together are the mono sound). */
class DelayProcessor final : public Effect
{
public:
    DelayProcessor();
    std::string typeId() const override                 { return "delayproc"; }
    bool hasTail() const noexcept override              { return true; }
    bool hasMeter() const noexcept override             { return true; }

    /** How many times the figure in the window the delay really is, for MANUAL (0.5 to 1.5), DEPTH (0 to 10) and the
        sweep's signal (-1 to 1): the manual's rule that DEPTH takes MANUAL's range over. */
    static double multiplier (double manual, double depth, double sweep) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    double wantedTicks() const noexcept;

    /** One reader of the memory: the newest sample written at or before the clock count it wants. */
    struct Reader
    {
        std::int64_t at = 0;
        double frac = 0.0;
    };

    void find (Reader&, double count) const noexcept;       // from anywhere (a search)
    void follow (Reader&, double count) const noexcept;     // from where it was (a few steps)
    float take (const std::vector<float>& from, const Reader&) const noexcept;
    void setBand (double clock) noexcept;

    int pInput, pFeedback, pFbInv, pHiCut, pMix, pDlyInv, pTime, pX2, pRpt, pManual, pDepth, pWaveform, pRate, pFollow, pDivision, pWidth;

    std::vector<float> memory, sideMemory;
    std::vector<double> counts;         // the clock's count when each sample was written
    std::int64_t written = 0;           // samples written so far
    std::int64_t silentBefore = 0;      // a reset clears nothing: every sample written before this one reads as silence
    int mask = 0;
    double count = 0.0;                 // the clock's count now
    double clockNow = 1.0;              // the clock's speed, gliding (1 = one count a sample)
    double manualNow = 1.0;             // MANUAL, with its weight

    Reader reader, next;                // `next` while the figure in the window is changing: a crossfade to the new length
    double ticks = 0.0, nextTicks = 0.0;
    float fade = 0.0f;                  // 0 = `reader` alone; rising to 1 = `next` takes over
    bool fading = false;

    bool held = false;                  // INF RPT
    double holdFrom = 0.0, holdLength = 1.0, holdAt = 0.0;
    float holdNow = 0.0f;               // 1 on the phrase's first time round (it carries straight on from the echo), 0 after
    float gate = 1.0f;                  // the few ms of fade down and up when the hold is let go
    bool releasing = false;

    Biquad inBand[2], outBand[2], sideInBand[2], sideOutBand[2];
    OnePole cut, sideCut;
    double lastBand = -1.0;
    float back = 0.0f, sideBack = 0.0f;
    bool sideOn = false;
    int sideClear = -1;

    Lfo lfo;
    float envelope = 0.0f, level = 0.0f, invNow = 1.0f, fbInvNow = 1.0f, cutNow = 0.0f;
};

} // namespace gigrig::fx
