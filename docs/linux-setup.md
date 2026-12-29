# Setting up the rig computer (Linux)

This guide turns a computer into the rig's brain: it installs Linux, tunes it
for live audio, installs the Gig Rig app and makes the computer open the app by
itself when it is switched on. One script does nearly all of it.

There are two ways to use this guide:

- **Part A: try it on the Lenovo laptop, for free.** The laptop starts from a USB
  stick, so Windows is not touched. Optional: useful to prove the CQ12T and the
  app on Linux before money is spent.
- **Part B: set up the mini PC.** Written for the Acemagic W1 (Ryzen 7 8745HS, 16 GB, 1 TB,
  Windows 11 on it when bought), which Tom bought on 4 December 2026. It replaced the plan for an
  ASUS PN54; the GMKtec M8 he bought on 25 November was faulty and refunded.

Parts C to G apply to both: interface settings, the acceptance tests, updates,
Claude on the machine, and troubleshooting.

**Doing the mini PC in one sitting?** Tom's tick-as-you-go page for that day, the
"Mini PC set-up day" page in the Claude project (https://claude.ai/artifact/QK1T9rBayzL7Q3ZL7Fsf78), has Parts B, C and D of this guide in the
order they are done, with nothing else. This file is the reference behind it: when one
changes, change the other.

**Contents**

- [What is decided and why](#what-is-decided-and-why)
- [Part A: try it on the laptop from a USB stick](#part-a-try-it-on-the-laptop-from-a-usb-stick)
- [Part B: set up the mini PC](#part-b-set-up-the-mini-pc)
- [Part C: audio interface settings](#part-c-audio-interface-settings)
- [Part D: the acceptance tests](#part-d-the-acceptance-tests)
- [Part E: updating, and going back to an older build](#part-e-updating-and-going-back-to-an-older-build)
- [Part F: Claude on the rig computer](#part-f-claude-on-the-rig-computer)
- [Part G: troubleshooting](#part-g-troubleshooting)
- [What the script changes (for Claude)](#what-the-script-changes-for-claude)

---

## What is decided and why

| Choice | Decision | Why |
| --- | --- | --- |
| Linux | **Ubuntu 24.04 LTS** desktop (the newest 24.04.x download, **not 26.04**) | The app's automatic Linux builds are made on 24.04, so they run on it unchanged. Supported with fixes until 2029. The most written-about Linux, so answers are easy to find. Ubuntu's front page now offers 26.04 first: the builds have never been run on it, and the set-up relies on the X11 desktop that 24.04 has. |
| Realtime | The normal Ubuntu kernel, started with `preempt=full threadirqs` | Gives most of a "realtime kernel" with nothing extra to install. A full realtime kernel (Ubuntu Pro, free for personal use) is a later option only if the tests ask for it. |
| How the app reaches the interface | Directly, through ALSA, with the desktop sound system (PipeWire) switched off | The same idea as ASIO on Windows: one program owns the interface, nothing in between. |
| Start-up | Logs in by itself and opens the app; no screen lock, no sleep, no automatic updates | A gig machine must come up the same way every time and never change by itself before a set. |
| Builds | The numbered builds from the GitHub Releases page; older ones kept for a one-command rollback | Matches the rule that the gig machine runs a fixed, tested build. |

---

## Part A: try it on the laptop from a USB stick

About 45 minutes. Nothing on the laptop's own drive changes. When you are done,
switch off, pull the stick out and Windows starts as normal.

### What you need

- A USB stick of **32 GB or more** (it gets wiped).
- The laptop, its charger, the CQ12T and its USB cable. The RC-600 too, if you
  want to test the pedal.
- Your **BitLocker recovery key**, just in case. Starting from a USB stick should
  not ask for it, but if Windows ever does ask on the way back, you need it. Find it at
  [aka.ms/myrecoverykey](https://aka.ms/myrecoverykey) (sign in with your Microsoft
  account) and write it down or keep it on your phone.

### A1. Make the USB stick (on Windows, 15 minutes)

1. Download **Ubuntu 24.04 LTS** desktop from [releases.ubuntu.com/24.04](https://releases.ubuntu.com/24.04/): click **64-bit PC (AMD64) desktop image**. It is one large file ending in `.iso` (about 6 GB). Ubuntu's main download page offers 26.04 first, which is **not** the one to use.
2. Download **Rufus** from [rufus.ie](https://rufus.ie) (the "Portable" version is fine; nothing to install).
3. Plug in the USB stick. Open Rufus.
4. **Device:** your USB stick. Check the size so you do not pick the wrong drive.
5. **Boot selection:** click **SELECT** and choose the Ubuntu `.iso` file.
6. **Persistent partition size:** drag the slider to about **10 GB**. This lets the stick keep what you install between restarts. (Without it, everything is forgotten each time the laptop restarts. That still works for one test session.)
7. **Partition scheme:** GPT. **Target system:** UEFI.
8. Click **START**. If it asks about "ISO image mode" or "DD image mode", pick **ISO image mode**. If it offers to download extra files, say **Yes**.
9. Wait until the bar says **READY**, then close Rufus.

### A2. Start the laptop from the stick (5 minutes)

1. Leave the stick in. In Windows, open **Settings**, then **System**, then **Recovery**.
2. Next to **Advanced startup**, click **Restart now**, and confirm.
3. On the blue screen, click **Use a device**, then pick the USB stick (it may be called "EFI USB Device" or the stick's brand name).
4. A black menu appears. Choose **Try or Install Ubuntu** (it is picked by itself after a few seconds).
5. Ubuntu starts. An install window may open: choose **Try Ubuntu**, then close that window. **Do not install**: that would change the laptop's drive.

If the blue screen has no "Use a device", restart and tap **F12** as the Lenovo logo shows, then pick the USB stick from the list.

### A3. Install the rig software (15 minutes)

1. Click the top-right corner of the screen and connect to Wi-Fi.
2. Open **Firefox** (the orange fox on the left) and open this guide (github.com/TomBoothMusic/gig-rig, then `docs`, then `linux-setup.md`) so you can copy from it.
3. Open a **Terminal**: press **Ctrl + Alt + T**.
4. Copy this line, paste it into the Terminal (**Ctrl + Shift + V**) and press Enter:

   ```
   wget -qO- https://raw.githubusercontent.com/TomBoothMusic/gig-rig/main/linux/bootstrap.sh | bash -s -- --test
   ```

5. The script asks **Carry on? [Y/n]**: press Enter. It runs for several minutes and prints a green **OK** for each step. Near the end it checks the build with its self-test, which takes a few minutes with nothing showing.
6. At the end it says to **log out and back in once**. Click the top-right corner, then the power symbol, then **Log Out**. On the log-in screen click **Ubuntu** (no password).

### A4. Test the app

1. Plug in the Scarlett 18i16 by USB, on its own power supply, and switch it on (out of Easy Start: see [Part C](#part-c-audio-interface-settings)). With the CQ12T instead, set on the CQ **CONFIG**, **USB/SD/BT**, **USB/SD**: Sample Rate **96 kHz**, Stream Mode **Multitrack**.
2. Open a Terminal and type `~/gig-rig-code/linux/rig-check.sh`, then Enter. Look for **FAIL** lines. Kernel option WARN lines are expected on the stick unless you did the optional step below.
3. Click the **Show Apps** grid (bottom left) and open **Gig Rig**.
4. Do the tests in [Part D](#part-d-the-acceptance-tests).
5. Click **Copy report** in the app, paste it into a message to Claude (Firefox on the stick works), and paste the rig-check output too.

When finished: switch off from the top-right menu, pull the stick out, and switch on again. Windows starts as normal.

**Optional, for the full effect:** the full rig also starts Linux with three
extra settings that the stick does not have. To try them: at the black menu in
step A2.4, press **e**, find the line starting with `linux`, move to the end of
it (after `---` if there is one, put them before it), type a space and
`preempt=full threadirqs usbcore.autosuspend=-1`, then press **F10**. This lasts
for that one start only.

---

## Part B: set up the mini PC

About an hour, plus downloads. Everything on the mini PC's drive is wiped.

### What you need

- The mini PC, its power supply, a screen with HDMI or DisplayPort, a USB keyboard and mouse, and internet (a network cable is simplest; Wi-Fi works if the PC has it).
- The Ubuntu USB stick from Part A (or make one the same way; persistence does not matter here).

### B0. First start (Acemagic W1, 5 minutes)

The W1 comes with its memory and drive fitted and Windows 11 on the drive. Plug in screen,
keyboard, mouse, network cable and power and switch on: the ACEMAGIC logo and then Windows' first
set-up screen prove the PC works. Do not go through Windows' set-up; hold power for five seconds.
Windows is wiped in B2. Its licence is kept in the PC's firmware, so Windows can go back on later.

The brick is DC 19 V, 6.32 A (120 W), 5.5 x 2.1 mm plug. Its mains input is a cloverleaf (C5)
socket: Tom uses his own Australian C5 lead, not the US lead in the box.

### B1. BIOS settings (Acemagic W1, 15 minutes)

Acemagic does not publish this screen. The names below are the usual ones on these AMI screens,
not checked on this unit, so photograph every page looked through and send the photos to Claude.

1. Switch on and tap **Del** over and over (Acemagic's own list also gives **F2** and **Esc**).
   The first page should show the Ryzen 7 8745HS and about 16384 MB of memory.
2. Change these, if they are there:

   | Where | Setting | Set to | Why |
   | --- | --- | --- | --- |
   | Chipset or Advanced | **Restore AC Power Loss** (or "AC Power Loss", "Power On after Power Failure", "State After G3") | **Power On** (Always On; S0 for State After G3) | The rig starts the moment power reaches it: switch on at the wall and walk away |
   | Advanced, or Advanced, AMD CBS | **Power Mode**, **Performance Mode**, **TDP** or **cTDP** | **Balance** (or Quiet), or **35** W | A 65 W USB-C battery lead can run it, and it stays cool in the enclosure. The load check (Part D) is done with the cap on, so it proves the cap is enough |
   | Advanced | Wake on LAN / Power On By PCI-E | **Disabled** | |
   | Advanced, AMD CBS (if shown) | Global C-state Control | leave **on** for now | Turn off only if the glitch check finds trouble (Part G) |
   | Security / Boot | Secure Boot | leave as it is | Ubuntu works with it on |

3. Press **F4** (or **F10**) to save and leave.
4. After Ubuntu is on (B2), check **Boot**, **Boot Option #1** is **ubuntu**.

Older machines: the ASUS PN54 (never bought) used **F2** for settings, **F8** for the start-up list
and **Advanced, APM Configuration, Restore AC Power Loss**. The GMKtec M8 (returned) used **Esc** or
**Del**, **F7**, and called it **AC Power Lost Policy**.

Another make of mini PC: the same ideas apply. The BIOS key is often F2, Del or F1, and the boot
menu key F12, F11, F8 or F10. On an HP laptop or desktop the keys are **F10** (settings) and
**F9** (start-up list). On a Dell OptiPlex Micro the key is **F2**, the start-on-power setting
is **Power Management, AC Recovery = Power On**, and **SATA Operation** must be **AHCI** or
Ubuntu may not see the drive.

### B2. Install Ubuntu (20 minutes)

1. Plug in the USB stick, switch on, and tap **F7** for the boot menu on the W1 (if not, F12 or Esc; F12 on a Dell, F9 on an HP). Pick the USB stick (the **UEFI** line if it is listed twice). If no menu comes up, open the BIOS with Del and pick the stick under **Save & Exit, Boot Override**.
2. Choose **Try or Install Ubuntu**. In the installer choose **Try Ubuntu** first and check the
   Wi-Fi while Windows is still on the drive: the top-right menu should list your network, and
   `lspci -nn | grep -iE "network|ethernet"` in a Terminal names the chips (send a photo). The W1's
   Wi-Fi card is an M.2 2230 module of unknown make. If Linux has no Wi-Fi, carry on with the
   network cable: the rig never needs Wi-Fi for sound, and a cable to a small travel router does
   the tablet's job. Then double-click **Install Ubuntu 24.04** on the desktop.
3. Answer the questions:
   - Language and keyboard: English (Australia).
   - Connect to the internet if asked.
   - **Interactive installation**, **Default selection** (not "Extended").
   - **Install third-party software**: tick it (graphics and Wi-Fi drivers).
   - **Erase disk and install Ubuntu**.
   - Your name: anything. **Computer's name:** `gigrig`. **Username:** `rig`. Choose a password and write it down.
   - Untick **Require my password to log in** (the script sets this too).
   - Time zone: Hobart. (The clock on the rig's screens follows it, daylight saving included: `docs/health-warning.md`.)
4. When it says to, remove the stick and press Enter. The PC restarts into Ubuntu.
5. Skip through the welcome screens (no Ubuntu Pro, no sharing data).

### B3. Run the install script (20 minutes)

1. Open **Firefox** and open this guide (github.com/TomBoothMusic/gig-rig, then `docs`, then `linux-setup.md`) so you can copy from it.
2. Open a **Terminal** (**Ctrl + Alt + T**). Copy, paste (**Ctrl + Shift + V**) and press Enter:

   ```
   wget -qO- https://raw.githubusercontent.com/TomBoothMusic/gig-rig/main/linux/bootstrap.sh | bash
   ```

   The code is public (since late November 2026), so there is no GitHub sign-in. If the code is
   ever made private again, this line still works: it then shows a one-time code to type into a
   browser tab first.
3. Type your password when asked (nothing shows while you type; that is normal). It is asked once only: the
   script keeps it until it ends, however long the build takes.
4. Press Enter at **Carry on?**. It runs for several minutes with a green **OK** per step. Near the
   end it checks the build with its self-test: a few minutes with nothing showing.
5. At the end it says **Restart the computer now**. Do that.
6. The PC restarts, logs in by itself, and the **Gig Rig** app opens on its own after a few seconds.

### B4. Bring your sounds across from the laptop (15 minutes)

A fresh install knows none of your presets, songs or mixer set-ups. They are ordinary files, and
the same files work on Windows and on Linux. Do this once the app has opened on the mini PC.

**The easy way (build 244 or later on both):** back up on the laptop to a USB stick (tablet, **Rig**,
**Backup**), then on the mini PC turn the Remote screen on, open its page on the tablet, **Rig**, **Put one
back**, pick the stick's newest backup, **Put back**, **Restart now**. A backup from another computer leaves
`audio-settings.txt`, `loop-timing-2.txt` and `driver-delay.txt` behind by itself (`docs/backup.md`).
Recordings, Break music, Test takes and Amp captures are not in a backup: copy those by hand if wanted.
Then do step 8 below. **By hand**, as before:

1. On the laptop, **close the app**. Plug in a USB stick.
2. Open **File Explorer** and go to **Documents**. Copy the whole **GigRig** folder onto the stick.
   (It holds Effect presets, Songs, Mixer, Amp models, Responses, Kick sounds and Test takes. If
   the **Recordings** folder inside it is large, leave that one out.)
3. Still on the laptop: click the address bar of File Explorer, type `%APPDATA%\GigRig` and press
   Enter. Copy every file there onto the stick, into a new folder called **settings**, **except
   these three**: `audio-settings.txt`, `loop-timing-2.txt` and `driver-delay.txt`. Those hold the
   laptop's own audio device and timing measurements, which are wrong for another computer. The
   ones that do come across are `effects-rack.txt` (your four chains and their sockets),
   `mixer.txt` (the mixer as you left it), `kick-pad.txt`, `tuner.txt`, `break-music.txt`,
   `expression-pedal.txt` and `remote.txt` (whichever of them exist).
4. On the mini PC, **close the Gig Rig app** (it would otherwise write its own settings over
   yours when it closes). Plug the stick in and open **Files**.
5. Copy the **GigRig** folder from the stick into **Documents**. If it asks, choose **Merge**.
6. In Files, press **Ctrl + L**, type `~/.config/GigRig` and press Enter. Copy the files
   from the stick's **settings** folder into it, replacing what is there.
7. Start the app again (the **Gig Rig** icon, or restart the PC). The Effects tab should show
   your chains, the Songs tab your songs with a `*`, and the Mixer tab your act and venue names.
8. On the **Latency and audio test** tab, click **Measure latency** once, so the looper has this
   computer's own timing.

Later changes go the same way in either direction. Copying the folders never changes the app
itself, so it cannot break a build.

### B5. Check it

1. Open a Terminal and run `~/gig-rig-code/linux/rig-check.sh`. Every line should say **PASS**, apart from the interface lines if nothing is plugged in yet.
2. Do the tests in [Part D](#part-d-the-acceptance-tests).
3. Install Claude on it ([Part F](#part-f-claude-on-the-rig-computer)), so problems can be looked at on the machine itself.

### B6. The board's screen (optional, 10 minutes)

The board's own screen shows the same control page as the tablet, full screen (`docs/remote.md`,
"The board's screen"). It can be tried on any screen plugged into the mini PC before the board exists.

**The screen is the Newhaven 10.1 inch** (NHD-10.1-HDMI-A-RSXP-CTU, 1024 x 600, bought 11 Dec 2026). It is mounted
turned round (its plugs toward the back of the board, on the plywood board as in Rev C), so the script turns its
picture and its touch upside down by itself. It knows the board's screen by its size (1280 x 800 or smaller), so a
big monitor is never turned and always gets the ordinary desktop.

1. In the app, open the **Remote screen** tab and tick **Remote screen on**.
2. Plug the screen in: its power, its HDMI lead into the mini PC's HDMI socket and its micro-USB lead (the touch)
   into any USB socket of the mini PC. The W1 has **one** HDMI socket, so a monitor on it comes out first.
3. Open a Terminal and run `~/gig-rig-code/linux/board-screen.sh --on-start`, then restart the computer (or log out
   and in). From then on the page opens by itself on the board's screen at every start, the right way up, and touch
   lands where the finger is. Unplug the board's screen and plug a monitor in, and the page closes and the monitor has
   the ordinary desktop; plug the board's screen back and the page comes back by itself (it looks every second).
   While the page opens, the board's screen is held **black** (since 24 Dec 2026), so the desktop never shows on it
   or turns over: black, then the page. The black lifts by itself after two and a half minutes at most, so a start
   that goes wrong still shows the desktop and its warning. A monitor beside it is never blacked out. (The computer's
   own start-up pictures before the log-in, the maker's logo and Ubuntu's, still show the right way up.)
   **The loading screen** (27 Dec 2026): on the black, the logo inside a ring whose amber glow runs round while the rig
   starts, the build and what is loading in small lines (the interface and the song, read from the app's page once it
   answers), and the name (**Black Box** for now; `name = ...` in `~/gigrig/board-screen.txt` changes it). It stays
   up three seconds at least, and the page then opens on the same picture until the rig answers, so the two run into one.
   To try another logo, put a square PNG with a clear ground at `~/gigrig/splash.png` (the rig's own is `remote/logo.png`,
   drawn by `tools/make_app_icon.py`, which also draws the tablet app's icon). The picture is drawn by
   `linux/board-cover.py` (it needs `python3-pil`, which `install.sh` adds; without it the cover is plain black).
   Pulling only the screen's own power and putting it back (its lead left in) is covered too: the desktop turns the
   screen back the right way up then, and the watcher, looking every second, turns it again under the cover. The screen's
   own blue "no signal" picture, while it waits for the computer's, is the screen's and can not be hidden from here.
4. Try it: tap **Mixer**, tap a fader, then press the **Up arrow** key a few times on a keyboard. The fader
   rises 1 dB a press and the top bar shows **Adj** with the fader's name and level. The arrow keys
   and the mouse wheel stand in for the Adjust knob until the board is built.
5. To leave the full-screen page for the desktop: **Alt+F4** on a keyboard, or the **Gig Rig: desktop** icon. To bring
   it back: the **Gig Rig: board screen** icon (both are in **Show Apps**, bottom left; right-click one and **Pin to
   Dash** to keep it handy). The app keeps running throughout.
6. If anything looks wrong, `~/gig-rig-code/linux/board-screen.sh --check` says which screen it takes for the board's,
   how it is turned and which touch devices it found, and changes nothing.

If the picture should not be turned (a different screen, or the right way up on the bench): `--turn 0`; `--turn 180`
turns it again. If the page is too big or too small: `--zoom 1` is smaller, `--zoom 1.25` bigger (it is worked out from
the screen's size: 1 on the Newhaven). These are kept in `~/gigrig/board-screen.txt`. A monitor and the board's screen
both at once (a monitor on a USB-C socket): the page goes on the board's screen only with Chromium
(`sudo snap install chromium`); Firefox opens where it likes. When a monitor is plugged in or out beside the
board's screen, the desktop moves windows about, so the plug watcher opens the page again on the board's screen and
puts its touch back on it (23 Dec 2026, the W1 with Tom's USB-C monitor). The page is then made full screen (snap
Chromium opens it in an ordinary window), and any other window left on the board's screen, such as the app's own, is
moved onto the monitor; with the board's screen alone nothing is moved. To undo it all: `--off`.

**A camera monitor as a stand-in screen.** It should show the page over HDMI like any monitor,
but most camera monitors have no touch over USB, so use the mouse to tap and the arrow keys for
the Adjust knob. A small 1280 x 720 monitor counts as the board's screen (not turned); a 1920 x 1080 one does not:
name it with `output = HDMI-A-0` in `~/gigrig/board-screen.txt` (the name `--check` shows).

---

## Part C: audio interface settings

The app's **Latency and audio test** tab has three boxes in its top row:
**Audio device**, **Rate** and **Buffer**. Whatever you pick there is
remembered, so after every restart the app opens the interface the same way.

**The Scarlett 18i16 is the rig's interface since 12 December 2026** (Tom: "I'll be using the Scarlett from now on").
The CQ12T part below is kept for going back to it, or for testing on the laptop; the app still knows a CQ by its name.

### Allen & Heath CQ12T (the test interface until 12 Dec 2026)

1. On the CQ: **CONFIG**, then **USB/SD/BT**, then **USB/SD**: Sample Rate **96 kHz**, Stream Mode **Multitrack**, Source Point **Post Preamp**. The CQ sets its own rate here, so the app's Rate box shows only 96 kHz.
2. In the app: **Audio device** the CQ, **Buffer 128** (64 opens too, but on the W1 the DSP figure spiked on its first night, 9 Dec 2026: 128 until that is solved). On Linux one interface is listed several times; choose the line that starts **ALSA** and ends **Direct hardware device without any conversions**. The first time, the app picks a CQ line by itself and opens it at whatever buffer Linux offers, so set **Buffer 64** by hand once; it is remembered after that.
3. There is no "safe mode" on Linux: that was a setting of the Windows driver.
4. The routing is the same as on Windows (see the README): returns 1 to 6 land on channel 9, channel 10, ST1 and the USB stereo channel.

Expected: all 16 inputs and 16 outputs show. If the CQ on Linux shows fewer, that is worth knowing and a finding to report (it is one of the open questions in the design doc).

### Focusrite Scarlett 18i16, 4th generation (the rig's interface)

Tom's pick since 7 Dec 2026 (it replaced the MOTU UltraLite mk5), bought 11 Dec 2026 and on the W1 since that night.
**Proven on the W1** (builds 424 to 433): sound at 96 kHz / 64 and 48 kHz / 32, Gain, Inst and the output routing from
the app, the input layout and the rate switch. Air and Safe from the app (build after 435) and the step-by-step routing
below have not been tried on the unit yet.

1. It needs **Linux kernel 6.14 or newer** (its controls use the kernel's "FCP" driver) and the
   small helper program **fcp-support**. Ubuntu 24.04's first kernel is older, so check with
   `uname -r` and move to a newer kernel first if needed (the W1 runs 7.0). Sound itself is plain USB audio and
   works without either; the helper is for gain, 48 V, Inst, Air, Safe and the interface's own routing. The helper is
   installed by `linux/scarlett-controls.sh` (below, "The Scarlett's controls").
2. Set the interface's own routing **once** so that each of the computer's playback channels
   goes straight to an output: 1 to 4 to line outputs 1 to 4 (Out 1 to Out 4), 5 and 6 to headphone output 1 (IEM 1), 7 and 8 to
   headphone output 2 (IEM 2); and each input straight to the computer. The interface remembers
   it. (In the `alsa-scarlett-gui` program this is the Routing window's **Direct** preset.)
   **The headphone sockets** (12 Dec 2026): as the unit comes, and after the Direct preset, headphone outputs 5 to 8 play
   Mix A and Mix B, which are the computer's channels 1 and 2 (the main mix), not the in-ears (read on the W1). **The app
   sets them itself** once fcp-server runs: it makes analogue outputs 1 to 8 play PCM 1 to 8 (the rig's returns 1 to 8:
   OUT 1 to 4 and In-ears 1 and 2), which also takes the unit's own mixer, and with it anything its Direct monitor would add
   of the dry inputs, out of OUT 1 and OUT 2. It touches nothing else; the unit keeps it. It looks again every two
   seconds: a change made on the unit or in Focusrite's program is **put back**, and every screen warns for two minutes.
   The report's PREAMP GAIN part says so in its "Headphone sockets:" line (the name is older than the rest), and its
   "Unit's monitor knob:" line says how far the unit's big knob turns OUT 1 and OUT 2 down (fully up for the rig's own
   levels; the W1 read -10 dB on 12 Dec 2026). Only on the 18i16.
   **The S/PDIF output** (14 Dec 2026, the phone feed): the app also makes the coaxial S/PDIF output play PCM 9 and 10
   (the computer's outputs 9 and 10, past the rig's eight returns), with the same put-back; the "Headphone sockets:" line
   ends "S/PDIF out plays PCM 9 and 10 (the phone feed)" or "PHONE FEED NOT ROUTED". A problem there never makes OUT 1 to 4
   or the in-ears read as wrong. The coaxial output is always S/PDIF; the Digital I/O Mode only chooses the optical port.
   `docs/recording.md`, "The phone feed".
   **Firmware 3.0** (Tom's unit was updated on 12 Dec 2026 from 1.4.2323 to 3.0.2778, which brought Auto Gain and made Safe
   hold): it adds **monitor groups** (Main and Alt). An output in a group plays the group's own source, whatever its
   routing says, and after the update OUT 1 and OUT 2 played Mix A and Mix B again. So the app pins each group's source for
   outputs 1 to 8 to PCM 1 to 8 too, with the same put-back. The update also left the new **Master** at -127 dB (silent):
   the "Unit's monitor knob:" line now gives Master too, and every screen warns while the knob or Master turns OUT 1 and 2
   down 20 dB or more.
   On firmware 3.0 the **first stream after a start comes up unclean** (the W1, 12 Dec 2026: through a lead from OUT 1 into In 5
   the glitch check's tone had six times its own level of other sound, or bursts every 4.4 s, with no dropout or late block to
   show it); every open after it was clean. So the app opens a Scarlett **once more, 1.5 s after its first open in each run**
   (`AudioEngine::reopenScarlettIfDue`; never during a recording, soundcheck or test). The report says "Start-up reopen:".
   If the interface refuses that open (still letting go of the one before), the app tries twice more, a fifth of a second
   apart, and if it still refuses, the watch that opens a lost interface again does so **at the rate and buffer it last
   ran at**, never at the driver's own 512 (18 Dec 2026; it has not happened on the W1).
   **Take it out of Easy Start first** (11 Dec 2026, Tom's unit): a new Scarlett comes up as a
   USB stick ("Easy Start") and is held to 48 kHz. Switch it off, hold the **48V** button while
   switching it on, then switch it off and on again.
3. In the app: **Audio device** the Scarlett (the ALSA line that ends **Direct hardware device
   without any conversions**), **Rate 96 kHz**, **Buffer 64**: Tom's standard (12 Dec 2026, measured
   on the W1: 5.2 ms there and back, no glitches; the limit is the USB link, not the app). The app
   opens a Scarlett at 96 kHz / 64 by itself the first time it sees one, and keeps whatever is picked
   for it after that. If 96 kHz ever struggles, the fallback is **48 kHz / 32**.
   At 96 kHz it has 16 inputs and 14 outputs, at 48 kHz 20 and 18; the app names the most and,
   if the interface refuses them, opens with fewer and says so in the report's "Channels:" line
   (every socket the rig uses is among the first eight, so nothing is lost).
4. Run the latency and glitch tests (Part D). Done on the W1 on 11 and 12 Dec 2026: 5.2 ms at 96 kHz / 64,
   against the CQ's 9.3 ms.
5. The outputs: `docs/mixer.md`, "The output sockets". The main mix starts on Out 1 + 2 and
   the wedges on Out 3 and Out 4, each can be moved to any of the four (saved with the venue), and the
   in-ears are always on.

**The inputs** (Tom's layout, decided 12 Dec 2026; only inputs 1 and 2 of the 18i16 have Inst):

| Scarlett input | What plugs in |
|---|---|
| 1 (front) | Electric guitar, with **Inst** on |
| 2 (front) | Tom's vocal |
| 3 (front) | Duo partner's vocal |
| 4 (front) | Spare microphone |
| 5 (back, line) | Acoustic (right under input 1 on the side panel, for his dual lead) |
| 6 (back, line) | Spare acoustic |
| 7 and 8 (back, line) | Keys left and right |

The stomp needs no input: the board's own pad makes the kick inside the rig.

### The Scarlett's inputs (12 Dec 2026)

Every act, song, effects chain, the tuner and the looper name their input socket by the CQ12T's
wiring (vocal on socket 6, acoustic on 7, electric on 8, the bass made from the electric on 9, the
stomp on 10, the duo partner's vocal on 1). **No file is changed for the Scarlett.** Instead the
app moves the Scarlett's sockets onto those numbers the moment the sound comes in (the **Scarlett
inputs** switch, on by itself for any Focusrite interface; `src/InputPatch.h`):

| Scarlett socket | What plugs in | Lands on the rig's socket (the number in files) |
|---|---|---|
| In 1 | Electric (Inst) | 8 |
| In 2 | Tom's vocal | 6 |
| In 3 | Duo partner's vocal | 1 |
| In 4 | Spare mic | 5 |
| In 5 | Line: acoustic (right under the electric on the side panel, for the dual lead) | 7 |
| In 6 | Line: spare acoustic or anything else | 4 |
| In 7 | Line: keys left (or the duo partner's instrument) | 2 |
| In 8 | Line: keys right | 3 |
| In 9 and 10 | **Loopback** (the Scarlett's own copy of OUT 1 and 2): heard as silence, see below | 9 and 10 |
| In 11 and up | (digital inputs, unused) | as numbered |

**Every screen names the Scarlett's own socket** (the Electric's From says In 1), and a socket
picked on a screen is saved as the rig's number, so acts made on the Scarlett still work on the CQ.
The Gain, 48V and Inst of a channel go to the Scarlett socket its lead is in. The report has an
"Inputs:" line with the table as it is in use.

**Tom's layout (12 Dec 2026).** The electric is on In 1 because only In 1 and In 2 of the 18i16
have Inst (Hi-Z): a guitar on In 3 to 8 would sound dull. If his leads go in differently, change the
one table `inputs::scarlettRig` in `src/InputPatch.h` and this table.

**The Loopback (12 Dec 2026, found on the W1).** The Scarlett hands the computer two more inputs after
its eight: Loopback 1 and 2, a copy of what the computer sends to OUT 1 and 2 (on the 18i16 and 18i20 its
inputs 9 and 10 at every rate; on the 16i16 7 and 8). Tom's CQ-era act still had the Bass channel on
socket 9 and the Stomp on socket 10, both on, so the main mix came straight back into itself in a steady
loop that only the limiters held (the feedback guard waits for a sudden howl, and this was not one).
**The app now hears those two inputs as silence, always** (`inputs::loopbackFirst`, at the door in
`AudioEngine::processInner`), so nothing can feed the mix back through them whatever an act says; the
latency ping, glitch check and play-through still see them as they are. Every screen calls them **Loop 1**
and **Loop 2**, a channel left on one is named in the rig warnings ("Choose another input (From), or switch
the channel off and save the act"), and the report has a "Loopback:" line. The kick's own socket (the Stomp
channel) is left out of the warning: it hears the kick on top of the silence, as on the CQ.
**The latency test and the Loopback** (14 Dec 2026, the W1): the ping comes back on the Loopback too, louder than on a lead and
about 24 samples (0.25 ms at 96 kHz) short of the true round trip. The test counts it as a copy inside the unit, like the CQ's
USB channels: a lead into any input is the answer, and the Loopback is used only when no lead heard the ping, flagged as "no
cable" in the report (`summarisePings`, `inputs::isLoopbackUnit`).

**The way back:** switch **Scarlett inputs** off (Audio tab, or the Rig screen's Audio card): the
Scarlett's socket N is then the rig's socket N, as in every build before 12 Dec 2026. Nothing on
the disk changed either way, and the CQ12T never gets the layout. The choice is kept in the
settings folder's `input-patch.txt` (`scarlett=scarlett` or `scarlett=straight`).

### Switching the sample rate (12 Dec 2026, Tom's idea)

An emergency switch for a night when 96 kHz struggles: the Rig screen's **Audio** card has
**96k / 64** (the standard) and **48k / 32** (the fallback); the Audio tab has one button that
goes to the other. It opens the interface again at that rate and buffer and remembers it for the
next start. The sound stops for a moment and **every loop is cleared**, so the page asks first. It
is refused while recording, during a soundcheck and while a latency test or glitch check runs. If
the interface will not take the rate, it goes back to the one it had and says so. Order
`audio.rate` (`docs/remote.md`).

### The Scarlett's controls (Gain, 48V and Inst from the app, 11 Dec 2026)

*Built 11 Dec 2026; not yet tried on the real unit.* The app's **Gain** knob, **48V** and **Inst** buttons (a channel's
Input page, `docs/mixer.md`, "Gain, 48V and Inst on the Scarlett") reach the Scarlett only while Focusrite's helper program
**fcp-server** runs. Ubuntu does not include it, so a script builds it once from one fixed, checked version of its code
(github.com/geoffreybennett/fcp-support). After that the computer starts it by itself whenever the Scarlett is plugged in
or the computer starts. `linux/install.sh` runs this script by itself when it sees a Scarlett plugged in.

1. **Not while playing**: starting the helper talks to the unit.
2. Open **Terminal** and type:

   ```
   ~/gig-rig-code/linux/scarlett-controls.sh
   ```

   Answer **y**, and type your password if asked. It takes about two minutes the first time.
3. It ends with `Card N: helper running, 4 Gain control(s) found`. Within a few seconds the app's Gain knobs stop saying
   **Not ready**.
4. To take it away again: `~/gig-rig-code/linux/scarlett-controls.sh --remove` (the app then shows **Not ready** and you use
   the knobs on the unit).

If it says the helper did not start, `journalctl -u fcp-server@N -n 40` (N from the message) shows why; paste that to Claude.
The app's report (**PREAMP GAIN**) says which card it found and which controls, or in a sentence why it cannot reach them.

Note: the app's tests and looper were written around the CQ's channel layout. They run on any
interface, and with **Scarlett inputs** on (above) every act and song works on the Scarlett unchanged; a few older
labels (like "the CQ's USB stereo channel") still name the CQ.

---

## Part D: the acceptance tests

The rig computer passes when all of these pass. They use the app's own
**Measure latency** and **Glitch check** buttons, described step by step in the
README (Stage 1, parts A and B2). Click **Copy report** after each and paste it to Claude.

| # | Test | Pass when |
| --- | --- | --- |
| 1 | `linux/rig-check.sh` | No FAIL lines. On the mini PC, no WARN lines either. |
| 2 | App report, first lines under STAGE 1 | Says **Audio thread: realtime**, and shows the interface with all its channels (Scarlett at 96 kHz: 16 in / 14 out; CQ: 16 in / 16 out). |
| 3 | Latency (README stage 1, part A, or **Measure latency** with no cable) | Scarlett at 96 kHz / 64: about 5.2 ms (the W1, 12 Dec 2026), at 48 kHz / 32 about 5.1 ms. CQ at 96 kHz / 64: no worse than the 9.3 ms the laptop gets on Windows. |
| 4 | Glitch check, 30 minutes, no playing needed | **Glitches: 0**. |
| 5 | Glitch check again, 30 minutes, RC-600 plugged in and a few switches pressed | **Glitches: 0**. |
| 6 | Play through it for 30 minutes (README stage 1, part B) | No clicks or gaps heard, dropout watch stays at 0. |
| 6b | **Load check:** mixer on, your act loaded, the heaviest song you have (amp model, delays, reverbs, a full looper layout), played for 10 minutes with loops running. Then **Copy report**. | In the report's **Dropout watch**: **Late blocks of audio: 0**, and **Busiest moment** under about 50% of the time available (Claude's rule of thumb, not a measured limit: under 50% leaves room for the effects still to come; 50 to 80% works but is worth a look; over 80% is too close). The Effects tab's **Processor** line says which chain is the heavy one. **Busiest moment** is one block, the worst since the watch began, so one stray reading over 100% with no late blocks is the computer looking away for a moment, not the load: the line under it says when it was and how many blocks took longer than their own time. Many of those is the real warning. |
| 7 | Mini PC only: switch off at the wall, switch on, time it | The app is up and the interface running with no keyboard or mouse touched. Note the time from power to sound (the design doc asks for start-up time to be checked early). Do it 5 times. |
| 8 | Mini PC only: close the app with its window's close button | It stays closed (a deliberate quit is not treated as a crash). After the next restart it opens again by itself. |
| 9 | Mini PC only: with the app open, a song loaded and a loop or two recorded, in a Terminal type `pkill -KILL GigRig` (a pretend crash) | The app is back by itself within a few seconds, and the sound with it, on the same song, with the loops back on their tracks, stopped (`docs/crash-recovery.md`). The board's screen says what came back and does not open the start-up check. |
| 10 | Mini PC only: the **Gig Rig: go back a build** icon, then **Gig Rig: update** | Each says which build it switched to, and the app's report shows that build number at the top after it is opened again. (Go back needs two builds on the computer: `~/gig-rig-code/linux/update.sh build-152` fetches an older one to practise with.) |

---

## Part E: updating, and going back to an older build

Update **between gigs, never on the day of one**, and run the glitch check after.

- **Update to the newest build, in one step:** press the Super key (the one with the Windows
  logo), type `Gig` and click **Gig Rig: update**. (Or in a Terminal:
  `~/gig-rig-code/linux/update.sh`.) It fetches the newest scripts and the newest build,
  checks the build with its built-in self-test, and only then switches to it. It asks for no
  password and touches nothing else on the computer. If the app is open it asks before closing
  it: say no and the new build is used the next time the app starts.
- **Install one particular build:** `~/gig-rig-code/linux/update.sh build-42`
- **Go back to the build before:** the **Gig Rig: go back a build** icon, or
  `~/gig-rig-code/linux/rollback.sh`, then restart the app. Run it with a build name
  (`rollback.sh build-41`) to pick one.
- **Check the computer's set-up:** the **Gig Rig: health check** icon, or `linux/rig-check.sh`.
- **Run the whole set-up again** (after an Ubuntu upgrade, or if the health check finds
  something): `~/gig-rig-code/linux/install.sh`. It is safe to repeat.
- **The board's screen** (the control page full screen on the PC's own screen): `~/gig-rig-code/linux/board-screen.sh`,
  `--on-start` to open it after every log-in, `--off` to stop. See [B6](#b6-the-boards-screen-optional-10-minutes).
- **Dimming the main screen down its HDMI lead:** `~/gig-rig-code/linux/screen-dimming.sh` says whether the screen can
  (it changes nothing); `--setup` installs the small program for it and `--try` dims the screen for three seconds
  (`docs/brightness.md`). Not run on hardware yet.
- **The spare drive** (optional, not proven on hardware yet): a second drive inside the computer that holds the whole
  rig as it was when you last pressed **Mark as good**; starting the computer from it goes back to that day.
  `sudo ~/gig-rig-code/linux/spare-drive.sh setup` sets it up, once. See `docs/spare-drive.md`.
- **The phone as break music over Bluetooth** (optional, not proven on hardware yet):
  `~/gig-rig-code/linux/break-music.sh`. See `docs/break-music.md`, "The phone".
- **Update Ubuntu itself:** only now and then, between gigs, and run the glitch
  check afterwards: `sudo apt update && sudo apt full-upgrade`, then restart.
  If something breaks after an Ubuntu update, the start-up menu (shown for
  2 seconds) has **Advanced options** with the previous kernel.

Builds live in `~/gigrig/builds/`, one folder each, and are never deleted by
the scripts. `~/gigrig/current` points at the one in use.

---

## Part F: Claude on the rig computer

With Claude Code on the rig, Claude can look at the machine directly (read the
logs, run the check, try a fix) instead of you describing the problem.

1. Open a Terminal and paste:

   ```
   curl -fsSL https://claude.ai/install.sh | bash
   ```

2. Close the Terminal and open a new one. Type `cd ~/gig-rig-code` and Enter, then `claude` and Enter.
3. The first time, it shows a link to sign in to your Claude account. Sign in, then come back.
4. You can now type to Claude right there. Start with: "Read CLAUDE.md and docs/linux-setup.md, run linux/rig-check.sh and tell me if anything is wrong."
5. To let Claude in the Claude app (on your phone or laptop) work on the rig: in the Terminal, in `~/gig-rig-code`, run `claude remote-control`. Leave that window open. The rig then shows up as a computer Claude can use from the project.
6. To have that window open by itself every time the computer starts (after a power cut too), so Claude can always reach
   the rig: in a Terminal type `~/gig-rig-code/linux/claude-remote.sh on` and Enter. From the next start a window called
   **Claude remote connection** opens about 20 seconds after the desktop appears, and if the connection stops (the internet
   dropped, say) it starts it again by itself. It may open over the Gig Rig app: click the app to bring it to the front,
   or minimise the window (never close it if you want Claude to reach the rig).
   - **Stop it for now:** press Ctrl+C in that window, or close it. It comes back at the next start.
   - **Switch it off for good (the way back):** `~/gig-rig-code/linux/claude-remote.sh off`. Then the window only opens
     when you type step 5 again.
   - **Is it on?** `~/gig-rig-code/linux/claude-remote.sh status` (it also shows the last lines of
     `~/gigrig/logs/claude-remote.log`, one line for each start and stop).

   It is a window in the desktop, not a background service, on purpose: the connection program needs a terminal, and the
   Gig Rig app that Claude restarts from it must get the same real-time rights as the app opened from its icon.

The repository's `CLAUDE.md` file tells Claude how the rig is set up, where the
logs are, and the rules for working on it.

---

## Part G: troubleshooting

Run `~/gig-rig-code/linux/rig-check.sh --save` first: it saves its output in
`~/gigrig/logs/`, and most answers start there.

| What you see | What to do |
| --- | --- |
| The app says **"... would not open"** or the device is busy | Something else holds the interface. Run `rig-check.sh`: if PipeWire is running, run `install.sh` again and log out and in. Close any other audio program. |
| Report says **Audio thread: NOT realtime** | Run `install.sh`, then log out and back in (or restart). `rig-check.sh` should then show "Realtime priority allowed up to 95". |
| The CQ or the Scarlett is not in the Audio device list | Check `rig-check.sh` "Sound cards seen". Unplug and replug the USB cable, use a port on the PC itself (not a hub), and click **Scan again** on the Device check tab. |
| The Scarlett is missing after the computer was switched off and on, while the Scarlett kept its own power | Unplug the Scarlett's USB lead, wait five seconds and plug it back in. The app opens it by itself within a few seconds (since 18 Dec 2026). Found on the W1 on 18 Dec 2026, two times out of two: the W1 keeps its USB socket powered while off, the Scarlett never notices the computer go, and nothing the computer can do wakes it. An ordinary restart never loses it, and a rig whose one switch takes the power from both cannot have it. A BIOS setting that cuts USB power when off (often called ErP) may cure it on the bench: untried. |
| Only 48 kHz is offered for the CQ | Set the CQ's own Sample Rate to 96 kHz (Part C) and restart the app. |
| Glitches in the glitch check | One at a time, each with a 30-minute check: try buffer 128; unplug other USB gear; in the BIOS turn the C-state setting off (Part B1); use a different USB port. Paste each report to Claude. |
| Clicks only when the screen changes or a window moves | Report it to Claude: the graphics driver may need a change. |
| No sound in Firefox or YouTube | Expected: the desktop sound system is off so the app can own the interface. Run `install.sh --keep-pipewire` to turn it back on (for a test only), and run `install.sh` again to turn it off. |
| The app does not open after start-up | Click **Show Apps**, then **Gig Rig**, to open it by hand. Then look at today's log in `~/gigrig/logs/app-<date>.log` (or have Claude look). |
| The app keeps closing and reopening | It crashed. The launcher gives up after 5 quick crashes in a row. Go back to the previous build (`rollback.sh`) and send the log to Claude. |
| Screen stays black after an Ubuntu update | Restart, and in the start-up menu choose **Advanced options for Ubuntu**, then the second (older) kernel. Tell Claude. |
| The install seems stuck after "Installing the Gig Rig app" | It is checking the build with its self-test, which takes a few minutes and shows nothing. Give it ten minutes before worrying. |
| `install.sh` stops with **STOPPED: ...** | The line says what went wrong. Most often the internet dropped: run it again (it is safe to repeat). |
| GitHub sign-in fails | Run `gh auth login --web` on its own and follow it, then run `install.sh` again. |
| Forgot the password | Ubuntu's recovery mode can reset it; ask Claude for the steps for that moment. |

---

## What the script changes (for Claude)

`linux/install.sh` (safe to run again; it only changes what differs):

| What | Where | Mode |
| --- | --- | --- |
| Packages: the app's libraries (the same list CI builds with), alsa-utils, xvfb, xauth, gh, git, rtirq-init, python3-pil, lame (the client copy's MP3 maker); with `--build` also cmake, ninja, build-essential | apt | both |
| Realtime rights: `@audio rtprio 95, memlock unlimited, nice -19`; user added to `audio` | `/etc/security/limits.d/95-gigrig-audio.conf` | both |
| `vm.swappiness=10` | `/etc/sysctl.d/90-gigrig.conf` | both |
| CPU governor `performance`, EPP `performance`, USB autosuspend off, all USB `power/control=on`, and the AMD graphics core never powered off (`amdgpu_gfxoff` = 0, the cure for the W1's DSP spikes; the word it leaves is in `/run/gigrig-tune/gfxoff`), and the cores' deepest sleep not used (every cpuidle state slower than 100 us to wake gets `disable` = 1, since 18 Dec 2026; word in `/run/gigrig-tune/deepsleep`), at every boot | `/usr/local/sbin/gigrig-tune`, `gigrig-tune.service`, `/etc/udev/rules.d/90-gigrig-usb-awake.rules` | both |
| At a shut-down or restart the app is asked to close and given up to five seconds, before the system stops the log-in's programs (since 18 Dec 2026; without it a restart was read as a crash and a recording would be cut short) | `/usr/local/sbin/gigrig-close`, `gigrig-close.service` | both |
| The audio group may ask for the processor to be kept awake (`/dev/cpu_dma_latency`; used only by the app's **Keep the processor awake** switch, off unless turned on) | `/etc/udev/rules.d/91-gigrig-cpu-awake.rules` | both |
| `power-profiles-daemon` disabled and masked (the desktop's Power Mode menu started it again when it was only disabled; 9 Dec 2026) | systemd | rig |
| Kernel options `preempt=full threadirqs usbcore.autosuspend=-1`, GRUB menu shown for 2 s | `/etc/default/grub.d/90-gigrig.cfg` + `update-grub` | rig |
| PipeWire and WirePlumber masked for the user (undo: `--keep-pipewire`) | `systemctl --user mask` | both |
| App: release tarball by plain download when the repository is public, otherwise via `gh release download` (or a local compile with `--build`), self-test under xvfb before switching | `~/gigrig/builds/<tag>/`, symlink `~/gigrig/current` | both |
| Launcher that restarts the app after a crash (gives up after 5 crashes within 30 s each; exit code 0 = deliberate quit) | `~/.local/bin/gigrig`, logs `~/gigrig/logs/app-<date>.log` | both |
| Menu entry | `~/.local/share/applications/gigrig.desktop` | both |
| Icons **Gig Rig: update**, **go back a build**, **health check**, and the small wrapper that keeps their window open | `~/.local/share/applications/gigrig-update.desktop`, `gigrig-rollback.desktop`, `gigrig-check.desktop`, `~/.local/bin/gigrig-run` | both |
| Autostart | `~/.config/autostart/gigrig.desktop` | rig |
| GDM automatic log-in and X11 (Wayland off, so screenshots work over Remote Control) | `/etc/gdm3/custom.conf` (backup `.before-gigrig`) | rig |
| No screen lock, blanking, sleep, notification banners or GNOME Software updates | gsettings | rig |
| No unattended upgrades or apt timers; snaps held | `/etc/apt/apt.conf.d/99gigrig-no-auto-updates`, systemd, `snap refresh --hold` | rig |
| The printer finder is off (it once held a shut-down for 90 seconds, 18 Dec 2026) | `systemctl disable --now cups-browsed.service`; back with `enable --now` | rig |

| Only when a Scarlett 16i16, 18i16 or 18i20 4th gen is plugged in: runs `linux/scarlett-controls.sh --yes` (next table) | | both |

`linux/teensy-load.sh` (only when Tom loads the board's program, 15 Dec 2026; `docs/bench-test.md`, "Loading a program from the rig computer"):

| What | Where |
| --- | --- |
| PJRC's loader program, asked first | apt package `teensy-loader-cli` |
| PJRC's udev rule, so the loader reaches a Teensy without `sudo` and ModemManager leaves it alone, asked first | `/etc/udev/rules.d/00-teensy.rules` |
| The program files, one folder per build, and a line per load | `~/gigrig/controller/<tag>/`, `~/gigrig/controller/loaded.txt` |

`linux/install.sh --app-only` (what `linux/update.sh` runs) does only the **App** row, with no
`sudo`. `linux/bootstrap.sh` installs git and curl (and gh if the code is private), clones the
code to `~/gig-rig-code` and runs `install.sh`.

`linux/spare-drive.sh setup` (optional, never run by `install.sh` or `update.sh`; `off` undoes all but the wiped drive): wipes the chosen
spare drive and makes two partitions on it, and writes `/etc/gigrig-spare/spare-drive.conf`, `/var/lib/gigrig-spare/`,
`/usr/local/sbin/gigrig-spare-drive` (a root-owned copy of the script) and `/etc/sudoers.d/gigrig-spare-drive` (the rig's user may run
that copy with the one word `copy`, no password). Nothing on the main drive's own start-up set-up is changed (`docs/spare-drive.md`).

`linux/rig-wifi.sh setup` (optional, never run by `install.sh` or `update.sh`; `remove` undoes all of it; the guide is
`docs/rig-wifi.md`): two NetworkManager set-ups **GigRig hotspot 5 GHz** and **GigRig hotspot 2.4 GHz** (neither starts by
itself), `/etc/gigrig-wifi/wifi.conf`, `/usr/local/sbin/gigrig-wifi` (a copy of the script) and `gigrig-wifi.service`
(at every start: the home Wi-Fi if it is there, else the hotspot), the Wi-Fi country `/etc/modprobe.d/gigrig-wifi.conf`,
`/etc/NetworkManager/dnsmasq-shared.d/gigrig-wifi.conf`, Avahi, qrencode and iw installed; with `--host` only, the computer's
name (the old one kept for `remove`). It never changes or deletes a Wi-Fi set-up it did not make.

`linux/phone-internet.sh setup` (optional, never run by `install.sh` or `update.sh`; `remove` undoes it; `docs/rig-wifi.md`,
"Internet from the phone"): one file, `/etc/NetworkManager/conf.d/90-gigrig-phone.conf` (a phone on USB tethering is the last way
to the internet, route metric 700), and snap's `refresh.metered=hold` (the old value kept in `/etc/gigrig-phone/`).

`linux/claude-remote.sh on` (optional, never run by `install.sh` or `update.sh`; `off` undoes both): a copy of the script at
`~/.local/bin/gigrig-claude-remote` and the autostart entry `~/.config/autostart/gigrig-claude-remote.desktop`, which opens a
Terminal that runs `claude remote-control` in `~/gig-rig-code` and starts it again whenever it stops (10 s, longer when it stops at
once, up to 2 minutes); log `~/gigrig/logs/claude-remote.log`. If a connection is already running it starts nothing.

`linux/scarlett-controls.sh` (run by `install.sh` when a Scarlett 4th gen is plugged in, or by hand; `--remove` undoes the install;
the code copy stays):

| What | Where |
| --- | --- |
| Packages `git`, `alsa-utils`, `build-essential`, `libasound2-dev`, `libsystemd-dev`, `libssl-dev`, `zlib1g-dev`, `libjson-c-dev`, `pkg-config` | apt |
| fcp-support's code at commit `02be3c90` (checked) | `~/gigrig/fcp-support/` |
| `fcp-server`, `fcp-tool` (its `make install`) | `/usr/local/bin/` |
| `fcp-server@.service` (one per Scarlett card, runs as its own sandboxed user in group `audio`) | `/usr/local/lib/systemd/system/` |
| udev rule that starts it for a Focusrite card, and makes the card's controls group `audio` | `/usr/local/lib/udev/rules.d/99-fcp.rules` |
| fcp-server's data files (control names per model) | `/usr/local/share/fcp-server/` |
| Its folder `/run/fcp-server` (made at each start) | `/etc/tmpfiles.d/fcp-server.conf` |
| User added to `audio` (already, from `install.sh`) | |

`linux/spike-look.sh` changes nothing (a look at speeds, sleep states, interrupts and threads while the app plays; `--deep` switches the kernel's tracer on for a minute and off again).

`linux/break-music.sh` (optional, never run by `install.sh`; `--remove` undoes the services):

| What | Where |
| --- | --- |
| Packages `bluez`, `bluez-alsa-utils` | apt |
| `bluetooth.service` enabled; any packaged BlueALSA services disabled | systemd |
| The computer offered to phones as a speaker: `bluealsa -S -p a2dp-sink --a2dp-force-audio-cd` | `/etc/systemd/system/gigrig-bluealsa.service` |
| The phone's sound poured into the app's pipe (`bluealsa-cli open ... > pipe`), as a user service | `~/.local/bin/gigrig-phone-audio`, `~/.config/systemd/user/gigrig-phone-audio.service`, pipe `~/gigrig/break-music.pipe` |

PipeWire stays masked: BlueALSA talks to BlueZ directly, so the app keeps the interface to itself.

`linux/board-screen.sh` (optional, never run by `install.sh`; `--off` undoes it). It opens
`http://127.0.0.1:<port>/?board` full screen on the board's screen, in Chromium if one is installed, else Ubuntu's Firefox,
and turns that screen and its touch with `xrandr` and `xinput map-to-output` (done again at each log-in; nothing is kept by the desktop).
`linux/board-screen-test.sh` checks it in CI against a pretend desktop:

| What | Where |
| --- | --- |
| The browser's own profile for the board's screen (Firefox: `user.js` written each time, zoom `layout.css.devPixelsPerPx`, no first-run pages, no pinch zoom; Chromium: `--force-device-scale-factor`) | `~/gigrig/board-screen-browser/` |
| With `--on-start`: after log-in, 6 s after the app, turns the board's screen and opens the page, then looks at the plugs every second | `~/.config/autostart/gigrig-board-screen.desktop` (`--at-login`), its log `~/gigrig/board-screen.log`, lock `~/gigrig/board-screen-watch.lock` |
| With `--on-start`: the two icons **Gig Rig: board screen** and **Gig Rig: desktop** | `~/.local/share/applications/gigrig-board-screen.desktop`, `gigrig-desktop.desktop` |
| `--turn`, `--zoom`, and by hand `output =`, `touch =` (words on Tom's disk: never rename) | `~/gigrig/board-screen.txt` |
| With `--on-start`, only if the user says yes: the Remote screen switched on for the next start | `~/.config/GigRig/remote.txt` (`on = 1`, port kept) |

The app's own files on Linux are in `~/.config/GigRig/`: `audio-settings.txt`
(device, rate and buffer to open at start-up), `loop-timing-2.txt` (measured
loop timing) and `driver-delay.txt` (history of the driver's delay figures).

On Linux the app promotes its audio thread to `SCHED_FIFO` priority 70 on the
first audio callback (JUCE's ALSA thread is not realtime by itself), and the
STAGE 1 section of its report says whether that worked. rtirq ranks the USB and
sound interrupt threads above it.

`linux/rig-https.sh setup` (optional, never run by `install.sh` or `update.sh`; `remove` undoes it; the guide is
`docs/tablet-app.md`, 20 Dec 2026): nginx installed; the rig's own certificate authority and certificate in
`/etc/gigrig-https/` (root only); the site `/etc/nginx/sites-available/gigrig-https` (https on 443 passed to the app on
127.0.0.1:8080, marked `X-GigRig-Via`; port 80 serves only `/var/www/gigrig-https`, the door page and the public
certificate) with nginx's own `default` site link taken out while it is on (put back by `remove`);
`/usr/local/sbin/gigrig-https` (a copy of the script) and `/etc/NetworkManager/dispatcher.d/90-gigrig-https` (renews
the certificate when a network comes up). The app and port 8080 are never touched.
