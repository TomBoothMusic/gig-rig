#pragma once

#include "AudioEngine.h"
#include "BoardInput.h"
#include "SongBook.h"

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
    - ENC 1 is the FOH fader and its mute since 10 Dec 2026 (Tom; engraved FOH, until then MAIN and the main output's own level).
    - ENC 1 (FOH), ENC 2 (MON 1) and ENC 3 (MON 2) are level knobs (Tom, 6 Dec 2026): a click is 1 dB of the main
      output or that monitor, and a push mutes it and a second push brings it back. They need the mixer on.
      A monitor set to "Knob: IEM" (MixOutputSetup::knobEars, Tom 11 Dec 2026) has its knob turn and mute its in-ears
      output (In-ears 1 or 2) instead, while that output is on a socket; the report line then says IEM 1 or IEM 2.
    - ENC 2 held for one second is Mute inputs, for a set break, and held again brings them back
      (docs/mixer.md, "Mute inputs"; Tom, 5 Dec 2026).
    - ENC 3 held for one second starts a recording, and held again stops it (docs/recording.md).
    - ENC 4 (SONG) is the song knob, the backup for Songbook Pro: a turn only browses the song list (it gives up
      after five seconds), a push loads the song shown, and a hold sets the loaded song's sounds afresh without
      touching the loops (Tom: the first slot to give away if a better job turns up). It needs setSongs().
      While a harmony switch is held, a turn changes that harmony's key instead (EffectsRack::turnHeldHarmonyKey, Tom 17 Dec 2026).
    Guide: docs/bench-test.md, "What the knobs do". The engraving follows this list: docs/labels.md, "On the lid". */
class BoardKnobs
{
public:
    explicit BoardKnobs (AudioEngine& e) : engine (e) {}

    /** The song list the SONG knob works. Without one the knob says so and does nothing. */
    void setSongs (SongBook* book) noexcept     { songs = book; }

    static constexpr float levelStepDb = 1.0f;          // one click of a level knob
    static constexpr float levelFloorDb = -60.0f;       // below this a level knob reads off
    static constexpr float levelTopDb = 10.0f;
    static constexpr double songBrowseMs = 5000.0;      // a song being browsed is forgotten after this

    /** The Adjust knob's clicks (clockwise above 0) or its push, for the board's screen to follow. */
    std::function<void (int clicks, bool push)> onAdjust;

    /** One knob event. Returns a line for the report (empty when nothing happened). */
    juce::String knob (const KnobEvent& event, double nowMs);

    /** A footswitch that stands in for no RC-600 switch went down: it still spoils the lock's combination, is
        turned away while locked, and counts as starting to play for the break music. */
    void otherSwitch (double nowMs);

private:
    juce::String level (int output, int clicks);
    juce::String mute (int output);
    juce::String record();
    juce::String songTurn (int clicks, double nowMs);
    juce::String songPush (double nowMs);
    juce::String songHold();

    AudioEngine& engine;
    SongBook* songs = nullptr;
    int browsed = -1;                   // the song the SONG knob is showing, -1 = none
    double browsedAtMs = 0.0;
    std::array<bool, RigLock::numEncoders> lastUpTaken {};      // the lock took the last release of this knob
};

} // namespace gigrig
