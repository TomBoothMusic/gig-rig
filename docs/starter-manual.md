# Starter set-up manual (first draft)

**Status: first draft, 28 Nov 2026.** Chapter 1 is written in full, because it is the hardest
thing to get right and the easiest to forget. Chapters 2 to 8 are outlines that say what will go in
them and where the facts already live. This manual is for **someone who is not Tom**: a working
musician setting up their own rig from the blank-slate starter version.

**Read this first.** The blank-slate starter (no songs, no presets, empty effect slots, generic
channel names) is the last step of the project and is **not built yet**. Until it is, this manual
describes the app as it is today. Where Tom's own set-up shows through, the text says so, in a box
marked **Today**. Those boxes are the list of things the starter version still has to change.

This manual follows the rule that on-screen words are short sound-desk labels (HPF, Q, Thresh and
so on) and that explanations live in guides, not on the screen. The key to every label is
[labels.md](labels.md).

**Contents**

1. [Chapter 1: Install the rig and tune the audio for low delay with no glitches](#chapter-1-install-the-rig-and-tune-the-audio-for-low-delay-with-no-glitches)
2. [Chapter 2: Your first sound](#chapter-2-your-first-sound-outline)
3. [Chapter 3: Effects](#chapter-3-effects-outline)
4. [Chapter 4: The looper](#chapter-4-the-looper-outline)
5. [Chapter 5: Songs](#chapter-5-songs-outline)
6. [Chapter 6: The mixer](#chapter-6-the-mixer-outline)
7. [Chapter 7: Recording and soundcheck](#chapter-7-recording-and-soundcheck-outline)
8. [Chapter 8: Phone control, tuner, break music and updates](#chapter-8-phone-control-tuner-break-music-and-updates-outline)
9. [Notes for a future Claude, and open questions](#notes-for-a-future-claude-and-open-questions)

---

## Chapter 1: Install the rig and tune the audio for low delay with no glitches

**What you will have at the end:** the app installed, opening your audio interface by itself every
time, with a measured delay you are happy to play through, and a 30-minute test that shows
**Glitches: 0**. Allow an afternoon. Do not skip the last two parts: a rig that is fine for five
minutes and clicks in the third song is the problem this chapter exists to prevent.

### 1.1 The three ideas that matter

1. **Delay (latency)** is the time between you playing a note and hearing it back from the
   computer. Everything on a screen costs a little. What you can control is the **buffer**: the
   small block of sound the computer works on at a time. A smaller buffer is a shorter delay, but
   gives the computer less time to finish each block. Too small and it misses, and you hear a click.
2. **A glitch** is a click or a gap in the sound. They come from two places. Either the computer
   is too busy to finish a block in time (the app counts these as **Late blocks** in its
   **Dropout watch** line), or the interface's driver or USB cable stumbles (the app cannot see
   this in the Dropout watch, which is why it has a separate **Glitch check** that listens for it).
3. **Your target is the smallest buffer that stays at zero glitches, not the smallest buffer
   that works.** On Tom's rig the setting that passed was 96 kHz with a buffer of 64, which is
   about 9 ms there and back through a USB mixer. A faster setting existed (about 6 ms) but it
   glitched, so it was thrown out. Expect to pick yours by testing, not by reading a number.

A rough guide to how much delay is comfortable: under about 10 ms feels like playing through a
normal pedal and amp. Over about 20 ms starts to feel late to a guitarist and singer, though it is
fine for something you only record.

### 1.2 What you need

- A **computer**. Two tested paths:
  - **A small Linux PC (the rig computer).** Ubuntu 24.04 LTS, nothing else on it. This is what
    Tom's finished rig uses. About 8 GB of memory or more, and a drive you do not mind wiping.
    The set-up script does the tuning for you.
  - **A Windows laptop.** Works for trying everything out and for gigs, and the Windows build is
    kept as a backup option. You do the tuning by hand (1.5).
- A **USB audio interface** that works as a normal (class-compliant) USB device, or has a Windows
  ASIO driver. Tom's test interface was a digital mixer that is also a USB interface. A dedicated
  interface is the better buy: the points to look for are in 1.9.
- A good **USB cable**, plugged **straight into the computer**, not through a hub or dock.
- One **XLR microphone cable** (for the loopback test in 1.6), and your speakers or headphones.
- Your instrument or microphone, for the last test.

> **Today:** the first tests were written around the Allen & Heath CQ12T: the app's eight
> "returns" (sounds it sends back to the mixer) and some labels follow its channel layout. The
> app runs on any interface, but those labels will not match until the starter version adds a
> plain "Output 1 to 8" layout. If a label does not match your interface, the numbers still work.

### 1.3 Install on the Linux rig computer

About an hour. Everything on the computer's drive is wiped.

1. **Make an Ubuntu USB stick.** Download **Ubuntu 24.04 LTS desktop** from
   releases.ubuntu.com/24.04 (not 26.04, which the app has not been tried on). Write it to a
   32 GB stick with a program called Rufus (Windows) or the built-in "Startup Disk Creator"
   (Ubuntu).
2. **Look at the computer's start-up settings (BIOS).** Tap the key shown as it starts (often
   **Esc**, **Del**, **F2** or **F7**). Find the setting called something like **AC Power Lost
   Policy** or **Restore on AC Power Loss** and set it to **Power On**. Then the rig starts the
   moment you switch on at the wall. Leave Secure Boot as it is. Save and leave.
3. **Install Ubuntu.** Start from the stick, choose **Install Ubuntu**, **Default selection**,
   tick **third-party software**, **Erase disk and install Ubuntu**. Name the computer `gigrig`,
   the user `rig`, and choose a password you will not forget.
4. **Run the one-line installer.** Open Firefox and then a Terminal (**Ctrl + Alt + T**). Paste
   this and press Enter (paste in the Terminal with **Ctrl + Shift + V**):

   ```
   wget -qO- https://raw.githubusercontent.com/TomBoothMusic/gig-rig/main/linux/bootstrap.sh | bash
   ```

   Type your password when asked (nothing shows as you type, which is normal), press Enter at
   **Carry on?**, and wait. Near the end it runs the app's self-test and shows nothing for a few
   minutes. That is normal; give it ten minutes before worrying.
5. **Restart when it says to.** The computer starts, logs itself in and opens the app. From now on
   it does this every time.

**What the installer did for you** (so you know why a Linux rig behaves differently from a normal
PC; the full list is in [linux-setup.md](linux-setup.md)):

- Lets the app run ahead of everything else on the computer (realtime priority).
- Starts Linux with three extra options (`preempt=full threadirqs usbcore.autosuspend=-1`) that
  keep audio from being interrupted and stop the computer putting the USB cable to sleep.
- Keeps the CPU at full speed, turns off the screen lock and sleep, and turns off automatic
  updates (a gig machine must never change by itself before a set).
- **Turns off the desktop sound system (PipeWire)** so the app talks to the interface directly,
  the same idea as ASIO on Windows. The side effect: **no sound from Firefox or YouTube on this
  computer.** That is deliberate.

Then run the health check: open a Terminal and type `~/gig-rig-code/linux/rig-check.sh`. You want
no **FAIL** lines. Interface lines may say nothing is found until you plug the interface in.

### 1.4 Install on a Windows laptop

1. Open the project's Releases page (github.com/TomBoothMusic/gig-rig/releases/latest) and under
   **Assets** click **GigRig-Windows.exe**.
2. Double-click it. Windows shows a blue **Windows protected your PC** box because the app is
   home-made and not signed. Click **More info**, then **Run anyway**. Nothing is installed; the
   app is one file.
3. Install your interface maker's **ASIO driver** if it has one, and close every other audio
   program (including Reaper, Zoom, and browsers playing sound). An ASIO driver lets only one
   program use the interface at a time.

### 1.5 Windows only: tune the laptop

Linux gets this from the installer. On Windows, do it by hand:

1. **Power plan:** Settings, System, Power, set the mode to **Best performance**, and keep the
   laptop on its charger.
2. **No other USB gear on the same hub** while you test, especially external drives and docks.
   Tom's laptop glitched when an external drive on a dock was ejected, and when a control surface
   was plugged into the dock even while switched off.
3. **Driver settings:** if your interface's own control panel has a **safe mode**, **buffer
   safety** or **stream** setting, note it down. See 1.8.
4. Close anything that wakes up by itself: update installers, cloud-sync programs, antivirus scans.

### 1.6 Connect the interface and measure the delay

1. Plug the interface in **by USB, straight to the computer**, and switch it on. If it has its
   own sample-rate setting, set it to **96 kHz** now (see the box below).
2. Turn your speakers **down or off**. The test plays short chirps.
3. Open the app. It opens on the **Latency and audio test** tab. The three boxes in the top row
   are **Audio device**, **Rate** and **Buffer**. What you choose there is remembered for the next
   time.
4. **Audio device:** pick your interface.
   - On **Linux** one interface is listed several times. Pick the line that starts **ALSA** and
     ends **Direct hardware device without any conversions**.
   - On **Windows** pick the ASIO line.
5. **Rate:** 96 kHz if offered (a smaller buffer is a shorter delay at a higher rate). 48 kHz is a
   fine start if 96 is not on the list.
6. **Buffer:** 64 to begin with.
7. **The loopback cable.** Plug an XLR cable from an **output** of the interface into a spare
   **input**. On the mixer or interface, turn that input's gain **right down**, switch phantom
   power (48V) **off**, and keep that channel's **fader right down** (use the fader, not mute),
   so the sound cannot go round in a circle. Make sure the sound the app sends out actually
   reaches an output you can hear or measure.
8. Click **Measure every size, 8 to 256** and leave everything alone for about a minute. The box
   then lists the round trip in milliseconds for each buffer size.
9. Click **Copy report** (top right) and paste it somewhere safe. This is your baseline.

If the box says **NOT HEARD**, the chirp is not reaching the output: check the output's fader and
the routing. If it says **NO CABLE**, it went out but did not come back: check the cable and the
input's gain and routing.

> **Today:** Tom's interface is set to 96 kHz by a menu on the mixer itself, so the app's Rate
> box shows only 96 kHz. Many interfaces let the app choose the rate.

**Reading the numbers.** The measured figure is the whole round trip, in and out. About 5 to 6 ms
of it can be fixed by the USB link itself and cannot be bought back. A decent result: **under
10 ms** at 96 kHz. A great result: **under 5 ms** (Tom's target for a better, dedicated interface).

### 1.7 The first-start slow-driver trick

Tom met this and it may happen to you: the interface starts with a much longer delay (23 ms
instead of 9 ms at the same settings) until the buffer is changed once. It is the driver, not your
computer, and the app's report can show it: the delay on opening is higher than the earlier
readings for the same settings, and the app's report warns **DELAY HIGHER THAN BEFORE**.

- **The app now does the change for you** when it opens the interface (it opens at a neighbouring
  buffer size first, then your size, and says so in the report as **Start-up nudge**). This has
  fixed it on the one interface it was found on, but it has not been proven on others.
- **If you still see it:** in the **Buffer** box choose 128, then 256, then back to your size. Run
  **Measure latency** again. If it comes down, the slow start was the cause. Write it in your
  notes; tell the project if it keeps happening on your interface.

### 1.8 The glitch check (the real test)

This is the part that decides your buffer size. A delay that measures well is worthless if it
clicks.

1. **Set up:** no loopback cable needed now. Keep the interface's USB stereo channel (where the
   app's sound arrives) up, and pull down the inputs you are not using. The app plays a steady
   two-note tone through the interface, listens for it coming back, and counts every break in it.
2. In the app click **Glitch check**. Within a couple of seconds the line beside it should say
   **Tone watched**, with a running time and **Glitches: 0**.
3. **Leave it for 30 minutes and use the computer the way you would at a gig:** everything plugged
   in that will be plugged in on stage (pedals, footswitch controller, kick pad, phone control
   open). Tom's glitches showed up when other USB gear was added, so the test with everything
   connected is the one that counts.
4. Click **Copy report** and read **Glitches**. Then **Stop glitch check**.

**Pass: Glitches: 0 for 30 minutes.** If not, work down this list, one change at a time, retesting
for 30 minutes after each:

| Change | Why it helps |
| --- | --- |
| Buffer 64 to **128** | Gives the computer twice the time per block. Costs a little delay. |
| Unplug other USB gear | Other USB traffic can crowd the interface's cable. |
| A different USB port, directly on the computer (the rear ports of a desktop or mini PC are best) | Some ports share a controller with other sockets. |
| A shorter or better USB cable | Cheap cables cause stumbles. |
| Interface **safe mode** or extra driver buffer, if it has one | On Tom's test interface a safe mode removed all glitches at buffer 64 and cost about 3 ms. Turning it off was faster but glitched at every buffer size. |
| Linux: in the BIOS, turn off **Global C-state Control** | Stops the processor sleeping between blocks. Only if everything above failed. |
| Lower the rate to 48 kHz and buffer 64 | A bigger block in time, with more fixed delay. |

When a setting passes, **write down the combination** (device, rate, buffer, safe mode) and
send the report to whoever helps you with the rig. Do not guess at a cause before you see the
report: a glitch count that looks like a loose lead has more than once been a real driver fault.

### 1.9 The load check (does it still pass when the rig is busy?)

The glitch check runs with an empty rig. A gig does not.

1. Turn the **mixer on** (Mixer tab), load your usual set-up and the heaviest sound you have: an
   amp model, delays, reverbs, and a looper with several loops running.
2. Play for 10 minutes, then click **Copy report**.
3. Find the **Dropout watch**. You want **Late blocks of audio: 0**, and **Busiest moment** under
   about 50% of the time available. 50 to 80% works but is worth a look; over 80% is too close.
   These percentages are a rule of thumb from the project, not a measured limit. Busiest moment is
   one block, the worst since the watch began: a single stray reading over 100% with no late
   blocks is the computer looking away for a moment. The line under it says when it happened and
   how many blocks took longer than their own time; many of those is the real warning.
   On a Windows laptop the report also has an **Audio thread** line and, on a processor with fast
   and slow cores (most recent Intel laptops), an **On slow (efficiency) cores** line. The app asks
   Windows to treat its sound as "Pro Audio" and never to slow it down to save power; the first line
   says whether Windows agreed. The second says how many blocks Windows ran on its slow cores and
   how many of the late-running blocks were there. If most of them were, the crackles are Windows'
   choice of core, not the rig's load.
4. The Effects tab's **Processor** line shows which chain is the heavy one if you need to trim.

### 1.10 If the rig computer is a Linux PC: the start-up tests

These prove it behaves like an appliance:

1. Switch off at the wall, switch on, and time how long until sound is possible with **no keyboard
   or mouse touched**. Do this five times.
2. Close the app with its window's close button: it should stay closed. After the next restart it
   opens again.
3. In a Terminal type `pkill -KILL GigRig` (a pretend crash): the app should be back within a few
   seconds.
4. Press the Super key (the one with the Windows logo), type `Gig`, and look at the icons:
   **Gig Rig: update**, **go back a build**, **health check**. Try **go back a build**, then
   **update**, and check the build number at the top of the app's report.

### 1.11 What to look for when buying the interface

Written from what the tests taught, for anyone choosing one:

- **Clean at low delay without a "safe mode"**, and still clean with a controller and other USB
  gear plugged in. Use the glitch check to prove it, **inside the shop's return window**.
- A **class-compliant** interface (no driver needed on Linux) with enough inputs for every sound
  you play at once, and a separate output pair for anything the audience should not hear.
- Remote control of preamp gain from a screen, if you want the app to set gain.
- Do not trust a manufacturer's figure for delay: measure with 1.6.

### 1.12 Keep a notes page

Write down, with the date: the app's build number (top of the report), the interface and its
settings, the delay you measured, the buffer that passed, and which USB port and cable. When the
rig is fine for a year and then suddenly is not, that page is how you find what changed.

### 1.13 Chapter 1 checklist

- [ ] App installed and opens by itself (Linux), or opens by double-click (Windows).
- [ ] Interface chosen in the **Audio device** box, rate and buffer set.
- [ ] Delay measured and written down.
- [ ] 30-minute glitch check with everything plugged in: **Glitches: 0**.
- [ ] 10-minute load check on the heaviest sound: **Late blocks: 0**, busiest under about 50%.
- [ ] Linux: start-up tests done, **go back a build** tried once.

---

## Chapter 2: Your first sound (outline)

*Facts already written: README "Start here: play your songs through the whole rig".*

- Plugging in: instruments to inputs, the interface's own channel faders, where the app's mix
  comes back (the "returns").
- Setting gain: peaks in the lighter band between the two marks on a channel's meter (Trim).
- Hearing yourself twice (an interface fader left up) and the hollow sound it makes.
- First look at the tabs and what each is for.
- **Today:** Tom's guide assumes a particular mixer and the RC-600 pedal. The starter version
  needs the same steps with only the generic names (Channel 1, Channel 2, Electric guitar in,
  Acoustic guitar in).

## Chapter 3: Effects (outline)

*Facts: [effects.md](effects.md), [labels.md](labels.md).*

- The Effects tab: four chains (electric, acoustic, vocal, bass/stomp) and empty slots.
- Dropping an effect into a slot and turning it up and down with live sliders; saving it as a
  preset.
- Amp models from captures (Neural Amp Modeler files) and how to make your own capture of your
  amp pedal.
- Order of effects that works (drives, then amp, then modulation, delay and reverb), and why delays
  and reverbs ring out when you change song.
- Staying inside the processor's budget.

## Chapter 4: The looper (outline)

*Facts: README Stage 3, [remote.md](remote.md) for the arrangement builder.*

- Switches and what each does; one recording at a time; undo acts on the last recording.
- Measuring the looper's timing once (**Measure latency**), and when to repeat it.
- The six tracks, loop levels, a loop following its channel's fader and reverb.
- **Today:** the looper matches Tom's RC-600 pedal. The starter version needs one generic layout.

## Chapter 5: Songs (outline)

*Facts: [songs.md](songs.md).*

- A song is a text file that names effect presets per chain; many songs can share one entry.
- The default sounds for songs with no lines of their own.
- Calling songs up by MIDI program change from a chord-chart app.
- One generic song from stock to copy.

## Chapter 6: The mixer (outline)

*Facts: [mixer.md](mixer.md), [labels.md](labels.md).*

- Off by default, and off changes nothing. What turning it on does.
- Per channel: Trim, gate, HPF and LPF, the four-band EQ and its curve, compressors, pan, sends to
  the reverbs and delays.
- Presets: act, venue, monitors and output, and what a song may and may not change.
- Main output, monitors, and the order of processing (a loop is recorded after its channel's own
  processing).

## Chapter 7: Recording and soundcheck (outline)

*Facts: [recording.md](recording.md).*

- Recording every channel, the main mix and a separate recording mix; raw copies of every input.
- Virtual soundcheck: playing a recording back through the same inputs, with the loops and
  switches made again.
- The Recordings tab: keeping, deleting, copying to USB (only while not playing).
- Record to the internal drive, never to a USB drive while audio runs.

## Chapter 8: Phone control, tuner, break music and updates (outline)

*Facts: [remote.md](remote.md), [tuner.md](tuner.md), [break-music.md](break-music.md),
[linux-setup.md](linux-setup.md) Part E.*

- Turning on the phone or tablet screen (off by default, opens no port until you turn it on).
- The strobe tuner: which channels go silent while you tune.
- Break music: plays only on press, fades down by itself when you start, only comes back by hand.
- **Updating safely:** only between gigs, never on the day; run the glitch check after; keep the
  last good build and know the **go back a build** icon before you need it.

---

## Notes for a future Claude, and open questions

**How this file was made:** drawn from [linux-setup.md](linux-setup.md) (Parts B to D, G), the
README's Stage 1 and the project's own notes on the interface tests. Keep it in step: when the
install script, the start-up tests or the app's test buttons change, change chapter 1 too.

**To do before this is a finished manual:**

1. Chapter 1 has never been followed by someone who is not Tom, on a computer that is not his.
   Have a friend do it cold with the draft and note every place they stop. The Windows tuning
   steps (1.5) are general advice, not yet proven on the app.
2. The app needs a plain "Output 1 to 8" layout for interfaces other than Tom's mixer, and the
   loopback steps in 1.6 need rewording once it has one.
3. Add screenshots to each chapter once the starter version's screens are fixed.
4. Chapters 2 to 8 need writing, from the guides they point at, after the blank-slate version
   exists. Tom's decision (28 Nov 2026): a short beginner's manual goes with the starter; its
   contents were left open. This draft is the proposal.
5. Decide whether the starter is a separate build or a "start blank" choice in the same app.
   That changes chapter 1.3 (which build to install).

**Things written as fact that should be double-checked on hardware:** the "slow first start"
behaviour on a second interface (1.7), the BIOS setting names on a computer other than Tom's, and
the "under 5 ms is great" figure for a dedicated interface (a target, not a measurement).
