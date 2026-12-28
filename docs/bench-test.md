# Bench tests: the small screens and the piezo kick pad

These tests happen on the bench, before the enclosure exists. They use the board's
controller (a Teensy 4.1) and a small test program for it, which lives in
`firmware/bench-test/` and is built by GitHub into one file, `GigRig-Controller-Test.hex`,
attached to every build on the Releases page.

Tom's step-by-step sheet with the wiring pictures is a page in the project (the "Gig Rig
bench tests" artifact). Since 16 Dec 2026 it is run from the rig computer (the W1, Linux) with
**one** screen and the piezo on one breadboard at the same sitting: screen CS on pin 10, the
piezo on pin 22 through its parts below, both from the Teensy's own 3.3V. The three-screen and
mixer-socket piezo tests are dropped (the ply board proves the screens through the chips, and the
CQ12T is retired). The program below still drives three screens if they are wired. This file is the short version, kept with the code so the two stay in
step. **If a pin changes in `firmware/bench-test/src/main.cpp`, change it here and on that page.**

## Three rules that keep the Teensy alive

1. Unplug the USB lead before adding, moving or removing any wire.
2. Nothing connects to the pin marked Vin or 5V. Everything runs from the pin marked 3.3V.
3. The piezo never goes straight to a Teensy pin. It goes through the resistors and diodes below.

## Loading the test program from a Windows laptop (only if the W1 is not to hand)

1. Download Teensy Loader from pjrc.com/teensy/loader.html and run it.
2. Download `GigRig-Controller-Test.hex` from the newest build on the Releases page.
3. In Teensy Loader: **File**, **Open HEX File**, choose that file.
4. Plug the Teensy in and press its small white button once. Teensy Loader says **Reboot OK**.

The program stays on the Teensy, so after this it can be plugged into the laptop or the rig computer.

## Loading a program from the rig computer (Linux, 15 Dec 2026)

The board check only trusts a Teensy whose program came from the **same build** as the app it talks to. On the
rig computer one command fetches that program for the build running now and loads it:

1. Plug the Teensy into the rig computer with its USB lead.
2. Open a Terminal and type `~/gig-rig-code/linux/teensy-load.sh` then Enter. (For the three-screen bench test
   program instead: `~/gig-rig-code/linux/teensy-load.sh test`.)
3. The first time only, it asks twice for the computer's password: once to install the loader program and once
   to let the computer reach the Teensy. Answer **y** each time. If it then says to, unplug the Teensy and plug it in again.
4. It asks **Load ... now?** Type **y** and Enter.
5. When it says so, press the small white button on the Teensy once. About ten seconds later it says **Loaded**.

The switches, knobs and small screens stop while it loads; the sound carries on, but never do this while playing.
After an app update, run it again so the two match (the board check says when they do not). Each load is noted in
`~/gigrig/controller/loaded.txt`; the program files are kept beside it, one folder per build.

## Three screens on shared wires

The screens are 1.54 inch, 240 x 240, ST7789, the eight-pin kind with a CS pin.

| Screen pin | Teensy | Shared? |
|---|---|---|
| GND | GND | all screens |
| VCC | 3.3V | all screens |
| SCL | pin 13 | all screens |
| SDA | pin 11 | all screens |
| RST (or RES) | pin 8 | all screens |
| DC | pin 9 | all screens |
| BL (or BLK) | 3.3V | all screens |
| CS | screen 1: pin 10, screen 2: pin 7, screen 3: pin 6 | one each |

The pictures are drawn to read the right way up with a screen's row of pins at the TOP, the way the test
board is laid out (turned half a turn on 17 Dec 2026, when the first screen on Tom's bench read upside down).

Add one screen at a time. With no computer talking to it (the app closed, or the Teensy on a USB
battery), the program turns through 15 sample pages, six seconds each, three tiles to a page:
loop tracks in every state, the stop switches, the effect switches in each of the three off
looks, all start/stop, undo, bank, and three sizes of words for judging what is readable in the
sun. These are the real footswitch pictures; `docs/switch-screens.md` says what each one means.

With the Teensy plugged into the computer, the app's **Switch screens** tab can take the three
screens over and show what three footswitches are doing live (tick **Send to the board's
screens**), or hold one sample page still (**The screens show**, **One sample page, held**).

**A lit screen with no picture** (Tom's first bench test, 16 Dec 2026, every wire right; found and cured on his
bench 17 Dec 2026). After the screen's software reset command has gone down the Teensy's own fast wires, these
screens hear nothing more until their CS wire has been lifted and dropped again. The programs hold CS down
themselves through the whole start-up, so the screen heard the reset and then nothing: lit, and blank. It was
found by asking the screen what it had heard (it answers on its SDA wire): the reset then the rest with CS held
was never heard, at 1 MHz or 16 MHz, however long the wait; with CS lifted once after the reset every command
was. So the start-up now lets go of the screens after each reset (`firmware/bench-test/src/SlowWake.h`, which
also sends the start-up again at the program's own speed, because the Adafruit library sends it at 32 MHz
whatever speed is set). **Never send the reset command and carry on with CS held.** Proven on one screen on the
bench; the 18 screens through the chips use the same code and are not tried until the plywood board is. The
**screen finder** (`GigRig-Controller-ScreenFinder.hex`, `linux/teensy-load.sh finder`, same wiring as one bench
screen) is kept for a screen that still draws nothing: it tries the usual ways of talking to it in turn, six
seconds each, and the way that works fills the screen with a colour and its own big number (`src/ScreenFinder.cpp`
lists them).

## The piezo pad on the Teensy

Everything meets at one point, P (one free row of the breadboard):

| Part | One end | Other end |
|---|---|---|
| Piezo red wire | P | |
| Piezo black wire | GND | |
| 1 MΩ resistor | P | GND |
| Diode 1 (1N4148) | plain end at P | stripe end to 3.3V |
| Diode 2 (1N4148) | stripe end at P | plain end to GND |
| 10 kΩ resistor | P | pin 22 (A8) |
| 10 nF capacitor (marked 103) | pin 22's end of the 10 kΩ | GND |

The 10 nF capacitor was added on 17 Dec 2026. A three-hour watch on the W1 with the piezo
unplugged and **Counts from** at 20 found about one tiny stray kick every 2.5 minutes, at random
times (spikes 20 to 24, twice 142 and 114): the pin, held to ground only through the 1 MΩ, picks up
electrical noise like an aerial (single readings of 70 to 90 every quarter second, up to 241; the
program's three-readings rule ignores those). With the 10 kΩ the capacitor filters anything faster
than about 1.6 kHz and leaves a stomp, which takes milliseconds, alone. Without it, set **Counts
from** to about 150. Soldered parts with short leads, a twisted or screened piezo lead and the
grounded metal enclosure all help too; the breadboard's long jumpers make the worst case.

A stomp is sent to the computer as MIDI note 60 on channel 10 with a strength from 1 to 127,
which is what the SPD::ONE Kick sends, with the height of the spike beside it. The Teensy names
itself **Gig Rig Controller**, and the app (the build this program came with, or newer) knows it
by that name: it finds it by itself within about two seconds of it being plugged in or loaded with a new program
(older builds: on the **Device check** tab click **Scan again**), and the **Kick pad** tab's
**Board's pad** row says **Controller connected**. Stomp, and the kick plays. There is nothing to
learn or choose. Screen 1 shows each hit's strength and spike height across its bottom for a couple of seconds.

The two levels (the spike that counts, and the spike that is the hardest hit) are the **Counts
from** and **Hardest at** sliders on the **Board's pad** row. The Teensy keeps them in its own
memory. The full steps and what to paste back are in `docs/kick-pad.md`, "The board's own pad".

Windows sometimes keeps showing a Teensy it has met before under its old name, **Teensy MIDI**.
The app takes that name for the controller too.

All the pad's thinking is in `firmware/shared/PadMessages.h`, which the app is built from as
well, so the app's self-test checks it on every build. `main.cpp` only reads the pin and hands
messages to USB.

**The pin in the finished board.** Decided by Tom on 28 Nov 2026 and built into the board program:
the pad has pin 22 (A8; pin 14 until 17 Dec 2026, see below). Read one pin each, the footswitches, knobs and screens would fill all 42
of the Teensy's easy pins and leave the pad nothing. So footswitches 1 to 16 are read by one small
chip (an MCP23017) over two wires, which hands back fourteen pins: one for the pad, one for the sense wire (4 Dec 2026), two for the screen dimmers and one for the power sense wire (5 Dec 2026), two for footswitches 8 and 16 (21 Dec 2026, off the chip's GPA7 and GPB7), one for the battery wire (25 Dec 2026), and what is left spare.
The whole map is below, under "The controller's pin map".

## The plywood test board (the "board" program)

Decided by Tom on 2 Dec 2026: a plywood board with the real control parts (18 footswitches, 18
screens, 6 knobs, the Teensy and the pad) run from the laptop, so the control side is proven
before the PC, the interface and the enclosure. Every part moves into the enclosure later. Tom's
step-by-step page is the "Plywood test board" artifact in the project (layout, hole template,
shopping list, build and wiring); its sources are in the project files, `test-board/`.

It has its own program, `GigRig-Controller-Board.hex`, beside the bench one on the Releases page
and loaded the same way. It is the same code built with `GIGRIG_BOARD` (the `board` part of
`firmware/bench-test/platformio.ini`), and adds:

- **All 18 screens** chosen through three 74HC595 chips (`selectByChips` in `Screens.cpp`):
  Teensy pin 10 is the chips' latch, the chips share the screens' clock (13) and data (11).
  Which output is which screen is in the pin map below. The screens run a little slower than on the bench (12 MHz).
- **18 footswitches** (the 18th, PAGE, added 2 Dec 2026; where it sits in the top row is Tom's call): twelve on an MCP23017 at address 0x20 on pins 18 (SDA) and 19 (SCL),
  switches 13 to 18 straight to the Teensy (the pin map below, since 21 Dec 2026). Each switch goes
  to ground. Read once a millisecond; a press is sent about 2 ms after the contact closes.
- **6 knobs** (ENC 1 to 6: FOH (MAIN until 10 Dec 2026), MON 1, MON 2, SONG, VENUE, ADJUST; plugs P1 to P4, then VENUE on P6 and ADJUST on P5 since 28 Dec 2026): A, B and push on pins
  2-1-0, 4-5-6, 24-25-26, 30-31-32, 3-29-37, 14-15-16 (since 21 Dec 2026; VENUE and ADJUST swapped 28 Dec, Tom's wiring), the common legs to ground. Watched 5,000
  times a second by their own timer. If a knob counts the wrong way round, swap its A and B wires.
- **Its own check, with no app** (the fault finder, 22 Dec 2026): for 20 seconds after it starts,
  every screen shows **its own number** on its CS plug's colour (P8 red, P9 orange, P10 yellow, P11
  green, P12 blue, P13 purple) with the plug and pin its CS wire is on, **P10 pin 2**, and **no MCP**
  under the number of switches 1 to 12 while the switch chip does not answer. A screen showing
  another number has its CS wire where that number's belongs; a whole colour wrong or dark is that
  plug or its chip. After that, while the sample pages are showing, a footswitch press shows **SW n**
  with its plug and pin (**P19 pin 1**) on that switch's own screen, and a knob shows **ENC n** with
  its plug and running count (**P2 MON 1 +3**, **P2 push**) on screen 1. The serial line says the same,
  with the chip pin or Teensy pin as well. So one walk along the board proves every switch, its screen
  and its wiring, and a dead or crossed wire names its plug.
- **The screens' own supply** (22 Dec 2026): the sense wire (pin 38) is read ten times a second all
  the time, not only while the board check asks. If the screens' 3.3 V comes on after the program has
  started (the charger plugged in after the USB lead), every screen is woken again (reset wire, then
  the start-up commands): before this, a screen that got its power after the start-up commands stayed
  lit and blank until the Teensy was restarted. Never more than once every 5 seconds; with no sense
  wire it does nothing.
- **Letting go of a screen** (22 Dec 2026): the chips hear every clock, so choosing a screen sends 24
  bits along the clock and data wires while the last screen still listens. The program now sends a NOP
  command first, so those bits are ignored. Before this they were three more bytes of picture (a white
  dot at the start of every eight rows, or a wrong setting at start-up). Found by the bus simulation below.
- **Typed orders for Claude on the rig computer** (22 Dec 2026): on the Teensy's serial line
  (`/dev/ttyACM0`, 115200), one per line: `numbers` (the numbers for a minute), `wake` (wake every
  screen again), `speed N` (the screens' speed in MHz, 1 to 24; 12 as built), `drive N` (how hard the
  clock and data wires are driven, 1 gentlest to 7 as built: a gentler wire rings less on a long lead),
  `status` (switch chip, the screens' 3.3 V, what is held down). Kept only until the power goes, so a
  wrong guess never sticks; a good speed or drive goes into the program by a pull request.
- The pad is as on the bench (pin 22), and works beside the switches and knobs: it is read by its
  own timer, ten thousand times a second, whatever the rest of the program is doing.
- **It runs on a half-wired board** (checked 17 Dec 2026, so Tom can wire it a part at a time): with
  no MCP23017 fitted it keeps running and looks for the chip again each second (one line on the
  serial monitor says so); a knob or a switch on the Teensy not wired reads as untouched (pull-ups); a pad
  not wired, or held up by a fault, gives one kick at most (see `docs/kick-pad.md`, "A pad pin that
  stays up"). The Board check says what is missing: no switch chip, a switch held down, the pad
  sitting high.

### The controller's pin map

Every pin number lives in one file, `firmware/shared/BoardPins.h`, which the controller's program
and the app are both built from. A build stops if two jobs land on one pin or the pad is moved to
a pin that cannot measure a voltage, and the app's self-test (part `board`) lists the spare pins.
**Change a pin there, then here, then on Tom's plywood test board page.** Once Tom has soldered,
a pin only moves with his say-so.

Since 21 Dec 2026 the plate has three boards and the pins sit where each plug can go straight into the
strips of the pins it serves (Tom's dry layout showed two boards had nowhere near enough strips). The
hole-by-hole drawing is on Tom's build steps page, part J.

| Teensy pin | Job in the board program |
|---|---|
| 0, 1, 2 | ENC 1 (FOH): push, B, A (A is pin 2) |
| 3 | ENC 5 (VENUE): A (wired to its plug, P6) |
| 4, 5, 6 | ENC 2 (MON 1): A, B, push |
| 7 | **no socket contact**: its strip is MON 1's plug ground |
| 8 | screens' RST |
| 9 | screens' DC |
| 10 | latch of the three 74HC595 chips (screen 1 in the bench program) |
| 11 | screens' SDA, and the first chip's data in |
| 12 | nothing wired, but kept by the Teensy for the screen wires: do not use |
| 13 | screens' SCL, and the chips' clock |
| 14, 15, 16 | ENC 6 (ADJUST): A, B, push (plug P5) |
| 17 | **no socket contact**: its strip is ADJUST's plug ground |
| 18, 19 | the MCP23017's SDA and SCL: footswitches 1 to 12 |
| **20** | **the power sense wire** (optional): the mains supply's DC output through a 100 kΩ resistor, with an 18 kΩ from this pin to ground (`docs/brightness.md`, "Saver by itself"). Reaches the Teensy board as W12 from P23 on the switch board, into hole H7 |
| 21 | spare (can measure a voltage); the pad's next choice |
| **22 (A8)** | **the kick pad**, through its 10 kΩ resistor |
| **23 (A9)** | **the battery wire** (optional, 25 Dec 2026): the battery pack through a 100 kΩ resistor, with an 18 kΩ and a 100 nF from the wire to ground, both in the base (`docs/brightness.md`, "The battery"). Measured. Reaches the Teensy board as W13 from P23 on the switch board, into hole H4 |
| 24, 25, 26 | ENC 3 (MON 2): A, B, push |
| 27 | **no socket contact**: its strip is MON 2's plug ground |
| 28 | **the main screen's dimming wire** (optional, for a screen with a PWM input) |
| 29 | ENC 5 (VENUE): B (wired to its plug) |
| 30, 31, 32 | ENC 4 (SONG): A, B, push |
| 33 | footswitch 17 (FX E) |
| 34 | footswitch 16 |
| 35 | footswitch 15 |
| 36 | **the small screens' dimmer** (optional): through 100 Ω to the gate of the backlight transistor (`docs/brightness.md`) |
| 37 | ENC 5 (VENUE): push (wired to its plug) |
| **38 (A14)** | **the sense wire**: the screens' 3.3 V through a 10 kΩ resistor, with a second 10 kΩ from this pin to ground |
| 39 | footswitch 18 (PAGE) |
| 40 | footswitch 13 |
| 41 | footswitch 14 |

The MCP23017 (switch board): switch 1, 2, 3 on GPA4, GPA5, GPA6; switch 4, 5, 6 on GPA2, GPA1, GPA0;
switch 7, 8, 9 on GPB2, GPB1, GPB0; switch 10, 11, 12 on GPB4, GPB5, GPB6 (`pins::switchChipBits`).
GPA7 and GPB7 are never inputs (the chip's maker says a read can be corrupted while one changes);
GPA3 and GPB3 are left empty. The screens' CS (chip board): the first chip's QB, QC, QD are screens
1, 2, 3 and its QF, QG, QH screens 4, 5, 6; the second chip the same for 7 to 12; the third chip's
QB, QC, QD are screens 18, 13, 14 and QF, QG, QH screens 15, 16, 17; every QA and QE is empty
(`pins::screenChipBits`).

That is 37 pins with a job, pin 12 held, pins 7, 17 and 27 with no contact, and 1 spare: 21 (the battery wire took 23 on 25 Dec 2026).

Two things to watch for on the test board, both unproven:

- **The pad was moved away from the screens' clock** (17 Dec 2026, Tom's first bench test). On pin 14,
  next to pin 13, the pad counted a soft hit (strength 10 to 15) every 42 ms with nobody touching it:
  each hit redraws screen 1, and the redraw's clock made the next hit. It is now on pin 22, with spare
  pins on both sides; `BoardPins.h` refuses to build with the pad beside the clock. If 22 is ever
  disturbed too, the next choice is 16 (`padSecondChoice`): one number, one wire.
- **Odd ghost hits after the move** (Tom, 17 Dec 2026, build 496: one every few seconds at most,
  nobody touching the pad). Since program 3 a spike must stay over **Counts from** for three readings
  in a row (0.2 ms) to count; a one-reading crackle is told to the app as a knock instead. See
  `docs/kick-pad.md`, "Crackles that are not stomps".
- **A stomp on a footswitch shakes the board.** The pad's **Counts from** level has to sit above
  what a hard press on the nearest switch makes. If no level does both jobs, the controller can
  stop listening to the pad for a moment after a switch closes; it reads both now, so that is a
  small change in `firmware/shared/PadMessages.h`, but it waits for Tom's numbers from the real board.

**The screens' power.** One screen may run from the Teensy's 3.3V pin; with more than one the
backlights are too much for it: the screens take 3.3 V from a separate regulator (a Pololu D24V22F3 fed by a
phone charger), sharing only ground with the Teensy. The finished board needs its own 3.3 V rail
for the same reason (design doc, Power).

**Dimming the screens** (5 Dec 2026, `docs/brightness.md`). The app can ask the controller for a darker picture on
the small screens (no part needed), and through two optional wires for less backlight: pin 36 to a transistor on the
small screens' shared backlight feed, pin 28 to a main screen with a dimming input. The messages are CC 100, 101 and
102 (`firmware/shared/ScreenDimmer.h`). Both wires can be left off: nothing depends on them.

**Mains or bank** (5 Dec 2026, `docs/brightness.md`, "Saver by itself"). One more optional wire, to pin 20, lets the
controller tell the app whether the mains supply is on (CC 103, `firmware/shared/PowerSense.h`), so the Saver
brightness can come on by itself on a USB bank. Left off, the pin reads "off" and the app takes no notice.

**What the messages are.** `firmware/shared/BoardControls.h`, built into the controller and the
app: channel 1, switches CC 40 to 57 (127 down, 0 up), knob turns CC 60 to 65 (64 plus the
clicks), knob pushes CC 70 to 75. The switch and knob logic (debouncing, counting clicks) is in
that file too, so the app's self-test checks it against bouncing pretend contacts
(`src/BoardSelfTest.cpp`, part `board`). Only add numbers, never change one.

**What the app does with them** (`src/BoardInput.*`, `src/BoardKnobs.*`):

- Every board switch is a switch the songs know (`src/Pedal.h`, `pedalSwitchForBoardSwitch`; since
  2 Dec 2026 all 18): SW 1 to 6 are the RC-600's track switches 1 to 6, SW 10 its bank switch (7),
  SW 11 undo/redo (8), SW 12 all start/stop (9), SW 7 (bass) is CTL3 and SW 13 (FX A) is CTL4, so
  a song does the same from either pedal. SW 8 (tuner), SW 9 (tap), SW 14 to 17 (FX B to E) and SW 18 (PAGE) are
  the board's own. PAGE is a modifier (`PageModifier` in `src/Pedal.h`): held, FX D is previous song and FX E
  next song, and their effects never hear those presses; tapped alone it is page down, held alone page up (since
  3 Dec 2026 the page turner sends all four to Songbook Pro, `docs/page-turner.md`). With nothing else on them SW 8 turns the tuner on and off and SW 9 taps the
  tempo; any of them can take an effect (Effects > Switches) or a combo (Build > Links). The phone
  and tablet draw the three rows once the controller has been heard, or when **Board** is picked
  on a Switches page. Each of the 18 screens shows the switch under it (PAGE's says Page).
- **What the knobs do** (6 Dec 2026; the table is also what gets engraved under each knob, `docs/labels.md`, "On the lid"):

  | Knob | Turn | Push | Hold (1 second) |
  |---|---|---|---|
  | ENC 1 FOH | The FOH fader (the main mix and both fills together), 1 dB a click | The FOH mute: the main mix and the fills silent, break music too, monitors stay; push again to bring it back | none of its own: with ENC 6 for 2 seconds it is the lock |
  | ENC 2 MON 1 | Monitor 1 level (or In-ears 1, when Mon 1's Knob is set to IEM) | Mute monitor 1 (or In-ears 1) | **Mute inputs** for a set break (`docs/mixer.md`) |
  | ENC 3 MON 2 | Monitor 2 level (or In-ears 2, when Mon 2's Knob is set to IEM) | Mute monitor 2 (or In-ears 2) | Start a recording, hold again to stop it (`docs/recording.md`) |
  | ENC 4 SONG | Browse the song list: nothing loads (the songbook's open list once it holds songs, `docs/songbook.md`). With a harmony switch held: the harmony's key | Load the song shown | Set the loaded song's sounds afresh; the loops are not touched |
  | ENC 5 VENUE | Browse venues | Load the venue shown | Hand the knob to the break music and back |
  | ENC 6 ADJUST | Whatever is picked on the board's screen | Fine and coarse steps | none of its own: with ENC 1 it is the lock |

  The level knobs need the mixer on, stop at +10 dB and read off below -60 dB; a turn never unmutes. The song knob gives up
  browsing after five seconds, like the venue knob, and is the backup for Songbook Pro. Holding SONG is the first slot to
  give away if a better job turns up (Tom, 6 Dec 2026). ENC 1 and ENC 6 are kept without a hold of their own so that half
  of the lock's combination is never mistaken for something else. **The harmony's key** (Tom, 17 Dec 2026): hold a harmony switch (the
  harmony while held, or a harmony's own on/off) and turn SONG; each click is one key, round from B to C, and the switch screen shows
  "Key of ...". An on/off switch held for it is put back as it was when you let go, so changing key never switches the harmony off.
  Nothing changes on the engraving. (`EffectsRack::turnHeldHarmonyKey`.) A virtual soundcheck does not make the key turns again.
- The board's screen (the `?board` page) shows for a moment what ENC 1 to ENC 5 just did, in words
  ("ENC 1 (FOH): FOH -6 dB", "ENC 5 (PA/VENUE): Venue: ..."), and lights each footswitch while it is down,
  so every switch and knob can be checked against the screen.
- The report has a part **THE BOARD'S SWITCHES AND KNOBS** listing every switch and knob, what
  it does today, and which have not been seen yet.

## The board check (4 Dec 2026)

A guided test of the plywood test board, one part at a time, as you wire it. It is a screen of
the phone and tablet page: **Rig**, then **Board check**, near the bottom. Prop the tablet
beside the board in landscape. It needs this build of the app **and** the board program
(`GigRig-Controller-Board.hex`) from the same release on the Teensy; an older board program, or
the bench one, is told apart and you are asked to load the new one. On the rig computer `linux/teensy-load.sh` loads the matching one
("Loading a program from the rig computer", above).

**Nothing in it can hurt a gig.** With the page shut the app asks the controller nothing, sends
the small screens nothing and counts nothing. With the page open, the board's footswitches and
knobs go to the check alone: a press starts no loop and a turn moves nothing (the kick pad still
plays its kick, so you can hear it). Close the page, or walk off with the tablet, and within
three seconds the board plays again by itself.

### The six stages

Each is a button along the top with its score, and they can be done in any order and on
different days: what a stage found is kept (in `board-check.txt` in the app's settings folder)
and is marked "from an earlier sitting" next time. **Start again** clears one stage.

| Stage | What it checks | How it knows |
| --- | --- | --- |
| **Controller** | The board's program answers, and so does the footswitch chip (MCP23017) | The app asks the controller once a second; the controller answers with every contact, the chip and the pad's pin |
| **Power** | The screens' own 3.3 V: once before any screen is plugged in, once with every screen lit, and all the time through the sense wire | You measure with a multimeter and type the two readings in: 3.15 to 3.45 V passes. The sense wire's line fills itself in: a steady 3.0 to 3.6 V passes, and a drop of more than 0.15 V when the screens light is a Look |
| **Screens** | Each of the 18 small screens shows its own number | Every screen shows its number; the one asked about flashes green. You tap what you see: its own number, another number, lit with no picture, dark, or a broken picture |
| **Switches** | Each of the 18 footswitches, pressed and let go | The switch asked for flashes yellow on its own screen and on the page. It passes when its own press and let-go arrive |
| **Knobs** | Each of the 6 encoders: clockwise, anticlockwise, push | The page asks for each move in turn and counts the clicks |
| **Kick pad** | Quiet at rest, three stomps heard, and twenty footswitch presses that do not set it off | The controller reports how low and high the pad's pin has been each second, and every stomp with its height |

On the left is the board as it sits in front of you (back row at the top, PAGE at its far left).
Tap any tile to ask for that one out of turn. On the right is what to do now, what the rig saw,
**what to check** when it has not passed (with the pin, the chip output or the plug by name), and
a link to the step of the plywood test board page that built it.

### What each fail means

- **Controller, "No controller found"**: the USB lead, or the app was opened before the Teensy
  was plugged in (the app listens again by itself once; if that does not find it, close and open
  the app).
- **Switch chip does not answer**: SDA and SCL (Teensy pins 18 and 19) swapped is the usual slip;
  then VIN to the Teensy's 3.3V and GND (on the Adafruit 5346 board the address pins D0 to D2 are
  left unsoldered: it pulls them to ground itself). Until it answers, only SW 13 to SW 18 can be read.
- **A switch "arrived as SW n"**: you pressed the one asked for and another's number came in, so
  the two wires are swapped at the plug or the chip. The page names both places.
- **A switch "reads pressed all the time"**: its wire touches ground, or it is on the switch's
  other pair of lugs (the pair that is joined until you press).
- **A switch passes with "Look"**: its contact bounced for longer than most. It still works; it
  may be one to swap for a spare.
- **All three switches of one plug dead**: that plug's one ground wire (pin 4).
- **A knob "counts backwards"**: swap its A and B wires. The page gives the two pin numbers.
- **A knob sends nothing**: one of A or B is not reaching its pin, or the ground is missing (one
  dead wire gives no count at all, not half).
- **A screen dark**: its VCC, BL or ground. **Lit, no picture**: its CS wire, or a shared wire.
  **Another number**: its CS wire is on the wrong chip output. **Broken picture**: a loose clock
  or data wire, or the lead too long for the speed (one number in the controller's program: say
  so in the report).
- **Every screen on chip 2 or 3 wrong while chip 1's are right**: the wire that passes the data
  along the chain (pin 9 of one chip to pin 14 of the next).
- **Pad sits high at rest**: the diode to 3.3V is the wrong way round. **Pad jumps by itself**:
  the 1 M resistor is missing, or the screens' clock next door is getting in (the cure is the
  pad's second-choice pin, 22, and a new program), or the 10 nF capacitor on pin 22 is missing.
- **A footswitch sets the pad off**: raise the board pad's **Counts from** on the Kick pad tab
  to just above the height shown, then **Start again** on that stage.

### The sense wire (4 Dec 2026, Tom's go-ahead)

One wire and two resistors let the rig read the screens' 3.3 V itself, so the Power stage shows it
live and a sag when the screens light is caught without a multimeter in hand.

- **Wiring:** from the screens' 3.3 V strip through a 10 kΩ resistor to **Teensy pin 38** (pin 40 until 21 Dec 2026), and a
  second 10 kΩ resistor from pin 38 to ground. Both are in the resistor kit. **Never the strip
  straight to the pin**: the two resistors halve the voltage and keep the Teensy safe if the screens'
  supply is on while the Teensy is unplugged.
- **What it is good for:** a supply that is missing, far too high (5 V on the strip) or too low, and
  how far the voltage drops when the screens light. A drop is measured well, to about 0.01 V.
- **What it is not:** exact. The Teensy measures against its own 3.3 V and the two resistors are only
  nearly equal, so the figure can be about 0.15 V out either way (an estimate, not yet measured). The
  multimeter's two lines stay, and stay the exact ones.
- With no wire fitted the line waits at **To do** and nothing else is affected.
- The pin is only read while the Board check page is asking, and for three seconds after.

**Where the limits come from** (looked up 4 Dec 2026). The supply is a Pololu D24V22F3, which
[Pololu gives](https://www.pololu.com/product/2857) as 3.3 V within 4%: 3.17 to 3.43 V. A
[listing for this kind of 1.54 inch ST7789 screen](https://www.lcdwiki.com/1.54inch_IPS_Module)
gives its supply as 3.3 V and its backlight as about 45 mA, so 18 screens draw about 0.8 A of the
supply's 2.6 A. So the multimeter passes 3.15 to 3.45 V, and calls 3.0 to 3.15 V with every screen
lit a Look. Tom's own screens' listing has not been read: if it gives other figures, change
`voltsLow`, `voltsHigh` and `voltsSag` in `src/BoardCheck.h`.

### Testing loose footswitches before they are fitted

With only the Teensy and the board program (no chip, no screens): hold a loose footswitch's two
lugs across Teensy pin 33 and GND, open **Switches**, tap **SW 17**, and press. It passes on a
press and a let-go, and a switch whose contact bounces is marked **Look**. **Start again**
between switches. Pin 34 and **SW 18** do the same, so two can be tried at once.

### The report

**Copy report** on the page copies the check's own part; the app's **Copy report** has it too,
under **THE BOARD CHECK**. Every line is there with PASS, FAIL, LOOK or not done, and under each
fail what to check and the build step.

### For developers

- Thinking: `src/BoardCheck.*` (no screen, no MIDI device; checked by `src/BoardCheckSelfTest.cpp`,
  part `bringup`). Page: `remote/boardcheck.js`, live `bring`, orders `bring.*` (`docs/remote.md`).
  **The rig decides every state and word; the page only draws.**
- The controller's part is one question and one answer, in `firmware/shared/BoardControls.h`
  (CC 80 asks; CC 81 to 92 answer: the closed contacts, the chip, the pad's lowest and highest
  reading since the last answer, and the sense wire's reading; CC 90 is sent last). Only ever sent when asked. Only add numbers.
- While the page asks (`bring.on`, once a second, a three-second lease): `BoardInput` holds the
  board's switches and knobs (`heldForCheck`), and `SwitchScreens` is lent the check's tiles
  (`takeOver`, `giveBack`) whether or not its own sending is on; handed back with sending off,
  the output is shut again. **Off, the check opens, sends and holds nothing** (checks).
- Each line's `step` and `link` point at Tom's plywood test board page (`BoardCheck::guideUrl`,
  anchors `program`, `wiring`, `screen-plugs`, `tests`): if that page's steps are renumbered,
  change the words here.
- The ids in `board-check.txt` (`volts.*`, `seen.scr*`, `found.*`) are on Tom's disk: never
  rename them, only add.
- NOT YET RUN ON HARDWARE: every pass and fail above is proven against a pretend board only.

## What is proven and what is not

GitHub proves both programs compile, and the app's self-test proves the pad's thinking and the
test board's switch and knob logic (what
counts as a stomp, how strong, what is sent) against a pretend pin. It has **not** run on a real
Teensy, screen or piezo yet: the first bench test is that proof.
