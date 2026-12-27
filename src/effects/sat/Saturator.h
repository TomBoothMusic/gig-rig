#pragma once

#include "../Effect.h"

#include <array>

namespace gigrig::fx
{

/** "sat": the saturator (Tom, 27-28 Dec 2026; docs/effects.md, "The saturator"). One effect with many kinds of analog
    saturation, studied from the best plug-ins of the kind rather than copied from one box, because saturation is a
    quality of analog gear, not a unit. Up to three bands, split by two crossovers the way a multiband saturator does it,
    each band with its own Type and the knobs those plug-ins share: Drive, Tone (Dark to Bright, a tilt before the
    drive, so it sets which part of the sound is driven hardest), Low Cut before the drive with Thump (a bump at the cut,
    like a tape head), High Cut after it (Steep: 30 dB an octave in place of 6), Dyn (+ puts the punch back,
    - thickens), Mix and Out. Auto keeps the level steady as Drive goes up; Punish adds 20 dB
    of drive to every band. The names and ranges follow the manuals of the plug-ins it was studied from (docs/effects.md, "The saturator").

    Types (only add at the end, the number is saved): Tape, Tube, Trans (transformer), Solid (solid-state), Diode,
    Master (the gentle one for a mix bus) and Fold (the one wild type: a wave folder, Tom's "something wacky").
    Each has three flavours, named on the page (`GR.satFlavours`): tape speed 7.5 / 15 / 30 ips, a valve Clean / Warm /
    Hot, and so on.

    Rules held by its checks:
      - One band, Tape, flavour 15 ips, every other knob where it starts: the old `tape` block, sample for sample. The
        mixer's outputs used to carry `tape`; an older file's tape settings move into this block (Mixer.cpp, conform).
      - Two or three bands with nothing driven: the bands add back to the sound at its own level (crossovers that sum flat).
      - Mix 0: each band's own crossed-over sound; with one band, the sound exactly as it went in.
      - No delay: nothing in the mixer may add one, so there is no oversampling (the rig runs at 96 kHz). */
class Saturator final : public Effect
{
public:
    static constexpr int maxBands = 3, numTypes = 7;
    enum Type { tape = 0, tube, trans, solid, diode, master, fold };

    Saturator();
    std::string typeId() const override             { return "sat"; }
    bool hasMeter() const noexcept override         { return true; }
    double cpuBudgetPercent() const noexcept override { return 8.0; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void update();

    struct BandParams { int type, flav, drive, tone, low, thump, high, steep, dyn, mix, out; };
    struct Band
    {
        BandParams p {};
        Biquad lowCut, thumpBq, tiltLo, tiltHi, pre, de, colour, colour2, top, hc1, hc2;
        OnePole hc6, hc3, dc;
        bool lowOn = false, thumpOn = false, tiltOn = false, highOn = false, steep = false, dcOn = false, dynOn = false;
        int type = 0, flav = 1;
        float lowIn = 0.0f, highIn = 0.0f;
        double in = 1.0, punishUp = 1.0, out = 1.0, mix = 1.0, dyn = 0.0, foldK = 1.0, vf = 1.0, knee = 2.5;
        std::array<double, maxChannels> fast {}, slow {};

        double shape (double u) const noexcept;
        float run (float x, int c, double fastA, double fastR, double slowA, double slowR) noexcept;
        void clear() noexcept;
    };

    std::array<Band, maxBands> bands;
    int pBands, pXlo, pXhi, pPunish, pAuto, pLevel;
    int count = 1;
    bool autoGain = true;
    double level = 1.0, fastA = 0, fastR = 0, slowA = 0, slowR = 0;
    // Linkwitz-Riley crossovers (two Butterworth stages each). Low/rest at xlo; mid/high at xhi; the low band goes
    // through xhi's low and high halves added back together (an all-pass) so all three line up in phase.
    Biquad loA, loB, hiA, hiB;          // xlo: low pass, high pass
    Biquad mLoA, mLoB, mHiA, mHiB;      // xhi on the rest: low pass (mid), high pass (high)
    Biquad apLoA, apLoB, apHiA, apHiB;  // xhi on the low band
    float meterNow = 0.0f;
};

} // namespace gigrig::fx
