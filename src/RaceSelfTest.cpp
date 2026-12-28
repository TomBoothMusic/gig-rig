#include "AudioEngine.h"
#include "MasterPlayer.h"
#include "Pedal.h"
#include "QueuedWriter.h"
#include "RemoteApi.h"
#include "RtWatch.h"
#include "SongBook.h"
#include "StompSound.h"
#include "effects/Registry.h"

#include <atomic>
#include <cmath>
#include <iostream>
#include <functional>
#include <map>
#include <thread>

// THREE THREADS AT ONCE (18 Dec 2026, the third round of the gig-critical review; docs/handover.md, "1d").
//
// Every other check plays the rig from one thread: an order, then a few blocks of sound, then the next order. On a gig
// three things happen at the same moment: the sound thread works a block about 1,500 times a second, the screens send
// orders on the window's thread, and feet arrive on the pedal's own thread. A fault that needs two of them at once (a
// list the sound thread is reading while a screen changes it, a lock the sound thread waits for) can never show in a
// check that takes turns.
//
// This check runs the three for real: a sound thread playing blocks without a pause, a thread of random feet, and this
// thread sending random orders from every screen (mixer, effects, songs, the looper's layout, recording, the tuner, the
// BASS switch, the direct outs). It holds that:
//
//   - nothing crashes or hangs, and every sample sent to an output is a number, never scrubbed by the engine's last guard;
//   - in a build with the sound thread's watch (-DGIGRIG_RT_WATCH=ON, src/RtWatch.h) the sound thread asked for no memory
//     and took no lock while all of that went on (the whole self-test's last check says so);
//   - in a build with the compiler's thread detector (-fsanitize=thread) no two threads touch the same thing unguarded.
//
// GIGRIG_RACE_ORDERS=<n> sends more orders (CI sends a few hundred; a long run before a gig-critical change is cheap).

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;

    struct Dice
    {
        juce::Random r;
        explicit Dice (int seed) : r (seed) {}
        int upTo (int n)                    { return n <= 1 ? 0 : r.nextInt (n); }
        bool chance (double p)              { return r.nextDouble() < p; }
        double between (double lo, double hi) { return lo + r.nextDouble() * (hi - lo); }
    };

    juce::var order (const juce::String& op, std::initializer_list<std::pair<const char*, juce::var>> parts)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("op", op);
        for (const auto& p : parts)
            o->setProperty (p.first, p.second);
        return juce::var (o.get());
    }
}

void runRaceSelfTest (const Check& check)
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test three threads");
    root.deleteRecursively();
    const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
    songDir.createDirectory();
    presetDir.createDirectory();

    // ---- the queue between the sound thread and a recording's file (src/QueuedWriter.h) ----
    // Everything a recording writes goes through it. Two threads for real: one writes blocks without a pause into a queue
    // far too small for them, the queue's own thread writes the file. Every block the queue took must be in the file, whole
    // and in order; a block it refused (full) must be left out whole.
    {
        const auto file = root.getChildFile ("queue.wav");
        constexpr int blockSize = 64, blocksToWrite = 4000, queueSize = 1 << 12;
        juce::int64 refusedBlocks = 0;
        std::vector<float> sent;        // what the queue took, left channel

        {
            juce::TimeSliceThread thread ("self-test file queue");
            thread.startThread();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
            auto made = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (24));

            if (made != nullptr)
            {
                auto queue = std::make_unique<QueuedWriter> (made.release(), thread, queueSize);

                std::thread writer ([&]
                {
                    float left[blockSize], right[blockSize];
                    const float* both[2] { left, right };
                    juce::int64 n = 0;

                    for (int b = 0; b < blocksToWrite; ++b)
                    {
                        for (int i = 0; i < blockSize; ++i)
                        {
                            left[i] = (float) ((n + i) % 8191) / 8192.0f - 0.5f;     // a ramp every sample of which a 24-bit file holds exactly
                            right[i] = -left[i];
                        }

                        const rtwatch::Scope asTheSoundThread;

                        if (queue->write (both, blockSize))
                        {
                            const rtwatch::Pause thisChecksOwnList;
                            sent.insert (sent.end(), left, left + blockSize);
                            n += blockSize;
                        }
                        else
                        {
                            ++refusedBlocks;
                        }

                        if ((b & 3) == 0)
                            std::this_thread::sleep_for (std::chrono::microseconds (150));      // about the pace of real blocks, so both threads are at work together
                    }
                });

                writer.join();
                queue.reset();      // writes out the rest and closes the file
            }

            thread.stopThread (2000);
        }

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        bool same = reader != nullptr && reader->lengthInSamples == (juce::int64) sent.size() && ! sent.empty();

        if (same)
        {
            juce::AudioBuffer<float> read (2, (int) sent.size());
            reader->read (&read, 0, (int) sent.size(), 0, true, true);

            for (size_t i = 0; i < sent.size() && same; ++i)
                same = std::abs (read.getSample (0, (int) i) - sent[i]) < 1.0e-6f && std::abs (read.getSample (1, (int) i) + sent[i]) < 1.0e-6f;
        }

        check (same, "recording's file queue: with one thread writing without a pause and the queue's own thread filling the file, every block the queue took is in the file, whole and in order, and every block it refused is left out whole ("
                       + juce::String ((juce::int64) sent.size()) + " samples kept, " + juce::String (refusedBlocks) + " blocks refused by a queue made far too small on purpose)");
    }

    const int orders = juce::jmax (1, juce::SystemStats::getEnvironmentVariable ("GIGRIG_RACE_ORDERS", "500").getIntValue());
    constexpr int block = 64, sockets = 16;

    std::atomic<bool> stop { false };
    std::atomic<juce::int64> blocks { 0 }, notNumbers { 0 };
    std::atomic<int> feetMade { 0 };
    std::atomic<bool> feetRest { false };
    int refused = 0, taken = 0, scrubbed = -1;
    juce::String lastOrder;
    std::map<juce::String, int> takenOf;       // each kind of order, and how often the rig took it

    // Two rounds: the test interface's wiring, then the rig's own sockets (the Scarlett's way, where the direct outs are).
    for (int round = 0; round < 2; ++round)
    {
        stop.store (false);
        auto engineOwner = std::make_unique<AudioEngine>();
        auto& engine = *engineOwner;
        engine.openSimulated (96000.0, block, sockets, sockets);
        engine.mixer().setPresetRoot (root.getChildFile ("Mixer " + juce::String (round)));
        engine.mixer().setMainLocked (round == 1);
        Mixer::recordingFolderOverride = root.getChildFile ("Recordings");
        PedalInput pedal;
        SongBook book (engine, songDir, presetDir);
        RemoteApi api (engine, pedal, book);

        // The stomp and its page (28 Dec 2026): the kick is made on the sound thread while the screens turn its knobs.
        StompSound stomp (engine.kick(), root.getChildFile ("kick-pad " + juce::String (round) + ".txt"), root.getChildFile ("Kick sounds"), root.getChildFile ("Stomp presets"));
        api.setStomp (&stomp);
        engine.kick().setOn (true);

        // A foot's road, as the window wires it (MainComponent): the effects first, the looper for the rest.
        pedal.onEvent = [&engine] (const PedalEvent& event)
        {
            if (engine.effects().takePedal (event.sw, event.kind == PedalEvent::Kind::down, event.kind == PedalEvent::Kind::hold))
            {
                if (event.kind == PedalEvent::Kind::down)
                {
                    auto links = event;
                    links.linksOnly = true;
                    engine.looper().pedal (links);
                }
                return;
            }

            engine.looper().pedal (event);
        };

        const auto send = [&] (const juce::var& o)
        {
            lastOrder = juce::JSON::toString (o, true);
            const auto answer = api.command (o);
            const bool ok = (bool) answer.getProperty ("ok", false);
            (ok ? taken : refused)++;
            takenOf[o.getProperty ("op", {}).toString()] += ok ? 1 : 0;
            if (! ok && juce::SystemStats::getEnvironmentVariable ("GIGRIG_RACE_LOG", {}).isNotEmpty())
                std::cout << lastOrder << " -> " << answer.getProperty ("error", {}).toString() << std::endl;
        };

        // Something to work with: the mixer on, a few presets, songs, acts and venues of this rig's own.
        send (order ("mix.on", { { "on", true } }));
        send (order ("fx.enabled", { { "on", true } }));
        for (int c = 0; c < 4; ++c)
        {
            send (order ("fx.add", { { "chain", c }, { "type", c == 0 ? "studiodelay" : c == 1 ? "plate" : c == 2 ? "bass9" : "comp" } }));
            send (order ("fx.add", { { "chain", c }, { "type", c == 0 ? "amp" : c == 1 ? "chorus" : c == 2 ? "comp" : "room" } }));
            send (order ("fx.save", { { "chain", c }, { "name", "Race " + juce::String (c + 1) } }));
        }
        for (int s = 0; s < 3; ++s)
            send (order ("song.new", { { "name", "Race song " + juce::String (s + 1) }, { "program", 100 + s } }));
        for (const auto* kind : { "act", "venue", "monitors" })
            for (int k = 0; k < 2; ++k)
                send (order ("mix.save", { { "kind", kind }, { "name", juce::String ("Race ") + kind + " " + juce::String (k + 1) } }));

        const int numSongs = juce::jmax (1, api.state().getProperty ("songs", {}).size());

        // ---- the sound thread ----
        std::thread sound ([&]
        {
            std::vector<std::vector<float>> in ((size_t) sockets, std::vector<float> ((size_t) block, 0.0f)), out ((size_t) sockets, std::vector<float> ((size_t) block, 0.0f));
            std::vector<const float*> inP;
            std::vector<float*> outP;
            for (auto& v : in)  inP.push_back (v.data());
            for (auto& v : out) outP.push_back (v.data());
            double phase = 0.0;
            juce::int64 bad = notNumbers.load(), done = blocks.load();

            while (! stop.load (std::memory_order_relaxed))
            {
                // A played note on every socket, each at its own pitch, swelling and dying so gates and compressors work.
                const double swell = 0.15 + 0.15 * std::sin (phase * 0.001);
                for (int s = 0; s < sockets; ++s)
                    for (int i = 0; i < block; ++i)
                        in[(size_t) s][(size_t) i] = (float) (swell * std::sin ((phase + i) * (0.005 + 0.0021 * s)));
                phase += block;

                engine.processBlock (inP.data(), sockets, outP.data(), sockets, block);

                for (const auto& v : out)
                    for (const float x : v)
                        if (! std::isfinite (x))
                            ++bad;

                if ((++done & 63) == 0)
                {
                    blocks.store (done, std::memory_order_relaxed);
                    notNumbers.store (bad, std::memory_order_relaxed);
                    std::this_thread::yield();
                }
            }

            blocks.store (done);
            notNumbers.store (bad);
        });

        // ---- the feet: presses, quick double presses and holds on every switch, from a thread of their own ----
        std::thread feet ([&]
        {
            Dice d (4242);
            while (! stop.load (std::memory_order_relaxed))
            {
                if (feetRest.load (std::memory_order_relaxed))
                {
                    std::this_thread::sleep_for (std::chrono::milliseconds (2));
                    continue;
                }
                PedalEvent e;
                e.sw = d.upTo (numPedalSwitches - 1);       // never PAGE: it asks the window for a page turn
                e.kind = PedalEvent::Kind::down;
                pedal.onEvent (e);
                std::this_thread::sleep_for (std::chrono::microseconds (200 + d.upTo (3000)));
                if (d.chance (0.15))
                {
                    e.kind = PedalEvent::Kind::hold;
                    pedal.onEvent (e);
                }
                e.kind = PedalEvent::Kind::up;
                pedal.onEvent (e);
                feetMade.fetch_add (1, std::memory_order_relaxed);
                std::this_thread::sleep_for (std::chrono::microseconds (200 + d.upTo (5000)));
            }
        });

        // ---- the screens: this thread ----
        Dice d (1818 + round);
        const auto& types = fx::effectTypes();
        const auto& mixTypes = mixerFxChoices();
        static const char* chKeys[] { "fader", "mute", "pan", "trim", "on", "mon0", "mon1", "fx0", "fx1", "fx2", "fx3", "recLevel" };
        static const char* kinds[] { "act", "venue", "monitors" };

        // A setting an effect of this type really has, somewhere in its range.
        const auto settingOf = [&d] (const std::string& type, juce::String& id, double& value)
        {
            if (auto e = fx::makeEffect (type))
                if (const auto list = e->params(); ! list.empty())
                {
                    const auto& p = list[(size_t) d.upTo ((int) list.size())];
                    id = juce::String (p.id);
                    value = p.kind == fx::ParamInfo::Kind::continuous ? d.between (p.min, p.max) : std::round (d.between (p.min, p.max));
                    return true;
                }
            return false;
        };

        // The newest finished recording (with its file from before mastering, for the master player), and a raw file in it.
        const auto newestRecording = [&engine] (bool forMaster = true) -> juce::String
        {
            if (engine.mixer().recorder().isRecording())
                return {};
            juce::File best;
            for (const auto& f : Mixer::recordingFolder().findChildFiles (juce::File::findDirectories, false))
                if ((! forMaster || MasterPlayer::preMasterIn (f).existsAsFile()) && (best == juce::File() || f.getFileName() > best.getFileName()))
                    best = f;
            return best.getFileName();
        };
        const auto rawIn = [] (const juce::String& name) -> juce::String
        {
            // The soundcheck copy's lines name every raw file: "soundcheck: <file> = socket <n>".
            for (const auto& line : juce::StringArray::fromLines (Mixer::recordingFolder().getChildFile (name).getChildFile ("About this recording.txt").loadFileAsString()))
                if (line.trim().startsWith ("soundcheck:"))
                    return line.fromFirstOccurrenceOf (":", false, false).upToLastOccurrenceOf ("=", false, false).trim();
            return {};
        };

        for (int n = 0; n < orders; ++n)
        {
            const int c = d.upTo (numMixChannels), chain = d.upTo (4), slot = d.upTo (5);
            const auto* kind = kinds[d.upTo (3)];
            const auto saved = juce::String ("Race ") + kind + " " + juce::String (1 + d.upTo (2));
            const auto& setup = engine.mixer().setup();

            // Twice a round, the next song while a loop plays: a loop on the first switch, another song picked, then Now or Cancel.
            if (n == 40 || n == orders / 2 + 40)
            {
                const auto going = [&engine]
                {
                    for (const auto& t : engine.looper().snapshot().track)
                        if (t.state == TrackState::playing || t.state == TrackState::overdubbing)
                            return true;
                    return false;
                };
                // The feet stand still for it (a random foot would stop the loop), and on a slow machine it is tried again.
                feetRest.store (true);
                const int before = takenOf["song.waiting"];
                for (int attempt = 0; attempt < 5 && takenOf["song.waiting"] == before; ++attempt)
                {
                    send (order ("song.looper", { { "on", true } }));
                    for (int press = 0; press < 6 && ! going(); ++press)
                    {
                        send (order ("pedal", { { "sw", 0 }, { "down", true } }));
                        send (order ("pedal", { { "sw", 0 }, { "down", false } }));
                        for (int wait = 0; wait < 100 && ! going(); ++wait)
                            std::this_thread::sleep_for (std::chrono::milliseconds (20));
                    }
                    send (order ("song.load", { { "index", (book.currentIndex() + 1 + d.upTo (numSongs - 1)) % numSongs } }));
                    send (order ("song.waiting", { { "do", n == 40 ? "cancel" : "now" } }));
                }
                feetRest.store (false);
            }

            switch (d.upTo (52))
            {
                case 0:  if (d.chance (0.4)) send (order ("song.load", { { "index", d.upTo (numSongs) } })); break;
                case 1:  if (d.chance (0.4)) send (order ("song.program", { { "program", 100 + d.upTo (3) } })); break;
                case 2:  send (order ("song.waiting", { { "do", d.chance (0.5) ? "now" : "cancel" } })); break;
                case 3:  if (d.chance (0.3)) send (order ("song.again", {})); break;
                case 4:  send (order ("fx.preset", { { "chain", chain }, { "name", "Race " + juce::String (1 + d.upTo (4)) } })); break;
                case 5:  send (order ("fx.stack", { { "chain", chain }, { "name", "Race " + juce::String (1 + d.upTo (4)) } })); break;
                case 6:  send (order ("fx.add", { { "chain", chain }, { "type", juce::String (types[(size_t) d.upTo ((int) types.size())].id) }, { "at", d.upTo (4) } })); break;
                case 7:  send (order ("fx.remove", { { "chain", chain }, { "slot", slot } })); break;
                case 8:  send (order ("fx.move", { { "chain", chain }, { "slot", slot }, { "to", d.upTo (5) } })); break;
                case 9:  send (order ("fx.slotOn", { { "chain", chain }, { "slot", slot }, { "on", d.chance (0.5) } })); break;
                case 10: send (order ("fx.chainOn", { { "chain", chain }, { "on", d.chance (0.7) } })); break;
                case 11: send (order ("fx.bass", {})); break;
                case 12: send (order ("fx.bassSetup", { { "on", d.chance (0.85) }, { "chain", d.chance (0.5) ? -2 : d.upTo (4) }, { "blend", d.upTo (6) - 2 } })); break;
                case 13: send (order ("exp.move", { { "pos", d.upTo (101) } })); break;
                case 14: send (order ("mix.ch", { { "c", c }, { "key", "mute" }, { "value", d.chance (0.3) } })); break;
                case 15: send (order ("mix.ch", { { "c", c }, { "key", chKeys[d.upTo ((int) std::size (chKeys))] }, { "value", d.between (-40.0, 6.0) } })); break;
                case 16: send (order ("mix.ch", { { "c", c }, { "key", "socket" }, { "value", d.upTo (17) } })); break;
                case 17: send (order ("mix.ch", { { "c", c }, { "key", "compKey" }, { "value", d.upTo (numMixChannels + 1) } })); break;
                case 18: send (order ("mix.ch", { { "c", c }, { "key", "link" }, { "value", d.chance (0.5) } })); break;
                case 19: send (order ("mix.ch", { { "c", c }, { "key", "on" }, { "value", d.chance (0.8) } })); break;
                case 20: send (order ("mix.out", { { "o", d.upTo (numMixOutputs) }, { "key", d.chance (0.5) ? "level" : "mute" }, { "value", d.chance (0.5) ? juce::var (d.chance (0.2)) : juce::var (d.between (-20.0, 0.0)) } })); break;
                case 21: send (order ("mix.out", { { "o", d.upTo (numMixOutputs) }, { "key", d.chance (0.7) ? "socket" : "mono" }, { "value", d.chance (0.3) ? juce::var (d.chance (0.5)) : juce::var (d.upTo (6) - 1) } })); break;
                case 22: send (order ("mix.fx", { { "f", d.upTo (4) }, { "key", "type" }, { "value", juce::String (mixTypes[(size_t) d.upTo ((int) mixTypes.size())]) } })); break;
                case 23: send (order ("mix.fx", { { "f", d.upTo (4) }, { "key", d.chance (0.5) ? "ret" : "on" }, { "value", d.chance (0.5) ? juce::var (d.chance (0.7)) : juce::var (d.between (-30.0, 0.0)) } })); break;
                case 24:
                case 25:
                case 26:
                {
                    // A real setting of a real block: a channel's strip, an output's chain, a mixer effect or its EQ, the recording mix.
                    const int pick = d.upTo (5), i = d.upTo (pick == 0 ? numMixChannels : pick == 1 ? numMixOutputs : 4);
                    const auto& model = pick == 0 ? setup.channel[(size_t) i].strip : pick == 1 ? setup.output[(size_t) i].chain
                                      : pick == 2 ? setup.fx[(size_t) i].effect : pick == 3 ? setup.fx[(size_t) i].eq : setup.rec.chain;
                    if (model.slots.empty())
                        break;
                    const int k = d.upTo ((int) model.slots.size());
                    juce::String id; double value = 0.0;
                    if (d.chance (0.15))            { id = "on"; value = d.chance (0.7) ? 1.0 : 0.0; }
                    else if (! settingOf (model.slots[(size_t) k].type, id, value)) break;
                    send (order ("mix.param", { { "where", pick == 0 ? "ch" : pick == 1 ? "out" : pick == 2 ? "fx" : pick == 3 ? "fxeq" : "rec" }, { "i", i }, { "slot", k }, { "id", id }, { "value", value } }));
                    break;
                }
                case 27: send (order ("mix.preset", { { "kind", kind }, { "name", saved } })); break;
                case 28: send (order ("mix.save", { { "kind", kind }, { "name", saved } })); break;
                case 29: send (order ("mix.foh", { { "key", d.chance (0.6) ? "level" : "mute" }, { "value", d.chance (0.5) ? juce::var (d.chance (0.3)) : juce::var (d.between (-20.0, 0.0)) } })); break;
                case 30: send (order ("mix.direct", { { "c", c }, { "socket", d.upTo (9) } })); break;
                case 31: send (order ("mix.muteIn", { { "on", d.chance (0.3) } })); break;
                case 32: if (d.chance (0.2)) send (order ("mix.on", { { "on", d.chance (0.7) } })); break;
                case 33: send (order ("mix.rta", { { "where", d.chance (0.3) ? "off" : d.chance (0.5) ? "ch" : "out" }, { "i", d.upTo (4) }, { "before", d.chance (0.5) } })); break;
                case 34:
                {
                    // Rearrange: the channel's blocks in another order.
                    auto now = setup.channel[(size_t) c].order;
                    std::swap (now[(size_t) d.upTo (numStripBlocks)], now[(size_t) d.upTo (numStripBlocks)]);
                    juce::Array<juce::var> list;
                    for (const int place : now)
                        list.add (place);
                    send (order ("mix.order", { { "c", c }, { "order", list } }));
                    break;
                }
                case 35: send (order ("tuner.on", { { "on", d.chance (0.4) } })); break;
                case 36: send (order (d.chance (0.5) ? "rec.start" : "rec.stop", {})); break;
                case 37: if (d.chance (0.2)) send (order ("looper.clearAll", {})); break;
                case 38: send (order ("pedal", { { "sw", d.upTo (11) }, { "down", d.chance (0.5) } })); break;
                case 39:
                case 40:
                {
                    // A real setting of an effect that is in the chain now.
                    const auto& model = engine.effects().chain (chain).model();
                    if (model.slots.empty())
                        break;
                    const int k = d.upTo ((int) model.slots.size());
                    juce::String id; double value = 0.0;
                    if (settingOf (model.slots[(size_t) k].type, id, value))
                        send (order ("fx.param", { { "chain", chain }, { "slot", k }, { "id", id }, { "value", value } }));
                    break;
                }
                case 41: send (order ("break.level", { { "value", d.between (-30.0, 0.0) } })); break;
                case 42: if (d.chance (0.2)) send (order ("fx.enabled", { { "on", d.chance (0.8) } })); break;

                // The orders of 21 to 28 Dec 2026: the stomp's page, Hear, the phone feed and the effect slots' names and colours.
                case 43:
                {
                    const int k = d.upTo (3);
                    send (order ("rec.set", { { "key", k == 0 ? "hear" : k == 1 ? "phone" : "level" }, { "value", k == 2 ? juce::var (d.between (-20.0, 6.0)) : juce::var (d.chance (0.5)) } }));
                    break;
                }
                case 44:
                {
                    const auto& knob = StompSound::params()[(size_t) d.upTo ((int) StompSound::params().size())];
                    send (order ("stomp.set", { { "key", juce::String (knob.id) }, { "value", d.between ((double) knob.min, (double) knob.max) } }));
                    break;
                }
                case 45: send (order ("stomp.voice", { { "voice", d.upTo (KickPad::numVoices) } })); break;
                case 46: send (order ("stomp.hit", { { "strength", 1 + d.upTo (127) } })); break;
                case 47:
                    if (d.chance (0.3))      send (order ("mix.ch", { { "c", c }, { "key", "eq" }, { "value", juce::String (eqKindWords[d.upTo (numEqKinds)]) } }));   // the kind of EQ in a channel's EQ place (28 Dec 2026)
                    else if (d.chance (0.5)) send (order ("mix.name", { { "f", d.upTo (numMixFx) }, { "name", d.chance (0.3) ? juce::String() : "Slot " + juce::String (d.upTo (9)) } }));
                    else                send (order ("mix.fx", { { "f", d.upTo (numMixFx) }, { "key", "colour" }, { "value", d.chance (0.3) ? juce::String() : juce::String (channelColourWords[d.upTo (numChannelColours)]) } }));
                    break;
                // The orders of the newest work (bug check, 28 Dec 2026): the master player, which the sound thread reads while its
                // own thread fills the queue and the screens jump, loop and write masters; the master chain's order and its page
                // watching; Tune vocal, whose worker thread and solo player run beside the sound thread.
                case 49:
                {
                    const auto open = engine.masterPlayer().isOpen();
                    const int k = d.upTo (10);
                    if (! open)
                    {
                        if (const auto name = newestRecording(); name.isNotEmpty())
                        {
                            if (d.chance (0.5)) send (order ("rec.stop", {}));
                            send (order ("master.open", { { "name", name } }));
                        }
                    }
                    else if (k == 0) send (order ("master.play", {}));
                    else if (k == 1) send (order ("master.pause", {}));
                    else if (k == 2) send (order ("master.seek", { { "t", d.between (-1.0, 5.0) } }));
                    else if (k == 3) send (order ("master.section", { { "a", d.between (0.0, 2.0) }, { "b", d.between (0.0, 4.0) } }));
                    else if (k == 4) send (order ("master.loop", { { "on", d.chance (0.5) } }));
                    else if (k == 5) send (order ("master.rec", {}));
                    else if (k == 6) send (order ("master.stop", {}));
                    else if (k == 7) send (order (d.chance (0.5) ? "master.peaks" : "master.discard", {}));
                    else if (k == 8) send (order ("master.play", {}));
                    else             send (order (d.chance (0.2) ? "master.close" : "master.play", {}));
                    break;
                }
                case 50:
                {
                    if (d.chance (0.5)) { send (order ("rec.set", { { "key", "watch" } })); break; }
                    juce::Array<juce::var> list;
                    std::vector<int> o;
                    for (int b = 0; b < numRecBlocks; ++b)
                        o.push_back (b);
                    for (int b = numRecBlocks - 1; b > 0; --b)
                        std::swap (o[(size_t) b], o[(size_t) d.upTo (b + 1)]);
                    for (const int b : o)
                        list.add (b);
                    send (order ("rec.set", { { "key", "order" }, { "value", d.chance (0.3) ? juce::var ("standard") : juce::var (list) } }));
                    break;
                }
                case 51:
                {
                    const auto name = newestRecording (false);
                    const int k = d.upTo (8);
                    if (name.isEmpty()) break;
                    if (k == 0 || ! engine.vocalTune().isOpen()) send (order ("tune.open", { { "name", name }, { "file", rawIn (name) } }));
                    else if (k == 1) send (order ("tune.play", { { "from", d.between (0.0, 2.0) } }));
                    else if (k == 2) send (order ("tune.stop", {}));
                    else if (k == 3) send (order ("tune.orig", { { "on", d.chance (0.5) } }));
                    else if (k == 4) send (order ("tune.loop", { { "from", d.between (0.0, 1.0) }, { "to", d.between (0.0, 3.0) } }));
                    else if (k == 5) send (order ("tune.level", { { "db", d.between (-20.0, 6.0) } }));
                    else if (k == 6) send (order (d.chance (0.5) ? "tune.keep" : "tune.back", {}));
                    else             send (order ("tune.close", {}));
                    break;
                }
                default: if (d.chance (0.5)) (void) api.state(); else (void) api.live(); break;
            }

            // What the window's timers do between orders.
            engine.tick();
            engine.mixer().tick();
            engine.effects().tick();
            book.tickWaiting();

            if ((n & 7) == 0)
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }

        send (order ("rec.stop", {}));
        stop.store (true);
        sound.join();
        feet.join();
        scrubbed = juce::jmax (0, scrubbed) + engine.scrubbedOutputs();
    }

    Mixer::recordingFolderOverride = juce::File();

    root.deleteRecursively();

    juce::StringArray never;
    for (const auto& [op, times] : takenOf)
        if (times == 0 && op != "mix.guardReset" && op != "rec.stop"     // those two are right to be refused when there is nothing to do
            && op != "master.discard" && op != "tune.keep" && op != "tune.back" && op != "tune.play")   // nor these, with no master or tuning made yet
            never.add (op);

    check (never.isEmpty(), "three threads at once: every kind of order it sends was taken by the rig at least once, so the check still tests what it means to (never taken: "
                              + (never.isEmpty() ? juce::String ("none") : never.joinIntoString (", ")) + ")");
    check (blocks.load() > 200 && feetMade.load() > 5 && taken > orders / 4,
           "three threads at once: the sound thread, random feet and random orders from the screens all ran together to the end (" + juce::String (blocks.load())
             + " blocks, " + juce::String (feetMade.load()) + " presses, " + juce::String (taken) + " orders taken and " + juce::String (refused) + " refused)");
    check (notNumbers.load() == 0 && scrubbed == 0,
           "three threads at once: every sample sent to an output was a number, and the engine's last guard never had to scrub one ("
             + juce::String (notNumbers.load()) + " bad samples, " + juce::String (scrubbed) + " blocks scrubbed; the last order was " + lastOrder.substring (0, 120) + ")");
}

}
