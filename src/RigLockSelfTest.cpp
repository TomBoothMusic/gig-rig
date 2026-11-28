#include "AudioEngine.h"
#include "KickPad.h"
#include "RemoteServer.h"
#include "RigLock.h"
#include "SwitchScreens.h"

#include <cmath>
#include <functional>

// Checks for the carry lock (28 Nov 2026), run by the automatic builds. The lock holds the on/off,
// times the two encoders' two seconds and turns presses away; the doors that ask it are checked
// here too: the kick pad (a locked pad makes no sound, a kick already sounding rings on untouched),
// the phone's orders, and the footswitch screens. Real encoders are not read yet (the board does
// not exist), so the combination is driven by pretend pushes at pretend times.

namespace gigrig
{

namespace
{
    constexpr double rate = 96000.0;
    constexpr int block = 64;

    std::vector<float> runPad (KickPad& pad, double seconds)
    {
        std::vector<float> out;
        const auto blocks = (int) std::ceil (seconds * rate / block);

        for (int b = 0; b < blocks; ++b)
        {
            float left[block] = {}, right[block] = {};
            pad.process (left, right, block, false);
            out.insert (out.end(), left, left + block);
        }

        return out;
    }

    float peakOf (const std::vector<float>& x)
    {
        float p = 0.0f;

        for (auto v : x)
            p = juce::jmax (p, std::abs (v));

        return p;
    }
}

void runRigLockSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    constexpr int e1 = RigLock::comboFirst, e6 = RigLock::comboSecond;

    // ---- the two encoders ----
    {
        RigLock lock;
        check (! lock.isLocked() && lock.admit() && lock.admitSwitch (3, true, false) && lock.admitSwitch (3, false, false),
               "carry lock: unlocked, every door lets everything through");

        lock.encoder (e1, true, 1000.0);
        lock.tick (1500.0);
        check (lock.progress (1500.0) == 0.0f, "carry lock: one encoder pushed on its own starts no count");
        lock.encoder (e6, true, 2000.0);
        lock.tick (3999.0);
        check (! lock.isLocked() && std::abs (lock.progress (3000.0) - 0.5f) < 1.0e-3f, "carry lock: both pushed, 1999 ms in, it is not locked yet and the bar is about full");
        lock.tick (4000.0);
        check (lock.isLocked() && lock.timesLocked() == 1, "carry lock: both held for 2000 ms locks it");
        lock.tick (9000.0);
        check (lock.isLocked() && lock.timesLocked() == 1, "carry lock: holding on does not toggle it again");

        lock.encoder (e1, false, 9100.0);
        lock.encoder (e6, false, 9150.0);
        check (lock.isLocked(), "carry lock: letting go leaves it locked");

        // Early release does nothing, both ways.
        lock.encoder (e1, true, 10000.0);
        lock.encoder (e6, true, 10010.0);
        lock.tick (11000.0);
        lock.encoder (e6, false, 11500.0);
        lock.tick (13000.0);
        check (lock.isLocked(), "carry lock: letting go of one encoder early cancels the unlock");
        lock.encoder (e1, false, 13100.0);

        // Another control touched during the hold spoils it.
        lock.encoder (e1, true, 14000.0);
        lock.encoder (e6, true, 14010.0);
        lock.encoder (2, true, 14500.0);
        lock.tick (16100.0);
        check (lock.isLocked(), "carry lock: a third encoder touched during the hold cancels it");
        lock.encoder (2, false, 16200.0);
        lock.encoder (e1, false, 16300.0);
        lock.encoder (e6, false, 16310.0);

        lock.encoder (e1, true, 20000.0);
        lock.encoder (e6, true, 20003.0);
        lock.otherControl (20500.0);        // a foot on a switch
        lock.tick (22100.0);
        check (lock.isLocked(), "carry lock: a foot switch pressed during the hold cancels it");
        lock.encoder (e1, false, 22200.0);
        lock.encoder (e6, false, 22210.0);

        // The same combination unlocks, and always works.
        lock.encoder (e6, true, 30000.0);
        lock.encoder (e1, true, 30005.0);
        lock.tick (32004.0);
        check (lock.isLocked(), "carry lock: unlocking also needs the full two seconds");
        lock.tick (32005.0);
        check (! lock.isLocked(), "carry lock: the same two encoders held 2000 ms unlock it");
    }

    // ---- ENC 1 mutes the main output on a push: the combination must never do that first ----
    {
        RigLock lock;
        const bool pressHeld = lock.encoder (e1, true, 100.0);
        const bool releaseAlone = lock.encoder (e1, false, 200.0);
        check (pressHeld && ! releaseAlone, "carry lock: a push of ENC 1 on its own is held back, then released as an ordinary push (so its mute still works)");

        const bool a = lock.encoder (e1, true, 1000.0), b = lock.encoder (e6, true, 1050.0);
        const bool releaseOne = lock.encoder (e1, false, 1500.0), releaseTwo = lock.encoder (e6, false, 1520.0);
        check (a && b && releaseOne && releaseTwo, "carry lock: with ENC 1 and the Adjust encoder pushed together, neither push nor release is an ordinary push, so the main is not muted");
        check (lock.encoder (e1, true, 2000.0) && ! lock.encoder (e1, false, 2100.0), "carry lock: and after that ENC 1 on its own is an ordinary push again");

        lock.lock ("test");
        check (lock.encoder (e1, true, 3000.0) && lock.encoder (e1, false, 3100.0) && lock.encoder (3, true, 3200.0) && lock.encoder (3, false, 3300.0),
              "carry lock: locked, no encoder push or release is an ordinary push");
    }

    // ---- the doors ----
    {
        RigLock lock;
        check (lock.admitSwitch (2, true, false), "carry lock: a press before the lock goes through");
        lock.lock ("test");
        check (! lock.admitSwitch (5, true, false) && ! lock.admitSwitch (5, true, true), "carry lock: a press and a hold are turned away once locked");
        check (lock.admitSwitch (2, false, false), "carry lock: the release of a press that went through still goes through, so nothing is left held");
        check (! lock.admitSwitch (5, false, false), "carry lock: the release of a press that was turned away goes nowhere");
        check (! lock.admit() && lock.actionsTurnedAway() == 3, "carry lock: every turned-away press is counted for the report (" + juce::String (lock.actionsTurnedAway()) + ")");
        lock.unlock ("test");
        check (lock.admitSwitch (5, true, false), "carry lock: after unlocking, presses go through again");

        RigLock busy;
        busy.whyNotNow = [] { return juce::String ("A loop is being recorded."); };
        check (busy.lock ("test").isNotEmpty() && ! busy.isLocked(), "carry lock: it will not lock while a loop is being recorded, and says why");

        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test lock").getChildFile ("lock.txt");
        file.getParentDirectory().deleteRecursively();
        RigLock saved;
        saved.lock ("test");
        saved.saveTo (file);
        RigLock woken;
        woken.loadFrom (file);
        check (woken.isLocked(), "carry lock: a rig locked when the app stopped wakes up locked");
        saved.unlock ("test");
        saved.saveTo (file);
        RigLock woken2;
        woken2.loadFrom (file);
        check (! woken2.isLocked(), "carry lock: and one that was unlocked wakes up unlocked");
        file.getParentDirectory().deleteRecursively();
    }

    // ---- the kick pad: locked, a hit makes no sound; unlocked, it is exactly as it was ----
    {
        KickPad plain;
        plain.prepare (rate);
        plain.screenHit (110);
        const auto reference = runPad (plain, 0.6);

        RigLock lock;
        KickPad pad;
        pad.prepare (rate);
        pad.setLock (&lock);
        plain.screenHit (110);
        pad.screenHit (110);
        const auto unlockedOne = runPad (pad, 0.6);
        check (peakOf (unlockedOne) > 0.05f && unlockedOne == reference, "carry lock: with the lock open the kick pad plays exactly as it did before there was a lock");

        runPad (pad, 2.0);      // the first kick's tail has ended
        lock.lock ("test");
        pad.screenHit (110);
        const auto lockedOne = runPad (pad, 0.6);
        check (peakOf (lockedOne) == 0.0f && lock.actionsTurnedAway() == 1, "carry lock: a locked pad makes no sound, and the hit is counted (peak " + juce::String (peakOf (lockedOne)) + ", counted " + juce::String (lock.actionsTurnedAway()) + ")");

        // A kick already sounding when the lock closes rings out untouched.
        lock.unlock ("test");
        KickPad ringing, control;
        ringing.prepare (rate);
        control.prepare (rate);
        ringing.setLock (&lock);
        ringing.screenHit (120);
        control.screenHit (120);
        auto a = runPad (ringing, 0.05), b = runPad (control, 0.05);
        lock.lock ("test");
        const auto aLater = runPad (ringing, 0.4), bLater = runPad (control, 0.4);
        a.insert (a.end(), aLater.begin(), aLater.end());
        b.insert (b.end(), bLater.begin(), bLater.end());
        check (a == b, "carry lock: a kick already sounding when the controls lock rings out to the last sample, with no click");
    }

    // ---- the phone ----
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test lock remote");
        root.deleteRecursively();
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();

        {
            AudioEngine engine;
            engine.openSimulated (96000.0, 64, 16, 16);
            engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
            PedalInput pedal;
            SongBook book (engine, songDir, presetDir);
            RemoteApi api (engine, pedal, book);
            const auto fine = [] (const juce::var& r) { return (bool) r.getProperty ("ok", false); };
            const auto order = [&] (const juce::String& op, bool on)
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("op", op);
                o->setProperty ("on", on);
                return api.command (juce::var (o));
            };

            check (! (bool) api.state()["rig"]["locked"], "carry lock: the phone's state says the rig is not locked");
            check (fine (order ("looper.clearAll", false)), "carry lock: unlocked, the phone's orders work");
            check (fine (order ("lock.set", true)) && engine.rigLock().isLocked() && (bool) api.state()["rig"]["locked"], "carry lock: the phone can lock the rig and its state says so");
            const auto refused = order ("looper.clearAll", false);
            check (! fine (refused) && refused.getProperty ("error", {}).toString().contains ("locked"), "carry lock: locked, the phone's other orders are turned away and it says why");
            check (fine (order ("report", false)), "carry lock: locked, the phone can still ask for the report");
            check (fine (order ("lock.set", false)) && ! engine.rigLock().isLocked(), "carry lock: the phone can unlock the rig");
            check (fine (order ("looper.clearAll", false)), "carry lock: after unlocking the phone's orders work again");
            check (engine.rigLock().reportText().contains ("Locked 1 time"), "carry lock: the report says how often it was locked");
        }

        root.deleteRecursively();
    }

    // ---- the footswitch screens ----
    {
        SwitchScreens::memoryOnDisk = false;
        SwitchScreens screens;
        SwitchScreens::Inputs in;
        in.locked = true;
        screens.update (in);
        bool everyScreenDim = true;

        for (int sw = 0; sw < numPedalSwitches; ++sw)
            everyScreenDim = everyScreenDim && screens.face (sw).tile.background == tile::colours::dim;

        check (everyScreenDim && screens.face (0).words.contains ("LOCKED"), "carry lock: every footswitch screen goes dim grey and the first says LOCKED");
        in.locked = false;
        screens.update (in);
        check (screens.face (0).tile.background != tile::colours::dim || ! screens.face (0).words.contains ("LOCKED"), "carry lock: unlocked, the screens go back to what the rig is doing");
    }
}

} // namespace gigrig
