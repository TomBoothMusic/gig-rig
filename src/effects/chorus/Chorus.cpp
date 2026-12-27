#include "Chorus.h"

namespace gigrig::fx
{

Chorus::Chorus()
{
    pSpeed = addParam ("speed", "Speed", "Hz", 0.1f, 5.0f, 0.8f);
    pDepth = addParam ("depth", "Depth", "%",  0.0f, 100.0f, 50.0f);
    pMix   = addParam ("mix",   "Mix",   "%",  0.0f, 100.0f, 50.0f);
    pWidth = addParam ("width", "Width", "",   0.0f, 10.0f, 0.0f);       // 27 Dec 2026: 0 = mono, as before
}

void Chorus::onPrepare (double rate, int maxBlock)
{
    line.setMaxSamples ((int) (0.02 * rate) + 16);
    dark.lowPass (rate, 7000.0);
    darkSide.lowPass (rate, 7000.0);
    useSide (maxBlock);
    onReset();
}

void Chorus::onReset() noexcept
{
    line.clear();
    dark.clear();
    darkSide.clear();
    sideWas = false;
    lfo.phase = 0.0;
}

void Chorus::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double base = 0.008 * rate;
    const double swing = value (pDepth) * 0.01 * 0.003 * rate;
    const double hz = value (pSpeed);
    const float wet = value (pMix) * 0.01f;
    const float width = value (pWidth) * 0.1f;
    float apart[chunk];
    float* const side = width > 0.0f && n <= chunk ? sideChunk() : nullptr;
    if (side == nullptr && sideWas)
        darkSide.clear();
    sideWas = side != nullptr;

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];
        line.write (x);
        const double s = lfo.next (hz, rate);
        // A second voice a third of a cycle behind, for width in mono.
        const double s2 = std::sin ((lfo.phase + 1.0 / 3.0) * 6.283185307179586);
        const float a = line.read (base + swing * s), b = line.read (base * 1.3 + swing * s2);
        const float voices = 0.5f * (a + b);
        apart[i & (chunk - 1)] = a - b;
        const float y = x * (asSend ? 1.0f : 1.0f - 0.5f * wet) + dark.run (voices, 0) * wet;
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = y;
    }

    // The side work in a loop of its own, so the mono sound is the same instructions at any Width.
    if (side != nullptr)
        for (int i = 0; i < n; ++i)
            side[i] = width * wet * 0.5f * darkSide.run (apart[i], 0);
}

} // namespace gigrig::fx
