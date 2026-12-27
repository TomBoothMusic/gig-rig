#include "DelayProcessor.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    constexpr double longestSeconds = 2.4;          // the figure in the window goes this far, as the unit's does
    constexpr double memorySeconds = 5.3;           // what the memory holds at the slowest clocks
}

double DelayProcessor::multiplier (double manual, double depth, double sweep) noexcept
{
    const double d = std::clamp (depth, 0.0, 10.0) * 0.1;
    return std::clamp (1.0 + (1.0 - d) * (std::clamp (manual, 0.5, 1.5) - 1.0) + d * 0.5 * std::clamp (sweep, -1.0, 1.0), 0.5, 1.5);
}

DelayProcessor::DelayProcessor()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings go at the end.
    // Names and scales are the unit's own (its owner's manual, "Controls and indicators").
    pInput    = addParam ("input",     "Input",      "",   0.0f, 10.0f, 5.0f);
    pFeedback = addParam ("feedback",  "Feedback",   "",   0.0f, 10.0f, 3.0f);
    pFbInv    = addToggle ("fbinv",    "Fdbk Inv", false);
    pHiCut    = addToggle ("hicut",    "Hi Cut", false);
    pMix      = addParam ("mix",       "Output Mix", "%",  0.0f, 100.0f, 30.0f);
    pDlyInv   = addToggle ("dlyinv",   "Dly Inv", false);
    pTime     = addParam ("time",      "Delay",      "ms", 1.0f, 2400.0f, 375.0f, 0.0f);       // crossfades on its own
    pX2       = addToggle ("x2",       "X2", false);
    pRpt      = addToggle ("rpt",      "Inf Rpt", false);
    pManual   = addParam ("manual",    "Manual",     "x",  0.5f, 1.5f, 1.0f, 0.0f);            // glides by itself, below
    pDepth    = addParam ("depth",     "Depth",      "",   0.0f, 10.0f, 0.0f);
    pWaveform = addParam ("waveform",  "Waveform",   "",   0.0f, 10.0f, 0.0f);
    pRate     = addParam ("rate",      "Rate",       "Hz", 0.1f, 10.0f, 1.0f);
    pFollow   = addToggle ("follow",   "Sync", false);
    pDivision = addChoice ("division", "Div", sync::names(), 0);
    pWidth    = addParam ("width",     "Width",      "",   0.0f, 10.0f, 0.0f);
}

double DelayProcessor::wantedTicks() const noexcept
{
    const double s = sync::seconds (value (pFollow) > 0.5f, tempo(), (int) std::lround (value (pDivision)), value (pTime));
    return std::clamp (s, 0.001, longestSeconds) * sampleRate();
}

void DelayProcessor::onPrepare (double rate, int maxBlock)
{
    int size = 1;
    while (size < (int) (memorySeconds * rate))
        size <<= 1;
    memory.assign ((size_t) size, 0.0f);
    sideMemory.assign ((size_t) size, 0.0f);
    counts.assign ((size_t) size, 0.0);
    mask = size - 1;
    useSide (maxBlock);

    // As if the clock had always run at its ordinary speed over silence.
    for (int k = 0; k < size; ++k)
        counts[(size_t) k] = (double) k;
    written = size;
    count = (double) (size - 1);
    onReset();
}

void DelayProcessor::onReset() noexcept
{
    // A reset may run on the sound thread (a chain coming back from off), so it clears nothing: the memory is
    // megabytes. Every sample written before now reads as silence, and the clock's counts carry on from where
    // they were (still rising, which is all the readers need).
    silentBefore = written;

    manualNow = value (pManual);
    clockNow = (value (pX2) > 0.5f ? 0.5 : 1.0) / multiplier (manualNow, value (pDepth), 0.0);
    ticks = nextTicks = wantedTicks();
    find (reader, count - ticks);
    next = reader;
    fade = 0.0f; fading = false;
    held = releasing = false; holdNow = 0.0f; holdAt = 0.0; gate = 1.0f;

    for (auto* band : { inBand, outBand, sideInBand, sideOutBand })
        for (int k = 0; k < 2; ++k)
            band[k].clear();
    cut.clear(); sideCut.clear();
    lastBand = -1.0;
    back = sideBack = 0.0f;
    sideOn = false; sideClear = -1;
    lfo.phase = 0.0;
    envelope = level = 0.0f;
    invNow = value (pDlyInv) > 0.5f ? -1.0f : 1.0f;
    fbInvNow = value (pFbInv) > 0.5f ? -1.0f : 1.0f;
    cutNow = value (pHiCut) > 0.5f ? 1.0f : 0.0f;
}

void DelayProcessor::find (Reader& r, double want) const noexcept
{
    std::int64_t lo = written - (std::int64_t) mask + 4, hi = written - 3;

    while (hi - lo > 1)
    {
        const std::int64_t mid = (lo + hi) / 2;
        if (counts[(size_t) (mid & mask)] <= want) lo = mid; else hi = mid;
    }

    r.at = lo;
    follow (r, want);
}

void DelayProcessor::follow (Reader& r, double want) const noexcept
{
    const std::int64_t lo = written - (std::int64_t) mask + 4, hi = written - 3;
    r.at = std::clamp (r.at, lo, hi);
    int steps = 0;

    while (r.at < hi && counts[(size_t) ((r.at + 1) & mask)] <= want)
        if (++r.at, ++steps > 64) { steps = -1; break; }

    if (steps >= 0)
        while (r.at > lo && counts[(size_t) (r.at & mask)] > want)
            if (--r.at, ++steps > 64) { steps = -1; break; }

    if (steps < 0)
    {
        // Too far to walk (the figure in the window changed, or a held phrase came round): search for it.
        std::int64_t a = lo, b = hi;
        while (b - a > 1)
        {
            const std::int64_t mid = (a + b) / 2;
            if (counts[(size_t) (mid & mask)] <= want) a = mid; else b = mid;
        }
        r.at = a;
    }

    const double c0 = counts[(size_t) (r.at & mask)], c1 = counts[(size_t) ((r.at + 1) & mask)];
    r.frac = c1 > c0 ? std::clamp ((want - c0) / (c1 - c0), 0.0, 1.0) : 0.0;
}

float DelayProcessor::take (const std::vector<float>& from, const Reader& r) const noexcept
{
    const auto at = [this, &from] (std::int64_t k) noexcept { return k >= silentBefore ? from[(size_t) (k & mask)] : 0.0f; };
    const float y0 = at (r.at - 1), y1 = at (r.at), y2 = at (r.at + 1), y3 = at (r.at + 2);
    const float f = (float) r.frac;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + y1;
}

void DelayProcessor::setBand (double clock) noexcept
{
    // The unit's converters run at the clock's speed, so its bandwidth follows the clock: 16 kHz at full speed, 6 kHz at half (X2).
    const double rate = sampleRate();
    const double hz = std::min (0.45 * rate, 16000.0 * std::pow (std::clamp (clock, 0.2, 2.5), 1.4));

    if (lastBand > 0.0 && std::abs (hz - lastBand) < 0.02 * lastBand)
        return;

    lastBand = hz;
    const double q[2] { 0.5412, 1.3066 };       // four poles, as flat as can be
    for (int k = 0; k < 2; ++k)
    {
        inBand[k].lowPass (rate, hz, q[k]);
        for (auto* other : { outBand, sideInBand, sideOutBand })
        {
            other[k].b0 = inBand[k].b0; other[k].b1 = inBand[k].b1; other[k].b2 = inBand[k].b2;
            other[k].a1 = inBand[k].a1; other[k].a2 = inBand[k].a2;
        }
    }
}

void DelayProcessor::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();

    if (lastBand < 0.0)
    {
        cut.lowPass (rate, 6000.0);
        sideCut.b0 = cut.b0; sideCut.b1 = cut.b1; sideCut.a1 = cut.a1;
    }

    setBand (clockNow);

    // The figure in the window: a new one is crossfaded to over 30 ms, as two readers of the one memory.
    const double wanted = wantedTicks();
    if (! fading && ! held && std::abs (wanted - ticks) > 0.5)
    {
        nextTicks = wanted;
        find (next, count - nextTicks);
        fade = 0.0f;
        fading = true;
    }

    // INF RPT: what the delay was about to play is what is held, so the phrase carries straight on.
    const bool holdWanted = value (pRpt) > 0.5f;
    if (holdWanted && ! held)
    {
        if (fading) { reader = next; ticks = nextTicks; fading = false; }
        held = true;
        holdFrom = count - ticks;
        holdLength = std::max (8.0, ticks);
        holdAt = 0.0;
        holdNow = 1.0f;
        gate = 1.0f;
        releasing = false;
    }
    else if (! holdWanted && held)
        releasing = true;                   // faded down over a few ms, then the echo comes back up
    else if (holdWanted && held)
        releasing = false;

    const float inGain = dbToGain ((value (pInput) - 5.0f) * (value (pInput) >= 5.0f ? 2.4f : 0.8f));
    const float ceiling = 0.9f / inGain;                            // where the input limiter holds the sound
    const float fb = value (pFeedback) * 0.1f;
    const float mix = value (pMix) * 0.01f;
    const double base = value (pX2) > 0.5f ? 0.5 : 1.0;
    // MANUAL moves the clock with a little weight (about a sixth of a second): a knob thrown from end to end bends the
    // pitch of what is in the memory as a hand's turn would, and never slams it three times higher in one step.
    const double manualWant = value (pManual), manualGlide = 1.0 - std::exp (-1.0 / (0.15 * rate)), depth = value (pDepth);
    const double shape = value (pWaveform) * 0.1, hz = value (pRate);
    const double clockGlide = 1.0 - std::exp (-1.0 / (0.001 * rate));
    const float quick = (float) (1.0 - std::exp (-1.0 / (0.005 * rate)));
    const float up = (float) (1.0 - std::exp (-1.0 / (0.005 * rate))), down = (float) (1.0 - std::exp (-1.0 / (0.15 * rate)));
    const float meterGlide = (float) (1.0 - std::exp (-1.0 / (0.1 * rate)));
    const float fadeStep = (float) (1.0 / (0.03 * rate)), gateStep = (float) (1.0 / (0.004 * rate));
    const float invWant = value (pDlyInv) > 0.5f ? -1.0f : 1.0f, fbInvWant = value (pFbInv) > 0.5f ? -1.0f : 1.0f, cutWant = value (pHiCut) > 0.5f ? 1.0f : 0.0f;
    const double edge = std::min (0.005 * rate, holdLength * 0.25);

    // Width: a second memory, fed back upside down, read where the first is read.
    const float width = value (pWidth) * 0.1f;
    if (sideClear >= 0)
    {
        const int a = sideClear, b = std::min (sideClear + 8192, mask + 1);
        std::fill (sideMemory.begin() + a, sideMemory.begin() + b, 0.0f);
        sideClear = b > mask ? -1 : b;
        if (sideClear < 0)
        {
            for (int k = 0; k < 2; ++k) { sideInBand[k].clear(); sideOutBand[k].clear(); }
            sideCut.clear();
            sideBack = 0.0f;
        }
    }

    if (width > 0.0f && n <= chunk && sideClear < 0)
        sideOn = true;
    else if (sideOn)
    {
        sideOn = false;
        sideClear = 0;
    }

    float* const side = sideOn ? sideChunk() : nullptr;

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];

        // The sweep: sine, the playing's envelope, or a square wave, blended by WAVEFORM.
        const double sine = lfo.next (hz, rate), square = sine >= 0.0 ? 1.0 : -1.0;
        const float loud = std::abs (x + fb * back);
        envelope += (loud > envelope ? up : down) * (loud - envelope);
        const double env = std::clamp ((double) envelope / 0.3, 0.0, 1.0);
        const double sweep = shape < 0.5 ? (1.0 - 2.0 * shape) * sine + 2.0 * shape * env : (2.0 - 2.0 * shape) * env + (2.0 * shape - 1.0) * square;
        manualNow += manualGlide * (manualWant - manualNow);
        clockNow += clockGlide * (base / multiplier (manualNow, depth, sweep) - clockNow);

        float wet, sideWet = 0.0f;

        if (held)
        {
            // The held phrase goes round under the clock; its ends are faded a little so the join never clicks.
            holdAt += clockNow;
            bool round = false;
            while (holdAt >= holdLength) { holdAt -= holdLength; round = true; }
            if (round) find (reader, holdFrom + holdAt); else follow (reader, holdFrom + holdAt);
            holdNow = round ? 0.0f : holdNow;        // from the second time round the start fades in
            const double g = std::min ({ 1.0, holdNow >= 1.0f ? 1.0 : holdAt / edge, (holdLength - holdAt) / edge });
            wet = (float) g * take (memory, reader);

            if (releasing)
            {
                gate -= gateStep;
                if (gate <= 0.0f)
                {
                    gate = 0.0f;
                    held = releasing = false;
                    find (reader, count - ticks);
                }
            }

            wet *= gate;
        }
        else
        {
            count += clockNow;
            follow (reader, count - ticks);
            wet = take (memory, reader);
            if (gate < 1.0f)
            {
                gate = std::min (1.0f, gate + gateStep);
                wet *= gate;
            }
            if (side != nullptr) sideWet = take (sideMemory, reader);

            if (fading)
            {
                follow (next, count - nextTicks);
                fade = std::min (1.0f, fade + fadeStep);
                wet += fade * (take (memory, next) - wet);
                if (side != nullptr) sideWet += fade * (take (sideMemory, next) - sideWet);

                if (fade >= 1.0f)
                {
                    reader = next;
                    ticks = nextTicks;
                    fading = false;
                }
            }
        }

        wet = outBand[1].run (outBand[0].run (wet, 0), 0);
        if (std::abs (wet) < 1.0e-20f) wet = 0.0f;
        back = wet;

        invNow += quick * (invWant - invNow);
        fbInvNow += quick * (fbInvWant - fbInvNow);
        cutNow += quick * (cutWant - cutNow);

        if (! held)
        {
            const float dark = cut.run (wet, 0);
            const float toMemory = x + fb * fbInvNow * (wet + cutNow * (dark - wet));
            level += meterGlide * (std::abs (toMemory) - level);
            memory[(size_t) (written & mask)] = inBand[1].run (inBand[0].run (ceiling * std::tanh (toMemory / ceiling), 0), 0);
            counts[(size_t) (written & mask)] = count;

            if (side != nullptr)
            {
                sideWet = sideOutBand[1].run (sideOutBand[0].run (sideWet, 0), 0);
                if (std::abs (sideWet) < 1.0e-20f) sideWet = 0.0f;
                sideBack = sideWet;
                const float sideDark = sideCut.run (sideWet, 0);
                const float toSide = x - fb * fbInvNow * (sideWet + cutNow * (sideDark - sideWet));
                sideMemory[(size_t) (written & mask)] = sideInBand[1].run (sideInBand[0].run (ceiling * std::tanh (toSide / ceiling), 0), 0);
            }
            else
                sideMemory[(size_t) (written & mask)] = 0.0f;

            ++written;
        }
        else
            level += meterGlide * (std::abs (x) - level);

        if (side != nullptr)
            side[i] = held ? 0.0f : width * mix * invNow * sideWet;

        const float out = x + mix * invNow * wet;
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }

    // HEADROOM: how far under the limiter what goes to the memory is (0 = none left).
    setMeter (std::min (0.0f, gainToDb (level / ceiling)));
}

} // namespace gigrig::fx
