#pragma once

#include "AudioEngine.h"
#include "BoardInput.h"

namespace gigrig
{

/** What the board's knobs do today (the plywood test board, decided 2 Dec 2026). Guide: docs/bench-test.md,
    "The plywood test board"; checked by src/BoardSelfTest.cpp. Message thread only.

    - ENC 5 (PA/VENUE) is the venue knob, exactly as the four ENC 5 buttons: a turn browses, a push loads,
      a hold (one second) hands it to the break music and back (docs/mixer.md, docs/break-music.md).
    - ENC 6 (ADJUST) turns whatever is picked on the board's screen (the page opened with ?board), as the
      F13 and F14 keys do, and its push swaps fine and coarse steps (F15).
    - ENC 1 and ENC 6 pushed together for two seconds is the carry lock (docs/carry-lock.md). Every knob asks
      the lock first: locked, nothing turns or pushes, and the lock counts what it turned away.
    - ENC 2 (MON 1) held for one second is Mute inputs, for a set break, and held again brings them back
      (docs/mixer.md, "Mute inputs"; Tom, 5 Dec 2026). Its turn and push have no job yet.
    - ENC 1, ENC 3 and ENC 4 (MAIN, MON 2, SONG) have no job yet: they are only reported. */
class BoardKnobs
{
public:
    explicit BoardKnobs (AudioEngine& e) : engine (e) {}

    /** The Adjust knob's clicks (clockwise above 0) or its push, for the board's screen to follow. */
    std::function<void (int clicks, bool push)> onAdjust;

    /** One knob event. Returns a line for the report (empty when nothing happened). */
    juce::String knob (const KnobEvent& event, double nowMs);

    /** A footswitch that stands in for no RC-600 switch went down: it still spoils the lock's combination, is
        turned away while locked, and counts as starting to play for the break music. */
    void otherSwitch (double nowMs);

private:
    AudioEngine& engine;
    std::array<bool, RigLock::numEncoders> lastUpTaken {};      // the lock took the last release of this knob
};

} // namespace gigrig
