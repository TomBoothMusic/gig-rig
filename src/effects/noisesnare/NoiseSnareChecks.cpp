#include "NoiseSnare.h"

#include "../EffectChecks.h"
#include "../bass9/PlayedGuitar.h"
#include "../chordbass/RealTake.h"

#include <algorithm>
#include <cmath>

// The noise snare's own checks. What matters most is what it must NOT do: add anything to a
// strum, a picked note or a ringing chord. So besides a made-up guitar it is run over Tom's own
// strumming (the chord bass's take of 10 Dec 2026), where it must add nothing at all.
//
// The muted hits here are made up (nobody had recorded Tom's own when this was written,
// 17 Dec 2026): all six strings struck at once and damped 4 ms later, with a pick-like click
// and, for one check, the thump of the guitar's body. When Tom has recorded his own muted
// hits, put a piece of that take here and judge every change to MutedHits on it, as the chord
// bass is judged on its real take (docs/effects.md, "The noise snare").

namespace gigrig::fx
{

using namespace test;

namespace
{
    using bass9::made::Played;
    constexpr double rate = bass9::made::rate;
    constexpr double openHz[6] = { 82.41, 110.0, 146.83, 196.0, 246.94, 329.63 };
    constexpr int chordE[6] = { 0, 2, 2, 1, 0, 0 };

    size_t at (double seconds)      { return (size_t) (seconds * rate); }
    double db (double v)            { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    /** A strummed E chord: the strings struck 7 ms apart and left to ring until 'until'. */
    void strum (std::vector<Played>& notes, double when, double until, double level = 0.05)
    {
        for (int s = 0; s < 6; ++s)
            notes.push_back ({ when + 0.007 * s, openHz[s] * std::pow (2.0, chordE[s] / 12.0), level, until });
    }

    /** A muted hit: the hand lands on all six strings within 2 ms and they are dead 'ring' seconds later. */
    void mutedHit (std::vector<Played>& notes, double when, double level = 0.05, double ring = 0.004)
    {
        for (int s = 0; s < 6; ++s)
            notes.push_back ({ when + 0.0004 * s, openHz[s] * std::pow (2.0, chordE[s] / 12.0), level, when + 0.0004 * s + ring });
    }

    std::vector<float> guitar (const std::vector<Played>& notes, double seconds)
    {
        return bass9::made::played (notes, seconds, true);
    }

    /** The noise snare with Early OFF unless the settings say otherwise: most checks here are the waiting finder's own. */
    std::unique_ptr<Effect> snare (std::initializer_list<std::pair<const char*, float>> settings = {})
    {
        auto fx = makeEffect ("noisesnare");
        fx->setParam ("early", 0.0f);
        for (const auto& [id, v] : settings)
            fx->setParam (id, v);
        fx->prepare (rate, 64);
        return fx;
    }

    /** What the effect added: out minus in. */
    std::vector<float> added (Effect& fx, const std::vector<float>& in)
    {
        auto out = run (fx, in);
        for (size_t i = 0; i < out.size(); ++i)
            out[i] -= in[i];
        return out;
    }

    bool nothingAdded (const std::vector<float>& a, size_t from = 0, size_t to = SIZE_MAX)
    {
        for (size_t i = from; i < std::min (to, a.size()); ++i)
            if (std::abs (a[i]) > 0.0f)
                return false;
        return true;
    }

    /** The first sample from 'from' on where something was added, or the size if nothing was. */
    size_t firstAdded (const std::vector<float>& a, size_t from)
    {
        while (from < a.size() && ! (std::abs (a[from]) > 0.0f))
            ++from;
        return from;
    }

    /** Where the burst for a hit at 'hit' comes in: the first sample a fifth as tall as the burst's tallest (an
        earlier burst's dying tail is far under that). */
    size_t burstStart (const std::vector<float>& a, size_t hit)
    {
        float top = 0.0f;
        for (size_t i = hit; i < std::min (a.size(), hit + (size_t) (0.1 * rate)); ++i)
            top = std::max (top, std::abs (a[i]));
        size_t i = hit;
        while (i < a.size() && (! (top > 0.0f) || std::abs (a[i]) < 0.2f * top))
            ++i;
        return i;
    }

    /** A chord that is neither left ringing nor muted: every string dies away from the moment it is struck, 'tau' seconds for each 8.7 dB. */
    std::vector<float> dyingChords (std::initializer_list<double> when, double tau, double seconds)
    {
        std::vector<float> x ((size_t) (seconds * rate), 0.0f);
        for (double w : when)
            for (int s = 0; s < 6; ++s)
                for (int h = 1; h <= 12; ++h)
                {
                    const double hz = h * openHz[s] * std::pow (2.0, chordE[s] / 12.0);
                    for (size_t i = at (w); i < std::min (x.size(), at (w + 12.0 * tau)); ++i)
                    {
                        const double t = (double) (i - at (w)) / rate;
                        x[i] += (float) (0.03 / h * std::min (1.0, t / 0.001) * std::exp (-t / tau) * std::sin (bass9::made::twoPi * hz * t + 0.7 * s * h));
                    }
                }
        return x;
    }

    double rmsOf (const std::vector<float>& x, size_t from, size_t to)
    {
        double s = 0.0;
        to = std::min (to, x.size());
        for (size_t i = from; i < to; ++i)
            s += (double) x[i] * x[i];
        return to > from ? std::sqrt (s / (double) (to - from)) : 0.0;
    }

    float peakOf (const std::vector<float>& x, size_t from, size_t to)
    {
        float p = 0.0f;
        for (size_t i = from; i < std::min (to, x.size()); ++i)
            p = std::max (p, std::abs (x[i]));
        return p;
    }

    /** Tom's strumming at the checks' rate and the level he played it at. */
    std::vector<float> realStrumming()
    {
        namespace take = chordbass::take;
        const int up = (int) std::lround (rate / take::rate);
        std::vector<float> x ((size_t) take::count * (size_t) up);

        for (int i = 0; i < take::count; ++i)
        {
            const double a = take::samples[i], b = take::samples[std::min (i + 1, take::count - 1)];
            for (int j = 0; j < up; ++j)
                x[(size_t) i * (size_t) up + (size_t) j] = (float) ((a + (b - a) * j / up) / (32768.0 * take::gain));
        }

        return x;
    }

    std::uint32_t countIn (const std::string& status, const char* after)
    {
        const auto p = status.find (after);
        return p == std::string::npos ? 0u : (std::uint32_t) std::stoul (status.substr (p + std::string (after).size()));
    }
    std::uint32_t heard (const Effect& fx)  { return countIn (fx.status(), "hits heard "); }
    std::uint32_t taken (const Effect& fx)  { return countIn (fx.status(), "taken as muted "); }
    std::uint32_t quick (const Effect& fx)  { return countIn (fx.status(), "fast hits "); }
    std::uint32_t starts (const Effect& fx) { return countIn (fx.status(), "early starts "); }
}

void noiseSnareChecks (const Check& check)
{
    const std::string name = "noisesnare: ";

    // ---- what it must never do: add to ordinary playing ----
    {
        // Strums, down and ringing; a low string picked hard; a high note; a chord stopped after half a second.
        std::vector<Played> notes;
        strum (notes, 0.3, 1.2);
        strum (notes, 1.3, 2.2, 0.08);
        notes.push_back ({ 2.4, 82.41, 0.15, 3.2 });
        notes.push_back ({ 3.3, 659.26, 0.1, 3.9 });
        strum (notes, 4.0, 4.5);
        strum (notes, 4.8, 5.6, 0.012);
        const auto in = guitar (notes, 6.0);

        auto fx = snare();
        const auto a = added (*fx, in);
        check (nothingAdded (a) && heard (*fx) >= 5 && taken (*fx) == 0,
               name + "strums, picked notes and a chord stopped by hand get nothing added, to the last sample (" + fx->status() + ")");

        auto keen = snare ({ { "sens", 10.0f }, { "thresh", -60.0f } });
        const auto b = added (*keen, in);
        check (nothingAdded (b), name + "the same playing with Sens and Thresh at their keenest still gets nothing (" + keen->status() + ")");
    }

    {
        const auto in = realStrumming();
        auto fx = snare ({ { "thresh", -50.0f } });
        const auto a = added (*fx, in);
        check (nothingAdded (a) && heard (*fx) >= 20 && taken (*fx) == 0,
               name + "Tom's own strumming (26 s of his take of 10 Dec 2026) gets nothing added, to the last sample (" + fx->status() + ")");
    }

    // ---- what it is for: a burst under each muted hit ----
    const double hitAt[] = { 0.5, 1.0, 1.25, 1.5, 2.0, 2.5, 2.75, 3.0 };
    const double hitLevel[] = { 0.05, 0.05, 0.025, 0.05, 0.075, 0.05, 0.015, 0.05 };
    std::vector<Played> hits;
    for (int h = 0; h < 8; ++h)
        mutedHit (hits, hitAt[h], hitLevel[h]);
    const auto slaps = guitar (hits, 4.0);

    {
        auto fx = snare();
        const auto a = added (*fx, slaps);

        bool each = true, soon = true;
        const bool cleanBefore = nothingAdded (a, 0, at (hitAt[0]));
        double latest = 0.0;
        for (int h = 0; h < 8; ++h)
        {
            const size_t first = burstStart (a, at (hitAt[h]));
            const double wait = ((double) first - (double) at (hitAt[h])) / rate;
            each = each && first < a.size() && wait < 0.1;
            soon = soon && wait > 0.0 && wait < 0.035;
            latest = std::max (latest, wait);
        }

        check (each && taken (*fx) == 8, name + "eight muted hits, soft and hard, each get a burst (" + fx->status() + ")");
        check (soon && cleanBefore, name + "the burst comes after its hit and within 35 ms of it (latest " + num (latest * 1000.0) + " ms), with nothing before the first");

        // A harder hit, a louder burst: the hit at 2.0 s is 9.5 dB over the one at 1.25 s.
        const double strong = rmsOf (a, at (2.03), at (2.07)), weak = rmsOf (a, at (1.28), at (1.32));
        check (std::abs (db (strong / weak) - 9.5) < 3.0, name + "a hit played 9.5 dB harder gets a burst " + num (db (strong / weak)) + " dB louder");

        // Subtle: at its starting Level the burst sits well under the hit it follows.
        const double hitPeak = peakOf (slaps, at (2.0), at (2.02)), burstPeak = peakOf (a, at (2.0), at (2.2));
        check (db (burstPeak / hitPeak) < -6.0 && db (burstPeak / hitPeak) > -24.0,
               name + "as it starts, the burst's loudest sample is " + num (db (burstPeak / hitPeak)) + " dB against the hit's (Level -12 dB)");
    }

    // One hit on its own: how its burst comes in and dies away.
    std::vector<Played> one;
    mutedHit (one, 0.5);
    const auto single = guitar (one, 2.0);

    {
        auto fx = snare();
        const auto a = added (*fx, single);
        const size_t began = firstAdded (a, 0);

        // It dies away as Decay says (30 dB in 110 ms) and then the guitar is untouched again.
        const double early = rmsOf (a, began + at (0.002), began + at (0.012)), late = rmsOf (a, began + at (0.112), began + at (0.122));
        check (std::abs (db (late / early) + 30.0) < 4.0, name + "the burst is " + num (-db (late / early)) + " dB down 110 ms on (Decay 110 ms means 30 dB)");
        check (began < a.size() && nothingAdded (a, began + at (0.6)), name + "0.6 s after a burst began nothing is added any more, to the last sample");

        // No click of its own: it comes in over a millisecond.
        check (began < a.size() && std::abs (a[began]) < 0.1f * peakOf (a, began, began + at (0.02)), name + "the burst fades in, it does not start with a step");
    }

    // ---- the burst is noise in the band Tone says, and Level and Decay do what they say ----
    {
        auto dark = snare ({ { "tone", 0.0f } }), bright = snare ({ { "tone", 10.0f } });
        const auto a = added (*dark, slaps), b = added (*bright, slaps);
        const auto share = [] (const std::vector<float>& x, double lowHz, double highHz)
        {
            // How much of the burst after the hit at 2.0 s is between two frequencies.
            double in = 0.0;
            for (double hz = lowHz; hz < highHz; hz += 50.0)
            {
                std::vector<float> piece (x.begin() + (long) at (2.0), x.begin() + (long) at (2.2));
                const double s = strength (piece, 0, hz, rate);
                in += s * s;
            }
            return in;
        };
        const double darkLow = share (a, 300.0, 1500.0), darkHigh = share (a, 4000.0, 12000.0);
        const double brightLow = share (b, 300.0, 800.0), brightHigh = share (b, 4000.0, 12000.0);
        check (darkLow > 10.0 * darkHigh && brightHigh > 3.0 * brightLow,
               name + "Tone fully down keeps the burst under 1.5 kHz, fully up puts most of it over 4 kHz");
        const double la = rmsOf (a, at (2.0), at (2.2)), lb = rmsOf (b, at (2.0), at (2.2));
        check (std::abs (db (la / lb)) < 3.0, name + "Tone changes the colour and not the level (" + num (db (la / lb)) + " dB between its ends)");

        auto up = snare ({ { "level", -6.0f } }), plain = snare();
        const auto c = added (*up, slaps), d = added (*plain, slaps);
        const double gainDb = db (rmsOf (c, at (2.0), at (2.2)) / rmsOf (d, at (2.0), at (2.2)));
        check (std::abs (gainDb - 6.0) < 0.5, name + "Level 6 dB up makes the burst " + num (gainDb) + " dB louder");

        auto longer = snare ({ { "decay", 300.0f } });
        const auto e = added (*longer, single);
        const size_t began = firstAdded (e, 0);
        const double fall = db (rmsOf (e, began + at (0.302), began + at (0.312)) / rmsOf (e, began + at (0.002), began + at (0.012)));
        check (std::abs (fall + 30.0) < 4.0, name + "Decay 300 ms: the burst is " + num (-fall) + " dB down 300 ms on");
    }

    // ---- Thresh and Sens ----
    {
        // The eight hits peak between about -27 and -12 dB. Thresh at -24 dB leaves out the softest, at -14 dB all but the hardest.
        auto some = snare ({ { "thresh", -24.0f } }), few = snare ({ { "thresh", -14.0f } });
        run (*some, slaps);
        run (*few, slaps);
        check (taken (*some) == 7 && taken (*few) == 1,
               name + "Thresh raised to -24 dB leaves out the softest hit (" + std::to_string (taken (*some)) + " of 8 taken), to -14 dB all but the hardest (" + std::to_string (taken (*few)) + ")");

        // A chord neither ringing nor muted (it dies 8.7 dB every 45 ms): Sens decides.
        const auto in = dyingChords ({ 0.5, 1.0, 1.5 }, 0.045, 2.2);
        auto strict = snare ({ { "sens", 0.0f } }), usual = snare(), keen = snare ({ { "sens", 10.0f } });
        run (*strict, in);
        run (*usual, in);
        run (*keen, in);
        check (keen->status().find ("taken as muted 3") != std::string::npos && taken (*usual) == 0 && taken (*strict) == 0,
               name + "three chords that die away in a tenth of a second: Sens fully up takes them (" + std::to_string (taken (*keen)) + "), as it starts and fully down it does not ("
                    + std::to_string (taken (*usual)) + ", " + std::to_string (taken (*strict)) + ")");

        // A chord choked a moment after it was struck is a short chord, not a hit.
        std::vector<Played> choked;
        for (double t : { 0.5, 1.0, 1.5 })
            strum (choked, t, t + 0.12);
        auto fx2 = snare();
        const bool nothing = nothingAdded (added (*fx2, guitar (choked, 2.2)));
        check (nothing && heard (*fx2) >= 3, name + "a strummed chord choked 120 ms after it was struck is not a muted hit (" + fx2->status() + ")");
    }

    // ---- nearer the real thing: the body's thump under the hit, and a hit over a chord just damped ----
    {
        auto in = slaps;
        for (int h = 0; h < 8; ++h)
            for (size_t i = at (hitAt[h]); i < at (hitAt[h] + 0.4); ++i)
            {
                const double t = (double) (i - at (hitAt[h])) / rate;
                in[i] += (float) (0.5 * hitLevel[h] * std::exp (-t / 0.05) * std::sin (bass9::made::twoPi * 105.0 * t));
            }

        auto fx = snare();
        run (*fx, in);
        check (taken (*fx) >= 7, name + "muted hits with the guitar's body thumping on under them (105 Hz, dying over a twentieth of a second) are still taken (" + fx->status() + ")");

        std::vector<Played> notes;
        strum (notes, 0.3, 0.9);            // rings, then the hand damps it
        mutedHit (notes, 0.95);             // and slaps 50 ms later
        strum (notes, 1.4, 1.9);
        mutedHit (notes, 1.92);             // this time almost at once
        strum (notes, 2.4, 3.2);
        mutedHit (notes, 2.9);              // and this time the slap itself is what stops the chord
        for (auto& n : notes)
            if (n.start >= 2.4 && n.start < 2.5)
                n.stop = 2.9;
        const auto song = guitar (notes, 3.6);
        auto fx2 = snare();
        const auto a = added (*fx2, song);
        check (taken (*fx2) == 3 && nothingAdded (a, 0, at (0.95)) && ! nothingAdded (a, at (0.95), at (1.0)) && ! nothingAdded (a, at (1.92), at (1.97))
                   && ! nothingAdded (a, at (2.9), at (2.95)),
               name + "strum, damp, slap, three ways: only the slaps get a burst (" + fx2->status() + ")");
    }

    // ---- two channels, and the rig's other rate ----
    {
        auto fx = snare();
        auto left = slaps, right = slaps;
        for (size_t i = 0; i < left.size(); i += 64)
        {
            float* p[2] = { left.data() + i, right.data() + i };
            fx->process (p, 2, (int) std::min<size_t> (64, left.size() - i));
        }
        check (left == right && taken (*fx) == 8, name + "on a stereo chain both sides get the same burst");

        std::vector<float> half (slaps.size() / 2);
        for (size_t i = 0; i < half.size(); ++i)
            half[i] = 0.5f * (slaps[2 * i] + slaps[2 * i + 1]);
        auto slow = makeEffect ("noisesnare");
        slow->prepare (48000.0, 32);
        auto out = run (*slow, half, 32);
        double burst = 0.0;
        for (size_t i = (size_t) (2.0 * 48000.0); i < (size_t) (2.2 * 48000.0); ++i)
            burst += (double) (out[i] - half[i]) * (out[i] - half[i]);
        burst = std::sqrt (burst / (0.2 * 48000.0));

        auto fast = snare();
        const auto a = added (*fast, slaps);
        const double same = db (burst / rmsOf (a, at (2.0), at (2.2)));
        check (taken (*slow) == 8 && std::abs (same) < 2.0, name + "at 48 kHz the same eight hits are taken and the burst is as loud (" + num (same) + " dB apart)");
    }

    // ---- Fast (Tom, 26 Dec 2026): every hit at once, for bars played as a snare drum ----
    {
        auto fx = snare ({ { "fast", 1.0f } });
        const auto a = added (*fx, slaps);
        bool each = true;
        double latest = 0.0, latestFull = 0.0;
        for (int h = 0; h < 8; ++h)
        {
            // Where the new burst rises clear of an earlier one's dying tail: three times the tail's tallest just before the hit.
            const float tail = peakOf (a, at (hitAt[h]) - at (0.01), at (hitAt[h]));
            size_t i = at (hitAt[h]);
            while (i < a.size() && ! (std::abs (a[i]) > 3.0f * tail && std::abs (a[i]) > 0.0f))
                ++i;
            const double wait = ((double) i - (double) at (hitAt[h])) / rate;
            const double full = ((double) burstStart (a, at (hitAt[h])) - (double) at (hitAt[h])) / rate;
            each = each && wait >= 0.0 && wait < 0.0035 && full < 0.006;   // the softest hit, right at Thresh, is the slowest
            latest = std::max (latest, wait);
            latestFull = std::max (latestFull, full);
        }
        check (each && quick (*fx) == 8 && taken (*fx) == 0 && nothingAdded (a, 0, at (hitAt[0])),
               name + "Fast: each of the eight muted hits starts its burst within 3.5 ms (latest " + num (latest * 1000.0, 1) + " ms, a fifth of its height by "
               + num (latestFull * 1000.0, 1) + " ms; " + fx->status() + ")");

        const double strong = rmsOf (a, at (2.006), at (2.04)), weak = rmsOf (a, at (1.256), at (1.29));
        check (std::abs (db (strong / weak) - 9.5) < 3.0, name + "Fast: a hit played 9.5 dB harder still gets a burst " + num (db (strong / weak)) + " dB louder");
    }

    {
        // A slow hand: the six strings landed on 8 ms apart, low to high, and each dead 5 ms later.
        std::vector<Played> notes;
        for (int s = 0; s < 6; ++s)
            notes.push_back ({ 0.5 + 0.008 * s, openHz[s] * std::pow (2.0, chordE[s] / 12.0), 0.05, 0.505 + 0.008 * s });
        auto fx = snare ({ { "fast", 1.0f } });
        added (*fx, guitar (notes, 1.0));
        check (quick (*fx) == 1, name + "Fast: a hand rolled across the six strings over 40 ms makes one burst, not one a string (" + fx->status() + ")");
    }

    {
        // Two hits 90 ms apart: both with Gap at 60 ms, the second lost with Gap at 120 ms.
        std::vector<Played> notes;
        mutedHit (notes, 0.5);
        mutedHit (notes, 0.59);
        const auto in = guitar (notes, 1.0);
        auto usual = snare ({ { "fast", 1.0f } });
        auto longer = snare ({ { "fast", 1.0f }, { "gap", 120.0f } });
        added (*usual, in);
        added (*longer, in);
        check (quick (*usual) == 2 && quick (*longer) == 1,
               name + "Fast: two hits 90 ms apart make two bursts with Gap at 60 ms and one with Gap at 120 ms (" + usual->status() + "; " + longer->status() + ")");
    }

    {
        // A chord and a low note left ringing (26 Dec 2026, Tom's take: the first baseline sank between a ringing string's pulses and
        // fired about eleven times a second through every strum): each fires once, as it is struck, and never again while it rings.
        std::vector<Played> notes;
        strum (notes, 0.3, 2.0);
        notes.push_back ({ 2.3, 82.41, 0.15, 4.0 });
        auto fx = snare ({ { "fast", 1.0f } });
        added (*fx, guitar (notes, 4.2));
        check (quick (*fx) == 2, name + "Fast: a strummed chord and a low note, each left ringing for nearly two seconds, fire once each (" + fx->status() + ")");
    }

    {
        // Fast off is the finder of before: the same strums and hits, the same answer, Gap turned or not.
        auto plain = snare(), turned = snare ({ { "gap", 150.0f } });
        const auto a = added (*plain, slaps), b = added (*turned, slaps);
        check (a == b && quick (*plain) == 0, name + "with Fast off, Gap changes nothing and no fast hit is counted");
    }

    // ---- Early (Tom, 26 Dec 2026): the burst starts at once, softer, and is taken up for a muted hit or faded for a strum ----
    {
        auto fx = snare ({ { "early", 1.0f } }), waiting = snare();
        const auto a = added (*fx, slaps), w = added (*waiting, slaps);

        bool each = true;
        double latest = 0.0, worstLevel = 0.0;
        for (int h = 0; h < 8; ++h)
        {
            const size_t hit = at (hitAt[h]);
            const float top = peakOf (a, hit, hit + at (0.1));
            size_t first = hit;
            while (first < hit + at (0.1) && std::abs (a[first]) < 0.1f * top)
                ++first;
            const double wait = ((double) first - (double) hit) / rate;
            each = each && top > 0.0f && wait < 0.1;
            latest = std::max (latest, wait);
            worstLevel = std::max (worstLevel, std::abs (db (top / peakOf (w, hit, hit + at (0.1)))));
        }

        check (each && taken (*fx) == 8 && starts (*fx) == 8 && nothingAdded (a, 0, at (hitAt[0])),
               name + "Early: each of the eight muted hits starts its burst at once and is taken as muted (" + fx->status() + ")");
        check (latest < 0.012, name + "Early: every burst is a tenth of its height within 12 ms of the hit (latest " + num (latest * 1000.0, 1)
                                   + " ms; waiting for the finder it is 15 to 35 ms)");
        check (worstLevel < 3.0, name + "Early: a muted hit's burst is as loud as when it waits for the finder (" + num (worstLevel, 1) + " dB apart at most)");

        const double strong = rmsOf (a, at (2.03), at (2.07)), weak = rmsOf (a, at (1.28), at (1.32));
        check (std::abs (db (strong / weak) - 9.5) < 3.0, name + "Early: a hit played 9.5 dB harder gets a burst " + num (db (strong / weak)) + " dB louder");
    }

    {
        // It comes in over 15 ms: one hit and not a flam, and no click.
        auto fx = snare ({ { "early", 1.0f } });
        const auto a = added (*fx, single);
        const size_t began = firstAdded (a, 0);
        const float top = peakOf (a, began, began + at (0.05));
        check (began < a.size() && peakOf (a, began, began + at (0.002)) < 0.35f * top && nothingAdded (a, began + at (0.6)),
               name + "Early: the burst fades in, it does not start with a step, and 0.6 s on nothing is added any more");
    }

    {
        // Strums, picked notes and Tom's own strumming: only a faint touch, and gone soon after.
        std::vector<Played> notes;
        strum (notes, 0.3, 1.2);
        strum (notes, 1.3, 2.2, 0.08);
        notes.push_back ({ 2.4, 82.41, 0.15, 3.2 });
        strum (notes, 4.0, 5.5);
        const auto in = guitar (notes, 6.0);

        // A muted hit as hard as the loudest strum, for scale.
        std::vector<Played> slap;
        mutedHit (slap, 0.3, 0.08);
        auto ref = snare ({ { "early", 1.0f } });
        auto fx = snare ({ { "early", 1.0f } });
        const auto a = added (*fx, in);
        const auto hitNoise = added (*ref, guitar (slap, 1.0));
        // From 80 ms on a strum's noise has been pulled down; a muted hit's burst runs out at Decay.
        double worst = -200.0;
        for (double t : { 0.3, 1.3, 2.4, 4.0 })
            worst = std::max (worst, db (rmsOf (a, at (t + 0.08), at (t + 0.12)) / rmsOf (hitNoise, at (0.38), at (0.42))));
        const bool gone = nothingAdded (a, at (4.6), at (6.0));
        check (taken (*fx) == 0 && worst < -15.0 && gone,
               name + "Early: strums and a picked low note get only a short touch: 80 ms on, their noise is at least " + num (-worst) + " dB under a muted hit's as hard, "
                    + "none is taken as muted, and 0.6 s after a strum nothing is added (" + fx->status() + ")");

        auto real = snare ({ { "early", 1.0f }, { "thresh", -50.0f } });
        const auto r = added (*real, realStrumming());
        const auto take = realStrumming();
        const double realTop = db (peakOf (r, 0, r.size()) / peakOf (take, 0, take.size()));
        check (taken (*real) == 0 && starts (*real) <= heard (*real) / 4 && realTop < -18.0,
               name + "Early: on Tom's own strumming it starts on few strokes and the noise's loudest is " + num (-realTop) + " dB under his loudest strum ("
                    + real->status() + ")");
    }

    {
        // Fast mode does not hear the Early switch.
        auto on = snare ({ { "fast", 1.0f }, { "early", 1.0f } }), off = snare ({ { "fast", 1.0f } });
        const auto a = added (*on, slaps), b = added (*off, slaps);
        check (a == b && starts (*on) == 0, name + "with Fast on, Early changes nothing");
    }
}

} // namespace gigrig::fx
