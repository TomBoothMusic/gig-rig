# Screen brightness: Day, Night and Saver

Built 5 Dec 2026 (Tom's ask: "a way to dim the screen when playing at night"). The code is `src/Brightness.*` (no
screen) and `firmware/shared/ScreenDimmer.h` (the sums, built into the app and the controller's program alike); the
controls are in the top bar of the remote page and on its **Rig** screen; the checks are `src/BrightnessSelfTest.cpp`
(part `bright`). **Not tried on real screens until Tom says so: the main screen is not bought and the small screens
are not wired.**

## What it is for

A screen bright enough to read in the sun (the main screen is to be about 1000 nits) is far too bright on a dark stage,
and eighteen small screens glare with it. One tap makes them all comfortable for the night, and one tap brings the
day's brightness back. A third set-up, **Saver**, is for running from a USB bank.

## The controls

**The chip in the top bar** (every screen of the board, and a tablet) says **Day**, **Night** or **Saver**. One tap goes
between Day and Night. (From Saver, one tap goes to Day.) A phone held upright has no room for it and uses the Rig
screen.

**Rig screen, Brightness card:**

| Control | What it does |
|---|---|
| **Day**, **Night**, **Saver** | Chooses a set-up. Each remembers its own two levels. They start at 100, 30 and 50 |
| **Main** | How bright the main screen looks in the set-up in use, 10 to 100 |
| **Sw scr** | The same for the 18 small switch screens |
| **Wake** and **For** | See "Wake" below. On, for 10 seconds, to start with |
| **Main by**, **Sw scr by** | How each screen is dimmed: see "How a screen is dimmed" below |

Tap **Main** or **Sw scr** and the Adjust knob (ENC 6) turns it. Nothing can be set below 10, so a slip can never
black a screen out. The set-up in use is remembered through a restart, so a crash at a night gig comes back dim.

The numbers are "how bright it looks". An eye does not see light evenly: a quarter of the light looks about half as
bright. So 50 gives a quarter of the light and 30 gives 9%. On a 1000 nit screen, Night's 30 is about 90 nits, which
is roughly a phone indoors.

**The page was already dark** (dark grey with coloured controls), so no separate night theme was built.

## Wake

Tom, 5 Dec 2026: while the main screen is dimmed, touching it, or turning or pushing any knob of the board, lights it
back up so he can see what he is doing, and it dims again by itself about ten seconds after the last touch.

- It lights up to the **Day** set-up's Main level.
- **Footswitches never wake it** (decided by Tom, 5 Dec 2026): he is on them all song.
- The small switch screens stay as they are (Claude's assumption: they are read all song, so they should not jump).
- The touch or turn that wakes the screen also does its normal job. Nothing is swallowed.
- With the controls locked (the carry lock) nothing wakes it.
- **Wake** off leaves the screen dim whatever is touched. **For** sets the seconds.

## How a screen is dimmed

The screens are not bought or wired yet, so the way each is dimmed is a choice on the card, not something built in.
Every way works from the same Day, Night and Saver levels.

**Main by** (the main screen):

| Choice | How | Good and bad |
|---|---|---|
| **Picture** (the start) | The board's own page lays a black sheet over itself | Works on any screen with nothing extra. The backlight stays fully on behind it: black still glows a little, and **no power is saved** |
| **DDC** | The rig computer tells the screen its brightness down the HDMI lead | The real backlight dims, so black is black and power is saved. Only some screens take it. `linux/screen-dimming.sh` finds out in a minute |
| **Wire** | A wire from the controller's **pin 7** to the dimming (PWM) input of the screen's driver board | The real backlight dims. Needs a screen whose board has that input, and the switch screens' sending switched on |

**Sw scr by** (the 18 small screens):

| Choice | How | Good and bad |
|---|---|---|
| **Picture** (the start) | The controller darkens every dot before it sends it | No extra part, works on the bench today. The backlights stay on: black glows a little and no power is saved |
| **Backlight** | A transistor on the controller's **pin 6** switches the screens' shared backlight feed on and off very fast | The proper dimmer: black is black and it saves power. One transistor and two resistors (below) |

Both of the small screens' ways, and **Wire**, need the controller to be listening: the levels ride on the lead the
switch screens already use, so the laptop's **Switch screens** tab must have **Send** ticked. With it off, nothing is
opened or sent, as before, and the card says so. A tablet or phone never darkens itself: it has its own brightness.

A controller with an older program takes no notice. The controller starts every screen at full, keeps the last level
it was told until its power goes, and is told again every two seconds, so a screen never goes dark because the
computer went quiet.

### The backlight transistor (optional, for the test board and the finished board)

Today every small screen's **BL** pin goes to the screens' 3.3 V strip. For the dimmer, the BL pins get a strip of
their own, fed through one transistor:

1. A **P-channel MOSFET made for a low gate voltage** (its data sheet must give its on-resistance at 2.5 V on the
   gate, not only at 4.5 V or 10 V). Candidate: NDP6020P, a three-leg TO-220 part that fits stripboard. Not ordered;
   check its data sheet and stock first. **Buy three: one and two spares.**
2. Its **source** leg to the screens' 3.3 V strip. Its **drain** leg to the new BL strip.
3. Its **gate** leg through a **100 ohm** resistor to **Teensy pin 6**.
4. A **10 k** resistor from the gate to ground. This holds the screens **on** whenever the Teensy is off, starting or
   unplugged, so a broken wire fails bright, never dark.

All 18 backlights together draw about 0.8 A (45 mA each by the Waveshare figure in `docs/bench-test.md`), which this
part carries without getting warm. The pin switches about 36,600 times a second: above anything an ear or the
interface can hear, and fast enough not to show as bands on a wedding video. **Unproven until built:** whether the
switching shows up as noise in the kick pad's readings (pin 14) or the sound. If it does, the first thing to try is a
slower or faster speed (one number, `switchBacklightHz` in `firmware/shared/BoardPins.h`).

The same wire can be added to the enclosure's 3.3 V rail later. Until it is fitted, **Picture** does the job.

### The main screen: what to ask the supplier

The screen's model is undecided (design doc, Control). For the quote request, ask each supplier:

1. Can the backlight be dimmed **from the computer down the HDMI lead (DDC/CI)**, or over the USB lead?
2. If not, does the driver board have a **dimming (PWM) input**? What voltage does it take (3.3 V is what the Teensy
   gives), what frequency range, and is high bright or dim?
3. If neither: are there only buttons? Buttons are no use inside a sealed lid; the screen would then dim by
   **Picture** only.
4. How many watts does the backlight take at full brightness? (For the battery sums below.)

For **Wire**, three lines in `firmware/shared/BoardPins.h` are set to suit the screen bought: which way up
(`mainScreenLowIsBright`), how fast (`mainScreenDimHz`, 20,000 a second to start) and the pin (7). A driver board that
wants 5 V on its dimming input needs a small level shifter between.

## Saver, and running from a USB bank

Backlights are a real part of what the rig draws. Estimates until measured: the 18 small screens take about 2.6 W
together, and a 1000 nit 8 to 9 inch screen's backlight roughly 6 to 10 W at full. The whole rig is estimated at 35
to 60 W in use. Saver's 50 asks each backlight for a quarter of its light, which would save roughly 6 to 9 W: **about
10 to 20% more running time from a bank.** Measure it on the bench with the real screens before trusting it.

**Only a dimmed backlight saves power.** With both screens on Picture, Saver saves nothing, and the card says so.

**The rig cannot tell that it is on the bank** (the power plan joins mains and bank through two diodes, with nothing
that reports which one is carrying it), so Saver is chosen by hand. To make it automatic later, the power board would
need one more sense wire to a spare controller pin that can measure a voltage, like the screens' 3.3 V sense wire.
Outdoors in daylight on a bank, Saver may be too dim to read: that is what Wake is for, or stay on Day.

## The report

**Copy report** has a part headed `=== Screen brightness ===`: the set-up in use, every level, how each screen dims,
what is going out to the controller right now, how often the screen was woken, and what the screen said the last time
DDC was tried.

## Testing it

**No hardware (the laptop, any build with this in it):**

1. Open the app, then the remote page in a browser on the same laptop with `?board` on the end of its address (the
   Remote tab shows the address), so the page behaves as the board's own screen.
2. Tap the **Day** chip in the top bar. It says **Night** and the whole page darkens.
3. Tap anywhere. The page lights up, and darkens again by itself about ten seconds later.
4. Open **Rig**, find **Brightness**, tap **Main** and drag it. The page follows.
5. Tap **Saver**. A yellow line says a darkened picture saves no power.
6. Tap the chip until it says **Day**. Press **Copy report** and paste it.

**With the test board:** tick **Send** on the Switch screens tab, choose Night, and all the small screens darken
together. Turn any knob: the main screen lights up, the small screens do not.

**With the main screen on the mini PC:** run `~/gig-rig-code/linux/screen-dimming.sh`, then `--setup` and `--try` if
it says to, and paste what it prints.

## For a later Claude

- The file is `brightness.txt` in the app's settings folder. Its words (`mode`, `day main`, `night switches`,
  `main by`, `switches by`, `wake`, `wake seconds`, and the values `day`, `night`, `saver`, `picture`, `ddc`, `wire`,
  `backlight`) are on Tom's disk: never rename, only add. It belongs to one computer (`Backup::machineSettings`).
- The controller's message numbers (CC 100, 101, 102 on channel 1) are shared by two programs updated separately:
  only add.
- The page can choose only among the ways of dimming built in. It can never name a program to run (a check): the
  page has no password.
- `Brightness` opens no MIDI output. Its levels go out through `SwitchScreens::setDimLevels`, so the switch screens'
  rule (off opens nothing) still holds (a check).
- A new way to wake the screen calls `Brightness::wake` and must ask `RigLock` first.

## Open with Tom

1. Should a wake light the small switch screens up too, or only the main screen (built: only the main screen)?
2. Wake goes to the Day level. Should it have a level of its own?
3. A knob shortcut for Day and Night without touching the screen (for example holding ENC 6 alone for a second)? Not
   built: the knob holds are filling up (ENC 2 is Mute inputs).
4. Automatic Saver on a bank needs a sense wire on the power board. Worth adding to the power plan?
5. Should Night start by itself at a set time of day? Not built.
