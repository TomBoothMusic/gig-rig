# The footswitch screens

Every footswitch on the finished board has its own small colour screen (1.54 inch, 240 x 240
dots). This page is the guide to what those screens show, how to try it today, and how the
parts fit together for whoever works on it next.

**Everything about the looks is undecided until Tom has seen them on real screens, indoors and
in the sun.** That is why every look is a choice in the app and none of it is fixed inside the
controller.

## What is built

1. **The pictures.** One "tile" per switch: a background colour for the state, words on a dark
   patch, lane pictures, a pedal picture. These are Tom's ideas of 28 Nov 2026, as drawn on the
   mock-up page in the project.
2. **The Switch screens tab in the app.** It shows the tile for every switch the app knows,
   live, drawn by the very same code the controller uses. It works today with no parts at all.
3. **The controller's program** (`GigRig-Controller-Test.hex`, the same one file as before). With
   no computer talking to it, it turns through sample pages by itself, which is the bench test
   and the sun test. When the app's box is ticked, each screen shows what its switch is doing.

## Trying it with no parts (today)

1. Open the app and click the **Switch screens** tab (the last tab).
2. Click the **Looper** tab, load a song, and click the on-screen switches (or press the RC-600).
3. Go back to **Switch screens**. Each switch's picture has followed: blue for an empty track,
   flashing red while it records, green playing, yellow overdubbing, steady red stopped.
4. Change **An effect switch that is off looks like** to compare the three off looks.
5. Change **The screens show** to **One sample page, held** and use **Next page** to see every
   look from the mock-up, three at a time.
6. **Copy report** has a "Switch screens" part that says in words what each switch's screen shows.

## Trying it on the bench (needs the Teensy and three screens)

The wiring is the same as the first bench test, so nothing moves: see `docs/bench-test.md` and
the "Gig Rig bench tests" page in the project.

1. Load the newest `GigRig-Controller-Test.hex` onto the Teensy (the steps are in `docs/bench-test.md`).
2. Power the Teensy. With the app closed, or from a USB battery, the three screens turn through
   15 sample pages, six seconds each. That is the sun test: take it outside on a battery.
3. Plug the Teensy into the computer, open the app, click **Device check**, then **Scan again**.
4. On the **Switch screens** tab tick **Send to the board's screens**. The status line should
   turn to **CONNECTED** and name the controller's program number and its three screens.
5. Press switches on the RC-600 (or click them on the Looper tab). The three real screens follow.
   **The three bench screens show** chooses which three switches they are.
6. Untick the box, or close the app: within six seconds the sample pages come back by themselves.

## What each kind of switch shows

| Switch | Its screen |
|---|---|
| Loop track | The track number, big, and up to three lane pictures (microphone = vocal, acoustic guitar, lightning bolt = electric, bass clef = bass, kick drum = stomp; more than three shows "+2"). Blue empty, flashing red recording, green playing, yellow overdubbing, steady red stopped. |
| Stop (and play/stop) | "Stop 3". Red while its track plays or records, blue while it is empty, dim when it is recorded but stopped (a play/stop switch then says "Play 3"). |
| Undo | White "Undo" when unused, red "Redo" after an undo, green "Undo" after a redo. Back to white when a new loop or overdub is recorded. |
| All start/stop | Green "All stop" while anything plays or records, red "All start" when everything is stopped, dim "All start" when nothing is recorded. |
| Bank | White "Bank 1", purple "Bank 2". |
| Clear | White when there is something to clear, dim when there is not. (Claude's guess; Tom has not said.) |
| An effect on and off | Purple when on. A picture of its gear and its name (Tom's own name from his `Gear names.txt`, two lines when it is long). Off follows the look chosen (below). |
| A hold effect (delay throw, harmony, wah, whammy) | A picture of its gear (the chain's own delay for a throw), its name, and the key for the harmony. Purple while the switch is held. |
| The harmony's own on/off switch | Its picture, its name and its key ("Key of G") on the second line, as on the hold switch (Tom, 17 Dec 2026: a glance tells him the key he is in). A two-line own name gives up its second line to the key. |
| Next and previous amp, next and previous drive | A picture of the amp, or of the chain's drive, its name, and the sound in now underneath. |
| Toe switch, pedal toe | A picture of an expression pedal and its name. |
| A/B, test take | A picture (an A/B box, a little two-reel recorder) and the words. |
| Tuner (SW 8) | A picture of a tuner with its purple strobe, purple when on, the off look when off. |
| Tap tempo (SW 9, or an effects switch) | A picture of a tap box with one big lamp, "Tap" and the tempo, blinking in time. |
| A whole chain on and off | Words only: the chain's name and On or Off (its border is the chain's colour). |
| A switch with no job in this song | Dim, with the switch's name. |

"Dim" is a dark grey background with paler words: readable but clearly less bright. It is done
with colour because the screens share one backlight.

**The three off looks** (Tom is choosing between them on the bench):

- **A border in the chain's colour, black inside.** Red vocal, yellow acoustic, blue electric,
  orange bass (purple stomp and green duo partner, Tom's choice of 28 Nov 2026). The border stays when the
  effect is on. The chain's colour comes from the chain's name on the Effects tab. **Kept with the gear pictures**
  (Tom, 18 Dec 2026: the same effect is on several chains, so the border says which one); a check holds the whole
  ring of the tile to the chain's colour, on and off, with the picture inside it.
- **A white outline, black inside.**
- **White all over.**

## The gear pictures (17 Dec 2026)

Tom asked for every switch job to have a drawing, and for the drawings to look like the gear faces of the
remote page's Effects screen, kept simple (his example: the 1176 is a black box, two knobs and the VU
between them). Every effect has one, and so do the tuner, tap, test take, A/B and the expression pedal.
A picture of every one, off and on: `tools/tile_sheet.cpp` with `gear` (its top says how), and Tom's copy
with his names in the project files, `switch-screens/gear-pictures-2026-12-17.png`.

- **How big it draws** (Tom, 17 Dec 2026: on the bench screen they looked small): a picture is drawn at least at its own
  size and then grows into whatever room the words leave, as wide as the tile allows (a stomp box under a short name is
  about 159 dots of the tile's 240, a rack fills the width). Under a picture a name too wide for one line goes a size down
  (28 dots) instead of onto two lines, so a long name no longer halves the picture. The name and the key still win over
  the picture when room runs out; the picture shrinks first, down to 45% of its own size. The growing is in the drawing,
  so it shows on a controller only once its program is built with it (PR 216); the smaller names need nothing loaded.
- **What a picture is:** a short list of shapes (boxes with round corners, circles, lines) in dots, made by
  `tools/make_gear_art.py` into `firmware/shared/GearArt.h`. Change the script and run it again; never edit
  the header. No words, names or logos in a picture: Tom's names go under it, from his own file.
- **How it travels:** as a pedal item, kind `firstGearKind` (16) plus the picture's place in the list. The
  message is the one the controller already reads. **Only ever add pictures at the end of the list.**
- **The app sends them to the controller** (Tom, 17 Dec 2026: so a new effect's picture never needs the controller's
  program loaded again). A controller program from after build 511 answers "are you there?" with two more figures:
  that it keeps sent pictures, and how many it holds; from build 519 (a program from 518 or later answers with them) also **which** it
  holds and how many pieces it threw away. The first time after the controller is plugged in the app sends its whole set, about
  260 messages, two every 50 ms (about seven seconds), starting the controller's store afresh; after that, whenever an answer
  says pictures are missing (a piece lost on the lead, or the controller lost power), it sends **only the missing ones**, round
  after round (`SwitchScreens::sendPictures`, message `commandPicture`, the store `SentPictures` in `firmware/shared/SwitchTile.*`).
  Why: on the first bench try (17 Dec 2026, build 518) the Teensy kept only 24 of 45 pictures sent at once. The controller now
  also waits until no picture has come for 0.3 s before it draws the screens again, so drawing never keeps the lead waiting, and
  a picture sent again goes back into its own room in the store. Each picture goes in pieces of up to
  eight shapes, with every number exact, so a sent picture is drawn dot for dot as the app draws it (a check). A sent
  picture is drawn in place of the controller's own copy of the same number, and a number it has no copy of is drawn
  from what was sent. The store has room for 3,072 shapes in every controller program that keeps sent pictures, and is lost at power-off.
  **The whole set must fit in it with a tenth to spare** (a check in part `screens`; 59 pictures took 1,584 on 28 Dec 2026, so
  there is room for about 25 more pictures of today's size). Until 28 Dec 2026 the check asked for half the room, a margin
  with no use: a picture sent again goes back into its own room, so the set never needs more than its own size. A new
  picture needs no controller program loaded while the set fits; growing the store would need one load, so it stays.
  If eight rounds in a row get no picture across while the controller holds none (three until 27 Dec 2026), the app stops sending and the report says so (unplug and plug in again).
  Once the controller holds even one picture the lead and its store are proven, and the app goes on for forty rounds in a row with none across before it stops (28 Dec 2026: the pictures grew, the biggest goes in about thirteen pieces and on a lead losing one piece in eight gets across whole only one round in six, so eight rounds stopped the app one picture short about one time in five). Those rounds send only the pictures still missing.
  A check plays a lead that loses one piece in eight: every picture still gets across.
  The report's Switch screens part has a **Gear pictures:** line.
- **A controller program from before that** (build 511 and older) keeps its own built-in pictures and is sent none:
  load the newest program once with `linux/teensy-load.sh` and every picture after that comes from the app.
  An older program still draws its plain stomp box for a picture it does not know, in the effect's colours, which
  the app still sends for that reason.
- **A shape is drawn only when the effect is on, only when off, or always**: that is how a lamp lights and a
  meter's window glows.
- The plain stand-ins (stomp, rocker, rack, amp, slider box, kinds 0 to 4) stay, for older programs and the
  sample pages.
- **A new effect gets a picture** in `make_gear_art.py`, or the self-test fails ("every effect has a picture of its gear").

## What is not built yet (on purpose)

- **The board's 18 switches and 18 screens: built 2 Dec 2026** (count checked 7 Dec 2026). The app knows all 18 (`src/Pedal.h`): the RC-600's
  nine and CTL3 and CTL4, the board's own SW 8 (tuner), SW 9 (tap) and FX B to E, and SW 18, PAGE. PAGE has a screen like the rest: it says
  **Page** with "tap dn hold up" under it, and turns yellow while the switch is held (FX D and E then show the songs they would load). A controller
  that says it has more than three screens (the board program) gets screen N above board switch N;
  the bench's three screens still show the switches picked on the tab. SW 8 shows **Tuner**
  (purple when on) and SW 9 **Tap** with the tempo, unless the song's effects take them.
- **Secondary jobs** (hold and double-press) are not shown, by Tom's choice: he plays those from memory. Since 6 Dec 2026 a hold on an effect switch opens that effect's page on the board's screen (`docs/remote.md`).
- **Pictures for the looper switches**: they stay words and colours, the RC-600's way (Tom, 28 Nov 2026).
- **The bass switch** as a job of its own: SW 7 is CTL3, which songs give the bass (an effects row).

## For whoever works on this next

**Where things live**

| What | Where |
|---|---|
| The tile, its drawing, the sample pages, the messages | `firmware/shared/SwitchTile.h` and `.cpp`: plain C++14, no Arduino and no JUCE, compiled into both programs |
| The letters and lane pictures as numbers | `firmware/shared/TileArt.h`, made by `tools/make_tile_art.py` (never edit it by hand) |
| The controller's side | `firmware/bench-test/src/Screens.cpp` |
| The app's side: tiles from the rig's state, sending | `src/SwitchScreens.*` |
| The tab | `src/SwitchScreensPanel.*` |
| The checks | `src/SwitchScreensSelfTest.cpp` (`GIGRIG_SELFTEST_ONLY=screens`) |
| The choices, remembered | `switch-screens.txt` in the app's settings folder |

**The rule that makes looks easy to change:** the controller knows nothing about loopers or
effects. The app sends each screen a finished description (background, flash, border, and up to
four items: words, lane pictures or a pedal drawing) and the controller draws it. A new colour
rule or wording is a change to `SwitchScreens.cpp` only, with no new hex file. A new *kind of
drawing* is a change to `SwitchTile.cpp`, which needs a new hex file too.

**The messages** are MIDI system exclusive over the Teensy's USB lead, so the app needs nothing
but the MIDI it already has: `F0 7D 47 52 01 <command> ... <check> F7`. Command 1 is a tile for
one screen, 2 says what to show (the rig, the sample pages, or one sample page), 3 is "are you
there", 4 is the controller's answer. The check byte means a damaged message is thrown away.
**The numbers of commands, item kinds, sizes, pictures and pedal kinds are never renumbered,
only added to**, because the app and the controller are updated separately. An item of a kind
the controller does not know is skipped and the rest of the tile is still drawn.

**Never put at risk:** sending is off by default, and off opens no MIDI output and sends
nothing (a check). Everything runs on the message thread, twenty times a second; nothing here
is on the audio thread and the looper was not changed. A tile goes out when it changes, and one
screen in turn is sent again four times a second so a controller that was unplugged catches up.

**The pin budget (decided, built, untried on hardware).** Eighteen screens each need their own
"this is for you" wire (CS), and eighteen Teensy pins is too many. In the board program
(`selectByChips` in `Screens.cpp`) three 74HC595 chips in a chain make the 18 CS wires and listen
to the screens' own clock and data wires, so all the screens cost five Teensy pins in total (clock
13, data 11, DC 9, reset 8, latch 10). The bench program uses one pin per screen (10, 7, 6) as
before. Every pin of the controller, and which are spare, is in `docs/bench-test.md`, "The
controller's pin map".

**Speed.** A tile is drawn in memory, then sent eight rows at a time, one slice per pass of the
controller's loop, so the kick pad is never kept waiting more than about 2 ms. A whole screen
takes about 60 ms at the bench speed (16 MHz). A song change repaints all 18 in about a second
at that speed; the finished board's short wires should allow a faster clock.

**Looking at tiles without a Teensy or the app:** `tools/tile_sheet.cpp` (the two lines to build
and run it are at its top) draws every sample page into one picture with the shared code.

**What is proven and what is not.** The app's self-test proves the drawing, the messages and
the rules above, with the same code the controller compiles. GitHub proves the controller's
program compiles. **Nothing here has run on a real Teensy or screen yet.**

## Brightness (5 Dec 2026)

The screens can be dimmed for night gigs, together, from the Rig screen's **Brightness** card or the chip in the top
bar: `docs/brightness.md`. The levels travel as three control changes down the same lead as the tiles
(`SwitchScreens::setDimLevels`, `firmware/shared/ScreenDimmer.h`), only while **Send** is on. The controller either
darkens the dots it sends, or switches the screens' shared backlight through a transistor on its pin 36. The Switch
screens tab's own pictures are not darkened: they show what is sent, not how bright it is.
