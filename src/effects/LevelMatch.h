#pragma once

// SWAPPING DRIVES: bypass loudness and the Match button (Tom, 31 Dec 2026: "it'd be really nice just to be able to swap
// drives and have it sound good straight away ... level match at bypass loudness ... Match button would be handy too. Then I
// can tweak from there"; docs/effects.md, "Swapping drives: bypass loudness, Match and the drive's own EQ").
//
// Three things live here, all plain C++:
//
//   1. THE TABLE (driveLevels): for every drive, boost and fuzz, which of its settings is its output level, where that
//      setting sits when the effect is newly added to a chain so the drive is as loud as the guitar with it switched off
//      (SlotModel::fresh writes it; a saved preset or song is never touched), and, for a level that is a 0 to 10 knob, how
//      many dB each number of the knob is worth. A NEW DRIVE GOES IN THIS TABLE: a check fails if one in the effects list's
//      "Drive" group is missing, if its level setting does not exist, or if a drive on the Add list does not come out
//      near bypass loudness at its fresh level on a played guitar.
//
//   2. THE PROBE (LevelProbe, held by a Chain): while a match is asked for, and only then, the sound thread adds up how
//      loud the sound is going INTO one slot and coming OUT of it. It only reads: the chain's sound is the same samples
//      with or without it, and with no match asked for it does no work at all (one number is looked at per block).
//      "How loud" is a small hearing model, because plain level is a poor judge of a drive: a fuzz holds its notes and
//      spreads them over the whole spectrum, and sounds far louder than its level says (the full model sets it 5 dB
//      under the dry guitar's level), while a drive that thins the lows has to be a little hotter. The sound goes
//      through the broadcast standard's K filter (ITU-R BS.1770: a shelf for how the head hears and a low cut), then
//      into 22 third-octave bands from 80 Hz to 10 kHz; every 50 ms each band's power is raised to the power 0.23 (the
//      ear's compression in Zwicker's model) and the bands are added up. Equal sums = equally loud. It is not the full
//      model the fresh levels were found with (time-varying Zwicker loudness, far too heavy to run live), but on Tom's
//      take it lands within 1 dB of it on every overdrive and boost and within 1.5 dB on the fuzz (plain K-weighted
//      level: up to 2 dB off on the overdrives, 5 dB on the fuzz). He sets the last dB by ear anyway.
//      A 50 ms stretch counts only while the sound going in is over -60 dBFS (K-weighted), so silence and the tail
//      ends of notes are left out and "not playing" can be told.
//
//   3. THE MATCHER (LevelMatcher, message thread): listens for three seconds of playing, works out how many dB the
//      slot's output is over or under its input, moves the level setting by that much (through the knob's own law), waits
//      for the knob's glide, then listens a second and a half at a time: each stretch says where the level belongs, the
//      level goes to the average of them all, and it is done when a new stretch moves that average by less than a
//      quarter of a dB, or after four rounds. Nobody playing for ten seconds: it says so and changes nothing more.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace gigrig::fx
{

class Chain;

//==============================================================================
// 1. The table.

struct DriveLevel
{
    static constexpr float asItIs = -1000.0f;

    const char* type;       // the effect's id
    const char* id;         // its output level setting
    float bypass;           // the level a newly added one starts at: as loud as the dry guitar at its other starting knobs
                            // (asItIs = left where the effect itself starts: a retired drive, never on the Add list)
    // For a level that is a knob and not dB: the output in dB at 0, 1, ... 10 against the knob at 10 (measured from the
    // effect itself; a check holds the table to it). Empty for a level in dB.
    std::vector<float> law;
};

const std::vector<DriveLevel>& driveLevels();
const DriveLevel* driveLevelFor (const std::string& type);

/** Where a level knob must go to change the sound by `changeDb`, from `now`, by the knob's law (a level in dB: now +
    changeDb). Held inside lo..hi. */
float levelMovedBy (const DriveLevel& d, float now, float changeDb, float lo, float hi);
/** The knob's law itself: the output in dB at a knob value, against the knob fully up (a level in dB: the value). */
float levelDbAt (const DriveLevel& d, float value);

//==============================================================================
// 2. The probe.

class LevelProbe
{
public:
    static constexpr double gate = 1.0e-6;      // -60 dBFS, mean square of the K-weighted sound going in
    static constexpr int numBands = 22;         // third octaves from 80 Hz
    static constexpr double power = 0.23;       // each band's power to this: the ear's compression
    static constexpr double windowSeconds = 0.05;

    struct Heard
    {
        double in = 0.0, out = 0.0;     // sums of loudness over the stretches that counted
        double seconds = 0.0;           // how long those stretches were
        /** How many dB the slot's output would have to come down to be as loud as its input (0 with nothing heard). */
        double db() const noexcept      { return in > 0.0 && out > 0.0 ? (10.0 / power) * std::log10 (out / in) : 0.0; }
    };

    /** Message thread, sound stopped (Chain::prepare). */
    void prepare (double sampleRate) noexcept
    {
        rate = sampleRate > 0.0 ? sampleRate : 48000.0;
        window = std::max (1, (int) std::lround (rate * windowSeconds));
        bands = 0;

        for (int b = 0; b < numBands; ++b)
        {
            const double fc = 80.0 * std::pow (2.0, (double) b / 3.0);
            if (fc > 0.45 * rate)
                break;
            in.band[(size_t) b].bandPass (rate, fc, 4.3);
            out.band[(size_t) b].bandPass (rate, fc, 4.3);
            bands = b + 1;
        }

        for (auto* side : { &in, &out })
        {
            side->shelf.shelf (rate);
            side->cut.cut (rate);
            side->clear();
        }
    }

    /** Message thread: listen at this slot from now on, the sums started afresh (-1 = stop listening). */
    void watch (int slot) noexcept
    {
        const auto turn = (asked.load (std::memory_order_relaxed) >> 8) + 1;
        asked.store ((turn << 8) | (unsigned) ((slot + 1) & 0xff), std::memory_order_release);
    }
    int watched() const noexcept                { return (int) (asked.load (std::memory_order_relaxed) & 0xff) - 1; }

    /** Message thread: what has been heard since watch(). Nothing until the sound thread has taken the new watch up. */
    Heard heard() const noexcept
    {
        Heard h;

        for (int tries = 0; tries < 100; ++tries)
        {
            const auto before = seq.load (std::memory_order_acquire);
            const auto turnSeen = sumsFor.load (std::memory_order_relaxed);
            h.in = sumIn.load (std::memory_order_relaxed);
            h.out = sumOut.load (std::memory_order_relaxed);
            const auto n = counted.load (std::memory_order_relaxed);

            if ((before & 1u) == 0 && before == seq.load (std::memory_order_acquire))
            {
                if (turnSeen != asked.load (std::memory_order_relaxed))
                    return {};

                h.seconds = (double) n / rate;
                return h;
            }
        }

        return {};
    }

    // ---- sound thread ----
    /** The slot to listen at in this block, or -1 (the usual answer: nothing more is done). */
    int slotNow() noexcept
    {
        const auto a = asked.load (std::memory_order_relaxed);

        if (a != seen)
        {
            seen = a;
            in.clear();
            out.clear();
            seq.fetch_add (1, std::memory_order_release);
            sumIn.store (0.0, std::memory_order_relaxed);
            sumOut.store (0.0, std::memory_order_relaxed);
            counted.store (0, std::memory_order_relaxed);
            sumsFor.store (a, std::memory_order_relaxed);
            seq.fetch_add (1, std::memory_order_release);
        }

        return (int) (a & 0xff) - 1;
    }

    /** The sound going into the slot, then (after the effect has run) the sound leaving it: always called as a pair
        with the same number of samples, so the two sides' 50 ms stretches end on the same sample. */
    void hearIn (const float* x, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
            if (in.add ((double) x[i], bands, window))
            {
                inLoud = in.loud;
                inCounts = in.level >= gate;
            }
    }

    void hearOut (const float* x, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
            if (out.add ((double) x[i], bands, window) && inCounts && std::isfinite (out.loud) && std::isfinite (inLoud))
            {
                seq.fetch_add (1, std::memory_order_release);
                sumIn.store (sumIn.load (std::memory_order_relaxed) + inLoud, std::memory_order_relaxed);
                sumOut.store (sumOut.load (std::memory_order_relaxed) + out.loud, std::memory_order_relaxed);
                counted.store (counted.load (std::memory_order_relaxed) + window, std::memory_order_relaxed);
                seq.fetch_add (1, std::memory_order_release);
            }
    }

private:
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;

        double run (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void clear() noexcept { z1 = z2 = 0.0; }
        // The standard's two filters, worked out for any sample rate (the same sums as src/Loudness.h).
        void shelf (double fs) noexcept
        {
            const double f0 = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196;
            const double k = std::tan (std::numbers::pi * f0 / fs), vh = std::pow (10.0, g / 20.0), vb = std::pow (vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;
            b0 = (vh + vb * k / q + k * k) / a0; b1 = 2.0 * (k * k - vh) / a0; b2 = (vh - vb * k / q + k * k) / a0;
            a1 = 2.0 * (k * k - 1.0) / a0; a2 = (1.0 - k / q + k * k) / a0;
        }
        void cut (double fs) noexcept
        {
            const double f0 = 38.13547087602444, q = 0.5003270373238773;
            const double k = std::tan (std::numbers::pi * f0 / fs), a0 = 1.0 + k / q + k * k;
            b0 = 1.0; b1 = -2.0; b2 = 1.0;
            a1 = 2.0 * (k * k - 1.0) / a0; a2 = (1.0 - k / q + k * k) / a0;
        }
        void bandPass (double fs, double fc, double q) noexcept     // a band a third of an octave wide, 0 dB at its middle
        {
            const double w = 2.0 * std::numbers::pi * fc / fs, alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
            b0 = alpha / a0; b1 = 0.0; b2 = -alpha / a0;
            a1 = -2.0 * std::cos (w) / a0; a2 = (1.0 - alpha) / a0;
        }
    };

    /** One side (the sound going in, or coming out): the K filter, the bands, and the 50 ms stretch being added up. */
    struct Side
    {
        Biquad shelf, cut;
        std::array<Biquad, numBands> band;
        std::array<double, numBands> energy {};
        double whole = 0.0;
        int filled = 0;
        double loud = 0.0, level = 0.0;     // the last finished stretch: its loudness sum and its K-weighted mean square

        void clear() noexcept
        {
            shelf.clear(); cut.clear();
            for (auto& b : band) b.clear();
            energy.fill (0.0);
            whole = 0.0;
            filled = 0;
        }

        /** True when this sample finished a stretch (loud and level then hold it). */
        bool add (double x, int bands, int window) noexcept
        {
            const double k = cut.run (shelf.run (x)) + 1.0e-20;     // (the smallest of offsets: no filter ever idles on denormals)
            whole += k * k;

            for (int b = 0; b < bands; ++b)
            {
                const double v = band[(size_t) b].run (k);
                energy[(size_t) b] += v * v;
            }

            if (++filled < window)
                return false;

            loud = 0.0;
            for (int b = 0; b < bands; ++b)
                loud += std::pow (energy[(size_t) b] / (double) window, power);

            level = whole / (double) window;
            energy.fill (0.0);
            whole = 0.0;
            filled = 0;
            return true;
        }
    };

    double rate = 48000.0;
    int window = 2400, bands = numBands;
    std::atomic<unsigned> asked { 0 };              // (turn << 8) | (slot + 1): 0 in the low byte = not listening
    std::atomic<unsigned> seq { 0 }, sumsFor { 0 }; // seq is odd while the sound thread writes the three sums
    std::atomic<double> sumIn { 0.0 }, sumOut { 0.0 };
    std::atomic<long long> counted { 0 };
    // sound thread only
    unsigned seen = 0;
    double inLoud = 0.0;
    bool inCounts = false;
    Side in, out;
};

//==============================================================================
// 3. The matcher.

class LevelMatcher
{
public:
    enum class State { idle, listening, settling, done, failed };

    static constexpr double firstSeconds = 3.0;     // of playing, before the first move
    static constexpr double nextSeconds = 1.5;      // of playing, before each correction
    static constexpr double settleSeconds = 0.4;    // after a move: the knob glides (80 ms) and the drive settles
    static constexpr double giveUpSeconds = 10.0;   // this long in one round without enough playing: nobody is playing
    static constexpr double withinDb = 0.5;         // already this close at the first listen: nothing is moved
    static constexpr int maxRounds = 4;

    /** Starts a match on one slot of a chain. Returns an error in plain words, or nothing. */
    std::string start (Chain& chain, int slot);
    /** Call about ten times a second with the time since the last call. Returns true when it moved the level
        (the caller marks the rack changed, so the new level is saved). */
    bool tick (double seconds);
    void cancel();

    State state() const noexcept                { return now; }
    bool busy() const noexcept                  { return now == State::listening || now == State::settling; }
    const Chain* chain() const noexcept         { return on; }
    int slot() const noexcept                   { return at; }
    /** 0 to 1: how much of this round's playing has been heard. */
    double progress() const noexcept            { return fraction; }
    int round() const noexcept                  { return rounds; }
    /** What the page shows: "Match: keep playing... 1.2 of 3 s", "Matched: Level 3.2 (was 5.0)". */
    const std::string& text() const noexcept    { return words; }
    /** For the report: the last match's outcome with its figures, or nothing. */
    const std::string& lastLine() const noexcept { return report; }
    float movedFrom() const noexcept            { return was; }
    float movedTo() const noexcept              { return is; }
    double lastDb() const noexcept              { return lastDiff; }

private:
    void finish (State s, const std::string& what);
    std::string levelWords (float v) const;

    Chain* on = nullptr;
    int at = -1, param = -1, rounds = 0;
    const DriveLevel* drive = nullptr;
    std::string type, label, unit;
    float lo = 0.0f, hi = 1.0f, was = 0.0f, is = 0.0f;
    State now = State::idle;
    double waited = 0.0, fraction = 0.0, lastDiff = 0.0;
    double sumWeight = 0.0, sumTarget = 0.0;        // the stretches heard so far: seconds, and seconds x where each said the level belongs
    std::string words, report;
};

} // namespace gigrig::fx
