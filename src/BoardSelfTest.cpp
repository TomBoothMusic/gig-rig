#include "AudioEngine.h"
#include "BoardInput.h"
#include "BoardKnobs.h"
#include "BoardPins.h"
#include "KickPad.h"
#include "LooperLayout.h"
#include "Pedal.h"
#include "PadMessages.h"
#include "RemoteApi.h"
#include "SongBook.h"

#include <algorithm>
#include <functional>
#include <vector>

// Checks for the board's own footswitches and knobs (the plywood test board, 2 Dec 2026), run by the
// automatic builds. The switch and knob logic in firmware/shared/BoardControls.h is the very code the
// controller runs, and until the test board is wired this is the only test it gets: so the contacts
// here bounce and chatter as real ones do. Then the app's side: which RC-600 switch each board switch
// stands in for, and what the knobs do (the venue knob, the Adjust knob, the carry lock).

namespace gigrig
{

namespace
{
    namespace bc = gigrig::board;

    juce::MidiMessage cc (int channel, int number, int value)
    {
        return juce::MidiMessage::controllerEvent (channel, number, value);
    }

    /** Runs a debouncer over readings one millisecond apart, starting at `start`. Returns its changes. */
    std::vector<int> debounce (bc::Debouncer& d, const std::vector<int>& readings, uint32_t start, std::vector<uint32_t>* when = nullptr)
    {
        std::vector<int> changes;

        for (size_t i = 0; i < readings.size(); ++i)
        {
            const auto at = (uint32_t) (start + (uint32_t) i);
            const auto c = d.read (readings[i] != 0, at);

            if (c != bc::Debouncer::nothing)
            {
                changes.push_back ((int) c);
                if (when != nullptr)
                    when->push_back (at);
            }
        }

        return changes;
    }

    /** The contact states (A and B, 1 = open) of one click, clockwise (+1) or anticlockwise, from rest to rest. */
    std::vector<int> oneClick (int direction)
    {
        // Clockwise as the controller counts it: 3 -> 1 -> 0 -> 2 -> 3 (A is the upper bit).
        return direction > 0 ? std::vector<int> { 1, 0, 2, 3 } : std::vector<int> { 2, 0, 1, 3 };
    }

    int turn (bc::Quadrature& q, const std::vector<int>& states)
    {
        int clicks = 0;

        for (auto s : states)
            clicks += q.read ((s & 2) != 0, (s & 1) != 0);

        return clicks;
    }
}

void runBoardSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    // ---- the messages, as both programs see them ----
    {
        bool all = true;

        for (int sw = 0; sw < bc::numSwitches; ++sw)
            for (bool down : { true, false })
            {
                const auto m = bc::switchMessage (sw, down);
                const auto e = bc::decode (bc::channel, m.number, m.value);
                all = all && e.kind == (down ? bc::Event::switchDown : bc::Event::switchUp) && e.index == sw;
            }

        for (int enc = 0; enc < bc::numEncoders; ++enc)
        {
            for (int clicks : { 1, -1, 5, -40, 63, -63 })
            {
                const auto m = bc::turnMessage (enc, clicks);
                const auto e = bc::decode (bc::channel, m.number, m.value);
                all = all && e.kind == bc::Event::turn && e.index == enc && e.clicks == clicks;
            }

            for (bool down : { true, false })
            {
                const auto m = bc::pushMessage (enc, down);
                const auto e = bc::decode (bc::channel, m.number, m.value);
                all = all && e.kind == (down ? bc::Event::pushDown : bc::Event::pushUp) && e.index == enc;
            }
        }

        check (all, "board: every footswitch, knob turn and knob push comes back as itself (18 switches, 6 knobs)");

        check (bc::turnMessage (0, 100).value == 127 && bc::turnMessage (0, -100).value == 1 && bc::clicksInOneMessage (100) == 63,
               "board: a fast turn of more clicks than one message carries is sent in pieces, never wrapped round");

        check (bc::decode (2, bc::firstSwitchCC, 127).kind == bc::Event::none
                 && bc::decode (bc::channel, bc::firstSwitchCC - 1, 127).kind == bc::Event::none
                 && bc::decode (bc::channel, bc::firstSwitchCC + bc::numSwitches, 127).kind == bc::Event::none
                 && bc::decode (bc::channel, bc::firstTurnCC + bc::numEncoders, 65).kind == bc::Event::none
                 && bc::decode (bc::channel, bc::firstPushCC + bc::numEncoders, 127).kind == bc::Event::none
                 && bc::decode (bc::channel, bc::firstTurnCC, bc::turnCentre).kind == bc::Event::none,
               "board: messages on another channel, beside the ranges, or a turn of no clicks mean nothing");

        // The ranges never touch each other or the kick pad's (channel 10), so one controller can say all of it.
        check (bc::firstSwitchCC + bc::numSwitches <= bc::firstTurnCC && bc::firstTurnCC + bc::numEncoders <= bc::firstPushCC
                 && bc::channel != padmsg::channel,
               "board: the switch, turn and push numbers do not overlap, and the kick pad keeps its own channel");

        // The controller's pins (firmware/shared/BoardPins.h, the numbers its program is built from). Sixteen
        // footswitches on one chip is what leaves the kick pad a pin: here that is held to on every build.
        {
            namespace pn = gigrig::pins;

            juce::StringArray spare, twice;

            for (int pin = 0; pin < pn::numTeensyPins; ++pin)
            {
                if (pn::jobsOnBoard (pin) == 0)  spare.add (juce::String (pin));
                if (pn::jobsOnBoard (pin) > 1)   twice.add (juce::String (pin));
            }

            check (pn::boardHasNoClash() && pn::benchHasNoClash() && twice.isEmpty(),
                   "board pins: no pin of the controller has two jobs, on the bench or on the board" + (twice.isEmpty() ? juce::String() : " (twice: " + twice.joinIntoString (", ") + ")"));
            check (pn::canMeasure (pn::pad) && pn::jobsOnBoard (pn::pad) == 1 && pn::jobsOnBench (pn::pad) == 1
                     && pn::quietSpare (pn::padSecondChoice) && ! pn::canMeasure (pn::switch17) && ! pn::canMeasure (pn::chipLatch),
                   "board pins: the kick pad has a pin of its own that can measure, and a quiet second choice is kept spare");
            check (pn::switchesOnChip + 2 == bc::numSwitches && pn::switchChipData == 18 && pn::switchChipClock == 19
                     && pn::screenData == 11 && pn::screenClock == 13,
                   "board pins: 16 footswitches on the chip and two on the Teensy make all 18; the chip and the screens are on the Teensy's fixed wires");
            check (spare.joinIntoString (" ") == "15 16 17 21 22 23 35 39 41" && pn::freeOnBoard() == 9 && pn::screenSense == 40 && pn::powerSense == 20,
                   "board pins: the sense wire is on pin 40, the power sense wire on pin 20 and nine pins are spare (" + spare.joinIntoString (", ") + "); change the pin map in docs/bench-test.md when this changes");
        }

        const juce::String name ("Gig Rig Controller");
        check (isBoardControlMessage (name, cc (1, 40, 127)) && isBoardControlMessage ("Teensy MIDI", cc (1, 75, 0))
                 && ! isBoardControlMessage ("RC-600", cc (1, 40, 127)) && ! isBoardControlMessage (name, cc (1, 20, 127))
                 && ! isBoardControlMessage (name, cc (padmsg::channel, padmsg::ccPeakHigh, 3))
                 && ! isBoardPadMessage (name, cc (1, 40, 127)) && isBoardPadMessage (name, cc (padmsg::channel, padmsg::ccPeakHigh, 3)),
               "board: its switch and knob messages are known by the controller's name, never from the RC-600, and kept apart from the pad's");
    }

    // ---- a footswitch's contact, as the controller reads it once a millisecond ----
    {
        bc::Debouncer d;
        std::vector<uint32_t> when;
        // Open, then closed with no bounce: reported on the second closed reading.
        const auto clean = debounce (d, { 0, 0, 0, 1, 1, 1, 1 }, 1000, &when);
        check (clean == std::vector<int> { 1 } && when[0] == 1004, "board switch: a clean press is sent on the second closed reading (1 to 2 ms after the contact closes)");

        // Let go with a few milliseconds of bounce: one release.
        std::vector<int> release (60, 0);
        for (int i : { 1, 3, 4, 7 })
            release[(size_t) i] = 1;
        check (debounce (d, release, 1100) == std::vector<int> { -1 }, "board switch: a release that bounces for 7 ms is one release");

        // Pressed with a burst of chatter, held, let go with chatter: exactly one press and one release.
        bc::Debouncer d2;
        std::vector<int> press (200, 1);
        for (int i : { 0, 1, 3, 6, 9, 12 })
            press[(size_t) i] = i % 2;
        for (int i = 150; i < 200; ++i)
            press[(size_t) i] = (i < 160 && i % 3 == 0) ? 1 : 0;
        check (debounce (d2, press, 5000) == std::vector<int> { 1, -1 }, "board switch: a press and a release that both chatter are one press and one release");

        // One stray reading (a spike from a screen wire) is never a press.
        bc::Debouncer d3;
        check (debounce (d3, { 0, 0, 1, 0, 0, 1, 0, 0, 0 }, 2000).empty(), "board switch: a single stray reading is never a press");

        // Two quick presses (a double-press for the looper), 120 ms apart, are both sent.
        bc::Debouncer d4;
        std::vector<int> twice (300, 0);
        for (int i = 10; i < 60; ++i)
            twice[(size_t) i] = 1;
        for (int i = 130; i < 180; ++i)
            twice[(size_t) i] = 1;
        check (debounce (d4, twice, 7000) == std::vector<int> { 1, -1, 1, -1 }, "board switch: a quick double-press is two presses");

        // The controller's millisecond clock wraps round after 49 days: nothing sticks.
        bc::Debouncer d5;
        std::vector<int> wrap (80, 0);
        for (int i = 10; i < 40; ++i)
            wrap[(size_t) i] = 1;
        check (debounce (d5, wrap, 0xFFFFFFFFu - 20u) == std::vector<int> { 1, -1 }, "board switch: still right when the controller's clock wraps round");
    }

    // ---- a knob's two contacts ----
    {
        bc::Quadrature q;
        int cw = 0, acw = 0;

        for (int i = 0; i < 24; ++i)
            cw += turn (q, oneClick (1));

        for (int i = 0; i < 10; ++i)
            acw += turn (q, oneClick (-1));

        check (cw == 24 && acw == -10, "board knob: a turn of 24 clicks one way is +24, 10 back is -10");

        // Each change of contact bounces: the contact flips back and forth twice before it settles.
        int bounced = 0;
        for (int i = 0; i < 5; ++i)
        {
            std::vector<int> states;
            int last = 3;

            for (auto s : oneClick (1))
            {
                states.insert (states.end(), { s, last, s, last, s });
                last = s;
            }

            bounced += turn (q, states);
        }

        check (bounced == 5, "board knob: contact bounce at every step still counts one click per click");

        // Turned a little way, then let back to the click it started on: nothing.
        check (turn (q, { 1, 0, 1, 3 }) == 0 && turn (q, { 2, 3 }) == 0, "board knob: a nudge that springs back to the same click is no click");

        // A reading missed (a jump of two states) loses that click at worst, and the next one counts.
        check (turn (q, { 1, 2, 3 }) == 1 && turn (q, { 2, 1, 3 }) == -1 && turn (q, oneClick (1)) == 1,
               "board knob: a reading missed in the middle of a click still counts it, the right way");
    }

    // ---- which RC-600 switch each board switch stands in for ----
    {
        std::vector<int> uses (numPedalSwitches, 0);
        int unmapped = 0;

        for (int sw = 0; sw < bc::numSwitches; ++sw)
        {
            const auto p = pedalSwitchForBoardSwitch (sw);
            if (p >= 0 && p < numPedalSwitches)
                ++uses[(size_t) p];
            else
                ++unmapped;
        }

        const bool once = std::all_of (uses.begin(), uses.end(), [] (int n) { return n == 1; });
        check (once && unmapped == 0 && numBoardSwitches == bc::numSwitches,
               "board: every one of the 18 pedal switches has exactly one board switch, and every board switch is one");

        bool back = true;
        for (int sw = 0; sw < numPedalSwitches; ++sw)
            back = back && pedalSwitchForBoardSwitch (boardSwitchForPedalSwitch (sw)) == sw;
        check (back && boardSwitchForPedalSwitch (tunerSwitch) == 7 && boardSwitchForPedalSwitch (tapSwitch) == 8
                 && pedalSwitchForBoardSwitch (13) == 13 && pedalSwitchForBoardSwitch (16) == 16 && pedalSwitchForBoardSwitch (17) == pageSwitch && pedalSwitchForBoardSwitch (18) == -1,
               "board: SW 8 is the tuner switch, SW 9 tap tempo, SW 14 to 17 FX B to E, SW 18 PAGE, and the table reads both ways");

        // The words saved in song files: the RC-600's as before, the board's own added, every one read back.
        bool words = true;
        for (int sw = 0; sw < numPedalSwitches; ++sw)
            words = words && pedalSwitchFromWords (pedalSwitchWords (sw)) == sw && pedalSwitchWords (sw).isNotEmpty();
        check (words && pedalSwitchWords (0) == "1" && pedalSwitchWords (8) == "9" && pedalSwitchWords (9) == "CTL3" && pedalSwitchWords (10) == "CTL4"
                 && pedalSwitchWords (tunerSwitch) == "TUNER" && pedalSwitchWords (tapSwitch) == "TAP" && pedalSwitchWords (13) == "FX B"
                 && pedalSwitchWords (pageSwitch) == "PAGE" && pedalSwitchFromWords ("page") == pageSwitch && pedalSwitchFromWords ("fx e") == 16 && pedalSwitchFromWords ("FXB") == 13 && pedalSwitchFromWords ("bass") == 9
                 && pedalSwitchFromWords ("FX A") == 10 && pedalSwitchFromWords ("10") == -1 && pedalSwitchFromWords ("") == -1,
               "board: switch words in song files read back (1 to 9, CTL3, CTL4, TUNER, TAP, FX B to FX E; BASS and FX A are CTL3 and CTL4)");

        // The RC-600 still presses only its own 11: CC 31 and on are no switch of its.
        check (pedalSwitchForCC (1, 30) == 10 && pedalSwitchForCC (1, 31) == -1 && pedalSwitchForCC (1, 36) == -1,
               "board: the RC-600's CC 20 to 30 are its 11 switches, and CC 31 on presses none of the board's own");

        // A combo on a board-only switch is written in the song file and read back the same.
        {
            LoopAssign a = decodeRcAssign (linkSourceForSwitch (1, 15), 2 * 11 + 1);     // FX D: track 3 play/stop
            LoopAssign back2;
            const auto w = layout::linkWords (a);
            check (a.source == LoopAssign::Source::pedal && a.sw == 15 && a.bank == -1 && w == "switch FX D / track 3 / play stop"
                     && layout::linkFromWords (w, back2) && back2.sw == 15 && back2.rcSource == linkSourceForSwitch (0, 15),
                   "board: a combo on FX D is saved as \"switch FX D / track 3 / play stop\" and read back");
        }

        bool tracks = true;
        for (int i = 0; i < 6; ++i)
            tracks = tracks && pedalSwitchForBoardSwitch (i) == i && pedalSwitchRole (i) == "track";

        check (tracks && pedalSwitchRole (pedalSwitchForBoardSwitch (9)) == "bank" && pedalSwitchRole (pedalSwitchForBoardSwitch (10)) == "undo / redo"
                 && pedalSwitchRole (pedalSwitchForBoardSwitch (11)) == "all start / stop"
                 && pedalSwitchName (pedalSwitchForBoardSwitch (6)) == "CTL3" && pedalSwitchName (pedalSwitchForBoardSwitch (12)) == "CTL4",
               "board: the front row is the six tracks, SW 10 bank, SW 11 undo, SW 12 all start/stop, SW 7 (bass) CTL3 and SW 13 (FX A) CTL4");

        check (boardSwitchName (0) == "SW 1 (track 1)" && boardSwitchName (16) == "SW 17 (FX E)" && boardSwitchName (17) == "SW 18 (PAGE)" && boardEncoderName (4) == "ENC 5 (PA/VENUE)"
                 && boardSwitchName (18).isEmpty() && boardEncoderName (6).isEmpty(),
               "board: switches and knobs are named as on the design doc's mock-up");
    }

    // ---- the app's door: board switches arrive as a foot on the RC-600's ----
    {
        BoardInput board;
        std::vector<std::pair<int, bool>> got;
        board.onPedalSwitch = [&got] (int sw, bool down) { got.push_back ({ sw, down }); };

        const juce::String name ("Gig Rig Controller");
        board.handleMidi (name, cc (1, bc::firstSwitchCC + 2, 127));       // SW 3 (track 3)
        board.handleMidi (name, cc (1, bc::firstSwitchCC + 2, 0));
        board.handleMidi (name, cc (1, bc::firstSwitchCC + 9, 127));       // SW 10 (bank)
        board.handleMidi (name, cc (1, bc::firstSwitchCC + 7, 127));       // SW 8 (tuner): the board's own switch 11
        board.handleMidi (name, cc (1, bc::firstSwitchCC + 15, 127));      // SW 16 (FX D): the board's own switch 15
        board.handleMidi ("RC-600", cc (1, bc::firstSwitchCC + 3, 127));   // the RC-600 never speaks for the board
        board.handleMidi (name, cc (padmsg::channel, padmsg::ccPeakHigh, 9));

        check (got == std::vector<std::pair<int, bool>> { { 2, true }, { 2, false }, { 6, true }, { tunerSwitch, true }, { 15, true } },
               "board: its switches reach the pedal at once, in order (the RC-600's numbers, and the board's own for SW 8 and FX D), and nothing else does");

        const auto report = board.reportText();
        check (report.contains ("SW 3 (track 3)") && report.contains ("SW 8 (tuner)") && report.contains ("4 of 18 footswitches seen")
                 && report.contains ("as the RC-600's Switch 3") && report.contains ("the board's own (SW 8 Tuner)"),
               "board: the report lists every switch, what it stands in for, and which have been seen");

        BoardInput quiet;
        check (quiet.reportText().contains ("Nothing heard"), "board: with no controller the report says so");
    }

    // ---- PAGE (SW 18, Tom's idea of 2 Dec 2026): a page turner, and held, FX D and FX E change song ----
    {
        using D = PageModifier::Does;
        const auto ev = [] (int sw, PedalEvent::Kind k, double t) { PedalEvent e; e.sw = sw; e.kind = k; e.seconds = t; return e; };
        constexpr auto down = PedalEvent::Kind::down, up = PedalEvent::Kind::up, hold = PedalEvent::Kind::hold;

        PageModifier p;
        check (p.event (ev (pageSwitch, down, 1.0)) == D::swallow && p.isHeld() && p.event (ev (pageSwitch, up, 1.2)) == D::pageDown && ! p.isHeld(),
               "page: a tap on PAGE is page down, and nothing else hears PAGE");
        check (p.event (ev (pageSwitch, down, 2.0)) == D::swallow && p.event (ev (pageSwitch, up, 2.0 + PageModifier::holdSeconds + 0.1)) == D::pageUp,
               "page: PAGE held alone and let go is page up");

        p.event (ev (pageSwitch, down, 3.0));
        const auto next = p.event (ev (nextSongSwitch, down, 3.3));
        const auto nextHold = p.event (ev (nextSongSwitch, hold, 5.3));
        const auto pageUpWhileFxHeld = p.event (ev (pageSwitch, up, 5.4));
        const auto nextUp = p.event (ev (nextSongSwitch, up, 5.5));
        check (next == D::nextSong && nextHold == D::swallow && pageUpWhileFxHeld == D::swallow && nextUp == D::swallow,
               "page: PAGE held + FX E is next song; FX E's hold and release stay away from its effect even after PAGE is let go, and PAGE turns no page");

        p.event (ev (pageSwitch, down, 6.0));
        check (p.event (ev (previousSongSwitch, down, 6.1)) == D::previousSong && p.event (ev (previousSongSwitch, up, 6.2)) == D::swallow
                 && p.event (ev (previousSongSwitch, down, 6.3)) == D::previousSong && p.event (ev (previousSongSwitch, up, 6.35)) == D::swallow
                 && p.event (ev (pageSwitch, up, 6.4)) == D::swallow,
               "page: PAGE held + FX D is previous song, again on a second press, and no page is turned");

        check (p.event (ev (nextSongSwitch, down, 7.0)) == D::pass && p.event (ev (nextSongSwitch, up, 7.1)) == D::pass
                 && p.event (ev (previousSongSwitch, down, 7.2)) == D::pass && p.event (ev (13, down, 7.3)) == D::pass && p.event (ev (2, down, 7.4)) == D::pass,
               "page: without PAGE, FX D, FX E and every other switch pass straight through");

        p.event (ev (pageSwitch, down, 8.0));
        check (p.event (ev (2, down, 8.1)) == D::pass && p.event (ev (14, down, 8.1)) == D::pass,
               "page: while PAGE is held, switches other than FX D and E still work (a loop can be played)");
        p.event (ev (pageSwitch, up, 8.2));

        const auto made = p.counts();
        check (made[0] == 2 && made[1] == 1 && made[2] == 2 && made[3] == 1, "page: what it did is counted for the report");
        check (pedalSwitchName (pageSwitch) == "PAGE" && pedalSwitchRole (pageSwitch).startsWith ("page"), "page: it is named PAGE");
    }

    // ---- a knob's push: a push, or a hold at one second ----
    {
        PushOrHold p;
        p.down (0.0);
        const bool early = ! p.poll (500.0);
        const bool push = p.up();
        p.down (2000.0);
        const bool held = p.poll (3000.0) && ! p.poll (3500.0);
        const bool afterHold = ! p.up();
        check (early && push && held && afterHold, "board knob: let go within a second is a push; held a second is one hold, and its release is not also a push");
    }

    // ---- what the knobs do: the venue knob, the Adjust knob and the carry lock ----
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test board knobs");
        root.deleteRecursively();
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();

        {
            AudioEngine engine;
            engine.openSimulated (96000.0, 64, 16, 16);
            engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
            BoardKnobs knobs (engine);
            std::vector<std::pair<int, bool>> adjust;
            knobs.onAdjust = [&adjust] (int clicks, bool push) { adjust.push_back ({ clicks, push }); };

            double now = 10000.0;
            const auto event = [&] (KnobEvent::Kind kind, int enc, int clicks = 0) { return knobs.knob ({ kind, enc, clicks }, now += 50.0); };
            const auto push = [&] (int enc)
            {
                event (KnobEvent::Kind::down, enc);
                event (KnobEvent::Kind::up, enc);
                return event (KnobEvent::Kind::push, enc);
            };
            using K = KnobEvent::Kind;

            // ENC 5 is the venue knob: a turn browses, a hold hands it to the break music and back.
            const auto browsed = event (K::turn, 4, 1);
            event (K::down, 4);
            const auto held = event (K::hold, 4);
            const bool onMusic = engine.venueKnob().onBreakMusic();
            event (K::up, 4);
            event (K::down, 4);
            event (K::hold, 4);
            event (K::up, 4);
            check (browsed.isNotEmpty() && onMusic && held.contains ("BREAK MUSIC") && ! engine.venueKnob().onBreakMusic(),
                   "board knob: ENC 5 is the venue knob (a turn browses, a hold hands it to the break music, a second hold hands it back)");

            // ENC 2 held is Mute inputs, for a set break; held again they are back. A turn or a short push of it does nothing,
            // and with the mixer off it mutes nothing.
            {
                auto& mixer = engine.mixer();
                const bool wasOn = mixer.isOn();
                mixer.setOn (false);
                event (K::down, 1);
                const auto offLine = event (K::hold, 1);
                event (K::up, 1);
                const bool notOff = ! mixer.inputsMuted() && offLine.contains ("mixer");
                mixer.setOn (true);
                event (K::turn, 1, 1);
                event (K::down, 1);
                event (K::up, 1);
                event (K::push, 1);
                const bool notByPush = ! mixer.inputsMuted();
                event (K::down, 1);
                const auto mutedLine = event (K::hold, 1);
                event (K::up, 1);
                const bool muted = mixer.inputsMuted() && mutedLine.contains ("muted");
                event (K::down, 1);
                event (K::hold, 1);
                event (K::up, 1);
                check (notOff && notByPush && muted && ! mixer.inputsMuted(),
                       "board knob: ENC 2 held mutes the inputs for a break and held again brings them back; a turn or a push of it does nothing, and with the mixer off nothing is muted");
                mixer.setOn (wasOn);
            }

            // ENC 6 turns what is picked on the board's screen; its push alone swaps fine and coarse.
            event (K::turn, 5, 3);
            event (K::turn, 5, -1);
            push (5);
            check (adjust == std::vector<std::pair<int, bool>> { { 3, false }, { -1, false }, { 0, true } },
                   "board knob: ENC 6 sends its clicks and its push to the board's screen");

            check (event (K::turn, 1, 2) == "no job yet" && push (3) == "no job yet" && adjust.size() == 3,
                   "board knob: a turn of ENC 2 and a push of ENC 4 have no job yet and touch nothing");

            // ENC 1 and ENC 6 pushed together for two seconds: locked, and neither release counts as a push.
            adjust.clear();
            event (K::down, 0);
            event (K::down, 5);
            engine.rigLock().tick (now += 2100.0);
            const bool locked = engine.rigLock().isLocked();
            event (K::up, 5);
            event (K::push, 5);
            event (K::up, 0);
            event (K::push, 0);
            check (locked && adjust.empty(), "board knob: ENC 1 and ENC 6 held together for two seconds lock the rig, and letting go is not a push");

            const auto refused = event (K::turn, 4, 1);
            event (K::turn, 5, 2);
            event (K::down, 4);
            event (K::hold, 4);
            event (K::up, 4);
            check (refused.contains ("locked") && adjust.empty() && ! engine.venueKnob().onBreakMusic(),
                   "board knob: locked, no knob turns, pushes or holds anything");

            const auto awayBefore = engine.rigLock().reportText();
            knobs.otherSwitch (now += 50.0);
            check (engine.rigLock().isLocked() && engine.rigLock().reportText() != awayBefore,
                   "board: locked, a switch with no RC-600 job is turned away too, and counted");

            // The same pair again unlocks.
            event (K::down, 0);
            event (K::down, 5);
            engine.rigLock().tick (now += 2100.0);
            event (K::up, 0);
            event (K::up, 5);
            check (! engine.rigLock().isLocked(), "board knob: the same two knobs held again unlock the rig");

            // Any other control touched while the pair is held spoils the count.
            event (K::down, 0);
            event (K::down, 5);
            knobs.otherSwitch (now += 50.0);
            engine.rigLock().tick (now += 2100.0);
            const bool spoiledBySwitch = ! engine.rigLock().isLocked();
            event (K::up, 0);
            event (K::up, 5);
            event (K::down, 0);
            event (K::down, 5);
            event (K::turn, 4, 1);
            engine.rigLock().tick (now += 2100.0);
            const bool spoiledByTurn = ! engine.rigLock().isLocked();
            event (K::up, 0);
            event (K::up, 5);
            check (spoiledBySwitch && spoiledByTurn, "board knob: a footswitch or another knob touched while the pair is held stops the lock");
        }

        root.deleteRecursively();
    }

    // ---- the board's screen follows the Adjust knob through the live data ----
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test board adjust");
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

            const auto first = api.live()["adj"];
            api.boardAdjust (3, false);
            api.boardAdjust (-1, false);
            api.boardAdjust (0, true);
            const auto then = api.live()["adj"];
            check ((int) first["t"] == 0 && (int) first["p"] == 0 && (int) then["t"] == 2 && (int) then["p"] == 1 && then["s"] == first["s"],
                   "board knob: the live data carries the Adjust knob's running clicks and pushes for the board's screen");

            api.boardKnob ("ENC 5 (PA/VENUE): Venue: Hall");
            const auto said = api.live()["adj"];
            check ((int) said["kn"] == 1 && said["kt"].toString() == "ENC 5 (PA/VENUE): Venue: Hall",
                   "board knob: what the other knobs did reaches the board's screen in words, with a count so each one shows");
        }

        root.deleteRecursively();
    }
}

} // namespace gigrig
