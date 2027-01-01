#pragma once

#include "../Effect.h"
#include "../Oversampler.h"

#include <array>
#include <complex>

namespace gigrig::fx
{

/** "facefuzz": the round two-transistor fuzz of 1966, worked out from its circuit (30 Dec 2026, Tom: every pedal as
    close to the original as it can be; docs/effects.md, "The round fuzz, from the circuit"). The first copy, `fuzz`,
    is a shaped curve with a Tone and a Bias knob the pedal never had; it is untouched and both are offered.

    The circuit is eleven parts, and all of them are here with the values of the published schematic:
      - C1, 2.2 uF, from the guitar to the first transistor's base;
      - Q1, emitter to ground, its collector fed through R1 (33k) and wired straight to Q2's base;
      - Q2, its collector fed through R3 (8.2k) and R2 (470 ohms) in a row, the output taken between them through C3
        (10 nF) to the Volume pot (500k, logarithmic);
      - the Fuzz pot (1k) from Q2's emitter to ground, its wiper to ground through C2 (20 uF): turned up, the
        capacitor shorts the emitter for sound and the stage has all its gain;
      - R4 (100k) from Q2's emitter back to Q1's base: the feedback that sets where both transistors rest and
        makes the pedal's input a very low impedance.

    That low input is why the pedal answers the guitar as it does, so the guitar is part of the circuit here: a
    resistance in a row before C1 (`pickupOhms`: a pickup's own resistance with the guitar's volume full up; the rig
    only ever sees the voltage the guitar gave an input that does not load it). OUR ASSUMPTION, and Tom's pick by ear
    (30 Dec 2026): the first build also had the pickup's coil there (2.5 H), which takes the top off the sound as the
    pedal's low input loads it; he heard both on his own take and chose the brighter one without the coil, which
    suits both his humbuckers and his single coils. So there is no coil in the circuit.

    The transistors are germanium, each two junctions that work on each other (the Ebers-Moll equations), with the
    junction figures measured on a real part of the pedal's type in a published paper and the current gains builders
    pick for the two places. Nothing here is a curve chosen to sound like a fuzz: the two transistors, the feedback
    and every capacitor are solved together, exactly, every sample (Newton's method on the four junction voltages; the
    rest of the circuit is worked down beforehand to a small table, as circuit::Net does, which that class cannot do
    here because the transistors sit inside the feedback loop). It runs at twice the rate (four times at 44.1 or
    48 kHz). The original is a PNP circuit on a positive ground; this is its mirror image with the sound turned over
    going in and coming out, which is the same thing. Volts: 0.5 of full scale is a volt at the guitar, as every
    drive here.

    Settings, the pedal's own two: Fuzz and Volume, 0 to 10. The Fuzz KNOB'S LAW IS OURS (30 Dec 2026, Tom: "5 was
    pretty clean still, and 10 was way too distorted"): the pedal has a plain pot, and with one the gain goes from
    17 to 22 dB over the first half of the turn and from 22 to 46 dB over the second, most of it in the last tenth.
    `fuzzTaper` puts the wiper where the gain rises by the same 3 dB for each number on the knob (measured on the
    circuit's own answer, and on Tom's take: the share of the sound that is bent goes 1%, 6%, 23%, 35%, 39% at
    Fuzz 0, 2, 5, 8, 10, where the plain pot gave 1%, 1.5%, 6%, 19%, 39%). Fuzz 0 and Fuzz 10 are the pot's two ends,
    as ever. Ids: never rename. */
class FaceFuzz final : public Effect
{
public:
    FaceFuzz();
    std::string typeId() const override             { return "facefuzz"; }
    int latencySamples() const noexcept override    { return os.latencySamples(); }

    // The parts (reference designators of the published schematic).
    static constexpr double supply = 9.0;
    static constexpr double c1 = 2.2e-6, c2 = 20.0e-6, c3 = 10.0e-9;
    static constexpr double r1 = 33.0e3, r2 = 470.0, r3 = 8.2e3, r4 = 100.0e3, fuzzPot = 1.0e3, volumePot = 500.0e3;
    // The guitar: a pickup's resistance, its volume full up, and no coil. Our assumption, picked by Tom's ear.
    static constexpr double pickupOhms = 6.0e3;
    // The Fuzz knob's law (ours): how many times the gain grows from Fuzz 0 to Fuzz 10 (the circuit's own figure:
    // 29.5 dB at 1 kHz, a check).
    static constexpr double fuzzSpread = 30.0;
    // The germanium junctions. MEASURED on a part of the pedal's type (the paper named in the guide, its Ebers-Moll
    // column): the forward and reverse emission coefficients, the reverse current gain and the thermal voltage.
    static constexpr double nForward = 1.168, nReverse = 1.171, betaReverse = 4.568, thermal = 0.0255;
    // OURS, as a builder picks a pair: the saturation current (the measured part's 23.75 uA is a leaky one: with it,
    // or with its forward gain of 45, the circuit rests with Q2 all but shut, a pedal a builder rejects; a fifth of
    // it leaks about 80 uA from collector to emitter with the base open, inside the builders' rule of 100) and the
    // forward current gains of the two places, chosen so that the circuit rests where the published analysis says a
    // good one does: Q2's collector at half the battery. A check holds the resting voltages.
    static constexpr double satCurrent = 1.2e-6;
    static constexpr double beta1 = 70.0, beta2 = 120.0;

    /** For the checks, never the sound thread. Where the circuit rests with no sound: Q1's base and collector, Q2's
        collector and emitter, in the original's volts (so all negative). */
    struct Rest { double base1 = 0.0, collector1 = 0.0, collector2 = 0.0, emitter2 = 0.0; };
    static Rest restingVolts();
    /** The true analog answer of the whole pedal to a sound too small to bend: what comes out of the Volume pot for
        one volt from the guitar, at one frequency (volume the knob, 0 to 1; fuzz the POT'S WIPER, 0 to 1, which is
        fuzzTaper of the knob). */
    static std::complex<double> analogResponse (double hz, double fuzz, double volume);
    /** The same from the pedal's own input socket, with the guitar left out of it (what a bench test measures). */
    static std::complex<double> socketResponse (double hz, double fuzz, double volume);
    /** What the guitar sees looking into the pedal at one frequency, in ohms. */
    static double inputOhms (double hz, double fuzz);
    /** How far the Volume pot's wiper is up its track's resistance (0 to 1) with the knob at 0 to 1. */
    static double volumeTaper (double knob) noexcept;
    /** How far the Fuzz pot's wiper is up its track (0 to 1) with the knob at 0 to 1: our law, see above. */
    static double fuzzTaper (double knob) noexcept;

    /** For the checks: steps of Newton's method a sample took, on average, since the last reset. */
    double meanSteps() const noexcept   { return solves > 0 ? (double) stepsTaken / (double) solves : 0.0; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;
    void update();

    static constexpr int nodes = 8, states = 3, ports = 4;

    int pFuzz, pVolume;
    Oversampler os;
    long long solves = 0, stepsTaken = 0;       // Newton's method's work since the last reset (for the checks)


    // The linear circuit worked down (update()): the junction voltages, each state's voltage and the output, from
    // what the states hold, the guitar, the supply and the transistors' currents. (A Row has four places; the three
    // capacitors use the first three of a "FromState" row.)
    using Row = std::array<double, ports>;
    std::array<Row, ports> portFromState {}, portFromCurrent {};
    Row portFromIn {}, portFromSupply {};
    std::array<Row, states> stateFromState {}, stateFromCurrent {};
    std::array<double, states> stateFromIn {}, stateFromSupply {}, g {};
    Row outFromState {}, outFromCurrent {};
    double outFromIn = 0.0, outFromSupply = 0.0;
    double volume = 0.0;

    // Where it rests (worked out once), and what each channel holds. At rest only the Fuzz pot's whole track is seen
    // (C2 passes nothing), which is its 1k, or 1001 ohms at either end, where each half is held to at least 1 ohm:
    // both are worked out, and a reset takes the one the knob is at (between them, the share: the knob's last
    // thousandth).
    struct RestPoint { Row ports {}; double base = 0.0, emitter = 0.0, tap = 0.0; };
    RestPoint restMid, restEnd;
    struct Held { std::array<double, states> z {}; Row v {}, before {}; };
    std::array<Held, 2> held {};
};

} // namespace gigrig::fx
