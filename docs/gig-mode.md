# Gig mode

Built 18 Dec 2026 (Tom: "Yeah, let's do gig mode"). **Not tried on the rig until Tom says so.**

## What it is

A switch on the Rig screen. While it is on, nothing that is **saved** can be changed from the board's screen, the tablet or the
phone, so a stray tap at a gig cannot spoil a set-up. Everything Tom plays and mixes with works as normal: what is heard can be
changed, what is kept cannot.

| Works as normal | Refused while gig mode is on |
| --- | --- |
| The looper, every footswitch (BASS too), the kick pad, the knobs | Saving or deleting an act, venue, monitors set-up, song or effect preset |
| Faders, mutes, sends, the FOH fader, Mute inputs | The **Build** and **Switches** screens (closed, dimmed on the rail); the BASS switch's set-up |
| EQ, compressors, every effect's knobs, loading a preset | Renaming a channel; fader banks; a channel's block order |
| Loading songs, acts and venues | Which socket an input or an output is on, Stereo, IEM channels |
| The tuner, break music, Bluetooth | The Audio card (rate, Scarlett inputs) and the audio tests |
| Recording, and the soundcheck controls | Deleting or clearing recordings |
| The carry lock | The Wi-Fi password, putting a backup back, Mark as good, Keep loops, the clock, Brightness settings, the page turner's settings, the expression pedal's Learn, Swap and Forget, and in the songbook deleting a song, importing a backup and **Its own sounds** (`docs/songbook.md`), and the Stomp page's Save, Save as and song buttons (its knobs still turn), and the studio work: opening the Remaster player, writing or discarding a master, Rec on a soundcheck, playing, keeping or putting back a tuned vocal, the master chain's Order and Studio (they put a recording in place of the main mix on OUT 1 and 2) |

A refused tap says so in one sentence: "Gig mode is on, so set-ups cannot be changed. Turn it off on the Rig screen first."
A green **GIG** chip sits in the top bar of every screen while it is on; a tap on it opens the Rig screen.

## How to use it

1. Rig screen, **Gig mode** card: switch it on after the soundcheck.
2. Switch it off on the same card to change anything kept.

It stays on through a restart (a crash mid-set comes back still in gig mode). It is kept in `gig-mode.txt` in the app's settings
folder (one line, `gig = on` or `gig = off`: on Tom's disk, never rename).

## What it is not

- **Not the carry lock** (`docs/carry-lock.md`). The carry lock stops every control while the board is carried. Gig mode never
  stops a control a foot, a knob or a fader uses.
- **Not on the laptop's own tabs.** Those are for set-up at home; gig mode only stands in the way of the screens' orders.

## For developers

- `src/GigMode.*` (no screen): the switch, the list (`GigMode::changesSetUp`), the file and the report line. `RemoteApi::command`
  asks it right after the carry lock. Order `gig.set`; state `rig.gig`.
- The page's copy of the list is `GR.gigRefuses` in `remote/core.js` (the demo uses it): **keep the two lists in step.** A new
  order that saves something, or changes what a saved set-up is made of, goes on both.
- Checks: part `remote` ("gig mode refuses every order that changes a saved set-up ...").
