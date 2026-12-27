#include "ChordBass.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

ChordBass::ChordBass()
{
    // Level glides over twice the usual time: its bass sits an octave under notes no higher than High, and at
    // that depth a level swept end to end in 80 ms is a step the ear (and the standard click check) can catch.
    for (const auto& r : bass9::BassSettings::ranges())
        addParam (r.key, r.label, r.unit, r.min, r.max, r.def, std::string (r.key) == "levelDb" ? 160.0f : 80.0f);

    bassParams = (int) params().size();

    const chordbass::FindSettings f;
    pLow   = addParam ("low",   "Low",   "Hz", 60.0f, 110.0f, (float) f.lowHz);
    // The ceiling Tom plays with (160 Hz, FindSettings' own), under which picking higher notes leaves the bass alone.
    // Until 25 Dec 2026 a bare effect followed up to 235 Hz, and a chain built without the starter preset (the W1's,
    // and a starter preset written by an older build) ran there and took the chord's G#3s and A#3s as bass notes.
    pHigh  = addParam ("high",  "High",  "Hz", 110.0f, 400.0f, (float) f.highHz);
    pFloor = addParam ("floor", "Floor", "dB", 6.0f, 40.0f, (float) f.floorDb);
    pHold  = addParam ("hold",  "Hold",  "dB", 0.0f, 30.0f, (float) f.holdDb);
    pPure  = addParam ("pure",  "Pure",  "%", 0.0f, 100.0f, (float) (100.0 * f.pure));
    // Third round (18 Dec 2026). Both at 0 / off, the effect is what it was before them.
    pClean = addParam ("clean", "Clean", "%", 0.0f, 100.0f, (float) (100.0 * f.clean));
    pStay  = addToggle ("stay", "Stay", f.stay);
    // Fourth round (25 Dec 2026): 0 is the effect as it was before it.
    pTilt  = addParam ("tilt",  "Tilt",  "dB", 0.0f, 12.0f, (float) f.tiltDb);
    // Fifth round (26 Dec 2026): 0 is the effect as it was before it. It starts at 8 (Tom, 26 Dec 2026, after
    // hearing 8 on his chord take), so a song or preset with no change= line gets 8.
    pChange = addParam ("change", "Change", "", 0.0f, 10.0f, 8.0f);
    // Sixth round, second half (27 Dec 2026): 0 is the effect as it was before it. It starts at 40 ms (Tom, 27 Dec
    // 2026, after hearing 0, 40 and 80 ms on his fast strums and Travis picking: "the best all-rounder").
    pSwell = addParam ("swell", "Swell", "ms", 0.0f, 150.0f, 40.0f);
    // The same day: 0 is the effect as it was before it. It starts at 100% (Tom, 27 Dec 2026, after hearing 75% and
    // 100% on his fast strums and Travis picking: 100% best). The leveller brings loud notes down more than it lifts
    // soft ones, so the bass gets back evenMakeUpDb (scaled with Even) after it: the middle of what Tom heard.
    pEven  = addParam ("even",  "Even",  "%", 0.0f, 100.0f, 100.0f);
}

float ChordBass::swellGainAt (int pos, int dip, int rise) const noexcept
{
    if (pos < dip)
        return swellFrom * (1.0f - (float) pos / (float) dip);
    const int t = pos - dip;
    if (t >= rise)
        return 1.0f;
    return 0.5f - 0.5f * std::cos (3.14159265f * (float) t / (float) rise);
}

void ChordBass::onPrepare (double sampleRate, int)
{
    rate = sampleRate;
    toneNow = -1.0f;
    swellAt = -1;
    swellFrom = swellGain = 1.0f;
    makeUpNow = -1.0f;
    lowest.prepare (sampleRate);
    machine.prepare (sampleRate);
}

void ChordBass::onReset() noexcept
{
    toneNow = -1.0f;
    swellAt = -1;
    swellFrom = swellGain = 1.0f;
    makeUpNow = -1.0f;
    lowest.reset();
    machine.reset();
}

void ChordBass::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
    {
        for (int i = 0; i < bassParams; ++i)
            settings.setIndex (i, value (i));

        machine.setSettings (settings);

        chordbass::FindSettings f;
        f.lowHz = value (pLow);
        f.highHz = value (pHigh);
        f.floorDb = value (pFloor);
        f.holdDb = value (pHold);
        f.pure = 0.01 * value (pPure);
        f.clean = 0.01 * value (pClean);
        f.stay = value (pStay) > 0.5f;
        f.tiltDb = value (pTilt);
        f.change = value (pChange);
        f.even = 0.01 * value (pEven);
        f.quietDb = settings.gateDb;        // what the bass's own gate calls silence is no note either
        lowest.set (f);
    }

    // Tone: index 1 of the bass's own settings (CTRL 2). It glides, about 10 ms, so a jump of the knob never clicks.
    const float toneWant = value (1);
    if (toneNow < 0.0f)
        toneNow = toneWant;
    if (toneNow != toneWant || settings.tone != toneNow)
    {
        const float step = (float) (1.0 - std::exp (-(double) n / (0.010 * rate)));
        toneNow += step * (toneWant - toneNow);
        if (std::abs (toneWant - toneNow) < 1.0e-4f)
            toneNow = toneWant;
        settings.tone = toneNow;
        machine.setSettings (settings);
    }

    // Only the lowest note played goes on to the bass machine, which is the Bass9 copy's own, untouched.
    for (int done = 0; done < n; done += (int) scratch.size())
    {
        const int now = std::min (n - done, (int) scratch.size());
        lowest.process (ch[0] + done, scratch.data(), now);
        machine.process (scratch.data(), ch[0] + done, now);

        // Even's make-up, gliding (10 ms) so a turn of the knob never clicks. At Even 0 and settled nothing here runs.
        const float makeUpWant = (float) std::pow (10.0, evenMakeUpDb * 0.01 * value (pEven) / 20.0);
        if (makeUpNow < 0.0f)
            makeUpNow = makeUpWant;
        if (makeUpNow != 1.0f || makeUpWant != 1.0f)
        {
            const float glide = (float) (1.0 - std::exp (-1.0 / (0.010 * rate)));
            float* out = ch[0] + done;
            for (int i = 0; i < now; ++i)
            {
                makeUpNow += glide * (makeUpWant - makeUpNow);
                if (std::abs (makeUpWant - makeUpNow) < 1.0e-6f)
                    makeUpNow = makeUpWant;
                out[i] *= makeUpNow;
            }
        }

        // Swell: each new note dips out in 3 ms and comes back in along an S-shaped rise. At 0 nothing here runs.
        const float swellMs = value (pSwell);
        if (swellMs > 0.0f || swellAt >= 0)
        {
            const int dip = std::max (1, (int) (0.003 * rate));
            const int began = swellMs > 0.0f ? lowest.noteBeganAt() : -1;
            float* out = ch[0] + done;
            for (int i = 0; i < now; ++i)
            {
                if (i == began)
                {
                    swellFrom = swellGain;
                    swellAt = 0;
                    swellRise = std::max (1, (int) (0.001 * swellMs * rate));   // kept for this note, so a turn of the knob never jumps it
                }
                if (swellAt >= 0)
                {
                    swellGain = swellGainAt (swellAt, dip, swellRise);
                    if (swellGain >= 1.0f && swellAt >= dip)
                        swellAt = -1;
                    else
                        ++swellAt;
                }
                out[i] *= swellGain;
            }
        }
    }

    followed.store ((float) lowest.noteHz(), std::memory_order_relaxed);

    for (int c = 1; c < numCh; ++c)
        for (int i = 0; i < n; ++i)
            ch[c][i] = ch[0][i];
}

} // namespace gigrig::fx
