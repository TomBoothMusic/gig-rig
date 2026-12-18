#include "ExpressionPedal.h"

namespace gigrig
{

namespace
{
    constexpr int endSlack = 2;             // controller steps at each end that count as the end
    constexpr int fewestValues = 8;         // a real pedal sweeps through many values; a switch sends two
    constexpr int smallestSweep = 40;       // and covers a good part of the range
}

ExpressionInput::ExpressionInput()
{
    toeWaiting.reserve (16);
}

juce::File ExpressionInput::stateFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("expression-pedal.txt");
}

float ExpressionInput::positionFor (const Setup& s, int value) noexcept
{
    if (s.heel == s.toe)
        return 0.0f;

    const bool backwards = s.heel > s.toe;
    const int low = juce::jmin (s.heel, s.toe) + endSlack, high = juce::jmax (s.heel, s.toe) - endSlack;

    if (high <= low)
        return (value >= (s.heel + s.toe) / 2) != backwards ? 100.0f : 0.0f;

    const float along = juce::jlimit (0.0f, 1.0f, (float) (value - low) / (float) (high - low));
    return 100.0f * (backwards ? 1.0f - along : along);
}

ExpressionInput::Setup ExpressionInput::setup() const
{
    const juce::ScopedLock l (lock);
    return now;
}

void ExpressionInput::setSetup (const Setup& s)
{
    const juce::ScopedLock l (lock);
    now = s;
    now.cc = juce::jlimit (-1, 127, s.cc);
    now.channel = juce::jlimit (0, 16, s.channel);
    now.heel = juce::jlimit (0, 127, s.heel);
    now.toe = juce::jlimit (0, 127, s.toe);
    now.toeCc = s.cc < 0 ? -1 : juce::jlimit (-1, 127, s.toeCc);       // a toe switch belongs to a pedal
    now.toeChannel = juce::jlimit (0, 16, s.toeChannel);
}

void ExpressionInput::swapEnds()
{
    {
        const juce::ScopedLock l (lock);
        std::swap (now.heel, now.toe);
    }
    saveState();
}

void ExpressionInput::forget()
{
    setSetup ({});
    saveState();
}

void ExpressionInput::handleMidi (const juce::String& deviceName, const juce::MidiMessage& message)
{
    if (! message.isController())
        return;

    const int cc = message.getControllerNumber(), value = message.getControllerValue();

    {
        const juce::ScopedLock l (lock);

        if (learning.load())
        {
            auto& s = seen[(size_t) cc];
            s.low = juce::jmin (s.low, value);
            s.high = juce::jmax (s.high, value);
            s.values[(size_t) value] = true;
            s.channel = message.getChannel();
            s.device = deviceName;
            ++s.messages;
            return;
        }

        if (now.device.isNotEmpty() && deviceName != now.device)
            return;

        // The pedal's own toe switch: each change of side is handed on, in order.
        if (cc == now.toeCc && cc != now.cc && (now.toeChannel == 0 || message.getChannel() == now.toeChannel))
        {
            const bool down = value >= toeDownFrom;

            if (down == toeDown.load())
                return;

            toeDown.store (down);
            toeCount.fetch_add (down ? 1 : 0);

            if (toeWaiting.size() < 16)
                toeWaiting.push_back (down);

            if (selfDeliver)
                juce::MessageManager::callAsync ([this, stillHere = std::weak_ptr<int> (alive)]
                {
                    if (! stillHere.expired())
                        deliverToe();
                });
            return;
        }

        if (cc != now.cc || (now.channel != 0 && message.getChannel() != now.channel))
            return;
    }

    latest.store (value);
    count.fetch_add (1);

    if (! pending.exchange (true) && selfDeliver)
        juce::MessageManager::callAsync ([this, stillHere = std::weak_ptr<int> (alive)]
        {
            if (! stillHere.expired())
                deliver();
        });
}

void ExpressionInput::deliverToe()
{
    std::vector<bool> edges;
    {
        const juce::ScopedLock l (lock);
        edges.swap (toeWaiting);
        toeWaiting.reserve (16);
    }

    for (bool down : edges)
        if (onToe != nullptr)
            onToe (down);
}

void ExpressionInput::deliver()
{
    deliverToe();

    if (! pending.exchange (false))
        return;

    const auto position = positionFor (setup(), latest.load());
    lastPosition.store (position);

    if (onMove != nullptr)
        onMove (position);
}

void ExpressionInput::startLearning()
{
    const juce::ScopedLock l (lock);

    for (auto& s : seen)
        s = {};

    learning.store (true);
}

juce::String ExpressionInput::learningLine() const
{
    const juce::ScopedLock l (lock);
    int best = -1;

    // The one that has been through the most different values: a pedal, not a switch going from 0 to 127.
    const auto different = [this] (int cc)
    {
        int n = 0;
        for (bool v : seen[(size_t) cc].values)
            n += v ? 1 : 0;
        return n;
    };

    for (int cc = 0; cc < 128; ++cc)
        if (seen[(size_t) cc].messages > 0 && (best < 0 || different (cc) > different (best)))
            best = cc;

    if (best < 0)
        return "Listening: rock the pedal all the way back and all the way forward, and click its toe switch. Nothing has arrived yet.";

    const auto& s = seen[(size_t) best];
    return "Listening: controller " + juce::String (best) + " has gone from " + juce::String (s.low) + " to " + juce::String (s.high) + ". Rock it fully both ways, then press Done.";
}

juce::String ExpressionInput::finishLearning()
{
    const juce::ScopedLock l (lock);
    learning.store (false);
    int best = -1, switches = 0, anything = 0;

    for (int cc = 0; cc < 128; ++cc)
    {
        const auto& s = seen[(size_t) cc];

        if (s.messages == 0)
            continue;

        ++anything;
        int different = 0;

        for (bool v : s.values)
            different += v ? 1 : 0;

        if (different < fewestValues || s.high - s.low < smallestSweep)
        {
            ++switches;
            continue;
        }

        if (best < 0 || s.high - s.low > seen[(size_t) best].high - seen[(size_t) best].low)
            best = cc;
    }

    if (best < 0)
        return lastLearned = anything == 0 ? "Nothing arrived, so nothing was changed. Check the pedal is plugged in and its device shows on the Device check tab."
                           : switches > 0 ? "Only footswitches moved (a switch sends two values, a pedal sweeps through many), so nothing was changed."
                                          : juce::String ("Nothing swept far enough to be a pedal, so nothing was changed.");

    const auto& s = seen[(size_t) best];

    // The toe switch: from the pedal's own device, a controller that only ever sent a switch's values (the most pressed).
    int toe = -1;

    for (int cc = 0; cc < 128; ++cc)
    {
        const auto& t = seen[(size_t) cc];
        int different = 0;

        for (bool v : t.values)
            different += v ? 1 : 0;

        if (cc != best && t.messages > 0 && different <= 2 && t.device == s.device && t.high >= toeDownFrom && t.low < toeDownFrom
              && (toe < 0 || t.messages > seen[(size_t) toe].messages))
            toe = cc;
    }

    if (toe >= 0)
    {
        now.toeCc = toe;
        now.toeChannel = seen[(size_t) toe].channel;
    }
    else if (now.device != s.device || now.toeCc == best)
    {
        now.toeCc = -1;         // a toe switch learned before belongs to another pedal
        now.toeChannel = 0;
    }

    toeDown.store (false);
    now.cc = best;
    now.channel = s.channel;
    now.device = s.device;
    now.heel = s.low;
    now.toe = s.high;
    saveState();
    return lastLearned = "Learned: controller " + juce::String (best) + " on channel " + juce::String (s.channel) + " from '" + s.device
                       + "', heel at " + juce::String (s.low) + " and toe at " + juce::String (s.high) + ". "
                       + (now.toeCc >= 0 ? "Toe switch: controller " + juce::String (now.toeCc) + (toe >= 0 ? ". " : " (kept from before). ")
                                         : juce::String ("No toe switch was clicked. "))
                       + "If it works backwards, press Swap.";
}

juce::String ExpressionInput::stateText() const
{
    const auto s = setup();
    juce::String t ("# GigRig expression pedal: which MIDI controller is the pedal. Safe to delete (press Learn again).\n");
    t << "[expression pedal]\n";
    t << "cc=" << s.cc << "\n";
    t << "channel=" << s.channel << "\n";
    t << "device=" << s.device << "\n";
    t << "heel=" << s.heel << "\n";
    t << "toe=" << s.toe << "\n";
    t << "toecc=" << s.toeCc << "\n";
    t << "toechannel=" << s.toeChannel << "\n";
    return t;
}

void ExpressionInput::loadStateText (const juce::String& text)
{
    Setup s;

    for (const auto& raw : juce::StringArray::fromLines (text))
    {
        const auto line = raw.trim();
        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim(), value = line.fromFirstOccurrenceOf ("=", false, false).trim();

        if (line.startsWithChar ('#') || ! line.containsChar ('='))
            continue;

        if (key == "cc")            s.cc = value.getIntValue();
        else if (key == "channel")  s.channel = value.getIntValue();
        else if (key == "device")   s.device = value;
        else if (key == "heel")     s.heel = value.getIntValue();
        else if (key == "toe")      s.toe = value.getIntValue();
        else if (key == "toecc")    s.toeCc = value.getIntValue();
        else if (key == "toechannel") s.toeChannel = value.getIntValue();
    }

    setSetup (s);
}

void ExpressionInput::saveState() const
{
    ++saves;

    if (! memoryOnDisk.load())
        return;

    auto f = stateFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (stateText());
}

juce::String ExpressionInput::statusLine() const
{
    if (learning.load())
        return learningLine();

    const auto s = setup();

    if (s.cc < 0)
        return "No expression pedal is set up. Plug one in, press Learn, rock it fully both ways and click its toe switch.";

    juce::String t ("Controller " + juce::String (s.cc) + (s.channel > 0 ? ", channel " + juce::String (s.channel) : juce::String())
                    + (s.device.isNotEmpty() ? " from '" + s.device + "'" : juce::String()) + ", heel " + juce::String (s.heel) + ", toe " + juce::String (s.toe) + ". ");
    const auto p = position();
    t << (p < 0.0f ? juce::String ("Not moved yet.") : "Now at " + juce::String (juce::roundToInt (p)) + " (0 heel, 100 toe), " + juce::String (messages()) + " moves seen.");
    t << (s.toeCc < 0 ? juce::String (" No toe switch.")
                      : " Toe switch: controller " + juce::String (s.toeCc) + ", " + juce::String (toePresses()) + " presses" + (toeIsDown() ? ", down now." : "."));
    return t;
}

juce::String ExpressionInput::reportText() const
{
    juce::String t ("Expression pedal\n  " + statusLine() + "\n");

    if (lastLearned.isNotEmpty())
        t << "  Last Learn: " << lastLearned << "\n";

    if (const auto note = [this] { const juce::ScopedLock l (lock); return toeNote; }(); note.isNotEmpty())
        t << "  Last toe switch press: " << note << "\n";

    return t;
}

} // namespace gigrig
