// Which wire goes to which pin of the board's controller (a Teensy 4.1): the one place the pin
// numbers are written down. The controller's program takes its pins from here, and the app is
// built from this file too, so the app's self-test (part "board") proves on every build that no
// pin has two jobs, that the kick pad sits on a pin that can measure a voltage, and how many pins
// are still free. The table Tom wires from is in docs/bench-test.md ("The controller's pin map")
// and on his plywood test board page: change a number here and change it in both.
//
// How the pad got its pin (Tom's decision, 28 Nov 2026). Read one pin each, 18 footswitches,
// 6 knobs and the screens' wires fill the Teensy's 42 easy pins, with nothing left for the pad.
// So footswitches 1 to 16 are read by one MCP23017 chip (since 21 Dec 2026 all but 8 and 16, below), which talks to the Teensy over two
// wires (pins 18 and 19). That hands back fourteen pins: the pad takes one that can measure a
// voltage (pin 22 since 17 Dec 2026, was 14), the sense wire, the two screen dimmers and the power sense wire have one each since, and the rest are spare.
//
// Plain C++14 with no Arduino and no JUCE, like the rest of firmware/shared.
//
// NOT YET RUN ON HARDWARE (3 Dec 2026). Before Tom has soldered anything a pin may still move.
// After that, moving one means moving a wire on his board: ask first.

#pragma once

#include "BoardControls.h"

namespace gigrig
{
namespace pins
{
constexpr int numTeensyPins = 42;       // the pins along the Teensy 4.1's two edges, 0 to 41

//==============================================================================
// The kick pad (both builds). Through its resistors and diodes, never straight to the pin.
constexpr int pad = 22;                 // marked 22 and A8 on the Teensy

/** Why 22 and not 14 (17 Dec 2026, Tom's first bench test): on pin 14, right beside the screens' clock (13),
    the pad counted a soft hit every 42 ms with nobody touching it. Each hit redraws screen 1, the redraw's clock
    makes the next "hit": a loop. Pin 22 has spare pins on both sides and is far from the screen wires.
    The pin to try next if 22 is ever disturbed too: able to measure, nothing on either side of it. */
constexpr int padSecondChoice = 16;

//==============================================================================
// The screens (both builds). The Teensy's own fast screen wires are fixed on 11, 12 and 13.
constexpr int screenData = 11;          // to every screen's SDA, and the first 74HC595's SER
constexpr int screenDataBack = 12;      // nothing is wired to it, but the Teensy keeps it for the screen wires
constexpr int screenClock = 13;         // to every screen's SCL, and every 74HC595's SRCLK
constexpr int screenDC = 9;
constexpr int screenReset = 8;
constexpr int chipLatch = 10;           // board build: the three 74HC595 chips' RCLK
constexpr int numBenchScreens = 3;
constexpr int benchScreenSelect[numBenchScreens] = { 10, 7, 6 };   // bench build: one CS wire per screen

//==============================================================================
// The sense wire (board build; Tom's go-ahead, 4 Dec 2026): lets the board check read the screens' own
// 3.3 V. Never straight to the pin: the screens' 3.3 V goes through one resistor to this pin, and a second
// resistor of the same value goes from this pin to ground, so the pin sees half (and is safe if the
// screens' supply is on while the Teensy is off). Only read while the board check is asking.
constexpr int screenSense = 40;         // marked 40 and A16 on the Teensy; 39 and 41 beside it are spare

//==============================================================================
// The screen dimmers (board build; Tom's ask, 5 Dec 2026; firmware/shared/ScreenDimmer.h, docs/brightness.md).
// Both are optional wires: with nothing on them the pins move and nothing happens.
//
// switchBacklight: the 18 small screens' BL pins leave the 3.3 V strip and go to a strip of their own,
// fed from the screens' 3.3 V through one P-channel transistor (a logic-level MOSFET: source to 3.3 V, drain
// to the BL strip). This pin goes to its gate through a 100 ohm resistor, and a 10 k resistor from the
// gate to ground holds the screens ON whenever the Teensy is off, starting or unplugged. So the pin low is
// bright, and a broken wire fails bright, never dark.
//
// mainScreenDim: for a main screen whose driver board has a dimming (PWM) input. Which way up, how fast and
// whether 3.3 V is enough for it depends on the screen bought (undecided): change the three lines below to
// suit it. Unused if the screen dims over its HDMI lead or not at all.
//
// Both pins are ones the Teensy can switch fast by itself (canPwm), on different timers, so each has its own
// speed. Both speeds are above anything an ear or the interface can hear and fast enough not to band on a
// wedding video. Pins 6 and 7 are screens 2 and 3 in the bench build, which has no dimmer wires.
constexpr int switchBacklight = 6;
constexpr int mainScreenDim = 7;
constexpr bool switchBacklightLowIsBright = true;
constexpr bool mainScreenLowIsBright = false;
constexpr float switchBacklightHz = 36621.09f;      // the Teensy 4.1's own speed for 4096 steps
constexpr float mainScreenDimHz = 20000.0f;

// The main screen Tom bought (Newhaven NHD-10.1-HDMI-A-RSXP-CTU, 11 Dec 2026) dims by SPEED on its PWM terminal (CN6):
// 200 times a second dim, 2000 bright (Newhaven's engineer, 9 Dec 2026), so the pin runs at half on, half off and the
// speed is what changes (ScreenDimmer.h, dimSpeed). Whether 3.3 V from the Teensy is enough for that terminal is not
// known yet: see docs/brightness.md, "The Newhaven 10.1 inch". false = dim by how long it is on, at mainScreenDimHz.
constexpr bool mainScreenDimsBySpeed = true;
constexpr int mainScreenSlowHz = 200;
constexpr int mainScreenFastHz = 2000;

//==============================================================================
// The power sense wire (board build; Tom's ask, 5 Dec 2026; firmware/shared/PowerSense.h, docs/brightness.md):
// tells the app whether the mains supply is on, so the Saver brightness can come on by itself on a USB bank.
// Never straight to the pin: the mains supply's DC output goes through a 100 k resistor to this pin, and an
// 18 k resistor goes from this pin to ground. Only looked at as on or off (no measuring), so any spare pin
// would do; this one is well away from the kick pad's. An optional wire: with nothing on it the pin reads off.
constexpr int powerSense = 20;

//==============================================================================
// The footswitches (board build). Fourteen are on the MCP23017: switch 1 to 7 on its GPA0 to GPA6,
// switch 9 to 15 on GPB0 to GPB6, its address pins left as they come (address 0x20). Its GPA7 and GPB7
// are never inputs (21 Dec 2026): the chip's maker says a read can be corrupted while one of those two
// changes, so the program makes them outputs and switches 8 and 16 go straight to the Teensy, as 17 and 18 do.
constexpr int switchChipData = 18;      // SDA: the Teensy's two-wire pins are fixed on 18 and 19
constexpr int switchChipClock = 19;     // SCL
constexpr int switchChipAddress = 0x20;
constexpr int switchesOnChip = 14;
constexpr int switch8 = 14;             // straight to the Teensy (was the chip's GPA7 until 21 Dec 2026)
constexpr int switch16 = 35;            // straight to the Teensy (was the chip's GPB7 until 21 Dec 2026)
constexpr int switch17 = 33;            // FX E, straight to the Teensy
constexpr int switch18 = 34;            // PAGE, straight to the Teensy

/** The bit of the chip's two ports (0 to 6 = GPA0 to GPA6, 8 to 14 = GPB0 to GPB6) a footswitch (0 = switch 1) is on, or -1. */
constexpr int switchChipBit (int sw)
{
    return (sw >= 0 && sw <= 6) || (sw >= 8 && sw <= 14) ? sw : -1;
}

/** The Teensy pin a footswitch (0 = switch 1) is wired to, or -1 if it is on the chip. */
constexpr int switchTeensyPin (int sw)
{
    return sw == 7 ? switch8 : sw == 15 ? switch16 : sw == 16 ? switch17 : sw == 17 ? switch18 : -1;
}

//==============================================================================
// The knobs (board build): ENC 1 to 6 are MAIN, MON 1, MON 2, SONG, PA/VENUE, ADJUST.
struct Knob { int a, b, push; };
constexpr Knob knobs[board::numEncoders] = { { 0, 1, 2 }, { 3, 4, 5 }, { 24, 25, 26 }, { 27, 28, 29 }, { 30, 31, 32 }, { 36, 37, 38 } };

//==============================================================================
// The checks. Everything below only reads the numbers above.

/** True for the pins of a Teensy 4.1 that can measure a voltage (marked A0 to A17). */
constexpr bool canMeasure (int pin)
{
    return (pin >= 14 && pin <= 27) || (pin >= 38 && pin <= 41);
}

/** True for the pins of a Teensy 4.1 that can switch on and off fast by themselves (PWM). */
constexpr bool canPwm (int pin)
{
    return (pin >= 0 && pin <= 15) || pin == 18 || pin == 19 || (pin >= 22 && pin <= 25)
        || pin == 28 || pin == 29 || pin == 33 || pin == 36 || pin == 37;
}

/** How many jobs a pin has in the board build (the plywood test board and the finished board). */
constexpr int jobsOnBoard (int pin)
{
    int jobs = 0;

    jobs += pin == pad;
    jobs += pin == screenData;
    jobs += pin == screenDataBack;
    jobs += pin == screenClock;
    jobs += pin == screenDC;
    jobs += pin == screenReset;
    jobs += pin == chipLatch;
    jobs += pin == switchChipData;
    jobs += pin == switchChipClock;
    jobs += pin == switch8;
    jobs += pin == switch16;
    jobs += pin == switch17;
    jobs += pin == switch18;
    jobs += pin == screenSense;
    jobs += pin == switchBacklight;
    jobs += pin == mainScreenDim;
    jobs += pin == powerSense;

    for (int i = 0; i < board::numEncoders; ++i)
    {
        jobs += pin == knobs[i].a;
        jobs += pin == knobs[i].b;
        jobs += pin == knobs[i].push;
    }

    return jobs;
}

/** The same for the bench build: three screens with a pin each, and the pad. */
constexpr int jobsOnBench (int pin)
{
    int jobs = 0;

    jobs += pin == pad;
    jobs += pin == screenData;
    jobs += pin == screenDataBack;
    jobs += pin == screenClock;
    jobs += pin == screenDC;
    jobs += pin == screenReset;

    for (int i = 0; i < numBenchScreens; ++i)
        jobs += pin == benchScreenSelect[i];

    return jobs;
}

/** True if no pin has two jobs and every pin used is one the Teensy has. */
constexpr bool boardHasNoClash()
{
    for (int pin = 0; pin < numTeensyPins; ++pin)
        if (jobsOnBoard (pin) > 1)
            return false;

    int jobs = 0;

    for (int pin = 0; pin < numTeensyPins; ++pin)
        jobs += jobsOnBoard (pin);

    return jobs == 17 + 3 * board::numEncoders;     // a pin number off the end of the Teensy would be missing here
}

constexpr bool benchHasNoClash()
{
    int jobs = 0;

    for (int pin = 0; pin < numTeensyPins; ++pin)
    {
        if (jobsOnBench (pin) > 1)
            return false;

        jobs += jobsOnBench (pin);
    }

    return jobs == 6 + numBenchScreens;
}

/** Pins with no job in the board build: what is left for later. */
constexpr int freeOnBoard()
{
    int free = 0;

    for (int pin = 0; pin < numTeensyPins; ++pin)
        free += jobsOnBoard (pin) == 0;

    return free;
}

/** True if a spare pin can measure a voltage and its neighbours along the Teensy's edge are spare too. */
constexpr bool quietSpare (int pin)
{
    return canMeasure (pin) && jobsOnBoard (pin) == 0 && jobsOnBoard (pin - 1) == 0 && jobsOnBoard (pin + 1) == 0;
}

/** The same for a pin that has its own job: able to measure, one job, nothing on either side of it. */
constexpr bool quietSpareBut (int pin)
{
    return canMeasure (pin) && jobsOnBoard (pin) == 1 && jobsOnBoard (pin - 1) == 0 && jobsOnBoard (pin + 1) == 0;
}

// A build with a clash stops here, in the controller's build and the app's alike.
static_assert (boardHasNoClash(), "two jobs on one Teensy pin in the board build");
static_assert (benchHasNoClash(), "two jobs on one Teensy pin in the bench build");
static_assert (canMeasure (pad), "the kick pad must be on a pin that can measure a voltage");
static_assert (quietSpare (padSecondChoice), "the pad's second-choice pin must be spare, able to measure, with spare neighbours");
static_assert (quietSpareBut (pad), "the kick pad must have spare pins on both sides of it");
static_assert (pad != screenClock - 1 && pad != screenClock + 1, "the kick pad must never sit beside the screens' clock (it hears every redraw)");
static_assert (quietSpareBut (screenSense), "the sense wire must be on a pin that can measure a voltage, with spare neighbours");
static_assert (canPwm (switchBacklight) && canPwm (mainScreenDim), "the dimmer wires must be on pins the Teensy can switch fast (PWM)");
constexpr bool everySwitchWiredOnce()
{
    int onChip = 0;

    for (int sw = 0; sw < board::numSwitches; ++sw)
    {
        if ((switchChipBit (sw) >= 0) == (switchTeensyPin (sw) >= 0))
            return false;

        if (switchChipBit (sw) == 7 || switchChipBit (sw) == 15)
            return false;

        onChip += switchChipBit (sw) >= 0;
    }

    return onChip == switchesOnChip;
}

static_assert (everySwitchWiredOnce(), "every footswitch needs one place: 14 on the chip (never its GPA7 or GPB7), four on the Teensy");

} // namespace pins
} // namespace gigrig
