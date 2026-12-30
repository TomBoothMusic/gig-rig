#include "Comp1176.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    /** What each ratio button does. On the original the buttons change more than the ratio: the higher the
        ratio, the higher the level at which it starts and the sharper it bends there (its manual: "the higher
        ratios also raise the threshold"). The manual gives no figures for how much, so the steps here are our
        own reading of its curves (28 Dec 2026). 4 to 1 is exactly as it has been since the first build, because
        that is the one Tom's sounds use: a guitar peaking around -20 dBFS sits just over its threshold with
        Input at 0, so the first turn of the knob already compresses. All buttons in is "somewhere between 12
        and 20 to 1" (the manual again), with the extra bite and the slowed attack below. */
    struct Curve { double ratio, thresholdDb, kneeDb; };

    Curve curveFor (int choice) noexcept
    {
        switch (choice)
        {
            case 0:  return { 4.0,  -24.0, 6.0 };
            case 1:  return { 8.0,  -22.5, 5.0 };
            case 2:  return { 12.0, -21.0, 4.0 };
            case 3:  return { 20.0, -19.0, 3.0 };
            default: return { 16.0, -24.0, 6.0 };     // all buttons in
        }
    }

    /** Front-panel 1..7 (7 fastest) to seconds, spaced evenly on a log scale. */
    double knobToSeconds (double knob, double slowest, double fastest) noexcept
    {
        const double t = (std::clamp (knob, 1.0, 7.0) - 1.0) / 6.0;
        return slowest * std::pow (fastest / slowest, t);
    }

    double coeffFor (double seconds, double rate) noexcept
    {
        return 1.0 - std::exp (-1.0 / std::max (1.0, seconds * rate));
    }

    // ---- The circuit's output end (30 Dec 2026). ----
    // Where a 4 to 1 unit starts to limit with Input at 0, in dB under full level: ours, so that the switch can be
    // thrown on a saved sound and the knobs still mean about what they did (the old one starts at -27 and has its
    // threshold at -24).
    constexpr double startsAtDb = -25.5;
    // The unit's most is +24 dBm, read here as full level (ours; the same reading as the source enhancer's).
    // Its manual: no more than 0.5% of distortion at +22 dBm. All of that is counted as the class A stage's
    // second harmonic (ours): 0.5% at 0.794 of full level.
    constexpr double lineSecond = 2.0 * 0.005 / 0.794;
    constexpr double lineKnee = 0.85, lineRoom = 0.30;
    // The output transformer: the manual's "within 1 dB from 20 Hz" is one low cut at 10 Hz.
    constexpr double ironHz = 10.0;
}

Comp1176::Comp1176()
{
    pInput   = addParam ("input",   "Input",   "dB", -20.0f, 30.0f, 0.0f);
    pOutput  = addParam ("output",  "Output",  "dB", -30.0f, 20.0f, 0.0f);
    pAttack  = addParam ("attack",  "Attack (7 = fast)",  "", 1.0f, 7.0f, 3.0f);
    pRelease = addParam ("release", "Release (7 = fast)", "", 1.0f, 7.0f, 5.0f);
    pRatio   = addChoice ("ratio",  "Ratio", { "4", "8", "12", "20", "All" }, 0);
    pMix     = addParam ("mix",     "Mix",     "%", 0.0f, 100.0f, 100.0f);
    pListenCut = addListenCut();
    pCircuit = addToggle ("circuit", "Circuit", false);     // off: the compressor of every build before 30 Dec 2026
}

void Comp1176::onPrepare (double rate, int)
{
    dcCoeff = 1.0 - (2.0 * 3.14159265358979 * 5.0 / rate);
    ironCoeff = std::exp (-2.0 * 3.14159265358979 * ironHz / rate);
    blendStep = (float) (1.0 / std::max (1.0, 0.020 * rate));
    listenLoop.set (rate, value (pListenCut));
    loop.set (rate, (int) std::lround (value (pRatio)), value (pAttack), value (pRelease));
    hears = fetlimiter::placeFor ((int) std::lround (value (pRatio))).hears;
    onReset();
}

void Comp1176::onReset() noexcept
{
    listen.clear();
    env = 0.0;
    grFast = grSlow = 0.0;
    meterDb = 0.0;
    dcX = {}; dcY = {};
    clearCircuit();
    blend = value (pCircuit) >= 0.5f ? 1.0f : 0.0f;
    setMeter (0.0f);
}

void Comp1176::clearCircuit() noexcept
{
    loop.clear();
    listenLoop.clear();
    heardLess = 0.0;
    ironX = {}; ironY = {};
}

void Comp1176::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
    {
        listen.set (sampleRate(), value (pListenCut));
        listenLoop.set (sampleRate(), value (pListenCut));
    }

    const float want = value (pCircuit) >= 0.5f ? 1.0f : 0.0f;

    // Steady, only one of the two is worked on: the old one's samples are the ones it always gave.
    if (blend == want)
    {
        setMeter (want > 0.5f ? runCircuit (ch, numCh, n) : runBefore (ch, numCh, n));
        return;
    }

    // A change of the switch: both run for 20 ms and fade over. The one coming in starts empty.
    if (blend == 0.0f || blend == 1.0f)
    {
        if (want > 0.5f)    clearCircuit();
        else                { env = 0.0; grFast = grSlow = 0.0; dcX = {}; dcY = {}; listen.clear(); }
    }

    float other[maxChannels][chunk];
    float* others[maxChannels];
    const int channels = std::min (numCh, (int) maxChannels), count = std::min (n, (int) chunk);
    for (int c = 0; c < channels; ++c)
    {
        std::copy (ch[c], ch[c] + count, other[c]);
        others[c] = other[c];
    }

    const float meterBefore = runBefore (ch, channels, count);
    const float meterCircuit = runCircuit (others, channels, count);
    for (int i = 0; i < count; ++i)
    {
        blend = want > blend ? std::min (want, blend + blendStep) : std::max (want, blend - blendStep);
        for (int c = 0; c < channels; ++c)
            ch[c][i] += blend * (other[c][i] - ch[c][i]);
    }
    setMeter (want > 0.5f ? meterCircuit : meterBefore);
}

float Comp1176::runBefore (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const int ratioChoice = (int) std::lround (value (pRatio));
    const bool allButtons = ratioChoice >= 4;
    const auto curve = curveFor (ratioChoice);
    const double slope = 1.0 - 1.0 / curve.ratio;
    const double thresholdDb = curve.thresholdDb, kneeDb = curve.kneeDb;

    // "All buttons" famously slows the attack a touch (the first transient pokes through).
    const double attackS = knobToSeconds (value (pAttack), 800.0e-6, 20.0e-6) * (allButtons ? 3.0 : 1.0);
    const double releaseS = knobToSeconds (value (pRelease), 1.1, 0.05);
    const double attackC = coeffFor (attackS, rate);
    const double releaseFastC = coeffFor (releaseS * 0.35, rate);
    const double releaseSlowC = coeffFor (releaseS * 2.0, rate);
    const double detectRelease = coeffFor (0.002, rate);     // the detector's own ripple filter

    const double inGain = dbToGain (value (pInput));
    const double outGain = dbToGain (value (pOutput));
    const double wet = value (pMix) * 0.01;
    const double colour = allButtons ? 0.10 : 0.03;          // FET colour per unit of squeeze

    for (int i = 0; i < n; ++i)
    {
        double level = 0.0;
        for (int c = 0; c < listened (numCh); ++c)      // a carried side signal is not listened to (Effect.h, SideRule)
            level = std::max (level, std::abs ((double) listen.run (ch[c][i], c) * inGain));

        // Peak detector: instant up, a 2 ms ripple filter down.
        env = level > env ? level : env + detectRelease * (level - env);
        const double levelDb = env > 1.0e-9 ? 20.0 * std::log10 (env) : -180.0;

        // Soft-knee gain computer.
        const double over = levelDb - thresholdDb;
        double target = 0.0;
        if (over >= kneeDb * 0.5)        target = over * slope;
        else if (over > -kneeDb * 0.5)   target = slope * (over + kneeDb * 0.5) * (over + kneeDb * 0.5) / (2.0 * kneeDb);
        if (allButtons && target > 0.0)  target *= 1.0 + 0.15 * std::min (1.0, target / 12.0);   // the extra bite

        // Attack pulls both stages down together; release lets the fast stage go first,
        // so a short peak recovers quickly and a long squeeze recovers slowly.
        if (target > grFast)  grFast += attackC * (target - grFast);
        else                  grFast += releaseFastC * (target - grFast);
        if (target > grSlow)  grSlow += attackC * 0.5 * (target - grSlow);
        else                  grSlow += releaseSlowC * (target - grSlow);
        const double gr = std::max (grFast * 0.7 + grSlow * 0.3, 0.0);
        const double g = dbToGain ((float) -gr);
        meterDb = gr;

        const double squeeze = std::min (1.0, gr / 20.0) * colour;
        for (int c = 0; c < numCh; ++c)
        {
            const double dry = ch[c][i];
            double y = dry * inGain * g;
            // A touch of even-order FET colour, more as it squeezes harder. It adds a little
            // DC, which a 5 Hz blocker takes out again.
            y += squeeze * y * std::abs (y) * 4.0;
            const double blocked = y - dcX[(size_t) c] + dcCoeff * dcY[(size_t) c];
            dcX[(size_t) c] = y;
            dcY[(size_t) c] = blocked;

            // Output, then the blend with the dry guitar (Mix below 100%).
            ch[c][i] = (float) ((blocked * wet + dry * (1.0 - wet)) * outGain);
        }
    }

    return (float) -meterDb;
}

float Comp1176::runCircuit (float* const* ch, int numCh, int n) noexcept
{
    using namespace fetlimiter;
    const double rate = sampleRate();
    const int button = (int) std::lround (value (pRatio));

    if (anyChanged())
    {
        loop.set (rate, button, value (pAttack), value (pRelease));
        hears = placeFor (button).hears;
    }

    // Into volts and back. With Input at 0 a 4 to 1 unit starts to limit where the old one did (`startsAtDb` under
    // full level); under that the level out is the level in, as the unit's "Q bias" is set with its 1 dB counted in.
    const double restGain = 1.0 + steep * restOver;
    const double toVolts = drainAtThreshold * restGain / std::pow (10.0, startsAtDb / 20.0) * dbToGain (value (pInput));
    const double fromVolts = restGain / (drainAtThreshold * restGain / std::pow (10.0, startsAtDb / 20.0));
    const double outGain = dbToGain (value (pOutput));
    const double wet = value (pMix) * 0.01;
    const bool cut = ! ListenCut::isOff (value (pListenCut));
    const int heard = listened (numCh);
    double over = loop.over();

    for (int i = 0; i < n; ++i)
    {
        double biggest = 0.0;
        for (int c = 0; c < heard; ++c)
            biggest = std::max (biggest, std::abs ((double) ch[c][i]));

        over = loop.tick (biggest * toVolts, heardLess);

        double heardNow = 0.0, plainNow = 0.0;
        for (int c = 0; c < numCh; ++c)
        {
            const double dry = ch[c][i];
            const double onFet = Fet::divide (dry * toVolts, over);

            if (cut && c < heard)
            {
                // SC HPF: what the low cut takes off the detector's signal, for the next sample's sum.
                heardNow = std::max (heardNow, std::abs ((double) listenLoop.run ((float) (onFet * hears), c)));
                plainNow = std::max (plainNow, std::abs (onFet * hears));
            }

            // The output stage: the Output control, then the class A line amplifier (a trace of second harmonic,
            // more the louder it plays, and a rounded ceiling where the unit runs out) and the transformer's low end.
            double y = onFet * fromVolts * outGain;
            y += lineSecond * y * y;
            if (const double a = std::abs (y); a > lineKnee)
                y = std::copysign (lineKnee + lineRoom * std::tanh ((a - lineKnee) / lineRoom), y);
            const double out = y - ironX[(size_t) c] + ironCoeff * ironY[(size_t) c];
            ironX[(size_t) c] = y;
            ironY[(size_t) c] = out;

            ch[c][i] = (float) (out * wet + dry * (1.0 - wet) * outGain);
        }
        heardLess = cut ? heardNow - plainNow : 0.0;
    }

    // The meter: how far the transistor has turned the sound down from where it rests (the unit's meter is set
    // up to read 0 at rest and to track at 10 dB).
    return (float) -std::max (0.0, 20.0 * std::log10 ((1.0 + steep * std::max (over, 0.0)) / restGain));
}

} // namespace gigrig::fx
