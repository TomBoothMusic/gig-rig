/* The remote screen: the mixer EQ as a curve with a point to drag for each band, and a live
 * picture of the sound behind it (docs/remote.md, "The EQ curve"; Tom's ask, 27 and 28 Nov 2026).
 *
 * It sits wherever a chain page shows a "mixeq" block: every mixer channel, every output, the EQ
 * in front of a mixer effect and the recording mix. It changes the same settings as the sliders
 * it replaced, through the same order (mix.param), so the sound and the saved files are as before.
 *
 * The curve is worked out here in the page, with the same sums as the EQ in the rig
 * (src/effects/mixer/MixerBlocks.cpp, MixEq). KEEP THE TWO IN STEP: the self-test holds the rig's
 * EQ to these sums (src/effects/mixer/MixerBlockChecks.cpp, "the curve the screen draws"), so if
 * the rig's EQ ever changes, that check fails and this file must follow.
 *
 * The live picture comes from the rig (the mix.rta order asks for it, GR.live.rta brings it):
 * how loud each sixth of an octave is. It is only drawn here; nothing in it touches the sound.
 */
'use strict';

(() =>
{
const h = GR.h;
const svgNS = 'http://www.w3.org/2000/svg';
const s = (tag, attrs) => { const e = document.createElementNS (svgNS, tag); for (const k in (attrs || {})) e.setAttribute (k, attrs[k]); return e; };

// The ten points (B5 and B6 added 7 Dec 2026). `f`, `g` and `q` name the block's settings.
const bands = [
    { id: 'lc', mark: 'HP', name: 'HPF',        kind: 'lowcut',  f: 'lowcut',  colour: '#9aa7b4' },
    { id: 'ls', mark: 'L',  name: 'LS',         kind: 'lowshelf', f: 'lsf', g: 'lsg', colour: '#ff7a45' },
    { id: 'b1', mark: '1',  name: 'B1',         kind: 'bell', f: 'b1f', g: 'b1g', q: 'b1q', colour: '#ffd23f' },
    { id: 'b2', mark: '2',  name: 'B2',         kind: 'bell', f: 'b2f', g: 'b2g', q: 'b2q', colour: '#34d27b' },
    { id: 'b3', mark: '3',  name: 'B3',         kind: 'bell', f: 'b3f', g: 'b3g', q: 'b3q', colour: '#46b3ff' },
    { id: 'b4', mark: '4',  name: 'B4',         kind: 'bell', f: 'b4f', g: 'b4g', q: 'b4q', colour: '#a98bff' },
    { id: 'b5', mark: '5',  name: 'B5',         kind: 'bell', f: 'b5f', g: 'b5g', q: 'b5q', colour: '#3fd6c6' },
    { id: 'b6', mark: '6',  name: 'B6',         kind: 'bell', f: 'b6f', g: 'b6g', q: 'b6q', colour: '#f2a93b' },
    { id: 'hs', mark: 'H',  name: 'HS',         kind: 'highshelf', f: 'hsf', g: 'hsg', colour: '#ff6fb1' },
    { id: 'hc', mark: 'LP', name: 'LPF',        kind: 'highcut', f: 'highcut', colour: '#9aa7b4' },
];

// ---------------------------------------------------------------- the sums (the same as MixEq's)

const warp = (hz, rate) => Math.tan (Math.PI * GR.clamp (hz, 5, rate * 0.45) / rate);
// "20 Hz" on the low cut and "20 kHz" on the high cut mean off: the cut moves out of what can be heard.
const lowCutHz = (knob) => knob * GR.clamp (0.25 + 0.075 * (knob - 20), 0.25, 1);
const highCutHz = (knob) => knob * (1 + Math.max (0, (knob - 18000) / 2000));
const shelfK = 1 / 0.7071;

/** One filter of the EQ as the five numbers the rig's own filter uses. */
const section = (band, v, rate) =>
{
    const a = Math.pow (10, (band.g ? v[band.g] : 0) / 40);

    switch (band.kind)
    {
        case 'lowcut':    return { g: warp (lowCutHz (v.lowcut), rate), k: shelfK, m0: 1, m1: -shelfK, m2: -1 };
        case 'highcut':   return { g: warp (highCutHz (v.highcut), rate), k: shelfK, m0: 0, m1: 0, m2: 1 };
        case 'lowshelf':  return { g: warp (v.lsf, rate) / Math.sqrt (a), k: shelfK, m0: 1, m1: shelfK * (a - 1), m2: a * a - 1 };
        case 'highshelf': return { g: warp (v.hsf, rate) * Math.sqrt (a), k: shelfK, m0: a * a, m1: shelfK * (1 - a) * a, m2: 1 - a * a };
        default:          { const k = 1 / (v[band.q] * a); return { g: warp (v[band.f], rate), k, m0: 1, m1: k * (a * a - 1), m2: 0 }; }
    }
};

/** How much one filter lifts or cuts at one frequency, in dB. */
const sectionDb = (sec, hz, rate) =>
{
    const w = Math.tan (Math.PI * Math.min (hz, rate * 0.499) / rate) / sec.g;
    const dr = 1 - w * w, di = sec.k * w;
    const nr = sec.m0 * dr + sec.m2, ni = (sec.m0 * sec.k + sec.m1) * w;
    return 10 * Math.log10 (Math.max (1e-12, (nr * nr + ni * ni) / (dr * dr + di * di)));
};

/** The whole EQ at each of the frequencies given: what the curve shows. Also used by the demo. */
/** A rig or a saved picture from before B5 and B6 has no settings for them: they are flat there. */
const whole = (v) => { for (const [k, d] of [['b5f', 500], ['b5g', 0], ['b5q', 1], ['b6f', 4000], ['b6g', 0], ['b6q', 1]]) if (typeof v[k] !== 'number') v[k] = d; return v; };

GR.eqResponse = (v, freqs, rate) =>
{
    whole (v);
    const r = rate > 8000 ? rate : 96000;
    const secs = bands.map ((b) => section (b, v, r));
    return freqs.map ((hz) => secs.reduce ((sum, sec) => sum + sectionDb (sec, hz, r), 0));
};

// ---------------------------------------------------------------- the picture's own memory

const lowHz = 20, highHz = 20000, topDb = 18;       // the graph's edges: 20 Hz to 20 kHz, 18 dB up and down
const rtaTop = -6, rtaBottom = -90;                 // the live picture's own scale, top and bottom of the graph
const curveFreqs = Array.from ({ length: 241 }, (_, i) => lowHz * Math.pow (highHz / lowHz, i / 240));
// The live picture as drawn (kept here because the screen is built again after every touch): `body` is the filled
// shape, `line` the quick line over it, `peak` the highest the line has been lately; `slow` and `quick` are the rig's
// newest two pictures, which the three are moved towards about thirty times a second (see paintLive).
const shown = { key: '', body: [], line: [], peak: [], peakAt: [], slow: null, quick: null, at: 0 };
let asked = { key: '', at: 0 };
let painter = null, painting = 0, paintedAt = 0;    // the one graph now on screen, and its drawing loop

/** A smooth line through points [x, y, x, y, ...]: each corner is rounded off between the middles of its two sides. */
const smoothPath = (p) =>
{
    const n = p.length / 2;
    if (n < 2) return '';
    let d = 'M' + p[0].toFixed (1) + ' ' + p[1].toFixed (1);
    for (let i = 1; i < n - 1; i++)
        d += 'Q' + p[2 * i].toFixed (1) + ' ' + p[2 * i + 1].toFixed (1) + ' ' + ((p[2 * i] + p[2 * i + 2]) / 2).toFixed (1) + ' ' + ((p[2 * i + 1] + p[2 * i + 3]) / 2).toFixed (1);
    return d + 'L' + p[2 * n - 2].toFixed (1) + ' ' + p[2 * n - 1].toFixed (1);
};

/** The drawing loop: the rig's pictures come about sixteen times a second, the shapes on screen move about thirty
    times a second in between, so they glide and never step. It stops by itself when the graph has left the screen. */
const paintLoop = (t) =>
{
    painting = 0;
    if (! painter || ! painter.svg.isConnected) { painter = null; return; }
    if (t - paintedAt >= 30) { paintedAt = t; painter.paint (t); }
    painting = requestAnimationFrame (paintLoop);
};
let lastTap = { key: '', i: -1, at: 0 };          // kept here because the screen is built again after every touch

const hzText = (f) => f >= 10000 ? (f / 1000).toFixed (1) + ' kHz' : f >= 1000 ? (f / 1000).toFixed (2) + ' kHz' : Math.round (f) + ' Hz';
const dbText = (g) => (g > 0.04 ? '+' : '') + (Math.abs (g) < 0.05 ? '0.0' : g.toFixed (1)) + ' dB';

/** Asks the rig to look at this channel or output (and again every two seconds: the rig stops by itself when nobody asks). */
const ask = (rta, mode, now) =>
{
    const key = rta.where + rta.i + mode;
    if (asked.key === key && now - asked.at < 2000) return;
    asked = { key, at: now };
    GR.send (mode === 'off' ? { op: 'mix.rta', where: 'off' } : { op: 'mix.rta', where: rta.where, i: rta.i, before: mode === 'before' }, true);
};

// ---------------------------------------------------------------- the control

/** The EQ of one "mixeq" block. o.setOn and o.setParam send the changes (as GR.block's do);
    rta = { where: 'ch' or 'out', i } where the rig can show the live picture, or nothing. */
GR.eqCurve = (key, block, o, rta) =>
{
    const type = (GR.state.types || {})[block.type] || { params: [] };
    const facts = {};
    type.params.forEach ((p) => { facts[p.id] = p; });
    const v = whole (block.v);
    const rate = (GR.state.rig || {}).rate;
    const limit = (id, value) => facts[id] ? GR.clamp (value, facts[id].min, facts[id].max) : value;
    const isOff = (b) => (b.kind === 'lowcut' && v.lowcut <= 20.5) || (b.kind === 'highcut' && v.highcut >= 19950);

    GR.ui.eqBand = GR.ui.eqBand || {};
    let picked = GR.clamp (GR.ui.eqBand[key] === undefined ? 2 : GR.ui.eqBand[key], 0, bands.length - 1);
    const mode = rta ? GR.recall ('rta', 'after') : 'off';
    // Slow and fast together (Tom, 16 Dec 2026, the way the expensive EQ plug-ins draw theirs; until then two chips chose one):
    // the slow picture is a filled shape that fades towards the bottom, the quick one a thin bright line over it.
    // Peak adds a faint line that holds the highest the quick line has been for a moment, then falls.
    const peakOn = GR.recall ('rtaPeak', 'off') === 'on';

    // ---- the graph
    const svg = s ('svg', { class: 'eq-svg', role: 'img', 'aria-label': 'The EQ curve. Drag a point sideways for its frequency and up or down to boost or cut.' });
    const grid = s ('g', { class: 'eq-grid' }), fill = s ('path', { class: 'eq-fill' }), line = s ('path', { class: 'eq-line' }), dots = s ('g');
    // A dynamic band's reach (18 Dec 2026): a dashed line where the curve goes when every dynamic band has moved as far as its Range.
    const reach = s ('path', { class: 'eq-reach' });
    // Where the dynamic bands are right now (second round, 18 Dec 2026, Tom: "a visual line to show what it's doing, like a
    // typical dynamic EQ band on a plugin"): a bright line that leaves the curve as a band works and comes back as it lets go,
    // with the gap between the two shaded. The rig says how far each band has moved (live mix.dyn); the sums are the curve's own.
    const moveFill = s ('path', { class: 'eq-move-fill' }), moveLine = s ('path', { class: 'eq-move' });
    const dynAt = (o && o.dyn) || rta;
    const moved = { want: null, now: [0, 0, 0, 0, 0, 0], at: 0, drawn: false };
    // The live picture's four parts, behind the curve: the body (filled with a fade that is fixed to the graph, so loud is
    // bright and quiet is faint), its edge, the quick line and the peak line.
    const fade = s ('linearGradient', { id: 'eq-live-fade', gradientUnits: 'userSpaceOnUse', x1: 0, x2: 0, y1: 0, y2: 1 });
    [[0, 'a'], [0.55, 'b'], [1, 'c']].forEach (([at, name]) => fade.append (s ('stop', { offset: at, class: 'eq-live-stop-' + name })));
    const defs = s ('defs');
    defs.append (fade);
    const liveBody = s ('path', { class: 'eq-live-body', style: 'fill: url(#eq-live-fade)' }), liveEdge = s ('path', { class: 'eq-live-edge' }),
          liveQuick = s ('path', { class: 'eq-live-quick' }), livePeak = s ('path', { class: 'eq-live-peak' });
    const live = s ('g', { class: 'eq-live' });
    live.append (liveBody, liveEdge, livePeak, liveQuick);
    svg.append (defs, grid, live, fill, reach, moveFill, line, moveLine, dots);
    const readout = h ('div', { class: 'eq-readout' });

    // The three figures above the graph are buttons for the Adjust knob (Tom, 9 Dec 2026: Freq, Gain and Q must be in reach
    // without scrolling on the board's screen, where the sliders are below the graph): touch one, turn the knob. They only
    // hand the knob the slider of the same setting (knobKeys, filled where the sliders are made), so there is one way in.
    let knobKeys = {};
    const pick = (what, text) =>
    {
        const el = h ('span', { class: 'eq-pick' + (knobKeys[what] && GR.adj.key === knobKeys[what] ? ' adj-on' : ''), text });
        el.dataset.what = what;
        if (knobKeys[what]) el.dataset.adj = knobKeys[what];
        return el;
    };
    const lightReadout = () => readout.querySelectorAll ('.eq-pick').forEach ((el) =>
    {
        const k = knobKeys[el.dataset.what];
        if (k) el.dataset.adj = k;
        el.classList.toggle ('adj-on', !! k && GR.adj.key === k);
    });
    readout.addEventListener ('pointerdown', (ev) =>
    {
        const el = ev.target.closest ? ev.target.closest ('.eq-pick') : null;
        const k = el && knobKeys[el.dataset.what];
        if (! k) return;
        GR.ui.eqAdjWhat = el.dataset.what;
        GR.pickAdjust (k);
        lightReadout();
    });
    const box = h ('div', { class: 'eq-box' + (block.on ? '' : ' off') }, svg);

    let W = 600, H = 280;
    const pad = { l: 16, r: 16, t: 14, b: 22 };
    const xOf = (hz) => pad.l + Math.log (hz / lowHz) / Math.log (highHz / lowHz) * (W - pad.l - pad.r);
    const hzOf = (x) => lowHz * Math.pow (highHz / lowHz, GR.clamp ((x - pad.l) / (W - pad.l - pad.r), 0, 1));
    const yOf = (db) => pad.t + (topDb - GR.clamp (db, -topDb, topDb)) / (2 * topDb) * (H - pad.t - pad.b);
    const dbOf = (y) => topDb - GR.clamp ((y - pad.t) / (H - pad.t - pad.b), 0, 1) * 2 * topDb;
    // The two cuts have no boost or cut of their own, so their points sit on a row of their own, clear of the bands on the middle line.
    const yLive = (db) => pad.t + GR.clamp ((rtaTop - db) / (rtaTop - rtaBottom), 0, 1) * (H - pad.t - pad.b);
    const cutRow = -12;
    const place = (b) => ({ x: xOf (GR.clamp (v[b.f], lowHz, highHz)), y: yOf (b.g ? v[b.g] : cutRow) });

    const dotEls = bands.map ((b, i) =>
    {
        const g = s ('g', { class: 'eq-dot' });
        const c = s ('circle', { r: 13, fill: b.colour });
        const t = s ('text', { 'text-anchor': 'middle', dy: '0.36em' });
        t.textContent = b.mark;
        g.append (c, t);
        dots.append (g);
        return g;
    });

    const rangeOf = (b) => b.kind === 'bell' && typeof v[b.id + 'rng'] === 'number' ? v[b.id + 'rng'] : 0;     // a dynamic band's Range, 0 = a plain band
    const chipEls = bands.map ((x, i) => h ('button', { class: 'chip' + (isOff (x) || (x.g && Math.abs (v[x.g]) < 0.05 && ! rangeOf (x)) ? ' dim' : '') + (rangeOf (x) ? ' eq-dyn' : ''),
        onclick: () => { GR.ui.eqBand[key] = i; GR.render(); } },
        h ('span', { class: 'eq-chip' }, h ('i', { style: { background: x.colour } }), x.name + (rangeOf (x) ? ' D' : ''))));

    const drawGrid = () =>
    {
        grid.replaceChildren();
        [50, 100, 200, 500, 1000, 2000, 5000, 10000].forEach ((f) =>
        {
            grid.append (s ('line', { x1: xOf (f), x2: xOf (f), y1: pad.t, y2: H - pad.b }));
            if (W < 430 && ! [100, 1000, 10000].includes (f)) return;      // a narrow phone has room for three numbers
            const t = s ('text', { x: xOf (f), y: H - 6, 'text-anchor': 'middle' });
            t.textContent = f >= 1000 ? (f / 1000) + 'k' : f;
            grid.append (t);
        });
        [-12, -6, 0, 6, 12].forEach ((g) =>
        {
            grid.append (s ('line', { x1: pad.l, x2: W - pad.r, y1: yOf (g), y2: yOf (g), class: g === 0 ? 'zero' : '' }));
            const t = s ('text', { x: pad.l + 3, y: yOf (g) - 3 });
            t.textContent = g > 0 ? '+' + g : g;
            grid.append (t);
        });
        // The live picture's own scale down the right side, only while it is showing: how loud, in dB below full level.
        if (mode !== 'off')
            [-20, -40, -60, -80].forEach ((db) =>
            {
                const t = s ('text', { x: W - pad.r - 3, y: yLive (db) + 4, 'text-anchor': 'end', class: 'eq-live-scale' });
                t.textContent = db;
                grid.append (t);
            });
        fade.setAttribute ('y1', pad.t);
        fade.setAttribute ('y2', H - pad.b);
    };

    const draw = () =>
    {
        const db = GR.eqResponse (v, curveFreqs, rate);
        const d = db.map ((g, i) => (i ? 'L' : 'M') + xOf (curveFreqs[i]).toFixed (1) + ' ' + yOf (g).toFixed (1)).join ('');
        line.setAttribute ('d', d);
        fill.setAttribute ('d', d + 'L' + xOf (highHz).toFixed (1) + ' ' + yOf (0).toFixed (1) + 'L' + xOf (lowHz).toFixed (1) + ' ' + yOf (0).toFixed (1) + 'Z');

        // Where the dynamic bands can take the curve (each at its Gain + Range): drawn only while one has a Range.
        if (bands.some (rangeOf))
        {
            const far = Object.assign ({}, v);
            bands.forEach ((b) => { if (rangeOf (b)) far[b.g] = GR.clamp (v[b.g] + rangeOf (b), -30, 30); });
            const r = GR.eqResponse (far, curveFreqs, rate);
            reach.setAttribute ('d', r.map ((g, i) => (i ? 'L' : 'M') + xOf (curveFreqs[i]).toFixed (1) + ' ' + yOf (g).toFixed (1)).join (''));
        }
        else
            reach.setAttribute ('d', '');

        bands.forEach ((b, i) =>
        {
            const p = place (b);
            dotEls[i].setAttribute ('transform', 'translate(' + p.x.toFixed (1) + ' ' + p.y.toFixed (1) + ')');
            dotEls[i].setAttribute ('class', 'eq-dot' + (i === picked ? ' on' : '') + (isOff (b) ? ' idle' : ''));
            dotEls[i].firstChild.setAttribute ('r', i === picked ? 16 : 13);
        });

        dots.append (dotEls[picked]);       // the picked point is drawn last, on top
        chipEls.forEach ((c, i) => c.classList.toggle ('on', i === picked));

        const b = bands[picked];
        // (replaceChildren writes a left-out one as the word "null": a shelf, which has no Q, showed it until 14 Dec 2026)
        readout.replaceChildren (...[
            h ('i', { style: { background: b.colour } }), h ('b', { text: b.name }),
            pick ('f', isOff (b) ? 'off' : hzText (v[b.f])),
            b.g ? pick ('g', dbText (v[b.g])) : null,
            b.q ? pick ('q', 'Q ' + Number (v[b.q]).toFixed (2)) : null].filter (Boolean));
    };

    const size = () =>
    {
        const r = box.getBoundingClientRect();
        if (r.width < 40 || r.height < 40) return;
        W = r.width; H = r.height;
        svg.setAttribute ('viewBox', '0 0 ' + W.toFixed (0) + ' ' + H.toFixed (0));
        drawGrid();
        draw();
    };

    svg.setAttribute ('viewBox', '0 0 ' + W + ' ' + H);
    drawGrid();
    draw();
    if (window.ResizeObserver) new ResizeObserver (size).observe (box);

    const set = (id, value) => { v[id] = value; o.setParam (id, value); };
    const tidyHz = (f) => f >= 1000 ? Math.round (f / 10) * 10 : Math.round (f);

    // ---- dragging: a touch near a point takes hold of it. A finger put down away from every point scrolls the page up
    // and down (Tom, 19 Dec 2026: on his phone on its side the graph filled the screen, so nothing could be scrolled);
    // the graph is `touch-action: pan-y` and a touch that lands on a point, or a second finger, stops the scroll here.
    let hold = null;

    const nearest = (x, y) =>
    {
        let best = -1, bestD = 40;
        bands.forEach ((b, i) =>
        {
            const p = place (b);
            const d = Math.hypot (p.x - x, p.y - y) - (i === picked ? 6 : 0);      // the picked point wins a near tie
            if (d < bestD) { bestD = d; best = i; }
        });
        return best;
    };

    const where = (ev) => { const r = svg.getBoundingClientRect(); return { x: (ev.clientX - r.left) / r.width * W, y: (ev.clientY - r.top) / r.height * H }; };

    // Two fingers on the graph set the width of the picked point: apart is wider, together is
    // narrower, as on the Wing. The first finger may be holding the point or be anywhere.
    const fingers = new Map();
    let pinch = null, busy = false;

    const begin = () =>
    {
        if (busy) return;
        busy = true;
        GR.dragging++;
        box.classList.add ('moving');
    };

    const spread = () => { const [a, b] = [...fingers.values()]; return Math.hypot (a.x - b.x, a.y - b.y); };

    svg.addEventListener ('touchstart', (ev) =>
    {
        const r = svg.getBoundingClientRect();
        const onPoint = (t) => nearest ((t.clientX - r.left) / r.width * W, (t.clientY - r.top) / r.height * H) >= 0;
        if (busy || ev.touches.length > 1 || [...ev.changedTouches].some (onPoint)) ev.preventDefault();
    }, { passive: false });

    svg.addEventListener ('pointerdown', (ev) =>
    {
        fingers.set (ev.pointerId, { x: ev.clientX, y: ev.clientY });

        if (fingers.size === 2 && bands[picked].q && spread() >= 20)
        {
            ev.preventDefault();
            svg.setPointerCapture (ev.pointerId);
            pinch = { start: spread(), q: Number (v[bands[picked].q]) };
            if (hold) hold.pinched = hold.moved = true;
            begin();
            return;
        }

        if (fingers.size !== 1) return;
        const at = where (ev), i = nearest (at.x, at.y);
        if (i < 0) return;
        ev.preventDefault();
        svg.setPointerCapture (ev.pointerId);
        const p = place (bands[i]);
        hold = { i, id: ev.pointerId, dx: p.x - at.x, dy: p.y - at.y, x: ev.clientX, y: ev.clientY, moved: false, pinched: false };
        picked = i;
        GR.ui.eqBand[key] = i;
        begin();
        draw();
    });

    svg.addEventListener ('pointermove', (ev) =>
    {
        if (fingers.has (ev.pointerId)) fingers.set (ev.pointerId, { x: ev.clientX, y: ev.clientY });

        if (pinch && fingers.size === 2)
        {
            const b = bands[picked];
            set (b.q, Math.round (limit (b.q, pinch.q * pinch.start / Math.max (10, spread())) * 100) / 100);
            draw();
            return;
        }

        if (! hold || hold.pinched || ev.pointerId !== hold.id) return;
        if (! hold.moved && Math.hypot (ev.clientX - hold.x, ev.clientY - hold.y) < 5) return;
        hold.moved = true;
        const b = bands[hold.i], at = where (ev);
        set (b.f, limit (b.f, tidyHz (hzOf (at.x + hold.dx))));
        if (b.g) set (b.g, limit (b.g, Math.round (dbOf (at.y + hold.dy) * 10) / 10));
        draw();
    });

    const release = (ev) =>
    {
        fingers.delete (ev.pointerId);
        if (fingers.size < 2) pinch = null;
        if (fingers.size > 0 || ! busy) return;       // the other finger of a pinch is still down

        const was = hold;
        hold = null;
        busy = false;
        GR.dragging = Math.max (0, GR.dragging - 1);
        box.classList.remove ('moving');

        // Two taps on a point put it back: a band to no boost or cut, a cut to off.
        const now = Date.now();
        if (was && ! was.moved && ev.type === 'pointerup' && lastTap.key === key && lastTap.i === was.i && now - lastTap.at < 400)
        {
            const b = bands[was.i];
            if (b.g) set (b.g, 0); else set (b.f, b.kind === 'lowcut' ? 20 : 20000);
            lastTap = { key: '', i: -1, at: 0 };
        }
        else
            lastTap = ! was || was.moved ? { key: '', i: -1, at: 0 } : { key, i: was.i, at: now };

        // One finger and the Adjust knob (Tom, 9 Dec 2026: the board's own screen may take one finger only): touching a point
        // hands its Q to the knob, so drag the point for Freq and Gain, then turn Adjust for its width.
        if (was) GR.ui.eqAdjQ = key;
        GR.render();
    };

    svg.addEventListener ('pointerup', release);
    svg.addEventListener ('pointercancel', release);

    // A mouse wheel (or two fingers on a trackpad) over the graph sets the picked band's width.
    let wheelDone = 0;
    svg.addEventListener ('wheel', (ev) =>
    {
        const b = bands[picked];
        if (! b.q) return;
        ev.preventDefault();
        set (b.q, Math.round (limit (b.q, v[b.q] * Math.pow (1.12, ev.deltaY < 0 ? 1 : -1)) * 100) / 100);
        draw();
        clearTimeout (wheelDone);
        wheelDone = setTimeout (() => GR.render(), 400);
    }, { passive: false });

    // ---- the live picture
    const clearLive = () => { [liveBody, liveEdge, liveQuick, livePeak].forEach ((el) => el.setAttribute ('d', '')); };

    /** Moves the shapes towards the rig's newest pictures and draws them (the drawing loop calls this). */
    const paintLive = (t) =>
    {
        const slow = shown.slow, quick = shown.quick;
        if (! slow) { clearLive(); return; }

        const n = slow.length, secs = Math.min (0.25, Math.max (0, (t - shown.at) / 1000));
        shown.at = t;

        if (shown.body.length !== n)
        {
            shown.body = slow.slice(); shown.line = quick.slice(); shown.peak = quick.slice();
            shown.peakAt = slow.map (() => t);
        }

        // The body settles: up over about a tenth of a second (so one sharp hit barely lifts it), down at 30 dB a second.
        // The line is at the sound's heels: up almost at once, down at 90 dB a second.
        // The peak line holds a second and a half, then falls at 20 dB a second.
        const rise = 1 - Math.exp (-secs / 0.11), jump = 1 - Math.exp (-secs / 0.025);
        for (let i = 0; i < n; i++)
        {
            const b = shown.body[i], l = shown.line[i];
            shown.body[i] = slow[i] > b ? b + (slow[i] - b) * rise : Math.max (slow[i], b - 30 * secs);
            shown.line[i] = quick[i] > l ? l + (quick[i] - l) * jump : Math.max (quick[i], l - 90 * secs);
            if (shown.line[i] >= shown.peak[i]) { shown.peak[i] = shown.line[i]; shown.peakAt[i] = t; }
            else if (t - shown.peakAt[i] > 1500) shown.peak[i] = Math.max (shown.line[i], shown.peak[i] - 20 * secs);
        }

        // On a narrow graph (an upright phone) the points are closer than the screen can show: neighbours are drawn as one
        // point at their highest, so the line stays a line and not a scribble. A wide graph draws every point.
        const per = shown.per, low = shown.low;
        const apart = (W - pad.l - pad.r) / (Math.log2 (highHz / lowHz) * per);
        const group = Math.max (1, Math.ceil (2.4 / apart));
        const trace = (db) =>
        {
            const p = [];
            for (let i = 0; i < n; i += group)
            {
                let top = db[i];
                for (let j = i + 1; j < Math.min (n, i + group); j++) top = Math.max (top, db[j]);
                const hz = low * Math.pow (2, Math.min (n - 1, i + (group - 1) / 2) / per);
                if (hz < lowHz * 0.99 || hz > highHz * 1.02) continue;
                p.push (xOf (Math.min (hz, highHz)), yLive (top));
            }
            return smoothPath (p);
        };

        const edge = trace (shown.body);
        liveEdge.setAttribute ('d', edge);
        liveBody.setAttribute ('d', edge ? edge + 'L' + xOf (highHz).toFixed (1) + ' ' + (H - pad.b) + 'L' + xOf (lowHz).toFixed (1) + ' ' + (H - pad.b) + 'Z' : '');
        liveQuick.setAttribute ('d', trace (shown.line));
        livePeak.setAttribute ('d', peakOn ? trace (shown.peak) : '');
    };

    /** The dynamic bands' moving line: glides towards the rig's newest figures and draws the curve as it stands this moment. */
    const paintMove = (t) =>
    {
        const secs = Math.min (0.25, Math.max (0, (t - moved.at) / 1000));
        moved.at = t;
        const want = moved.want || [0, 0, 0, 0, 0, 0];
        const ease = 1 - Math.exp (-secs / 0.035);
        let any = false;
        const far = Object.assign ({}, v);
        let bell = 0;

        bands.forEach ((b) =>
        {
            if (b.kind !== 'bell') return;
            const k = bell++;
            const to = rangeOf (b) ? (want[k] || 0) : 0;
            moved.now[k] += (to - moved.now[k]) * ease;
            if (Math.abs (moved.now[k]) < 0.05 && ! to) moved.now[k] = 0;
            if (Math.abs (moved.now[k]) >= 0.05) { any = true; far[b.g] = GR.clamp (v[b.g] + moved.now[k], -30, 30); }
        });

        if (! any)
        {
            if (moved.drawn) { moveLine.setAttribute ('d', ''); moveFill.setAttribute ('d', ''); moved.drawn = false; }
            return;
        }

        const still = GR.eqResponse (v, curveFreqs, rate), r = GR.eqResponse (far, curveFreqs, rate);
        const pt = (g, i) => xOf (curveFreqs[i]).toFixed (1) + ' ' + yOf (g).toFixed (1);
        // Only where the two curves part: the amber line is drawn over the stretch a band has moved, not over the whole EQ.
        let d = '', shade = '', from = -1;
        const close = (to) =>
        {
            let back = '';
            for (let i = to; i >= from; i--) back += 'L' + pt (still[i], i);
            let along = '';
            for (let i = from; i <= to; i++) along += (i === from ? 'M' : 'L') + pt (r[i], i);
            d += along;
            shade += along + back + 'Z';
            from = -1;
        };
        for (let i = 0; i < r.length; i++)
        {
            const apart = Math.abs (r[i] - still[i]) > 0.08;
            if (apart && from < 0) from = Math.max (0, i - 1);
            if (! apart && from >= 0) close (i);
        }
        if (from >= 0) close (r.length - 1);
        moveLine.setAttribute ('d', d);
        moveFill.setAttribute ('d', shade);
        moved.drawn = true;
    };

    const paintAll = (t) => { if (rta) paintLive (t); if (dynAt) paintMove (t); };
    const startPainting = () =>
    {
        painter = { svg, paint: paintAll };
        if (! painting) painting = requestAnimationFrame (paintLoop);
    };

    /** The rig's news: asks it to keep looking, and takes in its two pictures and how far the dynamic bands have moved. */
    const drawLive = (l) =>
    {
        if (dynAt && bands.some (rangeOf))
        {
            const all = (l && l.mix && l.mix.dyn) || [];
            const mine = all.find ((d) => d.w === dynAt.where && d.i === dynAt.i);
            moved.want = mine ? mine.db : null;
            GR.liveQuickUntil = performance.now() + 600;         // the news more often while a dynamic band is on the screen
            startPainting();
        }
        else
            moved.want = null;

        if (! rta) return;
        ask (rta, mode, Date.now());
        if (mode !== 'off') GR.liveQuickUntil = performance.now() + 600;       // the page's own loop asks for the news more often meanwhile
        const r = l && l.rta;

        if (mode === 'off' || ! r || r.where !== rta.where || r.i !== rta.i || ! r.db || ! r.db.length)
        {
            shown.slow = shown.quick = null;
            clearLive();
            return;
        }

        const k = rta.where + rta.i + mode;
        if (shown.key !== k || shown.body.length !== r.db.length) { shown.key = k; shown.body = []; shown.at = performance.now(); }

        shown.slow = r.db;
        shown.quick = r.quick && r.quick.length === r.db.length ? r.quick : r.db;      // a rig from before 16 Dec 2026 sends one picture
        shown.per = r.perOctave || 6;
        shown.low = r.lowHz || 20;

        startPainting();
    };

    if (rta || dynAt) { GR.onLive = drawLive; drawLive (GR.live); }

    // ---- under the graph: the picked band, big enough for a finger
    const b = bands[picked];
    // The picked band's settings are knobs (Tom, 19 Dec 2026: "knobs would probably be easier to use and navigate than sliders
    // on a touch screen"): drag up or right to turn up, two quick taps put one back, the Adjust knob turns the one it has.
    // A row of knobs is far shorter than a stack of sliders, so a phone on its side sees them all without scrolling.
    const slider = (id, label) => facts[id] ? GR.gearKnob (Object.assign ({}, facts[id], { label }), v[id] !== undefined ? v[id] : facts[id].def, (value, done) =>
    {
        set (id, value);
        draw();
        if (done && ! GR.dragging) GR.render();
    }, { size: 'M', style: 'black', cls: 'eq-knob', marks: [0, 1].map ((f) => { const x = f ? facts[id].max : facts[id].min; return { f, t: x >= 1000 ? (x / 1000) + 'k' : String (Math.round (x * 100) / 100) }; }) }) : null;

    const flat = () => GR.ask ('Flatten the EQ? Gains to 0 dB, HPF and LPF off.', 'Flat', () =>
    {
        bands.forEach ((x) => { if (x.g) set (x.g, 0); else set (x.f, x.kind === 'lowcut' ? 20 : 20000); });
        GR.render();
    });

    const liveWords = { ch: { before: 'Pre', after: 'Post' }, out: { before: 'Pre', after: 'Post' } };

    // The three sliders of the picked band. After a point was touched the Adjust knob is handed one of them: its Q at first
    // (a cut has none: its Freq), and after Tom touched Gain or Freq here, that one for every point he touches next
    // (Tom, 9 Dec 2026: "touch the EQ point and then use the adjust knob to turn the gain up and down").
    const freqEl = slider (b.f, 'Freq'), gainEl = b.g ? slider (b.g, 'Gain') : null, qEl = b.q ? slider (b.q, 'Q') : null;
    // A bell's dynamics (18 Dec 2026): Range 0 is a plain band. Its own Att, Rel and Ratio show once it has a Range (Tom: per band).
    // A rig from before has none of these settings, and then none is drawn.
    const dynEls = b.kind === 'bell' ? [slider (b.id + 'thr', 'Thresh'), slider (b.id + 'rng', 'Range')].filter (Boolean) : [];
    const dynAll = rangeOf (b) ? [slider (b.id + 'atk', 'Att'), slider (b.id + 'rel', 'Rel'), slider (b.id + 'rat', 'Ratio')].filter (Boolean) : [];
    const knobHas = { f: freqEl, g: gainEl, q: qEl };

    Object.keys (knobHas).forEach ((what) =>
    {
        if (! knobHas[what]) return;
        knobKeys[what] = knobHas[what].dataset.adj;
        knobHas[what].addEventListener ('pointerdown', () => { GR.ui.eqAdjWhat = what; setTimeout (lightReadout, 0); }, true);
    });
    lightReadout();

    if (GR.ui.eqAdjQ === key)
    {
        GR.ui.eqAdjQ = null;
        const el = knobHas[GR.ui.eqAdjWhat || 'q'] || qEl || freqEl;
        if (el && el.dataset.adj) setTimeout (() => { if (el.isConnected) { GR.pickAdjust (el.dataset.adj); lightReadout(); } }, 0);
    }

    // Full: the same EQ popped out to fill the whole screen (Tom, 3 Dec 2026: walking the room at soundcheck
    // with the tablet). Same control, same orders, only bigger; Close or Escape puts it back in its page.
    const full = GR.ui.eqFull === key;
    const setFull = (on) => { GR.ui.eqFull = on ? key : null; GR.render(); };

    // Both keep their place when the screen is built again (the full EQ scrolls inside itself, not the page: Tom, 19 Dec 2026,
    // its column jumped back to the top at every news from the rig).
    const sideless = ! dynEls.length && ! rta;
    // Trial M2 (UI sweep, 1 Jan 2027): in its page (not full screen) the RTA chips go up into the head row and the Dyn knobs onto
    // the Freq / Gain / Q row, so the curve has the rest of the screen and the board needs no scroll. Full screen is as it was.
    const dynEl = dynEls.length ? h ('div', { class: 'eq-band eq-dyn-band' }, h ('span', { class: 'hint', text: 'Dyn' }), ...dynEls, ...dynAll) : null;
    const rtaEl = rta ? h ('div', { class: 'eq-rta' },
        h ('span', { class: 'hint', text: 'RTA' }),
        GR.chips ([{ id: 'off', label: 'Off' }, { id: 'before', label: liveWords[rta.where].before }, { id: 'after', label: liveWords[rta.where].after }], mode,
            (m) => { GR.remember ('rta', m); asked = { key: '', at: 0 }; GR.render(); }),
        mode !== 'off' ? h ('button', { class: 'chip' + (peakOn ? ' on' : ''), 'aria-pressed': peakOn ? 'true' : 'false',
            onclick: () => { GR.remember ('rtaPeak', peakOn ? 'off' : 'on'); GR.render(); } }, 'Peak') : null,
        ! GR.state.mixer.on ? h ('p', { class: 'hint', text: 'Mixer off: no signal.' }) : null) : null;
    // Only the Mixer's pages, and only with the screens' buttons down the left (the board, a tablet on its side): the Record
    // screen's EQ, phones and an upright tablet keep their layout.
    const up = ! full && GR.ui.tab === 'mixer' && document.documentElement.classList.contains ('rail');
    return h ('div', { class: 'eq-wrap' + (full ? ' eq-full' : '') + (sideless ? ' sideless' : ''), 'data-eq': key, 'data-keep-scroll': 'eq-wrap ' + key },
        h ('div', { class: 'row between wrap eq-head' },
            full && o.name ? h ('b', { class: 'eq-title', text: o.name + ' EQ' }) : null,
            h ('label', { class: 'inline' }, block.on ? 'EQ on' : 'EQ off', GR.toggle (block.on, (on) => { block.on = on; o.setOn (on); GR.render(); }, 'EQ')),
            // The band buttons sit up here, between EQ on and Flat / Full (Tom, 14 Dec 2026: saves the board's screen a scroll).
            // Where they do not fit beside them (a phone, an upright tablet) they take a line of their own under them.
            h ('div', { class: 'chips eq-bands' }, chipEls),
            up ? rtaEl : null,
            h ('span', { class: 'row eq-acts' },
                h ('button', { class: 'btn', onclick: flat }, 'Flat'),
                h ('button', { class: 'btn eq-pop' + (full ? ' on' : ''), 'aria-label': full ? 'Close the full screen EQ' : 'Show this EQ full screen', onclick: () => setFull (! full) }, full ? 'Close' : 'Full'))),
        // The picked band's Freq, Gain and Q knobs sit above the graph (Tom, 21 Dec 2026: the Freq / Gain / Q buttons that
        // were here overlapped the graph, and with knobs they are not needed: touch a knob and the Adjust knob has it). The
        // knobs are in reach without scrolling on the board's screen, and the band's EQ sits apart from its dynamics below.
        h ('div', { class: 'eq-band eq-top' + (up ? ' eq-top-dyn' : '') }, freqEl, gainEl, qEl, up ? dynEl : null),
        box,
        up ? null : h ('div', { class: 'eq-side', 'data-keep-scroll': 'eq-side ' + key }, dynEl, rtaEl));
};

// Escape closes a full screen EQ, as Close does.
window.addEventListener ('keydown', (ev) =>
{
    if (ev.key !== 'Escape' || ! GR.ui || ! GR.ui.eqFull) return;
    GR.ui.eqFull = null;
    GR.render();
});
})();
