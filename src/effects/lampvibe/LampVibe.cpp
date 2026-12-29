#include "LampVibe.h"

#include <algorithm>
#include <cmath>

// The 1969 photocell vibe, from its circuit. Where each figure comes from: docs/effects.md, "The photocell vibe,
// from the circuit". In short: the stages' sums, capacitors, gains and the cells' resistances are the 2019 conference
// paper's (measured on an original unit); the lamp, its driver and the resistor values are the 1998 technology article's
// and the copy's building notes; the filament is the ordinary physics of a tungsten bulb; the cells' speeds follow the
// open-source model; the rest is ours and said to be.

namespace gigrig::fx
{

namespace lampvibe
{
    namespace
    {
        constexpr double pi = 3.14159265358979323846;
        constexpr double roomGlow = 300.0 / ratedKelvin;
        constexpr double leak = 0.08;       // ours: at rated heat this share of the power leaves by the leads and the gas, not as light

        /** The filament's heat going in less heat going out at a glow and a current, both as shares of rated. Tungsten's
            resistance rises as the 1.2th power of its temperature, and what it radiates as the 4th. */
        double heating (double glow, double current) noexcept
        {
            const double ohmsShare = glow * std::exp (0.2 * std::log (glow));
            const double g2 = glow * glow;
            return current * current * ohmsShare - (1.0 - leak) * g2 * g2 - leak * (glow - roomGlow) / (1.0 - roomGlow);
        }

        /** The light a cell sees, as a natural logarithm against the light at the resting glow (Planck's law at one colour). */
        double logLight (double glow) noexcept
        {
            return (lightKelvin / ratedKelvin) * (1.0 / restGlow - 1.0 / glow);
        }
    }

    double swingAt (double hz) noexcept
    {
        // Ours: the wave is a tenth smaller at the slowest speed than at 2 Hz and a third bigger at the fastest.
        return 1.0 + 0.06 * (hz - 2.0);
    }

    double Works::mostCurrent (double glow) noexcept
    {
        const double lampOhms = ratedOhms * glow * std::exp (0.2 * std::log (glow));
        return driverVolts / (driverOhms + lampOhms) / ratedAmps;
    }

    double Works::settledGlow (double current) noexcept
    {
        double lo = roomGlow, hi = 1.5;
        for (int i = 0; i < 60; ++i)
        {
            const double mid = 0.5 * (lo + hi);
            (heating (mid, current) > 0.0 ? lo : hi) = mid;
        }
        return 0.5 * (lo + hi);
    }

    double Works::restCurrent() noexcept
    {
        static const double current = []
        {
            double lo = 0.0, hi = 1.5;
            for (int i = 0; i < 60; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                (heating (restGlow, mid) < 0.0 ? lo : hi) = mid;
            }
            return 0.5 * (lo + hi);
        }();
        return current;
    }

    double Works::cellLaw (int cell) noexcept
    {
        // The cell's power law, from its own two measured figures: its average is taken as its resistance at the lamp's
        // resting glow, its lowest as its resistance with the driver flat out.
        static const std::array<double, numCells> law = []
        {
            double most = restCurrent();
            for (int i = 0; i < 40; ++i)
                most = mostCurrent (settledGlow (most));
            const double brightest = logLight (settledGlow (most));
            std::array<double, numCells> l {};
            for (int c = 0; c < numCells; ++c)
            {
                const double rest = 1.0 / (1.0 / restOhms[c] - 1.0 / darkOhms[c]);      // the light-made part alone
                const double least = 1.0 / (1.0 / leastOhms[c] - 1.0 / darkOhms[c]);
                l[(size_t) c] = std::log (rest / least) / brightest;
            }
            return l;
        }();
        return law[(size_t) cell];
    }

    void Works::rest() noexcept
    {
        glow = restGlow;
        pulled = { 1.0, 1.0, 1.0, 1.0 };
    }

    void Works::step (double seconds, double wave, double hz, double intensity) noexcept
    {
        // The Intensity pot hands the driver a share of the oscillator's wave on top of the resting current. At full, at
        // 2 Hz, the wave is half the resting current (ours): the driver then just reaches all the rail can give at the
        // top of the wave, and at the bottom the lamp falls to a bare glow ("from almost dark to very bright").
        const double rest = restCurrent();
        stepCurrent (seconds, rest + fullSwing * rest * intensity * swingAt (hz) * wave);
    }

    void Works::stepCurrent (double seconds, double current) noexcept
    {
        // The driver cannot pull current backwards, and cannot push more than the rail allows through the filament as
        // it is now: a cold filament is a low resistance, so a dim lamp is lit hard and fast.
        const double i = std::clamp (current, 0.0, mostCurrent (glow));
        glow += seconds * heating (glow, i) / (2.8 * lampMs * 0.001);
        glow = std::clamp (glow, roomGlow, 1.5);

        const double light = logLight (glow);
        for (int c = 0; c < numCells; ++c)
        {
            double& n = pulled[(size_t) c];
            const double target = std::exp (cellLaw (c) * light);
            // A cell is quick when the light has pulled its resistance low and slow in the dark, so its resistance
            // falls fast when the lamp flashes and creeps back up afterwards.
            const double tau = std::max (cellLeastMs, cellMs / std::pow (std::max (n, 1.0e-9), cellQuicker)) * 0.001;
            n += (target - n) * seconds / (tau + seconds);
        }
    }

    double Works::ohms (int cell) const noexcept
    {
        const double restLit = 1.0 / restOhms[cell] - 1.0 / darkOhms[cell];
        return 1.0 / (pulled[(size_t) cell] * restLit + 1.0 / darkOhms[cell]);
    }

    void stageAnswer (int stage, double cellOhms, double hz, double& re, double& im) noexcept
    {
        const double cp = phaseCap[stage];
        const double kc = cp / (cp + blockCap), ke = blockCap / (cp + blockCap);
        const double w0 = (blockCap + cp) / ((cellOhms + seriesOhms) * cp * blockCap);
        const double w = 2.0 * pi * hz;
        // alpha ke w0 / (w0 + jw)  -  beta (kc w0 + jw) / (w0 + jw)
        const double nr = emitterGain[stage] * ke * w0 - collectorGain[stage] * kc * w0;
        const double ni = -collectorGain[stage] * w;
        const double d = w0 * w0 + w * w;
        re = (nr * w0 + ni * w) / d;
        im = (ni * w0 - nr * w) / d;
    }
}

namespace
{
    constexpr double pi = 3.14159265358979323846;

    // The unit's input: two 22 k resistors mix the two jacks into 47 k to ground, then a three-transistor preamp
    // whose gain is 1 + 3.9 k / 1.2 k.
    constexpr double inputShare = 47.0 / (22.0 + 47.0);
    constexpr double preampGain = 1.0 + 3.9 / 1.2;
    // The output mixer into the 100 k Volume pot. Chorus: the dry and the shifted sound through 100 k each.
    // Vibrato: the shifted sound alone through 47 k with 220 k to ground.
    constexpr double chorusShare  = (100.0 * 100.0 / 200.0) / (100.0 + 100.0 * 100.0 / 200.0);              // 1/3 each
    constexpr double vibratoShare = (220.0 * 100.0 / 320.0) / (47.0 + 220.0 * 100.0 / 320.0);               // 0.594
    // A stage's two outputs sit 3.4 V from the bottom rail and 3.4 V from the top (15 V supply, the article's
    // figures), so it runs out of room 3.4 V one way (the transistor shuts off) and 4.1 V the other (emitter meets collector).
    constexpr double roomDown = 3.4, roomUp = 4.1;

    /** A transistor follower's headroom: straight until it nears the rail, then flat. */
    inline double held (double v) noexcept
    {
        const double r = v / (v < 0.0 ? roomDown : roomUp);
        const double r2 = r * r;
        return v / std::sqrt (std::sqrt (1.0 + r2 * r2));
    }

    /** The oscillator's wave: a sine that its two limiting diodes round off a little (ours: a twentieth of third harmonic). */
    inline double wave (double phase) noexcept
    {
        const double s = std::sin (2.0 * pi * phase);
        return (s - 0.15 * s * s * s) / 0.85;
    }
}

double LampVibe::volumeShare (double knob) noexcept
{
    // A log ("audio") pot: about a sixth of the signal at half way.
    const double x = std::clamp (knob * 0.1, 0.0, 1.0);
    return (std::pow (30.0, x) - 1.0) / 29.0;
}

LampVibe::LampVibe()
{
    pSpeed     = addParam ("speed",     "Speed",     "Hz", (float) lampvibe::slowestHz, (float) lampvibe::fastestHz, 2.0f);
    pIntensity = addParam ("intensity", "Intensity", "",   0.0f, 10.0f, 7.0f);
    pMode      = addChoice ("mode",     "Mode", { "Chorus", "Vibrato" }, 0);
    pVolume    = addParam ("volume",    "Volume",    "",   0.0f, 10.0f, 8.5f);
}

void LampVibe::onPrepare (double rate, int)
{
    every = std::max (1, (int) std::lround (rate / 6000.0));
    dcCoeff = std::exp (-2.0 * pi * 8.0 / rate);        // the output capacitor: nothing under about 8 Hz
    (void) lampvibe::Works::cellLaw (0);                // worked out here, never on the sound thread
    onReset();
}

void LampVibe::onReset() noexcept
{
    phase = 0.0;
    works.rest();
    state = {};
    dcIn = dcOut = 0.0;
    modeMix = value (pMode) < 0.5f ? 1.0 : 0.0;
    untilNext = 0;
    newTargets();
    for (size_t k = 0; k < t.size(); ++k)
    {
        t[k] += tStep[k] * every;
        tStep[k] = 0.0;
    }
}

void LampVibe::newTargets() noexcept
{
    const double rate = sampleRate();
    const double hz = value (pSpeed);
    const double seconds = every / rate;

    works.step (seconds, wave (phase), hz, value (pIntensity) * 0.1);
    phase += hz * seconds;
    phase -= std::floor (phase);

    for (int k = 0; k < lampvibe::numCells; ++k)
    {
        const double cp = lampvibe::phaseCap[k];
        const double w0 = (lampvibe::blockCap + cp) / ((works.ohms (k) + lampvibe::seriesOhms) * cp * lampvibe::blockCap);
        const double target = std::tan (std::min (w0 / (2.0 * rate), 0.45 * pi));
        tStep[(size_t) k] = (target - t[(size_t) k]) / every;
    }
}

void LampVibe::processChunk (float* const* ch, int numCh, int n) noexcept
{
    using namespace lampvibe;

    const double rate = sampleRate();
    const double volume = volumeShare (value (pVolume));
    const double modeTarget = value (pMode) < 0.5f ? 1.0 : 0.0;
    const double modeStep = 1.0 / (0.02 * rate);
    const double in = fullScaleVolts * inputShare * preampGain;
    const double out = volume / fullScaleVolts;

    for (int i = 0; i < n; ++i)
    {
        if (untilNext <= 0)
        {
            newTargets();
            untilNext = every;
        }
        --untilNext;

        // The preamp, whose last transistor hands the first stage its two sides and the mixer the dry sound.
        const double dry = held (in * ch[0][i]);
        double v = dry;

        for (int k = 0; k < numCells; ++k)
        {
            const size_t s = (size_t) k;
            t[s] += tStep[s];
            // One stage: the side that turns the sound over through the phase capacitor, the side that does not through
            // the blocking capacitor, the cell and its series resistor, met at the next transistor's base.
            const double cp = phaseCap[k];
            const double low = (emitterGain[k] * blockCap - collectorGain[k] * cp) / (cp + blockCap);
            const double g = 1.0 / (t[s] + 1.0);
            const double y = g * (low * t[s] - collectorGain[k]) * v + state[s];
            state[s] = g * ((low * t[s] + collectorGain[k]) * v - (t[s] - 1.0) * y);
            if (std::abs (state[s]) < 1.0e-30) state[s] = 0.0;
            v = held (y);       // the transistors that follow it
        }

        modeMix += std::clamp (modeTarget - modeMix, -modeStep, modeStep);
        const double mixed = modeMix * chorusShare * (dry + v) + (1.0 - modeMix) * vibratoShare * v;

        // The output capacitor.
        dcOut = mixed - dcIn + dcCoeff * dcOut;
        dcIn = mixed;
        if (std::abs (dcOut) < 1.0e-30) dcOut = 0.0;

        const float o = (float) (out * dcOut);
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = o;
    }
}

} // namespace gigrig::fx
