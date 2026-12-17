#include "SelfTest.h"
#include "Looper.h"

#include <cmath>
#include <iostream>
#include <functional>
#include <memory>
#include <vector>

// Random feet on the looper (17 Dec 2026, the review of the gig-critical code). The looper's other checks each
// play one story that somebody thought of. This one plays thousands of presses nobody thought of, in every song
// of the Song box, and holds the looper to what must be true whatever the feet do:
//
//   - every sample it plays is a number;
//   - what is heard does not depend on the size of the audio block (three rigs, blocks of 32, 64 and 256 samples,
//     pressed at the same samples, must play the same samples);
//   - with a smooth sound on every socket, nothing it plays jumps (a click): not at an undo or a redo, not when a
//     loop that is playing is cleared or thrown away by Undo, not when a song is loaded over playing loops.
//
// The first run of it found three faults, mended the same day (docs/handover.md, "The looper's random feet"), and
// each has a plain check of its own at the top. Part `feet` (GIGRIG_SELFTEST_ONLY=feet). For looking closer:
// GIGRIG_FEET_ROUNDS=<n> plays more rounds, GIGRIG_FEET_TALK=1 prints every click and difference, and
// GIGRIG_FEET_ROUND=<n> plays one round and prints the looper's log for each block size.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;

    struct Step
    {
        juce::int64 at = 0;         // a multiple of 256 samples
        int what = 0;               // 0 a press event, 1 clear all, 2 a new song
        PedalEvent event;
        int song = 0;
    };

    struct FeetRig
    {
        static constexpr int inputs = 16;

        Looper looper;
        double rate;
        int block;
        juce::int64 time = 0;
        std::vector<std::vector<float>> heard;      // each return, by time (a return that never sounded is left empty)
        size_t heardSize = 0;
        std::vector<LoopLogEntry> log;
        bool allNumbers = true;

        FeetRig (double sampleRate, int blockSize, const SongSetup& song, double seconds) : rate (sampleRate), block (blockSize)
        {
            looper.prepare (rate, 12.0);
            looper.setCompensation (384);
            looper.setOptions ({});
            looper.setSong (song);
            heard.resize ((size_t) numLoopOutputs);
            heardSize = (size_t) (seconds * rate) + 4096;
        }

        float heardAt (int r, juce::int64 t) const noexcept
        {
            const auto& h = heard[(size_t) r];
            return (size_t) t < h.size() ? h[(size_t) t] : 0.0f;
        }

        static float instrument (juce::int64 t, int socket, double rate) noexcept
        {
            // Smooth and different on every socket, so a jump in what is played is the looper's own.
            const double hz = 70.0 + 23.0 * socket;
            return 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) t / rate);
        }

        void runTo (juce::int64 end)
        {
            std::vector<std::vector<float>> in ((size_t) inputs, std::vector<float> ((size_t) block)), out ((size_t) numLoopOutputs, std::vector<float> ((size_t) block));
            std::vector<const float*> inPointers;
            std::vector<float*> outPointers;

            for (auto& c : in)   inPointers.push_back (c.data());
            for (auto& c : out)  outPointers.push_back (c.data());

            for (; time < end; time += block)
            {
                for (int ch = 0; ch < 10; ++ch)
                    for (int i = 0; i < block; ++i)
                        in[(size_t) ch][(size_t) i] = instrument (time + i, ch, rate);

                for (auto& c : out)
                    std::fill (c.begin(), c.end(), 0.0f);

                looper.process (inPointers.data(), inputs, outPointers.data(), block);

                for (int r = 0; r < numLoopOutputs; ++r)
                    for (int i = 0; i < block; ++i)
                    {
                        const auto x = out[(size_t) r][(size_t) i];
                        allNumbers = allNumbers && std::isfinite (x);

                        if (x != 0.0f && heard[(size_t) r].empty())
                            heard[(size_t) r].assign (heardSize, 0.0f);

                        if ((size_t) (time + i) < heard[(size_t) r].size())
                            heard[(size_t) r][(size_t) (time + i)] = x;
                    }

                LoopLogEntry entries[64];
                int count = 0;

                while ((count = looper.takeLog (entries, 64)) > 0)
                    log.insert (log.end(), entries, entries + count);
            }
        }

        void play (const std::vector<Step>& steps, juce::int64 end)
        {
            for (const auto& s : steps)
            {
                runTo (s.at);

                if (s.what == 0)        looper.pedal (s.event);
                else if (s.what == 1)   looper.clearAll();
                else                    looper.setSong (builtInSong (s.song));
            }

            runTo (end);
        }
    };

    /** A script of presses a pair of feet could make: presses, releases, holds, double-presses, now and then a
        press that only fires its combo, a clear, and (when asked) a change of song. */
    std::vector<Step> makeScript (juce::Random& random, double rate, double seconds, bool withSongs)
    {
        std::vector<Step> steps;
        const auto grid = [] (double samples) { return (juce::int64) (samples / 256.0) * 256; };
        juce::int64 at = grid (rate * 0.3);
        const auto end = grid (rate * (seconds - 4.0));
        int lastSw = -1;
        juce::int64 lastDown = -1000000;

        while (at < end)
        {
            const int dice = random.nextInt (100);

            if (dice < 2)
            {
                steps.push_back ({ at, 1, {}, 0 });
            }
            else if (withSongs && dice < 4)
            {
                steps.push_back ({ at, 2, {}, random.nextInt (numBuiltInSongs()) });
            }
            else
            {
                // Mostly the track switches and the three under them; now and then any switch at all.
                const int sw = random.nextInt (10) < 8 ? random.nextInt (9) : random.nextInt (numPedalSwitches);
                PedalEvent down;
                down.kind = PedalEvent::Kind::down;
                down.sw = sw;
                down.isDouble = sw == lastSw && at - lastDown < (juce::int64) (rate * 0.4);
                down.linksOnly = random.nextInt (25) == 0;
                steps.push_back ({ at, 0, down, 0 });
                lastSw = down.isDouble ? -1 : sw;
                lastDown = at;

                PedalEvent up = down;
                up.kind = PedalEvent::Kind::up;
                up.isDouble = up.linksOnly = false;

                if (random.nextInt (8) == 0)
                {
                    PedalEvent hold = up;
                    hold.kind = PedalEvent::Kind::hold;
                    at += grid (rate * 2.0);
                    steps.push_back ({ at, 0, hold, 0 });
                    at += grid (rate * (0.05 + 0.4 * random.nextDouble()));
                }
                else
                {
                    at += grid (rate * (0.02 + 0.15 * random.nextDouble()));
                }

                if (! down.linksOnly)
                    steps.push_back ({ at, 0, up, 0 });
            }

            // The next thing: often soon (a double-press, a second foot), sometimes after a few bars.
            const int gap = random.nextInt (10);
            at += juce::jmax<juce::int64> (256, grid (rate * (gap < 3 ? 0.03 + 0.25 * random.nextDouble() : gap < 8 ? 0.4 + 1.6 * random.nextDouble() : 2.0 + 5.0 * random.nextDouble())));
        }

        return steps;
    }

    /** The biggest step from one sample to the next on any return over [from, to), and where. */
    float biggestJump (const FeetRig& rig, juce::int64 from, juce::int64 to, juce::int64& where, int& onReturn)
    {
        float worst = 0.0f;

        for (int r = 0; r < numLoopOutputs; ++r)
        {
            const auto& h = rig.heard[(size_t) r];

            for (auto t = juce::jmax<juce::int64> (1, from); t < juce::jmin (to, (juce::int64) h.size()); ++t)
                if (const auto jump = std::abs (h[(size_t) t] - h[(size_t) (t - 1)]); jump > worst)
                {
                    worst = jump;
                    where = t;
                    onReturn = r;
                }
        }

        return worst;
    }
}

void runLooperFeetSelfTest (const Check& check);

void runLooperFeetSelfTest (const Check& check)
{
    // ---- the three faults the random feet found, each on its own ----
    {
        const double rate = 48000.0;
        const auto at = [rate] (double seconds) { return (juce::int64) (seconds * rate / 256.0) * 256; };
        const auto press = [] (FeetRig& rig, int sw)
        {
            PedalEvent e;
            e.sw = sw;
            e.kind = PedalEvent::Kind::down;
            rig.looper.pedal (e);
            rig.runTo (rig.time + 2048);
            e.kind = PedalEvent::Kind::up;
            rig.looper.pedal (e);
        };
        const auto loudest = [] (const FeetRig& rig, juce::int64 from, juce::int64 to)
        {
            float peak = 0.0f;

            for (int r = 0; r < numLoopOutputs; ++r)
                for (auto t = from; t < to; ++t)
                    peak = juce::jmax (peak, std::abs (rig.heardAt (r, t)));

            return peak;
        };

        juce::int64 where = 0;
        int onReturn = 0;

        // Switch 1 is track 1's rec/play and switch 8 is Undo/redo in the standard layout.
        // A loop with an overdub on it, playing: Undo hides the overdub and Undo again brings it back.
        auto rig = std::make_unique<FeetRig> (rate, 64, selfTestSong ("Standard layout"), 30.0);
        rig->runTo (at (0.5));   press (*rig, 0);        // record
        rig->runTo (at (2.5));   press (*rig, 0);        // play
        rig->runTo (at (3.0));   press (*rig, 0);        // overdub
        rig->runTo (at (4.5));   press (*rig, 0);        // play
        rig->runTo (at (7.0));
        const bool playing = loudest (*rig, at (6.0), at (7.0)) > 0.1f;
        const auto undoAt = rig->time;
        press (*rig, 7);
        rig->runTo (at (9.0));
        const auto redoAt = rig->time;
        press (*rig, 7);
        rig->runTo (at (11.0));

        check (playing && rig->looper.snapshot().track[0].hasOverdub && biggestJump (*rig, undoAt - 480, undoAt + 4800, where, onReturn) < 0.04f,
               "looper: undoing an overdub while the loop plays fades the overdub out in a few milliseconds, with no click");
        check (biggestJump (*rig, redoAt - 480, redoAt + 4800, where, onReturn) < 0.04f,
               "looper: bringing the overdub back with Undo again fades it in, with no click");

        // Only a first loop, playing: Undo throws it away. It fades out in 5 ms and then there is silence.
        rig = std::make_unique<FeetRig> (rate, 64, selfTestSong ("Standard layout"), 30.0);
        rig->runTo (at (0.5));   press (*rig, 0);
        rig->runTo (at (2.5));   press (*rig, 0);
        rig->runTo (at (5.0));
        const auto gone = rig->time;
        press (*rig, 7);
        rig->runTo (at (7.0));

        check (loudest (*rig, gone - 4800, gone) > 0.1f && rig->looper.snapshot().track[0].state == TrackState::empty
                 && biggestJump (*rig, gone - 480, gone + 4800, where, onReturn) < 0.04f && loudest (*rig, gone + 300, at (7.0)) == 0.0f,
               "looper: a first loop thrown away by Undo while it plays fades out in 5 ms (no click) and the track is empty at once");

        // The same for Clear all from the screen, and for a song loaded over loops that are playing.
        for (int way = 0; way < 2; ++way)
        {
            rig = std::make_unique<FeetRig> (rate, 64, selfTestSong ("Standard layout"), 30.0);
            rig->runTo (at (0.5));   press (*rig, 0);
            rig->runTo (at (2.5));   press (*rig, 0);
            rig->runTo (at (5.0));
            const auto cut = rig->time;

            if (way == 0)   rig->looper.clearAll();
            else            rig->looper.setSong (selfTestSong ("One press per track"));

            rig->runTo (at (7.0));
            check (loudest (*rig, cut - 4800, cut) > 0.1f && ! rig->looper.holdsAnything()
                     && biggestJump (*rig, cut - 480, cut + 4800, where, onReturn) < 0.04f && loudest (*rig, cut + 300, at (7.0)) == 0.0f,
                   way == 0 ? "looper: Clear all while a loop plays fades it out in 5 ms, with no click"
                            : "looper: loading a song over a loop that is playing fades the loop out in 5 ms, with no click");
        }
    }

    const double rate = 48000.0, seconds = 70.0;
    const auto end = (juce::int64) (seconds * rate / 256.0) * 256;
    const int rounds = juce::SystemStats::getEnvironmentVariable ("GIGRIG_FEET_ROUNDS", "16").getIntValue();
    const bool talk = juce::SystemStats::getEnvironmentVariable ("GIGRIG_FEET_TALK", {}).isNotEmpty();

    int numbersBad = 0, blocksDiffer = 0, clicks = 0;
    juce::String firstDiffer, firstClick;

    const int onlyRound = juce::SystemStats::getEnvironmentVariable ("GIGRIG_FEET_ROUND", "-1").getIntValue();

    for (int round = 0; round < rounds; ++round)
    {
        if (onlyRound >= 0 && round != onlyRound)
            continue;

        juce::Random random (1000 + round);
        const int songIndex = round % numBuiltInSongs();
        const auto song = builtInSong (songIndex);
        const auto steps = makeScript (random, rate, seconds, round % 3 == 2);

        std::unique_ptr<FeetRig> rigs[3];
        const int blocks[3] = { 64, 32, 256 };

        for (int k = 0; k < 3; ++k)
        {
            rigs[k] = std::make_unique<FeetRig> (rate, blocks[k], song, seconds);
            rigs[k]->play (steps, end);
            numbersBad += rigs[k]->allNumbers ? 0 : 1;
        }

        if (onlyRound >= 0)
            for (int k = 0; k < 3; ++k)
            {
                std::cerr << "---- block " << blocks[k] << std::endl;
                for (const auto& e : rigs[k]->log)
                    std::cerr << e.when << "  " << describeLogEntry (e, rate) << std::endl;
            }

        // The same samples whatever the block.
        for (int k = 1; k < 3; ++k)
        {
            float worst = 0.0f;
            juce::int64 where = -1;

            for (int r = 0; r < numLoopOutputs; ++r)
                for (juce::int64 t = 0; t < end; ++t)
                    if (const auto d = std::abs (rigs[0]->heardAt (r, t) - rigs[k]->heardAt (r, t)); d > worst)
                    {
                        worst = d;
                        where = t;
                    }

            if (worst > 1.0e-5f)
            {
                ++blocksDiffer;

                if (firstDiffer.isEmpty())
                    firstDiffer = "round " + juce::String (round) + " (" + song.title() + "), block " + juce::String (blocks[k]) + " against 64: "
                                    + juce::String (worst, 6) + " at sample " + juce::String (where);

                if (talk)
                    std::cerr << "DIFFER round " << round << " block " << blocks[k] << " worst " << worst << " at " << where << std::endl;
            }
        }

        // No clicks: look at each stretch between two log entries, and blame the entry before it.
        {
            auto& rig = *rigs[0];
            juce::int64 where = 0;
            int onReturn = 0;
            const float limit = 0.06f;

            for (size_t i = 0; i <= rig.log.size(); ++i)
            {
                const auto from = i == 0 ? 0 : rig.log[i - 1].when;
                const auto to = i < rig.log.size() ? rig.log[i].when : end;

                if (to <= from)
                    continue;

                const auto jump = biggestJump (rig, from, to, where, onReturn);

                if (jump <= limit)
                    continue;

                ++clicks;
                juce::String near;

                for (const auto& e : rig.log)
                    if (std::abs (e.when - where) <= 4800)
                        near << " [" << describeLogEntry (e, rate) << " @" << e.when << "]";

                const auto line = "round " + juce::String (round) + " (" + song.title() + "): a jump of " + juce::String (jump, 3) + " on return "
                                    + juce::String (onReturn + 1) + " at sample " + juce::String (where) + near;

                if (firstClick.isEmpty())
                    firstClick = line;

                if (talk)
                    std::cerr << "CLICK " << line << std::endl;
            }
        }
    }

    check (numbersBad == 0, "random feet: every sample the looper plays is a number, whatever is pressed");
    check (blocksDiffer == 0, "random feet: the looper plays the same samples whatever the size of the audio block" + (firstDiffer.isNotEmpty() ? " (" + firstDiffer + ")" : juce::String()));
    check (clicks == 0, "random feet: nothing the looper plays jumps (no click at an undo, a redo, a clear or a new song)" + (firstClick.isNotEmpty() ? " (" + firstClick + ")" : juce::String()));
}

} // namespace gigrig
