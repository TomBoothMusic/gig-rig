#include "LockOverlay.h"

namespace gigrig
{

namespace
{
const juce::Colour dimAmber { 0xff1f1500 };      // the whole screen, one dim colour
const juce::Colour amberInk { 0xffe0a020 };
const juce::Colour amberLine { 0xff7a5810 };
}

LockOverlay::LockOverlay (RigLock& l) : lock (l)
{
    setOpaque (true);
    setVisible (false);
    startTimerHz (30);
}

LockOverlay::~LockOverlay()
{
    stopTimer();
}

juce::Rectangle<int> LockOverlay::unlockBox() const
{
    return juce::Rectangle<int> (260, 64).withCentre (juce::Point<int> (getWidth() / 2, (int) (getHeight() * 0.80f)));
}

void LockOverlay::resized() {}

void LockOverlay::mouseDown (const juce::MouseEvent& e)
{
    // Nothing underneath is touched. Only the Unlock box listens, and only if it is held.
    if (unlockBox().contains (e.getPosition()))
    {
        holding = true;
        holdStart = juce::Time::getMillisecondCounterHiRes();
    }
}

void LockOverlay::mouseUp (const juce::MouseEvent&)
{
    holding = false;
    heldFraction = 0.0f;
    repaint();
}

void LockOverlay::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    lock.tick (now);

    if (holding)
    {
        heldFraction = (float) juce::jlimit (0.0, 1.0, (now - holdStart) / RigLock::holdMs);

        if (heldFraction >= 1.0f)
        {
            holding = false;
            heldFraction = 0.0f;
            lock.unlock ("the laptop's screen");
        }
    }

    const bool locked = lock.isLocked();

    if (locked != wasLocked)
    {
        wasLocked = locked;
        lock.saveTo (RigLock::stateFile());
        setVisible (locked);

        if (locked)
        {
            if (auto* parent = getParentComponent())
                setBounds (parent->getLocalBounds());

            toFront (false);
        }

        if (onChanged != nullptr)
            onChanged (locked);
    }

    if (locked)
        repaint();
}

void LockOverlay::paint (juce::Graphics& g)
{
    g.fillAll (dimAmber);

    const auto area = getLocalBounds().reduced (24);
    const auto cx = (float) getWidth() * 0.5f;

    // A padlock: a body and an arch, drawn, so there is no picture file to ship.
    const float lockH = juce::jmin (140.0f, (float) getHeight() * 0.2f);
    const float bodyW = lockH * 0.9f, bodyH = lockH * 0.62f;
    const float top = (float) getHeight() * 0.14f;
    juce::Path archShape;
    archShape.addArc (cx - bodyW * 0.30f, top, bodyW * 0.60f, lockH * 0.76f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    g.setColour (amberInk);
    g.strokePath (archShape, juce::PathStrokeType (lockH * 0.08f));
    g.fillRoundedRectangle (cx - bodyW * 0.5f, top + lockH * 0.38f, bodyW, bodyH, lockH * 0.06f);
    g.setColour (dimAmber);
    g.fillEllipse (cx - lockH * 0.06f, top + lockH * 0.38f + bodyH * 0.28f, lockH * 0.12f, lockH * 0.12f);

    g.setColour (amberInk);
    const float headlineSize = juce::jlimit (28.0f, 110.0f, (float) getWidth() / 11.0f);
    g.setFont (juce::Font (juce::FontOptions (headlineSize, juce::Font::bold)));
    g.drawFittedText (RigLock::headline(), area.withTop ((int) (top + lockH * 1.25f)).withHeight ((int) (headlineSize * 1.5f)), juce::Justification::centred, 2);

    g.setFont (juce::Font (juce::FontOptions (juce::jlimit (14.0f, 26.0f, (float) getWidth() / 40.0f))));
    g.setColour (amberInk.withAlpha (0.85f));
    g.drawFittedText (RigLock::howToUnlock(), area.withTop ((int) (top + lockH * 1.25f + headlineSize * 1.6f)).withHeight (80), juce::Justification::centredTop, 3);

    // The unlock button, held, with the two seconds filling it. The encoders' own count shows as a bar above it.
    const auto box = unlockBox();
    g.setColour (amberLine);
    g.drawRoundedRectangle (box.toFloat().reduced (1.0f), 10.0f, 2.0f);

    const float fill = juce::jmax (heldFraction, lock.progress (juce::Time::getMillisecondCounterHiRes()));
    if (fill > 0.0f)
    {
        g.setColour (amberInk.withAlpha (0.45f));
        g.fillRoundedRectangle (box.toFloat().reduced (3.0f).withWidth ((box.getWidth() - 6.0f) * fill), 8.0f);
    }

    g.setColour (amberInk);
    g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)));
    g.drawFittedText (fill > 0.0f ? "Keep holding..." : "Hold to unlock", box, juce::Justification::centred, 1);
}

} // namespace gigrig
