#include "NoiseSnare.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace noisesnare
{

void MutedHits::Average::clear() noexcept
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    sum = 0.0;
    place = 0;
}

double MutedHits::Average::run (float v) noexcept
{
    sum += (double) v - (double) ring[place];
    ring[place] = v;

    if (++place >= ring.size())
    {
        place = 0;
        sum = 0.0;
        for (const float r : ring)
            sum += r;
    }

    return std::max (0.0, sum) / (double) ring.size();
}

void MutedHits::prepare (double rate)
{
    lowCut.highPass (rate, 400.0);
    highCut.lowPass (rate, 5000.0);
    bodyCut.highPass (rate, 70.0);

    // 13 ms: one whole swing of the lowest string (77.8 Hz, Tom's low string a semitone down).
    const auto window = (size_t) std::max (8.0, benchWindowSeconds * rate);
    strings.ring.assign (window, 0.0f);
    body.ring.assign (window, 0.0f);

    beforeStep = 1.0 - std::exp (-1.0 / (0.030 * rate));    // the quietest the strength has lately been: down at once, up slowly
    wideDown = std::exp (-1.0 / (0.005 * rate));
    watchSamples = (int) (0.040 * rate);                    // a muted hit has died within this of its strongest moment
    longestSamples = (int) (0.100 * rate);                  // a slow rake across the strings is given up on after this
    restSamples = (int) (benchRestSeconds * rate);
    heardCount.store (0, std::memory_order_relaxed);
    takenCount.store (0, std::memory_order_relaxed);
    clear();
}

void MutedHits::clear() noexcept
{
    lowCut.clear();
    highCut.clear();
    bodyCut.clear();
    strings.clear();
    body.clear();
    before = wide = peak = bodyPeak = widePeak = 0.0;
    sinceOnset = sincePeak = restLeft = 0;
    watching = false;
}

void MutedHits::set (const Settings& s) noexcept
{
    // Strengths are powers, so "drop" dB is a tenth of that many bels; the whole note need fall only half as far.
    const double drop = std::max (1.0, s.dropDb);
    thresh = std::pow (10.0, s.threshDb * 0.05);
    dropTo = std::pow (10.0, -drop * 0.1);
    bodyDropTo = std::pow (10.0, -drop * 0.05);
}

float MutedHits::run (float x) noexcept
{
    constexpr double floorPower = 1.0e-7;       // -70 dB: under this the strings' part of the sound is only hiss
    constexpr double rise = 2.0;                // a hit is a jump of 3 dB or more over the quietest moment just before it

    const float s = highCut.run (lowCut.run (x, 0), 0), b = bodyCut.run (x, 0);
    const double now = strings.run (s * s), bodyNow = body.run (b * b);
    before = std::min (now, before + beforeStep * (now - before));
    wide = std::max ((double) std::abs (x), wide * wideDown);

    if (! watching)
    {
        if (restLeft > 0)
        {
            --restLeft;
            return 0.0f;
        }

        if (now > floorPower && now > rise * before)
        {
            watching = true;
            peak = now;
            bodyPeak = bodyNow;
            widePeak = wide;
            sinceOnset = sincePeak = 0;
        }

        return 0.0f;
    }

    ++sinceOnset;

    widePeak = std::max (widePeak, wide);
    bodyPeak = std::max (bodyPeak, bodyNow);

    if (now > peak)
    {
        peak = now;
        sincePeak = 0;
    }
    else
    {
        ++sincePeak;
    }

    const bool died = now < peak * dropTo && bodyNow < bodyPeak * bodyDropTo;

    if (died || sincePeak > watchSamples || sinceOnset > longestSamples)
    {
        watching = false;
        before = now;                           // whatever comes next is measured from here
        restLeft = died ? restSamples : 0;      // after a strum the next hit may come at once; a dying hit is not heard twice

        if (widePeak >= thresh)
        {
            heardCount.fetch_add (1, std::memory_order_relaxed);

            if (died)
            {
                takenCount.fetch_add (1, std::memory_order_relaxed);
                return (float) widePeak;
            }
        }
    }

    return 0.0f;
}

void FastHits::prepare (double sampleRate)
{
    rate = sampleRate;
    lowCut.highPass (rate, 400.0);
    highCut.lowPass (rate, 5000.0);
    envDown = std::exp (-1.0 / (0.004 * rate));             // the strings' level: up at once, down over 4 ms
    wideDown = std::exp (-1.0 / (0.005 * rate));
    beforeUp = 1.0 - std::exp (-1.0 / (0.012 * rate));      // where the level lately sat: up over 12 ms, down over 40 ms, so
    beforeDown = 1.0 - std::exp (-1.0 / (0.040 * rate));    // it never sinks into the dips between a ringing string's pulses
    growSamples = (int) (0.020 * rate);                     // how hard the hand landed: its loudest in the first 20 ms (6 ms left most of Tom's hits too quiet)
    heardCount.store (0, std::memory_order_relaxed);
    set (-36.0, 0.06);
    clear();
}

void FastHits::clear() noexcept
{
    lowCut.clear();
    highCut.clear();
    env = before = wide = best = 0.0;
    growLeft = quietLeft = 0;
}

void FastHits::set (double threshDb, double gapSeconds) noexcept
{
    thresh = std::pow (10.0, threshDb * 0.05);
    gapSamples = std::max (1, (int) (gapSeconds * rate));
}

float FastHits::run (float x) noexcept
{
    constexpr double floorLevel = 3.0e-4;       // -70 dB: under this the strings' part is only hiss
    constexpr double jump = 3.0;                // a hit is a jump of nearly 10 dB over where the level lately sat

    const double s = std::abs (highCut.run (lowCut.run (x, 0), 0));
    env = std::max (s, env * envDown);
    const double was = before;                  // a hit is judged against where the level sat before this sample
    before += (env > before ? beforeUp : beforeDown) * (env - before);
    wide = std::max ((double) std::abs (x), wide * wideDown);

    if (growLeft > 0)
    {
        --growLeft;
        if (wide > best)
        {
            best = wide;
            return (float) best;
        }
        return 0.0f;
    }

    if (quietLeft > 0)
    {
        --quietLeft;
        return 0.0f;
    }

    if (env > floorLevel && env > jump * was && wide >= thresh)
    {
        heardCount.fetch_add (1, std::memory_order_relaxed);
        best = wide;
        growLeft = growSamples;
        quietLeft = std::max (0, gapSamples - growSamples);
        return (float) best;
    }

    return 0.0f;
}

} // namespace noisesnare

//==============================================================================
NoiseSnare::NoiseSnare()
{
    pThresh = addParam ("thresh", "Thresh", "dB", -60.0f, -10.0f, -36.0f);
    pSens   = addParam ("sens",   "Sens",   "",   0.0f, 10.0f, 6.0f);
    pLevel  = addParam ("level",  "Level",  "dB", -40.0f, 6.0f, -12.0f);
    pDecay  = addParam ("decay",  "Decay",  "ms", 20.0f, 400.0f, 110.0f);
    pTone   = addParam ("tone",   "Tone",   "",   0.0f, 10.0f, 6.0f);
    pFast   = addToggle ("fast",  "Fast",   false);
    pGap    = addParam ("gap",    "Gap",    "ms", 30.0f, 200.0f, 60.0f);
}

std::string NoiseSnare::status() const
{
    return "hits heard " + std::to_string (hits.heard()) + ", taken as muted " + std::to_string (hits.taken())
           + ", fast hits " + std::to_string (fastHits.heard());
}

void NoiseSnare::setFilters()
{
    // Tone: dark (a band from 300 Hz to 1.5 kHz) to bright (900 Hz to 12 kHz). The burst is made
    // as loud whatever the band's width, so Tone changes the colour and not the level.
    const double sr = sampleRate(), t = value (pTone) / 10.0;
    const double low = 300.0 * std::pow (3.0, t), high = std::min (0.45 * sr, 1500.0 * std::pow (8.0, t));
    noiseLow.highPass (sr, low);
    noiseHigh.lowPass (sr, high);
    bandScale = 1.0 / (0.5774 * std::sqrt (2.0 * (high - low) / sr));

    hits.set ({ value (pThresh), dropDbFor (value (pSens)) });
    fastHits.set (value (pThresh), value (pGap) * 0.001);

    if (const bool f = value (pFast) > 0.5f; f != fast)
    {
        fast = f;
        hits.clear();               // each finder starts fresh when it takes over: no half-heard hit is carried across
        fastHits.clear();
    }
}

void NoiseSnare::onPrepare (double sr, int)
{
    hits.prepare (sr);
    fastHits.prepare (sr);
    riseSamples = std::max (1, (int) (0.001 * sr));       // the burst comes in over 1 ms: no click of its own
    setFilters();
    onReset();
}

void NoiseSnare::onReset() noexcept
{
    hits.clear();
    fastHits.clear();
    noiseLow.clear();
    noiseHigh.clear();
    gain = aim = 0.0;
    rising = false;
}

void NoiseSnare::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
        setFilters();

    const double level = dbToGain (value (pLevel)) * 0.35;     // at 0 dB the burst's peaks are about as tall as the hit's
    const double decay = std::exp (-3.4539 / (std::max (1.0f, value (pDecay)) * 0.001 * sampleRate()));    // 30 dB down after Decay

    for (int i = 0; i < n; ++i)
    {
        float x = ch[0][i];
        if (numCh > 1)
            x = 0.5f * (x + ch[1][i]);

        if (const float hit = fast ? fastHits.run (x) : hits.run (x); hit > 0.0f)
        {
            const double want = std::min (0.25, (double) hit * level);

            if (want > gain)        // a burst still ringing louder than this one would be is left alone
            {
                aim = want;
                riseStep = (aim - gain) / riseSamples;
                rising = true;
            }
        }

        if (gain <= 0.0 && ! rising)
            continue;               // nothing sounding: the guitar is not touched at all

        if (rising)
        {
            gain += riseStep;
            if (gain >= aim)
            {
                gain = aim;
                rising = false;
            }
        }
        else
        {
            gain *= decay;
            if (gain < 1.0e-6)
            {
                gain = 0.0;
                noiseLow.clear();
                noiseHigh.clear();
                continue;
            }
        }

        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        const float white = (float) ((double) (std::int32_t) seed * (1.0 / 2147483648.0));
        const float burst = (float) (noiseHigh.run (noiseLow.run (white, 0), 0) * bandScale * gain);

        for (int c = 0; c < numCh; ++c)
            ch[c][i] += burst;
    }
}

} // namespace gigrig::fx
