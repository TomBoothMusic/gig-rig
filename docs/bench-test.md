# Bench tests: the small screens and the piezo kick pad

These tests happen on the bench, before the enclosure exists. They use the board's
controller (a Teensy 4.1) and a small test program for it, which lives in
`firmware/bench-test/` and is built by GitHub into one file, `GigRig-Controller-Test.hex`,
attached to every build on the Releases page.

Tom's step-by-step sheet with the wiring pictures is a page in the project (the "Gig Rig
bench tests" artifact). This file is the short version, kept with the code so the two stay in
step. **If a pin changes in `firmware/bench-test/src/main.cpp`, change it here and on that page.**

## Three rules that keep the Teensy alive

1. Unplug the USB lead before adding, moving or removing any wire.
2. Nothing connects to the pin marked Vin or 5V. Everything runs from the pin marked 3.3V.
3. The piezo never goes straight to a Teensy pin. It goes through the resistors and diodes below.

## Loading the test program (Windows)

1. Download Teensy Loader from pjrc.com/teensy/loader.html and run it.
2. Download `GigRig-Controller-Test.hex` from the newest build on the Releases page.
3. In Teensy Loader: **File**, **Open HEX File**, choose that file.
4. Plug the Teensy in and press its small white button once. Teensy Loader says **Reboot OK**.

The program stays on the Teensy, so after this it can be plugged into the laptop or the rig computer.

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

Add one screen at a time. With no computer talking to it (the app closed, or the Teensy on a USB
battery), the program turns through 15 sample pages, six seconds each, three tiles to a page:
loop tracks in every state, the stop switches, the effect switches in each of the three off
looks, all start/stop, undo, bank, and three sizes of words for judging what is readable in the
sun. These are the real footswitch pictures; `docs/switch-screens.md` says what each one means.

With the Teensy plugged into the computer, the app's **Switch screens** tab can take the three
screens over and show what three footswitches are doing live (tick **Send to the board's
screens**), or hold one sample page still (**The screens show**, **One sample page, held**).

## The piezo pad on the Teensy

Everything meets at one point, P (one free row of the breadboard):

| Part | One end | Other end |
|---|---|---|
| Piezo red wire | P | |
| Piezo black wire | GND | |
| 1 MΩ resistor | P | GND |
| Diode 1 (1N4148) | plain end at P | stripe end to 3.3V |
| Diode 2 (1N4148) | stripe end at P | plain end to GND |
| 10 kΩ resistor | P | pin 14 (A0) |

A stomp is sent to the computer as MIDI note 60 on channel 10 with a strength from 1 to 127,
which is what the SPD::ONE Kick sends, with the height of the spike beside it. The Teensy names
itself **Gig Rig Controller**, and the app (the build this program came with, or newer) knows it
by that name: on the **Device check** tab click **Scan again**, and the **Kick pad** tab's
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

**The pin in the finished board.** The pad needs one of the Teensy's analog pins (this program
uses pin 14, A0), and the design doc's pin budget has all 42 easy pins spoken for. That is to
be settled before the final wiring; the design doc has the suggestion (Hardware, "Teensy pin budget").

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
  Screen 1 is the first chip's QA. The screens run a little slower than on the bench (12 MHz).
- **18 footswitches** (the 18th, PAGE, added 2 Dec 2026; where it sits in the top row is Tom's call): 1 to 16 on an MCP23017 at address 0x20 on pins 18 (SDA) and 19 (SCL),
  switch 1 to 8 on GPA0 to GPA7, 9 to 16 on GPB0 to GPB7; switch 17 on pin 33, switch 18 (PAGE) on pin 34; its screen is the third 74HC595's QB. Each switch goes
  to ground. Read once a millisecond; a press is sent about 2 ms after the contact closes.
- **6 knobs** (ENC 1 to 6: MAIN, MON 1, MON 2, SONG, PA/VENUE, ADJUST): A, B and push on pins
  0-1-2, 3-4-5, 24-25-26, 27-28-29, 30-31-32, 36-37-38, the common legs to ground. Watched 5,000
  times a second by their own timer. If a knob counts the wrong way round, swap its A and B wires.
- **Its own check, with no app:** while the sample pages are showing, a footswitch press shows
  **SW n pressed** on that switch's own screen, and a knob shows **ENC n** with its running count
  on screen 1. So one walk along the board proves every switch, its screen and its wiring.
- The pad is as on the bench (pin 14).

**The screens' power.** With more than three screens the backlights are too much for the
Teensy's 3.3V pin: the screens take 3.3 V from a separate regulator (a Pololu D24V22F3 fed by a
phone charger), sharing only ground with the Teensy. The finished board needs its own 3.3 V rail
for the same reason (design doc, Power).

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
  on a Switches page. Each of the 17 screens shows the switch under it.
- **ENC 5** is the venue knob, exactly as its four stand-in buttons: turn browses, push loads,
  hold (1 second) hands it to the break music and back.
- **ENC 6** turns whatever is picked on the board's screen (the remote page opened with `?board`
  on the end, which on the test board is the tablet), and its push swaps fine and coarse steps.
- **ENC 1 and ENC 6 pushed together for 2 seconds** lock and unlock the rig (`docs/carry-lock.md`).
- ENC 1 to ENC 4 have no job yet: they are only reported.
- The board's screen (the `?board` page) shows for a moment what ENC 1 to ENC 5 just did, in words
  ("ENC 2 (MON 1): no job yet", "ENC 5 (PA/VENUE): Venue: ..."), and lights each footswitch while it is down,
  so every switch and knob can be checked against the screen.
- The report has a part **THE BOARD'S SWITCHES AND KNOBS** listing every switch and knob, what
  it does today, and which have not been seen yet.

## What is proven and what is not

GitHub proves both programs compile, and the app's self-test proves the pad's thinking and the
test board's switch and knob logic (what
counts as a stomp, how strong, what is sent) against a pretend pin. It has **not** run on a real
Teensy, screen or piezo yet: the first bench test is that proof.
