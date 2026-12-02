#include "Pedal.h"
#include "DeviceReport.h"

namespace gigrig
{

namespace
{
    // Board switch (0 = SW 1) -> pedal switch. See pedalSwitchForBoardSwitch in Pedal.h.
    constexpr int boardTable[numBoardSwitches] = { 0, 1, 2, 3, 4, 5,          // SW 1 to 6: tracks
                                                   9, 11, 12, 6, 7, 8,        // SW 7 bass = CTL3, SW 8 tuner, SW 9 tap, SW 10 bank, SW 11 undo, SW 12 all
                                                   10, 13, 14, 15, 16,        // SW 13 FX A = CTL4, SW 14 to 17 FX B to E
                                                   17 };                      // SW 18 PAGE (added 2 Dec 2026; where it sits in the top row is Tom's call)

    // SAVED IN SONG FILES (switch lines, looper links). Never change one, only add.
    const char* const fileWords[numPedalSwitches] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "CTL3", "CTL4",
                                                      "TUNER", "TAP", "FX B", "FX C", "FX D", "FX E", "PAGE" };
}

int pedalSwitchForBoardSwitch (int boardSw) noexcept
{
    return boardSw >= 0 && boardSw < numBoardSwitches ? boardTable[boardSw] : -1;
}

int boardSwitchForPedalSwitch (int sw) noexcept
{
    for (int b = 0; b < numBoardSwitches; ++b)
        if (boardTable[b] == sw)
            return b;

    return -1;
}

juce::String pedalSwitchName (int sw)
{
    if (sw >= 0 && sw < 9)
        return "Switch " + juce::String (sw + 1);

    switch (sw)
    {
        case 9:  return "CTL3";
        case 10: return "CTL4";
        case 11: return "SW 8 Tuner";
        case 12: return "SW 9 Tap";
        case 13: return "FX B";
        case 14: return "FX C";
        case 15: return "FX D";
        case 16: return "FX E";
        case 17: return "PAGE";
        default: return {};
    }
}

juce::String pedalSwitchRole (int sw)
{
    if (sw >= 0 && sw < 6)  return "track";
    if (sw == 6)            return "bank";
    if (sw == 7)            return "undo / redo";
    if (sw == 8)            return "all start / stop";
    if (sw == 9 || sw == 10) return "external footswitch";
    if (sw == tunerSwitch)  return "tuner";
    if (sw == tapSwitch)    return "tap tempo";
    if (sw == pageSwitch)   return "page, and held: FX D and E change song";
    if (sw >= 13 && sw < numPedalSwitches) return "effect switch";
    return {};
}

juce::String pedalSwitchWords (int sw)
{
    return sw >= 0 && sw < numPedalSwitches ? juce::String (fileWords[sw]) : juce::String();
}

int pedalSwitchFromWords (const juce::String& words)
{
    const auto squash = [] (const juce::String& w) { return w.toUpperCase().removeCharacters (" \t"); };
    const auto w = squash (words);

    if (w.isEmpty())
        return -1;

    for (int sw = 0; sw < numPedalSwitches; ++sw)
        if (w == squash (fileWords[sw]))
            return sw;

    if (w == "BASS" || w == "FXA")
        return w == "BASS" ? 9 : 10;

    return -1;
}

int pedalSwitchForCC (int channel, int controller) noexcept
{
    const auto sw = controller - firstPedalCC;
    return channel == pedalChannel && sw >= 0 && sw < numRc600Switches ? sw : -1;
}

//==============================================================================
bool GestureDecoder::press (int sw, double now, PedalEvent& event) noexcept
{
    if (sw < 0 || sw >= numPedalSwitches)
        return false;

    auto& s = state[(size_t) sw];

    if (s.down)
        return false;

    // A third quick press starts again as a first press, as a double-click does.
    const bool isDouble = ! s.lastWasDouble && now - s.downAt <= doubleWindow;

    s.down = true;
    s.holdSent = false;
    s.lastWasDouble = isDouble;
    s.downAt = now;

    event.kind = PedalEvent::Kind::down;
    event.sw = sw;
    event.isDouble = isDouble;
    event.seconds = now;
    return true;
}

bool GestureDecoder::release (int sw, double now, PedalEvent& event) noexcept
{
    if (sw < 0 || sw >= numPedalSwitches)
        return false;

    auto& s = state[(size_t) sw];

    if (! s.down)
        return false;

    s.down = false;

    event.kind = PedalEvent::Kind::up;
    event.sw = sw;
    event.isDouble = false;
    event.seconds = now;
    return true;
}

int GestureDecoder::pollHolds (double now, PedalEvent* events, int maxEvents) noexcept
{
    int count = 0;

    for (int sw = 0; sw < numPedalSwitches && count < maxEvents; ++sw)
    {
        auto& s = state[(size_t) sw];

        if (s.down && ! s.holdSent && now - s.downAt >= holdSeconds)
        {
            s.holdSent = true;
            events[count].kind = PedalEvent::Kind::hold;
            events[count].sw = sw;
            events[count].isDouble = false;
            events[count].seconds = s.downAt + holdSeconds;
            ++count;
        }
    }

    return count;
}

//==============================================================================
PedalInput::PedalInput()
{
    countsSince = juce::Time::getCurrentTime();
    startTimer (5);
}

PedalInput::~PedalInput()
{
    stopTimer();
}

double PedalInput::now() const
{
    return juce::Time::getMillisecondCounterHiRes() * 0.001;
}

void PedalInput::setDoubleWindowMs (int ms)
{
    const juce::ScopedLock sl (lock);
    decoder.setDoubleWindow (juce::jlimit (100, 1000, ms) * 0.001);
}

int PedalInput::doubleWindowMs() const
{
    const juce::ScopedLock sl (lock);
    return juce::roundToInt (decoder.getDoubleWindow() * 1000.0);
}

void PedalInput::setOpenDevices (const juce::StringArray& names)
{
    bool found = false;

    for (const auto& name : names)
        found = found || looksLikeRC600 (name);

    const juce::ScopedLock sl (lock);
    connected = found;
}

bool PedalInput::rc600Connected() const
{
    const juce::ScopedLock sl (lock);
    return connected;
}

std::array<PedalSeen, numPedalSwitches> PedalInput::seen() const
{
    const juce::ScopedLock sl (lock);
    return seenSwitches;
}

void PedalInput::resetSeen()
{
    const juce::ScopedLock sl (lock);

    for (auto& s : seenSwitches)
    {
        const auto down = s.down;
        s = {};
        s.down = down;
    }
}

void PedalInput::pickSwitches (bool on)
{
    const juce::ScopedLock sl (lock);
    picking.set (on, now());
}

bool PedalInput::pickingSwitches() const
{
    const juce::ScopedLock sl (lock);
    return picking.active (now());
}

void PedalInput::resetCounts()
{
    const juce::ScopedLock sl (lock);
    switchMessages = otherChannelMessages = 0;
    clockTicks = 0;
    countsSince = juce::Time::getCurrentTime();
}

juce::StringArray PedalInput::takeLines()
{
    const juce::ScopedLock sl (lock);
    juce::StringArray lines;
    lines.swapWith (pending);
    return lines;
}

juce::String PedalInput::describe (const PedalEvent& event, double heldSeconds)
{
    const auto who = pedalSwitchName (event.sw) + " (" + pedalSwitchRole (event.sw) + "): ";

    switch (event.kind)
    {
        case PedalEvent::Kind::down:  return who + (event.isDouble ? "DOUBLE-PRESS" : "press");
        case PedalEvent::Kind::hold:  return who + "HOLD (held for 2 seconds)";
        case PedalEvent::Kind::up:    return who + "release after " + juce::String (heldSeconds, 2) + " s";
    }

    return who;
}

void PedalInput::dispatch (const PedalEvent& event)
{
    // Called with the lock held, so gestures reach the looper in the order they happened.
    auto& s = seenSwitches[(size_t) event.sw];
    double held = 0.0;

    switch (event.kind)
    {
        case PedalEvent::Kind::down:
            s.down = true;
            ++s.presses;
            downAt[(size_t) event.sw] = event.seconds;

            if (event.isDouble)
                ++s.doubles;
            break;

        case PedalEvent::Kind::up:
            s.down = false;
            ++s.releases;
            held = event.seconds - downAt[(size_t) event.sw];
            break;

        case PedalEvent::Kind::hold:
            ++s.holds;
            break;
    }

    // A Switches page is open: the foot only picks the switch on the screen (see SwitchPicking).
    const bool play = picking.admit (event, now());

    if (pending.size() < 2000)
        pending.add (juce::Time::getCurrentTime().toString (false, true, true, true) + "  " + describe (event, held)
                     + (play ? juce::String() : juce::String ("  (picked on the Switches page, not played)")));

    if (play && onEvent != nullptr)
        onEvent (event);
}

void PedalInput::handleMidi (const juce::String& deviceName, const juce::MidiMessage& message)
{
    if (! looksLikeRC600 (deviceName))
        return;

    const juce::ScopedLock sl (lock);

    if (message.isMidiClock())
    {
        ++clockTicks;
        lastClockAt = now();
        return;
    }

    if (! message.isController())
        return;

    const auto sw = pedalSwitchForCC (message.getChannel(), message.getControllerNumber());

    if (sw < 0)
    {
        if (message.getControllerNumber() >= firstPedalCC && message.getControllerNumber() < firstPedalCC + numRc600Switches)
            ++otherChannelMessages;

        return;
    }

    ++switchMessages;
    PedalEvent event;

    // 64 and over is "on", as for any MIDI switch.
    if (message.getControllerValue() >= 64 ? decoder.press (sw, now(), event) : decoder.release (sw, now(), event))
        dispatch (event);
}

void PedalInput::screenSwitch (int sw, bool isDown)
{
    const juce::ScopedLock sl (lock);
    PedalEvent event;

    if (isDown ? decoder.press (sw, now(), event) : decoder.release (sw, now(), event))
        dispatch (event);
}

void PedalInput::hiResTimerCallback()
{
    const juce::ScopedLock sl (lock);
    PedalEvent events[numPedalSwitches];
    const auto count = decoder.pollHolds (now(), events, numPedalSwitches);

    for (int i = 0; i < count; ++i)
        dispatch (events[i]);
}

juce::String PedalInput::reportText() const
{
    const juce::ScopedLock sl (lock);
    juce::StringArray lines;

    lines.add ("STAGE 2: RC-600 AS THE PEDAL");
    lines.add ("----------------------------");
    lines.add (juce::String ("RC-600 MIDI over USB: ") + (connected ? "connected" : "NOT connected"));

    const auto seconds = (int) (juce::Time::getCurrentTime() - countsSince).inSeconds();
    const bool clockRunning = now() - lastClockAt < 1.0;

    lines.add ("In the last " + juce::String (seconds / 60) + " min " + juce::String (seconds % 60) + " s: "
                 + juce::String (switchMessages) + " switch messages, MIDI clock "
                 + (clockRunning ? "running" : clockTicks > 0 ? "seen but stopped" : "not seen")
                 + " (" + juce::String (clockTicks) + " ticks)");

    if (otherChannelMessages > 0)
        lines.add ("NOTE: " + juce::String (otherChannelMessages) + " messages for CC 20 to 30 arrived on another MIDI channel "
                   "and were ignored. The MIDI CTRL memory sends on channel 1.");

    lines.add (juce::String ("Switches page picking: ") + (picking.active (now()) ? "ON (feet pick a switch to edit, nothing plays)" : "off")
                 + ", " + juce::String (picking.pickedCount()) + " presses picked since the app opened");
    lines.add ("Double-press window: " + juce::String (juce::roundToInt (decoder.getDoubleWindow() * 1000.0))
                 + " ms" + (followBeat.load() ? " (following the beat: one beat of the song plus a fifth)" : "") + ". Hold: 2 seconds.");
    lines.add ("Seen from each switch (presses / releases / holds / double-presses):");

    int complete = 0;

    for (int sw = 0; sw < numRc600Switches; ++sw)
    {
        const auto& s = seenSwitches[(size_t) sw];
        const bool all = s.presses > 0 && s.releases > 0 && s.holds > 0 && s.doubles > 0;
        complete += all ? 1 : 0;

        lines.add ("  " + (pedalSwitchName (sw) + " (CC " + juce::String (firstPedalCC + sw) + ")").paddedRight (' ', 18)
                     + juce::String (s.presses).paddedLeft (' ', 4) + " /" + juce::String (s.releases).paddedLeft (' ', 4)
                     + " /" + juce::String (s.holds).paddedLeft (' ', 3) + " /" + juce::String (s.doubles).paddedLeft (' ', 3)
                     + (all ? "   all three seen" : s.presses == 0 ? "   NOT SEEN YET" : "   still to see:"
                            + juce::String (s.holds == 0 ? " hold" : "") + (s.doubles == 0 ? " double-press" : "")
                            + (s.releases == 0 ? " release" : "")));
    }

    lines.add (juce::String (complete) + " of " + juce::String (numRc600Switches) + " switches have shown a press, a hold and a double-press.");

    // The board's own switches with no RC-600 switch under them: pressed on the board or on a screen.
    juce::StringArray board;
    for (int sw = numRc600Switches; sw < numPedalSwitches; ++sw)
        if (seenSwitches[(size_t) sw].presses > 0)
            board.add (pedalSwitchName (sw) + " " + juce::String (seenSwitches[(size_t) sw].presses));

    lines.add ("Board-only switches pressed (SW 8, SW 9, FX B to E, PAGE): " + (board.isEmpty() ? juce::String ("none") : board.joinIntoString (", ")));
    const auto made = pageKeys.counts();
    lines.add ("PAGE: " + juce::String (made[0]) + " previous song, " + juce::String (made[1]) + " next song (PAGE held + FX D or E), "
               + juce::String (made[2]) + " page down (tap), " + juce::String (made[3]) + " page up (hold); pages are not sent anywhere yet (no Bluetooth keyboard part)");
    return lines.joinIntoString ("\n") + "\n";
}

} // namespace gigrig
