#pragma once

#include "BreakMusic.h"

namespace gigrig
{

/** Bluetooth on its own fader (Tom, 5 Dec 2026; docs/break-music.md, "Bluetooth on its own fader").

    Tom is used to his phone's Bluetooth sound arriving on a fader, as on the CQ12T. This is that
    fader: the phone's sound from the same pipe the break music's "Phone" reads (linux/break-music.sh
    fills it), played by a player of its own, with its own level and its own On switch.

    It is a plain fader. Unlike the break music it does NOT fade down by itself when Tom starts
    playing (Tom's decision, 5 Dec 2026: easy to do by hand). Like the break music it uses no input of
    the interface, joins the main output only (after the main mix is recorded, so it is in no loop,
    recording or monitor), and with the mixer off goes to the break music's pair of returns.

    It starts switched off every time the app starts; its level is remembered. Only one player can
    read the pipe: switching this on stops a break music that is playing the phone, and the other
    way round (BreakMusic::play).

    Off, it renders nothing and the engine adds nothing: a rig with it off sends every return
    exactly what it sent before this existed (a check).

    The memory file is bluetooth.txt in the settings folder; its words are on Tom's disk: never
    rename them, only add. Works only where the phone's sound does (the Linux rig computer). */
class BluetoothChannel final
{
public:
    BluetoothChannel();

    //==============================================================================
    // Message thread.
    static bool supported() noexcept                    { return BreakMusic::phoneSupported(); }

    /** Switches the fader's sound on or off. Returns an error (this computer cannot play the phone), or an empty string. */
    juce::String setOn (bool shouldBeOn);
    bool isOn() const noexcept                          { return player.isPlaying(); }

    static constexpr float minLevelDb = BreakMusic::minLevelDb, maxLevelDb = BreakMusic::maxLevelDb;
    void setLevelDb (float db);
    float levelDb() const noexcept                      { return player.levelDb(); }
    float takePeak() noexcept                           { return player.takePeak(); }

    void setPipe (const juce::File& f)                  { player.setPipe (f); }

    juce::String stateText() const;
    void loadStateText (const juce::String& text);
    static juce::File stateFile();
    /** Reads the memory file, if there is one. Call once at start. */
    void loadState();

    /** The Bluetooth fader's part of the report. */
    juce::String reportText() const;

    //==============================================================================
    // Audio thread.
    void prepare (double sampleRate, int maxBlock)      { player.prepare (sampleRate, maxBlock); }
    /** Fills left() and right(); false when there is nothing to hear. */
    bool render (int numSamples) noexcept               { return player.render (numSamples); }
    const float* left() const noexcept                  { return player.left(); }
    const float* right() const noexcept                 { return player.right(); }

    /** For the self-test. */
    void fillNow()                                      { player.fillNow(); }

private:
    void save();

    BreakMusic player;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BluetoothChannel)
};

} // namespace gigrig
