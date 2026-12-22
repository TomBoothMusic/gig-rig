#include "AudioEngine.h"
#include "BoardCheck.h"
#include "BoardPins.h"
#include "BoardInput.h"
#include "KickPad.h"
#include "PadMessages.h"
#include "Pedal.h"
#include "RemoteApi.h"
#include "SongBook.h"
#include "SwitchScreens.h"

#include <functional>
#include <vector>

// Checks for the board check (4 Dec 2026; part "bringup"): the guided test of the plywood test board. There is no
// board on a build machine, so the board here is pretend: the messages a controller would send are made by the
// very code the controller is built from (firmware/shared/BoardControls.h) and handed to the check with a clock
// that the test moves by hand. What is proven: every pass, fail and "what to check" follows from what arrived;
// off, the check holds, sends and opens nothing; and what it found survives a restart.

namespace gigrig
{

namespace
{
    namespace bc = gigrig::board;
    using Check = std::function<void (bool, const juce::String&)>;
    using State = BoardCheck::State;

    const juce::String controllerName = "Gig Rig Controller";

    juce::MidiMessage cc (int channel, int number, int value)
    {
        return juce::MidiMessage::controllerEvent (channel, number, value);
    }

    /** A pretend board on a pretend clock. */
    struct Bench
    {
        BoardCheck check;
        double time = 100000.0;
        int asked = 0, tilesShown = 0, givenBack = 0;
        bool found = true;
        std::array<tile::Tile, tile::maxScreens> tiles;

        Bench()
        {
            check.clock = [this] { return time; };
            check.sendToController = [this] (const juce::MidiMessage& m)
            {
                asked += m.isController() && m.getChannel() == bc::channel && m.getControllerNumber() == bc::ccCheckAsk ? 1 : 0;
            };
            check.showTiles = [this] (const std::array<tile::Tile, tile::maxScreens>& t) { tiles = t; ++tilesShown; };
            check.giveScreensBack = [this] { ++givenBack; };
            check.controllerFound = [this] { return found; };
        }

        void from (const juce::MidiMessage& m)              { check.handleMidi (controllerName, m); }

        /** The page asking, and time passing, in the steps the app's own timer takes. */
        void run (double ms, int stage, bool pageOpen = true)
        {
            for (double done = 0.0; done < ms; done += 50.0)
            {
                if (pageOpen)
                    check.keepOn (stage);

                check.tick();
                time += 50.0;
            }
        }

        void answer (const bc::Checkup& c)
        {
            bc::Message out[bc::numCheckMessages];
            const int n = c.messages (out);

            for (int i = 0; i < n; ++i)
                from (cc (bc::channel, out[i].number, out[i].value));
        }

        /** A board that answers every second for a while, as the controller does when asked. */
        void runAnswering (double ms, int stage, bc::Checkup c)
        {
            for (double done = 0.0; done < ms; done += 1000.0)
            {
                run (1000.0, stage);
                answer (c);
            }
        }

        void press (int sw, double heldMs = 120.0)
        {
            const auto down = bc::switchMessage (sw, true), up = bc::switchMessage (sw, false);
            from (cc (bc::channel, down.number, down.value));
            time += heldMs;
            from (cc (bc::channel, up.number, up.value));
            time += 200.0;
        }

        void turn (int enc, int clicks)
        {
            const auto m = bc::turnMessage (enc, clicks);
            from (cc (bc::channel, m.number, m.value));
        }

        void push (int enc)
        {
            const auto down = bc::pushMessage (enc, true), up = bc::pushMessage (enc, false);
            from (cc (bc::channel, down.number, down.value));
            time += 100.0;
            from (cc (bc::channel, up.number, up.value));
            time += 100.0;
        }

        void stomp (int height, int strength)
        {
            from (cc (padmsg::channel, padmsg::ccPeakHigh, padmsg::padHigh (height)));
            from (cc (padmsg::channel, padmsg::ccPeakLow, padmsg::padLow (height)));
            from (juce::MidiMessage::noteOn (padmsg::channel, padmsg::note, (juce::uint8) strength));
        }

        BoardCheck::Line line (const juce::String& id) const
        {
            for (const auto& l : check.lines())
                if (l.id == id)
                    return l;

            return {};
        }

        State state (const juce::String& id) const          { return line (id).state; }
    };

    bc::Checkup healthy()
    {
        bc::Checkup c;
        c.chipAnswering = true;
        c.padLowest = 0;
        c.padHighest = 6;
        return c;
    }
}

void runBoardCheckSelfTest (const Check& check);

void runBoardCheckSelfTest (const Check& check)
{
    // ---- what the two programs say to each other (the controller's own code) ----
    {
        bool roundTrip = true;

        for (int contact = 0; contact < bc::numContacts; ++contact)
            for (int reading : { 0, 1, 63, 64, 2047, 4095 })
            {
                bc::Checkup sent;
                sent.closed = (1u << contact) | (contact % 3 == 0 ? 1u << ((contact + 5) % bc::numContacts) : 0u);
                sent.chipAnswering = contact % 2 == 0;
                sent.chipDropped = contact % 4 == 1;
                sent.padLowest = reading / 2;
                sent.padHighest = reading;

                bc::Message out[bc::numCheckMessages];
                const int n = sent.messages (out);
                bc::CheckupReader reader;
                bc::Checkup got;
                int wholeAt = -1;

                for (int i = 0; i < n; ++i)
                {
                    roundTrip = roundTrip && out[i].value >= 0 && out[i].value <= 127 && bc::isCheckMessage (bc::channel, out[i].number)
                             && bc::decode (bc::channel, out[i].number, out[i].value).kind == bc::Event::none;

                    if (reader.take (bc::channel, out[i].number, out[i].value, got))
                        wholeAt = i;
                }

                roundTrip = roundTrip && n == bc::numCheckMessages && wholeAt == n - 1 && got.closed == sent.closed && got.chipAnswering == sent.chipAnswering
                         && got.chipDropped == sent.chipDropped && got.padLowest == sent.padLowest && got.padHighest == sent.padHighest
                         && got.program == bc::checkProgram && got.isClosed (contact);
            }

        check (roundTrip, "board check: the controller's answer (every contact, the switch chip, the pad's pin from 0 to 4095) arrives whole, "
                          "and none of its messages can be taken for a footswitch or a knob");

        // An answer with a piece missing is never half believed, and the next whole one still lands.
        bc::CheckupReader reader;
        bc::Checkup got;
        bc::Message out[bc::numCheckMessages];
        healthy().messages (out);
        bool early = false;

        for (int i = 0; i < bc::numCheckMessages; ++i)
            if (i != 3)
                early = reader.take (bc::channel, out[i].number, out[i].value, got) || early;

        bool late = false;

        for (int i = 0; i < bc::numCheckMessages; ++i)
            late = reader.take (bc::channel, out[i].number, out[i].value, got);

        check (! early && late && ! reader.take (bc::channel, bc::ccCheckAsk, 1, got) && ! reader.take (bc::channel + 1, bc::ccCheckEnd, 1, got)
                 && isBoardControlMessage (controllerName, cc (bc::channel, bc::ccCheckChip, 1)) && ! isBoardControlMessage ("RC-600", cc (bc::channel, bc::ccCheckChip, 1)),
               "board check: an answer with a piece missing is thrown away, the next whole one lands, and the answers are never a pedal to learn");
    }

    // ---- off: nothing is sent, shown, held or counted ----
    {
        Bench b;
        b.run (5000.0, BoardCheck::stageSwitches, false);
        b.press (0);
        b.turn (0, 5);
        b.stomp (2000, 90);
        b.answer (healthy());
        b.run (3000.0, BoardCheck::stageSwitches, false);
        const auto total = b.check.sum (-1);
        check (! b.check.isOn() && b.asked == 0 && b.tilesShown == 0 && b.givenBack == 0 && total.pass + total.fail + total.look == 0 && total.of == 50
                 && b.check.reportText().contains ("Not started") && b.check.stateText().isEmpty(),
               "board check: with its page shut it asks the controller nothing, shows nothing on the screens and counts nothing a gig sends (50 checks, none started)");
    }

    // ---- on: asks once a second, and lets go by itself when the page stops asking ----
    {
        Bench b;
        b.run (3000.0, BoardCheck::stageController);
        const int askedWhileOpen = b.asked;
        const bool wasOn = b.check.isOn() && b.tilesShown >= 50 && b.givenBack == 0;
        b.run (4000.0, BoardCheck::stageController, false);
        const int askedAtLapse = b.asked;
        b.run (5000.0, BoardCheck::stageController, false);
        check (askedWhileOpen == 3 && wasOn && ! b.check.isOn() && b.givenBack == 1 && askedAtLapse <= askedWhileOpen + 3 && b.asked == askedAtLapse,
               "board check: while its page is open it asks the controller once a second and lends the screens its tiles; "
               "three seconds after the page stops asking it hands the screens back, once, and asks no more");
    }

    // ---- the controller and the switch chip ----
    {
        Bench b;
        b.found = false;
        int listened = 0;
        b.check.onNotHeard = [&] { ++listened; };
        b.run (3500.0, BoardCheck::stageController);
        const bool none = b.state ("controller") == State::fail && b.line ("controller").text.contains ("No controller found") && b.state ("chip") == State::waiting && listened == 1;

        b.found = true;
        b.run (1000.0, BoardCheck::stageController);
        const bool silent = b.state ("controller") == State::fail && b.line ("controller").text.contains ("nothing comes back");

        // The bench program answers the screens' hello (program 2, three screens) and knows nothing of the check.
        tile::Status status;
        status.program = 2;
        status.screens = 3;
        uint8_t body[tile::maxMessage];
        b.from (juce::MidiMessage::createSysExMessage (body, tile::encodeStatus (status, body)));
        const bool bench = b.state ("controller") == State::fail && b.line ("controller").text.contains ("bench program")
                        && b.line ("controller").fix.contains ("GigRig-Controller-Board.hex") && b.line ("scr4").text.contains ("screens 1 to 3 only");

        auto c = healthy();
        c.chipAnswering = false;
        b.runAnswering (2000.0, BoardCheck::stageController, c);
        const bool noChip = b.state ("controller") == State::pass && b.state ("chip") == State::fail && b.line ("chip").fix.contains ("pin 18") && b.line ("chip").fix.contains ("pin 19")
                         && b.check.doNow().contains ("switch chip");

        c.chipAnswering = true;
        b.runAnswering (1000.0, BoardCheck::stageController, c);
        const bool chip = b.state ("chip") == State::pass && b.check.doNow().contains ("Both answer");

        c.chipDropped = true;
        b.runAnswering (1000.0, BoardCheck::stageController, c);
        const bool dropped = b.state ("chip") == State::look && b.line ("chip").text.contains ("dropped out 1 time");

        // The controller unplugged: three unanswered asks later it is a fail again.
        b.run (4000.0, BoardCheck::stageController);
        check (none && silent && bench && noChip && chip && dropped && b.state ("controller") == State::fail,
               "board check: no controller, a silent one, the bench program, a switch chip that does not answer, one that does and one that drops out "
               "are each told apart, with the pins to check; the MIDI inputs are listened to again once when nothing comes back");
    }

    // ---- the footswitches ----
    {
        Bench b;
        b.runAnswering (2000.0, BoardCheck::stageSwitches, healthy());
        const bool startsAtOne = b.check.target().index == 0 && b.check.doNow().contains ("SW 1");
        const bool yellow = b.tiles[0].background == tile::colours::yellow && b.tiles[0].flashCentis > 0 && b.tiles[1].background == tile::colours::dim;

        b.press (0);
        const bool first = b.state ("sw1") == State::pass && b.check.target().index == 1;

        // SW 2 is asked for and the press arrives as SW 5: SW 2 fails with both places named, SW 5 is not passed by it.
        b.press (4);
        const auto crossed = b.line ("sw2");
        const bool wrong = crossed.state == State::fail && crossed.text.contains ("SW 5") && crossed.fix.contains ("A5") && crossed.fix.contains ("A1")
                        && b.state ("sw5") == State::waiting && b.check.target().index == 1;
        b.press (1);
        const bool put = b.state ("sw2") == State::pass && b.check.target().index == 2;

        // A let-go with no press seen while it was asked for is not a pass.
        b.check.aim (BoardCheck::stageSwitches, 17);
        const auto up = bc::switchMessage (17, false);
        b.from (cc (bc::channel, up.number, up.value));
        const bool halfIsNothing = b.state ("sw18") == State::waiting && b.line ("sw18").fix.contains ("Teensy pin 39") && b.line ("sw17").fix.contains ("Teensy pin 33")
                                && b.line ("sw16").fix.contains ("Teensy pin 34") && b.line ("sw8").fix.contains ("B1") && b.line ("sw15").fix.contains ("Teensy pin 35") && b.line ("sw18").fix.contains ("Back left")
                                && b.line ("sw8").fix.contains ("P19") && b.line ("sw8").fix.contains ("its pin 2") && b.line ("sw18").fix.contains ("P21");

        // A contact that bounces after the let-go: it passes, with a note.
        b.check.aim (BoardCheck::stageSwitches, 2);
        const auto down3 = bc::switchMessage (2, true), up3 = bc::switchMessage (2, false);
        b.from (cc (bc::channel, down3.number, down3.value));
        b.time += 100.0;
        b.from (cc (bc::channel, up3.number, up3.value));
        b.time += 30.0;
        b.from (cc (bc::channel, down3.number, down3.value));
        b.time += 5.0;
        b.from (cc (bc::channel, up3.number, up3.value));
        const bool bounced = b.state ("sw3") == State::look && b.line ("sw3").text.contains ("bounces");

        // A contact that reads closed for eight seconds is stuck; a let-go clears it.
        auto c = healthy();
        c.closed = 1u << 9;
        b.runAnswering (10000.0, BoardCheck::stageSwitches, c);
        const bool stuck = b.state ("sw10") == State::fail && b.line ("sw10").text.contains ("all the time") && b.line ("sw10").fix.contains ("other pair of lugs");
        const auto up10 = bc::switchMessage (9, false);
        b.from (cc (bc::channel, up10.number, up10.value));
        b.runAnswering (2000.0, BoardCheck::stageSwitches, healthy());
        const bool cleared = b.state ("sw10") == State::waiting;

        // "I pressed it and nothing happened", three times on one plug while others work: the plug's ground.
        for (int sw : { 6, 7, 8 })
            b.check.giveUp (BoardCheck::stageSwitches, sw);

        const bool plug = b.state ("sw7") == State::fail && b.check.hint (BoardCheck::stageSwitches).contains ("P19 (Middle left") && b.check.hint (BoardCheck::stageSwitches).contains ("ground");

        // With the chip silent, the sixteen on it wait for it and say so.
        c = healthy();
        c.chipAnswering = false;
        b.runAnswering (2000.0, BoardCheck::stageSwitches, c);
        const bool waits = b.line ("sw12").text.contains ("MCP23017") && ! b.line ("sw17").text.contains ("MCP23017") && b.check.hint (BoardCheck::stageSwitches).contains ("SW 17");

        check (startsAtOne && yellow && first && wrong && put && halfIsNothing && bounced && stuck && cleared && plug && waits,
               "board check: each footswitch passes on a press and a let-go while it is the one asked for; a press that arrives as another switch, a contact that is "
               "stuck, one that bounces, a dead plug and a silent switch chip are each named, with the pin and plug to look at");

        // Every switch in turn: all eighteen pass and nothing is left to ask for.
        Bench all;
        all.runAnswering (2000.0, BoardCheck::stageSwitches, healthy());

        for (int sw = 0; sw < bc::numSwitches; ++sw)
        {
            const bool asked = all.check.target().index == sw;
            all.press (sw);
            all.run (100.0, BoardCheck::stageSwitches);

            if (! asked)
                all.check.reset (-1);
        }

        const auto sum = all.check.sum (BoardCheck::stageSwitches);
        check (sum.pass == bc::numSwitches && sum.of == bc::numSwitches && all.check.target().index == -1 && all.tiles[17].background == tile::colours::green
                 && all.check.doNow().contains ("Every switch is done"),
               "board check: pressed in the order asked, all 18 footswitches pass, each screen turning green as its switch does");
    }

    // ---- the knobs ----
    {
        Bench b;
        b.runAnswering (2000.0, BoardCheck::stageKnobs, healthy());
        const bool asksClockwise = b.check.target().index == 0 && b.check.doNow().contains ("clockwise") && b.check.doNow().contains ("ENC 1");

        b.turn (0, 2);
        b.turn (0, 2);
        const bool thenBack = b.check.target().phase == 1 && b.check.doNow().contains ("anticlockwise");
        b.turn (0, 3);          // still going clockwise: not held against it
        b.turn (0, -4);
        const bool thenPush = b.check.target().phase == 2 && b.check.doNow().contains ("push");
        b.push (0);
        const bool first = b.state ("enc1") == State::pass && b.line ("enc1").text.contains ("7 clicks clockwise") && b.check.target().index == 1;

        // ENC 2 wired back to front: clockwise counts down.
        b.turn (1, -4);
        const auto back = b.line ("enc2");
        const bool backwards = back.state == State::fail && back.text.contains ("backwards") && back.fix.contains ("pins 4 and 5");
        b.turn (1, 4);          // swapped, turned again
        b.turn (1, -4);
        b.push (1);
        const bool mended = b.state ("enc2") == State::pass;

        // ENC 3 asked for, ENC 5 turns.
        b.turn (4, 2);
        const bool wrong = b.state ("enc3") == State::fail && b.line ("enc3").text.contains ("ENC 5") && b.state ("enc5") == State::waiting;

        // A push before the turns counts, and a knob given up on says what never arrived.
        b.push (2);
        b.turn (2, 4);
        b.turn (2, -4);
        const bool anyOrder = b.state ("enc3") == State::pass;
        b.check.giveUp (BoardCheck::stageKnobs, 3);
        const bool gaveUp = b.state ("enc4") == State::fail && b.line ("enc4").text.contains ("turn clockwise") && b.line ("enc4").fix.contains ("pin 30");

        auto c = healthy();
        c.closed = 1u << (bc::numSwitches + 5);
        b.runAnswering (10000.0, BoardCheck::stageKnobs, c);
        const bool stuck = b.state ("enc6") == State::fail && b.line ("enc6").text.contains ("push reads pressed");

        check (asksClockwise && thenBack && thenPush && first && backwards && mended && wrong && anyOrder && gaveUp && stuck,
               "board check: each knob is asked for clockwise, anticlockwise and a push; one wired back to front is told to swap A and B by pin number, "
               "and a turn that arrives as another knob, a push that is stuck and a knob that sends nothing are each named");
    }

    // ---- the screens: what Tom sees, and what a pattern points at ----
    {
        Bench b;
        b.runAnswering (2000.0, BoardCheck::stageScreens, healthy());
        const bool flashes = b.tiles[0].background == tile::colours::green && b.tiles[0].flashCentis > 0 && b.tiles[5].background == tile::colours::dim
                          && juce::String (b.tiles[5].items[0].text) == "6" && b.check.doNow().contains ("screen 1");

        b.check.markScreen (0, BoardCheck::seenGood);
        b.check.markScreen (1, BoardCheck::seenWrong);
        b.check.markScreen (2, BoardCheck::seenDark);
        b.check.markScreen (3, BoardCheck::seenBlank);
        b.check.markScreen (4, BoardCheck::seenBroken);
        b.run (100.0, BoardCheck::stageScreens);
        const bool marked = b.state ("scr1") == State::pass && b.state ("scr2") == State::fail && b.line ("scr2").fix.contains ("P8 pin 2, chip 1, QC (pin 2)")
                         && b.line ("scr3").fix.contains ("VCC") && b.line ("scr4").fix.contains ("P9 pin 1, chip 1, QF (pin 5)") && b.line ("scr5").fix.contains ("speed")
                         && b.check.target().index == 5 && b.tiles[0].background == tile::colours::green && b.tiles[0].flashCentis == 0
                         && b.line ("scr17").fix.contains ("P13 pin 3, chip 3, QH (pin 7)") && b.line ("scr18").fix.contains ("P12 pin 1, chip 3, QB (pin 1)")
                         && b.line ("scr9").fix.contains ("P10 pin 3, chip 2, QD (pin 3)");

        b.check.reset (BoardCheck::stageScreens);

        for (int i = 0; i < 6; ++i)                 // screens 1 to 6 are chip 1's, 7 to 12 chip 2's (BoardPins.h)
            b.check.markScreen (i, BoardCheck::seenGood);

        b.check.markScreen (6, BoardCheck::seenBlank);
        b.check.markScreen (7, BoardCheck::seenWrong);
        const bool chain = b.check.hint (BoardCheck::stageScreens).contains ("chip 1's pin 9") && b.check.hint (BoardCheck::stageScreens).contains ("chip 2's pin 14");

        b.check.reset (BoardCheck::stageScreens);

        for (int i = 0; i < 4; ++i)
            b.check.markScreen (i, BoardCheck::seenDark);

        const bool power = b.check.hint (BoardCheck::stageScreens).contains ("3.3 V");

        b.check.reset (BoardCheck::stageScreens);

        for (int i = 0; i < 4; ++i)
            b.check.markScreen (i, BoardCheck::seenWrong);

        const bool latch = b.check.hint (BoardCheck::stageScreens).contains ("pin 10") && b.check.hint (BoardCheck::stageScreens).contains ("RCLK");

        b.check.markAllScreensGood();
        const auto sum = b.check.sum (BoardCheck::stageScreens);

        // Every tile of every stage is one the controller can draw and the lead can carry, unchanged.
        bool drawable = true;
        std::vector<tile::Colour> dots ((size_t) (tile::side * tile::side));

        for (int stage = 0; stage < BoardCheck::numStages; ++stage)
        {
            b.check.reset (-1);
            b.run (100.0, stage);

            if (stage == BoardCheck::stageSwitches)
            {
                b.press (0);
                b.check.giveUp (BoardCheck::stageSwitches, 1);
                b.run (100.0, stage);
            }

            for (int i = 0; i < tile::maxScreens; ++i)
            {
                uint8_t body[tile::maxMessage];
                const int n = tile::encodeTile (i, b.tiles[(size_t) i], body);
                tile::Message back;
                drawable = drawable && tile::draw (b.tiles[(size_t) i], false, dots.data()) && tile::draw (b.tiles[(size_t) i], true, dots.data())
                        && n > 0 && n <= tile::maxMessage && tile::decode (body, n, back) && back.screen == i && tile::sameTile (back.tile, b.tiles[(size_t) i])
                        && juce::String (b.tiles[(size_t) i].items[0].text) == juce::String (i + 1);
            }
        }

        check (flashes && marked && chain && power && latch && sum.pass == tile::maxScreens && drawable,
               "board check: every small screen shows its own number (the one asked about flashing green), what Tom marks gives the chip and pin to look at, "
               "and a whole chip wrong, every screen dark or every number wrong each point at the one shared wire; every tile draws without a squeeze");
    }

    // ---- the screens' 3.3 V, typed in ----
    {
        Bench b;
        b.run (100.0, BoardCheck::stagePower);
        const bool asksFirst = b.check.doNow().contains ("Before any screen") && b.state ("power") == State::waiting;
        const bool refuses = b.check.setVolts ("power", -2.0).isNotEmpty() && b.check.setVolts ("other", 3.3).isNotEmpty();
        b.check.setVolts ("power", 3.31);
        const bool good = b.state ("power") == State::pass && b.line ("power").text.contains ("3.31 V") && b.check.doNow().contains ("every screen lit");
        b.check.setVolts ("power", 5.02);
        const bool high = b.state ("power") == State::fail && b.line ("power").text.contains ("too high") && b.line ("power").fix.contains ("VOUT");
        b.check.setVolts ("power", 0.0);
        const bool none = b.state ("power") == State::fail && b.line ("power").text.contains ("too low");
        b.check.setVolts ("powerload", 3.08);
        const bool sags = b.state ("powerload") == State::look && b.line ("powerload").fix.contains ("thicker wire");
        b.check.setVolts ("powerload", 2.7);
        const bool low = b.state ("powerload") == State::fail;
        b.check.setVolts ("powerload", 3.26);
        check (asksFirst && refuses && good && high && none && sags && low && b.state ("powerload") == State::pass,
               "board check: the screens' 3.3 V is typed in from a multimeter, once before any screen goes on and once with all lit: "
               "3.15 to 3.45 V passes, above is a fail before a screen is risked, and a sag under load is named");
    }

    // ---- the same 3.3 V, read by the controller through the sense wire ----
    {
        const auto at = [] (double volts) { bc::Checkup c; c.chipAnswering = true; c.sense = juce::roundToInt (volts / 2.0 / 3.3 * 4095.0); return c; };
        const auto roundTrip = std::abs (BoardCheck::senseVolts (at (3.3).sense) - 3.3) < 0.002 && bc::isCheckMessage (bc::channel, bc::ccCheckSenseLow);

        Bench b;
        b.runAnswering (3000.0, BoardCheck::stagePower, at (0.0));
        const bool noWire = b.state ("sense") == State::waiting && b.line ("sense").fix.contains ("pin " + juce::String (gigrig::pins::screenSense));

        b.runAnswering (1000.0, BoardCheck::stagePower, at (1.7));          // caught half way up as the supply comes on: not believed
        b.runAnswering (3000.0, BoardCheck::stagePower, at (3.31));
        const bool good = b.state ("sense") == State::pass && b.line ("sense").text.contains ("about 3.31 V now") && b.state ("power") == State::waiting;

        b.runAnswering (3000.0, BoardCheck::stagePower, at (3.10));         // the screens light and it drops
        const bool sags = b.state ("sense") == State::look && b.line ("sense").text.contains ("sags") && b.line ("sense").fix.contains ("thicker wire");

        b.runAnswering (2000.0, BoardCheck::stagePower, at (0.0));          // the supply switched off: no new verdict
        const bool offKeeps = b.state ("sense") == State::look && b.line ("sense").text.contains ("supply is off");

        b.check.reset (BoardCheck::stagePower);
        b.runAnswering (3000.0, BoardCheck::stagePower, at (4.95));
        const bool high = b.state ("sense") == State::fail && b.line ("sense").text.contains ("too high");

        b.check.reset (BoardCheck::stagePower);
        b.runAnswering (3000.0, BoardCheck::stagePower, at (2.6));
        const bool low = b.state ("sense") == State::fail && b.line ("sense").text.contains ("too low");

        check (roundTrip && noWire && good && sags && offKeeps && high && low,
               "board check: the sense wire lets the rig read the screens' 3.3 V itself: nothing fitted waits, a steady 3.0 to 3.6 V passes, a drop of more "
               "than 0.15 V when the screens light is named, 5 V fails, a reading caught as the supply comes on is not believed, and it never fills in the multimeter's lines");
    }

    // ---- the kick pad ----
    {
        Bench b;
        b.runAnswering (5000.0, BoardCheck::stagePad, healthy());
        const bool quiet = b.state ("padrest") == State::pass && b.line ("padrest").text.contains ("never above 6") && b.check.doNow().contains ("Stomp the kick pad");

        // A knock too small to count is said so; three stomps pass with their heights.
        b.from (cc (padmsg::channel, padmsg::ccIgnoredHigh, padmsg::padHigh (50)));
        b.from (cc (padmsg::channel, padmsg::ccIgnoredLow, padmsg::padLow (50)));
        const bool knock = b.state ("padhit") == State::waiting && b.line ("padhit").text.contains ("knock of 50");

        for (int height : { 900, 2100, 3300 })
        {
            b.stomp (height, 60 + height / 100);
            b.run (1000.0, BoardCheck::stagePad);
        }

        const bool stomped = b.state ("padhit") == State::pass && b.line ("padhit").text.contains ("900") && b.line ("padhit").text.contains ("3300")
                          && b.state ("padcross") == State::waiting && b.check.doNow().contains ("footswitches around the pad");

        for (int i = 0; i < BoardCheck::crossPressesWanted; ++i)
        {
            b.press (i % 6);
            b.run (50.0, BoardCheck::stagePad);
        }

        const bool alone = b.state ("padcross") == State::pass && b.line ("padcross").text.contains ("20 footswitch presses");

        // A footswitch that sets the pad off: the hit lands 20 ms after the switch went down.
        const auto down = bc::switchMessage (3, true), up = bc::switchMessage (3, false);
        b.from (cc (bc::channel, down.number, down.value));
        b.time += 20.0;
        b.stomp (140, 12);
        b.time += 100.0;
        b.from (cc (bc::channel, up.number, up.value));
        const auto cross = b.line ("padcross");
        const bool crossTalk = cross.state == State::fail && cross.text.contains ("SW 4") && cross.text.contains ("140") && cross.fix.contains ("Counts from")
                            && b.line ("padhit").text.contains ("3 stomps");

        // The top diode the wrong way round: the pin sits high. A restless pin: it jumps with nobody near it.
        Bench high;
        auto c = healthy();
        c.padLowest = 3350;
        c.padHighest = 3420;
        high.runAnswering (5000.0, BoardCheck::stagePad, c);
        const bool sitsHigh = high.state ("padrest") == State::fail && high.line ("padrest").text.contains ("3350") && high.line ("padrest").fix.contains ("stripe");

        Bench restless;
        c = healthy();
        c.padHighest = 240;
        restless.runAnswering (5000.0, BoardCheck::stagePad, c);
        const bool jumps = restless.state ("padrest") == State::look && restless.line ("padrest").fix.contains ("pin " + juce::String (gigrig::pins::padSecondChoice)) && restless.line ("padrest").fix.contains ("pin 13");

        // A second in which the pad was stomped is never taken for the pad at rest.
        Bench busy;
        c = healthy();
        c.padHighest = 3000;

        for (int i = 0; i < 6; ++i)
        {
            busy.run (500.0, BoardCheck::stagePad);
            busy.stomp (3000, 110);
            busy.run (500.0, BoardCheck::stagePad);
            busy.answer (c);
        }

        check (quiet && knock && stomped && alone && crossTalk && sitsHigh && jumps && busy.state ("padrest") == State::waiting,
               "board check: the pad is quiet at rest, three stomps are heard with their heights, and twenty footswitch presses leave it alone; "
               "a pin that sits high (a diode back to front), one that jumps by itself, and a footswitch that sets the pad off are each named");
    }

    // ---- what was found is kept between sittings, and a stage can be started again ----
    {
        Bench b;
        b.runAnswering (2000.0, BoardCheck::stageSwitches, healthy());
        b.press (0);
        b.press (4);        // SW 2 fails: the press came as SW 5
        b.run (100.0, BoardCheck::stageKnobs);
        b.turn (0, 4);
        b.turn (0, -4);
        b.push (0);
        b.check.setVolts ("power", 3.3);
        b.check.markScreen (6, BoardCheck::seenGood);
        b.check.markScreen (7, BoardCheck::seenBlank);
        const auto text = b.check.stateText();
        const auto report = b.check.reportText();

        Bench again;
        again.check.loadStateText (text);
        const bool kept = again.state ("sw1") == State::pass && again.line ("sw1").text.contains ("earlier sitting") && again.state ("sw2") == State::fail
                       && again.state ("enc1") == State::pass && again.state ("power") == State::pass && again.state ("scr7") == State::pass
                       && again.state ("scr8") == State::fail && again.state ("controller") == State::waiting && again.state ("sw3") == State::waiting;

        // The next sitting starts at the first switch still to do, and a pass found now replaces the old words.
        again.runAnswering (2000.0, BoardCheck::stageSwitches, healthy());
        const bool carriesOn = again.check.target().index == 1;
        again.press (1);
        const bool fresh = again.state ("sw2") == State::pass && ! again.line ("sw2").text.contains ("earlier sitting") && again.check.target().index == 2
                        && again.check.stateText().contains ("found.sw1=pass") && ! again.check.stateText().contains ("earlier sitting) (from");

        again.check.reset (BoardCheck::stageSwitches);
        const bool stageAgain = again.state ("sw1") == State::waiting && again.state ("enc1") == State::pass;
        again.check.reset (-1);
        const auto none = again.check.sum (-1);

        check (text.contains ("volts.power=3.3") && text.contains ("seen.scr8=3") && text.contains ("found.sw2=fail") && kept && carriesOn && fresh && stageAgain
                 && none.pass + none.fail + none.look <= 2
                 && report.contains ("THE BOARD CHECK") && report.contains ("PASS  SW 1") && report.contains ("FAIL  SW 2") && report.contains ("Check: ") && report.contains ("Step 3, Wiring"),
               "board check: what was found is written down (board-check.txt) and is there at the next start, marked as from an earlier sitting; the check carries on "
               "at the first thing still to do; a stage or the whole check can be started again; the report lists every line with what to check and its build step");
    }

    // ---- while the page is open the board's switches and knobs go nowhere else ----
    {
        BoardInput input;
        bool checking = false;
        int switchEvents = 0;
        input.heldForCheck = [&] { return checking; };
        input.onPedalSwitch = [&] (int, bool) { ++switchEvents; };
        const auto send = [&] (bc::Message m) { input.handleMidi (controllerName, cc (bc::channel, m.number, m.value)); };

        send (bc::switchMessage (0, true));         // down before the page opened: it and its let-go still play
        checking = true;
        send (bc::switchMessage (0, false));
        const int played = switchEvents;
        send (bc::switchMessage (1, true));         // down while it is open: held back, and so is its let-go after the page shuts
        send (bc::turnMessage (4, 2));
        send (bc::pushMessage (4, true));
        checking = false;
        send (bc::switchMessage (1, false));
        const int held = switchEvents;
        send (bc::switchMessage (1, true));
        send (bc::switchMessage (1, false));
        input.handleMidi (controllerName, cc (bc::channel, bc::ccCheckEnd, 1));     // an answer to the check is no switch and no knob

        check (played == 2 && held == 2 && switchEvents == 4 && input.reportText().contains ("4 of them went to the board check alone"),
               "board check: a footswitch pressed while its page is open, and its let-go, reach no looper or effect, a knob turns nothing, "
               "and the switches play again the moment the page shuts");
    }

    // ---- the screens are lent, and handed back shut ----
    {
        SwitchScreens screens;
        screens.setUseRealDevices (false);
        std::vector<tile::Message> got;
        int plain = 0;
        screens.sendMidi = [&] (const juce::MidiMessage& message)
        {
            tile::Message m;

            if (message.isSysEx() && tile::decode (message.getSysExData(), message.getSysExDataSize(), m))
                got.push_back (m);
            else
                ++plain;
        };

        SwitchScreens::Inputs in;
        screens.update (in);
        const bool quietOff = got.empty() && ! screens.settings().send;

        Bench b;
        b.run (100.0, BoardCheck::stageScreens);
        screens.takeOver (b.tiles);
        screens.update (in);
        const tile::Message* show = nullptr;
        const tile::Message* third = nullptr;

        for (const auto& m : got)
        {
            if (m.command == tile::commandShow)                     show = &m;
            if (m.command == tile::commandTile && m.screen == 2)    third = &m;
        }

        const bool lent = screens.takenOver() && show != nullptr && show->mode == tile::showRig && third != nullptr && tile::sameTile (third->tile, b.tiles[2]);
        screens.sendToController (cc (bc::channel, bc::ccCheckAsk, 1));

        screens.giveBack();
        const auto before = got.size();
        screens.update (in);
        screens.update (in);
        check (quietOff && lent && plain == 1 && ! screens.takenOver() && got.size() == before && ! screens.outputIsOpen(),
               "board check: with the screens' sending switched off the check still shows its numbers on them and asks down the same lead; "
               "handed back, nothing more is sent and no output is left open");
    }

    // ---- the page's orders and live data ----
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test board check");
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
            const auto cmd = [&] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };
            const auto fine = [] (const juce::var& v) { return (bool) v["ok"]; };

            const bool without = ! (bool) api.live()["bring"]["can"] && ! fine (cmd ("{\"op\":\"bring.on\",\"stage\":3}"));

            Bench b;
            api.setBoardCheck (&b.check);
            const auto shut = api.live()["bring"];
            const bool shutSmall = (bool) shut["can"] && ! (bool) shut["on"] && (int) shut["of"] == 50 && shut["stages"].size() == BoardCheck::numStages
                                && shut["lines"].isVoid() && shut["stages"][3]["name"].toString() == "Switches" && (int) shut["stages"][3]["of"] == 18;

            const bool opened = fine (cmd ("{\"op\":\"bring.on\",\"stage\":3}")) && b.check.isOn() && ! fine (cmd ("{\"op\":\"bring.on\",\"stage\":9}"));
            b.runAnswering (1000.0, BoardCheck::stageSwitches, healthy());
            b.press (0);
            const auto open = api.live()["bring"];
            const bool openFull = (bool) open["on"] && (int) open["stage"] == 3 && (int) open["aim"] == 1 && open["lines"].size() == 18
                               && open["lines"][0]["id"].toString() == "sw1" && (int) open["lines"][0]["st"] == 1 && open["lines"][1]["fix"].toString().contains ("A5")
                               && open["lines"][1]["link"].toString() == "wiring" && open["now"].toString().contains ("SW 2")
                               && open["guide"].toString().startsWith ("https://") && (int) open["pass"] >= 1;

            const bool aimed = fine (cmd ("{\"op\":\"bring.aim\",\"stage\":3,\"i\":11}")) && b.check.target().index == 11;
            const bool failedOne = fine (cmd ("{\"op\":\"bring.fail\",\"stage\":3,\"i\":11}")) && b.state ("sw12") == State::fail && ! fine (cmd ("{\"op\":\"bring.fail\",\"stage\":2,\"i\":1}"));
            const bool volts = fine (cmd ("{\"op\":\"bring.volts\",\"id\":\"power\",\"v\":3.3}")) && b.state ("power") == State::pass && ! fine (cmd ("{\"op\":\"bring.volts\",\"id\":\"power\",\"v\":99}"));
            const bool screen = fine (cmd ("{\"op\":\"bring.screen\",\"i\":4,\"seen\":4}")) && b.state ("scr5") == State::fail && ! fine (cmd ("{\"op\":\"bring.screen\",\"i\":40,\"seen\":1}"));
            const bool screens = fine (cmd ("{\"op\":\"bring.screens\"}")) && b.state ("scr5") == State::pass;
            const auto report = cmd ("{\"op\":\"bring.report\"}");
            const bool reported = fine (report) && report["note"].toString().contains ("THE BOARD CHECK") && report["note"].toString().contains ("SW 12");
            const bool resetOne = fine (cmd ("{\"op\":\"bring.reset\",\"stage\":3}")) && b.state ("sw1") == State::waiting && b.state ("power") == State::pass;
            const bool resetAll = fine (cmd ("{\"op\":\"bring.reset\"}")) && b.state ("power") == State::waiting;

            // The carry lock: a locked rig starts no check, and one that was running lapses.
            engine.rigLock().lock ("the self-test");
            const bool locked = ! fine (cmd ("{\"op\":\"bring.on\",\"stage\":3}"));
            engine.rigLock().unlock ("the self-test");

            const bool shutAgain = fine (cmd ("{\"op\":\"bring.off\"}")) && ! b.check.isOn() && ! (bool) api.live()["bring"]["on"];
            const auto wholeText = juce::JSON::toString (api.live());

            check (without && shutSmall && opened && openFull && aimed && failedOne && volts && screen && screens && reported && resetOne && resetAll && locked && shutAgain
                     && ! wholeText.contains (root.getFullPathName()),
                   "remote: the Board check's orders (bring.on, off, aim, fail, volts, screen, screens, reset, report) do what the page asks; the live data is a few "
                   "numbers while the page is shut and every line of the open stage while it is open; a locked rig starts no check");
            api.setBoardCheck (nullptr);
        }

        root.deleteRecursively();
    }
}

} // namespace gigrig
