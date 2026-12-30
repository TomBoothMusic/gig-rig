#include "WaveTrem.h"

namespace gigrig::fx
{

namespace wavetrem
{
    double audioLaw (double turn) noexcept
    {
        turn = std::clamp (turn, 0.0, 1.0);
        return (std::pow (81.0, turn) - 1.0) / 80.0;
    }

    double hertzAt (double rateKnob) noexcept
    {
        // The Rate pot is a divider on the comparator's output, with 10k under it, feeding the integrator's 56k: the
        // current into the timing capacitor is the divider's voltage over 56k plus the divider's own resistance.
        const double turn = std::clamp (rateKnob / 10.0, 0.0, 1.0);
        const double above = ratePotOhms * (1.0 - turn), below = ratePotOhms * turn + rateStopOhms;
        const double volts = comparatorSwing * below / (above + below);
        const double amps = volts / (integratorOhms + above * below / (above + below));
        const double voltsPerSecond = amps / timingFarads;
        return voltsPerSecond / (2.0 * (triangleHigh - triangleLow));
    }

    double waveGainAt (double waveKnob) noexcept
    {
        return (waveStopOhms + wavePotOhms * audioLaw (waveKnob / 10.0)) / waveInOhms;
    }

    double waveVolts (double triangleVolts, double waveGain) noexcept
    {
        const double stage = std::clamp (middleVolts - waveGain * (triangleVolts - middleVolts), ampLowVolts, ampHighVolts);
        return placeVolts * (1.0 + shrink) - shrink * stage;
    }

    namespace
    {
        // The Depth pot between the steady line and the oscillator's output, seen from its wiper.
        double depthOhms (double depthKnob) noexcept
        {
            const double turn = std::clamp (depthKnob / 10.0, 0.0, 1.0);
            return depthPotOhms * turn * (1.0 - turn);
        }
    }

    double controlVolts (double oscillatorVolts, double depthKnob) noexcept
    {
        const double turn = std::clamp (depthKnob / 10.0, 0.0, 1.0);
        const double wiper = steadyVolts + turn * (oscillatorVolts - steadyVolts);
        return (wiper - middleVolts) * controlLeakOhms / (controlLeakOhms + controlOhms + depthOhms (depthKnob));
    }

    double controlSeconds (double depthKnob) noexcept
    {
        const double series = controlOhms + depthOhms (depthKnob);
        return controlFarads * series * controlLeakOhms / (series + controlLeakOhms);
    }

    double levelFor (double control) noexcept
    {
        return followers * std::max (control, 0.0) / cellVolts * backOhms / inOhms;
    }

    double lowCutHz() noexcept      { return 1.0 / (2.0 * 3.14159265358979323846 * lowCutFarads * lowCutOhms); }
}

WaveTrem::WaveTrem()
{
    pRate  = addParam ("rate",  "Rate",  "", 0.0f, 10.0f, 5.0f);
    pWave  = addParam ("wave",  "Wave",  "", 0.0f, 10.0f, 5.0f);
    pDepth = addParam ("depth", "Depth", "", 0.0f, 10.0f, 5.0f);
    pLevel = addParam ("level", "Level", "dB", -12.0f, 12.0f, 0.0f);    // ours: the pedal has no level knob
}

void WaveTrem::onPrepare (double rate, int)
{
    lowCut.highPass (rate, wavetrem::lowCutHz());
    inCut.highPass (rate, wavetrem::inCutHz);
    onReset();
}

void WaveTrem::onReset() noexcept
{
    // The triangle starts at its top, where the level is highest: no dip when it is switched on.
    triangle = wavetrem::triangleHigh;
    direction = -1.0;
    settled = false;
    lowCut.clear();
    inCut.clear();
}

void WaveTrem::processChunk (float* const* ch, int numCh, int n) noexcept
{
    using namespace wavetrem;
    const double rate = sampleRate();
    const double depth = value (pDepth), gain = waveGainAt (value (pWave));
    const double step = hertzAt (value (pRate)) * 2.0 * (triangleHigh - triangleLow) / rate;    // volts a sample
    const double follow = 1.0 - std::exp (-1.0 / (controlSeconds (depth) * rate));
    const double out = dbToGain (value (pLevel));

    if (! settled)
    {
        control = controlVolts (waveVolts (triangle, gain), depth);
        settled = true;
    }

    for (int i = 0; i < n; ++i)
    {
        triangle += direction * step;
        if (triangle >= triangleHigh)       { triangle = 2.0 * triangleHigh - triangle; direction = -1.0; }
        else if (triangle <= triangleLow)   { triangle = 2.0 * triangleLow - triangle;  direction = 1.0; }

        control += follow * (controlVolts (waveVolts (triangle, gain), depth) - control);
        const float level = (float) (levelFor (control) * out);

        for (int c = 0; c < numCh; ++c)
            ch[c][i] = lowCut.run (inCut.run (ch[c][i], c), c) * level;
    }
}

} // namespace gigrig::fx
