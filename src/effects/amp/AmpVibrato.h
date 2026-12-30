#pragma once

// The amp's own Vibrato (30 Dec 2026, Tom: "the tremolo on the amp face ... we should call it vibrato because that's
// what the amp called it"): the pulsing volume of the mid-1960s black-panel combo with reverb, worked out from the
// parts of its factory drawing. docs/effects.md, "The amp's Vibrato, from the circuit".
//
// What the circuit is, part by part:
//   - One half of a twin triode is a phase-shift oscillator: its plate (220k) feeds a ladder of three capacitors
//     (.02, .01, .01 uF) back to its grid, with the Speed pot (3M, reverse audio) and 100k from the first node to
//     ground, 1M from the middle node and the 1M grid leak. It runs at the one speed where the ladder turns the wave
//     upside down.
//   - The other half is the lamp driver. Its grid hangs on the ladder's middle node, its cathode sits on 100k with
//     25 uF across it, and a neon lamp with 100k in series (10M across the pair) is in its plate. The cathode's
//     capacitor charges to near the top of the grid's swing, so the valve passes current only round each peak: the
//     lamp flashes once a cycle, for a small part of it.
//   - The lamp shines on a light cell (cadmium sulphide) that runs from the wiper of the Intensity pot (50k, reverse
//     audio) to ground. The pot hangs from the signal, after the valve that mixes the reverb in, to ground. Lit, the
//     cell falls to a few hundred ohms within a few thousandths of a second and pulls the signal down; dark, it
//     climbs back toward megohms far more slowly. That is the lop-sided pulse: a quick drop, a slow return.
//   - The amp's footswitch stops the oscillator by pulling both grids far negative; the lamp then stays dark.
//
// PUBLISHED (the factory drawing, and a part-by-part write-up of it that agrees): every resistor, capacitor and pot
// named above with its taper, the 17 volts the drawing shows on the driver's cathode, and the neon's striking and
// holding voltages (the lamp type's data sheet).
// OURS, and said so beside each: the valve's sums (a three-halves law from its data sheet), the oscillator's swing
// at its plate (set so the driver's cathode settles at the drawing's 17 volts with Speed at 5), the supply voltage,
// the cell's figures (500 ohms at 0.3 mA of lamp current and 4 megohms dark are typical data-sheet figures; how fast
// it follows is ours), the pots' law, and the output resistance of the valve that drives the Intensity pot.
// LEFT OUT: the tick a real lamp can put into the sound when it strikes, and the small loss of bass under the cell
// (the coupling capacitor in front of the pot is large).
//
// Where it sits: after the whole capture. In the amp the cell works between the preamp and the power valves; a capture
// is the whole amp as one piece, so the pulse can only go after it. For a clean amp that is the same sound; pushed hard,
// the real amp's power valves would flatten the pulse a little, and ours does not.

#include <algorithm>
#include <cmath>
#include <complex>

namespace gigrig::fx::ampvibrato
{
    // ---- the oscillator's ladder (the drawing) ----
    constexpr double plateOhms      = 220.0e3;
    constexpr double ladderCap1     = 20.0e-9, ladderCap2 = 10.0e-9, ladderCap3 = 10.0e-9;
    constexpr double speedPotOhms   = 3.0e6;        // reverse audio, used as a variable resistor
    constexpr double speedStopOhms  = 100.0e3;      // under the pot: it sets the top speed
    constexpr double middleOhms     = 1.0e6;        // the ladder's middle node to the footswitch line
    constexpr double gridLeakOhms   = 1.0e6;
    constexpr double valveOhms      = 62.5e3;       // ours: the triode's own plate resistance (its data sheet's figure)

    // ---- the lamp driver (the drawing) ----
    constexpr double cathodeOhms    = 100.0e3;
    constexpr double cathodeFarads  = 25.0e-6;
    constexpr double lampOhms       = 100.0e3;      // in series with the neon
    constexpr double acrossOhms     = 10.0e6;       // across the neon and its resistor
    constexpr double drawnCathodeVolts = 17.0;      // what the drawing shows on the driver's cathode
    constexpr double strikeVolts    = 76.0;         // the neon lights at this (its data sheet)...
    constexpr double holdVolts      = 58.0;         // ...and holds this once lit
    constexpr double supplyVolts    = 410.0;        // ours: about what the drawing shows on that supply node
    constexpr double valveMu        = 100.0;        // the triode's amplification (its data sheet)
    constexpr double valveK         = 3.4e-3;       // ours: amps per volt^1.5, from the data sheet's 1.2 mA at 250 V and -2 V
    constexpr double plateSwing     = 154.0;        // ours: the oscillator's swing at its plate, volts peak; see the top of the file

    // ---- the light cell ----
    constexpr double cellLitOhms    = 500.0;        // typical: with the lamp at...
    constexpr double cellLitAmps    = 0.3e-3;       // ...this current
    constexpr double cellDarkOhms   = 4.0e6;        // typical
    constexpr double cellPower      = 0.8;          // ours: conductance goes as the light to this power (cadmium sulphide: 0.7 to 0.9)
    constexpr double cellSeconds    = 0.002;        // ours: how fast the cell follows at 500 ohms; slower by the square root as it darkens,
                                                    // so it drops in a few ms and takes some 50 ms to let half the signal back

    // ---- the signal's side ----
    constexpr double intensityPotOhms = 50.0e3;     // reverse audio, from the signal to ground; the cell from its wiper to ground
    constexpr double sourceOhms     = 38.5e3;       // ours: the mixing valve's 100k plate resistor beside its own plate resistance
    constexpr double onwardOhms     = 440.0e3;      // the two 220k mixing resistors on the way to the power amp

    /** An audio pot's law (ours: a tenth of the track at half way), 0 to 1 for 0 to 1 of the turn. */
    inline double audioLaw (double turn) noexcept
    {
        turn = std::clamp (turn, 0.0, 1.0);
        return (std::pow (81.0, turn) - 1.0) / 80.0;
    }

    /** A panel knob (1 to 10) as a share of its turn. */
    inline double turnOf (double knob) noexcept     { return std::clamp ((knob - 1.0) / 9.0, 0.0, 1.0); }

    /** The Speed pot's track left in the circuit at a knob setting, with the 100k under it. */
    inline double speedOhms (double knob) noexcept  { return speedStopOhms + speedPotOhms * audioLaw (1.0 - turnOf (knob)); }

    /** The ladder's answer at a frequency: what reaches the oscillator's grid, and its middle node, for one volt at the
        plate with the valve and its plate resistor as the source. */
    inline void ladder (double hz, double firstOhms, std::complex<double>& grid, std::complex<double>& middle) noexcept
    {
        using C = std::complex<double>;
        const double w = 2.0 * 3.14159265358979323846 * hz;
        const auto cap = [w] (double farads) { return C (0.0, -1.0 / (w * farads)); };
        const double source = plateOhms * valveOhms / (plateOhms + valveOhms);
        const C last = C (gridLeakOhms) + cap (ladderCap3);
        const C atMiddle = 1.0 / (1.0 / C (middleOhms) + 1.0 / last);
        const C second = atMiddle + cap (ladderCap2);
        const C atFirst = 1.0 / (1.0 / C (firstOhms) + 1.0 / second);
        const C first = atFirst / (C (source) + cap (ladderCap1) + atFirst);
        middle = first * atMiddle / second;
        grid = middle * gridLeakOhms / last;
    }

    /** The speed the oscillator runs at: where the ladder turns the wave upside down. About 3 to 11 times a second. */
    inline double hertzAt (double knob) noexcept
    {
        const double r = speedOhms (knob);
        double lo = 0.2, hi = 60.0;
        for (int i = 0; i < 48; ++i)
        {
            const double mid = std::sqrt (lo * hi);
            std::complex<double> g, m;
            ladder (mid, r, g, m);
            double turned = std::arg (g);
            if (turned < 0.0) turned += 2.0 * 3.14159265358979323846;
            (turned > 3.14159265358979323846 ? lo : hi) = mid;      // under the speed, the ladder turns the wave too far
        }
        return std::sqrt (lo * hi);
    }

    /** The swing at the lamp driver's grid (volts peak) at a knob setting: the plate's swing, as much as the ladder lets
        through to its middle node at that speed. It is smaller at the fast end, so the lamp's flash is shorter there. */
    inline double gridSwingAt (double knob) noexcept
    {
        std::complex<double> g, m;
        ladder (hertzAt (knob), speedOhms (knob), g, m);
        return plateSwing * std::abs (m);
    }

    /** The parts that move: the oscillator's turn, the driver's cathode, the lamp and the cell. Plain sums, no sound in
        it, so the checks can work it by itself. */
    struct Works
    {
        double turn = 0.5;              // the oscillator's place in its cycle, 0 to 1; it starts half way, going down
        double cathodeVolts = 0.0;      // the driver's cathode capacitor
        double lampAmps = 0.0;          // the neon's current now
        bool lit = false;
        double light = 0.0;             // the cell's light-made conductance, siemens (0 = dark)

        /** As at switch-on after a long rest: the cathode's capacitor empty, the lamp and cell dark. */
        void rest() noexcept            { turn = 0.5; cathodeVolts = 0.0; lampAmps = 0.0; lit = false; light = 0.0; }

        /** The current the driver passes with its grid at `gridVolts` (to ground), the lamp lit or about to be. */
        double driverAmps (double gridVolts) const noexcept
        {
            // The ladder's megohms cannot push the grid above the cathode: it is held there.
            const double gridToCathode = std::min (gridVolts - cathodeVolts, 0.0);
            const double a = gridToCathode + (supplyVolts - holdVolts - cathodeVolts) / valveMu;
            if (a <= 0.0)
                return 0.0;
            const double b = lampOhms / valveMu;       // every amp through the lamp's resistor takes this off the valve's drive
            double i = 0.0;
            for (int n = 0; n < 8; ++n)                 // Newton's method: the current that satisfies the valve and its load at once
            {
                const double drive = std::max (a - b * i, 0.0), root = std::sqrt (drive);
                i -= (i - valveK * drive * root) / (1.0 + 1.5 * valveK * b * root);
            }
            return std::max (i, 0.0);
        }

        /** One step of `seconds`. running = the footswitch lets the oscillator run; hz and gridSwing as hertzAt and
            gridSwingAt give them. */
        void step (double seconds, bool running, double hz, double gridSwing) noexcept
        {
            double amps = 0.0;
            if (running)
            {
                turn += hz * seconds;
                turn -= std::floor (turn);
                amps = driverAmps (gridSwing * std::sin (2.0 * 3.14159265358979323846 * turn));
            }
            else
                turn = 0.5;     // stopped (both grids pulled far negative): when it is let go, the ladder's middle node swings down first

            cathodeVolts += seconds * (amps - cathodeVolts / cathodeOhms) / cathodeFarads;

            // The neon: dark until the voltage across it and its resistor reaches the striking voltage, then it holds its
            // own voltage and takes what the 10M beside it does not.
            const double holdAmps = holdVolts / acrossOhms, strikeAmps = strikeVolts / acrossOhms;
            if (! lit && amps > strikeAmps) lit = true;
            if (lit && amps < holdAmps)     lit = false;
            lampAmps = lit ? (amps - holdAmps) * acrossOhms / (acrossOhms + lampOhms) : 0.0;

            // The cell: its conductance goes toward what the light makes, quickly when there is much light (or it is
            // already far down), slowly as it darkens.
            const double litSiemens = 1.0 / cellLitOhms;
            const double wants = lampAmps > 0.0 ? litSiemens * std::pow (lampAmps / cellLitAmps, cellPower) : 0.0;
            const double level = std::max (std::max (light, wants), 1.0e-12);
            const double tau = cellSeconds * std::sqrt (litSiemens / level);
            light += (wants - light) * seconds / (seconds + tau);
        }

        /** The cell's resistance now. */
        double cellOhms() const noexcept            { return 1.0 / (light + 1.0 / cellDarkOhms); }
        /** True once the cell is as good as dark again (the level it leaves is within a ten-thousandth of full). */
        bool dark() const noexcept                  { return ! lit && light < 1.0e-8; }

        /** How much of the signal is left with the cell at `ohms` and the Intensity knob at a setting, as a share of what
            is left with the cell dark (1 = untouched). At 1 on the knob the wiper is at ground and the cell does nothing. */
        static double levelWith (double ohms, double intensityKnob) noexcept
        {
            const double below = intensityPotOhms * (1.0 - audioLaw (1.0 - turnOf (intensityKnob)));     // the track under the wiper
            const double above = intensityPotOhms - below;
            const auto share = [above, below] (double cell)
            {
                const double pot = above + (below > 0.0 ? below * cell / (below + cell) : 0.0);
                const double load = pot * onwardOhms / (pot + onwardOhms);
                return load / (sourceOhms + load);
            };
            return share (ohms) / share (cellDarkOhms);
        }
        double level (double intensityKnob) const noexcept     { return dark() ? 1.0 : levelWith (cellOhms(), intensityKnob); }
    };
}
