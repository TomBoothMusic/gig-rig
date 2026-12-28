#include "ClassicReverb.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>
#include <random>

// The classic digital reverb's own checks (the standard ones in EffectChecks.cpp run on it too). Written with it, 27 Dec 2026.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double rate = 96000.0;

    std::vector<float> noise (double seconds, double level, int seed = 1)
    {
        std::mt19937 g ((unsigned) seed);
        std::normal_distribution<float> d (0.0f, (float) level);
        std::vector<float> v ((size_t) (seconds * rate));
        for (auto& x : v) x = d (g);
        return v;
    }

    /** The effect's sound with the dry sound taken away. */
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

    /** Seconds from 'start' until the sound in 10 ms windows has fallen 60 dB under its first window. */
    double ringSeconds (const std::vector<float>& y, double start)
    {
        const double ref = windowRms (y, start, start + 0.01);
        for (double t = start; t + 0.01 < (double) y.size() / rate; t += 0.01)
            if (windowRms (y, t, t + 0.01) < ref * 1.0e-3)
                return t - start;
        return 99.0;
    }

    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    /** When the wet sound of a click first gets within 40 dB of its loudest, in seconds. */
    double firstArrival (Effect& fx)
    {
        fx.reset();
        std::vector<float> x ((size_t) (0.5 * rate), 0.0f);
        x[0] = 0.5f;
        const auto y = wetOf (fx, x);
        float top = 0.0f;
        for (float v : y) top = std::max (top, std::abs (v));
        for (size_t i = 0; i < y.size(); ++i)
            if (std::abs (y[i]) > top * 0.01f)
                return (double) i / rate;
        return 99.0;
    }

    /** Runs the effect in blocks of 64 and gives its two sides: the sound through the chain plus and minus its side signal (Width). */
    struct Sides { std::vector<float> left, right, mid; bool any = false; };
    Sides sidesOf (Effect& fx, const std::vector<float>& x)
    {
        Sides s;
        s.mid = x;
        s.left.resize (x.size());
        s.right.resize (x.size());

        for (size_t at = 0; at < x.size(); at += 64)
        {
            const int n = (int) std::min<size_t> (64, x.size() - at);
            float* p = s.mid.data() + at;
            fx.process (&p, 1, n);
            const float* sd = fx.side();
            s.any = s.any || sd != nullptr;

            for (int i = 0; i < n; ++i)
            {
                s.left[at + (size_t) i] = p[i] + (sd != nullptr ? sd[i] : 0.0f);
                s.right[at + (size_t) i] = p[i] - (sd != nullptr ? sd[i] : 0.0f);
            }
        }

        return s;
    }

    /** Bass and Mid at one time, everything else where it starts. */
    std::unique_ptr<Effect> fresh (float mid = 2.2f, float bass = 2.2f)
    {
        auto fx = makeEffect ("classicverb");
        fx->prepare (rate, 64);
        fx->setParam ("reverb", 10.0f);
        fx->setParam ("mid", mid);
        fx->setParam ("bass", bass);
        fx->reset();
        return fx;
    }
}

void classicReverbChecks (const Check& check)
{
    // ---- Mid is the tail's time in real seconds, near enough, in every program ----
    {
        const auto ring = [&] (int program, float mid)
        {
            auto fx = fresh (mid, mid);
            fx->setParam ("program", (float) program);
            fx->setParam ("treble", 10900.0f);
            fx->reset();
            auto x = noise (0.3, 0.1);
            x.resize ((size_t) ((mid * 1.6 + 1.0) * rate), 0.0f);
            return ringSeconds (wetOf (*fx, x), 0.33);
        };

        std::string said;
        bool fine = true;
        for (int p = 0; p < ClassicReverb::reverbPrograms; ++p)
        {
            const double t = ring (p, 2.2f);
            fine = fine && t > 2.2 * 0.6 && t < 2.2 * 1.3;
            said += (p > 0 ? ", " : "") + num (t, 2);
        }
        const double shortRing = ring (0, 0.8f), longRing = ring (0, 6.0f);
        check (fine && shortRing < 1.3 && longRing > 4.2,
               "classicverb: Mid is the tail's time in seconds (2.2 s rings " + said + " s in the eight programs; 0.8 and 6 s ring "
               + num (shortRing, 2) + " and " + num (longRing, 2) + " s)");
    }

    // ---- Split decay: with Bass longer than Mid a low note rings longer than a high one, and the other way round ----
    {
        const auto ringAt = [&] (double hz, float bass, float mid)
        {
            auto fx = fresh (mid, bass);
            fx->setParam ("xover", 500.0f);
            fx->setParam ("treble", 10900.0f);
            fx->reset();
            auto x = sine (hz, 0.4, 0.2, rate);
            x.resize ((size_t) 9.0 * (size_t) rate, 0.0f);
            return ringSeconds (wetOf (*fx, x), 0.42);
        };
        const double lowLong = ringAt (90.0, 5.0f, 1.2f), lowShort = ringAt (90.0, 1.2f, 5.0f);
        const double highLong = ringAt (2000.0, 1.2f, 5.0f), highShort = ringAt (2000.0, 5.0f, 1.2f);
        check (lowLong > lowShort * 2.0 && highLong > highShort * 2.0,
               "classicverb: Bass and Mid ring apart round Xover (a 90 Hz note rings " + num (lowLong, 2) + " s with Bass 5 s and " + num (lowShort, 2)
               + " s with Bass 1.2 s; a 2 kHz note " + num (highLong, 2) + " s with Mid 5 s and " + num (highShort, 2) + " s with Mid 1.2 s)");
    }

    // ---- Treble: the highs die sooner the lower it is set ----
    {
        const auto highRing = [&] (float treble)
        {
            auto fx = fresh (3.0f, 3.0f);
            fx->setParam ("treble", treble);
            fx->setParam ("vintage", 0.0f);
            fx->reset();
            auto x = sine (6000.0, 0.4, 0.2, rate);
            x.resize ((size_t) 6 * (size_t) rate, 0.0f);
            return ringSeconds (wetOf (*fx, x), 0.42);
        };
        const double dark = highRing (1500.0f), open = highRing (10900.0f);
        check (dark < open * 0.5, "classicverb: Treble low makes the highs die sooner (a 6 kHz note rings " + num (dark, 2) + " s at 1.5 kHz and " + num (open, 2) + " s at 10.9 kHz)");
    }

    // ---- how loud: at its starting setting well under the sound, and about level with it at Mix 10 ----
    {
        const auto wetDb = [&] (float mix)
        {
            auto fx = makeEffect ("classicverb");
            fx->prepare (rate, 64);
            fx->setParam ("reverb", mix);
            fx->setParam ("decayopt", 0.0f);                  // the level at the times set; Decay Opt's hold-back has its own check
            fx->reset();
            const auto x = noise (4.0, 0.1, 3);
            const auto y = wetOf (*fx, x);
            return db (windowRms (y, 3.0, 4.0) / windowRms (x, 3.0, 4.0));
        };
        const double start = wetDb (3.0f), full = wetDb (10.0f);
        check (start > -20.0 && start < -9.0 && full > -7.0 && full < 2.0,
               "classicverb: the reverb is " + num (start) + " dB under the sound at its starting setting and " + num (full) + " dB at Mix 10");

        auto fx = makeEffect ("classicverb");
        fx->prepare (rate, 64);
        fx->setParam ("reverb", 0.0f);
        fx->reset();
        const auto x = sine (196.0, 0.6, 0.1, rate);
        const auto y = run (*fx, x);
        double diff = 0.0;
        for (size_t i = 0; i < x.size(); ++i) diff = std::max (diff, (double) std::abs (y[i] - x[i]));
        check (diff == 0.0, "classicverb: Mix at 0 leaves the sound exactly as it was");
    }

    // ---- Pre: nothing of the reverb comes before it ----
    {
        auto fx = fresh();
        fx->setParam ("predelay", 120.0f);
        const double arrives = firstArrival (*fx);
        fx->setParam ("predelay", 0.0f);
        const double straight = firstArrival (*fx);
        check (arrives > 0.120 && arrives < 0.135 && straight < 0.015,
               "classicverb: with Pre at 120 ms the reverb starts " + num (arrives * 1000.0) + " ms after the sound (" + num (straight * 1000.0) + " ms at 0)");
    }

    // ---- Depth: at 0 the first 60 ms are much stronger against the tail than at 71 (close, then far) ----
    {
        const auto firstShare = [&] (float depth)
        {
            auto fx = fresh();
            fx->setParam ("depth", depth);
            fx->setParam ("predelay", 0.0f);
            fx->reset();
            std::vector<float> x ((size_t) (1.0 * rate), 0.0f);
            x[0] = 0.5f;
            const auto y = wetOf (*fx, x);
            return windowRms (y, 0.0, 0.06) / windowRms (y, 0.3, 0.6);
        };
        const double close = firstShare (0.0f), far = firstShare (71.0f);
        check (close > far * 1.4, "classicverb: Depth moves the sound away (the first 60 ms against the tail are " + num (db (close / far)) + " dB stronger at 0 than at 71)");
    }

    // ---- the programs differ: a small room's echoes come back sooner than a large hall's ----
    {
        check (ClassicReverb::sizeOf (6) < ClassicReverb::sizeOf (0) && ClassicReverb::sizeOf (0) < ClassicReverb::sizeOf (2),
               "classicverb: Room is smaller than Small hall B, which is smaller than Large hall B");

        const auto density = [&] (int program)
        {
            auto fx = fresh();
            fx->setParam ("program", (float) program);
            fx->setParam ("predelay", 0.0f);
            fx->reset();
            std::vector<float> x ((size_t) (0.6 * rate), 0.0f);
            x[0] = 0.5f;
            const auto y = wetOf (*fx, x);
            // How spiky the tail is between 150 and 400 ms: its loudest sample against its average (a dense tail is smooth).
            const double avg = windowRms (y, 0.15, 0.4);
            float top = 0.0f;
            for (size_t i = (size_t) (0.15 * rate); i < (size_t) (0.4 * rate); ++i) top = std::max (top, std::abs (y[i]));
            return db (top / std::max (avg, 1.0e-12));
        };
        const double big = density (2), room = density (6);
        check (room < big, "classicverb: a Room's tail is denser than a Large hall's (peaks " + num (room) + " dB over its average against " + num (big) + " dB)");
    }

    // ---- a change of program while it rings: the tail fades out and back in, never a burst ----
    {
        auto fx = fresh();
        auto x = noise (0.5, 0.1, 5);
        x.resize ((size_t) (1.0 * rate), 0.0f);
        auto y = run (*fx, std::vector<float> (x.begin(), x.begin() + (long) (0.7 * rate)));
        fx->setParam ("program", 2.0f);
        const auto after = run (*fx, std::vector<float> (x.begin() + (long) (0.7 * rate), x.end()));
        y.insert (y.end(), after.begin(), after.end());
        float before = 0.0f, during = 0.0f;
        for (size_t i = (size_t) (0.5 * rate); i < (size_t) (0.7 * rate); ++i) before = std::max (before, std::abs (y[i]));
        for (size_t i = (size_t) (0.7 * rate); i < y.size(); ++i) during = std::max (during, std::abs (y[i]));
        check (during <= before && during > 0.0f, "classicverb: a change of program while it rings fades the tail round it (loudest after the change "
                                                  + num (db (during / before)) + " dB against just before)");
    }

    // ---- Freeze: the tail holds, nothing new goes in; let go, it dies away ----
    {
        const auto x = noise (0.5, 0.1, 9);
        const auto gap = std::vector<float> ((size_t) (0.1 * rate), 0.0f);
        const auto tone = sine (440.0, 3.0, 0.3, rate);          // played while frozen: must not get in
        auto fx = fresh (1.5f, 1.5f), quiet = fresh (1.5f, 1.5f);
        for (auto* f : { fx.get(), quiet.get() })
        {
            wetOf (*f, x);
            f->setParam ("freeze", 1.0f);
            wetOf (*f, gap);
        }
        const auto held = wetOf (*fx, tone);
        const auto heldQuiet = wetOf (*quiet, std::vector<float> (tone.size(), 0.0f));
        fx->setParam ("freeze", 0.0f);
        const auto after = wetOf (*fx, std::vector<float> ((size_t) (4.0 * rate), 0.0f));
        const double early = windowRms (held, 0.2, 0.5), late = windowRms (held, 2.5, 2.9);
        double leak = 0.0;
        for (size_t i = 0; i < held.size(); ++i) leak = std::max (leak, (double) std::abs (held[i] - heldQuiet[i]));
        check (std::abs (db (late / early)) < 1.5 && windowRms (after, 3.5, 3.9) < late * 0.01 && leak < 1.0e-6,
               "classicverb: Freeze holds the tail (" + num (db (late / early), 2) + " dB over 2.5 s), lets nothing new in (" + num (db (leak)) + " dB) and dies away once let go");
    }

    // ---- Vintage: the old converters' grit and 10 kHz top; off is clean ----
    {
        const auto topShare = [&] (bool vintage)
        {
            auto fx = fresh();
            fx->setParam ("vintage", vintage ? 1.0f : 0.0f);
            fx->setParam ("treble", 10900.0f);
            fx->setParam ("program", 1.0f);                  // the bright plate
            fx->reset();
            const auto y = wetOf (*fx, noise (2.0, 0.1, 11));
            // A steep high-pass (four in a row): one alone lets so much under 13 kHz through that it reads the 8 to 10 kHz
            // the unit does carry, and no top cut could show.
            Biquad hp[4];
            for (auto& h : hp) h.highPass (rate, 13000.0);
            double hi = 0.0, all = 0.0;
            for (size_t i = (size_t) rate; i < y.size(); ++i)
            {
                double v = y[i];
                for (auto& h : hp) v = h.run ((float) v, 0);
                hi += v * v;
                all += (double) y[i] * y[i];
            }
            return db (std::sqrt (hi / all));
        };
        const double old = topShare (true), clean = topShare (false);
        check (old < clean - 12.0, "classicverb: Vintage takes the top off over 10 kHz (the part over 13 kHz is " + num (old) + " dB of the reverb on, " + num (clean) + " dB off)");
    }

    // ---- Width: 0 is mono with no side signal; up, the sides differ and together are still the mono reverb to the last sample ----
    {
        auto x = noise (1.0, 0.1, 7);
        x.resize ((size_t) (2.0 * rate), 0.0f);
        auto a = fresh();
        const auto mono = sidesOf (*a, x);
        auto b = fresh();
        b->setParam ("width", 10.0f);
        b->reset();
        const auto wide = sidesOf (*b, x);
        double sumGap = 0.0, lr = 0.0, ll = 0.0, rr = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            sumGap = std::max (sumGap, (double) std::abs (wide.mid[i] - mono.mid[i]));
            const double l = wide.left[i] - x[i], r = wide.right[i] - x[i];
            lr += l * r; ll += l * l; rr += r * r;
        }
        const double alike = lr / std::sqrt (std::max (ll * rr, 1.0e-30));
        check (! mono.any && wide.any && sumGap == 0.0, "classicverb: Width at 0 makes no side signal, and up the two sides together are the mono reverb to the last sample");
        check (std::abs (alike) < 0.5 && std::abs (db (std::sqrt (ll / rr))) < 2.0,
               "classicverb: at full Width left and right are different sounds, as loud as each other (alike " + num (alike, 2) + ", left " + num (db (std::sqrt (ll / rr))) + " dB against right)");
    }

    // ---- Decay Opt (the unit's button 8): shorter while you play, the full tail in the gap after ----
    {
        // Noise played as phrases: 0.25 s on, 0.1 s off, for 3 s; then silence.
        auto phrases = noise (3.0, 0.1, 21);
        for (size_t i = 0; i < phrases.size(); ++i)
            if (std::fmod ((double) i / rate, 0.35) > 0.25) phrases[i] = 0.0f;
        phrases.resize ((size_t) (8.0 * rate), 0.0f);
        const auto wet = [&] (bool opt, const std::vector<float>& x)
        {
            auto fx = fresh (3.0f, 3.0f);
            fx->setParam ("decayopt", opt ? 1.0f : 0.0f);
            fx->setParam ("vintage", 0.0f);
            fx->setParam ("depth", 71.0f);                   // the tail alone: Decay Opt leaves the first sound as it is
            fx->reset();
            return wetOf (*fx, x);
        };
        const auto on = wet (true, phrases), off = wet (false, phrases);
        const double heldBack = db (windowRms (on, 1.5, 3.0) / windowRms (off, 1.5, 3.0));
        const double ringOn = ringSeconds (on, 3.05), ringOff = ringSeconds (off, 3.05);
        check (heldBack < -2.0 && ringOn > ringOff * 0.8,
               "classicverb: Decay Opt holds the tail back while you play (" + num (heldBack) + " dB) and gives the full tail once you stop (rings "
               + num (ringOn, 2) + " s on, " + num (ringOff, 2) + " s off)");

        // Off, the reverb does not listen to the level at all: two sounds together give the two tails added, near enough exactly.
        auto quiet = noise (3.0, 0.01, 22);
        quiet.resize (phrases.size(), 0.0f);
        std::vector<float> both (phrases.size());
        for (size_t i = 0; i < both.size(); ++i) both[i] = phrases[i] + quiet[i];
        const auto gap = [&] (bool opt)
        {
            const auto a = wet (opt, phrases), q = wet (opt, quiet), ab = wet (opt, both);
            double worst = 0.0, top = 0.0;
            for (size_t i = 0; i < ab.size(); ++i)
            {
                worst = std::max (worst, (double) std::abs (ab[i] - a[i] - q[i]));
                top = std::max (top, (double) std::abs (ab[i]));
            }
            return worst / std::max (top, 1.0e-12);
        };
        const double offGap = gap (false);
        check (offGap < 1.0e-4, "classicverb: with Decay Opt off the reverb ignores how loud you play (two sounds together are the two tails added, to "
               + num (db (offGap)) + " dB)");
    }

    // ---- everything at full with a loud held note stays under control ----
    {
        auto fx = fresh (70.0f, 70.0f);
        for (const char* id : { "mod", "diff", "width" }) fx->setParam (id, 10.0f);
        fx->setParam ("treble", 10900.0f);
        fx->setParam ("program", 4.0f);
        fx->setParam ("vintage", 0.0f);
        fx->reset();
        auto loud = sine (220.0, 3.0, 0.9, rate);
        loud.resize ((size_t) (6.0 * rate), 0.0f);
        const auto r = run (*fx, loud);
        float top = 0.0f;
        bool finite = true;
        for (float v : r) { top = std::max (top, std::abs (v)); finite = finite && std::isfinite (v); }
        check (finite && top < 4.0f, "classicverb: everything at full with a loud held note stays under control (peak " + num (db (top)) + " dB)");
    }

    // ---- one change of program after another: each is taken and the reverb sounds after it (build 733 went silent at the second) ----
    {
        auto fx = makeEffect ("classicverb");
        fx->prepare (rate, 64);
        fx->setParam ("reverb", 10.0f);
        fx->reset();
        const auto tone = sine (220.0, 1.0, 0.2, rate);
        std::string said;
        bool fine = true;
        for (int program : { 6, 0, 2, ClassicReverb::chorusProgram, 1, 4 })
        {
            fx->setParam ("program", (float) program);
            std::vector<float> y = tone;
            for (size_t i = 0; i < y.size(); i += 64)
            {
                float* ptr = y.data() + i;
                fx->process (&ptr, 1, (int) std::min<size_t> (64, y.size() - i));
            }
            for (size_t i = 0; i < y.size(); ++i) y[i] -= tone[i];
            const double r = db (windowRms (y, 0.6, 1.0) / windowRms (tone, 0.6, 1.0));
            fine = fine && r > -40.0;
            said += (said.empty() ? "" : ", ") + num (r);
        }
        check (fine, "classicverb: six changes of program in a row are each taken and each sounds (" + said + " dB)");
    }

    // ---- Chorus A (Tom, 28 Dec 2026): eight wandering voices, the four sliders their levels, no tail ----
    {
        const auto chorus = [&] (float bass, float mid, float xover, float treble, float mod)
        {
            auto fx = makeEffect ("classicverb");
            fx->prepare (rate, 64);
            fx->setParam ("program", (float) ClassicReverb::chorusProgram);
            fx->setParam ("reverb", 10.0f);
            fx->setParam ("predelay", 0.0f);
            fx->setParam ("vintage", 0.0f);
            fx->setParam ("bass", bass);
            fx->setParam ("mid", mid);
            fx->setParam ("xover", xover);
            fx->setParam ("treble", treble);
            fx->setParam ("mod", mod);
            fx->reset();
            return fx;
        };
        const float half[4] = { 6.48f, 6.48f, 1044.0f, 1044.0f };       // every fader halfway (6 dB down)
        auto x = sine (440.0, 2.0, 0.2, rate);
        x.resize ((size_t) (2.5 * rate), 0.0f);

        auto fx = chorus (half[0], half[1], half[2], half[3], 4.0f);
        const auto y = wetOf (*fx, x);
        const double level = db (windowRms (y, 1.0, 2.0) / windowRms (x, 1.0, 2.0)), after = db (windowRms (y, 2.3, 2.5) / windowRms (x, 1.0, 2.0));
        check (level > -12.0 && level < 6.0 && after < -90.0,
               "classicverb: Chorus A sounds at Mix 10 with the faders halfway (" + num (level) + " dB) and leaves no tail (" + num (after) + " dB after 0.3 s)");

        auto quiet = chorus (0.6f, 0.6f, 100.0f, 100.0f, 4.0f);
        const auto q = wetOf (*quiet, x);
        check (windowRms (q, 0.5, 2.0) < 1.0e-6, "classicverb: Chorus A with all four faders down is silent");

        // Each fader is one pair: only the first up gives a sound close to a single delay, only the fourth up a smeared one.
        auto one = chorus (70.0f, 0.6f, 100.0f, 100.0f, 0.0f), four = chorus (0.6f, 0.6f, 100.0f, 10900.0f, 0.0f);
        std::vector<float> click ((size_t) (0.2 * rate), 0.0f);
        click[0] = 0.5f;
        const auto c1 = wetOf (*one, click), c4 = wetOf (*four, click);
        const auto spread = [&] (const std::vector<float>& c)        // samples within 40 dB of the loudest
        {
            float top = 0.0f;
            for (float v : c) top = std::max (top, std::abs (v));
            int count = 0;
            for (float v : c) count += std::abs (v) > top * 0.01f ? 1 : 0;
            return count;
        };
        const int s1 = spread (c1), s4 = spread (c4);
        check (s1 > 0 && s1 < 40 && s4 > s1 * 4, "classicverb: Chorus A's first fader is a plain pair of voices (" + std::to_string (s1)
               + " samples of a click) and its fourth a smeared cluster (" + std::to_string (s4) + ")");

        // The voices wander with Mode Enh, and sit still at 0.
        const auto swing = [&] (float mod)
        {
            auto f = chorus (half[0], half[1], half[2], half[3], mod);
            const auto w = wetOf (*f, x);
            double lo = 1.0e9, hi = 0.0;
            for (double t = 0.5; t < 1.95; t += 0.05) { const double r = windowRms (w, t, t + 0.05); lo = std::min (lo, r); hi = std::max (hi, r); }
            return db (hi / std::max (lo, 1.0e-12));
        };
        const double still = swing (0.0f), moving = swing (8.0f);
        check (still < 0.5 && moving > 2.0, "classicverb: Chorus A's voices wander with Mode Enh (a held note swings " + num (moving)
               + " dB at 8, " + num (still) + " dB at 0)");

        // Flinging the faders end to end, and going in and out of Chorus A, never clicks.
        const auto music = sine (220.0, 3.0, 0.3, rate);
        float steady = 0.0f;
        {
            auto f = chorus (half[0], half[1], half[2], half[3], 4.0f);
            const auto o = run (*f, music);
            for (size_t i = (size_t) (0.5 * rate); i + 1 < o.size(); ++i) steady = std::max (steady, std::abs (o[i + 1] - o[i]));
        }
        auto f = chorus (half[0], half[1], half[2], half[3], 4.0f);
        std::vector<float> o = music;
        bool high = false;
        int k = 0;
        for (size_t i = 0; i < o.size(); i += 64)
        {
            if (i % (size_t) (0.1 * rate) < 64)
            {
                high = ! high;
                for (const char* id : { "bass", "mid", "xover", "treble" })
                {
                    const auto& info = f->params()[(size_t) f->paramIndex (id)];
                    f->setParam (id, high ? info.max : info.min);
                }
                if (++k % 5 == 0) f->setParam ("program", k % 10 == 0 ? (float) ClassicReverb::chorusProgram : 6.0f);
            }
            float* ptr = o.data() + i;
            f->process (&ptr, 1, (int) std::min<size_t> (64, o.size() - i));
        }
        float jump = 0.0f;
        bool finite = true;
        for (size_t i = (size_t) (0.2 * rate); i + 1 < o.size(); ++i) { jump = std::max (jump, std::abs (o[i + 1] - o[i])); finite = finite && std::isfinite (o[i]); }
        check (finite && jump <= steady * 2.0f + 1.0e-4f, "classicverb: Chorus A's faders flung end to end, and Chorus A in and out, never click (biggest step "
               + num (jump, 4) + ", music alone " + num (steady, 4) + ")");
    }

    // ---- E/L and Early (28 Dec 2026, Tom's front, back and room reverbs) ----
    {
        const auto split = [&] (int program, float early, float depth = 21.0f, float width = 0.0f)
        {
            auto fx = fresh();
            fx->setParam ("program", (float) program);
            fx->setParam ("decayopt", 0.0f);
            fx->setParam ("split", 1.0f);
            fx->setParam ("early", early);
            fx->setParam ("depth", depth);
            fx->setParam ("width", width);
            fx->reset();
            return fx;
        };

        // Off, Early does nothing at all: the reverb is the one before E/L, to the last sample.
        auto x = noise (0.5, 0.1, 11);
        x.resize ((size_t) (1.5 * rate), 0.0f);
        auto plain = fresh();
        const auto a = wetOf (*plain, x);
        auto moved = fresh();
        moved->setParam ("early", 95.0f);
        moved->reset();
        const auto b = wetOf (*moved, x);
        check (a == b, "classicverb: with E/L off, Early changes not one sample");

        // The two parts are matched at Early 50 on a held sound, in every program, so Early's per cent means what it says.
        std::string said;
        bool matched = true;
        for (int p = 0; p < ClassicReverb::reverbPrograms; ++p)
        {
            const auto held = noise (3.0, 0.1, 12);
            auto e = split (p, 100.0f), l = split (p, 0.0f);
            const double gap = db (windowRms (wetOf (*e, held), 2.0, 3.0) / windowRms (wetOf (*l, held), 2.0, 3.0));
            matched = matched && std::abs (gap) < 2.5;
            said += (p > 0 ? ", " : "") + num (gap, 1);
        }
        check (matched, "classicverb: E/L's early part and tail are as loud as each other on a held sound in every program (early against tail " + said + " dB)");

        // Early 100 is early reflections only: nothing left a third of a second after a click. Early 0 is the tail only: it rings.
        std::vector<float> click ((size_t) (1.0 * rate), 0.0f);
        click[0] = 0.5f;
        auto e = split (0, 100.0f), l = split (0, 0.0f);
        const auto ey = wetOf (*e, click), ly = wetOf (*l, click);
        const double eTop = windowRms (ey, 0.0, 0.15), eAfter = windowRms (ey, 0.33, 1.0), lAfter = windowRms (ly, 0.33, 1.0);
        check (eAfter < eTop * 1.0e-4 && lAfter > windowRms (ly, 0.0, 0.15) * 0.05,
               "classicverb: Early 100 leaves no tail (" + num (db (eAfter / eTop)) + " dB after a third of a second) and Early 0 is the tail");

        // At 95 the tail is about 26 dB under the early reflections (5 against 95), within the parts' own match.
        auto f95 = split (0, 95.0f);
        const auto held = noise (3.0, 0.1, 13);
        const auto y95 = wetOf (*f95, held);
        auto e100 = split (0, 100.0f);
        const auto ye = wetOf (*e100, held);
        std::vector<float> tailPart (y95.size());
        for (size_t i = 0; i < y95.size(); ++i) tailPart[i] = y95[i] - 0.95f * ye[i];
        const double tailUnder = db (windowRms (tailPart, 2.0, 3.0) / windowRms (ye, 2.0, 3.0) / 0.95);
        check (tailUnder < -22.0 && tailUnder > -29.0, "classicverb: at Early 95 the tail is " + num (tailUnder) + " dB under the early reflections (5 against 95 is -25.6)");

        // Depth moves the early reflections' weight later: the source sits further back.
        const auto weight = [&] (float depth)
        {
            auto fx = split (0, 100.0f, depth);
            fx->setParam ("predelay", 0.0f);
            fx->reset();
            const auto y = wetOf (*fx, click);
            return windowRms (y, 0.0, 0.025) / windowRms (y, 0.04, 0.08);
        };
        const double nearW = weight (0.0f), farW = weight (71.0f);
        check (nearW > farW * 2.0, "classicverb: with E/L on, Depth moves the early reflections later (first 25 ms against 40 to 80 ms: "
               + num (db (nearW)) + " dB at 0, " + num (db (farW)) + " dB at 71)");

        // A mono output: the two sides together are the mono reverb, at any Width.
        auto m = split (0, 88.0f, 30.0f, 0.0f), w = split (0, 88.0f, 30.0f, 10.0f);
        const auto ms = sidesOf (*m, x), ws = sidesOf (*w, x);
        double sumGap = 0.0;
        for (size_t i = 0; i < x.size(); ++i) sumGap = std::max (sumGap, (double) std::abs (ws.mid[i] - ms.mid[i]));
        check (! ms.any && ws.any && sumGap == 0.0, "classicverb: with E/L on, Width still leaves a mono output the mono reverb to the last sample");
    }
}

} // namespace gigrig::fx
