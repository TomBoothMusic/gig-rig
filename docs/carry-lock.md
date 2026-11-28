# The carry lock

Tom's idea, 28 Nov 2026 (decided 29 Nov 2026). **Keep this guide true when the code changes.**

## What it is for

Carrying the board, live, from the ceremony to the canapes to the reception, with the rig running on
one of Tom's USB-C power banks. There is no battery inside the enclosure, so the bank is carried in
the other hand. A knocked switch or encoder on the way could change a setting or start a loop. The
lock turns every control off while the sound carries on exactly as it was, so there is no shutting
down and no unplugging.

## What locks, and what carries on

| Locks | Carries on |
| --- | --- |
| The footswitches (their presses and holds) | Every sound: effects, mixer, loops that are playing, tails, break music that is already playing |
| The encoders | A recording that is running |
| The kick pad (the SPD::ONE, the board's pad and a bare piezo) | A kick that is sounding when you lock rings out to its end |
| A real expression pedal | The phone can still ask for the report |
| Program changes from Songbook Pro | |
| The whole window on the laptop or the board's screen | |
| Every order from the phone or tablet screen, except unlocking | |

A release of a switch whose press went through before the lock still goes through, so nothing is
left held. Locking is refused while a loop is being recorded or overdubbed, because nothing could end
it once the controls were locked.

## How to lock and unlock

- **On the board (when the encoders are wired):** push ENC 1 and the Adjust encoder (ENC 6) together
  and hold for 2 seconds. Let go early, or touch anything else during the two seconds, and nothing
  happens. The same pair unlocks.
- **On the laptop today:** the **Lock** button on the Mixer tab (next to the ENC 5 buttons) stands in
  for the two encoders. The locked screen has a **Hold to unlock** button: hold it for 2 seconds.
- **On the phone or tablet:** locked, the page shows the locked screen with the same **Hold to unlock**
  button. The order is `lock.set` (see `docs/remote.md`).

## What you see

The whole screen goes one dim amber with ALL CONTROLS LOCKED in huge letters, a padlock and how to
unlock, so a lock by accident is never a mystery (Tom's ask, 28 Nov 2026). On the footswitch screens
every switch goes dim grey and the first one says LOCKED. The report (**Copy report**) has a
"Carry lock" part: whether it is locked, how often, and how many presses and moves were turned away.

## Staying locked after a restart

The lock is kept in `lock.txt` in the app's settings folder (`~/.config/GigRig/` on the rig). If the
app crashes and the launcher starts it again, it comes back locked, which is when you would least want
it to wake up unlocked. Delete the file, or unlock, to clear it.

## Not built yet

- The controller does not read encoders or footswitches yet (the board does not exist), so the
  two-encoder combination is only checked by the self-test with pretend pushes (`encoder`, `tick`).
- The battery level on the locked screen (the battery meter is not built).
- A real expression pedal's position is not read again at unlock: it takes effect the next time it moves.

## For the next Claude

- `src/RigLock.*`: the state, the combination's clock and the counters. No screen, no sound. The
  audio thread reads `isLocked()` (an atomic). Saved words: `locked = yes|no` in `lock.txt`: never rename.
- `src/LockOverlay.*`: the amber screen, its 30 times a second clock (it calls `RigLock::tick`) and
  the saving of `lock.txt`. Added last in `MainComponent` so it covers the strobe tuner too.
- The doors: the pedal's `onEvent`, the expression pedal's and Songbook Pro's program change in
  `MainComponent::MainComponent`; `KickPad::process` (`setLock`); `RemoteApi::command` (one check at the top);
  `SwitchScreens::faceFor`. A new input must ask `RigLock` too.
- The phone's page: `GR.drawLock` in `remote/core.js`, state `rig.locked`. The demo (`remote/demo.js`) locks like the rig.
- Checks: `src/RigLockSelfTest.cpp` (`GIGRIG_SELFTEST_ONLY=lock`).
