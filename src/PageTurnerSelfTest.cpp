#include "AudioEngine.h"
#include "PageTurner.h"
#include "Pedal.h"
#include "RemoteApi.h"
#include "SongBook.h"

#include <functional>
#include <vector>

// Checks for the page turner (3 Dec 2026, docs/page-turner.md), run by the automatic builds.
// The logic in firmware/shared/PageMessages.h is the very code the page turner's board runs, and
// until Tom's board arrives this is the only test it gets: how a message travels over Bluetooth
// MIDI and USB, which key each job presses and how long for. Then the app's side: what each of
// the four jobs sends, who changes the song, and that off sends nothing.

namespace gigrig
{

namespace
{
    namespace pm = gigrig::pagemsg;

    std::vector<pm::Message> read (const std::vector<uint8_t>& packet)
    {
        std::vector<pm::Message> got;
        pm::fromBluetooth (packet.data(), (int) packet.size(), [&got] (const pm::Message& m) { got.push_back (m); });
        return got;
    }

    bool same (const pm::Message& m, int status, int d1, int d2, int length)
    {
        return m.status == status && m.data1 == d1 && m.data2 == d2 && m.length == length;
    }

    juce::MidiMessage boardSays (int controller, int value)
    {
        return juce::MidiMessage::controllerEvent (pm::channel, controller, value);
    }

    bool isCC (const juce::MidiMessage& m, int channel, int number, int value)
    {
        return m.isController() && m.getChannel() == channel && m.getControllerNumber() == number && m.getControllerValue() == value;
    }
}

void runPageTurnerSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    PageTurner::memoryOnDisk = false;

    // ---- the board's own logic: messages over Bluetooth MIDI ----
    {
        bool roundTrip = true;

        for (const auto& m : { pm::makeMessage (0xBF, 102, 127), pm::makeMessage (0x90, 60, 100), pm::makeMessage (0xC0, 11), pm::makeMessage (0xE3, 1, 2) })
            for (uint32_t time : { 0u, 1u, 127u, 128u, 8191u, 8192u, 123456789u })
            {
                uint8_t packet[5] {};
                const int length = pm::toBluetooth (m, time, packet);
                const auto back = read (std::vector<uint8_t> (packet, packet + length));
                roundTrip = roundTrip && length == 2 + m.length && (packet[0] & 0xC0) == 0x80 && (packet[1] & 0x80) != 0
                                      && back.size() == 1 && same (back[0], m.status, m.data1, m.data2, m.length);
            }

        uint8_t none[5] {};
        check (roundTrip && pm::toBluetooth (pm::Message(), 5, none) == 0 && pm::makeMessage (0xF0, 1, 2).length == 0 && pm::makeMessage (0x40, 1, 2).length == 0,
               "page turner: a message made into a Bluetooth MIDI packet reads back as itself at any time stamp, and what is not a channel message makes no packet");

        // Three program-change style packets as apps really send them: several messages in one packet, a status
        // left out when it repeats, a clock tick in the middle.
        const auto several = read ({ 0x80, 0x81, 0xC0, 0x0A, 0x82, 0xB0, 0x00, 0x01, 0x83, 0xB0, 0x20, 0x02 });
        const auto running = read ({ 0x80, 0x81, 0x90, 0x3C, 0x64, 0x3E, 0x65, 0x82, 0x40, 0x00 });
        const auto ticked  = read ({ 0x80, 0x81, 0xB0, 0x07, 0x64, 0x82, 0xF8, 0x83, 0x0A, 0x40 });
        check (several.size() == 3 && same (several[0], 0xC0, 10, 0, 2) && same (several[1], 0xB0, 0, 1, 3) && same (several[2], 0xB0, 32, 2, 3)
                 && running.size() == 3 && same (running[0], 0x90, 60, 100, 3) && same (running[1], 0x90, 62, 101, 3) && same (running[2], 0x90, 64, 0, 3)
                 && ticked.size() == 2 && same (ticked[0], 0xB0, 7, 100, 3) && same (ticked[1], 0xB0, 10, 64, 3),
               "page turner: a Bluetooth MIDI packet with several messages, a repeated status left out and a clock tick in the middle is read in order");

        const bool safe = read ({}).empty() && read ({ 0x80 }).empty() && read ({ 0x80, 0x81 }).empty()
                       && read ({ 0x00, 0x81, 0xC0, 0x05 }).empty()                     // no header
                       && read ({ 0x80, 0x81, 0xB0, 0x07 }).empty()                     // cut short
                       && read ({ 0x80, 0x05, 0x06, 0x07 }).empty()                     // data with no status
                       && read ({ 0x80, 0x81, 0xF0, 0x7E, 0x01, 0x81, 0xF7 }).empty()   // a long system message
                       && read ({ 0x80, 0x81, 0xB0, 0x07, 0x90 }).empty()               // a status where data belongs
                       && read ({ 0x80, 0x81, 0xC0, 0x05, 0x82 }).size() == 1;          // a good message, then a time with nothing after it
        bool noCrash = true;
        juce::Random r (20261203);

        for (int n = 0; n < 4000; ++n)      // anything at all must be read without harm
        {
            std::vector<uint8_t> junk ((size_t) r.nextInt (24));
            for (auto& b : junk)
                b = (uint8_t) r.nextInt (256);

            for (const auto& m : read (junk))
                noCrash = noCrash && pm::lengthFor (m.status) == m.length && m.data1 < 128 && m.data2 < 128;
        }

        check (safe && noCrash, "page turner: a broken, cut short or made-up Bluetooth MIDI packet gives no message and no harm (4,000 packets of noise)");
    }

    // ---- the board's own logic: USB, its own messages, its keys ----
    {
        const auto cc = pm::fromUsb (pm::usbHeaderFor (0xBF), 0xBF, 113, 2);
        const auto pc = pm::fromUsb (pm::usbHeaderFor (0xC4), 0xC4, 9, 77);
        check (same (cc, 0xBF, 113, 2, 3) && same (pc, 0xC4, 9, 0, 2)
                 && pm::fromUsb (0x04, 0xF0, 1, 2).length == 0 && pm::fromUsb (0x0B, 0x90, 1, 2).length == 0 && pm::fromUsb (0x0F, 0xF8, 0, 0).length == 0,
               "page turner: a USB MIDI packet becomes its message, and one that is not a channel message (or whose two halves disagree) becomes none");

        bool own = true;
        for (int n = 0; n < 128; ++n)
            own = own && pm::isOwnMessage (0xBF, (uint8_t) n) == (n >= 110 && n <= 119) && ! pm::isOwnMessage (0xBE, (uint8_t) n) && ! pm::isOwnMessage (0x9F, (uint8_t) n);
        check (own, "page turner: only control changes 110 to 119 on channel 16 are the board's own; everything else is passed on to the tablet");

        const uint8_t k1 = pm::keyFor (pm::pageDown), k2 = pm::keyFor (pm::pageUp), k3 = pm::keyFor (pm::nextSong), k4 = pm::keyFor (pm::previousSong);
        check (k1 == 0x51 && k2 == 0x52 && k3 == 0x4F && k4 == 0x50 && pm::keyFor (0) == 0 && pm::keyFor (5) == 0,
               "page turner: the keyboard's four jobs are the four arrow keys (down, up, right, left) and nothing else presses a key");

        // Three keys asked for at once: each is pressed, held 30 ms, let go, and 30 ms pass before the next.
        pm::KeyQueue q;
        const uint32_t start = 0xFFFFFFF0u;         // the board's clock runs round to nought in the middle
        q.add (k1); q.add (k3); q.add (k1);
        std::vector<std::pair<int, int>> did;       // (milliseconds since start, key or 0 for let go)

        for (uint32_t t = 0; t < 400; ++t)
        {
            uint8_t key = 0;
            const auto what = q.step (start + t, key);
            if (what == pm::KeyQueue::press)        did.push_back ({ (int) t, key });
            else if (what == pm::KeyQueue::release) did.push_back ({ (int) t, 0 });
        }

        const std::vector<std::pair<int, int>> wanted { { 0, k1 }, { 30, 0 }, { 60, k3 }, { 90, 0 }, { 120, k1 }, { 150, 0 } };
        pm::KeyQueue full;
        int taken = 0;
        for (int i = 0; i < 40; ++i)
            taken += full.add (k2) ? 1 : 0;
        check (did == wanted && q.waiting() == 0 && taken == 16 && ! full.add (0) && ! pm::KeyQueue().add (0),
               "page turner: keys are pressed one at a time in the order asked, each held 30 ms with 30 ms before the next, across the clock running round; a full queue takes no more");

        check (pm::statusFor (pm::modeMidi, true, true, true) == (pm::statusLinked | pm::statusMidi | pm::statusMidiOpen)
                 && pm::statusFor (pm::modeKeyboard, true, true, true) == (pm::statusLinked | pm::statusKeyboard | pm::statusKeysOpen)
                 && pm::statusFor (pm::modeBoth, false, true, true) == (pm::statusMidi | pm::statusKeyboard)
                 && pm::modeOfStatus (pm::statusFor (pm::modeBoth, true, false, false)) == pm::modeBoth
                 && pm::modeOfStatus (pm::statusFor (pm::modeMidi, false, false, false)) == pm::modeMidi
                 && pm::isMode (1) && pm::isMode (3) && ! pm::isMode (0) && ! pm::isMode (4),
               "page turner: how the board stands (its mode, a tablet connected, who is listening) fits in one number and reads back");
    }

    // ---- the app: what each job sends ----
    {
        PageTurner turner;
        turner.setUseRealDevices (false);
        std::vector<juce::MidiMessage> out;
        std::vector<int> steps;
        turner.sendMidi = [&out] (const juce::MidiMessage& m) { out.push_back (m); };
        turner.onStepSong = [&steps] (int step, const juce::String&) { steps.push_back (step); };

        // Off (as a fresh install is): nothing is sent, no output is opened, and the song switches still change song.
        const auto offDown = turner.turn (pm::pageDown);
        turner.turn (pm::pageUp);
        turner.turn (pm::nextSong);
        turner.turn (pm::previousSong);
        turner.setBoardMode (pm::modeKeyboard);
        turner.forgetTablet();
        check (! turner.settings().on && out.empty() && ! turner.outputIsOpen() && ! turner.canSend() && steps == std::vector<int> { 1, -1 }
                 && offDown.contains ("off") && turner.messagesSent() == 0 && turner.statusLine() == "Off",
               "page turner: off by default; off sends nothing and opens no MIDI output, and next and previous song step the rig's own song list");

        auto s = turner.settings();
        s.on = true;
        turner.setSettings (s);
        steps.clear();

        // On, the rig's own board, nobody heard yet: pages go out (a control change, and the board's own key message).
        turner.turn (pm::pageDown);
        turner.turn (pm::pageUp);
        const bool pages = out.size() == 4 && isCC (out[0], 16, 102, 127) && isCC (out[1], 16, pm::ccKey, pm::pageDown)
                                           && isCC (out[2], 16, 103, 127) && isCC (out[3], 16, pm::ccKey, pm::pageUp);
        out.clear();

        // Songs on automatic: no tablet is known to be there, so the rig changes its own song and sends nothing.
        turner.turn (pm::nextSong);
        const bool alone = out.empty() && steps == std::vector<int> { 1 } && ! turner.songsGoToTablet() && ! turner.boardAnswering();

        // Something else's messages are never taken for the board's.
        turner.handleMidi ("RC-600", boardSays (pm::ccStatus, pm::statusLinked | pm::statusMidi));
        turner.handleMidi ("GigRig Pages", juce::MidiMessage::controllerEvent (1, pm::ccStatus, pm::statusLinked));
        const bool notFooled = ! turner.boardAnswering();

        // The board says a tablet is connected: songs now go to Songbook Pro, and the rig waits for its program change.
        turner.handleMidi ("GigRig Pages MIDI 1", boardSays (pm::ccStatus, pm::statusFor (pm::modeMidi, true, true, false)));
        turner.handleMidi ("GigRig Pages MIDI 1", boardSays (pm::ccProgram, pm::program));
        steps.clear();
        turner.turn (pm::nextSong);
        turner.turn (pm::previousSong);
        const bool toTablet = turner.boardAnswering() && turner.songsGoToTablet() && steps.empty() && turner.boardProgram() == pm::program
                           && out.size() == 4 && isCC (out[0], 16, 104, 127) && isCC (out[1], 16, pm::ccKey, pm::nextSong)
                                              && isCC (out[2], 16, 105, 127) && isCC (out[3], 16, pm::ccKey, pm::previousSong)
                           && turner.statusLine().contains ("tablet connected") && turner.statusLine().contains ("Songbook Pro listening");
        out.clear();

        // The tablet goes away: the rig changes its own song again.
        turner.handleMidi ("GigRig Pages", boardSays (pm::ccStatus, pm::statusFor (pm::modeMidi, false, false, false)));
        turner.turn (pm::nextSong);
        const bool goneAgain = out.empty() && steps == std::vector<int> { 1 } && turner.statusLine().contains ("waiting for the tablet");

        check (pages && alone && notFooled && toTablet && goneAgain,
               "page turner: on, pages go out as control changes 102 and 103 on channel 16 (and the board's key message); next and previous song go to Songbook Pro "
               "only while the board says a tablet is connected, and step the rig's own list otherwise; another device's messages are never taken for the board's");

        // The Songs setting: always Songbook Pro, or always the rig.
        steps.clear();
        s.songs = PageTurner::Songs::songbook;
        turner.setSettings (s);
        turner.turn (pm::previousSong);
        const bool forced = out.size() == 2 && steps.empty();
        out.clear();
        turner.handleMidi ("GigRig Pages", boardSays (pm::ccStatus, pm::statusFor (pm::modeMidi, true, true, false)));
        s.songs = PageTurner::Songs::rig;
        turner.setSettings (s);
        turner.turn (pm::previousSong);
        check (forced && out.empty() && steps == std::vector<int> { -1 },
               "page turner: songs set to Songbook Pro always go to the tablet, and set to the rig never do (even with a tablet connected)");
        s.songs = PageTurner::Songs::automatic;

        // The other kinds of message, and another MIDI output (which gets no board messages).
        s.kind = PageTurner::Kind::note;
        s.channel = 3;
        s.first = 60;
        s.output = "WIDI";
        turner.setSettings (s);
        turner.turn (pm::pageUp);
        turner.turn (pm::nextSong);         // another output cannot say whether a tablet is there: it is taken to be
        turner.setBoardMode (pm::modeKeyboard);
        turner.forgetTablet();
        const bool notes = out.size() == 4 && out[0].isNoteOn() && out[0].getChannel() == 3 && out[0].getNoteNumber() == 61 && out[1].isNoteOff() && out[1].getNoteNumber() == 61
                                            && out[2].isNoteOn() && out[2].getNoteNumber() == 62 && out[3].isNoteOff() && ! turner.usesOwnBoard();
        out.clear();
        s.kind = PageTurner::Kind::programChange;
        s.first = 120;
        turner.setSettings (s);
        turner.turn (pm::previousSong);
        check (notes && out.size() == 1 && out[0].isProgramChange() && out[0].getChannel() == 3 && out[0].getProgramChangeNumber() == 123,
               "page turner: a page can be a note (on, then off) or a program change instead, on any channel; another MIDI output gets those and none of the board's own messages");
        out.clear();

        // The board's mode and "forget the tablet".
        s = PageTurner::Settings();
        s.on = true;
        turner.setSettings (s);
        turner.setBoardMode (pm::modeBoth);
        turner.setBoardMode (0);
        turner.setBoardMode (9);
        turner.forgetTablet();
        check (out.size() == 2 && isCC (out[0], 16, pm::ccMode, pm::modeBoth) && isCC (out[1], 16, pm::ccForget, 127),
               "page turner: the app asks the board for a mode (only one of the three) and to forget its tablet");

        // Figures are kept in range, and the four control changes never land on the board's own numbers.
        s.channel = 40;
        s.first = 300;
        turner.setSettings (s);
        const bool high = turner.settings().channel == 16 && turner.settings().first == 106;
        s.channel = -2;
        s.first = -9;
        s.kind = PageTurner::Kind::note;
        turner.setSettings (s);
        const bool low = turner.settings().channel == 1 && turner.settings().first == 0;
        s.first = 500;
        turner.setSettings (s);
        check (high && low && turner.settings().first == 124 && PageTurner::describeMessages (PageTurner::Settings()).contains ("control changes 102 to 105 on channel 16"),
               "page turner: the channel stays 1 to 16 and the four numbers always fit (control changes stop at 109, below the board's own)");

        // Its memory file reads back, and a file from the future or with nonsense in it is survived.
        PageTurner::Settings kept;
        kept.on = true;
        kept.output = "WIDI Jack";
        kept.kind = PageTurner::Kind::programChange;
        kept.channel = 5;
        kept.first = 20;
        kept.songs = PageTurner::Songs::songbook;
        turner.setSettings (kept);
        const auto text = turner.stateText();
        turner.setSettings (PageTurner::Settings());
        turner.loadStateText (text);
        const bool back = turner.settings() == kept;
        turner.loadStateText ("# nothing\nmessage = smoke signal\nsongs = both\nchannel = banana\nnew thing = 4\non = 0\noutput =\n");
        const auto odd = turner.settings();
        check (back && ! odd.on && odd.output.isEmpty() && odd.kind == PageTurner::Kind::controlChange && odd.songs == PageTurner::Songs::automatic && odd.channel == 1
                 && text.contains ("on = 1") && text.contains ("output = WIDI Jack") && text.contains ("message = program change") && text.contains ("songs = songbook"),
               "page turner: its settings are written to its memory file and read back the same; words it does not know fall back to the usual");

        check (PageTurner::looksLikeBoard ("GigRig Pages") && PageTurner::looksLikeBoard ("2- GigRig Pages MIDI 1") && ! PageTurner::looksLikeBoard ("Gig Rig Controller")
                 && ! PageTurner::looksLikeBoard ("Teensy MIDI") && ! PageTurner::looksLikeBoard ("RC-600")
                 && PageTurner::isBoardMessage ("GigRig Pages", boardSays (pm::ccStatus, 1)) && ! PageTurner::isBoardMessage ("GigRig Pages", boardSays (102, 127))
                 && ! PageTurner::isBoardMessage ("Expression pedal", boardSays (pm::ccStatus, 1))
                 && ! PageTurner::isBoardMessage ("GigRig Pages", juce::MidiMessage::programChange (1, 4)),
               "page turner: the board is known by its name, never mistaken for the footswitch controller; what it says about itself is told from what it passes on from the tablet");
    }

    // ---- the remote page's orders ----
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test page turner");
        root.deleteRecursively();
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();

        {
            AudioEngine engine;
            engine.openSimulated (96000.0, 64, 16, 16);
            engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
            PedalInput pedal;
            SongBook book (engine, songDir, presetDir);
            RemoteApi api (engine, pedal, book);
            const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };
            const auto fine = [] (const juce::var& r) { return (bool) r.getProperty ("ok", false); };

            // A rig with no page turner (the other checks' pretend rigs) shows it as off and refuses its orders.
            const auto bare = api.state()["pages"];
            check (! (bool) bare["on"] && bare["kind"].toString() == "cc" && (int) bare["channel"] == 16 && (int) bare["first"] == 102 && bare["songs"].toString() == "automatic"
                     && bare.hasProperty ("outputs") && bare.hasProperty ("output") && bare.hasProperty ("messages")
                     && api.live()["pages"]["line"].toString() == "Off" && ! fine (cmd ("{\"op\":\"pages.turn\",\"action\":1}")),
                   "remote: the page turner is in the state and the live data, and reads as off on a rig without one");

            PageTurner turner;
            turner.setUseRealDevices (false);
            std::vector<juce::MidiMessage> out;
            int steps = 0;
            turner.sendMidi = [&out] (const juce::MidiMessage& m) { out.push_back (m); };
            turner.onStepSong = [&steps] (int step, const juce::String&) { steps += step; };
            api.setPageTurner (&turner);

            const bool set = fine (cmd ("{\"op\":\"pages.set\",\"key\":\"on\",\"value\":true}"))
                          && fine (cmd ("{\"op\":\"pages.set\",\"key\":\"kind\",\"value\":\"note\"}"))
                          && fine (cmd ("{\"op\":\"pages.set\",\"key\":\"channel\",\"value\":2}"))
                          && fine (cmd ("{\"op\":\"pages.set\",\"key\":\"first\",\"value\":36}"))
                          && fine (cmd ("{\"op\":\"pages.set\",\"key\":\"songs\",\"value\":\"songbook\"}"))
                          && ! fine (cmd ("{\"op\":\"pages.set\",\"key\":\"colour\",\"value\":1}"));
            const auto st = api.state()["pages"];
            const bool shown = (bool) st["on"] && st["kind"].toString() == "note" && (int) st["channel"] == 2 && (int) st["first"] == 36 && st["songs"].toString() == "songbook";

            const auto turned = cmd ("{\"op\":\"pages.turn\",\"action\":3}");
            const bool sent = fine (turned) && turned["note"].toString().contains ("sent to the tablet") && steps == 0
                           && out.size() == 3 && out[0].isNoteOn() && out[0].getNoteNumber() == 38 && out[0].getChannel() == 2 && isCC (out[2], 16, pm::ccKey, pm::nextSong)
                           && ! fine (cmd ("{\"op\":\"pages.turn\",\"action\":0}")) && ! fine (cmd ("{\"op\":\"pages.turn\",\"action\":5}"))
                           && api.live()["pages"]["last"].toString().contains ("Next song") && (bool) api.live()["pages"]["tablet"];
            out.clear();

            const bool board = fine (cmd ("{\"op\":\"pages.mode\",\"mode\":2}")) && ! fine (cmd ("{\"op\":\"pages.mode\",\"mode\":7}")) && fine (cmd ("{\"op\":\"pages.forget\"}"))
                            && out.size() == 2 && isCC (out[0], 16, pm::ccMode, pm::modeKeyboard) && isCC (out[1], 16, pm::ccForget, 127);
            out.clear();

            // Another output has no board to set; and a locked rig turns no page.
            cmd ("{\"op\":\"pages.set\",\"key\":\"output\",\"value\":\"WIDI\"}");
            const bool noBoard = ! fine (cmd ("{\"op\":\"pages.mode\",\"mode\":1}")) && ! fine (cmd ("{\"op\":\"pages.forget\"}")) && out.empty()
                              && api.state()["pages"]["output"].toString() == "WIDI";
            engine.rigLock().lock ("the self-test");
            const bool locked = ! fine (cmd ("{\"op\":\"pages.turn\",\"action\":1}")) && out.empty();
            engine.rigLock().unlock ("the self-test");
            cmd ("{\"op\":\"pages.set\",\"key\":\"on\",\"value\":false}");
            const auto off = cmd ("{\"op\":\"pages.turn\",\"action\":4}");

            check (set && shown && sent && board && noBoard && locked && fine (off) && out.empty() && steps == -1 && ! fine (cmd ("{\"op\":\"pages.dance\"}")),
                   "remote: the page switches the page turner on, sets its message, channel, number and who changes the song, turns a page, sets the board's mode and has it "
                   "forget its tablet; a locked rig turns no page, and switched off the song buttons step the rig's own list");

            api.setPageTurner (nullptr);
        }

        root.deleteRecursively();
    }
}

} // namespace gigrig
