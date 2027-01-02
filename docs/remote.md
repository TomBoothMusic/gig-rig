# The remote screen: the rig on a phone or tablet

Built 27 November 2026. This is the control app from the design doc ("Tablet app design"),
built as a page that the rig app itself serves over the network. Nothing is installed on the
phone or tablet: you type an address into its browser. The same page works on a phone held
upright, a phone on its side, a tablet and a laptop.

**It starts switched off, and switched off nothing is open to the network** and the app runs
exactly as it did before. Switching it on does not touch the sound.

A demo that needs no rig at all is at the link in the design doc, and inside the page itself
(see "The demo" below).

Several pages were laid out afresh on 1 Jan 2027: see "The layouts Tom kept" under "The UI sweep" below.

## Switching it on

1. Put the phone or tablet on the same Wi-Fi (or the same network cable) as the computer that
   runs GigRig.
2. In GigRig click the **Remote screen** tab (the last one).
3. Tick **Let a phone or tablet on the same network control the rig**. The first time on Windows, a box may ask whether GigRig may use
   the network: click **Allow**.
4. The tab lists one or more addresses that look like `http://192.168.1.20:8080`. Type one
   into the phone's or tablet's browser, exactly as shown, the `http://` and the `:8080`
   included. The tab says "A phone, tablet or browser is connected" when it worked. If there
   is more than one, try the top one first.
5. To keep it handy: in the phone's browser menu choose **Add to Home screen**.

The tick is remembered, so it is on again the next time the app starts. Untick it to close the
door. If 8080 is taken by something else, change the port number on the tab.

### If the phone cannot open the page

Work down this list. Each step takes a minute.

1. **Does the page work on the computer itself?** On the Remote screen tab click **Open it on
   this computer**. If the page opens there, the app is fine and the trouble is between the
   phone and the computer.
2. **Is the phone on the same Wi-Fi as the computer?** The phone must be on Wi-Fi, not mobile
   data, and not on a "guest" network (guest networks keep devices apart on purpose). If the
   tab says **This computer is not on a network a phone can reach**, the computer itself is
   not on the Wi-Fi: join it and the address appears.
3. **Was the address typed in full?** `http://` at the front and `:8080` at the end. Without
   the `http://` some phones search the web for the number instead.
4. **On Windows, is the firewall in the way?** This is the usual cause when the phone sits
   loading for minutes and never shows anything. Press the Windows key, type
   `Allow an app through Windows Firewall` and open it. Click **Change settings**. Find
   **GigRig** in the list and tick both **Private** and **Public** on its row, then **OK**. If
   GigRig is not in the list: **Allow another app**, **Browse**, pick the GigRig program
   file, **Add**, then tick both boxes. Reload the page on the phone.
5. **Still nothing?** Click **Copy report** and paste it. Its "Remote screen" part lists the
   addresses offered and the ones left out.

Up to build 190 the tab also listed numbers that no phone can reach: ones starting `224.` or
`239.` (not a computer's address at all) and ones starting `169.254.` (a socket on the
computer with no network on it). Windows hands these to the app along with the real ones. The
app now leaves them out of the list and names them in the report instead.

**Away from home** the rig computer can make its own Wi-Fi so the tablet always reaches it, at the same address as at
home: `docs/rig-wifi.md` (13 Dec 2026). Its password and a join code are on the Rig screen's **Wi-Fi** card, on the rig's own
screen only.

**There is no password.** Anyone on the same network who knows the address can open the page
and move a fader. Use it on your own Wi-Fi or the rig's own network, never on a venue's guest
Wi-Fi. (A password is on the "Not built yet" list.)

**Timing-critical presses belong on the foot switches.** A tap on a phone travels over Wi-Fi
and can arrive a few hundredths of a second late, and late by a different amount each time.
The on-screen switches are for setting up, trying layouts and the odd press, not for
recording loops in time at a gig.

## The screens

On a phone or tablet the **right-hand edge of a screen is a strip to scroll by** (it is
the colour of the background). No slider or fader reaches into it, so a thumb there always scrolls and never moves a level.
Since 21 Dec 2026 (Tom's look round) it is only where it is needed (`GR.fitStrip` in `remote/core.js`): the Looper, Switches,
Build and the mixer's faders have it only while the page scrolls (on a phone on its side; on a tablet and an upright phone they
fit, and the strip only took room); Effects' pedalboard and its Order, Drive and Amp pages, and Record's own pages (not the
recording mix) never have it, since nothing there can be moved by a thumb that scrolls; every other screen (each effect's and
channel's own page, the recording mix, Tools, Rig) keeps it. A new screen chooses with the class `strip-fit` or `strip-none`
on its root, or neither to keep the strip. `tools/screen_shots.js` photographs every screen on a phone and a tablet both ways and
lists what overlaps, what is cut off and whether each page scrolls and has the strip: run it before and after a layout change.
A switch shows its new place the moment it is pressed, and the Rig screen's Keep loops, Wake and Day, Night, Saver follow the rig's
live news (7 Dec 2026; before, they did the job and did not move until the page was opened again).
A screen stays where it was scrolled to when a button on it is pressed: the page puts the place back last, after the live
lines are filled in (7 Dec 2026; before, the Tools screen crept down a little at each press).

The nine buttons along the bottom (down the left side when a phone is on its side, and as big
coloured tiles down the left on a tablet on its side and on the board's own screen; see "The
board's screen" below). Each screen has its own colour, on its button and along the top bar:
Looper green, Songs orange, Switches lime (12 Dec 2026), Build pink, Effects purple, Mixer blue, Record red, Tools teal, Rig grey.

| Screen | What it does |
| --- | --- |
| **Looper** | The six tracks (colour and word for what each is doing, how far through its loop, how many lanes, an UNDONE mark), and the footswitches: the RC-600's nine plus CTL3 and CTL4, or the board's 17 in three rows (the **RC-600**/**Board** chips, which pick Board by themselves once the board's controller has been heard). Touching a switch is the same as a foot on the real one, hold and double-press included. Each switch says what it does in the song's layout and in the bank that is showing. What the effects do with a switch is in purple, close to the size of the looper's white words (since 14 Dec 2026; only a long one steps down a size, `GR.fxTextSize`). **Clear all loops** asks first. |
| **Songs** | The same list as the Songs tab. Tap a song to load it (it asks first if loops are running). **Save sounds to song** and **Reload sounds** do what **Keep these sounds for this song** and **Put the song's sounds back** do on the Songs tab, and **New song** adds one. |
| **Switches** | Every foot switch's job in one place, the looper's and the effects' together (12 Dec 2026). See "The Switches screen" below. |
| **Build** | The looper arrangement builder. See the next part. |
| **Effects** | A pedalboard for each of the four chains. Every effect is a small drawing of a pedal, a rack unit or an amp, joined by a line that runs from IN to OUT in the order the sound meets them, snaking back along the next row. A lit lamp means the effect is on. Tap a drawing and the screen becomes that effect's own page: its on switch, its settings, **◂ Move**, **Move ▸** (earlier and later in the chain) and **Remove** (its settings travel with it), and two arrows to step to the effect before or after it. **‹ Pedalboard** goes back. Since 1 Jan 2027 the on switch, Move and Remove are in the page's top line. **Add effect** lists every effect the rig has, by kind, puts the one you tap on the end of the chain and opens its page. **Presets** opens a sheet to load a preset onto the chain, **Save as** a new preset, and **Update** (saves the chain's changes back into the preset or presets it was made from, exactly as **Update its presets** on the Effects tab does). A preset saved here joins the laptop's own preset list within a second. |
| **Mixer** | Faders only, in three banks chosen by the tabs along the top: **Inputs** (the channels, and at their end the Bluetooth fader **BT** where the phone's sound can be played; it is drawn after the last channel of the last Inputs tab and never counted among the faders that make the tabs, so **+ Ch** still shows and Bluetooth never gets a tab of its own), **FX** (the reverbs and delays: the effect slots in use, with **+ FX** to add a spare one; on an upright phone one tab that turns its page past five faders) and **Outputs**. Before them come your own banks if you have made any (5 Dec 2026): **Banks** in the row above the faders makes, changes and removes them, each a name and up to eight faders of any kind in your order (channels, returns, outputs, Bluetooth), saved with the act; the screen opens on the first (`docs/mixer.md`, "Your own fader banks"). **Custom**, at the right end of the tabs, swaps between your banks and the standard three. **Mute in** silences every input for a set break and turns red while it does; a red **INPUTS MUTED** chip then shows at the top of every screen, and a tap on it brings them back (`docs/mixer.md`, "Mute inputs"). Every fader is the same width in every bank and nothing scrolls sideways. An upright phone shows five faders to a bank, so there the inputs take two tabs (**In 1-5** and **In 6-8**), and since 11 Dec 2026 the outputs too (**Out 1-5**, which starts with the FOH fader, and **Out 6-8**), and the faders run most of the height of the screen. Each strip is tinted with its sound's colour: red for the vocal, yellow for the acoustic, blue for the electric, orange for the bass (a channel takes the colour of the effects chain on its input socket), and the same colours mark the chains on the Effects screen. On Inputs the row of buttons above the faders chooses what they send to: the main mix, a monitor, or one of the four effects. Drag a fader from anywhere on it (it never jumps to your finger). Tap a fader to pick it, then the Adjust knob moves it by 1 dB a click, 0.1 dB with Fine (see "The board's screen" below). The four step buttons that stood in for the knob under the faders were taken off on 23 Dec 2026 (Tom: the faders get that height); the top bar's **Adj** box names the picked fader and its level. **Open** on a fader leaves the faders for that channel's own page: its signal chain runs down the left as small pictures, top to bottom in the order the sound meets them (Input, each block of processing, Sends), and the one you tap fills the rest of the screen. A green dot on a picture means that block is on. The two arrows step to the next channel and stay on the same block. **‹ Faders** goes back. **Presets** (at the right end of the row of send choices, with the act and venue loaded under it, so the faders get the height; 3 Dec 2026) loads an act or a monitor set-up, and saves each one: **Save** over the one that is loaded, or **Save as** under a name you type. Its **Venues** button opens the Venue page (4 Dec 2026): one big row for each venue with **Load** (or **Last time** and **Saved** where the last night there ended with changes not saved), **Save**, **New venue**, and **Room EQ** and **Limiter** to jump to the main output's EQ (full screen) and limiter; `docs/mixer.md`, "What an act and a venue recall". On a phone on its side **Presets** is in the top row, and **Banks**, **Mute in** and **Mixer off** are under **More** (1 Jan 2027). A channel's **Input** page has **Name** (saved with the act) and **Song name** (for the loaded song alone). If the mixer is off the screen says so and offers to switch it on. |
| **Record** | One big **Record** button with the time, a meter and how many hours fit on the drive. Under it, two big buttons that each open a page: **Channels** (tap a channel, then tap where it is recorded; channels that are switched off, such as the duo partner's on a solo night, are listed underneath, and a tap switches one on; a channel's own page has **Switch this channel off**) and **Rec mix** (the recording mix, laid out like a mixer channel's page: its balance as upright faders, its pans as faders lying on their side, its EQ, bus compressor and limiter, and its level as one big knob that the Adjust knob turns as soon as the page opens; two quick taps on any of them, or **Reset**, puts it back). A third, **Recordings**, lists what is on the drive: tap one to play it back as a virtual soundcheck, keep it, copy it to USB or delete it, and at the bottom copy or clear all of them. Then the mixes to write and the list of files Record will make. What is recorded is locked while it records; the recording mix is not. `docs/recording.md` explains every choice. |
| **Tools** | One card at a time, picked on chips along the top (1 Jan 2027). **Tuner**: on and off, a small note and needle, what goes silent while tuning (the guitars, the whole main mix or nothing), which channels are guitars, which input it listens to and what A is (`docs/tuner.md`). While the tuner is on, the **full-screen strobe** lies over every screen (Done switches the tuner off, Options comes here). **Break music**: choose a mix, Play, Restart, Stop, Fade up, Fade down, its level, the fade times and what counts as starting to play (`docs/break-music.md`). **ENC 5** (the venue knob): Turn left, Turn right, Push and Hold, with the line the board's screen would show. |
| **Rig** | A front page with the check, Shut down, Gig mode, the health list and a button for each other card's own page (1 Jan 2027). **Start-up check** (a big button coloured by the worst line, opening the page below), the **health list** (one line each for audio, inputs heard, the song loaded, DSP, late blocks, pedal, disk space, backup, a restore and the lock, green, amber or red: `src/Health.*`, live `health` and `worst`), the **Backup** card (back up to a USB drive or this computer, put one back: see `docs/backup.md`), whether audio is running, **Notes** (Tom's words for a later Claude, kept in `Documents/GigRig/Notes for Claude.txt` and put at the end of the report), the warnings, and **Copy report**: the same text as the Copy report button in the app. |

The dot at the top left is green when the page is talking to the rig and audio is running,
amber when the rig has no audio device open, red when the rig has stopped answering (the page
says so in a red bar and carries on by itself when the rig comes back).

Whatever is changed on the page shows in the app's own tabs, and the other way round. **Several
screens can be open at once**: the board's own, a tablet, a phone and the laptop's browser all
use the one address. Each browser keeps up to six connections to the rig open; the rig answers
96 at once (24 until 7 Dec 2026, which a tablet, a laptop with a few tabs and a phone together
could fill, and the next device was then turned away) and lets quiet ones go sooner as it
fills. The report's Remote screen part says how many are open, the most there have been, and
how many were turned away: if a device will not load the page, copy the report and look there
first. Turned away 0 means the rig never refused it, and the Wi-Fi is the place to look.

## Building a looper layout

Until this build a song's looper layout (which switch does what, what each track records)
could only be one copied from the RC-600. The **Build** screen makes and changes them.

It works on a **draft**. Nothing reaches the looper or the disk until you press a button. A bar
along the top of every builder page shows the song, whether the draft is saved, and:

- **Try** puts the draft on the looper so you can play it. Nothing is saved. Loops that are
  running are cleared (it asks first). While a layout is on trial the button reads **Stop trying**.
- **Save** writes the layout into the song's file.
- **⋯** (More) holds the rest: **Save as new song** (a new song with this layout and the sounds
  loaded now), **Copy from song** (any song's layout into the draft), **Start blank** (no inputs,
  no links, switches 1 to 6 empty; 7, 8 and 9 as on the RC-600 in both banks: Bank, Undo on the
  current track, All start/stop), **Undo my changes**, **Back to built-in layout** (takes the
  song's own layout out of its file again) and the song file lines.

Since 30 Nov 2026 (Tom's rule: many pages with few, big controls) the builder is a home page
that leads to one page per track and one page per switch, and every choice is a big button.
Colour by place (Tom, 1 Dec 2026: he finds his way by how a page looks): each track keeps one
colour everywhere (T1 red, T2 orange, T3 yellow, T4 green, T5 blue, T6 violet), each input
wears its mixer chain's colour, and Switches (pink), Links (teal) and Song (the Songs list's orange) each tint
their own pages. Tints, not solid colours, until a button is picked.

| Page | What you set |
| --- | --- |
| **Home** | Six track tiles (T1 to T6: what each records, its length and lanes) and three big buttons: Switches (opens the Switches screen, since 12 Dec 2026), Links, Song. A track that no switch or link reaches is drawn quiet and says **Unused**, so a one-track song reads as one track. |
| **Track** (tap a tile) | **In**: the inputs it records (Vocal, Acoustic, Stomp, Bass, Electric, and since 14 Dec 2026 every other mixer input by its channel name, such as the duo partner's vocal: see "Any input by its channel name" below). **Length**: Free or a number of bars. **Restart**: In place, Bar 1 or 1st note. **Stop**: Now or Loop end. **Level** (100 = as played). Underneath: which switches use the track. ◂ ▸ step to the next track. |
| **Switches**, **Switch** | Moved to the Switches screen on 12 Dec 2026 (below): the looper's job on each switch is set there, with the same picks and the same draft as here. A looper change made there is on this screen's draft too. |
| **Links** | Something a track does by itself when another track records or plays: "T1 plays → T3 Rec/Play". **+ Add**, or tap one to change or remove it. |
| **Links: Combos** | One press that does several things (Tom's RC-600 trick): **+ New combo** picks a switch, spare ones first (None, Bank, a CTL), and opens its page on the Switches screen with a first action to set. Any switch works: its own action stays and the combo comes on top. Use it where a track must start recording the moment another starts to play, but only at that point in the song. These are the same "also on this press" actions as on the switch's own page; the looper has always fired them on every press of that switch. A switch that also has an FX job (from the song's sounds) does the FX job and the combo; only its own looper action stays away, as before (fixed 1 Dec 2026: until build 222 the combo did nothing on such a switch). |
| **Song** | **Beats / bar**, **After Rec** (Play or Dub), **Rec start** (Bar: a new track waits for the bar; Now), **Tempo**: the first loop always sets the exact tempo; this only tells the looper how many bars that loop was. **Free**: it is taken as 1, 2, 4 or 8 bars, whichever lands between 80 and 160 BPM. **Guide**: about how fast the song goes, kept with the song, for a very slow or very fast song that Free would count at double or half speed. Type the BPM, step it, or press **Tap** in time (two taps are enough, four are steadier). The button said Saved until 6 Dec 2026. |

**Lanes.** A track that records sources from different sockets keeps them apart: each gets
its own lane, loops side by side with the others, and comes back on its own mixer channel.
The builder shows how many lanes each track has. A track keeps up to three; with more sockets
than that, the last ones share the last lane.

**Left out on purpose** (Tom, 27 Nov 2026): reverse, one-shot, fades, replace overdub and half
speed. A layout from the RC-600 that already fades keeps its fade; the builder does not offer
to add one.

A layout and its extra actions can hold 16 links in all, as on the RC-600.

### Any input by its channel name (14 Dec 2026)

Tom's ask: a loop of the duo partner's vocal or instrument, now and then. A track's **In** lists Tom's own five, then every
other mixer input of the act loaded now, one per socket, named as its channel strip is (the song's name for it if the song has
one, else the act's: "Bianca vocal"). Tom's own five take their channel's name too ("Tom Vox"), unless two of them share a
socket (acoustic and stomp on the CQ), when they keep the words Vocal, Acoustic and so on. A channel switched off in the act is dimmed with **Off**; it can still be picked.

**A track keeps such an input by its socket number, never by the name** (song file word `socket N`; in the looper a bit per
socket after the RC-600's own, `rcSocketBit` in `src/Looper.h`). So renaming a channel changes only the label, and a layout
built with one duo partner works with the next if their vocal is on the same socket. An act with no channel on that socket
leaves the layout alone: the page shows the socket dimmed by its In name with **Not in act**, and the track records silence
there. The state's `sources` gives each of the five `own` true (and a `label` when named by its channel), and each other input `bit`, `name` (`socket N`), `label`, `socket`, `channel` and `off`; the
page adds a held socket no channel is on (`GR.loopSources` in `remote/screens.js`). Each socket is its own lane, as always
(three at most; more share the last). Checks: part `remote` (names and renaming) and the looper's own (lane, sound, words).

### What it writes in the song file

A saved layout is plain lines in the song's file (`Documents/GigRig/Songs`, see
[songs.md](songs.md)), so it can be read and fixed by hand:

```
looper beats = 4
looper order = record play overdub
looper new track = waits for the bar
looper track 1 = acoustic + stomp / free / in place / stops at once / level 100
looper track 2 = bass / 4 bars / from its first bar / stops at the end of its loop / level 96
looper switch 1.1 = track 1 / record play, hold undo
looper switch 1.9 = all start stop
looper link = switch 1.3 / track 1 / play stop
looper link = track 1 plays / track 3 / record play
```

| Line | Meaning |
| --- | --- |
| `looper beats = 4` | Beats in a bar, 1 to 16. |
| `looper order = record play overdub` | After recording a track plays. `record overdub play` makes it overdub first. |
| `looper new track = waits for the bar` | Or `starts at once`. |
| `looper track 1 = sources / length / comes back / stops / level` | Sources: `vocal`, `acoustic`, `stomp`, `bass`, `electric`, and since 14 Dec 2026 `socket 1` to `socket 16` (any other socket of the rig by its number, the CQ's numbering that acts use), joined with `+`, or `nothing`. Length: `free` or `4 bars`. Comes back: `in place`, `from its first bar`, `from its first note`. Stops: `stops at once`, `stops at the end of its loop` (and `fades out`, kept for old layouts). Level: `level 0` to `level 200`. |
| `looper switch 1.3 = track 1 / record play, hold undo` | Bank 1, switch 3. The track is `track 1` to `track 6` or `current track`. The actions are the ones in the builder's list, in these words: `record play`, `record play, hold undo`, `record play, hold undo, double stop`, `record play, hold undo or clear, double stop`, `play stop`, `play stop, hold undo`, `play stop, hold undo or clear`, `stop`, `stop, hold clear`, `stop, double clear`, `clear`, `undo redo`. With no track: `all start stop`, `all start stop, hold clear all`, `all start stop, double clear all`, `clear all`, `bank`, `nothing`. |
| `looper link = switch 1.3 / track 1 / play stop` | An extra action on a press. `switch CTL3` and `switch CTL4` work in both banks, as do the board's own (2 Dec 2026): `switch TUNER`, `switch TAP`, `switch FX B` to `switch FX E`. |
| `looper link = track 1 plays / track 3 / record play` | A link between tracks: `track 1 plays` or `track 1 records`, then the track and what it does (`record play`, `play stop`, `stop`, `clear`, `undo redo`), or `all start stop`. |
| `looper links = none` | The layout has no links. |
| `rc 201`, `rc 15 134` | Something from the RC-600 that the words cannot say, kept as its RC-600 number so nothing is lost. |

A song with these lines uses them in place of the built-in layout it would otherwise borrow.
A line the rig cannot use is reported on the Songs tab and changes nothing.

**These words are saved on Tom's disk: never rename one, only add.**

**Going back to an older build:** a build from before 27 Nov 2026 does not know the `looper`
lines. It reports them as lines it could not use and plays the song with its built-in layout.
Nothing is lost; the lines work again on a newer build.

## The tablet app (20 Dec 2026)

The page can be installed on the tablet as an app that opens full screen, and opens the demo with a DEMO bar when
the rig can not be reached. Everything about it is in `docs/tablet-app.md`.

## The demo

The page has a demo inside it: a pretend rig kept in the page, for trying the screens with no
rig and no risk. It runs when the page is opened from the published demo link, or by adding
`#demo` to the rig's address (`http://192.168.1.20:8080/#demo`). An orange **DEMO** mark shows
at the top.

- The songs, sounds and mixer are a copy of Tom's laptop set-up, taken from the real app.
- The looper is a simple stand-in. It follows the switches closely enough to try a layout
  (the first loop sets the bar, a new track waits for the bar, one recording at a time, holds
  and double presses, links, banks). The loops are pretend and the meters are made up.
  **Never judge timing from the demo.**
- Loading a preset or a mixer set-up only says what would happen. Everything else can be
  changed, built, tried and saved, and is forgotten when the demo starts again (Rig screen).

## In the report

The Copy report text has a "Remote screen" part: on or off, the port, the addresses, any
numbers left out of that list because no phone can reach them, how many requests were
answered, how many commands were carried out, and when a page last asked.

## The page turner (3 Dec 2026)

The state gained `pages` (the page turner's settings: `on`, `output`, `outputs`, `kind`, `channel`,
`first`, `songs`, and `messages`, the four messages in words) and the live part gained `pages`
(`line`, its status in words; `board`, true while the rig's own page turner is answering; `mode`,
1 to 3 or 0 when not known; `tablet`, true while next and previous song go to Songbook Pro;
`last`, what the last turn came to). The card is on the Tools screen. Guide: `docs/page-turner.md`.

## What the second phase added (27 Nov 2026)

The state gained `fxCatalogue` (every effect that can be added: `id`, `name`, `group`),
`fxMaxSlots`, `breakMusic` and `tuner`; the live part gained `breakMusic` (playing, up, how far
through the fade, the status line, the knob's line) and `tuner` (on, heard, the note, cents,
Hz, the socket). `fxCatalogue` and `fxMaxSlots` sit at the top of the state, not inside
`effects`, because a song's sounds replace `effects` whole.

Since 5 Dec 2026 the state has `bt` (the Bluetooth fader: `can`, `on`, `level`, `minLevel`,
`maxLevel`) and the live part `bt` (`on`, `peak`); `docs/break-music.md`, "Bluetooth on its own fader".

**28 Nov 2026, the strobe tuner:** the state's `tuner` gained `silence`, `monitors`, `fullScreen` and
`channels` (every mixer channel that is on: `name`, `silent`); the live `tuner` gained `strobing`
and `strength`. The page's strobe (`GR.strobe` in `remote/screens.js`, called from the live tick
in `core.js`) moves its bands by the cents and Hz in the live part.

**30 Nov 2026, the tuner's figure:** the live `tuner` gained `whole` (the cents to show: whole,
steadied), `inTune` and `rate` (how fast the strobe's coarse row moves, in bands a second). The
page shows these and no longer works them out from `cents`, so the phone and the rig's own
screen always agree. The in-tune window and the strobe speed are set on the laptop only
(Tuner, Options); they are not in the state, so the demo data did not change.

The state never holds a folder path or anything else from the computer's own disk layout: the
demo's data is a copy of a real state and is committed to a repository that may be public.

When the state gains a part and the self-test says the demo lacks it, and the machine at hand
does not have Tom's songs, run a throwaway app and top the demo's data up instead of capturing
it again (a capture would replace Tom's songs with whatever that machine has):

```
HOME=/some/empty/folder GIGRIG_REMOTE=8080 xvfb-run -a build/GigRig_artefacts/Release/GigRig &
python3 tools/remote_demo.py top-up http://127.0.0.1:8080
```

It keeps everything `remote/demo-data.js` has, adds only the parts it lacks, and describes
every effect in `fxCatalogue` so the demo can add any of them. Where the app now describes
an effect differently from the demo's copy (a setting gained, a range widened), it replaces that
description too.

**Top-ups never bring Tom's own set-up forward** (1 Jan 2027, Tom saw the Bass9 alone in the demo's Bass chain while the rig
had chord bass, Split, three amps and Join): chains, songs, presets and acts stay as they were captured. So now and then capture
again from a copy of the rig's own files, never from the rig itself (the capture loads every song, and the app runs one at a time):

1. On the rig, copy `~/Documents/GigRig/Songs`, `Effect presets` and `Mixer` (without any `Deleted`, `Last time`, `Before ...` or
   `Not used ...` folders), the names of the files in `Amp models` and its `Cabs.txt`, and `~/.config/GigRig/effects-rack.txt` and
   `mixer.txt`. Never `Gear names.txt`, `Gear logos`, the songbook or recordings.
2. **Mask before anything reaches the repository** (it is public): the duo partners' names (Partner B, Partner D, Partner N) and
   every maker's name or model number in an amp capture, a cab file or a preset name (`British stack - Gain 12`, `Bass - Rock head
   Gain 3`, `Speaker 4x12` and so on), in file contents and file names alike, so songs still find their presets.
3. Put them in an empty home (`Documents/GigRig/...` and `.config/GigRig/...`); give every amp file named in the list a stand-in
   `.nam` (any capture from the project files; the demo plays no sound) and every cab a stand-in `.wav`.
4. `HOME=<that home> GIGRIG_REMOTE=8080 xvfb-run -a build/GigRig_artefacts/Release/GigRig &`, then `capture` and then `top-up`
   (the top-up describes every effect the Add list offers), and check the file for the names of step 2 before committing.

## Pages inside a screen (28 Nov 2026)

Tom's rule for the final screens: many pages with few, big controls are better than one crowded
screen that scrolls, as long as the way in and the way back are obvious. The first step toward
that is in the Mixer and Effects screens. It changes only what the page shows: it uses the same
orders as before, and nothing about the sound.

- **Mixer.** The faders are a page of their own, in three banks (Inputs, Effects, Outputs) like
  the CQ12T's tabs. **Open** on a fader goes to that channel's page, which has the signal chain
  down the left and one block at a time on the right.
- **Effects.** The chain is a pedalboard picture, and each effect has its own page. It looks
  different from a mixer channel on purpose, so nobody mistakes one for the other.
- **One colour for one sound.** `chainColours` in `remote/screens.js` holds Tom's chain colours, the same ones planned for the foot switch screens. `tint` sets `--chain` on a strip, a page or the pedalboard and the last rules of `remote/app.css` paint it. The stomp is purple and the duo partner green (Tom's choice, 28 Nov 2026).
- **The drawings.** On the pedalboard each effect is a small drawing (`pedalLook` in
  `remote/screens.js`). Its own page shows it as a full face, drawn like the gear it copies (see
  "The gear faces" below).
- **The picked fader.** The buttons under the faders and the arrow keys stand in for the board's
  Adjust knob (ENC 6), which will turn whichever fader was last touched.
- **Rearrange** (3 Dec 2026, `docs/mixer.md` "Rearranging a channel"). A channel's page has
  **Order** at the top right: its blocks as big rows, moved like the Effects Order page (tap one,
  tap its new place), with Input fixed first and the loops, fader and sends fixed last. The rail
  down the left of a channel's page follows the channel's `order`, and the block picked is
  remembered by name, so stepping to a channel in another order stays on the same block.
  (`mixOrderPage`, `GR.ui.mixPage.order`, `GR.ui.mixMoving`.)
- **Faders in place of sliders lying down** (8 Dec 2026, Tom: "we might as well make them faders").
  A setting outside a gear face is an upright desk fader with its buttons in a column beside it
  (`GR.valueFader` in `remote/core.js`, rows `.fader-row` and `.fader-side` in `remote/app.css`):
  the break music's Level, fade times and Thresh (Tools), the screens' brightness (Rig), an
  output's Level, an in-ear channel's own reverb, and a looper track's Level in Build. Same
  orders, same values; dragged with the fine adjust, two quick taps put one back, and the Adjust
  knob turns the one last touched. Still lying down on purpose: pans (the thing itself moves
  sideways) and an effect that has no face of its own. A new setting on a card uses
  `GR.valueFader`, not `GR.param`.
- **The console look** (3 Dec 2026, Tom: "resemble an old ... console fader section"). Every fader
  (`GR.fader`: the mixer's strips and a channel's send faders) is drawn like a large-format analog
  desk: a dark cap with a line across it in the colour of the place or the sound (`--cap`, from
  `--view` or `--chain`), a recessed slot with dB marks beside it (`GR.faderMarks`, numbers on
  `GR.faderNumbers`, placed by `GR.faderPos`, so they always match where the fader sits), the
  name on a paper scribble strip tinted with the same colour, LED-segment meters and a dark
  readout. Tom then said it may look exactly like a classic British desk as long as no maker's
  name is on it, so each fader sits on a blue-grey metal plate with white printed marks and two
  screws, and the Mixer screen's labels use an old-school condensed typeface, its buttons in
  capitals (same words as before). The typeface is Barlow Condensed Bold (SIL Open Font Licence),
  the footswitch screens' letters, packed into `remote/desk-font.css` by `tools/make_desk_font.py`
  (never edit that file by hand), so the page still needs no internet. It is looks only (the
  block "the console look" in `remote/app.css`): the faders drag, pick and turn with the Adjust
  knob as before. An upright phone's narrow strips keep the marks but drop their numbers.
- For a developer: a page is kept in `GR.ui.mixPage` (`{ kind: 'ch' | 'fx' | 'out', i }`) or
  `GR.ui.fxPage` (`{ c, i }`), and `chainPage`, `blockItem` and `pageHead` in `remote/screens.js`
  build one. A new kind of page should start with `pageHead` so the way back is always in the
  same place.

## The Effects screen's pages (1 Dec 2026)

Tom's ask after the big-button looper builder: "something similar in the effects", with the same
rule (many pages, few big buttons, short labels) and each page in its chain's colour from the mixer
as a soft tint. Under the pedalboard are the ways in (`remote/fxpages.js`):

- **Order.** One big row per effect, in chain order. Tap one (it says **Moving**), then tap its new
  place (the rows say **▲ Here** or **▼ Here**); tap it again to put it back. The lamp beside each
  row switches it on or off, **Edit** opens its own page. Its settings travel with it (`fx.move`).
- **Drive.** The chain's drives as big on/off buttons (a boost and a drive side by side), a way to
  each one's knobs, and the drive **Preset**: one tap swaps the drive preset (`fx.swap`) and every
  other effect in the chain keeps its knobs. The boost stays as it was, on or off (Tom, 1 Dec 2026:
  only for a swap by hand; a song still loads its drive exactly as saved). A chain whose drives sit inside one preset (an older
  electric preset) gets one tap to rebuild it as **Electric Base 1** + a drive preset, after which
  swaps are one tap. A chain with no drive can **Add drive**. **Update preset** saves the knobs
  turned back into the presets, **Keep for song** keeps the whole chain (which drive included) for
  the song.
- **Amp** (added 1 Dec 2026, Tom: tapping the amp gave no way to choose the model, so a new song's
  chain could only get the clean amp by copying it from another song). Shown when the chain has an
  amp. One big button per amp model in the models folder (`fxAmps` in the state: **Clean**,
  **Break Up**, **Driven**, with **Dream 65** under each); one tap plays it at once (`fx.text`,
  `key` `model`), fading across with no click. The same buttons sit under the knobs on the amp's own
  page, so tapping the amp on the pedalboard shows them too. **Keep for song** keeps it for the song
  (the song file's `model` setting, as the laptop's Model box writes it); **Update preset** writes
  it into the chain's presets.
- **Switches.** Opens the Switches screen (12 Dec 2026, below), where each switch's effect job is set beside its
  looper job. Until then the Effects screen had its own Switches pages with the same picks.
- The **Order** and **Amp** pages and the pedalboard were laid out afresh on 1 Jan 2027 ("The layouts Tom kept", below).
- **Looper: On / Off** (3 Dec 2026, Tom's band-gig idea; `song.looper`, docs/songs.md "Looper off"), now on the
  Switches screen's **⋯**: off clears every loop and saves `use looper = no` in the song. Then no looper job can be
  set and none waits under any switch. The Looper and Build screens show a **Looper off** card with **Looper on**,
  the Songs list tags the song **no looper**, and the Songs screen's loaded card has the same button.

The tiles follow the rig's own list of switches (`switches` in the state), so when the board's 17
switches arrive the page grows with them. The demo makes switch rows from the words the captured
data has, and drive presets from their names (it has no preset files).

## The Switches screen (12 Dec 2026)

Tom, 12 Dec 2026: giving switches their jobs meant going in and out of Build (looper jobs) and Effects (effect
jobs). The **Switches** screen (`remote/switches.js`) puts both in one place. It adds no order and changes nothing
in the rig: its looper half is the Build screen's draft (`GR.loopKit` in `builder.js`), its effects half the
effect switch rows (`GR.fxSwKit` in `fxpages.js`), with their orders (`layout.try`, `layout.save`, `fx.switches`,
`fx.keepSwitches`, `fx.forgetSwitches`, `song.looper`).

- **The board.** Every switch as it sits (the board's three rows, or the RC-600's eleven: **RC-600** / **Board**),
  coloured by its job: the track's colour for a looper job, the chain's for an effect job, grey for Tuner, Tap and
  Page, dim for **Free**. A small **FX** or **LOOP** in the corner says which (not on a phone). Under the job: a hold
  or double press, and the first two extra actions (**+ T2 Stop**). **Bank 1** / **Bank 2** show each bank's
  jobs. Since 27 Dec 2026 effect jobs can differ too: in Bank 2 a switch's page has **Bank 2 FX: Same as B1 / Own**, and
  an effect job changed in Bank 2 becomes that switch's own (docs/songs.md, "FX switches in Bank 2"). A looper combo on
  CTL3, CTL4, SW 8, SW 9 or FX B to E is the same in both banks. Step on a switch
  (**Feet: Pick**) or tap its tile for its page.
- **A switch's page.** **Job** first, as three big buttons: **Looper**, **FX**, and **Free** (or the switch's own job,
  **Tuner** or **Tap**, on SW 8 and SW 9, which have no looper job of their own). Under it, the picks for that job:
  for the looper **Does**, **Hold / 2x** and **Track** (on a switch with no looper number of its own, a CTL or FX B to E,
  the looper job is its first combo: **Track** and **Does**); for the effects **Does**, **Chain** and **FX**, as on
  the old Effects pages. **Also** lists everything else the press does (**Looper: T2 Stop**, **FX: Electric Delay**);
  **+ Add** adds a looper action, or with an effect job asks **FX** or **Looper**. ◂ ▸ step along the switches.
  On the board and a tablet on its side this page is two columns (1 Jan 2027, "The layouts Tom kept", below).
- **One job each** (Tom, 1 Dec 2026): a switch with an effect job is never heard by the looper, so picking **FX**
  leaves its looper job waiting (the page says which; picking **Looper** brings it back) and picking **Looper** takes
  its effect rows off. **Free** takes both off. A looper combo fires on any switch, whatever its job.
- **Live at once.** An effect job works the moment it is picked, as before. A looper job is tried on the looper at
  once too (`layout.try`), but only while no loop is recorded, because trying a layout clears the loops; with loops
  going the bar says **Looper jobs wait for Try** and **Try** asks first. **Feet: Play** lets the feet work as on stage
  to hear a change.
- **The bar.** The song, **Saved** or **Changed, not saved**, **Save** (writes both halves into the song: the effect
  rows first with `fx.keepSwitches`, then the layout with `layout.save`, because saving a layout that was not tried
  loads the song again), and **⋯**: **FX jobs as default**, **FX jobs: use default**, **Undo looper changes** and
  **Looper: On / Off**.

### The board look (26 Dec 2026)

Tom's idea, from his mock-ups of 26 December: on the **Looper** and **Switches** screens each of the board's eighteen switches
is drawn the way the finished board has it. A small square screen in a black frame and a round metal footswitch under it
(since 27 Dec 2026 without the engraved SW number: Tom reads the screens from a metre back, so the room went to them), all on a dark plate, in three straight rows. The whole switch is one
thing to tap: the screen, the number or the footswitch.

The small screens show **exactly what the board's own switch screens show**: the rig draws each switch's picture with the
same code it uses for the board's controller (the colours, the track's lane pictures, the gear pictures and Tom's own gear
names) and hands it to the page. So the page and the board can never disagree, and a new picture or colour on the switch
screens reaches the page by itself. A recording track flashes on the page as it does on the board.

On the Switches screen what a hold does ("Hold: Undo") sits under the screen; the LOOP and FX tags are left out (Tom: the
small screen already says what the switch does). The RC-600's layout (only while one is plugged in) and the Build screen keep their plain tiles.

On the Switches screen the Bank 1 / Bank 2 chips sit beside the heading (Tom, 27 Dec 2026), so the screens get the room under it.
A screen drawn again (every looper change) starts at the size the last one was fitted to (`GR.boardScr`), so nothing jumps.

The screens are as big as the room allows: on the board's screen and a tablet they fill the space under the track cards; on
a phone they get small, but the colours and big numbers still read. Until the rig has sent its pictures (the demo, which has
no rig) the switch's own words stand in on the screen, on the state's colour.

How: live `tiles` holds one word per pedal switch that changes whenever that switch's picture does (with `~N` on the end while
it flashes, N hundredths of a second a half); the page fetches `/api/tile?sw=N&f=0` (or `f=1`, the flash's other half) and
only when the word has changed. The pictures are made on the message thread, only for a tile that changed
(`RemoteApi::liveTiles`, from `SwitchScreens::face`); the server only hands out the last one made. **Each picture is fetched
once and kept by the page** (`GR.tileHeld`; the server marks only these answers as keepable, `Response::keepable`): a flash
swaps between two pictures already held, and a screen drawn again costs no trip to the rig. Tom, 27 Dec 2026: on build 710
the phone fetched the pictures again at every flash and his looper presses waited up to ten seconds behind them. Looks only: nothing heard
or sent to the board changes. Page: `GR.boardLook`, `GR.paintTiles` and `GR.fitBoardLook` in `remote/core.js`; the look is
the block "the board look" at the end of `remote/app.css`.

### The looper's safety check (18 Dec 2026)

Tom: block any switch job that could make the system lock up, with a pop-up. `layout::dangers` (`src/LooperLayout.*`, no
screen; checks in part `bass`) finds three ways a layout could leave the looper stuck:

- **Bank 2 with no way back** to Bank 1 (a bank switch or combo reaches Bank 2, nothing there comes back).
- **Combos round a circle**: a combo on a track's start or stop that starts or stops a track whose own combo sets the first
  off again (or a track that sets itself off).
- **A loop nothing can stop**: a track that can be recorded with no Stop, Play/Stop, Clear, All start/stop or All clear able
  to reach it (switches given to the effects, or the BASS switch, do not count).

The rig refuses only a change that ADDS one (`layout::newDangers`), so an old song with one still loads and plays at a gig;
the Switches screen's board lists any the loaded song has, in amber. A refusal starts `Not allowed:`, and `GR.send` shows any
such answer as a pop-up (`GR.blocked` in `remote/core.js`); the Switches screen asks `layout.check` before it changes its
draft, so a refused job never even shows on the tile. The looper itself already copes with each of these (a combo queue of 64,
Clear all on the screen): the check is so a song is never set up to need them.

**Bank by bank (28 Dec 2026).** Since the effects' switches go by the looper's bank (27 Dec 2026, docs/songs.md, "FX switches
in Bank 2") a switch can be the looper's in Bank 1 and an effect's in Bank 2. The check was still told one list of "switches
the effects hold" for both banks, so the bank switch itself, given an effect job in Bank 2 only, counted as a switch that
never goes to Bank 2 at all: the change was allowed, and at a gig that song would have gone into Bank 2 with no switch back.
The check now works from two lists (`layout::Taken`, `EffectsRack::switchesTakenIn` for the rows in place and
`switchesTakenBy` for rows judged before they are set), and `fx.switches` refuses that job with the Bank 2 pop-up. Held in
Bank 1 and free in Bank 2 is fine (the looper then never reaches Bank 2 by that switch). Checks in parts `bass` and `remote`.

## The board's screen (1 Dec 2026)

Tom's decision (1 Dec 2026): the board's built-in 8 inch touchscreen shows **this same page**, full
screen, and a tablet on its side looks and works exactly the same, only bigger. The laptop's own
tabs stay for setting up and testing. Every new screen is made here first, on its side first.

**How it looks on its side.** When the page is wider than it is tall and at least 900 points wide
(the board's screen, a tablet on its side, a laptop), the eight screens' buttons become big tiles
down the left edge, each tinted with its screen's colour; the one showing is the strongest. The
screens are laid out to fit 1024 x 640 points, which is what the board's 1280 x 800 screen shows at
the zoom `linux/board-screen.sh` uses (1.25): the Looper's switches fill the height under the six
tracks, the Mixer's faders run the full height, Tools and Rig sit in two columns, Songs in two
columns, and Build's tiles grow. An upright tablet or phone is unchanged.

**The Adjust knob (ENC 6).** Tap a control and it is outlined in the screen's colour: a fader, a
setting's slider, a list or an on/off switch, on a screen or in a sheet. The top bar then shows
**Adj**, the control's name and its value. Turning Adjust moves it: a fader 1 dB a click (0.1 dB
when fine), a slider 2% of its travel (0.4% when fine), a list one choice, an on/off switch on
(clockwise) or off. Pushing Adjust swaps between fine and coarse, and the top bar shows **Fine**;
tapping the **Adj** box in the top bar does the same. The control stays picked when the screen is
drawn again, so the knob keeps working on it. **The real knob** (the plywood test board's controller,
2 Dec 2026): the app counts its clicks and pushes and sends the counts in the live data (`adj`: `t`
clicks, `p` pushes, `s` a number that changes when the app starts again); only a page opened with
`?board` on the end follows them, so a phone or a second tablet keeps its own picked control. On the
test board the tablet stands in for the board's screen: open it with `?board`. The other knobs show up there too: whatever
ENC 1 to ENC 5 did comes as `kn` (a count) and `kt` (the words, such as "ENC 5 (PA/VENUE): Venue: Town hall"), and the
`?board` page shows the words for a moment, so each turn, push and hold can be seen to land. These stand in for
the knob on any computer:

| Knob | Keyboard | Mouse |
| --- | --- | --- |
| One click clockwise | Up or Right arrow (F14) | Wheel up over the picked control |
| One click anticlockwise | Down or Left arrow (F13) | Wheel down over the picked control |
| A fine click | Shift with an arrow | |
| Push (fine or coarse) | F15 | Tap the **Adj** box in the top bar |

F13, F14 and F15 are keys an ordinary keyboard does not have. The plan is for the board's
controller to send them for the knob (a Teensy can be a keyboard and a MIDI device at once), so
the knob reaches the page with no delay over the network. Nothing is decided on the controller side yet.

**Fine adjust on every fader and slider (Tom, 7 Dec 2026).** Put a finger on a fader, a pan fader, the Trim fader or a slider
on a gear face (the graphic EQ's, with 15 dB each way on a short throw, is what he asked for). While the finger stays within about a
finger's width of the line it started on, the fader follows it one for one, as before. Slide the finger away sideways and the same
movement moves the fader less and less: half at twice that distance, a fifth by the middle of a tablet's screen, a tenth at the
far side. So grab the fader, take the hand half way across the screen and use the screen's whole height for a small move. The
fader's cap is ringed in white while it is geared down. Come back to the fader and it is one for one again; it never jumps. Knobs
are not changed (they already have a long throw), nor are the EQ curve's points. (`GR.fineMove` in `remote/core.js`; looks and
feel only, the same orders.)

**A fader stays where the finger left it (7 Dec 2026).** A fader moved fast sends its places faster than a slow Wi-Fi link
answers them. The page now waits until the rig has answered every order before it reads the rig again, and sends the next
place only when the last was answered, so a fader no longer wiggles through old places after the finger lifts (`GR.ordersWaiting`
in `remote/core.js`).

**The keys belong to the screen they are typed on.** A keyboard only reaches the browser of the
device it is plugged into: the laptop's arrow keys move a control picked on the laptop's own
browser page, never one picked on a tablet (Tom tried exactly that on 7 Dec 2026, and nothing
moved, which is right). On the rig the knob's keys arrive at the rig computer, whose screen is
the board's screen. On a tablet or phone the stand-in is the **Adj** box in the top bar and
dragging the control itself.

**Each screen's button opens its home page (Tom, 1 Dec 2026).** Tapping Build, Effects, Mixer or Record (a
tile down the left, or a button along the bottom) always opens that screen's first page, never the switch,
strip, effect or recording page that was last open there: you finish a job on a page and leave, and coming
back you most likely want something else. Choices such as the mixer's bank and a strip's block are kept.

**The foot switches.** The rig tells the page which switches a foot is on (the live part's
`feet`). On the Looper a switch lights up while a foot is on it, exactly as when a finger is on
it, and a switch that is stepped on flashes wherever the page draws it: the Looper's switches and
the switch tiles on the Switches screen. So on the board you can find which tile
is which switch by stepping on it. Away from the Switches pages, stepping on a switch still does its job.

**Feet pick on the Switches pages (Tom, 1 Dec 2026).** While the Switches screen (since 12 Dec 2026; before,
Build's or Effects' Switches pages) is open, stepping on a switch opens that switch's page and does nothing
else: no loop starts, no effect switches, so a song can be edited with your feet without it starting
to play. The page tells the rig with the `feet.pick` order once a second; if it stops (the page
closed, froze or lost the Wi-Fi) the rig lets the feet play again by itself within three seconds
(`SwitchPicking` in `src/Pedal.h`). A press taken this way keeps its hold and release too, and the
report's pedal part says whether picking is on and how many presses it has taken. The **Feet: Pick**
chip at the top of those pages turns it off (**Feet: Play**) when you want to try the switches there
as on stage; it goes back to Pick when the page is opened again.

**Opening it on the rig computer.** `linux/board-screen.sh` opens the page full screen at
`http://127.0.0.1:8080/?board`, and `linux/board-screen.sh --on-start` makes it open by itself after
every log-in, a few seconds after the app, whenever the board's screen is plugged in (steps in `docs/linux-setup.md`,
"The board's screen"). Since 15 Dec 2026 it also turns the Newhaven 10.1 inch screen and its touch upside down (it is
mounted turned round) and closes the page when that screen is unplugged, so a monitor gets the desktop. The page
fits the Newhaven's 1024 x 600 at zoom 1 (checked on the demo: nothing scrolls on Looper, Mixer or Effects). Its touch works the pointer like a mouse, so on the board's page the arrow hides itself three seconds after the last move (`no-pointer`, `remote/core.js`; looks only). The
`?board` on the end always uses the side tiles and stops a finger from picking up text or opening a
menu. The Remote screen must be switched on in the app. The sound never depends on the page: if the
browser closed or froze, the audio carries on, and the page picks up again when it comes back.

## Match on a drive's strip (31 Dec 2026)

Tom's ask, 31 Dec 2026. Every drive, boost and fuzz in a chain has a **Match** button on the dark strip under
its face. Press it and play for about three seconds: the rig sets that effect's own level so it is as loud
switched on as bypassed, and says what it did ("Matched: Level -9.2 dB (was 0.0 dB)"). The whole story, and how a
new drive joins in, is `docs/effects.md`, "Swapping drives: bypass loudness, Match and the drive's own EQ".

- The order is `fx.match` with `chain` and `slot`; with `stop: true` it ends a match that is listening. The
  rig refuses, with words every screen shows, an effect that is not a drive, an empty place, and a chain or
  effect that is switched off. The carry lock is asked first, as for every order.
- While a match is listening, and for six seconds after, the live data has `fxMatch`:
  `{ c, i, busy, failed, p, text }` (the chain, the place, still listening, gave up, how far along from 0 to 1,
  and the words to show). The button reads **Stop** while `busy`, the bar under it follows `p`.
- The page knows a drive from the effects list it already has (`fxCatalogue`, group Drive), so the state gained
  nothing and the demo's data was not captured again. The demo pretends: three seconds, then it says it has no sound.
- Match only ever moves the one level setting, through the same door as the knob. One match at a time: a new
  press on another drive takes over.

## Hold an effect switch to open its page (6 Dec 2026)

Tom's idea, 6 Dec 2026. Hold a footswitch that works an effect for two seconds and the board's screen opens
that effect's page, ready to adjust with the touchscreen or the Adjust knob.

- A switch that turns one effect on and off opens that effect's page. A switch for a whole chain (on/off,
  compare, the toe switch, next or previous drive) opens that chain's pedalboard. A next or previous amp switch
  opens the chain's amp.
- Switches whose job is the hold itself (wah, whammy, delay throw, harmony, pedal toe) open nothing, and neither
  do tap tempo and the test take. Looper switches keep their own hold (undo, clear).
- **The hold changes nothing that is heard.** The press at the start of the hold has already done the switch's
  job (the effect went on or off the instant the foot landed, as always), and it stays that way; press again, or
  use the page's own On button, to flip it back.
- Only the board's own screen (`?board`) changes page. A phone or tablet never jumps by itself.
- The carry lock and a Switches page that is picking switches take the press first, as for every press.

For developers: `EffectsRack::takePedal` gets the looper's "held" news as before and now counts a request
(`EffectsRack::openAsk`, `openTargetFor`); the live data's `fxo` is `{ n, c, i }` (a count, the chain, the place
or -1 for the pedalboard) and `openEffectOnHold` in `remote/core.js` follows it. A check in
`src/RemoteSelfTest.cpp` holds it to "asks once, changes nothing in the chains".

## The start-up check (3 Dec 2026)

One screen to look at before a gig: **Rig**, then **Start-up check** (the big button at the top, its edge green, amber or red).
It is the health list (`src/Health.cpp`, the same lines as the Rig screen and the report's HEALTH part) drawn as big tiles for
the board's 8 inch screen, landscape first:

- A word across the top: **READY** (green), **CHECK** (amber) or **FIX FIRST** (red), from the worst line (grey notes do not count).
- One tile per line, coloured the same way. **In** is wide and has a meter for each socket in use with a tick once it has been
  heard (-50 dBFS), or **Full** in red if it touched full scale. **Song** says which song is loaded, or its first problem.
  A socket the rig fills itself is left out (Tom, 25 Dec 2026, after "Bass not heard" at every start): one an effects chain
  plays into (the Bass chain's, heard only while BASS is pressed), the kick's socket (unless a piezo is plugged into it) and
  any socket past the interface's last input. Sockets are named as the screens name them (`inputs::label`: In 1, Loop 1).
- A tap on **Song** opens the Songs screen; a tap on **Backup** or **Restore** opens the Rig screen's **Backup** page.
- **Check again** starts every socket unheard (order `start.reset`); **Ready** goes to the Looper.

**It opens by itself on the board's own screen** (the page opened with `?board`), once each time the app starts (Tom, 3 Dec
2026: the small footswitch screens guide the looping, so the big screen showing the check after a crash restart is fine). Live
`start` is the time the app started; the page keeps the last one it opened for, so a reload does not open it again. A tablet or
phone never opens it by itself. **Not after a crash** (3 Dec 2026, `docs/crash-recovery.md`; this replaces Tom's "fine" above, pending his word):
when the app came back in the middle of a set (live `recover.back`) the check stays closed so nothing covers the looper, and every
screen shows once, for 12 seconds, what came back (`recover.text`, once `recover.done`). The Rig screen has a **Crash recovery** card
(the **Keep loops** switch, order `recover.keep`) and the health list a **Recover** line. Once a spare drive is set up on the rig computer (`docs/spare-drive.md`) the Rig screen has a **Spare drive** card (live `spare`, order `spare.mark`) and the health list a **Spare** line; before that neither is there. The page decides no colour: the rig does (`health::lines`), so the screen and the report always agree. Live data: `health`,
`worst`, and `ins` (one per socket in use: `s` socket from 1, `n` name, `pk` level now, `h` loudest since the start or Check
again, `heard`, `hot`, and since 10 Dec 2026 `c`, the number of blocks at the interface's full scale since the app started, for the clip lamp of the meter beside Gain), `start`, read through `AudioEngine::takeRemoteInputPeak` so the laptop's Audio tab keeps its own meters.
Checks: `src/BackupSelfTest.cpp` (the lines) and `src/RemoteSelfTest.cpp` (the live data and `start.reset`).

## The health warning, the history and the clock (4 Dec 2026)

`docs/health-warning.md` is the guide. The top bar of every screen has the rig's clock (live `clk`) and, for half a minute
after trouble, a chip: red **DROPOUT**, red **SOUND LOST** or amber **DSP 91%** (live `warn`); a tap says what happened and opens the Rig screen.
The Rig screen has a **History** card (order `health.log`, asked for once when the screen opens, with **Test the warning**)
and a **Clock** card (`clock.shift`, `clock.reset`). The health list has a **Trend** line. The rig decides every word.

## Brightness (5 Dec 2026)

`docs/brightness.md` is the guide. The top bar has a chip, **Day**, **Night** or **Saver** (live `dim.mode`); one tap goes
between Day and Night (`bright.mode`). The Rig screen's **Brightness** card has the three set-ups, **Main** and **Sw scr**
(10 to 100, the Adjust knob turns them), **Wake** and how each screen dims (`bright.set`). The board's own page (`?board`)
lays a black sheet over itself as far as live `dim.page` says (100 = not at all) and sends `bright.wake` on a touch, at most
once a second; a tablet or phone does neither. Everything is in the live data (`dim`: `mode`, `main`, `sw`, `page`, `awake`,
`mainHow`, `swHow`, `wake`, `wakeSec`, `note`, and for Night by the clock and Saver by the power sense wire `auto`,
`nightAt`, `nightText`, `saverAuto`, `power`), so the demo's state needed nothing new. The rig decides every level and word.
**The battery** (25 Dec 2026, `docs/brightness.md`, "The battery"): live `bat` (`pc` about how full, `v` volts, `lv` 0 fine,
1 low, 2 very low) is there only while the controller reports a pack; the top bar's **BAT nn%** chip draws it. No orders.

## The Audio card and socket names (12 Dec 2026)

The Rig screen's **Audio** card (shown while an interface is open) has the emergency rate switch, **96k / 64** and
**48k / 32** (order `audio.rate`, asks first: loops are cleared), and on a Scarlett the **Scarlett inputs** switch (order
`audio.inputs`). State `rig`: `ins` (what the screens call each of the rig's input sockets, `ins[n - 1]` for socket n),
`inOrder` (the rig's sockets in the interface's own order), `layout`, `layoutCan`, `layoutWanted`, `rateCan`, `rateWhyNot`.
**Every place the page names an input socket goes through `GR.inName (n)`, and every list of sockets through `GR.inChoices`**
(`remote/screens.js`): with the Scarlett layout the rig's socket 8 is the Scarlett's In 1.

## The Board check (4 Dec 2026)

The Rig screen's **Board check** button (last among the front page's buttons: it is a workshop tool) opens the guided test of the
plywood test board. What it checks and what each fail means is in `docs/bench-test.md`, "The board check".

- The page is `remote/boardcheck.js`, landscape first: six stage buttons with their scores, the board's picture (or the
  stage's few lines) on the left, and on the right what to do now, what to check, and the build step.
- **The page decides nothing.** Every state (`st`: 0 to do, 1 pass, 2 fail, 3 look), sentence and "what to check" comes
  from the rig (`src/BoardCheck.cpp`). Live data `bring`: `can`, `on`, `stage`, `stages` (name, pass, fail, look, of),
  `pass`, `fail`, `look`, `of`; and only while the page is open, `aim`, `phase`, `now`, `hint`, `guide` and `lines`
  (the open stage's lines: `id`, `i`, `label`, `st`, `text`, `fix`, `step`, `link`, `seen`).
- The page asks `bring.on` once a second through `GR.sendQuiet` (an order that never shows a message). When it stops,
  the rig lets go by itself.
- The demo has a pretend board that does what is asked by itself, with one switch in another's place and one knob back
  to front, so the page can be tried with no parts. Screens and the two voltages are answered by hand, as on the real page.

## The expression pedal on the Tools screen (18 Dec 2026)

The finished rig has one screen, the board's, and it shows this page: so the expression pedal is set up here and not only on
the laptop window's Pedal tab. The Tools screen's **Exp pedal** card has **Learn** (then **Done**), **Swap** and **Forget**,
a bar showing where the pedal is, and a **Toe** lamp lit while its toe switch is down. Press Learn, rock the pedal fully heel
to toe twice, click its toe switch once or twice, press Done. The line says what was found.

- **The pedal's own toe switch** (`src/ExpressionPedal.*`): during Learn, a controller from the pedal's own device that only
  ever sent a switch's two values is its toe switch (a switch on another device never is; with none clicked, the old one of
  the same pedal is kept). Each press goes through `MainComponent` as a press of the switch whose row has the toe switch job
  in the song (`EffectsRack::toeSwitchSwitch`, CTL4 in Tom's songs), on the same road as a foot on that switch, so the carry
  lock, the soundcheck's notes and the screens all see it; with no such row it does nothing and the report says so. Set the
  pedal's switch to **momentary** (down while pressed): a latching switch would act on every second press.
- The memory file `expression-pedal.txt` gained `toecc=` and `toechannel=` (on Tom's disk: never rename). An older file reads
  as a pedal with no toe switch.
- State `exp` (`there`, `set`, `toeSwitch`); live `exp` (`learning`, `line`, `pos`, `toe`). Orders `exp.learn`, `exp.done`,
  `exp.swap`, `exp.forget` and `exp.move` (sets where the pedal stands from afar; table below). Checks: `src/ExpressionSelfTest.cpp` (part `pedal`).

## The Book screen (19 Dec 2026)

The songbook: words and chords for a tablet stood upright or a phone, in place of Songbook Pro. **`docs/songbook.md` is its
guide.** Its button is left off the board's own screen. State `book` (`songs`, `folders`, `sets`, the list showing as `list`,
`listName` and `ids`, the open song `cur`, the choices `pause`, `usual`, `start`, `sounds`, and the last search's `found`);
live `book` (`id`, `v`, the scroll's `run` and `t`, the page turn counts `pd` and `pu`, `busy`, `note`). The open song itself
is asked for with `book.get` when live `id` or `v` changes. **Full** hides the page's top bar and screen buttons
(`html.book-full`), so the warning chips are not seen there: the board's screen still shows them.

## Shut down (18 Dec 2026)

Tom's ask (his desks have it): switching the rig off at the wall must never cut the computer off mid-run. The Rig screen's
**Shut down** button (shown on the Linux rig only, state `rig.canOff`) asks first, then sends `rig.off` with `"sure": true`.
The rig answers, sets live `bye` and, `RemoteApi::byeDelayMs` (1.5 s) later, runs `systemctl poweroff` through
`launch::run` (no fork). The system then closes the app the ordinary way (`CloseWatch` in `src/Main.cpp`), so every file is
finished and crash recovery does not take it for a crash. Every screen shows a full-screen **SHUTTING DOWN** page ("Switch
off at the wall once the rig's screen has gone dark", `GR.drawBye` in `remote/core.js`), and it stays up after the rig stops
answering. Refused while recording (stop it first). If the computer will not shut down, live `byeFailed` says why, every
screen shows it as a message, and the page goes away. A user signed in at the rig's own desktop may power off without a
password (the desktop's ordinary rule); if `systemctl` refuses, that is the first thing to look at. Checks: part `remote`.

## The EQ curve (28 Nov 2026)

Tom's ask (27 and 28 Nov 2026): the mixer's EQ as a curve with a point to drag for each band, as
on the CQ12T and the Behringer Wing, with a live picture of the sound behind it. It is on every
page that shows the mixer's EQ: each channel, each output, the EQ in front of a mixer effect and
the recording mix.

**To use it:** Mixer, **Open** on a fader, then **EQ** in the strip down the left.

- **Drag a point** sideways for its frequency and up or down to boost or cut. A finger put down on
  or near a point never scrolls the page, so a drag is always a drag; a finger put down away from
  every point scrolls the page up and down (Tom, 19 Dec 2026: on his phone on its side the graph
  filled the screen and nothing could be scrolled). The numbers above the graph follow the point.
  On a phone on its side the graph is half the height of the room the browser leaves (`svh`), so a
  strip of the page shows above or below it. While a finger scrolls the page, or the page is still
  gliding, the screen is not built again (the rig's news waits a quarter of a second): building it
  under the finger made the page jump and stopped each glide dead.
- There are **ten points** (eight until 7 Dec 2026; **5** and **6** are the two new bands): **LC** (low cut) and **HC** (high cut) on their own row near the
  bottom, **L** and **H** (the shelves) and **1** to **4** (the bells). A cut at the very end of
  its travel (20 Hz, 20 kHz) is off and is drawn faint.
- **Tap a point twice** to put it back: a band to no boost or cut, a cut to off. **Flat** does
  that for every point at once, after asking.
- **Above the graph** the picked band has knobs in a row: Freq, Gain, and Q for the
  bells (higher is narrower); a bell's Dyn knobs are in a row under the graph, apart from them (Tom, 21 Dec 2026; they were
  all under the graph before). Since 1 Jan 2027, on the board and a tablet on its side, the Mixer's
  EQ pages have the Dyn knobs on the same row as Freq, Gain and Q, and **RTA** on the title row. Drag a knob up or to
  the right to turn it up; two quick taps put it back. Sliders until 19 Dec 2026 (Tom: "knobs
  would probably be easier to use and navigate than sliders on a touch screen"); a row of knobs
  is short enough for a phone on its side, even in Full. The row of names (HPF, LS, B1 to B6, HS, LPF) picks a band without touching the graph.
  Since 14 Dec 2026 (Tom's look round on the W1, to save the board's screen a scroll) that row sits at the top, between
  **EQ on** and **Flat** / **Full**, on any screen 900 points wide or more; on a phone or an upright tablet it has a line of
  its own just under them, above the knobs. The **Freq**, **Gain** and **Q** buttons that stood above the graph from 9 to 21 Dec
  2026 are gone (Tom: they overlapped the graph on his phone, and the knobs above the graph now do their job).
- **Two fingers on the graph set the picked bell's Q** (Tom's ask, 28 Nov 2026): spread them
  apart for wider, squeeze them together for narrower. The first finger may be holding the point
  or both may be anywhere on the graph. It suits a phone on its side and bigger screens; with a
  phone upright the graph is narrow, so use the Q slider. With a mouse, the wheel over the
  graph does the same.
- **One finger and the Adjust knob** (Tom's ask, 9 Dec 2026): touching or dragging a point hands
  that band's **Q** to the Adjust knob (a cut has no Q, so its Freq). Drag the point for Freq and
  Gain, then turn Adjust for its width; push for fine steps. Touch the Freq, Gain or Q knob above the graph and the Adjust
  knob has it, and it stays on that setting for every point touched after, until another is touched. The one the knob has
  is lit. They are above the graph so that the board's own screen has them without scrolling. This is the way on a screen that
  takes only one finger at a time, which the board's own screen may be: **nothing on the page
  needs two fingers**, and anything new that uses two must have a one-finger or Adjust way too.
- **RTA**, the live picture of the sound (channels and outputs): the blue shape behind the curve shows how
  loud the sound is from the lowest notes on the left to the highest on the right. Choose
  **Pre** (before the EQ), **Post** (after it) or **Off**. Two pictures are drawn together (see "The live
  picture, redrawn" below): the filled shape settles and falls back slowly, the thin bright line over it
  follows the sound closely, so a short hit (the stomp) can be read. **Peak** adds a faint amber line that
  holds the highest the bright line has been. A channel's picture is its live sound, not its loops: a
  loop was recorded after the EQ, so the EQ no longer changes it.
- **Full** (3 Dec 2026, Tom's ask: the room EQ at soundcheck): pops the EQ out to fill the whole
  screen, so the main output's EQ can be worked while walking the room with the tablet. On a
  landscape screen the graph takes the left and the band's knobs and RTA a column on the
  right; upright, they sit under the graph. **Close** (or Escape on a keyboard) puts it back. It is
  the same control on every EQ curve (channels, outputs, mixer effects), it only changes the
  screen, and the tuner's strobe and the lock screen still cover it. **On a phone on its side**
  (any screen on its side under 521 points high; Tom, 20 Dec 2026: Chrome's address bar and
  bottom toolbar leave his phone about 240 points) Full is one page that scrolls as a whole: the
  head, then a graph nearly the height of the screen, then the knobs; the band buttons go small on
  one line there, in Full and on the channel page. Elsewhere its column scrolls inside it,
  and keeps its place when the screen is built again (`data-keep-scroll`; until 19 Dec 2026 it
  jumped back to the top at each news from the rig, so on a phone it could not be scrolled).

What it is and is not:

- It changes the same settings as the sliders it replaced, through the same order (`mix.param`).
  **Nothing about the sound or the saved files changed**, except that every band can now be
  moved anywhere from 20 Hz to 20 kHz (they used to stop part of the way). Old settings mean
  what they did.
- The live picture only looks. The rig copies the sound for it and never writes to it (a check
  in the self-test holds a rig that is being looked at to exactly the sound of one that is not).
  It runs only while a screen with an EQ on it asks, and stops by itself five seconds after the
  last ask.
- With the mixer switched off there is no sound in the mixer, so there is no picture.
- In the demo the picture is a pretend sound, shaped by the curve. It shows what the screen does,
  not what anything sounds like.
- For a developer: `remote/eq-curve.js` (`GR.eqCurve`, called by `blockItem` in
  `remote/screens.js` for a `mixeq` block). The curve is worked out in the page with the same
  sums as `MixEq` in `src/effects/mixer/MixerBlocks.cpp`; the check "the curve the screen draws"
  in `src/effects/mixer/MixerBlockChecks.cpp` holds the real EQ to those sums, so the two cannot
  drift apart unnoticed. The picture: `src/Spectrum.*` and `Mixer::lookAt` / `Mixer::picture`,
  order `mix.rta`, `rta` in the live data (`db` and `quick` = the slow and the quick picture, one level for each of
  `perOctave` points an octave from `lowHz`, to a tenth of a dB).
- **The live picture, redrawn** (16 Dec 2026, Tom: "it doesn't look very sophisticated ... study how the high-end expensive plug-ins
  handle an RTA display"; **not seen on real sound by Tom until he says so**). What the expensive EQ plug-ins do, and what the page now does:
  - **Finer.** 241 points from 20 Hz to 20 kHz (24 an octave) where there were 61, each a twelfth of an octave wide, so each
    shares half of itself with the next and single notes stand up as peaks. Below about 150 Hz the points are closer
    together than a third of a second of sound can tell apart, so the picture is smoother down there. That is the sums' limit, not the screen's.
  - **Slow and fast together** (until this day the Fast and Slow chips chose one). The **filled blue shape** is the slow picture: a third
    of a second of sound in every band, rising over about a tenth of a second and falling 30 dB a second, so it shows where the
    sound sits. The **thin bright line** is the quick picture: from about 300 Hz up worked out from the newest sixth of a second,
    from about 600 Hz from the newest twelfth (`spectrumPictures`; each band takes the shortest look that can still tell it from its
    neighbours), up almost at once and falling 90 dB a second, so it shows what is happening now. A steady sound reads the same on both.
  - **Peak** (a chip beside Off, Pre and Post; starts off, the page remembers): a faint amber line that holds the highest the bright
    line has been for a second and a half, then falls. For catching the note that rings or feeds back.
  - **Smooth and faded.** The lines are rounded curves, the filled shape fades from bright at the top of the graph to almost
    nothing at the bottom (so loud is bright), and small figures down the right side are the picture's own scale, dB below full level.
  - **It glides.** The rig's pictures come about sixteen times a second (the page asks for the news every 60 ms while the picture is
    on screen, `GR.liveQuickUntil`); the page moves the shapes about thirty times a second in between (`paintLoop` in
    `remote/eq-curve.js`), and stops when the graph leaves the screen.
  - **What it costs.** Nothing more on the audio thread, which still only copies the sound into a ring. The sums are the message
    thread's: both pictures take about a millisecond (the self-test prints the figure, "live picture: both pictures at 96 kHz take"),
    at most 22 times a second, and only while an EQ curve is on a screen. That is a little more than the old Fast picture did.
  - The order's `fast` word is still taken and does nothing the page sees. `Mixer::picture()` is the slow one, `pictureQuick()` the quick.
  - To see real sound on the page without a rig: the two throwaway programs described in `docs/handover.md` ("Looking at the live picture").
- Since 7 Dec 2026 the curve has ten points: B5 and B6 were added so a band can do a notch filter's job (Q fully up), and the notch filters left the page.

## The UI sweep (1 Jan 2027)

Four reviewers opened every screen of the demo at the board's size (1024 x 600), the tablet both ways and the phone both
ways, and looked for pages that open part way down, pages a little too tall, lists that scroll with the page and things
that jump. Rules that came out of it, for any new page:

- **A press that shows a different page calls `GR.toTop()` before `GR.render()`.** `GR.render` keeps the scroll place for
  live redraws of the same page, so without it a page opens as far down as the last one was.
- **A chain page's block list (`.chain-page > .rail`) is sized by `fitRail` in `remote/screens.js`** from what sits above
  and below it (`--rail-off`), so it fits the screen at the page's top; the picked block scrolls into the list's own view.
- **Measure what a page needs with the player bar up too** (`--bar-h`, set by `drawPlayerBar`): the board look, the toast
  and the Record pages all make room for it.
- **The Desk typeface is asked for at the start**, and the Mixer draws once more if it came late (it measured its tabs
  with the wrong letters and jumped 50 px).
- Layout changes that move a control to a new place are shown to Tom as before and after pictures first.

### The layouts Tom kept (1 Jan 2027)

Tom tried eighteen changes of layout from the sweep and kept every one, with one extra ask for the mixer (below). This is how the
pages are now. Only where things sit has changed: every control gives the same order as before. In the code, `html.rail` means the
screen's buttons are down the left (the board, a tablet on its side). The rules for each are blocks in `remote/app.css`, headed by
the short name in brackets here.

**Looper side**

- **A switch's page** (S1). On the board and a tablet on its side it is two columns: **Job**, **Bank 2 FX** and **Also** on the left
  (the BASS switch: Job, Now, Switch), the job's own picks on the right (Bass and Pedal). A switch with an FX job still scrolls on
  the board. Code: `columns`, `late` and `last` in `remote/switches.js`; `.sw-cols`, which is `display: contents` elsewhere.
- **A track's page in Build** (S2). On the board and a tablet on its side **Level** is a narrow column down the right, its fader the
  height of **In**, **Length** and **Restart / Stop** beside it. Code: `.bt-cols` in `remote/builder.js`.
- **Songs** (S3). The **Loaded** card is one line: the song's name with the status sentence under it, and the four buttons beside it
  where there is room, two a row on a phone. A tap shows the whole sentence. Code: `.now-one`, `.now-status.open`.

**Effects**

- **An effect's own page** (E1). The on switch, **Move** and **Remove** are in the top line with the step arrows (on a phone, a line
  of their own under the name). The long name and its group are no longer shown. Code: `.page-head.fx-head.lifted` with `.fx-tools`.
- **The pedalboard** (E2). On the board and a tablet on its side there is one top line, **Add effect** shares a row with **Order**,
  **Drive**, **Amp**, **Stomp** and **Switches**, and the pedals get smaller until the chain fits the height. A chain with a split
  can still scroll. Code: `.fx-top`, `.fx-foot`; the count to a row is worked out in `GR.screens.effects`.
- **The Stomp page** (E3). On a short landscape screen the drum module is two rows, with **Presets** and **Song** below it. Code: `.sd-body`.
- **A compact pedal on the board** (E4). It is drawn small enough to fit the height, with its strip to its right. Code: `.gf-compact`
  and `--e4-zoom`.
- **The Amp page** (E5). With several amps there is a chip per amp and one amp's cards show at a time. **On / Off** and **Knobs** sit
  side by side. Code: `GR.ui.fxAmp` (which amp), `.amp-chiprow`, `.amp-pair` in `remote/fxpages.js`.
- **The Order page** (E6). On the board and a tablet on its side the chain chips are in the top line and the effects are in two
  columns, read top to bottom, left first. Code: `.forder-head`, `.forder-rows` and `--rows`.

**Mixer**

- **A channel's Input page** (M1). **IEM** and **Direct** are in the right-hand box under **Mode**. Code: `stereoBox (c, under)`,
  `.in-under`, and `.in-side` for an in-ear channel.
- **A mixer EQ's page** (M2). On the board and a tablet on its side the **RTA** buttons are on the title row and the **Dyn** knobs
  share the row with **Freq**, **Gain** and **Q**, so the curve has the rest. Full screen and the Record screen's EQ are as before.
  Code: `up` in `GR.eqCurve` (`remote/eq-curve.js`), `.eq-top-dyn`, `.pane-eq`.
- **A block's page** (M3). The on switch, and an effect slot's **Type**, are on the title row. A channel's Input page has **From**,
  **Name**, **Colour** and **On** there too. The saturator keeps its own switch on its face. Code: `paneOf`, `.pane-m3`, `.moved-up`.
- **The faders on a phone on its side** (M4). One top row holds the bank tabs, the send choices (they slide sideways), **Presets**
  and **More**. **More** opens a sheet with **Banks**, **Mute in**, the limiter reading and **Mixer off**; its edge is red while
  Mute in is on. The faders keep the length they had before this row (Tom: the trial had squeezed them onto one screen), so the
  strips are at least 342 px high and the page scrolls a little to reach MUTE. Code: `phoneSide` and `moreSheet` in `GR.screens.mixer`, `.mix-more`, `.mix-bar-up`.
- **The block list on the board** (M5). Rows are 40 px with the picture beside the word, so all ten blocks of a channel show at
  once. Code: `.screen-mixer .chain-page > .rail`.

**Record, Rig and Tools**

- **Rec mix** (R1). The title and meters stand still, and the block list and the block's page each scroll on their own. **Balance**
  is one row of faders, **Pan** and **Order** are two columns where there is room. Not on a phone on its side. Code: `.recmix`.
- **Rig** (R2). The front page has **Start-up check**, **Shut down**, **Gig mode**, the health list and any warnings, then a button
  for each other card, which opens on its own page with Back. **Audio** holds the Rig facts and Audio cards, **Report** holds the
  Report and Notes cards. Code: `doors` and `GR.rigGo ({ kind: 'card', id })` in `GR.screens.rig`, `.rig-front`, `.rig-card`.
- **Tools** (R3). One card at a time, picked on chips: **Tuner**, **Break music**, **Pages**, **Exp pedal**, **ENC 5**. It opens on the
  Tuner each time, and the Tuner card is shorter. Code: `GR.ui.toolsPage`, added to `subPages` in `remote/core.js`.
- **The Remix window on an upright phone** (R4). The Speakers knob, **OUT 1+2** and the meters are in one row above the faders, and
  the faders are one row that slides sideways. Code: the portrait block for `.screen-record.remix`.


### Tom's look on the board, 2 Jan 2027

- **Measure with the scroll bar.** A page that works its layout out from `#main`'s size does so while the last page is still in
  it, so `clientWidth` is a scroll bar narrower after a page that scrolled (the board's Chrome draws a real one). The pedalboard's
  pedals to a row now use `offsetWidth`: it went between two and three rows by which effect's page Tom came back from.
- **A chain that ends at Join** (Tom's bass) draws OUT under Join in the split panel (`outHere`, `.split-end`, `.split-out`),
  not on a row of its own, and the pedals-to-a-row sums count a split region as its two lanes of narrower pedals. The bass
  fits the board with no scrolling.
- **The Rig front** keeps to the page's height on the board and a landscape tablet (`--main-h`): the warnings sit at the top of
  the health card, and the health list and the doors each scroll by themselves if ever too long. It used to scroll a few points
  on the W1 and, scrolled to the bottom, moved as the health lines were redrawn.

## Not built yet

- A password or a "look but do not touch" mode.
- The board's controller sending the Adjust knob as keys (F13, F14, F15): it comes when the controller reads its knobs.
- Tap tempo as a button of its own (a tap over Wi-Fi arrives late by a different amount each time, so it belongs on a foot switch). The board view's **Tap** pad on the Looper screen does work the rig's tap tempo, for trying it without the board: the tempo it makes shows on the pad and in the top bar as "120.0 BPM tap" (live `tap`, 7 Dec 2026; before that a tap showed nowhere, and with no audio device running was not even counted in the report).
- Choosing which effect goes where in one go (drag and drop); for now an effect moves one place at a time.

**A box being typed in is never drawn again under your fingers.** The page draws a screen
afresh whenever the rig changes or the page changes size, and a phone's keyboard opening
changes the page's size. Drawn afresh, a box loses the keyboard. So `GR.render` in
`remote/core.js` waits while a text box has the keyboard, on a screen or in a sheet over it,
and catches up when the box is left. Up to build 192 it only waited for boxes on a screen, so
on a Samsung phone the keyboard flashed up and vanished in **Save preset** (Tom, 30 Nov 2026).
Any new text box gets this for nothing as long as it is inside `#main` or `#sheets`.

## For developers

```
remote/index.html, app.css      the page and its look
remote/core.js                  what every screen shares: talking to the rig, drawing, faders, sheets
remote/screens.js               Looper, Songs, Effects, Mixer, Tools, Rig
remote/eq-curve.js              the mixer EQ as a curve with draggable points and the live picture behind it
remote/builder.js               the arrangement builder
remote/demo.js                  the pretend rig (answers the same three questions as the real one)
remote/demo-data.js             the demo's copy of a real state. MADE BY tools/remote_demo.py, never by hand
src/RemoteApi.*                 the rig as JSON, and JSON back into actions. No network in it
src/RemoteServer.*              the small web server (off by default) and the files built into the app
src/RemotePanel.*               the Remote screen tab
src/LooperLayout.*              a layout as song-file lines and as numbers for the page
src/RemoteSelfTest.cpp          the checks for all of the above
tools/remote_demo.py            captures the demo's data from a running app (or tops it up); builds the one-file demo page
```

The page is plain JavaScript with no libraries and no build step, so the rig serves it with no
internet. The files are built into the app (the `GigRigData` list in `CMakeLists.txt`): a new
file must be added there and to `index.html`, and the self-test fails if the two disagree.

**How the page talks to the rig.** Three addresses:

- `GET /api/state` gives `{ "v": 12, "s": { ... } }`: everything that changes only when somebody
  changes it (songs, the layout, the chains, the mixer). `v` goes up when it changes.
- `GET /api/live` gives `{ "v": 12, "l": { ... } }`: what moves by itself (the tracks, the beat,
  the meters). The page asks about eight times a second, and fetches the state again when `v`
  has moved on. The rig only works these out while a page has asked in the last four seconds.
- `POST /api/cmd` with one JSON order, answered with `{ "ok": true, "note": "..." }` or
  `{ "ok": false, "error": "..." }`.
- `GET /api/report` gives the report as text.

The orders (`RemoteApi::command`; the demo answers the same ones in `remote/demo.js`):

| Order | Fields |
| --- | --- |
| `pedal` | `sw` (0 to 8 = switches 1 to 9, 9 = CTL3, 10 = CTL4, 11 to 16 the board's own: SW 8 tuner, SW 9 tap, FX B to E), `down` |
| `feet.pick` | `on`: a Switches page is open, so feet only pick a switch (sent every second; lapses after 3 seconds) |
| `looper.clearAll`, `report` | |
| `lock.set` | `on` (true locks, false unlocks): the carry lock (`docs/carry-lock.md`). While the rig is locked every other order except `report` is refused with an error; the page shows the amber locked screen (`GR.drawLock`) and unlocks with a button held for 2 seconds. The state's `rig.locked` says which. A lock is refused while a loop is being recorded. |
| `song.load` | `index` |
| `song.program` | `program` |
| `song.keep`, `song.again` | |
| `song.new` | `name`, `program` |
| `song.looper` | `on`: false turns the looper off for the loaded song (writes `use looper = no` into its file, clears every loop, every switch free for the effects); true turns it back on (docs/songs.md, "Looper off") |
| `layout.of` | `index`; the answer has `layout` |
| `layout.try`, `layout.save` | `layout`, `withTempo` |
| `layout.saveAs` | `name`, `program`, `layout`, `withTempo` |
| `layout.check` | `layout`: changes nothing; the answer has `dangers` (every way the layout could leave the looper stuck) and `fresh` (those the loaded song does not have already). `layout.try`, `layout.save` and `layout.saveAs` are refused with `Not allowed: ...` when `fresh` would not be empty (18 Dec 2026, "The looper's safety check") |
| `song.waiting` | `do`: `now` loads the song waiting for the loops to end at once, `cancel` forgets it and the loops play on (state `songWaiting`, -1 for none; `docs/songs.md`, "The next song while loops play"). Refused when nothing waits |
| `fx.bass` | `on` (left out = turn it over): the BASS switch, as a foot on SW 7 (`docs/effects.md`, "The BASS switch"). Refused while the switch is off or there is no bass chain. Live `bass` 1 while the bass plays |
| `fx.bassSetup` | `on` (the switch on SW 7 or Off), `chain` (the bass chain: -2 found by itself, 0 to 3), `blend` (the guitar the pedal brings back: -2 found by itself, -1 none, 0 to 3). State `bass`: `on`, `chain`, `blend`, `bassAt`, `blendAt` (what was found), `guitars` |
| `layout.forget` | |
| `fx.enabled`, `fx.chainOn` | `on`; `chain`, `on` |
| `fx.preset` | `chain`, `name` |
| `fx.slotOn`, `fx.param` | `chain`, `slot`, `on`; `chain`, `slot`, `id`, `value` |
| `fx.match` | `chain`, `slot`; `stop: true` ends it | Match (31 Dec 2026): listens to that drive, boost or fuzz while Tom plays and sets its level to bypass loudness. Refused with words for an effect that is not a drive, an empty place, or a chain or effect that is off. Progress is the live data's `fxMatch`. |
| `fx.add` | `chain`, `type` (an `id` from the state's `fxCatalogue`), `at` (the place, 0 first; left out = the end). Refused when the chain holds `fxMaxSlots` |
| `fx.remove` | `chain`, `slot` |
| `fx.move` | `chain`, `slot`, `to` (the place it ends up in) |
| `fx.save` | `chain`, `name`: the whole chain as one preset |
| `fx.update` | `chain`: the chain's changes back into the presets it was made from |
| `fx.stack` | `chain`, `name`: one more preset stacked on the chain, in front of the amp, as "Add to chain" does |
| `fx.text` | `chain`, `slot`, `key` (`model` for the amp, `file` for a response file), `value`: a name in its folder, never a path. An amp model must be one of the state's `fxAmps` |
| `fx.swap` | `chain`, `part` (its place in the chain's `recipe`, 0 first), `name`: swaps that preset for another. Only its effects change when the chain still matches its presets (`matches` in the state); otherwise the chain is built afresh from them, and the answer says so |
| `fx.switches` | `rows`: up to 24 (`maxSwitchRows`) `{ sw, chain, action, bank }` (the state's `fxSwitches.rows`; `action` as in `EffectsRack::PedalAssign`, 10 + k = effect k on or off, 91 / 92 next / previous drive preset, 93 previous amp, 95 free, 96 the amp's Vibrato on or off (30 Dec 2026); `bank` 2 = looper Bank 2's own row, else 0, docs/songs.md "FX switches in Bank 2"; state `fxSwitches.loopBank` is the looper's bank now). Live at once; a switch with no row is the looper's. Refused with `Not allowed: ...` when taking a switch from the looper leaves it a new way to get stuck (the looper's safety check) |
| `fx.keepSwitches` | `asDefault`: writes the switch rows into the loaded song's file (or the default sounds) as `switch` lines, and nothing else |
| `fx.forgetSwitches` | Takes the loaded song's own `switch` lines out, so it follows the default's switches |
| `mix.on` | `on` |
| `mix.phantomGo` | `value` (true = **Continue**, false = **Not now**): the answer to the one 48 V question (12 Dec 2026, Tom): an act, or the rig's memory at a start, wants 48 V on where the interface has it off, so live `ask48` (`n`, `s` the sockets, `text` "48V on In 1 ... Are you sure?") is there and every screen asks once per `n`. Continue switches them all on (each input's channels muted for a few seconds around the switch); Not now leaves them off until that channel's 48V is pressed. Refused when nothing waits. Since 25 Dec 2026 (Tom) `ask48` is not there, and the answer is refused, until the Scarlett's start-up reopen has been done (it drops the preamps and would forget the answer); the page also waits for its first copy of the rig. Nothing else ever switches 48 V on. |
| `mix.ch` | `c`, `key` (`fader`, `mute`, `pan`, `trim`, `gain` (the interface's own preamp Gain in dB, 7 Dec 2026; refused with a sentence unless the state's `gainOk` is true for the channel, which since 11 Dec 2026 it is on a Scarlett 4th gen whose helper runs; the state has `gain`, `gainSet`, `gainOk`, `gainMin`, `gainMax`, `gainNow` (what the unit has, when known) per channel and `mixer.preamp` with `control`, `name`, `show` and `status` (why the unit cannot be reached yet, or empty)), `inst` (true Inst, false Line: the socket's instrument switch, saved with the act; refused unless the state's `instOk`; the state's `inst` is -1 never set, 0 or 1, and `instNow` the unit's own; 11 Dec 2026), `air` (the Scarlett's Air: 0 Off, 1 Presence, 2 Presence + Drive, saved with the act; refused unless the state's `airOk` (how many modes, 0 none) is more than 0; the state's `air` is -1 never set or the mode, `airNow` the unit's own; 12 Dec 2026), `safe` (true or false: the Scarlett's Safe (Clip Safe), saved with the act; refused unless the state's `safeOk`; the state's `safe` is -1, 0 or 1, `safeNow` the unit's own; 12 Dec 2026), `auto` (true starts the Scarlett's own Auto Gain on the channel's input, false stops it; never saved, the Gain it leaves goes into the act; refused unless the state's `autoOk`; the state's `autoRun` says it is listening and `autoLast` how the last run ended: `Set`, `Too quiet`, `Too loud`, `At max`, `At min`, `Stopped`, `No answer`, or empty; 12 Dec 2026), `phantom` (48 V on that channel's socket, saved with the act since 12 Dec 2026: **true is refused unless the order also carries `"sure": true`**, which the page sends only after asking, Tom's rule; false needs nothing; refused unless the state's `phantomOk`; the state's `phantom` is the unit's own, read back, `phantomAct` the act's: -1 never set, 0, 1; 11 Dec 2026), `on`, `mon0`, `mon1`, `fill0` to `fill3` (the two fills; `fill2` and `fill3` are still taken but no longer heard: those two outputs are the in-ears now), `fx0` to `fx3`, `monTap0`, `monTap1` (that monitor send's own Pre or Post: 0 Post, 1 Pre; the state's `monTap` is the choice worked out, the monitor's own when the send has none), `fillTap0` to `fillTap3` (the same for a send to a fill or spare mix; the state's `fillTap`), `preTap` (where this channel's Pre sends to the monitors are taken: 0 before its processing, 1 after its EQ, 2 after its compressors; the state's `preTap`; all 7 Dec 2026), `link` (true makes this channel a stereo channel, this one its left side; the rig puts its right side on a spare channel that is not in use, the next one along when that is one, else the last free spare, and the state's `right` on this channel is that channel's number (0 = mono), whose `socket` is the page's **R from**; refused for an in-ear channel, a right side, or with no spare channel free; false hands the spare back, switched off; 7 Dec 2026), `iem` (0 ordinary, 1 or 2 an in-ear channel for that monitor), `socket` (the input socket the channel listens to, counted from 1, or 0 for none; 4 Dec 2026), `compKey` (the compressor's key: another channel's number counted from 1, or 0 for none; the state's `compKey`), `colour` (the strip's own colour: one of the words of `GR.stripColours`, or `""` for the colour of its sound; saved with the act, looks only; the state's `colour`; 23 Dec 2026), `eq` (which equaliser the EQ's place holds: `curve`, `console` or `program`; the state's `eq`; the state's `strip` always shows seven blocks, the chosen equaliser at the EQ's place, and `mix.param` sent to that place reaches the chosen one; each kind keeps its own settings; 28 Dec 2026, `docs/mixer.md`, "Three kinds of channel EQ"), an in-ear channel's own reverb `iemVerb` (on or off), `iemVerbAmount` (0 to 100, the steel plate's Mix since 28 Dec 2026; it was 0 to 10) and `iemVerbDecay` (0.5 to 5.5, its time in seconds; it was 0 to 10), `recLevel`, `recPan`, and `rec` whose value is `none`, `raw`, `effects`, `looper` or `processed`), `value` |
| `mix.out` | `o`, `key` (`level`, `mute`; a monitor's `knob`, true when its board knob (MON 1 or MON 2) is to turn and mute its in-ears output while that one is on a socket, false for the wedge (state `knobEars`; `knobTo` is the output the knob turns now; `docs/mixer.md`, "The MON knobs on the in-ears"); a monitor's `inEars`, which also makes it stereo on its pair of sockets, or mono as a wedge, and is refused on the rig's own sockets, where the in-ears are always on (`docs/mixer.md`, "The output sockets"); a fill's or (since 14 Dec 2026) a monitor's `follow` (true = the main mix's balance, `docs/mixer.md`, "One wedge for a duo"); `preFader` on any but the main; `socket`, the output socket it leaves on: 0 none, 1 to 8; on the rig's own sockets (state `mixer.rigSockets`) it is 1 to 4, Out 1 to Out 4, kept with the venue: the main mix on one socket is mono there and 0 puts it back on Out 1 + 2, a monitor or a fill is refused a socket the main mix is on, the output put on a socket has it to itself, and the in-ears are refused; the main mix's `mono`, one signal or left and right while it is on two sockets), `value`. Outputs are 0 main, 1 and 2 the monitors, 3 and 4 the fills, 5 and 6 In-ears 1 and 2 (state: `ears` is the monitor each belongs to, a monitor's `hasEars` says its in-ears output is live) Since 18 Dec 2026 `socket` -1 on the main mix (`o` 0) alone puts it on no socket, for festival direct outs; a socket chosen for it puts it back. |
| `mix.fx` | `f`, `key` (`ret`, `on`, `ear0` / `ear1` (1 Jan 2027: the effect's own level in that monitor's in-ears, a number of dB, or the word `monitor` to follow the monitor's send again, which the page sends on a double tap of the IEM fader or its **Follow** button; state `ear`, null while it follows), `duckKey` (a channel's number, 0 none), `duck` (0 to 24 dB), `duckThresh` (-60 to 0 dB), `duckRelease` (50 to 2000 ms) (Duck, 1 Jan 2027; live `mix.duck`, each slot's dip in dB, sent only while a slot has a key), `reset` (1 Jan 2027: name, colour, effect and EQ back to a fresh slot's and a loaded song's own effect for the slot is set aside; on, levels, in-ear levels, Duck and every send to it stay), `remove` (1 Jan 2027: the slot goes back to how one starts, switched off, every channel's send to it is taken away and so are the loaded song's own sends to it and its own effect for it (the song's file untouched) and the state marks it `spare` so the screens leave it out until `on` adds it again; its `ret` stays), `mon0`, `mon1`, `fill0` to `fill3`, `recLevel`; `colour` (28 Dec 2026), the slot's own colour, one of the strip colour words or "" for none, looks only; `type` (18 Dec 2026), whose `value` is the id of the reverb or delay it should be, one of `mixerFxChoices` in `src/Mixer.cpp`, which are the entries of the state's `fxCatalogue` that have a `slot` (`Reverb` or `Delay`: the page's Type drop-down); and `lowCut`, `highCut`, which since 7 Dec 2026 move the HPF and LPF of the effect's EQ: the page no longer sends them; `spatial` (28 Dec 2026), `value` `front`, `mid`, `back` or `room`: the slot becomes Tom's front, middle, back or room reverb, the classic digital reverb with E/L on and that one's settings, the HPF and LPF of its EQ set, and named so if it still had its "FX N" name; its sends, return and on switch are left; `docs/mixer.md`, "Front, back and room reverbs"), `value` |
| `mix.order` | `c`, `order`: every place in the channel's `strip`, first to last (the state's `order`, Rearrange, 3 Dec 2026). Refused unless each block is there once. The rig warms the new order up unheard and fades across |
| `mix.param` | `where` (`ch`, `out`, `fx`, `fxeq`, `rec` for the recording mix's own chain), `i`, `slot`, `id` (`on` switches the block), `value` |
| `mix.rta` | The EQ curve's live picture. `where` (`ch`, `out`, or `off` to stop), `i`, `before` (true = before its EQ), `fast` (8 Dec 2026; since 16 Dec 2026 the page draws the slow and the quick picture together and no longer sends it; still taken, and the live `rta` still says it). The page asks again every two seconds; the rig stops five seconds after the last ask. The picture comes in the live data as `rta` |
| `mix.preset` | `kind` (`act`, `venue`, `monitors`), `name`. For a venue, `last` (true) loads it as it was left last time instead of as it was saved (4 Dec 2026); refused when there is no such copy |
| `mix.name` | `c`, `name`: the channel's name in the act (4 Dec 2026). With `song` (true) it is the channel's name for the loaded song alone, written into the song's file; an empty `name` then takes the song's line out With `f` in place of `c` (28 Dec 2026) it names one of the mixer's four effect slots, in the act; an empty name is refused. |
| `mix.guardReset` | No more: brings the mixer back after it silenced itself (the feedback guard; live `howl` shows a red **MIXER SILENCED · RESET** chip on every screen, 8 Dec 2026; `docs/mixer.md`, "When the mixer silences itself"). Refused when there is nothing to reset. |
| `mix.foh` | The FOH fader (10 Dec 2026; `docs/mixer.md`, "The FOH fader"). `key`: `level` (`value` in dB, -90 = off, to +10) or `mute` (`value` true or false; refused with the mixer off). State `mixer.foh` (`level`, `mute`); live `fohMute` shows the red FOH MUTED chip on every screen. |
| `mix.direct` | Festival direct outs (18 Dec 2026; `docs/mixer.md`, "Festival direct outs"). `c` (channel, 0-based) and `socket`: 0 = none, 1 to 4 = Out 1 to Out 4, 5 to 8 = IEM 1 L, IEM 1 R, IEM 2 L, IEM 2 R. Kept with the venue. Refused on the main mix's socket, for an IEM channel and on the test interface (the CQ). A wedge or fill on that socket goes to none; on an in-ear jack that In-ears output is off until the direct comes off. State: each channel's `direct` (0 to 8) and `directOn` (heard now). Refused in gig mode. |
| `mix.muteIn` | `on`: Mute inputs for a set break (5 Dec 2026; `docs/mixer.md`, "Mute inputs"). Every channel's live sound fades out; break music, Bluetooth and playing loops carry on; no channel's own mute changes. Refused with the mixer off. State `mixer.inMute`; live `inMute` (the red INPUTS MUTED chip in the top bar of every screen, whose tap sends `on` false) |
| `mix.bank` | Tom's own fader banks (5 Dec 2026; `docs/mixer.md`, "Your own fader banks"). `i`: the bank from 0, or one past the last to make a new one (up to `maxBanks`); `name` (up to 16 letters) and `items`: its faders in order, as the page names them (`ch0` to `ch11`, `fx0` to `fx3`, `out0` to `out4`, `bt`), each once, up to `maxBankFaders`. With `remove` (true) the bank `i` goes. No fader moves; the act is marked as changed. State: `mixer.banks` (each `name` and `items`), `mixer.maxBanks`, `mixer.maxBankFaders` |
| `mix.save` | `kind` (`act`, `venue`, `monitors`), `name` |
| `mix.forget` | `kind` (`act`, `venue`, `monitors`), `name`. Deletes a saved set-up (8 Dec 2026): its file is moved into the folder `Deleted` beside it, never destroyed; what is loaded stays loaded and is marked changed; refused for a name that is not there. The page asks first |
| `mix.keepFx` | `f`, and `default` true to write Default sounds instead of the loaded song (the Setup page's **Save as default**) |
| `rec.start`, `rec.stop` | Start a recording, and stop it. Refused when it is already so |
| `rec.set` | `key` (`main`, `mix`, `fx`: which mixes are written; `check`: the raw copy for a virtual soundcheck; `level`: the recording mix's level in dB; `studio`: the recording mix on OUT 1 and 2 for studio monitors, in place of what is there, never saved, off by itself a minute after nothing plays; `studioDb`: its level, -60 to +6, the Speakers knob; `phone`: the phone feed on or off; `phoneDb`: its level in dB, -40 to +12, kept by the rig and not the act, 14 Dec 2026; `hear`: true puts the recording mix on the main speakers in place of the main mix, at the main's level, never saved, state `mixer.rec.hear`, 27 Dec 2026; while it is on live `hear` is true and every screen shows the amber **REC MIX ON MAIN** chip, a tap on which sends it false, 28 Dec 2026; `lufs`: starts the loudness meter's Integrated figure afresh, no value needed, 28 Dec 2026, live `rec.lufs` is [Momentary, Short-term, Integrated] LUFS and live `rec.gr` each master-chain block's meter, state `mixer.rec.order` the order the blocks work in; `watch`: sent once a second by a screen with the Rec mix page open, it keeps the recording mix worked on for three seconds so its meters move with nothing recorded, no value, saves nothing, live `rec.vu` is each side's VU in dB against full scale, 0 VU on the page at -18 dB; `order`: the master chain's own working order, a list of every slot number once, or `"standard"`, saved with the act, state `mixer.rec.orderStd` says whether it is the standard), `value` |
| `check.start` | `name` (a recording from the state's `recordings.list`), `loop` (round and round; left out = yes), `loops` (make the recording's looper presses, kicks, effect switch presses and pedal moves again; left out = yes): plays its raw files through the rig as a virtual soundcheck |
| `check.stop` | Stops the soundcheck, a paused one too. Refused when none is playing or paused |
| `check.pause` | The soundcheck controls (18 Dec 2026, `src/SoundcheckDeck.h`, `docs/recording.md` "The soundcheck controls"): holds the place; the sockets hear what is plugged in. Refused when nothing plays |
| `check.play` | Play after a pause: on from the place, or from the song's start if a loop had been started in that song. Refused when nothing is paused |
| `check.next`, `check.prev` | The start of the next song (round to the first when going round); the start of this song, or the one before in a song's first three seconds |
| `check.song` | `n` (from 0, an index into live `check.songs`): the start of that song |
| `check.repeat` | `on`: this song plays to its end and starts again, until off |
| `check.startAt` | `n` (a song, from 0), `t` (seconds; left out = back to where the song was opened), `play` (yes = then play from there): moves where that song starts in every jump, Repeat and Rec. Held between where the song was opened and its first looper press (`lo`, `hi` in live `check.songs`, `b` = the start now); kept in the recording's `Song starts.txt` |
| `check.listen` | `t` (seconds): the listening cursor. Plays from there once with the looper left out (kicks, effect switches and the pedal are still made); live `check.listen` says so. Any jump to a song's start brings the loops back. Rec is refused meanwhile |
| `check.moves` | `on` (yes or no), `undo` (yes), `clear` (yes): the moves remembered between passes of a remix (`src/MixMoves.*`). `on` has them made again while the soundcheck only plays (the Remix window asks; refused with no soundcheck in hand; off again when it stops); `undo` takes back the last pass that noted any; `clear` forgets them all (Undo brings them back). Undo and Clear are refused while a soundcheck's Rec runs. Live `check.moves` = `n` (how many), `on`, `undo` (how many Undo would take back, or -1). |
| `check.block` | `id` (from live `check.blocks`): loops that recorded loop by itself, from the raw files through everything as it is now (29 Dec 2026, `docs/recording.md`, "Loop blocks"). The soundcheck is held meanwhile. Refused with no soundcheck in the player, while Rec runs or Keep or Discard waits, and at another sample rate |
| `check.under` | `id`, `on`: that loop plays under the section, or not |
| `check.section` | `t` (seconds: where it starts, moved to the nearest bar when the song's bar is known and a loop is ticked), `turns` (how many turns of the shortest ticked loop) or `secs` (its length with no loop ticked): loops that piece of the recording with the ticked loops under it |
| `check.blockStop` | Stops the looping; the soundcheck stays held (`check.play` carries on with the song) |
| `check.rec` | The player bar's Rec on a soundcheck (28 Dec 2026, `docs/recording.md`, "Recording a soundcheck again"): `name` (left out = the one playing), `stems` (yes or the word `ch` = a file per channel and effect too; the word `layers`, 29 Dec 2026 = each channel's live sound and a file for every loop and every overdub, `docs/recording.md`, "A stem for every loop and overdub"; the word `raw` = every socket raw and every loop and overdub as a raw file, "Raw stems that still play the loops"), `song` (from 0: that song alone; left out = the whole recording), `now` (yes = from where the soundcheck is playing, nothing started again: to the end of this song or until `check.recStop`). Without `now` it plays from the start, once, through the mix as it is now and records a new recording, which stops by itself at the end. Live `check.rec` while it runs, `check.made` = the new recording's name once it has stopped |
| `check.recStop` | Rec pressed again: the new recording ends here and waits for Keep or Discard; the soundcheck plays on. Refused when no soundcheck is being recorded |
| `check.keep`, `check.discard` | Keep or Discard (Tom, 28 Dec 2026): the answer for the recording named in live `check.made`. Discard deletes it. Refused when nothing waits |
| `master.open` | `name`: opens a recording's "Recording mix before mastering" file in the master player (`src/MasterPlayer.h`, `docs/recording.md`, "Mastering a recording again"). It stands in for the recording mix where the mastering chain begins, and Studio goes on. Refused while recording, soundchecking or testing, with the mixer off, or when the recording has no such file |
| `master.close` | Closes it; the recording mix is the live mix again and Studio goes off |
| `master.play`, `master.pause` | Play and hold. Refused with nothing open (every `master.` order but `open` and `peaks` is) |
| `master.seek` | `t` in seconds: play from there |
| `master.section` | `a`, `b` in seconds: the section to loop or to master; under a quarter of a second clears it |
| `master.loop` | `on`: the section (or the whole file) round and round |
| `master.rec`, `master.stop` | Writes a new master of the section, or of the whole file, into the recording's folder as `Master <time>.wav`; it starts two seconds early so the compressors have settled and stops by itself. Stop ends it early (the file's name then ends "(cut short)") |
| `master.discard` | Deletes the master just written (Keep or Discard) |
| `recs.client` | `name` (a recording), `file` (one of its `masterList` files; left out = the newest master): makes the client copy, an MP3 at 320 kbps named "<song> - <date>.mp3" in the same recording's folder (`src/ClientCopy.h`, `docs/recording.md`, "The client copy"). Live `client` (`on`, `done`, `now`, `result`, `file`, `failed`) follows it. Refused while anything is being recorded, while a master is being written, in gig mode, and when the recording has no master |
| `master.peaks` | Changes nothing: the answer's `master` holds `ready`, `peaks` (600 heights for the timeline) and `songs` (`t`, `song`) |
| `gig.set` | `on`: gig mode (`docs/gig-mode.md`). While on, every order that changes a saved set-up (`GigMode::changesSetUp`, the same list as `GR.gigRefuses` in `remote/core.js`) is refused with a sentence; the state's `rig.gig` says which |
| `recs.keep` | `name`, `on`: a kept recording is never cleared or deleted |
| `recs.delete` | `name`. Refused for a kept one, and for one that is being recorded or played |
| `recs.clear` | `copied` (yes = only the ones copied to USB; no = all): deletes every recording that is not kept |
| `recs.copy` | `names` (left out or empty = every one not copied yet), `drive` (a name from `recordings.drives`). Refused while recording or soundchecking |
| `recs.cancel` | Stops a copy |
| `backup.make` | `place` (a name from `backup.places`: a USB drive, or `This computer`). Copies songs, presets, mixer set-ups and settings there, each read back. Refused while recording or soundchecking. Live `backup` shows it |
| `backup.restore` | `place`, `name` (a backup on it). Reads it into the settings folder's `Restore pending`; it is put in place at the next start (`backup.pending`) |
| `backup.cancelRestore` | Forgets a restore that is waiting |
| `backup.cancel` | Stops a backup or restore being read; nothing half-done is kept |
| `backup.restart` | Closes the app and opens it again (on the rig through its launcher), half a second after answering so the page hears the answer first (8 Dec 2026). Refused while a copy runs or while recording |
| `notes.set` | `text`: the Rig screen's Notes, up to 20,000 characters (empty deletes the file) |
| `start.reset` | The start-up check's **Check again**: every input socket starts again unheard (`AudioEngine::resetInputHeld`) |
| `screens.send` | `on`: switches **Send to the board's screens** on or off, as the Switch screens tab's tick does, and keeps it (18 Dec 2026, so Claude on the rig computer can test the footswitch screens with nobody at the window). The answer says whether the controller is answering. No button on the page |
| `health.testDay` | `on` (true when left out), `d` a day like `2026-12-18` (left out: today). Marks a day as a **test day** (18 Dec 2026): it is left out of both sides of the History card's comparison and the Trend line, and its counts stay listed. Refused for a day the rig did not run. Page: **Today is a test day**, or a tap on a day's name |
| `health.log` | The Rig screen's **History** card (`docs/health-warning.md`). The answer has `log`: `text` (the last 7 days against the 30 before), `rising`, and `days` (the last 14 days the rig ran: `d`, `h` hours, `drop`, `hot`, `peak`, `starts`, `crash`, `test`) |
| `health.test` | **Test the warning**: the top bar's chip shows TEST for ten seconds. Nothing is counted |
| `clock.shift` | `min`: shifts the clock the screens show by that many minutes (up to 14 hours either way). The computer's own clock is never touched. Remembered in `clock.txt` |
| `clock.reset` | **Reset**: takes the shift off |
| `bright.mode` | `mode`: `"day"`, `"night"` or `"saver"`: the screens' brightness set-up (`docs/brightness.md`). Remembered in `brightness.txt` |
| `bright.set` | `what`, `value`: `main` or `sw` (the level of the set-up in use, 10 to 100), `wake` (true or false), `wakeSec` (3 to 120), `mainHow` (`"picture"`, `"ddc"` or `"wire"`), `swHow` (`"picture"` or `"backlight"`), `auto` (Night by itself: `"off"`, `"sunset"` or `"time"`), `nightAt` (minutes after midnight), `saverAuto` (true: Saver by the power sense wire), `lat` and `lon` (the place sunset is worked out for). Only these ways of dimming can be chosen: the page can never name a program to run |
| `bright.wake` | A touch on the board's own screen: lights a dimmed main screen up to its Day level until Wake's seconds have passed with no more touches. Refused while the controls are locked |
| `audio.open` | `buffer`, `rate` (either may be left out): open the interface in use again at that buffer and rate, for a test (11 Dec 2026, so Claude on the rig computer can run the tests with nobody at the window). Not remembered for the next start. Refused while a test runs |
| `audio.latency` | `sizes` (a list of buffer sizes, or none for the one in use), `returns` (a list of returns 1 to 8 for the ping, or none for as the window has it): the **Measure latency** button. Refused while a test runs. `stop`: true ends a measurement part way |
| `audio.glitch` | `on`, `returns` (as above): the **Glitch check** button. `input` (1 to 16, the interface's own socket; 12 Dec 2026): watch only that input for the tone, for a lead from an output into a socket instead of the Scarlett's Loopback (its own copy of OUT 1 and 2, which can show breaks the sockets may not carry). An input asked for may carry up to 4% of other sound (2% otherwise). Left out = the best input found; on a Scarlett a clean socket always wins over the Loopback. Sent while the check runs, it listens afresh. Never saved |
| `audio.rate` | `rate` 96000 or 48000: the emergency rate switch (12 Dec 2026, Tom's idea). Opens the interface again at 96 kHz / 64 or 48 kHz / 32 and **remembers it** for the next start; loops are cleared. Refused while recording, soundchecking or testing, and on the self-test's pretend device; if the interface will not take it, it goes back to the rate it had |
| `audio.inputs` | `layout` `"scarlett"` or `"straight"`: the **Scarlett inputs** switch (12 Dec 2026, `src/InputPatch.h`, `docs/linux-setup.md` "The Scarlett's inputs"). Kept in `input-patch.txt`; acts at once on a Scarlett that is open, else kept for when one is |
| `audio.tests` | Reads both tests. The answer has `tests`: `measuring`, `status`, `rate`, `buffer`, `ins`, `outs`, `latency` (one row per size: `buffer`, `rate`, `pings`, `driverMs`, `heard`, `ms`, `input`, `analogue`, `dropouts`, `problem`) and `glitch` (`on`, `state`, `input`, `analogue`, `glitches`, `breaks`, `seconds`, `lostSeconds`, `levelDb`, `only`: the input asked for, 1 to 16, or 0). Changes nothing |
| `spare.mark` | **Mark as good**: copy the whole system as it is now to the spare drive (`docs/spare-drive.md`). Takes nothing else: whatever more the page sends is not read, and the one thing started is fixed in the rig. Refused when no spare drive is set up, while a copy runs, while recording or a virtual soundcheck, and when the computer is running from the spare |
| `wifi.show` | The rig's own hotspot: answers `name`, `password` and `code` (a join code, an SVG picture in base64, empty without qrencode). **Only for the rig's own screen** (a request from this computer, 127.x; the server sets `_here` and overwrites whatever the page sent): any other device is refused. Never kept or logged (`docs/rig-wifi.md`, "The password: on the rig's own screen") |
| `wifi.hotspot`, `wifi.home` | Tom's override (13 Dec 2026): **Use rig Wi-Fi** (the hotspot now, a test of up to 4 hours that comes back by itself) and **Back to home Wi-Fi**. Same rule: only from the rig's own screen. Set going as the script's own job; the answer comes at once |
| `wifi.password` | `password` (8 to 63 ordinary letters, numbers or signs, no space at either end): the hotspot's new password. Same rule: only from the rig's own screen. A hotspot that is on starts again with it a few seconds later |
| `recover.keep` | `on`: crash recovery's **Keep loops** (`docs/crash-recovery.md`). Off removes every kept loop from the drive at once. Remembered in `recovery.txt` |
| `pages.set` | `key`, `value`: the page turner (`docs/page-turner.md`). Keys: `on`, `output` (empty = the rig's own page turner, otherwise a name from the state's `pages.outputs`), `kind` (`"cc"`, `"note"` or `"program"`), `channel` (1 to 16), `first` (the number of the first of the four messages), `songs` (`"automatic"`, `"songbook"` or `"rig"`) |
| `pages.turn` | `action`: 1 page down, 2 page up, 3 next song, 4 previous song, as the PAGE switch asks for them. The answer's note says what became of it |
| `pages.mode` | `mode`: 1 Bluetooth MIDI, 2 Bluetooth keyboard, 3 both. Refused unless the rig's own page turner is connected |
| `bring.on` | `stage` (0 Controller, 1 Power, 2 Screens, 3 Switches, 4 Knobs, 5 Kick pad): the Board check's page is open on that stage. Asked again every second; three seconds after the last one the rig hands the board's switches, knobs and small screens back. Changes nothing a window shows |
| `bring.off` | The Board check's page was left: everything is handed back now |
| `bring.aim` | `stage`, `i`: the screen, switch or knob to ask for next (a tap on the page's picture) |
| `bring.volts` | `id` (`power` or `powerload`), `v`: a multimeter reading of the screens' 3.3 V, in volts |
| `bring.screen` | `i`, `seen` (1 its own number, 2 dark, 3 lit with no picture, 4 another number, 5 broken picture, 0 not looked at): what a small screen shows |
| `bring.screens` | Every screen shows its own number |
| `bring.fail` | `stage` (3 or 4), `i`: "I did it and nothing happened" for a switch or a knob |
| `bring.reset` | `stage` (left out: every stage): starts it again from nothing |
| `bring.report` | Answers with the Board check's part of the report in `note` |
| `pages.forget` | The page turner forgets the tablet it is paired with. Refused unless the rig's own page turner is connected |
| `exp.move` | `pos` 0 (heel) to 100 (toe): moves the expression pedal as a foot would (blend, wah, the BASS switch's guitar), with or without a pedal learned. Answers the `pos` the rig now has. So Claude on the rig can test with nobody at the board. Refused while locked |
| `book.pick` | `id`: opens that song of the songbook, and loads its sounds unless that is switched off (`docs/songbook.md`) |
| `book.step` | `by` 1 or -1: the next or previous song of the list showing |
| `book.list` | `kind` (`all`, `folder`, `set`) and `name`: which songs the song column lists |
| `book.get` | `id` (empty = the open song): the answer's `chart` holds the song's details, its text and its `lines` with the chords already moved |
| `book.save` | `id` (empty = a new song) and any of `title`, `artist`, `key`, `text`, `transpose`, `capo`, `seconds`, `zoom`, `pause`, `program`, `song`. The answer's `book.id` is the song's id, which changes with its title |
| `book.remove` | `id`: moves the song's file to the songbook's Deleted folder. Refused in gig mode |
| `book.folder` | `do`: `add`, `rename` (`name`, `to`), `remove` (`name`), `put` (`id`, `name`, `on`) |
| `book.setKey` | `id`, and `transpose` and/or `capo` (0 to 11): the song's key in the setlist that is open, for that setlist only. `own: true` takes it off. Refused when no setlist holding the song is open |
| `book.set` | `do`: `save` (`name`, `date`, `ids`, `was`), `add` (`name`, `id`), `remove` (`name`) |
| `book.scroll` | `do`: `start`, `stop` or `toggle` the auto scroll |
| `book.turn` | `by` 1 or -1: a page down or up on every screen showing the song |
| `book.opt` | `key` (`pause`, `usual`, `start`, `sounds`) and `value`: the songbook's own choices |
| `book.upload` | A Songbook Pro backup in pieces: `part`, `of`, `data` (base64, at most 240 KB a piece), `replace`. The last piece's note says what came across. Refused in gig mode |
| `book.search` | `words`: looks for a song on Ultimate Guitar; the versions found arrive in state `book.found` |
| `book.fetch` | `url`: fetches one song from Ultimate Guitar (only that site's own addresses) and holds it unsaved; state and live `book.waiting` name it (a new fetch lets one still waiting go first) and `book.get` with `"waiting": true` gives it to draw |
| `book.keep` | saves the fetched song that waits and opens it |
| `book.drop` | forgets the fetched song that waits; nothing is saved |
| `book.own` | `id`: gives the song a rig song of its own, copied from what is loaded now. Refused in gig mode |
| `exp.learn` | Starts learning the expression pedal (rock it, click its toe switch). Refused on a rig with no pedal input |
| `exp.done` | Ends Learn and keeps what it found; answers with the line in `note`. Refused when Learn is not running |
| `exp.swap`, `exp.forget` | Turns the pedal's heel and toe round; forgets the pedal and its toe switch. Both saved. Refused while learning or with no pedal |
| `stomp.set` | `key` (a knob of state `stomp.knobs`: `level`, `touch`, `click`, `pitch`, `length`, `width`, `low`, `mid`, `midhz`, `high`, `punch`) and `value`: the Stomp page (docs/kick-pad.md, "The Stomp page") |
| `stomp.voice` | `voice` (0 Classic, 1 Tight, 2 Deep): the stomp's built-in sound, with its own Pitch, Length, Click and Width |
| `stomp.rec` | `name`: a recording in the Kick sounds folder plays instead (empty = the built-in sound). A name only, never a path |
| `stomp.hit` | `strength` (1 to 127): the TAP pad plays one kick |
| `stomp.save`, `stomp.load` | `name`: saves the stomp as it is now as a Stomp preset, or loads one. Save is refused in gig mode |
| `stomp.song` | `name` (a Stomp preset, or empty), `default`: writes `stomp =` in the loaded song (or Default sounds) and loads it. Refused in gig mode |
| `tune.list` | `name` (a recording): answers in `answer` the recording's raw files (`file`, `socket`, `tuned`: its tuned copy is in use). `docs/vocal-tune.md` |
| `tune.open` | `name`, `file` (one of those raw files, never a path): opens it on the Tune vocal page; the song's pitch is read in the background (state `tune.busy`, live `tune.prog`). A file that cannot be opened leaves the open one as it was |
| `tune.here` | The page is still open (once a second; without it the player stops after 3 s) |
| `tune.close` | Closes the page's vocal |
| `tune.song` | `i`: the recording's song to work on (state `tune.songs`) |
| `tune.set` | `key` (`key`, `scale`, `ref`, `amount`, `speed`, `tol`, `reach`, `gate` (a number or `auto`), `s1on`/`s1ms`/`s1am` to `s3...`) and `value`: the song's settings; the song is sung again |
| `tune.find` | Sets Key, Scale and Ref from what was sung (state `tune.found`) |
| `tune.play`, `tune.stop` | `from` (seconds into the song): the vocal alone on OUT 1 and 2. Play is refused while recording, soundchecking, capturing or on a CQ |
| `tune.orig` | `on`: hear the raw vocal in place of the tuned one |
| `tune.loop` | `from`, `to` (seconds; both 0 clears): play that stretch round and round |
| `tune.level` | `db`: the player's level |
| `tune.lines` | `from`, `to`, `n`: answers `sung`, `tuned` (MIDI notes, 0 where unvoiced) and `held` for the picture |
| `tune.keep` | Writes the song into `<raw name> tuned.wav` (made the first time as a copy of the raw file); the raw file is never written |
| `tune.back` | Copies the song's raw sound back into the tuned copy |
| `tune.use` | `tuned`: the soundcheck plays the tuned copy (true) or the raw file (false) in that socket |
| `rig.off` | `sure` (must be true): shuts the rig computer down (above, "Shut down"). Refused while recording and on any computer but the Linux rig |
| `break.play` | `name` (a mix from the state's `breakMusic.mixes`; left out = the last one), `fromStart` |
| `break.stop`, `break.up`, `break.down` | |
| `break.level` | `value` (dB) |
| `bt.on` | `on` (the Bluetooth fader's switch; refused with the reason on a computer that cannot play the phone's sound) |
| `bt.level` | `value` (dB; the Bluetooth fader) |
| `break.set` | `key` (`fadeDown`, `fadeUp`, `onSwitch`, `onSong`, `onSound`, `soundDb`), `value` |
| `knob` | `do` (`left`, `right`, `push`, `hold`): the venue knob, ENC 5 |
| `tuner.on` | `on` |
| `tuner.set` | `key`, `value`. Keys: `socket` (0-based, -1 = whichever guitar is played), `reference` (Hz), `silence` (`"guitars"`, `"main"` or `"nothing"`), `channel` (with `name`: a mixer channel's name; `value` true = it goes silent while tuning), `monitors` (true = the monitors keep the guitars), `fullScreen`, and the older `mutes` (true = the guitars, false = nothing) |

Every value is checked and limited by the rig, whatever the page sends. A venue loaded from
the page goes through the same safe load as on the Mixer tab (it fades in and never jumps up).

**Rules that keep it safe.**

- The server is off unless Tom ticks the box. Off, no socket is open and no timer runs.
- Nothing in it runs on the audio thread. A switch press goes in the same way as a click on
  the app's own on-screen switches; everything else is carried out on the message thread.
- The page's meters take the mixer's peak readings, the same ones the Mixer tab shows, so with
  both open each sees some of the peaks. That only affects how the meters look.
- A layout from the page is read by `layout::fromJson`, which limits every number, before it
  reaches the looper. The looper itself was not changed for the builder.

**Adding an order:** add it in `RemoteApi::command` (or one of its three helpers), add the
same order to `remote/demo.js`, a row to the table above, and a check in `RemoteSelfTest.cpp`.

**Changing what the state holds:** change `RemoteApi::state`, then run the app and
`python3 tools/remote_demo.py capture http://127.0.0.1:8080` on a machine with the songs and
presets the demo should show, so the demo's copy has the new part. The self-test fails if the
demo's copy is missing a part the real state has. (The capture loads every song in turn:
never run it against a rig that is in use.)

**Trying it in a cloud container** (no screen, no audio):

```
GIGRIG_REMOTE=8080 xvfb-run -a build/GigRig_artefacts/Release/GigRig &
curl --noproxy '*' http://127.0.0.1:8080/api/live
python3 tools/remote_demo.py build demo.html      # the one-file demo page
```

`GIGRIG_REMOTE=<port>` switches the server on for that run without touching the saved tick.

### The gear faces (2 Dec 2026)

**The lettering, closer to the gear's own (28 Dec 2026, Tom: "match the text style ... a little bit more realistic").**
Looks only: no setting, order or sound changed. Two more typefaces ride in `remote/desk-font.css` beside the desk one
(made by `tools/make_desk_font.py` from `tools/fonts/`, both SIL Open Font Licence, letters and digits only):
**`GearWide`** (wide rounded letters) and **`GearScript`** (a brush script). What uses them, all in one block of
`remote/app.css` ("Lettering closer to the gear's own"), placed before the phone tiers so those still win:

- **A compact pedal** prints its name in `GearWide`; a two-word name is stepped down to the right with the model number
  tucked under its end (`gf-two`, made in `nameEl` in `remote/gear.js`), the arrows beside OUTPUT and INPUT are bold, and
  the maker's word is pressed into the rubber pad as an outline. The pad is a little shorter under a two-line name, so
  the pedal is no taller than before. **Since 30 Dec 2026 the seven compact pedals use their own block instead** (below).
- **The compact pedals, matched to photos** (30 Dec 2026, Tom: "a much better match"; the late-1980s boxes; Tom's photos
  are never in the repository). Looks only, except the vibrato's new Rise Time (`docs/effects.md`). A fourth typeface,
  **`GearRound`**, made by `tools/make_desk_font.py` from Urbanist (SIL Open Font Licence, `tools/fonts/`): heavier, wider,
  with taller small letters, the round geometric lettering those boxes print. The name is fitted to the plate's width
  (`roundName`, `roundWidth` and `roundFit` in `remote/gear.js`, measured once the font has loaded): one word centred and
  large, two words stepped (first left, second right) with the model number in `GearWide` under the end. **The maker's
  mark on the rubber pad** is the SVG from Tom's own `Gear logos` folder (`GR.gearLogo`, the maker's file named by his
  `Gear names.txt`; "The makers' logos" below), drawn pressed into the rubber (`gf-emboss`); without one the pad shows the
  maker's word as before. Knobs: a fluted skirt with a metal cap (`gk-boss` in `remote/app.css`; gold on the tremolo,
  champagne on the overdrive, white on the flanger and gate) and printed dots at the ends of the turn (knob option `pips`,
  given by `control()` to every big or middle compact knob with no marks of its own; a face with `noon` gets a third at
  noon). Other new knob options any face may use: `markR` (how far out the marks are printed) and `minmax` (MIN and MAX
  under the ends). New decos: `reduce` (a lamp lit while the face's own meter, live `fxm`, shows more than 1 dB of
  reduction: the gate's REDUCTION) and `gescale` (the graphic EQ's +15, 0, -15 column). A face may name its foot lamp
  (`check`, the gate's CHECK/MUTE). The rules are one block at the end of `remote/app.css` ("The compact pedals, matched
  to photos"); inside a compact pedal's body a phone rule is `@container (max-width: 340px)`, because the body is itself a
  container and is under 400 wide even on the board. **A setting in Hz under 10 now shows up to two decimals**
  (`shortHz`: 0.35 Hz, not "0 Hz"; on every face), and printed Hz marks under 10 one decimal.
- **The steel plate reverb** (28 Dec 2026) is drawn from Tom's photo of the plug-in copy's panel and brought three
  things to `remote/gear.js` that any later face may use: a third typeface in `remote/desk-font.css`, **`GearNarrow`**
  (Barlow Condensed Medium: the tall narrow lettering a studio panel is printed in, at a lighter weight than `Desk`),
  and three controls: `w: 'tgauge'` (an upright gauge with a printed scale, a red needle that can be dragged, and a
  **-** and **+** under it; the scale's places are `SCALE_TG`), `w: 'hslide'` (a slider on its side that clicks from one
  choice to the next, each printed under its place; `red` says which are printed in red) and `w: 'pointer'` (a pointer
  knob under its letters: touch a letter, touch the knob for the next, or slide a finger across). A face can also give
  a knob its own way of writing its figure (`say`), print another word than the setting's name over it (`print`: both
  Equalizer knobs say GAIN, the Adjust knob still calls them LF Gain and HF Gain), and place the name, the maker's
  badge and the small line apart (`NAMEB`, `BRAND`, `SUBLINE`). On an upright tablet or a phone on its side the
  panel's seven parts fold into two rows, on an upright phone into four (the container rules at the end of its block
  in `remote/app.css`). `tools/face_shots.js` photographs it in a mixer slot as well as in a chain.
- **The green overdrive's** name is tall and narrow (the `Desk` typeface); the acoustic body pedal, the clean boost and
  the noise snare use `Desk` too, in place of a narrow font most tablets do not have.
- **The five pedals made from their circuits, drawn again (30 Dec 2026).** Tom: "an exact match" with the real pedals. Each face was
  put beside a photo of the original at least twice and corrected, with the places of the parts measured from the photo:
  - **The round fuzz from its circuit** (`facefuzz`) is now the 1966 look: duller hammered red, the raised hump at the top with In and Out,
    Volume and Fuzz with their words bent round the knobs, the name rising across the middle, the wide black mouth round the switch and
    the maker's plate along its smile (the plate's words come from Tom's file only). No strip: the original has two knobs.
  - **The green overdrive** (`ts`) is the tall box of the original: Overdrive and Level at the top, Tone below between them, dots for
    its scale, OUTPUT and INPUT written on the frame's sides, the jacks and the step. Low and Circuit stay on the strip.
  - **The vibe console** (`lampvibe`) is the 1969 console: grey hammered box, black panel with a white line round it, Volume and
    Intensity with their MIN. to MAX. scales, the red and white Chorus / Vibrato rocker between its two screws, the fuse holder, the
    pilot lamp, the sockets (Instruments 1 and 2, Output, Foot Control) and Power Sw. Speed is on the strip: on the original it is
    the foot pedal.
  - **The wah from its circuit** (`circuitwah`) is drawn as the pedal the Model setting copies, from above as the foot sees it, toe at
    the top (`faceOf` and `wahSixties` in `remote/gear.js`): **Classic** the black pedal of today, its plate on the toe end of the base
    drawn folded up in front of the toe, ribs along the treadle; **Sixties** the 1967 pedal, brown crinkle base, chrome treadle frame,
    brown ribbed rubber and the maker's word in the middle. Change Model and the face changes. **The Sixties treadle, second try**
    (Tom, 30 Dec 2026: the word was sideways and in the wrong letters): two photos of the 1967 pedal and the reissue, straightened to
    a top view, show the word **stacked down the treadle, each letter upright to the player, its first letter at the toe**, in a smooth
    panel from a fifth of the way down to near three quarters; the ribs run toe to heel over the whole rubber, and two narrow strips
    beside the panel carry the jacks' words stacked the same way (AMPLIFIER on the left, INSTRUMENT on the right). The word itself is
    the maker's wordmark, so it is Tom's own file `Gear logos/<the circuitwah line's name> art.svg` (the gold overdrive's rule: the whole
    stack of letters as it sits on the pedal, stretched to the box the letters fill on the 1967 photo); with no file the face stacks
    the letters of the maker's name (or WAH) in a wide serif face. The treadle still
    tilts under a finger. Model and the rest are on the strip; the on switch is a plain button under the pedal (on the real one it is
    under the toe). Classic takes Tom's `wah` line for its name (the same pedal), Sixties the `circuitwah` line. The old `wah` is untouched.
  - **The gold overdrive** (`horseman`) is the lid as it is: the three knobs across the top, the lamp, the figure on the left and the
    switch with the name on the right. The figure is Tom's own picture when his `Gear logos` folder has a file named
    `<the face's name> art.svg` (the name on his names line for `horseman`, then ` art.svg`; read the same way as a logo, below);
    without one it is our own line drawing of a figure from the old stories (`HORSEMAN` in `remote/gear.js`), not a tracing of
    anyone's artwork. The old `klon` face is unchanged.
- **The round fuzz from its circuit** (`facefuzz`, 30 Dec 2026) is the round fuzz's face with no strip under it: the original has two knobs.
- **The blue overdrive from its circuit** (`bluescircuit`, 30 Dec 2026) is the first blue overdrive's face (class `f-bd`) with no strip under it: the original has three knobs.
- **The gold overdrive** has a horseman on the left of its lid (`X ('horseman')`, `HORSEMAN` in `remote/gear.js`: our own
  line drawing of a figure from the old stories, not a tracing of anyone's artwork), its switch and name on the right.
- **The vibe unit, the amp-in-a-box and the amp's own panel** write their names in `GearScript` (they asked for a brush
  script that no Android tablet or Linux screen has, and fell back to plain italics there).

The rule about makers stands: no maker's name, model number or logo in the repository; the names still come from Tom's
own `Gear names.txt`. Left alone on purpose: the analog and digital delays, the tape echo and the classic reverb (being
replaced or owned by other work that week), and the compressors.

**What we added sits under the face (27 Dec 2026).** Tom: our extra controls had crowded the compressors until they no
longer looked like the originals. A `FACES` entry may now have `add`, the settings the original never had; they are drawn
as plain knobs on a dark strip under the face (`.gf-added` in `remote/app.css`), and any setting the face leaves out goes
there too. The compressors use it: the peak limiter's Mix and SC HPF, the levelling amplifier's SC HPF, the channel
compressor's Attack, Release, Knee and SC HPF (and its Key, which `blockItem` in `screens.js` puts on the same strip), the
bus compressor's Mix (its HPF stays on the face: the original module has one). The channel compressor's face has its
original's Below/Above lamps (Above lit while the meter shows it turning down) and METER buttons. Looks only: no setting,
order or file changed.
**A knob printed as the original's is** (28 Dec 2026, the compressors made as the originals). A knob on a face may now say
how the original's is drawn: `taper` (pairs of value and place round the dial, for a scale that is not even, such as the
channel compressor's Compression with 4 at the top and infinity at the end), `stops` (a knob that clicks between a few
values, such as the bus compressor's HPF), `dots` (a dot at each mark), `sweep` (how far the dial turns each side of
straight up: 90 for a switch whose places run from 9 o'clock to 3 o'clock, as the bus compressor module's do), `say` (its
own wording of the value) and, on a rotary switch, `order` (the places in the original's order when the choices were added
to the list later) with `old` (choices drawn only while a saved mix still uses one). A control with `rests` is dimmed
while another setting makes it do nothing (the channel compressor's Attack and Release while Auto is on). The channel
compressor's meter is the unit's own decibel meter (`VU ('db')`). On a phone the bus compressor's six knobs sit two across
and three down, as the module itself has them. Looks only: the same settings and orders.
Since 28 Dec 2026 the pedals use the strip too: the green overdrive's Low (and, since 30 Dec 2026, its Circuit switch), the round fuzz's Tone and Bias, the chorus's
E.Level (and a Width, when it gains one: a setting the face leaves out lands on the strip by itself), the flanger's Mix, the
acoustic body pedal's Level and Phase, and the spring reverb's Decay. Their faces now carry only the original's own knobs.

**The spatial chorus's face (28 Dec 2026).** The rack chorus (`docs/effects.md`, "The spatial chorus") is drawn from
photos of the real unit and compared with them three times: a black panel with big handles, thin white lines between its
parts, a Bypass push switch, five long keys (orange OFF, three ivory, one grey), the red effect lamp over the Remote
socket, a tall red window of ten level lamps and the name in orange over a white line. It has no knobs: Mix and Width
are on the strip under it. Three things on it are new to the faces (`remote/gear.js`):

- **The mode keys** (`modeButtons`, a setting with `w: 'dim'`): OFF switches the effect off, 1 to 3 switch it on in that
  mode, and 4 goes in beside 1 or 2 at the first touch (the choices 1+4 and 2+4) and stands alone at the second. The keys
  that are in are drawn pushed down. Bypass does the same as OFF. The same orders as any on switch and choice.
- **The level lamps** (`levelColumn`, `LEVEL` in a layout): ten lamps from +5 to -30, read from the effect's own meter in
  a chain (live `fxm`) and from the slot's own level in a mixer slot (live `mix.fx`). It only reads.
- **Upright phones**: under 560 points wide the panel stands in two rows, and under 340 the keys take a row of their own
  so each is still a finger wide. The keys and switches are bigger than on the unit, on purpose.

The keys are wider apart and the panel is shorter than the real one, so that it fits beside the other faces; the
reference photo is in the project files (`gear-faces/reference-photos/spatialchorus.png`), never in the repository.

**On an upright tablet and on a phone (11 Dec 2026).** Tom looked at every face on his tablet held upright and on his
phone, both ways up: the tablet on its side was "absolutely perfect", upright two faces ran their words together, and
on the phone many did not fit at all. What was done, all of it in the last block of `remote/app.css` ("11 Dec 2026,
Tom's look round the faces"):

- **Nothing may change on a tablet on its side or on the board's screen.** Every rule is inside a container query on the
  width the face itself has, and the widest stops at 740 points: a face on the board's screen is never narrower than 754
  (the Mixer's pages). A compact pedal is 400 points wide everywhere but on an upright phone, so its rules stop under 400.
  Keep new narrow-screen rules inside those limits.
- **Upright tablet (and a phone on its side):** the digital delay's seven names are set closer so none touches the next;
  the plate's headings take two lines so each stays in its box; a small tablet's Mixer page shows the delay's knobs four
  over three.
- **Upright phone:** every studio unit has slimmer ears. The plate is rebuilt in three floors (name and switch; the
  reverberation time beside the two filters; the meter and the blend). The digital delay has four knobs over three and its
  four switches in a row. The spring reverb's and the amp's knobs sit in one row over the name and the lamp. The tape echo's
  Power and Sync have a row of their own inside the green panel. The room reverb's faders fit their panel. The tape machine
  is the deck, then the name beside the meter, then Input and Output. The bus compressor's names are small enough to stand
  apart. The bass machine's picture gives way to a plain name plate (Tom: it had become "a weird skinny little strip"). The
  harmony pedal's Key has its own row with the arrows inside the pedal. The pitch pedal's name sits left of its switch.
- **Compact pedals on an upright phone:** the knobs always fit one row (the two big ones side by side, the small one
  between and a little lower, as on the box), the name is sized to the pedal so a long one stays on it, and the pad is
  shorter: much less scrolling. The noise suppressor's three knobs are one row; the flanger's five are three over two. The
  graphic EQ prints whole numbers over its sliders there (`slider` in `gear.js` prints each figure twice, `v-full` and
  `v-short`, and the style sheet shows one).
- The chord bass's footswitch stood over its third row of knobs on every screen; it now stands under them (`f-chord`).
- **How it was checked, and how to check the next face:** `tools/face_shots.js` opens the one-file demo at eight screen
  sizes (two phones each way up, two upright tablets, a tablet on its side, the board's screen), opens every face on the
  Effects screen and on the Mixer's pages, photographs each, and lists every pair of labels or controls that overlap, every
  one outside its face or its box, and every clipped name. Run it before and after a change and compare the tablet-on-its-side
  and board pictures: they must not differ (meters and the clock move by themselves). The steps are at the top of the file.

Tom's idea (27 Nov 2026) is that each effect should look like the gear it copies; he approved a
1176 style sample ("Brilliant, I love it") and on 2 Dec 2026 asked for all of them, "as close as we
can to the original look ... without disrupting the layout to a point where it is less useful".
Where an effect copies no one unit, its face borrows the look of well-known gear with the same
controls (the chorus is a light blue pedal with Rate and Depth, the tape delay a cream tape echo).

- `remote/gear.js` holds it all. `FACES` has one entry per effect type: what kind of face it is
  (`compact`, a small pedal in two steps: the deck of knobs, then the body with the name and the big rubber pad a foot presses; `stomp`, a pedal with a
  round or square switch; `round`; `rack`, a studio unit with rack ears; `amp` and `amphead`, an
  amp's panel; `rocker`, a pedal the foot tilts), its finish (a class in the last part of
  `remote/app.css`), its knob style, the words printed on it, and `lay`: what is on it, row by
  row, written with a few short words that the comment above `FACES` explains (`K` a setting,
  `ROW`, `COL` and `BOX` to group them, `VU` a meter, `TITLE`, `PWR` and `LED` to put the name,
  the in/out switch and the lamp where that gear has them, `REEL`, `GAUGE` and `X` for tape
  reels, a needle that shows a setting, and decoration). A setting the face does not name is
  still added, as a small knob on a last row, so an effect that gains a setting never loses it.
- Since 3 Dec 2026 (Tom: "less subtle ... a basic like for like copy") each face is laid out like
  the unit itself, not as plain rows: the peak limiter has its two big knobs, the small
  Attack and Release pair, the column of ratio buttons, the meter and the meter buttons (**GR**
  is in, **OFF** is out); the bus compressor has its 0 to 20 dB meter and stepped rotary
  switches; the room reverb is a remote with a red display and faders; the tape echo has its
  mode dial and green panel; the compact pedals are drawn in the shape of the real box (redrawn 6 Dec 2026 from
  Tom's photograph: the pad had been a thin strip): a narrower deck with the lamp and the knobs,
  then the wider body with the name, the big square rubber pad and the thumb screw under it
  (tap the pad to switch the pedal on or off, as a foot would).
  The first drawing was from memory of the gear (the build machine could not load photographs).
  On 3 Dec 2026 Tom sent photographs and all the faces drawn from memory were redrawn from them (the source
  enhancer, mixer and bus compressors, levelling amplifier, acoustic body, Channel EQ, analog
  delay, chorus, tremolo, vibrato, flanger, vibe, graphic EQ, noise gate, blues drive, the green
  and gold overdrives, the amp, the amp head, the tape echo, the digital delay (now a wide green delay modeller with four small switches), the bass machine, the vocal harmony, the plate, and last the spring reverb unit, the round fuzz, the white booster, the red pitch pedal, the volume pedal and the tape machine); he passed the peak limiter, room reverb and wah as they were. His photographs are
  kept in the project's files (`gear-faces/reference-photos/`, one per effect id), never in this
  repository. Where Tom says a face is off, change its `FACES` entry and its finish class.
  After his first look at the last six (3 Dec 2026): the round fuzz is a true circle with its name bent over a curve
  (`nameArt: 'arc'`), the pitch pedal's name is drawn in straight-sided metal letters on the body and on the treadle's plate
  (`nameArt: 'angular'`, `treadName`), and the spring reverb unit carries no badge (Tom: no logo rather than one that is not the real script).
- **The pedalboard's small pictures** (the Effects screen's chain view and the board screen) are
  the same gear drawn small: `GR.pedalPicture` in `gear.js` builds each from the `m` part of its
  `FACES` entry (shape, which knobs show, a meter or display window), in the same finish class,
  with the knobs standing where the settings are. Every one is the same size and outline as
  before, so the chain view's layout is unchanged; an effect with no entry keeps the plain box.
- It wraps `GR.block` (core.js): the face replaces the sliders and sends the same settings through
  the same doors (`o.setParam`, `o.setOn`). Nothing about the sound, the orders or the files changes.
- Knobs turn by dragging up or right (240 points of finger for the whole turn), two quick taps
  put one back where it starts, and every control registers with `GR.adjustable`, so the board's
  Adjust knob and the arrow keys turn whichever one was touched last. Settings with many choices
  are a lit display window (tap it for the list, or step it with the arrows); two-way settings
  are bat-handle switches; the graphic EQ has upright sliders; a rocker pedal's treadle is dragged.
- **Sliders** at the foot of a face turns that kind of effect back into plain sliders on that
  device (kept in its browser); **Face** turns it back. The mixer's EQ stays its curve.
- **No maker's names or logos are in the code** (the repository is public): only generic words
  such as PEAK LIMITER or BLUES OVERDRIVE. Tom's own screens show the real names from a file of
  his own: see "Real names on the faces" below.
- The VU meters (the 1176 and levelling amplifier styles, the mixer and bus compressors) follow
  the engine's own meters: `live.fxm[chain][slot]` for an effect in a chain (added 2 Dec 2026: it
  only reads the figure an effect already keeps, `Effect::meterValue`, so the audio thread does
  no extra work; a self-test check holds its shape). An effect in a mixer effect slot has the same
  in `live.mix.fxm[slot]` (28 Dec 2026, `Mixer::fxMeterDb`: sent only while some slot holds an effect
  with a meter, null for the slots without one). A VU that shows a level and not gain reduction says
  so on its face (`VU (..., { lvl: true })`: the steel plate's, the reverb leaving the unit). In the mixer each compressor has its own
  figure: `live.mix.grb[channel]` holds three (the compressor, the 1176 style, the levelling
  amplifier) and `live.mix.ogr[output]` two (the compressor, the bus compressor);
  `live.mix.olim[output]` is each output's limiter (10 Dec 2026), drawn as a row of ten lamps on the
  limiter's face (`ladder` in `remote/gear.js`), marked 1 to 20 dB; on the main output it shows the
  break music's own copy of the limiter too, whichever is turning down further;
  `live.mix.gr[channel]` is a channel's three together, for the thin bar on its strip.
  `live.mix.lamp[channel]` (28 Dec 2026) is the source enhancer's **Active** lamp, 1 while its detector reads over
  Threshold and 0 otherwise or while it is off; `live.fxl[chain][slot]` is the same for an effect in a chain (sent only while
  some chain holds an effect with such a lamp, `Effect::hasLamp`, null for the rest). The face's lamp is `X ('act')` in `remote/gear.js`.
  `live.mix.dess[channel]` (30 Dec 2026) is how far each channel's de-esser is turning down, dB at or below zero (0 while it is
  off), lighting the ten red lamps on its face; in a chain the de-esser's lamps read `live.fxm` as a compressor's needle does.
  `live.mix.dyn` (18 Dec 2026, the dynamic bands' moving line) is a list of `{ w: "ch" | "out" | "fx", i, db: [six] }`, one for
  each EQ that is on and has a bell with a Range: how far each of its six bells has moved from its Gain just now. It is left
  out when no EQ has one. `remote/eq-curve.js` draws the curve at Gain + those figures in amber (`paintMove`). All are
  dB at or below zero. (Until 7 Dec 2026 `gr` went out above zero, so on a real rig no meter on
  the page moved; the demo's pretend figures were the right way up, which hid it. Tom's step
  129.) A mixer effect's compressor has no figure yet, so its needle rests. The
  needles are drawn in the browser, one turn per screen frame and only while a meter is showing.
  In the demo, which has no sound, they follow a pretend guitar.
- To add a face for a new effect: add its entry to `FACES` (copy the nearest one, with its `m`
  for the small picture), and a finish class in `remote/app.css` if none fits. Without an entry
  an effect keeps its sliders. Tom may then add a line for it to his names file.

#### Each amp capture drawn as its own gear, and the split on the pedalboard (27 Dec 2026)

Tom's ask (27 Dec 2026, the new Bass chain): every piece of gear drawn as close to the real thing as can be. The amp effect
plays captures of different gear, so its face follows the capture it plays (`faceOf`, `ampCapture` in `remote/gear.js`):
`amp.head` (a big valve bass head), `amp.di` (a bass preamp and DI box), `amp.fliptop` (a small head sitting on its tall cab),
`amp.topboost` (a British valve combo with the bright channel, 30 Dec 2026), and the old combo face (`amp`) for anything else. Same two settings, same orders; only the words beside them change (Gain and
Master, Drive and Level, Volume and Master).

Which look a capture has comes from Tom's names file, a line of its own per capture: `amp`, a colon, words found in the
capture's file name, then the usual three parts and a fourth, the look (`combo`, `head`, `di`, `fliptop`, `topboost`):

    amp: Gain 3 = Name on the face | small line | maker's line | head

The longest words found win. Without a line, a plain word in the capture's name chooses (`cab` or `flip top`: fliptop; `DI`: di;
`head`: head; `top boost`: topboost). A capture drawn as other gear never takes the plain `amp =` line (the combo's name on a bass head would be wrong).
The state's `gearNames` carries these lines with ids `amp:<words>` and a `look`. Tom's ready-filled file in the project files
has lines for his bass captures. Faces: `f-bhead`, `f-bddi`, `f-flip`, `f-tb` at the end of `remote/app.css`, from photos.

**The valve combo with the bright channel** (`amp.topboost`, `f-tb`; Tom, 30 Dec 2026: "make it look exactly like" the real amp, for his
AC15 captures): drawn from a photo of the real top panel (project files `gear-faces/reference-photos/amp topboost (control panel).png`)
and its front. The panel in the unit's own order and words: the red lamp, POWER (the amp's on switch) and STANDBY (only a picture,
at HT), MASTER (Volume = our Master, Tone Cut), TREMOLO (Depth, Speed), REVERB (Level), TOP BOOST (Bass, Treble, Volume = how hard the
capture is hit), NORMAL (Volume), the two inputs, and "A ... PRODUCT" with the maker's name from Tom's file. A capture has only the two
settings, so the panel's other knobs are printed, fixed, so the panel looks like the real one (`X ('fixed')`: no value under them and
they cannot be turned); the Tremolo, Reverb and Normal boxes are left off a screen under 760 points and the inputs under 460. The front
is the black band with the maker's name in gold and the oxblood diamond grille. Knob style `chicken` (chicken-head pointer).
Since 30 Dec 2026 its **Bass** and **Treble** turn (the amp's tone knobs, `docs/effects.md`, "The amp's tone knobs"), as do the
blackface combo's **Treble** and **Bass** (between Volume and Master, as on the real panel).

**The two big British heads** (`amp.dualreverb`, `amp.fourchannel` and `amp.fourchannel2`, `f-mh`; Tom, 30 Dec 2026, his high gain
head captures; looks `dualreverb` and `fourchannel` in his file): drawn from photos of the real heads (project files
`gear-faces/reference-photos/`, the two `amp ... (head)` and `(panel)` pictures): black cloth with white piping and the maker's script, the gold brushed
panel along the bottom. Dual reverb head: POWER, STANDBY, the model's words, Foot Switch jack and Push On (Ch B), Master (Ch B) Volume and
Reverb, Master (Ch A), Presence, Bass, Middle, Treble, Preamp (Ch B) Lead Gain, Preamp (Ch A) Gain, Input. Four-channel head: two rows, Master,
Reverb, OD1 and OD2 (Volume Bass Middle Treble Gain, Mode), Clean/Crunch, Input; the OD1 row works, or the OD2 row for a capture whose
name says OD2 (`fourchannel2`). Everything that is not one of the amp's settings is printed, fixed. Under 1000 points the Clean/Crunch
column and the switches go, under 760 the Ch A sections, under 520 the model's words and jacks.

#### The makers' logos (30 Dec 2026)

Tom: the logos on the amp faces must be "indistinguishable" from the real ones. The repository holds no logo: they are SVG files in
Tom's own folder `Documents/GigRig/Gear logos`, one per maker, named by the maker's line of his `Gear names.txt` (`<maker>.svg`). `gearnames::readLogos` (`src/GearNames.h`) takes only each file's viewBox, its paths' shapes (numbers and path letters,
nothing else) and a path's plain colour (`#rgb` or `#rrggbb`), so a file can bring nothing else onto the page; the state's `gearLogos`
(`brand`, `box`, `d`, `fill`; the report's line "Gear logos:"). `GR.gearLogo (brand)` draws one in place of the plain words on the
combo's grille badge, the heads' cloth and the Top Boost's band (and, since 30 Dec 2026, the gold overdrive's lid figure from
`<name> art.svg`, the classic wah's plate when a file of that name is there, and the 1967 wah's stacked word on the treadle from `<name> art.svg`); a path with no colour of its own takes the words' colour, and with no
file the words are drawn as before. `tools/remote_demo.py build out.html "<folder>/Gear names.txt"` also draws a `Gear logos` folder
beside the names file; `capture` leaves names and logos out of the repository's demo data. Tom's files: one script is the
maker's own artwork; the combo's badge was traced from a photo of the real combo's grille badge (black plate, chrome in three tones,
screws), checked over the photo in rounds; working copies in project files `gear-faces/logos/` (never in the repository).

**The split on the pedalboard.** A chain with Split ... Amp side ... Join (`docs/effects.md`, "Split and Join") is drawn as a panel
across the whole board between the pedals before and after it (`splitRegions`, `splitPanel` in `remote/screens.js`): the fork
(SPLIT) on the left, the **DI** lane over the **AMP** lane (or **DRY** with no Amp side), and **JOIN** on the right showing the
share of each side and a small Blend dial. Every piece opens its own page, as a pedal does (the AMP tag opens the Amp side block).
A lane not heard (Join off, or Blend at the other end) is drawn faint with a dashed wire. The pedals after Join start on the right,
under Join. A lane's pedals spread out evenly along it and close up as more are added (Tom's look, 27 Dec 2026): both lanes draw
their pedals one size, a board column wide while they fit, smaller down to about 48 points (42 on a phone) as more come, and past
that the lane scrolls sideways. On a narrow board (a phone upright) the fork takes a thin column. **The wires are one drawing**
(an SVG under the pedals, `split-wires`), worked out from where the fork, the lanes and Join really sit once the page is laid out and
again whenever the panel changes size, so every line meets the next (Tom: the first build's lines, each its own piece, looked
broken): in from the pedal above at half a row's gap over the panel, down the fork, along each lane, into Join and down to the next
row. Don't go back to lines drawn piece by piece in CSS. A Split without a Join after it is drawn as a plain pedal, as `Chain::runBuilt` would not split there either. Looks
only: no new orders. Split, Amp side and Join are plain grey utility boxes (`f-blend`); Join's Blend knob reads DI to AMP.

#### Real names on the faces (3 Dec 2026)

Tom asked (27 Nov and again 3 Dec 2026) for the real names of the gear on his own screens. The
rig is his own and not for sale, so that is his to choose; but this repository is public, so the
names are **not written anywhere in it**. They live in one text file on the rig:

`Documents/GigRig/Gear names.txt`

One line per effect, `id = Name on the face | small line under it | maker's line`. Only the name
is needed. A line with nothing after the `=` keeps the generic words; anything after a `#` is a
note. The app writes a starter file with every effect's id and nothing filled in the first time it
runs, and reads the file again every few seconds with its other lists, so a change shows without
a restart. Where a line is filled in, the name is printed on the face, on the small picture in
the chain view, above the face and as the page's heading. Nothing else changes: ids, presets,
songs and the report's own words stay as they are.

To set it up (Tom has a ready-filled file from the project, never committed):

1. Open the **Documents** folder, then **GigRig**. If there is no `Gear names.txt` yet, start
   the app once and close it.
2. Copy the ready-filled `Gear names.txt` over it (or open it in Notepad and type names in).
3. Start the app and open the phone or board page: the faces carry the names. The report's
   line `Gear names: 33 of your own` says how many were read. It is under the heading **GEAR NAMES**, straight after the Remote screen part (the heading is new on 7 Dec 2026; the line used to sit unmarked at the end of that part, where Tom could not find it).
4. To change one, edit its line and save. To go back to plain words, empty the line after `=`.

`src/GearNames.h` reads and writes the file (no screen; checks in `src/RemoteSelfTest.cpp`);
`RemoteApi::state` carries them as `gearNames` (`id`, `name`, `sub`, `brand`: names only, never
a path); `GR.gearName` in `gear.js` looks one up. The demo has none, so the public demo shows
generic words; `python tools/remote_demo.py build out.html "Gear names.txt"` builds a demo page
that carries a names file, for a page Tom publishes privately. **The file's name and its layout
are on Tom's disk: never rename them, only add.**
