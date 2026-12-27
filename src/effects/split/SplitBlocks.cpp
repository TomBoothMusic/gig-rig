#include "SplitBlocks.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

SplitJoin::SplitJoin()
{
    pBlend = addParam ("blend", "Blend", "%", 0.0f, 100.0f, 50.0f);
    pAlign = addParam ("align", "Align", "ms", -maxAlignMs, maxAlignMs, 0.0f);
}

void SplitJoin::extras (int diDelay, int ampDelay, int alignSamples, int& extraDi, int& extraAmp) noexcept
{
    const int x = alignSamples + ampDelay - diDelay;
    extraDi = std::max (0, x);
    extraAmp = std::max (0, -x);
}

int SplitJoin::alignSamplesSet() const noexcept
{
    return (int) std::lround (getParam (pAlign) * 0.001 * sampleRate());
}

void SplitJoin::onPrepare (double rate, int maxBlock)
{
    // Room for the longest line-up: a capture's or a filter's delay is a few hundred samples at most; Align adds 5 ms.
    ringSize = (int) std::ceil (rate * 0.050) + std::max (16, maxBlock) + 1;
    ringDi.assign ((size_t) ringSize, 0.0f);
    ringAmp.assign ((size_t) ringSize, 0.0f);
    fadeLen = std::max (1, (int) std::lround (rate * 0.010));
    onReset();
}

void SplitJoin::onReset() noexcept
{
    std::fill (ringDi.begin(), ringDi.end(), 0.0f);
    std::fill (ringAmp.begin(), ringAmp.end(), 0.0f);
    write = 0;
    fade = 0;
    primed = false;
}

void SplitJoin::joinWith (const float* d, int diDelay, int ampDelay) noexcept
{
    di = d;
    diAt = 0;
    sideDi = diDelay;
    sideAmp = ampDelay;
}

void SplitJoin::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (di == nullptr || numCh < 1)
        return;                                 // no DI side: the amp side passes through

    const float* d = di + diAt;
    diAt += n;

    int wantDi = 0, wantAmp = 0;
    extras (sideDi, sideAmp, (int) std::lround (value (pAlign) * 0.001 * sampleRate()), wantDi, wantAmp);
    wantDi = std::min (wantDi, ringSize - 1);
    wantAmp = std::min (wantAmp, ringSize - 1);

    if (! primed)
    {
        nowDi = wasDi = wantDi;
        nowAmp = wasAmp = wantAmp;
        primed = true;
    }
    else if (fade == 0 && (wantDi != nowDi || wantAmp != nowAmp))
    {
        // A side's delay moved (an effect switched, Align turned): fade from the old line-up to the new over 10 ms.
        wasDi = nowDi;
        wasAmp = nowAmp;
        nowDi = wantDi;
        nowAmp = wantAmp;
        fade = fadeLen;
    }

    float* a = ch[0];
    const float blend = value (pBlend) * 0.01f;

    for (int i = 0; i < n; ++i)
    {
        ringDi[(size_t) write] = d[i];
        ringAmp[(size_t) write] = a[i];

        const auto at = [this] (const std::vector<float>& r, int back) { int k = write - back; if (k < 0) k += ringSize; return r[(size_t) k]; };
        float dv = at (ringDi, nowDi), av = at (ringAmp, nowAmp);

        if (fade > 0)
        {
            const float t = (float) fade / (float) fadeLen;     // 1 = all old, falling to 0
            dv += (at (ringDi, wasDi) - dv) * t;
            av += (at (ringAmp, wasAmp) - av) * t;
            --fade;
        }

        a[i] = av * blend + dv * (1.0f - blend);   // Blend 100 is the amp side to the last sample, 0 the DI side
        if (++write == ringSize)
            write = 0;
    }

    for (int c = 1; c < numCh; ++c)
        std::copy (a, a + n, ch[c]);
}

} // namespace gigrig::fx
