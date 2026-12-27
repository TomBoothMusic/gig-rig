#include "DynDelay.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    constexpr double twoPi = 6.283185307179586;
    enum Wave { sine = 0, rand = 1, envelope = 2, trig = 3 };

    const std::vector<std::string>& waves()
    {
        static const std::vector<std::string> w { "SINE", "RAND", "ENV", "TRIG" };
        return w;
    }
}

double DynDelay::Mod::sine (double hz, double rate) noexcept
{
    phase += hz / rate;
    phase -= std::floor (phase);
    return std::sin (phase * twoPi);
}

double DynDelay::Mod::random (double hz, double rate) noexcept
{
    // A new place to go every half cycle, reached along half a cosine: as wide and about as quick as the sine, never the same twice.
    phase += 2.0 * hz / rate;

    if (phase >= 1.0)
    {
        phase -= std::floor (phase);
        from = to;
        seed = seed * 1664525u + 1013904223u;
        to = (double) (seed >> 8) / 8388608.0 - 1.0;
    }

    return from + (to - from) * (0.5 - 0.5 * std::cos (phase * 3.141592653589793));
}

double DynDelay::Mod::rampTo (bool up, double hz, double rate) noexcept
{
    ramp = std::clamp (ramp + (up ? hz : -hz) / rate, 0.0, 1.0);
    return ramp;
}

DynDelay::DynDelay()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings go at the end.
    // The names and ranges are the unit's own (its owner's manual, sections 5.2 to 5.7).
    pFollow     = addToggle ("follow",   "Sync", false);
    pDivision   = addChoice ("division", "Div", sync::names(), 0);
    pTime       = addParam ("time",      "Delay",    "ms", 0.5f, 4000.0f, 375.0f, 0.0f);    // crossfades on its own
    pFeedback   = addParam ("feedback",  "Feedback", "%",  0.0f, 99.0f, 25.0f);
    pMix        = addParam ("mix",       "Mix",      "%",  0.0f, 100.0f, 30.0f);
    pHigh       = addChoice ("fbhigh",   "High",     { "Off", "8 kHz", "4 kHz", "2 kHz" }, 0);
    pLow        = addChoice ("fblow",    "Low",      { "Off", "0.1 kHz", "0.2 kHz", "0.4 kHz" }, 0);
    pInv        = addToggle ("fbinv",    "F.Back Inv", false);

    pDelayMod   = addToggle ("dmod",     "Delay Mod", false);
    pDelayWave  = addChoice ("dwave",    "Wave",  waves(), sine);
    pDelaySpeed = addParam ("dspeed",    "Speed", "Hz", 0.1f, 10.0f, 1.0f);
    pDelayDepth = addParam ("ddepth",    "Depth", "%",  0.0f, 99.0f, 35.0f);

    pPanOn      = addToggle ("pandelay", "Pan Delay", false);
    pPan        = addParam ("pan",       "Pan",   "",   0.0f, 99.0f, 50.0f);                 // the unit's figures: 0 right, 50 centre, 99 left
    pPanMod     = addToggle ("panmod",   "Pan Mod", false);
    pPanWave    = addChoice ("pwave",    "Wave",  waves(), sine);
    pPanSpeed   = addParam ("pspeed",    "Speed", "Hz", 0.1f, 10.0f, 1.0f);
    pPanDepth   = addParam ("pdepth",    "Depth", "%",  0.0f, 99.0f, 99.0f);

    pDynMod     = addToggle ("dynmod",   "Dyn Mod", false);
    pDynWave    = addChoice ("dynwave",  "Wave",  waves(), trig);
    pDynSpeed   = addParam ("dynspeed",  "Speed", "Hz", 0.1f, 10.0f, 2.0f);
    pDynDepth   = addParam ("dyndepth",  "Depth", "%",  0.0f, 99.0f, 35.0f);
    pReverse    = addToggle ("reverse",  "Reverse", false);
    pThresh     = addParam ("thresh",    "Thresh", "dB", -48.0f, -24.0f, -36.0f);
}

double DynDelay::targetSamples() const noexcept
{
    const double s = sync::seconds (value (pFollow) > 0.5f, tempo(), (int) std::lround (value (pDivision)), value (pTime));
    return std::clamp (s, 0.0005, maxSeconds) * sampleRate();
}

void DynDelay::onPrepare (double rate, int maxBlock)
{
    useSide (maxBlock);
    line.setMaxSamples ((int) ((maxSeconds + 0.02) * rate) + 256);
    fadeLength = std::max (1, (int) (0.040 * rate));
    onReset();
}

void DynDelay::onReset() noexcept
{
    line.clear();
    loopHigh.clear();
    loopLow.clear();
    highNow = highHz[std::clamp ((int) std::lround (value (pHigh)), 0, 3)];
    lowNow = std::max (5.0, lowHz[std::clamp ((int) std::lround (value (pLow)), 0, 3)]);
    tapA = tapB = targetSamples();
    fadeLeft = 0;
    delayMod.clear (0x2290u);
    panMod.clear (0x1985u);
    dynMod.clear (0x0042u);
    sweep = 0.0;
    panNow = 0.0;
    panSide = false;
    env = 0.0;
    playing = false;
    holdLeft = 0;
    dynNow = fbDynNow = 1.0;
    invNow = value (pInv) > 0.5f ? -1.0 : 1.0;
    setMeter (0.0f);
}

void DynDelay::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();

    // The feedback's two filters glide to a new setting (a fifth of the way in octaves each chunk), so a step never clicks.
    {
        const double highTo = highHz[std::clamp ((int) std::lround (value (pHigh)), 0, 3)];
        const double lowTo = std::max (5.0, lowHz[std::clamp ((int) std::lround (value (pLow)), 0, 3)]);
        if (std::abs (highTo - highNow) > 1.0) highNow *= std::pow (highTo / highNow, 0.2); else highNow = highTo;
        if (std::abs (lowTo - lowNow) > 0.05)  lowNow *= std::pow (lowTo / lowNow, 0.2);   else lowNow = lowTo;
        loopHigh.lowPass (rate, std::min (highNow, rate * 0.45));
        loopLow.highPass (rate, lowNow);
    }

    // A new time starts a crossfade (one at a time; a later change waits for this one to end).
    const double target = targetSamples();
    if (fadeLeft == 0 && std::abs (target - tapA) > 0.5)
    {
        tapB = target;
        fadeLeft = fadeLength;
    }

    const double fb = value (pFeedback) * 0.01;
    const float wet = value (pMix) * 0.01f;
    const double invTo = value (pInv) > 0.5f ? -1.0 : 1.0;

    const bool dOn = value (pDelayMod) > 0.5f;
    const int dWave = (int) std::lround (value (pDelayWave));
    const double dHz = value (pDelaySpeed), dDepth = value (pDelayDepth) / 99.0;

    const bool panOn = value (pPanOn) > 0.5f, pOn = panOn && value (pPanMod) > 0.5f;
    const int pWave = (int) std::lround (value (pPanWave));
    const double pHz = value (pPanSpeed), pDepth = value (pPanDepth) / 99.0;
    const double panFixed = panOn ? std::clamp ((value (pPan) - 50.0) / 49.0, -1.0, 1.0) : 0.0;

    const bool yOn = value (pDynMod) > 0.5f, reverse = value (pReverse) > 0.5f;
    const int yWave = (int) std::lround (value (pDynWave));
    const double yHz = value (pDynSpeed), yDepth = value (pDynDepth) / 99.0;
    const double threshDb = value (pThresh);
    const double threshLin = std::pow (10.0, threshDb * 0.05);

    // The way in is followed quickly (2 ms) and let go over 10 ms; "playing" then holds 30 ms, so a low note's own
    // swings never flap it, and the echo is on its way back within a tenth of a second of the last note.
    const double envUp = 1.0 - std::exp (-1.0 / (0.002 * rate)), envDown = 1.0 - std::exp (-1.0 / (0.01 * rate));
    const int hold = (int) (0.03 * rate);
    const double quick = 1.0 - std::exp (-1.0 / (0.003 * rate));      // 3 ms: the glide that keeps a switched figure from clicking
    const double fast = 1.0 - std::exp (-1.0 / (0.010 * rate));       // 10 ms: how soon ducking takes hold
    const double yStep = yHz / rate;                                   // SPEED: the whole way in 1 / SPEED seconds

    float* side = (panOn || std::abs (panNow) > 1.0e-5) ? sideChunk() : nullptr;

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];

        const double level = std::abs ((double) x);
        env += (level - env) * (level > env ? envUp : envDown);
        const bool over = env * 1.4142 > threshLin;
        const bool wasPlaying = playing;
        if (over)                   { playing = true; holdLeft = hold; }
        else if (holdLeft > 0)      --holdLeft;
        else                        playing = false;

        // ---- DELAY: how far the time is swept (0 = the time in the window, 1 = a quarter of it at DEPTH 99)
        double sweepTo = 0.0;
        if (dOn)
        {
            double u;
            if (dWave == sine)              u = 0.5 + 0.5 * delayMod.sine (dHz, rate);
            else if (dWave == rand)         u = 0.5 + 0.5 * delayMod.random (dHz, rate);
            else if (dWave == envelope)     u = delayMod.rampTo (playing, dHz, rate);
            else                            u = 0.5 + 0.5 * delayMod.sine (playing ? dHz : 0.0, rate);
            sweepTo = dDepth * u;
        }
        sweep += (sweepTo - sweep) * quick;
        const double factor = sweep > 1.0e-7 ? std::exp2 (-2.0 * sweep) : 1.0;

        float back = line.read (std::max (2.0, tapA * factor));
        if (fadeLeft > 0)
        {
            const float t = 1.0f - (float) fadeLeft / (float) fadeLength;
            const float s = 0.5f - 0.5f * std::cos (t * 3.14159265f);
            back += (line.read (std::max (2.0, tapB * factor)) - back) * s;
            if (--fadeLeft == 0)
                tapA = tapB;
        }

        // ---- DYN: the echo's level, and with TRIG the feedback's too
        double dynTo = 1.0, fbDynTo = 1.0;
        bool linearUp = false, linearDown = false;
        if (yOn)
        {
            if (yWave == sine || yWave == rand)
            {
                double u = 0.5 + 0.5 * (yWave == sine ? dynMod.sine (yHz, rate) : dynMod.random (yHz, rate));
                if (reverse) u = 1.0 - u;
                dynTo = 1.0 - yDepth * u;
            }
            else if (yWave == envelope)
            {
                // Compression of the echo: the further over the threshold, the further down, all the way 24 dB over it.
                const double overDb = 20.0 * std::log10 (std::max (env * 1.4142, 1.0e-9)) - threshDb;
                const double a = std::clamp (overDb / 24.0, 0.0, 1.0);
                dynTo = 1.0 - yDepth * (reverse ? 1.0 - a : a);
                linearUp = true;
            }
            else
            {
                dynTo = (playing != reverse) ? 1.0 - yDepth : 1.0;
                fbDynTo = dynTo;
                linearUp = ! reverse;       // ducking: back up at SPEED once the playing stops
                linearDown = reverse;       // gating: away at SPEED once the playing stops
            }
        }

        const auto glide = [&] (double now, double to)
        {
            if (to > now)   return linearUp ? std::min (to, now + yStep) : now + (to - now) * (yOn && (yWave == sine || yWave == rand) ? quick : fast);
            return linearDown ? std::max (to, now - yStep) : now + (to - now) * (yOn && (yWave == sine || yWave == rand) ? quick : fast);
        };
        dynNow = glide (dynNow, dynTo);
        fbDynNow = glide (fbDynNow, fbDynTo);
        invNow += (invTo - invNow) * quick;

        // ---- FEEDBACK: its filters colour the repeats only; the first echo comes back as it went in
        const float coloured = loopLow.run (loopHigh.run (back, 0), 0);
        float in = x + (float) (fb * fbDynNow * invNow) * coloured;
        if (std::abs (in) > 1.5f) in = 1.5f * std::tanh (in / 1.5f);   // only a safety, never heard at sane levels
        if (std::abs (in) < 1.0e-20f) in = 0.0f;
        line.write (in);

        // ---- PAN: where the echo sits (1 left, -1 right)
        double panTo = panFixed;
        if (pOn)
        {
            if (pWave == sine)              panTo += pDepth * panMod.sine (pHz, rate);
            else if (pWave == rand)         panTo += pDepth * panMod.random (pHz, rate);
            else if (pWave == envelope)
            {
                if (playing && ! wasPlaying)
                    panSide = ! panSide;    // each time the playing starts again after a gap, over to the other side
                panTo = (2.0 * panMod.rampTo (panSide, pHz, rate) - 1.0) * pDepth;
            }
            else                            panTo += pDepth * panMod.sine (playing ? 0.0 : pHz, rate);
        }
        panNow += (std::clamp (panTo, -1.0, 1.0) - panNow) * quick;

        const float echo = wet * (float) dynNow * back;
        const float out = x + echo;

        if (side != nullptr)
            side[i] = (float) panNow * echo;

        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }

    if (std::abs (env) < 1.0e-20) env = 0.0;
    setMeter (gainToDb ((float) dynNow));
}

} // namespace gigrig::fx
