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
        { 0.45, 0.80f, 0.70f,  0.65f, 0.50f, 12000.0, 1.00,  8.0, 1.0, 0.00f, false, false },   // Chorus A: no tank (its own path, chorusChunk)
    };

    // Chorus A's voices: where each sits (ms, after Pre-Dly) and how far Mode Enh at 10 lets it wander either way. The first
    // two pairs overlap (the manual: set them level for phasing and flanging); pairs 3 and 4 go through the diffusers.
    constexpr double voiceAt[8]   { 8.0, 9.5, 11.0, 12.5, 19.0, 23.0, 31.0, 37.0 };
    constexpr double voiceRoam = 3.0;

    // E/L's early reflections: the pattern's span at a program's size 1 (ms; a Room is under half of it, a Large hall half as
    // long again), where it starts, and the light smear after it (ms, left 1, left 2, right 1, right 2).
    constexpr double erSpanMs = 70.0, erStartMs = 2.5;
    constexpr double erDiffMs[4] { 2.9, 4.3, 3.4, 5.1 };
    // The two parts matched in loudness at Early 50 (measured on noise, Sm Hall B, Mid 2.2 s, Depth 21: the checks hold it).
    constexpr float erLevel = 1.36f;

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
    pProgram = addChoice ("program", "Program", { "Sm Hall B", "Vocal Plate", "Lg Hall B", "Chamber", "Perc Plate A", "Sm Hall A", "Room A", "CD Plate A", "Chorus A" }, 6);   // Room A to start (Tom, 28 Dec 2026)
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
    pDecayOpt = addToggle ("decayopt", "Decay Opt", true);                 // the unit's button 8: shorter while you play
    pSplit   = addToggle ("split",   "E/L",     false);                     // not on the unit (28 Dec 2026): early and late apart
    pEarly   = addParam ("early",    "Early",   "%",  0.0f, 100.0f, 50.0f); // with E/L on: the early part's share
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

    pre.setMaxSamples ((int) ((0.2 + 0.045) * rate) + 16);    // Pre-Dly, then Chorus A's furthest voice
    erLine.setMaxSamples ((int) ((erStartMs + erSpanMs * biggest) * 0.001 * rate) + 16);
    for (int k = 0; k < 4; ++k)
        erDiff[(size_t) k].line.setMaxSamples ((int) (erDiffMs[k] * biggest * 0.001 * rate) + 16);
    grainIn.lowPass (rate, std::min (10000.0, 0.45 * rate));
    grainOut.lowPass (rate, std::min (10000.0, 0.45 * rate), 0.5412);
    grainOut2.lowPass (rate, std::min (10000.0, 0.45 * rate), 1.3066);     // the two together: a steep 10 kHz top
    lastLowCut = lastBand = -1.0f;
    inFall = (float) std::exp (-1.0 / (0.08 * rate));
    peakFall = (float) std::exp (-1.0 / (3.0 * rate));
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

    for (int k = 0; k < 4; ++k)
        erDiff[(size_t) k].length = std::max (2.0, std::round (erDiffMs[k] * table[programNow].size * 0.001 * rate));
    lastErDepth = -1.0f;
    setEarlyTaps();
}

/** The early reflections' pattern for the program's size and Depth. The taps spread like a room's: few at first, closer
    together later; left and right differ. Depth 0 is a near source (the first reflections loudest, falling about 20 dB over the
    pattern); at 71 the pattern's weight is later and even, so nothing stands out at its start and the source sits back. */
void ClassicReverb::setEarlyTaps() noexcept
{
    const double rate = sampleRate();
    const double size = table[(size_t) std::max (programNow, 0)].size;
    const float depth = std::clamp (value (pDepth) / 71.0f, 0.0f, 1.0f);
    lastErDepth = value (pDepth);
    std::uint32_t r = 2240u;
    const auto random = [&r]() { r = r * 1664525u + 1013904223u; return (double) (r >> 8) / 16777216.0; };     // 0 .. 1

    const auto make = [&] (std::array<int, erTaps>& at, std::array<float, erTaps>& sign, std::array<float, erTaps>& gain)
    {
        double sum = 0.0;
        for (int i = 0; i < erTaps; ++i)
        {
            const double u = std::clamp ((i + 0.2 + 0.6 * random()) / erTaps, 0.0, 1.0);
            at[(size_t) i] = (int) std::round ((erStartMs + erSpanMs * size * std::pow (u, 0.7)) * 0.001 * rate);
            sign[(size_t) i] = random() < 0.5 ? -1.0f : 1.0f;
            const double fall = 2.3 - 2.8 * depth;                       // near: -20 dB over the pattern; far: a little rising
            const double near = depth > 0.0f && i == 0 ? 1.0 - 0.6 * depth : 1.0;   // far away, the very first is no louder
            gain[(size_t) i] = (float) (std::exp (-fall * u) * near * (0.75 + 0.5 * random()));
            sum += (double) gain[(size_t) i] * gain[(size_t) i];
        }
        const float norm = (float) (1.0 / std::sqrt (std::max (sum, 1.0e-12)));
        for (auto& g : gain) g *= norm;
    };
    make (erAtL, erSignL, erGainL);
    make (erAtR, erSignR, erGainR);
}

void ClassicReverb::onReset() noexcept
{
    for (auto& a : inDiff) a.line.clear();
    for (auto& a : tankAp) a.line.clear();
    for (auto& l : tankLine) l.clear();
    pre.clear();
    erLine.clear();
    for (auto& a : erDiff) a.line.clear();
    splitNow = value (pSplit) >= 0.5f ? 1.0f : 0.0f;
    earlyNow = value (pEarly) * 0.01f;
    damp = {};
    low = {};
    feedLeft = feedRight = 0.0f;
    inNow = inPeak = playing = optNow = 0.0f;
    gainsKnown = false;
    compKnown = false;
    bandIn.clear(); grainIn.clear(); grainOut.clear(); grainOut2.clear(); lowCut.clear();
    lfo = 0.0;
    programWanted = (int) std::lround (value (pProgram));
    setProgram (programWanted);
    duck = 1.0f;
    frozen = value (pFreeze) >= 0.5f ? 1.0f : 0.0f;
    clearPart = 99;
    clearAt = 0;
    preNow = value (pPre) * 0.001 * sampleRate();
    for (auto& v : voices) v = {};
    pairKnown = false;
    seed = 22422u;
}

double ClassicReverb::nextRandom() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return (double) (seed >> 8) / 8388608.0 - 1.0;
}

/** Chorus A, the unit's ninth program: eight voices, four a side, each a delay that wanders at random on its own, so the copies
    never line up. Bass, Mid, Cross and Treble are each the level of one pair (left and right), a straight fader: halfway is 6 dB
    down, as the manual says. Diff smears pairs 3 and 4 into clusters of echoes; Mode Enh is how far the voices wander; Pre-Dly
    comes before them all. No tail, so Decay Opt and Freeze do nothing here. */
void ClassicReverb::chorusChunk (float* const* ch, int numCh, int n, float amount, bool vintage) noexcept
{
    const double rate = sampleRate();
    const auto fader = [&] (int p)
    {
        const auto& info = params()[(size_t) p];
        return (float) (std::log (std::max ((double) value (p), (double) info.min) / info.min) / std::log ((double) info.max / info.min));
    };
    const std::array<float, 4> wanted { fader (pBass), fader (pMid), fader (pXover), fader (pTreble) };
    if (! pairKnown) { pairGain = wanted; pairKnown = true; }
    const float glide = (float) (1.0 - std::exp (-1.0 / (0.01 * rate)));

    const double roam = value (pMod) * 0.1 * voiceRoam * 0.001 * rate;
    const double ms = 0.001 * rate;
    const float g = 0.3f + 0.04f * value (pDiff);                 // a short cluster, never a tail of its own
    const double preTarget = value (pPre) * 0.001 * rate;
    const double follow = 1.0 - std::exp (-1.0 / (0.12 * rate));     // two gentle followers: a smooth, never stepping, wander
    const float width = value (pWidth) * 0.1f;
    constexpr int room = 64;
    float lefts[room], rights[room], ducks[room];
    float* const side = width > 0.0f && n <= room ? sideChunk() : nullptr;
    const bool moving = programWanted != programNow;
    const float duckStep = (float) (1.0 / (0.02 * rate));

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];
        if (moving)
        {
            duck = std::max (0.0f, duck - duckStep);
            if (duck <= 0.0f && clearPart == 99)
            {
                setProgram (programWanted);
                clearPart = 0;
                clearAt = 0;
            }
        }
        else
            duck = std::min (1.0f, duck + duckStep);

        preNow += std::clamp (preTarget - preNow, -0.0625, 0.0625);
        pre.write (x);
        for (int k = 0; k < 4; ++k) pairGain[(size_t) k] += (wanted[(size_t) k] - pairGain[(size_t) k]) * glide;

        float side4[2] = { 0.0f, 0.0f }, near[2] = { 0.0f, 0.0f };
        for (int v = 0; v < 8; ++v)
        {
            auto& vo = voices[(size_t) v];
            if (--vo.left <= 0)
            {
                vo.target = nextRandom();
                vo.left = (int) ((0.25 + 0.25 * (nextRandom() + 1.0)) * rate);      // a new place every 0.25 to 0.75 s
            }
            vo.mid += (vo.target - vo.mid) * follow;
            vo.cur += (vo.mid - vo.cur) * follow;
            // The fade goes on the way in as well as on the way out: a voice that started at full would ring the diffusers.
            const float s = pre.read (preNow + voiceAt[v] * ms + roam * vo.cur) * pairGain[(size_t) (v / 2)] * duck;
            (v < 4 ? near : side4)[v & 1] += s;
        }

        // Pairs 3 and 4 smeared by the diffusers (two a side), pairs 1 and 2 as they are.
        float dl = inDiff[0].run (side4[0], g);
        dl = inDiff[1].run (dl, g);
        float dr = inDiff[2].run (side4[1], g);
        dr = inDiff[3].run (dr, g);

        float l = lowCut.run (near[0] + dl, 0);
        float r = lowCut.run (near[1] + dr, 1);
        if (vintage)
        {
            l = grainOut2.run (grainOut.run (twelveBit (l), 0), 0);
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
                for (auto& a : erDiff) a.line.clear();
                damp = {};
                low = {};
                feedLeft = feedRight = 0.0f;
                clearPart = 99;                         // done: the next change of program may come (build 733 left it at 4,
                                                        // so a second change never happened and the reverb went silent)
            }
        }
        for (int i = 0; i < n; ++i)
            pre.write (ch[0][i]);
        return;
    }

    if (programNow == chorusProgram)
    {
        chorusChunk (ch, numCh, n, value (pReverb) * 0.1f, vintage);
        return;
    }

    const bool moving = programWanted != programNow;
    const float duckStep = (float) (1.0 / (0.02 * rate));
    const float freezeStep = (float) (1.0 / (0.03 * rate)) * (float) n;
    frozen = value (pFreeze) >= 0.5f ? std::min (1.0f, frozen + freezeStep) : std::max (0.0f, frozen - freezeStep);

    // Decay Opt (the unit's button 8): while you play, the tail rings shorter, so it never clouds what comes next; in a gap
    // or at the end it goes back to the set times. "Playing" is the input within 12 dB of its own recent peak (fully) to
    // 24 dB under it (not at all), so it works at any level. Off (and once settled) the times are exactly as set.
    const float optTarget = value (pDecayOpt) >= 0.5f ? playing : 0.0f;
    const float optRise = (float) (1.0 - std::exp (-n / (0.02 * rate))), optFall = (float) (1.0 - std::exp (-n / (0.25 * rate)));
    optNow += (optTarget - optNow) * (optTarget > optNow ? optRise : optFall);
    if (optTarget == 0.0f && optNow < 1.0e-6f) optNow = 0.0f;
    const double shorter = 1.0 - (double) optLoss * (double) optNow;

    // Each delay's loss once round, for the middle and for the lows, from the times in seconds. Frozen, none.
    const double tMidSet = std::max (0.1, (double) value (pMid));
    const double tMid = tMidSet * shorter, tBass = std::max (0.1, (double) value (pBass)) * shorter;
    std::array<float, 4> gMid {}, gLow {};
    for (int k = 0; k < 4; ++k)
    {
        const double len = tankLen[(size_t) k] + tankAp[(size_t) k].length;
        const double m = std::pow (10.0, -3.0 * len / (tMid * rate)), b = std::pow (10.0, -3.0 * len / (tBass * rate));
        const double hold = 0.999995;
        gMid[(size_t) k] = (float) (m + (hold - m) * frozen);
        gLow[(size_t) k] = (float) (b + (hold - b) * frozen) - gMid[(size_t) k];
    }
    if (! gainsKnown) { gMidWas = gMid; gLowWas = gLow; gainsKnown = true; }
    std::array<float, 4> gMidStep {}, gLowStep {};
    for (int k = 0; k < 4; ++k)
    {
        gMidStep[(size_t) k] = (gMid[(size_t) k] - gMidWas[(size_t) k]) / (float) n;
        gLowStep[(size_t) k] = (gLow[(size_t) k] - gLowWas[(size_t) k]) / (float) n;
    }
    std::array<float, 4> gM = gMidWas, gL = gLowWas;       // glide from last chunk's to this one's, sample by sample
    gMidWas = gMid;
    gLowWas = gLow;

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

    // The tail is louder the longer it rings: take part of that back, so Mix means about the same at any time. The
    // correction follows Mid slowly (about half a second), as the tail's own level does, so a Mid flung from 70 s to
    // 0.6 s never turns up a tail that is still full of the long one.
    const float compWanted = (float) std::log (tMidSet / 2.2);
    if (! compKnown) { compNow = compWanted; compKnown = true; }
    compNow += (compWanted - compNow) * (float) (1.0 - std::exp (-n / (0.5 * rate)));
    const float amount = value (pReverb) * 0.1f * 1.4f * std::exp (-0.35f * compNow);
    const float early = prog.early * (1.0f - value (pDepth) / 71.0f);
    const float feed = 1.0f - frozen;
    const double preTarget = value (pPre) * 0.001 * rate;

    const float width = value (pWidth) * 0.1f;
    constexpr int room = 64;
    float lefts[room], rights[room], ducks[room];
    float* const side = width > 0.0f && n <= room ? sideChunk() : nullptr;

    // E/L: early reflections and the tail apart, Early the early part's share. Off and settled, none of it is worked out, so
    // the sound is the one before it existed, to the last sample. It glides in and out (20 ms), and so does Early.
    const float splitTarget = value (pSplit) >= 0.5f ? 1.0f : 0.0f, earlyTarget = value (pEarly) * 0.01f;
    const bool splitting = splitTarget > 0.0f || splitNow > 0.0f;
    const float splitGlide = (float) (1.0 - std::exp (-1.0 / (0.02 * rate)));
    if (splitting && value (pDepth) != lastErDepth)
        setEarlyTaps();
    const float erSmear = prog.fixedDiff ? 0.6f : std::min (0.75f, 0.35f + 0.03f * value (pDiff) + 0.15f * value (pDepth) / 71.0f);
    const float erScale = erLevel * std::exp (0.35f * compNow) / 0.6f;     // the early part leaves Mid's level correction out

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

        // Decay Opt's ears: how loud the input is now (quick) against how loud it has been lately (slow).
        const float level = std::abs (x);
        inNow = level > inNow ? level : inNow * inFall;
        inPeak = level > inPeak ? level : inPeak * peakFall;

        preNow += std::clamp (preTarget - preNow, -0.0625, 0.0625);
        pre.write (x);

        // In: the top end trimmed, the old converter, smeared by the four all-passes.
        float v = bandIn.run (pre.read (preNow), 0);
        if (vintage) v = twelveBit (grainIn.run (v, 0));
        if (splitting) erLine.write (v * feed);
        v = inDiff[0].run (v, in1);
        v = inDiff[1].run (v, in1);
        v = inDiff[2].run (v, in2);
        v = inDiff[3].run (v, in2);
        v *= feed;                                      // frozen: nothing new goes in, not even to the first sound
        const float firstSound = v;

        // The tank: two halves, each feeding the other.
        for (int k = 0; k < 4; ++k) { gM[(size_t) k] += gMidStep[(size_t) k]; gL[(size_t) k] += gLowStep[(size_t) k]; }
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
        d = gM[0] * d + gL[0] * low[0];
        a = tankAp[1].run (d, dd2);
        tankLine[1].write (a);
        d = tankLine[1].readWhole ((int) tankLen[1] - 1);
        low[1] += (d - low[1]) * lowC;
        const float toRight = gM[1] * d + gL[1] * low[1];

        // Right half.
        a = tankAp[2].run (v + feedLeft, -dd1, wobble > 0.0 ? wobble + wr : 0.0);
        tankLine[2].write (a);
        d = tankLine[2].readWhole ((int) tankLen[2] - 1);
        damp[1] += (d - damp[1]) * damping;
        d = damp[1];
        low[2] += (d - low[2]) * lowC;
        d = gM[2] * d + gL[2] * low[2];
        a = tankAp[3].run (d, dd2);
        tankLine[3].write (a);
        d = tankLine[3].readWhole ((int) tankLen[3] - 1);
        low[3] += (d - low[3]) * lowC;
        const float toLeft = gM[3] * d + gL[3] * low[3];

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
        if (splitting)
        {
            splitNow += (splitTarget - splitNow) * splitGlide;
            earlyNow += (earlyTarget - earlyNow) * splitGlide;
            if (splitTarget == 0.0f && splitNow < 1.0e-6f) splitNow = 0.0f;
            float el = 0.0f, er = 0.0f;
            for (int t = 0; t < erTaps; ++t)
            {
                el += erSignL[(size_t) t] * erGainL[(size_t) t] * erLine.readWhole (erAtL[(size_t) t]);
                er += erSignR[(size_t) t] * erGainR[(size_t) t] * erLine.readWhole (erAtR[(size_t) t]);
            }
            el = erDiff[1].run (erDiff[0].run (el, erSmear), erSmear);
            er = erDiff[3].run (erDiff[2].run (er, erSmear), erSmear);
            const float lateShare = (1.0f - earlyNow) * 0.6f, earlyShare = earlyNow * 0.6f * erScale;
            const float lWas = 0.6f * l + early * firstSound, rWas = 0.6f * r + early * firstSound;
            l = lWas + splitNow * (lateShare * l + earlyShare * el - lWas);
            r = rWas + splitNow * (lateShare * r + earlyShare * er - rWas);
        }
        else
        {
            l = 0.6f * l + early * firstSound;      // as before E/L, to the last sample
            r = 0.6f * r + early * firstSound;
        }
        l = lowCut.run (l, 0);
        r = lowCut.run (r, 1);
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

    const float under = inPeak > 1.0e-5f && inNow > 0.0f ? 20.0f * std::log10 (inNow / inPeak) : -99.0f;
    playing = std::clamp ((under + 24.0f) / 12.0f, 0.0f, 1.0f);
    if (inNow < 1.0e-30f) inNow = 0.0f;
    if (inPeak < 1.0e-30f) inPeak = 0.0f;

    if (side != nullptr)
        for (int i = 0; i < n; ++i)
            side[i] = width * amount * ducks[i] * 0.5f * (lefts[i] - rights[i]);
}

} // namespace gigrig::fx
