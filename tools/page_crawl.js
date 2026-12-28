// A robot that opens every screen of the remote page's demo and presses every button on it, and every button of any
// window a press opens, and lists every error the page throws and every press that leaves the page frozen. Looks only:
// it opens the page's own demo (index.html#demo), never a rig. It found the songbook page going round and round after a
// song was picked (28 Dec 2026). Run it after any change to remote/*.js:
//
//   (cd remote && python3 -m http.server 8731) &
//   node tools/page_crawl.js http://localhost:8731/index.html board      (or phoneP, phoneL, tabP; a third word "noclick" only opens the views)
//   TRACE=1 node tools/page_crawl.js ...                                   (prints each press as it is made: the last line before a freeze is the culprit)
//
// "Target crashed" or a time-out means the page froze: run it again with TRACE=1. A new screen or sub-page goes in VIEWS.
// Needs Node with Playwright and its Chromium (in a Claude cloud session both are there). tools/screen_shots.js is its
// sister: that one photographs the screens and measures the layout.
const { chromium } = require ('playwright');
const url = process.argv[2], vpName = process.argv[3] || 'board';
const VPS = { board: [1024, 640], phoneP: [384, 854], tabP: [800, 1280], phoneL: [854, 384] };
const VIEWS = [
    ['looper',        `GR.ui.tab = 'looper'`],
    ['songs',         `GR.ui.tab = 'songs'`],
    ['book',          `GR.ui.tab = 'book'`],
    ['switches',      `GR.ui.tab = 'switches'; GR.ui.swPage = null; GR.ui.buildBank = 0`],
    ['switches-b2',   `GR.ui.tab = 'switches'; GR.ui.swPage = null; GR.ui.buildBank = 1`],
    ...[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16].flatMap ((sw) => [0,1].map ((b) => ['switch-' + sw + '-b' + (b+1), `GR.ui.tab = 'switches'; GR.ui.buildBank = ${b}; GR.ui.swPage = { sw: ${sw} }`])),
    ['build',         `GR.ui.tab = 'build'`],
    ['effects',       `GR.ui.tab = 'effects'; GR.ui.fxPage = null; GR.ui.fxView = null`],
    ['effects-stomp', `GR.ui.tab = 'effects'; GR.ui.fxPage = null; GR.ui.fxView = 'stomp'`],
    ...[0,1,2,3,4,5,6,7,8,9].flatMap ((c) => [0,1,2,3,4,5,6,7,8,9,10,11,12].map ((i) => ['fx-' + c + '-' + i, `GR.ui.tab = 'effects'; GR.ui.fxView = null; GR.ui.fxChain = ${c}; GR.ui.fxPage = (GR.state.effects.chains[${c}] && GR.state.effects.chains[${c}].slots[${i}]) ? { c: ${c}, i: ${i} } : (window.__skip = true, null)`])),
    ['mixer-in',      `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'standard'; GR.ui.mixBank = 'in0'; GR.ui.mixView = 'main'`],
    ['mixer-fx',      `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'standard'; GR.ui.mixBank = 'fx'; GR.ui.mixView = 'main'`],
    ['mixer-out',     `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'standard'; GR.ui.mixBank = 'out'; GR.ui.mixView = 'main'`],
    ['mixer-custom',  `GR.ui.tab = 'mixer'; GR.ui.mixPage = null; GR.ui.mixLayout = 'custom'; GR.ui.mixBank = null; GR.ui.mixView = 'main'`],
    ...[0,1,2,3,4,5,6,7,8,9,10,11].map ((i) => ['mixer-ch-' + i, `GR.ui.tab = 'mixer'; GR.ui.mixPage = { kind: 'ch', i: ${i} }`]),
    ...[0,1,2,3,4,5,6].map ((i) => ['mixer-out-' + i, `GR.ui.tab = 'mixer'; GR.ui.mixPage = { kind: 'out', i: ${i} }`]),
    ...[0,1,2,3,4,5,6,7].map ((i) => ['mixer-fx-' + i, `GR.ui.tab = 'mixer'; GR.ui.mixPage = { kind: 'fx', i: ${i} }`]),
    ['record',        `GR.ui.tab = 'record'; GR.ui.recPage = null`],
    ['record-channels', `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'channels' }`],
    ['record-ch',     `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'ch', i: 0 }`],
    ['record-mix',    `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'mix' }`],
    ['record-recs',   `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'recs' }`],
    ['record-remix',  `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'remix' }`],
    ['record-remaster', `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'remaster' }`],
    ['record-tune',   `GR.ui.tab = 'record'; GR.ui.recPage = { kind: 'tune', name: (GR.state.recs && GR.state.recs.list && GR.state.recs.list[0] && GR.state.recs.list[0].name) || 'Demo' }`],
    ['tools',         `GR.ui.tab = 'tools'`],
    ['rig',           `GR.ui.tab = 'rig'; GR.ui.rigPage = null`],
    ['rig-start',     `GR.ui.tab = 'rig'; GR.ui.rigPage = { kind: 'start' }`],
    ['rig-bring',     `GR.ui.tab = 'rig'; GR.ui.rigPage = { kind: 'bring' }`],
];
(async () =>
{
    const browser = await chromium.launch();
    const [w, h] = VPS[vpName];
    const page = await browser.newPage ({ viewport: { width: w, height: h } });
    // A frozen page never answers: every question to it gets fifteen seconds.
    const ev = (...a) => Promise.race ([page.evaluate (...a), new Promise ((_, no) => setTimeout (() => no (new Error ('no answer from the page in 15 seconds')), 15000))]);
    let errors = [], where = '';
    page.on ('pageerror', (e) => errors.push (where + ' :: ' + String (e.message).slice (0, 200) + ' @ ' + String (e.stack || '').split ('\n')[1]));
    page.on ('console', (m) => { if (m.type() === 'error') errors.push (where + ' :: console: ' + m.text().slice (0, 200)); });
    const open = async () => { await page.goto (url + (vpName === 'board' ? '?board' : '') + '#demo'); await page.waitForFunction (() => window.GR && GR.state && GR.state.songs, null, { timeout: 15000 }); await page.waitForTimeout (300); };
    let views = 0, clicks = 0;
    try
    {
    await open();
    const clickDepth = process.argv[4] !== 'noclick';
    for (const [name, set] of VIEWS)
    {
        where = name;
        const skip = await ev ((code) => { window.__skip = false; try { eval (code); GR.render(); } catch (e) { return 'THROW ' + e.message + ' @ ' + (e.stack || '').split ('\n')[1]; } return window.__skip ? 'skip' : ''; }, set);
        if (skip === 'skip') continue;
        if (skip) { errors.push (name + ' :: render: ' + skip); continue; }
        ++views;
        await page.waitForTimeout (120);
        if (! clickDepth) continue;
        const count = await ev (() => document.querySelectorAll ('#main button, #main .chip, #main .tag').length);
        for (let k = 0; k < Math.min (count, 60); ++k)
        {
            where = name + ' click ' + k; if (process.env.TRACE) console.log (where);
            const label = await ev (([code, k]) =>
            {
                try { eval (code); GR.render(); } catch (e) { return 'THROW ' + e.message; }
                document.querySelectorAll ('.sheet-back, .sheet, .modal').forEach ((e) => e.remove());
                const els = [...document.querySelectorAll ('#main button, #main .chip, #main .tag')];
                const el = els[k];
                if (! el || el.disabled) return null;
                const t = (el.getAttribute ('aria-label') || el.textContent || '').trim().slice (0, 24);
                try { el.click(); } catch (e) { return 'THROW ' + t + ': ' + e.message + ' @ ' + (e.stack || '').split ('\n')[1]; }
                return t;
            }, [set, k]);
            if (label && label.startsWith ('THROW')) errors.push (where + ' :: ' + label);
            where = name + ' click ' + k + ' [' + label + ']';
            ++clicks;
            await page.waitForTimeout (25);
            // press every button of a sheet that opened, once
            const sheetErr = await ev (() =>
            {
                const out = [];
                const bs = [...document.querySelectorAll ('.sheet button, .modal button')].slice (0, 12);
                for (const b of bs) { try { if (document.body.contains (b) && ! b.disabled) b.click(); } catch (e) { out.push ('sheet [' + (b.textContent || '').trim().slice (0, 20) + ']: ' + e.message + ' @ ' + (e.stack || '').split ('\n')[1]); } }
                return out;
            });
            sheetErr.forEach ((e) => errors.push (where + ' :: ' + e));
            await page.waitForTimeout (15);
            if (k % 20 === 19) await open();    // a fresh pretend rig now and then
        }
        await open();
    }
    const seen = new Set(), unique = [];
    for (const e of errors) { const key = e.split (' :: ')[1]; if (! seen.has (key)) { seen.add (key); unique.push (e); } }
    console.log (vpName + ': ' + views + ' views, ' + clicks + ' clicks, ' + errors.length + ' errors (' + unique.length + ' different)');
    unique.forEach ((e) => console.log ('  ' + e));
    await browser.close();
    process.exit (unique.length ? 1 : 0);
    }
    catch (e)
    {
        console.log (vpName + ': THE PAGE FROZE OR CRASHED at: ' + where + ' (' + String (e.message).split ('\n')[0] + ') after ' + views + ' views and ' + clicks + ' clicks');
        process.exit (1);
    }
}) ();
