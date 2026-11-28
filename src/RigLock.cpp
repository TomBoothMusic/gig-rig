#include "RigLock.h"

namespace gigrig
{

juce::String RigLock::lock (const char* how)
{
    if (isLocked())
        return {};

    if (whyNotNow != nullptr)
        if (const auto why = whyNotNow(); why.isNotEmpty())
            return why;

    locked.store (true, std::memory_order_relaxed);
    ++numLocked;
    lastHow = how;
    return {};
}

void RigLock::unlock (const char* how)
{
    if (! isLocked())
        return;

    locked.store (false, std::memory_order_relaxed);
    lastHow = juce::String ("unlocked by ") + how;
}

//==============================================================================
void RigLock::cancelCombo()
{
    comboLive = false;
}

bool RigLock::encoder (int enc, bool isDown, double nowMs)
{
    if (enc < 0 || enc >= numEncoders)
        return isLocked();

    down[(size_t) enc] = isDown;
    const bool inPair = enc == comboFirst || enc == comboSecond;

    if (! inPair)
    {
        if (isDown)
            otherControl (nowMs);

        return isLocked();      // locked, no encoder does anything of its own
    }

    if (! isDown)
    {
        // Either of the pair let go: the count stops, and a new one needs both pushed again.
        cancelCombo();
        // A push of ENC 1 (it mutes the main output) is acted on only now, on the release, and only if the other
        // encoder never joined it: so starting the combination never mutes or unmutes anything.
        const bool wasPartOfCombo = pairTouched;

        if (! down[comboFirst] && ! down[comboSecond])
            comboFired = spoiled = pairTouched = false;

        return isLocked() || wasPartOfCombo;
    }

    if (bothDown())
        pairTouched = true;

    if (bothDown() && ! comboFired && ! spoiled)
    {
        comboLive = true;
        comboStart = nowMs;
    }

    return true;        // held back: the door acts on the release, if at all
}

void RigLock::otherControl (double)
{
    if (comboLive || bothDown())
        spoiled = true;

    cancelCombo();
}

void RigLock::tick (double nowMs)
{
    if (! comboLive || comboFired || spoiled || ! bothDown() || nowMs - comboStart < holdMs)
        return;

    comboFired = true;
    comboLive = false;

    if (isLocked())
        unlock ("the two encoders");
    else
        lock ("the two encoders");     // a refusal (a loop is recording) is read by the screen through whyNotNow
}

float RigLock::progress (double nowMs) const
{
    if (! comboLive || comboFired || spoiled || ! bothDown())
        return 0.0f;

    return (float) juce::jlimit (0.0, 1.0, (nowMs - comboStart) / holdMs);
}

//==============================================================================
bool RigLock::admitSwitch (int sw, bool isDown, bool isHold)
{
    const bool inRange = sw >= 0 && sw < (int) switchAccepted.size();

    if (! isLocked())
    {
        if (inRange && ! isHold)
            switchAccepted[(size_t) sw] = isDown;

        return true;
    }

    if (isDown || isHold)
    {
        if (inRange && isDown)
            switchAccepted[(size_t) sw] = false;

        noteTurnedAway();
        return false;
    }

    // A release: it goes on only if its press did.
    if (inRange && switchAccepted[(size_t) sw])
    {
        switchAccepted[(size_t) sw] = false;
        return true;
    }

    return false;
}

bool RigLock::admit()
{
    if (! isLocked())
        return true;

    noteTurnedAway();
    return false;
}

//==============================================================================
juce::File RigLock::stateFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("GigRig").getChildFile ("lock.txt");
}

void RigLock::saveTo (const juce::File& file) const
{
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::String ("locked = ") + (isLocked() ? "yes" : "no") + "\n");
}

void RigLock::loadFrom (const juce::File& file)
{
    if (! file.existsAsFile())
        return;

    for (const auto& line : juce::StringArray::fromLines (file.loadFileAsString()))
        if (line.upToFirstOccurrenceOf ("=", false, false).trim() == "locked")
        {
            const bool on = line.fromFirstOccurrenceOf ("=", false, false).trim() == "yes";
            locked.store (on, std::memory_order_relaxed);
            lastHow = on ? "still locked from before the app started" : "never";
        }
}

juce::String RigLock::reportText() const
{
    juce::String t;
    t << "=== Carry lock (every control locked while the sound carries on) ===\n";
    t << "Locked now: " << (isLocked() ? "yes" : "no") << ". Locked " << numLocked << " time" << (numLocked == 1 ? "" : "s")
      << " since the app started (latest: " << lastHow << ").\n";
    t << "Presses and moves turned away while locked: " << actionsTurnedAway() << ".\n";
    t << "The combination: ENC 1 and the Adjust encoder (ENC 6) together for 2 seconds. The lock is kept in lock.txt, so a restart wakes up as it was left.\n";
    return t;
}

} // namespace gigrig
