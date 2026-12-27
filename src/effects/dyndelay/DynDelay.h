#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

#include <cstdint>

namespace gigrig::fx
{

/** "dyndelay": the dynamic digital delay (28 Dec 2026, Tom's delay table; docs/effects.md, "The dynamic digital delay").
    A copy of the best known studio digital delay of the 1980s, the rack unit as famous in guitar rigs as in control
    rooms. Built from its owner's manual: the control names, the figures in its windows and what each does are the
    unit's own (Tom's rule, 27 Dec 2026), so its manual is this effect's manual.

    One clean delay line, and three things that can each be modulated, each with its own WAVEFORM, SPEED and DEPTH and
    its own MOD key:

      - DELAY: the delay time itself. SINE or RAND sweeps it (chorus at 5 to 50 ms, flanger under 10 ms with FEEDBACK
        up, a doubler at 20 to 80 ms, a "delayed chorus" on long echoes); ENV is a ramp that runs while the playing is
        over the threshold and runs back in the gaps (a pitch dip); TRIG is a sine sweep that only moves while playing.
      - PAN: where the echo sits between left and right. SINE or RAND moves it; ENV swaps sides each time the playing
        starts again after a gap; TRIG sweeps it only in the gaps (a moving tail).
      - DYN: the echo's level. TRIG is the unit's famous ducking: the echo (and its feedback) is held down while
        playing and comes up in the gaps, SPEED being how soon; REVERSE makes it a gate (echo only while playing).
        ENV is a softer compression of the echo that leaves the feedback alone; REVERSE makes it an expander.
        SINE and RAND are a tremolo on the echo.

    FEEDBACK has the unit's two filters, HIGH (2, 4, 8 kHz or off) and LOW (0.1, 0.2, 0.4 kHz or off), which colour
    the repeats only: the first echo comes back untouched. INV turns the feedback upside down (a different flanger).

    What is not the unit's: Sync and Div (the song's tempo in note values, beside the unit's own LEARN, which is the
    rig's tap tempo), and Thresh as one knob (the unit sets it in nine steps of 3 dB from -48 to -24 through a special
    number, one for each of the three).

    What the unit has and this leaves out: panning and tremolo of the DIRECT signal. The dry sound always passes
    untouched and at full level here, as from every effect in the rig, so the mixer can take it away and keep the echo.

    Stereo: chains are mono. The echo's pan position is carried as a side signal (Effect::side): left is the chain's
    sound plus it, right minus it, so a wedge, a fill or a mono main mix plays exactly the echo it would with PAN off. */
class DynDelay final : public Effect
{
public:
    DynDelay();
    std::string typeId() const override                 { return "dyndelay"; }
    bool hasTail() const noexcept override              { return true; }
    double cpuBudgetPercent() const noexcept override   { return 5.0; }
    /** How far DYN is holding the echo down just now, in dB (0 or less). */
    bool hasMeter() const noexcept override             { return true; }

    static constexpr double maxSeconds = 4.0;
    /** The feedback filters' settings, in the order of the choices (kHz; the first HIGH and the first LOW are off). */
    static constexpr double highHz[4] { 33000.0, 8000.0, 4000.0, 2000.0 };
    static constexpr double lowHz[4]  { 0.0, 100.0, 200.0, 400.0 };

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    double targetSamples() const noexcept;

    /** One of the three modulators: turns its waveform, SPEED and whether the playing is over the threshold into a
        figure, -1 to 1 for the swept ones (SINE, RAND, TRIG) and 0 to 1 for ENV's ramp. */
    struct Mod
    {
        double phase = 0.0, from = 0.0, to = 0.0, ramp = 0.0;
        std::uint32_t seed = 0x2290u;
        void clear (std::uint32_t s) noexcept       { phase = from = to = ramp = 0.0; seed = s; }
        double sine (double hz, double rate) noexcept;
        double random (double hz, double rate) noexcept;
        /** A ramp that runs up at SPEED while `up`, and back at the same pace while not. */
        double rampTo (bool up, double hz, double rate) noexcept;
    };

    int pFollow, pDivision, pTime, pFeedback, pMix, pHigh, pLow, pInv;
    int pDelayMod, pDelayWave, pDelaySpeed, pDelayDepth;
    int pPanOn, pPan, pPanMod, pPanWave, pPanSpeed, pPanDepth;
    int pDynMod, pDynWave, pDynSpeed, pDynDepth, pReverse, pThresh;

    DelayLine line;
    OnePole loopHigh, loopLow;
    double highNow = 33000.0, lowNow = 5.0;      // the filters' frequencies as they glide
    double tapA = 0.0, tapB = 0.0;               // samples: the echo now, and the one being faded to
    int fadeLeft = 0, fadeLength = 1;
    Mod delayMod, panMod, dynMod;
    double sweep = 0.0;                          // the delay's sweep, glided: 0 = the time in the window, 1 = a quarter of it
    double panNow = 0.0;                         // -1 right .. 1 left, glided
    bool panSide = false;                        // ENV panning: which side it is on
    double env = 0.0;                            // how loud the sound coming in is
    bool playing = false;                        // over the threshold (with a little hold, so a note's own swings do not flap it)
    int holdLeft = 0;
    double dynNow = 1.0, fbDynNow = 1.0;         // the echo's and the feedback's gain from DYN, glided
    double invNow = 1.0;                         // 1 or -1, glided
};

} // namespace gigrig::fx
