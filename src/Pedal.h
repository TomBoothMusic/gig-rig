#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <array>
#include <atomic>
#include <functional>

namespace gigrig
{

/** The RC-600 as a foot controller. In its MIDI CTRL memory (slot 65) the nine
    switches send CC 20 to 28 on channel 1 and the external footswitches CTL3
    and CTL4 send CC 29 and 30: value 127 on press, 0 on release. */
constexpr int numPedalSwitches = 11;    // 0 to 8 = switches 1 to 9, 9 = CTL3, 10 = CTL4
constexpr int firstPedalCC = 20;
constexpr int pedalChannel = 1;

/** "Switch 3", "CTL4". */
juce::String pedalSwitchName (int sw);

/** What the switch is for in the MIDI CTRL memory: "track", "bank", "undo / redo"... */
juce::String pedalSwitchRole (int sw);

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
