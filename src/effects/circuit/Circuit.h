#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace gigrig::fx::circuit
{

/** A small linear circuit, worked out from its parts (28 Dec 2026, for the passive program equaliser and the console
    channel equaliser; docs/effects.md, "The two studio equalisers").

    The old equalisers are networks of resistors, capacitors and coils round a pot, and their curves interact in ways
    no row of ordinary digital filters copies: a boost and a cut set together, a bell that narrows as it is turned up.
    So these effects do not imitate the curves. They describe the circuit itself, part by part with the values from
    the service manuals, and this class plays it.

    How: every node's voltage is an unknown. A capacitor or a coil is replaced, one sample at a time, by a resistor
    with a current source beside it (the trapezoid rule), which leaves a set of plain equations to solve. They are
    solved once whenever a part's value changes (finish()), down to a small table; a sample is then one row of
    multiplications for each capacitor and coil (tick()). There is no delay through it.

    Threads: begin / the parts / finish and tick are for the sound thread and ask for no memory. response() is the
    circuit's true answer at one frequency, for the checks and for working out a knob's law: any thread but the
    sound thread. */

constexpr int maxUnknowns = 20;     // nodes, and one more for each amplifier and for the input
constexpr int maxStates = 8;        // capacitors and coils
constexpr int maxParts = 40;

/** What a capacitor or a coil must be multiplied by so that, played one sample at a time, it does at 'hz' exactly
    what the real part does there. The trapezoid rule squeezes the top of the spectrum toward half the sample rate:
    without this a 16 kHz bell at 48 kHz would land near 13 kHz. Each part is corrected at the frequency where its
    work is done. */
inline double warp (double hz, double rate) noexcept
{
    const double x = 3.14159265358979323846 * std::min (hz, 0.45 * rate) / rate;
    return x < 1.0e-6 ? 1.0 : x / std::tan (x);
}

/** The same for a coil and a capacitor that ring together (a bell). Squeezing the spectrum also narrows a bell, so
    the pair is corrected twice over: the two factors together put the bell on its frequency, and their ratio gives it
    back its width. (With x = pi * hz / rate: the coil by cos(x) squared, the capacitor by x squared over sin(x)
    squared.) The bell's height is the resistance left at resonance, which neither touches. */
inline double warpCoil (double hz, double rate) noexcept
{
    const double c = std::cos (3.14159265358979323846 * std::min (hz, 0.45 * rate) / rate);
    return c * c;
}

inline double warpCap (double hz, double rate) noexcept
{
    const double x = 3.14159265358979323846 * std::min (hz, 0.45 * rate) / rate;
    const double s = std::sin (x);
    return x < 1.0e-6 ? 1.0 : x * x / (s * s);
}

class Net
{
public:
    /** Starts a new description. Node 0 is ground, the others 1 to 'nodes'. */
    void begin (int nodes) noexcept
    {
        numNodes = nodes;
        numParts = 0;
        inNode = outNode = 0;
    }

    void resistor (int a, int b, double ohms) noexcept           { add (Kind::resistor, a, b, 0, std::max (ohms, 1.0e-3), 1.0); }
    /** 'k' is warp() for the frequency where this part does its work (1 = none). */
    void capacitor (int a, int b, double farads, double k = 1.0) noexcept   { add (Kind::capacitor, a, b, 0, farads, k); }
    void coil (int a, int b, double henries, double k = 1.0) noexcept       { add (Kind::coil, a, b, 0, henries, k); }
    /** A perfect amplifier: its output does whatever holds its two inputs at the same voltage. */
    void amp (int plus, int minus, int out) noexcept             { add (Kind::amp, plus, minus, out, 0.0, 1.0); }
    /** Where the signal goes in (a perfect source) and where it is taken out. */
    void input (int node) noexcept                               { inNode = node; }
    void output (int node) noexcept                              { outNode = node; }

    /** Works the description down to the table tick() uses. 'seconds' is one sample. Parts must come in the same
        order every time: what each capacitor and coil holds is carried over, by its place in the list, in such a
        way that neither a voltage nor a current jumps when a value moves. */
    void finish (double seconds) noexcept
    {
        int states = 0, extras = 1;                     // one extra unknown for the input's current
        for (int i = 0; i < numParts; ++i)
        {
            if (parts[(size_t) i].kind == Kind::capacitor || parts[(size_t) i].kind == Kind::coil) ++states;
            if (parts[(size_t) i].kind == Kind::amp) ++extras;
        }
        const int n = numNodes + extras;
        if (n > maxUnknowns || states > maxStates)
            return;

        const int cols = n + states + 1;                // the equations, then one column for each state and the input
        for (int r = 0; r < n; ++r)
            for (int c = 0; c < cols; ++c)
                m[(size_t) r][(size_t) c] = 0.0;

        const auto at = [this] (int row, int col) -> double& { return m[(size_t) (row - 1)][(size_t) (col - 1)]; };
        const auto between = [&at] (int a, int b, double g)
        {
            if (a > 0) at (a, a) += g;
            if (b > 0) at (b, b) += g;
            if (a > 0 && b > 0) { at (a, b) -= g; at (b, a) -= g; }
        };

        int s = 0, extra = numNodes + 1;
        std::array<double, maxStates> newG {};
        for (int i = 0; i < numParts; ++i)
        {
            const Part& p = parts[(size_t) i];
            switch (p.kind)
            {
                case Kind::resistor:
                    between (p.a, p.b, 1.0 / p.value);
                    break;
                case Kind::capacitor:
                case Kind::coil:
                {
                    const bool cap = p.kind == Kind::capacitor;
                    const double g = cap ? 2.0 * p.value * p.k / seconds : seconds / (2.0 * p.value * p.k);
                    between (p.a, p.b, g);
                    if (p.a > 0) m[(size_t) (p.a - 1)][(size_t) (n + s)] += 1.0;
                    if (p.b > 0) m[(size_t) (p.b - 1)][(size_t) (n + s)] -= 1.0;
                    newG[(size_t) s] = g;
                    sign[(size_t) s] = cap ? 1.0 : -1.0;
                    nodeA[(size_t) s] = p.a;
                    nodeB[(size_t) s] = p.b;
                    ++s;
                    break;
                }
                case Kind::amp:
                    if (p.c > 0) at (p.c, extra) += 1.0;
                    if (p.a > 0) at (extra, p.a) += 1.0;
                    if (p.b > 0) at (extra, p.b) -= 1.0;
                    ++extra;
                    break;
            }
        }
        if (inNode > 0)
        {
            at (inNode, extra) += 1.0;
            at (extra, inNode) += 1.0;
        }
        else
            at (extra, extra) = 1.0;
        m[(size_t) (extra - 1)][(size_t) (n + states)] = 1.0;

        // Gauss-Jordan with the biggest pivot, on every right-hand column at once.
        for (int col = 0; col < n; ++col)
        {
            int best = col;
            for (int r = col + 1; r < n; ++r)
                if (std::abs (m[(size_t) r][(size_t) col]) > std::abs (m[(size_t) best][(size_t) col])) best = r;
            if (best != col)
                std::swap (m[(size_t) best], m[(size_t) col]);
            const double pivot = m[(size_t) col][(size_t) col];
            if (std::abs (pivot) < 1.0e-300)
                return;                                 // a circuit with a loose end: keep the table of before
            const double inv = 1.0 / pivot;
            for (int c = col; c < cols; ++c)
                m[(size_t) col][(size_t) c] *= inv;
            for (int r = 0; r < n; ++r)
            {
                const double f = m[(size_t) r][(size_t) col];
                if (r == col || f == 0.0) continue;
                for (int c = col; c < cols; ++c)
                    m[(size_t) r][(size_t) c] -= f * m[(size_t) col][(size_t) c];
            }
        }

        const auto solved = [this, n] (int node, int column) { return node > 0 ? m[(size_t) (node - 1)][(size_t) (n + column)] : 0.0; };
        for (int i = 0; i < states; ++i)
        {
            for (int j = 0; j < states; ++j)
                table[(size_t) i][(size_t) j] = solved (nodeA[(size_t) i], j) - solved (nodeB[(size_t) i], j);
            fromIn[(size_t) i] = solved (nodeA[(size_t) i], states) - solved (nodeB[(size_t) i], states);
        }
        for (int j = 0; j < states; ++j)
            outRow[(size_t) j] = solved (outNode, j);
        outFromIn = solved (outNode, states);

        // A part whose value moved: what it holds is put in the new terms, so its voltage and current carry on.
        if (ready && states == numStates)
        {
            for (auto& ch : held)
                for (int i = 0; i < states; ++i)
                    ch.z[(size_t) i] += sign[(size_t) i] * (newG[(size_t) i] - g[(size_t) i]) * ch.v[(size_t) i];
        }
        else
            clear();

        g = newG;
        numStates = states;
        ready = true;
    }

    /** One sample of one channel. */
    double tick (int channel, double in) noexcept
    {
        Held& h = held[(size_t) channel];
        double out = outFromIn * in;
        std::array<double, maxStates> v;
        for (int i = 0; i < numStates; ++i)
        {
            double sum = fromIn[(size_t) i] * in;
            for (int j = 0; j < numStates; ++j)
                sum += table[(size_t) i][(size_t) j] * h.z[(size_t) j];
            v[(size_t) i] = sum;
            out += outRow[(size_t) i] * h.z[(size_t) i];
        }
        for (int i = 0; i < numStates; ++i)
        {
            h.z[(size_t) i] = sign[(size_t) i] * (2.0 * g[(size_t) i] * v[(size_t) i] - h.z[(size_t) i]);
            h.v[(size_t) i] = v[(size_t) i];
        }
        return out;
    }

    /** Empties every capacitor and coil. */
    void clear() noexcept
    {
        for (auto& ch : held) { ch.z = {}; ch.v = {}; }
    }

    /** Lets what is too small to hear fall to nothing (once a block is plenty). */
    void settle() noexcept
    {
        for (auto& ch : held)
            for (int i = 0; i < numStates; ++i)
                if (std::abs (ch.v[(size_t) i]) < 1.0e-20) { ch.z[(size_t) i] = 0.0; ch.v[(size_t) i] = 0.0; }
    }

    /** The real circuit's answer at one frequency: what comes out for one volt in. Not for the sound thread. */
    std::complex<double> response (double hz) const
    {
        using cd = std::complex<double>;
        int extras = 1;
        for (int i = 0; i < numParts; ++i)
            if (parts[(size_t) i].kind == Kind::amp) ++extras;
        const int n = numNodes + extras;
        if (n > maxUnknowns)
            return {};
        std::array<std::array<cd, maxUnknowns + 1>, maxUnknowns> a {};
        const cd jw (0.0, 2.0 * 3.14159265358979323846 * hz);
        const auto at = [&a] (int row, int col) -> cd& { return a[(size_t) (row - 1)][(size_t) (col - 1)]; };
        const auto between = [&at] (int x, int y, cd y_)
        {
            if (x > 0) at (x, x) += y_;
            if (y > 0) at (y, y) += y_;
            if (x > 0 && y > 0) { at (x, y) -= y_; at (y, x) -= y_; }
        };
        int extra = numNodes + 1;
        for (int i = 0; i < numParts; ++i)
        {
            const Part& p = parts[(size_t) i];
            if (p.kind == Kind::resistor)       between (p.a, p.b, 1.0 / p.value);
            else if (p.kind == Kind::capacitor) between (p.a, p.b, jw * p.value);
            else if (p.kind == Kind::coil)      between (p.a, p.b, 1.0 / (jw * p.value));
            else
            {
                if (p.c > 0) at (p.c, extra) += 1.0;
                if (p.a > 0) at (extra, p.a) += 1.0;
                if (p.b > 0) at (extra, p.b) -= 1.0;
                ++extra;
            }
        }
        if (inNode > 0) { at (inNode, extra) += 1.0; at (extra, inNode) += 1.0; }
        else            at (extra, extra) = 1.0;
        a[(size_t) (extra - 1)][(size_t) n] = 1.0;

        for (int col = 0; col < n; ++col)
        {
            int best = col;
            for (int r = col + 1; r < n; ++r)
                if (std::abs (a[(size_t) r][(size_t) col]) > std::abs (a[(size_t) best][(size_t) col])) best = r;
            std::swap (a[(size_t) best], a[(size_t) col]);
            const cd pivot = a[(size_t) col][(size_t) col];
            if (std::abs (pivot) < 1.0e-300)
                return {};
            for (int r = 0; r < n; ++r)
            {
                if (r == col) continue;
                const cd f = a[(size_t) r][(size_t) col] / pivot;
                for (int c = col; c <= n; ++c)
                    a[(size_t) r][(size_t) c] -= f * a[(size_t) col][(size_t) c];
            }
        }
        return outNode > 0 ? a[(size_t) (outNode - 1)][(size_t) n] / a[(size_t) (outNode - 1)][(size_t) (outNode - 1)] : cd {};
    }

private:
    enum class Kind { resistor, capacitor, coil, amp };
    struct Part { Kind kind = Kind::resistor; int a = 0, b = 0, c = 0; double value = 0.0, k = 1.0; };
    struct Held { std::array<double, maxStates> z {}, v {}; };

    void add (Kind kind, int a, int b, int c, double value, double k) noexcept
    {
        if (numParts < maxParts)
            parts[(size_t) numParts++] = { kind, a, b, c, value, k };
    }

    std::array<Part, maxParts> parts {};
    int numParts = 0, numNodes = 0, inNode = 0, outNode = 0;

    std::array<std::array<double, maxUnknowns + maxStates + 1>, maxUnknowns> m {};
    std::array<std::array<double, maxStates>, maxStates> table {};
    std::array<double, maxStates> fromIn {}, outRow {}, g {}, sign {};
    std::array<int, maxStates> nodeA {}, nodeB {};
    double outFromIn = 0.0;
    int numStates = 0;
    bool ready = false;
    std::array<Held, 2> held {};
};

/** A transformer's low end. Iron takes a share of the lows, and takes more the harder it is driven: a low note at a
    high level comes out a little rounder and thicker (odd harmonics), a middle note untouched. One sum per sample:
    the core's flux is the running total of what comes out, and what the core takes grows with the cube of it. */
struct Iron
{
    void set (double cornerHz, double bendAmount, double rate) noexcept
    {
        a = 2.0 * 3.14159265358979323846 * cornerHz / rate;
        bend = bendAmount;
    }

    double tick (double x, int ch) noexcept
    {
        double& f = flux[(size_t) ch];
        const double share = std::clamp (f * a, -3.0, 3.0);
        const double y = x - share * (1.0 + bend * share * share);
        f += y;
        if (std::abs (f) < 1.0e-20) f = 0.0;
        return y;
    }

    void clear() noexcept       { flux = {}; }

    double a = 0.0, bend = 0.0;
    std::array<double, 2> flux {};
};

/** An amplifier stage that is clean at ordinary levels and gives way gently near its limit: 'even' leans the curve
    to one side (a single valve or a single-ended transistor stage: second harmonic, rising with level), 'limit' is
    the most it can put out. What it adds at rest (a steady offset) is for the transformer after it to take out. */
inline double stage (double x, double even, double limit) noexcept
{
    x = std::clamp (x, -8.0 * limit, 8.0 * limit);
    const double s = x + even * x * x;
    const double u = s / limit;
    const double u2 = u * u;
    return s / std::sqrt (std::sqrt (1.0 + u2 * u2));
}

} // namespace gigrig::fx::circuit
