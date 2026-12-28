// Which wire goes to which pin of the board's controller (a Teensy 4.1): the one place the pin
// numbers are written down. The controller's program takes its pins from here, and the app is
// built from this file too, so the app's self-test (part "board") proves on every build that no
// pin has two jobs, that the kick pad sits on a pin that can measure a voltage, and how many pins
// are still free. The table Tom wires from is in docs/bench-test.md ("The controller's pin map")
// and on his plywood test board page: change a number here and change it in both.
//
// How the pad got its pin (Tom's decision, 28 Nov 2026). Read one pin each, 18 footswitches,
// 6 knobs and the screens' wires fill the Teensy's 42 easy pins, with nothing left for the pad.
// So footswitches 1 to 16 are read by one MCP23017 chip (since 21 Dec 2026 twelve of them, below), which talks to the Teensy over two
// wires (pins 18 and 19). That hands back fourteen pins: the pad takes one that can measure a
// voltage (pin 22 since 17 Dec 2026, was 14), the sense wire, the two screen dimmers and the power sense wire and (25 Dec 2026) the battery wire have one each since, and the rest are spare.
//
// Plain C++14 with no Arduino and no JUCE, like the rest of firmware/shared.
//
// NOT YET RUN ON HARDWARE (3 Dec 2026). Before Tom has soldered anything a pin may still move.
// After that, moving one means moving a wire on his board: ask first.
//
// THE THREE-BOARD PLATE (21 Dec 2026, Tom's dry layout): every pin of a plug needs a copper strip of its
// own on a Perma-Proto, and two boards had far too few. So the plate has three boards (Teensy board, chip
// board, switch board) and the pins moved so that most plugs sit STRAIGHT IN the strips of the pins they
// serve, with no wires: knob plugs beside their Teensy pins, the screens' CS plugs in the 74HC595 sockets'
// own strips (screenChipBit), the switch plugs in the MCP23017 board's strips (switchChipBit). Three
// Teensy pins (7, 17, 27) have no socket contact under them: their strips are a plug's ground.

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
constexpr int padSecondChoice = 21;    // 16 until 21 Dec 2026 (now ADJUST's push; VENUE's from 21 to 28 Dec); 21 sits beside the pad itself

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
constexpr int screenSense = 38;         // marked 38 and A14 on the Teensy (40 until 21 Dec 2026); read only while the board check asks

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
// speed (36 is FlexPWM2 module 3, 28 is FlexPWM3 module 1; never put the two on 36 and 37, or 28 and 29,
// which share a timer). Both speeds are above anything an ear or the interface can hear and fast enough not
// to band on a wedding video. Pins 6 and 7 until 21 Dec 2026 (now MON 1's push, and a pin with no socket).
constexpr int switchBacklight = 36;
constexpr int mainScreenDim = 28;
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

/** The battery wire (25 Dec 2026, Tom: the lid lifts off the base on plugs only; PowerSense.h, "The battery wire"): the
    pack's voltage through 100 k and 18 k in the base, MEASURED, so a pin marked A (23 is A9). It sits beside the kick pad
    (22): it carries a slow, steady voltage with a 100 nF capacitor on it, which the pad cannot hear, unlike the
    screens' clock that once sat beside the pad. Both sense wires reach the Teensy board from P23 on the switch board
    (W12 to hole H7, W13 to hole H4). */
constexpr int batterySense = 23;

//==============================================================================
// The footswitches (board build). Twelve are on the MCP23017, its address pins left as they come (0x20),
// on whichever of its pins sits beside the switch plug's strip on the switch board (21 Dec 2026): each
// plug's three wires in their usual order, pin 4 ground. Its GPA7 and GPB7 are never inputs: the chip's
// maker says a read can be corrupted while one of those two changes, so the program makes them outputs.
// GPA3 and GPB3 are left empty (no header pin), so their strips can be the plugs' ground. Switches 13 to 18
// go straight to the Teensy, beside the Teensy board's two switch plugs.
constexpr int switchChipData = 18;      // SDA: the Teensy's two-wire pins are fixed on 18 and 19
constexpr int switchChipClock = 19;     // SCL
constexpr int switchChipAddress = 0x20;
constexpr int switchesOnChip = 12;

/** Switch 1 to 18 (index 0 to 17): the chip's bit (0 to 7 = GPA0 to GPA7, 8 to 15 = GPB0 to GPB7), or -1. */
constexpr int switchChipBits[board::numSwitches] = { 4, 5, 6,   2, 1, 0,   10, 9, 8,   12, 13, 14,   -1, -1, -1,   -1, -1, -1 };
/** The same switches: the Teensy pin, or -1 if it is on the chip. 18 PAGE is 39, 17 FX E is 33. */
constexpr int switchTeensyPins[board::numSwitches] = { -1, -1, -1,   -1, -1, -1,   -1, -1, -1,   -1, -1, -1,   40, 41, 35,   34, 33, 39 };

/** The bit of the chip's two ports a footswitch (0 = switch 1) is on, or -1. */
constexpr int switchChipBit (int sw)
{
    return sw >= 0 && sw < board::numSwitches ? switchChipBits[sw] : -1;
}

/** The Teensy pin a footswitch (0 = switch 1) is wired to, or -1 if it is on the chip. */
constexpr int switchTeensyPin (int sw)
{
    return sw >= 0 && sw < board::numSwitches ? switchTeensyPins[sw] : -1;
}

//==============================================================================
// The screens' CS wires (board build): which output of the three 74HC595 chips (bit 0 to 7 = the first
// chip's QA to QH, 8 to 15 the second's, 16 to 23 the third's) selects which screen. Each strip piece's
// 3-way CS plug sits in the strips of three outputs side by side (QB to QD, or QF to QH; QA and QE are left
// empty), so the order follows the chips' legs, not the screens' numbers (21 Dec 2026).
constexpr int numChipScreens = 18;
constexpr int screenChipBits[numChipScreens] = { 1, 2, 3,   5, 6, 7,   9, 10, 11,   13, 14, 15,   18, 19, 21,   22, 23, 17 };

/** The chips' bit for screen index i (0 = screen 1), or -1. */
constexpr int screenChipBit (int i)
{
    return i >= 0 && i < numChipScreens ? screenChipBits[i] : -1;
}

/** Turns "bit i = screen i + 1" into the chips' own bits. */
constexpr unsigned long chipBitsForScreens (unsigned long screens)
{
    unsigned long bits = 0;

    for (int i = 0; i < numChipScreens; ++i)
        if (screens & (1ul << i))
            bits |= 1ul << screenChipBit (i);

    return bits;
}

//==============================================================================
// The pins with no socket contact (board build, 21 Dec 2026): the Teensy's female socket strips are cut so
// nothing touches pins 7, 17 and 27, and those strips of the Teensy board are a knob plug's ground. Never
// give one of them a job: it is not connected to anything.
constexpr int numNoSocketPins = 3;
constexpr int noSocketPins[numNoSocketPins] = { 7, 17, 27 };

//==============================================================================
// The knobs (board build): ENC 1 to 6 are FOH, MON 1, MON 2, SONG, VENUE, ADJUST. Since 21 Dec 2026 each
// knob plug sits in the strips of its own three pins on the Teensy board (plug P6's is wired: 3, 29 and 37).
// 28 Dec 2026 (Tom wired the test board's VENUE lead to P6): VENUE and ADJUST swapped plugs, so VENUE is on
// P6 (3, 29, 37) and ADJUST on P5 (14, 15, 16). The knobs' jobs and ENC numbers are unchanged.
struct Knob { int a, b, push; };
constexpr Knob knobs[board::numEncoders] = { { 2, 1, 0 }, { 4, 5, 6 }, { 24, 25, 26 }, { 30, 31, 32 }, { 3, 29, 37 }, { 14, 15, 16 } };

//==============================================================================
// The plugs (board build, 22 Dec 2026): the numbers Tom writes on the headers of the three Perma-Protos, from
// the build steps page (part J to L, "proto_boards.py" in the project's test-board files), and which pin of its
// plug each wire is on. Only for words: the controller's own read-outs ("SW 7", "P19 pin 1") and the board
// check's fault finding name a plug and pin with them. Change a plug on the drawing and change it here.
//   P1 to P6   the knobs FOH, MON 1, MON 2, SONG, ADJUST, VENUE: pin 1 A, 2 B, 3 push, 4 ground
//   P7         the screens' signal wires: 1 SCL, 2 SDA, 3 RST, 4 DC
//   P8 to P13  the screens' CS wires, three to a plug (front L, front R, middle L, middle R, back L, back R)
//   P14        5 V in for the screens' supply, P15 the screens' 3.3 V, P16 the kick pad
//   P17 to P22 the footswitch groups (front L, front R, middle L, middle R, back L, back R): pins 1 to 3, 4 ground
struct PlugPin { int plug, pin; };

/** Footswitch 1 to 18 (index 0 to 17): its plug and pin. PAGE (18) is the first pin of the back left plug. */
constexpr PlugPin switchPlugs[board::numSwitches] = { { 17, 1 }, { 17, 2 }, { 17, 3 },   { 18, 1 }, { 18, 2 }, { 18, 3 },
                                                      { 19, 1 }, { 19, 2 }, { 19, 3 },   { 20, 1 }, { 20, 2 }, { 20, 3 },
                                                      { 21, 2 }, { 21, 3 }, { 22, 1 },   { 22, 2 }, { 22, 3 }, { 21, 1 } };

/** Screen 1 to 18: the plug and pin of its CS wire. Screen 18 (PAGE) is the first pin of the back left plug. */
constexpr PlugPin screenPlugs[numChipScreens] = { { 8, 1 }, { 8, 2 }, { 8, 3 },   { 9, 1 }, { 9, 2 }, { 9, 3 },
                                                  { 10, 1 }, { 10, 2 }, { 10, 3 },   { 11, 1 }, { 11, 2 }, { 11, 3 },
                                                  { 12, 2 }, { 12, 3 }, { 13, 1 },   { 13, 2 }, { 13, 3 }, { 12, 1 } };

constexpr int firstKnobPlug = 1;        // the knob plugs are P1 to P6
/** ENC 1 to 6 (index 0 to 5): its plug. ENC 5 (VENUE) is P6 and ENC 6 (ADJUST) is P5 (28 Dec 2026). */
constexpr int knobPlugs[board::numEncoders] = { 1, 2, 3, 4, 6, 5 };
constexpr int knobPlug (int enc) { return enc >= 0 && enc < board::numEncoders ? knobPlugs[enc] : -1; }
constexpr int firstScreenCsPlug = 8;
constexpr int firstSwitchPlug = 17;

/** Where a screen's CS plug sits on the chip board: plug P8 + 2c + h, pin n is chip c + 1's output QB + n - 1
    (h = 0) or QF + n - 1 (h = 1), so its chips' bit is 8c + 1 + 4h + n - 1. */
constexpr int chipBitOfCsPlug (PlugPin p)
{
    return p.plug < firstScreenCsPlug || p.plug >= firstScreenCsPlug + 6 || p.pin < 1 || p.pin > 3
         ? -1 : 8 * ((p.plug - firstScreenCsPlug) / 2) + 1 + 4 * ((p.plug - firstScreenCsPlug) % 2) + p.pin - 1;
}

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
    jobs += pin == screenSense;
    jobs += pin == switchBacklight;
    jobs += pin == mainScreenDim;
    jobs += pin == powerSense;
    jobs += pin == batterySense;

    for (int sw = 0; sw < board::numSwitches; ++sw)
        jobs += pin == switchTeensyPins[sw];

    for (int i = 0; i < numNoSocketPins; ++i)
        jobs += pin == noSocketPins[i];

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

    return jobs == 14 + (board::numSwitches - switchesOnChip) + numNoSocketPins + 3 * board::numEncoders;     // a pin number off the end of the Teensy would be missing here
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

/** True if a pin beside the kick pad is spare or carries only a slow, steady voltage (the battery wire). */
constexpr bool quietNeighbour (int pin)
{
    return jobsOnBoard (pin) == 0 || (pin == batterySense && jobsOnBoard (pin) == 1);
}

/** The same for a pin that has its own job: able to measure, one job, nothing noisy on either side of it. */
constexpr bool quietSpareBut (int pin)
{
    return canMeasure (pin) && jobsOnBoard (pin) == 1 && quietNeighbour (pin - 1) && quietNeighbour (pin + 1);
}

// A build with a clash stops here, in the controller's build and the app's alike.
constexpr bool knobPlugsEachOnce()
{
    for (int plug = firstKnobPlug; plug < firstKnobPlug + board::numEncoders; ++plug)
    {
        int found = 0;

        for (int enc = 0; enc < board::numEncoders; ++enc)
            found += knobPlug (enc) == plug;

        if (found != 1)
            return false;
    }

    return true;
}

static_assert (boardHasNoClash(), "two jobs on one Teensy pin in the board build");
static_assert (knobPlugsEachOnce(), "each of the knob plugs P1 to P6 must carry exactly one knob");
static_assert (benchHasNoClash(), "two jobs on one Teensy pin in the bench build");
static_assert (canMeasure (pad), "the kick pad must be on a pin that can measure a voltage");
static_assert (canMeasure (padSecondChoice) && jobsOnBoard (padSecondChoice) == 0, "the pad's second-choice pin must be spare and able to measure");
static_assert (quietSpareBut (pad), "the kick pad must have spare pins (or only the battery wire) on both sides of it");
static_assert (canMeasure (batterySense) && jobsOnBoard (batterySense) == 1, "the battery wire must be on a pin of its own that can measure a voltage");
static_assert (pad != screenClock - 1 && pad != screenClock + 1, "the kick pad must never sit beside the screens' clock (it hears every redraw)");
static_assert (canMeasure (screenSense) && jobsOnBoard (screenSense) == 1, "the sense wire must be on a pin of its own that can measure a voltage");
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

        for (int other = 0; other < sw; ++other)
            if (switchChipBit (other) >= 0 && switchChipBit (other) == switchChipBit (sw))
                return false;

        onChip += switchChipBit (sw) >= 0;
    }

    return onChip == switchesOnChip;
}

static_assert (everySwitchWiredOnce(), "every footswitch needs one place: 12 on the chip (never its GPA7 or GPB7), six on the Teensy");

constexpr bool everyScreenSelectedOnce()
{
    for (int i = 0; i < numChipScreens; ++i)
    {
        if (screenChipBit (i) < 0 || screenChipBit (i) > 23)
            return false;

        for (int other = 0; other < i; ++other)
            if (screenChipBit (other) == screenChipBit (i))
                return false;
    }

    return true;
}

static_assert (everyScreenSelectedOnce(), "every screen needs its own output of the three 74HC595 chips");

/** The plug tables against the pins (22 Dec 2026): every plug pin has one wire, each screen's CS plug pin sits in
    the strip of the chip output it is given, and each switch plug pin is beside the chip bit or Teensy pin the
    drawing puts it on (switch board: P17 A4 A5 A6, P18 A2 A1 A0, P19 B2 B1 B0, P20 B4 B5 B6; Teensy board:
    P21 pins 39 40 41, P22 pins 35 34 33). */
constexpr bool plugsMatchPins()
{
    constexpr int drawnChipBits[4][3] = { { 4, 5, 6 }, { 2, 1, 0 }, { 10, 9, 8 }, { 12, 13, 14 } };
    constexpr int drawnTeensyPins[2][3] = { { 39, 40, 41 }, { 35, 34, 33 } };

    for (int i = 0; i < numChipScreens; ++i)
    {
        if (chipBitOfCsPlug (screenPlugs[i]) != screenChipBit (i))
            return false;

        for (int other = 0; other < i; ++other)
            if (screenPlugs[other].plug == screenPlugs[i].plug && screenPlugs[other].pin == screenPlugs[i].pin)
                return false;
    }

    for (int sw = 0; sw < board::numSwitches; ++sw)
    {
        const PlugPin p = switchPlugs[sw];
        const int group = p.plug - firstSwitchPlug;

        if (group < 0 || group >= 6 || p.pin < 1 || p.pin > 3)
            return false;

        if (group < 4 ? switchChipBit (sw) != drawnChipBits[group][p.pin - 1] : switchTeensyPin (sw) != drawnTeensyPins[group - 4][p.pin - 1])
            return false;

        for (int other = 0; other < sw; ++other)
            if (switchPlugs[other].plug == p.plug && switchPlugs[other].pin == p.pin)
                return false;
    }

    return true;
}

static_assert (plugsMatchPins(), "the plug tables must match the pins and the build steps' drawings");

} // namespace pins
} // namespace gigrig
