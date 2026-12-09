#include "ChordBass.h"

namespace gigrig::fx
{

ChordBass::ChordBass()
{
    for (const auto& r : bass9::BassSettings::ranges())
        addParam (r.key, r.label, r.unit, r.min, r.max, r.def);

    bassParams = (int) params().size();

    const bass9::BassMachine::Follow f;
    pLow   = addParam ("low",   "Low",   "Hz", 60.0f, 110.0f, (float) f.lowHz);
    pHigh  = addParam ("high",  "High",  "Hz", 110.0f, 400.0f, (float) f.topHz);
    pFloor = addParam ("floor", "Floor", "dB", 6.0f, 40.0f, (float) f.floorDb);
    pHold  = addParam ("hold",  "Hold",  "dB", 0.0f, 30.0f, (float) f.takeOverDb);
}

void ChordBass::onPrepare (double sampleRate, int)
{
    bass9::BassMachine::Follow f;
    f.lowestOnly = true;
    machine.setFollow (f);
    machine.prepare (sampleRate);
}

void ChordBass::onReset() noexcept
{
    machine.reset();
}

void ChordBass::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
    {
        for (int i = 0; i < bassParams; ++i)
            settings.setIndex (i, value (i));

        machine.setSettings (settings);

        bass9::BassMachine::Follow f;
        f.lowestOnly = true;
        f.lowHz = value (pLow);
        f.topHz = value (pHigh);
        f.floorDb = value (pFloor);
        f.takeOverDb = value (pHold);
        machine.setFollow (f);
    }

    machine.process (ch[0], ch[0], n);
    followed.store ((float) machine.followedHz(), std::memory_order_relaxed);

    for (int c = 1; c < numCh; ++c)
        for (int i = 0; i < n; ++i)
            ch[c][i] = ch[0][i];
}

} // namespace gigrig::fx
