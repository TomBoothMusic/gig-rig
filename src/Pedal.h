#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <array>
#include <atomic>
#include <functional>

namespace gigrig
{

/** The rig's footswitches, as the looper, the effects and the songs number them.

    0 to 10 are the RC-600's: in its MIDI CTRL memory (slot 65) the nine switches send CC 20 to 28
    on channel 1 and the external footswitches CTL3 and CTL4 send CC 29 and 30: value 127 on press,
    0 on release. 11 to 16 (2 Dec 2026) are the board's switches that the RC-600 has no switch for:
    SW 8 tuner, SW 9 tap tempo and SW 14 to 17 (FX B to E); 17 (the same night) is SW 18, PAGE. The board's other eleven switches stand
    on the RC-600's numbers (boardSwitchFor below), so a song works the same from either pedal.
    These numbers are saved in song files (as the words of pedalSwitchWords): never renumber, only add. */
constexpr int numPedalSwitches = 18;    // 0 to 8 = switches 1 to 9, 9 = CTL3, 10 = CTL4, 11 to 17 the board's own
constexpr int numRc600Switches = 11;    // the ones the RC-600 can press
constexpr int tunerSwitch = 11;         // board SW 8: the tuner, unless the song's effects take it
constexpr int tapSwitch = 12;           // board SW 9: tap tempo, unless the song's effects take it
constexpr int pageSwitch = 17;          // board SW 18 (2 Dec 2026, Tom's idea): PAGE, a modifier (PageModifier below)
constexpr int previousSongSwitch = 15;  // FX D: previous song while PAGE is held
constexpr int nextSongSwitch = 16;      // FX E: next song while PAGE is held
constexpr int firstPedalCC = 20;
constexpr int pedalChannel = 1;
constexpr int numBoardSwitches = 18;    // the board's footswitches, SW 1 to SW 18 (firmware/shared/BoardControls.h)

/** True once the board's controller has sent a switch or knob since the app opened (BoardInput sets it), so the
    phone and tablet draw the board's three rows of switches rather than the RC-600's (RemoteApi, "board"). */
inline std::atomic<bool> boardControllerHeard { false };

/** "Switch 3", "CTL4", "SW 8 Tuner", "FX B". */
juce::String pedalSwitchName (int sw);

/** What the switch is for in the MIDI CTRL memory: "track", "bank", "undo / redo"... */
juce::String pedalSwitchRole (int sw);

/** The words a song file uses for a switch: "3", "CTL3", "TUNER", "TAP", "FX B" to "FX E".
    SAVED ON TOM'S DISK: never change one, only add. */
juce::String pedalSwitchWords (int sw);
/** Back from those words (any case, spaces ignored; "BASS" and "FX A" are read as CTL3 and CTL4,
    the board switches that stand on them). -1 for words that name no switch. */
int pedalSwitchFromWords (const juce::String& words);

/** The board's layout (design doc, Control, Tom's order of 19 Nov 2026): front row SW 1 to 6 the
    tracks; middle row SW 7 bass, SW 8 tuner, SW 9 tap, SW 10 bank, SW 11 undo, SW 12 all start/stop;
    back row SW 13 to 17 FX A to E. The pedal switch a board switch (0 = SW 1) is, or -1. */
int pedalSwitchForBoardSwitch (int boardSw) noexcept;
/** The other way: the board switch (0 = SW 1) a pedal switch sits under. Every pedal switch has one. */
int boardSwitchForPedalSwitch (int sw) noexcept;

/** The switch a CC number belongs to, or -1. */
int pedalSwitchForCC (int channel, int controller) noexcept;

/** One thing a foot did. A press is reported the instant the switch goes down,
    because a looper cannot wait to see what the foot does next. */
struct PedalEvent
{
    enum class Kind { down, up, hold };

    Kind kind = Kind::down;
    int sw = 0;
    bool isDouble = false;      // down only: the second press of a double-press
    bool linksOnly = false;     // down only: the effects took this switch, so the looper does only the
                                // switch's linked actions (its combo), never its own (Tom, 1 Dec 2026).
                                // Kept beside isDouble so a PedalEvent stays 24 bytes.
    double seconds = 0.0;       // when it happened, on the decoder's clock
};

/** The board's PAGE switch (SW 18, Tom's idea of 2 Dec 2026, design doc Control): a page turner for Songbook Pro and a
    modifier. Pure logic with the time passed in, checked by src/BoardSelfTest.cpp.
      - Tapped (let go within holdSeconds, nothing else pressed): page down.
      - Held alone for holdSeconds or more and let go: page up.
      - While it is down, FX D is previous song and FX E next song, and nothing else hears them (their effects and
        combos are left alone, so a song change never also switches an effect). PAGE then does no page turn.
    Every other switch, and FX D and E without PAGE, pass straight through. What it asks for is carried out by the page turner
    (PageTurner.h, 3 Dec 2026): pages and songs go to Songbook Pro on the tablet, or, with no tablet, songs step the
    rig's own list. */
class PageModifier
{
public:
    enum class Does { pass, swallow, previousSong, nextSong, pageDown, pageUp };
    static constexpr double holdSeconds = 0.5;

    Does event (const PedalEvent& e) noexcept
    {
        if (e.sw == pageSwitch)
        {
            if (e.kind == PedalEvent::Kind::down)       { pageDown = true; usedAsModifier = false; downAt = e.seconds; return Does::swallow; }
            if (e.kind == PedalEvent::Kind::hold || ! pageDown)  return Does::swallow;

            pageDown = false;
            if (usedAsModifier)                          return Does::swallow;
            return count (e.seconds - downAt >= holdSeconds ? Does::pageUp : Does::pageDown);
        }

        if (e.sw == previousSongSwitch || e.sw == nextSongSwitch)
        {
            auto& taken = takenBy[e.sw == nextSongSwitch ? 1 : 0];

            if (e.kind == PedalEvent::Kind::down && pageDown)
            {
                usedAsModifier = true;
                taken = true;
                return count (e.sw == nextSongSwitch ? Does::nextSong : Does::previousSong);
            }

            if (taken)
            {
                if (e.kind == PedalEvent::Kind::up)
                    taken = false;
                return Does::swallow;           // its hold and release stay with PAGE too
            }
        }

        return Does::pass;
    }

    bool isHeld() const noexcept                    { return pageDown; }
    void forget() noexcept                          { pageDown = usedAsModifier = false; takenBy = {}; }

    /** How many of each it has done since the app opened: previous, next, page down, page up. */
    std::array<int, 4> counts() const noexcept      { return made; }

private:
    Does count (Does d) noexcept
    {
        if (d == Does::previousSong) ++made[0];
        if (d == Does::nextSong)     ++made[1];
        if (d == Does::pageDown)     ++made[2];
        if (d == Does::pageUp)       ++made[3];
        return d;
    }

    bool pageDown = false, usedAsModifier = false;
    double downAt = 0.0;
    std::array<bool, 2> takenBy {};
    std::array<int, 4> made {};
};

/** Turns presses and releases into press, hold and double-press. Pure logic
    with the time passed in, so the automatic builds can check it. */
class GestureDecoder
{
public:
    /** The RC-600 manual gives a hold as "two seconds or longer". */
    static constexpr double holdSeconds = 2.0;

    void setDoubleWindow (double seconds) noexcept      { doubleWindow = seconds; }
    double getDoubleWindow() const noexcept             { return doubleWindow; }

    /** Each returns true and fills `event` if something should be reported.
        A press of a switch that is already down (the same message arriving
        on two MIDI ports) is ignored. */
    bool press (int sw, double now, PedalEvent& event) noexcept;
    bool release (int sw, double now, PedalEvent& event) noexcept;

    /** Call often. Reports each switch that has now been held for two seconds, once. */
    int pollHolds (double now, PedalEvent* events, int maxEvents) noexcept;

    bool isDown (int sw) const noexcept                 { return state[(size_t) sw].down; }

private:
    struct SwitchState
    {
        bool down = false, holdSent = false, lastWasDouble = false;
        double downAt = -1.0e9;
    };

    std::array<SwitchState, numPedalSwitches> state {};
    double doubleWindow = 0.4;
};

/** The Switches pages (Tom, 1 Dec 2026): while one is open on a screen, a foot on a switch only picks
    that switch to edit. Its press, hold and release go nowhere else (no loop starts, no effect switches),
    so editing a song never sets it playing. The screen asks again every second; if it stops asking
    (closed, frozen, out of Wi-Fi) the feet play again within leaseSeconds by themselves.
    A press taken here keeps its hold and release here too, even if picking ends before the foot
    comes up, and a press that went to the looper keeps its release there. Pure logic, time passed in. */
class SwitchPicking
{
public:
    static constexpr double leaseSeconds = 3.0;

    void set (bool on, double now) noexcept             { until = on ? now + leaseSeconds : -1.0; }
    bool active (double now) const noexcept             { return now < until; }

    /** True when the event should go on to the looper and effects as usual. */
    bool admit (const PedalEvent& event, double now) noexcept
    {
        if (event.sw < 0 || event.sw >= numPedalSwitches)
            return true;

        auto& taken = held[(size_t) event.sw];

        if (event.kind == PedalEvent::Kind::down)
        {
            taken = active (now);
            if (taken)
                ++picked;
            return ! taken;
        }

        const bool pass = ! taken;
        if (event.kind == PedalEvent::Kind::up)
            taken = false;
        return pass;
    }

    int pickedCount() const noexcept                    { return picked; }

private:
    double until = -1.0;
    std::array<bool, numPedalSwitches> held {};
    int picked = 0;
};

/** What has been seen from each switch since the last reset: the stage 2 checklist. */
struct PedalSeen
{
    bool down = false;          // held right now
    int presses = 0, releases = 0, holds = 0, doubles = 0;
};

/** Receives the RC-600's MIDI (and clicks on the on-screen switches), decodes
    the gestures and hands them on. Safe to call from any thread except the audio thread. */
class PedalInput final : private juce::HighResolutionTimer
{
public:
    PedalInput();
    ~PedalInput() override;

    /** Called for every gesture, on whichever thread it arrived on. Set once, before use. */
    std::function<void (const PedalEvent&)> onEvent;

    /** Raw MIDI from a device. Only an RC-600's switch messages and clock are used. */
    void handleMidi (const juce::String& deviceName, const juce::MidiMessage& message);

    /** A click on an on-screen switch: the same as a foot on the real one. */
    void screenSwitch (int sw, bool isDown);

    void setDoubleWindowMs (int ms);
    int doubleWindowMs() const;

    /** True when the double-press window should track one beat of the song (the looper screen
        keeps it up to date), false when it stays at the figure chosen. */
    void setFollowBeat (bool shouldFollow) noexcept     { followBeat.store (shouldFollow); }
    bool followsBeat() const noexcept                   { return followBeat.load(); }

    /** Tell it which MIDI inputs are open, so it can say whether the RC-600 is connected. */
    void setOpenDevices (const juce::StringArray& names);
    bool rc600Connected() const;

    std::array<PedalSeen, numPedalSwitches> seen() const;

    /** The board's PAGE switch and what it does to FX D and E (the window asks it first, MainComponent). */
    PageModifier& page() noexcept                   { return pageKeys; }
    const PageModifier& page() const noexcept       { return pageKeys; }
    void resetSeen();

    /** A Switches page is open (true, asked again every second) or was left (false): see SwitchPicking. */
    void pickSwitches (bool on);
    bool pickingSwitches() const;

    /** Counts since the last resetCounts(): for the glitch check with the RC-600 on USB. */
    void resetCounts();

    /** Gesture lines that arrived since the last call, oldest first. */
    juce::StringArray takeLines();

    /** One gesture in words: "Switch 3 (track): double-press". */
    static juce::String describe (const PedalEvent& event, double heldSeconds);

    /** The stage 2 part of the report. */
    juce::String reportText() const;

private:
    void hiResTimerCallback() override;
    void dispatch (const PedalEvent& event);
    double now() const;

    mutable juce::CriticalSection lock;
    GestureDecoder decoder;
    SwitchPicking picking;
    PageModifier pageKeys;
    std::array<PedalSeen, numPedalSwitches> seenSwitches {};
    std::array<double, numPedalSwitches> downAt {};
    juce::StringArray pending;
    bool connected = false;
    std::atomic<bool> followBeat { true };
    int switchMessages = 0, otherChannelMessages = 0;
    juce::int64 clockTicks = 0;
    double lastClockAt = -1.0e9;
    juce::Time countsSince;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalInput)
};

} // namespace gigrig
