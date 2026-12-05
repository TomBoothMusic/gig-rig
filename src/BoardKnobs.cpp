#include "BoardKnobs.h"

namespace gigrig
{

juce::String BoardKnobs::knob (const KnobEvent& event, double nowMs)
{
    if (event.enc < 0 || event.enc >= RigLock::numEncoders)
        return {};

    auto& lock = engine.rigLock();
    constexpr int venue = 4, adjust = 5, muteInputs = 1;
    const bool inPair = event.enc == RigLock::comboFirst || event.enc == RigLock::comboSecond;

    switch (event.kind)
    {
        case KnobEvent::Kind::down:
            lock.encoder (event.enc, true, nowMs);      // a press is the lock's to watch; the job waits for the push (the release)
            return {};

        case KnobEvent::Kind::up:
            lastUpTaken[(size_t) event.enc] = lock.encoder (event.enc, false, nowMs);
            return {};

        case KnobEvent::Kind::turn:
            lock.otherControl (nowMs);

            if (! lock.admit())
                return "turned away: the controls are locked";

            if (event.enc == venue)
                return engine.venueKnob().turn (event.clicks, nowMs);

            if (event.enc == adjust)
            {
                if (onAdjust != nullptr)
                    onAdjust (event.clicks, false);

                return "turns what is picked on the board's screen";
            }

            return "no job yet";

        case KnobEvent::Kind::push:
            // The pair's release told the lock first: if the lock took it (the combination, or locked), it is not a push.
            if (inPair ? lastUpTaken[(size_t) event.enc] : ! lock.admit())
                return lock.isLocked() ? "turned away: the controls are locked" : juce::String();

            if (event.enc == venue)
                return engine.venueKnob().push (nowMs);

            if (event.enc == adjust)
            {
                if (onAdjust != nullptr)
                    onAdjust (0, true);

                return "fine and coarse steps swapped on the board's screen";
            }

            return "no job yet";

        case KnobEvent::Kind::hold:
            // The pair have no hold of their own: held together they are the lock, and the lock times that itself.
            if (inPair)
                return {};

            if (! lock.admit())
                return "turned away: the controls are locked";

            if (event.enc == venue)
                return engine.venueKnob().hold (nowMs);

            // ENC 2 held: Mute inputs for a set break, and held again to bring them back (Tom, 5 Dec 2026).
            if (event.enc == muteInputs)
            {
                auto& mixer = engine.mixer();
                if (! mixer.isOn())
                    return "Mute inputs needs the mixer on";

                mixer.setInputsMuted (! mixer.inputsMuted());
                return mixer.inputsMuted() ? "inputs muted for a break" : "inputs live again";
            }

            return "no job yet";
    }

    return {};
}

void BoardKnobs::otherSwitch (double nowMs)
{
    auto& lock = engine.rigLock();
    lock.otherControl (nowMs);

    if (lock.admit())
        engine.breakMusic().startedPlaying (BreakMusic::Started::footswitch);
}

} // namespace gigrig
