#include "BoardInput.h"
#include "KickPad.h"
#include "Pedal.h"

#include <cstdlib>

namespace gigrig
{

namespace bc = gigrig::board;

int pedalSwitchForBoardSwitch (int boardSw) noexcept
{
    // The design doc's mock-up (Control): front row 1 to 6 the tracks; middle row bass, tuner, tap,
    // bank, undo, all start/stop (Tom's order, 19 Nov 2026); back row FX A to E. The RC-600 has nine
    // switches and two external ones (CTL3, CTL4); the bass and FX A take those two, so whatever the
    // Effects tab or a song puts on CTL3 and CTL4 is under them.
    static constexpr int table[bc::numSwitches] = { 0, 1, 2, 3, 4, 5,       // SW 1 to 6: tracks
                                                     9, -1, -1, 6, 7, 8,     // SW 7 bass = CTL3, SW 10 bank, SW 11 undo, SW 12 all start/stop
                                                     10, -1, -1, -1, -1 };   // SW 13 FX A = CTL4
    return boardSw >= 0 && boardSw < bc::numSwitches ? table[boardSw] : -1;
}

juce::String boardSwitchName (int boardSw)
{
    static const char* const jobs[bc::numSwitches] = { "track 1", "track 2", "track 3", "track 4", "track 5", "track 6",
                                                        "bass", "tuner", "tap", "bank", "undo", "all start/stop",
                                                        "FX A", "FX B", "FX C", "FX D", "FX E" };
    if (boardSw < 0 || boardSw >= bc::numSwitches)
        return {};

    return "SW " + juce::String (boardSw + 1) + " (" + jobs[boardSw] + ")";
}

juce::String boardEncoderName (int enc)
{
    static const char* const jobs[bc::numEncoders] = { "MAIN", "MON 1", "MON 2", "SONG", "PA/VENUE", "ADJUST" };

    if (enc < 0 || enc >= bc::numEncoders)
        return {};

    return "ENC " + juce::String (enc + 1) + " (" + jobs[enc] + ")";
}

bool isBoardControlMessage (const juce::String& deviceName, const juce::MidiMessage& m)
{
    return m.isController() && bc::decode (m.getChannel(), m.getControllerNumber(), m.getControllerValue()).kind != bc::Event::none
        && looksLikeController (deviceName);
}

//==============================================================================
BoardInput::BoardInput()
{
    startTimer (50);
}

BoardInput::~BoardInput()
{
    alive->store (false);
    stopTimer();
}

void BoardInput::handleMidi (const juce::String& deviceName, const juce::MidiMessage& message)
{
    if (! isBoardControlMessage (deviceName, message))
        return;

    const auto e = bc::decode (message.getChannel(), message.getControllerNumber(), message.getControllerValue());

    if (e.kind == bc::Event::switchDown || e.kind == bc::Event::switchUp)
    {
        const bool down = e.kind == bc::Event::switchDown;
        {
            const juce::ScopedLock sl (lock);
            ++messages;
            lastMessageMs = juce::Time::getMillisecondCounterHiRes();
            auto& s = switches[(size_t) e.index];
            s.presses += down && ! s.down ? 1 : 0;
            s.down = down;
        }

        // Straight on, on this thread, as the RC-600's switches go: the looper gets the press without a wait.
        if (const auto sw = pedalSwitchForBoardSwitch (e.index); sw >= 0)
        {
            if (onPedalSwitch != nullptr)
                onPedalSwitch (sw, down);
        }
        else if (down)
        {
            juce::MessageManager::callAsync ([this, boardSw = e.index, stillThere = alive]
            {
                if (stillThere->load() && onOtherSwitch != nullptr)
                    onOtherSwitch (boardSw);
            });
        }

        return;
    }

    {
        const juce::ScopedLock sl (lock);
        ++messages;
        lastMessageMs = juce::Time::getMillisecondCounterHiRes();
    }

    // Knobs work things that belong to the message thread (the venue list, the lock, the screens).
    KnobEvent k;
    k.enc = e.index;
    k.clicks = e.clicks;
    k.kind = e.kind == bc::Event::turn ? KnobEvent::Kind::turn : e.kind == bc::Event::pushDown ? KnobEvent::Kind::down : KnobEvent::Kind::up;

    juce::MessageManager::callAsync ([this, k, stillThere = alive]
    {
        if (stillThere->load())
            knob (k);
    });
}

void BoardInput::knob (const KnobEvent& event)
{
    const auto nowMs = juce::Time::getMillisecondCounterHiRes();
    auto& p = pushes[(size_t) event.enc];
    {
        const juce::ScopedLock sl (lock);
        auto& seen = knobs[(size_t) event.enc];

        if (event.kind == KnobEvent::Kind::turn)
            (event.clicks > 0 ? seen.clockwise : seen.anticlockwise) += std::abs (event.clicks);
        else
            seen.down = event.kind == KnobEvent::Kind::down;
    }

    if (event.kind == KnobEvent::Kind::down)
        p.down (nowMs);

    if (onKnob != nullptr)
        onKnob (event);

    if (event.kind == KnobEvent::Kind::up && p.up())
    {
        {
            const juce::ScopedLock sl (lock);
            ++knobs[(size_t) event.enc].pushes;
        }

        if (onKnob != nullptr)
            onKnob ({ KnobEvent::Kind::push, event.enc, 0 });
    }
}

void BoardInput::timerCallback()
{
    const auto nowMs = juce::Time::getMillisecondCounterHiRes();

    for (int enc = 0; enc < bc::numEncoders; ++enc)
    {
        if (! pushes[(size_t) enc].poll (nowMs))
            continue;

        {
            const juce::ScopedLock sl (lock);
            ++knobs[(size_t) enc].holds;
        }

        if (onKnob != nullptr)
            onKnob ({ KnobEvent::Kind::hold, enc, 0 });
    }
}

void BoardInput::noteKnobLine (int enc, const juce::String& line)
{
    if (enc < 0 || enc >= bc::numEncoders)
        return;

    const juce::ScopedLock sl (lock);
    knobs[(size_t) enc].line = line;
}

juce::String BoardInput::reportText() const
{
    const juce::ScopedLock sl (lock);
    juce::StringArray lines;

    lines.add ("THE BOARD'S SWITCHES AND KNOBS (test board)");
    lines.add ("--------------------------------------------");

    if (messages == 0)
    {
        lines.add ("Nothing heard from the board's controller (it needs the test board's program, GigRig-Controller-Board.hex).");
        return lines.joinIntoString ("\n") + "\n";
    }

    const auto ago = (juce::Time::getMillisecondCounterHiRes() - lastMessageMs) / 1000.0;
    lines.add (juce::String (messages) + " messages, the last " + juce::String (ago, 1) + " s ago.");
    lines.add ("Footswitches (presses; what it does today):");

    int seen = 0;

    for (int i = 0; i < bc::numSwitches; ++i)
    {
        const auto& s = switches[(size_t) i];
        const auto sw = pedalSwitchForBoardSwitch (i);
        seen += s.presses > 0 ? 1 : 0;
        lines.add ("  " + boardSwitchName (i).paddedRight (' ', 26) + juce::String (s.presses).paddedLeft (' ', 4)
                     + (s.down ? "  DOWN NOW" : "")
                     + "   " + (sw >= 0 ? "as the RC-600's " + pedalSwitchName (sw) : juce::String ("nothing yet (reported only)"))
                     + (s.presses == 0 ? "   NOT SEEN YET" : ""));
    }

    lines.add (juce::String (seen) + " of " + juce::String (bc::numSwitches) + " footswitches seen.");
    lines.add ("Knobs (clicks clockwise / anticlockwise, pushes, holds):");

    for (int i = 0; i < bc::numEncoders; ++i)
    {
        const auto& k = knobs[(size_t) i];
        lines.add ("  " + boardEncoderName (i).paddedRight (' ', 18) + juce::String (k.clockwise).paddedLeft (' ', 5) + " /"
                     + juce::String (k.anticlockwise).paddedLeft (' ', 5) + "  " + juce::String (k.pushes).paddedLeft (' ', 3) + " pushes "
                     + juce::String (k.holds).paddedLeft (' ', 3) + " holds" + (k.down ? "  DOWN NOW" : "")
                     + (k.clockwise + k.anticlockwise + k.pushes + k.holds == 0 ? "   NOT SEEN YET" : "")
                     + (k.line.isNotEmpty() ? "   " + k.line : juce::String()));
    }

    return lines.joinIntoString ("\n") + "\n";
}

} // namespace gigrig
