/* The remote screen: the part every screen shares (docs/remote.md).
 *
 * The page is plain JavaScript with no libraries, so the rig can serve it with no internet.
 * It talks to one "backend": the real rig over the network (/api/state, /api/live, /api/cmd),
 * or the demo in demo.js, which answers the same three questions from a copy kept in the page.
 *
 *   GR.state   what changes only when somebody changes it (RemoteApi::state)
 *   GR.live    what moves by itself, about eight times a second (RemoteApi::live)
 *   GR.ui      what this screen is showing (which tab, which sheet), kept in the page only
 *   GR.send    asks the rig to do one thing (RemoteApi::command)
 *
 * A screen is a function that builds its part of the page from GR.state. The whole screen is
 * built again when the state changes; only the moving parts (meters, beat, loop positions)
 * are touched on each live tick, through GR.onLive.
 */
'use strict';

const GR = window.GR = {
    state: null,
    live: null,
    ui: { tab: 'looper', open: {}, mixView: 'main', fxChain: 0, buildTab: 'tracks', buildBank: 0, songFilter: '' },
    screens: {},        // name -> function (root)
    onLive: null,       // set by the screen now showing
    sheetStack: [],
    dragging: 0,
    demo: false,
    lost: false,
};

// ---------------------------------------------------------------- small helpers

/** h('div', { class: 'card', onclick: fn }, child, 'text', [more]) */
function h (tag, attrs, ...kids)
{
    const e = document.createElement (tag);

    for (const k in (attrs || {}))
    {
        const v = attrs[k];

        if (v === undefined || v === null || v === false) continue;

        if (k === 'class')                      e.className = v;
        else if (k === 'text')                  e.textContent = v;
        else if (k === 'style')                 Object.keys (v).forEach ((p) => { if (p.startsWith ('--')) e.style.setProperty (p, v[p]); else e.style[p] = v[p]; });
        else if (k.startsWith ('on'))           e.addEventListener (k.slice (2), v);
        else if (k === 'value' || k === 'checked' || k === 'disabled' || k === 'selected') e[k] = v;
        else                                    e.setAttribute (k, v === true ? '' : v);
    }

    const add = (kid) =>
    {
        if (kid === undefined || kid === null || kid === false) return;
        if (Array.isArray (kid))                kid.forEach (add);
        else                                    e.append (kid instanceof Node ? kid : document.createTextNode (String (kid)));
    };

    kids.forEach (add);
    return e;
}

GR.h = h;
GR.copy = (x) => JSON.parse (JSON.stringify (x));
GR.clamp = (v, lo, hi) => Math.min (hi, Math.max (lo, v));

GR.remember = (key, value) => { try { localStorage.setItem ('gigrig.' + key, JSON.stringify (value)); } catch (e) { /* private window */ } };
GR.recall = (key, otherwise) =>
{
    try { const v = localStorage.getItem ('gigrig.' + key); return v === null ? otherwise : JSON.parse (v); }
    catch (e) { return otherwise; }
};

/** "-6.0", "+2.5", "off" */
GR.db = (v) =>
{
    const off = GR.state ? GR.state.mixer.offDb : -90;
    if (v <= off + 0.5) return 'off';
    return (v > 0.04 ? '+' : '') + (Math.abs (v) < 0.05 ? '0.0' : v.toFixed (1));
};

// A fader's travel (0 at the bottom, 1 at the top) to decibels and back: 0 dB sits three quarters of the way up.
GR.faderDb = (p) =>
{
    const off = GR.state ? GR.state.mixer.offDb : -90;
    if (p <= 0.03)  return off;
    if (p >= 0.5)   return -10 + (p - 0.5) * 40;
    if (p >= 0.25)  return -30 + (p - 0.25) * 80;
    return -60 + (p - 0.03) / 0.22 * 30;
};

GR.faderPos = (db) =>
{
    if (db <= -60)  return db <= -89 ? 0 : 0.03;
    if (db >= -10)  return Math.min (1, 0.5 + (db + 10) / 40);
    if (db >= -30)  return 0.25 + (db + 30) / 80;
    return 0.03 + (db + 60) / 30 * 0.22;
};

/** A meter's peak (0 to 1 and over) to how much of the bar is lit. */
GR.meterPos = (peak) =>
{
    if (! (peak > 0.00001)) return 0;
    const db = 20 * Math.log10 (peak);
    return GR.clamp ((db + 60) / 60, 0, 1);
};

// ---------------------------------------------------------------- the backend

const real =
{
    queue: Promise.resolve(),
    stateV: -1,
    waiting: 0,     // orders made and not yet answered
    orders: 0,      // every order ever made

    async get (path)
    {
        const r = await fetch (path, { cache: 'no-store' });
        if (! r.ok) throw new Error ('the rig answered ' + r.status);
        return r.json();
    },

    // Commands go one at a time, in the order they were made (a switch going down must arrive before it comes up).
    cmd (c)
    {
        const run = async () =>
        {
            const r = await fetch ('/api/cmd', { method: 'POST', body: JSON.stringify (c), headers: { 'Content-Type': 'application/json' } });
            if (! r.ok) throw new Error ('the rig answered ' + r.status);
            return r.json();
        };

        // Counted, so the page never takes in a copy of the rig that is older than an order still on its way (see tick).
        real.waiting++;
        real.orders++;
        const p = real.queue.then (run, run).finally (() => { real.waiting--; });
        real.queue = p.catch (() => {});
        return p;
    },

    async tick()
    {
        const l = await real.get ('/api/live');
        GR.live = l.l;
        GR.liveSeq = (GR.liveSeq || 0) + 1;      // counts live reads, so a screen can wait for one begun after an order was answered
        GR.followBoardKnob (l.l && l.l.adj);
        startCheckAtPowerOn (l.l);
        openEffectOnHold (l.l);
        askPhantom (l.l);

        // A fader moved fast leaves orders still on their way when the finger lifts. A copy of the rig read in between holds
        // a place the fader has already left, and drawing it made the fader wiggle before it settled (Tom, 7 Dec 2026).
        // So the rig's copy is only taken in once every order has been answered, and never one read while an order went out.
        if (l.v !== real.stateV && ! GR.ordersWaiting())
        {
            const before = real.orders;
            const s = await real.get ('/api/state');
            if (before !== real.orders || GR.ordersWaiting()) return false;
            real.stateV = s.v;
            GR.state = s.s;
            newBuildSeen (s.s.build);
            return true;
        }

        return false;
    },

    async report()   { const r = await fetch ('/api/report', { cache: 'no-store' }); return r.text(); },
};

const demoBackend =
{
    cmd (c)          { return Promise.resolve (GR.demoRig.command (c)); },
    async tick()
    {
        const changed = GR.demoRig.changed;
        if (changed) { GR.demoRig.changed = false; GR.state = GR.demoRig.state; }
        GR.live = GR.demoRig.live();
        GR.liveSeq = (GR.liveSeq || 0) + 1;
        startCheckAtPowerOn (GR.live);
        openEffectOnHold (GR.live);
        askPhantom (GR.live);
        return changed;
    },
    async report()   { return GR.demoRig.report(); },
};

let backend = real;

/** Asks the rig to do one thing. Shows what went wrong, or the rig's note. Returns the rig's answer. */
GR.send = async (c, quiet) =>
{
    try
    {
        const r = await backend.cmd (c);

        if (r && r.ok === false && /^Not allowed:/.test (r.error || '')) GR.blocked (r.error);
        else if (r && r.ok === false)   GR.toast (r.error || 'The rig could not do that.', true);
        else if (r && r.note && ! quiet) GR.toast (r.note);

        return r || { ok: false };
    }
    catch (e)
    {
        // A restart may take the rig away before its answer arrives: that is the order working, not a lost one.
        if (c && c.op === 'backup.restart') { GR.toast ('Restarting. The screen comes back in a few seconds.'); return { ok: true }; }
        GR.toast ('That did not reach the rig. Check the Wi-Fi.', true);
        return { ok: false, error: String (e) };
    }
};

// A moving slider or fader sends at most every 50 ms, and always its last value.
const pending = new Map();
let pendingTimer = 0;

// On a slow link the next lot waits for the last to be answered, so the rig is never sent a queue of places the fader has left.
let valuesOut = 0;

const sendValuesNow = () =>
{
    pendingTimer = 0;
    if (valuesOut > 0 || pending.size === 0) return;
    const all = [...pending.values()];
    pending.clear();
    valuesOut = all.length;
    all.forEach ((x) => GR.send (x, true).finally (() => { if (--valuesOut === 0 && pending.size > 0 && ! pendingTimer) sendValuesNow(); }));
};

GR.sendValue = (key, c) =>
{
    pending.set (key, c);
    if (! pendingTimer && valuesOut === 0) pendingTimer = setTimeout (sendValuesNow, 50);
};

/** True while an order has been made and not yet answered. */
GR.ordersWaiting = () => pending.size > 0 || valuesOut > 0 || (backend === real && real.waiting > 0);

/** An order that says nothing on the screen whatever comes back (a page asking again every second, as the Board check does). */
GR.sendQuiet = (c) => backend.cmd (c).catch (() => ({ ok: false }));

GR.report = () => backend.report();

// ---------------------------------------------------------------- foot switches

// A finger on a switch is a foot on the real one: down when it lands, up when it lifts,
// even if the screen was built again in between (so the lift is caught on the window).
const held = new Map();     // pointer id -> switch

GR.switchDown = (ev, sw) =>
{
    ev.preventDefault();
    if ([...held.values()].includes (sw)) return;
    held.set (ev.pointerId, sw);
    GR.send ({ op: 'pedal', sw, down: true }, true);
    document.querySelectorAll ('[data-sw="' + sw + '"]').forEach ((e) => e.classList.add ('down'));
};

const switchUp = (ev) =>
{
    if (! held.has (ev.pointerId)) return;
    const sw = held.get (ev.pointerId);
    held.delete (ev.pointerId);
    GR.send ({ op: 'pedal', sw, down: false }, true);
    document.querySelectorAll ('[data-sw="' + sw + '"]').forEach ((e) => e.classList.remove ('down'));
};

window.addEventListener ('pointerup', switchUp);
window.addEventListener ('pointercancel', switchUp);
GR.switchHeld = (sw) => [...held.values()].includes (sw);

// ---------------------------------------------------------------- messages, questions, sheets

let toastTimer = 0;

GR.toast = (text, bad, ms) =>
{
    const t = document.getElementById ('toast');
    if (! t) return;
    t.textContent = text;
    t.className = 'toast show' + (bad ? ' bad' : '');
    clearTimeout (toastTimer);
    toastTimer = setTimeout (() => { t.className = 'toast'; }, ms || (bad ? 6000 : 3500));
};

/** A question with two answers, in the page (a browser's own pop-up boxes do not work everywhere). */
GR.ask = (text, yes, then, opts) =>
{
    const o = opts || {};
    GR.openSheet ({
        small: true,
        title: o.title || 'Are you sure?',
        build: (close) => [
            h ('p', { class: 'ask-text', text }),
            o.extra ? o.extra() : null,
            h ('div', { class: 'row end' },
                h ('button', { class: 'btn', onclick: () => { close(); if (o.onNo) o.onNo(); } }, o.no || 'Cancel'),
                h ('button', { class: 'btn ' + (o.danger ? 'danger' : 'primary'), onclick: () => { close(); then(); } }, yes)),
        ],
    });
};

/** The looper's safety check said no (LooperLayout.h, dangers; Tom, 18 Dec 2026): a pop-up that stays until OK, never a
    passing message, because the change it refused has been taken back. */
GR.blocked = (text) =>
{
    const lines = Array.isArray (text) ? text : [String (text).replace (/^Not allowed:\s*/, '')];
    GR.openSheet ({ small: true, title: 'Not allowed', build: (close) => [
        h ('p', { class: 'ask-text', text: 'That would leave the looper with no way out:' }),
        lines.map ((t) => h ('p', { class: 'ask-text warn', text: t })),
        h ('p', { class: 'hint', text: 'Nothing was changed.' }),
        h ('div', { class: 'row end' }, h ('button', { class: 'btn primary', onclick: close }, 'OK')),
    ] });
};

/** Asks for a name in a small sheet, then calls then (name). */
GR.askName = (title, hint, first, yes, then) =>
{
    let name = first || '';
    GR.openSheet ({ small: true, title, build: (close) => [
        h ('p', { class: 'hint', text: hint }),
        h ('label', { class: 'field' }, 'Name', h ('input', { type: 'text', value: name, maxlength: 60, oninput: (ev) => { name = ev.target.value; } })),
        h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: close }, 'Cancel'),
            h ('button', { class: 'btn primary', onclick: () => { if (! name.trim()) return GR.toast ('Type a name first.', true); close(); then (name.trim()); } }, yes)),
    ] });
};

/** A sheet over the screen. build (close) returns its contents and is called again when the rig's state changes. */
GR.openSheet = (sheet) =>
{
    GR.sheetStack.push (sheet);
    GR.renderSheets();
};

GR.closeSheet = () => { GR.sheetStack.pop(); GR.renderSheets(); };

GR.renderSheets = () =>
{
    const host = document.getElementById ('sheets');
    if (! host) return;

    const keep = [...host.querySelectorAll ('.sheet-body')].map ((e) => e.scrollTop);
    host.replaceChildren();

    GR.sheetStack.forEach ((sheet, i) =>
    {
        const close = () => { GR.sheetStack.splice (i, 1); GR.renderSheets(); if (sheet.onClose) sheet.onClose(); };
        GR.adjScope ('sheet' + i);
        const body = h ('div', { class: 'sheet-body' }, sheet.build (close));

        host.append (h ('div', { class: 'sheet-back', onclick: (ev) => { if (ev.target === ev.currentTarget) close(); } },
            h ('div', { class: 'sheet' + (sheet.small ? ' small' : '') + (sheet.cls ? ' ' + sheet.cls : ''), role: 'dialog', 'aria-label': sheet.title },
                h ('div', { class: 'sheet-head' },
                    h ('h2', { text: sheet.title }),
                    h ('button', { class: 'btn ghost', onclick: close, 'aria-label': 'Close' }, 'Close')),
                body)));

        if (keep[i]) body.scrollTop = keep[i];
    });

    GR.adjScope ('main');
    if (GR.showAdjust) GR.showAdjust();
};

// ---------------------------------------------------------------- controls shared by the screens

/** An on/off switch. It shows its new place the moment it is pressed, and `setOn` lets a screen keep it in step with the rig's live
    news (Tom, 7 Dec 2026: the Rig screen's switches did the job and did not move, because nothing there draws the screen again). */
GR.toggle = (on, change, label) =>
{
    let now = !! on;
    const el = h ('button', { class: 'toggle' + (now ? ' on' : ''), role: 'switch', 'aria-checked': now ? 'true' : 'false', 'aria-label': label || 'On or off',
                              onclick: (ev) => { ev.stopPropagation(); el.setOn (! now); change (now); } }, h ('span'));
    el.setOn = (v) =>
    {
        if (!! v === now) return;
        now = !! v;
        el.classList.toggle ('on', now);
        el.setAttribute ('aria-checked', now ? 'true' : 'false');
    };
    return el;
};

/** A row of choices where one is picked. */
GR.chips = (items, picked, pick, cls) =>
    h ('div', { class: 'chips ' + (cls || '') }, items.map ((it) =>
        h ('button', { class: 'chip' + (it.id === picked ? ' on' : '') + (it.cls ? ' ' + it.cls : ''), onclick: () => pick (it.id) }, it.label)));

GR.select = (options, value, change, label) =>
    h ('select', { 'aria-label': label, onchange: (ev) => change (ev.target.value) },
        options.map ((o) => h ('option', { value: String (o.id), selected: String (o.id) === String (value) }, o.label)));

const paramText = (p, v) =>
{
    if (p.kind === 'choice' && p.choices)   return p.choices[Math.round (v)] || String (v);
    if (p.id === 'listencut' && v <= p.min + 0.5) return 'Off';     // a compressor's SC HPF, fully down
    if (p.kind === 'toggle')                return v >= 0.5 ? 'On' : 'Off';
    if (p.speaker)                          return GR.speakerDelayText (v);       // a speaker's delay: ms and metres
    if (p.whole)                            return String (Math.round (v));       // the screens' brightness: whole numbers only
    const span = p.max - p.min;
    const digits = span > 200 ? 0 : span > 20 ? 1 : 2;
    return (p.unit === 'dB' && v > 0 ? '+' : '') + Number (v).toFixed (digits) + (p.unit ? ' ' + p.unit : '');
};

/** One setting of an effect: a slider, a switch or a list, by what kind of setting it is. */
GR.param = (p, value, change) =>
{
    if (p.kind === 'toggle')
        return GR.adjustable (h ('div', { class: 'param' }, h ('label', { text: p.label }), GR.toggle (value >= 0.5, (on) => change (on ? 1 : 0, true), p.label)), p.label, {
            text: () => paramText (p, value),
            step: (dir) => { const v = dir > 0 ? 1 : 0; if ((value >= 0.5) !== (v === 1)) { value = v; change (v, true); } } });

    if (p.kind === 'choice' && p.choices)
        return GR.adjustable (h ('div', { class: 'param' }, h ('label', { text: p.label }),
            GR.select (p.choices.map ((c, i) => ({ id: i, label: c })), Math.round (value), (v) => change (Number (v), true), p.label)), p.label, {
            text: () => paramText (p, value),
            step: (dir) => { const v = GR.clamp (Math.round (value) + dir, 0, p.choices.length - 1); if (v !== Math.round (value)) { value = v; change (v, true); } } });

    // Frequencies and times that span a wide range move evenly by ratio, as on a real knob.
    const log = p.min > 0 && p.max / p.min >= 20;
    const toPos = (v) => log ? Math.log (v / p.min) / Math.log (p.max / p.min) * 1000 : (v - p.min) / (p.max - p.min) * 1000;
    const toVal = (x) => log ? p.min * Math.pow (p.max / p.min, x / 1000) : p.min + (p.max - p.min) * x / 1000;
    const tidy = (v) => { const span = p.max - p.min; const m = span > 200 ? 1 : span > 20 ? 10 : 100; return Math.round (v * m) / m; };

    const out = h ('output', { text: paramText (p, value) });
    const slider = h ('input', { type: 'range', min: 0, max: 1000, step: 1, value: String (Math.round (toPos (GR.clamp (value, p.min, p.max)))), 'aria-label': p.label,
        oninput: (ev) => { const v = tidy (toVal (Number (ev.target.value))); out.textContent = paramText (p, v); change (v, false); },
        onpointerdown: () => { GR.dragging++; },
        onchange: (ev) => { change (tidy (toVal (Number (ev.target.value))), true); } });

    const release = () => { if (GR.dragging > 0) GR.dragging--; };
    slider.addEventListener ('pointerup', release);
    slider.addEventListener ('pointercancel', release);

    const el = h ('div', { class: 'param' },
        h ('label', {}, p.label, out),
        slider,
        h ('button', { class: 'btn tiny ghost', title: 'Default', onclick: () => change (p.def, true) }, 'Reset'));

    // The Adjust knob (ENC 6): a click of the knob moves the slider 2% of its travel, or 0.4% when fine.
    let now = GR.clamp (value, p.min, p.max);
    slider.addEventListener ('input', () => { now = tidy (toVal (Number (slider.value))); });
    GR.adjustable (el, p.label, {
        text: () => paramText (p, now),
        step: (dir, fine) =>
        {
            let x = toPos (now), v = now;
            for (let i = 0; i < 40 && v === now; ++i) { x = GR.clamp (x + dir * (fine ? 4 : 20), 0, 1000); v = tidy (toVal (x)); if (x <= 0 || x >= 1000) break; }
            if (v === now) return;
            now = v;
            slider.value = String (Math.round (toPos (v)));
            out.textContent = paramText (p, v);
            change (v, false);
            GR.adjustDone (() => change (now, true));
        } });
    return el;
};

/** One effect block (a pedal in a chain, or a block of a mixer channel): its name, on/off, and its settings when opened. */
GR.block = (key, block, o) =>
{
    const type = (GR.state.types || {})[block.type] || { name: block.type, params: [] };
    const open = !! GR.ui.open[key];

    const head = h ('div', { class: 'block-head', onclick: () => { GR.ui.open[key] = ! open; GR.render(); } },
        h ('span', { class: 'caret', text: open ? '▾' : '▸' }),
        h ('div', { class: 'block-name' }, h ('b', { text: type.name }), type.group ? h ('small', { text: type.group }) : null),
        GR.toggle (block.on, (on) => { block.on = on; o.setOn (on); GR.render(); }, type.name));

    const body = open ? h ('div', { class: 'block-body' },
        type.params.map ((p) => GR.param (p, block.v[p.id] !== undefined ? block.v[p.id] : p.def, (v, done) =>
        {
            block.v[p.id] = v;
            o.setParam (p.id, v);
            if (done && ! GR.dragging) GR.render();
        })),
        block.t ? Object.keys (block.t).filter ((k) => block.t[k]).map ((k) => h ('p', { class: 'hint', text: k + ': ' + block.t[k] })) : null,
        type.params.length === 0 ? h ('p', { class: 'hint', text: 'No settings.' }) : null,
        o.tools ? h ('div', { class: 'row wrap block-tools' }, o.tools) : null) : null;

    return h ('div', { class: 'block' + (block.on ? '' : ' off') }, head, body);
};

/** The dB marks printed beside a fader's slot, as on a console (Tom, 3 Dec 2026). Same places as GR.faderPos. */
GR.faderMarks = [10, 5, 0, -5, -10, -20, -30, -40, -60];
GR.faderNumbers = [10, 0, -10, -20, -30, -60];   // the marks that carry a number: the rest would crowd
GR.faderScale = () => h ('div', { class: 'fader-scale' }, GR.faderMarks.map ((db) =>
{
    const mark = h ('i', { class: db === 0 ? 'zero' : '' }, GR.faderNumbers.includes (db) ? h ('b', { text: db > 0 ? '+' + db : db < 0 ? '\u2212' + (-db) : '0' }) : null);
    mark.style.bottom = (GR.faderPos (db) * 100) + '%';
    return mark;
}));

/** Fine adjust for every fader and slider (Tom, 7 Dec 2026: a short slider with 15 dB each way is touchy). While the finger stays
    near the line it started on, the control follows it one for one. Slide the finger away sideways (across the fader's travel) and
    the same movement moves the control less and less: half at 120 points away, a fifth at 300, a tenth from 600. So a fader can be
    grabbed, the hand taken half way across the screen, and the whole screen's height used for a small move. 'from' is the drag's
    own record, 'along' the finger's place in the direction of travel, 'across' its place the other way; the answer is how far the
    control has been asked to travel since the drag began. The element gets the class 'fine' while the movement is geared down. */
GR.fineNear = 60;
GR.fineGain = (away) => away <= GR.fineNear ? 1 : Math.max (0.1, GR.fineNear / away);
GR.fineStart = (from, along, across) => { from.fAt = along; from.fSide = across; from.fAcc = 0; return from; };
GR.fineMove = (from, along, across, el) =>
{
    const gain = GR.fineGain (Math.abs (across - from.fSide));
    from.fAcc += (along - from.fAt) * gain;
    from.fAt = along;
    if (el) el.classList.toggle ('fine', gain < 1);
    return from.fAcc;
};

/** A tall fader that is dragged, never jumped: a touch anywhere on it moves it from where it is. */
GR.fader = (db, change, o) =>
{
    const opts = o || {};
    let pos = GR.faderPos (db);
    const cap = h ('div', { class: 'fader-cap' });
    const fill = h ('div', { class: 'fader-fill' });
    const meter = h ('div', { class: 'meter' }, h ('i'));
    const value = h ('div', { class: 'fader-val', text: GR.db (db) });
    const track = h ('div', { class: 'fader-track' }, GR.faderScale(), h ('div', { class: 'fader-zero' }), fill, cap);
    const place = () => { cap.style.bottom = (pos * 100) + '%'; fill.style.height = (pos * 100) + '%'; };
    place();

    let from = null;

    track.addEventListener ('pointerdown', (ev) =>
    {
        track.setPointerCapture (ev.pointerId);
        from = GR.fineStart ({ y: ev.clientY, pos, moved: false }, -ev.clientY, ev.clientX);
        GR.dragging++;
        track.classList.add ('moving');
    });

    track.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        const hgt = track.clientHeight || 1;
        const dy = from.y - ev.clientY;
        if (! from.moved && Math.abs (dy) < 4) return;
        if (! from.moved) GR.fineStart (from, -ev.clientY, ev.clientX);
        from.moved = true;
        pos = GR.clamp (from.pos + GR.fineMove (from, -ev.clientY, ev.clientX, track) / hgt, 0, 1);
        place();
        const v = Math.round (GR.faderDb (pos) * 10) / 10;
        value.textContent = GR.db (v);
        change (v, false);
    });

    const end = () =>
    {
        if (! from) return;
        const moved = from.moved;
        from = null;
        GR.dragging = Math.max (0, GR.dragging - 1);
        track.classList.remove ('moving', 'fine');
        if (moved) change (Math.round (GR.faderDb (pos) * 10) / 10, true);
    };

    track.addEventListener ('pointerup', end);
    track.addEventListener ('pointercancel', end);

    const el = h ('div', { class: 'fader' + (opts.cls ? ' ' + opts.cls : '') }, h ('div', { class: 'fader-well' }, meter, track), value);
    el.meter = meter.firstChild;
    return el;
};

/** Any setting as an upright desk fader with its own marks (Tom, 8 Dec 2026: "we might as well make them faders"): the break music's
    level and fade times, the screens' brightness, an in-ear reverb. p is what GR.param takes (label, min, max, def, unit, whole);
    change (value, done) as there. Dragged, never jumped, with the fine adjust of every fader; two quick taps put it back to p.def;
    the Adjust knob turns the one last touched. A wide range that starts above zero (a time) moves evenly by ratio. o.cls colours it. */
GR.valueFader = (p, value, change, o) =>
{
    const opts = o || {};
    const log = p.min > 0 && p.max / p.min >= 20;
    const toPos = (v) => log ? Math.log (v / p.min) / Math.log (p.max / p.min) : (v - p.min) / (p.max - p.min);
    const toVal = (x) => log ? p.min * Math.pow (p.max / p.min, x) : p.min + (p.max - p.min) * x;
    const tidy = (v) => { if (p.whole) return Math.round (v); const span = p.max - p.min; const m = span > 200 ? 1 : span > 20 ? 10 : 100; return Math.round (v * m) / m; };
    const short = (v) => { const r = Math.abs (v) >= 10 || p.whole ? Math.round (v) : Math.round (v * 10) / 10; return (r < 0 ? '−' : '') + Math.abs (r); };

    let v = tidy (GR.clamp (value, p.min, p.max)), pos = toPos (v);
    const cap = h ('div', { class: 'fader-cap' });
    const fill = h ('div', { class: 'fader-fill' });
    const val = h ('div', { class: 'fader-val', text: paramText (p, v) });
    const scale = h ('div', { class: 'fader-scale' }, [0, 0.25, 0.5, 0.75, 1].map ((x) =>
    {
        const mark = h ('i', {}, h ('b', { text: short (toVal (x)) }));
        mark.style.bottom = (x * 100) + '%';
        return mark;
    }));
    const track = h ('div', { class: 'fader-track' }, scale, fill, cap);
    const place = () => { cap.style.bottom = (pos * 100) + '%'; fill.style.height = (pos * 100) + '%'; val.textContent = paramText (p, v); };
    place();

    let from = null, lastTap = 0;
    track.addEventListener ('pointerdown', (ev) => { track.setPointerCapture (ev.pointerId); from = GR.fineStart ({ y: ev.clientY, pos, moved: false }, -ev.clientY, ev.clientX); GR.dragging++; track.classList.add ('moving'); });
    track.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        if (! from.moved && Math.abs (from.y - ev.clientY) < 4) return;
        if (! from.moved) GR.fineStart (from, -ev.clientY, ev.clientX);
        from.moved = true;
        pos = GR.clamp (from.pos + GR.fineMove (from, -ev.clientY, ev.clientX, track) / (track.clientHeight || 1), 0, 1);
        v = tidy (toVal (pos));
        place();
        change (v, false);
    });
    const end = () =>
    {
        if (! from) return;
        const moved = from.moved;
        from = null;
        GR.dragging = Math.max (0, GR.dragging - 1);
        track.classList.remove ('moving', 'fine');
        if (moved) { change (v, true); return; }
        const t = Date.now();
        if (t - lastTap < 380 && p.def !== undefined) { v = tidy (GR.clamp (p.def, p.min, p.max)); pos = toPos (v); place(); change (v, true); }
        lastTap = t;
    };
    track.addEventListener ('pointerup', end);
    track.addEventListener ('pointercancel', end);

    const el = h ('div', { class: 'send v-value' + (opts.cls ? ' ' + opts.cls : '') }, h ('div', { class: 'send-name', text: p.label }), h ('div', { class: 'fader' }, h ('div', { class: 'fader-well' }, track), val));
    return GR.adjustable (el, p.label, { text: () => paramText (p, v),
        step: (dir, fine) =>
        {
            let x = pos, w = v;
            for (let i = 0; i < 40 && w === v; ++i) { x = GR.clamp (x + dir * (fine ? 0.004 : 0.02), 0, 1); w = tidy (toVal (x)); if (x <= 0 || x >= 1) break; }
            if (w === v) return;
            v = w; pos = toPos (v); place(); change (v, false); GR.adjustDone (() => change (v, true));
        } });
};

/** A level as a slider lying down, for sheets. */
GR.level = (label, db, change) =>
{
    const out = h ('output', { text: GR.db (db) });
    const slider = h ('input', { type: 'range', min: 0, max: 1000, value: String (Math.round (GR.faderPos (db) * 1000)), 'aria-label': label,
        oninput: (ev) => { const v = Math.round (GR.faderDb (Number (ev.target.value) / 1000) * 10) / 10; out.textContent = GR.db (v); change (v); },
        onpointerdown: () => { GR.dragging++; } });
    const release = () => { if (GR.dragging > 0) GR.dragging--; };
    slider.addEventListener ('pointerup', release);
    slider.addEventListener ('pointercancel', release);
    let now = db;
    slider.addEventListener ('input', () => { now = Math.round (GR.faderDb (Number (slider.value) / 1000) * 10) / 10; });
    return GR.adjustable (h ('div', { class: 'param' }, h ('label', {}, label, out), slider), label, {
        text: () => GR.db (now),
        step: (dir, fine) =>
        {
            now = GR.stepDb (now, dir * (fine ? 0.1 : 1));
            slider.value = String (Math.round (GR.faderPos (now) * 1000));
            out.textContent = GR.db (now);
            change (now);
        } });
};

/** Calls fn when el is tapped or clicked twice in the same place, quickly and without a drag between (Tom, 6 Dec 2026:
    twice on a fader puts it back). Its own count of the taps, because phones do not all send a double click. */
GR.onDoubleTap = (el, fn) =>
{
    let last = null, armed = false, down = null;
    el.addEventListener ('pointerdown', (ev) =>
    {
        const now = { t: Date.now(), x: ev.clientX, y: ev.clientY };
        armed = !! last && now.t - last.t < 400 && Math.abs (now.x - last.x) < 24 && Math.abs (now.y - last.y) < 24;
        down = now;
    });
    el.addEventListener ('pointerup', (ev) =>
    {
        const still = !! down && Math.abs (ev.clientX - down.x) < 5 && Math.abs (ev.clientY - down.y) < 5;
        last = still && ! armed ? down : null;
        if (still && armed) setTimeout (fn, 0);      // after the control's own end of the touch
        armed = false; down = null;
    });
    el.addEventListener ('pointercancel', () => { last = null; armed = false; down = null; });
    return el;
};

/** A fader lying on its side, for something that moves left and right (a pan). -1 to 1, a soft stop in the middle.
    Dragged, never jumped, like the upright ones. change (v, done). Returns { el, set (v) }. */
GR.sideFader = (value, change, o) =>
{
    const opts = o || {};
    let now = GR.clamp (value, -1, 1), from = null;
    const cap = h ('div', { class: 'side-cap' });
    const track = h ('div', { class: 'side-track', role: 'slider', 'aria-label': opts.label || 'Pan', 'aria-valuemin': '-1', 'aria-valuemax': '1' },
        h ('i', { class: 'side-mark l', text: 'L' }), h ('i', { class: 'side-mark c', text: 'C' }), h ('i', { class: 'side-mark r', text: 'R' }), cap);
    const place = () => { cap.style.left = ((now + 1) * 50) + '%'; track.setAttribute ('aria-valuenow', String (now)); };
    place();

    track.addEventListener ('pointerdown', (ev) => { track.setPointerCapture (ev.pointerId); from = GR.fineStart ({ x: ev.clientX, v: now, moved: false }, ev.clientX, ev.clientY); GR.dragging++; track.classList.add ('moving'); });
    track.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        const dx = ev.clientX - from.x;
        if (! from.moved && Math.abs (dx) < 4) return;
        if (! from.moved) GR.fineStart (from, ev.clientX, ev.clientY);
        from.moved = true;
        const v = GR.clamp (from.v + GR.fineMove (from, ev.clientX, ev.clientY, track) / (track.clientWidth || 1) * 2, -1, 1);
        now = Math.abs (v) < 0.04 ? 0 : Math.round (v * 100) / 100;
        place();
        change (now, false);
    });
    const end = () =>
    {
        if (! from) return;
        const moved = from.moved;
        from = null;
        GR.dragging = Math.max (0, GR.dragging - 1);
        track.classList.remove ('moving', 'fine');
        if (moved) change (now, true);
    };
    track.addEventListener ('pointerup', end);
    track.addEventListener ('pointercancel', end);

    return { el: h ('div', { class: 'side-fader' }, track), set: (v) => { now = GR.clamp (v, -1, 1); place(); } };
};

/** A pan in words: C, L 35, R 100. */
GR.panText = (v) => Math.abs (v) < 0.005 ? 'C' : (v < 0 ? 'L ' : 'R ') + Math.round (Math.abs (v) * 100);

/** One big master knob, like the volume knob of a hi-fi amplifier (Tom, 6 Dec 2026): a level on the fader's own scale.
    Dragged up and down or turned by the Adjust knob. change (db, done). Returns { el, set (db), get() }. */
GR.masterKnob = (db, change, o) =>
{
    const opts = o || {}, sweep = 150;
    let now = db, from = null;
    const turn = h ('div', { class: 'mk-turn' }, h ('i'));
    const value = h ('div', { class: 'mk-val' });
    const marks = GR.faderMarks.filter ((m) => m !== -60).concat ([GR.state ? GR.state.mixer.offDb : -90]).map ((m) =>
    {
        const a = -sweep + 2 * sweep * GR.faderPos (m);
        const el = h ('i', { class: 'mk-mark' + (m === 0 ? ' zero' : '') }, h ('b', { text: m > 0 ? '+' + m : m <= -89 ? '\u221e' : m < 0 ? '\u2212' + (-m) : '0' }));
        el.style.transform = 'rotate(' + a + 'deg)';
        el.firstChild.style.transform = 'translateX(-50%) rotate(' + (-a) + 'deg)';
        return el;
    });
    const dial = h ('div', { class: 'mk-dial', role: 'slider', 'aria-label': opts.label || 'Level' }, marks, h ('div', { class: 'mk-ring' }), turn);
    const place = () => { turn.style.transform = 'rotate(' + (-sweep + 2 * sweep * GR.faderPos (now)) + 'deg)'; value.textContent = GR.db (now) === 'off' ? 'off' : GR.db (now) + ' dB'; };
    place();

    dial.addEventListener ('pointerdown', (ev) => { dial.setPointerCapture (ev.pointerId); from = { y: ev.clientY, pos: GR.faderPos (now), moved: false }; GR.dragging++; dial.classList.add ('moving'); });
    dial.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        const dy = from.y - ev.clientY;
        if (! from.moved && Math.abs (dy) < 4) return;
        from.moved = true;
        now = Math.round (GR.faderDb (GR.clamp (from.pos + dy / 320, 0, 1)) * 10) / 10;
        place();
        change (now, false);
    });
    const end = () =>
    {
        if (! from) return;
        const moved = from.moved;
        from = null;
        GR.dragging = Math.max (0, GR.dragging - 1);
        dial.classList.remove ('moving');
        if (moved) change (now, true);
    };
    dial.addEventListener ('pointerup', end);
    dial.addEventListener ('pointercancel', end);

    return { el: h ('div', { class: 'mk' }, dial, value), set: (v) => { now = v; place(); }, get: () => now };
};

/** A level moved by d decibels the way a fader's nudge moves it: up from off starts at -60, below -60 is off, +10 at most. */
GR.stepDb = (db, d) =>
{
    const off = GR.state ? GR.state.mixer.offDb : -90;
    const from = db <= off + 0.5 ? (d > 0 ? -60 - d : off) : db;
    const to = Math.round ((from + d) * 10) / 10;
    return to < -60 ? off : Math.min (10, to);
};

// ---------------------------------------------------------------- the Adjust knob (ENC 6)

// Tap a control and it is "picked" (outlined); the board's Adjust knob then moves it, as on the CQ12T (design doc, Control).
// Until the board's controller reads its knobs, the keyboard and a mouse wheel stand in:
//   up or right arrow, F14 = one click clockwise     down or left arrow, F13 = one click anticlockwise
//   Shift with an arrow = a fine click               F15 = the knob's push (fine and coarse steps); tapping the top bar's Adj box does the same
// F13 to F15 are keys no ordinary keyboard has, which is what the controller will send for the knob (docs/remote.md, "The board's screen").
// A control says what it can do with GR.adjustable; the picked one is remembered by a name that stays the same when the screen is
// built again, so the knob keeps working on it after any change.
GR.adj = { key: null, fine: false, items: new Map(), scope: 'main', seen: new Map(), doneTimer: 0 };

/** Starts naming controls afresh for one part of the page (the screen, or a sheet over it). */
GR.adjScope = (scope) => { GR.adj.scope = scope; GR.adj.seen = new Map(); };

/** Lets the Adjust knob work el. o = { text () -> the value in words, step (dir, fine), onPick, key }. Returns el. */
GR.adjustable = (el, name, o) =>
{
    let key = o.key;

    if (! key)
    {
        const base = GR.adj.scope + ':' + GR.ui.tab + ':' + name;
        const n = (GR.adj.seen.get (base) || 0) + 1;
        GR.adj.seen.set (base, n);
        key = base + '#' + n;
    }

    GR.adj.items.set (key, { el, name, o });
    el.dataset.adj = key;
    el.classList.add ('adjustable');
    if (key === GR.adj.key) el.classList.add ('adj-on');
    el.addEventListener ('pointerdown', () => GR.pickAdjust (key), true);
    return el;
};

GR.pickAdjust = (key) =>
{
    const it = GR.adj.items.get (key);
    GR.adj.key = key;
    document.querySelectorAll ('.adj-on').forEach ((e) => { if (e.dataset.adj !== key) e.classList.remove ('adj-on'); });
    if (it) { it.el.classList.add ('adj-on'); if (it.o.onPick) it.o.onPick(); }
    GR.showAdjust();
};

const pickedAdjust = () =>
{
    const it = GR.adj.items.get (GR.adj.key);
    return it && it.el.isConnected ? it : null;
};

/** Turns the knob: clicks > 0 clockwise. */
GR.adjustBy = (clicks) =>
{
    const it = pickedAdjust();
    if (! it) { GR.toast ('Tap a control first, then turn Adjust.'); return; }
    const dir = clicks > 0 ? 1 : -1;
    for (let i = 0; i < Math.min (20, Math.abs (clicks)); ++i) it.o.step (dir, GR.adj.fine);
    GR.showAdjust();
};

/** For a control that sends while it moves: the last click is sent as the finished value once the knob rests. */
GR.adjustDone = (fn) => { clearTimeout (GR.adj.doneTimer); GR.adj.doneTimer = setTimeout (fn, 400); };

GR.showAdjust = () =>
{
    if (! adjRead) return;
    const it = pickedAdjust();
    adjRead.hidden = ! it;
    if (! it) return;
    adjRead.replaceChildren (h ('b', { text: 'Adj' }), h ('span', { class: 'adj-name', text: it.name }), h ('span', { class: 'adj-val', text: it.o.text ? it.o.text() : '' }),
                             ...(GR.adj.fine ? [h ('i', { text: 'Fine' })] : []));
};

window.addEventListener ('keydown', (ev) =>
{
    const t = ev.target;
    if (t && (t.tagName === 'TEXTAREA' || t.tagName === 'SELECT' || (t.tagName === 'INPUT' && t.type !== 'range' && t.type !== 'checkbox'))) return;
    if (document.getElementById ('lockscreen')) return;

    if (ev.key === 'F15') { ev.preventDefault(); GR.adj.fine = ! GR.adj.fine; GR.showAdjust(); return; }
    const up = ev.key === 'ArrowUp' || ev.key === 'ArrowRight' || ev.key === 'F14';
    const down = ev.key === 'ArrowDown' || ev.key === 'ArrowLeft' || ev.key === 'F13';
    if ((! up && ! down) || ! pickedAdjust()) return;
    ev.preventDefault();
    const was = GR.adj.fine;
    if (ev.shiftKey) GR.adj.fine = true;
    GR.adjustBy (up ? 1 : -1);
    GR.adj.fine = was;
});

// The board's own Adjust knob (ENC 6, read by the board's controller: the plywood test board first). The rig counts its clicks
// and pushes ("adj" in the live data) and only the board's screen (the page opened with ?board) follows them, so a phone or a
// second tablet keeps its picked control to itself. On the test board the tablet stands in: open it with ?board on the end.
GR.followBoardKnob = (adj) =>
{
    if (! adj || ! GR.board) return;
    const was = GR.adj.board;
    GR.adj.board = { t: adj.t, p: adj.p, s: adj.s, kn: adj.kn };
    if (! was || was.s !== adj.s) return;       // the first look, or the app was started again: nothing to do yet
    if (adj.kn !== was.kn && adj.kt) GR.toast (adj.kt);     // another knob did something: say what, so a turn, push or hold is seen to land
    if ((adj.p - was.p) % 2 !== 0) { GR.adj.fine = ! GR.adj.fine; GR.showAdjust(); }
    if (adj.t !== was.t) GR.adjustBy (adj.t - was.t);
};

// A mouse wheel over the picked control turns it (anywhere else the page scrolls as usual).
window.addEventListener ('wheel', (ev) =>
{
    const it = pickedAdjust();
    if (! it || ! it.el.contains (ev.target) || ev.target.closest ('svg')) return;
    ev.preventDefault();
    GR.adjustBy (ev.deltaY < 0 ? 1 : -1);
}, { passive: false });

// ---------------------------------------------------------------- the real foot switches, on the screen

// The rig says which switches a foot is on (live "feet"): those light up like a finger on them, and a switch stepped on
// flashes wherever the page shows it (the Looper's pads, the switch tiles in Build and Effects), so on the board you can
// see which tile is which switch by stepping on it.
let feetSeen = null;

function followFeet (f)
{
    if (! f) return;
    const down = new Set (f.d || []);

    document.querySelectorAll ('[data-sw]').forEach ((e) =>
    {
        const sw = Number (e.dataset.sw);
        e.classList.toggle ('foot', down.has (sw));
    });

    let stepped = -1;

    if (feetSeen && f.p)
        f.p.forEach ((n, sw) =>
        {
            if (n > (feetSeen[sw] || 0))
            {
                if (sw !== 17) stepped = sw;        // PAGE has no page of its own to open
                GR.lastFoot = { sw, at: performance.now() };
                document.querySelectorAll ('[data-foot="' + sw + '"]').forEach ((e) =>
                {
                    e.classList.remove ('stepped');
                    void e.offsetWidth;     // start the flash again if it was already running
                    e.classList.add ('stepped');
                });
            }
        });

    feetSeen = (f.p || []).slice();

    // On a Switches page a foot picks: stepping on a switch opens that switch's page (Tom, 1 Dec 2026).
    if (stepped >= 0 && f.pick && GR.pickingSwitches())
        GR.openSwitch (stepped);
}

// ---------------------------------------------------------------- the Switches pages: feet pick, nothing plays

// While the Switches screen is open (switches.js), the rig sends a foot's press nowhere but here, so editing a song
// never starts a loop or switches an effect (Tom, 1 Dec 2026). The page asks every second; if it stops (closed, frozen,
// off the Wi-Fi) the rig lets the feet play again by itself within three seconds. Feet: Play hands them back by hand.
const onSwitchesPage = () => GR.ui.tab === 'switches';

GR.pickingSwitches = () => ! GR.ui.feetPlay && onSwitchesPage();

/** A new page opens at its top: call before GR.render() whenever a press changes which page is shown (GR.render keeps the
    scroll place for live redraws of the same page, so without this a page opens as far down as the last one was). */
GR.toTop = () => { const m = document.getElementById ('main'); if (m) m.scrollTop = 0; };

GR.openSwitch = (sw) =>
{
    GR.ui.swPage = { sw };
    const m = document.getElementById ('main');
    if (m) m.scrollTop = 0;
    GR.render();
};

/** The chip on the Switches pages: Feet: Pick (a foot opens that switch, nothing plays) or Feet: Play (as on stage). */
GR.feetChip = () => h ('button', {
        class: 'btn tiny feet-chip' + (GR.ui.feetPlay ? '' : ' on'),
        onclick: () => { GR.ui.feetPlay = ! GR.ui.feetPlay; GR.render(); } },
    GR.ui.feetPlay ? 'Feet: Play' : 'Feet: Pick');

let pickAsked = false, pickAskedAt = 0, pickTab = '';

// Feet: Play lasts until you leave these Switches pages (another screen, or a page that is not a Switches page).
function settleFeetPlay()
{
    if (! onSwitchesPage() || GR.ui.tab !== pickTab) GR.ui.feetPlay = false;
    pickTab = GR.ui.tab;
}

function askPicking()
{
    settleFeetPlay();
    const want = GR.pickingSwitches();
    if (want === pickAsked && (! want || performance.now() - pickAskedAt < 900)) return;
    pickAsked = want;
    pickAskedAt = performance.now();
    backend.cmd ({ op: 'feet.pick', on: want }).catch (() => {});     // quiet: a locked rig or a lost connection just lapses
}

// ---------------------------------------------------------------- the frame and the loop

// Each screen has its own colour (Tom finds his way by colour more than by words, 1 Dec 2026): a soft tint on its
// button and a line along the top of the screen. Songs is the Songs list's orange; the rest are fixed, never shuffled.
const tabs = [
    { id: 'looper',  label: 'Looper',  colour: '#34d27b' },
    { id: 'songs',   label: 'Songs',   colour: '#f2a93b' },
    { id: 'book',    label: 'Book',    colour: '#f47c5a' },      // the songbook: words and chords (Tom, 19 Dec 2026; remote/book.js). Not on the board's own screen.
    { id: 'switches', label: 'Switches', colour: '#d4e157' },      // every switch's job in one place (Tom, 12 Dec 2026)
    { id: 'build',   label: 'Build',   colour: '#e879b9' },
    { id: 'effects', label: 'Effects', colour: '#c08cff' },
    { id: 'mixer',   label: 'Mixer',   colour: '#58a6ff' },
    { id: 'record',  label: 'Record',  colour: '#ff5a52' },
    { id: 'tools',   label: 'Tools',   colour: '#2bb5c8' },
    { id: 'rig',     label: 'Rig',     colour: '#95a1af' },
];
GR.placeColour = (tab) => (tabs.find ((t) => t.id === tab) || tabs[0]).colour;

// Gig mode (18 Dec 2026, Tom's yes; docs/gig-mode.md): the orders that change a saved set-up, refused while it is on. The same
// list as GigMode::changesSetUp in src/GigMode.cpp: keep the two in step (the demo uses this one). The Build and Switches
// screens are closed while it is on; everything played and mixed with works as normal.
const gigNever = ['mix.direct', 'layout.save', 'layout.saveAs', 'layout.forget', 'layout.try', 'feet.pick', 'fx.switches', 'fx.keepSwitches', 'fx.forgetSwitches', 'fx.bassSetup',
    'song.new', 'song.keep', 'song.program', 'song.looper', 'fx.save', 'fx.update', 'fx.add', 'fx.remove', 'fx.move', 'fx.swap', 'fx.stack', 'fx.text', 'fx.enabled',
    'mix.save', 'mix.forget', 'mix.name', 'mix.keepFx', 'mix.bank', 'mix.order', 'mix.on', 'recs.delete', 'recs.clear',
    'backup.restore', 'wifi.password', 'spare.mark', 'recover.keep', 'clock.shift', 'clock.reset', 'bright.set', 'pages.set', 'pages.mode', 'pages.forget',
    'exp.learn', 'exp.done', 'exp.swap', 'exp.forget', 'book.remove', 'book.upload', 'book.own', 'stomp.save', 'stomp.song',
    'master.open', 'master.rec', 'master.discard', 'check.rec', 'check.discard', 'tune.play', 'tune.keep', 'tune.back', 'tune.use', 'recs.client'];
GR.gigRefuses = (op, c) => op.startsWith ('audio.') || gigNever.includes (op)
    || (op === 'mix.ch' && ['socket', 'link', 'iem'].includes (c && c.key)) || (op === 'mix.out' && ['socket', 'mono'].includes (c && c.key))
    || (op === 'rec.set' && ['order', 'studio'].includes (c && c.key));
GR.gigOn = () => !! (GR.state && GR.state.rig && GR.state.rig.gig);
const gigClosed = ['build', 'switches'];

let liveHead = null, adjRead = null;

function frame()
{
    const app = document.getElementById ('app');
    adjRead = h ('button', { class: 'adj-read', hidden: true, title: 'Fine', onclick: () => { GR.adj.fine = ! GR.adj.fine; GR.showAdjust(); } });
    const beat = h ('div', { class: 'beat', 'aria-hidden': 'true' });
    const tempo = h ('span', { class: 'tempo' });
    const song = h ('button', { class: 'song-name', onclick: () => GR.go ('songs') });
    const dot = h ('span', { class: 'dot' });
    // The clock (the rig's own time, live "clk") and the health warning's chip (live "warn"), 4 Dec 2026: docs/health-warning.md.
    const clock = h ('span', { class: 'clock', title: 'The rig\'s clock. Set it on the Rig screen.' });
    // Mute inputs (live "inMute", 5 Dec 2026): a red chip on every screen while the inputs are muted for a break. A tap brings them back.
    const inMute = h ('button', { class: 'tag warn-chip bad in-mute', hidden: true, title: 'Every input is muted for a break. Tap to bring them back.',
                                  onclick: () => GR.send ({ op: 'mix.muteIn', on: false }).then (() => GR.render()) }, 'INPUTS MUTED');
    // The feedback guard (live "howl", 8 Dec 2026): the mixer silenced itself because its main mix howled. Red on every screen; a tap is Reset.
    const howl = h ('button', { class: 'tag warn-chip bad in-mute', hidden: true, title: 'The mixer silenced itself: its main mix was far too loud, which is a loop, not music. Find the loop, then tap to reset.',
                                onclick: () => GR.send ({ op: 'mix.guardReset' }).then (() => GR.render()) }, 'MIXER SILENCED \u00b7 RESET');
    // The screens' brightness (live "dim", 5 Dec 2026: docs/brightness.md): one tap goes between Day and Night.
    const dim = h ('button', { class: 'tag dim-chip', hidden: true, title: 'Brightness. More on the Rig screen.',
        onclick: () => GR.send ({ op: 'bright.mode', mode: ((GR.live || {}).dim || {}).mode === 'day' ? 'night' : 'day' }, true) });
    // The FOH mute (live "fohMute", 10 Dec 2026): a red chip on every screen while everything to the audience is muted. A tap brings it back.
    const fohMute = h ('button', { class: 'tag warn-chip bad in-mute', hidden: true, title: 'The main mix and the fills are muted, break music too. Tap to bring them back.',
                                   onclick: () => GR.send ({ op: 'mix.foh', key: 'mute', value: false }).then (() => GR.render()) }, 'FOH MUTED');
    // Hear (live "hear", 28 Dec 2026): an amber chip on every screen while the main speakers play the recording mix in place of
    // the main mix. It is a switch for a listen at home, and nothing but the Record screen's own page said it was on. A tap puts the main mix back.
    // Studio (live "studio", 28 Dec 2026): amber on every screen while OUT 1 and 2 play the recording mix in place of what the venue
    // puts there (the Remix window and the master player switch it on). A tap puts the venue's outputs back.
    const studio = h ('button', { class: 'tag warn-chip hear-rec', hidden: true, title: 'OUT 1 and 2 are playing the recording mix at the Speakers level (Studio). Tap to put the venue\'s outputs back.',
                                  onclick: () => GR.send ({ op: 'rec.set', key: 'studio', value: false }).then (() => GR.render()) }, 'STUDIO \u00b7 OUT 1+2');
    const hearRec = h ('button', { class: 'tag warn-chip hear-rec', hidden: true, title: 'The main speakers are playing the recording mix, not the main mix (Hear, on the Record screen). Tap to put the main mix back.',
                                   onclick: () => GR.send ({ op: 'rec.set', key: 'hear', value: false }).then (() => GR.render()) }, 'REC MIX ON MAIN');
    // Gig mode (18 Dec 2026): a quiet chip on every screen while set-ups cannot be changed. A tap opens the Rig screen, where it is switched.
    const gig = h ('button', { class: 'tag gig-chip', hidden: true, title: 'Gig mode: set-ups cannot be changed. Switch it on the Rig screen.', onclick: () => GR.go ('rig', true) }, 'GIG');
    // The battery (live "bat", 25 Dec 2026: docs/brightness.md, "The battery"): shown only while the controller says there is
    // one. Amber when low, red when very low; a tap says the volts.
    const bat = h ('button', { class: 'tag bat-chip', hidden: true, title: 'Battery. More in the report.',
        onclick: () => { const b = (GR.live || {}).bat; if (b) GR.toast ('Battery about ' + b.pc + '% (' + b.v + ' V).', b.lv === 2, 5000); } });
    const warn = h ('button', { class: 'tag warn-chip', hidden: true, onclick: () => { if (liveHead.warnText) GR.toast (liveHead.warnText, liveHead.warnLevel === 2, 8000); GR.go ('rig', true); } });

    app.replaceChildren (
        h ('header', { class: 'top' },
            h ('div', { class: 'top-left' }, dot, song),
            h ('div', { class: 'top-right' }, howl, inMute, fohMute, hearRec, studio, warn, gig, adjRead, tempo, beat, bat, dim, clock, GR.demo ? h ('button', { class: 'tag demo' + (GR.offline ? ' offline' : ''), onclick: () => GR.go ('rig') }, 'DEMO') : null)),
        h ('div', { id: 'banner', class: 'banner', hidden: true }),
        h ('main', { id: 'main' }),
        h ('nav', { class: 'tabs', 'aria-label': 'Screens' }, tabs.filter ((t) => ! (GR.board && t.id === 'book')).map ((t) =>
            h ('button', { class: 'tab', 'data-tab': t.id, style: { '--place': t.colour }, onclick: () => GR.go (t.id, true) },
                h ('span', { class: 'tab-ico ico-' + t.id }), h ('span', { text: t.label })))),
        h ('div', { id: 'sheets' }),
        h ('div', { id: 'toast', class: 'toast', role: 'status' }));

    liveHead = { beat, tempo, song, dot, beats: 0, clock, warn, inMute, fohMute, hearRec, studio, howl, gig, warnText: '', warnLevel: 0, dim, dimWord: '', bat, batLevel: 0 };
}

// A screen's own pages (a switch, a strip, an effect, a recording) live in these. A tap on a screen's tile or button opens
// that screen's home page, never the page last left open there (Tom, 1 Dec 2026: you finish a job on a page and leave;
// coming back you most likely want something else). Choices like the mixer's bank or a strip's block are kept.
const subPages = ['swPage', 'buildPage', 'fxView', 'fxPage', 'fxMoving', 'mixPage', 'mixMoving', 'recPage', 'rigPage', 'toolsPage'];

// The start-up check opens by itself on the board's own screen, once each time the app starts (Tom, 3 Dec 2026: the small
// footswitch screens guide the looping, so the big screen may show the check at power-on). Live "start" is a new number at
// each start; the page keeps the last one it opened for, so a reload or a second look does not open it again.
//
// Not after a crash (3 Dec 2026, docs/crash-recovery.md): when the app came back in the middle of a set (live
// "recover.back") the check stays closed, so nothing covers the looper, and every screen says once what came back.
let startSeen = null, comeBackSaid = null;
function startCheckAtPowerOn (l)
{
    if (! l || ! l.start) return;
    const back = !! (l.recover && l.recover.back);

    if (back && l.recover.done)
    {
        if (comeBackSaid === null) comeBackSaid = GR.recall ('comeBackSaid', 0);
        if (comeBackSaid !== l.start)
        {
            comeBackSaid = l.start;
            GR.remember ('comeBackSaid', l.start);
            GR.toast (l.recover.text, false, 12000);
        }
    }

    if (! GR.board) return;
    if (startSeen === null) startSeen = GR.recall ('startSeen', 0);
    if (startSeen === l.start) return;
    startSeen = l.start;
    GR.remember ('startSeen', l.start);
    if (back) return;       // back after a crash: the looper stays in view
    subPages.forEach ((k) => { GR.ui[k] = null; });
    GR.ui.rigPage = { kind: 'start' };
    GR.ui.tab = 'rig';
    GR.toTop();
    if (GR.state) GR.render (true);
}
GR.startCheckAtPowerOn = startCheckAtPowerOn;

// ---- the one 48 V question (Tom, 12 Dec 2026: "a popup that says 48v will be active on input 1. Continue") ----
// Live "ask48" is there while an act (or the rig's memory at a start) wants 48 V on where the interface has it off. The rig
// never switches it on by itself: every screen asks once per number n, and Continue (or Not now) answers for all of them.
// Since 13 Dec 2026 (Tom) the question is short, and the rig mutes the channels on those inputs by itself while 48 V switches.
let ask48Seen = 0;
function askPhantom (l)
{
    const a = l && l.ask48;
    if (! a || ! a.n || a.n === ask48Seen) return;
    if (! GR.state) return;      // not before the page has the rig (Tom, 25 Dec 2026: it showed over a page still opening)
    ask48Seen = a.n;
    GR.ask (a.text, 'Continue',
        () => GR.send ({ op: 'mix.phantomGo', value: true }, true),
        { title: '48 V', danger: true, no: 'Not now', onNo: () => GR.send ({ op: 'mix.phantomGo', value: false }, true) });
}

// ---- hold an effect switch: its page opens on the board's screen (Tom, 6 Dec 2026) ----
// Live "fxo" is { n, c, i }: n goes up by one each time a switch that works an effect has been held for two
// seconds, c is the chain and i the place of the effect (-1: the chain's pedalboard). Only the board's own
// screen follows it, so a phone in a pocket or the tablet in someone's hands never changes page by itself.
// The count seen when the page opens is only remembered: an old hold opens nothing, and neither does the app starting again.
let fxOpenSeen = null;
function openEffectOnHold (l)
{
    const o = l && l.fxo;
    if (! o) return;
    if (fxOpenSeen === null) { fxOpenSeen = o.n; return; }
    const fresh = o.n > fxOpenSeen;      // a count that went down is the app starting again, not a hold
    fxOpenSeen = o.n;
    if (! fresh) return;
    if (! GR.board || ! GR.state) return;
    subPages.forEach ((k) => { GR.ui[k] = null; });
    GR.ui.fxChain = o.c;
    GR.ui.fxPage = o.i >= 0 ? { c: o.c, i: o.i } : null;
    GR.ui.tab = 'effects';
    GR.toTop();
    GR.render (true);
}
GR.openEffectOnHold = openEffectOnHold;

GR.go = (tab, home) =>
{
    if (tab !== 'record') document.documentElement.classList.remove ('work-full');      // the Remix and Remaster windows end with the Record screen
    if (GR.gigOn() && gigClosed.includes (tab)) { GR.toast ('Gig mode is on: Build and Switches are closed. Turn it off on the Rig screen.', true); return; }
    if (home) subPages.forEach ((k) => { GR.ui[k] = null; });
    GR.ui.tab = tab;
    GR.remember ('tab', tab);
    const main = document.getElementById ('main');
    if (main) main.scrollTop = 0;
    GR.render();
};

/** Builds the screen now showing again. Put off while a finger is on a slider, the keyboard is in a box, or the page is
    being scrolled by a finger or is still gliding after one (Tom, 19 Dec 2026: on his phone the EQ page jumped and stuck,
    because the rig's news built the screen again under his finger and stopped each glide dead). */
let renderOwed = false;
/** True for a scroll the page made itself, not a finger (the songbook's auto scroll sets this). */
GR.ownScroll = () => false;
let fingerOnPage = false, scrolledAt = -1e9, owedSoon = 0;
const scrolling = () => fingerOnPage || performance.now() - scrolledAt < 200;
const renderOwedSoon = () =>
{
    clearTimeout (owedSoon);
    owedSoon = setTimeout (() => { if (renderOwed && GR.dragging === 0 && ! scrolling()) GR.render(); else if (renderOwed && ! fingerOnPage) renderOwedSoon(); }, 250);
};
GR.watchScrolling = (main) =>
{
    main.addEventListener ('touchstart', () => { fingerOnPage = true; }, { passive: true });
    const lift = (ev) => { if (ev.touches.length === 0) { fingerOnPage = false; renderOwedSoon(); } };
    main.addEventListener ('touchend', lift, { passive: true });
    main.addEventListener ('touchcancel', lift, { passive: true });
    // (capture: a scroll inside the page, such as the full screen EQ's own column, does not bubble up to it)
    // A scroll the page made itself (the songbook's auto scroll, GR.ownScroll) is no finger: counting it held every new drawing,
    // a tapped tab too, until the scroll reached the end (Tom, 21 Dec 2026).
    // The page or the screen changing size (turned on its side, a warning come or gone) may make a strip-fit screen scroll or fit.
    if (window.ResizeObserver)
    {
        let looking = false;
        // --main-h: the page's own height, so a chain's list of blocks (.rail) can keep to it and scroll by itself (Tom, 1 Jan 2027).
        const look = () => { main.style.setProperty ('--main-h', main.clientHeight + 'px');
            if (looking) return; looking = true; requestAnimationFrame (() => { looking = false; GR.fitStrip(); }); };
        const ro = new ResizeObserver (look);
        ro.observe (main);
        new MutationObserver (() => { const root = main.querySelector (':scope > .screen'); if (root) ro.observe (root); }).observe (main, { childList: true });
    }
    main.addEventListener ('scroll', (ev) => { if (GR.ownScroll (ev.target)) return; scrolledAt = performance.now(); renderOwedSoon(); }, { passive: true, capture: true });
};

/** The scroll strip (app.css, "a strip to scroll by") on the screen now showing. A screen marked strip-none never has it
    (nothing on it a thumb could move by mistake: Effects' pedalboard, Record's own pages; Tom, 21 Dec 2026). One marked
    strip-fit has it only while it scrolls (the Looper, Switches, Build and the mixer's faders: on a tablet, and on a phone
    upright, they fit, and the strip only took room). Every other screen keeps it. Looked at again whenever the page or the
    screen changes size. */
// A page with a chain of blocks down its side (the Rec mix, the Remaster window, a mixer channel, effect or output) opens on its
// FIRST block when it is come into from anywhere else (Tom, 1 Jan 2027: "you're sort of entering randomly, not going back to where
// you were"); redrawn, or stepped to the next channel of the same kind, it stays on the block it was on. A jump straight to one
// block (Room EQ, Order's way back) says so with GR.keepBlock() first.
let chainWas = null, chainNow = null, chainKeep = false;
GR.cameInto = (key) => { const fresh = chainWas !== key && ! chainKeep; chainNow = key; chainKeep = false; return fresh; };
GR.keepBlock = () => { chainKeep = true; };

GR.fitStrip = () =>
{
    const main = document.getElementById ('main'), root = main && main.querySelector (':scope > .screen');
    if (! root) return;
    if (root.classList.contains ('strip-none')) { root.classList.add ('strip-off'); return; }
    if (! root.classList.contains ('strip-fit')) return;
    root.classList.add ('strip-off');
    if (main.scrollHeight > main.clientHeight + 1) root.classList.remove ('strip-off');
};

GR.render = (force) =>
{
    settleFeetPlay();
    const main = document.getElementById ('main');
    if (! main || ! GR.state) return;

    // A box being typed in may be on the screen or in a sheet over it (a preset's name). Drawing either again would take the box
    // away and with it the phone's keyboard: on Tom's Samsung the keyboard opening makes the page narrower, which asks for a new
    // drawing, so the keyboard flashed up and vanished (30 Nov 2026).
    const sheets = document.getElementById ('sheets');
    const typing = document.activeElement && (main.contains (document.activeElement) || (sheets && sheets.contains (document.activeElement)))
                   && ((document.activeElement.tagName === 'INPUT' && document.activeElement.type !== 'range' && document.activeElement.type !== 'checkbox')
                       || document.activeElement.tagName === 'TEXTAREA');

    if (! force && (GR.dragging > 0 || typing || scrolling())) { renderOwed = true; return; }
    renderOwed = false;

    if (GR.gigOn() && gigClosed.includes (GR.ui.tab)) GR.ui.tab = 'looper';     // gig mode switched on with Build or Switches open
    // The Remix, Remaster and Tune windows end with the Record screen, however the page left it (a held effect switch, the
    // start-up check): left on, the top bar and the tabs stayed hidden over an effect's page (sweep, 1 Jan 2027).
    if (GR.ui.tab !== 'record') document.documentElement.classList.remove ('work-full');
    if (GR.ui.tab !== 'book') document.documentElement.classList.remove ('book-full');
    document.querySelectorAll ('.tab').forEach ((b) => { b.classList.toggle ('on', b.dataset.tab === GR.ui.tab); b.classList.toggle ('gig-shut', GR.gigOn() && gigClosed.includes (b.dataset.tab)); });
    liveHead.gig.hidden = ! GR.gigOn();
    document.getElementById ('app').dataset.screen = GR.ui.tab;
    document.getElementById ('app').style.setProperty ('--place', GR.placeColour (GR.ui.tab));
    GR.adj.items.clear();
    GR.adjScope ('main');

    const top = main.scrollTop;
    const sides = [...main.querySelectorAll ('[data-keep-scroll]')].map ((e) => [e.dataset.keepScroll, e.scrollLeft, e.scrollTop]);
    GR.onLive = null;
    chainWas = chainNow; chainNow = null;
    const root = h ('div', { class: 'screen screen-' + GR.ui.tab });
    root.append = (...kids) => kids.flat (Infinity).forEach ((k) => { if (k !== null && k !== undefined && k !== false) Element.prototype.append.call (root, k); });    // a screen may hand over nothing, or a list
    (GR.screens[GR.ui.tab] || GR.screens.looper) (root);
    main.replaceChildren (root);

    const s = GR.state;
    liveHead.song.textContent = (s.songs[s.current] || { name: 'No song' }).name;

    GR.renderSheets();
    GR.drawLock();
    GR.showAdjust();
    askPicking();
    if (GR.live) liveTick();
    (root.settle || []).forEach ((f) => f());      // a screen's own look at how it came out (the mixer's tabs)
    GR.fitStrip();

    // The place the page was scrolled to goes back LAST, once the live lines are filled in (Tom, 7 Dec 2026: the Tools page
    // crept down a little at every press). A screen's live lines (the page turner's last message, the break music's line)
    // are drawn empty and filled by the live tick; put back before that, the page sat one line too high and then moved.
    main.scrollTop = top;
    sides.forEach (([k, x, y]) => { const e = main.querySelector ('[data-keep-scroll="' + k + '"]'); if (e) { e.scrollLeft = x; e.scrollTop = y; } });
};

// The carry lock (docs/carry-lock.md): while the rig is locked, one dim amber screen covers the page, says so in huge letters,
// and is the only thing that answers: a button held for two seconds unlocks. Words match the rig's own locked screen (src/RigLock.h).
GR.drawLock = () =>
{
    const locked = !! (GR.state && GR.state.rig && GR.state.rig.locked);
    let el = document.getElementById ('lockscreen');

    if (! locked) { if (el) el.remove(); return; }
    if (el) return;     // leave it alone, so a hold in progress is not interrupted

    const bar = h ('i', { class: 'lock-fill' });
    let timer = 0, started = 0;
    const label = h ('span', {}, 'Hold to unlock');
    const stop = () => { clearInterval (timer); timer = 0; bar.style.width = '0%'; label.textContent = 'Hold to unlock'; };
    const button = h ('button', { class: 'lock-hold', oncontextmenu: (ev) => ev.preventDefault(),
        onpointerdown: (ev) =>
        {
            ev.preventDefault();
            if (timer) return;
            started = performance.now();
            label.textContent = 'Keep holding...';
            timer = setInterval (() =>
            {
                const f = Math.min (1, (performance.now() - started) / 2000);
                bar.style.width = (f * 100) + '%';

                if (f >= 1)
                {
                    stop();
                    GR.send ({ op: 'lock.set', on: false }, true).then (() => { if (GR.demo) GR.render(); });
                }
            }, 30);
        },
        onpointerup: stop, onpointerleave: stop, onpointercancel: stop }, bar, label);
    el = h ('div', { id: 'lockscreen', class: 'lockscreen', role: 'alert' },
        h ('div', { class: 'lock-pad' }, h ('i', { class: 'lock-arch' }), h ('i', { class: 'lock-body' })),
        h ('h1', {}, 'ALL CONTROLS LOCKED'),
        h ('p', {}, 'Push ENC 1 and the Adjust encoder together and hold for 2 seconds. Or hold the button below.'),
        button);
    document.body.append (el);
};

// Shut down (18 Dec 2026; docs/remote.md, "Shut down"): while the rig computer shuts down every screen says so, and it stays
// up after the rig stops answering, which is the point: on the board's own screen it goes dark when it is safe to switch off.
// A rig that answers again without shutting down (it would not, or the app came back) takes it away.
GR.drawBye = (l) =>
{
    let el = document.getElementById ('byescreen');

    if (l.byeFailed && l.byeFailed !== GR.byeFailedShown) { GR.byeFailedShown = l.byeFailed; GR.toast (l.byeFailed, true); }
    if (! l.bye) { if (el) el.remove(); return; }
    if (el) return;

    el = h ('div', { id: 'byescreen', class: 'lockscreen byescreen', role: 'alert' },
        h ('h1', {}, 'SHUTTING DOWN'),
        h ('p', {}, 'Switch off at the wall once the rig\'s screen has gone dark.'));
    document.body.append (el);
};

document.addEventListener ('focusout', () => { setTimeout (() => { if (renderOwed) GR.render(); }, 50); });
window.addEventListener ('pointerup', () => { setTimeout (() => { if (renderOwed && GR.dragging === 0) GR.render(); }, 80); });

// ---- the player bar (28 Dec 2026, Tom: "a little player, it takes up just a very small part of the screen down the bottom ...
// I could literally use it like a DAW"; docs/recording.md, "The player bar") ----
// One thin bar under every screen while a virtual soundcheck plays or is paused, or a recording is open in the master player, so the
// mixer, the EQ and the recording mix's meters stay in view above it. It took the place of the floating soundcheck panel of 18 Dec.
// Two kinds, told apart by colour and title:
//   SOUNDCHECK (red): the raw files through the whole rig, loops built again. The timeline is the recording's songs; a tap goes to the
//     start of one (never the middle: src/SoundcheckDeck.h says why). Rec plays it once from the top and records it as a new recording.
//   MASTER (amber): the recording mix from before its mastering chain (src/MasterPlayer.h). A tap on the timeline goes there, a drag
//     marks a section that goes round and round, and Rec writes a new master of the section or the whole recording.
// What each button does is the rig's: this only draws and sends check.* and master.* orders.
let barUi = null;
const barClock = (sec) =>
{
    sec = Math.max (0, Math.floor (sec || 0));
    const hr = Math.floor (sec / 3600), m = Math.floor ((sec % 3600) / 60), x = String (sec % 60).padStart (2, '0');
    return hr ? hr + ':' + String (m).padStart (2, '0') + ':' + x : m + ':' + x;
};

/** Keep or Discard (Tom, 28 Dec 2026: "I might end up stopping recording halfway through because I messed something up"):
    a pop-up when a re-recording or a master stops. Discard deletes it; Keep leaves it (and goes on, where there is a next step). */
GR.keepOrDiscard = (name, what, onKeep, onDiscard, nextLabel) =>
{
    // nextLabel (29 Dec 2026, the client copy): Keep stays plain, and a third button keeps it and goes on to the next step.
    GR.openSheet ({
        small: true,
        title: 'Keep it?',
        build: (close) => [
            h ('p', { class: 'ask-text', text: what + ' ' + name }),
            h ('div', { class: 'row end' },
                h ('button', { class: 'btn danger', onclick: () => { close(); onDiscard(); } }, 'Discard'),
                nextLabel ? h ('button', { class: 'btn', onclick: () => close() }, 'Keep') : null,
                h ('button', { class: 'btn primary', onclick: () => { close(); if (onKeep) onKeep(); } }, nextLabel || (onKeep ? 'Keep, then master' : 'Keep'))),
        ],
    });
};

/** Stems for a soundcheck's Rec (29 Dec 2026): off, a file per channel (its loops in it), the channel's live sound
    and a file for every loop and overdub, or raw (every input and every loop layer with no effects or processing).
    The screens' own choice; a press steps to the next. */
GR.stemChoice = function () {
    const now = GR.ui.recStems === 'layers' || GR.ui.recStems === 'raw' ? GR.ui.recStems : GR.ui.recStems === true ? true : false;
    return {
        value: now,
        on: now !== false,
        label: now === 'raw' ? 'Stems: raw' : now === 'layers' ? 'Stems: loops' : now ? 'Stems: ch' : 'Stems: off',
        hint: now === 'raw' ? 'No effects: each input, and a file per loop and overdub.' : now === 'layers' ? 'Live sound, and a file per loop and overdub.'
              : now ? 'A file per channel and effect too.' : 'Only the mixes.',
        step: function () { GR.ui.recStems = now === false ? true : now === true ? 'layers' : now === 'layers' ? 'raw' : false; }
    };
};

/** A soundcheck's Rec (28 Dec 2026): this song or the whole recording, with stems or not; a new recording each time. */
GR.recordSoundcheck = (c) =>
{
    const songs = c.songs || [], at = c.at || 0, here = songs[at];
    GR.openSheet ({
        small: true,
        title: 'Record again',
        build: (close) =>
        {
            const pick = GR.stemChoice(), stems = pick.value;
            const go = (song) => { close(); GR.send ({ op: 'check.rec', name: c.name, stems, song }, true); };
            const here2 = () => { close(); GR.send ({ op: 'check.rec', name: c.name, stems, now: true }, true); };
            return [
                h ('p', { class: 'ask-text', text: 'Records a new recording through the mix as it is now. The old one is not changed. Press Rec again to end it.' }),
                h ('div', { class: 'choices rec-again' },
                    c.on ? h ('button', { class: 'choice', onclick: here2 }, h ('b', { text: 'From here' }), h ('small', { text: 'Starts now, to the end of this song.' })) : null,
                    songs.length > 1 ? h ('button', { class: 'choice', onclick: () => go (at) }, h ('b', { text: 'This song' }), h ('small', { text: 'From its start: ' + (at + 1) + '. ' + ((here && here.song) || 'Start') })) : null,
                    h ('button', { class: 'choice', onclick: () => go (-1) }, h ('b', { text: 'Whole recording' }), h ('small', { text: 'From the top: ' + barClock (c.len || 0) })),
                    h ('button', { class: 'choice' + (pick.on ? ' on' : ''), 'aria-pressed': pick.on ? 'true' : 'false', onclick: () => { pick.step(); GR.renderSheets(); } },
                        h ('b', { text: pick.label }), h ('small', { text: pick.hint }))),
                h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: close }, 'Cancel')),
            ];
        },
    });
};

/** A song's start and the listening cursor (Tom, 28 Dec 2026; docs/recording.md, "A song's start, and listening"): a big track of
    one song, from where it was opened to its end. START mode: drag the flag to just before the playing begins; it can not go
    past the song's first looper press (the hatched part). LISTEN mode: tap anywhere to hear from there with the loops left out. */
GR.songStart = (n) =>
{
    const st = { mode: 'start', b: null };
    GR.openSheet ({
        title: 'Song start',
        build: (close) =>
        {
            const c = (GR.live && GR.live.check) || {}, songs = c.songs || [], x = songs[n];
            if (! x) return [h ('p', { class: 'hint', text: 'No soundcheck is playing.' })];
            const end = n + 1 < songs.length ? songs[n + 1].t : (c.len || x.hi + 1), span = Math.max (1, end - x.lo);
            const b = st.b === null ? x.b : st.b, pct = (t) => (GR.clamp ((t - x.lo) / span, 0, 1) * 100).toFixed (2) + '%';
            const send = (o) => GR.send (o, true).then (() => { st.b = null; GR.renderSheets(); });
            const flag = h ('div', { class: 'ss-flag', style: { left: pct (b) } }, h ('b', { text: barClock (b) }));
            const head = h ('div', { class: 'ss-head', style: { left: pct (c.pos || 0) }, hidden: ! ((c.pos || 0) >= x.lo && (c.pos || 0) <= end) });
            const track = h ('div', { class: 'ss-track' + (st.mode === 'listen' ? ' listen' : ''), 'aria-label': 'The song' },
                h ('div', { class: 'ss-barrier', style: { left: pct (x.hi) }, title: 'After the first looper press' }), head, flag);
            const timeAt = (ev) => { const r = track.getBoundingClientRect(); return x.lo + GR.clamp ((ev.clientX - r.left) / Math.max (1, r.width), 0, 1) * span; };
            let down = false;
            track.addEventListener ('pointerdown', (ev) => { down = true; track.setPointerCapture (ev.pointerId); ev.preventDefault(); move (ev); });
            const move = (ev) =>
            {
                if (! down) return;
                const t = timeAt (ev);
                if (st.mode === 'start') { st.b = Math.min (x.hi, t); flag.style.left = pct (st.b); flag.firstChild.textContent = barClock (st.b); }
                else head.style.left = pct (t), head.hidden = false;
            };
            track.addEventListener ('pointermove', move);
            const up = (ev) =>
            {
                if (! down) return;
                down = false;
                const t = timeAt (ev);
                if (st.mode === 'start') send ({ op: 'check.startAt', n, t: Math.min (x.hi, t), play: true });
                else send ({ op: 'check.listen', t });
            };
            track.addEventListener ('pointerup', up);
            track.addEventListener ('pointercancel', () => { down = false; });
            const nudge = (by) => h ('button', { class: 'btn', onclick: () => send ({ op: 'check.startAt', n, t: GR.clamp (x.b + by, x.lo, x.hi), play: true }) }, (by > 0 ? '+' : '\u2212') + Math.abs (by) + ' s');
            const mode = (id, label) => h ('button', { class: 'btn' + (st.mode === id ? ' primary' : ''), 'aria-pressed': st.mode === id ? 'true' : 'false',
                onclick: () => { st.mode = id; GR.renderSheets(); } }, label);
            return [
                h ('div', { class: 'row' }, h ('b', { class: 'ss-name', text: (n + 1) + '. ' + (x.song || 'Start') }), h ('span', { class: 'ss-gap' }), mode ('start', 'Start'), mode ('listen', 'Listen')),
                track,
                h ('div', { class: 'ss-scale' }, h ('span', { text: 'Opened ' + barClock (x.lo) }), h ('span', { text: 'First loop ' + barClock (x.hi) }), h ('span', { text: 'Ends ' + barClock (end) })),
                st.mode === 'start'
                    ? h ('div', { class: 'row' }, nudge (-5), nudge (-1), nudge (1), nudge (5), h ('span', { class: 'ss-gap' }),
                        h ('button', { class: 'btn', disabled: x.b - x.lo < 0.05, onclick: () => send ({ op: 'check.startAt', n, play: true }) }, 'Put back'))
                    : h ('div', { class: 'row' }, h ('p', { class: 'hint', text: 'No loops while listening. Rec is off.' }), h ('span', { class: 'ss-gap' }),
                        h ('button', { class: 'btn primary', onclick: () => send ({ op: 'check.song', n }) }, 'Back to start')),
                c.listen ? h ('p', { class: 'hint bad', text: 'Listening: loops left out.' }) : null,
            ];
        },
    });
};

// Loop blocks (Tom, 29 Dec 2026; docs/recording.md, "Loop blocks"): the loops and overdubs of the song in the player, as
// blocks. A tap on one plays its own stretch of the raw recording round and round through the sound as it is now, so an EQ
// or compressor move is heard at once, in time. Under ticks a loop to play beneath whatever goes round. Section plays any
// stretch of the song round (a live verse), as long as so many turns of the longest loop under it. The rig decides it all
// (src/LoopBlocks.*, AudioEngine::playLoopBlock); this only draws and sends check.block, check.under, check.section.
const blockTints = ['#35c2b0', '#f2a93b', '#7fa8ff', '#e36bd0', '#9ad04b', '#ff7a59'];
GR.loopBlocks = () =>
{
    const st = { t: null, turns: 2, secs: 8 };
    GR.openSheet ({
        title: 'Loops',
        build: (close) =>
        {
            const c = (GR.live && GR.live.check) || {}, songs = c.songs || [], at = c.at || 0, song = songs[at];
            if (! (c.on || c.paused)) return [h ('p', { class: 'hint', text: 'No soundcheck is in the player.' })];
            const lo = song ? song.t : 0, end = at + 1 < songs.length ? songs[at + 1].t : (c.len || lo + 1), span = Math.max (1, end - lo);
            const all = c.blocks || [], mine = all.filter ((b) => b.t >= lo - 0.5 && b.t < end), round = c.round || null;
            const send = (o) => GR.send (o, true).then ((r) => { if (r && r.error) GR.toast (r.error); GR.renderSheets(); });
            const pct = (x) => (GR.clamp ((x - lo) / span, 0, 1) * 100).toFixed (2) + '%', wide = (x) => (GR.clamp (x / span, 0.006, 1) * 100).toFixed (2) + '%';
            const label = (b) => (b.name || 'Track ' + b.tr) + (b.layer > 1 ? ' dub ' + (b.layer - 1) : '');
            const tracks = [...new Set (mine.map ((b) => b.tr))].sort ((x, y) => x - y);
            // The section is counted in whole loops of the SHORTEST loop ticked Under, and starts where that loop starts,
            // so it turns in time (Tom, 29 Dec 2026). Nothing ticked: any start, a length in seconds.
            const under = all.filter ((b) => b.under), base = under.reduce ((m, b) => (! m || b.len < m.len ? b : m), null);
            // Bars (Tom, 29 Dec 2026): where the recording says how long a bar is, lengths read in bars and the start steps a bar at a time.
            const bar = base && base.bar > 0 && base.bar <= base.len + 0.001 ? base.bar : 0, grid = base ? (bar || base.len) : 1, zero = base ? (base.a === undefined ? base.t : base.a) : 0;
            const snap = (x) => base ? Math.max (0, zero + Math.round ((x - zero) / grid) * grid) : x;
            const from = snap (st.t !== null ? st.t : round && round.id < 0 ? round.from : GR.clamp (c.pos || lo, lo, end - 1));
            const secs = base ? base.len * st.turns : st.secs;
            const whole = under.every ((b) => Math.abs (secs / b.len - Math.round (secs / b.len)) < 0.01);

            const rowH = window.innerHeight < 700 ? 22 : 30;         // the board's screen is short
            // The song as a strip: one row a track, each loop a bar where it was played; the orange band is the section.
            const band = h ('div', { class: 'lb-band', style: { left: pct (from), width: wide (secs) } }, h ('b', { text: barClock (from) }));
            const strip = h ('div', { class: 'lb-strip', style: { height: (34 + Math.max (1, tracks.length) * rowH) + 'px' }, 'aria-label': 'The song and its loops' },
                round ? h ('div', { class: 'lb-round', style: { left: pct (round.from), width: wide (round.len) } }) : null,
                band,
                mine.map ((b) => h ('button', { class: 'lb-bar' + (round && round.id === b.id ? ' on' : '') + (b.under ? ' under' : ''),
                    style: { left: pct (b.t), width: wide (b.len), top: (34 + tracks.indexOf (b.tr) * rowH) + 'px', height: (rowH - 5) + 'px', background: blockTints[(b.tr - 1) % blockTints.length] },
                    title: label (b), onclick: (ev) => { ev.stopPropagation(); send ({ op: 'check.block', id: b.id }); } }, h ('span', { text: 'T' + b.tr + (b.layer > 1 ? '.' + b.layer : '') }))));
            const timeAt = (ev) => { const r = strip.getBoundingClientRect(); return lo + GR.clamp ((ev.clientX - r.left) / Math.max (1, r.width), 0, 1) * span; };
            let down = null;
            // A touch puts the section's start there (on the nearest start of the shortest loop). With no loop ticked a
            // drag also marks how long it is.
            const move = (ev) =>
            {
                if (down === null) return;
                const x = timeAt (ev);
                if (! base && Math.abs (x - down) >= 1) { st.t = Math.round (Math.min (x, down) * 10) / 10; st.secs = Math.round (Math.abs (x - down) * 10) / 10; }
                else st.t = Math.round (snap (base ? x : down) * 1000) / 1000;
                band.style.left = pct (st.t); band.style.width = wide (base ? secs : st.secs); band.firstChild.textContent = barClock (st.t);
            };
            strip.addEventListener ('pointerdown', (ev) => { if (ev.target.closest ('.lb-bar')) return; down = timeAt (ev); strip.setPointerCapture (ev.pointerId); ev.preventDefault(); move (ev); });
            strip.addEventListener ('pointermove', move);
            strip.addEventListener ('pointerup', () => { if (down !== null) { down = null; GR.renderSheets(); } });
            strip.addEventListener ('pointercancel', () => { down = null; });

            const row = (b) => h ('div', { class: 'lb-row' },
                h ('button', { class: 'choice lb-pick' + (round && round.id === b.id ? ' on' : ''), title: 'Loop this on its own', onclick: () => send ({ op: 'check.block', id: b.id }) },
                    h ('i', { class: 'lb-dot', style: { background: blockTints[(b.tr - 1) % blockTints.length] } }),
                    h ('b', { text: label (b) }), h ('small', { text: 'T' + b.tr + (b.layer > 1 ? '.' + b.layer : '') + ' \u00b7 ' + (b.bar > 0 ? Math.round (b.len / b.bar) + (Math.round (b.len / b.bar) === 1 ? ' bar' : ' bars') : b.len.toFixed (1) + ' s') })),
                h ('button', { class: 'btn lb-under' + (b.under ? ' primary' : ''), 'aria-pressed': b.under ? 'true' : 'false', title: 'Play this loop under whatever is looping',
                    onclick: () => send ({ op: 'check.under', id: b.id, on: ! b.under }) }, 'Under'));
            const pick = (n) => base
                ? h ('button', { class: 'btn lb-len' + (st.turns === n ? ' primary' : ''), 'aria-pressed': st.turns === n ? 'true' : 'false', onclick: () => { st.turns = n; GR.renderSheets(); } },
                     h ('b', { text: bar ? Math.round (base.len * n / bar) + (Math.round (base.len * n / bar) === 1 ? ' bar' : ' bars') : n + (n === 1 ? ' loop' : ' loops') }),
                     h ('small', { text: (base.len * n).toFixed (1).replace (/\.0$/, '') + ' s' }))
                : h ('button', { class: 'btn lb-len' + (Math.abs (st.secs - n * 4) < 0.05 ? ' primary' : ''), onclick: () => { st.secs = n * 4; GR.renderSheets(); } }, h ('b', { text: (n * 4) + ' s' }));
            const step = (by) => h ('button', { class: 'btn', title: 'Start one ' + (bar ? 'bar ' : base ? 'loop ' : 'second ') + (by < 0 ? 'earlier' : 'later'),
                onclick: () => { st.t = GR.clamp (from + by * grid, 0, c.len || end); GR.renderSheets(); } }, by < 0 ? '\u25c0' : '\u25b6');
            const go = () => send (base ? { op: 'check.section', t: from, turns: st.turns } : { op: 'check.section', t: from, turns: 1, secs: st.secs });
            return [
                h ('div', { class: 'row' }, h ('b', { class: 'ss-name', text: song && song.song ? (at + 1) + '. ' + song.song : c.name || '' }), h ('span', { class: 'ss-gap' }),
                    round ? h ('span', { class: 'lb-live', text: 'LOOPING' }) : null),
                strip,
                mine.length ? h ('div', { class: 'lb-list' }, mine.map (row))
                            : h ('p', { class: 'hint', text: all.length ? 'No loops in this song. Mark any stretch on the strip to loop it.' : 'No loops listed. A song played with loops lists them once it has played through; any stretch can be looped meanwhile.' }),
                h ('div', { class: 'lb-sec' },
                    h ('div', { class: 'row' }, h ('b', { text: 'Section' }), h ('span', { class: 'ss-gap' }), h ('small', { class: 'hint', text: bar ? 'Start (bars)' : 'Start' }), step (-1), h ('b', { class: 'lb-at', text: barClock (from) }), step (1)),
                    h ('div', { class: 'lb-lens' }, pick (1), pick (2), pick (4), pick (8),
                        h ('button', { class: 'btn primary lb-go', onclick: go }, '\u21bb Loop'))),
                h ('div', { class: 'row' }, h ('button', { class: 'btn', disabled: ! round, onclick: () => send ({ op: 'check.blockStop' }) }, 'Stop'), h ('p', { class: 'hint lb-note', text: base ? 'In time with ' + label (base) + (bar ? ', ' + Math.round (base.len / bar) + (Math.round (base.len / bar) === 1 ? ' bar.' : ' bars.') : ', ' + base.len.toFixed (1) + ' s.') + (whole ? '' : ' Longer loops restart with it.')
                                                        : 'Touch the strip for the start, drag for the length: ' + secs.toFixed (1) + ' s.' }),
                    h ('button', { class: 'btn primary', onclick: () => { close(); GR.send ({ op: 'check.song', n: at }, true); } }, 'Back to song')),
            ];
        },
    });
};

function drawPlayerBar (l)
{
    const c = (l && l.check) || {}, m = (l && l.master) || {};
    const kind = m.on ? 'master' : (c.on || c.paused) ? 'check' : '';

    // A soundcheck's Rec has stopped: keep the new recording or throw it away (Tom, 28 Dec 2026). Asked once on each screen;
    // the first answer settles it for all. Keep goes straight on to mastering it.
    if (c.made && c.made !== GR.madeAsked)
    {
        GR.madeAsked = c.made;
        GR.keepOrDiscard (c.made, 'The new recording has stopped.',
            () => GR.send ({ op: 'check.keep' }, true).then (() => GR.send ({ op: 'check.stop' }, true)).then (() => GR.send ({ op: 'master.open', name: c.made }, true))
                      .then ((r) => { if (r && r.ok) { GR.ui.recPage = { kind: 'remaster' }; GR.go ('record'); } else GR.render(); }),
            () => GR.send ({ op: 'check.discard' }).then (() => GR.render()));
    }
    if (! c.made) GR.madeAsked = '';
    const app = document.getElementById ('app');
    document.documentElement.classList.toggle ('has-bar', !! kind);

    if (! kind) { if (barUi) barUi.el.hidden = true; return; }

    if (! barUi || ! barUi.el.isConnected)
    {
        const send = (o) => GR.send (o, true);
        const btn = (text, label, onclick, cls) => h ('button', { class: 'bar-btn' + (cls ? ' ' + cls : ''), 'aria-label': label, title: label, onclick }, text);
        const ui = {};
        // The title opens the window that goes with it: Remix for a soundcheck, the mastering screen for the master player.
        ui.title = h ('button', { class: 'bar-kind', title: 'Open its window', onclick: () => { GR.ui.recPage = { kind: ui.kind === 'master' ? 'remaster' : 'remix' }; GR.go ('record'); } });
        // The name opens the list of the recording's songs with their times (Tom, 28 Dec 2026): tap one to go to its start.
        ui.name = h ('button', { class: 'bar-name', title: 'The songs of this recording', onclick: () =>
        {
            const master = ui.kind === 'master', songs = (master ? ui.songs : ui.c.songs) || [];
            if (! songs.length) { GR.toast ('This recording has no song times.'); return; }
            GR.openSheet ({
                title: 'Songs',
                build: (close) => [h ('div', { class: 'choices bar-songs' }, songs.map ((x, i) => h ('div', { class: 'bar-song-row' },
                    h ('button', { class: 'choice bar-song' + (! master && i === (ui.c.at || 0) ? ' on' : ''),
                        onclick: () => { close(); send (master ? { op: 'master.seek', t: x.t } : { op: 'check.song', n: i }); } },
                        h ('b', { text: (i + 1) + '. ' + (x.song || 'Start') }), h ('small', { text: barClock (master || x.b === undefined ? x.t : x.b) })),
                    master ? null : h ('button', { class: 'btn', title: 'Move where this song starts, or listen from any point', onclick: () => { close(); GR.songStart (i); } }, 'Start'))))],
            });
        } });
        ui.time = h ('span', { class: 'bar-time' });
        ui.close = btn ('\u2715', 'Stop', () => send (ui.kind === 'master' ? { op: 'master.close' } : { op: 'check.stop' })
            .then (() => { if ((GR.live.studio || {}).on) send ({ op: 'rec.set', key: 'studio', value: false }); }), 'bar-close');
        // Back: the start of this song; again within three seconds of it, the song before. Top: the very start of the recording.
        ui.back = btn ('\u23ee', 'Back to the start of this song (again: the song before)', () =>
        {
            if (ui.kind !== 'master') { send ({ op: 'check.prev' }); return; }
            const songs = ui.songs || [], pos = ui.m.pos || 0;
            let n = -1;
            songs.forEach ((x, i) => { if (pos >= x.t) n = i; });
            if (n > 0 && pos - songs[n].t < 3) n--;
            send ({ op: 'master.seek', t: n >= 0 ? songs[n].t : 0 });
        });
        ui.top = btn ('Top', 'The very start of the recording', () => send (ui.kind === 'master' ? { op: 'master.seek', t: 0 } : { op: 'check.song', n: 0 }), 'bar-word');
        ui.play = btn ('\u25b6', 'Play', () => ui.kind === 'master' ? send ({ op: ui.m.play ? 'master.pause' : 'master.play' })
            : send ({ op: ui.c.round ? 'check.blockStop' : ui.c.paused ? 'check.play' : 'check.pause' }), 'bar-play');
        // Loops (29 Dec 2026): the song's loops as blocks, to play one round and mix to it.
        ui.blocks = btn ('Loops', 'The loops of this song: play one round and mix to it', () => GR.loopBlocks(), 'bar-word');
        ui.next = btn ('\u23ed', 'Next song', () => send ({ op: 'check.next' }));
        ui.loop = btn ('Loop', 'Loop', () => ui.kind === 'master'
            ? (ui.m.b > ui.m.a ? send ({ op: 'master.loop', on: ! ui.m.loop }) : GR.toast ('Drag along the timeline to mark a section first.'))
            : send ({ op: 'check.repeat', on: ! ui.c.repeat }), 'bar-word');
        ui.clear = btn ('Clr', 'Clear the section', () => send ({ op: 'master.section', a: 0, b: 0 }), 'bar-word');
        ui.rec = btn ('\u25cf Rec', 'Record', () =>
        {
            if (ui.kind === 'master')
            {
                if (ui.m.rec) { send ({ op: 'master.stop' }); return; }
                const part = ui.m.b > ui.m.a, len = part ? ui.m.b - ui.m.a : ui.m.len;
                GR.ask ('Write a new master of ' + (part ? 'the section' : 'the whole recording') + '? It plays through as it is written (' + barClock (len) + '). The recording itself is not changed.', 'Rec', () => send ({ op: 'master.rec' }));
            }
            else if (ui.c.rec) send ({ op: 'check.recStop' });
            else GR.recordSoundcheck (ui.c);
        }, 'bar-rec');
        ui.canvas = h ('canvas', { class: 'bar-line', 'aria-label': 'Timeline' });
        ui.list = h ('div', { class: 'bar-list', hidden: true });
        ui.el = h ('div', { id: 'playerbar', class: 'player-bar', role: 'group', 'aria-label': 'Player' },
            h ('div', { class: 'bar-head' }, ui.title, ui.name),
            h ('div', { class: 'bar-btns' }, ui.top, ui.back, ui.play, ui.next, ui.loop, ui.blocks, ui.clear, ui.rec),
            h ('div', { class: 'bar-track' }, ui.canvas, ui.time), ui.close, ui.list);
        ui.peaks = []; ui.songs = []; ui.peakName = ''; ui.drag = null; ui.open = false; ui.listKey = '';
        (app || document.body).append (ui.el);
        barUi = ui;

        // The timeline: a tap goes there (a soundcheck: to the start of that song); on the master, a drag marks a section.
        const timeAt = (ev) => { const r = ui.canvas.getBoundingClientRect(); return GR.clamp ((ev.clientX - r.left) / Math.max (1, r.width), 0, 1) * (ui.len || 0); };
        ui.canvas.addEventListener ('pointerdown', (ev) =>
        {
            ui.drag = { x: ev.clientX, from: timeAt (ev), to: timeAt (ev), moved: false };
            ui.canvas.setPointerCapture (ev.pointerId);
            ev.preventDefault();
        });
        ui.canvas.addEventListener ('pointermove', (ev) =>
        {
            if (! ui.drag) return;
            ui.drag.to = timeAt (ev);
            if (Math.abs (ev.clientX - ui.drag.x) > 8 && ui.kind === 'master' && ! ui.m.rec) ui.drag.moved = true;
            paintBar();
        });
        const up = (ev) =>
        {
            const d = ui.drag; ui.drag = null;
            if (! d || ev.type === 'pointercancel') { paintBar(); return; }
            if (ui.kind === 'master')
            {
                if (ui.m.rec) return;
                if (d.moved) send ({ op: 'master.section', a: Math.min (d.from, d.to), b: Math.max (d.from, d.to) }).then (() => send ({ op: 'master.loop', on: true }));
                else send ({ op: 'master.seek', t: d.to });
            }
            else
            {
                const songs = ui.c.songs || [];
                let n = 0;
                songs.forEach ((x, i) => { if (d.to >= x.t) n = i; });
                if (songs.length) send ({ op: 'check.song', n });
            }
        };
        ui.canvas.addEventListener ('pointerup', up);
        ui.canvas.addEventListener ('pointercancel', up);
    }

    const ui = barUi;
    ui.el.hidden = false;
    ui.kind = kind; ui.c = c; ui.m = m;
    ui.el.className = 'player-bar ' + kind + (kind === 'master' ? (m.rec ? ' recording' : '') : (c.rec ? ' recording' : '') + (c.paused ? ' paused' : ''));
    document.documentElement.style.setProperty ('--bar-h', ui.el.offsetHeight + 'px');     // the toast sits above the bar (app.css)

    const round = kind === 'check' && c.round ? c.round : null;       // a loop block or a section going round
    const playing = kind === 'master' ? !! m.play : ! c.paused || !! round;
    ui.blocks.hidden = kind === 'master' || !! c.rec;
    ui.blocks.classList.toggle ('on', !! round);
    ui.el.classList.toggle ('round', !! round);
    ui.play.textContent = playing ? '\u275a\u275a' : '\u25b6';
    ui.play.setAttribute ('aria-label', playing ? 'Pause' : 'Play');
    ui.play.classList.toggle ('on', playing);
    ui.next.hidden = kind === 'master';
    ui.clear.hidden = kind !== 'master' || ! (m.b > m.a);
    ui.loop.textContent = kind === 'master' ? 'Loop' : 'Rpt';
    ui.loop.classList.toggle ('on', kind === 'master' ? !! m.loop : !! c.repeat);
    const recNow = kind === 'master' ? !! m.rec : !! c.rec;
    ui.rec.textContent = recNow ? '\u25a0 ' + (kind === 'master' ? Math.round ((m.done || 0) * 100) + '%' : 'Rec') : '\u25cf Rec';
    ui.rec.classList.toggle ('on', recNow);
    ui.title.textContent = kind === 'master' ? (m.rec ? 'MASTERING' : 'MASTER') : (c.rec ? 'RE-RECORD' : round ? 'LOOPING' : c.listen ? 'LISTEN \u00b7 NO LOOPS' : 'SOUNDCHECK');

    if (kind === 'master')
    {
        ui.len = m.len || 0;
        ui.pos = m.pos || 0;
        ui.name.textContent = m.name || '';
        // The picture and the songs, asked for once for each recording opened (again until the rig has read the whole file).
        if (ui.peakName !== m.name || (! ui.peaks.length && m.peaks && ! ui.asking))
        {
            ui.peakName = m.name; ui.peaks = []; ui.songs = []; ui.asking = true;
            GR.send ({ op: 'master.peaks' }, true).then ((r) =>
            {
                ui.asking = false;
                const got = (r && r.master) || {};
                if (got.ready) { ui.peaks = got.peaks || []; ui.songs = got.songs || []; paintBar(); }
            });
        }
        // A master written: say so once, with its name.
        if (ui.saidFile !== undefined && m.file && m.file !== ui.saidFile && ! m.rec)
            GR.keepOrDiscard (m.file, /cut short/.test (m.file) ? 'Stopped early.' : 'The master is written.',
                              () => GR.send ({ op: 'recs.client', name: m.name, file: m.file }), () => GR.send ({ op: 'master.discard' }), 'Keep + client copy');
        if (! m.rec) ui.saidFile = m.file || '';
    }
    else
    {
        ui.len = c.len || 0;
        ui.pos = round ? round.pos : c.pos || 0;
        ui.round = round;
        ui.songs = c.songs || [];
        ui.peaks = []; ui.peakName = '';
        const at = c.at || 0, here = ui.songs[at];
        ui.name.textContent = (ui.songs.length > 1 ? (at + 1) + '/' + ui.songs.length + ' ' : '') + (here && here.song ? here.song : c.name || '');
    }

    ui.time.textContent = barClock (ui.pos) + ' / ' + barClock (ui.len);
    ui.at = performance.now();
    ui.playing = playing;

    // A soundcheck's songs as a list, opened from its name.
    const key = kind + ui.open + JSON.stringify (ui.songs) + (c.at || 0);
    if (key !== ui.listKey)
    {
        ui.listKey = key;
        const show = kind === 'check' && ui.open && ui.songs.length > 1;
        ui.list.hidden = ! show;
        ui.list.replaceChildren (...(show ? ui.songs.map ((x, i) => h ('button', { class: 'bar-pick' + (i === (c.at || 0) ? ' on' : ''),
            onclick: () => { ui.open = false; GR.send ({ op: 'check.song', n: i }, true); } }, (i + 1) + '. ' + (x.song || 'Start') + ' \u00b7 ' + barClock (x.t))) : []));
    }

    paintBar();
    if (! ui.ticking) { ui.ticking = true; requestAnimationFrame (barFrame); }
}

// Between the rig's live answers the playhead moves on by itself, so it glides rather than jumps.
function barFrame()
{
    if (! barUi || barUi.el.hidden) { if (barUi) barUi.ticking = false; return; }
    if (barUi.playing) paintBar();
    requestAnimationFrame (barFrame);
}

function paintBar()
{
    const ui = barUi, cv = ui && ui.canvas;
    if (! cv || ui.el.hidden) return;
    const r = cv.getBoundingClientRect(), dpr = window.devicePixelRatio || 1;
    const w = Math.max (1, Math.round (r.width * dpr)), hgt = Math.max (1, Math.round (r.height * dpr));
    if (cv.width !== w || cv.height !== hgt) { cv.width = w; cv.height = hgt; }
    const g = cv.getContext ('2d'), len = ui.len || 0;
    const x = (t) => len > 0 ? GR.clamp (t / len, 0, 1) * w : 0;
    const master = ui.kind === 'master';
    const accent = master ? '#ffb340' : '#ff5a52';
    g.clearRect (0, 0, w, hgt);
    g.fillStyle = '#0d1117'; g.fillRect (0, 0, w, hgt);

    // The songs: shaded bands one after another, each named at its start.
    const songs = ui.songs || [];
    songs.forEach ((s, i) =>
    {
        const x0 = x (s.t), x1 = i + 1 < songs.length ? x (songs[i + 1].t) : w;
        g.fillStyle = i % 2 ? '#161d26' : '#1b2430';
        g.fillRect (x0, 0, x1 - x0, hgt);
        if (! master && i === (ui.c.at || 0)) { g.fillStyle = '#ff5a5222'; g.fillRect (x0, 0, x1 - x0, hgt); }
    });

    // The section (master): amber, brighter while it goes round.
    const a = ui.drag && ui.drag.moved ? Math.min (ui.drag.from, ui.drag.to) : ui.m && ui.m.a, b = ui.drag && ui.drag.moved ? Math.max (ui.drag.from, ui.drag.to) : ui.m && ui.m.b;
    if (master && b > a)
    {
        g.fillStyle = ui.m.loop || (ui.drag && ui.drag.moved) ? '#ffb34040' : '#ffb34022';
        g.fillRect (x (a), 0, x (b) - x (a), hgt);
        g.fillStyle = '#ffb340'; g.fillRect (x (a), 0, 2 * dpr, hgt); g.fillRect (x (b) - 2 * dpr, 0, 2 * dpr, hgt);
    }

    // A soundcheck's loops, small, along the bottom; and the stretch going round, teal.
    if (! master)
    {
        ((ui.c && ui.c.blocks) || []).forEach ((k) => { g.fillStyle = blockTints[(k.tr - 1) % blockTints.length] + 'aa'; g.fillRect (x (k.t), hgt - 5 * dpr, Math.max (2 * dpr, x (k.t + k.len) - x (k.t)), 4 * dpr); });
        if (ui.round)
        {
            g.fillStyle = '#35c2b055'; g.fillRect (x (ui.round.from), 0, Math.max (3 * dpr, x (ui.round.from + ui.round.len) - x (ui.round.from)), hgt);
        }
    }

    // The picture of the sound (master): the loudest point of each stretch, drawn about the middle.
    const peaks = ui.peaks || [];
    if (peaks.length)
    {
        const mid = hgt * 0.56, half = hgt * 0.4;
        g.fillStyle = '#8ea0b4';
        for (let px = 0; px < w; px += Math.max (1, Math.round (dpr)))
        {
            const p = peaks[Math.min (peaks.length - 1, Math.floor (px / w * peaks.length))] || 0, y = Math.max (dpr * 0.5, p * half);
            g.fillRect (px, mid - y, Math.max (1, Math.round (dpr)), y * 2);
        }
    }

    // Song names, small, at the top of their bands.
    g.font = (10 * dpr) + 'px system-ui, sans-serif';
    g.textBaseline = 'top';
    songs.forEach ((s, i) =>
    {
        const x0 = x (s.t), x1 = i + 1 < songs.length ? x (songs[i + 1].t) : w;
        g.fillStyle = '#ffffff30'; g.fillRect (x0, 0, dpr, hgt);
        if (x1 - x0 > 28 * dpr)
        {
            g.save (); g.beginPath (); g.rect (x0, 0, x1 - x0 - 3 * dpr, hgt); g.clip ();
            g.fillStyle = '#c9d3de'; g.fillText ((i + 1) + ' ' + (s.song || ''), x0 + 3 * dpr, 2 * dpr);
            g.restore ();
        }
    });

    // Written so far (a master): a red line along the bottom from the start of what is being mastered.
    if (master && ui.m.rec)
    {
        const from = ui.m.b > ui.m.a ? ui.m.a : 0, to = ui.m.b > ui.m.a ? ui.m.b : len;
        g.fillStyle = '#ff3b30'; g.fillRect (x (from), hgt - 4 * dpr, (x (to) - x (from)) * (ui.m.done || 0), 4 * dpr);
    }

    // The playhead, moved on by the time since the rig last said where it was.
    let pos = ui.pos || 0;
    if (ui.playing && len > 0) pos = Math.min (len, pos + (performance.now() - ui.at) / 1000);
    if (! master && ui.round && ui.round.len > 0) pos = ui.round.from + (pos - ui.round.from) % ui.round.len;
    if (master && ui.m.loop && b > a && pos > b) pos = b;
    g.fillStyle = accent; g.fillRect (x (pos) - dpr, 0, 2 * dpr, hgt);
    if (ui.drag && ! ui.drag.moved) { g.fillStyle = '#ffffff80'; g.fillRect (x (ui.drag.to) - dpr * 0.5, 0, dpr, hgt); }
}

function liveTick()
{
    const l = GR.live, lo = l.looper, s = GR.state;
    const beats = (s.layout && s.layout.beats) || 4;

    if (liveHead.beats !== beats)
    {
        liveHead.beat.replaceChildren (...Array.from ({ length: beats }, () => h ('i')));
        liveHead.beats = beats;
    }

    const known = lo.bpm > 0;
    [...liveHead.beat.children].forEach ((d, i) => { d.className = known && lo.running && i === lo.beat ? (i === 0 ? 'one' : 'on') : ''; });
    // No loop yet: a tapped tempo (the board's Tap switch, for the synced delays) shows here, marked as tapped.
    liveHead.tempo.textContent = known ? lo.bpm.toFixed (1) + ' BPM' : l.tap > 0 ? l.tap.toFixed (1) + ' BPM tap' : 'no tempo yet';
    liveHead.tempo.classList.toggle ('none', ! known && ! (l.tap > 0));
    liveHead.dot.className = 'dot ' + (GR.lost ? 'bad' : l.open || GR.demo ? 'ok' : 'warn');
    liveHead.dot.title = GR.lost ? 'No answer from the rig' : l.open ? 'Connected, audio running' : 'Connected, but the rig has no audio device open';

    GR.drawBye (l);
    if (liveHead.clock.textContent !== (l.clk || '')) liveHead.clock.textContent = l.clk || '';
    liveHead.inMute.hidden = ! l.inMute;
    liveHead.fohMute.hidden = ! l.fohMute;
    liveHead.hearRec.hidden = ! l.hear;
    liveHead.studio.hidden = ! (l.studio && l.studio.on);
    liveHead.howl.hidden = ! l.howl;
    const w = l.warn || { lv: 0 };
    liveHead.warn.hidden = ! w.lv;
    if (w.lv)
    {
        liveHead.warn.textContent = w.label;
        liveHead.warn.className = 'tag warn-chip ' + (w.lv === 2 ? 'bad' : 'warn');
        liveHead.warn.title = w.text;
    }
    liveHead.warnText = w.lv ? w.text : '';
    liveHead.warnLevel = w.lv || 0;

    // The battery: BAT and how full, amber at 20% or under, red at 10%; one pop-up each time it gets lower.
    const bt = l.bat;
    liveHead.bat.hidden = ! bt;
    if (bt)
    {
        const words = 'BAT ' + bt.pc + '%';
        if (liveHead.bat.textContent !== words) liveHead.bat.textContent = words;
        liveHead.bat.className = 'tag bat-chip' + (bt.lv === 2 ? ' warn-chip bad' : bt.lv === 1 ? ' warn-chip warn' : '');
        if (bt.lv > liveHead.batLevel)
            GR.toast (bt.lv === 2 ? 'Battery very low: about ' + bt.pc + '% (' + bt.v + ' V). Plug the mains in.' : 'Battery low: about ' + bt.pc + '% (' + bt.v + ' V).', bt.lv === 2, 8000);
    }
    liveHead.batLevel = bt ? bt.lv : 0;

    // Brightness: the chip says the set-up in use, and the board's own page darkens itself as far as the rig says
    // (a tablet or phone never does: it has its own brightness).
    const dm = l.dim;
    liveHead.dim.hidden = ! dm;
    if (dm && liveHead.dimWord !== dm.mode)
    {
        liveHead.dimWord = dm.mode;
        liveHead.dim.textContent = { day: 'Day', night: 'Night', saver: 'Saver' }[dm.mode] || dm.mode;
        liveHead.dim.className = 'tag dim-chip ' + dm.mode;
    }
    if (GR.dimCover) GR.dimCover.style.opacity = String (dm ? GR.clamp (1 - (dm.page || 100) / 100, 0, 0.9) : 0);

    followFeet (l.feet);
    drawPlayerBar (l);
    if (GR.strobe) GR.strobe.follow (l);
    if (GR.onLive) GR.onLive (l);
    GR.paintTiles();
}

// ---------------------------------------------------------------- a new build on the rig (Tom, 22 Dec 2026)
//
// After the rig is updated, a screen left open (the tablet app above all) still runs the page of the build before, and
// Tom tested an old screen without knowing. So the page remembers the build of the rig it first met and, when the rig
// says another one, loads itself afresh from the rig. Never under a finger, while a box is typed in or while a sheet
// (a question, a name) is open: it waits until the screen has been left alone for three seconds. The real rig only.
let pageBuild = null, buildOwed = false, lastTouch = 0;
window.addEventListener ('pointerdown', () => { lastTouch = performance.now(); }, true);
window.addEventListener ('pointerup', () => { lastTouch = performance.now(); }, true);
window.addEventListener ('keydown', () => { lastTouch = performance.now(); }, true);

function newBuildSeen (build)
{
    if (! build) return;
    if (pageBuild === null) pageBuild = build;
    else if (build !== pageBuild) buildOwed = true;
}

function reloadIfNewBuild()
{
    if (! buildOwed || backend !== real) return;
    const a = document.activeElement, typing = a && (a.tagName === 'TEXTAREA' || (a.tagName === 'INPUT' && a.type !== 'range' && a.type !== 'checkbox'));
    if (GR.dragging > 0 || typing || GR.sheetStack.length || performance.now() - lastTouch < 3000) return;
    buildOwed = false;
    location.reload();
}

let failures = 0;

async function loop()
{
    try
    {
        const changed = await backend.tick();
        reloadIfNewBuild();

        if (failures > 0 || GR.lost) { failures = 0; GR.lost = false; banner(); }
        if (GR.state) splashDone();
        if (changed) GR.render();
        else if (GR.state) liveTick();
    }
    catch (e)
    {
        if (failures === 0) console.warn ('GigRig remote:', e);
        if (++failures >= 6 && ! GR.lost) { GR.lost = true; banner(); splashDone (true); if (GR.live) liveTick(); }
    }

    // The news ten times a second or so; twice as often while a Fast live picture is on the screen (remote/eq-curve.js).
    setTimeout (loop, document.hidden ? 1000 : performance.now() < (GR.liveQuickUntil || 0) ? 60 : GR.demo ? 80 : 120);
}

// The loading screen (index.html's #splash, 27 Dec 2026): taken away once the rig has answered, after a second and a half
// at least so it never just flickers (Tom: better a moment longer), or at once when no rig answers (the banner says so).
// The one-file demo, which tools take pictures of, never shows it.
// Under the name, small, what loaded (Tom, 27 Dec 2026): the build, the interface and the song, the same words as the board
// screen's cover (info_lines in linux/board-cover.py: keep the two in step), shown for a moment before the screen fades.
let splashInfoAt = 0;
function splashInfo (s)
{
    const one = document.getElementById ('splash-1'), two = document.getElementById ('splash-2');
    if (! one || ! two || ! s || splashInfoAt) return;
    const rig = s.rig || {};
    let first = s.build && ! s.demo ? 'Build ' + s.build : s.demo ? 'Demo' : '';
    let second = 'Looking for the interface';
    if (rig.open)
    {
        first += (first ? ' \u00b7 ' : '') + String (rig.device || '').split (',')[0].trim ().slice (0, 32) + ' \u00b7 ' + (Number (rig.rate) || 0) / 1000 + 'k / ' + (rig.buffer || 0);
        const song = ((s.songs || [])[s.current] || {}).name || '';
        second = song ? 'Song: ' + song.slice (0, 40) : 'Ready';
    }
    one.textContent = first;
    two.textContent = second;
    splashInfoAt = performance.now();
}

function splashDone (now)
{
    const s = document.getElementById ('splash');
    if (! s || s.classList.contains ('gone')) return;
    if (! now) splashInfo (GR.state);
    const wait = now || window.GIGRIG_DEMO_ONLY ? 0 : Math.max (1500 - performance.now(), splashInfoAt + 1200 - performance.now());
    if (wait > 0) { setTimeout (() => splashDone (true), wait); return; }
    s.classList.add ('gone');
    setTimeout (() => s.remove(), 600);
}

let demoSince = 0;
function banner()
{
    const b = document.getElementById ('banner');
    if (! b) return;
    // The DEMO banner goes after 7 seconds (Tom, 21 Dec 2026: it only takes that long to read); the DEMO chip in the top bar stays.
    const demoLine = GR.offline && performance.now() - demoSince < 7000;
    b.hidden = ! (GR.lost || demoLine);
    b.classList.toggle ('demo-banner', !! demoLine && ! GR.lost);
    b.textContent = demoLine && ! GR.lost ? 'DEMO: the rig is not connected. Nothing here changes the rig. The real rig opens by itself once this device finds it.'
                  : GR.lost ? 'No answer from the rig. This screen is showing what it last heard. Check that this device is on the rig\'s Wi-Fi; it will carry on by itself.' : '';
}

// ---------------------------------------------------------------- the tablet app (20 Dec 2026, docs/tablet-app.md)
//
// Installed from Chrome as an app (over the rig's https address, linux/rig-https.sh) it opens with no browser bar.
// sw.js keeps a copy of the page only for one thing: opening the DEMO when the rig can not be reached (Tom's ask, to show
// friends). Then GIGRIG_OFFLINE is set, a banner says DEMO on every screen and the rig is asked for every three seconds;
// the moment it answers, the page loads afresh from the rig. Never on the board's own screen or over plain http.
function tabletApp()
{
    if (GR.board || window.GIGRIG_DEMO_ONLY) return;

    if (location.protocol === 'https:' && 'serviceWorker' in navigator)
        navigator.serviceWorker.register ('sw.js').catch ((e) => console.warn ('GigRig remote: no app helper', e));

    if (GR.offline)
    {
        demoSince = performance.now();
        setTimeout (banner, 7100);
        const look = () => fetch ('api/live', { cache: 'no-store' }).then ((r) => { if (r.ok) location.reload(); else setTimeout (look, 3000); },
                                                                       () => setTimeout (look, 3000));
        setTimeout (look, 3000);
    }

    // In Chrome itself (not installed): the first touch anywhere asks for full screen, and again after leaving it. Chrome
    // only allows full screen after a touch, so a page can never take it the moment it opens.
    const installed = window.matchMedia ('(display-mode: fullscreen), (display-mode: standalone)').matches;
    if (! installed && document.fullscreenEnabled)
        window.addEventListener ('pointerup', (ev) =>
        {
            if (ev.pointerType !== 'touch' || document.fullscreenElement) return;
            document.documentElement.requestFullscreen ({ navigationUI: 'hide' }).catch (() => {});
        }, true);
}

GR.start = () =>
{
    // The tablet app with no rig to reach opens the demo (sw.js, tabletApp below).
    GR.offline = !! (window.GIGRIG_OFFLINE && window.GIGRIG_DEMO && ! window.GIGRIG_DEMO_ONLY);
    GR.demo = !! (window.GIGRIG_DEMO && (window.GIGRIG_DEMO_ONLY || GR.offline || location.hash === '#demo'));

    // The board's own screen opens the page as http://127.0.0.1:8080/?board (linux/board-screen.sh): always the side
    // buttons, no text picking up under a finger, no long-press menu.
    GR.board = !! window.GIGRIG_BOARD || /[?&]board\b/.test (location.search);
    if (GR.board)
    {
        document.documentElement.classList.add ('board-screen');
        window.addEventListener ('contextmenu', (ev) => ev.preventDefault());

        // Brightness (docs/brightness.md): a black sheet over the whole page that lets every touch through, and a touch
        // anywhere lights a dimmed screen up for a while (the rig counts the seconds; asked at most once a second).
        GR.dimCover = h ('div', { class: 'dim-cover', 'aria-hidden': 'true' });
        document.body.append (GR.dimCover);
        let wokeAt = 0;
        window.addEventListener ('pointerdown', () =>
        {
            const dm = GR.live && GR.live.dim;
            if (! dm || ! dm.wake || Date.now() - wokeAt < 1000) return;
            wokeAt = Date.now();
            GR.sendQuiet ({ op: 'bright.wake' });
        }, true);

        // The arrow: the Newhaven's touch moves the pointer like a mouse, so it would be left where the last finger was.
        // Hidden three seconds after the last move; any move (a finger or a real mouse) shows it again.
        let arrowTimer = 0;
        const arrowSoon = () =>
        {
            document.documentElement.classList.remove ('no-pointer');
            clearTimeout (arrowTimer);
            arrowTimer = setTimeout (() => document.documentElement.classList.add ('no-pointer'), 3000);
        };
        window.addEventListener ('pointermove', arrowSoon, true);
        window.addEventListener ('pointerdown', arrowSoon, true);
        arrowSoon();
    }

    if (GR.demo)
    {
        GR.demoRig = GR.makeDemoRig (window.GIGRIG_DEMO);
        backend = demoBackend;
    }

    // Landscape on a screen of tablet size or more (the board's 8 inch screen, a tablet on its side, a laptop): the screens'
    // buttons go down the left edge as big coloured tiles and each screen is laid out to fit without scrolling where it can.
    const railNow = () => GR.board || window.matchMedia ('(orientation: landscape) and (min-width: 900px) and (min-height: 521px)').matches;
    const setRail = () =>
    {
        const on = railNow();
        if (on === document.documentElement.classList.contains ('rail')) return;
        document.documentElement.classList.toggle ('rail', on);
        GR.render();
    };
    document.documentElement.classList.toggle ('rail', railNow());
    window.addEventListener ('resize', setRail);

    GR.ui.tab = GR.recall ('tab', 'looper');
    if (GR.board && GR.ui.tab === 'book') GR.ui.tab = 'looper';      // the songbook is for the tablet and phone, not the board's own screen
    if (! tabs.some ((t) => t.id === GR.ui.tab)) GR.ui.tab = 'looper';
    // Never start on the Switches screen: there the feet only pick a switch, and a screen that came back there after
    // a restart would leave the board's switches doing nothing on stage (12 Dec 2026).
    if (GR.ui.tab === 'switches') GR.ui.tab = 'looper';
    if (window.GIGRIG_DEMO_ONLY) { const s = document.getElementById ('splash'); if (s) s.remove(); }
    frame();
    banner();
    tabletApp();
    GR.watchScrolling (document.getElementById ('main'));
    document.getElementById ('main').append (h ('p', { class: 'hint pad', text: 'Asking the rig…' }));
    setInterval (askPicking, 1000);
    loop();
};

// The demo's board preview (tools/remote_demo.py board) has a pretend Adjust knob beside the screen, which sends its turns here.
window.addEventListener ('message', (ev) =>
{
    if (! GR.demo || ! ev.data || typeof ev.data !== 'object') return;
    if (ev.data.adjust) GR.adjustBy (ev.data.adjust);
    if (ev.data.push) { GR.adj.fine = ! GR.adj.fine; GR.showAdjust(); }
});

window.addEventListener ('hashchange', () => { if (window.GIGRIG_DEMO && ! window.GIGRIG_DEMO_ONLY) location.reload(); });

// ---------------------------------------------------------------- the pedal: the RC-600's switches or the board's
//
// The rig numbers its switches as Pedal.h does: 0 to 8 the RC-600's switches 1 to 9, 9 CTL3, 10 CTL4, and
// (2 Dec 2026) 11 to 16 the board's own: SW 8 tuner, SW 9 tap, FX B to E. The board's other switches stand on
// the RC-600's numbers, so a song is the same from either pedal; only the pictures differ. Board view shows the
// three rows as they sit on the board, back row (FX) at the top of the screen and the tracks nearest Tom.

/** Board switch (0 = SW 1) to pedal switch: Pedal.cpp boardTable. Keep the two the same. */
GR.boardTable = [0, 1, 2, 3, 4, 5, 9, 11, 12, 6, 7, 8, 10, 13, 14, 15, 16, 17];      // board SW 1 to 18 (src/Pedal.cpp)
const boardJobs = ['1', '2', '3', '4', '5', '6', 'Bass', 'Tuner', 'Tap', 'Bank', 'Undo', 'All', 'FX A', 'FX B', 'FX C', 'FX D', 'FX E', 'Page'];
// Where PAGE (SW 18, 2 Dec 2026) sits in the top row: Tom's call, 'left' until he says (design doc, Control).
GR.pageAt = 'left';

/** True while an RC-600 is plugged in (state rig.pedal). Tom, 14 Dec 2026: the new rig is never gigged with the RC-600, so
 *  without one the pages draw the board and offer no RC-600 choice (docs/handover.md, "The RC-600 is hidden"). */
GR.rc600Here = () => !! (GR.state && GR.state.rig && GR.state.rig.pedal);

/** True to draw the board's three rows: always with no RC-600 plugged in; else the choice on the Switches screen, else the
 *  board when its controller has been heard. */
GR.boardView = () =>
{
    if (! GR.rc600Here()) return true;
    const chosen = GR.ui.pedalView !== undefined ? GR.ui.pedalView : GR.recall ('pedalView', null);
    return chosen === 'board' || (chosen !== 'rc600' && !! (GR.state && GR.state.board));
};

/** The rows of pedal switches to draw, top of the screen first. */
GR.padRows = () => GR.boardView()
    ? [GR.pageAt === 'left' ? [17, 12, 13, 14, 15, 16] : GR.pageAt === 'middle' ? [12, 13, 17, 14, 15, 16] : [12, 13, 14, 15, 16, 17],
       [6, 7, 8, 9, 10, 11], [0, 1, 2, 3, 4, 5]].map ((row) => row.map ((b) => GR.boardTable[b]))
    : [[0, 1, 2, 3, 4, 5, 6, 7, 8], [9, 10]];

/** Every switch in the order the pages step through them. */
GR.padOrder = () => GR.boardView() ? GR.boardTable.filter ((sw) => sw !== 17) : [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10];     // PAGE has no job to set

/** The small number or word in a pad's corner: "3", "CTL3"; on the board "SW 10". */
GR.padNumber = (sw) =>
{
    if (GR.boardView()) { const b = GR.boardTable.indexOf (sw); return b < 0 ? '' : 'SW ' + (b + 1); }
    return sw < 9 ? String (sw + 1) : sw === 9 ? 'CTL3' : sw === 10 ? 'CTL4' : '';
};

/** A switch's name on a page head: "SW3", "CTL4"; on the board "SW10 Bank", "SW14 FX B". */
GR.padName = (sw) =>
{
    if (GR.boardView()) { const b = GR.boardTable.indexOf (sw); return b < 0 ? '' : 'SW' + (b + 1) + (b >= 6 ? ' ' + boardJobs[b] : ''); }
    return sw < 9 ? 'SW' + (sw + 1) : sw === 9 ? 'CTL3' : sw === 10 ? 'CTL4' : (GR.state.switches[sw] || {}).name || '';
};

/** The link source number for a press of a switch in a bank (Looper.h, linkSourceForSwitch). */
GR.switchSource = (bank, sw) => sw < 9 ? 13 + bank * 9 + sw : sw < 11 ? 42 + (sw - 9) : 200 + (sw - 11);

/** The switch a link source number is a press of, or -1 (any bank for CTL3, CTL4 and the board's own). */
GR.sourceSwitch = (src) => src >= 13 && src <= 30 ? (src - 13) % 9 : src === 42 || src === 43 ? src - 33 : src >= 200 && src <= 206 ? src - 189 : -1;

/** The RC-600 / Board choice for the switch pages: only while an RC-600 is plugged in. */
GR.pedalViewChips = () => ! GR.rc600Here() ? null : GR.chips ([{ id: 'rc600', label: 'RC-600' }, { id: 'board', label: 'Board' }], GR.boardView() ? 'board' : 'rc600',
    (v) => { GR.ui.pedalView = v; GR.remember ('pedalView', v); GR.render(); });

/** The pads of a switch page, in rows, from a tile function. With look true (the Looper and Switches screens) the board's
 *  switches are drawn as the board has them (GR.boardLook). */
GR.padGrid = (tile, look) =>
{
    // Drawn at the size it was last fitted to (GR.boardScr), so a screen drawn again never shows the plate's starting size for a
    // moment before GR.fitBoardLook catches up (Tom, 27 Dec 2026: the switches grew and shrank at every looper change).
    if (look && GR.boardView()) return h ('div', { class: 'pad-rows board bl-plate', style: GR.boardScr ? { '--scr': GR.boardScr + 'px' } : null },
        GR.padRows().map ((row) => h ('div', { class: 'bl-row' }, row.map ((sw) => GR.boardLook (tile (sw), sw)))));
    return h ('div', { class: 'pad-rows' + (GR.boardView() ? ' board' : '') },
        GR.padRows().map ((row, i) => h ('div', { class: 'pads' + (GR.boardView() ? ' brow n' + row.length : i ? ' ctl' : '') }, row.map (tile))));
};

/** The board look (Tom, 26 Dec 2026; docs/remote.md, "The board look"): a pad made into one switch of the board, its small
 *  screen in a black bezel, the engraved SW number under it and the footswitch under that, all one thing to tap. The small
 *  screen shows the very tile the board's controller is sent (live `tiles`, drawn by the rig: GR.paintTiles); until one
 *  comes (the demo, an older rig) the pad's own words stand in. The pad keeps its handlers and its state classes, which the
 *  screens set on it as before; only its children move: the number to the label (a Switches tag is left out), the purple words
 *  under a Switches tile to the caption, the rest into the screen. */
GR.boardLook = (pad, sw) =>
{
    const win = h ('div', { class: 'bl-win' }, h ('img', { class: 'bl-tile', 'data-tile': sw, alt: '', draggable: 'false' }));
    const cap = pad.classList.contains ('build') ? h ('div', { class: 'bl-cap' }) : null;
    [...pad.childNodes].forEach ((c) =>
    {
        const k = c.classList ? c.classList : { contains: () => false };
        if (k.contains ('pad-tag')) return;          // Tom, 26 Dec 2026: the number alone; the small screen already says what the switch does
        if (k.contains ('pad-n')) { pad.title = c.textContent; return; }    // Tom, 27 Dec 2026: no SW number either, the room goes to the screens
        else if (cap && k.contains ('pad-fx')) cap.append (c);
        else win.append (c);
    });
    pad.append (win, cap || '', h ('i', { class: 'bl-foot' }));
    GR.paintTile (win.querySelector ('img.bl-tile'), (GR.live && ! GR.demo && GR.live.tiles) || []);
    return pad;
};

/** Puts each switch's tile picture on the board look's small screens, both halves of a flash in turn. Each picture is
 *  fetched from the rig ONCE and kept here (GR.tileHeld, address -> picture in memory): a screen drawn again, a flash's
 *  other half or a second screen showing the same switch costs no trip to the rig. Tom, 27 Dec 2026: on the phone every
 *  flash and every redraw went back to the rig for its pictures, and the looper presses waited up to ten seconds behind
 *  them. Called on every live tick and on a short clock for the flashing; cheap when nothing changed. */
GR.tileHeld = new Map();
GR.tilePicture = (src) =>
{
    const held = GR.tileHeld.get (src);
    if (held) return held.url;                       // null while it is on its way
    GR.tileHeld.set (src, { url: null });
    fetch (src).then ((r) => r.ok ? r.blob() : Promise.reject())
        .then ((b) => { GR.tileHeld.get (src).url = URL.createObjectURL (b); GR.paintTiles(); })
        .catch (() => { GR.tileHeld.delete (src); });          // asked again at its next tick
    return null;
};

/** One small screen: its picture from the ones already held, or asked for. Works on a screen not yet on the page too, so a
 *  screen drawn again shows its picture from the first frame. Returns the addresses it wants kept. */
GR.paintTile = (img, words) =>
{
    const sw = +img.dataset.tile, word = words[sw] || '', win = img.parentElement;
    if (! word) { win.classList.remove ('tiled'); return []; }
    const [key, flash] = word.split ('~');
    const base = '/api/tile?sw=' + sw + '&k=' + key + '&f=';
    const halves = (flash ? [0, 1] : [0]).map ((f) => base + f);
    halves.forEach (GR.tilePicture);                 // both halves fetched before the flash needs them
    const half = flash ? Math.floor (Date.now() / (10 * +flash)) % 2 : 0;
    const url = GR.tilePicture (base + half) || GR.tilePicture (base + 0);
    if (! url) return halves;                        // the old picture stays up until the new one is here
    if (img.getAttribute ('src') !== url) img.src = url;
    win.classList.add ('tiled');
    return halves;
};

GR.paintTiles = () =>
{
    const words = (GR.live && ! GR.demo && GR.live.tiles) || [];
    const wanted = new Set();
    document.querySelectorAll ('img.bl-tile').forEach ((img) => GR.paintTile (img, words).forEach ((src) => wanted.add (src)));

    // Pictures no switch shows any more are let go (only while a board look is on screen, so a quick visit elsewhere keeps them).
    if (wanted.size)
    {
        const shown = new Set ([...document.querySelectorAll ('img.bl-tile')].map ((i) => i.getAttribute ('src')));
        GR.tileHeld.forEach ((held, src) =>
        {
            if (wanted.has (src) || ! held.url || shown.has (held.url)) return;
            URL.revokeObjectURL (held.url);
            GR.tileHeld.delete (src);
        });
    }
};

/** Sizes the board look to the room it has: the small screens as big as the width allows, and small enough that the three
 *  rows fit above the bottom of the screen (or the tabs along it), as the mock-ups Tom approved on 26 Dec 2026. */
GR.fitBoardLook = () =>
{
    const plate = document.querySelector ('.bl-plate');
    if (! plate) return;
    const box = plate.getBoundingClientRect(), tabs = document.querySelector ('.tabs');
    // Where the plate's top is with the screen scrolled to its start: the plate's top on screen moves up as the page scrolls,
    // and sized from that the switches grew with every scroll down and made the page longer still (Tom, 1 Jan 2027, a phone
    // on its side: they grew when he scrolled past the bottom).
    const main = plate.closest ('main'), top = box.top + (main ? main.scrollTop : 0);
    // The bottom of the page itself: the tabs along the bottom, or the player bar, which shortens #main while a soundcheck or
    // the master player is open (sweep, 1 Jan 2027: the third row sat under the bar).
    const tb = tabs ? tabs.getBoundingClientRect() : null;
    const mb = main ? main.getBoundingClientRect().bottom : 0;
    const bottom = mb > top + 40 ? mb : tb && tb.top > top + 40 ? tb.top : window.innerHeight;
    const sig = [box.width, top, bottom].map (Math.round).join (',');
    if (plate.dataset.fit === sig) return;
    plate.dataset.fit = sig;
    const caps = !! plate.querySelector ('.bl-cap');
    // A screen's bottom padding past the rail's 12 (a phone's is 24): left out, the third row ran 10 px under the player bar on a phone on its side.
    const scrn = plate.closest ('.screen'), padMore = scrn ? Math.max (0, parseFloat (getComputedStyle (scrn).paddingBottom) - 12) : 0;
    const room = bottom - top - 10 - padMore - 2 * 8 - 2 * 10;        // the plate's own padding and the gaps between the rows
    const scr = Math.max (40, Math.floor (Math.min ((box.width - 12) / 6 * .8, room / 3 / (caps ? 1.66 : 1.46))));
    plate.style.setProperty ('--scr', scr + 'px');
    GR.boardScr = scr;
};

setInterval (() => { if (document.querySelector ('img.bl-tile')) { GR.paintTiles(); GR.fitBoardLook(); } }, 60);

/** What the board's SW 8, SW 9 and SW 18 do when nothing else is on them (MainComponent): "Tuner", "Tap", "Page"; else ''. */
GR.ownJob = (sw) => sw === 11 ? 'Tuner' : sw === 12 ? 'Tap' : sw === 17 ? 'Page' : sw === 9 && GR.bassSwitchOn() ? 'Bass' : '';
/** SW 7 (CTL3) is the BASS switch in every song while this is on (BassSwitch.h). */
GR.bassSwitchOn = () => !! (GR.state && GR.state.bass && GR.state.bass.on);

/** Looper off (Tom, 3 Dec 2026, band gigs; docs/songs.md "Looper off"): the loaded song has no looper, and every switch
 *  is free for the effects. Saved in the song (its "use looper = no" line) the moment it is changed. */
GR.looperOff = () => !! GR.state.looperOff;

/** Turns the looper off or on for the loaded song. Off asks first: it clears every loop. */
GR.setLooper = (on) =>
{
    const name = (GR.state.songs[GR.state.current] || {}).name || 'this song';
    const doIt = async () => { const r = await GR.send ({ op: 'song.looper', on }); if (r.ok) GR.render(); };
    if (on) return doIt();
    GR.ask ('Turn the looper off for "' + name + '"? Every loop is cleared, and every switch is free for the effects. This is saved in the song.', 'Looper off', doIt, { danger: true });
};

/** What the Looper and Build screens show while the looper is off. */
GR.looperOffCard = (more) => h ('section', { class: 'card looper-off' },
    h ('div', { class: 'card-title' }, h ('small', { text: (GR.state.songs[GR.state.current] || {}).name || '' }), h ('h2', { text: 'Looper off' })),
    h ('p', { class: 'hint', text: 'No loops in this song. Every switch is free for the effects (Switches screen).' + (more ? ' ' + more : '') }),
    h ('div', { class: 'row wrap' },
        h ('button', { class: 'btn primary', onclick: () => GR.setLooper (true) }, 'Looper on'),
        h ('button', { class: 'btn', onclick: () => GR.openSwitches() }, 'Switches ›')));

/** PAGE (board SW 18) on the Switches screen: nothing can be put on it, so it is a plain tile saying what it does. */
GR.pageTile = () => h ('div', { class: 'pad build page-pad', 'data-foot': 17 },
    h ('span', { class: 'pad-n', text: GR.padNumber (17) }),
    h ('span', { class: 'pad-fn', text: 'Page' }),
    h ('span', { class: 'pad-fx', text: 'Hold + D/E: song' }));

