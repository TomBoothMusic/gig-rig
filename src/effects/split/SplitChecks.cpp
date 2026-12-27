// The checks of Split and Join (27 Dec 2026): what each blend must sound like, against chains without a split.
#include "SplitBlocks.h"
#include "../Chain.h"
#include "../Registry.h"

#include <cmath>
#include <string>
#include <vector>

namespace gigrig::fx
{

namespace
{
    constexpr double rate = 96000.0;
    constexpr int block = 64;
    constexpr double pi = 3.14159265358979323846;

    std::vector<float> played()
    {
        // A plucked low note with its overtones, then a chord-like mix: enough to show any comb or cancelling.
        std::vector<float> x ((size_t) (rate * 0.6));
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / rate, env = std::exp (-3.0 * t);
            x[i] = (float) (0.3 * env * (std::sin (2 * pi * 82.4 * t) + 0.5 * std::sin (2 * pi * 164.8 * t)
                                         + 0.3 * std::sin (2 * pi * 1230.0 * t) + 0.2 * std::sin (2 * pi * 3100.0 * t)));
        }
        return x;
    }

    SlotModel slot (const char* type, std::vector<std::pair<std::string, float>> params = {})
    {
        SlotModel s;
        s.type = type;
        s.params = std::move (params);
        return s;
    }

    std::vector<float> run (const std::vector<SlotModel>& slots, int* latency = nullptr)
    {
        Chain c;
        ChainModel m;
        m.slots = slots;
        c.setModel (m);
        c.prepare (rate, block);
        if (latency != nullptr)
            *latency = c.latencySamples();
        auto x = played();
        for (size_t i = 0; i < x.size(); i += (size_t) block)
            c.process (x.data() + i, (int) std::min<size_t> ((size_t) block, x.size() - i));
        return x;
    }

    double worst (const std::vector<float>& a, const std::vector<float>& b)
    {
        double w = 0.0;
        for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
            w = std::max (w, (double) std::abs (a[i] - b[i]));
        return w;
    }

    std::vector<float> late (const std::vector<float>& x, int by)
    {
        std::vector<float> y (x.size(), 0.0f);
        for (size_t i = (size_t) by; i < x.size(); ++i)
            y[i] = x[i - (size_t) by];
        return y;
    }
}

void splitChecks (const Check& check)
{
    const auto ts = [] { return slot ("ts", { { "drive", 4.0f } }); };
    const auto chorus = [] { return slot ("chorus"); };
    int tsDelay = 0;
    const auto tsAlone = run ({ ts() }, &tsDelay);

    // Blend 100: the amp side alone, whatever the DI side holds, to the last sample.
    {
        int delay = -1;
        const auto out = run ({ slot ("split"), chorus(), slot ("splitamp"), ts(), slot ("join", { { "blend", 100.0f } }) }, &delay);
        check (worst (out, tsAlone) == 0.0 && delay == tsDelay,
               "split and join: Blend 100 is the amp side alone, sample for sample, with the same delay (" + std::to_string (delay) + " samples)");
    }

    // Blend 0: the DI side alone, held back to land with the amp side.
    {
        int delay = -1;
        const auto out = run ({ slot ("split"), chorus(), slot ("splitamp"), ts(), slot ("join", { { "blend", 0.0f } }) }, &delay);
        const auto di = late (run ({ chorus() }), tsDelay);
        check (tsDelay > 0 && worst (out, di) < 1.0e-6 && delay == tsDelay,
               "split and join: Blend 0 is the DI side alone, held back the amp side's " + std::to_string (tsDelay) + " samples so the two line up");
    }

    // 50/50 with a delayed DI side and a plain amp side: the plain side is held back to meet it, nothing cancels.
    {
        int delay = -1;
        const auto out = run ({ slot ("split"), ts(), slot ("splitamp"), slot ("join", { { "blend", 50.0f } }) }, &delay);
        const auto dry = late (played(), tsDelay);
        double w = 0.0;
        for (size_t i = 0; i < out.size(); ++i)
            w = std::max (w, (double) std::abs (out[i] - 0.5f * (tsAlone[i] + dry[i])));
        check (w < 1.0e-6 && delay == tsDelay, "split and join: a 50/50 blend lines the sides up (the plain side held back "
                                               + std::to_string (tsDelay) + " samples), so nothing cancels");
    }

    // Align: the DI side lands later by its setting, and the chain says so.
    {
        int delay = -1;
        const auto out = run ({ slot ("split"), slot ("splitamp"), slot ("join", { { "blend", 0.0f }, { "align", 1.0f } }) }, &delay);
        const auto di = late (played(), 96);
        check (worst (out, di) < 1.0e-6 && delay == 96, "split and join: Align 1 ms holds the DI side back 96 samples at 96 kHz, and the chain's delay says so");
    }

    // Join switched off: the amp side alone. No Join at all: the amp side alone too.
    {
        auto off = slot ("join", { { "blend", 0.0f } });
        off.on = false;
        int d1 = -1, d2 = -1;
        const auto out = run ({ slot ("split"), chorus(), slot ("splitamp"), ts(), off }, &d1);
        const auto open = run ({ slot ("split"), chorus(), slot ("splitamp"), ts() }, &d2);
        check (worst (out, tsAlone) == 0.0 && d1 == tsDelay && worst (open, tsAlone) == 0.0 && d2 == tsDelay,
               "split and join: Join off, or no Join, is the amp side alone, sample for sample");
    }

    // A Split with no Amp side: the effects since Split against the sound as it reached it (a wet and dry blend).
    {
        const auto out = run ({ slot ("split"), ts(), slot ("join", { { "blend", 0.0f } }) });
        check (worst (out, tsAlone) < 1.0e-6, "split and join: Split to Join with no Amp side blends those effects against the dry sound (Blend 0: the effects alone)");
    }

    // The blocks out of order, or alone, change nothing.
    {
        const auto out = run ({ slot ("join"), slot ("splitamp"), ts() });
        check (worst (out, tsAlone) == 0.0, "split and join: a Join or Amp side with no Split before it changes nothing");
    }
}

} // namespace gigrig::fx
