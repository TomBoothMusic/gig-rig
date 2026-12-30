#pragma once

#include "../Effect.h"
#include "../Oversampler.h"
#include "WahCircuit.h"

namespace gigrig::fx
{

/** "circuitwah": the classic inductor wah pedal, worked out from its circuit (30 Dec 2026, Tom: an emulation "really
    close" to a good one of the well-known wahs, with the sweep still adjustable; docs/effects.md, "The wah, from the
    circuit"). The first wah, `wah`, is untouched and both are offered until Tom picks.

    The whole two-transistor circuit is solved every sample (circuitwah::Solver): the gain stage, the coil with what
    it loses, the Q resistor across it, the sweep capacitor, the follower that feeds the pot's wiper back, both
    transistors as the textbook pair of junctions, so the pedal clips softly on its own peak as the real one does.
    Nothing is a made-up curve: the peak's place, height and width along the travel all come out of the parts.

    Models (only ever add at the end): Classic, the pedal made since the 1990s with its input buffer; Sixties, the
    Italian-made original. Which are offered, and how well each is sourced, is in the guide. No maker's name or model
    number here: Tom's screens take the real names from his Gear names.txt.

    Settings. Pedal is the foot (heel 0, toe 100; the same id as the first wah's, so the expression pedal, the toe
    switch and a held switch work it). Q is the resistor across the coil in kilohms and Range the sweep capacitor in
    nanofarads: both start at the classic pedal's parts (33 and 10). The feel under the foot: Heel Stop and Toe Stop
    (where on the rocker's travel the ends are), Gear (the rack moved along the pot's pinion: the same travel on
    another part of the pot's track) and Taper (the pot's law). Glide is how fast the pedal travels, as the first
    wah's. Level.

    No delay at 88.2 kHz and above (the rig's 96 kHz); at 44.1 and 48 kHz it runs four times over and says how late
    that makes it. Volts: 0.5 of full scale is a volt at the jack, as every drive here. Ids: never rename. */
class CircuitWah final : public Effect
{
public:
    CircuitWah();
    std::string typeId() const override             { return "circuitwah"; }
    int latencySamples() const noexcept override    { return oversampled ? os.latencySamples() : 0; }
    double cpuBudgetPercent() const noexcept override   { return 8.0; }
    // The standard checks' note sits on the heel's peak with the biggest Range capacitor in, so "the music alone" there
    // is the peak at its tallest. At 220 Hz the peak only passes the note on Range's way between its ends, and its honest
    // 19 dB read as a click. This effect's own checks hold a jumped Range to the peak held on a 220 Hz note.
    double checkToneHz() const noexcept override        { return 160.0; }

    /** What Level 0 takes off the real pedal's output, in dB, so that the wah swept heel to toe is as loud as the pedal
        switched off (Tom, 30 Dec 2026: no jump in level when it comes in). Measured, per model. The checks that hold the
        sound to the circuit's own volts set Level to minus this. */
    static double evenDb (int model) noexcept;
    /** The parts as the settings have them (model, Q in kilohms, Range in nanofarads). For the checks. */
    static circuitwah::Parts partsFor (int model, double qKilohms, double rangeNanofarads) noexcept;

private:
    void onPrepare (double newRate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void fit (bool always) noexcept;

    int pModel, pPedal, pQ, pRange, pHeel, pToe, pGear, pTaper, pGlide, pLevel;

    Oversampler os;
    bool oversampled = false;
    circuitwah::Solver solver;
    double inner = 96000.0;
    int modelNow = -1;
    double qNow = -1.0, rangeNow = -1.0;
    double pos = 0.0;                           // the pedal after its travel, 0..1
    double posDone = -1.0;                      // what the wiper was last worked out for
    double bufferA = 0.0, bufferX = 0.0, bufferY = 0.0;     // the input buffer's low cut
};

} // namespace gigrig::fx
