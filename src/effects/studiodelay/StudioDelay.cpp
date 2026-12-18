#include "StudioDelay.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

StudioDelay::StudioDelay()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings go at the end.
    pFollow   = addToggle ("follow",   "Sync", true);
    pDivision = addChoice ("division", "Div", sync::names(), 0);
    pTime     = addParam ("time",      "Time",     "ms", 20.0f, 2000.0f, 375.0f, 0.0f);   // crossfades on its own
    pFeedback = addParam ("feedback",  "Fdbk",     "%",  0.0f, 95.0f, 30.0f);
    pMix      = addParam ("mix",       "Mix",      "%",  0.0f, 100.0f, 30.0f);
    pLowCut   = addParam ("lowcut",    "HPF",      "Hz", 20.0f, 1000.0f, 150.0f);
    pHighCut  = addParam ("highcut",   "LPF",      "Hz", 1000.0f, 20000.0f, 7000.0f);
    pMod      = addParam ("mod",       "Mod",      "",   0.0f, 10.0f, 2.0f);
    pModRate  = addParam ("modrate",   "Rate",     "Hz", 0.1f, 5.0f, 0.6f);
    pDrive    = addParam ("drive",     "Drive",    "",   0.0f, 10.0f, 0.0f);
    pDiff     = addParam ("diff",      "Diff",     "",   0.0f, 10.0f, 0.0f);
    pDuck     = addParam ("duck",      "Duck",     "dB", 0.0f, 24.0f, 0.0f);
    pWidth    = addParam ("width",     "Width",    "",   0.0f, 10.0f, 0.0f);     // 0 = mono, as before 18 Dec 2026's second round
}

double StudioDelay::targetSamples() const noexcept
{
    const double s = sync::seconds (value (pFollow) > 0.5f, tempo(), (int) std::lround (value (pDivision)), value (pTime));
    return std::clamp (s, 0.02, maxSeconds) * sampleRate();
}

void StudioDelay::onPrepare (double rate, int maxBlock)
{
    useSide (maxBlock);
    line.setMaxSamples ((int) ((maxSeconds + 0.02) * rate) + 256);
    lineSide.setMaxSamples ((int) ((maxSeconds + 0.02) * rate) + 256);
    fadeLength = std::max (1, (int) (0.040 * rate));

    const double smearMs[3] { 4.3, 7.9, 13.1 };
    for (int k = 0; k < 3; ++k)
    {
        auto& a = smear[(size_t) k];
        a.length = std::max (2, (int) std::lround (smearMs[k] * 0.001 * rate));
        a.line.setMaxSamples (a.length + 8);

        auto& b = smearSide[(size_t) k];
        b.length = a.length;
        b.line.setMaxSamples (b.length + 8);
    }

    lastLowCut = lastHighCut = -1.0f;
    onReset();
}

void StudioDelay::onReset() noexcept
{
    line.clear();
    for (auto& a : smear) a.line.clear();
    loopLow.clear(); loopHigh.clear();
    lineSide.clear();
    for (auto& a : smearSide) a.line.clear();
    loopLowSide.clear(); loopHighSide.clear();
    sideOn = false;
    sideClearAt = -1;
    lfo.phase = 0.0;
    tapA = tapB = targetSamples();
    fadeLeft = 0;
    env = 0.0;
    duckGain = 1.0f;
    setMeter (0.0f);
}

void StudioDelay::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();

    if (value (pLowCut) != lastLowCut)
    {
        lastLowCut = value (pLowCut);
        loopLow.set (rate, lastLowCut);
        loopLowSide.set (rate, lastLowCut);
    }

    if (value (pHighCut) != lastHighCut)
    {
        lastHighCut = value (pHighCut);
        loopHigh.set (rate, lastHighCut);
        loopHighSide.set (rate, lastHighCut);
    }

    // A new time starts a crossfade (one at a time; a later change waits for this one to end).
    const double target = targetSamples();
    if (fadeLeft == 0 && std::abs (target - tapA) > 1.0)
    {
        tapB = target;
        fadeLeft = fadeLength;
    }

    const float fb = value (pFeedback) * 0.01f;
    const float wet = value (pMix) * 0.01f;
    const double modSamples = value (pMod) * 0.1 * 0.0012 * rate;     // up to 1.2 ms on the repeats
    const double modHz = value (pModRate);
    const float drive = value (pDrive);
    const float push = 1.0f + drive * 0.35f;                           // how hard the repeats hit the saturation
    const float diff = value (pDiff) * 0.1f;                           // how much of each repeat is the smeared one
    const float duckDb = value (pDuck);

    // Duck: the way in is followed quickly (2 ms) and let go over 150 ms; the repeats glide to their level (10 ms).
    const double up = 1.0 - std::exp (-1.0 / (0.002 * rate)), down = 1.0 - std::exp (-1.0 / (0.15 * rate));
    const float glide = (float) (1.0 - std::exp (-1.0 / (0.01 * rate)));

    // Width: a second set of repeats, every other one turned upside down, is the side signal (half of left minus right), so
    // the first repeat is on the left, the second on the right, and so on (a ping-pong), while the two sides together are
    // the mono repeats exactly. It runs only while Width is up; when Width comes back to 0 its line is emptied a piece per
    // chunk, so the next time it starts from silence and never from old sound.
    const float width = value (pWidth) * 0.1f;
    float* side = nullptr;

    // The main loop below is ONE loop, the same instructions at any Width; the side's own work is a second loop after it,
    // from what the first noted for each sample. (With the side's work inside the main loop a compiler may build that loop
    // twice, with and without, and round the two differently: the Windows build of 18 Dec 2026 did so in the hall reverb.)
    constexpr int sideRoom = 64;
    double readA[sideRoom], readB[sideRoom];
    float fadeS[sideRoom], gains[sideRoom], dry[sideRoom];

    if (width > 0.0f && n <= sideRoom)
    {
        if (sideClearAt < 0)
        {
            sideOn = true;
            side = sideChunk();
        }
    }
    else if (sideOn)
    {
        sideOn = false;
        sideClearAt = 0;
    }

    if (sideClearAt >= 0)
    {
        constexpr int piece = 8192;
        lineSide.clearPart (sideClearAt, piece);
        sideClearAt += piece;

        if (sideClearAt >= lineSide.size())
        {
            sideClearAt = -1;
            for (auto& a : smearSide) a.line.clear();
            loopLowSide.clear(); loopHighSide.clear();
        }
    }

    for (int i = 0; i < n; ++i)
    {
        const double m = modSamples * (1.0 + lfo.next (modHz, rate));
        float back = line.read (tapA + m);
        const int at = i & (sideRoom - 1);
        readA[at] = tapA + m;
        readB[at] = tapB + m;
        fadeS[at] = -1.0f;                                   // no fade at this sample

        if (fadeLeft > 0)
        {
            const float t = 1.0f - (float) fadeLeft / (float) fadeLength;
            const float s = 0.5f - 0.5f * std::cos (t * 3.14159265f);
            back += (line.read (tapB + m) - back) * s;
            fadeS[at] = s;
            if (--fadeLeft == 0)
                tapA = tapB;
        }

        float repeat = loopHigh.run (loopLow.run (back, false), true);

        // The smear always runs, so it is never brought in cold (old sound left in it would come out as a burst);
        // with Diff at 0 none of it is added, and the repeat is exactly the clean one.
        float smeared = repeat;
        for (auto& a : smear)
            smeared = a.run (smeared, 0.6f);
        if (diff > 0.0f)
            repeat += (smeared - repeat) * diff;

        if (drive > 0.0f)
            repeat = std::tanh (repeat * push) / push;       // as loud as before for quiet repeats, rounder for loud ones

        const float x = ch[0][i];
        float in = x + fb * repeat;
        if (std::abs (in) > 1.5f) in = 1.5f * std::tanh (in / 1.5f);   // only a safety, never heard at sane levels
        if (std::abs (in) < 1.0e-20f) in = 0.0f;
        line.write (in);

        float g = 1.0f;
        if (duckDb > 0.0f)
        {
            const double level = std::abs ((double) x);
            env += (level - env) * (level > env ? up : down);
            const double levelDb = 20.0 * std::log10 (std::max (env * 1.4142, 1.0e-9));
            const double depth = std::clamp ((levelDb + 40.0) / 20.0, 0.0, 1.0);
            const float wanted = std::pow (10.0f, (float) (-duckDb * depth) * 0.05f);
            duckGain += (wanted - duckGain) * glide;
            g = duckGain;
        }
        else
        {
            env = 0.0;

            if (duckGain != 1.0f)       // Duck just went to 0: let the repeats up at the same pace, never in one step
            {
                duckGain += (1.0f - duckGain) * glide;
                if (duckGain > 0.9999f) duckGain = 1.0f;
                g = duckGain;
            }
        }

        const float out = x + wet * g * repeat;

        gains[at] = g;
        dry[at] = x;

        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }

    if (side != nullptr)
        for (int i = 0; i < n; ++i)
        {
            float backSide = lineSide.read (readA[i]);
            if (fadeS[i] >= 0.0f)
                backSide += (lineSide.read (readB[i]) - backSide) * fadeS[i];

            float rs = loopHighSide.run (loopLowSide.run (backSide, false), true);
            float sm = rs;
            for (auto& a : smearSide)
                sm = a.run (sm, 0.6f);
            if (diff > 0.0f)
                rs += (sm - rs) * diff;
            if (drive > 0.0f)
                rs = std::tanh (rs * push) / push;

            float inSide = dry[i] - fb * rs;                 // the other way round each time: left, right, left ...
            if (std::abs (inSide) > 1.5f) inSide = 1.5f * std::tanh (inSide / 1.5f);
            if (std::abs (inSide) < 1.0e-20f) inSide = 0.0f;
            lineSide.write (inSide);
            side[i] = width * wet * gains[i] * rs;
        }

    setMeter (gainToDb (duckGain));
}

} // namespace gigrig::fx
