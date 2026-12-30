#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace gigrig::fx::circuitwah
{

/** The classic two-transistor wah circuit, solved whole (30 Dec 2026; docs/effects.md, "The wah, from the circuit").

    The circuit, as the published analyses and a conference paper on modelling it draw it (sources in the guide):

        in -- Rin -- Cin -- base of Q1                     Q1: the gain stage. Collector to the supply through Rc,
                             |                                 emitter to ground through Re.
                             Rb                            Rb (1.5k) leads from the base to the "tank" node, where the
                             |                                 coil (with the Q resistor across it) goes to the bias
        tank node -- coil // Rq -- bias node                   node (held still by a big capacitor) and the sweep
            |                        |                         capacitor Cf goes to the emitter of Q2.
            Cf                      R6 from Q1's collector, R8 and the big capacitor to ground
            |
        emitter of Q2 (a follower, Re2 to ground)          Q2's base hears the pot's wiper through a capacitor, and is
                                                               biased from Q1's collector through R5.
        Q1's collector -- Cout -- the output and the top of the pot; the pot's other end to ground.

    How it sweeps with nothing but a volume pot: Q2 sends a share of the output back through Cf to the input side
    of Q1, so Cf looks many times bigger than it is (the more share, the bigger), and it is that pretended capacitor
    that rings with the coil. Heel down the wiper is at the top (all of the output, the lowest note); toe down it is
    at the ground end (none of it, Cf as it is, the highest).

    How it is played here: every node's voltage is an unknown; a capacitor or the coil is a resistor with a current
    source beside it, one sample at a time (the trapezoid rule); the two transistors are the textbook pair of diodes
    with gain (Ebers and Moll), solved exactly every sample by Newton's method. Everything is counted from the
    circuit's resting point, so silence in is silence out and nothing thumps when it starts. The pot moves every
    sample without the whole circuit being worked out again (its two halves are taken out of the equations and put
    back by a two-by-two sum: the method of the conference paper).

    Plain C++, no memory asked for after construction. tick() is for the sound thread; response() and the rest are
    for checks and screens. */

constexpr double pi = 3.14159265358979323846;
constexpr double thermalVolts = 0.02585;

/** The very same number (asked on purpose: has a setting moved at all?). */
inline bool same (double a, double b) noexcept    { return ! (a < b) && ! (b < a); }

/** Every part of one pedal. */
struct Parts
{
    double rin = 68.0e3, cin = 10.0e-9;         // the input resistor and capacitor
    double rb = 1.5e3;                          // base to the tank node
    double rc = 22.0e3, re = 390.0;             // Q1's collector and emitter resistors
    double r6 = 470.0e3, r8 = 82.0e3;           // Q1's bias: from its collector, and to ground
    double cbias = 4.7e-6;                      // holds the bias node still
    double rq = 33.0e3;                         // across the coil: the "Q resistor"
    double coil = 0.5, coilLoss = 40.0;         // henries, and the ohms it loses in series (winding and core)
    double cf = 10.0e-9;                        // the sweep capacitor
    double cout = 0.22e-6, cwiper = 0.22e-6;    // to the pot's top, and from its wiper to Q2
    double r5 = 470.0e3;                        // Q2's bias, from Q1's collector
    double re2 = 10.0e3, rc2 = 1.0e3;           // Q2's emitter and collector resistors
    double pot = 100.0e3;
    double load = 1.0e6;                        // what the pedal plays into (an amp's input)
    double supply = 8.15;
    double is = 20.3e-15, betaF = 1430.0, betaR = 4.0;      // the transistors
    double bufferHz = 16.0;                     // the input buffer's low cut (0 = no buffer)
};

/** The models offered. Only ever add at the end. */
enum Model { classic = 0, sixties = 1, numModels = 2 };

inline Parts partsFor (int model) noexcept
{
    Parts p;                                    // Classic: the values of the published analysis and of the paper's table
    if (model == sixties)
    {
        p.re = 470.0;                           // the original's emitter resistor
        p.r8 = 100.0e3;
        p.cbias = 4.0e-6;
        p.coilLoss = 55.0;                      // a "halo" coil: more winding resistance (ours: see the guide)
        p.supply = 9.0;                         // the battery, straight
        p.is = 18.0e-15; p.betaF = 290.0;       // a low to medium gain transistor of its day (datasheet middle)
        p.bufferHz = 0.0;                       // no buffer: the guitar meets the 68k
    }
    return p;
}

/** The least and most of the pot's track the wiper reaches (measured in a pedal, in the paper). */
constexpr double wiperLeast = 0.008, wiperMost = 0.999;

/** Where the wiper sits for a foot position: the share of the pot above ground (1 = heel down on an untouched pedal).
    pedal, heelStop, toeStop 0 to 1 (the foot, and where on the rocker's travel its two ends are); gear in shares of
    the pot's track, + toward the toe (the rack moved along the pinion: the same travel on another part of the track,
    and what would run off the end of the track stays at the end); taperMid = the share of the track's resistance
    reached half way round (0.5 a linear pot, 0.15 an audio one). */
inline double wiperAt (double pedal, double heelStop, double toeStop, double gear, double taperMid) noexcept
{
    const double travel = heelStop + std::clamp (pedal, 0.0, 1.0) * (toeStop - heelStop);
    const double fromGround = 1.0 - std::clamp (travel + gear, 0.0, 1.0);
    const double mid = std::clamp (taperMid, 0.02, 0.5);
    double share = fromGround;
    if (mid < 0.499)
    {
        const double root = 1.0 / mid - 1.0, b = root * root;
        share = (std::pow (b, fromGround) - 1.0) / (b - 1.0);
    }
    return wiperLeast + (wiperMost - wiperLeast) * share;
}

/** One transistor as Ebers and Moll have it: the currents into its base and collector for the two junction voltages
    (base to emitter, base to collector), and how they change with each. Past 'top' volts the curve goes on as a
    straight line, so no number can run away. */
struct Junctions
{
    double ib = 0.0, ic = 0.0;
    double dIbDe = 0.0, dIbDc = 0.0, dIcDe = 0.0, dIcDc = 0.0;
};

inline void diode (double v, double& e, double& de) noexcept
{
    constexpr double top = 0.95;
    if (v > top)
    {
        const double et = std::exp (top / thermalVolts);
        de = et / thermalVolts;
        e = et + de * (v - top);
    }
    else if (v < -1.0)
    {
        e = 0.0;            // a junction well shut passes nothing worth working out (under 1e-30 amps)
        de = 0.0;
    }
    else
    {
        e = std::exp (v / thermalVolts);
        de = e / thermalVolts;
    }
}

inline Junctions transistor (const Parts& p, double vbe, double vbc) noexcept
{
    double ee, de, ec, dc;
    diode (vbe, ee, de);
    diode (vbc, ec, dc);
    Junctions j;
    j.ib = p.is * ((ee - 1.0) / p.betaF + (ec - 1.0) / p.betaR);
    j.ic = p.is * ((ee - 1.0) - (1.0 + 1.0 / p.betaR) * (ec - 1.0));
    j.dIbDe = p.is * de / p.betaF;
    j.dIbDc = p.is * dc / p.betaR;
    j.dIcDe = p.is * de;
    j.dIcDc = -p.is * (1.0 + 1.0 / p.betaR) * dc;
    return j;
}

/** The circuit at rest: each transistor's junction voltages with no sound, and Q1's collector voltage. */
struct Rest
{
    double vbe1 = 0.6, vbc1 = -3.5, vbe2 = 0.6, vbc2 = -4.0;
    double collector1 = 4.0, emitter2 = 3.5;
};

// Node numbers (0 is ground; the supply is ground too once everything is counted from rest).
enum Node { nIn = 1, nCin, nBase1, nColl1, nEmit1, nTank, nBias, nOut, nWiper, nBase2, nEmit2, nColl2, nCoil, numNodes = nCoil };

inline Rest restingPoint (const Parts& p) noexcept
{
    // Six unknowns: Q1's base, collector and emitter, the bias node, Q2's base and emitter. Capacitors pass nothing,
    // the coil is its loss. Newton's method from the textbook guess, small steps.
    const double tankToBias = 1.0 / (1.0 / p.rq + 1.0 / std::max (p.coilLoss, 1.0e-3)) + p.rb;
    std::array<double, 6> x { 0.62, 4.0, 0.08, 0.7, 3.5, 2.95 };
    const auto f = [&] (const std::array<double, 6>& v)
    {
        const Junctions q1 = transistor (p, v[0] - v[2], v[0] - v[1]);
        const double coll2 = p.supply;      // rc2's small drop changes no current here: put in afterwards
        const Junctions q2 = transistor (p, v[4] - v[5], v[4] - coll2);
        return std::array<double, 6> {
            (v[3] - v[0]) / tankToBias - q1.ib,
            (p.supply - v[1]) / p.rc - q1.ic - (v[1] - v[3]) / p.r6 - (v[1] - v[4]) / p.r5,
            v[2] / p.re - q1.ic - q1.ib,
            (v[1] - v[3]) / p.r6 - v[3] / p.r8 - (v[3] - v[0]) / tankToBias,
            (v[1] - v[4]) / p.r5 - q2.ib,
            v[5] / p.re2 - q2.ic - q2.ib };
    };
    for (int it = 0; it < 400; ++it)
    {
        const auto f0 = f (x);
        std::array<std::array<double, 7>, 6> a {};
        for (int j = 0; j < 6; ++j)
        {
            auto d = x;
            d[(size_t) j] += 1.0e-7;
            const auto f1 = f (d);
            for (int i = 0; i < 6; ++i)
                a[(size_t) i][(size_t) j] = (f1[(size_t) i] - f0[(size_t) i]) / 1.0e-7;
        }
        for (int i = 0; i < 6; ++i)
            a[(size_t) i][6] = -f0[(size_t) i];
        for (int col = 0; col < 6; ++col)
        {
            int best = col;
            for (int r = col + 1; r < 6; ++r)
                if (std::abs (a[(size_t) r][(size_t) col]) > std::abs (a[(size_t) best][(size_t) col])) best = r;
            std::swap (a[(size_t) best], a[(size_t) col]);
            const double pivot = a[(size_t) col][(size_t) col];
            if (std::abs (pivot) < 1.0e-300) break;
            for (int r = 0; r < 6; ++r)
            {
                if (r == col) continue;
                const double m = a[(size_t) r][(size_t) col] / pivot;
                for (int c = col; c < 7; ++c)
                    a[(size_t) r][(size_t) c] -= m * a[(size_t) col][(size_t) c];
            }
        }
        double biggest = 0.0;
        for (int i = 0; i < 6; ++i)
        {
            const double step = std::clamp (a[(size_t) i][6] / a[(size_t) i][(size_t) i], -0.05, 0.05);
            x[(size_t) i] += step;
            biggest = std::max (biggest, std::abs (step));
        }
        if (biggest < 1.0e-13) break;
    }
    Rest r;
    r.vbe1 = x[0] - x[2];
    r.vbc1 = x[0] - x[1];
    r.vbe2 = x[4] - x[5];
    r.vbc2 = x[4] - (p.supply - p.rc2 * transistor (p, r.vbe2, x[4] - p.supply).ic);
    r.collector1 = x[1];
    r.emitter2 = x[5];
    return r;
}

/** The real circuit's answer to a sound too small to bend anything, at one frequency: volts out for one volt in.
    'wiper' is the share of the pot above ground. Not for the sound thread. */
inline std::complex<double> response (const Parts& p, double wiper, double hz)
{
    using cd = std::complex<double>;
    constexpr int n = numNodes + 1;
    std::array<std::array<cd, n + 1>, n> a {};
    const cd s (0.0, 2.0 * pi * hz);
    const auto at = [&a] (int row, int col) -> cd& { return a[(size_t) (row - 1)][(size_t) (col - 1)]; };
    const auto between = [&at] (int x, int y, cd g)
    {
        if (x > 0) at (x, x) += g;
        if (y > 0) at (y, y) += g;
        if (x > 0 && y > 0) { at (x, y) -= g; at (y, x) -= g; }
    };
    // A current g * (v(c1) - v(c2)) leaving node 'from' and arriving at node 'to'.
    const auto steered = [&at] (int from, int to, int c1, int c2, double g)
    {
        if (from > 0) { if (c1 > 0) at (from, c1) += g; if (c2 > 0) at (from, c2) -= g; }
        if (to > 0)   { if (c1 > 0) at (to, c1) -= g;   if (c2 > 0) at (to, c2) += g; }
    };
    const double w = std::clamp (wiper, 0.0, 1.0);
    between (nIn, nCin, 1.0 / p.rin);
    between (nCin, nBase1, s * p.cin);
    between (nBase1, nTank, 1.0 / p.rb);
    between (nColl1, 0, 1.0 / p.rc);
    between (nEmit1, 0, 1.0 / p.re);
    between (nColl1, nBias, 1.0 / p.r6);
    between (nBias, 0, 1.0 / p.r8);
    between (nBias, 0, s * p.cbias);
    between (nTank, nBias, 1.0 / p.rq);
    between (nTank, nCoil, 1.0 / (s * p.coil));
    between (nCoil, nBias, 1.0 / std::max (p.coilLoss, 1.0e-3));
    between (nTank, nEmit2, s * p.cf);
    between (nColl1, nOut, s * p.cout);
    between (nOut, 0, 1.0 / p.load);
    between (nOut, nWiper, 1.0 / std::max ((1.0 - w) * p.pot, 1.0e-3));
    between (nWiper, 0, 1.0 / std::max (w * p.pot, 1.0e-3));
    between (nWiper, nBase2, s * p.cwiper);
    between (nColl1, nBase2, 1.0 / p.r5);
    between (nEmit2, 0, 1.0 / p.re2);
    between (nColl2, 0, 1.0 / p.rc2);

    const Rest rest = restingPoint (p);
    const Junctions q1 = transistor (p, rest.vbe1, rest.vbc1), q2 = transistor (p, rest.vbe2, rest.vbc2);
    const auto fit = [&steered] (const Junctions& q, int b, int c, int e)
    {
        steered (b, e, b, e, q.dIbDe);  steered (b, e, b, c, q.dIbDc);      // the base current, base to emitter
        steered (c, e, b, e, q.dIcDe);  steered (c, e, b, c, q.dIcDc);      // the collector current, collector to emitter
    };
    fit (q1, nBase1, nColl1, nEmit1);
    fit (q2, nBase2, nColl2, nEmit2);

    at (nIn, n) += 1.0;
    at (n, nIn) += 1.0;
    a[(size_t) (n - 1)][(size_t) n] = 1.0;

    for (int col = 0; col < n; ++col)
    {
        int best = col;
        for (int r = col + 1; r < n; ++r)
            if (std::abs (a[(size_t) r][(size_t) col]) > std::abs (a[(size_t) best][(size_t) col])) best = r;
        std::swap (a[(size_t) best], a[(size_t) col]);
        const cd pivot = a[(size_t) col][(size_t) col];
        if (std::abs (pivot) < 1.0e-300) return {};
        for (int r = 0; r < n; ++r)
        {
            if (r == col) continue;
            const cd m = a[(size_t) r][(size_t) col] / pivot;
            for (int c = col; c <= n; ++c)
                a[(size_t) r][(size_t) c] -= m * a[(size_t) col][(size_t) c];
        }
    }
    cd out = a[(size_t) (nOut - 1)][(size_t) n] / a[(size_t) (nOut - 1)][(size_t) (nOut - 1)];
    if (p.bufferHz > 0.0)
        out *= s / (s + 2.0 * pi * p.bufferHz);
    return out;
}

/** Where the peak stands for a wiper position: its frequency, its height in dB, and its width as a Q (the frequency
    over the width 3 dB down). Not for the sound thread. */
struct Peak { double hz = 0.0, db = 0.0, q = 0.0; };

inline Peak peakAt (const Parts& p, double wiper)
{
    Peak best;
    best.db = -1.0e9;
    const auto db = [&] (double hz) { return 20.0 * std::log10 (std::max (std::abs (response (p, wiper, hz)), 1.0e-12)); };
    for (double hz = 120.0; hz < 8000.0; hz *= 1.01)
    {
        const double d = db (hz);
        if (d > best.db) { best.db = d; best.hz = hz; }
    }
    for (double step = 1.005; step > 1.00001; step = std::sqrt (step))
        for (double hz : { best.hz / step, best.hz * step })
        {
            const double d = db (hz);
            if (d > best.db) { best.db = d; best.hz = hz; }
        }
    double lo = best.hz, hi = best.hz;
    while (lo > 20.0 && db (lo) > best.db - 3.0103) lo /= 1.002;
    while (hi < 40000.0 && db (hi) > best.db - 3.0103) hi *= 1.002;
    best.q = best.hz / std::max (hi - lo, 1.0e-9);
    return best;
}

// ---------------------------------------------------------------------------------------------------------------

/** The circuit played one sample at a time. */
class Solver
{
public:
    static constexpr int numStates = 6;         // Cin, the bias capacitor, Cf, Cout, the wiper's capacitor, the coil
    static constexpr int numJunctions = 4;      // two a transistor
    static constexpr int numIn = numStates + 1 + numJunctions;          // what a sample starts from
    static constexpr int numOut = numStates + numJunctions + 1;         // what it must find
    static constexpr int numAll = numIn + 2;                            // with the pot's two halves

    /** The sample time and the parts. Message or sound thread; asks for no memory. Keeps what every capacitor and
        the coil hold, so a part's value can move while it plays. */
    void set (const Parts& parts, double seconds) noexcept
    {
        p = parts;
        rest = restingPoint (p);
        const Junctions q1 = transistor (p, rest.vbe1, rest.vbc1), q2 = transistor (p, rest.vbe2, rest.vbc2);
        restCurrent = { q1.ib, q1.ic, q2.ib, q2.ic };

        constexpr int n = numNodes + 1;                 // the node voltages and the input's current
        constexpr int cols = n + numAll;
        std::array<std::array<double, cols>, n> a {};
        const auto at = [&a] (int row, int col) -> double& { return a[(size_t) (row - 1)][(size_t) (col - 1)]; };
        const auto between = [&at] (int n1, int n2, double siemens)
        {
            if (n1 > 0) at (n1, n1) += siemens;
            if (n2 > 0) at (n2, n2) += siemens;
            if (n1 > 0 && n2 > 0) { at (n1, n2) -= siemens; at (n2, n1) -= siemens; }
        };
        // A current of one unit arriving at node 'to' from node 'from', in right-hand column 'col' (counted from 0).
        const auto feeds = [&a] (int from, int to, int col)
        {
            if (from > 0) a[(size_t) (from - 1)][(size_t) (n + col)] -= 1.0;
            if (to > 0)   a[(size_t) (to - 1)][(size_t) (n + col)] += 1.0;
        };

        between (nIn, nCin, 1.0 / p.rin);
        between (nBase1, nTank, 1.0 / p.rb);
        between (nColl1, 0, 1.0 / p.rc);
        between (nEmit1, 0, 1.0 / p.re);
        between (nColl1, nBias, 1.0 / p.r6);
        between (nBias, 0, 1.0 / p.r8);
        between (nTank, nBias, 1.0 / p.rq);
        between (nCoil, nBias, 1.0 / std::max (p.coilLoss, 1.0e-3));
        between (nOut, 0, 1.0 / p.load);
        between (nColl1, nBase2, 1.0 / p.r5);
        between (nEmit2, 0, 1.0 / p.re2);
        between (nColl2, 0, 1.0 / p.rc2);

        // The capacitors and the coil: a conductance each, and what each holds as a current source beside it.
        const std::array<double, numStates> newG { 2.0 * p.cin / seconds, 2.0 * p.cbias / seconds, 2.0 * p.cf / seconds,
                                                   2.0 * p.cout / seconds, 2.0 * p.cwiper / seconds, seconds / (2.0 * p.coil) };
        constexpr std::array<std::array<int, 2>, numStates> ends {{ { nCin, nBase1 }, { nBias, 0 }, { nTank, nEmit2 },
                                                                    { nColl1, nOut }, { nWiper, nBase2 }, { nTank, nCoil } }};
        for (int i = 0; i < numStates; ++i)
        {
            between (ends[(size_t) i][0], ends[(size_t) i][1], newG[(size_t) i]);
            feeds (ends[(size_t) i][1], ends[(size_t) i][0], i);
        }
        // The input: a perfect source.
        at (nIn, n) += 1.0;
        at (n, nIn) += 1.0;
        a[(size_t) (n - 1)][(size_t) (n + numStates)] = 1.0;
        // The transistors: base current from base to emitter, collector current from collector to emitter.
        constexpr int firstJ = numStates + 1;
        feeds (nBase1, nEmit1, firstJ);     feeds (nColl1, nEmit1, firstJ + 1);
        feeds (nBase2, nEmit2, firstJ + 2); feeds (nColl2, nEmit2, firstJ + 3);
        // The pot's two halves, as currents: top to wiper, wiper to ground.
        feeds (nOut, nWiper, numIn);        feeds (nWiper, 0, numIn + 1);

        for (int col = 0; col < n; ++col)
        {
            int best = col;
            for (int r = col + 1; r < n; ++r)
                if (std::abs (a[(size_t) r][(size_t) col]) > std::abs (a[(size_t) best][(size_t) col])) best = r;
            if (best != col) std::swap (a[(size_t) best], a[(size_t) col]);
            const double pivot = a[(size_t) col][(size_t) col];
            if (std::abs (pivot) < 1.0e-300) return;            // a loose end: keep the table of before
            const double inv = 1.0 / pivot;
            for (int c = col; c < cols; ++c) a[(size_t) col][(size_t) c] *= inv;
            for (int r = 0; r < n; ++r)
            {
                if (r == col) continue;
                const double factor = a[(size_t) r][(size_t) col];
                for (int c = col; c < cols; ++c) a[(size_t) r][(size_t) c] -= factor * a[(size_t) col][(size_t) c];
            }
        }

        const auto solved = [&a] (int node, int col) { return node > 0 ? a[(size_t) (node - 1)][(size_t) (n + col)] : 0.0; };
        const auto across = [&solved] (int n1, int n2, int col) { return solved (n1, col) - solved (n2, col); };
        for (int c = 0; c < numAll; ++c)
        {
            for (int i = 0; i < numStates; ++i)
                whole[(size_t) i][(size_t) c] = across (ends[(size_t) i][0], ends[(size_t) i][1], c);
            whole[numStates][(size_t) c]     = across (nBase1, nEmit1, c);
            whole[numStates + 1][(size_t) c] = across (nBase1, nColl1, c);
            whole[numStates + 2][(size_t) c] = across (nBase2, nEmit2, c);
            whole[numStates + 3][(size_t) c] = across (nBase2, nColl2, c);
            whole[numOut - 1][(size_t) c]    = solved (nOut, c);
            whole[numOut][(size_t) c]        = across (nOut, nWiper, c);
            whole[numOut + 1][(size_t) c]    = solved (nWiper, c);
        }

        // A part whose value moved: what it holds is put in the new terms, so its voltage and current carry on.
        if (ready)
            for (int i = 0; i < numStates; ++i)
                x[(size_t) i] += sign[(size_t) i] * (newG[(size_t) i] - g[(size_t) i]) * held[(size_t) i];
        g = newG;
        ready = true;
        wiperNow = -1.0;
        setWiper (wiperWanted);
    }

    /** The share of the pot above ground. Cheap: every sample while the pedal moves. */
    void setWiper (double wiper) noexcept
    {
        wiperWanted = std::clamp (wiper, 0.0, 1.0);
        if (same (wiperWanted, wiperNow) || ! ready)
            return;
        wiperNow = wiperWanted;
        // The two halves obey volts = ohms * amps. With them out of the equations, volts = (what the rest gives) + q * amps.
        const double r1 = (1.0 - wiperNow) * p.pot, r2 = wiperNow * p.pot;
        const double a = r1 - whole[numOut][numIn],     b = -whole[numOut][numIn + 1];
        const double c = -whole[numOut + 1][numIn],     d = r2 - whole[numOut + 1][numIn + 1];
        const double det = a * d - b * c;
        if (std::abs (det) < 1.0e-300)
            return;
        const double ia = d / det, ib = -b / det, ic = -c / det, id = a / det;
        for (int col = 0; col < numIn; ++col)
        {
            const double v1 = whole[numOut][(size_t) col], v2 = whole[numOut + 1][(size_t) col];
            const double j1 = ia * v1 + ib * v2, j2 = ic * v1 + id * v2;
            for (int row = 0; row < numOut; ++row)
                m[(size_t) row][(size_t) col] = whole[(size_t) row][(size_t) col] + whole[(size_t) row][numIn] * j1 + whole[(size_t) row][numIn + 1] * j2;
        }
    }

    void clear() noexcept
    {
        x = {};
        held = {};
        dv = {};
    }

    /** One sample: volts in (about the resting point), volts out. */
    double tick (double in) noexcept
    {
        constexpr int J = numStates, U = numStates, I = numStates + 1;
        // What the junctions would see with the transistors' currents at rest.
        std::array<double, numJunctions> base;
        for (int k = 0; k < numJunctions; ++k)
        {
            const auto& row = m[(size_t) (J + k)];
            double sum = row[U] * in;
            for (int i = 0; i < numStates; ++i) sum += row[(size_t) i] * x[(size_t) i];
            base[(size_t) k] = sum;
        }

        // Newton: junction voltages v (from rest) with v = base + K * (currents(v) - currents at rest).
        std::array<double, numJunctions> v = dv, di {};
        for (int it = 0; it < 24; ++it)
        {
            const Junctions q1 = transistor (p, rest.vbe1 + v[0], rest.vbc1 + v[1]);
            const Junctions q2 = transistor (p, rest.vbe2 + v[2], rest.vbc2 + v[3]);
            di = { q1.ib - restCurrent[0], q1.ic - restCurrent[1], q2.ib - restCurrent[2], q2.ic - restCurrent[3] };
            const double d[4][2] = { { q1.dIbDe, q1.dIbDc }, { q1.dIcDe, q1.dIcDc }, { q2.dIbDe, q2.dIbDc }, { q2.dIcDe, q2.dIcDc } };

            double a[4][5];
            for (int r = 0; r < 4; ++r)
            {
                const auto& row = m[(size_t) (J + r)];
                const double k0 = row[I], k1 = row[I + 1], k2 = row[I + 2], k3 = row[I + 3];
                a[r][0] = -(k0 * d[0][0] + k1 * d[1][0]);
                a[r][1] = -(k0 * d[0][1] + k1 * d[1][1]);
                a[r][2] = -(k2 * d[2][0] + k3 * d[3][0]);
                a[r][3] = -(k2 * d[2][1] + k3 * d[3][1]);
                a[r][r] += 1.0;
                a[r][4] = base[(size_t) r] + k0 * di[0] + k1 * di[1] + k2 * di[2] + k3 * di[3] - v[(size_t) r];
            }
            for (int col = 0; col < 4; ++col)
            {
                int best = col;
                for (int r = col + 1; r < 4; ++r)
                    if (std::abs (a[r][col]) > std::abs (a[best][col])) best = r;
                if (best != col)
                    for (int c = 0; c < 5; ++c) std::swap (a[best][c], a[col][c]);
                const double pivot = a[col][col];
                if (std::abs (pivot) < 1.0e-300) break;
                const double inv = 1.0 / pivot;
                for (int r = col + 1; r < 4; ++r)
                {
                    const double f = a[r][col] * inv;
                    for (int c = col + 1; c < 5; ++c) a[r][c] -= f * a[col][c];
                }
            }
            double step[4];
            for (int r = 3; r >= 0; --r)
            {
                double sum = a[r][4];
                for (int c = r + 1; c < 4; ++c) sum -= a[r][c] * step[c];
                step[r] = std::abs (a[r][r]) > 1.0e-300 ? sum / a[r][r] : 0.0;
            }
            // A junction that is opening is walked up, not jumped up: the curve is far too steep to jump along.
            double biggest = 0.0, scale = 1.0;
            for (int r = 0; r < 4; ++r)
                if (! (std::abs (step[r]) < 1.0e30)) step[r] = 0.0;
            const double now[4] = { rest.vbe1 + v[0], rest.vbc1 + v[1], rest.vbe2 + v[2], rest.vbc2 + v[3] };
            for (int r = 0; r < 4; ++r)
            {
                const double most = now[r] + step[r] > 0.3 ? 0.06 : 4.0;
                if (std::abs (step[r]) > most) scale = std::min (scale, most / std::abs (step[r]));
            }
            for (int r = 0; r < 4; ++r)
            {
                step[r] *= scale;
                v[(size_t) r] += step[r];
                biggest = std::max (biggest, std::abs (step[r]));
                // The currents at the new voltages, to the first order: all a small last step needs.
                di[0] += r < 2 ? d[0][r] * step[r] : 0.0;
                di[1] += r < 2 ? d[1][r] * step[r] : 0.0;
                di[2] += r >= 2 ? d[2][r - 2] * step[r] : 0.0;
                di[3] += r >= 2 ? d[3][r - 2] * step[r] : 0.0;
            }
            if (biggest < 1.0e-6)
                break;
        }
        dv = v;

        // With the currents known, every capacitor's and the coil's voltage, and the output.
        const auto whole_ = [&] (int rowIndex)
        {
            const auto& row = m[(size_t) rowIndex];
            double sum = row[U] * in;
            for (int i = 0; i < numStates; ++i) sum += row[(size_t) i] * x[(size_t) i];
            for (int k = 0; k < numJunctions; ++k) sum += row[(size_t) (I + k)] * di[(size_t) k];
            return sum;
        };
        const double out = whole_ (numOut - 1);
        std::array<double, numStates> vx;
        for (int i = 0; i < numStates; ++i) vx[(size_t) i] = whole_ (i);
        for (int i = 0; i < numStates; ++i)
        {
            held[(size_t) i] = vx[(size_t) i];
            x[(size_t) i] = sign[(size_t) i] * (2.0 * g[(size_t) i] * vx[(size_t) i] - x[(size_t) i]);
        }
        return out;
    }

    /** Lets what is too small to hear fall to nothing (once a block is plenty). */
    void settle() noexcept
    {
        bool quiet = true;
        for (int i = 0; i < numStates; ++i)
            if (std::abs (held[(size_t) i]) > 1.0e-18) quiet = false;
        if (quiet) clear();
    }

    const Rest& resting() const noexcept    { return rest; }

private:
    Parts p;
    Rest rest;
    std::array<double, numJunctions> restCurrent {}, dv {};
    std::array<std::array<double, numAll>, numOut + 2> whole {};      // with the pot's halves as two more unknown currents
    std::array<std::array<double, numIn>, numOut> m {};               // with the pot where it is now
    std::array<double, numStates> x {}, held {}, g {};
    static constexpr std::array<double, numStates> sign { 1.0, 1.0, 1.0, 1.0, 1.0, -1.0 };     // a capacitor, or the coil
    double wiperNow = -1.0, wiperWanted = 1.0;
    bool ready = false;
};

} // namespace gigrig::fx::circuitwah
