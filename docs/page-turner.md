# The page turner

Built 3 Dec 2026. **Not yet tried on hardware**: the app's side is checked by the automatic
builds, the little board's program only compiles there. Nothing here is decided until Tom has
turned a page with it.

Tom turns Songbook Pro's pages and changes its songs with a small Bluetooth pedal (an M-Vave
Chocolate) that sits beside the board. The finished rig should do that job itself, from its own
PAGE switch, with nothing extra on the floor.

## What it does

**Since 19 Dec 2026 the rig has its own songbook** (`docs/songbook.md`, the Book screen). With songs in it and this card
switched off, the PAGE switch turns the rig's own songbook and none of what follows is needed: no board, no Bluetooth,
no Songbook Pro. This guide is kept for as long as Songbook Pro is still in use. Switched on, this card wins.

- The board's **PAGE** switch asks for four things (this was built on 2 Dec; see
  `docs/bench-test.md`):
  - **Tap PAGE**: page down.
  - **Hold PAGE for half a second, then let go**: page up.
  - **Hold PAGE and press FX E**: next song.
  - **Hold PAGE and press FX D**: previous song.
- The rig sends each one to the tablet over Bluetooth. Songbook Pro learns them once, exactly as
  it learned the Chocolate's switches.
- **Songs stay Songbook Pro's job.** "Next song" tells Songbook Pro to go to its next song.
  Songbook Pro then sends that song's program change back, as it always has, and the rig loads
  the sounds. So the tablet stays in charge and the two can never show different songs.
- **With no tablet connected**, next and previous song step through the rig's own song list
  instead, so the switches still work at a gig without the tablet.
- It is **off until you switch it on**. Off, the app opens nothing and sends nothing.

## The part: one small board on a USB lead

Songbook Pro only listens to Bluetooth pedals, and a computer cannot easily pretend to be one,
so a thumb-sized board does it. It plugs into a USB socket (the laptop's now, the rig's USB hub
later). There is **nothing to solder and no wires**: one USB lead does power and data.

| What | Which | Where | Price (3 Dec 2026) |
| --- | --- | --- | --- |
| The board, **3 of them** (1 to use, 2 spares) | Seeed Studio XIAO ESP32S3 (the plain one, not "Sense"). Each comes with its small stick-on aerial | Core Electronics, part SS113991114 | A$16.10 each, A$48.30 for three |
| A short USB-C lead that carries data, **2 of them** | USB-A to USB-C, 15 to 30 cm | Anywhere; Tom may have some | a few dollars each |

Why three boards: it is a cheap part and the whole job hangs on it, so the spares rule
applies. Why this board: it has a socket for a stick-on aerial, and the aerial can sit behind
the blackwood back panel. The aluminium case blocks Bluetooth; wood does not.

## Loading the program onto the board (once per board, about 5 minutes)

You need a computer with the Chrome or Edge browser.

1. Go to the project's Releases page: <https://github.com/TomBoothMusic/gig-rig/releases>.
   In the newest build, click **GigRig-Page-Turner.bin** to download it.
2. Press the board's tiny aerial plug onto the gold socket in the corner of the board, until it
   clicks. (It only needs doing once.)
3. Find the two tiny buttons on the board. One is marked **B** (for "boot"). **Hold B down,
   plug the USB lead into the computer, then let go of B.** This puts the board in "ready to be
   loaded" mode. Nothing lights up; that is normal.
4. In Chrome or Edge, open <https://espressif.github.io/esptool-js/>.
5. Under **Program**, click **Connect**. A small window lists a port (its name has "USB" or
   "ESP32" in it). Click it, then click **Connect**.
6. In the row that appears, set **Flash Address** to `0x0` (a zero, the letter x, a zero).
   Click **Choose file** and pick the **GigRig-Page-Turner.bin** you downloaded.
7. Click **Program**. Lines of text scroll for about half a minute. Wait for
   "Leaving..." or "Hard resetting".
8. Unplug the board and plug it in again (this time without holding B).

The board's small light now blinks once a second. That means "waiting for the tablet". When
the tablet connects, the light stays on.

Do the same for each spare, and mark the ones that are loaded.

## Switching it on in the app

1. Plug the board into the computer **before** starting the app. (Plugged in later, the app
   finds it within a few seconds and starts listening to it by itself, but before is tidier.)
2. Start the app and open the remote page (on the laptop: the **Remote screen** tab, then the
   page; on the rig it is the board's own screen).
3. Go to **Tools**. Find the **Pages** card. Switch it **On**.
4. The line under the heading should read **Bluetooth MIDI: waiting for the tablet**.
   - If it says **Looking for the page turner on USB**: the board is not plugged in, the lead
     is a charge-only lead, or the program is not loaded.

## Teaching Songbook Pro (once)

The board starts as a **Bluetooth MIDI** device, the same kind of thing as the WIDI Jack.

1. On the tablet, **do not** pair it in Android's Bluetooth settings. Songbook Pro connects to
   it by itself.
2. In Songbook Pro, open **Settings**, then **Pedals & Controllers**.
3. Switch the **MIDI** feature on. Tap the refresh arrow, and pick **GigRig Pages**.
4. The **Pages** card in the app should now read **tablet connected, Songbook Pro listening**,
   and the board's light stays on.
5. In Songbook Pro, tap **+** to add a pedal action. It asks you to press the pedal.
   On the **Pages** card, tap **Page ▾**. Songbook Pro shows it has heard it. Choose what it
   does from the list (scroll or page down, whichever you use with the Chocolate).
6. Do the same three more times: **Page ▴** for page up, **Song ▸** for next song and
   **◂ Song** for previous song.
7. Songbook Pro already sends each song's program change to its MIDI device when a song opens.
   That now comes back through the same board, so the rig loads the song's sounds.

From then on the PAGE switch does all four. The four buttons on the card do the same thing as
the switch, for testing without a board.

## If Songbook Pro will not learn MIDI: keyboard mode

Songbook Pro's manual says it learns MIDI pedals the same way as keyboard pedals. If that
turns out not to work on Tom's tablet, the board can be a Bluetooth **keyboard** instead,
which is what the Chocolate is.

1. On the **Pages** card, set **Mode** to **BT keys**. The board restarts its Bluetooth under
   a new name.
2. On the tablet, open Android's **Bluetooth** settings and pair with **GigRig Keys**.
3. In Songbook Pro's **Pedals & Controllers**, add the four pedal actions as above. The board
   presses the arrow keys: down and up for the page, right and left for the songs.

In keyboard mode the board cannot bring Songbook Pro's program changes back, so the WIDI Jack
stays for those. **Both** makes the board a keyboard and a MIDI device at once (named
**GigRig Pages+Keys**); teach Songbook Pro only one of the two, or each press counts twice.

Each mode has its own name and its own Bluetooth address, so the tablet never confuses what it
learned about one with another. **Forget tablet** makes the board forget its pairing, for a
fresh start if pairing ever goes wrong; pair again afterwards.

## Trying it with no new part: the WIDI Jack

The app can send the same four messages out of **any** MIDI output, not only its own board. If
the WIDI Jack can be given MIDI from the laptop (through a USB MIDI lead into the WIDI Jack's
input plug, or through the RC-600 if it passes USB MIDI on to its MIDI OUT), Songbook Pro can
learn the messages from the WIDI Jack:

1. On the **Pages** card, set **Out** to that MIDI output (the list shows every MIDI output the
   computer has).
2. Switch **On**, and teach Songbook Pro as above.

A MIDI output other than the rig's own board cannot say whether a tablet is listening, so the
app takes it that one is: next and previous song go to Songbook Pro. Set **Songs** to **Rig**
if you want the rig's own list instead.

## The settings on the card

| Setting | What it does |
| --- | --- |
| **On / Off** | Off opens no MIDI output and sends nothing |
| **Page ▾, Page ▴, ◂ Song, Song ▸** | The four jobs, by hand |
| **Out** | **Rig page turner** (the little board), or another MIDI output by name |
| **Songs** | **Auto**: Songbook Pro changes the song when a tablet is connected, the rig steps its own list when not. **Songbook**: always Songbook Pro. **Rig**: always the rig's own list |
| **Msg**, **Ch**, **First** | What the four messages are. As built: control changes 102, 103, 104 and 105 on channel 16. Change them only if they clash with something. They can be notes or program changes instead |
| **Mode** (only when the board is answering) | **BT MIDI**, **BT keys** or **Both** |
| **Forget tablet** | The board forgets its pairing |

The choices are remembered in `page-turner.txt` in the app's settings folder. The board
remembers its own mode.

## In the report

**Copy report** has a part headed **Page turner**. It says whether it is on, which MIDI output
it found, what the board last said (its mode, tablet connected or not, whether Songbook Pro is
listening), what the four messages are, who changes the song just now, and how many of each
job were asked for. The **PAGE** line in the pedal's part counts the switch's own presses.

## What to check on the day (these are on the run sheet)

- A page turns within a blink of the tap (the board holds each key for 30 thousandths of a
  second; MIDI is quicker still).
- PAGE + FX E goes to the next song in Songbook Pro **and** the rig loads that song's sounds.
- Tablet switched off: PAGE + FX E steps the rig's own song list.
- The board reconnects by itself after the tablet's Bluetooth is switched off and on, and
  after the board is unplugged and plugged back in.
- Range and dropouts with the board inside the case, aerial behind the blackwood panel.
- The carry lock: a locked rig turns no page.

## What is not known yet

- Whether Songbook Pro on Tom's Samsung tablet learns MIDI messages as pedal actions (its
  manual says so). Keyboard mode is the fallback.
- Whether Songbook Pro can use two MIDI devices at once. If it can use only one, picking
  **GigRig Pages** takes the WIDI Jack's place, and the old pedalboard no longer gets program
  changes while the test runs. Pick the WIDI Jack again to go back.
- Whether the rig's USB hub has a spare socket for it (it needs one).
- Bluetooth range from inside the finished enclosure.

## For developers

- **The board's program**: `firmware/page-turner/` (PlatformIO, Arduino for the ESP32-S3 with
  the NimBLE Bluetooth library). CI's "Page turner program" job builds it into
  `GigRig-Page-Turner.bin`, one file loaded at address 0, and can never hold up an app release.
  To the computer it is a USB MIDI device named "GigRig Pages".
- **What the two say to each other, and the board's own logic** (Bluetooth MIDI packets, the
  keys and their timing): `firmware/shared/PageMessages.h`, built into both programs. The
  app's self-test runs it (part `pages`), which is the only test that logic gets until the
  board is on Tom's bench, so logic goes there and not in the board's `main.cpp`. Only add
  message numbers; a board with an older program is out there.
- **The app's side**: `src/PageTurner.*` (no screen; checked by `src/PageTurnerSelfTest.cpp`).
  The PAGE switch's own logic is `PageModifier` in `src/Pedal.h`; the window
  (`MainComponent.cpp`) hands what it asks for to `PageTurner::turn`. The card is on the remote
  page's Tools screen (`pages.*` orders, `docs/remote.md`).
- Anything the app sends to the board that is not one of the board's own messages (control
  changes 110 to 119 on channel 16) is passed to the tablet unchanged, and everything the
  tablet sends comes back unchanged. So which message turns a page is decided in the app: a
  change of mind never needs a new board program.
- The words in `page-turner.txt` are saved on Tom's disk: never rename them, only add.
