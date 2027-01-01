#include <map>
#include "MixMoves.h"
#include "AudioEngine.h"
#include "ClientCopy.h"
#include "DriveUpload.h"
#include "Launch.h"

#include <limits>
#include <cmath>
#include <functional>

// Checks for the virtual soundcheck and the recordings on the drive (28 Nov 2026), run by the
// automatic builds (GigRig --self-test): that a recording keeps a raw copy of every socket and says
// which is which, that a soundcheck plays those files into the sockets they came from sample for
// sample, goes round and round or stops by itself, leaves other sockets live, changes nothing
// while it is not playing, that the engine really hears it (a recording made of a soundcheck holds
// the same samples), the change of sample rate, and keeping, copying (checked), deleting and
// clearing recordings without ever touching one that is kept or in use.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;
    constexpr int block = 64;
    constexpr double twoPi = 6.283185307179586;

    struct Bench
    {
        AudioEngine engine;
        double rate;
        std::vector<std::vector<float>> ins, outs;
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        juce::int64 t = 0;
        std::function<float (int socket, juce::int64 time)> source = [] (int, juce::int64) { return 0.0f; };

        explicit Bench (double sampleRate) : rate (sampleRate)
        {
            engine.openSimulated (rate, block, 16, 16);
            ins.assign (16, std::vector<float> (block, 0.0f));
            outs.assign (16, std::vector<float> (block, 0.0f));
            for (auto& v : ins)  inPtrs.push_back (v.data());
            for (auto& v : outs) outPtrs.push_back (v.data());
        }

        bool tickEngine = false;        // the engine's own tick too (a soundcheck's Rec stops there)

        void run (int blocks)
        {
            for (int b = 0; b < blocks; ++b)
            {
                for (int s = 0; s < 16; ++s)
                    for (int i = 0; i < block; ++i)
                        ins[(size_t) s][(size_t) i] = source (s, t + i);

                t += block;
                engine.soundcheck().fillNow();
                engine.masterPlayer().fillNow();
                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);

                if (b % 16 == 15)
                {
                    engine.mixer().tick();
                    if (tickEngine) engine.tick();
                }
            }
        }
    };

    std::vector<float> wholeFile (const juce::File& f, double* rate = nullptr)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (f.existsAsFile() ? formats.createReaderFor (f) : nullptr);

        if (r == nullptr)
            return {};

        juce::AudioBuffer<float> buf (1, (int) r->lengthInSamples);
        r->read (&buf, 0, (int) r->lengthInSamples, 0, true, false);

        if (rate != nullptr)
            *rate = r->sampleRate;

        return { buf.getReadPointer (0), buf.getReadPointer (0) + buf.getNumSamples() };
    }

    double strength (const float* x, int n, double hz, double rate)
    {
        double re = 0.0, im = 0.0;

        for (int i = 0; i < n; ++i)
        {
            re += x[i] * std::cos (twoPi * hz * i / rate);
            im += x[i] * std::sin (twoPi * hz * i / rate);
        }

        return 2.0 * std::sqrt (re * re + im * im) / juce::jmax (1, n);
    }

    /** Plays a soundcheck straight from its queue (no engine), with silence plugged in, and keeps what each socket was given. */
    std::vector<std::vector<float>> playOut (Soundcheck& sc, int blocks, int sockets, bool* everLive = nullptr)
    {
        std::vector<std::vector<float>> silent ((size_t) sockets, std::vector<float> (block, 0.0f)), got ((size_t) sockets);
        std::vector<const float*> ptrs;
        for (auto& v : silent) ptrs.push_back (v.data());

        for (int b = 0; b < blocks; ++b)
        {
            sc.fillNow();
            const auto* fed = sc.feed (ptrs.data(), sockets, block);

            if (everLive != nullptr && fed == ptrs.data())
                *everLive = true;

            for (int s = 0; s < sockets; ++s)
                got[(size_t) s].insert (got[(size_t) s].end(), fed[s], fed[s] + block);
        }

        return got;
    }

    /** A song with the vocal's socket on track 1 (switch 1 records, plays, overdubs) and nothing waiting for a bar. */
    SongSetup loopSong (const char* name)
    {
        SongSetup song;
        juce::String (name).copyToUTF8 (song.name, sizeof (song.name));
        song.quantise = false;
        song.track[0].rcInputs = rcMic1;
        song.bank[0][0] = 1;        // T1 REC/PLAY
        return song;
    }

    PedalEvent foot (int sw, PedalEvent::Kind kind)
    {
        PedalEvent e;
        e.sw = sw;
        e.kind = kind;
        return e;
    }

    /** What the looper did, with the sample it did it on. */
    std::vector<LoopLogEntry> logOf (Looper& looper)
    {
        std::vector<LoopLogEntry> all (512), kept;
        all.resize ((size_t) looper.takeLog (all.data(), (int) all.size()));

        for (const auto& e : all)
            if (e.kind != LoopLogEntry::Kind::cleared && e.kind != LoopLogEntry::Kind::songLoaded)      // clearing before a soundcheck is not part of the performance
                kept.push_back (e);

        return kept;
    }

    /** Runs the bench one block at a time and keeps everything every return was sent. */
    void runKeeping (Bench& b, int blocks, std::vector<float>& kept)
    {
        for (int i = 0; i < blocks; ++i)
        {
            b.run (1);

            for (int k = 0; k < block; ++k)
            {
                float sum = 0.0f;

                for (int r = 0; r < 16; ++r)
                    sum += b.outs[(size_t) r][(size_t) k] * (float) (r + 1);

                kept.push_back (sum);
            }
        }
    }
}

static void runLoopReplaySelfTest (const Check& check, const juce::File& root)
{
    const auto base = root.getChildFile ("Loop recordings");
    Mixer::recordingFolderOverride = base;

    // ---- the looper acts on a press at its own sample, wherever the blocks fall ----
    {
        const auto run = [] (int firstBlock, bool timed, std::vector<float>& heard, std::vector<LoopLogEntry>& log)
        {
            Looper looper;
            looper.prepare (48000.0, 10.0);
            looper.setSong (loopSong ("Timing"));
            const juce::int64 presses[] = { 6400, 6464, 30400, 30464, 54400, 54464 };     // record, play, overdub: all on a 64-sample grid
            std::vector<float> in ((size_t) block), out ((size_t) block);
            juce::int64 t = 0;
            int next = 0;

            while (t < 96000)
            {
                const int n = t == 0 ? firstBlock : block;
                const float* ins[16] = {};
                float* outs[numLoopOutputs] = {};

                for (int i = 0; i < n; ++i)
                    in[(size_t) i] = 0.3f * (float) std::sin (twoPi * 331.0 * (double) (t + i) / 48000.0) * (float) (1 + ((t + i) / 4800) % 3);

                ins[5] = in.data();
                std::fill (out.begin(), out.end(), 0.0f);
                outs[4] = out.data();
                std::array<Looper::Timed, 8> list {};
                int count = 0;

                while (next < 6 && presses[next] < t + n)
                {
                    const auto e = foot (0, next % 2 == 0 ? PedalEvent::Kind::down : PedalEvent::Kind::up);

                    if (timed)
                    {
                        list[(size_t) count].offset = (int) (presses[next] - t);
                        list[(size_t) count].event = e;
                        ++count;
                    }
                    else
                        looper.pedal (e);       // lands at the start of this block, which is its own sample on the grid

                    ++next;
                }

                looper.setTimedPresses (list.data(), count);
                looper.process (ins, 16, outs, n);
                heard.insert (heard.end(), out.begin(), out.begin() + n);
                t += n;
            }

            std::vector<LoopLogEntry> all (512);
            all.resize ((size_t) looper.takeLog (all.data(), (int) all.size()));
            log = all;
        };

        std::vector<float> onGrid, offGrid;
        std::vector<LoopLogEntry> logA, logB;
        run (block, false, onGrid, logA);       // every press arrives at the start of a block, as a foot's does
        run (27, true, offGrid, logB);          // the same presses, now 37 samples into a block
        bool same = onGrid.size() >= 96000 && offGrid.size() >= 96000 && logA.size() == logB.size() && logA.size() >= 4;
        float loud = 0.0f;

        for (size_t i = 0; i < 96000 && same; ++i)
        {
            same = onGrid[i] == offGrid[i];
            loud = juce::jmax (loud, std::abs (onGrid[i]));
        }

        for (size_t i = 0; i < logA.size() && same; ++i)
            same = logA[i].kind == logB[i].kind && logA[i].when == logB[i].when && logA[i].a == logB[i].a;

        check (same && loud > 0.1f, "loops in a soundcheck: a press handed to the looper with its sample does exactly what a foot at that sample does (the same loop sample for sample, "
                                      + juce::String ((int) logA.size()) + " looper events at the same samples, with the press 37 samples into a block)");
    }

    // ---- through the whole engine at 48 kHz: noted while recording, made again in the soundcheck ----
    {
        auto bench = std::make_unique<Bench> (48000.0);
        auto& b = *bench;
        auto& looper = b.engine.looper();
        auto& replay = b.engine.loopReplay();
        juce::StringArray loaded;
        bool haveSong = true;
        replay.loadSong = [&] (const juce::String& name) { loaded.add (name); if (haveSong) looper.setSong (loopSong (name.toRawUTF8())); return haveSong; };
        looper.setSong (loopSong ("Soundcheck song"));
        b.source = [] (int s, juce::int64 t) { return s == 5 ? 0.05f * (float) std::sin (twoPi * 220.0 * (double) t / 48000.0) * (float) (1 + (t / 6000) % 4) : 0.0f; };

        // Presses with nothing recording are noted nowhere.
        b.run (20);
        looper.pedal (foot (0, PedalEvent::Kind::down));
        b.run (4);
        looper.clearAll();
        b.run (4);
        replay.poll();
        logOf (looper);

        const auto first = looper.snapshot().now;
        const auto error = b.engine.mixer().startRecording (Mixer::recordingFolder());
        std::vector<float> live;
        runKeeping (b, 150, live);
        looper.pedal (foot (0, PedalEvent::Kind::down));    runKeeping (b, 5, live);
        looper.pedal (foot (0, PedalEvent::Kind::up));      runKeeping (b, 495, live);
        looper.pedal (foot (0, PedalEvent::Kind::down));    runKeeping (b, 5, live);        // the loop closes and plays
        looper.pedal (foot (0, PedalEvent::Kind::up));      runKeeping (b, 695, live);
        looper.pedal (foot (0, PedalEvent::Kind::down));    runKeeping (b, 5, live);        // an overdub
        looper.pedal (foot (0, PedalEvent::Kind::up));      runKeeping (b, 300, live);
        looper.pedal (foot (0, PedalEvent::Kind::down));    runKeeping (b, 5, live);        // the overdub ends
        looper.pedal (foot (0, PedalEvent::Kind::up));      runKeeping (b, 590, live);
        b.engine.mixer().stopRecording();
        const auto folder = b.engine.mixer().recorder().folder();
        const auto liveLog = logOf (looper);
        replay.poll();

        const auto text = folder.getChildFile (LoopReplay::fileName).loadFileAsString();
        const auto tape = LoopReplay::parse (text);
        const juce::int64 expected[] = { 150, 155, 650, 655, 1350, 1355, 1655, 1660 };
        bool noted = error.isEmpty() && tape.found && tape.steps.size() == 8 && std::abs (tape.rate - 48000.0) < 0.5 && tape.startSong == "Soundcheck song" && ! tape.loopsGoing;

        for (size_t i = 0; i < tape.steps.size() && noted; ++i)
            noted = tape.steps[i].at == expected[i] * block && tape.steps[i].event.sw == 0
                      && tape.steps[i].event.kind == (i % 2 == 0 ? PedalEvent::Kind::down : PedalEvent::Kind::up);

        check (noted, "loops in a soundcheck: while recording, every looper press is noted in the recording's folder with its sample and the song that was loaded ("
                        + juce::String ((int) tape.steps.size()) + " presses in \"" + LoopReplay::fileName + "\"; presses made while nothing records are noted nowhere)");

        // Nothing is plugged in now. The soundcheck plays the raw file and makes the presses again.
        b.source = [] (int, juce::int64) { return 0.0f; };
        b.run (40);
        const auto name = folder.getFileName();
        const auto started = b.engine.startSoundcheck (name, false, true, false);
        const bool armed = replay.isArmed();
        logOf (looper);
        std::vector<float> again;
        juce::int64 second = -1;

        for (int i = 0; i < 40 && second < 0; ++i)
        {
            const auto before = looper.snapshot().now;
            b.run (1);

            if (b.engine.soundcheck().blockStart() == 0)
            {
                second = before;

                for (int k = 0; k < block; ++k)
                {
                    float sum = 0.0f;
                    for (int r = 0; r < 16; ++r) sum += b.outs[(size_t) r][(size_t) k] * (float) (r + 1);
                    again.push_back (sum);
                }
            }
        }

        runKeeping (b, 2250 - 1 - 10, again);
        const auto againLog = logOf (looper);
        bool sameMoments = started.isEmpty() && armed && second >= 0 && ! liveLog.empty() && liveLog.size() == againLog.size() && replay.pressesMade() == 8;

        for (size_t i = 0; i < liveLog.size() && sameMoments; ++i)
            sameMoments = liveLog[i].kind == againLog[i].kind && liveLog[i].when - first == againLog[i].when - second && liveLog[i].a == againLog[i].a;

        double worst = 0.0, loud = 0.0;

        // The loops left playing from the take are cleared as the soundcheck starts, and since 17 Dec 2026 a loop that is
        // cleared while it plays fades out over 5 ms in place of stopping dead (Looper::fadeAway): those first 5 ms of
        // the soundcheck hold that fade, which the night did not have, so the comparison starts just after it.
        const size_t afterFade = 48000 / 200 + 8;

        for (size_t i = afterFade; i < again.size() && i < live.size(); ++i)
        {
            worst = juce::jmax (worst, (double) std::abs (again[i] - live[i]));
            loud = juce::jmax (loud, (double) std::abs (live[i]));
        }

        check (sameMoments && loud > 0.2 && worst < 2.0e-5 && again.size() > 100000,
               "loops in a soundcheck: the soundcheck makes every press again on its own sample, so the looper does the same " + juce::String ((int) liveLog.size())
                 + " things at the same samples and sends the returns the same loops as on the night (worst difference " + juce::String (worst, 8) + " against a sound of " + juce::String (loud, 2) + ")");

        // Played once it ends, and the loops it built go with it.
        runKeeping (b, 40, again);
        replay.poll();
        b.run (4);
        bool empty = ! b.engine.soundcheck().isPlaying() && ! replay.isArmed();

        for (const auto& tr : looper.snapshot().track)
            empty = empty && tr.state == TrackState::empty && ! tr.hasAudio;

        check (empty, "loops in a soundcheck: when the soundcheck stops, the loops it built are cleared and no more presses are made");

        // Round and round: each time the recording comes back to its start the loops go and are built again.
        const auto round = b.engine.startSoundcheck (name, true, true, false);
        logOf (looper);
        juce::int64 start2 = -1;

        for (int i = 0; i < 40 && start2 < 0; ++i)
        {
            const auto before = looper.snapshot().now;
            b.run (1);

            if (b.engine.soundcheck().blockStart() == 0)
                start2 = before;
        }

        b.run (2250 * 2 + 700);
        const auto roundLog = logOf (looper);
        const auto pass = b.engine.soundcheck().passFrames();
        std::vector<juce::int64> closed;

        for (const auto& e : roundLog)
            if (e.kind == LoopLogEntry::Kind::loopClosed)
                closed.push_back (e.when - start2);

        juce::int64 liveClosed = -1;

        for (const auto& e : liveLog)
            if (e.kind == LoopLogEntry::Kind::loopClosed)
                liveClosed = e.when - first;

        check (round.isEmpty() && start2 >= 0 && pass == 2250 * block && closed.size() == 3 && liveClosed > 0
                 && closed[0] == liveClosed && closed[1] == liveClosed + pass && closed[2] == liveClosed + 2 * pass && replay.pressesMade() >= 18,
               "loops in a soundcheck: played round and round, the loops are cleared where the recording comes back to its start and built again at the same samples of every pass");

        b.engine.soundcheck().stop();
        b.run (40);
        replay.poll();

        // Without its loops: the tick box off.
        const auto plain = b.engine.startSoundcheck (name, true, false, false);
        b.run (800);
        bool untouched = plain.isEmpty() && ! replay.isArmed();

        for (const auto& tr : looper.snapshot().track)
            untouched = untouched && tr.state == TrackState::empty;

        check (untouched, "loops in a soundcheck: with \"With its loops, kicks and switches\" unticked the soundcheck plays and the looper is left alone");
        b.engine.soundcheck().stop();
        b.run (40);

        // The song: loaded if another is loaded now, and no presses at all if it cannot be found.
        looper.setSong (loopSong ("Another song"));
        b.run (4);
        loaded.clear();
        const auto other = b.engine.startSoundcheck (name, true, true, false);
        const bool loadedIt = other.isEmpty() && replay.isArmed() && loaded.size() == 1 && loaded[0] == "Soundcheck song";
        b.engine.soundcheck().stop();
        b.run (40);
        replay.poll();
        looper.setSong (loopSong ("Another song"));
        b.run (4);
        haveSong = false;
        const auto missing = b.engine.startSoundcheck (name, true, true, false);
        b.run (800);
        bool leftAlone = missing.isEmpty() && ! replay.isArmed() && replay.statusLine().contains ("Soundcheck song") && b.engine.soundcheck().isPlaying();

        for (const auto& tr : looper.snapshot().track)
            leftAlone = leftAlone && tr.state == TrackState::empty;

        check (loadedIt && leftAlone, "loops in a soundcheck: the song the recording was made with is loaded first if another is loaded, and if it is not in the list the soundcheck plays without presses and says why (\""
                                        + replay.statusLine() + "\")");
        b.engine.soundcheck().stop();
        b.run (40);
        haveSong = true;

        // A song change in the middle of a recording, and loops that were already going when it began.
        looper.setSong (loopSong ("First"));
        b.source = [] (int s, juce::int64 t) { return s == 5 ? 0.2f * (float) std::sin (twoPi * 330.0 * (double) t / 48000.0) : 0.0f; };
        b.run (10);
        const auto err2 = b.engine.mixer().startRecording (Mixer::recordingFolder().getChildFile ("songs"));
        b.run (100);
        looper.pedal (foot (0, PedalEvent::Kind::down));
        b.run (50);
        looper.setSong (loopSong ("Second"));
        b.run (300);
        b.engine.mixer().stopRecording();
        replay.poll();
        const auto folder2 = b.engine.mixer().recorder().folder();
        const auto tape2 = LoopReplay::read (folder2);
        bool songNoted = err2.isEmpty() && tape2.found && tape2.startSong == "First" && tape2.steps.size() == 2
                           && tape2.steps[1].what == LoopReplay::What::song && tape2.steps[1].song == "Second" && tape2.steps[1].at == 150 * block;

        Mixer::recordingFolderOverride = base.getChildFile ("songs");
        looper.setSong (loopSong ("First"));
        b.source = [] (int, juce::int64) { return 0.0f; };
        b.run (10);
        loaded.clear();
        const auto err3 = b.engine.startSoundcheck (folder2.getFileName(), false, true, false);
        b.run (200);
        replay.poll();
        b.run (10);
        const bool songMade = err3.isEmpty() && loaded.size() == 1 && loaded[0] == "Second" && looper.song().title() == "Second";
        b.engine.soundcheck().stop();
        b.run (40);
        replay.poll();

        looper.setSong (loopSong ("First"));
        b.source = [] (int s, juce::int64 t) { return s == 5 ? 0.2f * (float) std::sin (twoPi * 330.0 * (double) t / 48000.0) : 0.0f; };
        b.run (10);
        looper.pedal (foot (0, PedalEvent::Kind::down));
        b.run (40);
        const auto err4 = b.engine.mixer().startRecording (Mixer::recordingFolder().getChildFile ("going"));
        b.run (200);
        b.engine.mixer().stopRecording();
        replay.poll();
        const auto folder4 = b.engine.mixer().recorder().folder();
        const auto tape4 = LoopReplay::read (folder4);
        Mixer::recordingFolderOverride = base.getChildFile ("songs").getChildFile ("going");
        looper.clearAll();
        b.run (10);
        const auto err5 = b.engine.startSoundcheck (folder4.getFileName(), false, true, false);
        const bool refused = err4.isEmpty() && err5.isEmpty() && tape4.found && tape4.loopsGoing && ! replay.isArmed() && replay.statusLine().contains ("already going");
        b.engine.soundcheck().stop();
        b.run (40);
        Mixer::recordingFolderOverride = root.getChildFile ("Recordings");

        check (songNoted && songMade && refused,
               "loops in a soundcheck: a song loaded during the recording is noted and loaded again at the same place, and a recording that began with loops already going is played without presses, since those loops cannot be built again");
    }

    // ---- the kick pad, the effect switches and the expression pedal (Tom, 28 Nov 2026: "I'd need all of those things as well") ----
    {
        Mixer::recordingFolderOverride = base.getChildFile ("feet");
        auto bench = std::make_unique<Bench> (48000.0);
        auto& b = *bench;
        auto& looper = b.engine.looper();
        auto& replay = b.engine.loopReplay();
        auto& rack = b.engine.effects();
        auto& kick = b.engine.kick();
        replay.loadSong = [&] (const juce::String& name) { looper.setSong (loopSong (name.toRawUTF8())); return true; };
        looper.setSong (loopSong ("Feet"));
        kick.setOn (true);
        rack.setEnabled (true);
        rack.setPedalAssign (0, { 10, 0, 1 });      // CTL4 switches chain 1 on and off

        if (rack.routing (0).on)
            rack.doPedalAction (rack.pedalAssign (0));

        rack.moveExpressionPedal (10.0f);
        b.run (20);
        replay.poll();

        // What MainComponent does with a press the effects take (takePedalNow is takePedal without the wait for the message loop).
        const auto press = [&] (bool down)
        {
            if (rack.takePedalNow (10, down, juce::Time::getMillisecondCounterHiRes()))
                replay.noteSwitch (foot (10, down ? PedalEvent::Kind::down : PedalEvent::Kind::up));
        };

        const auto error = b.engine.mixer().startRecording (Mixer::recordingFolder());
        std::vector<float> live;
        runKeeping (b, 1, live);
        replay.poll();              // the app looks a hundred times a second: the recording's notes begin with where the switches stand
        runKeeping (b, 99, live);
        kick.screenHit (100);                                       runKeeping (b, 50, live);
        press (true);                                               runKeeping (b, 5, live);
        press (false);                                              runKeeping (b, 45, live);
        rack.moveExpressionPedal (30.0f);   replay.poll();          runKeeping (b, 50, live);
        kick.screenHit (60);                                        runKeeping (b, 50, live);
        rack.moveExpressionPedal (75.0f);   replay.poll();          runKeeping (b, 100, live);
        b.engine.mixer().stopRecording();
        replay.poll();
        const auto folder = b.engine.mixer().recorder().folder();
        const auto tape = LoopReplay::read (folder);

        const auto has = [&tape] (LoopReplay::What what, int which, juce::int64 atBlock, float value)
        {
            int n = 0;

            for (const auto& st : tape.steps)
                if (st.what == what && n++ == which)
                    return st.at == atBlock * block && (value < 0.0f || std::abs (st.value - value) < 0.01f);

            return false;
        };

        const bool noted = error.isEmpty() && tape.found && tape.steps.size() == 6
                             && has (LoopReplay::What::kick, 0, 100, 100.0f) && has (LoopReplay::What::kick, 1, 250, 60.0f)
                             && has (LoopReplay::What::fxSwitch, 0, 150, -1.0f) && has (LoopReplay::What::fxSwitch, 1, 155, -1.0f)
                             && has (LoopReplay::What::expression, 0, 200, 30.0f) && has (LoopReplay::What::expression, 1, 300, 75.0f)
                             && tape.switches.size() == 2 && tape.switches[0].sw == 10 && tape.switches[0].chain == 0 && tape.switches[0].action == 1 && tape.switches[0].state == 0
                             && tape.switches[1].sw == 9 && tape.switches[1].action == EffectsRack::actionBass && tape.switches[1].state == 0     // the BASS switch (18 Dec 2026), out
                             && std::abs (tape.pedalAtStart - 10.0f) < 0.01f && rack.routing (0).on;

        check (noted, "kicks and switches in a soundcheck: while recording, every kick from the pad, every effect switch press and every expression pedal move is noted with its place, and so is where the switches and the pedal stood at the start ("
                        + juce::String ((int) tape.steps.size()) + " noted)");

        // Tom has the chain on and the pedal somewhere else when he starts the soundcheck.
        rack.moveExpressionPedal (55.0f);
        replay.poll();
        b.run (800);        // the tail of the chain's reverb has gone, so switching it off is silent
        const auto started = b.engine.startSoundcheck (folder.getFileName(), true, true, false);
        const bool putBack = started.isEmpty() && replay.isArmed() && ! rack.routing (0).on && std::abs (rack.expressionNow() - 10.0f) < 0.01f;
        std::vector<float> again;
        bool aligned = false;

        for (int i = 0; i < 40 && ! aligned; ++i)
        {
            b.run (1);
            replay.poll();

            if (b.engine.soundcheck().blockStart() == 0)
            {
                aligned = true;

                for (int k = 0; k < block; ++k)
                {
                    float sum = 0.0f;
                    for (int r = 0; r < 16; ++r) sum += b.outs[(size_t) r][(size_t) k] * (float) (r + 1);
                    again.push_back (sum);
                }
            }
        }

        const auto go = [&] (int blocks) { for (int i = 0; i < blocks; ++i) { runKeeping (b, 1, again); replay.poll(); } };
        go (120);       // 121 blocks played
        bool inStep = aligned && replay.kicksMade() == 1 && ! rack.routing (0).on && replay.controlsMade() == 0;
        go (40);        // 161
        inStep = inStep && rack.routing (0).on && replay.controlsMade() == 2 && std::abs (rack.expressionNow() - 10.0f) < 0.01f;
        go (60);        // 221
        inStep = inStep && std::abs (rack.expressionNow() - 30.0f) < 0.01f && replay.kicksMade() == 1;
        go (100);       // 321
        inStep = inStep && std::abs (rack.expressionNow() - 75.0f) < 0.01f && replay.kicksMade() == 2 && replay.controlsMade() == 4;

        double worst = 0.0, loud = 0.0;

        for (size_t i = 0; i < again.size() && i < live.size(); ++i)
        {
            worst = juce::jmax (worst, (double) std::abs (again[i] - live[i]));
            loud = juce::jmax (loud, (double) std::abs (live[i]));
        }

        check (putBack && inStep && loud > 0.01 && worst < 2.0e-5,
               "kicks and switches in a soundcheck: the soundcheck starts the switches and the pedal where they were on the night, plays each kick on the block it was played on (the returns get the same kick, worst difference "
                 + juce::String (worst, 8) + " against a sound of " + juce::String (loud, 2) + ") and presses each switch and moves the pedal at its place");

        // Round again: everything starts where it started. Stopped: everything goes back to where Tom had it.
        go (100);       // 421: 21 blocks into the second pass
        const bool roundAgain = ! rack.routing (0).on && std::abs (rack.expressionNow() - 10.0f) < 0.01f && replay.isArmed();
        b.engine.soundcheck().stop();
        b.run (4);
        replay.poll();
        const bool asBefore = ! replay.isArmed() && rack.routing (0).on && std::abs (rack.expressionNow() - 55.0f) < 0.01f;

        check (roundAgain && asBefore, "kicks and switches in a soundcheck: when the recording comes round the switches and the pedal start again where they started, and when the soundcheck stops they go back to where they were before it");
        rack.setEnabled (false);
        Mixer::recordingFolderOverride = root.getChildFile ("Recordings");
    }

    // ---- the soundcheck controls (18 Dec 2026, Tom's ask): songs, pause, previous and next, Repeat ----
    {
        Mixer::recordingFolderOverride = base;
        auto bench = std::make_unique<Bench> (48000.0);
        auto& b = *bench;
        auto& looper = b.engine.looper();
        auto& replay = b.engine.loopReplay();
        auto& deck = b.engine.soundcheckDeck();
        b.engine.soundcheckDeckWithoutThread();
        juce::StringArray loaded;
        replay.loadSong = [&] (const juce::String& name) { loaded.add (name); looper.setSong (loopSong (name.toRawUTF8())); return true; };
        looper.setSong (loopSong ("Song A"));
        b.source = [] (int s, juce::int64 t) { return s == 5 ? 0.05f * (float) std::sin (twoPi * 220.0 * (double) t / 48000.0) * (float) (1 + (t / 6000) % 4) : 0.0f; };
        b.run (20);
        logOf (looper);

        // Two songs, a loop in each: song A from the start, song B loaded 1200 blocks in.
        const auto error = b.engine.mixer().startRecording (Mixer::recordingFolder());
        const auto press = [&] (int blocks) { looper.pedal (foot (0, PedalEvent::Kind::down)); b.run (5); looper.pedal (foot (0, PedalEvent::Kind::up)); b.run (blocks - 5); };
        b.run (100);
        press (300);            // 100: record
        press (795);            // 400: the loop closes; to 1195
        logOf (looper);
        const auto liveB = looper.snapshot().now;
        looper.setSong (loopSong ("Song B"));
        b.run (100);            // 1300
        press (400);            // record
        press (300);            // 1700: the loop closes
        press (300);            // 2000: an overdub
        press (600);            // 2300: the overdub ends; to 2900
        b.engine.mixer().stopRecording();
        const auto folder = b.engine.mixer().recorder().folder();
        const auto liveLog = logOf (looper);
        replay.poll();
        b.source = [] (int, juce::int64) { return 0.0f; };
        b.run (40);

        const auto tape = LoopReplay::read (folder);
        const auto marks = LoopReplay::markers (tape);
        const auto bFrames = (juce::int64) 1195 * block;     // song B was loaded 1195 blocks into the recording
        const bool marked = error.isEmpty() && marks.size() == 2 && marks[0].song == "Song A" && marks[1].song == "Song B"
                              && std::abs (marks[1].seconds - (double) bFrames / 48000.0) < 1.0e-9 && marks[0].seconds == 0.0
                              && LoopReplay::loopsBuiltBetween (tape, marks[1].seconds, marks[1].seconds + 0.5)
                              && ! LoopReplay::loopsBuiltBetween (tape, 0.0, 0.1);
        check (marked, "soundcheck controls: the songs of a recording are found from the song loads noted while it was recorded (song A at 0, song B at "
                         + juce::String (marks.size() > 1 ? marks[1].seconds : -1.0, 3) + " s), and nothing new is written for them");

        // Next: song B from its own start, with its song loaded and its loops built on the same samples as on the night.
        deck.shownName = [] (const juce::String& n) { return n == "Song B" ? juce::String ("Second song (live)") : juce::String(); };
        const auto played = deck.play (folder.getFileName(), folder, true, true);
        const auto shown = deck.markers();
        check (shown.size() == 2 && shown[0].song == "Song A" && shown[1].song == "Second song (live)",
               "soundcheck controls: the panel shows a song by the name the Songs list shows (a built-in layout's song as \"General set-up\", not \"Dirty Slap\"), and keeps the noted name where it has none");
        b.run (200);
        loaded.clear();
        logOf (looper);
        const auto went = deck.next();
        juce::int64 second = -1;

        for (int i = 0; i < 40 && second < 0; ++i)
        {
            const auto before = looper.snapshot().now;
            b.run (1);
            replay.poll();

            if (b.engine.soundcheck().blockStart() == bFrames)
                second = before;
        }

        for (int i = 0; i < 1650; ++i) { b.run (1); if (i % 4 == 0) replay.poll(); }
        const auto againLog = logOf (looper);
        bool sameMoments = played.isEmpty() && went.isEmpty() && second >= 0 && loaded.contains ("Song B") && ! liveLog.empty() && liveLog.size() == againLog.size()
                             && b.engine.soundcheck().startFrames() == bFrames && deck.currentMarker() == 1;

        for (size_t i = 0; i < liveLog.size() && sameMoments; ++i)
            sameMoments = liveLog[i].kind == againLog[i].kind && liveLog[i].when - liveB == againLog[i].when - second && liveLog[i].a == againLog[i].a;

        check (sameMoments, "soundcheck controls: Next starts the next song from its start with that song loaded, and its loops are built at the same samples of the song as on the night ("
                              + juce::String ((int) againLog.size()) + " looper events)");

        // Pause after song B's loop was started: Play starts song B again, so its loops are built again.
        const auto paused = deck.pause();
        b.run (4);
        replay.poll();
        b.run (4);
        bool held = paused.isEmpty() && deck.isPaused() && ! b.engine.soundcheck().isPlaying() && ! replay.isArmed() && deck.positionSeconds() > marks[1].seconds + 1.0;

        juce::String why;
        why << (paused.isEmpty() ? "" : "pause-error ") << (deck.isPaused() ? "" : "not-paused ") << (b.engine.soundcheck().isPlaying() ? "playing " : "")
            << (replay.isArmed() ? "armed " : "") << "at " << juce::String (deck.positionSeconds(), 2) << " ";

        for (const auto& tr : looper.snapshot().track)
        {
            if (tr.state != TrackState::empty) why << "track ";
            held = held && tr.state == TrackState::empty;
        }

        const auto resumed = deck.resume();
        const bool fromSong = resumed.isEmpty() && ! deck.isPaused() && b.engine.soundcheck().startFrames() == bFrames && deck.lastWords().contains ("from its start");
        b.run (30);

        // Paused in song A before its loop began: Play picks up where it was.
        const auto back = deck.jumpTo (0);
        b.run (60);
        replay.poll();
        deck.pause();
        const auto pausedFrames = (juce::int64) std::llround (deck.positionSeconds() * 48000.0);
        b.run (10);
        deck.resume();
        const bool onFrom = back.isEmpty() && pausedFrames > 30 * block && std::abs (b.engine.soundcheck().startFrames() - pausedFrames) <= 1 && deck.lastWords().contains ("on from");

        // Previous: early in a song it goes to the song before; Next on the last song goes round to the first.
        b.run (10);
        const auto toA = deck.previous();
        const bool prevA = toA.isEmpty() && b.engine.soundcheck().startFrames() == 0;
        deck.jumpTo (1);
        b.run (20);
        deck.previous();
        const bool prevFromB = b.engine.soundcheck().startFrames() == 0;
        deck.jumpTo (1);
        b.run (20);
        deck.next();
        const bool round = b.engine.soundcheck().startFrames() == 0;
        check (held && fromSong && onFrom && prevA && prevFromB && round,
               juce::String ("soundcheck controls: Pause clears the soundcheck's loops and holds the place; Play starts the song again if a loop had been started in it, or picks up where it was if not; "
                             "Previous goes to the song before early in a song; Next on the last song goes round to the first")
                 + " (" + (held ? "" : "held: " + why) + (fromSong ? "" : "fromSong ") + (onFrom ? "" : "onFrom ") + (prevA ? "" : "prevA ") + (prevFromB ? "" : "prevB ") + (round ? "" : "round ") + ")");

        // Repeat: song A plays to its end and starts again; song B is never reached, and nothing of it is heard.
        deck.jumpTo (0);
        deck.setRepeat (true);
        loaded.clear();
        bool neverB = true, cameBack = false, quietAtEnd = true;
        double last = 0.0;

        for (int i = 0; i < 2900; ++i)
        {
            b.run (1);
            replay.poll();
            b.engine.tick();
            const auto pos = b.engine.soundcheck().positionSeconds();
            neverB = neverB && pos <= marks[1].seconds + 1.0e-9 && ! loaded.contains ("Song B");
            cameBack = cameBack || pos + 0.5 < last;
            quietAtEnd = quietAtEnd && (b.engine.soundcheck().blockStart() < 0 || b.engine.soundcheck().blockStart() + b.engine.soundcheck().blockTaken() <= bFrames);
            last = pos;
        }

        const bool repeating = deck.isRepeating() && b.engine.soundcheck().isPlaying() && deck.reportText().contains ("times round");
        deck.setRepeat (false);

        for (int i = 0; i < 1400; ++i) { b.run (1); replay.poll(); b.engine.tick(); }

        const bool onToB = loaded.contains ("Song B") && deck.currentMarker() == 1;
        deck.stop();
        b.run (4);
        replay.poll();
        b.engine.tick();
        check (neverB && cameBack && quietAtEnd && repeating && onToB && ! deck.isPaused() && ! b.engine.soundcheck().isPlaying() && deck.name().isEmpty(),
               juce::String ("soundcheck controls: Repeat plays a song to its end and starts it again, never reaching the next song or a sample of it; Repeat off plays on into the next song; Stop ends it all")
                 + " (" + (neverB ? "" : "reachedB ") + (cameBack ? "" : "noRepeat ") + (quietAtEnd ? "" : "leak ") + (repeating ? "" : "notRepeating ") + (onToB ? "" : "noB ") + ")");

        // A song's start moved to just before the playing, and the listening cursor (28 Dec 2026). A recording with 1.2 s of
        // talk before its first looper press.
        {
            looper.setSong (loopSong ("Song A"));
            b.source = [] (int s, juce::int64 t) { return s == 5 ? 0.05f * (float) std::sin (twoPi * 220.0 * (double) t / 48000.0) * (float) (1 + (t / 6000) % 4) : 0.0f; };
            b.run (20);
            logOf (looper);
            const auto liveStart = looper.snapshot().now;
            const auto startError = b.engine.mixer().startRecording (Mixer::recordingFolder());
            b.run (900);            // talk
            press (300);            // 900: record
            press (800);            // 1200: the loop closes; to 2000
            b.engine.mixer().stopRecording();
            const auto talk = b.engine.mixer().recorder().folder();
            const auto liveTalk = logOf (looper);
            replay.poll();
            b.source = [] (int, juce::int64) { return 0.0f; };
            b.run (40);

            const auto firstPress = 900.0 * block / 48000.0;
            const auto playedTalk = deck.play (talk.getFileName(), talk, false, true);
            double lo = -1.0, hi = -1.0;
            deck.startLimits (0, lo, hi);
            const bool limits = startError.isEmpty() && playedTalk.isEmpty() && lo == 0.0 && std::abs (hi - (firstPress - 0.25)) < 1.0e-6 && deck.startOf (0) == 0.0;

            const auto tooFar = deck.setStart (0, 3.0);
            const bool barrier = tooFar.isEmpty() && std::abs (deck.startOf (0) - hi) < 1.0e-9 && deck.lastWords().contains ("first looper press");
            const auto moved = deck.setStart (0, 0.7);
            const bool kept = moved.isEmpty() && std::abs (deck.startOf (0) - 0.7) < 1.0e-9 && talk.getChildFile (SoundcheckDeck::startsFile).existsAsFile();

            // The song's start is now 0.7 s in: its loops are built on the samples of the night all the same.
            const auto startFrames = (juce::int64) std::llround (0.7 * 48000.0);
            logOf (looper);
            const auto jumped = deck.jumpTo (0);
            juce::int64 from = -1;

            for (int i = 0; i < 40 && from < 0; ++i)
            {
                const auto before = looper.snapshot().now;
                b.run (1);
                replay.poll();

                if (b.engine.soundcheck().blockStart() >= 0 && b.engine.soundcheck().blockStart() <= startFrames + block && from < 0)
                    from = before - (b.engine.soundcheck().blockStart() - startFrames);
            }

            for (int i = 0; i < 1500; ++i) { b.run (1); if (i % 4 == 0) replay.poll(); }
            const auto movedLog = logOf (looper);
            bool same = jumped.isEmpty() && from >= 0 && ! liveTalk.empty() && liveTalk.size() == movedLog.size() && b.engine.soundcheck().startFrames() == startFrames;

            for (size_t i = 0; i < liveTalk.size() && same; ++i)
                same = liveTalk[i].kind == movedLog[i].kind && liveTalk[i].a == movedLog[i].a && liveTalk[i].when - liveStart - startFrames == movedLog[i].when - from;

            check (limits && barrier && kept && same,
                   juce::String ("a song's start: it can be moved from where the song was opened up to a quarter of a second before its first looper press and no further, it is kept in the recording's folder, ")
                     + "and the song then plays from there with its loops built on the same samples as on the night"
                     + " (" + (limits ? "" : "limits " + juce::String (lo, 3) + " to " + juce::String (hi, 3) + " ") + (barrier ? "" : "barrier ") + (kept ? "" : "kept ")
                     + (same ? "" : "loops " + juce::String ((int) liveTalk.size()) + "/" + juce::String ((int) movedLog.size()) + " from " + juce::String (from) + " ") + ")");

            // Opened again, the start is still there; Put back takes it away.
            deck.stop();
            b.run (4);
            replay.poll();
            const auto again = deck.play (talk.getFileName(), talk, false, true);
            const bool remembered = again.isEmpty() && std::abs (deck.startOf (0) - 0.7) < 1.0e-9 && b.engine.soundcheck().startFrames() == startFrames;
            const auto back = deck.resetStart (0);
            const bool putBack = back.isEmpty() && deck.startOf (0) == 0.0 && ! talk.getChildFile (SoundcheckDeck::startsFile).loadFileAsString().containsChar ('=');
            check (remembered && putBack, juce::String ("a song's start: a recording opened again starts where the start was put, and Put back makes it where the song was opened")
                                            + " (" + (remembered ? "" : "forgot ") + (putBack ? "" : "notBack ") + ")");

            // Listening from before the presses: they go by and no loop is built; back at the song's start they are.
            b.run (20);
            logOf (looper);
            const auto listen = deck.listenAt (0.3);
            bool noLoops = true;

            for (int i = 0; i < 1500; ++i)
            {
                b.run (1);
                if (i % 4 == 0) replay.poll();

                for (const auto& tr : looper.snapshot().track)
                    noLoops = noLoops && tr.state == TrackState::empty;
            }

            const bool listened = listen.isEmpty() && deck.isListening() && noLoops && logOf (looper).empty() && b.engine.soundcheck().isPlaying()
                                    && b.engine.soundcheck().startFrames() == (juce::int64) std::llround (0.3 * 48000.0);
            const auto toStart = deck.jumpTo (0);
            for (int i = 0; i < 1500; ++i) { b.run (1); if (i % 4 == 0) replay.poll(); }
            const bool loopsBack = toStart.isEmpty() && ! deck.isListening() && logOf (looper).size() == liveTalk.size();
            deck.stop();
            b.run (4);
            replay.poll();
            check (listened && loopsBack, juce::String ("listening: a soundcheck can be heard from any point with the looper presses of the night left out (no loop is built), and going back to the song's start builds its loops again")
                                            + " (" + (listened ? "" : "listened ") + (noLoops ? "" : "loops ") + (loopsBack ? "" : "notBack ") + ")");
        }

        // Fader and send moves remembered between passes of a remix (28 Dec 2026): a pretend soundcheck and a pretend desk.
        {
            const auto dir = root.getChildFile ("Moves recording");
            dir.createDirectory();
            MixMoves mv;
            mv.withoutTimer();
            MixMoves::Now n;
            std::map<juce::String, float> desk { { "ch 0 fader", 0.0f }, { "ch 0 fx1", -60.0f } };
            int applied = 0;
            mv.now = [&] { return n; };
            mv.apply = [&] (const juce::String& c, float v) { desk[c] = v; ++applied; };
            const auto at = [&] (double seconds) { n.seconds = seconds; mv.poll(); };
            const auto move = [&] (const char* c, float v) { const float was = desk[c]; desk[c] = v; mv.note (c, was, v); };
            const auto begin = [&] (bool rec, double from) { n.folder = dir; n.playing = true; n.writing = rec; ++n.start; at (from); };
            const auto end = [&] { n.playing = n.writing = false; mv.poll(); };

            // Not recording: a move is not remembered.
            begin (false, 0.0);
            at (0.5);
            move ("ch 0 fader", -2.0f);
            end();
            const bool onlyInRec = mv.count() == 0 && ! dir.getChildFile (MixMoves::fileName).exists();
            desk["ch 0 fader"] = 0.0f;

            // Pass one: the fader is ridden.
            begin (true, 0.0);
            at (1.0);  move ("ch 0 fader", -3.0f);
            at (2.0);  move ("ch 0 fader", -6.0f);
            at (3.0);
            end();
            const auto one = MixMoves::read (dir);
            const bool noted = one.size() == 3 && one[0].at == 0.0 && one[0].value == 0.0f && std::abs (one[1].at - 1.0) < 1.0e-6 && one[1].value == -3.0f
                                 && one[2].value == -6.0f && one[2].control == "ch 0 fader" && applied == 0;

            // Pass two: only the send is touched; the fader starts where pass one started and makes its ride again.
            begin (true, 0.0);
            const bool fromTheTop = desk["ch 0 fader"] == 0.0f;
            at (1.01);
            const bool first = desk["ch 0 fader"] == -3.0f;
            move ("ch 0 fx1", -10.0f);
            at (2.5);
            const bool second = desk["ch 0 fader"] == -6.0f;
            end();
            const bool both = fromTheTop && first && second && mv.count() == 5 && MixMoves::read (dir).size() == 5;

            // An ordinary soundcheck never has its faders moved; the Remix window's asks for it, and a jump lands right.
            desk["ch 0 fader"] = 4.0f;
            const int before = applied;
            begin (false, 0.0);
            at (2.5);
            end();
            const bool leftAlone = applied == before && desk["ch 0 fader"] == 4.0f;
            begin (false, 0.0);
            mv.setOn (true);
            begin (false, 1.5);       // a jump to the middle
            const bool landed = desk["ch 0 fader"] == -3.0f && desk["ch 0 fx1"] == -10.0f;
            at (2.2);
            const bool playedOn = desk["ch 0 fader"] == -6.0f;
            end();

            // Pass three: the fader is touched, so its older moves are replaced as the pass goes by them; the send's stay.
            begin (true, 0.0);
            at (0.5);  move ("ch 0 fader", -1.0f);
            at (2.5);
            const bool mine = desk["ch 0 fader"] == -1.0f && desk["ch 0 fx1"] == -10.0f;
            end();
            const int afterThree = mv.count();
            const bool replaced = mine && afterThree == 4;
            const bool undone = mv.undo().isEmpty() && mv.count() == 5 && MixMoves::read (dir).size() == 5 && mv.undo().isNotEmpty();
            const bool cleared = mv.clear().isEmpty() && mv.count() == 0 && ! dir.getChildFile (MixMoves::fileName).exists() && mv.undo().isEmpty() && mv.count() == 5;

            // No soundcheck in hand: nothing is asked for and the switch is off again.
            n.folder = juce::File();
            mv.poll();
            const bool closed = ! mv.isOn() && mv.count() == 0;

            check (onlyInRec && noted && both && leftAlone && landed && playedOn && replaced && undone && cleared && closed,
                   juce::String ("remix moves: a fader or send moved while a soundcheck is recorded again is remembered with its place, kept in the recording's folder and made again on the next pass ")
                     + "(from where it stood at the pass's start); a control touched in a pass replaces its older moves; an ordinary soundcheck moves nothing; a jump lands on the right values; Undo and Clear work"
                     + " (" + (onlyInRec ? "" : "onlyInRec ") + (noted ? "" : "noted " + juce::String ((int) one.size()) + " ") + (both ? "" : "both ") + (leftAlone ? "" : "leftAlone ")
                     + (landed ? "" : "landed ") + (playedOn ? "" : "playedOn ") + (replaced ? "" : "replaced " + juce::String (afterThree) + (mine ? " " : " notMine ")) + (undone ? "" : "undone ") + (cleared ? "" : "cleared ") + (closed ? "" : "closed ") + ")");
        }
        Mixer::recordingFolderOverride = root.getChildFile ("Recordings");
    }
}

namespace
{
    std::array<std::vector<float>, 2> stereoFile (const juce::File& f, double* rate = nullptr)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (f.existsAsFile() ? formats.createReaderFor (f) : nullptr);

        if (r == nullptr)
            return {};

        juce::AudioBuffer<float> buf (2, (int) r->lengthInSamples);
        r->read (&buf, 0, (int) r->lengthInSamples, 0, true, true);

        if (rate != nullptr)
            *rate = r->sampleRate;

        return { std::vector<float> (buf.getReadPointer (0), buf.getReadPointer (0) + buf.getNumSamples()),
                 std::vector<float> (buf.getReadPointer (1), buf.getReadPointer (1) + buf.getNumSamples()) };
    }

    juce::File findWav (const juce::File& folder, const juce::String& ending)
    {
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.wav"))
            if (f.getFileNameWithoutExtension().endsWith (ending))
                return f;
        return {};
    }
}

// The master player (28 Dec 2026, Tom: play a recording through the mastering chain like a DAW and write a new master;
// src/MasterPlayer.h, docs/recording.md "Mastering a recording again").
// Loop blocks (29 Dec 2026, LoopBlocks.h; docs/recording.md, "Loop blocks"): a loop of a recording, or any stretch of it,
// played round from the raw files with other loops under it.
static void runLoopBlocksSelfTest (const Check& check, const juce::File&)
{
    constexpr double rate = 48000.0;
    auto bench = std::make_unique<Bench> (rate);
    auto& b = *bench;
    b.tickEngine = true;
    b.engine.soundcheckDeckWithoutThread();      // the bench fills the soundcheck's queue itself
    auto& looper = b.engine.looper();
    auto& replay = b.engine.loopReplay();
    replay.loadSong = [&] (const juce::String& name) { looper.setSong (loopSong (name.toRawUTF8())); return true; };
    looper.setSong (loopSong ("Loop block song"));

    // A sound that never repeats, on the vocal's socket (the track's) and on one more socket nothing loops.
    const auto voice = [] (int s, juce::int64 t)
    {
        auto x = (juce::uint64) (t + 7919) * 0x9E3779B97F4A7C15ull + (juce::uint64) (s + 1) * 0xBF58476D1CE4E5B9ull;
        x ^= x >> 31;  x *= 0x94D049BB133111EBull;  x ^= x >> 29;
        return (float) ((double) (x >> 40) / (double) (1 << 24) - 0.5) * 0.2f;
    };
    b.source = [&] (int s, juce::int64 t) { return s == 5 || s == 6 ? voice (s, t) : 0.0f; };

    b.run (40);
    const auto error = b.engine.mixer().startRecording (Mixer::recordingFolder());
    b.run (150);
    looper.pedal (foot (0, PedalEvent::Kind::down));    b.run (5);
    looper.pedal (foot (0, PedalEvent::Kind::up));      b.run (495);
    looper.pedal (foot (0, PedalEvent::Kind::down));    b.run (5);          // the loop closes and plays
    looper.pedal (foot (0, PedalEvent::Kind::up));      b.run (695);
    looper.pedal (foot (0, PedalEvent::Kind::down));    b.run (5);          // an overdub
    looper.pedal (foot (0, PedalEvent::Kind::up));      b.run (300);
    looper.pedal (foot (0, PedalEvent::Kind::down));    b.run (5);          // the overdub ends
    looper.pedal (foot (0, PedalEvent::Kind::up));      b.run (1200);
    const auto loopLength = (juce::int64) std::llround (looper.snapshot().track[0].seconds * rate);
    b.engine.mixer().stopRecording();
    b.run (32);
    const auto folder = b.engine.mixer().recorder().folder();
    const auto name = folder.getFileName();
    looper.clearAll();
    b.source = [] (int, juce::int64) { return 0.0f; };
    b.run (32);

    // ---- the notes ----
    const auto blocks = LoopBlocks::read (folder);
    const bool two = blocks.size() == 2;
    const auto first = two ? blocks[0] : LoopBlocks::Block(), dub = two ? blocks[1] : LoopBlocks::Block();

    check (error.isEmpty() && two && ! first.overdub && first.layer == 1 && first.length == loopLength && first.from == first.anchor && first.to == first.anchor + loopLength
               && std::abs ((double) first.from - 150.0 * block) < 0.05 * rate && ! first.bass && (first.sockets & (1u << 5)) != 0
               && dub.overdub && dub.layer == 2 && dub.track == 0 && dub.length == loopLength && std::abs ((double) dub.from - 1350.0 * block) < 0.05 * rate
               && std::abs ((double) (dub.to - dub.from) - 305.0 * block) < 0.05 * rate && std::abs (first.rate - rate) < 0.5
               && first.bar > 0 && loopLength % first.bar < 16 && dub.bar == first.bar,
           juce::String ("loop blocks: a recording that is being made notes each loop and overdub in its folder, in the recording's own time (\"") + LoopBlocks::fileName + "\": "
               + juce::String ((int) blocks.size()) + " lines; the loop " + juce::String (first.length) + " samples from " + juce::String (first.from) + ", the overdub from " + juce::String (dub.from) + " to " + juce::String (dub.to) + ")");

    const auto before = folder.getChildFile (LoopBlocks::fileName).loadFileAsString();
    Looper::SpanNote again;
    again.track = first.track;  again.from = first.from + 100;  again.to = first.to + 100;  again.anchor = first.anchor + 100;  again.length = first.length;  again.sockets = first.sockets;
    Looper::SpanNote touch = again;
    touch.overdub = true;  touch.from = 500000;  touch.to = 500000 + 4000;
    check (! LoopBlocks::note (folder, rate, again, false) && ! LoopBlocks::note (folder, rate, touch, false) && folder.getChildFile (LoopBlocks::fileName).loadFileAsString() == before,
           "loop blocks: a loop noted again when the recording is played back, and an overdub of under a quarter of a second, add no line");

    // A move (bug check, 30 Dec 2026): loops stopped and started again put a loop to play from another place; a section
    // after the move plays it from there, one before the move as it was. In a copy of the notes, so nothing below sees it.
    {
        const auto copy = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("gigrig-moves", "");
        copy.createDirectory();
        folder.getChildFile (LoopBlocks::fileName).copyFileTo (copy.getChildFile (LoopBlocks::fileName));
        Looper::SpanNote move;
        move.moved = true;  move.track = first.track;  move.from = move.to = dub.to + 20000;  move.before = 5000;  move.anchor = 5000 + 777;  move.length = first.length;
        const bool noted = LoopBlocks::note (copy, rate, move, false);
        const bool again = LoopBlocks::note (copy, rate, move, false);      // the same night played back: noted once only
        const auto moves = LoopBlocks::read (copy);
        const auto later = LoopBlocks::anchorAt (copy, first, move.from + 1), earlier = LoopBlocks::anchorAt (copy, first, move.from - 1);
        const auto dubLater = LoopBlocks::anchorAt (copy, dub, move.from + 1);
        copy.deleteRecursively();
        check (noted && ! again && moves.size() == 2 && later == first.anchor + 777 && earlier == first.anchor && dubLater == dub.anchor + 777,
               "loop blocks: loops stopped and started again are noted as a move (once, however often the night is played back), and a loop under a section after it plays from where the looper had put it (moved "
                   + juce::String (later - first.anchor) + ", before it " + juce::String (earlier - first.anchor) + ", its overdub " + juce::String (dubLater - dub.anchor) + ")");
    }

    // ---- the player by itself: the raw stretch, round and round ----
    const auto sources = Soundcheck::sourcesIn (folder);
    std::vector<float> raw5, raw6;

    for (const auto& s : sources)
    {
        if (s.socket == 5) raw5 = wholeFile (s.file);
        if (s.socket == 6) raw6 = wholeFile (s.file);
    }

    const auto fade = (juce::int64) (0.005 * rate) + 2;
    const auto at = [] (const std::vector<float>& v, juce::int64 i) { return i >= 0 && i < (juce::int64) v.size() ? v[(size_t) i] : 0.0f; };

    struct Played { std::vector<float> s5, s6, bass; bool everLive = false; };
    const auto playFor = [&] (LoopBlocks& lb, juce::int64 samples)
    {
        Played p;
        std::vector<std::vector<float>> silent (16, std::vector<float> ((size_t) block, 0.0f));
        std::vector<const float*> ptrs;
        for (auto& v : silent) ptrs.push_back (v.data());

        for (juce::int64 done = 0; done < samples; done += block)
        {
            const auto* fed = lb.feed (ptrs.data(), 16, block);
            p.everLive = p.everLive || fed == ptrs.data();
            p.s5.insert (p.s5.end(), fed[5], fed[5] + block);
            p.s6.insert (p.s6.end(), fed[6], fed[6] + block);
            const auto* lent = lb.bassFeed();
            for (int i = 0; i < block; ++i) p.bass.push_back (lent != nullptr ? lent[i] : 0.0f);
        }

        return p;
    };

    {
        LoopBlocks lb;
        lb.prepare (rate, block);
        const auto idle = playFor (lb, block * 4);
        juce::int64 from = 0, length = 0;
        LoopBlocks::sectionOf (first, from, length);
        const auto started = lb.start (folder, from, length, {}, {});
        const auto p = playFor (lb, length * 2 + 4096);
        const auto settle = (juce::int64) (0.012 * rate);       // it comes in over 10 ms
        float worst = 0.0f, loud = 0.0f;

        for (juce::int64 i = settle; i < (juce::int64) p.s5.size(); ++i)
        {
            const auto k = i % length;

            if (k >= length - fade)
                continue;       // the join: the last 5 ms are blended into what came before the loop

            worst = juce::jmax (worst, std::abs (p.s5[(size_t) i] - at (raw5, from + k)), std::abs (p.s6[(size_t) i] - at (raw6, from + k)));
            loud = juce::jmax (loud, std::abs (p.s5[(size_t) i]));
        }

        check (idle.everLive && started.isEmpty() && ! p.everLive && raw5.size() > 100000 && from == first.anchor && length == loopLength && loud > 0.05f && worst < 1.0e-6f,
               "loop blocks: a tapped loop is the stretch of the raw files it was played in, round and round, sample for sample, on every socket of the recording; with nothing looping the sockets are handed on untouched (furthest "
                   + juce::String (worst, 9) + ", peak " + juce::String (loud, 3) + ")");

        // A live section later in the recording with the loop and its overdub under it: each loop where it stood there.
        const auto secFrom = first.anchor + loopLength * 5 + 0, secLength = loopLength;      // five turns on: after the overdub
        const auto under = lb.start (folder, secFrom, secLength, blocks, {});
        const auto q = playFor (lb, secLength * 2 + 4096);
        float worstUnder = 0.0f;
        int counted = 0;

        for (juce::int64 i = settle; i < (juce::int64) q.s5.size(); ++i)
        {
            const auto k = i % secLength, t = secFrom + k;
            const auto index = (t - first.anchor) % loopLength;                             // where the loop stands at that moment
            auto dubAt = dub.from + ((t - dub.anchor) % loopLength - (dub.from - dub.anchor) % loopLength + loopLength) % loopLength;

            if (k >= secLength - fade || index >= loopLength - fade || dubAt < dub.from + fade * 2 || (dubAt > dub.to - fade * 2 && dubAt < dub.to + fade * 2))
                continue;

            const float expected = at (raw5, t) + at (raw5, first.anchor + index) + (dubAt < dub.to ? at (raw5, dubAt) : 0.0f);
            worstUnder = juce::jmax (worstUnder, std::abs (q.s5[(size_t) i] - expected), std::abs (q.s6[(size_t) i] - at (raw6, t)));
            ++counted;
        }

        check (under.isEmpty() && counted > (int) loopLength && worstUnder < 2.0e-6f && lb.piecesPlaying() == (int) sources.size() + 2,
               "loop blocks: a live section with a loop and its overdub ticked under it plays the section's raw sound with each loop where it stood at that moment of the night, sample for sample; a socket nothing was looped on gets the section alone (furthest "
                   + juce::String (worstUnder, 9) + " over " + juce::String (counted) + " samples)");

        // A section shorter than the loop under it: the loop plays part of itself and starts again with the section, with
        // no click (its last samples before the turn run into the first after it).
        const auto shortFrom = first.anchor + loopLength * 5 + 1000, shortLength = loopLength / 2;
        const auto cut = lb.start (folder, shortFrom, shortLength, { first }, {});
        const auto z = playFor (lb, shortLength * 3);
        float worstCut = 0.0f, worstJoin = 0.0f;

        for (juce::int64 i = settle; i < (juce::int64) z.s5.size(); ++i)
        {
            const auto k = i % shortLength;

            if (k < shortLength - fade)
                worstCut = juce::jmax (worstCut, std::abs (z.s5[(size_t) i] - at (raw5, shortFrom + k) - at (raw5, first.anchor + 1000 + k)));
            else if (k == shortLength - 1)
                worstJoin = juce::jmax (worstJoin, std::abs (z.s5[(size_t) i] - at (raw5, shortFrom - 1) - at (raw5, first.anchor + 999)));
        }

        check (cut.isEmpty() && worstCut < 1.0e-6f && worstJoin < 0.004f,
               "loop blocks: a loop longer than the section plays the part that fits and starts again with it, and the turn has no step in it (furthest "
                   + juce::String (worstCut, 9) + ", at the turn " + juce::String (worstJoin, 5) + ")");

        // A loop finished inside the section (Tom, 30 Dec 2026: no longer left out): each turn, silent while it was being
        // played on the night (that is in the raw files), then where the looper had it once it was finished.
        {
            const auto partFrom = first.to - loopLength / 2, partLength = loopLength;
            const auto partError = lb.start (folder, partFrom, partLength, { first }, {});
            const auto w = playFor (lb, partLength * 3);
            float worstBefore = 0.0f, worstAfter = 0.0f;
            int before = 0, after = 0;

            for (juce::int64 i = settle; i < (juce::int64) w.s5.size(); ++i)
            {
                const auto k = i % partLength, t = partFrom + k, index = (t - first.anchor) % loopLength;

                if (k < loopLength / 2 - fade)
                {
                    worstBefore = juce::jmax (worstBefore, std::abs (w.s5[(size_t) i] - at (raw5, t)));
                    ++before;
                }
                else if (k > loopLength / 2 + fade * 2 && k < partLength - fade && index < loopLength - fade)
                {
                    worstAfter = juce::jmax (worstAfter, std::abs (w.s5[(size_t) i] - at (raw5, t) - at (raw5, first.anchor + index)));
                    ++after;
                }
            }

            check (partError.isEmpty() && before > 1000 && after > 1000 && worstBefore < 1.0e-6f && worstAfter < 2.0e-6f,
                   "loop blocks: a loop finished inside the section is heard from where it was finished on, each turn, and not while it was still being played (furthest before "
                       + juce::String (worstBefore, 9) + ", after " + juce::String (worstAfter, 9) + ")");
        }

        // The rig runs at 96 kHz and writes its recordings at 48 (MixRecorder.h): the same loops, at the same moments, brought
        // up to its rate. Every second sample is the file's own; the ones between are the sound between them.
        {
            LoopBlocks fast;
            fast.prepare (rate * 2.0, block);
            const auto there = LoopBlocks::atRate (first, rate * 2.0);
            const auto fastError = fast.start (folder, secFrom * 2, secLength * 2, { there }, {});
            const auto f = playFor (fast, secLength * 3);
            float worstFast = 0.0f;

            for (juce::int64 i = settle * 2; i < (juce::int64) f.s5.size(); i += 2)
            {
                const auto k = (i / 2) % secLength, t = secFrom + k, index = (t - first.anchor) % loopLength;

                if (k < secLength - fade && index < loopLength - fade)
                    worstFast = juce::jmax (worstFast, std::abs (f.s5[(size_t) i] - at (raw5, t) - at (raw5, first.anchor + index)));
            }

            // Between the samples: a tone written at 48 kHz, read at 96 and at 44.1.
            const auto toneFile = folder.getSiblingFile ("loop blocks tone.wav");
            juce::AudioBuffer<float> tone (1, 24000);
            for (int i = 0; i < tone.getNumSamples(); ++i)
                tone.setSample (0, i, (float) (0.5 * std::sin (twoPi * 5000.0 * i / 48000.0)));
            {
                std::unique_ptr<juce::OutputStream> out = toneFile.createOutputStream();
                if (auto w = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24)))
                    w->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
            }
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (toneFile));
            float worstTone = reader != nullptr ? 0.0f : 1.0f;

            for (const double wanted : { 96000.0, 44100.0 })
                if (reader != nullptr)
                {
                    const auto v = LoopBlocks::stretchOf (*reader, wanted, 5001, 8000);
                    for (int i = 0; i < 8000; ++i)
                        worstTone = juce::jmax (worstTone, std::abs (v[(size_t) i] - (float) (0.5 * std::sin (twoPi * 5000.0 * (5001 + i) / wanted))));
                }

            toneFile.deleteFile();
            fast.stop();
            check (fastError.isEmpty() && there.length == first.length * 2 && there.from == first.from * 2 && worstFast < 1.0e-6f && worstTone < 0.001f,
                   "loop blocks: with the rig at 96 kHz a recording written at 48 is looped at the same moments and the right pitch, every second sample the file's own (furthest "
                       + juce::String (worstFast, 9) + "; a 5 kHz tone read at 96 and 44.1 kHz " + juce::String (worstTone, 6) + " off) " + fastError);
        }

        // A loop played through the bass chain goes to that chain's own input, not to its socket.
        auto bassLoop = first;
        bassLoop.bass = true;
        LoopBlocks::Plan plan;
        plan.bassChain = 2;  plan.bassSocket = 5;  plan.bassHeard = 5;  plan.guitarSockets = 1u << 5;
        const auto lent = lb.start (folder, secFrom + 64, secLength, { bassLoop }, plan);
        const auto r = playFor (lb, secLength + 4096);
        float worstLent = 0.0f, worstSocket = 0.0f;

        for (juce::int64 i = settle; i < (juce::int64) r.s5.size(); ++i)
        {
            const auto k = i % secLength, t = secFrom + 64 + k;
            const auto index = (t - first.anchor) % loopLength;

            if (k >= secLength - fade || index >= loopLength - fade)
                continue;

            worstLent = juce::jmax (worstLent, std::abs (r.bass[(size_t) i] - at (raw5, first.anchor + index)));
            worstSocket = juce::jmax (worstSocket, std::abs (r.s5[(size_t) i] - at (raw5, t)));
        }

        const int piecesPlaying = lb.bassPieces();
        lb.stop();
        const auto stopped = playFor (lb, block * 4);
        check (lent.isEmpty() && piecesPlaying > 0 && lb.bassPieces() == 0 && worstLent < 1.0e-6f && worstSocket < 1.0e-6f && stopped.everLive,
               "loop blocks: a loop noted as played through the bass chain is handed to that chain's input and kept off its socket, so the live guitar on that socket is heard as itself; stopped, the sockets are live again (bass feed furthest "
                   + juce::String (worstLent, 9) + ", socket furthest " + juce::String (worstSocket, 9) + ")");
    }

    // ---- through the engine: a tap holds the soundcheck, loops the stretch through the rig, and Play goes back to the song ----
    {
        auto& deck = b.engine.soundcheckDeck();
        const auto played = deck.play (name, folder, false, true);
        b.run (200);
        const auto list = b.engine.loopBlockList();
        const auto tapped = b.engine.playLoopBlock (0);
        const bool held = deck.isPaused() && ! b.engine.soundcheck().isPlaying() && b.engine.loopBlocks().isPlaying() && b.engine.loopBlockTapped() == 0;
        b.engine.takeInputPeak (5);
        b.run (1200);
        const float loud = b.engine.takeInputPeak (5);         // what the chains and the mixer are handed on the voice's socket
        const bool noLoops = looper.snapshot().track[0].seconds <= 0.0;        // the looper is left out: nothing was built

        const auto underOk = b.engine.setLoopBlockUnder (1, true);
        const auto section = b.engine.playLoopSection ((double) (first.anchor + loopLength * 5 + 3000) / rate, 2);
        const bool snapped = b.engine.loopBlocks().sectionFrom() == first.anchor + loopLength * 5 && b.engine.loopBlocks().sectionLength() == loopLength * 2
                               && b.engine.loopBlockTapped() == -1 && b.engine.loopSectionTurns() == 2;
        b.run (300);
        const auto recRefused = b.engine.recordSoundcheck (name, 0, -1, true);
        const bool refused = recRefused.isNotEmpty() && ! b.engine.mixer().recorder().isRecording();
        const auto back = deck.resume();
        b.run (100);
        const bool song = ! b.engine.loopBlocks().isPlaying() && b.engine.soundcheck().isPlaying() && ! deck.isPaused();
        deck.stop();
        b.engine.soundcheck().stop();
        b.run (40);

        check (played.isEmpty() && list.size() == 2 && tapped.isEmpty() && held && loud > 0.01f && noLoops && underOk.isEmpty() && section.isEmpty() && snapped && refused && back.isEmpty() && song,
               juce::String ("loop blocks: through the rig, a tap on a loop holds the soundcheck and loops its raw stretch into the sockets with the looper left out; a live section starts on the nearest start of the shortest loop ticked under it and lasts whole loops of it; Rec from here is refused meanwhile, and Play goes straight back to the song (")
                   + (refused ? "" : "Rec was not refused ") + (held ? "" : "not held ") + (noLoops ? "" : "a loop was built ") + (snapped ? "" : "section at " + juce::String (b.engine.loopBlocks().sectionFrom()) + " for " + juce::String (b.engine.loopBlocks().sectionLength()) + " ")
                   + (song ? "" : "not back in the song ") + tapped + section + back + "peak " + juce::String (loud, 3) + ")");
    }
}

static void runMasterPlayerSelfTest (const Check& check, const juce::File& root)
{
    // ---- songbook songs as the recording's song times (Tom, 28 Dec 2026), with made-up titles ----
    {
        using What = LoopReplay::What;
        const auto step = [] (juce::int64 at, What what, const juce::String& song = {})
        {
            LoopReplay::Step s;
            s.at = at;
            s.what = what;
            s.song = song;
            s.event.sw = 0;
            s.event.kind = PedalEvent::Kind::down;
            return LoopReplay::lineFor (s);
        };

        // Three songbook songs: the second on the looper song already loaded, with a loop still going that is stopped and
        // cleared a moment into it; the third loads another looper song.
        const auto text = LoopReplay::headerText (48000.0, "General", false, {}, -1.0f)
                            + step (0, What::book, "Made-up tune one") + step (48000, What::pedal)
                            + step (480000, What::book, "Made-up tune two") + step (500000, What::pedal) + step (520000, What::empty)
                            + step (600000, What::pedal)
                            + step (960000, What::song, "Other layout") + step (960480, What::book, "Made-up tune three");
        const auto tape = LoopReplay::parse (text);
        const auto marks = LoopReplay::markers (tape);
        const bool three = marks.size() == 3 && marks[0].song == "Made-up tune one" && marks[0].book && marks[0].seconds == 0.0
                             && marks[1].song == "Made-up tune two" && marks[1].book && std::abs (marks[1].seconds - 10.0) < 1.0e-9
                             && marks[2].song == "Made-up tune three" && marks[2].book && std::abs (marks[2].seconds - 20.0) < 1.0e-9;
        const bool noted = tape.count (What::book) == 3 && tape.count (What::empty) == 1 && tape.count (What::pedal) == 3 && tape.count (What::song) == 1;
        check (three && noted,
               "songbook times: every song opened in the songbook is a song of the recording by its title, on the looper song already loaded too, and one that loads a looper song is one song, not two ("
                 + juce::String ((int) marks.size()) + " songs)");

        const bool clean = LoopReplay::pressesFrom (tape, 0) == 0 && LoopReplay::pressesFrom (tape, 960000) == 960000
                             && LoopReplay::pressesFrom (tape, 480000) == 520000 && LoopReplay::pressesFrom (tape, 530000) == 530000
                             && LoopReplay::pressesFrom (tape, 490000) == 520000;
        auto never = tape;
        never.steps.erase (std::remove_if (never.steps.begin(), never.steps.end(), [] (const LoopReplay::Step& x) { return x.what == What::empty || x.what == What::song; }), never.steps.end());
        check (clean && LoopReplay::pressesFrom (never, 480000) == std::numeric_limits<juce::int64>::max(),
               "songbook times: picked up at a song where loops were still going on the night, the looper presses are left out until the looper was empty (a press that stopped a loop can not start one); at a clean start none is left out");
    }

    // ---- the player on its own, on a made-up file ----
    {
        constexpr double rate = 48000.0;
        const auto folder = root.getChildFile ("master-test");
        folder.createDirectory();
        const int len = 72000;      // 1.5 s
        std::array<std::vector<float>, 2> made { std::vector<float> ((size_t) len), std::vector<float> ((size_t) len) };
        juce::Random noise (7);

        for (int i = 0; i < len; ++i)
        {
            made[0][(size_t) i] = 0.3f * (float) std::sin (twoPi * 440.0 * i / rate) + 0.05f * (noise.nextFloat() - 0.5f);
            made[1][(size_t) i] = 0.2f * (float) std::sin (twoPi * 997.0 * i / rate) + 0.05f * (noise.nextFloat() - 0.5f);
        }

        {
            const auto file = folder.getChildFile (juce::String ("07 ") + MasterPlayer::preMasterTrack + ".wav");
            std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
            juce::WavAudioFormat wav;
            auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
            const float* chans[2] { made[0].data(), made[1].data() };
            w->writeFromFloatArrays (chans, 2, len);
        }

        const auto read = stereoFile (MasterPlayer::preMasterIn (folder));      // as 24 bits hold it
        MasterPlayer mp;
        mp.prepare (rate, block);
        std::vector<float> l ((size_t) block, 0.5f), r ((size_t) block, 0.5f);
        const bool untouched = ! mp.replace (l.data(), r.data(), block) && l[3] == 0.5f && r[60] == 0.5f;
        check (untouched, "master player: closed, it hands the recording mix back untouched (not one sample changes)");

        const auto error = mp.open (folder, false);
        mp.scanPeaksNow();
        const auto peaks = mp.peaks();
        const float loudest = peaks.empty() ? 0.0f : *std::max_element (peaks.begin(), peaks.end());
        check (error.isEmpty() && read[0].size() == (size_t) len && std::abs (mp.lengthSeconds() - 1.5) < 1.0e-9 && peaks.size() == (size_t) MasterPlayer::peakBins && loudest > 0.3f && loudest < 0.36f,
               "master player: it opens a recording's file from before mastering, knows its length and draws its picture (" + error + ")");

        // Plays out the next 'blocks' blocks, as the sound thread would; 'delayed' feeds take() what came out 'delay' samples before.
        std::array<std::vector<float>, 2> heard;
        std::vector<float> lineL (4096, 0.0f), lineR (4096, 0.0f);
        int lineAt = 0, delay = 0;
        int starve = 0;     // blocks the reading thread is late by (the queue empty), as after a jump on a busy computer
        const auto play = [&] (int blocks)
        {
            heard[0].clear(); heard[1].clear();
            for (int b = 0; b < blocks; ++b)
            {
                if (starve > 0) --starve;
                else            mp.fillNow();
                mp.replace (l.data(), r.data(), block);
                heard[0].insert (heard[0].end(), l.begin(), l.end());
                heard[1].insert (heard[1].end(), r.begin(), r.end());
                std::vector<float> dl ((size_t) block), dr ((size_t) block);
                for (int i = 0; i < block; ++i)
                {
                    lineL[(size_t) lineAt] = l[(size_t) i]; lineR[(size_t) lineAt] = r[(size_t) i];
                    const int from = (lineAt - delay + 4096) % 4096;
                    dl[(size_t) i] = lineL[(size_t) from]; dr[(size_t) i] = lineR[(size_t) from];
                    lineAt = (lineAt + 1) % 4096;
                }
                mp.take (dl.data(), dr.data(), block);
                if (b % 8 == 7) mp.tick();
            }
        };
        // After the 10 ms fade in, the samples are the file's, from 'from' on, both sides.
        const auto matches = [&] (int skip, const std::function<int (int)>& fileAt)
        {
            for (int k = skip; k < (int) heard[0].size(); ++k)
            {
                const int at = fileAt (k);
                if (at < 0 || at >= len || heard[0][(size_t) k] != read[0][(size_t) at] || heard[1][(size_t) k] != read[1][(size_t) at])
                    return false;
            }
            return ! heard[0].empty();
        };

        play (20);
        const bool silentPaused = std::all_of (heard[0].begin(), heard[0].end(), [] (float x) { return x == 0.0f; });
        mp.play();
        play (400);
        const int fade = 480;
        check (silentPaused && matches (fade, [] (int k) { return k; }) && std::abs (mp.positionSeconds() - 400.0 * block / rate) < 0.002,
               "master player: paused it is silent; playing, it is the file sample for sample on both sides, and it says where it is (" + juce::String (mp.positionSeconds(), 3) + " s)");

        mp.seek (1.0);
        play (100);
        check (matches (fade, [] (int k) { return 48000 + k; }), "master player: a tap on the timeline goes to that point exactly (1.000 s) and plays on from there");

        mp.setSection (0.5, 0.75);
        mp.setLoop (true);
        play (500);         // 32000 samples: round the 12000-sample section more than twice
        check (mp.isLooping() && matches (fade, [] (int k) { return 24000 + k % 12000; }),
               "master player: a section goes round and round, its end running straight into its start with not a sample lost or doubled");

        // A master of the section, through a pretend chain 37 samples late: the file is the section, exactly, at its length.
        delay = 37;
        mp.setSection (0.5, 1.0);
        const auto started = mp.startMaster (delay);
        starve = 7;         // the first blocks after Rec find the queue empty: they must not count (bug check, 28 Dec 2026)
        for (int i = 0; i < 60 && mp.isMastering(); ++i)
            play (20);
        const auto master = stereoFile (mp.lastMaster());
        bool exact = started.isEmpty() && ! mp.isMastering() && master[0].size() == 24000 && mp.lastMaster().getFileName().startsWith (MasterPlayer::masterPrefix);
        for (size_t k = 0; exact && k < master[0].size(); ++k)
            exact = master[0][k] == read[0][24000 + k] && master[1][k] == read[1][24000 + k];
        check (exact, "master player: Rec writes a new master of the section, the chain's own delay left out, sample for sample and the section's length exactly, even when the reading is late to start ("
                        + mp.lastMaster().getFileName() + ", " + juce::String ((int) master[0].size()) + " samples)");

        // The whole recording, from its very first sample (no fade in), then a master stopped part way is kept, named so.
        delay = 0;
        mp.setSection (0.0, 0.0);
        mp.startMaster (0);
        starve = 5;
        for (int i = 0; i < 80 && mp.isMastering(); ++i)
            play (20);
        const auto whole = stereoFile (mp.lastMaster());
        bool wholeRight = whole[0].size() == (size_t) len;
        for (size_t k = 0; wholeRight && k < whole[0].size(); ++k)
            wholeRight = whole[0][k] == read[0][k] && whole[1][k] == read[1][k];
        const bool wholeNamed = ! mp.lastMaster().getFileName().contains (MasterPlayer::beingWritten);
        mp.startMaster (0);
        play (100);
        const bool namedWhileWriting = mp.lastMaster().getFileName().contains (MasterPlayer::beingWritten)     // a crash now leaves it so
                                         && MasterPlayer::mastersIn (folder).size() == 2;                          // and it is no master yet
        mp.stopMaster();
        const bool cut = wholeNamed && namedWhileWriting && ! mp.lastMaster().getFileName().contains (MasterPlayer::beingWritten)
                           && mp.lastMaster().getFileName().contains ("(cut short)") && mp.lastMaster().existsAsFile() && MasterPlayer::mastersIn (folder).size() == 3;
        check (wholeRight && cut && stereoFile (MasterPlayer::preMasterIn (folder))[0] == read[0],
               "master player: a master of the whole recording starts at its first sample, full; one stopped early is kept and named \"(cut short)\"; while one is written its name says \"(being written)\" and it is not listed as a master, so a crash never leaves one that looks finished; the recording's own file is never changed");
        mp.close();
    }

    // ---- through the engine at 48 kHz: the file is written, the player stands in for the recording mix, and stems ----
    {
        auto bench = std::make_unique<Bench> (48000.0);
        auto& b = *bench;
        auto& mixer = b.engine.mixer();
        auto setup = defaultMixerSetup();
        mixer.setAll (setup);
        mixer.setOn (true);
        b.source = [&b] (int s, juce::int64 t) { return 0.05f * (float) std::sin (twoPi * (220.0 + 130.0 * s) * (double) t / b.rate); };
        b.run (40);

        juce::Thread::sleep (1100);
        const auto error = mixer.startRecording (Mixer::recordingFolder());
        b.run (2250);       // three seconds: long enough for the mastering chain's slow compressor to have settled
        mixer.stopRecording();
        const auto folder = mixer.recorder().folder();
        const auto pre = stereoFile (MasterPlayer::preMasterIn (folder));
        const auto mix = stereoFile (findWav (folder, "Recording mix"));
        double level = 0.0;
        for (float x : pre[0]) level = std::max (level, (double) std::abs (x));
        check (error.isEmpty() && pre[0].size() == 144000 && mix[0].size() == 144000 && level > 0.01
                   && folder.getChildFile ("About this recording.txt").loadFileAsString().contains ("Recording mix before mastering"),
               "master player: a recording that writes the recording mix also writes it from before its mastering chain, the same length, and its note says what it is ("
                   + error + " " + juce::String ((int) pre[0].size()) + " and " + juce::String ((int) mix[0].size()) + " samples, peak " + juce::String (level, 4) + ")");

        // Opened in the player: the recording mix is the file now, on the studio monitors (Studio on, never Hear), recording
        // is refused, and closed, Studio is off again and Hear is as it was.
        const bool hearBefore = mixer.recordingHeard();
        const auto opened = b.engine.openMaster (folder.getFileName(), false);
        const auto refused = mixer.startRecording (Mixer::recordingFolder());
        const bool hearing = mixer.studio() && mixer.recordingHeard() == hearBefore;
        auto& mp = b.engine.masterPlayer();
        const auto masterError = b.engine.startMastering();
        b.tickEngine = true;
        for (int i = 0; i < 300 && mp.isMastering(); ++i)
            b.run (20);
        b.tickEngine = false;
        const auto master = stereoFile (mp.lastMaster());
        double worst = 0.0;
        // The recording's own mix file is late by the mastering chain's delay (its limiter looks ahead); a master leaves that
        // delay out, so it lines up with the file it was made from.
        const size_t late = (size_t) juce::jmax (0, mixer.recordingChainDelay());
        if (master[0].size() == mix[0].size())
            // Compared over the last second. Earlier the two differ, and should: the recording's compressors began the take from
            // rest, while a master's have already heard the mix (measured 28 Dec 2026: 0.1 apart at first, 0.004 after a second).
            for (size_t k = 96000; k + late < master[0].size(); ++k)
                worst = std::max ({ worst, (double) std::abs (master[0][k] - mix[0][k + late]), (double) std::abs (master[1][k] - mix[1][k + late]) });
        // Told when it fails: the shift at which the two files agree best, and where they differ most at the expected one.
        int bestLag = 0, worstAt = 0;
        double bestWorst = 1.0e9;
        if (master[0].size() == mix[0].size() && worst >= 1.0e-3)
        {
            for (int lag = 0; lag <= 400; ++lag)
            {
                double w = 0.0;
                for (size_t k = 9600; k + (size_t) lag < master[0].size(); ++k)
                    w = std::max (w, (double) std::abs (master[0][k] - mix[0][k + (size_t) lag]));
                if (w < bestWorst) { bestWorst = w; bestLag = lag; }
            }
            double w = 0.0;
            for (size_t k = 4800; k + late < master[0].size(); ++k)
                if (const double d = std::abs (master[0][k] - mix[0][k + late]); d > w) { w = d; worstAt = (int) k; }
        }
        juce::String overTime;
        if (master[0].size() == mix[0].size() && worst >= 1.0e-3)
            for (size_t from = 0; from + 4800 + late <= master[0].size(); from += 4800)
            {
                double w = 0.0, a = 0.0, m2 = 0.0;
                for (size_t k = from; k < from + 4800; ++k)
                {
                    w = std::max (w, (double) std::abs (master[0][k] - mix[0][k + late]));
                    a = std::max (a, (double) std::abs (master[0][k]));
                    m2 = std::max (m2, (double) std::abs (mix[0][k + late]));
                }
                overTime << " " << juce::String (w, 3) << "/" << juce::String (a, 3) << "/" << juce::String (m2, 3);
            }
        b.engine.closeMaster();
        check (opened.isEmpty() && refused.isNotEmpty() && hearing && ! mixer.studio() && mixer.recordingHeard() == hearBefore && ! mp.isOpen(),
               "master player: open, it plays on the studio monitors (Studio on, Hear untouched), a new recording is refused (it stands in for the recording mix), and closed, Studio is off again");
        check (masterError.isEmpty() && master[0].size() == mix[0].size() && worst < 1.0e-3,
               "master player: mastered again with nothing changed, the new master is the recording mix as it was recorded, once the compressors have settled (" + masterError + " largest difference " + juce::String (worst, 6)
                   + ", " + juce::String ((int) master[0].size()) + " and " + juce::String ((int) mix[0].size()) + " samples, chain delay " + juce::String ((int) late) + ", best shift " + juce::String (bestLag) + " at " + juce::String (bestWorst, 6) + ", worst at sample " + juce::String (worstAt) + "; by tenth of a second, difference/master/mix:" + overTime + ")");

        // Stems: every channel in use after its processing, each mixer effect, whatever the act's record points; the act is untouched.
        const auto pointsBefore = mixer.setup().channel[0].record;
        juce::Thread::sleep (1100);     // a recording's folder is named to the second
        const auto stemError = mixer.startRecording (Mixer::recordingFolder(), true);
        b.run (100);
        mixer.stopRecording();
        const auto names = mixer.recorder().fileNames();
        int stemFiles = 0, effectFiles = 0, on = 0;
        for (const auto& n : names) { if (n.contains ("(stem)")) ++stemFiles; if (n.contains (" Effect ")) ++effectFiles; }
        for (const auto& ch : mixer.setup().channel) if (ch.on && ch.socket >= 0 && ch.iem == 0) ++on;
        int fxOn = 0;
        for (const auto& f : mixer.setup().fx) if (f.on) ++fxOn;
        check (stemError.isEmpty() && stemFiles == on && on > 0 && effectFiles == fxOn && mixer.setup().channel[0].record == pointsBefore,
               "stems: a recording with Stems writes every channel in use (" + juce::String (stemFiles) + ") and each mixer effect (" + juce::String (effectFiles)
               + ") as files of their own, all from the same first sample, and changes no record point of the act");

        // A stem for every loop and overdub (29 Dec 2026): the channel's own file is its live sound, and every layer the
        // looper builds during the recording is a file of its own, named when the recording stops; all the same length.
        {
            juce::Thread::sleep (1100);
            auto& looper = b.engine.looper();
            looper.clearAll();
            b.run (50);
            const auto layerError = mixer.startRecording (Mixer::recordingFolder(), stemsLayers);
            const auto layerFolder = mixer.recorder().folder();
            const auto press = [&] (int blocks) { looper.pedal (foot (0, PedalEvent::Kind::down)); b.run (5); looper.pedal (foot (0, PedalEvent::Kind::up)); b.run (blocks - 5); };
            b.run (100);
            press (400);        // record
            press (700);        // the loop closes and plays
            press (300);        // an overdub
            press (600);        // ends
            press (300);        // a second overdub: the first becomes part of the loop, and is kept by itself
            press (600);        // ends
            looper.clearAll();
            b.run (100);
            mixer.stopRecording();
            b.run (4);
            mixer.layerStems().tidy();

            int layerFiles = 0, liveFiles = 0, left = 0, sameLength = 0, files = 0, sounding = 0;
            juce::int64 length = -1;
            bool quietBefore = true;
            juce::StringArray layerNames;

            for (const auto& f : layerFolder.findChildFiles (juce::File::findFiles, false, "*.wav"))
            {
                const auto name = f.getFileName();
                const auto sound = wholeFile (f);
                ++files;
                if (length < 0) length = (juce::int64) sound.size();
                if ((juce::int64) sound.size() == length) ++sameLength;
                if (name.contains ("Loop stem ")) ++left;     // the recorder writes "NN Loop stem NN.wav"
                if (name.contains (" live (stem)")) ++liveFiles;

                if (name.contains (" layer ") && name.contains ("(stem)"))
                {
                    ++layerFiles;
                    layerNames.add (name.upToLastOccurrenceOf (".wav", false, false));
                    float peak = 0.0f, early = 0.0f;
                    for (size_t i = 0; i < sound.size(); ++i)
                    {
                        peak = juce::jmax (peak, std::abs (sound[i]));
                        if (i < (size_t) (400 * block)) early = juce::jmax (early, std::abs (sound[i]));     // the first loop has not closed yet
                    }
                    if (peak > 0.01f) ++sounding;
                    quietBefore = quietBefore && early == 0.0f;
                }
            }

            int liveWanted = 0;
            for (const auto& ch : mixer.setup().channel) if (ch.on && ch.socket >= 0 && ch.iem == 0) ++liveWanted;
            const auto about = layerFolder.getChildFile ("About this recording.txt").loadFileAsString();

            check (layerError.isEmpty() && layerFiles >= 3 && sounding == layerFiles && quietBefore && left == 0 && liveFiles == liveWanted && files > 0 && sameLength == files
                       && ! about.contains ("Loop stem ") && ! layerNames.isEmpty() && about.contains (layerNames[0] + ".wav") && ! mixer.layerStems().isOn(),
                   "a stem for every loop: a recording made with layer stems holds each channel's live sound (" + juce::String (liveFiles) + ") and a file for the loop and for each of its two overdubs ("
                       + layerNames.joinIntoString (", ") + "), silent until the loop exists, every file the same length (" + juce::String (sameLength) + " of " + juce::String (files)
                       + "), the unused layer files gone (" + juce::String (left) + " left) and the folder's note naming them " + layerError);
        }

        // Raw stems (29 Dec 2026): the same, but each layer is the raw socket's sound, the sockets are kept raw whatever
        // the act says, and the channels' own files are the act's record points as ever.
        {
            juce::Thread::sleep (1100);
            auto& looper = b.engine.looper();
            looper.clearAll();
            b.run (50);
            auto recSet = mixer.setup().rec;
            const bool copyWas = recSet.checkCopy;
            recSet.checkCopy = false;
            mixer.setRecord (recSet);
            b.run (20);
            const auto rawError = mixer.startRecording (Mixer::recordingFolder(), stemsRaw);
            const auto rawFolder = mixer.recorder().folder();
            const auto press = [&] (int blocks) { looper.pedal (foot (0, PedalEvent::Kind::down)); b.run (5); looper.pedal (foot (0, PedalEvent::Kind::up)); b.run (blocks - 5); };
            b.run (100);
            press (400);        // record
            press (700);        // the loop closes and plays
            press (300);        // an overdub
            press (600);        // ends
            looper.clearAll();
            b.run (100);
            mixer.stopRecording();
            b.run (4);
            mixer.layerStems().tidy();
            recSet = mixer.setup().rec;
            recSet.checkCopy = copyWas;
            mixer.setRecord (recSet);

            int rawLayers = 0, rawSockets = 0, liveStems = 0, left = 0, sameLength = 0, files = 0, sounding = 0;
            juce::int64 length = -1;
            juce::StringArray layerNames;

            for (const auto& f : rawFolder.findChildFiles (juce::File::findFiles, false, "*.wav"))
            {
                const auto name = f.getFileName();
                const auto sound = wholeFile (f);
                ++files;
                if (length < 0) length = (juce::int64) sound.size();
                if ((juce::int64) sound.size() == length) ++sameLength;
                if (name.contains ("Loop stem ")) ++left;     // the recorder writes "NN Loop stem NN.wav"
                if (name.contains (" live (stem)")) ++liveStems;
                if (name.contains ("(raw for soundcheck)") || name.contains ("(raw)")) ++rawSockets;

                if (name.contains (" raw loop T") && name.contains ("(stem)"))
                {
                    ++rawLayers;
                    layerNames.add (name.upToLastOccurrenceOf (".wav", false, false));
                    float peak = 0.0f;
                    for (const auto v : sound) peak = juce::jmax (peak, std::abs (v));
                    if (peak > 0.01f) ++sounding;
                }
            }

            check (rawError.isEmpty() && rawLayers >= 2 && sounding == rawLayers && left == 0 && liveStems == 0 && rawSockets > 0 && files > 0 && sameLength == files
                       && ! mixer.layerStems().isOn(),
                   "raw stems: a recording made with raw stems holds every socket in use raw, although the act keeps no raw copy (" + juce::String (rawSockets)
                       + "), and the loop and its overdub as raw files of their own (" + layerNames.joinIntoString (", ") + "), every file the same length (" + juce::String (sameLength)
                       + " of " + juce::String (files) + "), with no spare layer file left (" + juce::String (left) + ") " + rawError);
        }

        // A soundcheck's Rec: the recording from its start, once, recorded as a new recording that stops by itself at its end.
        juce::Thread::sleep (1100);
        b.engine.soundcheckDeckWithoutThread();
        b.tickEngine = true;
        const int before = Mixer::recordingFolder().findChildFiles (juce::File::findDirectories, false).size();
        const auto again = b.engine.recordSoundcheck (folder.getFileName());
        const bool recordingNow = mixer.recorder().isRecording();
        b.run (2600);
        const int after = Mixer::recordingFolder().findChildFiles (juce::File::findDirectories, false).size();
        const auto newFolder = mixer.recorder().folder();
        const auto newPre = stereoFile (MasterPlayer::preMasterIn (newFolder));
        check (again.isEmpty() && recordingNow && ! mixer.recorder().isRecording() && ! b.engine.soundcheck().isPlaying() && after == before + 1
                   && newFolder != folder && newPre[0].size() > 40000 && b.engine.soundcheckRecordingOf().isEmpty(),
               "soundcheck Rec: the soundcheck plays once from its start and is recorded as a new recording (its own file before mastering too), which stops at the end; the old one is untouched ("
                   + again + " " + juce::String ((int) recordingNow) + juce::String ((int) mixer.recorder().isRecording()) + juce::String ((int) b.engine.soundcheck().isPlaying()) + " folders " + juce::String (after - before) + ", " + juce::String ((int) newPre[0].size()) + " samples)");
        b.tickEngine = false;
    }
}


// The client copy (29 Dec 2026, Tom's yes: "one button that takes a finished master, names it by song and date, and makes a small
// file to send"; src/ClientCopy.h, docs/recording.md "The client copy").
/** The Drive upload's two small files (docs/drive-upload.md): the busy word the app writes for the script, and the report line. */
static void runDriveUploadSelfTest (const Check& check, const juce::File& root)
{
    drive::Doing d;
    bool words = drive::busyWord (d) == "none";
    d.gig = true;           words = words && drive::busyWord (d) == "gig mode";
    d.recording = true;     words = words && drive::busyWord (d) == "recording";
    drive::Doing each[6];
    each[0].soundcheck = true; each[1].master = true; each[2].tune = true; each[3].clientCopy = true; each[4].gig = true; each[5].recording = true;
    for (auto& e : each)
        words = words && drive::busyWord (e) != "none";
    check (words, "drive upload: anything the rig is doing that an upload must not share the computer with makes the busy word other than none");

    // An engine of the self-test has no file: it must write nothing (so a self-test beside the running app never says "none").
    drive::BusyFile quiet;
    const bool writesNothing = ! quiet.update ("none", 1000);

    drive::BusyFile busy;
    busy.file = root.getChildFile ("Drive upload").getChildFile ("rig-busy.txt");
    const bool first = busy.update ("recording", 1000);
    const auto text = busy.file.loadFileAsString();
    const bool same = ! busy.update ("recording", 1030);                    // the same word within a minute: left alone
    const bool changed = busy.update ("none", 1031) && busy.file.loadFileAsString().contains ("busy: none\nat: 1031\n");
    const bool minute = ! busy.update ("none", 1060) && busy.update ("none", 1091);   // the same word written again once a minute
    const bool clean = ! busy.file.getSiblingFile ("rig-busy.txt.new").exists() && ! busy.file.loadFileAsString().containsChar ('\r');   // the script reads it with sed
    check (writesNothing && first && text.contains ("busy: recording\nat: 1000\n") && same && changed && minute && clean,
           "drive upload: the busy file says the word and the time, again at a change and once a minute, written whole, and an engine with no file writes nothing");

    const auto state = root.getChildFile ("Drive upload").getChildFile ("state.txt");
    const bool none = drive::reportText (state).startsWith ("DRIVE UPLOAD: not set up");
    state.replaceWithText ("# written by linux/drive-upload.sh\nnow: waiting, not on the home Wi-Fi\nlast: 2026-12-29 21:00, 2 files\n");
    const auto line = drive::reportText (state);
    check (none && line == "DRIVE UPLOAD: now: waiting, not on the home Wi-Fi; last: 2026-12-29 21:00, 2 files;\n",
           "drive upload: the report's line is the script's state on one line, or says it is not set up");
}

static void runClientCopySelfTest (const Check& check, const juce::File& root)
{
    using What = LoopReplay::What;
    const auto step = [] (juce::int64 at, What what, const juce::String& song = {})
    {
        LoopReplay::Step s;
        s.at = at;
        s.what = what;
        s.song = song;
        s.event.sw = 0;
        s.event.kind = PedalEvent::Kind::down;
        return LoopReplay::lineFor (s);
    };

    // ---- the names ----
    {
        std::vector<LoopReplay::Marker> marks { { 0.0, "Made-up tune one", true }, { 100.0, "Made-up tune two", true }, { 400.0, "Made-up tune three", true } };
        double a = 0.0, b = 0.0;
        const bool parsed = ClientCopy::sectionOf ("Master 2026-12-29 10-00-00 (95 to 312 s).wav", a, b) && a == 95.0 && b == 312.0
                              && ! ClientCopy::sectionOf ("Master 2026-12-29 10-00-00.wav", a, b)
                              && ClientCopy::sectionOf ("Master 2026-12-29 10-00-00 (95 to 312 s) (cut short).wav", a, b) && a == 95.0;
        const bool songs = ClientCopy::songFor (marks, 95.0, 312.0, 500.0) == "Made-up tune two"
                             && ClientCopy::songFor (marks, 401.0, 480.0, 500.0) == "Made-up tune three"
                             && ClientCopy::songFor (marks, 0.0, 0.0, 500.0).isEmpty()
                             && ClientCopy::songFor ({ { 0.0, "General", false }, { 2.0, "Made-up tune one", true } }, 0.0, 0.0, 300.0) == "Made-up tune one"
                             && ClientCopy::songFor ({ { 0.0, "Layout 4", false } }, 0.0, 0.0, 60.0, [] (const juce::String& n) { return n == "Layout 4" ? juce::String ("Shown name") : juce::String(); }) == "Shown name";
        const bool words = ClientCopy::dateOf ("2026-12-29 20-00-00") == "2026-12-29" && ClientCopy::dateOf ("Odd name").isEmpty()
                             && ClientCopy::safeName ("AC/DC: \"Back\" ?") == "AC-DC- 'Back'" && ClientCopy::safeName ("..x..") == "x";
        check (parsed && songs && words,
               "client copy: a master's section is read from its name, the song is the one the section covers most of (a whole recording only when one song is nearly all of it), the date is the recording's, and the name is one every computer and phone takes ("
                 + juce::String (parsed ? "" : "parsed ") + (songs ? "" : "songs ") + (words ? "" : "words ") + ")");
    }

    // ---- making one, as the 16-bit WAV every computer can make ----
    const auto folder = root.getChildFile ("Recordings").getChildFile ("2026-12-29 20-00-00");
    folder.createDirectory();
    constexpr double rate = 48000.0;
    const auto text = LoopReplay::headerText (rate, "General", false, {}, -1.0f)
                        + step (0, What::book, "Made-up tune one") + step (48000, What::book, "Made-up tune two") + step (96000, What::book, "Made-up tune three");
    folder.getChildFile (LoopReplay::fileName).replaceWithText (text);

    const int len = 60000;     // 1.25 s, section 1 to 2 s = tune two
    const auto master = folder.getChildFile ("Master 2026-12-29 21-00-00 (1 to 2 s).wav");
    {
        juce::AudioBuffer<float> buf (2, len);
        for (int i = 0; i < len; ++i)
        {
            buf.setSample (0, i, 0.5f * (float) std::sin (twoPi * 440.0 * i / rate));
            buf.setSample (1, i, 0.4f * (float) std::sin (twoPi * 660.0 * i / rate));
        }
        std::unique_ptr<juce::OutputStream> out = master.createOutputStream();
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        if (writer != nullptr)
            writer->writeFromAudioSampleBuffer (buf, 0, len);
    }
    juce::MemoryBlock before;
    master.loadFileAsData (before);

    ClientCopy cc;
    ClientCopy::wavOnly = true;
    // A master a crash left half written (its name still says so, 1 Jan 2027, a review) is no master: never listed, never the
    // client copy's pick, refused by name.
    const auto crashLeft = folder.getChildFile ("Master 2026-12-29 21-05-00" + juce::String (MasterPlayer::beingWritten) + ".wav");
    master.copyFileTo (crashLeft);
    const bool crashLeftOut = crashLeft.existsAsFile() && MasterPlayer::mastersIn (folder).size() == 1 && MasterPlayer::mastersIn (folder)[0] == master
                                && cc.start (folder, crashLeft.getFileName()).isNotEmpty();
    crashLeft.deleteFile();
    const auto bad = crashLeftOut && cc.start (folder, "../" + master.getFileName()) .isNotEmpty() && cc.start (folder, "Made-up tune one.wav").isNotEmpty()
                       && cc.start (folder, "Master nothing.wav").isNotEmpty();
    const auto error = cc.start (folder, master.getFileName());
    const bool finished = error.isEmpty() && cc.waitForIt (20000);
    const auto made = folder.getChildFile ("Made-up tune two - 2026-12-29 (CD quality).wav");
    juce::MemoryBlock after;
    master.loadFileAsData (after);

    bool same = false;
    int bits = 0;
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (made.existsAsFile() ? formats.createReaderFor (made) : nullptr),
                                                 m (formats.createReaderFor (master));
        if (r != nullptr && m != nullptr && r->lengthInSamples == len && r->numChannels == 2 && r->sampleRate == rate)
        {
            bits = (int) r->bitsPerSample;
            juce::AudioBuffer<float> x (2, len), y (2, len);
            r->read (&x, 0, len, 0, true, true);
            m->read (&y, 0, len, 0, true, true);
            same = true;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < len && same; ++i)
                    same = std::abs (x.getSample (c, i) - y.getSample (c, i)) < 3.0f / 32768.0f;
        }
    }

    const bool noted = ClientCopy::madeFrom (folder, master.getFileName()) == made.getFileName()
                         && cc.progress().file == made.getFileName() && ! cc.progress().failed;
    bool leftovers = false;
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false))
        leftovers = leftovers || f.getFileName().endsWith (".part");

    check (bad && finished && made.existsAsFile() && bits == 16 && same && before == after && noted && ! leftovers
             && MasterPlayer::mastersIn (folder).size() == 1,
           "client copy: made from a master, it is named by the song its section covers and the recording's date, as long as the master, 16 bits within the dither of it, "
           "the master is not changed by one byte, the copy is noted beside the master, nothing half-made is left, a name that is not a master of that folder, or a master a crash left half written, is refused and never listed ("
             + juce::String (bad ? "" : "bad ") + (finished ? "" : "finished " + error + " ") + (made.existsAsFile() ? "" : "made ") + juce::String (bits) + " bits " + (same ? "" : "same ")
             + (before == after ? "" : "master changed ") + (noted ? "" : "noted ") + (leftovers ? "leftovers " : "") + ")");

    // ---- as an MP3, where this computer has lame or ffmpeg (the rig computer, after linux/install.sh) ----
    ClientCopy::wavOnly = false;
    const bool lame = launch::run ({ "lame", "--version" }, 10000).started, ffmpeg = ! lame && launch::run ({ "ffmpeg", "-version" }, 10000).started;

    if (lame || ffmpeg)
    {
        const auto again = cc.start (folder, master.getFileName());
        const bool done = again.isEmpty() && cc.waitForIt (60000);
        const auto mp3 = folder.getChildFile ("Made-up tune two - 2026-12-29.mp3");
        check (done && mp3.getSize() > 10000 && ClientCopy::madeFrom (folder, master.getFileName()) == mp3.getFileName() && ! cc.progress().failed,
               juce::String ("client copy: with ") + (lame ? "lame" : "ffmpeg") + " on this computer it is an MP3 at 320 kbps (" + juce::String (mp3.getSize()) + " bytes; " + cc.progress().result + ")");
    }
    else
    {
        check (true, "client copy: no lame or ffmpeg on this computer, so the MP3 step is not tried here (the WAV above is what it makes without one)");
    }
}

void runRecordingsSelfTest (const Check& check)
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("gigrig-recordings-test-" + juce::String (juce::Random::getSystemRandom().nextInt (1000000)));
    root.createDirectory();
    Mixer::recordingFolderOverride = root.getChildFile ("Recordings");
    const auto tone = [] (double rate) { return [rate] (int s, juce::int64 t) { return 0.2f * (float) std::sin (twoPi * 110.0 * (s + 1) * (double) t / rate); }; };

    // ---- at 48 kHz: the raw copy, and playing it back sample for sample ----
    {
        auto bench = std::make_unique<Bench> (48000.0);
        auto& b = *bench;
        auto& mixer = b.engine.mixer();
        auto& sc = b.engine.soundcheck();
        b.source = tone (b.rate);

        const auto* same = sc.feed (b.inPtrs.data(), 16, block);
        check (same == b.inPtrs.data() && ! sc.isPlaying(), "soundcheck: while nothing is playing the engine is handed the very inputs it was given, so no sample changes");

        b.run (20);
        const auto startAt = b.t;
        const auto error = mixer.startRecording (Mixer::recordingFolder());
        b.run (750);        // one second
        mixer.stopRecording();
        const auto folder = mixer.recorder().folder();
        const auto sources = Soundcheck::sourcesIn (folder);
        bool filesRight = ! sources.empty();
        std::vector<std::vector<float>> files;
        juce::StringArray named;

        for (const auto& s : sources)
        {
            files.push_back (wholeFile (s.file));
            named.add (s.file.getFileName() + " = socket " + juce::String (s.socket + 1));
            const auto& f = files.back();
            filesRight = filesRight && f.size() == 48000;

            for (size_t i = 0; i < f.size() && filesRight; i += 7)
                filesRight = std::abs (f[i] - b.source (s.socket, startAt + (juce::int64) i)) < 1.0e-6f;
        }

        check (error.isEmpty() && filesRight && folder.getChildFile ("About this recording.txt").loadFileAsString().contains ("soundcheck: "),
               "soundcheck: a recording keeps a raw copy of every socket in use, from the first sample, and its note says which socket each file came from (" + named.joinIntoString ("; ") + ")");

        // Played straight from the queue: after the 10 ms fade in, each socket gets its file sample for sample, round and round.
        const auto started = sc.start (folder, true, false);
        bool everLive = false;
        const auto got = playOut (sc, 1600, 16, &everLive);
        bool exact = started.isEmpty() && ! sources.empty(), othersLive = true;
        unsigned used = 0;

        for (size_t k = 0; k < sources.size() && exact; ++k)
        {
            const auto& g = got[(size_t) sources[k].socket];
            const auto& f = files[k];
            used |= 1u << sources[k].socket;
            exact = std::abs (g[0]) < 1.0e-3f;

            for (size_t i = 480; i < g.size() && exact; ++i)
                exact = g[i] == f[i % f.size()];
        }

        for (int s = 0; s < 16; ++s)
            if ((used & (1u << s)) == 0)
                for (const auto v : got[(size_t) s])
                    othersLive = othersLive && v == 0.0f;

        check (exact && ! everLive && othersLive && sc.sockets() == used && sc.isPlaying() && std::abs (sc.lengthSeconds() - 1.0) < 1.0e-6
                 && sc.positionSeconds() < 1.0 && sc.missedBlocks() == 0,
               "soundcheck: each socket is given its own file sample for sample after a 10 ms fade in, the end runs straight into the start, and no other socket is touched");

        // Through the whole engine: a recording made while the soundcheck plays holds the same samples, so the rig really hears it.
        b.source = [] (int, juce::int64) { return 0.0f; };      // nothing is plugged in
        const auto playedBefore = (juce::int64) 1600 * block;
        const auto second = mixer.startRecording (Mixer::recordingFolder().getChildFile ("again"));
        b.run (400);
        mixer.stopRecording();
        const auto again = Soundcheck::sourcesIn (mixer.recorder().folder());
        bool heard = second.isEmpty() && again.size() == sources.size() && ! again.empty();

        for (size_t k = 0; k < again.size() && heard; ++k)
        {
            const auto f2 = wholeFile (again[k].file);
            const auto& f1 = files[k];
            heard = again[k].socket == sources[k].socket && f2.size() == (size_t) 400 * block;

            for (size_t i = 0; i < f2.size() && heard; ++i)
                heard = f2[i] == f1[(size_t) ((playedBefore + (juce::int64) i) % (juce::int64) f1.size())];
        }

        check (heard, "soundcheck: the engine hears the recording at its sockets (a new recording made while it plays holds exactly the same samples, so an old take can be mixed again)");

        sc.stop();
        check (! sc.isPlaying() && sc.feed (b.inPtrs.data(), 16, block) == b.inPtrs.data() && sc.sockets() == 0u,
               "soundcheck: Stop hands every socket back to what is plugged into it");

        // Once through, it stops by itself.
        const auto once = sc.start (folder, false, false);
        const auto tail = playOut (sc, 760, 16);
        bool silentAfter = true;
        const auto& g0 = tail[(size_t) sources[0].socket];

        for (size_t i = 48000; i < g0.size(); ++i)
            silentAfter = silentAfter && g0[i] == 0.0f;

        check (once.isEmpty() && ! sc.isPlaying() && silentAfter && g0[47000] == files[0][47000],
               "soundcheck: played once, a recording plays to its last sample and then stops by itself");
        sc.stop();

        // With its own thread, as on the rig.
        const auto name = folder.getFileName();
        const auto viaEngine = b.engine.startSoundcheck (name);
        const bool ready = sc.waitUntilReady (3000);
        float peak = 0.0f;

        for (int i = 0; i < 40; ++i)
        {
            const auto* fed = sc.feed (b.inPtrs.data(), 16, block);
            for (int k = 0; k < block; ++k)
                peak = juce::jmax (peak, std::abs (fed[sources[0].socket][k]));
        }

        const bool refusesGone = b.engine.startSoundcheck ("no such recording").isNotEmpty() && b.engine.startSoundcheck ("../" + name).isNotEmpty();
        check (viaEngine.isEmpty() && ready && peak > 0.1f && refusesGone && sc.reportText().contains ("VIRTUAL SOUNDCHECK"),
               "soundcheck: the engine starts one by the recording's name with its own reader thread, and a name that is not a recording is refused");

        // ---- the recordings on the drive ----
        auto& lib = b.engine.recordings();
        const auto busyDelete = lib.remove (name);
        b.engine.soundcheck().stop();
        const auto usb = root.getChildFile ("USB STICK");
        usb.createDirectory();
        {
            // Which drives are offered (Tom, 30 Nov 2026: Windows calls a USB hard drive "fixed", and it was not offered).
            const auto offer = [] (const char* root, const char* system, const char* recordings, bool cd)
            {
                return RecordingLibrary::worthOffering (juce::File (root), juce::File (system), juce::File (recordings), cd);
            };
           #if JUCE_WINDOWS
            const bool right = offer ("G:\\", "C:\\", "C:\\Users\\someone\\Documents\\GigRig\\Recordings", false) && ! offer ("C:\\", "C:\\", "C:\\Users\\someone\\Documents\\GigRig\\Recordings", false)
                               && ! offer ("D:\\", "C:\\", "D:\\Recordings", false) && ! offer ("E:\\", "C:\\", "C:\\Recordings", true);
           #else
            const bool right = offer ("/Volumes/Stick", "/", "/Users/someone/Documents/GigRig/Recordings", false) && ! offer ("/", "/", "/Users/someone/Documents/GigRig/Recordings", false)
                               && ! offer ("/Volumes/Big", "/", "/Volumes/Big/Recordings", false) && ! offer ("/Volumes/Disc", "/", "/Users/someone/Recordings", true);
           #endif
            check (right, "recordings: any drive but the system's own, the one the recordings are on and a CD is offered for a copy, whether or not the system calls it removable");
        }

        RecordingLibrary::drivesOverride = { usb };
        RecordingLibrary::useDrivesOverride = true;

        // A third recording with no raw copy: it cannot be played back.
        auto set = mixer.setup().rec;
        set.checkCopy = false;
        mixer.setRecord (set);
        juce::Thread::sleep (1100);     // a folder is named by the second it started
        const auto third = mixer.startRecording (Mixer::recordingFolder());
        b.run (100);
        const auto liveCopy = lib.copy ({}, "USB STICK");
        const auto liveDelete = lib.remove (mixer.recorder().folder().getFileName());
        mixer.stopRecording();
        const auto plain = mixer.recorder().folder().getFileName();
        const auto noRaw = b.engine.startSoundcheck (plain);
        auto list = lib.list();
        const auto find = [&list] (const juce::String& n) { return std::find_if (list.begin(), list.end(), [&] (const RecordingLibrary::Info& i) { return i.name == n; }); };

        check (third.isEmpty() && list.size() == 2 && list[0].name == plain && list[1].name == name && list[1].soundcheckSockets == (int) sources.size() && list[0].soundcheckSockets == 0
                 && std::abs (list[1].seconds - 1.0) < 0.01 && list[1].files > (int) sources.size() && list[1].bytes > 48000 * 3 && ! list[1].kept && ! list[1].copied
                 && noRaw.contains ("raw") && busyDelete.contains ("soundcheck") && liveCopy.contains ("recording") && liveDelete.contains ("recorded"),
               "recordings: the list is newest first with each one's length, files and whether it can be played back; one with no raw files, one that is playing and one being recorded are each refused with the reason");

        // Keep, and a copy that is checked.
        const auto kept = lib.setKept (name, true);
        const auto keptDelete = lib.remove (name);
        const auto copyError = lib.copy ({ name }, "USB STICK");
        const bool finished = lib.waitForCopy (20000);
        const auto copied = usb.getChildFile (RecordingLibrary::driveFolder).getChildFile (name);
        bool identical = finished && copied.isDirectory();
        int compared = 0;

        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false))
        {
            if (f.getFileName() == RecordingLibrary::copiedFile)
                continue;

            identical = identical && copied.getChildFile (f.getFileName()).hasIdenticalContentTo (f);
            ++compared;
        }

        list = lib.list();
        const auto p = lib.progress();
        check (kept.isEmpty() && keptDelete.contains ("kept") && copyError.isEmpty() && identical && compared > 2 && find (name)->copied && find (name)->kept && ! find (plain)->copied
                 && ! p.running && ! p.failed && p.result.contains ("USB STICK") && lib.copy ({ name }, "NO SUCH DRIVE").isNotEmpty()
                 && lib.setKept ("../" + name, true).isNotEmpty() && lib.remove ("..").isNotEmpty(),
               "recordings: a kept recording cannot be deleted, a copy to USB holds every file byte for byte and is marked copied only after the check, and a wrong drive or a path instead of a name is refused");

        // Clearing: copied ones only, never a kept one.
        const auto clearedCopied = lib.clear (true);
        const bool bothStill = lib.list().size() == 2;      // one is kept, the other is not copied
        lib.setKept (name, false);
        const auto clearedCopied2 = lib.clear (true);
        list = lib.list();
        const bool onlyPlain = list.size() == 1 && list[0].name == plain && copied.isDirectory();
        lib.setKept (plain, true);
        const auto clearedAll = lib.clear (false);
        const bool keptStays = lib.list().size() == 1;
        lib.setKept (plain, false);
        const auto gone = lib.remove (plain);
        check (bothStill && onlyPlain && keptStays && gone.isEmpty() && lib.list().empty() && clearedCopied.contains ("Cleared 0") && clearedCopied2.contains ("Cleared 1") && clearedAll.contains ("1 kept")
                 && lib.reportText().contains ("RECORDINGS ON THE DRIVE") && lib.reportText().contains ("USB STICK"),
               "recordings: clearing the copied ones leaves the kept and the not yet copied, clearing all leaves only the kept, and the copy on the USB drive is never touched");

        RecordingLibrary::useDrivesOverride = false;
        RecordingLibrary::drivesOverride.clear();
    }

    // ---- at 96 kHz: the files are 48 kHz and are brought back up to the rig's rate ----
    {
        auto bench = std::make_unique<Bench> (96000.0);
        auto& b = *bench;
        auto& mixer = b.engine.mixer();
        auto& sc = b.engine.soundcheck();
        b.source = [] (int, juce::int64 t) { return 0.25f * (float) std::sin (twoPi * 1000.0 * (double) t / 96000.0); };
        juce::Thread::sleep (1100);
        const auto error = mixer.startRecording (Mixer::recordingFolder());
        b.run (750);        // half a second
        mixer.stopRecording();
        const auto folder = mixer.recorder().folder();
        const auto sources = Soundcheck::sourcesIn (folder);
        double fileRate = 0.0;
        const auto f = sources.empty() ? std::vector<float>() : wholeFile (sources[0].file, &fileRate);
        const auto started = sc.start (folder, true, false);
        const auto got = playOut (sc, 600, 16);
        bool right = error.isEmpty() && started.isEmpty() && sources.size() >= 2 && fileRate == 48000.0 && f.size() == 24000 && std::abs (sc.lengthSeconds() - 0.5) < 1.0e-6;
        double level = 0.0;

        if (right)
        {
            const auto& a = got[(size_t) sources[0].socket];
            const auto& c = got[(size_t) sources[1].socket];
            level = strength (a.data() + 9600, 19200, 1000.0, 96000.0);
            right = std::abs (level - 0.25) < 0.0025 && a == c;
        }

        check (right, "soundcheck at 96 kHz: the 48 kHz files are played at the rig's rate, at the pitch and level they were recorded (1 kHz at " + juce::String (level, 4)
                        + " for 0.2500), and every socket stays in step with the others");
        sc.stop();
    }

    runLoopReplaySelfTest (check, root);
    runLoopBlocksSelfTest (check, root);
    runMasterPlayerSelfTest (check, root);
    runClientCopySelfTest (check, root);
    runDriveUploadSelfTest (check, root);

    Mixer::recordingFolderOverride = juce::File();
    root.deleteRecursively();
}

} // namespace gigrig
