#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <functional>

namespace gigrig
{

/** The carry lock (Tom's idea, 28 Nov 2026; the guide is docs/carry-lock.md).

    For carrying the board, live, between a ceremony, the canapes and the reception: one button
    combination locks every control (footswitches, encoders, the kick pad, the expression pedal, the
    screen on the board and the phone) while the sound carries on exactly as it was. The same
    combination, or a held button on the laptop's or the phone's screen, unlocks it.

    No screen in here and no sound: this only holds the on/off, times the combination and counts what
    it turned away. Every "door" (the foot switches, the pad, the phone's orders...) asks it. The audio
    thread may read isLocked(). Everything else is on the message thread. Checked by src/RigLockSelfTest.cpp.

    The saved words are on Tom's disk (lock.txt in the app's settings folder): never rename, only add. */
class RigLock
{
public:
    /** The combination: these two encoders pushed together (ENC 1, and ENC 6 which is the Adjust encoder),
        for this long. Counted from 0: encoder 0 is ENC 1 and encoder 5 is ENC 6. */
    static constexpr int comboFirst = 0, comboSecond = 5, numEncoders = 6;
    static constexpr double holdMs = 2000.0;

    /** Whether the controls are locked. Any thread. */
    bool isLocked() const noexcept                                  { return locked.load (std::memory_order_relaxed); }
    /** The same flag, for a door on the audio thread to keep. */
    const std::atomic<bool>* flag() const noexcept                  { return &locked; }

    /** Locks. Returns empty, or a sentence saying why not (a loop is recording). */
    juce::String lock (const char* how);
    /** Unlocks. */
    void unlock (const char* how);

    /** Set by the owner: empty when it is fine to lock, else why not. */
    std::function<juce::String()> whyNotNow;

    //==============================================================================
    // The combination. The board's controller will report each encoder's push and release; until it
    // does, the self-test (and nothing else) calls these.

    /** An encoder was pushed (down true) or let go. Returns true if the lock owns this event, so the door that
        would have used it must not. The pair's own jobs (a push of ENC 1 mutes the main output) are done on the
        RELEASE and only when this returns false for it: a press of either of the pair is always held back (true),
        and its release is the lock's (true) if the other encoder joined it or the rig is locked, else it is an ordinary
        push (false). So starting the combination never mutes or unmutes anything (the coordinator's check, 28 Nov 2026). */
    bool encoder (int enc, bool down, double nowMs);
    /** Anything else being touched (any other encoder or switch) while the pair is held cancels it. */
    void otherControl (double nowMs);
    /** Call often (the message thread's timer). Locks or unlocks when the pair has been held long enough. */
    void tick (double nowMs);
    /** 0 to 1: how far through the two seconds the pair has been held. 0 when not being held. */
    float progress (double nowMs) const;

    //==============================================================================
    // The doors.

    /** A foot switch event. Returns true if it may go on. While locked a press or a hold is turned
        away; a release goes on only if its press did, so nothing is left held or released unseen. */
    bool admitSwitch (int sw, bool isDown, bool isHold);
    /** Any other single action (a kick hit, a pedal move, a program change...). Returns true if it may go on. */
    bool admit();
    /** Counts one action turned away that was not a foot switch (the audio thread's pad calls this). */
    void noteTurnedAway() noexcept                                  { turnedAway.fetch_add (1, std::memory_order_relaxed); }

    //==============================================================================
    /** Kept in a file so a crash and the launcher's restart wake up still locked. */
    void saveTo (const juce::File& file) const;
    void loadFrom (const juce::File& file);
    static juce::File stateFile();

    /** What the screens say. */
    static juce::String headline()                                  { return "ALL CONTROLS LOCKED"; }
    static juce::String howToUnlock()                               { return "Push ENC 1 and the Adjust encoder together and hold for 2 seconds. Or hold Unlock on the laptop or the phone."; }

    /** The report's part. */
    juce::String reportText() const;

    int timesLocked() const noexcept                                { return numLocked; }
    int actionsTurnedAway() const noexcept                          { return turnedAway.load (std::memory_order_relaxed); }

private:
    void cancelCombo();
    bool bothDown() const noexcept                                  { return down[comboFirst] && down[comboSecond]; }

    std::atomic<bool> locked { false };
    std::atomic<int> turnedAway { 0 };
    int numLocked = 0;
    juce::String lastHow = "never";

    std::array<bool, numEncoders> down {};
    bool comboLive = false, comboFired = false, spoiled = false, pairTouched = false;
    double comboStart = 0.0;
    std::array<bool, 32> switchAccepted {};
};

} // namespace gigrig
