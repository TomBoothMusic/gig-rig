#include "TubeScreamer.h"
#include "../Shapers.h"

#include <algorithm>

namespace gigrig::fx
{

namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr double dipSeconds = 0.004;        // down, and the same back up
}

// ---------------------------------------------------------------------------------------------------------------
// The tone stage, part by part (the published schematic's values).

double TubeScreamer::toneTaper (double k) noexcept
{
    // The pedal's Tone pot is neither linear nor logarithmic: its track is a logarithmic one from each end, meeting
    // in the middle, so it changes slowly near both ends and quickly through the middle of the turn. The circuit
    // needs that: the wiper's network only does anything within a kilohm or two of either end, and on a linear pot
    // the whole of the knob's work would be crowded into its last tenth each way. The pot's own curve is not
    // published; this one (each half a logarithmic track with a tenth of its resistance at its half way) is ours.
    constexpr double a = 4.3944;
    const auto half = [] (double x) { return (std::exp (a * x) - 1.0) / (std::exp (a) - 1.0); };
    k = std::clamp (k, 0.0, 1.0);
    return k <= 0.5 ? 0.5 * half (2.0 * k) : 1.0 - 0.5 * half (2.0 * (1.0 - k));
}

void TubeScreamer::describeTone (circuit::Net& net, double wiper, double rate)
{
    // 1 in (the clipping stage's output), 2 the second amplifier's + input, 3 its - input, 4 the Tone pot's wiper,
    // 5 between the 220 ohms and its capacitor, 6 the amplifier's output. Tone up moves the wiper toward the - input.
    net.begin (6);
    net.input (1);
    net.output (6);
    net.resistor (1, 2, 1.0e3);                                              // 1k from the clipping stage
    net.capacitor (2, 0, 0.22e-6, circuit::warp (723.4, rate));              // 0.22 uF: with the 1k, 723 Hz
    net.resistor (2, 0, 10.0e3);                                             // 10k to the bias
    net.resistor (2, 4, std::max (wiper * 20.0e3, 1.0));                     // the Tone pot, 20k, + input side
    net.resistor (4, 3, std::max ((1.0 - wiper) * 20.0e3, 1.0));             // ... and - input side
    net.resistor (4, 5, 220.0);
    net.capacitor (5, 0, 0.22e-6, circuit::warp (3288.0, rate));             // with the 220 ohms: 3.3 kHz
    net.resistor (6, 3, 1.0e3);                                              // feedback
    net.amp (2, 3, 6);
}

void TubeScreamer::describeOutput (circuit::Net& net)
{
    // 1 in, 2 the top of the Level pot (100k) after the 1 uF capacitor.
    net.begin (2);
    net.input (1);
    net.output (2);
    net.capacitor (1, 2, 1.0e-6);
    net.resistor (2, 0, 100.0e3);
}

std::complex<double> TubeScreamer::toneResponse (double hz, double toneKnob)
{
    circuit::Net tone, out;
    describeTone (tone, toneTaper (toneKnob), 1.0e9);       // no correction: the true circuit
    describeOutput (out);
    return tone.response (hz) * out.response (hz);
}

// ---------------------------------------------------------------------------------------------------------------

TubeScreamer::TubeScreamer()
{
    pDrive = addParam ("drive", "Drive", "", 0.0f, 10.0f, 5.0f);
    pTone  = addParam ("tone",  "Tone",  "", 0.0f, 10.0f, 5.0f);
    pLevel = addParam ("level", "Level", "dB", -24.0f, 12.0f, 0.0f);
    pLow   = addParam ("low",   "Low end", "", 0.0f, 10.0f, 0.0f);
    pCircuit = addToggle ("circuit", "Circuit", false);     // off: the tone stage of every build before 30 Dec 2026
}

void TubeScreamer::onPrepare (double rate, int maxBlock)
{
    os.prepare (rate, maxBlock);
    dipStep = (float) (1.0 / std::max (1.0, dipSeconds * rate));
    byCircuit = value (pCircuit) >= 0.5f;
    dip = 1.0f;
    dipping = 0;
    update();
    toneNet.clear();
    outNet.clear();
}

void TubeScreamer::onReset() noexcept
{
    os.clear();
    clipHp.clear(); clipLp.clear(); fixedLp.clear(); toneShelf.clear(); outHp.clear();
    toneNet.clear(); outNet.clear();
    byCircuit = value (pCircuit) >= 0.5f;
    dip = 1.0f;
    dipping = 0;
}

void TubeScreamer::update()
{
    const double rate = sampleRate(), inner = rate * os.getFactor();
    const double drive = value (pDrive) / 10.0;

    // Drive pot 0 to 500k (audio taper) plus 51k, over the 4.7k to ground.
    const double rDrive = 51.0e3 + 500.0e3 * std::pow (drive, 2.2);
    gain = (float) (rDrive / 4.7e3);

    const double corner = 720.0 - 470.0 * (value (pLow) / 10.0);
    clipHp.highPass (inner, corner);
    clipLp.lowPass (inner, 1.0 / (2.0 * 3.14159265 * rDrive * 51.0e-12));   // the 51 pF across the drive pot

    fixedLp.lowPass (rate, 723.0 * 4.0);   // the 1k/0.22 uF network sits in a feedback loop: about 3 kHz overall
    const double tone = value (pTone) / 10.0;
    toneShelf.highShelf (rate, 1200.0, -14.0 + 20.0 * tone, 0.8);
    outHp.highPass (rate, 30.0);

    // Make-up so the level knob at 0 dB is about as loud as the pedal off, at the middle settings.
    level = dbToGain (value (pLevel)) * 0.27f;

    // The circuit tone stage: worked out only while it is the one playing (or about to be).
    if (byCircuit || value (pCircuit) >= 0.5f)
    {
        describeTone (toneNet, toneTaper (tone), inner);
        toneNet.finish (1.0 / inner);
        describeOutput (outNet);
        outNet.finish (1.0 / rate);
    }
}

void TubeScreamer::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
        update();

    if (! byCircuit)
    {
        for (int c = 0; c < numCh; ++c)
        {
            float* x = ch[c];
            float* u = os.up (x, n, c);
            const int m = n * os.getFactor();

            for (int i = 0; i < m; ++i)
            {
                const float v = u[i] * 2.0f;                        // to "volts"
                const float boosted = clipLp.run (clipHp.run (v, c) * gain, c);
                u[i] = v + shape::diodePair (boosted, 0.55f);       // clean underneath plus the clipped mids
            }

            os.down (x, n, c);

            for (int i = 0; i < n; ++i)
            {
                float y = fixedLp.run (x[i], c);
                y = toneShelf.run (y, c);
                x[i] = outHp.run (y, c) * 0.5f * level;
            }
        }
    }
    else
    {
        // The circuit's tone stage. It follows the clipping stage at the inner rate (it bends nothing, so it may
        // come before the way back down as well as after, and up there it needs no correction to sit where the
        // real one does); the Level pot's capacitor after it at the rig's rate.
        const int channels = std::min (numCh, 2);
        for (int c = 0; c < channels; ++c)
        {
            float* x = ch[c];
            float* u = os.up (x, n, c);
            const int m = n * os.getFactor();

            for (int i = 0; i < m; ++i)
            {
                const float v = u[i] * 2.0f;
                const float boosted = clipLp.run (clipHp.run (v, c) * gain, c);
                u[i] = (float) toneNet.tick (c, v + shape::diodePair (boosted, 0.55f));
            }

            os.down (x, n, c);

            for (int i = 0; i < n; ++i)
                x[i] = (float) (outNet.tick (c, x[i]) * 0.5 * level);
        }
        toneNet.settle();
        outNet.settle();
        for (int c = channels; c < numCh; ++c)
            std::copy (ch[0], ch[0] + n, ch[c]);
    }

    // A change of the Circuit switch: the road that was playing fades down over a few milliseconds, the roads are
    // swapped in the silence with the new one's filters empty, and it fades back up. Steady, none of this is run:
    // the old road's samples are the ones it always gave.
    const bool wanted = value (pCircuit) >= 0.5f;
    if (dipping == 0 && wanted != byCircuit)
        dipping = 1;
    if (dipping != 0)
    {
        for (int i = 0; i < n; ++i)
        {
            if (dipping == 1)
            {
                dip -= dipStep;
                if (dip <= 0.0f)
                {
                    dip = 0.0f;
                    dipping = 2;
                    byCircuit = wanted;
                    fixedLp.clear(); toneShelf.clear(); outHp.clear();
                    toneNet.clear(); outNet.clear();
                    update();
                    // The rest of this piece was worked by the road just left: it is silent, and the new road
                    // starts with the next piece.
                    for (int c = 0; c < numCh; ++c)
                        std::fill (ch[c] + i, ch[c] + n, 0.0f);
                    break;
                }
            }
            else
            {
                dip = std::min (1.0f, dip + dipStep);
                if (dip >= 1.0f)
                    dipping = 0;
            }
            for (int c = 0; c < numCh; ++c)
                ch[c][i] *= dip;
        }
    }
}

} // namespace gigrig::fx
