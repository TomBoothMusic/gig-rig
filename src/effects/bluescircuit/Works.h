#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstring>

/** The blue overdrive of 1995, worked out from its circuit: the sums, with no effect round them (30 Dec 2026;
    docs/effects.md, "The blue overdrive, from the circuit"). Plain C++, used by BluesCircuit.cpp and by its checks,
    which work the same circuit out a second way (its true analog answer to a quiet sound).

    WHERE EVERY VALUE COMES FROM
      Resistors, capacitors and pots: the factory's own drawing in the service notes, read part by part, and three
      builders' parts lists that repeat it. Where the lists disagree the drawing was the judge:
        - the resistor at the foot of the tone network between the stages (R51) is 15k (one list said 18k);
        - the capacitor across the 5.6k after the second stage (C17) is 6.8 nF and the one to ground after it (C19)
          is 5.6 nF (two lists gave 5.6 nF for both);
        - the Tone pot's clockwise end is the end the sound comes in at, through C100: clockwise is brighter.
      The pots' kinds are printed on the drawing: Gain two 250k "A" on one shaft, Tone 10k "B", Level 100k "A".
      "B" is a straight track. "A" is the makers' audio track, 15% of its resistance at half way (their data
      sheets); the curve between the ends and that point is OURS (a smooth one through it).

    WHAT IS OURS (no published figure, or a part a builder picks)
      - The transistors' own figures. The JFETs (the drawing's type, its middle grade): 4 mA with the gate at the
        source and 0.55 V to shut, the middle of the maker's data sheet, as a square law. The PNP after them and the
        diodes: ordinary small silicon parts.
      - The supply: 8 V and a 4 V bias, as the drawing labels them (a fresh battery gives a little more).
      - The JFET that follows the input socket, the electronic bypass switches and the two followers at the output
        pass the sound on as it is. The output amplifier gives out near its supply, gently (`outSwing`).
      - The transistor inside the 125 Hz lift is its slope where it rests (it never sees a large sound).

    The two gain stages are not "an amplifier and a clipping curve". Each is the three transistors of the drawing
    with every resistor and capacitor round them, and what follows each stage hangs on its output as it does in the
    pedal (the tone network and the diodes on the first, the treble network, Tone and Level on the second), all
    solved together every sample. */
namespace gigrig::fx::bluescircuit
{

constexpr double pi = 3.14159265358979323846;

// ---- The parts (reference designators of the factory drawing) -------------------------------------------------------
constexpr double supply = 8.0, bias = 4.0;
// From the socket to the first stage.
constexpr double r18 = 10.0e3, c14 = 47.0e-9, r15 = 1.0e6, c15 = 10.0e-6, r17 = 100.0e3, r22 = 100.0e3, c18 = 0.1e-6, r23 = 220.0e3;
// The first stage (Q10, Q11, Q9).
constexpr double r28 = 2.2e3, r30 = 4.7e3, r32 = 2.2e3, c21 = 47.0e-12, r31 = 1.5e3, c22 = 0.15e-6, r29 = 22.0e3, c23 = 47.0e-12;
// The tone network between the stages, the four diodes and the way into the second stage.
constexpr double c26 = 220.0e-12, r37 = 330.0e3, r38 = 100.0e3, c34 = 0.1e-6, c35 = 47.0e-9, r50 = 1.0e6, r51 = 15.0e3, c27 = 2.2e-9, r35 = 1.0e6;
// The second stage (Q14, Q13, Q12).
constexpr double r33 = 2.2e3, r36 = 4.7e3, r25 = 2.2e3, c20 = 100.0e-12, r34 = 2.2e3, c24 = 1.0e-6, r27 = 33.0e3, c25 = 100.0e-12;
// After it: the treble network, Tone, Level and the way into the output amplifier.
constexpr double r26 = 5.6e3, c17 = 6.8e-9, c19 = 5.6e-9, c100 = 18.0e-9, c101 = 18.0e-9, c10 = 47.0e-9, r13 = 470.0e3;
constexpr double gainPot = 250.0e3, tonePot = 10.0e3, levelPot = 100.0e3;
// The output amplifier and its 125 Hz lift (Q7).
constexpr double r8 = 6.8e3, c8 = 2.2e-9, c9 = 56.0e-9, c16 = 56.0e-9, r21 = 1.2e3, r10 = 470.0e3, r20 = 10.0e3;

// ---- Ours: the transistors and diodes ---------------------------------------------------------------------------------
constexpr double thermal = 0.02585;
constexpr double jfetIdss = 4.0e-3, jfetPinch = 0.55;                    // amps with the gate at the source; volts to shut
constexpr double pnpIs = 3.0e-14, pnpBeta = 300.0, pnpBetaReverse = 4.0;
constexpr double diodeIs = 2.52e-9, diodeN = 1.752;                      // each of the two in a row, either way
constexpr double liftBeta = 300.0;                                       // the lift's transistor
constexpr double smallCapLean = 0.55, shelfLean = 0.55;                   // Wiring::capacitor: the capacitors that hang on a transistor that can stop dead
constexpr double outSwing = 3.3;                                         // volts either side of the bias the output amplifier can give

/** How far along its track an "A" pot's wiper is (0 to 1) with the knob at 0 to 1: 15% at half way. */
inline double audioTaper (double knob) noexcept
{
    constexpr double b = 32.111111111111114;                             // ((1 / 0.15) - 1) squared
    const double k = std::clamp (knob, 0.0, 1.0);
    return (std::pow (b, k) - 1.0) / (b - 1.0);
}

// e to the x, as exact as the C library's to about one part in 10^13 and several times quicker: x is cut into a whole
// number of 32nds of a doubling, looked up, and a short series does what is left. Past x = 45 (far more current than
// the circuit can carry) it goes on as a straight line, so nothing can overflow; below -45 it is nothing.
struct ExpParts
{
    std::array<double, 32> part {};
    ExpParts()  { for (int j = 0; j < 32; ++j) part[(size_t) j] = std::exp2 ((double) j / 32.0); }
};
inline const ExpParts expParts;

inline double quickExp (double x) noexcept
{
    if (x > 45.0)       return 3.4934271057485095e19 * (1.0 + (x - 45.0));
    if (! (x > -45.0))  return 0.0;
    constexpr double perStep = 46.166241308446828, step = 0.021660849392498291;     // 32 / ln 2 and ln 2 / 32
    const double scaled = x * perStep;
    const int n = (int) (scaled + (scaled >= 0.0 ? 0.5 : -0.5));
    const double r = x - (double) n * step;
    const double series = 1.0 + r * (1.0 + r * (0.5 + r * (1.0 / 6.0 + r * (1.0 / 24.0 + r * (1.0 / 120.0)))));
    const std::uint64_t bits = (std::uint64_t) (1023 + (n >> 5)) << 52;
    double twoTo;
    std::memcpy (&twoTo, &bits, sizeof (twoTo));
    return twoTo * expParts.part[(size_t) (n & 31)] * series;
}

// A junction's voltage is never let jump far up its curve in one step of Newton's method (the circuit simulators'
// rule): past the knee a step is taken along the logarithm instead.
inline double limited (double now, double before, double vt) noexcept
{
    constexpr double knee = 0.3;
    if (now > knee && std::abs (now - before) > 2.0 * vt)
    {
        if (before > 0.0)
        {
            const double arg = 1.0 + (now - before) / vt;
            return arg > 0.0 ? before + vt * std::log (arg) : knee;
        }
        return vt * std::log (now / vt);
    }
    return now;
}

// ---- A circuit of resistors and capacitors round parts that bend ------------------------------------------------------
// N points (ground is -1), S capacitors, P points whose voltages the bending parts answer to, K currents they give.

template <int N, int S, int P, int K>
struct Wiring
{
    std::array<std::array<double, N>, N> g {};          // siemens between points
    std::array<double, N> fixed {};                     // amps into each point from the supply and the bias
    std::array<int, S> capA {}, capB {};
    std::array<double, S> farads {};
    std::array<double, S> lean {};                      // see capacitor()
    std::array<int, P> portNode {};
    std::array<std::array<double, K>, N> into {};       // how much of each bending part's current goes into each point
    int outNode = 0;

    void between (int a, int b, double ohms) noexcept
    {
        const double y = 1.0 / std::max (ohms, 1.0);
        if (a >= 0) g[(size_t) a][(size_t) a] += y;
        if (b >= 0) g[(size_t) b][(size_t) b] += y;
        if (a >= 0 && b >= 0) { g[(size_t) a][(size_t) b] -= y; g[(size_t) b][(size_t) a] -= y; }
    }
    /** A resistor from a point to a steady voltage (the supply, the bias). */
    void toVolts (int a, double ohms, double volts) noexcept
    {
        between (a, -1, ohms);
        fixed[(size_t) a] += volts / ohms;
    }
    /** 'leaning' is how the capacitor is stepped from one sample to the next: 0.5 is the trapezoid rule, which is
        exact in the middle of a step and is used for every capacitor that shapes the sound. The trapezoid rule has
        one fault: after a sudden stop (a transistor running into its supply) a small capacitor's current goes on
        flipping its sign at every sample, for ever. Leaning a little toward the end of the step (0.6) lets that die
        away in a few samples and moves a 5 kHz corner by under a tenth of a dB. */
    void capacitor (int which, int a, int b, double f, double leaning = 0.5) noexcept
    {
        capA[(size_t) which] = a;
        capB[(size_t) which] = b;
        farads[(size_t) which] = f;
        lean[(size_t) which] = leaning;
    }
};

/** The wiring worked down to what one sample needs: the P voltages, each capacitor's voltage and the output, from
    what the capacitors hold and from the bending parts' currents. */
template <int N, int S, int P, int K>
struct Reduced
{
    std::array<std::array<double, S>, P> portFromState {};
    std::array<std::array<double, K>, P> portFromCurrent {};
    std::array<double, P> portFixed {};
    std::array<std::array<double, S>, S> stateFromState {};
    std::array<std::array<double, K>, S> stateFromCurrent {};
    std::array<double, S> stateFixed {};
    std::array<double, S> outFromState {};
    std::array<double, K> outFromCurrent {};
    double outFixed = 0.0;
    std::array<double, S> conduct {};                   // C/(lean T) for each capacitor (nothing, for the circuit at rest)
    std::array<double, S> carry {};                     // (1 - lean) / lean: how much of its last current a capacitor carries on

    // The same tables laid out for the sound thread (pack): a row for each of the P voltages, then each of the S
    // capacitors' voltages, then the output.
    static constexpr int rows = P + S + 1;
    std::array<std::array<double, S>, rows> perState {};
    std::array<std::array<double, K>, rows> perCurrent {};
    std::array<double, rows> steady {};
    std::array<double, S> gather {};                    // (1 + carry) x conduct

    void pack() noexcept
    {
        for (int r = 0; r < rows; ++r)
        {
            const bool port = r < P, state = r >= P && r < P + S;
            for (int s = 0; s < S; ++s)
                perState[(size_t) r][(size_t) s] = port ? portFromState[(size_t) r][(size_t) s] : state ? stateFromState[(size_t) (r - P)][(size_t) s] : outFromState[(size_t) s];
            for (int k = 0; k < K; ++k)
                perCurrent[(size_t) r][(size_t) k] = port ? 0.0 : state ? stateFromCurrent[(size_t) (r - P)][(size_t) k] : outFromCurrent[(size_t) k];
            steady[(size_t) r] = port ? portFixed[(size_t) r] : state ? stateFixed[(size_t) (r - P)] : outFixed;
        }
        for (int s = 0; s < S; ++s) gather[(size_t) s] = (1.0 + carry[(size_t) s]) * conduct[(size_t) s];
    }
};

/** 'rate' is the rate the circuit is played at; 0 = the circuit at rest (a capacitor passes nothing). */
template <int N, int S, int P, int K>
bool reduce (const Wiring<N, S, P, K>& w, double rate, Reduced<N, S, P, K>& r) noexcept
{
    std::array<std::array<double, 2 * N>, N> m {};
    for (int i = 0; i < N; ++i)
    {
        for (int j = 0; j < N; ++j) m[(size_t) i][(size_t) j] = w.g[(size_t) i][(size_t) j];
        m[(size_t) i][(size_t) (N + i)] = 1.0;
    }
    for (int s = 0; s < S; ++s)
    {
        const double y = w.farads[(size_t) s] * rate / w.lean[(size_t) s];
        r.conduct[(size_t) s] = y;
        r.carry[(size_t) s] = (1.0 - w.lean[(size_t) s]) / w.lean[(size_t) s];
        const int a = w.capA[(size_t) s], b = w.capB[(size_t) s];
        if (a >= 0) m[(size_t) a][(size_t) a] += y;
        if (b >= 0) m[(size_t) b][(size_t) b] += y;
        if (a >= 0 && b >= 0) { m[(size_t) a][(size_t) b] -= y; m[(size_t) b][(size_t) a] -= y; }
    }
    for (int col = 0; col < N; ++col)
    {
        int best = col;
        for (int row = col + 1; row < N; ++row)
            if (std::abs (m[(size_t) row][(size_t) col]) > std::abs (m[(size_t) best][(size_t) col])) best = row;
        if (best != col) std::swap (m[(size_t) best], m[(size_t) col]);
        const double pivot = m[(size_t) col][(size_t) col];
        if (std::abs (pivot) < 1.0e-300) return false;
        const double inv = 1.0 / pivot;
        for (int c = col; c < 2 * N; ++c) m[(size_t) col][(size_t) c] *= inv;
        for (int row = 0; row < N; ++row)
        {
            const double f = m[(size_t) row][(size_t) col];
            if (row == col || f == 0.0) continue;
            for (int c = col; c < 2 * N; ++c) m[(size_t) row][(size_t) c] -= f * m[(size_t) col][(size_t) c];
        }
    }
    // The voltage at point 'at' for one amp into point 'from'.
    const auto volts = [&m] (int at, int from) { return at >= 0 && from >= 0 ? m[(size_t) at][(size_t) (N + from)] : 0.0; };
    const auto fromState = [&] (int a, int b, int s)
    {
        return volts (a, w.capA[(size_t) s]) - volts (a, w.capB[(size_t) s]) - volts (b, w.capA[(size_t) s]) + volts (b, w.capB[(size_t) s]);
    };
    const auto fromCurrent = [&] (int a, int b, int k)
    {
        double sum = 0.0;
        for (int node = 0; node < N; ++node)
            if (w.into[(size_t) node][(size_t) k] != 0.0)
                sum += w.into[(size_t) node][(size_t) k] * (volts (a, node) - volts (b, node));
        return sum;
    };
    const auto fromFixed = [&] (int a, int b)
    {
        double sum = 0.0;
        for (int node = 0; node < N; ++node)
            if (w.fixed[(size_t) node] != 0.0)
                sum += w.fixed[(size_t) node] * (volts (a, node) - volts (b, node));
        return sum;
    };
    for (int p = 0; p < P; ++p)
    {
        const int a = w.portNode[(size_t) p];
        for (int s = 0; s < S; ++s) r.portFromState[(size_t) p][(size_t) s] = fromState (a, -1, s);
        for (int k = 0; k < K; ++k) r.portFromCurrent[(size_t) p][(size_t) k] = fromCurrent (a, -1, k);
        r.portFixed[(size_t) p] = fromFixed (a, -1);
    }
    for (int i = 0; i < S; ++i)
    {
        const int a = w.capA[(size_t) i], b = w.capB[(size_t) i];
        for (int s = 0; s < S; ++s) r.stateFromState[(size_t) i][(size_t) s] = fromState (a, b, s);
        for (int k = 0; k < K; ++k) r.stateFromCurrent[(size_t) i][(size_t) k] = fromCurrent (a, b, k);
        r.stateFixed[(size_t) i] = fromFixed (a, b);
    }
    for (int s = 0; s < S; ++s) r.outFromState[(size_t) s] = fromState (w.outNode, -1, s);
    for (int k = 0; k < K; ++k) r.outFromCurrent[(size_t) k] = fromCurrent (w.outNode, -1, k);
    r.outFixed = fromFixed (w.outNode, -1);
    r.pack();
    return true;
}

// ---- The bending parts ------------------------------------------------------------------------------------------------

/** One JFET, well above its knee (its drain never comes near its source here): the current its gate lets through, and
    how that moves with the gate. */
inline void jfet (double gateToSource, double& amps, double& slope) noexcept
{
    const double x = 1.0 + gateToSource / jfetPinch;
    if (x > 0.0) { amps = jfetIdss * x * x;  slope = 2.0 * jfetIdss * x / jfetPinch; }
    else         { amps = 0.0;               slope = 0.0; }
}

/** The three transistors of one gain stage. The four voltages they answer to: the two JFETs' joined sources, the PNP's
    base (the first JFET's drain), the output (the PNP's collector) and the second JFET's gate, where the feedback
    arrives. Their four currents: the two JFETs', the PNP's base and collector. 'd' is how each current moves with
    each voltage, 'dIn' how each moves with the stage's input (the first JFET's gate). */
struct StageParts
{
    static constexpr int ports = 4, currents = 4;
    enum { source = 0, base, out, minus };

    template <std::size_t P, std::size_t K>
    static inline void at (const std::array<double, P>& u, double in, std::array<double, K>& i, double d[K][P], double* dIn = nullptr) noexcept
    {
        double ia, ga, ib, gb;
        jfet (in - u[source], ia, ga);
        jfet (u[minus] - u[source], ib, gb);

        constexpr double perVolt = 1.0 / thermal, back = 1.0 / pnpBetaReverse, fwd = 1.0 / pnpBeta;
        const double ef = quickExp ((supply - u[base]) * perVolt), er = quickExp ((u[out] - u[base]) * perVolt);
        const double forward = pnpIs * (ef - 1.0), reverse = pnpIs * (er - 1.0);
        const double gf = pnpIs * perVolt * ef, gr = pnpIs * perVolt * er;

        i[0] = ia;
        i[1] = ib;
        i[2] = forward * fwd + reverse * back;                  // out of the PNP's base
        i[3] = forward - reverse * (1.0 + back);                // out of its collector
        d[0][source] = -ga;
        d[1][source] = -gb;                         d[1][minus] = gb;
        d[2][base] = -gf * fwd - gr * back;         d[2][out] = gr * back;
        d[3][base] = -gf + gr * (1.0 + back);       d[3][out] = -gr * (1.0 + back);
        if (dIn != nullptr) { dIn[0] = ga; dIn[1] = 0.0; dIn[2] = 0.0; dIn[3] = 0.0; }
    }

    /** One row of Newton's method's table: minus this row of the circuit times the currents' slopes (only the
        slopes that are ever anything but nothing). */
    template <std::size_t K, std::size_t P>
    static inline void slopes (const std::array<double, K>& k, const double d[K][P], double* row) noexcept
    {
        row[source] = -(k[0] * d[0][source] + k[1] * d[1][source]);
        row[base] = -(k[2] * d[2][base] + k[3] * d[3][base]);
        row[out] = -(k[2] * d[2][out] + k[3] * d[3][out]);
        row[minus] = -(k[1] * d[1][minus]);
    }

    /** Whether a step of Newton's method was small enough to be the last (Newton; 'scale' is 1 after a step with a
        new table, 0.1 with a kept one). A junction that carries next to nothing may move a long way without changing
        anything, so the PNP's collector junction is judged by the current it carries: the step must change that by
        less than a thousand-millionth of an amp. */
    template <std::size_t P>
    static inline bool settled (const std::array<double, P>& u, const double* dv, const double d[][P], double scale) noexcept
    {
        const double small = 1.0e-4 * scale;
        if (std::abs (dv[source]) > small || std::abs (dv[minus]) > small || std::abs (dv[base]) > small)
            return false;
        const double across = dv[out] - dv[base];
        if (u[out] - u[base] > 0.35)
            return std::abs (across) <= small;
        const double carried = d[2][out] * pnpBetaReverse * thermal;
        return across * across * carried <= 2.0e-9 * thermal * thermal * scale * scale;
    }

    /** The slopes a kept table of Newton's method depends on: each JFET's, and the PNP's two junctions'. */
    template <std::size_t P>
    static inline void key (const double d[][P], double* slope) noexcept
    {
        slope[0] = -d[0][source];
        slope[1] = d[1][minus];
        slope[2] = -d[3][base];
        slope[3] = d[2][out] * pnpBetaReverse;
    }
    /** Which current each of those belongs to (two for the PNP's). */
    static constexpr int keyCurrent[4][2] = { { 0, 0 }, { 1, 1 }, { 2, 3 }, { 2, 3 } };

    template <std::size_t P>
    static inline void limit (std::array<double, P>& u, const std::array<double, P>& before) noexcept
    {
        u[source] = std::clamp (u[source], before[source] - 1.5, before[source] + 1.5);
        u[minus] = std::clamp (u[minus], before[minus] - 1.5, before[minus] + 1.5);
        const double wantCb = u[out] - u[base];
        const double eb = limited (supply - u[base], supply - before[base], thermal);
        u[base] = std::max (supply - eb, supply - 1.2);
        const double cb = limited (wantCb, before[out] - before[base], thermal);
        if (cb != wantCb) u[out] = u[base] + cb;
        u[out] = std::clamp (u[out], -1.0, supply + 1.0);
    }
};

/** The first stage has one more: the two pairs of diodes to ground after the tone network. */
struct StageAndDiodes
{
    static constexpr int ports = 5, currents = 5;
    static constexpr int diodes = 4;
    static constexpr double perVolt = 1.0 / (2.0 * diodeN * thermal);      // two in a row share the voltage

    static inline void at (const std::array<double, 5>& u, double in, std::array<double, 5>& i, double d[5][5], double* dIn = nullptr) noexcept
    {
        StageParts::at<5, 5> (u, in, i, d, dIn);
        const double e = quickExp (u[diodes] * perVolt), ie = quickExp (-u[diodes] * perVolt);
        i[4] = diodeIs * (e - ie);
        d[4][diodes] = diodeIs * perVolt * (e + ie);
        if (dIn != nullptr) dIn[4] = 0.0;
    }

    static inline void slopes (const std::array<double, 5>& k, const double d[5][5], double* row) noexcept
    {
        StageParts::slopes<5, 5> (k, d, row);
        row[diodes] = -(k[4] * d[4][diodes]);
    }

    static inline bool settled (const std::array<double, 5>& u, const double* dv, const double d[5][5], double scale) noexcept
    {
        // The diodes hang on a point with a hundred thousand ohms round it: ten times closer than the PNP.
        const double carried = d[4][diodes] / perVolt;
        return StageParts::settled (u, dv, d, scale) && dv[diodes] * dv[diodes] * carried * perVolt * perVolt <= 2.0e-10 * scale * scale;
    }
    static constexpr int keys = 5;
    static inline void key (const double d[5][5], double* slope) noexcept
    {
        StageParts::key (d, slope);
        slope[4] = d[4][diodes];
    }
    static constexpr int keyCurrent[5][2] = { { 0, 0 }, { 1, 1 }, { 2, 3 }, { 2, 3 }, { 4, 4 } };

    static inline void limit (std::array<double, 5>& u, const std::array<double, 5>& before) noexcept
    {
        StageParts::limit (u, before);
        const double vt = 1.0 / perVolt;
        const double now = u[diodes], was = before[diodes];
        u[diodes] = now >= 0.0 ? limited (now, std::max (was, 0.0), vt) : -limited (-now, std::max (-was, 0.0), vt);
    }
};

struct StageOnly
{
    static constexpr int ports = 4, currents = 4;
    static inline void at (const std::array<double, 4>& u, double in, std::array<double, 4>& i, double d[4][4], double* dIn = nullptr) noexcept
    {
        StageParts::at<4, 4> (u, in, i, d, dIn);
    }
    static inline void slopes (const std::array<double, 4>& k, const double d[4][4], double* row) noexcept    { StageParts::slopes<4, 4> (k, d, row); }
    static inline bool settled (const std::array<double, 4>& u, const double* dv, const double d[4][4], double scale) noexcept   { return StageParts::settled (u, dv, d, scale); }
    static constexpr int keys = 4;
    static inline void key (const double d[4][4], double* slope) noexcept     { StageParts::key (d, slope); }
    static constexpr int keyCurrent[4][2] = { { 0, 0 }, { 1, 1 }, { 2, 3 }, { 2, 3 } };
    static inline void limit (std::array<double, 4>& u, const std::array<double, 4>& before) noexcept   { StageParts::limit (u, before); }
};

/** Newton's method for the voltages that satisfy both the bending parts and the rest of the circuit: u = p + k i(u).

    A step of Newton's method needs the circuit's slopes at the present guess worked into a table (the costly part)
    and then the table used once (cheap). Between one sample and the next the slopes hardly move unless a transistor
    is on its way into or out of its stop, so the table is kept and used again until one of the slopes that matter
    has moved by a tenth (Parts::key); a step with a kept table gets ten times nearer, not the square, so it must be
    ten times smaller before it may be the last (Parts::settled). Either way the answer is right to about a ten-millionth
    of a volt, and the currents are carried over the last small step along their slopes. */
template <class Parts>
struct Newton
{
    static constexpr int P = Parts::ports, K = Parts::currents, G = Parts::keys;
    static constexpr double gentle = 0.01;              // volts: a step under this needs no holding back
    using Rows = std::array<std::array<double, K>, P>;

    double lu[P][P] = {};
    double inv[P] = {};
    int order[P] = {};
    double kept[G] = {};
    bool have = false;
    double care = 0.1;                                  // how small the last step must be (1 = a ten-thousandth of a volt with a new table): at 1 a stage
                                                        // driven into its stops came out 56 dB under the true answer, at 0.1 138 dB; the checks ask for far less

    void forget() noexcept      { have = false; }

    /** 'u' comes in as a first guess and goes out as the answer, 'i' goes out as the parts' currents; 'reach' is the
        largest of the circuit's figures that turn each key slope into a voltage. Returns the steps it took (most =
        it gave up, which the checks count). */
    inline int solve (const std::array<double, P>& p, const Rows& k, const std::array<double, G>& reach, double in,
                      std::array<double, P>& u, std::array<double, K>& i, int most = 80) noexcept
    {
        double d[K][P] = {};
        double lastMove = 1.0e9;
        bool afresh = ! have;
        for (int steps = 0; steps < most; ++steps)
        {
            Parts::at (u, in, i, d);
            double f[P];
            for (int r = 0; r < P; ++r)
            {
                const auto& kr = k[(size_t) r];
                double sum = u[(size_t) r] - p[(size_t) r];
                for (int j = 0; j < K; ++j) sum -= kr[(size_t) j] * i[(size_t) j];
                f[r] = sum;
            }
            double now[G];
            Parts::key (d, now);
            for (int g = 0; g < G && ! afresh; ++g)
                afresh = std::abs (now[g] - kept[g]) * reach[(size_t) g] > 0.1 * (1.0 + kept[g] * reach[(size_t) g]);
            const bool fresh = afresh;
            if (fresh)
            {
                if (! table (k, d))
                    return most;
                for (int g = 0; g < G; ++g) kept[g] = now[g];
                afresh = false;
            }

            double dv[P];
            for (int r = 0; r < P; ++r)
            {
                double sum = f[order[r]];
                for (int c = 0; c < r; ++c) sum -= lu[r][c] * dv[c];
                dv[r] = sum;
            }
            for (int r = P - 1; r >= 0; --r)
            {
                double sum = dv[r];
                for (int c = r + 1; c < P; ++c) sum -= lu[r][c] * dv[c];
                dv[r] = sum * inv[r];
            }
            double moved = 0.0;
            for (int r = 0; r < P; ++r)
            {
                dv[r] = -dv[r];
                moved = std::max (moved, std::abs (dv[r]));
            }
            if (moved > gentle)
            {
                // A long step: a junction is not let jump far up its curve.
                const std::array<double, P> before = u;
                for (int r = 0; r < P; ++r) u[(size_t) r] = before[(size_t) r] + dv[r];
                Parts::limit (u, before);
                moved = 0.0;
                for (int r = 0; r < P; ++r)
                {
                    dv[r] = u[(size_t) r] - before[(size_t) r];
                    moved = std::max (moved, std::abs (dv[r]));
                }
            }
            else
                for (int r = 0; r < P; ++r) u[(size_t) r] += dv[r];
            if (Parts::settled (u, dv, d, (fresh ? 1.0 : 0.1) * care))
            {
                for (int j = 0; j < K; ++j)
                    for (int c = 0; c < P; ++c)
                        i[(size_t) j] += d[j][c] * dv[c];
                return steps + 1;
            }
            if (! fresh && moved > 0.3 * lastMove)
                afresh = true;                      // the kept table is not getting there: a new one
            lastMove = moved;
        }
        Parts::at (u, in, i, d);
        have = false;
        return most;
    }

private:
    inline bool table (const Rows& k, const double d[K][P]) noexcept
    {
        for (int r = 0; r < P; ++r)
        {
            Parts::slopes (k[(size_t) r], d, lu[r]);
            lu[r][r] += 1.0;
            order[r] = r;
        }
        have = false;
        for (int col = 0; col < P; ++col)
        {
            int best = col;
            for (int r = col + 1; r < P; ++r)
                if (std::abs (lu[r][col]) > std::abs (lu[best][col])) best = r;
            if (best != col)
            {
                for (int c = 0; c < P; ++c) std::swap (lu[best][c], lu[col][c]);
                std::swap (order[best], order[col]);
            }
            const double pivot = lu[col][col];
            if (std::abs (pivot) < 1.0e-300) return false;
            inv[col] = 1.0 / pivot;
            for (int r = col + 1; r < P; ++r)
            {
                const double m = lu[r][col] * inv[col];
                lu[r][col] = m;
                for (int c = col + 1; c < P; ++c) lu[r][c] -= m * lu[col][c];
            }
        }
        have = true;
        return true;
    }
};

// ---- The two stages as wired in the pedal -----------------------------------------------------------------------------

namespace first
{
    constexpr int N = 10, S = 7, P = 5, K = 5;
    enum Node { source = 0, base, out, minus, leg, treble, slope, clip, mid, gate2 };
    using Wires = Wiring<N, S, P, K>;
    using Worked = Reduced<N, S, P, K>;

    /** 'gain' is the knob, 0 to 1. */
    inline Wires wiring (double gain) noexcept
    {
        Wires w;
        w.between (source, -1, r30);
        w.toVolts (base, r28, supply);
        w.between (out, -1, r32);
        w.between (out, minus, r29 + gainPot * audioTaper (gain));        // R29 and the Gain pot's first half
        w.between (minus, leg, r31);
        w.between (treble, clip, r37);
        w.between (out, slope, r38);
        w.between (clip, mid, r50);
        w.between (mid, -1, r51);
        w.toVolts (gate2, r35, bias);
        w.capacitor (0, base, out, c21, smallCapLean);
        w.capacitor (1, out, minus, c23, smallCapLean);
        w.capacitor (2, leg, -1, c22);
        w.capacitor (3, out, treble, c26);
        w.capacitor (4, slope, clip, c34);
        w.capacitor (5, slope, mid, c35);
        w.capacitor (6, clip, gate2, c27);
        w.portNode = { source, base, out, minus, clip };
        w.into[source][0] = 1.0;    w.into[source][1] = 1.0;
        w.into[base][0] = -1.0;     w.into[base][2] = 1.0;
        w.into[out][3] = 1.0;
        w.into[clip][4] = -1.0;
        w.outNode = gate2;
        return w;
    }
}

namespace second
{
    constexpr int N = 11, S = 8, P = 4, K = 4;
    enum Node { source = 0, base, out, minus, leg, shelf, potTop, wiper, potFoot, level, toAmp };
    using Wires = Wiring<N, S, P, K>;
    using Worked = Reduced<N, S, P, K>;

    /** The knobs, 0 to 1. Tone clockwise moves its wiper toward the end the sound comes in at. */
    inline Wires wiring (double gain, double tone, double levelKnob) noexcept
    {
        Wires w;
        const double t = std::clamp (tone, 0.0, 1.0), a = audioTaper (levelKnob);
        w.between (source, -1, r36);
        w.toVolts (base, r33, supply);
        w.between (out, -1, r25);
        w.between (out, minus, r27 + gainPot * audioTaper (gain));        // R27 and the Gain pot's second half
        w.between (minus, leg, r34);
        w.between (out, shelf, r26);
        w.between (potTop, wiper, tonePot * (1.0 - t));
        w.between (wiper, potFoot, tonePot * t);
        w.between (wiper, level, levelPot * (1.0 - a));
        w.between (level, -1, levelPot * a);
        w.toVolts (toAmp, r13, bias);
        w.capacitor (0, base, out, c20, smallCapLean);
        w.capacitor (1, out, minus, c25, smallCapLean);
        w.capacitor (2, leg, -1, c24);
        w.capacitor (3, out, shelf, c17, shelfLean);
        w.capacitor (4, shelf, -1, c19, shelfLean);
        w.capacitor (5, shelf, potTop, c100);
        w.capacitor (6, potFoot, -1, c101);
        w.capacitor (7, level, toAmp, c10);
        w.portNode = { source, base, out, minus };
        w.into[source][0] = 1.0;    w.into[source][1] = 1.0;
        w.into[base][0] = -1.0;     w.into[base][2] = 1.0;
        w.into[out][3] = 1.0;
        w.outNode = toAmp;
        return w;
    }
}

/** For each slope Parts::key names, the largest figure of the circuit's that turns its current into a voltage. */
template <class Parts>
std::array<double, Parts::keys> reachOf (const std::array<std::array<double, Parts::currents>, Parts::ports>& k) noexcept
{
    std::array<double, Parts::keys> reach {};
    for (int g = 0; g < Parts::keys; ++g)
        for (int which = 0; which < 2; ++which)
            for (int r = 0; r < Parts::ports; ++r)
                reach[(size_t) g] = std::max (reach[(size_t) g], std::abs (k[(size_t) r][(size_t) Parts::keyCurrent[g][which]]));
    return reach;
}

/** Where a circuit rests with no sound: every capacitor passing nothing, the stage's input at the bias. */
template <class Parts, int N, int S>
struct Rest
{
    std::array<double, Parts::ports> ports {};
    std::array<double, Parts::currents> currents {};
    std::array<double, S> capVolts {};
    double out = 0.0;
    bool found = false;
};

template <class Parts, int N, int S>
Rest<Parts, N, S> findRest (const Wiring<N, S, Parts::ports, Parts::currents>& w) noexcept
{
    Reduced<N, S, Parts::ports, Parts::currents> r;
    Rest<Parts, N, S> rest;
    if (! reduce (w, 0.0, r))
        return rest;
    for (int p = 0; p < Parts::ports; ++p) rest.ports[(size_t) p] = 0.0;
    rest.ports[StageParts::source] = bias + 0.4;
    rest.ports[StageParts::base] = supply - 0.6;
    rest.ports[StageParts::out] = bias;
    rest.ports[StageParts::minus] = bias;
    Newton<Parts> newton;
    const auto reach = reachOf<Parts> (r.portFromCurrent);
    for (int again = 0; again < 40 && ! rest.found; ++again)
        rest.found = newton.solve (r.portFixed, r.portFromCurrent, reach, bias, rest.ports, rest.currents, 200) < 200;
    for (int s = 0; s < S; ++s)
    {
        double v = r.stateFixed[(size_t) s];
        for (int k = 0; k < Parts::currents; ++k) v += r.stateFromCurrent[(size_t) s][(size_t) k] * rest.currents[(size_t) k];
        rest.capVolts[(size_t) s] = v;
    }
    rest.out = r.outFixed;
    for (int k = 0; k < Parts::currents; ++k) rest.out += r.outFromCurrent[(size_t) k] * rest.currents[(size_t) k];
    return rest;
}

/** A circuit's true analog answer to a sound too small to bend anything, at one frequency: the output for one volt
    at the stage's input. The bending parts are their slopes at rest. For the checks, never the sound thread. */
template <class Parts, int N, int S>
std::complex<double> quietAnswer (const Wiring<N, S, Parts::ports, Parts::currents>& w, double hz)
{
    using cd = std::complex<double>;
    constexpr int P = Parts::ports, K = Parts::currents;
    const auto rest = findRest<Parts, N, S> (w);
    std::array<double, K> i {};
    double d[K][P] = {}, dIn[K] = {};
    Parts::at (rest.ports, bias, i, d, dIn);

    std::array<std::array<cd, N + 1>, N> a {};
    for (int r = 0; r < N; ++r)
        for (int c = 0; c < N; ++c)
            a[(size_t) r][(size_t) c] = w.g[(size_t) r][(size_t) c];
    const cd jw (0.0, 2.0 * pi * hz);
    for (int s = 0; s < S; ++s)
    {
        const cd y = jw * w.farads[(size_t) s];
        const int x = w.capA[(size_t) s], z = w.capB[(size_t) s];
        if (x >= 0) a[(size_t) x][(size_t) x] += y;
        if (z >= 0) a[(size_t) z][(size_t) z] += y;
        if (x >= 0 && z >= 0) { a[(size_t) x][(size_t) z] -= y; a[(size_t) z][(size_t) x] -= y; }
    }
    for (int node = 0; node < N; ++node)
        for (int k = 0; k < K; ++k)
        {
            const double share = w.into[(size_t) node][(size_t) k];
            if (share == 0.0) continue;
            for (int p = 0; p < P; ++p)
                a[(size_t) node][(size_t) w.portNode[(size_t) p]] -= share * d[k][p];
            a[(size_t) node][N] += share * dIn[k];
        }
    for (int col = 0; col < N; ++col)
    {
        int best = col;
        for (int row = col + 1; row < N; ++row)
            if (std::abs (a[(size_t) row][(size_t) col]) > std::abs (a[(size_t) best][(size_t) col])) best = row;
        std::swap (a[(size_t) best], a[(size_t) col]);
        const cd pivot = a[(size_t) col][(size_t) col];
        for (int row = 0; row < N; ++row)
        {
            if (row == col) continue;
            const cd f = a[(size_t) row][(size_t) col] / pivot;
            for (int c = col; c <= N; ++c) a[(size_t) row][(size_t) c] -= f * a[(size_t) col][(size_t) c];
        }
    }
    return a[(size_t) w.outNode][N] / a[(size_t) w.outNode][(size_t) w.outNode];
}

/** One stage, played: what its capacitors hold and where its voltages were. */
template <class Parts, int N, int S>
struct Played
{
    static constexpr int P = Parts::ports, K = Parts::currents;
    using Worked = Reduced<N, S, P, K>;
    std::array<double, S> z {};
    std::array<double, P> u {}, before {}, earlier {};
    Newton<Parts> newton;
    std::array<double, Parts::keys> reach {};
    int worst = 0;                                      // the most steps any sample took since it was last asked
    std::array<double, S> homeZ {};                     // where it rests (rest()): a sample Newton's method gave up on puts it back there
    std::array<double, P> homeU {};

    /** How far from the bias a stage's input can ever be: the JFET follower before the first stage and the
        stage itself can swing no further than their supply, a diode's drop past it at most. A far hotter sound
        (boosts stacked in front, 34 dB over full scale and up) is held there: beyond it the square law of the
        JFETs runs without end, Newton's method gave up on many samples and the stage was left thousands of volts
        from anywhere it could be (review, 1 Jan 2027). Every sound the checks play stays well inside it. */
    static constexpr double reachIn = supply + 0.6;

    /** After the knobs moved (the tables changed). */
    void changed (const Worked& worked) noexcept
    {
        reach = reachOf<Parts> (worked.portFromCurrent);
        newton.forget();
    }

    void rest (const Rest<Parts, N, S>& r, const Worked& worked) noexcept
    {
        for (int s = 0; s < S; ++s) z[(size_t) s] = worked.conduct[(size_t) s] * r.capVolts[(size_t) s];
        u = r.ports;
        before = r.ports;
        earlier = r.ports;
        homeZ = z;
        homeU = r.ports;
        worst = 0;
        changed (worked);
    }

    /** One sample: the stage's input in volts (bias and all), its output out. */
    inline double tick (const Worked& w, double in) noexcept
    {
        in = std::clamp (in, bias - reachIn, bias + reachIn);
        constexpr int rows = Worked::rows;
        double v[rows];
        for (int r = 0; r < rows; ++r)
        {
            const auto& row = w.perState[(size_t) r];
            double sum = w.steady[(size_t) r];
            for (int s = 0; s < S; ++s) sum += row[(size_t) s] * z[(size_t) s];
            v[r] = sum;
        }
        std::array<double, P> p;
        for (int k = 0; k < P; ++k) p[(size_t) k] = v[k];

        // Starts where the voltages are heading (the curve through the last three answers).
        const std::array<double, P> last = u;
        double ahead = 0.0;
        for (int k = 0; k < P; ++k)
        {
            u[(size_t) k] = 3.0 * (last[(size_t) k] - before[(size_t) k]) + earlier[(size_t) k];
            ahead = std::max (ahead, std::abs (u[(size_t) k] - last[(size_t) k]));
        }
        if (ahead > Newton<Parts>::gentle)
            Parts::limit (u, last);
        earlier = before;
        before = last;
        std::array<double, K> i;
        constexpr int most = 80;
        const int steps = newton.solve (p, w.portFromCurrent, reach, in, u, i, most);
        worst = std::max (worst, steps);
        if (steps >= most)
        {
            // Given up: no answer to trust, so none is played. The stage goes back to where it rests (as a reset
            // does) and gives out its bias, rather than carrying a wrong charge on its capacitors into the samples after.
            z = homeZ;
            u = homeU;
            before = homeU;
            earlier = homeU;
            newton.forget();
            return bias;
        }

        for (int r = P; r < rows; ++r)
        {
            const auto& row = w.perCurrent[(size_t) r];
            double sum = v[r];
            for (int k = 0; k < K; ++k) sum += row[(size_t) k] * i[(size_t) k];
            v[r] = sum;
        }
        for (int j = 0; j < S; ++j)
            z[(size_t) j] = w.gather[(size_t) j] * v[P + j] - w.carry[(size_t) j] * z[(size_t) j];
        return v[P + S];
    }
};

using FirstStage = Played<StageAndDiodes, first::N, first::S>;
using SecondStage = Played<StageOnly, second::N, second::S>;

} // namespace gigrig::fx::bluescircuit
