#include "SpatialChorus.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    // The noise reducer round each delay chip. Only how the levels sit against the chip's ceiling is a guess: what
    // goes in at an ordinary level comes out at the same level, whatever these are.
    constexpr float unity = 0.1f;               // the level (average of the rectified sound) the compressor leaves alone
    constexpr float quietest = unity / 20.0f;   // the compressor never turns up by more than 26 dB (at 40 dB a note out of silence starts with a splat)
    constexpr float ceiling = 1.0f;             // where the delay chip runs out of room
    constexpr double earSeconds = 0.0022;       // 10 k and 0.22 uF on the rectifier

    // The output mix (the summing amplifier with its two feedback resistors in parallel while the effect is on).
    constexpr float withEffect = 0.6875f;       // dry and delays alike, against the effect off
    constexpr float bassBack = 0.2128f;         // the dry sound's low-passed copy, against the dry sound

    /** The delay for a place in the sweep (0..1): the sweep moves the chip's clock, and the delay is 512 clock ticks. */
    inline double delayAt (const SpatialChorus::Mode& m, double u) noexcept
    {
        const double slow = 1.0 / m.longMs, fast = 1.0 / m.shortMs;
        return 1.0 / (slow + u * (fast - slow));        // ms
    }
}

SpatialChorus::Mode SpatialChorus::modeAt (int choice) noexcept
{
    // The service notes' table: delay in ms at the two ends of the sweep and the sweep's period. The last figure is
    // the own-side cross-mix: 6.8 k against 22 k with button 4 out, 21.8 k against 22 k with it in.
    static const Mode modes[numModes] {
        { 8.0, 12.0, 4.0, 0.31f },      // 1
        { 5.0, 10.0, 4.0, 0.31f },      // 2
        { 6.0,  9.0, 2.0, 0.31f },      // 3
        { 6.0,  9.0, 2.0, 0.99f },      // 4
        { 8.0, 12.0, 4.0, 0.99f },      // 1 + 4
        { 5.0, 10.0, 4.0, 0.99f } };    // 2 + 4
    return modes[std::clamp (choice, 0, numModes - 1)];
}

SpatialChorus::SpatialChorus()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings and new modes go at the end.
    pMode  = addChoice ("mode",  "Dimension Mode", { "1", "2", "3", "4", "1+4", "2+4" }, 0);
    pMix   = addParam  ("mix",   "Mix",   "%", 0.0f, 100.0f, 100.0f);
    pWidth = addParam  ("width", "Width", "",  0.0f, 10.0f, 10.0f);
}

void SpatialChorus::onPrepare (double rate, int maxBlock)
{
    line.setMaxSamples ((int) (0.014 * rate) + 16);
    const double top = 0.45 * rate;

    // Into the noise reducer: the coupling capacitor, then the lows turned down 15 dB (0.1 at the bottom, 0.568 from
    // about 1 kHz up: 47 k with 3.3 nF beside 220 k, into 22 k). Coming out, the exact opposite.
    rumbleCut.highPass (rate, 15.4);
    {
        const double low = 22.0 / 220.0, high = low + 22.0 / 47.0, tk = 2.0 * rate / (6.283185307179586 * 1026.0);
        lowsDown.b0 = (low + high * tk) / (1.0 + tk);
        lowsDown.b1 = (low - high * tk) / (1.0 + tk);
        lowsDown.a1 = (1.0 - tk) / (1.0 + tk);
        for (auto& a : after)
        {
            a.lowsBack.b0 = 1.0 / lowsDown.b0;
            a.lowsBack.b1 = lowsDown.a1 / lowsDown.b0;
            a.lowsBack.a1 = lowsDown.b1 / lowsDown.b0;
        }
    }

    // Before the chip: two two-pole stages (12 k and 12 k with 4.7 nF and 330 pF, then with 1.8 nF and 1.2 nF).
    guard.lowPass (rate, std::min (top, 10650.0), 1.89);
    guardMore.lowPass (rate, std::min (top, 9000.0), 0.61);
    // After it: one two-pole stage read from the diagram (5.6 nF and 330 pF) and a three-pole one whose values could
    // not all be read. Those three are taken as what makes the five flat to 8 kHz and 3 dB down just past 9: a guess,
    // listed as one in docs/effects.md.
    for (auto& a : after)
    {
        a.smooth.lowPass (rate, std::min (top, 9760.0), 2.06);
        a.smoothMore.lowPass (rate, std::min (top, 7500.0), 0.75);
        a.smoothOne.lowPass (rate, std::min (top, 6200.0));
    }

    // The service notes' delay times are measured from the input to the output, filters and all. What the nine
    // poles add at low frequencies comes off the chip's share, so the whole is the table's figure.
    const auto pair = [] (double hz, double q) { return 1.0 / (q * 6.283185307179586 * hz); };
    filterMs = 1000.0 * (pair (10650.0, 1.89) + pair (9000.0, 0.61) + pair (9760.0, 2.06) + pair (7500.0, 0.75) + 1.0 / (6.283185307179586 * 6200.0));

    bassCopy.lowPass (rate, 226.0);         // 47 k and 0.015 uF
    ownMid.highPass (rate, 482.0);          // 22 k and 0.015 uF
    ownSide.highPass (rate, 482.0);
    useSide (maxBlock);
    onReset();
}

void SpatialChorus::onReset() noexcept
{
    line.clear();
    rumbleCut.clear(); lowsDown.clear(); bassCopy.clear(); ownMid.clear(); ownSide.clear();
    guard.clear(); guardMore.clear();
    for (auto& a : after)
        a.clear();

    pressed = 0.0f;
    phase = 0.25;
    modeNow = modeNext = std::clamp ((int) std::lround (value (pMode)), 0, numModes - 1);
    fade = 0.0f;
    cross = modeAt (modeNow).cross;
    peak = 0.0f;
    sideWas = false;
}

void SpatialChorus::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate(), perMs = rate * 0.001;
    const float ear = (float) (1.0 - std::exp (-1.0 / (earSeconds * rate)));
    const float glide = (float) (1.0 - std::exp (-1.0 / (0.01 * rate)));
    const float fadeStep = (float) (1.0 / (0.03 * rate));               // another mode fades in over 30 ms
    const float fall = (float) std::exp (-1.0 / (0.35 * rate));         // the level lamps fall back in about a third of a second
    const float mix = value (pMix) * 0.01f, width = value (pWidth) * 0.1f;
    const bool send = asSend.load (std::memory_order_relaxed);
    const float dryGain = send ? 1.0f : 1.0f - (1.0f - withEffect) * mix;
    const float wetGain = (send ? 1.0f : withEffect) * mix;
    const int wanted = std::clamp ((int) std::lround (value (pMode)), 0, numModes - 1);

    float apart[chunk], crossAt[chunk];
    float* const side = width > 0.0f && n <= chunk ? sideChunk() : nullptr;
    if (side == nullptr && sideWas)
        ownSide.clear();
    sideWas = side != nullptr;

    for (int i = 0; i < n; ++i)
    {
        const float x = ch[0][i];

        // A new mode: fade across to its sweep (the buttons of the unit click over; this does not).
        if (fade <= 0.0f && wanted != modeNow)
        {
            modeNext = wanted;
            fade = fadeStep;
        }
        const Mode now = modeAt (modeNow), next = modeAt (fade > 0.0f ? modeNext : modeNow);

        // The sweep: a triangle, at the newest mode's pace. One delay follows it, the other its mirror.
        phase += 1.0 / (next.seconds * rate);
        phase -= std::floor (phase);
        const double u = phase < 0.5 ? 2.0 * phase : 2.0 - 2.0 * phase;

        // Into the noise reducer: lows down, then the compressor, which hears its own output.
        const float low = lowsDown.run (rumbleCut.run (x, 0), 0);
        float squeezed = low * (unity / std::max (pressed, quietest));
        pressed += ear * (std::abs (squeezed) - pressed);
        if (pressed < 1.0e-20f) pressed = 0.0f;
        squeezed = guardMore.run (guard.run (squeezed, 0), 0);
        line.write (ceiling * std::tanh (squeezed / ceiling));

        float voice[2];
        for (int s = 0; s < 2; ++s)
        {
            auto& a = after[(size_t) s];
            const double place = s == 0 ? u : 1.0 - u;
            float out = line.read ((delayAt (now, place) - filterMs) * perMs);
            if (fade > 0.0f)
                out += fade * (line.read ((delayAt (next, place) - filterMs) * perMs) - out);

            out = a.smoothOne.run (a.smoothMore.run (a.smooth.run (out, 0), 0), 0);
            a.heard += ear * (std::abs (out) - a.heard);
            if (a.heard < 1.0e-20f) a.heard = 0.0f;
            voice[s] = a.lowsBack.run (out * a.heard * (1.0f / unity), 0);     // the expander, then the lows back up
        }

        if (fade > 0.0f)
        {
            fade += fadeStep;
            if (fade >= 1.0f)
            {
                modeNow = modeNext;
                fade = 0.0f;
            }
        }
        cross += glide * (next.cross - cross);

        // The two sides added together: both delays, less what each side takes back of its own.
        const float both = voice[0] + voice[1];
        const float mid = 0.5f * (both - cross * ownMid.run (both, 0));
        apart[i & (chunk - 1)] = voice[1] - voice[0];
        crossAt[i & (chunk - 1)] = cross;

        const float y = send ? x + wetGain * mid
                             : dryGain * x + wetGain * (bassBack * bassCopy.run (x, 0) + mid);
        peak = std::max (std::abs (y), peak * fall);
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = y;
    }

    // The side work in a loop of its own, so the two sides together are the same instructions at any Width.
    if (side != nullptr)
        for (int i = 0; i < n; ++i)
            side[i] = std::clamp (width * wetGain * 0.5f * (apart[i] + crossAt[i] * ownSide.run (apart[i], 0)), -4.0f, 4.0f);

    setMeter (std::clamp (gainToDb (std::max (peak, 1.0e-6f) / meterZero), -60.0f, 10.0f));
}

} // namespace gigrig::fx
