#include "Vibrato.h"

#include <algorithm>

namespace gigrig::fx
{

Vibrato::Vibrato()
{
    pSpeed = addParam ("speed", "Speed", "Hz", 0.5f, 10.0f, 5.0f);
    pDepth = addParam ("depth", "Depth", "%",  0.0f, 100.0f, 40.0f);
    pRise  = addParam ("rise",  "Rise Time", "s", 0.0f, 5.0f, 0.0f, 0.0f);     // only add ids after this one
}

void Vibrato::onPrepare (double rate, int)
{
    centre = (int) std::lround (0.0005 * rate);            // half a millisecond at the least, swinging up to 5 ms later
    line.setMaxSamples ((int) (0.008 * rate) + 16);
    onReset();
}

void Vibrato::onReset() noexcept
{
    line.clear();
    lfo.phase = 0.0;
    risen = 1.0;
}

void Vibrato::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double swing = value (pDepth) * 0.01 * 0.0025 * rate;
    const double hz = value (pSpeed);
    const double riseTime = value (pRise);
    const double riseStep = riseTime > 0.0 ? 1.0 / (riseTime * rate) : 1.0;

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
}

} // namespace gigrig::fx
