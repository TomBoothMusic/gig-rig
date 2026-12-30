#pragma once

// The amp's own Reverb (30 Dec 2026, Tom: "the spring reverb could live on the amp face as well ... build the amp out
// like the amp, and ... get the sound bang on"): the reverb of the mid-1960s black-panel combo, from the parts of its
// factory drawing, the tank's data sheet and the published models of how a spring carries sound.
// docs/effects.md, "The amp's Reverb, from the circuit".
//
// What the circuit is, part by part (the Vibrato channel; the Normal channel has no reverb):
//   - THE SEND. From the plate of the channel's second valve a 500 pF capacitor feeds the reverb driver's grids (1M to
//     ground): so small a capacitor that the low notes hardly reach the springs (half is gone at about 300 Hz). The
//     driver is a twin triode with its two halves side by side, working into a small transformer (about 22,800 ohms to
//     8) whose other side drives the tank's input coil. That coil is a small inductance (8 ohms at 1 kHz), so above
//     about 1 kHz less and less current flows in it: the springs are driven a little duller than the dry sound.
//   - THE TANK. The long two-spring tank with the long decay: one spring carries a sound across in 33 thousandths of a
//     second, the other in 41, and the sound dies away in 2.75 to 4 seconds. A spring does not carry all pitches at the
//     same speed: low notes cross first and the higher a pitch, the later it comes, up to a top pitch (the "transition
//     frequency") above which next to nothing crosses. That is the "drip": each echo is a falling chirp.
//   - THE RETURN. The tank's output coil feeds half of a twin triode (220k to ground, 100k plate resistor); from its
//     plate a .003 uF capacitor feeds the top of the REVERB pot (100k, linear), and from the pot's wiper 470k goes to
//     the grid of the valve that mixes the reverb in (220k to ground). The dry sound reaches that same grid from the
//     second valve's plate through 3.3M with 10 pF across it: it is turned down some 27 dB there, which is why so
//     little signal from a tank is enough. Turned to 1 the wiper is at ground and nothing of the tank is heard.
//   - After the mixing valve comes the Vibrato's light cell (AmpVibrato.h): the reverb's tail pulses with the playing.
//
// PUBLISHED, and used as published:
//   - the drawing's parts: 500 pF and 1M, 100k plate resistors, .003 uF, the 100k linear pot, 470k, 220k, 3.3M, 10 pF;
//   - the tank's data sheet: 8 ohms at 1 kHz in, 0.81 ohms of wire, 28 mA for full drive, decay 2.75 to 4.0 s, and
//     the two springs' crossing times for that tank type, 33 and 41 ms;
//   - a published circuit simulation of this driver: 0.447 volts peak at its grids gives the tank its 28 mA at 1 kHz,
//     and the usual replacement transformer's 22,800 ohms to 8;
//   - the published parametric model of a spring (Valimaki, Parker and Abel, 2010; Parker's faster form, 2011): the
//     chirp is a chain of "stretched" all-pass filters with the coefficient 0.75, 100 of them for each 56 ms between
//     echoes, inside a loop with a delay line that wanders at random by 8 samples at 44.1 kHz (steered by noise
//     through a one-pole filter of 0.93), which blurs the echoes more each time round; the loop gain is negative.
// OURS, and said so beside each:
//   - the transition frequency, 4300 Hz: the published model's figure for another tank. This tank's own is not in
//     anything we could read; long guitar tanks measure near it. It sets where the chirps end and how dark the tail is.
//   - how loud the tank's output is: its makers say 1 to 5 mV at full drive; we take 2.2 mV, the middle on a dB scale.
//     So the Reverb knob's strength is right to about 7 dB either way (a number or two on the knob); its LAW (the
//     linear pot: strong early) and the reverb's tone are the drawing's.
//   - the decay: 3.4 s, the middle of the data sheet's range;
//   - the valves' sums (amplification and plate resistance from their data sheets), the driver's own resistance as
//     the transformer shows it to the tank (about 7 ohms: the published simulation's figures give 5 to 9), and the
//     transformer's own winding (1 ohm). Together they put the send's "duller above" corner at about 1.1 kHz.
// LEFT OUT:
//   - the driver and the tank's coils overdriven (a real one crunches when the amp is turned well up). A capture's
//     output does not say how many volts stood on that plate, so ours stays clean at any level;
//   - the faint second set of chirps above the transition frequency, the joint in the middle of each spring, and the
//     tank's crash when the amp is knocked;
//   - the Reverb pot's small pull on the dry sound (a third of a dB at most).
//
// Where it sits: after the whole capture, before the Vibrato (as in the amp). In the amp the tank's sound joins the dry
// sound in front of the power valves and the speaker, and the send is taken in front of them too. A capture is the
// whole amp as one piece, so here the send is the capture's output and the reverb is added to it: the same sum for a
// clean amp. Pushed hard, the real amp's power valves would squash the dry sound and its reverb together; ours adds a
// clean reverb to the squashed dry sound. (The dry sound of a capture already has the mixing network's 27 dB loss and
// its 10 pF in it: the reverb is worked out against that, see wetOverDry.)

#include "../Oversampler.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace gigrig::fx::ampreverb
{
    constexpr double pi = 3.14159265358979323846;

    // ---- the send (the drawing; the tank's data sheet; a published simulation of this driver) ----
    constexpr double sendFarads         = 500.0e-12;
    constexpr double driverGridOhms     = 1.0e6;
    constexpr double plateSourceOhms    = 38.46e3;      // ours: a 100k plate resistor beside its triode's own 62.5k (the data sheet's figure)
    constexpr double gridPeakForFull    = 0.447;        // volts peak at the driver's grids for full drive at 1 kHz (published simulation)
    constexpr double tankFullAmps       = 28.0e-3;      // RMS (data sheet)
    constexpr double tankOhmsAt1k       = 8.0;          // data sheet: the input coil is as good as a pure inductance
    constexpr double tankWireOhms       = 0.81;         // data sheet
    constexpr double driverShownOhms    = 7.0;          // ours: the two triode halves' resistance as the transformer shows it to the tank (5 to 9)
    constexpr double windingOhms        = 1.0;          // ours: the transformer's own low-side winding

    // ---- the tank (its data sheet and its maker's old specifications) ----
    constexpr int    numSprings         = 2;
    constexpr double springSeconds[numSprings] { 0.033, 0.041 };
    constexpr double decaySeconds       = 3.4;          // ours, inside the data sheet's 2.75 to 4.0
    constexpr double decayLeast = 2.75, decayMost = 4.0;
    constexpr double tankFullVolts      = 2.2e-3;       // ours, inside the makers' 1 to 5 mV at full drive

    // ---- the spring's model (published; see the top of the file) ----
    constexpr double transitionHz       = 4300.0;       // ours for this tank: the published model's own figure
    constexpr double allPassCoef        = 0.75;
    constexpr double sectionsPerSecond  = 100.0 / 0.056;        // of time between echoes; an echo is there and back
    constexpr double wanderSeconds      = 8.0 / 44100.0;
    constexpr double wanderFilterAt44k  = 0.93;

    // ---- the return (the drawing) ----
    constexpr double recoveryMu         = 100.0;        // the triode's amplification (its data sheet)
    constexpr double recoveryValveOhms  = 62.5e3;       // and its own plate resistance (its data sheet)
    constexpr double recoveryPlateOhms  = 100.0e3;
    constexpr double returnFarads       = 3.0e-9;
    constexpr double reverbPotOhms      = 100.0e3;      // linear
    constexpr double wiperOhms          = 470.0e3;
    constexpr double mixGridOhms        = 220.0e3;
    constexpr double dryOhms            = 3.3e6;
    constexpr double dryFarads          = 10.0e-12;

    using Complex = std::complex<double>;
    inline double beside (double a, double b) noexcept      { return a * b / (a + b); }

    /** A panel knob (1 to 10) as a share of its turn; the Reverb pot is linear, so this is also the wiper's place. */
    inline double turnOf (double knob) noexcept             { return std::clamp ((knob - 1.0) / 9.0, 0.0, 1.0); }

    // The send, as two plain filters and a figure.
    inline double sendCutHz() noexcept                      { return 1.0 / (2.0 * pi * sendFarads * (driverGridOhms + plateSourceOhms)); }
    inline double sendCutGain() noexcept                    { return driverGridOhms / (driverGridOhms + plateSourceOhms); }
    inline double tankHenries() noexcept                    { return tankOhmsAt1k / (2.0 * pi * 1000.0); }
    inline double coilOhms() noexcept                       { return driverShownOhms + windingOhms + tankWireOhms; }
    inline double coilCornerHz() noexcept                   { return coilOhms() / (2.0 * pi * tankHenries()); }
    /** Amps in the tank's coil for each volt at the driver's grids, far below the coil's corner. It is set so that at
        1 kHz the published 0.447 volts peak gives the data sheet's 28 mA. */
    inline double coilAmpsPerVolt() noexcept
    {
        const double at1k = tankFullAmps / (gridPeakForFull / std::sqrt (2.0));
        return at1k * std::abs (Complex (coilOhms(), tankOhmsAt1k)) / coilOhms();
    }
    /** Amps in the tank's coil for each volt on the second valve's plate, at a frequency. */
    inline Complex send (double hz) noexcept
    {
        const Complex jw (0.0, 2.0 * pi * hz);
        const Complex grid = jw * sendFarads * driverGridOhms / (1.0 + jw * sendFarads * (driverGridOhms + plateSourceOhms));
        return grid * coilAmpsPerVolt() * coilOhms() / (coilOhms() + jw * tankHenries());
    }

    /** The tank between its coils, for a steady sound and taken over all pitches under the transition frequency: volts
        out for each amp in. (The springs' own echoes are in Tank, below, made so that their average is exactly this.) */
    inline double tankVoltsPerAmp() noexcept                { return tankFullVolts / tankFullAmps; }

    // The return: the recovery valve, its capacitor, the pot and the two resistors at the mixing valve's grid.
    inline double recoveryGain() noexcept                   { return recoveryMu * recoveryPlateOhms / (recoveryValveOhms + recoveryPlateOhms); }
    inline double recoverySourceOhms() noexcept             { return beside (recoveryValveOhms, recoveryPlateOhms); }
    inline double mixLoadOhms() noexcept                    { return beside (mixGridOhms, dryOhms); }      // what the 470k works into
    inline double underWiperOhms (double knob) noexcept     { const double t = turnOf (knob); return t <= 0.0 ? 0.0 : beside (t * reverbPotOhms, wiperOhms + mixLoadOhms()); }
    inline double potOhms (double knob) noexcept            { return (1.0 - turnOf (knob)) * reverbPotOhms + underWiperOhms (knob); }
    inline double returnCutHz (double knob) noexcept        { return 1.0 / (2.0 * pi * returnFarads * (recoverySourceOhms() + potOhms (knob))); }
    /** Volts at the mixing valve's grid for each volt from the tank, far above the .003's corner. Nothing at 1. */
    inline double returnGain (double knob) noexcept
    {
        return recoveryGain() * underWiperOhms (knob) / (recoverySourceOhms() + potOhms (knob)) * mixLoadOhms() / (wiperOhms + mixLoadOhms());
    }
    inline Complex comeBack (double hz, double knob) noexcept
    {
        const Complex jw (0.0, 2.0 * pi * hz);
        const double rc = returnFarads * (recoverySourceOhms() + potOhms (knob));
        return returnGain (knob) * jw * rc / (1.0 + jw * rc);
    }

    // The dry sound at the same grid: 3.3M with 10 pF across it into the 220k and the 470k (the pot taken at 1).
    inline double dryLoadOhms() noexcept                    { return beside (mixGridOhms, wiperOhms); }
    inline double dryShare() noexcept                       { return dryLoadOhms() / (dryLoadOhms() + dryOhms); }
    inline double dryLiftHz() noexcept                      { return 1.0 / (2.0 * pi * dryOhms * dryFarads); }      // from here up the 10 pF lets more dry sound by
    inline Complex dry (double hz) noexcept
    {
        const Complex jw (0.0, 2.0 * pi * hz);
        return dryShare() * (1.0 + jw * dryOhms * dryFarads) / (1.0 + jw * beside (dryOhms, dryLoadOhms()) * dryFarads);
    }

    /** The reverb against the dry sound at the mixing valve's grid, the tank taken as its steady average: this is what
        is added to a capture's output (which is the dry sound, gone through the rest of the amp). */
    inline Complex wetOverDry (double hz, double knob) noexcept    { return send (hz) * tankVoltsPerAmp() * comeBack (hz, knob) / dry (hz); }

    //==============================================================================
    /** One section of the spring's chain: a "stretched" all-pass, (a + D) / (1 + a D), where D is a delay of a little
        over one sample, itself one sample and a first-order all-pass. At the transition frequency D turns the wave
        exactly upside down, and there the section holds a sound back longest. */
    struct Stretch
    {
        double a = allPassCoef, b = 0.0;        // b: the small all-pass inside D

        /** For a spring worked at `rate` samples a second with its transition at `hz`. */
        void set (double rate, double hz) noexcept
        {
            const double w = 2.0 * pi * hz / rate;
            // The inner all-pass must turn the wave by pi - w at w: tan of half of that is b sin w / (1 + b cos w)... the other way up:
            // its lag is w - 2 atan (b sin w / (1 + b cos w)), so atan (...) = w - pi / 2.
            const double t = std::tan (w - 0.5 * pi);
            b = t / (std::sin (w) - t * std::cos (w));
        }

        /** How far D turns the wave at w (radians a sample). */
        double turn (double w) const noexcept       { return 2.0 * w - 2.0 * std::atan2 (b * std::sin (w), 1.0 + b * std::cos (w)); }
        /** How long the section holds a sound of that pitch back, in samples (worked from its own turn, a small step each side). */
        double holds (double w) const noexcept
        {
            const auto lag = [this] (double v)
            {
                const double d = turn (v);
                return d - 2.0 * std::atan2 (a * std::sin (d), 1.0 + a * std::cos (d));
            };
            const double h = 1.0e-5;
            return (lag (w + h) - lag (std::max (w - h, 0.0))) / (w + h - std::max (w - h, 0.0));
        }
        double holdsLowNotes() const noexcept       { return (1.0 + (1.0 - b) / (1.0 + b)) * (1.0 - a) / (1.0 + a); }
    };

    constexpr float keepAwake = 1.0e-20f;       // far below hearing: keeps a spring that has rung out from idling down into slow "denormal" numbers

    /** One spring: the sound goes in at one end, crosses (a chain of sections and a delay line), is picked up at the
        other end, crosses back, and is sent on its way again a little weaker and upside down. So it is heard after one
        crossing, three, five and so on. Worked at the tank's own low rate. */
    struct Spring
    {
        int sections = 0;                       // for one crossing
        std::vector<float> u1, u2, v1;          // each section's memory; the way there first, then the way back
        std::vector<float> there, back;         // the two delay lines
        int thereAt = 0, backAt = 0, thereLag = 1;
        double backLag = 1.0;
        float loop = 0.0f, a = 0.0f, b = 0.0f;

        void prepare (double rate, double seconds, const Stretch& s, double lagAlready)
        {
            a = (float) s.a;
            b = (float) s.b;
            sections = std::max (1, (int) std::lround (seconds * sectionsPerSecond));
            u1.assign ((size_t) (2 * sections), 0.0f);
            u2 = v1 = u1;
            const double chain = sections * s.holdsLowNotes();
            // The first crossing must land when the data sheet says, what the way in and out of the tank's rate has already held back taken off.
            thereLag = std::max (1, (int) std::lround (seconds * rate - chain - lagAlready));
            backLag = std::max (2.0, 2.0 * seconds * rate - 2.0 * chain - thereLag);
            there.assign ((size_t) thereLag + 4, 0.0f);
            back.assign ((size_t) (backLag + wanderSeconds * rate) + 8, 0.0f);
            loop = (float) -std::pow (10.0, -3.0 * 2.0 * seconds / decaySeconds);      // 60 dB down after decaySeconds; upside down, as published
            clear();
        }

        void clear() noexcept
        {
            std::fill (u1.begin(), u1.end(), 0.0f); std::fill (u2.begin(), u2.end(), 0.0f); std::fill (v1.begin(), v1.end(), 0.0f);
            std::fill (there.begin(), there.end(), 0.0f); std::fill (back.begin(), back.end(), 0.0f);
            thereAt = backAt = 0;
        }

        /** One sample: `in` at the input end, `wander` (samples, either way) on the way back. Returns the far end. */
        float run (float in, float wander) noexcept
        {
            // What comes round to the input end, read a wandering way back along the line.
            const int backSize = (int) back.size();
            const double lag = backLag + (double) wander;
            const int whole = (int) lag;
            const float part = (float) (lag - (double) whole);
            int r0 = backAt - whole;       if (r0 < 0) r0 += backSize;
            int r1 = r0 - 1;               if (r1 < 0) r1 += backSize;
            const float came = back[(size_t) r0] + (back[(size_t) r1] - back[(size_t) r0]) * part;

            const int thereSize = (int) there.size();
            int t0 = thereAt - thereLag;   if (t0 < 0) t0 += thereSize;
            const float far = there[(size_t) t0];

            // The two chains hang on nothing of this sample but their own inputs, so the processor works them side by side.
            float x = in + loop * came + keepAwake, y = far;
            float* p1 = u1.data(); float* p2 = u2.data(); float* pv = v1.data();
            float* q1 = p1 + sections; float* q2 = p2 + sections; float* qv = pv + sections;
            for (int i = 0; i < sections; ++i)
            {
                const float v = b * p1[i] + p2[i] - b * pv[i];
                const float w = b * q1[i] + q2[i] - b * qv[i];
                const float u = x - a * v, z = y - a * w;
                p2[i] = p1[i]; p1[i] = u; pv[i] = v;
                q2[i] = q1[i]; q1[i] = z; qv[i] = w;
                x = a * u + v;
                y = a * z + w;
            }

            there[(size_t) thereAt] = x;
            if (++thereAt >= thereSize) thereAt = 0;
            back[(size_t) backAt] = y;
            if (++backAt >= backSize) backAt = 0;
            return far;
        }
    };

    /** A small filter for the tank's low rate: one pole (the send's and return's capacitors, the coil) or a pair. */
    struct Pole
    {
        double b0 = 1.0, b1 = 0.0, a1 = 0.0, x1 = 0.0, y1 = 0.0;
        /** A low-pass of one pole, made to give the analog filter's own level at nothing, and at three tenths of the rate
            (near the top of what a spring carries): the usual short cut bends a filter this close to half the rate by
            more than a dB there. The pole sits where the analog one does; the zero is found by halving. */
        void low (double rate, double hz) noexcept
        {
            const double p = std::exp (-2.0 * pi * hz / rate), w = 2.0 * pi * 0.3, want = 1.0 / std::sqrt (1.0 + (0.3 * rate / hz) * (0.3 * rate / hz));
            const auto level = [p, w] (double c)
            {
                return std::abs ((1.0 - p) / (1.0 + c) * (1.0 + c * std::polar (1.0, -w)) / (1.0 - p * std::polar (1.0, -w)));
            };
            double lo = -0.95, hi = 1.0;        // the level at w falls as the zero's figure grows
            for (int i = 0; i < 50; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                (level (mid) > want ? lo : hi) = mid;
            }
            const double c = 0.5 * (lo + hi);
            b0 = (1.0 - p) / (1.0 + c); b1 = b0 * c; a1 = -p;
        }
        void high (double rate, double hz) noexcept     { const double k = std::tan (pi * std::min (hz, 0.49 * rate) / rate); b0 = 1.0 / (1.0 + k); b1 = -b0; a1 = (k - 1.0) / (1.0 + k); }
        double run (double x) noexcept                  { const double y = b0 * x + b1 * x1 - a1 * y1; x1 = x; y1 = y; return y; }
        void clear() noexcept                           { x1 = y1 = 0.0; }
        Complex at (double rate, double hz) const noexcept
        {
            const Complex z = std::polar (1.0, -2.0 * pi * hz / rate);
            return (b0 + b1 * z) / (1.0 + a1 * z);
        }
    };
    struct Pair
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
        void low (double rate, double hz, double q) noexcept
        {
            const double w = 2.0 * pi * hz / rate, al = std::sin (w) / (2.0 * q), c = std::cos (w), n = 1.0 / (1.0 + al);
            b0 = b2 = 0.5 * (1.0 - c) * n; b1 = (1.0 - c) * n; a1 = -2.0 * c * n; a2 = (1.0 - al) * n;
        }
        double run (double x) noexcept                  { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void clear() noexcept                           { z1 = z2 = 0.0; }
        Complex at (double rate, double hz) const noexcept
        {
            const Complex z = std::polar (1.0, -2.0 * pi * hz / rate);
            return (b0 + b1 * z + b2 * z * z) / (1.0 + a1 * z + a2 * z * z);
        }
    };

    /** The whole reverb at the app's rate: down to the tank's rate, the send, the two springs, the return with the
        Reverb pot, and back up, added to the sound. Nothing here asks for memory after prepare. */
    class Reverb
    {
    public:
        static constexpr int maxHalvings = 5;
        static constexpr double wallQ[4] { 0.5098, 0.6013, 0.9000, 2.5629 };    // an eighth-order Butterworth, in pairs
        static constexpr double wallShare = 0.93;       // the wall sits this far up toward the transition frequency

        void prepare (double sampleRate)
        {
            rate = sampleRate;
            halvings = 0;
            while (halvings < maxHalvings && rate / (double) (1 << (halvings + 1)) >= 2.2 * transitionHz)
                ++halvings;
            step = 1 << halvings;
            tankRate = rate / (double) step;
            transition = std::min (transitionHz, 0.45 * tankRate);

            const auto c = HalfBand::design (0.04);
            for (auto& h : down) h.setCoefs (c);
            for (auto& h : up)   h.setCoefs (c);

            sendCut.high (tankRate, sendCutHz());
            coil.low (tankRate, coilCornerHz());
            lift.low (tankRate, dryLiftHz());
            for (int i = 0; i < 4; ++i)
                wall[i].low (tankRate, wallShare * transition, wallQ[i]);
            ring.assign ((size_t) (2 * step + 2), 0.0f);

            // How long the way down to the tank's rate and back up holds a sound, measured with a click and no tank.
            springs[0].sections = 0;
            clear();
            wire = true;
            int peakAt = 0;
            float peak = 0.0f;
            for (int i = 0; i < 40 * step; ++i)
            {
                float s = i == 0 ? 1.0f : 0.0f;
                const float y = one (s, 1.0f);
                if (std::abs (y) > peak) { peak = std::abs (y); peakAt = i; }
            }
            wire = false;
            // ...and the send's low-pass filters at low pitches (the coil, the dry sound's lift, the wall), by their sums.
            const double filters = (1.0 / (2.0 * pi * coilCornerHz()) + 1.0 / (2.0 * pi * dryLiftHz())
                                    + (1.0 / wallQ[0] + 1.0 / wallQ[1] + 1.0 / wallQ[2] + 1.0 / wallQ[3]) / (2.0 * pi * wallShare * transition)) * tankRate;
            lagAlready = (double) peakAt / (double) step + filters;

            stretch.set (tankRate, transition);
            double sum = 0.0;
            for (int s = 0; s < numSprings; ++s)
            {
                springs[s].prepare (tankRate, springSeconds[s], stretch, lagAlready);
                sum += 1.0 / (1.0 - (double) springs[s].loop * (double) springs[s].loop);
            }
            each = (float) (1.0 / std::sqrt (sum));     // the springs' echoes then average to exactly one, for a steady sound
            wanderMost = (float) (0.5 * wanderSeconds * tankRate);
            wanderFilter = (float) std::pow (wanderFilterAt44k, 44100.0 / tankRate);
            clear();
        }

        void clear() noexcept
        {
            for (auto& h : down) h.clear();
            for (auto& h : up)   h.clear();
            have = {};
            held = {};
            sendCut.clear(); coil.clear(); lift.clear(); returnCut.clear();
            for (auto& w : wall) w.clear();
            for (auto& s : springs) if (s.sections > 0) s.clear();
            std::fill (ring.begin(), ring.end(), 0.0f);
            ringRead = 0;
            ringWrite = step - 1;       // the first samples out are silence, until the first tank sample has come back up
            gainNow = 0.0;
            knobSet = -1.0;
            noise = 0x2545f491u;
            for (auto& w : wandering) w = 0.0f;
        }

        /** Adds the reverb to n samples, the Reverb knob at `knob` (1 to 10). */
        void run (float* x, int n, float knob) noexcept
        {
            for (int i = 0; i < n; ++i)
                x[i] += one (x[i], knob);
        }

        /** True once the pot's gain has run down to nothing after the knob came back to 1: the reverb can then be left alone. */
        bool silent() const noexcept                { return gainNow < 1.0e-7; }

        // For the checks.
        /** True takes the springs out and leaves a wire in their place, so the send and the return can be measured by themselves. */
        void withoutSprings (bool wireInstead) noexcept     { noSprings = wireInstead; }
        double tankSampleRate() const noexcept      { return tankRate; }
        double transitionAt() const noexcept        { return transition; }
        const Stretch& section() const noexcept     { return stretch; }
        const Spring& spring (int s) const noexcept { return springs[(size_t) s]; }
        double heldAlready() const noexcept         { return lagAlready; }
        /** What the filters each side of the springs make of a steady note, the springs taken as their average (1). */
        Complex voicingAt (double hz, double knob) const noexcept
        {
            Pole back;
            back.high (tankRate, returnCutHz (knob));
            Complex r = sendCut.at (tankRate, hz) * coil.at (tankRate, hz) * lift.at (tankRate, hz) * back.at (tankRate, hz);
            return r * sendCutGain() * coilAmpsPerVolt() * tankVoltsPerAmp() * returnGain (knob) / dryShare();
        }
        Complex wallAt (double hz) const noexcept
        {
            Complex r = 1.0;
            for (const auto& w : wall) r *= w.at (tankRate, hz);
            return r;
        }

    private:
        /** One sample in at the app's rate, one sample of reverb out (a fixed few samples late). */
        float one (float in, float knob) noexcept
        {
            double v = in;
            for (int s = 0; ; ++s)
            {
                if (s == halvings)
                {
                    spread (tankSample (v, knob), halvings - 1);
                    break;
                }
                if (! have[(size_t) s]) { held[(size_t) s] = v; have[(size_t) s] = true; break; }
                have[(size_t) s] = false;
                v = down[(size_t) s].down (held[(size_t) s], v);
            }

            const float out = ring[(size_t) ringRead];
            if (++ringRead >= (int) ring.size()) ringRead = 0;
            return out;
        }

        /** A tank-rate sample back up to the app's rate, into the ring. */
        void spread (double v, int stage) noexcept
        {
            if (stage < 0)
            {
                ring[(size_t) ringWrite] = (float) v;
                if (++ringWrite >= (int) ring.size()) ringWrite = 0;
                return;
            }
            double first, second;
            up[(size_t) stage].up (v, first, second);
            spread (first, stage - 1);
            spread (second, stage - 1);
        }

        double tankSample (double v, float knob) noexcept
        {
            if (wire)
                return v;

            // The send: the 500 pF, the coil, and the 10 pF the dry sound has and the reverb has not; then a wall just under
            // the transition frequency (above it the chain of sections would only make an echo of itself, backwards).
            double s = lift.run (coil.run (sendCut.run (v) + (double) keepAwake));
            for (auto& w : wall) s = w.run (s);

            // The springs.
            float far = 0.0f;
            if (noSprings)
                far = (float) s / each;
            else for (int k = 0; k < numSprings; ++k)
            {
                noise = noise * 1664525u + 1013904223u;
                const float fresh = ((float) (noise >> 8) * (1.0f / 16777216.0f) - 0.5f) * 2.0f;       // -1 to 1
                wandering[(size_t) k] += (fresh - wandering[(size_t) k]) * (1.0f - wanderFilter);
                far += springs[(size_t) k].run ((float) s, wandering[(size_t) k] * wanderMost);
            }

            // The return: the .003 and the pot. The pot's gain glides (5 ms), so a turn of the knob never steps.
            if (knob != knobSet)
            {
                knobSet = knob;
                returnCut.high (tankRate, returnCutHz (knob));
                gainAim = sendCutGain() * coilAmpsPerVolt() * tankVoltsPerAmp() * returnGain (knob) / dryShare();
            }
            gainNow += (gainAim - gainNow) * glide();
            return returnCut.run ((double) (far * each)) * gainNow;
        }

        double glide() const noexcept               { return 1.0 - std::exp (-1.0 / (0.005 * tankRate)); }

        double rate = 48000.0, tankRate = 12000.0, transition = transitionHz, lagAlready = 0.0;
        int halvings = 2, step = 4;
        std::array<HalfBand, maxHalvings> down, up;
        std::array<bool, maxHalvings> have {};
        std::array<double, maxHalvings> held {};
        Pole sendCut, coil, lift, returnCut;
        std::array<Pair, 4> wall;
        Stretch stretch;
        std::array<Spring, numSprings> springs;
        std::array<float, numSprings> wandering {};
        float each = 1.0f, wanderMost = 0.0f, wanderFilter = 0.0f;
        std::uint32_t noise = 0x2545f491u;
        std::vector<float> ring;
        int ringRead = 0, ringWrite = 0;
        double gainNow = 0.0, gainAim = 0.0, knobSet = -1.0;
        bool wire = false, noSprings = false;
    };
}
