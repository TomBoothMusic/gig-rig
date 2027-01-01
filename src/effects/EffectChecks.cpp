#include <sstream>
#include "EffectChecks.h"
#include "Chain.h"
#include "Oversampler.h"
#include "amp/NamAmp.h"
#include "amp/QuickTanh.h"
#include "ir/IrTools.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>

namespace gigrig::fx
{

namespace test
{
    constexpr double twoPi = 6.283185307179586;

    std::vector<float> sine (double hz, double seconds, double level, double rate)
    {
        std::vector<float> x ((size_t) (seconds * rate));
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = (float) (level * std::sin (twoPi * hz * (double) i / rate));
        return x;
    }

    double strength (const std::vector<float>& x, size_t from, double hz, double rate)
    {
        const double w = twoPi * hz / rate, c = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;
        for (size_t i = from; i < x.size(); ++i)
        {
            const double s0 = x[i] + c * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        const double n = (double) (x.size() - from);
        return 2.0 * std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / n;
    }

    double rms (const std::vector<float>& x, size_t from)
    {
        double sum = 0.0;
        for (size_t i = from; i < x.size(); ++i)
            sum += (double) x[i] * x[i];
        return x.size() > from ? std::sqrt (sum / (double) (x.size() - from)) : 0.0;
    }

    std::vector<float> run (Effect& fx, std::vector<float> x, int block)
    {
        for (size_t i = 0; i < x.size(); i += (size_t) block)
        {
            float* p = x.data() + i;
            fx.process (&p, 1, (int) std::min<size_t> ((size_t) block, x.size() - i));
        }
        return x;
    }

    std::string num (double v, int places)
    {
        char t[48];
        std::snprintf (t, sizeof (t), "%.*f", places, v);
        return t;
    }
}

using namespace test;

namespace
{
    constexpr double resetBudgetPercent = 30.0;     // of one block at 96 kHz / 64: the most a reset may take

    bool allFinite (const std::vector<float>& x, float limit = 1.0e3f)
    {
        for (auto v : x)
            if (! std::isfinite (v) || std::abs (v) > limit)
                return false;
        return true;
    }

    float peak (const std::vector<float>& x, size_t from = 0, size_t to = SIZE_MAX)
    {
        float p = 0.0f;
        for (size_t i = from; i < std::min (to, x.size()); ++i)
            p = std::max (p, std::abs (x[i]));
        return p;
    }

    /** Biggest jump from one sample to the next: a click shows up as a jump far bigger than the music makes. */
    float biggestStep (const std::vector<float>& x, size_t from, size_t to)
    {
        float s = 0.0f;
        for (size_t i = std::max<size_t> (from, 1); i < std::min (to, x.size()); ++i)
            s = std::max (s, std::abs (x[i] - x[i - 1]));
        return s;
    }

    std::unique_ptr<Effect> fresh (const EffectType& t, double rate, int block)
    {
        auto fx = t.make();
        fx->prepare (rate, block);
        return fx;
    }

    /** Every setting worked from end to end while a note plays, slowly and then fast, and never reset:
        once every setting is back where it started, the effect must sound as one that was never touched.
        (The jump check above resets the effect between settings, so a setting that leaves it stuck, such as
        the classic reverb going silent for good at its second change of program, went through it unseen.) */
    void comesBackChecks (const EffectType& t, const Check& check)
    {
        constexpr double rate = 96000.0;
        constexpr int block = 64;
        constexpr double settle = 8.0, listen = 1.0;
        const auto name = t.id + ": ";

        auto worked = fresh (t, rate, block);
        auto left = fresh (t, rate, block);
        const double hz = worked->checkToneHz();
        const int count = (int) worked->params().size();

        if (count == 0)
            return;

        double phase = 0.0;
        std::vector<float> in ((size_t) block), a ((size_t) block), b ((size_t) block);
        bool finite = true;

        const auto blocks = [&] (int howMany, double* sumA, double* sumB, double* sumAdd, double* sumAddB, double* sumIn)
        {
            for (int n = 0; n < howMany; ++n)
            {
                for (auto& v : in)
                {
                    v = (float) (0.1 * std::sin (phase));
                    phase += twoPi * hz / rate;
                    if (phase > twoPi) phase -= twoPi;
                }

                a = in;
                b = in;
                float* pa = a.data();
                float* pb = b.data();
                worked->process (&pa, 1, block);
                left->process (&pb, 1, block);

                for (int i = 0; i < block; ++i)
                {
                    finite = finite && std::isfinite (a[(size_t) i]) && std::abs (a[(size_t) i]) < 1.0e3f;
                    if (sumA != nullptr)
                    {
                        *sumA += (double) a[(size_t) i] * a[(size_t) i];
                        *sumB += (double) b[(size_t) i] * b[(size_t) i];
                        *sumAdd += (double) (a[(size_t) i] - in[(size_t) i]) * (a[(size_t) i] - in[(size_t) i]);
                        *sumAddB += (double) (b[(size_t) i] - in[(size_t) i]) * (b[(size_t) i] - in[(size_t) i]);
                        *sumIn += (double) in[(size_t) i] * in[(size_t) i];
                    }
                }
            }
        };

        const int slow = (int) (0.12 * rate / block), fast = 3;

        for (int p = 0; p < count; ++p)
        {
            const auto info = worked->params()[(size_t) p];
            const auto saved = worked->getParam (p);

            for (int k = 0; k < 4; ++k)
            {
                worked->setParam (p, (k % 2) == 0 ? info.min : info.max);
                blocks (slow, nullptr, nullptr, nullptr, nullptr, nullptr);
            }

            for (int k = 0; k < 24; ++k)
            {
                worked->setParam (p, (k % 2) == 0 ? info.min : info.max);
                blocks (fast, nullptr, nullptr, nullptr, nullptr, nullptr);
            }

            worked->setParam (p, saved);
            blocks (slow, nullptr, nullptr, nullptr, nullptr, nullptr);
        }

        blocks ((int) (settle * rate / block), nullptr, nullptr, nullptr, nullptr, nullptr);

        double sa = 0.0, sb = 0.0, da = 0.0, db = 0.0, si = 0.0;
        blocks ((int) (listen * rate / block), &sa, &sb, &da, &db, &si);

        const auto dB = [] (double x) { return 10.0 * std::log10 (std::max (x, 1.0e-20)); };
        const double whole = dB (sa) - dB (sb);                 // the whole sound, worked against left alone
        const double addedA = dB (da) - dB (si), addedB = dB (db) - dB (si);   // what the effect adds, against the note
        // Under 6% of the note in both, what it adds is not worth comparing (the optical compressor's slow cell
        // still holds a third of a dB eight seconds after a hard squeeze, as the real one does).
        const bool addsSomething = addedA > -24.0 || addedB > -24.0;
        const double added = addsSomething ? std::max (addedA, -24.0) - std::max (addedB, -24.0) : 0.0;

        check (finite && std::abs (whole) < 3.0 && std::abs (added) < 6.0,
               name + "every setting worked from end to end and put back, never reset: it sounds as one left alone (whole sound "
                   + num (whole, 1) + " dB, what it adds " + num (added, 1) + " dB against one never touched)");
    }

    void standardChecks (const EffectType& t, const Check& check)
    {
        constexpr double rate = 96000.0;
        constexpr int block = 64;
        const auto name = t.id + ": ";

        // ---- the type is what the registry says ----
        {
            auto fx = t.make();
            check (fx != nullptr && fx->typeId() == t.id, name + "makes an effect whose id matches the list");

            bool unique = true, ranged = true;
            for (size_t i = 0; i < fx->params().size(); ++i)
            {
                const auto& p = fx->params()[i];
                ranged = ranged && p.min < p.max && p.def >= p.min && p.def <= p.max && ! p.id.empty();
                for (size_t j = 0; j < i; ++j)
                    unique = unique && fx->params()[j].id != p.id;
            }
            check (unique && ranged, name + "every setting has its own id, a range and a default inside it");
        }

        // ---- silence: nothing broken, and no sound out of nothing ----
        {
            auto fx = fresh (t, rate, block);
            const auto out = run (*fx, std::vector<float> ((size_t) rate, 0.0f));
            check (allFinite (out), name + "silence in gives no broken numbers");
            if (! fx->makesSoundFromSilence())
                check (peak (out, (size_t) (0.5 * rate)) < 1.0e-4f, name + "silence in gives silence out (peak " + num (gainToDb (peak (out, (size_t) (0.5 * rate)))) + " dB)");
        }

        // ---- full-scale noise and a sine sweep ----
        {
            auto fx = fresh (t, rate, block);
            std::mt19937 random (11);
            std::uniform_real_distribution<float> u (-1.0f, 1.0f);
            std::vector<float> noise ((size_t) rate);
            for (auto& v : noise) v = u (random);
            check (allFinite (run (*fx, noise)), name + "full-scale noise gives no broken numbers");

            std::vector<float> sweep ((size_t) (2.0 * rate));
            double phase = 0.0;
            for (size_t i = 0; i < sweep.size(); ++i)
            {
                const double hz = 20.0 * std::pow (1000.0, (double) i / (double) sweep.size());
                phase += twoPi * hz / rate;
                sweep[i] = (float) (0.25 * std::sin (phase));
            }
            fx->reset();
            check (allFinite (run (*fx, sweep)), name + "a sine sweep from 20 Hz to 20 kHz gives no broken numbers");
        }

        // ---- sound in, sound out ----
        {
            auto fx = fresh (t, rate, block);
            const auto out = run (*fx, sine (fx->checkToneHz(), 0.6, 0.1, rate));
            const auto level = rms (out, (size_t) (0.3 * rate));
            check (level > 0.003, name + "a -20 dB note in gives sound out (" + num (gainToDb ((float) level)) + " dB)");
        }

        // ---- every setting jumped between its ends: no broken numbers, no clicks ----
        {
            auto fx = fresh (t, rate, block);
            auto x = sine (fx->checkToneHz(), 1.2, 0.1, rate);

            for (int p = 0; p < (int) fx->params().size(); ++p)
            {
                const auto info = fx->params()[(size_t) p];
                const auto saved = fx->getParam (p);

                // Steady at each end first, to know how steep the music itself is there.
                float steady = 0.0f;
                for (float v : { info.min, info.max })
                {
                    fx->setParam (p, v);
                    fx->reset();
                    const auto out = run (*fx, x);
                    steady = std::max (steady, biggestStep (out, (size_t) (0.2 * rate), out.size()));
                }

                // Then jumping every 0.1 s. An effect that can sing by itself at the top of a setting (the three-head tape
                // echo past Intensity 7) starts the jumps afresh, as the steady runs did: what the steady run at the top
                // left singing on its tape is no click of the jumps' (28 Dec 2026). Every other effect carries on as before.
                if (fx->singsByItself())
                    fx->reset();
                std::vector<float> out = x;
                bool high = false;
                for (size_t i = 0; i < out.size(); i += (size_t) block)
                {
                    if (i % (size_t) (0.1 * rate) < (size_t) block)
                        fx->setParam (p, (high = ! high) ? info.max : info.min);
                    float* ptr = out.data() + i;
                    fx->process (&ptr, 1, (int) std::min<size_t> ((size_t) block, out.size() - i));
                }

                check (allFinite (out), name + "jumping '" + info.label + "' between its ends gives no broken numbers");

                if (info.kind == ParamInfo::Kind::continuous)
                {
                    const auto jump = biggestStep (out, (size_t) (0.2 * rate), out.size());
                    check (jump <= steady * 2.0f + 1.0e-4f, name + "jumping '" + info.label + "' does not click (biggest step "
                                                            + num (jump, 4) + ", music alone " + num (steady, 4) + ")");
                }

                fx->setParam (p, saved);
            }
        }

        // ---- switched on and off in a chain: no clicks ----
        {
            Chain chain;
            ChainModel m;
            m.slots.push_back ({ t.id, true, {}, {} });
            chain.setModel (m);
            chain.prepare (rate, block);
            auto x = sine (fresh (t, rate, block)->checkToneHz(), 1.6, 0.1, rate);

            const auto steadyRun = [&] (bool on)
            {
                chain.setSlotOn (0, on);
                auto out = x;
                for (size_t i = 0; i < out.size(); i += (size_t) block)
                    chain.process (out.data() + i, (int) std::min<size_t> ((size_t) block, out.size() - i));
                return biggestStep (out, (size_t) (0.3 * rate), out.size());
            };
            const float steady = std::max (steadyRun (true), steadyRun (false));

            auto out = x;
            bool on = true;
            for (size_t i = 0; i < out.size(); i += (size_t) block)
            {
                if (i % (size_t) (0.15 * rate) < (size_t) block)
                    chain.setSlotOn (0, on = ! on);
                chain.process (out.data() + i, (int) std::min<size_t> ((size_t) block, out.size() - i));
            }
            const auto jump = biggestStep (out, (size_t) (0.2 * rate), out.size());
            check (allFinite (out) && jump <= steady * 2.0f + 1.0e-4f,
                   name + "switching on and off does not click (biggest step " + num (jump, 4) + ", music alone " + num (steady, 4) + ")");
        }

        // ---- latency: an impulse comes out where the effect says ----
        {
            auto fx = fresh (t, rate, block);
            if (fx->answersAClick())
            {
            run (*fx, std::vector<float> ((size_t) (0.3 * rate), 0.0f));
            // A short, sharp burst (a pick attack), not a single sample, so a gate opens for it.
            std::vector<float> click ((size_t) (0.1 * rate), 0.0f);
            for (size_t i = 0; i < (size_t) (0.002 * rate); ++i)
                click[i] = (float) (0.05 * std::cos (twoPi * 1500.0 * (double) i / rate));
            const auto out = run (*fx, click);
            const auto top = peak (out);
            size_t onset = 0;
            while (onset < out.size() && std::abs (out[onset]) < top * 0.05f)
                ++onset;
            const int said = fx->latencySamples();
            check (top > 0.0f && (int) onset >= said - 3 && (int) onset <= said + (int) (0.005 * rate),
                   name + "says its delay is " + std::to_string (said) + " samples; a click arrived after " + std::to_string (onset));
            }
        }

        // ---- processor time at 96 kHz / 64 samples ----
        {
            auto fx = fresh (t, rate, block);
            auto x = sine (fx->checkToneHz(), 2.0, 0.2, rate);
            double best = 1.0e9;

            for (int attempt = 0; attempt < 3; ++attempt)
            {
                auto y = x;
                const auto start = std::chrono::steady_clock::now();
                for (size_t i = 0; i + block <= y.size(); i += block)
                {
                    float* p = y.data() + i;
                    fx->process (&p, 1, block);
                }
                const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
                best = std::min (best, seconds / ((double) y.size() / rate) * 100.0);
            }

            check (best <= fx->cpuBudgetPercent(), name + "uses " + num (best, 2) + "% of each block (budget " + num (fx->cpuBudgetPercent(), 0) + "%)");
        }

        // ---- a side signal carried beside the sound (Effect::SideRule, 28 Dec 2026) ----
        // A stereo effect earlier in a chain makes a side signal (left is the chain's sound plus it, right minus it). An
        // effect that says it rides through, or follows, is handed it as a second channel. The chain's own sound must
        // then be the very samples it is with no side signal there: the room, the looper and every mono output hear
        // only that. An effect that rides must also treat the side as left and right each put through it alone would
        // come out; one that follows must give the side the level it gives the sound.
        if (const auto rule = t.make()->sideRule(); rule == Effect::SideRule::rides || rule == Effect::SideRule::follows)
        {
            const size_t len = (size_t) rate;
            std::vector<float> x (len), sd (len);
            for (size_t i = 0; i < len; ++i)
            {
                const double s = (double) i / rate;
                const double pluck = 0.25 + 0.75 * std::exp (-3.0 * std::fmod (s, 0.5));       // a note every half second, dying away
                x[i] = (float) (0.3 * pluck * (std::sin (twoPi * 220.0 * s) + 0.4 * std::sin (twoPi * 440.0 * s) + 0.2 * std::sin (twoPi * 1320.0 * s)));
                sd[i] = (float) (0.06 * pluck * (std::sin (twoPi * 331.0 * s + 0.7) + 0.5 * std::sin (twoPi * 2210.0 * s)) * (0.6 + 0.4 * std::sin (twoPi * 0.9 * s)));
            }

            auto alone = fresh (t, rate, block), beside = fresh (t, rate, block);
            const auto plain = run (*alone, x, block);
            auto sound = x, side = sd;
            for (size_t i = 0; i < len; i += (size_t) block)
                beside->processCarrying (sound.data() + i, side.data() + i, (int) std::min<size_t> ((size_t) block, len - i));

            const size_t from = len / 4;
            const double sideIn = rms (sd, from), sideOut = rms (side, from);

            if (rule == Effect::SideRule::rides)
            {
                std::vector<float> l (len), r (len);
                for (size_t i = 0; i < len; ++i)
                {
                    l[i] = x[i] + sd[i];
                    r[i] = x[i] - sd[i];
                }
                auto left = fresh (t, rate, block), right = fresh (t, rate, block);
                l = run (*left, l, block);
                r = run (*right, r, block);

                double worst = 0.0;
                for (size_t i = from; i < len; ++i)
                    worst = std::max (worst, (double) std::abs (0.5f * (l[i] - r[i]) - side[i]));

                check (plain == sound && allFinite (side) && worst < 0.05 * std::max (sideOut, 1.0e-6),
                       name + "a side signal riding through leaves the sound itself the same to the last sample, and comes out as left and right each put through it would (off by "
                            + num (100.0 * worst / std::max (sideOut, 1.0e-6), 2) + "% of its level)");
            }
            else
            {
                const double soundDb = gainToDb ((float) (rms (plain, from) / std::max (rms (x, from), 1.0e-9)));
                const double sideDb = gainToDb ((float) (sideOut / std::max (sideIn, 1.0e-9)));
                check (plain == sound && allFinite (side) && std::abs (sideDb - soundDb) < 1.5,
                       name + "a side signal following leaves the sound itself the same to the last sample, and is turned up or down as the sound is (sound "
                            + num (soundDb, 2) + " dB, side " + num (sideDb, 2) + " dB)");
            }
        }

        // ---- a reset on the sound thread (28 Dec 2026) ----
        // A chain that comes back from off, and the BASS switch letting a guitar go, reset its delays and reverbs
        // on the sound thread (Chain::resetEach), inside one block. A reset that clears megabytes of memory takes
        // a large share of that block by itself: the delay processor's first took nearly half.
        {
            auto fx = fresh (t, rate, block);
            run (*fx, sine (fx->checkToneHz(), 0.2, 0.2, rate));
            double best = 1.0e9;

            for (int attempt = 0; attempt < 5; ++attempt)
            {
                const auto start = std::chrono::steady_clock::now();
                fx->reset();
                best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count());
            }

            const double share = best / ((double) block / rate) * 100.0;
            check (share <= resetBudgetPercent, name + "a reset takes " + num (share, 1) + "% of one block (it may run on the sound thread: budget " + num (resetBudgetPercent, 0) + "%)");
        }

        comesBackChecks (t, check);
    }

    void oversamplerChecks (const Check& check)
    {
        for (double base : { 48000.0, 96000.0 })
        {
            Oversampler os;
            os.prepare (base, 8192);
            const int f = os.getFactor();
            const auto tag = "oversampler at " + num (base / 1000.0, 0) + " kHz: ";

            double worstPass = 0.0, worstImage = -200.0;
            for (double hz : { 1000.0, 10000.0, 18000.0 })
            {
                auto in = sine (hz, 8192.0 / base, 1.0, base);
                in.resize (8192);
                os.clear();
                const float* u = os.up (in.data(), 8192, 0);
                std::vector<float> up (u, u + 8192 * f), back (8192);
                os.down (back.data(), 8192, 0);
                worstPass = std::max (worstPass, std::abs (20.0 * std::log10 (strength (back, 4096, hz, base))));
                worstImage = std::max (worstImage, 20.0 * std::log10 (strength (up, 4096 * (size_t) f, base - hz, base * f) + 1.0e-12));
            }

            check (worstPass < 0.1, tag + "a tone up and back down keeps its level (worst " + num (worstPass, 3) + " dB)");
            check (worstImage < -70.0, tag + "upsampling leaves no mirror tones (worst " + num (worstImage) + " dB)");
            check (os.latencySamples() >= 0 && os.latencySamples() < 16, tag + "adds " + std::to_string (os.latencySamples()) + " samples of delay");
        }
    }

    void chainChecks (const Check& check)
    {
        // Presets as text.
        ChainModel m;
        m.slots.push_back ({ "ts", true, { { "drive", 7.5f }, { "tone", 3.0f } }, {} });
        m.slots.push_back ({ "klon", false, { { "gain", 2.0f } }, { { "note", "a b=c" } } });
        const auto back = ChainModel::fromText (m.toText());
        check (back.slots.size() == 2 && back.slots[0].type == "ts" && back.slots[0].param ("drive", 0) == 7.5f
               && ! back.slots[1].on && back.slots[1].text ("note") == "a b=c",
               "chain: a preset written as text reads back the same");

        std::vector<std::string> skipped;
        const auto odd = ChainModel::fromText ("# note\r\nslot=nonsense\ndrive=3\nslot=bd\ngain=abc\ntone=2\n", &skipped);
        check (odd.slots.size() == 1 && odd.slots[0].type == "bd" && odd.slots[0].param ("tone", 0) == 2.0f
               && odd.slots[0].param ("gain", -1) == -1.0f && skipped.size() == 1,
               "chain: a preset with an unknown effect, bad numbers and Windows line ends still loads the rest");

        // Adding a preset to what is already there (presets stacked, not replaced).
        {
            ChainModel row;
            row.slots.push_back ({ "comp", true, {}, {} });
            row.slots.push_back ({ "amp", true, {}, {} });
            ChainModel drives;
            drives.slots.push_back ({ "klon", true, {}, {} });
            drives.slots.push_back ({ "bd", true, { { "gain", 5.2f } }, {} });
            const int added = row.addFrom (drives, Chain::maxSlots);
            check (added == 2 && row.slots.size() == 4 && row.slots[0].type == "comp" && row.slots[1].type == "klon"
                   && row.slots[2].type == "bd" && row.slots[2].param ("gain", 0) == 5.2f && row.slots[3].type == "amp",
                   "chain: adding a preset keeps what is there and puts the new effects in front of the amp");

            ChainModel pedalRow;
            pedalRow.slots.push_back ({ "comp", true, {}, {} });
            pedalRow.slots.push_back ({ "volume", true, {}, {} });
            pedalRow.slots.push_back ({ "amp", true, {}, {} });
            pedalRow.addFrom (drives, Chain::maxSlots);
            ChainModel pedalFirst;
            pedalFirst.slots.push_back ({ "volume", true, {}, {} });
            pedalFirst.slots.push_back ({ "comp", true, {}, {} });
            pedalFirst.slots.push_back ({ "amp", true, {}, {} });
            pedalFirst.addFrom (drives, Chain::maxSlots);
            check (pedalRow.slots.size() == 5 && pedalRow.slots[1].type == "klon" && pedalRow.slots[2].type == "bd" && pedalRow.slots[3].type == "volume" && pedalRow.slots[4].type == "amp"
                   && pedalFirst.slots[0].type == "volume" && pedalFirst.slots[2].type == "klon" && pedalFirst.slots[4].type == "amp",
                   "chain: a volume pedal right in front of the amp stays between the added drives and the amp; one elsewhere in the row is left where it is");

            ChainModel full;
            for (int k = 0; k < Chain::maxSlots - 1; ++k) full.slots.push_back ({ "boost", true, {}, {} });
            check (full.addFrom (drives, Chain::maxSlots) == 1 && (int) full.slots.size() == Chain::maxSlots,
                   "chain: adding a preset stops when the chain is full");
        }

        // Changing the row while sound plays: no clicks, settings carried across.
        constexpr double rate = 96000.0;
        Chain chain;
        ChainModel a;
        a.slots.push_back ({ "boost", true, { { "boost", 6.0f } }, {} });
        chain.setModel (a);
        chain.prepare (rate, 64);
        auto x = sine (330.0, 1.0, 0.1, rate);

        ChainModel b = a;
        b.slots.push_back ({ "bd", true, {}, {} });
        ChainModel c;
        c.slots.push_back (b.slots[1]);
        c.slots.push_back (b.slots[0]);

        float worst = 0.0f;
        std::vector<float> steadyOut = x;
        for (size_t i = 0; i < steadyOut.size(); i += 64) chain.process (steadyOut.data() + i, 64);
        const float steadyA = biggestStep (steadyOut, 9600, steadyOut.size());

        auto out = x;
        for (size_t i = 0; i < out.size(); i += 64)
        {
            if (i == 32000) chain.setModel (b);
            if (i == 64000) chain.setModel (c);
            chain.process (out.data() + i, 64);
            chain.collectGarbage();
        }
        worst = biggestStep (out, 9600, out.size());
        check (allFinite (out) && worst < std::max (steadyA, 0.01f) * 4.0f,
               "chain: adding and reordering effects while playing fades across without a click (biggest step " + num (worst, 4) + ")");
        check (chain.model().slots.size() == 2 && chain.model().slots[0].type == "bd" && chain.effect (1) != nullptr
               && std::abs (chain.effect (1)->getParam (0) - 6.0f) < 1.0e-6f,
               "chain: a reordered effect keeps its settings");

        // Latency adds up over the slots that are on.
        int expect = 0;
        for (int s = 0; s < 2; ++s) expect += chain.effect (s)->latencySamples();
        const bool sums = chain.latencySamples() == expect;
        chain.setSlotOn (0, false);
        check (sums && chain.latencySamples() == chain.effect (1)->latencySamples(), "chain: its delay is the sum of the effects that are on");

        // ---- a side signal through a chain (Effect::SideRule; Tom, 28 Dec 2026: "pedal in the chain, hidden stereo") ----
        // A stereo effect in a chain makes a side signal; the effects after it treat it each by its own rule. Whatever
        // they do with it, the chain's own sound is the samples it is with nobody collecting a side signal at all.
        {
            constexpr int blk = 64;
            const size_t len = (size_t) (2.0 * rate);
            std::vector<float> guitar (len);
            for (size_t i = 0; i < len; ++i)
            {
                const double s = (double) i / rate;
                const double pluck = 0.2 + 0.8 * std::exp (-3.0 * std::fmod (s, 0.5));
                guitar[i] = (float) (0.25 * pluck * (std::sin (twoPi * 196.0 * s) + 0.5 * std::sin (twoPi * 392.0 * s) + 0.25 * std::sin (twoPi * 1568.0 * s)));
            }

            struct Played { std::vector<float> sound, side; bool heard = false, heardLast = false; };
            const auto play = [&] (const ChainModel& m, std::vector<float> in, bool collect, const std::vector<float>* carried = nullptr, int offAt = -1, int onAt = -1)
            {
                Chain ch;
                ch.setModel (m);
                ch.prepare (rate, blk);
                Played p;
                p.sound = std::move (in);
                p.side = carried != nullptr ? *carried : std::vector<float> (len, 0.0f);

                for (size_t i = 0; i < len; i += (size_t) blk)
                {
                    if ((int) i == offAt) ch.setSlotOn (1, false);
                    if ((int) i == onAt)  ch.setSlotOn (1, true);
                    if (carried != nullptr)     ch.carrySide (p.side.data() + i, true);
                    else                        ch.setSide (collect ? p.side.data() + i : nullptr);
                    ch.process (p.sound.data() + i, blk);
                    p.heardLast = ch.sideSounding();
                    p.heard = p.heard || p.heardLast;
                }
                return p;
            };

            const SlotModel chorus { "spatialchorus", true, { { "mode", 2.0f }, { "width", 10.0f } }, {} };
            const SlotModel peq { "peq", true, { { "lowcut", 120.0f }, { "high", 6.0f }, { "hmg", -5.0f } }, {} };
            const SlotModel pedal { "volume", true, { { "pedal", 60.0f } }, {} };
            const size_t from = (size_t) (0.5 * rate);

            // The chorus alone: what it puts in the chain, and its side signal.
            ChainModel alone;
            alone.slots = { chorus };
            const auto made = play (alone, guitar, true);

            // Then an EQ, the channel EQ and a volume pedal: the side rides through all three.
            ChainModel linear;
            linear.slots = { chorus, peq, pedal };
            const auto wide = play (linear, guitar, true), narrow = play (linear, guitar, false);

            ChainModel after;
            after.slots = { peq, pedal };
            std::vector<float> l (len), r (len);
            for (size_t i = 0; i < len; ++i)
            {
                l[i] = made.sound[i] + made.side[i];
                r[i] = made.sound[i] - made.side[i];
            }
            const auto left = play (after, l, false), right = play (after, r, false);
            double worstSide = 0.0, worstSum = 0.0, sideLevel = 0.0;
            for (size_t i = from; i < len; ++i)
            {
                worstSide = std::max (worstSide, (double) std::abs (0.5f * (left.sound[i] - right.sound[i]) - wide.side[i]));
                worstSum = std::max (worstSum, (double) std::abs (0.5f * (left.sound[i] + right.sound[i]) - wide.sound[i]));
                sideLevel = std::max (sideLevel, (double) std::abs (wide.side[i]));
            }
            check (wide.sound == narrow.sound && wide.heard && made.heard && sideLevel > 0.005 && worstSide < 1.0e-5 && worstSum < 1.0e-5,
                   "chain: a stereo chorus followed by an EQ and a volume pedal gives the chain the same samples whether or not its side signal is collected, and the side comes out as left and right each put through the EQ and the pedal would (side peaks at "
                   + num (sideLevel, 3) + ", off by " + num (worstSide * 1.0e6, 2) + " millionths; the two together off by " + num (worstSum * 1.0e6, 2) + ")");

            // A drive after the chorus bends the sound: the side signal ends there, and the chain's own sound is as ever.
            ChainModel bent;
            bent.slots = { chorus, { "ts", true, {}, {} } };
            const auto ended = play (bent, guitar, true), endedPlain = play (bent, guitar, false);
            check (ended.sound == endedPlain.sound && ! ended.heardLast && peak (ended.side, from) == 0.0f,
                   "chain: a drive after a stereo effect ends its side signal (two sides through a drive are not the two sides of anything), and the chain sounds as it always did");

            // A reverb after it leaves the dry sound whole and adds its tail: the side goes round it untouched.
            ChainModel tailed;
            tailed.slots = { chorus, { "spring", true, {}, {} } };
            const auto round = play (tailed, guitar, true), roundPlain = play (tailed, guitar, false);
            check (round.sound == roundPlain.sound && round.side == made.side,
                   "chain: a reverb after a stereo chorus leaves the chorus's side signal exactly as it was (the reverb adds its tail to the one signal)");

            // A side signal that comes in from outside (the mixer's channel strip is handed a guitar chain's): the same rules.
            const auto carried = play (after, made.sound, false, &made.side);
            double worstCarried = 0.0;
            for (size_t i = from; i < len; ++i)
                worstCarried = std::max (worstCarried, (double) std::abs (carried.side[i] - wide.side[i]));
            const auto afterPlain = play (after, made.sound, false);
            check (carried.sound == afterPlain.sound && carried.heardLast && worstCarried < 1.0e-6,
                   "chain: a side signal handed in from outside rides through an EQ and a volume pedal as one made in the chain does, and the chain's own sound is untouched by it (off by "
                   + num (worstCarried * 1.0e6, 2) + " millionths)");

            // The EQ switched off and on again under a side signal: the side fades across with the sound, with no click,
            // and the chain's own sound is what it is with no side collected.
            const int offAt = (int) (0.8 * rate) / blk * blk, onAt = (int) (1.3 * rate) / blk * blk;
            const auto switched = play (linear, guitar, true, nullptr, offAt, onAt), switchedPlain = play (linear, guitar, false, nullptr, offAt, onAt);
            const float steady = biggestStep (wide.side, from, len);
            const float jump = std::max (biggestStep (switched.side, (size_t) offAt - 64, (size_t) offAt + 4000), biggestStep (switched.side, (size_t) onAt - 64, (size_t) onAt + 4000));
            check (switched.sound == switchedPlain.sound && jump <= steady * 2.0f + 1.0e-4f,
                   "chain: switching an EQ off and on under a side signal fades the side across with the sound, no click (biggest step " + num (jump, 5) + " against " + num (steady, 5) + " steady)");
        }
    }

    void driveCommonChecks (const std::string& id, const std::string& gainId, const std::string& levelId, const Check& check)
    {
        constexpr double rate = 96000.0;
        const auto name = id + ": ";
        const auto x = sine (196.0, 0.8, 0.1, rate);
        const size_t from = (size_t) (0.4 * rate);

        const auto harmonics = [&] (float gain)
        {
            auto fx = makeEffect (id);
            fx->setParam (gainId, gain);
            fx->prepare (rate, 64);
            const auto y = run (*fx, x);
            const double f = strength (y, from, 196.0, rate);
            double h = 0.0;
            for (int k = 2; k <= 6; ++k) h += std::pow (strength (y, from, 196.0 * k, rate), 2.0);
            return std::sqrt (h) / std::max (f, 1.0e-9);
        };

        const auto lo = harmonics (0.0f), hi = harmonics (10.0f);
        check (hi > lo * 2.0 && hi > 0.1, name + "more gain gives more drive (harmonics " + num (lo * 100.0) + "% at 0, " + num (hi * 100.0) + "% at 10)");

        if (! levelId.empty())
        {
            const auto loud = [&] (float db)
            {
                auto fx = makeEffect (id);
                fx->setParam (levelId, db);
                fx->prepare (rate, 64);
                return rms (run (*fx, x), from);
            };
            const auto diff = 20.0 * std::log10 (loud (6.0f) / loud (0.0f));
            check (std::abs (diff - 6.0) < 0.2, name + "level +6 dB is 6 dB louder (" + num (diff, 2) + ")");
        }

        // At its default settings, roughly as loud as the guitar went in, so A/B is fair from the start.
        {
            auto fx = makeEffect (id);
            fx->prepare (rate, 64);
            const auto ratioDb = 20.0 * std::log10 (rms (run (*fx, x), from) / rms (x, from));
            check (std::abs (ratioDb) < 9.0, name + "at its defaults it is within 9 dB of the dry level (" + num (ratioDb) + " dB)");
        }
    }
}

void driveChecks (const std::string& id, const Check& check)
{
    if (id == "bd")             driveCommonChecks (id, "gain", "level", check);
    else if (id == "klon")      driveCommonChecks (id, "gain", "output", check);
    else if (id == "horseman")  driveCommonChecks (id, "gain", "", check);
    else if (id == "bluescircuit")  driveCommonChecks (id, "gain", "", check);
    else if (id == "marshall")  driveCommonChecks (id, "gain", "level", check);
    else if (id == "ts")        driveCommonChecks (id, "drive", "level", check);
    else if (id == "fuzz")      driveCommonChecks (id, "fuzz", "volume", check);
}

void gateChecks (const Check& check)
{
    constexpr double rate = 96000.0;

    // Hiss alone (-75 dB) is turned right down; a note over the same hiss comes through whole.
    std::vector<float> hiss ((size_t) rate);
    unsigned seed = 1;
    for (auto& v : hiss)
    {
        seed = seed * 1664525u + 1013904223u;
        v = (float) (((seed >> 8) / 8388608.0) - 1.0) * 0.00018f;
    }

    auto fx = makeEffect ("gate");
    fx->prepare (rate, 64);
    const auto quiet = run (*fx, hiss);
    const auto inDb = 20.0 * std::log10 (rms (hiss, (size_t) (0.5 * rate)));
    const auto outDb = 20.0 * std::log10 (std::max (rms (quiet, (size_t) (0.5 * rate)), 1.0e-12));
    check (outDb < inDb - 40.0 && fx->meterValue() < -40.0f,
           "gate: hiss on its own is turned down (" + num (inDb) + " dB in, " + num (outDb) + " dB out, meter " + num (fx->meterValue()) + " dB)");

    auto note = sine (196.0, 1.0, 0.05, rate);
    for (size_t i = 0; i < note.size(); ++i) note[i] += hiss[i % hiss.size()];
    fx->reset();
    const auto played = run (*fx, note);
    const auto lossDb = 20.0 * std::log10 (rms (played, (size_t) (0.1 * rate)) / rms (note, (size_t) (0.1 * rate)));
    check (std::abs (lossDb) < 0.2 && fx->meterValue() > -0.5f, "gate: a played note goes through untouched (" + num (lossDb, 2) + " dB)");

    // A note that stops: the gate closes after it, but not before its tail has died away.
    {
        auto x = sine (196.0, 1.0, 0.05, rate);
        for (size_t i = (size_t) (0.5 * rate); i < x.size(); ++i)
            x[i] *= (float) std::exp (-(double) (i - 0.5 * rate) / (0.05 * rate));   // dies away over a few hundred ms
        fx->reset();
        const auto y = run (*fx, x);
        double tailIn = 0.0, tailOut = 0.0;
        for (size_t i = (size_t) (0.55 * rate); i < (size_t) (0.65 * rate); ++i) { tailIn += x[i] * x[i]; tailOut += y[i] * y[i]; }
        check (std::abs (10.0 * std::log10 (tailOut / tailIn)) < 1.0 && fx->meterValue() < -60.0f,
               "gate: a note's tail rings on, then the gate closes (" + num (10.0 * std::log10 (tailOut / tailIn), 2) + " dB on the tail, closed to " + num (fx->meterValue()) + " dB)");
    }
}

void compChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.5 * rate);

    const auto levelDb = [&] (Effect& fx, double inDb)
    {
        fx.reset();
        const auto x = sine (196.0, 1.0, std::pow (10.0, inDb / 20.0), rate);
        return 20.0 * std::log10 (std::max (rms (run (fx, x), from), 1.0e-12)) - 20.0 * std::log10 (rms (x, from));
    };

    auto fx = makeEffect ("comp");
    fx->prepare (rate, 64);

    // Well under the threshold: passes at the same level.
    const double quiet = levelDb (*fx, -50.0);
    check (std::abs (quiet) < 0.5 && fx->meterValue() > -0.5f, "comp: a quiet note passes at its own level (" + num (quiet, 2) + " dB)");

    // Ratio 4: a note 10 dB louder comes out only about 2.5 dB louder.
    const double a = levelDb (*fx, -10.0), b = levelDb (*fx, 0.0);
    const double growth = 10.0 + b - a;                 // how much louder the output got
    check (growth > 1.5 && growth < 4.5 && fx->meterValue() < -10.0f,
           "comp: at ratio 4, 10 dB more in gives about 2.5 dB more out (" + num (growth, 1) + " dB, meter " + num (fx->meterValue()) + " dB)");

    // A higher ratio squeezes harder.
    fx->setParam ("ratio", 3.0f);
    const double a20 = levelDb (*fx, -10.0), b20 = levelDb (*fx, 0.0);
    const double growth20 = 10.0 + b20 - a20;
    check (growth20 < growth - 1.0, "comp: ratio 20 squeezes harder than ratio 4 (" + num (growth20, 1) + " dB more out for 10 dB more in)");
    fx->setParam ("ratio", 0.0f);

    // The buttons move where it starts, as the original's do: 4 starts where it always has (3 dB under its
    // -24 dB threshold: the sounds Tom has saved use 4), and each higher ratio starts later and bends sharper.
    const auto starts = [&] (float ratio, double underDb, double overDb)
    {
        fx->setParam ("ratio", ratio);
        levelDb (*fx, underDb);
        const bool left = fx->meterValue() > -0.05f;
        levelDb (*fx, overDb);
        return left && fx->meterValue() < -0.05f;
    };
    const bool four = starts (0.0f, -27.3, -26.0), eight = starts (1.0f, -25.3, -24.0), twelve = starts (2.0f, -23.3, -22.0), twenty = starts (3.0f, -20.8, -19.5);
    fx->setParam ("ratio", 4.0f);
    const double allGrowth = 10.0 + levelDb (*fx, -5.0) - levelDb (*fx, -15.0);
    fx->setParam ("ratio", 0.0f);
    check (four && eight && twelve && twenty && allGrowth < 1.5,
           "comp: 4 to 1 starts where it always has (27 dB under full level after Input) and 8, 12 and 20 each start later, as the original's buttons do; all buttons in holds a note 10 dB louder to "
               + num (allGrowth, 2) + " dB more out");

    // Mix at 0% is the dry guitar.
    fx->setParam ("mix", 0.0f);
    const double dry = levelDb (*fx, 0.0);
    check (std::abs (dry) < 0.2, "comp: Mix at 0% gives the dry guitar (" + num (dry, 2) + " dB)");
    fx->setParam ("mix", 100.0f);

    // Attack 7 grabs a sudden loud note much sooner than attack 1.
    const auto grabbedAfter = [&] (float attack)
    {
        fx->setParam ("attack", attack);
        fx->reset();
        run (*fx, std::vector<float> ((size_t) (0.2 * rate), 0.0f));
        auto x = sine (1000.0, 0.0005, 0.9, rate);       // half a millisecond of a loud note
        run (*fx, x);
        return fx->meterValue();
    };
    const float fast = grabbedAfter (7.0f), slow = grabbedAfter (1.0f);
    check (fast < slow - 3.0f, "comp: attack 7 grabs a loud note sooner than attack 1 (after 0.5 ms: " + num (fast) + " dB against " + num (slow) + " dB)");
    fx->setParam ("attack", 3.0f);

    // Release 7 lets go much sooner than release 1.
    const auto heldAfter = [&] (float release)
    {
        fx->setParam ("release", release);
        fx->reset();
        run (*fx, sine (196.0, 0.5, 0.9, rate));
        run (*fx, std::vector<float> ((size_t) (0.15 * rate), 0.0f));
        return fx->meterValue();
    };
    const float quick = heldAfter (7.0f), long_ = heldAfter (1.0f);
    check (quick > long_ + 3.0f, "comp: release 7 lets go sooner than release 1 (150 ms after: " + num (quick) + " dB against " + num (long_) + " dB)");
}

void eqChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.3 * rate);

    const auto gainAt = [&] (Effect& fx, double hz)
    {
        fx.reset();
        const auto x = sine (hz, 0.6, 0.1, rate);
        return 20.0 * std::log10 (rms (run (fx, x), from) / rms (x, from));
    };

    auto fx = makeEffect ("eq");
    fx->prepare (rate, 64);

    double worst = 0.0;
    for (double hz : { 60.0, 150.0, 500.0, 1000.0, 3000.0, 8000.0 })
        worst = std::max (worst, std::abs (gainAt (*fx, hz)));
    check (worst < 0.05, "eq: all sliders at 0 dB leaves the guitar unchanged (within " + num (worst, 3) + " dB)");

    fx->setParam ("b100", -15.0f);
    const double low = gainAt (*fx, 100.0), mid = gainAt (*fx, 1000.0);
    check (low < -13.0 && std::abs (mid) < 0.5, "eq: 100 Hz down 15 dB cuts the lows (" + num (low) + " dB at 100 Hz, " + num (mid, 2) + " dB at 1 kHz)");
    fx->setParam ("b100", 0.0f);

    fx->setParam ("b6k4", 15.0f);
    const double top = gainAt (*fx, 6400.0);
    check (top > 13.0 && top < 16.0, "eq: 6.4 kHz up 15 dB lifts the top (" + num (top) + " dB)");
    fx->setParam ("b6k4", 0.0f);

    fx->setParam ("level", -6.0f);
    const double lv = gainAt (*fx, 1000.0);
    check (std::abs (lv + 6.0) < 0.2, "eq: Level -6 dB turns it down 6 dB (" + num (lv, 2) + " dB)");
}

namespace
{
    /** Where the loudest moment is between two times (seconds), and how loud. */
    std::pair<double, float> loudestBetween (const std::vector<float>& y, double from, double to, double rate)
    {
        size_t at = (size_t) (from * rate);
        float top = 0.0f;
        for (size_t i = (size_t) (from * rate); i < std::min (y.size(), (size_t) (to * rate)); ++i)
            if (std::abs (y[i]) > top) { top = std::abs (y[i]); at = i; }
        return { (double) at / rate, top };
    }

    std::vector<float> pluck (double rate, double seconds)
    {
        std::vector<float> x ((size_t) (seconds * rate), 0.0f);
        for (size_t i = 0; i < (size_t) (0.002 * rate); ++i)
            x[i] = (float) (0.3 * std::sin (twoPi * 1000.0 * (double) i / rate));
        return x;
    }
}

void delayChecks (const std::string& id, const Check& check)
{
    constexpr double rate = 96000.0;
    auto fx = makeEffect (id);
    fx->prepare (rate, 64);
    fx->setParam ("mix", 100.0f);
    if (fx->paramIndex ("wow") >= 0) { fx->setParam ("wow", 0.0f); fx->setParam ("flutter", 0.0f); }
    if (fx->paramIndex ("mod") >= 0) fx->setParam ("mod", 0.0f);
    if (fx->paramIndex ("follow") >= 0) fx->setParam ("follow", 0.0f);
    fx->setParam ("time", 250.0f);
    fx->setParam ("feedback", 40.0f);
    fx->reset();

    const auto y = run (*fx, pluck (rate, 1.0));
    const auto first = loudestBetween (y, 0.1, 0.4, rate);
    const auto second = loudestBetween (y, 0.4, 0.65, rate);
    check (std::abs (first.first - 0.250) < 0.004 && first.second > 0.05f,
           id + ": with Time at 250 ms the echo comes back after " + num (first.first * 1000.0, 1) + " ms");
    check (std::abs (second.first - 0.500) < 0.008 && second.second < first.second && second.second > first.second * 0.15f,
           id + ": the second repeat comes 250 ms later and quieter (" + num (gainToDb (second.second / first.second)) + " dB)");

    if (fx->paramIndex ("follow") >= 0)
    {
        fx->setParam ("follow", 1.0f);
        fx->setParam ("division", 0.0f);     // 1/4
        fx->setTempo (120.0);
        fx->reset();
        const auto z = run (*fx, pluck (rate, 0.8));
        const auto e = loudestBetween (z, 0.1, 0.7, rate);
        check (std::abs (e.first - 0.500) < 0.006, id + ": following a 120 bpm tempo, a 1/4 note echo comes back after " + num (e.first * 1000.0, 1) + " ms (500)");

        fx->setParam ("division", 1.0f);     // dotted 1/8
        fx->reset();
        const auto d = run (*fx, pluck (rate, 0.8));
        const auto e2 = loudestBetween (d, 0.1, 0.7, rate);
        check (std::abs (e2.first - 0.375) < 0.006, id + ": a dotted 1/8 at 120 bpm comes back after " + num (e2.first * 1000.0, 1) + " ms (375)");

        fx->setTempo (0.0);
        fx->setParam ("division", 0.0f);
        fx->reset();
        const auto u = run (*fx, pluck (rate, 0.8));
        const auto e3 = loudestBetween (u, 0.1, 0.7, rate);
        check (std::abs (e3.first - 0.250) < 0.006, id + ": with no tempo known yet it uses its own Time (" + num (e3.first * 1000.0, 1) + " ms)");
    }

    // Repeats at the top setting die away on their own rather than running away.
    fx->setParam ("feedback", 95.0f);
    if (fx->paramIndex ("follow") >= 0) fx->setParam ("follow", 0.0f);
    fx->reset();
    auto loud = sine (220.0, 0.5, 0.9, rate);
    loud.resize ((size_t) (8.0 * rate), 0.0f);
    const auto r = run (*fx, loud);
    check (allFinite (r) && peak (r) < 4.0f, id + ": Repeats at full with a loud note stays under control (peak " + num (gainToDb (peak (r))) + " dB)");

    // The throw: clean while it waits, catches while the switch is held, and what it caught
    // rings out after the switch is let go while nothing new goes in.
    if (fx->paramIndex ("throw") >= 0)
    {
        fx->setParam ("feedback", 50.0f);
        fx->setParam ("time", 250.0f);
        fx->setParam ("throw", 1.0f);
        fx->reset();
        const auto word = pluck (rate, 1.0);
        const auto clean = run (*fx, word);
        float changed = 0.0f;
        for (size_t i = 0; i < word.size(); ++i) changed = std::max (changed, std::abs (clean[i] - word[i]));
        check (changed < 1.0e-6f, id + ": throw: while it waits for the switch the sound is clean, with no echo at all");

        fx->reset();
        fx->setParam ("throw", 2.0f);                         // the switch goes down on the first word
        auto y = run (*fx, pluck (rate, 0.06));
        fx->setParam ("throw", 1.0f);                         // and is let go
        const auto quiet = run (*fx, std::vector<float> ((size_t) (0.56 * rate), 0.0f));
        const auto later = run (*fx, pluck (rate, 0.6));      // a second word at 0.62 s, switch up
        y.insert (y.end(), quiet.begin(), quiet.end());
        y.insert (y.end(), later.begin(), later.end());

        const auto caught = loudestBetween (y, 0.2, 0.3, rate);
        const auto rings = loudestBetween (y, 0.7, 0.8, rate);
        const auto stray = loudestBetween (y, 0.84, 0.96, rate);     // the second word's echo would land at 0.87 s
        check (std::abs (caught.first - 0.250) < 0.004 && caught.second > 0.05f,
               id + ": throw: a word sung while the switch is held comes back as an echo (" + num (caught.first * 1000.0, 1) + " ms later)");
        check (std::abs (rings.first - 0.750) < 0.006 && rings.second > 0.01f,
               id + ": throw: after the switch is let go the repeats ring out on their own (third repeat " + num (gainToDb (rings.second)) + " dB)");
        check (stray.second < 0.003f,
               id + ": throw: a word sung after the switch is let go is not caught (" + num (gainToDb (std::max (stray.second, 1.0e-9f))) + " dB where its echo would be)");

        fx->setParam ("throw", 0.0f);
    }
}

void springChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    auto fx = makeEffect ("spring");
    fx->prepare (rate, 64);
    fx->setParam ("reverb", 10.0f);
    fx->reset();
    const auto y = run (*fx, pluck (rate, 6.0));
    const double early = rms (std::vector<float> (y.begin() + (long) (0.1 * rate), y.begin() + (long) (0.6 * rate)));
    const double late = rms (std::vector<float> (y.begin() + (long) (4.5 * rate), y.begin() + (long) (5.5 * rate)));
    check (early > 1.0e-3 && late < early * 0.05, "spring: a pluck rings on in the springs, then dies away (" + num (gainToDb ((float) early)) + " dB early, "
                                                  + num (gainToDb ((float) std::max (late, 1.0e-9))) + " dB after 4.5 s)");

    fx->setParam ("decay", 10.0f);
    fx->reset();
    const auto longer = run (*fx, pluck (rate, 3.0));
    const double lateLong = rms (std::vector<float> (longer.begin() + (long) (2.0 * rate), longer.end()));
    fx->setParam ("decay", 0.0f);
    fx->reset();
    const auto shorter = run (*fx, pluck (rate, 3.0));
    const double lateShort = rms (std::vector<float> (shorter.begin() + (long) (2.0 * rate), shorter.end()));
    check (lateLong > lateShort * 4.0, "spring: Decay at 10 rings much longer than at 0 (" + num (gainToDb ((float) (lateLong / std::max (lateShort, 1.0e-12)))) + " dB more after 2 s)");

    fx->setParam ("reverb", 0.0f);
    fx->reset();
    const auto x = sine (196.0, 0.6, 0.1, rate);
    const auto dry = run (*fx, x);
    double diff = 0.0;
    for (size_t i = 0; i < x.size(); ++i) diff = std::max (diff, (double) std::abs (dry[i] - x[i]));
    check (diff < 1.0e-6, "spring: Reverb at 0 leaves the guitar as it was");
}

void tremoloChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    auto fx = makeEffect ("tremolo");
    fx->prepare (rate, 64);
    fx->setParam ("speed", 4.0f);
    fx->setParam ("intensity", 50.0f);
    fx->reset();
    const auto y = run (*fx, sine (440.0, 2.0, 0.1, rate));

    // Level in 5 ms windows: the quietest should be about half the loudest, and it should
    // pulse 4 times a second.
    std::vector<double> env;
    const size_t w = (size_t) (0.005 * rate);
    for (size_t i = (size_t) (0.5 * rate); i + w <= y.size(); i += w)
        env.push_back (rms (std::vector<float> (y.begin() + (long) i, y.begin() + (long) (i + w))));
    const double top = *std::max_element (env.begin(), env.end()), bottom = *std::min_element (env.begin(), env.end());
    // Count the times the level falls through the middle.
    int dips = 0;
    const double middle = (top + bottom) * 0.5;
    for (size_t k = 1; k < env.size(); ++k)
        if (env[k - 1] >= middle && env[k] < middle)
            ++dips;
    check (bottom / top > 0.4 && bottom / top < 0.6 && dips >= 5 && dips <= 7,
           "tremolo: at 50% the level dips to " + num (bottom / top * 100.0, 0) + "% and pulses " + std::to_string (dips) + " times in 1.5 s at 4 Hz");
}

void vibratoCircuitChecks (const Check& check);       // vibrato/VibratoChecks.cpp

void modulationChecks (const std::string& id, const Check& check)
{
    constexpr double rate = 96000.0;
    auto fx = makeEffect (id);
    fx->prepare (rate, 64);
    const auto x = sine (330.0, 1.0, 0.1, rate);

    if (id == "chorus")
    {
        fx->setParam ("mix", 0.0f);
        fx->reset();
        const auto y = run (*fx, x);
        double diff = 0.0;
        for (size_t i = 0; i < x.size(); ++i) diff = std::max (diff, (double) std::abs (y[i] - x[i]));
        check (diff < 1.0e-6, "chorus: Mix at 0 leaves the guitar as it was");
    }
    else
    {
        fx->setParam ("depth", 0.0f);
        fx->reset();
        const auto y = run (*fx, x);
        const int lag = fx->latencySamples();
        double diff = 0.0;
        for (size_t i = (size_t) (0.3 * rate); i < x.size(); ++i) diff = std::max (diff, (double) std::abs (y[i] - x[i - (size_t) lag]));
        check (diff < 1.0e-3, "vibrato: at depth 0 it is the guitar itself, " + std::to_string (lag) + " samples late (as it says)");
    }

    // With depth up, the sound really moves: compare against the plain copy.
    fx->setParam (id == "chorus" ? "mix" : "depth", 100.0f);
    if (id == "chorus") fx->setParam ("depth", 100.0f);
    fx->reset();
    const auto moved = run (*fx, x);
    const int lag = fx->latencySamples();
    double diff = 0.0;
    for (size_t i = (size_t) (0.3 * rate); i < x.size(); ++i) diff = std::max (diff, (double) std::abs (moved[i] - x[i - (size_t) lag]));
    check (diff > 0.01, id + ": with depth up the sound moves (differs by up to " + num (diff, 3) + ")");

    if (id != "vibrato")
        return;

    // Rise Time (30 Dec 2026): at 0, a press is the vibrato of every build before, to the last sample; set, the depth grows
    // in from nothing after a press and, once grown, the sound is again exactly the vibrato without it.
    {
        const auto tone = sine (330.0, 2.0, 0.5, rate);
        const auto runPressed = [&] (float rise, bool press)
        {
            auto v = makeEffect ("vibrato");
            v->prepare (rate, 64);
            v->setParam ("depth", 100.0f);
            v->setParam ("rise", rise);
            v->reset();
            std::vector<float> y (tone.size());
            for (size_t at = 0; at < tone.size(); at += 64)
            {
                if (press && at == 64 * 100)
                    v->switchedOn();
                const int n = (int) std::min<size_t> (64, tone.size() - at);
                std::copy (tone.begin() + (long) at, tone.begin() + (long) at + n, y.begin() + (long) at);
                float* c = y.data() + at;
                v->process (&c, 1, n);
            }
            return y;
        };
        const auto plain = runPressed (0.0f, false), pressed0 = runPressed (0.0f, true);
        check (plain == pressed0, "vibrato: Rise Time 0, a press changes no sample (the vibrato of every build before)");

        const auto rising = runPressed (0.5f, true);
        const size_t press = 64 * 100, half = (size_t) (0.5 * rate);
        const int lag = fx->latencySamples();      // the same effect, prepared at the same rate above
        double early = 0.0, full = 0.0, after = 0.0;
        for (size_t i = press; i < press + (size_t) (0.02 * rate); ++i) early = std::max (early, (double) std::abs (rising[i] - tone[i - (size_t) lag]));
        for (size_t i = press; i < press + (size_t) (0.02 * rate); ++i) full = std::max (full, (double) std::abs (plain[i] - tone[i - (size_t) lag]));
        for (size_t i = press + half + 64; i < tone.size(); ++i) after = std::max (after, (double) std::abs (rising[i] - plain[i]));
        check (early < full * 0.25, "vibrato: Rise Time 0.5 s, just after a press the pitch hardly moves (" + num (early, 4) + " against " + num (full, 4) + " at full depth)");
        check (after == 0.0, "vibrato: Rise Time 0.5 s, once grown in it is the very vibrato without it");
    }

    vibratoCircuitChecks (check);
}

void whammyChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.4 * rate);
    auto fx = makeEffect ("whammy");
    fx->prepare (rate, 64);
    const auto modeCount = (int) fx->params()[(size_t) fx->paramIndex ("mode")].choices.size();
    check (modeCount == 21, "whammy: has its 21 modes (10 whammy, 9 harmony, 2 detune)");

    // Heel down in a Whammy mode: the guitar itself, to the sample.
    {
        const auto x = sine (196.0, 0.6, 0.1, rate);
        fx->reset();
        const auto y = run (*fx, x);
        double diff = 0.0;
        for (size_t i = 0; i < x.size(); ++i) diff = std::max (diff, (double) std::abs (y[i] - x[i]));
        check (diff < 1.0e-6, "whammy: with the pedal at the heel the guitar passes untouched and undelayed");
    }

    // Toe down: the note lands on the interval the mode names, and stays a clean note.
    // A guitar-like note (a fundamental and a few harmonics), low E to the 12th fret.
    const auto note = [&] (double hz)
    {
        std::vector<float> x ((size_t) (1.0 * rate));
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = twoPi * hz * (double) i / rate;
            x[i] = (float) (0.1 * (std::sin (t) + 0.5 * std::sin (2.0 * t + 0.4) + 0.3 * std::sin (3.0 * t + 1.1) + 0.15 * std::sin (5.0 * t)));
        }
        return x;
    };

    struct Case { int mode; double semis; const char* name; };
    for (const auto& c : { Case { 0, 12.0, "1 octave up" }, Case { 1, 24.0, "2 octaves up" }, Case { 2, 7.0, "5th up" },
                           Case { 5, -5.0, "4th down" }, Case { 7, -12.0, "1 octave down" }, Case { 8, -24.0, "2 octaves down" } })
    {
        double worstLevel = 1.0e9, worstStray = 0.0;

        for (double hz : { 82.41, 196.0, 329.63, 659.26 })
        {
            const auto x = note (hz);
            fx->setParam ("mode", (float) c.mode);
            fx->setParam ("pedal", 100.0f);
            fx->reset();
            const auto y = run (*fx, x);
            const double want = hz * std::pow (2.0, c.semis / 12.0);

            // The four partials at their new pitches should hold nearly all the sound.
            double tones = 0.0;
            for (double k : { 1.0, 2.0, 3.0, 5.0 })
                tones += 0.5 * std::pow (strength (y, from, want * k, rate), 2.0);
            const double total = std::pow (rms (y, from), 2.0);
            worstLevel = std::min (worstLevel, strength (y, from, want, rate) / 0.1);
            worstStray = std::max (worstStray, std::max (0.0, total - tones) / std::max (total, 1.0e-12));
        }

        check (worstLevel > 0.8 && worstLevel < 1.2 && worstStray < 0.05,
               std::string ("whammy: ") + c.name + " puts notes from low E to high E on pitch (level " + num (worstLevel * 100.0, 0)
               + "% at worst, stray sound " + num (worstStray * 100.0, 1) + "% at worst)");
    }

    // Halfway down the pedal in the octave-up mode is half the interval (6 semitones).
    {
        fx->setParam ("mode", 0.0f);
        fx->setParam ("pedal", 50.0f);
        fx->reset();
        const auto y = run (*fx, sine (220.0, 1.0, 0.1, rate));
        const double got = strength (y, from, 220.0 * std::pow (2.0, 0.5), rate);
        check (got > 0.08, "whammy: the pedal halfway gives half the bend (" + num (got * 1000.0, 0) + "% of the note at 6 semitones up)");
    }

    // Harmony: the dry guitar and the added voice together.
    {
        fx->setParam ("mode", 10.0f);       // octave down (heel) to octave up (toe)
        fx->setParam ("pedal", 0.0f);
        fx->reset();
        auto y = run (*fx, sine (220.0, 1.0, 0.1, rate));
        const double dryHeel = strength (y, from, 220.0, rate), voiceHeel = strength (y, from, 110.0, rate);
        fx->setParam ("pedal", 100.0f);
        fx->reset();
        y = run (*fx, sine (220.0, 1.0, 0.1, rate));
        const double voiceToe = strength (y, from, 440.0, rate);
        check (dryHeel > 0.06 && voiceHeel > 0.05 && voiceToe > 0.05,
               "whammy: harmony mode plays the guitar with a voice an octave below at the heel and an octave above at the toe");
    }

    // Detune: nothing added at the heel, a slightly sharp copy at the toe.
    {
        const auto x = sine (220.0, 1.0, 0.1, rate);
        fx->setParam ("mode", 20.0f);
        fx->setParam ("pedal", 0.0f);
        fx->reset();
        auto y = run (*fx, x);
        double diff = 0.0;
        for (size_t i = 0; i < x.size(); ++i) diff = std::max (diff, (double) std::abs (y[i] - x[i]));
        fx->setParam ("pedal", 100.0f);
        fx->reset();
        y = run (*fx, x);
        double moved = 0.0;
        for (size_t i = from; i < x.size(); ++i) moved = std::max (moved, (double) std::abs (y[i] - x[i]));
        check (diff < 1.0e-6 && moved > 0.01, "whammy: detune adds nothing at the heel and a thickening copy at the toe");
    }

    // Bend time: a jump of the pedal takes that long to arrive, then lands exactly.
    {
        fx->setParam ("mode", 0.0f);
        fx->setParam ("pedal", 0.0f);
        fx->setParam ("glide", 500.0f);
        fx->reset();
        auto x = sine (220.0, 1.5, 0.1, rate);
        const size_t jumpAt = (size_t) (0.2 * rate);
        for (size_t i = 0; i < x.size(); i += 64)
        {
            if (i >= jumpAt) fx->setParam ("pedal", 100.0f);
            float* p = x.data() + i;
            fx->process (&p, 1, (int) std::min<size_t> (64, x.size() - i));
        }
        const std::vector<float> early (x.begin() + (long) (0.3 * rate), x.begin() + (long) (0.5 * rate));
        const std::vector<float> late (x.begin() + (long) (1.0 * rate), x.end());
        check (strength (early, 0, 440.0, rate) < 0.02 && strength (late, 0, 440.0, rate) > 0.08,
               "whammy: with Bend time at half a second the bend is still on its way after 0.2 s and has arrived after 0.8 s");
        fx->setParam ("glide", 60.0f);
    }
}

void ampVibratoChecks (const Check& check);     // amp/AmpVibratoChecks.cpp
void ampReverbChecks (const Check& check);      // amp/AmpReverbChecks.cpp

void ampChecks (const Check& check)
{
    ampVibratoChecks (check);
    ampReverbChecks (check);

    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.4 * rate);

    // A new amp starts with the default model (the self-test sets one up before these run).
    {
        auto fx = makeEffect ("amp");
        check (fx->status().rfind ("playing", 0) == 0, "amp: a new amp starts with a model (" + fx->status() + ")");
    }

    // A real model changes the sound (it is not a straight wire) and keeps it in proportion.
    {
        auto fx = makeEffect ("amp");
        fx->prepare (rate, 64);
        const auto x = sine (196.0, 0.8, 0.1, rate);
        const auto y = run (*fx, x);
        double h = 0.0;
        for (int k = 2; k <= 6; ++k) h += std::pow (strength (y, from, 196.0 * k, rate), 2.0);
        const double f = strength (y, from, 196.0, rate);
        const auto gainDb = 20.0 * std::log10 (rms (y, from) / rms (x, from));
        check (allFinite (y) && f > 1.0e-4 && std::abs (gainDb) < 40.0,
               "amp: a guitar note comes out shaped by the model (" + num (gainDb) + " dB, harmonics " + num (100.0 * std::sqrt (h) / std::max (f, 1.0e-9)) + "%)");
    }

    // The tone knobs (30 Dec 2026, Tom: the amp's own Bass, Middle, Treble and Presence, between the amp and its cab): each moves
    // its own part of the sound the way it says, and all four at 5, or put back to 5, is the capture as it is, to the last sample.
    {
        auto band = [&] (const char* id, float to, double hz)
        {
            auto plain = makeEffect ("amp"), turned = makeEffect ("amp");
            plain->prepare (rate, 64); turned->prepare (rate, 64);
            turned->setParam (id, to);
            const auto x = sine (hz, 0.6, 0.02, rate);
            const auto a = run (*plain, x), b = run (*turned, x);
            return 20.0 * std::log10 (strength (b, from, hz, rate) / std::max (strength (a, from, hz, rate), 1.0e-12));
        };
        const double bassUp = band ("bass", 10.0f, 60.0), bassAtTreble = band ("bass", 10.0f, 5000.0);
        const double midDown = band ("middle", 0.0f, 650.0), trebleDown = band ("treble", 0.0f, 6000.0), presUp = band ("presence", 10.0f, 9000.0);

        auto plain = makeEffect ("amp"), back = makeEffect ("amp");
        plain->prepare (rate, 64); back->prepare (rate, 64);
        for (const char* id : { "bass", "middle", "treble", "presence" }) back->setParam (id, 9.0f);
        const auto x = sine (196.0, 0.5, 1.2, rate);
        std::vector<float> a (x), b (x);
        const int half = (int) (0.3 * rate);
        auto runPart = [] (fx::Effect& e, std::vector<float>& v, int at, int count)
        {
            for (int i = at; i < at + count; i += 64) { float* c[1] = { v.data() + i }; e.process (c, 1, std::min (64, at + count - i)); }
        };
        runPart (*plain, a, 0, half); runPart (*back, b, 0, half);
        for (const char* id : { "bass", "middle", "treble", "presence" }) back->setParam (id, 5.0f);
        runPart (*plain, a, half, (int) x.size() - half); runPart (*back, b, half, (int) x.size() - half);
        double worst = 0.0;
        for (size_t i = (size_t) (0.8 * rate); i < x.size(); ++i) worst = std::max (worst, (double) std::abs (a[i] - b[i]));
        check (bassUp > 8.0 && std::abs (bassAtTreble) < 1.0 && midDown < -6.0 && trebleDown < -8.0 && presUp > 4.0 && worst == 0.0,
               "amp: the tone knobs do what they say (Bass 10 at 60 Hz " + num (bassUp) + " dB, at 5 kHz " + num (bassAtTreble) + " dB; Middle 0 at 650 Hz "
               + num (midDown) + " dB; Treble 0 at 6 kHz " + num (trebleDown) + " dB; Presence 10 at 9 kHz " + num (presUp)
               + " dB) and put back to 5 the capture is as it was, to the last sample (off by " + num (worst, 9) + ")");
    }

    // The bass head's own tone controls (1 Jan 2027, Tom: the EQ built into the SVT): each gives the manual's figure at its
    // named frequency (Bass 12 dB either way at 40 Hz; Midrange 10 up and 20 down at the Frequency switch's place; Treble 15
    // up and 20 down at 4 kHz; Ultra Hi 9 dB up at 8 kHz; Ultra Lo 2 dB up at 40 Hz and 10 down at 500 Hz), leaves what it
    // should not touch alone, and all of them flat, or put back, is the capture as it is, to the last sample.
    {
        using Sets = std::vector<std::pair<const char*, float>>;
        auto band = [&] (const Sets& sets, double hz)
        {
            auto plain = makeEffect ("amp"), turned = makeEffect ("amp");
            plain->prepare (rate, 64); turned->prepare (rate, 64);
            for (const auto& [id, to] : sets) turned->setParam (id, to);
            const auto x = sine (hz, 0.6, 0.02, rate);
            const auto a = run (*plain, x), b = run (*turned, x);
            return 20.0 * std::log10 (strength (b, from, hz, rate) / std::max (strength (a, from, hz, rate), 1.0e-12));
        };
        const double bassUp = band ({ { "hbass", 10.0f } }, 40.0), bassDown = band ({ { "hbass", 0.0f } }, 40.0),
                     bassAt4k = band ({ { "hbass", 10.0f } }, 4000.0),
                     midUp = band ({ { "hmid", 10.0f }, { "hfreq", 0.0f } }, 220.0), midDown = band ({ { "hmid", 0.0f }, { "hfreq", 4.0f } }, 3000.0),
                     mid800 = band ({ { "hmid", 0.0f } }, 800.0), midElsewhere = band ({ { "hmid", 0.0f }, { "hfreq", 4.0f } }, 220.0),
                     trebleUp = band ({ { "htreble", 10.0f } }, 4000.0), trebleDown = band ({ { "htreble", 0.0f } }, 4000.0),
                     trebleAt100 = band ({ { "htreble", 0.0f } }, 100.0),
                     hiUp = band ({ { "ultrahi", 1.0f } }, 8000.0), loUp = band ({ { "ultralo", 1.0f } }, 40.0), loDip = band ({ { "ultralo", 1.0f } }, 500.0);
        auto near = [] (double got, double want) { return std::abs (got - want) < 0.75; };

        // Moved, then put back flat mid-note (the Frequency switch left on another place): the capture as it is.
        auto plain = makeEffect ("amp"), back = makeEffect ("amp");
        plain->prepare (rate, 64); back->prepare (rate, 64);
        for (const char* id : { "hbass", "hmid", "htreble" }) back->setParam (id, 8.0f);
        back->setParam ("hfreq", 4.0f); back->setParam ("ultrahi", 1.0f); back->setParam ("ultralo", 1.0f);
        const auto x = sine (110.0, 0.5, 1.2, rate);
        std::vector<float> a (x), b (x);
        const int half = (int) (0.3 * rate);
        auto runPart = [] (fx::Effect& e, std::vector<float>& v, int at, int count)
        {
            for (int i = at; i < at + count; i += 64) { float* c[1] = { v.data() + i }; e.process (c, 1, std::min (64, at + count - i)); }
        };
        runPart (*plain, a, 0, half); runPart (*back, b, 0, half);
        float movedApart = 0.0f;
        for (int i = half / 2; i < half; ++i) movedApart = std::max (movedApart, std::abs (a[(size_t) i] - b[(size_t) i]));
        for (const char* id : { "hbass", "hmid", "htreble" }) back->setParam (id, 5.0f);
        back->setParam ("ultrahi", 0.0f); back->setParam ("ultralo", 0.0f);
        runPart (*plain, a, half, (int) x.size() - half); runPart (*back, b, half, (int) x.size() - half);
        double worst = 0.0;
        for (size_t i = (size_t) (0.8 * rate); i < x.size(); ++i) worst = std::max (worst, (double) std::abs (a[i] - b[i]));

        check (near (bassUp, 12.0) && near (bassDown, -12.0) && std::abs (bassAt4k) < 0.5 && near (midUp, 10.0) && near (midDown, -20.0)
                 && near (mid800, -20.0) && std::abs (midElsewhere) < 3.0 && near (trebleUp, 15.0) && near (trebleDown, -20.0)
                 && std::abs (trebleAt100) < 0.5 && near (hiUp, 9.0) && near (loUp, 2.0) && near (loDip, -10.0),
               "amp: the bass head's tone controls give the manual's figures (Bass " + num (bassUp) + " / " + num (bassDown) + " dB at 40 Hz, "
               + num (bassAt4k) + " at 4 kHz; Midrange " + num (midUp) + " at 220 Hz, " + num (midDown) + " at 3 kHz, " + num (mid800)
               + " at 800 Hz where it starts, " + num (midElsewhere) + " at 220 Hz set to 3 kHz; Treble " + num (trebleUp) + " / " + num (trebleDown)
               + " at 4 kHz, " + num (trebleAt100) + " at 100 Hz; Ultra Hi " + num (hiUp) + " at 8 kHz; Ultra Lo " + num (loUp) + " at 40 Hz, "
               + num (loDip) + " at 500 Hz)");
        check (movedApart > 1.0e-4f && worst == 0.0,
               "amp: the bass head's tone controls put back flat are the capture as it was, to the last sample (off by " + num (worst, 9) + ")");
    }

    // The model is handed a whole block in one piece (10 Dec 2026, for the W1's headroom). However the sound is cut
    // up on its way in, the same sound must come out.
    {
        auto whole = makeEffect ("amp"), small = makeEffect ("amp");
        whole->prepare (rate, 128);
        small->prepare (rate, 128);
        auto a = sine (196.0, 0.5, 0.1, rate), b = a;
        float worst = 0.0f;

        for (size_t i = 0; i + 128 <= a.size(); i += 128)
        {
            float* ca[1] { a.data() + i };
            whole->process (ca, 1, 128);

            for (size_t k = 0; k < 128; k += 16)
            {
                float* cb[1] { b.data() + i + k };
                small->process (cb, 1, 16);
            }

            for (size_t k = 0; k < 128; ++k)
                worst = std::max (worst, std::abs (a[i + k] - b[i + k]));
        }

        check (allFinite (a) && worst < 1.0e-6f,
               "amp: the model given a whole block at once sounds the same as given it in sixteens (largest difference " + num (worst) + ")");
    }

    // Two changes of model close together (the amp switch pressed twice, 17 Dec 2026): the second old model found
    // the bin still full and went on running unheard beside the new one. Once a fade is over only one model runs.
    {
        auto fx = makeEffect ("amp");
        fx->prepare (rate, 64);
        const auto name = fx->getText ("model");
        auto x = sine (196.0, 1.0, 0.1, rate);
        size_t at = 0;
        const auto play = [&] (double seconds)
        {
            for (const size_t end = std::min (x.size(), at + (size_t) (seconds * rate)); at + 64 <= end; at += 64)
            {
                float* c[1] { x.data() + at };
                fx->process (c, 1, 64);
            }
        };

        play (0.05);
        fx->setText ("model", name);
        play (0.002);                       // the first change is taken and is fading across
        fx->setText ("model", name);        // the second comes while the bin is still empty
        play (0.3);
        auto* amp = dynamic_cast<NamAmp*> (fx.get());
        const bool stuck = amp != nullptr && amp->runningTwoModels();
        fx->setText ("model", name);        // and a later change is still taken
        play (0.005);
        const bool taken = amp != nullptr && amp->runningTwoModels();
        play (0.3);
        check (amp != nullptr && ! stuck && taken && ! amp->runningTwoModels() && allFinite (x),
               "amp: after two changes of model close together only one model is left running, and the next change is still taken");
    }

    // The model's curve worked out four at a time (10 Dec 2026, Tom's go-ahead for more headroom with no change of
    // sound). It must be the true curve to the last digits a float holds, and an amp with it must sound the same
    // as one with the C library's tanh.
    {
        double worst = 0.0, worstSmall = 0.0;
        std::vector<float> row;

        for (double x = -12.0; x <= 12.0; x += 1.0e-4)
            row.push_back ((float) x);
        for (double x = 1.0e-10; x < 1.0e-2; x *= 1.01)
            row.push_back ((float) x);

        auto bent = row;
        quicktanh::many (bent.data(), (long) bent.size());
        bool oneAndMany = true;

        for (size_t i = 0; i < row.size(); ++i)
        {
            const double truth = std::tanh ((double) row[i]);
            worst = std::max (worst, std::abs ((double) bent[i] - truth));
            if (std::abs (truth) > 0.0)
                worstSmall = std::max (worstSmall, std::abs ((double) bent[i] - truth) / std::abs (truth));
            oneAndMany = oneAndMany && bent[i] == quicktanh::one (row[i]);
        }

        float ends[7] { 0.0f, 50.0f, -50.0f, 1.0e30f, -1.0e30f, 1.0e-30f, -1.0e-30f };
        quicktanh::many (ends, 7);
        check (worst < 4.0e-7 && worstSmall < 1.0e-6 && oneAndMany
                 && ends[0] == 0.0f && ends[1] == 1.0f && ends[2] == -1.0f && ends[3] == 1.0f && ends[4] == -1.0f
                 && ends[5] > 0.0f && ends[6] < 0.0f,
               "amp: the model's curve worked out four at a time is the true curve (furthest out " + num (worst)
                 + ", in proportion " + num (worstSmall) + ")");

        NamAmp::setQuickCurve (false);
        auto old = makeEffect ("amp");
        NamAmp::setQuickCurve (true);
        auto now = makeEffect ("amp");
        old->prepare (rate, 128);
        now->prepare (rate, 128);

        // A chord played hard and then left to ring down to nothing: loud and quiet both.
        std::vector<float> x ((size_t) (1.5 * rate));
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / rate, twoPi = 6.283185307179586;
            x[i] = (float) (std::exp (-4.0 * t) * 0.3 * (std::sin (twoPi * 82.41 * t) + std::sin (twoPi * 123.47 * t) + std::sin (twoPi * 196.0 * t)));
        }

        const auto a = run (*old, x), b = run (*now, x);
        double diff = 0.0, level = 0.0;
        float apart = 0.0f;
        for (size_t i = 0; i < a.size(); ++i)
        {
            diff += (double) (a[i] - b[i]) * (a[i] - b[i]);
            level += (double) a[i] * a[i];
            apart = std::max (apart, std::abs (a[i] - b[i]));
        }
        const double underDb = 10.0 * std::log10 (std::max (diff, 1.0e-30) / std::max (level, 1.0e-30));
        check (allFinite (b) && level > 0.0 && underDb < -100.0 && apart < 1.0e-5f,
               "amp: with the quick curve the amp sounds as it did with the C library's (the difference is " + num (-underDb)
                 + " dB under the sound, never more than " + num (apart) + ")");
    }

    // Changing model while playing fades across without a click.
    {
        auto fx = makeEffect ("amp");
        fx->prepare (rate, 64);
        const auto x = sine (196.0, 1.2, 0.1, rate);
        auto steady = run (*fx, x);
        const float steadyStep = biggestStep (steady, from, steady.size());

        auto y = x;
        for (size_t i = 0; i < y.size(); i += 64)
        {
            if (i == (size_t) (0.6 * rate))
                fx->setText ("model", "Dream 65 - Clean");
            float* c[1] { y.data() + i };
            fx->process (c, 1, (int) std::min<size_t> (64, y.size() - i));
        }
        const float step = biggestStep (y, from, y.size());
        check (allFinite (y) && step < std::max (steadyStep, 0.01f) * 2.5f && fx->status().find ("Clean") != std::string::npos,
               "amp: changing model while playing fades across without a click (biggest step " + num (step, 4) + ", steady " + num (steadyStep, 4) + ")");
    }

    // A model's own cab (29 Dec 2026, Tom's high gain Marshall: a capture of an amp head needs a cab after it, one with its
    // cab built in must not get a second, and the amp switch must bring the cab with the model). Lines in Cabs.txt beside
    // the models: a model with none is the model as before, sample for sample; a cab of one point at 1 is the same again;
    // the level and the points do what they say; a cab that can't be read is reported and the model plays without one.
    {
        namespace fs = std::filesystem;
        const auto name = makeEffect ("amp")->getText ("model");
        fs::path source (name);
        if (! source.is_absolute())
            source = fs::path (NamAmp::modelFolder()) / (name + ".nam");
        const auto dir = fs::temp_directory_path() / ("gigrig-cab-check-" + std::to_string (std::random_device{}()));
        std::error_code ec;
        fs::create_directories (dir, ec);
        const std::string models[] { "Plain", "Wire", "Quiet", "Late", "Lost", "Capitals", "Trims", "Zero" };
        for (const auto& m : models)
            fs::copy_file (source, dir / (m + ".nam"), fs::copy_options::overwrite_existing, ec);

        const auto writeTaps = [&] (const std::string& file, std::vector<float> taps)
        {
            ir::Wav w;
            w.rate = 48000.0;
            w.channels.push_back (std::move (taps));
            std::string why;
            ir::writeWav ((dir / file).string(), w, why);
        };
        writeTaps ("One.wav", { 1.0f });
        std::vector<float> late (101, 0.0f);
        late[100] = 1.0f;
        writeTaps ("Hundred later.wav", late);
        {
            std::ofstream cabs (dir / "Cabs.txt");
            cabs << "# model = cab file | level | input\nWire = One\nQuiet = One.wav | -6.02 dB\nLate = Hundred later\nLost = Nothing here\ncapitals = One | 0\nTrims = none | -6.02 | +6.02\nZero = none | 0 dB | 0 dB\n";
        }

        const auto x = sine (196.0, 0.8, 0.1, rate);
        const auto through = [&] (const std::string& m, std::string* status = nullptr)
        {
            auto fx = makeEffect ("amp");
            fx->setText ("model", (dir / (m + ".nam")).string());
            if (status != nullptr) *status = fx->status();
            fx->prepare (rate, 64);
            return run (*fx, x);
        };
        std::string plainSays, wireSays, lostSays, capSays;
        const auto plain = through ("Plain", &plainSays), wire = through ("Wire", &wireSays), quiet = through ("Quiet"),
                   later = through ("Late"), lost = through ("Lost", &lostSays), caps = through ("Capitals", &capSays),
                   zero = through ("Zero");
        // Trims: the input 6 dB up and the level 6 dB down is the amp's own Input and Output knobs moved so.
        std::string trimSays;
        const auto trims = through ("Trims", &trimSays);
        std::vector<float> knobs;
        {
            auto fx = makeEffect ("amp");
            fx->setText ("model", (dir / "Plain.nam").string());
            fx->setParam ("input", 6.02f);
            fx->setParam ("output", -6.02f);
            fx->prepare (rate, 64);
            knobs = run (*fx, x);
        }
        float trimOff = 0.0f, zeroOff = 0.0f;
        for (size_t i = 0; i < plain.size(); ++i)
        {
            trimOff = std::max (trimOff, std::abs (trims[i] - knobs[i]));
            zeroOff = std::max (zeroOff, std::abs (zero[i] - plain[i]));
        }

        float sameWire = 0.0f, sameLost = 0.0f, quietOff = 0.0f, lateOff = 0.0f;
        const float half = std::pow (10.0f, -6.02f / 20.0f);
        for (size_t i = 0; i < plain.size(); ++i)
        {
            sameWire = std::max ({ sameWire, std::abs (wire[i] - plain[i]), std::abs (caps[i] - plain[i]) });
            sameLost = std::max (sameLost, std::abs (lost[i] - plain[i]));
            quietOff = std::max (quietOff, std::abs (quiet[i] - half * plain[i]));
            if (i >= 200)
                lateOff = std::max (lateOff, std::abs (later[i] - plain[i - 200]));     // 100 points at 48 kHz = 200 samples at 96
        }

        // The amp switch from a model with no cab to one with a cab, mid-note: the 20 ms fade carries the cab with it, no click.
        float switchStep = 0.0f, steadyStep = 0.0f;
        {
            auto fx = makeEffect ("amp");
            fx->setText ("model", (dir / "Plain.nam").string());
            fx->prepare (rate, 64);
            auto y = x;
            for (size_t i = 0; i + 64 <= y.size(); i += 64)
            {
                if (i == (size_t) (0.5 * rate))
                    fx->setText ("model", (dir / "Late.nam").string());
                float* c[1] { y.data() + i };
                fx->process (c, 1, 64);
            }
            switchStep = biggestStep (y, from, y.size());
            steadyStep = biggestStep (plain, from, plain.size());
        }
        check (switchStep < std::max (steadyStep, 0.01f) * 2.5f,
               "amp: the amp switch from a model with no cab to one with its cab fades across without a click (biggest step "
                 + num (switchStep, 4) + ", steady " + num (steadyStep, 4) + ")");

        // The tone knobs are kept per capture (30 Dec 2026, Tom: "saved per capture"): turned by hand through a chain they go
        // into "Amp tones.txt" for the capture that is playing; a capture loaded later brings its own (5 with no line); a
        // preset or song never sets them (its own bass= line is passed over); the chain's model shows the capture's own.
        {
            using fx::Chain;
            using fx::ChainModel;
            Chain c;
            ChainModel m;
            m.slots.resize (1);
            m.slots[0].type = "amp";
            m.slots[0].setText ("model", (dir / "Plain.nam").string());
            m.slots[0].setParam ("bass", 2.0f);          // what an older song might hold: never used
            c.setModel (m);
            const float fresh = c.model().slots[0].param ("bass", -1.0f);
            const int bass = c.effect (0)->paramIndex ("bass"), treble = c.effect (0)->paramIndex ("treble");
            c.setParam (0, bass, 7.5f);
            c.setParam (0, treble, 3.0f);
            const auto kept = fx::NamAmp::tonesFor (dir.string(), "Plain");
            c.setText (0, "model", (dir / "Wire.nam").string());            // the amp switch: Wire has no line of its own
            const float wireBass = c.effect (0)->getParam (bass), wireShown = c.model().slots[0].param ("bass", -1.0f);
            c.setText (0, "model", (dir / "Plain.nam").string());           // and back: Plain brings its own again
            const float backBass = c.effect (0)->getParam (bass), backTreble = c.model().slots[0].param ("treble", -1.0f);
            ChainModel song = c.model();
            song.slots[0].setParam ("bass", 1.0f);                           // a song's stale line, loaded gently
            c.setModelGently (song);
            const float afterSong = c.effect (0)->getParam (bass);
            std::string fileText;
            { std::ifstream in (dir / fx::NamAmp::toneFileName); std::stringstream ss; ss << in.rdbuf(); fileText = ss.str(); }
            check (fresh == 5.0f && kept[0] == 7.5f && kept[2] == 3.0f && kept[1] == 5.0f && wireBass == 5.0f && wireShown == 5.0f
                     && backBass == 7.5f && backTreble == 3.0f && afterSong == 7.5f && fileText.find ("Plain = 7.50 5.00 3.00 5.00") != std::string::npos,
                   "amp: the tone knobs are kept per capture in Amp tones.txt (a song's own line is passed over: " + num (fresh) + ", " + num (afterSong)
                     + "; the amp switch brings each capture's own: " + num (wireBass) + " then " + num (backBass) + ")");
        }

        // Two amps playing the same capture (1 Jan 2027): a knob moved on one is kept without writing the other's older
        // knobs over what the other moved since. Before, each move wrote all four of its own amp's knobs.
        {
            using fx::Chain;
            using fx::ChainModel;
            ChainModel m;
            m.slots.resize (1);
            m.slots[0].type = "amp";
            m.slots[0].setText ("model", (dir / "Plain.nam").string());
            Chain one, two;
            one.setModel (m);
            two.setModel (m);                                               // both load Plain's knobs as they are now
            const int bass = one.effect (0)->paramIndex ("bass"), middle = one.effect (0)->paramIndex ("middle");
            one.setParam (0, bass, 8.0f);
            two.setParam (0, middle, 4.0f);                                 // two still holds the older bass
            const auto kept = fx::NamAmp::tonesFor (dir.string(), "Plain");
            check (kept[0] == 8.0f && kept[1] == 4.0f,
                   "amp: two amps on one capture each keep only the knob they moved (bass " + num (kept[0]) + ", middle " + num (kept[1]) + ")");
        }

        // The two files' lines (1 Jan 2027): a capture with '=' in its own name finds its line and keeps ONE line however often
        // it is kept; a byte order mark in front of a file's first line (a Windows editor's) is passed over; a tones file that
        // is there but can't be read is never written over (that would lose every other capture's line).
        {
            const auto odd = dir / "odd";
            fs::create_directories (odd, ec);
            const bool first = fx::NamAmp::keepTones (odd.string(), "Mix = Left", { 6.0f, 5.0f, 5.0f, 5.0f });
            const bool again = fx::NamAmp::keepTones (odd.string(), "Mix = Left", { 7.0f, 5.0f, 5.0f, 5.0f });
            const auto oddTones = fx::NamAmp::tonesFor (odd.string(), "Mix = Left");
            int oddLines = 0;
            {
                std::ifstream in (odd / fx::NamAmp::toneFileName);
                for (std::string l; std::getline (in, l);)
                    oddLines += l.find ("Mix = Left") != std::string::npos ? 1 : 0;
            }
            {
                std::ofstream cabs (odd / "Cabs.txt", std::ios::binary);
                cabs << "\xEF\xBB\xBF" "Marked = none | -3 dB\r\nSplit = Head = none | -9\r\n";
                std::ofstream tones (odd / fx::NamAmp::toneFileName, std::ios::binary);
                tones << "\xEF\xBB\xBF" "Marked = 2 3 4 6\r\nOther = 1 1 1 1\r\n";
            }
            const auto marked = fx::NamAmp::tonesFor (odd.string(), "Marked");
            const auto markedCab = fx::NamAmp::cabFor (odd.string(), "Marked"), splitCab = fx::NamAmp::cabFor (odd.string(), "Split = Head");
            fx::NamAmp::keepTones (odd.string(), "Marked", { 9.0f, 3.0f, 4.0f, 6.0f });
            std::string markedText;
            { std::ifstream in (odd / fx::NamAmp::toneFileName, std::ios::binary); std::stringstream ss; ss << in.rdbuf(); markedText = ss.str(); }

            const auto locked = dir / "locked";
            fs::create_directories (locked / fx::NamAmp::toneFileName, ec);  // there, but not a file that can be read
            const bool lockedKept = fx::NamAmp::keepTones (locked.string(), "Plain", { 1.0f, 1.0f, 1.0f, 1.0f });
            const bool leftNothing = ! fs::exists (locked / (std::string (fx::NamAmp::toneFileName) + ".new"));

            check (first && again && oddTones[0] == 7.0f && oddLines == 1,
                   "amp: a capture with '=' in its name finds its own tones line and keeps one line (" + std::to_string (oddLines) + " lines, bass " + num (oddTones[0]) + ")");
            check (marked[0] == 2.0f && marked[3] == 6.0f && markedCab.found && markedCab.levelDb == -3.0f && splitCab.found && splitCab.levelDb == -9.0f
                     && markedText == "\xEF\xBB\xBF" "Marked = 9.00 3.00 4.00 6.00\r\nOther = 1 1 1 1\r\n",
                   "amp: a byte order mark in front of Cabs.txt and Amp tones.txt is passed over, and a kept line keeps the file's other lines, its mark and its line ends");
            check (! lockedKept && leftNothing,
                   "amp: a tones file that is there but can't be read is not written over");

            // The bass head's six figures (1 Jan 2027): after the four, written only once one is away from flat; a line of four
            // reads them flat; keeping a tone knob keeps them; a figure past its end is held to it.
            {
                const auto head = dir / "head";
                fs::create_directories (head, ec);
                { std::ofstream t (head / fx::NamAmp::toneFileName); t << "Four = 6 5 5 5\nTen = 5 5 5 5 7 2 9 4 1 0\nWild = 5 5 5 5 99 -3 5 7.6 3 1\n"; }
                const auto four = fx::NamAmp::toneLineFor (head.string(), "Four"), ten = fx::NamAmp::toneLineFor (head.string(), "Ten"),
                           wild = fx::NamAmp::toneLineFor (head.string(), "Wild");
                fx::NamAmp::keepTones (head.string(), "Ten", { 4.0f, 5.0f, 5.0f, 5.0f });
                auto keptTen = fx::NamAmp::toneLineFor (head.string(), "Ten");
                auto fourLine = fx::NamAmp::flatTones(); fourLine[0] = 6.0f;
                std::string text;
                { std::ifstream in (head / fx::NamAmp::toneFileName); std::stringstream ss; ss << in.rdbuf(); text = ss.str(); }
                check (four == fourLine && ten[4] == 7.0f && ten[5] == 2.0f && ten[6] == 9.0f && ten[7] == 4.0f && ten[8] == 1.0f && ten[9] == 0.0f
                         && keptTen[0] == 4.0f && keptTen[4] == 7.0f && keptTen[7] == 4.0f
                         && text.find ("Ten = 4.00 5.00 5.00 5.00 7.00 2.00 9.00 4 1 0") != std::string::npos
                         && text.find ("Four = 6 5 5 5") != std::string::npos
                         && wild[4] == 10.0f && wild[5] == 0.0f && wild[7] == 4.0f && wild[8] == 1.0f,
                       "amp: the bass head's figures in Amp tones.txt are read, kept with the tone knobs, and a line of four reads them flat");
            }
        }

        const bool tidy = fs::remove_all (dir, ec) > 0;
        check (allFinite (trims) && trimOff < 1.0e-4f && zeroOff == 0.0f && trimSays.find ("its own input +6.0 dB, level -6.0 dB") != std::string::npos,
               "amp: a model's own input and level trims in Cabs.txt are its Input and Output turned so (off by " + num (trimOff, 6)
                 + "); a line of 0 dB is the model as before, sample for sample");
        check (allFinite (plain) && sameWire == 0.0f && sameLost == 0.0f && quietOff < 1.0e-5f && lateOff < 1.0e-5f
                 && plainSays.find ("cab") == std::string::npos && wireSays.find ("with its cab One") != std::string::npos
                 && capSays.find ("with its cab") != std::string::npos
                 && lostSays.find ("can't use its cab") != std::string::npos && lostSays.find ("so no cab") != std::string::npos && tidy,
               "amp: a model's own cab (Cabs.txt) plays after it: none is the model as before, one point at 1 is the same to the last sample, "
               "Level and the points do what they say (off by " + num (quietOff, 6) + " and " + num (lateOff, 6) + "), a cab that can't be read is reported ("
                 + lostSays + ") and the model plays without one");
    }

    // A model that isn't there says so, and the amp keeps playing the one it had.
    {
        auto fx = makeEffect ("amp");
        fx->prepare (rate, 64);
        fx->setText ("model", "No such amp");
        const auto y = run (*fx, sine (196.0, 0.6, 0.1, rate));
        check (fx->status().find ("can't find") != std::string::npos && rms (y, from) > 1.0e-4,
               "amp: a missing model is reported and the amp keeps its sound (" + fx->status() + ")");
    }
}

void fuzzChecks (const Check& check)
{
    driveChecks ("fuzz", check);

    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.4 * rate);

    // Full fuzz squares a note off: the loudest peak is close to the average level
    // (a sine is 3 dB apart, a square 0 dB).
    {
        auto fx = makeEffect ("fuzz");
        fx->setParam ("fuzz", 10.0f);
        fx->prepare (rate, 64);
        const auto y = run (*fx, sine (196.0, 0.8, 0.1, rate));
        const auto crestDb = 20.0 * std::log10 (peak (y, from) / rms (y, from));
        check (crestDb < 6.0, "fuzz: full fuzz squares the note off (peak " + num (crestDb) + " dB over average)");
    }

    // Low bias gates a quiet note tail far more than a healthy bias does.
    {
        const auto quiet = [&] (float bias)
        {
            auto fx = makeEffect ("fuzz");
            fx->setParam ("bias", bias);
            fx->prepare (rate, 64);
            return rms (run (*fx, sine (196.0, 0.8, 0.002, rate)), from);
        };
        const auto healthy = quiet (5.0f), starved = quiet (0.0f);
        check (starved < healthy * 0.5, "fuzz: low bias gates a quiet note (" + num (20.0 * std::log10 (starved / std::max (healthy, 1.0e-12)) + 0.0) + " dB against bias 5)");
    }
}

void tubeScreamerCircuitChecks (const Check& check);

void tubeScreamerChecks (const Check& check)
{
    driveChecks ("ts", check);
    tubeScreamerCircuitChecks (check);

    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.3 * rate);

    // The mid hump: at low drive, 100 Hz comes through much weaker than 1 kHz (relative to the input).
    {
        const auto through = [&] (double hz)
        {
            auto fx = makeEffect ("ts");
            fx->setParam ("drive", 0.0f);
            fx->setParam ("tone", 5.0f);
            fx->prepare (rate, 64);
            return strength (run (*fx, sine (hz, 0.6, 0.02, rate)), from, hz, rate) / 0.02;
        };
        const auto humpDb = 20.0 * std::log10 (through (1000.0) / through (100.0));
        check (humpDb > 4.0, "ts: the mid hump: 1 kHz comes through " + num (humpDb) + " dB stronger than 100 Hz");
    }

    // The tone knob.
    {
        const auto at = [&] (float tone)
        {
            auto fx = makeEffect ("ts");
            fx->setParam ("drive", 0.0f);
            fx->setParam ("tone", tone);
            fx->prepare (rate, 64);
            return strength (run (*fx, sine (4000.0, 0.6, 0.01, rate)), from, 4000.0, rate);
        };
        const auto spanDb = 20.0 * std::log10 (at (10.0f) / at (0.0f));
        check (spanDb > 10.0, "ts: the tone knob changes 4 kHz by " + num (spanDb) + " dB end to end");
    }
}

namespace
{
    std::vector<float> hiss (double seconds, double level, double rate, unsigned seed = 1)
    {
        std::mt19937 gen (seed);
        std::uniform_real_distribution<float> dist (-1.0f, 1.0f);
        std::vector<float> x ((size_t) (seconds * rate));
        for (auto& v : x) v = (float) level * dist (gen);
        return x;
    }

    /** How long a tail takes to fall 60 dB, from its slope between 5 and 35 dB down (the way rooms are measured). */
    double ringSeconds (const std::vector<float>& tail, double rate)
    {
        std::vector<double> left (tail.size() + 1, 0.0);
        for (size_t i = tail.size(); i-- > 0;)
            left[i] = left[i + 1] + (double) tail[i] * tail[i];

        double at5 = -1.0;
        for (size_t i = 0; i < tail.size() && left[0] > 0.0; ++i)
        {
            const double down = 10.0 * std::log10 (std::max (left[i] / left[0], 1.0e-30));
            if (at5 < 0.0 && down <= -5.0)  at5 = (double) i / rate;
            if (down <= -35.0)              return 2.0 * ((double) i / rate - at5);
        }
        return -1.0;
    }

    double biggestDifference (const std::vector<float>& a, const std::vector<float>& b)
    {
        double diff = 0.0;
        for (size_t i = 0; i < std::min (a.size(), b.size()); ++i) diff = std::max (diff, (double) std::abs (a[i] - b[i]));
        return diff;
    }

    double toneGainDb (Effect& fx, double hz, double level, double rate)
    {
        fx.reset();
        const auto y = run (fx, sine (hz, 0.8, level, rate));
        return 20.0 * std::log10 (std::max (strength (y, (size_t) (0.4 * rate), hz, rate), 1.0e-12) / level);
    }
}

void reverbChecks (const std::string& id, const Check& check)
{
    constexpr double rate = 96000.0;
    const bool room = id == "room";
    auto fx = makeEffect (id);
    fx->prepare (rate, 64);

    // A burst of hiss, then silence: how long does the tail ring?
    const auto ring = [&] (float decay, int size)
    {
        fx->setParam ("reverb", 10.0f);
        fx->setParam ("decay", decay);
        if (room) fx->setParam ("size", (float) size);
        fx->reset();
        auto x = hiss (0.3, 0.1, rate);
        x.resize ((size_t) (5.0 * rate), 0.0f);
        const auto y = run (*fx, x);
        return ringSeconds (std::vector<float> (y.begin() + (long) (0.33 * rate), y.end()), rate);
    };

    const double middle = ring (5.0f, 1), shortest = ring (0.0f, 1);
    const double wanted = room ? 0.81 : 1.79;
    check (middle > wanted * 0.7 && middle < wanted * 1.3,
           id + ": with Decay at 5 the tail takes " + num (middle, 2) + " s to die away (meant to be about " + num (wanted, 1) + ")");
    check (shortest > 0.05 && shortest < middle * 0.6, id + ": Decay at 0 is much shorter (" + num (shortest, 2) + " s)");

    if (room)
    {
        const double small = ring (5.0f, 0), hall = ring (5.0f, 2);
        check (small < middle * 0.7 && hall > middle * 1.6, "room: Small room rings shorter and Hall longer at the same Decay ("
                                                            + num (small, 2) + ", " + num (middle, 2) + " and " + num (hall, 2) + " s)");
        fx->setParam ("size", 1.0f);
    }

    // At its starting settings the reverb sits well under the voice, and Reverb at 10 is about level with it.
    const auto wetDb = [&] (float reverb)
    {
        fx->setParam ("reverb", reverb);
        fx->setParam ("decay", 5.0f);
        fx->reset();
        const auto x = hiss (4.0, 0.1, rate, 3);
        auto y = run (*fx, x);
        for (size_t i = 0; i < x.size(); ++i) y[i] -= x[i];
        return 20.0 * std::log10 (std::max (rms (y, (size_t) (3.0 * rate)), 1.0e-12) / rms (x, (size_t) (3.0 * rate)));
    };

    const double start = wetDb (room ? 2.5f : 3.0f), full = wetDb (10.0f);
    check (start > -20.0 && start < -9.0 && full > -7.0 && full < 2.0,
           id + ": the reverb is " + num (start) + " dB under the sound at its starting setting and " + num (full) + " dB at Reverb 10");

    fx->setParam ("reverb", 0.0f);
    fx->reset();
    const auto x = sine (196.0, 0.6, 0.1, rate);
    check (biggestDifference (run (*fx, x), x) < 1.0e-6, id + ": Reverb at 0 leaves the sound as it was");

    fx->setParam ("reverb", 10.0f);
    fx->setParam ("decay", 10.0f);
    if (room) fx->setParam ("size", 2.0f);
    fx->reset();
    auto loud = sine (220.0, 3.0, 0.9, rate);
    loud.resize ((size_t) (4.0 * rate), 0.0f);
    const auto r = run (*fx, loud);
    check (allFinite (r) && peak (r) < 4.0f, id + ": everything at full with a loud held note stays under control (peak " + num (gainToDb (peak (r))) + " dB)");
}

void sweepChecks (const std::string& id, const Check& check)
{
    constexpr double rate = 96000.0;
    auto fx = makeEffect (id);
    fx->prepare (rate, 64);

    // A steady note through a sweeping notch gets louder and quieter as the notch passes it.
    const auto x = sine (1000.0, 6.0, 0.1, rate);
    const auto y = run (*fx, x);
    double top = 0.0, bottom = 1.0e9;
    const size_t w = (size_t) (0.02 * rate);
    for (size_t i = (size_t) rate; i + w <= y.size(); i += w)
    {
        const double level = rms (std::vector<float> (y.begin() + (long) i, y.begin() + (long) (i + w)));
        top = std::max (top, level);
        bottom = std::min (bottom, level);
    }
    const double swing = 20.0 * std::log10 (top / std::max (bottom, 1.0e-9));
    check (swing > 6.0 && top < 0.25, id + ": a steady note swells and dips by " + num (swing) + " dB as the sweep passes it");

    if (id == "flanger")
    {
        fx->setParam ("mix", 0.0f);
        fx->reset();
        check (biggestDifference (run (*fx, x), x) < 1.0e-6, "flanger: Mix at 0 leaves the sound as it was");

        fx->setParam ("mix", 50.0f);
        fx->setParam ("resonance", 10.0f);
        fx->setParam ("depth", 10.0f);
        fx->reset();
        const auto r = run (*fx, sine (220.0, 4.0, 0.9, rate));
        check (allFinite (r) && peak (r) < 4.0f, "flanger: Resonance at full with a loud note stays under control (peak " + num (gainToDb (peak (r))) + " dB)");
    }
    else
    {
        // Vibrato mode is the swept sound alone: the level holds steady and only the pitch moves.
        fx->setParam ("mode", 1.0f);
        fx->reset();
        const auto v = run (*fx, x);
        double vTop = 0.0, vBottom = 1.0e9;
        for (size_t i = (size_t) rate; i + w <= v.size(); i += w)
        {
            const double level = rms (std::vector<float> (v.begin() + (long) i, v.begin() + (long) (i + w)));
            vTop = std::max (vTop, level);
            vBottom = std::min (vBottom, level);
        }
        check (20.0 * std::log10 (vTop / vBottom) < 1.0 && biggestDifference (v, x) > 0.01,
               "univibe: in Vibrato mode the level holds steady (within " + num (20.0 * std::log10 (vTop / vBottom), 2) + " dB) while the pitch moves");
    }
}

void channelEqChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    auto fx = makeEffect ("peq");
    fx->prepare (rate, 64);

    double worst = 0.0;
    for (double hz : { 40.0, 100.0, 500.0, 1000.0, 3000.0, 8000.0, 15000.0 })
        worst = std::max (worst, std::abs (toneGainDb (*fx, hz, 0.1, rate)));
    check (worst < 0.05, "peq: everything at its starting place leaves the sound unchanged (within " + num (worst, 3) + " dB from 40 Hz to 15 kHz)");

    fx->setParam ("lowcut", 160.0f);
    const double corner = toneGainDb (*fx, 160.0, 0.1, rate), deep = toneGainDb (*fx, 40.0, 0.1, rate), clear = toneGainDb (*fx, 1000.0, 0.1, rate);
    check (std::abs (corner + 3.0) < 0.5 && deep < -20.0 && std::abs (clear) < 0.1,
           "peq: Low cut at 160 Hz is 3 dB down there (" + num (corner) + "), " + num (deep) + " dB at 40 Hz, and leaves 1 kHz alone");
    fx->setParam ("lowcut", 20.0f);

    fx->setParam ("highcut", 5000.0f);
    const double hc = toneGainDb (*fx, 5000.0, 0.1, rate), hcFar = toneGainDb (*fx, 15000.0, 0.1, rate);
    check (std::abs (hc + 3.0) < 0.5 && hcFar < -15.0, "peq: High cut at 5 kHz is 3 dB down there (" + num (hc) + ") and " + num (hcFar) + " dB at 15 kHz");
    fx->setParam ("highcut", 20000.0f);

    fx->setParam ("low", 10.0f);
    fx->setParam ("high", -10.0f);
    const double lowShelf = toneGainDb (*fx, 40.0, 0.1, rate), highShelf = toneGainDb (*fx, 15000.0, 0.1, rate), between = toneGainDb (*fx, 900.0, 0.1, rate);
    check (lowShelf > 8.5 && lowShelf < 10.5 && highShelf < -8.5 && highShelf > -10.5 && std::abs (between) < 0.5,
           "peq: Low up 10 lifts the bottom " + num (lowShelf) + " dB, High down 10 drops the top " + num (highShelf) + " dB, and the middle stays (" + num (between, 2) + " dB)");
    fx->setParam ("low", 0.0f);
    fx->setParam ("high", 0.0f);

    fx->setParam ("hmf", 2500.0f);
    fx->setParam ("hmg", -12.0f);
    fx->setParam ("width", 0.0f);
    const double narrowAt = toneGainDb (*fx, 2500.0, 0.1, rate), narrowBeside = toneGainDb (*fx, 1250.0, 0.1, rate);
    fx->setParam ("width", 10.0f);
    const double wideBeside = toneGainDb (*fx, 1250.0, 0.1, rate);
    check (std::abs (narrowAt + 12.0) < 0.5 && narrowBeside > -1.0 && wideBeside < -4.0,
           "peq: High-mid down 12 at 2.5 kHz cuts " + num (narrowAt) + " dB there; an octave below it is " + num (narrowBeside) + " dB with Mid width at 0 and "
           + num (wideBeside) + " dB at 10");
    fx->setParam ("hmg", 0.0f);

    fx->setParam ("lmf", 250.0f);
    fx->setParam ("lmg", 9.0f);
    fx->setParam ("width", 5.0f);
    const double lm = toneGainDb (*fx, 250.0, 0.1, rate);
    check (std::abs (lm - 9.0) < 0.5, "peq: Low-mid up 9 at 250 Hz lifts " + num (lm) + " dB there");
}

void bodyChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    auto fx = makeEffect ("body");
    fx->prepare (rate, 64);

    fx->setParam ("body", 0.0f);
    fx->reset();
    const auto x = sine (196.0, 0.6, 0.3, rate);
    check (biggestDifference (run (*fx, x), x) < 1.0e-6, "body: Body at 0 leaves the guitar as it was");

    fx->setParam ("phase", 1.0f);
    fx->reset();
    auto flipped = run (*fx, x);
    for (auto& v : flipped) v = -v;
    check (biggestDifference (flipped, x) < 1.0e-6, "body: Flip phase turns the sound upside down and changes nothing else");
    fx->setParam ("phase", 0.0f);

    // Played softly, Body 10 is its fixed curve: the box lifted, the quack eased, a little air.
    fx->setParam ("body", 10.0f);
    const double box = toneGainDb (*fx, 110.0, 0.003, rate), top = toneGainDb (*fx, 220.0, 0.003, rate), quack = toneGainDb (*fx, 2000.0, 0.003, rate),
                 air = toneGainDb (*fx, 9500.0, 0.003, rate), middle = toneGainDb (*fx, 500.0, 0.003, rate);
    check (box > 4.0 && box < 7.0 && top > 3.5 && top < 6.5 && quack < -3.0 && quack > -6.0 && air > 0.5 && air < 3.0 && std::abs (middle) < 2.5,
           "body: at Body 10, played softly: " + num (box) + " dB at 110 Hz, " + num (top) + " at 220 Hz, " + num (middle) + " at 500 Hz, " + num (quack)
           + " at 2 kHz, " + num (air) + " at 9.5 kHz");

    // Dug in, the 2 kHz region alone is squeezed further, and the meter shows it.
    const double hard = toneGainDb (*fx, 2000.0, 0.3, rate);
    const float meter = fx->meterValue();
    const double hardLow = toneGainDb (*fx, 110.0, 0.3, rate);
    check (hard < quack - 3.0 && hard > quack - 8.0 && meter < -3.0f && std::abs (hardLow - box) < 0.3,
           "body: played hard, 2 kHz is turned down a further " + num (quack - hard) + " dB (meter " + num (meter) + " dB) and the low end is not touched");

    fx->setParam ("body", 5.0f);
    const double half = toneGainDb (*fx, 110.0, 0.003, rate);
    check (half > box * 0.35 && half < box * 0.65, "body: Body at 5 is about half of that (" + num (half) + " dB at 110 Hz)");
}

void wahChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    auto fx = makeEffect ("wah");
    fx->prepare (rate, 64);

    // Where the peak sits: the loudest of a row of test tones a 24th of an octave apart.
    const auto peakAt = [&] (double expected)
    {
        double bestHz = 0.0, bestDb = -200.0;
        for (int k = -14; k <= 14; ++k)
        {
            const double hz = expected * std::pow (2.0, k / 24.0);
            const double db = toneGainDb (*fx, hz, 0.05, rate);
            if (db > bestDb) { bestDb = db; bestHz = hz; }
        }
        return bestHz;
    };
    const auto near = [] (double got, double want) { return std::abs (got / want - 1.0) < 0.04; };

    fx->setParam ("pedal", 0.0f);
    const double heel = peakAt (400.0);
    fx->setParam ("pedal", 100.0f);
    const double toe = peakAt (2200.0);
    fx->setParam ("pedal", 50.0f);
    const double middle = peakAt (std::sqrt (400.0 * 2200.0));
    check (near (heel, 400.0) && near (toe, 2200.0) && near (middle, std::sqrt (400.0 * 2200.0)),
           "wah: the peak sits at " + num (heel, 0) + " Hz at the heel, " + num (middle, 0) + " Hz half way and " + num (toe, 0) + " Hz at the toe (400, 938, 2200)");

    fx->setParam ("heel", 250.0f);
    fx->setParam ("toe", 3200.0f);
    fx->setParam ("pedal", 0.0f);
    const double heel2 = peakAt (250.0);
    fx->setParam ("pedal", 100.0f);
    const double toe2 = peakAt (3200.0);
    check (near (heel2, 250.0) && near (toe2, 3200.0),
           "wah: Heel frequency and Toe frequency set where the sweep starts and ends (" + num (heel2, 0) + " and " + num (toe2, 0) + " Hz for 250 and 3200)");
    fx->setParam ("heel", 400.0f);
    fx->setParam ("toe", 2200.0f);

    // Peak depth: how far the peak stands above the guitar's body below it.
    fx->setParam ("pedal", 50.0f);
    const double mid = std::sqrt (400.0 * 2200.0);
    const auto standsOut = [&] (float depth)
    {
        fx->setParam ("depth", depth);
        return toneGainDb (*fx, mid, 0.05, rate) - toneGainDb (*fx, mid / 8.0, 0.05, rate);
    };
    const double shallow = standsOut (8.0f), deep = standsOut (20.0f);
    check (std::abs (shallow - 8.0) < 1.5 && std::abs (deep - 20.0) < 1.5,
           "wah: Peak depth sets how far the peak stands above the rest (" + num (shallow) + " dB at 8, " + num (deep) + " dB at 20)");

    // Q: how narrow the peak is. Five percent above the peak, a Q of 10 is 3 dB down; a Q of 3 has barely fallen.
    fx->setParam ("depth", 24.0f);
    const auto fallsBy = [&] (float q)
    {
        fx->setParam ("q", q);
        return toneGainDb (*fx, mid, 0.05, rate) - toneGainDb (*fx, mid * 1.05125, 0.05, rate);
    };
    const double narrow = fallsBy (10.0f), wide = fallsBy (3.0f);
    check (std::abs (narrow - 3.0) < 0.7 && wide < 1.0,
           "wah: Q sets how narrow the peak is (5% above the peak it has fallen " + num (narrow) + " dB at Q 10 and " + num (wide) + " dB at Q 3)");
    fx->setParam ("q", 6.0f);
    fx->setParam ("depth", 16.0f);

    const double flat = toneGainDb (*fx, mid, 0.05, rate);
    fx->setParam ("level", 6.0f);
    const double louder = toneGainDb (*fx, mid, 0.05, rate);
    check (std::abs (louder - flat - 6.0) < 0.2, "wah: Level +6 dB is 6 dB louder (" + num (louder - flat, 2) + " dB)");
    fx->setParam ("level", 0.0f);

    // A held switch: the pedal travels from heel to toe in the Sweep time, not at once.
    {
        fx->setParam ("glide", 400.0f);
        fx->setParam ("pedal", 0.0f);
        fx->reset();
        run (*fx, std::vector<float> ((size_t) (0.1 * rate), 0.0f));
        fx->setParam ("pedal", 100.0f);
        const auto y = run (*fx, sine (2200.0, 0.8, 0.05, rate));
        const auto levelDb = [&] (double from, double to)
        {
            double sum = 0.0;
            const auto a = (size_t) (from * rate), b = (size_t) (to * rate);
            for (size_t i = a; i < b; ++i) sum += (double) y[i] * y[i];
            return 10.0 * std::log10 (std::max (sum / (double) (b - a), 1.0e-20));
        };
        const double start = levelDb (0.0, 0.04), halfWay = levelDb (0.18, 0.22), there = levelDb (0.45, 0.5), end = levelDb (0.6, 0.8);
        check (end - start > 20.0 && end - halfWay > 10.0 && std::abs (end - there) < 1.0,
               "wah: with Sweep time at 400 ms the pedal takes that long from heel to toe (a note at the toe's frequency is "
               + num (end - start) + " dB quieter at the start, " + num (end - halfWay) + " dB half way, and there by 450 ms)");
        fx->setParam ("glide", 30.0f);
    }
}

/** Every compressor's SC HPF ("listencut"): a low cut on what it listens to, never on the sound.
    Runs on every effect that has the setting, so a compressor added later is held to it too. */
void listenCutChecks (const Check& check)
{
    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.6 * rate);

    // For each compressor: settings and a level that put a steady note about 12 dB over its threshold.
    struct Setup { std::string type; std::vector<std::pair<std::string, float>> params; double noteDb; };
    const std::vector<Setup> setups
    {
        { "mixcomp", { { "threshold", -20.0f }, { "ratio", 4.0f } }, -8.0 },
        { "comp",    {}, -12.0 },
        { "la2a",    { { "reduction", 60.0f } }, -12.0 },
        { "buscomp", {}, -2.0 },
    };

    int found = 0;
    const auto count = [&] (const std::vector<EffectType>& types)
    {
        for (const auto& t : types)
            if (auto fx = t.make(); fx->paramIndex ("listencut") >= 0)
            {
                ++found;
                const auto& info = fx->params()[(size_t) fx->paramIndex ("listencut")];
                bool known = false;
                for (const auto& s : setups)
                    known = known || s.type == t.id;
                check (known && info.label == "SC HPF" && info.min == ListenCut::offHz && info.max == ListenCut::maxHz && info.format (info.min) == "Off"
                         && info.def == info.min,
                       t.id + ": its SC HPF is the same knob as every compressor's, 20 Hz (shown as Off) to 500 Hz, and starts off");
            }
    };
    count (effectTypes());
    count (mixerEffectTypes());
    check (found == (int) setups.size(), "SC HPF: every compressor in the rig has one (" + std::to_string (found) + " of " + std::to_string (setups.size()) + ")");

    for (const auto& s : setups)
    {
        auto fx = makeEffect (s.type);
        if (fx == nullptr || fx->paramIndex ("listencut") < 0)
            continue;

        fx->prepare (rate, 64);
        for (const auto& [id, v] : s.params)
            fx->setParam (id, v);

        // How far a steady note is turned down, and what the meter shows.
        const auto changeDb = [&] (double hz, float cut)
        {
            fx->setParam ("listencut", cut);
            fx->reset();
            const auto x = sine (hz, 1.0, std::pow (10.0, s.noteDb / 20.0), rate);
            const auto y = run (*fx, x);
            return 20.0 * std::log10 (std::max (strength (y, from, hz, rate), 1.0e-12) / strength (x, from, hz, rate));
        };

        const double bassOff = changeDb (50.0, ListenCut::offHz);
        const double midOff = changeDb (1000.0, ListenCut::offHz);
        check (bassOff < -3.0 && std::abs (bassOff - midOff) < 1.0,
               s.type + ": with SC HPF off it listens to everything: a 50 Hz note is turned down like a 1 kHz one (" + num (bassOff) + " dB against " + num (midOff) + " dB)");

        const double bassCut = changeDb (50.0, 300.0f);
        const float meterCut = fx->meterValue();
        check (std::abs (bassCut) < 0.5 && meterCut > -0.5f,
               s.type + ": with SC HPF at 300 Hz the same 50 Hz note no longer makes it duck, and comes out at full strength: the cut is on what it listens to, not on the sound (" + num (bassCut, 2) + " dB, meter " + num (meterCut, 2) + " dB)");

        const double midCut = changeDb (1000.0, 300.0f);
        check (std::abs (midCut - midOff) < 0.5,
               s.type + ": with SC HPF at 300 Hz a 1 kHz note is still squeezed as before (" + num (midCut) + " dB against " + num (midOff) + " dB)");

        // A stomp under a voice: the low thump at full level, a quiet 1 kHz note riding on it.
        const auto voiceUnderStomp = [&] (float cut)
        {
            fx->setParam ("listencut", cut);
            fx->reset();
            auto x = sine (50.0, 1.0, std::pow (10.0, s.noteDb / 20.0), rate);
            const auto voice = sine (1000.0, 1.0, std::pow (10.0, (s.noteDb - 30.0) / 20.0), rate);
            for (size_t i = 0; i < x.size(); ++i)
                x[i] += voice[i];
            const auto y = run (*fx, x);
            return 20.0 * std::log10 (std::max (strength (y, from, 1000.0, rate), 1.0e-12) / strength (x, from, 1000.0, rate));
        };
        const double ducked = voiceUnderStomp (ListenCut::offHz), held = voiceUnderStomp (300.0f);
        check (ducked < -3.0 && std::abs (held) < 0.5,
               s.type + ": a low thump ducks a quiet voice by " + num (-ducked) + " dB with SC HPF off, and by " + num (-held, 2) + " dB with it at 300 Hz");

        // Turning the knob while it plays: the sound itself is not filtered, so a steady low note under
        // the threshold must come out as it does with the knob left alone, sample for sample near enough.
        const double quiet = std::pow (10.0, (s.noteDb - 30.0) / 20.0);
        fx->setParam ("listencut", ListenCut::offHz);
        fx->reset();
        const auto left = run (*fx, sine (80.0, 1.0, quiet, rate));
        fx->reset();
        auto x = sine (80.0, 1.0, quiet, rate);
        double worst = 0.0;
        for (size_t at = 0, k = 0; at + 64 <= x.size(); at += 64, ++k)
        {
            fx->setParam ("listencut", k % 40 < 20 ? ListenCut::maxHz : ListenCut::offHz);
            float* ptr = x.data() + at;
            fx->process (&ptr, 1, 64);
            for (size_t i = at; i < at + 64; ++i)
                worst = std::max (worst, (double) std::abs (x[i] - left[i]) / quiet);
        }
        check (worst < 0.002, s.type + ": sweeping SC HPF up and down under a quiet low note changes nothing in the sound (most " + num (worst * 100.0, 3) + "% of the note)");
        fx->setParam ("listencut", ListenCut::offHz);
    }
}

void levelMatchChecks (const Check&);     // LevelMatchChecks.cpp: swapping drives (bypass levels, the Match button)

void runEffectChecks (const Check& check)
{
    oversamplerChecks (check);
    chainChecks (check);
    listenCutChecks (check);

    // For working on one effect: GIGRIG_EFFECT=<id> runs only that effect's checks (never set by the automatic builds).
    const char* onlyEnv = std::getenv ("GIGRIG_EFFECT");
    const std::string onlyId = onlyEnv != nullptr ? onlyEnv : "";
    const auto wanted = [&onlyId] (const EffectType& t) { return onlyId.empty() || t.id == onlyId; };

    if (onlyId.empty() || onlyId == "match")        // GIGRIG_EFFECT=match: these alone
        levelMatchChecks (check);

    for (const auto& t : effectTypes())
    {
        if (! wanted (t))
            continue;

        standardChecks (t, check);

        if (t.extraChecks)
            t.extraChecks (check);
    }

    for (const auto& t : mixerEffectTypes())
    {
        if (! wanted (t))
            continue;

        standardChecks (t, check);

        if (t.extraChecks)
            t.extraChecks (check);
    }
}

/** One effect's standard checks and its own, for working on that effect: GIGRIG_SELFTEST_ONLY=effect:<id>. */
void runEffectChecksFor (const std::string& id, const Check& check)
{
    if (const auto* t = findEffectType (id))
    {
        standardChecks (*t, check);

        if (t->extraChecks)
            t->extraChecks (check);
    }
    else
        check (false, "no effect is called " + id);
}

} // namespace gigrig::fx
