#include "SteelPlate.h"
#include "PlateOnset.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>
#include <random>

// The steel plate reverb's own checks (the standard ones in EffectChecks.cpp run on it too). Written with it, 28 Dec 2026.
// What they hold it to is the real plate: its decay at every pitch at each damper setting, the dense start with the highs
// arriving first, a straight decay through the place where the delay lines take over from the worked-out start, and the
// promises every stereo effect makes (the two sides together are the mono reverb, to the last sample).

namespace gigrig::fx
{

using namespace test;

namespace
{
    std::vector<float> noise (double seconds, double level, double rate, int seed = 1)
    {
        std::mt19937 g ((unsigned) seed);
        std::normal_distribution<float> d (0.0f, (float) level);
        std::vector<float> v ((size_t) (seconds * rate));
        for (auto& x : v) x = d (g);
        return v;
    }

    std::unique_ptr<Effect> fresh (double rate = 96000.0, int plate = 1, float seconds = 2.0f)
    {
        auto fx = makeEffect ("steelplate");
        fx->prepare (rate, 64);
        fx->setParam ("reverb", 100.0f);
        fx->setParam ("plate", (float) plate);
        fx->setParam (plate == 0 ? "timea" : plate == 1 ? "timeb" : "timec", seconds);
        fx->setParam ("filter", 0.0f);
        fx->reset();
        return fx;
    }

    /** The effect's sound with the dry sound taken away. */
    std::vector<float> wetOf (Effect& fx, const std::vector<float>& x)
    {
        auto y = run (fx, x);
        for (size_t i = 0; i < x.size(); ++i) y[i] -= x[i];
        return y;
    }

    /** Runs the effect in blocks of 64 and gives the chain's sound and its two sides (the chain's sound plus and minus the side signal). */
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

    /** One band round a pitch (a band-pass, twice): an octave wide, or a third of one. */
    std::vector<float> octave (const std::vector<float>& x, double hz, double rate, double q = 1.6)
    {
        Biquad a, b;
        a.bandPass (rate, hz, q);
        b.bandPass (rate, hz, q);
        auto y = x;
        for (auto& v : y) v = b.run (a.run (v, 0), 0);
        return y;
    }
    std::vector<float> third (const std::vector<float>& x, double hz, double rate)     { return octave (x, hz, rate, 4.3); }

    double windowRms (const std::vector<float>& y, double from, double to, double rate)
    {
        const size_t a = (size_t) (from * rate), b = std::min (y.size(), (size_t) (to * rate));
        double s = 0.0;
        for (size_t i = a; i < b; ++i) s += (double) y[i] * y[i];
        return std::sqrt (s / (double) std::max<size_t> (1, b - a));
    }

    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    /** Hiss with nothing above 6 kHz, so that it is the same sound at every rate (a plate has little up there to answer with). */
    std::vector<float> softHiss (double seconds, double level, double rate, int seed)
    {
        auto x = noise (seconds, level, rate, seed);
        Biquad a, b;
        a.lowPass (rate, 6000.0);
        b.lowPass (rate, 6000.0);
        for (auto& v : x) v = b.run (a.run (v, 0), 0);
        return x;
    }

    /** How fast one pitch of the reverb dies away, in dB per second. Bursts of hiss a third of an octave wide go in (so
        nothing else is ringing that could leak into the reading: a plate's lows outlast its highs many times over), the
        same band of the reverb is read in 25 ms steps, four bursts added up, and a straight line is put through the
        steps from 3 dB under the first to 33 dB under it. */
    double bandFall (int plate, float seconds, double hz, double rate = 96000.0)
    {
        const double want = SteelPlate::decayRate (plate, seconds, hz), start = 0.45;
        const double length = 0.5 + std::min (9.0, 40.0 / want);
        const int steps = (int) ((length - start) / 0.025);
        std::vector<double> power ((size_t) steps, 0.0);

        for (int seed = 0; seed < 4; ++seed)
        {
            auto fx = fresh (rate, plate, seconds);
            auto x = third (noise (0.4, 0.3, rate, 5 + seed), hz, rate);
            x.resize ((size_t) (0.4 * rate));
            for (size_t i = 0; i < 960; ++i) x[x.size() - 1 - i] *= (float) i / 960.0f;      // the burst ends over 10 ms, not on a click
            x.resize ((size_t) (length * rate), 0.0f);
            const auto y = third (wetOf (*fx, x), hz, rate);
            for (int k = 0; k < steps; ++k)
            {
                const double r = windowRms (y, start + 0.025 * k, start + 0.025 * (k + 1), rate);
                power[(size_t) k] += r * r;
            }
        }

        std::vector<double> t, l;
        const double first = 10.0 * std::log10 (power[0]);
        for (int k = 0; k < steps; ++k)
        {
            const double level = 10.0 * std::log10 (std::max (power[(size_t) k], 1.0e-30));
            if (level > first - 3.0) continue;
            if (level < first - 33.0) break;
            t.push_back (0.025 * k);
            l.push_back (level);
        }
        if (t.size() < 4) return 0.0;
        double st = 0, sl = 0, stt = 0, stl = 0;
        for (size_t i = 0; i < t.size(); ++i) { st += t[i]; sl += l[i]; stt += t[i] * t[i]; stl += t[i] * l[i]; }
        const double n = (double) t.size();
        return -(n * stl - st * sl) / (n * stt - st * st);
    }

    /** When a band of a click's reverb first gets within 20 dB of its loudest, in seconds. */
    double arrival (const std::vector<float>& y, double rate)
    {
        float top = 0.0f;
        for (float v : y) top = std::max (top, std::abs (v));
        for (size_t i = 0; i < y.size(); ++i)
            if (std::abs (y[i]) > top * 0.1f)
                return (double) i / rate;
        return 99.0;
    }

    double biggestStep (const std::vector<float>& y, size_t from, size_t to)
    {
        double top = 0.0;
        for (size_t i = std::max<size_t> (1, from); i < std::min (to, y.size()); ++i)
            top = std::max (top, (double) std::abs (y[i] - y[i - 1]));
        return top;
    }
}

void steelPlateChecks (const Check& check)
{
    // ---- the start is the sheet's own, played exactly: the left and right sides of a click are the two pickups of the table ----
    {
        // Plate B with the damper far away (the time the table was worked out at), at the table's own rate.
        const double rate = 48000.0;
        const float sheetTime = (float) SteelPlate::sheetTime (1);

        auto fx = fresh (rate, 1, sheetTime);
        std::vector<float> x ((size_t) (0.1 * rate), 0.0f);
        x[0] = 1.0f;
        const auto s = sidesOf (*fx, x);

        // Up to 29 ms nothing but the start is heard (the shortest line is 30 ms long).
        const int n = (int) (0.029 * rate);
        double worst = 0.0, top = 0.0, scale = 0.0, energy = 0.0;
        for (int i = 1; i < n; ++i)
        {
            scale += (double) s.left[(size_t) i] * plateonset::plateBLeft[i];
            energy += (double) plateonset::plateBLeft[i] * plateonset::plateBLeft[i];
        }
        scale /= energy;
        for (int i = 1; i < n; ++i)
        {
            worst = std::max ({ worst, std::abs (s.left[(size_t) i] - scale * plateonset::plateBLeft[i]), std::abs (s.right[(size_t) i] - scale * plateonset::plateBRight[i]) });
            top = std::max (top, std::abs (scale * plateonset::plateBLeft[i]));
        }
        check (s.any && worst < top * 2.0e-3 && scale > 0.0,
               "steelplate: the first 29 ms of a click are the sheet's own, as worked out from its physics, on both pickups (furthest off "
               + num (db (worst / top)) + " dB under the loudest sample; the sheet's own time is " + num (sheetTime, 2) + " s)");
    }

    // ---- nothing before the sound has crossed the sheet, and the highs get there first ----
    {
        auto fx = fresh();
        std::vector<float> x ((size_t) (0.2 * 96000.0), 0.0f);
        x[0] = 1.0f;
        const auto y = wetOf (*fx, x);
        double early = 0.0, top = 0.0;
        for (size_t i = 0; i < y.size(); ++i)
        {
            top = std::max (top, (double) std::abs (y[i]));
            if (i < (size_t) (0.0006 * 96000.0)) early = std::max (early, (double) std::abs (y[i]));
        }
        const double first = arrival (y, 96000.0);
        const double high = arrival (octave (y, 8000.0, 96000.0), 96000.0), lowAt = arrival (octave (y, 500.0, 96000.0), 96000.0);
        check (early < top * 0.003 && first > 0.0007 && first < 0.004 && high + 0.0015 < lowAt,
               "steelplate: a click is first heard " + num (first * 1000.0, 2) + " ms later (the sheet's own travelling time; no delay on the dry sound), the highs before the lows ("
               + num (high * 1000.0, 1) + " ms round 8 kHz, " + num (lowAt * 1000.0, 1) + " ms round 500 Hz)");
    }

    // ---- Reverberation Time is the time at 500 Hz, on all three plates ----
    {
        std::string said;
        bool fine = true;
        for (int plate = 0; plate < SteelPlate::numPlates; ++plate)
            for (float seconds : { 1.0f, 2.5f, 4.5f })
            {
                const double t = 60.0 / bandFall (plate, seconds, 500.0);
                fine = fine && t > seconds * 0.85 && t < seconds * 1.15;
                said += (said.empty() ? "" : ", ") + num (t, 2);
            }
        check (fine, "steelplate: Reverberation Time is the time round 500 Hz (1, 2.5 and 4.5 s on plates A, B and C ring " + said + " s)");
    }

    // ---- the damper, as on the real plate: near, the lows and the middle ring about alike; far away, the lows ring for many seconds and the top under one ----
    {
        std::string said;
        bool fine = true;
        for (float seconds : { 1.0f, 4.5f })
            for (double hz : { 125.0, 250.0, 1000.0, 2000.0, 4000.0, 8000.0 })
            {
                const double got = bandFall (1, seconds, hz), want = SteelPlate::decayRate (1, seconds, hz);
                fine = fine && got > want * 0.8 && got < want * 1.25;
                said += (said.empty() ? "" : ", ") + num (60.0 / got, 2) + " (" + num (60.0 / want, 2) + ")";
            }
        const double lowNear = SteelPlate::decayRate (1, 1.0, 125.0), midNear = SteelPlate::decayRate (1, 1.0, 1000.0);
        const double lowFar = SteelPlate::decayRate (1, 4.5, 125.0), topFar = SteelPlate::decayRate (1, 4.5, 8000.0);
        check (fine && std::abs (lowNear / midNear - 1.0) < 0.35 && 60.0 / lowFar > 8.0 && 60.0 / topFar < 1.3,
               "steelplate: every pitch dies away as on the measured plate (seconds round 125 Hz, 250 Hz, 1, 2, 4 and 8 kHz, with what the plate's figures say in brackets, at 1 s then at 4.5 s: " + said + ")");
    }

    // ---- the decay runs straight through the place where the delay lines take over from the start (30 to 60 ms) ----
    {
        // Many clicks' worth at once: a short burst of hiss, and the level of its reverb in 10 ms steps against a straight line.
        // From 1 kHz up: below that a plate's first tenth of a second is single echoes off its edges (the lows cross the sheet
        // slowly), on the real plate as here, and no line fits them.
        std::string said;
        bool fine = true;
        for (float seconds : { 1.0f, 2.5f })
        {
            double worst = 0.0;
            for (double hz : { 1000.0, 2000.0, 6000.0 })
            {
                std::vector<double> level (16, 0.0);
                for (int seed = 0; seed < 6; ++seed)
                {
                    auto fx = fresh (96000.0, 1, seconds);
                    auto x = noise (0.01, 0.3, 96000.0, 20 + seed);
                    x.resize ((size_t) (0.25 * 96000.0), 0.0f);
                    const auto y = octave (wetOf (*fx, x), hz, 96000.0);
                    for (int k = 0; k < 16; ++k)
                    {
                        const double r = windowRms (y, 0.02 + 0.01 * k, 0.03 + 0.01 * k, 96000.0);
                        level[(size_t) k] += r * r;
                    }
                }
                const double fall = SteelPlate::decayRate (1, seconds, hz);
                double mean = 0.0;
                std::vector<double> off (16);
                for (int k = 0; k < 16; ++k)
                {
                    off[(size_t) k] = 10.0 * std::log10 (level[(size_t) k]) + fall * 0.01 * k;       // the fall it should have, taken out
                    mean += off[(size_t) k] / 16.0;
                }
                for (int k = 0; k < 16; ++k)
                    worst = std::max (worst, std::abs (off[(size_t) k] - mean));
            }
            fine = fine && worst < 3.0;
            said += (said.empty() ? "" : " and ") + num (worst) + " dB";
        }
        check (fine, "steelplate: from 1 kHz up the level falls in a straight line from 20 to 180 ms, through the place where the delay lines take over from the start (furthest off the line at 1 and 2.5 s: " + said + ")");
    }

    // ---- how loud ----
    {
        const auto wetDb = [&] (float mix, bool starting)
        {
            auto fx = makeEffect ("steelplate");
            fx->prepare (96000.0, 64);
            if (! starting) fx->setParam ("reverb", mix);
            fx->reset();
            const auto x = softHiss (5.0, 0.1, 96000.0, 3);
            const auto y = wetOf (*fx, x);
            return db (windowRms (y, 4.0, 5.0, 96000.0) / windowRms (x, 4.0, 5.0, 96000.0));
        };
        const double start = wetDb (0.0f, true), full = wetDb (100.0f, false);
        check (start > -12.5 && start < -6.5 && full > -2.5 && full < 2.5,
               "steelplate: the reverb of steady hiss is " + num (start) + " dB under the hiss at its starting setting and " + num (full) + " dB at Mix 100");

        auto fx = makeEffect ("steelplate");
        fx->prepare (96000.0, 64);
        fx->setParam ("reverb", 0.0f);
        fx->reset();
        const auto x = sine (196.0, 0.6, 0.1, 96000.0);
        const auto s = sidesOf (*fx, x);
        double diff = 0.0, sideTop = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            diff = std::max (diff, (double) std::abs (s.mid[i] - x[i]));
            sideTop = std::max (sideTop, (double) std::abs (s.left[i] - s.mid[i]));
        }
        check (diff == 0.0 && sideTop == 0.0, "steelplate: Mix at 0 leaves the sound as it was, to the last sample");
    }

    // ---- stereo: the two sides are the two pickups, and together they are always the mono reverb ----
    {
        const auto x = noise (1.5, 0.1, 96000.0, 9);
        const auto with = [&] (float width, float balance)
        {
            auto fx = fresh();
            fx->setParam ("width", width);
            fx->setParam ("balance", balance);
            fx->reset();
            return sidesOf (*fx, x);
        };
        const auto mono = with (0.0f, 0.0f), wide = with (100.0f, 0.0f), leant = with (100.0f, -100.0f);

        double off = 0.0, offLeant = 0.0, cross = 0.0, ll = 0.0, rr = 0.0, leftLeant = 0.0, rightLeant = 0.0;
        for (size_t i = (size_t) (0.5 * 96000.0); i < x.size(); ++i)
        {
            off = std::max (off, (double) std::abs (wide.mid[i] - mono.mid[i]));
            offLeant = std::max (offLeant, (double) std::abs (leant.mid[i] - mono.mid[i]));
            const double l = wide.left[i] - x[i], r = wide.right[i] - x[i];
            cross += l * r; ll += l * l; rr += r * r;
            leftLeant += (double) (leant.left[i] - x[i]) * (leant.left[i] - x[i]);
            rightLeant += (double) (leant.right[i] - x[i]) * (leant.right[i] - x[i]);
        }
        const double alike = cross / std::sqrt (ll * rr);
        check (! mono.any && wide.any && off == 0.0 && offLeant == 0.0 && std::abs (alike) < 0.25 && std::abs (db (std::sqrt (ll / rr))) < 2.5 && leftLeant > rightLeant * 4.0,
               "steelplate: Width at 0 makes no side signal; turned up, the two sides are two different pickups of one plate (alike by " + num (alike, 2)
               + ", " + num (db (std::sqrt (ll / rr))) + " dB apart), Balance leans the reverb to one side (" + num (db (std::sqrt (leftLeant / rightLeant)))
               + " dB at full left), and the two sides together stay the mono reverb to the last sample");
    }

    // ---- the three plates are three plates, and changing plate fades: no click ----
    {
        const auto x = noise (0.3, 0.1, 96000.0, 11);
        const auto ring = [&] (int plate)
        {
            auto fx = fresh (96000.0, plate, 2.0f);
            auto in = x;
            in.resize ((size_t) (1.0 * 96000.0), 0.0f);
            return wetOf (*fx, in);
        };
        const auto a = ring (0), b = ring (1), c = ring (2);
        const double topB = db (rms (octave (b, 8000.0, 96000.0), 30000) / rms (octave (b, 1000.0, 96000.0), 30000));
        const double topA = db (rms (octave (a, 8000.0, 96000.0), 30000) / rms (octave (a, 1000.0, 96000.0), 30000));
        const double topC = db (rms (octave (c, 8000.0, 96000.0), 30000) / rms (octave (c, 1000.0, 96000.0), 30000));

        // A held note, plate B, then C from 1 s and A from 2 s. The three plates answer one note at three levels, so the
        // change is held against the note's own steps on each plate once it has settled there.
        auto fx = fresh();
        auto tone = sine (440.0, 3.0, 0.2, 96000.0);
        auto y = tone;
        for (size_t at = 0; at < y.size(); at += 64)
        {
            if (at == 96000) fx->setParam ("plate", 2.0f);
            if (at == 2 * 96000) fx->setParam ("plate", 0.0f);
            float* p = y.data() + at;
            fx->process (&p, 1, (int) std::min<size_t> (64, y.size() - at));
        }
        for (size_t i = 0; i < y.size(); ++i) y[i] -= tone[i];
        const double steady = std::max ({ biggestStep (y, 48000, 96000), biggestStep (y, 96000 + 48000, 2 * 96000), biggestStep (y, 2 * 96000 + 48000, 3 * 96000) });
        const double changing = std::max (biggestStep (y, 96000, 96000 + 48000), biggestStep (y, 2 * 96000, 2 * 96000 + 48000));
        check (topA > topB + 1.5 && topB > topC + 3.0 && changing < steady * 1.5 + 1.0e-4,
               "steelplate: plate A is the brightest and C the darkest (8 kHz against 1 kHz: " + num (topA) + ", " + num (topB) + " and " + num (topC)
               + " dB), and changing plate under a held note does not click (biggest step " + num (changing, 4) + " against " + num (steady, 4) + " on a plate left alone)");
    }

    // ---- Input Filter and the Equalizer do what their panels say ----
    {
        const auto level = [&] (double hz, const char* id, float v, const char* id2 = nullptr, float v2 = 0.0f, const char* id3 = nullptr, float v3 = 0.0f)
        {
            auto fx = fresh();
            fx->setParam (id, v);
            if (id2 != nullptr) fx->setParam (id2, v2);
            if (id3 != nullptr) fx->setParam (id3, v3);
            fx->reset();
            const auto x = sine (hz, 3.0, 0.1, 96000.0);
            return db (rms (wetOf (*fx, x), 96000));
        };
        const double open = level (60.0, "filter", 0.0f), cut = level (60.0, "filter", 3.0f);                  // the low cut at 160 Hz, 12 dB an octave
        const double openLow = level (40.0, "filter", 0.0f), shelved = level (40.0, "filter", 9.0f);            // the 80 Hz shelf cut of 16 dB
        const double flat = level (8000.0, "eq", 0.0f, "higain", 12.0f);                                         // switched out: the gain set does nothing
        const double plain = level (8000.0, "eq", 0.0f), up = level (8000.0, "eq", 1.0f, "higain", 12.0f), lowUp = level (60.0, "eq", 1.0f, "logain", -12.0f, "filter", 0.0f);
        check (cut - open < -13.0 && cut - open > -21.0 && std::abs (shelved - openLow + 16.0) < 2.0 && flat == plain && std::abs (up - plain - 12.0) < 1.5 && std::abs (lowUp - open + 12.0) < 2.0,
               "steelplate: Input Filter at 160 takes " + num (open - cut) + " dB off a 60 Hz note's reverb and its -16 shelf " + num (openLow - shelved)
               + " dB off a 40 Hz one; the Equalizer switched In lifts 8 kHz by " + num (up - plain) + " dB at +12 and cuts 60 Hz by " + num (open - lowUp) + " dB at -12, and switched Out does nothing");
    }

    // ---- Mod moves the tail's pitch a little and leaves its level alone; Pre Delay is the time before the reverb ----
    {
        const auto tail = [&] (float depth)
        {
            auto fx = fresh();
            fx->setParam ("depth", depth);
            fx->setParam ("rate", 1.0f);
            fx->reset();
            auto x = sine (1000.0, 0.5, 0.2, 96000.0);
            x.resize ((size_t) (1.5 * 96000.0), 0.0f);
            return wetOf (*fx, x);
        };
        const auto still = tail (0.0f), again = tail (0.0f), moved = tail (10.0f);
        double same = 0.0, apart = 0.0;
        for (size_t i = 60000; i < still.size(); ++i)
        {
            same = std::max (same, (double) std::abs (still[i] - again[i]));
            apart = std::max (apart, (double) std::abs (still[i] - moved[i]));
        }
        const double levels = db (rms (moved, 60000) / rms (still, 60000));

        const auto firstAt = [&] (float ms)
        {
            auto fx = fresh();
            fx->setParam ("predelay", ms);
            fx->reset();
            std::vector<float> x ((size_t) (0.4 * 96000.0), 0.0f);
            x[0] = 1.0f;
            return arrival (wetOf (*fx, x), 96000.0);
        };
        const double none = firstAt (0.0f), late = firstAt (100.0f);
        check (same == 0.0 && apart > 0.001 && std::abs (levels) < 1.5 && std::abs (late - none - 0.1) < 0.0005,
               "steelplate: with Depth at 0 the plate is still (the same sound twice); Depth 10 moves the tail and changes its level by only " + num (levels)
               + " dB; Pre Delay at 100 ms puts the reverb " + num ((late - none) * 1000.0, 1) + " ms later");
    }

    // ---- at 44.1 and 48 kHz it is the same plate ----
    {
        const auto at = [&] (double rate)
        {
            auto fx = fresh (rate, 1, 2.0f);
            const auto x = softHiss (3.0, 0.1, rate, 3);
            const auto y = wetOf (*fx, x);
            return db (windowRms (y, 2.0, 3.0, rate) / windowRms (x, 2.0, 3.0, rate));
        };
        const double l96 = at (96000.0), l48 = at (48000.0), l44 = at (44100.0);
        const double t48 = 60.0 / bandFall (1, 2.0f, 500.0, 48000.0), t44 = 60.0 / bandFall (1, 2.0f, 500.0, 44100.0);
        check (std::abs (l48 - l96) < 1.0 && std::abs (l44 - l96) < 1.5 && std::abs (t48 - 2.0) < 0.3 && std::abs (t44 - 2.0) < 0.3,
               "steelplate: the same plate at every rate (as loud at 48 and 44.1 kHz as at 96 kHz within " + num (std::max (std::abs (l48 - l96), std::abs (l44 - l96)))
               + " dB; 2 s rings " + num (t48, 2) + " and " + num (t44, 2) + " s)");
    }
}

} // namespace gigrig::fx
