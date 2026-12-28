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

    order.clear();
    for (const int k : runOrder)
        if (k >= 0 && k < count && std::find (order.begin(), order.end(), k) == order.end())
            order.push_back (k);
    for (int k = 0; k < count; ++k)
        if (std::find (order.begin(), order.end(), k) == order.end())
            order.push_back (k);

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

void MasterChain::snap() noexcept
{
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

    for (const int k : order)
    {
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
}

} // namespace gigrig
