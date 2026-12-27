#include <array>
#include "Saturator.h"
#include "../EffectChecks.h"
#include "../Registry.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace gigrig::fx
{

namespace
{
    constexpr double halfPi = 1.57079632679489661923;

    /** Kept in step with the page's names (GR.satTypes in remote/gear.js). Only add at the end. */
    const std::vector<std::string> typeNames { "Tape", "Tube", "Trans", "Solid", "Diode", "Master", "Fold" };

    /** A soft knee of any hardness: slope 1 for quiet sound, levels off at 1. Higher k = harder. */
    inline double softKnee (double u, double k) noexcept
    {
        return u / std::pow (1.0 + std::pow (std::abs (u), k), 1.0 / k);
    }
}

Saturator::Saturator()
{
    pBands  = addChoice ("bands", "Bands", { "1", "2", "3" }, 0);
    pXlo    = addParam ("xlo", "X-Over 1", "Hz", 40.0f, 1000.0f, 180.0f);
    pXhi    = addParam ("xhi", "X-Over 2", "Hz", 1000.0f, 12000.0f, 4000.0f);
    pPunish = addToggle ("punish", "Punish", false);
    pAuto   = addToggle ("auto", "Auto", true);
    pLevel  = addParam ("level", "Output", "dB", -12.0f, 12.0f, 0.0f);

    for (int b = 0; b < maxBands; ++b)
    {
        const std::string k = "b" + std::to_string (b + 1), n = std::to_string (b + 1) + " ";
        auto& p = bands[(size_t) b].p;
        p.type  = addChoice (k + "type", n + "Type", typeNames, tape);
        p.flav  = addChoice (k + "flav", n + "Flavour", { "A", "B", "C" }, 1);
        p.drive = addParam (k + "drive", n + "Drive", "", 0.0f, 10.0f, 4.0f);
        p.tone  = addParam (k + "tone", n + "Tone", "", -5.0f, 5.0f, 0.0f);
        ParamInfo low { k + "low", n + "Low Cut", "Hz", 20.0f, 1000.0f, 20.0f };
        low.minText = "Off";
        p.low   = addParam (low);
        p.thump = addToggle (k + "thump", n + "Thump", false);
        p.high  = addParam (k + "high", n + "High Cut", "Hz", 1000.0f, 20000.0f, 20000.0f);
        p.steep = addToggle (k + "steep", n + "Steep", false);
        p.dyn   = addParam (k + "dyn", n + "Dyn", "", -5.0f, 5.0f, 0.0f);
        p.mix   = addParam (k + "mix", n + "Mix", "%", 0.0f, 100.0f, 100.0f);
        p.out   = addParam (k + "out", n + "Out", "dB", -12.0f, 12.0f, 0.0f);
    }
}

void Saturator::onPrepare (double, int)
{
    update();
}

void Saturator::Band::clear() noexcept
{
    for (auto* q : { &lowCut, &thumpBq, &tiltLo, &tiltHi, &pre, &de, &colour, &colour2, &top, &hc1, &hc2 })
        q->clear();
    hc6.clear(); hc3.clear(); dc.clear();
    fast = {}; slow = {};
}

void Saturator::onReset() noexcept
{
    for (auto& b : bands)
        b.clear();
    for (auto* q : { &loA, &loB, &hiA, &hiB, &mLoA, &mLoB, &mHiA, &mHiB, &apLoA, &apLoB, &apHiA, &apHiB })
        q->clear();
    meterNow = 0.0f;
}

void Saturator::update()
{
    const double rate = sampleRate();
    const double top = rate * 0.45;

    count = std::clamp ((int) std::lround (value (pBands)), 0, 2) + 1;
    autoGain = value (pAuto) > 0.5f;
    level = dbToGain (value (pLevel));
    const float punish = value (pPunish) > 0.5f ? 20.0f : 0.0f;

    const double xlo = value (pXlo), xhi = std::max ((double) value (pXhi), xlo * 2.0);
    loA.lowPass (rate, xlo); loB.lowPass (rate, xlo); hiA.highPass (rate, xlo); hiB.highPass (rate, xlo);
    mLoA.lowPass (rate, xhi); mLoB.lowPass (rate, xhi); mHiA.highPass (rate, xhi); mHiB.highPass (rate, xhi);
    apLoA.lowPass (rate, xhi); apLoB.lowPass (rate, xhi); apHiA.highPass (rate, xhi); apHiB.highPass (rate, xhi);

    // The dynamics' ears: a quick follower and a slow one; their ratio is how much of a hit is the attack.
    const auto coef = [rate] (double ms) { return std::exp (-1.0 / (rate * ms * 0.001)); };
    fastA = coef (0.5); fastR = coef (30.0); slowA = coef (20.0); slowR = coef (250.0);

    for (auto& b : bands)
    {
        const auto& p = b.p;
        b.type = std::clamp ((int) std::lround (value (p.type)), 0, numTypes - 1);
        b.flav = std::clamp ((int) std::lround (value (p.flav)), 0, 2);
        b.in = dbToGain (-8.0f + 2.0f * value (p.drive) + punish);       // as the old tape: -8 dB (nearly clean) to +12 dB
        b.out = dbToGain (value (p.out));
        b.mix = value (p.mix) / 100.0;
        b.dyn = value (p.dyn);
        b.dynOn = std::abs (b.dyn) > 0.01;

        const double lowHz = value (p.low);
        b.lowOn = ! ListenCut::isOff (lowHz);
        b.lowIn = (float) std::clamp ((lowHz - 20.0) / 20.0, 0.0, 1.0);      // comes in over its first 20 Hz, so on and off never click
        if (b.lowOn) b.lowCut.highPass (rate, lowHz); else b.lowCut.clear();
        b.thumpOn = value (p.thump) > 0.5f;     // a head bump at the cut (at 60 Hz with the cut off)
        if (b.thumpOn) b.thumpBq.peak (rate, b.lowOn ? lowHz * 1.15 : 60.0, 1.2, 4.0);

        const double tone = value (p.tone);     // a gentle tilt round 800 Hz, up to 6 dB each way at the ends
        b.tiltOn = std::abs (tone) > 0.01;
        if (b.tiltOn) { b.tiltLo.lowShelf (rate, 800.0, -0.6 * tone, 0.5); b.tiltHi.highShelf (rate, 800.0, 0.6 * tone, 0.5); }

        const double highHz = value (p.high);
        b.highOn = highHz < 19990.0;
        b.highIn = (float) std::clamp ((20000.0 - highHz) / 2000.0, 0.0, 1.0);   // and the High Cut over its top 2 kHz
        if (! b.highOn) { b.hc6.clear(); b.hc1.clear(); b.hc2.clear(); b.hc3.clear(); }
        b.steep = value (p.steep) > 0.5f;
        if (b.highOn)
        {
            const double hz = std::min (highHz, top);
            b.hc6.lowPass (rate, hz);
            b.hc1.lowPass (rate, hz, 0.618); b.hc2.lowPass (rate, hz, 1.618); b.hc3.lowPass (rate, hz);   // 5th order Butterworth: 30 dB an octave
        }

        b.pre.flat(); b.de.flat(); b.colour.flat(); b.colour2.flat(); b.top.flat();
        b.dcOn = false;
        b.foldK = 1.0; b.vf = 1.0; b.knee = 2.5;
        b.dc.highPass (rate, 8.0);

        switch (b.type)
        {
            case tape:      // the old tape block, to the sample: highs lifted into the tape and back down after it, the head's bump, the top
            {
                static constexpr double bumpHz[3] { 45.0, 70.0, 115.0 }, bumpDb[3] { 2.0, 1.5, 1.0 }, topHz[3] { 11000.0, 17000.0, 22000.0 };
                b.pre.highShelf (rate, 4000.0, 4.0, 0.7);
                b.de.highShelf (rate, 4000.0, -4.0, 0.7);
                b.colour.peak (rate, bumpHz[b.flav], 0.9, bumpDb[b.flav]);
                b.top.lowPass (rate, std::min (topHz[b.flav], top), 0.6);
                break;
            }
            case tube:      // Smooth (a valve tape preamp: ultra smooth), Triode (even harmonics), Pentode (odd, firmer)
                b.dcOn = true;
                b.top.lowPass (rate, std::min (b.flav == 0 ? 18000.0 : 16000.0, top), 0.6);
                break;
            case trans:     // iron: the lows saturate first. Clean, Iron, Heavy
            {
                const double db = 3.0 + 3.0 * b.flav;
                b.pre.lowShelf (rate, 150.0, db, 0.7);
                b.de.lowShelf (rate, 150.0, -db, 0.7);
                b.colour.peak (rate, 60.0, 0.8, 0.5 + 0.5 * b.flav);
                break;
            }
            case solid:     // Desk (beefy low, airy top), Ge (germanium input: weighty low, focused mids), Si (clean, then firm)
                if (b.flav == 0) { b.colour.lowShelf (rate, 100.0, 1.5, 0.7); b.colour2.highShelf (rate, 10000.0, 1.5, 0.7); b.knee = 3.0; }
                if (b.flav == 1) { b.colour.peak (rate, 1200.0, 0.7, 1.0); b.colour2.lowShelf (rate, 90.0, 1.0, 0.7); b.dcOn = true; }
                if (b.flav == 2) b.knee = 6.0;
                break;
            case diode:     // Si, Ge (clips sooner and softer), LED (more room, then hard)
                { static const double v[] = { 0.6, 0.35, 1.5 }; b.vf = v[b.flav]; }
                { static const double v[] = { 2.5, 2.0, 3.5 }; b.knee = v[b.flav]; }
                break;
            case master:    // the bus: Soft, Even (a touch of the octave), Odd
                b.dcOn = b.flav == 1;
                break;
            case fold:      // the wild one: past the top the wave folds back on itself
                { static const double v[] = { 2.0, 3.2, 5.0 }; b.foldK = v[b.flav]; }
                break;
            default:
                break;
        }

        // Punish under Auto: 20 dB more into the curve, and of that Auto takes off whatever keeps a sound at the
        // reference level (a peak of 0.2, about where a played instrument sits) as loud as it was. Quieter sounds come
        // up and the loudest are held: denser, not a 20 dB jump (taking none off) and not a mix that vanishes (taking all).
        b.punishUp = 1.0;
        if (punish > 0.0f)
        {
            const double ref = 0.2, plain = b.in / 10.0;
            const auto at = [&b, ref] (double g) { return 0.5 * (std::abs (b.shape (ref * g)) + std::abs (b.shape (-ref * g))) / g; };
            b.punishUp = std::clamp (at (plain) / std::max (at (b.in), 1.0e-9), 1.0, 10.0);
        }
    }
}

double Saturator::Band::shape (double u) const noexcept
{
    switch (type)
    {
        case tape:  return std::tanh (u);
        case tube:
            if (flav == 0) { const double a = std::atan (halfPi * u) / halfPi; return (a + 0.06 * a * a); }
            if (flav == 1) return u >= 0.0 ? 0.8 * std::tanh (u / 0.8) : 2.0 * std::tanh (u / 2.0);
            return softKnee (u, 3.5);
        case trans: return std::tanh (u);
        case solid:
            if (flav == 1) return u >= 0.0 ? std::tanh (u) : 1.5 * std::tanh (u / 1.5);
            return softKnee (u, knee);
        case diode: return (vf * softKnee (u / vf, knee));
        case master:
        {
            if (flav == 0)      // Soft: the "spiral" curve of the open-source Airwindows saturators (MIT), sin(u|u|)/|u|: its curvature
            {                   // too changes smoothly, the smoothest of the knees. Held short of the top of the sine.
                // Worked 1.6 times harder than the knob says (and turned back down): at the knob's own scale a mix at
                // middle Drive came out 62 dB clean of anything added, which is no saturator.
                const double v = std::clamp (u * 1.6, -1.2533, 1.2533), a = std::abs (v);
                return a < 1.0e-9 ? u : std::sin (v * a) / (a * 1.6);
            }
            if (flav == 1) { const double t = std::tanh (u); return (t + 0.1 * t * t); }
            const double v = std::clamp (u / 1.5, -1.0, 1.0);
            return (1.5 * (v - v * v * v / 3.0));
        }
        case fold:
        {
            const double s = std::tanh (u * 0.25) * 4.0;     // keeps the folding in reach of the knob, never runaway
            return (std::sin (s * foldK) / foldK);
        }
        default:    return u;
    }
}

float Saturator::Band::run (float x, int c, double fA, double fR, double sA, double sR) noexcept
{
    if (mix <= 0.0)
        return x;

    float v = x;
    if (lowOn)   v = v + lowIn * (lowCut.run (v, c) - v);
    if (thumpOn) v = thumpBq.run (v, c);
    if (tiltOn)  v = tiltHi.run (tiltLo.run (v, c), c);

    const double u = pre.run (v, c) * in;
    const double y = shape (u) / in;
    float w = top.run (colour2.run (colour.run (de.run ((float) y, c), c), c), c);
    if (dcOn) w = dc.run (w, c);
    if (highOn)
    {
        // Both slopes run all the while so that Steep can be switched with their memories warm.
        const float gentle = hc6.run (w, c), sharp = hc3.run (hc2.run (hc1.run (w, c), c), c);
        w = w + highIn * ((steep ? sharp : gentle) - w);
    }

    if (dynOn)
    {
        const double a = std::abs ((double) x);
        auto& f = fast[(size_t) c];
        auto& s = slow[(size_t) c];
        f = a + (a > f ? fA : fR) * (f - a);
        s = a + (a > s ? sA : sR) * (s - a);
        const double g = std::clamp (std::pow ((f + 1.0e-6) / (s + 1.0e-6), dyn * 0.07), 0.4, 2.5);
        w = (float) (w * g);
    }

    const float wet = (float) (out * w);
    return mix >= 1.0 ? wet : (float) (x * (1.0 - mix) + wet * mix);
}

void Saturator::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
        update();

    // Auto off: the drive raises the level, as on the hardware (the shape's output is not turned back down).
    // Auto on: the Drive knob's gain is taken off, and Punish's as far as punishUp says (update).
    std::array<double, maxBands> keepIn {};
    for (int b = 0; b < count; ++b) { keepIn[(size_t) b] = bands[(size_t) b].out; bands[(size_t) b].out *= autoGain ? bands[(size_t) b].punishUp : bands[(size_t) b].in; }

    float most = 0.0f, mostIn = 0.0f;

    for (int c = 0; c < numCh; ++c)
        for (int i = 0; i < n; ++i)
        {
            const float x = ch[c][i];
            float y;

            if (count == 1)
                y = bands[0].run (x, c, fastA, fastR, slowA, slowR);
            else
            {
                float lo = loB.run (loA.run (x, c), c);
                const float rest = hiB.run (hiA.run (x, c), c);

                if (count == 2)
                    y = bands[0].run (lo, c, fastA, fastR, slowA, slowR) + bands[1].run (rest, c, fastA, fastR, slowA, slowR);
                else
                {
                    lo = apLoB.run (apLoA.run (lo, c), c) + apHiB.run (apHiA.run (lo, c), c);
                    const float mid = mLoB.run (mLoA.run (rest, c), c), hi = mHiB.run (mHiA.run (rest, c), c);
                    y = bands[0].run (lo, c, fastA, fastR, slowA, slowR) + bands[1].run (mid, c, fastA, fastR, slowA, slowR)
                      + bands[2].run (hi, c, fastA, fastR, slowA, slowR);
                }
            }

            ch[c][i] = level == 1.0 ? y : (float) (y * level);
            mostIn = std::max (mostIn, std::abs (x));
            most = std::max (most, std::abs (y));
        }

    for (int b = 0; b < count; ++b)
        bands[(size_t) b].out = keepIn[(size_t) b];

    // The meter: how far the loudest band's drive is squashing (the first band's curve at this chunk's peak), in dB.
    const auto& b0 = bands[0];
    const double u = mostIn * b0.in;
    const float squash = u > 1.0e-4 ? (float) std::min (0.0, 20.0 * std::log10 (std::abs (b0.shape (u)) / u + 1.0e-9)) : 0.0f;
    meterNow = squash < meterNow ? squash : meterNow + 0.05f * (squash - meterNow);
    setMeter (meterNow);
    (void) most;
}

//==============================================================================
void satChecks (const Check& check)
{
    using namespace test;
    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.5 * rate);

    // 1. The old tape block, to the sample, at its own settings and at others.
    {
        std::vector<float> x = sine (220.0, 1.0, 0.9, rate);
        const auto noise = sine (3100.0, 1.0, 0.3, rate);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = 0.6f * x[i] + noise[i] * (float) std::sin ((double) i * 0.0007);

        float worst = 0.0f;
        for (const auto& s : std::vector<std::array<float, 3>> { { 4.0f, 1.0f, 0.0f }, { 9.0f, 0.0f, 4.5f }, { 1.5f, 2.0f, -6.0f } })
        {
            auto old = makeEffect ("tape"), now = makeEffect ("sat");
            old->setParam ("drive", s[0]); old->setParam ("speed", s[1]); old->setParam ("level", s[2]);
            now->setParam ("b1drive", s[0]); now->setParam ("b1flav", s[1]); now->setParam ("b1out", s[2]);
            old->prepare (rate, 64); now->prepare (rate, 64);
            const auto a = run (*old, x), b = run (*now, x);
            for (size_t i = 0; i < a.size(); ++i)
                worst = std::max (worst, std::abs (a[i] - b[i]));
        }
        check (worst == 0.0f, "sat: one band of Tape is the old tape block, sample for sample, at three settings (worst " + num (worst, 9) + ")");
    }

    auto fx = makeEffect ("sat");
    fx->prepare (rate, 64);
    const auto set = [&] (const std::string& id, float v) { fx->setParam (id, v); };
    const auto levelDb = [&] (double hz, double lvl)
    {
        fx->reset();
        const auto x = sine (hz, 1.0, lvl, rate);
        return 20.0 * std::log10 (std::max (strength (run (*fx, x), from, hz, rate), 1.0e-12) / lvl);
    };
    const auto harmonics = [&] (double lvl, double& h2, double& h3)
    {
        fx->reset();
        const auto y = run (*fx, sine (500.0, 1.0, lvl, rate));
        const double f = std::max (strength (y, from, 500.0, rate), 1.0e-12);
        h2 = strength (y, from, 1000.0, rate) / f;
        h3 = strength (y, from, 1500.0, rate) / f;
    };

    // 2. Mix 0 with one band: the sound exactly as it went in.
    {
        set ("b1mix", 0.0f);
        fx->reset();
        const auto x = sine (440.0, 0.5, 0.8, rate);
        const auto y = run (*fx, x);
        float worst = 0.0f;
        for (size_t i = 0; i < x.size(); ++i)
            worst = std::max (worst, std::abs (x[i] - y[i]));
        check (worst == 0.0f, "sat: with one band and Mix at 0 the sound comes out exactly as it went in");
        set ("b1mix", 100.0f);
    }

    // 3. Three bands of gentle Master at Drive 0: the bands add back up flat.
    {
        set ("bands", 2.0f);
        for (int b = 1; b <= 3; ++b)
        {
            set ("b" + std::to_string (b) + "type", (float) Saturator::master);
            set ("b" + std::to_string (b) + "flav", 0.0f);
            set ("b" + std::to_string (b) + "drive", 0.0f);
        }
        double worst = 0.0;
        std::string at;
        for (const double hz : { 60.0, 180.0, 700.0, 2500.0, 4000.0, 9000.0 })
            if (const double d = levelDb (hz, 0.01); std::abs (d) > std::abs (worst)) { worst = d; at = num (hz, 0); }
        check (std::abs (worst) < 0.15, "sat: three bands with nothing driven add back to the sound's own level (worst " + num (worst, 2) + " dB, at " + at + " Hz)");
        set ("bands", 0.0f);
    }

    // 4. Every type: quiet sound passes at its own level and clean; a loud sound gains harmonics.
    for (int t = 0; t < Saturator::numTypes; ++t)
        for (int f = 0; f < 3; ++f)
        {
            set ("b1type", (float) t); set ("b1flav", (float) f); set ("b1drive", 5.0f);
            const double quiet = levelDb (1000.0, 0.003);
            double h2 = 0, h3 = 0;
            harmonics (0.003, h2, h3);
            const bool clean = std::max (h2, h3) < 0.01;
            double l2 = 0, l3 = 0;
            harmonics (0.7, l2, l3);
            const bool coloured = std::max (l2, l3) > 0.01;
            check (std::abs (quiet) < 1.6 && clean && coloured,
                   "sat: " + std::string (std::array<const char*, 7> { "Tape", "Tube", "Trans", "Solid", "Diode", "Master", "Fold" }[(size_t) t]) + " flavour " + std::to_string (f + 1)
                   + ": quiet sound at its own level (" + num (quiet, 2) + " dB) and clean, a loud one gains harmonics (octave " + num (20.0 * std::log10 (l2 + 1e-12)) + " dB, twelfth " + num (20.0 * std::log10 (l3 + 1e-12)) + " dB)");
        }

    // 5. Triode is the even one, Pentode the odd one.
    {
        set ("b1type", (float) Saturator::tube); set ("b1drive", 6.0f);
        double t2 = 0, t3 = 0, p2 = 0, p3 = 0;
        set ("b1flav", 1.0f); harmonics (0.6, t2, t3);
        set ("b1flav", 2.0f); harmonics (0.6, p2, p3);
        check (t2 > p2 * 5.0 && p3 > p2 * 5.0, "sat: the Triode tube adds the octave (" + num (20.0 * std::log10 (t2)) + " dB) and the Pentode the twelfth (" + num (20.0 * std::log10 (p3)) + " dB) instead");
    }

    // 6. Auto keeps the level; off, the drive raises it, as on the hardware.
    {
        set ("b1type", (float) Saturator::solid); set ("b1flav", 0.0f);
        set ("b1drive", 1.0f); const double lowAuto = levelDb (1000.0, 0.05);
        set ("b1drive", 9.0f); const double highAuto = levelDb (1000.0, 0.05);
        set ("auto", 0.0f); const double highOff = levelDb (1000.0, 0.05);
        set ("auto", 1.0f);
        check (std::abs (highAuto - lowAuto) < 6.0 && highOff > highAuto + 10.0,
               "sat: with Auto the level stays put as Drive goes from 1 to 9 (" + num (highAuto - lowAuto, 1) + " dB); with Auto off Drive raises it (" + num (highOff - highAuto, 1) + " dB more)");
        // Punish with Auto on: a sound at a played level keeps its level, a quiet one comes up, a loud one is held:
        // never the 20 dB jump of taking nothing off, never the vanishing mix of taking it all off.
        bool steady = true; double mid0 = 100.0, mid1 = -100.0, quietUp = 100.0, loudDown = 0.0;
        for (int t = 0; t < Saturator::numTypes; ++t)
        {
            if (t == Saturator::fold) continue;      // (a folded wave's first harmonic comes and goes as it folds)
            set ("b1type", (float) t); set ("b1flav", 1.0f); set ("b1drive", 5.0f);
            const auto change = [&] (double amp)
            {
                set ("punish", 0.0f); const double plain = levelDb (220.0, amp);
                set ("punish", 1.0f); const double hard = levelDb (220.0, amp);
                set ("punish", 0.0f);
                return hard - plain;
            };
            const double mid = change (0.2), quiet = change (0.01), loud = change (0.8);
            mid0 = std::min (mid0, mid); mid1 = std::max (mid1, mid); quietUp = std::min (quietUp, quiet); loudDown = std::min (loudDown, loud);
            if (std::abs (mid) > 4.0 || quiet < 3.0 || quiet > 20.0 || loud < -12.0) steady = false;
        }
        check (steady, "sat: Punish with Auto on holds a played level (" + num (mid0, 1) + " to " + num (mid1, 1) + " dB), brings a quiet sound up (" + num (quietUp, 1)
                       + " dB at least) and never drops a loud one far (" + num (loudDown, 1) + " dB at most)");
    }

    // 7. Steep: the High Cut goes from 6 dB an octave to 30.
    {
        set ("b1drive", 0.0f); set ("b1high", 2000.0f);
        const double gentle = levelDb (8000.0, 0.005);
        set ("b1steep", 1.0f);
        const double steep = levelDb (8000.0, 0.005);
        set ("b1steep", 0.0f); set ("b1high", 20000.0f);
        check (gentle < -9.0 && gentle > -15.0 && steep < -50.0, "sat: High Cut at 2 kHz takes " + num (-gentle, 1) + " dB off at 8 kHz, and with Steep " + num (-steep, 1) + " dB");
    }

    // 8. Dyn: + lifts the attack of a hit over its body, - the other way.
    {
        set ("b1type", (float) Saturator::master); set ("b1drive", 2.0f);
        std::vector<float> hit ((size_t) (0.3 * rate), 0.0f);
        for (size_t i = 0; i < hit.size(); ++i)
            hit[i] = (float) (0.3 * std::sin (2.0 * 3.14159265 * 200.0 * (double) i / rate));
        const auto attackToBody = [&] (float dyn)
        {
            set ("b1dyn", dyn);
            fx->reset();
            const auto y = run (*fx, hit);
            double a = 0, b = 0;
            for (size_t i = 0; i < (size_t) (0.004 * rate); ++i) a = std::max (a, (double) std::abs (y[i]));
            for (size_t i = (size_t) (0.2 * rate); i < y.size(); ++i) b = std::max (b, (double) std::abs (y[i]));
            return 20.0 * std::log10 (a / b);
        };
        const double up = attackToBody (5.0f), none = attackToBody (0.0f), down = attackToBody (-5.0f);
        set ("b1dyn", 0.0f);
        check (up > none + 2.0 && down < none - 1.5, "sat: Dyn + makes a hit's attack stand " + num (up - none, 1) + " dB further out, Dyn - pulls it " + num (none - down, 1) + " dB in");
    }
}

} // namespace gigrig::fx
