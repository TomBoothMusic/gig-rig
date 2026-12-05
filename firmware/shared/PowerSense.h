// Mains or bank: how the board's controller (the Teensy) tells the app what the rig is running from
// (5 Dec 2026, Tom's ask: the Saver brightness should come on by itself on a USB bank).
//
// Like BoardControls.h, this one file is built into BOTH programs: the controller's
// (firmware/bench-test) and the app (src/Brightness.cpp). The app's self-test (part "bright")
// runs the logic below against a pretend pin, which is the only test it gets until Tom's parts
// are wired. Plain C++14 only: nothing from Arduino or JUCE. Guide: docs/brightness.md.
//
// The wire. One thin wire from the MAINS power supply's own DC output (before the point where it
// joins the bank's feed, so the bank can never lift it) through a 100 k resistor to the
// controller's pin 20, and an 18 k resistor from pin 20 to ground. With the mains supply on, the
// pin sees about a seventh of its voltage (2.5 V from 16.5 V, 2.9 V from 19 V); with it off, the
// 18 k holds the pin at nothing. The pin is only looked at as on or off, never measured, so it
// costs the kick pad's readings nothing. The 100 k also makes the wire harmless: it can pass a
// fifth of a milliamp at most, whatever touches it.
//
// One ordinary MIDI control change on channel 1, controller to app only:
//
//     CC 103 = what the rig runs from: 127 = the mains supply is on, 1 = it is off (so the rig
//              is on the bank, or the wire is not fitted). Sent when it changes, once it has
//              held still for half a second, and again every two seconds so an app that starts
//              later learns it.
//
// A board with no wire fitted says "off" for ever, which is why the app only takes notice once
// Tom has switched "Saver by itself" on (src/Brightness.*). The app decides what to do about it;
// nothing here dims anything.
//
// A controller with a program older than this never sends CC 103. A controller already loaded
// with this program keeps the number: add new CCs, never give an old one a new meaning.
//
// NOT YET RUN ON HARDWARE (5 Dec 2026).

#pragma once

#include <stdint.h>

namespace gigrig
{
namespace power
{
constexpr int channel = 1;
constexpr int ccSource = 103;
constexpr int onMains = 127;
constexpr int onBank = 1;

constexpr uint32_t steadyMillis = 500;      // a change counts once the pin has held still this long
constexpr uint32_t repeatMillis = 2000;     // and what stands is said again this often

// The two resistors, and what the pin then sees: for the guide's table and the self-test.
constexpr int topOhms = 100000, bottomOhms = 18000;
constexpr int pinMillivolts (int supplyMillivolts) noexcept     { return (int) (((int64_t) supplyMillivolts * bottomOhms) / (topOhms + bottomOhms)); }
constexpr int surelyHighMillivolts = 2310;  // a Teensy 4.1 pin reads "on" for certain from here (0.7 of its 3.3 V)
constexpr int pinMaxMillivolts = 3300;

constexpr bool isSourceMessage (int midiChannel, int number) noexcept   { return midiChannel == channel && number == ccSource; }

/** The controller's side: give it the pin and the time on every pass; it says what to send. */
struct MainsWatcher
{
    /** Returns onMains or onBank when CC 103 should be sent now, or 0. */
    int read (bool pinHigh, uint32_t nowMillis) noexcept
    {
        if (! started)
        {
            started = true;
            seen = pinHigh;
            seenSince = nowMillis;
        }
        else if (pinHigh != seen)
        {
            seen = pinHigh;
            seenSince = nowMillis;
        }

        if ((uint32_t) (nowMillis - seenSince) < steadyMillis)
            return 0;                       // still settling (a plug going in bounces)

        const int value = seen ? onMains : onBank;

        if (value != said || (uint32_t) (nowMillis - saidAt) >= repeatMillis)
        {
            said = value;
            saidAt = nowMillis;
            return value;
        }

        return 0;
    }

    bool started = false, seen = false;
    uint32_t seenSince = 0, saidAt = 0;
    int said = 0;
};

} // namespace power
} // namespace gigrig
