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
//
// THE BATTERY WIRE (25 Dec 2026, Tom's ask; docs/brightness.md, "The battery"). A second thin wire, from the battery
// pack (a 4S lithium pack: 16.8 V full, about 12 V flat) through the SAME two resistors, 100 k and 18 k, to pin 23,
// with a 100 nF capacitor across the 18 k. Both dividers sit in the base, so only the low pin voltages cross the lid's
// plug (P23 POWER SENSE on the switch board: pin 1 mains, pin 2 battery, pin 3 ground). Pin 23 is MEASURED (16.8 V
// gives 2.56 V; 20 V would give 3.05 V, still under the pin's 3.3 V). The 118 k draws about a seventh of a milliamp
// from the pack, which is nothing beside the rig, but would empty a stored pack in about a year: unplug it to store.
//
//     CC 104 = the pack's voltage: 1 to 127 = 8.0 V + value tenths of a volt (9.0 V to 18.5 V is all it ever says),
//              0 = no battery (no wire, the plug out, or a pin reading no pack could give). Sent once a reading has
//              held for two seconds, when it moves by 0.2 V or more, and every five seconds.
//
// "No battery" is decided on the controller: once a second the pin is read again with the Teensy's own weak pull to
// ground switched on for a moment. A pin fed by the divider hardly moves (about 13% down); a pin with nothing on it
// drops to nothing. So a loose pin never shows a battery. The app turns volts into a percentage (batteryPercent,
// below: a resting lithium cell's curve, to be tuned after a bench run with the real pack) and warns when it is low.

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

//==============================================================================
// The battery wire (25 Dec 2026).
constexpr int ccBattery = 104;
constexpr int batteryNone = 0;
constexpr int batteryCells = 4;                    // a 4S pack
constexpr int batteryTopOhms = 100000, batteryBottomOhms = 18000;
constexpr int batteryFloorMillivolts = 8000;       // value 1 = 8.1 V, 127 = 20.7 V
constexpr int batteryStepMillivolts = 100;
constexpr int batteryLowestMillivolts = 9000;      // below this, or above the highest, no 4S pack is on the wire
constexpr int batteryHighestMillivolts = 18500;
constexpr uint32_t batterySteadyMillis = 2000;     // a change between "a battery" and "none" counts once it has held this long
constexpr uint32_t batteryRepeatMillis = 5000;
constexpr int batteryLowPercent = 20, batteryVeryLowPercent = 10;

constexpr bool isBatteryMessage (int midiChannel, int number) noexcept  { return midiChannel == channel && number == ccBattery; }

/** What the pin sees from the pack, in millivolts. */
constexpr int batteryPinMillivolts (int packMillivolts) noexcept
{
    return (int) (((int64_t) packMillivolts * batteryBottomOhms) / (batteryTopOhms + batteryBottomOhms));
}

/** The pack's voltage from a 12-bit reading of the pin (3.3 V = 4095). */
constexpr int packMillivoltsFromReading (int reading) noexcept
{
    return (int) (((int64_t) reading * 3300 * (batteryTopOhms + batteryBottomOhms)) / ((int64_t) 4095 * batteryBottomOhms));
}

/** CC 104's value for a pack voltage: 0 outside what a 4S pack can be. */
constexpr int batteryValue (int packMillivolts) noexcept
{
    return packMillivolts < batteryLowestMillivolts || packMillivolts > batteryHighestMillivolts ? batteryNone
         : (packMillivolts - batteryFloorMillivolts + batteryStepMillivolts / 2) / batteryStepMillivolts;
}

/** The pack's voltage CC 104's value stands for, or 0 for none. */
constexpr int batteryMillivolts (int value) noexcept
{
    return value <= 0 || value > 127 ? 0 : batteryFloorMillivolts + value * batteryStepMillivolts;
}

/** True if the pin is fed by the divider: read with the Teensy's weak pull-down on (about 100 k), it keeps more than
    six tenths of what it reads without (a divider of 100 k and 18 k keeps about 87%); a pin with nothing on it drops. */
constexpr bool batteryWired (int freeReading, int pulledReading) noexcept
{
    return freeReading > 0 && pulledReading * 10 >= freeReading * 6;
}

/** How full the pack is, 0 to 100, from its voltage at rest: a lithium cell's usual curve, times batteryCells. Under the
    rig's load it reads a little low. To be tuned after a bench run with Tom's pack (only this table changes). */
inline int batteryPercent (int packMillivolts) noexcept
{
    struct Point { int cellMillivolts, percent; };
    static const Point curve[] = { { 3300, 0 }, { 3600, 5 }, { 3690, 10 }, { 3730, 20 }, { 3770, 30 }, { 3800, 40 }, { 3840, 50 },
                                   { 3870, 60 }, { 3950, 70 }, { 4020, 80 }, { 4110, 90 }, { 4200, 100 } };
    const int n = (int) (sizeof (curve) / sizeof (curve[0]));
    const int cell = packMillivolts / batteryCells;

    if (cell <= curve[0].cellMillivolts)
        return 0;

    for (int i = 1; i < n; ++i)
        if (cell <= curve[i].cellMillivolts)
        {
            const Point a = curve[i - 1], b = curve[i];
            return a.percent + ((cell - a.cellMillivolts) * (b.percent - a.percent) + (b.cellMillivolts - a.cellMillivolts) / 2) / (b.cellMillivolts - a.cellMillivolts);
        }

    return 100;
}

/** The controller's side: once a second, the steadied reading of pin 23 and one taken with the pull-down on. Says what to send. */
struct BatteryWatcher
{
    /** Returns the value to send as CC 104 now (0 = no battery), or -1 for nothing. */
    int read (int freeReading, int pulledReading, uint32_t nowMillis) noexcept
    {
        const int value = batteryWired (freeReading, pulledReading) ? batteryValue (packMillivoltsFromReading (freeReading)) : batteryNone;

        if (! started || (value == batteryNone) != (seen == batteryNone))
            seenSince = nowMillis;              // "a battery" against "none": start the wait again

        started = true;
        seen = value;

        if ((uint32_t) (nowMillis - seenSince) < batterySteadyMillis)
            return -1;

        const int moved = value > said ? value - said : said - value;

        if (said < 0 || (value == batteryNone) != (said == batteryNone) || moved >= 2 || (uint32_t) (nowMillis - saidAt) >= batteryRepeatMillis)
        {
            said = value;
            saidAt = nowMillis;
            return value;
        }

        return -1;
    }

    bool started = false;
    int seen = batteryNone, said = -1;
    uint32_t seenSince = 0, saidAt = 0;
};

} // namespace power
} // namespace gigrig
