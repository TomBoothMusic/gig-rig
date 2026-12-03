// What the board's controller (the Teensy) tells the app about its footswitches and knobs, and the
// controller's own logic for reading them.
//
// Like PadMessages.h, this one file is built into BOTH programs: the controller's
// (firmware/bench-test, its "board" build) and the app (src/BoardInput.cpp). The app's self-test
// runs the switch and knob logic below against pretend contacts, which is the only test it gets
// until Tom's test board is wired. Plain C++ only: nothing from Arduino or JUCE.
//
// Everything travels as ordinary MIDI over the controller's USB lead, on channel 1:
//
//   Controller to app:
//     CC 40 to 57 = footswitch 1 to 18: 127 when it goes down, 0 when it comes up (18, PAGE, added 2 Dec 2026)
//     CC 60 to 65 = ENC 1 to ENC 6 turned: 64 + clicks (65 = one click clockwise, 63 = one back)
//     CC 70 to 75 = ENC 1 to ENC 6 pushed: 127 when it goes down, 0 when it comes up
//
//   The board check (added 4 Dec 2026; docs/bench-test.md, "The board check"):
//   App to controller:
//     CC 80 = "say how the board stands" (any value)
//   Controller to app, in answer, all twelve in one go:
//     CC 81 to 84 = the contacts that are closed right now, seven to a message: footswitch 1 to 18,
//                   then the pushes of ENC 1 to 6
//     CC 85 = 1 if the footswitch chip (MCP23017) is answering, + 2 if it has stopped answering
//             at least once since the last answer
//     CC 86 / CC 87 = the lowest reading on the kick pad's pin since the last answer (upper part,
//                     lower part; see checkHigh), CC 88 / CC 89 = the highest
//     CC 91 / CC 92 = the screens' 3.3 V as the sense wire reads it (upper part, lower part): half the
//                     voltage, 0 to 4095 for 0 to the Teensy's own 3.3 V; near 0 with no wire fitted
//     CC 90 = the number of this answer's kind (checkProgram), sent last; the answer is whole when it lands
//   A controller with a program older than this says nothing to CC 80, which is how the app knows.
//
// Footswitch numbers are the design doc's (Control, the mock-up): 1 to 6 the front row (the
// tracks), 7 to 12 the middle row, 13 to 17 the back row, and 18 the back row's PAGE switch (where it sits
// in that row is Tom's call). ENC 1 to 6 are MAIN, MON 1, MON 2,
// SONG, PA/VENUE and ADJUST. What each one does is decided in the app, never here.
//
// A controller already loaded with this program keeps these numbers: add new CCs, never give an
// old one a new meaning.

#pragma once

#include <stdint.h>

namespace gigrig
{
namespace board
{
constexpr int channel = 1;
constexpr int numSwitches = 18;
constexpr int numEncoders = 6;

constexpr int firstSwitchCC = 40;       // 40 to 57
constexpr int firstTurnCC = 60;         // 60 to 65
constexpr int firstPushCC = 70;         // 70 to 75
constexpr int turnCentre = 64;

constexpr int program = 3;              // the screens' program number in its board build (2 = the bench build)

//==============================================================================
/** One MIDI control change, as both programs see it. */
struct Message
{
    int number = 0, value = 0;
};

inline Message switchMessage (int sw, bool down) noexcept       { return { firstSwitchCC + sw, down ? 127 : 0 }; }
inline Message pushMessage (int enc, bool down) noexcept        { return { firstPushCC + enc, down ? 127 : 0 }; }

/** Clicks beyond what one message carries are left for the next one. */
inline int clicksInOneMessage (int clicks) noexcept             { return clicks > 63 ? 63 : clicks < -63 ? -63 : clicks; }

inline Message turnMessage (int enc, int clicks) noexcept       { return { firstTurnCC + enc, turnCentre + clicksInOneMessage (clicks) }; }

/** What a message from the controller means, worked out by the app. */
struct Event
{
    enum Kind { none, switchDown, switchUp, turn, pushDown, pushUp };

    Kind kind = none;
    int index = 0;          // the switch (0 = footswitch 1) or encoder (0 = ENC 1)
    int clicks = 0;         // turn only: clockwise above 0
};

inline Event decode (int midiChannel, int number, int value) noexcept
{
    Event e;

    if (midiChannel != channel)
        return e;

    if (number >= firstSwitchCC && number < firstSwitchCC + numSwitches)
    {
        e.kind = value >= 64 ? Event::switchDown : Event::switchUp;
        e.index = number - firstSwitchCC;
    }
    else if (number >= firstTurnCC && number < firstTurnCC + numEncoders && value != turnCentre)
    {
        e.kind = Event::turn;
        e.index = number - firstTurnCC;
        e.clicks = value - turnCentre;
    }
    else if (number >= firstPushCC && number < firstPushCC + numEncoders)
    {
        e.kind = value >= 64 ? Event::pushDown : Event::pushUp;
        e.index = number - firstPushCC;
    }

    return e;
}

//==============================================================================
// The board check: how the board stands, when the app asks (see the top of this file).

constexpr int ccCheckAsk = 80;
constexpr int firstCheckClosedCC = 81;  // 81 to 84
constexpr int ccCheckChip = 85;
constexpr int ccCheckPadLowHigh = 86, ccCheckPadLowLow = 87;
constexpr int ccCheckPadHighHigh = 88, ccCheckPadHighLow = 89;
constexpr int ccCheckEnd = 90;                      // sent last, whatever its number
constexpr int ccCheckSenseHigh = 91, ccCheckSenseLow = 92;
constexpr int ccCheckLast = 92;
constexpr int checkProgram = 1;
constexpr int numCheckMessages = 12;
constexpr int numContacts = numSwitches + numEncoders;      // footswitches first, then the knobs' pushes

/** A reading of the pad's pin, 0 to 4095, as the two parts a pair of CCs carries. */
inline int checkHigh (int reading) noexcept                 { return (reading >> 6) & 63; }
inline int checkLow (int reading) noexcept                  { return reading & 63; }
inline int checkJoin (int high, int low) noexcept           { return ((high & 63) << 6) | (low & 63); }

/** True for any message of the board check, either way. */
inline bool isCheckMessage (int midiChannel, int number) noexcept
{
    return midiChannel == channel && number >= ccCheckAsk && number <= ccCheckLast;
}

/** How the board stands at one moment, as the controller tells it. */
struct Checkup
{
    uint32_t closed = 0;                // bit 0 = footswitch 1 ... bit 17 = footswitch 18, bit 18 = ENC 1's push ... bit 23 = ENC 6's
    bool chipAnswering = false;         // the MCP23017 that reads footswitches 1 to 16
    bool chipDropped = false;           // it stopped answering at least once since the last answer
    int padLowest = 0, padHighest = 0;  // the pad's pin since the last answer, 0 to 4095
    int sense = 0;                      // the sense wire's pin, 0 to 4095: half the screens' 3.3 V against the Teensy's own 3.3 V
    int program = 0;

    bool isClosed (int contact) const noexcept              { return (closed & (1u << contact)) != 0; }

    /** The controller's answer: numCheckMessages messages into out. */
    int messages (Message* out) const noexcept
    {
        int n = 0;

        for (int i = 0; i < 4; ++i)
            out[n++] = { firstCheckClosedCC + i, (int) ((closed >> (7 * i)) & 127u) };

        out[n++] = { ccCheckChip, (chipAnswering ? 1 : 0) | (chipDropped ? 2 : 0) };
        out[n++] = { ccCheckPadLowHigh, checkHigh (padLowest) };
        out[n++] = { ccCheckPadLowLow, checkLow (padLowest) };
        out[n++] = { ccCheckPadHighHigh, checkHigh (padHighest) };
        out[n++] = { ccCheckPadHighLow, checkLow (padHighest) };
        out[n++] = { ccCheckSenseHigh, checkHigh (sense) };
        out[n++] = { ccCheckSenseLow, checkLow (sense) };
        out[n++] = { ccCheckEnd, checkProgram };
        return n;
    }
};

/** The app's side: takes the answer's messages as they arrive and hands over a Checkup when one is whole. */
class CheckupReader
{
public:
    /** True when this message completed an answer, which is then in whole. */
    bool take (int midiChannel, int number, int value, Checkup& whole) noexcept
    {
        if (! isCheckMessage (midiChannel, number) || number == ccCheckAsk)
            return false;

        if (number >= firstCheckClosedCC && number < firstCheckClosedCC + 4)
        {
            const int shift = 7 * (number - firstCheckClosedCC);
            part.closed = (part.closed & ~(127u << shift)) | ((uint32_t) (value & 127) << shift);
            got |= 1 << (number - firstCheckClosedCC);
        }
        else if (number == ccCheckChip)         { part.chipAnswering = (value & 1) != 0; part.chipDropped = (value & 2) != 0; got |= 16; }
        else if (number == ccCheckPadLowHigh)   { lowHigh = value; got |= 32; }
        else if (number == ccCheckPadLowLow)    { part.padLowest = checkJoin (lowHigh, value); got |= 64; }
        else if (number == ccCheckPadHighHigh)  { highHigh = value; got |= 128; }
        else if (number == ccCheckPadHighLow)   { part.padHighest = checkJoin (highHigh, value); got |= 256; }
        else if (number == ccCheckSenseHigh)    { senseHigh = value; got |= 512; }
        else if (number == ccCheckSenseLow)     { part.sense = checkJoin (senseHigh, value); got |= 1024; }
        else if (number == ccCheckEnd)
        {
            const bool all = got == 2047;        // an answer with a piece missing is thrown away, never half believed
            got = 0;

            if (! all)
                return false;

            part.program = value;
            whole = part;
            return true;
        }

        return false;
    }

private:
    Checkup part;
    int got = 0, lowHigh = 0, highHigh = 0, senseHigh = 0;
};

//==============================================================================
/** One switch contact (a footswitch, or an encoder's push), read every millisecond or so.

    A press is reported as soon as two readings in a row agree, because a looper cannot wait:
    about 2 ms after the contact closes. After any change the contact is left alone for
    settleMillis, so the bounce of a metal contact (a few milliseconds) is never seen as more
    presses. A single stray reading (a spike picked up from a screen wire) is never a press. */
class Debouncer
{
public:
    static constexpr int agreeReads = 2;
    static constexpr uint32_t settleMillis = 25;

    enum Change { nothing = 0, wentDown = 1, cameUp = -1 };

    /** closed = the contact is made (the pin reads low). nowMillis may wrap round. */
    Change read (bool closed, uint32_t nowMillis) noexcept
    {
        if (closed == down)
        {
            differing = 0;
            return nothing;
        }

        if (differing < agreeReads)
            ++differing;

        if (differing < agreeReads || (started && (uint32_t) (nowMillis - changedAt) < settleMillis))
            return nothing;

        down = closed;
        changedAt = nowMillis;
        started = true;
        differing = 0;
        return closed ? wentDown : cameUp;
    }

    bool isDown() const noexcept                { return down; }

private:
    bool down = false, started = false;
    int differing = 0;
    uint32_t changedAt = 0;
};

//==============================================================================
/** One encoder's two contacts (A and B), read thousands of times a second.

    Each click of the knobs in the parts list (Bourns PEC11R, 24 clicks a turn) is one whole
    cycle of the two contacts, which come to rest open at the click (both pins read high). The
    contacts are followed through their four states and a click is counted only when they come to
    rest having gone at least half way round: contact bounce, which flips one contact back and
    forth, adds and takes away the same amount and so never makes a click. */
class Quadrature
{
public:
    /** a and b = the pins read high (contact open). Returns the clicks made by this reading:
        +1 clockwise, -1 anticlockwise, usually 0. Which way is "clockwise" depends on which of
        the two wires went to A: swapping them turns it round. */
    int read (bool a, bool b) noexcept
    {
        const int now = (a ? 2 : 0) | (b ? 1 : 0);

        if (now == last)
            return 0;

        // From each state to each next one: +1 a step forward, -1 a step back, 0 a jump of two
        // (a reading missed), which counts nothing either way.
        static constexpr int8_t steps[16] = {  0, -1, +1,  0,
                                              +1,  0,  0, -1,
                                              -1,  0,  0, +1,
                                               0, +1, -1,  0 };
        travelled += steps[(last << 2) | now];
        last = now;

        if (now != restState)
            return 0;

        const int click = travelled >= 2 ? 1 : travelled <= -2 ? -1 : 0;
        travelled = 0;
        return click;
    }

private:
    static constexpr int restState = 3;     // both contacts open
    int last = restState, travelled = 0;
};

} // namespace board
} // namespace gigrig
