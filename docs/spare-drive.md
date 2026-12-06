# The spare drive: going back a whole system in one step

Built 6 Dec 2026 (Tom's idea of 4 Dec). **Not tried on the mini PC until Tom says so.** The copying is
`linux/spare-drive.sh`, the app's side is `src/SpareDrive.*` (no screen), the card is on the **Rig** screen, and the
checks are `linux/spare-drive-test.sh` (run by CI against pretend drives) and `src/SpareDriveSelfTest.cpp` (part `spare`).

## What it is for

The mini PC has room for two drives. The **main drive** is the one the rig runs from every day. The **spare drive**
sits beside it and holds a whole copy of the rig as it was the last time you pressed **Mark as good**: Ubuntu, the
app, its settings, your songs, presets and mixer set-ups.

If the main drive ever goes wrong (an update that broke something, a setting that was spoiled, or the drive itself
dying), you start the computer from the spare drive and you are back on the rig as it was on the day you marked it.

It is a copy made **only when you ask**. Nothing is copied by itself, so a bad change on the main drive can never
reach the spare.

It does not replace the USB backup (`docs/backup.md`). The backup keeps your songs and sounds safe outside the
computer. The spare drive gets the whole rig going again in a minute. Use both.

## What is copied and what is not

Copied: everything on the main drive, including every build of the app in `~/gigrig/builds`, the settings, and
everything in `Documents/GigRig` except recordings.

Not copied:

- **Recordings.** They are big, and they are kept by copying them to USB from the Recordings page.
- Scratch files the computer makes again by itself.

So after going back to the spare, the songs and sounds are as they were on the day it was marked. If you have made
songs since, put your newest USB backup back (Rig screen, **Put one back**) and they return.

## Setting it up (once, about 10 minutes)

Do this after the mini PC set-up day is finished and the rig works.

1. Switch the mini PC off and unplug it. Fit the spare drive in the second slot. Start the computer.
2. Open a Terminal (press Ctrl + Alt + T).
3. Type this and press Enter. It asks for the computer's password.

   ```
   sudo ~/gig-rig-code/linux/spare-drive.sh setup
   ```

4. It shows the drive the computer started from, marked **never touched**, and then the drive it found for the
   spare, with its size, its name, its serial number and what is on it now. **Read this.** Everything on the spare
   drive is about to be wiped.
5. It asks you to type the last four characters of the spare drive's serial number, and then the word `WIPE`. Any
   other answer stops with nothing changed.
6. It says **The spare drive is ready.** Nothing is on it yet.

From now on the Rig screen has a **Spare drive** card, and the health list a **Spare** line.

## Mark as good

Press it when the rig has just proved itself: after a gig that went well, and always before an update.

1. On the Rig screen, find the **Spare drive** card.
2. Press **Mark as good**, then **Mark as good** again on the question.
3. The card says **Copying** and which of its four steps it is on. The first copy takes the longest (some minutes).
   Later ones only copy what changed.
4. When it finishes the card says **Spare marked as good today** and the build it holds.

The copy works the drive hard, so **not during a set**. The app refuses it while a recording or a virtual
soundcheck is running. The rig can be used while it copies, and closing the app does not stop it.

If the copy stops part way (the power went, say), the card and the health line turn amber and say the spare can not
be relied on. Press **Mark as good** again.

In a Terminal the same thing is `~/gig-rig-code/linux/spare-drive.sh mark-good`, and
`~/gig-rig-code/linux/spare-drive.sh status` says how things stand without changing anything.

## The reminder

The rig reminds you, and never copies by itself (Tom, 6 Dec 2026). The **Spare drive** card shows an amber note, and
the health list's **Spare** line turns amber (so the start-up check shows it too), when either of these is true:

- The build in use has run for 3 hours or more on this computer and the spare still holds another build (or nothing
  yet). Three hours is about one gig, so this appears the next time you start the rig after an update's first gig.
- The spare was marked more than 30 days ago, so songs and settings made since are not on it.

If the gig went well, press **Mark as good** and the reminder goes. If the new build was no good and you went back a
build, the reminder goes by itself, because the rig is running what the spare holds again.

## Going back: starting from the spare

1. Switch the computer off.
2. Switch it on and tap **F7** again and again until a short list of drives appears. (F7 is the start-up menu key on
   the Acemagic W1 as far as is known. If nothing appears, try F12 or Esc. This is to be confirmed on set-up day.)
3. Pick the spare drive with the arrow keys and press Enter. It is the one with the spare drive's name; it may be
   shown as "UEFI OS".
4. The rig starts as it was on the day it was marked. The Rig screen's **Spare** line is amber and says
   **RUNNING FROM THE SPARE DRIVE**, so you always know.

Play the gig. Nothing on the main drive has been touched, and the computer still starts from the main drive the
next time unless you pick the spare again.

If the main drive has died altogether, most computers start from the other drive by themselves.

**Afterwards, at home**, there are two ways to put things right:

- Start from the main drive as usual and fix it there (for example `linux/rollback.sh` to go back a build).
- Or make the main drive a copy of the spare. Start from the spare, open a Terminal and type
  `sudo ~/gig-rig-code/linux/spare-drive.sh copy-back`. It asks you to type `COPY BACK`. What was on the main drive is
  replaced, apart from its recordings. Then restart.

## Stopping using it

`sudo ~/gig-rig-code/linux/spare-drive.sh off` forgets the spare drive. Nothing on it is touched, and the card and
the health line go away.

## For Claude

**The rules** (at the top of the script; `linux/spare-drive-test.sh` holds it to each one, do not weaken them):

1. It never writes to the drive the computer started from. The drive to write to is found by its serial number,
   written down at set-up, and checked again before every copy. The drive it runs from must also be the one the
   set-up expects.
2. It writes only to the two partitions made at set-up, found by their ids on that drive, and only after seeing
   them mounted where it expects.
3. A drive with anything mounted from it is never wiped and never copied onto.
4. A copy that did not finish is said to be unfinished, on both drives, until one finishes.
5. The computer's own start-up order is never changed. The spare starts only when picked (or when the main drive is
   gone). That is why the spare's start-up partition gets the standard file `EFI/BOOT/BOOTX64.EFI` and **no**
   `fbx64.efi`: that program would add the spare to the computer's start-up list.

**How the copy works.** `rsync` of `/` (one filesystem, so nothing under `/proc`, `/run` or a USB stick), then of the
start-up partition; then the main drive's two ids are swapped for the spare's in the copy's `/etc/fstab`,
`/boot/grub/grub.cfg` and `EFI/*/grub.cfg`. The copy is run at the lowest priority. `copy-back` is the same thing the
other way, onto the main drive's existing partitions.

**The app and root.** `setup` puts a root-owned copy of the script at `/usr/local/sbin/gigrig-spare-drive` and one
line in `/etc/sudoers.d/gigrig-spare-drive` that lets the rig's user run exactly `gigrig-spare-drive copy` with no
password, and nothing else. The app starts that one fixed command (`SpareDrive::launchForReal`); **nothing the page
sends is ever part of it** (a check). After an update that changes the script, `status` says the app's copy is
older and `sudo linux/spare-drive.sh refresh` renews it.

**Off until set up.** With no `/etc/gigrig-spare/spare-drive.conf` the app reads nothing else, starts nothing, and
the page has no card and the health list no line (checks). `install.sh` and `update.sh` never run this script.

**Files** (written by the script, read by the app; on Tom's disk, so never rename them or their words, only add):

| File | What |
| --- | --- |
| `/etc/gigrig-spare/spare-drive.conf` | `spare serial =`, `spare model =`, `spare root =`, `spare efi =`, `main serial =`, `main root =`, `main efi =`, `user =`, `set up =` |
| `/var/lib/gigrig-spare/Last good.txt` | `marked:`, `marked-at:` (seconds), `build:`, `took:`; written only when a copy finished |
| `/var/lib/gigrig-spare/Copying.txt` | there while a copy runs: `pid:`, `start:` (the computer's start id), `began:`, `step:` |
| `/var/lib/gigrig-spare/Not finished.txt` | the last copy stopped: `when:`, `why:` |
| `/etc/gigrig-spare/This is the spare drive.txt` | only on the spare: `marked:`, `marked-at:`, `build:` |
| `/etc/gigrig-spare/Not finished.txt` | only on a spare whose copy never finished |
| `~/gigrig/logs/spare-drive.log` | what the last copy started from the app said |
| `~/.config/GigRig/spare-drive.txt` | written by the app, only once a spare is set up: `build =`, `seconds =` (how long that build has run here, for the reminder). Belongs to one computer (`Backup::machineSettings`) |

**The page.** Live `spare` (only when set up): `is` (`ready`, `good`, `copying`, `unfinished`, `missing`, `onSpare`,
`onBadSpare`), `text`, `can`, `trouble`, `remind` (the reminder's sentence, empty when there is none). Order `spare.mark`. The rig decides every word; no serial number and no
path is ever sent. The health line: green when marked, a grey note when ready or copying, amber when unfinished,
missing, running from the spare or when the reminder is due, red when running from a spare whose copy never finished.

**Not proven:** anything on a real computer. In particular that the W1 offers the second drive in its start-up
menu, that Ubuntu's signed start-up files start from `EFI/BOOT` with Secure Boot on, and how long a copy takes.
The run sheet has the test.

## Questions for Tom

None open. Tom's answers (6 Dec 2026): a reminder is good (built, above); recordings stay off the spare; the spare
drive will be about half a terabyte.

The reminder's two numbers (3 hours, 30 days) are Claude's pick: `SpareDrive::remindAfterHours` and `remindAfterDays`.
