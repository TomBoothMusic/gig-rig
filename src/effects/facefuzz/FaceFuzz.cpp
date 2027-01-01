#include "FaceFuzz.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace gigrig::fx
{

namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr int N = 8, S = 3, P = 4;

    // The circuit's points (the mirror image: supply positive). Ground is -1.
    enum Node { pickup = 0, base1, collector1, collector2, tap, potTop, emitter2, wiper };
    // What remembers: the three capacitors.
    enum State { sC1 = 0, sC2, sC3 };

    inline double knob (float v) noexcept   { return std::clamp ((double) v / 10.0, 0.0, 1.0); }

    // e to the x, as exact as the C library's (to about one part in 10^14) and several times quicker: x is cut into
    // a whole number of 32nds of a doubling, looked up, and a short series for what is left over. Past x = 12 (far
    // more current than the battery can give) it carries on as a straight line, so nothing here can overflow
    // whatever is put in; below -40 it is nothing.
    struct ExpTable
    {
        std::array<double, 32> part {};
        ExpTable()  { for (int j = 0; j < 32; ++j) part[(size_t) j] = std::exp2 ((double) j / 32.0); }
    };
    const ExpTable expTable;

    inline void expSafe (double x, double& e, double& de) noexcept
    {
        if (x > 12.0)       { const double top = 162754.79141900392; e = top * (1.0 + (x - 12.0)); de = top; return; }
        if (! (x > -40.0))  { e = 0.0; de = 0.0; return; }
        constexpr double perStep = 46.166241308446828, step = 0.021660849392498291;    // 32 / ln 2 and ln 2 / 32
        const double scaled = x * perStep;
        const int n = (int) (scaled + (scaled >= 0.0 ? 0.5 : -0.5));
        const double r = x - (double) n * step;
        const double series = 1.0 + r * (1.0 + r * (0.5 + r * (1.0 / 6.0 + r * (1.0 / 24.0 + r * (1.0 / 120.0)))));
        const std::uint64_t bits = (std::uint64_t) (1023 + (n >> 5)) << 52;
        double twoTo;
        std::memcpy (&twoTo, &bits, sizeof (twoTo));
        e = twoTo * expTable.part[(size_t) (n & 31)] * series;
        de = e;
    }

    // One germanium transistor (Ebers-Moll, transport form): base and collector current from the two junction
    // voltages, and how each moves with each.
    struct Transistor
    {
        double ib, ic, ibBe, ibBc, icBe, icBc;

        inline void at (double vbe, double vbc, double betaForward) noexcept
        {
            constexpr double kf = 1.0 / (FaceFuzz::nForward * FaceFuzz::thermal), kr = 1.0 / (FaceFuzz::nReverse * FaceFuzz::thermal);
            constexpr double is = FaceFuzz::satCurrent, back = 1.0 / FaceFuzz::betaReverse;
            double ef, def, er, der;
            expSafe (vbe * kf, ef, def);
            expSafe (vbc * kr, er, der);
            const double forward = is * (ef - 1.0), reverse = is * (er - 1.0);
            const double dForward = is * kf * def, dReverse = is * kr * der;
            const double fwd = 1.0 / betaForward;
            ib = forward * fwd + reverse * back;
            ic = forward - reverse * (1.0 + back);
            ibBe = dForward * fwd;
            ibBc = dReverse * back;
            icBe = dForward;
            icBc = -dReverse * (1.0 + back);
        }
    };

    // A junction's voltage is never let jump far up its curve in one step of Newton's method (the circuit
    // simulators' rule): past the knee a step is taken along the logarithm instead.
    inline double limited (double now, double before, double vt) noexcept
    {
        constexpr double knee = 0.2;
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

    // The linear circuit worked down to what a sample needs.
    struct Reduced
    {
        using Row = std::array<double, P>;
        std::array<Row, P> portFromState {}, portFromCurrent {};
        Row portFromIn {}, portFromSupply {};
        std::array<Row, S> stateFromState {}, stateFromCurrent {};
        std::array<double, S> stateFromIn {}, stateFromSupply {};
        Row outFromState {}, outFromCurrent {};
        double outFromIn = 0.0, outFromSupply = 0.0;
        std::array<std::array<double, N>, N> inverse {};      // every point's voltage for a current into each point
    };

    struct Wiring
    {
        // Each state's two ends, each junction's two ends, where each transistor current leaves and enters.
        static constexpr int stateA[S] = { pickup, wiper, tap };
        static constexpr int stateB[S] = { base1, -1, potTop };
        static constexpr int portA[P] = { base1, base1, collector1, collector1 };
        static constexpr int portB[P] = { -1, collector1, emitter2, collector2 };
    };

    // Into point 'node' for one amp of each of: Q1's base current, Q1's collector current, Q2's base, Q2's collector.
    inline double currentInto (int node, int which) noexcept
    {
        switch (which)
        {
            case 0:  return node == base1 ? -1.0 : 0.0;
            case 1:  return node == collector1 ? -1.0 : 0.0;
            case 2:  return node == collector1 ? -1.0 : node == emitter2 ? 1.0 : 0.0;
            default: return node == collector2 ? -1.0 : node == emitter2 ? 1.0 : 0.0;
        }
    }

    template <typename T, typename Stamp>
    void resistors (double fuzz, Stamp&& between)
    {
        (void) sizeof (T);
        between (pickup, -1, 1.0 / FaceFuzz::pickupOhms);
        between (collector1, -1, 1.0 / FaceFuzz::r1);
        between (collector2, tap, 1.0 / FaceFuzz::r3);
        between (tap, -1, 1.0 / FaceFuzz::r2);
        between (potTop, -1, 1.0 / FaceFuzz::volumePot);
        between (emitter2, wiper, 1.0 / std::max ((1.0 - fuzz) * FaceFuzz::fuzzPot, 1.0));
        between (wiper, -1, 1.0 / std::max (fuzz * FaceFuzz::fuzzPot, 1.0));
        between (emitter2, base1, 1.0 / FaceFuzz::r4);
    }

    // 'conduct' is what each capacitor is for one sample (2C/T; for the circuit at rest it is nothing).
    bool reduce (Reduced& r, double fuzz, const std::array<double, S>& conduct) noexcept
    {
        std::array<std::array<double, 2 * N>, N> m {};
        const auto between = [&m] (int a, int b, double y)
        {
            if (a >= 0) m[(size_t) a][(size_t) a] += y;
            if (b >= 0) m[(size_t) b][(size_t) b] += y;
            if (a >= 0 && b >= 0) { m[(size_t) a][(size_t) b] -= y; m[(size_t) b][(size_t) a] -= y; }
        };
        resistors<double> (fuzz, between);
        for (int s = 0; s < S; ++s)
            between (Wiring::stateA[s], Wiring::stateB[s], conduct[(size_t) s]);
        for (int i = 0; i < N; ++i)
            m[(size_t) i][(size_t) (N + i)] = 1.0;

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
                if (row == col) continue;
                for (int c = col; c < 2 * N; ++c) m[(size_t) row][(size_t) c] -= f * m[(size_t) col][(size_t) c];
            }
        }
        for (int i = 0; i < N; ++i)
            for (int j = 0; j < N; ++j)
                r.inverse[(size_t) i][(size_t) j] = m[(size_t) i][(size_t) (N + j)];

        // The voltage between two points for one amp into point 'into'.
        const auto volts = [&r] (int a, int b, int into)
        {
            return (a >= 0 ? r.inverse[(size_t) a][(size_t) into] : 0.0) - (b >= 0 ? r.inverse[(size_t) b][(size_t) into] : 0.0);
        };
        // ... for one amp of what a state holds (in at its first end, out at its second), of a transistor current,
        // for a volt from the guitar and for the supply.
        const auto fromState = [&volts] (int a, int b, int s)
        {
            return (Wiring::stateA[s] >= 0 ? volts (a, b, Wiring::stateA[s]) : 0.0) - (Wiring::stateB[s] >= 0 ? volts (a, b, Wiring::stateB[s]) : 0.0);
        };
        const auto fromCurrent = [&volts] (int a, int b, int k)
        {
            double sum = 0.0;
            for (int node = 0; node < N; ++node)
            {
                const double share = currentInto (node, k);
                sum += share * volts (a, b, node);
            }
            return sum;
        };
        const auto fromIn = [&volts] (int a, int b)     { return volts (a, b, pickup) / FaceFuzz::pickupOhms; };
        const auto fromSupply = [&volts] (int a, int b) { return FaceFuzz::supply * (volts (a, b, collector1) / FaceFuzz::r1 + volts (a, b, tap) / FaceFuzz::r2); };

        for (int k = 0; k < P; ++k)
        {
            const int a = Wiring::portA[k], b = Wiring::portB[k];
            for (int s = 0; s < S; ++s) r.portFromState[(size_t) k][(size_t) s] = fromState (a, b, s);
            for (int j = 0; j < P; ++j) r.portFromCurrent[(size_t) k][(size_t) j] = fromCurrent (a, b, j);
            r.portFromIn[(size_t) k] = fromIn (a, b);
            r.portFromSupply[(size_t) k] = fromSupply (a, b);
        }
        for (int i = 0; i < S; ++i)
        {
            const int a = Wiring::stateA[i], b = Wiring::stateB[i];
            for (int s = 0; s < S; ++s) r.stateFromState[(size_t) i][(size_t) s] = fromState (a, b, s);
            for (int j = 0; j < P; ++j) r.stateFromCurrent[(size_t) i][(size_t) j] = fromCurrent (a, b, j);
            r.stateFromIn[(size_t) i] = fromIn (a, b);
            r.stateFromSupply[(size_t) i] = fromSupply (a, b);
        }
        for (int s = 0; s < S; ++s) r.outFromState[(size_t) s] = fromState (potTop, -1, s);
        for (int j = 0; j < P; ++j) r.outFromCurrent[(size_t) j] = fromCurrent (potTop, -1, j);
        r.outFromIn = fromIn (potTop, -1);
        r.outFromSupply = fromSupply (potTop, -1);
        return true;
    }

    // The four junction voltages that satisfy both the transistors and the rest of the circuit: v = p + K i(v).
    // 'v' comes in as the last answer and goes out as this one; 'i' goes out as the four transistor currents.
    // Returns how many steps it took.
    inline int solveJunctions (const std::array<double, P>& p, const std::array<std::array<double, P>, P>& k,
                               std::array<double, P>& v, std::array<double, P>& i) noexcept
    {
        constexpr double vtF = FaceFuzz::nForward * FaceFuzz::thermal, vtR = FaceFuzz::nReverse * FaceFuzz::thermal;
        constexpr double closeEnough = 2.0e-5;
        Transistor q1, q2;
        int steps = 0;
        for (; steps < 60; ++steps)
        {
            q1.at (v[0], v[1], FaceFuzz::beta1);
            q2.at (v[2], v[3], FaceFuzz::beta2);
            i = { q1.ib, q1.ic, q2.ib, q2.ic };
            // d(current j) / d(voltage m): a transistor's currents answer only its own two junctions.
            const double d[P][P] = { { q1.ibBe, q1.ibBc, 0.0, 0.0 }, { q1.icBe, q1.icBc, 0.0, 0.0 },
                                     { 0.0, 0.0, q2.ibBe, q2.ibBc }, { 0.0, 0.0, q2.icBe, q2.icBc } };
            double a[P][P + 1];
            for (int r = 0; r < P; ++r)
            {
                const auto& kr = k[(size_t) r];
                a[r][P] = v[(size_t) r] - p[(size_t) r] - (kr[0] * i[0] + kr[1] * i[1] + kr[2] * i[2] + kr[3] * i[3]);
                a[r][0] = -(kr[0] * d[0][0] + kr[1] * d[1][0]);
                a[r][1] = -(kr[0] * d[0][1] + kr[1] * d[1][1]);
                a[r][2] = -(kr[2] * d[2][2] + kr[3] * d[3][2]);
                a[r][3] = -(kr[2] * d[2][3] + kr[3] * d[3][3]);
                a[r][r] += 1.0;
            }
            double inv[P];
            for (int col = 0; col < P; ++col)
            {
                int best = col;
                for (int r = col + 1; r < P; ++r)
                    if (std::abs (a[r][col]) > std::abs (a[best][col])) best = r;
                if (best != col)
                    for (int c = col; c <= P; ++c) std::swap (a[best][c], a[col][c]);
                const double pivot = a[col][col];
                if (std::abs (pivot) < 1.0e-300) return steps;
                inv[col] = 1.0 / pivot;
                for (int r = col + 1; r < P; ++r)
                {
                    const double f = a[r][col] * inv[col];
                    for (int c = col + 1; c <= P; ++c) a[r][c] -= f * a[col][c];
                }
            }
            double dv[P];
            for (int r = P - 1; r >= 0; --r)
            {
                double sum = a[r][P];
                for (int c = r + 1; c < P; ++c) sum -= a[r][c] * dv[c];
                dv[r] = sum * inv[r];
            }
            double moved = 0.0;
            for (int r = 0; r < P; ++r)
            {
                const double before = v[(size_t) r];
                const double vt = (r & 1) ? vtR : vtF;
                double now = limited (before - dv[r], before, vt);
                // Coming DOWN a conducting junction's curve, a plain step of Newton's method gets no more than about
                // one vt nearer each time (the curve is steepest above the answer), and a junction left high by the
                // last sample crept down for ten steps and more on a broadband sound. The step is taken in the current
                // instead: the current the step asks for, and the voltage that carries it (review, 1 Jan 2027). Near
                // the answer the two are the same step.
                if (before > 0.0 && dv[r] > 0.0 && dv[r] < 0.999999 * vt)
                    now = before + vt * std::log1p (-dv[r] / vt);
                dv[r] = now - before;
                moved = std::max (moved, std::abs (dv[r]));
                v[(size_t) r] = now;
            }
            // Newton's method squares its error at every step near the answer: after a step this small the next
            // would be under a hundred-millionth of a volt. The currents are then carried over that last small step
            // along their slopes (what is left out is under a millionth of a millionth of them).
            if (! (moved > closeEnough))
            {
                i[0] += d[0][0] * dv[0] + d[0][1] * dv[1];
                i[1] += d[1][0] * dv[0] + d[1][1] * dv[1];
                i[2] += d[2][2] * dv[2] + d[2][3] * dv[3];
                i[3] += d[3][2] * dv[2] + d[3][3] * dv[3];
                return steps + 1;
            }
        }
        q1.at (v[0], v[1], FaceFuzz::beta1);
        q2.at (v[2], v[3], FaceFuzz::beta2);
        i = { q1.ib, q1.ic, q2.ib, q2.ic };
        return steps;
    }

    // Where the circuit rests: the capacitors pass nothing.
    struct AtRest
    {
        std::array<double, P> ports {}, currents {};
        double base = 0.0, collector1v = 0.0, collector2v = 0.0, emitter = 0.0, tapv = 0.0;
    };

    AtRest findRest (double fuzz = 0.5)
    {
        Reduced r;
        reduce (r, fuzz, { 0.0, 0.0, 0.0 });
        AtRest rest;
        rest.ports = { 0.1, -0.4, 0.1, -3.0 };
        // Walks the supply up from nothing, so that Newton's method always starts close to its answer.
        for (int step = 1; step <= 20; ++step)
        {
            std::array<double, P> p;
            for (int k = 0; k < P; ++k) p[(size_t) k] = r.portFromSupply[(size_t) k] * step / 20.0;
            for (int again = 0; again < 20; ++again)
                if (solveJunctions (p, r.portFromCurrent, rest.ports, rest.currents) < 60) break;
        }
        const auto at = [&] (int node)
        {
            double v = FaceFuzz::supply * (r.inverse[(size_t) node][collector1] / FaceFuzz::r1 + r.inverse[(size_t) node][tap] / FaceFuzz::r2);
            for (int k = 0; k < P; ++k)
                for (int n = 0; n < N; ++n)
                    v += r.inverse[(size_t) node][(size_t) n] * currentInto (n, k) * rest.currents[(size_t) k];
            return v;
        };
        rest.base = at (base1);
        rest.collector1v = at (collector1);
        rest.collector2v = at (collector2);
        rest.emitter = at (emitter2);
        rest.tapv = at (tap);
        return rest;
    }

    // The whole circuit for a sound too small to bend, at one frequency: every point's voltage for one amp into
    // point 'into'. The transistors are their slopes at rest.
    std::array<std::complex<double>, N> smallSignal (double hz, double fuzz, int into)
    {
        using cd = std::complex<double>;
        const AtRest rest = findRest (fuzz);
        Transistor q1, q2;
        q1.at (rest.ports[0], rest.ports[1], FaceFuzz::beta1);
        q2.at (rest.ports[2], rest.ports[3], FaceFuzz::beta2);
        const double d[P][P] = { { q1.ibBe, q1.ibBc, 0.0, 0.0 }, { q1.icBe, q1.icBc, 0.0, 0.0 },
                                 { 0.0, 0.0, q2.ibBe, q2.ibBc }, { 0.0, 0.0, q2.icBe, q2.icBc } };

        std::array<std::array<cd, N + 1>, N> a {};
        const auto between = [&a] (int x, int y, cd g)
        {
            if (x >= 0) a[(size_t) x][(size_t) x] += g;
            if (y >= 0) a[(size_t) y][(size_t) y] += g;
            if (x >= 0 && y >= 0) { a[(size_t) x][(size_t) y] -= g; a[(size_t) y][(size_t) x] -= g; }
        };
        resistors<cd> (fuzz, [&between] (int x, int y, double g) { between (x, y, cd (g, 0.0)); });
        const cd jw (0.0, 2.0 * pi * hz);
        between (Wiring::stateA[sC1], Wiring::stateB[sC1], jw * FaceFuzz::c1);
        between (Wiring::stateA[sC2], Wiring::stateB[sC2], jw * FaceFuzz::c2);
        between (Wiring::stateA[sC3], Wiring::stateB[sC3], jw * FaceFuzz::c3);
        // The transistors: current j into each point, for each junction voltage m.
        for (int node = 0; node < N; ++node)
            for (int j = 0; j < P; ++j)
            {
                const double share = currentInto (node, j);
                if (! (std::abs (share) > 0.0)) continue;
                for (int mth = 0; mth < P; ++mth)
                {
                    if (Wiring::portA[mth] >= 0) a[(size_t) node][(size_t) Wiring::portA[mth]] -= share * d[j][mth];
                    if (Wiring::portB[mth] >= 0) a[(size_t) node][(size_t) Wiring::portB[mth]] += share * d[j][mth];
                }
            }
        a[(size_t) into][N] = 1.0;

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
        std::array<cd, N> v;
        for (int i = 0; i < N; ++i) v[(size_t) i] = a[(size_t) i][N] / a[(size_t) i][(size_t) i];
        return v;
    }
}

FaceFuzz::FaceFuzz()
{
    // Where they start: Fuzz full up, as most players leave it (the guitar's own volume is this pedal's gain knob),
    // and Volume where a guitar at the level of Tom's takes comes out about as loud as it went in.
    pFuzz   = addParam ("fuzz",   "Fuzz",   "", 0.0f, 10.0f, 10.0f);
    pVolume = addParam ("volume", "Volume", "", 0.0f, 10.0f, 6.0f);
}

double FaceFuzz::volumeTaper (double k) noexcept
{
    // A logarithmic pot: a tenth of its track at half way.
    constexpr double a = 4.3944;
    return (std::exp (a * std::clamp (k, 0.0, 1.0)) - 1.0) / (std::exp (a) - 1.0);
}

double FaceFuzz::fuzzTaper (double k) noexcept
{
    // OURS (the pedal's is a plain pot, on which nearly all the change sits in the last tenth of the turn): the
    // stage's gain is very nearly one over (a little + the track left above the wiper), so the wiper is put where
    // that sum is fuzzSpread to the power of the turn still to go. The gain then rises by the same number of dB for
    // every number on the knob. The ends are the pot's own ends, exactly.
    const double toGo = 1.0 - std::clamp (k, 0.0, 1.0);
    return 1.0 - (std::pow (fuzzSpread, toGo) - 1.0) / (fuzzSpread - 1.0);
}

void FaceFuzz::onPrepare (double rate, int maxBlock)
{
    os.prepare (rate, maxBlock);
    const double inner = rate * os.getFactor();
    g = { 2.0 * c1 * inner, 2.0 * c2 * inner, 2.0 * c3 * inner };
    const AtRest mid = findRest (0.5), end = findRest (1.0);
    restMid = { mid.ports, mid.base, mid.emitter, mid.tapv };
    restEnd = { end.ports, end.base, end.emitter, end.tapv };
    update();
    onReset();
}

void FaceFuzz::onReset() noexcept
{
    os.clear();
    // Every capacitor as it sits with no sound, so that a start is silent: C1 holds Q1's base voltage, C2 the
    // wiper's share of Q2's emitter voltage, C3 the output tap's.
    const double f = fuzzTaper (knob (value (pFuzz)));
    const double top = std::max ((1.0 - f) * fuzzPot, 1.0), bottom = std::max (f * fuzzPot, 1.0);
    // The resting point for the pot's whole track as it is now (it was always the 1k one: a small thump at either end
    // of the knob, Fuzz 10 where it starts among them; review, 1 Jan 2027).
    const double share = std::clamp (top + bottom - fuzzPot, 0.0, 1.0);
    const auto mix = [share] (double a, double b) { return a + share * (b - a); };
    Row resting;
    for (int k = 0; k < ports; ++k) resting[(size_t) k] = mix (restMid.ports[(size_t) k], restEnd.ports[(size_t) k]);
    Held h;
    h.z = { g[sC1] * -mix (restMid.base, restEnd.base), g[sC2] * mix (restMid.emitter, restEnd.emitter) * bottom / (top + bottom),
            g[sC3] * mix (restMid.tap, restEnd.tap) };
    h.v = resting;
    h.before = resting;
    held = { h, h };
    solves = 0;
    stepsTaken = 0;
}

void FaceFuzz::update()
{
    Reduced r;
    if (! reduce (r, fuzzTaper (knob (value (pFuzz))), g))
        return;
    portFromState = r.portFromState;        portFromCurrent = r.portFromCurrent;
    portFromIn = r.portFromIn;              portFromSupply = r.portFromSupply;
    stateFromState = r.stateFromState;      stateFromCurrent = r.stateFromCurrent;
    stateFromIn = r.stateFromIn;            stateFromSupply = r.stateFromSupply;
    outFromState = r.outFromState;          outFromCurrent = r.outFromCurrent;
    outFromIn = r.outFromIn;                outFromSupply = r.outFromSupply;
    volume = volumeTaper (knob (value (pVolume)));
}

void FaceFuzz::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
        update();

    const int channels = std::min (numCh, 2);
    for (int c = 0; c < channels; ++c)
    {
        float* x = ch[c];
        float* u = os.up (x, n, c);
        const int m = n * os.getFactor();
        Held& h = held[(size_t) c];
        const double scale = -0.5 * volume;

        for (int s = 0; s < m; ++s)
        {
            const double vin = -2.0 * u[s];                             // the mirror image; 0.5 of full scale = 1 V
            const auto& z = h.z;

            Row p;
            for (int k = 0; k < ports; ++k)
            {
                const auto& row = portFromState[(size_t) k];
                p[(size_t) k] = portFromIn[(size_t) k] * vin + portFromSupply[(size_t) k] + row[0] * z[0] + row[1] * z[1] + row[2] * z[2];
            }
            // Starts Newton's method where the junctions are heading (a straight line through the last two answers):
            // on all but the corners of the wave one step is then enough. A junction is never guessed more than 10 mV
            // further into conduction than it was: on a broadband sound the line pointed volts past it, and Newton's
            // method then crept back down the junction's curve a step at a time (review, 1 Jan 2027).
            Row i;
            const Row last = h.v;
            for (int k = 0; k < ports; ++k)
                h.v[(size_t) k] = std::min (std::clamp (2.0 * last[(size_t) k] - h.before[(size_t) k], -2.0 * supply, 1.0),
                                            std::max (last[(size_t) k], 0.0) + 0.01);
            h.before = last;
            stepsTaken += solveJunctions (p, portFromCurrent, h.v, i);
            ++solves;

            const double out = outFromIn * vin + outFromSupply
                               + outFromState[0] * z[0] + outFromState[1] * z[1] + outFromState[2] * z[2]
                               + outFromCurrent[0] * i[0] + outFromCurrent[1] * i[1] + outFromCurrent[2] * i[2] + outFromCurrent[3] * i[3];

            std::array<double, states> next;
            for (int j = 0; j < states; ++j)
            {
                const auto& a = stateFromState[(size_t) j];
                const auto& b = stateFromCurrent[(size_t) j];
                const double v = stateFromIn[(size_t) j] * vin + stateFromSupply[(size_t) j]
                                 + a[0] * z[0] + a[1] * z[1] + a[2] * z[2]
                                 + b[0] * i[0] + b[1] * i[1] + b[2] * i[2] + b[3] * i[3];
                next[(size_t) j] = 2.0 * g[(size_t) j] * v - z[(size_t) j];
            }
            h.z = next;
            u[s] = (float) (scale * out);
        }

        os.down (x, n, c);
    }

    for (int c = channels; c < numCh; ++c)
        std::copy (ch[0], ch[0] + n, ch[c]);
}

// ---------------------------------------------------------------------------------------------------------------

FaceFuzz::Rest FaceFuzz::restingVolts()
{
    const AtRest r = findRest();
    return { -r.base, -r.collector1v, -r.collector2v, -r.emitter };
}

std::complex<double> FaceFuzz::analogResponse (double hz, double fuzz, double volume)
{
    // A volt from the guitar is 1 / pickupOhms amps into the pedal's input socket.
    return smallSignal (hz, fuzz, pickup)[potTop] / pickupOhms * volumeTaper (volume);
}

std::complex<double> FaceFuzz::socketResponse (double hz, double fuzz, double volume)
{
    const auto v = smallSignal (hz, fuzz, pickup);
    return v[potTop] / v[pickup] * volumeTaper (volume);
}

double FaceFuzz::inputOhms (double hz, double fuzz)
{
    // What an amp pushed in at the socket raises there, with the guitar taken away: the guitar's resistance goes
    // to ground from that point, so it is taken off the answer again.
    using cd = std::complex<double>;
    const cd withGuitar = smallSignal (hz, fuzz, pickup)[pickup];
    return std::abs (1.0 / (1.0 / withGuitar - 1.0 / pickupOhms));
}

} // namespace gigrig::fx
