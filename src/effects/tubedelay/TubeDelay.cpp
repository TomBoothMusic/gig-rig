#include "TubeDelay.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

TubeDelay::TubeDelay()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings go at the end.
    // Names and ranges are the plug-in copy's (its manual); 16 and 14 ms are the hardware's two tubes.
    pDelay[0]  = addParam ("delaya",  "Delay A",       "ms", 5.0f, 2500.0f, 16.0f, 0.0f);       // fades across by itself
    pDelay[1]  = addParam ("delayb",  "Delay B",       "ms", 5.0f, 2500.0f, 14.0f, 0.0f);
    pDecay[0]  = addParam ("decaya",  "Decay A",       "",   0.0f, 10.0f, 0.0f);
    pDecay[1]  = addParam ("decayb",  "Decay B",       "",   0.0f, 10.0f, 0.0f);
    pPan[0]    = addParam ("pana",    "Pan A",         "",   -10.0f, 10.0f, -10.0f);
    pPan[1]    = addParam ("panb",    "Pan B",         "",   -10.0f, 10.0f, 10.0f);
    pVolume[0] = addParam ("vola",    "Echo Volume A", "",   0.0f, 10.0f, 7.0f);
    pVolume[1] = addParam ("volb",    "Echo Volume B", "",   0.0f, 10.0f, 7.0f);
    pHpf       = addParam ("hpf",     "HP Filter",     "Hz", 20.0f, 12000.0f, 20.0f);
    pTreble    = addParam ("treble",  "Treble",        "dB", -12.0f, 12.0f, 0.0f);
    pBass      = addParam ("bass",    "Bass",          "dB", -12.0f, 12.0f, 0.0f);
    pCoils     = addChoice ("coils",  "Coils", { "1", "2" }, 0);
    pColor     = addChoice ("color",  "Color", { "A", "B" }, 0);
    pSend      = addToggle ("send",   "Send", true);
    pFollow    = addToggle ("follow", "Sync", false);
    pDiv[0]    = addChoice ("diva",   "Div A", sync::names(), 0);
    pDiv[1]    = addChoice ("divb",   "Div B", sync::names(), 0);
    pMix       = addParam ("mix",     "Mix",           "%",  0.0f, 100.0f, 100.0f);
}

double TubeDelay::wantedSeconds (int t) const noexcept
{
    if (value (pFollow) > 0.5f && tempo() > 20.0)
        return std::clamp (sync::beats ((int) std::lround (value (pDiv[t]))) * 60.0 / tempo(), 0.005, 2.5);

    return (double) value (pDelay[t]) * 0.001;
}

void TubeDelay::onPrepare (double rate, int maxBlock)
{
    for (auto& t : tubes)
        t.line.setMaxSamples ((int) (2.55 * rate) + 64);

    useSide (maxBlock);
    onReset();
}

void TubeDelay::onReset() noexcept
{
    for (int t = 0; t < 2; ++t)
    {
        auto& tube = tubes[(size_t) t];
        tube.clear();
        tube.now = tube.next = wantedSeconds (t);
        tube.fade = 0.0f;
        tube.volume = value (pVolume[t]);
        tube.pan = value (pPan[t]);
    }

    inputCut.clear();
    sendNow = value (pSend) > 0.5f ? 1.0f : 0.0f;
    level = 0.0f;
    lastHpf = -1.0f; lastTreble = lastBass = -100.0f;
    lastCoils = lastColor = -1;
}

void TubeDelay::setFilters (double rate) noexcept
{
    const int coils = (int) std::lround (value (pCoils)), color = (int) std::lround (value (pColor));

    if (coils != lastCoils || color != lastColor)
    {
        lastCoils = coils; lastColor = color;
        // One tube: its top goes at about 6.5 kHz. Two joined: about 4.6 kHz, with a second lump lower down.
        // Color A is the hardware's own nasal lift; B is the leveled tube.
        const double lift = color == 0 ? 4.0 : 0.8, lower = coils == 1 ? (color == 0 ? 2.5 : 0.6) : 0.0;
        for (auto& t : tubes)
        {
            t.low.lowPass (rate, std::min (0.4 * rate, coils == 0 ? 6500.0 : 4600.0), 0.62);
            t.high.highPass (rate, coils == 0 ? 90.0 : 110.0);
            t.lump.peak (rate, 1500.0, 1.1, lift);
            if (lower > 0.0) t.second.peak (rate, 620.0, 1.4, lower); else t.second.flat();
        }
        // A round trip may never come back louder than it went: the more the tube lifts, the less Decay can send round.
        loopRoom = (float) std::pow (10.0, -(lift + lower * 0.5 + 0.3) / 20.0);
    }

    if (value (pHpf) != lastHpf)
    {
        lastHpf = value (pHpf);
        inputCut.highPass (rate, std::clamp ((double) lastHpf, 20.0, 0.4 * rate));           // at 20 Hz it is as good as out; never switched, so it never clicks
    }

    if (value (pTreble) != lastTreble || value (pBass) != lastBass)
    {
        lastTreble = value (pTreble); lastBass = value (pBass);
        for (auto& t : tubes)
        {
            t.treble.highShelf (rate, 3000.0, lastTreble, 0.8);
            t.bass.lowShelf (rate, 250.0, lastBass, 0.8);
        }
    }
}

void TubeDelay::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    setFilters (rate);

    const float glide = (float) (1.0 - std::exp (-1.0 / (0.01 * rate)));
    const float fadeStep = (float) (1.0 / (0.03 * rate));               // a new delay time fades in over 30 ms
    const float meterGlide = (float) (1.0 - std::exp (-1.0 / (0.1 * rate)));
    const float mix = value (pMix) * 0.01f;
    const float sendTarget = value (pSend) > 0.5f ? 1.0f : 0.0f;
    float fb[2], volTarget[2], panTarget[2];
    double want[2];

    for (int t = 0; t < 2; ++t)
    {
        fb[t] = value (pDecay[t]) * 0.1f * 0.985f * loopRoom;
        volTarget[t] = value (pVolume[t]);
        panTarget[t] = value (pPan[t]);
        want[t] = wantedSeconds (t);
    }

    bool anyPan = false;
    for (int t = 0; t < 2; ++t)
        anyPan = anyPan || std::abs (panTarget[t]) > 0.0f || std::abs (tubes[(size_t) t].pan) > 1.0e-4f;
    float* const side = anyPan && n <= chunk ? sideChunk() : nullptr;

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];
        sendNow += glide * (sendTarget - sendNow);
        float in = inputCut.run (x, 0) * sendNow;
        if (std::abs (in) < 1.0e-20f) in = 0.0f;

        float mid = 0.0f, sd = 0.0f;

        for (int t = 0; t < 2; ++t)
        {
            auto& tube = tubes[(size_t) t];

            // A new time: fade across to it, never slide (a tube's length does not change).
            if (tube.fade <= 0.0f && std::abs (want[t] - tube.now) > 1.0e-6)
            {
                tube.next = want[t];
                tube.fade = fadeStep;
            }

            float echo = tube.line.read (tube.now * rate);
            if (tube.fade > 0.0f)
            {
                echo += tube.fade * (tube.line.read (tube.next * rate) - echo);
                tube.fade += fadeStep;
                if (tube.fade >= 1.0f)
                {
                    tube.now = tube.next;
                    tube.fade = 0.0f;
                }
            }

            // Into the tube: the speaker, the tube's own colour, the capsule's gentle limit.
            float go = tube.second.run (tube.lump.run (tube.high.run (tube.low.run (in + fb[t] * echo, 0), 0), 0), 0);
            if (std::abs (go) < 1.0e-20f) go = 0.0f;
            tube.line.write (1.5f * std::tanh (go / 1.5f));

            tube.volume += glide * (volTarget[t] - tube.volume);
            tube.pan += glide * (panTarget[t] - tube.pan);
            const float v = tube.volume * 0.1f;
            float out = 3.16f * v * v * v * std::sqrt (std::sqrt (v)) * tube.treble.run (tube.bass.run (echo, 0), 0);     // 7 is as it went in, 10 about 10 dB up
            if (std::abs (out) < 1.0e-20f) out = 0.0f;
            mid += out;
            sd -= out * tube.pan * 0.1f;                // left is mid + side: a pan fully left puts the whole delay there
        }

        const float wet = mix * mid;
        level += meterGlide * (std::abs (x + wet) - level);
        if (side != nullptr)
            side[i] = std::clamp (mix * sd, -4.0f, 4.0f);

        const float y = x + wet;
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = y;
    }

    setMeter (std::min (3.0f, gainToDb (level / 0.16f)));
}

} // namespace gigrig::fx
