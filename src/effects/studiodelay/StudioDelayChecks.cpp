#include "StudioDelay.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>

// The studio delay's own checks. The time, the repeats and Sync are the delays' shared checks (delayChecks in
// EffectChecks.cpp); these are what is new in it: Duck, Diff, Drive and the filters in the repeats. 18 Dec 2026.

namespace gigrig::fx
{

void delayChecks (const std::string& id, const Check&);

using namespace test;

namespace
{
    constexpr double rate = 96000.0;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    std::vector<float> wetOf (Effect& fx, const std::vector<float>& x)
    {
        auto y = run (fx, x);
        for (size_t i = 0; i < x.size(); ++i) y[i] -= x[i];
        return y;
    }

    double windowRms (const std::vector<float>& y, double from, double to)
    {
        const size_t a = (size_t) (from * rate), b = std::min (y.size(), (size_t) (to * rate));
        double s = 0.0;
        for (size_t i = a; i < b; ++i) s += (double) y[i] * y[i];
        return std::sqrt (s / (double) std::max<size_t> (1, b - a));
    }

    float windowPeak (const std::vector<float>& y, double from, double to)
    {
        float top = 0.0f;
        for (size_t i = (size_t) (from * rate); i < std::min (y.size(), (size_t) (to * rate)); ++i) top = std::max (top, std::abs (y[i]));
        return top;
    }
}

void studioDelayChecks (const Check& check)
{
    delayChecks ("studiodelay", check);

    auto fx = makeEffect ("studiodelay");
    fx->prepare (rate, 64);
    fx->setParam ("follow", 0.0f);
    fx->setParam ("time", 250.0f);
    fx->setParam ("feedback", 40.0f);
    fx->setParam ("mix", 100.0f);
    fx->setParam ("mod", 0.0f);

    // ---- Mix at 0: the sound exactly as it was ----
    {
        fx->setParam ("mix", 0.0f);
        fx->reset();
        const auto x = sine (330.0, 0.8, 0.2, rate);
        const auto y = run (*fx, x);
        double diff = 0.0;
        for (size_t i = 0; i < x.size(); ++i) diff = std::max (diff, (double) std::abs (y[i] - x[i]));
        check (diff == 0.0, "studiodelay: Mix at 0 leaves the sound exactly as it was");
        fx->setParam ("mix", 100.0f);
    }

    // ---- Duck: the repeats are held down while the sound comes in, and come back up in the gap ----
    {
        const auto phrase = [&] (float duck)
        {
            fx->setParam ("duck", duck);
            fx->reset();
            auto x = sine (440.0, 1.0, 0.25, rate);         // a held note for a second (about -15 dB), then a gap
            x.resize ((size_t) (2.0 * rate), 0.0f);
            return wetOf (*fx, x);
        };

        const auto plain = phrase (0.0f), ducked = phrase (18.0f);
        const double under = db (windowRms (ducked, 0.6, 0.95) / windowRms (plain, 0.6, 0.95));
        const double gap = db (windowRms (ducked, 1.5, 1.7) / windowRms (plain, 1.5, 1.7));
        check (under < -12.0 && gap > -3.0, "studiodelay: Duck at 18 dB holds the repeats " + num (-under) + " dB down while a note is held, and lets them back up in the gap ("
                                            + num (gap) + " dB against no ducking)");

        fx->setParam ("duck", 0.0f);
    }

    // ---- Diff: each repeat smeared into a soft wash; Diff 0 a clean repeat ----
    {
        const auto click = [&] (float diff)
        {
            fx->setParam ("diff", diff);
            fx->reset();
            std::vector<float> x ((size_t) (0.6 * rate), 0.0f);
            x[0] = 0.5f;
            return wetOf (*fx, x);
        };

        const auto clean = click (0.0f), smeared = click (10.0f);
        const float sharp = windowPeak (clean, 0.2, 0.33), soft = windowPeak (smeared, 0.2, 0.33);
        const double energy = db (windowRms (smeared, 0.2, 0.33) / windowRms (clean, 0.2, 0.33));
        check (soft < sharp * 0.6f && energy > -6.0 && energy < 3.0,
               "studiodelay: Diff at 10 smears a click's repeat (its peak " + num (db (soft / sharp)) + " dB lower, about as much sound: " + num (energy) + " dB)");
        fx->setParam ("diff", 0.0f);
    }

    // ---- Drive: rounds off loud repeats, leaves quiet ones as they were ----
    {
        const auto echo = [&] (float drive, double level)
        {
            fx->setParam ("drive", drive);
            fx->reset();
            auto x = sine (220.0, 0.1, level, rate);
            x.resize ((size_t) (0.5 * rate), 0.0f);
            return windowPeak (wetOf (*fx, x), 0.24, 0.36);
        };

        const double loud = db (echo (10.0f, 0.9) / echo (0.0f, 0.9)), quiet = db (echo (10.0f, 0.01) / echo (0.0f, 0.01));
        check (loud < -2.0 && std::abs (quiet) < 0.5,
               "studiodelay: Drive at 10 rounds off a loud repeat (" + num (loud) + " dB) and leaves a quiet one as it was (" + num (quiet, 2) + " dB)");
        fx->setParam ("drive", 0.0f);
    }

    // ---- the LPF is inside the repeats: a high note's echo is darkened, a low one's is not ----
    {
        const auto echoOf = [&] (double hz, float lpf)
        {
            fx->setParam ("highcut", lpf);
            fx->reset();
            auto x = sine (hz, 0.1, 0.1, rate);
            x.resize ((size_t) (0.5 * rate), 0.0f);
            return windowRms (wetOf (*fx, x), 0.25, 0.35);
        };

        const double high = db (echoOf (6000.0, 2000.0f) / echoOf (6000.0, 20000.0f)), low = db (echoOf (500.0, 2000.0f) / echoOf (500.0, 20000.0f));
        check (high < -12.0 && low > -1.5, "studiodelay: LPF at 2 kHz darkens the repeats (a 6 kHz echo " + num (high) + " dB, a 500 Hz one " + num (low) + " dB)");
        fx->setParam ("highcut", 7000.0f);
    }

    // ---- Width (stereo, second round 18 Dec 2026): 0 is the mono delay with no side signal; turned up, the repeats go left,
    //      right, left, and the two sides together are still the mono repeats ----
    {
        auto wide = makeEffect ("studiodelay");
        wide->prepare (rate, 64);
        auto mono = makeEffect ("studiodelay");
        mono->prepare (rate, 64);

        for (auto* e : { wide.get(), mono.get() })
        {
            e->setParam ("follow", 0.0f);
            e->setParam ("time", 250.0f);
            e->setParam ("feedback", 50.0f);
            e->setParam ("mix", 100.0f);
            e->setParam ("mod", 0.0f);
            e->setParam ("lowcut", 20.0f);
            e->setParam ("highcut", 20000.0f);
        }

        wide->setParam ("width", 10.0f);
        wide->reset();
        mono->reset();

        std::vector<float> x ((size_t) (1.0 * rate), 0.0f);
        for (int i = 0; i < 480; ++i)
            x[(size_t) i] = 0.5f * std::sin (6.2831853f * 1000.0f * (float) i / (float) rate);       // a 5 ms beep

        std::vector<float> left (x.size()), right (x.size()), mid = x, plain = x;
        bool monoSide = false, wideSide = false;
        double gap = 0.0;

        for (size_t at = 0; at < x.size(); at += 64)
        {
            float* p = mid.data() + at;
            float* q = plain.data() + at;
            wide->process (&p, 1, 64);
            mono->process (&q, 1, 64);
            const float* sd = wide->side();
            wideSide = wideSide || sd != nullptr;
            monoSide = monoSide || mono->side() != nullptr;

            for (int i = 0; i < 64; ++i)
            {
                left[at + (size_t) i] = p[i] + (sd != nullptr ? sd[i] : 0.0f);
                right[at + (size_t) i] = p[i] - (sd != nullptr ? sd[i] : 0.0f);
                gap = std::max (gap, (double) std::abs (p[i] - q[i]));
            }
        }

        const auto loud = [&] (const std::vector<float>& v, double from)
        {
            double s = 0.0;
            for (size_t i = (size_t) (from * rate); i < (size_t) ((from + 0.02) * rate); ++i) s += (double) v[i] * v[i];
            return 10.0 * std::log10 (std::max (s, 1.0e-20));
        };

        const double l1 = loud (left, 0.249), r1 = loud (right, 0.249), l2 = loud (left, 0.499), r2 = loud (right, 0.499), l3 = loud (left, 0.749), r3 = loud (right, 0.749);
        check (! monoSide && wideSide && gap == 0.0, "studiodelay: Width at 0 makes no side signal, and with Width up the two sides together are the mono repeats to the last sample");
        check (l1 - r1 > 40.0 && r2 - l2 > 40.0 && l3 - r3 > 40.0,
               "studiodelay: at full Width the repeats go left, right, left (the first is " + num (l1 - r1) + " dB louder on the left, the second "
               + num (r2 - l2) + " dB louder on the right, the third " + num (l3 - r3) + " dB louder on the left)");
    }

    // ---- everything at full stays under control ----
    {
        fx->setParam ("feedback", 95.0f);
        fx->setParam ("drive", 10.0f);
        fx->setParam ("diff", 10.0f);
        fx->setParam ("lowcut", 20.0f);
        fx->setParam ("highcut", 20000.0f);
        fx->reset();
        auto loud = sine (220.0, 0.5, 0.9, rate);
        loud.resize ((size_t) (8.0 * rate), 0.0f);
        const auto r = run (*fx, loud);
        float top = 0.0f;
        bool finite = true;
        for (float v : r) { top = std::max (top, std::abs (v)); finite = finite && std::isfinite (v); }
        check (finite && top < 4.0f, "studiodelay: Fdbk at full with Drive and Diff up and a loud note stays under control (peak " + num (db (top)) + " dB)");
    }
}

} // namespace gigrig::fx
