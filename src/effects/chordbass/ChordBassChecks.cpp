#include "../bass9/BassMachine.h"
#include "../bass9/PlayedGuitar.h"
#include "ChordBass.h"
#include "LowestNote.h"
#include "RealArpeggio.h"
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

        /** Share of the time between two moments that a note was followed that is NOT within half a semitone of hz. */
        double shareOff (double hz, double fromSeconds, double toSeconds) const
        {
            const size_t from = (size_t) (fromSeconds * rate / 64.0), to = std::min (note.size(), (size_t) (toSeconds * rate / 64.0));
            size_t wrong = 0;
            for (size_t i = from; i < to; ++i)
                if (note[i] > 0.0f && std::abs (note[i] / hz - 1.0) >= 0.03)
                    ++wrong;
            return (double) wrong / (double) std::max<size_t> (1, to - from);
        }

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

    /** A piece of Tom's take at the checks' own rate and the level he played it at. */
    std::vector<float> real (const short* samples, int count, double itsRate, double gain)
    {
        const int up = (int) std::lround (rate / itsRate);
        std::vector<float> x ((size_t) count * (size_t) up);

        for (int i = 0; i < count; ++i)
        {
            const double a = samples[i], b = samples[std::min (i + 1, count - 1)];
            for (int j = 0; j < up; ++j)
                x[(size_t) i * (size_t) up + (size_t) j] = (float) ((a + (b - a) * j / up) / (32768.0 * gain));
        }

        return x;
    }

    std::vector<float> realTake()       { namespace t = chordbass::take; return real (t::samples, t::count, t::rate, t::gain); }
    std::vector<float> realArpeggio()   { namespace t = chordbass::arpeggio; return real (t::samples, t::count, t::rate, t::gain); }

    // The open strings, and chords as frets per string (-1 = not played).
    constexpr double openHz[6] = { 82.41, 110.0, 146.83, 196.0, 246.94, 329.63 };
    struct Shape { int fret[6]; double rootHz; };
    constexpr Shape chordE  { { 0, 2, 2, 1, 0, 0 }, 82.41 };
    constexpr Shape chordA  { { -1, 0, 2, 2, 2, 0 }, 110.0 };
    constexpr Shape chordD  { { -1, -1, 0, 2, 3, 2 }, 146.83 };
    constexpr Shape chordG  { { 3, 2, 0, 0, 0, 3 }, 98.0 };
    constexpr Shape chordC  { { -1, 3, 2, 0, 1, 0 }, 130.81 };
    constexpr Shape chordAm { { -1, 0, 2, 2, 1, 0 }, 110.0 };

    double pitch (const Shape& c, int string)    { return openHz[string] * std::pow (2.0, c.fret[string] / 12.0); }

    /** A string struck again stops its earlier ringing there. */
    void restrike (std::vector<Played>& notes)
    {
        for (size_t i = 0; i < notes.size(); ++i)
            for (size_t j = i + 1; j < notes.size(); ++j)
                if (std::abs (notes[j].hz - notes[i].hz) < 0.01 && notes[j].start < notes[i].stop && notes[j].start > notes[i].start)
                {
                    notes[i].stop = notes[j].start;
                    break;
                }
    }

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

        restrike (notes);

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
    // ---- Stay (third round, 18 Dec 2026; Tom: "it must not play arpeggios"): strings picked one at a time over a
    //      chord that rings on never move the bass up. All with High at 235 Hz, so the picked notes COULD be followed. ----
    {
        chordbass::FindSettings wide;
        wide.highHz = 235.0;
        chordbass::FindSettings moves = wide;
        moves.stay = false;

        // An E chord strummed once, then its B, E and G sharp picked round and round while the low E dies away.
        {
            std::vector<Played> notes;
            strum (notes, chordE, 0.1, 6.0);
            const int order[] = { 1, 2, 3, 2 };
            for (int i = 0; i < 16; ++i)
                notes.push_back ({ 0.8 + 0.3 * i, pitch (chordE, order[i % 4]), 0.25, 6.0 });
            restrike (notes);
            const auto in = played (notes, 6.2, true);
            const auto low = run (in, true, wide), was = run (in, true, moves);
            const double on = low.shareAt (82.41, 0.3, 2.8), off = low.shareOff (82.41, 0.0, 6.2), wasOff = was.shareOff (82.41, 0.0, 6.2);
            check (on > 0.97 && off < 0.001 && wasOff > 0.3,
                   "chord bass, Stay: strings picked one at a time over a strummed E leave the bass on the E (" + num (100.0 * on, 0)
                   + "% of the time while it rings, another note followed " + num (100.0 * off, 1) + "% of the time; with Stay off: " + num (100.0 * wasOff, 0) + "%)");
        }

        // The same with no strum: picked from the low string up and back, four times round, everything ringing.
        {
            std::vector<Played> notes;
            const int order[] = { 0, 1, 2, 3, 2, 1 };
            for (int round = 0; round < 4; ++round)
                for (int i = 0; i < 6; ++i)
                    notes.push_back ({ 0.1 + 1.5 * round + 0.25 * i, pitch (chordE, order[i]), 0.25, 7.0 });
            restrike (notes);
            const auto low = run (played (notes, 6.4, true), true, wide);
            const double on = low.shareAt (82.41, 0.3, 6.3);
            check (on > 0.97, "chord bass, Stay: an E chord picked up and down from its low string keeps the bass on the E (" + num (100.0 * on, 0) + "% of the time)");
        }

        // Arpeggios through four chords, each from its own low string: the bass is the chords' low notes and nothing between.
        {
            std::vector<Played> notes;
            const Shape* song[] = { &chordAm, &chordC, &chordG, &chordAm };
            double worst = 1.0, wrong = 0.0;

            for (int c = 0; c < 4; ++c)
            {
                int lowString = 0;
                while (song[c]->fret[lowString] < 0)
                    ++lowString;
                const int order[] = { 0, 1, 2, 3, 2, 1, 2, 3 };
                for (int i = 0; i < 8; ++i)
                    notes.push_back ({ 0.1 + 2.0 * c + 0.25 * i, pitch (*song[c], lowString + order[i]), 0.25, 0.1 + 2.0 * c + 2.05 });
            }

            restrike (notes);
            const auto low = run (played (notes, 8.4, true), true, wide);

            for (int c = 0; c < 4; ++c)
            {
                worst = std::min (worst, low.shareAt (song[c]->rootHz, 0.35 + 2.0 * c, 2.0 + 2.0 * c));
                wrong = std::max (wrong, low.shareOff (song[c]->rootHz, 0.35 + 2.0 * c, 2.0 + 2.0 * c));
            }

            check (worst > 0.95 && wrong < 0.01, "chord bass, Stay: arpeggios through A minor, C, G and A minor give each chord's low note (worst "
                                                 + num (100.0 * worst, 0) + "% of the time, another note at most " + num (100.0 * wrong, 1) + "%)");
        }

        // A line of single notes, each stopped as the next is played, is still followed up and down.
        {
            const double line[] = { 82.41, 98.0, 110.0, 123.47, 146.83, 123.47, 110.0, 98.0 };
            std::vector<Played> notes;
            for (int i = 0; i < 8; ++i)
                notes.push_back ({ 0.1 + 0.4 * i, line[i], 0.25, 0.5 + 0.4 * i });
            const auto low = run (played (notes, 3.6, true), true, wide);
            double worst = 1.0;
            for (int i = 0; i < 8; ++i)
                worst = std::min (worst, low.shareAt (line[i], 0.25 + 0.4 * i, 0.48 + 0.4 * i));
            check (worst > 0.9, "chord bass, Stay: a line of single notes, each stopped as the next starts, is followed up and down (worst note "
                                + num (100.0 * worst, 0) + "% of the time)");
        }

        // An arpeggio on E, then an A chord strummed over the still ringing low E: the strum is a new chord and takes the bass.
        {
            std::vector<Played> notes;
            const int order[] = { 0, 1, 2, 3, 2, 1, 2, 3 };
            for (int i = 0; i < 8; ++i)
                notes.push_back ({ 0.1 + 0.25 * i, pitch (chordE, order[i]), 0.25, 5.0 });
            for (auto& n : notes)
                if (n.hz > 100.0)
                    n.stop = 2.3;               // the fretted strings stop where the hand moves; the open low E rings on
            strum (notes, chordA, 2.3, 5.0);
            restrike (notes);
            const auto low = run (played (notes, 5.2, true), true, wide);
            const double before = low.shareAt (82.41, 0.3, 2.3), after = low.shareAt (110.0, 2.6, 5.0);
            check (before > 0.97 && after > 0.95, "chord bass, Stay: after an arpeggio on E a strummed A takes the bass, the low E still ringing (E "
                                                  + num (100.0 * before, 0) + "% of the time before, A " + num (100.0 * after, 0) + "% after)");
        }

        // Tom, 18 Dec 2026: a new chord strummed while an open low string still rings at full strength takes the bass
        // at once, with no wait for that string to die Hold dB. Strums of the same chord that miss the low string
        // (the upstrokes) must still leave the bass where it is.
        {
            std::vector<Played> notes;
            double at = 0.2;
            for (const auto* c : { &chordE, &chordA, &chordD })
            {
                strum (notes, *c, at, at + 1.97);
                strum (notes, *c, at + 0.5, at + 1.97);
                strum (notes, *c, at + 1.0, at + 1.97, true);
                strum (notes, *c, at + 1.5, at + 1.97);
                for (auto& n : notes)
                    if (n.start >= at && (std::abs (n.hz - 82.41) < 0.1 || std::abs (n.hz - 110.0) < 0.1))
                        n.stop += 0.8;          // the open low strings ring on under the next chord
                at += 2.0;
            }
            restrike (notes);
            const auto in = played (notes, 6.3, true);
            auto old = wide;
            old.stay = false;
            const auto low = run (in, true, wide), was = run (in, true, old);
            const double e = low.shareAt (82.41, 0.5, 2.2), a = low.shareAt (110.0, 2.45, 4.2), d = low.shareAt (146.83, 4.45, 6.1);
            const double wasA = was.shareAt (110.0, 2.45, 4.2);
            check (e > 0.97 && a > 0.97 && d > 0.97 && wasA < 0.8,
                   "chord bass, Stay: a new chord strummed over an open low string that still rings takes the bass within a quarter of a second (E "
                   + num (100.0 * e, 0) + "%, A " + num (100.0 * a, 0) + "%, D " + num (100.0 * d, 0) + "% of the time; with Stay off the A had it " + num (100.0 * wasA, 0) + "%)");
        }

        // Tom's own arpeggio (RealArpeggio.h): an F sharp chord, its strings picked over it while the low F sharp dies away.
        // The second round followed the picked A sharp at 6.75 s of the take.
        {
            namespace arp = chordbass::arpeggio;
            const auto in = realArpeggio();
            BassSettings gated = plain();
            gated.gateDb = -71.3f;
            const auto low = run (in, true, {}, gated);
            chordbass::FindSettings off;
            off.stay = false;
            const auto was = run (in, true, off, gated);
            const auto at = [] (double takeSeconds) { return takeSeconds - arp::startSeconds; };
            const double fSharp = 91.2;      // his F sharp is 92.9 Hz; this first, slow strum is read between 89.6 and 93 Hz
            const double on = low.shareAt (fSharp, at (2.9), at (8.3)), wrong = low.shareOff (fSharp, at (2.9), at (8.5)), wasWrong = was.shareOff (fSharp, at (2.9), at (8.5));
            check (on > 0.97 && wrong < 0.001 && wasWrong > 0.05,
                   "chord bass, Tom's arpeggio: while he picks the strings of an F sharp chord the bass stays on the F sharp (" + num (100.0 * on, 0)
                   + "% of the time, another note " + num (100.0 * wrong, 1) + "%; with Stay off: " + num (100.0 * wasWrong, 0) + "%)");
        }
    }

    // ---- a weak low string under a strong fifth and octave: the root is taken first, the fifth never (25 Dec 2026) ----
    // On Tom's own chord take the bass often went fifth, then root, a few hundredths of a second apart: his low
    // string, struck first, had not settled when the fifth above it already had.
    for (const double rootDb : { -12.0, -15.0, -18.0 })
    {
        std::vector<Played> notes;
        const double root = 82.41, fifth = 123.47, octave = 164.81;
        notes.push_back ({ 0.1, root, 0.2 * std::pow (10.0, rootDb / 20.0), 1.4 });
        notes.push_back ({ 0.107, fifth, 0.2, 1.4 });
        notes.push_back ({ 0.114, octave, 0.2, 1.4 });
        const auto low = run (played (notes, 1.5, true), true);
        const double on = low.shareAt (root, 0.35, 1.3), wrong = low.shareOff (root, 0.0, 1.4);
        check (on > 0.97 && wrong < 0.001,
               "chord bass: a low E " + num (-rootDb, 0) + " dB under its fifth and octave gives the E, and never the fifth first (E "
               + num (100.0 * on, 0) + "% of the time, another note " + num (100.0 * wrong, 1) + "%)");
    }

    // ---- Tilt: the finder's own ears only. At 0 it judges every note as it hears it; the bass made is the same voice either way ----
    {
        std::vector<Played> notes;
        strum (notes, chordA, 0.1, 1.5);
        const auto in = played (notes, 1.6, true);
        chordbass::FindSettings flat;
        flat.tiltDb = 0.0;
        const auto tilted = run (in, true), level = run (in, true, flat);
        const double a = tilted.shareAt (110.0, 0.3, 1.5), b = level.shareAt (110.0, 0.3, 1.5);
        const double db = 20.0 * std::log10 (std::max (rms (tilted.out, 0.5, 1.4), 1.0e-9) / std::max (rms (level.out, 0.5, 1.4), 1.0e-9));
        check (a > 0.97 && b > 0.97 && std::abs (db) < 0.5,
               "chord bass, Tilt: a strummed A gives the A with Tilt 4 and with Tilt 0, at the same level (" + num (100.0 * a, 0) + "%, "
               + num (100.0 * b, 0) + "%, " + num (db, 2) + " dB apart)");
    }

    // ---- Change (26 Dec 2026): a low string caught by accident on one strum of a settled chord does not take the bass;
    //      one picked on purpose still does. Change 0 is the finder of before (every other check here runs with it). ----
    {
        // Tom's take, 26 Dec: the C shape strummed three times a second, the pick catching the open low E on one strum
        // about 10 dB under the chord. The E is lower than C, so the finder took it (the 3rd), then went back to C.
        std::vector<Played> notes;
        for (int k = 0; k < 6; ++k)
            strum (notes, chordC, 0.1 + 0.33 * k, 2.3);
        notes.push_back ({ 0.1 + 0.33 * 3 - 0.004, 82.41, 0.2 * std::pow (10.0, -10.0 / 20.0), 2.3 });
        restrike (notes);
        const auto in = played (notes, 2.4, true);
        chordbass::FindSettings firm;
        firm.change = 7.0;
        const auto before = run (in, true), now = run (in, true, firm);
        const double wasE = before.shareAt (82.41, 1.0, 2.3), isE = now.shareAt (82.41, 0.0, 2.3), onC = now.shareAt (130.81, 0.3, 2.3);
        check (wasE > 0.1 && isE < 0.001 && onC > 0.97,
               "chord bass, Change 7: a low E caught 10 dB under the chord on one strum of a C leaves the bass on C (C " + num (100.0 * onC, 0) + "% of the time, E "
               + num (100.0 * isE, 1) + "%; at Change 0 the E took it " + num (100.0 * wasE, 0) + "% of the time after that strum)");
    }

    {
        // His way of moving the bass on purpose: the low string picked alone, hard, then the rest of the chord strummed.
        std::vector<Played> notes;
        strum (notes, chordC, 0.1, 2.3);
        strum (notes, chordC, 0.43, 2.3);
        notes.push_back ({ 0.9, 82.41, 0.3, 2.3 });
        strum (notes, chordC, 1.1, 2.3, true);
        strum (notes, chordC, 1.43, 2.3, true);
        restrike (notes);
        const auto in = played (notes, 2.4, true);
        chordbass::FindSettings firm;
        firm.change = 7.0;
        const auto now = run (in, true, firm);
        const double onC = now.shareAt (130.81, 0.3, 0.9), onE = now.shareAt (82.41, 1.0, 2.2);
        check (onC > 0.97 && onE > 0.9,
               "chord bass, Change 7: the low E picked on purpose under a C still takes the bass (C before it " + num (100.0 * onC, 0) + "% of the time, E after it "
               + num (100.0 * onE, 0) + "%)");
    }

    {
        // Tom's worry: a quiet chord change must still come through. A C strummed hard, then a G strummed softly (a third
        // as loud) the moment the C is let go, and once more with 80 ms of nothing between them.
        for (const double gap : { 0.0, 0.08 })
        {
            std::vector<Played> notes;
            strum (notes, chordC, 0.1, 1.0);
            strum (notes, chordC, 0.43, 1.0);
            strum (notes, chordG, 1.0 + gap, 2.3, false, 0.07);
            const auto in = played (notes, 2.4, true);
            chordbass::FindSettings firm;
            firm.change = 7.0;
            const auto now = run (in, true, firm);
            const double onG = now.shareAt (98.0, 1.3 + gap, 2.2);
            check (onG > 0.95, "chord bass, Change 7: a soft chord change from C to G " + std::string (gap > 0.0 ? "after 80 ms of nothing" : "with no gap")
                               + " still takes the G (" + num (100.0 * onG, 0) + "% of the time)");
        }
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
            // (Since the third round Clean holds the same harmonics too, so Pure has less left to do: it was -4 dB with Pure at 0.)
            check (now < -15.0 && now < was - 6.0, "chord bass, Tom's take: under an F sharp chord the chord's fifth sounding in the bass is " + num (now, 1)
                                                    + " dB against the bass note (with Pure at 0: " + num (was, 1) + " dB)");
        }

        // Clean: the other strings of the chord sit on the low note's octaves too (the F sharp two and three octaves up,
        // at harmonics 4 and 8 of the low string), and came through far stronger than a low string alone gives them:
        // halved, a whistle in the bass ("a weird high-pitched resonance", Tom, 10 Dec 2026). Clean holds every
        // harmonic to the low string's own.
        {
            chordbass::FindSettings loose;
            loose.clean = 0.0;
            const auto ringing = run (in, true, loose, gated);
            const auto over = [&at] (const Ran& r, double hz) { return 20.0 * std::log10 (std::max (strength (r.out, at (18.0), at (22.5), hz), 1.0e-12)
                                                                                         / std::max (strength (r.out, at (18.0), at (22.5), 46.25), 1.0e-12)); };
            const double now4 = over (low, 185.0), was4 = over (ringing, 185.0), now8 = over (low, 370.0), was8 = over (ringing, 370.0);
            const double bassDb = 20.0 * std::log10 (strength (low.out, at (18.0), at (22.5), 46.25) / std::max (strength (ringing.out, at (18.0), at (22.5), 46.25), 1.0e-12));
            // Since the octave cure (27 Dec 2026) the comb holds every harmonic to its share of the first one with Clean off
            // too, so at three octaves up Clean off is already as low as Clean on: that one is held to where build 695 had it
            // with Clean on (-25.3 dB), with room, in place of against Clean off.
            check (now4 < was4 - 5.0 && now8 < -27.0 && std::abs (bassDb) < 1.5,
                   "chord bass, Tom's take: under an F sharp chord Clean holds the bass's upper octaves down (two octaves over the bass note " + num (now4, 1)
                   + " dB against it, was " + num (was4, 1) + "; three octaves " + num (now8, 1) + " dB, was " + num (was8, 1)
                   + "; the bass note itself moved " + num (bassDb, 1) + " dB)");
        }

        // (His low B is stopped at 36.9 s of the take, three tenths of a second before the next chord's low note. Without
        // Clean the bass droned on there, made of what the next chord's strings share with a B; with it the bass fades
        // with the string, which is no hole: that stretch is judged to where the string stops.)
        int holes = 0;
        for (const auto& s : line)
        {
            const double to = std::abs (s.to - 37.2) < 0.01 ? 36.9 : s.to;
            const double usual = rms (low.out, at (s.from), at (to));
            for (double t = s.from; t + 0.05 <= to; t += 0.05)
                if (rms (low.out, at (t), at (t + 0.05)) < 0.25 * usual)
                    ++holes;
        }

        check (holes == 0, "chord bass, Tom's take: while a chord is strummed the bass never drops out (" + std::to_string (holes) + " twentieths of a second fell 12 dB or more under the chord's own level)");
    }


    // ---- Even (Tom, 27 Dec 2026): each note pulled toward one level. 0 is the bass as played ----
    {
        // A loud note, then one 12 dB softer, then the guitar at rest.
        const auto in = played ({ { 0.2, 110.0, 0.3, 1.0 }, { 1.2, 82.4, 0.075, 2.0 } }, 3.0, true);
        auto through = [&in] (float evenPercent, std::vector<float>& followed)
        {
            ChordBass fx;
            fx.setParam ("swell", 0.0f);
            fx.setParam ("even", evenPercent);
            fx.prepare (rate, 64);
            std::vector<float> out (in);
            for (size_t i = 0; i < out.size(); i += 64)
            {
                float* one[1] = { out.data() + i };
                fx.process (one, 1, (int) std::min<size_t> (64, out.size() - i));
                followed.push_back (fx.followedHz());
            }
            return out;
        };
        std::vector<float> f0, f100;
        const auto at0 = through (0.0f, f0), at100 = through (100.0f, f100);
        auto db = [] (double a, double b) { return 20.0 * std::log10 (std::max (a, 1.0e-12) / std::max (b, 1.0e-12)); };
        const double gap0 = db (rms (at0, 0.5, 0.95), rms (at0, 1.5, 1.95));
        const double gap100 = db (rms (at100, 0.5, 0.95), rms (at100, 1.5, 1.95));
        const double restDb = 20.0 * std::log10 (std::max (rms (at100, 2.5, 3.0), 1.0e-12));
        check (f0 == f100 && gap0 > 4.0 && std::abs (gap100) < 0.5 * gap0 && restDb < -90.0,
               "chord bass, Even 100: a note struck 12 dB softer comes out under half as far from the loud one (" + num (gap100, 1) + " dB apart; at Even 0 "
               + num (gap0, 1) + " dB), the notes followed are the same, and the guitar at rest stays silent (" + num (restDb, 0) + " dB)");
    }

    // ---- Swell (Tom, 27 Dec 2026): each new bass note dips out and swells back in. 0 is the plucked start of before ----
    {
        const auto in = played ({ { 0.2, 110.0, 0.3, 1.0 }, { 1.2, 82.4, 0.3, 2.0 } }, 2.2, true);
        auto through = [&in] (float swellMs, std::vector<float>& followed)
        {
            ChordBass fx;
            fx.setParam ("swell", swellMs);
            fx.setParam ("even", 0.0f);
            fx.prepare (rate, 64);
            std::vector<float> out (in);
            for (size_t i = 0; i < out.size(); i += 64)
            {
                float* one[1] = { out.data() + i };
                fx.process (one, 1, (int) std::min<size_t> (64, out.size() - i));
                followed.push_back (fx.followedHz());
            }
            return out;
        };
        std::vector<float> f0, f40;
        const auto at0 = through (0.0f, f0), at40 = through (40.0f, f40);

        // Swell 0 against the two parts run straight, as the effect ran before Swell: not one sample apart.
        chordbass::FindSettings find;
        find.change = 8.0;
        const auto straight = run (in, true, find, BassSettings {});
        double most = 0.0;
        for (size_t i = 0; i < at0.size(); ++i)
            most = std::max (most, (double) std::abs (at0[i] - straight.out[i]));
        check (most == 0.0, "chord bass, Swell 0 and Even 0: the bass is exactly as before them, sample for sample (biggest difference " + num (most, 9) + ")");

        // Where the first note was taken, and how it comes in at Swell 40 against Swell 0.
        size_t first = 0;
        while (first < f0.size() && f0[first] <= 0.0f)
            ++first;
        const double t0 = (double) first * 64.0 / rate;
        const double earlyDb = 20.0 * std::log10 (std::max (rms (at40, t0, t0 + 0.010), 1.0e-12) / std::max (rms (at0, t0, t0 + 0.010), 1.0e-12));
        const double laterDb = 20.0 * std::log10 (std::max (rms (at40, t0 + 0.06, t0 + 0.6), 1.0e-12) / std::max (rms (at0, t0 + 0.06, t0 + 0.6), 1.0e-12));
        check (f0 == f40 && earlyDb < -6.0 && std::abs (laterDb) < 0.5,
               "chord bass, Swell 40: a new note swells in (its first 10 ms " + num (earlyDb, 1) + " dB against the plucked start, from 60 ms on "
               + num (laterDb, 2) + " dB) and the notes followed are the same");

        // The jump from one sample to the next as the second note swells in is no bigger than the plucked start's.
        auto biggestStep = [] (const std::vector<float>& x, double from, double to)
        {
            double b = 0.0;
            for (size_t i = (size_t) (from * rate) + 1; i < std::min (x.size(), (size_t) (to * rate)); ++i)
                b = std::max (b, (double) std::abs (x[i] - x[i - 1]));
            return b;
        };
        const double step40 = biggestStep (at40, 1.1, 1.5), step0 = biggestStep (at0, 1.1, 1.5);
        check (step40 <= step0 * 1.05, "chord bass, Swell 40: a note change dips and swells with no click (biggest step " + num (step40, 5)
                                         + " against " + num (step0, 5) + " for the plucked start)");
    }
}

} // namespace gigrig::fx
