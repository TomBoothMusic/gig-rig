# The rig's screen as a tablet app

Built 20 December 2026 (Tom's ask). **Not tried on Tom's tablet until he says so.**

The control page can be installed on the Android tablet as an app: its own icon on the home screen, and it opens
**full screen, with no browser bar**. It is still the rig's own page: every time it opens with the rig there, every
screen comes fresh from the rig, so a new build's changes show straight away, exactly as in Chrome.

When the rig is **not** there (at home with the rig switched off, showing a friend), the app opens the **demo**
instead: the pretend rig with the songs and sounds the page already knows, with an amber **DEMO** bar across the
top that says nothing there changes the rig. It looks for the rig every three seconds and opens the real rig by
itself the moment it finds it. The demo is always the look of the last build the tablet opened.

## Why it needs a secure address

Chrome only installs a page as an app when the page comes from a secure (https) address. The rig's page is plain
http on port 8080, and stays so (the board's own screen and every bookmark keep working). So the rig gets a second
door, **https://** plus its usual address, made by `linux/rig-https.sh`. It uses the rig's **own certificate**, made
on the rig, so it works with no internet at a gig on the rig's own Wi-Fi. The tablet trusts that certificate once.

The rig's certificate can only ever vouch for the rig (private addresses and the names `rig` and `<name>.local`):
even a copy of it could never be used to pretend to be a real website.

## Setting it up (once, about 15 minutes, at home)

### On the rig computer (Claude can do this part over the home Wi-Fi, with your yes)

1. Open a Terminal and type: `sudo ~/gig-rig-code/linux/rig-https.sh setup`
2. It installs a small web server (nginx, needs the internet once), makes the certificates and opens the door. It
   finishes with **Done** and the address to use, for example `https://192.168.1.118/`.
3. The app needs no change, no restart, and keeps running.

### On the tablet

The tablet must have a screen lock (a PIN, pattern or password). Android will not take a certificate without one.

1. Make sure the tablet is on the same Wi-Fi as the rig.
2. In Chrome, type the rig's address with **http://** and **no :8080**, for example `http://192.168.1.118/`.
   A page called **Gig Rig** opens.
3. Tap **1. Download the rig's certificate**. Chrome saves `gigrig-ca.crt` in Downloads.
4. Open **Settings**. Tap the search at the top and type **CA certificate**. Tap the result.
   (On a Samsung tablet it is under Security and privacy, More security settings, Install from device storage,
   CA certificate. On other tablets, Security, Encryption and credentials, Install a certificate, CA certificate.)
5. Android warns about certificates. Tap **Install anyway**, enter your PIN, then pick **gigrig-ca.crt** from Downloads.
6. Back in Chrome, type the rig's address with **https://**, for example `https://192.168.1.118/`.
   The rig's screen opens with **no** "Not secure" warning. If Chrome warns instead, the certificate did not go in:
   do steps 4 and 5 again.
7. Tap Chrome's **⋮** menu (top right), then **Add to home screen**, then **Install**. (Some versions say
   **Install app** straight in the menu.)
8. A **Black Box** icon (three faders in an amber ring) is on the home screen. Open it: the rig's screen fills the whole tablet.

To leave the app, swipe up from the bottom edge as for any app.

### To check the demo

Switch the rig computer off (or the tablet's Wi-Fi off) and open the **Rig** icon. It opens with the amber DEMO bar, which goes after 7 seconds (Tom, 21 Dec 2026); an amber **DEMO** chip stays in the top bar.
Switch the rig back on: within a few seconds of the rig's page answering, the app opens the real rig by itself.

### After the rig is updated

Every screen (the tablet app, a phone, the board's own screen) loads the new page by itself once the rig is running a
new build (Tom, 22 Dec 2026: an old page left open on the tablet looked like a missing fix). It waits until nobody has
touched the screen for three seconds, and never while you are typing a name or have a question open. Pulling down on
the page still does the same by hand.

### The look at start-up (27 Dec 2026)

Tom's ask: the rig's own name and logo while it starts, the same on the board's screen, the tablet and a phone, with a
glow that runs round a ring like a desk switching on. The name is **Black Box** for now (Tom: "call it black box now";
the design doc has it as a name idea, undecided). The app's icon is the logo inside the amber ring on black, and the
app is called Black Box under it. **An icon already on the tablet keeps the old picture and name until it is taken off
the home screen and added again** (Chrome only reads them when it installs).

Every screen opens on the loading screen: black, the logo in the ring with the glow running round, BLACK BOX under it.
Under the name, small, it says what loaded: the build, the interface with its rate and buffer, and the song (Tom's
ask), the same words on the board's screen, where before the app is up it says **Starting the app**. It stays until the
rig answers, a second and a half at least and long enough to read those lines, then fades. If the rig never answers, it goes and the
usual "No answer from the rig" bar shows. The board's screen has the same picture drawn by the rig computer before the
page is even open (`linux/board-cover.py`, `docs/linux-setup.md`, "The board's screen"), so there the two run into one.

To change the logo (the thylacine, one day): put a square PNG with a clear ground in `remote/logo.png`, run
`python3 tools/make_app_icon.py remote --keep-logo` for the icons, and the board's cover, the page and the icons all
change together. To try a logo on the board's screen alone first: `~/gigrig/splash.png` on the rig computer.

## In Chrome without installing

On any phone or tablet in Chrome (http or https), the **first touch** anywhere on the page switches to full screen,
and again after leaving it. Chrome never lets a page go full screen by itself before a touch.

## Going back

- The way back on the rig: `sudo ~/gig-rig-code/linux/rig-https.sh remove`. The https door and its hook go; the
  app's own page on port 8080 is untouched throughout. The rig's own authority is kept so setting up again needs
  nothing new on the tablet (`remove --all` forgets it too).
- On the tablet: hold the **Rig** icon, Uninstall. The certificate: Settings, search **User credentials** or
  **Trusted credentials**, the User tab, **Gig Rig (this rig only)**, Remove.
- The app builds: the page's new files (the app's description, its helper `sw.js` and the icon) change nothing for
  the board's own screen or plain http, so going back a build (`linux/rollback.sh`) is safe either way.

## If something is wrong

- **Chrome says "Your connection is not private"** at the https address: the certificate is not trusted yet (steps
  4 and 5), or the rig's address changed. The rig renews its own certificate whenever a network comes up, covering
  the new address and the last few, so the tablet only needs the new address once. `linux/rig-https.sh status` on the
  rig says what the certificate covers.
- **No Install / Add to home screen offers only a shortcut** that opens in Chrome: the page was opened with http, not
  https. Open the https address and try again.
- **The app opens the demo at home with the rig on:** the app was not running, or the Remote screen switch is off in
  the app (the door answers, but there is nothing behind it), or the tablet is on another Wi-Fi.
- **The address changed** (a new router): the installed app still opens the old address. Uninstall the icon and
  install it again from the new https address.

## For Claude

- `linux/rig-https.sh` (setup, status, renew, remove): nginx on 443 passes everything to `127.0.0.1:8080`, port 80
  serves only the door page and the public certificate (`/var/www/gigrig-https`). The authority and keys are in
  `/etc/gigrig-https` (root only). Its five rules are at its top: **do not weaken them**. CI: `linux/rig-https-test.sh`
  (pretend programs) and a run with the real nginx in the Linux install job. Never run by `install.sh` or `update.sh`.
- **Rule 4 matters:** nginx's requests reach the app from 127.0.0.1, which the app counts as the rig's own screen
  (the Wi-Fi password is only shown there). nginx marks every request `X-GigRig-Via` and
  `RemoteServer::isThisComputer` never counts a marked request (a check in part `spare`).
- **When nginx will not start** (28 Dec 2026): `nginx -t` forgives a port that is already taken, so a set-up can pass
  the test and still fail at the start. `setup` then takes the doors back out (rule 5), and says why: nginx's own
  words, its journal and what is listening on ports 80 and 443. A `renew` nginx will not take leaves the doors open
  with the certificate before. CI's test machines sometimes have port 80 or 443 busy for a moment (seen 26 and 27 Dec
  2026 on pull requests that changed nothing in `linux/`): the install job prints what holds them, checks rule 5 held,
  and tries once more with a warning on the run. A second failure fails the job.
- Page side: `remote/manifest.webmanifest` (name, `display: fullscreen`, icons), `remote/icon-192.png`,
  `icon-512.png` and `logo.png` (all made by `tools/make_app_icon.py`), the loading screen (`#splash` in
  `remote/index.html`, its block at the end of `remote/app.css`, `splashDone` in `remote/core.js`; the one-file demo
  never shows it, so the picture tools are not held up, and `tools/remote_demo.py` puts the logo inside the file), `remote/sw.js` (the helper: network first for every page file,
  a 5 s limit, the kept copy only when the rig does not answer; never handles `/api/`), `tabletApp()` in
  `remote/core.js` (registers the helper over https only and never on the board's own screen, the DEMO bar
  `GR.offline`, the look for the rig, the full screen on a touch). `RemoteServer` hands out the manifest, the two
  icons and the logo and no other picture. Checks in part `remote` ("tablet app: ...").
- **A new build reloads every screen** (`newBuildSeen` / `reloadIfNewBuild` in `remote/core.js`): the page keeps the
  `build` of the first state it reads from the real rig and calls `location.reload()` when a later state names another,
  only with no finger down (`GR.dragging`), no box being typed in, no sheet open and three seconds since the last touch
  or key. Never in the demo. The board's screen gets it too.
- **A new script file in `remote/index.html` goes in `FILES` in `remote/sw.js` too** (a check fails otherwise), or the
  demo with no rig would lack it.
- Unproven: Chrome's install on Tom's tablet with the rig's own authority. If Chrome will not install from a
  privately trusted address, the fallback is a "home screen shortcut" that still opens without a browser bar
  when the page is secure; both are worth seeing on the tablet before anything else is built.
