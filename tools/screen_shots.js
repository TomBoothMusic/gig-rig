// Photographs every screen of the remote page (not the gear faces: tools/face_shots.js does those) on a phone and a
// tablet, upright and on their side, and lists what is wrong: controls that overlap, controls cut off at the screen's
// edge, controls too small for a finger, and whether the page scrolls and keeps its scroll strip. Looks only: it opens
// the page's own demo (index.html#demo), never a rig.
//
//   (cd remote && python3 -m http.server 8731) &
//   node tools/screen_shots.js http://localhost:8731/index.html /tmp/shots/after        (a third word filters the views, e.g. "mixer")
//   VP=phoneP,tabP node tools/screen_shots.js ...                                       (only those screen sizes)
//
// Writes one PNG per view and size and report.txt. Run it before and after a layout change and compare.
// Needs Node with Playwright and its Chromium (in a Claude cloud session both are there).
const { chromium } = require ('playwright');
const fs = require ('fs');
const [,, url, out, filter] = process.argv;
if (! url || ! out) { console.log ('usage: node tools/screen_shots.js <page url> <folder for the pictures> [filter]'); process.exit (1); }

// Tom's S21 Ultra is 384 x 854 points; in Chrome on its side about 240 high is left, as the installed app about 384.
// His tablet's size is not known: 800 x 1280 is the usual 10 inch.
const VPS = { phoneP: [384, 854], phoneL: [854, 384], phoneLC: [854, 240], tabP: [800, 1280], tabL: [1280, 800] };

// Each view: a name and what to set before drawing it (runs in the page).
const VIEWS = [
    ['looper',        `GR.ui.tab = 'looper'`],
    ['switches',      `GR.ui.tab = 'switches'`],
    ['build',         `GR.ui.tab = 'build'`],
    ['effects',       `GR.ui.tab = 'effects'; GR.ui.fxPage = null; GR.ui.fxView = null`],
    ['effects-pedal', `GR.ui.tab = 'effects'; GR.ui.fxPage = { c: GR.clamp (GR.ui.fxChain, 0, 9), i: 0 }`],
    ['mixer-in',      `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'standard'; GR.ui.mixBank = 'in0'; GR.ui.mixView = 'main'`],
    ['mixer-in-mon',  `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'standard'; GR.ui.mixBank = 'in0'; GR.ui.mixView = 'mon0'`],
    ['mixer-fx',      `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'standard'; GR.ui.mixBank = 'fx'; GR.ui.mixView = 'main'`],
    ['mixer-out',     `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'standard'; GR.ui.mixBank = 'out'; GR.ui.mixView = 'main'`],
    ['mixer-custom',  `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'custom'; GR.ui.mixBank = null; GR.ui.mixView = 'main'`],
    ['mixer-custom-mon', `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'custom'; GR.ui.mixBank = null; GR.ui.mixView = 'mon0'`],
    ['mixer-channel', `GR.ui.tab = 'mixer'; GR.ui.mixPage = { kind: 'ch', i: 0 }`],
    ['record',        `GR.ui.tab = 'record'; GR.ui.recPage = null`],
    ['record-channels', `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'channels' }`],
    ['record-ch',     `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'ch', i: 0 }`],
    ['record-mix',    `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'mix' }`],
    ['record-recs',   `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'recs' }`],
    ['record-files',  `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'files' }`],
    ['record-one',    `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'rec1', name: (GR.state.recordings.list[0] || {}).name }`],
    ['tools',         `GR.ui.tab = 'tools'`],
    ['rig',           `GR.ui.tab = 'rig'`],
];

// Runs in the page: what is wrong with the screen now showing.
const lookAtScreen = () =>
{
    const out = [];
    const main = document.getElementById ('main'), screen = main.querySelector ('.screen');
    const W = window.innerWidth;
    const vis = (e) => { const r = e.getBoundingClientRect(); if (r.width < 1 || r.height < 1) return false; const s = getComputedStyle (e); return s.visibility !== 'hidden' && s.display !== 'none'; };
    const name = (e) => (e.className.toString().split (' ')[0] || e.tagName.toLowerCase()) + ':' + (e.getAttribute ('aria-label') || e.textContent || '').trim().replace (/\s+/g, ' ').slice (0, 18);
    const controls = [...document.querySelectorAll ('#main button, #main select, #main input, #main .tag, #main .fader, #main .chip, .top button, .top .tag, .tabs .tab')].filter (vis);
    const inter = (a, b) => Math.min (a.right, b.right) - Math.max (a.left, b.left) > 1.5 && Math.min (a.bottom, b.bottom) - Math.max (a.top, b.top) > 1.5;
    // a control whose box is cut by the box of something it sits in that hides what spills over (a row that scrolls sideways is fine)
    const clippedBy = (e) =>
    {
        const r = e.getBoundingClientRect();
        for (let p = e.parentElement; p && p !== document.body; p = p.parentElement)
        {
            const s = getComputedStyle (p);
            if (s.overflowX === 'visible' && s.overflowY === 'visible') continue;
            if (s.overflowX === 'auto' || s.overflowX === 'scroll' || s.overflowY === 'auto' || s.overflowY === 'scroll') return null;
            const q = p.getBoundingClientRect();
            if (r.left < q.left - 1 || r.right > q.right + 1 || r.top < q.top - 1 || r.bottom > q.bottom + 1) return p;
        }
        return null;
    };
    // the part of a control that can be seen: a row that scrolls sideways hides what is past its ends
    const seen = (e) =>
    {
        const r = e.getBoundingClientRect(), v = { left: r.left, right: r.right, top: r.top, bottom: r.bottom };
        for (let p = e.parentElement; p && p !== main; p = p.parentElement)
        {
            const s = getComputedStyle (p);
            if (s.overflowX !== 'auto' && s.overflowX !== 'scroll') continue;
            const q = p.getBoundingClientRect();
            v.left = Math.max (v.left, q.left); v.right = Math.min (v.right, q.right);
        }
        return v;
    };
    for (let i = 0; i < controls.length; i++)
    {
        const a = controls[i], ra = seen (a);
        if (ra.right - ra.left < 2) continue;        // scrolled out of sight
        if (ra.right > W + 1 || ra.left < -1) out.push ('OFF SCREEN ' + name (a) + ' by ' + Math.round (Math.max (ra.right - W, -ra.left)));
        const cut = clippedBy (a);
        if (cut) out.push ('CUT OFF ' + name (a) + ' inside ' + name (cut));
        if (a.matches ('button, select') && ! a.closest ('.gface') && (ra.height < 30 || ra.width < 30)) out.push ('SMALL ' + name (a) + ' ' + Math.round (ra.width) + 'x' + Math.round (ra.height));
        for (let j = i + 1; j < controls.length; j++)
        {
            const b = controls[j];
            if (a.contains (b) || b.contains (a)) continue;
            if (inter (ra, seen (b))) out.push ('OVERLAP ' + name (a) + ' x ' + name (b));
        }
    }
    const scrolls = main.scrollHeight > main.clientHeight + 1;
    const strip = screen ? parseFloat (getComputedStyle (screen).paddingRight) : 0;
    return { faults: out, scrolls, strip: Math.round (strip), height: main.scrollHeight, room: main.clientHeight };
};

(async () =>
{
    fs.mkdirSync (out, { recursive: true });
    const want = (process.env.VP || '').split (',').filter (Boolean);
    const browser = await chromium.launch();
    const report = [];
    for (const [vp, [w, h]] of Object.entries (VPS))
    {
        if (want.length && ! want.includes (vp)) continue;
        const page = await browser.newPage ({ viewport: { width: w, height: h }, hasTouch: true, isMobile: true, deviceScaleFactor: 1 });
        await page.goto (url + '#demo');
        await page.waitForFunction (() => window.GR && GR.state);
        // a bank of Tom's own, as on his tablet: channels, a return, an output, the FOH fader
        await page.evaluate (() => GR.send ({ op: 'mix.bank', i: 0, name: 'Solo', items: ['ch0', 'ch1', 'ch2', 'ch3', 'fx0', 'out0', 'out1', 'foh'] }));
        for (const [view, set] of VIEWS)
        {
            if (filter && ! new RegExp (filter).test (view)) continue;
            await page.evaluate ((s) => { eval (s); GR.render (true); }, set);
            await page.waitForTimeout (250);
            const r = await page.evaluate (lookAtScreen);
            await page.screenshot ({ path: out + '/' + view + '.' + vp + '.png' });
            report.push (view + ' ' + vp + ': ' + (r.scrolls ? 'scrolls' : 'fits') + ' (' + r.height + ' in ' + r.room + '), strip ' + r.strip
                         + (r.faults.length ? '\n    ' + [...new Set (r.faults)].join ('\n    ') : ''));
        }
        await page.close();
    }
    await browser.close();
    fs.writeFileSync (out + '/report.txt', report.join ('\n') + '\n');
    console.log (report.join ('\n'));
}) ();
