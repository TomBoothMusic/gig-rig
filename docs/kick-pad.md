# The kick pad test

Built 26 Nov 2026. This is a **test**, not a finished feature. It answers one question: can a
pad built into the board take over from the Roland SPD::ONE Kick's own sounds?

Tom uses the SPD::ONE Kick as his stomp because it follows his foot: a light tap is quiet, a
full stomp is loud. He wants the pad built into the board, with the sound made inside the rig,
so there is no bank to check before a gig and no button to wear out. That only works if the
pad tells the computer **how hard** each hit was. This test shows whether it does.

## What it does

- The **Kick pad** tab listens for the SPD::ONE Kick over its USB socket. Each hit arrives as a
  message with a strength from 1 (the lightest touch) to 127 (the hardest stomp).
- The app plays its own kick for each hit: quieter for a soft hit, and with less click as
  well, the way a beater that lands gently makes less of a click.
- Every hit is counted. The report says the softest and hardest strength seen, how many
  different strengths there were, whether any stomp was counted twice, and how long each hit
  waited before its kick started.

## Trying it (about 10 minutes)

1. Start the app and get audio running on the first tab, as for any other test.
2. Give the SPD::ONE Kick its **power adaptor or batteries**, and switch it on. It will not run
   from the USB cable alone.
3. Plug a **micro-USB cable** from the SPD::ONE Kick into the computer. It must be a cable that
   carries data. A cable that only charges will show nothing.
4. Click the **Device check** tab, then **Scan again**.
5. Click the **Kick pad** tab. The box at the top should say **PAD FOUND**. If it says
   **NO PAD**, try another cable first.
6. Stomp about twenty times, from the lightest touch you can manage up to a full stomp. Watch
   the bars: a light touch should be a short bar, a full stomp a tall one.
7. Try what you would do at a gig: a steady four on the floor, some ghost taps, a fast double.
8. Click **Copy kick pad results** and paste them to Claude. Say how it felt next to the
   SPD::ONE's own sound: does a light tap come out light, and does the kick land with your foot
   or behind it?

If the box says NO PAD but the pad shows on the Device check tab under another name, click
**Learn pad** and hit the pad once.

Worth trying while you are there: turn the SPD::ONE's **SENS** and **THRES** knobs and see
whether the strengths change, and press its **INST VARIATION** button and see whether the pad
still sends the same thing.

## The settings

| Setting | What it does |
| --- | --- |
| Kick pad on | Off, hits are still counted and shown, but no kick is played. |
| Level | How loud the hardest hit is. |
| Touch | How much quieter a soft hit is than a hard one. 1 is even steps. Higher makes soft hits softer still. |
| Click | How much beater click the kick has. A soft hit always has less than a hard one. |
| Pitch | Built-in kick only: the note the drum settles on. 55 Hz sits under the bass guitar. |
| Length | Built-in kick only: how long the drum rings, from 0.03 to 0.20 seconds. Shorter is tighter. |
| Width | Built-in kick only: how broad the drum's note is, 0 to 1. 0 is one pure note (every build before 17 Dec 2026). More adds a ring of noise tuned to the same note, so the peak on the RTA is broader with its top in the same place. Starts at 0.20, where Tom settled on build 503 (0.30 sounded a bit hollow). The slider goes 0 to 0.50 in steps of 0.01; a saved setting above that still works. |
| Sound | The built-in kick, or a recording of your own (below). |
| Plays on | Where the kick goes. **Socket 10** (how it starts): the kick joins that socket as a stomp box plugged in there would, so the mixer's Stomp channel plays it, with its EQ and compressor, and the looper can record it. A pair of returns: straight out, never looped. |

The settings are remembered between runs (`kick-pad.txt` in the app's data folder).

A fresh install starts on the sound Tom locked in on 27 Nov 2026 (build 103, on his studio
monitors): Level 0.80, Touch 1.10, Click 0.86, Pitch 49 Hz, Length 0.155 s. He rated it about
95% as good as his favourite SPD::ONE sound, and expects to adjust it on a big PA.

## The built-in kick

It is made by the app from scratch, not taken from anyone's recording, to Tom's description of
the kick he uses: a real-drum kind of kick, strongest around 55 Hz so it stays under the bass
guitar, very little in the middle, and a click on top so it still tells on speakers with no
bass. A harder hit is louder, has more click, a brighter click, and a slightly deeper thump.

It was reworked on the night of 26 Nov 2026, after Tom played the first one from the SPD::ONE
and found the click "like a wooden block" and the body "like an 808":

- **The beater** is now a soft slap, a few thousandths of a second of hiss with no note of its
  own. The first one rang at one pitch, which is what a wooden block does.
- **The drum** now makes more than one note, as a real drum head does: two higher notes sound
  with the hit and die away quickly, and the main note starts a little sharp and settles as
  the stretched head relaxes. The first moment of the hit is louder than the ring after it.
- **Length** runs from 0.03 to 0.20 seconds (it was 0.05 to 0.40, and only the bottom third
  was any use).

It is still built from how drums are known to behave, not copied from a recording. If it is
not yet right, the best next step is a recording of the kick sound Tom likes (soft, medium and
hard hits), so the built-in kick can be matched to it by measurement.

## One stomp counted twice

A stomp sometimes reaches the app as two hits a few thousandths of a second apart (9 times in
Tom's first 370). When two hits from the pad arrive less than 30 ms apart, the app plays only
the stronger one. Both are still counted, and the report says how many were not played.

## A soft hit never cuts a stomp short

With **Counts from** turned down (Tom's bench, 17 December 2026), the pad also caught the plate
ringing and the foot lifting off, a few hits of strength 10 to 30 a fifth of a second after each
stomp. Each one cut the stomp off and played a little kick in its place, so the stomp no longer
sounded like a stomp. Two things now stop that:

- **A soft hit leaves a hard kick ringing.** A kick still sounding fades out under a new hit only
  if the new hit is at least half as strong. Otherwise the two sound together.
- **The ring guard.** A hit that comes less than 200 ms after a played stomp and is under a
  third of its strength is counted and not played. The report says how many, and marks each one
  **ring** in the list of last hits.

## Crackles that are not stomps (ghost hits)

A stomp keeps the pad's pin up for thousandths of a second. A crackle on the wire lasts one
reading. Since program 3 of the controller (17 December 2026), a spike has to stay at or over
**Counts from** for three readings in a row (0.2 ms) to count. A shorter one is told to the app as
a knock, so the report's **Tallest knock that did not count** shows how tall the crackles are.
A controller with an older program still works, and the report says to load the newer one.

**A pad pin that stays up** (17 December 2026, for a board wired a bit at a time): an unplugged
lead, a broken wire or a short can hold the pin over **Counts from** for good. Before, that gave a
kick every 40 ms. Now the controller gives one kick at most: after that a new hit only counts once
the pin has come back under the line, and a pin over the line for 0.4 s is taken for unwired and
nothing counts until it has rested under the line for a whole second. The Board check's Kick pad
line already says when the pad sits high. A real stomp is over in a few thousandths of a second, so
it never meets this guard (checks in part `kick`: a held pin, and stomps 120 ms apart all counted).

## Using your own kick recording

Click **Open kick sounds folder** (`Documents/GigRig/Kick sounds`) and put a WAV of **one hard
kick** in it. Within two seconds it appears in the **Sound** box. The app plays it quieter for
softer hits and takes some of its click away, the same as the built-in kick. Recordings stay on
your computer. They are never part of the app's code, which may be public.

## The piezo pad test

A second test of the same idea (27 Nov 2026): a home-built pad in place of the SPD::ONE. It is
a plate with a rubber top and a **piezo disc** glued underneath. A knock makes the disc give out
a short spike of electricity, taller for a harder knock. For this test the disc is plugged into
a spare socket on the mixer with a guitar lead, and the app turns each spike into a hit with a
strength from 1 to 127. In the finished board the disc would be wired to the controller inside
the board, so it would not take up a socket.

**Building the test pad**

1. Glue the piezo disc flat to the middle of the underside of the plate (about 10 by 8 cm).
2. Stick the rubber on top of the plate.
3. Solder the disc's two wires to a 6.5 mm mono socket: one wire to the tip, the other to the
   sleeve. Either way round works.
4. Sit the plate on four small blocks of firm foam, on the floor.

**Running the test**

1. Plug a guitar lead from the pad into a **spare socket** on the mixer: one that nothing else
   uses and that has no mixer channel on it in the app. Turn that socket's gain right down on
   the mixer and its 48 V off.
2. In the **Kick pad** tab, set **Piezo pad** to that socket.
3. Stomp on the pad. The kick should play, and each hit shows in **The last hits** with
   `(piezo ...)` beside it, which is how tall its spike was.
4. If nothing plays, bring the socket's gain up on the mixer a little at a time until soft
   taps start to count.
5. Stomp from the softest tap to the hardest stomp, a fast double, and a steady run.
6. Tap the floor right beside the pad, as hard as a footswitch press. It should **not** play.
7. Click **Copy kick pad results** and paste them into the thread, with how it feels beside
   the SPD::ONE. Click **Start again** between pads so the two sets of results stay apart.

| Setting | What it does |
| --- | --- |
| Piezo pad | The socket the piezo is plugged into, or Off. |
| Counts from | How tall a spike must be to count as a hit. Raise it if a knock beside the pad plays the kick. Lower it if soft taps are missed. |
| Hardest at | A spike this tall is the hardest hit. Set it near the tallest spike your hardest stomp makes. The results list it. |

The app watches each spike for 2 ms to find its top before the kick starts, then looks away
for 40 ms while the plate rings, so one stomp is one hit. The results say how tall the
smallest and tallest counted spikes were, and how tall the tallest ignored one was. Those
three numbers are what the two sliders should be set from.

## The board's own pad (the piezo on the controller)

Built 28 Nov 2026, before the parts arrived. This is how the finished board has it: the same
piezo disc, wired to the board's controller (the Teensy) and not to a mixer socket. The
controller measures each spike and sends the app a hit with a strength over its USB lead,
exactly as the SPD::ONE Kick does. So a hit from the board's pad takes the same road through
the app as the SPD::ONE's: the same kick, the same mixer channel, into loops, and noted in a
recording so a virtual soundcheck makes it again.

**It needs no setting up in the app.** The controller names itself **Gig Rig Controller**, and
the app knows it by that name, as it knows the SPD::ONE by its name. There is no **Learn pad**
step. The SPD::ONE and the board's pad can be plugged in together and both play.

**Running the test** (wiring: `docs/bench-test.md` and the bench test page, Test D)

1. Load the newest `GigRig-Controller-Test.hex` onto the Teensy (bench test page, "Get the
   Teensy ready"). An older one still plays, but cannot be set from the app.
2. Plug the Teensy into the computer. Within about two seconds the app finds it by itself (since
   the build from PR 205: it looks at the MIDI devices once a second and listens again when the list
   changes and settles, so a Teensy loaded with a new program needs no restart and no click). On an
   older build, click **Scan again** on the **Device check** tab.
3. On the **Kick pad** tab, the row that starts **Board's pad** should now say
   **Controller connected** at its right-hand end. Leave **Piezo pad** on **Off**.
4. Stomp on the pad. The kick plays, and each hit shows in **The last hits** with
   `(board ...)` beside it: how tall its spike was, out of 4095.
5. Stomp from the softest tap to the hardest stomp, a fast double, and a steady run.
6. Tap the bench right beside the pad, as hard as a footswitch press. It should **not** play.
7. Click **Copy kick pad results** and paste them into the thread.

| Setting | What it does |
| --- | --- |
| Board's pad (tick box) | Off: the controller's hits are counted and shown, but no kick plays. |
| Counts from | How tall a spike must be to count as a hit, out of 4095. Raise it if a knock beside the pad plays the kick. Lower it if soft taps are missed. |
| Hardest at | A spike this tall is the hardest hit. Set it near the tallest spike your hardest stomp makes. The results list it. |

The two levels are sent to the controller the moment a slider moves, and the controller keeps
them in its own memory, so they are still there after the power has been off and on any
computer it is plugged into. The results say what the app asked for and what the controller
says it holds; a line in capitals appears if the two differ.

The controller watches each spike for 2 ms to find its top, sends the hit, then ignores the
pad for 40 ms while the plate rings, the same as the app does for a piezo on a socket. It also
tells the app about knocks that were too small to count (never more than four a second), which
is where **Tallest knock that did not count** in the results comes from.

**Not proven yet:** all of this has only run inside the app's self-test, against a pretend pin.
The first stomp on a real pad is the proof.

## What this test leaves out, on purpose

- (Changed 27 Nov 2026, once Tom was happy with the sound.) The kick now joins a socket, so it
  goes through the mixer and into loops. See "Through the mixer and into loops" below.
- Only one pad, one sound.
- Nothing here changes the looper, the effects or the songs. With no pad plugged in and no hit
  button pressed, the app plays exactly what it played before.

## Through the mixer and into loops

Tom, 27 Nov 2026: the sound is good, fold it in.

1. On the **Kick pad** tab, **Plays on** is **Socket 10: through its mixer channel, and into
   loops**. That is how it starts.
2. On the **Mixer** tab, with **Mixer on**, the **Stomp** channel (socket 10) now carries the
   kick. Its EQ and compressor shape it, its fader sets its level.
3. On the **Looper** tab the **Stomp** input socket follows the kick pad by itself (socket 10)
   while the pad is on, so loops record the kick with nothing to set. Only a Stomp socket chosen
   by hand, different from the acoustic's, is left alone; the Looper's report then says so in a
   line starting **NOTE**.
4. Every track in Tom's songs that hears the acoustic also hears the stomp (his rule). With the
   two on different sockets a loop keeps them apart, a lane each, and each comes back on its own
   mixer channel.

With the mixer off, the kick plays on returns 5 and 6 as before, and the looper still hears it
on its socket.

**An interface with fewer sockets than the kick's (4 Dec 2026).** The kick's socket does not
have to be a real one. On an interface with eight inputs, socket 10 is a socket inside the rig:
nothing can be plugged into it, the kick is the only thing on it, and the Stomp channel and the
looper find the kick there as on the CQ12T. So the board's own pad uses none of the interface's
inputs, and all eight are free for leads. (Before this, on such an interface the kick went
straight to the returns, past the mixer and the looper.) This holds while the kick pad is
switched on; the sockets between the interface's last and the kick's are empty.

## The Stomp page (21 Dec 2026)

Tom's ask: the stomp's sound on the page (tablet or board screen), on the **Effects** screen beside Order, Drive and
Amp, so he no longer goes back to the laptop's Kick pad tab; a few sounds to pick from; presets; a sound per song. It
is drawn like one drum module in a rack: knobs, a Level fader and a **TAP** pad (one tap plays a medium-hard kick).
**Not heard by Tom until he says so.**

- **Sound**: **Classic** (the kick locked in on 27 Nov 2026, every build before), **Tight** (short, knocky, more
  beater, for a busy mix) and **Deep** (long and round, a soft beater). Picking one moves Pitch, Length, Click and
  Width to where that sound starts. Any WAV in the Kick sounds folder shows as **Rec: name** and plays instead.
- **DRUM**: Pitch, Length, Click, Width, Touch (as on the Kick pad tab).
- **EQ**, tuned for a kick: **Low** a shelf under 90 Hz (the thump), **Mid** a bell with its own **Freq** from 150
  to 800 Hz (the cardboard; a cut usually helps), **High** a shelf over 4 kHz (the beater). 12 dB each way.
- **DYN**: **Punch**, a compressor that holds the hit down and brings the body's ring up under it (a fatter, more
  even thump). 0 is off.
- **OUT**: **Level**.

**Where it works:** inside the kick itself (`src/StompShaper.h`, called by `KickPad::process`), before the mixer and
the looper, so the mixer off and a festival direct out hear it too, and loops record it. **Classic with the EQ flat
and Punch 0 is the kick as it always was, sample for sample** (a check).

**Presets** are text files in `Documents/GigRig/Stomp presets` (keys `sound`, `recording`, and one per knob: `level`,
`touch`, `click`, `pitch`, `length`, `width`, `low`, `mid`, `midhz`, `high`, `punch`; a knob left out starts where it
starts). **Save as** names one; **Save** writes over the one in use. The page shows **(changed)** after a knob moves.

**A song's stomp:** `stomp = preset name` in the song's file (**Use for this song**), or in Default sounds (**Use
for every song**). A song with neither leaves the stomp as it is. **Song: none** takes the song's line out. Gig mode
refuses Save and the song buttons; the knobs still turn.

Settings: `kick-pad.txt` gained `voice` (a sound's name), `eqLow`, `eqMid`, `eqMidHz`, `eqHigh`, `punch`,
`stompPreset`, `stompEdited` (on Tom's disk: never rename). A file without them is Classic and unshaped. The report's
Kick pad part has a **Stomp page:** line. The Kick pad tab's Sound box lists the three sounds too; its EQ and Punch are
on the page only.

## For a future Claude

- The engine makes the kick's sound before the effects and adds it to its socket's feed after
  them (`AudioEngine::processBlock`, `kickSock`), ahead of `Mixer::stripChannels` and the looper.
  When the kick's socket is past the interface's last input (`inside`), the engine counts the
  sockets up to it (`numSockets`) and hands the mixer and the looper empty (null) sockets between;
  both already treat a null socket as silence. A check in `KickPadSelfTest.cpp` runs an eight-input device.
  A hit reaches the looper a few milliseconds earlier than the same stomp would as audio through
  the interface (no input delay); at a 64-sample buffer that is under 5 ms and is left alone.

- The board's pad: what the controller and the app say to each other is one file,
  `firmware/shared/PadMessages.h`, built into both programs. It also holds the controller's own
  thinking (`PadWatcher`, `PadLevels`), so the app's self-test runs the very lines the Teensy
  runs. Change the pad's behaviour there, not in `firmware/bench-test/src/main.cpp`. A
  controller with an older program is still out there on Tom's bench: add new controller
  numbers, never give an old one a new meaning. The app opens a MIDI output only for the
  controller (`KickPadPanel::midiOpened`, after each Scan again, and when `DeviceCheckPanel`'s once-a-second look sees the MIDI inputs change and settle: `MidiMonitor::shouldOpenAgain`), and only to send the two levels.
  `kick-pad.txt` gained `boardPad`, `boardFrom`, `boardFull` (on Tom's disk: never rename).
- Logic: `src/KickPad.*` (no screen). Screen: `src/KickPadPanel.*`. Checks: `src/KickPadSelfTest.cpp`.
- The Stomp page (21 Dec 2026): the sounds are `voicings` in `src/KickPad.cpp` (Classic must stay the old constants;
  only add at the end), the EQ and Punch `src/StompShaper.h`, the settings file, presets and a song's choice
  `src/StompSound.*` (no screen; the Kick pad tab and the page's `stomp.*` orders both go through it), the page
  `remote/stomp.js`. Checks: the end of `src/KickPadSelfTest.cpp` and `src/RemoteSelfTest.cpp`.
- **A song load must never cut off a kick that is still sounding** (22 Dec 2026): `StompSound::chooseRecording` leaves the
  recording already playing alone when it is unchanged on the disk (every song with a `stomp =` line, or a Default sounds
  one, comes through it), and a new recording stops only the kicks playing the old one; a built-in kick rings on (checks).
- MIDI reaches it from `MainComponent` (the same place the pedal gets it). Hits cross to the
  audio thread through a small queue and start on the first sample of the next block.
- Design doc: Effects, "Built-in kick pad" (undecided). The plan is this test first, then one
  piezo disc into a spare mixer socket, then a choice between the SPD::ONE inside the box and a
  bare sensor read by the board's controller.
- Not checked from Roland's documents: that the pad sends strength at all, which note it
  sends, and whether the note changes with the sound chosen on the pad. The report answers all three.
