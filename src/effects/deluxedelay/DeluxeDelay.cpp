#include "DeluxeDelay.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

DeluxeDelay::DeluxeDelay()
{
    // Ids never change: they are saved in presets and songs. New settings go at the end.
    // The names are the pedal's own; its knobs carry no figures, so each runs 0 to 10 and Delay is in milliseconds.
    pLevel    = addParam ("level",    "Level",          "", 0.0f, 10.0f, 5.0f, 0.0f);          // its own slow glide, below
    pBlend    = addParam ("blend",    "Blend",          "", 0.0f, 10.0f, 5.0f);
    pFeedback = addParam ("feedback", "Feedback",       "", 0.0f, 10.0f, 3.0f);
    pDelay    = addParam ("delay",    "Delay",          "ms", 30.0f, 550.0f, 300.0f, 0.0f);         // the clock's own glide, below
    pDepth    = addParam ("depth",    "Chorus/Vibrato", "", 0.0f, 10.0f, 0.0f);
    pMode     = addChoice ("mode",    "Mode", { "Chorus", "Vibrato" }, 0);
    pFollow   = addToggle ("follow",  "Sync", false);
    pDivision = addChoice ("division", "Div", sync::names(), 0);
}

double DeluxeDelay::targetTime() const noexcept
{
    if (value (pFollow) > 0.5f && tempo() > 20.0)
    {
        // A note value longer than the pedal can hold is halved until it fits.
        double t = sync::beats ((int) std::lround (value (pDivision))) * 60.0 / tempo();
        while (t > longest) t *= 0.5;
        return std::max (shortest, t);
    }

    return std::clamp ((double) value (pDelay) * 0.001, shortest, longest);
}

void DeluxeDelay::onPrepare (double rate, int)
{
    line.setMaxSamples ((int) (longest * 1.1 * rate) + 1024);
    thin.highPass (rate, 70.0);
    onReset();
}

void DeluxeDelay::onReset() noexcept
{
    line.clear();
    for (auto& f : before) f.clear();
    for (auto& f : after) f.clear();
    thin.clear();
    wobble.phase = 0.0;
    timeNow = targetTime();
    rateNow = value (pMode) > 0.5f ? vibratoHz : chorusHz;
    level = 0.0f;
    levelNow = value (pLevel);
    lastCut = -1.0f;
}

void DeluxeDelay::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double target = targetTime();
    const double glide = 1.0 - std::exp (-1.0 / (0.12 * rate));        // a knob turned by hand: the pitch bends, it does not jump
    const double mostPerSample = 0.5 / rate;

    // The filters follow the clock: 4.2 kHz at the shortest delay down to 2.3 kHz at the longest.
    const float cut = (float) (4200.0 - 1900.0 * std::sqrt ((timeNow - shortest) / (longest - shortest)));
    if (std::abs (cut - lastCut) > 8.0f)
    {
        lastCut = cut;
        const double c = std::min (0.4 * rate, (double) cut);
        before[0].lowPass (rate, c, 0.54); before[1].lowPass (rate, c, 1.31);       // fourth order, flat to the corner
        after[0].lowPass (rate, c, 0.54);  after[1].lowPass (rate, c * 1.15, 0.9);
    }

    // Level: 5 is as it comes, 10 is 14 dB harder into the chain, 0 is 14 dB softer. The echo comes out as loud as
    // it went in until the chain runs out of room.
    const float levelGlide = (float) (1.0 - std::exp (-1.0 / (0.08 * rate)));
    const float room = 0.45f;                                                       // where the chain starts to bend
    const float fb = value (pFeedback) * 0.118f;                                    // once round at full strength at about 8.5
    const float blend = value (pBlend) * 0.1f;
    const float dry = std::min (1.0f, 2.0f * (1.0f - blend)), wetGain = std::min (1.0f, 2.0f * blend);
    const bool vibrato = value (pMode) > 0.5f;
    const double depth = (double) value (pDepth) * 0.1 * (vibrato ? 0.0022 : 0.0135);  // a share of the delay: about 30 and 40 cents at full
    const double rateGlide = 1.0 - std::exp (-1.0 / (0.05 * rate));
    const float meterGlide = (float) (1.0 - std::exp (-1.0 / (0.05 * rate)));

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];

        // What is in the chain was written at the old Level, so Level glides: a jump of the knob swells, it never steps.
        levelNow += levelGlide * (value (pLevel) - levelNow);
        const float inGain = dbToGain ((levelNow - 5.0f) * 2.8f);
        timeNow += std::clamp ((target - timeNow) * glide, -mostPerSample, mostPerSample);
        rateNow += rateGlide * ((vibrato ? vibratoHz : chorusHz) - rateNow);
        const double at = timeNow * rate * (1.0 + depth * wobble.next (rateNow, rate));

        float echo = line.read (std::max (2.0, at));
        echo = after[1].run (after[0].run (echo, 0), 0);
        if (std::abs (echo) < 1.0e-20f) echo = 0.0f;

        // Into the chain: the preamp, the repeats, the filter, and the chain's own soft ceiling. The second
        // harmonic of the lean is the pedal's warmth; the ceiling is what holds a runaway in hand.
        float in = inGain * before[1].run (before[0].run (thin.run (x + fb * echo, 0), 0), 0);
        if (std::abs (in) < 1.0e-20f) in = 0.0f;
        level += meterGlide * (std::abs (in) - level);
        line.write (room * std::tanh (in / room + 0.08f * in * in / (room * room + in * in)) / inGain);   // kept at the level it will come out at, so a turn of Level never steps what is already in the chain

        const float out = dry * x + wetGain * echo;
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }

    // The OVERLOAD lamp: 0 dB is where the chain starts to bend.
    setMeter (std::min (6.0f, gainToDb (level / (0.7f * room))));
}

} // namespace gigrig::fx
