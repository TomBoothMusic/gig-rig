# Crash recovery

Built 3 Dec 2026. **Not yet tried on real gear until Tom says so.**

If the app stops in the middle of a set (it crashes, the power bank runs flat, a lead is kicked out)
and starts again, it comes back where it was instead of at the beginning. On the rig computer the
launcher starts the app again by itself within a few seconds. On the laptop you open it again by hand.

## What comes back

| Thing | After a crash | Notes |
|---|---|---|
| The song | Yes | The song that was loaded is loaded again. This now happens at **every** start, not only after a crash. |
| Effects | Yes | As they stood, including anything switched or turned since the song loaded. The app has always kept these (saved about a second after each change). |
| Mixer | Yes | Faders, sends, EQ, the act, venue and monitor set-ups, as they stood. Also always kept. |
| The carry lock | Yes | A locked rig wakes up locked. |
| Finished loops | Yes, stopped | Every loop that was finished comes back on its track, at its length, with the tempo, in step with the others. Nothing plays by itself: press **All** (All start), or a track's own switch. |
| An overdub that was finished | Yes | Still as an overdub, so Undo still takes it off. One that was hidden by Undo comes back hidden. |
| The bank and the current track | Yes | Only when loops came back. |

## What does not come back

- **A recording or overdub that was still being made at that moment.** A first recording that was not
  closed is gone. A loop that was being overdubbed comes back as it was before that overdub.
- **Which loops were playing.** They all come back stopped. A few seconds of silence have passed, so
  starting them is your call.
- **A loop's stereo part** (28 Dec 2026, [effects.md](effects.md), "Stereo from a chain"). A loop recorded with a
  stereo effect on comes back as the one signal the room hears: complete, but narrow in the recording mix and the
  in-ears until it is recorded again.
- **A looper layout that was being tried and not saved** (the builder's Try). The song's saved layout
  loads, and loops made in the tried layout are not put back into a different one.
- **A recording to disk.** It stops, as after any restart. The files written up to that point are kept.
- **Break music.** Nothing plays until Play is pressed, as always.
- **A virtual soundcheck** that was playing.
- **The tuner**, if it was on, is off.

## When it counts as a crash

Only when the app did not close the ordinary way **and** that was less than 15 minutes before this
start. So:

- The app crashes, or is killed, and starts again: a come-back.
- The power goes and the rig starts again within 15 minutes: a come-back.
- You close the app with its close button, use **Restart now** after putting a backup back, or the
  **Gig Rig: update** icon closes it for a new build: an ordinary start. The song comes back, loops do not (closing the app has always cleared them).
- The computer is shut down or restarted the ordinary way (its own menu, or a restart into the set-up screen): an
  ordinary start. Since 9 December 2026 the app answers the computer's request to close (`CloseWatch` in `src/Main.cpp`);
  before that a restart inside 15 minutes read as a crash. Proven in the cloud by asking the app to close as a shutdown does.
  Since 12 December 2026 also when the desktop's display goes first (seen on the W1: at a restart X closed a moment before the
  app was asked, and the old handler ended the app with code 1). The app's own display handler (`watchDisplay` in `src/Main.cpp`)
  waits up to five seconds for a sign of a shut-down (the closing signal, or `/run/nologin`) and then leaves `Closed on purpose.txt`
  and ends with code 0; with no such sign (the display died mid-set) it still ends as a crash, so the set comes back. The launcher
  never starts the app again while the computer is shutting down.
  **18 December 2026, the W1: neither was enough.** A restart of the whole computer was read as a crash again. The computer's
  record showed why: the system stopped the desktop and, 0.27 seconds later, simply ended every program the log-in had left
  running. The app was never asked to close, and the sign the display handler waits for came 14 thousandths of a second too late.
  It happens only to an app that was opened from another program's window (the update script, or Claude working on the rig):
  an app the desktop opened by itself at the log-in has a place of its own in the system's books and IS asked to close (the
  Rig screen's Shut down, tried the same day: asked, closed in 0.19 s, an ordinary start after). So `linux/update.sh` now opens
  the app in a place of its own too, and:
  So `linux/install.sh` now fits a small service, `gigrig-close`, which the system stops BEFORE the log-in's programs; its stop
  step asks the app to close and waits up to five seconds for it (`linux/gigrig-close-test.sh`, run by CI, holds the step: it
  asks only at a real shut-down, waits for the app, and never hangs a shut-down). It needs `linux/install.sh` run once. The same
  road serves the Rig screen's **Shut down** button. Proof on the W1: see the pull request that added it.
- The rig is switched off at the wall after a gig and switched on the next day: an ordinary, fresh
  start. Last night's loops are removed, never played.

## What you see

- **The Looper** shows the loops on their tracks, stopped. The looper log on the laptop's Looper tab
  has a line for each: "loop put back after a crash, stopped".
- **Every screen** (the board's screen, a tablet, a phone) shows one message for about 12 seconds:
  "Back after the app stopped unexpectedly at 9:42 pm. Song: "Wicked Game". 2 loops are back, stopped:
  All start plays them."
- **The start-up check stays closed.** It normally opens by itself on the board's screen at each start.
  After a crash it does not, so nothing covers the looper in the middle of a song. It is still one tap
  away: Rig, **Start-up check**.
- **Rig screen, Health:** a grey line **Recover** with the same sentence. If the drive will not take
  the loop files it turns amber and says so.
- **Rig screen, Crash recovery card:** the **Keep loops** switch and how many finished loops are on
  the drive now.
- **The report** (Copy report) has a part headed CRASH RECOVERY.

## Keep loops (on by default)

The song, effects and mixer always come back. **Keep loops** is only about the loops' sound.

While it is on, about half a second after a loop closes or an overdub finishes, the app copies that
loop to the computer's own drive, in the background. A 30 second loop is about 11 MB at 96 kHz (twice
that with an overdub, and once per socket for a track that records two or three sockets apart).
Stopping, starting and Undo write nothing but a short list. Clearing a track, or loading another song,
removes its files.

Switched off, nothing is written and any loop files are removed at once.

If you ever suspect the copying of causing a click (it should not: it is never done by the part of
the app that makes the sound), switch it off and tell Claude.

## Trying it (no gear needed)

1. Open the app. On the Looper tab pick a song, and record a loop on track 1 with the on-screen
   switches (press switch 1, wait a few seconds, press it again). Record a second loop if you like.
2. Change something you would notice: a mixer fader, an effect switched off.
3. Wait two seconds.
4. Kill the app without closing it:
   - **Windows:** press the Windows key, type `cmd`, press Enter. In the black window type
     `taskkill /f /im GigRig*` and press Enter.
   - **The rig (Linux):** in a Terminal type `pkill -KILL GigRig` and press Enter. The launcher opens
     the app again by itself.
5. On Windows, open the app again.
6. Look: the same song is in the Song box, the loops are on their tracks, stopped, the fader and the
   effect are as you left them. Press **All**: the loops play.
7. Press **Copy report** and paste it to Claude.

## For a later Claude: how it works

Logic in `src/Recovery.*` (no screen), the looper's part at the end of `src/Looper.cpp`, checks in
`src/RecoverySelfTest.cpp` (part `recover`). Everything lives in the settings folder under `Recovery`
(`~/.config/GigRig/Recovery` on the rig), which is never in a backup:

- `Running.txt`: written at the start, touched every 5 seconds, removed when the app closes the
  ordinary way (`Recovery::endCleanly`, from the window's destructor). Found at a start, the last run
  ended badly; its `alive =` time says when. `recovery::isComeBack` is the 15 minute rule.
- `Closed on purpose.txt`: written by `linux/update.sh` just before it asks the app to close (the
  app does not get to close the ordinary way then). Found at a start, it is removed and the start is
  an ordinary one.
- `Last song.txt`: the loaded song's name, written when it changes. `Recovery::begin` loads it with
  `SongBook::load (index, why, false)`: the looper layout only, as the app's start always did for the
  first song, because the effects and mixer come back from `effects-rack.txt` and `mixer.txt`.
- `Loops.txt` and `Track N - <number>.loop`: the list of finished loops and one file each (raw 32-bit
  samples, each lane's loop then each lane's overdub, with a check number). A new file is written
  first, then the list, then files the list no longer names are removed, so the list only ever names
  whole files. A file that is cut short or does not add up is left out.
- `recovery.txt` (the settings folder itself, so it is backed up): `keep loops = yes`.
- **Not before the Scarlett's start-up reopen** (14 Dec 2026, found on the W1): a Scarlett is opened once more 1.5 s after the
  first open (`AudioEngine::reopenScarlettIfDue`), and that prepares the looper again, which empties every track. The loops were
  put back at 0.03 s and wiped at 1.5 s while every screen said "1 loop is back". `Recovery::tick` now waits for
  `AudioEngine::startUpReopenDue()` to be false before it reads the files (a check holds it, `holdStartUpReopenForTest`).

The looper's part:

- At the end of each block the audio thread says what each track holds (`Looper::publishKept`: a few
  atomic numbers, no lock, no disk). `audio` changes whenever a loop buffer was written.
- `Looper::copyTrack` (the background thread) copies a quiet track out, then waits until no block that
  ran during the copy is still running and checks `audio` has not moved. If it has, the copy is thrown
  away and tried again later. `LoopKeeper::step` waits 400 ms of quiet first.
- `Looper::restore` allocates buffers the looper's own size and fills them (background thread);
  the audio thread swaps them in at its next block (`applyRestore`: a swap of vectors, no copy, no
  free), after any song that is waiting, and only if the looper holds nothing and is set up for the
  same song at the same rate. `recovery::readSet` has already held the list to the song's name, its
  looper layout (`recovery::layoutMark`) and the rate.

Rules to keep:

- **Keeping loops must change no sample** (a check), and the audio thread never waits for it.
- **Put back, the loops must play sample for sample as on a rig that never crashed** (a check).
- **Never half a loop**: nothing is copied while a track is being recorded, overdubbed or folded.
- **Loops are never put back into another song, layout or sample rate**, and never from another night.
- The words in `Running.txt`, `Last song.txt`, `Loops.txt` and `recovery.txt` are on Tom's disk:
  never rename them, only add. The `.loop` file's layout may only change with a new first line
  (`GRLOOP1`), so an older file is refused, not misread.
- The page: live `recover` (`back`, `done`, `text`, `keep`, `kept`, `can`), order `recover.keep`.
  `remote/core.js` `startCheckAtPowerOn` leaves the start-up check closed when `recover.back`.

Not done, and worth knowing:

- A loop is on the drive about half a second (plus the writing) after it is finished. A crash inside
  that half second loses that loop or that overdub.
- An audio interface that drops out and reconnects still clears the loops (the looper is prepared
  afresh). The same files could put them back; not built.
