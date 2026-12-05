#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>

#include <array>
#include <functional>
#include <memory>

#include "BoardControls.h"
#include "PowerSense.h"

namespace gigrig
{

/** The board's own footswitches and knobs, as the controller (the Teensy, its "board" program) sends
    them: first on the plywood test board (design doc, Hardware, decided 2 Dec 2026), later in the
    enclosure. The messages are in firmware/shared/BoardControls.h. Guide: docs/bench-test.md,
    "The plywood test board".

    Each board switch is a pedal switch by a fixed table (Pedal.h, pedalSwitchForBoardSwitch): eleven
    stand on the RC-600's numbers, so the looper and the songs work unchanged, and SW 8, SW 9 and
    FX B to E are the board's own (11 to 16). What each does is the song's (Build and Effects pages).
    Checked by src/BoardSelfTest.cpp. */

/** Which pedal switch each board switch is: pedalSwitchForBoardSwitch in Pedal.h (all 17 since 2 Dec 2026). */

/** "SW 7 (bass)". */
juce::String boardSwitchName (int boardSw);

/** "ENC 5 (PA/VENUE)". */
juce::String boardEncoderName (int enc);

/** A footswitch or knob message from the board's controller (never a pedal, a song or anything to learn). */
bool isBoardControlMessage (const juce::String& deviceName, const juce::MidiMessage&);

/** A knob's push becomes a push (let go within a second) or a hold (still down at one second),
    as the ENC 5 buttons on the Mixer and Break music tabs have it. Pure logic, time passed in. */
class PushOrHold
{
public:
    static constexpr double holdMs = 1000.0;

    void down (double nowMs) noexcept                   { isDown = true; held = false; downAt = nowMs; }
    /** True when this release ends a push (not a hold). */
    bool up() noexcept                                  { const bool push = isDown && ! held; isDown = false; return push; }
    /** True once, when a push has become a hold. Call often. */
    bool poll (double nowMs) noexcept
    {
        if (! isDown || held || nowMs - downAt < holdMs)
            return false;

        held = true;
        return true;
    }

private:
    bool isDown = false, held = false;
    double downAt = 0.0;
};

/** One thing a knob did, as the window gets it (on the message thread). */
struct KnobEvent
{
    enum class Kind { turn, down, up, push, hold };

    Kind kind = Kind::turn;
    int enc = 0;            // 0 = ENC 1
    int clicks = 0;         // turn only: clockwise above 0
};

class BoardInput final : private juce::Timer
{
public:
    BoardInput();
    ~BoardInput() override;

    /** A board footswitch that stands in for an RC-600 switch went down or up: the same as a foot on that switch.
        Called on the MIDI thread, as the RC-600's own messages are. Set once, before use. */
    std::function<void (int pedalSwitch, bool isDown)> onPedalSwitch;

    /** A board footswitch with no RC-600 switch to stand in for went down. Called on the message thread. */
    std::function<void (int boardSwitch)> onOtherSwitch;

    /** A knob was turned, pushed or let go. Called on the message thread. Every knob event comes as down and up;
        a push or a hold comes as well, between them. Set once, before use. */
    std::function<void (const KnobEvent&)> onKnob;

    /** True while the board check has its page open (BoardCheck::isOn): a switch that goes down then, and its
        let-go, and every knob message, go nowhere from here, so checking a switch starts no loop. Asked on the
        MIDI thread. Set once, before use. */
    std::function<bool()> heldForCheck;

    /** Raw MIDI from any device; only the board controller's switch and knob messages are used. Any thread. */
    void handleMidi (const juce::String& deviceName, const juce::MidiMessage& message);

    /** The window says which knob jobs exist today, for the report. */
    void noteKnobLine (int enc, const juce::String& line);

    juce::String reportText() const;

private:
    void timerCallback() override;
    void knob (const KnobEvent& event);

    struct SwitchSeen   { bool down = false; int presses = 0; };
    struct KnobSeen     { bool down = false; int clockwise = 0, anticlockwise = 0, pushes = 0, holds = 0; juce::String line; };

    mutable juce::CriticalSection lock;
    std::array<SwitchSeen, gigrig::board::numSwitches> switches {};
    std::array<KnobSeen, gigrig::board::numEncoders> knobs {};
    int messages = 0;
    double lastMessageMs = 0.0;

    std::array<bool, gigrig::board::numSwitches> takenByCheck {};       // MIDI thread only: this press belongs to the board check
    int heldBack = 0;

    std::array<PushOrHold, gigrig::board::numEncoders> pushes {};       // message thread only
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BoardInput)
};

} // namespace gigrig
