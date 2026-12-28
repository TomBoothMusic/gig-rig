// The tablet app's helper (20 Dec 2026, Tom's ask; docs/tablet-app.md). Chrome runs it beside the page once the page is
// opened over https (the rig's own secure address, linux/rig-https.sh). core.js registers it only there, never on the
// board's own screen or plain http.
//
// Its one job: when the rig can not be reached, the app opens the demo (the pretend rig in demo.js and demo-data.js)
// instead of Chrome's "no connection" page. Tom's rules:
//   - With the rig there, every file comes from the rig, fresh, every time (a copy is only kept for the demo).
//   - The demo always looks like the last build the tablet saw, because each fresh file replaces the kept copy.
//   - It never touches the rig's own talk (/api/...): those requests are not handled here at all.

const KEEP = 'gigrig-page';
const FILES = ['./', 'app.css', 'desk-font.css', 'core.js', 'screens.js', 'eq-curve.js', 'builder.js', 'fxpages.js', 'stomp.js', 'switches.js',
               'gear.js', 'boardcheck.js', 'book.js', 'tune.js', 'demo.js', 'demo-data.js', 'manifest.webmanifest', 'icon-192.png', 'icon-512.png', 'logo.png'];
const WAIT_MS = 5000;           // longer than the rig ever takes on its own Wi-Fi; a rig that is not there may never answer at all

self.addEventListener ('install', (ev) =>
{
    self.skipWaiting();
    // Keep a copy of every file of the page at once, so the demo works even before every screen has been opened.
    ev.waitUntil (caches.open (KEEP).then ((c) => Promise.all (FILES.map ((f) =>
        fetch (f, { cache: 'no-store' }).then ((r) => r.ok ? c.put (f, r) : null).catch (() => null)))));
});

self.addEventListener ('activate', (ev) => ev.waitUntil (self.clients.claim()));

function fromRig (request)
{
    return Promise.race ([
        fetch (request, { cache: 'no-store' }),
        new Promise ((_, fail) => setTimeout (() => fail (new Error ('no answer')), WAIT_MS))]);
}

self.addEventListener ('fetch', (ev) =>
{
    const url = new URL (ev.request.url);
    if (ev.request.method !== 'GET' || url.origin !== self.location.origin || url.pathname.startsWith ('/api/'))
        return;                                         // the rig's own talk goes straight to the rig, untouched

    const page = ev.request.mode === 'navigate';
    const key = page ? './' : url.pathname.replace (/^\//, '');

    ev.respondWith ((async () =>
    {
        const kept = await caches.open (KEEP);
        try
        {
            const r = await fromRig (ev.request);
            if (! r.ok) throw new Error ('rig said ' + r.status);      // 502 from the https door: the app is not running
            kept.put (key, r.clone());
            return r;
        }
        catch (e)
        {
            const copy = await kept.match (key);
            if (! copy) throw e;
            if (! page) return copy;
            // The page itself from the kept copy: it opens as the demo, marked so (core.js, GIGRIG_OFFLINE).
            const html = (await copy.text()).replace ('<script>GR.start();</script>', '<script>window.GIGRIG_OFFLINE = true; GR.start();</script>');
            return new Response (html, { headers: { 'Content-Type': 'text/html; charset=utf-8' } });
        }
    })());
});
