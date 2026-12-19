# The health warning, its history, and the clock

Built 4 Dec 2026 (Tom's ask). The code is `src/HealthLog.*` (no screen), the screen is the top bar of the remote page
(the board's own screen, the tablet and the phone) and its **Rig** screen, and the checks are in `src/BackupSelfTest.cpp`
(part `backup`) and `src/RemoteSelfTest.cpp`. **Not tried on real gear until Tom says so.**

## What it is for

Tom hopes never to see it. If the computer ever falls behind the sound, a small chip appears in the top bar of every
screen for half a minute, and the day's count goes up by one. The count is the more useful half: if warnings start to
come more often over the weeks, something in the set-up is getting worse (a drive filling, a fan clogging, an update that
slowed something, a USB lead on its way out), and Tom finds out long before it spoils a gig.

## The chip

| Chip | When | What it means |
|---|---|---|
| red **DROPOUT** | a block of audio came late, or the audio driver itself counted a dropout | the sound very likely clicked |
| red **SOUND LOST** | for about ten seconds the interface took less than 95% of the sound the sample rate calls for | part of the sound is missing from what is heard: choose a bigger buffer on the Audio tab |
| amber **DSP 180%** | a block used 175% or more of its time (85% until 19 Dec 2026) | no click yet, but close to one |
| amber **DSP x3** | blocks over their time in a row that added up to as much (three at 125%, say) | no click yet, but close to one |
| amber **TEST** | **Test the warning** was pressed on the Rig screen | nothing: it shows the look for ten seconds and counts nothing |

The chip stays for 30 seconds after the last trouble and then goes by itself. A tap on it says what happened in words and
opens the Rig screen. Red wins over amber. 175% is the same line the health list's **DSP** uses for red.

**Why 175% and not 85%** (19 Dec 2026, Tom's call): a block over 100% of its time is not yet a click, because the
driver holds a spare block. The app counts a block **late** (red DROPOUT) when the next one starts more than two
blocks' time after it (2 ms for very small blocks), which one block over about 200% does; whether a late block is
heard depends on how much the driver holds, never measured. Tom wanted a warning before that, so amber is at 175%.
**Slow blocks in a row add up** (Tom's question the same night): each block over its time puts the sound thread
behind by what it ran over and each quicker block makes some back (`AudioEngine::takeRecentBehind`); three quarters
of a block behind (`HealthLog::hotBehind`, the same as one block at 175%) is the amber **DSP x3** chip, x and the
number of blocks in the run. The W1's 93-minute soak on build 611 at
96 kHz / 64, with every chain and the new effects on, raised the old 85% chip about 330 times, peaks to 146%, with not
one late block. `HealthLog::hotLoad` holds the line;
the health list is amber from 100%. Days in `health-log.txt` before 19 Dec counted `hot` at 85%, so the first Trend
lines after it may read as better than before.

**One stray block is not the effects (8 December 2026).** Tom's report with the CQ at 96 kHz and 128 samples had 3 blocks
over their time out of 652,629, two of them on the laptop's slow cores, while the effects and mixer together used about
a quarter of each block. That is Windows moving the work, not too many effects. So since that day:

- The chip still shows every time (it is the early sign), but its words say how often it has happened since the app
  started, and only say "take an effect out" when it keeps coming.
- The health list's **DSP** line is amber, not red, while such moments are rare: fewer than three since the app
  started, or fewer than one for every two minutes with a device open (`health::dspStray`). When it keeps coming it is red.
- On Windows the app now also asks for the sound work to be kept on the fast cores (`AudioThreadOs::tuneThisThread`,
  "selected CPU sets"; the report's **Audio thread** line says "kept on the fast cores"). It is a request Windows
  may bend, never a hard rule, so nothing can be starved. The rig computer runs Linux and has one kind of core.

These are the figures the app already counted (the Audio tab's Late blocks and Busiest, and the health list's **Late** and
**DSP**). Nothing was added to the sound's path but one number the audio thread keeps (the busiest block since it was last
asked, `AudioEngine::takeRecentLoad`); the rest is done once a second on the message thread (`HealthWatch`).

Counters that go back to nothing (the Audio tab's Reset counts, an interface opened again) start a new count and are
never taken as trouble. Time with no audio device open is not counted as running.

## The history

One line for each day the rig ran is kept in the settings folder's `health-log.txt`, for 400 days:

```
day = 2026-12-04 / seconds 5400 / starts 2 / crashes 0 / late 0 / dropouts 0 / over 1 / hot 3 / peak 71
```

- `seconds`: how long the app ran with an audio device open.
- `starts`: times the app started. `crashes`: starts that were a come-back after a crash (`docs/crash-recovery.md`).
- `late`: late blocks. `dropouts`: what the driver itself counted. The two together are the day's **dropouts** on screen.
- `over`: blocks that took longer than their own time (one now and then is covered by the driver's own buffer).
- `hot`: seconds in which a block used 175% or more of its time, or slow blocks in a row added up to as much (one block at
  85% before 19 Dec 2026). `peak`: the busiest block of the day, in percent.

Trouble is written to the drive within about five seconds (a crash straight afterwards must not lose it); otherwise the
file is written every five minutes and when the app closes. A crash can lose at most five minutes of running time.

The Rig screen's **History** card lists the last 14 days the rig ran (Day, Hrs, Drop, Hot s, Peak, Crash) under one
sentence that compares **the last 7 days with the 30 days before them**. The same sentence is the health list's **Trend**
line, and the report has it all under HEALTH HISTORY. The Trend line turns amber (and so does the start-up check) when
trouble is coming more often than before:

**A test day** (18 December 2026). A day on which the rig was crashed, restarted or overloaded on purpose would make
the Trend read as trouble for a week. Press **Today is a test day** on the History card, or tap a day's name in the
list, and that day is left out of both sides of the comparison (the sentence ends "1 test day left out"). Its counts
stay in the list, dimmed and marked "(test)"; tap the name again to take the mark off. Nothing is deleted. The mark is
the word `test 1` on that day's line of `health-log.txt` (order `health.testDay`).

- 3 or more dropouts in the last 7 days, at more than twice the rate (per hour of running) of the 30 days before; or
- 10 or more seconds close to overload, at more than twice the earlier rate; or
- 2 or more crashes, and more than in the 30 days before.

With less than two hours of running in the 30 days before, there is nothing to compare with, and three dropouts in a
week is flagged anyway. With under a minute of running in the last 7 days there is no Trend line. Change the limits in
`HealthLog::trend` and its checks together.

`health-log.txt` and `clock.txt` belong to one computer: a backup holds them, but they are only put back on the computer
that made the backup (`Backup::machineSettings`), so the laptop's history never lands on the rig.

## The clock

Every screen shows the time in the top bar (a narrow phone leaves it out: it shows the time itself). It is the rig
computer's own clock, sent in the live data, so the board's screen and a tablet always agree.

- **The computer keeps time when it is switched off.** A coin battery on its main board runs a small clock chip for
  years. Nothing had to be added to the rig.
- **Daylight saving is automatic.** The rig's time zone is set to Hobart at install (`docs/linux-setup.md`), and the
  computer changes over by itself, with or without the internet.
- **Whenever the rig is on the internet** (home Wi-Fi, an update) Ubuntu corrects the clock by itself. Off the internet
  for months, it may drift by a few seconds a week.

For the day it is wrong anyway, the Rig screen's **Clock** card shifts what the screens show: **-1 h**, **+1 h**,
**-1 min**, **+1 min**, up to 14 hours either way. **Reset** takes the shift off. The shift is kept in the
settings folder's `clock.txt` (`shift minutes = -60`). **The computer's own clock is never changed**, so no password is
needed, and the dates in the history, in recordings and in backups stay the computer's.

One thing to know: a shift stays until it is taken off. If the clock was shifted by hand and the computer later puts
itself right, the screens will be out by the shift: press **Reset**.

## Never rename

`health-log.txt`, its `day =` lines and their words (`seconds`, `starts`, `crashes`, `late`, `dropouts`, `over`, `hot`,
`peak`), and `clock.txt` with its `shift minutes` key are on Tom's disk: only add. A build that meets a word it does not
know steps over it (a check).

## For developers

- Live data: `clk` (the time as text, "7:42 pm"), `clkShift` (minutes), `warn` (`lv` 0, 1 or 2, `label`, `text`).
- Orders: `health.log` (the answer has `log`: `text`, `rising`, `days`), `health.test`, `clock.shift` (`min`), `clock.reset`.
- The health list's line id is `trend`; it is only there when the history has something to say.
- The demo shows this device's own time, a pretend history and the TEST chip.

## Dead silence and the 124% block (8 Dec 2026)

Tom saw a red chip and **busiest 124%** once while testing the compressors with nothing plugged in (a small DJ controller as the sound
device). The history showed it was not a one-off: 23 blocks over time that day, and the mixer using 34 to 40% of each block where it
normally uses about 4%. The cause was the silence itself. With every input at exact digital silence, each filter, compressor and reverb
tail fades towards nothing and ends in numbers so small (programmers call them denormal) that the processor handles them about ten times
slower. `AudioEngine::processBlock` now treats such numbers as zero for the length of each block (`juce::ScopedNoDenormals`), and a
mixer check holds a second of silence to the cost of a second of sound. A real interface always carries a little hiss, so this was far
less likely at a gig, but Mute inputs and unplugged sockets give the same dead silence, so it mattered. **Any sound work done outside
`processBlock` (a new thread that runs effects) needs the same guard.**

## A runaway input (8 December 2026)

Tom put an output on a return that the CQ sent straight back into a socket the app was listening to. The loop honked,
and afterwards no return carried anything until the app was started again. Two things happened, and both are dealt with:

- **The mixer silenced itself on purpose** (its feedback guard, `docs/mixer.md`, "When the mixer silences itself"), but
  only the laptop's Mixer tab said so and had the Reset button. Now every screen shows a red **MIXER SILENCED · RESET**
  chip, and a tap on it resets.
- **An input far past full level, or not a number at all, could leave filters and compressors stuck for good.** Now the
  engine looks at every input block first (`AudioEngine::processBlock`): one that holds a sample over 8 times full level,
  or one that is not a number, is held to that level for the block before anything hears it, and whatever reaches a
  return that is not a number is made silence. Ordinary sound, however loud, is never touched (full level is 1, and an
  interface cannot send more). The report counts it: **Runaway input held back: N blocks**.

Checks (`src/MixerSelfTest.cpp`): after a fifth of a second of each kind of bad input the sound is back at its own level
within three seconds on every return; ordinary playing counts nothing.

## The rig computer's first night (9 December 2026)

On the W1 (Linux) the average load was as light as on the laptop, but blocks ran over their time several times a second.
The cause was not known when this was written. Three things were added so the report can say:

- **"Of those, the thread's own work ran long in N and the thread was held up by the system in M."** The audio thread's own
  processor time is read beside the clock for every block. Long by the clock but not by its own time means the system held
  the thread up; long by both means the app's own work came in a burst.
- **"The audio thread since the watch began: pushed aside N times, N page faults, N from the drive."** What the system did
  to the thread (`getrusage`).
- **"CPU speed setting: ...; power preference: ..."**: what the computer has been told about its CPU, read as the report is
  made. The rig wants `performance` for both. On the W1's first night the desktop's Power Mode menu still read Balanced:
  the install had switched that service off, but the desktop started it again, and it can undo the rig's own setting. The
  install now masks it (`linux/install.sh`), and `linux/rig-check.sh` says if it is running. Whether this was the cause of
  the spikes is NOT proven: with the menu on Performance the spikes were still there.
- **"Memory: locked in place"**: the app now asks Linux to keep its memory in place (`mlockall`, only what is in use), as
  every audio program on Linux does. Refused, nothing changes and the line says why.

The same night: on the rig **the interface always wins over the computer's own sound at a start** (and the app keeps looking
for it for twenty seconds, and since 18 Dec 2026, when nothing at all was there to open, it keeps looking every two seconds until an interface shows), a device picked by hand opens at the remembered buffer, and with nothing remembered at 128
rather than the driver's own 512 (`AudioPanel::refreshDevices`, `rememberedBuffer`).

## The W1's spikes: found and cured (10 December 2026)

**The cause was the graphics chip's own power saving.** The W1's processor has its graphics built in. When the screen is
quiet the graphics core powers itself off (the driver calls it GFXOFF), and each time it wakes, every core of the processor
drops to under a tenth of its speed for about 1.7 thousandths of a second. A block of sound that falls in that moment takes
about 2 ms longer than it should, whatever the buffer, in every chain and the mixer at once. That is exactly what Tom's reports
showed, and why nothing in the app and neither speed switch made a difference.

How it was found: Tom's three reports of 10 December (build 385: both switches off, awake on, one core) were alike, about one
slow block in 300, each about 2.4 ms, all "the thread's own work ran long", never pushed aside, with every core held at full
speed in the second. Then a Claude session on the W1 itself (Tom's idea) looked while it played and switched the power saving
off by hand: **about 60 slow blocks in 30 seconds with it allowed, none in 30 seconds and none in 120 seconds with it held off.**
The firmware stall count was 0, and keeping the processor awake changed nothing.

**The cure** is in the rig's tuning service (`gigrig-tune`, written by `linux/install.sh`, run at every start): it writes 0 to
`/sys/kernel/debug/dri/*/amdgpu_gfxoff`, which holds the graphics core on, and leaves one word in `/run/gigrig-tune/gfxoff`
(`off` = held off, `allowed`, `missing` = AMD graphics but no such file, `none` = no AMD graphics). A computer without AMD
graphics is left alone. Where it shows:

**Before the desktop signs in** (10 Dec 2026, the W1's first start on build 403): the tuning service used to run late in the start-up,
and the app opened 18 seconds before it, which gave 22 slow blocks in the app's first 15 seconds (worst 163%). The service now runs before the
sign-in screen, and the launcher (`gigrig`) also waits up to 45 seconds for the service's word in `/run/gigrig-tune/gfxoff` before it starts the
app. Both come from `linux/install.sh`, so the install line must be run once more for them to take.

**Proving each start** (14 Dec 2026): the report's HEALTH HISTORY has a line **First 30 s of sound this run**, the dropouts, blocks over
time and seconds close to overload in the app's first half-minute of sound, ending "a clean start" or "not clean". A rough start
shows there as text, so Tom never has to describe it. `HealthLog::troubleAtStart` (checks in part `backup`).

**The driver loads late** (10 Dec 2026, the W1's first start on build 407): running that early, the tuning step started 0.12 seconds after the
graphics driver began to load, did not find the chip where it looked (`/sys/class/drm`, which the driver makes), wrote "none" and skipped the
cure: 384 slow blocks in six minutes. It now knows the chip from the computer's own list of parts (`/sys/bus/pci/devices`, maker 0x1002, a
display), which is there before any driver, and then waits up to 30 seconds for the driver's file. **It must never say "none" when that list
holds an AMD display chip.** `linux/gigrig-tune-test.sh` holds it against a pretend computer whose driver arrives three seconds late (CI runs
it). The stop-gap on build 407: `sudo systemctl restart gigrig-tune` after each start.

- The app's report, in the dropout watch: "Graphics core's power saving: held off ...".
- `linux/rig-check.sh`: a line that fails if it is allowed.
- `linux/spike-look.sh`: the graphics driver's interrupt rate, and with `--deep` the setting as it stands right now.

The way back by hand (until the next start): `sudo sh -c 'for f in /sys/kernel/debug/dri/*/amdgpu_gfxoff; do printf "\001\000\000\000" > "$f"; done'`.
The value is a raw 32-bit number, not text: read it with `sudo dd if=<file> bs=4 count=1 | od -An -tu4`. The driver counts
each 0 written and wants a 1 for each, so the service writes only when it reads "allowed".

What it costs: the W1 drew 12.6 W with the graphics core held on, no difference that could be seen. **Not measured carefully
for a USB power bank**: do that before a gig without mains. If the debug file ever goes away in a newer kernel, the fallback is
the start-up option `amdgpu.ppfeaturemask=0xfff73fff` (a grub change: ask Tom first).

**What this rules out** of the theories below: a dozing or slow core (1), the Power Mode service (2, it was real and is fixed,
but was not the spikes), being pushed aside by interrupt threads (3), a firmware stall (4), heat (5) and page faults (6). **The
two speed switches are not needed**; they stay in the app, off, as tools for another computer. The sections below are kept as
the record of how the search went.

## The last small spikes: where a slow block's time went (17 December 2026)

**Still open when this was written.** After the cure above the W1 runs clean nearly all the time, but about eighty blocks a day
(of some 130 million) still take three or four times their usual time: Tom's report of 17 December on build 503 had 4 in 2 minutes
48 seconds, the worst 0.87 ms against a block of 0.67 ms (130%), on a rig whose blocks usually take about 0.22 ms. Every one read
"the thread's own work ran long": never pushed aside, no memory fetched, the processor at full speed before and after, the clock
on the wall and the thread's own clock agreeing. They are too short to be heard so far (no late block, no dropout), but the
7-day Trend line is amber because of them, and they are the thin end of what a heavier act would feel.

What the code says: nothing was found that works in bursts. The amp model does the same work every block; an effect that is
switched off keeps running unheard so the load never steps; the only planned doublings are a chain or a mixer channel changing
its row of effects (old and new side by side for 10 ms, or an old delay or reverb ringing out for up to 10 s), and those happen
only when something is changed.

What the old list could not say is **which** work ran long, so the app now has a stopwatch with a lap button
(`src/effects/BlockLaps.h`). The sound thread presses it as it leaves each piece of work: every effect of every chain, every mixer
channel (once before the looper and once after), the looper, each of the mixer's four reverbs and delays, every output. The
watch keeps each piece's usual time, and for a slow block the report (Linux, in the dropout watch) now adds:

- under each of the six slowest blocks: what a block usually takes, and the three pieces that ran longest over their usual
  time ("Electric: Amp model (NAM) 0.58 ms (usually 0.08)");
- **Where the slow blocks lost their time**: how often each piece alone took half or more of a block's extra time, and how
  often the extra was spread over several pieces;
- **A usual block**: the usual time of the effects, the mixer's channels, the looper, the rest of the mixer and everything else.

**How to read it.** The same piece nearly every time is that piece's own code doing something in bursts: fix that effect or
that part of the mixer. A different piece each time, about as often as each piece's share of a usual block (the amp model most,
then the mixer's outputs), is the processor itself standing still for a moment under whatever happened to be running. The
thread's own clock cannot tell that from work, and the firmware's own pauses (SMI) are the usual cause; then the app is not at
fault and the next look is at the computer (the BIOS, `linux/spike-look.sh --deep` left running for hours, since at three an
hour a short look sees none). Spread over several pieces at once is a slow-down of the whole processor that lasted the block.

What it costs: one read of the system's clock per press, about a hundred presses a block, well under a hundredth of a block.
It only reads the clock: a chain that is timed sends exactly the samples of one that is not (a check, part `backup`). Only
Linux has the list, so only Linux times.

### One burst that was found: starting an overdub (17 December 2026)

Reading the looper for the same reason turned up one real burst, though not the cause of the spikes above (those happen with
no loop recorded). When an overdub starts on a track, the overdub before it is first folded into the loop, and that was done
at 65,536 samples a block on all three lanes of the track, used or not. Measured in the cloud that is 0.18 to 0.25 ms a block,
a quarter to a third of a 64-sample block at 96 kHz, for about thirty blocks on a 20-second loop, on every overdub. It is memory
traffic, so it comes on top of whatever else the block does. The fold now moves 16,384 samples a block, still hundreds of times
faster than the new overdub's writing that it has to stay ahead of, and only on the lanes the track uses: a few hundredths of
a block. The loop that comes out is the same to the sample (the looper's checks). **Not yet measured on the W1**: the report's
"the looper" piece in the slow-block list is where it would show.

### A second find: the amp doing double work after two quick changes of model (17 December 2026)

When the amp's model changes (the amp switch, the picker, a song with another amp) the old model and the new one both
run for a fiftieth of a second while one fades into the other, and the old one is then handed back to be thrown away.
There is room for one old model waiting at a time. With two changes close together (the amp switch pressed twice) the
second old model found that place taken, and it went on running, unheard, beside the new one **until the next change of
model**, which could be the rest of the night: about double the amp's work in every block, and the amp is the heaviest
thing in the Electric chain. Nothing was heard and nothing was wrong on screen but a higher DSP figure. Now the old model
runs only while its fade lasts; if it has to wait, it waits without working (`NamAmp::processChunk`). A check holds it
("amp: after two changes of model close together only one model is left running"). Whether this ever happened on Tom's
rig is not known: his reports' Electric loads look like one model.


## A folder button made one late block (10 December 2026)

At 2:46:01 PM on the day the spikes were cured, the W1 had one late block: 31.8 ms on the clock, 2.2 ms of work, and the
report said the sound thread had fetched 284 pages of memory inside it and 145 in the next. The Break music folder had
been opened from the app's **folder** button at that moment.

**The cause.** The ordinary way to start another program on Linux (`fork`) makes the system write-protect ALL of the
app's memory for a moment so the new program can share it. With the app holding 2 to 3 GB that takes tens of
milliseconds, and afterwards the sound thread has to fetch afresh every page it writes to. JUCE's folder buttons
(`File::startAsProcess`), `URL::launchInDefaultBrowser`, `File::revealToUser`, `ChildProcess` (the screen dimming's
`ddcutil`, the spare drive's Mark as good) and the desktop's file chooser all start programs that way. Shown in the
cloud with a small program holding 1.5 GB: a working thread fetched 2,050 pages and one pass took 21 ms after a `fork`,
and nothing at all after the same program was started with `posix_spawn`.

**The cure** (in the app, nothing to set on the rig): `src/Launch.h`. `launch::open` opens a folder or a web address and
`launch::run` runs a program to its end, both with `posix_spawn`, which shares nothing that way. Every caller in the app
uses them, and on Linux the two file choosers of the Effects tab are the app's own, not the desktop's.

**The rule: nothing in `src/` starts a program any other way.** `tools/check_no_fork.sh` (run by CI) fails the build if
one of those JUCE calls comes back, and a check in the self-test (part `spare`, "launch: starting another program makes a
working thread fetch no memory afresh") holds the launcher itself to it.

**What it was not:** the break music's own code (the sound thread fetched 2 pages at Play and 4 in the first second,
measured), and the system moving memory about (every compaction and migration counter on the W1 read 0).

## The stress test, and the cores' deepest sleep (18 December 2026)

An hour and more of everything at once on the W1 (build 532, the Scarlett at 96 kHz / 64): all four chains, the mixer
with all four of its effects, six loops with overdubs, a recording to the drive, and one of Tom's test takes played
round and round as the input by the virtual soundcheck. **No dropouts.** A usual block took 0.385 ms of its 0.667 ms
(the effects 0.20, the mixer 0.18); the loads were Electric 14% average and 21% peak, the mixer 15% and 23%.

**What the last small spikes were.** A recorder kept the system's own log of every interrupt and every change of thread
and froze it at each slow block. In thirty untouched minutes there were six slow blocks, and in all six:

- no interrupt of any kind landed on the sound thread's core during the block, and no firmware pause was counted;
- the Scarlett's USB work was on another core (the lead of 17 December was wrong for these);
- the core had dozed for about half a millisecond just before (four times longer than usual), long enough to drop into
  its deepest sleep, "C3", which takes 350 millionths of a second to wake from and leaves the core's memory of its
  recent work cold. The block then ran slow in every part at once, which is why the stopwatch said "spread over
  several pieces" and never named one effect.

With that sleep state switched off on every core, the next thirty minutes of the same load had two slow blocks and
nothing late. So **`gigrig-tune` now switches off every sleep state that takes longer than 100 millionths of a second
to wake, at every start**, and leaves one word in `/run/gigrig-tune/deepsleep` (`off`, `none`, `allowed`); the report
("Processor's deepest sleep"), `linux/rig-check.sh` and CI's `linux/gigrig-tune-test.sh` show and hold it. The lighter
sleeps stay, so the cores still rest. The Audio tab's **Keep the processor awake** is not the way: it stops every sleep,
the cores spin all the time and the computer runs far hotter. The cost of this change: the hottest reading in the test
went from 65 to 78 °C at full load, so the power drawn rises a little; measure it again before sizing a battery.
The way back by hand: write 0 to `/sys/devices/system/cpu/cpu*/cpuidle/state*/disable`.

**Six against two is a small count.** Read the health log's daily lines for a week on the new build before calling it
cured: about eighty a day before, and a clear drop expected.

**What is left.** One of the two remaining slow blocks was the Scarlett's USB interrupt thread (priority 83) taking
the core from the sound thread (priority 70) for a moment; rare, and left alone. Bursts of slow blocks, and two late
blocks, came only when Claude's own measuring tools moved gigabytes of memory about; in steady running the app makes
no memory calls and the sound thread fetches no memory. At full load a buffer of **48 samples** ran ten minutes with
ten slow blocks, nothing late and no dropouts (3.0 ms in and out against 4.0 ms at 64); **32 samples** had 178 slow
blocks and has no margin. 64 stays the standard until Tom chooses otherwise.

## The speed switches and the slow-block list (9 December 2026)

Written before Tom's second sitting with the W1 (Thursday 10 December), from his three reports of the first night. **Nothing
here is proven on the W1 yet.** The cause was still open, so this build measures more and gives Tom two switches to try.

### What the first night's figures say

- Average load light (about a third of a block at 96 kHz / 128), yet two to four blocks a second took longer than their own
  time. No dropouts, almost no late blocks.
- The extra time was about 2 to 4 ms whatever the buffer (64, 128 or 512), in the effects and the mixer alike, with nothing
  plugged in. So it is not one effect's own work: something slows or stops the whole thread for a moment.
- The app's sound code was read through for this: it takes no lock it could wait on (only "try" locks), and its memory is
  locked in place since build 368.
- The BIOS power limit and Ubuntu's Power Mode menu on Performance did not cure it, but the Power Mode service was still
  running then, so the processor's own setting was never proven to be full speed.

### The theories, most likely first (Claude's ranking, not proven)

1. **The processor is slow for a moment when a block starts.** The sound work runs for a third of each 1.3 ms and sleeps for
   the rest, so the core keeps dropping into a sleep state or a low speed, and the thread is often moved to a core that has
   been asleep. A core that has just woken, or just been given the thread, runs slowly for a millisecond or two before it
   is back at full speed. Fits: the same extra time at every buffer size, every part of the work slowed together, light
   average. Told by: "processor running slowly" and "just moved" counts, and a low "speed at the start of a block".
   Tried by: **Keep the processor awake**, then **Sound work on one core**.
2. **The Power Mode service undoing the rig's full-speed setting** (fixed in build 368 once the install line is run again).
   Told by: the "CPU speed setting" line reading `performance` for both, and "Speed control".
3. **Something more urgent pushing the thread aside** (an interrupt handler set above it, the graphics driver while Firefox
   draws the board's page). Told by: "pushed aside" and "clock ran on while the thread did not". Tried by: closing Firefox
   for one report; then the interrupt priorities (`rtirq`).
4. **The computer's own firmware stopping every core for a moment** (some mini PCs do). Told by: slow blocks with none of
   the marks and full speed before and after, on every core alike, both switches no help. Only a BIOS setting or update helps.
5. **Heat or the power limit holding the whole chip back.** Told by: "Hottest reading" near 90 C or more, speed low on average.
6. **Memory being fetched** (page faults). Told by: "fetched memory" counts. Should be gone since build 368.

### What the report now says (Linux, in the dropout watch)

- **"Speed switches: ..."**: how the two switches stand, and whether the system took them.
- **"Looked at N blocks: N slow. The thread changed core N times."**
- **"Processor speed at the start of a block: nn% of its best on average, nn% at the lowest"**: a short fixed sum is timed at
  the start of every block against the quickest it has ever run. Near 100% on average is a processor that stays awake.
- **"Of the slow blocks: ..."**: how many had each mark (a block can have several): processor running slowly (under 60%),
  just moved to another core, pushed aside, waited for something, fetched memory, clock ran on while the thread did not.
- **The six slowest blocks**, one line each, with the same facts.
- **"System", "Speed control", "Sleep states of a core", "Hottest reading"**: how this computer's processor is set up.

All of it is `src/SlowBlockWatch.*` (plain C++, Linux only; checks in the `backup` part of the self-test). The audio thread
makes four short calls into the system per block for it and waits for nothing; measured at about 3 millionths of a second a block.

### The two switches (Audio tab, Linux only, both OFF until Tom turns them on)

- **Keep the processor awake**: asks the system to keep every core out of its deep sleep while the app runs (the system's
  `cpu_dma_latency` request; `linux/install.sh` lets the audio group make it, `linux/rig-check.sh` says if it may). Costs a
  few watts, which matters on a USB bank. It ends by itself if the app stops.
- **Sound work on one core**: the audio thread stays on the last whole core, so it is never moved.

Each is remembered in the settings folder's `audio-tuning.txt` (keys `keepawake`, `onecore`: on Tom's disk, never rename;
one computer's own file, never restored from another computer's backup), and changing one starts the dropout watch afresh so
each report is for one setting. **Whether either becomes the rig's ordinary setting is decided by Tom's reports, not before.**

## Looking live on the rig computer (Tom's idea, 9 December 2026)

Tom's thought, as a crane technician: open the cubicle and look for the fault while it is happening, instead of only reading
the report afterwards. On the rig computer that is a Claude session running on the machine itself (Remote Control,
`docs/linux-setup.md` Part F, the set-up day page's Part 8) while the app plays and Tom calls out what he hears and sees.
The W1 is a bare standalone box and Tom is happy for the session to have the run of it. **Not done yet: first try Thursday 10 December.**

### For the Claude session on the rig: the brief

1. Read this file's "The speed switches and the slow-block list" first: the theories and what each report line means.
2. Run `linux/rig-check.sh`, then `linux/spike-look.sh` while the DSP figure misbehaves. It only looks: the app's threads and
   their priorities, interrupt threads above the audio thread, each core's speed range and time in each sleep state over the
   sample, the busiest interrupts, how often the audio thread moved or was pushed aside. `--deep` (sudo) adds the kernel's own
   stall detector (`hwlat`: does the firmware stop the cores?) and a trace of what took the audio thread's core from it.
3. The app's report is still the block-by-block truth. Read it yourself: with the remote screen on (it is on the rig, for the
   board's screen), `curl -s http://localhost:8080/api/report` is the whole Copy report text, and `/api/state` and `/api/live`
   are what the page sees (`docs/remote.md`). Never ask Tom to paste a report the session can read. If the port does not answer,
   a screenshot (`import -window root`) or Tom's Copy report still works. The logs are in `~/gigrig/logs/`.
4. Change ONE thing at a time, say what and why before doing it, and watch the DSP figure for a minute or two after each.

### What may be tried live, and the way back

Everything in this list goes back by itself at a restart of the computer, or by the line given. Nothing here is a fix until it is
written into `linux/install.sh` or the app in a pull request, checked by CI and published as a build: the rig runs builds, not hand edits.

- The app's two switches (Audio tab). Back: untick.
- Close Firefox, or the board's page, for one measurement (theory 3). Back: open it again.
- A core's sleep states off by hand: `echo 1 | sudo tee /sys/devices/system/cpu/cpu*/cpuidle/state[2-9]/disable`. Back: `echo 0` to the same, or restart.
- The speed control's settings by hand (`scaling_governor`, `energy_performance_preference`, `scaling_min_freq`). Back: `sudo systemctl restart gigrig-tune`, or restart.
- An interrupt thread's priority (`chrt -f -p <prio> <tid>`) or which cores an interrupt may use (`/proc/irq/<n>/smp_affinity_list`). Back: restart.
- The audio thread's own priority (`chrt`). Back: restart the app.

**Not live, ask Tom first and do it through a script:** kernel start-up options (`/etc/default/grub`), installing or removing
packages, a BIOS change, a different kernel. Each can stop the computer starting, so each wants its own step and its way back written down first.

**The gig rule still holds:** the W1 is not yet the gig rig, but treat it as one. Never leave it in a state that the next plain
restart does not clear, never edit a build in `~/gigrig/builds`, and `linux/rollback.sh` is the one step back to the last build.

### Sudo for the day

The session cannot type Tom's password. He gives it the right with one line (on the run sheet step `w1-live`); the file is
`/etc/sudoers.d/99-gigrig-claude-day`. **Tom's word, 10 Dec 2026: the right may stay, and he may leave the W1 on and connected so
the work carries on while he is away** (the W1 is a bare box with nothing else on it, and the aim is speed). So do not remove the
file at the end of a sitting; `sudo rm /etc/sudoers.d/99-gigrig-claude-day` takes it away whenever he asks. It changes none of
the rules above: nothing is restarted while Tom might be playing, BIOS changes are Tom's, and a fix is a pull request.

### Who does what on the rig computer (Tom, 10 Dec 2026)

The session does every check that needs no ears and reads the results itself: the load check, closing and crashing the app, going
back a build and updating, loading a song, act and venue, a recording, a backup, the start-up check. `POST /api/cmd` takes every
order the page can send (`docs/remote.md`); a recording Tom made once on the W1 (run sheet step `w1-take`), played as a virtual
soundcheck (`check.start`), is the full load with his own footwork, for load checks, overnight runs and a soak of a new build
before he sits down. **Not reachable by an order, so Tom's or the window's:** the glitch check, Measure latency, the buffer size
and the two speed switches. Tom's part is what needs ears, hands or the wall switch. **Read in the code on 9 Dec 2026, not yet
tried on the W1: say so until it has been.**


## Sound lost: a link that takes too little

Added 11 December 2026. On the CQ12T at a buffer of 32 samples the interface asked the app for only about two thirds of the blocks that
96 kHz calls for. A third of the sound never left the computer, and no counter moved: no block was late by the app's rule and the driver
counted nothing. The health watch now also holds the samples the interface has asked for against the clock (`AudioEngine::samplesRun`,
`HealthLog::Now::samples` and `rate`). When two four-second stretches in a row come in under 95%, every screen shows the red **SOUND LOST**
chip for 30 seconds and the report's health history says "Sound the interface took: TOO LITTLE", with the percentage. The cure is a bigger
buffer. A device that is closing, opening or changing its rate is never counted, and nothing is written to `health-log.txt` for it yet.
The audio thread only adds one number per block.
While the chip is up the Rig screen's **Audio** line (and its tile on the start-up check) is red too and gives the same percentage
(14 Dec 2026: on the W1 the chip showed while that line still said all was well; `HealthLog::soundLostPercent`).

## When the glitch check hears no tone (12 Dec 2026)

The check trusts an input only if the tone comes back louder than about -50 dB and everything on it that is not the tone stays
under 2% of it (the check cancels the tone's two notes and looks at what is left, which makes it very sensitive to hiss and
other sound). After the Scarlett's firmware 3.0 update the W1 heard the latency ping but the glitch check found no input. Since
then a "not coming back cleanly" report has a **Last look** line with each input's level and background, so the reason is in
the report itself.

**Breaks on the Scarlett's Loopback (build 445, firmware 3.0).** With its outputs pinned the check locked on the Loopback (input
9, a copy the unit makes of OUT 1 and 2) and counted a burst of about 12 breaks, some 1.2 s long, every 4.4 s, with Mute inputs
on too, and with no dropout or late block at all. While the check runs the app sends nothing but its pure tone, so the burst comes
from the unit or the USB link, not the rig. Whether OUT 1 and 2 at the sockets carry it is the open question. So since that day a
clean socket always wins over the Loopback when the check picks an input, the report says when it heard only the Loopback, and the
order `audio.glitch` takes `input` (1 to 16) to watch one socket: run a lead from an output into a line input and watch that.
After a cold start the W1 found it worse and **at the real sockets too** (In 5, Tom's lead from OUT 1: background 598%), and
once more every reopen was clean. Since then the app opens a Scarlett once more 1.5 s after its first open in a run
(`docs/linux-setup.md`, "Firmware 3.0"; report line "Start-up reopen:").

