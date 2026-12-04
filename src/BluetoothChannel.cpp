#include "BluetoothChannel.h"

namespace gigrig
{

BluetoothChannel::BluetoothChannel()
{
    // A plain fader: nothing fades it down by itself, and it comes in and goes out quickly.
    BreakMusic::Settings s;
    s.onSwitch = s.onSong = s.onSound = false;
    s.fadeUpSeconds = 0.3;
    s.fadeDownSeconds = 0.3;
    player.setSettings (s);
    player.setLevelDb (-12.0f);
}

juce::String BluetoothChannel::setOn (bool shouldBeOn)
{
    if (! shouldBeOn)
    {
        player.stop();
        return {};
    }

    if (! supported())
        return "Bluetooth can only be played on the rig computer (Linux), not on this one.";

    return player.play (BreakMusic::phoneName());
}

void BluetoothChannel::setLevelDb (float db)
{
    player.setLevelDb (db);
    save();
}

juce::File BluetoothChannel::stateFile()
{
    return BreakMusic::stateFile().getSiblingFile ("bluetooth.txt");
}

juce::String BluetoothChannel::stateText() const
{
    juce::String t ("# GigRig Bluetooth fader: the app's own memory of its level. Safe to delete (it starts afresh).\n");
    t << "[bluetooth]\n";
    t << "level=" << juce::String (levelDb(), 1) << "\n";
    return t;
}

void BluetoothChannel::loadStateText (const juce::String& text)
{
    for (const auto& line : juce::StringArray::fromLines (text))
        if (line.startsWith ("level="))
            player.setLevelDb (line.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
}

void BluetoothChannel::loadState()
{
    if (BreakMusic::memoryOnDisk.load() && stateFile().existsAsFile())
        loadStateText (stateFile().loadFileAsString());
}

void BluetoothChannel::save()
{
    if (BreakMusic::memoryOnDisk.load())
    {
        stateFile().getParentDirectory().createDirectory();
        stateFile().replaceWithText (stateText());
    }
}

juce::String BluetoothChannel::reportText() const
{
    juce::String t ("BLUETOOTH FADER\n");

    if (! supported())
        return t + "  Not on this computer: the phone's sound is only played on the rig computer (Linux).\n";

    t << "  " << (isOn() ? "On" : "Off") << ", level " << juce::String (levelDb(), 1) << " dB. A plain fader: it does not fade down by itself.\n";
    t << "  Reads " << player.pipeFile().getFileName() << (player.pipeFile().exists() ? "" : " (not there yet: linux/break-music.sh makes it)") << ".\n";
    return t;
}

} // namespace gigrig
