#include "ClassicReverb.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    constexpr double designRate = 29761.0;      // the rate the published design's lengths are counted at
    constexpr double twoPi = 6.283185307179586;

    // The published design's lengths, in its own samples.
    constexpr double inLen[4]   { 142, 107, 379, 277 };
    constexpr double apLen[4]   { 672, 1800, 908, 2656 };       // left 1 (wobbled), left 2, right 1 (wobbled), right 2
    constexpr double lineLen[4] { 4453, 3720, 4217, 3163 };     // left 1, left 2, right 1, right 2

    // The output taps: which line (0..3 = tankLine, 4/5 = left 2 / right 2 all-pass), where, which way round.
    struct Tap { int from; double at; float sign; };
    constexpr Tap leftTaps[7]  { { 2, 266, 1 }, { 2, 2974, 1 }, { 5, 1913, -1 }, { 3, 1996, 1 }, { 0, 1990, -1 }, { 4, 187, -1 }, { 1, 1066, -1 } };
    constexpr Tap rightTaps[7] { { 0, 353, 1 }, { 0, 3627, 1 }, { 4, 1228, -1 }, { 1, 2673, 1 }, { 2, 2111, -1 }, { 5, 335, -1 }, { 3, 121, -1 } };

    /** What each program does to the tank. My reading of the unit's own manual, program by program:
        size (against the published design), how dense the start is (the four input all-passes), how much the
        tank's own all-passes smear (the build-up), the top end going in, the wobble, how gentle the Treble decay is
        (more = brighter), how strong the first sound is, and two quirks: Chamber's density is fixed (Diff does
        nothing) and Const plate does not build up (its tank does not smear). */
    struct Program { double size; float in1, in2, dd1, dd2; double bandHz, modHz, modDepth, trebleX; float early; bool fixedDiff, constant; };
    constexpr Program table[ClassicReverb::programs]
    {
        { 1.00, 0.75f, 0.625f, 0.70f, 0.50f,  9000.0, 1.00, 16.0, 1.0, 0.45f, false, false },   // Small hall B: moderate density, a little uneven
        { 0.80, 0.50f, 0.40f,  0.70f, 0.50f, 12000.0, 0.70, 10.0, 1.6, 0.25f, false, false },   // Vocal plate: thin start, little colour, bright
        { 1.55, 0.55f, 0.45f,  0.55f, 0.40f,  8500.0, 0.80, 14.0, 1.0, 0.25f, false, false },   // Large hall B: low density, little colour, long
        { 0.90, 0.60f, 0.50f,  0.65f, 0.50f,  9000.0, 0.90, 12.0, 1.1, 0.55f, true,  false },   // Chamber: less dense start, fixed diffusion
        { 0.60, 0.85f, 0.75f,  0.75f, 0.60f, 10500.0, 1.10, 10.0, 1.2, 0.50f, false, false },   // Perc plate: dense, coloured, short
        { 1.00, 0.75f, 0.625f, 0.70f, 0.50f, 11500.0, 1.00, 16.0, 1.8, 0.45f, false, false },   // Small hall A: B made brighter, gentler Treble
        { 0.45, 0.80f, 0.70f,  0.65f, 0.50f, 10000.0, 1.20,  8.0, 1.2, 0.60f, false, false },   // Room: dense start, small
        { 0.75, 0.85f, 0.75f,  0.00f, 0.00f, 10500.0, 0.90, 10.0, 1.3, 0.40f, false, true  },   // Const plate: dense from the start, no build-up
    };

    float coeffFor (double hz, double rate) noexcept    { return (float) (1.0 - std::exp (-twoPi * std::min (hz, 0.45 * rate) / rate)); }

    /** The old converters: 12 bits at whichever of eight ranges (6 dB apart) the sample needs. */
    inline float twelveBit (float x) noexcept
    {
        int e = 0;
        std::frexp (x, &e);                     // |x| < 2^e
        e = std::clamp (e, -7, 1);
        const float step = std::ldexp (1.0f, e - 11);
        return std::round (x / step) * step;
    }
}

double ClassicReverb::sizeOf (int program) noexcept    { return table[std::clamp (program, 0, programs - 1)].size; }

ClassicReverb::ClassicReverb()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings go at the end, new programs at the end of the list.
    pReverb  = addParam ("reverb",   "Mix",     "",   0.0f, 10.0f, 3.0f);
    pProgram = addChoice ("program", "Program", { "Sm Hall B", "Vocal Plate", "Lg Hall B", "Chamber", "Perc Plate A", "Sm Hall A", "Room A", "CD Plate A" }, 0);
    pBass    = addParam ("bass",     "Bass",    "s",  0.6f, 70.0f, 2.6f);
    pMid     = addParam ("mid",      "Mid",     "s",  0.6f, 70.0f, 2.2f);
    pXover   = addParam ("xover",    "Cross",   "Hz", 100.0f, 10900.0f, 700.0f);
    pTreble  = addParam ("treble",   "Treble",  "Hz", 100.0f, 10900.0f, 6500.0f);    // the unit's own range
    pDepth   = addParam ("depth",    "Depth",   "",   0.0f, 71.0f, 21.0f);          // the unit's own 0 (close) to 71 (far)
    pPre     = addParam ("predelay", "Pre-Dly",     "ms", 0.0f, 200.0f, 12.0f, 0.0f);      // glides on its own
    pDiff    = addParam ("diff",     "Diff",    "",   0.0f, 10.0f, 7.0f);
    pMod     = addParam ("mod",      "Mode Enh",     "",   0.0f, 10.0f, 4.0f);
    pVintage = addToggle ("vintage", "Vintage", true);
    pFreeze  = addToggle ("freeze",  "Freeze",  false);
    pLowCut  = addParam ("lowcut",   "HPF",     "Hz", 20.0f, 500.0f, 80.0f);
    pWidth   = addParam ("width",    "Width",   "",   0.0f, 10.0f, 0.0f);
}

void ClassicReverb::onPrepare (double rate, int maxBlock)
{
    useSide (maxBlock);
    double biggest = 0.0;
    for (const auto& p : table) biggest = std::max (biggest, p.size);
    const double most = biggest * rate / designRate;

    for (int k = 0; k < 4; ++k)
    {
        inDiff[(size_t) k].line.setMaxSamples ((int) (inLen[k] * rate / designRate) + 8);
        tankAp[(size_t) k].line.setMaxSamples ((int) (apLen[k] * most + 40.0 * rate / designRate) + 16);
        tankLine[(size_t) k].setMaxSamples ((int) (lineLen[k] * most) + 16);
    }

    pre.setMaxSamples ((int) (0.2 * rate) + 16);
    grainIn.lowPass (rate, std::min (10000.0, 0.45 * rate));
    grainOut.lowPass (rate, std::min (10000.0, 0.45 * rate), 0.5412);
    grainOut2.lowPass (rate, std::min (10000.0, 0.45 * rate), 1.3066);     // the two together: a steep 10 kHz top
    lastLowCut = lastBand = -1.0f;
    programNow = -1;
    onReset();
}

void ClassicReverb::setProgram (int program) noexcept
{
    programNow = std::clamp (program, 0, programs - 1);
    const double rate = sampleRate();
    scale = table[programNow].size * rate / designRate;

    for (int k = 0; k < 4; ++k)
    {
        inDiff[(size_t) k].length = std::max (2.0, std::round (inLen[k] * rate / designRate));
        tankAp[(size_t) k].length = std::max (2.0, std::round (apLen[k] * scale));
        tankLen[(size_t) k] = std::max (2.0, std::round (lineLen[k] * scale));
    }

    for (int k = 0; k < 7; ++k)
    {
        tapL[(size_t) k] = (int) std::round (leftTaps[k].at * scale);
        tapR[(size_t) k] = (int) std::round (rightTaps[k].at * scale);
    }
}

void ClassicReverb::onReset() noexcept
{
    for (auto& a : inDiff) a.line.clear();
    for (auto& a : tankAp) a.line.clear();
    for (auto& l : tankLine) l.clear();
    pre.clear();
    damp = {};
    low = {};
    feedLeft = feedRight = 0.0f;
    bandIn.clear(); grainIn.clear(); grainOut.clear(); grainOut2.clear(); lowCut.clear();
    lfo = 0.0;
    programWanted = (int) std::lround (value (pProgram));
    setProgram (programWanted);
    duck = 1.0f;
    frozen = value (pFreeze) >= 0.5f ? 1.0f : 0.0f;
    clearPart = 99;
    clearAt = 0;
    preNow = value (pPre) * 0.001 * sampleRate();
}

void ClassicReverb::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    programWanted = std::clamp ((int) std::lround (value (pProgram)), 0, programs - 1);
    const auto& prog = table[programNow];
    const bool vintage = value (pVintage) >= 0.5f;

    if (value (pLowCut) != lastLowCut)
    {
        lastLowCut = value (pLowCut);
        lowCut.highPass (rate, lastLowCut);
    }

    const float band = (float) (vintage ? std::min (prog.bandHz, 10000.0) : prog.bandHz);
    if (band != lastBand)
    {
        lastBand = band;
        bandIn.lowPass (rate, std::min ((double) band, 0.45 * rate));
    }

    // A change of program: fade the tail out (20 ms), move the lines and empty them a piece per chunk, then let a fresh tail build.
    if (clearPart < 4)
    {
        constexpr int piece = 8192;
        auto& l = tankLine[(size_t) clearPart];
        l.clearPart (clearAt, piece);
        clearAt += piece;
        if (clearAt >= l.size())
        {
            clearAt = 0;
            if (++clearPart == 4)
            {
                for (auto& a : tankAp) a.line.clear();
                for (auto& a : inDiff) a.line.clear();
                damp = {};
                low = {};
                feedLeft = feedRight = 0.0f;
            }
        }
        for (int i = 0; i < n; ++i)
            pre.write (ch[0][i]);
        return;
    }

    const bool moving = programWanted != programNow;
    const float duckStep = (float) (1.0 / (0.02 * rate));
    const float freezeStep = (float) (1.0 / (0.03 * rate)) * (float) n;
    frozen = value (pFreeze) >= 0.5f ? std::min (1.0f, frozen + freezeStep) : std::max (0.0f, frozen - freezeStep);

    // Each delay's loss once round, for the middle and for the lows, from the times in seconds. Frozen, none.
    const double tMid = std::max (0.1, (double) value (pMid)), tBass = std::max (0.1, (double) value (pBass));
    std::array<float, 4> gMid {}, gLow {};
    for (int k = 0; k < 4; ++k)
    {
        const double len = tankLen[(size_t) k] + tankAp[(size_t) k].length;
        const double m = std::pow (10.0, -3.0 * len / (tMid * rate)), b = std::pow (10.0, -3.0 * len / (tBass * rate));
        const double hold = 0.999995;
        gMid[(size_t) k] = (float) (m + (hold - m) * frozen);
        gLow[(size_t) k] = (float) (b + (hold - b) * frozen) - gMid[(size_t) k];
    }

    // The unit ran at about 29.8 kHz, so its 10.9 kHz top was close to the highest it could carry: nearly no treble
    // loss. The same warp here (Treble against the old unit's top of 14.9 kHz) makes the top of the slider open too.
    const double trebleHz = (double) value (pTreble);
    const float trebleC = coeffFor (trebleHz * 14880.0 / std::max (14880.0 - trebleHz, 1.0) * prog.trebleX, rate);
    const float damping = trebleC + (1.0f - trebleC) * frozen;         // frozen: the highs are held too
    const float lowC = coeffFor (value (pXover), rate);

    const float k = prog.fixedDiff ? 0.75f : 0.35f + 0.065f * value (pDiff);
    const float in1 = prog.in1 * k, in2 = prog.in2 * k;
    const float dd1 = prog.dd1 * k, dd2 = prog.dd2 * k;
    const double wobble = value (pMod) * 0.1 * prog.modDepth * rate / designRate;
    const double lfoStep = prog.modHz / rate;

    // The tail is louder the longer it rings: take part of that back, so Mix means about the same at any time.
    const float amount = value (pReverb) * 0.1f * 1.4f * (float) std::pow (tMid / 2.2, -0.35);
    const float early = prog.early * (1.0f - value (pDepth) / 71.0f);
    const float feed = 1.0f - frozen;
    const double preTarget = value (pPre) * 0.001 * rate;

    const float width = value (pWidth) * 0.1f;
    constexpr int room = 64;
    float lefts[room], rights[room], ducks[room];
    float* const side = width > 0.0f && n <= room ? sideChunk() : nullptr;

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];

        if (moving)
        {
            duck = std::max (0.0f, duck - duckStep);
            if (duck <= 0.0f && clearPart == 99 && programWanted != programNow)
            {
                setProgram (programWanted);
                clearPart = 0;                          // from the next chunk on
                clearAt = 0;
            }
        }
        else
            duck = std::min (1.0f, duck + duckStep);

        preNow += std::clamp (preTarget - preNow, -0.0625, 0.0625);
        pre.write (x);

        // In: the top end trimmed, the old converter, smeared by the four all-passes.
        float v = bandIn.run (pre.read (preNow), 0);
        if (vintage) v = twelveBit (grainIn.run (v, 0));
        v = inDiff[0].run (v, in1);
        v = inDiff[1].run (v, in1);
        v = inDiff[2].run (v, in2);
        v = inDiff[3].run (v, in2);
        v *= feed;                                      // frozen: nothing new goes in, not even to the first sound
        const float firstSound = v;

        // The tank: two halves, each feeding the other.
        lfo += lfoStep;
        lfo -= std::floor (lfo);
        const double wl = wobble * std::sin (twoPi * lfo), wr = wobble * std::cos (twoPi * lfo);

        // Left half.
        float a = tankAp[0].run (v + feedRight, -dd1, wobble > 0.0 ? wobble + wl : 0.0);
        tankLine[0].write (a);
        float d = tankLine[0].readWhole ((int) tankLen[0] - 1);
        damp[0] += (d - damp[0]) * damping;
        d = damp[0];
        low[0] += (d - low[0]) * lowC;
        d = gMid[0] * d + gLow[0] * low[0];
        a = tankAp[1].run (d, dd2);
        tankLine[1].write (a);
        d = tankLine[1].readWhole ((int) tankLen[1] - 1);
        low[1] += (d - low[1]) * lowC;
        const float toRight = gMid[1] * d + gLow[1] * low[1];

        // Right half.
        a = tankAp[2].run (v + feedLeft, -dd1, wobble > 0.0 ? wobble + wr : 0.0);
        tankLine[2].write (a);
        d = tankLine[2].readWhole ((int) tankLen[2] - 1);
        damp[1] += (d - damp[1]) * damping;
        d = damp[1];
        low[2] += (d - low[2]) * lowC;
        d = gMid[2] * d + gLow[2] * low[2];
        a = tankAp[3].run (d, dd2);
        tankLine[3].write (a);
        d = tankLine[3].readWhole ((int) tankLen[3] - 1);
        low[3] += (d - low[3]) * lowC;
        const float toLeft = gMid[3] * d + gLow[3] * low[3];

        feedLeft = std::abs (toRight) < 1.0e-20f ? 0.0f : toRight;     // the left half's end goes to the right half
        feedRight = std::abs (toLeft) < 1.0e-20f ? 0.0f : toLeft;

        // Out: the seven taps each side, the first sound (Depth), the HPF, the old converter.
        const auto tapOf = [&] (const Tap& t, int at) -> float
        {
            const float s = t.from < 4 ? tankLine[(size_t) t.from].readWhole (at) : tankAp[(size_t) (t.from == 4 ? 1 : 3)].line.readWhole (at);
            return t.sign * s;
        };
        float l = 0.0f, r = 0.0f;
        for (int t = 0; t < 7; ++t)
        {
            l += tapOf (leftTaps[t], tapL[(size_t) t]);
            r += tapOf (rightTaps[t], tapR[(size_t) t]);
        }
        l = lowCut.run (0.6f * l + early * firstSound, 0);
        r = lowCut.run (0.6f * r + early * firstSound, 1);
        if (vintage)
        {
            l = grainOut2.run (grainOut.run (twelveBit (l), 0), 0);    // the converter, then its 10 kHz filter after it, as in the machine
            r = grainOut2.run (grainOut.run (twelveBit (r), 1), 1);
        }

        lefts[i & (room - 1)] = l;
        rights[i & (room - 1)] = r;
        ducks[i & (room - 1)] = duck;

        const float out = x + amount * duck * 0.5f * (l + r);
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }

    if (side != nullptr)
        for (int i = 0; i < n; ++i)
            side[i] = width * amount * ducks[i] * 0.5f * (lefts[i] - rights[i]);
}

} // namespace gigrig::fx
