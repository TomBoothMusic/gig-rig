# The effects: how they are built, and how to add one

Written 23 November 2026 with the first batch (drives, the Bass9 copy, the amp capture);
the compressor and graphic EQ came on 24 November 2026, the time effects that night, and the
acoustic, vocal and bass batch (reverbs, flanger, Uni-Vibe, channel EQ, acoustic body, response
files, the vocal harmony, the test take) on 25 November 2026.
For a future Claude session: read this, then `CLAUDE.md` "Adding an effect", then the code.

## Where things are

| What | File |
|---|---|
| The interface every effect follows | `src/effects/Effect.h` |
| The list of effects (the registry) | `src/effects/Registry.cpp` |
| A row of effects, with click-free changes | `src/effects/Chain.h` |
| Checks every effect must pass (self-test) | `src/effects/EffectChecks.cpp` |
| Oversampling for clipping stages | `src/effects/Oversampler.h` |
| Clipping curves shared by the drives | `src/effects/Shapers.h` |
| Delay lines, an LFO, note values | `src/effects/DelayLine.h` |
| Running part of an effect at half the rate (48 kHz inside 96 kHz) | `src/effects/HalfRate.h` |
| Response files: WAV in and out, resampling, making one from a capture | `src/effects/ir/IrTools.*` |
| One folder per effect | `src/effects/<id>/` |
| A made-up guitar for checks of anything that follows pitch | `src/effects/bass9/PlayedGuitar.h` |
| The engine side: chains on sockets, returns, A/B, level match, Capture, amp capture, the test take | `src/EffectsRack.*` |
| The Effects and Amp capture tabs | `src/EffectsPanel.*` |
| The responses folder, the response maker's wording, the starter presets | `src/Responses.*` |
| Starter presets built into the app | `resources/presets/` |
| Checks of the rack inside the engine | `src/EffectsSelfTest.cpp` |

The effect code in `src/effects/` is plain C++ (no JUCE), so it can be built and tested on
its own in seconds:

```
cd src/effects
g++ -O2 -std=c++20 -I. test-main.cpp Effect.cpp Chain.cpp Registry.cpp EffectChecks.cpp */*.cpp
```

with a `test-main.cpp` that calls `gigrig::fx::runEffectChecks` and prints each line (see the
bottom of this file).

## How sound flows

```
input socket --> chain (effect 1 -> effect 2 -> ...) --> chain level --> Listen (effects / dry / reference)
                                                                              |
                                                       +----------------------+-------------------+
                                                       v                                          v
                                          return (or pair) to the mixer          the looper, in place of a socket
```

- Up to 4 chains (`EffectsRack::numChains`), each on its own socket.
- The looper hears the chain's output in place of its own socket (or another socket, or
  not at all), so effects are baked into loops, as the design doc decides.
- The Effects tab starts switched off; then the looper hears the raw inputs exactly as before.
- A chain switched off or on (the Effects tab, a song, a foot switch) glides over 10 ms and starts clean: its effects are
  cleared before its first block, so a delay never replays the repeats it held when it was switched off (17 Dec 2026,
  `onGain` in `EffectsRack::process`; checks in part `stomps`). A chain that is simply on is untouched by it.
- A switch job that lasts as long as the foot is down (whammy, wah, delay throw, harmony, pedal toe) is ended by the
  release of the switch that started it, whatever that switch's rows say by then (`startHold`, `endHolds`): a song
  may load under a held foot.
- On the CQ12T only sockets 1 to 10 can feed a chain: USB channels 11 to 16 carry the mixer's
  own outputs and would howl. A feedback guard also switches a chain off if its output sits
  at full level for a quarter of a second.

## The rules (enforced by the self-test where possible)

1. **One effect, one folder**: `src/effects/<id>/` with the DSP and, if useful, its own checks.
   It must not reach into other effects or the engine.
2. **The interface** (`Effect.h`): add settings in the constructor with `addParam`, `addToggle`
   or `addChoice`; build filters in `onPrepare`; clear memory in `onReset`; process in
   `processChunk` (at most 16 samples at a time, in place, 1 or 2 channels; an effect whose work costs less in one long piece, as the amp model's does, overrides `pieceSize()` to be handed more at once, and must then glide its own settings across the piece).
   To time the amp model block by block as the rig runs it (a developer's tool, not a check):
   `GIGRIG_AMP_BENCH_MODEL=<a .nam file> GIGRIG_SELFTEST_ONLY=ampbench` in front of the self-test line. Read settings
   with `value(i)`: it glides, so knobs never click. Recalculate coefficients when
   `anyChanged()` is true.
3. **Audio thread rules**: in `processChunk` and `onReset`, no memory allocation (no
   `std::vector` growth, no `std::string` building), no locks, no files, no logging.
4. **Ids never change**: the effect id and every setting id are saved in presets and, later,
   songs. To change one, add a new setting and leave the old one alone.
5. **Knobs like the pedal**: 0 to 10 for pedal knobs, dB for levels. Defaults roughly as loud
   as the dry signal (checked to within 9 dB), so A/B starts fair.
6. **Latency**: if the effect delays the sound (oversampling, look-ahead), say so in
   `latencySamples()`; the self-test checks it against a pick-like burst.
7. **CPU**: `cpuBudgetPercent()` is the most of one 64-sample block at 96 kHz the effect may
   use on the build machine (5% unless it says otherwise; the Bass9 copy has 20%).
8. **Every setting comes back** (28 Dec 2026, `comesBackChecks` in `EffectChecks.cpp`): while a note plays, every setting
   of the effect is taken from one end to the other and back, slowly and then fast, **with no reset in between**; once every
   setting is where it started, the effect must sound as one that was never touched (the whole sound within 3 dB, what it
   adds within 6 dB). The older jump check resets the effect between settings, so a setting that leaves the effect stuck
   went through it unseen: the classic reverb went silent for good at its second change of program on build 733, and this
   check is what found it. A state machine inside an effect (a fade, a clearing, a program change) is what it guards.
   To run one effect's checks alone: `GIGRIG_SELFTEST_ONLY=effects GIGRIG_EFFECT=<id>` in front of the self-test line.

## Adding an effect, step by step

1. Make `src/effects/<id>/<Name>.h` and `.cpp`. Copy `boost/CleanBoost.*` (simplest) or
   `tubescreamer/TubeScreamer.*` (with oversampling) as the starting point.
2. In `src/effects/Registry.cpp`: include the header and add one line to the list:
   `{ "<id>", "<Name on screen>", "<Group>", "<one plain sentence>", [] { return std::make_unique<Name>(); }, <checks or {}> },`
   **A studio reverb or delay ends its line with one more word, `"Reverb"` or `"Delay"`** (after the checks; 28 Dec 2026;
   not a stomp box: Tom keeps those in the chains, and the spring's word is `"Kept"`, still loaded but not offered). That
   word alone puts it in the **Type** drop-down of the mixer's four effect slots, under that heading (`docs/mixer.md`, "The
   effect slots"). Such an effect must give only its wet sound with `mix` at 100: the mixer's own check then runs on it.
   A studio modulation unit ends its line with `"Mod"` (the spatial chorus; the pedal chorus was there for a day and is now `"Kept"`): it must also answer the mixer's
   never-saved text word `send` by passing its input whole, so a send carries its voices alone.
3. In `CMakeLists.txt`: add `src/effects/<id>/<Name>.cpp` under the effects list.
4. Build and run the self-test (see the README, "For developers"). Every standard check
   runs on the new effect automatically: no broken numbers on silence, noise, a sweep and
   every setting jumping between its ends; no sound from silence; sound from sound; no
   clicks when settings jump or it is switched on and off; latency told truthfully; CPU
   inside its budget.
5. If the effect has a character worth guarding (the Tube Screamer's mid hump, the Bass9's
   octave), add checks for it in a `<id>/<Name>Checks.cpp` and point the registry line at them.
   **Anything that follows pitch or splits the sound into bands must also be checked on a
   played instrument, not only on test tones** (see "The bass, reworked" below for why, and
   for a made-up guitar to borrow).
6. Give it a face on the phone and board screen: one entry in `FACES` in `remote/gear.js`
   (copy the nearest look; docs/remote.md, "The gear faces"). Without one it shows sliders.
   Generic words only on the face, never a maker's name.
   And a picture for the footswitch screens: one `picture (...)` in `tools/make_gear_art.py`,
   added at the end of the list, drawn like that face (docs/switch-screens.md, "The gear
   pictures"). The self-test fails without one. Tom sees it on the board after loading the
   controller program again (`linux/teensy-load.sh`).
7. Open a PR. CI must be green. Tom tries it on the laptop or on the rig with
   `linux/install.sh --version <build>` between gigs; `linux/rollback.sh` goes back.
8. Keep the design doc's effects list in step.

## Meters, and moving filters without clicks

- An effect with a meter (the gate's and compressor's gain reduction) returns true from
  `hasMeter()` and calls `setMeter()` from the audio thread; the Effects tab shows it as
  "Turning down by:". Gain reduction is negative dB.
- Changing a resonant filter's coefficients quickly can click (the graphic EQ's first version
  failed the "jumping a slider" check at 200 Hz). The EQ (`src/effects/eq/`) avoids it by
  keeping each band a fixed band-pass filter and only changing how much of it is added or
  taken away, as the GE-7's own circuit does. Use the same idea for any EQ-like effect.
- The compressor (`src/effects/comp/`) has no look-ahead, so its latency is 0. Ids: `comp`
  (`input`, `output`, `attack`, `release`, `ratio`, `mix`, `listencut`, `circuit`) and `eq` (`b100` ... `b6k4`, `level`).


## Time effects and the song's tempo

- `src/effects/DelayLine.h`: the delay line (cubic interpolation, `read(0)` is the sample just
  written), a sine LFO, and the note values a synced delay offers (`sync::names`, `sync::seconds`).
- An effect reads the song's tempo with `tempo()` (0 = unknown). The engine sets it every block:
  the looper's tempo once a loop has set it, else the last tap tempo (`EffectsRack::tap`, also a
  pedal action), else 0. A synced delay with no tempo uses its own Time knob.
- Delay time changes: the digital delay crossfades between the old and new tap in 40 ms (no
  pitch bend); the analog and tape delays glide the read point at most 25% off real time (a
  musical pitch bend, and it keeps the "no clicks" check happy). Their `time` setting has
  `smoothingMs` 0 because they handle it themselves.
- Ids: `analogdelay`, `digitaldelay`, `tapedelay`, `spring`, `tremolo` (retired 30 Dec 2026: see "The amp's Vibrato, from the
  circuit" and "The tremolo pedal, from the circuit"), `vibrato`, `chorus`.
  Vibrato reports its shortest delay (0.5 ms) and only ever wobbles later than that.
- **The vibrato's Rise Time** (`rise`, 30 Dec 2026, from the original's panel and specification: 150 ms to 5 s; ours 0 to
  5 s, 0 to start): after the pedal is switched on the wobble grows from nothing to its full depth in that time, in a
  straight line (the shape of the rise is our assumption). **0 is the vibrato of every build before, sample for sample**, and a
  rise once grown is the vibrato without it (checks in `modulationChecks`, `EffectChecks.cpp`). The chain tells an effect it was
  switched on through `Effect::switchedOn` (at the start of the fade-in, never at a fresh build or a song load); only the vibrato
  uses it. The original's Mode switch (Unlatch, Bypass, Latch: how its foot switch behaves) is not copied, and Speed now reaches
  the original's 15 Hz: see "The vibrato, from the pedal's own figures" below.
- **The noise gate's Mode** (Reduction or Mute on the original) is not copied: in Mute mode the original's "off" still reduces,
  which the rig's on and off switch cannot do. Its Depth (ours) is on the strip under the face.
- Switching a slot off fades it out in 10 ms, so its delay or reverb tail stops.
- When the whole chain changes (a song or preset loads), tails ring out instead (25 Nov 2026,
  `docs/songs.md`, "Tails ring out"). **A new delay or reverb must add
  `bool hasTail() const noexcept override { return true; }`** and be added to the list in
  `src/SongSelfTest.cpp` that checks which effects say so.

## The whammy (pitch bending)

- `src/effects/whammy/`, id `whammy`: settings `mode` (a choice; **only ever add modes to the
  end**, presets save the number), `pedal` (0 heel to 100 toe), `glide` (ms for a full sweep;
  the effect moves the pedal itself, per sample, so both have `smoothingMs` 0) and `mix`.
- Method: the guitar is written to a ring buffer and read back at the pitch ratio. A read
  point that runs out hops by 11 to 28 ms; `findHop` picks the hop that best lines the waves
  up (a quick search on a copy thinned to about 8 kHz, then to the sample on the real buffer)
  and the two read points are faded across. That is why single notes are clean and chords warble.
- At true pitch (heel in a Whammy mode) it fades to a read with no delay, so its latency is 0
  and the output is the input to the sample. While bending the delay is 2 to about 45 ms.
- The first expression-pedal effect. Until there is a real pedal, `EffectsRack::bendWhammy`
  (pedal action 3, "whammy bend while held") moves `pedal` to 100 on a press and 0 on release.
  A real expression pedal should set `pedal` the same way; the wah copies this pattern.

## The wah

- `src/effects/wah/`, id `wah`, group "Filter": settings `pedal` (0 heel to 100 toe), `heel`
  and `toe` (Hz: where the sweep starts and ends), `q`, `depth` (dB the peak stands above the
  body), `level` and `glide` ("Sweep time", ms for a full sweep). Like the whammy, the effect
  moves the pedal itself per sample, so `pedal` and `glide` have `smoothingMs` 0.
- Method: two state-variable filters at the same frequency, which is
  `heel * (toe / heel) ^ pedal` (equal musical steps). One is a band-pass fed with the guitar
  times 1/Q, so its top is always 1 and Q only changes its width; the other is a gentle
  low-pass for the body under the peak. Output = peak gain x band-pass + body gain x low-pass,
  with peak above body = `depth`. Feed the 1/Q in, not out: scaling the output makes a swell
  when Q drops quickly (the no-click check caught it).
- Voiced from the usual Cry Baby figures (about 400 Hz to 2.2 kHz), not from a measurement of
  Tom's own GCB95F. If he wants it closer, the Amp capture tab can measure his pedal at a few
  treadle positions as response files, and the defaults can be set from those.
- `EffectsRack::sweepWah` (pedal action 6, "wah sweep while held") moves `pedal` to 100 on a
  press and 0 on release, sharing `rockPedal` with the whammy. A real expression pedal should
  set `pedal` directly; the toe switch is the slot's on/off.

## The volume pedal (26 November 2026)

- `src/effects/volume/`, id `volume`, group "Utility": settings `pedal` (0 heel to 100 toe),
  `heel` (the heel's level in dB; -80 is silence) and `reverse` (heel loud, toe silent).
- It is an effect so that it can sit anywhere in a chain. Between the drives and the amp it
  cleans the amp up as it turns down, and wherever it sits it is before the looper, the mixer
  and the direct outs.
- The travel follows the ear (level = position to the power 2.5), and the level glides per
  sample, so a swell never zips.
- `curve` (**Travel**) chooses how the level follows the pedal: `Volume pedal` (the ear's
  curve above) or `Blend (even loudness)`, a quarter of a sine. With the blend travel on both
  pedals of a blend, one rises as the other falls and their loudness together stays the same
  all the way (each is 3 dB down in the middle). Checked in `VolumePedal.cpp`.
- **The blend.** Tom's one pedal fades between the acoustic and the electric: the electric
  chain has a volume pedal as it is, the acoustic chain has one with `reverse` on.
  `EffectsRack::moveExpressionPedal` is where the pedal arrives (the Effects tab calls it
  when either Pedal slider moves; a real expression pedal should call the same thing). With
  the toe switch off it moves the `pedal` of every volume pedal in every chain.
- **A switch as the pedal** (pedal action 90, `EffectsRack::actionPedalToe`, the words `pedal toe` in a
  song file): while the switch is held the expression pedal is at the toe, and at the heel when let
  go (`moveExpressionPedal`). For testing until there is a real pedal.
- **The toe switch** (`EffectsRack::toeSwitch`, pedal action 9, the words `toe switch` in a
  song file; Tom's stand-in is CTL4). On: every volume pedal goes to toe down (electric full,
  the reversed acoustic silent), the first `wah` or `whammy` in the switch's chain is switched
  on, and the expression pedal now moves that effect's `pedal` instead of the blend. Off: the
  effect is switched off and the blend goes back to where the pedal was. A chain with no wah
  or whammy still gets the electric-full, acoustic-muted part. A new expression effect joins
  by being added to `expressionSlot` in `EffectsRack.cpp`.

## The BASS switch (18 December 2026)

Tom, 18 Dec 2026: "I'll always have a bass switch ... make it a solid thing that's always there", in the same place as on
the RC-600 (row 2, **SW 7**, which the RC-600 calls CTL3). Not tried on Tom's guitar until he says so.

- **What a press does.** SW 7 in every song is the BASS switch. A press mutes the guitar chains and brings the bass chain in;
  a second press puts the guitars back and the bass out. The vocal and any other chain are never touched. Each chain glides
  in or out over 10 ms, so there is no click. A song load always starts with the bass out.
- **The bass chain switched on by hand** (Tom, 19 Dec 2026): the bass chain's own on/off switch works like any other chain's.
  Switched on, the bass is heard whether BASS is pressed or not, and the guitars are left as they are; BASS still mutes and
  brings back the guitars. This is the way to find a fault when the chains are not as a song should have left them. The report's
  BASS SWITCH part says when the chain is on by hand. For the switch alone to bring the bass in, the bass chain stays switched
  off, which is how Tom's rig is set. (Until that day the bass chain was silent unless BASS was pressed, switched on or not.)
- **Which chain is which** (`src/BassSwitch.h`, plain logic with its checks in `src/BassSwitchSelfTest.cpp`, part `bass`):
  the bass chain is the one picked on the switch's page, or else the first chain called "Bass", or else the first with the
  Bass9 copy in it, or else the first with the chord bass. The guitars are chains whose name says electric, acoustic or
  guitar, and any chain on the bass chain's input socket (not a vocal). Nothing to set for Tom's four chains.
- **The pedal brings one guitar back** (Tom: Livin' on a Prayer). While the bass plays, the expression pedal no longer moves
  the blend: it is the level of ONE guitar over the bass, heel nothing, toe full, on the volume pedal's curve. Which guitar
  is a setting on the switch's page (**Pedal**: Auto = the Electric, None, or a chain). While the bass plays the pedal moves
  that chain's own volume pedals and no other (since the second fix of 18 Dec 2026, below); the other guitars' volume pedals stay
  where they were, and when the bass goes out they jump straight to where the pedal stands (they are silent at that moment) and
  the pedal is the blend again, where the foot left it. A chosen guitar with no volume pedal, or with a reversed one, is brought
  in by the switch's own level on the volume pedal's curve instead. **The guitar starts where the pedal sits** (Tom, 18 Dec 2026): press BASS with the pedal half
  way down and the guitar is half way over the bass at once; a pedal never moved since the start counts as the heel (bass alone). The toe switch, when it is on, keeps the pedal for the wah as before.
- **How it works inside.** The BASS switch never switches chains on or off: each chain has a level (`ChainSlot::bassTarget`, glided per sample in `EffectsRack::process`)
  that silences its sound AND what it feeds the looper and the mixer. The bass chain is made to run while the bass plays, even
  though it is switched off. **Not pressed, the switch must change no sample** (a check). **A guitar the switch holds silent is
  fed silence** (anything under -80 dB counts as silent), so nothing it is not heard playing builds up inside it; when it comes
  back its delays and reverbs start from fresh. **The pedal's guitar keeps its own volume pedals under the switch**, so every effect
  after them, Tom's amp model included, hears exactly what is heard. History, both found on the W1: build 550 let the electric's
  reverb, filled unheard, ring out at the heel; build 567 still popped there (-32 dB over 50 ms) because the electric's volume
  pedals were held at full under the switch and its level cut after the chain: the amp model played out the last of the guitar it
  had been fed, and the volume pedals came down over their own 30 ms while the level rose in 10 ms. A check plays Tom's Dream '65
  Break Up capture through it.
- **A song's own CTL3 rows rest** while the switch is on (the report and the Switches page say so); with the switch off on its
  page (`bass.switch=0`) they work as before. Tom's old Default sounds did the bass with three CTL3 rows (chain on/off): the
  first start with the switch puts those chains back to guitars on, bass off, once, so SW 7 starts from the guitars.
- **Saved** in the effects' memory file, `effects-rack.txt`: `bass.switch=1|0`, `bass.chain=auto|1..4`,
  `bass.blend=auto|none|1..4` (on Tom's disk: never rename). Report: "BASS SWITCH (SW 7, CTL3 on the RC-600): ...".
- **The page.** The Switches screen draws SW 7 as an orange **BASS** tile (**On** while the bass plays). Its page: **Bass chain**,
  **Pedal**, a **Now** button (the same as a foot on it) and **Switch**: **BASS** / **Off**. Orders `fx.bass`, `fx.bassSetup`.
- **A soundcheck** notes a press like any other switch and puts the bass back where it stood at the start of the recording.

### A chain switched off is silent (18 December 2026)

Until 18 December 2026 a chain switched off passed its socket on, dry, to the looper and the mixer (the way an effects chain bypass
works). Tom switches chains off with his feet to SILENCE them, so since 18 December 2026 **a chain switched off is silent to
its return, the looper and the mixer**, gliding out and in over 10 ms with no click. This is every chain, the vocal too: a
vocal chain switched off mutes the vocal. Two chains on one socket: the socket is silent only when both are off. The bass
chain playing under the BASS switch still feeds its socket. Checks in `src/BassSwitchSelfTest.cpp` (part `bass`).
Once faded out, a chain runs a quarter of a second more on silence, unheard, so its amp model, delays and reverbs are not left
holding the last of the note (an amp model remembers about 85 ms: before this a chain with one, switched off mid-note and on again
later, played the old note back); switched on again, only its delays and reverbs are started afresh, never an amp model, compressor
or gate.

**The Bass chain on socket 9** (Tom's CQ-era routing: the Bass chain hands its sound to the looper and the mixer on socket 9,
so it has its own mixer channel). On the Scarlett socket 9 is the Loopback, which the rig hears as silence, but that silence is
put in where the sockets come in, BEFORE the chains: the Bass chain's own sound on socket 9 reaches the looper and the Bass mixer
channel as before (a check). No Loopback warning is given for a channel a chain plays into. **With the mixer on, the bass is heard
live only through a mixer channel that is switched on on that socket**: the rig warns when the BASS switch is on and there is none
("BASS switch: ... heard only in loops", on every screen and in the report; found on the W1 with an act whose Bass channel was off).

## The studio-style blocks (26 November 2026)

Five ordinary effects (group "Studio") built for the mixer's channels and outputs, and offered
in the Effects tab too. None adds delay.

| Id | Folder | What | Settings |
|---|---|---|---|
| `la2a` | `src/effects/la2a/` | LA-2A style optical leveller: slow, programme-dependent release | `reduction`, `gain`, `mode` (Compress, Limit), `listencut` |
| `warmth` | `src/effects/warmth/` | Valve-desk colour with the loudness held steady as Drive rises. Offered nowhere since 28 Dec 2026 (the saturator took its place on the channels); kept so a saved chain loads | `drive`, `colour`, `level`, `mix` |
| `enhancer` | `src/effects/enhancer/` | Source enhancer made as the well-known live rack unit from its manual (see "The source enhancer, from the manual"): turns a microphone down by a set depth between phrases, never shut | `threshold`, `depth`, `time` (A to F), `mode` (RMS, Peak), `listen` |
| `tape` | `src/effects/tape/` | Tape machine: soft squeeze on peaks, head bump, softer top | `drive`, `speed` (7.5, 15, 30), `level` |
| `sat` | `src/effects/sat/` | The saturator: seven kinds of analog saturation on up to three bands (see "The saturator") | `bands`, `xlo`, `xhi`, `punish`, `auto`, `level`, then per band `bNtype`, `bNflav`, `bNdrive`, `bNtone`, `bNlow`, `bNthump`, `bNhigh`, `bNsteep`, `bNdyn`, `bNmix`, `bNout` |
| `buscomp` | `src/effects/buscomp/` | The desk's bus compressor, from its circuit (see "The four compressors against their originals") | `threshold`, `ratio`, `attack`, `release`, `makeup`, `listencut`, `mix`, `automakeup` |

**Every compressor has `listencut`** (label SC HPF, 4 Dec 2026): a 12 dB an octave low cut on what it
listens to, never on the sound, 20 Hz (shown as Off, and then not there at all) to 500 Hz. One helper
adds it, `Effect::addListenCut`, and one small struct does it, `ListenCut` (both in `Effect.h`): a new
compressor uses those two, and `listenCutChecks` in `EffectChecks.cpp` then holds it to the same checks
(add it to that function's list, which fails the build if a compressor is left out). `comp`, `la2a` and
the mixer's `mixcomp` and `buscomp` all start at Off (`buscomp` started at 60 Hz until 5 Dec 2026, Tom's decision); `buscomp` keeps its gentler 6 dB filter.

Each has its own character checks beside the standard ones. In the mixer, `enhancer`, `sat` and `la2a`
sit on every channel and `buscomp` and `sat` on every output (`docs/mixer.md`).

## The mixer's own blocks

`src/effects/mixer/` holds the EQ, compressor, notches, limiter, speaker delay and wet filter
the mixer uses (see `docs/mixer.md`). They follow `Effect.h` and pass the standard checks,
but are registered in `mixerEffectTypes()`, not `effectTypes()`, so the Effects tab does not
offer them and pedal-style effects stay out of the mixer.

## The acoustic, vocal and bass batch (25 November 2026)

Ids: `plate`, `room`, `flanger`, `univibe`, `peq`, `body`, `ir`, `harmony`. Each folder's header
says how its effect works; the points a future session needs:

- **Where they belong.** Tom decided (25 Nov 2026) that vocal delays and reverbs live in the
  mixer stage after the looper, and the harmony before the looper. `plate` and `room` (and the
  delays) are ordinary effects here so he can hear them now; the mixer stage reuses the same
  classes on its sends. Keep them free of anything chain-specific.
- **`plate`** is Dattorro's plate (lengths scaled from 29761 Hz), `room` an 8-line feedback
  delay network with a Householder mix. Both add the wet to the untouched dry, so Reverb at 0
  is exactly the input. Their checks measure the ring time (5 to 35 dB down, times two).
- **`peq`** uses state-variable filters (Simper's), which stay stable while their settings
  glide. HPF (the low cut) at 20 Hz and LPF (the high cut) at 20 kHz move right out of the audible range ("off").
- **`body`** is Claude's own voicing of a BodyRez-style effect: fixed band-passes blended in
  and out (GE-7 style, so the knob never clicks) and a squeeze of the 2 kHz region on hard
  playing. It is not a measured copy. The measured copy is a response file:
- **`ir`** plays a response file ("impulse response"): up to 4096 points at 48 kHz (85 ms),
  a plain sum of products run through `HalfRate` at 96 kHz. Text setting `file` = a name in
  `Documents/GigRig/Responses` (set with `ResponsePlayer::setFolder`, done in
  `responses::setUp`) or a full path. Files at other rates are converted on load with
  `ir::resampleResponse` (a response's points scale with the rate; plain audio does not).
- **Making a response file.** The Amp capture tab's tick box "This is a tone-only pedal" (or
  the button beside it, or `GigRig --make-response <capture.wav> <response.wav>`) runs
  `ir::makeResponse` on a capture: it finds the delay by cross-correlation, averages the
  response over the whole recording (Welch's method, H1), fades out where the test sound had
  nothing, and writes a level-neutral 48 kHz file plus a .txt saying what it found. "Match" is
  how much of what came back a file can explain; a pedal that compresses scores lower.
- **`harmony`** (first version): a pitch tracker (McLeod's normalised difference on a
  decimated, low-passed copy) and PSOLA grains two periods long, so formants stay put. `Key`
  is a major key (shown with its relative minor), `Voice` a number of scale steps, and
  `Harmony::interval()` turns the sung note into semitones. The lead passes untouched with no
  delay; the harmony sings about 24 ms behind (two periods of 85 Hz). It is checked on a
  synthetic vowel only: **Tom's voice is the real test**, and his findings should drive the
  next version (tracking on real consonants and breath, guitar spill, grain artefacts).
  Planned control (design doc): hold the harmony switch and turn the song encoder to change
  key, the key shown on the switch's screen.
  A **second voice** (26 Nov 2026): settings `voice2` (a list that starts with Off, then the
  same choices as `voice`) and `level2`. Both voices share the tracker, the key and the pulse
  marks; each has its own grains (`Harmony::Part`). Never put two harmony effects in a row for
  this: the second would hear the lead and the first harmony mixed.
  **Only while a switch is held** (26 Nov 2026, Tom: "it will always be done by holding a
  switch"): choice setting `hold`: 0 Off (always sings), 1 Ready (silent, still tracking),
  2 Singing. `EffectsRack::holdHarmony` (pedal action 8, "harmony while held", `harmony` in a
  song file) sets it to 2 on the press and 1 on the release, and switches the effect on first if
  the song left it off. The harmony opens in 10 ms and closes in 60. Songs are saved with the
  key set and the harmony switched off; the first press wakes it.
- **`HalfRate`** has a few samples of delay at 96 kHz (measured at prepare and reported). Its
  half-band filters are not linear-phase, so "the dry sound, late" is only true of level, not
  sample for sample.

## The bass, reworked (25 November 2026)

Tom's first real test of the `bass9` effect (build 70, raw electric straight into the mixer):
he liked the tone but heard "clicky artifacts the whole time" and "static noise", less at a
slow Tracking speed. Every check passed, because every check used plain tones.

**Cause.** The first version split the guitar into 33 overlapping filters, halved each one's
phase, and kept neighbouring filters the same way up by flipping one in a single sample
whenever the two agreed for a moment. On a real guitar (stiff strings, harmonics beating,
hiss) that agreement comes and goes, so filters flipped at full level many times a second:
about 8 ticks a second on Tom's take, 100 a second on the made-up guitar with his compressor
and drive. Filters that heard two harmonics at once also came out as noise.

**What `BassMachine` does now** (the header has the full story):

- The bank runs at about 12 kHz (every 8th sample at 96 kHz; four running averages on the
  way in, a straight line and one more average on the way out), about 170 bands from 70 Hz
  to 4.4 kHz. It costs about 6% of a block, down from 11%.
- Each band works out where its tone sits (the smoothed turn of its arrow against its own
  centre) and how steady that is. A tone is spoken for only by the one or two bands nearest
  to it, with the filter's loss and lag at that pitch taken out, so the level is the same at
  every pitch. An unsteady band (two tones, or hiss) is turned down.
- A band that has to turn over is always the quieter of the pair and fades through zero in
  2 ms. Two octaves down turns a band by quarter turns the same way.
- Higher up the bands stop getting wider at 13 Hz either side, at every Tracking speed, so
  the harmonics of a low E, 82 Hz apart, stay in bands of their own.

Tracking speed trades quick low notes against clean chords, for notes below about 200 Hz: at
0 a low E takes about 50 ms to reach half level, at 0.6 (the default) about 22 ms.

**Checks** (`Bass9Checks.cpp`): a made-up guitar (`played`, `bassLine`: stiff strings, each
harmonic dying at its own rate and beating against a twin, pick click, hiss, hum) through the
bass at three Tracking speeds must leave next to nothing above 6 kHz (a clean octave down of
a guitar below 4.4 kHz has nothing there, so anything there is ticks), a single note must come
out as the note an octave down and little else, and a bend, a vibrato and a slide must not
tick. Borrow `played` for any other effect that follows pitch.

### Second pass the same day: warble, Tone, Drive and string noise

Tom on build 77: no ticks, "so much better", but "a bit of a weird warble" that eased at a
low Tracking speed, Tone and Drive "seem to not really do anything", and it still sounded
like "a normal octave pedal", without the string noise the real Bass9's tone knob brings in.

- **Warble.** The steadiness test compared each band's turn sample by sample with its
  smoothed turn. A strong harmonic a long way off upsets that far more than it upsets the
  band's level (the upset falls only in step with the distance, not its square), so the low
  harmonics of a note made the bands holding its upper harmonics look unsteady. From the 5th
  harmonic up they came out 6 to 20 dB down and wobbling by 3 to 9 dB. Now a lightly smoothed
  turn (`turnQuick`, a third of the band's ring time) is compared with the slow one, and the
  upper bands stay 13 Hz wide at every Tracking speed (they used to widen to 30 Hz). The same
  harmonics now come out within 3 dB and steady to under 1 dB. Check: "the harmonics of a
  dying low E come out at their own level and steady".
- **Tone.** Nothing above 1.2 kHz came out of the octave, so the tone knob had little to
  work on. The bank now reaches 4.4 kHz (2.2 kHz out), and a new setting `brightDb`
  ("String brightness", a lift above 1 kHz, default 9 dB) puts back the octave of top that
  halving a guitar takes away.
- **Drive and Compression** worked against a fixed level near full scale; Tom's raw electric
  peaks 28 dB below that, so the drive never bit and the compressor was only a 9 dB boost.
  Both now work against the playing's own recent peaks (a follower with a 2.5 s release), so
  they do the same at any input level. Compression no longer changes loudness, so **a preset
  saved on build 77 or earlier comes out about 8 dB quieter**: turn Level up. Checks: "Drive
  adds the same grit to a quiet guitar as to a hot one", "Compression evens out ...".
- **Pluck.** The octave takes 20 to 50 ms to ring up, so every note swelled in. A new setting
  `pluck` ("Pluck (string noise)", default 0.5) lets the guitar's own attack above 700 Hz
  through for the first few ms of each note, through the same pickup and tone model, and
  shuts as soon as the top of the guitar's sound settles. Check: "the pluck puts a click on
  the front of each note and nothing of the guitar after it".

New setting ids are added at the END of `BassSettings::ranges()` and of `setIndex`'s list:
the Effects tab hands values across by position. All of this was voiced by measurement on
Tom's take, not by ear and not against the real Bass9: a **Capture** of the real pedal (dry
on the chain's input socket, EFFECT OUT on the Reference socket, Tone fully down, at his
usual setting and fully up) is what would let the tone and string noise be matched properly.

**Still true:** two notes a fourth or closer apart on the low strings cannot be told apart
at a quick Tracking speed, and come out rough (the real Bass9 is a bass-line pedal too).
Nothing above 1.2 kHz comes out of the octave itself; if Tom finds it dull, raise the bank's
top (`highestBandHz`) before reaching for EQ. Tom's take of 25 Nov (raw electric, 96 kHz, in
the project files under `effects/bass-takes/`) is the real-guitar reference: it is far too
big for the repository.

## The chord bass (9 December 2026, rebuilt 10 December, third round 18 December)

Tom's ask: one bass note under strummed chords, "exactly the sound of our current Bass 9
emulation", following only the lowest note of the chord, an octave down. He had tried the
pedal that does this off the shelf and found it synth-like and poor at tracking his guitar.

**The first build failed on his real guitar** (10 Dec 2026, build 389 on the rig computer):
single notes worked, but under a chord every low note of the chord came through, the bass
dropped in and out, and a long held note buzzed. His 58 second take of that sitting (raw
electric, tuned a semitone down, in the project files as `w1-take-2026-12-10-ch3-bass-socket8.wav`)
showed why. On his electric **the lowest note of a chord is 10 to 20 dB weaker than the notes
above it**, so the first note finder's filters heard more of the neighbours than of the note,
its readings wandered, and it let go 66 times and changed note 321 times in that take. The
made-up guitar of the checks has a strong low note and never showed it. The rebuild below was
tuned on that take, and 24 seconds of it are now in the checks (`chordbass/RealTake.h`).

- Effect id `chordbass` ("Chord bass (lowest note)", group Bass), `src/effects/chordbass/`.
  It is two stages: `LowestNote` (`LowestNote.h`) turns the strummed guitar into its lowest
  note alone, and that goes into the Bass9 copy's own `BassMachine`, **unchanged**, so the
  voice is the same code and not a second copy. It is the one effect that reaches into another
  effect's folder, on purpose. `BassMachine` has no chord mode any more: do not add one.
- Settings: every `bass9` setting under the same id, then `low` and `high` (Hz: the lowest and
  highest note it follows; 70 and 160 since the second round, see below. Low is 70 because Tom tunes a semitone down: his low
  string is 77.8 Hz), `floor` (dB: a tone this far under the loudest is not a played note; 24)
  and `hold` (dB: how far the held note must have died from where it was struck before a
  HIGHER note may take the bass; 14), then `pure`, `clean` and `stay` (the second and third rounds, below). New ids go at the END, as for `bass9`. The bass
  settings' own Gate is also the level under which the finder follows nothing (hum, hiss).
- The starter preset **Starter - Chord bass** is this effect with Tom's own bass settings of
  25 November. A copy already on a computer is not written over: there, set Low to 70 by hand.

How it works (the long version is the comments in `LowestNote.h` and `.cpp`). All of it runs
at about 12 kHz inside (averaged down, drawn back up), which is plenty for notes under 1.5 kHz.

1. **`NoteFinder`: one sharp filter per semitone** from 65 to 500 Hz (four stages each, so a
   strong neighbour a semitone or a tone away is far down), each reading the pitch it hears
   and how strongly. It looks about 1,500 times a second.
2. **The lowest tone that is really a note** is taken: between `low` and `high`, within
   `floor` of the loudest, clear of what most filters hold (a pick click rings them all), over
   the bass's Gate, holding still for 12 ms, with something at its octave (a thump has none),
   **struck within the last 150 ms** (a note that has only been ringing on underneath never
   takes the bass when another stops), and not a ghost between two strong notes a tone apart.
3. **It is held.** A lower struck note takes over in about 15 ms. A higher one takes over only
   when the held note has died `hold` dB from its strike (or has sunk under the floor) and the
   new one is clearly louder. The held note is let go only after 60 ms well under the floor.
   So an upstroke that misses the low strings, and a low note much weaker than the chord over
   it, do not move the bass. A held string's pitch may only settle, never slide to another note.
4. **`HarmonicComb` lifts that one note out**: up to 16 narrow filters sitting on the note's
   own harmonics (each pulled onto the real, slightly sharp harmonic), wide for the first 60 ms
   after a strike and then narrow. What comes out is close to that one string alone, and only
   that reaches the bass machine. This replaced the first build's "shut the other bands" mask,
   which was what flickered.

What to expect, measured on Tom's take of 10 December with his own settings: over 24 seconds
and eight chord changes the note is taken up 12 times and let go 7 (was 66 and 321 over the
whole take); the bass from the other notes of a chord is 20 to 30 dB under the low note's
(without the effect it is 10 dB over); no drop-outs while a chord is strummed; nothing at all
from the guitar at rest with its hum; a long held note stays steady until the Gate and then
stops cleanly. **The cost is time: the bass follows a NEW low note about 60 to 100 ms after it
is struck** (the low filters are slow, and waiting is what stops wrong first notes). A chord
strummed again on the same low note has no wait, because the note is held. **Tom has heard
only renders of his take through it, not played through it: that is the run sheet step.**

**Second round, 10 December evening** (Tom on the listening files: "a great improvement", but other chord
notes still in the bass, and "I need it to not play arpeggios": higher picking must not take the bass up).
- **The chord's fifth in the bass was the comb's own doing.** The fifth's second harmonic sits exactly on the
  low note's third, so the comb let it through and the bass machine halved it into the fifth itself (on the
  take only 1 to 4 dB under the bass note). New setting `pure` (percent, 75, after `hold`): the comb's teeth
  that are not the note's own octaves (harmonics 3, 5, 6, 7 ...) are turned down by that much. At 75 the
  fifth is 13 to 20 dB under the bass note on the take. 100 is cleanest and plainest; 0 is the first rebuild.
- **`high` is a ceiling** (160 Hz, just over the D string's open note; until 25 December 2026 a bare effect
  started at 235, see "Fourth round" below): what counts as "the
  loudest note" for the floor is taken only from notes up to `high`, so picking above it neither moves the
  bass nor pushes the held low note under the floor (a check). With no low string ringing the bass is silent.
- A computer that already has the starter preset keeps its old `high` and has no `pure` line (it then
  reads 75): set High to 160 there by hand.

**Third round, 18 December** (Tom, on the second round's files: "another big improvement", tracking much
better, but "a weird high-pitched resonance" in the bass alone; and still owed from the round before: it
must not follow arpeggios or higher picked notes, "it should stay on or around the low note"). Two new
settings, after `pure`. **Not heard by Tom until he says so: he has only the listening files.**
- **`stay` (a switch, on): a string picked on its own above the bass note never takes the bass.** The second
  round moved the bass up to a picked A sharp at 6.75 s of the take, once the low F sharp had died 14 dB.
  With Stay a HIGHER note takes over only when it is the start of something new (`NoteFinder::newChord`):
  it was struck itself, AND either another string that is not one of its own harmonics was struck with it
  (a strum, a new chord), or nothing else is left ringing (a fresh start: a line of single notes is still
  followed up and down), or the held string was stopped by hand (its level fell to under 1 / 2.5 of what it
  was 150 ms before, which a dying string never does). "Struck" is judged on each filter's own level against
  its level a fifth of a second before (1.8 times for a string struck with the note, 1.35 for the note
  itself): **the earlier 30 ms test flaps on a ringing string every time a neighbour is picked, never use it
  for this.** A bass note that only died away is remembered (`diedHz`), so that strings picked out of the
  chord it left ringing are still not a new bass; one that was stopped is forgotten. A lower struck note
  always takes over, as before. One more rule rides on the switch: the note the bass was on less than a
  second ago, before something lower and short-lived took it (an open string brushed on the way to a
  chord), gets the bass back when that dies, with no new strike asked for.
- **`clean` (percent, 80): every harmonic, the octaves too, is held to what the low string alone gives.**
  The resonance was the comb's own doing, like the fifth in round two. The chord's other strings sit on
  the low note's octaves as well (under an F sharp chord the F sharps two and three octaves up, harmonics 4,
  8 and 16 of the low string) and came through 10 to 14 dB stronger than a low string alone makes them:
  halved, a whistle at 370 and 740 Hz in the bass. The note's FIRST harmonic is the one thing only the low
  string makes, so each tooth of the comb is now held to a share of it (`HarmonicComb::tune`, the `own...`
  numbers: the octave +3 dB, harmonic 3 at -6 dB, 5 dB less for each doubling to 8 and 15 dB a doubling
  above; measured on Tom's own single notes). At 80 that is the limit; 100 is 6 dB tighter; each 10 under
  80 allows 3 dB more; **0 is no limit at all, the second round's sound**. The share is of the first
  harmonic's own peak, let down over a second (`own`), so the bass does not drop out when the low string
  dips or is stopped a moment before the others. `pure` still works as it did, on top.
- Measured on the take with his settings, second round against third: under the F sharp chord the chord's
  fifth in the bass 10 dB under the bass note, now 24; the octave three octaves up 5 dB under, now 17 (a
  single note of his: 25); four octaves up 9 under, now 23. The bass note itself is unmoved. The bass is 2
  to 5 dB quieter under a chord than it was, which puts it level with single notes. Through the picked
  F sharp chord at the start of the take the bass stays on the F sharp from the first strike to the last.
- New checks (`ChordBassChecks.cpp`): arpeggios over a strum, from the low string, and through four
  chords; a line of single notes still followed; a strummed chord after an arpeggio; **6.6 seconds more of
  Tom's take, his own arpeggio (`chordbass/RealArpeggio.h`)**; and Clean on his F sharp chord. The "never
  drops out" check judges his B chord to where the low B stops (36.9 s of the take): there the second round
  droned on what the next chord's strings share with a B, and with Clean the bass fades with the string.
- **Stay off and Clean at 0 is the second round**, the way back if either sounds wrong on the day.
- A computer that already has the starter preset has no `clean` or `stay` line and reads 80 and on.
- Listening files of the whole take: project files, `effects/bass-takes/Chord bass round 3 - ...wav`,
  at the same levels as the round 2 files beside them.

Known limits, by nature:
- The other strings' harmonics that fall on the bass note's own (the octave, the fifth's
  second harmonic) are part of the bass that comes out: it is a little richer than one string.
- A low string left ringing at a good level under the next chord IS the lowest note, and the
  bass stays on it until it has died `hold` dB. Damp it, or lower `hold`. **With Stay on, a new chord
  strummed over it takes the bass at once** (Tom's answer, 18 Dec 2026: "I think so yes"): the new low
  note must be struck with at least one other string that is not its own harmonic, must not have been
  sounding before (its filter at twice its level of a fifth of a second before, `strumNew`: at 39.8 s of
  the take Tom strums the upper strings of the same F sharp chord, and the C sharp already ringing in it
  must not take the bass), and the held string itself must not have been struck again. A new chord whose
  low note was already ringing in the old one still waits for `hold`. **Not on Tom's take: nothing in it
  sets this rule off, so it is proven on the made-up guitar only** (one check).
- With Stay on, when the low string has died away and the picking goes on, there is no bass until a low
  note is struck again: it does not move up to keep sounding.
- Two strings picked together over a ringing chord (a pinch) can pass for a strum.
- A very brief wrong first note can still happen at a chord change when a higher string is
  struck well before the low one.
- Today's electric chain was noisy (no DI); the finished rig's instrument input should be
  cleaner. Nothing was tuned to that noise beyond following nothing under the Gate.

Where it goes: in the bass chain, with that chain's Input on the electric's socket (cleanest;
Tom's lean) or the acoustic's. A chain reads its socket before any other chain's volume pedal,
so the bass hears the guitar whatever the blend pedal is doing. **Not built yet, on Tom's word
(9 Dec 2026): the expression pedal as the bass level while the effect is on, with the electric
muted.** He wants to hear the effect on the two raw inputs first and may not need the pedal.
When it is built: it belongs in `EffectsRack` beside `toeSwitch` (the mirror of it: every
volume pedal to the heel, the pedal handed to the bass level), not inside the effect.

Tuning it: the listening knobs are `hold`, `floor`, `high` and the Gate. A bass that jumps up
to a higher note inside a chord wants more `hold` (the held note must
die further first); one that sticks on an old ringing note wants less; one that follows hum
wants a higher Gate; a weak low note it misses wants more `floor`. **Any change to the code is
judged on the real take in the checks first, then by Tom's ears** (`docs/handover.md`, part 2).

**Fourth round, 25 December** (Tom played it on the W1: "90% better", arpeggios much better, but a fair bit of
latency, and it still jumps from the root up to the fifth or third now and then). He recorded a chord take on the
rig (3 minutes, raw input on socket 8); it was measured on the rig with `tools/take_bench` (below), not copied off.
- **The W1 was following notes up to 235 Hz.** Its Bass chain was built without the starter preset, and a chain
  takes a bare effect's value for any setting it does not name; the rig's own copy of Starter - Chord bass is the
  10 December one (the app never writes a starter preset again once it exists). On the take that let it take G#3,
  A3 and A#3 as bass notes. **`high` now starts at 160** (FindSettings' own), which took about a fifth of the note
  changes off the take. The standard checks play this effect a 110 Hz note (`Effect::checkToneHz`).
- **Quicker on a new note, 25 to 45 ms on a single low note.** The finder waits while "something lower is still
  swelling", but the filters just under a note swell with that very note as it rings up, so every new note waited
  60 ms for nothing. Only a filter reading at least a semitone and a half under the note counts now (`lowerApart`).
  The made-up weak-low-string chords and the 10 December take pick the same notes as before.
- **Two combs.** One plays; the other rings up, silent, on the note the finder is about to take, and the two swap
  when it does, so the bass sounds about 12 ms sooner after every decision.
- Tom's rule for root and fifth (25 Dec): root and fifth sounding together, the root only; a fifth picked on its
  own after the root was muted, the fifth.
- **A weak root that has not settled holds the decision** (second commit, the same night). On his take the bass
  often went fifth, then root, a few hundredths of a second apart: the low string was struck first but was still
  ringing up when the fifth had settled. A lower note struck within the last moments and loud enough to count now
  makes the finder wait up to 130 ms for it (`confirmUnsettled`) instead of taking the note above. Checks: a low E
  12, 15 and 18 dB under its fifth and octave gives the E and never the fifth first.
- **`tilt` (dB an octave, 4; after `stay`)**, Tom's idea: the finder judges which notes are loud with notes above
  Low counted down by Tilt for every octave, a taper and not a cut. Only the finder's ears: the bass made is the
  same voice at any Tilt (a check). 0 = as the second commit.
- Measured on his chord take on the rig (one take, 48 kHz, notes only; nobody has listened): quick corrections (a
  note, then a lower one within a quarter of a second) 9 before this round, 4 with the wait, 3 with Tilt 4, 1 with
  Tilt 8. **Tilt 8 is not better:** it held one wrong note (the fifth of an F sharp) for 0.9 s instead of
  correcting it, which scores as one correction fewer and sounds worse. The cost of the wait on that take: one
  0.4 s stretch with no bass (85.4 s) where an F sharp chord was read as a G sharp, then C sharp, and one note 95 ms
  later (67.9 s). Wait median 48 ms, as before.
- A computer whose chain was saved before this round reads Tilt 4 (a missing setting takes the effect's own).
- **Fifth round, `change` (0 to 10, 8 to start since Tom heard it; after `tilt`)**, Tom's idea of 26 December 2026. He heard the
  phone page's files and found build 687 "quite an improvement, more cohesive", but the bass still jumped for a
  few seconds at one spot: strumming a C shape three times a second, his pick caught the open low E on some strums,
  about 10 dB under the chord, and the bass went to E (the 3rd) and back each time. Every existing knob cost more
  than it saved there (High can't help, the E is lower; Floor and Tilt left gaps). His rule: a note picked on
  purpose is strong, one caught by accident is soft, so only a strong lower note should move a settled bass, and
  only while the held note is still ringing (a short gap between chords lets the bass find the next note freely).
  So once the bass has held its note half a second, and while that note still sounds, a lower note takes it
  only if it is no more than 3 dB a step of Change under the held note as it sounds now (10: as loud; 7: 9 dB
  under; 5: 15 dB under). Levels as heard, without Tilt. Higher notes are untouched (Hold and Stay already rule
  them). **Change 0 is the finder of before** (every other check runs there). Checks at Change 7: a low E caught
  10 dB under one strum of a repeated C leaves the bass on C (at 0 the E took it); the low E picked on purpose
  under a C still takes it; a soft chord change from C to G, a third as loud, with no gap and after 80 ms of
  nothing, still takes the G. **On his chord take on the rig** (26 December 2026): Change 5 and 6 change nothing;
  7 removes one short wrong note but not the jumping; 8 (and 9) end the jumping, but with a quarter-second wait
  they also lost a fresh chord's open-A root strummed 0.3 s after the note before (the bass went back up 0.9 s
  later), and 10 missed that root. With the wait at half a second, 8, 9 and 10 do only the good: the jumping and
  the short wrong note go, every other change of note is where Change 0 has it, and the two takes in the checks
  are unchanged. Tom heard 8 on his take ("it sounds great") and made it where Change starts: a song or preset with no
  `change=` line gets 8; 0 is the finder of before. Not played live by Tom until he says so.
- **Sixth round (27 December 2026): quicker, ring on, the octave cure.** Tom's new takes on the W1 (slow strums with gaps,
  fast strums, finger picking, Travis picking, `2026-12-27 03-48-03` and `03-52-38`) showed the bass coming in 90 to
  170 ms late, and **every build since 599 came in at the same moment**: no round had slowed it; slow quiet strums hid
  it. The cause, measured: (1) one clean pluck took 75 to 83 ms, because a note was believed only once its pitch
  reading (which creeps up to pitch over about 60 ms) held still against a 30 ms average of itself, plus about 20 ms
  waiting for the filters under it, which swell on every pick; (2) in fast strumming the new low note is often 19 dB
  under the last chord's ring, so for about 100 ms no filter reads it at all. (2) is not a wait and needs a new way of
  finding the note (being studied). This round cures (1) as far as it safely goes: a first or lower note is believed
  against a 5 ms average (`quickRuns`), a lower note taking over from a HELD one, or a higher one, still needs the
  30 ms test (without it a ringing low string shaken by the next strum snatched the bass back, and 8 of the 35 checks
  failed), a note just taken follows its reading for 100 ms (`settleSeconds`), and the two waits for a lower note are
  30 and 75 ms (were 60 and 150). On the takes, median ms against build 695: fast strums 171 to 136, Travis 114 to 91,
  finger picking 98 to 92, slow strums unchanged (93), one clean pluck 61 to 77 (was 73 to 83); the slowest tenth is
  unchanged; wrong-note time within a few per cent.
  **Ring on** (Tom: the bass rings into the next note, a little damped): when the bass note's string is stopped while
  the guitar still plays, the comb stops listening and plays on at its size of 60 ms before, falling 8 dB over half a
  second, until the next bass note, the same string struck again, the guitar going quiet (never across a silence) or
  3 s. Gaps of 80 ms or more: Travis 8 to 4, fast strums 5 to 1. It changes no note choice.
  **The octave cure** (Tom: a C picked an octave over a ringing low C played the bass note again): the comb's octave
  tooth belongs to the held note, so the octave's attack swelled the bass 5 dB, as a re-strike does. Now every
  harmonic may grow only as its first harmonic grows (`ratio`, `cap`); the first harmonic jumping (the low string
  struck again) frees them for 80 ms. An octave picked over B2 adds 1.0 dB (was 5.3); the low note itself picked
  again still plays again. "Clean holds the upper octaves down" now holds three octaves up under -27 dB outright,
  since Clean off is held down too.
  Travis: the bass stays on the root; the thumb's quick open low string under a ringing root is not found cleanly.
  Tone now glides to a new setting over about 10 ms inside the chord bass (the Bass9 copy's own code untouched): its
  tone filter steps when the knob jumps, and with this round's quieter note starts that step sat just over the
  standard click check. Not heard by Tom on speakers until he says so (his phone has no low end).
  Heard by Tom on car speakers, 27 Dec 2026: "a fairly significant improvement again"; the delay still noticeable.
  **Swell** (Tom, 27 Dec 2026, after hearing 0, 40 and 80 ms on his fast strums and Travis picking; id `swell`, ms,
  0 to 150, starts at **40**, "the best all-rounder"): each new bass note (a new note taken, or the held one struck
  again, `LowestNote::noteBeganAt`) dips out in 3 ms and swells back in along an S-shaped rise over Swell ms, like a
  bass ducked by a kick compressor. A late note then joins softly instead of plucking out of time; in Travis picking
  the bass no longer plucks between the guitar's notes. 80 ms pumped nicely in places but was too slow for anything
  fast. **Swell 0 is the plucked start of before, sample for sample** (a check), and it never changes which note is
  followed. The rise is fixed when the note begins, so turning the knob never jumps the level.
  **Even** (Tom, 27 Dec 2026, after hearing 75% and 100% on car speakers: "I actually think I like the 100% setting the
  best"; id `even`, %, 0 to 100, starts at **100**): in a strum Tom can't choose how hard the low string is hit, so the
  bass jumped 7 to 12 dB from note to note (softest tenth against loudest). Even follows the chosen note's own level
  (30 ms up, 300 ms down) on the comb's output, before the Bass9 copy, and pulls it toward one level (-44 dB, a little
  over the held note's middle level on his fast strums): at 100% the spread is 3 to 5 dB. It never lifts more than
  18 dB, and a lift fades out between 24 and 12 dB over the bass's own gate, so quiet stays quiet. It cuts loud notes
  more than it lifts soft ones, so the bass gets 5 dB back after it (scaled with Even, gliding), the middle of the two
  level matches Tom heard (+7 dB fast strums, +2.5 dB Travis); Level trims the rest. The Bass9 copy's Compress made
  no difference to the spread (it works within a note). **Even 0 is the bass as played, sample for sample** (a check),
  and it never changes which note is followed.
  Also tried on 27 Dec and dropped: the acoustic as the input (no different to Tom's ears, a little slower), both
  guitars mixed (worse: the two sets of strings blur) or two finders side by side (no quicker), and an OC-5-like quick
  start playing every low note until the finder decides (about 80% wrong notes; "jumping around a lot" on fast strums).
  Not built, studied and parked (27 Dec 2026, W1 `~/claude-checks/chordbass-26dec/study-fine/`): a quicker note
  reading by a 40 ms linear-prediction fit of 60 to 180 Hz. It halves the median wait but on Tom's guitar a strum
  often holds a short, real, louder note that is not the bass note (his B to F#: the open G# string loudest for
  0.3 s, the F# unheard under it), so every version played more wrong first notes than build 698.

**The take bench** (`tools/take_bench`, 25 December 2026): `build.sh` builds it with g++ alone, so it runs on the
rig computer, which has no cmake. `bench chord <raw.wav> id=value ...` lists every note the finder takes and its
wait after the strum; `bench snare` (or `features`) lists every onset with how its sound dies and whether, and how
late, a burst came; `strums=a-b,...` counts bursts in stretches with no muted hits; `ingain=` sets the level the
effect hears (Tom's noise snare sits after about 20 dB of chain).

## The noise snare (17 December 2026)

Tom's idea of 11 December 2026: when he slaps the muted strings of the acoustic as a snare (percussive
playing, percussive loops), put a short, quiet burst of white noise under the slap, so it has a little
of a snare's rattle without a snare sample. Subtle on purpose. **Built from his real strumming and
made-up muted hits; not heard by Tom, and not tuned on his own muted hits, until he says so.**

- Effect id `noisesnare` ("Noise snare", group Acoustic), `src/effects/noisesnare/`. Put it in the
  acoustic's chain, **before** any delay or reverb (so the burst gets the same room as the guitar) and
  before or after the EQ to taste. The starter preset **Starter - Noise snare** is the effect alone:
  add it to the chain already there.
- **The guitar itself is never touched.** It passes through sample for sample and with no delay; the
  burst is only added on top, and a strum, a picked note or a ringing chord adds nothing at all.
- **How a muted hit is told from a strum** (`noisesnare::MutedHits`, the hard part): by how the sound
  dies. A slap and a hard strum start alike, so nothing can be known at the first sample. The finder
  measures the strength of the strings' part of the sound (400 Hz to 5 kHz), averaged over 13 ms, and
  after every jump of 3 dB or more it watches for up to 40 ms past the strongest moment. If the
  strength falls by the "drop" Sens sets (5 to 13 dB, 8.2 dB as it starts) **and** the whole sound
  from 70 Hz up falls by half as many dB, the hit was muted and the burst starts.
- **Why 13 ms, and why the burst is late.** A low string's sound above 400 Hz is a row of pulses, one
  per swing of the string, 13 ms apart on Tom's low string (he tunes a semitone down). Anything
  quicker takes the gap between two pulses for the sound dying: a first version with a 5 ms follower
  put 28 bursts into Tom's strumming take. So the burst starts **about 20 to 30 ms after the slap**,
  sooner the deader the slap. That is the price of never adding noise to a strum. If Tom hears it as
  a flam, the ways on are a softer fade-in or a longer Decay (so it reads as the rattle after the
  hit), not a quicker finder.
- **Why the whole sound must fall too.** On Tom's electric takes a low note played hard has a bright
  start that dies as fast as a muted hit while the note rings on underneath. Without the second
  test those notes got bursts.
- **A slap that stops a ringing chord** counts: the jump is measured from the quietest moment just
  before it, not from an average. **A chord choked a moment after it was struck** does not: by then
  the watch is over, and what comes next is measured from where the watch ended.
- **On Tom's own muted hits** (his take of 26 December 2026, measured on the rig with the take bench): his slaps
  ring for 30 to 40 ms in the strings' part before they die, so the burst comes about 50 ms after the slap
  (median), not 20 to 30. A shorter average is no way out: at 11 ms and 9 ms the 10 December strumming got 11
  and 30 bursts against 7. About one hit in ten was missed, most of them a slap that came just after a small
  noise (a pick's tick) whose watch was then given up as a slow rake before the slap had died. Watching afresh
  from such a slap caught a few more but made many bursts later and took a chord choked 120 ms after its strum
  for a hit (a check), so it was left out: the next round needs the take itself, not numbers from the rig.
- **Fast** (Tom, 26 December 2026: two modes, one left on that never touches chords, one switched on for the
  bars he plays the guitar as a snare drum while looping). Fast on swaps in `noisesnare::FastHits`, which does
  not wait to hear the hit die: it fires the moment the strings' part (400 Hz to 5 kHz) jumps nearly 10 dB over
  where it lately sat (a level that rises over 12 ms and falls over 40 ms, so it never sinks into the dips between
  a ringing string's pulses: the first try, falling at once, fired about eleven times a second through every strum
  on Tom's take) and the hit has reached Thresh, so the burst starts within a millisecond or two of the
  slap (3 ms for a hit right at Thresh). For its first 20 ms (6 ms on the first try left most of his hits too quiet) the burst keeps rising to the hit's loudest so far,
  so a hand landing across the strings sets the burst by how hard it landed. Then it hears nothing for **Gap**
  (60 ms to start: on Tom's take the shortest with no double bursts; 30 ms gave 9, his closest muted hits were
  130 ms apart): a hand rolled slowly across the strings, or a hit's own rattle, makes one burst, not one a
  string (the kick pad's bounce guard, longer). **It fires on strums and picked notes too**: that is the price,
  and why it is a switch. Fast off is the finder above, sample for sample, whatever Gap says (a check). Checks:
  the eight made-up hits each start their burst within 3.5 ms and a harder hit is louder; a roll over 40 ms is
  one burst; two hits 90 ms apart are two at Gap 60, one at Gap 120; a chord and a low note left ringing fire once each. On Tom's take
  (measured on the rig): 67 of 73 muted hits, median 0.5 ms, no doubles, fires on 41 of 110 ringing strokes. Tom heard it 26 Dec 2026 and
  liked it ("a bit more touch sensitive than the first try").
- **Early** (Tom, 26 December 2026: start the burst at once and taper it once it is known to be a strum; the old
  wait of about 50 ms sounded "like two distinct sounds, almost a flam"). A switch, **on to start**, for Fast off:
  `noisesnare::EarlyStart` fires like FastHits (60 ms before it fires again), aims the burst at the hit's loudest
  in its first 20 ms (already decayed along Decay) but cut by up to 12 dB when the strings' part rose little over
  where it sat (all of it at a 14 dB rise or less, none at 24 dB or more: strings already ringing rise less than a
  slap onto quiet strings), and fades up to that over 15 ms. MutedHits runs beside it as always: a muted hit takes
  the burst up to its usual level; anything not called muted 58 ms after the start is pulled down with an extra
  10 ms time constant until it is 60 dB under the hit, so a strum keeps only a faint, short touch (Tom: fine, even
  good with the kick, "as long as it's not loud"). The rule was tried on Tom's take on the rig and he picked it by
  ear (file 7, "a single hit", "much better latency", no downside heard): the noise 20 dB under full after a median
  6 ms (was 48), half height after 14 ms; strokes louder than -15 dB 36 of 110. **Early off is the build of before,
  sample for sample** (checked against build 687's code on 20 s of made-up hits and strums, both modes). Checks: each
  made-up hit's burst a tenth of its height within 12 ms and as loud as the waiting finder's; a strum's noise 80 ms
  on at least 15 dB under a muted hit's; on Tom's 10 Dec strumming it starts on few strokes, its loudest 18 dB or
  more under his loudest strum; Fast on does not hear it. The other checks here are the waiting finder's and run
  with Early off.
- Settings (ids never change; add new ones at the end): `thresh` (**Thresh**, dB: a hit whose loudest
  sample is under this is ignored), `sens` (**Sens**, 0 to 10: how readily a hit counts as muted),
  `level` (**Level**, dB: the burst against the hit; a harder hit gives a louder burst), `decay`
  (**Decay**, ms: the burst is 30 dB down after this long), `tone` (**Tone**, 0 to 10: a band from
  300 Hz to 1.5 kHz at one end, 900 Hz to 12 kHz at the other, as loud at both), `fast` (**Fast**, a switch:
  every hit at once, strums too), `gap` (**Gap**, ms, 30 to 200: with Fast on, the shortest time between bursts), `early` (**Early**, a
  switch, on to start: with Fast off, the burst starts at once and is taken up or faded).
- **Its line in the report** ("This effect: hits heard 41, taken as muted 12", on the Effects tab with
  the effect chosen) counts hits at or over Thresh since the chain was loaded, and how many were
  taken as muted. Tom sets Sens from it: play eight strums and eight slaps and read the two numbers.
- Checks (`NoiseSnareChecks.cpp`): strums, picked notes, a stopped chord and a choked chord on the
  made-up guitar, and **26 seconds of Tom's own strumming** (the chord bass's take,
  `chordbass/RealTake.h`), all get nothing added, to the last sample, at any Sens the checks try;
  eight made-up muted hits each get a burst within 35 ms; Thresh, Sens, Level, Decay and Tone do
  what they say; the body's thump under a slap does not hide it; stereo; 48 kHz.
- **The trap, the same as the chord bass's:** the muted hits in the checks are made up (six strings
  struck at once and damped 4 ms later). Tom's real slaps may ring longer, thump more or be quieter
  than the chord before them. **Ask Tom for a test take of his acoustic (strums, picked bass notes
  and muted hits, half a minute), put a piece of it in the checks beside the strumming, and judge
  every change to `MutedHits` on it.** On the three takes there were on 17 December (two of the
  electric, one of the acoustic lying beside it) the finder took nothing in the strumming at any
  Sens down to a 5 dB drop, and took the dead notes in the bass-line take.

## The hall reverb and the studio delay (18 December 2026)

Tom's wanted-later list: "a fuller reverb and delay engine" for the mixer. **Not heard by Tom
until he says so.** Both are ordinary effects (`src/effects/hall/`, `src/effects/studiodelay/`),
so they can go in a chain too, but their home is the mixer's four effect slots
(`mixerFxChoices` in `src/Mixer.cpp`; [mixer.md](mixer.md), "The fuller reverb and delay").
Since the second round the same day each has a **Width** knob for stereo (and since 27 Dec 2026 the
plate, room, digital, tape and analogue delays and the chorus too (the chorus is wide only as a mixer effect), `width` at the end of each one's settings; the
delays' ping-pong is `src/effects/SideLine.h`) (Tom: "Lets do stereo
verbs and delays"): 0, where it starts, is the mono effect exactly; turned up, the hall's two
sides hear different halves of its tail and its early bounces in turn, and the studio delay's
repeats go left, right, left. The two sides together are always the mono effect to the last
sample (checks), so anything that is one signal never changes with Width. Chains are mono, so
only the mixer's effect slots use it ([mixer.md](mixer.md), "Stereo: the Width knob"; for how,
`Effect::side` in `src/effects/Effect.h`); in an instrument chain Width does nothing. The dry sound always
passes at full level, which is how the mixer takes it away and keeps only the wet sound.

**The hall reverb (`hall`).** What the plate and room do not have: early reflections, a denser
tail, and separate times for the lows and the highs.

| Knob | What it does |
|---|---|
| **Mix** (id `reverb`) | How much reverb, 0 to 10. In the mixer leave it up and use the effect's fader. |
| **Decay** | How long the tail rings, in real seconds (0.3 to 12). |
| **Pre** (`predelay`) | The gap before the reverb starts, 0 to 250 ms. Keeps words clear. |
| **Space** | Hall, Chamber (smaller, tighter) or Church (bigger, slower to build). |
| **Size** | How big within that Space, 0 to 10. It moves in half steps; a change fades the tail out over 20 ms and a fresh tail starts, so there is no click. |
| **Early** | How loud the first reflections off the walls are, 0 to 10. |
| **Low x** (`lowx`) | How long the lows ring against the middle: 0.5x to 2x. Over 1 is warm and big, under 1 is tidy. |
| **Tone** | Where the highs start to die away sooner, dark to bright. |
| **HPF** (`lowcut`) | Keeps the reverb out of the bass. |
| **Mod** | A slow wobble inside the tail, so it never rings on one note. |
| **Diff** | How much the sound is smeared on the way in: low is grainy, high is smooth. |

How it is made: ten taps on the pre-delay line for the reflections; four all-passes; eight
delay lines mixed into each other through a Hadamard matrix, each with its own two one-pole
filters (the highs' and the lows' losses) and its own slow wobble. About 2% of a block at
96 kHz / 64 on the cloud machine (budget 10%).

**The studio delay (`studiodelay`).** A vocal delay the way a desk does it.

| Knob | What it does |
|---|---|
| **Sync**, **Div** (`follow`, `division`) | Follow the song's tempo in note values, as the digital delay does. |
| **Time** | With Sync off, or before a tempo is known: 20 ms to 2 s. |
| **Fdbk**, **Mix** | Repeats and amount. In the mixer leave Mix up and use the effect's fader. |
| **HPF**, **LPF** (`lowcut`, `highcut`) | Inside the repeats: each one comes back thinner and darker. |
| **Drive** | Saturates the repeats a little more each time round. 0 is clean. |
| **Diff** | Smears each repeat into a soft wash, half way to a reverb. 0 is clean. |
| **Mod**, **Rate** (`mod`, `modrate`) | A wobble on the repeats. |
| **Duck** | In dB: how far the repeats are held down while the sound coming in is loud. They come back up in the gaps, so a big delay never muddies the words. 0 is off. Full depth from about -20 dB coming in, none under -40 dB. |

It has no `throw` setting: the delay throw is the digital delay's job, in the vocal chain. In
the mixer Duck listens to what is sent to the effect, after its EQ.

Setting ids of both: **never rename, only add at the end.** Their own checks are
`hall/HallChecks.cpp` and `studiodelay/StudioDelayChecks.cpp`. Faces `f-hall` and `f-sdly`
in `remote/gear.js`, footswitch pictures at the end of `tools/make_gear_art.py`.

## The classic digital reverb (27 December 2026)

Tom's idea, after hearing a pedal built on the plate sounds of the famous late-1970s studio digital reverb: copy that
unit properly, with its programs and controls and a face like its remote. **Not heard by Tom until he says so.**

**What it is and is not.** The unit's code was its maker's trade secret and was never published (the one plug-in that
sounds exactly like it was given the real code under licence). So this is **not its code**. It is built the way the unit
is known to have been built, from public sources: its own manual and later write-ups of it, and the tank design its
designer let be published (a figure-of-eight of two halves, as Jon Dattorro wrote it down in 1997). It is "that unit's
style, done properly", not a copy you could null against the original. Effect id `classicverb` (`src/effects/classicverb/`;
no maker's name or model number anywhere in the repository: Tom's real name for it goes in his own `Gear names.txt`).

**The unit's own manual is the guide** (Tom, 27 Dec 2026: an emulation uses the original's words, so its manual works
as ours). The original owner's manual is online as a scanned PDF (its address is in the project's notes, not here,
because the repository never names the maker or model); the licensed plug-in's manual covers the later programs. Section 2.2 of the original ("Parameters") explains every
slider below under the same name and range. What the unit had that this does not: the four registers and SET / CALL /
IMMEDIATE (our presets do that job). Decay Optimization (button 8) is here as **Decay Opt**, our own take on it (below).

**The controls** (ids in brackets: never rename, only add at the end):

- **Program** (`program`): Sm Hall B, Vocal Plate, Lg Hall B, Chamber, Perc Plate A, Sm Hall A, Room A, CD Plate A, Chorus A
  (the manual's Small Concert Hall B, Vocal Plate, Large Concert Hall B, Acoustic Chamber, Percussion Plate A, Small
  Concert Hall A, Room A and Constant Density Plate A, then the later Chorus A), in the unit's own order (only add at the end). **Room A to start** (Tom, 28 Dec 2026, from his takes on the phone page: "a basic starting point for now"). Each sets the tank's
  size, how dense the start is, how much it builds up, the top end going in, the wobble, and how gentle Treble is. The
  knobs stay where they are when the program changes (the unit's IMMED held). A change fades the tail out over 20 ms and
  starts a fresh one about 10 ms later, as the hall does. Chamber's density is fixed (Diff does nothing there) and Const
  plate does not build up, as the manual says of the real ones. (Build 733 took only the first change of program and then
  went silent until the effect was reset; mended 28 Dec 2026, with a check that changes program six times in a row.)
- **Chorus A** (the ninth program, Tom, 28 Dec 2026: "if the original equipment had the chorus program, there's probably no
  reason why we can't add it"; from the licensed plug-in's manual, which describes the unit's own): eight voices, four a side,
  each a copy delayed 8 to 37 ms (after Pre-Dly) that wanders at random on its own, so the copies never line up: a thick,
  rich double. As on the unit, **Bass, Mid, Cross and Treble each become the level of one pair of voices** (left and right),
  a straight fader: halfway is 6 dB down, fully down is off; the face then names them **Voice 1** to **Voice 4** and shows
  dB, and they stay where they are, so going back to a reverb finds the times as they were. Pairs 1 and 2 overlap (level
  them for phasing and flanging, more so on a mono output); **Diff** smears pairs 3 and 4 into clusters of close echoes (the
  unit's own touch); **Mode Enh** is how far the voices wander (0 = still, 10 = 3 ms either way); Pre-Dly, Mix, HPF, Width
  and Vintage as for the reverbs. No tail, so Depth, Decay Opt and Freeze do nothing in it. Code: `chorusChunk`.
- **Bass** and **Mid** (`bass`, `mid`): the split decay, the unit's best-known feature. Each is a reverb time in real
  seconds, 0.6 to 70 s (the unit's range): Bass for what is under **Cross** (the manual's Crossover, `xover`, 100 Hz to 10.9 kHz), Mid
  for what is over it.
- **Treble** (`treble`, the manual's Treble Decay, 100 Hz to 10.9 kHz as on the unit): where the highs start dying away
  sooner. Low = dark. The unit ran at about 29.8 kHz, so its top setting was nearly no treble loss; the same warp is
  used here (the frequency against the old unit's top of 14.9 kHz), so the top of the slider is open too.
- **Depth** (`depth`, 0 to 71 as on the unit): how far away it sounds. 0 = the first smeared sound strong (close),
  71 = only the tail.
- **Pre-Dly** (the manual's Pre-Delay, `predelay`, 0 to 200 ms; glides, never clicks), **Diff** (`diff`: how dense the start is; the
  manual's Diffusion), **Mode Enh** (`mod`: the manual's Mode Enhancement, button 7 on the unit, the slow movement in
  the tail that stops it ringing; here an amount, 0 = off), **Mix** (`reverb`: the amount; the dry sound always passes
  at full level), **HPF** (`lowcut`), **Width** (`width`: stereo exactly as the hall's, 0 = mono and no side signal).
- **Vintage** (`vintage`, a switch, **on to start**): the old machine's grit. Its converters were 12 bits with gain
  ranging and it heard nothing over about 10 kHz, so the sound into the tank and out of it is cut to 12 bits at its own
  range and filtered at 10 kHz. Off = clean and as bright as the program is. (Tom to say: switch, or always on.)
- **Decay Opt** (`decayopt`, a switch, **on to start**; Tom, 27 Dec 2026: "makes a lot of sense in a full mix"): the
  manual's Decay Optimization, button 8, done our own way. While you play, the Bass and Mid times ring shorter (down to
  30% of what is set, `optLoss`), so the tail does not pile up under the next notes; when you stop, they go back to
  what is set within a quarter of a second, so the last chord gets the whole tail. "Playing" is judged by how far the
  sound of the last 80 ms is under its loudest of the last few seconds: within 12 dB is playing, 24 dB under is a gap.
  The level correction for Mix follows the times set, not the shortened ones, so the reverb is quieter while you play.
  Off = the times are the sliders, whatever you play (the reverb is then the same however loud you play: a check).
- **Freeze** (`freeze`, a switch; **not on the unit**, added for Tom's big electric washes): the tail is held for ever
  and nothing new goes in (not even to the first sound). Let go, it dies away at the Bass and Mid times.
- **E/L** (`split`, a switch, off to start) and **Early** (`early`, 0 to 100%, 50 to start); **not on the unit**, on the plain
  strip under its face (Tom, 28 Dec 2026, for his front, back and room reverbs: `docs/mixer.md`, "Front, back and room
  reverbs"). With E/L on the reverb is two parts: **early reflections**, eighteen taps a side spread like a room's (few at
  first, closer later) over 2.5 ms plus 70 ms times the program's size (a Room about 34 ms, a Large hall about 111 ms), then
  a light smear (Diff, and more with Depth), and the **tail**, the tank alone with no first sound in it. Early is the early
  part's share: 95 is nearly all early reflections, 5 nearly all tail. **Depth** shapes the early part instead: at 0 its first
  reflections are loudest and it falls about 20 dB across the pattern (a near source); at 71 its weight is later and even
  (the source sits back). The two parts are matched in loudness at Early 50 on a held sound (Sm Hall B within 0.3 dB; the
  programs spread from -1.7 to +1.2 dB) and the early part leaves Mid's level correction out, so a longer tail does not turn
  the early reflections down. Pre-Dly comes before both; Width, HPF, Vintage and Freeze act on both. **Off is the reverb as
  it was before, to the last sample** (a check, and measured against the code before it on every program). E/L and Early glide (20 ms):
  no click. Chorus A ignores them. Cost: about a third more work while on (3.4% of one core at 96 kHz against 2.6%).

Where it goes: any chain (the electric for the over-the-top sounds), and the mixer's four effect slots (the last of
`mixerFxChoices`; in the slots' Type drop-down it is **Classic digital**), so it can be the vocal reverb or the room reverb. The plain room
reverb (`room`) is untouched in sound; its face, which borrowed this unit's remote, is now a plain dark unit (Tom,
27 Dec 2026: the old one could change or go). Since 28 Dec 2026 the simple room and hall have left the mixer and every
list, and a slot saved with either opens with this reverb ("The simple room and hall leave the mixer", below).

**The real name on its face** (Tom, 28 Dec 2026: "Needs the ... branding"): only from Tom's own `Gear names.txt`, line
`classicverb = <model> | <small line> | <maker>` (the project files' copy holds it; the room's old line there is empty now, so
the simple room no longer takes the name). The remote's title then prints the maker's word in a heavy lower-case logotype over a
big model number, as the real remote does (`.f-remote .gf-words.own` in `remote/app.css`). No maker's name in the repository.

**The simple room and hall leave the mixer** (Tom, 28 Dec 2026, on the room's face: "These older reverbs can be removed now").
Effects `room` and `hall` are offered nowhere now, as the simple plate before them: their lines moved to the list of effects that
are made but not offered (`src/effects/Registry.cpp`). Both are still made, so **a guitar chain or preset saved with either loads
and sounds as it did** (Tom's acoustic chain has the room). **A mixer effect slot saved with either opens with this reverb**, in
an act and in a song's `mixer effect =` line alike (`classicFromRoom`, `classicFromHall` in `src/Mixer.cpp`, called where every
slot is read); the file is not changed until it is saved. A fresh rig's FX 3 is this reverb on Room A, FX 7 on Lg Hall B, and the
spare FX 5 (the hall until then) the digital delay processor.

| The simple room | This reverb |
|---|---|
| Size Small room or Room | Room A |
| Size Hall | Sm Hall A |
| Decay (seconds for its size) | Mid, in seconds (at least 0.6); Bass 1.2 x Mid |
| (its own pre-delay: 2, 8 or 22 ms by size) | Pre-Dly, the same |
| Tone | Treble: 5 = 6.5 kHz, an octave each 2 steps |
| HPF, Width | the same |

| The simple hall | This reverb |
|---|---|
| Space Hall | Sm Hall B; Lg Hall B from Size 6 |
| Space Chamber | Chamber |
| Space Church | Lg Hall B |
| Decay, Low x | Mid = Decay; Bass = Decay x Low x |
| Pre-delay | Pre-Dly (to 200 ms) |
| Tone | Treble: 6 = 6.5 kHz, an octave each 2 steps |
| Diff, Mod, HPF, Width | Diff, Mode Enh, HPF, Width |
| Early | left out: the unit has no such control |

Reverb becomes Mix at the level the reverb had, from a table of how much louder this reverb rings than the old one at each size
and decay, measured on a made-up strum (mostly noise with a quiet chord in it: the chord's notes alone made a room's resonances
swing the reading by 3 dB). Decay Opt and Vintage start on, as this reverb starts. A check holds six saved settings to within
2 dB of the level they had (they land within 0.6 dB); Mix stops at 10, so a very quiet old setting turned right up is the case
it cannot reach.

Its checks (`ClassicChecks.cpp`): Mid is the time in seconds in all eight programs; Bass and Mid ring apart round Xover;
Treble darkens; the level at Mix 3 and 10; Mix 0 leaves the sound exactly as it was; Pre; Depth; Room denser than
Large hall; a program change fades round the tail; Freeze holds, lets nothing in and lets go; Vintage takes the top off; Decay Opt holds the tail back while you play
and gives the whole tail when you stop, and off it ignores how loud you play; changes of program one after another are each
taken; Chorus A sounds, has no tail, is silent with every fader down, its first fader is a plain pair and its fourth a smeared
cluster, its voices wander with Mode Enh and sit still at 0, and flinging its faders or going in and out of it never clicks;
Width's sides sum to the mono reverb to the last sample; everything at full stays under control.

**Judging it.** Tom has never used the real unit. The best reference would be the licensed plug-in's trial on the laptop:
test sounds through it, their responses compared with this one's, program by program. Until then it is tuned by the
manual's descriptions and on Tom's own takes.

## The steel plate reverb (28 December 2026)

Tom's ask (28 Dec 2026): rebuild the mixer's plate "as closely as possible" as the famous studio reverb plate of 1957,
from the original's documents, the best plug-in copy and open-source work, with a face exactly like it. **Not heard
by Tom until he says so.** Effect id `steelplate` (`src/effects/steelplate/`); no maker's name or model number anywhere
in the repository: Tom's real name for it goes in his own `Gear names.txt`.

**What the real thing is.** A sheet of steel two metres by one and half a millimetre thick, hung under tension in a
frame. A driver shakes it, two pickups (left and right) hear it, and a damping pad moved closer to the sheet shortens
the ring from about 5 seconds to under 1. Highs travel faster through steel than lows, so a click arrives as a short
downward "chirp" and the sound is dense from the first instant: that, and no early echoes, is the plate sound.

**How this one is built** (three parts, each from public knowledge):

1. **The start is the sheet itself.** `tools/make_plate_onset.py` works out the first 60 ms of the sheet's answer to a
   click from the textbook equation of a thin tensioned steel sheet (about 29,000 resonances below 22 kHz, for the
   driver's and each pickup's place on it), and writes it as a table, `src/effects/steelplate/PlateOnset.h` (**never
   edit it by hand: run the tool**; `--check` prints the finished reverb against the worked-out sheet). The effect plays
   the table with a quick block-by-block convolution (32 samples, no added delay: the sheet's own travel time covers it).
2. **The tail is a ring of 32 delay lines** fed from the start, each with its own loss by pitch. The well-known
   plug-in copies are built the same way (their makers published the method in 2009): a short true start, then a
   cheaper tail that matches it in level and decay where they join.
3. **How long each pitch rings is measured, not guessed.** Fifteen freely licensed recordings of a real plate at
   different damper settings were measured band by band; the plate's own loss and the damper's fit a simple curve
   (the numbers are in the tool). **The recordings are not in the repository and are never played**: they were the
   measuring stick only. Reverberation Time is the time at 500 Hz, as on the original's gauge; the lows ring longer
   and the highs die sooner, as on the plate (at 4.5 s: about 11 s at 125 Hz, 1 s at 8 kHz).

Above a rig rate of 88 kHz the reverb itself works at half the rate (a plate has nothing above 20 kHz); the dry
sound is never touched and nothing is delayed. It uses about 3% of a block (budget 8%).

**The plug-in copy's manual is the guide** (Tom, 27 Dec 2026: an emulation uses the original's words). The hardware
had one control, the damper's remote; every other control here is the well-known plug-in copy's, under its own name
and range, so that manual explains ours (its address is in the project's notes, not here).

**The controls** (ids in brackets: never rename, only add at the end):

- **Plate Select** (`plate`): A, B or C, three different plates: A the brightest, B in between (where it starts),
  C the darkest. Each has its own pickups' places and tone. A change fades the sound going in, lets the old plate ring
  for a moment, swaps and fades back: no click (a check).
- **Reverberation Time** (`timea`, `timeb`, `timec`): one gauge per plate, 0.5 to 5.5 seconds, each remembered, so
  three plates can be set up and switched between. The **-** and **+** under a gauge move it a tenth of a second.
  They start at 1.5, 2.0 and 3.0 s.
- **Input Filter** (`filter`): what goes into the plate. Off; a 12 dB an octave low cut at 90, 125, 160, 250, 270 or
  350 Hz (the red figures); or a gentle shelf at 80 Hz of -4, -10 or -16 dB (the black figures).
- **Width** (`width`, 0 to 100 %): 100 = the two pickups as they are (where it starts), 0 = mono. **Balance**
  (`balance`): leans the reverb left or right. Both only on a stereo output; **a mono output plays the same sound at
  any Width or Balance** (the side signal, as on every other effect with a Width).
- **Mod**: **Rate** (`rate`, 0.01 to 1 Hz) and **Depth** (`depth`, 0 to 10 cents): a slow drift of pitch in the tail.
  A real plate has none, so Depth starts at 0.
- **Equalizer** (`eq`, Out or In): two shelves on the reverb only. **LF** (`lofreq`, 20 Hz to 2 kHz) with its
  **Gain** (`logain`, -12 to +12 dB), and **HF** (`hifreq`, 200 Hz to 20 kHz) with its **Gain** (`higain`).
- **Pre Delay** (`predelay`, 0 to 250 ms; glides, never clicks) and **Mix** (`reverb`, 0 to 100 %): the reverb's
  level. In a mixer slot the dry sound is never in it (the send is the wet sound alone), which is what the panel's
  Wet Solo tag says; in a chain the dry sound always passes untouched and Mix is how much reverb joins it. Mix 100 is
  as loud as what goes in (for a steady sound at 2 seconds); it starts at 50.

**The first, simple plate has left the mixer** (Tom, 28 Dec 2026: "New plate absolutely. The old plate can be
removed"). Effect `plate` (a ring of delays with a Tone knob) is offered nowhere now: not in a mixer slot's Type list
and not under **Add an effect** (its line moved to the list of effects that are made but not offered, in
`src/effects/Registry.cpp`). It is still made, for one reason: **a guitar chain or a preset saved with it loads and
sounds as it did.** The in-ear channels' own reverb was the last place the mixer used it; that is the steel plate too
since Tom's word the same evening ("the in-ear should definitely use the new plate"), with the same carry-over for an
act saved before (`conformIemVerb` in `src/Mixer.cpp`; [mixer.md](mixer.md), "In-ear channels").

**A mixer effect slot saved with it opens with the steel plate**, in an act and in a song's `mixer effect =` line
alike (`steelPlateFromSimple` in `src/Mixer.cpp`, called where every slot is read). The file is not changed until it
is saved again. What is carried over:

| The simple plate | The steel plate |
|---|---|
| Decay (0.4 to 8 s on its knob) | Plate B's Reverberation Time, as far as the gauge goes (0.5 to 5.5 s) |
| Pre Delay | Pre Delay, the same |
| HPF | The nearest place of the Input Filter (Off below 60 Hz) |
| Tone | 6 is the plate as it is; off 6, the Equalizer is In with its high shelf at 4 kHz, 2 dB for each step |
| Width | Width; a plate that was never widened plays as wide as the steel plate starts (100), which a mono output never hears |
| Reverb | Mix, at the level the reverb had |

The level is a measured law, not a guess: the simple plate turned its reverb down as its decay grew, a real plate
rings louder the longer it rings, so on Tom's acoustic and electric takes the simple plate at Reverb 10 was 1.72 times
(seconds to the power -0.63) as loud as the steel plate at Mix 100. It holds within about 2 dB on those takes; how
loud a plate rings depends on what is played into it. A very short plate turned right up is the one case Mix at 100
cannot reach. **A fresh rig's FX 1 is the steel plate**, and so is a slot whose file names no effect the mixer has.

**Its checks** (`SteelPlateChecks.cpp`, eleven besides the standard ones; one effect alone:
`GIGRIG_SELFTEST_ONLY=effects GIGRIG_EFFECT=steelplate`): the first 29 ms of a click are the table to the last digit;
nothing before the sheet's travel time, and the highs before the lows; Reverberation Time holds at 500 Hz on all three
plates; every pitch from 125 Hz to 8 kHz dies as the measured plate does at 1 s and 4.5 s; the level falls in a
straight line where the start hands over to the tail (within 3 dB); Mix 100 is level with what goes in and Mix 0 is
silent; no side signal at Width 0, the two sides unlike each other, the two together the mono sound; A brighter than B
brighter than C; a plate change makes no click; the filter, the Equalizer, Mod and Pre Delay each do what they say;
and the same plate at 44.1, 48 and 96 kHz.

**The face** (`steelplate` in `remote/gear.js`, block "The steel plate reverb" in `remote/app.css`): the plug-in
copy's panel part for part, from Tom's photo of it, compared against the photo three times. Every control on it is the
panel's own, so there is no strip under it. Three small departures, on purpose: each knob's figure is shown live where
the panel prints the figure at twelve o'clock; the gauge of the plate in use is lit and the other two are a shade
darker; and the seconds are shown in small figures under each gauge's buttons. **The VU needle moves** (Tom, 28 Dec
2026): it reads the reverb leaving the unit, averaged over about 60 ms, with 0 at 18 dB under full scale
(`SteelPlate::meterZero`); a vocal sent to it at an ordinary level swings the needle to about -5. In a chain the page
reads it from live `fxm`, in a mixer slot from live `mix.fxm` (new that day: every slot's own meter).

**Guesses, for Tom's ears or a real plate to settle:** where each plate's pickups sit and how bright A and C are
against B (B's tone is the measured one, A and C are set either side of it); the damper's curve below 0.8 s and above
4 s (the recordings covered 0.8 to 4.2 s); the lows in the first 100 ms on plate B are a few dB under the worked-out
sheet at 125 Hz.

## The delays from Tom's table (28 December 2026)

Tom's table of classic studio delays, 28 Dec 2026. His rules for choosing: **one of each type** (clean digital, digital with
character, tape, magnetic drum, mechanical, bucket-brigade), two of one type only where they sound clearly different;
**what goes in the mixer is studio gear** (a stomp box belongs in a guitar chain, though rack gear in a guitar chain is
fine); well-known, versatile units whose manuals and plug-in copies are easy to find, so they can be copied properly;
each with the original's own control names (`docs/labels.md`, "Copies of real gear") and a face as close to the unit as
the screens allow. Built one at a time; each has its own part below. **None heard by Tom until he says so.** The makers'
names and model numbers are in the project's notes and Tom's `Gear names.txt`, never here.

**Tom's look at the faces on the board's screen (28 Dec 2026, evening).** Four things changed, looks only:

- **The tape echo keeps its one-row panel on a mixer effect's page.** There it used to break into three stacked blocks and no
  longer looked like the unit. From 690 points wide up it is the machine's panel left to right (meter and Input, the Mode
  Selector, the six knobs and POWER), with smaller knobs and the names on two lines so they never touch. Narrower than that (a phone, an upright tablet's mixer page)
  it still stacks.
- **The digital delay processor and the dynamic digital delay are two rack units, one over the other** (class `f-2u` in
  `remote/app.css`): each row of the face is its own unit with its own ears and screws. The real units are one long row, too
  long for a screen, so their controls are spread across the two in the unit's own order. A row that holds only our plain
  strip stays the strip. A new long rack unit can take the same class.
- **The old tape delay's** names and power switch stay inside its green panel, and the three-head tape echo now has the same
  lettering and knob sizes as that face (Tom: make it look more like that one).
- **The old digital delay pedal (`digitaldelay`) and the old tape delay (`tapedelay`) are retired** (Tom: "won't be needed now
  that we have the new delays", and of the old tape delay "might as well come off the list"):
  `EffectType::retired` in `src/effects/Registry.h`. Each is still made and still on the effects list, so a chain, a preset or a
  song saved with one loads and sounds as it did, and an order that names one still adds it; only the page's Add effect list
  leaves them out (the state's `retired`, a check in part `remote`). **Retire an effect that way, never by taking its line out.**

### The dynamic digital delay (`dyndelay`)

In the mixer it is on a slot's **Type** list under Delays. The plain digital delay left that list the same day (its registry word is "Kept"): a slot, an act or a song that holds it still loads and sounds as it did, and it is still in the chains' Add effect list.

The clean one: the best known studio digital delay of the 1980s, as famous in guitar racks as in control rooms. For the
mixer's effect slots and for the electric's chain, where it takes the place of the digital delay pedal in new songs (the
old `digitaldelay` stays, so songs and presets saved with it load and sound as before). `src/effects/dyndelay/`.

**The unit's own owner's manual is the guide** (online as a PDF; its address is in the project's notes). Its sections
3.7 to 3.9 are a tutorial for exactly what is below, and 5.2 to 5.7 give every name and range. One clean delay line,
and three things that can each be modulated, each with its own **Waveform** (SINE, RAND, ENV, TRIG), **Speed** (0.1 to
10 Hz) and **Depth** (0 to 99), switched in by its own key:

| Key | What is modulated | SINE, RAND | ENV | TRIG |
|---|---|---|---|---|
| **Mod** (Delay) | the delay time | a sweep: chorus at 5 to 50 ms, flanger under 10 ms with Feedback up, a doubler at 20 to 80 ms | a ramp while playing, back in the gaps (a pitch dip) | a sine sweep that only moves while playing |
| **Pan Mod** | where the echo sits | moves from side to side | swaps sides each time the playing starts again | sweeps only in the gaps (a moving tail) |
| **Dyn Mod** | the echo's level | a tremolo on the echo | compresses the echo while playing, softly; **Reverse**: an expander | **ducking**: the echo and its feedback held down while playing, up in the gaps, Speed = how soon; **Reverse**: a gate |

**Delay** is 0.5 to 4000 ms. **Feedback** is 0 to 99, with the unit's two filters on the repeats only (the first echo
comes back as it went in): **High** off, 8, 4 or 2 kHz and **Low** off, 0.1, 0.2 or 0.4 kHz; **F.Back Inv** turns the
feedback upside down. **Delay** (in the Pan section) lets the echo be placed with **Pan** (the unit's figures: 0 right,
50 centre, 99 left). At Depth 99, Delay Mod sweeps the time down to a quarter.

**Not the unit's:** **Sync** and **Div** (the song's tempo in note values; the unit's own LEARN key is the rig's tap
tempo), **Mix**, and **Thresh** as one knob for all three (the unit sets it per modulation in nine steps of 3 dB, -48
to -24, through a special number; -36 is its default and ours). **Left out:** panning and tremolo of the DIRECT signal
(the dry sound passes untouched and at full level from every effect in the rig, so the mixer can take it away and keep
the echo), the sampler, the presets' numeric keyboard and the external effects loops.

**Stereo.** Chains are mono. The echo's pan is carried as the side signal (`Effect::side`), so a wedge, a fill or a mono
main mix plays exactly the echo it would with Pan off (a check), and a ping-pong is Pan Mod on SINE with Speed matched
to the delay time, as on the unit.

Ids (never rename, only add at the end): `follow`, `division`, `time`, `feedback`, `mix`, `fbhigh`, `fblow`, `fbinv`,
`dmod`, `dwave`, `dspeed`, `ddepth`, `pandelay`, `pan`, `panmod`, `pwave`, `pspeed`, `pdepth`, `dynmod`, `dynwave`,
`dynspeed`, `dyndepth`, `reverse`, `thresh`. Checks: `dyndelay/DynDelayChecks.cpp` (ducking and gating as the manual's
tutorial describes them, the feedback filters leaving the first echo alone, the chorus, the pan). Face `f-dyn`. While
working on one effect, `GIGRIG_EFFECT=dyndelay GIGRIG_SELFTEST_ONLY=effects` in front of the self-test line runs
only that effect's checks.

### The three-head tape echo (`tapeecho`)

**Not heard by Tom until he says so.** A copy of the best known tape echo machine of the 1970s, the one whose green panel
the old tape delay's face already borrowed. Tom's word on the old one: the face is good, but the sound under it is "just
a basic tape echo". This one works the way the machine works, built from its owner's manual, with the manual's own names
for every control, so that manual is this effect's guide. The old `tapedelay` stays exactly as it was, so every song,
preset and act saved with it loads and sounds the same; it is no longer offered on a mixer slot's Type list (its
registry word is "Kept") and is still in the chains' Add effect list.

**How it works**

- One loop of tape runs past a record head and then **three playback heads**. **Repeat Rate** is the tape's speed and
  nothing else: turned up, every head's echo comes sooner. Head 1 runs from 177 ms (fully down) to 69 ms (fully up),
  head 2 is 1.9 times head 1 and head 3 2.75 times (the machine's heads are not quite evenly spaced, which is part of
  its rhythm). The motor has weight: a turn of the knob takes about a quarter of a second to arrive and bends the pitch
  of what is on the tape on the way.
- **Mode Selector**, twelve places, as printed on the machine: 1 to 4 are echo alone (head 1, head 2, head 3, heads 2
  and 3); 5 to 11 are echo with the spring reverb (head 1, head 2, head 3, heads 1 and 2, heads 2 and 3, heads 1 and 3,
  all three); the last is the reverb alone.
- **Intensity** sends the heads' sound back to the record head. Under about 6 the repeats die away; past 6 or 7 they
  grow until the tape can take no more, and the machine sings by itself (the manual warns of it; players use it). With
  two or three heads it starts sooner. It can not run away: the tape has a ceiling, and the echo added to the sound is
  held under 2.
- **Bass** and **Treble** are flat at 5 and work on the echo only, 10 dB either way. They are inside the loop, so each
  repeat is shaped again, and they change how the machine sings.
- **Echo Volume** and **Reverb Volume** are how much of each is added. The sound itself always passes untouched.
- The **spring reverb** has three springs and hears what goes to the record head: the playing, and the echoes that
  Intensity feeds back. Reverb Volume does nothing in modes 1 to 4, as on the machine.
- The **meter** shows what is going to the tape.

**What is not the machine's** (on the plain strip under the face)

| Control | What it does |
|---|---|
| **Input** | How hard the tape is hit. 5 is as the sound comes; above 5 the tape saturates sooner (up to 12 dB harder). It changes the echo's dirt, not its loudness. The machine has two microphone knobs and an instrument knob instead. |
| **Tape** | New, Used, Old: wow, flutter, darkness and dirt together, as the well-known plug-in copy has it. |
| **Sync**, **Div** | The tape's speed is set so the LAST head heard lands on the note value at the song's tempo. With heads 2 and 3 (mode 4) head 3 is on the beat and head 2 falls before it. The tape may then run slower or faster than the machine's motor could (head 1 from 30 to 420 ms). With no tempo known, Repeat Rate is used. |
| **Width** | 0 is mono. Up, echoes fall left, right, left (a second length of tape carries the side signal) and the outer springs lean left and right. A mono output plays exactly the Width 0 sound. |
| **Mix** | All the echo and reverb together, 100 to start. A mixer slot holds it at 100. |

**Choices that are mine, not the manual's** (it does not give figures): the heads' times are the ones the well-known
plug-in copy lists; Bass and Treble are taken to be inside the loop; the springs are taken to hear the record head's
feed; the tape's top falls as the tape slows (about 7 kHz new at the middle of Repeat Rate, 3.6 kHz old).

**Left out:** the Echo / Normal switch (the rig's own switches and sends do it), the three input knobs, the output
level switch, the tape splice.

**Checks** (`src/effects/tapeecho/TapeEchoChecks.cpp`): where each head's echo lands at both ends of Repeat Rate; the
twelve modes against the machine's table, heads and reverb; untouched sound at Echo Volume 0, Mix 0 and Reverb only
with Reverb Volume 0; Intensity 0 gives one echo, 4 dies away, 6 still dies away, 10 sings for nine seconds and stays
in hand; Bass and Treble on the echo only; the pitch bend of a turned Repeat Rate with no jump; Sync; Tape and Input;
Width (the mono sound the same to the last sample, first echo left, second right, springs spread). About 1.2% of a
block at 96 kHz / 64 on the build machine.

**One addition to the standard checks** came with it: an effect that is meant to sing by itself at the top of a
setting says so (`Effect::singsByItself`), and the "jumping a setting does not click" check then starts its jumping
run from a fresh effect, as its two steady runs always did. Otherwise the run with Intensity held at 10 was still
singing on the tape when the jumps began, and was counted as a click. Every other effect is checked as before.

### The digital delay processor (`delayproc`)

The studio digital delay of the early 1980s that players love for its character: the one with the sweeping clock and
the big red figures. Built from its maker's owner's manuals (this unit's and its smaller brother's) and from the manual
of the best known plug-in copy, so those manuals work as guides to ours. **Not heard by Tom until he says so.**

What makes it itself: the delay is a memory read out by a clock, and every control that changes the delay does it by
changing the clock's speed. A slower clock makes the delay longer and, at once, plays what is already in the memory
lower and slower, like a tape slowed down, and it narrows the bandwidth. That is the whole sound of its sweeps, and it
is why this is a different effect from the dynamic digital delay, which stays clean.

| Control | What it does |
|---|---|
| **Input** | 0 to 10. 5 is as the sound comes; higher leans on the unit's soft limiter, part of its warmth. The echo's loudness is evened out after, so Input changes the grit and not the level. |
| **Feedback**, **Fdbk Inv**, **Hi Cut** | Repeats, 0 to 10 (at 10 the memory goes round at full strength). Fdbk Inv turns each repeat upside down. Hi Cut is a gentle cut from 6 kHz in the repeats only. |
| **Output Mix**, **Dly Inv** | How much delay is added (in a mixer slot the rig holds it at 100), and the delay upside down. |
| **Delay** | The figure in the window, 1 to 2400 ms. |
| **X2** | Halves the clock: twice the delay, about 6 kHz bandwidth. |
| **Inf Rpt** | Holds what is in the memory and plays it round and round; nothing new is let in. The clock still works, so Manual and the sweep bend the held phrase. |
| **Manual** | The delay from half (X.5) to one and a half times (X1.5) the figure in the window. It moves with a little weight (about a sixth of a second), as a hand's turn does. |
| **Depth** | Hands Manual's range over to the automatic sweep. At 10 Manual does nothing, as the manual says. |
| **Waveform** | The sweep's source: sine at one end, the playing's own envelope in the middle (a loud note pushes the delay longer, so its echo dips in pitch and rises again as the note dies), a square wave at the other end (the delay jumps between two lengths). |
| **Rate** | The sine's and square's speed, 0.1 to 10 Hz. |
| **Sync**, **Div**, **Width** | Ours, on the plain strip under the face. Sync sets the figure in the window from the song's tempo and Div's note value (the unit has a metronome clock instead). Width makes the repeats fall left, right, left; the two sides together are the mono sound. |

Left out: the unit's metronome clock and its footswitch jacks (Sync, and any switch of the board, do those jobs).

Its own checks (`DelayProcessorChecks.cpp`): the delay lands where the window says, X2 doubles it and narrows the band,
Manual and Depth follow the manual's rule, a slower clock plays the memory lower until it has run through, the three
sweep shapes, Inf Rpt holds a phrase with nothing lost and nothing new let in, Sync, Width (the two sides together are
the mono sound), and the dry sound untouched at Output Mix 0. It uses under 1% of a block (budget 5%).

**When this landed the plain `studiodelay` went to "Kept"**: still loaded by every act and song that names it, no
longer offered in a slot's Type list.

### The drum echo (`drumecho`)

The Italian valve echo of the 1960s that records on a spinning steel drum instead of a tape. Built from its owner's
booklet (the second model's operating instructions) and from the manuals of two well-known plug-in copies; the control
names are the unit's own. **Not heard by Tom until he says so.**

How the unit works, and so how this does: a drum with a magnetic band round its rim turns at one steady speed past a
record head and then four playback heads, evenly spaced, so the echoes come after about 75, 150, 225 and 300 ms. The
drum does not stretch or slip as tape does, so its echoes are steadier than the tape echo's, with a fine quick shimmer.

| Control | What it does |
|---|---|
| **Input Control** | 0 to 10: how hard the valves and the drum are hit. 5 is as it comes. It changes the echo's warmth and not its loudness. The magic eye shows it. |
| **Length of Swell** | How much goes round again. Past 8 the unit sings by itself (the booklet's own test of a clean drum is that it does at 8 or 9); it gets loud and never runs away. |
| **Volume** | How much echo is added. The sound itself passes untouched. |
| **Bass/Treble** | The unit's one tone knob, on the echo only: dark to the left, bright to the right, flat at 5. |
| **Selector** | **Echo**: the heads picked are heard once. **Rep**: the heads picked are heard and go round again. **Swell**: all four heads are heard and the heads picked go round again, so the echoes pile into something near a reverb (the booklet's "cathedral tone"). |
| **Switch** | Twelve places that pick the heads: 1 to 4 one head each, then 1+2, 2+3, 3+4, 1+3, 2+4, 1+2+3, 2+3+4 and all four. |
| **Delay**, **Sync**, **Div**, **Drum**, **Width**, **Mix** | Ours, on the plain strip under the face. Delay is the drum's speed, given as the fourth head's time (the unit has one speed, 300 ms). Sync sets the drum's speed so the LAST head heard lands on Div's note value. Drum (New, Used, Old) is the shimmer, the darkness and the dirt together. Width makes the repeats fall left, right, left; the two sides together are the mono echo. |

Two things here are my reading of the plug-in copies' manuals and not the booklet's own words, which are brief: the
exact heads each of the Switch's places 5 to 12 picks, and that Swell plays all four heads while the Switch picks what
goes round again. Mend `DrumEcho::headPicked` and `headTargets` if a real unit shows otherwise.

Its own checks (`DrumEchoChecks.cpp`): where the four heads sit, the twelve places on Echo (once, and nothing after),
Rep from one echo to singing by itself at 9, Swell, the sound untouched at Volume 0 and Mix 0, the tone knob, the
drum's weight, Sync, wear and Input Control, and Width. It uses about 1% of a block (budget 6%).

### The tube doubler (`tubedelay`)

The acoustic delay of 1971: its two delays are two coils of plastic tube with a small speaker at one end and a
microphone capsule at the other, so the sound really travels down the tube. The hardware has almost no controls (its
delays are fixed at 16 and 14 ms), so the control names here are those of its well-known plug-in copy, whose manual
works as the guide. **Not heard by Tom until he says so.**

What it is for: thickening and widening a voice or a guitar. Delay A (16 ms) starts on the left and delay B (14 ms)
on the right. That is short enough to give no flam, and because Pan is carried as a side signal a mono output plays
both delays at their own levels wherever the pans are.

| Control | What it does |
|---|---|
| **Delay A**, **Delay B** | 5 ms to 2.5 s (the plug-in's range). 16 and 14 ms are the hardware's. A new time fades across, it never slides. |
| **Decay A**, **Decay B** | Feeds a delay back to itself. 0 is one repeat. It can never run away: the more the tube lifts, the less Decay sends round. |
| **Pan A**, **Pan B** | Where each delay sits. |
| **Echo Volume A**, **Echo Volume B** | Each delay's level: 0 off, 7 as it went in, 10 about 10 dB up. |
| **HP Filter** | Cuts lows going into both delays (20 Hz is as good as out). |
| **Treble**, **Bass** | Cut and boost, 12 dB either way, on the delayed sound only. |
| **Coils** | 1: one tube. 2: both tubes joined end to end, duller, with a second lump lower down. |
| **Color** | A: the hardware's own nasal lift at about 1.5 kHz. B: the plug-in's leveled tube, flatter, which lets Decay run longer. |
| **Send** | Off: nothing new goes into the delays; what is in them plays out. |
| **Sync**, **Div A**, **Div B**, **Mix** | Ours, on the plain strip under the face: each delay on its own note value. |

Left out: the plug-in's Gain (it works on the dry sound too, which the rig always passes untouched) and Wet Solo (Mix,
and a mixer slot, do that job).

Its own checks (`TubeDelayChecks.cpp`): the hardware's two times, the tube's colour in figures, Decay dying away in
every Color and Coils setting, the pans (the two sides together are the same at any pan), Send, the filters, a change
of time with no click, and Sync. About 1% of a block.

**When this landed the plain `analogdelay` went to "Kept"**: every act and song that names it still loads it; it is no
longer offered in a mixer slot's Type list (it is a stomp box: it stays in Add effect for the chains).

### The deluxe analog delay (`deluxedelay`)

The big analog delay pedal of the late 1970s with its chorus and vibrato, built from its owner's sheet, with the
pedal's own control names. It is a stomp box, so it is for the guitar chains and is **not** offered in a mixer slot.
The plain `analogdelay` stays beside it for the songs that use it. **Not heard by Tom until he says so.**

| Control | What it does |
|---|---|
| **Level** | The preamp in front of the delay. 5 is as it comes. Turned up, the echo distorts softly and gets no louder; the sheet says to set it so the overload lamp blinks on the loudest notes. |
| **Blend** | The mix of the direct and the delayed sound: the direct sound alone fully left, both equally loud at the centre, the delayed sound alone fully right. |
| **Feedback** | The repeats. Each one is duller than the last. Past about 8.5 the pedal runs away and sings by itself; it is held in hand and never gets loud enough to hurt. |
| **Delay** | 30 to 550 ms. A long delay is duller than a short one. Turned while a note plays, it bends the note's pitch. |
| **Chorus/Vibrato** | How deep the wobble of the delayed sound is. The switch picks Chorus (slow, under one swing a second) or Vibrato (five a second). |
| **Sync**, **Div** | Ours, on the plain strip under the face: the delay on a note value. A note value longer than 550 ms is halved until it fits. |

Stated guesses, to be mended by ear or against a real pedal: the chorus and vibrato speeds (0.8 and 5 swings a second),
their depth (about 35 cents at full), and the filter's corner (4.2 kHz at the shortest delay, 2.3 kHz at the longest).
Level works on the delayed sound only; on the pedal it also lifts the direct sound.

Its face is laid out from Tom's photo of the pedal he remembers (28 Dec 2026; the photo is in the project files, never here): a black panel cut on
the slant with the name, Level and Blend across the top, Feedback and Delay down the right, Chorus-Vibrato at the foot of the
panel, its switch at the top right. The OverLoad lamp lights from the effect's own meter (at or over 0 dB, where the chain starts to bend; `dlxover` in `remote/gear.js`).

Its own checks (`DeluxeDelayChecks.cpp`): where the echo lands, Blend's three places, Feedback from one repeat to
singing, repeats getting duller, Level's overload, the two wobbles, a turn of Delay with no click, and Sync.

### A reset may run on the sound thread

A chain that comes back from off, and the BASS switch letting a guitar go, reset that chain's delays and reverbs on
the sound thread, inside one block. So every effect's reset is timed by the standard checks and must take under 30%
of one block (96 kHz, 64 samples). The delay processor's first reset cleared about 8 MB and took nearly half a block;
it now clears nothing (every sample written before the reset reads as silence). **A new long delay must not clear
megabytes in `onReset`.**

## The spatial chorus (28 December 2026)

Tom's ask (27 Dec 2026): a rack chorus for the mixer's effect slots, to put on a song at a time, copied as closely as
we can from the original. Effect `spatialchorus` (`src/effects/spatialchorus/`) is the studio rack chorus of 1979 with
four push buttons and no knobs. It is in a mixer slot's Type list under **Mod** and in Add effect for the chains.
**Not heard by Tom until he says so.** No maker's name or model number is in the repository: Tom's `Gear names.txt`
names it on his screens.

Built from the unit's own service notes (the circuit diagram, read part by part, and the adjustment table), with the
manual of its best-known plug-in copy as a second opinion. The links are in the project's memory, not here, because
their addresses hold the maker's name.

**How the unit works, and so how this does.** Two short delays on analog delay chips, one for each side. A slow
triangle sweeps one delay longer while it sweeps the other shorter, so the two sides drift against each other. That is
why it widens a sound without the wobble of an ordinary chorus.

| Dimension Mode | Delay sweep | One sweep takes | The cross-mix (below) |
|---|---|---|---|
| **1** | 8 to 12 ms | 4 s | 0.31 |
| **2** | 5 to 10 ms | 4 s | 0.31 |
| **3** | 6 to 9 ms | 2 s | 0.31 |
| **4** | 6 to 9 ms | 2 s | 0.99 |
| **1+4**, **2+4** | as 1, as 2 | 4 s | 0.99 |

The sweep moves the chip's clock, not the delay, so the delay spends longer near its long end (the sum in
`SpatialChorus::delayAt`), as on the unit.

**The output mix**, from the diagram's resistors. Each side plays the dry sound, the OTHER side's delay whole, and its
OWN delay upside down with its lows taken out (482 Hz), at the cross-mix level in the table. So in mode 4, above about
500 Hz, the two delays all but cancel when the sides are added (a mono speaker hears almost only the dry sound) and
double when they are heard apart: wide in stereo, clean in mono. The dry sound gets a little bass back (+1.7 dB at
the bottom) and the whole output is 3.25 dB down with the effect on, so on and off are about as loud.

**The noise reducer round each chip** is copied too, because it shapes the sound: the lows are turned down going in
and back up coming out, a compressor halves the dynamic range before the chip and an expander doubles it after, both
with a 2.2 ms ear, and steep filters hold the delayed sound to about 9 kHz.

**The controls.** On the face, as on the unit: **Bypass** (the effect's on and off), **Dimension Mode** (OFF, 1, 2,
3, 4: OFF is also the effect's on and off; a touch on 4 while 1 or 2 is in pushes it in beside that one, a second
touch leaves 4 alone), the red effect lamp, and **Output Level** (ten lamps, +5 to -30). The Remote socket and the
Power switch are drawn and do nothing. On the plain strip under the face, ours: **Mix** (100 is the unit's own
balance) and **Width** (10 is the unit's own stereo, 0 the two sides as one).

**In a mixer slot and in a chain.** A chain is one signal, so in a chain it is heard as its two sides added together
(still a gentle chorus in modes 1 to 3; mode 4 is nearly the dry sound there, as on the unit in mono), and since
"Stereo from a chain" (below) its stereo part reaches whatever plays left and right. A mixer slot plays it wide
too. There the mixer tells it, with the never-saved text word `send`, to pass its input whole, so the
send carries the delays alone at the level they have beside a dry sound at full level. **Every effect whose registry
word is "Mod" must answer `send`** (`Mixer.cpp` sets it by the word, and on the pedal chorus by its id, now that its word is "Kept").

**Guesses, for Tom's ears or a real unit to settle:**

- The last filter after each chip: one of its stages could not be read off the diagram. It is taken as flat to 8 kHz,
  1.6 dB down at 9 kHz and 17 dB down at 12 kHz (before the expander doubles that).
- How loud the chip runs inside the noise reducer (how soon it saturates). Taken so an ordinary level is clean (third
  harmonic about 80 dB under a 1 kHz note) and only a very hot one thickens.
- 1+4 and 2+4 are taken as that mode's sweep with button 4's cross-mix. 3+4 is left out, because nothing we found
  says it differs from 4 alone; it can be added at the end of the list later.
- Which side takes which delay, and the unit's INPUT MODE switch on the back (taken as MONO: one signal in).
- No hiss is added. The real unit has a little.
- On a send the dry sound's bass lift is left out (a send has no dry path).
- The level lamps' unmarked steps are taken as +3, -3, -6, -13 and -16, and 0 dB as a peak of a quarter of full scale.

**Its own checks** (`SpatialChorusChecks.cpp`, 14): every mode's sweep timed on each side with noise bursts (its ends
within 0.3 ms of the table, its period, and the two sides opposite at every moment); button 4 against button 3 by the
resistors' sums; the dry sound's level and bass lift; a send carrying the delays alone and Mix 0 untouched; the noise
reducer leaving the level alone over 40 dB, its distortion and its top end; Width (0 makes no side signal, and the two
sides together are the same to the last sample at any Width); a change of mode with no click; the meter; and a
strummed guitar. About 0.8% of a block at 96 kHz.

Ids `mode`, `mix`, `width`: never rename. The modes only add at the end.

**The footswitch pictures' store was full**, so two older pictures were thinned to make room for this one: the plain
analog delay's sparkle (11 flecks, was 12) and the plain studio delay's faders (four, was six). The store was then at
exactly half the controller's room (1536 of 3072 shapes), which the check asked for until later the same day; it now asks only
for a tenth to spare (`docs/switch-screens.md`), so a new picture needs no older one thinned.

## The photocell vibe, from the circuit (29 December 2026)

Tom, 28 Dec 2026: the first vibe (`univibe`) felt like "a vibe style effect" made without real research, and he wanted
one as close to the original as we can get, by the method of the mixer effects: the manuals, the published papers, other
people's copies. Effect `lampvibe` (`src/effects/lampvibe/`, in the Add list as **Photocell vibe (circuit)**) is the 1969
photocell vibe built from its circuit. **The old `univibe` is untouched** and both are offered, so Tom can play one
against the other and pick; his presets still load the old one. No maker's name or model number is in the new files.
**Not heard by Tom until he says so.**

**The controls are the unit's own.** The console has two knobs and a switch, and its speed is on a foot pedal on a lead:

| Control | id | What it is |
| --- | --- | --- |
| **Volume** | `volume` | 0 to 10, a log pot as in the unit. 10 is everything the unit has, about 5 dB over the guitar. It starts at 8.5, where a low note leaves about as loud as it went in. |
| **Intensity** | `intensity` | 0 to 10: the share of the oscillator's wave handed to the lamp driver. At 0 the lamp sits at its resting glow and nothing moves. It starts at 7. |
| **Chorus / Vibrato** | `mode` | Chorus mixes the dry sound with the shifted sound in equal parts (the famous setting); Vibrato is the shifted sound alone. |
| **Speed** | `speed` | The foot pedal, in Hz: 0.5 to 7.6. It starts at 2. |

Nothing of ours was added, so the face has no strip under it. The pedal's Cancel switch (lamp off) was left out: the
effect's own on and off switch does that job.

**What it was built from.**

1. The grey-box model paper given at the 22nd International Conference on Digital Audio Effects (DAFx 2019, paper 31),
   and its makers' later blog post. They measured an original unit.
   From it: the sums of one phase stage (each stage's two sides are not equal, and the 1 uF blocking capacitor in series
   with each cell matters); each stage's measured gains (the side that does not turn the sound over 1.01, 0.98, 0.97,
   0.95; the side that does 1.11, 1.09, 1.10, 1.09); each cell's measured average, lowest and highest resistance (405 k,
   233 k, 290 k, 240 k; 12.7 k, 6.86 k, 7.69 k, 6.22 k; 2.79 M, 2.59 M, 3.32 M, 4.16 M); the 4.7 k in series with each
   cell; the speed pedal's top, 7.6 Hz; that the stages clip a loud note unevenly; that the sweep's shape grows more
   lopsided the faster the lamp is asked to move; and that Speed and Intensity pull on each other a little.
2. The 1998 technology article on this unit at geofex.com (updated 2010) and the same writer's building notes for a
   copy of the board.
   From them: the four phase capacitors (15 nF, 220 nF, 470 pF, 4.7 nF); the input resistors (22 k into 47 k) and the
   preamp's gain (1 + 3.9 k / 1.2 k); a stage's bias, so its headroom (3.4 V one way); the output mixer (dry and shifted
   through 100 k each for Chorus, the shifted sound through 47 k with 220 k to ground for Vibrato, into a 100 k log
   Volume pot); the lamp (28 V, 40 mA, on a 22 V rail, in the collector of a driver with 150 to 200 ohms in its emitter,
   set to "a dim orange glow" with Intensity down, "from almost dark to very bright in almost-flashes" at full); that the
   bulb's own slowness is part of the sound; that the oscillator swings wider the faster it runs; and the speed pedal's
   resistors (4.7 k in series with a 100 k pot beside 220 k), which make the slowest speed about a fifteenth of the fastest.
3. The open-source vibe in the Rakarrack effects (GPL), read for its figures and not its code: a working
   unit's cells measured swinging from about 10 k to 250 k, a cell's time of about 45 ms that shortens toward 2.5 ms as
   the light pulls it down, and a lamp time of about 12 ms (its writer says a guess).

**What is modelled.**

- **The four stages**, each exactly the paper's formula with its own capacitor, gains and cell, worked every sample
  with the coefficient gliding between the lamp's steps. With the cells at rest the checks hold Vibrato and Chorus to
  the formula within 0.1 dB from 60 Hz to 6 kHz. The stages are not all-pass: the top comes through stronger than the
  bottom and the amount moves with the cells, which is the unit's throb.
- **The lamp** as a tungsten filament: the heat going in is the current squared times a resistance that rises with
  temperature; the heat going out rises as the fourth power of temperature; the light a cell sees follows Planck's law
  at 580 nm. So a small change of current is a large change of light, the filament heats faster than it cools, it is
  slower the dimmer it is, and it never goes cold. The driver cannot pull current backwards and cannot push more than
  the 22 V rail allows, so flat out the lamp tops out at about 1700 K.
- **The cells**: each cell's resistance is a power law of the light, and the power is worked out from that cell's own
  measured average and lowest (0.74 to 0.76: ordinary for cadmium sulphide), with its measured highest as its dark
  limit. A cell is quicker the lower the light has pulled it, so its resistance falls fast and creeps back.
- **The oscillator**: a sine a little rounded, bigger at higher speeds.
- **The mixer and Volume** from the resistor values, and **headroom**: every stage flattens a signal that nears 3.4 V
  one way or 4.1 V the other. A guitar comes through nearly clean (harmonics about 50 dB down); a hot signal in front of
  it is rounded off.

It adds no delay and uses under 1% of a block.

**What is ours (assumed), plainly.**

- How many volts a full-scale sample is: 8 V (so a hard strum is about 0.8 V at the unit's jack).
- The lamp's rated temperature (2100 K, from a bulb of that rating's light for its power), its resting glow (1260 K,
  "dim orange"), how fast the filament follows (12 ms at rated heat, about 55 ms at its resting glow), and that a twelfth
  of its heat leaves other than as light.
- That a cell's measured average is its resistance with the lamp at rest, and its measured lowest its resistance with
  the driver flat out.
- A cell's time at rest (40 ms) and that it quickens with the square root of how far the light has pulled it.
- How big the oscillator's wave is at the driver: at Intensity 10 and 2 Hz, half the resting current (the driver then
  just reaches its limit); a tenth smaller at the slowest speed and a third bigger at the fastest; a twentieth of third
  harmonic in the wave.
- The slowest speed, 0.5 Hz, from the pedal's resistors under the measured top.
- The shape of the stages' flattening (the headroom figures are from the bias; how sharply it sets in is ours).

**Left out, and why.** The dulling of a guitar plugged straight into the unit's 69 k input (in the rig the guitar meets
the interface first, as it would meet a buffered pedal); the small pull of Intensity on Speed (no figures published);
hum and hiss; the differences from one unit to the next (the paper's second original scored well under its first in
listening tests, so "the" sound is one unit's).

**Checks** (`LampVibeChecks.cpp`): each cell at rest sits at its measured average; the cells' laws are a cadmium sulphide
cell's; Intensity full at the slowest speed reaches each cell's measured lowest and never passes its highest; the lamp
never reaches rated heat and never goes cold; at Intensity 7 and 2 Hz the swing covers the 10 k to 250 k measured on a
working unit; the sweep shrinks at speed; every step of Intensity widens it; a cell falls faster than it recovers and
the filament heats faster than it cools; the stages and the mixer against the formula; Chorus swells and dips the same
way every turn; Vibrato bends the pitch with the level nearly steady; Intensity 0 is still; Volume's law and where
unity sits; a guitar-sized note is nearly clean, an over-loud one is flattened unevenly, and nothing runs away.

**To hear it against the old one**: thirteen short files over Tom's own electric guitar are in the project files,
folder `vibe-listen` (never in the repository).

## The wah, from the circuit (30 December 2026)

Tom, 30 Dec 2026: the wah should be as close to the real thing as we can get, "really close to a high-end" one of the
classic kind; he likes his own analog one but has tried no others, so it need not copy his; and the sweep must stay
adjustable, because he set his real one up by moving the rack's teeth along the pot. Effect `circuitwah`
(`src/effects/circuitwah/`, in the Add list as **Wah (circuit)**) is the classic inductor wah worked out from its
circuit. **The first `wah` is untouched** and both are offered, so Tom can play one against the other and pick; his
presets still load the first one. No maker's name or model number is in the new files; the real names come only from
Tom's own `Gear names.txt`. **Not heard by Tom until he says so.**

**The rule for which pedals are offered** (Tom: reliable circuit details are "the important piece of this puzzle"): a
pedal is on the Model switch only when its part values can be backed up from published sources that agree with each
other. Two passed. Two were left out, and why is at the end of this section.

### The controls

The real pedal has a rocker and nothing else. The rocker and the Model switch are on the face; the rest is on the strip
under it, in two groups: the two parts players change inside the real pedal, and the feel under the foot.

| Control | id | What it is |
| --- | --- | --- |
| **Model** | `model` | **Classic**: the standard pedal of the 1980s to today, with its input buffer. **Sixties**: the first pedal of the late 1960s (no buffer, a little less gain, a slightly higher sweep). Only ever add a choice at the end. |
| **Toe** (the rocker) | `pedal` | 0% heel, 100% toe. The same id as the first wah's, so the expression pedal, the toe switch and the "wah sweep while held" switch job drive whichever wah a chain has. |
| **Q** | `q` | The resistor across the coil, in kilohms, 10 to 150. It starts at 33, the classic pedal's part. Bigger is a taller, sharper peak (68 is the well-known change: about 3 dB more); smaller is flatter and wider. |
| **Range** | `range` | The sweep capacitor, in nanofarads, 4.7 to 68. It starts at 10 (the classic 0.01 uF). Bigger moves the whole sweep down (22 takes the heel from 415 to 290 Hz), smaller moves it up. |
| **Heel Stop** | `heelstop` | Where on the pot's track the rocker's heel end is, 0 to 45%. It starts at 0: the whole track, as measured in a real pedal. |
| **Toe Stop** | `toestop` | Where the toe end is, 55 to 100%. It starts at 100. |
| **Gear** | `gear` | The rack moved along the pot's pinion, as Tom did on his: the same travel on another part of the track, -40 to +40% of the track. Plus is toward the bright end. Moved far enough, the pot reaches its end before the rocker does, as on a real pedal. It starts at 0. |
| **Taper** | `taper` | The pot's law: the share of its resistance reached at half travel, 5 to 50%. 15 (where it starts) is an audio pot, as the sixties pot was; 50 is a straight-line pot, which is what the modern stock pot is said to be. |
| **Glide** | `glide` | How long the pedal takes heel to toe, as on the first wah. It starts at 30 ms (a foot is not instant). |
| **Level** | `level` | -12 to +12 dB after the pedal. It starts at 0, which is the real pedal's own level: louder than the guitar going in (about 7 dB on Tom's test take). |

### What it was built from, and how sure each part is

**Classic: very well sourced.** Three independent sources agree part for part:

1. An electronics site's stage-by-stage analysis of the standard pedal (electrosmash.com): every resistor and capacitor,
   the 500 mH coil, the transistor type, the input buffer; its sums for the sweep (about 450 Hz to 1.6 kHz with a
   straight-line pot track in use, up to 18 dB).
2. A paper given at the 14th International Conference on Digital Audio Effects (DAFx-11, 2011) that models this very
   pedal: the same part values in its table, the supply as measured (8.15 V), the transistor's figures (saturation
   current 20.3 fA, forward gain 1430, reverse gain 4), and the pot **measured inside a pedal: the wiper travels from
   0.008 to 0.999 of the track**. The authors compared their model with a measured pedal and found it close.
3. The maker's own manual for the standard pedal: the peak at the heel between 350 and 450 Hz, at the toe between 1.5
   and 2.5 kHz, the most gain 19.5 dB at the heel and 19 dB at the toe, the loudest input before it distorts -8 dBV.

Ours comes out at 415 Hz at the heel and 1981 Hz at the toe, 19.6 and 18.9 dB: inside every one of the manual's
figures. A well-known measured fit of a real pedal (a university course's digital wah: 450 Hz to 2.2 kHz, the peak
four times as sharp at the heel as at the toe) agrees on the shape: ours is 3.1 sharp at the toe and 12.8 at the heel.

**Sixties: fairly well sourced.** The same circuit with a few parts different, from a builder's page that examined
original boards and lists their parts, a second builder's page that agrees, and the electronics site's analysis of the
maker's reissue: the emitter resistor 470 ohms (390 in the Classic), the bias resistor 100k (82k), a 4 uF capacitor
(4.7), no input buffer. Less sure: the transistor's figures are the middle of its data sheet (the originals varied),
the supply is taken as a fresh 9 V battery, and the coil's loss is ours (below).

### What is ours (assumptions)

- **The coil's loss.** Its copper resistance has been measured at 15 to 18 ohms, but a real coil also loses in its core.
  We use **40 ohms** for the Classic, the one value that makes the manual's two gain figures come out (17 ohms gives
  21.8 dB at the heel, too tall), and 55 ohms for the Sixties (its older coil is said to measure higher). One number
  each, at the top of `WahCircuit.h`.
- **The pot's law.** No measured curve of a wah pot was found. Taper is therefore a setting; the stops come from the
  paper's measured travel.
- **Gear in percent of the track**, not in teeth: the tooth count of the pot's pinion was not found.
- **What the pedal drives**: 1 megohm (an amp's input or the rig's next block).
- **The Sixties has no buffer**, so on a real one the guitar's own pickups and lead are part of the circuit. The rig
  cannot see them; the pedal is fed as if from a buffered source.
- **The old coils' uneven saturation** (measured on originals, by the technology article at geofex.com, but with no
  figures published) is not modelled. The transistors' own clipping is.
- The input buffer of the Classic is modelled as its low cut only (16 Hz).

### How it is built

`circuitwah::Solver` (`WahCircuit.h`, plain sums) holds the whole circuit as a list of nodes: twelve resistors, the pot, five
capacitors, the coil and both transistors, each transistor as its two junctions (the Ebers-Moll sums). Capacitors and
coil are stepped by the trapezoid rule; the four junction voltages are solved together every sample by Newton's method,
the feedback loop from the second transistor through the pot and the sweep capacitor included (that loop IS the wah:
the first transistor's gain makes the small capacitor look up to thirty times bigger to the coil, and the pot sets how
much). The pot's two halves are folded in each time the wiper moves, so a moving pedal costs little more than a still
one. Everything is worked as its distance from the circuit's resting voltages, so silence in is silence out, to the
last sample, and rocking the pedal in silence makes no sound. `circuitwah::response` is the true analog answer of the
same parts, which the checks hold the sound to.

No delay at the rig's 96 kHz. At 44.1 and 48 kHz it runs four times over (and reports the short delay that makes).
It uses 2.3% of a block at 96 kHz and 64 samples.

### The checks (`CircuitWahChecks.cpp`, 183 with the standard ones)

- A quiet sound follows the circuit's true answer within 0.3 dB (worst found 0.09 dB) at 96 and 48 kHz, for each
  model, at five pedal places and with Q and Range off their starting parts. **Change a part and this check's sums move
  with it; change the solver and this check says whether it is still the circuit.**
- The Classic against the manual: heel between 350 and 450 Hz, toe between 1.5 and 2.5 kHz, 19.5 and 19 dB within a
  decibel, the peak more than twice as sharp at the heel, the first transistor resting between 3 and 5 V (the range
  measured on real pedals).
- The Sixties' own figures, what Q and Range do, the foot's road to the pot (stops, gear, taper).
- A loud note is held as the real pedal holds it (it saturates softly near +6 dBV); a quiet one is clean.
- Glide; Range jumped between its ends makes no click; rocking in silence is silent.

### Against the first wah

| | The first `wah` (at its starting knobs) | The circuit (Classic) |
| --- | --- | --- |
| Sweep | 400 Hz to 2.2 kHz, even steps along the travel | 415 Hz to 1981 Hz; where each note sits on the travel follows the pot (Taper) |
| Peak height | The same everywhere (16 dB at Depth's start) | 19.6 dB at the heel, 18.9 at the toe |
| Peak sharpness | The same everywhere (Q 6) | Four times sharper at the heel (12.8) than at the toe (3.1): the heel "honks", the toe opens out |
| Under the peak | The plain guitar stays underneath | The bass is cut: 11 dB under the plain guitar at 100 Hz |
| Loud playing | Never distorts | Saturates softly on its own peak, as the pedal does |
| Level | The guitar's own | About 7 dB louder, as the pedal is |

The biggest differences to the ear are the changing sharpness and the missing bass.

### Left out, and why

- **The adjustable high-end pedal** (a Q knob, a range switch, a boost). Only one drawing of its circuit was found,
  traced by a hobbyist, and the forum that hosts it says it is unchecked. Its maker's manual gives the ranges of its
  switch but no parts. Its two ideas are here all the same, as the circuit's own Q resistor and sweep capacitor.
- **Tom's own pedal** (the standard pedal with the red coil). Its board is believed to be the Classic's with another
  coil, but the only figures for that coil are one hobbyist's meter readings, which their author doubts; they would
  move the sweep about 6%. If Tom ever measures his own coil, it is two numbers in `partsFor`.

### To add a model

A new set of parts in `circuitwah::partsFor` and a new choice **at the end** of `model`; the checks then need its
published figures. A pedal with a different circuit (not just different parts) is a new effect.

## The gold overdrive, from the circuit (29 December 2026)

Tom, 29 Dec 2026: he never liked the first copy (`klon`, "Klon style"), could not say why, and likes the same kind of
sound in his multi-effects pedal. Effect `horseman` (`src/effects/horseman/`, in the Add list as **Gold overdrive
(circuit)**) is the early-1990s transparent overdrive worked out from its circuit. **The old `klon` is untouched** and
both are offered; his presets still load the old one. No maker's name or model number is in the new files.
**Not heard by Tom until he says so.**

**Sources.** The pedal's widely published schematic and its part values, read through two open analyses: an
electronics site's stage-by-stage analysis (the gain stage's peak of about 40 dB near 1 kHz, the treble control's
limits, the germanium diodes' quarter volt, the rails) and a 2020 conference paper on modelling this pedal, with its
open plug-in (BSD licence; read for the circuit's values and how the stages join, our code is our own). A pedal
builder's walk-through of the circuit agreed on the gain sums.

**What is modelled, part by part** (designators of the schematic):
- **The gain stage**: C3, R6 with C5, the first half of the dual 100k Gain pot (one side of its wiper in the input's leg
  to ground, the other in the amplifier's leg with R10), R11 with C7, R12 with C8, an amplifier on 9 V. One
  `circuit::Net`, solved part by part like the studio equalisers.
- **Feed-forward 1**: R7, C16 and R19 off the gain stage's input: the clean low end into the summing point.
- **The diodes**: two germanium diodes back to back behind R13 (1k), with C9 and C10 (1 uF) and 47k into the summing
  point, solved exactly every sample (Newton's method on the one node; both capacitors by the trapezoid rule).
- **Feed-forward 2**: R5 with C4, R8, R9 with C6, the Gain pot's second half, R15 to R18, C11, C12: a clean copy that
  turns down as the drive turns up ("two knobs on one shaft").
- **The summing amplifier**: inverting, R20 (392k) with C13 (820p), on 27 V (+18 and -9 round the 4.5 V bias), so it
  leaves the bias unevenly: +11.7 and -13.1 V.
- **Treble**: the inverting shelf round a 10k pot (R21 to R24, C14). Its limits are -7.4 and +17.2 dB: the often-quoted
  -8 and +18.24 dB leave out R22 and R24.
- **Output**: C15, R25, the 10k pot and the 100k (R28) after it.

Everything up to the summing amplifier runs at twice the rig's rate (four times at 44.1 or 48 kHz), the treble and
output stages at the rig's rate. A sample is about 3.3% of a block at 96 kHz / 64.

**Assumed** (no published figure): the diodes (saturation current 2.6 uA, emission 1.6: about 0.25 V at 1 mA, a soft
knee); the gain stage's amplifier gives out at 4 V either side of its bias; the pots are linear, as the builders' parts
lists have them; the input buffer, the bypass switching and the tiny bleed through the anti-pop resistors are left out.
Volts as every drive here: 0.5 of full scale is a volt at the jack. Starting knobs: Gain 3, Treble 5, Output 1.5, about
as loud as the guitar on the checks' note.

**What it does differently from the first copy** (measured on Tom's electric take of 10 Dec 2026): the first copy
threw away most of the low end (about 10 dB less below 200 Hz than the guitar had) and added top (about 9 dB more above
3 kHz than this one at the same push), which is likely what Tom heard as "adds high end". The circuit keeps the low end
through feed-forward 1 and rolls the top off at the summing amplifier, so its Treble knob does more work: at noon it is
darker than the first copy at Tom's setting of 0.2.

**Checks** (`HorsemanChecks.cpp`): a quiet sound against the circuit's true answer (every knob at its ends and middle,
60 Hz to 6 kHz, both rates, within 0.3 dB: change a part and the check's sums move with it); the gain stage's peak
(34 to 43 dB, 700 Hz to 2.5 kHz; published about 40 dB near 1 kHz); the treble control's limits from its resistors; the
diodes' quarter volt; clean at Gain 0 and driven at 10 on a guitar-level note; and the standard drive checks.

Ids `gain`, `treble`, `output`: never rename, only add at the end.

## The round fuzz, from the circuit (30 December 2026)

Tom, 30 Dec 2026, after the gold overdrive and the photocell vibe: make everything as close to the originals as it can
be, the fuzz too ("probably the most nostalgic version, so it kind of feels nice to have it in the app"; if he later
needs another kind of fuzz, that is another effect). Effect `facefuzz` (`src/effects/facefuzz/`, in the Add list as
**Round fuzz (circuit)**) is the round two-transistor fuzz of 1966 worked out from its circuit. **The old `fuzz` is
untouched** and both are offered; his presets still load the old one. No maker's name or model number is in the new
files.

**Heard by Tom, 30 Dec 2026, on clips of his own take, and two things changed the same day** (below: "The guitar,
by Tom's ear" and "The Fuzz knob's law"). He liked the clipping. Not yet played by him on the rig.

**Sources.** The pedal's widely published schematic and parts list, read through an electronics site's stage-by-stage
analysis (the part values, where a good one rests, its input impedance, its gain, how it clips); a 2017 conference
paper that measured real germanium transistors of the pedal's type and of one other and gave their Ebers-Moll
figures, with this pedal as one of its two worked examples; and a builder's page that turned the same paper's figures
into simulator models and ran this circuit with them.

**What is modelled: the whole circuit, all eleven parts** (designators of the schematic):
- **C1** (2.2 uF) from the guitar to **Q1**'s base; Q1's emitter to ground, its collector fed by **R1** (33k) and wired
  straight to **Q2**'s base.
- Q2's collector fed through **R3** (8.2k) and **R2** (470 ohms) in a row; the output is taken between the two, so it is
  about a twentieth of what Q2's collector swings, through **C3** (10 nF) to the **Volume** pot (500k, logarithmic: a
  tenth of its track at half way).
- The **Fuzz** pot (1k) from Q2's emitter to ground, its wiper to ground through **C2** (20 uF). Fully up, the
  capacitor shorts the emitter for sound and the stage has all its gain; fully down, the whole 1k is in the emitter's
  leg and the feedback is at its strongest.
- **R4** (100k) from Q2's emitter back to Q1's base: the feedback that sets where both transistors rest and makes the
  pedal's input a very low impedance.
- **The guitar itself.** The pedal's input is so low (about 6k at full Fuzz, a few hundred ohms with Fuzz down) that
  the guitar is part of the circuit: a pickup's resistance sits in a row before C1, and the pedal's input loads it.
  The first build had the pickup's coil there too; Tom chose the sound without it (next section but one).
- **The transistors**: germanium, each as two junctions that work on each other (the Ebers-Moll equations): both
  junctions of both transistors, so Q1 running out of room, Q2 shutting off and Q2 bottoming are all in it, and the
  leakage germanium is known for comes with the equations.

Nothing in it is a curve picked to sound like a fuzz. The two transistors, the feedback and every capacitor are solved
together, exactly, every sample: Newton's method on the four junction voltages, with the rest of the circuit worked
down beforehand to a small table (what `circuit::Net` does for the equalisers; that class cannot be used here because
the transistors sit inside the feedback loop, so `FaceFuzz.cpp` has its own). It runs at twice the rig's rate (four
times at 44.1 or 48 kHz). The original is a PNP circuit on a positive ground; ours is its mirror image with the sound
turned over going in and coming out, which is the same thing. A sample is about 2.8% of a block at 96 kHz / 64 (the
solver starts each sample where the junctions are heading, so most samples take one step).

**Measured, and ours** (the constants at the top of `FaceFuzz.h` say which is which):
- *Measured* (the paper, on a real part of the pedal's type): the junctions' emission coefficients (1.168 forward,
  1.171 reverse), the reverse current gain (4.568), the thermal voltage (25.5 mV).
- *Ours, as a builder picks a pair*: the saturation current (1.2 uA) and the forward gains (70 for Q1, 120 for Q2).
  The measured part's own 23.75 uA and gain of 45 are a leaky reject: with them the circuit rests with Q2 all but shut
  (its collector at -8.3 V), a pedal that sputters. The published analysis gives the gains builders choose (70 to 80
  and 110 to 130) and where a good pedal rests (Q1's collector at -0.5 to -0.7 V, Q2's at -4.5 V, half the battery);
  with 1.2 uA and 70 / 120 ours rests at -0.66 and -4.79 V. A check holds it there.
- *Ours, and Tom's pick by ear*: **the guitar is a pickup's resistance, 6k, with its volume full up, and no coil.**
  The rig only ever sees the voltage the guitar gave an input that does not load it, so the guitar's own impedance
  has to be assumed, and it matters more than any other figure here. One number at the top of the header
  (`pickupOhms`).
- *Ours*: **the Fuzz knob's law** (`fuzzTaper`, `fuzzSpread`). The pedal's pot is a plain one.
- *Ours*: the battery is a fresh 9 V with no resistance of its own; the Volume pot's wiper feeds something that does
  not load it. Volts as every drive here: 0.5 of full scale is a volt at the guitar.
- Left out: the transistors' small capacitances (the paper found them to matter least, and to soften the very top a
  little), and how they change with heat.

**The guitar, by Tom's ear (30 Dec 2026).** The first build put a whole single-coil pickup in front of C1: 6k and a
coil of 2.5 henries. Into this pedal's low input a coil loses its top, which is part of why a real one can sound
woolly, and how much depends on the guitar. Tom plays humbuckers and single coils, so no one coil is right. He heard
his own take both ways at Fuzz 10 (clips 03 and 07 of the first listening set; 07 was the same circuit with the coil
made a thousandth of a henry, which is no coil at all for sound) and said: "The pickup removed tone, the brighter
tone, is much better ... let's roll with the pickup removed thing." **So the coil is out of the circuit**: its point
and what it remembered are gone from the solver (eight points and three capacitors, where there were nine and four),
not set to a small number. The new Fuzz 10 against the clip he picked: the same to 63 dB under the sound (the last
trace of that thousandth of a henry). The 6k stays: it is what the pedal's low input pulls against, and with the
Fuzz knob it sets the gain.

**The Fuzz knob's law (30 Dec 2026, ours).** Tom, on the same clips: "5 was like pretty clean still, and 10 was way
too distorted." The pedal's Fuzz pot is a plain 1k pot, and the gain is very nearly one over (a little + the part of
the track left above the wiper), so on a plain pot nearly everything happens at the top: measured on the circuit's
own answer at 1 kHz, the gain from the guitar is 16.7 dB at 0, 22.4 dB at 5 and 46.2 dB at 10, and 12 of those dB
are in the last tenth of the turn. `FaceFuzz::fuzzTaper` is the law between the knob and the pot's wiper:

    wiper = 1 - (30 ^ (1 - knob) - 1) / 29        (knob and wiper 0 to 1; 30 is `fuzzSpread`, the gain's whole range)

which makes the gain rise by the same 3 dB for every number on the knob (a check: every step is 2.7 to 3.0 dB).
**Fuzz 0 and Fuzz 10 are the pot's own two ends, exactly, so the pedal at full Fuzz is the pedal.** Builders fit a
pot of this kind (a reverse logarithmic one) to this circuit for the same reason. Measured on Tom's take (the share
of the sound coming out that is not the guitar's own notes, by how well the output follows the input):

| Fuzz | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| wiper, % of the track | 0 | 30 | 51 | 66 | 77 | 85 | 90 | 94 | 97 | 99 | 100 |
| gain, dB | 16.7 | 19.6 | 22.6 | 25.5 | 28.5 | 31.5 | 34.5 | 37.5 | 40.5 | 43.5 | 46.2 |
| bent share, the new law | 0.7% | 2.4% | 6.1% | 11% | 17% | 23% | 28% | 32% | 35% | 37% | 39% |
| bent share, a plain pot | 0.7% | 1.0% | 1.5% | 2.4% | 3.8% | 5.8% | 8.8% | 13% | 19% | 28% | 39% |

The top of the knob still closes up in how fuzzy it sounds (from 7 the take is nearly all bent whatever the gain):
that is the pedal running out of room, not the law. **What a number on the knob means changed with this build**; Tom
had no preset or song saved with this effect.

**How it cleans up, honestly.** A softer note comes out cleaner, as on the pedal: at Fuzz 5 a note 30 dB softer has a
fortieth of the harmonics. But the real pedal's famous clean-up is more than that. Turning the guitar's own volume down
puts tens of kilohms of the volume pot in a row with the pickup, and into this pedal's low input that takes far more
signal away than it takes from an amp (about 24 dB for a turn that would cost an amp 11), and brightens the sound as
it does. **The rig cannot see where the guitar's volume knob is**, only that the signal got smaller, so our pedal
answers a rolled-back guitar as it answers soft picking: cleaner, but at full Fuzz not clean. The listening clips of
30 Dec 2026 have both, side by side. The honest way to the real thing would be a third knob under the face that puts
the guitar's volume pot into the circuit. **Tom's answer, 30 Dec 2026: not wanted, he uses the knob on his guitar.**

**Checks** (`FaceFuzzChecks.cpp`): a quiet sound against the circuit's true analog answer (the transistors' slopes at
rest, the whole network with the guitar's resistance, 40 Hz to 6 kHz, Fuzz at its ends and middle, both rates,
within 0.3 dB; it comes within 0.001); where the circuit rests against the published figures; what the guitar sees
looking in (6.5k at full Fuzz, published 5.2k to 8.4k) and the gain at the input socket at full Fuzz (51.7 dB,
published about 48), two bench figures that have nothing of the guitar in them; the Fuzz knob as the gain; **the Fuzz
knob's law** (its ends the pot's ends exactly, only ever upward, every number's step of gain within a fifth of even,
and a played note at a guitar's level a middling fuzz at 5); the Volume pot's taper; a soft note against a hard one; which side of the wave bends at which
level (the first bend on one side only, a middling note squared evenly, a hard one lopsided); the most it can put
out; and what every drive must do. The standard checks run on it too: full-scale noise, jumped knobs, silence out of
silence (every capacitor starts as it rests, so there is no thump at a start), the processor time.

Starting knobs: Fuzz 10 (as most players leave it) and Volume 6, about as loud as the guitar at the level of Tom's
takes. Ids `fuzz`, `volume`: never rename, only add at the end.

## The FET limiter, from the circuit (30 December 2026)

Tom, 30 Dec 2026, wants this compressor to sound just like the real unit, "as close as possible". The first copy (`comp`)
had the original's knobs and times but not its way of working: it measured the sound going in and turned it down by a
drawn curve. The real unit has no curve in it. **A switch, `circuit` (on screen **Circuit**, on the strip under the
face beside Mix and SC HPF), puts the real unit's gain reduction loop in the compressor's place, worked out from its
circuit.** **Not heard by Tom until he says so.**

**Tom's sounds do not change until he throws the switch.** The compressor is in about 99 of his saved chains. The
switch starts off in the effect, a preset or song saved before it has no line for it and so reads as off, and **off is
the compressor of every build before, sample for sample**: a check holds it against a copy of the old sums kept in
`CompCircuitChecks.cpp` (`asBefore`, never to be changed), over 1.3 million samples at both rates and five settings
(the starting knobs, Tom's electric and vocal sounds, 20 to 1, all buttons in). **A compressor newly added to a chain
starts with Circuit on**: the page's Add and the laptop's Add button make the new slot through `SlotModel::fresh`
(`src/effects/Chain.h`), which writes `circuit=1` into the chain in so many words, so the choice is saved with it. The
compressor slot on the mixer's channel strips was left alone (Circuit off there), so no act changes; that is Tom's to
ask for.

**Where a new one starts (Tom, 31 December 2026).** Tom listened and picked the circuit: "New circuit with same input
setting at ratio of 4 for a starting point but level match the input". So a compressor newly added to a chain now
arrives at his own electric setting, on the circuit, and no louder or quieter than the guitar with it switched off:

| Setting | A new one in a chain | The effect's own start, as before |
| --- | --- | --- |
| Circuit | on | off |
| Input | 4.4 dB | 0 dB |
| Ratio | 4 | 4 |
| Attack | 2.55 | 3 |
| Release | 5 | 5 |
| Mix | 82.7% | 100% |
| Output | -3.75 dB | 0 dB |

- **The Output was measured, not guessed**, the way the drives' bypass levels were ("Swapping drives" below): Tom's
  own dry take, turned down 24 dB to the rig's real level, through the compressor's own code at these settings, and
  Output moved until the hearing model (time-varying Zwicker loudness) said it was as loud as the dry take. At
  -3.75 dB the two are within a fiftieth of a dB. On that take the guitar barely reaches the 4 to 1 threshold at
  Input 4.4, so the compressor is mostly a touch of level and colour there; a harder hand compresses more.
- **No saved sound changes.** Only `SlotModel::fresh` (`src/effects/Chain.cpp`) knows these numbers. The effect's
  own starting values in code are untouched, so a preset or song that never wrote a knob down reads as it always
  did (a check in `CompCircuitChecks.cpp` holds both halves).

**Moving the saved compressors to the circuit: `tools/comp_to_circuit.py`** (Tom: "maybe do the same for all
instances in the app"). **Not run on the rig until Tom says so.** It works like the other move scripts:

1. `python3 tools/comp_to_circuit.py ~/Documents/GigRig` lists what it would do and changes nothing.
2. Add `--go` and it does it. A copy of every file it changes goes first into a folder "Before circuit compressor"
   beside it.
3. `--undo` puts every copy back.

**How every move script's `--undo` works** (1 Jan 2027; `tools/_keep.py`, shared by all of them): the files are read and
written byte for byte, so a line the script did not touch keeps its line end and any odd character. `--go` notes a
fingerprint of each file it wrote. `--undo` first copies each file it is about to write over into `Before undo <time>`
inside the kept folder, puts the kept copies back, lists every file that was changed after `--go` (those later changes
are in that folder), and renames the kept folder `... (undone <time>)`, so the next `--go` starts afresh. Nothing is
deleted. `pedals_to_circuit.py` and `bd_to_circuit.py` also move `bank 2 switch` rows now; a fuzz preset with no
`fuzz=` line is worked out at the old fuzz's own start (7), and the old wah's Glide and Level carry over.

- Every `comp` in **Effect presets** that does not already say `circuit=1` gets it, every knob kept.
- **Output is moved so the compressor is as loud as it was**, so the balance of his sounds holds. The circuit and
  the first compressor do not turn the sound down by exactly the same amount at the same knobs. The script holds a
  table of the difference, measured on Tom's dry take with the same hearing model, at every Ratio, Input 0 to 30 dB,
  Attack 1 to 7 and Release 1 to 7 (its header says exactly how). At Ratio 4 the difference is under a quarter of a
  dB at the Release settings Tom uses (up to about 1 dB at the slowest Release with the Input pushed hard), at 8 to 20 the first compressor was up to 4.6 dB louder with the Input pushed hard, and with all
  buttons in the circuit is 1 to 5 dB louder. A move smaller than 0.05 dB is left out.
- **On Tom's files as backed up on 8 December** it would change 23 presets and no song. All 23 are at Ratio 4 with
  a gentle Input, so each gets `circuit=1` and keeps its Output (the difference is 0.04 dB at most).
- A **song** that sets a compressor's own knobs gets its own Output line worked out for those knobs, and a line
  `set = chain N / comp / circuit = 1`. A song that only switches a compressor on or off takes the preset's.
- **The mixer's channel strips are not touched** (the `comp` slot in the files under Mixer/Acts). They were left on
  the first compressor on purpose, and that is still Tom's to ask for.
- The table is a guitar's. On a voice or a bass the figures are close, not exact: listen once after the move.

**What the switch puts in** (`src/effects/comp/FetLimiterCircuit.h`, plain sums; `Comp1176::runCircuit`):
- **The divider.** The sound goes through a 27k resistor with a field-effect transistor from there to ground. The
  transistor is a resistor that the voltage on its gate sets; half of the sound across it is fed to its gate (two
  2.2M resistors), which cancels most of its own bending. What is left of that bending, because two resistors are
  never quite equal, is the unit's colour: nearly all second harmonic, and more of it the harder it works.
- **The loop.** The detector listens AFTER the transistor has turned the sound down (feedback), through two diodes
  that are held back by a bias voltage, and charges one 0.22 uF capacitor through the Attack control (470 ohms plus a
  25k pot). The capacitor's voltage is the transistor's gate voltage; it leaks away through the Release control (270k
  plus a 5M pot). The whole loop is solved together at every sample, so it is as quick as the real one and never
  overshoots.
- **Nothing is a ratio or a knee.** The ratio buttons change how loud the detector hears the sound and how far its
  diodes are held back. The curves, the softer bend at 4 to 1, the attack that is far quicker than its resistor and
  capacitor alone would be, a loud hit caught sooner than a soft one, a deep squeeze that lets go slowly at first, a
  fast Release that follows the single swings of a low note and so adds grit to it: all of that is what the loop does
  by itself. None of it was added.
- **All buttons in** moves the detector's bias and pulls the transistor's resting place further off, as the maker
  describes ("the bias points change", "a lag on the attack", a ratio "between 12 and 20 to 1"). A sudden loud note
  gets through for the first couple of thousandths of a second and is then grabbed hard, and the distortion climbs to
  about 2% at the fastest Release.
- **Input drives it, Output is after it.** Input sets how hard the sound hits the loop (there is no threshold knob,
  as on the unit). The detector's tap is before Output, so Output changes the level and nothing else. After the loop:
  the output amplifier's small second harmonic (half a percent at full level), its ceiling, and the output
  transformer's roll-off under 20 Hz (1 dB down at 20 Hz, the manual's figure).
- **SC HPF** works inside the loop: the detector hears the sound with its lows cut, the sound itself keeps them.
  **Mix** blends the dry sound back as before. The meter reads the loop's own reduction.
- With Input at 0 it starts to work at the same level as the old compressor's 4 to 1, so throwing the switch on a
  saved sound gives about the same amount of reduction (on Tom's electric take at his knobs: 12.3 dB on average
  against 12.1). The switch cross-fades over a fiftieth of a second and never clicks.

**Where each figure comes from.**
- *Published by the maker* (the original's manual for the finished unit's figures, the reissue's manual for the
  drawings with their part values): the 27k and the two 2.2M; the 0.22 uF, 470 ohms + 25k, 270k + 5M; the resting
  place of the transistor ("1 dB of loss at rest"); thresholds 1 dB apart from button to button; attack "less than
  20 millionths of a second to 800", release 50 ms to 1.1 s for 63% of the way back; under 0.5% distortion while
  limiting at the slowest Release; within 1 dB from 20 Hz to 20 kHz.
- *Measured on a real unit* (a 2017 conference paper): the distortion of a 1 kHz note held 10 dB down at every place
  of Attack and Release, at 4 to 1 and with all buttons in.
- *Ours, and how sure:*
  - The transistor's own figures (the middle of its data sheet). They are not heard by themselves.
  - How big the sound is on the transistor (7.8 thousandths of a volt where 4 to 1 starts), and how unequal the two
    2.2M resistors are (5.5%). Both were set so the model shows the measured distortion at 4 to 1. Fairly sure.
  - Each button's detector level and bias. **These are fitted, not read from the drawing**: the resistor ladders the
    buttons tap are published, but taking their values as they stand spread the four thresholds over 9 dB where the
    manual has them 1 dB apart, so we do not know the levels round them well enough. Each pair is the one that gives
    4, 8, 12 or 20 to 1 between 10 and 20 dB over the threshold. The curves are therefore the manual's own.
  - All buttons in: three figures of ours, set to the measured distortion and the maker's "12 to 20". The least sure
    part.
  - The tapers of Attack and Release (even steps of time across the turn), the diodes (an ordinary small silicon
    diode), the output amplifier's ceiling.
- *Left out:* the input transformer's own colour, the wild swing of the real meter with all buttons in, and the
  Attack knob's "off" click (ours has no such place).

**Against the published figures** (the checks' own lines):

| | The model | Published |
|---|---|---|
| Ratio between 10 and 20 dB over the start | 4.00, 8.00, 12.00, 19.99 | 4, 8, 12, 20 |
| Where each button starts | 1 dB later each | 1 dB later each |
| All buttons in | 16.5 to 1 | "between 12 and 20" |
| Release, 63% of the way back | 59 ms at 7, 1.16 s at 1 | 50 ms to 1.1 s |
| Attack, a note 20 dB over at 20 to 1, to within 3 dB of settled | 21 millionths of a second at 7, 219 at 1 | "less than 20 to 800" (no yardstick given) |
| Distortion, 1 kHz held 10 dB down, 4 to 1, Release 1 / 5 / 7 | 0.152% / 0.189% / 0.228% | 0.150% / 0.170% / 0.275% (measured) |
| The same with all buttons in | 0.22% / 0.80% / 2.02% | 0.32% / 0.65% / 2.22% (measured) |
| Worst distortion at the slowest Release, 50 Hz to 5 kHz | 0.33% | under 0.5% |
| 20 Hz against 1 kHz | 0.97 dB down | within 1 dB |

At 48 kHz the fastest attack is 42 millionths of a second, because two samples are that long.

**Checks** (`CompCircuitChecks.cpp`, 21 of them, run with the compressor's own): off against the kept copy, to the
sample; the switch last in the list, off to start, absent from an old preset, written on by a fresh add; every line of
the table above; the softer bend at 4 to 1; Output after the detector's tap; no overshoot at 96, 48 and 44.1 kHz; the
timing following the playing; the low-note grit at a fast Release; the lag with all buttons in; SC HPF inside the
loop; Mix at 0; the switch thrown while playing; full-level noise at every button; and its work, 0.5% to 0.7% of a
block at 96 kHz / 64 at its hardest (budget 5%). The standard checks pass with the switch off and on.

**Clips for Tom** are in the project files, folder `fet-comp-30-dec` (his electric take and his acoustic take: dry,
old, Circuit at the same knobs, both at about 6 dB of reduction, all buttons in; every clip matched in level).

Ids: `circuit` was added after `listencut`. Never rename, only add at the end.
## The blue overdrive, from the circuit (30 December 2026)

Tom, 30 Dec 2026, on the first blue overdrive (`bd`): the clipping was pretty good "but the tone was a bit muddy", so
he made up for it with the EQ and the pedal's Tone, which then has to move whenever he swaps drives. He wants a drive
he can swap in and have sound good straight away. The investigation of that day (project files,
`drive-tone-30-dec/Drive tone report.md`) found the mud is the first copy's own and not the pedal's: the real circuit
lets only the upper half of the guitar reach its clipping at full strength, and the first copy sent all of it in.

Effect `bluescircuit` (`src/effects/bluescircuit/`, in the Add list as **Blue overdrive (circuit)**) is the blue
overdrive pedal of 1995 worked out from its circuit. **The old `bd` is untouched** and both are offered; his presets
and songs still load the old one. No maker's name or model number is in the new files. **Not heard by Tom until he
says so.**

**Sources.** The factory's own drawing in the pedal's service notes, read part by part; three builders' parts lists
that repeat it; an electronics site's stage-by-stage analysis with its measurements of each stage's gain; and the
pot makers' data sheets for the pots' tracks. Where the three lists disagreed the factory drawing was the judge:
- the resistor at the foot of the tone network between the stages is **15k** (one list said 18k);
- of the two treble capacitors after the second stage, the one across the 5.6k resistor is **6.8 nF** and the one to
  ground is **5.6 nF** (two lists gave 5.6 nF for both);
- the Tone pot's clockwise end is the end the sound arrives at: **clockwise is brighter**.

**What is modelled** (in the order the sound goes through):
- **The way in**: the input resistor and capacitors and the two 100k and the 220k resistors on the way to the first
  stage (a `circuit::Net`, at the rig's own rate).
- **The first gain stage**: the pedal's "op-amps" are not chips. Each is three transistors, two JFETs and a PNP, with
  its own resistors, and each is solved as that: every resistor and capacitor of the stage and both junctions of the
  PNP. Its gain is set by one half of the **Gain** pot (250k) over 1.5k and 0.15 uF, and that capacitor is the heart
  of the pedal's tone: **the stage has its full gain only above about 700 Hz**. At full Gain it gives 42.5 dB at
  2.5 kHz and 14 to 16 dB less at 100 Hz, so the low strings go into the clipping far weaker than the high ones and
  cannot turn to mud there.
- **Between the stages**: the fixed tone network (it takes about 17 dB away and shapes the middle) and **the four
  diodes**, two each way to ground, which only clip when the first stage is driven hard.
- **The second gain stage**: the same three transistors, the other half of the Gain pot over 2.2k and 1 uF, about
  40 dB at full Gain and flat from 100 Hz to 6 kHz. Most of the pedal's overdrive is this stage and the first one
  running out of room against their 8 V supply, which they do nearly evenly at both ends: that is why the pedal's
  harmonics are mostly the odd ones and why it cleans up when the guitar is played softly.
- **After it**: the treble network, the **Tone** pot (10k) and the **Level** pot (100k), all hanging on the second
  stage's output as they do in the pedal and solved with it. Tone only works on the top, above about 1 kHz: from 0
  to 10 it moves 5 kHz by 15 dB and 100 Hz by nothing. It never adds bass.
- **The output amplifier** (a `circuit::Net`): flat, but for a narrow lift of 5.7 dB at 125 Hz made by one
  transistor wired as a coil. It puts a little weight back after the clipping, where it cannot make mud.

The two stages are solved exactly, every sample, by Newton's method on the transistors' voltages, with the rest of
each stage worked down beforehand to a small table (as the round fuzz does; the sums are in `Works.h`, written so the
checks can work the same circuit out a second way). It runs at twice the rig's rate (four times at 44.1 or 48 kHz).
A sample costs about 7% of a block at 96 kHz / 64 on the machine where the round fuzz costs 3.8%: there are two
stages, each as big as that whole pedal. Its budget in the checks is 14%.

**Published, and ours** (the top of `Works.h` says which is which):
- *Published* (the factory drawing, the three lists agreeing with it): every resistor, capacitor and pot value, the
  pots' kinds (Gain and Level "A", the audio track; Tone "B", a straight track), the 8 V supply and its 4 V bias.
- *Published* (the pot makers' data sheets): an "A" track has 15% of its resistance at half way round.
- *Ours*: the curve of the "A" track between its ends and that point (a smooth one through it).
- *Ours*: the transistors' own figures. The JFETs are the drawing's type at the middle of its data sheet (4 mA,
  0.55 V to shut off); the PNP and the diodes are ordinary small silicon parts. These move where the stages rest
  and how sharply they hit their stops, not the tone: the gains and filters are set by the resistors and capacitors
  round them, and the checks hold those to the published figures.
- *Ours*: the transistor after the input socket, the electronic bypass switches and the two followers at the output
  pass the sound on as it is; the output amplifier runs out of room near its supply, gently.
- *Ours*: the transistor inside the 125 Hz lift is taken as its slope at rest (it only ever sees a small sound).
- Volts as every drive here: 0.5 of full scale is a volt at the guitar.

**How loud, and where Level starts.** At the level the rig's input really sees (Tom's listening take turned down
24 dB) the pedal at Gain 5, Tone 5 is as loud as the guitar with Level a little under 2, and that is where it starts:
**Level 2, Tone 5, Gain 5** (2.9 dB over the guitar on his take). That is low on the knob, and it is the same on every
circuit pedal: by our rule of a volt for half of full scale, the rig's guitar is a quiet guitar. It changes nothing in
the sound; it only means Level lives in the bottom third of its turn. A rig-wide "what is a volt" setting would move
it, for all the circuit pedals at once: not built, Tom's to ask for.

**Checks** (`BluesCircuitChecks.cpp`, 20 of its own beside the 20 standard ones): a quiet sound against the circuit's
true analog answer (the transistors' slopes at rest, both stages with everything that hangs on them, the way in and
the output amplifier; 60 Hz to 6 kHz, every knob at its ends and middle, both rates, within 0.3 dB: it comes within
0.11, and within 0.28 at 10 kHz); each stage's gain and where its low end starts against the published figures; the
lift's size and place; that Tone is brighter clockwise and leaves the bass alone; the pots' tracks; where a stage
rests (4.07 V on a 4 V bias) and how far it swings (0.1 to 7.97 V); that the solving never gives up, even on
full-scale noise at full Gain, and that a loud chord comes out as when every sample is solved a hundred thousand
times finer (115 dB under the sound); clean at Gain 0, driven at 10, the harmonics mostly odd. Change a part and
the checks' own sums move with it.

**Moving Tom's sounds over, when he has picked.** `tools/bd_to_circuit.py` (list first, `--go`, `--undo`; a copy of
every file it changes is kept in "Before circuit blue overdrive") turns each `bd` in his presets and songs into
`bluescircuit`: Gain and Tone the same numbers, Level set so the pedal is as loud as the old one was on his take. His
saved setting (Gain 6.55, Tone 5.9, Level -11.3 dB) becomes Level 1.36, which measures within 0.2 dB of the old one.
**It has not been run on his files, and `bd` is not retired: both wait for his ears.** The listening clips of 30 Dec
2026 (project files, `drive-tone-30-dec/`, B1 to B10) have the two side by side at his setting, alone and into his
break-up and clean amp captures, every clip at the same loudness.

Ids `level`, `tone`, `gain` (the panel's order): never rename, only add at the end.

## The green overdrive's tone stage, from the circuit (30 December 2026)

The same day. The first-batch overdrive `ts` already followed the pedal's circuit in its clipping stage (the 4.7k and
0.047 uF that keep the lows out of the clipping, the diodes, the 51 pF, the clean signal underneath). Its tone stage
did not: it was a fixed roll-off near 2.9 kHz and a shelf, picked by ear. **A switch, `circuit` (on screen
**Circuit**, on the strip under the face beside Low), puts the pedal's own tone stage in its place.**

**Tom's sounds do not change until he throws the switch.** It starts off, a preset or song saved before it has no
line for it and so reads as off, and **off is the tone stage of every build before, sample for sample**: a check
holds it against a copy of the old code kept in `TubeScreamerChecks.cpp` (`asBefore`, never to be changed), over
half a million samples at both rates, at the starting knobs, at Tom's saved sound and at the knobs' ends. Nothing in
`conform`-style loading was needed: a missing setting keeps its starting value (`SlotModel`).

**What the switch puts in, part by part** (the published schematic's values, one `circuit::Net`):
- 1k from the clipping stage to the second amplifier's + input, 0.22 uF from there to ground: the pedal's main
  roll-off, "723 Hz" in every write-up. The 10k that biases that input sits beside the 1k, which the write-ups leave
  out of their sums: with it the corner is 796 Hz and everything is 0.83 dB lower.
- The 20k **Tone** pot strung between the amplifier's two inputs, its wiper to ground through 220 ohms and 0.22 uF;
  1k from the output back to the - input. Tone down, the wiper's network is one more roll-off across the + input.
  Tone up, it is in the feedback and lifts the top back, level to about 2 kHz, falling again above 3.3 kHz.
- 1 uF into the 100k **Level** pot. Level stays in dB, as the setting always was; **+11.4 dB is where the real knob
  is full up**.

It runs at the inner rate, straight after the clipping (it bends nothing, so it may sit before the way back down),
where it needs no correction to match the real circuit. Throwing the switch dips the sound for 4 ms each way, so it
never clicks.

**Ours:** the Tone pot's taper. The real pot's track is slow near both ends and quick through the middle, and the
circuit needs that (the wiper's network only works within a kilohm or two of either end); its exact curve is not
published, so ours is a logarithmic track from each end (`toneTaper`). The amplifier is taken as perfect; the output
buffer is left out.

**What it does differently** (measured on Tom's electric take, at his saved knobs: Drive 6.65, Tone 6.6, Low 3): the
real tone stage is darker than the first copy's at the same knob. It has about 5 dB less above 2 kHz; **Tone at about
9 on the circuit is where 6.6 was on the old one.** The real pedal at noon is 14 dB down at 4 kHz: that is the
smooth, middly sound it is known for.

**Checks** (`TubeScreamerChecks.cpp`): off against the kept copy, to the sample; the switch last in the list, off to
start, and absent from an old preset; on, a quiet sound against the tone circuit's true analog answer (100 Hz to
10 kHz, five places of the knob, both rates, within 0.3 dB; it comes within 0.08); the lows 0.83 dB down whatever the
knob; the first roll-off alone at half way; Tone up and Tone down as described above; the pot's taper; the switch
thrown while playing; the mid hump still there with it on.

Ids: `circuit` was added after `low`. Never rename, only add at the end.

## Stereo from a chain (28 December 2026)

Tom, 28 Dec 2026, after hearing the rack chorus: he wanted it on a footswitch like any pedal, and still in stereo in
his recordings. His pick of three ways: **the pedal sits in the chain, and its stereo part travels unseen.** The same
day he asked that every stereo effect get the same road ("basically all of them have a place"), so it is built for
all of them. **Not heard by Tom until he says so.**

**What it does, in plain words.** A chain is still one signal. The room on one speaker, a wedge, a fill, the looper,
the mixer's reverbs and delays and a direct out hear a chain exactly as they always did, to the last sample. But a
stereo effect in a chain (the spatial chorus, the classic digital reverb, the plate, room and hall, and every delay
with a Width or a Pan, with its **Width** up) now also hands on its stereo part, and that part reaches everything
that plays left and right: **a main mix on Out 1 + 2 with Stereo on, the recording mix (always, even with the main
mix mono), stereo monitors and the in-ears.** Nothing shows on any screen and nothing is to be set: put the effect in
the chain, give it a footswitch on the Switches screen (**FX on/off**), and turn its Width up.

**Loops are in stereo too** (step two, built the same day). A loop recorded with a stereo effect on keeps that
effect's stereo part beside it, layer by layer: record a loop with the chorus on and the loop plays back wide in the
recording mix, the in-ears and a stereo main mix; overdub with the chorus off and that layer is narrow, as played.
**The loop itself is the one signal it always was**: a wedge, a fill and a main mix on one speaker play a loop
exactly as before, to the last sample (checks). Two things to know: after a crash a loop comes back as the one
signal (its stereo part is not kept on the disk), and the looper now holds twice the memory (about 3.3 GB at
96 kHz in place of 1.7 GB; the W1 has 16 GB).

**The report says when it is at work.** Under a chain's line in the Effects part of the report (Copy report), a line
starting `Stereo:` says for how many seconds since the start that chain has handed the mixer a stereo part. No such
line means no stereo part ever left that chain: the effect's Width is at 0, the effect is off, or something after it
in the chain ended it (the table below).

**What comes after the stereo effect in the chain decides how far the stereo part gets:**

| After it | What happens to the stereo part |
| --- | --- |
| An EQ (`eq`, `peq`, and the two studio equalisers `consoleeq` and `programeq`), a volume pedal, a tremolo | It goes through them as the sound does: left and right come out as if each had gone through alone. |
| A compressor or a gate (`comp`, `la2a`, `gate`) | It is turned up and down with the sound. The compressor listens to the chain's own sound only, so that is squeezed exactly as before. |
| A delay or a reverb | It goes round untouched. The echo or the tail is added to the one signal (unless that effect is stereo too, with its own Width). |
| An amp, a drive, a fuzz, a pitch effect, another modulation, a Split | It ends there: the chain is one signal from that point, as before. |

So a stereo effect belongs **after the amp**, where a studio would put it. Before the amp it is mono, as a stereo
pedal plugged into one amp is.

**For a developer.** `fx::Chain` always could collect a side signal (`setSide`: half of left minus right; the chain's
own sound is the sum). What is new:

- `Effect::SideRule` (`ends`, `passes`, `rides`, `follows`; `src/effects/Effect.h`) is what an effect does with a side
  signal made earlier in its chain. An effect with a tail starts as `passes`, every other as `ends`. `rides` and
  `follows` take it as a second channel (`Effect::processCarrying`); a `follows` effect listens to the first channel
  only (`listened()`). **Such an effect must give the first channel the same samples with or without a second**: a
  standard check holds every one to it, and a `rides` effect to "left and right each put through it alone".
- `Chain::runBuilt` applies the rules, fades a side across when an effect is switched, and keeps the riding effects
  running on silence for half a second after a side stops (`sideWarm`), so they start clean the next time.
  `Chain::carrySide` hands a chain a side signal made elsewhere.
- `EffectsRack::looperSides` is each socket's side signal, with the chain's level, compare fades, BASS switch level
  and on/off fade. `AudioEngine` hands it to `Mixer::setChainSides`; `Mixer::stripChannels` carries it through Trim
  and the strip's blocks (the strips are chains: gate, enhancer and compressors follow, the EQ rides; the saturator, switched on, ends it), and
  `Mixer::process` adds it, left plus and right minus, only to outputs that are not mono, the recording mix and the
  in-ears, with the channel's fader, pan, keyed compressor and the tuner's fade. An in-ear channel takes none.
- **No stereo effect sounding in any chain: not one sample more is worked on.** Checks: the standard one, the chain's
  (part `effects`) and "stereo from a chain" (part `mixer`).
- A new effect: say `rides` only for a filter or a level that treats each channel by itself, `follows` for a level
  set by listening, and leave everything that bends the sound at `ends`. The one exception is
  `warmth` (on the channel strip until 28 Dec 2026): it bends the sound gently, so with a side beside it it runs a second warmth on the left side and on the
  right side (its own filters) and hands on half of what lies between them, which is what the check asks of `rides`.
- **Side twins** (28 Dec 2026, Tom: the two studio equalisers must carry the stereo part as the curve EQ does). An
  effect that bends the sound gently and holds a great deal between samples (`consoleeq`, `programeq`: each a
  circuit) says `rides` and hands out two more of itself from `makeSideTwin()`. `Effect::processCarrying` then puts
  the sound through the effect alone (the samples it always gives), the left side and the right side through the
  two twins with the effect's settings as they glide, and hands on half of what lies between them. The twins work
  only while a side is carried. When one starts after a gap each twin is first given the effect's own state
  (`copyStateTo`, which **must copy everything the effect remembers between blocks and everything it has worked out
  from its settings**: a member left out is a click or a wrong curve on the stereo part, and the standard `rides`
  check is what catches it), so it starts exactly where the sound is. Twins are made in `prepare`, never on the
  sound thread.
- The report's `Stereo:` line is `EffectsRack`'s `playedWide` (a count of samples, one add in a block). Never rename
  the word.
- **Loops in stereo** (`Looper::setSides`): every lane of every track has a hidden **side lane** (lanes
  `maxLoopLanes` and up, `Lane::side`). It listens to the side signal of the same sockets
  (`Mixer::loopSides`, the channel's side after its strip, where the looper hears the channel) and is written by
  the very loops that write the lane: the ring, a first recording, the join's blend, an overdub, the fold, a
  clear's fade. So a lane and its side lane can never drift apart: **handed the very signal its loop is recorded
  from, a side lane plays back exactly as the lane does, sample for sample** (a check, part `looper`).
  `Track::wide` says which side lanes hold something, so a loop with no stereo part is played with not one sample
  more work. A side lane is played to the mixer's side bus for its socket (`Mixer::laneSideBuses`, cleared by the
  looper only when it plays into one) and the mixer adds it to the channel's side signal where the loops rejoin.
  With the mixer off nothing is recorded or played of it. Crash recovery keeps the lanes only: a loop put back
  after a crash has no stereo part. The report's track line ends ", in stereo" for a loop that holds one.

## Split and Join: a DI side and an amp side (27 December 2026)

Tom's bass sound (round 6, file 5 of the listening pages): the bass goes two ways, a clean DI with a touch of chorus and
an amp with its cab, and the two are blended. A chain is one row, so three blocks mark the two sides inside it:

    ... Split  [DI side effects]  Amp side  [amp side effects]  Join ...

- `split` starts the DI side; `splitamp` starts the amp side, which is fed the sound as it reached Split; `join` blends.
- **Join** has Blend (0 = the DI side alone, 100 = the amp side alone, 50 to start) and Align (-5 to +5 ms, the DI side
  later or earlier). Each side's delay (an amp model's 10 samples, a drive's filters) is added up as the row runs and the
  quicker side held back to meet the other, so the two never comb; Align is on top of that, for a capture made with a
  microphone, whose sound arrives late. A change of either side's delay fades across in 10 ms.
- The splitting is done by `Chain::runBuilt`; the blocks only mark the places (`Effect::lane`, `Effect::joinWith`).
  `Chain::latencySamples` gives the longer side. With no Split in a chain, nothing is different, to the sample.
- Join off, or no Join, is the amp side alone. Split with no Amp side before Join blends the effects since Split against
  the dry sound (a wet and dry blend). An Amp side or Join with no Split before it does nothing. A split region sends no
  stereo side signal (Width) out. An old row with a Split ahead of its first delay or reverb cross-fades in 10 ms instead
  of ringing out.
- Checks (`src/effects/split/SplitChecks.cpp`): Blend 100 is the amp side alone, sample for sample; Blend 0 is the DI
  side alone, lined up; a 50/50 blend of a delayed side and a plain one cancels nothing; Align 1 ms is 96 samples at
  96 kHz and the chain's delay says so; Join off or missing is the amp side alone; out of order changes nothing.
- An effect that is off still runs (so it never thumps on), so the processor pays for both sides all the time: Tom's
  file 5 (Sansamp on the DI side; SVT, EQ and the B-15 on the amp side) is about 18% of a block on the W1.
- Ids `split`, `splitamp`, `join`, settings `blend`, `align`: on Tom's disk, never rename.

## The delay throw

Tom's use (25 Nov 2026): a tempo-synced delay on a held switch that catches one phrase
("...after love, after love" in Believe) while the rest of the song stays clean.
`digitaldelay` has a choice setting `throw`: 0 Off (always on), 1 Ready (nothing goes in),
2 Catching. `EffectsRack::holdThrow` (pedal action 5, "delay throw while held") sets the
first effect in the chain that has a `throw` setting to 2 on the press and 1 on the release.
The way in opens in 5 ms and shuts in 15, and the output is never touched, so the repeats
ring out. Give another delay the same three-way `throw` setting and the switch works it too.
DECIDED by Tom (25 Nov 2026): the throw stays in the effects engine, in the vocal chain before
the looper, so it catches the live voice only and never the backing-vocal loops. Every other
vocal delay and reverb belongs in the mixer, after the looper.

## The test take

`EffectsRack::startTake / stopTake / playTake` (buttons on the Effects tab, or one pedal switch
through `takeStep`, pedal action 4): records the dry input of every chain that is on, for up to a minute, and
plays it back round and round in place of those chains' sockets, all in step. A chain that
was off while recording stays live. Silence at either end is trimmed and the loop's ends are
eased over 5 ms. Takes are saved as WAVs with one channel per chain (silent = not held) in
`Documents/GigRig/Test takes`. The audio thread reaches the take under a try-lock, like the
amp capture: the message thread only holds the lock for the moment it swaps takes.

This is the tool for listening to a whole set-up hands-free, and for a fair A/B against a real
pedal: an empty chain sends its part of the take out to the pedal, and the pedal's return is
another chain's Reference.

Each chain's share of the processor (`EffectsRack::chainLoad`: a running average and the
busiest block in the last 10 seconds) is on the status line and in the report. An effect that
is switched off still runs (so it can fade back in), so a full chain costs the same on or off.

## Presets and the rack's memory

- A chain preset is a small text file in `Documents/GigRig/Effect presets/<name>.txt`:
  `slot=<id>`, then `on=1`, then `<setting>=<value>` lines, then the next `slot=`.
  Unknown effects and settings are skipped, so old builds read new presets safely.
- The whole Effects tab is remembered in the app data folder as `effects-rack.txt`
  (`%APPDATA%\GigRig` on Windows, `~/.config/GigRig` on Linux). Deleting it starts afresh.
- Captures (dry, reference, effects: 3-channel 24-bit WAV + a .txt of the settings) go to
  `Documents/GigRig/Effect captures`.
- Starter presets (`resources/presets/*.txt`, listed in `src/Responses.cpp`) are copied into the
  presets folder at start only if no preset of that name exists, so Tom's edits are safe. The
  self-test loads each one and fails on an effect or setting that does not exist.

## The amp capture (for NAM models)

The Amp capture tab plays a test sound out of a return, through an amp pedal (Tom's UA
Dream '65) fed from a CQ output, and records what comes back on a socket. The WAV
(`Documents/GigRig/Amp captures`) has channel 1 = the sound as sent, channel 2 = what came
back, at the device rate (96 kHz on the CQ). The .txt beside it gives the name, levels and
the measured round trip. To train a NAM model: line the channels up with the three clicks
at the start (0.5, 1.5 and 2.5 s), then train on channel 1 -> channel 2, holding back the
last section (the repeat of the plucked notes, the final ~21 s) for validation.

### A real amp with a microphone ("Mic on a cab", 13 December 2026)

Tom asked whether the tab could capture real amps with a mic on the cabinet: a nice-to-have he will
rarely use, so it was kept small. **Not tried on real gear until Tom says so.** The tab's first
choice, **What comes back**, is **Direct (the amp's own output)**, the Dream '65 way, or **Mic on
a cab**. The capture itself is the same either way (same test sound, same WAV, same training); the
mic mode only changes the steps on screen, the input it starts on (In 4, the spare mic input) and
adds a **Check room noise** button (three seconds of the mic with nobody playing; under -60 dBFS
peak is quiet, over -45 too noisy). The .txt beside a capture now has `mode=direct|mic`,
`room_noise_dbfs=` and `peak_from=` (hand, playing or matched): only add keys, the training script
reads them. In mic mode the meter reads the mic all the time, so its Gain can be set from a loud
chord before the capture.

**Match level** (both modes, any interface). A line output is far hotter than a guitar, and the
Scarlett has no level knob on its line outputs, so the old way (the test sound peaks in dBFS where
the guitar peaked in dBFS) sent the amp a much louder signal than a guitar does. Match level plays
a quiet 1 kHz tone (-40 dBFS, 1.5 s; `EffectsRack::startLevelTone`) out of the chosen output with
its lead plugged into the guitar's own input (same Gain and Inst), hears how loud it arrives, and
sets the test sound's peak by the difference (`EffectsRack::matchedLevel`). A reamp box (or a DI box
used backwards) is still the proper way into an amp, and the steps say so.

**While the test sound or the tone plays, the rig plays nothing else** (`EffectsRack::captureSounding`,
`writeCaptureOutputs`, and the block in `AudioEngine::processInner` before the meters): the mixer,
break music and Bluetooth stand aside as before, and every output but the capture's own is
silenced. Before, the chains, loops and kick still played on their own returns during a capture
(the mixer standing aside left the effects' returns playing), and a chain on the capture's return
went into the amp with the test sound; a mic in the room would hear all of it. Checks in `src/EffectsSelfTest.cpp` ("amp capture: ..."): the tone and
the test sound leave alone with the mixer on, Match level's sum, the mixer comes back by itself.

On any interface but the CQ the outputs are listed as **Out 1** to **Out 4** (one at a time: an amp
has one input; the default is Out 4) and the inputs by the unit's own sockets (`inputs::label`).
The tab stays in the laptop window (also on the W1's desktop) and is not on the remote page: it is
a set-up job done at home, rarely.

The app's own test sound (`EffectsRack::makeTestSound`, about 2.5 minutes) is fixed-seed, so
the same rate always gives the same sound: clicks, sweeps at five levels, plucked notes and
chords at many levels, guitar-shaped noise, then a repeat of plucked notes. A WAV file
(such as NAM's standard input file) can be used instead; it is resampled to the device rate.

## Amp models (NAM)

The effect `amp` (`src/effects/amp/NamAmp.*`) plays a `.nam` file with the Neural Amp
Modeler core (MIT licence, fetched by CMake at commit a17870c, its version 0.7.0, with Eigen at the commit NAM pins).
- **Since 27 Dec 2026 it reads the newer captures too** (the "A2" files TONE3000 offers first, `"version":"0.7.0"`), as well
  as the older ones ("A1 Legacy", 0.5.x). Moving from v0.3.0 changed not one sample of the three Dream '65 models (compared
  bit for bit on a 6 s sweep), and the newer captures cost less than the older ones (about 7 to 11% of real time against 21 to 31%,
  on the cloud build machine). A model that is not one channel in and one out is refused with a plain message.
- The model runs at 48 kHz. At 96 kHz the effect takes the sound down to 48 kHz and back up
  around it with the half-band filters from `Oversampler.h` (10 samples of delay, reported).
- Its text setting `model` is a file name in `Documents/GigRig/Amp models` (or a full path).
  Loading happens on the message thread; a new model fades in over 20 ms.
- What the model puts out for silence is measured on load and taken off, so silence stays silent.
- The models trained from Tom's captures are built into the app (`resources/amp-models`, listed
  in `CMakeLists.txt` and in `src/AmpModels.cpp`) and copied into the models folder on start.
  To ship a new one: add the file in both places. The first in the list is what a new amp starts with.
- `namcore` is an OBJECT library on purpose: NAM registers its model types from static
  initialisers, which a static library would let the linker drop ("Factory not found for name").
- CPU: a standard WaveNet model is the heaviest effect so far (budget 45% of a block in the
  self-test, measured on the cloud build machine).

### An amp model's own cab and levels: `Cabs.txt` (29 December 2026)

Tom's high gain Marshall (29 Dec 2026): most free captures of an amp **head** are the amp alone and need a speaker cabinet
after them, while his Dream '65 captures have the speaker built in. The amp switch (next amp, previous amp) changes only the
model, so the cab has to travel with the model, or the Dream gets two cabs and the Marshall none. The levels differ too: a
head capture wants the guitar about 14 dB hotter than the Dream captures, and a cab file can add 14 dB of its own, while the
amp's Input and Output knobs are shared by every model the switch steps through.

So a model may have one line in **`Cabs.txt`**, a plain text file in the same folder as the models
(`Documents/GigRig/Amp models`):

```
# model name = cab file | level dB | input dB
JVM OD1 green = V30 4x12 | -14 | +14
JVM OD2 red (with its cab) = none | -2 | +14
```

- **cab file**: a WAV (its name spelt exactly as on the disk: Linux minds capitals), looked for beside the models first and then in `Documents/GigRig/Responses`, or a full path; `none` for
  a model with its cab built in. Up to 85 ms is used (4096 points at 48 kHz), as the `ir` effect does.
- **level**: that model's own output trim (with a cab it is put into the cab's points). **input**: how much hotter that model is
  driven than the amp's Input knob says. Either may be left off (0 dB).
- The cab is played inside the model, at the model's own rate (48 kHz inside 96), so it adds no delay, and it fades across
  with the model when the amp switch or a song changes it. A cab costs about as much as an `ir` effect (a few % of a block).
- The amp's status (and so the report's chain line) says "with its cab ..." and "its own input ..., level ...", or why a cab
  could not be used; the model then plays without one.
- **A model with no line, or a line of 0 dB and no cab, plays as every build before, sample for sample** (a check, with the
  cab's points, its level and the trims each held to what they say). `NamAmp::cabFor` reads the file.
- The file's name, its layout and the word `none` are on Tom's disk: never rename, only add.

### The amp's tone knobs, kept per capture: `Amp tones.txt` (30 December 2026)

Tom (30 Dec 2026): "swap in amp sims with the guitar set ... and the same EQ going in to the amps", tone knobs on the amp itself "kind of
like adjusting the EQ on a real amp", and "saved per capture". The amp effect has four more settings, after `output`: `bass`, `middle`,
`treble`, `presence` (0 to 10, 5 = flat). They are an EQ inside the model, after the capture and before its cab, at the model's own
rate (48 kHz inside 96): bass a low shelf at 110 Hz (2.4 dB a step), middle a bell at 650 Hz Q 0.8 (2 dB a step), treble a high shelf at
2.6 kHz (2.4 dB a step), presence a high shelf at 5 kHz (1.6 dB a step). **All four at 5 is the capture as before, to the last sample**
(the filters are not run and their memory is cleared; a check).

- **Kept per capture, never per song or preset.** A setting may be marked `ParamInfo::kept`: a chain (`fx::Chain::build`,
  `setModelGently`) never hands such a setting from a preset or song to the effect, and copies the effect's own value back into the
  chain's model so the page shows it (`mirrorKept`). Moving one calls `Effect::keepSetting`, and the amp writes the line for the
  capture playing into `Amp tones.txt`, beside the models: `<capture name> = bass middle treble presence`. Choosing a capture (a song,
  the amp switch, the page) reads its line, or 5 5 5 5 when it has none. A song file that still names `bass =` for an amp is passed
  over. Checks in `ampChecks`: the knobs do what they say, 5 is the capture untouched, and the per-capture file (a song's line ignored,
  the amp switch bringing each capture's own back).
- **Never in a song or preset file either** (1 Jan 2027): the chain's model mirrors the knobs, so `ChainModel::toText`,
  `describeChain` (a song's own lines) and Update its presets (`saveBackToPresets`, both ways) pass over every `kept` setting.
  Before, a kept song wrote `set = chain N / amp / bass = 7` lines and Update its presets rewrote the amp's preset each time.
- **Only the knob that moved is kept** (1 Jan 2027): the amp reads the capture's line afresh and changes that one figure, so two
  amps playing one capture never write each other's older knobs back. A line is found by the whole capture name, so a name with
  `=` in it works (in `Cabs.txt` too); a byte order mark a Windows editor put in front of either file is passed over; a tones file
  that is there but can't be read is never written over. Checks in `ampChecks`.
- The file's name and layout are on Tom's disk: never rename, only add. A later effect may use `kept` the same way.
- Captures and cab files that are not Tom's own are kept out of the repository (their licences differ). The first ones, a
  GPL collection of Marshall and Vox captures and two open cab files, are in the project files under `amp-models/`.

### The bass head's own tone controls (1 January 2027)

Tom (1 Jan 2027): "building the EQ into the amp, the SVT, much like we did with the rest of the amp models". His bass chain
ran Split, the Sansamp capture on the DI side, then on the amp side the SVT capture, a Channel EQ (`peq`) and the B-15 capture.
The SVT captures are the head alone (no speaker, no microphone: their own data says so); the B-15 capture is a whole miked
flip-top, amp and speaker, so it is the cab after the head. The Channel EQ between them was standing in for the head's own
tone controls.

The amp effect has six more settings after `reverb`, the 1970s-style valve bass head's panel as its current owner's manual
gives it (the manual's figures are the judge; the maker's name stays out of the repository):

| Id | On the face | What it does |
| --- | --- | --- |
| `hbass` | Bass | 12 dB of cut or boost at 40 Hz (a bell, Q 0.7) |
| `hmid` | Midrange | 20 dB of cut or 10 dB of boost at the Frequency switch's place (a bell, Q 0.8) |
| `hfreq` | Frequency | 220 Hz, 450 Hz, 800 Hz (where it starts), 1.6 kHz, 3 kHz |
| `htreble` | Treble | 20 dB of cut or 15 dB of boost at 4 kHz (a shelf from 2.5 kHz, its gain fitted so 4 kHz gets the figure) |
| `ultrahi` | Ultra Hi | a button: 9 dB up at 8 kHz (a shelf from 5 kHz, fitted) |
| `ultralo` | Ultra Lo | a button: 10 dB down at 500 Hz (a bell, Q 0.7) and 2 dB up at 40 Hz (a shelf from 80 Hz, fitted with the dip's own skirt) |

- Knobs run 0 to 10 with 5 flat, straight in dB each side of 5 (ours: the real pots' law is not published), and glide like
  every knob. The curves' widths are ours; the figures at the named frequencies are the manual's, held by a check to 0.75 dB.
- They sit where the guitar amps' tone knobs sit: after the capture, before a cab from `Cabs.txt`, at the model's own rate.
  On the real head the tone stack comes before the power valves; a capture of the whole head can only be shaped after it
  (our assumption, as for the other amps). **Every knob at 5 and both buttons out, how they start and how every older
  file reads, is the amp as before, to the last sample** (the filters are not run; a check, part `effects`).
- **Kept per capture**, like the tone knobs (`ParamInfo::kept`): in `Amp tones.txt` the line's fifth to tenth figures,
  `<capture> = bass middle treble presence  hbass hmid htreble hfreq ultrahi ultralo`, written only once one of the six is
  away from flat, so every other line stays four figures. A line of four reads them flat; a figure past its end is held to
  it. An older build reads the first four and passes over the rest. `NamAmp::toneLineFor` / `keepToneLine`; the four-figure
  `tonesFor` / `keepTones` still work and keep the six as they are. Checks in `ampChecks`.
- Only the bass head's face (`amp.head` in `remote/gear.js`, `HEADTONE`) shows them, and it leaves the guitar amps' four off;
  every other amp face leaves these six off. Its small picture in the chain is squat, so it reads as a head and the next
  block as its cab. Words in `docs/labels.md`, "The bass head".
- Tom's Channel EQ after the SVT is untouched: moving its settings onto the head's knobs, and taking it out, waits for Tom.

### The amp model's curve, worked out quickly (10 December 2026)

An amp model bends the sound with one curve (tanh) several thousand times for every sample. The model's
library worked it out with the computer's ordinary sum, one number at a time, and that was about two thirds
of the amp's whole work. `src/effects/amp/QuickTanh.h` works out **the same curve, just as exactly**, four
numbers at a time, and `NamAmp.cpp` puts it in the library's list in place of the ordinary one (`QuickCurve`),
with no change to the library. In the cloud the amp's work fell from about 340 to about 150 millionths of
a second per block (a block lasts 1,333). Two checks hold it: the curve is the true curve to the last digits a
number can hold, and an amp with it sounds as one with the ordinary sum (the difference is about 135 dB under
the sound, far below anything a converter can play). **This is not the library's "fast tanh"**, a rough
stand-in that does change the sound: never switch that on without Tom's say-so.

### Training an amp model

`tools/nam/train_from_capture.py` turns an Amp capture WAV into `model.nam` (see its header
for setting it up). It needs Python with `neural-amp-modeler==0.10.0`: that version writes
the classic format (0.5.4) the app's NAM core reads. A GPU makes it minutes; on 4 CPU cores a
standard model takes about 30 s per epoch, so 100 epochs is under an hour. Check the ESR it
reports on the held-back section: under 0.01 is very good, under 0.03 is usable. A mic capture
(`mode=mic`) trains the same way; the script also prints the room noise before the test sound, and
expects a somewhat higher ESR (room and speaker noise cannot be learned).

The 23 November 2026 captures (Break Up, Clean, Driven) are in the project files under
`effects/amp-captures-2026-11-23`.

## The vibrato, from the pedal's own figures (30 December 2026)

Tom, 30 December 2026: "really subtle vibrato sounds really good ... it would be good to make sure the vibrato sounds
great. I think I've heard demos of the actual [pedal's] vibrato, and I do recall it sounding very good, but I don't know
how close our emulation is to that." **Not heard by Tom until he says so.** The first vibrato was a plain wobbling
delay with nothing of the pedal in it but the idea. `vibrato` now has a switch, **Circuit** (id `circuit`, on the strip
under the face, added after `rise`):

- **Off** is the first vibrato, **the samples of every build before** (a check against a copy of that code kept in
  `vibrato/VibratoChecks.cpp`: never change the copy). The effect starts off, so every preset and song saved before
  the switch reads as off: Tom's fourteen saved vibratos (0.8 to 1 Hz, Depth 14.5 to 22) sound as they did.
- **On** is the compact vibrato pedal of 1982 as far as its published figures go. A vibrato newly added to a chain
  says Circuit on (`SlotModel::fresh` in `Chain.cpp`, the same road as the FET limiter's switch).
  It also starts just audible, Speed 3 Hz and Depth 10 (Tom's pick from the listening page, 31 Dec 2026).
  What the ear hears is how far the pitch bends, and that is Speed and Depth together: at the same Depth, twice
  the Speed bends about twice as far. A saved preset or song keeps its own Speed and Depth.

No maker's name or model number is in the repository; Tom's `Gear names.txt` has the real one.

### What Circuit does

The sound goes through a low cut and a filter, is taken sample by sample into a delay chip of 1024 stages at each
turn of the chip's clock, comes out 512 turns of the clock later, and goes through a second filter. The pedal's sine
LFO moves **the clock**, never the place the delay is read from. So the delay at any moment is however long the last
512 turns took, which is not the same as a delay line read at a moving point: the pitch leans a little differently
on the way up than on the way down, and the wobble arrives a couple of milliseconds later than the LFO. A check works
the output again from the clock alone and holds the effect to it within 3% (it is within half a percent; a delay read
at a moving point would be 67% out).

| Figure | Value | Where it comes from |
| --- | --- | --- |
| Delay at rest | 4 ms | the pedal's specification |
| Delay chip | 1024 stages, delay = stages / (2 x clock), so 128 kHz at rest | the chip maker's data sheet |
| LFO rate | 2 to 15 Hz | the pedal's specification |
| LFO shape | a sine wave | builders' analysis of the pedal's oscillator (a tunable sine oscillator) |
| Rise Time | 150 ms to 5 s | the pedal's specification |
| Rise Time's curve | a capacitor charging, 95% at the time set | **our reading** of a clone's parts (6.8 uF through 6.8 k plus a 250 k pot: three time constants are 0.14 s to 5.2 s, the specification's range) |
| Band | 40 Hz to 17 kHz at -3 dB | the pedal's specification |
| Noise reduction (compander) | none | two clones' parts lists: no such chip |
| How far full Depth swings the clock | 41%, so the delay sweeps 2.8 to 6.8 ms | **ours** |
| Clock follows the LFO in a straight line; Depth a straight-line knob | | **ours** |
| The filters' make-up (two third-order low-passes, one first-order low cut) | | **ours**; only their sum, the band above, is published |

**What is not from the circuit, and why.** The pedal's schematic is on the web only as pictures, and from this
session we could read the pages about it but not open the pictures. So unlike the gold overdrive, the fuzz and the
wah, this is **not** the circuit part by part: it is the pedal's published specification, its chips' data sheet and
what builders agree about its LFO, with the gaps filled by our own choices and marked as ours (the list is at the top
of `vibrato/VibratoCircuit.h`). Tom's rule is that a part's value is used only when sources agree, so no resistor or
capacitor of the audio path is claimed. When someone can read the schematic, the three things to take from it are the
filters' real parts, the parts that set how far Depth swings the clock, and the level the chip is run at.

**Left out on purpose:** the chip's hiss (the specification says -92 dBm, far below the playing) and its soft bend at
high level (the level the pedal runs its chip at is on the schematic). The clock's own whistle is 75 kHz and higher,
above hearing and above anything the rig carries. Adding hiss to every chain on a guess is not a kindness.

### The knobs, and how a saved sound maps

- **Rate** (`speed`): the Hz set, in both. The knob now runs **0.5 to 15 Hz** (it stopped at 10): the pedal's own knob
  is 2 to 15, and ours still goes slower because Tom's saved vibratos sit between 0.8 and 1 Hz, slower than the real
  pedal can go. A saved value is the same Hz.
- **Depth** (`depth`): 0 to 100 in both, but **the same number is about a third shallower with Circuit on** (full
  Depth moves the delay by about 2 ms each way; the first vibrato moved it 2.5 ms each way). For the same wobble
  multiply the old Depth by 1.5: Tom's 22 is about 33, his 14.5 about 22. (That is for the low Depths he uses; towards
  full Depth the two come closer, a fifth apart at 100.)
- **Rise Time** (`rise`): 0 to 5 s in both, 0 (ours) = full depth at once; the pedal's knob starts at 0.15. With Circuit
  off the rise is a straight line, as first built; with it on, the capacitor's curve. It starts again every time the
  slot is switched on by a switch, never at a song load.
- **Delay:** with Circuit on the effect delays the sound by 4 ms, as the pedal does (it says so, for a Split and Join).
  The first vibrato's shortest delay is half a millisecond.
- Throwing the Circuit switch while playing dips the sound for 15 ms, so it does not click (a check).

**How different do they sound?** At Tom's subtle, slow settings: very little, and that is the honest answer. The
pedal's band reaches 17 kHz, so it is not darker, and a slow, shallow sine wobble is a slow, shallow sine wobble. The
difference grows with Depth and Rate, where the clock's way of bending the pitch shows. The clips in the project
files, `vibrato-30-dec/`, set them side by side on his electric and acoustic.

### The Mode switch (Unlatch, Bypass, Latch): not built, and what it would take

On the pedal, Latch is an ordinary on and off, Bypass holds the pedal off whatever the foot does, and Unlatch plays
the vibrato only while the foot is down (with Rise Time, a wobble that swells in under a held note). In the rig,
**Latch is the slot's own on/off switch job and Bypass is the slot switched off**: both are there already. **Unlatch
needs a new switch job**, "this effect on while the switch is held", beside the wah, whammy, throw and harmony hold
jobs in `EffectsRack` (`isHoldAction`, `doHold`): a new job number, a word for song files, a row on the Switches
screen, the demo, `docs/remote.md` and checks. That is the looper-and-switches half of the app, not the effect, and
was not built here. **The effect is ready for it:** Rise Time starts afresh at every switch-on (`Effect::switchedOn`),
so a hold job that switches the slot on at the press and off at the release is Unlatch, rise and all. Tom's to ask for.

### Checks (in `vibrato/VibratoChecks.cpp`, run with the vibrato's standard checks)

Off is the first vibrato sample for sample at Tom's saved settings and three more, at 96 and 48 kHz; on and off again
while playing finds the first vibrato exactly where it would have been; the switch does not click. On: a quiet tone
follows the filters' true analog answer within 0.3 dB; the band is -3 dB at 40 Hz and 17 kHz; a click comes out 4 ms
later, where the effect says; the LFO is a sine at the Hz set (0.5, 2, 5 and 15); full Depth sweeps 2.83 to 6.83 ms;
the output is the chip's, worked again from the clock; Rise Time is 63% a third of the way and 95% at the time set, at
150 ms, 1 s and 5 s; it uses about half a percent of a block at 96 kHz and 64 samples.

## Test main for the plain-C++ effect checks

The amp checks expect a model: call `gigrig::fx::NamAmp::setModelFolder` and
`setDefaultModel` first (with `resources/amp-models` copied under the names in
`src/AmpModels.cpp`), and link the NAM core and Eigen. The whole set takes about half a minute.

```cpp
#include "EffectChecks.h"
#include <cstdio>
int main()
{
    int fails = 0;
    gigrig::fx::runEffectChecks ([&] (bool ok, const std::string& what)
    {
        std::printf ("%s %s\n", ok ? "ok   " : "FAIL ", what.c_str());
        fails += ok ? 0 : 1;
    });
    return fails != 0;
}
```

## The four compressors against their originals (28 December 2026)

Tom's ask of 28 December 2026: the compressors had the faces of the gear they copy but were plain compressors
inside; make them true to the originals, from manuals, the best plug-in copies and open work, and keep what he
relies on (the channel compressor's Key and SC HPF). **Not heard by Tom until he says so.** What Tom reads about
them is `docs/mixer.md`, "The compressors, made as the originals". No maker's name or model number is in the
repository: the names below are what each unit is, and Tom's `Gear names.txt` has the real ones.

### `mixcomp`: the 1970s VCA compressor (the channel and output compressor)

Built from the original's published specification (its owner's manual and the manual of the best-known plug-in
copy give the same figures): true RMS detection, feed-forward, hard knee, threshold 10 mV to 3 V, compression 1 to
infinity, output gain 20 dB either way, attack 15 ms for 10 dB over the threshold, 5 ms for 20 dB and 3 ms for
30 dB, release 120 dB a second, 0.075% second harmonic and typically 0.5% third at infinite compression.

- **Those timing figures are one filter.** A mean-square detector with a time constant of 36.2 ms (10 / (ln 10 x
  120) seconds) lets go at exactly 120 dB a second, and reaches a little over half of its final reduction at
  exactly the manual's three attack times. So Auto has no attack or release of its own: `MixComp::rmsSeconds` is
  the whole timing (checks hold the 120 dB a second and the three attack figures).
- **The colour.** The VCA's second harmonic is one small term (`vcaSecond`, set so a 1 kHz note at about -15 dB
  shows the manual's 0.075%), with what it adds that is no sound taken out again. The third harmonic on low notes
  is not added: it falls out of the detector's own ripple at infinity to 1, and comes out at the manual's 0.5% on
  a 110 Hz note (a check holds both).
- **Auto** (`auto`, a switch, on to start): on is the above. Off is **Manual, the compressor every build before
  had, to the last sample** (`MixComp::runManual`; a check runs it against the old sums written out again in the
  check). Moving the switch fades the two over in 20 ms.
- **Older set-ups read as Manual.** `conform` in `src/Mixer.cpp` gives a `mixcomp` slot read from a file that has
  no `auto` line `auto=0`; a new strip or output says `auto=1` and `knee=0` in so many words
  (`freshCompressor`). So no saved act, venue or monitor set-up changes its sound (a check, part `mixer`).
- **Compression** (`ratio`) now runs 1 to 21. Up to 20 the value is the ratio, as it always was, so saved mixes
  are untouched; from 20 to 21 it runs on to infinity to 1 (`slopeFor`), as the last stretch of the original's knob
  does. The setting words its own value (`ParamInfo::say`, new: the laptop's tab shows the infinity sign too).
- **Output Gain** (`makeup`) runs -20 to +24 dB (0 to 24 before).
- **With a key** the mixer reads its gain from a row of ones, so no colour is added (a check).
- **Left out:** the original's INPUT and OUTPUT meter buttons (our meter always shows the gain change), and its
  stereo strapping (two channels are linked here anyway). The threshold is in dB against full level, printed on
  the face in the unit's volts by taking full level as +18 on its scale.
- Ids: `threshold`, `ratio`, `attack`, `release`, `knee`, `makeup`, `listencut`, `auto`. Never rename; only add
  at the end.

### `buscomp`: the desk's mix-bus compressor

Built from a published drawing of the circuit of the original desk compressor (a well-known build-it-yourself copy
of it; the drawing gives every part), with the later rack module's extra switch places from Tom's photo and the
Wing's effects guide.

- **The loop.** The detector hears a copy of the mix turned down by its own VCA, which follows the audio VCAs, full
  wave rectified and with no smoothing but the timing capacitor. With the reduction in dB as `g`, the level at the
  detector is `level x 10^(-g/20)`, and the detector's output is a straight line over its start. That alone gives
  the unit's law: the ratio at the threshold is `1 + steep x ln(10) / 20`, and it grows by 1 for every 8.7 dB of
  reduction.
- **The ratio switch** changes the detector's gain and its offset together (`ratioPlaces`): 2 starts at 0.46 of
  4's level (6.7 dB lower) and 10 at 1.5 times (3.5 dB higher). The drawing does not give the VCAs' volts per dB,
  so one scale was set by us: 4 to 1 is exactly 4 at the threshold. With that, 2 comes out at 1.9 and 10 at about
  14 at their own thresholds, and the attack times printed on the knob come out right at 4 to 1 (0.385 ms of
  resistor and capacitor become 0.1 ms in the loop; a check), which says the scale is about right.
- **Attack** is the drawing's six resistors (820 ohms to 270 k) into 0.47 uF; **Release** its four (180 k to
  1.2 M) with the 3.3 M that is always across the capacitor: 80, 117, 225 and 414 ms for the places marked 0.1,
  0.3, 0.6 and 1.2 s. The module's 0.2, 0.4, 0.8 and 1.6 s lie between those (102, 153, 290, 533 ms).
- **Auto** is two capacitors in a row, 0.47 uF and 6.8 uF, each with a resistor across it (91 k and 750 k). A
  short peak goes almost wholly onto the small one and is gone in 43 ms; a long squeeze moves onto the big one,
  which takes 5 s. **The drawing shows the two resistors the other way round**, which would make Auto all but a
  fixed 0.4 s release. The maker's own description of Auto (the release depends on how long the peak lasted) and
  the notes of a maker of a copy (a little comes back quickly, the rest slowly) fit only the pairing used here, so
  that is what was built. If a real unit ever shows otherwise, it is two numbers in `BusComp.cpp`.
- **The update never overshoots**, however fast the attack: each sample's charge is worked out with the loop
  closed (one Newton step; the function is concave, so a step from below cannot pass the answer).
- It hears both sides added (the drawing sums them), and its VCA leaves second harmonic about 75 dB under a mix
  at -18 dB (the drawing's own note).
- **Left out:** at 2 to 1 the drawing has a diode that lowers the detector's gain at very deep reduction; the
  module's HPF is our one-pole SC HPF knob with the module's six places drawn round it.
- **Choices are added at the end of their lists** (their numbers are in saved mixes): `ratio` is 2, 4, 10, then
  1.5, 3, 5; `release` is 0.1, 0.3, 0.6, 1.2, Auto, then 0.2, 0.4, 0.8, 1.6. The face draws them in the unit's
  order (`order` and `old` on a rotary in `remote/gear.js`). `threshold` now runs to +2 dB and `makeup` to 20 dB.
- **Auto make-up** (`automakeup`, a switch, off to start; Tom, 28 Dec 2026) is ours and not the unit's. It is not
  the usual sum from Threshold and Ratio, which has to guess how loud the mix is and is nearly always too loud
  (on Tom's take of 10 Dec the usual "half of what a full-level mix loses" came out 5 to 10 dB too loud). It is
  the average of the reduction itself over the loud parts of the mix (`autoDb`): while the mix's level is within
  12 dB of the detector's start it moves toward the reduction, looking back about 4 seconds once settled and
  0.1 second straight after switch-on or a turn of Threshold, Ratio, Attack or Release; under that level it
  stands still. On Tom's take it holds the mix within 0.1 to 1.5 dB of its level in (a little under, the harder
  it is squeezed) from 1 to 14 dB of reduction, at any mix level. It is given back inside the one `exp` the gain
  already needs, so it costs next to nothing; off, `autoDb` is exactly 0 and the samples are those of a unit
  without the switch. Switched off it leaves in 30 ms. Checks: a steady mix comes out as loud as it went in, the
  same at another level, it stands still through a quiet passage, under the threshold on is off sample for
  sample, and switched off it is gone sample for sample.

### `comp`: the 1970s FET limiter, and `la2a`: the 1960s optical leveller

Checked against the originals' manuals and mended where the manual gives a figure.

- `comp`: attack 20 to 800 millionths of a second and release 50 ms to 1.1 s were already the manual's. New: the
  ratio buttons also move where it starts and how sharply it bends (`curveFor`), as the manual says the original's
  do. It gives no figures for that, so the steps are our reading of its curves, and **4 to 1 is exactly as it
  was**, because Tom's sounds use it. All buttons in is 16 to 1 (the manual: "between 12 and 20"; it was 30).
  That first copy is still a feed-forward design with a soft knee, where the original is feedback. **Since 30 Dec
  2026 the switch Circuit puts the original's own feedback loop in its place: "The FET limiter, from the circuit".**
- `la2a`: the 1966 manual's table for Limit (from where it starts: 1.7 dB down 5 dB further in, 5 dB down 10 dB
  further in, then flat, "the input increases 20 dB, the output less than 1 dB") is a bend 10 dB wide and then
  all but infinity to 1 (`kneeDb`, `limitRatio`; it was 12 dB wide and 12 to 1). Compress is the same bend and
  3 to 1. Half of the reduction is gone 0.06 s after a note stops (`halfGoneSeconds`; it was 0.04 s), and the rest
  over seconds, more slowly after a long squeeze, as before. Left out: the manual's extra reduction at 15 kHz
  (a trimmer inside, set flat here).

## The saturator

Built 28 December 2026 (Tom's direction of 27 December: saturation is a quality of analog gear, not one box, so one
effect with many kinds, studied from the best plug-ins of the kind). **Not heard by Tom until he says so.** Effect
`sat`, `src/effects/sat/`. It took the place of the plain `tape` block on the mixer's outputs; `tape` is still made for
an older chain or preset that names it, but is no longer offered.

- **Bands** 1, 2 or 3, split at **X-Over 1** (40 Hz to 1 kHz) and **X-Over 2** (1 to 12 kHz). On the page the bar over
  the face shows each band as a coloured block with its Type and Drive: tap a block to see that band's face, drag a
  split line (or turn its X-Over knob) to move it. With one band there is no split at all.
- Each band has a **Type** and one of three flavours:

| Type | What it is | Flavours |
| --- | --- | --- |
| Tape | Highs squashed first, the head's bass bump, a softer top | 7.5, 15, 30 (tape speed) |
| Tube | A valve stage | Smooth (the smoothest), Triode (adds the octave: warm), Pentode (adds the twelfth: firmer) |
| Trans | Transformer iron: the lows saturate first | Clean, Iron, Heavy |
| Solid | Transistor desk channels | Desk (full low, airy top), Ge (germanium: weighty, focused mids), Si (clean, then firm) |
| Diode | Diode clipping | Si, Ge (sooner and softer), LED (more room, then hard) |
| Master | The gentle one for a whole mix | Soft, Even, Odd |
| Fold | The one wild type: past the top the wave folds back on itself | Soft, Hard, Wild |

- Each band's knobs, named and ranged as the plug-in manuals have them: **Drive** 0 to 10; **Tone** Dark to Bright, a
  gentle tilt BEFORE the drive, so it chooses which part of the sound is driven hardest; **Low Cut** 20 Hz (off) to
  1 kHz, before the drive, with **Thump**, a bump at the cut like a tape head's; **High Cut** 1 to 20 kHz (off), AFTER
  the drive, to take fizz off, with **Steep** (30 dB an octave in place of 6); **Dyn**, to the right it puts a hit's
  punch back after the drive, to the left it thickens; **Mix**; **Out**.
- For the whole unit: **Punish** (20 dB more drive on every band), **Auto** (on to start: the level stays put as Drive
  goes up; off, Drive makes it louder, as on hardware) and **Output**.
  Under Auto, Punish is levelled so that a sound at a played level stays as loud as it was: quiet parts come up,
  the loudest are held, so it is denser without a 20 dB jump (found on Tom's own takes, 28 Dec 2026).
- What it costs at 96 kHz / 64: about a third of one percent of a block for one band, up to about 3% with three
  bands and everything on. It sits on every output, so use three bands where they earn it.
- The meter shows how hard band 1's drive is squashing.

Rules its checks hold (`satChecks` in `Saturator.cpp`; run them alone with `GIGRIG_SELFTEST_ONLY=effect:sat`):

- **One band of Tape with every other knob where it starts is the old `tape` block, sample for sample.** That is how
  an older venue or act keeps its sound: `conform` in `Mixer.cpp` moves a file's `tape` settings into band 1
  (drive, speed as the flavour, level as Out).
- Three bands with nothing driven add back to the sound at its own level; one band with Mix at 0 is the sound exactly
  as it went in; every type and flavour passes a quiet sound clean at its own level and adds harmonics to a loud one.
- It adds no delay (nothing in the mixer may), so it does not oversample. The rig's 96 kHz gives it room; at the
  48 kHz fallback, Fold and hard Diode settings on bright sound can fold harmonics back down. High Cut tames it.
- Type and flavour numbers, and every id, are saved: never rename or renumber, only add at the end.

Where the ideas came from: the manuals of the four saturation plug-ins on Tom's list (the list and the links are in
the project's memory, not here: no maker's name goes in the repository). From them come the band layout with each
band's own Drive, Tone, Dynamics, Mix and Level; Low Cut and Tone before the drive and High Cut after it; Steep,
Thump, Punish and Auto; Dyn and the drive meter. The Tube and Solid flavours follow one manual's descriptions of its
styles (a tape preamp, two transistor desk channels, a triode and a pentode valve). Master Soft's curve is the
"spiral" of the open-source (MIT) Airwindows saturators.

**On the board's screen** (Tom, 28 Dec 2026: "Is the band control section cut off?"). It was: at 1024 x 600 the band bar,
the face and the unit's strip were taller than the screen, and on six of the seven faces the knobs wrapped onto a second
line. On a wide, short screen (`@media (min-width: 900px) and (max-height: 720px)` at the end of `remote/app.css`) the page
now draws the same face tighter: every row on one line, smaller knobs, meter and reels, a slimmer band bar (no Drive
figure, its strip stays), and the block's own title row left out (the face's IN switch does its job). All seven faces
fit with nothing to scroll. A taller screen (an upright tablet, the laptop) draws the full-size face as before. Tom's
word the same day: the look comes first, and a scroll is fine if the big face looks better; say so and that block goes.

**On every channel** since 28 Dec 2026, in Warmth's place, off to start: `docs/mixer.md`, "SAT on every channel".

## The source enhancer, from the manual (28 December 2026)

Tom, 28 Dec 2026, looking at its face: "How well was this effect emulated? We went pretty in depth from memory." The answer
was: right controls and look, but the timing, the knob scales and the Active lamp were guesses. Reworked the same day from
the unit's operations manual (Rev C2, on the maker's site) and its specification page, and the licensed digital desk copy's
manual page (the same time table). No maker's name in the repository.

- **Time Constant** (`time`, A to F) is now the detector's own time, from the specification. RMS: attack and release
  50 ms, 100 ms, 200 ms, 750 ms, 1.5 s, 3 s (a true average of the power over that time, up and down alike). Peak: attack
  20 ms fixed, release 20 ms, 200 ms, 1 s, 2 s, 5 s, 30 s. The turn-down follows the detector with no smoothing of its own:
  no hold and no quick opening (the build before opened in 4 ms, held 60 ms and closed in 80 ms to 2.5 s in both modes).
  So a slow RMS setting fades the start of a phrase in as well as the end out, which is what the manual warns about
  ("choose the time constant that doesn't soften the beginnings and endings of phrases"). **Our reading**: the
  specification gives the times without saying whether they are the detector's or the gain's; equal attack and release in
  RMS and a fixed attack in Peak are a detector's signature, so that is how it is built. If Tom hears it fade words in too
  much, B or Peak is the unit's own answer.
- **Threshold** (`threshold`) is the unit's knob, printed -18 to +12 dBu (the specification says -20 to +10; the panel
  wins, it is what the knob reads). Kept in dBFS as saved acts have it, -42 to -12 dBFS, with **0 dBFS read as +24 dBu**
  (our assumption: a digital desk's usual line-up). A saved Threshold outside that range is held at its end (the old knob
  ran -70 to 0). `ParamInfo::say` words it in dBu.
- **Depth** (`depth`) 0 to 20 dB as before, worded 0 to -20 dB as the panel prints it.
- **Active** is lit while the detector reads over Threshold (`Effect::hasLamp`, `setLamp`, `lampLit`; live `mix.lamp`
  and `fxl`; the face's green lamp, `X ('act')`). Before it only showed the effect was in, so the manual's set-up (lit on
  words, dark between) could not be followed.
- **SC Filter** (`listen`, ours, on the strip under the face, **off to start**): the old listening filter (150 Hz high pass,
  5 kHz low pass) as a choice. The unit's block diagram has none, so off is the unit.
- **Still ours, because nothing is published**: the curve under Threshold (2 dB down for every dB under, a 6 dB soft knee,
  held at Depth). The block diagram shows the plain path and a VCA path meeting at a mix amp, so the real one may blend
  rather than turn down; that would sound the same at full Depth and differ only on the knee. The unit's transformer colour
  is left out (it sits on a desk channel that has its own).
- Checks (`sourceEnhancerChecks`): the four of before, the panel's scales, each mode's times to 15% (RMS A and D, Peak A
  and C), how a phrase opens at RMS A, RMS F and Peak F, the lamp, and SC Filter on and off.

## The de-esser, from the manual (30 December 2026)

Tom, 30 Dec 2026: "I like to have a fairly bright vocal mix, and considering I use a condenser microphone ... if I could make
it as bright as that with slightly less essing, that's a huge win", copying the circuit and the face as closely as can be.
Built from the classic studio de-esser module of the early 1980s (the one in the well-known frame of studio modules): its
owner's manual, its specification sheet and readers' notes on its circuit, and photographs of its panel. **No maker's name or
model number in the repository**; its real name comes only from Tom's `Gear names.txt` (`deesser` line). **Not heard by Tom
until he says so.**

**What the original does** (manual and specification): it has **no threshold**. It splits the voice into its highs and its
whole with a phase-coherent two-pole crossover set by **Frequency** (800 Hz to 8 kHz; 2.5 kHz, twelve o'clock, is the
manual's start for a voice), and two RMS detectors compare the two **in dB**. When the highs are loud for their place in the
whole voice the gain is turned down, up to **Range** (0 to 20 dB; the manual's **NORM** mark is where to start), so a
whisper and a belt are de-essed alike. **Mode**: Normal turns the whole voice down (the manual's choice for voices: no
lisp); **HF Only** turns down only what is over the split (the highs taken off a cymbal or a mix). The specification's
timing: attack program dependent, 2 ms for 10 dB over threshold, 600 us for 20 dB (to 63%), release 925 dB a second. Below
about -40 dBu it does nothing, so hiss between phrases is never pumped. The panel's ten red lamps show the gain reduction:
1, 2, 3, 4, 6, 8, 10, 12, 15, 20 dB.

**How ours is built** (`src/effects/deesser/`, id `deesser`):

- The split is a two-pole maximally flat low pass at Frequency, and the highs are the whole less the lows, the way the
  original's "phase coherent" split is made (so the two add back to the voice exactly, and the highs fall only 6 dB an
  octave below the split, as on the unit).
- The two detectors are power averages over **4.7 ms**, the time constant that makes a detector's level fall 925 dB a
  second: the release is the specification's to the figure. The attack then comes out at about 1.8 ms to 63% for 10 dB
  over (the specification says 2 ms) and quicker for more, as its "program dependent" says.
- **The law is ours** (nothing published gives it): turn-down = the highs' share of the whole, in dB, plus Range, held
  between 0 and Range. So at Range 5 (NORM) it starts to work when the highs are within 5 dB of the whole voice, which on
  Tom's own vocal takes (his two "perfect" clips, played through it in the container) is only the s, sh, t and ch sounds:
  about 6% of the time he is singing, never a vowel. Range 10 catches 18% (bright vowels start to dull); 15 is two thirds of
  the singing and 20 nearly all of it, which is the manual's own warning about too much Range ("swallowed").
- The -40 dBu floor reads 0 dBFS as +24 dBu (our assumption, as on the source enhancer): under -64 dBFS of voice it does
  nothing, eased in over 6 dB.
- **Range 0 is the voice untouched, sample for sample**, in both modes (a check). It adds no delay.
- On a channel it is **the last block of the strip**, after every compressor and EQ whatever their order (`docs/mixer.md`,
  "The de-esser"), so the reverbs, delays, monitors and loops all get the de-essed voice. It can also go in a chain (studio
  gear is fine there).
- Left out: the unit's transformer-less colour is clean already; its rear-panel switch for a different detector law and
  the -10/+4 level switch have no meaning here.

Ids `frequency`, `range`, `mode` (choices `Normal`, `HF Only`: only add at the end). Never rename.

Checks (`deEsserChecks`): Range 0 a wire; a vowel untouched and an s over it turned down by Range (the lamps reading the
same); the same at a voice 24 dB quieter; hiss under the floor left alone; a bright vowel left at 5 and pulled down at 20;
Frequency moving where it acts; Normal against HF Only; the timing (release 9 to 4 dB in about 5.4 ms, attack to 63% in 1.4
to 3.2 ms); the panel's scales.

## The two studio equalisers (28 December 2026)

Tom, 28 Dec 2026: beside the curve EQ, a transistor console channel's EQ with "a transistor analog kind of sound"
and a passive valve program EQ, "swappable" (the two units he named are in the design doc and his own
`Gear names.txt`, never here). Two effects, group Studio: `consoleeq` (`src/effects/consoleeq/`) and
`programeq` (`src/effects/programeq/`). In the mixer either can stand in a channel's EQ place (`docs/mixer.md`,
"Three kinds of channel EQ"); both are in the Effects list too, so they can go in a chain. **Not heard or seen by Tom
until he says so.** No maker's name or model number is in the repository: Tom's real names for them go in his own
`Gear names.txt`, and the links to the manuals, schematics and measurements used are in the project's notes.

### How they are built: the circuit itself

Neither is a set of ordinary digital filters tuned to look right. Each one's tone circuit is written down part by
part (every resistor, capacitor, coil and pot of the original's published circuit diagram) and the circuit is solved
every sample (`src/effects/circuit/Circuit.h`: nodal analysis with the trapezoid rule, plain C++, no library). So the
things these two are loved for come out by themselves and were not drawn in by hand: the passive unit's boost and cut
at one frequency that do not cancel, the way its bell's height changes with its width, the console unit's bell that
narrows as it is turned up, its low shelf that reaches further on the lower frequencies.

- `Circuit.h` also gives the true analog answer of the same circuit at any frequency (`Net::response`). The checks hold
  the sound to it: within 0.3 dB on the low shelves and filters and 0.6 dB on the bells and high shelves, at 96 kHz and
  at 48 kHz.
- A resonant pair (coil and capacitor) is pre-warped with `warpCoil` and `warpCap`, which put both the centre and the
  width where the analog circuit has them. One factor on the pair is not enough: the first try had the bells up to
  1 dB off.
- A knob that moves re-solves the circuit (a small matrix, only in the block where something moved) and corrects what
  the capacitors and coils hold, so a turn or a switch makes no click (checks).
- `Iron` is a transformer's low end (it gives way sooner the lower the note and the hotter the level) and `stage` is
  an amplifier's soft, slightly lopsided curve. Both are quiet-clean: a small signal passes exactly as it came.
- The level these are worked out at: full scale (0 dBFS) is +24 dBu.
- They add no delay (an impulse comes out on its own sample; a check) and take 0.6% and 0.8% of a block at 96 kHz / 64.

`src/effects/circuit/EqCheckTools.h` has what both check files use (the gain at a frequency, distortion by harmonic,
the biggest step for click checks).

### The passive program equaliser (`programeq`)

The 1950s valve unit with the passive tone circuit and a make-up amplifier. **Its own manual is the guide**: the
controls below have the panel's names and its 0 to 10 dials, and the manual's own figures are in the checks, each met
to about half a dB (the bell's boost by dial number, 16 dB of high cut at 10 kHz, 13.5 dB of low boost, 17.5 dB of low cut).

- **BOOST** and **ATTEN** (left pair, `lowboost`, `lowatten`): the low shelf up and down, both at **CPS** (`cps`: 20,
  30, 60, 100). They are two different circuits, not one knob with two ends: with both up, the boost lifts the
  bottom and the cut scoops just above it. That is the famous trick, and it is in the checks.
- **BOOST** (right, `highboost`) with **BANDWIDTH** (`bandwidth`, 0 SHARP to 10 BROAD) and **KCS** (`kcs`: 3, 4, 5, 8,
  10, 12, 16): the high bell. Sharp it reaches 18 dB, broad about 10: the width changes the height, as on the unit.
- **ATTEN** (right, `highatten`) with **ATTEN SEL** (`attensel`: 5, 10, 20): the high shelf cut.
- **IN / OUT** (`eqin`): the tone circuit in or out. The valve stage and both transformers stay in the path, as on the
  unit, which is why people run sound through it set flat.
- Under the face, ours: **HPF** (`hpf`, 20 Hz = Off, to 400 Hz; the unit has none and a channel needs one), **Drive**
  (`drive`, how hard the valve stage is driven, with the level held), **Out** (`out`).
- The valve stage: about 0.15% distortion at +10 dBm, mostly the octave, rising with level and giving way softly at
  about +21 dBm; the transformers add their own at the bottom. Quiet sound passes clean.
- Left out: the unit's power switch is the block's on / off.

### The console channel equaliser (`consoleeq`)

The early-1970s transistor console channel's equaliser, in its line-level form. No manual of the module gives its
curves, so the figures come from its published circuit diagram and from an open hardware copy that was measured:
the checks hold the low shelf's reach (about 21 dB on 35 Hz down to 18 on 220), the bell's 18 dB and the filter's
18 dB an octave to those.

- **LINE** (the red knob, `gain`: +10 to -20 in 5 dB steps): the sensitivity switch. Toward -20 is more gain into the
  amplifiers and transformers, so more of their colour.
- **The high shelf** (`high`, a true 16 dB up or down at 12 kHz). A fixed frequency, as on the unit.
- **The mid bell, in KHz** (`mid`, 18 dB up or down; ring `midfreq`: Off, 0.36, 0.7, 1.6, 3.2, 4.8, 7.2): the bell. It is wide
  for a small boost and narrows as it is turned up.
- **The low shelf, in Hz** (`low`, the pot's whole travel; ring `lowfreq`: Off, 35, 60, 110, 220).
- **The high-pass filter, in Hz** (the blue knob, `hpf`: Off, 50, 80, 160, 300): 18 dB an octave.
- **EQL** (`eql`): the equaliser in or out; the amplifiers and transformers stay in. **PHASE** (`phase`).
- Under the face, ours: **Auto** (`auto`, on to start: the level is put back after the red knob, so the knob is
  colour and no louder; off, it is the unit's own gain as well), **Out** (`out`).
- Its colour: 0.07% at +20 dBu at 1 kHz, several times that at 30 Hz where the transformers work; with the red knob
  at -20 and Auto on, a hot signal reaches a few per cent.
- Left out: the microphone positions of the red knob (the interface's own preamp does that job), so the knob is the
  line half only.

**Their faces** were both checked against photographs of the real units on 28 Dec 2026 (kept in the project files,
`gear-faces/reference-photos/`, never here). The console equaliser's was redrawn from its photo: the dark blue-grey
panel, the module's symbols over the bands in place of words, white dots for the places, each gain knob with its 0 at
the bottom, each frequency switch starting at OFF on the right and stepping clockwise round the bottom, the red
switch's LINE places running anticlockwise from +10 to -20, two ivory keys. The page's knobs learned three things for
it, which any later face may use (`remote/gear.js`): `turn` (where the middle of a knob's scale points), a negative
`detent` (a switch whose places run anticlockwise) and `glyph` (a symbol for a name). What is ours on those faces: the
figure under each knob, the amber glow of a key that is in, and the round button at the console module's end, which
is the block's on / off.

Every id above is saved in acts, presets and songs: never rename, only add at the end.

## The amp's Vibrato, from the circuit (30 December 2026)

Tom, 30 Dec 2026: the tremolo belongs on the amp's face, "like it should be", and it is called **Vibrato** because that is
what the amp's own panel calls it. **Not heard by Tom in the rig until he says so.**

It is part of the amp effect (`amp`, `src/effects/amp/AmpVibrato.h`, used by `NamAmp`), three settings added after every
older one:

| Setting | Id | Range | Starts at |
| --- | --- | --- | --- |
| **Vibrato** (a switch) | `vibrato` | off, on | off |
| **Speed** | `speed` | 1 to 10, as the panel | 5 |
| **Intensity** | `intensity` | 1 to 10, as the panel | 5 |

**Off, or on with Intensity at 1, the amp is the amp of every build before, sample for sample** (a check, at 96 and
48 kHz). While it is off and the light cell has gone dark the sound is not touched at all.

What is built is the mid-1960s combo's own circuit, from the factory drawing's part values (a bench write-up of the same
circuit agrees with them):

- **The oscillator**: one valve whose output is fed back through a ladder of three capacitors (0.02, 0.01 and 0.01 uF)
  and three resistors; it runs at the one speed where the ladder turns the wave upside down. The Speed pot (3 M, with
  100 k under it) is the first of those resistors. Worked out from those parts the pulse runs from **3.1 times a second
  at Speed 1 to 11 at Speed 10** (6.9 at 5). The checks work the ladder out a second way, node by node, and hold the two
  to each other.
- **The lamp**: a second valve switches a small neon lamp. The neon strikes at about 76 volts and goes out at about 58,
  so it is either lit or dark: it is lit for about a sixth of each pulse. That is what gives this tremolo its shape, a
  quick drop and a slower return, quite unlike a smooth wave.
- **The light cell**: the lamp shines on a cell whose resistance falls from about 4 M in the dark to a few hundred ohms
  in the light, quickly, and climbs back slowly (in our model: down in about a millisecond, back in about 60).
- **Intensity**: a 50 k pot from the signal to ground with the cell from its wiper to ground. At 1 the cell is joined to
  ground at both ends and does nothing; at 10 it pulls the signal down by about 44 dB at the bottom of each pulse.

Measured on the amp: 27 pulses in four seconds at Speed 5; 44 dB deep at Intensity 10, 7.5 dB at 4.

**Published:** every resistor and capacitor above, the neon's two voltages, the lamp driver's resting voltage (17 V on
the drawing; ours settles at 17.7). **Ours** (said at the top of `AmpVibrato.h`): the valve's figures (a typical one of
its type), how hard the oscillator swings (set so the lamp driver rests where the drawing says), the cell's speed and
its curve of resistance against light, and the resistances the signal has before and after the pot.

Three things to know:

1. **It is applied after the whole capture.** In the real amp the cell sits between the preamp and the power valves, but
   a capture is the whole amp in one piece, so the pulse is put on its output. On a clean or edge-of-break-up sound the
   two are the same to the ear; on a hard-driven capture the real amp's power valves would clean up at the bottom of
   each pulse and ours do not.
2. **A reverb or delay after the amp in the chain is no longer pulsed**, as it was with the tremolo pedal at the chain's end.
3. **Switched on, the first second is a little uneven** (the first pulse comes at once, then six or seven pulses while the
   lamp driver settles). The real circuit does the same.

Left out: the faint tick some of these amps make, and the small loss of bass with the cell lit.

**It is saved with presets and songs like any other setting**, not kept per capture as the tone knobs are: a tremolo is
part of a song's sound, and Tom's songs already carry tremolo settings.

**On the face:** only a capture drawn as the combo shows the Vibrato switch and the Speed and Intensity knobs (`VIB` in
`remote/gear.js`); the other amps never had this circuit, so their faces leave the three settings off. The settings are
still the amp effect's, so if Vibrato is left on and the amp switch steps to another capture, it goes on pulsing with no
knob on the screen to show it: switch it off first, or with its footswitch.

**From a footswitch:** the switch job **Vibrato** (in a song file `switch 4 = Electric / amp vibrato`; pedal action 96,
`EffectsRack::actionAmpVibrato`) flips the amp's `vibrato` setting on that chain, lights the switch's screen while it is
on and, held, opens the amp's page. It is one new action beside the amp and drive steps, and nothing else: a switch job
"effect on off" could not do it, because that would switch the whole amp off. A soundcheck puts it back where it stood
like any other switch. The word and the number are on Tom's disk: never rename or renumber.

## The amp's Reverb, from the circuit (30 December 2026)

Tom, 30 Dec 2026: "the spring reverb could live on the amp face as well ... build the amp out like the amp, and if we end
up putting it on the amp, we probably want to make sure we get the sound bang on". **Not heard by Tom in the rig until he
says so.**

It is part of the amp effect (`amp`, `src/effects/amp/AmpReverb.h`, used by `NamAmp`), one setting added after every
older one:

| Setting | Id | Range | Starts at |
| --- | --- | --- | --- |
| **Reverb** | `reverb` | 1 to 10, as the panel | 1 (off) |

**At 1 the amp is the amp of every build before, sample for sample** (a check, at 96 and 48 kHz), and the springs are
not worked on at all. Every preset and song saved before it reads as 1. It is saved with presets and songs like any other
setting, **not** kept per capture. Only a capture drawn as the combo shows the knob (it sits where the panel has it, after
Bass and before Speed and Intensity); the other captures' amps are other amps and get no knob (see "The other amps" below).

What is built is the mid-1960s combo's own reverb, piece by piece, from the factory drawing's part values:

- **The send.** The signal reaches the reverb's driver valve through a very small capacitor (500 pF into 1 M). That
  thins the sound that goes to the springs: the guitar's lowest note is 11.8 dB down (a published analysis of the circuit
  says 12), 100 Hz is 18.7 dB below 700 Hz. This is why the real amp's reverb never muddies the low strings.
- **The driver and the tank's input coil.** A twin valve, both halves together, through a small transformer into the
  tank's 8 ohm coil. What moves the springs is the coil's current, and a coil lets less current through as the note
  rises, so the top is rolled off from about 1.1 kHz. The published figure of 28 mA through the coil at full drive
  is the one the level is set by.
- **The tank.** The long two-spring pan with the long decay that the amp shipped with. The maker's data sheet gives
  the two springs **33 and 41 thousandths of a second** end to end and a decay of **2.75 to 4 seconds**; ours ring
  3.0 seconds, and the checks hold both (a click comes out of the short spring after 32 ms and the long one after 40,
  measured in 1 ms pieces, and again after three trips at 98 and 122).
  The springs' own sound, the "drip" (high notes travel more slowly along a spring than low ones, so a click comes out
  as a quick chirp), is the published model of a spring from the university papers on the subject (a long row of
  small all-pass filters and a delay line that wanders very slightly), not the short all-pass chain of the first
  `spring` effect. A spring carries nothing above a few thousand cycles; ours stop at 4.3 kHz.
- **The return.** A valve brings the tank's tiny signal back up, through a .003 uF capacitor into the **Reverb pot**
  (100 k, a straight-line pot, as the drawing has it) and a 470 k resistor into the same point the dry sound reaches
  through 3.3 M with 10 pF across it. That mixing network is solved from its parts, so the knob has the real amp's
  feel: most of the action is between 2 and 5.
- **Then the Vibrato.** In the amp the reverb joins the sound before the valve the Vibrato works on, so with both on
  the **tail pulses too**, as on the real amp (a check).

**Where it sits.** The capture is the whole amp with its speaker, so the reverb is added to the capture's output and
not inside it. In the real amp the reverb is mixed in before the power valves and the speaker, which colour it a
little more. That is our one structural liberty and it is the same one the Vibrato takes.

**How loud each number is**, measured on Tom's own dry electric take through his edge-of-break-up capture (the
reverb against the amp alone): 2 is 19 dB under the amp, 3 is 13.5 dB under, 4 is 10 dB under, 5 is 7.6 dB under,
7 is 4.3 dB under, 10 is about level with it. Tom's old spring settings were 12 to 24 dB under, which is **1.6 to 3.2
on this knob**. The reverb's own sound has 12 dB less of the bottom (under 150 Hz) than the amp itself.

**Published, and ours.** Published and used as they stand: every resistor and capacitor of the send, return and mix;
the driver's 28 mA; the tank's coil (8 ohms at 1 kHz), spring times and decay range; the spring model's figures.
**Ours, and said so at the top of `AmpReverb.h`:** the tank's output for a given drive (data sheets say 1 to 5 mV; we
use 2.2 mV, so **the knob's strength is right only to within a few dB either way**: if Tom's ear says every number is
too wet or too dry, that one figure moves); the decay of 3.4 s inside the published range; the 4.3 kHz top of the
springs (the published example's; no measurement of this tank's was found); the resistances that set the coil's
1.1 kHz corner. **Left out:** the driver valve and the tank overloading when the amp is hit very hard (the reverb
here stays clean however hard it is driven), the springs' hum and crash when the amp is knocked, and the small
difference between one tank and the next.

**The tail.** With Reverb above 1 the amp counts as an effect with a tail: when the amp is switched off, or a song
changes the chain, the reverb rings out as a delay's or reverb's tail does, and when a chain that was switched off
comes back only the springs are cleared (`Effect::restartTail`), never the amp model. While the old chain rings out
it is fed nothing but silence, so its amp model **rests** (1 Jan 2027, after a review found two models running at once
for the springs' three seconds on every song change): once the amp has had a tenth of a second of exact silence in and
its model has put out under a millionth all that while, the model is not worked on and puts out silence, and the
springs and Vibrato carry on. The first sample that is not silence wakes it where it was. A check holds the sound to
an amp that never rests (no difference was measured on the three Dream captures) and the work while it rests to under
half (a quarter at 96 kHz, a twentieth at 48). With Reverb at 1 the model never rests, and nothing of this applies: the
amp behaves as before.

**The cost** is small: the springs are worked out at an eighth of the rig's rate (they carry nothing above 4.3 kHz), about
0.6% of a block at 96 kHz against the amp model's 10%.

**No switch job.** The real amp's footswitch has a second button that cuts the reverb. None was built: the knob at 1
is off, and Tom keeps it at a modest setting all night. If he wants one it is a small addition (a switch job beside
"Vibrato").

### Moving the old spring into the amp

`tools/spring_to_amp_reverb.py` does for the reverb what `tools/tremolo_to_vibrato.py` does for the tremolo, with the same
three ways to run it (a list that changes nothing, `--go`, `--undo`) and a kept copy of every file it changes, in a
folder "Before amp reverb" beside it. **It has not been run on Tom's files and waits for his pick.**

A `spring` goes into the amp's Reverb when an amp whose capture is drawn as the combo comes before it in the chain
(the nearest one). The knob is set so the reverb is as loud against the amp as the old one was, measured
with both effects' own code on Tom's take. Decay, Tone and Dwell are let go (the amp has one knob; its springs ring
about 3 seconds where Tom's old settings rang 1.2 to 2.1, so the same loudness is a longer, quieter tail). Until
31 Dec 2026 a spring with other effects between it and the amp stayed; Tom's word that day: "This spring should
definitely move to the AMP, and we'll get rid of the spring reverb out of the chain". So it now moves too, and the
list says which effects the reverb now comes before. On the copy of Tom's files of 8 Dec 2026 all 16 presets with a
spring move (to Reverb 1.65 to 3.44), and the songs that set the spring get one amp Reverb line.

### The other amps

A Reverb knob goes on an amp only where the real amp had one, and only when its reverb can be built from sources.
What the sources say about the amps Tom's other captures were taken from:

- **The two-channel valve head of 1990 with a reverb knob per channel:** a real spring tank, yes, but driven and
  recovered by transistor chips, not valves, and with a different, shorter tank. The combo's tank and valve circuit
  would be the wrong reverb on it. To build it: its factory drawing's reverb page and the tank's type number.
- **The four-channel valve head:** its manual says a **digital** reverb, mixed in by a valve, a level knob per
  channel. Nothing published says what the digital reverb is, so there is nothing to copy; the classic digital or
  the steel plate on the mixer is the honest stand-in.
- **The British 15 watt combo:** the 1960s original had **no reverb**. Today's factory model has a spring reverb with
  one Level knob; if Tom's captures are of that one, its tank type and drive circuit would be needed first.
- **The bass amps and the DI box:** none.

So no other face gained a knob.

## The tremolo pedal, from the circuit (30 December 2026)

Effect `wavetrem` (`src/effects/wavetrem/`), "Tremolo pedal (circuit)" under Modulation, for the acoustic chain or any
other. **Not heard by Tom in the rig until he says so.** It is the well-known three-knob tremolo pedal, from its factory
schematic (a bench write-up of the same pedal agrees with the values):

| Setting | Id | Range | Starts at |
| --- | --- | --- | --- |
| **Rate** | `rate` | 0 to 10 | 5 |
| **Wave** | `wave` | 0 to 10 | 5 |
| **Depth** | `depth` | 0 to 10 | 5 |
| **Level** (ours, on the strip under the face) | `level` | -12 to +12 dB | 0 |

- **The oscillator** is the pedal's own: an integrator (56 k and 0.5 uF) and a comparator that turns it round at 3.2 and
  7.8 volts, which makes a triangle. Rate (100 k with 10 k under it) sets how fast: **0.8 times a second at 0 to 10 at 10**.
- **Wave** is the gain of the next stage, 0.83 to 9.2 times (12 k in, 10 k and the 100 k Wave pot round it). At 0 the
  triangle passes whole; turned up it is made so big that the amplifier flattens its top and bottom, and by 10 it is a
  square: on, off, on, off.
- **Depth** (100 k) blends that wave with a steady voltage on its way to the gain cell's control pin (100 k and 0.1 uF,
  which round the square's corners so it does not click).
- **The gain cell** passes the guitar in proportion to that voltage. The sound's own road has the pedal's low cut at
  about 83 Hz (0.027 uF) and is about 1 dB under the guitar at Depth 0.

Two things the real pedal is known for are in the circuit and so in ours: **it is a little quieter than the guitar**
(1 dB at Depth 0, up to 2.5 dB at the top of each pulse with Depth up), which is what Level on the strip is for, and
**the triangle is gentle** (at Wave 0 and Depth 10 the pulse is about 8 dB deep; it only reaches silence from about Wave 7).

**Published:** every resistor and capacitor named above, the comparator's two voltages, the lines the stages stand on.
**Ours** (said at the top of `WaveTrem.h`): how far the comparator's output swings (set so the fastest Rate is 10 a
second, the figure quoted for the pedal), how near its supply the wave stage can swing, and the small loss in the two
buffers (set so Depth 0 is the 1 dB under that the write-up measures).

Checks (39, its own and the standard ones): the speed range, Wave's gain, the number of pulses at Rate 0, 5 and 10, the
depth at Wave 0, the silence at Wave 10, the low cut against the circuit's sum, no click at any setting, and it costs
about 0.1% of a block.

## The first tremolo is retired (30 December 2026)

`tremolo` is off the Add list (`EffectType::retired`). Every preset, song and chain that names it still loads and sounds
exactly as it did, and its line in `src/effects/Registry.cpp` stays for good.

**`tools/tremolo_to_vibrato.py`** moves Tom's own files in `Documents/GigRig` once he has listened and picked. **It has
not been run.**

1. On the rig, run `python3 ~/gig-rig-code/tools/tremolo_to_vibrato.py ~/Documents/GigRig`. It lists every file it would
   change and the settings it would write, and changes nothing.
2. Run it again with `--go` at the end to make the changes. A copy of each file goes first into the folder
   **Before amp vibrato** beside it.
3. Load the song again to hear it. `--undo` puts every copy back.

Where each tremolo goes: into **the amp's Vibrato** when the chain has an amp before it whose capture is drawn as the
combo (the tremolo's slot is taken out and the amp gains Vibrato, Speed and Intensity); into **the tremolo pedal**
everywhere else (the acoustic chain). A song's own lines follow the presets that song loads, and a switch row
`tremolo on off` becomes `amp vibrato` or `wavetrem on off`.

How the settings are matched: the same number of pulses a second, and the same depth in dB at the bottom of each pulse.
The pedal's Wave is matched to the old Shape by how long the pulse spends between loud and quiet, and its Level is set
to give back the pedal's own small drop. The amp has no Shape (its pulse is the lamp's), so the old Shape is let go.

**One thing Tom should know before he runs it:** the amp's circuit cannot pulse slower than about 3.1 times a second,
and most of his electric presets have the tremolo at 2.4 to 2.95. Those come out at Speed 1, a little faster than he had
them, and the list marks each one. A chain he wants slower than that can keep the old tremolo, or have the pedal put
after the amp by hand.

## The circuit gold overdrive and vibe in place of the first ones (30 December 2026)

Tom listened to both pairs and said the circuit ones "sound better in every circumstance". So:

- **`klon` and `univibe` are retired**: they are off the Add list, but every preset, song and chain that names one still loads
  and sounds as it did. Their lines in `src/effects/Registry.cpp` stay for good.
- The starter presets (`resources/presets/`) and the app's first "Drive test" chain use `horseman` and `lampvibe`, and the boost that a
  drive swap keeps (`boostSlot` in `src/SongBook.cpp`) is `horseman` or, in an older preset, `klon`.
- **`tools/pedals_to_circuit.py`** moves Tom's own files in `Documents/GigRig` (the `Effect presets` and `Songs` folders):

  1. On the rig, run `python3 ~/gig-rig-code/tools/pedals_to_circuit.py ~/Documents/GigRig`. It lists every file it would change and
     the settings it would write, and changes nothing.
  2. Run it again with `--go` at the end to make the changes. A copy of each file goes first into the folder **Before circuit pedals**
     beside it.
  3. Load the song again to hear it. `--undo` puts every copy back.

  How the settings are matched: Gain stays the same number (both are the pedal's own Gain knob). Treble goes to noon, because the first
  copy was far brighter than the real circuit and Tom's low Treble settings were there to tame it; noon is what he heard on the
  listening page. The old Output (in dB) becomes the circuit's Output pot, set so that the pedal is exactly as loud as before on Tom's
  own take, so it pushes the amp just as hard. For the vibe, Speed, Intensity and Chorus or Vibrato carry over (Speed is held to the
  unit's 0.5 to 7.6 Hz) and Level becomes the Volume knob, again matched for loudness. A quiet, subtle Chorus setting can need more than
  Volume 10 gives; the script then stops at 10, up to about 2 dB quieter than before. The loudness tables are at the top of the script,
  measured with each effect's own code.

### Tom's next picks the same evening: the fuzz, the wah and the green overdrive's tone stage

Tom listened to the second listening page (fuzz, green overdrive, wah) and picked:

- **The circuit fuzz** (`facefuzz`), in the version without the pickup's coil, with its Fuzz knob spread out (see "The round fuzz,
  from the circuit"). **`fuzz` is retired** (still loads). The script carries Fuzz over as the same number, sets Volume so the pedal is
  as loud as before on Tom's take (the first fuzz's Volume was in dB), and drops Tone and Bias, which the real pedal never had. The
  numbers on the new Fuzz knob mean more fuzz than the old ones did, so Tom sets it again by ear.
- **The circuit wah, Sixties** (`circuitwah`, `model` 1). It now starts on Sixties, and **Level 0 is as loud as the wah switched off**
  (Tom: no jump in level when it comes in, since the toe switch brings it in): `CircuitWah::evenDb` takes off the real pedal's own lift,
  measured on his take with the foot sweeping heel to toe and back every four seconds (6.9 dB for Classic, 5.7 dB for Sixties). Level
  still moves it up or down from there. **Second try, the same night:** with the whole lift taken off, Tom heard the wah as quieter than
  the dry guitar (it takes the lows away). A hearing model (time-varying Zwicker loudness, ISO 532-1) agreed, about 4 dB short, so
  `evenDb` now matches by how loud it sounds: -2.6 dB Classic, -1.7 dB Sixties (by plain level about 4 dB over dry). **`wah` is retired** (still loads). The script makes every first wah a Sixties wah at its own
  settings: the first wah's heel, toe, Q and depth do not mean the same things. A song's switch job `chain 2 / wah` (at the end of
  its line) drives whichever wah the chain has and is left alone.
- **The green overdrive's circuit tone stage**: the starter presets have `circuit=1` with every knob kept, and the script does the same to
  Tom's. Tone 9 was too bright for him; he sets Tone by ear. The switch still starts off in code, so an older file without the line
  reads exactly as before.

The script's loudness tables for the fuzz are at its top, measured with each effect's own code on the same take.


## Swapping drives: bypass loudness, Match and the drive's own EQ (31 December 2026)

Tom, 31 Dec 2026: "it'd be really nice just to be able to swap drives and have it sound good straight away",
"level match at bypass loudness", "Match button would be handy too. Then I can tweak from there", and "maybe we
do carry the EQ with the drives". Three things were built for it. **None has been heard by Tom until he says so.**

### 1. A drive newly added starts as loud as bypass

Every drive, boost and fuzz on the Add list now arrives in a chain at the level where switching it on makes the
guitar no louder and no quieter. Before, each arrived at its own factory setting, 6 to 11 dB louder than the dry
guitar, so the first thing after any swap was hunting for the level knob.

| Drive (its id) | Level setting | Starts at (a new one in a chain) | Its own start, as before, was |
| --- | --- | --- | --- |
| Green overdrive (`ts`, Circuit on) | `level` | -8.9 dB | 0 dB: 9.2 dB louder than bypass |
| Blue overdrive, first copy (`bd`) | `level` | -6.5 dB | 0 dB: 6.4 dB louder |
| Blue overdrive, circuit (`bluescircuit`) | `level` | 1.45 on the knob | 2: about 2.9 dB louder |
| Gold overdrive, circuit (`horseman`) | `output` | 1.1 on the knob | 1.5: 4.4 dB louder |
| Round fuzz, circuit (`facefuzz`) | `volume` | 3.15 on the knob | 6: 7.7 dB louder |
| Clean boost (`boost`) | `boost` | 0 dB | 9 dB: 8.9 dB louder |

- **How it was measured.** Tom's own dry take (the one the wah's even level was matched on), turned down 24 dB to
  the rig's real level, played through each effect's own code with every other knob at its start. Loudness is the
  hearing model used for the wah (time-varying Zwicker loudness, ISO 532-1), not a meter: a drive adds highs, and
  a plain level match sounded quiet to Tom on the wah. The level was moved until the model's loudness matched
  the dry take's.
- **Where it lives.** One table, `driveLevels()` in `src/effects/LevelMatch.cpp`: a line per drive with its id,
  the id of its level setting, the bypass level and, for a 0 to 10 knob, what each number does in dB (measured
  from the effect itself; a check holds the table to the effect). `SlotModel::fresh` (`src/effects/Chain.cpp`),
  the one door the page's Add and the laptop's Add button share, sets the level from that table.
- **No saved sound changes.** The effects' own starting values in code are untouched, so a preset or song that
  never wrote the level down reads as it always did (a check). Only a drive added new gets the bypass level.
- **The green overdrive newly added also says Circuit on**, since the circuit tone stage is Tom's pick (30 Dec)
  and the -8.9 dB figure is for it. With Circuit off the same loudness is at -11.4 dB.
- **The clean boost starts at 0 dB**, which is what "as loud as bypass" means for a boost: it does nothing until
  the Boost knob is turned up. If Tom would rather a boost arrived boosting, that is one number in the table.
- **The blue circuit overdrive's "Level 2 as loud as the guitar" did not hold** by this measure: Level 2 is
  about 2.9 dB louder than bypass on Tom's take, and 1.45 is even. Its own start in code stays 2 (saved sounds).
- **The retired drives** (`klon`, `marshall`, `fuzz`) are in the table for Match only; their starts are left
  alone, since they can no longer be added from the page.
- **One thing to listen for: the fuzz.** By a plain meter the fuzz at 3.15 reads about 5 dB under the dry guitar;
  the hearing model says its buzz makes up the difference. Tom's own by-ear fuzz preset sat about level with
  bypass on a meter, so he may hear the new start as quiet. Match (below) and the knob are there for that.

### 2. Match

A **Match** button sits on the dark strip under every drive, boost and fuzz in a chain (the strip is drawn for
it alone on a face that has nothing else of ours). Press it and play:

1. The rig listens to the guitar going into that effect and to what comes out, for three seconds of playing.
   Silence does not count, so there is no hurry; the bar under the button fills as it hears playing.
2. It moves the drive's own level knob so the output is as loud as the input.
3. It listens for another second and a half, three times at most, to trim what is left, and says
   "Matched: Level -9.2 dB (was 0.0 dB)".
4. If it hears no playing for ten seconds it says "Match: no playing heard, so nothing was changed. Play, then
   press Match." and changes nothing. Pressing the button again while it listens (it reads **Stop**) ends it.

Things worth knowing:

- **It matches the drive as it is set.** Gain, tone and every other knob stay where they are; only the level
  moves. So set the gain first, then Match, then nudge the level to taste. Pressing Match again later is the
  easy way back to the starting point.
- **It matches on what is played.** A strummed chord and a single-note lead do not come out of a drive in the
  same proportion, so match on the kind of playing the sound is for.
- **The effect and its chain must be switched on**, since it listens to what goes through them. Otherwise the
  rig says so and nothing happens. If the chain is changed while it listens, it stops and changes nothing more.
- **If the level is moved while it works** (you turn the knob, or a song or preset with the same effects loads), it
  stops, says "Match stopped: the level was moved, so Match left it there", and leaves the level where it was put.
  Press Match again to match from there.
- **If the knob runs out** (a boost cannot go under 0 dB, say) it stops at the end and says so.
- It works on the retired drives too, and with the carry lock on it is refused like every other control.
- The app's report has a `Match:` line: listening now, the last outcome, or "not used since the start".

How it works, for whoever maintains it (`src/effects/LevelMatch.h`):

- **The ear** (`LevelProbe`) is inside the chain. While a place is watched it takes the sound before and after
  that one effect, weights it as loudness meters do (the K filter), splits it into 22 third-octave bands from
  80 Hz up and adds each band's 50 ms power raised to 0.23, which is roughly how the ear adds bands up. A window
  where the input is under -60 dBFS is left out. On Tom's take it lands within about 1 dB of the Zwicker
  figures for the overdrives and boost and within 1.5 dB for the fuzz. **Nothing is watched unless Match is asked for: then not one sample more is worked on, and watched or
  not, the sound is the same samples** (checks).
- **The matcher** (`LevelMatcher`) runs on the message thread from `EffectsRack::tick`. It reads the ear's sums
  through atomics, never touches the sound thread, and moves the knob through the chain's ordinary setting door.
  It needs no new door into the sound thread's work: the ear is inside `Chain::process`, which already has its
  watch scope.
- **Checks** (`src/effects/LevelMatchChecks.cpp`, part `effects`; alone with `GIGRIG_EFFECT=match`): every
  drive in the effects list is in the table with a level setting that exists and a bypass level on its knob;
  the table's knob laws agree with the effects; a new drive sits near bypass on a made-up guitar; Match lands
  within 0.5 dB on every drive from its own start and from a far-off level; silence changes nothing; a chain
  that is not being matched is the same samples and works on nothing more; 6 dB of clean gain reads as 6 dB.
  Part `remote` holds the order and its refusals.

**A new drive needs two things, and a check fails if either is missing:** a line in `driveLevels()` naming its
level setting, with its bypass level measured as above (and its knob's law if the knob is 0 to 10 and not dB).
`fresh` and Match then both work for it with no other change.

### 3. The drive's own EQ

"Carry the EQ with the drives": a drive preset may now hold a graphic EQ after its drive, so an EQ shaped for
that drive is swapped in and out with it. Two changes make that work:

- `SongBook::isDrivePreset` accepts an `eq` that comes after a drive (it still refuses a preset with an amp, or
  an EQ before any drive, which is the chain's own EQ). The Drive page lists such an EQ with the drive's knobs.
- `tools/drive_eq_into_presets.py` adds a **flat** EQ straight after the last drive of every drive preset in a
  folder: it lists what it would do by default, `--go` writes the files and keeps the originals in the folder
  `Before drive EQ`, `--undo` puts them back. **It is not run on Tom's files until he says so**; it was tried on
  a copy of his backup (four presets would change, ten whole-chain presets with their amp are left alone).
  Since 1 Jan 2027 it takes a drive preset exactly as the app does (only drives, and EQs after one), leaves alone
  (and lists) a preset whose EQ would take a song's chain past 18 effects, and lists the presets that already
  are a drive with a graphic EQ (this build's Drive page and NEXT DRIVE take them; an older build did not).

**Which EQ, and why:** the seven-band graphic EQ (`eq`), not the channel EQ (`peq`). With every slider at 0 and
its level at 0 the graphic EQ is a wire: the output is the input, sample for sample, at 48 and 96 kHz, with no
delay (a check in `LevelMatchChecks.cpp`), so adding it changes nothing until Tom moves a slider. The channel
EQ at its starting values is not a wire (its low cut is in). The graphic EQ is also the pedal a guitarist
puts after a drive, with its bands where a drive needs shaping.

Two cautions:

- A build older than this one does not count a preset with an EQ in it as a drive preset, so on a rollback
  those presets drop off the Drive page's list (they still load) until `--undo` is run or the newer build is back.
- A song line that sets `eq` on a chain means the chain's first graphic EQ, which is still the base preset's when
  that comes before the drive. The script prints every such line it finds so they can be looked at.
