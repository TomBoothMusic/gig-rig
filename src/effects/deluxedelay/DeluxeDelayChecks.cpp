#include "DeluxeDelay.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>

// The deluxe analog delay's own checks: what the pedal's owner's sheet says of each control, held to figures.
// Where the echo lands, Blend from the direct sound alone to the delayed sound alone, Feedback from one repeat to
// singing by itself (held in hand), repeats that get duller each time round, a long delay duller than a short one,
// Level and the overload, the chorus slower than the vibrato, a turn of Delay that bends and never clicks, Sync.
// 28 Dec 2026.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;
    constexpr double pi2 = 6.283185307179586;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    std::unique_ptr<Effect> fresh (std::initializer_list<std::pair<const char*, double>> settings = {})
    {
        auto fx = makeEffect ("deluxedelay");
        fx->prepare (rate, 64);
        for (const auto& s : settings)
            fx->setParam (s.first, (float) s.second);
        fx->reset();
        return fx;
    }

    /** A short burst of a tone, faded in and out, then silence. */
    std::vector<float> burst (double hz, double seconds, double level, double total)
    {
        auto x = sine (hz, seconds, level, rate);
        const size_t fade = (size_t) (0.003 * rate);
        for (size_t i = 0; i < fade && i < x.size(); ++i)
        {
            const float g = (float) i / (float) fade;
            x[i] *= g;
            x[x.size() - 1 - i] *= g;
        }
        x.resize ((size_t) (total * rate), 0.0f);
        return x;
    }

    double windowRms (const std::vector<float>& y, double from, double to)
    {
        const size_t a = (size_t) (from * rate), b = std::min (y.size(), (size_t) (to * rate));
        double s = 0.0;
        for (size_t i = a; i < b; ++i) s += (double) y[i] * y[i];
        return std::sqrt (s / (double) std::max<size_t> (1, b - a));
    }

    double peak (const std::vector<float>& y, double from, double to)
    {
        float top = 0.0f;
        for (size_t i = (size_t) (from * rate); i < std::min (y.size(), (size_t) (to * rate)); ++i)
            top = std::max (top, std::abs (y[i]));
        return top;
    }

    /** When the sound between two times is at its loudest, by 5 ms windows (seconds). */
    double loudestAt (const std::vector<float>& y, double from, double to)
    {
        double best = from, top = 0.0;
        for (double t = from; t + 0.005 <= to; t += 0.001)
        {
            const double r = windowRms (y, t, t + 0.005);
            if (r > top) { top = r; best = t; }
        }
        return best;
    }

    /** How strong one frequency is between two times. */
    double toneLevel (const std::vector<float>& y, double hz, double from, double to)
    {
        double re = 0.0, im = 0.0;
        const size_t a = (size_t) (from * rate), b = std::min (y.size(), (size_t) (to * rate));
        for (size_t i = a; i < b; ++i)
        {
            re += y[i] * std::cos (pi2 * hz * (double) i / rate);
            im += y[i] * std::sin (pi2 * hz * (double) i / rate);
        }
        return 2.0 * std::sqrt (re * re + im * im) / (double) std::max<size_t> (1, b - a);
    }

    /** The pitch between two times, from the upward zero crossings. */
    double pitchOf (const std::vector<float>& y, double from, double to)
    {
        const size_t a = (size_t) (from * rate), b = std::min (y.size(), (size_t) (to * rate));
        double first = -1.0, last = -1.0;
        int count = 0;
        for (size_t i = a + 1; i < b; ++i)
            if (y[i - 1] < 0.0f && y[i] >= 0.0f)
            {
                const double at = (double) (i - 1) + (double) (-y[i - 1]) / (double) (y[i] - y[i - 1]);
                if (first < 0.0) first = at;
                last = at;
                ++count;
            }
        return count > 1 ? (double) (count - 1) * rate / (last - first) : 0.0;
    }

    float biggestStep (const std::vector<float>& y, size_t from, size_t to)
    {
        float top = 0.0f;
        for (size_t i = std::max<size_t> (1, from); i < std::min (to, y.size()); ++i)
            top = std::max (top, std::abs (y[i] - y[i - 1]));
        return top;
    }
}

void deluxeDelayChecks (const Check& check)
{
    // ---- Where the echo lands ----
    {
        std::string where;
        bool right = true;
        for (double ms : { 30.0, 300.0, 550.0 })
        {
            auto fx = fresh ({ { "delay", ms }, { "blend", 10.0 }, { "feedback", 0.0 } });
            const auto y = run (*fx, burst (1000.0, 0.01, 0.2, 0.9));
            const double at = loudestAt (y, 0.0, 0.85) * 1000.0;
            right = right && std::abs (at - (ms + 2.5)) < 4.0;
            where += (where.empty() ? "" : ", ") + num (at);
        }
        check (right, "deluxedelay: Delay runs from 30 to 550 ms as on the pedal: set to 30, 300 and 550 the echo's middle comes after " + where + " ms");
    }

    // ---- Blend ----
    {
        const auto x = burst (800.0, 0.02, 0.2, 0.6);
        auto left = fresh ({ { "blend", 0.0 }, { "feedback", 0.0 } });
        auto mid = fresh ({ { "blend", 5.0 }, { "feedback", 0.0 } });
        auto right = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 } });
        const auto yl = run (*left, x), ym = run (*mid, x), yr = run (*right, x);
        bool same = true;
        for (size_t i = 0; i < x.size(); ++i) same = same && yl[i] == x[i];
        const double direct = windowRms (ym, 0.0, 0.02), echo = windowRms (ym, 0.3, 0.32);
        check (same && windowRms (yr, 0.0, 0.02) < 1.0e-6 && windowRms (yr, 0.3, 0.32) > 0.05 && std::abs (db (echo / direct)) < 1.5,
               "deluxedelay: Blend fully left is the direct sound alone, to the last sample; fully right the delayed sound alone; at the centre both are as loud (the echo "
                   + num (db (echo / direct)) + " dB against the direct sound)");
    }

    // ---- Feedback: one repeat, repeats that die, and singing by itself held in hand ----
    {
        const auto x = burst (800.0, 0.02, 0.2, 12.0);
        auto none = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 } });
        auto some = fresh ({ { "blend", 10.0 }, { "feedback", 5.0 } });
        auto full = fresh ({ { "blend", 10.0 }, { "feedback", 10.0 } });
        const auto y0 = run (*none, x), y5 = run (*some, x), y10 = run (*full, x);
        const double second0 = windowRms (y0, 0.59, 0.64), first5 = windowRms (y5, 0.29, 0.34), second5 = windowRms (y5, 0.59, 0.64);
        const double late5 = windowRms (y5, 8.0, 12.0), late10 = windowRms (y10, 8.0, 12.0), top10 = peak (y10, 0.0, 12.0);
        check (second0 < 1.0e-5 && second5 > 0.25 * first5 && second5 < 0.9 * first5 && late5 < 1.0e-4 && late10 > 0.05 && top10 < 1.0,
               "deluxedelay: Feedback at 0 gives one echo; at 5 each repeat is quieter than the last (" + num (db (second5 / first5)) + " dB) and they die away; at 10 the pedal sings by itself ("
                   + num (db (late10)) + " dB after eight seconds) and is held in hand (never past " + num (top10) + ")");
    }

    // ---- Each time round the repeats get duller, and a long delay is duller than a short one ----
    {
        auto x = burst (300.0, 0.03, 0.08, 1.4);
        const auto high = burst (3000.0, 0.03, 0.08, 1.4);
        for (size_t i = 0; i < x.size(); ++i) x[i] += high[i];
        auto fx = fresh ({ { "blend", 10.0 }, { "feedback", 7.0 }, { "delay", 300.0 } });
        const auto y = run (*fx, x);
        const double tilt1 = db (toneLevel (y, 3000.0, 0.305, 0.33) / toneLevel (y, 300.0, 0.305, 0.33));
        const double tilt3 = db (toneLevel (y, 3000.0, 0.915, 0.94) / toneLevel (y, 300.0, 0.915, 0.94));

        auto shortOne = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 }, { "delay", 30.0 } });
        auto longOne = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 }, { "delay", 550.0 } });
        const auto tone = burst (3000.0, 0.03, 0.08, 0.8);
        const double atShort = toneLevel (run (*shortOne, tone), 3000.0, 0.035, 0.06), atLong = toneLevel (run (*longOne, tone), 3000.0, 0.555, 0.58);
        check (tilt3 < tilt1 - 3.0 && db (atLong / atShort) < -6.0 && db (atShort / 0.08) > -6.0,
               "deluxedelay: the repeats get duller each time round (3 kHz against 300 Hz: " + num (tilt1) + " dB in the first, " + num (tilt3) + " dB in the third), and a 550 ms delay is duller than a 30 ms one ("
                   + num (db (atLong / atShort)) + " dB at 3 kHz)");
    }

    // ---- Level and the overload ----
    {
        const auto x = burst (400.0, 0.2, 0.25, 0.6);
        auto soft = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 }, { "level", 5.0 } });
        auto hard = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 }, { "level", 10.0 } });
        const auto ys = run (*soft, x);
        const double softThird = db (toneLevel (ys, 1200.0, 0.35, 0.48) / toneLevel (ys, 400.0, 0.35, 0.48));
        float lamp = -100.0f;
        auto yh = x;
        for (size_t at = 0; at < yh.size(); at += 64)
        {
            float* p[1] { yh.data() + at };
            hard->process (p, 1, (int) std::min<size_t> (64, yh.size() - at));
            lamp = std::max (lamp, hard->meterValue());
        }
        const double hardThird = db (toneLevel (yh, 1200.0, 0.35, 0.48) / toneLevel (yh, 400.0, 0.35, 0.48));
        check (hardThird > softThird + 10.0 && lamp > 0.0f && windowRms (yh, 0.35, 0.48) < windowRms (ys, 0.35, 0.48),
               "deluxedelay: Level turned up overloads the chain: the echo's third harmonic goes from " + num (softThird) + " to " + num (hardThird)
                   + " dB, the OVERLOAD lamp lights and the echo gets no louder");
    }

    // ---- Chorus slow, vibrato faster, both only in the delayed sound ----
    {
        const auto x = sine (440.0, 4.0, 0.2, rate);
        auto countSwings = [&x] (int mode, double& deepest)
        {
            auto fx = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 }, { "depth", 10.0 }, { "mode", (double) mode } });
            const auto y = run (*fx, x);
            int swings = 0;
            bool above = false;
            deepest = 0.0;
            for (double t = 1.0; t + 0.02 <= 4.0; t += 0.01)
            {
                const double hz = pitchOf (y, t, t + 0.02);
                deepest = std::max (deepest, std::abs (1200.0 * std::log2 (hz / 440.0)));
                if (! above && hz > 441.0) { above = true; ++swings; }
                if (above && hz < 439.0) above = false;
            }
            return swings;
        };
        double chorusCents = 0.0, vibratoCents = 0.0;
        const int chorus = countSwings (0, chorusCents), vibrato = countSwings (1, vibratoCents);

        auto dry = fresh ({ { "blend", 0.0 }, { "depth", 10.0 }, { "mode", 1.0 } });
        const auto yd = run (*dry, x);
        bool same = true;
        for (size_t i = 0; i < x.size(); ++i) same = same && yd[i] == x[i];
        check (chorus >= 2 && chorus <= 3 && vibrato >= 14 && vibrato <= 16 && chorusCents > 15.0 && chorusCents < 70.0 && vibratoCents > 15.0 && vibratoCents < 70.0 && same,
               "deluxedelay: the chorus is a slow wobble (" + std::to_string (chorus) + " swings in three seconds, " + num (chorusCents) + " cents) and the vibrato a faster one ("
                   + std::to_string (vibrato) + " swings, " + num (vibratoCents) + " cents), and neither touches the direct sound");
    }

    // ---- A turn of Delay bends the pitch and never clicks ----
    {
        const auto x = sine (440.0, 3.0, 0.2, rate);
        auto fx = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 }, { "delay", 200.0 } });
        auto y = x;
        double lowest = 440.0;
        for (size_t at = 0; at < y.size(); at += 64)
        {
            if (at == (size_t) (1.0 * rate)) fx->setParam ("delay", 400.0f);
            float* p[1] { y.data() + at };
            fx->process (p, 1, (int) std::min<size_t> (64, y.size() - at));
        }
        for (double t = 1.0; t + 0.05 <= 2.0; t += 0.02)
            lowest = std::min (lowest, pitchOf (y, t, t + 0.05));
        const float step = biggestStep (y, (size_t) (0.9 * rate), y.size()), plain = biggestStep (y, (size_t) (0.5 * rate), (size_t) (0.9 * rate));
        check (lowest < 400.0 && std::abs (pitchOf (y, 2.6, 2.9) - 440.0) < 1.0 && step < plain * 1.5f,
               "deluxedelay: Delay turned from 200 to 400 ms while a note plays bends it down (to " + num (lowest) + " Hz) and back to pitch, with no click (biggest step "
                   + num (step) + ", the note alone " + num (plain) + ")");
    }

    // ---- Sync ----
    {
        auto fx = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 }, { "follow", 1.0 } });
        fx->setTempo (120.0);
        fx->reset();
        const double quarter = loudestAt (run (*fx, burst (1000.0, 0.01, 0.2, 0.8)), 0.05, 0.75) * 1000.0;

        auto slow = fresh ({ { "blend", 10.0 }, { "feedback", 0.0 }, { "follow", 1.0 } });
        slow->setTempo (50.0);
        slow->reset();
        const double halved = loudestAt (run (*slow, burst (1000.0, 0.01, 0.2, 0.8)), 0.05, 0.75) * 1000.0;
        check (std::abs (quarter - 502.5) < 4.0 && std::abs (halved - 302.5) < 4.0,
               "deluxedelay: with Sync on the echo lands on the note value (" + num (quarter) + " ms for a quarter note at 120), and a note value longer than the pedal holds is halved until it fits ("
                   + num (halved) + " ms at 50)");
    }
}

} // namespace gigrig::fx
