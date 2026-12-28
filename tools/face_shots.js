// Photographs every gear face at eight screen sizes and lists what overlaps (docs/remote.md, "The gear faces",
// "On an upright tablet and on a phone"). Looks only: it opens the one-file demo, never a rig.
//
//   python3 tools/remote_demo.py build /tmp/demo.html            (add the path of a "Gear names.txt" for the real names:
//                                                                  long names are what overflow, so check with them)
//   node tools/face_shots.js /tmp/demo.html /tmp/shots/after     (a third word is a filter, e.g. "plate|digitaldelay")
//   VP=phoneS,tabP node tools/face_shots.js ...                  (only those screen sizes)
//
// It writes one PNG per face and size, and report.txt: for each face, every pair of labels or controls that overlap,
// every one outside the face or outside its own box, every clipped name, and the face's size. The round fuzz's arched
// name is reported over its knobs on every screen: that one is the drawing, not a fault. So are the flanger at its full
// 400 points (two knobs 8 points over the black panel; Tom passed it) and the tape machine's reels, which are
// reported outside the deck's box by a few points on every screen for the same reason.
// To prove a change leaves the tablet on its side and the board's screen alone, run it before and after and compare the
// *.tabL.png and *.board.png files: only meters, lamps and the clock may differ.
// Needs Node with Playwright and its Chromium (in a Claude cloud session both are there).
const { chromium } = require ('playwright');
const fs = require ('fs');
const [,, page_, out, filter] = process.argv;
if (! page_ || ! out) { console.log ('usage: node tools/face_shots.js <demo.html> <folder for the pictures> [filter]'); process.exit (1); }
const VPS = { phoneS: [360, 740], phoneP: [390, 844], phoneL: [844, 390], phoneSL: [740, 360], tabS: [600, 960], tabP: [800, 1280], tabL: [1280, 800], board: [1024, 640] };
const MIXFX = ['plate', 'steelplate', 'room', 'spring', 'digitaldelay', 'tapedelay', 'analogdelay', 'hall', 'studiodelay', 'classicverb', 'dyndelay', 'tapeecho', 'delayproc', 'drumecho', 'tubedelay', 'spatialchorus'];

// Runs in the page: what is wrong with the face now showing.
const lookAtFace = () =>
{
    const out = [];
    const gf = document.querySelector ('.gface .gf'); if (! gf) return ['NO FACE'];
    const R = gf.getBoundingClientRect();
    const vis = (e) => { const r = e.getBoundingClientRect(); return r.width > 0 && r.height > 0 && getComputedStyle (e).visibility !== 'hidden'; };
    const textRect = (e) => { const rg = document.createRange(); rg.selectNodeContents (e); const r = rg.getBoundingClientRect(); return r.width ? r : e.getBoundingClientRect(); };
    const first = (e) => e.className.toString().split (' ')[0];
    const items = [];
    gf.querySelectorAll ('.gk-cap, .gk-val, .gx, .gf-words b, .gf-words small, .gf-words em, .gt-end, .gb-btn, .gf-brandline, .gled-cap, .gf-io span, .gf-power span, .glit-btn, .gd-win, .gd-step, .gf-plain').forEach ((e) =>
        { if (vis (e) && e.textContent.trim()) items.push ({ e, r: e.matches ('.gb-btn,.glit-btn,.gd-win,.gd-step') ? e.getBoundingClientRect() : textRect (e), t: first (e) + ':' + e.textContent.trim().slice (0, 18) }); });
    gf.querySelectorAll ('.gk-dial').forEach ((e) => { if (vis (e)) items.push ({ e, r: e.querySelector ('.gk-turn').getBoundingClientRect(), t: 'dial:' + e.getAttribute ('aria-label') }); });
    gf.querySelectorAll ('.gs-track, .gf-fsw, .gf-sq, .gf-plate, .gt-bat, .gvu, .gled, .gf-reel, .gtr-pad, .gf-toeswitch, .gf-jewel, .gf-led').forEach ((e) => { if (vis (e)) items.push ({ e, r: e.getBoundingClientRect(), t: first (e) }); });
    const inter = (a, b, pad) => Math.min (a.right, b.right) - Math.max (a.left, b.left) > pad && Math.min (a.bottom, b.bottom) - Math.max (a.top, b.top) > pad;
    const words = (x) => x.e.closest && x.e.closest ('.gf-words');
    for (let i = 0; i < items.length; i++)
    {
        const a = items[i];
        if (a.r.left < R.left - 1 || a.r.right > R.right + 1 || a.r.top < R.top - 1 || a.r.bottom > R.bottom + 1)
            out.push ('OUTSIDE ' + a.t + ' by ' + Math.round (Math.max (R.left - a.r.left, a.r.right - R.right, R.top - a.r.top, a.r.bottom - R.bottom)));
        for (let j = i + 1; j < items.length; j++)
        {
            const b = items[j];
            if (a.e.contains (b.e) || b.e.contains (a.e)) continue;
            if (words (a) && words (a) === words (b)) continue;           // the lines of one name sit tight on purpose
            // two labels side by side must also have two points of air between them
            const labels = /^(gk-cap|gk-val|gx)/.test (a.t) && /^(gk-cap|gk-val|gx)/.test (b.t);
            const ra = labels ? { left: a.r.left - 2, right: a.r.right + 2, top: a.r.top, bottom: a.r.bottom } : a.r;
            if (inter (ra, b.r, 1.5)) out.push ('OVERLAP ' + a.t + ' x ' + b.t);
        }
    }
    const boxes = '.gl-sect, .gl-green, .gl-black, .gl-frame, .gl-strip, .gl-slots, .gl-faders, .gl-band, .gf-deck-in, .gf-panel, .gl-list, .gl-art';
    gf.querySelectorAll ('.gx, .gk-cap, .gk-val').forEach ((e) =>
    {
        if (! vis (e) || ! e.textContent.trim()) return;
        const box = e.closest (boxes); if (! box) return;
        const r = textRect (e), B = box.getBoundingClientRect();
        if (r.left < B.left - 0.5 || r.right > B.right + 0.5) out.push ('ESCAPES BOX ' + e.textContent.trim().slice (0, 18) + ' by ' + Math.round (Math.max (B.left - r.left, r.right - B.right)));
    });
    gf.querySelectorAll ('.gk-dial, .gs-track, .gvu, .gf-reel, .gf-fsw, .gd-step, .gd-win, .gb-btn').forEach ((e) =>
    {
        if (! vis (e)) return;
        const box = e.closest ('.gl-sect, .gl-green, .gl-black, .gl-frame, .gl-strip, .gl-slots, .gl-faders, .gf-deck-in, .gf-panel, .gf-deck, .gl-deck'); if (! box) return;
        const r = e.getBoundingClientRect(), B = box.getBoundingClientRect();
        if (r.left < B.left - 0.5 || r.right > B.right + 0.5) out.push ('CONTROL ESCAPES BOX ' + first (e) + ' by ' + Math.round (Math.max (B.left - r.left, r.right - B.right)));
    });
    gf.querySelectorAll ('.gk-cap, .gk-val, .gf-words b, .gf-words small').forEach ((e) => { if (vis (e) && e.scrollWidth > e.clientWidth + 1) out.push ('CLIPPED ' + e.textContent.trim().slice (0, 18)); });
    if (document.documentElement.scrollWidth > window.innerWidth + 1) out.push ('PAGE WIDER THAN SCREEN ' + document.documentElement.scrollWidth);
    if (R.right > window.innerWidth + 1) out.push ('FACE WIDER THAN SCREEN');
    return out.concat (['size ' + Math.round (R.width) + 'x' + Math.round (R.height)]);
};

(async () =>
{
    fs.mkdirSync (out, { recursive: true });
    const browser = await chromium.launch();
    const report = [];
    for (const [vp, [w, hgt]] of Object.entries (VPS))
    {
        if (process.env.VP && ! process.env.VP.split (',').includes (vp)) continue;
        const ctx = await browser.newContext ({ viewport: { width: w, height: hgt }, deviceScaleFactor: 1, hasTouch: true });
        const page = await ctx.newPage();
        page.on ('pageerror', (e) => report.push (vp + ' PAGE ERROR ' + e.message));
        await page.goto ('file://' + require ('path').resolve (page_) + (vp === 'board' ? '?board' : ''));
        await page.waitForFunction (() => window.GR && GR.state && GR.state.mixer && GR.state.types);
        await page.evaluate (() => { GR.state.mixer.on = true; });
        const wanted = (name) => ! filter || new RegExp (filter).test (name);
        const check = async (name) =>
        {
            if (! wanted (name)) return;
            await page.waitForTimeout (200);       // long enough for a slow computer to draw the face that was asked for
            report.push (vp + ' ' + name + ': ' + (await page.evaluate (lookAtFace)).join (' | '));
            for (let go = 0; ; go++)          // the page may draw itself again between finding the face and photographing it: try again
            {
                try
                {
                    const el = await page.$ ('.gface');
                    if (el) await el.screenshot ({ path: `${out}/${name}.${vp}.png`, timeout: 5000 }); else await page.screenshot ({ path: `${out}/${name}.${vp}.png` });
                    break;
                }
                catch (e) { if (go >= 4) throw e; }
            }
        };

        // The Effects screen: every type that has a face, alone in the first chain.
        const types = await page.evaluate (() => Object.keys (GR.gearFaces).filter ((t) => GR.state.types[t]));
        for (const t of types)
        {
            await page.evaluate ((t) =>
            {
                const s = GR.state, v = {}; s.types[t].params.forEach ((p) => { v[p.id] = p.def; });
                s.effects.chains[0].slots = [{ type: t, on: true, v }];
                GR.ui.tab = 'effects'; GR.ui.fxView = null; GR.ui.fxChain = 0; GR.ui.fxPage = { c: 0, i: 0 }; GR.ui.mixPage = null; GR.render();
            }, t);
            await check ('fx-' + t);
        }
        // The Mixer's effect pages (narrower: the chain runs down their left side).
        for (const t of MIXFX)
        {
            await page.evaluate ((t) =>
            {
                const s = GR.state, v = {}; s.types[t].params.forEach ((p) => { v[p.id] = p.def; });
                s.mixer.fx[0].effect = [{ type: t, on: true, v }];
                GR.ui.tab = 'mixer'; GR.ui.mixPage = { kind: 'fx', i: 0 }; GR.ui.mixRail = { fx: s.mixer.fx[0].eq.length }; GR.ui.mixRailName = {}; GR.render();
            }, t);
            await check ('mixfx-' + t);
        }
        // Every block of the first channel and of the main output.
        for (const kind of ['ch', 'out'])
        {
            const n = await page.evaluate ((kind) => { GR.ui.tab = 'mixer'; GR.ui.mixPage = { kind, i: 0 }; GR.ui.mixRail = {}; GR.ui.mixRailName = {}; GR.render(); return document.querySelectorAll ('.rail-item').length; }, kind);
            for (let i = 0; i < n; i++)
            {
                const label = await page.evaluate (([kind, i]) => { GR.ui.mixRail = { [kind]: i }; GR.ui.mixRailName = {}; GR.render(); const it = document.querySelectorAll ('.rail-item')[i]; return it ? it.textContent.trim() : '?'; }, [kind, i]);
                const name = `mix${kind}-${i}-${label.replace (/[^a-z0-9]+/gi, '_')}`;
                if (await page.$ ('.gface')) await check (name);
                else if (wanted (name)) await page.screenshot ({ path: `${out}/${name}.${vp}.png` });
            }
        }
        // The faders page's outputs (two tabs on an upright phone).
        if (wanted ('faders'))
        {
            await page.evaluate (() => { GR.ui.mixPage = null; GR.ui.mixLayout = 'standard'; GR.ui.mixBank = 'out'; GR.render(); });
            await page.screenshot ({ path: `${out}/faders-out.${vp}.png` });
            if (await page.evaluate (() => { const b = [...document.querySelectorAll ('.bank')].find ((x) => /^out [6-9]/i.test (x.textContent)); if (b) b.click(); return !! b; }))
                await page.screenshot ({ path: `${out}/faders-out2.${vp}.png` });
        }
        await ctx.close();
    }
    fs.writeFileSync (out + '/report.txt', report.join ('\n') + '\n');
    console.log (report.join ('\n'));
    await browser.close();
}) ();
