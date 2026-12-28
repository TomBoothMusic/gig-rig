#include "MasterChain.h"

#include "effects/Registry.h"

#include <algorithm>
#include <cmath>

namespace gigrig
{

void MasterChain::prepare (double sampleRate, int maxBlockSize, const fx::ChainModel& shape, const std::vector<int>& runOrder)
{
    count = std::min ((int) shape.slots.size(), maxBlocks);

    for (int i = 0; i < count; ++i)
    {
        auto& b = blocks[(size_t) i];
        if (b.fx == nullptr || b.type != shape.slots[(size_t) i].type)
        {
            b.type = shape.slots[(size_t) i].type;
            b.fx = fx::makeEffect (b.type);
        }
        if (b.fx != nullptr)
            b.fx->prepare (sampleRate, maxBlockSize);
        b.g = b.wanted.load() ? 1.0f : 0.0f;
        b.resting = ! b.wanted.load();
    }

    runOrderNow = pack (runOrder);
    wantOrder.store (runOrderNow);
    for (int i = 0; i < count; ++i)
        run[(size_t) i] = (int) ((runOrderNow >> (4 * i)) & 0xF);
    swapG = 1.0f;

    for (auto& d : dry)
        d.assign ((size_t) std::max (1, maxBlockSize), 0.0f);
    step = (float) (1.0 / (0.010 * (sampleRate > 0.0 ? sampleRate : 48000.0)));

    setModel (shape);
    for (int i = 0; i < count; ++i)
    {
        auto& b = blocks[(size_t) i];
        b.g = b.wanted.load() ? 1.0f : 0.0f;
        b.resting = ! b.wanted.load();
        if (b.fx != nullptr)
            b.fx->reset();
    }
}

void MasterChain::setModel (const fx::ChainModel& model)
{
    for (int i = 0; i < count && i < (int) model.slots.size(); ++i)
    {
        auto& b = blocks[(size_t) i];
        const auto& slot = model.slots[(size_t) i];
        if (b.fx == nullptr || slot.type != b.type)
            continue;

        // Every setting: the model's, or the effect's own starting value where the model has none, so a model always
        // means the same sound whatever was there before.
        for (int p = 0; p < (int) b.fx->params().size(); ++p)
        {
            const auto& info = b.fx->params()[(size_t) p];
            b.fx->setParam (p, slot.param (info.id, info.def));
        }
        for (const auto& [key, text] : slot.texts)
            b.fx->setText (key, text);

        b.wanted.store (slot.on, std::memory_order_relaxed);
    }
}

fx::Effect* MasterChain::effect (int i) const
{
    return i >= 0 && i < count ? blocks[(size_t) i].fx.get() : nullptr;
}

int MasterChain::latencySamples() const
{
    int total = 0;
    for (int i = 0; i < count; ++i)
        if (blocks[(size_t) i].fx != nullptr && blocks[(size_t) i].wanted.load (std::memory_order_relaxed))
            total += blocks[(size_t) i].fx->latencySamples();
    return total;
}

uint64_t MasterChain::pack (const std::vector<int>& runOrder) const noexcept
{
    // Every slot once: the order asked for, then any slot it left out, in its own place.
    std::array<bool, maxBlocks> used {};
    uint64_t packed = 0;
    int at = 0;
    const auto put = [&] (int k) { if (k >= 0 && k < count && ! used[(size_t) k]) { used[(size_t) k] = true; packed |= (uint64_t) k << (4 * at++); } };
    for (const int k : runOrder) put (k);
    for (int k = 0; k < count; ++k) put (k);
    return packed;
}

void MasterChain::setOrder (const std::vector<int>& runOrder) noexcept
{
    wantOrder.store (pack (runOrder), std::memory_order_relaxed);
}

void MasterChain::snap() noexcept
{
    runOrderNow = wantOrder.load (std::memory_order_relaxed);
    for (int i = 0; i < count; ++i)
        run[(size_t) i] = (int) ((runOrderNow >> (4 * i)) & 0xF);
    swapG = 1.0f;

    for (int i = 0; i < count; ++i)
    {
        auto& b = blocks[(size_t) i];
        const bool on = b.wanted.load (std::memory_order_relaxed);
        b.g = on ? 1.0f : 0.0f;
        b.resting = ! on;
        if (b.fx != nullptr)
            b.fx->reset();
    }
}

void MasterChain::process (float* left, float* right, int n) noexcept
{
    float* both[2] { left, right };

    for (int at = 0; at < count; ++at)
    {
        const int k = run[(size_t) at];
        auto& b = blocks[(size_t) k];
        if (b.fx == nullptr)
            continue;

        const float want = b.wanted.load (std::memory_order_relaxed) ? 1.0f : 0.0f;

        if (want == 0.0f && b.g == 0.0f)
        {
            // Out and faded: no work. Cleared once, so it starts afresh when it comes back.
            if (! b.resting)
            {
                b.fx->reset();
                b.resting = true;
            }
            continue;
        }

        b.resting = false;

        if (want == 1.0f && b.g == 1.0f)
        {
            b.fx->process (both, 2, n);
            continue;
        }

        // Fading in or out: the sound with and without it, crossed over 10 ms.
        std::copy (left, left + n, dry[0].data());
        std::copy (right, right + n, dry[1].data());
        b.fx->process (both, 2, n);

        float g = b.g;
        for (int i = 0; i < n; ++i)
        {
            g = want > g ? std::min (want, g + step) : std::max (want, g - step);
            left[i] = dry[0][(size_t) i] + (left[i] - dry[0][(size_t) i]) * g;
            right[i] = dry[1][(size_t) i] + (right[i] - dry[1][(size_t) i]) * g;
        }
        b.g = g;
    }

    // A new order: dip out, switch and start every block afresh at the bottom of the dip, come back in.
    const uint64_t want = wantOrder.load (std::memory_order_relaxed);
    if (want != runOrderNow || swapG < 1.0f)
    {
        float g = swapG;
        for (int i = 0; i < n; ++i)
        {
            g = want != runOrderNow ? std::max (0.0f, g - step) : std::min (1.0f, g + step);
            left[i] *= g;
            right[i] *= g;
        }
        swapG = g;

        if (want != runOrderNow && g <= 0.0f)
        {
            runOrderNow = want;
            for (int i = 0; i < count; ++i)
                run[(size_t) i] = (int) ((want >> (4 * i)) & 0xF);
            for (int i = 0; i < count; ++i)
                if (blocks[(size_t) i].fx != nullptr && ! blocks[(size_t) i].resting)
                    blocks[(size_t) i].fx->reset();
        }
    }
}

} // namespace gigrig
