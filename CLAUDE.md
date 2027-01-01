# Notes for Claude working in this repository

This is the software for Tom's all-in-one gig rig: one box to replace his
pedalboard, Boss RC-600 looper and Allen & Heath CQ12T mixer. Tom is a working
musician and a fitter and machinist, not a programmer. He tests every build on
real gear and pastes the app's reports back.

The design lives in the project's design doc (a Claude Doc, linked from the
project's instructions). Read it before design decisions; the code follows it.

**New to the project, or short on usage? Read `docs/handover.md` first** (9 Dec 2026, brought up to date 28 Dec 2026 at build 824; its "Start here" list is what is owed): where things are, the
loop for any change, and the places where a small change can do quiet damage (the audio thread, the
pitch-following effects, the EQ's sums in three files, saved names, the controller's shared code, the rig
computer, releases), each with its trap, its check and the safe way to work. Keep its "Open work" list true.

## Working rules

- **Plain language for Tom.** Anything he reads (README, guides, PR descriptions)
  uses full sentences and no programmer's jargon. Click-by-click steps.
- **Short labels on screen** (Tom, 28 Nov 2026: he knows live sound). Controls carry the
  short names a sound desk uses (HPF, LPF, Freq, Gain, Q, Thresh, Pre, Post) and no
  explaining tips: space goes to the controls. Explanations live in the guides, and
  **`docs/labels.md` is the key to every short label: add to it when you add one.**
  Warnings, and questions asked before something is lost, stay in full sentences. Only
  labels change: ids, file words and the report's own lines are never renamed.
- **A copy of real gear uses the original's own words** (Tom, 27 Dec 2026): the names and ranges on its panel, so the
  original's manual works as a guide to ours; desk words only for what the original never had (Freeze, Width, Mix).
  Find the original's manual first. `docs/labels.md`, "Copies of real gear".
- **The app reports, Tom pastes.** New features get a line in the app's report
  (the **Copy report** button) so results come back as text, not descriptions.
- **The self-test grows with the code.** `GigRig --self-test <file>` runs on
  every build in CI. Add checks for new logic, timing checked to the sample.
- **CI is the proof.** GitHub Actions builds Windows and Linux on every PR and
  runs the self-test, a device scan and the Linux install script. A build is
  ready only when CI is green. Merges to `main` publish a numbered release
  (`build-<n>`), which is how Tom (and the rig computer) get builds.
- **A working gig system is never put at risk.** The rig computer runs a pinned
  release. New work goes to a new release, is tested away from gigs, and
  `linux/rollback.sh` goes back in one command.
- **Licence:** the app is AGPLv3 (`LICENSE`), matching JUCE's free licence; see the README.
- **The repository may be public.** Never commit personal names (other than Tom),
  email addresses, phone numbers, home paths, passwords or tokens. Songs, presets
  and amp captures are fine.

## Building

C++20, JUCE 9 (fetched by CMake), CMake 3.22+. See the README "For developers".

In a cloud container without ALSA and X11 headers, a compile check still works:

```
git clone --depth 1 --branch 9.0.5 https://github.com/juce-framework/JUCE.git ../JUCE
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_SOURCE_DIR_JUCE=$PWD/../JUCE \
  -DGIGRIG_ENABLE_JACK=OFF \
  -DCMAKE_CXX_FLAGS="-DJUCE_ALSA=0 -DJUCE_USE_XRANDR=0 -DJUCE_USE_XINERAMA=0 -DJUCE_USE_XCURSOR=0 -DJUCE_USE_XINPUT=0"
cmake --build build --parallel
xvfb-run -a build/GigRig_artefacts/Release/GigRig --self-test result.txt
```

The whole self-test takes a few minutes. While working on one part,
`GIGRIG_SELFTEST_ONLY=break` (or `bass`, `pedal`, `tuner`, `remote`, `looper`, `feet`, `mixer`, `hands`, `setlist`, `stomps`, `race`, `recordings`, `songs`, `screens`, `kick`, `lock`, `board`, `backup`, `pages`, `recover`, `bringup`, `bright`, `spare`, `gain`, `inputs`, `book`, `tune`, `effects`; with `effects`, `GIGRIG_EFFECT=<id>` runs one effect's own checks) in front of the
last line runs only that part's checks. CI always runs all of them.

**The sound thread's watch** (18 Dec 2026, `src/RtWatch.h`; `docs/handover.md`, "The audio thread" and "1d"): add `-DGIGRIG_RT_WATCH=ON`
and `-DCMAKE_BUILD_TYPE=RelWithDebInfo` to the configure line above and the whole self-test fails, with a list, if the sound thread
ever asks for memory or takes a lock. CI's **Sound thread watch** job runs it on every pull request. **A new door into the sound
thread's work puts a `rtwatch::Scope` on its stack**, and a file written from the sound thread goes through `QueuedWriter`
(`src/QueuedWriter.h`), never JUCE's own `ThreadedWriter` (it takes a lock at every write). Part `race` plays the rig from three
threads at once (sound, feet, screens).

Real audio and MIDI are proven only on Tom's hardware.

## The rig computer (Linux)

- Set up by `linux/install.sh`; everything it changes is listed at the end of
  `docs/linux-setup.md`. Health check: `linux/rig-check.sh` (changes nothing).
- Tom's one-sitting page for setting up and proving the mini PC is the "Mini PC set-up day"
  artifact in the project, https://claude.ai/artifact/QK1T9rBayzL7Q3ZL7Fsf78 (source in the project files, `mini-pc/`). It follows
  `docs/linux-setup.md` Parts B to D: keep the two in step. Not yet done on hardware until Tom says so.
- Ubuntu 24.04 LTS (not 26.04: untried, and the set-up relies on the X11 desktop), kernel options `preempt=full threadirqs usbcore.autosuspend=-1`,
  PipeWire masked so the app opens the interface directly through ALSA.
- Builds: `~/gigrig/builds/<tag>/GigRig`, the one in use at `~/gigrig/current`.
  Launcher `~/.local/bin/gigrig` (restarts after a crash). Logs: `~/gigrig/logs/`.
- App data: `~/.config/GigRig/` (`audio-settings.txt`, `audio-tuning.txt`, `loop-timing-2.txt`, `driver-delay.txt`, `kick-pad.txt`, `effects-rack.txt`, `mixer.txt`, `remote.txt`, `break-music.txt`, `bluetooth.txt`, `input-patch.txt`, `expression-pedal.txt`, `tuner.txt`, `switch-screens.txt`, `page-turner.txt`, `recovery.txt`, `board-check.txt`, `health-log.txt`, `clock.txt`, `brightness.txt`, `spare-drive.txt`, `rig-busy.txt` (the Drive upload's "not now"), and the folder `Recovery`: see "Crash recovery").
  Tom's presets, songs and mixer set-ups: `~/Documents/GigRig/`. Moving them from the laptop: `docs/linux-setup.md`, B4.
- **The Scarlett 18i16** (11 Dec 2026, first night on the W1): **only a CQ by its name is a CQ** (`deviceIsCQ`; `returnToOutput (r, outs, cq)`: return N on output N on any other interface, whatever its output count). On ALSA an interface that refuses every channel it names is opened with fewer (`AudioEngine::fewerChannels`; the Scarlett names 20 / 18, has 16 / 14 at 96 kHz), and the report says so ("Channels:"). The tests can be run from afar: orders `audio.open`, `audio.latency`, `audio.glitch`, `audio.tests` (`RemoteApi::doAudio`, `docs/remote.md`), so Claude on the rig can run them with nobody at the window.
- **The Scarlett's inputs** (12 Dec 2026, Tom: "I'll be using the Scarlett from now on"; `docs/linux-setup.md`, "The Scarlett's inputs"): **no saved file
  was moved.** Every act, song, chain, the tuner and the looper keep the CQ12T's socket numbers (the RIG socket); on a Focusrite the engine moves the
  interface's own sockets (the UNIT socket) onto them first thing in `AudioEngine::processInner` (`src/InputPatch.*`: In 1 electric -> 8, In 2 vocal -> 6,
  In 3 duo vocal -> 1, In 4 -> 5, In 5 acoustic -> 7, In 6 -> 4, In 7 -> 2, In 8 -> 3 (Tom's layout; Inst only on In 1 and 2), the rest as numbered; only pointers move). **Name a
  socket on any screen only through `inputs::label` (C++) or `GR.inName`/`GR.inChoices` (page), and hand a preamp only `inputs::unitOf`.** The
  latency ping, glitch check and play-through stay on the unit's sockets. **The Scarlett's Loopback** (its inputs 9 and 10 on the 18i16/18i20, 7 and 8 on the
  16i16: a copy of OUT 1 and 2; found on the W1 12 Dec 2026 when Tom's CQ-era Bass and Stomp channels on rig sockets 9 and 10 fed the main mix back into
  itself) **is heard as silence by everything in the rig, always** (`inputs::loopbackFirst`/`isLoopback`, screens say Loop 1 / Loop 2,
  `AudioEngine::loopbackWarnings`, report "Loopback:"; a check). Never let a channel, chain or the kick hear it. Switch **Scarlett inputs** (`audio.inputs`, `input-patch.txt`, words
  `scarlett`/`straight`: never rename) off = as every build before; the CQ never gets it. **The layout must change no sound: a Scarlett-ordered rig
  with it on sends what a CQ-wired rig sends, sample for sample** (check, part `inputs`). Same day: the **emergency rate switch** (`audio.rate`,
  96k / 64 or 48k / 32, remembered, refused while recording, soundchecking or testing; `AudioEngine::switchRate`, set by the Audio tab) and the
  **output routing** (`ScarlettPreamps::routeOutputs`: on an 18i16 analogue outputs 1 to 8 are made to play PCM 1 to 8, OUT 1 to 4 and the in-ears,
  so the unit's mixer and its Direct monitor never reach an output, and since 14 Dec 2026 its S/PDIF output plays PCM 9 and 10, the **phone feed** (the recording mix at its own level, `Mixer::setPhone`/`addPhone`, kept in `mixer.txt` keys `phone=`/`phonedb=`: never rename; outputs past the eight returns, never on a CQ; `docs/recording.md`, "The phone feed"; **on, off or at any level it must change no sample on any other output**, a check); on firmware 3.0 the first stream after a start is unclean, so the app opens a Scarlett once more 1.5 s after its first open (`reopenScarlettIfDue`, report "Start-up reopen:"), and each monitor group's (Main, Alt) source for outputs 1 to 8 is pinned to PCM N too, and a monitor knob or Master 20 dB or more down is a warning; looked at again every 2 s, a change on the unit is put back and warned about
  (`PreampBackend::warning`, rig warnings); nothing else of the unit's routing touched; report "Headphone sockets:", never rename). **A channel's
  Gain, Inst and 48V are sent only under the input layout they were set under** (`MixChannelSetup::preampLayout`, act key `preamplayout=`,
  `PreampControl::belongsHere`; an act without it = straight): the W1 saw an old act's Gain land on another socket. Proven on the W1 on build 430
  (layout, headphones, rate switch); the rest unproven until Tom says so.
- At a start on Linux the interface (a CQ or, since 12 Dec 2026, a Scarlett: `looksLikeInterface`) wins over a remembered device that is not one, the app looks for it for twenty seconds and, if nothing at all was there to open, goes on looking every two seconds until an interface shows (18 Dec 2026, `keepLooking`: the W1 started without the Scarlett and left it closed when its lead went back in; never after a pick by hand; and `AudioEngine::listDevices` makes its driver types afresh while nothing is open, because on Linux a type looks at the sound cards only once in its life: build 573 kept looking at the list of the app's start and never saw the Scarlett come back), and a device opens at the remembered buffer or 128 (`AudioPanel::refreshDevices`, 9 Dec 2026). **A Scarlett with nothing remembered for it opens at Tom's standard 96 kHz / 64** (decided 12 Dec 2026, measured clean on the W1; fallback 48 kHz / 32; `startSettingFor` in `src/DeviceReport.*`); a rate and buffer picked for it on the Audio tab are kept. The report's dropout watch says whether slow blocks were the app's work or the system holding the thread (`docs/health-warning.md`, "The rig computer's first night"); the app locks its memory (`mlockall`, on fault).
- **The W1's DSP spikes: found and cured (10 Dec 2026).** The built-in AMD graphics core powering itself off (GFXOFF) slowed every core to under a tenth for about 1.7 ms at each wake. `gigrig-tune` (in `linux/install.sh`) writes 0 to `/sys/kernel/debug/dri/*/amdgpu_gfxoff` at every start and leaves one word in `/run/gigrig-tune/gfxoff`; the report ("Graphics core's power saving"), `linux/rig-check.sh` and `linux/spike-look.sh` show it. **Never take that out of the tuning service.** The step knows the chip from `/sys/bus/pci/devices` (there before the driver) and waits for the driver's file; it runs before the sign-in screen, so **it must never write "none" when that list holds an AMD display chip** (build 407 did, and lost the cure at every start; `linux/gigrig-tune-test.sh`, run by CI). `src/SlowBlockWatch.*` still times every block on Linux, and the Audio tab's two switches (**Keep the processor awake**, **Sound work on one core**, `audio-tuning.txt`) stay off: neither helped and neither is needed. The whole story: `docs/health-warning.md`, "The W1's spikes: found and cured".
- **The last small spikes** (17 Dec 2026; cause found 18 Dec, cure to be confirmed by a week of the health log): a core woken from its deepest sleep ran the next block slow in every part. `gigrig-tune` switches off every sleep state slower than 100 us to wake and leaves a word in `/run/gigrig-tune/deepsleep` (report "Processor's deepest sleep"; `linux/gigrig-tune-test.sh`). **Never take that out, and never swap it for holding every core awake** (far hotter). `docs/health-warning.md`, "The stress test, and the cores' deepest sleep". Before that: about eighty blocks a day on the W1 ran three or four times long, "own work", no system marks. `src/effects/BlockLaps.h` is a stopwatch the sound thread presses as it leaves every effect, mixer channel, the looper and every output; the report's slow-block list names the pieces a slow block lost its time in ("Where the slow blocks lost their time"). **Same piece every time = that code; a different one each time = the processor pausing.** A new part of the sound thread's work presses its own lap (the caller presses before calling in); timing must change no sample (a check, part `backup`). `docs/health-warning.md`, "The last small spikes".
- **Starting another program** (10 Dec 2026, one 32 ms late block when a folder button was pressed): on Linux `fork` write-protects all of the app's memory and the sound thread waits. **Nothing in `src/` may call `startAsProcess`, `launchInDefaultBrowser`, `revealToUser`, `juce::ChildProcess` or open the desktop's file chooser: use `launch::open` and `launch::run` (`src/Launch.h`, `posix_spawn`).** CI's `tools/check_no_fork.sh` and a check in part `spare` hold it. `docs/health-warning.md`, "A folder button made one late block".
- **Claude's connection starts by itself** (Tom's yes, 12 Dec 2026): `linux/claude-remote.sh on` makes the desktop open a Terminal running
  `claude remote-control` in `~/gig-rig-code` at every log-in and start it again when it stops; `off` is the way back, `status` says (docs/linux-setup.md, Part F).
  A desktop window and not a systemd service on purpose: the app restarted from a Claude session must keep the log-in's real-time rights.
- **The rig's own Wi-Fi** (Tom's yes, 13 Dec 2026; `docs/rig-wifi.md`; set up on the W1, walk test passed on build 457): `linux/rig-wifi.sh setup`
  (once; changes nothing in the Wi-Fi in use) makes a hotspot that `gigrig-wifi.service` brings up at a start when the home Wi-Fi is not
  joined within 45 s, or after the home Wi-Fi has been gone two whole minutes; at home the rig stays on the home Wi-Fi so Claude can reach it.
  The hotspot takes the address the home router gives the rig (Tom's Chrome remembers it: one bookmark everywhere). `try N` is the test
  (the way back is booked first), `remove` the way back. **Its five rules are at the top of the script: never weaken them** (CI:
  `linux/rig-wifi-test.sh`, a pretend NetworkManager). The app only reads `/etc/gigrig-wifi/wifi.conf` and `/run/gigrig-wifi/state.txt`
  (`src/RigWifi.*`; health line `wifi`, report "RIG WI-FI:"; checks in part `spare`); their words: never rename. The password is never in them.
  2.4 GHz on the quietest of channels 1, 6, 11 by a scan at each start (Tom's decision; `band 5` is a choice). **The password and a join code are
  shown and changed only on the rig's own screen** (orders `wifi.show`/`wifi.password`, answered only when `RemoteServer` marks a request from
  127.x as `_here`; the script's `app-show`/`app-password` through a two-word sudo rule; the new password goes in on stdin, `launch::run`'s
  `input`): never answer them for another address and never keep, log or put the password in the state. Same rule for Tom's override buttons
  `wifi.hotspot` (a 4-hour `try`, comes back by itself) and `wifi.home` (`seek-home`: **leaves the hotspot only if the home Wi-Fi is seen and joins;
  otherwise the hotspot comes straight back**, Tom: never strand the tablet at a gig).
- **Internet from the phone** (Tom, 29 Dec 2026, for song requests at a gig; `docs/rig-wifi.md`, "Internet from the phone"; **not tried
  with his phone until he says so**): the phone on a USB lead with USB tethering on; the tablet stays on the rig's hotspot. `linux/phone-internet.sh setup`
  writes one NetworkManager file that makes a tethering phone the LAST way to the internet (metric 700). **Its five rules are at the top of the script:
  never weaken them; never let the phone win over the home Wi-Fi** (Claude's way in; the Drive upload also checks `ip route get` leaves by the Wi-Fi).
  The app only reads `/sys/class/net` and `/proc/net/route` (`rigwifi::readPhone`; health line `phone`, report `PHONE INTERNET:`, never rename).
  One phone cannot tether and film from USB OUT at once (one USB socket, two bosses).
- **The tablet app** (Tom, 20 Dec 2026; `docs/tablet-app.md`; **not tried on his tablet until he says so**): Chrome installs the page as an app
  (no browser bar, `display: fullscreen`) only from a secure address, so `linux/rig-https.sh setup` puts nginx on 443 in front of port 8080 with
  the rig's own certificate authority (name-constrained to private addresses, `rig` and `.local`; works offline). **Its five rules are at the top
  of the script: never weaken them.** nginx marks every request `X-GigRig-Via`, and **a marked request is never this computer's own screen**
  (`RemoteServer::isThisComputer`). `remote/sw.js` (registered only over https, never on the board) fetches every page file from the rig first and
  keeps a copy only to open the **demo** with an amber DEMO bar when the rig can not be reached (Tom: show friends; it reopens the real rig by
  itself). A new script in `remote/index.html` goes in `sw.js`'s `FILES` too (a check). In plain Chrome a touch asks for full screen.
- **Finished recordings to Google Drive** (Tom, 29 Dec 2026: "once I'm on my own Wi-Fi", masters and client copies only; `docs/drive-upload.md`;
  **not set up or tried on the W1 until Tom says so**): `linux/drive-upload.sh setup` (once, at the rig's screen: rclone, Google's sign-in with the
  `drive.file` scope, notes the home Wi-Fi, a systemd user timer every ten minutes). **Its five rules are at the top of the script: never weaken them**
  (never delete or sync; only on the noted home Wi-Fi and never on the hotspot; never while the app's `rig-busy.txt` says anything but `none`, or is
  over three minutes old while the app runs; only `Master *.wav` and files named in `Client copies.txt`; nothing secret in a file the app reads; CI:
  `linux/drive-upload-test.sh`). The app writes `rig-busy.txt` (`src/DriveUpload.*`, only from `MainComponent`, never a self-test's engine) and reads
  the script's `state.txt` for the report's "DRIVE UPLOAD:" line. Words on Tom's disk: never rename, only add.
- **Looking live** (Tom's idea, 9 Dec 2026): a Claude session on the rig itself runs `linux/spike-look.sh` (looks only; `--deep` with sudo adds the kernel's stall detector and a trace) while the app plays. The brief, what may be tried live and each way back: `docs/health-warning.md`, "Looking live on the rig computer". One change at a time; nothing is a fix until it is in a script or the app, through a pull request.
- **The board's screen** (the Newhaven 10.1 inch, 1024 x 600, mounted turned round; 15 Dec 2026): `linux/board-screen.sh --on-start`
  turns its picture and touch upside down (`xrandr`, `xinput map-to-output`, again at each log-in and plug-in), opens the page only on
  it and closes it when it is unplugged; a screen bigger than 1280 x 800 is never taken for it or turned (CI: `linux/board-screen-test.sh`).
  The W1 has one HDMI socket. Settings `~/gigrig/board-screen.txt` (words `turn`, `zoom`, `output`, `touch`, `name`: never rename).
  **The loading screen** (27 Dec 2026): while the page opens, and when the screen's own power comes back, a cover over the board's screen
  only (`linux/board-cover.py`, Pillow) shows the logo (`remote/logo.png`, or `~/gigrig/splash.png`) in a ring whose amber glow runs round,
  name **Black Box** under it (undecided name); the page shows the same (`#splash`) until the rig answers, and the tablet app's icon matches
  (`tools/make_app_icon.py`; `docs/tablet-app.md`, "The look at start-up"). The cover always lifts by itself (150 s).
- Updates: `linux/update.sh` (the **Gig Rig: update** icon) fetches, self-tests and switches a build with no `sudo`; it never closes the running app without a yes. A fresh computer: `linux/bootstrap.sh`. The phone as break music: `linux/break-music.sh` (optional, unproven on hardware).
- The desktop runs X11, so `import -window root shot.png` (ImageMagick) or
  `gnome-screenshot -f shot.png` can show what is on screen.
- If you are running on the rig itself: never update packages, change kernel
  options or restart the app while Tom might be playing. Ask first. Changes go
  through the scripts in `linux/` so they can be repeated on a fresh install.

## The starter manual

First draft 28 Nov 2026, for the blank-slate starter (someone who is not Tom). **`docs/starter-manual.md`
is the guide. Keep it true:** chapter 1 (install, interface tuning, glitch and load checks) repeats
facts from `docs/linux-setup.md` and the README's Stage 1, so change them together. Chapters 2 to 8
are outlines. Its **Today** boxes list what the starter version still has to change.

## Songs and their sounds

Built 25 Nov 2026 (the song-linking batch); **`docs/songs.md` is the guide. Keep it true.**
A song entry is a text file in `Documents/GigRig/Songs` that names effect presets per chain
(it does not copy them), plus its own changes, switches and amp list. `Default sounds.txt` is
what songs without lines of their own use. Program changes from Songbook Pro load entries.
Logic in `src/SongBook.*` (no screen, checked by `src/SongSelfTest.cpp`), screen in
`src/SongsPanel.*`. The words used in song files (chain, effect, setting and switch-action
names) are saved on Tom's disk: never rename them, only add.

## The songbook

Built 19 Dec 2026 (Tom's ask: nearly everything Songbook Pro does, inside the rig; **not tried by Tom until he says so**).
**`docs/songbook.md` is the guide. Keep it true.** Words and chords on the page's **Book** screen (`remote/book.js`; a tablet
stood upright first, a phone second, **never the board's own screen**), in place of Songbook Pro. All the thinking is
`src/ChordBook.*` (no screen, no sound; checks `src/ChordBookSelfTest.cpp`, part `book`): song files in ChordPro, chords moved
by transpose less capo, folders, setlists, the auto scroll's clock (the rig's, so every screen scrolls together), a Songbook
Pro backup import and an Ultimate Guitar search and import. **Not `SongBook`** (the rig's sounds and looper layouts): a chart
names one of those by name or program number, or neither (the general set-up), and picking it goes through
`SongBook::chooseFromBook`. The PAGE switch, the SONG knob and the FX D / FX E screens' names follow the songbook when it
holds songs and the page turner is off (`MainComponent::bookInCharge`; Tom, 19 Dec 2026). The scroll starts when a song opens
(his pick). **A song's key in a setlist is that setlist's alone** (`book.setKey`, setlist file lines `transpose =` / `capo =`
under a song, never rename): it must never change the song's own file, and no other list shows it (checks). Rules:

- **Never commit a real song's words or one of Tom's charts.** Checks and the demo use made-up songs only.
- The folder `Documents/GigRig/Songbook`, its file names, the `x_rig_*` directives, the setlist lines and `songbook.txt`'s
  words are on Tom's disk: never rename, only add (the list is at the top of `src/ChordBook.h`).
- **The web fetch takes only an https address on Ultimate Guitar's own two hosts** (`ChordBook::webAddressAllowed`), handed
  to `curl` as one argument through `launch::run` on its own thread. Never weaken it; the page never names a program.
- **The Ultimate Guitar half met the real site on 19 Dec 2026** (the W1 fetched a search and a song page with the app's own command: every field is where the code looks; **the site's key is the SOUNDING key and its chords are the capo's shapes**, so an imported chart's key is the site's less the capo; first written from the page layout as known, checked on a made-up
  page): mend `chartFromWebPage` / `resultsFromSearchPage` when the W1 shows otherwise.
  **A fetched page is about 160 KB: `fetchPage` asks `launch::run` to keep `ChordBook::webPageLimit`** (the launcher's usual
  64 KB cut every real page short on build 602, so search and import both failed on the W1; a check sends a page of the
  real size down that road).
- **A second look at the real site** (19 Dec 2026, twelve awkward songs fetched on the W1, words masked before they left it): `ChordBook::bodyFromSiteText`
  uses the site's `[ch]` and `[tab]` marks (a riff block goes in `{sot}`; a note among marked chords becomes ChordPro's `[*Riff 1]`; **every ordinary line is
  kept column for column**), and `Chart::lines` hands a third item in a part for what is no chord (x4, a bar line, a `[*note]`: drawn grey, never moved).
  Tablature and chord-with-fingering lines are kind `t`. The made-up song in the checks holds every case found; **not looked at by Tom until he says so.**
- **A fetched song waits unsaved** (Tom, 24 Dec 2026): `ChordBook::waiting`, the page's **Keep this song?** window (`previewSheet`),
  orders `book.keep` / `book.drop`, `book.get` with `waiting`; only the screen that asked opens it.
- Deleting moves a file to `Songbook/Deleted`: nothing is destroyed. Gig mode refuses `book.remove`, `book.upload`, `book.own`.

## The mixer

Built 26 Nov 2026 (two builds the same day); **`docs/mixer.md` is the guide. Keep it true.** The mixer
is inside the engine (`src/Mixer.*`, no screen, checked by `src/MixerSelfTest.cpp`), its own
blocks are in `src/effects/mixer/`, its screen is `src/MixerPanel.*`. It is **off by default
and off must stay sample-for-sample what the app did before it existed** (the first mixer
check in the self-test). Each loop is recorded after its channel's own processing (Trim, gate, EQ, compressors) and returns to that channel after it, so layers never pile into a compressor;
the mixer's reverbs and delays are after the looper; the mixer adds no delay. Presets (act,
venue, monitors, output) are text files in `Documents/GigRig/Mixer`: their section names,
keys and block ids are saved on Tom's disk, so never rename them, only add. A song may set a
channel's sends to the mixer's reverbs and delays (`send =` lines, an overlay on the act) and
which reverb or delay each of the mixer's four effects is and its settings (`mixer effect =`
lines, an overlay on the act's own effect; Tom's decision, 27 Nov 2026), and nothing else in the mixer:
**a song never changes the venue itself** (each effect's EQ, cuts and levels, the main output).
Tom's split (27 Nov 2026): the song carries a reverb's or delay's own settings, the send level is
the venue's choice. `moveToMixer` in `src/SongBook.cpp` (the Songs tab button) moves old songs over.
Since 29 Nov 2026 (Tom's ask): **in-ear channels** (`MixChannelSetup::iem`, channels 8 and 9, socket shared with
a vocal): the fader is the send to one monitor only, after all its own processing; never in the main mix, a
reverb, a fill or the recording mix, and silent unless that monitor is ticked **IEM** (`inears`) and the ordinary
channel on its socket is on (Tom, 30 Nov 2026: both start on and come in by themselves); drawn teal; its own reverb
(`iemVerb`, section `[channel N in-ear reverb]`; the steel plate since 28 Dec 2026, heard wide in in-ears that are left and right, `conformIemVerb` carries an older act's plate over) is heard only there. IEM makes a monitor stereo on its pair (`setMonitorInEars`).
**A monitor can follow the main mix** (Tom, 14 Dec 2026, one wedge for a duo; `docs/mixer.md`, "One wedge for a duo"): `MixOutputSetup::follow` on a monitor (starts false; a monitors set-up without `source=` reads as false), the main mix at the fills' tap (`fohTap`) with the monitor's own chain and level; **never the FOH fader, the main's EQ/limiter/level, break music or the tuner's whole-mix silence** (checks). **Fill 1 and Fill 2** (outputs 3 and 4, on no socket by default, saved with the venue): follow the main mix (since 10 Dec 2026 taken
before the main output's EQ, see "The FOH fader" below) with their own EQ, speaker delay (set in metres, plus `fillLeadMs`) and level, or take their own sends (an aux or sub).
**What an act and a venue recall** (Tom's decision, 4 Dec 2026; `docs/mixer.md` has the section): **the act is the mix, everything before the
main fader** (every channel with its names and every send, the main output's compressor, bus compressor and tape, section
`[main compressors]`, and since 6 Dec 2026 the SOUND of the four mixer effects: type, settings, EQ, cuts, on, monitor sends; `[fx N]` sections
written without their `return` line); **the venue is the room** (the main output's EQ, notches, limiter, line delay and level, the fills, and
of the four mixer effects their LEVEL only, `returnDb`; Tom, 6 Dec 2026). **A venue load must change no channel, no main compressor and nothing
of a mixer effect but its level; an act load must change nothing of the venue; the main level never jumps up on a venue load** (checks).
Venue files still hold the whole main chain and the whole of each effect for older builds; an act saved before 6 Dec leaves the effects as they are.
**Output sockets** (Tom, 7 Dec 2026, the move to the Focusrite Scarlett 18i16; `docs/mixer.md`, "The output sockets"): SIX sockets, eight signals:
OUT 1 to OUT 4 (until 9 Dec 2026 Main L, Main R, Aux 1, Aux 2), IEM 1 L + R, IEM 2 L + R (`outputSocketName`; the in-ear sockets are the interface's two headphone outputs). On every
interface but the CQ `AudioEngine::open` calls `Mixer::setMainLocked`, and then `Mixer::outputSocket`/`outputPair`/`outputMono`/`outputInEars` say where
each output REALLY leaves: the main mix on returns 1 and 2 until it is moved; **In-ears 1 and 2** (outputs 5 and 6, `isEarsOutput`, file sections
`[output fill 3]`/`[output fill 4]` because for one day they were "Spare 1/2": never rename) on returns 5 + 6 and 7 + 8, stereo, always live; a monitor a
mono wedge on Out 3 or Out 4 (`usualMonitorReturn`); a fill on no socket until put on one.
**Any output on any of the four, saved with the venue** (Tom, 9 Dec 2026: "the main channel should have a mono option, and outputs should be assignable to
output sockets ... saved with a venue"; his usual night is one speaker, a wedge each and a mono fill to the house system): `MixOutputSetup::rigSocket`
(`rigSocketUsual` = never chosen = as before that day, -1 none, 0 to 3), set by `Mixer::setRigSocket`. The main mix on one socket is mono there and frees
the other; never chosen it is on Out 1 + 2 (its `mono` flag then says one signal on both, or left and right). **One socket, one mix; nothing takes a socket
the main mix is on, and the main mix is never without one unless Tom chose None for it (`setMainNoSocket`, 18 Dec 2026, festival direct outs; venue word `main=none`); a fill is one signal on one socket (Tom: no stereo fills).** Venue files hold it in
`[output sockets]` (keys `main`, `monitor 1`, `monitor 2`, `fill 1`, `fill 2`; words `usual`, `none`, 1 to 4: on Tom's disk, never rename), the monitors'
sockets too; a venue saved before names none and leaves them; a monitors set-up never moves one. Page: **To** on an output's Level page (`mix.out` keys
`socket`, `mono`; state `mixer.rigSockets`).
**`rigSocket` is apart from `firstReturn` and `pair`, which stay the CQ's wiring and are untouched by it, so the CQ test wiring comes back as it was;
unlocked (the CQ, every simulated device) nothing may change** (checks). **An in-ears output is the in-ear side of one monitor** (`Mixer::earsLive`, `Out::twin`): it takes that monitor's sends
with the in-ear channel in place of the ordinary vocal send, and the monitor is then the wedge and never hears the in-ear channel (a check). It is live
whenever it is on a socket, so on the CQ it does nothing until Tom puts it on a pair of returns; saved with the MONITORS set-up. The old `inEars` switch
of a monitor only works unlocked. Page: an output's Level page, **To**, `mix.out` key `socket`. **The MON knobs** (Tom, 11 Dec 2026; `docs/mixer.md`, "The MON knobs on the in-ears"): a monitor's `knobEars` (**Knob: Wedge / IEM**, monitors set-up key `knob=` with words `wedge`/`ears`, never rename) makes its board knob turn and mute its in-ears output while that one is live (`Mixer::knobOutput`); **it changes nothing that is heard**. **Not proven on the Scarlett yet** (bought 11 Dec 2026).
The interface's inputs (1 electric, 2 and 3 vocals, 4 spare mic, 5 acoustic, 6 to 8 line): acts, songs and chains still name the CQ's sockets, and since 12 Dec 2026 the engine moves the Scarlett's onto them (see "The Scarlett's inputs" above). **Last time**: unsaved changes to the venue in use are kept in
`Venues/Last time/<name>.txt` (`Mixer::keepVenueLastTime`) and load with `mix.preset`'s `last`; saving the venue removes the copy. Page: Mixer,
Presets, **Venues** (`venueSheet` in `remote/screens.js`). **Channel names**: the act's (`mix.name`), or a song's own while it is loaded
(`channel name = 6 / Keys` in the song file, `Mixer::setSongNames`: only what the screens show; since 11 Dec 2026, Tom's word, the page no longer offers to set one, it only obeys a file that has one and offers **Song name off**; the act's **Name** sits beside **From**). New sections, keys and the folder name are on Tom's disk: never rename.
**7 Dec 2026** (Tom's look round build 324; `docs/mixer.md`, "What changed on 7 December 2026"): **an output's blocks RUN in `outputRunOrder`**
(compressor, bus compressor, EQ, notches, tape, limiter, line delay) **but keep their places in `MixOutputSetup::chain`** (`outEq` ...), so files and the
`mix.param` slots are as before; meters read `outputRunPlace`. **The notch filters are off the screens** (start off; drawn only while a saved venue has
cuts in them) and `mixeq` has six bells (`b5*`, `b6*`, added after every older setting; `EqCurveMath.h`, `remote/eq-curve.js` and `EqCurveView` in step).
**A mixer effect has no filters block:** `foldWetCuts` moves `lowcut=`/`highcut=` of any file read into the HPF and LPF of the effect's EQ (same filter,
a check holds the sound); the lines are still written, at their ends. Page order EQ, effect, Sends. **Pre or Post is each send's own choice** (Tom, the evening of 7 Dec 2026, the Wing's way; `docs/mixer.md`):
`MixChannelSetup::monTap`/`fillTap` (`sendAsOutput` = as the output's `preFader` and `tap` say, how every send starts and all an older act holds; `sendPost`; `sendPre`) and
the channel's `preTap` (where its Pre sends to the monitors are taken); act keys `monitorNtap=`, `fillNtap=`, `pretap=`, written only when set, never rename; **a send with no choice of
its own must sound exactly as before, and its own choice wins over the output's** (checks); page: a switch under each send's fader, `mix.ch` keys `monTap0`, `fillTap0`, `preTap`. **Stereo** on a channel's Input page is `mix.ch`
key `link` (this channel + the next; refused next to an in-ear channel). **Tom's answers the same night:** every output's sends start AFTER the fader
(`MixOutputSetup::preFader` false; the new key `sends=pre|post` is obeyed, the old `prefader=` line is still written for older builds but no longer read, so
a set-up saved before reads as Post); (the "Spare 1 and Spare 2" mixes and `Mixer::placeFills` of that night are gone: those two outputs are In-ears 1 and 2, above; the keys `fill3=`, `fill4=` and `fillsplaced=` are still read and written, never rename); **a stereo channel is one strip** (since the evening of 7 Dec ANY channel but an in-ear one: its right side is carried by a spare channel not in use, `MixChannelSetup::linkTo`, `stereoRightOf`/`stereoLeftOf`, act key `stereowith=` with `link=` left 0 for older builds, never rename; **never look for a pair at c + 1 or c - 1 again, and making a channel stereo must not change the channels beside it** (checks); the page never draws a
`linked` channel: `shownChannel`; L from / R from on the left side's Input page; inside it is still the linked pair).
**Festival direct outs** (Tom, 18 Dec 2026; `docs/mixer.md`, "Festival direct outs"; **not tried on the Scarlett until Tom says so**): `MixerSetup::directOut`, one
channel (or -1) per output signal (Out 1 to 4, IEM 1 L to IEM 2 R), `Mixer::setDirectOut`, order `mix.direct`, page **Direct** on a channel's Input page. The old tap
(after effects and Trim, with loops, no mixer). **Saved with the venue** (`[direct outs]`, keys `out 1` ... `iem 2 r`, words `none`: never rename); **a venue without the
section has none**. **The main mix may be on no socket** (Tom: no main mix with direct outs; `Mixer::setMainNoSocket`, `mix.out` `socket` -1, a warning while it lasts), so four directs fit Out 1 to 4. Never on a socket the main mix is on (`directHeardOn`); a wedge or fill there goes to none and a later one takes it back; a direct on an in-ear jack takes
that In-ears output off it (`settledRigSocket`). Locked only: **on the rig's sockets the old per-channel `directReturn` (a CQ return) is never heard** (`directReturnNow`);
**unlocked, a festival direct changes no sample** (checks, part `mixer`).
**Eight effect slots** (Tom, 28 Dec 2026, the same day; `docs/mixer.md`, "Eight effect slots"; **not seen by Tom until he says so**): `numMixFx` 8,
`firstSpareFx` 4. FX 5 to FX 8 are spare: off to start, **on no screen until + FX switches one on** (Tom: "disappearing works well"; `hiddenFx` in
`remote/screens.js`, state `spare`), **an off slot changes no sample whatever is sent to it, and an act saved before them switches them off again with
nothing sent** (checks). Slots 1 to 4 keep their numbers; `[fx 5]` to `[fx 8]` and `fx5=` to `fx8=` are only added. **On an upright phone the FX bank
is one tab that turns its page (FX 1/2): never add a tab or a row there** (Tom: tabs squashed too small to press, faders kept long).
**A slot's pages** (Tom, 1 Jan 2027; `docs/mixer.md`, "A slot's pages"; **not seen by Tom until he says so**): Setup (Name, Colour, On / Off, Save to song,
Save as default, **Reset** (`mix.fx` key `reset`: name, colour, effect and EQ to a fresh slot's; on, levels and sends stay), **Remove FX**), Feeds (every channel's send to it: the channels' own sends, `mix.ch` key `fxN`), EQ, the effect, Sends. `mix.fx` key `remove`:
the slot back to how one starts, off, every send to it gone, `MixFxSetup::removed` (act key `removed=` in `[fx N]`, written only when set, never rename; **a
slot that is on is never removed**; state `spare` is true for it, so the page's `hiddenFx` needs nothing more). Its level into the main mix is the venue's and stays.
**Duck and an effect's in-ear level** (Tom, 1 Jan 2027; `docs/mixer.md`, "A slot's pages"; **not heard by Tom until he says so**): `MixFxSetup::duckKey` (a channel, -1
none; `duckDb`, `duckThreshDb`, `duckReleaseMs`; act keys `duckkey=`, `duck=`, `duckthresh=`, `duckrelease=`, written only with a key): the key channel, after its processing
and before its fader, turns the slot's whole wet sound down in `Mixer::process`. **No key, or a silent key, changes no sample** (a check). `MixFxSetup::earDb`
(`earsAsMonitor` = never set = the monitor's send feeds its in-ears, as before; act keys `ears1=`, `ears2=`): the effect's own level in a live In-ears output; **set, it
changes that in-ears output only** (a check). Never rename the keys. The same day the Bluetooth fader moved from the FX bank to the end of the Inputs (page only).
**The effect slots** (Tom, 28 Dec 2026; `docs/mixer.md`, "The effect slots"; **not seen by Tom until he says so**): the mixer effects belong to no job.
A fresh rig names them FX 1 to FX 4 with a flat EQ in front; `MixFxSetup::name` and `colour` are Tom's own (the act's: `[fx N]` keys `name=`, `colour=`, never
rename; orders `mix.name` with `f`, `mix.fx` key `colour`; **looks only, a check**). **What a slot may hold is every effect whose line in
`src/effects/Registry.cpp` ends with "Reverb" or "Delay"** (or "Mod": the rack chorus, `spatialchorus`; the pedal chorus was there for a day, 27 Dec 2026, and is "Kept" since Tom's word of 28 Dec; the mixer sets the never-saved text `send` on both so a send is the voices alone) (`EffectType::mixerSlot`; `mixerFxChoices()` and the page's Type drop-down, `GR.mixFxGroups`, both read
it: a new reverb or delay touches neither; **studio gear only, no stomp boxes** (Tom); the spring's word is "Kept", not offered but still loaded from older
acts and songs: take one off the list that way, never by removing its word). **A song file's name for a slot must keep finding it:** `mixerEffectFromWords` tries the slots' names now, then
`fx N`, then the four names they had before that day (`oldNames`, on Tom's disk: never take one out), and the rig writes `fx N`.
**Rearrange** (3 Dec 2026, Tom's end-of-project goal): a channel's blocks can run in another order (`MixChannelSetup::order`,
key `order=` written only when not standard, so old files and the standard order are untouched). The strip stays in its fixed
places; a new order warms up on a second pair of chains and fades across (`Mixer::reorderWarmSeconds`): no click, no swell (checks).
Input first and loops, fader, sends after the whole chain, whatever the order. Page: **Order** on a channel's page (`mix.order`).

**Deleting a saved set-up** (8 Dec 2026, Tom's ask; `docs/mixer.md`, "Deleting a saved act, venue or monitor set-up"): `Mixer::removePreset` (order `mix.forget`,
the page asks first) moves the file into the folder `Deleted` beside it, with a venue's last-time copy. **It must never destroy a file, never change what is heard
or loaded, and a starter set-up that was deleted is not written again** (checks). The folder name and the "(deleted ...)" ending are on Tom's disk: never rename.

**The feedback guard and a runaway input** (8 Dec 2026, Tom's loop through the CQ; `docs/mixer.md`, "When the mixer silences itself", and `docs/health-warning.md`,
"A runaway input"): the guard's Reset is on every screen (live `howl`, the red MIXER SILENCED chip, order `mix.guardReset`); `Mixer::warnings` names an output on a return
the CQ sends back into a socket in use (only unlocked, so only the CQ). `AudioEngine::processBlock` is a thin outer layer round `processInner`: it holds any input block with a
sample over `wildLevel` (8) or not a number to that level and scrubs not-a-number from the returns. **Ordinary sound must never be touched by it, and after any bad input the
sound must come back by itself** (checks). **Mute inputs also stops sound on an input from fading the break music** (a check in `BreakMusicSelfTest.cpp`).

**Channels 10 to 12 and the kick's socket** (4 Dec 2026, Tom's ask; `docs/mixer.md`, "The spare channels"): with the board's own pad the stomp
needs no input of the interface, so eight sockets want eight channels plus the kick. `numMixChannels` is 12: channels 10 to 12
(`firstSpareChannel`; named Channel 8, 9 and 10 by Tom's count, which leaves out the in-ear channels) start off on no socket, are left off the faders page until switched on (state `spare`, **+ Ch**), and **an act saved
before them switches them off again** (a check). Channels 1 to 9 keep their numbers (act files; the in-ear channels are still 8 and 9).
A channel's socket is set from the page (`mix.ch` key `socket`, label From). **The kick's socket may be past the interface's last input**
(`inside` in `AudioEngine::processBlock`): it is then a socket inside the rig, so the Stomp channel and the looper still get the kick (a check).

**SC HPF and the compressor's key** (4 Dec 2026, Tom's ask; `docs/mixer.md`, "SC HPF" and "The compressor's key"): every compressor
(`mixcomp`, `comp`, `la2a`, `buscomp`) has `listencut` (label SC HPF), a low cut on what it listens to and never on the sound; fully
down is Off and then it is not there at all. A new compressor adds it with `Effect::addListenCut` and joins `listenCutChecks`
(`EffectChecks.cpp`, which fails if one is left out). A channel's own `mixcomp` can take another channel as its **key**
(`MixChannelSetup::compKey`, act key `compkey=` written only when set, remote `mix.ch` key `compKey`): keyed, it leaves the strip and
works **after the looper** on live sound and loops together (`Chan::ducker`, in `Mixer::process`), hearing the key channel after its
processing and before its fader. **Key off must be the ordinary compressor, sample for sample; a loop is never recorded with the ducking
in it** (checks). Only the plain compressor has a key (Tom: not every compressor, it clutters the screen).

**Tom's own fader banks** (5 Dec 2026, Tom's ask; `docs/mixer.md`, "Your own fader banks"): up to four named banks of up to eight faders
(channels, returns, outputs, Bluetooth), the first tabs on the Mixer screen. `src/FaderBanks.*` (no screen, no mixer; checks in
`src/MixerSelfTest.cpp`), kept by `Mixer::faderBanks` and **saved with the act** (`[fader bank N]`, keys `name` and `faders`, and the fader
words: on Tom's disk, never rename, only add); an act saved before them has none. Order `mix.bank`. **A bank only says what the page draws:
it must change nothing that is heard** (a check). A DCA was left out on purpose: a fill that follows the main mix is already after the main fader.
The page's **Custom** button swaps the tabs between his banks and the standard three (`GR.ui.mixLayout`, the page's own choice, not saved);
on a phone a bank of more than five faders takes two tabs.

**The FOH fader** (10 Dec 2026, Tom's ask, the CQ's way; `docs/mixer.md`, "The FOH fader"; not tried at a gig): `MixerSetup::fohDb`, `Mixer::setFoh`, one level
with no processing over the main mix and both fills (never a monitor or the in-ears), applied last in `Mixer::process` so its sums are a DCA's, **the break music and
Bluetooth under it too** (Tom: the balance he sets at home must hold). `Mixer::setFohMute` is the fader at nothing: **everything to the audience silent, break music and Bluetooth
too, the monitors untouched** (Tom's pick the same day); playing then does not fade the break music (`AudioEngine`), and it is never saved. **A fill
that follows the main mix now takes it between the main output's compressors and its EQ** (`fx::Chain::setTap`, `fohTap`): the main output's EQ, limiter, delay, level
and mute are the main speaker's alone. **At 0 dB and unmuted the FOH fader must touch no sample; a monitor never moves with it; a venue load never raises it; the mute
is never saved** (checks). Venue section `[foh]`, key `level` (on Tom's disk: never rename); a venue without it leaves the fader. Order `mix.foh`, state `mixer.foh`,
live `fohMute`. **ENC 1 is the FOH fader and its mute** (`BoardKnobs`; engraved FOH, was MAIN): the main output's own level is on the screen only.

**Mute inputs** (5 Dec 2026, Tom's ask, for set breaks; `docs/mixer.md`, "Mute inputs"): `Mixer::setInputsMuted` fades every channel's live
sound out where it enters the channel, the tuner's way (`inputsOffNow` in `Mixer::process`). **It must never touch the break music, the
Bluetooth fader or a channel's own mute, and it is never saved: the rig always starts with it off** (checks in `BreakMusicSelfTest.cpp`).
Order `mix.muteIn`, state `mixer.inMute`, live `inMute` (the red INPUTS MUTED chip on every screen); on the board, ENC 2 held (`BoardKnobs`).

**Gain beside Trim** (7 Dec 2026, Tom's ask; `docs/mixer.md`, "Gain"; since 11 Dec 2026 the Scarlett 4th gen on Linux can be set, below; every other rig has "no control"): the interface's
own preamp gain per channel, `MixChannelSetup::gainDb` (`gainNotSet` = never set), act key `gain=` written only once set (on Tom's disk: never rename).
`src/PreampControl.*` (no screen, message thread only; checks `src/PreampSelfTest.cpp`, part `gain`, against a pretend interface): a `PreampBackend`
knows one make of interface, `makePreampBackend` picks it by the device's name; `AudioEngine::tick` calls `follow (Mixer&)`. **The Scarlett 16i16/18i16/18i20
4th gen** (11 Dec 2026, Tom's 18i16; `docs/mixer.md`, "Gain, 48V and Inst on the Scarlett"; **not tried on the unit until Tom says so**): `src/ScarlettPreamps.*`
finds fcp-server's ALSA controls by name (`Line In N Gain Capture Volume`, `... Phantom Power Capture Switch`, `... Level Capture Enum`) through alsa-lib behind
`CardControls` (a pretend card in the checks; the real half compiles only with `JUCE_ALSA`, so the file includes `juce_audio_devices.h`, and CI's Linux job checks the app calls `snd_ctl_elem_write`: build 424 shipped without it); the helper is installed by `linux/scarlett-controls.sh` (pinned commit; `install.sh` runs it when a Scarlett is plugged in;
CI builds it). The unit's Line In N is unit socket N - 1, reached from a channel's rig socket through `inputs::unitOf` (12 Dec 2026, `src/InputPatch.h`). **Inst** is saved with the act (`MixChannelSetup::inst`, key `inst=`, written only once set, never rename), and since 12 Dec 2026 the Scarlett's **Air** (0 Off, 1 Presence, 2 Presence + Drive; `... Air Capture Enum`, key `air=`) and **Safe** (`... Safe Capture Switch`, key `safe=`) the same way (never rename; page buttons Air / Air Pres / Air Drive and Safe). **Auto** (12 Dec 2026, Tom: optional, he sets Gain by hand) runs the unit's own Auto Gain (`... Autogain Capture Switch` and `... Autogain Status Capture Enum`; `PreampControl::autoGain`, `mix.ch` key `auto`): **never saved and never started but by a press; no Gain is sent to that input while it listens; when it ends the unit's Gain goes into the act** (checks). A Gain, Inst, Air or Safe turned
on the unit itself is taken into the act (only on a channel the rig has set). **48 V: saved with the act since 12 Dec 2026 (Tom's change; `MixChannelSetup::phantom`, key `phantom=`, never rename) but NEVER switched on by itself:
an act or start that wants it on puts the socket on `PreampControl::pendingPhantom`, every screen asks once ("48V on In 1. Are you sure?", short on Tom's word 13 Dec 2026; live `ask48`,
`askPhantom` in `remote/core.js`) and only Continue (`mix.phantomGo`) switches it on; `mix.ch` key `phantom` true is refused without `"sure": true`; off is obeyed at once** (checks).
**The 48V mute** (Tom, 13 Dec 2026): every 48 V switch the rig makes, on or off, goes through `PreampControl::switchPhantom`: the channels on that rig socket fade out
(`Mixer::setSocketsHushed`, the tuner's fade), the unit is told `phantomWaitMs` (60) later and they come back `phantomHushMs` (3 s) after; never saved; nothing hushed changes no sample (checks, part `gain`).
After Auto Gain is stopped by a press the button says plain **Auto** again (the 18i16 answers "Root"). Page: 48V and Inst buttons under Gain (`preampSwitches` in `remote/screens.js`).
Another make: one new file and one line in `makePreampBackend`. **No control must take no order, save nothing and send nothing; a channel never set leaves
its preamp alone (so an older act moves none); the mixer off sends nothing; setting a Gain changes no sample in the rig** (checks). Page: Gain knob left of
Trim on a channel's Input page (`gainBox` in `remote/screens.js`, `mix.ch` key `gain`), dimmed "No control" without a backend; `showWithoutControl` false
hides it everywhere (Tom: if the interface cannot be controlled he just uses Trim).

## Recording

Built 28 Nov 2026; **`docs/recording.md` is the guide. Keep it true.** `src/MixRecorder.*` writes
the files (the audio thread only queues, a background thread writes; a slow drive loses samples
from the files, never from the sound). The Mixer feeds it: each channel at its own tap point
(`RecordPoint`), the main mix, each mixer effect's wet sound, and the **recording mix**, a second
stereo balance (per-channel level against the main mix and its own pan, then its own EQ, bus
compressor and limiter) that is only ever written to a file and is only worked on while it is
recorded. **A rig that is recording must send every return exactly what a rig that is not
recording sends** (a check); every file of a recording must be the same length. With the mixer
off `Mixer::recordWithoutMixing` still records the sockets. Screen: `src/RecordingPanel.*`
(the Recording tab) and the remote page's Record screen (`rec.*` orders). Record points, the
`reclevel`/`recpan` keys and the `[recording]` sections are saved in act files on Tom's disk:
never rename, only add.

**The Record screen by job** (Tom, 29 Dec 2026; `docs/recording.md`, "The Record screen, by job"): front page Record setup / Post production (Files is its own page),
a recording's page Playback / Post production (1 Tune vocal, 2 Remix, 3 Remaster, 4 Client copy) / Manage (names of 1 Jan 2027, Tom: desk words; was Tonight, After the gig, Play it back, Make a new mix, Look after it); the recording mix's row is the "master chain" on every page;
channels and effects are drawn in their mixer colours (`channelColour`, `fxColour`). Only buttons moved: the same orders.
**4 Client copy** (Tom, 29 Dec 2026; `docs/recording.md`, "The client copy"; not tried by Tom): `src/ClientCopy.*` makes a master into
"<song> - <date>.mp3" (320 kbps, `lame` or `ffmpeg` through `launch::run` at nice 19 on its own thread; neither there, a 16-bit WAV) in the
same recording's folder; **the master is never written to** (a check). Order `recs.client`, live `client`, state `masterList`; the file
`Client copies.txt` (lines `<copy> = <master>`) and the master's name ending `(a to b s)` are read: never rename.

**The master chain** (Tom, 28 Dec 2026; `docs/recording.md`, "The master chain"; **not heard by Tom until he says so**): the recording mix
runs `src/MasterChain.*`, one row of effects on BOTH sides at once (linked; before, a mono chain a side), in `recRunOrder` (`src/Mixer.h`,
the one place to change the STANDARD order; Tom's; an act may hold its own, `MixRecordSetup::order`, key `order=`, `rec.set` key `order`, page **Order**; a change dips the rec mix 20 ms, `MasterChain::setOrder`): curve EQ, `mseq` (mid-side EQ), two `cleancomp` (Comp 1 quick, Comp 2 slower, his mix bus),
`consoleeq`, `programeq`, `buscomp`, `la2a`, `sat`, `air`, `inflate`, `clipper`, `masterlimit` (looks ahead 1.5 ms, so the rec mix file is
1.5 ms late; never on a speaker). On to start: the EQs, the two compressors and the limiter only. Files hold the slots in
`MixRecordSetup::chain` order, which only grows at its end; a type held twice is matched in order (`conform`); an older act's `limiter`
moves into `masterlimit`. Its shape never changes, so the sound thread builds nothing. The meters over every Rec mix page (VU, live
`rec.vu`; Pk; LUFS, `src/Loudness.h`, live `rec.lufs`, `rec.set` key `lufs`) only read the sound, and **while a screen has the page open
(`rec.set` key `watch`, a 3 s lease) the recording mix is worked on unrecorded, heard nowhere but by Hear**. The new blocks are mixer blocks
(`mixerEffectTypes`): offered in no chain. Ids never rename, only add at the end.

**Tune vocal** (Tom, 28 Dec 2026; `docs/vocal-tune.md`; **not tried by Tom on the rig until he says so**): subtle pitch correction of a
recording's RAW vocal before a remix, never live. `src/tune/VocalTune.*` (plain C++: pitch, notes, Tom's three stages in series on the pitch
line, one PSOLA pass only where the line moves; **where nothing moves the output is the input, sample for sample**, checks), `src/tune/TuneSession.*`
(`VocalTuning`, `AudioEngine::vocalTune()`: worker thread, the solo player read lock-free on the sound thread, Keep / Put back). **The raw file is
never written**: Keep writes `<raw name> tuned.wav`, exactly as long, and `Soundcheck::sourcesIn` plays it only when `Tuned vocals.txt` says `use = tuned`
and the sizes match. That file's words are on Tom's disk: never rename, only add. Reach (60 c) leaves a far-off note as sung (Tom: notes "pulled into a weird
place"). Page `remote/tune.js` (`GR.tunePage`), orders `tune.*`. Checks: part `tune`. Bench: `tools/vocal_tune` (never commit a real take).

Since 28 Nov 2026 (second round, Tom's ask): **virtual soundcheck** (`src/Soundcheck.*`) plays a
recording's raw files back into the sockets they came from, first thing in
`AudioEngine::processBlock`, so effects, looper and mixer work on it as on Tom playing; **not
playing, it must change no sample** (a check). Only raw files can be played, which is why a
recording keeps a raw copy of every socket (`MixRecordSetup::checkCopy`, on by default) and its
`About this recording.txt` has `soundcheck: <file> = socket <n>` lines. `src/RecordingLibrary.*`
lists, keeps, deletes, clears and copies recordings to USB (each file read back and compared);
it never touches a kept recording or one in use, and refuses to copy while recording or
soundchecking (a USB drive at work can make the sound click). Screen: `src/RecordingsPanel.*`
(the Recordings tab) and the Record screen's Recordings pages (`check.*`, `recs.*` orders).
Checks: `src/RecordingsSelfTest.cpp`. The `soundcheck:` lines and the marker files `Keep.txt` and
`Copied to USB.txt` are on Tom's disk: never rename them.

**Loops in a soundcheck** (`src/LoopReplay.*`, 28 Nov 2026, Tom's ask): loops are never saved for
it. While recording, every looper press is noted to the sample in the recording's
`Looper presses.txt` (on Tom's disk: never rename it or reword its lines), with the songs loaded;
a soundcheck makes the same presses again at the same samples (`Looper::setTimedPresses`), so the
loops are built afresh through the effects and mixer as they are now. **A press handed to the
looper with its sample must do exactly what a foot at that sample does** (a check), and with no
soundcheck playing the looper's own path is untouched. The same file notes kicks from the pad
(made again on the audio thread, `KickPad::hitNow`), effect switch presses and expression pedal
moves (made again on the message thread, a hundred times a second, `EffectsRack::takePedalNow`),
and where the switches and pedal stood at the start; the soundcheck puts them there and puts
them back when it stops.

## The remote screen (the phone and tablet control app)

Built 27 Nov 2026; **`docs/remote.md` is the guide. Keep it true.** It is a web page (`remote/`,
plain JavaScript, no libraries, built into the app) served by a small server inside the app
(`src/RemoteServer.*`), which is **off by default and off must open no port**. `src/RemoteApi.*`
turns the rig into JSON and JSON back into actions with no network in it; `src/LooperLayout.*`
writes a song's own looper layout as `looper ...` lines in its song file (the words are saved on
Tom's disk: never rename them, only add) for the arrangement builder. All checked by
`src/RemoteSelfTest.cpp`. The page has a demo (`remote/demo.js`, a pretend rig) whose data
`remote/demo-data.js` is made by `tools/remote_demo.py` from a running app: never edit it by
hand, and capture it again when `RemoteApi::state` gains a part (the self-test says when); on a
machine without Tom's songs use `tools/remote_demo.py top-up` instead, which adds only what is
missing. The state must never hold a path from the computer's disk (the demo data is public).
Every new order goes in four places: `RemoteApi::command`, `remote/demo.js`, the table in
`docs/remote.md` and `src/RemoteSelfTest.cpp`.
The mixer's EQ is drawn as a curve with draggable points (`remote/eq-curve.js`, 28 Nov 2026): the
page works the curve out with the same sums as `MixEq`, and a check in `MixerBlockChecks.cpp`
("the curve the screen draws") holds the real EQ to them, so change both or neither. Its live
picture (`src/Spectrum.*`, `Mixer::lookAt`, order `mix.rta`) only ever copies the sound: **a rig
that is being looked at must send every return exactly what one that is not sends** (a check).
Since 29 Nov 2026 the laptop's Mixer tab has the same curve (`src/EqCurveView.*`, Tom's ask): it
only draws and reports, `MixerPanel` writes the settings as its sliders did. The sums are one
C++ file, `src/effects/mixer/EqCurveMath.h`, used by the tab and by that check; the page's
JavaScript copy must match it. One live picture at a time: the last screen to ask gets it. **Slow and fast together** (16 Dec 2026, Tom: make it look like the expensive EQ plug-ins; `docs/remote.md`, "The live picture, redrawn"): 241 points (`spectrumBandCount`, 24 an octave, a twelfth of an octave wide), `spectrumPictures` gives the slow picture (live `rta.db`, the filled shape) and the quick one (`rta.quick`, the line: from about 300 Hz the newest half of the window, from about 600 Hz the newest quarter); the page glides between them (`paintLoop` in `remote/eq-curve.js`); **Peak** is the page's own. A steady sound must read the same on both (a check); the sums stay on the message thread.
The demo's looper is a stand-in, never evidence about timing. Nothing in the remote screen may
run on the audio thread, and the looper engine was not changed for it.
**The gear faces** (2 Dec 2026, Tom's ask): every effect's page draws it like the gear it copies or borrows from
(`remote/gear.js`, `FACES`, finishes at the end of `remote/app.css`); same settings, same orders, no maker's names
in the code. A new effect gets a `FACES` entry (with its `m`, the small picture in the chain view, `GR.pedalPicture`).
Tom's screens show the real names from his own file, `Documents/GigRig/Gear names.txt` (`src/GearNames.h`, state `gearNames`; on Tom's disk:
never rename it or its layout; **never commit a maker's name, model number or logo**, `docs/remote.md` "Real names on the faces"). VU needles read live `fxm` (each chain effect's `meterValue`) or `mix.gr`.
**The console look** (3 Dec 2026, Tom's ask): every `GR.fader` (mixer strips, a channel's send faders) is drawn like a large-format analog
desk (dark cap with a coloured line on a blue-grey plate, dB marks from `GR.faderPos`, paper scribble strip, LED meters; block "the console look"
in `remote/app.css`), and the Mixer screen's labels use the 'Desk' typeface (`remote/desk-font.css`, made by `tools/make_desk_font.py`: never
edit it by hand). Looks only. Tom: it may look exactly like a classic desk, but no maker's name on it.
**The recording mix's own controls** (6 Dec 2026, Tom's ask; `docs/recording.md`): Balance is upright faders (`recFader` in `remote/screens.js`), Pan is faders lying on
their side (`GR.sideFader`), Level is one big hi-fi knob (`GR.masterKnob`) that the Adjust knob has as soon as its page opens; two quick taps (`GR.onDoubleTap`) or Reset put one back. Looks only: the same orders.
**The limiter's lamps** (10 Dec 2026, Tom's ask): an output's limiter face has a row of ten lamps for its gain reduction (`ladder` in `remote/gear.js`, live `mix.olim`, `Mixer::outputLimiterDb`, which on the main output also reads the break music's own copy of the limiter). It only reads a figure the limiter already keeps.
**Compact pedal faces** are drawn in two steps like the real box (deck of knobs, then the body with the big rubber pad; `.gf-deck`, `.gf-body`, `.gf-plate` in `remote/app.css`).
**The looper's other inputs** (Tom, 14 Dec 2026; `docs/remote.md`, "Any input by its channel name"): a track's **In** lists every mixer input
by its channel strip's name now ("Bianca vocal"), but a track keeps one by its rig socket (`rcSocketBit`, file word `socket N`: never rename), never by
the name; an act without it leaves the layout alone and the track records silence there (checks, parts `looper` and `remote`).
**The Switches screen** (Tom, 12 Dec 2026; `docs/remote.md`, "The Switches screen"): every switch's job, looper and effects, in one
place (`remote/switches.js`, its own button on the rail). It has no orders of its own: the looper half is Build's draft (`GR.loopKit`), the effects half
the switch rows (`GR.fxSwKit`); Build's and Effects' own Switches pages are gone. **A looper change is tried at once only while no loop is
recorded; Save writes the effect rows before the layout** (a layout save that was not tried loads the song again).
**The board look** (Tom, 26 Dec 2026; `docs/remote.md`, "The board look"): the Looper and Switches screens draw the board's switches as the board has them (small screen and footswitch; no SW number since 27 Dec 2026), each small screen the very tile the controller is sent (live `tiles`, `/api/tile`, `RemoteApi::liveTiles`); looks only, and the demo shows the pad's words in its place.
**The board's screen** (Tom's decision, 1 Dec 2026): the board's 8 inch screen shows this same page full screen
(`linux/board-screen.sh`, `?board`), and a landscape tablet is the same layout. New screens are built in the page first,
landscape first; the laptop tabs are for set-up and testing. Landscape at 900 points or wider puts the screens' buttons
down the left (`html.rail`); the layout is aimed at 1024 x 640 (1280 x 800 at zoom 1.25). Each screen has a fixed colour
(`tabs` in `remote/core.js`). The Adjust knob is `GR.adjustable` (arrow keys, wheel, and F13/F14/F15 for the controller
later); a new control that the knob should move registers there. Live `feet` lights the switches a foot is on. On the Switches screen feet only pick a switch (`feet.pick`, `SwitchPicking` in `src/Pedal.h`, Tom 1 Dec 2026):
nothing reaches the looper or effects, and the rig lets go by itself if the page stops asking.
**Hold an effect switch** (Tom, 6 Dec 2026; `docs/remote.md`, "Hold an effect switch to open its page"): the looper's two-second "held" news asks the board's screen
for that effect's page (`EffectsRack::openAsk`, live `fxo`). **It only asks the screen: a hold must change nothing that is heard** (a check), which is also
why a soundcheck need not note it; only the board's own screen follows it. Switches whose job is the hold (wah, whammy, throw, harmony, pedal toe) ask for nothing.

## Break music, the tuner and the expression pedal

Built 27 Nov 2026 in one batch. **`docs/break-music.md` and `docs/tuner.md` are the guides; the
expression pedal is in `docs/mixer.md`. Keep them true.**

- **Break music** (`src/BreakMusic.*`, tab `src/BreakMusicPanel.*`, checks
  `src/BreakMusicSelfTest.cpp`): a stereo channel that uses no interface input and plays Tom's own
  mixes from `Documents/GigRig/Break music` (never commit one), or on Linux a phone's sound from a
  pipe. Tom's two rules: **it fades down by itself when he starts playing, and it only ever comes
  back up by hand.** Nothing plays until Play is pressed. With the mixer on it joins the main
  output only, after the main mix is recorded, so it is in no loop, recording or monitor; with
  the mixer off it goes to a pair of returns. A background thread reads the file; the audio
  thread only empties a queue. `VenueKnob` (same files) is ENC 5: it rests on PA/venue, a hold
  hands it to the break music, and it hands itself back when playing fades the music.
  **Since 10 Dec 2026 (Tom's decision) the music goes through the venue's EQ, notches, limiter and line delay as set for the main
  output** (`Mixer::musicChain`, its own copy of those blocks, `musicRunModel`), **never the main's compressors or tape, and with no
  music fed the copy does no work** (checks in `BreakMusicSelfTest.cpp`); Bluetooth rides the same road.
- **Bluetooth on its own fader** (`src/BluetoothChannel.*`, 5 Dec 2026, Tom's ask; unproven on hardware; `docs/break-music.md`):
  a second player that only plays the phone's pipe, a plain fader (**it never fades by itself**: Tom's decision,
  5 Dec 2026), off at every start, level kept in `bluetooth.txt` (on Tom's disk: never rename). It rides the break music's road
  into the main output. **Off, it must add nothing**; one pipe has one reader (`BreakMusic::pipeReader`). Page: Mixer, the end of the Inputs (in the FX bank until 1 Jan 2027),
  strip **BT** (state and live `bt`, orders `bt.on`, `bt.level`); shown only where the phone's sound can be played (Linux).
- **The tuner** (`src/Tuner.*`, full-screen strobe `src/StrobeTuner.*`, header strip `src/TunerStrip.*`,
  checks `src/TunerSelfTest.cpp`): listens to one socket before any effect; the note is worked out on
  the message thread. Since 28 Nov 2026 (Tom's ask) the tuner fills the screen with a purple strobe,
  and with the mixer on **only the guitar channels go silent** (known by the channel, whatever an act calls it: its starting name or tonight's, `Tuner::goesSilent`; or ticked by
  hand; they leave the main mix and the mixer's reverbs while voices, the stomp, playing loops and
  tails carry on; the monitors keep them unless that is unticked, Tom's 19 Nov decision that the
  in-ears stay live); "the whole main mix" is still a choice. The strobe's picture and its cents both come from `Tuner::phaseAgainst` (the
  sound against the note's exact frequency): the checks hold it to a tenth of a cent, keep them.
  Since 30 Nov 2026 (Tom's first sitting with a guitar): every screen shows `Reading::whole` (whole, steadied cents),
  `Reading::inTune` (3 cents, settable) and moves its bands by `Reading::picture` (geared down, by cents); the figure shown
  is always the strobe's, never the rough pitch reading (a stiff plain string pulls that one sharp).
  **Mixer off, it must change no sample** (a check).
- **The expression pedal** (`src/ExpressionPedal.*`, checks `src/ExpressionSelfTest.cpp`): a MIDI
  controller found by Learn on the Pedal tab; every move goes to
  `EffectsRack::moveExpressionPedal`, the same door the on-screen Pedal sliders use. Since 18 Dec 2026 Learn, Swap and
  Forget are also on the page's Tools screen (`exp.*` orders; the finished rig has only that screen), and Learn takes a switch
  clicked on the pedal's own device as its **toe switch**, which presses the switch the song gives the toe switch job
  (`EffectsRack::toeSwitchSwitch`, CTL4) through `pedal.onEvent`, the road of a foot. Keys `toecc`, `toechannel`: never rename.
  Planned pedal: the Boss EV-1-WL over its USB lead (Bluetooth untried on Linux); no TRS jack on the board (Tom, 18 Dec 2026).
- All three have their part in the report, their memory file in the app's settings folder (keys
  are saved on Tom's disk: never rename, only add) and their controls on the remote screen's
  Tools screen (`break.*`, `knob`, `tuner.*` orders).

## Adding an effect

Tom wants to keep adding effects for years, mostly after his heavy-use
subscription ends, without ever risking a gig. The first batch (four drives, a fuzz, a
clean boost, the Bass9 copy) was built on 23 Nov 2026, the second (amp models from
Tom's Dream '65 captures, a noise gate) the same night, the third (1176-style compressor,
GE-7-style graphic EQ) and the fourth (delays, spring reverb, tremolo, vibrato, chorus, tap
tempo) on 24 Nov, a Whammy-style pitch pedal on 25 Nov, and the fifth (plate and room reverbs,
flanger, Uni-Vibe, channel EQ, acoustic body, response files, a first vocal harmony, the test
take) and a Cry Baby style wah on 25 Nov, the chord bass on 9 Dec, the noise snare on 17 Dec, the hall reverb and studio delay on 18 Dec; **`docs/effects.md` has
the exact steps, file names and rules. Keep it true.** In short:

1. One effect = one folder `src/effects/<id>/` (plain C++, no JUCE) following
   `src/effects/Effect.h`. It must not reach into other effects or the engine.
2. One line in `src/effects/Registry.cpp`, one line in `CMakeLists.txt`, a face in `remote/gear.js` and a
   footswitch screen picture at the end of `tools/make_gear_art.py` (a check fails without it).
3. The standard checks in `src/effects/EffectChecks.cpp` then run on it in CI
   automatically; add its own character checks if it has one worth guarding.
4. Effect and setting ids are saved in presets and songs: never rename them.
5. Sound tweaks happen with live sliders and presets in the app, not by
   rebuilding (design doc: "no rebuild for tweaks").
6. Neural Amp Modeler captures and, possibly, open-source LV2 plug-ins are the
   no-code way to add sounds. Prefer them when they fit. The Amp capture tab
   records an amp pedal for a NAM model (see `docs/effects.md`).

**The amp model's curve** (10 Dec 2026, Tom's go-ahead for headroom with no change of sound; `docs/effects.md`): `src/effects/amp/QuickTanh.h` is tanh as exact as
the C library's, four at a time, put into the NAM library's list by `QuickCurve` in `NamAmp.cpp`; it more than halved the amp's work. **Checks hold it to the true
curve and the amp's sound to 100 dB under; never use the library's own "fast tanh" (it changes the sound) without Tom's say-so.**

**An amp model's own cab and levels** (29 Dec 2026, Tom's high gain Marshall; `docs/effects.md`, "An amp model's own cab and levels"; **not heard by Tom
until he says so**): a line in `Amp models/Cabs.txt`, `<model> = <cab file or none> | <level dB> | <input dB>` (`NamAmp::cabFor`), gives a capture of an amp
head its cab, played inside the model at 48 kHz, and its own trims, so the amp switch carries them with the model (the Dream captures have their speaker built in).
**No line, or a line of 0 dB and no cab, is the model as before, sample for sample** (a check). File, layout and `none`: on Tom's disk, never rename.
**The amp's tone knobs** (30 Dec 2026, Tom; `docs/effects.md`, "The amp's tone knobs, kept per capture"; **not heard by Tom until he says so**): `bass`, `middle`,
`treble`, `presence` (5 = flat) are an EQ between the capture and its cab, turned on the amp face's own knobs. **All at 5 is the capture as before, sample for
sample** (a check). They are **kept per capture** in `Amp models/Amp tones.txt` (`<capture> = b m t p`; file and layout on Tom's disk, never rename):
`ParamInfo::kept` settings are never taken from a preset or song by a chain, and the chain's model mirrors the effect's own value (`Chain::mirrorKeptSettings`).
**The bass head's own tone controls** (1 Jan 2027, Tom: the EQ built into the SVT; `docs/effects.md`, the section of that name; **not heard by
Tom until he says so**): amp settings `hbass`, `hmid`, `hfreq` (five places), `htreble`, `ultrahi`, `ultralo` after `reverb`, the manual's
figures at its named frequencies, after the capture and before its cab, **kept per capture** as the line's fifth to tenth figures in
`Amp tones.txt` (written only once one is away from flat). **All at 5 with both buttons out is the amp as before, sample for sample** (a check).
Only the bass head's face (`amp.head`, `HEADTONE` in `remote/gear.js`) shows them; every other amp face leaves them off. Ids: never rename.
**The makers' logos** (30 Dec 2026; `docs/remote.md`, "The makers' logos"): SVGs in Tom's `Documents/GigRig/Gear logos/<maker>.svg`, only shapes and plain colours
taken (`gearnames::readLogos`), state `gearLogos`, drawn by `GR.gearLogo`; **never commit a logo**; the folder's name is on Tom's disk. The stack-in-a-box
pedal (`marshall`) is retired from the Add list (Tom, 30 Dec 2026: his high gain amp captures replace it); saved chains still load it.
Third-party captures and cab files stay out of the repository (project files `amp-models/`).

**The chord bass** (9 Dec 2026, rebuilt 10 Dec after it failed on Tom's guitar; `docs/effects.md`, "The chord bass"; **not played live by Tom since the rebuild until he says so**):
effect `chordbass` is `chordbass/LowestNote.*` (a note finder, one sharp filter per semitone, and a comb on the held note's harmonics) feeding the Bass9 copy's own
`BassMachine`, **which it must leave untouched** (no chord mode in `BassMachine`). One bass note under a strummed chord, the chord's lowest, an octave down.
Its checks play the made-up guitar of `bass9/PlayedGuitar.h` AND 24 seconds of Tom's own strumming (`chordbass/RealTake.h`, his electric a semitone down, the low
note 10 to 20 dB weaker than the notes over it): **the real take is the judge of any change.** A click gives no sound from it (`Effect::answersAClick`). `high` is a ceiling (picking above it never moves the bass) and `pure` turns down the comb's teeth the chord's
other notes share (the fifth in the bass; second round, 10 Dec). **Third round, 18 Dec** (not heard by Tom until he says so): `stay` (a switch, on:
a string picked alone above the bass note never takes the bass; only a strum, a fresh start or a stopped string lets a higher note in, `NoteFinder::newChord`; "struck" there is
judged against the filter's level a fifth of a second before, never the 30 ms test, which flaps); a new chord strummed over a low string that still rings takes the bass at once (Tom's answer the same night; the new low note must be newly sounding, `strumNew`, or an upper-strings strum of the same chord would take it) and `clean` (every harmonic of the comb, octaves too, held to a share of the
note's own first harmonic, the one thing only the low string makes: it cured the whistle of the chord's upper octaves; 0 = no limit). **Stay off and Clean 0 is the second round.** Sixth round (27 Dec 2026, Tom's new takes on the W1: fast strums, finger picking, Travis): quicker first notes (a 5 ms steadiness test for a first or lower note, the 30 ms one kept for any note taking over a held one), **Ring on** (the bass plays on, falling 8 dB in 0.5 s, when its string is stopped while the guitar plays) and the octave cure (a harmonic grows only as the first harmonic does); `docs/effects.md`, "Sixth round". The real limit left: a new low note under the last chord's ring is unreadable for about 100 ms. **Swell** (27 Dec, Tom: 40 ms, id `swell`): each new bass note dips and swells in, so a late note joins softly; **Swell 0 is the plucked start, sample for sample** (a check). **Even** (27 Dec, Tom: 100%, id `even`): each note pulled toward one level on the comb's output, +5 dB make-up after; **Even 0 is the bass as played, sample for sample** (a check).
His own arpeggio is a second piece of the take in the checks (`chordbass/RealArpeggio.h`). Ids `low`, `high`,
`floor`, `hold`, `pure`, `clean`, `stay`, `tilt`, `change`, `swell`, `even` after every `bass9` id: never rename, only add at the end. **Not built, on Tom's word: the expression pedal as the bass level with
the electric muted** (it belongs in `EffectsRack` beside `toeSwitch`).

**The noise snare** (17 Dec 2026, Tom's idea of 11 Dec; `docs/effects.md`, "The noise snare"; **not heard by Tom, and tuned on no real muted hit, until he says so**):
effect `noisesnare` adds a short, quiet burst of white noise under a muted-string hit on the acoustic and **never touches the guitar itself: a strum, a picked
note or a ringing chord must get nothing added, to the last sample** (checks, on the made-up guitar and on 26 s of Tom's own strumming). `noisesnare::MutedHits`
tells a muted hit from a strum by how the sound dies (the strings' part averaged over 13 ms, one swing of his low string: anything quicker fires on strums), so the
burst starts 20 to 30 ms after the slap, by design. Its muted hits are made up: **ask Tom for a test take of his real ones and judge every change on it.** Its line
in the report counts hits heard and hits taken as muted. Ids `thresh`, `sens`, `level`, `decay`, `tone`, `fast`, `gap`, `early`: never rename, only add at the end.
**Fast** (Tom, 26 Dec 2026; `noisesnare::FastHits`): a switch for bars played as a snare drum, a burst within a few ms of every hit, strums too,
then nothing for **Gap** ms; **Fast off must be the finder of before, sample for sample** (a check).
**Early** (Tom, 26 Dec 2026, picked by ear on his take; `noisesnare::EarlyStart`): a switch, **on to start**, for Fast off: the burst
starts at once, softer, MutedHits beside it takes a muted hit up to full and a strum is faded after 58 ms, so a strum keeps a faint,
short touch (Tom's choice; the "nothing on a strum, to the last sample" checks run with Early off). **Early off must be the build of
before, sample for sample.**

**The four compressors, made as the originals** (28 Dec 2026, Tom's ask; `docs/effects.md`, "The four compressors against their originals"; `docs/mixer.md`,
"The compressors, made as the originals"; **not heard by Tom until he says so**). `mixcomp` has a switch `auto` (on to start): on it is the 1970s VCA unit from
its specification (an RMS detector of 36.2 ms is its whole timing: 120 dB a second release, the manual's three attack times; hard knee; a trace of second
harmonic); **off is Manual, the compressor of every build before, to the last sample** (a check). **A `mixcomp` slot read from a file with no `auto` line is
Manual** (`conform` in `src/Mixer.cpp`), so no saved act, venue or monitor set-up changes its sound; a new strip says `auto=1`, `knee=0` (`freshCompressor`).
`ratio` runs to 21 (up to 20 the ratio as before, 21 infinity to 1); **with a key it adds no colour.** `buscomp` is the desk unit's circuit (the detector hears
the mix after the reduction; the ratio switch moves the threshold; attack and release are its resistors on one capacitor; Auto is its two capacitors in a row,
43 ms and 5 s, paired the other way round from the drawing on purpose; `automakeup`, ours, off to start, gives back the loud parts' average reduction and **off must be the unit without it, sample for sample**). **Choices of `ratio` and `release` are only added at the END** (1.5, 3, 5; 0.2, 0.4, 0.8,
1.6 s): the face puts them in the unit's order (`order`, `old` on a rotary in `remote/gear.js`). `comp`: **4 to 1 untouched**, the other buttons start later; `la2a`:
Limit is the 1966 manual's curve. A setting can word its own value (`ParamInfo::say`). Ids: never rename, only add at the end.

**The FET limiter, from the circuit** (30 Dec 2026, Tom: "as close as possible"; `docs/effects.md`, the section of that name; **not heard by Tom until
he says so**): `comp` has a switch `circuit` (on screen Circuit, on the strip), added after `listencut`: on, the compressor is the unit's own feedback loop
(`src/effects/comp/FetLimiterCircuit.h`: the 27k and the transistor, the two diodes and their bias, one 0.22 uF capacitor with the Attack and Release
resistors, solved together every sample), so ratio, bend, timing that follows the playing and the transistor's distortion are what the loop does, held by
checks to the manual's figures and a paper's measured distortion (`CompCircuitChecks.cpp`). **Off, how the effect starts and how every preset and song saved
before it reads, is the compressor of every build before, sample for sample** (a check against `asBefore` there, a kept copy of the old sums: never change
it). **A compressor newly added to a chain says Circuit on** (`SlotModel::fresh`, used by the page's Add and the laptop's Add button: a later effect with
such a switch goes there too) **at Tom's pick (31 Dec 2026): Input 4.4, Ratio 4, Attack 2.55, Release 5, Mix 82.7 and
Output -3.75, as loud switched on as off** (measured as the drives' bypass levels were; the effect's own starts are untouched, a check);
the mixer strips' `comp` slot was left off. `tools/comp_to_circuit.py` (list, `--go`, `--undo`) switches Circuit on in Tom's presets and
songs with Output moved to keep each as loud as it was (never the mixer's strips) and is **not run until Tom says so**. Each button's detector level and bias are fitted to the manual's curves, not
read from the drawing, and all buttons in is the least sure part: the header says which figures are published, measured or ours. No maker's name or model
number in its files. Ids: never rename, only add at the end.

**The source enhancer, from the manual** (28 Dec 2026, Tom: "how well was this emulated?"; `docs/effects.md`, "The source enhancer, from the manual";
**not heard by Tom until he says so**): `enhancer`'s Time Constant is the specification's detector time (RMS up and down alike 50 ms to 3 s; Peak up
20 ms, down 20 ms to 30 s), Threshold the panel's -18 to +12 dBu (stored in dBFS, 0 dBFS read as +24 dBu: our assumption), Depth worded 0 to -20, the green
**Active** lamp lit by the detector (`Effect::hasLamp`/`lampLit`, live `mix.lamp` and `fxl`). Its old listening filter is `listen` (SC Filter, ours, off).
The curve under Threshold is still ours (nothing published). Ids never rename, only add at the end.

**The de-esser, from the manual** (30 Dec 2026, Tom: bright vocals, slightly less essing; `docs/effects.md`, "The de-esser, from the manual"; `docs/mixer.md`,
"The de-esser"; **not heard by Tom until he says so**): effect `deesser` (`src/effects/deesser/`), the classic studio de-esser module: no threshold, the highs over
Frequency compared with the whole voice in dB, turned down up to Range, Normal or HF Only, release 925 dB a second from a 4.7 ms power detector; the law and the
-64 dBFS floor are ours. **Range 0 is a wire, sample for sample.** On every mixer channel as strip slot `stripDeEsser` (9), **off to start, always run last in the
strip whatever the order, and off it changes no sample** (checks, part `mixer`); live `mix.dess` lights the face's ten red lamps (`ladder` with `upright`, face kind
`module` in `remote/gear.js`). No maker's name or model number in its files. Ids `frequency`, `range`, `mode`: never rename.

**Dynamic EQ, the hall reverb and the studio delay** (18 Dec 2026, Tom's wanted-later list; **not heard by Tom until he says so**; `docs/mixer.md`,
"Dynamic EQ" and "The fuller reverb and delay"; `docs/effects.md`, "The hall reverb and the studio delay"): each bell of `mixeq` has `bNthr`, `bNrng`,
`bNatk`, `bNrel`, `bNrat` (Tom: per band, inside the one EQ). **Range 0 is the plain bell, sample for sample, and is where every band starts and every
older file reads** (a check); the curve's sums in the three files are untouched (the page's dashed line is the same sums at Gain + Range). Effects `hall`
and `studiodelay` are two of `mixerFxChoices` (since 28 Dec 2026 made from the effects list's own word for each, "The effect slots" above), picked on a mixer
effect's page (`mix.fx` key `type`). Ids: never rename, only add at the end. **Second round the same day** (Tom: "a visual line to show what
it's doing", "stereo everywhere except when output channels are in mono"): the curve's amber **moving line** is the same sums at Gain + how far
each dynamic bell has moved (`Mixer::eqDynamicDb`, message thread only; live `mix.dyn` lists only EQs with a dynamic band; the laptop's Mixer
tab has the Dyn sliders and the same lines). **Width** on `hall` and `studiodelay` (id `width`, 0 where it starts): chains stay mono; a stereo
effect keeps half the difference of its sides as a side signal (`Effect::side`, `Chain::setSide`) that `Mixer::process` adds only to outputs
that are not mono. **Width at 0 makes no side signal and not one sample more is worked on; the two sides together are the mono effect to the
last sample, so a mono output plays exactly what it plays at Width 0** (checks in the two effects' own files and part `mixer`).

**The classic digital reverb** (27 Dec 2026, Tom's idea; `docs/effects.md`, "The classic digital reverb"; **not heard by Tom until he says so**):
effect `classicverb` (`src/effects/classicverb/`), the late-70s studio unit's eight programs and its Chorus A (Tom, 28 Dec 2026: eight wandering voices, the four sliders their pair levels as on the unit, the face naming them Voice 1 to 4), split Bass/Mid decay with Cross(over), Treble, Depth (0 to 71),
Diff, Mode Enh, Decay Opt (the manual's Decay Optimization: shorter tail while playing, the whole tail in the gaps; on to start), Vintage (12-bit gain-ranged grit, 10 kHz top) and Freeze, built from public descriptions: **not the unit's code, and no maker's name or
model number in the repository**. One of `mixerFxChoices` (in the slots' Type drop-down as Classic digital). Programs only add at the end; ids never rename. The `room`
reverb's sound is untouched; only its face changed (the cream remote is the classic one's now). **The simple room and hall have left the mixer and every list (Tom, 28 Dec 2026:
"These older reverbs can be removed now"): a mixer slot saved with either, in an act or a song, opens with the classic reverb, settings carried over at the level it had
(`classicFromRoom`, `classicFromHall`, `src/Mixer.cpp`; a check); both still made, never delete them: saved guitar chains load them. A fresh rig's FX 3 is the classic reverb (Room A).**
Its real name comes only from Tom's `Gear names.txt` (`classicverb` line).

**The steel plate reverb** (28 Dec 2026, Tom: the plate rebuilt as closely as possible as the real one; `docs/effects.md`, "The steel plate reverb"; **not heard
by Tom until he says so**): effect `steelplate` (`src/effects/steelplate/`): the first 60 ms are the steel sheet itself, worked out by `tools/make_plate_onset.py`
into `PlateOnset.h` (**never edit it by hand**) and played by a short convolution, the tail a ring of 32 delay lines whose loss by pitch is measured from a real
plate (those recordings are never in the repository). Controls are the well-known plug-in copy's own: Plate Select A/B/C, a Reverberation Time for each, Input Filter,
Width, Balance, Mod, Equalizer, Pre Delay, Mix (0 to 100). **The first plate (`plate`) has left the mixer and every list (Tom, 28 Dec: "The old plate can be removed"):
a mixer slot saved with it, in an act or a song, opens with the steel plate, its settings carried over at the level it had (`steelPlateFromSimple`, `src/Mixer.cpp`; a check);
it is still made, never delete it: a saved guitar chain loads it sounding as it did. A fresh rig's FX 1 is the steel plate, and the in-ear channels' own reverb is the steel plate too (Tom, the same evening).** The VU needle reads
the reverb leaving the unit (live `mix.fxm`: a mixer slot's own meter). A mono output plays the same at any Width or Balance (checks). No maker's name or
model number in the repository. Ids: never rename, only add at the end. Its face is the panel from Tom's photo, with no strip under it.

**The delays from Tom's table** (28 Dec 2026; `docs/effects.md`, "The delays from Tom's table"; **none heard by Tom until he says so**): one well-known
unit of each type, each built from the original's manual with its own control names; studio gear for the mixer, a stomp box only in a guitar chain (Tom's
rule). No maker's name or model number in the repository. Built so far: **`dyndelay`**, the 1980s studio rack delay (`src/effects/dyndelay/`): one clean
line, three modulations (Delay, Pan, Dyn), each with SINE, RAND, ENV, TRIG, Speed and Depth; ducking is Dyn Mod on TRIG. **The dry sound always passes
untouched; the echo's pan is the side signal, so a mono output plays the echo as with Pan off** (checks). Ids never rename, only add at the end.
**`tapeecho`**, the 1970s three-head tape echo with its spring reverb (`src/effects/tapeecho/`): Repeat Rate is the tape's speed, the Mode
Selector's twelve places pick heads and reverb as the machine's table has them, Intensity past 6 or 7 sings by itself and is held in hand.
**The old `tapedelay` is untouched and still loads; a replaced plain delay's registry word becomes "Kept", never nothing** (`digitaldelay`,
`tapedelay` so far). An effect meant to sing by itself says so (`Effect::singsByItself`) and the "jumping a setting does not click" check then starts its jumps afresh.
**`delayproc`**, the early-1980s digital delay processor with the sweeping clock (`src/effects/delayproc/`): **every change of delay is a
change of the clock that reads the memory, never of where it is read** (so a sweep bends what is already in the memory); X2, Inf Rpt, VCO
Sweep (Manual, Depth, Waveform, Rate). `studiodelay` went to "Kept" with it.
**`drumecho`**, the 1960s valve echo on a spinning drum (`src/effects/drumecho/`): four evenly spaced heads, the twelve-place Switch,
Selector Echo / Rep / Swell, Length of Swell (sings by itself past 8, held in hand). The heads of places 5 to 12 and Swell's rule are
read from plug-in copies' manuals: mend `headPicked` / `headTargets` if a real unit shows otherwise.
**`tubedelay`**, the 1971 acoustic tube delay (`src/effects/tubedelay/`): two tubes, 16 ms on the left and 14 ms on the right, the tube's
colour (Color, Coils), Decay that can never run away. **Pan is the side signal: the two sides together are the same sound at any pan** (a check).
`analogdelay` went to "Kept" with it (a stomp box: chains only).
**`deluxedelay`**, the late-1970s analog delay pedal with chorus and vibrato (`src/effects/deluxedelay/`): **chains only, no mixer word on its registry line.**
**A reset may run on the sound thread** (`Chain::resetEach`): the standard checks time every effect's reset (under 30% of a block), so `onReset` never clears megabytes (`delayproc` keeps `silentBefore` instead).
`GIGRIG_EFFECT=<id>` with `GIGRIG_SELFTEST_ONLY=effects` runs one effect's checks alone.
**Retired** (Tom, 28 Dec 2026): `EffectType::retired` takes an effect off the page's Add list only (the old `digitaldelay` pedal and the old `tapedelay`); it still loads and is still added by an order that names it. **Never take an effect's line out.** A long rack unit is drawn as two units, one over the other (face class `f-2u`: `delayproc`, `dyndelay`).
**The spatial chorus** (28 Dec 2026, Tom's ask: a rack chorus for the mixer's slots; `docs/effects.md`, "The spatial chorus"; **not heard by Tom until he says so**):
effect `spatialchorus` (`src/effects/spatialchorus/`), the studio rack chorus of 1979 with four mode buttons and no knobs, built from the unit's service notes: two
delays swept opposite ways (the table of sweeps and the output mix's resistor sums are held by its checks), each inside its noise reducer. Under **Mod** in the slots'
Type list; **every "Mod" effect answers the mixer's text word `send`** (`Mixer.cpp` sets it by the word). **The pedal `chorus` left the mixer's list the same day** (Tom; word "Kept", still loaded and still told `send`). The face is the unit's own (keys, level lamps; `modeButtons`,
`levelColumn` in `remote/gear.js`), Mix and Width on the strip. **No maker's name or model number in the repository.** Ids `mode`, `mix`, `width`: never rename; modes
only add at the end (3+4 was left out). The footswitch pictures' store has room for new pictures (a tenth to spare is all the check asks; `docs/switch-screens.md`).
**Stereo from a chain** (Tom, 28 Dec 2026: "pedal in the chain, hidden stereo", for every stereo effect; `docs/effects.md` and `docs/mixer.md`, "Stereo from a chain"; **not heard by Tom until he says so**):
a chain is still one signal, but a stereo effect in it hands its side signal on (`EffectsRack::looperSides`, `Mixer::setChainSides`) and the mixer adds it only to what plays left and right
(a stereo main, the recording mix always, stereo monitors, in-ears). What an effect later in the chain, or a block of the channel strip, does with it is its `Effect::SideRule`
(`ends` unless it has a tail, then `passes`; `rides` for a filter or level; `follows` for a compressor or gate, which then listens to the first channel only: `listened()`).
**The chain's own sound, the looper, every loop and every mono output must be the samples they were, and with no stereo effect sounding nothing more is worked on** (checks: standard,
chain, and part `mixer` "stereo from a chain"). Report: a chain's `Stereo:` line (seconds it handed a stereo part on; never rename).
**The Console and Program EQs carry it on side twins** (Tom, 28 Dec 2026: "otherwise I'll just get confused"; `Effect::makeSideTwin` and `copyStateTo`: the sound goes through the effect alone, the very samples as ever, left and right through two more copies of it that work only while a side is carried and start from the effect's own state; a check in part `mixer`). An effect that bends the sound gently and should still carry a side does the same; it must copy ALL it remembers in `copyStateTo`.
**Loops in stereo** (step two, the same day; `Looper::setSides`): every lane has a hidden side lane (`maxLoopLanes + l`, `Lane::side`) written by the very code that writes the lane, played to `Mixer::laneSideBuses` only where `Track::wide` says it holds something. **The loop itself is the samples it was; handed the signal its loop is recorded from, a side lane plays back exactly as the lane** (checks, parts `looper` and `mixer`). New looper code that touches a lane's memory takes its side lane with it. The looper's memory doubled (3.3 GB at 96 kHz); a loop put back after a crash has no stereo part; the report's track line ends ", in stereo".

**The saturator** (28 Dec 2026, Tom: one effect with many kinds of saturation, not one copied box; `docs/effects.md`, "The saturator"; **not heard by Tom until he says so**):
effect `sat` (`src/effects/sat/`), up to three bands (`bands`, `xlo`, `xhi`), each with a Type (Tape, Tube, Trans, Solid, Diode, Master, Fold: **only add at the end**) and three
flavours, Drive, Tone, Low Cut + Thump, High Cut + Steep, Dyn, Mix, Out; Punish, Auto, Output for the unit. **It took `tape`'s place on every output** (`outTape` is its slot;
`conform` in `Mixer.cpp` moves an older file's tape settings into band 1; `tape` is still made, not offered). **One band of Tape at its starting knobs is the old tape block, sample
for sample; it adds no delay** (checks). The page draws a face per Type for the band picked on the band bar (`satLook`, `satFace`, `satBar` in `remote/gear.js`; flavour names
`GR.satFlavours`). **The inflator on the main bus** (Tom, 28 Dec 2026): `outInflate`, the output chain's eighth slot (added at its end; runs after SAT, before the limiter, `outputRunOrder`), off to start, the act's (`mainActBlocks`; an act saved before it switches it off), shown only on the main output's page; no colour EQ on the main (Tom). **On every channel too, in Warmth's place** (Tom, 28 Dec 2026; `stripWarmth` holds `sat`, off to start; an act's warmth
is not carried over; `warmth` is still made, offered nowhere; **the place's word in an act's `order=` line stays `warmth`**; a check, part `mixer`). On a wide, short
screen the page draws tighter so it fits the board's screen (end of `remote/app.css`). One effect's checks alone: `GIGRIG_SELFTEST_ONLY=effect:<id>`. Ids: never rename.

**The two studio equalisers and the three kinds of channel EQ** (28 Dec 2026, Tom: keep the curve EQ, add a transistor console EQ and a passive valve
EQ as swappable options; `docs/effects.md`, "The two studio equalisers"; `docs/mixer.md`, "Three kinds of channel EQ"; **not heard or seen by Tom until
he says so**): effects `consoleeq` and `programeq` are each the original's tone circuit written down part by part and solved every sample
(`src/effects/circuit/Circuit.h`; `Net::response` is the true analog answer and **the checks hold the sound to it**, so a changed component value shows
at once; a resonant pair is pre-warped with `warpCoil` and `warpCap`, never one factor). They add no delay. No maker's name or model number in the
repository. In the mixer a channel's EQ place holds one of three (`MixChannelSetup::eqKind`, act key `eq=` with words `curve`, `console`, `program`,
written only when not curve: never rename): the two extra equalisers live in strip slots 8 and 9 (`stripEqConsole`, `stripEqProgram`, after the seven;
`numStripBlocks` and every order stay 7) and `Mixer::pushChannel` puts the chosen one at the EQ's place with the place's own on switch. **A channel on
the curve EQ must send every return the same samples whatever the other two hold; a swap makes no click; an older build still finds the curve EQ's
settings** (checks, part `mixer`). Page: Curve / Console / Program beside the EQ page's title (`eqKindItem` in `remote/screens.js`, `mix.ch` key `eq`; the
state's `strip` stays seven blocks). Ids: never rename, only add at the end.

**Split and Join** (27 Dec 2026, Tom's DI and amp blend for the bass; `docs/effects.md`, "Split and Join"): blocks `split`,
`splitamp`, `join` (`src/effects/split/`) mark a DI side and an amp side inside one chain; `Chain::runBuilt` does the splitting
(`Effect::lane`, `Effect::joinWith`), Join lines both sides' delays up and blends (`blend`, `align`). **No Split in a chain changes
no sample; Blend 100 is the amp side alone, sample for sample** (checks, `SplitChecks.cpp`). Ids: never rename.

**The split drawn and the captures' own faces** (27 Dec 2026, Tom's ask; `docs/remote.md`, "Each amp capture drawn as its own gear"):
the pedalboard draws Split ... Join as a DI lane over an AMP lane with Join's blend (`splitPanel` in `remote/screens.js`, looks only),
and the amp's face follows the capture it plays (`faceOf` in `remote/gear.js`: combo, head, di, fliptop, topboost), chosen by a line
`amp: <words in the capture's name> = Name | sub | maker | look` in Tom's `Gear names.txt` (`GearNames.h`, field `look`). **No maker's
or model's name in the repository, not even in a match**: the words to match live in Tom's file only.

**The photocell vibe, from the circuit** (29 Dec 2026, Tom: the first vibe was made without real research; `docs/effects.md`, "The photocell vibe,
from the circuit"; **not heard by Tom until he says so**): effect `lampvibe` (`src/effects/lampvibe/`), the 1969 unit from a conference paper's
measurements of an original and the well-known technology article: four stages that are not all-pass (measured gains, the blocking capacitor), a
tungsten filament that heats fast and cools slowly, four cells each with its own measured resistances, quick to fall and slow to recover
(`lampvibe::Works`, plain sums the checks work by themselves). Controls are the unit's own: `volume`, `intensity`, `mode`, `speed`. **Tom picked it (30 Dec 2026): `univibe` is retired, still loads; the same move script carries Level over as Volume, matched for loudness.** The constants at the top of `LampVibe.h` say which are measured and which are ours;
the checks hold the model to the measured ones. No maker's name or model number in its files. Ids: never rename.

**The wah, from the circuit** (30 Dec 2026, Tom: as close to the real pedal as can be, the sweep still adjustable; `docs/effects.md`, "The wah,
from the circuit"; **not heard by Tom until he says so**): effect `circuitwah` (`src/effects/circuitwah/`), the classic inductor wah: every
resistor, capacitor, the coil and both transistors (Ebers-Moll junctions) solved together every sample (`circuitwah::Solver` in `WahCircuit.h`,
Newton's method on the four junction voltages, the pot folded in as the wiper moves). **A model is offered only when its part values are backed
by published sources that agree** (Tom's rule): `model` is Classic (three sources and the maker's manual figures) and Sixties (builders' pages
from original boards); choices only add at the end. `pedal` is the first wah's id, so the expression pedal, the toe switch and the wah switch job
drive whichever wah a chain has (`EffectsRack::expressionSlot`, `sweepWah`). `q` and `range` are the circuit's own Q resistor and sweep capacitor
and start at the pedal's parts; `heelstop`, `toestop`, `gear` (Tom moved his real one's rack along the pot), `taper` are the foot's road to the
pot; `glide`, `level`. **A quiet sound follows the circuit's true analog answer within 0.3 dB at 96 and 48 kHz, and the Classic's sweep and gains
sit inside the manual's figures** (checks: change a part, the checks' sums move with it). The coil's loss (40 ohms) and the pot's law are ours and
say so at the top of `WahCircuit.h`. **Tom picked Sixties (30 Dec 2026): it is where `model` starts, and Level 0 is as loud as the pedal switched off (`CircuitWah::evenDb`, matched per model on his take by how loud it sounds (Zwicker loudness; a plain level match sounded quiet to Tom); the checks that hold the circuit's volts set Level to minus it; a check on his take). `wah` is retired (off the Add list, still loads; the switch job "wah" drives either).** No maker's name or model number in its
files: real names come only from Tom's `Gear names.txt`. Ids: never rename.

**The gold overdrive, from the circuit** (29 Dec 2026, Tom: the first copy never sounded right to him; `docs/effects.md`, "The gold overdrive,
from the circuit"; **not heard by Tom until he says so**): effect `horseman` (`src/effects/horseman/`), the early-1990s transparent overdrive from
the published schematic's part values: the gain stage, the two germanium diodes and both feed-forward roads as circuits (`circuit::Net`, the diode
node by Newton's method), the summing amplifier on its uneven 27 V rails, the treble control and the Output pot. Controls are the pedal's own:
`gain`, `treble`, `output` (0 to 10). **A quiet sound follows the circuit's true analog answer within 0.3 dB at 96 and 48 kHz** (a check: change
a part, change the check's sums with it). **Tom picked it over the old `klon` (30 Dec 2026: "better in every circumstance"): `klon` is retired (off the Add list, still loads); `tools/pedals_to_circuit.py` moves his presets and songs (list, `--go`, `--undo`; Output matched for loudness on his take, Treble at noon).** No maker's name or model number in
its files. Ids: never rename.

**The round fuzz, from the circuit** (30 Dec 2026, Tom: everything as close to the originals as it can be; `docs/effects.md`, "The round fuzz,
from the circuit"; heard by Tom on clips of his take, not yet played on the rig): effect `facefuzz` (`src/effects/facefuzz/`), the round two-transistor fuzz of 1966: all
eleven parts of the published schematic, both germanium transistors as Ebers-Moll junctions (junction figures measured in a conference paper; the
saturation current and gains ours, as a builder picks a pair), the feedback and every capacitor solved together every sample (Newton's method on
the four junction voltages; its own small solver, because the transistors sit inside the loop), **and the guitar as part of the circuit: a pickup's
resistance (6k) and no coil** (our assumption; the first build had a 2.5 H coil too, and Tom picked the brighter sound without it by ear, 30 Dec 2026:
it suits his humbuckers and single coils; never put a coil back without his say-so). Controls are the pedal's own: `fuzz`, `volume` (0 to 10).
**The Fuzz knob's law is ours** (Tom the same day: 5 was still clean, 10 far too much): `FaceFuzz::fuzzTaper` spreads the plain pot so each number adds
the same 3 dB of gain; **0 and 10 are the pot's own ends, exactly** (checks). **A quiet sound follows the
circuit's true analog answer within 0.3 dB at 96 and 48 kHz, and the circuit rests where the published analysis says a good one does** (checks:
change a part, the checks' sums move with it). **Tom picked it (30 Dec 2026): `fuzz` is retired, still loads.** The rig cannot see the guitar's volume knob, so
a rolled-back guitar is answered as soft picking (a "guitar volume" knob under the face: Tom said no, he uses the guitar's own). No maker's name or model number in its
files. Ids: never rename.

**The amp's Vibrato and the tremolo pedal, from their circuits** (30 Dec 2026, Tom: the tremolo on the amp's face, called Vibrato as the amp calls
it, and a pedal for the acoustic chain; `docs/effects.md`, "The amp's Vibrato, from the circuit" and the two sections after it; **not heard by Tom
until he says so**): the amp effect has `vibrato` (a switch, off), `speed` and `intensity` (1 to 10, as the panel) after `presence`
(`src/effects/amp/AmpVibrato.h`: the mid-1960s combo's oscillator ladder, neon lamp and light cell from the factory drawing's parts; the valve's figures
and the cell's speed are ours and say so at its top). **Off, or Intensity at 1, is the amp as before, sample for sample** (a check). Applied after the
whole capture (our assumption); saved with presets and songs, **not** kept per capture. Only the combo's face shows it (`VIB` in `remote/gear.js`: a
new amp face must leave the three ids out). Switch job **Vibrato**: pedal action 96 (`EffectsRack::actionAmpVibrato`), song word `amp vibrato`: never
rename or renumber. Effect `wavetrem` (`src/effects/wavetrem/`) is the three-knob tremolo pedal from its factory schematic: `rate`, `wave`, `depth`
(0 to 10), `level` (ours, on the strip); the pedal's low cut and its small drop in level are kept. **`tremolo` is retired** (off the Add list, still
loads, sound untouched). `tools/tremolo_to_vibrato.py` (list, `--go`, `--undo`) moves Tom's files and is **not run until Tom picks**. No maker's name
or model number in their files. Ids: never rename, only add at the end.

**The amp's Reverb, from the circuit** (30 Dec 2026, Tom: the spring reverb on the amp's face, the sound "bang on"; `docs/effects.md`, "The amp's
Reverb, from the circuit"; **not heard by Tom until he says so**): the amp effect has `reverb` (1 to 10 as the panel, 1 = off, where it starts) after
`intensity` (`src/effects/amp/AmpReverb.h`: the mid-1960s combo's send, driver, tank coil, return and Reverb pot from the factory drawing's parts; the
long two-spring tank's data-sheet times, 33 and 41 ms, and decay; each spring the published all-pass-chain model, worked at about an eighth of the rate).
**At 1 the amp is the amp as before, sample for sample, and the springs do no work** (a check). Added to the capture's output, before the Vibrato, so
the tail pulses. The tank's output level (`tankFullVolts`), its decay inside the published range and the springs' 4.3 kHz top are ours and say so at
the file's top; **the checks hold the send and return to the circuit's true answer and the tank to the data sheet: change a part, the checks' sums
move with it.** Above 1 the amp is an effect with a tail (`hasTail`), and **`Effect::restartTail`** (new: an effect with a tail AND something that must
not restart clears only its tail there; `Chain::resetEach` calls it) clears only the springs, never the amp model. Saved with presets and songs, not
kept per capture. Only the combo's face shows it (`VIB` in `remote/gear.js`: a new amp face must leave it out too); **no knob on an amp that never had
this reverb**. No switch job. `tools/spring_to_amp_reverb.py` (list, `--go`, `--undo`) moves a `spring` after a combo capture into it (effects between too: Tom, 31 Dec 2026, "get rid of the spring reverb out of the chain") and is
**not run until Tom picks**; `spring` itself is untouched and still offered. No maker's name or model number in its files. Id: never rename.
**The blue overdrive, from the circuit** (30 Dec 2026, Tom: the first copy's clipping was good but its tone muddy, and a drive should sound good the moment it is
swapped in; `docs/effects.md`, "The blue overdrive, from the circuit"; **not heard by Tom until he says so**): effect `bluescircuit` (`src/effects/bluescircuit/`),
the blue overdrive pedal of 1995 from the factory drawing's part values (three builders' lists agree; where they did not, the drawing was the judge): each of its two
gain stages is the drawing's three transistors (two JFETs and a PNP) with every resistor and capacitor round them and everything that hangs on its output (the tone
network and four diodes, then the treble network, Tone and Level), solved together every sample by Newton's method (`Works.h`: plain sums the checks work a second
way); the way in and the output amplifier with its 125 Hz lift are `circuit::Net`s. Controls are the pedal's own in the panel's order: `level`, `tone`, `gain` (0 to
10; Level starts at 2, as loud as the guitar at the rig's real level). **A quiet sound follows the circuit's true analog answer within 0.3 dB at 96 and 48 kHz, each
stage's gain and low corner sit on the published figures, and a loud chord comes out as a far finer solving gives it** (checks: change a part, the checks' sums move
with it). The transistors' own figures and the audio pots' curve between its ends and the makers' 15% at half way are ours and say so at the top of `Works.h`. **The
old `bd` is untouched and both are offered until Tom picks; `tools/bd_to_circuit.py` (list, `--go`, `--undo`; Level matched for loudness) is NOT run on his files
until he does.** No maker's name or model number in its files. Ids: never rename.

**The green overdrive's tone stage, from the circuit** (30 Dec 2026; `docs/effects.md`, the section of that name; **not heard by Tom until he says
so**): `ts` has a switch `circuit` (on screen Circuit, on the strip), added after `low`: on, the tone stage is the pedal's own (1k and 0.22 uF, the
20k Tone pot between the amplifier's inputs with 220 ohms and 0.22 uF on its wiper, 1 uF into the Level pot; one `circuit::Net` at the inner rate,
held to its true analog answer by a check). **Off, how it starts and how every preset and song saved before it reads, is the tone stage of every
build before, sample for sample** (a check against `asBefore` in `TubeScreamerChecks.cpp`, a kept copy of the old code: never change it). The
circuit is darker at the same knob (Tone 9 is about where 6.6 was). **Tom picked the circuit (30 Dec 2026; Tone 9 too bright, he sets it by ear):
the starter presets have `circuit=1` with their knobs kept; the switch still STARTS off in code so older files read as before.**
**Moving Tom's files** to all of these: `tools/pedals_to_circuit.py` (also `fuzz` to `facefuzz`, Fuzz kept and Volume matched for loudness, Tone and
Bias dropped; `wah` to `circuitwah` Sixties at its own settings; `ts` gets `circuit=1`; a song's `chain N / wah` at a line's end is the switch job and
stays). Run on the W1 only with Tom's yes.

**The vibrato, from the pedal's own figures** (30 Dec 2026, Tom: "make sure the vibrato sounds great"; `docs/effects.md`, the section of that
name; **not heard by Tom until he says so**): `vibrato` has a switch `circuit` (on screen Circuit, on the strip), added after `rise`: on, it is
the compact vibrato pedal of 1982 from its specification and its chip's data sheet: a 1024-stage delay chip whose CLOCK the sine LFO moves (a
sample comes out 512 turns of the clock after it went in; 4 ms at rest), the 40 Hz to 17 kHz band, Rise Time as a capacitor's curve. **Not the
circuit part by part** (the schematic could not be read; `vibrato/VibratoCircuit.h` says which figures are published and which are ours: mend
them when someone can read it). **Off, how it starts and how every preset and song saved before it reads, is the vibrato of every build
before, sample for sample** (a check against a kept copy in `VibratoChecks.cpp`: never change it); a vibrato newly added says Circuit on, Speed 3 Hz, Depth 10, just audible
(`SlotModel::fresh`; Tom's pick, 31 Dec 2026). `speed` now runs 0.5 to 15 Hz (the pedal's 2 to 15; Tom's saved ones are under 1 Hz), a saved value the same Hz; the
same Depth is a third shallower with Circuit on. The pedal's Unlatch mode needs a new "on while held" switch job in `EffectsRack`: not built.
Ids: never rename.

**Swapping drives: bypass loudness, Match and the drive's own EQ** (31 Dec 2026, Tom: "swap drives and have it sound good straight away", "level match
at bypass loudness", "Match button would be handy too"; `docs/effects.md`, the section of that name; **not heard by Tom until he says so**): one table,
`driveLevels()` in `src/effects/LevelMatch.cpp`, names every drive, boost and fuzz, its level setting, its **bypass level** (as loud switched on as off:
Zwicker loudness on Tom's dry take at the rig's level, as `CircuitWah::evenDb` was) and a 0 to 10 knob's law in dB. `SlotModel::fresh` sets a newly added
drive to it (and says `circuit=1` on `ts`); **the effects' own starts in code are untouched, so every saved preset and song reads as before** (a check).
**Match** (on the strip under every drive; order `fx.match`, live `fxMatch`, report `Match:`, never rename): `fx::LevelProbe` inside `Chain` hears the watched
effect's input and output (loudness by bands, silence left out), `fx::LevelMatcher` on the message thread (`EffectsRack::tick`) moves only that level.
**Nothing watched, no sample changes and nothing more is worked on; no playing, nothing is changed** (checks, `LevelMatchChecks.cpp`, `GIGRIG_EFFECT=match`).
**A new drive gets its line in `driveLevels()`, bypass level measured the same way: a check fails if a "Drive" effect is missing from it.** A drive preset
may hold a graphic EQ after its drive (`SongBook::isDrivePreset`; flat, `eq` is a wire, a check); `tools/drive_eq_into_presets.py` (list, `--go`, `--undo`)
adds a flat one to Tom's drive presets and is **not run until Tom says so**. The blue overdrive's name on its face follows the photo (`BLUE_NAME` in `remote/gear.js`).

**Checks every effect must pass (in the self-test, so CI enforces them)**

- No crash and no NaN or infinity on silence, full-scale noise, a sine sweep,
  and a sudden jump of every parameter between its extremes.
- No silence where there should be sound, and no sound out of silence (unless
  the effect is meant to make sound, such as a tail).
- No clicks when it is switched on and off or when parameters move.
- Every setting worked end to end and put back, with no reset, leaves it sounding as one never touched (28 Dec 2026:
  the classic reverb went silent for good at its second program change, and the checks that reset between settings never saw it).
- Within its CPU budget: time `process` at 96 kHz and 64 samples and fail above
  the budget (start with 5% of one block per effect and adjust when the whole
  chain is known).
- Reports its latency truthfully (an impulse through it lands where it says).
- An effect that follows pitch or splits the sound into bands is also checked on a played
  instrument, not only on test tones: the first Bass9 copy passed every tone check and ticked
  on Tom's guitar (`docs/effects.md`, "The bass, reworked").

**Getting it to Tom**

1. Open a PR. CI must be green.
2. Tom tries it on the laptop (Windows build) or on the rig with
   `linux/install.sh --version <new build>` between gigs, A/B against the pedal
   it copies where there is one.
3. If anything is wrong at any point: `linux/rollback.sh`.
4. Keep the design doc's effects list and the funny pedal names (in project
   memory) in step.

## The BASS switch, the looper's safety check and the next song (18 Dec 2026)

Tom's answers of 18 Dec 2026, one batch; **not tried by Tom until he says so.** Checks: `src/BassSwitchSelfTest.cpp` (part `bass`)
and the end of `src/LooperSelfTest.cpp`.

- **The BASS switch** (`docs/effects.md`, "The BASS switch"): SW 7 (pedal switch 9, CTL3) in every song mutes the guitar chains and
  brings the bass chain in; the expression pedal then brings ONE guitar back (heel nothing, toe full). The roles are plain logic
  in `src/BassSwitch.h`; `EffectsRack` gives each chain a gliding level (`bassTarget`/`bassNow`) instead of switching chains.
  **The bass chain switched on by hand is heard, BASS pressed or not, and changes nothing for the guitars** (Tom, 19 Dec 2026, for fault finding; `bass::levelFor`'s `bassOnByHand`; checks); it stays off in Tom's rig.
  The guitar's level starts where the pedal sits when BASS is pressed. **The pedal's guitar keeps its own volume pedals under
  BASS and a guitar held silent is fed silence** (W1, build 567: with the volume pedals held at full and the level cut after the
  chain, the amp model played out unheard guitar at the let-go); a switched-off chain runs 0.25 s on silence before it stops, and
  coming back only its delays and reverbs restart (`Chain::resetEach`), never an amp model. The bass chain on socket 9 (the
  Scarlett's Loopback) is heard: the Loopback is silenced before the chains; `AudioEngine::bassChannelWarning` says when no mixer
  channel is on where the bass plays. **A chain switched off is SILENT to its return, the looper
  and the mixer** (Tom, 18 Dec 2026; glides 10 ms; was dry before that; `docs/effects.md`). **Not pressed, it must change no sample**
  (a check). A song's own CTL3 rows rest while it is on. Keys `bass.switch`, `bass.chain`, `bass.blend` in `effects-rack.txt`
  and pedal action 94 (`actionBass`, the soundcheck's note): never rename or renumber.
- **The looper's safety check** (`docs/remote.md`, "The looper's safety check"): `layout::dangers` finds Bank 2 with no way back,
  combos round a circle and a loop nothing can stop; `layout.try`/`save`/`saveAs` and `fx.switches` refuse only a change that
  ADDS one, with words starting `Not allowed:`, which every screen shows as a pop-up (`GR.blocked`). **It is told which switches
  the effects hold bank by bank** (`layout::Taken`, 28 Dec 2026): with one list for both banks an effect job in Bank 2 only on
  the bank switch got through.
- **The next song while loops play** (`docs/songs.md`): `SongBook::choose` waits while loops play, `Looper::endAtLongestLoop`
  stops every loop on the same sample at the end of the longest, `SongBook::tickWaiting` then loads. Every way Tom picks a
  song goes through `choose`; a crash come-back, a soundcheck and the start still use `load`.

## The kick pad test

Built 26 Nov 2026 as a **test** of an undecided idea (design doc, Effects, "Built-in kick pad"):
the SPD::ONE Kick over USB plays a kick made inside the app, by how hard it was hit.
**`docs/kick-pad.md` is the guide. Keep it true.** Logic in `src/KickPad.*` (no screen, checked by
`src/KickPadSelfTest.cpp`), screen in `src/KickPadPanel.*`. Kick recordings are Tom's own files in
`Documents/GigRig/Kick sounds`: never commit one. Since 27 Nov 2026 the same tab can also listen
to an input socket for a bare piezo pad (the cheap bench test of the pad that could replace the
SPD::ONE): `KickPad::listen` on the audio thread, off unless a socket is chosen.
**The Stomp page** (Tom, 21 Dec 2026; `docs/kick-pad.md`, "The Stomp page"; **not heard by Tom until he says so**): the Effects
screen's **Stomp** button, a drum-module face (`remote/stomp.js`, orders `stomp.*`): sounds Classic / Tight / Deep (`voicings` in
`src/KickPad.cpp`, Classic = the old constants, only add at the end) or a recording, a kick EQ and Punch (`src/StompShaper.h`, inside
the kick so the mixer off and a direct out hear it; **Classic with all flat is the old kick sample for sample**, a check), Stomp presets
(`Documents/GigRig/Stomp presets`) and a song's `stomp =` line (else Default sounds', else unchanged). Files, presets and the song's
choice: `src/StompSound.*` (the Kick pad tab goes through it too). Its words and `kick-pad.txt`'s new keys are on Tom's disk: never rename.
Since 28 Nov 2026 the piezo can also be read by the board's controller, which is how the finished
board has it ("the board's pad"): the controller sends a hit like the SPD::ONE's, so it takes the
SPD::ONE's road (mixer, loops, soundcheck notes) with nothing to learn. What the two programs say
to each other, **and the controller's own pad logic**, is one file built into both:
`firmware/shared/PadMessages.h`. The self-test runs it against a pretend pin, which is the only
test the controller's pad code gets until Tom's parts arrive, so pad logic goes there and not in
the controller's `main.cpp`. A Teensy with an older program is on Tom's bench: only add
controller numbers. The app's one MIDI output is to the controller (`KickPadPanel::midiOpened`).

## The controller's bench test program

Built 28 Nov 2026 for Tom's first parts order (a Teensy 4.1, three of the twenty 1.54 inch
screens, piezo discs). `firmware/bench-test/` is a PlatformIO project, separate from the app;
CI's "Controller test program" job builds it into `GigRig-Controller-Test.hex` on the Releases
page and can never hold up an app release. **`docs/bench-test.md` is the guide. Keep it true**,
and keep its pin tables in step with Tom's own step-by-step page (the "Gig Rig bench tests"
artifact in the project). CI proves it compiles (and the app's self-test checks its pad logic, `firmware/shared/`) and nothing more: it has not run on hardware
until Tom says so. It is a test program, not the final board's controller program.

**The plywood test board** (Tom's decision, 2 Dec 2026): the same program built with `GIGRIG_BOARD`
(`[env:board]`, CI's `GigRig-Controller-Board.hex`) drives all 18 screens through the 74HC595 chips and
reads 18 footswitches (12 on an MCP23017, six straight to the Teensy since 21 Dec 2026) and 6 knobs. **The count is 18 and 18: every footswitch has a screen, PAGE too** (checked 7 Dec 2026). The messages and the switch and knob logic are one shared
file, `firmware/shared/BoardControls.h` (only add numbers), checked by `src/BoardSelfTest.cpp` (part `board`).
Every pin of the controller is in `firmware/shared/BoardPins.h` (3 Dec 2026): sixteen footswitches on the MCP23017 leave the kick pad
pin 22 (14 until 17 Dec 2026: beside the screens' clock it counted every redraw as a hit), the sense wire pin 38 (the screens' 3.3 V through two 10 k resistors, read only while the board check asks), the two screen dimmers pins 36 and 28 and the power sense wire pin 20 (5 Dec 2026, optional wires), the battery wire pin 23 (25 Dec 2026, measured, beside the pad on purpose: slow and steady), six footswitches (13 to 18, never the MCP23017's GPA7 or GPB7), three pins with no socket contact (7, 17, 27) and one pin spare (21 Dec 2026, the three-board plate: every plug sits straight in its pins' strips, so knobs, switch-chip bits and the screens' chip outputs follow the boards, `switchChipBits`, `screenChipBits`); a clash stops the build; the table is `docs/bench-test.md`, "The controller's pin map" (keep the file,
that table and Tom's test board page in step; once Tom has soldered, a pin moves only with his say-so).
The app takes them in `src/BoardInput.*` (every board switch is a pedal switch, `src/Pedal.h`
`pedalSwitchForBoardSwitch`: eleven on the RC-600's numbers, SW 8 tuner, SW 9 tap and FX B to E the board's own, 11 to 16) and `src/BoardKnobs.*` (ENC 5 the venue knob, ENC 6 the board screen's Adjust knob
through the live data's `adj`, ENC 1 + ENC 6 the carry lock; every knob asks `RigLock`). **What each knob does** (6 Dec 2026, Tom's picks; `src/BoardKnobs.*`): ENC 1 to 3 are the main and monitor levels (push mutes), ENC 2 held
Mute inputs, ENC 3 held record, ENC 4 the song knob (browse, load, hold = sounds afresh), ENC 1 and ENC 6 no hold of their own (the lock). The table
in `docs/bench-test.md` ("What the knobs do") **is what is engraved under the knobs** (`docs/labels.md`, "On the lid"): change a knob's job and both change. Guide: `docs/bench-test.md`,
"The plywood test board"; Tom's build page is the "Plywood test board" artifact (sources in the project files, `test-board/`).
**The board build's screens on pretend parts** (22 Dec 2026): `firmware/sim/run.sh` (CI's controller job) runs `Screens.cpp` and `Board.cpp`
against three pretend 74HC595s, 18 pretend ST7789s and an MCP23017. **A screen is let go only through `letGo()`** (a NOP first: the chips'
24 bits reach the screen still chosen), and the screens wake again when the sense wire sees their supply come on. Plug numbers (P1 to P22)
are in `BoardPins.h` beside the pins, checked against the build steps' drawings; the board check and the controller name them.

**The board check** (4 Dec 2026, Tom's parts on the way; **not run on hardware until Tom says so**): the Rig screen's **Board check**
(`remote/boardcheck.js`, live `bring`, orders `bring.*`) walks Tom through the test board part by part as he wires it: Controller, Power,
Screens, Switches, Knobs, Kick pad. All the thinking is `src/BoardCheck.*` (no screen; checks `src/BoardCheckSelfTest.cpp`, part `bringup`);
**the rig decides every state and word, the page only draws.** The controller answers one question (`BoardControls.h`, CC 80 asks, CC 81 to 92
answer; only add). While the page asks (once a second, a three-second lease) `BoardInput` holds the board's switches and knobs and
`SwitchScreens` is lent the check's tiles; **off, it opens, sends and holds nothing** (checks). Each line names the step of Tom's test board
page that built it (`BoardCheck::guideUrl` and its anchors: keep in step with that page). `board-check.txt`'s ids are on Tom's disk: never
rename, only add. Guide: `docs/bench-test.md`, "The board check".

## The footswitch screens

Built 28 Nov 2026 (Tom's ideas of that day, all **undecided until his bench and sun test**).
**`docs/switch-screens.md` is the guide. Keep it true.** One "tile" per switch (background colour =
state, words, lane pictures, a pedal drawing). `firmware/shared/SwitchTile.*` holds the tile, its
drawing, the sample pages and the MIDI system exclusive messages: plain C++14 with no Arduino and
no JUCE, compiled into **both** the app and the controller's program, so the app's Switch screens
tab shows dot for dot what the Teensy draws and the app's self-test is the drawing's proof.
`firmware/shared/TileArt.h` (letters and lane pictures) is made by `tools/make_tile_art.py`: never
edit it by hand. The app (`src/SwitchScreens.*`, tab `src/SwitchScreensPanel.*`, checks
`src/SwitchScreensSelfTest.cpp`) builds the tiles from the rig's state on the message thread and
sends them; the controller (`firmware/bench-test/src/Screens.cpp`) only draws, and shows sample
pages by itself when no computer is talking. **Colours, words and rules change in the app only;
keep it that way, so a look never needs a new hex file.** Sending is **off by default and off
must open no MIDI output** (a check). The numbers of the message commands, item kinds, text sizes,
pictures and pedal kinds are shared by two programs updated separately, and the keys in
`switch-screens.txt` are on Tom's disk: never renumber or rename, only add. Since 2 Dec 2026 the app knows
the board's switches (`numPedalSwitches` 18 with PAGE, `numRc600Switches` 11; the song-file words `TUNER`, `TAP`,
`FX B` to `FX E` and link sources 200 to 205 are saved on Tom's disk: never renumber, only add). The Switches
screen draws the board's three rows or the RC-600's (`GR.boardView` in `remote/core.js`; since 14 Dec 2026 **the RC-600 is hidden everywhere unless one is plugged in, and kept, not deleted, until the new rig has done a few gigs**: `docs/handover.md`, "The RC-600 is hidden").
**The gear pictures** (17 Dec 2026, Tom: every switch job drawn like the app's gear faces, simply; `docs/switch-screens.md`, "The gear pictures"):
one picture per effect and per job (`@tuner`, `@tap`, `@take`, `@ab`, `@expression`), shape lists made by `tools/make_gear_art.py` into
`firmware/shared/GearArt.h` (never edit by hand), sent as pedal kind `firstGearKind` + place: **only add at the end**. A new effect needs one (a check).
The names under them are Tom's own (`Gear names.txt`, read by `SwitchScreens`); none in the repository. **The app sends its pictures to the
controller** (17 Dec 2026, `commandPicture`, store `SentPictures`, `SwitchScreens::sendPictures`), the whole set at the first answer after a plug-in, then only the pictures the controller's answer says
are missing (its `held` bits; the first bench try kept 24 of 45 sent at once), two pieces every 50 ms, so a new or changed picture needs no new controller program: only one from build 511 or older needs loading once (it keeps its
built-in pictures, and draws a plain stomp box for one it does not know). **A sent picture must draw dot for dot as the app draws it** (a check).
`firmware/shared/` is also used by the kick pad's messages: keep the two apart.

## The page turner

Built 3 Dec 2026 (Tom's go-ahead; **not run on hardware until Tom says so**); **`docs/page-turner.md` is the guide. Keep it true.**
The PAGE switch (`PageModifier`, `src/Pedal.h`) asks for page down, page up, next song and previous song; `src/PageTurner.*` (no screen,
checked by `src/PageTurnerSelfTest.cpp`, part `pages`) sends each as a MIDI message through one MIDI output: the rig's own page turner
(`firmware/page-turner/`, a Seeed XIAO ESP32-S3 on a USB lead, a USB MIDI device named "GigRig Pages", CI's `GigRig-Page-Turner.bin`) or
any other output Tom names (his WIDI Jack). The board is a Bluetooth MIDI device, a Bluetooth keyboard or both to the tablet (its mode);
Songbook Pro learns the messages or keys as pedal actions, and its program changes come back through the board. **Songs stay Songbook
Pro's job when a tablet is connected** (it sends its program change back); with none, the rig steps its own list. **Off by default, and
off must open no MIDI output and send nothing** (a check). What the two programs say to each other **and the board's own logic** is one
file built into both, `firmware/shared/PageMessages.h`: logic goes there, not in the board's `main.cpp`; only add message numbers. Which
message turns a page is the app's choice (the board passes on whatever is not its own), so a change of mind never needs a new board
program. Card: the remote page's Tools screen (`pages.*` orders). `page-turner.txt`'s words are on Tom's disk: never rename, only add.
The app now opens up to three MIDI outputs (the controller for the pad, for the screens, and this one).

## The carry lock

Planned 28 Nov 2026 and decided 29 Nov 2026 (Tom's idea, from the Behringer Wing); **`docs/carry-lock.md` is the guide. Keep it true.**
One combination (ENC 1 and the Adjust encoder pushed together for 2 seconds; a Lock button on the Mixer tab stands in until the
controller reads encoders) locks every footswitch, encoder, the kick pad, the expression pedal, Songbook Pro's program changes, the
screen and the phone while **the sound carries on untouched** (a check: a kick sounding at lock rings out to the last sample).
Logic in `src/RigLock.*` (no screen, checked by `src/RigLockSelfTest.cpp`), screen and clock in `src/LockOverlay.*`. Tom's rule: it must be
blatantly obvious (dim amber, ALL CONTROLS LOCKED). **Any new way to control the rig must ask `RigLock` too.** The state is kept in
`lock.txt` (saved on Tom's disk: never rename), so a restart after a crash stays locked. No battery inside the enclosure (Tom, 29 Nov 2026): he carries his own USB-C bank.

## The soundcheck controls and gig mode

Built 18 Dec 2026 (Tom's asks; **not tried on the rig until Tom says so**). **The soundcheck controls** (`docs/recording.md`,
"The soundcheck controls"): a small panel floating over every screen of the page while a virtual soundcheck plays or is paused
(`drawCheckDeck` in `remote/core.js`): Prev, Play/Pause, Next, Rpt, the song list, Stop; orders `check.pause`, `check.play`,
`check.next`, `check.prev`, `check.song`, `check.repeat`. All the deciding is `src/SoundcheckDeck.*` (message thread). Songs are
the song loads already noted in a recording's `Looper presses.txt` (`LoopReplay::markers`). **A jump only ever lands on a
song's start** (a song load clears every track, so the loops are built again exactly; a check holds them to the night's samples);
Pause picks up where it was only if no loop was started in that song before. Rpt uses `Soundcheck::setStopAt` (silent at the
song's end, never a sample of the next song) and starts the song afresh. `Soundcheck::start` takes a start point;
`LoopReplay::arm` loads the song in use there and makes the switch presses before it at once. Checks in part `recordings`.
**Gig mode** (`docs/gig-mode.md`, `src/GigMode.*`, `gig-mode.txt`): orders that change a saved set-up refused while on; the
list is in `GigMode::changesSetUp` and `GR.gigRefuses`: **keep them in step**. Not the carry lock. **The FOH fader in fader
banks** (file word `foh`, page key `foh`, 18 Dec 2026).

## The player bar, the Remix window and mastering again

Built 28 Dec 2026 (Tom's asks; **not tried by Tom until he says so**; `docs/recording.md`, "Recording a soundcheck again, and the
Remix window" and "Mastering a recording again"). **The player bar** (`drawPlayerBar` in `remote/core.js`, a row of the page's
grid, in place of the floating soundcheck panel) is along the bottom of every screen while a soundcheck or the master player is in
use. **A recording that writes the recording mix also writes it from before its chain** (`recSlotPreMaster`, file "Recording mix
before mastering": never rename). `src/MasterPlayer.*` plays that file back into `Mixer::process` where the chain begins
(`replace`) and writes the chain's output as a new `Master <time>.wav` (`take`, through `QueuedWriter`): seek anywhere, loop a
section, a two-second lead-in. **Closed, `replace` touches no sample; the original files are never written to; a master made with
nothing changed is the recording mix as recorded** (checks, part `recordings`). While it is open a new recording, a soundcheck, a
USB copy and the rate switch are refused. **Studio** (`Mixer::setStudio`, `studioOut`, `rec.set` keys `studio`/`studioDb`): the
recording mix on returns 1 and 2 in place of what is there, at its own level; **never saved, never on a CQ, off by itself a minute
after nothing plays, and off it changes no sample**. **Rec on a soundcheck** (`AudioEngine::recordSoundcheck`, order `check.rec`):
the replay from a song's or the recording's start, once, as a new recording, optionally with **stems** (every channel in use after
its processing and every mixer effect, whatever the act's record points; the act is untouched); it stops by itself and every screen
asks **Keep or Discard** (`check.keep`/`check.discard`; a master: `master.discard`). The Remix window is the Record screen's page
`remix`, the Remaster window its page `remaster` (the chain only, through `GR.recMixItems` less Balance, Pan and Phone); both are full
screen (`html.work-full`, Exit). **Song times come from the songbook** (Tom): `LoopReplay::noteBook` writes `book = <title>` for every
song opened there and the looper notes `looper empty`; `LoopReplay::markers` lists them, and `pressesFrom` leaves out the looper presses
after a start where loops were still going until the looper was empty on the night (lines on Tom's disk: never rename). `check.rec` with
`now` records from where the soundcheck is playing; `check.recStop` ends it. **A song's start and listening** (Tom, 28 Dec 2026; `docs/recording.md`, "A song's start, and listening"; not tried by Tom): `SoundcheckDeck::setStart` moves where a song starts, never before where it was opened or later than a quarter of a second before its first looper press (`startLimits`; a start after a press would leave the loop unbuilt), kept in the recording's `Song starts.txt` (lines `<opened seconds> = <start seconds>`: never rename); `listenAt` plays from any point with the looper left out (`LoopReplay::arm`'s `looperOut`), Rec refused meanwhile; orders `check.startAt`, `check.listen`, page `GR.songStart`. **Moves remembered between passes** (Tom, 28 Dec 2026; `docs/recording.md`, "Moves remembered between passes"; not tried by Tom): `src/MixMoves.*` (message thread only) notes every move of a channel's fader, mute, pan, sends and rec level or pan, and a mixer effect's level, made by an order while a soundcheck's Rec runs (`RemoteApi::command`, `AudioEngine::moveValue`/`makeMove`), with its place, in the recording's `Remix moves.txt` (lines `<seconds> <control> = <value>`, controls `ch N key` / `fx N key`: never rename), and makes them again on the next Rec pass, or while it only plays when the Remix window asked (`check.moves`); **an ordinary soundcheck moves no fader; a control touched in a pass replaces its older moves; no soundcheck in hand, it does nothing** (checks, part `recordings`). **The master chain on the Remaster page:** the state names all `numRecBlocks` blocks in their order and the demo holds the same row (a check, part `remote`; `tools/remote_demo.py top-up` brings the demo's chain up to date). **A stem for every loop and overdub** (Tom, 29 Dec 2026; `docs/recording.md`, "A stem for every loop and overdub"; not tried by Tom): `check.rec` with `"stems": "layers"` (page: Stems: off / ch / loops, `GR.stemChoice`): each channel's file is its live sound ("... live (stem)") and every loop and overdub a file of its own ("<channel> loop T1 layer 2 (stem)": never rename), all the same length. `src/LayerStems.h` lends the looper a store for the pass (message thread asks for the memory; `tidy` gives it back only after the sound thread let go); the looper copies each folded overdub into its own slot (`beginOverdub`, `fold`) and plays each onto one of 32 outputs (`renderLayers`), which `Mixer::process` writes to 32 files opened before the pass and named or deleted at its end (`finishLayerFiles`). **The loop, every return and every other file are the samples they were; the layers add up to the loop; a gig's recording never makes them; code that changes what a lane plays does the same in `renderLayers`** (checks, parts `looper` and `recordings`). **Raw stems that still play the loops** (Tom, 29 Dec 2026; `docs/recording.md`, the section of that name; not tried by Tom): `"stems": "raw"` (Stems: raw): every socket in use raw whatever the act says, and every loop and overdub as a raw file ("<channel> raw loop T1 layer 2 (stem)": never rename). `Looper::setRawInputs`; only while `LayerStems::raw()` are the side lanes fed the raw sockets in place of the side signals and the layers read from them (`rawPass`, `layerSource`). **The loop itself is the samples it was; meanwhile no loop plays a stereo part, and every track's `wide` is dropped as a raw pass begins and ends; code that reads a side lane asks `rawPass` first** (checks, parts `looper` and `recordings`). **Loop blocks** (Tom, 29 Dec 2026; `docs/recording.md`, "Loop blocks: mixing to a loop in time"; not tried by Tom): the player bar's **Loops** lists every loop and overdub of a recording (`Loop blocks.txt` in its folder, noted by the looper as it closes one, `Looper::SpanNote`; file and words on Tom's disk: never rename, only add) and loops one, or a live section with ticked loops under it, **from the raw files through the chains and mixer as they are now** (`src/LoopBlocks.*`; orders `check.block`, `check.under`, `check.section`, `check.blockStop`; live `check.blocks`, `check.round`). Lengths are whole turns of the SHORTEST ticked loop, starts step a bar, seconds only with none ticked (Tom); the word on screen is "looping". A loop made with BASS on goes to the bass chain (`EffectsRack::lendBass`). **Nothing looping, no sample changes; nothing here writes to the recording's sound files** (checks, parts `looper`, `recordings`, `remote`).

## The safety net and the Rig screen

Built 3 Dec 2026; **`docs/backup.md` is the guide. Keep it true.** `src/Backup.*` copies songs, presets, mixer set-ups and
settings to a USB drive (or this computer) and back, each file read back; a restore is read into `Restore pending` and only put
in place at the next start (`Backup::applyPending` in `Main.cpp`, before anything reads a setting), after keeping what was there.
`src/Health.*` is the Rig screen's health list (also in the report) and Tom's Notes box (`Notes for Claude.txt`, at the end of the
report). Checks: `src/BackupSelfTest.cpp` (part `backup`). Folder and file names are on Tom's disk and USB sticks: never rename.
**The start-up check** (3 Dec 2026, Tom's ask; `docs/remote.md` "The start-up check"): Rig, **Start-up check** draws the health
list as big tiles for the board's screen, with two more lines, **In** (every socket in use heard since the start, kept by
`AudioEngine::inputHeld`, changes no sample) and **Song**. Colours come from `health::lines` only; the board's screen opens it by itself once per app start (live `start`), never a tablet or phone.

**Shut down** (18 Dec 2026, Tom's ask; `docs/remote.md`, "Shut down"): the Rig screen's button, order `rig.off` with `"sure": true`,
runs `systemctl poweroff` (through `launch::run`) a moment after every screen hears live `bye` and shows SHUTTING DOWN; the system then
closes the app the ordinary way. Refused while recording; Linux rig only (`rig.canOff`); a refusal from the system comes back as `byeFailed`.
**Not tried on the W1 until Tom says so.**

## The health warning, its history and the clock

Built 4 Dec 2026 (Tom's ask; **not tried on real gear until Tom says so**); **`docs/health-warning.md` is the guide. Keep it true.**
`src/HealthLog.*` (no screen; checks in `src/BackupSelfTest.cpp`, part `backup`): `HealthWatch` copies the engine's counters once a
second on the message thread. A late block or a driver dropout shows a red **DROPOUT** chip (and, since 11 Dec 2026, an interface that takes under 95% of the samples its rate calls for for about ten seconds a red **SOUND LOST** chip: `AudioEngine::samplesRun` against the clock, the CQ at 32 samples lost a third with no other sign) in the top bar of every screen for 30
seconds, a block at 175% or more of its time, or slow blocks in a row adding up to as much (85% for one block until 19 Dec 2026, Tom), an amber **DSP nn%** or **DSP xN** chip (live `warn`); each is counted in the day's line of the settings
folder's `health-log.txt`. The Rig screen's **History** card (order `health.log`), the health list's **Trend** line and the report
compare the last 7 days with the 30 before: Tom's early sign of a set-up getting worse. **The audio thread only keeps one more number
(`AudioEngine::takeRecentLoad`); counters that go down are a reset, never trouble.** The clock in the top bar (live `clk`) is the
computer's own time; the Rig screen's **Clock** card only shifts what the screens show (`rigclock`, `clock.txt`) and **never touches the
computer's clock**. Both files belong to one computer (`Backup::machineSettings`); their words are on Tom's disk: never rename, only add.

## Screen brightness

Built 5 Dec 2026 (Tom's ask: dim the screens for night gigs; **not tried on real screens until Tom says so**); **`docs/brightness.md` is the
guide. Keep it true.** `src/Brightness.*` (no screen, checked by `src/BrightnessSelfTest.cpp`, part `bright`): three set-ups, **Day, Night and
Saver** (for a USB bank), each with a level for the main screen and one for the 18 small screens, 10 to 100 as "how bright it looks" (the
light is the square). **Wake** (Tom): a touch on the board's screen or any knob lights a dimmed main screen up to its Day level, and it dims
again about ten seconds after the last touch; **footswitches never wake it** (Tom's decision), the small screens stay, and the lock is asked
first. How each screen dims is a choice, because the screens are not bought or wired: the main screen by **picture** (the board's page darkens
itself, live `dim.page`), **ddc** (the `ddcutil` program on Linux, on its own low thread; `linux/screen-dimming.sh` tests a screen) or **wire**
(the controller's pin 28); the small screens by **picture** (the controller darkens the dots) or **backlight** (a transistor on pin 36). The sums
and the three message numbers (CC 100 to 102) are one file built into both programs, `firmware/shared/ScreenDimmer.h`: only add numbers.
**`Brightness` opens no MIDI output: its levels ride on the switch screens' lead (`SwitchScreens::setDimLevels`), so off still opens and sends
nothing; no screen can be set fully dark; the page can never name a program to run** (checks). Card: the Rig screen's Brightness, and a chip in
the top bar (`bright.*` orders). `brightness.txt` belongs to one computer; its words are on Tom's disk: never rename, only add.
**Night by the clock and Saver by the wire** (Tom, 5 Dec 2026): Day turns to Night at sunset (`Brightness::sunTimes`, worked out offline for the
file's place, Hobart) or at a set time (7 pm), and back at sunrise; with the **power sense wire** (controller pin 20 through 100 k, 18 k to
ground; `firmware/shared/PowerSense.h`, CC 103 from the controller) and **Saver by: Wire**, the mains going puts the rig in Saver. **Both act only
at a crossing, so a set-up Tom picks by hand stays until the next one; the clock never leaves Saver; Saver after dark is the dimmer of Saver and
Night** (checks). The wire is not fitted or tried; Saver by starts on Hand because a board without it reads "no mains" for ever.
**The battery** (Tom, 25 Dec 2026; `docs/brightness.md`, "The battery"; not wired or tried): pin 23 measured, CC 104 = pack volts in tenths (0 = none),
both sense wires on one plug P23 (switch board) with the dividers in the base; the controller decides "no battery" with a moment's pull-down, so **a loose pin
must never show a battery** (a check); the app's BAT chip (live `bat`) and report line only show, nothing changes by itself; `power::batteryPercent` is the one table to tune.

## The spare drive

Built 6 Dec 2026 (Tom's idea, 4 Dec; **not tried on the mini PC until Tom says so**); **`docs/spare-drive.md` is the guide. Keep it true.**
A second drive inside the rig computer holds a whole copy of the system as it was when Tom last pressed **Mark as good**; starting the
computer from it (the start-up menu) goes back to that day. A copy made when asked, **never a live mirror**. All the copying is
`linux/spare-drive.sh` (`setup`, `mark-good`, `copy-back`, `status`, `off`), run as root; CI's "Spare drive script" job runs
`linux/spare-drive-test.sh` against pretend drives made of files. The script's five rules are at its top and in the guide: **it never
writes to the drive the computer started from, finds its target by the serial number written at set-up, never touches a drive with
something mounted, says so when a copy did not finish, and never changes the computer's start-up order. Do not weaken them.**
The app only reads the script's small files (`src/SpareDrive.*`, no screen, checks `src/SpareDriveSelfTest.cpp`, part `spare`) and starts
one fixed command through a one-line sudo rule; **nothing the page sends is part of that command, and with no spare set up the app reads
nothing more, starts nothing and shows nothing** (checks). Card: the Rig screen's Spare drive (live `spare`, order `spare.mark`).
**The reminder** (Tom, 6 Dec 2026): after 3 hours on a build the spare does not hold, or 30 days since it was marked, the card and the
health line say so in amber (`SpareDrive::reminderFor`, live `spare.remind`; the running time is kept in `spare-drive.txt`, one computer's
own file); **it only ever says so, nothing is copied by itself** (a check).
`install.sh` and `update.sh` never run it. The files' names and words are on Tom's disk: never rename, only add.

## Crash recovery

Built 3 Dec 2026 (**not tried on real gear until Tom says so**); **`docs/crash-recovery.md` is the guide. Keep it true.** After a crash
mid-set the app comes back on the same song, effects and mixer as they stood (their own memory files, as before), and the finished
loops back on their tracks, **stopped**. `src/Recovery.*` (no screen, checked by `src/RecoverySelfTest.cpp`, part `recover`) keeps three
things in the settings folder's `Recovery` (never in a backup): `Running.txt` (there at a start = the last run did not close; on Linux the computer's own shut-down closes the app the ordinary way, `CloseWatch` in `src/Main.cpp`, so it is no crash, and since 18 Dec 2026 `gigrig-close.service` from `linux/install.sh` asks the app to close before the system kills the log-in's programs: **never take it out**, without it a restart reads as a crash and cuts a recording short; a come-back
only within 15 minutes, so a rig switched off at the wall starts fresh), `Last song.txt` (loaded again at **every** start, layout only),
and `Loops.txt` with one `.loop` file per finished loop, written by a background thread about half a second after a loop closes.
The looper's part is at the end of `src/Looper.cpp`: the audio thread only says what each track holds (`publishKept`) and, once after a
crash, swaps in buffers filled elsewhere (`applyRestore`). **Keeping loops must change no sample; put back, the loops must play sample
for sample as on a rig that never crashed; never half a loop; never into another song, layout or sample rate** (all checks). **Keep
loops** is on by default (the Rig screen's Crash recovery card, order `recover.keep`, `recovery.txt`). After a come-back the board's
screen leaves the start-up check closed and every screen says once what came back (live `recover`). The words in those files are on
Tom's disk: never rename them, only add.
