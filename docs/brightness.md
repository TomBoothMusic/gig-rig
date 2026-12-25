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
| **Night by**, **Night at** | Night by itself: see "Night by the clock" below. Sunset to start with |
| **Saver by** | Hand or Wire: see "Saver by itself" below. Hand to start with |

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
- The small switch screens stay as they are (decided by Tom, 5 Dec 2026: big blocks of colour read fine dim).
- The touch or turn that wakes the screen also does its normal job. Nothing is swallowed.
- With the controls locked (the carry lock) nothing wakes it.
- **Wake** off leaves the screen dim whatever is touched. **For** sets the seconds.

## Night by the clock

Tom, 5 Dec 2026: the screens should go dim by themselves in the evening. **Night by** has three choices:

| Night by | What happens |
|---|---|
| **Sunset** (the start) | Day turns to Night at sunset. The rig works sunset out from the date and the place, with no internet. In Hobart that is about 8:36 pm in early December and about 4:43 pm in late June, so it follows the seasons, which a fixed time cannot |
| **Time** | Day turns to Night at the **Night at** time (7:00 pm to start with, Tom's figure) |
| **Hand** | The clock is left out of it |

- **Night turns back to Day at sunrise**, in both Sunset and Time.
- **Only the moment of crossing changes anything.** If Tom taps the chip back to Day after dark, it stays Day until
  the next sunrise and sunset. A rig switched on after dark goes to Night on its first second.
- The clock never takes the rig out of Saver.
- The card shows tonight's times, for example "Night at 8:36 pm (sunset), Day at 5:27 am."
- The time used is the rig's clock (the top bar's, with the Clock card's shift), so a wrong clock moves sunset with it.
- **The place** is Hobart (latitude -42.88, longitude 147.33). Anywhere in Tasmania is within a few minutes of it.
  For somewhere else, change the `latitude` and `longitude` lines of `brightness.txt` (south and west are minus).
- Where the sun does not set at all that day, Sunset uses the Night at time instead, and Day comes back at 6 am.

## Saver by itself (the power sense wire)

Tom, 5 Dec 2026: Saver should come on by itself when the rig runs from a USB bank. The rig's power plan joins mains
and bank so that nothing knows which one is carrying it, so this needs **one thin wire and two resistors**
(`firmware/shared/PowerSense.h`). **Not wired or tried yet; nothing is bought.**

**The wire.** From the **mains power supply's own DC output** (its plus, before the point where it joins the bank's
feed, so the bank can never lift it) through a **100 k** resistor to the controller's **pin 20**. An **18 k** resistor
from pin 20 to ground. The controller's ground and the supply's minus are already joined.

| Mains supply's output | Pin 20 sees | Read as |
|---|---|---|
| 16.5 V | 2.5 V | on |
| 19 V | 2.9 V | on |
| 20 V | 3.05 V | on |
| off, or the wire not fitted | 0 V | off |

The pin must see between 2.3 V and 3.3 V with the supply on. The two resistors do that for a supply of 15.5 to 21.5 V.
For a 12 V supply use 33 k in place of the 18 k. The 100 k also makes the wire safe: it can pass a fifth of a
milliamp at most, so a slip of the wire damages nothing. Solder the 100 k at the supply's end, so the long wire
carries no power. The pin is only looked at as on or off, so it does not disturb the kick pad's readings.

**Parts:** one 100 k and one 18 k resistor (quarter watt), two spares of each, and a length of hook-up wire. They are
on the Rig Parts List.

**In the app.** Set **Saver by** to **Wire**. Then:

- The mains going puts the rig in **Saver**. The mains returning puts back what the clock says (Night after dark,
  Day otherwise) or, with Night by on Hand, what was in use before.
- Again only the change does anything: on a bank in the sun, tap the chip to Day and it stays Day.
- **In Saver after dark each screen takes the dimmer of its Saver and Night levels**, so a night on the bank is no
  brighter than Night.
- The card says "On the mains." or "No mains: on the bank."
- A board with no wire reads "off" for ever, which is why Saver by starts on **Hand**. With Wire chosen and no
  controller talking, the card says so and nothing changes.
- The controller says what it sees when it changes (after half a second of holding still) and every two seconds
  (CC 103 on channel 1: 127 mains, 1 no mains).

## The battery

Tom, 25 Dec 2026: the rig should say how full its battery pack is, and the lid must still lift off the base on plugs
only. **Not wired or tried yet.** A second thin wire, the same two resistors as the mains wire, and a capacitor
(`firmware/shared/PowerSense.h`, "The battery wire"):

- **In the base:** from the pack's plus through a **100 k** resistor to the wire, an **18 k** and a **100 nF** from the
  wire to the pack's minus (ground). Same for the mains wire (100 k and 18 k). Only these low voltages cross to the lid.
- **The plug:** **P23 POWER SENSE**, a 3-way JST-XH on the switch board (holes A14 to A16): pin 1 mains, pin 2 battery,
  pin 3 ground. W12 takes the mains to the Teensy's pin 20 (hole H7), W13 the battery to pin 23 (hole H4).
- **What the pin sees:** 16.8 V (full) gives 2.56 V, 12 V gives 1.83 V, 20 V would still be only 3.05 V. The 118 k draws
  about a seventh of a milliamp: nothing beside the rig, but unplug the pack to store it for months.

The controller reads pin 23 ten times a second and once a second again with its own weak pull to ground on for a moment:
a pin fed by the divider hardly moves, a pin with nothing on it drops to nothing, so **a loose wire never shows a battery**.
It sends the voltage as CC 104 (tenths of a volt; 0 = no battery) when steady for two seconds, on a move of 0.2 V and every
five seconds.

**The app** shows **BAT nn%** in the top bar of every screen only while the controller says there is a pack (live `bat`):
amber at 20% or under, red at 10% or under, with a pop-up each time it drops a level. A tap says the volts. The report has
a "Battery" line. Nothing changes by itself. The percentage is a resting lithium cell's curve times four
(`power::batteryPercent`); under the rig's load it reads a little low. **After a bench run with the real pack**
(voltage noted every few minutes from full to the cut-off) only that table changes.

## How a screen is dimmed

The screens are not bought or wired yet, so the way each is dimmed is a choice on the card, not something built in.
Every way works from the same Day, Night and Saver levels.

**Main by** (the main screen):

| Choice | How | Good and bad |
|---|---|---|
| **Picture** (the start) | The board's own page lays a black sheet over itself | Works on any screen with nothing extra. The backlight stays fully on behind it: black still glows a little, and **no power is saved** |
| **DDC** | The rig computer tells the screen its brightness down the HDMI lead | The real backlight dims, so black is black and power is saved. Only some screens take it. `linux/screen-dimming.sh` finds out in a minute |
| **Wire** | A wire from the controller's **pin 28** (pin 7 until 21 Dec 2026) to the dimming (PWM) input of the screen's driver board | The real backlight dims. Needs a screen whose board has that input, and the switch screens' sending switched on |

**Sw scr by** (the 18 small screens):

| Choice | How | Good and bad |
|---|---|---|
| **Picture** (the start) | The controller darkens every dot before it sends it | No extra part, works on the bench today. The backlights stay on: black glows a little and no power is saved |
| **Backlight** | A transistor on the controller's **pin 36** (pin 6 until 21 Dec 2026) switches the screens' shared backlight feed on and off very fast | The proper dimmer: black is black and it saves power. One transistor and two resistors (below) |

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
3. Its **gate** leg through a **100 ohm** resistor to **Teensy pin 36** (pin 6 until 21 Dec 2026).
4. A **10 k** resistor from the gate to ground. This holds the screens **on** whenever the Teensy is off, starting or
   unplugged, so a broken wire fails bright, never dark.

All 18 backlights together draw about 0.8 A (45 mA each by the Waveshare figure in `docs/bench-test.md`), which this
part carries without getting warm. The pin switches about 36,600 times a second: above anything an ear or the
interface can hear, and fast enough not to show as bands on a wedding video. **Unproven until built:** whether the
switching shows up as noise in the kick pad's readings (pin 22) or the sound. If it does, the first thing to try is a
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

### The Newhaven 10.1 inch (bought 11 Dec 2026)

Newhaven's answers (their engineer, 9 Dec 2026): no dimming over HDMI or USB is offered, so **DDC** will not work;
it has a **PWM terminal** on its driver board (CN6, the small push-button terminal block), and it dims by **how fast**
that input switches, not how long it is on: **200 times a second is dim, 2000 bright**. So for **Wire** the controller
holds pin 28 half on, half off and changes its speed with the level (`mainScreenDimsBySpeed`, `mainScreenSlowHz`,
`mainScreenFastHz` in `firmware/shared/BoardPins.h`; the sum is `dimSpeed` in `firmware/shared/ScreenDimmer.h`,
checked in part `bright`). **Not tried:** whether 3.3 V from the Teensy is enough for that terminal, which way its
light follows the speed between the two ends, and what it does with nothing on it (expected: full). Until a wire is
on it, **Picture** is the way, and the screen runs at full behind it.

## Saver, and running from a USB bank

Backlights are a real part of what the rig draws. Estimates until measured: the 18 small screens take about 2.6 W
together, and a 1000 nit 8 to 9 inch screen's backlight roughly 6 to 10 W at full. The whole rig is estimated at 35
to 60 W in use. Saver's 50 asks each backlight for a quarter of its light, which would save roughly 6 to 9 W: **about
10 to 20% more running time from a bank.** Measure it on the bench with the real screens before trusting it.

**Only a dimmed backlight saves power.** With both screens on Picture, Saver saves nothing, and the card says so.

**Saver is chosen by hand until the power sense wire is fitted** ("Saver by itself" above): without it nothing tells
the rig which supply is carrying it. Outdoors in daylight on a bank, Saver may be too dim to read: that is what Wake
is for, or tap the chip to Day, which stays until the power changes again.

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

7. On the Brightness card, set **Night by** to **Time** and **Night at** to a time a few minutes ahead. Leave the
   chip on Day. When the clock reaches that time the chip turns to **Night** by itself. Tap it back to Day: it stays.
8. Set **Night by** to **Sunset**. The line under the controls gives tonight's sunset and tomorrow's sunrise. Check
   them against a weather app (they should be within a few minutes), then put Night by where you want it.

**The power sense wire (test board, once its two resistors are in):** set **Saver by** to **Wire**. With the wire's
far end on the supply, the card says "On the mains." Take the wire off (or switch the supply off with the controller
still powered over USB): within a second the chip says **Saver**. Put it back: Saver leaves. Paste the report.

**With the test board:** tick **Send** on the Switch screens tab, choose Night, and all the small screens darken
together. Turn any knob: the main screen lights up, the small screens do not.

**With the main screen on the mini PC:** run `~/gig-rig-code/linux/screen-dimming.sh`, then `--setup` and `--try` if
it says to, and paste what it prints.

## For a later Claude

- The file is `brightness.txt` in the app's settings folder. Its words (`mode`, `day main`, `night switches`,
  `main by`, `switches by`, `wake`, `wake seconds`, `night by`, `night time`, `latitude`, `longitude`, `saver by`,
  and the values `off`, `sunset`, `time`, `hand`, `wire`, `day`, `night`, `saver`, `picture`, `ddc`, `wire`,
  `backlight`) are on Tom's disk: never rename, only add. It belongs to one computer (`Backup::machineSettings`).
- The controller's message numbers (CC 100, 101, 102 to the controller, CC 103 from it, all on channel 1) are
  shared by two programs updated separately: only add.
- The clock and the wire change the set-up only at a crossing (`Brightness::clockTick`, `powerHeard`), never
  continuously, so Tom's hand always wins until the next crossing. Keep it that way.
- The sunset sums (`Brightness::sunTimes`) are held to Hobart's real times by checks. No internet, no library.
- The page can choose only among the ways of dimming built in. It can never name a program to run (a check): the
  page has no password.
- `Brightness` opens no MIDI output. Its levels go out through `SwitchScreens::setDimLevels`, so the switch screens'
  rule (off opens nothing) still holds (a check).
- A new way to wake the screen calls `Brightness::wake` and must ask `RigLock` first.

## Open with Tom

Answered by Tom, 5 Dec 2026: only the main screen wakes; no knob shortcut; yes to the sense wire; 30 and 50 are fine
starting levels; Night by the clock, about 7 pm (built as Sunset, with his 7 pm as the Time choice).

1. Night by starts on **Sunset** rather than a fixed 7 pm. Is that right, or would you rather it started on Time?
2. Should Night come a little before or after sunset (for example half an hour after, when it is properly dark)?
   Built: at sunset.
3. On a bank after dark the screens take the dimmer of Saver and Night. Is that what you want?
4. Where exactly the sense wire joins the power wiring waits on the power diagram being redrawn for the W1 mini PC.
