# The safety net: backing up and putting back

Built 3 Dec 2026. The code is `src/Backup.*` (no screen), the screen is the **Rig** screen of the remote page
(the tablet, the phone and the board's own screen), and the checks are `src/BackupSelfTest.cpp` (part `backup`).

## What it is for

Tom's songs, effect presets, mixer set-ups and the app's settings live on the rig's own drive. If that drive dies,
or a power cut or a bad change spoils something, one press on a USB stick gets him back to how things were.

## What a backup holds

- **The songbook** (19 Dec 2026): every song's words and chords, the folders and the setlists live in `Documents/GigRig/Songbook`, so they are in every backup and come back with a restore (`docs/songbook.md`).

- Everything in `Documents/GigRig` **except** `Recordings`, `Break music`, `Test takes`, `Amp captures` and `Backups`.
  Those are big, and are kept some other way: recordings copy to USB from the Recordings page, and the other three
  are Tom's own files he has elsewhere. Songs, effect presets, effect captures, amp models, response files, kick
  sounds, mixer set-ups and the Notes file are all in it.
- Every file in the app's settings folder (`~/.config/GigRig` on the rig, `AppData\Roaming\GigRig` on Windows) **except**
  `lock.txt`: putting a backup back must never lock the controls.
- Some settings files belong to one computer: `audio-settings.txt` (the sound device), `audio-tuning.txt` (the two speed switches), `loop-timing-2.txt` and
  `driver-delay.txt` (that computer's own measured timing), and since 4 Dec 2026 `health-log.txt`, `clock.txt`, (5 Dec 2026) `brightness.txt` and (6 Dec 2026) `spare-drive.txt`
  (that computer's own health history and clock shift, `docs/health-warning.md`). They are backed up, but put back only on the computer that
  made the backup (its name is the `computer:` line in `About this backup.txt`). So a backup from the laptop can be put
  onto the rig computer to move Tom's songs, presets and mixer across, and the rig keeps its own device and timing.
  Backups made before 3 Dec 2026 have no `computer:` line and put everything back.

A backup is a folder named by its date and time, inside `GigRig backups` on the USB drive (or `Documents/GigRig/Backups`
for one kept on this computer). Inside it are `Documents` and `Settings`, laid out exactly as on the rig, so the files can
be copied back by hand too. `About this backup.txt` lists every file and is written **last**: a folder without it is a
backup that did not finish, and the app never offers it.

Every file is read back from the drive and compared with the original before the backup counts as done. If anything
goes wrong part way, the half-made folder is deleted.

## Putting one back

1. **Put one back** on the Rig screen, pick the backup, say yes. The app reads it from the drive into the settings
   folder's `Restore pending` folder and checks every file. **Nothing in use changes yet.**
2. **Restart now** (or close the app and open it again). At the start, before anything reads a setting, the app:
   - keeps what is there now as a backup called `Before restore <date>` on this computer (so a restore can be undone
     by putting that one back),
   - puts each file from the backup in place (each one written whole beside the old one and then swapped in, so a power
     cut can never leave half a file),
   - then deletes `Restore pending`.
3. The health list and the report say what was put back.

Files that are **not** in the backup are left alone: a song made after the backup stays.

A power cut during step 2 is safe: `Restore pending` is still there, so the next start finishes the job (and does not
make a second "Before restore" copy of the half-done state). A restore that was still being read from the drive when
the app closed is thrown away.

On the rig, **Restart now** ends the app with code 75 and its launcher (`linux/install.sh` writes it) opens it again.
On Windows and the Mac it starts a new copy with `--wait-for-window`, which waits up to 15 seconds for the old window
to close.

**Moving to a new computer:** a backup made on another computer leaves that computer's audio settings and measured
loop timing behind (see "What a backup holds"), so the new computer keeps its own. Run the latency test once on the new
computer. A backup made before 3 Dec 2026 has no `computer:` line and brings them all: run the latency test after it.

## Saves and power cuts

Every settings, song, preset and mixer file the app writes goes through JUCE's `File::replaceWithText`, which writes a
hidden file beside the old one, flushes it to the disk and then swaps it in. A power cut while saving leaves the old
file or the new one, never half of either. Keep it that way: never write one of Tom's files with a plain
`FileOutputStream` over the old file.

## Never rename

`GigRig backups`, `Backups`, `About this backup.txt` and its `made:`, `made-at:`, `build:`, `files:`, `bytes:` and
`file:` lines, `Restore pending`, `Ready.txt`, `Kept before.txt`, `Before restore` and `Notes for Claude.txt` are on Tom's
disk and his USB sticks: only add.

## The health list

`src/Health.*` works out one line per thing that must be right before a gig, from what the rig already knows; RemoteApi
fills its inputs and sends the lines in `live` ten times a second. Green, amber (**Check**) or red (**Fix first**):

| Line | Green | Amber | Red |
|---|---|---|---|
| Audio | open, 96 kHz, 128 samples or less | buffer over 128, or under 88 kHz | no device open |
| DSP | busiest block under 100% | 100 to 174%, or over that only now and then (the computer, not the effects: `docs/health-warning.md`) | 175% or more, and it keeps coming (85% until 19 Dec 2026) |
| In | every socket in use has reached -50 dBFS since the start (or **Check again**) | one not heard yet, one that touched full scale, or none in use | |
| Song | a song loaded with no problems | none loaded, or it loaded with a problem (a preset not found ...) | |
| Late | no late blocks | 1 to 9 | 10 or more |
| Trend | the last 7 days no worse than the 30 before | dropouts, overloads or crashes coming more often (`docs/health-warning.md`) | |
| Pedal | RC-600 or board heard | neither | |
| Disk | 20 GB or more free for recordings | 5 to 20 GB | under 5 GB |
| Backup | made in the last 7 days | older, or none | |
| Restore | | a backup waiting for a restart | a restore that failed at the start |
| Spare | marked as good (only there once a spare drive is set up, `docs/spare-drive.md`) | a copy that did not finish, the drive missing, running from the spare, or the reminder to mark as good | running from a spare whose copy never finished |
| Lock | (a grey note while locked) | | |

The lines are also in the report, under HEALTH. Change the limits in `src/Health.cpp` and its checks together.

**In** and **Song** were added for the start-up check (3 Dec 2026, `docs/remote.md`, "The start-up check"). "In use" means the
mixer's channels that are on (not in-ear channels, which share a voice's socket), or with the mixer off the effects chains that
are on. The loudest each socket has been is kept by `AudioEngine::inputHeld`, beside the meters, and changes no sample.
