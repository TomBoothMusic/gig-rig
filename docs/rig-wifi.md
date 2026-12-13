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
- **5 GHz first, 2.4 GHz if not.** 5 GHz (channel 36) is faster and less crowded at venues; if the chip or the
  country setting will not have it, the 2.4 GHz one (channel 6) starts instead, with the same name and password, so the
  tablet joins either.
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

## The words

| Command | What it does |
| --- | --- |
| `sudo linux/rig-wifi.sh setup` | Makes the hotspot's two set-ups and the start-up service. Changes nothing now. |
| `linux/rig-wifi.sh status` | How things stand. With `sudo` it also shows the password and the code to scan. |
| `sudo linux/rig-wifi.sh try 20` | The hotspot now, for 20 minutes, then home by itself. |
| `sudo linux/rig-wifi.sh back` | Ends a test now. |
| `sudo linux/rig-wifi.sh auto` | The usual: home Wi-Fi at home, the hotspot anywhere else. From the next start. |
| `sudo linux/rig-wifi.sh always` | The hotspot at every start, even at home (Claude then needs a network cable). |
| `sudo linux/rig-wifi.sh never` | No hotspot. The home Wi-Fi comes back now. |
| `sudo linux/rig-wifi.sh remove` | **The way back:** takes away everything it made. Your own Wi-Fi set-ups are never touched. |

## What the app shows

A **Wi-Fi** line in the Rig screen's health list (so also a tile in the start-up check) and a `RIG WI-FI:` line in the
report, only once it is set up:

- green, **Hotspot "GigRig" is on (5 GHz). The tablet opens http://192.168.1.23:8080. 1 device has joined it.**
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
- **Files.** `/etc/gigrig-wifi/wifi.conf` (`mode`, `name`, `country`, `host`, `address`, `oldhost`), the state
  `/run/gigrig-wifi/state.txt` (`now:` home / hotspot / trying / waiting / stopped / failed / off, `band:`, `joined:`,
  `until:`, `why:`, `home:`), the log `/var/log/gigrig-wifi.log`, the service `gigrig-wifi.service` running
  `/usr/local/sbin/gigrig-wifi boot` (a copy of the script), NetworkManager set-ups **GigRig hotspot 5 GHz** and
  **GigRig hotspot 2.4 GHz** (`autoconnect no`, `ipv4.method shared`, WPA2-CCMP, PMF off for older tablets, power saving
  off), the country `/etc/modprobe.d/gigrig-wifi.conf` (`cfg80211 ieee80211_regdom=AU`), and the hotspot's own name
  server's extra names `/etc/NetworkManager/dnsmasq-shared.d/gigrig-wifi.conf`. The words in the two files are read by
  `src/RigWifi.*`: never rename, only add. The password is only in NetworkManager's root-only file.
- **The chip.** The W1 has a MediaTek MT7922 (driver `mt7921e`). It can be an access point on Ubuntu 24.04. Whether it
  can be a hotspot and stay on the home Wi-Fi at once (same channel only) is not relied on; `status` prints what the
  chip says ("valid interface combinations").
- **Not proven:** the 5 GHz hotspot on the MT7922 in Australia, the address following home, `.local` names on Tom's
  tablet, reception through the final box, any effect on the sound.
