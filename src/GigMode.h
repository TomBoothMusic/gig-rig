#pragma once

#include <juce_core/juce_core.h>

#include <atomic>

namespace gigrig
{

/** Gig mode (18 Dec 2026, Tom's yes; docs/gig-mode.md): a switch on the Rig screen that stops a set-up being changed by
    a stray tap at a gig, while everything Tom plays and mixes with works as normal.

    On, the screens' orders that change a SAVED set-up are refused with one sentence: saving or deleting an act, venue,
    monitors set-up, song or preset; the Build and Switches pages (the looper layout and every switch's job); names;
    which socket an input or output is on; the audio settings and tests; the Wi-Fi password; a restore; the page
    turner's, the brightness's, the clock's and crash recovery's settings. The looper, footswitches, faders, mutes, EQ
    and every effect's knobs, sends, the tuner, loading songs, acts and venues, recording, the soundcheck controls,
    break music and the carry lock all work as normal: what is heard can be changed, what is kept cannot.

    It is not the carry lock (docs/carry-lock.md), which stops every control while the board is carried. The two are
    apart: gig mode never stops a control a foot, a knob or a fader uses.

    Only the screens' orders (RemoteApi) ask it; the laptop's own tabs are for set-up at home and do not.
    Kept in gig-mode.txt in the app's settings folder (word "gig", "on"/"off": on Tom's disk, never rename), so a
    restart in the middle of a gig is still in gig mode. Checked by src/RigLockSelfTest.cpp (part `lock`). */
class GigMode
{
public:
    bool isOn() const noexcept                  { return on.load (std::memory_order_relaxed); }
    void set (bool wanted)                      { on.store (wanted); ++times; }

    /** Empty if this order of the screens may be obeyed now; else why not, for the screen. */
    juce::String refuses (const juce::String& op, const juce::var& order);
    /** Whether an order changes a saved set-up (what gig mode refuses), whatever the switch says. */
    static bool changesSetUp (const juce::String& op, const juce::var& order);

    int turnedAway() const noexcept             { return away; }

    static juce::File stateFile();
    void saveTo (const juce::File&) const;
    void loadFrom (const juce::File&);
    juce::String reportText() const;

private:
    std::atomic<bool> on { false };
    int away = 0, times = 0;
};

} // namespace gigrig
