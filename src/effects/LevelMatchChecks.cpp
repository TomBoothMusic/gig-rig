// Checks for swapping drives (31 Dec 2026; LevelMatch.h): the table of drives, the bypass level a newly added drive
// starts at, the probe that listens for the Match button and the matcher itself. Plain C++, run with the effect checks.

#include "Chain.h"
#include "LevelMatch.h"
#include "Registry.h"
#include "bass9/PlayedGuitar.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace gigrig::fx
{

namespace
{
    constexpr double rate = bass9::made::rate;      // 96 kHz, the rig's own
    constexpr int block = 64;

    std::string num (double v, int places = 2)
    {
        char text[48];
        std::snprintf (text, sizeof (text), "%.*f", places, v);
        return text;
    }

    /** Three seconds of a made-up guitar at the level the rig really sees (peaks about -26 dBFS): strummed chords and
        two picked notes, played round and round. Three seconds is the length of a match's first listen, so what the
        match hears first is the whole of the playing; no two bars of real playing drive a pedal alike, and a match can
        only answer for the playing it heard. */
    const std::vector<float>& guitar()
    {
        static const std::vector<float> made = []
        {
            std::vector<float> x ((size_t) (3.0 * rate), 0.0f);
            const double chords[4][5] = { { 110.0, 164.8, 220.0, 277.2, 329.6 }, { 146.8, 220.0, 293.7, 370.0, 440.0 },
                                          { 82.4, 123.5, 164.8, 207.7, 246.9 },  { 98.0, 146.8, 196.0, 246.9, 392.0 } };
            unsigned seed = 11;

            for (int c = 0; c < 4; ++c)
                for (int s = 0; s < 2; ++s)
                    for (int n = 0; n < 5; ++n)
                    {
                        const double at = c * 0.68 + s * 0.33 + n * 0.012;
                        bass9::made::addPlayed (x, { at, chords[c][n], 0.5 + 0.1 * s, at + 0.32 }, seed++);
                    }

            bass9::made::addPlayed (x, { 2.72, 329.6, 0.6, 2.84 }, seed++);
            bass9::made::addPlayed (x, { 2.85, 392.0, 0.6, 2.97 }, seed++);

            float peak = 0.0f;
            for (const auto v : x) peak = std::max (peak, std::abs (v));
            const float gain = 0.05f / std::max (peak, 1.0e-9f);        // -26 dBFS
            for (auto& v : x) v *= gain;
            return x;
        }();

        return made;
    }

    /** A chain with one effect, played the guitar round and round. */
    struct Bench
    {
        Chain chain;
        size_t at = 0;
        bool silent = false;
        std::vector<float> last;

        explicit Bench (const SlotModel& slot)
        {
            chain.prepare (rate, block);
            ChainModel m;
            m.slots.push_back (slot);
            chain.setModel (m);
            run (0.3);
        }

        void run (double seconds, std::vector<float>* keep = nullptr)
        {
            const auto& g = guitar();
            float buffer[block];

            for (int b = 0; b < (int) (seconds * rate / block); ++b)
            {
                for (int i = 0; i < block; ++i)
                {
                    buffer[i] = silent ? 0.0f : g[at];
                    at = (at + 1) % g.size();
                }

                chain.process (buffer, block);
                if (keep != nullptr)
                    keep->insert (keep->end(), buffer, buffer + block);
            }

            chain.collectGarbage();
        }

        /** How many dB louder than its input the slot's output is, by the probe, over two turns of the guitar. */
        double loudnessDb()
        {
            chain.watchSlot (0);
            run (6.0);
            const auto h = chain.slotHeard();
            chain.watchSlot (-1);
            return h.db();
        }

        /** Runs a match to its end (the matcher ticked ten times a second of played time). Returns the seconds it took. */
        double match (LevelMatcher& m)
        {
            double took = 0.0;
            while (m.busy() && took < 60.0)
            {
                run (0.1);
                m.tick (0.1);
                took += 0.1;
            }
            return took;
        }
    };

    SlotModel plain (const std::string& type)       { return SlotModel { type, true, {}, {} }; }
}

void levelMatchChecks (const Check& check)
{
    // ---- the table ----
    {
        std::string missing, wrong;

        for (const auto& t : effectTypes())
        {
            const auto* d = driveLevelFor (t.id);

            if (t.group == "Drive" && d == nullptr)
                missing += " " + t.id;

            if (d == nullptr)
                continue;

            const auto fx = t.make();
            const int p = fx->paramIndex (d->id);

            if (t.group != "Drive" || p < 0)
                wrong += " " + t.id + " (no such level setting, or not a drive)";
            else if (t.retired != (d->bypass == DriveLevel::asItIs))
                wrong += " " + t.id + " (a drive on the Add list needs its bypass level; a retired one is left as it is)";
            else if (! t.retired && (d->bypass < fx->params()[(size_t) p].min || d->bypass > fx->params()[(size_t) p].max))
                wrong += " " + t.id + " (its bypass level is off the knob)";
            else if (! d->law.empty() && (d->law.size() != 11 || fx->params()[(size_t) p].unit == "dB" || fx->params()[(size_t) p].min != 0.0f || fx->params()[(size_t) p].max != 10.0f))
                wrong += " " + t.id + " (a knob's law is eleven figures, for a 0 to 10 knob)";
            else if (d->law.empty() && fx->params()[(size_t) p].unit != "dB")
                wrong += " " + t.id + " (a level that is not in dB needs its knob's law)";
        }

        for (const auto& d : driveLevels())
            if (findEffectType (d.type) == nullptr)
                wrong += std::string (" ") + d.type + " (no such effect)";

        check (missing.empty(), "swapping drives: every drive, boost and fuzz in the effects list is in the Match table with its level setting (LevelMatch.cpp)"
                                + (missing.empty() ? std::string() : "; missing:" + missing));
        check (wrong.empty(), "swapping drives: every line of the Match table names a drive's own level setting, a bypass level on the knob for one on the Add list, and a law for a knob that is not in dB"
                              + (wrong.empty() ? std::string() : "; wrong:" + wrong));
    }

    // ---- a newly added drive starts at its bypass level; a saved one is never touched ----
    {
        bool freshOk = true, savedOk = true, othersOk = true;

        for (const auto& t : effectTypes())
        {
            const auto* d = driveLevelFor (t.id);
            const auto fresh = SlotModel::fresh (t.id);

            if (d != nullptr && d->bypass != DriveLevel::asItIs)
            {
                freshOk = freshOk && fresh.param (d->id, -999.0f) == d->bypass;

                // A preset or song saved before this has the effect's own lines, or none for the level: read back, the
                // level is what the file says, or where the effect itself starts.
                const auto fx = t.make();
                const float own = fx->getParam (fx->paramIndex (d->id));
                const auto bare = ChainModel::fromText ("slot=" + t.id + "\non=1\n");
                const auto set = ChainModel::fromText ("slot=" + t.id + "\non=1\n" + d->id + "=" + num (own, 3) + "\n");
                Chain chain;
                chain.prepare (48000.0, block);
                chain.setModel (bare);
                savedOk = savedOk && bare.slots.size() == 1 && chain.effect (0) != nullptr && chain.effect (0)->getParam (chain.effect (0)->paramIndex (d->id)) == own
                          && set.slots.size() == 1 && std::abs (set.slots[0].param (d->id, -999.0f) - own) < 0.002f;
            }
            else if (d != nullptr)
                othersOk = othersOk && fresh.param (d->id, -999.0f) == -999.0f;
            else
                for (const auto& [k, v] : fresh.params)
                    othersOk = othersOk && (k == "circuit" || (t.id == "vibrato" && (k == "speed" || k == "depth"))
                                             || (t.id == "comp" && (k == "input" || k == "output" || k == "attack" || k == "release" || k == "ratio" || k == "mix")));   // the only other things fresh() writes
        }

        check (freshOk, "swapping drives: a drive newly added to a chain starts at its bypass level");
        check (savedOk, "swapping drives: a preset or song saved before reads as it did: the level its file says, or where the effect itself starts");
        check (othersOk, "swapping drives: a retired drive and every other effect are added as before");
    }

    // ---- each knob's law in the table is the effect's own ----
    for (const auto& d : driveLevels())
    {
        if (d.law.empty())
            continue;

        const auto level = [&d] (float knob)
        {
            auto fx = makeEffect (d.type);
            fx->setParam (d.id, knob);
            fx->prepare (48000.0, block);
            double sum = 0.0;
            float buffer[block];
            float* channels[1] = { buffer };
            int n = 0;

            for (int b = 0; b < 48000 / block; ++b)
            {
                for (int i = 0; i < block; ++i, ++n)
                    buffer[i] = 0.01f * (float) std::sin (6.283185307179586 * 440.0 * n / 48000.0);
                fx->process (channels, 1, block);
                if (b >= 24000 / block)
                    for (int i = 0; i < block; ++i)
                        sum += (double) buffer[i] * buffer[i];
            }

            return 10.0 * std::log10 (sum + 1.0e-30);
        };

        const double top = level (10.0f);
        double worst = 0.0;
        for (int k = 1; k <= 9; k += 2)
            worst = std::max (worst, std::abs (level ((float) k) - top - (double) d.law[(size_t) k]));

        // And between the numbers the table's straight lines are near the knob itself.
        const double between = std::abs (level (2.5f) - top - (double) levelDbAt (d, 2.5f));

        check (worst < 0.3 && between < 1.0, std::string ("swapping drives: the Match table's law for the ") + d.type + " " + d.id + " knob is the effect's own (worst "
                                             + num (worst) + " dB at a number, " + num (between) + " dB half way between two)");

        const float moved = levelMovedBy (d, 5.0f, -6.0f, 0.0f, 10.0f);
        check (std::abs (levelDbAt (d, moved) - (levelDbAt (d, 5.0f) - 6.0f)) < 0.01f && levelMovedBy (d, 5.0f, 200.0f, 0.0f, 10.0f) == 10.0f && levelMovedBy (d, 5.0f, -500.0f, 0.0f, 10.0f) == 0.0f,
               std::string ("swapping drives: 6 dB down on the ") + d.type + " knob is found through its law, and a move too far stops at the knob's end");
    }

    // ---- a newly added drive is near bypass loudness on a played guitar ----
    // (The levels were matched on Tom's own take with the full hearing model; this is a made-up guitar, whose notes die
    // quickly, and the probe's small model, so the band is wide, and wider downwards: a fuzz, which holds every note,
    // reads louder here than on real playing. It is here to catch a drive added with no bypass level worked out: where
    // the effects themselves start they are 4 to 11 dB OVER bypass.)
    for (const auto& d : driveLevels())
    {
        if (d.bypass == DriveLevel::asItIs)
            continue;

        Bench bench (SlotModel::fresh (d.type));
        const double db = bench.loudnessDb();
        Bench own (plain (d.type));
        const double ownDb = own.loudnessDb();
        check (db < 3.0 && db > -8.0 && ownDb > db, std::string ("swapping drives: a newly added ") + d.type + " is near bypass loudness on a played guitar (" + num (db, 1)
                                                         + " dB; no more than 3 over or 8 under), where the effect's own starting level is " + num (ownDb, 1) + " dB over");
    }

    // ---- Match ----
    for (const auto& d : driveLevels())
    {
        // From the effect's own start (4 to 11 dB over bypass), and for the dB kind also from far too quiet.
        for (int from = 0; from < (d.law.empty() ? 2 : 1); ++from)
        {
            auto slot = plain (d.type);
            if (from == 1)
                slot.setParam (d.id, std::string (d.type) == "boost" ? 20.0f : -20.0f);

            Bench bench (slot);
            const float before = bench.chain.effect (0)->getParam (bench.chain.effect (0)->paramIndex (d.id));
            LevelMatcher matcher;
            const auto error = matcher.start (bench.chain, 0);
            const double took = bench.match (matcher);
            const float after = bench.chain.effect (0)->getParam (bench.chain.effect (0)->paramIndex (d.id));
            bench.run (0.5);
            const double left = bench.loudnessDb();
            const bool atEnd = after == bench.chain.effect (0)->params()[(size_t) bench.chain.effect (0)->paramIndex (d.id)].min;

            check (error.empty() && matcher.state() == LevelMatcher::State::done && (std::abs (left) <= 0.5 || (atEnd && left > 0.0)) && took < 12.0
                   && bench.chain.model().slots[0].param (d.id, -999.0f) == after && bench.chain.watchedSlot() == -1,
                   std::string ("Match: a ") + d.type + " at " + d.id + " " + num (before, 1) + " is set to " + num (after, 2) + " on a played guitar, " + num (left, 2)
                   + " dB from bypass loudness (within 0.5" + (atEnd ? ", or the knob at its end" : "") + "), in " + num (took, 1) + " s and " + std::to_string (matcher.round())
                   + " rounds; the chain's own copy of the setting has it and nothing listens afterwards [" + matcher.text() + "]");
        }
    }

    // ---- nobody playing: nothing changes ----
    {
        Bench bench (plain ("ts"));
        bench.silent = true;
        bench.run (0.5);
        LevelMatcher matcher;
        const auto error = matcher.start (bench.chain, 0);
        const double took = bench.match (matcher);
        check (error.empty() && matcher.state() == LevelMatcher::State::failed && bench.chain.effect (0)->getParam (bench.chain.effect (0)->paramIndex ("level")) == 0.0f
               && took >= LevelMatcher::giveUpSeconds - 0.2 && took < LevelMatcher::giveUpSeconds + 0.5 && matcher.text().find ("nothing was changed") != std::string::npos
               && bench.chain.watchedSlot() == -1,
               "Match: with nobody playing it gives up after ten seconds, says so and changes nothing [" + matcher.text() + "]");
    }

    // ---- what Match is not for ----
    {
        Bench gate (plain ("gate"));
        LevelMatcher matcher;
        const bool notADrive = ! matcher.start (gate.chain, 0).empty() && ! matcher.busy() && gate.chain.watchedSlot() == -1;

        auto off = plain ("bd");
        off.on = false;
        Bench bench (off);
        const bool switchedOff = ! matcher.start (bench.chain, 0).empty() && ! matcher.busy();
        const bool noSuchPlace = ! matcher.start (bench.chain, 3).empty();

        // The chain changes while it listens: it stops, and the new chain's effect is not moved.
        Bench moving (plain ("bd"));
        matcher.start (moving.chain, 0);
        moving.run (1.0);
        matcher.tick (1.0);
        ChainModel other;
        other.slots.push_back (plain ("ts"));
        moving.chain.setModel (other);
        moving.run (0.2);
        matcher.tick (0.2);
        const bool stopped = matcher.state() == LevelMatcher::State::failed && moving.chain.watchedSlot() == -1;
        moving.match (matcher);
        check (notADrive && switchedOff && noSuchPlace && stopped && moving.chain.effect (0)->getParam (moving.chain.effect (0)->paramIndex ("level")) == 0.0f,
               "Match: refused for an effect that is no drive, for one switched off and for an empty place, and it stops with nothing moved when the chain changes under it");
    }

    // ---- the level moved by something else while it works (1 Jan 2027, a review): it stops and leaves that level ----
    {
        // Tom turns the knob while it listens, and a song of the same shape loads over it while it settles after a move.
        const auto leftAlone = [] (bool byKnob)
        {
            Bench bench (plain ("bd"));
            LevelMatcher matcher;
            const bool started = matcher.start (bench.chain, 0).empty();
            const int level = bench.chain.effect (0)->paramIndex ("level");
            float tom = 0.0f;
            // Somewhere else on the knob, inside its range, as a hand would put it.
            const auto elsewhere = [&]
            {
                const auto& info = bench.chain.effect (0)->params()[(size_t) level];
                const float now = bench.chain.effect (0)->getParam (level), mid = 0.5f * (info.min + info.max);
                return std::abs (mid - now) > 0.1f * (info.max - info.min) ? mid : mid + 0.25f * (info.max - info.min);
            };

            if (byKnob)
            {
                bench.run (1.0);
                matcher.tick (1.0);
                tom = elsewhere();
                bench.chain.setParam (0, level, tom);
            }
            else
            {
                // Until its first move, then another model of the same shape (the same effect at another level).
                for (int i = 0; i < 200 && matcher.state() != LevelMatcher::State::settling && matcher.busy(); ++i)
                {
                    bench.run (0.1);
                    matcher.tick (0.1);
                }
                if (matcher.state() != LevelMatcher::State::settling)
                    return false;
                auto song = bench.chain.model();
                tom = elsewhere();
                song.slots[0].setParam ("level", tom);
                bench.chain.setModelGently (song);
            }

            bench.run (0.2);
            matcher.tick (0.2);
            const bool stopped = matcher.state() == LevelMatcher::State::failed && matcher.text().find ("moved") != std::string::npos
                                   && bench.chain.watchedSlot() == -1;
            bench.match (matcher);
            return started && stopped && std::abs (bench.chain.effect (0)->getParam (level) - tom) < 1.0e-4f
                     && std::abs (bench.chain.model().slots[0].param ("level", -99.0f) - tom) < 1.0e-4f;
        };

        check (leftAlone (true) && leftAlone (false),
               "Match: when the level is moved under it (Tom's knob while it listens, or a song of the same shape loaded while it settles) it stops, says so and leaves the level where it was put");
    }

    // ---- listening changes no sample, and with nothing asked nothing more is worked on ----
    {
        Bench a (plain ("bluescircuit")), b (plain ("bluescircuit"));
        std::vector<float> outA, outB;
        a.run (1.0, &outA);
        b.chain.watchSlot (0);
        b.run (1.0, &outB);
        const auto heard = b.chain.slotHeard();
        const auto none = a.chain.slotHeard();
        b.chain.watchSlot (-1);
        b.run (0.5, &outB);
        a.run (0.5, &outA);
        const auto after = b.chain.slotHeard();

        check (outA.size() == outB.size() && std::memcmp (outA.data(), outB.data(), outA.size() * sizeof (float)) == 0 && heard.seconds > 0.8 && heard.in > 0.0 && heard.out > 0.0,
               "Match: a chain that is being listened to plays the very samples of one that is not (and it did listen: " + num (heard.seconds, 2) + " s of playing heard)");
        check (none.seconds == 0.0 && none.in == 0.0 && none.out == 0.0 && after.seconds == 0.0 && after.in == 0.0 && a.chain.watchedSlot() == -1,
               "Match: with no match asked for nothing is listened to and nothing is added up, before one and after one");
    }

    // ---- the drive's own EQ (tools/drive_eq_into_presets.py puts a flat graphic EQ after the drive in each of Tom's drive presets) ----
    {
        bool wire = true;
        int delay = 0;

        for (const double r : { 48000.0, 96000.0 })
        {
            // Exactly as the script writes it: every band and the level at 0, in so many words.
            const auto m = ChainModel::fromText ("slot=bd\non=1\nslot=eq\non=1\nb100=0\nb200=0\nb400=0\nb800=0\nb1k6=0\nb3k2=0\nb6k4=0\nlevel=0\n");
            auto eq = makeEffect ("eq");
            for (const auto& [k, v] : m.slots[1].params)
                eq->setParam (k, v);
            eq->prepare (r, block);
            delay += eq->latencySamples();
            unsigned seed = 7;
            float in[block], out[block];
            float* channels[1] = { out };

            for (int b = 0; b < 2000; ++b)
            {
                for (int i = 0; i < block; ++i)
                {
                    seed = seed * 1664525u + 1013904223u;
                    in[i] = out[i] = ((float) (seed >> 8) / 8388608.0f - 1.0f) * (b < 1000 ? 0.9f : 0.02f);
                }
                eq->process (channels, 1, block);
                wire = wire && std::memcmp (in, out, sizeof (in)) == 0;
            }

            wire = wire && m.slots.size() == 2 && m.slots[1].type == "eq" && m.slots[1].params.size() == 8;
        }

        check (wire && delay == 0, "swapping drives: the graphic EQ set flat, as the drive EQ script writes it, is a wire: the very samples it was given, loud and quiet, at 48 and 96 kHz, and no delay");
    }

    // ---- the probe's ear ----
    {
        // A clean gain of 6 dB reads 6 dB; silence going in is never counted.
        auto slot = plain ("boost");
        slot.setParam ("boost", 6.0f);
        slot.setParam ("bright", 0.0f);
        Bench bench (slot);
        const double six = bench.loudnessDb();
        bench.silent = true;
        bench.run (0.5);
        bench.chain.watchSlot (0);
        bench.run (2.0);
        const auto quiet = bench.chain.slotHeard();
        check (std::abs (six - 6.0) < 0.3 && quiet.seconds == 0.0, "Match: its ear reads a plain 6 dB of gain as 6 dB (" + num (six) + ") and counts no silence");
    }
}

} // namespace gigrig::fx
