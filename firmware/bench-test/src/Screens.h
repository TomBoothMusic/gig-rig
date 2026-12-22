// The footswitch screens on the controller (Teensy 4.1). Guide: docs/switch-screens.md.
#pragma once

namespace screens
{

/** Call once in setup(): wakes every screen and shows the first sample page. */
void begin();

/** Call on every pass of loop(). Does one small piece of work (drawing one tile, or sending a
    slice of it to its screen) and returns within about 2 ms, so the kick pad is never kept waiting. */
void service();

/** A control change from the computer: the dimming levels (firmware/shared/ScreenDimmer.h). Anything else is left alone. */
void fromComputer (int midiChannel, int number, int value);

/** A line typed on the USB serial line (numbers, wake, speed N, drive N, status). True if it was one of these. */
bool command (const char* line);

/** A read-out across the bottom of screen 1 for a few seconds (the kick pad's "hit" numbers). */
void note (const char* big, const char* small);

/** The same on any screen (0 = footswitch 1's), but only while the sample pages are showing: the
    test board's "this switch works" read-out. Once the app is sending tiles it shows nothing. */
void noteOn (int screen, const char* big, const char* small);

}
