#pragma once
// The chord bass's ears: finds the lowest note of what is played (NoteFinder) and lets only
// that note's own harmonics through (HarmonicComb). Plain C++, no JUCE, nothing of the engine.
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace gigrig::fx::chordbass
{

struct FindSettings
{
    double lowHz = 70.0, highHz = 160.0;    // the lowest and highest note followed
    double floorDb = 24.0;                  // a tone this far under the loudest low tone is not a played note
    double holdDb = 14.0;                   // a higher note takes over only when the held one has died away this far from where it was struck
    double pure = 0.75;                     // how far the harmonics shared with the chord's other notes are turned down, 0 to 1
    double quietDb = -71.0;                 // under this level nothing is a note (the bass's own gate)
    double clean = 0.8;                     // how closely each harmonic is held to what the low string alone gives, 0 (not at all) to 1
    bool stay = true;                       // a note picked alone above the bass note never takes the bass: only a strum or a fresh start does
    double tiltDb = 4.0;                    // dB an octave the finder favours lower notes by (its own ears only: the bass is untouched)
    double change = 0.0;                    // 0 to 10: once the bass has settled, how strong a lower note must be to take it (0 = no test)
    double even = 0.0;                      // 0 to 1: how far each note is pulled to one level (Even; 0 = as played, untouched)
};

/** Finds the note. It and the comb run at the same inner rate (about 12 kHz); LowestNote below feeds them. */
class NoteFinder
{
public:
    void prepare (double innerRate);
    void reset() noexcept;
    void set (const FindSettings& s) noexcept   { settings = s; }

    /** One sample at the inner rate. */
    void run (double x) noexcept;

    double noteHz() const noexcept      { return rootHz; }      // 0 = none
    /** A note that is waiting to be confirmed as the new bass note (0 = none): the comb gets ready on it. */
    double comingHz() const noexcept    { return pendingRuns > 0 && std::abs (pendingHz - rootHz) > 0.03 * pendingHz ? pendingHz : 0.0; }
    bool struck() const noexcept        { return strike; }      // true for one look when the held note is played again
    double heldSeconds() const noexcept { return heldRuns * lookSeconds; }
    /** The held string has just been stopped (its level fell fast), and the guitar is still sounding: Ring on. */
    bool stopping() const noexcept      { return rootHz > 0.0 && rootStopped; }
    /** Something the bass may follow is still sounding (over the finder's quiet floor). */
    bool playing() const noexcept       { return heardNow > quietNow; }

    // for tests and the report
    struct Look { double hz, tone, level; };
    int looks (Look* out, int most) const noexcept;

private:
    using cd = std::complex<double>;
    struct Band
    {
        cd pole, centre, s[4], last, turn;
        double hz = 0, halfHz = 0, gain = 0, perHalf = 0, followCoeff = 0, lagCoeff = 0, perGapDown = 0, perGapUp = 0;
        double size = 0, tone = 0, raw = 0, rawWas = 0, toneWas = 0, slow = 0;
        int quickRuns = 0; double quickWas = 0.0;   // the pitch reading's steadiness against a 5 ms average (a lower or first note)
        int steadyRuns = 0, sinceStruck = 1 << 20;
        bool between = false;
    };
    static constexpr int most = 40;
    std::array<Band, most> bands {};
    int count = 0, phase = 0;
    double rate = 12000.0, lookSeconds = 0.0;
    FindSettings settings;

    double settleFromHz = 0.0;   // where a note just taken was first read
    double rootHz = 0.0, takenHz = 0.0, rootPeak = 0.0, rootLevelWas = 0.0, pendingHz = 0.0, top = 0.0, topFall = 0.0;
    double quickCoeff = 0.0;
    double rootSlow = 0.0, slowCoeff = 0.0, slowerCoeff = 0.0, diedHz = 0.0, beforeHz = 0.0;      // Stay: the held note's level of a moment ago, and the last bass note if it only died away
    int pendingRuns = 0, goneRuns = 0, heldRuns = 0, sinceBefore = 0, takenRuns = 0;   // takenRuns: looks since the note was taken (a strike does not restart it)
    bool strike = false, rootStopped = false;
    double heardNow = 0.0, quietNow = 0.0;

    void look() noexcept;
    bool newChord (int band, double level, int* with = nullptr) const noexcept;
    double levelAt (double hz, double within, double* tone = nullptr) const noexcept;

    /** Tilt: how much a note at hz counts for, against one at Low (1), when the finder judges which notes are loud
        enough to be the bass and whether a higher one has outgrown the held one. Tom's idea (25 Dec 2026): on his
        guitar the chord's root is often 10 to 20 dB under its fifth. */
    double tiltAt (double hz) const noexcept
    {
        return settings.tiltDb <= 0.0 || hz <= settings.lowHz ? 1.0 : std::pow (10.0, -settings.tiltDb / 20.0 * std::log2 (hz / settings.lowHz));
    }
};

class HarmonicComb
{
public:
    void prepare (double innerRate);
    void reset() noexcept;

    /** Called at the finder's looks: the note to let through (0 = none), and whether it was just struck.
        With heard false the comb rings up on the note but lets nothing out: it is getting ready for it. */
    void aim (double noteHz, bool fresh, bool heard = true) noexcept;

    double aimedHz() const noexcept     { return f0 > 0.0 ? wantHz : 0.0; }
    double level() const noexcept       { return gain; }

    double run (double x) noexcept;

    /** Ring on (Tom, 27 Dec 2026): when the bass note's string is stopped while the guitar still plays, the bass
        keeps sounding at the level it had a moment before, falling ringFallDb over half a second, until the next
        bass note, the same string struck again, or the guitar stops. The comb stops listening and plays on. */
    void ringOn() noexcept;
    void ringOff() noexcept             { ringing = false; }
    bool isRinging() const noexcept     { return ringing; }
private:
    void keepRinging() noexcept;
public:

    double tunedHz() const noexcept     { return f0; }

    /** How much of the harmonics that are not the note's own octaves is let through, 0 to 1. */
    void setOthers (double share) noexcept
    {
        if (std::abs (share - others) > 1.0e-9) { others = share; if (f0 > 0.0) tune(); }
    }

    /** How closely every harmonic is held to the low string's own, 0 (not at all) to 1: see tune(). */
    void setClean (double amount) noexcept
    {
        if (std::abs (amount - clean) > 1.0e-9) { clean = amount; if (f0 > 0.0) tune(); }
    }

private:
    using cd = std::complex<double>;
    struct Tooth
    {
        cd osc { 1.0, 0.0 }, step { 1.0, 0.0 }, a1, a2, was, turn;
        double hz = 0.0, coeff = 0.0, share = 1.0;
        double most = 0.0, held = 1.0, heldTo = 1.0;    // the most it may be against the note's own first harmonic (0 = no limit), and how far it is held back now
        double slowSize = 0.0, ringTo = 0.0;           // its size of a moment ago (Ring on), and the size it rings at
        double ratio = 0.0, cap = 1.0;                  // its share of the first harmonic it may keep, and how far that holds it back now
        bool on = false;
    };
    static constexpr int most = 16;
    std::array<Tooth, most> teeth {};
    double rate = 12000.0, f0 = 0.0, wantHz = 0.0, gain = 0.0, gainTo = 0.0, width = 0.0;
    double gainUp = 0.0, gainDown = 0.0, narrowCoeff = 0.0, others = 0.25, clean = 0.0, heldCoeff = 0.0, own = 0.0, ownHolds = 0.0;
    int tick = 0, learn = 0;
    double t0Was = 0.0, firstLagCoeff = 0.0;
    bool ringing = false;
    double ringLevel = 1.0, ringFall = 1.0, slowSizeCoeff = 0.0, ringGlide = 0.0;

    void tune() noexcept;
};

/** The two together at the sound's own rate: what goes in is the guitar, what comes out is
    only the lowest note played (its own harmonics up to about 1.5 kHz), or nothing. */
class LowestNote
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void set (const FindSettings& s) noexcept   { finder.set (s); for (auto& c : combs) { c.setOthers (1.0 - s.pure); c.setClean (s.clean); } even = s.even; gateDb = s.quietDb; }

    /** Even (Tom, 27 Dec 2026): each note's level pulled toward one level, so how hard one string of a strum
        was hit no longer sets the bass's level. At 0 nothing here runs. Public for the checks. */
    static constexpr double evenTargetDb = -44.0;   // a little over the held note's median level on Tom's fast strums
    static constexpr double evenMostLiftDb = 18.0;  // never lifts more than this
    static constexpr double evenEaseDb = 12.0;      // a lift fades out from gate + 24 dB down to gate + 12 dB, so quiet stays quiet
    void process (const float* in, float* out, int numSamples) noexcept;

    double noteHz() const noexcept              { return finder.noteHz(); }
    /** Where in the last process() call a bass note last began (a new note, or the held one struck again), or -1.
        Only read: it changes nothing that is heard (the Swell setting of ChordBass uses it; 27 Dec 2026). */
    int noteBeganAt() const noexcept            { return beganAt; }

private:
    NoteFinder finder;
    // Two combs: the one heard, and one ringing up silently on a note the finder is about to take, so that the bass
    // is ready the moment it does (about 15 ms sooner than a comb tuned only then; 25 Dec 2026). They swap.
    std::array<HarmonicComb, 2> combs;
    int heard = 0;
    double readyHz = 0.0;
    static constexpr int mostStep = 16;
    std::array<double, mostStep> hist1 {}, hist2 {}, hist3 {};
    double box1 = 0.0, box2 = 0.0, box3 = 0.0, perStep = 1.0, before = 0.0, now = 0.0;
    int step = 8, at = 0, looks = 0, ringLooks = 0, ringMostLooks = 1;
    double ringHz = 0.0;
    double lastNote = 0.0;
    int beganAt = -1;
    double even = 0.0, gateDb = -71.0, evEnv = 0.0, evUp = 0.0, evDown = 0.0;
};

} // namespace gigrig::fx::chordbass
