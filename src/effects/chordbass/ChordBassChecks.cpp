#include "../bass9/BassMachine.h"
#include "../bass9/PlayedGuitar.h"
#include "LowestNote.h"
#include "RealTake.h"
#include "../Registry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

// Checks for the chord bass (LowestNote in front of the bass9 machine), run by the automatic
// builds. On the made-up guitar of PlayedGuitar.h, strummed, AND on Tom's own guitar (RealTake.h):
// the first chord bass passed every check on the made-up guitar and failed on the real one
// (10 Dec 2026), whose low notes are far weaker against the notes above them than the made-up
// guitar's. A change to the finder is judged on the real take first.

namespace gigrig::fx
{
using namespace bass9;
using bass9::made::Played;
using bass9::made::played;

namespace
{
    constexpr double rate = made::rate;
    constexpr double twoPi = made::twoPi;

    std::string num (double v, int places)
    {
        char t[32];
        std::snprintf (t, sizeof (t), "%.*f", places, v);
        return t;
    }

    double strength (const std::vector<float>& x, double fromSeconds, double toSeconds, double hz)
    {
        const size_t from = (size_t) (fromSeconds * rate), to = std::min (x.size(), (size_t) (toSeconds * rate));
        const double w = twoPi * hz / rate, c = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;
        for (size_t i = from; i < to; ++i)
        {
            const double s0 = x[i] + c * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        return std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / (double) (to - from);
    }

    double rms (const std::vector<float>& x, double fromSeconds, double toSeconds)
    {
        const size_t from = (size_t) (fromSeconds * rate), to = std::min (x.size(), (size_t) (toSeconds * rate));
        double sum = 0.0;
        for (size_t i = from; i < to; ++i)
            sum += (double) x[i] * x[i];
        return std::sqrt (sum / (double) std::max<size_t> (1, to - from));
    }

    BassSettings plain()
    {
        BassSettings s;
        s.compress = 0.0f;
        s.drive = 0.0f;
        s.gateDb = -90.0f;
        s.lowDb = s.lowMidDb = s.midDb = 0.0f;
        s.tone = 1.0f;
        s.pluck = 0.0f;
        s.brightDb = 0.0f;
        return s;
    }

    struct Ran
    {
        std::vector<float> out;
        std::vector<float> note;        // the note followed, once per 64 samples

        /** Share of the time between two moments that the note followed was within half a semitone of hz (0 = none followed). */
        double shareAt (double hz, double fromSeconds, double toSeconds) const
        {
            const size_t from = (size_t) (fromSeconds * rate / 64.0), to = std::min (note.size(), (size_t) (toSeconds * rate / 64.0));
            size_t right = 0;
            for (size_t i = from; i < to; ++i)
                if (hz <= 0.0 ? note[i] <= 0.0f : std::abs (note[i] / hz - 1.0) < 0.03)
                    ++right;
            return (double) right / (double) std::max<size_t> (1, to - from);
        }
    };

    /** The chord bass (lowestOnly) or the plain all-notes bass, over a whole recording. */
    Ran run (const std::vector<float>& in, bool lowestOnly, chordbass::FindSettings find = {}, BassSettings s = plain())
    {
        chordbass::LowestNote lowest;
        BassMachine m;
        lowest.prepare (rate);
        find.quietDb = s.gateDb;
        lowest.set (find);
        m.prepare (rate);
        m.setSettings (s);
        Ran r;
        r.out.resize (in.size());
        std::vector<float> one (64);

        for (size_t i = 0; i < in.size(); i += 64)
        {
            const int n = (int) std::min<size_t> (64, in.size() - i);

            if (lowestOnly)
            {
                lowest.process (in.data() + i, one.data(), n);
                m.process (one.data(), r.out.data() + i, n);
            }
            else
                m.process (in.data() + i, r.out.data() + i, n);

            r.note.push_back (lowestOnly ? (float) lowest.noteHz() : 0.0f);
        }

        return r;
    }

    /** Tom's take at the checks' own rate and the level he played it at. */
    std::vector<float> realTake()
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

    // The open strings, and chords as frets per string (-1 = not played).
    constexpr double openHz[6] = { 82.41, 110.0, 146.83, 196.0, 246.94, 329.63 };
    struct Shape { int fret[6]; double rootHz; };
    constexpr Shape chordE  { { 0, 2, 2, 1, 0, 0 }, 82.41 };
    constexpr Shape chordA  { { -1, 0, 2, 2, 2, 0 }, 110.0 };
    constexpr Shape chordD  { { -1, -1, 0, 2, 3, 2 }, 146.83 };
    constexpr Shape chordG  { { 3, 2, 0, 0, 0, 3 }, 98.0 };
    constexpr Shape chordC  { { -1, 3, 2, 0, 1, 0 }, 130.81 };

    /** One strum: the strings struck 7 ms apart, low to high (or the top four, high to low, for an upstroke). */
    void strum (std::vector<Played>& notes, const Shape& c, double at, double until, bool up = false, double level = 0.2)
    {
        int struck = 0;

        for (int n = 0; n < 6; ++n)
        {
            const int string = up ? 5 - n : n;
            if (c.fret[string] < 0 || (up && struck >= 4))
                continue;

            notes.push_back ({ at + 0.007 * struck, openHz[string] * std::pow (2.0, c.fret[string] / 12.0), level * (up ? 0.6 : 1.0), until });
            ++struck;
        }
    }
}

void chordBassChecks (const Check& check)
{
    // ---- a guitar at rest: its hum and hiss are no note, and no bass comes out ----
    {
        std::vector<float> hum ((size_t) (2.0 * rate));
        unsigned seed = 12345u;
        for (size_t i = 0; i < hum.size(); ++i)
        {
            const double t = (double) i / rate;
            seed = seed * 1664525u + 1013904223u;
            hum[i] = (float) (0.0005 * (std::sin (twoPi * 50.0 * t) + std::sin (twoPi * 100.0 * t) + 0.5 * std::sin (twoPi * 150.0 * t))
                              + 0.0002 * ((double) (seed >> 8) / 8388608.0 - 1.0));
        }

        BassSettings gated = plain();
        gated.gateDb = -60.0f;
        const auto r = run (hum, true, {}, gated);
        const double db = 20.0 * std::log10 (std::max (rms (r.out, 0.5, 2.0), 1.0e-9));
        check (r.shareAt (0.0, 0.0, 2.0) > 0.999 && db < -120.0,
               "chord bass: mains hum and hiss under the gate's level are no note, and no bass comes out (" + num (db, 0) + " dB)");
    }

    // ---- a strummed chord gives one bass note: the chord's lowest, an octave down ----
    for (const auto* c : { &chordE, &chordA, &chordD, &chordG, &chordC })
    {
        std::vector<Played> notes;
        strum (notes, *c, 0.1, 1.5);
        const auto in = played (notes, 1.6, true);
        const auto low = run (in, true), all = run (in, false);

        // The bass note and, for comparison, the octave-down of the chord's next note up.
        std::vector<double> sounding;
        for (int s = 0; s < 6; ++s)
            if (c->fret[s] >= 0)
                sounding.push_back (openHz[s] * std::pow (2.0, c->fret[s] / 12.0));

        const double next = sounding[1];
        const double bassDb = 20.0 * std::log10 (strength (low.out, 0.4, 1.4, 0.5 * c->rootHz) / std::max (strength (all.out, 0.4, 1.4, 0.5 * c->rootHz), 1.0e-12));
        const double otherDb = 20.0 * std::log10 (std::max (strength (low.out, 0.4, 1.4, 0.5 * next), 1.0e-12) / std::max (strength (all.out, 0.4, 1.4, 0.5 * next), 1.0e-12));
        const double share = low.shareAt (c->rootHz, 0.25, 1.5);

        check (share > 0.97 && std::abs (bassDb) < 3.0 && otherDb < -15.0,
               "chord bass: a strummed chord on " + num (c->rootHz, 1) + " Hz gives that note alone (followed " + num (100.0 * share, 0)
               + "% of the time; its bass " + num (bassDb, 1) + " dB against the all-notes bass, the next note up " + num (otherDb, 1) + " dB)");
    }

    // ---- it speaks soon enough, and from the first strum ----
    {
        std::vector<Played> notes;
        strum (notes, chordE, 0.1, 1.0);
        const auto low = run (played (notes, 1.1, true), true);
        size_t first = 0;
        while (first < low.note.size() && std::abs (low.note[first] / 82.41 - 1.0) > 0.03)
            ++first;
        const double ms = 1000.0 * ((double) first * 64.0 / rate - 0.1);
        check (ms < 110.0, "chord bass: the low E of a strummed chord is found within 110 ms (" + num (ms, 0) + " ms)");
    }

    // ---- chords change, strums repeat, an upstroke misses the low strings: the bass follows the chord and nothing else ----
    {
        std::vector<Played> notes;
        const Shape* song[] = { &chordE, &chordA, &chordD, &chordG, &chordC, &chordE };
        double t = 0.2, worst = 1.0;
        std::string where;

        for (const auto* c : song)
        {
            // Down, down, up (top four strings only), down; every string rings until it is struck again or the chord changes.
            const double end = t + 2.0 - 0.03;
            strum (notes, *c, t, end);
            strum (notes, *c, t + 0.5, end);
            strum (notes, *c, t + 1.0, end, true);
            strum (notes, *c, t + 1.5, end);
            t += 2.0;
        }

        // A string struck again stops its earlier ringing there.
        for (size_t i = 0; i < notes.size(); ++i)
            for (size_t j = i + 1; j < notes.size(); ++j)
                if (std::abs (notes[j].hz - notes[i].hz) < 0.01 && notes[j].start < notes[i].stop && notes[j].start > notes[i].start)
                {
                    notes[i].stop = notes[j].start;
                    break;
                }

        const auto low = run (played (notes, t + 0.5, true), true);
        t = 0.2;

        for (const auto* c : song)
        {
            const double share = low.shareAt (c->rootHz, t + 0.15, t + 1.97);
            if (share < worst)
            {
                worst = share;
                where = num (c->rootHz, 1);
            }
            t += 2.0;
        }

        check (worst > 0.93, "chord bass: through six chords of down, down, up, down strumming the bass stays on each chord's lowest note (worst " + num (100.0 * worst, 0)
                             + "% of the time, on " + where + " Hz)");
    }

    // ---- a tune on the top strings, above High, leaves the bass silent; Low keeps it off a thump ----
    {
        const auto tune = played ({ { 0.1, 329.63, 0.3, 0.5 }, { 0.5, 392.0, 0.3, 0.9 }, { 0.9, 440.0, 0.3, 1.3 } }, 1.4, true);
        const auto low = run (tune, true), all = run (tune, false);
        const double db = 20.0 * std::log10 (std::max (rms (low.out, 0.2, 1.3), 1.0e-12) / std::max (rms (all.out, 0.2, 1.3), 1.0e-12));
        check (low.shareAt (0.0, 0.2, 1.3) > 0.999 && db < -40.0,
               "chord bass: notes above High are not followed and make no bass (" + num (db, 0) + " dB against the all-notes bass)");

        // A thump: a low tone with nothing over it, dying in a few hundredths of a second.
        std::vector<float> thump ((size_t) (0.6 * rate), 0.0f);
        for (size_t i = (size_t) (0.1 * rate); i < thump.size(); ++i)
        {
            const double s = (double) i / rate - 0.1;
            thump[i] = (float) (0.3 * std::exp (-s / 0.03) * std::sin (twoPi * 95.0 * s));
        }
        const auto knocked = run (thump, true);
        check (knocked.shareAt (0.0, 0.0, 0.6) > 0.85, "chord bass: a thump on the guitar (a low tone, gone in a few hundredths of a second) is let go at once (no note followed "
                                                       + num (100.0 * knocked.shareAt (0.0, 0.0, 0.6), 0) + "% of the time)");
    }

    // ---- one note at a time, it is the bass9 bass ----
    {
        const auto in = played ({ { 0.1, 110.0, 0.3, 1.2 } }, 1.3, true);
        const auto low = run (in, true), all = run (in, false);
        const double db = 20.0 * std::log10 (rms (low.out, 0.3, 1.2) / std::max (rms (all.out, 0.3, 1.2), 1.0e-12));
        check (std::abs (db) < 1.5, "chord bass: a single note comes out as loud as from the all-notes bass (" + num (db, 2) + " dB)");
    }

    // ---- an open string left ringing does not hold the bass for ever: a louder new chord takes over ----
    {
        std::vector<Played> notes;
        strum (notes, chordE, 0.1, 1.0);
        notes[0].stop = 3.0;                    // the open low E rings on...
        notes[0].level = 0.03;                  // ...but it was only brushed
        strum (notes, chordA, 1.1, 3.0);
        const auto low = run (played (notes, 3.1, true), true);
        const double share = low.shareAt (110.0, 1.4, 3.0);
        check (share > 0.9, "chord bass: a quiet open string still ringing under the next chord gives way to that chord's own low note ("
                            + num (100.0 * share, 0) + "% of the time on the new note)");
    }
    // ---- higher picking over a ringing low string does not move the bass or shake it off ----
    {
        std::vector<Played> notes;
        strum (notes, chordE, 0.1, 3.0);
        for (int i = 0; i < 8; ++i)             // an arpeggio above High, louder than the low string by now
            notes.push_back ({ 0.8 + 0.25 * i, i % 2 == 0 ? 196.0 : 246.94, 0.3, 3.0 });
        const auto low = run (played (notes, 3.1, true), true);
        const double share = low.shareAt (82.41, 0.3, 2.9);
        check (share > 0.97, "chord bass: picking higher notes over a ringing low E leaves the bass on the E (" + num (100.0 * share, 0) + "% of the time)");
    }
    // ---- Tom's own guitar (RealTake.h): the bass line is the chords' low notes, held, and nothing else ----
    {
        const auto in = realTake();
        BassSettings gated = plain();
        gated.gateDb = -71.3f;                  // Tom's own gate setting
        const auto low = run (in, true, {}, gated), all = run (in, false, {}, gated);
        const double rest = chordbass::take::restSeconds;
        const auto at = [rest] (double takeSeconds) { return rest + takeSeconds - 17.0; };     // the take's own clock, as in the notes on it

        // The guitar at rest.
        const double restDb = 20.0 * std::log10 (std::max (rms (low.out, 0.2, rest - 0.1), 1.0e-9));
        check (low.shareAt (0.0, 0.0, rest - 0.05) > 0.999 && restDb < -120.0,
               "chord bass, Tom's take: with the guitar at rest no note is followed and no bass comes out (" + num (restDb, 0) + " dB)");

        // The line he played: F sharp, G sharp, B, F sharp, C sharp, B, F sharp (a semitone under concert pitch).
        struct Stretch { double from, to, hz; const char* name; };
        const Stretch line[] = { { 17.6, 22.8, 92.5, "F sharp" }, { 23.5, 25.4, 103.8, "G sharp" }, { 25.9, 27.5, 123.5, "B" }, { 29.4, 32.3, 92.5, "F sharp" },
                                 { 33.3, 35.0, 138.6, "C sharp" }, { 35.5, 37.2, 123.5, "B" }, { 37.7, 40.9, 92.5, "F sharp" } };
        double worst = 1.0;
        std::string where;

        for (const auto& s : line)
        {
            const double share = low.shareAt (s.hz, at (s.from), at (s.to));
            if (share < worst)
            {
                worst = share;
                where = s.name;
            }
        }

        check (worst > 0.95, "chord bass, Tom's take: through seven chords the bass is on each chord's own low note (worst " + num (100.0 * worst, 0) + "% of the time, on " + where + ")");

        // It does not hop about: his first version changed note 150 times in this stretch and let go 30 times.
        int changes = 0, letGo = 0;
        for (size_t i = 1; i < low.note.size(); ++i)
        {
            const float was = low.note[i - 1], now = low.note[i];
            if (was > 0.0f && now <= 0.0f)
                ++letGo;
            else if (now > 0.0f && (was <= 0.0f || std::abs (now / was - 1.0f) > 0.03f))
                ++changes;
        }

        check (changes <= 14 && letGo <= 10, "chord bass, Tom's take: in 24 seconds of strumming a note is taken up " + std::to_string (changes)
                                             + " times and let go " + std::to_string (letGo) + " times (he changes chord eight times)");

        // Under an F sharp chord the other strings (A sharp, C sharp) make no bass of their own.
        const double root = strength (low.out, at (19.0), at (19.4), 46.25);
        const double otherDb = 20.0 * std::log10 (std::max (strength (low.out, at (19.0), at (19.4), 69.3), 1.0e-12) / std::max (root, 1.0e-12));
        const double otherWasDb = 20.0 * std::log10 (std::max (strength (all.out, at (19.0), at (19.4), 69.3), 1.0e-12) / std::max (strength (all.out, at (19.0), at (19.4), 46.25), 1.0e-12));
        check (otherDb < -20.0, "chord bass, Tom's take: under an F sharp chord the bass made from the C sharp above it is " + num (otherDb, 1)
                                + " dB against the F sharp's (in the all-notes bass: " + num (otherWasDb, 1) + " dB)");

        // The C sharp's second harmonic sits on the F sharp's third: let through and halved it comes out as a C sharp,
        // the chord's fifth sounding in the bass (what Tom heard, 10 Dec 2026). Pure turns those shared harmonics down.
        {
            chordbass::FindSettings open;
            open.pure = 0.0;
            const auto rich = run (in, true, open, gated);
            const auto fifthDb = [&at] (const Ran& r) { return 20.0 * std::log10 (std::max (strength (r.out, at (18.0), at (22.5), 138.6), 1.0e-12)
                                                                                   / std::max (strength (r.out, at (18.0), at (22.5), 46.25), 1.0e-12)); };
            const double now = fifthDb (low), was = fifthDb (rich);
            check (now < -10.0 && now < was - 10.0, "chord bass, Tom's take: under an F sharp chord the chord's fifth sounding in the bass is " + num (now, 1)
                                                    + " dB against the bass note (with Pure at 0: " + num (was, 1) + " dB)");
        }

        // And it holds: no holes in the bass while a chord is strummed.
        int holes = 0;
        for (const auto& s : line)
        {
            const double usual = rms (low.out, at (s.from), at (s.to));
            for (double t = s.from; t + 0.05 <= s.to; t += 0.05)
                if (rms (low.out, at (t), at (t + 0.05)) < 0.25 * usual)
                    ++holes;
        }

        check (holes == 0, "chord bass, Tom's take: while a chord is strummed the bass never drops out (" + std::to_string (holes) + " twentieths of a second fell 12 dB or more under the chord's own level)");
    }
}

} // namespace gigrig::fx
