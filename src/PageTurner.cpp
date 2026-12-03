#include "PageTurner.h"

namespace gigrig
{

using namespace pagemsg;

namespace
{
    constexpr int lookEveryMs = 2000;           // how often a missing output is looked for
    constexpr int waitForAnswerMs = 3000;       // how long a page turner just found may stay silent before the inputs are opened again

    juce::String modeWords (int mode)
    {
        return mode == modeMidi ? "Bluetooth MIDI" : mode == modeKeyboard ? "Bluetooth keyboard" : mode == modeBoth ? "Bluetooth MIDI and keyboard" : "mode not known";
    }

    juce::String kindWords (PageTurner::Kind k)
    {
        return k == PageTurner::Kind::note ? "note" : k == PageTurner::Kind::programChange ? "program change" : "control change";
    }

    juce::String songsWords (PageTurner::Songs s)
    {
        return s == PageTurner::Songs::songbook ? "songbook" : s == PageTurner::Songs::rig ? "rig" : "automatic";
    }
}

PageTurner::PageTurner() = default;

PageTurner::~PageTurner()
{
    stopTimer();
}

//==============================================================================
void PageTurner::setSettings (const Settings& wanted)
{
    auto s = wanted;
    s.output = s.output.trim();
    s.channel = juce::jlimit (1, 16, s.channel);
    // Four numbers in a row must fit. For control changes they also stay below 110: on channel 16 the page
    // turner keeps 110 to 119 for itself, and 120 and up mean other things in MIDI.
    s.first = juce::jlimit (0, s.kind == Kind::controlChange ? 106 : 124, s.first);

    if (s == now)
        return;

    const bool reopen = s.on != now.on || s.output != now.output;
    now = s;

    if (reopen)
    {
        closeOutput();
        lastLook = 0;

        if (now.on && realDevices)
        {
            lookForOutput();
            startTimer (1000);
        }
        else
        {
            stopTimer();
        }
    }

    saveState();
}

juce::Array<juce::MidiMessage> PageTurner::messagesFor (const Settings& s, int action)
{
    juce::Array<juce::MidiMessage> messages;

    if (action < 1 || action > numActions)
        return messages;

    const int number = s.first + action - 1;

    switch (s.kind)
    {
        case Kind::controlChange:   messages.add (juce::MidiMessage::controllerEvent (s.channel, number, 127)); break;
        case Kind::programChange:   messages.add (juce::MidiMessage::programChange (s.channel, number)); break;
        case Kind::note:
            messages.add (juce::MidiMessage::noteOn (s.channel, number, (juce::uint8) 127));
            messages.add (juce::MidiMessage::noteOff (s.channel, number));
            break;
    }

    return messages;
}

juce::String PageTurner::describeMessages (const Settings& s)
{
    // A program change is counted from 1 everywhere else in the app (and in Songbook Pro).
    const int shown = s.first + (s.kind == Kind::programChange ? 1 : 0);
    return kindWords (s.kind) + "s " + juce::String (shown) + " to " + juce::String (shown + numActions - 1)
             + " on channel " + juce::String (s.channel) + " (page down, page up, next song, previous song)";
}

juce::String PageTurner::actionName (int action)
{
    switch (action)
    {
        case pageDown:      return "Page down";
        case pageUp:        return "Page up";
        case nextSong:      return "Next song";
        case previousSong:  return "Previous song";
        default:            return "Nothing";
    }
}

//==============================================================================
bool PageTurner::canSend() const
{
    return now.on && (sendMidi != nullptr || output != nullptr);
}

bool PageTurner::songsGoToTablet() const
{
    if (now.songs == Songs::rig || ! canSend())
        return false;

    if (now.songs == Songs::songbook || ! usesOwnBoard())
        return true;

    return boardAnswering() && (status.load() & statusLinked) != 0;
}

juce::String PageTurner::turn (int action)
{
    if (action < 1 || action > numActions)
        return {};

    ++askedFor[(size_t) (action - 1)];

    const bool isSong = action == nextSong || action == previousSong;
    auto line = actionName (action) + ": ";

    if (isSong && ! songsGoToTablet())
    {
        if (onStepSong != nullptr)
            onStepSong (action == nextSong ? 1 : -1, action == nextSong ? "the page turner (next song)" : "the page turner (previous song)");

        line << "the rig stepped its own song list (" << (! now.on ? "the page turner is off"
                                                           : now.songs == Songs::rig ? "songs are set to the rig"
                                                           : ! canSend() ? "no page turner found" : "no tablet connected") << ")";
    }
    else if (! now.on)
    {
        line << "not sent, the page turner is off";
    }
    else if (! canSend())
    {
        line << "not sent, no page turner found";
    }
    else
    {
        for (const auto& m : messagesFor (now, action))
            send (m);

        if (usesOwnBoard())
            sendOwn (ccKey, action);        // its keyboard, if it is one just now

        line << "sent to the tablet";
    }

    lastLine = line;
    return line;
}

void PageTurner::send (const juce::MidiMessage& m)
{
    if (sendMidi != nullptr)
        sendMidi (m);
    else if (output != nullptr)
        output->sendMessageNow (m);
    else
        return;

    ++sent;
}

void PageTurner::sendOwn (int controller, int value)
{
    if (canSend() && usesOwnBoard())
        send (juce::MidiMessage::controllerEvent (channel, controller, value));
}

void PageTurner::setBoardMode (int mode)
{
    if (isMode (mode))
        sendOwn (ccMode, mode);
}

void PageTurner::forgetTablet()
{
    sendOwn (ccForget, 127);
}

//==============================================================================
bool PageTurner::looksLikeBoard (const juce::String& deviceName)
{
    return deviceName.containsIgnoreCase ("gigrig pages");
}

bool PageTurner::isBoardMessage (const juce::String& deviceName, const juce::MidiMessage& m)
{
    return m.isController() && m.getChannel() == channel
        && m.getControllerNumber() >= firstOwnCC && m.getControllerNumber() <= lastOwnCC
        && looksLikeBoard (deviceName);
}

void PageTurner::handleMidi (const juce::String& deviceName, const juce::MidiMessage& m)
{
    if (! isBoardMessage (deviceName, m))
        return;

    if (m.getControllerNumber() == ccStatus)
    {
        status = m.getControllerValue();
        statusAt = juce::Time::getMillisecondCounter();
        everAnswered = true;
    }
    else if (m.getControllerNumber() == ccProgram)
    {
        program = m.getControllerValue();
    }
}

bool PageTurner::boardAnswering() const
{
    return everAnswered.load() && juce::Time::getMillisecondCounter() - statusAt.load() < (juce::uint32) silentMillis;
}

juce::StringArray PageTurner::outputsAvailable() const
{
    juce::StringArray names;

    if (realDevices)
        for (const auto& device : juce::MidiOutput::getAvailableDevices())
            names.addIfNotAlreadyThere (device.name);

    return names;
}

void PageTurner::closeOutput()
{
    output.reset();
    openName.clear();
    openId.clear();
    askedForInputs = false;
}

void PageTurner::lookForOutput()
{
    const auto time = juce::Time::getMillisecondCounter();

    if (output != nullptr || ! now.on || ! realDevices || (lastLook != 0 && time - lastLook < (juce::uint32) lookEveryMs))
        return;

    lastLook = juce::jmax ((juce::uint32) 1, time);

    for (const auto& device : juce::MidiOutput::getAvailableDevices())
        if (usesOwnBoard() ? looksLikeBoard (device.name) : device.name.containsIgnoreCase (now.output))
            if (auto opened = juce::MidiOutput::openDevice (device.identifier))
            {
                output = std::move (opened);
                openName = device.name;
                openId = device.identifier;
                openedAt = time;
                askedForInputs = false;
                sendOwn (ccAsk, 1);
                return;
            }
}

void PageTurner::timerCallback()
{
    if (! now.on || ! realDevices)
        return;

    if (output == nullptr)
    {
        lookForOutput();
        return;
    }

    // Unplugged? MIDI gives no notice, so the list is read every few seconds while an output is open.
    const auto time = juce::Time::getMillisecondCounter();

    if (time - lastLook >= 2 * (juce::uint32) lookEveryMs)
    {
        lastLook = time;
        bool there = false;

        for (const auto& device : juce::MidiOutput::getAvailableDevices())
            there = there || device.identifier == openId;

        if (! there)
        {
            closeOutput();
            return;
        }
    }

    // The page turner was plugged in after the app's MIDI inputs were opened: nothing it says can be heard
    // until they are opened again. Asked for once for each time it is found.
    if (usesOwnBoard() && ! boardAnswering() && ! askedForInputs && time - openedAt > (juce::uint32) waitForAnswerMs)
    {
        askedForInputs = true;

        if (onBoardNotHeard != nullptr)
            onBoardNotHeard();
    }
}

//==============================================================================
juce::String PageTurner::statusLine() const
{
    if (! now.on)
        return "Off";

    if (! usesOwnBoard())
        return output != nullptr ? "Sending to " + openName
                                 : sendMidi != nullptr ? juce::String ("Sending")
                                                       : "Looking for a MIDI output named \"" + now.output + "\"";

    if (! canSend())
        return "Looking for the page turner on USB";

    if (! boardAnswering())
        return "Page turner found, not answering yet";

    const int s = status.load();
    juce::String line = modeWords (modeOfStatus (s)) + ": ";

    if ((s & statusLinked) == 0)
        return line + "waiting for the tablet";

    line << "tablet connected";

    if ((s & statusMidi) != 0)
        line << ((s & statusMidiOpen) != 0 ? ", Songbook Pro listening" : ", Songbook Pro not listening yet");

    return line;
}

juce::String PageTurner::reportText() const
{
    juce::StringArray lines;
    lines.add ("=== Page turner (Songbook Pro's pages and songs from the PAGE switch; docs/page-turner.md) ===");
    lines.add (juce::String ("  Switched: ") + (now.on ? "ON" : "off (off opens no MIDI output and sends nothing)"));
    lines.add ("  Goes out through: " + (usesOwnBoard() ? juce::String ("the rig's own page turner (a MIDI output named \"GigRig Pages\")")
                                                         : "the MIDI output named \"" + now.output + "\"")
                 + (! now.on ? juce::String() : output != nullptr ? ", open as \"" + openName + "\"" : juce::String (", NOT FOUND")));

    if (usesOwnBoard())
    {
        const int s = status.load();
        lines.add ("  The page turner: " + (! boardAnswering() ? juce::String (everAnswered.load() ? "answered earlier, silent now" : "not heard since the app opened")
                                              : "answering, program " + juce::String (program.load()) + ", " + modeWords (modeOfStatus (s))
                                                  + ((s & statusLinked) != 0 ? ", tablet connected" : ", no tablet connected")
                                                  + ((s & statusMidi) != 0 ? juce::String ((s & statusMidiOpen) != 0 ? ", Songbook Pro listening for MIDI" : ", nothing listening for MIDI") : juce::String())
                                                  + ((s & statusKeyboard) != 0 ? juce::String ((s & statusKeysOpen) != 0 ? ", tablet listening for keys" : ", tablet not listening for keys") : juce::String())));
    }

    lines.add ("  Page messages: " + describeMessages (now));
    lines.add ("  Songs: " + songsWords (now.songs) + " (just now next and previous song "
                 + (songsGoToTablet() ? "go to Songbook Pro, which sends its program change back" : "step the rig's own song list") + ")");
    lines.add ("  Asked for since the app opened: " + juce::String (askedFor[0]) + " page down, " + juce::String (askedFor[1]) + " page up, "
                 + juce::String (askedFor[2]) + " next song, " + juce::String (askedFor[3]) + " previous song; "
                 + juce::String (sent) + " MIDI messages sent");
    lines.add ("  Last: " + (lastLine.isEmpty() ? juce::String ("nothing yet") : lastLine));
    return lines.joinIntoString ("\n") + "\n";
}

//==============================================================================
juce::File PageTurner::stateFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("GigRig").getChildFile ("page-turner.txt");
}

juce::String PageTurner::stateText() const
{
    juce::String t;
    t << "# The page turner (Songbook Pro's pages and songs from the rig). The words on the left are never renamed.\n";
    t << "on = " << (now.on ? 1 : 0) << "\n";
    t << "output = " << now.output << "\n";
    t << "message = " << kindWords (now.kind) << "\n";
    t << "channel = " << now.channel << "\n";
    t << "first = " << now.first << "\n";
    t << "songs = " << songsWords (now.songs) << "\n";
    return t;
}

void PageTurner::loadStateText (const juce::String& text)
{
    auto s = now;

    for (const auto& line : juce::StringArray::fromLines (text))
    {
        if (line.trimStart().startsWithChar ('#') || ! line.containsChar ('='))
            continue;

        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase();
        const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();
        const auto low = value.toLowerCase();

        if (key == "on")            s.on = value.getIntValue() != 0;
        else if (key == "output")   s.output = value;
        else if (key == "message")  s.kind = low == "note" ? Kind::note : low == "program change" ? Kind::programChange : Kind::controlChange;
        else if (key == "channel")  s.channel = value.getIntValue();
        else if (key == "first")    s.first = value.getIntValue();
        else if (key == "songs")    s.songs = low == "songbook" ? Songs::songbook : low == "rig" ? Songs::rig : Songs::automatic;
    }

    setSettings (s);
}

void PageTurner::saveState() const
{
    if (! memoryOnDisk.load())
        return;

    const auto file = stateFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (stateText());
}

} // namespace gigrig
