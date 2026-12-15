// Dimming the board's screens for night gigs (5 Dec 2026, Tom's ask): what the app tells the
// board's controller (the Teensy), and the controller's own sums for it.
//
// Like BoardControls.h, this one file is built into BOTH programs: the controller's
// (firmware/bench-test) and the app (src/Brightness.cpp, src/SwitchScreens.cpp). The app's
// self-test (part "bright") checks every sum below, which is the only test they get until Tom's
// parts are wired. Plain C++14 only: nothing from Arduino or JUCE. Guide: docs/brightness.md.
//
// Three ordinary MIDI control changes on channel 1, app to controller only. Each carries a level
// from 1 (as dim as it goes) to 127 (full); 0 is taken as 1, so no message can switch a screen
// fully off:
//
//     CC 100 = the 18 small screens' backlight: the controller's pin 6 switches their shared
//              3.3 V backlight feed on and off very fast through a transistor (board build only;
//              BoardPins.h, switchBacklight). With no transistor fitted the pin moves nothing.
//     CC 101 = the main screen's dimming wire, for a screen whose driver board has a PWM input:
//              the controller's pin 7 (board build only; BoardPins.h, mainScreenDim).
//     CC 102 = the small screens' picture: the controller darkens every dot it sends. This needs
//              no wire at all, so it works on the bench and on a board without the transistor.
//              (A darkened picture still has its backlight fully on behind it: black glows a
//              little, and no power is saved. The backlight wire is the proper dimmer.)
//
// Which of the three is used, and how bright, is decided in the app (src/Brightness.*), never
// here. The controller starts at full on all three and keeps the last level it was told until
// its power goes: an app that restarts mid-gig says the level again, and a screen never goes
// dark because the computer went quiet.
//
// A controller with a program older than this takes no notice of these numbers. A controller
// already loaded with this program keeps them: add new CCs, never give an old one a new meaning.
//
// NOT YET RUN ON HARDWARE (5 Dec 2026).

#pragma once

#include <stdint.h>

namespace gigrig
{
namespace dimmer
{
constexpr int channel = 1;
constexpr int ccSwitchBacklight = 100;
constexpr int ccMainScreen = 101;
constexpr int ccSwitchPicture = 102;

constexpr int full = 127;               // the level of a screen at its brightest
constexpr int lowest = 1;

// The brightness Tom sets is "how bright it looks", 10 to 100. An eye does not see light evenly:
// a screen giving a quarter of its light looks about half as bright. So the light asked of a
// backlight is the square of the setting (50 = a quarter of the light, 30 = 9%, 10 = 1%), and a
// darkened picture is scaled straight by the setting, because the screen itself squares it
// (near enough) on the way to light. The two ways then look alike at the same number.
constexpr int minPercent = 10;
constexpr int maxPercent = 100;

constexpr int clampPercent (int percent) noexcept   { return percent < minPercent ? minPercent : percent > maxPercent ? maxPercent : percent; }
constexpr int clampLevel (int level) noexcept       { return level < lowest ? lowest : level > full ? full : level; }

/** The level a setting travels as: 100 = 127, 10 = 13. */
constexpr int levelForPercent (int percent) noexcept { return clampLevel ((clampPercent (percent) * full + 50) / 100); }
constexpr int percentForLevel (int level) noexcept   { return (clampLevel (level) * 100 + full / 2) / full; }

/** How much of a backlight's light a setting asks for, in hundredths of a percent (100 = 10000, 30 = 900, 10 = 100). */
constexpr int lightForPercent (int percent) noexcept { return clampPercent (percent) * clampPercent (percent); }

// The controller's pins switch 4096 steps to a cycle.
constexpr int pwmBits = 12;
constexpr int pwmTop = 4095;

/** How long in each cycle a backlight is on, 1 to 4095, for a level: the square, never quite off, full at 127. */
constexpr int duty (int level) noexcept
{
    return clampLevel (level) >= full ? pwmTop
         : (clampLevel (level) * clampLevel (level) * pwmTop) / (full * full) < 1 ? 1
         : (clampLevel (level) * clampLevel (level) * pwmTop) / (full * full);
}

/** What the pin is given. lowIsBright: the transistor is one that conducts while its pin is low (BoardPins.h says which). */
constexpr int pinValue (int level, bool lowIsBright) noexcept   { return lowIsBright ? pwmTop - duty (level) : duty (level); }

/** For a driver board that dims by how FAST its input switches rather than how long it is on (the Newhaven 10.1 inch,
    Newhaven's engineer 9 Dec 2026: 200 times a second is dim, 2000 bright): the speed for a level, between the two,
    following the same square as duty () so a setting looks the same either way. Never below slowHz, full at fastHz. */
constexpr int dimSpeed (int level, int slowHz, int fastHz) noexcept
{
    return slowHz + (int) (((long long) (duty (level) - 1) * (fastHz - slowHz)) / (pwmTop - 1));
}

/** One dot of a picture (5 bits red, 6 green, 5 blue) darkened to a level. Full leaves it exactly as it was. */
constexpr uint16_t darkened (uint16_t colour, int level) noexcept
{
    return clampLevel (level) >= full ? colour
         : (uint16_t) (((((colour >> 11) & 31) * clampLevel (level) + full / 2) / full) << 11
                     | ((((colour >> 5) & 63) * clampLevel (level) + full / 2) / full) << 5
                     | (((colour & 31) * clampLevel (level) + full / 2) / full));
}

constexpr bool isDimmerMessage (int midiChannel, int number) noexcept
{
    return midiChannel == channel && (number == ccSwitchBacklight || number == ccMainScreen || number == ccSwitchPicture);
}

/** The controller's side: the three levels as last told. */
struct Levels
{
    int switchBacklight = full, mainScreen = full, switchPicture = full;

    /** Takes one message. Returns the number of the CC that changed a level, or 0. */
    int take (int midiChannel, int number, int value) noexcept
    {
        if (! isDimmerMessage (midiChannel, number))
            return 0;

        int& held = number == ccSwitchBacklight ? switchBacklight : number == ccMainScreen ? mainScreen : switchPicture;
        const int level = clampLevel (value);

        if (held == level)
            return 0;

        held = level;
        return number;
    }
};

} // namespace dimmer
} // namespace gigrig
