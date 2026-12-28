#pragma once

// "cleancomp": the clean mastering compressor of the recording mix's master chain (Tom, 28 Dec 2026: "I usually have two
// compressors on my mix bus in series ... both at a maximum of 1-2 dB. One very fast, the next one slower", and the one he
// uses for it is a well-known free digital mastering compressor that copies no older unit). Made from that compressor's
// manual, with its own control names so the manual works as a guide (no maker's name here: Tom's Gear names.txt has it).
//
// What the manual says and what this does:
//  - Two detectors side by side, a PEAK path that follows the waveform and an RMS path that follows the energy; whichever asks
//    for more reduction at a moment has the say. The RMS path's attack is slower than Attack; its release freezes when the
//    sound stops suddenly (no swell of the noise in a gap). The peak path lets go quicker after a short, sharp hit (the
//    "accelerated" release), so a snare or a strum's click is not followed by a dip.
//  - Threshold is the RMS path's; Peak Crest puts the peak path's threshold that much higher. Full left switches the RMS path
//    off, full right the peak path. 3 to 8 dB is where the manual says it is at its best.
//  - Soft Knee (the knee reaches below Threshold), Ratio 1.1 to 7, Attack, Release Peak, Release RMS.
//  - Low Freq Relax: a high pass on what it listens to (25 to 500 Hz, slope Off, 3, 6 or 12 dB an octave; 3 dB is the
//    manual's pick for music, which falls about 3 dB an octave).
//  - Stereo Sensitivity (Diff): 0 % listens to the sum of the two sides (the stereo width may swell under reduction), 100 %
//    to the louder side. Left and right are always turned down together.
//  - Makeup, Dry Mix (the untouched sound added back, a two-channel mixer with Makeup; fully down is off) and Output.
//  - With no reduction it passes every sample exactly as it came (Makeup 0 dB, Dry Mix off, Output 0 dB).
// Not copied: its oversampling (the mixer may add no delay), its frequency-dependent ratio and its Delta listen switch.
// The ranges of Attack and the two releases are not in the manual: ours (assumptions, to be checked against the plug-in).
//
// Setting ids (on Tom's disk: never rename, only add at the end): threshold, crest, knee, ratio, attack, relpeak, relrms,
// relax, slope, diff, makeup, dry, output.

#include "../Effect.h"

#include <array>
#include <functional>

namespace gigrig::fx
{

class CleanComp final : public Effect
{
public:
    CleanComp();
    std::string typeId() const override         { return "cleancomp"; }
    bool hasMeter() const noexcept override     { return true; }       // its reduction, in dB (0 or below)
    bool hasLamp() const noexcept override      { return true; }       // lit while the RMS path has the say (the manual's release LEDs)
    SideRule sideRule() const noexcept override { return SideRule::follows; }

    /** The reduction in dB (0 or more) the gain computer asks for at `overDb` over its threshold. */
    static double reductionFor (double overDb, double kneeDb, double ratio) noexcept;

    static constexpr float crestLeast = -6.0f, crestMost = 18.0f;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    // One first-order section of the listening filter: (s + wz) / (s + wp), made by the bilinear transform.
    struct Shelf
    {
        double b0 = 1, b1 = 0, a1 = 0;
        std::array<double, 2> x1 {}, y1 {};
        void set (double rate, double zeroHz, double poleHz) noexcept;
        double run (double x, int c) noexcept;
        void clear() noexcept { x1 = {}; y1 = {}; }
    };
    struct HighPass2
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<double, 2> z1 {}, z2 {};
        void set (double rate, double hz) noexcept;
        double run (double x, int c) noexcept;
        void clear() noexcept { z1 = {}; z2 = {}; }
    };

    void setFilter() noexcept;
    double listen (double x, int c) noexcept;

    int pThreshold = 0, pCrest = 0, pKnee = 0, pRatio = 0, pAttack = 0, pRelPeak = 0, pRelRms = 0,
        pRelax = 0, pSlope = 0, pDiff = 0, pMakeup = 0, pDry = 0, pOutput = 0;
    std::array<Shelf, 4> pink;          // 3 dB an octave: four sections, two octaves apart
    Shelf first;                        // 6 dB an octave
    HighPass2 second;                   // 12 dB an octave
    float filterHz = -1.0f;
    int filterSlope = -1;

    double peakEnv = 0.0;               // the peak path, linear
    double msFast = 0.0, rmsEnv = 0.0;  // the RMS path: mean square over 10 ms, then its level (linear)
    double gr = 0.0;                    // the reduction now, dB
};

void cleanCompChecks (const std::function<void (bool, const std::string&)>& check);

} // namespace gigrig::fx
