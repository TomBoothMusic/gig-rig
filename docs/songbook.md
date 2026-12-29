# The songbook

Built 19 December 2026 (Tom's ask). **Not tried by Tom on the rig until he says so** (see "What is not proven yet" at the end).

The songbook is the words and chords for every song, on the tablet or phone, inside the rig's own control page. It takes
the place of Songbook Pro. Because it is part of the rig, nothing has to be sent between a tablet app and the rig: picking
a song loads its sounds and looper layout directly, and the board's PAGE switch turns the page. No MIDI, no WIDI Jack and
no Bluetooth page turner are needed for it.

Two things with similar names, kept apart:

- **The songbook** (this guide, the **Book** screen): words and chords.
- **The song list** (`docs/songs.md`, the **Songs** screen): the rig's sounds and looper layouts. Many songbook songs can
  share one of these, exactly as many Songbook Pro songs sent the same program number.

## Opening it

1. On the tablet or phone, open the rig's page as usual.
2. Tap **Book** in the row of screen buttons.

The songbook is not on the board's own screen: that screen is for the rig. It is on every tablet and phone.

## What is on the screen

**The song column** runs down the left, narrow, with small song names and each song's key.

- The box at its top picks which songs it lists: **All songs**, one of your **Folders**, or one of your **Setlists**.
- **Search** under it narrows the list as you type.
- **+ Add**, **Sets** and **Folders** at the bottom are described below.
- **☰** at the top left of the song hides the column and shows it again, so the song can have the whole width. On a
  phone the column starts hidden, lies over the song when you open it, and closes itself when you pick a song.

**The bar** along the top of the song:

| Button | Does |
| --- | --- |
| **☰** | Hides or shows the song column |
| The key, for example **A · capo 2** | Opens **Key**: transpose up or down, and the capo |
| **▶ Scroll** | Starts the auto scroll; it turns green and counts. Tap again to stop |
| **A−**, **A+** | Smaller and bigger text. Kept with the song |
| **‹**, **›** | Previous and next song of the list showing |
| **⋯** | Everything else for this song: edit, key, scroll time, folders, add to a setlist, sounds, delete |
| **Rig** / **Full** | **Full** hides the rig's own top bar and screen buttons so the song has the whole screen. **Rig** brings them back |

A tap on the lower part of the song turns the page down, a tap near the top turns it back up. A finger can always drag
the song.

## Auto scroll

- **It starts by itself when a song opens** (Tom's pick, 19 Dec 2026). **■** stops it and **▶ Scroll** starts it again.
- It first waits (10 seconds unless you change it), which covers most intros and the first loops,
  then moves the song up the screen steadily so that the end arrives when the song's time is up.
- The speed comes from the song's time. **⋯**, **Scroll time**: type how long the song takes (for example `3:45`). A song
  with no time uses the usual time (3:30 unless you change it).
- The same page sets the wait for this one song, the wait and usual time for every song, and whether the scroll starts
  **When a song opens** (how it comes) or **By its button**.
- If you drag the song while it scrolls, it carries on from where you put it.
- Set to **By its button**, a scroll that is on still stays on from song to song: the next song opens at its top, waits
  its 10 seconds and scrolls, with no second press. Tap **■** to stop it, and it then stays off for the songs after.
- The rig keeps the scroll's clock, so a tablet and a phone showing the same song scroll together.

## Key and capo

The key button opens **Key**.

- **Transpose** is the key the song sounds in: +2 on a song written in G shows it in A.
- **Capo** lowers the shapes you play: capo 2 on that song shows G shapes again.
- Both are kept with the song. This is the same sum Songbook Pro uses, so imported songs come across as they were.
- **In a setlist the key is that gig's own** (Tom, 19 Dec 2026). With a setlist picked in the box at the top of the
  column, a change in **Key** is kept for that song in that setlist only, and the page says so; the song's usual key is
  untouched and is what every other list shows. **Song's own** takes the setlist's key off again. To change a song's
  usual key, pick **All songs** or a folder first.

## The PAGE switch

When the songbook holds songs and the Songbook Pro page turner (Tools, **Pages**) is off, the board's PAGE switch works
the songbook:

| Foot | Does |
| --- | --- |
| Tap PAGE | Page down |
| Hold PAGE | Page up |
| PAGE + FX E | Next song of the list showing |
| PAGE + FX D | Previous song |

The small screens over FX D and FX E name the songbook's previous and next song while PAGE is held.

**The SONG knob** (Tom, 19 Dec 2026) walks the same list: turn it to see a song's name, push to open it. Opening a song
any of these ways loads its rig song (its sounds and looper layout), as a tap on the Book screen does. Holding the knob
still sets the loaded song's sounds afresh.

If the page turner card is switched on, PAGE and the SONG knob go back to the rig's own song list and Songbook Pro.

## A song's sounds

Opening a song loads its rig song (its sounds and looper layout), as a program change from Songbook Pro used to.

- A song imported from Songbook Pro keeps the program number it sent there, so it loads the same rig song as before.
- A song with no rig song loads the **general set-up**.
- **⋯**, **Sounds** shows what a song loads, lets you pick another rig song for it, or **Its own sounds**, which makes a
  rig song of that name from what is loaded now. Then change anything on the Effects and Build screens and save, as for
  any rig song.
- **Opening a song loads its sounds** on the same page switches all of this off, for browsing at home.
- If loops are playing, the rig waits for the longest loop to end before changing, as for any song change
  (`docs/songs.md`).

## Folders and setlists

- **A folder** is a song list for one act (Solo, each duo). A song can be in several. **Folders** under the column makes,
  renames and removes them; **⋯**, **Folders** ticks which ones the open song is in. Removing a folder never removes a song.
- **A setlist** is the songs of one gig, in order, with a date. **Sets** under the column lists them; **New setlist** or
  **Edit** opens one, where **Add songs** picks songs and the arrows move them. **⋯**, **Add to setlist** adds the open song.
- Pick a folder or a setlist in the box at the top of the column to play from it; **‹**, **›** and the PAGE switch then
  step through that list.

## Adding songs

**+ Add** under the song column.

**From Songbook Pro (all your songs at once)**

1. In Songbook Pro on the tablet: Settings, Backup & Sync, **Backup Library**. Save the file where you can find it.
2. On the same tablet, open the rig's page, **Book**, **+ Add**.
3. Under **Songbook Pro backup**, tap the file button and pick the backup file.
4. Wait for the line under it. It says how many songs, setlists and folders came across.

Every song comes with its words and chords, key, transpose, capo, song time, text size, folders and program number, and
every setlist with its order and date. Songs already in the songbook are left alone unless **Replace songs already here**
is switched on, so the same backup can be brought in again safely. A song's own key or capo in a setlist comes across where
it is not the song's usual one. What does not come across: notes placed between songs in a setlist.

**From Ultimate Guitar** (the rig needs the internet: the home Wi-Fi, or at a gig your phone on a USB lead with USB tethering on,
`docs/rig-wifi.md`, "Internet from the phone". The rig fetches the song, not the tablet)

1. Type the song's name in the box at the top of **Add songs** and tap **Search**.
2. The versions are listed with their version number, star rating and how many people rated them.
3. Tap one. Its row says **Fetching...** (the other rows wait) and then it is shown in a **Keep this song?** window,
   drawn as it will be in the book.
4. Tap **Keep** to add it and open it, or **Discard** if the version is poor. Nothing is added until you tap Keep, so
   tapping a version twice never adds it twice. Closing the window discards it too.

Or open **More** under the list, paste a song's address from the site and tap **Import**. Writing a song and the
Songbook Pro backup are under **More** too (folded away once a search has found something, so a phone shows the list).

**By hand:** **Write or paste a song**. Chords go in [square brackets] inside the words, or on a line of their own above
the words, as most web sites write them. A line like `[Chorus]` or `Chorus:` is a heading.

**What the chart understands** (a song from the site, pasted or typed, all the same):

- A repeat mark (`x4`, `(x2)`, `2x`), a bar line (`|`) or an `=` among the chords is drawn in grey, not in the chord
  colour, and does not move when you change key. A chord in round brackets, `(A)`, and a starred chord, `G*`, are chords
  and do move.
- A note among the chords is written `[*Riff 1]`, with a star first. It is drawn in grey above the words, like a chord
  that never moves. Songs from Ultimate Guitar that have such notes on a chord line come in written this way.
- A riff written as tablature (`e|--3--5--|`) is drawn in its columns in a fixed-width typeface, with the chords written
  over it, and so is a chord with its fingering (`Em7   022033`). Neither moves with the key: the numbers are frets.

## Editing

**⋯**, **Edit words and chords** opens the song as text, with its title, artist and key. **Delete song** moves its file
to the songbook's `Deleted` folder; nothing is destroyed.

## Gig mode

With gig mode on (`docs/gig-mode.md`) deleting a song, importing a backup and **Its own sounds** are refused. Everything
used while playing works.

## Backup

The songbook lives in `Documents/GigRig/Songbook`, so the rig's backup (`docs/backup.md`) takes it with everything else
and a restore brings it back.

## What is not proven yet

- **Ultimate Guitar search and import** met the real site on 19 December 2026: the rig computer fetched a search and a
  song's page the way the app does, and everything was where the app looks. One fault was found and mended: the site
  gives the key a song sounds in and writes the chords as the shapes played with the capo on, so an imported song now
  shows both rightly (for example sounds in F#m, shapes in Em, capo 2). Not yet tried by Tom from the tablet. If the site
  The first try inside the real app (build 602) still failed: the app kept only the first 64 KB of each page it
  fetched and the site's pages are about 160 KB. That is mended too (the build after 604), with a check. If the site
  ever refuses or changes its layout, the line under the search box says so in words, and the way round is to import
  through Songbook Pro and bring its backup in.
- **A wider look at the real site** (19 December 2026, after build 606): the rig computer fetched twelve well-known
  songs chosen to be awkward (no capo, capo 2 and 3, a flat key, a guitar tuned down, riffs in tablature, chord shape
  lists, slash chords, bar lines, repeat marks, notes such as "Riff 1" among the chords). Every key, capo and chord name
  read rightly. Five things drew badly and are mended, each with a check on a made-up song: a repeat mark coloured as
  a chord; a line with a chord in round brackets drawn as words; tablature drawn as words, with the chords over it laid
  onto its first string; chord shape lists losing their columns; and a chord line with a note in it drawn as words.
  A sixth was mended after build 611: a line of notes with no chord in it ("Riff 1 ... Riff 1"), over the words, lost
  its columns; it is now written into the words as `[*Riff 1]` notes, like the fifth.
  **Tom has not looked at these on the tablet yet.**
- Auto scroll, the PAGE switch and song loading are checked by the self-test, not yet by Tom at a gig.

## For developers

- Logic: `src/ChordBook.*` (no screen, no sound, message thread; the web fetch on its own thread through `launch::run`
  and `curl`, never a shell). Checks: `src/ChordBookSelfTest.cpp`, part `book`. Screen: `remote/book.js`, styles at the
  end of `remote/app.css`. Orders `book.*` in `RemoteApi::doBook`; state `book`, live `book`.
- **On Tom's disk, never rename, only add:** the folder `Songbook` with `Songs`, `Setlists`, `Deleted` and `Folders.txt`;
  a song file is ChordPro with the directives `x_rig_transpose`, `x_rig_zoom`, `x_rig_pause`, `x_rig_folders`,
  `x_rig_song`, `x_rig_program`; a setlist file's `date =` and `song =` lines and, under a song, `transpose =` and `capo =` (its key for that gig); `songbook.txt` in the settings folder
  (`pause`, `usual`, `start`, `sounds`, `current`, `list`, `list name`). The whole layout is at the top of `src/ChordBook.h`.
- What is shown is the written chords moved by transpose less capo (`Chart::shift`). The rig moves the chords and hands
  the page finished lines (`Chart::lines`); the page only draws.
- The scroll's clock is the rig's (`ChordBook::scrollSeconds`, live `book.t`, below nothing while it waits); the page
  turns it into a place on the chart.
- Picking a chart calls `SongBook::chooseFromBook` (a rig song by name, else by program number, else the general
  set-up), which goes through `choose`, so the next-song wait and the lock apply.
- A web address is only ever fetched when `ChordBook::webAddressAllowed` says it is an https address on the site's own
  two hosts with no spaces; it is handed to `curl` as one argument after `--`. **Never weaken that, and never let the
  page name a program or an option.**
- A Songbook Pro backup is a zip holding `dataFile.txt` (one line of version, then JSON with `songs`, `sets`, `folders`).
  It is sent in pieces (`book.upload`) because the page server takes at most 512 KB a request.
- The demo's songbook (`remote/demo.js`) is made-up songs with made-up words. **Never put one of Tom's charts, or any
  real song's words, in the repository:** fixtures and the demo use invented ones only.
- A setlist's own key (`Setlist::transposes`, `capos`, -1 = the song's own; `ChordBook::applySetKey`, `setSetKey`, order
  `book.setKey`): `book.get` hands the page the song as the open setlist has it. A list the page saves names only songs,
  so `saveSetlist` carries each song's key over (`keepKeysOf`). The backup's entry fields are `keyOfset` (its spelling) and `Capo`.
- `MainComponent::bookInCharge` (songs in the book, page turner off) hands the PAGE switch, the SONG knob (`BoardKnobs::setBook`)
  and the FX D / FX E screens' names (`SwitchScreens::songsAround`) to the songbook.
- **A song from the site** goes through `ChordBook::bodyFromSiteText` (pure, checked): the site marks every chord
  (`[ch]G[/ch]`) and wraps lines that belong together in `[tab] ... [/tab]`. A `[tab]` block that holds a string of
  tablature (`chords::isTabLine`) is written inside `{sot}` / `{eot}`, every line of it, a heading inside it put before.
  A line with marked chords that is not a plain line of chords (words among them) is written the ChordPro way into the
  words under it, `[A7]` and `[*Riff 1 x2]`, at the site's columns. So is a line with no marked chord that is a line
  of notes over a line of words: told from words by a gap of three spaces or more in it (or up to three notes set
  in four spaces or more), at most eight words, and a line of words straight under it. **Every other line is kept exactly as the site wrote
  it, column for column** (a check). What the look at twelve real songs found is in the checks' made-up song; to look
  again, fetch pages on the W1 and mask every letter of the lines that have no `[ch]` before reading them anywhere else.
- A part of a line handed to the page is `[above, words]`, or `[above, words, 1]` when what is above is no chord (a
  mark: bar line, repeat mark, `[*note]`): the page draws it with class `mark`, and `Chart::lines` never moves it.
  `chords::isFiller` says what counts as a mark on a line of chords; `chords::isShapeLine` and `isTabLine` lines are
  kind `t`, as written.
- Not built: notes between setlist songs; printing.
