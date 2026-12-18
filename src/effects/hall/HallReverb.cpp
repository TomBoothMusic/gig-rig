#include "HallReverb.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    constexpr double twoPi = 6.283185307179586;

    // The eight lines' lengths in ms for a Hall at Size 5 (no two share a factor worth hearing).
    constexpr double baseMs[8] { 31.7, 37.9, 43.3, 49.1, 53.9, 61.3, 67.1, 73.7 };
    // How each line's wobble runs (Hz): all different, so they never line up.
    constexpr double wobbleHz[8] { 0.31, 0.43, 0.37, 0.53, 0.47, 0.61, 0.41, 0.57 };
    // Which way the sound goes into each line and is taken out again.
    constexpr float inSign[8]  { 1, -1, 1, -1, -1, 1, -1, 1 };
    constexpr float outSign[8] { 1, 1, -1, -1, 1, -1, 1, -1 };
    // Stereo (Width): the left side hears lines 1, 3, 5 and 7, the right side the other four. As half the difference of the two
    // sides that is every other line's sign turned round; the sum of the sides is the mono tail, untouched.
    constexpr float sideSign[8] { 1, -1, -1, 1, 1, 1, 1, 1 };
    // The early reflections for a Hall at Size 5: when (ms after the pre-delay) and how loud.
    constexpr double erMs[10]   { 7.1, 11.3, 16.9, 22.7, 29.3, 36.1, 43.7, 52.3, 61.9, 71.3 };
    constexpr float erGain[10]  { 0.84f, -0.71f, 0.62f, 0.55f, -0.47f, 0.41f, -0.35f, 0.30f, 0.24f, -0.19f };
    constexpr double smearMs[4] { 4.71, 3.59, 12.73, 9.31 };
    constexpr double spaceScale[3] { 1.0, 0.62, 1.55 };     // Hall, Chamber, Church

    /** The eight lines mixed into each other, every one into every one, the energy kept (a Hadamard matrix). */
    inline void hadamard (std::array<float, 8>& v) noexcept
    {
        for (int span = 1; span < 8; span <<= 1)
            for (int i = 0; i < 8; i += span << 1)
                for (int j = i; j < i + span; ++j)
                {
                    const float a = v[(size_t) j], b = v[(size_t) (j + span)];
                    v[(size_t) j] = a + b;
                    v[(size_t) (j + span)] = a - b;
                }

        for (auto& x : v)
            x *= 0.35355339f;       // 1 / sqrt (8)
    }

    float onePoleCoeff (double hz, double rate) noexcept    { return (float) (1.0 - std::exp (-twoPi * hz / rate)); }
}

HallReverb::HallReverb()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings go at the end.
    pReverb = addParam ("reverb",   "Reverb",    "",   0.0f, 10.0f, 3.0f);
    pDecay  = addParam ("decay",    "Decay",     "s",  0.3f, 12.0f, 2.4f);
    pPre    = addParam ("predelay", "Pre-delay", "ms", 0.0f, 250.0f, 25.0f, 0.0f);     // glides on its own
    pSpace  = addChoice ("space",   "Space", { "Hall", "Chamber", "Church" }, 0);
    pSize   = addParam ("size",     "Size",      "",   0.0f, 10.0f, 5.0f, 0.0f);       // fades the tail round a change on its own
    pEarly  = addParam ("early",    "Early",     "",   0.0f, 10.0f, 4.0f);
    pLowX   = addParam ("lowx",     "Low x",     "x",  0.5f, 2.0f, 1.2f);
    pTone   = addParam ("tone",     "Tone",      "",   0.0f, 10.0f, 6.0f);
    pLowCut = addParam ("lowcut",   "HPF",       "Hz", 20.0f, 500.0f, 150.0f);
    pMod    = addParam ("mod",      "Mod",       "",   0.0f, 10.0f, 3.0f);
    pDiff   = addParam ("diff",     "Diff",      "",   0.0f, 10.0f, 6.0f);
    pWidth  = addParam ("width",    "Width",     "",   0.0f, 10.0f, 0.0f);             // 0 = mono, as before 18 Dec 2026's second round
}

double HallReverb::scaleFor (int space, float size) noexcept
{
    const double steps = std::round (std::clamp ((double) size, 0.0, 10.0) * 2.0) / 2.0;     // half steps: a drag fades the tail a few times, not hundreds
    return spaceScale[std::clamp (space, 0, 2)] * 0.6 * std::pow (2.5, steps / 10.0) / (0.6 * std::pow (2.5, 0.5));
}

void HallReverb::onPrepare (double rate, int maxBlock)
{
    useSide (maxBlock);

    const double longest = baseMs[7] * spaceScale[2] * scaleFor (0, 10.0f) * 0.001 * rate;
    for (auto& l : line)
        l.setMaxSamples ((int) (longest + 0.002 * rate) + 64);

    for (int k = 0; k < smears; ++k)
    {
        auto& a = smear[(size_t) k];
        a.length = std::max (2, (int) std::lround (smearMs[k] * 0.001 * rate));
        a.line.setMaxSamples (a.length + 8);
    }

    pre.setMaxSamples ((int) ((0.25 + erMs[9] * 0.001 * spaceScale[2] * scaleFor (0, 10.0f)) * rate) + 64);
    bandwidth.lowPass (rate, 14000.0);

    for (int k = 0; k < lines; ++k)
    {
        const double w = twoPi * wobbleHz[k] / rate;
        lfoStepRe[(size_t) k] = std::cos (w);
        lfoStepIm[(size_t) k] = std::sin (w);
    }

    lowCoeff = onePoleCoeff (300.0, rate);
    lastTone = lastLowCut = -1.0f;
    scaleNow = -1.0;
    onReset();
}

void HallReverb::setLengths (double scale) noexcept
{
    const double rate = sampleRate();
    for (int k = 0; k < lines; ++k)
        length[(size_t) k] = baseMs[k] * scale * 0.001 * rate;
    for (int k = 0; k < reflections; ++k)
        erAt[(size_t) k] = erMs[k] * scale * 0.001 * rate;
    scaleNow = scale;
}

void HallReverb::onReset() noexcept
{
    for (auto& l : line) l.clear();
    for (auto& a : smear) a.line.clear();
    pre.clear();
    damp = {};
    low = {};
    bandwidth.clear(); erTone.clear(); lowCut.clear();
    erToneSide.clear(); lowCutSide.clear();

    for (int k = 0; k < lines; ++k)
    {
        const double start = twoPi * (double) k / (double) lines;      // spread round the circle
        lfoRe[(size_t) k] = std::cos (start);
        lfoIm[(size_t) k] = std::sin (start);
    }

    scaleWanted = scaleFor ((int) std::lround (value (pSpace)), value (pSize));
    setLengths (scaleWanted);
    duck = 1.0f;
    clearLine = lines;
    clearAt = 0;
    preNow = value (pPre) * 0.001 * sampleRate();
}

void HallReverb::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();

    if (value (pTone) != lastTone)
    {
        lastTone = value (pTone);
        const double hz = 1500.0 * std::pow (10.0, lastTone / 10.0);    // 1.5 to 15 kHz: where the highs start dying sooner
        dampCoeff = onePoleCoeff (hz, rate);
        erTone.lowPass (rate, std::min (hz * 1.5, 18000.0));
        erToneSide.lowPass (rate, std::min (hz * 1.5, 18000.0));
    }

    if (value (pLowCut) != lastLowCut)
    {
        lastLowCut = value (pLowCut);
        lowCut.highPass (rate, lastLowCut);
        lowCutSide.highPass (rate, lastLowCut);
    }

    // A new Space or Size: fade the tail out (20 ms), move the lines and empty them, and let a fresh tail build (fading in over 20 ms).
    // The lines are emptied a piece per chunk (about 10 ms in all), never in one go: a megabyte at once would be felt in a 64 sample block.
    // An old tail read at new lengths would ring louder than the room does, which is why they are emptied.
    scaleWanted = scaleFor ((int) std::lround (value (pSpace)), value (pSize));
    const float duckStep = (float) (1.0 / (0.02 * rate));

    if (clearLine < lines)
    {
        constexpr int piece = 8192;
        auto& l = line[(size_t) clearLine];
        l.clearPart (clearAt, piece);
        clearAt += piece;

        if (clearAt >= l.size())
        {
            clearAt = 0;
            if (++clearLine == lines)
            {
                for (auto& a : smear) a.line.clear();       // short ones
                damp = {};
                low = {};
            }
        }

        for (int i = 0; i < n; ++i)
            pre.write (ch[0][i]);                           // the pre-delay keeps listening; the sound passes as it is

        return;
    }

    const bool moving = std::abs (scaleWanted - scaleNow) > 1.0e-9;

    // Each line's loss once round, for the middle and for the lows, from the times in seconds.
    const double t60 = std::max (0.1, (double) value (pDecay));
    const double t60Low = t60 * value (pLowX);
    std::array<float, lines> gMid {}, gLow {};
    for (int k = 0; k < lines; ++k)
    {
        const double len = length[(size_t) k];
        gMid[(size_t) k] = (float) std::pow (10.0, -3.0 * len / (t60 * rate));
        gLow[(size_t) k] = (float) std::pow (10.0, -3.0 * len / (t60Low * rate)) - gMid[(size_t) k];
    }

    // The tail is louder the longer it rings: take part of that back, so Reverb means about the same at any Decay.
    const float amount = value (pReverb) * 0.1f * 2.1f * (float) std::pow (t60 / 2.4, -0.4);
    const float early = value (pEarly) * 0.1f * 0.55f;
    const float smearG = 0.4f + value (pDiff) * 0.03f;                  // 0.4 to 0.7
    const double wobble = value (pMod) * 0.1 * 0.0008 * rate;           // up to 0.8 ms each way
    const double preTarget = value (pPre) * 0.001 * rate;
    const float dc = dampCoeff, lc = lowCoeff;

    // Width: the side signal (half of left minus right), made only while Width is up. Nothing of the sound above changes with it.
    // The loop below is ONE loop, the same instructions at any Width: it only keeps the two raw sums the side signal is made of.
    // (With the side's own work inside it, a compiler may build the loop twice, with and without, and round the two differently:
    // the Windows build of 18 Dec 2026 did, and the mono reverb was no longer the same to the last sample with Width up.)
    const float width = value (pWidth) * 0.1f;
    constexpr int sideRoom = 64;
    float erSides[sideRoom], tailSides[sideRoom], ducks[sideRoom];
    float* const side = width > 0.0f && n <= sideRoom ? sideChunk() : nullptr;

    if (side == nullptr && sideWas)
    {
        erToneSide.clear();
        lowCutSide.clear();
    }
    sideWas = side != nullptr;

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];

        if (moving)
        {
            duck = std::max (0.0f, duck - duckStep);
            if (duck <= 0.0f && clearLine == lines && std::abs (scaleWanted - scaleNow) > 1.0e-9)
            {
                setLengths (scaleWanted);
                clearLine = 0;                              // from the next chunk on
                clearAt = 0;
            }
        }
        else
            duck = std::min (1.0f, duck + duckStep);

        // Pre-delay (it glides when the knob moves, at most a sixteenth off real time, so the pitch barely bends).
        preNow += std::clamp (preTarget - preNow, -0.0625, 0.0625);
        pre.write (x);

        // The early reflections: taps on the pre-delay line just after the pre-delay.
        // (Read between two samples, so they glide with the pre-delay and never step.)
        float er = 0.0f, erSide = 0.0f;
        for (int k = 0; k < reflections; ++k)
        {
            const double at = preNow + erAt[(size_t) k];
            const int whole = (int) at;
            const float part = (float) (at - (double) whole);
            const float a = pre.readWhole (whole), b = pre.readWhole (whole + 1);
            const float tap = erGain[k] * (a + (b - a) * part);
            er += tap;
            erSide += (k & 1) ? -tap : tap;                  // stereo: the bounces come from the left and the right in turn
        }
        er = erTone.run (er, 0);

        // Into the tail: darkened a touch, then smeared.
        float v = bandwidth.run (pre.read (preNow), 0);
        for (auto& a : smear)
            v = a.run (v, smearG);

        // The eight lines: read (each wobbled), filtered and turned down, mixed into each other, written back with the new sound.
        std::array<float, lines> y {};
        float tail = 0.0f, tailSide = 0.0f;

        for (int k = 0; k < lines; ++k)
        {
            const auto s = (size_t) k;
            const double re = lfoRe[s] * lfoStepRe[s] - lfoIm[s] * lfoStepIm[s];
            lfoIm[s] = lfoRe[s] * lfoStepIm[s] + lfoIm[s] * lfoStepRe[s];
            lfoRe[s] = re;

            float d = line[s].read (length[s] - 1.0 - wobble + wobble * lfoIm[s]);
            damp[s] += (d - damp[s]) * dc;                   // highs die sooner
            d = damp[s];
            low[s] += (d - low[s]) * lc;                     // the lows' own time
            float g = gMid[s] * d + gLow[s] * low[s];
            if (std::abs (g) < 1.0e-20f) g = 0.0f;
            y[s] = g;
            tail += outSign[k] * d;
            tailSide += sideSign[k] * d;
        }

        hadamard (y);

        for (int k = 0; k < lines; ++k)
            line[(size_t) k].write (y[(size_t) k] + 0.5f * inSign[k] * v);

        const float wet = lowCut.run (early * er + 0.35355339f * tail, 0) * duck;
        const float out = x + amount * wet;

        erSides[i & (sideRoom - 1)] = erSide;
        tailSides[i & (sideRoom - 1)] = tailSide;
        ducks[i & (sideRoom - 1)] = duck;

        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }

    if (side != nullptr)
        for (int i = 0; i < n; ++i)
            side[i] = width * amount * ducks[i] * lowCutSide.run (early * erToneSide.run (erSides[i], 0) + 0.35355339f * tailSides[i], 0);

    // The wobbles' circles drift off size with rounding: put them back on it once a piece.
    for (int k = 0; k < lines; ++k)
    {
        const auto s = (size_t) k;
        const double r = std::sqrt (lfoRe[s] * lfoRe[s] + lfoIm[s] * lfoIm[s]);
        if (r > 0.0) { lfoRe[s] /= r; lfoIm[s] /= r; }
    }
}

} // namespace gigrig::fx
