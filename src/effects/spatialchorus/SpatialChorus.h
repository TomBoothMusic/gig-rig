#pragma once

#include "../DelayLine.h"
#include "../Effect.h"

#include <array>
#include <atomic>

namespace gigrig::fx
{

/** "spatialchorus": the studio rack chorus of 1979 with four push buttons and no knobs (28 Dec 2026, Tom's ask: a
    rack chorus for the mixer's effect slots; docs/effects.md, "The spatial chorus"). Built from the unit's own
    service notes (its circuit diagram and its adjustment table), with the manual of its best-known plug-in copy
    as a second opinion. No maker's name or model number here: Tom's own file names it on his screens.

    How the unit works, and so how this does:

      - Two short delays on analog delay chips, one for each side. A slow triangle sweeps one delay longer while it
        sweeps the other shorter, so the two sides drift against each other and never against the dry sound in the
        same way at once. That is why it widens without the wobble of an ordinary chorus.
      - The four DIMENSION MODE buttons pick how far and how fast (the service notes' own table):
            1    8 to 12 ms, one sweep every 4 seconds      the gentlest
            2    5 to 10 ms, every 4 seconds
            3    6 to 9 ms,  every 2 seconds
            4    6 to 9 ms,  every 2 seconds, with the cross-mix below turned up three times
        and the buttons can be pushed in together on the real unit: 1+4 and 2+4 are 1 and 2 with 4's cross-mix.
      - The output mix, read from the circuit diagram. Each side plays: the dry sound; the OTHER side's delay, whole;
        and its OWN delay upside down and with its lows taken out (482 Hz, 6 dB an octave), at 0.31 of the level in
        modes 1 to 3 and at 0.99 in mode 4. So above about 500 Hz in mode 4 the two delays all but cancel when the
        sides are added together (a mono speaker hears almost only the dry sound) and double when the sides are
        heard apart: wide in stereo, clean in mono.
      - The dry sound gets a little bass back (a copy through a 226 Hz low-pass, +1.7 dB at the bottom), and with the
        effect on the whole output is 3.25 dB down, so on and off are about as loud.
      - Each delay chip sits inside a noise reducer: the lows are turned down 15 dB going in (and back up coming
        out), a compressor halves the dynamic range before the chip and an expander doubles it after, both with a
        quick 2.2 ms ear. Steep filters hold the delayed sound to about 9 kHz.

    Not the unit's own, on the strip under its face: Mix (100 = the unit's own balance) and Width (10 = the unit's
    own stereo, 0 = the two sides as one).

    Stereo: chains are mono. The unit's INPUT MODE switch is taken as MONO (one signal feeds both delays). The sum
    of the two sides goes down the chain and half their difference is the side signal (Effect::side), so a mono
    output plays what the unit's two outputs give when they are added together.

    As a mixer effect (the text "send" = "1", set by the mixer and never saved) the input passes whole and only the
    two delays are added, so the mixer's return is the delays alone and the channel's own dry sound is untouched. */
class SpatialChorus final : public Effect
{
public:
    SpatialChorus();
    std::string typeId() const override                 { return "spatialchorus"; }
    bool hasMeter() const noexcept override             { return true; }
    void setText (const std::string& key, const std::string& value) override   { if (key == "send") asSend.store (value == "1"); }

    /** One place of the mode setting: the sweep's two ends in ms, how long one sweep there and back takes, and how
        much of a side's own delay comes back upside down. The service notes' figures. Also for the checks. */
    struct Mode { double shortMs, longMs, seconds; float cross; };
    static Mode modeAt (int choice) noexcept;
    static constexpr int numModes = 6;

    /** What the level meter calls 0 dB: a peak of this much (about -12 dB under full scale). */
    static constexpr float meterZero = 0.25f;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    /** What comes after one delay chip: the filters that smooth its steps, the expander and the bass put back. */
    struct After
    {
        Biquad smooth, smoothMore;
        OnePole smoothOne, lowsBack;
        float heard = 0.0f;                         // the expander's ear
        void clear() noexcept       { smooth.clear(); smoothMore.clear(); smoothOne.clear(); lowsBack.clear(); heard = 0.0f; }
    };

    int pMode, pMix, pWidth;
    DelayLine line;                                 // one line, read in two places: both chips are fed the same sound
    OnePole rumbleCut, lowsDown, bassCopy, ownMid, ownSide;
    Biquad guard, guardMore;
    std::array<After, 2> after;
    float pressed = 0.0f;                           // the compressor's ear
    double phase = 0.25;                            // the sweep: 0..1, a triangle
    double filterMs = 0.0;                          // what the filters round the chip add to its delay
    int modeNow = 0, modeNext = 0;
    float fade = 0.0f;                              // 0 = on modeNow; rising to 1 = moving to modeNext
    float cross = 0.31f;                            // gliding
    float peak = 0.0f;
    bool sideWas = false;
    std::atomic<bool> asSend { false };
};

} // namespace gigrig::fx
