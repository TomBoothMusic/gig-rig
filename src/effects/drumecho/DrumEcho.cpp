#include "DrumEcho.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    // Drum: New, Used, Old. Between them the figures glide.
    constexpr double wheelOf[3]   { 0.0003, 0.0009, 0.0022 };       // the slow once-a-turn wander, as a share of each head's time
    constexpr double shimmerOf[3] { 0.00005, 0.00012, 0.00028 };    // the drive wheel's quick shimmer
    constexpr double driveOf[3]   { 1.0, 1.25, 1.6 };               // how soon the valves and the band run out of room
    constexpr double cutOf[3]     { 6200.0, 4600.0, 3200.0 };       // the heads' top, Hz
    constexpr double thinOf[3]    { 90.0, 120.0, 160.0 };           // the heads' low end, Hz

    double between (const double* table, float age) noexcept
    {
        const float a = std::clamp (age, 0.0f, 2.0f);
        const int i = a >= 1.0f ? 1 : 0;
        return table[i] + (table[i + 1] - table[i]) * (double) (a - (float) i);
    }

    const std::vector<std::string>& places()
    {
        static const std::vector<std::string> p { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12" };
        return p;
    }
}

bool DrumEcho::headPicked (int place, int head) noexcept
{
    //                           1  2  3  4  5  6  7  8  9  10 11 12
    static const int one[12]   { 1, 0, 0, 0, 1, 0, 0, 1, 0, 1, 0, 1 };
    static const int two[12]   { 0, 1, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1 };
    static const int three[12] { 0, 0, 1, 0, 0, 1, 1, 1, 0, 1, 1, 1 };
    static const int four[12]  { 0, 0, 0, 1, 0, 0, 1, 0, 1, 0, 1, 1 };
    const int p = std::clamp (place, 0, 11);
    return (head == 0 ? one[p] : head == 1 ? two[p] : head == 2 ? three[p] : four[p]) != 0;
}

DrumEcho::DrumEcho()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings go at the end.
    // Names and the 0 to 10 scales are the unit's own (its owner's booklet, the second model's operating instructions).
    pInput    = addParam ("input",     "Input Control",   "", 0.0f, 10.0f, 5.0f);
    pSwell    = addParam ("swell",     "Length of Swell", "", 0.0f, 10.0f, 4.0f);
    pVolume   = addParam ("volume",    "Volume",          "", 0.0f, 10.0f, 5.0f);
    pTone     = addParam ("tone",      "Bass/Treble",     "", 0.0f, 10.0f, 5.0f);
    pSelector = addChoice ("selector", "Selector", { "Echo", "Rep", "Swell" }, rep);
    pSwitch   = addChoice ("switch",   "Switch", places(), 3);
    pTime     = addParam ("time",      "Delay",           "ms", 160.0f, 600.0f, 300.0f, 0.0f);      // the drum's weight is its glide
    pFollow   = addToggle ("follow",   "Sync", false);
    pDivision = addChoice ("division", "Div", sync::names(), 0);
    pDrum     = addChoice ("drum",     "Drum", { "New", "Used", "Old" }, 0);
    pWidth    = addParam ("width",     "Width",           "", 0.0f, 10.0f, 0.0f);
    pMix      = addParam ("mix",       "Mix",             "%", 0.0f, 100.0f, 100.0f);
}

void DrumEcho::headTargets (std::array<float, numHeads>& play, std::array<float, numHeads>& back) const noexcept
{
    const int place = (int) std::lround (value (pSwitch)), sel = (int) std::lround (value (pSelector));
    int picked = 0;
    for (int k = 0; k < numHeads; ++k)
        picked += headPicked (place, k) ? 1 : 0;

    // More heads, each a little quieter: as loud together.
    const float each = 1.0f / std::sqrt ((float) std::max (1, picked));
    for (int k = 0; k < numHeads; ++k)
    {
        const bool in = headPicked (place, k);
        play[(size_t) k] = sel == swell ? 0.5f : in ? each : 0.0f;
        back[(size_t) k] = sel == echo ? 0.0f : in ? each : 0.0f;
    }
}

double DrumEcho::targetHeadOne() const noexcept
{
    // Sync: the drum's speed is set so the last head heard lands on the note value.
    if (value (pFollow) > 0.5f && tempo() > 20.0)
    {
        int last = numHeads - 1;
        if ((int) std::lround (value (pSelector)) != swell)
        {
            const int place = (int) std::lround (value (pSwitch));
            for (int k = 0; k < numHeads; ++k)
                if (headPicked (place, k))
                    last = k;
        }
        return std::clamp (sync::beats ((int) std::lround (value (pDivision))) * 60.0 / tempo() / (double) (last + 1), 0.02, 0.25);
    }

    return (double) value (pTime) * 0.001 / (double) numHeads;
}

void DrumEcho::onPrepare (double rate, int maxBlock)
{
    const int longest = (int) (0.25 * numHeads * 1.05 * rate) + 1024;
    line.setMaxSamples (longest);
    sideLine.prepare (longest);
    useSide (maxBlock);
    onReset();
}

void DrumEcho::onReset() noexcept
{
    line.clear();
    sideLine.reset();
    path.clear(); sidePath.clear();
    tone.clear(); sideTone.clear();
    wheel.phase = 0.0; shimmer.phase = 0.3; shimmerTwo.phase = 0.7;
    headTargets (playNow, backNow);
    headOneNow = targetHeadOne();
    ageNow = value (pDrum);
    level = 0.0f;
    lastTone = lastAge = -1.0f;
}

void DrumEcho::setFilters (double rate) noexcept
{
    if (ageNow != lastAge)
    {
        lastAge = ageNow;
        path.low.lowPass (rate, std::min (0.4 * rate, between (cutOf, ageNow)), 0.6);
        path.high.highPass (rate, between (thinOf, ageNow));
        sidePath.low.b0 = path.low.b0; sidePath.low.b1 = path.low.b1; sidePath.low.b2 = path.low.b2; sidePath.low.a1 = path.low.a1; sidePath.low.a2 = path.low.a2;
        sidePath.high.b0 = path.high.b0; sidePath.high.b1 = path.high.b1; sidePath.high.a1 = path.high.a1;
    }

    if (value (pTone) != lastTone)
    {
        // One knob: to the left the top comes down and the bottom up, to the right the other way, flat at 5.
        lastTone = value (pTone);
        const double t = (double) lastTone - 5.0;
        tone.bass.lowShelf (rate, 220.0, -t * 1.2);
        tone.treble.highShelf (rate, 2200.0, t * 2.0, 0.7);
        sideTone.bass.b0 = tone.bass.b0; sideTone.bass.b1 = tone.bass.b1; sideTone.bass.b2 = tone.bass.b2; sideTone.bass.a1 = tone.bass.a1; sideTone.bass.a2 = tone.bass.a2;
        sideTone.treble.b0 = tone.treble.b0; sideTone.treble.b1 = tone.treble.b1; sideTone.treble.b2 = tone.treble.b2; sideTone.treble.a1 = tone.treble.a1; sideTone.treble.a2 = tone.treble.a2;
    }
}

void DrumEcho::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();

    // The drum's wear glides, so a change of Drum never steps.
    ageNow += 0.02f * (value (pDrum) - ageNow);
    if (std::abs (value (pDrum) - ageNow) < 0.002f) ageNow = value (pDrum);
    setFilters (rate);

    std::array<float, numHeads> playTarget {}, backTarget {};
    headTargets (playTarget, backTarget);

    const double target = targetHeadOne();
    const double motor = 1.0 - std::exp (-1.0 / (0.25 * rate));
    const double mostPerSample = 0.2 / rate;                // the drum is never asked to run backwards past a head
    const float glide = (float) (1.0 - std::exp (-1.0 / (0.005 * rate)));

    // Input Control: how hard the valves and the drum are hit. 5 is as it comes; up to 12 dB harder above it, 4 dB
    // softer below. The ceiling comes down as it goes up and what is on the drum stays as loud as it went in, so a
    // turn of the knob changes the echo's warmth and never its loudness.
    const float inGain = dbToGain ((value (pInput) - 5.0f) * (value (pInput) >= 5.0f ? 2.4f : 0.8f));
    const float fb = value (pSwell) * 0.125f;                                   // once round at full strength at 8
    const float drive = (float) between (driveOf, ageNow);
    const double wheelDepth = between (wheelOf, ageNow), shimmerDepth = between (shimmerOf, ageNow);
    const float mix = value (pMix) * 0.01f;
    const float ceiling = 0.7f / (drive * inGain);
    const float lean = 0.18f, leanOff = std::tanh (lean);                       // the valves bend one way a little more than the other
    const float echoGain = mix * 1.4f * std::pow (value (pVolume) * 0.1f, 1.5f);
    const float meterGlide = (float) (1.0 - std::exp (-1.0 / (0.1 * rate)));

    const float width = value (pWidth) * 0.1f;
    float* const side = sideLine.start (width > 0.0f && n <= chunk) ? sideChunk() : nullptr;
    if (sideLine.clearSome())
    {
        sidePath.clear();
        sideTone.clear();
    }

    double readAt[chunk];
    float fed[chunk], plays[chunk][numHeads], backs[chunk][numHeads];

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];

        // The drum comes up to a new speed with its own weight.
        headOneNow += std::clamp ((target - headOneNow) * motor, -mostPerSample, mostPerSample);
        const double wander = 1.0 + wheelDepth * wheel.next (2.6, rate)
                                  + shimmerDepth * (0.7 * shimmer.next (23.0, rate) + 0.3 * shimmerTwo.next (37.0, rate));
        const double base = headOneNow * rate * wander;
        readAt[i] = base;
        fed[i] = x;

        float play = 0.0f, back = 0.0f;
        for (int k = 0; k < numHeads; ++k)
        {
            float& p = playNow[(size_t) k];
            float& b = backNow[(size_t) k];
            p += glide * (playTarget[(size_t) k] - p);
            b += glide * (backTarget[(size_t) k] - b);
            if (std::abs (p) < 1.0e-6f) p = 0.0f;
            if (std::abs (b) < 1.0e-6f) b = 0.0f;
            plays[i][k] = p;
            backs[i][k] = b;
            if (p > 0.0f || b > 0.0f)
            {
                const float head = line.read (std::max (2.0, base * (double) (k + 1)));
                play += p * head;
                back += b * head;
            }
        }

        float toDrum = path.run (x + fb * back);
        if (std::abs (toDrum) < 1.0e-20f) toDrum = 0.0f;
        line.write (ceiling * (std::tanh (toDrum / ceiling + lean) - leanOff));
        level += meterGlide * (std::abs (toDrum) - level);

        float wet = echoGain * tone.run (play);
        if (std::abs (wet) < 1.0e-20f) wet = 0.0f;
        if (std::abs (wet) > 0.5f)
            wet = wet > 0.0f ? 0.5f + 1.5f * std::tanh ((wet - 0.5f) / 1.5f) : -0.5f - 1.5f * std::tanh ((-wet - 0.5f) / 1.5f);     // singing by itself, it never gets past 2

        const float out = x + wet;
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }

    // Width: the second drum, the same heads at the same places, fed back upside down.
    if (side != nullptr)
        for (int i = 0; i < n; ++i)
        {
            float play = 0.0f, back = 0.0f;
            for (int k = 0; k < numHeads; ++k)
                if (plays[i][k] > 0.0f || backs[i][k] > 0.0f)
                {
                    const float head = sideLine.line.read (std::max (2.0, readAt[i] * (double) (k + 1)));
                    play += plays[i][k] * head;
                    back += backs[i][k] * head;
                }

            float toDrum = sidePath.run (fed[i] - fb * back);
            if (std::abs (toDrum) < 1.0e-20f) toDrum = 0.0f;
            sideLine.line.write (ceiling * (std::tanh (toDrum / ceiling + lean) - leanOff));
            float s = sideTone.run (play);
            if (std::abs (s) < 1.0e-20f) s = 0.0f;
            side[i] = std::clamp (width * echoGain * s, -2.0f, 2.0f);
        }

    // The magic eye: what goes onto the drum, Input Control counted in, against the level the unit calls full.
    setMeter (std::min (3.0f, gainToDb (level * inGain / 0.16f)));
}

} // namespace gigrig::fx
