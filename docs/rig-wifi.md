# The rig's own Wi-Fi

Built 13 December 2026 (Tom's yes the same day). **Not tried on the W1 until Tom says so.**

Tom's wish: never think about Wi-Fi. At home the rig computer joins the home Wi-Fi, as it always has, and the tablet
does too. Anywhere else (a gig, a rehearsal) the rig makes its own private Wi-Fi, a "hotspot", and the tablet joins
that by itself. Chrome on the tablet keeps working the same way in both places: type `rig` and it finds the page.

Everything is done by one script, `linux/rig-wifi.sh`. The app only reads two small files it leaves, for one line in
the health list, the start-up check and the report.

## What happens, in plain words

- **At home.** When the rig computer starts it waits up to 45 seconds for the home Wi-Fi. If it joins, that is it:
  no hotspot, Claude can reach the rig over the internet as before, and the tablet opens the page on the home Wi-Fi.
- **Away from home.** No home Wi-Fi within those 45 seconds, so the rig makes its hotspot, about a minute after it is
  switched on. The tablet, which has joined the hotspot once before, joins it by itself.
- **The home Wi-Fi goes while the rig is running** (carried out still switched on, or the router dies): after two whole
  minutes without it, the hotspot comes up. A short drop never does that.
- **A power cut at home** (the rig starts before the router does, so it makes the hotspot): while nothing has joined
  the hotspot, for the first hour, the rig looks for the home Wi-Fi every ten minutes (about 30 seconds without the
  hotspot each time) and goes back to it once it is there. Once the tablet has joined, it never looks, so there is no
  gap at a gig.
- **The same address in both places.** The hotspot takes the very address the home router gives the rig (for example
  `192.168.1.23`). So `http://192.168.1.23:8080`, the page Chrome remembers, opens at home and at a gig alike. If the
  router hands the rig a new address one day, the hotspot follows it the next time the rig is home. To stop it moving
  at all, "reserve" the rig's address in the router's settings (optional). The page also answers to the computer's
  name: `http://<name>.local:8080` (shown by `status`; works on Android 12 and later).
- **2.4 GHz, on the quietest channel** (DECIDED by Tom, 13 Dec 2026, after the first walk test). 2.4 GHz reaches
  further and through a crowd better than 5 GHz, and a tablet needs very little speed. Just before the hotspot starts,
  the rig listens and takes whichever of channels 1, 6 and 11 (the three that do not overlap) has the least on it.
  **5 GHz is a choice** for a venue whose 2.4 GHz is packed: `sudo ~/gig-rig-code/linux/rig-wifi.sh band 5` (5 GHz first,
  2.4 GHz if the chip will not), `band 2.4` to go back. The W1's chip refused a 5 GHz hotspot on 13 Dec 2026
  ("Failed to start AP functionality", although Australia allows channel 36), so expect 2.4 GHz anyway.
- **WPA2 with a password.** The remote page itself has no password, so the hotspot's password is what keeps the
  audience's phones off the mixer.
- **One radio, one job.** The computer's Wi-Fi is either joined to the home Wi-Fi or being the hotspot, never both.
  On the hotspot there is no internet (unless a network cable is plugged in), so Claude cannot reach the rig at a gig.
  That is on purpose: nothing should change on the rig at a gig.

## Setting it up (once, 5 minutes)

On the rig computer, in a Terminal (or Claude on the rig can do it):

```
sudo ~/gig-rig-code/linux/rig-wifi.sh setup
```

It changes nothing in the Wi-Fi that is in use now. It prints the hotspot's name (**GigRig**), a password it made up
(12 small letters and numbers), the tablet's address, and a square code the tablet's camera can read to join.
To choose your own: `--name "Tom's Rig" --password "something8+"`. Run it again any time: it keeps the password.
It also lets the app show and change the password on the rig's own screen (next section but one).

Then let the tablet join the hotspot once, so it remembers it (next section, the test).

## Trying it at home (the test)

```
sudo ~/gig-rig-code/linux/rig-wifi.sh try 20
```

The hotspot comes on **now, for 20 minutes** (1 to 240), then the rig goes back to the home Wi-Fi **by itself**. The
way back is booked before the hotspot starts, so it happens even if the Terminal is closed. To end it sooner:
`sudo ~/gig-rig-code/linux/rig-wifi.sh back`. During the test Claude cannot reach the rig over the home Wi-Fi.

On the tablet: Settings, Wi-Fi, pick **GigRig**, type the password (or scan the code), and if it asks, say **stay
connected** / **keep** even though the hotspot has no internet. Open Chrome, type `rig`, and the page should open.

## The password: on the rig's own screen

Tom, 13 Dec 2026: "there's no way I'm going to be able to remember that password". The Rig screen has a **Wi-Fi** card:

- **Show password**: the hotspot's name, its password in big letters, and a square code. Point the tablet's camera at
  the code and it joins without typing.
- **Change password**: type your own (8 or more letters, numbers or signs; no accents, no space at either end). If the
  hotspot is on at that moment it starts again with the new one a few seconds later, so the tablet must join again: not
  during a set.

**Only on the rig's own screen**: the board's screen, or on the rig computer itself the Remote screen tab's **Open it on
this computer**. A tablet or phone sees the card but not the buttons, and the rig refuses them if asked anyway. Two
reasons: anyone on the home Wi-Fi can open the page, and changing the password from the tablet would cut that tablet off.
In a Terminal it is `sudo ~/gig-rig-code/linux/rig-wifi.sh password` (asks twice), and `sudo ... status` shows it.

## Use rig Wi-Fi now, and back (the override)

The home Wi-Fi stays automatic. On the same card, on the rig's own screen: **Use rig Wi-Fi** switches to the hotspot now,
even at home (it asks first: everything on the home Wi-Fi, Claude too, loses the rig). **Back to home Wi-Fi** undoes it, **only if the home Wi-Fi is there** (Tom: pressed by mistake at a gig it must
never strand the tablet). The hotspot goes off for about 15 seconds while the rig looks; if the home Wi-Fi is not seen,
or is seen but will not join, the hotspot comes straight back and the Wi-Fi line says "Home Wi-Fi not found". The tablet
rejoins by itself.
It also goes back by itself after 4 hours (the same safety as `try`, so Claude can always reach the rig again) and every
start of the computer is automatic again. Away from home, when the 4 hours are up and no home Wi-Fi is found, the hotspot
comes straight back (under a minute without it). Inside: the script's `app-hotspot` (= `try 240`) and `app-home` (= `back`),
set going as their own jobs.

## Testing without the Terminal

Clicking **Disconnect** on the home Wi-Fi in Ubuntu's top-right menu also works, once the rig has been started (switched
on) at least once since set-up: NetworkManager does not join again by itself after a Disconnect, so two minutes later
the rig makes the hotspot. To come back, pick the home Wi-Fi in the same menu, or restart. `try 20` is surer: it comes
back by itself. (Pick the same home network you always use: joining the router's other name, its 2.4 GHz one, saves a
second set-up beside it.)

## The words

| Command | What it does |
| --- | --- |
| `sudo linux/rig-wifi.sh setup` | Makes the hotspot's two set-ups and the start-up service. Changes nothing now. |
| `linux/rig-wifi.sh status` | How things stand. With `sudo` it also shows the password and the code to scan. |
| `sudo linux/rig-wifi.sh try 20` | The hotspot now, for 20 minutes, then home by itself. |
| `sudo linux/rig-wifi.sh back` | Ends a test now. |
| `sudo linux/rig-wifi.sh auto` | The usual: home Wi-Fi at home, the hotspot anywhere else. From the next start. |
| `sudo linux/rig-wifi.sh always` | The hotspot at every start, even at home (Claude then needs a network cable). |
| `sudo linux/rig-wifi.sh band 5` | For a venue whose 2.4 GHz is packed: 5 GHz first. `band 2.4` is the usual. |
| `sudo linux/rig-wifi.sh password` | Change the password (asks twice). The app's Wi-Fi card does the same on the rig's own screen. |
| `sudo linux/rig-wifi.sh never` | No hotspot. The home Wi-Fi comes back now. |
| `sudo linux/rig-wifi.sh remove` | **The way back:** takes away everything it made. Your own Wi-Fi set-ups are never touched. |

## What the app shows

A **Wi-Fi** line in the Rig screen's health list (so also a tile in the start-up check) and a `RIG WI-FI:` line in the
report, only once it is set up:

- green, **Hotspot "GigRig" is on (2.4 GHz, channel 11). The tablet opens http://192.168.1.23:8080. 1 device has joined it.**
  The count is the larger of the script's own (every 30 seconds) and the devices the computer has heard from on the Wi-Fi
  lately (`/proc/net/arp`): on 13 Dec 2026 a test without the service running said nothing had joined while the tablet was on.
- green, **On the home Wi-Fi (...)**, with the same address.
- amber when the hotspot would not start (with the reason) or there is no Wi-Fi at all. The board's screen still works
  then: it is on the rig itself.

## Walking the room (the reception test)

There is no aerial extension yet (the final box hides the aerials behind the blackwood). With the tablet on the
hotspot, walk the room with the page open, moving a fader now and then. Note where it gets slow or drops. Watch the
**DSP** chip while you do it: Wi-Fi work must not disturb the sound. The run sheet has the step.

## For Claude

- **The rules** are at the top of `linux/rig-wifi.sh`. The rig computer is reached by Claude over the home Wi-Fi: never
  weaken rule 2 (no hotspot while home is joined, two whole minutes before taking the radio) or rule 3 (a test's way
  back is booked first). CI runs `linux/rig-wifi-test.sh` against a pretend NetworkManager.
- **Files.** `/etc/gigrig-wifi/wifi.conf` (`mode`, `name`, `country`, `host`, `address`, `oldhost`, `band` 2.4 or 5), the state
  `/run/gigrig-wifi/state.txt` (`now:` home / hotspot / trying / waiting / stopped / failed / off, `band:`, `joined:`,
  `until:`, `why:`, `home:`), the log `/var/log/gigrig-wifi.log`, the service `gigrig-wifi.service` running
  `/usr/local/sbin/gigrig-wifi boot` (a copy of the script), NetworkManager set-ups **GigRig hotspot 5 GHz** and
  **GigRig hotspot 2.4 GHz** (`autoconnect no`, `ipv4.method shared`, WPA2-CCMP, PMF off for older tablets, power saving
  off), the country `/etc/modprobe.d/gigrig-wifi.conf` (`cfg80211 ieee80211_regdom=AU`), and the hotspot's own name
  server's extra names `/etc/NetworkManager/dnsmasq-shared.d/gigrig-wifi.conf`. The words in the two files are read by
  `src/RigWifi.*`: never rename, only add. The password is only in NetworkManager's root-only file.
- **The password and the app** (13 Dec 2026). Setup writes `/etc/sudoers.d/gigrig-wifi`: Tom's user may run exactly
  `/usr/local/sbin/gigrig-wifi app-show` and `... app-password` as root. The new password goes in on what the script reads,
  never as a word (words are visible to every program). `rejoin` (booked 3 s later by `systemd-run`) starts a hotspot that is
  on again with it. In the app: `rigwifi::showHere`/`setHere` (`launch::run` with input), orders `wifi.show`/`wifi.password`
  in `RemoteApi::command`, answered only when `RemoteServer` marks the request `_here` (from 127.x, `isThisComputer`; the
  page's own `_here` is overwritten). **Never answer them for another address, never keep the password, never put it in
  the state, the report or a log** (checks, parts `remote` and `spare`).
- **The chip.** The W1 has a MediaTek MT7922 (driver `mt7921e`). It can be an access point on Ubuntu 24.04. Whether it
  can be a hotspot and stay on the home Wi-Fi at once (same channel only) is not relied on; `status` prints what the
  chip says ("valid interface combinations").
- **Walk test PASSED 13 Dec 2026** (build 457, 2.4 GHz channel 6, no aerial): one bar lost walking right around the house;
  one DSP blip (two blocks at 110%) was the app's own work, no late blocks, no dropouts.
- **Not proven:** the 5 GHz hotspot (the MT7922 refused it once), the address following home, `.local` names on Tom's
  tablet, reception through the final box, any effect on the sound.
