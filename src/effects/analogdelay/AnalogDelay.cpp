#include "AnalogDelay.h"

namespace gigrig::fx
{

AnalogDelay::AnalogDelay()
{
    pTime     = addParam ("time",     "Time",     "ms", 40.0f, 600.0f, 120.0f, 0.0f);   // glides on its own
    pFeedback = addParam ("feedback", "Fdbk",     "%",  0.0f, 95.0f, 25.0f);
    pMix      = addParam ("mix",      "Mix",      "%",  0.0f, 100.0f, 35.0f);
    pTone     = addParam ("tone",     "Tone",     "",   0.0f, 10.0f, 5.0f);
    pMod      = addParam ("mod",      "Mod",      "",   0.0f, 10.0f, 2.0f);
    pWidth    = addParam ("width",    "Width",    "",   0.0f, 10.0f, 0.0f);    // 27 Dec 2026: 0 = mono, as before
}

void AnalogDelay::onPrepare (double rate, int maxBlock)
{
    line.setMaxSamples ((int) (0.62 * rate) + 64);
    sideLine.prepare ((int) (0.62 * rate) + 64);
    useSide (maxBlock);
    fbHigh.highPass (rate, 90.0);
    fbHighSide.highPass (rate, 90.0);
    lastTone = -1.0f;
    onReset();
}

void AnalogDelay::onReset() noexcept
{
    line.clear();
    inLow.clear(); fbLow.clear(); fbHigh.clear();
    sideLine.reset();
    fbLowSide.clear(); fbHighSide.clear();
    lfo.phase = 0.0;
    delayNow = value (pTime) * 0.001 * sampleRate();
}

void AnalogDelay::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();

    if (value (pTone) != lastTone)
    {
        lastTone = value (pTone);
        const double hz = 1500.0 * std::pow (4.0, lastTone / 10.0);    // 1.5 to 6 kHz: a BBD's darkness
        inLow.lowPass (rate, hz * 1.4);
        fbLow.lowPass (rate, hz);
        fbLowSide.lowPass (rate, hz);
    }

    const double target = value (pTime) * 0.001 * rate;
    const double fb = value (pFeedback) * 0.01;
    const float wet = value (pMix) * 0.01f;
    const double modSamples = value (pMod) * 0.1 * 0.0006 * rate;     // up to 0.6 ms of wobble

    // Width (27 Dec 2026, SideLine.h): the side's work is a second loop after the main one, from what the first noted for each
    // sample, so the main loop is the same instructions at any Width and the mono sound is exactly as before.
    const float width = value (pWidth) * 0.1f;
    double readAt[chunk];
    float fed[chunk];
    float* const side = sideLine.start (width > 0.0f && n <= chunk) ? sideChunk() : nullptr;
    if (sideLine.clearSome())
    {
        fbLowSide.clear();
        fbHighSide.clear();
    }

    for (int i = 0; i < n; ++i)
    {
        // Time glides: at most a quarter faster or slower than real time, so the pitch bend stays musical.
        delayNow += std::clamp (target - delayNow, -0.25, 0.25);

        const double d = delayNow + modSamples * (1.0 + lfo.next (0.45, rate));
        const float back = line.read (d);
        readAt[i & (chunk - 1)] = d;

        float x = ch[0][i];
        float repeat = fbLow.run (back, 0);
        repeat = fbHigh.run (repeat, 0);
        const float filtered = inLow.run (x, 0);
        fed[i & (chunk - 1)] = filtered;
        float in = filtered + (float) fb * repeat;
        in = std::tanh (in * 0.8f) / 0.8f;            // the BBD and its compander running out of room
        if (std::abs (in) < 1.0e-20f) in = 0.0f;
        line.write (in);

        const float out = x + wet * repeat;
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }

    if (side != nullptr)
        for (int i = 0; i < n; ++i)
        {
            const float repeat = fbHighSide.run (fbLowSide.run (sideLine.line.read (readAt[i]), 0), 0);
            float in = fed[i] - (float) fb * repeat;                  // the other way round each time: left, right, left ...
            in = std::tanh (in * 0.8f) / 0.8f;
            if (std::abs (in) < 1.0e-20f) in = 0.0f;
            sideLine.line.write (in);
            side[i] = width * wet * repeat;
        }
}

} // namespace gigrig::fx
