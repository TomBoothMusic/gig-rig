#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

#include <array>

namespace gigrig::fx
{

/** "tubedelay": the tube doubler (28 Dec 2026, Tom's delay table; docs/effects.md, "The tube doubler"). A copy of
    the acoustic delay of 1971 whose two delays are two coils of plastic tube with a small speaker at one end and a
    microphone capsule at the other: the sound really travels down the tube. Built from the descriptions of the
    hardware and from the manual of its well-known plug-in copy, whose control names these are (the hardware has
    almost no controls: its delays are fixed).

    How the unit works, and so how this does:

      - Two delays, A and B. On the hardware A is 16 ms and B 14 ms and nothing else: short enough to thicken a
        voice or a guitar, and to spread it left and right, without a flam and without the hollow sound a short
        digital delay gives when the two sides are added together again. Those two times are where this starts.
      - The tube colours the sound: little under 100 Hz, little over about 6 kHz, and a nasal lift in the upper
        middle (COLOR A, the hardware's own). COLOR B is the plug-in's "leveled" tube, flatter, which lets Decay
        run longer. COILS 2 is the sound of both tubes joined end to end: duller, with a second lump lower down.
      - DELAY A / B: the plug-in lets each go from 5 ms to 2.5 s. DECAY A / B feeds a delay back to itself (0 = one
        repeat). ECHO VOLUME A / B: each delay's level, 0 off, 10 about 10 dB up. PAN A / B: where each delay sits.
      - HP FILTER cuts lows going into both delays; TREBLE and BASS are cut and boost on the delayed sound only.
      - SEND off stops new sound going into the delays; what is in them plays out.

    Not the unit's or its copy's: Div A and Div B (with Sync, each delay's own note value) and Mix.

    Stereo: chains are mono. Pan is carried as the side signal (Effect::side): the two sides together are both
    delays at their own levels, wherever the pans are, so a mono output plays the same thing at any pan. */
class TubeDelay final : public Effect
{
public:
    TubeDelay();
    std::string typeId() const override                 { return "tubedelay"; }
    bool hasTail() const noexcept override              { return true; }
    bool hasMeter() const noexcept override             { return true; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    double wantedSeconds (int line) const noexcept;
    void setFilters (double rate) noexcept;

    /** One coil of tube, with what the sound goes through on its way in and what shapes it on its way out. */
    struct Tube
    {
        DelayLine line;
        Biquad low, lump, second, bass, treble;
        OnePole high;
        double now = 0.016, next = 0.016;           // seconds: the delay in use and the one being faded to
        float fade = 0.0f;                          // 0 = on 'now'; rising to 1 = moving to 'next'
        float volume = 0.0f, pan = 0.0f;            // gliding
        void clear() noexcept       { line.clear(); low.clear(); lump.clear(); second.clear(); bass.clear(); treble.clear(); high.clear(); }
    };

    int pDelay[2], pDecay[2], pPan[2], pVolume[2], pHpf, pTreble, pBass, pCoils, pColor, pSend, pFollow, pDiv[2], pMix;
    std::array<Tube, 2> tubes;
    Biquad inputCut;
    float sendNow = 1.0f, level = 0.0f;
    float lastHpf = -1.0f, lastTreble = -100.0f, lastBass = -100.0f;
    int lastCoils = -1, lastColor = -1;
    float loopRoom = 1.0f;                          // how much of a round trip the tube's lift leaves room for
};

} // namespace gigrig::fx
