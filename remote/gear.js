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
// Under 10 Hz (a modulation's Rate) with up to two decimals, so 0.35 Hz is not shown as "0 Hz" (30 Dec 2026).
const shortHz = (v) => v >= 1000 ? (Math.round (v / 100) / 10).toString().replace (/\.0$/, '') + 'k'
                     : v < 9.995 ? String (Math.round (v * 100) / 100) : String (Math.round (v));
const valueText = (p, v) =>
{
    if (p.kind === 'choice' && p.choices) return p.choices[Math.round (v)] || String (v);
    if (p.kind === 'toggle') return v >= 0.5 ? 'On' : 'Off';
    if (p.id === 'listencut' && v <= p.min + 0.5) return 'Off';      // a compressor's SC HPF, fully down
    if (p.id === 'hpf' && p.unit === 'Hz' && v <= p.min + 0.5) return 'Off';   // a studio equaliser's own HPF, fully down
    if (p.id === 'ratio' && p.max === 21 && v > 20) return v >= 20.995 ? '\u221e :1' : Math.round (20 / (21 - v)) + ' :1';      // the channel compressor's last stretch, 20 on up to infinity
    if (p.speaker) return GR.speakerDelayText (v);                    // a speaker's delay: ms and metres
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
    if (isLog (p)) return at ([p.min, Math.sqrt (p.min * p.max), p.max].map ((v) => tidy (p, v)), (v) => p.unit === 'Hz' ? (v < 9.95 ? String (Math.round (v * 10) / 10) : shortHz (v)) : String (Math.round (v)));     // a printed figure under 10 Hz: one decimal
    return at ([p.min, p.max], (v) => String (Math.round (v * 10) / 10));
};

// ---------------------------------------------------------------- a knob that turns by dragging

/** The small symbols a console prints over a band in place of a word: a shelf opening to the right (high), a bell on a line (mid),
    a shelf opening to the left (low), a corner that rises and runs flat (high-pass). */
const GLYPHS = {
    high: 'M2 8 H13 M13 8 C17 8 18 3 22 3 H26 M13 8 C17 8 18 13 22 13 H26',
    bell: 'M2 8 H9 M19 8 H26 M9 8 A5 5 0 1 0 19 8 A5 5 0 1 0 9 8',
    low:  'M26 8 H15 M15 8 C11 8 10 3 6 3 H2 M15 8 C11 8 10 13 6 13 H2',
    hpf:  'M4 13 C6 6 8 4 12 4 H25' };
const glyph = (name) => svg ('svg', { viewBox: '0 0 28 16', class: 'gk-glyph-svg', 'aria-hidden': 'true' }, svg ('path', { d: GLYPHS[name] || '', fill: 'none', stroke: 'currentColor', 'stroke-width': 1.7, 'stroke-linecap': 'round', 'stroke-linejoin': 'round' }));

const SWEEP = 150;    // degrees each side of straight up, as on most pots

/** A knob. p is the setting as the rig describes it; o: { name, size 'L' | 'M' | 'S', style, marks }. */
const knob = (p, value, change, o) =>
{
    const size = o.size || 'M', style = o.style || 'black', sweep = o.sweep || SWEEP;     // o.sweep: degrees each side of straight up (a switch whose places run from 9 to 3 o'clock: 90)
    // o.taper: how the original's knob is printed where that is not even, as [[value, 0..1], ...] from fully down to fully up
    // (a compression knob with 4 at the top and infinity at the end). o.stops: the few values a switch on the original
    // clicks between, spread evenly round the knob; the setting itself stays the continuous one.
    const taper = o.stops ? o.stops.map ((x, i) => [x, i / (o.stops.length - 1)]) : o.taper;
    const toF = (x) =>
    {
        if (! taper) return toFrac (p, x);
        x = clamp (x, taper[0][0], taper[taper.length - 1][0]);
        for (let i = 1; i < taper.length; ++i)
            if (x <= taper[i][0]) return taper[i - 1][1] + (taper[i][1] - taper[i - 1][1]) * (x - taper[i - 1][0]) / ((taper[i][0] - taper[i - 1][0]) || 1);
        return 1;
    };
    const fromF = (f) =>
    {
        if (! taper) return fromFrac (p, f);
        f = clamp (f, 0, 1);
        if (o.stops) return o.stops[Math.round (f * (o.stops.length - 1))];
        for (let i = 1; i < taper.length; ++i)
            if (f <= taper[i][1]) return taper[i - 1][0] + (taper[i][0] - taper[i - 1][0]) * (f - taper[i - 1][1]) / ((taper[i][1] - taper[i - 1][1]) || 1);
        return taper[taper.length - 1][0];
    };
    const marks = o.marks ? o.marks.map ((m) => typeof m === 'number' ? { f: toF (m), t: String (m) } : m) : autoMarks (p, style, size);
    const snap = (x) => o.step || o.stops ? Math.round (x) : tidy (p, x);      // o.step: a rotary switch, one click a choice
    const say = (x) => o.say ? o.say (x) : valueText (p, x);
    const mid = o.turn || 0;               // o.turn: where the middle of the scale points, in degrees clockwise from straight up (180: its 0 at the bottom)
    const angle = (f) => mid - sweep + 2 * sweep * f;
    const fontUnits = { L: 9.5, M: 11.5, S: 14 }[size];
    let v = clamp (value, p.min, p.max);

    const turn = h ('div', { class: 'gk-turn gk-' + style });
    const val = h ('div', { class: 'gk-val' });
    // o.pips: a compact pedal's way (30 Dec 2026): no scale, only a round dot of this radius at each mark, outside the knob.
    const ticks = svg ('svg', { viewBox: '0 0 100 100', 'aria-hidden': 'true' },
        o.pips ? marks.map ((m) => { const a = angle (m.f) * Math.PI / 180; return svg ('circle', { class: 'gk-pip', cx: 50 + 53 * Math.sin (a), cy: 50 - 53 * Math.cos (a), r: o.pips }); }) : null,
        (style === 'skirt' || o.pips ? [] : o.step || o.stops || o.dots ? marks.map ((m) => m.f) : Array.from ({ length: 11 }, (x, i) => i / 10)).map ((f) =>
        {
            const a = angle (f) * Math.PI / 180;
            return svg ('line', { class: 'gk-tick', x1: 50 + 35 * Math.sin (a), y1: 50 - 35 * Math.cos (a), x2: 50 + 38.5 * Math.sin (a), y2: 50 - 38.5 * Math.cos (a) });
        }),
        marks.filter ((m) => m.t).map ((m) =>
        {
            // m.r and m.anchor (31 Dec 2026): one mark further out, or set to one side of its place, so it clears a wedge or a word.
            const a = angle (m.f) * Math.PI / 180, r = m.r || o.markR || (style === 'skirt' ? 43 : 47);
            return svgText ({ class: 'gk-mark', x: 50 + r * Math.sin (a), y: 50 - r * Math.cos (a), style: 'font-size:' + fontUnits + 'px' + (m.anchor ? ';text-anchor:' + m.anchor : '') }, m.t);
        }));

    const dial = h ('div', { class: 'gk-dial', tabindex: '0', role: 'slider', 'aria-label': o.name || p.label }, ticks, turn);
    const place = () =>
    {
        turn.style.transform = 'rotate(' + angle (toF (v)).toFixed (1) + 'deg)';
        val.textContent = say (v);
        dial.setAttribute ('aria-valuetext', say (v));
    };
    place();

    let from = null, lastTap = 0;
    dial.addEventListener ('pointerdown', (ev) =>
    {
        dial.setPointerCapture (ev.pointerId);
        from = { x: ev.clientX, y: ev.clientY, f: toF (v), moved: false };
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
        const nv = snap (fromF (from.f + d / 240));            // 240 points of finger for the whole turn
        if (nv === v) return;
        v = nv;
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

    const el = h ('div', { class: 'gk gk-size-' + size + (o.step ? ' gk-step' : '') + (o.cls ? ' ' + o.cls : '') },
        o.glyph ? h ('div', { class: 'gk-cap gk-glyph', 'aria-label': o.name || p.label }, glyph (o.glyph))
                : h ('div', { class: 'gk-cap', text: o.print || o.name || p.label }), dial,
        o.minmax ? h ('div', { class: 'gk-minmax', 'aria-hidden': 'true' }, h ('span', { text: 'MIN' }), h ('span', { text: 'MAX' })) : null, val);     // o.print: the word on the panel, where two knobs share one ("Gain")
    if (o.cap) el.style.setProperty ('--cap', o.cap);

    // The Adjust knob (ENC 6) and the arrow keys: 2% of the turn a click, 0.4% when fine; a rotary switch goes one choice a click.
    return GR.adjustable (el, o.name || p.label, {
        text: () => say (v),
        step: (dir, fine) =>
        {
            let f = toF (v), nv = v;
            if (o.step) nv = clamp (v + dir, p.min, p.max);
            else if (o.stops) nv = fromF (toF (v) + dir / (o.stops.length - 1));
            else for (let i = 0; i < 40 && nv === v; ++i) { f = clamp (f + dir * (fine ? 0.004 : 0.02), 0, 1); nv = tidy (p, fromF (f)); if (f <= 0 || f >= 1) break; }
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
    const btns = p.choices.map ((c, i) => h ('button', { class: 'gb-btn' + (i === now ? ' in' : ''), 'aria-pressed': i === now ? 'true' : 'false',
            onclick: () => change (i, true) }, label (c)));
    const el = h ('div', { class: 'gb' + (o.col ? ' gb-col' : '') + (o.cls ? ' ' + o.cls : '') }, h ('div', { class: 'gk-cap', text: o.name || p.label }),
        h ('div', { class: 'gb-row' }, o.col ? btns.reverse() : btns));     // a column reads upward, the highest at the top, as on a limiter's ratio buttons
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

/** A rotary switch: a knob that clicks from one choice to the next, with the choices printed round it.
    o.order: the choices' numbers in the order the unit's switch has them (a setting's choices are only ever added at the
    end of its list, so a copy of a real switch names its order here). o.old: choices the unit's switch does not have,
    kept for mixes saved with them: one is drawn, in its place in o.order, only while it is the one in use. */
const rotary = (p, value, change, o) =>
{
    const short = o.short || ((c) => c.replace (/:.*$/, ''));
    const now = Math.round (value);
    const order = (o.order || p.choices.map ((c, i) => i)).filter ((i) => i < p.choices.length && (i === now || ! (o.old || []).includes (i)));
    if (! order.includes (now)) order.push (now);
    const n = order.length, at = (i) => Math.max (0, order.indexOf (i));
    const pp = { id: p.id, label: p.label, min: 0, max: n - 1, def: at (p.def), kind: 'choice', choices: order.map ((i) => p.choices[i]), unit: '' };
    const marks = (n <= 8 || o.ring ? order.map ((c, i) => ({ f: i / (n - 1), t: o.mark ? o.mark (p.choices[c], i) : short (p.choices[c]) })) : []).concat (o.extra || []);    // o.extra: more dots and signs on the same ring
    const said = (c) => o.unit && /\d/.test (c) ? short (c) + ' ' + o.unit : short (c);
    // o.detent: the degrees between two places, as the real switch has them (30 on most), in place of the whole turn
    return knob (pp, at (now), (x, done) => change (order[Math.round (x)], done),
                 Object.assign ({}, o, { marks, step: true, sweep: o.detent ? o.detent * (n - 1) / 2 : (o.sweep || 0), say: o.say || ((x) => said (pp.choices[Math.round (x)] || '')) }));
};

/** A push button that lights when it is in (a two-way setting on gear that has lit buttons). */
const litButton = (p, value, change, o) =>
{
    const on = Math.round (value) >= 1;
    const flip = () => change (on ? 0 : 1, true);
    const el = h ('div', { class: 'gb glit' + (o.cls ? ' ' + o.cls : '') }, h ('div', { class: 'gk-cap', text: o.name || p.label }),
        h ('button', { class: 'glit-btn' + (on ? ' on' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': o.name || p.label, onclick: flip },
            (o.ends || ['', ''])[on ? 1 : 0] || (p.choices ? p.choices[on ? 1 : 0] : on ? 'On' : 'Off')));
    return GR.adjustable (el, o.name || p.label, { text: () => on ? 'On' : 'Off', step: (dir) => { if ((dir > 0) !== on) flip(); } });
};

/** A round black push button with its caption over it and a red lamp beside the word for "in" under it (the de-esser
    module's MODE, its lamp marked HF ONLY). */
const pushLamp = (p, value, change, o) =>
{
    const on = Math.round (value) >= 1;
    const flip = () => change (on ? 0 : 1, true);
    const lampWord = (o.ends || [])[1] || (p.choices ? p.choices[1] : 'On');
    const el = h ('div', { class: 'gx-dsbtn' + (o.cls ? ' ' + o.cls : '') }, h ('div', { class: 'gk-cap', text: o.name || p.label }),
        h ('button', { class: 'gx-dspush' + (on ? ' in' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': o.name || p.label, onclick: flip }, h ('i')),
        h ('div', { class: 'gx-dsled' }, h ('span', { text: lampWord }), h ('i', { class: on ? 'lit' : '' })));
    return GR.adjustable (el, o.name || p.label, { text: () => p.choices ? p.choices[on ? 1 : 0] : on ? 'On' : 'Off', step: (dir) => { if ((dir > 0) !== on) flip(); } });
};

/** A small footswitch with its lamp over it, for a two-way setting on a pedal with a row of switches. For a setting with more
    choices, o.pick = [out, in] names the two it steps between: the lamp is lit from "in" upward. */
const footSwitch = (p, value, change, o) =>
{
    const pick = o.pick || [0, 1], now = Math.round (value), on = now >= pick[1];
    const flip = () => change (on ? pick[0] : pick[1], true);
    const el = h ('div', { class: 'gfs' + (o.cls ? ' ' + o.cls : '') }, h ('i', { class: 'gf-led' + (on ? ' lit' : '') }),
        h ('button', { class: 'gf-fsw', role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': o.name || p.label, onclick: flip }, h ('i')),
        h ('div', { class: 'gk-cap', text: o.name || p.label }));
    return GR.adjustable (el, o.name || p.label, { text: () => on ? 'On' : 'Off', step: (dir) => { if ((dir > 0) !== on) flip(); } });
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
    // The figure is printed twice: in full, and as a whole number with no unit for a row of sliders too tight for the full one
    // (the graphic EQ on an upright phone, Tom, 11 Dec 2026). The style sheet shows one of them.
    const full = h ('span', { class: 'v-full' }), short = h ('span', { class: 'v-short' });
    val.append (full, short);
    const say = (x) => o.textOf ? o.textOf (p, x) : valueText (p, x);
    const place = () => { cap.style.bottom = 'calc(' + (toFrac (p, v) * 100).toFixed (1) + '% - 9px)'; full.textContent = say (v);
                          const r = Math.round (v); short.textContent = o.textOf ? say (v).replace (' dB', '') : (p.unit === 'dB' && r > 0 ? '+' : '') + r; };
    place();
    let from = null, lastTap = 0;
    track.addEventListener ('pointerdown', (ev) => { track.setPointerCapture (ev.pointerId); from = GR.fineStart ({ y: ev.clientY, f: toFrac (p, v), moved: false }, -ev.clientY, ev.clientX); GR.dragging++; track.classList.add ('moving'); ev.preventDefault(); });
    track.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        const d = from.y - ev.clientY;
        if (! from.moved && Math.abs (d) < 4) return;
        if (! from.moved) GR.fineStart (from, -ev.clientY, ev.clientX);
        from.moved = true;
        v = tidy (p, fromFrac (p, from.f + GR.fineMove (from, -ev.clientY, ev.clientX, track) / Math.max (80, track.clientHeight - 18)));
        place(); change (v, false);
    });
    const end = () =>
    {
        if (! from) return;
        const moved = from.moved; from = null;
        if (GR.dragging > 0) GR.dragging--;
        track.classList.remove ('moving', 'fine');
        if (moved) { change (v, true); return; }
        const t = Date.now();
        if (t - lastTap < 380) { v = p.def; place(); change (v, true); }
        lastTap = t;
    };
    track.addEventListener ('pointerup', end);
    track.addEventListener ('pointercancel', end);
    const el = h ('div', { class: 'gs' + (o.cls ? ' ' + o.cls : '') }, val, track, h ('div', { class: 'gk-cap', text: o.name || p.label }));
    return GR.adjustable (el, o.name || p.label, { text: () => say (v),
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

/** A reverb plate's time gauge: an upright window with the plate's own printed scale and a red needle, and a - and a +
    button under it that move it a tenth of a second (the needle can be dragged too). The scale is not even, as on the
    plate: SCALE_TG says how far down the window each time is printed. */
const SCALE_TG = [[5.5, 0.085], [5, 0.2], [4, 0.445], [3, 0.55], [2, 0.63], [1, 0.76], [0.5, 0.93]];
const tgDown = (v) =>
{
    for (let i = 1; i < SCALE_TG.length; ++i)
        if (v >= SCALE_TG[i][0]) { const a = SCALE_TG[i - 1], b = SCALE_TG[i]; return a[1] + (b[1] - a[1]) * (a[0] - v) / (a[0] - b[0]); }
    return SCALE_TG[SCALE_TG.length - 1][1];
};
const tgTime = (f) =>
{
    for (let i = 1; i < SCALE_TG.length; ++i)
        if (f <= SCALE_TG[i][1]) { const a = SCALE_TG[i - 1], b = SCALE_TG[i]; return a[0] - (a[0] - b[0]) * clamp ((f - a[1]) / (b[1] - a[1]), 0, 1); }
    return SCALE_TG[SCALE_TG.length - 1][0];
};
const timeGauge = (p, value, change, o) =>
{
    const tenth = (x) => Math.round (clamp (x, p.min, p.max) * 10) / 10;
    let v = tenth (value);
    const say = () => v.toFixed (1) + ' s';
    const words = [['max.', 0.085], ['5', 0.2], ['sek.', 0.27], ['4', 0.445], ['3', 0.55], ['2', 0.63], ['1', 0.76], ['min.', 0.93]];
    const lines = [0.085, 0.2, 0.36, 0.445, 0.5, 0.55, 0.59, 0.63, 0.68, 0.72, 0.76, 0.8, 0.84, 0.88, 0.93];
    const scale = svg ('svg', { viewBox: '0 0 40 120', 'aria-hidden': 'true' },
        lines.map ((f) => svg ('line', { x1: words.some ((w) => w[1] === f) ? 19 : 23, y1: 120 * f, x2: 34, y2: 120 * f })),
        words.map ((w) => svgText ({ x: 11, y: 120 * w[1], class: /\./.test (w[0]) ? 'small' : '' }, w[0])));
    const needle = h ('i', { class: 'gtg-needle' });
    const val = h ('span', { class: 'gtg-val' });
    const win = h ('div', { class: 'gtg-win', role: 'slider', tabindex: '0', 'aria-label': o.name || p.label }, scale, needle);
    const place = () => { needle.style.top = (tgDown (v) * 100).toFixed (1) + '%'; val.textContent = say(); win.setAttribute ('aria-valuetext', say()); };
    place();
    let from = null;
    win.addEventListener ('pointerdown', (ev) => { win.setPointerCapture (ev.pointerId); from = { y: ev.clientY, f: tgDown (v), moved: false }; GR.dragging++; ev.preventDefault(); });
    win.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        const d = ev.clientY - from.y;
        if (! from.moved && Math.abs (d) < 4) return;
        from.moved = true;
        const nv = tenth (tgTime (from.f + d / Math.max (60, win.clientHeight)));
        if (nv === v) return;
        v = nv; place(); change (v, false);
    });
    const end = () => { if (! from) return; const moved = from.moved; from = null; if (GR.dragging > 0) GR.dragging--; if (moved) change (v, true); };
    win.addEventListener ('pointerup', end);
    win.addEventListener ('pointercancel', end);
    const step = (dir, done) => { const nv = tenth (v + dir * 0.1); if (nv === v) return; v = nv; place(); change (v, done); };
    const el = h ('div', { class: 'gtg' + (o.dim ? ' rest' : '') }, h ('i', { class: 'gtg-screw' }), win,
        h ('div', { class: 'gtg-btns' },
            h ('button', { class: 'gtg-b', 'aria-label': (o.name || p.label) + ' shorter', onclick: () => step (-1, true) }, h ('i', { text: '\u2212' })),
            h ('button', { class: 'gtg-b', 'aria-label': (o.name || p.label) + ' longer', onclick: () => step (1, true) }, h ('i', { text: '+' }))), val);
    return GR.adjustable (el, o.name || p.label, { text: say, step: (dir) => { step (dir, false); GR.adjustDone (() => change (v, true)); } });
};

/** A pointer knob under its letters (a plate's Plate Select): it leans to the letter picked. A touch on a letter picks it, a
    touch on the knob goes to the next, and a finger slid across it moves it. */
const pointerSwitch = (p, value, change, o) =>
{
    const n = p.choices.length;
    let v = clamp (Math.round (value), 0, n - 1);
    const knob_ = h ('i', { class: 'gps-knob' });
    const well = h ('div', { class: 'gps-well', role: 'slider', tabindex: '0', 'aria-label': o.name || p.label }, knob_);
    const place = () => { knob_.style.setProperty ('--lean', n > 1 ? (v / (n - 1) * 2 - 1).toFixed (3) : '0'); well.setAttribute ('aria-valuetext', p.choices[v] || ''); };
    const pick = (i, done) => { i = clamp (i, 0, n - 1); if (i === v) { if (done) change (v, true); return; } v = i; place(); change (v, done); };
    place();
    let from = null;
    const at = (ev) => { const r = well.getBoundingClientRect(); return Math.floor ((ev.clientX - r.left) / r.width * n); };
    well.addEventListener ('pointerdown', (ev) => { well.setPointerCapture (ev.pointerId); from = { x: ev.clientX, moved: false }; GR.dragging++; ev.preventDefault(); });
    well.addEventListener ('pointermove', (ev) => { if (! from) return; if (! from.moved && Math.abs (ev.clientX - from.x) < 6) return; from.moved = true; pick (at (ev), false); });
    const end = () =>
    {
        if (! from) return;
        const moved = from.moved; from = null;
        if (GR.dragging > 0) GR.dragging--;
        if (moved) change (v, true); else pick ((v + 1) % n, true);
    };
    well.addEventListener ('pointerup', end);
    well.addEventListener ('pointercancel', end);
    const el = h ('div', { class: 'gps' },
        h ('div', { class: 'gps-marks' }, p.choices.map ((c, i) => h ('button', { class: 'gps-mark', 'aria-label': (o.name || p.label) + ' ' + c, onclick: () => pick (i, true) }, h ('span', { text: c }), h ('i')))), well);
    return GR.adjustable (el, o.name || p.label, { text: () => p.choices[v] || '', step: (dir) => pick (v + dir, true) });
};

/** A slider lying on its side that clicks from one choice to the next, each printed under its place (a plate's Input Filter).
    o.red (i): true for the places printed in red. */
const stepSlide = (p, value, change, o) =>
{
    const n = p.choices.length, short = o.short || ((c) => c);
    let v = clamp (Math.round (value), 0, n - 1);
    const cap = h ('i', { class: 'ghs-cap' });
    const place = () => { cap.style.left = ((v + 0.5) / n * 100).toFixed (2) + '%'; track.setAttribute ('aria-valuetext', p.choices[v] || ''); };
    const pick = (i, done) => { i = clamp (i, 0, n - 1); if (i === v) { if (done) change (v, true); return; } v = i; place(); change (v, done); };
    const track = h ('div', { class: 'ghs-track', role: 'slider', tabindex: '0', 'aria-label': o.name || p.label }, h ('i', { class: 'ghs-line' }), cap);
    const marks = h ('div', { class: 'ghs-marks' }, p.choices.map ((c, i) =>
        h ('button', { class: 'ghs-mark' + (o.red && o.red (i) ? ' red' : ''), onclick: () => pick (i, true) }, h ('i'), h ('span', { text: short (c) }))));
    place();
    let down = false;
    const at = (ev) => { const r = track.getBoundingClientRect(); return Math.floor ((ev.clientX - r.left) / r.width * n); };
    track.addEventListener ('pointerdown', (ev) => { track.setPointerCapture (ev.pointerId); down = true; GR.dragging++; pick (at (ev), false); ev.preventDefault(); });
    track.addEventListener ('pointermove', (ev) => { if (down) pick (at (ev), false); });
    const end = () => { if (! down) return; down = false; if (GR.dragging > 0) GR.dragging--; change (v, true); };
    track.addEventListener ('pointerup', end);
    track.addEventListener ('pointercancel', end);
    const el = h ('div', { class: 'ghs' }, track, marks);
    return GR.adjustable (el, o.name || p.label, { text: () => p.choices[v] || '', step: (dir) => pick (v + dir, true) });
};

/** The spatial chorus's row of five push buttons, as its panel has them: OFF, then 1 to 4. OFF is the effect's own switch (o.on,
    o.setOn). 1, 2 and 3 push each other out, as on the unit. 4 goes in BESIDE 1 or 2 at the first touch (the old studio trick
    of pushing two buttons in together) and stands alone at the second. The setting's choices are 1, 2, 3, 4, 1+4, 2+4. */
const modeButtons = (p, value, change, o) =>
{
    const now = clamp (Math.round (value), 0, 5), on = o.on;
    const base = [0, 1, 2, -1, 0, 1][now], four = now >= 3;          // which of 1 to 3 is in (none for 4 alone), and whether 4 is
    const pick = (v) => { if (v !== now) change (v, true); if (! on) o.setOn(); };
    const press = (i) =>
    {
        if (i < 0) { if (on) o.setOn(); return; }                     // OFF
        if (i < 3) return pick (i);                                   // 1, 2 or 3: that one alone
        pick (! on || four || base === 2 ? 3 : base + 4);             // 4: beside 1 or 2 first, then alone
    };
    const key = (i, word, cls) =>
    {
        const isIn = i < 0 ? ! on : on && (i < 3 ? base === i && ! (four && base < 0) : four);
        return h ('div', { class: 'gdim-key ' + cls + (isIn ? ' in' : '') }, h ('span', { text: word }),
            h ('button', { 'aria-pressed': isIn ? 'true' : 'false', 'aria-label': i < 0 ? 'Off' : 'Mode ' + word, onclick: () => press (i) }));
    };
    const el = h ('div', { class: 'gdim' }, h ('div', { class: 'gk-cap', text: o.name || p.label }),
        h ('div', { class: 'gdim-keys' }, key (-1, 'OFF', 'k-off'), key (0, '1', 'k-ivory'), key (1, '2', 'k-ivory'), key (2, '3', 'k-ivory'), key (3, '4', 'k-grey')));
    return GR.adjustable (el, o.name || p.label, {
        text: () => on ? (p.choices[now] || '') : 'Off',
        step: (dir) => { const v = clamp (now + dir, 0, p.choices.length - 1); if (v !== now) change (v, true); } });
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

/** The meter of the VCA compressor: a plain amber card from -40 to +20 "decibels". On GAIN CHANGE it rests at 0 and swings
    left by as much as the unit is turning down. */
const dbAngle = (db) => -40 + 80 * clamp ((db + 40) / 60, -0.03, 1.03);
const dbFace = () =>
{
    const id = 'gvu' + (++vuCount), cx = 100, cy = 150, r = 104;
    const pt = (db, rad) => { const a = dbAngle (db) * Math.PI / 180; return [cx + rad * Math.sin (a), cy - rad * Math.cos (a)]; };
    const a = pt (-40, r), b = pt (20, r), ink = '#1a1208';
    const needle = svg ('g', { class: 'gvu-needle db' }, svg ('line', { x1: cx, y1: cy - 52, x2: cx, y2: cy - r - 8, stroke: ink, 'stroke-width': 1.3, 'stroke-linecap': 'round' }));
    const face = svg ('svg', { viewBox: '0 0 200 112', role: 'img', 'aria-label': 'Level meter in decibels' },
        svg ('defs', {}, svg ('radialGradient', { id: id + 'l', cx: '50%', cy: '70%', r: '80%' },
            ['#fff3c4', '#ffd27a', '#f5a53c', '#d07a22'].map ((c, i) => svg ('stop', { offset: [0, .45, .8, 1][i], 'stop-color': c })))),
        svg ('rect', { width: 200, height: 112, fill: '#3b2a17' }),
        svg ('rect', { class: 'gvu-lamp', width: 200, height: 112, fill: 'url(#' + id + 'l)' }),
        svg ('path', { d: 'M' + a[0] + ' ' + a[1] + ' A' + r + ' ' + r + ' 0 0 1 ' + b[0] + ' ' + b[1], fill: 'none', stroke: ink, 'stroke-width': 1.5 }),
        [-40, -30, -20, -10, 0, 10, 20].map ((m) => { const p1 = pt (m, r), p2 = pt (m, r + 7), t = pt (m, r + 16);
            return [svg ('line', { x1: p1[0], y1: p1[1], x2: p2[0], y2: p2[1], stroke: ink, 'stroke-width': 1.5 }),
                    svgText ({ x: t[0], y: t[1] + 3, 'font-size': 10, 'font-weight': 700, 'text-anchor': 'middle', fill: ink, 'font-family': 'Helvetica, Arial, sans-serif' }, (m > 0 ? '+' : '') + m)]; }),
        [-35, -25, -15, -5, 5, 15].map ((m) => { const p1 = pt (m, r), p2 = pt (m, r + 4); return svg ('line', { x1: p1[0], y1: p1[1], x2: p2[0], y2: p2[1], stroke: ink, 'stroke-width': 1 }); }),
        svgText ({ x: 100, y: 70, 'font-size': 9, 'font-weight': 700, 'text-anchor': 'middle', fill: ink, 'letter-spacing': '.14em', 'font-family': 'Helvetica, Arial, sans-serif' }, 'DECIBELS'),
        needle);
    return { face, needle };
};

/** A gain reduction meter as a mixing desk's bus compressor has it: 0 at the left, 20 dB at the right. */
const grAngle = (db) => -42 + 84 * clamp (db / 20, 0, 1.03);
const grFace = (dark) =>
{
    const cx = 100, cy = 122, r = 88;
    const pt = (db, rad) => { const a = grAngle (db) * Math.PI / 180; return [cx + rad * Math.sin (a), cy - rad * Math.cos (a)]; };
    const a = pt (0, r), b = pt (20, r), ink = dark ? '#f2f4f5' : '#141414';
    const needle = svg ('g', { class: 'gvu-needle gr' }, svg ('line', { x1: cx, y1: cy - 14, x2: cx, y2: cy - r - 6, stroke: ink, 'stroke-width': 1.4, 'stroke-linecap': 'round' }));
    const face = svg ('svg', { viewBox: '0 0 200 112', role: 'img', 'aria-label': 'Gain reduction meter' },
        svg ('rect', { width: 200, height: 112, fill: dark ? '#050506' : '#3a3a36' }),
        svg ('rect', { class: 'gvu-lamp', width: 200, height: 112, fill: dark ? '#17191c' : '#f4f1e6' }),
        svg ('path', { d: 'M' + a[0] + ' ' + a[1] + ' A' + r + ' ' + r + ' 0 0 1 ' + b[0] + ' ' + b[1], fill: 'none', stroke: ink, 'stroke-width': 1.6 }),
        [0, 4, 8, 12, 16, 20].map ((m) => { const p1 = pt (m, r), p2 = pt (m, r + 8), t = pt (m, r + 16);
            return [svg ('line', { x1: p1[0], y1: p1[1], x2: p2[0], y2: p2[1], stroke: ink, 'stroke-width': 1.4 }),
                    svgText ({ x: t[0], y: t[1] + 3, 'font-size': 9.5, 'font-weight': 700, 'text-anchor': 'middle', fill: ink, 'font-family': 'Helvetica, Arial, sans-serif' }, String (m))]; }),
        [2, 6, 10, 14, 18].map ((m) => { const p1 = pt (m, r), p2 = pt (m, r + 4); return svg ('line', { x1: p1[0], y1: p1[1], x2: p2[0], y2: p2[1], stroke: ink, 'stroke-width': 1 }); }),
        dark ? [svgText ({ x: 100, y: 82, 'font-size': 13, 'font-weight': 700, 'text-anchor': 'middle', fill: ink, 'font-family': 'Helvetica, Arial, sans-serif' }, 'dB'),
                svgText ({ x: 100, y: 93, 'font-size': 8.5, 'font-weight': 700, 'text-anchor': 'middle', fill: ink, 'letter-spacing': '.04em', 'font-family': 'Helvetica, Arial, sans-serif' }, 'COMPRESSION')]
             : svgText ({ x: 100, y: 88, 'font-size': 7.5, 'font-weight': 700, 'text-anchor': 'middle', fill: ink, 'letter-spacing': '.1em', 'font-family': 'Helvetica, Arial, sans-serif' }, 'dB COMPRESSION'),
        needle,
        svg ('rect', { y: 100, width: 200, height: 12, fill: '#0d0d0e' }));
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

/** An effect's own meter right now (dB against the mark its panel calls 0), or undefined where it has none: live "fxm" for
    an effect in a chain, live "mix.fxm" for one in a mixer effect slot (28 Dec 2026). */
const ownMeter = (n) =>
{
    const l = GR.live || {};
    const m = n.chain >= 0 ? ((l.fxm || [])[n.chain] || [])[n.slot] : n.mixfx >= 0 ? ((l.mix || {}).fxm || [])[n.mixfx] : undefined;
    return typeof m === 'number' ? m : undefined;
};

/** What a VU that shows a level reads (the steel plate's: the reverb leaving the unit). The demo plays a pretend guitar. */
const meterLevel = (n, t) =>
{
    if (! n.block.on) return -60;
    if (GR.demo) return pretendLevel (t, n.seed) + 8;
    const m = ownMeter (n);
    return m === undefined ? -60 : m;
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
        // A mixer channel's or output's compressor: its own figure where the rig sends one ("grb", "ogr"), else the channel's total.
        // Read as "how far down" whichever side of zero it arrives on: builds before 7 Dec 2026 sent it above zero, and no needle moved.
        else if (n.channel >= 0 && b.type === 'limiter') n.gr = 0;      // no live figure for a limiter on a channel
        // A channel's de-esser (30 Dec 2026): live "dess", how far it is turning down right now, per channel.
        else if (n.channel >= 0 && b.type === 'deesser') { const own = l.mix && l.mix.dess ? l.mix.dess[n.channel] : undefined; n.gr = typeof own === 'number' ? -Math.abs (own) : 0; }
        else if (n.channel >= 0) { const own = l.mix && l.mix.grb && l.mix.grb[n.channel] ? l.mix.grb[n.channel][n.slot - 4] : undefined;
                                   n.gr = ! l.mix ? 0 : -Math.abs (typeof own === 'number' ? own : (l.mix.gr[n.channel] || 0)); }
        // An output's limiter (10 Dec 2026): live "olim", how far it is turning down, per output.
        else if (n.output >= 0 && b.type === 'limiter') { const own = l.mix && l.mix.olim ? l.mix.olim[n.output] : undefined; n.gr = typeof own === 'number' ? -Math.abs (own) : 0; }
        else if (n.output >= 0)  { const own = l.mix && l.mix.ogr && l.mix.ogr[n.output] ? l.mix.ogr[n.output][n.slot - 2] : undefined;
                                   n.gr = typeof own === 'number' ? -Math.abs (own) : 0; }
        // A block of the recording mix's master chain (28 Dec 2026): live "rec.gr", each block's own figure.
        else if (n.rec >= 0) { const m = ((l.rec || {}).gr || [])[n.rec]; n.gr = typeof m === 'number' ? Math.min (0, m) : 0; }
        else n.gr = 0;
        return;
    }

    // The demo's de-esser: a pretend singer's esses, short bursts down by up to its Range.
    if (b.type === 'deesser')
    {
        const s = Math.sin (t / 173 + n.seed * 3) * Math.sin (t / 1270 + n.seed);
        n.gr = s > 0.6 ? -Math.min (v ('range', 5), (s - 0.6) * 40) : 0;
        return;
    }

    // The demo: a rough compressor on a pretend guitar, turned by the block's own knobs where it has them.
    const level = pretendLevel (t, n.seed) + v ('input', 0) + v ('gain', 0) * 0.3 + 3;
    const ratio = b.type === 'comp' ? [4, 8, 12, 20, 16][Math.round (v ('ratio', 0))] || 4 : b.type === 'la2a' ? (v ('mode', 0) >= 1 ? 20 : 3) : b.type === 'buscomp' ? [2, 4, 10, 1.5, 3, 5][Math.round (v ('ratio', 1))] || 4 : b.type === 'limiter' ? 20 : v ('ratio', 4);
    const thresh = b.type === 'limiter' ? -17 + v ('ceiling', -1) : b.type === 'la2a' ? -2 - v ('reduction', 40) * 0.3 : b.type === 'comp' ? -10 : v ('threshold', -18);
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
        if (n.level)
        {
            // A column of level lamps (the spatial chorus's OUTPUT LEVEL): up at once, down at 30 dB a second.
            const db = levelNow (n, t);
            n.pos = db >= n.pos ? db : Math.max (db, n.pos - dt * 0.03);
            n.level.forEach ((lamp, i) => { const lit = n.pos >= levelMarks[i] - 0.5; if (lamp.lit !== lit) { lamp.lit = lit; lamp.el.classList.toggle ('lit', lit); } });
            return;
        }
        if (n.act)
        {
            const l = GR.live || {}, b = n.block;
            let lit = false;
            if (b.on && GR.demo) lit = Math.sin (t / 1400 + n.seed) > -0.35;      // the demo: a pretend singer, phrases and gaps
            else if (b.on && n.channel >= 0) lit = !! (l.mix && l.mix.lamp && l.mix.lamp[n.channel]);
            else if (b.on && n.chain >= 0) lit = !! ((l.fxl || [])[n.chain] || [])[n.slot];
            if (n.lit !== lit) { n.lit = lit; n.el.classList.toggle ('lit', lit); }
            return;
        }
        if (n.match)
        {
            // A drive's Match button (31 Dec 2026): what the rig says about the match on this slot (live fxMatch), and a bar that fills
            // as the playing is heard. Nothing said about this slot: the button rests.
            const m = (GR.live || {}).fxMatch, mine = m && m.c === n.chain && m.i === n.slot ? m : null;
            const text = mine ? mine.text || '' : '', busy = !! (mine && mine.busy);
            if (n.text !== text) { n.text = text; n.say.textContent = text; n.say.classList.toggle ('bad', !! (mine && mine.failed)); }
            if (n.busy !== busy) { n.busy = busy; n.el.classList.toggle ('busy', busy); n.btn.textContent = busy ? 'Stop' : 'Match'; }
            n.bar.style.width = (busy ? Math.round ((mine.p || 0) * 100) : 0) + '%';
            return;
        }
        if (n.reduce)
        {
            // A noise suppressor's REDUCTION lamp: lit while its own meter says it is turning the sound down by more than 1 dB.
            const m = n.block.on && ! GR.demo ? ownMeter (n) : undefined;
            const lit = n.block.on && (GR.demo ? Math.sin (t / 1100 + n.seed) < -0.3 : m !== undefined && m < -1);
            if (n.lit !== lit) { n.lit = lit; n.el.classList.toggle ('lit', lit); }
            return;
        }
        if (n.over)
        {
            // An overload lamp: lit while the effect's own meter reads at or over its mark (0 dB), held a moment so a short peak is seen.
            const m = n.block.on && ! GR.demo ? ownMeter (n) : undefined;
            if (m !== undefined && m >= 0) n.until = t + 160;
            const lit = t < (n.until || 0);
            if (n.lit !== lit) { n.lit = lit; n.el.classList.toggle ('lit', lit); }
            return;
        }
        if (n.lvl) n.gr = meterLevel (n, t);        // a level meter: the same needle, fed the effect's own meter
        else reductionNow (n, t, dt);
        if (n.leds)
        {
            // A ladder of lamps: up at once, down slowly enough for the eye to catch a short peak.
            const down = -n.gr;
            n.pos = down >= n.pos ? down : Math.max (down, n.pos - dt * 0.03);
            n.leds.forEach ((lamp, i) => { const lit = n.pos >= (n.marks || ladderMarks)[i] - 0.25; if (lamp.lit !== lit) { lamp.lit = lit; lamp.el.classList.toggle ('lit', lit); } });
            return;
        }
        const target = /^gr/.test (n.look) ? grAngle (-n.gr) : n.look === 'db' ? dbAngle (n.gr) : vuAngle (n.off ? -60 : Math.max (-40, n.gr));
        // A real needle has weight: it swings to the reading and settles in about a third of a second.
        const steps = Math.max (1, Math.round (dt / 4)), hStep = dt / steps / 1000, w = 2 * Math.PI * 3.2, z = 0.72;
        for (let i = 0; i < steps; ++i) { n.vel += (w * w * (target - n.pos) - 2 * z * w * n.vel) * hStep; n.pos += n.vel * hStep; }
        n.pos = clamp (n.pos, -50, 52);
        n.el.style.transform = 'rotate(' + n.pos.toFixed (2) + 'deg)';
        // A face with threshold lamps (the channel compressor): Above while it is turning down, Below while it is not.
        if (n.lamps === undefined) { const gf = n.el.closest ('.gf'); n.lamps = gf ? gf.querySelector ('.gx-lamps') : null; }
        if (n.lamps) { const above = n.block.on && n.gr < -0.5; n.lamps.classList.toggle ('above', above); n.lamps.classList.toggle ('below', n.block.on && ! above); }
    });
    if (alive > 0 && ! document.hidden) requestAnimationFrame (frame);
    else running = false;
};

/** The drives, boosts and fuzzes: the effects list's "Drive" group (the rig's Match table holds the same ones; a check). */
const isDrive = (type) => ((GR.state.fxCatalogue || []).find ((e) => e.id === type) || {}).group === 'Drive';

const startNeedles = () => { if (! running && needles.size) { running = true; last = performance.now(); requestAnimationFrame (frame); } };
document.addEventListener ('visibilitychange', () => { if (! document.hidden) startNeedles(); });

/** Match (Tom, 31 Dec 2026: "Match button would be handy too. Then I can tweak from there"): on the strip under every drive, boost
    and fuzz in a chain. A press asks the rig to set the drive's level so it is as loud as bypass, judged on what is being played
    for the next few seconds (order fx.match); while it listens the button says Stop. The words beside it are the rig's (live fxMatch). */
const matchButton = (key, block) =>
{
    const fx = /^fx(\d+)\.(\d+)(?=[a-z]|$)/.exec (key);       // a chain effect's key: fx<chain>.<place><type>
    if (! fx) return null;
    const chain = Number (fx[1]), slot = Number (fx[2]);
    const say = h ('small', { class: 'gf-match-say', 'aria-live': 'polite' }), bar = h ('i');
    const n = { match: true, chain, slot, block, say, bar, text: '', busy: false, seen: performance.now() };
    n.btn = h ('button', { class: 'btn tiny gf-match-btn', onclick: () => GR.send (n.busy ? { op: 'fx.match', chain, slot, stop: true } : { op: 'fx.match', chain, slot }, true) }, 'Match');
    n.el = h ('div', { class: 'gf-match' }, n.btn, h ('div', { class: 'gf-match-bar' }, bar), say);
    needles.set (key + '.match', n);
    startNeedles();
    return n.el;
};

/** A VU meter that follows one block's gain reduction, with a lamp that is lit while the block is on. With `lvl` it shows a
    level in place of gain reduction: the effect's own meter (meterLevel). */
const meter = (key, block, look, words, rest, lvl) =>
{
    const m = /^gr/.test (look) ? grFace (look === 'grd') : look === 'db' ? dbFace() : vuFace (look, words);
    const fx = /^fx(\d+)\.(\d+)/.exec (key), ch = /^ch(\d+)\.(\d+)/.exec (key), out = /^out(\d+)\.(\d+)/.exec (key), mfx = /^mfx(\d+)\./.exec (key), rec = /^rec\.(\d+)/.exec (key);
    const n = needles.get (key) || { pos: /^gr/.test (look) ? grAngle (0) : look === 'db' ? dbAngle (0) : vuAngle (-60), vel: 0, gr: 0, seed: needles.size, off: false };
    Object.assign (n, { off: !! rest, lvl: !! lvl, mixfx: mfx ? Number (mfx[1]) : -1, look, el: m.needle, lamps: undefined, block, chain: fx ? Number (fx[1]) : -1, slot: fx ? Number (fx[2]) : ch ? Number (ch[2]) : out ? Number (out[2]) : -1, channel: ch ? Number (ch[1]) : -1, output: out ? Number (out[1]) : -1, rec: rec ? Number (rec[1]) : -1, seen: performance.now() });
    m.needle.style.transform = 'rotate(' + n.pos.toFixed (2) + 'deg)';
    needles.set (key, n);
    startNeedles();
    return h ('div', { class: 'gvu gvu-' + look + (block.on ? '' : ' dark') }, m.face);
};

/** A ladder of lamps for a limiter (Tom, 10 Dec 2026: "some kind of visual representation of how much it is being limited",
    as on the well-known fast compressors with a row of lamps): how far it is turning down right now, in dB.
    With o.upright (the de-esser module, 30 Dec 2026) it is the module's own column: its marks, every lamp red, the numbers on
    the left and the words GAIN REDUCTION dB standing letter over letter on the right, as the panel prints them. */
const ladderMarks = [1, 2, 3, 4, 6, 8, 10, 13, 16, 20];
const ladder = (key, block, o) =>
{
    o = o || {};
    const marks = o.marks || ladderMarks;
    const fx = /^fx(\d+)\.(\d+)/.exec (key), ch = /^ch(\d+)\.(\d+)/.exec (key), out = /^out(\d+)\.(\d+)/.exec (key), rec = /^rec\.(\d+)/.exec (key);
    const lamps = marks.map ((m, i) => ({ el: h ('i', { class: o.upright || i >= 6 ? 'hot' : '' }), lit: false }));
    const el = o.upright
        ? h ('div', { class: 'gled gled-up' + (block.on ? '' : ' dark') },
            h ('div', { class: 'gled-col' }, lamps.map ((x, i) => h ('div', { class: 'gled-one' }, h ('span', { text: String (marks[i]) }), x.el))),
            h ('div', { class: 'gled-vcap', 'aria-label': 'Gain reduction dB' }, 'GAIN REDUCTION'.split ('').map ((c) => h ('span', { text: c === ' ' ? '\u00a0' : c })), h ('span', { class: 'db', text: 'dB' })))
        : h ('div', { class: 'gled' + (block.on ? '' : ' dark') },
            h ('div', { class: 'gled-cap', text: 'GAIN REDUCTION dB' }),
            h ('div', { class: 'gled-row' }, lamps.map ((x, i) => h ('div', { class: 'gled-one' }, x.el, h ('span', { text: String (marks[i]) })))));
    const n = needles.get (key + '.leds') || { pos: 0, vel: 0, gr: 0, seed: needles.size, off: false };
    Object.assign (n, { el, leds: lamps, marks, look: 'leds', block, chain: fx ? Number (fx[1]) : -1, slot: fx ? Number (fx[2]) : ch ? Number (ch[2]) : out ? Number (out[2]) : -1, channel: ch ? Number (ch[1]) : -1, output: out ? Number (out[1]) : -1, rec: rec ? Number (rec[1]) : -1, seen: performance.now() });
    n.pos = 0;
    needles.set (key + '.leds', n);
    startNeedles();
    return el;
};

/** A column of lamps for the level coming out (the spatial chorus's OUTPUT LEVEL window, +5 at the top, -30 at the foot, as its
    panel prints them). In a chain it reads the effect's own meter (live "fxm", dB against its 0 dB mark); in a mixer effect slot,
    which has no meter of its own on the page, the slot's level (live "mix.fx", a peak) against the same mark. */
const levelMarks = [5, 3, 0, -3, -6, -10, -13, -16, -20, -30];
const levelWords = ['+5', '', '0 dB', '', '', '-10', '', '', '-20', '-30'];
const levelZero = 0.25;         // SpatialChorus::meterZero
const levelNow = (n, t) =>
{
    if (! n.block.on) return -100;
    if (GR.demo) return pretendLevel (t, n.seed) + 14;
    const l = GR.live || {};
    if (n.chain >= 0) { const m = ((l.fxm || [])[n.chain] || [])[n.slot]; return typeof m === 'number' ? m : -100; }
    if (n.mixfx >= 0) { const pk = l.mix && l.mix.fx ? l.mix.fx[n.mixfx] : 0; return pk > 0 ? 20 * Math.log10 (pk / levelZero) : -100; }
    return -100;
};
const levelColumn = (key, block) =>
{
    const fx = /^fx(\d+)\.(\d+)/.exec (key), mfx = /^mfx(\d+)\./.exec (key);
    const lamps = levelMarks.map (() => ({ el: h ('i'), lit: false }));
    const el = h ('div', { class: 'gdl' + (block.on ? '' : ' dark') },
        h ('div', { class: 'gdl-win' }, lamps.map ((x) => x.el)),
        h ('div', { class: 'gdl-scale' }, levelWords.map ((w) => w ? h ('span', { text: w }) : h ('span', { class: 'tri' }))));
    const n = needles.get (key + '.level') || { pos: -100, vel: 0, gr: 0, seed: needles.size, off: false };
    Object.assign (n, { el, level: lamps, look: 'level', block, chain: fx ? Number (fx[1]) : -1, slot: fx ? Number (fx[2]) : -1, mixfx: mfx ? Number (mfx[1]) : -1, channel: -1, output: -1, seen: performance.now() });
    needles.set (key + '.level', n);
    startNeedles();
    return el;
};

// ---------------------------------------------------------------- the faces

// One entry per effect type. A face is:
//   kind   compact (a compact pedal: the deck of knobs, then the body with the name and the big pad a foot presses, thumb screw), stomp (a pedal with a round or
//          square switch), round (a round pedal), rack (a studio unit), amp (an amp's control panel), amphead (an amp
//          head's gold panel), rocker (a pedal the foot tilts)
//   cls    the colours and finish, as a class in app.css ("The gear faces")
//   knob   the knob style: black, boss, ua, chrome, captop (black with a silver cap), red, knurl (small black, orange line), flat (plain black, white mark), skirt (numbered 1 to 10), gold, oxblood, cream, chicken, desk, grey, ivory (a cream pointer knob), white
//   title  the big word printed on it; sub, the small line under it. GENERIC WORDS ONLY in this file: the repository is
//          public, so no maker's name, model number or logo is written here. Tom's own names come from a file on his rig
//          (Documents/GigRig/Gear names.txt, docs/remote.md "Real names on the faces") and replace title and sub.
//   nameArt  'arc' (the name bent over a curve) or 'angular' (hollow straight-sided letters); treadName, the name on a treadle's own plate too
//   lay    what is on it, top to bottom: each entry a row. A row holds controls and boxes:
//            K (id, size, label, more)   a setting. size 'L' | 'M' | 'S'; more: { w: widget, marks, style, cap, ... }.
//                                        Widgets: knob (the default), btns, rot (a rotary switch; ring: true prints every choice round it however many), bat, lit, lcd, slider, treadle, foot (a small footswitch under a lamp).
//            COL (...), ROW (...), BOX (cls, ...)   boxes that stack or sit side by side
//            VU (look)        a meter for the gain reduction: 'amber', 'cream' (VU faces) or 'gr' (0 to 20 dB, left to right)
//            TITLE, PWR (how), LED   the name, the in/out switch and the lamp, when the gear has them in a certain place.
//                                    Left out, the frame puts them where that kind of gear usually has them.
//            NAME, BRAND      the name alone and the maker's line alone (BRAND draws nothing until Tom's file names a maker)
//            REEL, GAUGE (id), X (cls, text)   tape reels that turn, a needle that shows a setting, and plain decoration
//          Any setting left out is added as a small control on a last row, so a setting the effect gains later is never
//          lost from its face.
//   add    for a copy of real gear (docs/labels.md, "Copies of real gear"): the settings the original never had, drawn as plain
//          knobs on a strip under the face, so the face stays the original's own (Tom, 27 Dec 2026). With it, a setting the
//          face leaves out goes on that strip too.
//   m      how it is drawn small on the pedalboard: { k: shape, n: [the settings whose knobs are shown] }
const K = (id, s, n, more) => Object.assign ({ id, s, n }, more || {});
const ROW = (...kids) => ({ box: 'row', kids });
const COL = (...kids) => ({ box: 'col', kids });
const BOX = (cls, ...kids) => ({ box: cls, kids });
const VU = (look, words, more) => Object.assign ({ vu: look, words }, more || {});   // more: { rest: true } for a meter that is only lit (the effect has no reading for it), { lvl: true } for one that shows the effect's own level
const LEVEL = { level: true };        // a column of lamps for the level coming out (the spatial chorus)
const LADDER = { ladder: true };      // a row of lamps for how far a limiter is turning down (live "olim" for an output's limiter)
const PWR = (how, text) => ({ power: how, text });
/** A gain knob printed as the old limiter prints it: how far it is turned down from full, in dB (infinity at the left, 24 at
    the top, 0 fully up). 'top' is the setting's highest value. */
const DOWNFROM = (top) => ({ dots: true, taper: [[top - 50, 0], [top - 48, 1 / 8], [top - 36, 2 / 8], [top - 30, 3 / 8], [top - 24, 4 / 8], [top - 18, 5 / 8], [top - 12, 6 / 8], [top - 6, 7 / 8], [top, 1]],
                             marks: ['\u221e', '48', '36', '30', '24', '18', '12', '6', '0'].map ((t, i) => ({ f: i / 8, t })) });
const GAUGE = (id, words, marks) => ({ gauge: id, words, marks });
const X = (cls, text) => ({ deco: cls, text });
// The vibe console's knob scale as printed round its two knobs: MIN., the odd figures, MAX.
const UVMARKS = [{ f: 0, t: 'MIN.' }, { f: 0.1, t: '1' }, { f: 0.3, t: '3' }, { f: 0.5, t: '5' }, { f: 0.7, t: '7' }, { f: 0.9, t: '9' }, { f: 1, t: 'MAX.' }];
const TITLE = { title: true }, LED = { led: true }, REEL = { reel: true };
const NAME = { title: true, part: 'name' }, BRAND = { title: true, part: 'brand' };   // the name and the maker's line, when the gear prints them apart
// The steel plate's figures as its panel prints them: a decimal comma, "2 kHz", "0 dB".
const COMMA = (t) => String (t).replace ('.', ',');
const PLATEHZ = (x) => x >= 1000 ? COMMA ((x / 1000).toFixed (x >= 10000 ? 1 : 2).replace (/\.?0+$/, '')) + ' kHz' : Math.round (x) + ' Hz';
const PLATEDB = (x) => Math.abs (x) < 0.05 ? '0 dB' : (x > 0 ? '+' : '\u2212') + COMMA (Math.abs (x).toFixed (1)) + ' dB';
const NAMEB = { title: true, part: 'b' }, SUBLINE = { title: true, part: 'sub' };     // the name with no small line under it, and that small line alone
const SCALE = (top, steps) => Array.from ({ length: steps + 1 }, (x, i) => ({ f: i / steps, t: String (Math.round (top * i / steps)) }));   // a printed scale that is not the setting's own units
const DUAL = (outer, inner) => ({ box: 'dual', kids: [outer, inner] });     // two controls on one spindle: a switch ring with a knob inside it
const SL = (id, n, more) => K (id, 'S', n, Object.assign ({ w: 'slider' }, more || {}));
// The classic reverb's Chorus A (its ninth program, Tom 28 Dec 2026): as on the unit, Bass, Mid, Cross and Treble each become the level
// of one pair of voices, a straight fader (halfway = -6 dB). The fader keeps its place; only its name and figure change.
const VOICE = (n) => ({ alt: { when: (val) => Math.round (val ('program')) === 8, n: 'Voice ' + n,
                               text: (p, v) => { const g = toFrac (p, v); return g < 0.001 ? 'Off' : (20 * Math.log10 (g)).toFixed (1) + ' dB'; } } });


// ---- the saturator's faces (see FACES 'sat.*') and the band bar
GR.satTypes = ['Tape', 'Tube', 'Trans', 'Solid', 'Diode', 'Master', 'Fold'];          // the effect's own order (Saturator.cpp): only add at the end
GR.satFlavours = { Tape: ['7.5', '15', '30'], Tube: ['Smooth', 'Triode', 'Pentode'], Trans: ['Clean', 'Iron', 'Heavy'], Solid: ['Desk', 'Ge', 'Si'],
                   Diode: ['Si', 'Ge', 'LED'], Master: ['Soft', 'Even', 'Odd'], Fold: ['Soft', 'Hard', 'Wild'] };
const satLook = (cls, knob, title, sub, win, deco) =>
{
    const kind = { TAPE: 'Tape', VALVE: 'Tube', TRANSFORMER: 'Trans', 'CLASS A': 'Solid', DIODE: 'Diode', MASTER: 'Master', FOLD: 'Fold' }[title];
    const flav = (c) => GR.satFlavours[kind]['ABC'.indexOf (c)] || c;
    // Three rows: the gear's own window (name, Type, flavour, the reels or valves, the meter), the picked band's knobs, then a strip
    // for the whole unit. An X-Over shows only when there is a split for it to move (satFace leaves the others out).
    const mid = [COL (NAME, K ('bNtype', 'S', 'Type', { w: 'btns' }), K ('bNflav', 'S', title === 'TAPE' ? 'IPS' : 'Flavour', { w: 'btns', short: flav })),
                 deco ? BOX ('win', ...deco) : null, VU (title === 'MASTER' ? 'cream' : 'amber', 'DRIVE')].filter (Boolean);
    const knobs = [K ('bNdrive', 'L', 'Drive', { marks: SCALE (10, 10) }), K ('bNtone', 'M', 'Tone'),
                   COL (K ('bNlow', 'M', 'Low Cut'), K ('bNthump', 'S', 'Thump', { w: 'lit' })), COL (K ('bNhigh', 'M', 'High Cut'), K ('bNsteep', 'S', 'Steep', { w: 'lit' })),
                   K ('bNdyn', 'M', 'Dyn'), K ('bNmix', 'M', 'Mix'), K ('bNout', 'M', 'Out')];
    const whole = [BOX ('satall', K ('bands', 'S', 'Bands', { w: 'btns' }), K ('xlo', 'S', 'X-Over 1'), K ('xhi', 'S', 'X-Over 2'), K ('punish', 'S', 'Punish', { w: 'lit' }),
                        K ('auto', 'S', 'Auto', { w: 'lit' }), K ('level', 'S', 'Output'), PWR ('in'))];
    return { kind: 'rack', cls: cls + ' f-sat', knob, title, sub, sat: true, m: { k: 'rack', n: ['b1drive', 'b1tone', 'b1mix'], win: win === 'reels' ? 'reels' : win === 'valve' ? 'valve' : 'vu-right' },
             lay: [mid, knobs, whole] };
};
/** The band whose face is shown, per block on this screen. */
const satBandOf = (key) => Math.min ((GR.satBand || {})[key] || 0, 2);
const satFace = (block, key) =>
{
    const v = block.v || {}, bands = Math.round (v.bands || 0) + 1, b = Math.min (satBandOf (key), bands - 1);
    const type = GR.satTypes[Math.round (v['b' + (b + 1) + 'type'] || 0)] || 'Tape';
    const base = FACES['sat.' + type];
    const gone = (n) => n && ((n.id === 'xlo' && bands < 2) || (n.id === 'xhi' && bands < 3));
    const swap = (n) => Array.isArray (n) ? n.filter ((x) => ! gone (x)).map (swap) : n && n.id ? Object.assign ({}, n, { id: n.id.replace ('bN', 'b' + (b + 1)) })
                                                 : n && n.kids ? Object.assign ({}, n, { kids: swap (n.kids) }) : n;
    return Object.assign ({}, base, { lay: swap (base.lay), only: (id) => /^b\d/.test (id) ? false : ! gone ({ id }), band: b, bands });
};
/** The band bar over the face: each band a block of its own colour with its Type and Drive; tap one to show its face, drag a split to move that X-Over. */
const satBar = (key, block, o) =>
{
    const v = block.v || {}, bands = Math.round (v.bands || 0) + 1, pick = Math.min (satBandOf (key), bands - 1);
    const lo = Math.log (20), hi = Math.log (20000), at = (hz) => (Math.log (hz) - lo) / (hi - lo), hzAt = (f) => Math.exp (lo + f * (hi - lo));
    const xs = [v.xlo !== undefined ? v.xlo : 180, v.xhi !== undefined ? v.xhi : 4000].slice (0, bands - 1);
    const edges = [0].concat (xs.map (at), [1]);
    const cols = ['#e0a050', '#f0c070', '#8ab4e0'];
    const bar = h ('div', { class: 'sat-bar' });
    for (let b = 0; b < bands; ++b)
    {
        const type = GR.satTypes[Math.round (v['b' + (b + 1) + 'type'] || 0)] || 'Tape', drive = v['b' + (b + 1) + 'drive'] !== undefined ? v['b' + (b + 1) + 'drive'] : 4;
        const el = h ('button', { class: 'sat-band' + (b === pick ? ' on' : ''), onclick: () => { GR.satBand = Object.assign (GR.satBand || {}, { [key]: b }); GR.render(); } },
            h ('b', { text: (bands === 1 ? 'ALL' : ['LOW', bands === 2 ? 'HIGH' : 'MID', 'HIGH'][b]) + ' · ' + type }), h ('small', { text: 'Drive ' + Number (drive).toFixed (1) }),
            h ('i', { class: 'sat-drive' }));
        el.style.left = (edges[b] * 100).toFixed (2) + '%';
        el.style.width = ((edges[b + 1] - edges[b]) * 100).toFixed (2) + '%';
        el.style.setProperty ('--c', cols[b]);
        el.lastChild.style.width = Math.max (4, drive * 10).toFixed (0) + '%';
        bar.append (el);
    }
    xs.forEach ((hz, i) =>
    {
        const id = i === 0 ? 'xlo' : 'xhi', line = h ('div', { class: 'sat-x' }, h ('span', { text: hz >= 1000 ? (hz / 1000).toFixed (1) + ' kHz' : Math.round (hz) + ' Hz' }));
        line.style.left = (at (hz) * 100).toFixed (2) + '%';
        line.addEventListener ('pointerdown', (e) =>
        {
            e.preventDefault (); line.setPointerCapture (e.pointerId); GR.dragging = true;
            const r = bar.getBoundingClientRect ();
            const move = (ev) =>
            {
                const lim = id === 'xlo' ? [40, 1000] : [1000, 12000];
                const hz2 = Math.min (lim[1], Math.max (lim[0], hzAt ((ev.clientX - r.left) / r.width)));
                block.v[id] = Math.round (hz2); o.setParam (id, block.v[id]);
                line.style.left = (at (hz2) * 100).toFixed (2) + '%';
                line.firstChild.textContent = hz2 >= 1000 ? (hz2 / 1000).toFixed (1) + ' kHz' : Math.round (hz2) + ' Hz';
            };
            const up = () => { GR.dragging = false; line.removeEventListener ('pointermove', move); GR.render(); };
            line.addEventListener ('pointermove', move);
            line.addEventListener ('pointerup', up, { once: true });
            line.addEventListener ('pointercancel', up, { once: true });
        });
        bar.append (line);
    });
    return bar;
};

/** The blue overdrive's name as its box prints it (31 Dec 2026, against Tom's photo): letters a fifth wider than the round
    typeface's, the longer word half the body's width (the unit is a little under a hundredth of it), so the second word starts under the middle of the first; the small
    line under its end is half the name's height. `longer` and `cap` are in container units of the body. */
const BLUE_NAME = { longer: 56, cap: 14.7, stretch: 1.2 };
// The settings of the amp's own Reverb and Vibrato: on the combo's face only, left off every other capture's.
const VIB = ['reverb', 'vibrato', 'speed', 'intensity'];
// The bass head's own tone controls (1 Jan 2027): on the bass head's face only, left off every other capture's. And the
// guitar amps' four tone knobs, which the bass head's face leaves off in turn (its own Bass, Midrange and Treble are these).
const HEADTONE = ['hbass', 'hmid', 'hfreq', 'htreble', 'ultrahi', 'ultralo'];
const GTRTONE = ['bass', 'middle', 'treble', 'presence'];
const FACES =
{
    // ---- the studio units
    // The four compressors (27 Dec 2026, Tom: keep each one's own face; what the original never had sits on a row of knobs
    // under it, "add", so it reads as our addition): Mix and SC HPF on three of them, Attack, Release and Knee on the third.
    // Its Input and Output are printed as the original's are: how far the knob is turned DOWN from full, infinity at the
    // left, 24 at the top, 0 fully up (28 Dec 2026). The figure under each knob is still the gain in dB.
    comp: { kind: 'rack', cls: 'f-1176', knob: 'ua', title: 'PEAK LIMITER', sub: 'limiting amplifier', m: { k: 'rack', n: ['input', 'output'], win: 'vu', btns: 4 },
            lay: [[K ('input', 'L', 'Input', DOWNFROM (30)), K ('output', 'L', 'Output', DOWNFROM (20)),
                   COL (K ('attack', 'S', 'Attack', { marks: [1, 3, 5, 7] }), K ('release', 'S', 'Release', { marks: [1, 3, 5, 7] })),
                   K ('ratio', 'S', 'Ratio', { w: 'btns', col: true }),
                   COL (VU ('amber'), TITLE),
                   PWR ('meter')]],
            add: [K ('mix', 'M', 'Mix'), K ('listencut', 'M', 'SC HPF'), K ('circuit', 'M', 'Circuit', { w: 'bat' })] },
    la2a: { kind: 'rack', cls: 'f-opto', knob: 'black', title: 'LEVELING AMPLIFIER', m: { k: 'rack', n: ['gain', 'reduction'], win: 'vu-mid' },
            lay: [[COL (TITLE, ROW (K ('mode', 'S', '', { w: 'bat', ends: ['Compress', 'Limit'] }), K ('gain', 'L', 'Gain', { marks: SCALE (100, 10) }))),
                   VU ('cream'),
                   K ('reduction', 'L', 'Peak Reduction', { marks: SCALE (100, 10) }),
                   PWR ('bat')]],
            add: [K ('listencut', 'M', 'SC HPF')] },
    // ---- the two studio equalisers a channel's EQ place can hold in place of the curve EQ (28 Dec 2026; docs/mixer.md, "Three kinds of channel EQ")
    // The passive program equaliser, as the photograph in its own manual has it: the four big dials along the top with ATTEN SEL
    // at the top right; under them the IN / OUT key, CPS, BANDWIDTH, KCS, the pilot lamp and its switch. HPF, Drive and Out are ours.
    programeq: { kind: 'rack', cls: 'f-passive', knob: 'skirted', title: 'PROGRAM EQUALIZER', m: { k: 'rack', n: ['lowboost', 'lowatten', 'highboost', 'highatten'] },
            lay: [[BOX ('pq-left', TITLE, K ('eqin', 'S', '', { w: 'bat', ends: ['', 'IN'] })),
                   BOX ('pq-sect', ROW (K ('lowboost', 'L', 'BOOST', { marks: SCALE (10, 10) }), K ('lowatten', 'L', 'ATTEN', { marks: SCALE (10, 10) })),
                        K ('cps', 'M', 'CPS', { w: 'rot', style: 'chicken', detent: 30 }), X ('pq-leg', 'LOW FREQUENCY')),
                   BOX ('pq-mid', X ('pq-gap'), ROW (X ('pq-tiny', 'SHARP'), K ('bandwidth', 'L', '', { marks: SCALE (10, 10) }), X ('pq-tiny', 'BROAD')), X ('pq-leg', 'BANDWIDTH')),
                   BOX ('pq-sect', ROW (K ('highboost', 'L', 'BOOST', { marks: SCALE (10, 10) }), K ('highatten', 'L', 'ATTEN', { marks: SCALE (10, 10) })),
                        K ('kcs', 'M', 'KCS', { w: 'rot', style: 'chicken', detent: 30 }), X ('pq-leg', 'HIGH FREQUENCY')),
                   BOX ('pq-right', K ('attensel', 'M', 'ATTEN SEL', { w: 'rot', style: 'chicken', detent: 30 }), PWR ('bat'))]],
            add: [K ('hpf', 'M', 'HPF'), K ('drive', 'M', 'Drive'), K ('out', 'M', 'Out')] },
    // The console channel equaliser, laid on its side as its one-unit rack version is: the red sensitivity knob, HIGH, the two
    // bands whose frequency switch is a ring round the gain knob, the blue filter knob, then EQL and phase. Auto and Out are ours.
    consoleeq: { kind: 'rack', cls: 'f-ceq', knob: 'winged', title: 'CHANNEL EQUALISER', m: { k: 'rack', n: ['gain', 'high', 'mid', 'low'], caps: ['#c3262e', '#7d8a96', '#7d8a96', '#7d8a96'] },
            // Laid out from a photograph of the module (28 Dec 2026): the red switch's LINE places run anticlockwise from +10 to -20, the three
            // gain knobs have their 0 at the bottom with + up the left and - up the right, and each frequency switch starts at OFF on the right
            // and steps clockwise round the bottom. Symbols stand over the bands in place of words, dots in place of lines.
            lay: [[BOX ('ceq-gain', { title: true, part: 'brand' },
                        K ('gain', 'L', 'LINE', { w: 'rot', cap: '#c3262e', detent: -15, turn: 75, unit: 'dB', mark: (c, i) => i % 2 ? '' : c })),
                   K ('high', 'L', 'High', { style: 'fluted', cls: 'dish', glyph: 'high', turn: 180, marks: [{ f: 0, t: '\u2013' }, { f: 0.5, t: '0' }, { f: 1, t: '+' }] }),
                   DUAL (K ('midfreq', 'L', 'Mid KHz', { w: 'rot', style: 'ring', glyph: 'bell', detent: 30, turn: 180, unit: 'KHz', mark: (c) => c === 'Off' ? 'OFF' : c.replace ('.', '\u00b7'),
                                extra: [{ f: -1 / 3, t: '\u2013' }, { f: -1 / 6, t: '' }, { f: 7 / 6, t: '' }, { f: 4 / 3, t: '+' }] }),
                         K ('mid', 'S', 'Mid', { style: 'fluted', turn: 180 })),
                   DUAL (K ('lowfreq', 'L', 'Low Hz', { w: 'rot', style: 'ring', glyph: 'low', detent: 30, turn: 150, unit: 'Hz', mark: (c) => c === 'Off' ? 'OFF' : c,
                                extra: [{ f: -0.5, t: '\u2013' }, { f: -0.25, t: '' }, { f: 1.25, t: '' }, { f: 1.5, t: '' }, { f: 1.75, t: '' }, { f: 2, t: '+' }] }),
                         K ('low', 'S', 'Low', { style: 'fluted', turn: 180 })),
                   K ('hpf', 'L', 'HPF Hz', { w: 'rot', cap: '#1f5f8f', cls: 'dish', glyph: 'hpf', detent: 30, turn: 150, unit: 'Hz', mark: (c) => c === 'Off' ? 'OFF' : c }),
                   COL (K ('phase', 'S', 'Phase', { w: 'lit', cls: 'ceq-key ceq-small', ends: ['PHASE', 'PHASE'] }), K ('eql', 'S', 'EQL', { w: 'lit', cls: 'ceq-key', ends: ['EQL', 'EQL'] }),
                        { title: true, part: 'name' }),
                   PWR ('latch')]],
            add: [K ('auto', 'M', 'Auto', { w: 'lit' }), K ('out', 'M', 'Out')] },
    // The channel compressor (28 Dec 2026, now the original inside as well): the 1970s VCA unit's three knobs printed as its
    // panel prints them. Threshold in volts (.01 to 3: 0 dB here is taken as +18 on its scale), Compression with 4 at the
    // top and infinity fully up, Output Gain from -20 to +20; its two threshold lamps under the word, POWER, the METER
    // buttons and its amber meter in decibels, which rests at 0 and swings left by the gain change. Under the face, ours:
    // Auto (the original's own timing; off is Manual, with the Attack, Release and Knee of before), SC HPF and the Key.
    mixcomp: { kind: 'rack', cls: 'f-vca', knob: 'captop', title: 'COMPRESSOR', sub: 'limiter', m: { k: 'rack', n: ['threshold', 'ratio', 'makeup'], win: 'vu-right' },
            lay: [[COL (ROW (COL (X ('kcap', 'Threshold'), X ('lamps'),
                                  K ('threshold', 'L', 'Threshold', { cls: 'nocap', dots: true, marks: [['.01', -55.8], ['.03', -46.2], ['.1', -35.8], ['.3', -26.2], ['1', -15.8], ['3', -6.2]].map (([t, db]) => ({ f: (db + 60) / 60, t })) })),
                             K ('ratio', 'L', 'Compression', { dots: true, taper: [[1, 0], [1.5, 1 / 8], [2, 2 / 8], [3, 3 / 8], [4, 4 / 8], [6, 5 / 8], [10, 6 / 8], [20, 7 / 8], [21, 1]],
                                 marks: ['1', '1.5', '2', '3', '4', '6', '10', '20', '\u221e'].map ((t, i) => ({ f: i / 8, t })) }),
                             K ('makeup', 'L', 'Output Gain', { dots: true, taper: [[-20, 0], [0, 0.5], [20, 0.94], [24, 1]], marks: [[-20, 0], [-10, 0.25], [0, 0.5], [10, 0.72], [20, 0.94]].map (([v, f]) => ({ f, t: (v > 0 ? '+' : '') + v })) })),
                        ROW (PWR ('in', 'POWER'), X ('meterbtns'))),
                   COL (VU ('db'), TITLE)]],
            add: [K ('auto', 'M', 'Auto', { w: 'bat', ends: ['Manual', 'Auto'] }),
                  K ('attack', 'M', 'Attack', { rests: (val) => val ('auto') >= 0.5 }), K ('release', 'M', 'Release', { rests: (val) => val ('auto') >= 0.5 }),
                  K ('knee', 'M', 'Knee'), K ('listencut', 'M', 'SC HPF')] },
    // The bus compressor, as the rack module of it is printed (28 Dec 2026, from Tom's photo): Threshold -20 to +20 (its 0 is
    // 18 dB under full level here), Make Up, Attack .1 to 30 ms, Release .1 .2 .4 .8 1.6 Auto, Ratio 1.5 2 3 4 5 10, and the
    // module's HPF with its six places. The desk unit's own .3, .6 and 1.2 s releases are kept for mixes saved with them
    // and drawn only while one is in use. Mix and Auto Make Up are ours, under the face.
    buscomp: { kind: 'rack', cls: 'f-bus', knob: 'desk', title: 'BUS COMPRESSOR', sub: 'stereo', m: { k: 'rack', n: ['threshold', 'attack', 'ratio'], win: 'vu-left', caps: ['#5b8fd0', '#5b8fd0', '#5b8fd0'] },
            lay: [[COL (TITLE, VU ('grd')),
                   BOX ('frame', COL (K ('threshold', 'M', 'Threshold', { cap: '#5b8fd0', marks: [{ f: 2 / 42, t: '-20' }, { f: 22 / 42, t: '0' }, { f: 1, t: '+20' }] }),
                                      K ('makeup', 'M', 'Make Up', { cap: '#5b8fd0', marks: [{ f: 0, t: '0' }, { f: 1, t: '+20' }] })),
                                 COL (K ('attack', 'M', 'Attack', { w: 'rot', sweep: 90, short: (c) => c.replace (' ms', '').replace (/^0\./, '.'), say: (x) => ['0.1', '0.3', '1', '3', '10', '30'][Math.round (x)] + ' ms', cap: '#5b8fd0' }),
                                      K ('release', 'M', 'Release', { w: 'rot', sweep: 90, order: [0, 5, 1, 6, 2, 7, 3, 8, 4], old: [1, 2, 3], short: (c) => c.replace (' s', '').replace (/^0\./, '.').replace ('Auto', 'AUTO'), cap: '#5b8fd0' })),
                                 COL (K ('ratio', 'M', 'Ratio', { w: 'rot', sweep: 90, order: [3, 0, 4, 1, 5, 2], cap: '#5b8fd0' }),
                                      K ('listencut', 'M', 'HPF', { cap: '#5b8fd0', sweep: 90, stops: [20, 30, 60, 105, 125, 185], marks: ['OFF', '30', '60', '105', '125', '185'].map ((t, i) => ({ f: i / 5, t })) }))),
                   PWR ('lit', 'IN')]],
            add: [K ('mix', 'M', 'Mix'), K ('automakeup', 'M', 'Auto Make Up', { w: 'bat', ends: ['Off', 'On'] })] },
    tape: { kind: 'rack', cls: 'f-tape', knob: 'grey', title: 'TAPE MACHINE', sub: 'multichannel recorder', m: { k: 'rack', n: ['drive', 'level'], win: 'reels' },
            lay: [[BOX ('deck', REEL, X ('heads'), REEL)],
                  [COL (NAME, K ('speed', 'S', 'IPS', { w: 'btns', short: (c) => c.replace (' ips', '') })),
                   K ('drive', 'M', 'Input', { marks: SCALE (10, 2) }), COL (VU ('amber', 'LEVEL', { rest: true }), PWR ('in', 'REPRO')), K ('level', 'M', 'Output', { marks: [-12, 0, 12] })]] },
    // ---- the saturator (28 Dec 2026): one face per Type, drawn for the band picked on the band bar over it. 'bN' in an id
    // stands for that band (satFace swaps it in). The top row is the same on every face: Bands, the two X-Overs, Punish, Auto, Output.
    'sat.Tape':   satLook ('f-tape', 'grey', 'TAPE', 'saturation', 'reels', [BOX ('deck', REEL, X ('heads'), REEL)]),
    'sat.Tube':   satLook ('f-valve', 'chicken', 'VALVE', 'saturation', 'valve', [X ('valve'), X ('valve'), X ('valve')]),
    'sat.Trans':  satLook ('f-console', 'desk', 'TRANSFORMER', 'line amplifier', 'vu', null),
    'sat.Solid':  satLook ('f-vca', 'captop', 'CLASS A', 'input channel', 'vu', null),
    'sat.Diode':  satLook ('f-black', 'chrome', 'DIODE', 'clipper', 'vu', null),
    'sat.Master': satLook ('f-opto', 'black', 'MASTER', 'bus saturation', 'vu', null),
    'sat.Fold':   satLook ('f-black', 'red', 'FOLD', 'wave folder', 'vu', null),
    warmth: { kind: 'rack', cls: 'f-valve', knob: 'chicken', title: 'VALVE PREAMP', m: { k: 'rack', n: ['drive', 'colour', 'level'], win: 'valve' },
            lay: [[K ('drive', 'L', 'Drive'), K ('colour', 'M', 'Colour'), K ('level', 'M', 'Level'), K ('mix', 'M', 'Mix'), X ('valve')]] },
    // The source enhancer (28 Dec 2026, from the unit's manual): Engage, Time Constant, RMS/Peak, Threshold printed -18 to +12 (dBu,
    // -3 at twelve o'clock), the green Active lamp the sound lights (live mix.lamp / fxl), Depth printed 0 to -20 (-10 at twelve).
    // Our SC Filter sits on the strip under it.
    enhancer: { kind: 'rack', cls: 'f-rnd', knob: 'cream', title: 'SOURCE ENHANCER', sub: 'primary source', m: { k: 'rack', n: ['time', 'threshold', 'depth'], caps: ['#c81f2b', '', ''] },
            lay: [[TITLE, PWR ('lit', 'ENGAGE'), K ('time', 'L', 'Time Constant', { w: 'rot', style: 'red', short: (c) => c.charAt (0) }),
                   K ('mode', 'S', 'RMS / Peak', { w: 'lit', ends: ['RMS', 'PEAK'] }),
                   K ('threshold', 'M', 'Threshold', { marks: [{ f: 0, t: '-18' }, { f: 0.5, t: '-3' }, { f: 1, t: '+12' }],
                                                     say: (x) => { const u = Math.round (x + 24); return (u > 0 ? '+' : '') + u + ' dBu'; } }),
                   COL (X ('act'), X ('cap', 'Active')),
                   K ('depth', 'M', 'Depth', { marks: [{ f: 0, t: '0' }, { f: 0.5, t: '-10' }, { f: 1, t: '-20' }],
                                             say: (x) => x < 0.05 ? '0 dB' : '\u2212' + Number (x).toFixed (1) + ' dB' })]],
            add: [K ('listen', 'S', 'SC Filter', { w: 'lit' })] },
    // The de-esser (30 Dec 2026, Tom: match the original's face exactly), the classic studio module as its photo shows it: a tall
    // black panel, the maker's mark and model at its head (only from Tom's Gear names.txt), ten red GAIN REDUCTION lamps down the
    // left (live mix.dess on a channel, fxm in a chain), the IN and MODE push buttons with their red lamps (HF ONLY), the yellow
    // FREQUENCY knob (800Hz, 1.8K, 2.5K at twelve, 4K, 8KHz) and the black RANGE knob (0dB, the NORM wedge, 10, 20dB). It has
    // nothing we added, so no strip under it.
    deesser: { kind: 'module', cls: 'f-dess', knob: 'dsblack', title: 'DE-ESSER', m: { k: 'rack', n: ['frequency', 'range'], win: 'leds', caps: ['#e9e04a', ''] },
            lay: [[X ('dstop')],
                  [COL ({ ladder: true, opts: { upright: true, marks: [1, 2, 3, 4, 6, 8, 10, 12, 15, 20] } }),
                   COL (PWR ('dsin', 'IN'), K ('mode', 'S', 'MODE', { w: 'dsbtn', ends: ['', 'HF ONLY'] }))],
                  [K ('frequency', 'L', 'FREQUENCY', { style: 'dsyellow', taper: [[800, 0], [1800, 0.3], [2500, 0.5], [4000, 0.7], [8000, 1]],
                                                      marks: [{ f: 0, t: '800Hz' }, { f: 0.3, t: '1.8K' }, { f: 0.5, t: '2.5K' }, { f: 0.7, t: '4K' }, { f: 1, t: '8KHz' }] })],
                  [K ('range', 'L', 'RANGE', { style: 'dsblack', taper: [[0, 0], [10, 0.6], [20, 1]], cls: 'gx-norm',
                                              marks: [{ f: 0, t: '0dB' }, { f: 0.3, t: 'NORM', r: 58, anchor: 'end' }, { f: 0.6, t: '10' }, { f: 1, t: '20dB' }] })],
                  [X ('dsfoot')]] },
    // ---- the recording mix's master chain (28 Dec 2026). The mastering limiter, as the best-known look-ahead limiter's panel
    // has it: Threshold, Out Ceiling and Release, its Auto release, and the reduction on a row of lamps.
    masterlimit: { kind: 'rack', cls: 'f-black', knob: 'chrome', title: 'MASTERING LIMITER', sub: 'look-ahead', m: { k: 'rack', n: ['threshold', 'ceiling', 'release'], win: 'leds' },
            lay: [[K ('threshold', 'L', 'Threshold'), K ('ceiling', 'L', 'Out Ceiling'), COL (K ('release', 'M', 'Release'), K ('auto', 'S', 'Auto', { w: 'lit' })), LADDER]] },
    // The inflator, as the plug-in's own panel: Input, Effect and Curve, the Clip 0 dB and Band Split switches, Output, and
    // Effect In (the block's own switch).
    inflate: { kind: 'rack', cls: 'f-console', knob: 'desk', title: 'INFLATOR', sub: 'loudness and life', m: { k: 'rack', n: ['input', 'effect', 'curve', 'output'], win: 'vu-right' },
            lay: [[TITLE, K ('input', 'M', 'Input'), K ('effect', 'L', 'Effect'), K ('curve', 'L', 'Curve'),
                   COL (K ('clip', 'S', 'Clip 0dB', { w: 'lit' }), K ('split', 'S', 'Band Split', { w: 'lit' })), K ('output', 'M', 'Output'), PWR ('lit', 'EFFECT IN')]] },
    // The mid-side EQ (after the free equaliser Tom uses): a bar of six bands over the face of the band picked (msFace swaps
    // 'bN' for that band), then Width and Out for the whole unit.
    mseq: { kind: 'rack', cls: 'f-black f-ms', knob: 'chrome', title: 'MID / SIDE EQ', sub: 'six band', ms: true, m: { k: 'rack', n: ['b2g', 'b3g', 'b4g', 'b5g'], win: 'lcd' },
            lay: [[COL (K ('bNon', 'S', 'On', { w: 'lit' }), K ('bNtype', 'S', 'Type', { w: 'btns' })), K ('bNst', 'S', 'St', { w: 'btns' }),
                   K ('bNf', 'L', 'Freq'), K ('bNg', 'L', 'Gain'), K ('bNq', 'M', 'Q')],
                  [K ('width', 'M', 'Width'), K ('out', 'M', 'Out'), PWR ('in')]] },
    // The two clean mastering compressors (Tom's mix bus, 28 Dec 2026), as the free digital compressor he uses lays its panel out:
    // the gain control row (Threshold, Peak Crest, Soft Knee, Ratio), the timing row (Attack, Release Peak, Release RMS), Low Freq
    // Relax and Stereo Diff, and the output row (Makeup, Dry Mix, Output), its reduction on lamps. Drawn from memory: to check
    // against a picture of the plug-in.
    cleancomp: { kind: 'rack', cls: 'f-black f-slate', knob: 'chrome', title: 'MASTERING COMPRESSOR', sub: 'peak + rms', m: { k: 'rack', n: ['threshold', 'ratio', 'attack', 'makeup'], win: 'leds' },
            lay: [[K ('threshold', 'L', 'Threshold'), K ('crest', 'M', 'Peak Crest'), K ('knee', 'M', 'Soft Knee'), K ('ratio', 'L', 'Ratio'), LADDER],
                  [K ('attack', 'M', 'Attack'), K ('relpeak', 'M', 'Release Peak'), K ('relrms', 'M', 'Release RMS'),
                   COL (K ('relax', 'S', 'Low Freq Relax'), K ('slope', 'S', 'Slope', { w: 'btns' })), K ('diff', 'S', 'Stereo Diff'),
                   K ('makeup', 'M', 'Makeup'), K ('dry', 'S', 'Dry Mix'), K ('output', 'M', 'Output'), PWR ('in')]] },
    // The high lift, as the two-knob plug-in has it: Mid Air and High Air, Link between them, and Trim. From memory, as above.
    air: { kind: 'rack', cls: 'f-air', knob: 'black', title: 'AIR', sub: 'dynamic high lift', m: { k: 'rack', n: ['mid', 'high'], win: 'vu-right' },
            lay: [[K ('mid', 'L', 'Mid Air'), K ('link', 'S', 'Link', { w: 'lit' }), K ('high', 'L', 'High Air'), K ('trim', 'M', 'Trim'), PWR ('lit', 'IN')]] },
    // The clipper before the limiter: Input, Ceiling, Knee, Output, and how much it shaves on lamps.
    clipper: { kind: 'rack', cls: 'f-black', knob: 'chrome', title: 'CLIPPER', sub: 'before the limiter', m: { k: 'rack', n: ['input', 'ceiling', 'knee'], win: 'leds' },
            lay: [[K ('input', 'M', 'Input'), K ('ceiling', 'L', 'Ceiling'), K ('knee', 'M', 'Knee'), K ('output', 'M', 'Output'), LADDER, PWR ('in')]] },
    limiter: { kind: 'rack', cls: 'f-black', knob: 'chrome', title: 'LIMITER', sub: 'brick wall', m: { k: 'rack', n: ['ceiling', 'release'], win: 'leds' },
            lay: [[K ('ceiling', 'L', 'Ceiling'), K ('release', 'L', 'Release'), LADDER]] },
    linedelay: { kind: 'rack', cls: 'f-black', knob: 'chrome', title: 'DELAY LINE', sub: 'speaker time', m: { k: 'rack', n: ['ms'], win: 'lcd' }, lay: [[K ('ms', 'L', 'Delay')]] },
    peq: { kind: 'rack', cls: 'f-console', knob: 'desk', title: 'CHANNEL EQ', sub: 'four band', m: { k: 'rack', n: ['low', 'lmg', 'hmg', 'high'], caps: ['#8a6248', '#5b8fd0', '#4f9a5e', '#c94a4f'] },
           lay: [[BOX ('band', X ('tag', 'LF'), K ('low', 'M', 'dB', { cap: '#8a6248' })),
                  BOX ('band', X ('tag', 'LMF'), ROW (K ('lmg', 'M', 'dB', { cap: '#5b8fd0' }), K ('lmf', 'M', 'Hz', { cap: '#5b8fd0' }))),
                  BOX ('band', X ('tag', 'HMF'), ROW (K ('hmg', 'M', 'dB', { cap: '#4f9a5e' }), K ('hmf', 'M', 'Hz', { cap: '#4f9a5e' }))),
                  BOX ('band', X ('tag', 'HF'), K ('high', 'M', 'dB', { cap: '#c94a4f' })),
                  COL (TITLE, PWR ('lit', 'IN'))],
                 [K ('lowcut', 'S', 'HPF', { cap: '#22252a' }), K ('width', 'S', 'Mids Q', { cap: '#e9e9e4' }), K ('highcut', 'S', 'LPF', { cap: '#22252a' }), K ('level', 'S', 'Level', { cap: '#e9e9e4' })]] },
    notches: { kind: 'rack', cls: 'f-black', knob: 'chrome', title: 'NOTCH FILTERS', sub: 'six band', m: { k: 'rack', n: ['n1f', 'n2f', 'n3f', 'n4f'] },
           lay: [[1, 2, 3].map ((i) => [K ('n' + i + 'f', 'S', 'N' + i), K ('n' + i + 'g', 'S', 'N' + i + ' Cut')]).flat(),
                 [4, 5, 6].map ((i) => [K ('n' + i + 'f', 'S', 'N' + i), K ('n' + i + 'g', 'S', 'N' + i + ' Cut')]).flat().concat ([K ('width', 'S', 'Q')])] },
    plate: { kind: 'rack', cls: 'f-plate', knob: 'black', title: 'PLATE', sub: 'plate reverb', m: { k: 'rack', n: ['predelay', 'reverb'], win: 'vu' },
             lay: [[BOX ('sect', X ('sec', 'Reverberation Time'), SL ('decay', '', { cls: 'gs-gauge' })),
                    BOX ('sect', X ('sec', 'Input Filter'), K ('lowcut', 'S', 'HPF'), K ('width', 'S', 'Width')),
                    COL (NAME, BRAND, PWR ('bat')),
                    BOX ('sect', X ('sec', 'Equalizer'), K ('tone', 'S', 'Tone', { marks: SCALE (10, 2) })),
                    COL (VU ('cream', 'LEVEL', { rest: true }), BOX ('sect', X ('sec', 'Blend'), ROW (K ('predelay', 'S', 'Pre Delay', { marks: [0, 150] }), K ('reverb', 'S', 'Mix', { marks: SCALE (100, 1) }))))]] },
    // The steel plate reverb (28 Dec 2026): the plug-in copy's panel, part for part, from Tom's photo of it. Plate Select, three
    // time gauges with their - and + buttons, the Input Filter's slider, Stereo, the name with its red badge, lamp and switch,
    // Mod, the Equalizer with its Out / In switch and shelf signs, the meter and Blend. Each knob's figure is printed over it,
    // where the panel prints the figure at twelve o'clock. Nothing on it is ours, so there is no strip under it.
    steelplate: { kind: 'rack', cls: 'f-steel', knob: 'black', title: 'PLATE', sub: 'steel plate reverb', m: { k: 'rack', n: ['timeb', 'width', 'predelay', 'reverb'], win: 'vu' },
             lay: [[COL (BOX ('sect', X ('sec', 'Plate Select'), K ('plate', 'M', 'Plate Select', { w: 'pointer' })),
                         X ('fuse', '100\u00f7130V \u223c 0,5A\n190\u00f7260V \u223c 0,25A')),
                    COL (BOX ('sect', X ('sec', 'Reverberation Time'),
                              ROW (K ('timea', 'S', 'Time A', { w: 'tgauge', dim: (val) => Math.round (val ('plate')) !== 0 }),
                                   K ('timeb', 'S', 'Time B', { w: 'tgauge', dim: (val) => Math.round (val ('plate')) !== 1 }),
                                   K ('timec', 'S', 'Time C', { w: 'tgauge', dim: (val) => Math.round (val ('plate')) !== 2 }))),
                         BOX ('sect', ROW (X ('sec red', '12 dB'), X ('sec', 'Input Filter'), X ('sec thin', '80 Hz')),
                              K ('filter', 'S', 'Input Filter', { w: 'hslide', red: (i) => i >= 1 && i <= 6, short: (c) => c === 'Off' ? 'OFF' : c.replace ('-', '\u2212') }))),
                    BOX ('sect', X ('sec', 'Stereo'), K ('width', 'S', 'Width', { marks: [0, 100], say: (x) => Math.round (x) + ' %' }), X ('rule'),
                         K ('balance', 'S', 'Balance', { marks: [{ f: 0, t: 'L' }, { f: 1, t: 'R' }], say: (x) => Math.abs (x) < 0.5 ? 'C' : (x < 0 ? 'L ' : 'R ') + Math.round (Math.abs (x)) })),
                    COL (NAMEB, BRAND, X ('lines', 'Nachhallplatte\nPlate Reverb'), PWR ('bat'), SUBLINE),
                    BOX ('sect', X ('sec', 'Mod'), K ('rate', 'S', 'Rate', { marks: [{ f: 0, t: '0,01' }, { f: 1, t: '1' }], say: (x) => COMMA (Number (x).toFixed (2).replace (/0$/, '')) + ' Hz' }), X ('rule'),
                         K ('depth', 'S', 'Depth', { marks: [0, 10], say: (x) => COMMA (Number (x).toFixed (1).replace (/\.0$/, '')) + ' c' })),
                    BOX ('sect', X ('sec', 'Equalizer'), K ('eq', 'S', 'Equalizer', { w: 'bat', ends: ['Out', 'In'] }),
                         ROW (COL (X ('shelf lo'), K ('lofreq', 'S', 'LF', { cls: 'nocap', marks: [{ f: 0, t: '20' }, { f: 1, t: '2k' }], say: PLATEHZ }), X ('rule'),
                                   K ('logain', 'S', 'LF Gain', { print: 'Gain', marks: [{ f: 0, t: '\u221212' }, { f: 1, t: '+12' }], say: PLATEDB })),
                              X ('upright'),
                              COL (X ('shelf hi'), K ('hifreq', 'S', 'HF', { cls: 'nocap', marks: [{ f: 0, t: '0,2' }, { f: 1, t: '20' }], say: PLATEHZ }), X ('rule'),
                                   K ('higain', 'S', 'HF Gain', { print: 'Gain', marks: [{ f: 0, t: '\u221212' }, { f: 1, t: '+12' }], say: PLATEDB })))),
                    COL (VU ('cream', ' ', { lvl: true }),
                         BOX ('sect', X ('sec', 'Blend'), ROW (K ('predelay', 'S', 'Pre Delay', { marks: [0, 250], say: (x) => Math.round (x) + ' ms' }), X ('upright'),
                                                               COL (X ('wetsolo', 'Wet Solo'), K ('reverb', 'S', 'Mix', { marks: [0, { f: 1.1, t: '%' }, 100], say: (x) => Math.round (x) + ' %' })))))]] },
    // The simple room reverb (25 Nov 2026). It wore the classic remote's look until the classic digital reverb was built (27 Dec 2026);
    // now a plain dark unit, so the cream remote belongs to the classic one.
    room: { kind: 'rack', cls: 'f-black', knob: 'chrome', title: 'ROOM', sub: 'simple reverb', m: { k: 'rack', n: ['decay', 'reverb'], win: 'lcd' },
            lay: [[COL (TITLE, K ('size', 'M', 'Size', { w: 'lcd' }), PWR ('in')),
                   K ('decay', 'L', 'Decay'), K ('reverb', 'L', 'Mix'), K ('tone', 'M', 'Tone'), K ('lowcut', 'M', 'HPF'), K ('width', 'M', 'Width')]] },
    // The classic digital reverb (27 Dec 2026, Tom: copy the old studio unit's look): its cream remote, red digits for the
    // program, the six faders it had (Bass, Mid, Xover, Treble, Depth, Pre), then the rest as small knobs and lit buttons.
    classicverb: { kind: 'rack', cls: 'f-remote', knob: 'grey', title: 'DIGITAL REVERB', sub: 'remote', m: { k: 'rack', n: [], win: 'remote' },
            lay: [[COL (TITLE, K ('program', 'M', 'Program', { w: 'lcd' }), PWR ('in')),
                   BOX ('faders', SL ('bass', 'Bass', VOICE (1)), SL ('mid', 'Mid', VOICE (2)), SL ('xover', 'Cross', VOICE (3))),
                   BOX ('faders', SL ('treble', 'Treble', VOICE (4)), SL ('depth', 'Depth'), SL ('predelay', 'Pre-Dly'))],
                  [K ('reverb', 'M', 'Mix'), K ('diff', 'S', 'Diff'), K ('mod', 'S', 'Mode Enh'), K ('lowcut', 'S', 'HPF'), K ('width', 'S', 'Width'),
                   K ('decayopt', 'S', 'Decay Opt', { w: 'lit' }), K ('vintage', 'S', 'Vintage', { w: 'lit' }), K ('freeze', 'S', 'Freeze', { w: 'lit' })]],
                   // Not on the unit (28 Dec 2026, Tom's front, back and room reverbs): early reflections and tail apart, on the plain strip.
                   add: [K ('split', 'S', 'E/L', { w: 'lit' }), K ('early', 'M', 'Early')] },
    // The fuller reverb and delay (18 Dec 2026): two dark studio units, for the mixer's effect slots and any chain.
    hall: { kind: 'rack', cls: 'f-hall', knob: 'grey', title: 'HALL', sub: 'studio reverb', m: { k: 'rack', n: ['decay', 'reverb'], win: 'lcd' },
            lay: [[COL (TITLE, K ('space', 'M', 'Space', { w: 'lcd' }), PWR ('in')),
                   K ('decay', 'L', 'Decay'), K ('predelay', 'M', 'Pre'), K ('size', 'M', 'Size'), K ('reverb', 'L', 'Mix')],
                  [K ('early', 'S', 'Early'), K ('lowx', 'S', 'Low x'), K ('tone', 'S', 'Tone'), K ('lowcut', 'S', 'HPF'), K ('mod', 'S', 'Mod'), K ('diff', 'S', 'Diff'), K ('width', 'S', 'Width')]] },
    studiodelay: { kind: 'rack', cls: 'f-sdly', knob: 'grey', title: 'STUDIO DELAY', sub: 'duck and smear', m: { k: 'rack', n: ['time', 'feedback', 'mix'], win: 'lcd' },
                   lay: [[COL (TITLE, K ('division', 'M', 'Div', { w: 'lcd' }), PWR ('in')),
                          K ('time', 'L', 'Time'), K ('feedback', 'M', 'Fdbk'), K ('duck', 'M', 'Duck'), K ('mix', 'L', 'Mix')],
                         [K ('follow', 'S', 'Sync', { w: 'bat' }), K ('lowcut', 'S', 'HPF'), K ('highcut', 'S', 'LPF'), K ('drive', 'S', 'Drive'), K ('diff', 'S', 'Diff'), K ('mod', 'S', 'Mod'), K ('modrate', 'S', 'Rate'), K ('width', 'S', 'Width')]] },
    // The delays from Tom's table (28 Dec 2026). The dynamic digital delay: a black rack with a white box round each section,
    // red figures and lit keys, the sections and key names the unit's own (Delay, Feedback, and Modulation's three: Delay, Pan, Dyn).
    dyndelay: { kind: 'rack', cls: 'f-dyn f-2u', knob: 'grey', title: 'DYNAMIC DIGITAL DELAY', sub: 'duck, pan and sweep', m: { k: 'rack', n: ['time', 'feedback', 'mix'], win: 'lcd' },
                lay: [[BOX ('dsec', X ('sec', 'Delay'), ROW (K ('time', 'L', 'Delay'), COL (K ('dmod', 'S', 'Mod', { w: 'lit' }), K ('follow', 'S', 'Sync', { w: 'lit' }))), K ('division', 'S', 'Div', { w: 'lcd' })),
                       BOX ('dsec', X ('sec', 'Feedback'), ROW (K ('feedback', 'L', 'Level'), COL (K ('fbhigh', 'S', 'High', { w: 'lcd' }), K ('fblow', 'S', 'Low', { w: 'lcd' })), K ('fbinv', 'S', 'F.Back Inv', { w: 'lit' }))),
                       BOX ('dsec', TITLE, ROW (K ('mix', 'L', 'Mix'), PWR ('lit', 'DELAY ON')))],
                      [BOX ('dsec', X ('sec', 'Modulation: Delay'), K ('dwave', 'S', 'Waveform', { w: 'lcd' }), ROW (K ('dspeed', 'M', 'Speed'), K ('ddepth', 'M', 'Depth'))),
                       BOX ('dsec', X ('sec', 'Modulation: Pan'), ROW (K ('pandelay', 'S', 'Delay', { w: 'lit' }), K ('panmod', 'S', 'Pan Mod', { w: 'lit' }), K ('pwave', 'S', 'Waveform', { w: 'lcd' })),
                            ROW (K ('pan', 'M', 'Pan', { marks: [{ f: 0, t: 'R' }, { f: 0.5, t: 'C' }, { f: 1, t: 'L' }] }), K ('pspeed', 'M', 'Speed'), K ('pdepth', 'M', 'Depth'))),
                       BOX ('dsec', X ('sec', 'Modulation: Dyn'), ROW (K ('dynmod', 'S', 'Dyn Mod', { w: 'lit' }), K ('reverse', 'S', 'Reverse', { w: 'lit' }), K ('dynwave', 'S', 'Waveform', { w: 'lcd' })),
                            ROW (K ('dynspeed', 'M', 'Speed'), K ('dyndepth', 'M', 'Depth'), K ('thresh', 'S', 'Thresh')))]] },
    // The digital delay processor (28 Dec 2026): the unit's panel left to right, Input, Feedback with its two keys, Output Mix, the delay with X2 and
    // Inf Rpt, then the VCO Sweep's four knobs. Sync, Div and Width are ours, on the plain strip.
    delayproc: { kind: 'rack', cls: 'f-dyn f-proc f-2u', knob: 'grey', title: 'DIGITAL DELAY PROCESSOR', sub: 'sweep and hold', m: { k: 'rack', n: ['time', 'feedback', 'mix'], win: 'lcd' },
                 // Two rack units, one over the other (Tom, 28 Dec 2026: the real unit is one long row, too long for a screen, so its
                 // controls are spread across two units in the unit's own order), each one row of controls; ours on the plain strip.
                 lay: [[BOX ('dsec', X ('sec', 'Input'), K ('input', 'M', 'Input')),
                        BOX ('dsec', X ('sec', 'Feedback'), ROW (K ('feedback', 'M', 'Feedback'), K ('fbinv', 'S', 'Fdbk Inv', { w: 'lit' }), K ('hicut', 'S', 'Hi Cut', { w: 'lit' }))),
                        BOX ('dsec', X ('sec', 'Output'), ROW (K ('mix', 'M', 'Output Mix'), K ('dlyinv', 'S', 'Dly Inv', { w: 'lit' }))),
                        BOX ('dname', TITLE, PWR ('lit', 'POWER'))],
                       [BOX ('dsec', X ('sec', 'VCO Sweep'), ROW (K ('manual', 'M', 'Manual', { marks: [{ f: 0, t: 'X.5' }, { f: 0.5, t: 'X1' }, { f: 1, t: 'X1.5' }] }), K ('depth', 'M', 'Depth'),
                                                              K ('waveform', 'M', 'Waveform', { marks: [{ f: 0, t: 'SINE' }, { f: 0.5, t: 'ENV' }, { f: 1, t: 'SQ' }] }), K ('rate', 'M', 'Rate'))),
                        BOX ('dsec', X ('sec', 'Delay'), ROW (BOX ('dled', K ('time', 'M', 'Delay')), K ('x2', 'S', 'X2', { w: 'lit' }), K ('rpt', 'S', 'Inf Rpt', { w: 'lit' })))],
                       [BOX ('plus', K ('follow', 'S', 'Sync', { w: 'lit' }), K ('division', 'S', 'Div', { w: 'lcd' }), K ('width', 'S', 'Width'))]] },
    ir: { kind: 'rack', cls: 'f-black', knob: 'chrome', title: 'RESPONSE', sub: 'file player', m: { k: 'rack', n: ['mix', 'level'], win: 'lcd' }, lay: [[K ('mix', 'L', 'Mix'), K ('level', 'L', 'Level')]] },
    harmony: { kind: 'stomp', cls: 'f-harm', knob: 'ivory', title: 'HARMONY', sub: 'vocal', foot: 'metal', m: { k: 'box', n: ['voice', 'level', 'voice2'] },
               lay: [[BRAND],
                     [BOX ('duo', K ('voice', 'L', 'Harmony', { w: 'rot' }), X ('join'), K ('level', 'L', 'Level', { marks: SCALE (10, 1) })),
                      BOX ('duo', K ('voice2', 'M', 'Voice 2', { w: 'rot' }), X ('join'), K ('level2', 'M', 'Level 2', { marks: SCALE (10, 1) }))],
                     [K ('key', 'S', 'Key', { w: 'lcd' }), K ('hold', 'S', 'Hold', { w: 'btns' })]] },
    // ---- the amp
    amp: { kind: 'amp', cls: 'f-blackface', knob: 'skirt', title: 'Amp', sub: 'captures', m: { k: 'amp', n: ['input', 'output'] },
           only: (id) => id !== 'middle' && id !== 'presence' && ! HEADTONE.includes (id),
           // The amp's own Vibrato (Tom, 30 Dec 2026), the panel's last two knobs: Speed and Intensity, 1 to 10 as printed. The real
           // amp switches it from a footswitch, so the on switch here is ours (the switch job "Vibrato" does the same from the board).
           // Only this face has it: the other captures' amps never had this circuit (VIB below keeps it off their faces).
           // The amp's own Reverb (Tom, 30 Dec 2026) sits where the panel has it, between Bass and Speed: 1 to 10 as printed, 1 is off.
           // Master is ours (the real amp has none) and stays where it was.
           lay: [[K ('input', 'M', 'Volume'), K ('treble', 'M', 'Treble'), K ('bass', 'M', 'Bass'), K ('output', 'M', 'Master'), K ('reverb', 'M', 'Reverb'),
                  BOX ('vib', K ('vibrato', 'S', 'Vibrato', { w: 'bat', ends: ['Off', 'On'] }), K ('speed', 'M', 'Speed'), K ('intensity', 'M', 'Intensity'))]] },
    // The amp's captures drawn like the gear each was captured from (Tom, 27 Dec 2026). Which look a capture has comes from Tom's
    // file (a line "amp: words in its name = Name | small line | maker | look") or, failing that, a plain word in its name
    // (cab, DI, head). The settings are the amp's own two; only the words beside them change with the gear.
    // head: a big valve bass head (black tolex, a dark control strip with white-ruled boxes, the model's own plate on the right,
    // two rocker switches, a tall black grille with a white piping line and the maker's badge in a ruled box).
    // Since 1 Jan 2027 (Tom: "building the EQ into the amp") its panel is the real head's, left to right as the manual has it:
    // Gain, the two Ultra buttons, Bass, Midrange, the five-way Frequency switch, Treble, Master. Gain and Master are the amp's
    // Input and Output; the tone controls sit between the capture and whatever follows it, as on the real head before its
    // power stage, and are kept per capture (Amp tones.txt). Its small picture is squat, a head and not a cab.
    'amp.head': { kind: 'amp', cls: 'f-bhead', knob: 'bhead', title: 'BASS', sub: 'valve head', m: { k: 'amp', n: ['input', 'hbass', 'htreble', 'output'] },
                  only: (id) => ! GTRTONE.concat (VIB).includes (id),
                  lay: [[BOX ('ruled', K ('input', 'S', 'Gain')),
                         BOX ('ruled bh-ultra', K ('ultrahi', 'S', 'Ultra Hi', { w: 'lit', ends: ['', ''] }), K ('ultralo', 'S', 'Ultra Lo', { w: 'lit', ends: ['', ''] })),
                         BOX ('ruled', K ('hbass', 'S', 'Bass')), BOX ('ruled', K ('hmid', 'S', 'Midrange')),
                         BOX ('ruled', K ('hfreq', 'S', 'Frequency', { w: 'rot', short: (c) => c.replace (' Hz', '').replace (' kHz', 'k') })),
                         BOX ('ruled', K ('htreble', 'S', 'Treble')), BOX ('ruled', K ('output', 'S', 'Master'))]] },
    // di: a bass preamp and DI box (black crinkle box, gold lettering and a gold line round the controls, the name big under them).
    'amp.di': { kind: 'stomp', cls: 'f-bddi', knob: 'black', title: 'BASS DRIVER', sub: 'DI', foot: 'metal', lamp: 'red', wide: true, m: { k: 'box', n: ['output', 'input'] },
                only: (id) => ! GTRTONE.concat (VIB, HEADTONE).includes (id), lay: [[K ('output', 'L', 'Level'), K ('input', 'L', 'Drive')]] },
    // fliptop: a small valve head sitting on its own tall cab (blue-black check covering, silver grille, chrome corners).
    'amp.fliptop': { kind: 'fliptop', cls: 'f-flip', knob: 'chrome', title: 'BASS', sub: 'flip top', m: { k: 'fliptop', n: ['input', 'output'] },
                     only: (id) => ! GTRTONE.concat (VIB, HEADTONE).includes (id), lay: [[K ('input', 'M', 'Volume'), K ('output', 'M', 'Master')]] },
    // topboost: a British valve combo with the bright channel (Tom, 30 Dec 2026), drawn from a photo of the real top panel:
    // a black panel with gold-ruled boxes in the unit's order (power, Master, Tremolo, Reverb, Top Boost, Normal, the inputs),
    // black chicken-head knobs, then the front: a black band with the maker's name from Tom's file and the diamond grille.
    // Volume (how hard the capture is hit), Master, and Bass and Treble (the amp's tone knobs, 30 Dec 2026: an EQ between the
    // amp and its cab, 5 = the capture as it is) turn; the panel's other knobs are printed, fixed, to look like the real one
    // (X ('fixed')), and are left off a narrow screen.
    // dualreverb and fourchannel: the two British stack heads with the gold panel (Tom, 30 Dec 2026), each drawn from a photo
    // of the real head: black tolex, a white piping line round the black cloth with the maker's name from Tom's file in white
    // script, and the brushed gold panel under it with gold-capped knobs on black skirts, the red POWER and black STANDBY
    // rockers and the model's own words (from Tom's file) beside them. Gain (how hard the capture is hit), Volume (after it) and
    // the tone knobs (Bass, Middle, Treble, Presence: the amp's EQ, 5 = the capture as it is) turn; the rest are printed (X ('fixed')).
    // dualreverb: the two-channel head with a reverb a channel; a capture is channel B (the lead channel).
    'amp.dualreverb': { kind: 'mhead', cls: 'f-mh', knob: 'mgold', title: 'Dual Reverb', sub: 'valve head', m: { k: 'head', n: ['input', 'output'] }, only: (id) => ! VIB.concat (HEADTONE).includes (id),
                        lay: [[PWR ('mhpower'), X ('mhmodel'),
                               BOX ('mhsec mhopt mhdeco', X ('mhjack', 'Foot Switch'), X ('mhpush', 'Push On (Ch B)')),
                               BOX ('mhsec', X ('mht', 'Master (Ch B)'), ROW (K ('output', 'S', 'Volume'), X ('fixed', 'Reverb'))),
                               BOX ('mhsec mhopt', X ('mht', 'Master (Ch A)'), ROW (X ('fixed', 'Volume'), X ('fixed', 'Reverb'))),
                               BOX ('mhsec', X ('mht', ''), ROW (K ('presence', 'S', 'Presence'), K ('bass', 'S', 'Bass'), K ('middle', 'S', 'Middle'), K ('treble', 'S', 'Treble'))),
                               BOX ('mhsec', X ('mht', 'Preamp (Ch B)'), ROW (K ('input', 'S', 'Lead Gain'))),
                               BOX ('mhsec mhopt', X ('mht', 'Preamp (Ch A)'), ROW (X ('fixed', 'Gain'))),
                               BOX ('mhsec mhdeco', X ('mhjack', 'Input'))]] },
    // fourchannel: the four-channel head, two rows of channels; the capture's channel (OD1, or OD2 when its name says so) turns.
    'amp.fourchannel': { kind: 'mhead', cls: 'f-mh f-mh4', knob: 'mgold', title: 'Four Channel', sub: 'valve head', m: { k: 'head', n: ['input', 'output'] }, only: (id) => ! VIB.concat (HEADTONE).includes (id),
                         lay: [[PWR ('mhpower'), X ('mhmodel'),
                                BOX ('mhcol mhopt mhopt2', X ('mhbtn', 'Footswitch / MIDI Program'), X ('mhbtn', 'FX Loop')),
                                BOX ('mhcol mhopt', BOX ('mhsec', X ('mht', 'Master'), ROW (X ('fixed', 'Master 2'), X ('fixed', 'Master 1'))), X ('mhbtn mhmid', 'Master'),
                                     BOX ('mhsec', ROW (X ('fixed', 'Resonance'), K ('presence', 'S', 'Presence')))),
                                BOX ('mhcol mhopt', BOX ('mhsec', X ('mht', 'Reverb'), ROW (X ('fixed', 'Rvb OD1'), X ('fixed', 'Rvb Clean'))), X ('mhbtn mhmid', 'Reverb'),
                                     BOX ('mhsec', ROW (X ('fixed', 'Rvb OD2'), X ('fixed', 'Rvb Crunch')))),
                                BOX ('mhcol', BOX ('mhsec', X ('mht', 'OD1'), ROW (K ('output', 'S', 'Volume'), K ('bass', 'S', 'Bass'), K ('middle', 'S', 'Middle'), K ('treble', 'S', 'Treble'), K ('input', 'S', 'Gain'), X ('mhbtn', 'OD1 Mode'))), BOX ('mhsec', X ('mht', 'OD2'), ROW (X ('fixed', 'Volume'), X ('fixed', 'Bass'), X ('fixed', 'Middle'), X ('fixed', 'Treble'), X ('fixed', 'Gain'), X ('mhbtn', 'OD2 Mode')))),
                                BOX ('mhcol mhopt mhopt2', BOX ('mhsec', X ('mht', 'Clean'), ROW (X ('fixed', 'Volume'), X ('fixed', 'Bass'), X ('fixed', 'Middle'), X ('fixed', 'Treble'), X ('fixed', 'Gain'), X ('mhbtn', 'Clean Mode'))), BOX ('mhsec', X ('mht', 'Crunch'), ROW (X ('fixed', 'Volume'), X ('fixed', 'Bass'), X ('fixed', 'Middle'), X ('fixed', 'Treble'), X ('fixed', 'Gain'), X ('mhbtn', 'Crunch Mode')))),
                                BOX ('mhsec mhdeco', X ('mhjack', 'Input'))]] },
    'amp.fourchannel2': { kind: 'mhead', cls: 'f-mh f-mh4', knob: 'mgold', title: 'Four Channel', sub: 'valve head', m: { k: 'head', n: ['input', 'output'] }, only: (id) => ! VIB.concat (HEADTONE).includes (id),
                         lay: [[PWR ('mhpower'), X ('mhmodel'),
                                BOX ('mhcol mhopt mhopt2', X ('mhbtn', 'Footswitch / MIDI Program'), X ('mhbtn', 'FX Loop')),
                                BOX ('mhcol mhopt', BOX ('mhsec', X ('mht', 'Master'), ROW (X ('fixed', 'Master 2'), X ('fixed', 'Master 1'))), X ('mhbtn mhmid', 'Master'),
                                     BOX ('mhsec', ROW (X ('fixed', 'Resonance'), K ('presence', 'S', 'Presence')))),
                                BOX ('mhcol mhopt', BOX ('mhsec', X ('mht', 'Reverb'), ROW (X ('fixed', 'Rvb OD1'), X ('fixed', 'Rvb Clean'))), X ('mhbtn mhmid', 'Reverb'),
                                     BOX ('mhsec', ROW (X ('fixed', 'Rvb OD2'), X ('fixed', 'Rvb Crunch')))),
                                BOX ('mhcol', BOX ('mhsec', X ('mht', 'OD1'), ROW (X ('fixed', 'Volume'), X ('fixed', 'Bass'), X ('fixed', 'Middle'), X ('fixed', 'Treble'), X ('fixed', 'Gain'), X ('mhbtn', 'OD1 Mode'))), BOX ('mhsec', X ('mht', 'OD2'), ROW (K ('output', 'S', 'Volume'), K ('bass', 'S', 'Bass'), K ('middle', 'S', 'Middle'), K ('treble', 'S', 'Treble'), K ('input', 'S', 'Gain'), X ('mhbtn', 'OD2 Mode')))),
                                BOX ('mhcol mhopt mhopt2', BOX ('mhsec', X ('mht', 'Clean'), ROW (X ('fixed', 'Volume'), X ('fixed', 'Bass'), X ('fixed', 'Middle'), X ('fixed', 'Treble'), X ('fixed', 'Gain'), X ('mhbtn', 'Clean Mode'))), BOX ('mhsec', X ('mht', 'Crunch'), ROW (X ('fixed', 'Volume'), X ('fixed', 'Bass'), X ('fixed', 'Middle'), X ('fixed', 'Treble'), X ('fixed', 'Gain'), X ('mhbtn', 'Crunch Mode')))),
                                BOX ('mhsec mhdeco', X ('mhjack', 'Input'))]] },
    'amp.topboost': { kind: 'topboost', cls: 'f-tb', knob: 'chicken', title: 'TOP BOOST', sub: 'valve combo', m: { k: 'amp', n: ['input', 'output'] },
                      only: (id) => ! ['middle', 'presence'].concat (VIB, HEADTONE).includes (id), lay: [[PWR ('tbpower'),
                             BOX ('tbsec', X ('tbt', 'Master'), ROW (K ('output', 'S', 'Volume'), X ('fixed', 'Tone Cut'))),
                             BOX ('tbsec tbopt', X ('tbt', 'Tremolo'), ROW (X ('fixed', 'Depth'), X ('fixed', 'Speed'))),
                             BOX ('tbsec tbopt', X ('tbt', 'Reverb'), ROW (X ('fixed', 'Level'))),
                             BOX ('tbsec', X ('tbt', 'Top Boost'), ROW (K ('bass', 'S', 'Bass'), K ('treble', 'S', 'Treble'), K ('input', 'S', 'Volume'))),
                             BOX ('tbsec tbopt', X ('tbt', 'Normal'), ROW (X ('fixed', 'Volume'))),
                             BOX ('tbsec tbjacks', X ('tbt', 'Normal'), X ('tbjack'), X ('tbjack'), X ('tbt tbbot', 'Top Boost'))]] },
    marshall: { kind: 'amphead', cls: 'f-head', knob: 'gold', title: 'Amp in a box', m: { k: 'head', n: ['presence', 'bass', 'middle', 'treble', 'gain', 'level'] },
                lay: [[K ('presence', 'M', 'Presence'), K ('bass', 'M', 'Bass'), K ('middle', 'M', 'Middle'), K ('treble', 'M', 'Treble'), K ('gain', 'M', 'Gain'), K ('level', 'M', 'Volume')]] },

    // ---- the drives
    // The compact pedals (redrawn 30 Dec 2026 from photos of the late-1980s boxes): knobs with only a dot at each end, the labels where
    // the box prints them (Tone over its small knob), the name in the round lettering filling the body (roundName).
    bd: { kind: 'compact', cls: 'f-bd', knob: 'boss', title: 'Blues Overdrive', under: true, noon: true, nameWide: BLUE_NAME, m: { k: 'compact', n: ['level', 'tone', 'gain'] },
          lay: [[K ('level', 'L', 'Level'), BOX ('low', K ('tone', 'M', 'Tone', { cls: 'cap-top', marks: [] })), K ('gain', 'L', 'Gain')]] },
    // The same pedal worked out from its circuit (30 Dec 2026): the same face, the pedal's own three knobs, nothing under it.
    bluescircuit: { kind: 'compact', cls: 'f-bd', knob: 'boss', title: 'Blues Overdrive', under: true, noon: true, nameWide: BLUE_NAME, m: { k: 'compact', n: ['level', 'tone', 'gain'] },
          lay: [[K ('level', 'L', 'Level'), BOX ('low', K ('tone', 'M', 'Tone', { cls: 'cap-top', marks: [] })), K ('gain', 'L', 'Gain')]] },
    klon: { kind: 'stomp', cls: 'f-klon', knob: 'oxblood', title: 'OVERDRIVE', sub: 'professional', foot: 'metal', under: true, m: { k: 'wide' },
            lay: [[K ('gain', 'L', 'Gain'), K ('treble', 'L', 'Treble'), K ('output', 'L', 'Output')], [X ('horseman')]] },
    // The gold overdrive worked out from its circuit (29 Dec 2026), its lid laid out as the real one's (30 Dec 2026, measured from a
    // photo squared up): three knobs with no scale, the names under them, the lamp left of the first, the figure lower left, the
    // switch and the name lower right. The figure is Tom's own picture when his Gear logos folder has "<name> art.svg" (see GR.gearLogo).
    horseman: { kind: 'stomp', cls: 'f-klon f-horselid', knob: 'oxblood', title: 'OVERDRIVE', sub: 'professional', foot: 'metal', under: true, m: { k: 'wide' },
            lay: [[K ('gain', 'L', 'Gain'), K ('treble', 'L', 'Treble'), K ('output', 'L', 'Output')], [X ('horseman')]] },
    // Since 30 Dec 2026 laid out as the real box, measured from a photo (a tall box, 911 by 1501): the lamp at the top, Overdrive
    // and Level in the top corners with their names under them, Tone lower in the middle with its name over it, white dots round
    // the knobs and no figures, the white frame with OUTPUT and INPUT standing in its sides, the jacks out of the sides.
    ts: { kind: 'stomp', cls: 'f-ts f-tstall', knob: 'flat', title: 'OVERDRIVE', sub: 'screamer', foot: 'square', under: true, m: { k: 'ts', n: ['drive', 'tone', 'level'] },
          lay: [[LED], [K ('drive', 'L', 'Overdrive'), BOX ('low', K ('tone', 'M', 'Tone')), K ('level', 'L', 'Level')],
                [X ('tsio out', 'Output'), X ('tsio in', 'Input'), X ('tsjack l'), X ('tsjack r'), X ('tsstep')]],
          add: [K ('low', 'M', 'Low'), K ('circuit', 'M', 'Circuit', { w: 'bat' })] },
    fuzz: { kind: 'round', cls: 'f-fuzz', knob: 'black', title: 'Fuzz', foot: 'metal', under: true, brandLast: true, nameArt: 'arc', m: { k: 'round', n: ['volume', 'fuzz'] },
            lay: [[K ('volume', 'L', 'Volume'), COL (NAME), K ('fuzz', 'L', 'Fuzz')]],
            add: [K ('tone', 'M', 'Tone'), K ('bias', 'M', 'Bias')] },
    // The round fuzz worked out from its circuit (30 Dec 2026): the same round pedal, and nothing under it: the original has two knobs.
    // Since 30 Dec 2026 drawn as the 1966 original (Tom: "most nostalgic"): the IN and OUT hump at the top, the dull hammered red,
    // the two knurled knobs as eyes with their names arched under them, the hand-lettered name rising between them, and the cream
    // plate in the ribbed mouth with the maker's words joined by dashes and "England", as the plate reads.
    facefuzz: { kind: 'round', cls: 'f-fuzz f-face66', knob: 'black', title: 'Fuzz', foot: 'metal', under: true, brandLast: true, nameArt: 'rise', m: { k: 'round', n: ['volume', 'fuzz'] },
            plate: (b) => b.trim().toUpperCase().split (/\s+/).concat (['ENGLAND']).join ('-'),
            lay: [[X ('ffio')], [K ('volume', 'L', 'Volume'), COL (NAME), K ('fuzz', 'L', 'Fuzz')]] },
    boost: { kind: 'stomp', cls: 'f-boost', knob: 'cream', title: 'boost', sub: 'clean', foot: 'metal', brandLast: true, m: { k: 'box', n: ['boost', 'bright'] },
             lay: [[K ('boost', 'L', 'Gain'), K ('bright', 'L', 'Treble')], [LED], [NAME]] },
    bass9: { kind: 'stomp', cls: 'f-bass9', knob: 'flat', title: 'BASS MACHINE', sub: '', foot: 'metal', under: true, brandLast: true, m: { k: 'box', n: ['tracking', 'levelDb', 'subMix', 'tone'] },
             lay: [[K ('tracking', 'M', 'Track'), K ('levelDb', 'M', 'Vol'), K ('subMix', 'M', 'CTRL 1 Sub'), K ('tone', 'M', 'CTRL 2 Tone')],
                   [BOX ('art', X ('nine', '9'), NAME, LED),
                    BOX ('list', ...[['lowDb', 'Low'], ['lowMidDb', 'Lo Mid'], ['midDb', 'Mid'], ['brightDb', 'Bright'], ['compress', 'Comp'], ['drive', 'Drive'], ['pluck', 'Pluck'], ['gateDb', 'Gate']]
                        .map ((x) => K (x[0], 'S', x[1], { style: 'white' })))]] },
    chordbass: { kind: 'stomp', cls: 'f-bass9 f-chord', knob: 'flat', title: 'CHORD BASS', sub: '', foot: 'metal', under: true, brandLast: true, m: { k: 'box', n: ['tracking', 'levelDb', 'subMix', 'tone'] },
             lay: [[K ('tracking', 'M', 'Track'), K ('levelDb', 'M', 'Vol'), K ('subMix', 'M', 'CTRL 1 Sub'), K ('tone', 'M', 'CTRL 2 Tone')],
                   [BOX ('art', X ('nine', '1'), NAME, LED),
                    BOX ('list', ...[['lowDb', 'Low'], ['lowMidDb', 'Lo Mid'], ['midDb', 'Mid'], ['brightDb', 'Bright'], ['compress', 'Comp'], ['drive', 'Drive'], ['pluck', 'Pluck'], ['gateDb', 'Gate']]
                        .map ((x) => K (x[0], 'S', x[1], { style: 'white' })))],
                   [BOX ('list', ...[['low', 'Low'], ['high', 'High'], ['floor', 'Floor'], ['hold', 'Hold'], ['pure', 'Pure'], ['clean', 'Clean'], ['tilt', 'Tilt'], ['change', 'Change'], ['swell', 'Swell'], ['even', 'Even']].map ((x) => K (x[0], 'S', x[1], { style: 'white' })),
                         K ('stay', 'S', 'Stay', { w: 'bat' }))]] },
    noisesnare: { kind: 'stomp', cls: 'f-snare', knob: 'black', title: 'NOISE SNARE', sub: 'under muted hits', foot: 'metal', m: { k: 'box', n: ['sens', 'level'] },
                  lay: [[K ('thresh', 'S', 'Thresh'), K ('sens', 'L', 'Sens'), K ('level', 'L', 'Level')], [K ('decay', 'S', 'Decay'), K ('tone', 'S', 'Tone'), K ('gap', 'S', 'Gap'), K ('fast', 'S', 'Fast', { w: 'bat' }), K ('early', 'S', 'Early', { w: 'bat' })], [TITLE], [LED]] },
    // The noise suppressor: its REDUCTION lamp lit by the gate's own meter, Threshold and Decay printed MIN and MAX. The original's third
    // knob is its Mode (Reduction or Mute, which also changes what the pedal does while it is OFF): not copied, so its place is left as
    // the panel's; our Depth goes on the strip.
    gate: { kind: 'compact', cls: 'f-ns', knob: 'boss', title: 'Noise Suppressor', panel: true, check: 'CHECK/MUTE', m: { k: 'compact' },
            lay: [[X ('reduce', 'Reduction'), K ('threshold', 'L', 'Threshold', { minmax: true }), K ('release', 'L', 'Decay', { minmax: true })]],
            add: [K ('depth', 'M', 'Depth')] },
    body: { kind: 'stomp', cls: 'f-rez', knob: 'black', title: 'BODY', sub: 'acoustic pickup enhancer', foot: 'metal', lamp: 'amber', m: { k: 'box', n: ['body'] },
            lay: [[K ('body', 'L', 'Body')], [TITLE], [LED]],
            add: [K ('level', 'M', 'Level'), K ('phase', 'M', 'Phase', { w: 'bat', ends: ['0°', '180°'] })] },
    // The graphic EQ: the bands' figures printed over the sliders with a slanted line down to each, the +15 / 0 / -15 scale on the left, the lamp beside Level.
    eq: { kind: 'compact', cls: 'f-ge', knob: 'boss', title: 'Equalizer', sub: 'graphic', wide: true, nocheck: true, m: { k: 'compact', sliders: ['b100', 'b200', 'b400', 'b800', 'b1k6', 'b3k2', 'b6k4', 'level'] },
          lay: [[BOX ('slots', X ('gescale'), SL ('b100', '100'), SL ('b200', '200'), SL ('b400', '400'), SL ('b800', '800'), SL ('b1k6', '1.6k'), SL ('b3k2', '3.2k'), SL ('b6k4', '6.4k'),
                      COL (LED), SL ('level', 'Level', { cls: 'gs-level' }))]] },
    // ---- modulation
    chorus: { kind: 'compact', cls: 'f-chorus', knob: 'boss', title: 'Chorus', under: true, m: { k: 'compact', n: ['speed', 'depth'] },
              lay: [[K ('speed', 'L', 'Rate'), K ('depth', 'L', 'Depth')]],
              add: [K ('mix', 'M', 'E.Level')] },      // (a Width the chorus gains goes on the strip by itself)
    // The vibrato's black panel: Rate, Depth and Rise Time (30 Dec 2026, the original's third knob). Its fourth, Mode (Unlatch, Bypass,
    // Latch), is how its footswitch behaves: not copied, so the panel ends after Rise Time. Circuit (ours: the pedal from its
    // published figures, or the first vibrato) is on the strip under it.
    vibrato: { kind: 'compact', cls: 'f-vib', knob: 'knurl', title: 'Vibrato', panel: true, pips: 3.6, m: { k: 'compact' },
               lay: [[K ('speed', 'M', 'Rate'), K ('depth', 'M', 'Depth'), K ('rise', 'M', 'Rise Time')]],
               add: [K ('circuit', 'M', 'Circuit', { w: 'bat' })] },
    tremolo: { kind: 'compact', cls: 'f-trem', knob: 'boss', title: 'Tremolo', under: true, noon: true, m: { k: 'compact', n: ['speed', 'shape', 'intensity'] },
               lay: [[K ('speed', 'L', 'Rate'), BOX ('low', K ('shape', 'S', 'Wave', { cls: 'cap-top', markR: 62, marks: [{ f: 0, t: '\u22c0' }, { f: 1, t: '\u2293' }] })), K ('intensity', 'L', 'Depth')]] },
    // The tremolo pedal from its circuit (30 Dec 2026): the same box, the pedal's own three knobs; Level is ours, on the strip.
    wavetrem: { kind: 'compact', cls: 'f-trem', knob: 'boss', title: 'Tremolo', under: true, noon: true, m: { k: 'compact', n: ['rate', 'wave', 'depth'] },
                lay: [[K ('rate', 'L', 'Rate'), BOX ('low', K ('wave', 'S', 'Wave', { cls: 'cap-top', markR: 62, marks: [{ f: 0, t: '\u22c0' }, { f: 1, t: '\u2293' }] })), K ('depth', 'L', 'Depth')]],
                add: [K ('level', 'M', 'Level')] },
    flanger: { kind: 'compact', cls: 'f-flanger', knob: 'boss', title: 'Flanger', panel: true, m: { k: 'compact', n: ['manual', 'depth', 'speed', 'resonance'] },
               lay: [[K ('manual', 'M', 'Manual'), K ('depth', 'M', 'Depth'), K ('speed', 'M', 'Rate'), K ('resonance', 'M', 'Res')]],
               add: [K ('mix', 'M', 'Mix')] },
    univibe: { kind: 'stomp', cls: 'f-vibe', knob: 'chicken', title: 'Vibe', foot: 'none', m: { k: 'box', n: ['level', 'intensity'] },
               lay: [[TITLE], [K ('level', 'M', 'Volume'), K ('mode', 'S', '', { w: 'bat', ends: ['Chorus', 'Vibrato'] }), K ('intensity', 'M', 'Intensity'), K ('speed', 'M', 'Speed'), PWR ('bat')]] },
    // The photocell vibe from its circuit, drawn as the 1969 console (30 Dec 2026, measured from a photo of the real one, 400 x 237):
    // the grey hammered box with a screw in each corner, the black panel with its white line, the name in white script; Volume, the
    // red and white Chorus / Vibrato rocker between its two screws, Intensity, the fuse holder and the red pilot lamp across the
    // top; the two INSTRUMENTS sockets, OUTPUT, the FOOT CONTROL socket and POWER SW across the bottom. Speed is on the real
    // one's foot pedal, so it sits on the plain strip under the face.
    lampvibe: { kind: 'stomp', cls: 'f-vibe f-uvibe', knob: 'chicken', title: 'Vibe', foot: 'none', m: { k: 'box', n: ['volume', 'intensity'] },
                lay: [[TITLE],
                      [K ('volume', 'M', 'Volume', { marks: UVMARKS }), K ('mode', 'S', '', { w: 'btns' }), K ('intensity', 'M', 'Intensity', { marks: UVMARKS }), PWR ('bat')],
                      [X ('uvpanel'), X ('uvscrew a'), X ('uvscrew b'), X ('uvscrew c'), X ('uvscrew d'), X ('uvsw l'), X ('uvsw r'), X ('uvt chorus', 'Chorus'), X ('uvt vibrato', 'Vibrato'),
                       X ('uvfuse'), X ('uvjack i1'), X ('uvjack i2'), X ('uvt instr', 'Instruments'), X ('uvjack out'), X ('uvt output', 'Output'),
                       X ('uvfoot'), X ('uvt foot', 'Foot Control'), X ('uvjack small')]],
                add: [K ('speed', 'M', 'Speed')] },
    // ---- time
    analogdelay: { kind: 'stomp', cls: 'f-carbon', knob: 'black', title: 'analog delay', sub: 'deluxe', foot: 'metal', lamp: 'blue', wide: true, under: true, m: { k: 'box', n: ['mix', 'feedback', 'time', 'tone', 'mod'] },
                   lay: [[K ('mix', 'L', 'Mix'), K ('feedback', 'L', 'Regen'), K ('time', 'L', 'Delay'), K ('tone', 'L', 'Tone'), K ('mod', 'L', 'Mod'), K ('width', 'M', 'Width')]] },
    tapedelay: { kind: 'rack', cls: 'f-echo', knob: 'captop', title: 'TAPE ECHO', sub: 'chorus echo', m: { k: 'rack', n: ['time', 'feedback', 'mix'], win: 'vu-left' },
                 lay: [[BOX ('black', K ('wow', 'S', 'Wow'), K ('flutter', 'S', 'Flutter'), K ('age', 'S', 'Age'), K ('width', 'S', 'Width')),
                        BOX ('green', K ('division', 'L', 'Mode Selector', { w: 'rot', short: (c) => c.replace ('Dotted ', '').replace (' triplet', 'T').replace (/^(1\/\d)$/, '$1') + (/Dotted/.test (c) ? '.' : '') })),
                        BOX ('green', TITLE, ROW (K ('time', 'M', 'Repeat Rate'), K ('feedback', 'M', 'Intensity'), K ('mix', 'M', 'Echo Volume'),
                                                  COL (PWR ('in', 'POWER'), K ('follow', 'S', 'Sync', { w: 'bat' }))))]] },
    // The three-head tape echo (28 Dec 2026): the machine's panel left to right, the meter and input on the black part, then the green
    // panel with the Mode Selector and the six knobs in the machine's order. What the machine never had sits on the plain strip under it.
    tapeecho: { kind: 'rack', cls: 'f-echo f-echo3', knob: 'captop', title: 'TAPE ECHO', sub: 'three heads', m: { k: 'rack', n: ['rate', 'intensity', 'echo'], win: 'vu-left' },
                lay: [[BOX ('black', VU ('amber', 'LEVEL'), K ('input', 'S', 'Input')),
                       BOX ('green', X ('arc', 'Repeat 1-4 \u00b7 Reverb Echo 5-11'), K ('mode', 'L', 'Mode Selector', { w: 'rot', ring: true, short: (c) => c === 'Reverb only' ? 'R' : c })),
                       BOX ('green', TITLE, ROW (K ('bass', 'S', 'Bass'), K ('treble', 'S', 'Treble'), K ('reverb', 'M', 'Reverb Volume'), K ('rate', 'M', 'Repeat Rate'),
                                                 K ('intensity', 'M', 'Intensity'), K ('echo', 'M', 'Echo Volume'), PWR ('in', 'POWER')))],
                      [BOX ('plus', K ('tape', 'S', 'Tape', { w: 'btns' }), K ('follow', 'S', 'Sync', { w: 'lit' }), K ('division', 'S', 'Div', { w: 'lcd' }), K ('width', 'S', 'Width'), K ('mix', 'S', 'Mix'))]] },
    // The drum echo (28 Dec 2026): the unit's gold panel with its green magic eye, black pointer knobs in the booklet's order, the
    // three-place Selector and the twelve-place Switch; what the unit never had sits on the plain strip under it.
    drumecho: { kind: 'rack', cls: 'f-dyn f-drum', knob: 'chicken', title: 'DRUM ECHO', sub: 'memory disc', m: { k: 'rack', n: ['swell', 'volume', 'tone'], win: 'vu-left' },
                lay: [[BOX ('dsec', TITLE, VU ('amber', 'MAGIC EYE')),
                       BOX ('dsec', ROW (K ('input', 'M', 'Input Control'), K ('swell', 'M', 'Length of Swell'), K ('volume', 'M', 'Volume'), K ('tone', 'M', 'Bass/Treble', { marks: [{ f: 0, t: 'BASS' }, { f: 1, t: 'TREBLE' }] }))),
                       BOX ('dsec', ROW (K ('selector', 'M', 'Selector', { w: 'rot', ring: true }), K ('switch', 'L', 'Switch', { w: 'rot', ring: true }), PWR ('lit', 'ON')))],
                      [BOX ('plus', K ('time', 'S', 'Delay'), K ('follow', 'S', 'Sync', { w: 'lit' }), K ('division', 'S', 'Div', { w: 'lcd' }), K ('drum', 'S', 'Drum', { w: 'btns' }), K ('width', 'S', 'Width'), K ('mix', 'S', 'Mix'))]] },
    // The tube doubler (28 Dec 2026): the hardware has almost no controls (its two delays are fixed), so the face follows its
    // well-known plug-in copy: a slate panel, the meter, a row for each delay, the tone and tube switches; ours on the strip under it.
    tubedelay: { kind: 'rack', cls: 'f-dyn f-cube', knob: 'chicken', title: 'TUBE DOUBLER', sub: 'acoustic delay line', m: { k: 'rack', n: ['delaya', 'delayb', 'decaya'], win: 'vu-left' },
                 lay: [[BOX ('dsec', TITLE, VU ('amber', 'LEVEL'), ROW (K ('send', 'S', 'Send', { w: 'lit' }), PWR ('lit', 'POWER'))),
                        BOX ('dsec', X ('sec', 'A'), ROW (K ('delaya', 'M', 'Delay A'), K ('decaya', 'M', 'Decay A'), K ('pana', 'M', 'Pan A', { marks: [{ f: 0, t: 'L' }, { f: 0.5, t: 'C' }, { f: 1, t: 'R' }] }), K ('vola', 'M', 'Echo Volume A')),
                                    X ('sec', 'B'), ROW (K ('delayb', 'M', 'Delay B'), K ('decayb', 'M', 'Decay B'), K ('panb', 'M', 'Pan B', { marks: [{ f: 0, t: 'L' }, { f: 0.5, t: 'C' }, { f: 1, t: 'R' }] }), K ('volb', 'M', 'Echo Volume B'))),
                        BOX ('dsec', ROW (K ('hpf', 'M', 'HP Filter'), K ('treble', 'M', 'Treble'), K ('bass', 'M', 'Bass')), ROW (K ('coils', 'S', 'Coils', { w: 'btns' }), K ('color', 'S', 'Color', { w: 'btns' })))],
                       [BOX ('plus', K ('follow', 'S', 'Sync', { w: 'lit' }), K ('diva', 'S', 'Div A', { w: 'lcd' }), K ('divb', 'S', 'Div B', { w: 'lcd' }), K ('mix', 'S', 'Mix'))]] },
    // The studio rack chorus (28 Dec 2026): the unit's own panel, left to right between its white lines: BYPASS, the five DIMENSION
    // MODE buttons with the effect lamp and the REMOTE socket under them, OUTPUT LEVEL, then the name and POWER. It has no knobs
    // at all. Mix and Width are ours, on the plain strip under it.
    spatialchorus: { kind: 'rack', cls: 'f-dim', knob: 'flat', title: 'SPATIAL CHORUS', sub: 'stereo', m: { k: 'rack', n: [], win: 'leds', btns: 5 },
                     lay: [[BOX ('dimby', X ('dimhead', 'Bypass'), PWR ('dimbypass')),
                            BOX ('dimmode', K ('mode', 'S', 'Dimension Mode', { w: 'dim' }), X ('dimlamp'), X ('dimjack', 'Remote')),
                            BOX ('dimlev', X ('dimhead', 'Output Level'), LEVEL),
                            BOX ('dimname', BRAND, NAME, X ('dimpower', 'Power'))]],
                     add: [K ('mix', 'M', 'Mix'), K ('width', 'M', 'Width')] },
    // The deluxe analog delay (28 Dec 2026): the wide brushed-steel box, five black knobs in the pedal's own order, the
    // chorus / vibrato switch at the top right, laid out from Tom's photo of the pedal he remembers (28 Dec 2026): a black panel cut on
    // the slant with the name, Level and Blend across the top, Feedback and Delay down the right, Chorus-Vibrato at the foot of the panel.
    // Sync and Div are ours, on the plain strip under the face.
    deluxedelay: { kind: 'stomp', cls: 'f-dlx', knob: 'black', title: 'ANALOG DELAY', sub: 'DELUXE', foot: 'none', wide: true, under: true, m: { k: 'box', n: ['level', 'blend', 'feedback', 'delay', 'depth'] },
                   lay: [[BOX ('dlxpanel', TITLE, PWR ('foot', '\u00a0')),
                          K ('mode', 'S', 'Chorus-Vibrato', { w: 'btns' }), K ('level', 'L', 'Level'), X ('dlxover', 'OverLoad'), K ('blend', 'L', 'Blend'),
                          K ('feedback', 'L', 'Feedback'), K ('depth', 'L', 'Chorus-Vibrato'), K ('delay', 'L', 'Delay'), X ('dlxdiag', 'Echo/Chorus/Vibrato')]],
                   add: [K ('follow', 'S', 'Sync', { w: 'lit' }), K ('division', 'S', 'Div', { w: 'lcd' })] },
    digitaldelay: { kind: 'stomp', cls: 'f-dd', knob: 'chicken', title: 'Digital Delay', sub: 'with modulation', foot: 'none', wide: true, under: true, m: { k: 'box', n: ['division', 'time', 'feedback', 'mix'] },
                    lay: [[BRAND],
                          [BOX ('strip', NAME, ROW (K ('division', 'M', 'Mode', { w: 'rot', short: (c) => c.replace ('Dotted ', '').replace (' triplet', 'T') + (/Dotted/.test (c) ? '.' : '') }),
                                                    K ('time', 'M', 'Delay Time'), K ('feedback', 'M', 'Repeats'), K ('modrate', 'M', 'Tweak Rate'), K ('mod', 'M', 'Tweez Mod'), K ('mix', 'M', 'Mix'), K ('tone', 'S', 'Tone'), K ('width', 'S', 'Width')))],
                          [BOX ('feet', PWR ('foot', 'On'), K ('follow', 'S', 'Sync', { w: 'foot' }), K ('throw', 'S', 'Throw', { w: 'foot', pick: [0, 1] }), K ('throw', 'S', 'Catch', { w: 'foot', pick: [1, 2] }))]] },
    spring: { kind: 'amp', cls: 'f-spring', knob: 'cream', title: 'Reverb', sub: 'spring tank', m: { k: 'amp', n: ['dwell', 'reverb', 'tone'] },
              lay: [[K ('dwell', 'M', 'Dwell'), K ('reverb', 'M', 'Mixer'), K ('tone', 'M', 'Tone')]],
              add: [K ('decay', 'M', 'Decay')] },
    // ---- pedals the foot tilts
    wah: { kind: 'rocker', cls: 'f-wah', knob: 'black', title: 'WAH', sub: 'original', m: { k: 'rocker' },
           lay: [[K ('pedal', 'L', 'Toe', { w: 'treadle' })], [K ('heel', 'S', 'Heel'), K ('toe', 'S', 'Toe F'), K ('q', 'S', 'Q')], [K ('depth', 'S', 'Depth'), K ('level', 'S', 'Level'), K ('glide', 'S', 'Glide')]] },
    whammy: { kind: 'rocker', cls: 'f-whammy', knob: 'black', title: 'PITCH', sub: 'bend · harmony · detune', nameArt: 'angular', treadName: true, m: { k: 'rocker' },
              lay: [[K ('pedal', 'L', 'Toe', { w: 'treadle' })], [BOX ('modes', X ('leds'), K ('mode', 'M', 'Mode', { w: 'rot', short: (c) => c }), X ('leds'))], [K ('glide', 'S', 'Glide'), K ('mix', 'S', 'Mix')]] },
    // The wah worked out from its circuit (30 Dec 2026): the same black rocker with which pedal it is on a switch. The real one has
    // no knobs: its two parts a player changes (Q, Range), the foot's feel (Heel Stop, Toe Stop, Gear, Taper), Glide and Level are on the strip.
    // Since 30 Dec 2026 (Tom: "an exact match") the face is the pedal the Model setting copies, seen from above as the foot sees it
    // (`faceOf` picks it): Classic the all-black pedal of today, its maker's plate on the toe end of the base (drawn folded up in
    // front of the toe); Sixties the 1967 pedal, brown crinkle base, chrome treadle frame, brown ribbed rubber and the maker's word
    // in chrome letters along the middle. Model is on the strip with the rest: the real pedals have no knobs.
    circuitwah: { kind: 'wahtop', cls: 'f-wahtop f-wahnow', knob: 'black', title: 'WAH', sub: 'from the circuit', m: { k: 'rocker' },
                  lay: [[K ('pedal', 'L', 'Toe', { w: 'treadle' })]],
                  add: [K ('model', 'M', 'Model', { w: 'btns' }), K ('q', 'S', 'Q'), K ('range', 'S', 'Range'), K ('heelstop', 'S', 'Heel Stop'), K ('toestop', 'S', 'Toe Stop'),
                        K ('gear', 'S', 'Gear'), K ('taper', 'S', 'Taper'), K ('glide', 'S', 'Glide'), K ('level', 'S', 'Level')] },
    'circuitwah.sixties': null,     // filled in below: the Classic's face with the 1967 pedal's finish and its word on the treadle
    // Split and Join (27 Dec 2026): a plain grey utility box each, as a blender or A/B box is (no one unit behind them). Join's Blend
    // knob reads from the DI side (left) to the amp side (right).
    split: { kind: 'stomp', cls: 'f-blend', knob: 'black', title: 'SPLIT', sub: 'DI side from here', foot: 'metal', m: { k: 'box', n: [] }, lay: [[TITLE], [LED]] },
    splitamp: { kind: 'stomp', cls: 'f-blend', knob: 'black', title: 'AMP SIDE', sub: 'from here to Join', foot: 'metal', m: { k: 'box', n: [] }, lay: [[TITLE], [LED]] },
    join: { kind: 'stomp', cls: 'f-blend', knob: 'black', title: 'JOIN', sub: 'DI and amp', foot: 'metal', m: { k: 'box', n: ['blend', 'align'] },
            lay: [[X ('end', 'DI'), K ('blend', 'L', 'Blend'), X ('end', 'AMP'), K ('align', 'S', 'Align')], [TITLE], [LED]] },
    volume: { kind: 'rocker', cls: 'f-volume', knob: 'black', title: 'VOLUME', m: { k: 'rocker' },
              lay: [[K ('pedal', 'L', 'Toe', { w: 'treadle' })], [K ('heel', 'S', 'Heel'), K ('curve', 'S', 'Curve', { w: 'bat' }), K ('reverse', 'S', 'Rev', { w: 'bat' })]] },
};

GR.gearFaces = FACES;
GR.gearKnob = knob;     // the same knob for a page outside a face (a channel's Pan)

// ---------------------------------------------------------------- real names, from Tom's own file

/** The name Tom's own file gives this type of effect (the state's "gearNames"), or null: { id, name, sub, brand }.
    Nothing in the repository holds a maker's name; the rig reads them from Documents/GigRig/Gear names.txt. */
FACES['circuitwah.sixties'] = Object.assign ({}, FACES.circuitwah, { cls: 'f-wahtop f-wah67', treadWord: true });
GR.gearName = (type) => (window.GIGRIG_GEAR_NAMES || ((GR.state || {}).gearNames) || []).find ((x) => x.id === type) || null;
// (GIGRIG_GEAR_NAMES: a demo page Tom builds for himself can carry his file's names, tools/remote_demo.py.)

const allNames = () => window.GIGRIG_GEAR_NAMES || ((GR.state || {}).gearNames) || [];

/** A maker's logo from Tom's own folder (the state's "gearLogos", Documents/GigRig/Gear logos/<maker's line>.svg; GearNames.h), drawn
    as an SVG in the colour of the words around it, or null when he has none for that maker: the face then prints the plain words.
    The repository holds no logo. (GIGRIG_GEAR_LOGOS: a demo page Tom builds for himself can carry his folder's, tools/remote_demo.py.) */
GR.gearLogo = (brand, cls) =>
{
    if (! brand) return null;
    const want = String (brand).trim().toLowerCase();
    const logo = (window.GIGRIG_GEAR_LOGOS || ((GR.state || {}).gearLogos) || []).find ((x) => String (x.brand || '').toLowerCase() === want);
    if (! logo || ! logo.box || ! (logo.d || []).length) return null;
    const ns = 'http://www.w3.org/2000/svg';
    const svg = document.createElementNS (ns, 'svg');
    svg.setAttribute ('viewBox', logo.box);
    svg.setAttribute ('class', 'gf-logo' + (cls ? ' ' + cls : ''));
    svg.setAttribute ('role', 'img');
    svg.setAttribute ('aria-label', brand);
    logo.d.forEach ((d, i) =>
    {
        const p = document.createElementNS (ns, 'path');
        p.setAttribute ('d', d);
        const fill = (logo.fill || [])[i];
        if (fill && /^#[0-9a-f]{3}([0-9a-f]{3})?$/i.test (fill)) p.setAttribute ('fill', fill);     // a badge's own colours; the rest take the words' colour
        svg.appendChild (p);
    });
    if ((logo.fill || []).some ((f) => f)) svg.classList.add ('own-colours');
    return svg;
};

/** The amp capture a slot plays and Tom's line for it, if his file has one ("amp: Gain 3 = ... | head"): the longest words found in
    the capture's name win. Returns { look, own }: look is combo, head, di, fliptop, topboost, dualreverb or fourchannel (the last two only by Tom's line). */
const ampCapture = (block) =>
{
    const model = ((block.t || {}).model || '').toLowerCase();
    let own = null;
    if (model)
        allNames().forEach ((n) =>
        {
            if (! n.id || n.id.indexOf ('amp:') !== 0) return;
            const words = n.id.slice (4).trim().toLowerCase();
            if (words && model.indexOf (words) >= 0 && (! own || words.length > own.id.length - 4)) own = n;
        });
    const plain = /\bcab\b|flip ?top/.test (model) ? 'fliptop' : /\bdi\b/.test (model) ? 'di' : /\bhead\b/.test (model) ? 'head' : /top ?boost/.test (model) ? 'topboost' : 'combo';
    const look = own && FACES['amp.' + own.look] ? own.look : own && own.look === 'combo' ? 'combo' : plain;
    return { look, own };
};

// ---- the mid-side EQ's band bar (28 Dec 2026): one button a band (its shape, place, frequency and gain); tap one for its face.
const msShapes = ['Bell', 'Lo Shelf', 'Hi Shelf', 'Lo Cut', 'Hi Cut'], msPlaces = ['Stereo', 'Left', 'Right', 'Mid', 'Side'];
const msBandOf = (key) => Math.min ((GR.msBand || {})[key] || 0, 5);
const msFace = (block, key) =>
{
    const b = msBandOf (key), base = FACES.mseq;
    const swap = (n) => Array.isArray (n) ? n.map (swap) : n && n.id ? Object.assign ({}, n, { id: n.id.replace ('bN', 'b' + (b + 1)) })
                                                 : n && n.kids ? Object.assign ({}, n, { kids: swap (n.kids) }) : n;
    return Object.assign ({}, base, { lay: swap (base.lay), band: b });
};
const msBar = (key, block) =>
{
    const v = block.v || {}, pick = msBandOf (key), val = (b, id, d) => { const x = v['b' + (b + 1) + id]; return x !== undefined ? x : d; };
    const hz = (f) => f >= 1000 ? (f / 1000).toFixed (f >= 10000 ? 0 : 1) + 'k' : Math.round (f) + '';
    const cols = { Stereo: '#9aa7b4', Left: '#e0a050', Right: '#e0a050', Mid: '#6fc08a', Side: '#8ab4e0' };
    return h ('div', { class: 'ms-bar' }, Array.from ({ length: 6 }, (_, b) =>
    {
        const shape = msShapes[Math.round (val (b, 'type', 0))] || 'Bell', place = msPlaces[Math.round (val (b, 'st', 0))] || 'Stereo', on = val (b, 'on', 0) >= 0.5;
        const cut = shape === 'Lo Cut' || shape === 'Hi Cut', g = Number (val (b, 'g', 0));
        const el = h ('button', { class: 'ms-band' + (b === pick ? ' on' : '') + (on ? ' live' : ''), onclick: () => { GR.msBand = Object.assign (GR.msBand || {}, { [key]: b }); GR.render(); } },
            h ('b', { text: (b + 1) + ' ' + shape }), h ('small', { text: place + ' ' + hz (Number (val (b, 'f', 1000))) + (cut ? '' : ' ' + (g > 0 ? '+' : '') + g.toFixed (1)) }));
        el.style.setProperty ('--c', cols[place]);
        return el;
    }));
};

/** The circuit wah set to Sixties (choice 1 of its Model). */
const wahSixties = (block) => Math.round ((block.v || {}).model || 0) === 1;

/** The face a block is drawn with: its type's, or for the amp the look of the capture it plays. */
const faceOf = (block, key) =>
{
    if (block.type === 'sat') return satFace (block, key);
    if (block.type === 'mseq') return msFace (block, key);
    if (block.type === 'circuitwah') return FACES[wahSixties (block) ? 'circuitwah.sixties' : 'circuitwah'];
    if (block.type !== 'amp') return FACES[block.type];
    const look = ampCapture (block).look;
    if (look === 'fourchannel' && /\bod ?2\b/i.test ((block.t || {}).model || '')) return FACES['amp.fourchannel2'];
    return FACES['amp.' + look] || FACES.amp;
};
GR.faceOf = faceOf;
GR.vuFace = vuFace;     // the VU face, for a meter outside a face (the recording mix's meter bar)
GR.vuAngle = vuAngle;

/** Tom's name for what this block is: the capture's own line for the amp, else the effect's. A capture drawn as other gear never
    takes the amp's line (the combo's name on a bass head would be wrong). */
GR.gearNameOf = (block) =>
{
    if (block.type === 'circuitwah' && ! wahSixties (block)) return GR.gearName ('wah');   // Classic is the same pedal as the first wah: its line
    if (block.type !== 'amp') return GR.gearName (block.type);
    const c = ampCapture (block);
    return c.own || (c.look === 'combo' ? GR.gearName ('amp') : null);
};

/** What a face prints: Tom's name for it when his file has one, else the generic words. */
const wordsFor = (block, f) =>
{
    const own = GR.gearNameOf (block);
    return own && own.name ? { title: own.name, sub: own.sub || '', brand: own.brand || '', own: true } : { title: f.title, sub: f.sub || '', brand: '', own: false };
};

// ---------------------------------------------------------------- building a face

/** Which types are shown as sliders on this device (Tom can turn any face back into sliders). */
let plainTypes = GR.recall ('plainFaces', []);
const isPlain = (type) => plainTypes.includes (type);
const setPlain = (type, plain) => { plainTypes = plainTypes.filter ((t) => t !== type).concat (plain ? [type] : []); GR.remember ('plainFaces', plainTypes); GR.render(); };

/** True when this block is drawn as a face (the pedal page then leaves out its small picture). */
GR.hasFace = (block) => !! faceOf (block) && ! isPlain (block.type) && !! (GR.state.types || {})[block.type];

const widgetFor = (p, spec) =>
{
    if (spec.w) return spec.w;
    if (p.kind === 'toggle') return 'bat';
    if (p.kind === 'choice' && p.choices) return p.choices.length === 2 ? 'bat' : p.choices.length <= 6 && p.choices.every ((c) => c.length <= 8) ? 'btns' : 'lcd';
    return 'knob';
};

/** Every setting a layout names, however deep in its boxes. */
const idsIn = (n, into) => { if (Array.isArray (n)) n.forEach ((x) => idsIn (x, into)); else if (n && n.id) into.push (n.id); else if (n && n.kids) idsIn (n.kids, into); return into; };

/** A small meter whose needle shows a setting (a plate's reverb time), not a sound. */
const gauge = (words, marks) =>
{
    const cx = 60, cy = 74, r = 52, at = (f, rad) => { const a = (-42 + 84 * f) * Math.PI / 180; return [cx + rad * Math.sin (a), cy - rad * Math.cos (a)]; };
    const needle = svg ('line', { class: 'gg-needle', x1: cx, y1: cy - 8, x2: cx, y2: cy - r - 4, stroke: '#16110a', 'stroke-width': 1.2, 'stroke-linecap': 'round' });
    const a = at (0, r), b = at (1, r);
    const face = svg ('svg', { viewBox: '0 0 120 70', 'aria-hidden': 'true' },
        svg ('rect', { width: 120, height: 70, fill: '#efe9d6' }),
        svg ('path', { d: 'M' + a[0] + ' ' + a[1] + ' A' + r + ' ' + r + ' 0 0 1 ' + b[0] + ' ' + b[1], fill: 'none', stroke: '#16110a', 'stroke-width': 1.2 }),
        (marks || []).map ((m, i, all) => { const f = i / (all.length - 1), p1 = at (f, r), p2 = at (f, r + 5), t = at (f, r + 11);
            return [svg ('line', { x1: p1[0], y1: p1[1], x2: p2[0], y2: p2[1], stroke: '#16110a', 'stroke-width': 1 }),
                    svgText ({ x: t[0], y: t[1] + 2, 'font-size': 7, 'font-weight': 700, 'text-anchor': 'middle', fill: '#16110a', 'font-family': 'Helvetica, Arial, sans-serif' }, m)]; }),
        svgText ({ x: 60, y: 52, 'font-size': 5.5, 'text-anchor': 'middle', fill: '#16110a', 'letter-spacing': '.1em', 'font-family': 'Helvetica, Arial, sans-serif' }, words || ''),
        needle,
        svg ('rect', { y: 62, width: 120, height: 8, fill: '#0d0d0e' }));
    const set = (f) => { needle.style.transform = 'rotate(' + (-42 + 84 * clamp (f, 0, 1)).toFixed (1) + 'deg)'; };
    return { el: h ('div', { class: 'gg' }, face), set };
};

/** A name bent over a curve, as a round pedal prints it between its two knobs. */
const arcName = (text, key, d) =>
{
    const id = 'ga' + String (key).replace (/[^a-z0-9]/gi, '') + (d ? 'r' : '');
    const t = svg ('text', { 'text-anchor': 'middle', class: 'gf-arc-text' }, Object.assign (svg ('textPath', { href: '#' + id, startOffset: '50%' }), { textContent: text.toUpperCase() }));
    return svg ('svg', { viewBox: '0 0 220 78', 'aria-hidden': 'true' }, svg ('path', { id, d: d || 'M10 74 Q110 2 210 74', fill: 'none' }), t);
};
// The 1966 round fuzz's name: hand-lettered, rising gently from left to right between the knobs (its line measured from a photo).
const RISE = 'M6 66 Q100 40 214 36';
// The words on the round fuzz's cream plate, bent down along the plate's smile.
const plateName = (text, key) =>
{
    const id = 'gp' + String (key).replace (/[^a-z0-9]/gi, '');
    return svg ('svg', { viewBox: '0 0 300 40', 'aria-hidden': 'true' }, svg ('path', { id, d: 'M14 10 Q150 40 286 10', fill: 'none' }),
        svg ('text', { 'text-anchor': 'middle', class: 'gf-plate-text' }, Object.assign (svg ('textPath', { href: '#' + id, startOffset: '50%' }), { textContent: text })));
};

// Straight-sided letters on a 4 by 6 grid, for a name drawn hollow and uneven the way one pitch pedal letters its own.
const ANGULAR = {
    A: [[0, 6, 0, 0, 4, 0, 4, 6], [0, 3, 4, 3]], B: [[0, 6, 0, 0, 3, 0, 3, 3, 0, 3], [3, 3, 4, 3, 4, 6, 0, 6]], C: [[4, 0, 0, 0, 0, 6, 4, 6]],
    D: [[0, 0, 3, 0, 4, 1, 4, 6, 0, 6, 0, 0]], E: [[4, 0, 0, 0, 0, 6, 4, 6], [0, 3, 3, 3]], F: [[4, 0, 0, 0, 0, 6], [0, 3, 3, 3]],
    G: [[4, 0, 0, 0, 0, 6, 4, 6, 4, 3, 2, 3]], H: [[0, 0, 0, 6], [4, 6, 4, 2.6, 0, 2.6]], I: [[2, 0, 2, 6]], J: [[4, 0, 4, 6, 0, 6, 0, 4]],
    K: [[0, 0, 0, 6], [4, 0, 0, 3, 4, 6]], L: [[0, 0, 0, 6, 4, 6]], M: [[0, 6, 0, 0, 2, 3, 4, 0, 4, 6]], N: [[0, 6, 0, 0, 4, 6, 4, 0]],
    O: [[0, 0, 4, 0, 4, 6, 0, 6, 0, 0]], P: [[0, 6, 0, 0, 4, 0, 4, 3, 0, 3]], Q: [[0, 0, 4, 0, 4, 6, 0, 6, 0, 0], [2, 4, 4, 6]],
    R: [[0, 6, 0, 0, 4, 0, 4, 3, 0, 3], [2, 3, 4, 6]], S: [[4, 0, 0, 0, 0, 3, 4, 3, 4, 6, 0, 6]], T: [[0, 0, 4, 0], [2, 0, 2, 6]],
    U: [[0, 0, 0, 6, 4, 6, 4, 0]], V: [[0, 0, 2, 6, 4, 0]], W: [[0, 0, 0, 6, 2, 3, 4, 6, 4, 0]], X: [[0, 0, 4, 6], [4, 0, 0, 6]],
    Y: [[0, 0, 0, 3, 4, 3], [4, 0, 4, 6, 1, 6]], Z: [[0, 0, 4, 0, 0, 6, 4, 6]] };

const angularName = (text) =>
{
    const letters = text.toUpperCase().split (''), u = 6, base = 50, tall = [1, 0.66, 0.84, 0.72, 0.8, 0.9, 0.7, 0.86];
    let x = 8;
    const lines = [];
    letters.forEach ((c, i) =>
    {
        const g = ANGULAR[c], k = i === 0 ? 1.18 : tall[i % tall.length], wide = (i === 0 ? 1.25 : 1) * u;
        if (g) g.forEach ((pts) => { const d = []; for (let j = 0; j < pts.length; j += 2) d.push ((x + pts[j] * wide).toFixed (1) + ',' + (base - (6 - pts[j + 1]) * u * k).toFixed (1)); lines.push (d.join (' ')); });
        x += (g ? 4 * wide : 2 * u) + 11;
    });
    const end = x + 4;
    lines.push ('4,-4 ' + end + ',-4');                                                   // the bar over the name
    lines.push ('40,' + (base + 13) + ' ' + end + ',' + (base + 13) + ' ' + end + ',' + (base - 6));   // and the one under it
    const layer = (cls) => lines.map ((p) => svg ('polyline', { points: p, class: cls }));
    return svg ('svg', { viewBox: '-2 -10 ' + (end + 10) + ' ' + (base + 30), class: 'gf-angular', 'aria-hidden': 'true' }, layer ('ga-edge'), layer ('ga-metal'), layer ('ga-core'));
};

// The figure printed on one gold overdrive's lid: a horseman of the old stories, half man and half horse, swinging a blade
// forward. Our own line drawing (28 Dec 2026, Tom's ask), not a tracing of anyone's artwork.
const HORSEMAN = [
    'M142 70 C122 64 98 62 78 65 C62 67 52 74 50 86 C49 94 50 100 48 108',
    'M70 100 C88 106 110 105 128 98',
    'M52 74 C40 68 28 72 20 84 C13 95 14 110 6 124',
    'M50 82 C40 78 32 84 28 94 C24 106 24 118 16 128',
    'M22 100 C19 110 18 118 11 126',
    'M48 108 C44 114 40 118 40 122 C42 130 46 136 46 144 L44 147 L58 147 L57 143 C57 136 52 128 52 123 C56 118 64 110 70 100',
    'M76 102 C82 110 86 114 84 120 C82 126 80 132 82 140 L80 146 L93 146 L92 141 C92 134 94 126 96 120 C98 114 94 108 90 104',
    'M152 88 C160 90 168 90 176 86 C184 88 190 96 192 106 L196 110 L186 114 L184 108 C182 102 178 98 174 97 C166 100 154 100 146 96',
    'M138 98 C144 104 152 108 160 108 C164 112 164 118 162 126 L165 130 L154 131 L154 126 C155 121 155 117 153 115 C145 114 136 110 128 98',
    'M142 70 C138 60 138 50 143 40',
    'M152 88 C158 80 161 68 160 56',
    'M148 60 C151 62 154 62 157 60',
    'M148 37 C143 31 144 22 151 19 C158 16 164 21 164 27 L166 30 L163 31 C163 35 160 38 156 38',
    'M151 19 C146 16 140 20 141 27 C141 31 143 34 146 35',
    'M156 38 C156 42 153 43 151 41',
    'M159 44 C169 40 179 39 189 40',
    'M160 52 C170 49 180 47 189 47',
    'M189 40 C192 40 193 46 189 47',
    'M187 35 L191 52',
    'M191 41 L237 37 L191 46',
    'M143 40 C133 38 123 41 114 48',
    'M141 48 C133 47 126 50 119 55',
    'M114 48 C109 45 105 48 107 53 C109 58 115 58 119 55' ];
const horseman = () => svg ('svg', { viewBox: '0 0 240 150', class: 'gf-horseman' }, HORSEMAN.map ((d) => svg ('path', { d })));

// A compact pedal's name fills the same share of the box whatever its letters (30 Dec 2026, the photos: the name runs across
// about three quarters of the body). The page measures the name in 'GearRound' once the typeface is in, and sizes it in
// container units of the body; until then the size is a guess and the page draws itself again when the typeface arrives.
const roundWidth = (() =>
{
    const cache = {};
    let ctx = null, asked = false;
    return (text) =>
    {
        if (cache[text]) return cache[text];
        const ready = ! document.fonts || document.fonts.check ('100px GearRound');
        if (! ready && ! asked && document.fonts) { asked = true; document.fonts.load ('100px GearRound').then (() => { Object.keys (cache).forEach ((k) => delete cache[k]); GR.render(); }, () => {}); }
        ctx = ctx || document.createElement ('canvas').getContext ('2d');
        ctx.font = '100px GearRound, sans-serif';
        ctx.letterSpacing = '-2px';         // as the page draws it (-0.02em)
        const w = ctx.measureText (text).width || 100 * text.length * 0.7;
        if (ready) cache[text] = w;
        return w;
    };
}) ();
/** Font size (container units of the body) for a compact pedal's name: one word about 84% of the body's width, two words
    (stepped, as the box prints them) the longer about 76%, each no taller than the photos show. */
const roundFit = (words, wide) =>
{
    const w = Math.max (...words.map (roundWidth));
    if (wide && words.length > 1) return Math.min (wide.longer * 100 / (w * wide.stretch), wide.cap);      // a box that prints its name in wider letters (the face's nameWide)
    return words.length > 1 ? Math.min (76 * 100 / w, 12.5) : Math.min (84 * 100 / w, 24);
};

const buildFace = (key, block, o, type, f) =>
{
    const P = {};
    type.params.forEach ((p) => { P[p.id] = p; });
    const val = (id) => block.v[id] !== undefined ? block.v[id] : P[id] ? P[id].def : undefined;
    const watchers = {};
    const set = (id) => (v, done) => { block.v[id] = v; (watchers[id] || []).forEach ((w) => w (v)); o.setParam (id, v); if (done && ! GR.dragging) GR.render(); };

    const on = !! block.on;
    const setOn = () => { block.on = ! block.on; o.setOn (block.on); GR.render(); };
    const W = wordsFor (block, f);
    const placed = { title: false, power: false, led: false, brand: false };

    const control = (spec) =>
    {
        const p = P[spec.id];
        if (! p) return null;
        const w = widgetFor (p, spec), opts = { name: spec.n === '' ? ' ' : (spec.n || p.label), size: spec.s || 'M', style: spec.style || f.knob, marks: spec.marks, cls: spec.cls, ends: spec.ends, short: spec.short,
                                                show: spec.show, col: spec.col, cap: spec.cap, pick: spec.pick, ring: spec.ring, detent: spec.detent, turn: spec.turn, glyph: spec.glyph, extra: spec.extra, unit: spec.unit, mark: spec.mark,
                                                taper: spec.taper, stops: spec.stops, dots: spec.dots, say: spec.say, order: spec.order, old: spec.old, sweep: spec.sweep,
                                                red: spec.red, print: spec.print, dim: spec.dim ? spec.dim (val) : false };
        // A compact pedal's knob (30 Dec 2026, the photos): no scale, a dot at each end (and one at twelve where the pedal prints it).
        if (f.kind === 'compact' && ! spec.marks && ! spec.w && ! spec.style && (spec.s || 'M') !== 'S' && p.kind !== 'choice' && p.kind !== 'toggle')
            Object.assign (opts, { marks: (f.noon && (spec.s || 'M') === 'L' ? [0, 0.5, 1] : [0, 1]).map ((x) => ({ f: x, t: '' })), pips: f.pips || 3.4 });
        if (spec.minmax) opts.minmax = true;     // the noise suppressor prints MIN and MAX beside its dots
        if (spec.pips) opts.pips = spec.pips;
        if (spec.markR) opts.markR = spec.markR;
        if (spec.rests && spec.rests (val)) opts.cls = (opts.cls ? opts.cls + ' ' : '') + 'rests';      // a knob that does nothing as things stand (Attack while Auto is on)
        if (spec.alt && spec.alt.when (val)) { opts.name = spec.alt.n; opts.textOf = spec.alt.text; }
        if (w === 'dim' && p.choices)    return modeButtons (p, val (p.id), set (p.id), Object.assign (opts, { on, setOn }));
        if (w === 'btns' && p.choices)   return buttons (p, val (p.id), set (p.id), opts);
        if (w === 'rot' && p.choices)    return rotary (p, val (p.id), set (p.id), opts);
        if (w === 'lit')                 return litButton (p, val (p.id), set (p.id), opts);
        if (w === 'dsbtn')               return pushLamp (p, val (p.id), set (p.id), opts);
        if (w === 'bat')                 return toggle (p, val (p.id), set (p.id), opts);
        if (w === 'lcd' && p.choices)    return display (p, val (p.id), set (p.id), opts);
        if (w === 'foot')                return footSwitch (p, val (p.id), set (p.id), opts);
        if (w === 'slider')              return slider (p, val (p.id), set (p.id), opts);
        if (w === 'treadle')             return treadle (p, val (p.id), set (p.id), opts);
        if (w === 'tgauge')              return timeGauge (p, val (p.id), set (p.id), opts);
        if (w === 'pointer' && p.choices) return pointerSwitch (p, val (p.id), set (p.id), opts);
        if (w === 'hslide' && p.choices) return stepSlide (p, val (p.id), set (p.id), opts);
        return knob (p, val (p.id), set (p.id), opts);
    };

    // The name as the gear letters it: 'arc' bends it over a curve, 'angular' draws it in hollow straight-sided letters.
    const nameEl = () => f.nameArt === 'arc' || f.nameArt === 'rise' ? h ('b', { class: 'gf-art', 'aria-label': W.title }, arcName (W.title, key, f.nameArt === 'rise' ? RISE : null))
                       : f.nameArt === 'angular' ? h ('b', { class: 'gf-art', 'aria-label': W.title }, angularName (W.title))
                       : f.kind === 'compact' && W.title.trim().split (/\s+/).length === 2      // a compact pedal steps a two-word name down to the right, as the box prints it
                           ? h ('b', { class: 'gf-two', 'aria-label': W.title }, W.title.trim().split (/\s+/).map ((w) => h ('span', { text: w })))
                       : h ('b', { text: W.title });
    const words = (cls, part) =>
    {
        if (! part && placed.brand) part = 'name';          // the maker's line already has its own place
        if (part === 'brand') return W.brand ? h ('div', { class: 'gf-words own brand-only' }, h ('em', { text: W.brand })) : null;
        if (part === 'sub') return W.sub ? h ('div', { class: 'gf-words sub-only' + (W.own ? ' own' : '') }, h ('small', { text: W.sub })) : null;      // the small line where the gear prints it apart from its name
        return h ('div', { class: 'gf-words' + (W.own ? ' own' : '') + (cls ? ' ' + cls : '') },
            W.brand && part !== 'name' && part !== 'b' ? h ('em', { text: W.brand }) : null, nameEl(), W.sub && part !== 'b' ? h ('small', { text: W.sub }) : null);
    };
    const lamp = () => h ('i', { class: 'gf-led' + (f.lamp ? ' ' + f.lamp : '') + (on ? ' lit' : '') });
    /** A compact pedal's name (30 Dec 2026): round wide letters filling the body as on the box, a two-word name stepped down to
        the right, and the model's line tucked under the end of the name in the same block. */
    const roundName = () =>
    {
        const all = W.title.trim().split (/\s+/), two = all.length === 2, lines = two ? all : [all.join (' ')];
        const b = h ('b', { class: 'gf-rname' + (two ? ' two' : ''), 'aria-label': W.title }, lines.map ((w) => h ('span', { text: w })));
        const block = h ('div', { class: 'gf-words gf-roundwords' + (W.own ? ' own' : '') + (two ? ' two' : '') }, b, W.sub ? h ('small', { text: W.sub }) : null);
        block.style.setProperty ('--fit', roundFit (lines, f.nameWide).toFixed (2) + 'cqi');
        if (f.nameWide && two) { block.classList.add ('wide-name'); block.style.setProperty ('--stretch', f.nameWide.stretch); }
        return block;
    };
    /** The rubber pad: the maker's logo pressed into it where Tom's folder has one (Gear logos, by the maker's line), else the word. */
    const rubber = () =>
    {
        const logo = W.brand ? GR.gearLogo (W.brand, 'gf-emboss') : null;
        return h ('span', { class: 'gf-rubber' + (logo ? ' has-logo' : '') }, logo || (W.brand || ''));
    };

    /** The in/out switch, drawn the way that gear has it. */
    const power = (how, text) =>
    {
        const sw = { role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': 'In', onclick: setOn };
        if (how === 'meter')       // a limiter's meter buttons: GR shows the reduction (in), OFF switches the unit off
            return h ('div', { class: 'gb gb-col' }, h ('div', { class: 'gk-cap', text: 'Meter' }), h ('div', { class: 'gb-row' },
                h ('button', { class: 'gb-btn' + (on ? ' in' : ''), 'aria-pressed': on ? 'true' : 'false', onclick: () => { if (! on) setOn(); } }, 'GR'),
                h ('button', { class: 'gb-btn' + (on ? '' : ' in'), 'aria-pressed': on ? 'false' : 'true', onclick: () => { if (on) setOn(); } }, 'OFF')));
        if (how === 'bat')         // a bat switch under a jewel lamp
            return h ('div', { class: 'gt gf-pbat' }, h ('i', { class: 'gf-jewel-lamp' + (on ? ' lit' : '') }),
                h ('button', Object.assign ({ class: 'gt-sw' + (on ? ' up' : '') }, sw), h ('span', { class: 'gt-end hi', text: 'On' }), h ('i', { class: 'gt-bat' }), h ('span', { class: 'gt-end', text: 'Off' })),
                h ('div', { class: 'gk-cap', text: 'Power' }));
        if (how === 'dimbypass')   // the spatial chorus's BYPASS: a black push switch, in = bypass on = the effect off
            return h ('div', { class: 'gdim-push' + (on ? '' : ' in') }, h ('div', { class: 'gdim-marks' }, h ('span', { text: 'ON' }), h ('span', { text: 'OFF' })),
                h ('button', { role: 'switch', 'aria-checked': on ? 'false' : 'true', 'aria-label': 'Bypass', onclick: setOn }));
        if (how === 'lit')         // a push button that lights
            return h ('div', { class: 'gb glit' }, h ('button', Object.assign ({ class: 'glit-btn big' + (on ? ' on' : '') }, sw), text || 'IN'));
        if (how === 'tbpower')     // the valve combo's red lamp and its two bat switches (POWER is the amp's on switch; STANDBY only a picture, at HT)
            return h ('div', { class: 'gx-tbpow' },
                h ('div', { class: 'gx-tbcol' }, h ('span', { class: 'gx-tbw', text: 'Power' }),
                    h ('div', { class: 'gx-tbrow' }, h ('i', { class: 'gf-jewel-lamp' + (on ? ' lit' : '') }),
                        h ('button', Object.assign ({ class: 'gx-tbtog' + (on ? ' on' : '') }, sw), h ('span', { text: 'Off' }), h ('i'), h ('span', { text: 'On' })))),
                h ('div', { class: 'gx-tbcol', 'aria-hidden': 'true' }, h ('span', { class: 'gx-tbw', text: 'Standby' }),
                    h ('div', { class: 'gx-tbrow' }, h ('div', { class: 'gx-tbtog on' }, h ('span', { text: '' }), h ('i'), h ('span', { text: 'HT' })))),
                W.brand ? h ('div', { class: 'gx-tbprod' }, 'A ', h ('b', { text: W.brand }), ' PRODUCT') : null);
        if (how === 'mhpower')     // the stack head's red POWER rocker (the amp's on switch) and its black STANDBY rocker (only a picture, on)
            return h ('div', { class: 'gx-mhpow' },
                h ('button', Object.assign ({ class: 'gx-mhrock red' + (on ? ' on' : '') }, sw), h ('i'), h ('span', { text: 'Power' })),
                h ('div', { class: 'gx-mhrock on', 'aria-hidden': 'true' }, h ('i'), h ('span', { text: 'Standby' })));
        if (how === 'dsin')        // the de-esser module's IN: a round black push button, the word and its red lamp under it
            return h ('div', { class: 'gx-dsbtn' }, h ('button', Object.assign ({ class: 'gx-dspush' + (on ? ' in' : '') }, sw), h ('i')),
                h ('div', { class: 'gx-dsled' }, h ('span', { text: text || 'IN' }), h ('i', { class: on ? 'lit' : '' })));
        if (how === 'latch')       // the round metal button at the end of a console module
            return h ('button', Object.assign ({ class: 'gf-latch' + (on ? ' on' : '') }, sw), h ('i'));
        if (how === 'foot')        // a small footswitch under its lamp
            return h ('div', { class: 'gfs' }, h ('i', { class: 'gf-led' + (on ? ' lit' : '') }), h ('button', Object.assign ({ class: 'gf-fsw' }, sw), h ('i')), h ('div', { class: 'gk-cap', text: text || 'On' }));
        return h ('button', Object.assign ({ class: 'gf-power' + (on ? ' on' : '') }, sw), h ('i'), h ('span', { text: text || 'IN' }));
    };

    const node = (n) =>
    {
        if (! n) return null;
        if (Array.isArray (n)) return h ('div', { class: 'gf-row' }, n.map (node));
        if (n.id) return control (n);
        if (n.box) return h ('div', { class: 'gl gl-' + n.box }, n.kids.map (node));
        if (n.vu) return h ('div', { class: 'gf-side' }, meter (key, block, n.vu, n.words, n.rest, n.lvl));
        if (n.ladder) return h ('div', { class: 'gf-side' }, ladder (key, block, n.opts));
        if (n.level) return levelColumn (key, block);
        if (n.title) { if (n.part === 'brand') { placed.brand = true; return words ('', 'brand'); } placed.title = true; return words ('', n.part); }
        if (n.power) { placed.power = true; return power (n.power, n.text); }
        if (n.led) { placed.led = true; return lamp(); }
        if (n.reel) return h ('div', { class: 'gf-reel' + (on ? ' spin' : '') }, h ('i'));
        if (n.gauge && P[n.gauge])
        {
            const g = gauge (n.words, n.marks), show = (v) => g.set (toFrac (P[n.gauge], v));
            show (val (n.gauge));
            (watchers[n.gauge] = watchers[n.gauge] || []).push (show);
            return g.el;
        }
        if (n.deco === 'lamps')       // the two lamps over a threshold knob: under it, over it (lit by how far the meter reads)
            return h ('div', { class: 'gx-lamps' }, h ('span', { text: 'Below' }), h ('i', { class: 'lo' }), h ('i', { class: 'hi' }), h ('span', { text: 'Above' }));
        if (n.deco === 'meterbtns')   // the meter's three push buttons; the meter always shows the gain change, so that one stays in
            return h ('div', { class: 'gx-meterbtns' }, h ('div', { class: 'gx-mb-row' }, ['Input', 'Output', 'Gain Change'].map ((t, i) =>
                h ('div', { class: 'gx-mb' }, h ('span', { text: t }), h ('i', { class: i === 2 ? 'in' : '' })))), h ('div', { class: 'gx-mb-cap', text: 'Meter' }));
        if (n.deco === 'dimlamp') return h ('i', { class: 'gx-dimlamp' + (on ? ' lit' : '') });      // the effect lamp under the mode buttons
        if (n.deco === 'dimjack') return h ('div', { class: 'gx gx-dimjack', 'aria-hidden': 'true' }, h ('span', { text: n.text || '' }), h ('i'));   // the REMOTE socket: only a picture
        if (n.deco === 'dimpower')      // the power lamp and switch: only a picture (the rig is on)
            return h ('div', { class: 'gx-dimpower', 'aria-hidden': 'true' }, h ('i', { class: 'gx-dimlamp lit' }), h ('span', { class: 'gx', text: n.text || '' }),
                h ('div', { class: 'gdim-push in' }, h ('b'), h ('div', { class: 'gdim-marks' }, h ('span', { text: 'ON' }), h ('span', { text: 'OFF' }))));
        if (n.deco === 'fixed')        // a knob printed on the panel to look like the real one: it turns nothing, so it cannot be turned
            return h ('div', { class: 'gk gk-size-S gk-fixed', 'aria-hidden': 'true' }, h ('div', { class: 'gk-cap', text: n.text || '' }),
                h ('div', { class: 'gk-dial' }, h ('div', { class: 'gk-turn gk-' + f.knob, style: { transform: 'rotate(0deg)' } })), h ('div', { class: 'gk-val' }));
        if (n.deco === 'mhmodel')      // the model's own words on the gold panel, from Tom's file (big name, small line under it)
            return h ('div', { class: 'gx-mhmodel' }, h ('b', { text: W.own ? W.title : '' }), h ('small', { text: W.own ? W.sub : '' }));
        if (n.deco === 'mhjack') return h ('div', { class: 'gx-mhjack', 'aria-hidden': 'true' }, h ('i'), h ('span', { text: n.text || '' }));
        if (n.deco === 'mhpush') return h ('div', { class: 'gx-mhpush', 'aria-hidden': 'true' }, h ('span', { text: n.text || '' }), h ('i'));
        if (n.deco.indexOf ('mhbtn') === 0) return h ('div', { class: 'gx-' + n.deco, 'aria-hidden': 'true' }, h ('i'), h ('span', { text: n.text || '' }));
        if (n.deco === 'mht') return h ('div', { class: 'gx-mht' }, h ('span', { text: (n.text || '').replace (' (', '\n(') }));
        if (n.deco === 'ffio') return h ('div', { class: 'gx-ffio', 'aria-hidden': 'true' }, h ('span', { text: 'In' }), h ('span', { text: 'Out' }));     // the round fuzz's jack hump
        if (n.deco === 'tbjack') return h ('i', { class: 'gx-tbjack', 'aria-hidden': 'true' });
        if (n.deco === 'valve') return h ('div', { class: 'gf-valve' + (on ? ' lit' : '') }, h ('i'));
        if (n.deco === 'dstop')        // the de-esser module's head: the maker's mark, the screw, the model (from Tom's file only)
            return h ('div', { class: 'gx-dstop' }, h ('span', { class: 'gx-dsmk' }, W.brand ? GR.gearLogo (W.brand) || W.brand : ''), h ('i', { class: 'gx-dsscrew' }), h ('b', { text: W.own ? W.title : '' }));
        if (n.deco === 'dsfoot')       // its foot: the words either side of the handle that pulls it from the rack
            return h ('div', { class: 'gx-dsfoot', 'aria-hidden': 'true' }, h ('span', { text: 'DE-' }), h ('i'), h ('span', { text: 'ESSER' }));
        if (n.deco === 'horseman')     // Tom's own picture of the lid's figure ("<name> art.svg" in his Gear logos folder), else our made-up one
        {
            const art = W.own && W.title ? GR.gearLogo (W.title + ' art', 'gf-lidart') : null;
            return h ('div', { class: 'gx gx-horseman' + (art ? ' has-art' : ''), 'aria-hidden': 'true' }, art || horseman());
        }
        if (n.deco === 'dlxover')      // the pedal's OverLoad lamp, lit by the effect's own meter
        {
            const el = h ('div', { class: 'gx gx-dlxover', text: n.text || '' }), fx = /^fx(\d+)\.(\d+)/.exec (key), mfx = /^mfx(\d+)\./.exec (key);
            if (fx || mfx) { needles.set (key + '.over', { over: true, el, block, chain: fx ? Number (fx[1]) : -1, slot: fx ? Number (fx[2]) : -1, mixfx: mfx ? Number (mfx[1]) : -1, seen: performance.now() }); startNeedles(); }
            return el;
        }
        if (n.deco === 'gescale') return h ('div', { class: 'gx gx-gescale', 'aria-hidden': 'true' }, h ('span', { text: '+15' }), h ('span', { text: '0' }), h ('span', { text: '-15' }));
        if (n.deco === 'reduce')       // the noise suppressor's REDUCTION lamp: lit while it is turning the sound down (its own meter)
        {
            const el = h ('i', { class: 'gf-led' }), fx = /^fx(\d+)\.(\d+)/.exec (key);
            if (fx) { needles.set (key + '.reduce', { reduce: true, el, block, chain: Number (fx[1]), slot: Number (fx[2]), mixfx: -1, seed: needles.size, seen: performance.now() }); startNeedles(); }
            return h ('div', { class: 'gx gx-reduce' }, el, h ('span', { text: n.text || '' }));
        }
        if (n.deco === 'act')          // the source enhancer's Active lamp: lit while its detector reads over Threshold
        {
            const el = h ('i', { class: 'gf-led green' }), fx = /^fx(\d+)\.(\d+)/.exec (key), ch = /^ch(\d+)\.(\d+)/.exec (key);
            needles.set (key + '.act', { act: true, el, block, chain: fx ? Number (fx[1]) : -1, slot: fx ? Number (fx[2]) : ch ? Number (ch[2]) : -1,
                                         channel: ch ? Number (ch[1]) : -1, seed: needles.size, seen: performance.now() });
            startNeedles();
            return el;
        }
        if (n.deco === 'dlxdiag') return h ('div', { class: 'gx gx-dlxdiag', 'aria-hidden': 'true' }, h ('span', { text: n.text || '' }));   // lettering that runs along the panel's slanted edge
        if (n.deco) return h ('div', { class: 'gx gx-' + n.deco, text: n.text || '' });
        return null;
    };

    // Every setting the type has is on the face: the ones the face names, then any others on a last row.
    const named = new Set (idsIn (f.lay, []).concat (idsIn (f.add || [], [])));
    const rest = type.params.filter ((p) => ! named.has (p.id) && (! f.only || f.only (p.id))).map ((p) => K (p.id, f.add ? 'M' : 'S'));
    const rowEls = f.lay.concat (rest.length && ! f.add ? [rest] : []).map (node);
    // The strip under a copy of real gear: what we added, as plain knobs a finger can turn.
    // A drive in a chain has Match on that strip too (a face with nothing of ours gets the strip for it alone).
    const match = isDrive (block.type) ? matchButton (key, block) : null;
    const added = f.add || match ? h ('div', { class: 'gf-added' + (on ? '' : ' off') }, (f.add ? f.add.concat (rest) : []).map ((k) => control (Object.assign ({ style: 'flat' }, k))), match) : null;
    if (rowEls[0]) rowEls[0].classList.add ('first');

    const asSliders = h ('button', { class: 'gf-plain', onclick: () => setPlain (block.type, true) }, 'Sliders');
    const foot = h ('div', { class: 'gf-foot' }, h ('span'), asSliders);
    const state = (on ? ' on' : ' off') + (W.own ? ' named' : '');
    const sw = (cls, kids) => h ('button', { class: cls, role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': 'On', onclick: setOn }, kids);

    let face;
    if (f.kind === 'rack')
    {
        // Rack ears with screws; the name and the IN button on a head line unless the layout has put them somewhere of its own.
        const head = placed.title && placed.power ? null
            : h ('div', { class: 'gf-head' }, placed.title ? h ('span') : words(), placed.power ? null : h ('div', { class: 'gf-head-r' }, power ('in')));
        face = h ('div', { class: 'gf gf-rack ' + f.cls + state }, h ('i', { class: 'gf-ear l' }), h ('i', { class: 'gf-ear r' }), head, h ('div', { class: 'gf-rows' }, rowEls), foot);
    }
    else if (f.kind === 'module')
        // A tall narrow module for a frame of studio modules (the de-esser): no rack ears, everything on the one panel.
        face = h ('div', { class: 'gf gf-module ' + f.cls + state }, h ('div', { class: 'gf-rows' }, rowEls), foot);
    else if (f.kind === 'amp' || f.kind === 'amphead')
    {
        const jewel = h ('button', { class: 'gf-jewel' + (on ? ' lit' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': 'On', onclick: setOn }, h ('i'), h ('span', { text: on ? 'ON' : 'OFF' }));
        face = h ('div', { class: 'gf gf-' + f.kind + ' ' + f.cls + state },
            h ('div', { class: 'gf-panel' }, h ('div', { class: 'gf-rows' }, rowEls), f.kind === 'amp' ? words ('script') : null, jewel),
            h ('div', { class: 'gf-cloth' }, f.kind === 'amp' ? (W.brand ? h ('span', { class: 'gf-badge' + (GR.gearLogo (W.brand) ? ' has-logo' : '') }, GR.gearLogo (W.brand) || W.brand) : null) : words ('plate')),
            foot);
    }
    else if (f.kind === 'fliptop')
    {
        // A small head on top (its chrome panel, the knobs, the lamp), the tall cab under it with the maker's plate at its corner.
        const jewel = h ('button', { class: 'gf-jewel' + (on ? ' lit' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', 'aria-label': 'On', onclick: setOn }, h ('i'), h ('span', { text: on ? 'ON' : 'OFF' }));
        face = h ('div', { class: 'gf gf-fliptop ' + f.cls + state },
            h ('div', { class: 'gf-fhead' }, h ('div', { class: 'gf-panel' }, h ('div', { class: 'gf-rows' }, rowEls), words ('script', 'name'), jewel)),
            h ('div', { class: 'gf-fcab' }, h ('i', { class: 'gf-corner tl' }), h ('i', { class: 'gf-corner tr' }), h ('i', { class: 'gf-corner bl' }), h ('i', { class: 'gf-corner br' }),
                h ('div', { class: 'gf-grille' }, h ('span', { class: 'gf-fplate' }, h ('b', { text: W.brand || W.title }), W.sub ? h ('small', { text: W.sub }) : null))),
            foot);
    }
    else if (f.kind === 'mhead')
    {
        // The head's front: the black cloth inside its white piping with the maker's name in script, the gold panel along the bottom.
        face = h ('div', { class: 'gf gf-mhead ' + f.cls + state },
            h ('div', { class: 'gf-mhcloth' }, h ('span', { class: 'gf-mhlogo' + (GR.gearLogo (W.brand) ? ' has-logo' : '') }, GR.gearLogo (W.brand) || W.brand || W.title)),
            h ('div', { class: 'gf-mhpanel' }, h ('div', { class: 'gf-panel' }, h ('div', { class: 'gf-rows' }, rowEls))),
            foot);
    }
    else if (f.kind === 'topboost')
    {
        // The top panel as seen from above, then the front of the cabinet: the black band with the maker's name and the diamond grille.
        face = h ('div', { class: 'gf gf-topboost ' + f.cls + state },
            h ('div', { class: 'gf-tbtop' }, h ('div', { class: 'gf-panel' }, h ('div', { class: 'gf-rows' }, rowEls))),
            h ('div', { class: 'gf-tbfront' }, h ('div', { class: 'gf-tbband' }, h ('span', { class: 'gf-tblogo' + (GR.gearLogo (W.brand) ? ' has-logo' : '') }, GR.gearLogo (W.brand) || W.brand || W.title)), h ('div', { class: 'gf-tbgrille' })),
            foot);
    }
    else if (f.kind === 'rocker')
    {
        face = h ('div', { class: 'gf gf-rocker ' + f.cls + (f.right ? ' tread-right' : '') + state },
            h ('div', { class: 'gf-tread-side' }, rowEls[0]),   // (a treadle with the name on its own plate: f.treadName, below)
            h ('div', { class: 'gf-trims' }, words(), lamp(), rowEls.slice (1),
                h ('button', { class: 'gf-toeswitch' + (on ? ' on' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', onclick: setOn }, on ? 'On' : 'Off'),
                foot));
    }
    else if (f.kind === 'wahtop')
    {
        // The whole pedal from above: the base round the treadle, the toe at the top. The toe end of the base is drawn folded up in
        // front of the toe so its plate shows; the on switch is under the toe on the real pedal, so here it is a plain button below.
        const plate = f.treadWord ? null : h ('div', { class: 'gf-wtoe' }, h ('span', { class: 'gf-wplate' + (GR.gearLogo (W.title) ? ' has-logo' : '') }, GR.gearLogo (W.title) || W.title));
        face = h ('div', { class: 'gf gf-wahtop ' + f.cls + state },
            h ('div', { class: 'gf-wbase' }, plate, h ('i', { class: 'gf-wscrew l' }), h ('i', { class: 'gf-wscrew r' }), rowEls[0]),
            h ('div', { class: 'gf-wunder' }, lamp(),
                h ('button', { class: 'gf-toeswitch' + (on ? ' on' : ''), role: 'switch', 'aria-checked': on ? 'true' : 'false', onclick: setOn }, on ? 'On' : 'Off'), foot));
        if (f.treadWord)
        {
            // The 1967 treadle as it is from above (two photos straightened to a top view, 30 Dec 2026): the word is not along the
            // pedal but stacked down it, each letter upright to the player, the first letter at the toe; a smooth panel round it,
            // the ribs running toe to heel, and the jacks' words stacked the same way on two strips beside it (the output's side
            // on the left). The word is Tom's own picture when his Gear logos folder has "<name> art.svg" (as the gold overdrive's
            // figure), else the letters in a wide serif face.
            const grip = face.querySelector ('.gtr-grip'), word = W.brand || W.title;
            const art = W.own && W.title ? GR.gearLogo (W.title + ' art', 'gtr-art') : null;
            if (art) art.setAttribute ('preserveAspectRatio', 'none');     // the picture fills the letters' own box, measured on the 1967 photo
            const stack = (text, cls) => h ('span', { class: cls }, Array.from (String (text).toUpperCase()).filter ((c) => c.trim()).map ((c) => h ('b', { text: c })));
            if (grip) grip.append (stack ('Amplifier', 'gtr-side l'), stack ('Instrument', 'gtr-side r'),
                                   h ('span', { class: 'gtr-word' + (art ? ' has-logo' : '') }, art || stack (word, 'gtr-letters')));
        }
    }
    else if (f.kind === 'compact')
    {
        // A compact pedal in its two steps, as the real box has them (Tom, 6 Dec 2026): the narrower deck with the lamp and the
        // knobs, then the wider body with the name and the big rubber pad the foot presses, its thumb screw under it.
        face = h ('div', { class: 'gf gf-compact ' + f.cls + (f.wide ? ' wide' : '') + (f.under ? ' cap-under' : '') + (f.panel ? ' top-panel' : '') + state },
            h ('div', { class: 'gf-deck' }, h ('div', { class: 'gf-deck-in' },
                f.nocheck ? null : h ('div', { class: 'gf-check' }, h ('span', { text: f.check || 'CHECK' }), lamp()), h ('div', { class: 'gf-rows' }, rowEls))),
            h ('div', { class: 'gf-body' },
                h ('i', { class: 'gf-hinge l' }), h ('i', { class: 'gf-hinge r' }),
                h ('div', { class: 'gf-io' }, h ('span', {}, h ('i', { text: '\u2190' }), 'OUTPUT'), h ('span', {}, 'INPUT', h ('i', { text: '\u2190' }))),
                h ('div', { class: 'gf-band' }, roundName()),
                sw ('gf-plate', [rubber()]),
                h ('div', { class: 'gf-under' }, h ('i', { class: 'gf-thumb' }), foot)));
    }
    else
    {
        // A pedal: knobs at the top, its words, the lamp, and the switch the foot presses.
        face = h ('div', { class: 'gf gf-' + f.kind + ' ' + f.cls + (f.wide ? ' wide' : '') + (f.under ? ' cap-under' : '') + state + (f.foot ? ' foot-' + f.foot : '') },
            placed.led || f.foot === 'none' ? null : h ('div', { class: 'gf-top' }, lamp()),
            h ('div', { class: 'gf-rows' }, rowEls),
            f.foot === 'none' ? null : h ('div', { class: 'gf-base' }, placed.title ? null : words(), f.foot === 'square' ? sw ('gf-sq', h ('i')) : sw ('gf-fsw', h ('i'))),
            f.brandLast && W.brand ? (f.plate ? h ('div', { class: 'gf-brandline plate', 'aria-label': W.brand }, plateName (f.plate (W.brand), key)) : h ('div', { class: 'gf-brandline', text: W.brand })) : null,
            foot);
    }

    if (f.treadName) { const grip = face.querySelector ('.gtr-grip'); if (grip) grip.append (h ('span', { class: 'gtr-name' }, angularName (W.title))); }
    return h ('div', { class: 'gface' }, face, added);
};

// ---------------------------------------------------------------- the small faces on the pedalboard

// Tom, 3 Dec 2026: the blocks of the chain view should mimic the gear too. Each is the same gear seen from further
// off: the same finish (the classes of the big faces), the right shape, its lamp, and its main knobs standing where
// they are set. Only a picture: the button round it (screens.js) opens the effect's page, as before.
const plainPicture = GR.pedalPicture;

GR.pedalPicture = (slot) =>
{
    const f = faceOf (slot), type = (GR.state.types || {})[slot.type];
    if (! f || ! type || ! f.m) return plainPicture (slot);

    const m = f.m, P = {};
    type.params.forEach ((p) => { P[p.id] = p; });
    const v = slot.v || {};
    const frac = (id) => P[id] ? toFrac (P[id], v[id] !== undefined ? v[id] : P[id].def) : 0.5;
    const own = GR.gearNameOf (slot);
    const name = (own && own.name) || (f !== FACES[slot.type] ? f.title : '') || GR.shortName (type.name);

    // The knobs shown: the ones the face names for its small picture, else the first row's.
    const firstKnobs = idsIn (f.lay[0], []).filter ((id) => P[id] && (P[id].kind === 'knob' || ! P[id].kind));
    const ids = (m.n || firstKnobs).filter ((id) => P[id]).slice (0, m.k === 'head' ? 6 : 4);
    const kn = (id, i) =>
    {
        const el = h ('i', { class: 'gm-k' }, h ('b', { class: 'gk-turn gk-' + f.knob }));
        el.firstChild.style.transform = 'rotate(' + (-SWEEP + 2 * SWEEP * frac (id)).toFixed (0) + 'deg)';
        if (m.caps && m.caps[i]) el.style.setProperty ('--cap', m.caps[i]);
        return el;
    };
    const knobs = (cls) => h ('div', { class: 'gm-knobs' + (cls ? ' ' + cls : '') + ' n' + ids.length }, ids.map (kn));
    const lamp = h ('i', { class: 'gm-led' + (f.lamp ? ' ' + f.lamp : '') });
    const label = h ('div', { class: 'gm-name', text: name });
    const under = h ('div', { class: 'pedal-name', text: name });
    let parts, outside = false;

    if (m.k === 'compact')
    {
        const top = m.sliders
            ? h ('div', { class: 'gm-slots' }, m.sliders.map ((id) => { const s = h ('i'); s.style.setProperty ('--t', (100 - frac (id) * 100).toFixed (0) + '%'); return s; }))
            : knobs();
        parts = [lamp, top, label, h ('div', { class: 'gm-plate' }, h ('i'), h ('span'))];
    }
    else if (m.k === 'ts')      parts = [lamp, knobs ('ts'), label, h ('div', { class: 'gm-sq' })];
    else if (m.k === 'round')   parts = [knobs ('eyes'), label, h ('div', { class: 'gm-fsw' }), lamp];
    else if (m.k === 'rocker')  parts = [h ('div', { class: 'gm-tread' }), label, lamp];
    else if (m.k === 'amp')     parts = [h ('div', { class: 'gm-panel' }, knobs(), lamp), h ('div', { class: 'gm-cloth' }, label)];
    else if (m.k === 'fliptop') parts = [h ('div', { class: 'gm-panel' }, knobs(), lamp), h ('div', { class: 'gm-cab' }, h ('div', { class: 'gm-cloth' }, label))];
    else if (m.k === 'head')    parts = [h ('div', { class: 'gm-cloth' }, label), h ('div', { class: 'gm-panel' }, knobs(), lamp)];
    else if (m.k === 'rack')
    {
        outside = true;
        const win = /^vu/.test (m.win || '') ? h ('div', { class: 'gm-vu' }, h ('i'))
                  : m.win === 'reels' ? h ('div', { class: 'gm-reels' }, h ('i'), h ('i'))
                  : m.win === 'valve' ? h ('div', { class: 'gm-valve' })
                  : m.win === 'gauge' ? h ('div', { class: 'gm-vu small' }, h ('i'))
                  : m.win === 'remote' ? h ('div', { class: 'gm-remote' }, h ('b'), h ('i'), h ('i'), h ('i'), h ('i'))
                  : m.win === 'lit' ? h ('div', { class: 'gm-lit' })
                  : m.win === 'leds' ? h ('div', { class: 'gm-leds' }, h ('i'), h ('i'), h ('i'), h ('i'), h ('i'))
                  : m.win === 'lcd' ? h ('div', { class: 'gm-lcd' }) : null;
        const btns = m.btns ? h ('div', { class: 'gm-btns' }, Array.from ({ length: m.btns }, () => h ('i'))) : null;
        const order = m.win === 'vu-left' ? [win, knobs()] : m.win === 'vu-mid' ? [knobs ('split'), win] : m.win === 'reels' ? [win, knobs()] : [knobs(), btns, win];
        parts = [h ('div', { class: 'gm-unit ' + f.cls + (m.win ? ' w-' + m.win : '') }, h ('i', { class: 'gm-ear l' }), h ('i', { class: 'gm-ear r' }), order, lamp), under];
    }
    else                        parts = [lamp, knobs (m.tri ? 'tri' : ''), m.win === 'lcd' ? h ('div', { class: 'gm-lcd' }) : null, label, h ('div', { class: 'gm-fsw' })];

    // The outer box is the block's place on the pedalboard (and what the sizes inside are measured from); the inner one is the gear.
    return h ('div', { class: 'pedal gmw' + (slot.on ? ' on' : '') },
        h ('div', { class: 'gm gm-' + m.k + (outside ? ' k-rack' : ' ' + f.cls) + (m.right ? ' right' : '') + (slot.on ? ' on' : '') }, parts));
};

// ---------------------------------------------------------------- hooking it in

const plainBlock = GR.block;

GR.block = (key, block, o) =>
{
    const el = plainBlock (key, block, o);
    const type = (GR.state.types || {})[block.type];
    const f = faceOf (block, key);
    const body = el.querySelector ('.block-body');

    // Tom's own name for the gear, over the name the rig has for it.
    const own = GR.gearNameOf (block), nameEl = el.querySelector ('.block-name b');
    if (own && own.name && nameEl) { nameEl.textContent = own.name + (own.sub ? ' ' + own.sub : ''); nameEl.title = type ? type.name : ''; }

    if (! f || ! type || ! body) return el;

    if (isPlain (block.type))
    {
        body.append (h ('div', { class: 'row block-tools' }, h ('button', { class: 'btn tiny ghost', onclick: () => setPlain (block.type, false) }, 'Face')));
        return el;
    }

    const tools = body.querySelector ('.block-tools');
    const hints = [...body.querySelectorAll ('p.hint')];
    body.replaceChildren (...(f.sat ? [satBar (key, block, o)] : f.ms ? [msBar (key, block)] : []), buildFace (key, block, o, type, f), ...hints, ...(tools ? [tools] : []));
    body.classList.add ('faced');
    el.classList.add ('has-face');
    return el;
};
})();
