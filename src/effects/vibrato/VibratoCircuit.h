#pragma once

// The compact vibrato pedal of 1982, as far as its published figures and parts go (30 Dec 2026; docs/effects.md,
// "The vibrato, from the pedal's own figures"). Plain sums, used by the effect and worked again by its checks.
//
// WHERE EACH FIGURE COMES FROM
//   Published by the maker (the pedal's specification sheet):
//     - LFO rate 2 Hz to 15 Hz; Rise Time 150 ms to 5 s; delay time 4 ms; frequency range 40 Hz to 17 kHz at -3 dB.
//   Published by the chip's maker (the delay chip's data sheet):
//     - 1024 stages, and the delay is the stages divided by twice the clock's frequency: every sample taken in
//       comes out 512 turns of the clock later, however the clock moves meanwhile. 4 ms is therefore a 128 kHz clock.
//   Agreed by builders who have traced the pedal (a builders' forum's analysis, and two clones' parts lists):
//     - the LFO is a sine wave (a tunable sine oscillator, not the usual triangle);
//     - the LFO passes through a voltage-controlled amplifier on its way to the clock: Rise Time opens it;
//     - there is no compander (no noise reduction chip) round the delay chip, only the filters before and after it;
//     - Rise Time's parts in a clone's list, 6.8 uF charged through 6.8 k plus a 250 k pot, give 46 ms to 1.75 s for one
//       time constant: three time constants are 0.14 s to 5.2 s, the specification's 150 ms to 5 s. So the rise is
//       taken as a capacitor charging, and "risen" as three time constants (95%). Our reading of those parts.
//   OURS (not published anywhere we could read; the schematic itself is only on the web as a picture we could not open):
//     - how far full Depth swings the clock (deepestSwing): chosen so that full Depth sweeps the delay over 4 ms round
//       its 4 ms rest (2.8 ms to 6.8 ms), which is one way to read the specification's "Delay Time: 4 ms (Depth)";
//     - that the clock's frequency follows the LFO in a straight line, and Depth is a straight-line knob;
//     - the filters' order (a third-order low-pass before the chip and another after it, as this maker's compact pedals
//       of those years have; one first-order high-pass): only their sum is published, the -3 dB points, and the
//       corners here are worked out to give exactly those;
//     - nothing is added for the chip's hiss or its bend at high level: the level the pedal runs its chip at is on the
//       schematic we could not read, and hiss in every chain is not something to add on a guess.

#include <cmath>

namespace gigrig::fx::vibrato
{

constexpr int    stages          = 1024;        // the delay chip (data sheet)
constexpr int    clockTurns      = stages / 2;  // a sample comes out this many turns of the clock after it went in
constexpr double restDelay       = 0.004;       // seconds (specification)
constexpr double restClockHz     = stages / (2.0 * restDelay);     // 128 kHz
constexpr double pedalSlowestHz  = 2.0;         // the pedal's Rate knob (specification); our knob also goes slower
constexpr double pedalFastestHz  = 15.0;
constexpr double bandLowHz       = 40.0;        // -3 dB (specification)
constexpr double bandHighHz      = 17000.0;     // -3 dB (specification)
constexpr double shortestRise    = 0.15;        // seconds (specification); our knob also goes to 0 = none
constexpr double longestRise     = 5.0;
constexpr double riseConstants   = 3.0;         // Rise Time = this many time constants of the charging capacitor (95%)
constexpr double deepestSwing    = 0.41421356237309515;    // OURS: the clock at full Depth swings by this share (see above)

/** The clock's frequency for a Depth of 0 to 1 (after Rise Time) and the LFO's sine, -1 to 1. */
inline double clockHz (double depth, double lfo) noexcept          { return restClockHz * (1.0 + deepestSwing * depth * lfo); }
/** The delay a steady clock gives, in seconds. */
inline double delayAt (double clock) noexcept                      { return clockTurns / clock; }

/** The two low-pass filters (third order, Butterworth, the same corner) share the -3 dB at bandHighHz between them:
    each is 1.5 dB down there. */
inline double lowPassCornerHz() noexcept                           { return bandHighHz / std::pow (std::pow (10.0, 0.15) - 1.0, 1.0 / 6.0); }

/** The true analog answer of the filters at one frequency (their size only), for the checks. */
inline double filtersGain (double hz) noexcept
{
    const double r = hz / lowPassCornerHz(), h = hz / bandLowHz;
    return (1.0 / (1.0 + r * r * r * r * r * r)) * (h / std::sqrt (1.0 + h * h));
}

/** How far the amplifier in the LFO's road has opened, 0 to 1, a time after the pedal was switched on. */
inline double risenAfter (double seconds, double riseTime) noexcept
{
    return riseTime > 0.0 ? 1.0 - std::exp (-riseConstants * seconds / riseTime) : 1.0;
}

} // namespace gigrig::fx::vibrato
