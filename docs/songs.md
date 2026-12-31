# Songs: how a song calls up its sounds

Built 25 Nov 2026 (the song-linking batch). This is the guide for Tom and for a future Claude.
The code is `src/SongBook.h/.cpp` (the logic, no screen), `src/SongsPanel.*` (the Songs tab) and
`src/SongSelfTest.cpp` (its checks).

## The idea in one minute

- A **preset** is a saved set of effects for one chain. Presets live in
  `Documents/GigRig/Effect presets`, one small text file each. They are made on the Effects tab
  with **Save as**.
- A **song** is an entry in the Song box. It has a looper layout (how the RC-600 memory was set
  up) and, new in this batch, a small text file in `Documents/GigRig/Songs` that says which
  presets each chain uses.
- A song **names** its presets. It does not copy them. Change a preset once and every song that
  names it changes with it.
- A song can also carry a few changes of its own on top ("the same clean sound, but more reverb").
- **Default sounds** (`Default sounds.txt` in the same folder) is what every song without lines of
  its own uses. This is Tom's "one default drive and boost for the generic banks".
- A song is an entry that many Songbook Pro songs can share. It loads when Songbook Pro sends its
  program number, or from the Song box.

## What happens when a song loads

1. The looper takes the song's layout and every loop is cleared, as on the RC-600.
2. For each of the four chains: if the song's file has lines for that chain, those are used. If
   not, the Default sounds' lines for that chain are used. If neither says anything, the chain is
   left exactly as it is.
3. The switches and the amp list work the same way: the song's own, else the default's, else as
   they are.
4. Delays and reverbs that were sounding ring out (see below).

Chain routing (which input, which output, the chain's level) is not part of a song. It stays as
set on the Effects tab.

## A song file

`Documents/GigRig/Songs/Wicked Game.txt`:

```
program = 11
looper = Wicked Game
chain 1 = Comp & GE7 for Electric
chain 1 = Clean amp standard Verb & Modulations
set = chain 1 / spring / reverb = 3.5
set = chain 1 / tremolo / off
switch CTL4 = chain 1 / next amp
switch CTL3 = chain 3 / delay throw
amps = chain 1 / Dream 65 - Clean / Dream 65 - Break Up
```

Every line is optional. Lines starting with `#` are notes.

| Line | Meaning |
| --- | --- |
| `program = 11` | The program number that loads this entry (1 to 128, counted as the RC-600 counts its memories). For a built-in song the number is already known; a line here changes it. |
| `title = Never Tear Us Apart` | The full title the screens show (3 Dec 2026). Only the screens: the entry keeps its file's name, Songbook Pro still reaches it by its program number, and other songs still name it by its short name. Without the line an entry made from an RC-600 memory shows its known full title (see "Full titles" below), and any other entry shows its file's name. A build from before 3 Dec 2026 reports the line as one it could not use and carries on. |
| `looper = Wicked Game` | Only for an entry that has no looper layout of its own: borrow this built-in song's layout. Without the line it uses the general set-up (memory 1, "Dirty Slap"). |
| `looper beats = 4`, `looper track 1 = ...`, `looper switch 1.3 = ...`, `looper link = ...` | The song's own looper layout, written by the builder on the remote screen (27 Nov 2026). With these lines the song uses them in place of a built-in layout. Every word is listed in [remote.md](remote.md), "What it writes in the song file". A build from before 27 Nov 2026 reports them as lines it could not use and plays the song with its built-in layout. |
| `tempo = 87` | About how fast the song is played, in beats a minute. The looper uses it to decide how many bars the first loop is (the first loop still sets the exact tempo). Without the line a built-in song uses the tempo saved in its RC-600 memory. Use it when a song counts at double or half speed. Takes effect the next time the song loads. |
| `chain 1 = <preset name>` | Chain 1 is built from this preset. A second `chain 1 =` line stacks another preset on, exactly like **Add to chain** (it goes in front of the amp if the chain has one, and in front of a Volume pedal that sits right before that amp, so the drives push the pedal and the pedal pushes the amp). One preset per line, because preset names may contain `+`. `chain 1 = (empty)` empties the chain. |
| `set = chain 1 / spring / reverb = 3.5` | The song's own change on top: chain, effect, setting, value. |
| `set = chain 1 / tremolo / off` | Switches one effect off (or `on`) for this song. |
| `switch CTL4 = chain 1 / next amp` | What a switch does in this song. Switches are `1` to `9`, `CTL3`, `CTL4` (the RC-600's, as on the Pedal tab), and since 2 Dec 2026 the board's own: `TUNER` (SW 8), `TAP` (SW 9), `FX B` to `FX E` (SW 14 to 17). `BASS` and `FX A` are read as `CTL3` and `CTL4`, the board switches that stand on them. A song can hold 24 switch rows (6 until 2 Dec 2026, 12 until 3 Dec). A switch given to the effects stops working for the looper while it is assigned, so pick one the song's looping does not need (switch 9 is All start/stop). Two or more lines may name the same switch: every one of them acts on each press, so `switch CTL3 = chain 3 / chain on off` and `switch CTL3 = chain 2 / chain on off` swap bass and electric with one press (set one chain on and the other off first). |
| `switches = none` | This song uses no switches for effects (overrides the default's). |
| `amps = chain 1 / A / B` | The amp models the "next amp" and "previous amp" switches step through, in order. Without it they step through every installed amp model. |
| `drives = chain 1 / A / B` | The drive presets the "next drive" and "previous drive" switches step through, in order (3 Dec 2026). Without it they step through every drive preset, in the order the Drive page shows them. |
| `use looper = no` | **Looper off** for this song (3 Dec 2026, for band gigs): no loops, and every switch is free for the effects. See "Looper off" below. `use looper = yes`, or no line, is the looper as always. Only a song's own file can say it; the Default sounds cannot. |
| `send = Vocal / Vocal plate = -6` | With the Mixer tab on: how much of a mixer channel goes to one of the mixer's reverbs or delays while this song is loaded (`off` for none). The channel and the effect by name, or `channel 1`, `fx 2`. (Since 28 Dec 2026 the rig writes the effect as `fx 2`, its slot's number, because a slot's name is yours to change; a line that names a slot as it was called before, such as Vocal plate, still finds it. `docs/mixer.md`, "The effect slots".) It sits on top of the act and goes when another song loads; a song never changes the reverb or delay itself, which belongs to the act (its level to the venue). See `docs/mixer.md`, "Sends that belong to a song". |
| `channel name = 6 / Keys` | With the Mixer tab on: what mixer channel 6 is called while this song is loaded (Tom, 4 Dec 2026, for band gigs). Since 11 Dec 2026 the page no longer offers to write this line (Tom never needs it); a file that has it is still obeyed. The channel by its number, then the name. Only what the screens show: the act keeps its own name, which is back when another song loads. **Song name** on a channel's Input page (the remote screen) writes this line and **Song name off** takes it out. See `docs/mixer.md`, "Channel names". |
| `mixer effect = fx 2 / tapedelay / time = 121 / feedback = 20` | With the Mixer tab on: which reverb or delay one of the mixer's four effect slots is while this song is loaded (the slot by its number, or by name: `Vocal delay`, the second slot's name until 28 Dec 2026, still means slot 2), and its settings (the effect's id, then `setting = value` for each; one left out takes the effect's starting value). The act's own comes back when another song loads. The act keeps the effect's EQ and cuts, the venue its level. See `docs/mixer.md`, "A reverb or delay that belongs to a song". **Save to this song** on the Mixer tab writes this line and **Back to default for this song** takes it out again; **Move reverbs and delays to the mixer** on the Songs tab writes it for every song made before the mixer ("Moving songs made before the mixer"). |
| `stomp = Tight room` | The stomp's sound for this song: a preset from `Documents/GigRig/Stomp presets` (21 Dec 2026; docs/kick-pad.md, "The Stomp page"). In Default sounds: every song without its own. A song with neither leaves the stomp as it is. The Effects screen's Stomp page writes it (**Use for this song**, **Use for every song**, **Song: none**). |

Naming things:

- A chain is `chain 1` to `chain 4`, or the chain's own name from the Effects tab (`Electric`).
- An effect is its id (`spring`, `tapedelay`) or the name on screen (`Spring reverb`). A second
  one of the same kind is `eq #2`.
- A setting is its id or its name on screen. Ids are listed in `docs/effects.md`.
- What a switch does: `compare`, `chain on off`, `tap tempo`, `whammy`, `wah`, `delay throw`,
  `test take`, `next amp`, `previous amp`, `next drive`, `previous drive` (3 Dec 2026), `pedal toe` (no chain needed: the switch stands in for the expression pedal, toe down while held and heel down when let go; for testing until the board has a pedal), `toe switch` (the expression pedal's toe switch: electric full, acoustic muted, the chain's wah or whammy on; see `docs/mixer.md`), `harmony` (the harmony sings only while the switch is held), `amp vibrato` (30 Dec 2026: the amp's own Vibrato on and off on that chain, for example `switch 4 = Electric / amp vibrato`; not the same as `vibrato on off`, which switches the vibrato pedal), or `<effect> on off` (for example `chain 1 / tubescreamer on off`).

When a line cannot be used (a preset that is not in the folder, a setting no effect has), the
song still loads. The line is reported as `PROBLEM:` on the Songs tab and in the report, and a
chain whose preset is missing is left alone rather than emptied.

The app looks at the folder once a second. A file that is added or edited by hand (or dropped in
by Claude) is picked up without a restart, and if it belongs to the loaded song its sounds are
set again.

## Full titles (3 Dec 2026)

The song list came from the RC-600, whose memory names are 12 letters at most ("Never Tear U",
"Time After T", "Boiz"). Tom asked for full titles, so the screens (the Song box on the laptop, the
remote and board screens, the footswitch screens and the start-up check) now show them. The short
name is still the entry's own name: its file is still `Never Tear U.txt`, a `looper =` line the app
writes still says `looper = Never Tear U`, and a `looper =` line typed with the full title is
understood too. Nothing on Tom's disk was changed and every link keeps working. The report shows the
short name on the line after "Song loaded".

The titles are a list in `SongBook::fullTitleFor` (`src/SongBook.cpp`), taken from the Songbook Pro
songs that call each memory up. Where several songs share one set-up it is named for what it is:

| Short name | Shown as | Songs that call it up (23 Nov 2026) |
| --- | --- | --- |
| Dirty Slap | General set-up | Most songs (memory 1) |
| Come As You | Come As You Are | |
| Throw Arms | Throw Your Arms Around Me | |
| Never Tear U | Never Tear Us Apart | |
| Dancing Moon | Dancing In The Moonlight | |
| Livin | Livin' On A Prayer | |
| Boiz | The Boys Light Up | |
| Lucky | Get Lucky | |
| Black & Gold | Black And Gold | |
| Time After T | Time After Time | |
| General Mod | General modulation | Here I Go Again |
| Dry Clean | Dry clean electric | Man I Need, Too Sweet, Under The Bridge |
| Fat Stacks | Big rock drive | American Idiot, Kryptonite, Sex On Fire and 11 more |
| CCR Elec | CCR electric | Proud Mary, Lookin' Out My Back Door, Run Through The Jungle |
| CCR Acoustic | CCR acoustic | Bad Moon Rising, Have You Ever Seen The Rain |
| Sparkly Clean | Sparkly clean electric | Believe, Drive, Hallelujah, Will We Talk |
| TubeScreamer | Tube Screamer drive | Mr Brightside, Hurts So Good, Zebra and 4 more |
| Aco Tremelo | Acoustic tremolo | Circles, Creep |
| FingerBoosta | Finger-picking boost | Fast Car, Jolene, Landslide, Tears In Heaven and 7 more |
| Lightning | Lightning Crashes | |
| 2B DLY Throw | Tip Of My Tongue | |
| Youre Still The One | You're Still The One | |
| Summer of 69 | Summer Of 69 | |
| Pleasure and Pain | Pleasure And Pain | |

Names already in full (Wicked Game, Dreams, Yellow, Zombie and the rest) are shown as they are.
To give any entry a different title, add a `title =` line to its file. Only add to the list in the
code, never take a short name out of it: the short names are on Tom's disk.

## The Songs tab

- **Song** box: the same list as on the Looper tab. A `*` marks a song with sounds of its own.
- **Try a program number** and **Load that program**: does what Songbook Pro's program change does.
- **Keep these sounds for this song**: writes the song's file from the chains as they stand. For
  each chain that is switched on it writes the presets the chain was built from and whatever was
  changed since. A chain that matches the default is left out, so it keeps following the default.
  If a chain was rearranged by hand so it no longer matches its presets, the chain is saved as a
  new preset named after the song and the song names that.
- **Keep these sounds as the default**: the same, into `Default sounds.txt`.
- **Forget this song's own sounds**: removes the sound lines. The program number stays.
- **Set this song's sounds again**: back to what the file says.
- **New entry**: a new song with the loaded song's looper layout and the sounds as they stand.
- **Switches**: six rows. What they show is saved by the **Keep** buttons. On the **Looper** tab,
  the tile of a switch the effects have taken says **Effects:** and what it does (for example
  "Effects: chain 2 next amp sound") in place of its looper job (`EffectsRack::pedalUse`).
- **Delays and reverbs ring out when the sound changes**: see below.
- **Open in its own window**: lifts the Songs tab out into its own window (for a second screen,
  with the Effects tab open in the main window). Closing it, or **Put back as a tab**, returns it.
  `MainComponent::moveSongsPanel`.

On the Effects tab, **Update its presets** writes the knobs turned since the chain was loaded
back into the presets the chain was built from, each preset getting its own effects. This is the
"edit once, every song follows" button. It only saves what was turned since loading, so a song's
own `set` changes never leak into a shared preset.

It also copes with an effect that was **added or taken out** (from 27 Nov 2026). Effects that were
there when the chain loaded stay with the preset they came from. A new effect joins the first
preset (the base); if it sits between two effects of one other preset it joins that one; and if
the base cannot hold it where it is, the preset of the effect after it, then of the one before.
Nothing is written unless stacking the presets again gives exactly the chain on screen
(`saveNewShapeToPresets` in `src/SongBook.cpp`); otherwise it says so and **Save as** is the way.

A volume pedal's `pedal` position is never taken from a preset or a song: a chain that is
loaded gets its volume pedals where the expression pedal is now (or, until it has moved, where
the volume pedals on screen were), and moving the pedal is not a change that Update its presets
saves (`SongBook::applySounds`).

**Save** refuses to write a chain stacked from several presets under the name of one of them:
that would put the other presets' effects inside it and every song would get them twice.

## Tidying presets that nothing uses

On the Songs tab, **Tidy unused presets** looks at every song file, the default sounds and the four
chains on screen, and finds the presets in `Documents/GigRig/Effect presets` that none of them names.
The first press only lists them. A second press within a minute moves them into a folder called
`Not used (moved <date and time>)` inside the presets folder. Nothing is deleted. **Put the presets
back** moves the newest such folder's presets back (never over a preset of the same name made since).
A starter preset that was tidied away is not copied in again at the next start. Old song backups are
not looked at: a song put back from a backup may name a preset that was tidied, and the Songs tab
then says which one is missing. `SongBook::tidyPresets`, `restoreTidiedPresets`, `unusedPresets`.

## Program changes

**Since 19 Dec 2026 the rig's own songbook** (the Book screen, `docs/songbook.md`) loads a song's entry directly when its
words are opened: by the entry's name, or by the program number the song had in Songbook Pro, or the general set-up when it
has neither (`SongBook::chooseFromBook`). Program changes from Songbook Pro still work as below.

Any MIDI input the app has open is listened to, on any channel. Program change `pp` on the wire
is program `pp + 1`, which is the RC-600 memory number Songbook Pro already calls up.

- A number that an entry carries loads that entry.
- A number no entry carries loads the general set-up: memory 1's looper layout with the default
  sounds. This is what Tom's shared memories do today.
- The number of the entry that is already loaded only sets its sounds afresh. The loops are left
  alone, so a second tap in Songbook Pro mid-song does not wipe a loop.

The report lists the last program changes heard and which entry each one loaded.

A program change for another song while loops are playing waits for them (next section).

## The next song while loops play (18 Dec 2026)

Tom's choice, the RC-600's way: picking another song while loops are playing does not cut them off. **Every loop plays on,
in step, to the end of the longest one, and they all stop there together, with the ordinary short stop fade. Then the new
song loads, fresh.** Untried by Tom until he says so.

- It is the same from the SONG knob, the Songs screen, the page turner, a program change from Songbook Pro and the Songs tab's
  song box (`SongBook::choose`). The Looper tab's own song box, a crash come-back, a soundcheck and the start still load at once.
- While it waits every screen's Songs page says **Next: (song) · Loads when the longest loop ends**, with **Now** (load it
  now, loops or not) and **Cancel** (forget it; the loops play on). Picking the song already loaded also cancels it.
- A loop started again meanwhile is stopped at the end of the longest loop too. A loop being recorded is left alone until it
  closes. The report has a line, "Next song while loops play: ...".
- Inside: `Looper::endAtLongestLoop` (a flag, never noted for a soundcheck since it is no press) and `SongBook::tickWaiting`,
  called four times a second by the Songs tab's timer. Checks: `src/LooperSelfTest.cpp` (all stop on the same sample, at
  three block sizes) and `src/BassSwitchSelfTest.cpp` (the waiting, Now, Cancel).

## The BASS switch and a song's CTL3 rows

Since 18 Dec 2026 SW 7 (CTL3) is the BASS switch in every song (`docs/effects.md`, "The BASS switch"). A song's own
`switch CTL3 = ...` lines are kept in its file but rest while the switch is on; switch it off on its page and they work again.

## Tails ring out

When a chain's effects change (a song loads, a preset loads), the old sound used to be cut in
10 ms. Now, if the old chain had a delay or reverb switched on, the signal going into that delay
or reverb is faded out in 10 ms while the new chain fades in, and the old delay or reverb keeps
running on silence until it has died away (quieter than -80 dB for 0.3 s), for at most 10 seconds.
The new sound is playable at once.

- Code: `fx::Chain::process` in `src/effects/Chain.cpp`. An effect says it has a tail with
  `hasTail()` in `Effect.h`. **A new delay or reverb must return true**, and
  `src/SongSelfTest.cpp` has a list of which effects must.
- Only the first tail effect in the chain and everything after it keep running. If that is in
  front of an amp model, the old amp runs too until the tail is over, so the processor works
  harder for those seconds.
- A change that only moves settings (same effects in the same order) swaps nothing at all: the
  settings glide and the tails carry on by themselves (`Chain::setModelGently`).
- If another change arrives while a tail rings, the tail is faded in 10 ms.
- The tick box on the Songs tab turns ringing out off (back to the 10 ms cut).
- Switching one effect off with its own on/off still stops its tail. That is separate.

## The next-amp switch

The switch action **next amp sound** steps the chain's amp model to the next one in the song's
`amps =` list, or through every installed model when there is no list. Only the model changes, with the cab and
levels that model has in `Cabs.txt` (`docs/effects.md`, "An amp model's own cab and levels").
The amp's gain, tone and level sliders stay where they are. The report line `Amp switch:` says
which model it went to.

## The drive and amp switches (3 Dec 2026)

Tom's ask: step through drives and amps with his feet, not only on the screen.

- **next drive** and **previous drive** swap the chain's drive preset for the next or previous one,
  coming round at the ends. The drive preset is the last preset in the chain's list that holds only
  drives, and since 31 Dec 2026 a graphic EQ after a drive, the drive's own EQ (never the first, which is the chain's base), exactly the one the Drive page's **Preset**
  buttons swap. The list is the song's `drives =` line, or else every drive preset in the Drive page's
  order. The boost stays on or off as it was, as for a swap by hand on the Drive page (Tom, 1 Dec 2026).
  A chain that was changed by hand since it loaded is built afresh from its presets (on the Drive page
  that asks first; a foot cannot). A chain whose drives sit inside one preset says so and changes
  nothing: split it once on the Drive page. Done by `SongBook::stepDrive` (the rack calls it through
  `EffectsRack::onStepDrive`). Report line: `Drive switch:`.
- **previous amp** is the next-amp switch going the other way (`EffectsRack::nextAmp (chain, -1)`).
- The footswitch screens show **Next drive** / **Prev drive** with the drive preset in now underneath
  (the name before its first `+`), and **Next amp** / **Prev amp** with the amp sound now (the part
  after ` - `).
- Action numbers (`EffectsRack`): 91 next drive, 92 previous drive, 93 previous amp. Slots stay
  10 + k (`EffectsRack::isSlotAction`).

## FX switches in Bank 2 (27 Dec 2026)

Tom's ask: more effect switches in a song without giving up another switch. The looper's **Bank** switch changes the
effect switches too. **Bank 2 does what Bank 1 does unless a switch has jobs of its own for Bank 2** (the looper's own
Bank 2 rule, 3 Dec 2026). A song with no Bank 2 lines changes nothing when the bank changes.

- `bank 2 switch 5 = Electric / tremolo on off`: what switch 5 does while the looper is in Bank 2. Any `switch` job can
  be written this way, and a switch can have several. While a switch has any Bank 2 line, its ordinary `switch 5 = ...`
  lines work in Bank 1 only.
- `bank 2 switch 5 = free`: in Bank 2 the effects leave switch 5 alone, so the looper's Bank 2 job on it works.
  `free` is only for Bank 2.
- Words SAVED ON TOM'S DISK: `bank 2 switch`, `free`. Never rename.
- Logic: `EffectsRack::rowActs` (the row's `bank`, `bankOwn` = 2, `actionFree` = 95). The bank is the looper's, handed
  over once a block (`AudioEngine`, `setLoopBank`). The rack's memory writes a fourth number `,2` on a Bank 2 row only.
- The looper's safety check counts a switch the effects hold in either bank (`switchesTaken`).
- Screen: the Switches screen with **Bank 2** picked. A switch's page has **Bank 2 FX: Same as B1 / Own**. Changing an
  effect job in Bank 2 makes the switch's own Bank 2 jobs. Bank 1 is not touched.
- Report: `FX switches in Bank 2: same as Bank 1` (or `N row(s) of its own`) `; the looper is in Bank N now`, and each
  Bank 2 row says `in Bank 2`.

## Looper off (3 Dec 2026)

Tom's idea: a song for electric band gigs (no iPad, no loops), where every footswitch is free for
effects and nothing can end up stacked (an effect and a looper job on one switch).

- The song file says `use looper = no`. The **Looper off** button (Songs screen, Effects > Switches
  as **Looper: On / Off**, and the Looper and Build screens' **Looper on**), or the tick box on the
  laptop's Songs tab, writes or removes the line in the loaded song's file at once.
- While it is off, the looper is handed an empty layout under the song's name (no switch jobs, no
  combos, no track listens to a socket), which clears every loop, and `Looper::setSwitchedOff` turns
  every press away before it reaches the looper, from a foot, a screen button or a combo. With no
  loops the looper adds nothing to the sound; the audio thread was not changed.
- The song's own layout is kept in its file: turning the looper on again hands it back, fresh. The
  Build screen can still edit and save it while the looper is off.
- Every switch the effects have no row for does nothing (its screen is dim with its name), except
  the board's own jobs: SW 8 tuner, SW 9 tap and PAGE. A song may hold 24 switch rows.
- Loading the next song with the looper on: if that song says nothing about switches, the band
  song's effect rows are cleared, so the looper gets every switch back
  (`SongBook::rowsWithoutLooper`).
- Keep for song, Save switches, Forget and New song all keep the line (a copy of a band song is a band song).
- Report: `Looper: OFF for this song ...` (or `Looper: on`), and "looper off" in the song's status line.

## The mixer comes back by itself

`src/ReconnectWatch.h`. If the audio device stops (the CQ's cable is pulled, the mixer is switched
off), the app notices within 1.5 seconds, closes it, and tries to open the same device with the
same settings again after 1 second and then every 3 seconds. The Latency and audio test tab shows
a red line while it waits, and the report says how many times the device was lost and came back.
Loops recorded before it went are cleared when it comes back (opening a device always starts the
looper clean); keeping them is a possible later improvement. A device scan (Device check tab) pauses the retries.

## Not built yet

- (The harmony key by hold-switch is built since 17 Dec 2026: a harmony switch held and the SONG knob turned, `docs/bench-test.md`,
  "What the knobs do". The song knob itself is built since 6 Dec 2026. Neither tried on a real knob until Tom's test board is wired.)
- Songbook Pro's program changes have not reached the app from Tom's tablet yet (only the
  **Load that program** button and the self-test). The WIDI Jack needs a way into the laptop.
- An expression pedal per song.

## Tom's song list: the format to send

One block per song entry (an entry can serve many Songbook Pro songs). Anything left out uses
the default. Claude turns the list into the files in one go.

```
Wicked Game (program 11)
  electric: Comp & GE7 for Electric + Clean amp standard Verb & Modulations
  changes:  spring reverb 3.5, tremolo off
  acoustic: default
  vocal:    default, harmony on in key of B
  switches: CTL4 = next amp (Clean, Break Up), CTL3 = vocal delay throw
```

And once, at the top: `Default: electric = ..., acoustic = ..., vocal = ..., switches = ...`.

## Checking a whole folder of songs without opening the app

`GigRig --check-songs <songs folder> <presets folder> <result file>` loads every entry in turn
with no sound card and writes one line per song: `ok` or `PROBLEM`, with the same words the
Songs tab shows (a missing preset, a line not understood). Add `--every-setting` and it also
lists every effect in every chain with every setting as the song leaves it. Run it on a folder
before and after a tidy-up and compare the two files: if they match, every song sounds the same.

## Built-in electric starters (30 Nov 2026)

The app carries Tom's electric sound as starter presets, copied into `Documents/GigRig/Effect presets`
at start-up only when no preset of that name exists anywhere in the folder (his own versions are never
overwritten, and one he tidied into "Not used" stays away):

- **Electric Base 1**: the electric chain with no drive (comp, EQ, wah, gate, amp, modulation, delays, spring, tremolo).
- **Blues Driver Baseline 1** (Blues Driver on: gain 6.55, tone 5.9, level -11.3; Klon off: gain 8.35, treble 1.3, output -17.5),
  **Tube Screamer Baseline 1**, **Marshall Baseline 1**, **Fuzz Baseline 1**. Stack ONE of them on Electric Base 1 (Add to chain).
- Rule (Tom, 30 Nov): the Klon is the boost wherever it appears, and in the Marshall preset the Tube Screamer is; **boosts start off, the main drive starts on.**

A **fresh install** (a songs folder with no text file in it at all) also gets a `Default sounds.txt`: chain 2 = Electric Base 1 + Blues Driver
Baseline 1, with CTL3 = chain 2 wah and CTL4 = chain 4 delay throw. An existing Default sounds file, or any songs folder that already has songs, is never touched.
The ids and file names are saved on Tom's disk: never rename them, only add. The values are Tom's starting point; he keeps tweaking and saves over them from the app.

**Swapping and editing drives (built 1 Dec 2026, on the phone's Effects screen, Drive page):** one tap swaps the drive preset
(`swapPreset` in `src/SongBook.cpp`: only that preset's effects change, fresh from the new preset, except that the boost stays on or off as it was (Tom, 1 Dec 2026: by hand only; loading a song still gives the preset's own boost);
every other effect keeps its knobs), the boost and drive have big on/off buttons side by side, and **Update preset** keeps a tweak.
A chain built from one older preset with the drives inside is rebuilt as Electric Base 1 + a drive preset in one tap. **Keep for song**
writes `chain 2 = Electric Base 1 + <drive>` as usual. See [remote.md](remote.md), "The Effects screen's pages".
