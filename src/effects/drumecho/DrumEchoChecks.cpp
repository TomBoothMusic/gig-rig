#include "DrumEcho.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>

// The drum echo's own checks: what its owner's booklet says of each control, held to figures. Where the four
// heads sit, the heads each of the Switch's twelve places picks, Echo (once), Rep (round again) and Swell (all
// four heard), Length of Swell from one echo to singing by itself, the one tone knob, the drum's weight, Sync,
// wear, and the stereo spread that leaves the mono sound alone. 28 Dec 2026.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    bool allFinite (const std::vector<float>& y)
    {
        for (float v : y) if (! std::isfinite (v)) return false;
        return true;
    }

    float biggestStep (const std::vector<float>& y, size_t from, size_t to)
    {
        float top = 0.0f;
        for (size_t i = std::max<size_t> (1, from); i < std::min (to, y.size()); ++i)
            top = std::max (top, std::abs (y[i] - y[i - 1]));
        return top;
    }

    struct Both { std::vector<float> mid, side; };

    Both runBoth (Effect& fx, const std::vector<float>& x)
    {
        Both b { x, std::vector<float> (x.size(), 0.0f) };
        for (size_t at = 0; at < x.size(); at += 64)
        {
            const int n = (int) std::min<size_t> (64, x.size() - at);
            float* p[1] { b.mid.data() + at };
            fx.process (p, 1, n);
            if (const float* s = fx.side())
                std::copy (s, s + n, b.side.begin() + (std::ptrdiff_t) at);
        }
        return b;
    }

    /** A fresh unit: the Switch by its number on the panel (1 to 12), the Selector, Length of Swell. */
    std::unique_ptr<Effect> fresh (int placeOnPanel, int selector = DrumEcho::echo, double lengthOfSwell = 0.0)
    {
        auto fx = makeEffect ("drumecho");
        fx->prepare (rate, 64);
        fx->setParam ("switch", (float) (placeOnPanel - 1));
        fx->setParam ("selector", (float) selector);
        fx->setParam ("swell", (float) lengthOfSwell);
        fx->setParam ("volume", 10.0f);
        fx->reset();
        return fx;
    }

    /** Two milliseconds of a 1 kHz tone, then silence. */
    std::vector<float> pluck (double seconds, double level = 0.3)
    {
        std::vector<float> x ((size_t) (seconds * rate), 0.0f);
        for (size_t i = 0; i < (size_t) (0.002 * rate); ++i)
            x[i] = (float) (level * std::sin (6.283185307179586 * 1000.0 * (double) i / rate));
        return x;
    }

    std::vector<float> note (double hz, double seconds, double level, double total)
    {
        auto x = sine (hz, seconds, level, rate);
        const size_t fade = (size_t) (0.005 * rate);
        for (size_t i = 0; i < fade && i < x.size(); ++i)
        {
            const float g = (float) i / (float) fade;
            x[i] *= g;
            x[x.size() - 1 - i] *= g;
        }
        x.resize ((size_t) (total * rate), 0.0f);
        return x;
    }

    std::vector<float> wetOf (const std::vector<float>& y, const std::vector<float>& x)
    {
        auto w = y;
        for (size_t i = 0; i < x.size(); ++i) w[i] -= x[i];
        return w;
    }

    double windowRms (const std::vector<float>& y, double from, double to)
    {
        const size_t a = (size_t) (from * rate), b = std::min (y.size(), (size_t) (to * rate));
        double s = 0.0;
        for (size_t i = a; i < b; ++i) s += (double) y[i] * y[i];
        return std::sqrt (s / (double) std::max<size_t> (1, b - a));
    }

    /** The loudest moment between two times: when (seconds) and how loud. */
    std::pair<double, float> loudest (const std::vector<float>& y, double from, double to)
    {
        size_t at = (size_t) (from * rate);
        float top = 0.0f;
        for (size_t i = at; i < std::min (y.size(), (size_t) (to * rate)); ++i)
            if (std::abs (y[i]) > top) { top = std::abs (y[i]); at = i; }
        return { (double) at / rate, top };
    }

    /** How loud the wet sound is in the 16 ms after a time (an echo of the pluck that lands there). */
    double echoAt (const std::vector<float>& wet, double seconds)
    {
        return windowRms (wet, seconds - 0.002, seconds + 0.014);
    }
}

void drumEchoChecks (const Check& check)
{
    const double one = 0.075;               // head 1 at the unit's own speed: the fourth head 300 ms round

    // ---- Where the four heads sit ----
    {
        const auto x = pluck (0.6);
        std::string where;
        bool right = true;
        for (int k = 0; k < DrumEcho::numHeads; ++k)
        {
            auto fx = fresh (k + 1);
            const auto at = loudest (wetOf (run (*fx, x), x), 0.03, 0.55);
            right = right && std::abs (at.first - one * (k + 1)) < 0.004;
            where += (k ? ", " : "") + num (at.first * 1000.0);
        }
        check (right, "drumecho: the four heads are evenly spaced round the drum: their echoes come after " + where + " ms (75, 150, 225 and 300 on the unit)");
    }

    // ---- The Switch's twelve places, on Echo: the heads picked are heard once and nothing goes round again ----
    {
        const auto x = pluck (1.3);
        std::string wrong;
        double later = 0.0;
        for (int place = 1; place <= 12; ++place)
        {
            auto fx = fresh (place, DrumEcho::echo, 10.0);          // Length of Swell fully up: on Echo it does nothing
            const auto w = wetOf (run (*fx, x), x);
            for (int k = 0; k < DrumEcho::numHeads; ++k)
                if ((echoAt (w, one * (k + 1)) > 0.3 * 0.7071 * 0.15) != DrumEcho::headPicked (place - 1, k))
                    wrong += " " + std::to_string (place) + "/head " + std::to_string (k + 1);
            later = std::max (later, windowRms (w, 0.34, 1.3));
        }
        check (wrong.empty() && later < 1.0e-4,
               "drumecho: on Echo each of the Switch's twelve places plays the heads the unit's table names, once, and nothing after the drum has gone round ("
               + (wrong.empty() ? std::string ("all twelve right") : "wrong:" + wrong) + ", " + num (db (later)) + " dB after)");
    }

    // ---- Rep: the heads picked go round again; Length of Swell from one echo to singing by itself ----
    {
        const auto x = pluck (3.0);
        auto none = fresh (4, DrumEcho::rep, 0.0), some = fresh (4, DrumEcho::rep, 5.0);
        const auto a = wetOf (run (*none, x), x), b = wetOf (run (*some, x), x);
        const double second = echoAt (b, 0.6) / echoAt (b, 0.3);
        check (echoAt (a, 0.6) < 1.0e-4 && second > 0.4 && second < 0.75 && echoAt (b, 2.4) < echoAt (b, 0.3) * 0.05,
               "drumecho: on Rep with Length of Swell at 0 there is one echo; at 5 each repeat is " + num (db (second)) + " dB under the last and they die away");

        auto sings = fresh (4, DrumEcho::rep, 9.0);
        const auto y = run (*sings, pluck (12.0));
        const double early = windowRms (y, 1.0, 2.0), late = windowRms (y, 10.0, 12.0);
        float top = 0.0f;
        for (float v : y) top = std::max (top, std::abs (v));
        check (late > early && late > 0.02 && top < 2.5f && allFinite (y),
               "drumecho: at Length of Swell 9 the unit sings by itself, as its booklet says a clean drum must (" + num (db (early)) + " dB after a second, "
               + num (db (late)) + " dB after ten), and never past " + num (top, 2));
    }

    // ---- Swell: all four heads are heard, the heads picked go round again ----
    {
        const auto x = pluck (2.0);
        auto fx = fresh (1, DrumEcho::swell, 6.0);
        const auto w = wetOf (run (*fx, x), x);
        bool all = true;
        for (int k = 0; k < DrumEcho::numHeads; ++k)
            all = all && echoAt (w, one * (k + 1)) > 0.3 * 0.7071 * 0.15;
        // Fed back from head 1 alone, the echoes fill in every 75 ms: far more of them in the second after than Rep gives.
        auto repeat = fresh (4, DrumEcho::rep, 6.0);
        const auto r = wetOf (run (*repeat, x), x);
        int swellHits = 0, repHits = 0;
        for (int k = 5; k <= 16; ++k)
        {
            swellHits += echoAt (w, one * k) > 0.002 ? 1 : 0;
            repHits += echoAt (r, one * k) > 0.002 ? 1 : 0;
        }
        check (all && swellHits >= 10 && repHits <= 4,
               "drumecho: on Swell all four heads are heard whatever the Switch says and the heads picked go round again: " + std::to_string (swellHits)
               + " of the next twelve head places sound at Switch 1 (Rep on head 4 fills " + std::to_string (repHits) + ")");
    }

    // ---- Volume at 0 and Mix at 0 leave the sound untouched ----
    {
        const auto x = sine (330.0, 0.6, 0.3, rate);
        auto quiet = fresh (12, DrumEcho::rep, 5.0);
        quiet->setParam ("volume", 0.0f);
        quiet->reset();
        auto dry = fresh (12, DrumEcho::rep, 5.0);
        dry->setParam ("mix", 0.0f);
        dry->reset();
        const auto a = wetOf (run (*quiet, x), x), b = wetOf (run (*dry, x), x);
        check (windowRms (a, 0.0, 0.6) == 0.0 && windowRms (b, 0.0, 0.6) == 0.0, "drumecho: with Volume at 0, or Mix at 0, the sound passes untouched to the last sample");
    }

    // ---- Bass/Treble: one knob, on the echo only ----
    {
        auto level = [] (double hz, float knob)
        {
            auto fx = fresh (1);
            fx->setParam ("tone", knob);
            fx->reset();
            const auto x = note (hz, 0.05, 0.1, 0.3);
            return windowRms (wetOf (run (*fx, x), x), 0.085, 0.115);
        };
        const double lowDark = db (level (120.0, 0.0) / level (120.0, 5.0)), lowBright = db (level (120.0, 10.0) / level (120.0, 5.0));
        const double highDark = db (level (4000.0, 0.0) / level (4000.0, 5.0)), highBright = db (level (4000.0, 10.0) / level (4000.0, 5.0));
        check (highDark < -6.0 && highBright > 6.0 && lowDark > 2.0 && lowBright < -2.0,
               "drumecho: Bass/Treble is one knob: fully left the echo's 4 kHz moves " + num (highDark) + " dB and its 120 Hz " + num (lowDark) + " dB; fully right "
               + num (highBright) + " and " + num (lowBright) + " dB");
    }

    // ---- The drum's weight: a change of Delay bends the pitch and never clicks; Sync puts the last head on the note ----
    {
        auto fx = fresh (4);
        const auto x = sine (440.0, 2.0, 0.2, rate);
        const std::vector<float> a (x.begin(), x.begin() + (std::ptrdiff_t) (1.0 * rate)), b (x.begin() + (std::ptrdiff_t) (1.0 * rate), x.end());
        run (*fx, a);
        fx->setParam ("time", 600.0f);
        const auto w = wetOf (run (*fx, b), b);
        double crossings = 0.0;
        const size_t from = (size_t) (0.1 * rate), to = (size_t) (0.4 * rate);
        for (size_t i = from + 1; i < to; ++i)
            crossings += (w[i - 1] < 0.0f) != (w[i] < 0.0f) ? 1.0 : 0.0;
        const double hz = crossings / 2.0 / 0.3;
        check (hz < 425.0 && hz > 150.0 && biggestStep (w, 0, w.size()) < 0.05f,
               "drumecho: slowing the drum plays what is on it lower while it slows (" + num (hz, 0) + " Hz from a 440 Hz note) with no click");

        auto synced = fresh (6);                    // heads 2 and 3
        synced->setTempo (120.0);
        synced->setParam ("follow", 1.0f);
        synced->setParam ("division", 0.0f);
        synced->reset();
        const auto p = pluck (0.8);
        const auto s = wetOf (run (*synced, p), p);
        const double beat = sync::beats (0) * 60.0 / 120.0;
        check (echoAt (s, beat) > 0.01 && echoAt (s, beat * 2.0 / 3.0) > 0.01 && echoAt (s, beat / 3.0) < 1.0e-4,
               "drumecho: with Sync on, the drum's speed puts the LAST head picked on the note value (Switch 6 at 120: head 3 at " + num (beat * 1000.0, 0) + " ms, head 2 two thirds of that)");
    }

    // ---- Drum and Input Control: wear darkens and dirties the echo; Input changes its warmth and not its loudness ----
    {
        auto top = [] (float drum)
        {
            auto fx = fresh (1);
            fx->setParam ("drum", drum);
            fx->reset();
            const auto x = note (5000.0, 0.05, 0.1, 0.3);
            return windowRms (wetOf (run (*fx, x), x), 0.085, 0.115);
        };
        const double worn = db (top (2.0f) / top (0.0f));

        auto loud = [] (float input)
        {
            auto fx = fresh (1);
            fx->setParam ("input", input);
            fx->reset();
            const auto x = note (220.0, 0.05, 0.05, 0.3);
            return windowRms (wetOf (run (*fx, x), x), 0.085, 0.115);
        };
        const double pushed = db (loud (10.0f) / loud (5.0f));
        check (worn < -4.0 && std::abs (pushed) < 1.5,
               "drumecho: an Old drum's echo has " + num (worn) + " dB less at 5 kHz than a New one's; Input Control at 10 changes a quiet note's echo by only " + num (pushed) + " dB");
    }

    // ---- Width: repeats fall left and right, and the two sides together are the mono echo ----
    {
        const auto x = pluck (1.2);
        auto mono = fresh (4, DrumEcho::rep, 5.0), wide = fresh (4, DrumEcho::rep, 5.0);
        wide->setParam ("width", 10.0f);
        wide->reset();
        const auto m = runBoth (*mono, x), w = runBoth (*wide, x);
        double differ = 0.0, sideAtZero = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            differ = std::max (differ, (double) std::abs (m.mid[i] - w.mid[i]));
            sideAtZero = std::max (sideAtZero, (double) std::abs (m.side[i]));
        }
        std::vector<float> left (x.size()), right (x.size());
        for (size_t i = 0; i < x.size(); ++i)
        {
            left[i] = w.mid[i] - x[i] + w.side[i];
            right[i] = w.mid[i] - x[i] - w.side[i];
        }
        const double first = db (echoAt (left, 0.3) / std::max (1.0e-9, echoAt (right, 0.3))), second = db (echoAt (left, 0.6) / std::max (1.0e-9, echoAt (right, 0.6)));
        check (differ == 0.0 && sideAtZero == 0.0 && first > 20.0 && second < -20.0,
               "drumecho: Width at 10 puts the first repeat on the left (" + num (first, 0) + " dB) and the second on the right (" + num (second, 0)
               + " dB), and the two sides together are the mono echo to the last sample; Width at 0 makes no side signal");
    }
}

} // namespace gigrig::fx
