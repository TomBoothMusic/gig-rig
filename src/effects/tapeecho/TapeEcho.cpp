#include "TapeEcho.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    // Tape: New, Used, Old. Between them the figures glide.
    constexpr double wowOf[3]     { 0.0012, 0.0035, 0.0080 };       // how far the slow wander moves each head's echo, as a share of its time
    constexpr double flutterOf[3] { 0.00006, 0.00016, 0.00040 };
    constexpr double driveOf[3]   { 1.0, 1.25, 1.6 };               // how soon the tape runs out of room
    constexpr double cutOf[3]     { 7000.0, 5200.0, 3600.0 };       // the heads' top at the middle of REPEAT RATE, Hz
    constexpr double thinOf[3]    { 70.0, 95.0, 130.0 };            // the heads' low end, Hz

    double between (const double* table, float age) noexcept
    {
        const float a = std::clamp (age, 0.0f, 2.0f);
        const int i = a >= 1.0f ? 1 : 0;
        return table[i] + (table[i + 1] - table[i]) * (double) (a - (float) i);
    }

    const std::vector<std::string>& modes()
    {
        static const std::vector<std::string> m { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "Reverb only" };
        return m;
    }
}

double TapeEcho::headOneSeconds (double repeatRate) noexcept
{
    return 0.177 * std::pow (0.069 / 0.177, std::clamp (repeatRate, 0.0, 10.0) / 10.0);
}

bool TapeEcho::headPlays (int mode, int head) noexcept
{
    //                                1  2  3  4  5  6  7  8  9  10 11 R
    static const int one[12]   { 1, 0, 0, 0, 1, 0, 0, 1, 0, 1, 1, 0 };
    static const int two[12]   { 0, 1, 0, 1, 0, 1, 0, 1, 1, 0, 1, 0 };
    static const int three[12] { 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 1, 0 };
    const int m = std::clamp (mode, 0, 11);
    return (head == 0 ? one[m] : head == 1 ? two[m] : three[m]) != 0;
}

TapeEcho::TapeEcho()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings go at the end.
    // Names and the 0 to 10 scales are the machine's own (its owner's manual, "Functions and uses of controls").
    pMode      = addChoice ("mode",     "Mode Selector", modes(), 1);
    pBass      = addParam ("bass",      "Bass",          "", 0.0f, 10.0f, 5.0f);
    pTreble    = addParam ("treble",    "Treble",        "", 0.0f, 10.0f, 5.0f);
    pReverb    = addParam ("reverb",    "Reverb Volume", "", 0.0f, 10.0f, 5.0f);
    pRate      = addParam ("rate",      "Repeat Rate",   "", 0.0f, 10.0f, 5.0f, 0.0f);      // the motor's weight is its glide
    pIntensity = addParam ("intensity", "Intensity",     "", 0.0f, 10.0f, 4.0f);
    pEcho      = addParam ("echo",      "Echo Volume",   "", 0.0f, 10.0f, 5.0f);
    pInput     = addParam ("input",     "Input",         "", 0.0f, 10.0f, 5.0f);
    pFollow    = addToggle ("follow",   "Sync", false);
    pDivision  = addChoice ("division", "Div", sync::names(), 0);
    pTape      = addChoice ("tape",     "Tape", { "New", "Used", "Old" }, 0);
    pWidth     = addParam ("width",     "Width",         "", 0.0f, 10.0f, 0.0f);
    pMix       = addParam ("mix",       "Mix",           "%", 0.0f, 100.0f, 100.0f);
}

double TapeEcho::targetHeadOne() const noexcept
{
    const int mode = (int) std::lround (value (pMode));
    int last = -1;
    for (int k = 0; k < numHeads; ++k)
        if (headPlays (mode, k))
            last = k;

    // Sync: the tape's speed is set so the last head heard lands on the note value. That can ask for a speed the
    // machine's motor never reached; the tape here runs from about a third of its slowest to twice its fastest.
    if (value (pFollow) > 0.5f && tempo() > 20.0 && last >= 0)
        return std::clamp (sync::beats ((int) std::lround (value (pDivision))) * 60.0 / tempo() / headRatio[last], 0.03, 0.42);

    return headOneSeconds (value (pRate));
}

void TapeEcho::onPrepare (double rate, int maxBlock)
{
    const int longest = (int) (0.42 * headRatio[numHeads - 1] * 1.05 * rate) + 1024;
    line.setMaxSamples (longest);
    sideLine.prepare (longest);
    useSide (maxBlock);

    const double lengthsMs[numSprings] { 29.3, 37.1, 43.9 };
    for (int s = 0; s < numSprings; ++s)
    {
        auto& sp = springs[(size_t) s];
        sp.length = lengthsMs[s] * 0.001 * rate;
        sp.line.setMaxSamples ((int) sp.length + 64);
        sp.low.lowPass (rate, 3600.0);
        sp.gain = (float) std::pow (10.0, -3.0 * (lengthsMs[s] * 0.001) / 2.2);         // rings for about 2.2 seconds
    }

    springDrive.highPass (rate, 260.0);
    springHigh.highPass (rate, 140.0);
    springSideHigh.highPass (rate, 140.0);
    onReset();
}

void TapeEcho::onReset() noexcept
{
    line.clear();
    sideLine.reset();
    path.clear(); sidePath.clear();
    back = sideBack = 0.0f;

    for (auto& s : springs)
    {
        s.ap.fill (0.0f);
        s.line.clear();
        s.low.clear();
        s.last = 0.0f;
    }

    springDrive.clear(); springHigh.clear(); springSideHigh.clear();
    wow.phase = 0.0; drift.phase = 0.6; flutter.phase = 0.25; flutterTwo.phase = 0.8; wobble.phase = 0.0;

    const int mode = (int) std::lround (value (pMode));
    int count = 0;
    for (int k = 0; k < numHeads; ++k)
        count += headPlays (mode, k) ? 1 : 0;
    for (int k = 0; k < numHeads; ++k)
        headNow[(size_t) k] = headPlays (mode, k) ? 1.0f / std::sqrt ((float) count) : 0.0f;

    const bool rev = reverbIn (mode) && value (pReverb) > 0.01f;
    reverbNow = rev ? 1.0f : 0.0f;
    springsLeft = rev ? 1 : 0;
    headOneNow = targetHeadOne();
    ageNow = value (pTape);
    level = 0.0f;
    lastBass = lastTreble = lastAge = -1.0f;
    lastCut = -1.0;
}

void TapeEcho::setFilters (double rate) noexcept
{
    // A slow tape loses its top: the heads' cut follows the tape's speed.
    const double cut = std::min (0.4 * rate, between (cutOf, ageNow) * std::clamp (std::pow (0.1105 / headOneNow, 0.6), 0.6, 1.5));

    if (std::abs (cut - lastCut) > 0.01 * lastCut || lastCut < 0.0)
    {
        lastCut = cut;
        path.low.lowPass (rate, cut, 0.62);
        sidePath.low.b0 = path.low.b0; sidePath.low.b1 = path.low.b1; sidePath.low.b2 = path.low.b2; sidePath.low.a1 = path.low.a1; sidePath.low.a2 = path.low.a2;
    }

    if (ageNow != lastAge)
    {
        lastAge = ageNow;
        path.high.highPass (rate, between (thinOf, ageNow));
        sidePath.high.b0 = path.high.b0; sidePath.high.b1 = path.high.b1; sidePath.high.a1 = path.high.a1;
    }

    if (value (pBass) != lastBass)
    {
        lastBass = value (pBass);
        path.bass.lowShelf (rate, 150.0, (lastBass - 5.0f) * 2.0);              // 10 dB either way, flat at 5
        sidePath.bass.b0 = path.bass.b0; sidePath.bass.b1 = path.bass.b1; sidePath.bass.b2 = path.bass.b2; sidePath.bass.a1 = path.bass.a1; sidePath.bass.a2 = path.bass.a2;
    }

    if (value (pTreble) != lastTreble)
    {
        lastTreble = value (pTreble);
        path.treble.highShelf (rate, 6000.0, (lastTreble - 5.0f) * 2.0, 0.7);     // the top of the echo, 10 dB either way: high enough that the heads' own loss keeps it from squealing
        sidePath.treble.b0 = path.treble.b0; sidePath.treble.b1 = path.treble.b1; sidePath.treble.b2 = path.treble.b2; sidePath.treble.a1 = path.treble.a1; sidePath.treble.a2 = path.treble.a2;
    }
}

void TapeEcho::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const int mode = (int) std::lround (value (pMode));

    // The tape's age glides, so a change of Tape never steps.
    ageNow += 0.02f * (value (pTape) - ageNow);
    if (std::abs (value (pTape) - ageNow) < 0.002f) ageNow = value (pTape);
    setFilters (rate);

    int count = 0;
    for (int k = 0; k < numHeads; ++k)
        count += headPlays (mode, k) ? 1 : 0;
    std::array<float, numHeads> headTarget {};
    for (int k = 0; k < numHeads; ++k)
        headTarget[(size_t) k] = headPlays (mode, k) ? 1.0f / std::sqrt ((float) count) : 0.0f;    // more heads, each a little quieter, as loud together

    const bool reverbWanted = reverbIn (mode) && value (pReverb) > 0.01f;
    if (reverbWanted)
        springsLeft = (int) (6.0 * rate);                   // out of use, the springs run on until they have rung out

    const double target = targetHeadOne();
    const double motor = 1.0 - std::exp (-1.0 / (0.25 * rate));
    const double mostPerSample = 0.3 / rate;                // the tape is never asked to run backwards past a head
    const float glide = (float) (1.0 - std::exp (-1.0 / (0.005 * rate)));

    // Input: how hard the tape is hit. 5 is as it comes; up to 12 dB harder above it, 4 dB softer below. The tape's
    // ceiling comes down as Input goes up, and what is on the tape stays as loud as it went in, so a turn of the knob
    // changes the echo's dirt and never its loudness.
    const float inGain = dbToGain ((value (pInput) - 5.0f) * (value (pInput) >= 5.0f ? 2.4f : 0.8f));
    const float fb = value (pIntensity) * 0.155f;                              // once round the loop at full strength at about 6.5
    const float drive = (float) between (driveOf, ageNow);
    const double wowDepth = between (wowOf, ageNow), flutterDepth = between (flutterOf, ageNow);
    const float mix = value (pMix) * 0.01f;
    const float ceiling = 0.7f / (drive * inGain);                            // where the tape runs out of room
    const float echoGain = mix * 1.4f * std::pow (value (pEcho) * 0.1f, 1.5f);
    const float reverbGain = mix * 1.2f * std::pow (value (pReverb) * 0.1f, 1.5f);
    const float a = (float) std::clamp (0.6 * std::pow (96000.0 / rate, 0.5), 0.3, 0.8);
    const float meterGlide = (float) (1.0 - std::exp (-1.0 / (0.1 * rate)));

    const float width = value (pWidth) * 0.1f;
    float* const side = sideLine.start (width > 0.0f && n <= chunk) ? sideChunk() : nullptr;
    if (sideLine.clearSome())
    {
        sidePath.clear();
        sideBack = 0.0f;
    }

    double readAt[chunk];
    float fed[chunk], heads[chunk][numHeads], springSide[chunk];

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];
        const float rec = x;

        // The motor comes up to its new speed with its own weight.
        headOneNow += std::clamp ((target - headOneNow) * motor, -mostPerSample, mostPerSample);
        const double wander = 1.0 + wowDepth * (0.65 * wow.next (0.42, rate) + 0.35 * drift.next (0.097, rate))
                                  + flutterDepth * (0.7 * flutter.next (6.1, rate) + 0.3 * flutterTwo.next (10.7, rate));
        const double base = headOneNow * rate * wander;
        readAt[i] = base;
        fed[i] = rec;

        float play = 0.0f;
        for (int k = 0; k < numHeads; ++k)
        {
            float& g = headNow[(size_t) k];
            g += glide * (headTarget[(size_t) k] - g);
            if (std::abs (g) < 1.0e-6f) g = 0.0f;
            heads[i][k] = g;
            if (g > 0.0f)
                play += g * line.read (std::max (2.0, base * headRatio[k]));
        }

        float echo = path.run (play);
        if (std::abs (echo) < 1.0e-20f) echo = 0.0f;
        back = echo;

        const float toTape = rec + fb * echo;
        line.write (ceiling * std::tanh (toTape / ceiling));
        level += meterGlide * (std::abs (toTape) - level);

        // The springs hear what goes to the record head.
        reverbNow += glide * ((reverbWanted ? 1.0f : 0.0f) - reverbNow);
        float spring = 0.0f, lean = 0.0f;

        if (springsLeft > 0)
        {
            if (! reverbWanted) --springsLeft;
            const float d = std::tanh (springDrive.run (toTape * reverbNow, 0));
            const double wob = 1.0 + 0.0008 * wobble.next (0.9, rate);

            for (int s = 0; s < numSprings; ++s)
            {
                auto& sp = springs[(size_t) s];
                float v = d + sp.gain * sp.last;
                for (auto& z : sp.ap)
                {
                    const float y = -a * v + z;
                    z = v + a * y;
                    v = y;
                }
                sp.line.write (v);
                float out = sp.low.run (sp.line.read (sp.length * wob), 0);
                if (std::abs (out) < 1.0e-20f) out = 0.0f;
                sp.last = out;
                spring += out;
                lean += s == 0 ? out : s == 2 ? -out : 0.0f;
            }

            spring = springHigh.run (spring, 0) * 0.5f;
            lean = springSideHigh.run (lean, 0) * 0.5f;
        }

        springSide[i] = reverbGain * lean;

        float wet = echoGain * echo + reverbGain * spring;
        if (std::abs (wet) > 0.5f)
            wet = wet > 0.0f ? 0.5f + 1.5f * std::tanh ((wet - 0.5f) / 1.5f) : -0.5f - 1.5f * std::tanh ((-wet - 0.5f) / 1.5f);     // singing by itself, it never gets past 2

        const float out = x + wet;
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }

    if (springsLeft > 0)
        for (auto& s : springs)
            for (auto& z : s.ap)
                if (std::abs (z) < 1.0e-20f) z = 0.0f;

    // Width: the second length of tape, the same heads at the same places, fed back upside down.
    if (side != nullptr)
        for (int i = 0; i < n; ++i)
        {
            float play = 0.0f;
            for (int k = 0; k < numHeads; ++k)
                if (heads[i][k] > 0.0f)
                    play += heads[i][k] * sideLine.line.read (std::max (2.0, readAt[i] * headRatio[k]));

            float echo = sidePath.run (play);
            if (std::abs (echo) < 1.0e-20f) echo = 0.0f;
            sideBack = echo;
            sideLine.line.write (ceiling * std::tanh ((fed[i] - fb * echo) / ceiling));
            side[i] = std::clamp (width * (echoGain * echo + springSide[i]), -2.0f, 2.0f);
        }

    // The meter: what goes to the tape, Input counted in, against the level the machine calls 0.
    setMeter (std::min (3.0f, gainToDb (level * inGain / 0.16f)));
}

} // namespace gigrig::fx
