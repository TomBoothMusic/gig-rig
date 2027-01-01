# Recording

Built 28 Nov 2026. The rig records itself: every input as its own file, a stereo file of the
main mix, and a second stereo mix made only for the recording. It is the **Recording** tab in
the app and the **Record** screen on the phone or tablet (`docs/remote.md`); both work the same
recorder, and what one changes the other shows.

## What it can never do

- **It cannot change what anyone hears.** The recorder only copies sound that is already
  there. A check in the self-test runs two rigs side by side, one recording and one not, and
  every output must match to the sample.
- **It cannot make the sound stutter.** The sound part of the app only drops each block of
  samples into a queue in memory. A separate helper writes the queue to the drive. If the drive
  is slow, the helper falls behind, samples are left out of the *files*, and the screen and the
  report say how many. The sound carries on untouched.
- **It cannot fill the drive.** It will not start with less than 1.5 GB free, and a recording
  that is running stops by itself, cleanly, with 1 GB left. The screen says how many hours fit.

## Pressing Record

**Record** starts a new folder in `Documents\GigRig\Recordings` named by the date and time
(on the rig computer, `~/Documents/GigRig/Recordings`). Every file in it starts at the same
moment and is the same length, so they line up in any recording program. Files are WAV, 24-bit,
at 48 kHz even when the app runs at 96 kHz (Tom's decision, 20 Nov 2026). The folder also gets
`About this recording.txt`, which says what each file is. **Record** again stops.

On the board, **hold ENC 3 (MON 2) for one second** to start a recording and hold it again to stop
(6 Dec 2026; engraved REC in a box under the knob). The board's screen says RECORDING and how many files.

Storage: one single (mono) file takes about 0.52 GB an hour and a stereo file twice that. Five
channels and both mixes come to about 4.7 GB an hour.

**If the app is closed while it is recording**, the recording stops there and every file is
finished off properly, as if you had pressed Stop: nothing is lost up to that moment, and the
recording is in the Recordings tab the next time the app opens. (The Recording tab's own line
then says "nothing recorded yet", because it only counts since the app started.) A recording
does not carry on by itself after a restart. A check in the self-test holds this. A crash or a
power cut is a different matter and can leave the last files unfinished.

## Where each channel is recorded (its tap point)

Each mixer channel chooses one. In the file names they are the words in brackets.

| Choice | File name says | What is in the file |
| --- | --- | --- |
| Off | (no file) | |
| Raw input | `raw` | The input itself, before any effect. Anything can be redone from it. |
| Post FX | `after effects` | After the guitar or vocal effects chain, before the looper. No loops. |
| Post looper | `after looper` | The live sound and its loops together, before the channel's own gate, EQ and compressors. This is what a channel starts on. |
| Post EQ/comp | `after channel processing` | The live sound and its loops together, after the channel's gate, EQ and compressors, before its fader. |

Three things to know:

- **Only a channel that is switched on is recorded.** On a solo act the two duo channels are
  off. To record the duo partner, load the **Duo** act, or switch the channels on: on the
  phone, **Record**, **Channels**, then tap the channel under **Switched off**; in the app,
  the **Mixer** tab, the channel, **In use**. A channel that is switched on joins the mix too.
  On the phone, the channel's own page has **Switch this channel off** to put it back.
- A loop is recorded into the looper after the channel's processing (Tom's decision, 27 Nov
  2026), so the loops inside an "after looper" file already carry the EQ and compressors they
  were played with. Only the live sound in that file is without them.
- The mixer's reverbs and delays come after all of these, so no channel file has reverb in it.
  To keep the reverbs, tick **FX returns**: each one is written as a file of its own
  (only its wet sound, at the level it has in the main mix), ready to sit under the dry channels.

## The mixes

| Tick box | File | What it is |
| --- | --- | --- |
| **Main mix** | `Main mix.wav`, stereo | Exactly what the PA was sent: the venue's EQ, limiter and level included. If the main output is set to mono, both sides are the same. |
| **Rec mix** | `Recording mix.wav`, stereo | The second mix, below. |
| **FX returns** | `Effect 1 Vox plate.wav` and so on (the slot's number, then your name for it; plain `Effect 1.wav` while it is still called FX 1) | Each mixer effect that is on, alone. |
| **A raw copy of every socket** (on to begin with; **Raw inputs** on the phone) | `Vocal (raw for soundcheck).wav` and so on | Each socket in use, plain, before any effect. This is what a virtual soundcheck plays back. A channel already recorded raw needs no second file. |

Break music is never in any of them.

## The recording mix

A second balance of the same channels that only ever goes into a file. The room and the
in-ears never hear it. It is for a recording that sounds right on a phone or in the car, where
the live balance does not.

- **Balance:** each channel is this much louder or quieter than it is in the main mix. At 0 dB
  it is the same. It still follows the channel's fader and mute, so a song played quietly is
  quiet in the recording too. All the way down leaves the channel out. **Each reverb and delay
  has its own level in the recording mix, marked Pre** (Tom, 27 Dec 2026): the room's level of
  it (its return, which the venue keeps) does not move it, so a wet room can take the reverb
  down without thinning the recording, and the recording can carry more reverb than the room.
  0 dB is the reverb as loud as at a return of 0 dB. An act saved before then is read as its old
  level plus the return as it stood. Saved with the act (`recfx=`; `reclevel=` is still written
  for older builds). On the phone, tablet and board screen each one is an upright fader, like
  a channel's sends in the mixer.
- **Pan:** where each channel sits, left to right, in the recording only. The recording mix is
  always stereo, even when the main output is mono. A stereo pair of channels sits hard left
  and right. On the screen each pan is a fader lying on its side: drag it right and the sound
  moves right.
- **The master chain** (since 28 Dec 2026; see "The master chain" below): the recording mix's own
  EQ, mid-side EQ, two studio equalisers, bus compressor, optical compressor, saturator,
  inflator and mastering limiter, in that order, working on both sides at once.
- **Pk and Hear** (Tom, 27 Dec 2026), on the Level page: **Pk** is the recording mix's highest
  peak of the last three seconds (aim for about -6 dB, ready to master). **Hear** puts the
  recording mix on the main speakers in place of the main mix, so a virtual soundcheck can be
  mixed for the recording by ear at home. It plays at the main output's level and under the FOH
  fader (never louder than the room was set), with none of the main's own EQ or limiter on it,
  mono when the main mix is mono. Monitors, in-ears, fills, the files and the phone feed are
  untouched. It is never saved: every start is off. The top of the page says **On main** while it
  is on, and the report says so. Since 28 Dec 2026 every screen also shows an amber chip,
  **REC MIX ON MAIN**, for as long as it is on, so it can not be left on unseen before a gig;
  a tap on the chip puts the main mix back.
- **Level:** the whole recording mix into its file. On the screen it is one big knob, like the
  volume knob of a hi-fi amplifier. Drag it up or down, or just turn the board's Adjust knob:
  the big knob is picked for it as soon as the Level page opens.

**Putting one back** (Tom, 6 Dec 2026): tap a fader, a pan or the big knob twice quickly and it
goes back to where it started (0 dB, or the centre for a pan). The **Reset** button beside each
does the same.

All of this can be moved while recording and is heard in the file from that moment. The
recording mix costs no processing at all unless it is being recorded.

It is saved with the **act** (it is a balance of that act's channels). An act saved before
this build has no recording mix in it and leaves the one in use alone.

## The master chain

Built 28 Dec 2026 (Tom: a recording good enough to hand a wedding client who has no recording
software, "more serial compression options ... and a limiter at the end, just to get that LUFS
level a bit higher, make it sound a little bit more polished"). **Not heard by Tom until he says so.**

The recording mix runs through these blocks, in this order (each on the Rec mix page, in the same
order, each drawn as its gear). The order is Tom's own (28 Dec 2026): clean fixes first, two gentle
compressors in series as on his mix bus, colour later, the extras there to play with, and the clipper
and limiter last. His word: "EQ and compression and panning is like the main thing anyway", so the
start sounds finished with only the EQs, the two compressors and the limiter on.

| Block | What it is for | Starts |
| --- | --- | --- |
| **EQ** | The recording mix's own curve EQ, as before. Its bands' dynamic settings (Thresh, Range) are also the multiband compressor Tom reaches for now and then: one band reined in where the track needs it | On, flat |
| **Mid / Side EQ** | Six bands, each Stereo, Left, Right, Mid or Side: keep the lows in the middle, open the top at the edges, plain stereo bands beside them for cleanup. Width and Out. | On: a low cut at 120 Hz on the sides (lows to the middle), +1.5 dB at 8 kHz on the sides |
| **Comp 1** | The clean mastering compressor (two detectors, peak and RMS, each with its own release; made from the manual of the free digital one Tom uses). Quick, on the peaks as much as the body | On: Threshold -18, Peak Crest 3, Soft Knee 6, 2:1, Attack 1 ms, Release Peak 40 ms, Release RMS 200 ms: 2 dB at most |
| **Comp 2** | The same compressor again, slower, on the body | On: Threshold -24, Peak Crest 8, Soft Knee 9, 1.5:1, Attack 30 ms, Release Peak 100 ms, Release RMS 600 ms: 2 dB at most |
| **Console EQ**, **Program EQ** | The transistor console equaliser and the passive valve equaliser, for colour and tone | Off |
| **Bus comp** | Glue | Off (2:1, 30 ms, Auto release, Thresh -16 when switched on) |
| **Opto comp** | Slow levelling | Off (Peak reduction 30) |
| **SAT** | One band of Tape, gently | Off (Drive 2, Mix 50) |
| **Air** | Lifts the high mids (Mid Air, above 3 kHz) and the very top (High Air, above 9 kHz) where they are quiet, and leaves them where they are already loud, after the two-knob plug-in Tom uses sparingly | Off (Mid Air 20 %, High Air 20 %) |
| **Inflator** | Lifts the body and quiet detail without raising the peaks | Off (Effect 40 %, Curve 0) |
| **Clipper** | Shaves the very tops of the loudest peaks before the limiter. No oversampling (the mixer adds no delay), so a dB or two | Off (Ceiling -2, Knee 30 %) |
| **Mastering limiter** | Pulls the mix up into a ceiling no sample passes | On: Thresh -9, Ceiling -1, Auto |

The starting settings were tuned on a mix of Tom's own acoustic take with the chord bass and the steel plate: from peaks of -6 dB on **Pk** (set the Rec mix Level for that first) they give about -12 LUFS with peaks at -1, each compressor working 2 dB at most and the limiter 3. Tom's ears decide them. Where each
block sits is one line in the code (`recRunOrder`, `src/Mixer.h`), so the order can be workshopped.
**Changing the order** (Tom, 28 Dec 2026: "pretty bang on for 90% of applications, but there might be a certain circumstance where I'd
like to change it"): the Rec mix page's **Order** lists the blocks in working order, each with up and down; **Standard** puts the usual
order back. The order is saved with the act (`order=` under `[recording]`, written only when not standard). A change dips the
recording mix out and back over 20 ms (every block starts afresh at the bottom of the dip), so change it between takes.
The two compressors are the same block twice: a file holds them in order, and the first one read is
Comp 1 (`conform` in `src/Mixer.cpp` takes a repeated type in order).

**It is apart from the main mix's processing.** The recording mix takes each channel after its own
processing (as it always did) and never goes through the main output's EQ, compressors or limiter:
those are set for the room, and a client's recording should not carry the room's corrections.

**Both sides at once** (`src/MasterChain.*`): until 28 Dec 2026 the recording mix ran two separate
chains, one a side, so its compressor and limiter moved left and right apart and could pull the
picture about. Now every block works on left and right together: the compressors and the limiter
turn both sides down by the same amount, and the mid-side EQ can see the middle and the edges.

**The mastering limiter looks ahead 1.5 ms**, which is how it holds a peak at its Ceiling smoothly
with no click. So the recording mix's file (and the phone feed, and Hear) is 1.5 ms later than the
other files of a recording. It is never on a speaker of the room.

An act saved before that day keeps its EQ and bus compressor as they were (the bus compressor
stays off if it was off); its limiter becomes the mastering limiter at the same Ceiling, pulling
nothing up (Thresh 0); the new blocks come in with their starting settings. An older build reading
a newer act finds the EQ and bus compressor, and an ordinary limiter at -1 dB.

**The page's layout** (1 Jan 2027): the Rec mix page is laid out like the Remaster window. The title and the meters stay put, and the
list of blocks and the block's page each scroll on their own. **Balance** is every fader in one row, and **Pan** and **Order** are
in two columns where there is room. A phone on its side still scrolls as one page.

### The meters over every page

Over every page of the Rec mix (Tom, 28 Dec 2026: "a loudness meter and a VU meter. Visible
throughout"): a **VU** of the finished recording mix (the louder side; 0 VU is -18 dB, the usual
calibration), the peak bars and **Pk** (the highest peak of the last few seconds), and **LUFS I, S,
M**, the loudness of what goes into the file in the broadcast standard's measure. **I** (Integrated)
is the whole since the last reset, with the standard's gates (silence and quiet gaps between songs
are left out); **S** (Short-term) the last 3 seconds; **M** (Momentary) the last 0.4 s. It starts
afresh at every recording, when Hear is switched on (unless recording), and with **Reset**. About -14
LUFS is what the streaming services play at; a finished pop or acoustic mix is often -12 to -9.

**They move whenever the Rec mix page is open**, recorded or not: the page asks the rig once a second
to keep working on the recording mix (`rec.set` key `watch`, a three-second lease), so Tom can play
and watch the compressors and the limiter work while he sets them. Watching is heard nowhere: the
recording mix reaches a speaker only with Hear. Each block's own meter (the compressors' and the
limiter's lamps, the inflator's needle) moves the same way. The report has the loudness line.

## The phone feed

Built 14 Dec 2026 (Tom's ask: film a gig on a phone with the board's sound). **Not tried on the unit or a phone
until Tom says so.**

The recording mix, after its own EQ, compressor, limiter and Level, also goes to the **USB OUT** socket on the
board's left wall, so a phone plugged in there records it as its microphone while it films. The rig never needs
to be recording for it.

- **The road:** the app sends it on the computer's outputs 9 and 10 (PCM 9 and PCM 10, past the rig's eight
  returns). The rig sets the Scarlett 18i16 to play those out of its coaxial **S/PDIF** output, and checks it
  every two seconds like OUT 1 to 4 and the in-ears (a change made on the unit is put back). Inside the box a
  small S/PDIF-to-analogue board, two resistors and a USB "line in" board take it to the USB OUT socket.
  The USB board keeps its own clock, so the rig stays at 96 kHz whatever the phone wants.
- **Phone** (the Record screen's recording mix, its last page): one fader, **-40 to +12 dB, starting at -12 dB**,
  and **On / Off**. It is the gain staging into the phone: a phone's input clips well below the rig's full
  level, so set it once with the phone recording a loud song, as high as the phone's meter allows without
  touching the top. Moving it changes nothing else: not the recording mix's own Level, the file, the room or
  any monitor.
- **Kept by the rig, not the act or venue** (the level suits the phone's input, the same at every gig), in the
  settings folder's `mixer.txt` (keys `phone=`, `phonedb=`: never rename). A rig that has never set it starts
  **on at -12 dB**.
- **Only the Scarlett 18i16** carries it. On any other interface the page says so and nothing is sent. With
  the mixer off there is no recording mix, so the phone hears nothing.
- **Which phones:** an iPhone's own Camera takes a USB microphone. Tom's Galaxy S21 Ultra: Samsung Camera, Pro
  Video, the microphone choice USB (some S21 Ultras show it greyed out; the free Blackmagic Camera app is the
  fallback). Test with a USB board on the phone before the socket is fitted.
- **It only sends.** The phone's own sound comes into the rig by Bluetooth (`docs/break-music.md`).

## With the mixer off

The recorder still works, but there is less to record: each channel's socket, plain or after
its effects. The looper points fall back to "after effects", and there are no loops and no
mixes, because with the mixer off the app is not mixing. Switch the mixer on for those.

## In the report

The **RECORDING** part (inside the mixer's part) says whether it is recording, how long, where,
whether any samples were lost, the files Record would write now, the room left on the drive,
and each channel's record point and its place in the recording mix. Its last line, **Phone feed:**, says whether the
phone feed is on, its level, and where it goes (or that this interface has nowhere for it). The Scarlett's
**Headphone sockets:** line (the interface part) ends by saying whether its S/PDIF output plays PCM 9 and 10,
or **PHONE FEED NOT ROUTED** and why.

## Virtual soundcheck

Built 28 Nov 2026. A virtual soundcheck plays a recording's **raw** files back into the input
sockets they were recorded from. The rig cannot tell the difference between that and Tom
playing, so the effects, the looper and the mixer all work on it, and every change made is
heard as it would be live.

1. Open the **Recordings** tab (on the phone: **Record**, then **Recordings**).
2. Click a recording. Its line says how many sockets it can play, or "no raw files".
3. Click **Play as a soundcheck** (on the phone: **Soundcheck**, under **Playback**). Click it again to stop.

What to know:

- Only raw files can be played, because anything recorded later in the chain already has
  effects in it. That is what the **raw copy** tick box on the Recording tab is for.
- While it plays, those sockets do **not** hear what is plugged into them. Every other socket
  stays live, so Tom can play along on something that was not recorded.
- **Loop** (ticked to begin with) starts the recording again when it ends.
- Loops can be recorded from it, songs can be changed, the mixer can be worked on, and Record
  can be pressed, which mixes an old take again with today's settings.
- The files are 48 kHz and are brought back up to the rig's rate as they play.
- A drive too slow to keep up gives a moment of silence, counted in the report, never a wait.
- With nothing playing it changes no sample (a check).

## Loops, kicks and switches in a soundcheck

Built 28 Nov 2026 (Tom: "I'd love to be able to play the soundcheck back with loops but tweak
the processing according to the venue"). The loops themselves are **not** saved for this: a
saved loop already has the EQ and compressors of the night in it. Instead:

- **While a recording is made, every looper press is noted**, to the exact sample, in the
  recording's folder (`Looper presses.txt`), along with the song that was loaded and any song
  loaded later.
- **While that recording plays as a soundcheck, the same presses are made again** at the same
  samples. The looper builds every loop afresh out of the raw playback, through the effects
  and the mixer as they are set now. Change the venue EQ and the next time a loop is recorded
  it is recorded through the new setting, exactly as at the gig.
- **The rest of what the feet did is noted and done again too** (Tom, 28 Nov 2026: "I'd need
  all of those things as well"), in the same file:
  - **Kicks from the kick pad** (the SPD::ONE, the board's own pad on the controller, or the on-screen buttons), each with how hard it
    was hit, on the same block of sound it was played on. The kick is made afresh, so a change
    to the kick's sound or its channel is heard.
  - **Effect switch presses** (a switch the Effects tab or the song has taken from the looper:
    an effect or a chain on and off, A/B, a held whammy, wah, delay throw or harmony, tap
    tempo, the next amp sound, the toe switch), each within a hundredth of a second.
  - **Expression pedal moves**, looked at a hundred times a second.
  - **Where the switches and the pedal stood when the recording began.** The soundcheck puts
    them there before it plays (and again each time round), and puts them back where they
    were when it stops.

What to know:

- It is the **Replay footwork (loops, kicks, switches)** tick box next to Play (ticked to begin
  with). Unticked, the soundcheck plays and the looper, the kick, the switches and the pedal
  are left alone.
- A loop that is already going round keeps the sound it was recorded with, as it does live.
  With **Loop** the loops are cleared each time the recording comes back to its
  start and are built again, so a change is in every loop one pass later.
- The song the recording was made with is loaded first, unless it is the one loaded already
  (then it is left alone, with whatever has been changed in it). A song change during the
  recording is made again at the same place, as a program change from Songbook Pro would be.
  If the song is no longer in the Songs list, the soundcheck plays without presses and says so.
- A recording that began with loops already going cannot have them built again, so it plays
  without looper presses and says so (its kicks and switches are still made again). Clear the
  looper before pressing Record for a soundcheck take.
- The loops the soundcheck built are cleared when it stops.
- A recording made before this build has no presses noted, and plays as before.
- A switch is only pressed again if it still does the same job as on the night. Change what a
  switch does in the song and the soundcheck leaves that switch alone.
- **Not made again:** kicks from a bare piezo pad on a socket (its knock is in that socket's
  raw file, so the soundcheck hears it and plays the kick by itself); the test take; and
  anything changed by hand on a screen during the recording (a slider, a preset). "The next
  amp sound" steps on from whichever amp is chosen now, so choose the amp the take began with.
- The best soundcheck take is short: one song, started with the looper clear. Tick **Keep** on it.

## The soundcheck controls

Built 18 Dec 2026 as a small floating panel (Tom: "a hovering widget style thing on the screen"). **Since 28 Dec 2026 it is the
player bar** (Tom: "a little player, it takes up just a very small part of the screen down the bottom"): a strip along the
bottom of every screen of the phone, the tablet and the board's screen while a virtual soundcheck plays or is paused, with a
timeline of the recording's songs on its right. Tap a song on the timeline to go to its start. Tap the bar's title to open the
Remix window (below).

| Button | What it does |
| --- | --- |
| **Top** | The very start of the recording. |
| **⏮** | Back to the start of this song. Pressed again within three seconds, or in the first three seconds of a song, to the song before. |
| **▶** / **❚❚** | Play, Pause. Paused, the sockets hear what is plugged in again. |
| **⏭** | The start of the next song (after the last song, the first, when the soundcheck goes round and round). |
| **Rpt** | Repeat: this song plays to its end and starts again, until Rpt is pressed again. |
| **● Rec** | Records the soundcheck again as a new recording: see "Recording a soundcheck again". |
| The timeline | The recording's songs in a row with their names: tap one to go to its start. |
| The recording's name | Opens **Songs**: the list of the recording's songs with their times. Tap one to go to its start. |
| **✕** | Stops the soundcheck, and switches Studio off. |

**Song times come from the songbook** (Tom, 28 Dec 2026: "it'd have to work off the song book, not the song list, because
obviously a great deal of the songs will just be using the general looper layout"). Every song opened in the songbook while a
recording is made is noted in `Looper presses.txt` with its title (a line `book = <title>`), whether or not it loaded another
looper song, and those are the songs the bar, the song list and the Remix window show. A songbook song that also loaded a
looper song is one song, not two. A recording made before this has only the looper's own song loads, as below.

**A songbook song on the looper song already loaded** clears no loop. So the file also notes each moment the looper came to
hold nothing (`looper empty`). Started at a song where loops were still going on the night, the soundcheck leaves out the
looper presses up to the next such moment (or song load, or clear all): a press that stopped or cleared a loop then can not
start one on an empty track now. Kicks, effect switches and the pedal are made as always.

**The looper's own song loads.** Every song loaded while the recording was made (a program change from Songbook Pro, the SONG
knob, a tap on the Songs screen) is noted in its `Looper presses.txt` already, so nothing new is written while recording. A
recording made before 28 Nov 2026 has no songs: it is one song from the start. The file keeps each song by the looper's name for it (a built-in
layout's song is "Dirty Slap" there); the panel shows the name the Songs screen shows ("General set-up"), and so does the
message after a crash come-back. Since 18 Dec 2026 the looper keeps a song's name to 23 letters (one more than before, so
"Claude test (delete me)" keeps its ")"); a recording made before still finds its songs.

**Why to a song's start and not anywhere.** The soundcheck's loops are built afresh by making Tom's presses again. Loading a
song clears every track, so a song's start is a clean place to begin: nothing that came before it is needed. Picked up in the
middle of a song, loops started earlier in it would be missing. So:

- **Pause** holds the place and clears the soundcheck's loops (as Stop does). **Play** picks up where it was if no loop had been
  started in that song before then; otherwise it starts the song again, and says so. Played without "Replay footwork" it
  always picks up where it was.
- **Rpt** starts the song afresh each time round, with its loops built again: about a fifth of a second of quiet between, never
  a loop of sound with the presses out of step. Nothing of the next song is heard and the next song is never loaded.
- Effect switches and the expression pedal are put where they stood at that point of the recording (every press and move
  before it is made at once, in order). Kicks and looper presses before it are skipped.

**Not built (Tom, 18 Dec 2026: only if it works cleanly with the loops):** a loop of any stretch inside a song. A stretch that
starts after a loop began would be missing that loop; Rpt on a whole song is the clean version of it.

In the report: "Soundcheck controls:" says what they have in hand, how many times Rpt went round and the last thing done.

## Recording a soundcheck again, and the Remix window

Built 28 Dec 2026 (Tom's ask: play a recording back through the board "like a DAW", get the levels and effects right, and
record that as its own new file; **not tried by Tom until he says so**).

**The Remix window** is a page of the Record screen: Record, Recordings, a recording, **Remix**. It takes the whole screen
(the top bar and the screens' buttons go; **Exit** is the way out, and the soundcheck plays on), starts the soundcheck and
shows only what changes the stereo file:

- **The songs** along the top, each with the time it starts. Tap one to go to its start.
- **The faders** of the recording mix: every channel in use and every mixer effect that is on. Tap a fader's name to open
  that channel's or effect's own page on the Mixer screen; the player bar stays along the bottom wherever you go.
- **Speakers**: one big knob, the level sent to the studio monitors. It changes nothing in any file.
- **OUT 1+2** (Studio): while it is on, the recording mix plays on outputs 1 and 2 in place of what is there, and an amber
  **STUDIO · OUT 1+2** chip shows in the top bar of every screen (tap it to switch off). It is never saved, it changes no
  venue, act or socket choice, and it switches itself off a minute after nothing is playing. It is not offered on a CQ.
- **Pk**: the recording mix's peak meter. **Mixer** and **Master** go to the Mixer screen and the mastering chain.
- With more faders than fit one row (more than nine), **Ch** and **FX** in the heading turn the page between the channels
  and the effects.
- The pedalboard's effects are not here (Tom: he sets those in an ordinary soundcheck first). **A song load during the replay
  brings back that song's saved sounds, so a pedalboard change must be saved to the song before a remix pass.**
- **On a phone held upright** (1 Jan 2027) the Speakers knob, **OUT 1+2** and the meters are in one row above the faders, and all
  the faders are in one row that slides sideways.

**● Rec** on the player bar asks **From here**, **This song** or **Whole recording**, with **Stems** as a switch. **From here**
(Tom: "hit play and then wait until about 5 seconds before the song actually starts and then hit record") starts nothing again:
the recording begins at once, where the soundcheck is playing, and ends at the end of this song or when **Rec is pressed
again**, so the talk before and after a song never gets into the file. With the other two the soundcheck plays
from that start, once, through the effects, looper and mixer as they are now, and a **new recording** is written beside the
old one, which is never changed. It stops by itself at the end of the song or the recording.

**Stems** adds a file for every channel in use, taken after all its own processing (its loops included), and one for every
mixer effect, whatever the act's record points say. Every file of a recording is the same length and starts at the same
moment, so they drop straight into a DAW lined up. The names end "(stem)".

**Keep or Discard.** When the new recording stops, by itself or by a press, every screen asks **Keep it?** Discard deletes it
(Tom: "That'd stop me from filling up the hard drive when I mess up like 30 times"). **Keep, then master** keeps it and opens
it in the mastering screen.

### A stem for every loop and overdub

Built 29 December 2026 (Tom's ask: three vocal loops stacked on one track, each as its own file for Reaper). **Not tried by Tom
until he says so.** It is for after a gig, and only when the Remix window did not get there (Tom): **a gig's own recording
never makes these files and stays the size it is.**

The **Stems** button on the Rec pop-up steps through four choices (the fourth, **Stems: raw**, is the next section):

- **Stems: off**: only the mixes.
- **Stems: ch**: a file for every channel, its loops in it, and one for every mixer effect (as before).
- **Stems: loops**: every channel's file holds its **live sound alone** (its name ends "live (stem)"), and every loop and every
  overdub is a file of its own, named for the channel it plays on, its track and its place in the stack:
  "Tom vocal loop T1 layer 1 (stem)" is the first recording on track 1, "layer 2" the first overdub, and so on. The mixer
  effects have their files as before.

Every file is the whole length of the recording and starts at the same moment, silent until its loop exists and after it is
cleared, so all of them drop into Reaper lined up with nothing to slide. A layer is taken where the channel's stem is taken:
after the channel's own processing, before its fader. **The live file and the layers of a channel add up to that channel's
ordinary stem**, and what the room and the mixes hear is not changed by a sample.

How it can be done: a loop's overdubs are added together in the looper's memory, so they can not be pulled apart afterwards.
A soundcheck builds every loop again from the raw files, and while it does the looper keeps a copy of each overdub by itself.
That is why layers come only from a **Rec on a soundcheck** (From here, This song or Whole recording), never from the night.

The limits:

- Eight layers a track. A ninth overdub and later share the eighth file, whose name ends "and later".
- 32 layer files in one recording, and about sixteen minutes of layers in all (a four-bar loop with five overdubs is well under
  a minute). Past either, an overdub joins the file of the one before it and the report says how many did
  ("Loop layer stems:").
- A layer is mono: a loop's left-and-right part from a stereo effect in the chain is in the mixes, not in a layer.
- An overdub taken back with undo and then replaced shares its file with the one that replaced it (the first up to the undo,
  the second after).
- With **From here**, a loop that already had overdubs when Rec was pressed is one layer.
- A channel compressor with a key works after the looper, so its ducking is in the channel's ordinary stem and in no layer.
- While it records, 32 spare files "Loop stem 01" and so on are written; when it stops the ones in use are given their names
  and the rest deleted. The folder's note lists the files that stayed.

For developers: `src/LayerStems.h` is the go-between (a store lent by the message thread for the pass, taken up by the looper
at a block's start; the sound thread asks for no memory). The looper's part is `Looper::beginOverdub`, `fold` and
`renderLayers`; the mixer's is `Mixer::recordTracks`, `finishLayerFiles` and the writes in `Mixer::process`. Checks: the end
of `src/LooperSelfTest.cpp` (the layers add up to the loop at every sample; the loop itself is the samples it was with layers
kept, with too little memory and with none) and "a stem for every loop" in `src/RecordingsSelfTest.cpp`. **New looper code
that changes what a lane plays must do the same to its layers** (`renderLayers`).

### Raw stems that still play the loops

Built 29 December 2026 (Tom: "a full raw option that bypasses all effects and processing but still plays the loops"). **Not
tried by Tom until he says so.** Like the loop stems it is made only by a **Rec on a soundcheck**, with **Stems: raw**.

What the recording then holds:

- **Every input in use, raw**: the plain socket before any effect ("... (raw for soundcheck)" or "... (raw)"), whatever the
  act's record points say. These are the live playing.
- **Every loop and every overdub, raw**, a file each: "Tom vocal raw loop T1 layer 1 (stem)" is the first recording on track 1
  as it came in at the socket, "layer 2" the first overdub. It goes round, stops, is undone and fades exactly as the loop did
  on the night, at the loop's own level, but with no effect, no gate, EQ or compressor on it.
- The mixes and the act's own files as in any recording.

Every file is the same length and starts at the same moment. **The raw files are on the raw timeline:** a raw loop lines up
with the raw inputs, to the sample. An effect that delays the sound (a pitch effect, say) makes the finished mix that much
later than the raw files, as it always has been for a raw file.

Two things to know:

- **While a raw pass runs, loops play no left-and-right part** (the looper's hidden second lane, which usually holds a
  loop's stereo part, holds the raw sound instead). So the mixes of a raw pass are a touch narrower where a stereo effect
  sits in a chain: make the mix you mean to keep in a pass of its own.
- With **From here**, a loop that was already going when Rec was pressed has no raw file (its raw sound was never kept).
  A kick on a socket inside the rig has the kick itself as its raw sound.

The limits of the loop stems above (eight layers a track, 32 files, sixteen minutes, an undone overdub) are the same.

For developers: `Looper::setRawInputs` hands the looper the raw sockets every block; only while `LayerStems::raw()` says
the pass is raw are the side lanes fed them in place of the side signals (`rawPass` in `Looper::process`), and every
layer is then read from the side lane (`Looper::layerSource`). As a raw pass begins or ends every track's stereo part is
dropped (`wide`), because what the side lanes hold has changed its meaning. `Mixer::startRecording` with `stemsRaw`.
Checks: "raw stems" at the end of `src/LooperSelfTest.cpp` (the loop is the same samples; the raw layers add up to the
loop a looper played the raw socket would play) and in `src/RecordingsSelfTest.cpp`.

## A song's start, and listening

Built 28 December 2026 (Tom's ask). **Not tried by Tom until he says so.**

A song's time in a recording is the moment the song was opened in the songbook, which is usually a while before the playing
starts. The **Song start** pop-up moves a song's start to just before the playing, so Play, the back button, Rpt and
**Rec, This song** all begin there and nothing needs trimming afterwards.

To open it: while a soundcheck plays, press the song's name on the player bar, then **Start** beside a song. In the Remix
window, **Start** at the top right opens it for the song that is playing.

- The pop-up draws the one song as a wide track. The amber flag is the song's start. Drag it, or press **-5 s**, **-1 s**,
  **+1 s** or **+5 s**. The song plays from the new start each time, so the start can be heard at once.
- The flag can not go before the place the song was opened, and it can not go into the hatched part, which begins a quarter of
  a second before the song's first looper press. A start after a looper press would leave that press out and the loop would
  never be built.
- **Put back** makes the start the place the song was opened again. The recording's own files are never changed: moved
  starts are kept in a small file in the recording's folder, `Song starts.txt`.

**Listen** in the same pop-up is the listening cursor. With Listen picked, a press anywhere on the track plays the recording
from that point **with the loops left out**: only what was played and sung live at that moment is heard, through the
effects and mixer as they are now. It is for setting up one instrument at the place it comes in. The player bar says
**LISTEN · NO LOOPS** while it lasts, and Rec is refused, because a recording without its loops would be wrong. **Back to
start**, the back button, or a press on a song goes back to the song's start, and the loops are built again from there.

## Moves remembered between passes

Built 28 December 2026 (Tom's ask: "automate the volumes first for the instruments and then go through and do effects on a
second run"). **Not tried by Tom until he says so.**

While a soundcheck is being recorded again (Rec on the player bar is red), the rig remembers every move of:

- a channel's fader, mute and pan, and its sends to the mixer's effects;
- a mixer effect's level;
- the recording mix's own levels and pans (the faders of the Remix window).

Each move is kept with its place in the recording. The next time that recording is recorded again, the same moves are made
again at the same places, by themselves, and the faders on the screen move with them. So a first pass can ride the
instruments, and a second pass can ride the effect sends while the first pass's rides play back.

- **A fader touched in a pass belongs to that pass.** Its older moves are replaced from the start of the pass as far as the
  pass gets. Everything not touched keeps its older moves.
- **Every pass starts right.** At a start, a jump or Rec, every remembered fader is first put where it stood at that point.
- The moves are also made while the soundcheck only plays, but **only from the Remix window**. An ordinary soundcheck at a
  venue never has its faders moved for it.
- **Moves** at the top of the Remix window shows how many are remembered. **Undo pass** takes back what the last pass
  noted. **Clear** forgets them all (Undo pass brings them back until the next pass).
- Moves are remembered whether the new recording is kept or discarded: a pass that went wrong is taken back with Undo pass.
- They are kept in the recording's folder in `Remix moves.txt`. The recording's own files are never changed.

Not remembered: knobs inside an effect or a processing block (EQ, compressor settings), the pedalboard, and the mastering
chain. Set those before the pass.

## Loop blocks: mixing to a loop in time

Built 29 December 2026 (Tom's idea: "a way to click on the loops that I recorded, and it would literally just be a loop that
plays back of the audio section that I looped in the song ... I could do my processing and EQ moves to that loop ... I'd be
mixing to something that's in time"). **Not tried by Tom until he says so.**

A loop in the looper already has its effects in it, so a change to an effect is not heard until the loop is built again. A loop
block is the other way round: the piece of the **raw recording** that went into the loop is played over and over through the
effects, the channel and the mixer **as they are now**, so every move is heard at once, in time.

**To open it:** play a recording as a soundcheck (from the recording's page, the Remix window or an ordinary soundcheck), then
press **Loops** on the player bar. Close the loops window and the loop
keeps looping, so the mixer, the effects and the Remix window can be worked as usual; the player bar says **LOOPING**.

- **The loops.** Every loop and overdub of the song, by the channel's name, the track and the layer ("T1.2" is track 1, first
  overdub), and its length in bars. The song's timeline at the top has the same blocks: a tap there does the same.
- **Tap a loop** and it loops by itself. The song is held where it was.
- **Under** ticks a loop to play under the section, as many as wanted.
- **Section** is a live piece of the song, a verse for example, that loops with the ticked loops under it. **Start** moves its
  start one bar at a time (or drag the strip). The buttons are its length in bars: 1, 2, 4 or 8 times the **shortest**
  loop that is ticked. A longer loop under it plays as much as fits and starts again with the section, so nothing drifts apart.
- **With no loop ticked** the length is free, in seconds, for a song that has no loops.
- **Stop** goes silent, and so does Pause on the player bar; Play then carries on with the song from where it was held.
  **Back to song** plays the song from its start, with its loops built again through the new settings.

A bass line played on the electric with the BASS switch on goes to the bass chain when it loops, not to the electric's own
effects: the recording says which loops were made with it on.

**The recording's files are never changed**, and looping is only for listening: **Rec** plays the song from its start as always, and From here is
refused until the song itself is playing.

**Which recordings have loops to show.** Every recording made from this build on. An older one gets them as it is played
as a soundcheck: play the song through once with its footwork, and its loops are noted from then on.

What it can not do:

- A loop of the **kick or stomp** is silent as a loop block: the kick is made inside the rig, so there is no recorded sound of it.
  The kick of a live section is made again as in any soundcheck.
- An overdub that was undone on the night still shows.
- Loops of the same socket share its one chain, so two guitar loops together go through the same amp at the same moment.
- A section played with the BASS switch **on** has the bass chain to itself on the night; a guitar loop ticked under one goes to
  the electric's chain, which BASS has turned down.
- The BASS switch is taken as off at the start of a recording. If it was already down, the first loops can be marked wrong.
- The longest section is three minutes.

For developers: `src/LoopBlocks.*` (a set of pieces built on the message thread, only added up on the sound thread, first
thing after the soundcheck's own feed). The looper says where each loop was played (`Looper::SpanNote`, `takeSpans`); the
notes are kept in the recording's folder in `Loop blocks.txt`, lines `rate = N` and
`loop = track 1, overdub, from N, to N, anchor N, length N, bass 0, bar N, sockets 7 8` (`first` in place of `overdub` for the loop
itself; samples from the start of the recording), and since 30 Dec 2026 `moved = track 1, at N, before N, after N, length N` when the
loops are stopped and started again (or a return mode puts a loop elsewhere): a loop under a section after it plays moved by
`after - before` (`LoopBlocks::anchorAt`), as the looper had it. A ticked loop finished inside the section (even in part) is heard each turn from the place it was finished on, and not
while it was still being played (that is in the raw files already); one finished after the section is not played under it. **On Tom's disk: never rename the file or its words, only add.** The switch
presses, the pedal and the kicks of the section are made again every time round by `LoopReplay::setRegion`. Checks: the notes
are right to the sample (part `looper`), a block loops sample for sample as the raw file, a loop under a section is where it was
on the night, **and with nothing looping no sample changes** (part `recordings`), the orders (part `remote`).

## Mastering a recording again

Built 28 Dec 2026 (**not tried by Tom until he says so**). Every recording that writes the recording mix now also writes
**"Recording mix before mastering"**: the same stereo mix taken just before the recording mix's own chain (its EQ, compressors
and limiter). It costs about 1 GB an hour at 48 kHz. Because it is a plain stereo file with nothing to rebuild, it can be
played from any point, which the soundcheck (with its loops made again) can not.

Record, Recordings, a recording, **Remaster** (once called Master again) opens that file in the **master player** (`src/MasterPlayer.*`) and the
**Remaster window**: the whole screen, one stereo file, the meters (VU, peak, LUFS), the mastering chain's blocks in their
working order, its Order and its Level, **Spk** (the studio monitors' level) and **OUT 1+2**. There is no Balance and no Pan
there (Tom: those belong to the live recording mix, not to a finished file). **Exit** closes the player. It stands
in for the live recording mix exactly where the chain begins, so the chain's pages, meters and lamps work on it as they do on
a live mix, and it plays on the studio monitors (Studio goes on). The chain is the one general set-up: what is changed here
is what the next live recording gets.

The player bar turns amber and says MASTER:

| Control | What it does |
| --- | --- |
| The timeline | The file's waveform with its songs. Tap to play from there. Drag across to mark a section: it loops. |
| **Top**, **⏮** | The start of the file; the start of this song (again within three seconds: the song before). |
| **▶** / **❚❚** | Play, Pause. |
| **Loop** | The section (or the whole file) round and round. |
| **Clr** | Clears the section. |
| **● Rec** | Writes a new master: the section, or the whole file. It starts two seconds early so the compressors have settled, and stops by itself. The file is `Master <time>.wav` in the recording's folder, at the recordings' own rate; while it is written its name ends `(being written)`, so one a crash cut short never looks finished: such a file is never listed as a master, never picked for a client copy and refused if named (1 Jan 2027). |
| **✕** | Closes the player; Studio goes off. |

When a master is written the screen asks **Keep or Discard**. While the player is open a new recording, a soundcheck, a copy
to USB and the rate switch are refused: the recording mix is not the live mix then.

**What it can never do.** With the player closed and Studio off, not one sample of anything changes (checks). The original
files of a recording are never written to. A master made with nothing changed is the recording mix as it was recorded (a check).

## The Recordings tab

Every recording on the rig's drive, newest first, with its length, size and whether it is kept,
copied to USB and playable as a soundcheck.

| Button | What it does |
| --- | --- |
| **Play as a soundcheck** | See above. |
| **Keep** | A kept recording is never removed by the Clear buttons, and Delete refuses it. Tom's plan (20 Nov 2026) is one soundcheck recording per act kept for good. |
| **Delete this recording** | Asks first. Gone for good. |
| **Copy this one to the drive** / **Copy all that are not copied yet** | Copies into a folder called `GigRig recordings` on the USB drive chosen, then reads every file back and compares it. Only then is the recording marked "copied to USB". |
| **Clear the copied ones** | Deletes every recording that is copied and checked, except kept ones. |
| **Clear all but the kept ones** | Deletes every recording that is not kept, copied or not. |

**Which drives are offered.** On Windows, every drive except the one Windows is on, the one the
recordings are on, and a CD drive. Up to build 192 only drives Windows calls "removable" were
offered, and Windows calls a USB hard drive or SSD (and some USB sticks) an ordinary fixed
drive, so Tom's drive was not found (30 Nov 2026). A second drive inside the computer is
offered too, which does no harm. The report lists every drive the computer has and what
Windows calls it. On the rig computer (Linux) it is whatever the desktop has mounted under
`/media`.

Copying is refused while recording or while a soundcheck plays, and it asks first, because a
USB drive at work made the sound click on the laptop (20 Nov 2026). **Only copy when nobody is
listening.** A recording that is being recorded or played cannot be deleted or cleared.

Two small files in a recording's folder are the memory of this: `Keep.txt` and
`Copied to USB.txt`. Deleting either by hand undoes it.

## Tune vocal: pitch correction before a remix (28 Dec 2026)

A recording's raw vocal can be tuned, gently, before a remix: **Record**, **Recordings**, the recording, **Tune vocal**.
The tuning goes into a copy beside the raw file (`<raw name> tuned.wav`, exactly as long, in time), the raw file is
never written, and the virtual soundcheck plays the copy in that socket once **Use: Tuned** is on, so every loop of
the voice is built again from it. The whole guide: `docs/vocal-tune.md`. The recording's `Tuned vocals.txt` holds
the settings; its words are on Tom's disk.

## The Record screen, by job

Tidied 29 December 2026 (Tom: "I've already lost track of everything that I've built"; he said yes to every part of the
review page). **Not tried by Tom until he says so.** Only buttons moved and words changed: every button gives the order it
gave before, and nothing is heard differently.

- **The front page** has the Record button, then two groups in fixed colours. **Record setup** (red):
  **Channels** (each channel's Rec point), **Rec mix** (the client's stereo mix: Balance, Pan, the master chain) and
  **Files** (which files a recording writes, and the list of them; until that day the four switches and the list were on
  the front page). **Post production** (amber): **Recordings**.
- **A recording's page** has three groups. **Playback** (red): **Soundcheck** (was Virtual soundcheck) with its
  **Footwork** switch (was Replay footwork) beside it. **Post production** (amber), in the order the work is done:
  **1 Tune vocal**, **2 Remix**, **3 Remaster** (was Master again), **4 Client copy** (29 Dec 2026, "The client copy" below). **Manage** (grey): **Keep**, **Copy to USB**,
  **Delete**. The page's own **Stems** switch has gone: it is in Rec's pop-up, where it does its job.
- **One name for the chain:** the recording mix's row of effects is the **master chain** on every page; the Remix
  window's button to it says **Chain** (was Master).
- **The list** says what has been done to each recording: "vocal tuned" (a tuned copy is in use, state key `tuned`) and
  "2 masters".
- **Colours follow the mixer:** every channel on the Record screen (Channels, Balance, Pan, the Remix faders, and the vocals
  to pick from in Tune vocal) is drawn in its mixer channel's colour, and every effect in its slot's colour, so a colour
  changed on the Mixer screen changes here too.
- **Desk words and a fit for the board** (1 January 2027, Tom on the board's screen): the groups are named as a desk names
  them (Record setup, Post production; Playback, Post production, Manage) and the Record screen's buttons are a little
  shorter, so every Record page but the Rec mix's fits a 1024 x 600 screen with no scroll. No page bounces at its end any more
  (`main { overscroll-behavior: none }`): the wiggle Tom saw at the bottom.
- **The block list stands still** (the same evening, Tom: on the Rec mix the chips scrolled away with a long block's page):
  a chain's list down the left (the Rec mix, the Remaster window, the mixer's channel and output pages) keeps to the page's
  height and scrolls by itself when it is longer; a block picked there opens at the top of its page. Come into from
  anywhere else, such a page opens on its FIRST block (Balance on the Rec mix, Input on a channel); redrawn, or stepped to
  the next channel, it stays where it was (`GR.cameInto`, `GR.keepBlock` in `remote/core.js`).

## The client copy

Built 29 Dec 2026 (Tom's yes to "one button that takes a finished master, names it by song and date, and makes a small file
to send"). **Not tried by Tom until he says so.**

A master is a 24-bit WAV at the recordings' rate: right for you, too big to send. **4 Client copy** on a recording's page
(Post production) makes the same sound as an **MP3 at 320 kbps**, about 2.4 MB a minute, which plays on every phone and
computer. With one master it starts at once; with several it asks which. The Remaster window's Keep step also has
**Keep + client copy**, which keeps the master and makes its copy straight away.

- **The name** is "<song> - <date>.mp3", for example "Made-up tune two - 2026-12-29.mp3". The song is the songbook song
  (or looper song) that the master's section covers most of, from the night's own song times. A master of the whole
  recording is called "Whole recording - <date>" unless one song is nearly all of it. The date is the night's, not the day
  the copy was made. The song's title and the year are written inside the MP3 too.
- **Where it goes:** the same recording's folder, beside the master, so **Copy to USB** takes it with the rest. The file
  "Client copies.txt" there notes which master each copy came from (the page then says "Made: ..." under the button).
- **The master and every other file of the recording are never changed.** A copy that fails leaves nothing behind.
- **How:** the master is turned into 16 bits (with a little dither, as a CD is) and handed to the `lame` program, or
  `ffmpeg` where lame is not there, at the lowest priority there is. On the rig computer `linux/install.sh` installs lame.
  Where neither is on the computer (the laptop, or a rig computer not set up again since 29 Dec 2026) the copy is a 16-bit
  WAV, "<song> - <date> (CD quality).wav" (about 10 MB a minute), and the answer says why.
- **Refused** while anything is being recorded (a recording, a soundcheck's Rec or a master being written), in gig mode,
  and when the recording has no master yet. A recording whose copy is being made can not be deleted until it has finished.
- **The report:** a "CLIENT COPY:" part (how many were made since the app started, which program made the MP3, the last
  result).

For developers: `src/ClientCopy.*` (its own thread; the sound thread never comes near it), `AudioEngine::makeClientCopy`,
order `recs.client`, live `client`, the state's `masterList` for each recording. Checks: part `recordings`, "client copy".

**To Google Drive by itself:** once set up, every client copy and every finished master goes up to Google Drive when the rig is home on its own Wi-Fi and nothing is recording or playing back. See `docs/drive-upload.md`.

## Not built yet

- Listening to the recording mix on headphones before recording it (Tom, 28 Nov 2026: not needed).
- Pausing the sound outright during a USB copy (the earlier plan); this build refuses and warns instead.
- Starting a soundcheck with its loops at any point but a song's start (Listen plays from anywhere with the looper left out).
- The recorder holds 68 files at most (36 until 29 Dec 2026; 32 of them are for loop layers).

## For developers

| File | What it is |
| --- | --- |
| `src/MixRecorder.*` | The files. `write` (audio thread) only queues; a background thread writes. |
| `src/QueuedWriter.h` | The queue itself (18 Dec 2026): the sound thread copies into it and takes no lock; its own thread comes round every few milliseconds and writes the file. It stands where JUCE's `ThreadedWriter` stood, which took a lock and woke a thread at every write. Checked with two threads for real (part `race`). |
| `src/Mixer.*` | The tap points (`RecordPoint`), `MixRecordSetup`, the recording mix bus (`RecOut`, only worked on while `rec.wants (recSlotMix)` or the phone feed is live), `recordTracks`, `recordRoom`, `recordWithoutMixing` (mixer off), `recordingReportText`. The phone feed: `setPhone`, `setPhoneOutput`, `addPhone` (called by `AudioEngine` after `addOutputs`, never on a CQ). |
| `src/ScarlettPreamps.*` | `routeOutputs` pins the 18i16's S/PDIF output to PCM 9 and 10 for the phone feed; `phoneOutputFor` says which interface gets it. |
| `src/RecordingPanel.*` | The Recording tab. |
| `src/Soundcheck.*` | Virtual soundcheck. A reader thread fills a queue; `feed` (audio thread, first thing in `AudioEngine::processBlock`) swaps the sockets' inputs for it. |
| `src/RecordingLibrary.*` | The recordings on the drive: list, keep, delete, clear, copy to USB (its own thread). |
| `src/RecordingsPanel.*` | The Recordings tab. On the phone: the Record screen's Recordings pages, orders `check.*` and `recs.*`. |
| `src/LoopReplay.*` | Loops, kicks and switches in a soundcheck. `noteBlock` (audio thread) queues what the looper acted on and the kicks the pad started while recording, `noteSwitch` and `poll` (a hundred times a second) note effect switch presses and pedal moves, and the message thread writes `Looper presses.txt`; `pressesFor` hands the looper a soundcheck's presses with their samples (`Looper::setTimedPresses`) and the kick pad its kicks (`KickPad::hitNow`); `poll` presses the switches (`EffectsRack::takePedalNow`) and moves the pedal. |
| `src/LoopBlocks.*` | Loop blocks: a recorded loop, or a section with loops under it, looped through the effects and mixer as they are now. |
| `src/RecordingsSelfTest.cpp` | Their checks ("soundcheck:", "recordings:"); `GIGRIG_SELFTEST_ONLY=recordings` runs them alone. |
| `remote/screens.js` (`GR.screens.record`) | The Record screen. Orders `rec.start`, `rec.stop`, `rec.set`, and `mix.ch`, `mix.fx`, `mix.param` for the rest. |
| `src/MixerSelfTest.cpp`, `src/RemoteSelfTest.cpp` | The checks ("recording:", "recording mix:", "recorder:"). |

Saved words, never to be renamed: record points `none`, `raw`, `effects`, `looper`,
`processed`; channel keys `record`, `reclevel`, `recpan`; effect key `reclevel`; the sections
`[recording]` (`mainmix`, `mix`, `effects`, `soundcheck`, `level`) and `[recording processing]`. The file
name words `raw`, `after effects`, `after looper` are in recordings Tom already has. So are the
`soundcheck: <file> = socket <n>` lines of `About this recording.txt`, and the marker files
`Keep.txt` and `Copied to USB.txt`. So is `Looper presses.txt` and its lines (`rate =`, `start: song = ..., loops = none`,
`<sample>: switch <n> down|down double|down links|up|hold` (`links`, added 1 Dec 2026: a switch the effects took, only its combo fires), `<sample>: clear all`, `<sample>: song = <name>`,
`<sample>: kick <strength>`, `<sample>: effect switch <n> down|up`, `<sample>: pedal <position>`,
`switch at start: <n> chain <c> action <a> = on|off`, `pedal at start = <position>`).
