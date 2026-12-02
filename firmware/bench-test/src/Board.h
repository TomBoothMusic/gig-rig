// The test board's footswitches and knobs (the "board" build only). Guide: docs/bench-test.md,
// "The plywood test board".
#pragma once

namespace board
{

/** Call once in setup(), after the screens. Does nothing in the bench build. */
void begin();

/** Call on every pass of loop(). Reads the switches, sends what changed, and returns at once. */
void service();

}
