# The mixer

Built 26 November 2026. This is the rig's own mixer: the part that will replace the CQ12T.
It lives on the **Mixer** tab, the last tab in the app. The second build, the same day, added
what Tom asked for after reading the first: the studio-style blocks (warmth, an LA-2A style
compressor, a bus compressor, a tape machine), tap points for the monitors, stereo channels,
songs that set sends, the blend pedal's even-loudness travel and the toe switch.

**It starts switched off, and switched off it changes nothing.** Effect chains and loops go
straight to their returns and the CQ12T does the mixing, exactly as in every build before.
The self-test proves that sample for sample. Tick **Mixer on** and the app does the mixing
instead; untick it and you are back where you were.

## What the sound goes through

```
a socket, after its effects chain
  -> the channel: Trim, gate, source enhancer, saturator, EQ, compressor, 1176-style compressor, LA-2A style compressor
  -> out to the looper, which records the channel here, after all of its processing
  + every loop that was recorded from that socket      (each loop comes back on its own channel, at the same point)
  -> fader, pan, mute -> main mix
  (the direct out for a sound crew and the record point "after the looper" carry the channel
   after its Trim and before its processing, plus its loops)
  -> sends: the four reverbs and delays (after everything), and monitor 1 and monitor 2
     (each monitor chooses: before the processing, after the EQ, or after the compressors),
     and fill 1 and fill 2 when a fill is on its own sends
reverbs and delays: its own EQ (with HPF and LPF) -> the reverb or delay -> main mix (and the monitors and fills, if sent)
main mix and each monitor -> compressor, bus compressor, EQ, saturator, limiter, speaker delay, level -> a return
the main mix after its compressor and bus compressor (before its EQ) -> each fill that follows it -> its own EQ ... speaker delay, level -> a return
the FOH fader and its mute: over the main mix and both fills, after everything (never a monitor or the in-ears)
an in-ear channel -> its fader -> one monitor only (nothing else)
```

What follows from that order:

- **A loop is processed once, as it was played** (Tom, 27 Nov 2026). The channel's Trim, gate,
  enhancer, saturator, EQ and compressors are in the loop when it is recorded, and the loop comes
  back after them. So layers never pile into a channel's compressor, and changing the Trim or
  the EQ later does not change a loop already down. From there a loop shares the live sound's
  fader, mute, monitor sends and reverb. A track that recorded the acoustic and the electric
  together returns each half to its own channel.
- **A loop made while the mixer was off** has no channel processing in it, and one made with
  it on has. Switch the mixer on before a song, not during one.
- **The mixer's reverbs and delays are after the looper,** so they are never recorded into a
  loop and never into the "after the looper" recordings.
- **A volume pedal in an effects chain is before all of it:** before the looper, before the
  mixer and before the direct outs to a sound crew.
- **The mixer adds no delay.** A click comes out on the very sample it went in (checked by the
  self-test), unless the speaker delay is set, which adds exactly what it is set to.
- **The order of a channel's blocks can be changed** (Rearrange, next section). Trim stays first,
  and the loops, fader and sends stay after the whole chain, whatever the order.

### Rearranging a channel (3 Dec 2026)

Tom's end-of-project goal from the Behringer Wing: put a channel's blocks in another order, for
example the LA-2A style compressor before the EQ. On the board screen, tablet or phone, open a
channel's page and press **Order** (top right). It works like the Effects screen's Order page:
tap a block (it reads **Moving**), then tap where it should go (**▲ Here** or **▼ Here**). Tap it
again to put it down where it was. The light beside each block switches it on and off, and
**Edit** opens it on the channel's page. **Reset** puts the standard order back (it asks first).
A channel's page shows **⇅** beside its number when its order is not the standard one.

What stays put, whatever the order:

- **Input (Trim) is always first,** and the tuner's mute is there too.
- **Loops leave and rejoin after the whole chain,** so a loop is still processed once, as it was
  played, through the blocks in the order they were in when it was recorded. Changing the order
  later does not change a loop already down (like changing the EQ later).
- **The fader, pan, mute and sends come after the whole chain,** as before. The direct out and
  the "after the looper" record point stay before the chain, and "after processing" after it.
- **A monitor that takes its sends "after the EQ"** takes them straight after the EQ block,
  wherever it is now. With a compressor moved in front of the EQ, that monitor gets the
  compressor too. The EQ curve's "after" picture is taken at the same point.
- **A stereo pair** is one channel: both sides take the order.
- **Songs never change it.** The order belongs to the act, like the rest of the channel.

**Changing it while playing is safe.** The new order is not heard at once: the rig builds it
beside the one playing, runs it silently on the same sound for a tenth of a second so its
compressors and gates have settled, then fades across in 20 milliseconds. So there is no click
and no swell from a compressor starting from nothing (both checked by the self-test). While it
changes, that one channel costs twice its usual work for that tenth of a second.

**Files.** The order is saved in the act as one line in the channel's section, the blocks' ids
in order: `order=gate,enhancer,warmth,mixcomp,mixeq,comp,la2a` (`warmth` is the file word of the saturator's place: it held the Warmth block until 28 December 2026, and the word is kept so an older build still reads the line). The line is written only when the
order is not the standard one, so an act in the standard order saves exactly as before, and an
act with no `order` line (every act from before) is the standard order. An older build ignores
the line and plays the standard order, so rolling back is safe. The report's channel line ends
with **REARRANGED:** and the order when a channel is rearranged.

## The screen

Since 30 Nov 2026 the Mixer tab has two pages, the same layout as the phone and tablet screen
and the final 8 inch screen (design doc, "Faders screen and channel pages"). The rows along the
top (Mixer on, Record, the presets, ENC 5 and Lock, the notes and warnings) stay on both pages.

**The faders page.** Three tabs, like the CQ12T: **Inputs** (twelve channels; an in-ear channel
is drawn only on a night of in-ears, next section, and a spare channel only once it is switched on, see "The spare channels"), **FX** (the four reverbs and delays) and
**Outputs** (Main, Monitor 1, Monitor 2, Fill 1, Fill 2, In-ears 1, In-ears 2). Every fader is the same width on every
tab. Each strip has a name, a fader, a meter, a mute (On for an effect) and **Open**. A
channel's fader takes the colour of its name (red vocal, yellow acoustic, blue electric, orange
bass, purple stomp, green duo). The thin amber bar beside a meter shows how far the compressor
(or limiter) is turning down.

Press a strip's **name** to pick it (a green frame). **-1**, **-0.1**, **+0.1** and **+1** move
the picked fader by that many dB, standing in for ENC 6. The keyboard does the same: up and
down arrows 1 dB (with Shift 0.1 dB), left and right pick the strip beside it, Enter opens it.
The mouse wheel over a fader and dragging work as before; double-click puts it to 0 dB.

**A strip's page.** **Open** fills the tab with that strip. Down the left is its chain in the
order the sound meets it; press one and its controls fill the middle. Its own fader, meter and
mute stay on the right. **< Faders** goes back (so does Esc), and **<** and **>** step to the
strip before or after without going back. Stepping across stays on the part you were on (Input stays Input, the 1176 on the vocal goes to the 1176 on the acoustic); a strip without it opens on the nearest thing it has (its EQ, or its effect). A block that is switched out reads **(off)** on its
button; **On** above its controls switches it.

- **A channel:** **Input**, then its blocks in the order the sound meets them (a rearranged channel shows its own order), then **Sends**. The first page opened is on its **EQ**.
- **A reverb or delay:** **Levels**, the effect itself, **Send EQ**.
- **An output:** its blocks, then **Output**.

What each part holds:

- **A channel:** its name, which socket it comes from, trim, pan, what it records, a direct
  out, its sends to each monitor and each reverb or delay, and seven blocks of processing:
  **Gate**, **Enhancer**, **Warmth**, **EQ**, **Compressor**, **1176 style** and **LA-2A style**. Press a
  block's button to see its sliders; **This block on** switches it in and out. Double-click a
  slider for its starting point. Under the sends are two switches: **Stereo with channel N**
  and **Belong to this song, not the act** (both explained below).
- **A reverb or delay:** an **EQ on what goes into it** (its HPF and LPF keep an obvious reverb
  on a voice clean), which effect it is with the effect's own sliders, and how much goes into
  each monitor. The strip's fader is how loud it comes back. The tick
  box **Belong to this song, not the act** is explained below.
- **An output:** which socket it goes out on (see "The output sockets" below), mono or stereo, and its blocks, in the order
  the sound meets them: **Compressor**, **Bus comp**, **EQ**, **Tape**, **Limiter** and **Speaker delay**. Monitors also choose whether their sends are
  taken before or after the channel faders, and **from where in each channel**.
  An output's **Limiter** has a row of ten lamps (10 Dec 2026, Tom's ask): how many dB it is turning the sound down right now,
  1 to 20. They jump up at once and fall back slowly, so a short peak is seen. On the main output they also light when the
  limiter is holding the break music down. No lamps lit means the limiter is doing nothing.

The EQ is fully parametric, the same on every channel, output and mixer effect: a low cut, a
low shelf, **six bells** (each with where, how much and how wide), a high shelf and a high cut.

### What changed on 7 December 2026 (Tom's look round build 324)

- **A mixer effect's page runs in the order of the sound:** **EQ**, the reverb or delay, then
  **Sends** (upright faders, like a channel's: Main is how loud it comes back, then each monitor).
  **The filters block is gone**, because the EQ has an HPF and an LPF already. Nothing you saved
  changes its sound: when the app reads a set-up that had cuts on the wet sound, it moves them
  into the HPF and LPF of that effect's EQ (the same filter, now in front of the effect). If
  both were set, the tighter one is kept. The order of EQ and effect cannot be swapped: for a
  reverb or a delay the two orders sound the same.
- **Every output runs compressor, bus compressor, EQ, saturator, limiter, speaker delay, level.**
  Before, the EQ came first. A venue, monitor or output you saved loads as before; only the
  order the sound meets the blocks changed. If a compressor on an output is switched on, it now
  works on the sound before the EQ, so check its threshold once by ear.
- **The notch filters are off the screens.** Use a band of the EQ with its Q turned right up
  (Q 10 at 15 dB down takes a note out and leaves the octave either side alone, a check). **The
  EQ has two more bands for it, B5 and B6**, flat until you move them. A venue you saved with
  notch cuts in it still plays them, right after the EQ, and its Notches page is still shown so
  you can see them: move each cut to an EQ band, switch Notches off, save the venue, and the
  page is gone for good.
- **The speaker delay is one knob on every output**, on its Line delay page. Since the evening
  of 7 December 2026 (Tom's ask) its readout gives the milliseconds and the metres together
  ("29 ms · 9.9 m", about 2.9 ms a metre), the separate Dist control is gone from the phone,
  tablet and board screens, and the knob stops at 300 ms, a little over 100 metres, so its
  travel is finer. A venue saved with more than 300 ms reads 300.
- **A channel's Input page:** Trim is an upright fader, Pan is a round knob with a pointer (two
  quick taps put either back to the middle), and **Stereo** is a button beside them (next section
  but one, "Stereo channels").
- **The tools (Presets, Banks, Mute in, the limiter's tag, Mixer off) sit beside the bank tabs**,
  so the row of send choices under them has the whole width and none is covered.
  Since 1 Jan 2027, on a phone on its side, the tabs, the send choices and Presets share one row, Banks, Mute in, the limiter's
  reading and Mixer off are under **More**, and the faders keep their length, so the page scrolls a little to reach MUTE.
- **Laid out again on 1 Jan 2027:** a channel's Input page has IEM and Direct under Mode, a block's on switch is on its title
  row, and on the board and a tablet on its side the EQ page has RTA on the title row and Dyn beside Freq, Gain and Q
  ([remote.md](remote.md), "The layouts Tom kept").
- **On the Outputs tab a fill that follows the main mix says "delay"** under its name (it is the
  delay speaker's output), one on its own sends says "aux", and one with no socket says so.

**And from Tom's answers the same night:**

- **Every send starts after the fader, the monitor sends too.** Turn a channel down or mute it
  and it goes down in the monitors as well, which keeps the front-of-house balance and the
  in-ears together (the in-ear vocal channels are separate, so the singer's own voice is not
  touched). A monitor set-up saved before this build said "pre-fader" only because that was how
  every monitor started, so it now reads as after the fader.
- **Pre or Post is each send's own choice** (Tom, the evening of 7 December 2026, the way his
  Wing does it). On a channel's **Sends** page every monitor send, and every send to a fill
  on its own sends, has a small switch under its fader that reads **Post** or **Pre**.
  Post (how every send starts) follows the channel's fader and mute, so the monitor is a true
  picture of the room: push a send 2 dB over the others and that is 2 dB over what the room
  gets. Pre takes that one send before the fader and the mute, so it stays put whatever the
  channel's fader does. One monitor can have the vocal Pre and the guitar Post.
  While one of a channel's monitor sends is Pre, **Pre tap** appears beside the faders: where
  that channel's Pre sends are taken. **Post comp** (how it starts) is after all of the
  channel's processing, **Post EQ** is after the EQ and before the compressors, **In** is before
  any of it. It does nothing to a Post send, which is always the whole channel. A send to a
  fill is always the whole channel too.
  The switches and the Pre tap are saved with the act. The **Pre** switch that a monitor's and a
  fill's Level page had is gone from the phone, tablet and board screens. A monitor set-up you
  saved with Pre ticked still plays that way, and its sends read Pre, until you give a send a
  choice of its own; the laptop's Mixer tab still has that tick box.
  On the faders, with a monitor or a fill chosen in the row above them, a channel whose send there is Pre has a red line
  reading **PRE** under its fader (Tom's idea the same night, the red his desk uses), so it shows without opening the channel.
- **Changed the same evening (the interface pick moved to six output sockets):** the delay
  speakers no longer start on a socket of their own, and the two mixes that were added that
  morning as "Spare 1" and "Spare 2" are now **In-ears 1** and **In-ears 2**. See "The output
  sockets" below.
- **A stereo channel is one strip with one fader.** See "Stereo channels".

### The EQ curve and its live picture (28 Nov 2026)

On the phone and tablet screen the EQ is a curve with a point to drag for each of those ten
parts, and a live picture of the sound behind it (an "RTA"): Mixer, **Open** on a fader, **EQ**.
The steps are in [remote.md](remote.md), "The EQ curve".

**On this tab too, since 29 Nov 2026** (Tom's ask, so a mix can be dialled in on the laptop before
the board exists). Press a channel's or an output's name, then its **EQ** button under the
strips. Where the EQ's sliders used to be there is now the curve:

- **Drag a point** with the mouse: sideways is Freq, up and down is Gain. The ten points are
  the phone's: **HP** and **LP** (the cuts, on their own row near the bottom), **L** and **H**
  (the shelves) and **1** to **6** (the bells). You do not have to land exactly on a point.
- **Double-click a point** to put it back: a band to no boost or cut, a cut to off.
- **The mouse wheel** over the graph sets the picked bell's Q. On a touch screen or a trackpad,
  two fingers spread or squeezed do the same (not yet tried on a real touch screen).
- **Beside the graph** are the picked point's own **Freq**, **Gain** and **Q** as sliders for
  exact numbers (type a number into one, or double-click it to reset), **Point** to pick a point
  without touching the graph, **RTA** (Off, Pre, Post) and **Flat**, which flattens the whole EQ
  on its second press.
- **RTA** is the live picture: the blue shape behind the curve, low notes on the left. **Post**
  (how it starts) is the sound after the EQ, **Pre** is before it. The mixer must be on. Since
  16 Dec 2026 it is drawn as on the phone: a filled blue shape (the slow picture) with a thin
  bright line over it (the quick one), on 241 points. See [remote.md](remote.md), "The live picture, redrawn".

It writes the same settings the sliders wrote, so presets, songs and the sound are as before. A
mixer effect's send EQ is still sliders. The rig draws one live picture at a time: if the phone
and the laptop both ask for one, of different channels, they take turns and both flicker, so
switch one of them to Off. For a developer: `src/EqCurveView.*` draws and reports, `MixerPanel`
writes; the curve's sums are `src/effects/mixer/EqCurveMath.h`, shared with the check that holds
the real EQ to them (and written again in JavaScript in `remote/eq-curve.js`).

Two things changed in the mixer itself for it, and neither changes the sound:

- Every band of the EQ can now be set anywhere from 20 Hz to 20 kHz (the shelves from 20 Hz to
  2 kHz and from 500 Hz to 20 kHz), so a point can be dragged to wherever it is needed. Settings
  saved before mean exactly what they did.
- The mixer can hand a screen a copy of one channel or one output to draw. It only copies: a
  rig that is being looked at sends every return exactly what a rig that is not sends (a check).
  The report's Mixer part has a line for it ("EQ curve's live picture").

### Three kinds of channel EQ: Curve, Console, Program (28 Dec 2026)

Tom, 28 Dec 2026: the curve EQ stays ("I'm so used to using the squiggly line"), and two studio equalisers can stand
in its place when a sound wants their colour. **Not heard or seen by Tom until he says so.**

Open a channel and tap **EQ**. Three buttons sit beside the page's title:

- **Curve**: the mixer's own EQ with the curve and its draggable points, as before. Every channel starts here, and
  every act saved before 28 Dec 2026 loads here.
- **Console**: the transistor console channel equaliser (three bands and a high-pass filter, through transformers).
- **Program**: the passive valve program equaliser (the low boost-and-cut pair, the high bell, the high cut).

What each knob does is in `docs/effects.md`, "The two studio equalisers".

- **One place, one equaliser.** The chosen one runs where the EQ runs in the channel's order (so Order still moves
  "EQ"), and the EQ's own on switch is the same switch whichever kind is in. The other two are not run at all: they
  cost nothing and cannot change a sample (a check).
- **Each kind keeps its own settings.** Go to Console, set it, go back to Curve: the curve is as it was left, and
  Console remembers its knobs for next time.
- **The low cut comes across once.** The first time a channel is given the console or the program equaliser, it takes
  the curve EQ's HPF as its own (the console's nearest step: 50, 80, 160 or 300), so a voice's low cut is not lost by
  the swap. After that its HPF is its own.
- **A swap makes no click**: the new equaliser warms up beside the old one and the two cross over (a check).
- **Saved with the act.** A line `eq=console` or `eq=program` in the channel's section, written only when it is not
  the curve EQ, and the two equalisers' settings as two more `slot=` blocks after the seven. An older build reading
  such an act skips what it does not know and uses the curve EQ's settings (a check). On Tom's disk: never rename.
- The curve's live picture (RTA) and the dynamic bands belong to the curve EQ only.
- **Not on the outputs, the mixer's effects or the recording mix** (yet): those keep the curve EQ. On the laptop's
  Mixer tab the two equalisers show as two more blocks of sliders on a channel; the kind is picked on the page.

For developers: `MixChannelSetup::eqKind` (`eqCurve`, `eqConsole`, `eqProgram`; words `eqKindWords`), slots
`stripEqConsole` and `stripEqProgram` after the seven (`numStripSlots` 9, 10 since the de-esser; `numStripBlocks` and the order arrays stay
7), `Mixer::pushChannel` puts the chosen slot at the EQ's place; order `mix.ch` key `eq`; the page's chooser is
`eqKindItem` in `remote/screens.js`. Checks: part `mixer` ("eq kinds") and part `remote`.

### The de-esser (30 Dec 2026)

Tom, 30 Dec 2026: a bright vocal with slightly less essing. Every channel has a **De-esser** page after its last block (open
a channel; it is the page after the strip's blocks, before Sends). **Off on every channel to start**, and every act saved
before it opens with it off: switch it on for the vocal channels. What its knobs do is in `docs/effects.md`, "The de-esser,
from the manual"; start at Frequency 2.5K, Range NORM (5), Mode Normal, then turn Range up until the esses sit right and no
further. The ten red lamps on its face show how far it is turning down right now.

- **It runs last in the strip**, after the compressors and EQ in whatever order they are, never moved by Order (the Order
  page does not list it). So it hears the voice as the strip has shaped it, and everything after the strip (fader, sends to
  the reverbs and delays, the monitors, the looper, the recording) gets the de-essed voice.
- **Off, it changes no sample** on any return, whatever it is set to (a check).
- **Saved with the act**: one more `slot=deesser` block after the strip's others in the channel's section. On Tom's disk:
  never rename.

For developers: slot `stripDeEsser` (9; `numStripSlots` 10; `numStripBlocks` and the order arrays stay 7), appended by
`Mixer::pushChannel` to the strip's second chain after the order loop; `Mixer::channelDeEssDb` reads its meter (live
`mix.dess`, the channel report's "de-esser" part); the state's `deEsser` per channel, set with `mix.param` slot 9. Checks:
part `mixer` ("de-esser") and part `remote`.

### A band at 0 dB costs nothing (28 Dec 2026)

Every channel, every output, the recording mix and each mixer effect has its own EQ of ten filters, and each output
six notch filters, so a duo's act runs about two hundred and twenty filters, most of them sitting at 0 dB. Since
28 Dec 2026 a band, a shelf or a notch at exactly 0 dB is left out of the work: it gives back every sample exactly as
it came, so nothing you hear changes, to the last sample (checks), and a flat EQ takes about a fifth of the work it
did. The HPF and LPF always run, and so does a band with a Range (a dynamic band). Nothing to set and nothing saved.

### Dynamic EQ: a band that only works while it is loud (18 Dec 2026)

Tom's wanted-later list ("to give each instrument its own sound; not needed to gig"). **Not
heard by Tom until he says so.** It is inside the ordinary EQ, on every channel, every output,
the EQ in front of a mixer effect and the recording mix: each of the six bells (**B1** to
**B6**) can be made dynamic. Nothing new to switch on and no second EQ.

- **Range** is the switch and the amount in one. At **0 dB**, where every band starts and where
  every act, venue and song saved before reads, the band is the ordinary band it always was,
  to the last sample (a check), and costs nothing more.
- A **negative Range** cuts the band only while it is loud there: a boomy note on the
  acoustic, a harsh "ah" in a voice, sibilance, the stomp's ring. A **positive Range** lifts
  it only while it is loud. The band's own **Gain** is where it rests; Gain + Range is the
  furthest it goes.
- **Thresh**: how loud the band's own part of the sound must be before it starts to move, in
  dB. The band listens to the sound coming INTO the EQ, around its own Freq at its own Q, so a
  loud low note never moves a band set at 3 kHz.
- **Att** and **Rel**: how fast it moves and how fast it lets go, in ms. **Ratio**: how far it
  moves for each dB over Thresh (3:1 moves two thirds of a dB per dB; it never passes Range).
  Each band has its own (Tom, 18 Dec 2026).

**On the board's screen, tablet and phone:** Mixer, **Open** on a fader, **EQ**. Touch one of
the points **1** to **6**. Under its Freq, Gain and Q is a row marked **Dyn** with **Thresh**
and **Range**; move Range off 0 and **Att**, **Rel** and **Ratio** join them. A dynamic band's
button carries a **D**, and a **dashed line** on the graph shows where the curve goes when the
dynamic bands have moved all the way.

**The moving line** (second round, 18 Dec 2026, Tom: "a visual line to show what it's doing,
like a typical dynamic EQ band on a plugin"): while a dynamic band works, an **amber line**
leaves the curve at that band and the gap between the two is shaded; it comes back as the band
lets go. It is the curve as the EQ stands at that moment. The dashed line is how far it can go,
the amber line how far it has gone. It needs no RTA and shows with RTA off. On a channel's EQ,
an output's EQ and the EQ in front of a mixer effect (not the recording mix's EQ).

**On the laptop's own Mixer tab** (same round): the column beside the curve has **Thresh**,
**Range**, **Att**, **Rel** and **Ratio** under Freq, Gain and Q for the picked point (dimmed on
the shelves and cuts, which have none), and the curve draws the same dashed and amber lines.

A starting point for a boomy acoustic: B1 at the boomy note (often 100 to 200 Hz), Q 2 to 4,
Gain 0, Range -6, then bring Thresh down until the dashed line is only reached on the loud notes.

For a developer: `MixEq` in `src/effects/mixer/MixerBlocks.*`. Setting ids `b1thr`, `b1rng`,
`b1atk`, `b1rel`, `b1rat` (and `b2...` to `b6...`), added after every older setting: **never
rename, only add at the end.** The level is measured once per 16 samples from a band-pass
(`MixSvf::bandPass`) of the input; the bell's coefficients are then set for Gain plus the
offset. `MixEq::dynamicDb (band)` says how far a band has moved. The curve's sums
(`EqCurveMath.h`, `remote/eq-curve.js`) are untouched: the curve shows the resting EQ, the
dashed line is the same sums at Gain + Range and the amber line the same sums at Gain + how
far the band has moved. `Mixer::eqDynamicDb` reads those figures on the message thread (nothing
new on the audio thread); the page gets them as live `mix.dyn`, a list that holds only the EQs
with a dynamic band, so a rig with none sends nothing more. Checks in `MixerBlockChecks.cpp`
and `RemoteSelfTest.cpp`.

### The fuller reverb and delay: Hall and Studio (18 Dec 2026)

Two more choices for the mixer's four effects, beside Plate, Room, Spring and the three
delays: the **hall reverb** and the **studio delay** ([effects.md](effects.md) has what each
knob does). **Not heard by Tom until he says so.** Nothing uses them until one is picked.

**The classic digital reverb** (27 Dec 2026, Tom's idea; [effects.md](effects.md), "The classic digital reverb"): one
more choice, one of `mixerFxChoices` (**Classic digital** in the Type drop-down): the late-70s studio unit's eight programs, split Bass and
Mid decay, Treble, Depth, Vintage grit and Freeze. It has Width too. Not heard by Tom until he says so.

**The steel plate reverb** (28 Dec 2026, Tom's ask; [effects.md](effects.md), "The steel plate reverb"): the plate
rebuilt as a real one (**Steel plate reverb** in the Type drop-down): three plates, a Reverberation Time gauge for each,
the Input Filter, Width and Balance, Mod, a two-band Equalizer, Pre Delay and Mix. **A fresh rig's FX 1 is this one.**
**The first, simple plate has left the mixer** (Tom, 28 Dec 2026): an act or a song saved with it in a slot opens with
the steel plate in its place, with its decay, pre delay, low cut, tone and width carried over and its reverb about as
loud as it was (the table is in [effects.md](effects.md)). Nothing is written to the file until the act is saved. The
in-ear channels' own reverb is the steel plate as well (see "In-ear channels"). The VU needle on its face shows the
reverb leaving the plate. Tom on the listening page's clips and pictures, 28 Dec 2026: "looks really cool, as well as
sounding much better"; not played live by him until he says so.
**The simple room and hall have left the mixer too** (Tom, 28 Dec 2026: "These older reverbs can be removed now"): an act or a
song saved with either in a slot opens with the classic digital reverb (Room A, a hall program or Chamber), its settings carried
over and its reverb about as loud as it was (the tables are in [effects.md](effects.md), "The classic digital reverb"). A fresh
rig's FX 3 is the classic reverb on Room A. Both are still made for saved guitar chains.

**Stereo: the Width knob** (second round, 18 Dec 2026, Tom: "Lets do stereo verbs and delays ...
stereo everywhere except when output channels are in mono"). Each of the two has a **Width**
knob that starts at **0**, where it is the mono effect exactly as before. Turned up, the hall's
tail and early bounces are different in each ear, and the studio delay's repeats go left, right,
left (a ping-pong), further apart the higher Width is.

- **Heard in stereo** on every output that is stereo: the in-ears, a stereo main mix, a stereo
  monitor, and the recording mix.
- **An output that is one signal** (a wedge, a fill, a main mix set to mono or on one socket)
  gets the two sides added together, and that sum is the mono effect to the last sample: **it
  plays exactly what it plays at Width 0** (checks). So Width can be set for the in-ears without
  a thought for the room.
- The effect's own recorded file (the wet sound alone) is still one signal, the two sides together.
- **Since 27 Dec 2026** (Tom: "the recording mix gets this really cool full stereo image, and the
  main mix doesn't necessarily need to be confined to that") the **Plate**, **Room**, **Digital**,
  **Tape** and **Analog** have the same Width knob, starting at 0: the plate uses its two outputs
  (it always added them for one tail), the room its eight lines added another way, and each delay a
  second line of repeats turned over at every pass (`src/effects/SideLine.h`), so its repeats go left,
  right, left too. The **Spring** stays mono, like the spring tank in an amp. **With the main mix
  mono, on one socket or on Out 1 + 2, the recording mix still has every effect's full Width.**
  An instrument's chain is still one signal up to the looper and the channel strip, but since 28 Dec 2026 a
  stereo effect in a chain hands its stereo part on beside it ("Stereo from a chain", below). **The chorus** (Tom, later the same day: "build a width function into the chorus
  too") has a Width knob and, for one day, could be picked for a mixer effect slot under the drop-down's **Mod**
  heading (the one stomp box there; no longer offered, see the end of this paragraph): on a
  send its two voices go one to each side. There the mixer tells it, with the text word `send` that is
  never saved, to pass its input whole, so the send is its voices alone; in a chain its dry share is as before, and
  since 28 Dec 2026 its Width is heard by whatever plays left and right ("Stereo from a chain", below).
  **The spatial chorus** (28 Dec 2026, Tom's ask: a rack chorus for the slots; `docs/effects.md`, "The spatial
  chorus") is the choice under **Mod**: a studio rack unit, stereo by nature, with its own four mode
  buttons. Every effect under Mod answers the word `send` (the mixer sets it by the heading, not by the effect).
  **The pedal chorus left the list the same day** (Tom: "the pedal chorus can probably leave the mixer list now
  that we have the dimension"): its registry word is "Kept", so an act or song saved with it in a slot still
  loads it and it still sounds as it did there (the mixer still tells it `send`); it stays in Add effect for the chains.

For a developer: chains stay mono. A stereo effect puts the sum of its sides through the chain as
always and keeps half their difference as a **side signal** (`fx::Effect::side`, `useSide`,
`sideChunk`); `fx::Chain::setSide` collects it through every fade the chain makes; `Mixer::process`
adds it (plus on the left, minus on the right) only to outputs that are not mono, after everything
it always did. No side signal (every other effect, Width at 0) = not one sample more is worked on.
Setting id `width` on each of the seven, added at the end: never rename.

**Picking one:** Mixer, the FX bank, **Open** on a slot, then its own page (the middle one,
between EQ and Sends). Under its face is the **Type** drop-down (see "The effect slots" below;
until 28 Dec 2026 it was a row of buttons). Pick one and that slot is now that kind, at its
starting settings. With a song's own effect loaded the song's copy changes and the act's is
left alone, as with every other setting there. On the laptop it is the Type box, as before.
The order is `mix.fx` with key `type` ([remote.md](remote.md)).

### Stereo from a chain (28 Dec 2026)

Tom's pick, 28 Dec 2026: a stereo effect on a footswitch is a pedal in the guitar's chain, and its stereo part
travels unseen to whatever plays left and right. The whole story and the table of what may follow the effect in the
chain are in `docs/effects.md`, "Stereo from a chain". **Not heard by Tom until he says so.** In the mixer:

- **Gets the stereo part:** the main mix when it is on Out 1 + 2 with **Stereo** on, **the recording mix always**
  (so a mono night still gives a stereo recording), a monitor that is left and right, and the in-ears outputs.
- **Never gets it, and plays exactly what it played before:** a main mix that is one signal, a wedge, a fill,
  the mixer's reverbs and delays, a direct out and a channel's own recording file. An in-ear channel never carries a chain's (its own reverb's wide part is its only one, and only its in-ears get it). (The phone feed is the
  recording mix, so it has it.)
- **Loops are in stereo too** (step two, the same day): a loop recorded with a stereo effect on keeps the stereo
  part beside it and plays it back to the same stereo places, following the channel's fader, pans and sends as
  the loop does. The loop itself is the one signal it was, so everything in the line above plays a loop exactly
  as before. After a crash a loop comes back as the one signal.
- It follows the channel: Trim, the gate, EQ and compressors (the compressors listen to the channel's own sound
  only, so that is squeezed as before), the keyed compressor, the fader, the mute, both pans, each monitor send
  and its Pre or Post, and the tuner's silence.
- **All three kinds of channel EQ carry it** ("Three kinds of channel EQ"). Tom, 28 Dec 2026, on hearing that a
  channel on the **Console** or the **Program** equaliser would play its chain's stereo effects as one signal: carry
  it, "otherwise I'll just get confused". So it goes through whichever EQ the channel has, with that EQ's boosts,
  cuts and filters. Each of the two studio equalisers is a circuit that colours the sound, so while a stereo part is
  there the rig runs two more copies of that circuit, one for the left and one for the right; the channel's own
  sound goes through its own copy and is the samples it always was. The two extra copies work only while a stereo
  effect is sounding in that chain (each is about a third of a hundredth of a block's time). **Not heard by Tom
  until he says so.**
- Nothing is to be set and nothing shows. With no stereo effect on in a chain, nothing more is worked on.

`Mixer::setChainSides`, `stripChannels` and `process`; for loops `Looper::setSides`, `Mixer::loopSides` and
`laneSideBuses`; checks "stereo from a chain" in part `mixer` and "loops in stereo" in part `looper`.

### The effect slots: FX 1 to FX 4 (28 Dec 2026; eight since the same day, next section)

Tom, 28 Dec 2026: the mixer's four reverbs and delays are no longer each tied to a job (they
were "Vocal plate", "Vocal delay", "Instrument room" and a spare tape echo). They are four
plain **effect slots**. Any channel can send to any of them, as before; what changed is that
each slot is yours to set up:

- **Name.** A fresh rig calls them **FX 1** to **FX 4**. To name one: Mixer, the **FX** bank,
  **Open** on the slot, touch the effect's block in the left-hand list (the middle one), then
  **Name** under its face. Type the name, press **Set**.
- **Colour.** **Colour**, beside Name, opens the same sheet of colours a channel has. **Auto**
  is no colour of its own: the slot then takes the colour its name gives it (a slot with
  "vocal" in its name is the vocal's red, as before) or the screens' plain one.
- **Type.** The **Type** drop-down beside them lists the rig's studio reverbs and delays,
  under two headings, **Reverbs** and **Delays**. Any slot can be any of them. The list is
  studio gear only (Tom, 28 Dec 2026): stomp boxes stay in the effects chains, and so does the
  **spring reverb**, which is no longer on it. An act or a song saved with a spring in a slot
  still loads with it, and the drop-down then shows it until you pick something else.
- **EQ.** The EQ in front of every slot starts flat, with no cuts. (**Flat** on the EQ page
  puts one that has been moved back.)

The name and the colour are **saved with the act**, with the rest of the slot's sound, so
press **Save** on the act to keep them. An act saved before 28 Dec 2026 keeps the names and
EQ cuts it was saved with: nothing in your own acts moves until you change it.

**Your songs still find their slots.** A song file names a slot (`mixer effect = Vocal delay /
...`, `send = Vocal / Vocal plate = -6`). A name is looked for in this order: a slot called
that now; `fx 2` (its number); and last the four names the slots had before 28 Dec 2026, so
"Vocal delay" means slot 2 even after you rename it. Every line the rig writes from now on
names the slot by its number (`fx 2`), because a name can change and each act may name its
slots differently.

For developers: `MixFxSetup::name` and `colour` (act keys `name=` and `colour=` in `[fx N]`,
the colour written only once picked, its words `channelColourWords`: never rename); orders
`mix.name` with `f`, and `mix.fx` key `colour`. **A slot's name and colour change nothing that
is heard** (a check). What a slot may hold is `mixerFxChoices()`, made from the effects list:
an effect is on it when its line in `src/effects/Registry.cpp` ends with `"Reverb"` or
`"Delay"` (`fx::EffectType::mixerSlot`), and the page reads the same word from the state's
`fxCatalogue` (`slot`), so **a new reverb or delay needs only that word on its own line**.
The word `"Kept"` (the spring) means a slot may still hold it but the page does not offer it:
to take an effect off the list, change its word to `"Kept"`, never to nothing, or acts and
songs that hold it would lose it.
The old names are `oldNames` in `mixerEffectFromWords` (`src/SongBook.cpp`): on Tom's disk,
never take one out.

### Eight effect slots: FX 5 to FX 8 (28 Dec 2026)

Tom, 28 Dec 2026: "the option of 8 ... makes sense", and for the slots not in use,
"disappearing works well". There are now **eight** effect slots. **FX 1 to FX 4** are as
before and always on the screens. **FX 5 to FX 8** are spare slots: they start **off**, and a
spare slot that is off is on no screen at all (no fader, no send, no chip), exactly as a spare
channel is until you switch it on.

- **To add one:** Mixer, the **FX** bank, **+ FX**. On the board and a tablet it is the small
  box after the last fader (it says how many are spare); on an upright phone it is the small
  button at the right of the row of chips above the faders. The next spare slot is switched
  on and its page opens, ready for a **Type**, a **Name** and a **Colour**.
- **To put one away again:** switch it **Off** on its **Setup** page. It leaves every screen, and
  whatever was sent to it stays in the act for the next time it is switched on. To clear it
  as well, use **Remove FX** (next section).
- **On an upright phone** the FX bank shows five faders at a time. With more than five to
  show the **FX** tab reads **FX 1/2**; tap
  it again while it is lit to turn to the second page, and again to come back. There is still
  one FX tab, so no tab gets narrower and no fader gets shorter.
- **A channel's Sends page** shows a send for every slot in use, in rows.
- **An off slot costs nothing.** The rig does no work for it, and a check holds that not one
  sample changes on any output whatever is sent to an off slot.
- **Your saved acts load with FX 5 to FX 8 off.** An act saved before them says nothing about
  them, so they go back to off with nothing sent, whatever the act before had. An act saved
  from now on keeps the ones you use, with every send to them.
- Song files name them `fx 5` to `fx 8`, or by the name you give them.
- What each spare slot holds to start with (a hall, the studio delay, the classic digital
  reverb, a plate) is only somewhere to start: pick anything in **Type**.

For developers: `numMixFx` is 8 and `firstSpareFx` 4 (`src/Mixer.h`). Slots 1 to 4 keep their
numbers in every file; the new sections are `[fx 5]` to `[fx 8]` (with `effect` and `eq`), a
channel's sends `fx5=` to `fx8=`: only added, never rename. `Mixer::loadAct` puts the spare
slots and every send to them back to how they start before it reads the act. The state marks
them `spare` (`mixer.fx[n].spare`); the page's rule is `hiddenFx` in `remote/screens.js`. The
recorder has a slot for each (`MixRecorder::maxTracks`), and the slow-block stopwatch times
each (`BlockLaps::mixFxTimed`).


### Front, back and room reverbs (28 Dec 2026)

Tom's way of placing instruments in one room for a mix: the **same** reverb in three slots
(sometimes four), each a different distance. Tom, 28 Dec 2026: the front reverb about 95%
early reflections and 5% tail, narrower, with the most pre-delay; the back one about 80 to
85% early, wider, more Depth, less pre-delay; the room about 5% early and 95% tail, wide,
next to no pre-delay ("that's already built in by getting rid of the early reflections");
on a dense mix a middle one too. Decays all the same or nearly ("it sorts itself out when
you get rid of the late reflections in the other two"). An HPF and LPF in front of each. Each
instrument's sends say where it sits; the room's fader says how much of the room there is.

**Not tried by Tom until he says so.** He wants to judge it in a whole mix, for remixes first
and perhaps live.

- **To set one up:** Mixer, **FX**, **+ FX** (or any slot), then in **Type** pick, under
  **Start as**, **Front reverb**, **Mid reverb**, **Back reverb** or **Room reverb**. The slot
  becomes the classic digital reverb set up as that one, its EQ's **HPF** and **LPF** are set,
  and it takes the name Front, Mid, Back or Room if it still had its own "FX N". Its sends,
  return, colour and on switch are left as they were. Then send to it from each channel.
- **Only somewhere to start.** All four: program Sm Hall B, Mid 2.0 s, Bass 2.4 s, Decay Opt
  off, **E/L** on. Then:

  | | Early | Width | Pre-Dly | Depth | HPF | LPF |
  |---|---|---|---|---|---|---|
  | Front | 95% | 3 | 35 ms | 10 | 250 Hz | 9 kHz |
  | Mid | 88% | 5 | 22 ms | 30 | 220 Hz | 8 kHz |
  | Back | 82% | 8 | 12 ms | 55 | 200 Hz | 7 kHz |
  | Room | 5% | 10 | 0 ms | 21 | 180 Hz | 8 kHz |

  Change the program on all of them together to keep them one room.
- **Nothing is saved by itself.** It changes the act that is loaded, as any knob does. To
  keep your gig acts as they are, use **Save as** with a new name (say "Duo Bianca remix");
  your gig act is never touched unless you save over it. The level of each slot (its return)
  is the venue's, as for every mixer effect, so in a lively room the room reverb can come
  down without changing the act.
- **E/L** and **Early** are on the plain strip under the classic reverb's face (they are not
  on the original): `docs/effects.md`, "The classic digital reverb", E/L.
- **A mono main** hears no Width: each reverb is its left and right added, as for every
  stereo effect. The front, back and room still differ there by early share, pre-delay and
  Depth.
- **Cost:** with E/L on the reverb does about a third more work (about 3.4% of one core each
  at 96 kHz against 2.6%, measured on the build machine), so four of them are about the cost
  of five plain ones.

For developers: `spatialRoleOf` and `startSpatialReverb` in `src/Mixer.cpp` (the recipe), order
`mix.fx` key `spatial` (words `front`, `mid`, `back`, `room`: the page's, never rename).

### A slot's pages: Setup, Feeds, EQ, the effect, Sends (1 January 2027)

The same day the **Bluetooth fader (BT) moved to the end of the Inputs** (Tom: "that Bluetooth
fader should probably go in the input section"): the phone's sound is a source, like a channel.
It is drawn only while the faders show the main mix, because that is the only place it goes.

Tom, 1 Jan 2027, after a first look on his phone: one slot was drawn grey and "there was no
difference" inside it; he "couldn't find a way to delete" a slot; and a slot "needs its own
input page ... a little bit more cohesive with the channel faders". **Not seen by Tom until he
says so.**

**What the grey fader means.** A slot drawn grey on the FX faders is switched **off**. A fresh
rig's **FX 4** starts off. The fader now says **OFF** in red under the slot's name, and every
page inside an off slot has a line under its heading that says so.

Open a slot (Mixer, **FX**, **Open**) and its pages run down the left in the order the sound
takes:

1. **Setup**, the first page, laid out like a channel's Input page.
   - **Name** and **Colour**: the slot's own, saved with the act.
   - **On / Off**: the whole slot.
   - **Save to song**: which reverb or delay the slot holds and every setting of it, into the
     loaded song's file.
   - **Save as default**: the same into Default sounds, which every song with no effect of its
     own in this slot uses.
   - **Reset**: the slot's name, colour, effect and EQ go back to how a fresh slot starts (FX 1,
     FX 2 and so on, with a flat EQ). Whether it is on, its levels (in-ear levels too), its
     **Duck** and every channel's send to it stay. If the loaded song has its own effect for this
     slot, the rig stops using it until the song is loaded again, so what you hear is the fresh
     slot (the song's file is not changed). It is how to start an older act's effects from scratch: reset, dial it in, then give
     it its name and save the act.
   - **Remove FX**: see below.
2. **Feeds**: every channel's send to this effect, one fader each, so you can bring an effect
   into a mix that is already balanced without opening each channel. These are the very sends on
   each channel's own Sends page. A fader fully down is no send. Channels that are switched off
   are listed too, with their names drawn dim; in-ear channels are not (they never feed an effect).
3. **EQ**: the EQ in front of the effect.
4. **The effect itself**, with its **Type** drop-down under its face.
5. **Sends**: where the effect goes, its level into the main mix and into each monitor and fill.

**The effect in the monitors** is set in two places that move the same faders: the slot's
**Sends** page, and the FX faders with a monitor's chip picked above them.

**The effect in the in-ears** (Tom, 1 Jan 2027: "separate IEM send levels for FX"; **not heard
by Tom until he says so**). While a person's in-ears are live, the slot's Sends page has two
faders for them: **Tom** (the wedge) and **Tom IEM**. Until the IEM fader is moved it sits at
the wedge's level and follows it, as every build before did, and the wedge's fader reads
**Tom + IEM**. Move the IEM fader and the effect has its own level in the in-ears; the wedge is
not touched. The button **Follow** under the IEM fader is lit while it follows the wedge, and the
fader is drawn dimmed; once moved, Follow goes dark. **Press Follow, or tap the IEM fader twice,
and it follows the wedge again** (1 Jan 2027: before that, one stray touch cut it loose for good). It is saved with the act (`ears1=`, `ears2=` in `[fx N]`, written only once set: on
Tom's disk, never rename); an older act has none, so its in-ears follow the wedge's send. The
order `mix.fx` with key `ear0` or `ear1` takes a level, or the word `monitor` to follow again.
A check holds that setting it changes the in-ears output only, by exactly the difference in
level.

**Duck** (Tom, 1 Jan 2027; **not heard by Tom until he says so**) is on the Setup page. It turns
the whole effect down while one channel sounds and lets it back up in the gaps, so a reverb or
delay stays out of the way of the words and blooms between the lines.

- **Duck key**: the channel that does the ducking, usually your vocal. **None** is no ducking,
  and then the other three are not drawn.
- **Depth**: how far the effect dips, 0 to 24 dB (6 to start).
- **Thresh**: how loud the key must be before the effect dips (-40 dB to start). The dip comes
  in over the 6 dB above it.
- **Rel**: how long the effect takes to come back, 50 to 2000 ms (300 to start). It goes down
  in about 10 ms.
- The small figure beside them is how far the effect is down right now.

The key is heard after that channel's own processing and before its fader, with its loops, so
turning the vocal down in the mix does not change the ducking. The dip is on the whole wet
sound, everywhere it goes: main mix, wedges, in-ears, fills and the recording mix. It is saved
with the act (`duckkey=`, `duck=`, `duckthresh=`, `duckrelease=` in `[fx N]`, written only
while there is a key: never rename). **With no key, or with a key that stays silent, not one
sample changes** (a check); the same check holds the dip to the Depth and that it comes all
the way back. **Remove FX** takes the key away; **Reset** keeps it (it is a level, like the
sends), and **Duck key: None** takes it away by hand. One of the studio delays has
ducking of its own inside it; this one works on any effect in any slot.

**Remove FX** works on any of the eight slots. The rig asks first and says how many channels
send to the slot. Then:

- the slot is switched off and goes back to how a slot starts (name, colour, effect, EQ, its
  sends to the monitors and fills); its level into the main mix stays, because that is the
  venue's;
- every channel's send to it is taken away, and so is any send to it that the loaded song sets
  (the song's file is not changed; the song's sends come back when it is loaded again);
- it leaves every screen, and **+ FX** brings it back as a fresh slot;
- **Save the act** to keep it that way. An act saved before still has the slot when it is loaded.

A **song** that names the slot keeps its lines in its own file. They do nothing while the slot is
off, and work again when the song is next loaded with the slot added back. No **footswitch** job uses a mixer slot, so
none is affected. In the act file a removed slot has the line `removed=1` in its `[fx N]`
section (on Tom's disk: never rename); it is only written for a removed slot, and a slot that
is on is never a removed one: however it is switched on (+ FX on the page, the laptop's Mixer
tab, an act loaded), it is an ordinary slot again (`Mixer::pushFx`; a check).

### The studio-style blocks

All four start switched off, and all are in the Effects tab's list too (under **Studio**), so
they can go in an effects chain as well.

- **Enhancer** (every channel, after the gate): a source enhancer made as the
  well-known live source enhancer rack unit from its manual (28 December 2026), the gentle alternative to a gate on a voice. While you sing the
  channel is untouched; between phrases it is turned down by **Depth** (0 to -20 dB), never shut, so spill and feedback
  in the gaps drop. Set **Threshold** (-18 to +12 dBu, as on the unit) so the green **Active** lamp is lit on words and dark
  between them. **Time Constant** (A fastest to F slowest) is how fast it follows the voice, up and down alike in RMS; **RMS / Peak**
  lit (Peak) opens in 20 ms whatever the Time Constant. **SC Filter** on the strip under it (ours, off to start) makes it
  listen only to the voice's part of the sound, so a kick near the microphone opens it less. The amber bar does not include
  it; its own turn-down shows in the report. `docs/effects.md`, "The source enhancer, from the manual".
- **Warmth** (every channel, before the EQ): a touch of valve-desk colour. **Drive** adds the
  harmonics, **Colour** leans it dark or bright, **Level** trims, and **Mix** blends the
  untouched sound back in. The loudness stays about where it was as Drive goes up.
- **LA-2A style** (every channel, last): the slow, smooth studio leveller with two knobs,
  **Peak reduction** and **Gain**, and a Compress or Limit switch. Kind to a voice or a bass.
- **Bus comp** (main and both monitors): the desk-style compressor that glues a mix together.
  Threshold, Ratio, Attack, Release (with Auto), Make Up, **HPF** (the SC HPF: a low cut on what it
  listens to, so the stomp does not pump the mix; see below) and **Mix** to blend the untouched sound
  back in. Since 28 December 2026 it is worked out from the original's circuit: see "The compressors,
  made as the originals" below.
- **SAT on every channel** (Tom, 28 December 2026: "Put the new saturator in the place of warmth turned down or off until I
  tweak the settings and save presets"): the third block of every channel strip is the saturator, **off to start**. The
  Warmth block that was there is gone from the mixer and from every list. An act saved with Warmth opens with the
  saturator off at its starting settings: nothing of Warmth is carried over (Tom: "I dont need anything associated with
  the old effect"), the rest of the strip and its order are kept (a check, part `mixer`). The `warmth` effect is still
  made, offered nowhere, so a saved guitar chain or preset with it still loads. A stereo part from a chain ends at a
  channel's saturator while it is switched on (one circuit, like the Console and Program EQs).
- **SAT** (every output; it took the tape machine's place on 28 December 2026): the saturator, seven kinds of analog
  saturation on up to three bands. Its Tape type with one band is the old tape machine, and an older venue or act
  that had the tape on keeps exactly that sound. For glue on a whole mix use Tape or Master with a low Drive.
  `docs/effects.md`, "The saturator", has every control.
- **Inflator** (the main output only, Tom, 28 December 2026: "it would be nice to add the inflator to the main bus"):
  the recording mix's inflator, after the SAT and before the limiter, **off to start**. It lifts the body of the mix
  without raising its peaks. It belongs to the act, like the main compressors and the SAT. An act saved before it
  switches it off; a venue never moves it. Every output holds one (the files keep one shape), but only the main
  output's page shows it. The colour EQs stay off the main output on purpose (Tom: the curve EQ is the surgical tool a
  room needs, and the SAT already adds colour). `docs/recording.md`, "The master chain", has its controls.

The amber bar beside a strip's meter adds up every compressor on that strip.

### The compressors, made as the originals (28 December 2026)

Tom's ask: the four compressors already look like the gear they copy, so make them behave like it too, from
the originals' manuals and circuits. **Not heard by Tom until he says so.** What each is built from, and what was
left out, is in `docs/effects.md`, "The four compressors against their originals".

**The channel Compressor** (every channel, and first on every output) is now the 1970s VCA compressor its face
shows. It has a new switch under the face, **Auto**:

- **Auto on is the original.** That unit has no attack or release knob: it measures the true loudness (RMS) of
  what it hears, and that one measurement is its whole timing. The harder it is hit the quicker it grabs (about
  15 ms for a sound 10 dB over the threshold, 5 ms for 20 dB, 3 ms for 30 dB) and it always lets go at 120 dB a
  second. The knee is hard. **Compression** runs from 1 through 4 at the top to infinity fully up, where it is
  a limiter. **Output Gain** runs from 20 dB down to 24 dB up. It adds the original's trace of colour (a little
  second harmonic, and a little third harmonic on low notes when it is squeezing hard).
- **Threshold is printed in volts, as on the unit** (.01 to 3). The figure under the knob is still in dB. On
  Auto the threshold is the sound's RMS level, which for a steady note is 3 dB under its peaks, so the same
  figure starts working about 3 dB later than on Manual.
- **Auto off is Manual: the compressor every build before had, to the last sample**, with its Attack, Release
  and Knee knobs (they are greyed on Auto, where the first two do nothing). A check holds it to that.
- **Nothing you have saved changed.** An act, venue or monitor set-up saved before the switch existed reads as
  Manual on every channel and output, so every mix sounds as it did. A channel or output that is new, or that
  you switch to Auto, is the original. To try it on an existing act: open the channel, **Comp**, flick **Auto**
  on, set the knee to 0, and save the act.
- **Moving every act over at once** (Tom, 28 Dec 2026: "Auto as a baseline setting? Sure we will try it"):
  `python3 tools/acts_to_auto.py ~/Documents/GigRig/Mixer/Acts` lists what it would do, and with `--go` it sets
  every channel's compressor in every act to Auto (knee 0, threshold 4 dB lower so it squeezes about as much as
  before), leaving a channel with a Key on Manual and the outputs' compressors alone. A copy of every act as it
  was is kept in the folder `Before Auto` beside the acts, and `--undo` puts them back. Load the act again
  afterwards, because the act in use is in the rig's memory and not in its file.
- **The Key and SC HPF work on both.** With a key, Manual is usually the one to use: ducking a bass under the
  stomp wants a 1 ms attack, and the original's own timing is slower than that. With a key the compressor adds
  no colour (it is only a gain then).
- The meter is the unit's own: amber, in decibels. It rests at 0 and swings left by as much as the compressor
  is turning down (the unit's GAIN CHANGE button). The two lamps under THRESHOLD show Below and Above.

**The Bus comp** is now worked out from a published drawing of the original desk compressor's circuit:

- **It listens to the mix after it has turned it down**, as the original does. So it is gentle just over the
  threshold and firmer the harder it works: the ratio on the knob is true at the threshold and grows by about 1
  for every 9 dB of reduction.
- **Ratio moves the threshold too**, as the original's switch does: 2 starts about 7 dB lower than 4, and 10
  starts about 3.5 dB higher, so switching ratio changes the feel more than the amount.
- **Attack and Release pull against each other**, because in the circuit they fill and empty one capacitor. A
  slow attack with a quick release lets a mix through nearly untouched; a quick attack with a slow release
  holds it down. The times on the knobs are right at ratio 4.
- **Auto release** is the circuit's two-stage one: a short peak (a snare, a stomp) is let go in a few
  hundredths of a second, so it leaves no hole, while what a long loud passage has built up is let go over
  about five seconds, so the mix does not pump. This is the Auto on the Wing's version of this compressor.
- **Auto Make Up** (Tom, 28 Dec 2026: "may be useful but usually off") is a switch of ours under the face,
  **off to start**. On, the rig gives back what the loud parts of the mix have lost on average over the last
  few seconds, so the mix stays about as loud as it went in while you turn Threshold and Ratio, whatever level
  the mix runs at. It only counts while the mix is near or over the threshold, so it stands still through a
  quiet passage and between songs (nothing creeps up in a silence). After a turn of a knob most of it is back
  within a second and it then settles over about four. **Make Up** is added on top of it. The meter still
  shows only how far the compressor is turning down. Off, it is not there at all (a check). It is saved with
  the mix like every other setting (`automakeup`).
- **The face is the rack module's** (Tom's photo): Threshold -20 to +20 (0 there is 18 dB under full level),
  Ratio 1.5, 2, 3, 4, 5, 10, Release .1, .2, .4, .8, 1.6, Auto, and **HPF** with the module's six places (Off,
  30, 60, 105, 125, 185 Hz). The desk unit's own .3, .6 and 1.2 s releases are still there for mixes saved with
  them, and are drawn only while one is in use. Make Up now goes to 20 dB.
- **A mix saved with the Bus comp on will sound a little different** at the same settings: about the same
  amount of reduction on a steady mix, but less on short peaks with a slow attack. Check it by ear and save.
- It is one compressor for the whole mix: it hears left and right added together.

**The 1176 style and the LA-2A style** were checked against their manuals and mended in small ways:

- 1176 style: 4 to 1 is exactly as it was (it is what your sounds use). 8, 12 and 20 now start a little
  later and bend more sharply, as the original's buttons do, and all buttons in is about 16 to 1 (the manual:
  "between 12 and 20"). Its Input and Output knobs are printed as the original's are: how far the knob is
  turned down from full, infinity at the left, 24 at the top, 0 fully up.
- LA-2A style: Limit now follows the curve table in the original's 1966 manual (a bend 10 dB wide, then all but
  flat; it was 12 to 1 before), Compress has the same bend and then 3 to 1, and half of the reduction is gone
  0.06 seconds after a note stops, as the manual says (it was a little quicker).

### SC HPF: a low cut on what a compressor listens to (4 December 2026)

Tom's ask: a compressor ducks audibly when something loud and low hits it, such as the stomp
box in the main mix. Every compressor in the rig now has an **SC HPF** knob (side-chain
high-pass): the channel **Compressor**, the **1176 style**, the **LA-2A style** and the
**Bus comp**, wherever they are (a channel, the main mix, a monitor, a fill, the recording mix,
an effects chain).

- It cuts the lows out of **what the compressor listens to** only. The sound itself is never
  filtered: the low end comes out exactly as it went in.
- Fully down it reads **Off**, and the compressor listens to everything, as it always did. That
  is where it starts on every compressor. Turn it up until the ducking stops: it runs to 500 Hz.
- The Bus comp has had this knob from the start, and until build 291 it started at 60 Hz. Since
  5 December 2026 (Tom's decision) it starts at **Off** like the others: no filter he did not
  set. A set-up saved with its own figure keeps that figure; one that never moved the knob now
  reads Off, so set it by ear and save. It cuts more gently than the others (6 dB an octave,
  the others 12).
- The setting is saved with everything else about that compressor: in the act for a channel's,
  in the venue or output set-up for the main mix's, in a preset or song for an effect chain's.

### The compressor's key: one channel ducked by another (4 December 2026)

Tom's ask: turn the bass down a little each time the stomp hits, so the stomp can sit quieter
in the mix and still be heard. A channel's own **Compressor** (the plain one, not the 1176 or
LA-2A style) has a **Key** list under its controls: **Off**, or any other channel.

- With a key chosen, the compressor **listens to that channel and turns this one down**. Its
  Thresh, Ratio, Attack, Release and Makeup work as always, on the key's level. Its SC HPF works
  on the key too.
- It hears the key **after that channel's own processing and before its fader**, live and
  looped. So a quiet stomp fader, or a muted stomp, still ducks the bass.
- With a key the compressor works **after the looper**, on the channel's live sound and its loops
  together. That is what makes it useful with a looped bass: a bass loop already playing is
  ducked by each stomp, and a loop recorded while the stomp was going has no ducking in it (so
  it is never ducked twice). A monitor that takes its sends "after its compressors" hears the
  ducking; one that takes them earlier does not. Rearranging the channel does not move it.
- Key **Off** is the ordinary compressor in its ordinary place, exactly as before.
- Since 28 December 2026 the compressor has an **Auto** switch (see "The compressors, made as the originals").
  For ducking, leave it on **Manual**, where Attack and Release are yours to set; an act saved before that
  day is on Manual already.
- The compressor must be switched on for the key to do anything. If the key's channel is
  switched off the Mixer tab and the report say so.
- The key is saved with the act (one line, `compkey=`, written only when there is one). The
  report's channel line says `KEY from channel 3 Stomp`.

A starting point for the stomp ducking the bass: on the Bass channel, Compressor on, Key =
Stomp, Thresh about -30 dB, Ratio 3, Attack 1 ms, Release 120 ms, then move Thresh until the
amber bar shows 3 to 6 dB on each stomp.

### Setting levels: the two marks on a channel's meter

The compressors, the tape, the bus compressor and the limiter are all made for a healthy
level. Each channel's meter has a lighter band between two marks (-18 and -9 dB). Sing or
play your loudest and raise that channel's **Trim** until the peaks land inside the band,
then set the mix with the faders and the overall loudness with **Main**. If the limiter's
Ceiling has to go far down before it does anything, the channels are too quiet: raise the
Trims, not the Ceiling.

Trim comes first in the channel, before the looper hears it, so a loop is recorded at the
trimmed level and comes back as loud as the playing it was made from. Set the Trims before a
song: moving one later does not move loops already recorded.

### Gain: the interface's own preamp knob, beside Trim (7 December 2026)

*Built as a place-holder on 7 December. Since 11 December the rig can set the **Scarlett 18i16** (and the 16i16 and
18i20, 4th gen) on the rig computer: Gain, **48V** and **Inst** (see "Gain, 48V and Inst on the Scarlett" below).
**Not yet tried on the real unit.** On every other interface (the CQ, the laptop on Windows) the knob is dimmed and says
**No control**, and Trim works as it always has.*

**Trim** is a sum the rig does on sound that is already inside it. **Gain** is the knob on the
interface's microphone preamp, before the sound is turned into numbers. If Gain is too low the
sound is noisy, if it is too high it clips, and no Trim can mend either afterwards. So the right way
round is: Gain first, until the loudest playing is healthy without clipping, then Trim for the fine
setting against the two marks on the meter.

**The meter for setting it (10 December 2026, Tom's ask).** Between Gain and Trim on a channel's Input page is a meter named
after the channel's socket (**In 6**). It shows the sound exactly as the interface sends it, before Trim and before anything
else in the rig, in **dBFS**: 0 at the top is the most the interface can send, and anything that reaches it is cut off.

- The **bar** is the level now. The **white line** and the **figure** under the bar are the loudest it has been since you last
  tapped the meter.
- **CLIP** lights red the moment any sample reaches full scale and **stays lit** until you tap the meter, so a clip while you
  were looking at your hands is not missed. The rig itself counts them, not the screen.
- The green mark at **−18** is a good place for ordinary playing to sit, with the loudest moments reaching about −6.
  Set Gain (on the interface, or the knob here once the rig can turn it) so the loudest playing never lights CLIP.
- A stereo channel shows the louder of its two sockets. An in-ear channel has none: it shares its voice's socket.

The meter works on every interface, the CQ too, because it only reads what comes in. It changes nothing that is heard.
(`inMeter` in `remote/screens.js`; live `ins[].pk` and `ins[].c`; `AudioEngine::inputClips`.)

Tom wants Gain on the screen beside Trim and saved with the act, so that a gig's gains come back
with its mix. Whether the rig can turn that knob depends on the interface, and that is not proven
on Linux yet. So it was built in two halves:

- **The knob, its place in the act and all the rules** are in the app now.
- **The piece that talks to one make of interface** (a "backend") is not written. There is a marked
  place for it. Until one exists the rig has "no control".

**Where it is.** A channel's page, **Input**: the **Gain** knob is left of the Trim fader. On the
laptop's Mixer tab it is the **Gain** slider beside Trim.

**While there is no control (today):** the knob is dimmed, says **No control** and cannot be
turned. The rig refuses the order with a sentence that points at Trim, saves nothing and sends
nothing. Set the gain on the interface itself, "somewhere close to the ballpark" (Tom), and use Trim.

**Once an interface can be set, these rules already hold** (each is a check in the self-test, run
against a pretend interface):

- A Gain you set reaches the preamp of that channel's socket at once, and is saved in the act
  (one line, `gain=`, in the channel's part of the file).
- **A channel whose Gain has never been set leaves its preamp alone.** The knob says **Not set**.
  So an act saved before Gain existed moves no preamp when it is loaded, ever.
- The knob's range is the interface's own (for example 0 to 69 dB); a saved figure outside it is
  brought inside.
- A preamp belongs to a socket. If two channels are on one socket, the lowest-numbered ordinary
  channel that is switched on sets its Gain. An in-ear channel (it shares its voice's socket) has no
  Gain knob. A socket with no preamp the rig can set (a line input) shows **No control**.
- With the mixer off the rig leaves the preamps alone.
- Gain never changes a sum inside the rig: a rig that sets a Gain sends every return exactly what a
  rig with no control sends. Only the interface's own preamp changes.
- **48 V** (phantom power) is saved with the act since 12 December, but the rig never switches it on by itself:
  loading an act that wants it asks once, "48V on In 1. Are you sure?", Continue (see below).

**The report** has a **PREAMP GAIN** part: "no control", or the interface's name and each socket's
Gain, Inst and 48 V. A channel's line in the MIXER part adds `preamp gain` and `Line` or `Inst` once saved.

#### Gain, 48V and Inst on the Scarlett (11 December 2026)

*Built the night Tom's Scarlett 18i16 arrived. Proven against a pretend Scarlett in the self-test only, until it is tried
on the real unit.*

**What you need once on the rig computer.** The Scarlett's settings only reach programs while Focusrite's small helper
program (**fcp-server**) runs. Ubuntu does not include it, so `linux/scarlett-controls.sh` builds and installs it
(`docs/linux-setup.md`, "The Scarlett's controls"). After that the computer starts it by itself. Without it the Gain knob
says **Not ready** and the rig says why in a sentence (and in the report).

**Where it is.** A channel's page, **Input**: the **Gain** knob, and under it two buttons, **48V** and **Inst**. Each button
is only there when that input of the Scarlett has the switch (on the 18i16: 48V on inputs 1 to 4, Inst on 1 and 2; the line
inputs 5 to 8 have neither, and no Gain). The input meant is the Scarlett socket the channel's lead is in: with **Scarlett
inputs** on (12 December 2026, `docs/linux-setup.md`, "The Scarlett's inputs") the Electric channel's Gain and Inst are In 1's,
although its act still says socket 8.

- **Gain** works as the rules above say: what you set is saved with the act and sent to the Scarlett. The Scarlett has 70
  steps of about 1 dB from 0 to 69 dB, so the rig sends the nearest step.
- **The Scarlett's own knob.** The rig reads the Scarlett back a few times a second. If you turn the gain on the unit itself
  (or its Auto Gain moves it), on a channel whose Gain the rig has set, **the act takes the new figure**, the way a digital
  desk's scene holds what its preamp knob says; nothing is sent back to undo it. On a channel whose Gain was never set from
  the rig, the knob only shows the unit's figure with **(unit)** after it.
- **Inst** switches that input between line level and instrument level (the electric on input 1). It is **saved with the
  act** like Gain (`inst=` in the channel's part of the file, written only once set); never set, the input is left as it is.
- **48V** lights red while on (it shows the Scarlett's own state, read back). **Pressing it to switch on always asks first**
  ("48V on In 3. Are you sure?", short as a desk asks: Tom, 13 December 2026). Switching off asks nothing.
  - **The 48V mute** (Tom, 13 December 2026: "just have it mute the channel for a few seconds while 48 turns on"). Every time
    the rig switches 48V, on or off, it first fades out every channel on that input (the live sound only, the tuner's way: no
    click), waits a moment for the fade, switches, and lets the channels back in about three seconds later. So there is no
    need to pull the fader down, and the thump is not heard. Loops, other channels and the break music carry on. The report
    shows "48V mute:" while it is on. It is never saved. Pressing the 48V button on the Scarlett itself cannot be muted ahead:
    the rig only hears about it afterwards. **Since 12 December (Tom's change) 48V is saved with the
  act** (`phantom=` in the channel's part of the file, written only once set):
  - **Loading an act that wants 48V on** (or the rig starting with one) **never switches it on by itself.** Every screen shows
    one question for all the inputs that want it: **"48V on In 1 (Vocal) and In 3. Are you sure?"**. **Continue**
    switches them on; **Not now** leaves them off until you press that channel's 48V (or the app starts again).
  - An act that has 48V **off** switches it off at once, with no question.
  - The **48V button on the Scarlett itself** is taken into the act, like its gain knob.
  - The rig refuses any order to switch 48V on that did not ask first (checks).
- **Across a shut-down.** The Scarlett itself switches 48V off when it is powered off, unless Focusrite's own **Retain 48V**
  setting is ticked (the rig does not change that setting). The act remembers it, so after a start the rig asks its one
  question again and Continue puts 48V back.
- **Air and Safe** (12 December 2026, Tom's Scarlett tidy-up): two more buttons under Gain where the input has them.
  **Air** steps through the Scarlett's own three settings as its AIR button does: **Air** (off), **Air Pres** (Presence, a lift
  in the top end) and **Air Drive** (Presence + Drive, a little harmonic colour as well), then back to off. **Safe** is the
  Scarlett's Clip Safe: the unit turns its own Gain down a little before the converter would clip. Both are **saved with the
  act** like Inst (`air=` 0, 1 or 2 and `safe=` 0 or 1 in the channel's part of the file, written only once set; never set, the
  input is left as it is), and a press of AIR or SAFE on the unit itself is taken into the act. Which inputs have them is the
  unit's business (the rig offers them where fcp-server makes the controls: on the 18i16 inputs 1 to 4, read on the unit on
  build 440). **Air worked both ways on the W1; Safe did not stay on**: switched on (from the app or with amixer) on In 3 and In 4
  with nothing plugged in, the unit turned it off again within a fifth of a second, and the rig then takes that off into the act
  as with any press on the unit. Why is not known yet (the unit wanting a signal or a mic, or fcp-server).
- **Auto** (12 December 2026; Tom: "I typically set gain manually, but auto gain is a nice feature to have anyway"): a button
  under Gain that runs the **Scarlett's own Auto Gain** on that input. Press **Auto**, then play or sing as loud as you will in
  the show: the button reads **Listening** while the unit listens (about ten seconds), and the unit sets its Gain itself. When
  it is done, the Gain it chose goes into the act as if you had set it on the page (so save the act to keep it), and the button
  says how it ended: **Auto: Set** (done), **Too quiet** (nothing loud enough heard), **Too loud**, **At max** or **At min** (the
  Gain needed is past the end of the unit's range), **Stopped** (AUTO on the unit; stopped by a second press on the page the button just says **Auto** again, Tom, 13 December 2026, and the Scarlett's word for that, "Root", is never shown), **No answer** (the unit never
  said it started, or it ran over 30 seconds and the rig stopped it). Pressing it while it listens stops it. Nothing of it is
  saved: only the Gain it leaves. While it listens the rig sends that input no Gain, because a send would stop it. It never
  touches 48V, Inst, Air or Safe.
- **In-ear channels** have none of these: they share their voice's input.

**Which input is which.** The rig's In 1 is the Scarlett's input 1, and so on, while the Scarlett's own routing of inputs to
the computer is its default (inputs 1 to 8 first). That has not been checked on the unit yet.

**How it works** (for a later Claude): `src/ScarlettPreamps.*` looks for fcp-server's ALSA controls by name,
`Line In N Gain Capture Volume`, `Line In N Phantom Power Capture Switch`, `Line In N Level Capture Enum` (`Line`/`Inst`),
`Line In N Air Capture Enum` (`Off`, `Presence`, `Presence + Drive`), `Line In N Safe Capture Switch` and, for Auto Gain,
`Line In N Autogain Capture Switch` (1 starts it, 0 stops it, reads 1 while it runs) with `Line In N Autogain Status Capture Enum`
(`Success`, `DRover`, `MinGainLimit`, `DRunder`, `MaxGainLimit`, `Clipped`, `Cancelled`),
on the card whose name the sound device carries, through alsa-lib's control calls (no program is started). It looks again
every two seconds while it finds none (the helper starts after the app at switch-on, or restarts). `PreampControl::follow`
(a few times a second, message thread) sends what the act wants and takes in what the unit's knobs did. Remote: `mix.ch`
keys `inst` (true/false), `air` (0 to 2), `safe` (true/false), `auto` (true starts the unit's Auto Gain, false stops it; not saved) and `phantom` (true needs `"sure": true`; both save to the act), order `mix.phantomGo` (the answer to
the one question); state per channel `gainNow`, `phantomOk`, `phantom` (the unit's), `phantomAct`, `instOk`, `inst`, `instNow`, `airOk` (how many modes), `air`, `airNow`, `safeOk`, `safe`, `safeNow`,
`autoOk`, `autoRun`, `autoLast` (the short word for how the last run ended, `PreampControl::autoWordFor`),
`mixer.preamp.status` and `mixer.preamp.ask48`, live `ask48` (`n`, `s`, `text`; the page asks once per `n`, `askPhantom` in
`remote/core.js`). `PreampControl::pendingPhantom`, `answerPhantom`. Checks: part `gain` (`src/PreampSelfTest.cpp`, a pretend card with
fcp-server's own names and ranges).

**If the chosen interface turns out not to be controllable from Linux** (Tom: "I'd probably just
stick with Trim"): nothing has to be taken out for the rig to be right, because with no backend the
knob does nothing. To take the dimmed knob off the screens as well, change one word in the code
(`showWithoutControl` in `src/PreampControl.h`, to `false`).

**Set under one input layout, used under that layout only** (12 Dec 2026, found on the W1: an act from build 426 held Gain 0 on a
channel whose socket became In 4 when the Scarlett layout came in, and the app turned In 4 down). Each channel remembers which
layout its Gain, Inst and 48V were set under (`MixChannelSetup::preampLayout`, act key `preamplayout=` with the words `straight`
or `scarlett`; an act without it was set with no layout). Under another layout the rig sends that preamp nothing and takes
nothing from its knobs, the report's line for the socket starts **NOT SENT**, and the channel's Gain knob on the page reads
**Not sent** in amber (state `gainHeld`); set Gain, Inst or 48V again on that channel
and they belong to the layout in use. Moving a channel to another socket with **From** still takes its Gain with it, as on a desk.

### Where a monitor takes its sends from

Press **Monitor 1** or **Monitor 2**. **From where in each channel** has three choices:

- **Before its processing:** the live sound with no gate, EQ or compressor (the loops are as they were recorded).
- **After its gate and EQ:** the tone, without the squeeze. Good for a wedge, where a
  compressor brings feedback closer.
- **After its compressors:** everything, as the main mix hears it. This is how it starts.

It is separate from **Before the faders**, which decides whether the channel's fader and mute
change the monitor. The choice is saved in the monitor set-up.

### One wedge for a duo: Feed, Main mix (14 Dec 2026)

Tom's ask: on a tight stage or a fast changeover a duo shares one wedge, and then the wedge
should carry **the same balance as front of house, with its own EQ**. So a monitor, like a fill,
has **Feed** on its **Level** page: **Own sends** (how every monitor starts, and all a monitor
set-up saved before this day holds) or **Main mix**.

- On **Main mix** the monitor takes the main mix where a fill that follows it does: after the
  main output's compressors, bus compressor and tape (the act's), before its EQ. Its own sends
  are not used, so the act's monitor sends are kept for the next night with two wedges.
- **Its own EQ, compressor, limiter and level** are worked on after that, as on any monitor. The
  MON knob still turns it.
- **Never the room's:** the main output's EQ, notches, limiter, speaker delay and level, the FOH
  fader and its mute, the break music and Bluetooth, and the tuner's "whole main mix" silence
  leave it alone (with the tuner set to silence only the guitars, they are silent in the main
  mix and so in this monitor too).
- Its in-ears (In-ears 1 or 2) keep their own sends whatever its Feed says.
- Saved with the **monitors** set-up (`source=main` or `source=sends` under `[output monitor N]`,
  the same words as a fill's: on Tom's disk, never rename). Tom's set-up "3 Duo one wedge" uses it.
- Checks (part `mixer`): a monitor starts on its own sends; following, it has the main mix's
  balance; the FOH fader and the main output's level and EQ never move it; its own level and EQ
  do; it is saved with the monitors set-up and an older set-up reads as own sends.

### Stereo channels (keys, a backing track)

**On the board's screen, tablet or phone** (7 Dec 2026): a stereo channel is **one strip with one
fader** for two sockets. Open the channel, **Input**, and press the **Mode** button (it reads
Mono until pressed, Stereo after). **L from** and **R from** are the two sockets it listens to
(R from starts on the next socket along). Pan then reads L + R, and the strip says "stereo"
under its name. Press the button again for mono.

**Any channel can go stereo, whatever sits beside it** (changed 7 Dec 2026, after Tom tried it on
Duo instrument and was sent away to a spare channel). An in-ear channel is the only kind that
cannot. Nothing about the channels on either side changes.

How it works inside: the rig borrows one of the three **spare channels** (Channel 8, 9 and 10 on
the faders) that is not switched on, to carry the right side. It takes the last free one, so
**+ Ch** still gives Channel 8 first. That borrowed channel has no strip and no fader while it is
borrowed: it follows the stereo channel in everything. Press the button again for mono and the
borrowed channel is handed back, switched off. So there can be up to three stereo channels at
once, fewer if spare channels are in use as channels of their own. With none free the page says
so in words: switch a spare channel off, or make another stereo channel mono.

In the act's file such a channel has the line `stereowith=12` (the number of the channel that
carries its right side) and its `link=` line stays 0, so a build from before 7 Dec 2026 reads two
ordinary channels and never ties the channel to its neighbour. The report's MIXER part names the
channel and socket of the right side. (In the code: `MixChannelSetup::linkTo`, `stereoRightOf`
and `stereoLeftOf` in `src/Mixer.h`; the remote order `mix.ch`, key `link`, picks the spare.)

**On the laptop's Mixer tab** (the older way, still there; it only ever pairs a channel with the next one along): press the left channel of the two, then tick **Stereo with channel N** (the next channel
along). From then on the pair is one stereo channel: the left one pans hard left, the right
one hard right, and every fader, mute, send, EQ and compressor setting made on either is made
on both. Each keeps its own name and its own socket. On a mono output both sides are in both
speakers, so stereo keys still work on a mono PA. Untick it and both go back to the middle.
The two compressors work each side on its own (they are not tied together), which is the one
thing a true stereo channel would do differently.

In-ears in stereo use four returns: the starter monitor set-up **Two in-ears (stereo)** puts
Monitor 1 on returns 1 and 2 and Monitor 2 on returns 3 and 4.

### In-ear channels (29 Nov 2026)

Tom's ask: on in-ears each singer's vocal needs its own processing (its own EQ and compressor,
little or no reverb), sent before any fader, and the front-of-house fader never matters to it.
So a channel can be an **in-ear channel** for one monitor. Channel 8 (**Vocal (IEM)**) is
Tom's and channel 9 (**Duo vocal (IEM)**) the duo partner's; any channel can be made one.

**On the finished rig (7 Dec 2026) the in-ears are always on:** each singer has an in-ears
output of their own on an in-ear socket, beside their wedge, and the in-ear channel is heard
there all the time ("The output sockets" below). What follows about ticking **Type: IEM** and
about the XLR wiring is how it works on the CQ12T, the test interface, where a monitor is
either a wedge or the in-ears.

- **Its fader is its send** into that singer's in-ears, after all of its own processing. It is
  never in the main mix, a reverb, a fill or the recording mix, whatever its other sends say,
  and the monitor's **Pre-fader** and **Tap** choices do not touch it. Mute mutes it.
- **It is heard and drawn only when its monitor is set to in-ears, and the voice it copies is
  on** (Tom, 30 Nov 2026). Press **Mon 1** (or Mon 2) and tick **Type: IEM**, or load the
  **Two in-ears (stereo)** monitors set-up. Both in-ear channels are switched on to start with,
  so nothing else is needed: Tom's comes in with the in-ears, and the duo partner's only when
  the duo vocal is on as well (a duo act). On a night of wedges they are silent and not drawn,
  and the ordinary vocal's monitor send works as before. A monitor saved before 29 Nov 2026 is
  in-ears if it was stereo and a wedge if it was mono.
- **Type: IEM makes the monitor stereo** on its pair of sockets, and unticked it is a mono wedge
  on its first socket again. The board's outputs each keep one job (Tom, 30 Nov 2026): XLR 1 and 2
  main, 3 and 4 the delay speakers (the fills), 5 and 6 the wedges, 7 and 8 the right side of the
  in-ears. In-ear jack 1 is wired across XLR 5+7 and jack 2 across 6+8, so a wedge and that singer's
  in-ears are one click apart but never both at once. Inside, the interface's outputs 5, 6, 7 and
  8 go to XLR 5, 7, 6 and 8, so each in-ear pair is two side-by-side outputs, as the app sends a
  stereo monitor. On wedge nights XLR 7 and 8 are spare; the delay speakers never move.
- **Its own reverb** (Tom, 30 Nov 2026): **Rev** on the channel's page, with **Rev** (how much)
  and **Decay**. A short plate after all its processing, off to start with. Only its in-ears hear
  it; the main mix never does. **It is the steel plate since 28 Dec 2026** (Tom: "the in-ear should
  definitely use the new plate"): **Rev** is the plate's Mix, 0 to 100 (it starts at 50), and
  **Decay** its Reverberation Time in seconds, 0.5 to 5.5 (it starts at 1.0), on plate B with 20 ms
  of pre delay and the Input Filter at 160 Hz. The voice itself always stays at full level. **In
  in-ears that are left and right the plate is heard wide** (its Width, 100 where it starts; the
  wide part rides beside the channel as a side signal, so a monitor that is one signal plays the two
  sides together and the main mix still gets nothing: checks). An act saved while this reverb was
  the first, simple plate opens with its settings carried over at the level they had, as a mixer
  slot's are, and the file changes only when the act is saved. **The cost** (measured 28 Dec 2026 in the
  build container at 96 kHz / 64, each plate at these in-ear settings): the steel plate takes 2.7% of
  a block where the first plate took 1.2%, so 1.5% more for each in-ear channel whose Rev is on and
  whose in-ears are live, 3.1% more with both singers' reverbs on (about 2.6% on the W1, which runs
  these effects in about 0.85 of the container's time). Width and the length make no difference to
  it. With Rev off, or the in-ears not live, it costs nothing, as before.
- **It takes over the send of its own voice.** While an in-ear channel sounds, the ordinary
  channel on the same socket sends nothing to that monitor (its send reads **(IEM ch)**), so
  the voice is not in the in-ears twice. Back on wedges the ordinary send is used again.
- **On and off from the monitor's page.** An in-ear channel that is off is not drawn, so the
  monitor's page has **IEM ch 8** (and **IEM ch 9**) to switch it off by hand. Solo on in-ears needs
  nothing: with the duo vocal off, channel 9 stays silent by itself.
- **Do not make the vocal itself an in-ear channel.** Channels 8 and 9 are the in-ear vocals.
  Setting the ordinary Vocal's **IEM** to Mon 1 turns that very channel into the in-ear send: it
  leaves the main mix, it vanishes on wedge nights and its EQ is the main vocal's EQ. The app
  warns when a second channel is made the in-ear send for the same monitor. A mixer saved by
  build 180 had channels 8 and 9 as ordinary channels, so the in-ear channels never appeared on
  Tom's rig until the mend of 30 Nov 2026 (below, "For developers").
- **Mute and the monitors.** Since 7 Dec 2026 a monitor's sends start after the fader, so a
  channel's mute reaches the monitors too. A monitor set to **Pre** hears a channel whatever its
  fader and mute say, so with the vocal muted, a pre-fader monitor's meter still moves.
- **To make a channel one:** press it, then **IEM** at the bottom: **Mon 1** or **Mon 2**.
  The strip has a teal frame and **IEM 1** over it; on the phone it is teal with **IEM Tom**
  under its name, and shows its own fader whatever the faders are showing.
- Its loops: a loop recorded from its socket (the vocal's) comes back in it as well, so a vocal
  loop is in the in-ears through this channel.

### Fill speakers, aux and sub sends (29 Nov 2026)

Two more outputs, **Fill 1** and **Fill 2**, for delay speakers down the back of a long room, a
pub's house system, or a sub. They start on no socket, so nothing changes until one is
chosen. On the finished rig a fill is put on any of **Out 1** to **Out 4** when the night needs one
(see "The output sockets").
They are saved with the **venue** (a delay speaker belongs to the room), and the sockets they
use stay with the rig, as the main's do.

- **Feed: Main mix** (how it starts): the main mix as it stands after the main output's
  compressor and bus compressor and **before its EQ** (Tom, 10 Dec 2026; until build 382 it
  was taken after the main's EQ, limiter, delay and level), with the tuner's mute and the break
  music in it, then the fill's own EQ, notches, compressor, limiter, **speaker delay** and
  level. So the mix is the same everywhere, and the room's part is each speaker's own: the
  main output's EQ, limiter, speaker delay, level and mute are your own speaker's alone, and a
  fill has its own of each. The main output's **tape** runs after its EQ, so it is not in a
  fill either. **The FOH fader** ("The FOH fader" below) is the one fader over them all. A
  venue saved before this plays its fills without the main's EQ under them: set each fill's
  own EQ once and save the venue.
- **Feed: Own sends**: an aux. Each channel and each reverb or delay gets a send to it (on the
  channel's page, beside the monitor sends), taken after the faders unless **Pre-fader** is
  ticked. For a sub: send the kick and bass, and set the fill's EQ **LPF**.
- **The delay by distance.** Press the fill, then **Delay** under it: the knob's readout gives
  the milliseconds and, beside them, the distance in metres from the main speakers to the fill
  speaker (sound travels about 0.343 m in a millisecond, 2.9 ms a metre, at about 20 degrees).
  The laptop's Mixer tab still has **Dist** as a control of its own. The same readout is on the
  main's and the monitors' speaker delay. On a fill the distance leaves 2 ms out
  (Tom, 30 Nov 2026: a little, less than you might think), so the stage sound arrives first and
  the room still hears the sound coming from the band: 10 m is about 31.2 ms. With the main's
  own speaker delay set, the fill's delay adds to it.
- The report gives each speaker delay in ms and metres.

### Sends that belong to a song

A song can set how much of a channel goes to a reverb or a delay. It can also say which
reverb or delay one of the mixer's four effects is and how that is set (next section). It
changes nothing else in the mixer: **the act keeps** each effect's EQ and cuts, **the venue
keeps** its level and the main output.

1. Load the song. On the **Mixer** tab press **Open** under the channel (say **Vocal**), then **Sends**.
2. Tick **Belong to this song, not the act** (on screen: **FX sends: Per song (not act)**). The four reverb and delay sends are now marked
   **(song)**.
3. Set them.
4. On the **Songs** tab press **Keep these sounds for this song**. The song's file gets a line for each,
   such as `send = Vocal / Vocal plate = -6.0`.

When another song loads, the sends go back to what the act says, unless that song has lines
of its own. The **Default sounds** file may have send lines too: they apply to every song
that does not name that channel and effect itself. By hand, a line reads
`send = channel / reverb or delay = level in dB` (or `off`), with the channel and the effect by
name or by number (`channel 1`, `fx 2`).

### A reverb or delay that belongs to a song

Tom's decision, 27 Nov 2026: the vocal's delay and reverb and the acoustic's room live in the
mixer, after the looper, and a song that has its own delay time or its own tape echo keeps it.

1. Load the song. On the **Mixer** tab press **FX**, then **Open** under the effect (say **Vocal delay**), then **Levels**.
2. Tick **Belong to this song, not the act** (on screen: **Type + settings: Per song (not act)**; it read "not venue" before 6 Dec 2026). The **Effect** box now reads **Effect (this
   song's)**.
3. Choose the delay or reverb and set its sliders.
4. On the **Songs** tab press **Keep these sounds for this song**. The song's file gets a line
   such as `mixer effect = Vocal delay / tapedelay / time = 121.30 / feedback = 19.60 / ...`.

When another song loads, the act's own effect comes back, unless that song has a line of its
own. The **Default sounds** file may have these lines too. By hand a line reads
`mixer effect = which one / the effect's id / setting = value / ...`, with the effect by name
or number (`fx 2`; the rig writes the number, see "The effect slots"); a setting left out takes
the effect's own starting value. The ids are those of every reverb and delay on the effects
list (`plate`, `room`, `spring`, `hall`, `tapedelay`, `analogdelay`, `digitaldelay`,
`studiodelay` and any added since).

**Save to this song** and **Save as default**, under the tick box, do steps 2 to 4 for that one
effect in one press: the effect as it is now is written into the loaded song's file (or the
Default sounds file) and nothing else in the file changes.

**Back to default for this song**, beside them, is the way back: it takes the loaded song's own
line for that one effect out of its file, and nothing else, so the song follows the Default
sounds again (or the act's own effect, where the Default sounds have none). Use it when a
reverb moves about too much from song to song. So the three buttons are: **Save to this song**
(this song gets its own), **Save as default** (every song without its own follows it) and
**Back to default for this song** (this song stops having its own).

Tom's split, 27 Nov 2026: **the song carries the effect's own settings** (which delay, its time,
how much reverb), and **the send level is the venue's choice**, set on the channel and saved
with the act. A song with no vocal delay has the mixer's delay with its **Mix** at 0, so it
stays dry whatever the send is. (`send =` lines in a song still work for a song that needs one.)

### Moving songs made before the mixer

**Move reverbs and delays to the mixer** on the Songs tab does it for every song file at once.
It first copies the whole songs folder to a folder beside it called **Songs backup** with the
date and time. Then, for each song that names its own presets for the vocal or the acoustic:

- the vocal's reverb that is on becomes that song's **Vocal plate** line, with the same settings;
- the vocal's delay that is on (not a delay throw) becomes that song's **Vocal delay** line;
- the acoustic's reverb that is on becomes that song's **Instrument room** line;
- the copies in the effects chains are switched off by `set` lines in the song. Presets are not changed.

A send that was off is opened at 0 dB, where the sound is what it was in the chain; save the
act to keep it. Chains with an amp or the bass in them are left alone, so electric delays stay
in their chain. Songs that follow the Default sounds follow it here too. Pressing it twice
changes nothing the second time. **Put the songs back** copies the newest backup back. The
report lists what moved, song by song, on lines starting **Moved to the mixer**.

Which mixer effect is which is worked out from names: a channel with "vocal" in its name goes
to the reverb and the delay with "vocal" in their names, any other channel to the reverb
without. If no mixer effect has "vocal" in its name, the places the mixer starts with are used:
effect 1 for the vocal's reverb, 2 for the vocal's delay, 3 for the instruments' room (so on a
rig whose slots are plain FX 1 to FX 4, the places are what is used). A mixer
effect that is switched off is switched on (save the act to keep it on). A chain meets the
channel whose **Comes from** socket is the chain's socket, or failing that the channel with the
chain's name. The line under **What happened** and the report say how each chain met the mixer,
and why when nothing moved. With the mixer off the moved effects are not heard.

An effect set the same way in an effects chain and in the mixer sounds the same: send 0 dB,
return 0 dB, and the effect's own **Mix** does the same job in both places.

### How it starts

| Channel | Socket | Starts |
|---|---|---|
| Vocal | 6 | on |
| Acoustic | 7 | on |
| Stomp | 10 | on; compressor on |
| Electric | 8 | on |
| Bass | 9 | on |
| Duo vocal | 1 | off |
| Duo instrument | 2 | off |
| Vocal (IEM) | 6 | on: an in-ear channel for Monitor 1 (Tom), heard only when that monitor is set to in-ears |
| Duo vocal (IEM) | 1 | on: an in-ear channel for Monitor 2 (the duo partner), heard only when that monitor is set to in-ears and the duo vocal is on |
| Channel 8, Channel 9, Channel 10 | none | off (the spare channels, next section) |

### The spare channels (4 Dec 2026)

Tom's thought on the drive home: if the board's own kick pad works, the stomp no longer needs
an input of the interface, so an interface with eight inputs has eight sockets for leads, and
the mixer needs a channel for every one of them. The mixer had seven ordinary channels (and the
two in-ear ones). It now has three more. Tom's choice of names: carry on counting the ordinary
channels, so they are **Channel 8**, **Channel 9** and **Channel 10**. (Inside the app and in act
files they are channels 10, 11 and 12, because the two in-ear channels hold 8 and 9; a channel's
page shows that number small, as "Ch 10/12". The name is what the faders show, and can be changed.) That makes ten ordinary channels: enough for eight sockets, the kick, and the bass
(which is made from the electric guitar and needs no socket of its own on the finished board).

- They start **switched off, on no socket**. Switched off, a channel is not worked on at all, so
  they cost nothing and change nothing until one is wanted.
- To use one on the phone, tablet or board screen: on the Mixer screen's **Inputs** faders,
  tap **+ Ch** after the last fader. That opens the first spare channel's page. Under **Input**
  set **From** to the socket the lead is in, switch it **On**, and give it a name with **Name**.
  It then has a fader like any other. **From** is on every channel's page now, so any channel
  can be moved to another socket from the board's screen.
- On the laptop's Mixer tab they are ordinary strips: **Comes from** and **On** as on the others.
- They are saved with the **act**, like every channel. An act saved before they existed says
  nothing about them, so loading it switches them off again (an act is every channel).
- A spare channel that is off is left off the faders page, so a solo night's faders still fit
  one bank. With more than eight ordinary channels showing, the inputs take two banks.
- Channels 1 to 9 keep their numbers, so every act, song and recording made so far reads as it
  did. The in-ear channels are still 8 and 9.

**The kick needs no socket of the interface.** The kick joins socket 10 and the Stomp channel
listens there. On an interface that has no socket 10 (one with eight inputs), socket 10 is now
a socket **inside the rig**: the kick still goes through the Stomp channel and into loops, and
all eight real sockets are free. Before this the kick skipped the mixer on such an interface
and went straight to the returns. See `docs/kick-pad.md`, "Through the mixer and into loops".

Reverbs and delays: four plain slots, **FX 1** to **FX 4** (28 Dec 2026; "The effect slots"
above). To have something to start from they hold a plate, a digital delay that follows the
song's tempo, a room, and a tape echo (off); each can be any reverb or delay, and the EQ in
front of each is flat. Every send starts at off, so nothing has reverb until you raise a send.

Outputs on the CQ12T: **Main** on returns 5 and 6 (the USB stereo channel), **Monitor 1**
on return 3 and **Monitor 2** on return 4 (ST1 left and right). All mono to start with, the
monitors as wedges. **Fill 1** and **Fill 2** on no socket.

### Getting the monitors out of the CQ12T (29 Nov 2026)

The CQ12T cannot send a sound from the computer straight to one of its output sockets. Every
return arrives on one of the CQ's **input channels** (channels 9 and 10, ST1, or the USB
stereo channel), and from there the CQ's own faders and sends decide where it goes. So when
the app's meters move and the CQ's output meters do not, nothing is wrong in the app: the CQ
has not been told to send ST1 to its outputs yet. The return meters that light up on the
app's audio test are the CQ's own copies sent back over USB (its USB pairs 11/12 = ST IN and
15/16 = Main LR, the CQ12T's defaults), which proves the sound reached the CQ.

Set up once on the CQ, then store it as a Scene:

1. **CONFIG**, **INPUTS**, touch **ST IN**: set **Input Source** to **USB/SD**.
2. **CONFIG**, **OUTPUTS**, touch **Out 1/2**: turn **Stereo Link** on, **Input Send Levels**
   to **Pre Fader**, **Follow Main LR Pan** to **Off**. A linked pair takes ST1's left
   (return 3, Monitor 1) to Out 1 and its right (return 4, Monitor 2) to Out 2, kept apart.
3. Select the **ST IN** channel, open **SENDS**: send to **Out 1/2** at **0 dB**, **Pan** in
   the middle; **Main LR** at **Off**, so the monitor mixes never reach the PA.
4. Select the **USB** channel (the main mix): **Main LR** at **0 dB**, its send to Out 1/2 off.
5. Bring the **Out 1/2** fader to **0 dB**. Tom's in-ears or wedge go in **Out 1**, the duo
   partner's in **Out 2**.
6. With the app's mixer on, pull the CQ's own input channels that the app now mixes (6 to 10)
   down in Main LR and Out 1/2, or the PA and monitors get the dry sound as well.

Stereo in-ears (the **Two in-ears (stereo)** monitor set-up, returns 1 to 4) also need
channels 9 and 10 set to **USB/SD**, which takes the bass socket off channel 9.

## Presets

Four kinds, loaded independently, as in the design. They are small text files in
`Documents\GigRig\Mixer`, one folder per kind.

| Kind | Holds | Loading it leaves alone |
|---|---|---|
| **Act** | The mix, everything before the main fader. Every channel: what is plugged in where, which are on, names, levels, EQ, gate, compressors, every send, record points. The main output's compressor, bus compressor and tape. And the sound of the four reverbs and delays: which each one is, its settings, EQ and cuts (not its level) | the venue and the monitors |
| **Venue / PA** | What the room changes. The main output's EQ (and the notch filters of a venue saved with them), limiter, speaker delay and level, the level of each of the four reverbs and delays (nothing else of them), and the two fills (never their sockets) | the act (so every channel, the main output's compressors and tape, and the sound of each reverb and delay) and the monitors |
| **Monitors** | Both monitor outputs: where they go, mono or stereo, wedge or in-ears, processing | the act and the venue |
| **Output** | One output's processing, loadable into any output | everything else, and that output's level and sockets |

To save: type a name in the box and press **Save**. A star beside **Act**, **Venue / PA** or
**Monitors** means it has changed since it was loaded or saved; pressing **Save** with the
same name puts tonight's changes back into the preset in one step.

Changing songs never touches any of them. A song's own sends (above) sit on top of the act
and are not saved in it.

The app writes a few starters the first time (it never overwrites a file that is there):
acts **Solo** and **Duo (partner sings and plays)**, venues **Starting point (flat)** and
**Own PA (limiter catches peaks first)**, monitors **Two wedges (mono)** and **Two in-ears
(stereo)**, and the output preset **Flat**.

### What an act and a venue recall (Tom, 4 Dec 2026)

Tom's way of working: the mix is dialled in once, in a room that tells the truth, and then it
stays. From gig to gig only the room changes. So the two presets split the mixer in two, and
neither ever touches the other's half.

- **The act is the mix: everything before the main fader.** Every channel as it stands (which
  channels are on, their names, levels, EQ, compressors, and every send: to the monitors, the
  fills and the reverbs and delays), and the main output's **compressor, bus compressor and
  tape** (the SAT since 28 Dec 2026), and since 28 Dec 2026 its **inflator**. Those travel with the act because more players or fewer hit them harder or
  softer. A duo partner who needs more reverb than Tom has it in the act, as a send.
  **The sound of the four reverbs and delays is the act's too** (Tom, 6 Dec 2026: "I'll adjust
  the reverb sound as part of the mix"): which reverb or delay each one is, its settings, the
  EQ on what goes into it (its HPF and LPF were the cuts on its wet sound until 7 Dec 2026), whether it is on, and how much of it goes
  to each monitor.
- **The venue is the room.** The main output's **EQ** (the same curve that opens full screen
  for walking the room), **notches**, **limiter** (on or off, and where it is set), speaker
  delay and level, the two fills, and **the level of each reverb and delay** (its fader in the
  FX bank) and nothing else of them. That level is how much reverb this room gets in total:
  turn it down in a hall that rings and up outdoors, and the balance from channel to channel
  and the reverb's own sound stay the act's.
- Loading a venue changes no channel, no main compressor and nothing of a reverb or delay but
  its level. Loading an act changes no main EQ, notch, limiter or reverb level. Both are
  checked on every build.
- **The main level never jumps up** when a venue loads (Tom kept this rule, 6 Dec 2026): a
  venue saved louder leaves the level where it is and says by how much it differs.
- A star beside **Venue** appears when a reverb's or delay's level moves; a change to its sound
  puts the star beside **Act**.
- A star beside **Act** now also appears when a main compressor or the tape moves, and those
  no longer put a star beside **Venue**.

A venue file still holds the whole main chain, so a build from before this reads it as it
always did; this build passes over the compressors and tape in it. An act saved before this
has no main compressors in it and leaves them as they are until it is saved again.

**After the 6 Dec 2026 change, save each act once.** Until then the reverbs' and delays' sounds
were kept in the venue files, and an act saved before that day has none in it: loading one
leaves the reverbs and delays as they stand. So with the reverbs sounding as you want them,
press **Save** beside **Act**; from then on they come back with that act. Venue files still
hold the whole of each reverb and delay for older builds; this build reads only the level.

### The output sockets: Out 1 to Out 4 and two in-ear sockets (7 and 9 Dec 2026)

The finished rig has **six** output sockets (Tom's decision, 7 Dec 2026, with the move to the
Focusrite Scarlett 18i16): four balanced XLR sockets, **OUT 1**, **OUT 2**, **OUT 3** and
**OUT 4**, and two stereo in-ear sockets, **IEM 1** and **IEM 2**, which are the interface's own
two headphone outputs. Until 9 Dec 2026 the four were called Main L, Main R, Aux 1 and Aux 2,
and the first two belonged to the main mix alone.

**Any output on any of the four (Tom, 9 Dec 2026).** The main mix, each monitor and each fill
choose their own socket, and **the whole layout is saved with the venue**, so loading a venue
puts every lead's mix back where it was that night. Only the in-ears are fixed.

- **Where things start.** The main mix on **Out 1 + 2**, Monitor 1 (Tom's wedge) on **Out 3**,
  Monitor 2 (the duo partner's wedge) on **Out 4**, Fill 1 and Fill 2 on no socket. That is
  exactly how the rig behaved before, so nothing moves until you choose.
- **To choose.** Open the output (Mixer, **Outputs**, **Open**), press **Level**, and pick under
  **To**. On the laptop it is the **Output** box.
- **The main mix** (the page's way since 27 Dec 2026, Tom: pick one or two sockets, and Stereo
  only where it can be stereo):
  - **Out 1 + 2**: two speakers. It is **mono** (the same one signal on both) until you switch
    **Stereo** on beside To; Stereo is left on Out 1, right on Out 2. Mono is for two speakers
    that are not placed as a left and a right, so a stereo effect never sounds lopsided. Picking
    Out 1 + 2 again always starts it mono. (Mono on both is how the main mix has always started.)
  - **Out 1**, **Out 2**, **Out 3**, **Out 4**: one signal on that one socket, as loud as before,
    for a single front-of-house speaker; no Stereo switch. **The other socket is then free** for a
    fill or a wedge.
  - **None (directs only)**: festival direct outs, below.
  - **The recording mix is stereo whatever the main mix is.** With the main mix mono, on one
    socket or two, the reverbs' and delays' Width is still heard in full in the recording mix
    (`docs/recording.md`).
- **A monitor or a fill** chooses **None** or any socket the main mix is not on. On the rig each
  is one signal on one socket (Tom, 9 Dec 2026: a stereo fill is never useful to him). A socket
  the main mix is on is not offered: move the main mix or set it to one socket first.
- **One socket carries one mix.** An output put on a socket has it to itself: whatever was there
  goes to **None** by itself, so two mixes are never added together by accident. Putting the
  main mix back on **Out 1 + 2** takes both of those sockets the same way. Nothing ever takes
  the main mix off its socket but Tom's own choice of **None (directs only)** in its **To** list
  (18 Dec 2026, for festivals: "Festival direct outs" below). Since 17 Dec 2026 the same holds after a venue, an act or a monitors
  set-up is loaded: a monitor or fill that was never given a socket by hand takes its usual one only
  if nothing else is there (the main mix first, then an output you put on a socket, then a wedge's
  usual socket; `Mixer::settledRigSocket`, random check in part `hands`). The one that loses is on
  **None** until you give it a socket; nothing saved is changed.
- **A house system as well as your own speaker** (Tom's usual case): set the main mix **To**
  **Out 1 mono** for the front-of-house speaker, and put **Fill 1** on **Out 2** for the lead to
  the house system. A fill on **Feed: Main mix** carries the same mix as the front-of-house
  speaker and has **its own level, its own EQ and its own speaker delay** (its Line
  delay page), so the balance between the two is set here and not at the speaker, and the
  **FOH fader** turns both up and down together. A second
  house input: **Fill 2** on **Out 4**, and the duo shares the wedge on Out 3. Save the venue
  and it all comes back next time. Since 10 Dec 2026 the fill's EQ is the house system's own,
  from scratch: nothing of your own speaker's EQ is under it.

  | The night | Out 1 | Out 2 | Out 3 | Out 4 |
  |---|---|---|---|---|
  | Your own two speakers, two wedges | Main (L) | Main (R) | Monitor 1 | Monitor 2 |
  | One speaker and a house system | Main, mono | Fill 1 (house) | Monitor 1 | Monitor 2 |
  | One speaker, two house inputs, a shared wedge | Main, mono | Fill 1 (house) | Monitor 1 | Fill 2 (house) |
  | In-ears, two speakers, two delay speakers | Main (L) | Main (R) | Fill 1 | Fill 2 |

- **Saved with the venue, the monitors' sockets too.** A venue file has a section
  `[output sockets]` with a line for the main mix, each monitor and each fill (`main=1`,
  `monitor 1=3`, `fill 1=2`, `monitor 2=none`; `usual` means never chosen). Changing a socket
  marks the venue as changed, and **Last time** keeps it like any other venue change. A monitors
  set-up never moves a socket on the rig: it brings the monitors' level and processing only.
  **A venue saved before 9 Dec 2026 names no sockets and leaves them as they are**, so save each
  venue once at the gig to give it its layout.
- **The two in-ear sockets are always live.** **In-ears 1** leaves on IEM 1 and **In-ears 2**
  on IEM 2, each in stereo, all the time. There is nothing to switch on, and no socket to
  choose. If a wedge fails mid-gig, plug headphones into the in-ear socket and carry on.
- **What is in the in-ears.** In-ears 1 is the in-ear side of Monitor 1, and In-ears 2 of
  Monitor 2. Each gets **the same sends as its monitor** (the monitor send faders on every
  channel's Sends page, and each reverb's and delay's monitor send), with one difference: the
  singer's **in-ear channel** (channel 8 for Tom, channel 9 for the duo partner; "In-ear
  channels" above) is heard in the in-ears, in place of the ordinary vocal send, and it is
  never heard in the wedge. So the wedge and the in-ears run side by side from one set of send
  faders, and the in-ear channels are simply always there.
- **Its own page.** Open **In-ears 1** on the Outputs tab: it has its own compressor, EQ,
  limiter, level and mute, apart from the wedge's (a wedge's EQ is cut for feedback, which
  in-ears do not want), and the switches for its in-ear channels. These are saved with the
  **monitors** set-up, along with the two monitors.
- **Type: IEM on a monitor is not shown on the rig's own sockets.** That switch was how a
  monitor became the in-ears on the CQ. A monitor set-up saved on the CQ, in-ears or not,
  still loads: on the rig each monitor comes out as a mono wedge on its socket.
- **Loudness in the ears** is also set by the headphone knob of the interface itself, which is
  inside the enclosure: it is set once, and the In-ears fader does the rest. (Not tried on the
  interface yet.)
- The sockets the app uses on the interface: outputs 1 to 4 are Out 1 to Out 4,
  5 and 6 the first headphone output, 7 and 8 the second. This assumes the interface's own
  routing is set to send each of the computer's eight playback channels straight to those
  outputs (`docs/linux-setup.md`, "Focusrite Scarlett 18i16"). **Not proven on the interface
  until Tom has one.**
- **On the CQ12T nothing changes.** It is the test interface, its first two returns are two of
  its own mono channels, and the test wiring sends the main mix to its USB pair. There the
  boxes keep the CQ's names (Return 1 to 8), the main mix stays where it was set, a monitor
  still has **Type: IEM**, and In-ears 1 and 2 sit on no socket and do nothing. To try the
  always-on in-ears on the CQ, open In-ears 1, **Level**, and choose a pair of returns under
  **To**: from then on Monitor 1 is the wedge and In-ears 1 is its in-ear side, as on the rig. What is
  chosen for the rig's four sockets is kept apart from the CQ's returns, so plugging the CQ back in finds
  everything as it was, and a venue's socket layout does nothing there. On the CQ the main mix's Level page
  has a plain **Mono** switch.
- A side effect worth knowing: on the laptop's own sound card (no CQ plugged in) the main mix
  now comes out of the laptop's speakers or headphones.
- The report's output lines add the socket names on the rig's own sockets, for example
  `Main output: return 1 and 2 (Out 1 and Out 2)` or `Main output: return 1 (Out 1), mono`.

Not tried on a real eight-output interface until one is bought.

**The Venue page** (the board's screen and the tablet: Mixer, **Presets**, **Venues**):

1. At soundcheck, press the venue's **Load**. It fades in over a second and never jumps louder.
2. A venue you have not played before: press **New venue**, type its name, press **Save**. It
   is saved as the room is set at that moment, so load the nearest thing first (your own PA,
   or the flat starting point) and tune from there.
3. **Room EQ** jumps straight to the main EQ, full screen. **Limiter** jumps to the main limiter.
4. At the end of the night press **Save** to put tonight's changes back into the venue.

**Last time.** If the night ends and Save was never pressed, nothing is lost. While the venue
in use has changes that are not saved, the rig keeps a copy of how it stands beside the saved
one (a moment after each change, and when another venue is loaded over it). On the return
visit that venue shows two buttons: **Last time** (as the night ended, with the day) and
**Saved** (as it was last saved). Loading **Last time** leaves the star on, because it is
still not saved; **Save** makes it the saved one and the copy goes. The venue knob's push
loads the saved one. The copies are files in `Documents\GigRig\Mixer\Venues\Last time`.

### Deleting a saved act, venue or monitor set-up (8 Dec 2026)

On the tablet or phone: **Mixer**, **Presets**. Pick an act or a monitor set-up and tap
**Delete**, or tap **Venues** and then **Delete** on a venue's line. The rig asks "Are you
sure?" first.

- Nothing is destroyed. The file is moved into a folder called `Deleted` beside it (for a venue,
  `Documents/GigRig/Mixer/Venues/Deleted`) with the day and time added to its name. A venue's
  last-time copy goes with it. To get one back, move the file out of `Deleted` and take the
  day and time off its name.
- Nothing you hear changes, and what is loaded stays loaded. If you delete the one in use, its
  name gets a star, and **Save** writes it again.
- A starter set-up you delete (Solo, Starting point (flat) and so on) stays deleted: the rig
  does not write it again while its copy is in `Deleted`.

For Claude: `Mixer::removePreset`, order `mix.forget`. The folder name `Deleted` and the
"(deleted <day> <time>)" ending are on Tom's disk: never rename them.

### Your own fader banks (5 Dec 2026)

Tom's ask, from how he uses the custom layers on the CQ12T: one page with only the faders he
reaches for in a gig (his instruments, the main, tonight's monitor, Bluetooth), so nothing is a
menu away. A solo night and a duo night want different pages, so there can be several.

- **What a bank is.** A name and up to eight faders, in the order you choose. Any channel, any
  of the four reverbs and delays (its return), any output (Main, a monitor, a fill), the
  Bluetooth fader and, since 18 Dec 2026 (Tom's yes), the **FOH** fader (first under Outputs) can go in one. There is
  room for four banks. The file word for the FOH fader is `foh`; an older build leaves it out of the bank.
- **Sends on faders** (Tom, 21 Dec 2026): a bank has the same row of send choices as Inputs (Main, each monitor,
  each fill, each effect), with **Edit bank** at its end. On a monitor's or fill's choice the bank's channels and
  returns show their sends there (with the red PRE mark under a Pre send); its outputs, the FOH fader and Bluetooth stay
  their own levels and keep the main colour, as the masters do on the CQ.
- **A bank changes no sound.** It only says which faders the page draws together. The same
  fader in a bank and in Inputs, FX or Outputs is one fader: move it in either place.
- **Making one.** On the phone or tablet page (or the board's screen): Mixer, **Banks** (on a phone on its side, under **More**),
  **New bank**. Type a name, then tap the faders in the order you want them from left to right
  (each shows its place as a number; tap again to take it out), then **Done**. **Edit** and
  **Remove** are on the same page, and **Edit bank** is above the faders of a bank.
- **Custom and Standard.** As on the CQ, one button at the right end of the row of tabs, **Custom**,
  swaps the tabs between your own banks (lit) and the standard three, Inputs, FX and Outputs. With
  banks made, the screen opens on Custom. A new act has no banks, so it shows Standard: set the act
  up there, where every channel is in its numbered place, then make your banks. Tapping **Custom**
  with no bank made goes straight to making one.
- **On an upright phone** a bank of more than five faders takes two tabs ("Solo 1", "Solo 2"), so
  every fader stays wide enough for a thumb and nothing has to be dragged sideways near a mute.
  The standard tabs do the same: the inputs are **In 1-5** and the rest, and since 11 Dec 2026 the outputs are
  **Out 1-5** (the FOH fader first) and **Out 6-8** (Tom: eight output faders across a phone were too crammed to use).
- **In one of your banks every fader is its own level** in the main mix: a channel's fader, a
  reverb's return, an output's level. The row that chooses what the faders send to belongs to
  the Inputs and FX tabs, so sends to a monitor are still set there.
- **Saved with the act.** Banks are part of the act ("Solo" and "Duo" each carry their own), so
  after making or changing one, save the act (**Banks** has a **Save act** button, which saves
  the whole act as it is). The app also remembers them over a restart without saving. **An act
  saved before 5 Dec 2026 has no banks**: loading it shows the three usual tabs only. A venue or
  a monitor set never touches them.
- **In the file.** At the end of an act file:

  ```
  [fader bank 1]
  name=Solo
  faders=channel 2, channel 1, monitor 1, main, bluetooth
  ```

  The words are `channel 1` to `channel 12`, `fx 1` to `fx 4`, `main`, `monitor 1`, `monitor 2`,
  `fill 1`, `fill 2` and `bluetooth`. (These words are saved on Tom's disk: never renamed.)
- **One fader for the main and the fills together is the FOH fader** ("The FOH fader" below,
  10 Dec 2026), the first strip of the Outputs bank and ENC 1 on the board. It cannot be put in
  a bank of your own yet. A group fader for other things is not built.
- The report's MIXER part has a **Fader banks** line naming each bank and its faders.

### The FOH fader (10 Dec 2026)

Tom's ask, the way the CQ does it: one fader with no processing over everything that goes to
the audience, so the house system, the delay speakers and his own speaker each keep their own
level, EQ and delay, and one hand still turns the whole room up, down or off.

- **What it is over.** The main mix, Fill 1 and Fill 2, whether a fill follows the main mix or
  is on its own sends. Never a monitor and never the in-ears.
- **The sums are a DCA's.** It moves each of those outputs' own level by the same amount, after
  their limiters. FOH at +5 with Main at -5 and a fill at 0 sounds exactly like Main at 0 and
  the fill at +5. The balance between them stays where you set it.
- **The break music and Bluetooth go through the main output's EQ, limiter and line delay** (Tom, 10 Dec 2026, the same
  evening: the room's correction belongs on the music too), never its compressors or tape. `docs/break-music.md`.
- **The break music and Bluetooth are under the fader too** (Tom: the balance between his
  playing and the break music is set once at home, so it must hold when the room is turned up).
- **Mute** (the button under the strip, a push of ENC 1) is the fader at nothing: **everything
  to the audience goes silent**, on the main mix and on both fills, **the break music and
  Bluetooth too** (Tom's pick, 10 Dec 2026: one quick knob that mutes the whole room). The
  monitors and in-ears stay live, so in a set break you can hear yourself in the wedge or
  in-ears, and no forgotten delay speaker plays what you are doing. While it is on, **playing
  does not fade the break music**, so the music is back as it was when you unmute. A red
  **FOH MUTED** chip shows on every screen (a tap on it unmutes).
- **Mute inputs is the other end.** Mute inputs silences what comes in (so the monitors go
  quiet too) and leaves the break music playing to the room; the FOH mute silences what goes
  out to the room and leaves the monitors alone.
- **Where it is.** Mixer, **Outputs**: the first strip, **FOH**. It has no page (nothing to set
  but the level). On the board **ENC 1** turns it 1 dB a click and a push mutes it; the Main
  strip's own fader is then only on the screen.
- **What is saved.** The level is saved with the **venue** (file section `[foh]`, key `level`:
  on Tom's disk, never rename). Loading a venue brings it down but never up, and says so, the
  main level's rule. A venue saved before 10 Dec 2026 holds none and leaves the fader where it
  is. **The mute is never saved: the rig always starts with it off.**
- **The recording.** The Main mix file is written before the FOH fader and its mute, so a
  recording holds the mix at the Main fader's level whatever the room was doing.
- **The report** has a line **FOH fader** with the level and whether it is muted.
- **Not tried at a gig until Tom says so.**

### Festival direct outs (18 Dec 2026)

Tom's ask: at a festival the sound crew wants each source on its own line, mixed their way. His
five: vocal, acoustic, electric, bass and stomp. The rig has four XLR outputs and two headphone
sockets. **With direct outs there is no main mix to send** (Tom, the same day: "I would never
ever need a main output if I was doing direct outs"), so the usual layout is the **main mix on
no socket**, **four directs on Out 1 to Out 4** and **the fifth on the left side of the IEM 2
jack** through a split lead (one stereo jack to two plugs: left = IEM 2 L, right = IEM 2 R).
**The headphone jack is stereo and the rig uses it as two separate mono lines**, one on the
plug's tip (left) and one on its ring (right). So the lead into the jack must have a **stereo
(TRS) plug**, splitting to two mono plugs or XLRs. **Never put a plain mono (TS) guitar lead
in that jack:** its sleeve shorts the ring, which is the right-hand direct, to ground. For one
direct only, still use the split lead and plug in just its left side.

- **What a direct out carries.** That one channel alone: its source **after its effects and
  Trim, with its loops**, and none of the mixer: no fader, no mute, no gate, EQ or compressors
  on the channel, no reverbs or delays of the mixer (Tom: "effects and loops, no mixer"). It is
  the old sound-crew tap, so the tuner still silences a guitar there while he tunes, and Mute
  inputs silences it too. **Loops are recorded after the channel's own processing** (27 Nov
  2026), so a loop keeps whatever gate, EQ or compressor the channel had when it was recorded:
  switch those off in a festival act if the crew should get them dry (Tom, 18 Dec 2026: fine,
  "leaving the mixer turned on but turning off the processing").
- **Its level** is the channel's **Gain** and **Trim** and nothing else (Tom: as close to the raw
  instrument as he can get, plus his effects). There is no separate level for a direct out.
- **Where it is set.** A channel's **Input** page, **Direct**: Off, or one of Out 1 to Out 4,
  IEM 1 L, IEM 1 R, IEM 2 L, IEM 2 R. Each choice says what is on that socket now. One socket
  per channel, one channel per socket. Not offered on an IEM channel (it copies a voice: give
  the voice's own channel the direct).
- **The main mix on no socket.** Main mix, **Level** page, **To**: **None (directs only)**
  (order `mix.out` with `socket` -1, `Mixer::setMainNoSocket`; venue line `main=none` in
  `[output sockets]`). Out 1 and Out 2 are then free for directs. The mix still runs inside the
  rig (a wedge that follows it, the recordings), it just reaches no socket, **and neither does
  the break music or Bluetooth**. The rig's warnings say so for as long as it lasts, because an
  ordinary gig on this venue would be silent out front: load your usual venue, or choose a
  socket in **To**, to put it back. Nothing but that choice ever takes the main mix off its
  socket. A build older than this one reads `main=none` as Out 1 + 2.
- **One socket, one signal.** While the main mix is on a socket it keeps it: a direct there is
  refused. A wedge or fill on the socket goes to
  none. Put a wedge or fill back on that socket later and the direct comes off (the latest
  choice wins).
- **The headphone sockets.** A direct on either side of an in-ear jack takes that **In-ears**
  output off the jack (its page says "Off: Direct") until the direct is taken off again; its
  monitor is then a wedge as before. **The level on a headphone socket is the Scarlett's own
  knob for it**, which is inside the box: set the IEM 2 knob once with the crew (start about
  three quarters up and let them trim) and leave it. The headphone sockets are unbalanced: a
  short lead into the stage box or a DI is fine; a long run may hum.
- **What is saved.** The **venue** (file section `[direct outs]`, keys `out 1` to `out 4`,
  `iem 1 l`, `iem 1 r`, `iem 2 l`, `iem 2 r`, each a channel number or `none`: on Tom's disk,
  never rename). Make a "Festival" venue once. **A venue saved without the section (every venue
  saved before 18 Dec 2026) has no direct outs**, so loading an ordinary venue takes them all
  off and puts In-ears 2 back. The rig's own memory keeps them through a restart.
- **Only on the rig's own sockets.** On the test interface (the CQ) they are kept but do
  nothing, and the old per-channel **Direct out** on the laptop's Mixer tab (a CQ return, act
  key `direct=`) is obeyed there as before. **On the rig's sockets that old one is never heard**:
  it named a CQ return, which here would add a channel on top of a wedge or the in-ears.
- **The report** has a line **Direct outs** (each socket and its channel, or none), each
  channel's line says DIRECT OUT on its socket, and a warning names a direct that sends nothing
  (its channel off, or the main mix on its socket).
- **Checks** (part `mixer`): none to start and nothing changes; on the test interface no sample
  changes; the channel arrives alone at full level and its fader, mute and EQ change nothing on
  it, to the sample; In-ears 2 leaves its jack and comes back; kept with the venue and the
  memory; the main mix on no socket frees its socket, is kept, warned about and put back by a choice. Remote checks for `mix.direct`. **Not tried on the Scarlett until Tom says so.**

### Mute inputs: for a set break (5 Dec 2026)

Tom's ask: one control that silences the microphones, the instruments and the stomp while the
break music plays, in place of muting every channel by hand.

- **What it does.** Every channel's live sound fades out where it enters the channel (in a
  fiftieth of a second, no click). So it is gone from the main mix, both monitors, the fills, the
  reverbs and delays, and nothing new can be looped. It is not a master mute.
- **What it leaves alone.** The break music and the Bluetooth fader play on exactly as loud. A
  loop that is already playing carries on (stop it with your foot as usual), and a reverb or
  delay tail rings out.
- **Your own mutes are not touched.** A channel you had muted is still muted afterwards, and one
  you had not is back exactly as it was.
- **Where it is.** **Mute in** on the Mixer screen, in the row above the faders (on a phone on its side, under **More**): it turns red
  while the inputs are muted. On the board, **hold ENC 2 (MON 1) for one second**; hold it again
  to bring the inputs back. The carry lock locks it like every other control.
- **You cannot miss that it is on.** A red **INPUTS MUTED** chip sits in the top bar of every
  screen. Tapping the chip brings the inputs back.
- **It always starts off.** It is never saved with an act or remembered over a restart, so the
  rig cannot start a gig with silent inputs. It needs the mixer on.
- The report's MIXER part has a **Mute inputs** line.

### When the mixer silences itself (the feedback guard)

If the main mix is far over full level (four times) for a quarter of a second without a break, that is a howl round a loop
and not music, so the mixer goes silent rather than send it to the speakers. It stays silent until **Reset**.

Since 8 December 2026 every screen shows it: a red chip **MIXER SILENCED · RESET** in the top bar. Find the loop first, then
tap the chip (order `mix.guardReset`; the laptop's Mixer tab has its Reset button as before). If the loop is still there the
mixer goes silent again a quarter of a second later, which is the guard doing its job.

**The loop the CQ can make.** The CQ's channel 9 plays return 1 when its source is set to USB, and it also sends whatever it
plays back to the computer as socket 9. So an output on return 1 while a channel listens to socket 9 goes round and round
(the same for return 2 and socket 10, and so on up). The Mixer page's warnings now say so as soon as an output is put on such
a return, in words that name the output, the return, the channel and the socket. It is only a warning: with the CQ channel
left on its own socket nothing loops. The finished rig's interface has no such path, and there the warning never shows.

### Channel names (4 Dec 2026)

Every channel can be renamed, on its own page under **Input** (Mixer, **Open** on a fader):

- **Name** is the act's name for the channel and is saved with the act. Name the duo partner's
  channels after the partner ("Partner vocal"), and the faders show at a glance whose act is
  loaded.
- A name for one song only was taken off the page on 11 December 2026 (Tom: on band gigs he uses
  his big desk and the rig's direct outputs, so he never needs it). **Name** now sits beside
  **From** at the top of the page. A song file that still has a `channel name = 6 / Keys` line
  (see `docs/songs.md`) is obeyed as before, and while such a song is loaded the page shows
  **Song name off**, which takes the line out.

A recording's files are named after the channels, so they follow a new name. The tuner does
not: it knows a guitar channel by the channel itself, whatever the act calls it (see
`docs/tuner.md`, **Guitar channels**). A song's `send` lines still find a
channel under its starting name ("Vocal") whatever the act calls it.

### A channel's colour (23 Dec 2026)

Tom's ask: Nikayla likes green, so her channel strips can be green. On a channel's own page,
under **Input**, the **Colour** button beside **Name** opens a sheet of swatches: **Auto** and
thirteen colours, the ones the app already uses for its sounds and screens (red, orange, amber,
yellow, lime, green, teal, blue, sky, purple, pink, coral, grey), so the look stays of a piece.

- **Auto** is how every channel starts: the colour of its sound, as before (blue for the
  electric, yellow for the acoustic, red for a vocal, a duo channel green).
- A colour picked here is the channel's on every screen: its fader strip, its own page, the
  Record screen's faders and lists.
- It is **saved with the act** (one line `colour=green` in the channel's part, written only
  once a colour is picked; the words are on Tom's disk: never rename them). An act saved before
  it, or an act with a word a build does not know, shows Auto.
- **It changes nothing that is heard** (a check plays the rig with every channel coloured and
  with none and compares every sample). The report says "strip colour green" on that channel's line.
- Not on an in-ear channel (always teal) or on the right side of a stereo channel.

For developers: `channelColourWords` in `src/Mixer.h` and `GR.stripColours` in
`remote/screens.js` are one list (a check holds them in step): only add at the end.

The whole mixer is also remembered as it was left (`mixer.txt` beside the app's other
settings), so after closing the app or a power cut it comes back as it was.

## The level knobs (ENC 1 to 3)

Built 6 Dec 2026 (Tom's go-ahead; not tried on real knobs until the test board is wired). On the board, **ENC 1 (FOH)**
turns the FOH fader (since 10 Dec 2026, Tom: the fader and the mute over the main mix and both fills; until then it was MAIN
and turned the main output's own level, which is now only on the screen), **ENC 2 (MON 1)** monitor 1's level and
**ENC 3 (MON 2)** monitor 2's: one click is 1 dB, the
same level the Outs faders show. A **push mutes** (ENC 1: the FOH mute, "The FOH fader" above) and a second push brings it back; a turn never unmutes. A
knob stops at +10 dB and reads off below -60 dB. The board's screen shows the new level in words for a moment. The mixer
must be on. As with the faders, the FOH fader counts as a change to the venue and a monitor level to the monitors set-up.

**The MON knobs on the in-ears** (11 Dec 2026, Tom's ask: wired in-ears straight off the interface's two headphone sockets
have no belt pack with a knob on it). Press **Mon 1** (or Mon 2), Level page: while that monitor's in-ears output is on a
socket (always, on the rig's own sockets), a **Knob** choice sits under the fader: **Wedge** (how every set-up starts, and all
one saved before this day holds) or **IEM**. On IEM, ENC 2 (or ENC 3) turns and mutes **In-ears 1** (or In-ears 2) in place
of the wedge, and the board's screen and the report say "IEM 1" or "IEM 2". If the in-ears are on no socket, the knob turns
the wedge whatever the choice says. The choice only says which output the knob works: it changes nothing that is heard. It is
saved with the monitors set-up (key `knob=`, words `wedge` and `ears`: on Tom's disk, never rename), so a "Two in-ears" set-up
can keep it on IEM and a "Two wedges" set-up on Wedge. The starter set-up "Two in-ears (stereo)" has it on IEM. On the CQ a
monitor of Type IEM is the in-ears itself, so its knob already turns them. Code: `MixOutputSetup::knobEars`,
`Mixer::knobOutput`, `BoardKnobs::level` and `mute`; order `mix.out` key `knob`, state `knobEars` and `knobTo`.

## The venue knob (ENC 5)

Four buttons stand in for the board's fifth knob until the board exists: **Turn left**,
**Turn right**, **Push** and **Hold**. The line beside them is what the board's main screen would show.

**Hold** hands the knob to the break music (turn = its level, push = fade it up or down) and a
second hold hands it back; it also comes back by itself when playing fades the music down. The
knob always rests on the venue list, and everything below is unchanged. See `docs/break-music.md`.

- **Turning only browses.** It shows a venue's name; nothing about the sound changes. After
  5 seconds without a push it gives up.
- **Push loads** the venue shown. The new main chain fades in beside the old one over about
  a second: no click, no step.
- **Never louder in a jump.** If the venue was saved quieter, the main fades down to it. If it
  was saved louder, the level stays where it is and the screen says by how much it differs.
- **Unsaved changes:** if tonight's changes to the venue in use are not saved, the first push
  only warns; a second push loads over them. Those changes are not lost either way: they are kept as that venue's **last time** (see "What an act and a venue recall").

The **Load** button beside **Venue / PA** loads the same safe way.

## Recording

Recording has its own tab and its own guide since 28 Nov 2026: [recording.md](recording.md).
The **Record** button on the Mixer tab is the same button. In short: each channel chooses where
it is recorded (nothing, the plain socket, after its effects, after the looper, or after the
looper with its EQ and compressors), and there is a stereo file of the main mix and one of the
**recording mix**, a second balance with its own levels, pans and EQ that only goes to a file.

## Safety

- Off by default, and off means untouched (see the top).
- **Feedback guard.** If the main mix sits far over full level for a quarter of a second,
  which is a howl (an output coming back into an input) and not music, the mixer silences itself and says so. **Reset**
  brings it back once the cause is found.
- The **limiter** on every output is on from the start, at -1 dB.
- Warnings appear in amber under the venue knob: a channel with no socket, two channels that
  put the same socket in the main mix twice, outputs that share a return, an effects chain the
  mixer cannot hear, a loop with no channel.

## The volume pedal, and the acoustic and electric blend

The volume pedal is an effect (**Volume pedal** in the Effects tab's list, id `volume`), so
it can sit anywhere in a chain: between the drives and the amp, as on Tom's board, it cleans
the amp up as it turns down. Its settings are **Pedal position** (heel 0, toe 100), **Quietest level**
(how quiet it gets backed right off; all the way down is silence. It is a limit, not the pedal: sliding it does nothing while Pedal position is at 100) and **Reversed**.

The blend: put a Volume pedal in the electric chain as it is, and one in the acoustic chain
with **Reversed** on. Both follow the one pedal, so toe down is all electric, heel down is
all acoustic, and between is a blend. Set **Travel** to **Blend (even loudness)** on both and
the two follow matching curves, so the overall loudness stays about the same all the way
through the travel (in the middle each is 3 dB down). Until a real pedal is wired in, moving
the **Pedal position** slider of either one moves both (`EffectsRack::moveExpressionPedal`, which is
where a real expression pedal will arrive).

### A real expression pedal (27 Nov 2026)

An expression pedal that arrives as MIDI now works the blend, and the wah or whammy under the
toe switch, exactly as the **Pedal position** sliders do. On the **Pedal** tab: plug
the pedal in (into the RC-600's expression socket, or any MIDI device), click **Learn pedal**,
rock the pedal fully heel to toe twice, and click **Done**. The line beside the button says
which controller it found and where the heel and toe are. Since 18 Dec 2026 the same is on the phone and board screen's
Tools screen (**Exp pedal**), and a click of the pedal's own toe switch during Learn teaches the app that switch too: it then
presses the switch that has the toe switch job in the song (`docs/remote.md`, "The expression pedal on the Tools screen").
**Swap heel and toe** turns it
round; **Forget pedal** forgets it. Foot switches are never taken for a pedal (a pedal sends
many different values, a switch two). What it learned is kept in `expression-pedal.txt` in the
app's settings folder. Code: `src/ExpressionPedal.*`, checks in `src/ExpressionSelfTest.cpp`.

### The toe switch

On the Effects tab, give a switch the action **toe switch** (Tom's choice for now: **CTL4**)
on the electric chain. One press does what the pedal's toe switch will do: the electric goes
to full, every other chain's volume pedal goes silent (the acoustic is muted), and the first
**wah** or **whammy** in the electric chain switches on and follows the pedal. Press again:
the wah or whammy goes off and the pedal is the blend again, from where it sits. In a song
file the words are `switch CTL4 = chain 2 / toe switch`.

## Not built yet

- Virtual soundcheck and the Recordings tab (copy to USB, delete).
- More than two monitor mixes (Tom: two is enough), stereo channels whose compressors are
  tied together, a stereo main mix by default (mono for now).
- Looping a duo partner (Tom wants the option later): today a loop returns to the channel of
  the socket it was recorded from, so it already works for any socket a track records.
- Remote preamp gain: the knob and its rules are built ("Gain", above), the piece that talks to the
  interface is not: that needs the real interface.
- The tablet's simple everyday view. This tab is the workstation view.

## For developers

| File | What |
|---|---|
| `src/Mixer.h/.cpp` | The mixer core, presets, the venue knob's rules, the report. No screen. |
| `src/MixRecorder.h/.cpp` | Writes the WAV files off the audio thread. |
| `src/EqCurveView.h/.cpp` | The EQ curve on the Mixer tab: draws the curve and its points, reports each change; no sound in it. |
| `src/effects/mixer/EqCurveMath.h` | The curve's sums, used by the Mixer tab and by the check that holds the real EQ to them. |
| `src/Spectrum.h/.cpp` | The live picture behind the EQ curve: the ring the audio thread copies into (`SpectrumTap`) and the sums that turn it into levels at 241 points, each a twelfth of an octave wide (`spectrumBands`, and `spectrumPictures` for the slow and the quick picture together). Plain C++. |
| `src/effects/mixer/MixerBlocks.*` | The mixer's own blocks: `mixeq`, `mixcomp`, `notches`, `limiter`, `linedelay`, `wetfilter`. They follow the Effect interface, so the standard effect checks run on them, but they are listed apart (`mixerEffectTypes()`) so the Effects tab does not offer them. |
| `src/effects/volume/` | The volume pedal effect. |
| `src/effects/la2a/`, `warmth/`, `tape/`, `buscomp/` | The studio-style blocks (ordinary effects, group "Studio"). |
| `src/MixerPanel.*` | The Mixer tab. |
| `src/MixerSelfTest.cpp`, `src/effects/mixer/MixerBlockChecks.cpp` | The checks. |

- `AudioEngine::processBlock` asks `Mixer::startBlock`. When the mixer is mixing,
  `Mixer::stripChannels` runs every channel's own processing first and hands the looper each
  socket as its channel sounds after that processing. The looper then
  adds each lane to the bus of the socket it was recorded from (`Looper::setLaneBuses`)
  instead of to a return, and `Mixer::process` and `Mixer::addOutputs` replace the rack's own
  outputs. Play-through from the first tab stays quiet while the mixer is on.
- A reverb or delay on a send gives only its wet sound: every one of those effects passes the
  dry sound at exactly unity, so the mixer subtracts what it sent in. The self-test checks
  this for each effect a mixer effect may hold (`mixerFxChoices()`, which since 28 Dec 2026 is every
  effect whose registry line ends with "Reverb" or "Delay", so a new one is checked by itself).
- A channel's and an output's blocks are fixed (`defaultStripModel`, `defaultOutputModel`).
  A preset file can only change their settings, never what a channel is made of (`conform`),
  so older or hand-edited files stay safe. To add a block, add it to the model; older files
  then get it at its starting point.
- **The words in preset files are on Tom's disk: never rename them, only add.** That is the
  section names (`[channel 1]`, `[fx 1 effect]`, `[output main processing]` and so on), the
  keys (`name`, `on`, `socket`, `trim`, `fader`, `mute`, `pan`, `monitor1`, `fx1`, `record`,
  `direct`, `link`, `order` (3 Dec 2026), `lowcut`, `highcut`, `return`, `level`, `mono`, `prefader`, `tap`, `pair`,
  and since 29 Nov 2026 `fill1`, `fill2`, `iem`, `iemset` (30 Nov), `inears`, `source` with its words `main` and
  `sends`, and the sections `[output fill 1]` and `[output fill 2]`),
  the record words (`none`, `raw`, `effects`, `looper`), the tap words (`pre`, `eq`, `all`),
  the `[song sends]` section of `mixer.txt`, and the block and setting ids.
- A channel's blocks run as two chains (`Chan::strip`, the blocks up to and including the EQ, and
  `Chan::strip2`, the rest; in the standard order the tone blocks, then the compressors) so a monitor
  can tap between them. The block order in the files is one list all the same, always in the
  standard order (`MixChannelSetup::strip`, indexed by `stripGate` ... `stripOpto`); the order the
  sound meets them is `MixChannelSetup::order` (`StripOrder`, places in that list, key `order` with
  block ids, written only when not `standardStripOrder`). Rearrange (3 Dec 2026): each channel has
  two pairs of chains (`Chan::strip[2]`, `strip2[2]`). `pushChannel` builds a new order on the pair
  not playing and sets `Chan::pair`; `stripChannels` resets that pair, runs it beside the playing one
  for `Mixer::reorderWarmSeconds`, fades across over `reorderFadeSeconds` (the sound after the EQ,
  `mid`, too) and tells `Chan::livePair`. Settings alone go to the pair set up, gently, as before.
  Never rearranged, only pair 0 runs, sample for sample as before. `Chan::place` finds each block for
  its meter (`channelCompDb`). Checks: "rearrange" in `src/MixerSelfTest.cpp`.
- A song's sends are `Mixer::setSongSends` (from `resolveSends` in `src/SongBook.cpp`): an
  overlay read through `Mixer::sendDb`, never written into the act.
- In-ear channels: `MixChannelSetup::iem`; `Mixer::inEarLive` and `Mixer::sendTakenByInEars`
  are worked out on the message thread and handed to the audio thread as `Chan::iemTo` and
  `Chan::monTaken` (`pushInEars`). A file with no `iem` line is an ordinary channel, so files
  from before mean what they did, with one mend (`mendOldInEarChannels`, 30 Nov 2026): a channel
  section with no `iemset` line whose channel 8 or 9 still has its starting name and `iem=0` was
  saved before the in-ear channels existed (build 180) or re-saved that way (184 to 192). It gets
  its in-ear set-up back (on, fader 0 dB, no other sends), and a channel 1 to 7 in the same file
  made the in-ear channel for that monitor goes back to ordinary. Every file written since has
  `iemset=1`, so the mend is never made twice. Fills: outputs `firstFillOutput` and after (`isFillOutput`);
  a following fill is worked on last in `Mixer::process`, from `outs[0].buf`.
- A monitor or fill that is muted (once faded out) or on no return is not worked on (`Out::idle`,
  30 Nov 2026): it sends exact silence and costs nothing, and its blocks are reset when it comes
  back so a speaker delay never replays what it held. The main output is always worked on.
- Screenshots in the cloud: `GIGRIG_TAB=7` opens on the Mixer tab; `GIGRIG_MIXER_STRIP=16.3`
  opens the page of strip 16 counted from 0 (the main output, after twelve channels and four effects) with its
  fourth block shown, and `GIGRIG_MIXER_BANK=2` shows the Outputs faders. In the self-test,
  `GIGRIG_MIXER_SHOT=<file.png>` keeps a picture of channel 1's page and `GIGRIG_MIXER_SHOT_FADERS=<file.png>`
  one of the faders page.
