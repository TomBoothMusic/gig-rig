// The test board's footswitches and knobs (the "board" build only). Guide: docs/bench-test.md,
// "The plywood test board".
#pragma once

namespace board
{

/** Call once in setup(), after the screens. Does nothing in the bench build. */
void begin();

/** Call on every pass of loop(). Reads the switches, sends what changed, and returns at once. */
void service();

/** A control change from the app on the board's channel (the board check's "say how the board stands"). */
void fromComputer (int midiChannel, int number, int value);

/** The lowest and highest readings of the kick pad's pin since the board check last asked. The pad's
    timer (main.cpp) only ever widens them; the answer to the app starts them again. Plain whole numbers
    with one writer each way, so nothing needs interrupts switched off. */
extern volatile int padLowest, padHighest;

/** The sense wire (pins::screenSense): half of the screens' own 3.3 V, the latest steadied reading, 0 to 4095 (-1 = none
    yet). main.cpp's pad timer takes one every tenth of a second in the board build (since 22 Dec 2026 all the time, not only
    while the board check asks: the screens watch it to wake again when their supply comes on). */
extern volatile int screenSense;

/** The battery wire (pins::batterySense, PowerSense.h): main.cpp's pad timer reads it ten times a second (batteryFree, steadied,
    0 to 4095) and once a second with the Teensy's weak pull-down on for a moment (batteryPulled), then adds one to batteryLooks.
    service() hands each new pair to the BatteryWatcher. A pin with nothing on it drops with the pull-down: no battery. */
extern volatile int batteryFree, batteryPulled, batteryLooks;

/** True while the footswitch chip (MCP23017) answers. False in the bench build. */
bool switchChipAnswering();

/** A line typed on the USB serial line: "status" says how the switch chip, the sense wire and the switches stand. */
bool command (const char* line);

}
