#include "TapeEcho.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>

// The three-head tape echo's own checks: what its owner's manual says of each control, held to figures.
// Where the heads sit, which heads each place of the MODE SELECTOR plays, the reverb only where the manual
// has it, INTENSITY from one echo to singing by itself, BASS and TREBLE on the echo alone, the motor's weight,
// Sync, the tape's age, and the stereo spread that leaves the mono sound alone. 28 Dec 2026.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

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

    /** A fresh machine: mode by its number on the panel (1 to 12), Intensity 0 so each head gives one echo. */
    std::unique_ptr<Effect> fresh (int modeOnPanel, double repeatRate = 5.0, double intensity = 0.0)
    {
        auto fx = makeEffect ("tapeecho");
        fx->prepare (rate, 64);
        fx->setParam ("mode", (float) (modeOnPanel - 1));
        fx->setParam ("rate", (float) repeatRate);
        fx->setParam ("intensity", (float) intensity);
        fx->setParam ("echo", 10.0f);
        fx->setParam ("reverb", 10.0f);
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

void tapeEchoChecks (const Check& check)
{
    const double one = TapeEcho::headOneSeconds (5.0);              // head 1 at the middle of REPEAT RATE

    // ---- Where the heads sit, and REPEAT RATE's two ends ----
    {
        const auto x = pluck (0.7);
        auto slow = fresh (1, 0.0), fast = fresh (1, 10.0);
        const auto a = loudest (wetOf (run (*slow, x), x), 0.03, 0.6), b = loudest (wetOf (run (*fast, x), x), 0.03, 0.6);
        check (std::abs (a.first - 0.177) < 0.004 && std::abs (b.first - 0.069) < 0.004,
               "tapeecho: head 1's echo comes after " + num (a.first * 1000.0) + " ms with Repeat Rate fully down and " + num (b.first * 1000.0) + " ms fully up (177 and 69 on the machine)");

        auto two = fresh (2), three = fresh (3);
        const auto c = loudest (wetOf (run (*two, x), x), 0.03, 0.6), d = loudest (wetOf (run (*three, x), x), 0.03, 0.6);
        check (std::abs (c.first - one * 1.9) < 0.004 && std::abs (d.first - one * 2.75) < 0.004,
               "tapeecho: head 2 is 1.9 times as far along the tape as head 1 and head 3 2.75 times (" + num (c.first * 1000.0) + " and " + num (d.first * 1000.0) + " ms at Repeat Rate 5)");
    }

    // ---- The MODE SELECTOR: the heads and the reverb each of its twelve places plays ----
    {
        const auto x = pluck (1.2);
        std::string wrong;

        for (int mode = 1; mode <= 12; ++mode)
        {
            auto fx = fresh (mode);
            const auto w = wetOf (run (*fx, x), x);
            const double ref = 0.3 * 0.7071 * 0.2;      // an echo this loud or more is a head playing
            for (int k = 0; k < TapeEcho::numHeads; ++k)
            {
                // With the reverb in, the springs are sounding too: a head's echo still stands well clear of them.
                const bool heard = echoAt (w, one * TapeEcho::headRatio[k]) > ref;
                if (heard != TapeEcho::headPlays (mode - 1, k))
                    wrong += " mode " + std::to_string (mode) + " head " + std::to_string (k + 1);
            }

            // The springs ring on long after the last head; with no reverb there is nothing after it.
            const double late = windowRms (w, 0.6, 1.0);
            if ((late > 1.0e-4) != TapeEcho::reverbIn (mode - 1))
                wrong += " mode " + std::to_string (mode) + " reverb (" + num (db (late)) + " dB)";
        }

        check (wrong.empty(), "tapeecho: the Mode Selector's twelve places play the heads and the reverb the machine's table gives them"
                              + (wrong.empty() ? std::string() : ": WRONG for" + wrong));

        auto dry = fresh (12);
        dry->setParam ("reverb", 0.0f);
        dry->reset();
        const auto y = run (*dry, x);
        double worst = 0.0;
        for (size_t i = 0; i < x.size(); ++i) worst = std::max (worst, (double) std::abs (y[i] - x[i]));
        check (worst == 0.0, "tapeecho: on Reverb only with Reverb Volume at 0 the sound passes untouched, to the last sample");
    }

    // ---- ECHO VOLUME and Mix at 0: the sound exactly as it was ----
    {
        const auto x = note (220.0, 0.3, 0.5, 1.0);
        auto none = fresh (4, 5.0, 5.0), mixed = fresh (11, 5.0, 5.0);
        none->setParam ("echo", 0.0f);
        mixed->setParam ("mix", 0.0f);
        mixed->setParam ("width", 10.0f);
        none->reset(); mixed->reset();
        const auto a = run (*none, x);
        const auto b = runBoth (*mixed, x);
        double worst = 0.0, sideTop = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            worst = std::max ({ worst, (double) std::abs (a[i] - x[i]), (double) std::abs (b.mid[i] - x[i]) });
            sideTop = std::max (sideTop, (double) std::abs (b.side[i]));
        }
        check (worst == 0.0 && sideTop == 0.0, "tapeecho: with Echo Volume at 0, or Mix at 0, the sound passes untouched to the last sample and nothing is sent to the sides");
    }

    // ---- INTENSITY: one echo, repeats that die away, and past 7 it sings by itself and stays in hand ----
    {
        const auto x = pluck (4.0);
        const double t = one * 1.9;
        auto single = fresh (2, 5.0, 0.0), some = fresh (2, 5.0, 4.0);
        const auto a = wetOf (run (*single, x), x), b = wetOf (run (*some, x), x);
        check (echoAt (a, t) > 0.01 && db (echoAt (a, 2.0 * t) / echoAt (a, t)) < -50.0,
               "tapeecho: with Intensity at 0 there is one echo and no second (" + num (db (echoAt (a, 2.0 * t) / echoAt (a, t))) + " dB)");
        const double step = db (echoAt (b, 2.0 * t) / echoAt (b, t)), step2 = db (echoAt (b, 3.0 * t) / echoAt (b, 2.0 * t));
        check (step < -2.0 && step > -9.0 && step2 < -2.0, "tapeecho: at Intensity 4 each repeat is quieter than the last (" + num (step) + " dB, then " + num (step2) + " dB)");

        auto full = fresh (2, 5.0, 10.0);
        auto loud = note (220.0, 0.5, 0.9, 10.0);
        const auto r = run (*full, loud);
        bool finite = true;
        float top = 0.0f;
        for (float v : r) { finite = finite && std::isfinite (v); top = std::max (top, std::abs (v)); }
        const double early = windowRms (r, 1.0, 2.0), late = windowRms (r, 8.5, 9.5);
        check (finite && top < 3.2f && late > 0.05 && late < 2.2,
               "tapeecho: with Intensity at 10 the machine sings by itself and stays in hand (still " + num (db (late)) + " dB nine seconds after the note, "
               + num (db (early)) + " dB after one; peak " + num (db (top)) + " dB)");

        auto six = fresh (2, 5.0, 6.0);
        const auto s = wetOf (run (*six, note (220.0, 0.3, 0.3, 10.0)), note (220.0, 0.3, 0.3, 10.0));
        check (windowRms (s, 8.5, 9.5) < 0.1 * windowRms (s, 1.0, 2.0), "tapeecho: at Intensity 6 the repeats still die away (" + num (db (windowRms (s, 8.5, 9.5) / windowRms (s, 1.0, 2.0))) + " dB over eight seconds)");
    }

    // ---- BASS and TREBLE: flat at 5, on the echo only ----
    {
        const double t = one;
        auto level = [t] (double hz, const char* id, float v)
        {
            auto fx = fresh (1);
            fx->setParam (id, v);
            fx->reset();
            const auto x = note (hz, 0.08, 0.2, 0.5);
            const auto w = wetOf (run (*fx, x), x);
            return windowRms (w, t + 0.02, t + 0.07);
        };
        const double bassUp = db (level (80.0, "bass", 10.0f) / level (80.0, "bass", 5.0f)), bassDown = db (level (80.0, "bass", 0.0f) / level (80.0, "bass", 5.0f));
        const double trebleUp = db (level (8000.0, "treble", 10.0f) / level (8000.0, "treble", 5.0f)), trebleDown = db (level (8000.0, "treble", 0.0f) / level (8000.0, "treble", 5.0f));
        const double mid = db (level (700.0, "bass", 10.0f) / level (700.0, "bass", 5.0f)) , mid2 = db (level (700.0, "treble", 10.0f) / level (700.0, "treble", 5.0f));
        check (bassUp > 6.0 && bassDown < -6.0 && trebleUp > 5.0 && trebleDown < -5.0 && std::abs (mid) < 1.5 && std::abs (mid2) < 1.5,
               "tapeecho: Bass moves the echo's 80 Hz " + num (bassDown) + " to +" + num (bassUp) + " dB and Treble its 8 kHz " + num (trebleDown) + " to +" + num (trebleUp)
               + " dB, and neither moves 700 Hz (" + num (mid, 2) + ", " + num (mid2, 2) + " dB)");
    }

    // ---- The motor has weight: a turn of REPEAT RATE bends the pitch of what is on the tape, with no jump ----
    {
        auto fx = fresh (1, 2.0);
        const auto x = sine (440.0, 2.0, 0.3, rate);
        auto first = run (*fx, std::vector<float> (x.begin(), x.begin() + (std::ptrdiff_t) rate));
        fx->setParam ("rate", 8.0f);
        const auto second = run (*fx, std::vector<float> (x.begin() + (std::ptrdiff_t) rate, x.end()));
        const std::vector<float> xs (x.begin() + (std::ptrdiff_t) rate, x.end());
        const auto w = wetOf (second, xs);
        // While the tape speeds up, the echo of a steady 440 Hz note is sharp: count its swings over 100 ms.
        int crossings = 0;
        for (size_t i = (size_t) (0.05 * rate); i < (size_t) (0.15 * rate); ++i)
            crossings += (w[i - 1] < 0.0f && w[i] >= 0.0f) ? 1 : 0;
        const double hz = crossings / 0.1;
        float jump = 0.0f;
        for (size_t i = 1; i < w.size(); ++i) jump = std::max (jump, std::abs (w[i] - w[i - 1]));
        check (hz > 470.0 && hz < 660.0 && jump < 0.05f,
               "tapeecho: turning Repeat Rate up bends the echo sharp while the motor catches up (a 440 Hz note comes back at " + num (hz, 0) + " Hz) with no jump in the sound");
    }

    // ---- Sync: the last head heard lands on the note value ----
    {
        const auto x = pluck (0.9);
        auto fx = fresh (2);
        fx->setParam ("follow", 1.0f);
        fx->setParam ("division", 0.0f);        // 1/4
        fx->setTempo (120.0);
        fx->reset();
        const auto a = loudest (wetOf (run (*fx, x), x), 0.05, 0.8);

        auto both = fresh (4);
        both->setParam ("follow", 1.0f);
        both->setParam ("division", 1.0f);      // dotted 1/8 = 375 ms
        both->setTempo (120.0);
        both->reset();
        const auto w = wetOf (run (*both, x), x);
        const auto last = loudest (w, 0.33, 0.6), firstOne = loudest (w, 0.05, 0.32);
        check (std::abs (a.first - 0.5) < 0.004 && std::abs (last.first - 0.375) < 0.004 && std::abs (firstOne.first - 0.375 * 1.9 / 2.75) < 0.004,
               "tapeecho: with Sync at 120 bpm head 2 alone lands on the 1/4 note (" + num (a.first * 1000.0) + " ms), and in mode 4 head 3 lands on the dotted 1/8 ("
               + num (last.first * 1000.0) + " ms) with head 2 before it (" + num (firstOne.first * 1000.0) + " ms)");

        auto noTempo = fresh (2);
        noTempo->setParam ("follow", 1.0f);
        noTempo->setTempo (0.0);
        noTempo->reset();
        const auto u = loudest (wetOf (run (*noTempo, x), x), 0.05, 0.8);
        check (std::abs (u.first - one * 1.9) < 0.004, "tapeecho: with no tempo known yet Sync leaves the tape at Repeat Rate's speed (" + num (u.first * 1000.0) + " ms)");
    }

    // ---- Tape: an old tape is darker and dirtier; Input hits the tape harder without making the echo louder ----
    {
        auto top = [] (float tape)
        {
            auto fx = fresh (1);
            fx->setParam ("tape", tape);
            fx->reset();
            const auto x = note (4000.0, 0.08, 0.1, 0.5);
            return windowRms (wetOf (run (*fx, x), x), 0.13, 0.18);
        };
        const double darker = db (top (2.0f) / top (0.0f));

        auto dirt = [] (float input, float tape)
        {
            auto fx = fresh (1);
            fx->setParam ("input", input);
            fx->setParam ("tape", tape);
            fx->reset();
            const auto x = note (300.0, 0.3, 0.25, 0.6);
            const auto w = wetOf (run (*fx, x), x);
            const size_t from = (size_t) (0.2 * rate);
            const std::vector<float> part (w.begin(), w.begin() + (std::ptrdiff_t) (0.38 * rate));
            return std::pair<double, double> { strength (part, from, 900.0, rate) / strength (part, from, 300.0, rate), strength (part, from, 300.0, rate) };
        };
        const auto soft = dirt (5.0f, 0.0f), hard = dirt (10.0f, 0.0f), old = dirt (5.0f, 2.0f);
        check (darker < -3.0 && db (hard.first / soft.first) > 10.0 && std::abs (db (hard.second / soft.second)) < 4.0 && old.first > soft.first * 1.5,
               "tapeecho: an Old tape gives back " + num (-darker) + " dB less of a 4 kHz note than a New one and more dirt; Input at 10 puts "
               + num (db (hard.first / soft.first)) + " dB more third harmonic on the echo and moves its level " + num (db (hard.second / soft.second)) + " dB");
    }

    // ---- Width: the mono sound is the same to the last sample; echoes fall left, then right ----
    {
        const auto x = pluck (1.0);
        auto mono = fresh (2, 5.0, 6.0), wide = fresh (2, 5.0, 6.0);
        wide->setParam ("width", 10.0f);
        wide->reset();
        const auto a = runBoth (*mono, x), b = runBoth (*wide, x);
        double worst = 0.0, monoSide = 0.0;
        for (size_t i = 0; i < x.size(); ++i) { worst = std::max (worst, (double) std::abs (a.mid[i] - b.mid[i])); monoSide = std::max (monoSide, (double) std::abs (a.side[i])); }

        const double t = one * 1.9;
        auto sides = [&] (double at)
        {
            double l = 0.0, r = 0.0;
            for (size_t i = (size_t) ((at - 0.002) * rate); i < (size_t) ((at + 0.014) * rate); ++i)
            {
                const double m = b.mid[i] - x[i], s = b.side[i];
                l += (m + s) * (m + s); r += (m - s) * (m - s);
            }
            return db (std::sqrt (l / std::max (r, 1.0e-20)));
        };
        const double first = sides (t), second = sides (2.0 * t);
        check (worst == 0.0 && monoSide == 0.0 && first > 30.0 && second < -30.0,
               "tapeecho: with Width at 10 the first echo is on the left (" + num (first) + " dB over the right), the second on the right (" + num (-second)
               + " dB over the left), and the two sides together are the Width 0 sound to the last sample");

        auto springsWide = fresh (12);
        springsWide->setParam ("width", 10.0f);
        springsWide->reset();
        const auto c = runBoth (*springsWide, x);
        check (windowRms (c.side, 0.1, 0.8) > 0.2 * windowRms (wetOf (c.mid, x), 0.1, 0.8), "tapeecho: and the springs spread to the sides too");
    }

    // ---- Out of use, the springs cost nothing more once they have rung out: the modes without reverb give the same echo ----
    {
        const auto x = pluck (0.6);
        auto plain = fresh (1), withSprings = fresh (5);
        withSprings->setParam ("reverb", 0.0f);
        withSprings->reset();
        const auto a = run (*plain, x), b = run (*withSprings, x);
        double worst = 0.0;
        for (size_t i = 0; i < x.size(); ++i) worst = std::max (worst, (double) std::abs (a[i] - b[i]));
        check (worst == 0.0, "tapeecho: mode 5 with Reverb Volume at 0 is mode 1, sample for sample");
    }
}

} // namespace gigrig::fx
