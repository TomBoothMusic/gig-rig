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

}
