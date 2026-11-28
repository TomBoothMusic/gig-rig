#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "RigLock.h"

namespace gigrig
{

/** The carry lock's screen (docs/carry-lock.md): while the controls are locked it covers the whole window in
    one dim amber, says ALL CONTROLS LOCKED in huge letters, shows how to unlock, and swallows every click.
    Amber on purpose: no chain colour is amber-dark, so nobody mistakes it for a page of the app (Tom, 28 Nov 2026:
    "blatantly obvious" so a lock by accident is never a mystery at a gig).

    It also runs the lock's clock (the two encoders' two seconds) and keeps the lock's state in its file. */
class LockOverlay final : public juce::Component,
                          private juce::Timer
{
public:
    explicit LockOverlay (RigLock& lockToShow);
    ~LockOverlay() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void resized() override;

    /** Called whenever the lock goes on or off, so the owner can switch other windows. */
    std::function<void (bool)> onChanged;

private:
    void timerCallback() override;
    juce::Rectangle<int> unlockBox() const;

    RigLock& lock;
    bool wasLocked = false;
    bool holding = false;
    double holdStart = 0.0;
    float heldFraction = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LockOverlay)
};

} // namespace gigrig
