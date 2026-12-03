#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include "../firmware/shared/PageMessages.h"

#include <array>
#include <atomic>
#include <functional>

namespace gigrig
{

/** Songbook Pro's pages and songs, worked from the rig (built 3 Dec 2026; the guide is docs/page-turner.md).

    The board's PAGE switch (Pedal.h, PageModifier) asks for four things: page down, page up, next song and
    previous song. This class sends them to the tablet as MIDI messages through one MIDI output:

      - the rig's own page turner (firmware/page-turner, a thumb-sized Bluetooth board on a USB lead, found
        by its name "GigRig Pages"), which passes them to the tablet over Bluetooth MIDI, or presses the
        four arrow keys as a Bluetooth keyboard, by the mode it is in; or
      - any other MIDI output Tom names (his WIDI Jack on a USB MIDI lead, say), for a test with no new part.

    Songbook Pro learns each message once on its Pedals & Controllers page, as it learns any pedal.

    Songs: with a tablet connected, next and previous song go to Songbook Pro, which changes its own song
    and sends the song's program change back as it always has, so the tablet stays in charge and the two
    never disagree. With no tablet (or the page turner off) the rig steps its own song list instead.

    Off by default, and off must open no MIDI output and send nothing (a check). Everything here is on the
    message thread except handleMidi; nothing touches the audio thread.

    No screen in here (the remote page's Tools screen shows it). Checked by src/PageTurnerSelfTest.cpp. */
class PageTurner final : private juce::Timer
{
public:
    enum class Kind { controlChange, note, programChange };
    enum class Songs { automatic, songbook, rig };

    struct Settings
    {
        bool on = false;                    // off: no MIDI output is opened, nothing is sent
        juce::String output;                // empty: the rig's own page turner. Otherwise part of another MIDI output's name
        Kind kind = Kind::controlChange;    // what kind of message turns a page
        int channel = 16;                   // 1 to 16
        int first = 102;                    // page down; page up, next song and previous song are the three after it
        Songs songs = Songs::automatic;     // who changes the song: see songsGoToTablet()
        bool operator== (const Settings&) const = default;
    };

    PageTurner();
    ~PageTurner() override;

    Settings settings() const                           { return now; }
    void setSettings (const Settings&);                 // limits every figure, saves, opens or closes the output

    /** The messages one action sends to the tablet (a note is a note on and its note off). No device needed. */
    static juce::Array<juce::MidiMessage> messagesFor (const Settings&, int action);
    /** "control changes 102 to 105 on channel 16". */
    static juce::String describeMessages (const Settings&);
    static juce::String actionName (int action);

    /** Does one of pagemsg's four actions and says in a line what became of it. Message thread. */
    juce::String turn (int action);

    /** The rig's own song list, one step forward (1) or back (-1): used when songs do not go to the tablet. */
    std::function<void (int step, const juce::String& from)> onStepSong;
    /** Where messages go. Unset, they go to the MIDI output found by name; the self-test sets it to catch them. */
    std::function<void (const juce::MidiMessage&)> sendMidi;
    /** The rig's own page turner was found after the app's MIDI inputs were opened and has not been heard:
        the window opens the inputs again so its answers (and Songbook Pro's program changes) come in. */
    std::function<void()> onBoardNotHeard;

    /** False in the self-test: no real MIDI device is looked for or opened. */
    void setUseRealDevices (bool b) noexcept            { realDevices = b; }
    bool outputIsOpen() const noexcept                  { return output != nullptr; }
    juce::String outputName() const                     { return openName; }
    bool usesOwnBoard() const noexcept                  { return now.output.isEmpty(); }
    /** The names of this computer's MIDI outputs, for the screen's list (none in the self-test). */
    juce::StringArray outputsAvailable() const;

    /** The rig's own page turner, by the name it gives itself over USB. */
    static bool looksLikeBoard (const juce::String& deviceName);
    /** True for what the page turner says about itself, which is never a pedal move or a switch. */
    static bool isBoardMessage (const juce::String& deviceName, const juce::MidiMessage&);

    /** Raw MIDI from any device, on whichever thread it arrives: the page turner saying how it stands. */
    void handleMidi (const juce::String& deviceName, const juce::MidiMessage&);

    bool boardAnswering() const;                        // heard in the last five seconds
    int boardStatus() const noexcept                    { return status.load(); }       // pagemsg's status bits
    int boardProgram() const noexcept                   { return program.load(); }
    /** Asks the page turner to be a Bluetooth MIDI device (1), a keyboard (2) or both (3). It remembers. */
    void setBoardMode (int mode);
    /** Asks the page turner to forget the tablet it was paired with. */
    void forgetTablet();

    /** True when a message sent now has somewhere to go. */
    bool canSend() const;
    /** True when next and previous song go to Songbook Pro: always (setting "songbook") or, on automatic,
        when a tablet is there to take them (the rig's own page turner says one is connected; with another
        MIDI output, which cannot say, when that output is open). Never when there is nowhere to send. */
    bool songsGoToTablet() const;

    /** What the last turn() came to, in words. */
    juce::String lastResult() const                     { return lastLine; }

    /** One line for the screen. */
    juce::String statusLine() const;
    juce::String reportText() const;

    /** How many of each action were asked for and sent to the tablet since the app opened. */
    std::array<int, pagemsg::numActions> asked() const noexcept     { return askedFor; }
    int messagesSent() const noexcept                               { return sent; }

    juce::String stateText() const;
    void loadStateText (const juce::String&);
    static juce::File stateFile();
    void saveState() const;
    static inline std::atomic<bool> memoryOnDisk { true };

private:
    void timerCallback() override;
    void lookForOutput();
    void closeOutput();
    void send (const juce::MidiMessage&);
    void sendOwn (int controller, int value);

    Settings now;
    bool realDevices = true;
    std::unique_ptr<juce::MidiOutput> output;
    juce::String openName, openId;
    juce::uint32 lastLook = 0, openedAt = 0;
    bool askedForInputs = false;

    std::atomic<int> status { 0 }, program { 0 };
    std::atomic<juce::uint32> statusAt { 0 };
    std::atomic<bool> everAnswered { false };

    std::array<int, pagemsg::numActions> askedFor {};
    int sent = 0;
    juce::String lastLine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PageTurner)
};

} // namespace gigrig
