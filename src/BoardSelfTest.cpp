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

        // The controller's pins (firmware/shared/BoardPins.h, the numbers its program is built from). Twelve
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
                     && pn::canMeasure (pn::padSecondChoice) && pn::jobsOnBoard (pn::padSecondChoice) == 0
                     && ! pn::canMeasure (pn::switchTeensyPin (16)) && ! pn::canMeasure (pn::chipLatch),
                   "board pins: the kick pad has a pin of its own that can measure, and a second choice is kept spare");
            check (pn::everySwitchWiredOnce() && pn::switchTeensyPin (12) == 40 && pn::switchTeensyPin (17) == 39 && pn::switchTeensyPin (16) == 33
                     && pn::switchChipBit (0) == 4 && pn::switchChipBit (5) == 0 && pn::switchChipBit (8) == 8 && pn::switchChipBit (11) == 14
                     && pn::switchChipBit (12) == -1 && pn::switchesOnChip == 12
                     && pn::switchChipData == 18 && pn::switchChipClock == 19
                     && pn::screenData == 11 && pn::screenClock == 13,
                   "board pins: 12 footswitches on the chip (never its GPA7 or GPB7) and six on the Teensy make all 18; the chip and the screens are on the Teensy's fixed wires");
            {
                bool screensOnce = pn::everyScreenSelectedOnce();
                unsigned long all = pn::chipBitsForScreens ((1ul << pn::numChipScreens) - 1);
                int lit = 0;

                for (int bit = 0; bit < 24; ++bit)
                    lit += (all >> bit) & 1 ? 1 : 0;

                // QA (bits 0, 8, 16) and QE (bits 4, 12, 20) of every chip are left empty: the CS plugs sit in QB to QD and QF to QH.
                const unsigned long emptyOutputs = (1ul << 0) | (1ul << 4) | (1ul << 8) | (1ul << 12) | (1ul << 16) | (1ul << 20);

                check (screensOnce && lit == 18 && (all & emptyOutputs) == 0 && pn::chipBitsForScreens (1ul) == (1ul << 1)
                         && pn::chipBitsForScreens (1ul << 17) == (1ul << 17) && pn::chipBitsForScreens (1ul << 12) == (1ul << 18),
                       "board pins: each of the 18 screens has its own output of the 74HC595 chips, never a QA or QE (screen 1 = the first chip's QB, 18 PAGE = the third's QB)");
            }
            check (pn::knobs[0].a == 2 && pn::knobs[0].push == 0 && pn::knobs[4].a == 3 && pn::knobs[4].b == 29 && pn::knobs[5].a == 14
                     && pn::knobPlug (3) == 4 && pn::knobPlug (4) == 6 && pn::knobPlug (5) == 5     // VENUE on P6, ADJUST on P5 (28 Dec 2026, Tom's wiring)
                     && pn::jobsOnBoard (7) == 1 && pn::jobsOnBoard (17) == 1 && pn::jobsOnBoard (27) == 1,
                   "board pins: the knobs sit beside their plugs, and pins 7, 17 and 27 (no socket contact) are kept from every other job");
            check (spare.joinIntoString (" ") == "21" && pn::freeOnBoard() == 1 && pn::screenSense == 38 && pn::powerSense == 20 && pn::batterySense == 23,
                   "board pins: the sense wire is on pin 38, the power sense wire on pin 20, the battery wire on pin 23 and one pin is spare (" + spare.joinIntoString (", ") + "); change the pin map in docs/bench-test.md when this changes");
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
                event (K::up, 1);
                event (K::push, 1);         // the push is that monitor's mute: put it back
                event (K::down, 1);
                const auto mutedLine = event (K::hold, 1);
                event (K::up, 1);
                const bool muted = mixer.inputsMuted() && mutedLine.contains ("muted");
                event (K::down, 1);
                event (K::hold, 1);
                event (K::up, 1);
                check (notOff && notByPush && muted && ! mixer.inputsMuted(),
                       "board knob: ENC 2 held mutes the inputs for a break and held again brings them back; a turn or a push of it never does, and with the mixer off nothing is muted");
                mixer.setOn (wasOn);
            }

            // ENC 6 turns what is picked on the board's screen; its push alone swaps fine and coarse.
            event (K::turn, 5, 3);
            event (K::turn, 5, -1);
            push (5);
            check (adjust == std::vector<std::pair<int, bool>> { { 3, false }, { -1, false }, { 0, true } },
                   "board knob: ENC 6 sends its clicks and its push to the board's screen");

            // ENC 1 to 3 are level knobs (Tom, 6 Dec 2026): a click is 1 dB and a push mutes, a second push brings it back. ENC 1 is the
            // FOH fader and its mute (Tom, 10 Dec 2026; until then the main output), ENC 2 and 3 the two monitors. Each moves its own and no other.
            {
                auto& mixer = engine.mixer();
                const bool wasOn = mixer.isOn();
                const auto before = mixer.setup();
                const auto levelOf = [&mixer] (int o) { return o == 0 ? mixer.fohDb() : mixer.setup().output[(size_t) o].levelDb; };
                const auto mutedOf = [&mixer] (int o) { return o == 0 ? mixer.fohMuted() : mixer.setup().output[(size_t) o].mute; };
                mixer.setOn (false);
                const auto offLine = event (K::turn, 0, 3);
                const auto offPush = push (2);
                const auto offFoh = push (0);
                const bool offTouchesNothing = offLine.contains ("mixer") && offPush.contains ("mixer") && offFoh.contains ("mixer")
                                               && mixer.fohDb() == before.fohDb && ! mixer.fohMuted() && ! mixer.setup().output[2].mute;
                mixer.setOn (true);

                bool each = true;
                for (int o = 0; o < 3; ++o)
                {
                    if (o == 0)
                    {
                        mixer.setFoh (-10.0f);
                        mixer.setFohMute (false);
                    }
                    else
                    {
                        auto out = mixer.setup().output[(size_t) o];
                        out.levelDb = -10.0f;
                        out.mute = false;
                        mixer.setOutput (o, out);
                    }

                    const auto others = mixer.setup();
                    const auto up = event (K::turn, o, 3);
                    const bool went = levelOf (o) == -7.0f && up.contains ("-7 dB") && up.startsWith (o == 0 ? "FOH" : "Mon");
                    event (K::turn, o, -5);
                    const bool back = levelOf (o) == -12.0f;
                    const auto muted = push (o);
                    const bool isMuted = mutedOf (o) && muted.contains ("MUTED");
                    const auto turnedMuted = event (K::turn, o, 1);
                    const bool staysMuted = mutedOf (o) && turnedMuted.contains ("MUTED");
                    push (o);
                    const bool live = ! mutedOf (o) && levelOf (o) == -11.0f;
                    bool alone = (o == 0 || mixer.fohDb() == others.fohDb) && (o == 0 || ! mixer.fohMuted());
                    for (int other = 0; other < numMixOutputs; ++other)
                        if (other != o || o == 0)       // (ENC 1 moves no output's own level or mute at all, the main output's neither)
                            alone = alone && mixer.setup().output[(size_t) other].levelDb == others.output[(size_t) other].levelDb
                                          && mixer.setup().output[(size_t) other].mute == others.output[(size_t) other].mute;
                    each = each && went && back && isMuted && staysMuted && live && alone;
                }
                check (each && offTouchesNothing,
                       "board knob: ENC 1 turns the FOH fader and ENC 2 and 3 the two monitors 1 dB a click, and a push mutes and unmutes; each moves its own only (ENC 1 never the main output's own level or mute), a turn never unmutes, and with the mixer off nothing moves");

                // The ends: never above +10 dB however far it is spun, off below -60 dB, and the first click up from off starts at -60.
                event (K::turn, 0, 200);
                const bool top = mixer.fohDb() == BoardKnobs::levelTopDb;
                event (K::turn, 0, -200);
                const bool off = mixer.fohDb() == mixOffDb;
                const auto first = event (K::turn, 0, 1);
                check (top && off && mixer.fohDb() == BoardKnobs::levelFloorDb && first.contains ("-60 dB"),
                       "board knob: a level knob stops at +10 dB, reads off below -60 dB, and its first click up from off is -60 dB");

                mixer.setFoh (before.fohDb);
                mixer.setFohMute (false);
                for (int o = 0; o < 3; ++o)
                    mixer.setOutput (o, before.output[(size_t) o]);

                // The MON knob on the in-ears (Tom, 11 Dec 2026): a monitor set to Knob: IEM has its knob turn and mute its in-ears output
                // while that one is on a socket, and nothing else; not set, or with the in-ears on no socket, the knob turns the wedge as before.
                {
                    const auto keep = mixer.setup();
                    auto ears = keep.output[(size_t) firstEarsOutput];
                    ears.firstReturn = 8;   ears.pair = true;   ears.levelDb = -10.0f;  ears.mute = false;
                    mixer.setOutput (firstEarsOutput, ears);
                    auto mon = keep.output[1];
                    mon.levelDb = -20.0f;   mon.mute = false;   mon.knobEars = false;
                    mixer.setOutput (1, mon);
                    const auto wedge = event (K::turn, 1, 2);
                    const bool toWedge = mixer.knobOutput (1) == 1 && mixer.setup().output[1].levelDb == -18.0f
                                      && mixer.setup().output[(size_t) firstEarsOutput].levelDb == -10.0f && wedge.startsWith ("Mon 1");
                    mon = mixer.setup().output[1];
                    mon.knobEars = true;
                    mixer.setOutput (1, mon);
                    const auto heard = mixer.setup();
                    const auto turned = event (K::turn, 1, 3);
                    const bool toEars = mixer.knobOutput (1) == firstEarsOutput && mixer.setup().output[(size_t) firstEarsOutput].levelDb == -7.0f
                                     && mixer.setup().output[1].levelDb == -18.0f && turned.startsWith ("IEM 1 -7 dB");
                    const auto muted = push (1);
                    const bool earsMuted = mixer.setup().output[(size_t) firstEarsOutput].mute && ! mixer.setup().output[1].mute && muted == "IEM 1 MUTED";
                    push (1);
                    bool othersAlone = ! mixer.setup().output[(size_t) firstEarsOutput].mute;
                    for (int other = 0; other < numMixOutputs; ++other)
                        if (other != firstEarsOutput)
                            othersAlone = othersAlone && mixer.setup().output[(size_t) other].levelDb == heard.output[(size_t) other].levelDb
                                                      && mixer.setup().output[(size_t) other].mute == heard.output[(size_t) other].mute;
                    // In-ears on no socket: the knob is back on the wedge, setting or not.
                    ears = mixer.setup().output[(size_t) firstEarsOutput];
                    ears.firstReturn = -1;
                    mixer.setOutput (firstEarsOutput, ears);
                    event (K::turn, 1, -1);
                    const bool backToWedge = mixer.knobOutput (1) == 1 && mixer.setup().output[1].levelDb == -19.0f;
                    // Saved with the monitors set-up as knob=ears; a set-up saved before has no knob line and leaves the knob on the wedge.
                    const auto text = mixer.monitorsText();
                    const bool written = text.contains ("knob=ears") && text.contains ("knob=wedge");
                    mixer.setAll (keep);
                    check (toWedge && toEars && earsMuted && othersAlone && backToWedge && written,
                           "board knob: a monitor set to Knob IEM has its MON knob turn and mute its in-ears output and nothing else while the in-ears are on a socket, not set or with them on no socket the knob turns the wedge, and the choice is written with the monitors set-up");
                }

                // ENC 3 held starts a recording and held again stops it; its push never does.
                const auto recRoot = root.getChildFile ("Recordings");
                const auto keptOverride = Mixer::recordingFolderOverride;
                Mixer::recordingFolderOverride = recRoot;
                push (2);
                push (2);
                const bool notByPush = ! mixer.recorder().isRecording();
                event (K::down, 2);
                const auto started = event (K::hold, 2);
                event (K::up, 2);
                const bool recording = mixer.recorder().isRecording() && started.contains ("RECORDING");
                event (K::down, 2);
                const auto stopped = event (K::hold, 2);
                event (K::up, 2);
                check (notByPush && recording && ! mixer.recorder().isRecording() && stopped.contains ("stopped"),
                       "board knob: ENC 3 held starts a recording and held again stops it; a push of it never records");
                Mixer::recordingFolderOverride = keptOverride;
                mixer.setOn (wasOn);
            }

            // ENC 4 is the song knob: a turn only browses, a push loads the song shown, a push with nothing shown loads nothing,
            // browsing is forgotten after five seconds, and a hold sets the loaded song's sounds afresh and loads no other song.
            {
                const auto noBook = event (K::turn, 3, 1);
                SongBook book (engine, songDir, presetDir);
                knobs.setSongs (&book);
                const bool enough = book.numEntries() >= 3;
                book.load (0, "the self-test");
                const auto shown = event (K::turn, 3, 2);
                const bool onlyBrowsed = book.currentIndex() == 0 && shown.contains (book.entry (2).shown()) && shown.contains ("push to load");
                const auto loaded = push (3);
                const bool didLoad = book.currentIndex() == 2 && loaded.contains ("loaded");
                const auto nothing = push (3);
                const bool noSecond = book.currentIndex() == 2 && nothing.contains ("Turn");
                event (K::turn, 3, -1);
                now += BoardKnobs::songBrowseMs + 100.0;
                push (3);
                const bool forgot = book.currentIndex() == 2;
                event (K::turn, 3, -500);
                const auto atStart = push (3);
                const bool clamped = book.currentIndex() == 0;
                juce::ignoreUnused (atStart);
                event (K::down, 3);
                const auto again = event (K::hold, 3);
                event (K::up, 3);
                // A harmony switch held: the turn is the harmony's key, and the song list stays where it was (Tom, 17 Dec 2026).
                auto& fxr = engine.effects();
                const auto fxBefore = fxr.chain (0).model();
                fx::ChainModel hm;
                hm.slots.push_back ({ "harmony", true, { { "key", 2.0f } }, {} });
                fxr.chain (0).setModel (hm);
                const bool fxWasOn = fxr.isEnabled();
                fxr.setEnabled (true);
                fxr.setPedalAssign (0, { 10, 0, 8 });
                fxr.takePedalNow (10, true, 0.0);
                const auto keyed = event (K::turn, 3, 1);
                fxr.takePedalNow (10, false, 0.0);
                const bool keyTurn = keyed.contains ("Harmony key") && (int) std::lround (fxr.chain (0).model().slots[0].param ("key", -1.0f)) == 3
                                  && book.currentIndex() == 0;
                fxr.setPedalAssign (0, { -1, 0, 0 });
                fxr.chain (0).setModel (fxBefore);
                fxr.setEnabled (fxWasOn);
                check (keyTurn, "board knob: ENC 4 turned while a harmony switch is held changes the harmony's key and browses no song");

                check (noBook.contains ("no songs") && enough && onlyBrowsed && didLoad && noSecond && forgot && clamped
                       && book.currentIndex() == 0 && again.contains ("afresh"),
                       "board knob: ENC 4 browses the songs without loading, a push loads the one shown, a push with nothing shown or after five seconds loads nothing, the list stops at its ends, and a hold sets the loaded song's sounds afresh");

                // The songbook in charge (Tom, 19 Dec 2026): the knob walks its open list and a push opens the song there.
                {
                    const auto bookDir = root.getChildFile ("Knob songbook");
                    ChordBook chords (bookDir.getChildFile ("Songbook"), bookDir.getChildFile ("songbook.txt"));
                    juce::StringArray opened;
                    chords.onPick = [&opened] (const Chart& ch, const juce::String& why) { opened.add (ch.title + "/" + why); };
                    Chart one, two, three;
                    one.title = "Apple Tree";   one.body = "[G]one";
                    two.title = "Boots";        two.body = "[A]two";
                    three.title = "Count";      three.body = "[C]three";
                    chords.save (one);
                    chords.save (two);
                    chords.save (three);
                    chords.pick (one.id, "the self-test");
                    opened.clear();
                    bool inCharge = false;
                    knobs.setBook (&chords, [&inCharge] { return inCharge; });
                    const auto rigList = event (K::turn, 3, 1);
                    push (3);
                    inCharge = true;
                    const int rigAt = book.currentIndex();
                    const auto walked = event (K::turn, 3, 2);
                    const bool onlyShown = chords.current() == one.id && walked.contains ("Count") && walked.contains ("push to open") && opened.isEmpty();
                    const auto opens = push (3);
                    const bool didOpen = chords.current() == three.id && opened.size() == 1 && opened[0] == "Count/the SONG knob" && opens.contains ("Count");
                    event (K::turn, 3, -1);
                    now += BoardKnobs::songBrowseMs + 100.0;
                    push (3);
                    const bool forgotIt = chords.current() == three.id && opened.size() == 1;
                    event (K::turn, 3, -500);
                    push (3);
                    const bool atTop = chords.current() == one.id;
                    check (! rigList.contains ("push to open") && onlyShown && didOpen && forgotIt && atTop && book.currentIndex() == rigAt,
                           "board knob: with the songbook in charge ENC 4 walks its open list, a push opens the song shown there, and the rig's own list is never stepped by the knob");
                    knobs.setBook (nullptr, {});
                }

                knobs.setSongs (nullptr);
            }

            adjust.clear();
            check (event (K::hold, 0).isEmpty() && event (K::hold, 5).isEmpty() && adjust.empty(),
                   "board knob: ENC 1 and ENC 6 have no hold of their own (held together they are the lock)");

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
