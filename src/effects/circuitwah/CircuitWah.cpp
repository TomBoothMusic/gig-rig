#include "CircuitWah.h"

#include <algorithm>

namespace gigrig::fx
{

CircuitWah::CircuitWah()
{
    // Sixties to start: Tom's pick on 30 Dec 2026 ("the 60s wah sounded the best, Classic a close second").
    pModel = addChoice ("model", "Model", { "Classic", "Sixties" }, 1);
    // The pedal travels on its own (Glide), so no glide from the base class.
    pPedal = addParam ("pedal", "Pedal", "%", 0.0f, 100.0f, 0.0f, 0.0f);
    pQ     = addParam ("q", "Q", "k", 10.0f, 150.0f, 33.0f);
    pRange = addParam ("range", "Range", "nF", 4.7f, 68.0f, 10.0f);
    pHeel  = addParam ("heelstop", "Heel Stop", "%", 0.0f, 45.0f, 0.0f);
    pToe   = addParam ("toestop", "Toe Stop", "%", 55.0f, 100.0f, 100.0f);
    pGear  = addParam ("gear", "Gear", "%", -40.0f, 40.0f, 0.0f);
    pTaper = addParam ("taper", "Taper", "%", 5.0f, 50.0f, 15.0f);
    pGlide = addParam ("glide", "Glide", "ms", 20.0f, 2000.0f, 30.0f, 0.0f);
    pLevel = addParam ("level", "Level", "dB", -12.0f, 12.0f, 0.0f);
}

double CircuitWah::evenDb (int model) noexcept
{
    // Measured on Tom's own take (the electric of the 30 Dec listening page) with the foot sweeping heel to toe and back
    // every 4 seconds: the real pedal comes out 6.9 dB (Classic) and 5.7 dB (Sixties) above what goes in by plain level.
    // Taking all of that off left the wah sounding quieter than the dry guitar to Tom (30 Dec 2026), because it takes the
    // lows away: these figures match it by how loud it SOUNDS instead (time-varying Zwicker loudness, ISO 532-1, against the
    // dry take; the rocked foot and a parked foot agree within half a dB). By plain level Level 0 is about 4 dB over dry.
    return model == 0 ? -2.6 : -1.7;
}

circuitwah::Parts CircuitWah::partsFor (int model, double qKilohms, double rangeNanofarads) noexcept
{
    auto p = circuitwah::partsFor (std::clamp (model, 0, (int) circuitwah::numModels - 1));
    p.rq = std::clamp (qKilohms, 1.0, 1000.0) * 1.0e3;
    p.cf = std::clamp (rangeNanofarads, 1.0, 470.0) * 1.0e-9;
    return p;
}

void CircuitWah::onPrepare (double newRate, int maxBlock)
{
    oversampled = newRate < 88000.0;
    os.prepare (newRate, maxBlock);
    inner = oversampled ? newRate * os.getFactor() : newRate;
    modelNow = -1;
    fit (true);
    onReset();
}

void CircuitWah::onReset() noexcept
{
    os.clear();
    solver.clear();
    pos = value (pPedal) * 0.01;
    posDone = -1.0;
    bufferX = bufferY = 0.0;
}

void CircuitWah::fit (bool always) noexcept
{
    const int model = (int) std::lround (value (pModel));
    const double q = value (pQ), range = value (pRange);
    if (! always && model == modelNow && circuitwah::same (q, qNow) && circuitwah::same (range, rangeNow))
        return;
    modelNow = model;
    qNow = q;
    rangeNow = range;
    const auto parts = partsFor (model, q, range);
    solver.set (parts, 1.0 / inner);
    // The buffer in front (the Classic): one capacitor into the buffer's bias resistors.
    bufferA = parts.bufferHz > 0.0 ? 1.0 / (1.0 + 2.0 * circuitwah::pi * parts.bufferHz / inner) : 0.0;
}

void CircuitWah::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged())
    {
        fit (false);
        posDone = -1.0;
    }

    const double target = value (pPedal) * 0.01;
    const double slew = 1.0 / std::max (1.0, value (pGlide) * 0.001 * sampleRate());        // heel to toe in "Glide"
    const double heel = value (pHeel) * 0.01, toe = value (pToe) * 0.01, gear = value (pGear) * 0.01, taper = value (pTaper) * 0.01;
    // Volts back to the rig's scale, and the real pedal's own lift taken off so that Level 0 is as loud as the pedal
    // switched off (evenDb; Tom, 30 Dec 2026).
    const double level = 0.5 * dbToGain (value (pLevel) + evenDb ((int) std::lround (value (pModel))));
    const int factor = oversampled ? os.getFactor() : 1;

    float* x = ch[0];
    float* u = oversampled ? os.up (x, n, 0) : x;

    for (int i = 0; i < n; ++i)
    {
        pos += std::clamp (target - pos, -slew, slew);
        if (! circuitwah::same (pos, posDone))
        {
            solver.setWiper (circuitwah::wiperAt (pos, heel, toe, gear, taper));
            posDone = pos;
        }

        for (int k = 0; k < factor; ++k)
        {
            float& s = u[i * factor + k];
            double vin = 2.0 * s;                                                    // volts at the jack
            if (bufferA > 0.0)
            {
                bufferY = bufferA * (bufferY + vin - bufferX);
                bufferX = vin;
                vin = bufferY;
            }
            s = (float) solver.tick (vin);
        }
    }

    if (oversampled)
        os.down (x, n, 0);
    for (int i = 0; i < n; ++i)
        x[i] = (float) (level * x[i]);

    solver.settle();
    if (std::abs (bufferY) < 1.0e-30) bufferY = 0.0;

    for (int c = 1; c < numCh; ++c)
        std::copy (x, x + n, ch[c]);
}

} // namespace gigrig::fx
