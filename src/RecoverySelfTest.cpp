#include "SelfTest.h"
#include "AudioEngine.h"
#include "Health.h"
#include "Recovery.h"
#include "RemoteApi.h"
#include "SongBook.h"

#include <iostream>
#include <cmath>
#include <cstring>
#include <memory>
#include <thread>

// Checks for crash recovery (docs/crash-recovery.md), part "recover". A looper is driven the way the audio device
// drives it, with a pretend instrument whose every sample is known; its loops are kept on disk, the looper is thrown
// away (the "crash"), and a new one is handed the files. What it then plays is held to the sample against the
// looper that never crashed.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;

    /** A looper with a pretend instrument on every socket and a record of what return 5 carried. On the heap in
        every check (the Windows compiler gives each one in a long function its own room on the stack). */
    struct Rig
    {
        static constexpr int inputs = 16, block = 64;

        Looper looper;
        double rate;
        juce::int64 time = 0;
        std::vector<float> heard;

        explicit Rig (double sampleRate = 48000.0, const char* song = "Standard layout") : rate (sampleRate)
        {
            looper.prepare (rate, 30.0);
            looper.setCompensation (0);
            LooperOptions options;
            options.firstLoopLeadMs = 0;
            looper.setOptions (options);
            looper.setSong (selfTestSong (song));
            run (block * 4);
        }

        static float instrument (juce::int64 t, int socket)
        {
            auto x = (juce::uint64) (t + 1000003) * 0x9E3779B97F4A7C15ull + (juce::uint64) (socket + 1) * 0xBF58476D1CE4E5B9ull;
            x ^= x >> 31;  x *= 0x94D049BB133111EBull;  x ^= x >> 29;
            return (float) ((double) (x >> 40) / (double) (1 << 24) - 0.5) * 0.25f;
        }

        void run (juce::int64 samples)
        {
            std::vector<std::vector<float>> in ((size_t) inputs, std::vector<float> ((size_t) block)), out ((size_t) numLoopOutputs, std::vector<float> ((size_t) block));
            std::vector<const float*> inPointers;
            std::vector<float*> outPointers;

            for (auto& c : in)   inPointers.push_back (c.data());
            for (auto& c : out)  outPointers.push_back (c.data());

            for (const auto end = time + samples; time < end; time += block)
            {
                for (int ch = 0; ch < 10; ++ch)
                    for (int i = 0; i < block; ++i)
                        in[(size_t) ch][(size_t) i] = instrument (time + i, ch);

                for (auto& c : out)
                    std::fill (c.begin(), c.end(), 0.0f);

                looper.process (inPointers.data(), inputs, outPointers.data(), block);
                heard.insert (heard.end(), out[4].begin(), out[4].end());
            }
        }

        void seconds (double s)     { run ((juce::int64) (s * rate / block) * block); }

        juce::int64 tap (int sw)
        {
            const auto at = time;
            PedalEvent e;
            e.kind = PedalEvent::Kind::down;
            e.sw = sw;
            looper.pedal (e);
            run (block * 8);
            e.kind = PedalEvent::Kind::up;
            looper.pedal (e);
            run (block);
            return at;
        }

        TrackView track (int t) const       { return looper.snapshot().track[(size_t) t]; }

        juce::String songName() const
        {
            const auto s = looper.song();
            char name[sizeof (s.name) + 1] = {};
            std::memcpy (name, s.name, sizeof (s.name));
            return juce::String::fromUTF8 (name);
        }

        juce::String mark() const           { return recovery::layoutMark (looper.song(), looper.options()); }

        /** Hands this looper the loops kept in a folder, as the app does after a crash. Returns the tracks put back, one bit each. */
        int putBack (const juce::File& folder, juce::String& why, int* read = nullptr)
        {
            Looper::RestoreSet set;
            const int count = recovery::readSet (folder, songName(), mark(), rate, set, why);

            if (read != nullptr)
                *read = count;

            if (count == 0)
                return 0;

            const auto s = looper.song();
            std::memcpy (set.song, s.name, sizeof (set.song));
            looper.restore (set);
            run (block * 2);
            return looper.restoreResult();
        }
    };

    /** The biggest difference between two rigs' sound over 'count' samples, each from its own starting point. */
    float apart (const Rig& a, juce::int64 fromA, const Rig& b, juce::int64 fromB, juce::int64 count)
    {
        if (fromA < 0 || fromB < 0 || fromA + count > (juce::int64) a.heard.size() || fromB + count > (juce::int64) b.heard.size())
            return 1000.0f;

        float worst = 0.0f;

        for (juce::int64 i = 0; i < count; ++i)
            worst = juce::jmax (worst, std::abs (a.heard[(size_t) (fromA + i)] - b.heard[(size_t) (fromB + i)]));

        return worst;
    }

    float loudest (const Rig& a, juce::int64 from, juce::int64 count)
    {
        float worst = 0.0f;

        for (juce::int64 i = from; i < from + count && i < (juce::int64) a.heard.size(); ++i)
            worst = juce::jmax (worst, std::abs (a.heard[(size_t) i]));

        return worst;
    }

    int loopFiles (const juce::File& folder)
    {
        return folder.findChildFiles (juce::File::findFiles, false, "*.loop").size();
    }

    /** Two loops (track 1 with an overdub, track 2) made with the same presses at the same samples in any rig. */
    void makeTwoLoops (Rig& rig, LoopKeeper* keeper, juce::int64& clock)
    {
        const auto keep = [&] { if (keeper != nullptr) { keeper->step (clock); clock += 500; keeper->step (clock); clock += 500; } };

        rig.tap (0);                    // track 1 records
        rig.seconds (2.0);
        keep();                         // while it records: nothing may be kept
        rig.tap (0);                    // and plays
        rig.seconds (0.5);
        keep();
        rig.tap (2);                    // track 2 waits for the bar, records
        rig.seconds (3.0);
        rig.tap (2);                    // closes at the bar
        rig.seconds (3.0);
        keep();
        rig.tap (0);                    // track 1 overdubs
        rig.seconds (1.0);
        keep();                         // in the middle of the overdub
        rig.tap (0);                    // overdub ends
        rig.seconds (1.0);
        keep();
    }
}

void runRecoverySelfTest (const Check& check);

void runRecoverySelfTest (const Check& check)
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test recovery");
    root.deleteRecursively();
    root.createDirectory();

    // =========================================================================
    // Running.txt: was the last run closed the ordinary way, and how long ago
    // =========================================================================
    {
        const auto folder = root.getChildFile ("marker");
        const juce::int64 t0 = 1800000000000;
        const auto none = recovery::readRunning (folder);
        const bool wrote = recovery::writeRunning (folder, t0, "test");
        const auto last = recovery::readRunning (folder);

        check (! none.endedBadly && ! recovery::isComeBack (none, t0), "recovery: with no Running file the last run closed the ordinary way: an ordinary start");
        check (wrote && last.endedBadly && last.aliveMs == t0 && last.build == "test", "recovery: a Running file left behind says the last run did not close, and when it was last alive");
        check (recovery::isComeBack (last, t0 + 5 * 60000) && recovery::isComeBack (last, t0 + 15 * 60000),
               "recovery: a start within 15 minutes of that is a come-back in the middle of a set");
        check (! recovery::isComeBack (last, t0 + 16 * 60000) && ! recovery::isComeBack (last, t0 - 1000),
               "recovery: a start later than that (the rig switched off at the wall after a gig), or a clock that went backwards, is a fresh start");

        folder.getChildFile (recovery::onPurposeFile).replaceWithText ("");
        const auto onPurpose = recovery::readRunning (folder);
        check (! onPurpose.endedBadly && ! folder.getChildFile (recovery::onPurposeFile).existsAsFile() && recovery::readRunning (folder).endedBadly,
               "recovery: the update script's close is on purpose: the next start is an ordinary one, once");
    }

    // =========================================================================
    // Loops kept and put back: to the sample
    // =========================================================================
    {
        const auto folder = root.getChildFile ("loops");
        auto a = std::make_unique<Rig>(), plain = std::make_unique<Rig>();
        LoopKeeper keeper (a->looper, folder);
        juce::int64 clock = 1000;

        makeTwoLoops (*a, &keeper, clock);
        makeTwoLoops (*plain, nullptr, clock);

        check (a->heard.size() == plain->heard.size() && apart (*a, 0, *plain, 0, (juce::int64) a->heard.size()) == 0.0f,
               "recovery: a rig whose loops are being kept sends exactly what a rig that keeps nothing sends (every sample of two loops and an overdub)");
        check (a->track (0).hasOverdub && a->track (1).hasAudio && keeper.loopsOnDisk() == 2 && loopFiles (folder) == 2 && keeper.trouble().isEmpty(),
               "recovery: both finished loops are on the drive, one file each, and the files of older takes are gone ("
                 + juce::String (keeper.filesWritten()) + " written, " + juce::String (loopFiles (folder)) + " left)");

        // What the rig that never crashed does next: all stop, then one track, the other joining, all stop, all start.
        const auto encore = [] (Rig& rig)
        {
            const auto from = rig.tap (0);      // track 1 plays from the top
            rig.seconds (0.7);
            rig.tap (2);                        // track 2 joins where it belongs
            rig.seconds (5.0);
            rig.tap (8);                        // all stop
            rig.seconds (0.5);
            rig.tap (8);                        // all start
            rig.seconds (5.0);
            return from;
        };

        a->tap (8);                             // all stop
        a->seconds (0.5);
        keeper.step (clock += 500);
        keeper.step (clock += 500);
        const int writtenBefore = keeper.filesWritten();

        // The crash: a new looper, the same song, the files.
        auto b = std::make_unique<Rig>();
        juce::String why;
        int read = 0;
        const int mask = b->putBack (folder, why, &read);
        const auto sa = a->looper.snapshot(), sb = b->looper.snapshot();

        check (read == 2 && mask == 0b11 && why.isEmpty(), "recovery: after the crash both loops are read back whole and handed to the new looper");
        check (sb.track[0].state == TrackState::stopped && sb.track[1].state == TrackState::stopped && sb.track[0].hasAudio && sb.track[0].hasOverdub
                 && sb.track[1].hasAudio && ! sb.track[1].hasOverdub && ! sb.running && sb.track[2].state == TrackState::empty,
               "recovery: the loops come back stopped, the overdub still an overdub, and nothing plays by itself");
        check (sb.tempoKnown && std::abs (sb.bpm - sa.bpm) < 1.0e-9 && sb.track[0].seconds == sa.track[0].seconds && sb.track[1].seconds == sa.track[1].seconds
                 && sb.track[1].bars == sa.track[1].bars,
               "recovery: the tempo and each loop's length are what they were (" + juce::String (sb.bpm, 2) + " BPM, " + juce::String (sb.track[1].bars, 0) + " bars on track 2)");
        check (loudest (*b, 0, (juce::int64) b->heard.size()) == 0.0f, "recovery: putting the loops back makes no sound");

        const auto fromA = encore (*a), fromB = encore (*b);
        const auto count = a->time - fromA;
        check (b->time - fromB == count && loudest (*a, fromA, count) > 0.05f && apart (*a, fromA, *b, fromB, count) == 0.0f,
               "recovery: played again (one track, the other joining, all stop, all start) the loops put back are the loops that were recorded, sample for sample, in step with each other ("
                 + juce::String (count) + " samples, biggest difference " + juce::String (apart (*a, fromA, *b, fromB, count), 9) + ")");

        // Undo hides the overdub: only the list of loops is written again, never the sound.
        a->tap (8);
        b->tap (8);
        a->seconds (0.5);
        b->seconds (0.5);
        a->tap (7);                             // undo: track 1's overdub is hidden
        a->seconds (0.5);
        keeper.step (clock += 500);
        keeper.step (clock += 500);
        check (a->track (0).overdubUndone && keeper.filesWritten() == writtenBefore && loopFiles (folder) == 2,
               "recovery: stopping, starting and undo write only the short list of loops again, never a loop's sound (" + juce::String (keeper.filesWritten()) + " files written so far)");

        auto c = std::make_unique<Rig>();
        const int maskC = c->putBack (folder, why);
        check (maskC == 0b11 && c->track (0).overdubUndone, "recovery: an overdub hidden by undo comes back hidden");

        const auto hidden = [] (Rig& rig)
        {
            const auto from = rig.tap (8);      // all start: track 1 without its overdub
            rig.seconds (3.0);
            rig.tap (7);                        // redo: the overdub is back
            rig.seconds (3.0);
            return from;
        };

        const auto fromA2 = hidden (*a), fromC = hidden (*c);
        check (apart (*a, fromA2, *c, fromC, a->time - fromA2) == 0.0f && ! c->track (0).overdubUndone,
               "recovery: and redo brings it back, sample for sample as on the rig that never crashed (undo still knows its track)");

        // A loop that already plays is never touched by a second hand-over.
        const auto before = c->heard.size();
        juce::String why2;
        const int again = c->putBack (folder, why2);
        c->seconds (1.0);
        a->seconds (1.0 + 2.0 * Rig::block / a->rate);
        check (again == 0 && apart (*a, (juce::int64) a->heard.size() - 48000, *c, (juce::int64) c->heard.size() - 48000, 48000) == 0.0f && before > 0,
               "recovery: a looper that already holds loops is handed nothing, and plays on untouched");
    }

    // =========================================================================
    // Never half a loop
    // =========================================================================
    {
        const auto folder = root.getChildFile ("half");
        auto a = std::make_unique<Rig>(), ref = std::make_unique<Rig>();
        LoopKeeper keeper (a->looper, folder);
        juce::int64 clock = 1000;

        const auto firstLoop = [] (Rig& rig)
        {
            rig.tap (0);
            rig.seconds (2.0);
            rig.tap (0);
            rig.seconds (1.0);
        };

        firstLoop (*a);
        firstLoop (*ref);
        keeper.step (clock += 500);
        keeper.step (clock += 500);
        const int written = keeper.filesWritten();

        a->tap (0);                     // an overdub begins and is still going when the app dies
        a->seconds (1.3);
        keeper.step (clock += 500);
        keeper.step (clock += 500);

        check (written == 1 && keeper.filesWritten() == 1 && loopFiles (folder) == 1 && a->track (0).state == TrackState::overdubbing,
               "recovery: while an overdub is being made nothing new is written: the drive holds the loop as it last stood finished");

        auto b = std::make_unique<Rig>();
        juce::String why;
        const int mask = b->putBack (folder, why);
        const auto fromRef = (ref->tap (8), ref->seconds (0.5), ref->tap (8));
        ref->seconds (4.0);
        const auto fromB = b->tap (8);
        b->seconds (4.0);

        check (mask == 0b1 && ! b->track (0).hasOverdub && apart (*ref, fromRef, *b, fromB, ref->time - fromRef) == 0.0f,
               "recovery: a crash in the middle of an overdub brings the loop back as it was before that overdub, to the sample");

        // Track 2 starts its first recording, which finishes track 1's overdub (one recording at a time).
        a->tap (2);
        a->seconds (1.0);
        keeper.step (clock += 500);
        keeper.step (clock += 500);
        recovery::Index index;
        const bool parsed = recovery::Index::fromText (folder.getChildFile (recovery::indexFile).loadFileAsString(), index);

        check (! a->track (1).hasAudio && a->track (1).state != TrackState::empty && keeper.filesWritten() == 2 && loopFiles (folder) == 1 && parsed
                 && index.track[0].hasDub && index.track[1].file.isEmpty(),
               "recovery: the overdub is kept once it is finished, and a first recording that has only just been started is not on the drive at all ("
                 + trackStateName (a->track (1).state) + ", " + juce::String (keeper.filesWritten()) + " written, " + juce::String (loopFiles (folder)) + " on the drive, "
                 + (parsed ? juce::String (index.track[0].hasDub ? "overdub" : "no overdub") + " / " + index.track[1].file : juce::String ("no list")) + ")");
    }

    // =========================================================================
    // The copier at work on its own thread while the looper is busy on another
    // =========================================================================
    {
        const auto folder = root.getChildFile ("busy");
        auto a = std::make_unique<Rig>();
        LoopKeeper keeper (a->looper, folder);
        keeper.settleMs = 0;            // as eager as it can be: every copy races the audio
        std::atomic<bool> done { false };
        juce::int64 clock = 1000;

        std::thread copier ([&]
        {
            while (! done.load())
            {
                keeper.step (clock += 1);
                std::this_thread::yield();
            }
        });

        a->tap (0);
        a->seconds (1.0);
        a->tap (0);

        for (int i = 0; i < 10; ++i)
        {
            a->seconds (0.3);
            a->tap (0);                 // overdub
            a->seconds (0.4);
            a->tap (0);                 // and out

            if (i % 3 == 2)
                a->tap (7);             // undo now and then
        }

        a->seconds (0.5);
        a->tap (8);                     // all stop
        a->seconds (0.3);
        done.store (true);
        copier.join();
        keeper.step (clock += 1000);
        keeper.step (clock += 1000);

        auto b = std::make_unique<Rig>();
        juce::String why;
        const int mask = b->putBack (folder, why);
        const auto fromA = a->tap (8), fromB = b->tap (8);
        a->seconds (3.0);
        b->seconds (3.0);

        check (mask == 0b1 && loopFiles (folder) == 1 && keeper.trouble().isEmpty() && loudest (*a, fromA, a->time - fromA) > 0.05f
                 && apart (*a, fromA, *b, fromB, a->time - fromA) == 0.0f,
               "recovery: with the copier racing ten overdubs and undos on another thread, what ends up on the drive is still the loop as it stands, sample for sample ("
                 + juce::String (keeper.filesWritten()) + " files written on the way)");
    }

    // =========================================================================
    // Cleared, another song, switched off: nothing stays on the drive
    // =========================================================================
    {
        const auto folder = root.getChildFile ("cleared");
        auto a = std::make_unique<Rig>();
        LoopKeeper keeper (a->looper, folder);
        juce::int64 clock = 1000;
        makeTwoLoops (*a, &keeper, clock);
        const bool had = loopFiles (folder) == 2 && folder.getChildFile (recovery::indexFile).existsAsFile();

        a->looper.clearAll();
        a->seconds (0.2);
        keeper.step (clock += 500);
        check (had && loopFiles (folder) == 0 && ! folder.getChildFile (recovery::indexFile).existsAsFile() && keeper.loopsOnDisk() == 0,
               "recovery: Clear all takes the loops off the drive too");

        makeTwoLoops (*a, &keeper, clock);
        const bool hadAgain = loopFiles (folder) == 2;
        a->looper.setSong (selfTestSong ("One press per track"));
        keeper.step (clock += 500);     // the new song has not reached the audio thread yet: the keeper waits
        const bool waited = loopFiles (folder) == 2;
        a->seconds (0.2);
        keeper.step (clock += 500);
        check (hadAgain && waited && loopFiles (folder) == 0 && ! folder.getChildFile (recovery::indexFile).existsAsFile(),
               "recovery: loading another song (which clears every loop) takes them off the drive, and never files one song's loops under another's name");
    }

    // =========================================================================
    // Files that cannot be trusted are left out
    // =========================================================================
    {
        const auto folder = root.getChildFile ("damaged");
        auto a = std::make_unique<Rig>();
        LoopKeeper keeper (a->looper, folder);
        juce::int64 clock = 1000;
        makeTwoLoops (*a, &keeper, clock);

        recovery::Index index;
        const bool parsed = recovery::Index::fromText (folder.getChildFile (recovery::indexFile).loadFileAsString(), index);
        recovery::Index again;
        check (parsed && index.numLoops() == 2 && index.track[0].hasDub && recovery::Index::fromText (index.toText(), again) && again.toText() == index.toText()
                 && index.song.trim() == "Standard layout" && index.rate == 48000.0,
               "recovery: the list of loops reads back as it was written");

        auto wrongSong = std::make_unique<Rig> (48000.0, "One press per track");
        auto wrongRate = std::make_unique<Rig> (96000.0);
        juce::String whySong, whyRate, whyLayout;
        int read = 0;
        const int maskSong = wrongSong->putBack (folder, whySong, &read);
        const int maskRate = wrongRate->putBack (folder, whyRate);

        auto wrongLayout = std::make_unique<Rig>();
        auto options = wrongLayout->looper.options();
        options.inputFor[1] = 3;        // the acoustic now arrives on another socket
        wrongLayout->looper.setOptions (options);
        wrongLayout->run (Rig::block * 2);
        const int maskLayout = wrongLayout->putBack (folder, whyLayout);

        check (maskSong == 0 && read == 0 && whySong.contains ("not the song loaded now") && maskRate == 0 && whyRate.contains ("kHz") && maskLayout == 0 && whyLayout.contains ("layout"),
               "recovery: loops are only put back into the song, the looper layout and the sample rate they were made in, and it says why not");

        // The hand-over itself also refuses a looper that has moved on to another song in the meantime.
        {
            auto moved = std::make_unique<Rig>();
            Looper::RestoreSet set;
            juce::String why;
            const int count = recovery::readSet (folder, moved->songName(), moved->mark(), moved->rate, set, why);
            const auto s = moved->looper.song();
            std::memcpy (set.song, s.name, sizeof (set.song));
            moved->looper.setSong (selfTestSong ("One press per track"));
            moved->looper.restore (set);
            moved->run (Rig::block * 4);
            check (count == 2 && moved->looper.restoreResult() == 0 && ! moved->looper.holdsAnything(),
                   "recovery: a song loaded between reading the files and handing them over wins: nothing is put back");
        }

        // One file cut short, the other with one sample changed.
        const auto first = folder.getChildFile (index.track[0].file), second = folder.getChildFile (index.track[1].file);
        juce::MemoryBlock data;
        second.loadFileAsData (data);
        const auto whole = data.getSize();
        static_cast<char*> (data.getData())[whole / 2] ^= 0x10;
        second.replaceWithData (data.getData(), whole);

        auto b = std::make_unique<Rig>();
        juce::String why;
        const int maskOne = b->putBack (folder, why, &read);
        check (read == 1 && maskOne == 0b1 && why.contains ("damaged") && b->track (1).state == TrackState::empty,
               "recovery: a loop file with one sample changed does not add up and is left out; the good loop still comes back");

        first.loadFileAsData (data);
        first.replaceWithData (data.getData(), data.getSize() - 4096);
        auto c = std::make_unique<Rig>();
        const int maskNone = c->putBack (folder, why, &read);
        check (read == 0 && maskNone == 0 && ! c->looper.holdsAnything(), "recovery: a loop file cut short (a power cut while it was written) is left out");

        recovery::Index outside;
        check (recovery::Index::fromText ("rate = 48000\nsong = x\ntrack 1 = ../elsewhere.loop | length=10 | lanes=1\ntrack 2 = notes.txt | length=10 | lanes=1\n", outside) && outside.numLoops() == 0,
               "recovery: the list can only name loop files in its own folder");
    }

    // =========================================================================
    // The whole app: the song at every start, the loops after a crash, the health line, the page
    // =========================================================================
    {
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        const auto folder = root.getChildFile ("app"), settings = root.getChildFile ("recovery.txt");
        songDir.createDirectory();
        presetDir.createDirectory();
        const juce::int64 t0 = 1800000000000;

        struct App
        {
            std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
            std::unique_ptr<SongBook> book;
            std::unique_ptr<Recovery> recovery;
            std::vector<std::vector<float>> ins, outs;
            std::vector<const float*> inPtrs;
            std::vector<float*> outPtrs;
            juce::int64 t = 0;

            App (const juce::File& songs, const juce::File& presets, const juce::File& folder, const juce::File& settings)
            {
                engine->openSimulated (48000.0, 64, 16, 16);
                book = std::make_unique<SongBook> (*engine, songs, presets);
                book->load (0, "the app started", false);       // as the Looper tab does
                recovery = std::make_unique<Recovery> (*engine, *book, folder, settings);
                ins.assign (16, std::vector<float> (64, 0.0f));
                outs.assign (16, std::vector<float> (64, 0.0f));
                for (auto& v : ins)  inPtrs.push_back (v.data());
                for (auto& v : outs) outPtrs.push_back (v.data());
            }

            void run (double seconds)
            {
                for (int b = 0; b < (int) std::ceil (seconds * 48000.0 / 64.0); ++b)
                {
                    for (int s = 0; s < 16; ++s)
                        for (int i = 0; i < 64; ++i)
                            ins[(size_t) s][(size_t) i] = Rig::instrument (t + i, s);

                    t += 64;
                    engine->processBlock (inPtrs.data(), 16, outPtrs.data(), 16, 64);
                }
            }

            void tap (int sw)
            {
                PedalEvent e;
                e.kind = PedalEvent::Kind::down;
                e.sw = sw;
                engine->looper().pedal (e);
                run (0.02);
                e.kind = PedalEvent::Kind::up;
                engine->looper().pedal (e);
                run (0.01);
            }

            int loops() const
            {
                int n = 0;

                for (const auto& tr : engine->looper().snapshot().track)
                    n += tr.hasAudio ? 1 : 0;

                return n;
            }
        };

        int target = -1;
        juce::String targetName;
        bool keptLoop = false, firstWasOrdinary = false;
        double loopSeconds = 0.0;

        {
            auto app = std::make_unique<App> (songDir, presetDir, folder, settings);
            app->recovery->begin (false, t0);
            firstWasOrdinary = ! app->recovery->cameBack() && app->recovery->comeBackText().isEmpty() && app->recovery->keepsLoops();

            target = app->book->entryNamed ("One press per track");
            app->book->load (target, "the self-test");
            targetName = app->book->currentEntry().name;
            app->run (0.1);
            app->recovery->tick (t0 + 1000);

            app->tap (0);
            app->run (2.0);
            app->tap (0);
            app->run (1.0);
            loopSeconds = app->engine->looper().snapshot().track[0].seconds;

            for (int i = 0; i < 4; ++i)
                app->recovery->work (t0 + 2000 + i * 500);

            app->recovery->tick (t0 + 9000);
            keptLoop = app->loops() == 1 && app->recovery->loopsOnDisk() == 1 && folder.getChildFile (recovery::indexFile).existsAsFile()
                         && folder.getChildFile (recovery::runningFile).existsAsFile();
            // The app dies here: nothing is closed the ordinary way.
        }

        check (firstWasOrdinary && target > 0 && targetName.isNotEmpty(), "recovery: a first start is an ordinary start, with Keep loops on");
        check (keptLoop, "recovery: in the app, a finished loop is on the drive a moment after it closes");

        {
            auto app = std::make_unique<App> (songDir, presetDir, folder, settings);
            PedalInput pedal;
            RemoteApi api (*app->engine, pedal, *app->book);
            api.setRecovery (app->recovery.get());
            const bool wasFirstSong = app->book->currentIndex() == 0;
            app->recovery->begin (false, t0 + 40000);           // 31 seconds after it was last alive

            check (wasFirstSong && app->recovery->cameBack() && app->book->currentIndex() == target && app->book->currentEntry().name == targetName,
                   "recovery: the start after a crash is a come-back, on the song that was loaded (\"" + targetName + "\", not the first in the list)");

            const auto liveBefore = api.live();
            const bool waiting = (bool) liveBefore["recover"]["back"] && ! (bool) liveBefore["recover"]["done"] && app->loops() == 0;

            // A Scarlett's start-up reopen still to come (the W1, 14 Dec 2026: it prepared the looper again and wiped the loops just
            // put back): nothing is read or handed over until it has been.
            app->engine->holdStartUpReopenForTest (true);
            app->run (0.05);
            app->recovery->tick (t0 + 40100);
            app->recovery->work (t0 + 40150);
            app->run (0.05);
            app->recovery->tick (t0 + 40200);
            const bool heldBack = app->loops() == 0 && ! (bool) api.live()["recover"]["done"] && folder.getChildFile (recovery::indexFile).existsAsFile();
            app->engine->holdStartUpReopenForTest (false);
            check (heldBack, "recovery: while the Scarlett's start-up reopen is still to come the loops wait on the drive and the screens do not say they are back");

            app->recovery->tick (t0 + 40250);       // the audio is open: read the files
            app->recovery->work (t0 + 40300);       // (the background thread) read, handed over
            app->run (0.05);                        // the audio thread takes them
            app->recovery->tick (t0 + 40500);

            const auto snap = app->engine->looper().snapshot();
            const auto text = app->recovery->comeBackText();
            const auto live = api.live();
            const auto lines = health::lines (api.healthInputs());
            bool healthSays = false;

            for (const auto& l : lines)
                healthSays = healthSays || (l.id == "recover" && l.level == health::info && l.text == text);

            check (waiting && app->loops() == 1 && snap.track[0].state == TrackState::stopped && ! snap.running && snap.track[0].seconds == loopSeconds,
                   "recovery: once the audio device is open the loop is back, stopped, as long as it was (" + juce::String (loopSeconds, 3) + " s)");
            check (text.contains ("1 loop is back") && text.contains (targetName) && healthSays && (bool) live["recover"]["back"] && (bool) live["recover"]["done"]
                     && live["recover"]["text"].toString() == text && health::worst (lines) != health::bad,
                   "recovery: the Rig screen's health list, the live data and the report all say what came back (\"" + text + "\")");
            check (app->recovery->reportText().contains ("CRASH RECOVERY") && app->recovery->reportText().contains ("1 loop is back"), "recovery: the report has its part");

            app->tap (8);       // all start
            app->run (1.0);
            check (app->engine->looper().snapshot().track[0].state == TrackState::playing && app->engine->looper().snapshot().track[0].peak > 0.01f,
                   "recovery: All start plays the loop that came back");

            // The loop is kept again from here (a second crash would bring it back again), and the switch works.
            for (int i = 0; i < 4; ++i)
                app->recovery->work (t0 + 41000 + i * 500);

            const bool keptAgain = app->recovery->loopsOnDisk() == 1 && loopFiles (folder) == 1;
            const auto off = api.command (juce::JSON::parse ("{\"op\":\"recover.keep\",\"on\":false}"));
            app->recovery->work (t0 + 43000);
            const bool gone = loopFiles (folder) == 0 && ! folder.getChildFile (recovery::indexFile).existsAsFile() && ! (bool) api.live()["recover"]["keep"]
                                && settings.loadFileAsString().contains ("keep loops = no");
            const auto on = api.command (juce::JSON::parse ("{\"op\":\"recover.keep\",\"on\":true}"));

            for (int i = 0; i < 4; ++i)
                app->recovery->work (t0 + 44000 + i * 500);

            check (keptAgain && (bool) off["ok"] && gone && (bool) on["ok"] && loopFiles (folder) == 1 && (int) api.live()["recover"]["kept"] == 1,
                   "recovery: Keep loops off (order recover.keep) takes every loop off the drive and is remembered; on again, the loops that are there are kept");

            app->recovery->endCleanly();
            check (! folder.getChildFile (recovery::runningFile).existsAsFile() && loopFiles (folder) == 0 && folder.getChildFile (recovery::songFile).existsAsFile(),
                   "recovery: closing the app the ordinary way leaves no Running file and no loops, only the name of the song");
        }

        {
            auto app = std::make_unique<App> (songDir, presetDir, folder, settings);
            app->recovery->begin (false, t0 + 80000);
            app->run (0.05);
            app->recovery->tick (t0 + 80250);
            check (! app->recovery->cameBack() && app->book->currentIndex() == target && app->loops() == 0 && app->recovery->comeBackText().isEmpty(),
                   "recovery: an ordinary start loads the song that was loaded last, puts no loop back and says nothing");

            // A loop, then the plug is pulled, and the rig is next switched on the day after.
            app->tap (0);
            app->run (2.0);
            app->tap (0);
            app->run (1.0);

            for (int i = 0; i < 4; ++i)
                app->recovery->work (t0 + 81000 + i * 500);

            app->recovery->tick (t0 + 90000);
        }

        {
            const bool leftBehind = loopFiles (folder) == 1;
            auto app = std::make_unique<App> (songDir, presetDir, folder, settings);
            app->recovery->begin (false, t0 + 90000 + 20 * 60 * 60000);
            app->run (0.05);
            app->recovery->tick (t0 + 90000 + 20 * 60 * 60000 + 250);
            app->recovery->work (t0 + 90000 + 20 * 60 * 60000 + 300);
            app->run (0.05);
            check (leftBehind && ! app->recovery->cameBack() && app->loops() == 0 && loopFiles (folder) == 0 && app->recovery->reportText().contains ("started fresh"),
                   "recovery: switched off at the wall and started the next day is a fresh start: last night's loops are removed, never played");
        }
    }

    // =========================================================================
    // Random crashes (18 Dec 2026, the third round of the gig-critical review)
    // =========================================================================
    // The checks above each stage one crash by hand. This plays random feet on the looper (presses, quick second presses,
    // overdubs, undo, all start and stop, in several songs' layouts) with the loops being kept as the app keeps them, lets
    // the rig stand for two seconds, and pulls the plug. Whatever the looper held then is held to three promises:
    //   - a finished loop comes back exactly: its length, its place in the bar, its overdub and what undo had hidden,
    //     and every sample of every lane;
    //   - a track that held nothing comes back holding nothing (never last minute's loop);
    //   - a track that was still being recorded into comes back as nothing, or as the whole loop it was before.
    // GIGRIG_CRASH_ROUNDS=<n> plays more rounds, GIGRIG_CRASH_ROUND=<n> one round with a line for every step.
    {
        const int rounds = juce::jmax (1, juce::SystemStats::getEnvironmentVariable ("GIGRIG_CRASH_ROUNDS", "12").getIntValue());
        const int onlyRound = juce::SystemStats::getEnvironmentVariable ("GIGRIG_CRASH_ROUND", "-1").getIntValue();
        static const char* songs[] { "Standard layout", "One press per track", "Dreams", "Kiss Me", "Dirty Slap" };
        int wrong = 0, loopsBack = 0, crashes = 0;
        juce::String first;

        for (int round = 0; round < rounds; ++round)
        {
            if (onlyRound >= 0 && round != onlyRound)
                continue;

            const bool talk = onlyRound >= 0;
            juce::Random dice (9000 + round);
            const auto* song = songs[round % (int) std::size (songs)];
            const auto folder = root.getChildFile ("random crash " + juce::String (round));
            auto a = std::make_unique<Rig> (48000.0, song);
            LoopKeeper keeper (a->looper, folder);
            juce::int64 clock = 5000;

            // The app's background thread looks four times a second.
            const auto play = [&] (double seconds)
            {
                for (double left = seconds; left > 0.0; left -= 0.25)
                {
                    a->seconds (juce::jmin (0.25, left));
                    keeper.step (clock += (juce::int64) (1000.0 * juce::jmin (0.25, left)));
                }
            };

            const int steps = 6 + dice.nextInt (30);
            for (int k = 0; k < steps; ++k)
            {
                const int sw = dice.nextInt (9);
                a->tap (sw);
                if (dice.nextDouble() < 0.15)
                    a->tap (sw);                                    // a quick second press
                const double wait = dice.nextDouble() < 0.3 ? 0.05 + dice.nextDouble() * 0.3 : 0.3 + dice.nextDouble() * 2.5;
                play (wait);
                if (talk)
                    std::cout << "  step " << k << ": switch " << sw + 1 << ", then " << wait << " s" << std::endl;
            }

            // The rig stands until nothing has been written into any track for two seconds (a loop that waits for the
            // bar closes a while after the last press), so every finished loop has had its time to reach the drive. A
            // track left recording or overdubbing never falls quiet: after twelve seconds the plug is pulled anyway, and
            // a loop that closed in the last second and a half before it is one the drive may not have yet.
            std::array<double, numLoopTracks> quietFor {};
            {
                std::array<juce::uint32, numLoopTracks> last {};
                bool allStill = false;
                for (double stood = 0.0; stood < 12.0 && ! allStill; stood += 0.25)
                {
                    play (0.25);
                    allStill = true;
                    for (int t = 0; t < numLoopTracks; ++t)
                    {
                        const auto v = a->looper.keptView (t);
                        const bool still = v.audio == last[(size_t) t] && (v.quiet || ! v.hasBase);
                        quietFor[(size_t) t] = still ? quietFor[(size_t) t] + 0.25 : 0.0;
                        last[(size_t) t] = v.audio;
                        allStill = allStill && quietFor[(size_t) t] >= 2.0;
                    }
                }
            }

            // What the looper holds at the moment the plug is pulled.
            std::array<Looper::KeptView, numLoopTracks> viewA;
            auto keptA = std::make_unique<std::array<Looper::KeptTrack, numLoopTracks>>();
            std::array<bool, numLoopTracks> copiedA {};
            for (int t = 0; t < numLoopTracks; ++t)
            {
                juce::uint32 audio = 0;
                viewA[(size_t) t] = a->looper.keptView (t);
                copiedA[(size_t) t] = a->looper.copyTrack (t, (*keptA)[(size_t) t], audio);
            }

            if (talk)
            {
                for (int t = 0; t < numLoopTracks; ++t)
                {
                    const auto& v = viewA[(size_t) t];
                    const auto tv = a->track (t);
                    std::cout << "  at the crash, track " << t + 1 << ": loop " << (int) v.hasBase << ", quiet " << (int) v.quiet << ", length " << v.length << ", overdub " << (int) v.hasDub
                              << ", overdub hidden " << (int) v.dubUndone << ", loop hidden " << (int) v.undone << ", stopped " << (int) v.stopped << ", state " << (int) tv.state << std::endl;
                }
                std::cout << folder.getChildFile (recovery::indexFile).loadFileAsString() << std::endl;
            }

            // The crash, and the start after it.
            auto b = std::make_unique<Rig> (48000.0, song);
            juce::String why;
            const int mask = b->putBack (folder, why);
            ++crashes;

            for (int t = 0; t < numLoopTracks; ++t)
            {
                const auto& va = viewA[(size_t) t];
                const auto vb = b->looper.keptView (t);
                const bool back = (mask & (1 << t)) != 0;
                juce::String fault;

                if (back != vb.hasBase)
                    fault = "the looper says " + juce::String (back ? "it was put back but holds nothing" : "it holds a loop that was not put back");
                else if (! va.hasBase && back)
                    fault = "it held nothing at the crash and came back with a loop";
                else if (va.hasBase && va.quiet && ! back && quietFor[(size_t) t] >= 1.5)
                    fault = "its finished loop did not come back (" + why + ")";
                else if (va.hasBase && back && vb.length != va.length)
                    fault = "its loop came back " + juce::String (vb.length) + " samples long, not " + juce::String (va.length);
                else if (va.hasBase && va.quiet && back && quietFor[(size_t) t] >= 1.5)
                {
                    auto kb = std::make_unique<Looper::KeptTrack>();
                    juce::uint32 audio = 0;
                    const auto& ka = (*keptA)[(size_t) t];

                    if (! copiedA[(size_t) t] || ! b->looper.copyTrack (t, *kb, audio))
                        fault = "its loop could not be read out to compare";
                    else if (kb->phase != ka.phase || kb->lanes != ka.lanes || kb->hasDub != ka.hasDub || kb->dubUndone != ka.dubUndone || kb->undone != ka.undone)
                        fault = "its place in the bar, lanes, overdub or undo came back different (place " + juce::String (kb->phase) + " for " + juce::String (ka.phase)
                                  + ", overdub " + juce::String ((int) kb->hasDub) + " for " + juce::String ((int) ka.hasDub)
                                  + ", overdub hidden " + juce::String ((int) kb->dubUndone) + " for " + juce::String ((int) ka.dubUndone)
                                  + ", loop hidden " + juce::String ((int) kb->undone) + " for " + juce::String ((int) ka.undone) + ")";
                    else
                        for (int l = 0; l < ka.lanes && fault.isEmpty(); ++l)
                            if (kb->base[(size_t) l] != ka.base[(size_t) l] || (ka.hasDub && kb->dub[(size_t) l] != ka.dub[(size_t) l]))
                                fault = "its sound came back different (lane " + juce::String (l + 1) + ")";

                    ++loopsBack;
                }

                if (fault.isNotEmpty())
                {
                    ++wrong;
                    if (first.isEmpty())
                        first = "round " + juce::String (round) + " (" + song + "), track " + juce::String (t + 1) + ": " + fault;
                    if (talk)
                        std::cout << "  track " << t + 1 << ": " << fault << std::endl;
                }
            }

            folder.deleteRecursively();
        }

        check (wrong == 0 && (loopsBack > 0 || onlyRound >= 0),
               "recovery: after random feet and a pulled plug every finished loop comes back exactly, an empty track comes back empty and a loop being recorded never comes back in part ("
                 + juce::String (crashes) + " crashes, " + juce::String (loopsBack) + " loops compared sample for sample"
                 + (wrong == 0 ? juce::String() : ", " + juce::String (wrong) + " wrong; the first: " + first) + ")");
    }

    root.deleteRecursively();
}

} // namespace gigrig
