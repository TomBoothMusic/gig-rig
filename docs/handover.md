# Hand-over guide: picking this project up cold

Written 9 Dec 2026, brought up to date on 19 Dec 2026 (build 611, the day Tom's heavy-use subscription ended)
again on 24 Dec 2026 (build 658, the three-board test board half wired) and on 28 Dec 2026 (**build 824**, the week
of studio gear copies, stereo from the chains, the test board wired). It is for any later Claude chat, on any model and
plan, or Claude Code on the rig computer itself. **Bulk mode** (Tom,
20 Dec 2026, until the rig plays gigs): no separate test builds; work is merged into the app and put on the W1, and
he tests it all in bulk on the run sheet. **Claude merges any pull request whose checks all pass** (Tom, 22 and 23
Dec 2026, bulk mode only), confirms the release and tells him the build number.
**In a hurry? Read "Start here" under "Open work" near the end, then sections 6b and 7.**

This page is short on purpose. It does not repeat what is already written down. It says where
things are, then spends its words on the parts of this code where a small change can do quiet
damage, with the trap, the check to run, and the safe way to work for each.

## Read these first, in this order

1. **`CLAUDE.md`** (repository root): the rules, and one section per part of the rig. Loaded
   into every chat by itself. Its **bold sentences are promises the self-test holds**.
2. **Project memory** (`MEMORY.md` and the files it points to): Tom's decisions, what is bought,
   what is tested, latest known build. Treat it as notes, and check anything that may have moved.
3. **The design doc** (decisions only, each marked decided or undecided):
   https://claude.ai/artifact/6iL6GW7YadMpLJSnDamRLa
4. **The test run sheet** (every test Tom owes, in order; his ticks and notes come back from it):
   https://claude.ai/artifact/8fpy8o5mopnHswWW1tZuiK
5. **The guide for the part you are about to touch**, in `docs/` (table below).

## What the rig is, in five lines

One box to replace Tom's pedalboard, Boss RC-600 looper and CQ12T mixer. A C++20 / JUCE 9 app
(`GigRig`) runs on a Linux mini PC (an Acemagic W1) with an audio interface (a Focusrite Scarlett
18i16; the CQ12T it was first tested on is retired). Its screens are one web page (`remote/`) served by the app: the board's
own screen, a tablet and a phone all show it. A Teensy 4.1 reads 18 footswitches, 6 knobs and a
kick pad, and drives 18 small screens. Tom's present board stays in use until the rig is proven.

## Where things are

| Where | What |
| --- | --- |
| `src/AudioEngine.*` | The audio thread's entry (`processBlock`, a thin guard round `processInner`) |
| `src/Looper.*`, `src/Mixer.*`, `src/EffectsRack.*` | The three engines the audio thread runs |
| `src/effects/<id>/` | One effect per folder, plain C++ with no JUCE; `Registry.cpp` lists them |
| `src/effects/EffectChecks.cpp` | The standard checks every effect gets by itself |
| `src/*SelfTest.cpp` | The checks for each part (`GigRig --self-test <file>`) |
| `src/RemoteApi.*`, `remote/` | The rig as JSON, and the page that draws it |
| `src/*Panel.*` | The laptop window's tabs (set-up and testing only) |
| `firmware/shared/` | Code built into **both** the app and the controller |
| `firmware/bench-test/`, `firmware/page-turner/` | The Teensy's and the page turner's programs |
| `linux/` | Every script that touches the rig computer |
| `tools/` | Makers of generated files (never edit their output by hand) |
| `docs/` | One guide per part: `effects`, `mixer`, `songs`, `recording`, `remote`, `linux-setup`, `spare-drive`, `crash-recovery`, `backup`, `health-warning`, `bench-test`, `switch-screens`, `labels` and more |

## The loop for any change

1. Branch, change, **add a check for new logic** (timing to the sample), add a line to the app's
   report if Tom will need to send a result back.
2. Build and run the part's checks in the cloud container (`CLAUDE.md`, "Building";
   `GIGRIG_SELFTEST_ONLY=<part>` for speed).
3. Open a pull request. **CI green is the only proof**: Windows and Linux builds, the whole
   self-test, the Linux install script, the spare drive script, the two firmware builds.
4. In bulk mode Claude merges once every check is green (Tom's rule), **one pull request at a time, and only after the
   release of the merge before it has published** (section 7). The run on `main` publishes `build-<n>`.
5. **Confirm the release really published before telling Tom** (see "Releases" below).
6. Put his test steps on the run sheet **and** click-by-click in the reply. Update the guide in
   `docs/`, `CLAUDE.md`, the design doc and project memory in the same sitting.

## Where to slow down

These are the places where a change that looks fine, builds, and even sounds fine on a test tone
can still be wrong. If a small tweak lands in one of them, read the section first.

### 1. The audio thread

Everything reached from `AudioEngine::processBlock` runs 1,500 times a second at Tom's standard 96 kHz / 64
and must always finish in time (on the W1 a usual block takes a little under half its time).

- **Never there:** memory allocation (a `std::vector` growing, a `juce::String` or `std::string`
  being built, `std::function` capturing), locks that can wait, files, logging, MIDI output,
  anything that asks the system for something. Other threads hand it work through queues or
  whole buffers swapped in one step (`Looper::applyRestore`, `MixRecorder`, `BreakMusic`).
- **The trap:** a harmless-looking helper. Returning a string, `push_back`, a `std::map` insert,
  or a debug line all allocate. A lock taken "just for a moment" waits behind a screen redraw.
  None of this fails in the self-test; it shows as a rare click on a gig.
- **The pattern to copy:** the message thread prepares, the audio thread only swaps or reads a
  number. Meters and counters are plain numbers written by the audio thread and read by a timer.
- **The check for all of that is the sound thread's watch** (18 Dec 2026, `src/RtWatch.h`). A build made with
  `-DGIGRIG_RT_WATCH=ON` (Linux, `RelWithDebInfo`; add it to the "Building" lines in `CLAUDE.md`) catches every piece of memory
  asked for and every lock taken while the sound thread is at work, in the whole self-test, and fails the self-test's last
  check with the list (`rt-watch.txt`, or the file `GIGRIG_RT_WATCH_FILE` names: one paragraph per place, the functions it
  was reached through). CI runs it on every pull request as the job **Sound thread watch**; it never holds up a release.
  Every door into the sound thread's work puts a `rtwatch::Scope` on the stack (the engine, mixer, looper, effects rack,
  every chain and effect, the kick pad, break music, tuner, soundcheck, recorder): **a new part of the sound thread's work
  that is called from somewhere else does the same.** In an ordinary build it is nothing at all.
  Its first run found two faults that had been there for weeks, both mended that day: **every block of every recording took
  a lock and woke a thread** (JUCE's own threaded file writer does that at each write; `src/QueuedWriter.h` now stands in its
  place, the same queue without the wake), and **the Bass9 copy asked for memory whenever one of its settings moved**
  (`bilinear3` in `BassMachine.cpp` built its sums in `std::vector`s; the same sums are now on the stack).
- **Other threads can hurt it too: never start another program the ordinary way.** On Linux `fork`
  write-protects all of the app's memory, and the sound thread waited 32 ms once when a folder button
  was pressed (10 Dec 2026). Use `launch::open` and `launch::run` (`src/Launch.h`); CI's
  `tools/check_no_fork.sh` fails the build otherwise (`docs/health-warning.md`, "A folder button made
  one late block").
- **A reset can run on the sound thread** (`Chain::resetEach`, when a chain comes back from off or BASS lets a guitar
  go). The standard checks time every effect's reset and fail it over 30% of a block: never clear megabytes in
  `onReset` (`delayproc` keeps a "written" count instead; 28 Dec 2026). Time reset as well as `process` for anything
  with a tail.
- **An effect that is off still runs, unheard, by design** (`Chain::runBuilt`: no thump when it comes on, the same load on
  or off). So the load follows what SITS in each place: putting a dearer effect in a place every channel has (the saturator
  in Warmth's place, the steel plate as the in-ear reverb) raises the load with nothing switched on. Measure on the W1 when
  you change a default.
- **Stereo rides beside the mono sound** (28 Dec 2026, `docs/mixer.md`, "Stereo from a chain"): a stereo effect hands on a
  side signal (`Effect::side`), each block says what it does with it (`Effect::SideRule`), the mixer adds it only to outputs
  that play left and right, and every looper lane has a hidden side lane (`maxLoopLanes + l`). **The traps:** new code that
  touches a lane's memory in `Looper.cpp` must take its side lane too; an effect that `rides` with side twins must copy
  EVERY member it remembers in `copyStateTo`; a compressor never listens to the side. A mono output, the chain's own sound
  and every loop must stay the samples they were (checks).
- **"Must change no sample" promises.** Many features promise that off is exactly as before
  (mixer off, recording, the tuner with the mixer off, soundcheck not playing, the live picture,
  Gain, fader banks). Each has a check comparing two rigs sample for sample. If your change
  touches the path, run that part's checks; if you add an optional feature to the path, **add the
  same kind of check** (two rigs, one with the feature off, outputs equal).
- **Check to run:** `GIGRIG_SELFTEST_ONLY=mixer` (and the part you touched), then the whole
  self-test once before the pull request. On Windows, big objects in a check live on the heap
  (a stack overflow there reads as exit code -1073741571).

### 1b. The looper's random feet

`src/LooperFeetSelfTest.cpp` (part `feet`, 17 Dec 2026) plays thousands of random presses, holds, double-presses,
clears and song changes on the looper, in the Song box's own songs, on three rigs with audio blocks of 32, 64 and
256 samples. It holds three things: every sample is a number, the three rigs play the same samples, and nothing
jumps from one sample to the next (a click). **Run it after any change to `src/Looper.cpp`**; a failure names the
round, and `GIGRIG_FEET_ROUND=<n>` plays that round again and prints the looper's log.

Its first run found three faults that no written check had, all mended that day:

- **Undo and redo of an overdub cut the overdub off (or in) in the middle of a wave**: a click each time. The
  overdub layer now has a level of its own (`Track::dubGain`) that glides over 5 ms.
- **A loop thrown away while it played stopped dead** (Clear, Undo on a first loop, a song loaded over playing
  loops): a click. `Looper::fadeAway` now works out the loop's next 5 ms, fading to nothing, into a small buffer
  that `render` plays out. The track itself is still empty at once.
- **An overdub on a loop shorter than the wait for a double-press** (under about half a second) came in mid-wave,
  at a sample that depended on the block size. `beginOverdub` now writes what is owed at once (`writeDub`) and the
  layer glides in. No real song has a loop that short; it mattered because the same press must sound the same at
  every block size.

The same day every check was run through a build with the compiler's memory and undefined-behaviour detectors on
(`-fsanitize=address,undefined` added to `CMAKE_CXX_FLAGS`, `CMAKE_C_FLAGS` and `CMAKE_EXE_LINKER_FLAGS`, build type
`RelWithDebInfo`): no fault of that kind anywhere. Only the time budgets fail in such a build, which is expected.
Worth doing again after a big change; it needs no hardware and about an hour.

### 1c. Random hands, set lists and stomps

Three more checks of the same kind (17 Dec 2026, the second round of that bug hunt). Each works from a fixed seed,
names the round and step of a failure, and plays one round again with its log when asked.

| Part | File | What it does | Run it after a change to | One round again |
|---|---|---|---|---|
| `hands` | `src/MixerRandomSelfTest.cpp` | A random whole mixer, then random hands on it between saves and loads of acts, venues and monitor set-ups; odd rounds on the rig's own sockets. Holds the recall promises (an act load changes nothing of the room, a venue load nothing of the mix, no level louder), that the mixer's memory reads back word for word, that no two mixes share a socket, and that a fresh rig started from the memory sounds like the worked-on one. | `src/Mixer.cpp`, anything saved in an act, venue or monitors set-up | `GIGRIG_HANDS_ROUND=<n>` |
| `setlist` | `src/SongRandomSelfTest.cpp` | Random presets and songs, loaded in a random order with knob turns, "keep for this song" and rescans between. Holds that a song loads the same sounds whatever was loaded before it (against a fresh rig that loads it first). | `src/SongBook.cpp` | `GIGRIG_SETLIST_ROUND=<n>` |
| `stomps` | the same file | A chain switched off and on by a foot switch while a note sounds (no click, no old repeats), then random presses, releases and song loads on the effect switches. Holds that with every foot up nothing is left held. | `src/EffectsRack.cpp` | `GIGRIG_STOMPS_ROUND=<n>` |

`GIGRIG_HANDS_ROUNDS`, `GIGRIG_SETLIST_ROUNDS` and `GIGRIG_STOMPS_ROUNDS` set how many rounds; CI runs a few, a long run before a
gig-critical change is cheap.

What they found, all mended that day:

- **Two mixes on one output socket after a load** (the rig's own sockets only, so never on the CQ). A monitor or fill that was
  never given a socket by hand takes its usual one, and the usual one depends on where an older build had put things, which a
  venue file does not carry. `Mixer::settledRigSocket` now settles it whenever sockets are asked for: the main mix first, then
  an output Tom put on a socket, then an older build's hand-placed one, then a wedge's usual socket; the loser is on no socket
  until Tom gives it one. Nothing saved is changed by it.
- **A chain switched off or on by a foot switch clicked, and switched on again it replayed the delay repeats it held when it
  was switched off.** `EffectsRack::process` now glides a chain out and in over 10 ms (`onGain`) and clears its effects before
  the first block after it was off. A chain that is simply on does no extra work and is sample for sample as before.
- **A held switch stayed held when the song changed under the foot** (delay throw left catching, harmony left singing, the
  pedal a switch stands in for left at the toe): the release looked at the switch's rows as they were by then. A press now
  remembers the hold jobs it started (`startHold`) and the release ends exactly those (`endHolds`), whatever the rows say.
- **A harmony switch could work the chord bass**, which also has a setting called `hold`. `holdHarmony` now only takes an
  effect of type `harmony`.

Found clean: act, venue and monitor recall, the mixer's memory across a restart, and how a song picks its sounds.
**Answered by Tom the next day (18 Dec 2026):** a chain switched off is silent to its return, the looper and the mixer
(it used to let its instrument through without effects). `docs/effects.md`.

### 1d. Three threads at once, and random crashes

The third round of that hunt (18 Dec 2026). Every check before it plays the rig from one thread, in turns. On a gig the
sound thread, the screens' orders and Tom's feet happen at the same moment.

| Part | File | What it does | Run it after a change to | More of it |
|---|---|---|---|---|
| `race` | `src/RaceSelfTest.cpp` | A sound thread playing blocks without a pause, a thread of random feet, and random orders from every screen (mixer, effects, songs, looper, recording, tuner, BASS switch, direct outs, a song left waiting for the loops), twice: the test interface's wiring and the rig's own sockets. Holds that nothing crashes or hangs, that no output ever carries "not a number", and that every kind of order it sends is really taken. Its first check is the recording's file queue with two threads for real. | anything two threads share: `src/RemoteApi.cpp`, how the mixer, rack or looper are told things | `GIGRIG_RACE_ORDERS=<n>` (500 as CI runs it); `GIGRIG_RACE_LOG=1` prints every order the rig refused and why |
| `recover` (its last check) | `src/RecoverySelfTest.cpp` | Random feet on the looper in five songs' layouts with the loops kept as the app keeps them, the rig left to stand, then the plug pulled. Holds that a finished loop comes back exactly (every sample, its overdub, what undo hid), an empty track comes back empty, and a loop still being recorded comes back whole as it was before, or not at all. | `src/Recovery.cpp`, the end of `src/Looper.cpp` | `GIGRIG_CRASH_ROUNDS=<n>`, `GIGRIG_CRASH_ROUND=<n>` for one round with its steps |

**The `race` part earns its keep in two special builds**, neither of which CI can afford on every push for long runs:

- the sound thread's watch (above): the same check then also proves the sound thread asked for no memory and took no lock
  while screens and feet were at work (CI's **Sound thread watch** job runs it at its usual length);
- the compiler's thread detector: add `-fsanitize=thread -fno-omit-frame-pointer` to `CMAKE_CXX_FLAGS`, `-fsanitize=thread`
  to `CMAKE_C_FLAGS` and `CMAKE_EXE_LINKER_FLAGS`, build type `RelWithDebInfo`, then
  `GIGRIG_SELFTEST_ONLY=race GIGRIG_RACE_ORDERS=6000` (about eight minutes). Every report it prints is two threads touching
  one thing with nothing between them.

What the round found, all mended that day:

- the two sound thread faults listed under "The audio thread" above (the recording's lock, the Bass9 copy's memory);
- **if the Scarlett's start-up reopen ever failed** (the interface closed a moment ago and refusing the very next open), the
  tab's watch opened it again a second later **at the driver's own buffer (512 on Linux, about 9 ms later than 64) and
  remembered that for every start after**, because the engine's own figures are 0 with nothing open. The reopen now tries
  three times, and a lost interface is opened again at what it last really ran at (`ReconnectWatch::settingToOpenAt`,
  `AudioEngine::lastGoodBuffer`). It never happened on the W1; nothing but the code said it could.
- one harmless clash the thread detector named (`Chain::setModel` looked at a pointer that is the sound thread's).

Found clean: 10,000 random orders and 100,000 presses against 290,000 blocks under the thread detector (no other clash),
2,500 random crashes with 8,655 loops compared sample for sample, and the whole self-test under the memory detector
again with the new code of builds 550 to 587 in it.

### 2. Effects that follow pitch: the Bass9 copy, the chord bass, the harmony

Files: `src/effects/bass9/BassMachine.*` (the voice of both `bass9` and `chordbass`),
`src/effects/chordbass/`, `src/effects/harmony/`. Guide: `docs/effects.md`, "The bass, reworked"
and "The chord bass".

- **The trap:** test tones lie. The first Bass9 copy passed every tone check and ticked on Tom's
  guitar. A real string has a pick attack, a decaying and slightly sharp pitch, and harmonics
  louder than the note itself.
- **The rule:** every change is checked on the made-up played guitar in
  `src/effects/bass9/PlayedGuitar.h` (single notes and strums), and then **heard by Tom on a real
  guitar before it is called done**. The first chord bass passed every made-up strum and failed on Tom's
  guitar, whose low note is 10 to 20 dB weaker than the notes over it (10 Dec 2026).
- **The noise snare (`noisesnare`) is the same kind of trap** though it follows no pitch: it tells a muted hit from a strum,
  and its muted hits are made up. Its checks hold it to Tom's real strumming (nothing added); judge a change on those and
  on a take of his real muted hits once there is one.
- **`chordbass` is `LowestNote` in front of an untouched `BassMachine`** (since 10 Dec 2026). `LowestNote`
  finds the chord's lowest note and lifts it out; its checks play 24 seconds of Tom's own strumming
  (`chordbass/RealTake.h`) and, since 18 Dec 2026, his own arpeggio (`chordbass/RealArpeggio.h`). Judge any change
  to it on those checks, not on the made-up guitar alone. Its two newest settings are the way back: **Stay off and
  Clean at 0 is the build before them** (`docs/effects.md`, "Third round").
- **Safe way to work:** do not rework the tracking. Tune with the live sliders and a preset
  first ("no rebuild for tweaks"). If code must change, ask Tom for a **test take** (the Effects
  tab records one; `docs/effects.md`, "The test take"), run the old and new code over it in the
  container, and send him the two files to compare by ear before merging.
- **Budget:** these are the dearest effects (the Bass9 copy's CPU budget is 20% of a block, not
  5%). A change that adds work per sample is felt on the W1.

### 2b. Copies of real gear (the faces, the names, the circuits)

Since 27 Dec 2026 most new effects copy one well-known unit each: the compressors, the console and program EQs, the
plate, the classic reverb, the rack chorus, the delays. Guides: `docs/effects.md` (one section each), `docs/labels.md`,
"Copies of real gear".

- **Find the original's manual first** and use its own control names and ranges (Tom, 27 Dec 2026), so the manual works
  as our guide. Our own extras (Width, SC HPF, Mix, Key, Auto Make Up) sit on a plain strip of knobs under the face.
- **Check a face against a real photo of the unit at least once** before showing Tom (his rule, 28 Dec 2026; he said yes
  to fetching photos). Looks have needed more rounds than sound.
- **No maker's name, model number, logo or the words that match one in the repository**, not even in a seed or a match
  pattern (the dynamic delay's seeds were a model number once). Tom's screens get the real names from his own
  `Gear names.txt` on the W1.
- **The mixer's slots take studio gear only** (a registry line ending "Reverb", "Delay" or "Mod"); stomp boxes go in the
  chains only (Tom's rule).
- **The two equalisers are circuits solved part by part** (`src/effects/circuit/Circuit.h`), and their checks hold the
  sound to the true analog answer: change a component value and the checks say at once. Pre-warp a resonant pair with
  `warpCoil` and `warpCap`, never one factor.
- **Anything an off switch promises is "the build before, sample for sample"** (Manual on the channel compressor, Auto
  Make Up off, Swell 0, Even 0, Early off, Width 0): keep those checks when you add a setting.
- Steps for a new effect, its face, its footswitch picture: `docs/effects.md` and section "Adding an effect" below.

### 3. The EQ's sums live in three places

`src/effects/mixer/EqCurveMath.h` (the one C++ copy, used by the laptop's curve and by the
check), `remote/eq-curve.js` (the page's copy in JavaScript), and the real filter `MixEq` in
`src/effects/mixer/MixerBlocks.cpp`. `src/EqCurveView.*` draws from the first.

- **The trap:** changing one. The curve on the screen then no longer shows what is heard, and
  nothing crashes.
- **The check:** "the curve the screen draws" in `src/effects/mixer/MixerBlockChecks.cpp` holds
  the real EQ to the C++ sums. **Nothing checks the JavaScript copy against them**: after any
  change, compare a few points by hand (a bell at 1 kHz, +6 dB, Q 1; the HPF at 100 Hz) between
  the page and the laptop's Mixer tab.
- **Also remember:** the EQ has six bells; bells 5 and 6 (`b5*`, `b6*`) were added after every
  older setting. New settings go at the end, always.

### 4. Names and numbers that are saved on Tom's disk

Effect ids, setting ids, song-file words, mixer section names and keys, memory-file keys, folder
names, MIDI controller numbers in `firmware/shared/`, message command numbers.

- **The rule: never rename, never renumber, only add at the end.** A rename reads Tom's songs and
  acts as if the setting were missing, silently. This also covers names that now look wrong
  (`[output fill 3]` is In-ears 1; `prefader=` is still written but not read). Leave them.
- **Labels may change, ids may not.** If Tom asks for a new name on screen, change the label and
  add it to `docs/labels.md`.
- **An effect is never taken off the list.** One that is replaced gets the registry word "Kept" (still loads, not
  offered in the mixer) or `retired` (off the Add list too); a mixer slot saved with a removed effect opens as its
  replacement with the settings carried over (`classicFromRoom`, `classicFromHall`, `steelPlateFromSimple` in
  `src/Mixer.cpp`), and a file read with no line for a new switch keeps the old sound (`conform`: a `mixcomp` with no
  `auto` line is Manual). Guitar chains still load the old effect sounding as it did, so never delete its folder.
- **A new key is written only when set**, so files from before it stay as they were and older
  builds can still read newer files. Keep that habit: it is what makes going back a build safe.

### 5. Code shared with the controller, and its pins

`firmware/shared/` is compiled into the app and into the Teensy's program, and Tom updates the
two separately. A Teensy with an older program is on his bench.

- **Logic goes in the shared files** (`PadMessages.h`, `BoardControls.h`, `PageMessages.h`,
  `SwitchTile.*`, `ScreenDimmer.h`), never in the firmware's `main.cpp`: the app's self-test is
  the only test that code gets, since CI can only prove the firmware compiles.
- **Looks and rules change in the app only**, so a change of mind never needs a new hex file.
- **Pins:** every pin is in `firmware/shared/BoardPins.h`, and `static_assert` lines stop the
  build on a clash or on a pin that cannot do its job. The table in `docs/bench-test.md` ("The
  controller's pin map") and Tom's test board page must match it. **Once Tom has soldered, a pin
  moves only with his say-so.**
- **The test board is three Perma-Proto boards** (Tom, 21 Dec 2026): the **Teensy board**, the **chip board** (the
  three 74HC595s that choose a screen) and the **switch board** (the MCP23017, the level shifter, the kick pad's and the
  sense wire's parts), joined by wires W1 to W11. Every lead plugs in by a numbered plug, **P1 to P23** (P1 to P6 the
  knobs, P7 the screens' signal, P8 to P13 the screens' CS, P14 5V IN, P15 SCREENS 3.3V, P16 KICK, P17 to P22 the
  switch groups, P23 the battery and power sense wires); the numbers are in `BoardPins.h` beside the pins. The drawings, hole by hole, are made by
  `test-board/build-steps/proto_boards.py`, `boards_in_place.py` and `harness.py` in the **project files** (not the
  repository); `harness.py` checks every pin against `BoardPins.h` and stops if one differs. **Tom looks at the boards
  from underneath** (back at the top, the left wall on the right): draw them that way for him. Where the soldering
  stands is in project memory (`test-board-plugs`); by 28 Dec 2026 all three boards were wired and all six knobs
  plugged in, as Tom wired them: **SONG on P4, ADJUST on P5, VENUE on P6** (VENUE and ADJUST swapped from the first plan,
  PR 322: the Teensy needs that build's program). Not powered up yet. **The pins are soldered now: none moves without his
  say-so.** A group-to-plug swap needs no soldering (`switchChipBits`, `screenChipBits`).
- **The board program on pretend parts** (`firmware/sim/run.sh`, CI's controller job, 22 Dec 2026): it runs the real
  `Screens.cpp` and `Board.cpp` against three pretend 74HC595s, 18 pretend screens and an MCP23017. It found two faults
  before any power-up: a screen let go while the chips still clocked its bytes (now only through `letGo()`, a NOP
  first) and screens powered after the Teensy staying asleep (the sense wire wakes them). A change to the board
  program gets a case there. **The fault finder** (same day): for 20 s after a start every screen shows its number and
  plug ("P10 pin 2"), "no MCP" if the switch chip does not answer, a press shows its switch and plug; serial orders on
  the W1's `/dev/ttyACM0` (`numbers`, `wake`, `status`, `speed N`, `drive N`); `docs/bench-test.md`. **First power-up
  order for Tom:** the charger into the USB-C breakout first (the screens' 3.3 V, check P15 reads 3.15 to 3.45 V), then
  the Teensy's USB. Load the program from the W1 with `linux/teensy-load.sh` (a build from 647 on).
- **Nothing here has run on Tom's hardware until he says so.** Say "builds and passes its
  checks", never "works".

### 6. The rig computer: realtime tuning, updating, going back

Guide: `docs/linux-setup.md` (Part E for updating, the last section lists everything the script
changes). Health check that changes nothing: `linux/rig-check.sh`.

- **Three layers of going back, smallest first:**
  1. `linux/rollback.sh` (the **Gig Rig: go back a build** icon): the app only, one step,
     nothing downloaded or deleted. Builds live in `~/gigrig/builds/`.
  2. The app's backup and restore (`docs/backup.md`): songs, presets, mixer set-ups, settings.
  3. The spare drive (`docs/spare-drive.md`): the whole system as it was at the last **Mark as
     good**. Not set up or proven on the W1 yet.
- **`update.sh` never uses `sudo`; `install.sh` does.** A change to system settings (kernel
  options, CPU speed, services) reaches the rig only when Tom runs `install.sh` again. Say so in
  his steps.
- **Every system change goes through `linux/install.sh`**, safe to run twice (CI runs it twice).
  Never fix the rig by hand in a terminal: the next fresh install would not have the fix.
- **Never on the rig while Tom might be playing:** package updates, kernel options, restarting
  the app. Ask first. Updates happen between gigs, never on the day of one, followed by the
  glitch check.
- **Reading a load problem:** the report's dropout watch says whether slow blocks were the app's
  own work or the system holding the thread (`docs/health-warning.md`, "The rig computer's first
  night"). **Read those lines before forming a theory.** "Held up by the system" points at the
  BIOS, the kernel, memory or the desktop; "own work" points at an effect that works in bursts.
- **The spare drive script's five rules** are at the top of `linux/spare-drive.sh`. Do not
  weaken them for convenience; a mistake there wipes a drive.

### 6b. Working on the W1 from a chat

The W1 sits on Tom's bench with the Scarlett, switched on, with a Claude link that starts by itself
(`linux/claude-remote.sh`, `docs/linux-setup.md` Part F). A chat in the project reaches it as a session on the
W1; the code is in `~/gig-rig-code` there. This is how every build since 10 Dec 2026 was checked without Tom.

- **An update or an app restart needs Tom's own yes, in the thread, naming the build.** The W1 session's safety
  check refused a yes that another chat passed along as a quote (19 and 28 Dec 2026; it let one through once, so do not
  count on it). Post a decision card that names the build ("Update the W1 to build 824?") straight away and wait for
  his tap. Never while he may be playing or on a gig day.
- **`update.sh` pulls the checkout**, so `~/gig-rig-code` can sit past the build that is installed: read the report or
  `~/gigrig/current` for what runs. After an update, add any new effect's line to `Gear names.txt` (keep a copy first)
  and check that nothing was written to Tom's own files.
- **Start a W1 session on a named model** (`model: opus` unless Tom said Fable for that thread): on 19 Dec 2026
  sessions started without a model ran on Fable and paused at once on its limit, even after Tom switched the model on
  his phone. The W1's Terminal window ("Claude remote connection") takes no typing; red "Session failed" lines there
  are sessions that stopped.
- **The routine that has worked every time:** `linux/update.sh` (fetches, self-tests, switches; it starts the app
  in a scope of its own with `systemd-run --user --scope`, which keeps the real-time rights and an ordinary
  close). Then check: exactly one GigRig process, `linux/rig-check.sh` says 0 FAIL 0 WARN, the report shows the
  Scarlett open at 96 kHz / 64, the sound thread at FIFO 70. Only when something in `linux/` changed since the
  build the W1 was on: `linux/install.sh` too (it uses `sudo`; `docs/health-warning.md`, "Sudo for the day").
- **The way back** is `linux/rollback.sh`: one step, to the build before. Say in the thread which build that is.
- **Never read the build number by running `GigRig --version` on the W1**: it starts a second app. Read the
  report or where `~/gigrig/current` points.
- **Ears-free tests** go through `POST /api/cmd` on the rig's own page address (every order the page can send,
  `docs/remote.md`) and the report. Useful roads: a channel's record point set to "after effects" and a short
  recording to measure a chain; `exp.move` for the pedal; pedal `{"sw":9}` for BASS; `audio.tests`,
  `audio.latency`, `audio.glitch`; a virtual soundcheck of Tom's own take as a full load. Put the evidence in
  `~/claude-checks/b<build>/` on the W1, as before.
- **Put everything back** as it was: nothing saved, test recordings deleted, the venue's last-time copy as it
  stood, 96 kHz / 64. Say so in the reply.
- **A day of testing spoils the health history** (deliberate crashes, restarts, load tests). Mark it with the
  order `health.testDay` so the Trend line leaves it out. 17, 18 and 19 Dec 2026 are marked.
- **Never start a headless browser on the W1 during a slow-block count**: drawing the page pushed the sound
  thread's load to about 100%.
- **The Scarlett is missing after a full power-off of the W1 on the bench** (its USB port stays powered, so the
  unit never announces itself again): pull and replug its USB lead. A warm restart never loses it. Not a gig
  risk: in the finished rig both lose power together (Tom, 18 Dec 2026). `docs/linux-setup.md`, Part G.
- **The board screen's plug watcher runs from the checkout**, `~/gig-rig-code/linux/board-screen.sh`, not from a
  build: after a change to that script, `git pull` there and restart the watcher (`board-screen.sh --on-start`), as on
  23 Dec 2026. The Newhaven is HDMI-A-0, its touch is the USB device "NHD Newhaven Display"; a monitor beside it on
  USB-C becomes the desktop and the page goes back on the Newhaven by itself (build 656). The page opens in Chromium
  (snap), which ignores `--kiosk`, so the script asks the desktop for full screen itself.
- What a session on the W1 may never do without asking is in `CLAUDE.md` ("If you are running on the rig
  itself"). Tom gave a free hand on the W1 short of damaging it (17 Dec 2026); the BIOS is still his.

### 7. Releases

- **A merge is not a build.** Two merges minutes apart cancel the earlier `main` run, and a
  timing check can pass on the pull request and fail on `main` (shared runners are slow at
  times). After every merge, read the latest release
  (`gh api repos/tomboothmusic/gig-rig/releases/latest --jq .tag_name`) and tell Tom the build
  number you saw.
- A failed `main` run that was only a slow runner may be re-run **once**. If a timing check fails
  twice, fix the check so it compares like with like; never loosen a budget just to go green, and
  never skip or disable a check.
- The firmware jobs can never hold up an app release, by design.
- **One merge at a time, and the next only after the release before it has published** (28 Dec 2026): a `main` run
  now takes 41 to 44 minutes, and a merge while one runs cancels it, so that build never appears. When several threads
  wait to merge, the project's coordinator sets the order; tell the next thread when yours has published.
- In bulk mode Claude merges a green pull request itself (Tom, 22 and 23 Dec 2026). Once the rig gigs, his rule of a
  separate test build and a one-step way back returns.

### 8. The remote page

- A new order goes in **four places**: `RemoteApi::command`, `remote/demo.js`, the table in
  `docs/remote.md`, `src/RemoteSelfTest.cpp`. The self-test says when the demo data needs
  topping up (`tools/remote_demo.py top-up`).
- The state must never hold a path from the disk, a maker's name or a model number: the
  repository and the demo may be public.
- Any new way to control the rig asks `RigLock` first.
- To see a change, open `remote/index.html` with its demo in the pre-installed browser and take
  a screenshot at 1024 x 640 (the board) and at a phone's size. The demo is never evidence about
  sound or timing.
- **Run the robot after any change to `remote/*.js`** (28 Dec 2026): `tools/page_crawl.js` opens every screen of the
  demo, presses every button on it and every button of any window that opens, and lists every error and any press that
  freezes the page (its top lines say how to run it; about four minutes a screen size). It is not in CI yet.
- **A drawing must never start a request whose answer draws again, unless the answer is new.** `GR.render` runs the live
  tick, and a screen's live tick may ask the rig for something (the Book screen asks for the chart when the live line names
  another song). The Book screen went round and round that way for as long as the live line was a moment behind the rig,
  a request and a whole drawing each time; in the demo, which answers at once, the page froze for good (found by the
  robot, 28 Dec 2026). `loadChart` in `remote/book.js` now draws only when the chart it got is not the one it had.

## Adding an effect without risking a gig

`docs/effects.md` has the steps. The short form: one folder, one line in `Registry.cpp`, one in
`CMakeLists.txt`, a face in `remote/gear.js`; the standard checks then run on it by themselves.
It reaches Tom as a **new numbered build**; the rig computer stays on its pinned build until he
runs the update between gigs, and `linux/rollback.sh` goes back in one step. Prefer a Neural Amp
Modeler capture or a preset over new code when one fits.

## How Tom works

- **Plain language, full sentences, no programmer's words.** He is a fitter and machinist and a
  full-time musician, not a programmer, and he knows live sound well.
- **Click-by-click test steps in the reply itself**, and on the run sheet. He pastes the app's
  report back (**Copy report**).
- **When he is away, do not wait.** Make the best assumption, mark it as one, list questions at
  the end.
- **Design doc:** concise, each choice marked decided or undecided, answered questions removed.
- **Buying:** cheap small parts are fine; anything in the hundreds waits until the step before it
  has tested well, and he has asked for a pause on new purchases. Cheap parts that can fail get at
  least two spares. **Bought items get a real strikethrough** on every shopping list.
- **Short labels on screen** (`docs/labels.md`); warnings and "are you sure" questions stay in
  full sentences.
- Fewer, bigger pull requests; batch the testing.

## The RC-600 is hidden (14 Dec 2026)

Tom's decision: the new rig will never be gigged with the RC-600, so it is **hidden, not deleted**.
Nothing about it shows unless an RC-600 is plugged in: the Scan report and Device check tab have
no "RC-600: not found" line (`Verdict::hidden`), the health list and start-up check say only
"No board heard", the laptop tab is **Pedal** and its RC-600 tiles appear only while one is
connected (`PedalPanel::rcShown`), and the page's Switches screen draws the board with no RC-600 /
Board chips (`GR.rc600Here` in `remote/core.js`) and the Rig card has no RC-600 row. The RC-600's
MIDI (CC 20 to 30, `PedalInput`) **still works whenever one is plugged in**: until the Teensy board
works it is how Tom presses the looper's switches in testing, and many run sheet steps use it.
Kept on purpose: all the code, the RC-600 song import (`tools/`, `docs/songs.md`) and the songs'
RC-600 numbers (song files on Tom's disk). **Remove for good only after the new rig has done a few
gigs and Tom says so**; then also the RC-600 view of the switch pages and `rcMemory` lines.

## Open work and known issues (refreshed 28 Dec 2026)

Project memory and the run sheet are the live lists; this is the picture on the day of writing.
Latest build seen published: **build-824** (28 Dec 2026, 10:37 UTC). **The W1 runs build 824** (one step back is 822).
PR 322 (the VENUE and ADJUST knobs swapped to plugs 6 and 5, as Tom wired them) was merged and its release was still
running when this was written: read `releases/latest` for its number. **The Teensy needs that build's board program
loaded** (`linux/teensy-load.sh`) before its knobs read right.

### Start here (28 Dec 2026)

**Where the project stands.** The software is built as far as it can be without Tom's hands and ears. Everything he
asked for up to 28 Dec is merged, self-tested and on the W1. The last week was almost all **sound**: copies of real
studio gear, each from its manual (section 2b), and stereo carried beside the mono chains. **Almost none of it has been
heard by Tom.** He is away gigging until late on Wednesday 30 Dec 2026. The test board is wired (all six knobs on
28 Dec) and waits for its first power-up; the enclosure is drawn (Rev C) and not ordered. A later chat should expect
its work to be: read a result Tom pastes, mend one thing, one pull request.

**Queued when this was written** (Tom, 28 Dec 2026, each its own thread): a **mastering chain for the recording mix**
(serial compression, a limiter for loudness, an "inflator" style enhancer, a mid-side EQ; Neve and Pultec style EQs on
the recording mix and outputs; design to be worked through with him), and **chain colours on the footswitch screens**
(a coloured border for the chain a switch belongs to, decided long ago, not built). **After both: a bug check of
everything after PR 303** (the compressors, EQs, steel plate, stereo chains and loops); the model is his to pick.
Effect presets: Tom tinkers himself and asks Claude to save them live on the W1.

**Tune vocal** (28 Dec 2026, `docs/vocal-tune.md`): subtle pitch correction of a recording's raw vocal before a remix, its
own page, the soundcheck playing the tuned copy. Tom judged the method on his own takes through a listening page; not tried
on the rig. Its button on a recording's page waits for the Remix window's pull request (325) to merge.

**Owed by Tom, all on the run sheet** (his ticks and notes live in the page's own store, collection `results`, one entry
per step id: read them there). Since the sheet's tidy of 28 Dec its PACK lists only open steps, in seven groups by the
gear each needs. **New this week, none tried:** `board-look`, `fx-bank-2`, `rec-mix-stereo`, `classic-reverb`,
`effect-slots`, `effect-slots-eight`, `saturator`, `delays-table`, `review-28-dec`, `eq-kinds`, `compressors-originals`,
`spatial-chorus`, `stereo-chain`, `steel-plate`. **Older, not started on 19 Dec and probably still open:** `songbook`
(his own backup is imported), `noise-snare`, `stomp-page`, `dyn-eq`, `dyn-eq-line`, `hall-reverb`, `fx-width`,
`one-wedge`, `scarlett-48v-mute`, `harmony-key-knob`, `rig-wifi-gig`, `phone-feed`, `power-draw`, `amp-mic-capture`
(low priority), `look-round-21-dec`, `tablet-app`. **Claude's half done on the W1, his ears owed:** `bass-switch`,
`next-song-loops`, `chain-switch-clean`, `chain-off-silent`, `soundcheck-controls`, `festival-directs`, `scarlett-move`,
`rta-look`. **Waiting on the test board:** Part T, the board check, the footswitch screens' bench and sun tests, and
`w1-take` (his heaviest song recorded on the W1, then played back as a full load).

**Things on the W1 a later chat must know** (section 6b for the routine):

- **Tom's presets and songs onto the circuit gold overdrive, vibe, fuzz and Sixties wah, and the green overdrive's circuit tone stage** (30 Dec 2026, Tom's picks): `tools/pedals_to_circuit.py` is not yet run on the W1.
  Run it there (list first, then `--go`) with Tom's yes for that session, on a build with the 30 Dec evening's pull request in it, then load the song again.
  `--undo` puts the copies back. `docs/effects.md`, "The circuit gold overdrive and vibe in place of the first ones".
- **Tom's saved compressors onto the circuit** (31 Dec 2026, Tom: "maybe do the same for all instances in the app"): `tools/comp_to_circuit.py`
  (list, `--go`, `--undo`) switches Circuit on in every preset's and song's `comp` and moves Output so each is as loud as it was. **Not run on the W1
  until Tom says so.** The mixer strips' `comp` is left alone. `docs/effects.md`, "The FET limiter, from the circuit".
- **The amp's Reverb** (30 Dec 2026; `docs/effects.md`, "The amp's Reverb, from the circuit"): built, **not heard by Tom**. His listening clips are in
  the project files, `amp-reverb-30-dec/`. `tools/spring_to_amp_reverb.py` (list, `--go`, `--undo`) is **not run and waits for his pick**. The one figure
  to move if every number sounds too wet or too dry is `tankFullVolts` in `src/effects/amp/AmpReverb.h`. The app's own self-test has not run with it
  (only the plain-C++ effect checks): CI must. The demo's data has not been topped up with the amp's `reverb` setting. No switch job for it yet.
- **The amp's Vibrato and the tremolo pedal** (30 Dec 2026; `docs/effects.md`, the three sections of that day): built, **not heard by Tom**. His
  listening clips are in the project files, `tremolo-30-dec/`. `tools/tremolo_to_vibrato.py` (list, `--go`, `--undo`) is **not run and waits for his
  pick**; most of his electric presets have the tremolo slower (2.4 to 2.95 a second) than the amp's circuit can go (3.1 at Speed 1), which the list
  marks. `Gear names.txt` wants a line for `wavetrem`. The demo's data has not been topped up with the new effect and the amp's three settings.
- **The circuit wah** (`circuitwah`, 30 Dec 2026, heard by Tom on clips and picked, Sixties): it needs a `circuitwah` line in `Gear names.txt` on the W1.
- **The gold overdrive's lid figure**: Tom's own copy of the real artwork is `Centaur art.svg` in the project files (`gear-faces/logos/`); it goes in
  `~/Documents/GigRig/Gear logos/` on the W1 (docs/remote.md, the five pedals' faces).
- **The FET limiter's Circuit switch** (`comp`, 30 Dec 2026, not heard by Tom): off in every saved chain, on in a compressor added new. Tom is to
  listen to the clips (project files, `fet-comp-30-dec`) and say whether his saved chains should be moved onto it, and whether the mixer strips'
  compressor slot should start with it on (`docs/effects.md`, "The FET limiter, from the circuit").
- **Tom's acts were changed for him on 28 Dec 2026, on his word:** every act's channel compressors moved to Auto
  (`tools/acts_to_auto.py --go`; old files in `Acts/Before Auto`, `--undo` puts them back) and the Program EQ on the
  acoustic channel of all seven acts (old files in `Acts/Before Program EQ`). Duo Nikayla was reloaded and lost an unsaved
  acoustic Trim of +18 dB (old values kept; Tom asked whether it was meant). **The act loaded now may hold unsaved changes
  of his: never reload or save it without asking.**
- **`Gear names.txt` on the W1** carries the real names for the screens (never in the repository): each new effect needs
  its line there (`classicverb`, `steelplate`, `programeq`, `consoleeq`, the six delays, `spatialchorus` were added; `lampvibe`, `horseman`, `facefuzz`, `circuitwah`, `bluescircuit` and `wavetrem` still need their lines, copy them from the project files' `gear-names/Gear names.txt`;
  the old `plate` and `room` lines are emptied). Keep a copy of the file before changing it.
- **The app now locks about 4.2 GB** (the looper's memory doubled for stereo loops; 9.3 GB of 15.3 free, no swap). A
  feature that wants much more memory must say so first.
- **The load:** a usual block on build 824 takes about 0.28 ms of its 0.667 (about 42%). The mixer's channels rose by
  2.5% of a block from 822 to 824 only because the blocks sitting in their places changed (section 1, "An effect that is
  off still runs").
- **A week of the health log's daily lines** after the deepest-sleep cure of 18 Dec: read the Rig screen's History card;
  test days are marked with `health.testDay`.
- Still not done on the W1: an amp capture on a build from 599 on (the laptop window's tab only), the spare drive
  (`docs/spare-drive.md`), `docs/linux-setup.md` Part D as one sitting, and the phone feed's routing line in the report.

**Known small flaws, none mended, none urgent:**

- At power-on the Ubuntu desktop showed on the Newhaven for a moment before the page (24 Dec); the Black Box cover (`linux/board-cover.py`, 27 Dec) is meant to hide it. Not yet seen at a cold start.
- A looper switch is let go after a bank change where the effects hold it; holding the bank switch 2 s asks for an
  effect page; the compressors work out their curve every sample even at rest (1 to 2% of a block, a bit-exact skip is
  possible). From the 28 Dec review.
- `tools/page_crawl.js` (the button-pressing robot) is not in CI: run it by hand after any `remote/*.js` change.
- Songbook: header lines from the site ("Capo 2", "Tuning: ...") stay as plain words at the top of a chart; three things
  assumed and never answered by Tom (a tap of PAGE is page down; gig mode refuses only delete, a backup import and "Its
  own sounds"; Full screen hides the warning chips on the tablet). Ask before changing any.
- The Electric channel's Gain and Inst read **Not sent** in an act saved before the Scarlett's input layout: Tom sets
  them once and saves the act.
- CI's **Sound thread watch** job warns but does not hold up a release. Tom was never asked whether it should.
- No random check covers the orders that need real files (the recordings library, backup) or a soundcheck's jumps.
- Nothing checks the page's JavaScript copy of the EQ sums against the C++ (section 3).
- Now and then the Scarlett's USB interrupt thread takes the sound thread's core for a moment. Small, open.
- The amp model is the biggest single piece of every block (about 7% of a block on the W1). Never the library's "fast
  tanh" without Tom's word.
- First guesses waiting on his ears: the steel plate's plates A and C (set either side of the measured B), the tape
  echo's face against a photo of the real machine, the drum echo's Switch table against a real unit, the source
  enhancer's curve under Threshold (nothing published).

**The 48-sample buffer: measured, not adopted** (19 Dec 2026, build 587, an hour at full load): 48 looks safe by the
numbers (2.0 slow blocks a minute, none late, worst 182%); keep 64 the standard until Tom has played at 48 at a
rehearsal. Evidence on the W1: `~/claude-checks/b587-buf48/`.

**Undecided, Tom's to decide** (the design doc marks each): the name (**Black Box** is a trial since 27 Dec 2026); a WIDI
Jack or Bluetooth page turner; a bare piezo disc for the kick pad; the buffer at 48; the chord bass's level on the
expression pedal (not built, on his word); the phone feed's parts; whether the W1's Claude link is switched off at gigs;
the mastering chain's shape.

**Usage:** Tom's heavy-use plan is back since 28 Dec 2026 ("go all out"). Fable needs his yes in each thread (it can use
credits). A job bigger than a tweak in a quieter month: tell him so plainly first (below, "If you are short on usage").

### Each piece of work, newest first

**28 Dec 2026: the player bar, the Remix window and mastering again** (`docs/recording.md`, "Recording a soundcheck again, and the Remix
window" and "Mastering a recording again"; `src/MasterPlayer.*`). A soundcheck can be recorded again as a new recording (one song or all,
with stems), every recording keeps its mix from before the mastering chain, and that file can be played from anywhere, looped and written
out as a new master. **The trap:** the master player stands in for the recording mix inside `Mixer::process`, so while it is open the
recording mix is not the live mix: every new door that starts a recording, a soundcheck or a copy must refuse then, as the ones there do.
Studio writes over returns 1 and 2 after everything else and is never saved. Owed: Tom's eyes and ears on all of it.
**Raw stems that still play the loops** (29 Dec 2026; `docs/recording.md`, the section of that name): in a raw pass the looper's side
lanes are fed the raw sockets in place of the side signals (`Looper::setRawInputs`, `rawPass`), and the layers are read from them.
**The trap:** what a side lane holds then means something else, so `wide` is dropped for every track as a raw pass begins and ends,
and `findSideOut` plays nothing meanwhile; new code that reads a side lane must ask `rawPass` first.
**A stem for every loop and overdub** (29 Dec 2026; `docs/recording.md`, "A stem for every loop and overdub"; `src/LayerStems.h`): only in a
soundcheck's Rec with Stems on loops. **The trap:** the looper folds an older overdub into the loop's base, and during such a pass each
folded overdub is also copied into a slot of a store lent for the pass; what a lane plays and what its layers play are worked out in two
places (`render`, `renderLayers`), so a change to one that is not made to the other shows as layers that no longer add up to the loop
(the check at the end of `src/LooperSelfTest.cpp`). The store is asked for on the message thread and given back only after the sound
thread has let go of it (`LayerStems::tidy`).
**Loop blocks** (29 Dec 2026; `docs/recording.md`, "Loop blocks: mixing to a loop in time"; `src/LoopBlocks.*`): a recorded loop, or a
section with loops under it, looped from the raw files through everything as it is now. **The trap:** where a loop was played is said
by the looper itself as it closes the loop or the overdub (`noteSpan`), in samples of the recording; a new way to end a loop or an
overdub must say so too, or that loop has no block. The soundcheck's deck is only held meanwhile, so every door that starts or stops a
soundcheck must stop the looping first (`stopLoopBlocks`), as the ones there do. Owed: Tom's eyes and ears.
**A song's start and the listening cursor** (the same day; `docs/recording.md`, "A song's start, and listening"; `SoundcheckDeck::setStart`,
`listenAt`): **the trap** is that a start later than a song's first looper press leaves that press out and its loop is never built, so
`startLimits` is the one place that says how far a start may go; listening leaves the looper out on purpose and Rec is refused meanwhile.
**Moves remembered between passes** (`src/MixMoves.*`, the same day): **the trap** is that only an ORDER is noted (`RemoteApi::command`), so a
new fader a remix should remember needs its words in `AudioEngine::moveValue` and `makeMove`; and the moves are made again only in a Rec
pass or when the Remix window asked, never in an ordinary soundcheck. When the master chain gains a block, run `tools/remote_demo.py top-up`
or the demo (and every picture made from it) shows the old chain; a check in part `remote` now fails until it is done.

**28 Dec 2026, the studio gear day (merged by Claude, builds 787 to 824, none heard by Tom):** Tom's heavy-use plan came back and he asked for one really good copy of each studio unit, from its manual, faced like the original (section 2b). What was built, and the trap in each:

**28 Dec 2026: the recording mix's master chain** (`docs/recording.md`, "The master chain"; `src/MasterChain.*`): one linked stereo
chain in Tom's order (`recRunOrder`), six new mixer blocks (`mseq`, `cleancomp` twice, `air`, `inflate`, `clipper`, `masterlimit`), a VU, Pk and
LUFS over every Rec mix page. **The trap:** the recording mix is worked on only while something needs it (`recMixing`: recorded, the phone
feed, Hear, or a screen watching the page through `rec.set` key `watch`); a new user of it (the remaster player) adds its own reason to that
line, and `MasterChain::snap` starts the chain afresh each time work starts. The faces of `cleancomp` and `air` are from memory (the plug-ins'
pictures could not be fetched): check them against a picture. Owed: Tom's ears (the phone page of clips) and his starting levels.

**28 Dec 2026: the delays from Tom's table** (all six built and in: `dyndelay`, `tapeecho`, `delayproc`, `drumecho`, `tubedelay`, `deluxedelay`, the last in guitar chains only; `docs/effects.md`, "The delays from Tom's table"). The plain delays they replace (`digitaldelay`, `tapedelay`, `analogdelay`, `studiodelay`) went to "Kept" or retired and still load. Owed: Tom's ears (every setting is a first guess from a manual), the tape echo's face against a photo of the real machine, the drum echo's Switch table against a real unit.
**The footswitch pictures** (28 Dec 2026): the check in part `screens` asks only that the whole set fits the controller's 3,072-shape store with a tenth to spare (it asked for half); 63 pictures take about 1,670, so a new picture needs neither thinning nor a controller program load (`docs/switch-screens.md`).

**28 Dec 2026: the spatial chorus** (`spatialchorus`, `docs/effects.md`, "The spatial chorus"): the studio rack chorus of 1979 for the mixer's
effect slots, under Mod. Owed: Tom's ears on real speakers (he liked it on his phone, and the face). The pedal chorus left the mixer's list on his word
the same day (registry word "Kept": still loads, still told `send`).

**28 Dec 2026: the two studio equalisers and the three kinds of channel EQ** (`consoleeq`, `programeq`; `docs/effects.md`, "The two studio
equalisers"; `docs/mixer.md`, "Three kinds of channel EQ"): a channel's EQ place holds the curve EQ (still what every channel starts with), the console
equaliser or the program equaliser, picked on the EQ's page. Both are solved as circuits, part by part (`src/effects/circuit/Circuit.h`): **change a
component value and the checks against the true analog answer say at once whether the sound moved.** Both faces were checked against photos of the real units (Tom's yes to fetching them, 28 Dec). Owed: Tom's ears and eyes (run sheet step
`eq-kinds`); the outputs, the mixer's effects and the recording mix still have the curve EQ only. **The footswitch pictures' room:** with these two the 62 pictures
take 1,648 of the controller's 3,072 shapes; the check asks only that the set fits with a tenth to spare (`docs/switch-screens.md`, "The gear pictures").

**28 Dec 2026: the four compressors, made as the originals** (`docs/effects.md`, "The four compressors against their originals"; `docs/mixer.md`,
"The compressors, made as the originals"). `mixcomp` is the 1970s VCA unit on its new **Auto** switch and the compressor of before on Manual, **and every
set-up saved before the switch reads as Manual** (`conform` in `src/Mixer.cpp`: never take that out, it is what keeps Tom's mixes sounding as they did);
`buscomp` is worked out from the desk unit's circuit (its Auto pairs the two resistors the other way round from the drawing: the guide says why). Tom's answers
the same day: Auto is the baseline on his acts' channel compressors (moved by `tools/acts_to_auto.py`, Start here), the Wing's "auto" he
meant is the bus compressor's Auto release, and **Auto Make Up** went on the bus compressor only, off to start. Owed: his ears on all four.

**28 Dec 2026: stereo from a chain** (`docs/effects.md` and `docs/mixer.md`, "Stereo from a chain"; Tom's pick the same day, for every stereo effect): a
stereo effect in a guitar chain hands its stereo part on beside the one signal, and the mixer adds it only to what plays left and right. **The trap:** an
effect or strip block that takes the side as a second channel (`Effect::SideRule` `rides` or `follows`) must leave the first channel's samples exactly as
they are with one channel (a standard check); never let a compressor listen to the side. **Side twins** (the same day, Tom: the Console and Program EQs
must carry it too): an effect that bends the sound gently says `rides` and hands out two more of itself (`makeSideTwin`); **its `copyStateTo` must copy
every member it remembers between blocks, so a member added to `ConsoleEq` or `ProgramEq` later goes in there too** (the standard `rides` check and
the mixer's "carries the stereo part through it" check are what notice). **Step two, loops in stereo, the same day** (`Looper::setSides`):
every lane has a hidden side lane written by the very code that writes the lane, so **anything new that touches a lane's memory in `Looper.cpp` must go
over all of `tr.lanes`, or take the side lane (`maxLoopLanes + l`) with it**; the looper's memory doubled (3.3 GB at 96 kHz / 120 s); crash recovery keeps
no side lane. Owed: Tom's ears.
**28 Dec 2026: the steel plate reverb** (`steelplate`, `docs/effects.md`, "The steel plate reverb") is the mixer's plate now. On Tom's word the same day
the first plate (`plate`) left the mixer and every list: a slot saved with it, in an act or a song, opens with the steel plate with its settings carried over
(`steelPlateFromSimple` in `src/Mixer.cpp`); it is still made for saved guitar chains, so never delete its folder. The in-ear channels' own reverb is the steel plate too (Tom, the same evening; `conformIemVerb`; heard left and right in the in-ears; state `iemVerb.amount` is now its Mix 0 to 100 and `decay` its seconds). The VU needle moves
(live `mix.fxm`, a mixer slot's own meter). Owed: Tom's ears (plates A and C are set either side of the measured B by judgement; whether a moved-over act's
reverb sits where it did). Its footswitch picture is the 63rd (1670 of the controller's 3072 shapes).
**28 Dec 2026: the simple room (`room`) and hall (`hall`) left the mixer and every list too** (Tom: "These older reverbs can be removed now"): a slot saved
with either opens with the classic digital reverb (`classicFromRoom`, `classicFromHall` in `src/Mixer.cpp`, level from measured tables; a check). Both are still
made for saved guitar chains (Tom's acoustic chain has the room): never delete their folders. The classic reverb's real name is in Tom's `Gear names.txt` only.

**28 Dec 2026: the saturator** (`sat`, `docs/effects.md`, "The saturator") took the tape block's place on the outputs, and the same day Warmth's place on every channel (off to start; `warmth` is kept, offered nowhere; the place's file word in an `order=` line stays `warmth`). Owed: Tom's ears on every type; its faces are a first pass.

**28 Dec 2026 (the mixer's effect slots, unseen by Tom):** the four mixer effects are plain slots, FX 1 to FX 4, each with
Tom's own name and colour (the act's) and a flat EQ to start; the Type drop-down lists every reverb and delay, and **a new
reverb or delay gets on that list by ending its line in `src/effects/Registry.cpp` with "Reverb" or "Delay"**, nothing else.
Song files that name a slot by its old name still find it; the rig now writes `fx N`. `docs/mixer.md`, "The effect slots".
**The same day, eight slots (unseen by Tom):** `numMixFx` 8, `firstSpareFx` 4. FX 5 to FX 8 are spare: off to start, on no screen
until **+ FX** switches one on, no work done for an off one, and an act saved before them switches them off again
(`docs/mixer.md`, "Eight effect slots"). **The trap:** anything that lists the mixer's effects on a screen must pass over a
hidden one (`hiddenFx` in `remote/screens.js`), and on a phone the FX bank stays ONE tab that turns its page (Tom: no squashed
tabs, no shorter faders). A new list of "four" things sized by `numMixFx` needs all eight filled in.

**1 Jan 2027, a slot's pages, Duck and the in-ear level (unseen and unheard by Tom):** a slot opens on **Setup** (Name, Colour,
On / Off, Save to song, Save as default, Duck, Reset, Remove FX), then **Feeds** (every channel's send to it, the channels' own
sends), EQ, the effect, Sends (`docs/mixer.md`, "A slot's pages"). Remove FX puts a slot back to how one starts and hides it
(`MixFxSetup::removed`; only an off slot is ever removed). **Duck** turns the slot's wet sound down while a key channel sounds
(`duckKey`; in `Mixer::process`, after the wet filter); an effect has its own level in a live In-ears output (`earDb`; never
set, the monitor's send feeds the in-ears as before). **The traps:** no key, or a silent key, must change no sample; an in-ear
level must change that In-ears output only (checks, part `mixer`). The Bluetooth fader is drawn at the end of the Inputs now.
Owed: Tom's look and ears; his acts' slots back to the fresh layout on the W1 (the thread with the W1).

**28 Dec 2026, the review of everything since build 615 (Fable; merged by Claude, untried by Tom):** the whole self-test
under the sound thread's watch and under the memory fault detectors found nothing. Found and mended: the looper's safety
check is now told which switches the effects hold bank by bank (an effect job in Bank 2 only on the bank switch was
allowed, and left no way back; `docs/remote.md`, "The looper's safety check"); the Book screen no longer asks for the chart
round and round after a song is picked (section 8); the install check says why nginx would not start and no longer
leaves the https door half put in (PR 296); **Hear** (the recording mix on the main speakers) left on is said on every
screen by an amber **REC MIX ON MAIN** chip, live `hear`, a tap switches it off (before, only the Record screen's own page
said so). A new standard check on every effect: every setting worked end to end and put back with no reset must leave it
sounding as one never touched (`comesBackChecks`; it is what found the classic reverb silent after its second program
change). New tools: `tools/page_crawl.js` (section 8), self-test part `effects`
(`GIGRIG_SELFTEST_ONLY=effects`, and `GIGRIG_EFFECT=<id>` for one effect's own checks).
**Efficiency, from the W1's own figures** (a usual block on build 729 took 49% of its time, the mixer about half of
that; a duo's act runs nineteen mixer EQs and thirty notch filters): **a bell, shelf or notch at exactly 0 dB is left out
of the work** (`MixSvf::passes`, the `take` list in `MixEq::processChunk`, the same in `Notches::processChunk`). Such a
filter gives back every sample to the last bit, so nothing heard changes (checks in `MixerBlockChecks.cpp`); a flat EQ
costs a fifth of what it did. The traps: the two cuts always run (at their ends they are as good as off but not exactly
nothing); a dynamic bell always runs (it is about to move); a filter that rests has its memory emptied. **A new filter
in the mixer's EQ goes through `take`, and "is it flat" is asked of the filter's own sums, never of the knob.**
**The race check sends the newest orders too** (part `race`: the Stomp page's knobs, voices and hits with the kick on,
Hear, the phone feed, the effect slots' names and colours): clean under the thread checker, 3,000 orders. A new order
that reaches something the sound thread reads goes in its list (`src/RaceSelfTest.cpp`, the `switch`).

**25 to 27 Dec 2026 (bulk mode, merged by Claude, untried by Tom unless said):** the battery wire (pin 23, pack volts as
CC 104, a BAT chip that only shows; `docs/brightness.md`, "The battery"); the chord bass's fourth to sixth rounds on Tom's
new takes (Change, Tilt, Swell, Even, Ring on, quicker first notes; `docs/effects.md`, "Sixth round"), the noise snare's
**Fast** and **Early** picked by Tom by ear from files made on the rig, judged on **his real muted hits** (the take is on the
W1 only, `Recordings/2026-12-26 00-19-04`, with `tools/take_bench`); the amp player reads the newer (A2) captures (NAM core
0.7.0); **Split and Join** for a DI and amp blend in the bass chain, drawn as two lanes on the pedalboard, and each amp
capture drawn as its own gear (`faceOf`, the words to match only in Tom's `Gear names.txt`); **the board look** on the Looper
and Switches screens (the very tiles the controller is sent, live `tiles`); **FX switches by bank** (Bank 2 = Bank 1 unless
customised); the **Black Box** loading screen and cover (`linux/board-cover.py`, `#splash`, the app icon); Width on more
reverbs and delays and the main output's **To** picking sockets; the classic digital reverb (`classicverb`); pedal and
compressor faces redrawn after the real gear, our own controls on a strip under the face.

**22 to 24 Dec 2026 (bulk mode, merged by Claude, untried by Tom unless said):** build 640 moved the board's pins for the
three boards (switches 8 and 16 straight to the Teensy, never the MCP23017's GPA7 or GPB7, which may not be inputs);
build 647 the board program's two faults, the fault finder and `firmware/sim` (section 5); every screen reloads the page by
itself after a rig update (PR 256); a song load no longer cuts off a kick still sounding (PR 257); build 656 the board's
screen with a monitor beside it (section 6b), longer faders with the four step buttons gone, and a colour per channel strip
(Auto or one of 13, saved with the act, looks only); build 658 **Keep this song?** for an Ultimate Guitar song
(`ChordBook::waiting`, orders `book.keep` / `book.drop`; only the screen that asked opens it). The DSP chip (build 620)
now shows only near a click: one block at 175% or slow blocks in a row adding up to as much (Tom, 19 Dec 2026).

**21 Dec 2026 (the Stomp page, unheard by Tom):** the stomp's sound on the Effects screen's **Stomp** page, a drum-module
face (`remote/stomp.js`): Classic / Tight / Deep or a recording, a kick EQ (Mid bell 150 to 800 Hz), Punch, Level, a TAP pad,
Stomp presets and a song's `stomp =` line. Inside the kick (`src/StompShaper.h`), so the mixer off and direct outs hear it.
Files and song choice `src/StompSound.*`. Guide `docs/kick-pad.md`, "The Stomp page". Owed: Tom's ears (run sheet `stomp-page`);
Tight, Deep and Punch were tuned by measurement only. From 21 Dec Tom asked for new work to be merged straight into the app and
tested in bulk on the run sheet (the rig is not gigging yet).

**20 Dec 2026 (the tablet app, untried by Tom):** the page installs on the tablet as an app with no browser bar, through
the rig's own https door (`linux/rig-https.sh`, nginx on 443, the rig's own certificate), and opens the demo with a DEMO
bar when the rig is not there. Guide `docs/tablet-app.md`. Owed: Tom's set-up on the tablet (run sheet `tablet-app`) and
`rig-https.sh setup` on the W1 (with his yes). If Chrome will not install from a privately trusted address, see the
guide's last lines before building anything else.

**19 Dec 2026 (the songbook, untried by Tom):** words and chords inside the rig's page, the **Book** screen, in place of
Songbook Pro: `src/ChordBook.*` (part `book`), `remote/book.js`, guide `docs/songbook.md`. Auto scroll on the rig's clock,
transpose and capo, zoom, folders, setlists, a Songbook Pro backup import (Tom's own backup: 251 songs, 90 setlists, 6
folders), and an Ultimate Guitar search and import. **The Ultimate Guitar half met the real site on 19 Dec 2026** (the W1
fetched a search and a song page with the app's own command; every field was where the code looks, and one fault was mended:
the site's key is the sounding key, so a chart's key is that less the capo; and build 602 cut every fetched page off at 64 KB, mended by `ChordBook::webPageLimit`). Mend `ChordBook::chartFromWebPage` /
`resultsFromSearchPage` if the site's pages ever change. The PAGE switch
works the songbook when it holds songs and the page turner card is off. Tom's first answers the same day are in: the scroll starts when
a song opens, a song has its own key per setlist (from the backup too), and the SONG knob and the FX D / FX E screens follow the songbook. **Never commit a real song's words.**

**18 Dec 2026 (festival direct outs, untried by Tom):** one channel alone on any output socket (Out 1 to 4 and
each side of the two in-ear jacks), **Direct** on a channel's Input page, saved with the venue; the main mix may
then be on no socket (Tom: no main mix with directs; a warning shows while it lasts). His plan: four directs on
Out 1 to 4 and the stomp on IEM 2 L through a stereo-plug split lead. **Routing proven on the W1 with tones and
the Scarlett's own meters** (build 587): each source only on its own socket, the fader makes no difference, no
reverb tail, the refusals right. Owed: his leads and ears. `docs/mixer.md`, "Festival direct outs".

**18 Dec 2026 (the bug hunt before the heavy-use subscription ends):** a watch over the sound thread (section 1 and 1d)
found and mended two faults: a recording took a lock at every block it wrote (JUCE's own file queue; now `QueuedWriter`), and
the Bass9 copy asked for memory at every new note. Three threads at once (part `race`) and 2,500 random crashes (part
`recover`) found nothing more. Read, never seen on the W1, mended: a Scarlett start-up reopen that failed left the rig to
reopen at the driver's own buffer and remember it. The whole self-test under the compiler's memory detector (`-fsanitize=address,undefined`) found no memory fault, and one
fragile spot: `Chain::resetEach` knew the word `tails` by where it sat in memory, which holds only while the linker folds two
files' copies into one (it does in every released build; now compared by its letters). A real recording on the W1 on build 599 passed (18 files, every one whole and
the same length, nothing lost, no new slow blocks). Still owed: an amp capture (no remote order starts one). Not covered yet by a random check: the remote orders that need
real files (recordings library, backup), and a soundcheck's jumps. The songs part run alone used to fail its amp switch check
(it leaned on the amp models folder the effects part left behind); it now sets its own up.

**18 Dec 2026 (dynamic EQ, the hall reverb and the studio delay, unheard):** each bell of the mixer EQ has Thresh, Range,
Att, Rel and Ratio (Range 0 = the plain band, sample for sample); two new effects, `hall` and `studiodelay`, are choices for
the mixer's four effects, picked on the effect's page (`mix.fx` key `type`; a drop-down since 28 Dec 2026). All off until Tom moves or
picks them. Owed: his ears on all three at the end of his test run. The W1's load is measured (build 587): a hall and a studio
delay at full Width with six dynamic bells cost about 1.2% of a block.
Second round the same day (Tom: a moving line for the dynamic bands, stereo reverbs and delays): the curve draws an amber line
where the dynamic bands are at that moment (live `mix.dyn`, `Mixer::eqDynamicDb`), the laptop's Mixer tab has the Dyn sliders
and the same lines, and `hall` and `studiodelay` have **Width** (0 = mono as before; stereo on every output that is not mono,
through a side signal beside the mono chain: `Effect::side`, `Chain::setSide`). Owed too: his ears on Width in the in-ears.
`docs/mixer.md`, "Dynamic EQ"; `docs/effects.md`, "The hall reverb and the studio delay".

**18 Dec 2026 (the expression pedal and Shut down, untried):** the Tools screen's **Exp pedal** card (Learn, Swap, Forget)
and the pedal's own toe switch, learned with it and pressing the song's toe switch switch; and the Rig screen's **Shut down**
(`systemctl poweroff`, every screen shows SHUTTING DOWN). **Shut down passed on the W1** (build 555: the app was asked to close 1.5 s after the order and closed in 0.2 s,
an ordinary start after). Owed: the EV-1-WL once Tom buys one, and his look at the SHUTTING DOWN screen. Dropped on Tom's
word the same day: a TRS expression jack on the board, and the kick pad ignoring hits just after a footswitch press (he
stomps the pad in time with loop presses).

**18 Dec 2026 (the BASS switch, the looper's safety check and the next song while loops play):** all three built and
self-tested, none tried by Tom. Checked on the W1 without ears (builds 550 to 599): the guitar glides with no step, the
loops stop together and the next song loads, the pop-up refuses what it should. Mended after the W1 found them: a pop from
the amp model when BASS was let go with the pedal at the heel (build 573), and **the bass chain switched on by hand is now
heard**, BASS pressed or not, for fault finding (Tom, 19 Dec; build 599). **Tom's rule: the Bass mixer channel is on in
every act, the Bass chain stays off** (the BASS switch brings it in). Owed: his ears on the BASS switch with the pedal blend
(Livin' on a Prayer), a real song change mid-loop, and the "Not allowed" pop-up on the Switches screen. CLAUDE.md has the section.

**The week of 14 to 17 Dec 2026, in short:**

- **The CQ12T is retired** (Tom, 14 Dec: never again). Test only on the Scarlett and the W1. The app still knows a CQ by
  its name; leave that code alone, but plan nothing on it.
- **The board's kick pad is proven on the bench** (17 Dec, Teensy on the W1, builds 487 to 511): moved to pin 22 because pin
  14 beside the screens' clock counted every redraw as a hit; three readings in a row to count, a ring guard, a soft hit never
  cuts a harder one. Tom leans to the bare piezo disc (undecided). Still open: rubber, mounting on the real plate and refitting
  the strength curve. Dropped on Tom's word (18 Dec): ignoring the pad for a moment after a footswitch closes. `docs/kick-pad.md`.
- **A pad pin held up by a fault** gives one kick at most, and the board program runs on a half-wired board (PR 209,
  17 Dec; `docs/bench-test.md`, "The plywood test board").
- **Footswitch screen gear pictures** (PR 204 = build 511): 45 simple drawings and Tom's own gear names. **Since PR 208 the
  app sends the pictures to the controller** when it says hello (command 5, `SentPictures` in `firmware/shared/SwitchTile.*`),
  so a new effect's picture needs no new controller program. Trap: the controller keeps them in about 90 kB of DMAMEM; the
  whole set is 1,097 shapes against room for 3,072. `docs/switch-screens.md`, "The gear pictures".
- **The harmony's key from the board** (PR 207 = build 513): hold a harmony switch and turn SONG. Untried by Tom.
- **The noise snare** (17 Dec, effect `noisesnare`): a burst of noise under muted hits on the acoustic. Tom recorded his real
  muted hits on 26 Dec (the take is on the W1 only, `Recordings/2026-12-26 00-19-04`; judge changes on it there with
  `tools/take_bench`). Same day: **Fast** (every hit at once, for snare-drum bars) and **Early** (on to start: the burst starts at
  once and is faded for a strum), both chosen by Tom by ear from files made on the rig. `docs/effects.md`, "The noise snare".
- **One switch screen on the bench showed no picture** (backlight on). PR 199 = build 491 re-sends the screen's start-up
  slowly and adds `teensy-load.sh finder`; Tom's retest is owed. Until a screen draws, nothing about the screens is proven.
- **Loading the Teensy from the W1 works** (`linux/teensy-load.sh`, 16 Dec; the first write can fail, a retry works; the
  app now notices a reloaded controller by itself, build 511).
- **Soundcheck controls, gig mode, the FOH fader in banks** (18 Dec, untried by Tom): `docs/recording.md`, "The soundcheck
  controls"; `docs/gig-mode.md`. Trap: gig mode's list of refused orders is in two places (`src/GigMode.cpp`, `remote/core.js`).
- **The Newhaven main screen** arrived 23 Dec and works on the W1 (section 6b); Tom's bench step `newhaven-bench` is still owed.

- **The live picture (RTA), redrawn 16 Dec 2026, not seen on real sound by Tom.** 241 points, the slow picture as a filled
  shape and the quick one as a line over it, Peak chip; `docs/remote.md`, "The live picture, redrawn"; run sheet `rta-look`.
  **Looking at the live picture** without a rig: a twenty-line program that reads a WAV file, calls `spectrumPictures` on a
  window every 60 ms and prints the frames as JSON (it needs only `src/Spectrum.cpp`), and a Playwright script that opens the
  one-file demo (`tools/remote_demo.py build`), wraps `GR.demoRig.live` to put those frames in `rta.db` and `rta.quick`, and
  takes a screenshot. That is how it was judged on Tom's own guitar take (project files, `final-ui/rta-look/`).
- **The phone feed (14 Dec 2026), not tried on the unit or a phone.** The recording mix at its own level on the 18i16's
  S/PDIF output (computer outputs 9 and 10, past the eight returns) to the USB OUT socket; `docs/recording.md`, "The phone
  feed". Owed: the routing seen on the W1 (report "Headphone sockets:" ending "S/PDIF out plays PCM 9 and 10"), the parts,
  and Tom's phone test (run sheet `phone-feed`).
- **The RC-600, hidden 14 Dec 2026** (section above): remove its code for good once the new rig has done a few gigs
  and Tom says so. Until the Teensy board works, the RC-600 stays the test pedal.
- **The FOH fader (10 Dec 2026), not tried at a gig.** One fader and mute over the main mix and both fills; a fill that
  follows the main mix is now fed before the main output's EQ; ENC 1 is the FOH fader (the lid's engraving changes from
  MAIN to FOH). `docs/mixer.md`, "The FOH fader". Since build 550 it can go in one of Tom's own fader banks (file word `foh`).
- **Load spikes on the W1: found and cured, 10 Dec 2026.** The built-in graphics core powering itself off (GFXOFF)
  slowed every core for about 1.7 ms at each wake. `gigrig-tune` (written by `linux/install.sh`) now holds it on at every
  start; the report, `linux/rig-check.sh` and `linux/spike-look.sh` show the setting. Proven on the W1 across the install line and many restarts
  since (the cure holds at every start). **Owed: a power reading on a USB bank** (run sheet `power-draw`). `docs/health-warning.md`, "The W1's spikes: found and cured".
- **The W1's last small spikes: cause found 18 Dec 2026, cure fitted, a week's figures owed.** About eighty blocks a day took three or
  four times their usual time. The hour-long stress test showed a core woken from its deepest sleep running the next block
  slow in every part; `gigrig-tune` now switches that sleep off (word in `/run/gigrig-tune/deepsleep`). The W1 took it on build 550 (the first half hour after: 1 slow block of 2.8 million, 6 before).
  **Owed: a week of the health log's daily lines (expect a clear drop from eighty).**
  Still open and small: the Scarlett's USB interrupt thread now and then takes the sound thread's core for a moment.
  `docs/health-warning.md`, "The stress test, and the cores' deepest sleep".
- **The W1 is the test rig, and much is proven on it** (section 6b): updating and going back, closing, restarting
  and shutting down without a false crash, crash recovery with real loops, the Scarlett opening by itself when it
  shows late, a real recording, the tuner. Still owed: the spare drive, and `docs/linux-setup.md` Part D run as
  one sitting. Since 10 Dec 2026 (Tom's word) a session on the W1 does the checks that need no ears, reads the
  reports itself and keeps its access between sittings: `docs/health-warning.md`, "Who does what on the rig computer".
- **The rig's own Wi-Fi (13 Dec 2026), set up on the W1, walk test PASSED (build 457).** `linux/rig-wifi.sh`: home Wi-Fi at
  home, its own hotspot anywhere else, at the same address, so the tablet's one bookmark works everywhere (`docs/rig-wifi.md`).
  Then (same day): 2.4 GHz on the quietest of 1/6/11 (5 GHz a choice; the MT7922 refused it), the password and a join code on
  the rig's own screen only, the join count from `/proc/net/arp`. Owed: one combined gig-ready test (run sheet `rig-wifi-gig`). Trap: Claude reaches the W1 over the home Wi-Fi,
  so never let the hotspot start while home is joined; test with `try`, which comes back by itself.
- **Internet from the phone (29 Dec 2026, not tried on Tom's phone).** `linux/phone-internet.sh setup` (not yet run on the W1):
  the phone on USB tethering for the songbook's search at a gig, always the LAST way out so the home Wi-Fi wins at home.
  Health line `phone`, report `PHONE INTERNET:`; the Drive upload also checks the way out is the Wi-Fi (`docs/rig-wifi.md`).
- **The Newhaven 10.1 inch main screen** (shipped 14 Dec 2026, due 21 Dec): `linux/board-screen.sh --on-start` turns its
  picture and touch upside down (mounted turned round), opens the page only while it is plugged in and closes it when it
  is unplugged (`docs/linux-setup.md`, B6; CI: `linux/board-screen-test.sh`). The controller dims it by speed on pin 7
  (`docs/brightness.md`, "The Newhaven 10.1 inch"). Untried on the screen: its USB touch name, whether the desktop keeps
  the turn, the dimming wire. Trap: the W1 has one HDMI socket.
- **Loading the Teensy from the W1** (15 Dec 2026): `linux/teensy-load.sh` fetches the board program of the build
  running now and loads it with PJRC's `teensy_loader_cli` (installs it and PJRC's udev rule once, each asked first).
  Worked on the W1 with the bench Teensy, 16 Dec 2026.
- **Not yet on real hardware:** the plywood test board and the board check, the footswitch
  screens (bench and sun tests; one screen has not drawn yet), the page turner, screen dimming, Bluetooth
  on its own fader, the rebuilt chord bass played live, the songbook on Tom's tablet.
- **The Amp capture tab's Mic on a cab, Match level and room-noise check (13 Dec 2026)**: not tried on real gear; low
  priority (Tom: rarely used). While a capture plays, the rig now plays nothing else (every other output silent). `docs/effects.md`, "A real amp with a microphone".
- **The Scarlett 18i16 is the rig's interface (bought 11 Dec 2026, on the W1; Tom 12 Dec: "I'll be using the Scarlett from now
  on").** The CQ12T is retired (14 Dec 2026); the app still knows a CQ by its name (`deviceIsCQ`).
  **Proven on the W1** (builds 424 to 433): 96 kHz / 64 = 5.2 ms there and back with no glitches (Tom's standard; fallback
  48 kHz / 32 = 5.1 ms), Gain and Inst from the app, the input layout, the emergency rate switch (order `audio.rate`) and the
  output routing (`ScarlettPreamps::routeOutputs`: analogue outputs 1 to 8 play PCM 1 to 8, a change on the unit is put back
  in under a second with a warning). **Owed:** Tom's ears on run sheet steps `scarlett-preamps` and `scarlett-move`; Air and
  Safe from the app (build 440) and Auto Gain (12 Dec 2026, the PR after it) not yet tried on the unit; 48 V never switched on from the app on the unit.
  **The input sockets**: the Scarlett's sockets are moved onto the CQ's numbers at the engine's door (`src/InputPatch.*`,
  Tom's layout: In 1 electric, In 2 vocal, In 3 duo, In 4 spare mic, In 5 acoustic, In 6 spare acoustic, In 7 + 8 keys), so
  no saved file changed. Trap: a RIG socket (the number in files) and a UNIT socket (engraved on the interface) are different
  numbers on the Scarlett: name a socket on a screen only through `inputs::label` / `GR.inName`, and give a preamp only
  `inputs::unitOf`. A channel's Gain, Inst, 48 V, Air and Safe are sent only under the input layout they were set under
  (`preamplayout=`; the page's Gain reads **Not sent** otherwise). `docs/linux-setup.md`, "The Scarlett's inputs".
  Trap: the unit's inputs 9 and 10 are its **Loopback** (a copy of OUT 1 and 2); the engine hears them as silence
  (`inputs::isLoopbackUnit`), because a CQ-era act on sockets 9 and 10 fed the mix back into itself (W1, 12 Dec 2026).
  **The preamps from the app**: `src/ScarlettPreamps.*` behind `src/PreampControl.*`, through Focusrite's helper fcp-server
  (`linux/scarlett-controls.sh`). Traps: 48 V is saved with the act but never switched on without Tom's Continue (one question
  per act load, `mix.phantomGo`) and an order to switch it on is refused without `"sure": true` (Tom's rules, checks); the
  rig's In N is assumed to be the unit's Line In N; a Gain, Inst, Air or Safe changed on the unit is taken into the act;
  Auto Gain (`PreampControl::autoGain`, `watchAuto`) sends that input no Gain while it listens and takes the unit's Gain into the act when it ends.
  `docs/mixer.md`, "Gain, 48V and Inst on the Scarlett". The output sockets: `docs/mixer.md`, "The output sockets".
- **Enclosure:** Rev C drawings are in the project files (final round 11 Dec 2026 with the 10.1 inch screen,
  battery tray added 13 Dec, 18 parts; `rev-c/README.txt` there). The first laser cutter asked (11 Dec) never
  answered; on 15 Dec a shortlist of others was made and Tom uploads the files himself. Do not send anyone
  revisions unasked. Bracket sizes and the stripboard fixings wait on the ply board's measurements.
- **Battery inside: fitted LATER** (Tom, 13 Dec 2026). The rig is built and gigged on mains first, and the
  pack drops in afterwards with no rework. Any build or assembly steps written for the enclosure **must
  include the "ready for battery" items**: tray E29, its base holes, the front air slots and the BATT hole
  made with the enclosure; the tray screwed in at the main build; the back fan blowing filtered air IN
  (settled 14 Dec 2026: positive pressure, the front slots are the way out; rev-c README, "AIRFLOW SETTLED");
  the MOSFET switch board and the third ideal diode on plate E18, wired to the rail, with an empty XT60
  for the pack; the BATT button fitted and wired; a fused charger feed lead parked from the mains
  supply's output with its own plug; the switch and screen wiring kept above and clear of the tray.
  Later: cells and pack build, BMS, charger and its Schottky diode, straps and foam. The pack's size
  waits on Tom's power meter reading (run sheet step `power-draw`).
  (Since 25 Dec 2026 a plain **BAT** chip shows the pack's volts from the battery wire, pin 23, and changes nothing.)
  **The battery chip (DECIDED by Tom 13 Dec 2026, build it when the battery goes in, not before):** a chip in
  the top bar of every screen beside the health and clock chips, showing the battery's percent and time left,
  amber at about 20% and red at about 10%, and whether mains is in and the pack is charging. The figures come
  from the BMS (a JBD with a UART port; its protocol is open) through a USB serial lead (CP2102) on the W1,
  read on a background thread, never the audio thread; mains is also known from the power sense wire. Follow
  the health chip's pattern (`docs/health-warning.md`): a report line, a self-test part against a pretend
  BMS, and no battery found = no chip, nothing opened. Detail: the design doc's Power
  section, the parts list's "Ready for battery" and "Battery inside: fit LATER" groups, and
  `rev-c/README.txt`.
- **The starter manual** (`docs/starter-manual.md`) is a first chapter and outlines.
- **The name is a trial: Black Box** (27 Dec 2026, may change). A name is a label swap; ids and file names stay.

## If you are short on usage

- Run one part's checks, not the whole self-test, while working; let CI run everything.
- Read the one guide for the part, not the whole of `CLAUDE.md` again (it is already loaded).
- One pull request per sitting, with the docs in it.
- If a change lands in "Where to slow down" and is more than a few lines, tell Tom plainly that
  it is a bigger job than a tweak and what the risk is, before starting.
- **If you are Claude Code on the W1 itself:** you are on the gig computer. Change code in `~/gig-rig-code` on a
  branch and let CI build it; the rig only ever runs a numbered release fetched by `linux/update.sh`, never
  something built by hand there. `CLAUDE.md`, "The rig computer", says what may not be done while Tom might be
  playing; section 6b above is the routine.
- **Keep project memory small and true:** its index (`MEMORY.md`) is kept under 12 KB, one line a topic. Update the one line and the one
  file for the part you touched; say "confirmed published" for a build only after reading the release.
