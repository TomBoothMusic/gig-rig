# Tune vocal: subtle pitch correction before a remix

Built 28 Dec 2026 (Tom's ask). **Not tried by Tom on the rig until he says so.** His ears judged the method on
his own takes through a listening page (28 Dec 2026): the three gentle stages ("clip 2") were the most natural,
"if you put this in a mix, you'd barely notice", and they are where every song starts.

## What it is

A step you take on a recording **before a remix**, never live. You open the raw file of the vocal, pick the
song's key, listen to the vocal on its own while you turn the knobs, and press **Keep**. The tuning goes into a
copy of the raw file; the raw file itself is never written. The virtual soundcheck then plays the copy into that
socket, so the remix, and every loop of the voice that the soundcheck builds again, carries the tuned vocal.

- The tuned copy is exactly as long as the raw file and in time with every other file of the recording.
- Each song of the recording (where a song was loaded while recording) has its own key and settings.
- Nothing is changed where nothing needs moving: notes sung in tune, the gaps, breaths, a guitar ringing in the
  vocal mic. There the copy is the raw file to the last sample.
- **Put back** gives one song its raw sound again. **Use: Raw** makes the soundcheck play the raw file for every
  song, without losing what was kept.

## Click by click

1. On the phone, tablet or board: **Record**, **Recordings**, tap the recording, **Tune vocal**. (It needs the
   recording's raw files, and is greyed while a soundcheck plays or the master player is open.)
2. Tap the vocal's raw file (for example **01 Vocal**). The rig reads the song's pitch, which takes a few
   seconds, and picks the key by itself.
3. Pick the song from the list at the top right. Each song opens at its start.
4. **Play**. The vocal plays alone on OUT 1 and OUT 2: nothing else of the rig is heard while it plays.
5. Tap the picture to play from there. Drag across a phrase to play it round and round.
6. **TUNED / ORIGINAL** switches between the tuned vocal and the raw one, in place, with no gap.
7. Turn the knobs (below). Each change is heard a moment later: the rig sings the song again.
8. **Keep**, **Keep this song**. The tuned copy is written. Do the next song.
9. Play the recording's virtual soundcheck: the vocal socket now plays the tuned copy.

## The controls

The **Key** card:

- **Key** and **Scale** (Major, Minor or Chromatic): the notes a sung note can be moved to. Chromatic moves every
  note to its nearest semitone.
- **Ref**: the band's own tuning, in cents from A 440. If the band tunes a little sharp, the voice is tuned to the
  band, not to A 440.
- **Find key**: looks at what was sung and sets Key, Scale and Ref. It says how sure it is.

The **Correction** card:

- **Amount**: how much of the three stages' correction is used. 0 = none.
- **Speed**: all three stages faster or slower together. 100% = the stages as set.
- **Tol** (tolerance): a note this close to its note is left alone. 0 = off.
- **Reach** (Tom, 28 Dec 2026): a note further than this from its note is left as sung. Between 20 cents
  under Reach and Reach the correction fades out. This is what stops a badly missed note being pulled "into a
  weird place": a bad note stays a bad note, but never turns into an odd one. 100 = no limit.
- **Gate**: anything quieter than this is never moved (spill, breaths). **Auto** sets it from the take.

The **Stages** card: Tom's own way of tuning, three correctors in series, each a little quicker and firmer than the
one before. Each has a switch, a **Speed** (how quickly it pulls, in ms) and an **Amount**. Start: 420 ms 35%,
220 ms 45%, 110 ms 55%. Too firm a setting pulls even a good note into a robotic step: turn the third stage down
first.

The **Keep** card: **Keep this song**, **Put back**, **Use: Tuned / Raw**.

## Things it never does

- It never adds vibrato, reverb or any sound of its own, and it keeps the singer's own vibrato and scoops.
- A note within 35 cents of a semitone outside the key is taken as meant (a blue note, a passing note) and tuned to
  that semitone, never dragged to the key's note next door.
- A steady, quiet note under the voice is taken as an instrument in the mic and left alone.
- It never writes the raw file, and it never plays while a recording, a soundcheck or an amp capture is running.

## How it works (for a future Claude)

All in `src/tune/`:

- `VocalTune.*` (plain C++, no JUCE): the thinking.
  - `analyse`: pitch with a pYIN-style YIN and a Viterbi path, 5 ms frames at about 16 kHz.
  - The notes come from a 150 ms median. A slide is the median moving faster than 4 semitones a second over
    60 ms (over a shorter span a vibrato read as a slide and cut notes in three). Steady stretches a moment
    apart at one pitch join up.
  - `shiftCurve`: the three stages on the pitch line, each smoothing per note in both directions, so nothing
    moves early or late. A frame more than half a semitone from its note's centre is a scoop or a fall: it moves
    with the note and keeps its shape.
  - `render`: one PSOLA pass (grains laid at the pitch marks; crossover 0.3 of the gap), only where the line
    moves, plus 30 ms. Where nothing moves the grains sit back on the marks and the output is the input.
  - `findKey`: the Krumhansl and Kessler key profiles, with Ref from the notes' circular average.
- `TuneSession.*` (`VocalTuning`, owned by `AudioEngine`, `vocalTune()`): the page's engine.
  - A worker thread reads, sings and writes.
  - The player is read on the sound thread from an atomic pointer, with no lock and no memory asked for.
    The engine clears every output while it sounds.
  - It is kept going by `tune.here` once a second (a 3 s lease) and closes after 10 minutes untouched.
  - Keep copies the raw file byte for byte once into `<raw name> tuned.wav`, then writes only the song's
    changed samples into the WAV data and reads them back to compare.
  - `Tuned vocals.txt` in the recording folder holds the use, each song's settings and whether it was kept.
    **Its words are on Tom's disk: never rename them, only add.**
- `Soundcheck::sourcesIn` plays the tuned copy in the socket only when `use = tuned`, the copy is there, and it
  is exactly as long as the raw file (`VocalTuning::fileToPlay`).
- Checks: `src/tune/TuneSelfTest.cpp`, part `tune`. They cover notes landed, vibrato kept, the same result whole
  or in pieces, Amount 0 and stages off giving back the raw take, the out-of-key rule, Reach, spill untouched,
  Find key, and through `VocalTuning`: Keep, the raw file unchanged, the soundcheck swap, Put back and the player
  sample for sample. Part `remote` checks the orders.
- The page: `remote/tune.js` (`GR.tunePage`), orders `tune.*` (`docs/remote.md`), a pretend vocal in
  `remote/demo.js`.
- The bench: `tools/vocal_tune/` (`build.sh`, `vt`) runs the same code over any WAV file and prints what it
  found and did. **Never commit a real take.**

## Measured on Tom's own takes (28 Dec 2026)

The takes stay on Tom's drive.

- Grains change the voice's tone by 0.9 dB. The other way, a vocoder, changed it by 3.8 dB, and Tom heard "weird
  artifacts" in it, so the vocoder was dropped.
- The tuned pitch lands within about 4 cents of the note.
- With Reach at 60 cents the biggest move on two whole takes is 42 cents (before the scoop rule: 90, on a scoop).
- Guitar spill at -20 dB is touched in about 4% of guitar-only stretches. Tom: a trace of chorus on quiet spill
  is fine.

## Where it sits

A **Tune vocal** button on a recording's own page (Record, Recordings, the recording), beside Remix and Master
again, opens this page full screen like the Remix and Remaster windows (`page.kind === 'tune'` in
`GR.screens.record`, `remote/screens.js`); its Back goes to the recording's page. While it plays, Studio's
one-minute switch-off waits, and it will not play while a master is being written.

## Open

- Tom has not used it on the rig.
- The starting settings are clip 2's; Tom expects to set them per song anyway.
