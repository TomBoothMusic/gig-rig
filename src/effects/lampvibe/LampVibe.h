#pragma once

#include "../Effect.h"

#include <array>

namespace gigrig::fx
{

/** The parts of the 1969 photocell vibe that move: the oscillator, the lamp it drives and the four light cells round
    the lamp. Plain sums, no sound in it, so the checks can work it by itself. Every figure is from a published
    source or is said to be ours: docs/effects.md, "The photocell vibe, from the circuit". */
namespace lampvibe
{
    constexpr int numCells = 4;

    // ---- the four phase stages (measured on an original unit: the 2019 conference paper's table) ----
    constexpr double phaseCap[numCells]   { 15.0e-9, 220.0e-9, 470.0e-12, 4.7e-9 };    // farads
    constexpr double blockCap             = 1.0e-6;                                    // in series with every cell
    constexpr double seriesOhms           = 4700.0;                                    // in series with every cell
    constexpr double emitterGain[numCells]   { 1.01, 0.98, 0.97, 0.95 };               // the side that does not turn the sound over
    constexpr double collectorGain[numCells] { 1.11, 1.09, 1.10, 1.09 };               // the side that does
    constexpr double restOhms[numCells]   { 405.0e3, 233.0e3, 290.0e3, 240.0e3 };      // each cell's average
    constexpr double leastOhms[numCells]  { 12.7e3, 6.86e3, 7.69e3, 6.22e3 };          // its lowest, lamp at its brightest
    constexpr double darkOhms[numCells]   { 2.79e6, 2.59e6, 3.32e6, 4.16e6 };          // its highest

    // ---- the lamp (a 28 volt, 40 milliamp bulb in the collector of a driver whose emitter resistor sets its current) ----
    constexpr double ratedKelvin   = 2100.0;    // ours, from the bulb's rated light for its power (about 4 lumens a watt)
    constexpr double ratedAmps     = 0.040;
    constexpr double ratedOhms     = 700.0;     // 28 V / 40 mA, hot
    constexpr double driverOhms    = 175.0;     // the driver's emitter: 150 fixed in some units, 68 + a trimmer in the copy's notes ("likes about 200")
    constexpr double driverVolts   = 21.5;      // the 22 V rail less the driver's own drop
    constexpr double restGlow      = 0.60;      // the filament's temperature at rest, as a share of rated: about 1260 K, the "dim orange glow" the trimmer is set for
    constexpr double lampMs        = 12.0;      // ours: how fast the filament follows a small change at its rated heat; slower by the cube as it dims
    constexpr double lightKelvin   = 24800.0;   // Planck's law at 580 nm, about where a cadmium sulphide cell sees best

    // ---- the cells ----
    constexpr double cellMs        = 40.0;      // ours (the open-source model uses 45): a cell's time at its resting resistance...
    constexpr double cellQuicker   = 0.5;       // ...and it is quicker by the square root of how far the light has pulled it down
    constexpr double cellLeastMs   = 2.5;       // never quicker than this (the open-source model's figure)

    // ---- the oscillator ----
    constexpr double slowestHz     = 0.5;       // ours, from the speed pedal's resistor range (15.6 to 1) under the measured top
    constexpr double fastestHz     = 7.6;       // measured (the paper)

    constexpr double fullSwing     = 0.5;       // ours: the wave at the driver with Intensity full, at 2 Hz, as a share of the resting current

    /** How big the oscillator's wave is at a speed, 1 at 2 Hz: it grows with speed (the copy's notes; how much is ours). */
    double swingAt (double hz) noexcept;

    struct Works
    {
        /** Puts the lamp at its resting glow and the cells at rest. */
        void rest() noexcept;
        /** One step of `seconds`: the oscillator's wave now (-1 to 1), the speed in Hz and Intensity as a share (0 to 1). */
        void step (double seconds, double wave, double hz, double intensity) noexcept;
        /** The lamp driven straight by a current (a share of rated), for the checks. */
        void stepCurrent (double seconds, double current) noexcept;

        double ohms (int cell) const noexcept;          // the cell alone
        double glow = restGlow;                         // the filament's temperature, as a share of rated
        std::array<double, numCells> pulled { 1, 1, 1, 1 };     // each cell's light-made conductance, 1 at rest

        /** The current that holds the lamp at its resting glow (a share of rated), and each cell's own law: both worked
            out from the constants above. */
        static double restCurrent() noexcept;
        static double cellLaw (int cell) noexcept;
        /** The most the driver can push through the lamp at a glow (a share of rated current). */
        static double mostCurrent (double glow) noexcept;
        /** The filament's glow once it has settled at a current. */
        static double settledGlow (double current) noexcept;
    };

    /** One phase stage's answer at a frequency with its cell at `cellOhms`: the paper's formula, for the checks. */
    void stageAnswer (int stage, double cellOhms, double hz, double& re, double& im) noexcept;
}

/** "lampvibe": the 1969 photocell vibe, from its circuit. Four phase stages that are not quite all-pass (each
    transistor splitter's two sides are not equal, and a blocking capacitor sits in series with every cell), a lamp
    with a filament that takes time to heat and longer to cool, four cells that each have their own resistance and are
    quick to fall and slow to recover, an oscillator that swings wider the faster it runs, the output mixer's
    resistors, and stages that flatten a loud note. Controls are the unit's own: Volume, Intensity, Chorus / Vibrato,
    and the foot pedal's Speed. No delay. The older "univibe" is untouched. */
class LampVibe final : public Effect
{
public:
    LampVibe();
    std::string typeId() const override     { return "lampvibe"; }

    /** 0 dBFS taken as this many volts at the unit's input jack (ours: a hard strum of about -20 dBFS is then 0.8 V). */
    static constexpr double fullScaleVolts = 8.0;
    /** The Volume knob's share of the signal (a log pot), 0 to 10. */
    static double volumeShare (double knob) noexcept;

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void newTargets() noexcept;

    int pSpeed, pIntensity, pMode, pVolume;

    lampvibe::Works works;
    double phase = 0.0;
    int every = 16, untilNext = 0;                      // the lamp and cells are worked once in this many samples
    std::array<double, lampvibe::numCells> t {}, tStep {}, state {};    // each stage's tan (omega / 2 rate), gliding
    double modeMix = 1.0;                               // 1 = chorus, 0 = vibrato: glides, so the switch never clicks
    double dcIn = 0.0, dcOut = 0.0, dcCoeff = 0.999;    // the output capacitor
};

} // namespace gigrig::fx
