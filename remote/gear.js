/* The remote screen: each effect drawn like the gear it copies (docs/remote.md, "The gear faces").

   Tom, 27 Nov 2026, on the 1176 style sample: "Brilliant, I love it." Tom, 2 Dec 2026: "As close as we
   can to the original look ... without disrupting the layout to a point where it is less useful." Where
   an effect copies no one unit, it borrows the look of well-known gear with the same controls.

   How it works: GR.block (core.js) draws an effect's settings as sliders. This file wraps it: for a type
   in FACES it swaps the sliders for a faceplate whose knobs, switches and windows send exactly the same
   settings through the same doors (o.setParam, o.setOn). Nothing about the sound changes. A face can be
   turned back into sliders per effect type ("Sliders" at the foot of the face), remembered on that device.

   The rules: no maker's names or logos on a face (the repository is public), only generic words; short
   labels a sound desk would use (docs/labels.md); every control answers the Adjust knob (GR.adjustable);
   knobs turn by dragging up or right, and two quick taps put one back where it starts. VU needles read
   the engine's own meters (live "fxm" for an effect in a chain, live "mix.gr" for a mixer channel);
   in the demo, which has no sound, they follow a pretend signal. The needles are drawn in the browser,
   one turn per screen frame and only while one is showing: the rig does no extra work for them. */

'use strict';

(() =>
{
const h = GR.h, clamp = GR.clamp;

const svg = (tag, attrs, ...kids) =>
{
    const e = document.createElementNS ('http://www.w3.org/2000/svg', tag);
    Object.keys (attrs || {}).forEach ((k) => e.setAttribute (k, attrs[k]));
    kids.flat (Infinity).forEach ((k) => { if (k) e.append (k); });
    return e;
};
const svgText = (attrs, text) => Object.assign (svg ('text', attrs), { textContent: text });

// ---------------------------------------------------------------- numbers

const isLog = (p) => p.min > 0 && p.max / p.min >= 20;
const toFrac = (p, v) => { v = clamp (v, p.min, p.max); return isLog (p) ? Math.log (v / p.min) / Math.log (p.max / p.min) : (v - p.min) / ((p.max - p.min) || 1); };
const fromFrac = (p, f) => isLog (p) ? p.min * Math.pow (p.max / p.min, clamp (f, 0, 1)) : p.min + (p.max - p.min) * clamp (f, 0, 1);
const tidy = (p, v) =>
{
    const span = p.max - p.min;
    if (isLog (p)) { const m = v >= 1000 ? 10 : v >= 100 ? 1 : v >= 10 ? 10 : 100; return v >= 1000 ? Math.round (v / m) * m : Math.round (v * (v >= 100 ? 1 : m)) / (v >= 100 ? 1 : m); }
    const m = span > 200 ? 1 : span > 20 ? 10 : 100;
    return Math.round (v * m) / m;
};
const shortHz = (v) => v >= 1000 ? (Math.round (v / 100) / 10).toString().replace (/\.0$/, '') + 'k' : String (Math.round (v));
const valueText = (p, v) =>
{
    if (p.kind === 'choice' && p.choices) return p.choices[Math.round (v)] || String (v);
    if (p.kind === 'toggle') return v >= 0.5 ? 'On' : 'Off';
    if (p.unit === 'Hz') return shortHz (v) + ' Hz';
    const span = p.max - p.min, digits = span > 200 ? 0 : span > 20 ? 1 : span > 2 ? 1 : 2;
    return (p.unit === 'dB' && v > 0.04 ? '+' : '') + Number (v).toFixed (digits) + (p.unit ? (p.unit === '%' ? '' : ' ') + p.unit : '');
};

/** The figures printed round a knob, as [{ f: 0..1, t: text }], unless the face gives its own. */
const autoMarks = (p, style, size) =>
{
    if (style === 'skirt') return Array.from ({ length: 10 }, (x, i) => ({ f: i / 9, t: String (i + 1) }));
    const at = (vals, fmt) => vals.map ((v) => ({ f: toFrac (p, v), t: fmt ? fmt (v) : String (v) }));
    if (size === 'S') return [];
    if (p.min === 0 && p.max === 10) return at (size === 'L' ? [0, 2, 4, 6, 8, 10] : [0, 5, 10]);
    if (p.min === 0 && p.max === 1) return at ([0, 5, 10].map ((x) => x / 10), (v) => String (v * 10));
    if (p.unit === '%') return at ([0, 50, 100]);
    if (p.unit === 'dB' && p.min < 0 && p.max > 0) return at ([p.min, 0, p.max], (v) => (v > 0 ? '+' : '') + v);
    if (isLog (p)) return at ([p.min, Math.sqrt (p.min * p.max), p.max].map ((v) => tidy (p, v)), (v) => p.unit === 'Hz' ? shortHz (v) : String (Math.round (v)));
    return at ([p.min, p.max], (v) => String (Math.round (v * 10) / 10));
};

// ---------------------------------------------------------------- a knob that turns by dragging

const SWEEP = 150;    // degrees each side of straight up, as on most pots

/** A knob. p is the setting as the rig describes it; o: { name, size 'L' | 'M' | 'S', style, marks }. */
const knob = (p, value, change, o) =>
{
    const size = o.size || 'M', style = o.style || 'black';
    const marks = o.marks ? o.marks.map ((m) => typeof m === 'number' ? { f: toFrac (p, m), t: String (m) } : m) : autoMarks (p, style, size);
    const fontUnits = { L: 9.5, M: 11.5, S: 14 }[size];
    let v = clamp (value, p.min, p.max);

    const turn = h ('div', { class: 'gk-turn gk-' + style });
    const val = h ('div', { class: 'gk-val' });
    const ticks = svg ('svg', { viewBox: '0 0 100 100', 'aria-hidden': 'true' },
        (style === 'skirt' ? [] : Array.from ({ length: 11 }, (x, i) => i / 10)).map ((f) =>
        {
            const a = (-SWEEP + 2 * SWEEP * f) * Math.PI / 180;
            return svg ('line', { class: 'gk-tick', x1: 50 + 35 * Math.sin (a), y1: 50 - 35 * Math.cos (a), x2: 50 + 38.5 * Math.sin (a), y2: 50 - 38.5 * Math.cos (a) });
        }),
        marks.map ((m) =>
        {
            const a = (-SWEEP + 2 * SWEEP * m.f) * Math.PI / 180, r = style === 'skirt' ? 43 : 47;
            return svgText ({ class: 'gk-mark', x: 50 + r * Math.sin (a), y: 50 - r * Math.cos (a), style: 'font-size:' + fontUnits + 'px' }, m.t);
        }));

    const dial = h ('div', { class: 'gk-dial', tabindex: '0', role: 'slider', 'aria-label': o.name || p.label }, ticks, turn);
    const place = () =>
    {
        turn.style.transform = 'rotate(' + (-SWEEP + 2 * SWEEP * toFrac (p, v)).toFixed (1) + 'deg)';
        val.textContent = valueText (p, v);
        dial.setAttribute ('aria-valuetext', valueText (p, v));
    };
    place();

    let from = null, lastTap = 0;
    dial.addEventListener ('pointerdown', (ev) =>
    {
        dial.setPointerCapture (ev.pointerId);
        from = { x: ev.clientX, y: ev.clientY, f: toFrac (p, v), moved: false };
        GR.dragging++;
        dial.classList.add ('moving');
        ev.preventDefault();
    });
    dial.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        const d = (from.y - ev.clientY) + (ev.clientX - from.x);     // up or right turns it up
        if (! from.moved && Math.abs (d) < 4) return;
        from.moved = true;
        v = tidy (p, fromFrac (p, from.f + d / 240));                // 240 points of finger for the whole turn
        place();
        change (v, false);
    });
    const end = () =>
    {
        if (! from) return;
        const moved = from.moved;
        from = null;
        if (GR.dragging > 0) GR.dragging--;
        dial.classList.remove ('moving');
        if (moved) { change (v, true); return; }
        const t = Date.now();
        if (t - lastTap < 380) { v = p.def; place(); change (v, true); }     // two quick taps: back to where it starts
        lastTap = t;
    };
    dial.addEventListener ('pointerup', end);
    dial.addEventListener ('pointercancel', end);

    const el = h ('div', { class: 'gk gk-size-' + size + (o.cls ? ' ' + o.cls : '') }, h ('div', { class: 'gk-cap', text: o.name || p.label }), dial, val);

    // The Adjust knob (ENC 6) and the arrow keys: 2% of the turn a click, 0.4% when fine.
    return GR.adjustable (el, o.name || p.label, {
        text: () => valueText (p, v),
        step: (dir, fine) =>
        {
            let f = toFrac (p, v), nv = v;
            for (let i = 0; i < 40 && nv === v; ++i) { f = clamp (f + dir * (fine ? 0.004 : 0.02), 0, 1); nv = tidy (p, fromFrac (p, f)); if (f <= 0 || f >= 1) break; }
            if (nv === v) return;
            v = nv; place(); change (v, false);
            GR.adjustDone (() => change (v, true));
        } });
};

// ---------------------------------------------------------------- switches, buttons and windows

/** A row of push buttons, one lit (a ratio row, a speed switch). */
const buttons = (p, value, change, o) =>
{
    const now = Math.round (value);
    const label = (c) => o.short ? o.short (c) : c.replace (/:.*$/, '');
    const el = h ('div', { class: 'gb' + (o.cls ? ' ' + o.cls : '') }, h ('div', { class: 'gk-cap', text: o.name || p.label }),
        h ('div', { class: 'gb-row' }, p.choices.map ((c, i) => h ('button', { class: 'gb-btn' + (i === now ? ' in' : ''), 'aria-pressed': i === now ? 'true' : 'false',
            onclick: () => change (i, true) }, label (c)))));
    return GR.adjustable (el, o.name || p.label, {
        text: () => p.choices[Math.round (value)] || '',
        step: (dir) => { const v = clamp (Math.round (value) + dir, 0, p.choices.length - 1); if (v !== Math.round (value)) { value = v; change (v, true); } } });
};

/** A bat-handle toggle switch with a word at each end (a mode switch, a phase switch). */
const toggle = (p, value, change, o) =>
{
    const on = Math.round (value) >= 1;
    const ends = o.ends || (p.choices ? [p.choices[0], p.choices[1]] : ['Off', 'On']).map ((c) => c.replace (/:.*$/, ''));
    const flip = () => change (on ? 0 : 1, true);
    const el = h ('div', { class: 'gt' + (o.cls ? ' ' + o.cls : '') }, h ('div', { class: 'gk-cap', text: o.name || p.label }),
        h ('button', { class: 'gt-sw' + (on ? ' up' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': o.name || p.label, onclick: flip },
            h ('span', { class: 'gt-end hi', text: ends[1] }), h ('i', { class: 'gt-bat' }), h ('span', { class: 'gt-end', text: ends[0] })));
    return GR.adjustable (el, o.name || p.label, { text: () => ends[on ? 1 : 0], step: (dir) => { if ((dir > 0) !== on) flip(); } });
};

/** A lit display window for a setting with many choices (a pitch mode, a key), stepped with the arrows or picked from a list. */
const display = (p, value, change, o) =>
{
    const now = Math.round (value);
    const step = (d) => { const v = clamp (now + d, 0, p.choices.length - 1); if (v !== now) change (v, true); };
    const pick = h ('select', { class: 'gd-pick', 'aria-label': o.name || p.label, onchange: (ev) => change (Number (ev.target.value), true) },
        p.choices.map ((c, i) => h ('option', { value: String (i), selected: i === now }, c)));
    const el = h ('div', { class: 'gd' + (o.cls ? ' ' + o.cls : '') }, h ('div', { class: 'gk-cap', text: o.name || p.label }),
        h ('div', { class: 'gd-row' },
            h ('button', { class: 'gd-step', 'aria-label': 'Previous', disabled: now <= 0, onclick: () => step (-1) }, '◂'),
            h ('div', { class: 'gd-win' }, h ('span', { text: o.show ? o.show (p.choices[now] || '') : (p.choices[now] || '') }), pick),
            h ('button', { class: 'gd-step', 'aria-label': 'Next', disabled: now >= p.choices.length - 1, onclick: () => step (1) }, '▸')));
    return GR.adjustable (el, o.name || p.label, { text: () => p.choices[Math.round (value)] || '',
        step: (dir) => { const v = clamp (Math.round (value) + dir, 0, p.choices.length - 1); if (v !== Math.round (value)) { value = v; change (v, true); } } });
};

/** An upright slider with a cap, as on a graphic EQ: dragged from where it is, never jumped. */
const slider = (p, value, change, o) =>
{
    let v = clamp (value, p.min, p.max);
    const cap = h ('i', { class: 'gs-cap' });
    const val = h ('div', { class: 'gk-val' });
    const track = h ('div', { class: 'gs-track', role: 'slider', tabindex: '0', 'aria-label': o.name || p.label }, h ('i', { class: 'gs-mid' }), cap);
    const place = () => { cap.style.bottom = 'calc(' + (toFrac (p, v) * 100).toFixed (1) + '% - 9px)'; val.textContent = valueText (p, v); };
    place();
    let from = null, lastTap = 0;
    track.addEventListener ('pointerdown', (ev) => { track.setPointerCapture (ev.pointerId); from = { y: ev.clientY, f: toFrac (p, v), moved: false }; GR.dragging++; track.classList.add ('moving'); ev.preventDefault(); });
    track.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        const d = from.y - ev.clientY;
        if (! from.moved && Math.abs (d) < 4) return;
        from.moved = true;
        v = tidy (p, fromFrac (p, from.f + d / Math.max (80, track.clientHeight - 18)));
        place(); change (v, false);
    });
    const end = () =>
    {
        if (! from) return;
        const moved = from.moved; from = null;
        if (GR.dragging > 0) GR.dragging--;
        track.classList.remove ('moving');
        if (moved) { change (v, true); return; }
        const t = Date.now();
        if (t - lastTap < 380) { v = p.def; place(); change (v, true); }
        lastTap = t;
    };
    track.addEventListener ('pointerup', end);
    track.addEventListener ('pointercancel', end);
    const el = h ('div', { class: 'gs' }, val, track, h ('div', { class: 'gk-cap', text: o.name || p.label }));
    return GR.adjustable (el, o.name || p.label, { text: () => valueText (p, v),
        step: (dir, fine) => { const nv = tidy (p, fromFrac (p, toFrac (p, v) + dir * (fine ? 0.01 : 0.034))); if (nv === v) return; v = nv; place(); change (v, false); GR.adjustDone (() => change (v, true)); } });
};

/** A rocker pedal's treadle seen from above, tilted toe down as it goes up: drag up for toe, down for heel. */
const treadle = (p, value, change, o) =>
{
    let v = clamp (value, p.min, p.max);
    const top = h ('div', { class: 'gtr-top' }, h ('i', { class: 'gtr-grip' }));
    const val = h ('div', { class: 'gk-val' });
    const pad = h ('div', { class: 'gtr-pad', role: 'slider', tabindex: '0', 'aria-label': o.name || p.label }, top);
    const place = () => { const f = toFrac (p, v); top.style.transform = 'perspective(520px) rotateX(' + (16 - 32 * f).toFixed (1) + 'deg)'; top.style.setProperty ('--f', f.toFixed (3)); val.textContent = valueText (p, v); };
    place();
    let from = null;
    pad.addEventListener ('pointerdown', (ev) => { pad.setPointerCapture (ev.pointerId); from = { y: ev.clientY, f: toFrac (p, v), moved: false }; GR.dragging++; ev.preventDefault(); });
    pad.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        const d = from.y - ev.clientY;
        if (! from.moved && Math.abs (d) < 4) return;
        from.moved = true;
        v = tidy (p, fromFrac (p, from.f + d / 200));
        place(); change (v, false);
    });
    const end = () => { if (! from) return; const moved = from.moved; from = null; if (GR.dragging > 0) GR.dragging--; if (moved) change (v, true); };
    pad.addEventListener ('pointerup', end);
    pad.addEventListener ('pointercancel', end);
    const el = h ('div', { class: 'gtr' }, h ('div', { class: 'gk-cap', text: o.name || 'Toe' }), pad, val);
    return GR.adjustable (el, o.name || p.label, { text: () => valueText (p, v),
        step: (dir, fine) => { const nv = tidy (p, fromFrac (p, toFrac (p, v) + dir * (fine ? 0.004 : 0.02))); if (nv === v) return; v = nv; place(); change (v, false); GR.adjustDone (() => change (v, true)); } });
};

// ---------------------------------------------------------------- the VU meter

/** Where a VU needle sits for a reading in VU (0 VU is about 71% of the way across, as on a real one). */
const vuAngle = (vu) => -47 + 94 * clamp (Math.pow (10, vu / 20) / Math.pow (10, 3 / 20), 0, 1.04);
let vuCount = 0;

/** A VU meter face. look: 'amber' (a warm backlit card) or 'cream' (a pale card, as on an opto levelling amp). */
const vuFace = (look, words) =>
{
    const id = 'gvu' + (++vuCount), cx = 100, cy = 118, r = 86;
    const pt = (vu, rad) => { const a = vuAngle (vu) * Math.PI / 180; return [cx + rad * Math.sin (a), cy - rad * Math.cos (a)]; };
    const arc = (from, to, rad) => { const a = pt (from, rad), b = pt (to, rad); return 'M' + a[0] + ' ' + a[1] + ' A' + rad + ' ' + rad + ' 0 0 1 ' + b[0] + ' ' + b[1]; };
    const ink = '#16110a', red = '#b3261a';
    const card = look === 'cream' ? ['#fbf6e6', '#f1e6c8', '#e2d2a6', '#cdb98a'] : ['#fff6cf', '#ffd98a', '#f0a94a', '#c9742a'];
    const needle = svg ('g', { class: 'gvu-needle' }, svg ('line', { x1: cx, y1: cy - 12, x2: cx, y2: cy - r - 6, stroke: ink, 'stroke-width': 1.3, 'stroke-linecap': 'round' }));
    const marks = [-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3];
    const face = svg ('svg', { viewBox: '0 0 200 112', role: 'img', 'aria-label': 'VU meter' },
        svg ('defs', {},
            svg ('radialGradient', { id: id + 'l', cx: '50%', cy: '108%', r: '95%' }, card.map ((c, i) => svg ('stop', { offset: [0, .45, .8, 1][i], 'stop-color': c }))),
            svg ('linearGradient', { id: id + 'g', x1: '0', y1: '0', x2: '0', y2: '1' },
                svg ('stop', { offset: '0', 'stop-color': '#fff', 'stop-opacity': '.28' }), svg ('stop', { offset: '.4', 'stop-color': '#fff', 'stop-opacity': '0' }))),
        svg ('rect', { width: 200, height: 112, fill: look === 'cream' ? '#8a826c' : '#3b2a17' }),
        svg ('rect', { class: 'gvu-lamp', width: 200, height: 112, fill: 'url(#' + id + 'l)' }),
        svg ('path', { d: arc (-20, 0, r), fill: 'none', stroke: ink, 'stroke-width': 1.6 }),
        svg ('path', { d: arc (0, 3, r - 1.2), fill: 'none', stroke: red, 'stroke-width': 4 }),
        marks.map ((m) =>
        {
            const a = pt (m, r), b = pt (m, r + (m % 5 === 0 || m >= -3 ? 8 : 5)), t = pt (m, r + 15);
            return [svg ('line', { x1: a[0], y1: a[1], x2: b[0], y2: b[1], stroke: m > 0 ? red : ink, 'stroke-width': 1.3 }),
                    svgText ({ x: t[0], y: t[1], 'font-size': 8.5, 'font-weight': 700, 'text-anchor': 'middle', fill: m > 0 ? red : ink, 'font-family': 'Helvetica, Arial, sans-serif' }, String (Math.abs (m)))];
        }),
        svgText ({ x: 100, y: 84, 'font-size': 15, 'font-weight': 700, 'text-anchor': 'middle', fill: ink, 'font-family': 'Georgia, serif' }, 'VU'),
        svgText ({ x: 100, y: 96, 'font-size': 6.5, 'text-anchor': 'middle', fill: ink, 'letter-spacing': '.12em', 'font-family': 'Helvetica, Arial, sans-serif' }, words || 'GAIN REDUCTION'),
        needle,
        svg ('rect', { y: 100, width: 200, height: 12, fill: '#0d0d0e' }),
        svg ('rect', { width: 200, height: 112, fill: 'url(#' + id + 'g)' }));
    return { face, needle };
};

// What the needles are doing, kept by block so a redraw of the screen does not make them jump.
const needles = new Map();
let running = false, last = 0;

/** The demo has no sound, so it makes a level that rises and falls like strummed chords, in dB. */
const pretendLevel = (t, seed) =>
{
    const beat = 520 + seed * 37, x = (t % beat) / beat, bar = Math.floor (t / beat) % 8;
    const hit = [1, 0.55, 0.8, 0.5, 0.95, 0.6, 0.85, 0.35][bar];
    return -30 + 22 * hit * Math.exp (-3.2 * x) + 1.5 * Math.sin (t / 90 + seed);
};

/** Gain reduction in dB (0 or below) for one block right now. */
const reductionNow = (n, t, dt) =>
{
    const b = n.block, v = (id, d) => b.v[id] !== undefined ? b.v[id] : d;
    if (! b.on) { n.gr = 0; return; }

    if (! GR.demo)
    {
        const l = GR.live || {};
        if (n.chain >= 0) { const m = ((l.fxm || [])[n.chain] || [])[n.slot]; n.gr = typeof m === 'number' ? Math.min (0, m) : 0; }
        else if (n.channel >= 0) n.gr = l.mix ? Math.min (0, l.mix.gr[n.channel] || 0) : 0;
        else n.gr = 0;
        return;
    }

    // The demo: a rough compressor on a pretend guitar, turned by the block's own knobs where it has them.
    const level = pretendLevel (t, n.seed) + v ('input', 0) + v ('gain', 0) * 0.3 + 3;
    const ratio = b.type === 'comp' ? [4, 8, 12, 20, 30][Math.round (v ('ratio', 0))] || 4 : b.type === 'la2a' ? (v ('mode', 0) >= 1 ? 20 : 3) : b.type === 'buscomp' ? [2, 4, 10][Math.round (v ('ratio', 1))] : v ('ratio', 4);
    const thresh = b.type === 'la2a' ? -2 - v ('reduction', 40) * 0.3 : b.type === 'comp' ? -10 : v ('threshold', -18);
    const over = level - thresh;
    const want = over > 0 ? -over * (1 - 1 / ratio) : 0;
    const releaseMs = b.type === 'comp' ? 1100 * Math.pow (50 / 1100, (v ('release', 5) - 1) / 6) : 300;
    const attackMs = b.type === 'comp' ? 12 * Math.pow (0.2 / 12, (v ('attack', 3) - 1) / 6) : 10;
    n.gr += (want - n.gr) * (1 - Math.exp (-dt / (want < n.gr ? attackMs : releaseMs)));
};

const frame = (t) =>
{
    const dt = Math.min (50, t - last || 16);
    last = t;
    let alive = 0;
    needles.forEach ((n, key) =>
    {
        if (! n.el || ! n.el.isConnected) { if (t - n.seen > 4000) needles.delete (key); return; }
        alive++;
        n.seen = t;
        reductionNow (n, t, dt);
        const target = vuAngle (n.off ? -60 : Math.max (-40, n.gr));
        // A real needle has weight: it swings to the reading and settles in about a third of a second.
        const steps = Math.max (1, Math.round (dt / 4)), hStep = dt / steps / 1000, w = 2 * Math.PI * 3.2, z = 0.72;
        for (let i = 0; i < steps; ++i) { n.vel += (w * w * (target - n.pos) - 2 * z * w * n.vel) * hStep; n.pos += n.vel * hStep; }
        n.pos = clamp (n.pos, -50, 52);
        n.el.style.transform = 'rotate(' + n.pos.toFixed (2) + 'deg)';
    });
    if (alive > 0 && ! document.hidden) requestAnimationFrame (frame);
    else running = false;
};

const startNeedles = () => { if (! running && needles.size) { running = true; last = performance.now(); requestAnimationFrame (frame); } };
document.addEventListener ('visibilitychange', () => { if (! document.hidden) startNeedles(); });

/** A VU meter that follows one block's gain reduction, with a lamp that is lit while the block is on. */
const meter = (key, block, look, words) =>
{
    const m = vuFace (look, words);
    const fx = /^fx(\d+)\.(\d+)/.exec (key), ch = /^ch(\d+)\./.exec (key);
    const n = needles.get (key) || { pos: vuAngle (-60), vel: 0, gr: 0, seed: needles.size, off: false };
    Object.assign (n, { el: m.needle, block, chain: fx ? Number (fx[1]) : -1, slot: fx ? Number (fx[2]) : -1, channel: ch ? Number (ch[1]) : -1, seen: performance.now() });
    m.needle.style.transform = 'rotate(' + n.pos.toFixed (2) + 'deg)';
    needles.set (key, n);
    startNeedles();
    return h ('div', { class: 'gvu gvu-' + look + (block.on ? '' : ' dark') }, m.face);
};

// ---------------------------------------------------------------- the faces

// One entry per effect type. A face is:
//   kind   stomp (a pedal), round (a round pedal), rack (a studio unit), amp (an amp's control panel),
//          amphead (an amp head's gold panel), rocker (a pedal the foot tilts)
//   cls    the colours and finish, as a class in app.css ("The gear faces")
//   knob   the knob style: black, boss, silver, chrome, skirt (numbered 1 to 10), gold, cream, chicken, red, grey, blue
//   title  the big word printed on it; sub, the small line under it (generic words only: never a maker's name)
//   rows   rows of controls, top to bottom: a setting id, or { id, s: 'L'|'M'|'S', n: label, w: widget, marks }.
//          Widgets: knob (the default), btns, bat, lcd, slider, treadle. Any setting left out is added as a small
//          control on a last row, so a setting the effect gains later is never lost from its face.
//   vu     a VU meter for the gain reduction: 'amber' or 'cream'; foot: 'metal' (a round stomp switch) or 'pad' (a rubber plate)
const K = (id, s, n, more) => Object.assign ({ id, s, n }, more || {});

const FACES =
{
    // ---- the studio units
    comp: { kind: 'rack', cls: 'f-1176', knob: 'silver', title: 'PEAK LIMITER', vu: 'amber',
            rows: [[K ('input', 'L', 'Input', { marks: [-20, -10, 0, 10, 20, 30] }), K ('attack', 'S', 'Attack', { marks: [1, 3, 5, 7] }),
                    K ('release', 'S', 'Release', { marks: [1, 3, 5, 7] }), K ('output', 'L', 'Output', { marks: [-30, -20, -10, 0, 10, 20] })],
                   [K ('ratio', 'S', 'Ratio', { w: 'btns' }), K ('mix', 'S', 'Mix')]] },
    la2a: { kind: 'rack', cls: 'f-opto', knob: 'black', title: 'LEVELING AMPLIFIER', vu: 'cream', vuMid: true,
            rows: [[K ('gain', 'L', 'Gain'), K ('reduction', 'L', 'Peak Red', { marks: [0, 20, 40, 60, 80, 100] })], [K ('mode', 'S', 'Mode', { w: 'bat' })]] },
    mixcomp: { kind: 'rack', cls: 'f-silver', knob: 'black', title: 'COMPRESSOR', vu: 'amber',
            rows: [[K ('threshold', 'L', 'Thresh'), K ('ratio', 'M', 'Ratio'), K ('makeup', 'M', 'Makeup')], [K ('attack', 'S', 'Attack'), K ('release', 'S', 'Release'), K ('knee', 'S', 'Knee')]] },
    buscomp: { kind: 'rack', cls: 'f-bus', knob: 'grey', title: 'BUS COMPRESSOR', vu: 'amber',
            rows: [[K ('threshold', 'L', 'Thresh'), K ('makeup', 'L', 'Makeup')], [K ('ratio', 'S', 'Ratio', { w: 'btns' }), K ('attack', 'S', 'Attack', { w: 'btns', short: (c) => c.replace (' ms', '') }),
                   K ('release', 'S', 'Release', { w: 'btns', short: (c) => c.replace (' s', '') })], [K ('listencut', 'S', 'SC HPF'), K ('mix', 'S', 'Mix')]] },
    tape: { kind: 'rack', cls: 'f-tape', knob: 'chicken', title: 'TAPE MACHINE', sub: 'Record · Reproduce',
            rows: [[K ('drive', 'L', 'Rec Level'), K ('level', 'L', 'Repro')], [K ('speed', 'S', 'Speed', { w: 'btns', short: (c) => c.replace (' ips', '') })]] },
    warmth: { kind: 'rack', cls: 'f-valve', knob: 'black', title: 'VALVE PREAMP', valve: true,
            rows: [[K ('drive', 'L', 'Drive'), K ('colour', 'M', 'Colour'), K ('level', 'M', 'Level'), K ('mix', 'M', 'Mix')]] },
    enhancer: { kind: 'rack', cls: 'f-beige', knob: 'black', title: 'SOURCE ENHANCER',
            rows: [[K ('threshold', 'L', 'Thresh'), K ('depth', 'L', 'Depth')], [K ('time', 'S', 'Time', { w: 'btns', short: (c) => c.charAt (0) }), K ('mode', 'S', 'Mode', { w: 'btns' })]] },
    limiter: { kind: 'rack', cls: 'f-black', knob: 'silver', title: 'LIMITER', rows: [[K ('ceiling', 'L', 'Ceiling'), K ('release', 'L', 'Release')]] },
    linedelay: { kind: 'rack', cls: 'f-black', knob: 'silver', title: 'DELAY LINE', sub: 'speaker time', rows: [[K ('ms', 'L', 'Delay')]] },
    peq: { kind: 'rack', cls: 'f-console', knob: 'red', title: 'CHANNEL EQ',
           rows: [[K ('lowcut', 'S', 'HPF', { style: 'blue' }), K ('low', 'M', 'Low'), K ('lmf', 'S', 'LMF', { style: 'grey' }), K ('lmg', 'M', 'LM Gain'),
                   K ('hmf', 'S', 'HMF', { style: 'grey' }), K ('hmg', 'M', 'HM Gain'), K ('high', 'M', 'High'), K ('highcut', 'S', 'LPF', { style: 'blue' })],
                  [K ('width', 'S', 'Q', { style: 'grey' }), K ('level', 'S', 'Level', { style: 'grey' })]] },
    notches: { kind: 'rack', cls: 'f-black', knob: 'silver', title: 'NOTCH FILTERS',
           rows: [[1, 2, 3].map ((i) => [K ('n' + i + 'f', 'S', 'N' + i), K ('n' + i + 'g', 'S', 'N' + i + ' Cut')]).flat(),
                  [4, 5, 6].map ((i) => [K ('n' + i + 'f', 'S', 'N' + i), K ('n' + i + 'g', 'S', 'N' + i + ' Cut')]).flat().concat ([K ('width', 'S', 'Q')])] },
    plate: { kind: 'rack', cls: 'f-plate', knob: 'black', title: 'PLATE', sub: 'reverberation unit',
             rows: [[K ('decay', 'L', 'Decay'), K ('reverb', 'L', 'Mix')], [K ('predelay', 'S', 'Pre'), K ('tone', 'S', 'Tone'), K ('lowcut', 'S', 'HPF')]] },
    room: { kind: 'rack', cls: 'f-digital', knob: 'grey', title: 'DIGITAL REVERB',
            rows: [[K ('size', 'M', 'Program', { w: 'lcd' })], [K ('decay', 'L', 'Decay'), K ('reverb', 'L', 'Mix'), K ('tone', 'M', 'Tone'), K ('lowcut', 'M', 'HPF')]] },
    ir: { kind: 'rack', cls: 'f-black', knob: 'silver', title: 'RESPONSE', sub: 'file player', rows: [[K ('mix', 'L', 'Mix'), K ('level', 'L', 'Level')]] },
    harmony: { kind: 'stomp', cls: 'f-harm', knob: 'black', title: 'HARMONY', foot: 'metal',
               rows: [[K ('key', 'M', 'Key', { w: 'lcd' }), K ('voice', 'M', 'Voice 1', { w: 'lcd' })], [K ('level', 'M', 'Level 1'), K ('voice2', 'M', 'Voice 2', { w: 'lcd' }), K ('level2', 'M', 'Level 2')],
                      [K ('hold', 'S', 'Hold', { w: 'btns' })]] },

    // ---- the amp
    amp: { kind: 'amp', cls: 'f-blackface', knob: 'skirt', title: 'AMP', sub: 'Dream ’65 captures',
           rows: [[K ('input', 'L', 'Volume'), K ('output', 'L', 'Master')]] },
    marshall: { kind: 'amphead', cls: 'f-head', knob: 'gold', title: 'AMP IN A BOX', foot: 'metal',
                rows: [[K ('presence', 'M', 'Presence'), K ('bass', 'M', 'Bass'), K ('middle', 'M', 'Middle'), K ('treble', 'M', 'Treble'), K ('gain', 'M', 'Gain'), K ('level', 'M', 'Level')]] },

    // ---- the drives
    bd: { kind: 'stomp', cls: 'f-bd', knob: 'boss', title: 'BLUES OVERDRIVE', foot: 'pad', rows: [[K ('level', 'L', 'Level'), K ('tone', 'L', 'Tone'), K ('gain', 'L', 'Gain')]] },
    klon: { kind: 'stomp', cls: 'f-klon', knob: 'cream', title: 'OVERDRIVE', sub: 'transparent', foot: 'metal',
            rows: [[K ('treble', 'M', 'Treble'), K ('gain', 'L', 'Gain'), K ('output', 'M', 'Output')]] },
    ts: { kind: 'stomp', cls: 'f-ts', knob: 'black', title: 'OVERDRIVE', sub: 'screamer', foot: 'wide',
          rows: [[K ('drive', 'L', 'Drive'), K ('tone', 'S', 'Tone'), K ('level', 'L', 'Level')], [K ('low', 'S', 'Low')]] },
    fuzz: { kind: 'round', cls: 'f-fuzz', knob: 'black', title: 'FUZZ', foot: 'metal',
            rows: [[K ('volume', 'M', 'Volume'), K ('tone', 'S', 'Tone'), K ('bias', 'S', 'Bias'), K ('fuzz', 'M', 'Fuzz')]] },
    boost: { kind: 'stomp', cls: 'f-boost', knob: 'black', title: 'BOOST', sub: 'clean', foot: 'metal', rows: [[K ('boost', 'L', 'Boost'), K ('bright', 'S', 'Bright')]] },
    bass9: { kind: 'stomp', cls: 'f-bass9', knob: 'black', title: 'BASS MACHINE', foot: 'metal', wide: true,
             rows: [[K ('subMix', 'M', 'Sub'), K ('tone', 'M', 'Tone'), K ('tracking', 'M', 'Track'), K ('levelDb', 'M', 'Level')],
                    [K ('lowDb', 'S', 'Low'), K ('lowMidDb', 'S', 'Lo Mid'), K ('midDb', 'S', 'Mid'), K ('brightDb', 'S', 'Bright'),
                     K ('compress', 'S', 'Comp'), K ('drive', 'S', 'Drive'), K ('pluck', 'S', 'Pluck'), K ('gateDb', 'S', 'Gate')]] },
    gate: { kind: 'stomp', cls: 'f-white', knob: 'boss', title: 'NOISE SUPPRESSOR', foot: 'pad', rows: [[K ('threshold', 'L', 'Thresh'), K ('release', 'M', 'Release'), K ('depth', 'M', 'Depth')]] },
    body: { kind: 'stomp', cls: 'f-wood', knob: 'cream', title: 'ACOUSTIC', sub: 'body', foot: 'metal', rows: [[K ('body', 'L', 'Body'), K ('level', 'M', 'Level'), K ('phase', 'S', 'Phase', { w: 'bat', ends: ['0°', '180°'] })]] },
    eq: { kind: 'stomp', cls: 'f-white', knob: 'boss', title: 'GRAPHIC EQUALIZER', foot: 'pad', wide: true,
          rows: [[K ('b100', 'S', '100', { w: 'slider' }), K ('b200', 'S', '200', { w: 'slider' }), K ('b400', 'S', '400', { w: 'slider' }), K ('b800', 'S', '800', { w: 'slider' }),
                  K ('b1k6', 'S', '1.6k', { w: 'slider' }), K ('b3k2', 'S', '3.2k', { w: 'slider' }), K ('b6k4', 'S', '6.4k', { w: 'slider' }), K ('level', 'S', 'Level', { w: 'slider', cls: 'gs-level' })]] },

    // ---- modulation
    chorus: { kind: 'stomp', cls: 'f-chorus', knob: 'boss', title: 'CHORUS', foot: 'pad', rows: [[K ('speed', 'L', 'Rate'), K ('depth', 'L', 'Depth'), K ('mix', 'M', 'Mix')]] },
    vibrato: { kind: 'stomp', cls: 'f-vib', knob: 'boss', title: 'VIBRATO', foot: 'pad', rows: [[K ('speed', 'L', 'Rate'), K ('depth', 'L', 'Depth')]] },
    tremolo: { kind: 'stomp', cls: 'f-trem', knob: 'boss', title: 'TREMOLO', foot: 'pad', rows: [[K ('shape', 'L', 'Wave'), K ('speed', 'L', 'Rate'), K ('intensity', 'L', 'Depth')]] },
    flanger: { kind: 'stomp', cls: 'f-flanger', knob: 'black', title: 'FLANGER', foot: 'metal',
               rows: [[K ('manual', 'M', 'Manual'), K ('depth', 'M', 'Width'), K ('speed', 'M', 'Speed'), K ('resonance', 'M', 'Regen')], [K ('mix', 'S', 'Mix')]] },
    univibe: { kind: 'stomp', cls: 'f-vibe', knob: 'chrome', title: 'VIBE', foot: 'metal',
               rows: [[K ('speed', 'L', 'Speed'), K ('intensity', 'M', 'Intensity'), K ('level', 'M', 'Volume')], [K ('mode', 'S', 'Mode', { w: 'bat' })]] },

    // ---- time
    analogdelay: { kind: 'stomp', cls: 'f-carbon', knob: 'black', title: 'ANALOG DELAY', foot: 'metal',
                   rows: [[K ('feedback', 'M', 'Regen'), K ('mix', 'M', 'Mix'), K ('time', 'M', 'Delay')], [K ('tone', 'S', 'Tone'), K ('mod', 'S', 'Mod')]] },
    tapedelay: { kind: 'rack', cls: 'f-echo', knob: 'chicken', title: 'TAPE ECHO',
                 rows: [[K ('time', 'L', 'Delay'), K ('feedback', 'L', 'Repeats'), K ('mix', 'L', 'Mix')],
                        [K ('follow', 'S', 'Sync', { w: 'bat' }), K ('division', 'S', 'Div', { w: 'lcd' }), K ('wow', 'S', 'Wow'), K ('flutter', 'S', 'Flutter'), K ('age', 'S', 'Age')]] },
    digitaldelay: { kind: 'stomp', cls: 'f-white', knob: 'boss', title: 'DIGITAL DELAY', foot: 'pad', wide: true,
                    rows: [[K ('mix', 'M', 'E.Level'), K ('feedback', 'M', 'F.Back'), K ('time', 'M', 'D.Time')],
                           [K ('tone', 'S', 'Tone'), K ('mod', 'S', 'Mod'), K ('modrate', 'S', 'Rate'), K ('follow', 'S', 'Sync', { w: 'bat' }), K ('division', 'S', 'Div', { w: 'lcd' }),
                            K ('throw', 'S', 'Throw', { w: 'btns' })]] },
    spring: { kind: 'amp', cls: 'f-spring', knob: 'skirt', title: 'REVERB', sub: 'spring tank',
              rows: [[K ('dwell', 'M', 'Dwell'), K ('reverb', 'M', 'Mix'), K ('tone', 'M', 'Tone'), K ('decay', 'M', 'Decay')]] },

    // ---- pedals the foot tilts
    wah: { kind: 'rocker', cls: 'f-wah', knob: 'black', title: 'WAH',
           rows: [[K ('pedal', 'L', 'Toe', { w: 'treadle' })], [K ('heel', 'S', 'Heel'), K ('toe', 'S', 'Toe F'), K ('q', 'S', 'Q'), K ('depth', 'S', 'Depth'), K ('level', 'S', 'Level'), K ('glide', 'S', 'Glide')]] },
    whammy: { kind: 'rocker', cls: 'f-whammy', knob: 'black', title: 'PITCH',
              rows: [[K ('pedal', 'L', 'Toe', { w: 'treadle' })], [K ('mode', 'M', 'Mode', { w: 'lcd' })], [K ('glide', 'S', 'Glide'), K ('mix', 'S', 'Mix')]] },
    volume: { kind: 'rocker', cls: 'f-volume', knob: 'black', title: 'VOLUME',
              rows: [[K ('pedal', 'L', 'Toe', { w: 'treadle' })], [K ('heel', 'S', 'Heel'), K ('curve', 'S', 'Curve', { w: 'bat' }), K ('reverse', 'S', 'Rev', { w: 'bat' })]] },
};

GR.gearFaces = FACES;

// ---------------------------------------------------------------- building a face

/** Which types are shown as sliders on this device (Tom can turn any face back into sliders). */
let plainTypes = GR.recall ('plainFaces', []);
const isPlain = (type) => plainTypes.includes (type);
const setPlain = (type, plain) => { plainTypes = plainTypes.filter ((t) => t !== type).concat (plain ? [type] : []); GR.remember ('plainFaces', plainTypes); GR.render(); };

/** True when this block is drawn as a face (the pedal page then leaves out its small picture). */
GR.hasFace = (block) => !! FACES[block.type] && ! isPlain (block.type) && !! (GR.state.types || {})[block.type];

const widgetFor = (p, spec) =>
{
    if (spec.w) return spec.w;
    if (p.kind === 'toggle') return 'bat';
    if (p.kind === 'choice' && p.choices) return p.choices.length === 2 ? 'bat' : p.choices.length <= 6 && p.choices.every ((c) => c.length <= 8) ? 'btns' : 'lcd';
    return 'knob';
};

const buildFace = (key, block, o, type, f) =>
{
    const P = {};
    type.params.forEach ((p) => { P[p.id] = p; });
    const val = (id) => block.v[id] !== undefined ? block.v[id] : P[id].def;
    const set = (id) => (v, done) => { block.v[id] = v; o.setParam (id, v); if (done && ! GR.dragging) GR.render(); };

    const control = (spec) =>
    {
        const p = P[spec.id];
        if (! p) return null;
        const w = widgetFor (p, spec), opts = { name: spec.n || p.label, size: spec.s || 'M', style: spec.style || f.knob, marks: spec.marks, cls: spec.cls, ends: spec.ends, short: spec.short, show: spec.show };
        if (w === 'btns' && p.choices)   return buttons (p, val (p.id), set (p.id), opts);
        if (w === 'bat')                 return toggle (p, val (p.id), set (p.id), opts);
        if (w === 'lcd' && p.choices)    return display (p, val (p.id), set (p.id), opts);
        if (w === 'slider')              return slider (p, val (p.id), set (p.id), opts);
        if (w === 'treadle')             return treadle (p, val (p.id), set (p.id), opts);
        return knob (p, val (p.id), set (p.id), opts);
    };

    // Every setting the type has is on the face: the ones the face names, then any others on a last row.
    const named = new Set (f.rows.flat().map ((s) => s.id));
    const rest = type.params.filter ((p) => ! named.has (p.id)).map ((p) => K (p.id, 'S'));
    const rows = f.rows.concat (rest.length ? [rest] : []);
    const rowCtls = rows.map ((r) => r.map (control));
    const rowEls = rowCtls.map ((r, i) => h ('div', { class: 'gf-row' + (i === 0 ? ' first' : '') }, r));

    const on = !! block.on;
    const setOn = () => { block.on = ! block.on; o.setOn (block.on); GR.render(); };
    const lamp = h ('i', { class: 'gf-led' + (on ? ' lit' : '') });
    const words = h ('div', { class: 'gf-words' }, h ('b', { text: f.title }), f.sub ? h ('small', { text: f.sub }) : null);
    const asSliders = h ('button', { class: 'gf-plain', onclick: () => setPlain (block.type, true) }, 'Sliders');

    let face;
    if (f.kind === 'rack')
    {
        const power = h ('button', { class: 'gf-power' + (on ? ' on' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': 'In', onclick: setOn }, h ('i'), h ('span', { text: 'IN' }));
        const side = f.vu ? meter (key, block, f.vu, f.vuWords) : f.valve ? h ('div', { class: 'gf-valve' + (on ? ' lit' : '') }, h ('i')) : null;
        face = h ('div', { class: 'gf gf-rack ' + f.cls + (f.vuMid ? ' vu-mid' : '') + (on ? ' on' : ' off') },
            h ('div', { class: 'gf-head' }, words, h ('div', { class: 'gf-head-r' }, power)),
            f.vuMid && side
                // The meter in the middle with a big knob each side, as on an opto levelling amp.
                ? h ('div', { class: 'gf-body' }, h ('div', { class: 'gf-mid' }, rowCtls[0][0], h ('div', { class: 'gf-side' }, side), rowCtls[0][1]), h ('div', { class: 'gf-rows' }, rowEls.slice (1)))
                : h ('div', { class: 'gf-body' + (side ? ' with-side' : '') }, side ? h ('div', { class: 'gf-side' }, side) : null, h ('div', { class: 'gf-rows' }, rowEls)),
            h ('div', { class: 'gf-foot' }, h ('span'), asSliders));
    }
    else if (f.kind === 'amp' || f.kind === 'amphead')
    {
        const jewel = h ('button', { class: 'gf-jewel' + (on ? ' lit' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': 'On', onclick: setOn }, h ('i'), h ('span', { text: on ? 'ON' : 'OFF' }));
        face = h ('div', { class: 'gf gf-' + f.kind + ' ' + f.cls + (on ? ' on' : ' off') },
            h ('div', { class: 'gf-panel' }, h ('div', { class: 'gf-rows' }, rowEls), jewel),
            h ('div', { class: 'gf-cloth' }, words),
            h ('div', { class: 'gf-foot' }, h ('span'), asSliders));
    }
    else if (f.kind === 'rocker')
    {
        face = h ('div', { class: 'gf gf-rocker ' + f.cls + (on ? ' on' : ' off') },
            h ('div', { class: 'gf-tread-side' }, rowEls[0]),
            h ('div', { class: 'gf-trims' }, words, lamp, rowEls.slice (1),
                h ('button', { class: 'gf-toeswitch' + (on ? ' on' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', onclick: setOn }, on ? 'On' : 'Off'),
                h ('div', { class: 'gf-foot' }, h ('span'), asSliders)));
    }
    else
    {
        // A pedal: knobs at the top, its words, the lamp, and the switch the foot presses.
        const sw = f.foot === 'pad' || f.foot === 'wide'
            ? h ('button', { class: 'gf-pad gf-pad-' + f.foot, role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': 'On', onclick: setOn }, h ('i'))
            : h ('button', { class: 'gf-fsw', role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': 'On', onclick: setOn }, h ('i'));
        face = h ('div', { class: 'gf gf-' + f.kind + ' ' + f.cls + (f.wide ? ' wide' : '') + (on ? ' on' : ' off') + (f.foot ? ' foot-' + f.foot : '') },
            h ('div', { class: 'gf-top' }, lamp),
            h ('div', { class: 'gf-rows' }, rowEls),
            words,
            sw,
            h ('div', { class: 'gf-foot' }, h ('span'), asSliders));
    }

    return h ('div', { class: 'gface' }, face);
};

// ---------------------------------------------------------------- hooking it in

const plainBlock = GR.block;

GR.block = (key, block, o) =>
{
    const el = plainBlock (key, block, o);
    const type = (GR.state.types || {})[block.type];
    const f = FACES[block.type];
    const body = el.querySelector ('.block-body');
    if (! f || ! type || ! body) return el;

    if (isPlain (block.type))
    {
        body.append (h ('div', { class: 'row block-tools' }, h ('button', { class: 'btn tiny ghost', onclick: () => setPlain (block.type, false) }, 'Face')));
        return el;
    }

    const tools = body.querySelector ('.block-tools');
    const hints = [...body.querySelectorAll ('p.hint')];
    body.replaceChildren (buildFace (key, block, o, type, f), ...hints, ...(tools ? [tools] : []));
    body.classList.add ('faced');
    el.classList.add ('has-face');
    return el;
};
})();
