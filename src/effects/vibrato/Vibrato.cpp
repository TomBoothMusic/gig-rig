#include "Vibrato.h"
#include "VibratoCircuit.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

Vibrato::Vibrato()
{
    // Speed ran to 10 Hz until 30 Dec 2026; the pedal's own Rate reaches 15, so the knob does now (a saved value is the same Hz).
    pSpeed = addParam ("speed", "Speed", "Hz", 0.5f, 15.0f, 5.0f);
    pDepth = addParam ("depth", "Depth", "%",  0.0f, 100.0f, 40.0f);
    pRise  = addParam ("rise",  "Rise Time", "s", 0.0f, 5.0f, 0.0f, 0.0f);
    pCircuit = addToggle ("circuit", "Circuit", false);     // off: the vibrato of every build before 30 Dec 2026. Only add ids after this one
}

int Vibrato::latencySamples() const noexcept
{
    return getParam (pCircuit) > 0.5f ? circuitDelay : centre;
}

void Vibrato::onPrepare (double rate, int)
{
    centre = (int) std::lround (0.0005 * rate);            // half a millisecond at the least, swinging up to 5 ms later
    line.setMaxSamples ((int) (0.008 * rate) + 16);

    // The pedal. Each bucket's sample is read two samples back, so that the curve through our samples has one on each side.
    taken.setMaxSamples (16);
    circuitDelay = (int) std::lround (vibrato::restDelay * rate) + 2;

    constexpr double pi = 3.14159265358979323846;
    // The filters' corner, moved a little so that the published point, 17 kHz, sits exactly where the analog filters
    // put it at this sample rate (a filter worked out in samples squeezes the top of its range).
    double corner = std::min (vibrato::lowPassCornerHz(), 0.45 * rate);
    if (vibrato::bandHighHz < 0.4 * rate)
        corner = std::min (0.47 * rate, std::atan (std::tan (pi * vibrato::bandHighHz / rate) * vibrato::lowPassCornerHz() / vibrato::bandHighHz) * rate / pi);
    for (auto* f : { &before, &after })
    {
        f->one.g = std::tan (pi * corner / rate);
        f->one.g = f->one.g / (1.0 + f->one.g);
        // The second-order half of a third-order Butterworth: Q of 1.
        const double w = 2.0 * pi * corner / rate, alpha = std::sin (w) / 2.0, c = std::cos (w), a0 = 1.0 + alpha;
        f->two.b0 = (1.0 - c) / 2.0 / a0;
        f->two.b1 = (1.0 - c) / a0;
        f->two.b2 = f->two.b0;
        f->two.a1 = -2.0 * c / a0;
        f->two.a2 = (1.0 - alpha) / a0;
    }
    coupling.g = std::tan (pi * vibrato::bandLowHz / rate);
    coupling.g = coupling.g / (1.0 + coupling.g);

    onReset();
}

void Vibrato::clearCircuit() noexcept
{
    for (auto* f : { &before, &after })
    {
        f->one.s = 0.0;
        f->two.z1 = f->two.z2 = 0.0;
    }
    coupling.s = 0.0;
    taken.clear();
    buckets.fill (0.0f);
    turns = 0;
    turnPart = 0.0;
    clockNow = vibrato::restClockHz;
}

void Vibrato::onReset() noexcept
{
    line.clear();
    lfo.phase = 0.0;
    risen = 1.0;
    opened = 1.0;
    clearCircuit();
    circuitPlays = value (pCircuit) > 0.5f;
    dip = 1.0f;
}

float Vibrato::runCircuit (float x, double lfoNow, double depth) noexcept
{
    // In: the coupling capacitor and the filter before the chip.
    const double in = before.run ((double) x - coupling.low ((double) x));
    taken.write ((float) in);

    // The clock turns on by its frequency now. At every whole turn inside this sample the chip takes what the sound
    // was at that moment (between two of our samples) into its next bucket.
    clockNow = vibrato::clockHz (depth, lfoNow);
    const double step = clockNow / sampleRate(), end = turnPart + step;
    const int whole = (int) end;

    for (int j = 1; j <= whole; ++j)
    {
        const double when = ((double) j - turnPart) / step;          // 0 to 1 through this sample
        buckets[(size_t) ((turns + (unsigned) j) & 2047u)] = taken.read (3.0 - when);
    }

    turns += (unsigned) whole;
    turnPart = end - (double) whole;

    // Out: the bucket that went in 512 turns ago, and how far the clock is towards handing on the next. (The chip's
    // output is a staircase and the filter after it rounds the steps off; the steps' own whistle is far above
    // hearing, so the rounded line is drawn straight through the buckets.)
    const unsigned at = turns - (unsigned) vibrato::clockTurns;
    const float y0 = buckets[(size_t) ((at - 1u) & 2047u)], y1 = buckets[(size_t) (at & 2047u)],
                y2 = buckets[(size_t) ((at + 1u) & 2047u)], y3 = buckets[(size_t) ((at + 2u) & 2047u)];
    const float f = (float) turnPart;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);

    return (float) after.run ((double) (((c3 * f + c2) * f + c1) * f + y1));
}

void Vibrato::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double swing = value (pDepth) * 0.01 * 0.0025 * rate;
    const double hz = value (pSpeed);
    const double riseTime = value (pRise);
    const double riseStep = riseTime > 0.0 ? 1.0 / (riseTime * rate) : 1.0;
    const bool wanted = value (pCircuit) > 0.5f;

    if (! wanted && ! circuitPlays && dip == 1.0f)
    {
        // The vibrato of every build before the Circuit switch: these sums are never to change.
        for (int i = 0; i < n; ++i)
        {
            line.write (ch[0][i]);
            if (risen < 1.0)
                risen = std::min (1.0, risen + riseStep);
            const double grown = risen < 1.0 ? swing * risen : swing;      // fully grown: the very sum of every build before
            const float y = line.read ((double) centre + grown * (1.0 + lfo.next (hz, rate)));
            for (int c = 0; c < numCh; ++c)
                ch[c][i] = y;
        }

        opened = 1.0;
        return;
    }

    // The pedal, or the short dip from one to the other. Both keep the first vibrato's line, LFO and straight-line
    // rise going exactly as above, so that switching back finds it as if it had never been left.
    const double depth = value (pDepth) * 0.01;
    const double open = riseTime > 0.0 ? 1.0 - std::exp (-vibrato::riseConstants / (riseTime * rate)) : 1.0;
    const float down = (float) (1.0 / (0.005 * rate)), up = (float) (1.0 / (0.010 * rate));

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];
        line.write (x);
        if (risen < 1.0)
            risen = std::min (1.0, risen + riseStep);
        opened += (1.0 - opened) * open;
        const double wave = lfo.next (hz, rate);
        float y;

        if (circuitPlays)
            y = runCircuit (x, wave, depth * opened);
        else
        {
            const double grown = risen < 1.0 ? swing * risen : swing;
            y = line.read ((double) centre + grown * (1.0 + wave));
        }

        if (wanted != circuitPlays)
        {
            dip = std::max (0.0f, dip - down);

            if (dip == 0.0f)
            {
                circuitPlays = wanted;
                clearCircuit();
            }
        }
        else if (dip < 1.0f)
            dip = std::min (1.0f, dip + up);

        y *= dip;

        for (int c = 0; c < numCh; ++c)
            ch[c][i] = y;
    }
}

} // namespace gigrig::fx
