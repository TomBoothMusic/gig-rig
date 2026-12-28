#pragma once

// The mixer's own processing blocks (built 26 Nov 2026, see docs/mixer.md). They follow the
// same Effect interface as every pedal-style effect, so the standard checks in
// EffectChecks.cpp run on them and a Chain can hold them, but they are listed apart
// (mixerEffectTypes() in Registry.cpp) so the Effects tab does not offer them: the design
// keeps guitar-style effects out of the mixer and mixer blocks out of the pedal chains.
//
// Their ids and setting ids are saved in act, venue, monitor and output presets on Tom's
// disk: never rename them, only add.
//
// None of them adds delay (the line delay adds exactly the delay it is set to, on purpose).

#include "../Effect.h"

#include <array>
#include <atomic>
#include <vector>

namespace gigrig::fx
{

/** A "state variable" filter (the Zavalishin / Simper kind): stays smooth while its
    frequency and gain move, so sweeping a band while playing never clicks. */
struct MixSvf
{
    double a1 = 1, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0;
    std::array<double, maxChannels> s1 {}, s2 {};

    float run (float x, int c) noexcept
    {
        const auto i = (size_t) c;
        const double v3 = x - s2[i];
        const double v1 = a1 * s1[i] + a2 * v3;
        const double v2 = s2[i] + a2 * s1[i] + a3 * v3;
        s1[i] = 2.0 * v1 - s1[i];
        s2[i] = 2.0 * v2 - s2[i];
        return (float) (m0 * x + m1 * v1 + m2 * v2);
    }

    void clear() noexcept   { s1 = {}; s2 = {}; }
    void flat() noexcept    { m0 = 1.0; m1 = 0.0; m2 = 0.0; }

    /** True when this filter gives back every sample exactly as it came, whatever it remembers: a bell or a shelf at
        0 dB (its three mix figures are then exactly 1, 0, 0, and run() returns x to the last bit). Such a band can be
        left out of the work altogether (28 Dec 2026): see MixEq::processChunk. */
    bool passes() const noexcept    { return m0 == 1.0 && m1 == 0.0 && m2 == 0.0; }

    /** The band around hz only, at its own level at hz (the dynamic EQ's ear, 18 Dec 2026). */
    void bandPass  (double rate, double hz, double q) noexcept;

    void highPass  (double rate, double hz, double q) noexcept;
    void lowPass   (double rate, double hz, double q) noexcept;
    void bell      (double rate, double hz, double q, double db) noexcept;
    void lowShelf  (double rate, double hz, double db) noexcept;
    void highShelf (double rate, double hz, double db) noexcept;

private:
    void set (double g, double k) noexcept
    {
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
};

//==============================================================================
/** "mixeq": the mixer's parametric EQ, on every channel and every output. A low cut, a low
    shelf, six fully sweepable bells (frequency, gain and width each), a high shelf and a
    high cut: the CQ12T's layout with the Wing's extra bands.

    Low cut at 20 Hz and High cut at 20 kHz are as good as off.

    Dynamic bands (Tom's wanted-later list, built 18 Dec 2026; docs/mixer.md, "Dynamic EQ"): each bell
    also has a Thresh and a Range. With Range at 0, where every band starts and where every file saved
    before reads, the bell is the ordinary bell it always was, sample for sample, and nothing more is
    worked out. Moved off 0, the bell listens to its own part of the sound (the band around its Freq, at
    its Q, of the sound coming INTO the EQ): as that goes over Thresh, the bell moves from its Gain
    towards Gain + Range, by (over Thresh) x (1 - 1 / Ratio) dB and never further than Range. A negative
    Range cuts a band only while it is loud (a boomy note, a harsh "ah", sibilance); a positive one lifts
    it only while it is loud. Each band has its own Att, Rel and Ratio (Tom, 18 Dec 2026). */
class MixEq final : public Effect
{
public:
    MixEq();
    std::string typeId() const override     { return "mixeq"; }
    SideRule sideRule() const noexcept override { return SideRule::rides; }     // Effect.h: a side signal from an earlier stereo effect in the chain

    static constexpr int numBells = 6;     // four at first; B5 and B6 added 7 Dec 2026

    /** How far each bell's dynamics have moved it from its Gain just now, in dB (0 when still). The audio thread
        writes, any thread reads: for the checks and, later, the screens. */
    float dynamicDb (int bellIndex) const noexcept  { return moved[(size_t) bellIndex].load (std::memory_order_relaxed); }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pLowCut, pHighCut, pLsf, pLsg, pHsf, pHsg;
    std::array<int, numBells> pF {}, pG {}, pQ {};
    std::array<int, numBells> pThr {}, pRange {}, pAttack {}, pRelease {}, pRatio {};
    MixSvf lowCut, lowShelf, highShelf, highCut;
    std::array<MixSvf, numBells> bell, ear;     // ear: the part of the sound a dynamic bell listens to
    std::array<double, numBells> env {};        // how loud that part is (a level, not dB)
    std::array<bool, numBells> listening {};
    std::array<std::atomic<float>, numBells> moved {};
};

//==============================================================================
/** "mixcomp": the channel and output compressor. Since 28 Dec 2026 (Tom: make it a true copy of the 1970s VCA
    compressor whose face it wears, and keep what he relies on) it is two things behind one switch, **Auto**:

    Auto on (how a new one starts): the original, from its own specification sheet. It has three knobs, Threshold,
    Compression (1:1 to infinity:1) and Output Gain (20 dB either way), and no attack or release controls, because
    its timing is its detector's: it measures the true RMS level (the mean of the square, over 36 ms), so it catches
    a 10 dB jump in 15 ms, a 20 dB jump in 5 ms and a 30 dB jump in 3 ms, and lets go at a steady 120 dB a second,
    whatever the knobs say. Hard knee, feed-forward (it measures what comes in, never what goes out), and a trace of
    the VCA's second harmonic. Attack and Release do nothing in Auto; Knee (ours) still rounds the corner, 0 = the
    original's hard knee.

    Auto off ("Manual"): the rig's first compressor exactly as it was, to the last sample: a peak detector with
    Attack, Release and Knee. Every act saved before the switch existed reads as Manual (Mixer.cpp, conform), so no
    saved mix changed its sound.

    In both: Compression fully up is infinity:1; on two channels it turns both down together; SC HPF is a low cut on
    what it listens to only (off when fully down); the Key (setKey) makes it listen to another sound. Its meter
    shows how far it is turning down now. docs/mixer.md, "The channel compressor". */
class MixComp final : public Effect
{
public:
    MixComp();
    std::string typeId() const override         { return "mixcomp"; }
    SideRule sideRule() const noexcept override { return SideRule::follows; }     // Effect.h: a side signal from an earlier stereo effect in the chain
    bool hasMeter() const noexcept override     { return true; }

    /** A key (an outside side-chain): for the next process() call the compressor listens to this
        sound in place of the one it is working on, through its SC HPF, and turns the one it is
        working on down by what it hears there. One sample for each sample of that call; only that
        call. Audio thread. The mixer uses it to duck a channel by another (Mixer.h, compKey). */
    void setKey (const float* keySound) noexcept    { key = keySound; }

    /** The original's detector: the time its mean-square takes, in seconds. Its release rate in dB a second is
        10 / (ln 10 x this): 120 dB a second, as the specification says. */
    static constexpr double rmsSeconds = 10.0 / (2.302585092994046 * 120.0);
    /** The VCA's second harmonic: 0.075% at the unit's nominal level (a sine 18 dB under full level RMS). */
    static constexpr double vcaSecond = 0.006;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void runManual (float* const* ch, int numCh, int n) noexcept;

    int pThreshold, pRatio, pAttack, pRelease, pKnee, pMakeup, pListenCut, pAuto;
    ListenCut listen;
    const float* key = nullptr;
    double env = 0.0, gr = 0.0;                 // Manual: the peak detector and the gain reduction it glides
    double ms = 0.0;                            // Auto: the mean of the square of what it listens to
    double blend = -1.0;                        // 0 Manual, 1 Auto, between while the switch fades over; -1 = take the switch's place at once
    std::array<double, maxChannels> dc {};      // what the second harmonic adds that is no sound (taken out again)
};

//==============================================================================
/** "notches": six narrow cuts for feedback notes and room booms, on an output. Each has a
    frequency and a depth; one Width sets how narrow they all are. A notch at 0 dB does nothing. */
class Notches final : public Effect
{
public:
    Notches();
    std::string typeId() const override     { return "notches"; }
    SideRule sideRule() const noexcept override { return SideRule::rides; }     // Effect.h: a side signal from an earlier stereo effect in the chain

    static constexpr int count = 6;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    std::array<int, count> pF {}, pCut {};
    int pWidth;
    std::array<MixSvf, count> notch;
};

//==============================================================================
/** "limiter": the last thing on an output. Nothing leaves louder than the Ceiling, ever:
    it turns down the instant a peak arrives (no look-ahead, so no added delay) and lets go
    over the Release time. Set just under where the speaker's own limiter starts, it catches
    the peaks first. Its meter shows how far it is turning down now. */
class Limiter final : public Effect
{
public:
    Limiter();
    std::string typeId() const override         { return "limiter"; }
    bool hasMeter() const noexcept override     { return true; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pCeiling, pRelease;
    double gain = 1.0;
};

//==============================================================================
/** "linedelay": holds an output back by a set time, to line a far speaker up with the
    near ones. It goes to 300 ms, a little over 100 metres (Tom, 7 Dec 2026: he will never need more, and a
    shorter travel makes the knob finer; it went to 700 before, and a venue saved with more than 300 now reads 300). At 0 ms it is a straight wire.
    Changing the time fades from the old delay to the new one over 20 ms. */
class LineDelay final : public Effect
{
public:
    LineDelay();
    std::string typeId() const override     { return "linedelay"; }
    SideRule sideRule() const noexcept override { return SideRule::rides; }     // Effect.h: a side signal from an earlier stereo effect in the chain
    int latencySamples() const noexcept override;

    static constexpr double maxMs = 300.0;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pMs;
    std::array<std::vector<float>, maxChannels> line;
    int size = 0, writeAt = 0, delayNow = 0, delayNext = 0;
    bool fading = false, primed = false;
    float fade = 0.0f, fadeStep = 0.0f;
};

//==============================================================================
/** "wetfilter": a low cut and a high cut for the wet sound of a mixer reverb or delay, so a
    clearly audible effect on a voice stays clean (no rumble, no hiss of esses). 20 Hz and
    20 kHz are as good as off. */
class WetFilter final : public Effect
{
public:
    WetFilter();
    std::string typeId() const override     { return "wetfilter"; }
    SideRule sideRule() const noexcept override { return SideRule::rides; }     // Effect.h: a side signal from an earlier stereo effect in the chain

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pLowCut, pHighCut;
    MixSvf lowCut, highCut;
};

} // namespace gigrig::fx
