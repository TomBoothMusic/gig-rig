#pragma once

#include <algorithm>
#include <array>
#include <cmath>

// The 1970s FET limiter's gain reduction loop, from its circuit (30 Dec 2026; docs/effects.md, "The FET limiter, from
// the circuit"). Plain sums with no audio code round them, so the checks can work the same figures out by themselves.
//
// WHAT IS IN HERE
//   The sound goes through a divider: a 27k resistor in series and a field-effect transistor to ground. The transistor
//   is a resistor that a voltage on its gate sets. After the divider an amplifier brings the level back up, and from
//   that amplifier's output (so AFTER the gain has been turned down: a feedback limiter) a second amplifier feeds two
//   diodes that charge one capacitor through the Attack control. The capacitor's voltage is the transistor's gate
//   voltage, and it runs away again through the Release control. Nothing in here is a "ratio" or a "knee": the curves
//   are what that loop does.
//
// WHERE EACH FIGURE COMES FROM
//   Published, by the maker (the reissue's manual prints the drawings with their part values; the original's manual
//   gives the figures of the finished unit):
//     - 27k in series with the transistor; two equal 2.2M resistors that put half of the sound at the transistor's
//       drain onto its gate (this cancels the transistor's own second harmonic);
//     - the timing capacitor 0.22 uF; Attack 470 ohms plus a 25k control; Release 270k plus a 5M control;
//     - the ratio buttons pick a tap on a ladder of resistors (1k, 47k, 56k, 56k, 68k) for what the detector
//       hears, and a tap on a second ladder for how far the diodes are held back (see "ours" below for what we
//       could and could not take from them);
//     - "Q bias": the transistor is set to conduct just enough at rest to take 1 dB off;
//     - the unit's figures: threshold 1 dB higher for each higher ratio button; attack 20 to 800 millionths of a
//       second, release 50 ms to 1.1 s (for 63% recovery); under 0.5% distortion while limiting at the slowest release.
//   Published, measured on a real unit (a 2017 conference paper): distortion of a 1 kHz note held 10 dB down, at every
//     Attack and Release place, at 4 to 1 and with all buttons in. The checks hold this model to those tables.
//   Ours (nothing published; each says how sure):
//     - the transistor's own figures (pinch-off 2 V, 3 mA: the middle of its data sheet, and where one builders'
//       analysis puts the resting gate). They set how many volts on the capacitor make how many dB, which is not heard
//       by itself: only together with the biases below, which were set to the unit's published curves;
//     - how many volts of sound sit on the transistor where 4 to 1 starts to limit (`drainAtThreshold`, 7.8 mV
//       peak). A first guess from the manual's threshold and gain (44 mV) made the transistor bend a note just under
//       the threshold by more than 1%, which no real unit does and the manual's 0.5% forbids; this figure is the one
//       at which the model shows the measured distortion. Fairly sure of its size, not of its last digit;
//     - how far from exactly half the gate's share of the sound is (`gateShare`, 5.5% out): two 5% resistors are
//       never equal. Set so a note held 10 dB down at 4 to 1, slowest Release, shows the measured 0.15%;
//     - each button's place (`placeFor`): how loud the detector hears the sound and how far its diodes are held
//       back. BOTH ARE FITTED, not read from the ladders: taking the ladder's taps as they stand spread the four
//       thresholds over 9 dB where the manual's table has them 1 dB apart, so the drawing's levels round the ladders
//       are not known well enough to us. Each pair is the one that gives its button's own number (4, 8, 12, 20)
//       between 10 and 20 dB over its threshold and puts the thresholds 1 dB apart. The curves are therefore the
//       manual's; that a diode and a square-law transistor can make them at all is the loop's doing;
//     - the diodes (an ordinary small silicon diode) and the controls' tapers (even steps of time across the turn);
//     - all buttons in (the last line of `placeFor`): the maker says only that the ratio then lies between 12 and
//       20 to 1, that the bias points move and that the attack lags. One builders' analysis has the resting gate
//       pulled further off, which is the lag (nothing is turned down until the capacitor has climbed back) and the
//       grit. The three figures are ours, set to the measured distortion at Release 7 (2.2%) and that ratio. The
//       least sure part of the model.
//   Left out: the input transformer's own colour, the meter's wild swing with all buttons in, and the Attack
//   control's "off" click.

namespace gigrig::fx::fetlimiter
{

constexpr double seriesOhms = 27.0e3;           // R5
constexpr double timingFarads = 0.22e-6;        // the one timing capacitor
constexpr double attackFixedOhms = 470.0, attackPotOhms = 25.0e3;
constexpr double releaseFixedOhms = 270.0e3, releasePotOhms = 5.0e6;

// The transistor (ours: the middle of its data sheet). beta = 2 x 3 mA / (2 V)^2.
constexpr double beta = 1.5e-3;                 // amps per volt squared
constexpr double steep = beta * seriesOhms;     // 40.5 per volt: gain = 1 / (1 + steep x volts over pinch-off)
constexpr double restOver = 0.122018454 / steep;    // "Q bias": 1 dB off at rest (10^(1/20) - 1, over steep)

constexpr double gateShare = 0.5 * (1.0 - 0.055);   // ours: see above

// The diodes (ours: an ordinary small silicon signal diode).
constexpr double diodeAmps = 2.5e-9, diodeVolts = 0.048;

// Volts of sound (peak) on the transistor when a 4 to 1 unit just starts to limit (ours: see above).
constexpr double drainAtThreshold = 0.00779;

/** One place of the ratio buttons: 0 to 3 are 4, 8, 12 and 20 to 1; 4 is all buttons in. */
struct Place
{
    double hears;       // volts at the diodes for each volt of sound on the transistor
    double biasVolts;   // how far the diodes are held back
    double restShift;   // how far the resting gate is moved from its Q bias place (all buttons only), in volts
};

Place placeFor (int button) noexcept;

/** The Attack and Release controls, 1 to 7 with 7 the fastest: the resistance each puts in the capacitor's way. */
inline double attackOhms (double knob) noexcept
{
    const double t = (std::clamp (knob, 1.0, 7.0) - 1.0) / 6.0, slow = attackFixedOhms + attackPotOhms;
    return slow * std::pow (attackFixedOhms / slow, t);
}

inline double releaseOhms (double knob) noexcept
{
    const double t = (std::clamp (knob, 1.0, 7.0) - 1.0) / 6.0, slow = releaseFixedOhms + releasePotOhms;
    return slow * std::pow (releaseFixedOhms / slow, t);
}

/** The transistor's current for a voltage across it, with `over` volts of gate above pinch-off: the textbook
    square-law device seen from both ends, with `gateShare` of the voltage across it fed to its gate. With exactly
    half fed back the two squares cancel and it is a plain resistor; where the sound is bigger than twice `over`
    one end pinches off for part of each swing. */
struct Fet
{
    static double amps (double v, double over) noexcept
    {
        const double a = std::max (over + gateShare * v, 0.0), b = std::max (over - (1.0 - gateShare) * v, 0.0);
        return 0.5 * beta * (a * a - b * b);
    }

    /** The voltage left on the transistor when `u` volts are put on the 27k. */
    static double divide (double u, double over) noexcept
    {
        double v = u / (1.0 + steep * std::max (over, 0.0));
        for (int k = 0; k < 3; ++k)
        {
            const double a = std::max (over + gateShare * v, 0.0), b = std::max (over - (1.0 - gateShare) * v, 0.0);
            const double f = v + 0.5 * steep * (a * a - b * b) - u;
            const double slope = 1.0 + steep * (gateShare * a + (1.0 - gateShare) * b);
            v -= f / slope;
        }
        return v;
    }
};

/** The "omega" function (w + log w = x), solved once into a table at the program's start: never on the sound
    thread (a table made at first use took about a millisecond there, behind a lock; review, 1 Jan 2027). */
namespace omega
{
    constexpr int points = 2048;
    constexpr double low = -12.0, high = 200.0;

    inline double solved (double x) noexcept
    {
        double w = x < 1.0 ? std::exp (x) / (1.0 + std::exp (x)) + 1.0e-12 : x - std::log (x);
        for (int k = 0; k < 30; ++k)
            w -= (w + std::log (w) - x) / (1.0 + 1.0 / w);
        return w;
    }

    inline std::array<double, points + 1> made() noexcept
    {
        std::array<double, points + 1> t {};
        for (int i = 0; i <= points; ++i)
        {
            // The table is evenly spaced in sqrt(x - low), so it is fine where the function bends.
            const double s = (double) i / points, x = low + (high - low) * s * s;
            t[(size_t) i] = solved (x);
        }
        return t;
    }

    inline const std::array<double, points + 1> table = made();

    inline double at (double x) noexcept
    {
        if (x <= low)   return std::exp (x);
        if (x >= high)  return x - std::log (x);
        const double p = std::sqrt ((x - low) / (high - low)) * points;
        const int i = std::min ((int) p, points - 1);
        const double f = p - i;
        return table[(size_t) i] + f * (table[(size_t) i + 1] - table[(size_t) i]);
    }
}

/** A diode in series with a resistor: the current for a voltage across the pair. (The answer is the "omega"
    function, above.) */
class DiodeRoad
{
public:
    void set (double ohms) noexcept
    {
        r = ohms;
        scale = diodeVolts / r;
        shift = r * diodeAmps / diodeVolts + std::log (r * diodeAmps / diodeVolts);
    }

    /** Amps, and how fast they grow with the voltage. */
    void at (double volts, double& amps, double& perVolt) const noexcept
    {
        const double w = omega::at (volts / diodeVolts + shift);
        amps = std::max (scale * w - diodeAmps, 0.0);
        perVolt = w / ((1.0 + w) * r);
    }

private:
    double r = 470.0, scale = 0.0, shift = 0.0;
};

/** The loop: one capacitor, charged by the diodes from the sound AFTER the transistor and emptied by Release. */
class Loop
{
public:
    void set (double rate, int button, double attackKnob, double releaseKnob) noexcept
    {
        set (rate, placeFor (button), attackKnob, releaseKnob);
    }

    void set (double rate, const Place& p, double attackKnob, double releaseKnob) noexcept
    {
        place = p;
        step = 1.0 / (rate * timingFarads);
        road.set (attackOhms (attackKnob));
        leak = 1.0 / releaseOhms (releaseKnob);
        rest = restOver + place.restShift;
    }

    void clear() noexcept                   { charge = 0.0; }

    /** Volts of gate over pinch-off now. */
    double over() const noexcept            { return rest + charge; }
    double volts() const noexcept           { return charge; }

    /** One sample. `u` is the biggest voltage on the 27k (either way up), `heardLess` what a low cut on the
        detector takes off the sound it hears (0 with none). Returns the gate's volts over pinch-off.
        The capacitor's new charge is found with the loop closed (the sound it will hear is the sound its own new
        charge lets through), or a 20 millionths of a second attack would overshoot at any sample rate. */
    double tick (double u, double heardLess = 0.0) noexcept
    {
        const double drive = place.hears * u;
        double e = charge;

        // Far under the bias the diodes pass nothing: the capacitor only runs down.
        if (drive / (1.0 + steep * std::max (rest + e, 0.0)) + heardLess - place.biasVolts - e < -0.35)
        {
            charge = e / (1.0 + step * leak);
            return rest + charge;
        }

        // Newton's method on the new charge. With the gate resting over pinch-off (buttons 4 to 20) each step lands
        // under the answer, never over it, and three are enough. The charge is found inside a bracket all the same:
        // the new charge's error grows with the charge (f below), so every point tried is either under the answer
        // or over it. With all buttons in the gate rests UNDER pinch-off, the transistor does nothing until the
        // capacitor has climbed `-rest`, and a step taken from there (where the transistor does not yet turn the
        // sound down) overshoots far past the answer: the bracket and the kink at pinch-off then catch it, and the
        // solve goes on until it has settled (review, 1 Jan 2027: 10.3 V in one sample where 1.6 V was right).
        // Buttons 4 to 20 keep the plain three steps, to the last bit as before (the bracket would bisect on a hop
        // of one bit either side of a steady answer); only all buttons in is bracketed.
        const bool brackets = rest < 0.0;
        double under = -1.0e300, overAt = 1.0e300;
        bool guarded = false;
        for (int k = 0; k < (guarded ? 40 : 3); ++k)
        {
            const double g = 1.0 + steep * std::max (rest + e, 0.0);
            const double across = drive / g + heardLess - place.biasVolts - e;
            double amps, perVolt;
            road.at (across, amps, perVolt);
            const double f = e - charge - step * (amps - e * leak);
            if (f == 0.0)
                break;
            if (f < 0.0) under = std::max (under, e); else overAt = std::min (overAt, e);
            const double fall = rest + e > 0.0 ? drive * steep / (g * g) : 0.0;
            const double slope = 1.0 + step * (perVolt * (fall + 1.0) + leak);
            double next = e - f / slope;

            if (brackets && rest + e <= 0.0 && next > -rest && -rest < overAt && -rest > under)
            {
                next = -rest;               // from under pinch-off, try pinch-off itself first
                guarded = true;
            }
            if (brackets && (next < under || next > overAt))
            {
                next = 0.5 * (std::max (under, overAt - 1.0) + std::min (overAt, under + 1.0));
                guarded = true;
            }
            if (guarded && std::abs (next - e) < 1.0e-10)
            {
                e = next;
                break;
            }
            e = next;
        }

        charge = std::max (e, 0.0);
        return rest + charge;
    }

private:
    Place place {};
    DiodeRoad road;
    double step = 0.0, leak = 0.0, rest = restOver, charge = 0.0;
};

inline Place placeFor (int button) noexcept
{
    switch (std::clamp (button, 0, 4))
    {
        case 0:  return { 46.504, 0.2377, 0.0 };
        case 1:  return { 154.32, 1.0924, 0.0 };
        case 2:  return { 247.01, 2.0371, 0.0 };
        case 3:  return { 420.30, 3.9858, 0.0 };
        default: return { 230.00, 1.5000, -0.8 };      // all buttons in
    }
}

} // namespace gigrig::fx::fetlimiter
