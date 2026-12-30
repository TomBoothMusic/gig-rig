# Finished recordings to Google Drive

Built 29 December 2026 on Tom's ask: "once I'm on my own Wi-Fi", masters and client copies only. **Not tried on the rig
until Tom says so.**

When the rig is back home and joined to the home Wi-Fi, and nothing is recording or playing back, it copies every
finished master and every client copy to a folder in your Google Drive called **GigRig recordings**, one folder per
recording, named as on the rig. You do nothing after the first set-up. No Claude session needs to be running: the rig
looks by itself every ten minutes.

## What goes up, and what never does

- **Goes up:** each finished master (`Master <time>.wav`) and each client copy (the MP3 or CD-quality WAV made by
  **4 Client copy**).
- **Never goes up:** the raw tracks, stems, the recording mix, a master that was cut short or that a crash left half written (its name says "(being written)"), or anything else on the rig.
  A night's multitracks are around 41 GB, which is why they stay on the rig and go to USB as before.

## When it uploads

All of these must hold at once:

1. The rig is joined to the **home Wi-Fi** noted at set-up. On any other Wi-Fi, on the rig's own hotspot, or on a network
   cable alone, it waits. It also waits while the internet goes out some other way than that Wi-Fi, so a phone plugged
   in with USB tethering at home never carries a recording over its data (`docs/rig-wifi.md`, "Internet from the phone").
2. The app is **free**: not recording, not playing a soundcheck or a master, not tuning a vocal, not making a client copy,
   and gig mode is off. If any of those starts while a file is going up, the upload stops within ten seconds and that file
   goes up from the start at the next look. (Google only keeps a file once the whole of it has arrived, so a stopped upload
   leaves nothing half-done in Drive.)
3. The file has not changed for a quarter of an hour (a master still being written waits, and Tom has time to answer Keep or
   Discard before it goes).
4. The internet's way out is the home Wi-Fi itself, for IPv6 as well as IPv4 (a tethering phone's IPv6 way out can win
   over a home Wi-Fi that has none).

One file Drive refuses never holds up the others: it is tried again at the next look.

It works gently: the lowest priority on the processor and the drive, and at most 2 MB a second on the internet.

## What it never does

- It never deletes or changes anything, on the rig or in Drive. A file already in Drive is never written again. Deleting a
  recording on the rig leaves its copy in Drive, and deleting one in Drive leaves the rig alone.
- It never asks Google for your other files: the sign-in only lets the rig see the files it put there itself.
- Your Google sign-in is kept by rclone in its own file, which only your user on the rig can read. The app and the report
  never see it.

## Setting it up (once, at the rig's own screen)

1. Make sure the rig is on the home Wi-Fi (the Rig screen's Wi-Fi line says **home**).
2. Open the **Terminal** on the rig.
3. Type `~/gig-rig-code/linux/drive-upload.sh setup` and press Enter.
4. If it asks for the computer's password, type it and press Enter (it is installing the program **rclone**).
5. A browser window opens at Google's sign-in. Pick your Google account, then press **Allow**.
6. The Terminal says **Done** and names your home Wi-Fi. Close it.

The first look is within ten minutes. In Google Drive, the folder **GigRig recordings** appears once the first master has
gone up.

## Checking on it

- **Copy report** on the Recordings tab has a line `DRIVE UPLOAD:` saying what it is doing now, when the last upload was
  and how many files are waiting.
- In the Terminal, `~/gig-rig-code/linux/drive-upload.sh status` lists every file still waiting.
- Each recording's folder on the rig gets a small file **Uploaded to Drive.txt** listing what went up and when.

## Stopping it

- `~/gig-rig-code/linux/drive-upload.sh off` stops the ten-minute look (`on` starts it again).
- `~/gig-rig-code/linux/drive-upload.sh remove` is the way back: the timer is gone and the rig forgets the Google sign-in.
  Files already in Drive stay there, and nothing on the rig is touched.

## For a later Claude

- The script is `linux/drive-upload.sh`; its five rules are at its top. **Never weaken them.** CI runs
  `linux/drive-upload-test.sh` against pretend `nmcli`, `pgrep`, `rclone` and `systemctl`.
- The app's part is `src/DriveUpload.*`: it writes `~/.config/GigRig/rig-busy.txt` (`busy: <word>`, `at: <seconds>`) on
  the message thread when the word changes and once a minute, and reads `~/gigrig/drive-upload/state.txt` for the report.
  Only the app's own window sets the busy file (`MainComponent`), so a self-test run beside the app by `linux/update.sh`
  never says "none" while the app records. The words `none`, `recording`, `soundcheck`, `master`, `tune`, `client copy`,
  `gig mode` are read by the script: never rename, only add (and add them to the script's test).
- The script's own files are in `~/gigrig/drive-upload/` (`drive-upload.conf` with keys `home`, `folder`, `timer`, `last`;
  `state.txt`; `upload.log`). Each recording's `Uploaded to Drive.txt` holds lines `<file> = <date and time>`: never rename.
- rclone is Ubuntu's own package; the remote is named `gigrig-drive` with Google's `drive.file` scope, using rclone's
  shared sign-in. If Google ever slows that down, rclone's guide explains making your own sign-in for it.
