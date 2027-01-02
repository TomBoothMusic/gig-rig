/* The remote screen: Looper, Songs, Effects, Mixer and Rig (docs/remote.md). The builder is builder.js. */
'use strict';

(() =>
{
const h = GR.h;

// ---------------------------------------------------------------- what a switch does, in words

const shortWords = {
    'nothing': '',
    'record play': 'Rec / Play', 'record play, hold undo': 'Rec / Play', 'record play, hold undo, double stop': 'Rec / Play',
    'record play, hold undo or clear, double stop': 'Rec / Play',
    'play stop': 'Play / Stop', 'play stop, hold undo': 'Play / Stop', 'play stop, hold undo or clear': 'Play / Stop',
    'stop': 'Stop', 'stop, hold clear': 'Stop', 'stop, double clear': 'Stop', 'clear': 'Clear', 'undo redo': 'Undo',
    'all start stop': 'All start / stop', 'all start stop, hold clear all': 'All start / stop', 'all start stop, double clear all': 'All start / stop',
    'clear all': 'Clear all', 'bank': 'Bank',
};

/** An RC-600 function number as { track (0-5, -1 = current, null = none), fn (an entry of state.functions), short, long }. */
GR.describe = (code) =>
{
    const fns = GR.state.functions;
    let index = -2, track = null;

    if (code >= 1 && code <= 182)
    {
        const current = code >= 157;
        index = current ? code - 157 : (code - 1) % 26;
        track = current ? -1 : Math.floor ((code - 1) / 26);
        if (index === 8) index = 7;
        if (index === 10) index = 9;
    }
    else if (code >= 217 && code <= 222)   { index = 26; track = code - 217; }
    else if (code === 194)                 code = 193;

    const fn = code <= 0 ? fns[0] : fns.find ((f) => index >= 0 ? f.index === index : (f.index < 0 && f.code === code && f.words !== 'nothing'));

    if (! fn)
        return { track: null, fn: null, short: 'RC ' + code, long: 'RC-600 function ' + code + ' (this looper does not copy it)' };

    const who = track === null ? '' : track < 0 ? 'Current track' : 'Track ' + (track + 1);
    return { track, fn, short: shortWords[fn.words] !== undefined ? shortWords[fn.words] : fn.label, who,
             long: (who ? who + ': ' : '') + fn.label };
};

/** The number for a choice on a track, the same sum as layout::codeFor in the rig. */
GR.codeFor = (fn, track) =>
{
    if (fn.index < 0)       return fn.code;
    if (fn.index === 26)    return track >= 0 ? 217 + track : 162;
    return track >= 0 ? track * 26 + fn.index + 1 : 157 + fn.index;
};

/** The looper's inputs for a track: Tom's own five, every other mixer input (named as its channel strip is now: "Bianca
 *  vocal"), and any socket the track holds that no channel of this act is on (by its In name, "gone": it records silence).
 *  Since 14 Dec 2026 a track can hold any socket by its number (bit 1 << (8 + socket - 1), src/Looper.h). */
GR.loopSources = (inputs) =>
{
    const known = GR.state.sources || [];
    const all = known.slice();
    for (let k = 0; k < 16; ++k)
    {
        const bit = 1 << (8 + k);
        if ((inputs & bit) && ! known.some ((s) => s.bit === bit))
            all.push ({ bit, name: 'socket ' + (k + 1), label: GR.inName (k + 1), socket: k + 1, gone: true });
    }
    return all;
};
/** What a source is called on the screens. */
GR.sourceLabel = (s) => s.label || (s.name.charAt (0).toUpperCase() + s.name.slice (1));

GR.sourceNames = (inputs) =>
{
    const names = GR.loopSources (inputs).filter ((s) => inputs & s.bit).map ((s) => s.label || s.name);
    return names.length ? names.join (' + ') : 'nothing';
};

/** What the screens call the rig's input socket n (counted from 1, as the state gives every socket): the interface's own number,
 *  "In 1" for its first input, whichever of the rig's sockets that feeds (src/InputPatch.h, 12 Dec 2026: on the Scarlett the
 *  electric's socket 8 is its In 1). Every place that names an input socket goes through here. */
GR.inName = (n) => ((GR.state && GR.state.rig && GR.state.rig.ins) || [])[n - 1] || ('In ' + n);
/** The rig's sockets 1 to count as { id, label } for a list, in the interface's own order (In 1, In 2 ...). The id is the rig's socket. */
GR.inChoices = (count) =>
{
    const order = ((GR.state && GR.state.rig && GR.state.rig.inOrder) || []).filter ((n) => n <= count);
    return (order.length === count ? order : Array.from ({ length: count }, (x, i) => i + 1)).map ((n) => ({ id: n, label: GR.inName (n) }));
};

/** How many loops side by side a track keeps: one for each socket it listens to. */
GR.lanesFor = (inputs) => new Set (GR.loopSources (inputs).filter ((s) => inputs & s.bit).map ((s) => s.socket)).size;

const stateWords = ['Empty', 'Waiting', 'Recording', 'Finishing', 'Playing', 'Overdubbing', 'Stopping', 'Stopped'];
const stateClass = ['empty', 'armed', 'rec', 'rec', 'play', 'dub', 'stopping', 'stopped'];

// ---------------------------------------------------------------- Looper

// The purple words under a switch saying what the effects do with it (Tom, 14 Dec 2026: too small to read on the board's
// screen). Near the size of the white looper words; only a long text steps down a size or two, so it still fits the tile.
GR.fxTextSize = (text) => text.length > 44 ? ' longer' : text.length > 26 ? ' long' : '';

GR.screens.looper = (root) =>
{
    root.classList.add ('strip-fit');       // the scroll strip only while the page scrolls (GR.fitStrip)
    // Looper off: no tracks, and the switches show only what the effects (and the board's own jobs) do with them.
    const s = GR.state, lay = GR.looperOff() ? { tracks: [], banks: [[], []], links: [] } : s.layout;
    const tiles = [], pads = [];

    const trackGrid = h ('div', { class: 'tracks' }, lay.tracks.map ((t, i) =>
    {
        const bar = h ('i');
        const stateEl = h ('span', { class: 'tk-state' });
        const len = h ('span', { class: 'tk-len' });
        const badge = h ('span', { class: 'tk-badge' });
        const el = h ('div', { class: 'track' },
            h ('div', { class: 'tk-top' }, h ('b', { text: String (i + 1) }), h ('span', { class: 'tk-src', text: GR.sourceNames (t.inputs) })),
            stateEl,
            h ('div', { class: 'tk-bar' }, bar),
            h ('div', { class: 'tk-foot' }, len, badge));
        tiles.push ({ el, bar, stateEl, len, badge });
        return el;
    }));

    const bankLabel = h ('span', { class: 'bank-now' });

    const pad = (sw) =>
    {
        const fnEl = h ('span', { class: 'pad-fn' });
        const whoEl = h ('span', { class: 'pad-who' });
        const use = s.switches[sw] && s.switches[sw].effects;
        const el = h ('button', { class: 'pad' + (GR.switchHeld (sw) ? ' down' : ''), 'data-sw': sw, 'data-foot': sw,
                                  onpointerdown: (ev) => GR.switchDown (ev, sw), oncontextmenu: (ev) => ev.preventDefault() },
            h ('span', { class: 'pad-n', text: GR.padNumber (sw) }),
            whoEl, fnEl,
            use ? h ('span', { class: 'pad-fx' + GR.fxTextSize (use), text: use }) : null);
        pads[sw] = { el, fnEl, whoEl, was: null };
        return el;
    };

    root.append (
        s.rig.warnings.length && ! GR.demo ? h ('div', { class: 'note warn', text: s.rig.warnings[0] }) : null,
        s.layoutTried && ! GR.looperOff() ? h ('div', { class: 'note', text: 'Layout on trial, not saved (Build screen).' }) : null,
        h ('div', { class: 'looper-grid' },
            GR.looperOff() ? GR.looperOffCard() : h ('section', { class: 'looper-tracks' }, trackGrid),
            h ('section', { class: 'looper-pads' },
                h ('div', { class: 'pad-head' },
                    h ('span', {}, 'Switches, ', bankLabel),
                    GR.looperOff() ? null : h ('button', { class: 'btn tiny danger-ghost', onclick: () => GR.ask ('Clear every loop on every track? This cannot be undone.', 'Clear all loops',
                        () => GR.send ({ op: 'looper.clearAll' }), { danger: true }) }, 'Clear all loops')),
                GR.padGrid (pad, true))));

    const linksFor = (bank, sw) =>
    {
        const src = GR.switchSource (bank, sw);
        return lay.links.filter ((l) => l.src === src && GR.linkKnown (l.tgt));
    };

    GR.onLive = (l) =>
    {
        const lo = l.looper;
        bankLabel.textContent = 'bank ' + (lo.bank + 1);

        lo.tracks.forEach ((t, i) =>
        {
            const tile = tiles[i];
            if (! tile) return;
            tile.el.className = 'track ' + stateClass[t.s] + (i === lo.cur ? ' cur' : '') + (t.u ? ' undone' : '');
            tile.stateEl.textContent = stateWords[t.s];
            const whole = t.s === 2 || t.s === 3 || t.s === 1;
            tile.bar.style.width = (whole ? 100 : t.a ? GR.clamp (t.pos, 0, 1) * 100 : 0) + '%';
            tile.len.textContent = t.s === 2 || t.s === 3 ? t.pos.toFixed (1) + ' s' : ! t.a ? '' : t.bars > 0 ? (Math.round (t.bars * 100) / 100) + (t.bars === 1 ? ' bar' : ' bars') : t.sec.toFixed (1) + ' s';
            tile.badge.textContent = t.u ? 'UNDONE' : t.d ? 'layers' : t.l > 1 ? t.l + ' lanes' : '';
        });

        pads.forEach ((p, sw) =>
        {
            const code = sw < 9 ? (lay.banks[lo.bank] || [])[sw] || 0 : 0;
            // The Tap pad shows what has been tapped (Tom, 7 Dec 2026: the pad did its job and showed nothing).
            const tapped = GR.ownJob (sw) === 'Tap' && l.tap > 0 ? l.tap.toFixed (1) : '';
            const key = lo.bank + ':' + code + ':' + tapped;
            const d = GR.describe (code);
            const extra = linksFor (lo.bank, sw);

            if (p.was !== key)
            {
                p.was = key;
                p.whoEl.textContent = d.track === null ? '' : d.track < 0 ? 'Current' : 'Track ' + (d.track + 1);
                // A link's target reads "T2 Play/Stop" or "All": the first word is the track, the rest what it does.
                const first = extra.length ? GR.linkTarget (extra[0].tgt) : '';
                const gap = first.indexOf (' ');
                p.fnEl.textContent = d.short || (gap > 0 ? first.slice (gap + 1) : first) || GR.ownJob (sw);
                if (! d.short && extra.length) p.whoEl.textContent = gap > 0 ? first.slice (0, gap).replace (/^T/, 'Track ').replace ('Cur', 'Current') : '';
                if (extra.length && d.short) p.fnEl.textContent += ' +' + extra.length;
                if (tapped && ! d.short && ! extra.length && ! (s.switches[sw] || {}).effects) p.fnEl.textContent = 'Tap ' + tapped;
            }

            const t = d.track === null ? null : lo.tracks[d.track < 0 ? lo.cur : d.track];
            const want = 'pad' + (t ? ' ' + stateClass[t.s] : '') + (p.el.classList.contains ('down') ? ' down' : '') + (p.el.classList.contains ('foot') ? ' foot' : '')
                         + (p.el.classList.contains ('stepped') ? ' stepped' : '') + (! d.short && ! extra.length && ! (s.switches[sw] || {}).effects && ! GR.ownJob (sw) ? ' idle' : '');
            if (p.el.className !== want) p.el.className = want;
        });
    };
};

// ---------------------------------------------------------------- Songs

GR.screens.songs = (root) =>
{
    const s = GR.state, cur = s.songs[s.current];
    const filter = GR.ui.songFilter.toLowerCase();

    const load = (i) =>
    {
        const busy = GR.live && GR.live.looper.tracks.some ((t) => t.a || t.s !== 0);
        // Loops going (playing, overdubbing, stopping): the song waits for the longest loop's end (SongBook::choose), nothing is lost.
        const going = GR.live && GR.live.looper.tracks.some ((t) => t.s >= 4 && t.s <= 6);
        const go = () => GR.send ({ op: 'song.load', index: i });
        if (going) go();
        else if (busy) GR.ask ('Load "' + s.songs[i].name + '"? The loops you have now are cleared.', 'Load it', go, { danger: true });
        else go();
    };

    const newSong = () =>
    {
        let name = '', program = 0;
        GR.openSheet ({ small: true, title: 'New song', build: (close) => [
            h ('label', { class: 'field' }, 'Name', h ('input', { type: 'text', value: name, oninput: (ev) => { name = ev.target.value; } })),
            h ('label', { class: 'field' }, 'PC (0 = none)', h ('input', { type: 'number', min: 0, max: 128, value: String (program), oninput: (ev) => { program = Number (ev.target.value) || 0; } })),
            h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: close }, 'Cancel'),
                h ('button', { class: 'btn primary', onclick: async () => { if (! name.trim()) return GR.toast ('Name it first.', true); const r = await GR.send ({ op: 'song.new', name: name.trim(), program }); if (r.ok) close(); } }, 'Add')),
        ] });
    };

    root.append (
        // The Loaded card as one line (Trial S3): the name with its status line under it at the left, the four buttons beside it;
        // the status is one line, a tap on it shows the whole sentence. Narrow screens: the buttons under the name, two a row on a phone.
        h ('section', { class: 'card now now-one' },
            h ('div', { class: 'now-line' },
                h ('div', { class: 'now-left' },
                    h ('div', { class: 'card-title now-name' }, h ('small', { text: 'Loaded' }), h ('h2', { text: cur ? cur.name : 'No song' })),
                    h ('p', { class: 'hint now-status', text: s.songStatus, title: s.songStatus, onclick: (ev) => ev.currentTarget.classList.toggle ('open') })),
                h ('div', { class: 'row now-buttons' },
                    h ('button', { class: 'btn', onclick: () => GR.ask ('Save the current sounds (all chains) to this song?', 'Save', () => GR.send ({ op: 'song.keep' })) }, 'Save sounds to song'),
                    h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'song.again' }) }, 'Reload sounds'),
                    h ('button', { class: 'btn', onclick: () => GR.go ('build') }, 'Looper layout'),
                    h ('button', { class: 'btn' + (GR.looperOff() ? ' on' : ''), onclick: () => GR.setLooper (GR.looperOff()) }, GR.looperOff() ? 'Looper on' : 'Looper off'))),
            s.songNote ? h ('p', { class: 'hint', text: s.songNote }) : null,
            s.songWaiting >= 0 && s.songs[s.songWaiting] ? h ('div', { class: 'note warn' },
                h ('b', { text: 'Next: ' + s.songs[s.songWaiting].name }), h ('div', { text: 'Loads when the longest loop ends.' }),
                h ('div', { class: 'row' },
                    h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'song.waiting', do: 'now' }) }, 'Now'),
                    h ('button', { class: 'btn ghost', onclick: () => GR.send ({ op: 'song.waiting', do: 'cancel' }) }, 'Cancel'))) : null,
            s.songProblems.length ? h ('div', { class: 'note warn' }, h ('b', { text: 'Unusable lines in the song file:' }), s.songProblems.map ((p) => h ('div', { text: p }))) : null),
        h ('div', { class: 'row' },
            h ('input', { type: 'search', class: 'grow', placeholder: 'Search', value: GR.ui.songFilter, 'aria-label': 'Find a song',
                          oninput: (ev) => { GR.ui.songFilter = ev.target.value; list.replaceChildren (...rows()); } }),
            h ('button', { class: 'btn', onclick: newSong }, 'New song')));

    const rows = () =>
    {
        const f = GR.ui.songFilter.toLowerCase();
        const out = s.songs.map ((song, i) => ({ song, i })).filter ((x) => ! f || x.song.name.toLowerCase().includes (f) || String (x.song.program) === f)
            .map (({ song, i }) => h ('button', { class: 'song' + (i === s.current ? ' on' : ''), onclick: () => load (i) },
                h ('span', { class: 'song-pc', text: song.program > 0 ? String (song.program) : '' }),
                h ('span', { class: 'song-title', text: song.name }),
                h ('span', { class: 'song-tags' },
                    song.sounds ? h ('span', { class: 'tag', text: 'sounds' }) : null,
                    song.ownLayout ? h ('span', { class: 'tag', text: 'own layout' }) : null,
                    song.noLooper ? h ('span', { class: 'tag', text: 'no looper' }) : null,
                    song.builtIn ? h ('span', { class: 'tag dim', text: 'built in' }) : null)));
        return out.length ? out : [h ('p', { class: 'hint pad', text: 'No match.' })];
    };

    const list = h ('div', { class: 'songs' }, rows());
    void filter;
    root.append (list);
};

// ---------------------------------------------------------------- pages inside a screen, and small pictures
//
// Tom's rule (28 Nov 2026): many pages with few, big controls, never a crowded screen that
// scrolls. So a screen may hold pages: the Mixer's faders lead to one page per channel, and the
// Effects pedalboard leads to one page per pedal. Every such page starts with the way back.

/** The top of a page that was entered from another one: the way back, its name, and what sits on the right. */
const pageHead = (back, backTo, title, sub, right) =>
    h ('div', { class: 'page-head' },
        h ('button', { class: 'btn back', onclick: back }, '‹ ' + backTo),
        h ('div', { class: 'page-title' }, h ('b', { text: title }), sub ? h ('small', { text: sub }) : null),
        right ? h ('div', { class: 'row' }, right) : null);

GR.pageHead = pageHead;

// The desk typeface is asked for as the page starts, so the Mixer is usually drawn in it the first time.
let deskFontAsked = false;
if (document.fonts) document.fonts.load ('700 13px Desk').then (() => {}, () => {});

/** A channel's Sends on a wide screen: every send on one row (the eighth wrapped onto a row of its own on the board's screen). */
const oneRowOfSends = (el) => { const n = el.children.length; el.style.setProperty ('--sends', n); if (n > 9) el.classList.add ('many'); return el; };

const withClass = (cls, el) => { el.classList.add (cls); return el; };

/** Previous and next, for stepping along a row of channels or a chain of pedals without going back. */
const stepButtons = (i, count, go, what) => [
    h ('button', { class: 'btn step', disabled: i <= 0, 'aria-label': 'Previous ' + what, onclick: () => go (i - 1) }, '◂'),
    h ('button', { class: 'btn step', disabled: i >= count - 1, 'aria-label': 'Next ' + what, onclick: () => go (i + 1) }, '▸'),
];

GR.stepButtons = stepButtons;

// Line drawings for the signal chain strip, 24 by 24, drawn with the text colour.
const icons = {
    input:    '<circle cx="8" cy="12" r="5"/><path d="M13 12h9M18 8l4 4-4 4"/>',
    gate:     '<path d="M2 18h6V6h8v12h6"/>',
    eq:       '<path d="M2 14c4 0 4-8 8-8s4 10 8 10 3-3 4-3"/>',
    comp:     '<path d="M3 21l9-9 9-4"/><path d="M3 21h18" opacity=".4"/>',
    limiter:  '<path d="M3 21l9-12h9"/><path d="M3 21h18" opacity=".4"/>',
    notch:    '<path d="M2 8h7l3 10 3-10h7"/>',
    enhancer: '<path d="M12 2v6M12 16v6M2 12h6M16 12h6M5 5l4 4M15 15l4 4M19 5l-4 4M9 15l-4 4"/>',
    deesser: '<path d="M16 6.5c-1-1.6-2.6-2.5-4.4-2.5-2.5 0-4.1 1.5-4.1 3.4 0 4.4 9 2.8 9 7.9 0 2-1.8 3.7-4.6 3.7-2.1 0-3.9-1-4.9-2.7"/><path d="M3 21L21 3"/>',
    warmth:   '<path d="M8 21V8a4 4 0 0 1 8 0v13M6 21h12M10 12h4M10 16h4"/>',
    tape:     '<circle cx="7" cy="12" r="4"/><circle cx="17" cy="12" r="4"/><path d="M7 16h10"/>',
    sat:      '<path d="M2 12c3 0 4-7 6-7s2 14 4 14 3-14 5-14 2 7 5 7"/>',
    delay:    '<path d="M4 20V4M10 20V8M15 20v-8M19 20v-5"/>',
    chorus:   '<path d="M2 9c3-5 6-5 10 0s7 5 10 0M2 15c3 5 6 5 10 0s7-5 10 0"/>',
    reverb:   '<path d="M5 8a6 6 0 0 1 0 8M10 5a10 10 0 0 1 0 14M15 2a14 14 0 0 1 0 20"/>',
    sends:    '<path d="M3 12h8M11 12l8-7M11 12h10M11 12l8 7"/>',
    level:    '<path d="M12 3v18"/><rect x="7" y="8" width="10" height="5" rx="1"/>',
    block:    '<rect x="4" y="6" width="16" height="12" rx="2"/>',
};

const typeIcon = { gate: 'gate', enhancer: 'enhancer', deesser: 'deesser', warmth: 'warmth', mixeq: 'eq', peq: 'eq', eq: 'eq', consoleeq: 'eq', programeq: 'eq', mixcomp: 'comp', comp: 'comp', la2a: 'comp', buscomp: 'comp',
                   limiter: 'limiter', notches: 'notch', tape: 'tape', sat: 'sat', linedelay: 'delay', digitaldelay: 'delay', tapedelay: 'delay', analogdelay: 'delay',
                   plate: 'reverb', room: 'reverb', spring: 'reverb', hall: 'reverb', studiodelay: 'delay', classicverb: 'reverb', dyndelay: 'delay', tapeecho: 'delay', delayproc: 'delay', drumecho: 'delay', tubedelay: 'delay', chorus: 'chorus', spatialchorus: 'chorus', deluxedelay: 'delay' };

const icon = (name) =>
{
    const s = h ('span', { class: 'ico', 'aria-hidden': 'true' });
    s.innerHTML = '<svg viewBox="0 0 24 24">' + (icons[name] || icons.block) + '</svg>';
    return s;
};

const typeOf = (id) => (GR.state.types || {})[id] || { name: id, params: [] };

// Tom's chain colours (28 Nov 2026), the same ones planned for the foot switch screens: red for
// the vocal, yellow for the acoustic, blue for the electric, orange for the bass. A mixer channel
// takes the colour of the effects chain on its input socket, so one colour means one sound
// everywhere. The stomp is purple and the duo partner green (Tom, 28 Nov 2026).
const chainColours = { vocal: '#ff5a52', acoustic: '#ffd23f', electric: '#4c8dff', bass: '#ff9330', stomp: '#c08cff', kick: '#c08cff' };
GR.chainColours = chainColours;

const colourOfName = (name) =>
{
    const n = String (name || '').toLowerCase();
    if (n.startsWith ('duo')) return '#34d27b';
    return chainColours[Object.keys (chainColours).find ((k) => n.includes (k))] || '';
};

GR.colourOfName = colourOfName;

/** The colours a channel strip can be given by hand (Tom, 23 Dec 2026: "every colour tone that's been used in the app so far"):
    the sounds' colours and the screens' own, nothing more. The ids are the words saved in act files (channelColourWords in
    src/Mixer.h, a check holds the two lists together): never rename or reorder, only add at the end. */
GR.stripColours = [
    { id: 'red', label: 'Red', colour: '#ff5a52' },
    { id: 'orange', label: 'Orange', colour: '#ff9330' },
    { id: 'amber', label: 'Amber', colour: '#f2a93b' },
    { id: 'yellow', label: 'Yellow', colour: '#ffd23f' },
    { id: 'lime', label: 'Lime', colour: '#d4e157' },
    { id: 'green', label: 'Green', colour: '#34d27b' },
    { id: 'teal', label: 'Teal', colour: '#2bb5c8' },
    { id: 'blue', label: 'Blue', colour: '#4c8dff' },
    { id: 'sky', label: 'Sky', colour: '#58a6ff' },
    { id: 'purple', label: 'Purple', colour: '#c08cff' },
    { id: 'pink', label: 'Pink', colour: '#e879b9' },
    { id: 'coral', label: 'Coral', colour: '#f47c5a' },
    { id: 'grey', label: 'Grey', colour: '#95a1af' },
];

/** The colour of a channel's sound: the effects chain on its socket, the duo partner green. */
const soundColour = (ch) =>
{
    if (String (ch.name).toLowerCase().startsWith ('duo')) return colourOfName (ch.name);
    const chain = ((GR.state.effects || {}).chains || []).find ((x) => x.socket === ch.socket);
    return (chain && colourOfName (chain.name)) || colourOfName (ch.name);
};

/** A channel's colour on every screen: the one picked on its Input page, else the colour of its sound. */
const channelColour = (ch) =>
{
    const own = GR.stripColours.find ((x) => x.id === ch.colour);
    return own ? own.colour : soundColour (ch);
};
GR.channelColour = channelColour;

/** Gives a part of the screen its sound's colour (the styles use it as --chain). */
const tint = (el, colour) => { if (colour) { el.classList.add ('hue'); el.style.setProperty ('--chain', colour); } return el; };

/** An effect's name cut down to fit a small picture: "1176 style compressor" becomes "1176 comp". */
const shortName = (name) =>
{
    const s = name.replace (/\s*\(.*?\)/g, '').replace (/ style/i, '').replace (/^Mixer /, '').replace (/compressor/i, 'comp').replace (/ (pedal|copy)$/i, '').trim();
    return s ? s[0].toUpperCase() + s.slice (1) : name;
};

GR.shortName = shortName;
GR.typeOf = typeOf;

/** A page made of a signal chain: the chain runs down the left as small pictures, and the one that is picked fills the rest. */
const chainPage = (items, picked, pick) => fitRail (
    h ('div', { class: 'chain-page' },
        h ('nav', { class: 'rail', 'aria-label': 'The signal chain, top to bottom', 'data-keep-scroll': 'chain-rail' }, items.map ((it, i) =>
            h ('button', { class: 'rail-item' + (i === picked ? ' on' : '') + (it.on === false ? ' off' : ''), 'aria-current': i === picked ? 'true' : null,
                onclick: () => { if (i !== picked) { const m = document.getElementById ('main'); if (m) m.scrollTop = 0; } pick (i); } },    // a new block's page opens at its top
                icon (it.ico), h ('span', { text: it.label }), it.on === undefined ? null : h ('i', { class: 'rail-led' })))),
        paneOf (items[picked])));

/** The chain's list keeps to what is left of the page under whatever sits above it (the page head, the Rec mix's meters) and
    what follows it, so at the page's top its last block is on the screen (1 Jan 2027: it ran 48 px under the board's edge and
    made pages that fit scroll). Measured once the page is drawn (--rail-off, the room it cannot have), and the picked block is
    brought into the list's own view (never the page's). Looks only. */
const fitRail = (page) =>
{
    queueMicrotask (() =>
    {
        const main = document.getElementById ('main'), rail = page.querySelector (':scope > .rail'), screen = page.parentElement;
        if (! main || ! rail || ! page.isConnected || ! screen) return;
        const mr = main.getBoundingClientRect(), pr = page.getBoundingClientRect(), sr = screen.getBoundingClientRect();
        const above = pr.top - mr.top - main.clientTop + main.scrollTop;
        const below = (sr.bottom - pr.bottom) + parseFloat (getComputedStyle (main).paddingBottom || 0);
        page.style.setProperty ('--rail-off', Math.max (0, Math.round (above + below)) + 'px');
        const on = rail.querySelector ('.rail-item.on');
        if (! on) return;
        const rr = rail.getBoundingClientRect(), or = on.getBoundingClientRect();
        const to = or.top < rr.top ? rail.scrollTop - (rr.top - or.top) : or.bottom > rr.bottom ? rail.scrollTop + (or.bottom - rr.bottom) : null;
        if (to === null) return;
        // the page's own scroll, not a finger's: it must not hold the next drawing (GR.ownScroll, core.js)
        if (! GR.ownScroll.rail) { const was = GR.ownScroll; GR.ownScroll = Object.assign ((el) => railSetBy (el) || was (el), { rail: true }); }
        rail.scrollTop = to;
        rail.dataset.setTop = rail.scrollTop;
    });
    return page;
};
const railSetBy = (el) => !! (el && el.classList && el.classList.contains ('rail') && el.dataset.setTop !== undefined && Math.abs (el.scrollTop - Number (el.dataset.setTop)) <= 1.5);

/** The picked item's page. (Until 21 Dec 2026 an EQ's Freq / Gain / Q buttons went up beside the page's title, Tom 14 Dec 2026:
    one row less to scroll on the board's screen; they are gone, but a page that still has an .eq-readout gets it there.) */
const paneOf = (it) =>
{
    let body = it.build();
    const title = h ('h3', { class: 'pane-title', text: it.title || it.label });
    let readout = null;
    [].concat (body).forEach ((el) => { if (! readout && el && el.querySelector) readout = el.querySelector ('.eq-wrap:not(.eq-full) > .eq-readout'); });
    const head = it.head ? it.head() : null;          // a page's own buttons beside its title (the three kinds of channel EQ)
    // The curve EQ's own top row (EQ on, the band buttons, Flat, Full) goes up beside the title too (Tom, 28 Dec 2026: one row
    // less, so the graph is in reach above the player bar). Where they do not fit on the row they wrap under it, as before.
    let eqHead = null;
    [].concat (body).forEach ((el) => { if (! eqHead && el && el.matches && el.matches ('.eq-wrap:not(.eq-full)')) eqHead = el.querySelector (':scope > .eq-head'); });
    if (eqHead) eqHead.classList.add ('eq-head-up');
    // Trial M3 (UI sweep, 1 Jan 2027): on the Mixer's pages a block's on switch (and an effect slot's Type) go up on the title's
    // row and the block's own head row (its group word and the switch) goes, so the face is a row higher; a channel's Input page
    // takes its From / Name / Colour / On row up beside the title the same way. Only where things sit: the same controls.
    let up = null;
    if (GR.ui.tab === 'mixer' && ! eqHead && ! head && ! readout)
    {
        const els = [].concat (body).filter ((el) => el && el.querySelector);
        const blockHead = els.map ((el) => el.matches ('.blocks.solo') ? el.querySelector (':scope > .block > .block-head') : null).find (Boolean);
        const chTop = els.find ((el) => el.matches ('.ch-top'));
        if (blockHead && ! blockHead.closest ('.block').querySelector ('.f-sat'))
        {
            const sw = blockHead.querySelector (':scope > .toggle');
            const type = els.map ((el) => el.matches ('.fx-after') ? el : el.querySelector ('.fx-after')).find (Boolean);
            if (sw) { blockHead.classList.add ('moved-up'); up = h ('div', { class: 'pane-up' }, type, sw); body = [].concat (body).filter ((el) => el !== type); }
        }
        else if (chTop) { chTop.classList.add ('ch-top-up'); up = chTop; body = [].concat (body).filter ((el) => el !== chTop); }
    }
    if (up) return h ('div', { class: 'pane pane-m3' }, h ('div', { class: 'pane-head' }, title, up), body);
    return h ('div', { class: 'pane' + (eqHead ? ' pane-eq' : '') }, readout || head || eqHead ? h ('div', { class: 'pane-head' }, title, head, eqHead, readout) : title, body);
};

/** One block of a chain as a chain page item: its controls are always open, with nothing to unfold. */
const blockItem = (key, block, o, after) =>
{
    const type = typeOf (block.type);
    return { ico: typeIcon[block.type] || 'block', label: shortName (type.name), title: type.name, on: block.on,
             build: () =>
             {
                 if (o && o.before) o.before();
                 // The mixer's EQ is a curve with a point to drag for each band (eq-curve.js); every other block is its sliders.
                 if (block.type === 'mixeq' && GR.eqCurve) return [GR.eqCurve (key, block, o, o.rta), after ? after() : null];
                 GR.ui.open[key] = true;
                 // Drawn as its gear with a strip of added controls under it (gear.js, "add"): what follows the block goes on that strip.
                 const drawn = GR.block (key, block, o), strip = drawn && drawn.querySelector ? drawn.querySelector ('.gf-added') : null;
                 if (strip && after) { strip.append (after()); return [h ('div', { class: 'blocks solo' }, drawn)]; }
                 return [h ('div', { class: 'blocks solo' }, drawn), after ? after() : null];
             } };
};

// ---------------------------------------------------------------- Effects: the pedalboard, and a page for each pedal

// How each effect is drawn small on the pedalboard: a shape and a colour, in step with its full face on its
// own page (remote/gear.js, docs/remote.md "The gear faces").
// k: stomp (a pedal), rack (a studio unit), amp, rocker (a pedal the foot tilts), sliders (a graphic EQ).
const pedalLook = {
    comp: { k: 'rack', c: '#17181b' }, la2a: { k: 'rack', c: '#b9bcc0' }, peq: { k: 'rack', c: '#2b3440' }, programeq: { k: 'rack', c: '#33718d' }, consoleeq: { k: 'rack', c: '#3e4b57' }, plate: { k: 'rack', c: '#8f979f' }, steelplate: { k: 'rack', c: '#e6e3d8' }, room: { k: 'rack', c: '#3a4652' },
    harmony: { k: 'rack', c: '#4a3a6e' }, ir: { k: 'rack', c: '#4f4436' }, body: { k: 'stomp', c: '#8a5a2b' },
    eq: { k: 'sliders', c: '#c9d2d8' }, gate: { k: 'stomp', c: '#e4e6e4' },
    bd: { k: 'stomp', c: '#2f6fd0' }, bluescircuit: { k: 'stomp', c: '#2f6fd0' }, klon: { k: 'stomp', c: '#b89b4a' }, horseman: { k: 'stomp', c: '#b89b4a' }, ts: { k: 'stomp', c: '#3fa35a' }, marshall: { k: 'stomp', c: '#d9b24a' },
    fuzz: { k: 'stomp', c: '#b23a2e' }, facefuzz: { k: 'stomp', c: '#b23a2e' }, boost: { k: 'stomp', c: '#e6e6e2' }, bass9: { k: 'stomp', c: '#c4c8cc' }, chordbass: { k: 'stomp', c: '#c4c8cc' }, noisesnare: { k: 'stomp', c: '#cfd3d6' },
    hall: { k: 'rack', c: '#1d2a44' }, studiodelay: { k: 'rack', c: '#2b2d31' }, classicverb: { k: 'rack', c: '#d9d4c6' }, dyndelay: { k: 'rack', c: '#131416' }, tapeecho: { k: 'rack', c: '#2f6a35' }, delayproc: { k: 'rack', c: '#101216' }, drumecho: { k: 'rack', c: '#c9a24a' }, tubedelay: { k: 'rack', c: '#3c4a5a' }, spatialchorus: { k: 'rack', c: '#0e0e10' }, deluxedelay: { k: 'stomp', c: '#b9bcc0' },
    amp: { k: 'amp', c: '#20201f' },
    wah: { k: 'rocker', c: '#1b1b1d' }, circuitwah: { k: 'rocker', c: '#1b1b1d' }, whammy: { k: 'rocker', c: '#b3202a' }, volume: { k: 'rocker', c: '#5a6068' },
    flanger: { k: 'stomp', c: '#7d4bc2' }, chorus: { k: 'stomp', c: '#5db6e8' }, vibrato: { k: 'stomp', c: '#2aa39a' }, univibe: { k: 'stomp', c: '#3b3f46' }, lampvibe: { k: 'stomp', c: '#3b3f46' },
    tremolo: { k: 'stomp', c: '#d98a2b' }, wavetrem: { k: 'stomp', c: '#d98a2b' }, analogdelay: { k: 'stomp', c: '#2d6b4f' }, tapedelay: { k: 'stomp', c: '#d8cfb8' }, digitaldelay: { k: 'stomp', c: '#dfe6ec' },
    spring: { k: 'stomp', c: '#a8875a' },
};

const lightColour = (hex) =>
{
    const n = parseInt (hex.slice (1), 16);
    return ((n >> 16) * 299 + ((n >> 8) & 255) * 587 + (n & 255) * 114) / 1000 > 150;
};

/** A simple drawing of one effect: a pedal, a rack unit, an amp, a rocker or a graphic EQ, with a lamp that is lit when it is on. */
const pedalPicture = (slot) =>
{
    const type = typeOf (slot.type), look = pedalLook[slot.type] || { k: 'stomp', c: '#56616d' };
    const knobs = GR.clamp (type.params.filter ((p) => p.kind === 'knob').length, 1, look.k === 'sliders' ? 7 : look.k === 'rack' ? 4 : 3);
    const dots = (cls, n) => h ('div', { class: cls }, Array.from ({ length: n }, () => h ('i')));
    const name = h ('div', { class: 'pedal-name', text: shortName (type.name) });
    const lamp = h ('i', { class: 'pedal-lamp' });
    let parts;

    if (look.k === 'rack')          parts = [h ('div', { class: 'pedal-face' }, dots ('pedal-knobs', knobs), h ('div', { class: 'pedal-window' }), lamp), name];
    else if (look.k === 'amp')      parts = [h ('div', { class: 'pedal-face' }, dots ('pedal-knobs', 4), lamp), h ('div', { class: 'pedal-cloth' }), name];
    else if (look.k === 'rocker')   parts = [h ('div', { class: 'pedal-tread' }), name, lamp];
    else if (look.k === 'sliders')  parts = [dots ('pedal-sliders', 7), lamp, name, h ('div', { class: 'pedal-switch' })];
    else                            parts = [dots ('pedal-knobs', knobs), lamp, name, h ('div', { class: 'pedal-switch' })];

    const el = h ('div', { class: 'pedal k-' + look.k + (slot.on ? ' on' : '') + (lightColour (look.c) ? ' light' : '') }, parts);
    el.style.setProperty ('--pc', look.c);
    el.querySelectorAll ('.pedal-knobs i').forEach ((e, i) => e.style.setProperty ('--n', String (i)));
    el.querySelectorAll ('.pedal-sliders i').forEach ((e, i) => e.style.setProperty ('--t', [55, 35, 20, 30, 50, 40, 60][i % 7] + '%'));
    return el;
};

GR.pedalPicture = pedalPicture;

/** The split regions of a chain's row (27 Dec 2026, docs/effects.md "Split and Join"): a Split, maybe an Amp side, then a Join, as
    Chain::runBuilt reads them. A Split with no Join after it, or an Amp side or Join outside one, is drawn as a plain pedal. */
const splitRegions = (slots) =>
{
    const out = [];
    let r = null;
    slots.forEach ((slot, i) =>
    {
        if (slot.type === 'split' && ! r) r = { split: i, amp: -1, join: -1 };
        else if (slot.type === 'splitamp' && r && r.amp < 0) r.amp = i;
        else if (slot.type === 'join' && r) { r.join = i; out.push (r); r = null; }
    });
    return out;
};
GR.splitRegions = splitRegions;

/** One split region across the whole pedalboard: the fork, the DI lane over the amp lane (or the dry sound, with no Amp side), Join
    with its blend. Each piece opens its own page, as a pedal does. entry: the board column the sound comes down from. */
const splitPanel = (chain, r, pedalButton, cols, entry, gap, width, outHere) =>
{
    const slots = chain.slots, join = slots[r.join], split = slots[r.split];
    const ampAt = r.amp >= 0 ? r.amp : r.join;
    const di = [], amp = [];
    for (let i = r.split + 1; i < ampAt; ++i) di.push (i);
    for (let i = ampAt + 1; i < r.join; ++i) amp.push (i);
    const blend = GR.clamp (Math.round ((join.v || {}).blend !== undefined ? join.v.blend : 50), 0, 100);
    const open = (i) => () => { GR.ui.fxPage = { c: GR.clamp (GR.ui.fxChain, 0, GR.state.effects.chains.length - 1), i }; GR.toTop(); GR.render(); };
    const joinOn = !! join.on;
    // Join off is the amp side alone; Blend at an end is one side alone too.
    const diHeard = joinOn && blend < 100, ampHeard = ! joinOn || blend > 0;

    // Both lanes draw their pedals one size: as wide as a board column while they fit, smaller (down to about 48 points, 42 on a phone) as more are
    // added, and past that they scroll sideways. A narrow board (a phone upright) gives the fork a thin column, not a whole pedal's.
    const narrow = cols <= 4;
    const laneWidth = narrow ? width - 56 - width / cols - 2 * gap : width * (cols - 2) / cols;
    const laneGap = narrow ? 10 : 30;     // --lane-gap in app.css
    const laneCols = Math.max (narrow ? 1 : cols - 2, Math.min (Math.max (di.length, amp.length), Math.floor ((laneWidth + laneGap) / ((narrow ? 42 : 48) + laneGap))));
    const lane = (cls, tag, list, heard, tagSlot) => h ('div', { class: 'split-lane ' + cls + (heard ? '' : ' unheard') },
        tagSlot !== undefined
            ? h ('button', { class: 'lane-tag', 'aria-label': 'Open ' + tag + ' side', onclick: open (tagSlot) }, tag)
            : h ('span', { class: 'lane-tag' }, tag),
        h ('div', { class: 'lane-run' + (list.length > laneCols ? ' crowded' : '') },
            list.map ((i) => h ('div', { class: 'lane-cell' }, pedalButton (slots[i], i)))));

    const el = h ('div', { class: 'split-panel' + (split.on ? '' : ' off') },
        h ('button', { class: 'split-fork', 'aria-label': 'Open Split', onclick: open (r.split) }, h ('b', { text: 'SPLIT' })),
        h ('div', { class: 'split-lanes' },
            lane ('di', 'DI', di, diHeard),
            r.amp >= 0 ? lane ('amp', 'AMP', amp, ampHeard, r.amp) : lane ('amp dry', 'DRY', [], ampHeard)),
        h (outHere ? 'div' : 'span', { class: outHere ? 'split-end' : 'split-end-none' },
        h ('button', { class: 'split-join' + (joinOn ? ' on' : ''), 'aria-label': 'Open Join, blend ' + blend, onclick: open (r.join) },
            h ('b', { text: 'JOIN' }),
            h ('span', { class: 'join-dial' }, h ('i', { class: 'join-turn' })),
            h ('span', { class: 'join-mix' }, h ('small', { text: 'DI' }), h ('em', { text: String (100 - blend) }), h ('small', { text: 'AMP' }), h ('em', { text: String (blend) })),
            h ('i', { class: 'pedal-lamp' })),
            // A chain that ends at Join (Tom's bass, 2 Jan 2027): OUT sits under Join instead of taking a row of its own.
            outHere ? h ('div', { class: 'jack split-out' }, h ('b', { text: 'OUT' }), h ('small', { text: 'mixer' })) : null));
    el.style.setProperty ('--cols', String (cols));
    el.classList.toggle ('narrow', narrow);
    el.style.setProperty ('--lane-cols', String (laneCols));
    el.style.setProperty ('--gap', gap + 'px');
    el.querySelector ('.join-turn').style.transform = 'rotate(' + (-135 + 2.7 * blend) + 'deg)';

    // The wires (Tom, 27 Dec 2026: the lines looked broken when each was its own piece). One drawing under the pedals, worked out
    // from where the fork, the lanes and Join really are once the page is laid out, so every line meets the next: in from the pedal
    // above (its cable ends half a row's gap over the panel), down the fork, along each lane, into Join and down to the next row.
    const svgNS = 'http://www.w3.org/2000/svg';
    const wires = document.createElementNS (svgNS, 'svg');
    wires.setAttribute ('class', 'split-wires');
    wires.setAttribute ('aria-hidden', 'true');
    el.prepend (wires);
    const path = (d, dashed) =>
    {
        const p = document.createElementNS (svgNS, 'path');
        p.setAttribute ('d', d);
        if (dashed) p.setAttribute ('class', 'unheard');
        return p;
    };
    const draw = () =>
    {
        if (! el.isConnected) return;
        const box = el.getBoundingClientRect();
        const W = box.width, H = box.height;
        if (W <= 0 || H <= 0) return;
        const board = el.parentElement, bs = board ? getComputedStyle (board) : null;
        const cg = bs ? parseFloat (bs.columnGap) || 0 : gap, rg = bs ? parseFloat (bs.rowGap) || 0 : gap;
        const colW = (W - (cols - 1) * cg) / cols;
        const colX = (k) => (k - 1) * (colW + cg) + colW / 2;
        const midX = (q) => { const b = el.querySelector (q).getBoundingClientRect(); return b.left + b.width / 2 - box.left; };
        const laneY = (q) => { const b = el.querySelector (q + ' .lane-run').getBoundingClientRect(); return b.top + b.height / 2 - box.top; };
        const inX = colX (entry), outX = colX (cols), top = -rg / 2, bottom = H + rg / 2;
        // Join sits over the column the next row starts in; a point or two out (a phone's thin fork column) is drawn straight down.
        const fx = midX ('.split-fork'), jx0 = midX ('.split-join'), jx = Math.abs (jx0 - outX) < 6 ? outX : jx0, dy = laneY ('.split-lane.di'), ay = laneY ('.split-lane.amp');
        const rad = Math.max (2, Math.min (10, (ay - dy) / 3));
        // A turn with a rounded corner from (x1, y) along to x2 then down, and its mirror.
        const turn = (x1, x2, y, down) => x1 === x2 ? '' : 'H ' + (x2 - Math.sign (x2 - x1) * rad) + ' Q ' + x2 + ' ' + y + ' ' + x2 + ' ' + (y + (down ? rad : -rad)) + ' ';
        const n = (v) => Math.round (v * 10) / 10;
        wires.setAttribute ('viewBox', '0 ' + n (top - 4) + ' ' + n (W) + ' ' + n (bottom - top + 8));
        wires.style.top = n (top - 4) + 'px';
        wires.style.height = n (bottom - top + 8) + 'px';
        wires.replaceChildren (
            // in: along under the pedal above, down the fork to the amp lane, round the corner and along it to Join
            path ('M ' + n (inX) + ' ' + n (top - 2) + ' V ' + n (top) + ' ' + turn (n (inX), n (fx), n (top), true)
                + 'V ' + n (ay - rad) + ' Q ' + n (fx) + ' ' + n (ay) + ' ' + n (fx + rad) + ' ' + n (ay) + ' H ' + n (jx - rad)
                + ' Q ' + n (jx) + ' ' + n (ay) + ' ' + n (jx) + ' ' + n (ay + rad), ! ampHeard),
            // the DI lane: from the fork across to Join, round its corner and down Join to the amp lane
            path ('M ' + n (fx) + ' ' + n (dy) + ' H ' + n (jx - rad) + ' Q ' + n (jx) + ' ' + n (dy) + ' ' + n (jx) + ' ' + n (dy + rad) + ' V ' + n (ay), ! diHeard),
            // out: from Join down past the panel and along to the column the next row starts in, or down to OUT under Join
            outHere
                ? path ('M ' + n (jx) + ' ' + n (ay) + ' V ' + n (el.querySelector ('.split-out').getBoundingClientRect().top - box.top + 20))
                : path ('M ' + n (jx) + ' ' + n (ay) + ' V ' + n (bottom) + ' ' + turn (n (jx), n (outX), n (bottom), true) + 'V ' + n (bottom + 2)));
    };
    if (typeof ResizeObserver === 'function') new ResizeObserver (draw).observe (el);
    requestAnimationFrame (draw);
    return el;
};

/** The list "Add an effect" offers: every effect the rig has, under its kind. */
function addEffectSheet (c)
{
    GR.openSheet ({ title: 'Add effect', build: (close) =>
    {
        const s = GR.state, chain = s.effects.chains[c];
        if (! chain) return [];
        const full = chain.slots.length >= s.fxMaxSlots;
        const groups = [];
        s.fxCatalogue.filter ((e) => ! e.retired).forEach ((e) => { let g = groups.find ((x) => x.name === e.group); if (! g) groups.push (g = { name: e.group, list: [] }); g.list.push (e); });

        return [
            full ? h ('p', { class: 'hint', text: 'Chain full (' + s.fxMaxSlots + '). Remove one first.' }) : null,
            groups.map ((g) => [
                h ('h3', { text: g.name }),
                h ('div', { class: 'row wrap' }, g.list.map ((e) => h ('button', { class: 'btn', disabled: full, onclick: async () =>
                {
                    const place = chain.slots.length;
                    const r = await GR.send ({ op: 'fx.add', chain: c, type: e.id }, true);
                    if (r.ok) { GR.ui.fxPage = { c, i: place }; GR.toTop(); GR.render(); GR.toast ('Added ' + e.name + ' to ' + chain.name + '.'); close(); }
                } }, e.name))),
            ]),
        ];
    } });
}

/** Loading and saving a chain's presets, on a sheet of its own so the pedalboard stays clear. */
function chainPresetSheet (c)
{
    GR.openSheet ({ title: 'Presets', build: (close) =>
    {
        const fx = GR.state.effects, chain = fx.chains[c];
        if (! chain) return [];
        let preset = GR.ui.fxPreset && fx.presets.includes (GR.ui.fxPreset) ? GR.ui.fxPreset : (fx.presets[0] || '');

        const savePreset = () => GR.askName ('Save preset', 'Whole ' + chain.name + ' chain. An existing name is overwritten.',
            chain.recipe.length === 1 ? chain.recipe[0] : '', 'Save it', (name) => GR.send ({ op: 'fx.save', chain: c, name }));

        const updatePresets = () => GR.ask ('Save the changes made to ' + chain.name + ' back into the ' + (chain.recipe.length === 1 ? 'preset' : 'presets') + ' it was made from ('
            + chain.recipe.join (', ') + ')? Every song that uses ' + (chain.recipe.length === 1 ? 'that preset' : 'those presets') + ' gets the change.', 'Update', () => GR.send ({ op: 'fx.update', chain: c }));

        return [
            h ('p', { class: 'hint', text: chain.recipe.length ? 'From: ' + chain.recipe.join (' + ') : 'No preset loaded.' }),
            fx.presets.length ? h ('div', { class: 'row' },
                GR.select (fx.presets.map ((p) => ({ id: p, label: p })), preset, (v) => { preset = v; GR.ui.fxPreset = v; }, 'Preset'),
                h ('button', { class: 'btn', onclick: () => GR.ask ('Load the preset "' + preset + '" onto ' + chain.name + '? It replaces what the chain has now.', 'Load it',
                    () => { close(); GR.send ({ op: 'fx.preset', chain: c, name: preset }); }) }, 'Load')) : h ('p', { class: 'hint', text: 'No presets.' }),
            h ('div', { class: 'row wrap' },
                h ('button', { class: 'btn', onclick: savePreset }, 'Save as'),
                chain.recipe.length ? h ('button', { class: 'btn', onclick: updatePresets }, 'Update') : null),
        ];
    } });
}

/** One pedal's own page: its picture, its controls, and its place in the chain. */
function pedalPage (root, c, i)
{
    const chain = GR.state.effects.chains[c], slot = chain.slots[i], type = typeOf (slot.type);
    const key = 'fx' + c + '.' + i + slot.type;
    const go = (to, top) => { GR.ui.fxPage = { c, i: to }; if (top) GR.toTop(); GR.render(); };
    const back = () => { GR.ui.fxPage = null; GR.toTop(); GR.render(); };

    const move = async (to) => { const r = await GR.send ({ op: 'fx.move', chain: c, slot: i, to }, true); if (r.ok) go (to); };
    const remove = () => GR.ask ('Take ' + type.name + ' out of ' + chain.name + '? Its settings go with it.', 'Remove it',
        () => { GR.ui.fxPage = null; GR.toTop(); GR.send ({ op: 'fx.remove', chain: c, slot: i }, true); }, { danger: true });

    GR.ui.open[key] = true;
    tint (root, colourOfName (chain.name));

    // The on switch and Move / Remove sit in the page head (UI sweep, 1 Jan 2027): the block's own head line (the name again and
    // its switch) and the tools row under the face took 108 points on every effect's page. Same controls, same orders.
    const head = withClass ('fx-head', pageHead (back, 'Pedalboard', ((GR.gearNameOf && GR.gearNameOf (slot)) || {}).name || shortName (type.name), chain.name + ', ' + (i + 1) + ' of ' + chain.slots.length, stepButtons (i, chain.slots.length, (to) => go (to, true), 'effect')));
    head.classList.add ('lifted');
    head.insertBefore (h ('div', { class: 'fx-tools' },
        GR.toggle (slot.on, (on) => { slot.on = on; GR.send ({ op: 'fx.slotOn', chain: c, slot: i, on }, true); GR.render(); }, type.name),
        h ('button', { class: 'btn tiny', disabled: i === 0, onclick: () => move (i - 1) }, '◂ Move'),
        h ('button', { class: 'btn tiny', disabled: i === chain.slots.length - 1, onclick: () => move (i + 1) }, 'Move ▸'),
        h ('button', { class: 'btn tiny danger-ghost', onclick: remove }, 'Remove')), head.lastChild);

    root.append (
        head,
        h ('div', { class: 'pedal-page lifted' + (GR.hasFace && GR.hasFace (slot) ? ' faced' : '') },
            // A pedal drawn as a face (gear.js) is its own picture; the small one is only for the sliders.
            GR.hasFace && GR.hasFace (slot) ? null : h ('div', { class: 'pedal-hero' }, pedalPicture (slot)),
            h ('div', { class: 'blocks solo' }, GR.block (key, slot, {
                setOn: (on) => GR.send ({ op: 'fx.slotOn', chain: c, slot: i, on }, true),
                setParam: (id, value) => GR.sendValue ('fx' + c + '.' + i + id, { op: 'fx.param', chain: c, slot: i, id, value }),
            })),
            // The amp's model, as big buttons (Tom, 1 Dec 2026: tapping the amp gave no way to choose the model).
            slot.type === 'amp' && GR.ampPicks ? h ('div', { class: 'pedal-model' }, h ('h3', { text: 'Model' }), GR.ampPicks (c, i)) : null));
}

// The pedalboard's rows and the number of faders in a bank follow the width of the screen.
window.addEventListener ('resize', () => { if ((GR.ui.tab === 'effects' && ! GR.ui.fxPage) || (GR.ui.tab === 'mixer' && ! GR.ui.mixPage)) GR.render(); });

GR.screens.effects = (root) =>
{
    const fx = GR.state.effects;
    const c = GR.clamp (GR.ui.fxChain, 0, fx.chains.length - 1);
    const chain = fx.chains[c];
    const page = GR.ui.fxPage;

    if (page && page.c === c && chain.slots[page.i]) return pedalPage (root, c, page.i);
    GR.ui.fxPage = null;
    // The pedalboard and its big-button pages hold nothing a thumb could move by scrolling: no scroll strip (Tom, 21 Dec 2026).
    // An effect's own page keeps it.
    root.classList.add ('strip-none');
    if (GR.fxView && GR.fxView (root, c)) return;       // Order, Drive, Switches (fxpages.js)

    // The pedalboard: the sound comes in at the top left and snakes along each row and back along the next.
    const main = document.getElementById ('main');
    const coarse = window.matchMedia && window.matchMedia ('(pointer: coarse)').matches;
    // The width WITH any scroll bar: this runs while the last page is still in #main, and a page that scrolled (an effect's page,
    // on a screen with a real scroll bar such as the board's) made the pedalboard one or three pedals a row narrower (Tom, 2 Jan 2027).
    const mainW = main ? main.offsetWidth : 360;
    const width = Math.min (1100, mainW) - 32 - (coarse ? 40 : 0);
    const gap = 14;
    let cols = GR.clamp (Math.floor ((width + gap) / ((width < 520 ? 84 : 118) + gap)), 2, 8);
    const pedalButton = (slot, i) => h ('button', { class: 'pedal-btn', 'aria-label': 'Open ' + typeOf (slot.type).name + (slot.on ? ', on' : ', off'),
        onclick: () => { GR.ui.fxPage = { c, i }; GR.toTop(); GR.render(); } }, GR.pedalPicture (slot));

    // The row is cut into runs that snake as before and split regions (Split ... Amp side ... Join, 27 Dec 2026), each drawn
    // across the whole board as two lanes, the DI side over the amp side, from a fork on the left to Join on the right. A run
    // after a region starts on the right, under Join.
    const segs = [];
    let run = [{ jack: 'IN', sub: GR.inName (chain.socket) }];
    run.last = 0;
    splitRegions (chain.slots).forEach ((r) =>
    {
        for (let i = run.last; i < r.split; ++i) run.push ({ slot: chain.slots[i], i });
        segs.push ({ run }); segs.push ({ region: r }); run = []; run.last = r.join + 1;
    });
    for (let i = run.last; i < chain.slots.length; ++i) run.push ({ slot: chain.slots[i], i });
    // A chain that ends at Join draws OUT inside the split panel, under Join, so it takes no row of its own.
    if (run.length === 0 && segs.length && segs[segs.length - 1].region) segs[segs.length - 1].outHere = true;
    else { run.push ({ jack: 'OUT', sub: 'mixer' }); segs.push ({ run }); }

    // On the board and a landscape tablet (Trial E2, UI sweep 1 Jan 2027): more, smaller pedals to a row, down to the phone's
    // 84 points, until the whole chain fits the screen's height without scrolling. Past that, the usual count.
    if (document.documentElement.classList.contains ('rail') && main)
    {
        const boardW = Math.min (1100, mainW) - 32;
        // A split region is its two lanes of pedals, the 30 points between them and its own padding. A lane's pedals are narrower
        // than the board's: the lanes span all but two columns with 30 points between pedals (splitPanel, laneCols at its least).
        const heightAt = (n) =>
        {
            const cw = (boardW - 20 - (n - 1) * gap) / n, ph = Math.min (170, cw) * 4 / 3;
            const lw = n > 3 ? (boardW - 20) / n - 30 * (n - 3) / (n - 2) : cw, lh = Math.min (170, lw) * 4 / 3;
            return segs.reduce ((t, seg) => t + (seg.region ? 2 * lh + 54 + gap : Math.ceil (seg.run.length / n) * (ph + gap)), 0) + 26;
        };
        const room = main.clientHeight - 140;       // the top row, the row of ways in, the gaps and the screen's own padding (measured on the board, 2 Jan 2027)
        if (heightAt (cols) > room)
            for (let n = cols + 1; (boardW - 20 - (n - 1) * gap) / n >= 84; ++n)
                if (heightAt (n) <= room) { cols = n; break; }
    }

    const cells = [];
    let row = 0, entry = 1;
    segs.forEach ((seg, k) =>
    {
        if (seg.region)
        {
            const panel = splitPanel (chain, seg.region, pedalButton, cols, entry, gap, width, seg.outHere);
            panel.style.gridRow = String (row + 1);
            panel.style.gridColumn = '1 / -1';
            cells.push (panel);
            row += 1; entry = cols;
            return;
        }
        const items = seg.run, afterRegion = k > 0, beforeRegion = k < segs.length - 1;
        items.forEach ((it, n) =>
        {
            const r = Math.floor (n / cols), pos = n % cols, forward = (r % 2 === 0) !== afterRegion;
            const into = n === 0 ? (afterRegion ? 't' : '') : pos === 0 ? 't' : forward ? 'l' : 'r';
            const out = n === items.length - 1 ? (beforeRegion ? 'b' : '') : pos === cols - 1 ? 'b' : forward ? 'r' : 'l';
            const cell = h ('div', { class: 'board-cell' },
                into ? h ('i', { class: 'cable ' + into }) : null,
                out ? h ('i', { class: 'cable ' + out }) : null,
                it.jack ? h ('div', { class: 'jack' }, h ('b', { text: it.jack }), h ('small', { text: it.sub })) : pedalButton (it.slot, it.i));
            const col = forward ? pos + 1 : cols - pos;
            cell.style.gridRow = String (row + r + 1);
            cell.style.gridColumn = String (col);
            cells.push (cell);
            if (n === items.length - 1) entry = col;
        });
        row += Math.ceil (items.length / cols);
    });

    const board = tint (h ('div', { class: 'board' + (chain.on && fx.enabled ? '' : ' dark') }, cells), colourOfName (chain.name));
    const chainChips = GR.chips (fx.chains.map ((ch, i) => ({ id: i, label: ch.name, cls: ch.on ? '' : 'dim' })), c, (i) => { GR.ui.fxChain = i; GR.ui.fxPage = null; GR.toTop(); GR.render(); }, 'scroll');
    [...chainChips.children].forEach ((chip, i) => tint (chip, colourOfName (fx.chains[i].name)));
    board.style.gridTemplateColumns = 'repeat(' + cols + ', minmax(0, 1fr))';

    root.append (
        h ('div', { class: 'fx-top' },
        h ('div', { class: 'row between' },
            h ('h2', { text: 'Effects' }),
            h ('label', { class: 'inline' }, fx.enabled ? 'FX on' : 'FX off',
                GR.toggle (fx.enabled, (on) =>
                {
                    const go = () => { fx.enabled = on; GR.send ({ op: 'fx.enabled', on }); GR.render(); };
                    if (on) go(); else GR.ask ('Switch every effects chain off? The instruments go quiet or dry at once.', 'Switch the effects off', go, { danger: true });
                }, 'All effects'))),
        chainChips,
        h ('div', { class: 'row between' },
            h ('button', { class: 'btn', onclick: () => chainPresetSheet (c) }, 'Presets'),
            h ('label', { class: 'inline' }, chain.name + (chain.on ? ' on' : ' off'), GR.toggle (chain.on, (on) => { chain.on = on; GR.send ({ op: 'fx.chainOn', chain: c, on }); GR.render(); }, chain.name)))),
        chain.slots.length === 0 ? h ('p', { class: 'hint', text: 'Empty chain.' }) : null,
        board,
        h ('div', { class: 'fx-foot' },
        h ('div', { class: 'row between' },
            h ('button', { class: 'btn primary', onclick: () => addEffectSheet (c) }, 'Add effect'),
            h ('span', { class: 'hint', text: chain.slots.length + '/' + GR.state.fxMaxSlots + ' · Tempo ' + fx.tempo })),
        GR.fxNavs ? GR.fxNavs (c) : null));
};

// ---------------------------------------------------------------- Mixer: the faders, and a page for each channel, effect and output

// The outputs after the main: the monitors, then the fill speakers (29 Nov 2026). A fill that follows
// the main mix has no sends of its own; one on its own sends (an aux, a sub) does.
// In-ears 1 and 2 (7 Dec 2026, "ears") are neither: each takes its monitor's sends, so it has no send faders of its own.
const monitorsOf = (m) => m.outputs.slice (1).filter ((o) => ! o.isFill && ! o.ears);
const fillsOf = (m) => m.outputs.filter ((o) => o.isFill && ! o.ears);
// A send to a fill; a list from an older rig is made long enough.
const fillSend = (x, n) => { x.fill = x.fill || []; while (x.fill.length <= n) x.fill.push (GR.state.mixer.offDb); return x.fill[n]; };
const ownFills = (m) => fillsOf (m).map ((o, i) => ({ o, i })).filter ((x) => ! x.o.follow);

/** An in-ear channel is drawn only while it sounds: its monitor is set to in-ears, and it is on. */
// The right side of a stereo channel has no strip of its own: one strip, one fader (Tom, 7 Dec 2026).
const shownChannel = (ch) => ! ch.linked && (ch.iem ? ch.iemLive && ch.on : ! (ch.spare && ! ch.on));
/** A spare channel (10 to 12, 4 Dec 2026) is left off the faders page until it is switched on, so a solo night's faders stay one bank. */
const hiddenSpare = (ch) => !! ch.spare && ! ch.on && ! ch.iem && ! ch.linked;
const iemName = (ch) => 'IEM ' + ((GR.state.mixer.outputs[ch.iem] || {}).name || ch.iem);

/** A spare effect slot (FX 5 to FX 8; Tom, 28 Dec 2026) is left off every screen until it is switched on (+ FX on the FX
    faders), as a spare channel is: so four effects look as they always did and eight are there when wanted. */
const hiddenFx = (e) => !! e.spare && ! e.on;

const mixViews = () =>
{
    const m = GR.state.mixer;
    return [{ id: 'main', label: 'Main', cls: 'v-main' }]
        .concat (monitorsOf (m).map ((o, i) => ({ id: 'mon' + i, label: o.name, cls: 'v-mon' })))
        .concat (ownFills (m).map ((x) => ({ id: 'fill' + x.i, label: x.o.name, cls: 'v-fill' })))
        .concat (m.fx.map ((f, i) => ({ id: 'fx' + i, label: f.name, cls: 'v-fx', hide: hiddenFx (f) })).filter ((v) => ! v.hide));
};

/** The order the sound meets a channel's blocks: their places in ch.strip, first to last (Rearrange, 3 Dec 2026).
    A rig from before sends none, which is the standard order. */
const standardOrder = (ch) => ch.strip.map ((b, i) => i);
const stripOrder = (ch) =>
{
    const o = Array.isArray (ch.order) ? ch.order.slice() : [];
    const whole = o.length === ch.strip.length && o.every ((k, i) => o.indexOf (k) === i && k >= 0 && k < ch.strip.length);
    return whole ? o : standardOrder (ch);
};
const isStandardOrder = (ch) => stripOrder (ch).every ((k, i) => k === i);

/** One send on a channel's Sends page as an upright fader, well apart from the next (Tom, 3 Dec 2026: sliders lying close
    together are too easy to bump, mainly on the landscape screens). Dragged, never jumped, like the faders page; the
    Adjust knob turns the one last touched. cls gives it the colour of where it goes (main, a monitor, a fill, an effect). */
const sendFader = (label, cls, db, change, tap, back) =>
{
    let now = db;
    const f = GR.fader (db, (v) => { now = v; change (v); });
    if (back) GR.onDoubleTap (f, back);       // twice on the fader: back to where it starts
    const el = h ('div', { class: 'send ' + cls + (tap ? ' has-tap' : '') }, h ('div', { class: 'send-name', text: label }), f, tap ? sendTapButton (label, tap) : null);
    return GR.adjustable (el, label, { text: () => GR.db (now),
        step: (dir, fine) => { now = GR.stepDb (now, dir * (fine ? 0.1 : 1)); change (now); GR.render(); } });
};
/** A send's own Pre or Post, as a switch under its fader (Tom, 7 Dec 2026, the way his Wing has it). Post is after the
    channel's fader and mute, Pre is before them. Where a Pre send is taken is the channel's own Tap, beside the faders. */
const sendTapWords = ['Post', 'Pre'];
const sendTapButton = (label, tap) =>
{
    let v = Number (tap.value) ? 1 : 0;
    const b = h ('button', { class: 'send-tap' + (v ? ' on' : ''), type: 'button', text: sendTapWords[v], 'aria-label': label + ' send: ' + sendTapWords[v] + '. Press to change.' });
    b.onclick = () =>
    {
        v = v ? 0 : 1;
        b.textContent = sendTapWords[v];
        b.classList.toggle ('on', v > 0);
        b.setAttribute ('aria-label', label + ' send: ' + sendTapWords[v] + '. Press to change.');
        tap.change (v);
    };
    return b;
};
/** An effect's own level in a monitor's in-ears (1 Jan 2027). While it follows the monitor's send it is drawn dimmed with
    Follow lit under it; moved, it is its own and Follow is dark. Twice on the fader, or Follow, makes it follow again. */
const iemSendFader = (monName, own, db, change, follow) =>
{
    const el = sendFader (monName + ' IEM', 'v-iem has-tap' + (own ? '' : ' follows'), db, change, null, follow);
    el.append (h ('button', { class: 'send-tap' + (own ? '' : ' on'), type: 'button', text: 'Follow',
                              'aria-label': monName + ' IEM: ' + (own ? 'its own level. Press to follow the monitor\'s send again.' : 'follows the monitor\'s send.'),
                              onclick: () => { if (own) follow(); } }));
    return el;
};
const sendNote = (label, cls, text) => h ('div', { class: 'send none ' + cls }, h ('div', { class: 'send-name', text: label }), h ('p', { class: 'hint', text }));

/** The key of a channel's own compressor (4 Dec 2026, docs/mixer.md "The compressor's key"): another channel it
    listens to in place of its own, so a stomp can duck the bass. With a key the compressor works after the looper. */
function compKeyRow (c)
{
    const m = GR.state.mixer, ch = m.channels[c];
    const choices = [{ id: 0, label: 'Off' }].concat (m.channels.map ((o, i) => ({ id: i + 1, label: (i + 1) + ' ' + o.name })).filter ((o) => o.id !== c + 1));
    return h ('div', { class: 'param comp-key' }, h ('label', { text: 'Key' }),
        GR.select (choices, ch.compKey || 0, (v) => { ch.compKey = Number (v); GR.send ({ op: 'mix.ch', c, key: 'compKey', value: ch.compKey }, true).then (() => GR.render()); }, 'Key'),
        ch.compKey ? h ('span', { class: 'hint', text: 'Post looper' }) : null);
}

const panText = (x) => Math.abs (x) < 0.005 ? 'C' : (x < 0 ? 'L ' : 'R ') + Math.round (Math.abs (x) * 100);

/** Trim as an upright fader (Tom, 7 Dec 2026): the same drawing as the mixer's faders, on a plain scale of dB with 0 in the
    middle. Dragged, never jumped; two quick taps put it back to 0; the Adjust knob turns it. */
const trimFader = (label, value, min, max, change) =>
{
    let v = GR.clamp (value, min, max);
    const pos = (x) => (x - min) / (max - min);
    const say = (x) => (x > 0.04 ? '+' : '') + (Math.abs (x) < 0.05 ? '0.0' : x.toFixed (1)) + ' dB';
    const cap = h ('div', { class: 'fader-cap' });
    const val = h ('div', { class: 'fader-val', text: say (v) });
    const scale = h ('div', { class: 'fader-scale' }, [min, min / 2, 0, max / 2, max].map ((db) =>
    {
        const mark = h ('i', { class: db === 0 ? 'zero' : '' }, h ('b', { text: db > 0 ? '+' + db : db < 0 ? '\u2212' + (-db) : '0' }));
        mark.style.bottom = (pos (db) * 100) + '%';
        return mark;
    }));
    const track = h ('div', { class: 'fader-track' }, scale, cap);
    const place = () => { cap.style.bottom = (pos (v) * 100) + '%'; val.textContent = say (v); };
    place();

    let from = null, lastTap = 0;
    track.addEventListener ('pointerdown', (ev) => { track.setPointerCapture (ev.pointerId); from = GR.fineStart ({ y: ev.clientY, v, moved: false }, -ev.clientY, ev.clientX); GR.dragging++; track.classList.add ('moving'); });
    track.addEventListener ('pointermove', (ev) =>
    {
        if (! from) return;
        const dy = from.y - ev.clientY;
        if (! from.moved && Math.abs (dy) < 4) return;
        if (! from.moved) GR.fineStart (from, -ev.clientY, ev.clientX);
        from.moved = true;
        v = Math.round (GR.clamp (from.v + GR.fineMove (from, -ev.clientY, ev.clientX, track) / (track.clientHeight || 1) * (max - min), min, max) * 10) / 10;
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
        if (t - lastTap < 380) { v = 0; place(); change (v, true); }
        lastTap = t;
    };
    track.addEventListener ('pointerup', end);
    track.addEventListener ('pointercancel', end);

    const el = h ('div', { class: 'send v-trim' }, h ('div', { class: 'send-name', text: label }), h ('div', { class: 'fader' }, h ('div', { class: 'fader-well' }, track), val));
    return GR.adjustable (el, label, { text: () => say (v),
        step: (dir, fine) => { v = Math.round (GR.clamp (v + dir * (fine ? 0.1 : 1), min, max) * 10) / 10; place(); change (v, false); GR.adjustDone (() => change (v, true)); } });
};

/** Gain (Tom, 7 Dec 2026): the interface's own preamp Gain for this channel's socket, beside Trim and saved with the act
    (src/PreampControl.h). ch.gainOk says the rig can set it. While it cannot (today: on every rig, no interface can be set
    from the rig yet) the knob is drawn dimmed with "No control" and nothing can turn it: Trim does the job. m.preamp.show
    false = the rig asks for no Gain to be drawn at all. An in-ear channel shares its voice's socket and has none. */
function gainBox (c)
{
    const m = GR.state.mixer, ch = m.channels[c], pre = m.preamp || {};
    if (! pre.show || ch.iem || ch.linked) return null;

    if (! ch.gainOk)
        return h ('div', { class: 'in-pan in-gain off', title: pre.status || (pre.control ? 'This socket has no Gain the rig can set.' : 'The rig cannot set this interface\'s Gain. Use Trim.') },
            h ('div', { class: 'gk-cap', text: 'Gain' }), h ('div', { class: 'gain-dial' }, h ('i')), h ('b', { text: pre.status ? 'Not ready' : 'No control' }),
            preampSwitches (c));

    // Never set from the rig: the knob stands where the unit has it (read back, gainNow) and says so (11 Dec 2026).
    const unit = typeof ch.gainNow === 'number';
    // Set under the other input layout (12 Dec 2026): the act keeps it but the rig does not send it to this socket until it is set again.
    const held = !! ch.gainHeld;
    const say = (v) => held ? 'Not sent' : ch.gainSet ? v.toFixed (1) + ' dB' : unit ? v.toFixed (1) + ' dB (unit)' : 'Not set';
    return h ('div', { class: 'in-pan in-gain' + (held ? ' held' : ''),
            title: held ? 'This Gain was set before the Scarlett input layout, so it is not sent to ' + GR.inName (ch.socket) + '. Turn the knob to set it here, then save the act.' : undefined },
        GR.gearKnob ({ id: 'gain', label: 'Gain', unit: ' dB', min: ch.gainMin, max: ch.gainMax, def: ch.gainMin },
        GR.clamp (ch.gainSet || ! unit ? ch.gain : ch.gainNow, ch.gainMin, ch.gainMax),
        (v) => { ch.gain = v; ch.gainSet = true; ch.gainHeld = false; GR.sendValue ('ch' + c + 'gain', { op: 'mix.ch', c, key: 'gain', value: v }); },
        { size: 'L', style: 'black', marks: [{ f: 0, t: String (Math.round (ch.gainMin)) }, { f: 1, t: String (Math.round (ch.gainMax)) }], say }),
        preampSwitches (c));
}

/** 48V and Inst under the Gain knob (11 Dec 2026, Tom: condenser mics, the electric's input). Shown only where the rig can
    switch them on this interface. Both are saved with the act (48V since 12 Dec 2026, Tom's change). The button shows the
    unit's own 48 V; switching it ON always asks first, and the rig refuses an order that did not ask. An act that wants it
    on asks once for all its inputs (askPhantom in core.js). Since 12 Dec 2026 also the Scarlett's Air (one button that steps
    Off, Pres, Drive and back, as the unit's own AIR button does) and Safe, both saved with the act like Inst. */
function preampSwitches (c)
{
    const ch = GR.state.mixer.channels[c];
    if (ch.iem || ch.linked || ! (ch.phantomOk || ch.instOk || ch.airOk > 0 || ch.safeOk || ch.autoOk)) return null;
    const after = () => GR.render();

    const phantom = ch.phantomOk ? h ('button', { class: 'btn pre-sw p48' + (ch.phantom ? ' on' : ''), type: 'button', 'aria-pressed': ch.phantom ? 'true' : 'false',
        onclick: () =>
        {
            if (ch.phantom) { GR.send ({ op: 'mix.ch', c, key: 'phantom', value: false }, true).then (after); return; }
            // Tom, 13 Dec 2026: a plain "Are you sure?" as a desk asks; the rig mutes the channel by itself while 48 V switches.
            GR.ask ('48V on ' + GR.inName (ch.socket) + '. Are you sure?', '48V on',
                () => GR.send ({ op: 'mix.ch', c, key: 'phantom', value: true, sure: true }, true).then (after), { title: '48 V', danger: true });
        } }, '48V') : null;

    const instOn = ch.inst >= 0 ? ch.inst === 1 : !! ch.instNow;
    const inst = ch.instOk ? h ('button', { class: 'btn pre-sw' + (instOn ? ' on' : ''), type: 'button', 'aria-pressed': instOn ? 'true' : 'false',
        onclick: () => { ch.inst = instOn ? 0 : 1; GR.send ({ op: 'mix.ch', c, key: 'inst', value: ! instOn }, true).then (after); } }, 'Inst') : null;

    const airNow = ch.air >= 0 ? ch.air : (ch.airNow || 0);
    const air = ch.airOk > 0 ? h ('button', { class: 'btn pre-sw air' + (airNow > 0 ? ' on' : '') + (airNow > 1 ? ' drive' : ''), type: 'button', 'aria-pressed': airNow > 0 ? 'true' : 'false',
        onclick: () => { const next = (airNow + 1) % ch.airOk; ch.air = next; GR.send ({ op: 'mix.ch', c, key: 'air', value: next }, true).then (after); } },
        airNow === 2 ? 'Air Drive' : airNow === 1 ? 'Air Pres' : 'Air') : null;

    const safeOn = ch.safe >= 0 ? ch.safe === 1 : !! ch.safeNow;
    const safe = ch.safeOk ? h ('button', { class: 'btn pre-sw' + (safeOn ? ' on' : ''), type: 'button', 'aria-pressed': safeOn ? 'true' : 'false',
        onclick: () => { ch.safe = safeOn ? 0 : 1; GR.send ({ op: 'mix.ch', c, key: 'safe', value: ! safeOn }, true).then (after); } }, 'Safe') : null;

    // The unit's own Auto Gain (12 Dec 2026, Tom: optional, he usually sets Gain by hand): one press listens for about ten
    // seconds and the unit sets the Gain; a press while it listens stops it. The word after shows how the last run ended.
    const auto = ch.autoOk ? h ('button', { class: 'btn pre-sw auto' + (ch.autoRun ? ' on' : ''), type: 'button', 'aria-pressed': ch.autoRun ? 'true' : 'false',
        onclick: () => GR.send ({ op: 'mix.ch', c, key: 'auto', value: ! ch.autoRun }, true).then (after) },
        ch.autoRun ? 'Listening' : ch.autoLast ? 'Auto: ' + ch.autoLast : 'Auto') : null;

    return h ('div', { class: 'pre-sws' }, phantom, inst, air, safe, auto);
}

/** The meter for setting Gain (Tom, 10 Dec 2026: "we won't want to be clipping the input ... or not driving it hard enough"): the
    level of this channel's socket exactly as the interface sends it, before Trim and everything else, in dBFS (0 = the most the
    interface can send). The bar is the level now, the line and the figure the loudest since the last tap, and CLIP lights and
    STAYS lit once any sample reached full scale (the rig counts those itself, live ins[].c, so a clip between two looks is never
    missed). A tap on the meter starts the hold and the lamp again. A stereo channel shows the louder of its two sockets.
    It only reads live data the start-up check already had: nothing in the rig is asked for or changed. */
const inHolds = new Map();      // by socket: { top: loudest seen, from: the rig's clip count when last tapped }
function inMeter (c)
{
    const m = GR.state.mixer, ch = m.channels[c];
    if (ch.iem || ch.linked) return null;
    const right = ch.right ? m.channels[ch.right - 1] : null;
    const socks = [ch.socket, right ? right.socket : 0].filter ((s) => s > 0);
    if (! socks.length) return null;

    const marks = [0, -6, -12, -18, -24, -36, -48];
    const fill = h ('i', { class: 'im-fill' }), hold = h ('i', { class: 'im-hold' });
    const bar = h ('div', { class: 'im-bar' }, h ('div', { class: 'im-scale' }, marks.map ((db) =>
    {
        const mark = h ('i', { class: db === -18 ? 'aim' : '' }, h ('b', { text: db === 0 ? '0' : '\u2212' + (-db) }));
        mark.style.bottom = ((db + 60) / 60 * 100) + '%';
        return mark;
    })), fill, hold);
    const val = h ('div', { class: 'im-val', text: '\u2212\u221e' });
    const lamp = h ('b', { class: 'im-clip', text: 'CLIP' });
    const key = socks.join ('+');
    const held = () => { if (! inHolds.has (key)) inHolds.set (key, { top: 0, from: -1 }); return inHolds.get (key); };
    const el = h ('button', { class: 'in-pan in-meter', type: 'button', 'aria-label': 'Input level before Trim. Tap to clear the hold and the clip lamp.',
        onclick: () => { const k = held(); k.top = 0; k.from = -2; follow(); } },
        h ('div', { class: 'gk-cap', text: socks.map (GR.inName).join (' + ') }), lamp, bar, val, h ('span', { class: 'hint', text: 'dBFS' }));

    function follow ()
    {
        const ins = (GR.live || {}).ins || [], k = held();
        let pk = 0, clips = 0;
        ins.forEach ((x) => { if (socks.includes (x.s)) { pk = Math.max (pk, x.pk || 0); clips += x.c || 0; } });
        if (k.from < 0 && (ins.length || k.from === -2)) k.from = clips;     // first sight, or just tapped: clips so far do not count
        k.top = Math.max (k.top, pk);
        const clipped = k.from >= 0 && clips > k.from;
        fill.style.height = (GR.meterPos (pk) * 100) + '%';
        fill.className = 'im-fill' + (pk >= 0.999 ? ' clip' : pk > 0.5 ? ' hot' : '');
        hold.style.bottom = (GR.meterPos (k.top) * 100) + '%';
        hold.style.display = k.top > 0.001 ? '' : 'none';
        val.textContent = k.top > 0.00001 ? (20 * Math.log10 (Math.min (1, k.top))).toFixed (1).replace ('-', '\u2212') : '\u2212\u221e';
        lamp.className = 'im-clip' + (clipped ? ' on' : '');
    }

    follow();
    let waited = 0;       // stops by itself once its page is gone, or if it was never put on one
    const timer = setInterval (() => { if (! el.isConnected) { if (el.wasShown || ++waited > 100) clearInterval (timer); return; } el.wasShown = true; follow(); }, 60);
    return el;
}

/** Three kinds of channel EQ (Tom, 28 Dec 2026: the curve EQ "most often", the two studio equalisers as options; docs/mixer.md,
    "Three kinds of channel EQ"). The EQ's page gets three buttons over it: Curve (the mixer's EQ with its curve), Console and
    Program. Each kind keeps its own settings, so going back finds the curve as it was left. Order `mix.ch`, key `eq`. */
const eqKinds = [{ id: 'curve', label: 'Curve', type: 'mixeq' }, { id: 'console', label: 'Console', type: 'consoleeq' }, { id: 'program', label: 'Program', type: 'programeq' }];
const eqKindItem = (c, ch, i, item) =>
{
    if (! eqKinds.some ((k) => k.type === ch.strip[i].type) || ch.eq === undefined) return item;      // not the EQ's place, or a rig from before
    const pick = (id) =>
    {
        if (id === ch.eq) return;
        GR.send ({ op: 'mix.ch', c, key: 'eq', value: id }, true).then (() => GR.render());
    };
    return Object.assign ({}, item, { label: 'EQ', ico: 'eq', head: () =>
        h ('div', { class: 'eq-kinds', role: 'group', 'aria-label': 'Kind of EQ' }, eqKinds.map ((k) =>
            h ('button', { class: 'btn' + (k.id === ch.eq ? ' on' : ''), 'aria-pressed': k.id === ch.eq ? 'true' : 'false', onclick: () => pick (k.id) }, k.label))) });
};

/** Stereo (Tom, 7 Dec 2026: a duo partner's keyboard on two sockets): one strip and one fader for two sockets. Any channel but an
    in-ear one: press Stereo, pick L from and R from. Inside the rig a spare channel that is not in use carries the right side and
    follows every setting (the rig picks it, ch.right is its number); it has no strip while it does, and no channel beside this one changes. */
function stereoBox (c, under)
{
    const m = GR.state.mixer, ch = m.channels[c], right = ch.right ? m.channels[ch.right - 1] : null;
    // Trial M1 (UI sweep, 1 Jan 2027): IEM and Direct sit in this right-hand box under Mode, so the Input page fits the board.
    under = (under || []).filter (Boolean);
    if (ch.linked) return null;
    if (ch.iem) return under.length ? h ('div', { class: 'in-stereo in-side' }, under) : null;
    const sockets = [{ id: 0, label: 'None' }].concat (GR.inChoices (m.sockets || 16));
    const turn = (on) => GR.send ({ op: 'mix.ch', c, key: 'link', value: on }).then (() => GR.render());
    return h ('div', { class: 'in-stereo' + (ch.link ? ' on' : '') }, h ('div', { class: 'gk-cap', text: 'Mode' }),
        h ('button', { class: 'btn' + (ch.link ? ' on' : ''), 'aria-pressed': ch.link ? 'true' : 'false', onclick: () => turn (! ch.link) }, ch.link ? 'Stereo' : 'Mono'),
        ch.link && right ? h ('div', { class: 'param ch-from' }, h ('label', { text: 'R from' }),
            GR.select (sockets, right.socket || 0, (v) => { right.socket = Number (v); GR.send ({ op: 'mix.ch', c: ch.right - 1, key: 'socket', value: right.socket }, true).then (() => GR.render()); }, 'R from')) : null,
        under.length ? h ('div', { class: 'in-under' }, under) : null);
}

/** The strip's colour (Tom, 23 Dec 2026: Nikayla likes green): a button with the colour on it that opens a sheet of swatches.
    Auto is the colour of its sound, as every channel starts. Saved with the act; looks only. */
function colourButton (c, ch)
{
    if (ch.iem || ch.linked) return null;
    return swatchButton (ch, soundColour (ch), channelColour (ch), (id) => GR.send ({ op: 'mix.ch', c, key: 'colour', value: id }, true));
}

/** The Colour button and its sheet of swatches, for a channel or one of the mixer's effect slots: "it" holds the name and
    the picked colour's id, auto is the colour it has with none picked, now the colour it is drawn in. */
function swatchButton (it, auto, now, send)
{
    const own = GR.stripColours.find ((x) => x.id === it.colour);
    const pick = (id) => { it.colour = id; send (id).then (() => GR.render()); };
    const sheet = () => GR.openSheet ({ small: true, title: 'Colour: ' + it.name, build: (close) => [
        h ('div', { class: 'swatches' },
            h ('button', { class: 'swatch auto' + (own ? '' : ' on'), style: { '--sw': auto || 'var(--muted)' }, onclick: () => { close(); pick (''); } },
                h ('span'), h ('b', { text: 'Auto' })),
            GR.stripColours.map ((x) => h ('button', { class: 'swatch' + (own === x ? ' on' : ''), style: { '--sw': x.colour }, 'aria-label': x.label,
                onclick: () => { close(); pick (x.id); } }, h ('span'), h ('b', { text: x.label })))),
        h ('p', { class: 'hint', text: 'Saved with the act.' }) ] });
    return h ('button', { class: 'btn ch-colour', style: { '--sw': now || 'var(--muted)' }, onclick: sheet },
        h ('small', { text: 'Colour' }), h ('span', { class: 'sw-dot' }), h ('b', { text: own ? own.label : 'Auto' }));
}

/** The colour of one of the mixer's effect slots on every screen (Tom, 28 Dec 2026): the one picked on its page, else the
    colour its name gives it (a slot called "Vocal plate" is the vocal's red, as before), else the screens' plain one. */
const fxColour = (e) =>
{
    const own = GR.stripColours.find ((x) => x.id === e.colour);
    return own ? own.colour : colourOfName (e.name);
};
GR.fxColour = fxColour;

/** A festival direct out (Tom, 18 Dec 2026; docs/mixer.md, "Festival direct outs"): this channel alone, after its effects and
 *  Trim, with its loops, on one of the rig's eight output signals, for a sound crew. Kept with the venue. Each choice says what
 *  is on that socket now; the rig refuses the main mix's socket, and a wedge, fill or In-ears there goes off. */
function directParam (c, ch)
{
    const m = GR.state.mixer;
    if (! m.rigSockets || ch.iem || ch.linked || ! m.outSockets) return null;
    const on = (k) =>       // what socket k (1 to 8) carries now, beside its name
    {
        const d = m.channels.findIndex ((x, i) => i !== c && x.direct === k);
        if (d >= 0) return 'Direct ' + m.channels[d].name;
        const o = m.outputs.findIndex ((x) => x.connected && k >= x.socket && k <= x.socket + (x.pair ? 1 : 0));
        return o >= 0 ? m.outputs[o].name : '';
    };
    const list = [{ id: 0, label: 'Off' }].concat (m.outSockets.slice (0, 8).map ((n, i) => ({ id: i + 1, label: n + (on (i + 1) ? ' \u00b7 ' + on (i + 1) : '') })));
    return h ('div', { class: 'param' }, h ('label', { text: 'Direct' }),
        GR.select (list, ch.direct || 0, (v) => { ch.direct = Number (v);
            GR.send ({ op: 'mix.direct', c, socket: ch.direct }, true).then (() => GR.render()); }, 'Direct'),
        ch.direct && ! ch.directOn ? h ('span', { class: 'hint', text: 'Silent: the main mix is there.' }) : null);
}

/** The signal chain of one mixer channel, top to bottom: the input, its own processing in the order the sound meets it, then where it is sent. */
function channelItems (c)
{
    const m = GR.state.mixer, ch = m.channels[c];
    const set = (key, value) => { GR.sendValue ('ch' + c + key, { op: 'mix.ch', c, key, value }); };
    const setNow = (key, value) => GR.send ({ op: 'mix.ch', c, key, value }, true);

    const iemChoices = [{ id: 0, label: 'Off' }].concat (monitorsOf (m).map ((o, i) => ({ id: i + 1, label: 'Mon ' + (i + 1) + ' ' + o.name })));

    return [
        { ico: 'input', label: 'Input', build: () => [
            h ('div', { class: 'row between ch-top' },
                // The socket the channel listens to (4 Dec 2026): chosen here, so a spare channel can be set up from the board's screen.
                h ('div', { class: 'param ch-from' }, h ('label', { text: ch.link ? 'L from' : 'From' }),
                    GR.select ([{ id: 0, label: 'None' }].concat (GR.inChoices (m.sockets || 16)), ch.socket || 0,
                        (v) => { ch.socket = Number (v); GR.send ({ op: 'mix.ch', c, key: 'socket', value: ch.socket }, true).then (() => GR.render()); }, ch.link ? 'L from' : 'From')),
                // The channel's name, saved with the act, beside the socket (Tom, 11 Dec 2026: a name for one song is off the page, he never
                // needs it; a song file that still has one is obeyed, and then one button here takes it off again).
                h ('button', { class: 'btn ch-name', onclick: () => GR.askName ('Channel ' + (c + 1) + ' name', 'Saved with the act.', ch.actName || '', 'Set',
                    (name) => GR.send ({ op: 'mix.name', c, name })) }, h ('small', { text: 'Name' }), h ('b', { text: ch.actName || ch.name })),
                colourButton (c, ch),
                ch.nameSong ? h ('button', { class: 'btn', title: 'This song calls the channel ' + ch.name, onclick: () => GR.send ({ op: 'mix.name', c, name: '', song: true }) }, 'Song name off') : null,
                h ('label', { class: 'inline' }, ch.on ? 'On' : 'Off', GR.toggle (ch.on, (on) => { ch.on = on; GR.send ({ op: 'mix.ch', c, key: 'on', value: on }); GR.render(); }))),
            // Trim as a fader and Pan as a round knob with a pointer, as on a desk (Tom, 7 Dec 2026). Two quick taps put either back to the middle.
            h ('div', { class: 'in-desk' },
                gainBox (c),
                inMeter (c),
                trimFader ('Trim', ch.trim, -24, 24, (v) => { ch.trim = v; set ('trim', v); }),
                ch.link || ch.linked
                    ? h ('div', { class: 'in-pan fixed' }, h ('div', { class: 'gk-cap', text: 'Pan' }), h ('b', { text: 'L + R' }), h ('span', { class: 'hint', text: 'Stereo' }))
                    : h ('div', { class: 'in-pan' }, GR.gearKnob ({ id: 'pan', label: 'Pan', unit: '', min: -1, max: 1, def: 0 }, ch.pan, (v) => { ch.pan = v; set ('pan', v); },
                        { size: 'L', style: 'black', marks: [{ f: 0, t: 'L' }, { f: 0.5, t: 'C' }, { f: 1, t: 'R' }], say: panText })),
                stereoBox (c, [
                    h ('div', { class: 'param' }, h ('label', { text: 'IEM' }),
                        GR.select (iemChoices, ch.iem || 0, (v) => { ch.iem = Number (v); GR.send ({ op: 'mix.ch', c, key: 'iem', value: ch.iem }, true).then (() => GR.render()); }, 'IEM')),
                    directParam (c, ch) ])) ] },
    ].concat (stripOrder (ch).map ((i) => eqKindItem (c, ch, i, blockItem ('ch' + c + '.' + i, ch.strip[i], {
        rta: { where: 'ch', i: c }, name: ch.name,
        setOn: (on) => GR.send ({ op: 'mix.param', where: 'ch', i: c, slot: i, id: 'on', value: on }, true),
        setParam: (id, value) => GR.sendValue ('chp' + c + '.' + i + id, { op: 'mix.param', where: 'ch', i: c, slot: i, id, value }),
    }, ch.strip[i].type === 'mixcomp' ? () => compKeyRow (c) : undefined))),
    // The de-esser (30 Dec 2026): after every block of the strip, whatever their order, so its page comes after theirs. Slot 9.
    ch.deEsser ? [blockItem ('ch' + c + '.9', ch.deEsser, {
        name: ch.name,
        setOn: (on) => GR.send ({ op: 'mix.param', where: 'ch', i: c, slot: 9, id: 'on', value: on }, true),
        setParam: (id, value) => GR.sendValue ('chp' + c + '.9' + id, { op: 'mix.param', where: 'ch', i: c, slot: 9, id, value }),
    })] : [], [
        // An in-ear channel has one send: its fader, into that singer's in-ears, before any main fader.
        ch.iem ? { ico: 'sends', label: 'IEM', title: iemName (ch) + ' (pre-fader)', build: () => [
            h ('p', { class: 'note iem', text: ch.iemLive ? 'Not in the main mix.' : ((GR.state.mixer.outputs[ch.iem] || {}).inEars || (GR.state.mixer.outputs[ch.iem] || {}).hasEars) ? 'Silent: the voice it copies is off.' : 'Silent: that monitor is set to a wedge.' }),
            // The send, and its own reverb, heard only in these in-ears (30 Nov 2026), as faders side by side (8 Dec 2026).
            h ('div', { class: 'fader-row' },
                sendFader (iemName (ch), 'v-iem', ch.fader, (v) => { ch.fader = v; set ('fader', v); }),
                ch.iemVerb ? [
                    GR.valueFader ({ id: 'rev', label: 'Rev', unit: '', min: 0, max: 100, def: 50, whole: true, kind: 'knob' }, ch.iemVerb.amount, (v) => { ch.iemVerb.amount = v; set ('iemVerbAmount', v); }, { cls: 'v-iem' }),
                    GR.valueFader ({ id: 'decay', label: 'Decay', unit: 's', min: 0.5, max: 5.5, def: 1, kind: 'knob' }, ch.iemVerb.decay, (v) => { ch.iemVerb.decay = v; set ('iemVerbDecay', v); }, { cls: 'v-iem' }),
                    h ('div', { class: 'fader-side' }, h ('label', { class: 'inline' }, 'Rev', GR.toggle (!! ch.iemVerb.on, (on) => { ch.iemVerb.on = on; set ('iemVerb', on); }, 'Rev'))) ] : null) ] }
        : { ico: 'sends', label: 'Sends', build: () => [ oneRowOfSends (h ('div', { class: 'send-faders ch-sends' },
            sendFader ('Main', 'v-main', ch.fader, (v) => { ch.fader = v; set ('fader', v); }),
            monitorsOf (m).map ((o, i) => (ch.monTaken || [])[i]
                ? sendNote (o.name, 'v-mon', 'IEM ch')
                : sendFader (o.name, 'v-mon', ch.mon[i], (v) => { ch.mon[i] = v; set ('mon' + i, v); },
                    ch.monTap ? { value: ch.monTap[i], change: (v) => { ch.monTap[i] = v; setNow ('monTap' + i, v).then (() => GR.render()); } } : null)),
            ownFills (m).map ((x) => sendFader (x.o.name, 'v-fill', fillSend (ch, x.i), (v) => { ch.fill[x.i] = v; set ('fill' + x.i, v); },
                ch.fillTap ? { value: ch.fillTap[x.i], change: (v) => { ch.fillTap[x.i] = v; setNow ('fillTap' + x.i, v); } } : null)),
            m.fx.map ((f, i) => hiddenFx (f) ? null : sendFader (f.name + (ch.fxSong[i] ? ' (song)' : ''), 'v-fx', ch.fx[i], (v) => { ch.fx[i] = v; set ('fx' + i, v); })))),
            // Where this channel's Pre sends to the monitors are taken: only there to choose while one of them is Pre (Tom, 7 Dec 2026).
            ch.monTap && monitorsOf (m).some ((o, i) => ch.monTap[i] && ! (ch.monTaken || [])[i])
                ? h ('div', { class: 'param send-pretap' }, h ('label', { text: 'Pre tap' }),
                    GR.select ([{ id: 0, label: 'In' }, { id: 1, label: 'Post EQ' }, { id: 2, label: 'Post comp' }], ch.preTap === undefined ? 2 : ch.preTap,
                        (v) => { ch.preTap = Number (v); setNow ('preTap', ch.preTap); }, 'Pre tap'))
                : null ] },
    ]);
}

/** One of the mixer's four reverbs and delays, in the order the sound meets it (Tom, 7 Dec 2026): its EQ (with the HPF and
    LPF that were once a filters block of their own), the effect itself, then where it is sent, as upright faders like a channel's. */
/** The reverbs and delays a mixer effect slot may hold, under their two headings (Tom, 28 Dec 2026: any of his reverbs and
    delays in any slot). The rig says which they are: an entry of the effects catalogue with "slot" (Reverb or Delay), which
    comes from the effect's own line in src/effects/Registry.cpp, so a new reverb or delay needs nothing here. */
GR.mixFxGroups = () => [['Reverb', 'Reverbs'], ['Delay', 'Delays'], ['Mod', 'Mod']].map (([slot, label]) => ({ label,
    list: (GR.state.fxCatalogue || []).filter ((t) => t.slot === slot).map ((t) => ({ id: t.id,
        // "Plate reverb" under Reverbs is plain "Plate"
        label: String (t.name).replace (new RegExp ('\\s+' + slot + '$', 'i'), '') || t.name })) })).filter ((g) => g.list.length);

/** Picks which reverb or delay a mixer effect slot holds (mix.fx key type): one drop-down, by kind (Tom, 28 Dec 2026; it
    was a row of buttons, which took a row of the page for every slot). */
const fxTypePick = (f, e) =>
{
    const now = (e.effect[0] || {}).type, groups = GR.mixFxGroups();
    // A slot that holds one the list no longer offers (the spring, from an older act or song) shows it, so nothing reads wrongly.
    const listed = groups.some ((g) => g.list.some ((t) => t.id === now));
    const spatialOk = groups.some ((g) => g.list.some ((t) => t.id === 'classicverb'));
    return h ('label', { class: 'field fx-type' }, 'Type',
        h ('select', { 'aria-label': 'Type', onchange: (ev) =>
        {
            const v = ev.target.value;
            if (v.startsWith ('spatial:')) GR.send ({ op: 'mix.fx', f, key: 'spatial', value: v.slice (8) });
            else if (v !== now) GR.send ({ op: 'mix.fx', f, key: 'type', value: v });
        } },
            listed || ! now ? null : h ('option', { value: now, selected: true }, typeOf (now).name),
            groups.map ((g) => h ('optgroup', { label: g.label }, g.list.map ((t) => h ('option', { value: t.id, selected: t.id === now }, t.label)))),
            // Tom's front, middle, back and room reverbs (28 Dec 2026; docs/mixer.md, "Front, back and room reverbs"): the classic
            // digital reverb set up as that one, a starting point. The drop-down then reads Classic digital, as for any reverb.
            spatialOk ? h ('optgroup', { label: 'Start as' }, ['Front', 'Mid', 'Back', 'Room'].map ((w) => h ('option', { value: 'spatial:' + w.toLowerCase() }, w + ' reverb'))) : null));
};

/** A slot's own name and colour (Tom, 28 Dec 2026: the slots are plain effect slots, his to name and colour like a channel).
    Both are saved with the act. */
const fxNameButtons = (f, e) => [
    h ('button', { class: 'btn ch-name', onclick: () => GR.askName ('FX ' + (f + 1) + ' name', 'Saved with the act.', e.name || '', 'Set',
        (name) => GR.send ({ op: 'mix.name', f, name })) }, h ('small', { text: 'Name' }), h ('b', { text: e.name })),
    swatchButton (e, colourOfName (e.name), fxColour (e), (id) => GR.send ({ op: 'mix.fx', f, key: 'colour', value: id }, true)) ];

/** Remove an effect slot (Tom, 1 Jan 2027: "couldn't find a way to delete them"): the slot is switched off, every channel's send
 *  to it is taken away, it goes back to how a slot starts and it leaves every screen until + FX adds it again. The rig asks first,
 *  and says how many channels send to it. */
function fxRemoveButton (f, e)
{
    const m = GR.state.mixer;
    const sending = m.channels.filter ((ch) => ch.fx[f] > m.offDb).length;
    const text = 'Remove ' + e.name + '? The slot is switched off and cleared, and '
        + (sending ? (sending === 1 ? 'the 1 channel that sends to it stops' : 'the ' + sending + ' channels that send to it stop') + ' sending.' : 'no channel sends to it now.')
        + ' + FX brings a fresh slot back. Save the act to keep it that way.';
    return h ('button', { class: 'btn danger-ghost fx-remove', 'aria-label': 'Remove ' + e.name, onclick: () => GR.ask (text, 'Remove', () =>
        GR.send ({ op: 'mix.fx', f, key: 'remove', value: true }, true).then (() => { GR.ui.mixPage = null; GR.render(); }), { danger: true }) }, 'Remove FX');
}

/** An effect slot's first page, Setup (Tom, 1 Jan 2027: "it needs its own input page ... a little bit more cohesive with the channel
 *  faders"): the slot's own basics before its EQ and the effect itself, laid out as a channel's Input page is: Name, Colour and
 *  On / Off on the top line, Remove at the bottom. Tom is still deciding what else belongs here, so the page is a plain column
 *  that takes more rows. A slot drawn grey on the faders looked no different inside until this page and the note under the head. */
function fxSetupPage (f, e)
{
    return [
        h ('div', { class: 'row between ch-top fx-setup' },
            fxNameButtons (f, e),
            h ('label', { class: 'inline fx-power' }, e.on ? 'On' : 'Off', GR.toggle (e.on, (on) => { e.on = on; GR.send ({ op: 'mix.fx', f, key: 'on', value: on }); GR.render(); }, e.name + ' on or off'))),
        // Save to song and Save as default, together (Tom, 1 Jan 2027): which reverb or delay the slot holds and every setting
        // of it, into the loaded song's file or into Default sounds, which every song without a line of its own uses.
        h ('div', { class: 'row fx-setup-save' },
            h ('button', { class: 'btn', onclick: () => GR.ask ('Save this effect and its settings to the loaded song? The act is not changed.', 'Save', () => GR.send ({ op: 'mix.keepFx', f })) }, 'Save to song'),
            h ('button', { class: 'btn', onclick: () => GR.ask ('Save this effect and its settings as the default? Every song with no effect of its own in this slot then uses it. The act is not changed.', 'Save',
                () => GR.send ({ op: 'mix.keepFx', f, default: true })) }, 'Save as default')),
        fxDuckRow (f, e),
        h ('div', { class: 'row fx-setup-end' },
            h ('button', { class: 'btn fx-reset', onclick: () => GR.ask ('Reset ' + e.name + '? Its name, colour, effect and EQ go back to how a fresh slot starts. Its levels and every channel\'s send to it stay. Save the act to keep it that way.',
                'Reset', () => GR.send ({ op: 'mix.fx', f, key: 'reset', value: true }, true).then (() => GR.render()), { danger: true }) }, 'Reset'),
            fxRemoveButton (f, e)) ];
}

/** Duck (Tom, 1 Jan 2027): a channel that turns this effect down while it sounds, so a reverb or delay dips while he sings
 *  and comes up in the gaps. Key picks the channel (None = no ducking, and then nothing more is drawn); Depth is how far it
 *  dips, Thresh how loud the key must be, Rel how long it takes to come back. The small figure is how far it is down now
 *  (live mix.duck). */
function fxDuckRow (f, e)
{
    const m = GR.state.mixer;
    const set = (key, value) => GR.sendValue ('fx' + f + key, { op: 'mix.fx', f, key, value });
    const keys = [{ id: 0, label: 'None' }].concat (m.channels.map ((ch, c) => ({ ch, c })).filter ((x) => (shownChannel (x.ch) && ! x.ch.iem) || e.duckKey === x.c + 1)
        .map ((x) => ({ id: x.c + 1, label: x.ch.name })));
    const now = h ('span', { class: 'tag dim fx-duck-now', text: '0 dB' });
    if (e.duckKey) GR.onLive = (l) =>
    {
        const d = ((l.mix || {}).duck || [])[f] || 0, text = d < -0.05 ? d.toFixed (1) + ' dB' : '0 dB';
        if (now.textContent !== text) { now.textContent = text; now.className = 'tag fx-duck-now ' + (d < -0.5 ? 'warn' : 'dim'); }
    };
    return h ('div', { class: 'fx-duck' },
        h ('div', { class: 'row fx-duck-top' },
            h ('div', { class: 'param fx-duck-key' }, h ('label', { text: 'Duck key' }),
                GR.select (keys, e.duckKey || 0, (v) => { e.duckKey = Number (v); GR.send ({ op: 'mix.fx', f, key: 'duckKey', value: e.duckKey }, true).then (() => GR.render()); }, 'Duck key')),
            e.duckKey ? now : null),
        ! e.duckKey ? null : h ('div', { class: 'send-faders fx-duck-faders' },
            GR.valueFader ({ id: 'duck' + f, label: 'Depth', unit: 'dB', min: 0, max: 24, def: 6 }, e.duck, (v) => { e.duck = v; set ('duck', v); }),
            GR.valueFader ({ id: 'duckThr' + f, label: 'Thresh', unit: 'dB', min: -60, max: 0, def: -40 }, e.duckThresh, (v) => { e.duckThresh = v; set ('duckThresh', v); }),
            GR.valueFader ({ id: 'duckRel' + f, label: 'Rel', unit: 'ms', whole: true, min: 50, max: 2000, def: 300 }, e.duckRelease, (v) => { e.duckRelease = v; set ('duckRelease', v); })));
}

/** An effect slot's Feeds page (Tom, 1 Jan 2027: "it would be really useful to have that all in one place ... mixing in the effect
 *  on an already somewhat balanced audio mix, rather than having to mix the effect at channel level each time"): every channel's
 *  send to this effect, one fader each, so a feed is brought in or balanced from the effect's side. They are the very sends on each
 *  channel's own Sends page (mix.ch key fxN). Every channel the faders page draws is here, off or on, and a fader fully down is
 *  no send. In-ear channels are left out: they never feed a mixer effect. */
function fxFeedsPage (f, e)
{
    const m = GR.state.mixer;
    const feeds = m.channels.map ((ch, c) => ({ ch, c })).filter ((x) => shownChannel (x.ch) && ! x.ch.iem);
    const inUse = feeds.filter ((x) => x.ch.fx[f] > m.offDb).length;
    return [
        h ('div', { class: 'row between' },
            h ('span', { class: 'hint', text: inUse ? inUse + ' of ' + feeds.length + ' sending' : 'No channel sends here yet' })),
        h ('div', { class: 'send-faders fx-feeds' },
            feeds.map ((x) => sendFader (x.ch.name + (x.ch.fxSong[f] ? ' (song)' : ''), 'v-fx' + (x.ch.on ? '' : ' feed-off'), x.ch.fx[f],
                (v) => { x.ch.fx[f] = v; GR.sendValue ('ch' + x.c + 'fx' + f, { op: 'mix.ch', c: x.c, key: 'fx' + f, value: v }); }))) ];
}

function fxItems (f)
{
    const m = GR.state.mixer, e = m.fx[f];
    const set = (key, value) => GR.sendValue ('fx' + f + key, { op: 'mix.fx', f, key, value });

    return [{ ico: 'input', label: 'Setup', build: () => fxSetupPage (f, e) },
            { ico: 'level', label: 'Feeds', build: () => fxFeedsPage (f, e) }].concat (e.eq.map ((b, i) => blockItem ('mfxeq' + f + '.' + i, b, {
        dyn: { where: 'fx', i: f },
        setOn: (on) => GR.send ({ op: 'mix.param', where: 'fxeq', i: f, slot: i, id: 'on', value: on }, true),
        setParam: (id, value) => GR.sendValue ('mfxeqp' + f + '.' + i + id, { op: 'mix.param', where: 'fxeq', i: f, slot: i, id, value }),
    }))).concat (e.effect.map ((b, i) => blockItem ('mfx' + f + '.' + i, b, {
        setOn: (on) => GR.send ({ op: 'mix.param', where: 'fx', i: f, slot: i, id: 'on', value: on }, true),
        setParam: (id, value) => GR.sendValue ('mfxp' + f + '.' + i + id, { op: 'mix.param', where: 'fx', i: f, slot: i, id, value }),
    }, () => h ('div', { class: 'fx-after' }, fxTypePick (f, e)))), [
        { ico: 'sends', label: 'Sends', build: () => [
            h ('div', { class: 'row between' },
                h ('span', { class: 'hint', text: e.song ? 'Song settings' : 'Act settings' }),
                h ('label', { class: 'inline' }, e.on ? 'On' : 'Off', GR.toggle (e.on, (on) => { e.on = on; GR.send ({ op: 'mix.fx', f, key: 'on', value: on }); GR.render(); }))),
            h ('div', { class: 'send-faders' },
                sendFader ('Main', 'v-main', e.ret, (v) => { e.ret = v; set ('ret', v); }),
                // A monitor's send is also its in-ears' (an In-ears output takes its monitor's sends), so the fader says so while they are live (Tom, 1 Jan 2027).
                // Its in-ears have a fader of their own beside it (Tom, 1 Jan 2027: "separate IEM send levels for FX"). Until that one is
                // moved it sits at the monitor's level and follows it (the monitor's fader reads "+ IEM"); moved, it is its own.
                monitorsOf (m).map ((o, i) =>
                {
                    const ears = m.outputs.some ((x) => x.ears === i + 1 && x.connected);
                    const own = e.ear && e.ear[i] !== null && e.ear[i] !== undefined;
                    return [
                        sendFader (o.name + (ears && ! own ? ' + IEM' : ''), 'v-mon', e.mon[i], (v) => { e.mon[i] = v; set ('mon' + i, v); if (ears && ! own) GR.render(); }),
                        ears ? iemSendFader (o.name, own, own ? e.ear[i] : e.mon[i],
                            (v) => { e.ear = e.ear || []; const was = own; e.ear[i] = v; set ('ear' + i, v); if (! was) GR.render(); },
                            // Twice on it, or Follow, hands it back to the monitor's send (1 Jan 2027: one stray touch had cut it loose for good).
                            () => { e.ear = e.ear || []; e.ear[i] = null; set ('ear' + i, 'monitor'); GR.render(); }) : null ];
                }),
                ownFills (m).map ((x) => sendFader (x.o.name, 'v-fill', fillSend (e, x.i), (v) => { e.fill[x.i] = v; set ('fill' + x.i, v); }))) ] },
    ]);
}

/** A speaker's delay is one knob in milliseconds, and its readout gives the distance beside them (Tom, 7 Dec 2026: no
 *  second control for the same thing). 0.343 m of sound a millisecond; a fill is held back 2 ms more than its distance,
 *  so the band still leads (Mixer.h, fillLeadMs), and its metres leave those out. */
const metresPerMs = 0.343;
const fillLeadMs = 2;
GR.speakerLead = 0;
GR.speakerDelayText = (ms) => Number (ms).toFixed (0) + ' ms · ' + (Math.max (0, ms - GR.speakerLead) * metresPerMs).toFixed (1) + ' m';

function speakerDelayReadout (out)
{
    GR.speakerLead = out.isFill ? fillLeadMs : 0;
    const ms = typeOf ('linedelay').params.find ((p) => p.id === 'ms');
    if (ms) ms.speaker = true;
}

/** Which socket an output leaves on. On the rig's own sockets (Tom, 9 Dec 2026) the main mix, a monitor or a fill picks any of
 *  the four XLR sockets, Out 1, Out 2, Out 3 and Out 4, and then has it to itself; the choice is kept with the venue. The main
 *  mix is on Out 1 + 2, or on one socket, where it is mono; a socket it is on is not offered to the others. The two in-ear
 *  sockets are In-ears 1's and 2's. On the CQ, the test interface, the names are its returns and any output goes anywhere. */
function outSocketParam (o, out)
{
    const m = GR.state.mixer, names = m.outSockets;
    if (! names) return null;
    const label = (i) => names[i] + (out.pair && names[i + 1] ? ' + ' + names[i + 1].replace (/^(Out|Aux|Ret|Main|IEM \d) /, '') : '');
    if (out.locked) return h ('div', { class: 'param' }, h ('label', { text: 'To' }), h ('span', { class: 'hint', text: out.connected ? label ((out.socket || 1) - 1) : 'Off: Direct' }));
    const send = (v) => { out.socket = Number (v); out.connected = out.socket > 0;
        GR.send ({ op: 'mix.out', o, key: 'socket', value: out.socket }, true).then (() => GR.render()); };
    let list;
    const now = out.socket || 0;
    if (m.rigSockets && o === 0)
    {
        // The main mix (Tom, 9 Dec 2026): both of its own sockets, or one socket alone, where it is one signal and the other socket
        // is free for a fill or a wedge. On both it is mono to start, and only there is Stereo offered (Tom, 27 Dec 2026: "mono is
        // the only option if there's only 1 output selected"; two speakers in mono when they cannot be placed for stereo).
        // 9 = on no socket (Tom, 18 Dec 2026: direct outs only at a festival, so the directs can have all four).
        const list = [{ id: 0, label: 'Out 1 + 2' }].concat (names.slice (0, 4).map ((n, i) => ({ id: i + 1, label: n })),
            [{ id: 9, label: 'None (directs only)' }]);
        const pick = (v) =>
        {
            if (Number (v) === 9)
            {
                Object.assign (out, { socket: 0, pair: false, mono: true, connected: false });
                return GR.send ({ op: 'mix.out', o, key: 'socket', value: -1 }, true).then (() => GR.render());
            }
            const id = Number (v), both = id < 1;
            Object.assign (out, { socket: both ? 1 : id, pair: both, mono: true, connected: true });
            (both ? GR.send ({ op: 'mix.out', o, key: 'mono', value: true }, true) : Promise.resolve())
                .then (() => GR.send ({ op: 'mix.out', o, key: 'socket', value: both ? 0 : id }, true)).then (() => GR.render());
        };
        return [h ('div', { class: 'param' }, h ('label', { text: 'To' }), GR.select (list, ! out.connected ? 9 : out.pair ? 0 : out.socket, pick, 'To')),
            out.connected && out.pair ? h ('label', { class: 'inline' }, 'Stereo', GR.toggle (! out.mono, (on) =>
            {
                out.mono = ! on;
                GR.send ({ op: 'mix.out', o, key: 'mono', value: out.mono }, true).then (() => GR.render());
            }, 'Stereo')) : null];
    }
    else if (m.rigSockets)
    {
        const main = m.outputs[0], held = (i) => main.connected && i + 1 >= main.socket && i + 1 <= main.socket + (main.pair ? 1 : 0);
        list = [{ id: 0, label: 'None' }].concat (names.slice (0, 4).map ((n, i) => ({ id: i + 1, label: n })).filter ((x) => ! held (x.id - 1)));
    }
    else
        list = [{ id: 0, label: 'None' }].concat (names.map ((n, i) => ({ id: i + 1, label: label (i) })));
    return h ('div', { class: 'param' }, h ('label', { text: 'To' }), GR.select (list, now, send, 'To'));
}

const outputRun = ['mixcomp', 'buscomp', 'mixeq', 'notches', 'sat', 'inflate', 'limiter', 'linedelay'];
const notchesInUse = (b) => b.on && Object.keys (b.v || {}).some ((k) => /^n\d+g$/.test (k) && Math.abs (b.v[k]) > 0.05);

/** One output: its chain, then its level. */
function outputItems (o)
{
    const m = GR.state.mixer, out = m.outputs[o];
    const setOut = (key, value) => GR.send ({ op: 'mix.out', o, key, value }, true).then (() => GR.render());

    // The order the sound meets them (Tom, 7 Dec 2026; Mixer.h, outputRunOrder): the blocks keep their places in the
    // rig's list, so the orders still name them by those. The notch filters are no longer offered (the EQ does their
    // job): they are drawn only for a venue saved with cuts in them, so those can be seen and switched off.
    return out.chain.map ((b, i) => ({ b, i }))
        .filter ((x) => x.b.type !== 'notches' || notchesInUse (x.b))
        // The inflator is the main output's (Tom, 28 Dec 2026): a monitor, fill or in-ears shows it only if a file switched it on.
        .filter ((x) => x.b.type !== 'inflate' || o === 0 || x.b.on)
        .sort ((x, y) => outputRun.indexOf (x.b.type) - outputRun.indexOf (y.b.type))
        .map (({ b, i }) => blockItem ('out' + o + '.' + i, b, {
        rta: { where: 'out', i: o }, name: out.name,
        setOn: (on) => GR.send ({ op: 'mix.param', where: 'out', i: o, slot: i, id: 'on', value: on }, true),
        setParam: (id, value) => GR.sendValue ('outp' + o + '.' + i + id, { op: 'mix.param', where: 'out', i: o, slot: i, id, value }),
        before: b.type === 'linedelay' ? () => speakerDelayReadout (out) : undefined,
    })).concat ([
        { ico: 'level', label: 'Level', build: () => [
            h ('p', { class: 'hint', text: (out.connected ? '' : 'No output socket set. ') + (out.mono ? 'Mono' : 'Stereo') + (o === 0 || out.isFill ? ' · venue' : ' · monitors') }),
            // The level as a desk fader, with the output's switches beside it (Tom, 8 Dec 2026), in place of a slider lying down.
            h ('div', { class: 'fader-row' },
            sendFader ('Level', o === 0 ? 'v-main' : out.isFill ? 'v-fill' : 'v-mon', out.level, (v) => { out.level = v; GR.sendValue ('out' + o, { op: 'mix.out', o, key: 'level', value: v }); }),
            h ('div', { class: 'fader-side wide' },
            outSocketParam (o, out),
            // On the test interface the main mix has a plain Mono switch; on the rig's own sockets mono or stereo is part of To.
            o === 0 && ! m.rigSockets ? h ('label', { class: 'inline' }, 'Mono', GR.toggle (!! out.mono, (on) => { out.mono = on; setOut ('mono', on); }, 'Mono')) : null,
            // A monitor: wedge or in-ears, and its in-ear channels on and off (one that is off is not drawn on the faders).
            // With its own in-ears output live (the rig's in-ear sockets) it is the wedge, and there is nothing to switch.
            o > 0 && ! out.isFill && ! out.ears ? [
                out.hasEars || m.rigSockets
                    ? h ('p', { class: 'hint', text: 'Wedge. Its in-ears: ' + ((m.outputs.find ((x) => x.ears === o) || {}).name || 'In-ears ' + o) + '.' })
                    : h ('label', { class: 'inline' }, 'IEM', GR.toggle (!! out.inEars, (on) => { out.inEars = on; setOut ('inEars', on); }, 'In-ears')),
                out.inEars ? m.channels.map ((ch, c) => ch.iem === o ? h ('label', { class: 'inline' }, 'IEM ch ' + (c + 1) + ' ' + ch.name,
                    GR.toggle (ch.on, (on) => { ch.on = on; GR.send ({ op: 'mix.ch', c, key: 'on', value: on }, true).then (() => GR.render()); }, ch.name)) : null) : null,
                // The MON knob on the board (Tom, 11 Dec 2026): it turns the wedge or this monitor's in-ears. Only there while the in-ears are.
                out.hasEars ? h ('div', { class: 'param' }, h ('label', { text: 'Knob' }),
                    GR.select ([{ id: 0, label: 'Wedge' }, { id: 1, label: 'IEM' }], out.knobEars ? 1 : 0, (v) => { out.knobEars = v === '1'; setOut ('knob', out.knobEars); }, 'Knob')) : null,
                // Feed (Tom, 14 Dec 2026: one wedge for a duo): its own sends, or the main mix's balance as front of house gets it,
                // with this monitor's own EQ and level. Its in-ears keep their own sends either way.
                h ('div', { class: 'param' }, h ('label', { text: 'Feed' }),
                    GR.select ([{ id: 0, label: 'Own sends' }, { id: 1, label: 'Main mix' }], out.follow ? 1 : 0, (v) => { out.follow = v === '1'; setOut ('follow', out.follow); }, 'Feed')),
                // Pre or Post is each channel's own choice now, under the send's fader on the channel's Sends page (Tom, 7 Dec 2026).
                ! out.follow ? h ('p', { class: 'hint', text: 'Pre or Post: under each send, on the channel\'s Sends page.' }) : null ] : null,
            // In-ears 1 or 2: the in-ear side of one monitor. Its in-ear channels on and off.
            out.ears ? [
                h ('p', { class: 'hint', text: (out.connected ? 'Always on. ' : 'Off while a channel\'s Direct is on this jack. ') + ((m.outputs[out.ears] || {}).name || 'Monitor ' + out.ears) + '\'s sends, with its IEM ch.' }),
                out.connected ? m.channels.map ((ch, c) => ch.iem === out.ears ? h ('label', { class: 'inline' }, 'IEM ch ' + (c + 1) + ' ' + ch.name,
                    GR.toggle (ch.on, (on) => { ch.on = on; GR.send ({ op: 'mix.ch', c, key: 'on', value: on }, true).then (() => GR.render()); }, ch.name)) : null) : null ] : null,
            // A fill: a delayed copy of the main mix, or its own sends (its delay is on its Line delay page).
            out.isFill ? [
                h ('div', { class: 'param' }, h ('label', { text: 'Feed' }),
                    GR.select ([{ id: 1, label: 'Main mix' }, { id: 0, label: 'Own sends' }], out.follow ? 1 : 0, (v) => { out.follow = v === '1'; setOut ('follow', out.follow); }, 'Feed')),
                ! out.follow ? h ('p', { class: 'hint', text: 'Pre or Post: under each send, on the channel\'s Sends page.' }) : null ] : null)) ] },
    ]);
}

/** The page behind a fader's Open button. */
function mixPage (root, page)
{
    const m = GR.state.mixer, kind = page.kind, i = page.i;
    const list = kind === 'ch' ? m.channels : kind === 'fx' ? m.fx : m.outputs;
    const items = kind === 'ch' ? channelItems (i) : kind === 'fx' ? fxItems (i) : outputItems (i);
    const what = kind === 'ch' ? 'channel' : kind === 'fx' ? 'effect' : 'output';

    tint (root, kind === 'ch' ? channelColour (list[i]) : kind === 'fx' ? fxColour (list[i]) : '');
    if (kind === 'ch' && page.order) return mixOrderPage (root, i);

    // The place in the chain is remembered by kind and by name, so stepping to the next channel stays on the
    // same block even where that channel's blocks are in another order.
    GR.ui.mixRail = GR.ui.mixRail || {};
    GR.ui.mixRailName = GR.ui.mixRailName || {};
    if (GR.cameInto ('mix:' + kind)) { GR.ui.mixRail[kind] = 0; GR.ui.mixRailName[kind] = null; }     // from another screen: the first block
    const named = items.findIndex ((it) => it.label === GR.ui.mixRailName[kind]);
    const picked = named >= 0 ? named : GR.clamp (GR.ui.mixRail[kind] || 0, 0, items.length - 1);

    // Stepping from one effect to the next passes over a spare slot that is off (it is on no screen until it is added).
    const fxAt = kind === 'fx' ? list.map ((e, f) => f).filter ((f) => f === i || ! hiddenFx (list[f])) : [];
    const fxSteps = kind === 'fx' ? stepButtons (fxAt.indexOf (i), fxAt.length, (to) => { GR.ui.mixPage = { kind, i: fxAt[to] }; GR.toTop(); GR.render(); }, what) : null;

    root.append (
        pageHead (() => { GR.ui.mixPage = null; GR.toTop(); GR.render(); }, 'Faders', list[i].name + (kind === 'out' ? ' output' : ''),
            (kind === 'ch' ? 'Ch ' : kind === 'fx' ? 'FX ' : 'Out ') + (kind === 'fx' ? (fxAt.indexOf (i) + 1) + '/' + fxAt.length : (i + 1) + '/' + list.length) + (kind === 'ch' && ! isStandardOrder (list[i]) ? ' · ⇅' : ''),
            [kind === 'ch' ? h ('button', { class: 'btn', 'aria-label': 'Order of this channel\'s processing', onclick: () => { GR.ui.mixPage = { kind, i, order: true }; GR.ui.mixMoving = null; GR.toTop(); GR.render(); } }, 'Order')
                : null]
                .concat (kind === 'fx' ? fxSteps : stepButtons (i, list.length, (to) => { GR.ui.mixPage = { kind, i: to }; GR.toTop(); GR.render(); }, what))),
        kind === 'fx' && ! list[i].on ? h ('p', { class: 'note warn fx-off-note', text: 'This effect is switched off, so nothing is heard from it. Switch it on on its Setup page.' }) : null,
        chainPage (items, picked, (n) => { GR.ui.mixRail[kind] = n; GR.ui.mixRailName[kind] = items[n].label; GR.render(); }));
}

/** Rearrange (Tom's end-of-project goal, built 3 Dec 2026, docs/mixer.md "Rearranging a channel"): a channel's
    blocks in a new order, the same way as the Effects screen's Order page: tap a block, then tap its new place.
    Input (Trim) is always first and the sends always last; loops leave and rejoin after the whole chain. The rig
    warms a new order up unheard and fades across to it, so it can be changed while playing. */
function mixOrderPage (root, c)
{
    const m = GR.state.mixer, ch = m.channels[c];
    const order = stripOrder (ch);
    const moving = GR.ui.mixMoving;
    const isMoving = moving !== null && moving !== undefined;
    const toChannel = (label) =>
    {
        GR.ui.mixMoving = null;
        GR.ui.mixPage = { kind: 'ch', i: c };
        if (label) { GR.ui.mixRailName = GR.ui.mixRailName || {}; GR.ui.mixRailName.ch = label; GR.keepBlock(); }
        GR.toTop();
        GR.render();
    };
    const setOrder = async (next) =>
    {
        const r = await GR.send ({ op: 'mix.order', c, order: next }, true);
        if (r && r.ok) ch.order = next;
        GR.render();
    };

    const tapRow = (at) =>
    {
        if (! isMoving) { GR.ui.mixMoving = at; GR.render(); return; }
        GR.ui.mixMoving = null;
        if (moving === at) { GR.render(); return; }
        const next = order.slice();
        next.splice (at, 0, next.splice (moving, 1)[0]);
        setOrder (next);
    };

    const row = (k, at) =>
    {
        const b = ch.strip[k], type = typeOf (b.type), name = shortName (type.name);
        const picked = moving === at, target = isMoving && ! picked;
        return h ('div', { class: 'forder-row' + (picked ? ' moving' : '') + (target ? ' target' : '') + (b.on ? '' : ' off') },
            h ('button', { class: 'forder-main', onclick: () => tapRow (at), 'aria-label': picked ? 'Put ' + type.name + ' back' : target ? 'Move here' : 'Move ' + type.name },
                h ('span', { class: 'forder-n', text: String (at + 1) }),
                h ('span', { class: 'forder-name' }, h ('b', { text: name }), h ('small', { text: picked ? 'Moving' : target ? (at < moving ? '▲ Here' : '▼ Here') : type.name })),
                h ('span', { class: 'bnav-go', text: picked ? '✕' : target ? '⇥' : '⇅' })),
            h ('button', { class: 'forder-led' + (b.on ? ' on' : ''), 'aria-label': type.name + (b.on ? ' on' : ' off'),
                onclick: () => { b.on = ! b.on; GR.send ({ op: 'mix.param', where: 'ch', i: c, slot: k, id: 'on', value: b.on }, true); GR.render(); } }, h ('i'), h ('small', { text: b.on ? 'On' : 'Off' })),
            h ('button', { class: 'btn tiny ghost forder-open', 'aria-label': 'Open ' + type.name, onclick: () => toChannel (name) }, 'Edit'));
    };

    root.append (
        pageHead (() => toChannel(), ch.name, 'Order', 'Ch ' + (c + 1) + ' · ' + (isStandardOrder (ch) ? 'Standard' : 'Rearranged'),
            isStandardOrder (ch) ? null : h ('button', { class: 'btn', onclick: () => GR.ask ('Put this channel\'s processing back in the standard order?', 'Put it back',
                () => setOrder (standardOrder (ch))) }, 'Reset')),
        isMoving && ch.strip[order[moving]]
            ? h ('div', { class: 'note forder-note', text: 'Moving ' + shortName (typeOf (ch.strip[order[moving]].type).name) + ': tap its new place.' }) : null,
        ch.link ? h ('p', { class: 'hint', text: 'Stereo: both sides.' }) : null,
        h ('div', { class: 'forder' },
            h ('div', { class: 'forder-jack', text: 'IN · In ' + ch.socket + ' · Trim' }),
            order.map (row),
            h ('div', { class: 'forder-jack', text: 'OUT · Loops · ' + (ch.iem ? 'IEM' : 'Fader · Sends') })));
}

/** The Venue page (Tom, 4 Dec 2026; docs/mixer.md "What a venue recalls"): pick tonight's venue at soundcheck, start a
 *  return visit from how it was saved or how it was left last time, and save a new one. A venue brings back only what
 *  the room changes: the main EQ, notches, limiter and delay, the fills, and the reverbs and delays with their levels. */
function venueSheet()
{
    // Straight to a block of the main output's page, the EQ full screen (walking the room with the tablet).
    const jump = (block, full) =>
    {
        GR.sheetStack.length = 0;
        GR.ui.mixPage = { kind: 'out', i: 0 };
        GR.ui.mixRail = GR.ui.mixRail || {};
        GR.ui.mixRailName = GR.ui.mixRailName || {};
        // 'block' is the block's place in the rig's list (0 the EQ, 5 the limiter); the page lists them in the order they run
        // since 7 Dec 2026, so find where that block now stands (Tom, 8 Dec: Room EQ opened on the compressor).
        const chain = GR.state.mixer.outputs[0].chain;
        const shown = chain.map ((b, i) => ({ b, i })).filter ((x) => x.b.type !== 'notches' || notchesInUse (x.b))
            .sort ((x, y) => outputRun.indexOf (x.b.type) - outputRun.indexOf (y.b.type));
        GR.ui.mixRail.out = Math.max (0, shown.findIndex ((x) => x.i === block));
        GR.ui.mixRailName.out = null;
        GR.keepBlock();
        GR.ui.eqFull = full ? 'out0.0' : null;
        GR.renderSheets();
        GR.render();
    };

    const forget = forgetPreset;

    GR.openSheet ({ title: 'Venue', build: () =>
    {
        const m = GR.state.mixer, now = m.venue, changed = m.venueChanged;
        const list = m.venueInfo || m.venues.map ((name) => ({ name, saved: '', last: '', hasLast: false }));
        const main = m.outputs[0], limiter = main && main.chain[5];
        const kept = changed && list.some ((v) => v.name === now) ? ' Tonight\'s changes to "' + now + '" are kept as its last time.' : changed ? ' Tonight\'s changes are lost.' : '';
        const load = (v, last) => GR.ask ('Load the venue "' + v.name + '"' + (last ? ' as it was left last time' : ' as it was saved') + '? It fades in over a second and never jumps louder.' + kept,
            'Load it', () => GR.send ({ op: 'mix.preset', kind: 'venue', name: v.name, last }));

        return [
            h ('div', { class: 'card now venue-now' },
                h ('div', { class: 'row between wrap' },
                    h ('b', { class: 'venue-name', text: (now || 'No venue') + (changed ? ' *' : '') }),
                    h ('span', { class: 'row wrap' },
                        h ('button', { class: 'btn', onclick: () => jump (0, true) }, 'Room EQ'),
                        h ('button', { class: 'btn', onclick: () => jump (5, false) }, 'Limiter' + (limiter ? (limiter.on ? ' on' : ' off') : '')))),
                h ('p', { class: 'hint', text: 'Recalls: Main EQ · Notches · Limiter · Delay · Fills · FX + FX level' }),
                h ('p', { class: 'hint', text: 'Act keeps: channels · sends · Main comp · Bus comp · Saturator' }),
                h ('div', { class: 'row wrap' },
                    now ? h ('button', { class: 'btn primary', onclick: () => GR.ask ('Save tonight\'s settings over the venue "' + now + '"?', 'Save', () => GR.send ({ op: 'mix.save', kind: 'venue', name: now })) }, 'Save') : null,
                    h ('button', { class: 'btn' + (now ? '' : ' primary'), onclick: () => GR.askName ('New venue', 'Saved as the room is set now. An existing name is overwritten.', '', 'Save',
                        (name) => GR.send ({ op: 'mix.save', kind: 'venue', name })) }, 'New venue'))),
            list.length ? h ('div', { class: 'venue-list' }, list.map ((v) =>
                h ('div', { class: 'venue-row' + (v.name === now ? ' on' : '') },
                    h ('div', { class: 'venue-what' },
                        h ('b', { text: v.name }),
                        h ('small', { text: [v.saved ? 'Saved ' + v.saved : '', v.hasLast ? 'Last time' + (v.last ? ' ' + v.last : '') : ''].filter (Boolean).join (' · ') })),
                    v.hasLast ? h ('button', { class: 'btn primary', onclick: () => load (v, true) }, 'Last time') : null,
                    h ('button', { class: 'btn' + (v.hasLast ? '' : ' primary'), onclick: () => load (v, false) }, v.hasLast ? 'Saved' : 'Load'),
                    h ('button', { class: 'btn ghost venue-del', 'aria-label': 'Delete ' + v.name, onclick: () => forget ('venue', 'venue', v.name, v.name === now) }, 'Delete'))))
                : h ('p', { class: 'hint', text: 'None saved.' }),
        ];
    } });
}

/** Delete a saved act, venue or monitor set-up (Tom, 8 Dec 2026), after asking. The rig moves the file into a folder called
    Deleted beside it, so nothing is lost for good, and what is loaded stays loaded. */
const forgetPreset = (kind, word, name, inUse) =>
    GR.ask ('Are you sure you want to delete the ' + word + ' "' + name + '"? It leaves this list. '
            + (inUse ? 'It is the one in use now: the rig stays set as it is, and Save would write it again. ' : 'Nothing you hear changes. ')
            + 'A copy is kept on the rig in the folder called Deleted, in case you want it back.',
        'Delete it', () => GR.send ({ op: 'mix.forget', kind, name }, true).then (() => { GR.renderSheets(); GR.render(); }));

function presetSheet()
{
    GR.openSheet ({ title: 'Presets', build: () =>
    {
        const m = GR.state.mixer;

        const row = (kind, title, now, changed, list, recalls) =>
        {
            let pick = list.includes (now) ? now : (list[0] || '');
            return h ('div', { class: 'card' },
                h ('div', { class: 'row between' }, h ('b', { text: title }), h ('span', { class: 'hint', text: (now || 'none') + (changed ? ' *' : '') })),
                recalls ? h ('p', { class: 'hint', text: 'Recalls: ' + recalls }) : null,
                list.length ? h ('div', { class: 'row' },
                    GR.select (list.map ((n) => ({ id: n, label: n })), pick, (v) => { pick = v; }, title),
                    h ('button', { class: 'btn', onclick: () => GR.ask ('Load the ' + title.toLowerCase() + ' "' + pick + '"?' + (changed ? ' Unsaved changes are lost.' : ''), 'Load it',
                        () => GR.send ({ op: 'mix.preset', kind, name: pick })) }, 'Load'),
                    h ('button', { class: 'btn ghost', onclick: () => forgetPreset (kind, title.toLowerCase(), pick, pick === now) }, 'Delete'))
                    : h ('p', { class: 'hint', text: 'None saved.' }),
                h ('div', { class: 'row wrap' },
                    now ? h ('button', { class: 'btn', onclick: () => GR.ask ('Overwrite "' + now + '"?', 'Save', () => GR.send ({ op: 'mix.save', kind, name: now })) }, 'Save') : null,
                    h ('button', { class: 'btn', onclick: () => GR.askName ('Save ' + title.toLowerCase() + ' as', 'An existing name is overwritten.', '', 'Save',
                        (name) => GR.send ({ op: 'mix.save', kind, name })) }, 'Save as')));
        };

        return [
            row ('act', 'Act', m.act, m.actChanged, m.acts, 'channels · names · sends · Main comp · Bus comp · Saturator · fader banks'),
            h ('div', { class: 'card' },
                h ('div', { class: 'row between' }, h ('b', { text: 'Venue' }), h ('span', { class: 'hint', text: (m.venue || 'none') + (m.venueChanged ? ' *' : '') })),
                h ('p', { class: 'hint', text: 'Recalls: Main EQ · Notches · Limiter · Delay · Fills · FX + FX level' }),
                h ('div', { class: 'row wrap' }, h ('button', { class: 'btn primary', onclick: venueSheet }, 'Venues'))),
            row ('monitors', 'Monitors', m.monitors, m.monitorsChanged, m.monitorSets),
        ];
    } });
}

// Tom's own fader banks (5 Dec 2026): a name and up to eight faders, in the order they are tapped. Kept with the act.
const bankFaderName = (key) =>
{
    const m = GR.state.mixer, i = Number (key.replace (/\D+/g, '')), what = key.replace (/\d+$/, '');
    if (what === 'ch')  return m.channels[i] ? m.channels[i].name + (m.channels[i].iem ? ' (IEM)' : '') : '';
    if (what === 'fx')  return m.fx[i] ? m.fx[i].name : '';
    if (what === 'out') return m.outputs[i] ? m.outputs[i].name : '';
    return key === 'bt' ? 'BT' : key === 'foh' && m.foh ? 'FOH' : '';
};

function bankEdit (at)
{
    const m = GR.state.mixer, old = (m.banks || [])[at], max = m.maxBankFaders || 8;
    let name = old ? old.name : '', items = old ? old.items.slice() : [];

    GR.openSheet ({ title: old ? 'Edit bank' : 'New bank', build: (close) =>
    {
        const mx = GR.state.mixer, bt = GR.state.bt;
        const tap = (key) =>
        {
            if (items.includes (key))           items = items.filter ((k) => k !== key);
            else if (items.length >= max)       return GR.toast ('A bank holds up to ' + max + ' faders. Take one out first.', true);
            else                                items.push (key);
            GR.renderSheets();
        };
        const chip = (key, cls) => h ('button', { class: 'chip bank-pick' + (items.includes (key) ? ' on' : '') + (cls ? ' ' + cls : ''), onclick: () => tap (key) },
            items.includes (key) ? h ('b', { class: 'bank-at', text: String (items.indexOf (key) + 1) }) : null, bankFaderName (key));
        // A channel that is not in use tonight (a spare still off, an in-ear channel on a wedge night) is only offered if it is already in the bank.
        const chans = mx.channels.map ((ch, c) => ({ ch, key: 'ch' + c })).filter ((x) => shownChannel (x.ch) || items.includes (x.key));
        const group = (title, chips) => h ('div', { class: 'card' }, h ('b', { text: title }), h ('div', { class: 'chips wrap bank-picks' }, chips));

        return [
            h ('label', { class: 'field' }, 'Name', h ('input', { type: 'text', value: name, maxlength: 16, placeholder: 'Solo', oninput: (ev) => { name = ev.target.value; } })),
            h ('p', { class: 'hint', text: 'Tap in the order you want them, left to right. ' + items.length + ' of ' + max + '.' }),
            // Bluetooth with the inputs, where its fader is since 1 Jan 2027 (it was listed under FX)
            group ('Inputs', chans.map ((x) => chip (x.key, x.ch.iem ? 'iem' : '')).concat ((bt && bt.can) || items.includes ('bt') ? [chip ('bt')] : [])),
            group ('Outputs', (mx.foh ? [chip ('foh', 'foh')] : []).concat (mx.outputs.map ((o, i) => chip ('out' + i)))),      // the FOH fader too (Tom, 18 Dec 2026)
            group ('FX', mx.fx.map ((e, f) => hiddenFx (e) && ! items.includes ('fx' + f) ? null : chip ('fx' + f))),
            h ('div', { class: 'row end' },
                h ('button', { class: 'btn', onclick: close }, 'Cancel'),
                h ('button', { class: 'btn primary', onclick: () =>
                {
                    if (! name.trim()) return GR.toast ('Type a name first.', true);
                    if (! items.length) return GR.toast ('Pick at least one fader for the bank.', true);
                    const i = old ? at : (GR.state.mixer.banks || []).length;
                    close();
                    GR.send ({ op: 'mix.bank', i, name: name.trim(), items }).then ((r) => { if (r && r.ok !== false) { GR.ui.mixLayout = 'custom'; GR.ui.mixBank = 'my' + i; } GR.render(); });
                } }, 'Done')),
        ];
    } });
}

function bankSheet()
{
    GR.openSheet ({ title: 'Fader banks', build: () =>
    {
        const m = GR.state.mixer, list = m.banks || [], max = m.maxBanks || 4;
        return [
            h ('p', { class: 'hint', text: 'Kept with the act' + (m.act ? ' "' + m.act + '"' : '') + (m.actChanged ? ' (not saved yet)' : '') + '.' }),
            list.map ((b, i) => h ('div', { class: 'card' },
                h ('div', { class: 'row between' }, h ('b', { text: b.name }), h ('span', { class: 'hint', text: b.items.length + ' faders' })),
                h ('p', { class: 'hint', text: b.items.map (bankFaderName).filter (Boolean).join (' · ') }),
                h ('div', { class: 'row wrap' },
                    h ('button', { class: 'btn', onclick: () => bankEdit (i) }, 'Edit'),
                    h ('button', { class: 'btn danger-ghost', onclick: () => GR.ask ('Remove the fader bank "' + b.name + '"? No fader moves and no sound changes: only this page of faders goes.', 'Remove it',
                        () => GR.send ({ op: 'mix.bank', i, remove: true }), { danger: true }) }, 'Remove')))),
            list.length ? null : h ('p', { class: 'hint', text: 'None made.' }),
            h ('div', { class: 'row wrap' },
                list.length < max ? h ('button', { class: 'btn primary', onclick: () => bankEdit (-1) }, 'New bank') : h ('span', { class: 'hint', text: 'Room for ' + max + '.' }),
                m.act && m.actChanged ? h ('button', { class: 'btn', onclick: () => GR.ask ('Overwrite the act "' + m.act + '"? It saves the whole act as it is now, not only the banks.', 'Save',
                    () => GR.send ({ op: 'mix.save', kind: 'act', name: m.act })) }, 'Save act') : null),
        ];
    } });
}

// The fader that is picked moves by the Adjust knob (ENC 6) and its stand-ins, the arrow keys and a mouse wheel
// (GR.adjustable in core.js). The four step buttons under the faders that stood in for the knob are gone (Tom, 23 Dec 2026:
// the faders get their height); the top bar's Adj box names the picked fader and its level.
/** A bank tab's name: "In 1-5", or "Out 9" for a tab of one fader (never "Out 9-9"). */
const bankSpan = (what, a, b) => what + ' ' + a + (b > a ? '-' + b : '');

GR.screens.mixer = (root) =>
{
    const m = GR.state.mixer;

    if (! m.on)
    {
        root.append (h ('section', { class: 'card' },
            h ('h2', { text: 'Mixer off' }),
            h ('button', { class: 'btn primary', onclick: () => GR.ask ('Switch the mixer on? What you hear changes at once: the rig starts mixing the channels to its outputs.', 'Switch the mixer on',
                () => GR.send ({ op: 'mix.on', on: true })) }, 'Mixer on')));
        return;
    }

    const page = GR.ui.mixPage;
    if (page && (page.kind === 'ch' ? m.channels : page.kind === 'fx' ? m.fx : m.outputs)[page.i]) return mixPage (root, page);
    GR.ui.mixPage = null;
    root.classList.add ('faders', 'strip-fit');     // the scroll strip only while the faders page scrolls (GR.fitStrip)

    // Three banks of faders, as on the CQ: the inputs, the mixer's effects, the outputs.
    // An upright phone has room for five faders wide enough for a thumb, so there the inputs take two banks.
    const narrow = window.matchMedia && window.matchMedia ('(max-width: 520px)').matches;
    const per = narrow ? 5 : 8;
    // An in-ear channel is left out unless the gig is on in-ears and it is on (Tom, 29 Nov 2026).
    // Bluetooth's fader is the last of the inputs (Tom, 1 Jan 2027: "that Bluetooth fader should probably go in the input
    // section"; it was beside the effects' returns): the phone's sound is a source, like a channel. Only on a rig that can play it.
    // Bluetooth is drawn after the last channel of the last Inputs tab and is left out of the count of faders that makes
    // the tabs (1 Jan 2027): counted as a channel it filled the row, so "+ Ch" never showed, and a spare channel switched
    // on gave the board's screen a second Inputs tab holding Bluetooth alone.
    const btCan = !! (GR.state.bt && GR.state.bt.can);
    const shown = m.channels.map ((ch, c) => ({ ch, c })).filter ((x) => shownChannel (x.ch));
    const inBanks = [];
    for (let from = 0; from < Math.max (shown.length, btCan ? 1 : 0); from += per)
        inBanks.push ({ id: 'in' + inBanks.length, from, to: Math.min (shown.length, from + per),
                        label: shown.length <= per ? 'Inputs' : bankSpan ('In', from + 1, Math.min (shown.length, from + per)) });
    // Tom's own banks come first (5 Dec 2026): the faders he reaches for in a gig, on one page, and the page opens on the first.
    // Tom's own banks (5 Dec 2026): the faders he reaches for in a gig. As on the CQ, one button swaps the row of tabs between
    // his own (Custom) and the usual three (Standard). With banks made the screen opens on Custom; a new act has none, so Standard.
    // On an upright phone a bank of more than five faders takes two tabs, so every fader stays wide enough for a thumb.
    const myBanks = [];
    (m.banks || []).forEach ((b, i) =>
    {
        const pages = Math.max (1, Math.ceil (b.items.length / per));
        for (let pg = 0; pg < pages; ++pg)
            myBanks.push ({ id: 'my' + i + (pg ? '.' + pg : ''), label: b.name + (pages > 1 ? ' ' + (pg + 1) : ''), mine: b, at: i, items: b.items.slice (pg * per, (pg + 1) * per) });
    });
    if (GR.ui.mixLayout !== 'custom' && GR.ui.mixLayout !== 'standard') GR.ui.mixLayout = myBanks.length ? 'custom' : 'standard';
    const custom = GR.ui.mixLayout === 'custom' && myBanks.length > 0;
    // The outputs on an upright phone (Tom, 11 Dec 2026: eight faders across were too crammed to use): two tabs, as the inputs
    // have. The FOH fader is the first of them. Every other screen keeps the one Outputs tab.
    const outCount = m.outputs.length + (m.foh ? 1 : 0);
    const outBanks = [];
    for (let from = 0; from < outCount; from += per)
        outBanks.push ({ id: 'out' + (from ? '.' + outBanks.length : ''), from, to: Math.min (outCount, from + per),
                         label: outCount <= per ? 'Outputs' : bankSpan ('Out', from + 1, Math.min (outCount, from + per)) });
    // The FX bank: the effect slots in use (a spare one, FX 5 to 8, only once it is switched on), and + FX while a
    // spare slot is left. On an upright phone five to a tab, so a second tab is only there once there are more than five to
    // show (Tom, 28 Dec 2026); every other screen has them all in one row.
    const fxShown = m.fx.map ((e, f) => ({ e, f })).filter ((x) => ! hiddenFx (x.e)).map ((x) => ({ fx: x }));
    const spareFx = m.fx.findIndex (hiddenFx);
    // + FX is a place in the row where there is room for it; on an upright phone it is a small button beside "Returns to",
    // so it never takes a fader's place or pushes the faders onto a second tab by itself.
    if (spareFx >= 0 && ! narrow) fxShown.push ({ add: true });
    const addFx = () => { m.fx[spareFx].on = true; GR.send ({ op: 'mix.fx', f: spareFx, key: 'on', value: true }); GR.ui.mixPage = { kind: 'fx', i: spareFx }; GR.toTop(); GR.render(); };
    const fxPer = narrow ? per : fxShown.length || 1;
    // One FX tab however many pages (Tom, 28 Dec 2026: tabs squashed too small to press are worse than a second tap): with
    // more than five to show the tab reads "FX 1/2", and a tap on it while it is lit turns to the next page.
    const fxPages = [];
    for (let from = 0; from < Math.max (1, fxShown.length); from += fxPer)
        fxPages.push (fxShown.slice (from, from + fxPer));
    const fxPage = GR.clamp (GR.ui.mixFxPage || 0, 0, fxPages.length - 1);
    const fxTab = { id: 'fx', items: fxPages[fxPage], label: fxPages.length > 1 ? 'FX ' + (fxPage + 1) + '/' + fxPages.length : 'FX',
                    flip: fxPages.length > 1 ? () => { GR.ui.mixFxPage = (fxPage + 1) % fxPages.length; GR.render(); } : null };
    const banks = custom ? myBanks : inBanks.concat ([fxTab], outBanks);
    const tab = banks.some ((b) => b.id === GR.ui.mixBank) ? GR.ui.mixBank : banks[0].id;
    const outBank = custom ? null : outBanks.find ((b) => b.id === tab);
    const fxBank = ! custom && tab === 'fx' ? fxTab : null;
    const bank = outBank ? 'out' : tab;       // 'out' for either page of the outputs: everything below asks only "the outputs?"
    const inBank = inBanks.find ((b) => b.id === bank && ! custom);
    const myTab = custom ? myBanks.find ((b) => b.id === bank) : null;
    const mine = myTab ? myTab.mine : null;

    const views = mixViews();
    if (! views.some ((v) => v.id === GR.ui.mixView)) GR.ui.mixView = 'main';
    // Sends on faders on one of Tom's own banks too (Tom, 21 Dec 2026): its channels and returns show their sends to the mix
    // picked, as on the Inputs and FX tabs; its outputs, the FOH fader and Bluetooth are always their own level, as on the CQ.
    const view = GR.ui.mixView, kind = view.replace (/\d+$/, ''), n = Number (view.replace (/\D+/g, '')) || 0;
    const viewNow = views.find ((v) => v.id === view);
    const meters = { ch: [], fx: [], out: [], gr: [] };
    const built = {};       // strip key -> { el, o }

    const showPicked = () =>
    {
        Object.keys (built).forEach ((k) => built[k].el.classList.toggle ('picked', k === GR.ui.mixSel));
    };

    const pick = (key) => { GR.ui.mixSel = key; showPicked(); if (GR.adj.key !== 'mix:' + key) GR.pickAdjust ('mix:' + key); };

    function nudge (d)
    {
        const p = built[GR.ui.mixSel];
        if (! p) return;
        const v = GR.stepDb (p.o.db, d);
        p.o.db = v;
        p.o.change (v);
        GR.render();
    }

    const strip = (o) =>
    {
        const f = GR.fader (o.db, (v) => { o.db = v; o.change (v); if (GR.ui.mixSel === o.key) showPicked(); }, { cls: o.cls });
        if (o.meter) o.meter (f.meter);
        const gr = h ('div', { class: 'gr', title: 'GR' }, h ('i'));
        if (o.gr) o.gr (gr.firstChild);

        const el = h ('div', { class: 'strip' + (o.dim ? ' dim' : '') + (o.cls ? ' ' + o.cls : ''), onpointerdown: () => pick (o.key) },
            h ('div', { class: 'strip-name' }, o.name, o.sub ? h ('small', { text: o.sub }) : null),
            o.open ? h ('button', { class: 'strip-open', onclick: o.open, 'aria-label': 'Open ' + o.name }, 'Open') : h ('div', { class: 'strip-open none' }),
            o.gr ? gr : h ('div', { class: 'gr none' }),
            f,
            // On a monitor's or fill's sends: a red strip under the fader of a channel whose send there is Pre (Tom, 7 Dec 2026, the red his Wing uses).
            ! ((inBank || mine) && (kind === 'mon' || kind === 'fill')) ? null : h ('div', { class: 'pre-strip' + (o.pre ? ' on' : ''), title: o.pre ? 'This send is Pre' : 'This send is Post', text: o.pre ? 'PRE' : '' }),
            o.mute ? h ('button', { class: 'mute' + (o.muted ? ' on' : '') + (o.muteCls ? ' ' + o.muteCls : ''), onclick: o.mute }, o.muteLabel || 'Mute') : h ('div', { class: 'mute none' }));

        tint (el, o.colour);
        built[o.key] = { el, o };
        GR.adjustable (el, o.name, { key: 'mix:' + o.key, text: () => GR.db (o.db), onPick: () => pick (o.key),
                                    step: (dir, fine) => { GR.ui.mixSel = o.key; nudge (dir * (fine ? 0.1 : 1)); } });
        return el;
    };

    const strips = [];

    const chStrip = (ch, c) =>
        {
            // An in-ear channel's fader is always its send into that singer's in-ears, whatever the faders show.
            const own = ch.iem ? 'main' : kind;
            const key = own === 'main' ? 'fader' : own === 'mon' ? 'mon' + n : own === 'fill' ? 'fill' + n : 'fx' + n;
            const taken = own === 'mon' && (ch.monTaken || [])[n];
            const db = own === 'main' ? ch.fader : own === 'mon' ? ch.mon[n] : own === 'fill' ? fillSend (ch, n) : ch.fx[n];

            strips.push (strip ({
                key: 'ch' + c, name: ch.name, db: taken ? m.offDb : db, dim: ! ch.on || ch.mute || taken, colour: ch.iem ? '' : channelColour (ch), cls: ch.iem ? 'iem' : '',
                sub: ch.iem ? iemName (ch) : ! ch.on ? 'off' : taken ? 'IEM ch' : kind === 'fx' && ch.fxSong[n] ? 'song' : ch.link ? 'stereo' : '',
                change: (v) =>
                {
                    if (taken) return;
                    if (own === 'main') ch.fader = v; else if (own === 'mon') ch.mon[n] = v; else if (own === 'fill') { fillSend (ch, n); ch.fill[n] = v; } else ch.fx[n] = v;
                    GR.sendValue ('ch' + c + key, { op: 'mix.ch', c, key, value: v });
                },
                open: () => { GR.ui.mixPage = { kind: 'ch', i: c }; GR.toTop(); GR.render(); },
                meter: (el) => { meters.ch[c] = el; },
                gr: (el) => { meters.gr[c] = el; },
                mute: () => { ch.mute = ! ch.mute; GR.send ({ op: 'mix.ch', c, key: 'mute', value: ch.mute }, true); GR.render(); },
                muted: ch.mute,
                pre: own === 'mon' ? (taken || ! ch.monTap ? false : ch.monTap[n] === 1) : own === 'fill' ? !! (ch.fillTap && ch.fillTap[n] === 1) : false,
            }));
        };

    const fxStrip = (e, f) =>
        {
            const toMon = kind === 'mon', toFill = kind === 'fill', key = toMon ? 'mon' + n : toFill ? 'fill' + n : 'ret';
            strips.push (strip ({
                key: 'fx' + f, name: e.name, cls: 'fxret', colour: fxColour (e), db: toMon ? e.mon[n] : toFill ? fillSend (e, n) : e.ret, dim: ! e.on, sub: e.on ? '' : 'OFF',
                change: (v) => { if (toMon) e.mon[n] = v; else if (toFill) { fillSend (e, n); e.fill[n] = v; } else e.ret = v; GR.sendValue ('fx' + f + key, { op: 'mix.fx', f, key, value: v }); },
                open: () => { GR.ui.mixPage = { kind: 'fx', i: f }; GR.toTop(); GR.render(); },
                meter: (el) => { meters.fx[f] = el; },
            }));
        };


    // Bluetooth on its own fader (Tom, 5 Dec 2026): the phone's sound, to the main output only, so it is drawn
    // beside the effects' returns while the faders show the main mix. Only on a rig that can play it.
    const bt = GR.state.bt;
    const btStrip = () =>
        strips.push (strip ({
            key: 'bt', name: 'BT', cls: 'fxret bt', colour: '', db: bt.level, dim: ! bt.on, sub: bt.on ? 'phone' : 'off',
            change: (v) => { bt.level = v; GR.sendValue ('btlevel', { op: 'bt.level', value: v }); },
            meter: (el) => { meters.bt = el; },
            mute: () => { bt.on = ! bt.on; GR.send ({ op: 'bt.on', on: bt.on }, true); GR.render(); },
            muted: bt.on, muteLabel: 'On', muteCls: 'bt-on',
        }));

    // The inputs: every channel, then Bluetooth, which goes to the main output only and so is drawn only while the faders show the main mix.
    const lastIn = inBank && inBank === inBanks[inBanks.length - 1];
    if (inBank)
        shown.forEach ((x, at) => { if (at >= inBank.from && at < inBank.to) chStrip (x.ch, x.c); });
    if (lastIn && btCan && kind === 'main') btStrip();
    // In a monitor's or an effect's sends Bluetooth's place stays, empty, so no strip moves sideways from the main mix's view.
    else if (lastIn && btCan) strips.push (h ('div', { class: 'strip-gap', 'aria-hidden': 'true' }));

    // After the last input strip: the way to a spare channel that is still off (its page has From and On). Counted against
    // the channel strips only, never Bluetooth's.
    const spareAt = m.channels.findIndex (hiddenSpare);
    if (lastIn && spareAt >= 0 && inBank.to - inBank.from < per)
        strips.push (h ('button', { class: 'btn ghost add-ch', title: 'Set up a spare channel', onclick: () => { GR.ui.mixPage = { kind: 'ch', i: spareAt }; GR.toTop(); GR.render(); } },
            h ('b', { text: '+ Ch' }), h ('small', { text: m.channels.filter (hiddenSpare).length + ' spare' })));

    if (fxBank)
        fxBank.items.forEach ((it) =>
        {
            if (it.fx) fxStrip (it.fx.e, it.fx.f);
            // The way to a spare effect slot that is still off: it is switched on and its page opens (Type, Name, Colour).
            else strips.push (h ('button', { class: 'btn ghost add-ch', title: 'Add an effect slot',
                onclick: addFx },
                h ('b', { text: '+ FX' }), h ('small', { text: m.fx.filter (hiddenFx).length + ' spare' })));
        });

    const outStrip = (out, o) =>
        {
            strips.push (strip ({
                key: 'out' + o, name: out.name, cls: 'master', db: out.level, dim: out.mute,
                sub: ! out.connected ? 'no socket' : out.isFill ? (out.follow ? 'delay' : 'aux') : o > 0 && (out.inEars || out.ears) ? 'IEM' : '',
                change: (v) => { out.level = v; GR.sendValue ('out' + o, { op: 'mix.out', o, key: 'level', value: v }); },
                open: () => { GR.ui.mixPage = { kind: 'out', i: o }; GR.toTop(); GR.render(); },
                meter: (el) => { meters.out[o] = el; },
                mute: () => { out.mute = ! out.mute; GR.send ({ op: 'mix.out', o, key: 'mute', value: out.mute }, true); GR.render(); },
                muted: out.mute,
            }));
        };

    // The FOH fader (Tom, 10 Dec 2026): one level and one mute over the main mix and both fills. No page of its own: it has no processing.
    const fohStrip = () =>
        strips.push (strip ({
            key: 'foh', name: 'FOH', cls: 'master foh', db: m.foh.level, dim: m.foh.mute, sub: 'main + fills',
            change: (v) => { m.foh.level = v; GR.sendValue ('foh', { op: 'mix.foh', key: 'level', value: v }); },
            mute: () => { m.foh.mute = ! m.foh.mute; GR.send ({ op: 'mix.foh', key: 'mute', value: m.foh.mute }).then (() => GR.render()); },
            muted: m.foh.mute,
        }));

    if (! custom && bank === 'out')
    {
        // (the page of them this tab holds: all of them, but on an upright phone)
        const all = (m.foh ? [fohStrip] : []).concat (m.outputs.map ((out, o) => () => outStrip (out, o)));
        all.slice (outBank.from, outBank.to).forEach ((add) => add());
    }

    // One of Tom's own banks: its faders in his order. One that is not there on this rig (Bluetooth on a laptop) is left out.
    if (mine)
        myTab.items.forEach ((key) =>
        {
            const i = Number (key.replace (/\D+/g, '')), what = key.replace (/\d+$/, '');
            if (what === 'ch' && m.channels[i])         { if (! m.channels[i].linked) chStrip (m.channels[i], i); }
            else if (what === 'fx' && m.fx[i])          fxStrip (m.fx[i], i);
            else if (what === 'out' && m.outputs[i])    outStrip (m.outputs[i], i);
            else if (what === 'bt' && bt && bt.can)     btStrip();
            else if (key === 'foh' && m.foh)            fohStrip();
        });

    const limit = h ('span', { class: 'tag lim-tag' });      // one fixed width (Tom, 11 Dec 2026): the figure changing must not move the page

    // What the faders send to only matters to the inputs and the effects; an output's fader is its own level.
    const onFx = ! custom && bank === 'fx';
    const sendViews = onFx ? views.filter ((v) => ! v.id.startsWith ('fx')) : views;
    const sendsRow = ! custom && bank === 'out' ? h ('p', { class: 'hint sends-none', text: 'Output levels' })
        : mine ? h ('div', { class: 'sends mine' },
                    h ('div', { class: 'sends-line' },
                        GR.chips (views, view, (id) => { GR.ui.mixView = id; GR.render(); }, 'scroll'),
                        h ('button', { class: 'btn tiny', onclick: () => bankEdit (myTab.at) }, 'Edit bank')))
        : h ('div', { class: 'sends' },
            h ('span', { class: 'hint', text: onFx ? 'Returns to' : 'Sends on faders' }),
            onFx && narrow && spareFx >= 0
                ? h ('div', { class: 'sends-line' },         // on the chips' own line, so no row is added and the faders keep their length
                    GR.chips (sendViews, kind === 'fx' ? 'main' : view, (id) => { GR.ui.mixView = id; GR.render(); }, 'scroll'),
                    h ('button', { class: 'btn tiny add-fx', title: 'Add an effect slot', onclick: addFx }, '+ FX'))
                : GR.chips (sendViews, onFx && kind === 'fx' ? 'main' : view, (id) => { GR.ui.mixView = id; GR.render(); }, 'scroll'));

    const bankTabs = h ('div', { class: 'banks', role: 'tablist', 'aria-label': 'Fader banks' }, banks.map ((b) =>
        h ('button', { class: 'bank' + (b.id === tab ? ' on' : '') + (b.mine ? ' mine' : ''), role: 'tab', 'aria-selected': b.id === tab ? 'true' : 'false', onclick: () => { if (b.id === tab && b.flip) return b.flip(); GR.ui.mixBank = b.id; GR.render(); } }, b.label)));
    // Custom / Standard: lit while the tabs are Tom's own. With no bank made yet it goes straight to making one.
    bankTabs.append (h ('button', { class: 'bank layout' + (custom ? ' on' : ''), 'aria-pressed': custom ? 'true' : 'false', title: 'Your own banks, or the standard three',
        onclick: () =>
        {
            if (! myBanks.length) return bankEdit (-1);
            GR.ui.mixLayout = custom ? 'standard' : 'custom';
            GR.ui.mixBank = null;
            GR.render();
        } }, 'Custom'));
    bankTabs.style.gridTemplateColumns = 'repeat(' + banks.length + ', minmax(0, 1fr)) minmax(64px, 0.5fr)';
    if (custom) bankTabs.classList.add ('has-mine');
    const stripsRow = h ('div', { class: 'strips ' + (bank === 'out' && ! mine ? 'v-main' : bank === 'fx' && kind === 'fx' ? 'v-main' : viewNow.cls) }, strips);
    stripsRow.style.gridTemplateColumns = 'repeat(' + Math.max (per, strips.length) + ', minmax(0, 1fr))';

    // Too many tabs for the row beside the tools (a phone on its side with two pages of inputs and of outputs, Tom 21 Dec 2026):
    // the tabs then take the whole width and the tools a row of their own under them, so every tab stays wide enough to tap.
    const mixTop = h ('div', { class: 'mix-top' });
    const phoneSide = window.matchMedia ('(orientation: landscape) and (max-height: 520px)').matches;
    const mixerOff = () => GR.ask ('Switch the mixer off? The rig goes back to sounding exactly as it did without a mixer, at once.', 'Switch the mixer off',
        () => GR.send ({ op: 'mix.on', on: false }), { danger: true });
    const moreSheet = () => GR.openSheet ({ small: true, title: 'More', build: (close) => [
        h ('div', { class: 'mix-more-list' },
            h ('button', { class: 'btn', onclick: () => { close(); bankSheet(); } }, 'Banks'),
            h ('button', { class: 'btn mute-in' + (m.inMute ? ' on' : ''), 'aria-pressed': m.inMute ? 'true' : 'false',
                onclick: () => { m.inMute = ! m.inMute; GR.send ({ op: 'mix.muteIn', on: m.inMute }).then (() => { GR.render(); GR.renderSheets(); }); } }, 'Mute in'),
            h ('span', { class: 'tag lim-tag lim-more ' + limit.className.replace ('tag lim-tag', '').trim(), text: limit.textContent || 'Lim 0.0 dB' }),
            h ('button', { class: 'btn ghost', onclick: () => { close(); mixerOff(); } }, 'Mixer off')) ] });
    (root.settle = root.settle || []).push (() =>
    {
        const wraps = (b) => { const r = document.createRange(); r.selectNodeContents (b); return r.getClientRects().length > 1; };
        const tabsNow = [...mixTop.querySelectorAll ('.bank:not(.layout)')];
        if (tabsNow.some ((b) => b.clientWidth < 64 || b.scrollWidth > b.clientWidth + 1 || wraps (b))) mixTop.classList.add ('stacked');
        // Judged in the stand-in typeface the first time, the tabs looked too wide and stacked, then jumped once the desk
        // typeface came: looked at again, once, when it has loaded.
        if (document.fonts && ! deskFontAsked && ! document.fonts.check ('700 13px Desk'))
        {
            deskFontAsked = true;
            document.fonts.load ('700 13px Desk').then (() => { if (GR.ui.tab === 'mixer') GR.render(); }, () => {});
        }
    });

    root.append (
        m.warnings.map ((w) => h ('div', { class: 'note warn', text: w })),
        // The tools sit beside the bank tabs (Tom, 7 Dec 2026: beside the send choices they hid the last of them), so the
        // row of send choices has the whole width to itself and every choice can be read.
        ((...kids) => { mixTop.append (...kids); return mixTop; }) (bankTabs,
            h ('div', { class: 'mix-bar-tools' },
                h ('button', { class: 'btn mix-presets', onclick: presetSheet, title: (m.act || 'no act') + ' / ' + (m.venue || 'no venue') },
                    h ('b', { text: 'Presets' }), h ('small', { class: 'setups-now', text: (m.act || 'no act') + ' / ' + (m.venue || 'no venue') })),
                h ('button', { class: 'btn mix-banks', onclick: bankSheet, title: 'Your own fader banks' }, 'Banks'),
                // Mute inputs, for a set break: every channel's live sound, never the break music or Bluetooth. Lit red while on.
                h ('button', { class: 'btn mute-in' + (m.inMute ? ' on' : ''), 'aria-pressed': m.inMute ? 'true' : 'false', title: 'Mute every input for a break',
                               onclick: () => { m.inMute = ! m.inMute; GR.send ({ op: 'mix.muteIn', on: m.inMute }).then (() => GR.render()); } }, 'Mute in'),
                limit,
                h ('button', { class: 'btn tiny ghost mix-off', onclick: mixerOff }, 'Mixer off'),
                // Trial M4 (UI sweep, 1 Jan 2027): on a phone on its side Banks, Mute in, Lim and Mixer off are in this More sheet,
                // so the tabs, Presets and More are one row and the faders get the room back. Elsewhere More is not drawn.
                h ('button', { class: 'btn mix-more' + (m.inMute ? ' muted' : ''), onclick: moreSheet }, 'More'))),
        // Trial M4: on a phone on its side the send choices join the top row too (a strip that scrolls sideways).
        phoneSide ? null : h ('div', { class: 'mix-bar' }, sendsRow),
        stripsRow);
    if (phoneSide) mixTop.insertBefore (h ('div', { class: 'mix-bar mix-bar-up' }, sendsRow), mixTop.querySelector (':scope > .mix-bar-tools'));

    if (! built[GR.ui.mixSel]) GR.ui.mixSel = null;
    showPicked();

    GR.onLive = (l) =>
    {
        if (! l.mix) return;
        const set = (el, peak) => { if (el) { el.style.height = (GR.meterPos (peak) * 100) + '%'; el.className = peak >= 0.98 ? 'clip' : peak > 0.5 ? 'hot' : ''; } };
        meters.ch.forEach ((el, c) => set (el, l.mix.ch[c]));
        meters.fx.forEach ((el, f) => set (el, l.mix.fx[f]));
        if (meters.bt && l.bt) set (meters.bt, l.bt.peak);
        meters.gr.forEach ((el, c) => { if (el) el.style.width = GR.clamp (Math.abs (l.mix.gr[c] || 0) / 18, 0, 1) * 100 + '%'; });
        meters.out.forEach ((el, o) => set (el, Math.max (l.mix.out[o][0], l.mix.out[o][1])));
        const lim = l.mix.limit || 0;
        limit.textContent = l.mix.guard ? 'Level guard tripped' : lim < -0.5 ? 'Lim ' + lim.toFixed (1) + ' dB' : 'Lim 0.0 dB';
        limit.className = 'tag lim-tag' + (l.mix.guard ? ' bad' : lim < -0.5 ? ' warn' : ' dim');
        document.querySelectorAll ('.lim-more').forEach ((e) => { e.textContent = limit.textContent; e.className = limit.className + ' lim-more'; });
    };
};

// ---------------------------------------------------------------- Tools: the tuner, the break music, the venue knob

GR.screens.tools = (root) =>
{
    const s = GR.state, tu = s.tuner, bm = s.breakMusic;
    const live0 = GR.live || {};
    const sockets = [{ id: -1, label: 'Auto (guitar being played)' }].concat ((s.effects.chains || []).map ((ch) => ({ id: ch.socket - 1, label: ch.name + ' (' + GR.inName (ch.socket) + ')' })));
    if (! sockets.some ((x) => x.id === tu.socket)) sockets.push ({ id: tu.socket, label: GR.inName (tu.socket + 1) });

    // ---- the tuner ----
    const note = h ('div', { class: 'tuner-note', text: '--' });
    const words = h ('div', { class: 'tuner-words hint' });
    const needle = h ('i');
    const tunerOn = !! (live0.tuner && live0.tuner.on);
    const tunerBody = h ('div', { class: 'tuner' + (tunerOn ? '' : ' off') }, note, h ('div', { class: 'tuner-bar' }, h ('b'), needle), words);

    // ---- the break music ----
    let pick = GR.ui.breakPick && bm.mixes.includes (GR.ui.breakPick) ? GR.ui.breakPick : (bm.mixes.includes (bm.mix) ? bm.mix : (bm.mixes[0] || ''));
    const state = h ('b'), line = h ('p', { class: 'hint' }), fade = h ('i');
    const knobLine = h ('p', { class: 'knob-line' });
    const set = (key, value) => GR.send ({ op: 'break.set', key, value }, true);
    const tick = (label, key) => h ('label', { class: 'inline' }, label, GR.toggle (!! bm[key], (on) => { bm[key] = on; set (key, on); GR.render(); }, label));

    // ---- the page turner (Songbook Pro's pages and songs, docs/page-turner.md) ----
    const pg = s.pages || { on: false, output: '', outputs: [], kind: 'cc', channel: 16, first: 102, songs: 'automatic', messages: '' };
    const pgLine = h ('p', { class: 'hint' }), pgLast = h ('p', { class: 'hint keep-line' }), pgState = h ('b');
    const pgSet = (key, value) => { pg[key] = value; GR.send ({ op: 'pages.set', key, value }, true).then (() => GR.render()); };
    const pgOutputs = [{ id: '', label: 'Rig page turner' }].concat ((pg.outputs || []).filter ((n) => ! /gigrig pages/i.test (n)).map ((n) => ({ id: n, label: n })));
    if (pg.output && ! pgOutputs.some ((o) => o.id === pg.output)) pgOutputs.push ({ id: pg.output, label: pg.output });
    const pgBoard = h ('div', { class: 'row wrap', hidden: true },
        h ('label', { class: 'field grow' }, 'Mode', GR.select ([{ id: 0, label: '--' }, { id: 1, label: 'BT MIDI' }, { id: 2, label: 'BT keys' }, { id: 3, label: 'Both' }], 0,
            (v) => { if (Number (v) > 0) GR.send ({ op: 'pages.mode', mode: Number (v) }, true); }, 'What the page turner is to the tablet')),
        h ('button', { class: 'btn danger-ghost', onclick: () => GR.ask ('Make the page turner forget the tablet it is paired with? You then pair them again in the tablet\'s Bluetooth settings.', 'Forget it',
            () => GR.send ({ op: 'pages.forget' }, true), { danger: true }) }, 'Forget tablet'));
    const pgMode = pgBoard.querySelector ('select');
    const pgCard = h ('section', { class: 'card' },
        h ('div', { class: 'row between' },
            h ('h2', { text: 'Pages' }), pgState,
            h ('label', { class: 'inline' }, pg.on ? 'On' : 'Off', GR.toggle (!! pg.on, (on) => pgSet ('on', on), 'Page turner'))),
        pgLine,
        h ('div', { class: 'row wrap' }, [[1, 'Page ▾'], [2, 'Page ▴'], [4, '◂ Song'], [3, 'Song ▸']].map (([action, label]) =>
            h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'pages.turn', action }, true) }, label))),
        pgLast,
        h ('div', { class: 'row wrap' },
            h ('label', { class: 'field grow' }, 'Out', GR.select (pgOutputs, pg.output || '', (v) => pgSet ('output', v), 'Where page turns are sent')),
            h ('label', { class: 'field' }, 'Songs', GR.select ([{ id: 'automatic', label: 'Auto' }, { id: 'songbook', label: 'Songbook' }, { id: 'rig', label: 'Rig' }], pg.songs,
                (v) => pgSet ('songs', v), 'Who changes the song'))),
        h ('div', { class: 'row wrap' },
            h ('label', { class: 'field' }, 'Msg', GR.select ([{ id: 'cc', label: 'CC' }, { id: 'note', label: 'Note' }, { id: 'program', label: 'PC' }], pg.kind, (v) => pgSet ('kind', v), 'Kind of message')),
            h ('label', { class: 'field' }, 'Ch', GR.select (Array.from ({ length: 16 }, (x, i) => ({ id: i + 1, label: String (i + 1) })), pg.channel, (v) => pgSet ('channel', Number (v)), 'MIDI channel')),
            h ('label', { class: 'field' }, 'First', h ('input', { type: 'number', min: 0, max: 124, value: String (pg.first), 'aria-label': 'Number of the first of the four messages',
                onchange: (ev) => pgSet ('first', GR.clamp (Math.round (Number (ev.target.value) || 0), 0, 124)) }))),
        pg.messages ? h ('p', { class: 'hint', text: pg.messages }) : null,
        pgBoard);

    // ---- the expression pedal: Learn, Swap and Forget (18 Dec 2026; docs/remote.md, "The expression pedal on the Tools screen") ----
    const ex = s.exp || { there: false };
    const exLive0 = live0.exp || {};
    const exLine = h ('p', { class: 'hint keep-line' }), exState = h ('b'), exToe = h ('span', { class: 'tag dim', text: 'Toe' });
    const exBar = h ('i');
    const exLearning = !! exLive0.learning;
    const exSend = (op) => GR.send ({ op }, true).then (() => GR.render());
    const exCard = ex.there ? h ('section', { class: 'card' },
        h ('div', { class: 'row between' }, h ('h2', { text: 'Exp pedal' }), exState),
        exLine,
        h ('div', { class: 'row' }, h ('div', { class: 'break-fade grow', title: 'Pedal' }, exBar), exToe),
        h ('div', { class: 'row wrap' },
            h ('button', { class: 'btn' + (exLearning ? ' primary' : ''), onclick: () => exSend (exLearning ? 'exp.done' : 'exp.learn') }, exLearning ? 'Done' : 'Learn'),
            h ('button', { class: 'btn', disabled: exLearning || ! ex.set, onclick: () => exSend ('exp.swap') }, 'Swap'),
            h ('button', { class: 'btn danger-ghost', disabled: exLearning || ! ex.set, onclick: () => GR.ask ('Forget the expression pedal? It then moves nothing until you press Learn again.', 'Forget it',
                () => exSend ('exp.forget'), { danger: true }) }, 'Forget'))) : null;

    const tunerCard = h ('section', { class: 'card tuner-card' },
            h ('div', { class: 'row between' },
                h ('h2', { text: 'Tuner' }),
                h ('label', { class: 'inline' }, tunerOn ? 'On' : 'Off', GR.toggle (tunerOn, (on) => { GR.send ({ op: 'tuner.on', on }, true).then (() => GR.render()); if (GR.live && GR.live.tuner) GR.live.tuner.on = on; GR.render(); }, 'Tuner'))),
            tunerBody,
            tunerOn && GR.ui.strobeHidden ? h ('button', { class: 'btn primary', onclick: () => { GR.ui.strobeHidden = false; GR.render(); } }, 'Full-screen strobe') : null,
            // (the sentence says what the Guitar channels chips below say: left out where they show, Trial R3)
            GR.strobe.silence (tu) === 'guitars' && (tu.channels || []).length ? null : h ('p', { class: 'hint', text: GR.strobe.words (s) }),
            h ('div', { class: 'row wrap' },
                h ('label', { class: 'field grow tuner-mute' }, 'Mute', GR.select ([{ id: 'guitars', label: 'Guitars only' }, { id: 'main', label: 'Main mix' }, { id: 'nothing', label: 'Nothing' }],
                    GR.strobe.silence (tu), (v) => { tu.silence = v; tu.mutes = v !== 'nothing'; GR.send ({ op: 'tuner.set', key: 'silence', value: v }, true).then (() => GR.render()); GR.render(); }, 'Mute while tuning')),
                h ('label', { class: 'field grow tuner-in' }, 'Input', GR.select (sockets, tu.socket, (v) => { tu.socket = Number (v); GR.send ({ op: 'tuner.set', key: 'socket', value: Number (v) }, true); }, 'Listen to')),
                h ('label', { class: 'field' }, 'A =', GR.select ([432, 436, 437, 438, 439, 440, 441, 442, 443, 444].map ((hz) => ({ id: hz, label: hz + ' Hz' })).concat (
                    [432, 436, 437, 438, 439, 440, 441, 442, 443, 444].includes (tu.reference) ? [] : [{ id: tu.reference, label: tu.reference + ' Hz' }]), tu.reference,
                    (v) => { tu.reference = Number (v); GR.send ({ op: 'tuner.set', key: 'reference', value: Number (v) }, true); }, 'Tune A to')),
                h ('label', { class: 'inline' }, 'Full screen', GR.toggle (tu.fullScreen !== false, (on) => { tu.fullScreen = on; GR.ui.strobeHidden = false; GR.send ({ op: 'tuner.set', key: 'fullScreen', value: on }, true); GR.render(); }, 'Fill the screen with the strobe while tuning'))),
            GR.strobe.silence (tu) === 'guitars' ? h ('label', { class: 'inline' }, 'Guitars stay in monitors', GR.toggle (tu.monitors !== false, (on) => { tu.monitors = on; GR.send ({ op: 'tuner.set', key: 'monitors', value: on }, true); GR.render(); }, 'Keep the guitars in the monitors while tuning')) : null,
            GR.strobe.silence (tu) === 'guitars' && (tu.channels || []).length ? h ('div', {},
                h ('h3', { text: 'Guitar channels' }),
                h ('div', { class: 'row wrap' }, tu.channels.map ((ch) =>
                    h ('button', { class: 'chip' + (ch.silent ? ' on' : ''), 'aria-pressed': ch.silent ? 'true' : 'false',
                                   onclick: () => { ch.silent = ! ch.silent; GR.send ({ op: 'tuner.set', key: 'channel', name: ch.name, value: ch.silent }, true).then (() => GR.render()); GR.render(); } },
                        ch.name + (ch.silent ? ': mute' : ': live'))))) : null);

    const breakCard = h ('section', { class: 'card' },
            h ('div', { class: 'row between' }, h ('h2', { text: 'Break music' }), state),
            line,
            h ('div', { class: 'break-fade', title: 'Fade' }, fade),
            bm.mixes.length ? h ('div', { class: 'row wrap' },
                GR.select (bm.mixes.map ((m) => ({ id: m, label: m })), pick, (v) => { pick = v; GR.ui.breakPick = v; }, 'Mix'),
                h ('button', { class: 'btn primary', onclick: () => GR.send ({ op: 'break.play', name: pick }, true) }, 'Play'),
                h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'break.play', name: pick, fromStart: true }, true) }, 'Restart'),
                h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'break.stop' }, true) }, 'Stop'))
                : h ('p', { class: 'note', text: 'No mixes. Add WAV, FLAC or MP3 files on the rig (Break music tab).' }),
            // Faders with their buttons beside them (Tom, 8 Dec 2026), in place of four sliders lying down.
            h ('div', { class: 'fader-row' },
                GR.valueFader ({ id: 'level', label: 'Level', unit: 'dB', min: bm.minLevel, max: bm.maxLevel, def: -12, kind: 'knob' }, bm.level, (v) => { bm.level = v; GR.sendValue ('breakLevel', { op: 'break.level', value: v }); }),
                GR.valueFader ({ id: 'fadeDown', label: 'Fade down', unit: 's', min: 0.2, max: 15, def: 2, kind: 'knob' }, bm.fadeDown, (v) => { bm.fadeDown = v; GR.sendValue ('breakDown', { op: 'break.set', key: 'fadeDown', value: v }); }),
                GR.valueFader ({ id: 'fadeUp', label: 'Fade up', unit: 's', min: 0.2, max: 15, def: 4, kind: 'knob' }, bm.fadeUp, (v) => { bm.fadeUp = v; GR.sendValue ('breakUp', { op: 'break.set', key: 'fadeUp', value: v }); }),
                bm.onSound ? GR.valueFader ({ id: 'soundDb', label: 'Thresh', unit: 'dB', min: -60, max: 0, def: -30, kind: 'knob' }, bm.soundDb, (v) => { bm.soundDb = v; GR.sendValue ('breakSound', { op: 'break.set', key: 'soundDb', value: v }); }) : null,
                h ('div', { class: 'fader-side' },
                    h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'break.up' }, true) }, 'Fade up'),
                    h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'break.down' }, true) }, 'Fade down'),
                    h ('h3', { text: 'Auto fade down on' }),
                    tick ('Footswitch', 'onSwitch'), tick ('Song load', 'onSong'), tick ('Input signal', 'onSound'))));

    const knobCard = h ('section', { class: 'card' },
            h ('h2', { text: 'ENC 5 (venue / break music)' }),
            knobLine,
            h ('div', { class: 'row wrap' }, ['left', 'right', 'push', 'hold'].map ((what) =>
                h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'knob', do: what }, true) }, { left: '◂ Turn', right: 'Turn ▸', push: 'Push', hold: 'Hold' }[what]))));

    // One card at a time, picked on a row of chips along the top (UI sweep, 1 Jan 2027, Trial R3): each fits the board's screen
    // with no scroll. The tuner first, and the tuner again whenever the screen is opened afresh (toolsPage is a sub-page, core.js).
    const cards = [
        { id: 'tuner', label: 'Tuner',       card: tunerCard },
        { id: 'break', label: 'Break music', card: breakCard },
        { id: 'pages', label: 'Pages',       card: pgCard },
        { id: 'exp',   label: 'Exp pedal',   card: exCard },
        { id: 'knob',  label: 'ENC 5',       card: knobCard },
    ].filter ((x) => x.card);
    const shown = cards.find ((x) => x.id === (GR.ui.toolsPage && GR.ui.toolsPage.id)) || cards[0];
    root.classList.add ('tools-paged');
    root.append (
        GR.chips (cards.map ((x) => ({ id: x.id, label: x.label })), shown.id, (id) => { GR.ui.toolsPage = { kind: 'card', id }; GR.toTop(); GR.render(); }, 'tools-tabs'),
        shown.card);

    let wasOn = tunerOn;

    GR.onLive = (l) =>
    {
        const t = l.tuner || {}, b = l.breakMusic || {};
        if (!! t.on !== wasOn) { wasOn = !! t.on; GR.render(); return; }

        const whole = t.whole === undefined ? Math.round (t.cents || 0) : t.whole, cents = Math.abs (whole);
        const close = !! (t.heard && (t.inTune === undefined ? Math.abs (t.cents) < 3 : t.inTune));
        note.textContent = t.on && t.heard ? t.name : '--';
        note.className = 'tuner-note' + (close ? ' good' : '');
        needle.style.left = (50 + GR.clamp (t.heard ? t.cents : 0, -50, 50)) + '%';
        needle.className = ! t.heard ? 'rest' : close ? 'good' : Math.abs (t.cents) < 15 ? 'near' : 'far';
        words.textContent = ! t.on ? 'Off' : ! t.heard ? 'No note' + (t.socket >= 0 ? ' (input ' + (t.socket + 1) + ')' : '')
            : (cents === 0 ? 'In tune' : cents + (cents === 1 ? ' cent ' : ' cents ') + (whole < 0 ? 'flat' : 'sharp')) + '. ' + Number (t.hz).toFixed (1) + ' Hz, input ' + (t.socket + 1) + '.';

        const e = l.exp || {};
        if (ex.there && !! e.learning !== exLearning) { GR.render(); return; }
        exLine.textContent = e.line || '';
        exState.textContent = ex.set ? (ex.toeSwitch ? 'Pedal + toe' : 'Pedal') : 'None';
        exState.className = ex.set ? 'tag ok' : 'tag dim';
        exBar.style.width = Math.round (GR.clamp ((e.pos === undefined ? -1 : e.pos) / 100, 0, 1) * 100) + '%';
        exToe.hidden = ! ex.toeSwitch;
        exToe.className = 'tag ' + (e.toe ? 'ok' : 'dim');

        const p = l.pages || {};
        pgLine.textContent = p.line || 'Off';
        pgLast.textContent = p.last || '';
        pgState.textContent = ! pg.on ? '' : p.tablet ? 'Tablet' : 'No tablet';
        pgState.className = ! pg.on ? '' : p.tablet ? 'tag ok' : 'tag dim';
        pgBoard.hidden = ! p.board;
        if (p.board && document.activeElement !== pgMode) pgMode.value = String (p.mode || 0);

        state.textContent = ! b.playing ? 'Stopped' : b.up ? 'Playing' : 'Playing, faded down';
        state.className = ! b.playing ? 'tag dim' : b.up ? 'tag ok' : 'tag warn';
        line.textContent = b.line || '';
        fade.style.width = Math.round (GR.clamp (b.fade || 0, 0, 1) * 100) + '%';
        knobLine.textContent = (b.knobOnBreak ? 'Break music: ' : 'Venue: ') + (b.knob || '');
    };
};

// ---------------------------------------------------------------- Record: one big button, and a page for each thing to set

const recClock = (sec) => Math.floor (sec / 3600) + ':' + String (Math.floor (sec / 60) % 60).padStart (2, '0') + ':' + String (Math.floor (sec % 60)).padStart (2, '0');
const recLength = (min) => min >= 60 ? Math.floor (min / 60) + ' h ' + Math.round (min % 60) + ' min' : min >= 1 ? Math.round (min) + ' min' : Math.round (min * 60) + ' s';
const recPointOf = (m, id) => m.rec.points.find ((p) => p.id === id) || m.rec.points[0];

/** A level of the recording mix as an upright fader, like a channel's sends (Tom, 6 Dec 2026). Twice on the fader, or
    Reset, puts it back to 0 dB, which is "as loud as in the main mix". The Adjust knob turns the one last touched. */
const recFader = (label, db, colour, change) =>
{
    let now = db;
    const put = (v) => { now = v; change (v); };
    const back = () => { put (0); GR.render(); };
    const f = GR.onDoubleTap (GR.fader (db, put), back);
    const el = tint (h ('div', { class: 'send rec-send' }, h ('div', { class: 'send-name', text: label }), f,
        h ('button', { class: 'btn tiny ghost send-reset', disabled: Math.abs (db) < 0.05, onclick: back }, 'Reset')), colour);
    return GR.adjustable (el, label, { text: () => GR.db (now),
        step: (dir, fine) => { put (GR.stepDb (now, dir * (fine ? 0.1 : 1))); GR.render(); } });
};

/** A pan of the recording mix as a fader lying on its side: it moves the way the sound moves. Twice on it, or Reset, is the centre. */
const recPanRow = (label, pan, colour, change) =>
{
    let now = pan;
    const out = h ('output', { class: 'fader-val', text: GR.panText (pan) });
    const reset = h ('button', { class: 'btn tiny ghost', disabled: Math.abs (pan) < 0.005 }, 'Reset');
    const put = (v) => { now = v; out.textContent = GR.panText (v); reset.disabled = Math.abs (v) < 0.005; change (v); };
    const side = GR.sideFader (pan, put, { label });
    const back = () => { side.set (0); put (0); };
    reset.onclick = back;
    GR.onDoubleTap (side.el, back);
    const el = tint (h ('div', { class: 'pan-row' }, h ('div', { class: 'pan-name', text: label }), side.el, out, reset), colour);
    return GR.adjustable (el, label, { text: () => GR.panText (now),
        step: (dir, fine) => { const v = GR.clamp (Math.round ((now + dir * (fine ? 0.01 : 0.05)) * 100) / 100, -1, 1); side.set (v); put (v); } });
};

/** The recording mix's own level as one big knob. It is the page's only control, so the Adjust knob has it as soon as the page opens. */
const recMaster = (db, change) =>
{
    const key = 'main:record:rec-master';
    const reset = h ('button', { class: 'btn ghost', disabled: Math.abs (db) < 0.05 }, 'Reset');
    const put = (v) => { reset.disabled = Math.abs (v) < 0.05; change (v); };
    const k = GR.masterKnob (db, put, { label: 'Rec mix level' });
    const back = () => { k.set (0); put (0); if (GR.showAdjust) GR.showAdjust(); };
    reset.onclick = back;
    GR.onDoubleTap (k.el, back);
    GR.adj.key = key;
    return GR.adjustable (h ('div', { class: 'rec-master' }, k.el, reset), 'Rec mix', { key, text: () => GR.db (k.get()),
        step: (dir, fine) => { const v = GR.stepDb (k.get(), dir * (fine ? 0.1 : 1)); k.set (v); put (v); } });
};

/** The recording mix's peak on its Level page: two bars and the highest peak of the last three seconds in dB. */
const recPeak = { meters: [h ('i'), h ('i')], text: h ('b', { class: 'rec-peak', text: 'Pk --' }), held: -120, at: 0 };
recPeak.show = (pk) =>
{
    const now = performance.now(), top = Math.max (...(pk || [0]).map (Number), 0);
    const db = top > 0 ? 20 * Math.log10 (top) : -120;
    (pk || []).forEach ((p, i) => { if (recPeak.meters[i]) recPeak.meters[i].style.width = Math.round (GR.meterPos (p) * 100) + '%'; });
    if (db >= recPeak.held || now - recPeak.at > 3000) { recPeak.held = db; recPeak.at = now; }
    recPeak.text.textContent = recPeak.held > -90 ? 'Pk ' + recPeak.held.toFixed (1) : 'Pk --';
};

/** The loudness readout on the recording mix's Level page (live rec.lufs: Momentary, Short-term, Integrated, -100 = none yet). */
const recLufs = { el: h ('span', { class: 'rec-lufs-text', text: 'LUFS I -- S -- M --' }) };
GR.recLufsLive = (lufs) =>
{
    const f = (x) => typeof x === 'number' && x > -99 ? x.toFixed (1) : '--';
    const [m, s, i] = lufs || [];
    recLufs.el.textContent = 'LUFS I ' + f (i) + '  S ' + f (s) + '  M ' + f (m);
};

/** The recording mix's meters, over every one of its pages (Tom, 28 Dec 2026: "a loudness meter and a VU meter. Visible
    throughout"): a VU of the finished mix (0 VU at -18 dB, the louder side), its peak bars and the held peak, and LUFS with its
    Reset. The page asks the rig to keep the recording mix worked on while it is open (rec.set watch), so they move unrecorded. */
const recBar = { vu: null, pos: -47, asked: 0 };
recBar.build = () =>
{
    recBar.vu = GR.vuFace ? GR.vuFace ('amber', 'REC MIX') : null;
    return h ('div', { class: 'rec-bar' },
        recBar.vu ? h ('div', { class: 'rec-vu' }, recBar.vu.face) : null,
        h ('div', { class: 'rec-bar-side' },
            h ('div', { class: 'rec-meters rec-peak-row' }, recPeak.meters.map ((i) => h ('div', { class: 'meter flat' }, i)), recPeak.text),
            h ('div', { class: 'rec-lufs' }, recLufs.el, h ('button', { class: 'btn tiny ghost', onclick: () => GR.send ({ op: 'rec.set', key: 'lufs' }, true) }, 'Reset'))));
};
recBar.live = (l) =>
{
    const r = l.rec || {}, now = performance.now();
    recPeak.show (r.pk);
    GR.recLufsLive (r.lufs);
    if (now - recBar.asked > 1000) { recBar.asked = now; GR.send ({ op: 'rec.set', key: 'watch' }, true); }
    if (! recBar.vu) return;
    const db = GR.demo ? -24 + 8 * Math.abs (Math.sin (now / 700)) + 3 * Math.sin (now / 130)
                       : Math.max (...(r.vu || [-120]).map (Number));
    const want = GR.vuAngle (db + 18);
    recBar.pos += (want - recBar.pos) * 0.35;
    recBar.vu.needle.style.transform = 'rotate(' + recBar.pos.toFixed (2) + 'deg)';
};

/** The recording mix as a chain page: its balance, its pans, then its own EQ, compressor and limiter, then its level. */
function recMixItems()
{
    const m = GR.state.mixer, r = m.rec;
    const chans = m.channels.map ((ch, c) => ({ ch, c })).filter ((x) => x.ch.on && ! x.ch.linked);
    const setCh = (c, key, value) => GR.sendValue ('rec' + c + key, { op: 'mix.ch', c, key, value });

    return [
        // Channels are post-fader (0 dB = as in the main mix); each reverb and delay has its own level, Pre: the room's level of it
        // does not move it (Tom, 27 Dec 2026).
        { ico: 'level', label: 'Balance', title: 'Balance', build: () => h ('div', { class: 'send-faders rec-faders' },
            chans.map ((x) => recFader (x.ch.name, x.ch.recLevel, channelColour (x.ch), (v) => { x.ch.recLevel = v; setCh (x.c, 'recLevel', v); })),
            m.fx.map ((e, f) => e.on ? recFader (e.name + ' Pre', e.recLevel, fxColour (e), (v) => { e.recLevel = v; GR.sendValue ('recfx' + f, { op: 'mix.fx', f, key: 'recLevel', value: v }); }) : null)) },
        { ico: 'sends', label: 'Pan', title: 'Pan', build: () => h ('div', { class: 'pan-rows' },
            chans.map ((x) => x.ch.link ? h ('p', { class: 'hint', text: x.ch.name + ': stereo pair, hard L/R' })
                : recPanRow (x.ch.name, x.ch.recPan, channelColour (x.ch), (v) => { x.ch.recPan = v; setCh (x.c, 'recPan', v); }))) },
    // The master chain (28 Dec 2026): its blocks in the order they work (state "order"; a rig without it: as the chain holds them).
    ].concat ((r.order || r.chain.map ((b, i) => i)).filter ((i) => r.chain[i]).map ((i) =>
    {
        const item = blockItem ('rec.' + i, r.chain[i], {
            setOn: (on) => GR.send ({ op: 'mix.param', where: 'rec', i: 0, slot: i, id: 'on', value: on }, true),
            setParam: (id, value) => GR.sendValue ('recp' + i + id, { op: 'mix.param', where: 'rec', i: 0, slot: i, id, value }),
        });
        // The two mastering compressors are one kind of block twice (28 Dec 2026): named by their place, as the report names them.
        const twice = r.chain.filter ((b) => b.type === r.chain[i].type).length > 1;
        if (twice) { const n = 1 + r.chain.slice (0, i).filter ((b) => b.type === r.chain[i].type).length; item.label = 'Comp ' + n; item.title += ' ' + n; }
        return item;
    }), [
        // The chain's order (Tom, 28 Dec 2026: the standard order is right for most things, but he wants to change it now and then):
        // a row a block, moved up or down; Standard puts it back. Saved with the act. A change dips the recording mix for 20 ms.
        { ico: 'sends', label: 'Order', title: 'Chain order', build: () =>
        {
            const order = (r.order || r.chain.map ((b, i) => i)).filter ((i) => r.chain[i]);
            const name = (i) =>
            {
                const t = r.chain[i].type, same = r.chain.filter ((b) => b.type === t).length > 1;
                return same ? 'Comp ' + (1 + r.chain.slice (0, i).filter ((b) => b.type === t).length) : shortName (typeOf (t).name);
            };
            const put = (o) => { r.order = o; r.orderStd = false; GR.send ({ op: 'rec.set', key: 'order', value: o }, true).then (() => GR.render()); GR.render(); };
            const move = (at, by) => { const o = order.slice(), to = at + by; if (to < 0 || to >= o.length) return; [o[at], o[to]] = [o[to], o[at]]; put (o); };
            return [
                h ('div', { class: 'rec-order', style: { '--rows': String (Math.ceil (order.length / 2)) } }, order.map ((i, at) => h ('div', { class: 'rec-order-row' + (r.chain[i].on ? ' on' : '') },
                    h ('span', { class: 'rec-order-n', text: String (at + 1) }), h ('b', { text: name (i) }),
                    h ('button', { class: 'btn', disabled: at === 0, 'aria-label': 'Earlier', onclick: () => move (at, -1) }, '\u25B2'),
                    h ('button', { class: 'btn', disabled: at === order.length - 1, 'aria-label': 'Later', onclick: () => move (at, 1) }, '\u25BC')))),
                h ('div', { class: 'fader-side' }, h ('button', { class: 'btn', disabled: r.orderStd !== false,
                    onclick: () => { r.orderStd = true; GR.send ({ op: 'rec.set', key: 'order', value: 'standard' }, true).then (() => GR.render()); } }, 'Standard'))];
        } },
    ], [
        { ico: 'level', label: 'Level', title: 'Rec mix level', build: () => [
            recMaster (r.level, (v) => { r.level = v; GR.sendValue ('reclevel', { op: 'rec.set', key: 'level', value: v }); }),
            // The peak (Tom, 27 Dec 2026: aim for peaks around -6) and the loudness are in the meter bar over every page (recBar).
            // Hear: the recording mix on the main speakers at the main's level, never saved.
            r.hear === undefined ? null : h ('label', { class: 'inline' }, 'Hear', GR.toggle (!! r.hear, (on) =>
            {
                r.hear = on;
                GR.send ({ op: 'rec.set', key: 'hear', value: on }, true).then (() => GR.render());
            }, 'Hear')),
            r.hear ? h ('p', { class: 'hint bad', text: 'On main' }) : null ] },
    ], r.phone === undefined ? [] : [
        // The phone feed (14 Dec 2026): this mix, after its Level, to the USB OUT socket at its own level (docs/recording.md).
        { ico: 'level', label: 'Phone', title: 'Phone out', build: () => [
            h ('div', { class: 'fader-row' },
                GR.valueFader ({ id: 'phoneDb', label: 'Phone', unit: 'dB', min: r.phoneMin, max: r.phoneMax, def: -12 }, r.phoneDb,
                    (v) => { r.phoneDb = v; GR.sendValue ('recphone', { op: 'rec.set', key: 'phoneDb', value: v }); }),
                h ('div', { class: 'fader-side' },
                    h ('button', { class: 'btn' + (r.phone ? ' on' : ''), 'aria-pressed': r.phone ? 'true' : 'false',
                                   onclick: () => { r.phone = ! r.phone; GR.send ({ op: 'rec.set', key: 'phone', value: r.phone }, true); GR.render(); } }, r.phone ? 'On' : 'Off'))),
            r.phoneOut ? null : h ('p', { class: 'hint', text: 'Scarlett 18i16 only (S/PDIF out).' }) ] },
    ]);
}

// The remaster page (another screen, 28 Dec 2026) shows this same chain full screen: the meter bar and the chain's pages, as here.
GR.recBar = recBar;
GR.recMixItems = recMixItems;

GR.screens.record = (root) =>
{
    const m = GR.state.mixer, r = m.rec, live0 = (GR.live || {}).rec || {};
    const page = GR.ui.recPage;
    const go = (to) => { GR.ui.recPage = to; GR.toTop(); GR.render(); };
    // The Remix and Remaster windows take the whole screen (Tom, 28 Dec 2026: no need to go into other menus, and it tells them
    // apart from the live pages); Exit is their way out, and leaving the Record screen any other way ends it too (workFullOff).
    const full = !! (page && (page.kind === 'remix' || page.kind === 'remaster' || page.kind === 'tune'));
    document.documentElement.classList.toggle ('work-full', full);
    // Record's own pages are buttons and switches only: no scroll strip (Tom, 21 Dec 2026). The recording mix has faders and keeps it.
    if (! (page && (page.kind === 'mix' || page.kind === 'remix' || page.kind === 'remaster'))) root.classList.add ('strip-none');
    const listed = m.channels.map ((ch, c) => ({ ch, c })).filter ((x) => x.ch.on && ! x.ch.linked);
    const unused = m.channels.map ((ch, c) => ({ ch, c })).filter ((x) => ! x.ch.on && ! x.ch.linked);     // the duo channels, on a solo night

    // ---- one channel: where it is recorded ----
    if (page && page.kind === 'ch' && m.channels[page.i] && ! live0.on)
    {
        const ch = m.channels[page.i], at = listed.findIndex ((x) => x.c === page.i);
        tint (root, channelColour (ch));
        root.append (
            pageHead (() => go ({ kind: 'channels' }), 'Channels', ch.name, 'Rec point',
                stepButtons (at, listed.length, (to) => go ({ kind: 'ch', i: listed[to].c }), 'channel')),
            h ('div', { class: 'choices' }, r.points.map ((p) =>
                h ('button', { class: 'choice' + (p.id === ch.rec ? ' on' : ''), 'aria-pressed': p.id === ch.rec ? 'true' : 'false',
                               onclick: () => { ch.rec = p.id; GR.send ({ op: 'mix.ch', c: page.i, key: 'rec', value: p.id }, true).then (() => GR.render()); GR.render(); } },
                    h ('b', { text: p.label }), h ('small', { text: p.more })))),
            ! m.on ? h ('p', { class: 'hint', text: 'Mixer off: the post-looper points record post FX.' }) : null,
            h ('section', { class: 'card' }, h ('h2', { text: 'Channel' }),
                h ('div', { class: 'choices' },
                    h ('button', { class: 'choice', onclick: () => GR.ask ('Switch ' + ch.name + ' off? It leaves the mix as well as the recording.', 'Switch it off',
                            () => { ch.on = false; GR.send ({ op: 'mix.ch', c: page.i, key: 'on', value: false }, true).then (() => GR.render()); go ({ kind: 'channels' }); }) },
                        h ('b', { text: 'Switch channel off' }), h ('small', { text: 'Out of the mix and the recording.' })))));
        return;
    }

    // ---- the list of channels ----
    if (page && page.kind === 'channels' && ! live0.on)
    {
        root.append (
            pageHead (() => go (null), 'Record', 'Channels', 'Rec points'),
            h ('div', { class: 'choices' }, listed.map ((x) =>
                tint (h ('button', { class: 'choice go', onclick: () => go ({ kind: 'ch', i: x.c }) },
                    h ('b', { text: x.ch.name }), h ('small', { text: recPointOf (m, x.ch.rec).label })), channelColour (x.ch)))),
            unused.length ? h ('section', { class: 'card' }, h ('h2', { text: 'Off (tap to switch on)' }),
                h ('div', { class: 'choices' }, unused.map ((x) =>
                    tint (h ('button', { class: 'choice', onclick: () => GR.ask ('Switch ' + x.ch.name + ' on? It joins the mix as well as the recording.', 'Switch it on',
                            () => { x.ch.on = true; GR.send ({ op: 'mix.ch', c: x.c, key: 'on', value: true }, true).then (() => GR.render()); GR.render(); }) },
                        h ('b', { text: x.ch.name }), h ('small', { text: 'Off' })), channelColour (x.ch))))) : null);
        return;
    }

    // ---- which files a recording writes (29 Dec 2026, Tom: off the front page so Recordings shows on a phone) ----
    if (page && page.kind === 'files')
    {
        const set = (key, value) => { r[key] = value; GR.send ({ op: 'rec.set', key, value }, true).then (() => GR.render()); GR.render(); };
        const tick = (label, key, more) => h ('label', { class: 'inline between rec-tick' }, h ('span', {}, h ('b', { text: label }), h ('small', { text: more })),
            GR.toggle (!! r[key], (on) => set (key, on), label));
        tint (root, '#ff5a52');
        root.append (
            pageHead (() => go (null), 'Record', 'Files', live0.on ? 'Recording: set before you start' : r.files.length + (r.files.length === 1 ? ' file' : ' files')),
            h ('section', { class: 'card' },
                ! m.on ? h ('p', { class: 'hint', text: 'Mixer off: raw inputs only.' }) : null,
                h ('fieldset', { class: 'plain', disabled: !! live0.on },
                    tick ('Rec mix', 'mix', 'Stereo file, through the master chain'),
                    tick ('Main mix', 'main', 'Stereo, as sent to the PA'),
                    tick ('FX returns', 'fx', 'One file each, wet only'),
                    tick ('Raw inputs', 'check', 'Needed for soundcheck, tune and remix'))),
            h ('section', { class: 'card' }, h ('h2', { text: 'Written' }),
                r.files.length ? h ('ol', { class: 'rec-files' }, r.files.map ((f) => h ('li', { text: f }))) : h ('p', { class: 'hint', text: 'Nothing selected.' })));
        return;
    }

    // ---- the Remix window (28 Dec 2026, Tom; docs/recording.md "The Remix window"): a recording played back as a soundcheck, with
    // only the faders that change the stereo file (the recording mix's balance: every channel in use and every effect), the songs of
    // the recording with their times, and the Speakers knob (Studio: the recording mix on OUT 1 and 2). The player bar below has
    // play, back and Rec. A fader's name opens that channel's or effect's own page; the bar's title comes back here. ----
    if (page && page.kind === 'remix')
    {
        const chk = (GR.live && GR.live.check) || {}, studio = (GR.live && GR.live.studio) || { on: false, db: -20 };
        const songs = chk.songs || [], at = chk.at || 0, moves = chk.moves || { n: 0, on: false, undo: -1 };
        // The Remix window has the remembered moves made again while the soundcheck only plays (an ordinary soundcheck never does).
        if ((chk.on || chk.paused) && ! moves.on && ! GR.ui.movesAsked) { GR.ui.movesAsked = true; GR.send ({ op: 'check.moves', on: true }, true).then (() => { GR.ui.movesAsked = false; }); }
        const chans = m.channels.map ((ch, c) => ({ ch, c })).filter ((x) => x.ch.on && ! x.ch.linked);
        const setCh = (c, key, value) => GR.sendValue ('rec' + c + key, { op: 'mix.ch', c, key, value });
        const open = (kind, i) => { GR.ui.mixPage = { kind, i }; GR.go ('mixer'); };
        const strip = (label, db, colour, change, onOpen) =>
        {
            const f = recFader (label, db, colour, change);
            const name = f.querySelector ('.send-name');
            if (name) { name.classList.add ('remix-open'); name.title = 'Open its processing'; name.onclick = onOpen; }
            return f;
        };
        const speakers = GR.masterKnob (studio.db, (v) => GR.sendValue ('studiodb', { op: 'rec.set', key: 'studioDb', value: v }), { label: 'Speakers', min: -60, max: 6 });
        const songRow = h ('div', { class: 'remix-songs' }, songs.map ((x, i) => h ('button', { class: 'remix-song' + (i === at ? ' on' : ''),
            onclick: () => GR.send ({ op: 'check.song', n: i }, true) }, h ('b', { text: (i + 1) + '. ' + (x.song || 'Start') }), h ('small', { text: recClock (x.b === undefined ? x.t : x.b) }))));
        // Too many faders for one row (a trio that all sing and play, six effects): a page of channels and a page of effects.
        const fxOn = m.fx.map ((e, f) => ({ e, f })).filter ((x) => x.e.on);
        const split = chans.length + fxOn.length > 9;
        const tab = split ? (GR.ui.remixTab === 'fx' ? 'fx' : 'ch') : 'all';
        const tabBtn = (id, label) => h ('button', { class: 'btn' + (tab === id ? ' on' : ''), 'aria-pressed': tab === id ? 'true' : 'false',
            onclick: () => { GR.ui.remixTab = id; GR.render(); } }, label);
        root.classList.add ('remix');
        root.append (
            pageHead (() => go ({ kind: 'recs' }), 'Exit', 'Remix', chk.on || chk.paused ? chk.name : 'No soundcheck playing',
                (split ? [tabBtn ('ch', 'Ch'), tabBtn ('fx', 'FX')] : []).concat (songs.length ? [h ('button', { class: 'btn' + (chk.listen ? ' on' : ''), title: 'Move where this song starts, or listen from any point', onclick: () => GR.songStart (at) }, 'Start')] : [],
                [h ('button', { class: 'btn' + (moves.n ? ' on' : ''), title: 'Fader and send moves remembered from the passes recorded so far', disabled: ! (chk.on || chk.paused),
                     onclick: () => GR.openSheet ({ title: 'Moves', build: (close) =>
                     {
                         const mv = ((GR.live && GR.live.check) || {}).moves || { n: 0, undo: -1 };
                         const act = (o) => GR.send (Object.assign ({ op: 'check.moves' }, o)).then (() => GR.renderSheets());
                         return [
                             h ('p', { text: mv.n ? mv.n + (mv.n === 1 ? ' move is' : ' moves are') + ' remembered for this recording. They are made again on every pass.'
                                                  : 'No moves yet. Press Rec and ride the faders: the next pass makes the same moves again.' }),
                             h ('p', { class: 'hint', text: 'A fader you touch in a pass is yours for that pass: its older moves are replaced as you go.' }),
                             h ('div', { class: 'row' },
                                 h ('button', { class: 'btn', disabled: ! (mv.undo >= 0), onclick: () => act ({ undo: true }) }, 'Undo pass'),
                                 h ('button', { class: 'btn danger', disabled: ! mv.n, onclick: () => GR.ask ('Forget every move remembered for this recording?', 'Clear', () => act ({ clear: true })) }, 'Clear'))];
                     } }) }, moves.n ? 'Moves ' + moves.n : 'Moves'),
                 h ('button', { class: 'btn', title: 'The mixer\'s effects', onclick: () => { GR.ui.mixPage = null; GR.go ('mixer'); } }, 'Mixer'),
                 h ('button', { class: 'btn', title: 'The master chain', onclick: () => go ({ kind: 'mix', from: 'remix' }) }, 'Chain')])),
            songs.length ? songRow : h ('p', { class: 'hint', text: chk.on || chk.paused ? 'One song.' : 'Pick a recording, then Remix.' }),
            h ('div', { class: 'remix-body' },
                h ('div', { class: 'send-faders rec-faders remix-faders' },
                    tab === 'fx' ? null : chans.map ((x) => strip (x.ch.name, x.ch.recLevel, channelColour (x.ch), (v) => { x.ch.recLevel = v; setCh (x.c, 'recLevel', v); }, () => open ('ch', x.c))),
                    tab === 'ch' ? null : fxOn.map (({ e, f }) => strip (e.name, e.recLevel, fxColour (e), (v) => { e.recLevel = v; GR.sendValue ('recfx' + f, { op: 'mix.fx', f, key: 'recLevel', value: v }); }, () => open ('fx', f)))),
                h ('div', { class: 'remix-side' },
                    GR.adjustable (h ('div', { class: 'remix-speakers' }, speakers.el), 'Speakers', { text: () => GR.db (speakers.get()),
                        step: (dir, fine) => { const v = GR.clamp (GR.stepDb (speakers.get(), dir * (fine ? 0.1 : 1)), -60, 6); speakers.set (v); GR.sendValue ('studiodb', { op: 'rec.set', key: 'studioDb', value: v }); } }),
                    h ('button', { class: 'btn' + (studio.on ? ' on' : ''), 'aria-pressed': studio.on ? 'true' : 'false',
                        onclick: () => GR.send ({ op: 'rec.set', key: 'studio', value: ! studio.on }, true).then (() => GR.render()) }, studio.on ? 'OUT 1+2: on' : 'OUT 1+2: off'),
                    h ('div', { class: 'rec-meters rec-peak-row' }, recPeak.meters.map ((i) => h ('div', { class: 'meter flat' }, i)), recPeak.text))));
        let was = JSON.stringify ([songs, at, studio.on, chk.on, chk.paused, !! chk.listen, moves.n, moves.on]);
        GR.onLive = (l) =>
        {
            recPeak.show ((l.rec || {}).pk);
            const c = l.check || {}, st = l.studio || {};
            const key = JSON.stringify ([c.songs || [], c.at || 0, !! st.on, c.on, c.paused, !! c.listen, (c.moves || {}).n || 0, !! (c.moves || {}).on]);
            if (key !== was && GR.dragging === 0) { was = key; GR.render(); }
        };
        return;
    }

    // ---- the Remaster window (28 Dec 2026, Tom): one finished stereo file through the mastering chain, full screen. No balance and
    // no pans (they belong to the live recording mix: the file is already mixed): the meters, the chain's blocks in their working
    // order, its Order and its Level. The chain is the one general set-up, so what is changed here is what the next live recording
    // gets. The player bar below scrubs, loops a section and writes the new master. ----
    if (page && page.kind === 'remaster')
    {
        const mp = (GR.live && GR.live.master) || {}, studio = (GR.live && GR.live.studio) || { on: false, db: -20 };
        const items = recMixItems().filter ((x) => x.label !== 'Balance' && x.label !== 'Pan' && x.label !== 'Phone');
        if (GR.cameInto ('master')) GR.ui.masterRail = 0;
        const picked = GR.clamp (GR.ui.masterRail || 0, 0, items.length - 1);
        const spk = (by) => GR.send ({ op: 'rec.set', key: 'studioDb', value: GR.clamp (Math.round (studio.db) + by, -60, 6) }, true).then (() => GR.render());
        const exit = () => GR.send ({ op: 'master.close' }, true).then (() => go ({ kind: 'recs' }));
        root.classList.add ('remaster');
        root.append (
            pageHead (exit, 'Exit', 'Remaster', mp.on ? mp.name + ' \u00b7 one stereo file' : 'No recording open',
                [h ('span', { class: 'remaster-spk' },
                    h ('button', { class: 'btn', 'aria-label': 'Speakers down', onclick: () => spk (-2) }, '\u2212'),
                    h ('b', { text: 'Spk ' + GR.db (studio.db) }),
                    h ('button', { class: 'btn', 'aria-label': 'Speakers up', onclick: () => spk (2) }, '+')),
                 h ('button', { class: 'btn' + (studio.on ? ' on' : ''), 'aria-pressed': studio.on ? 'true' : 'false',
                    onclick: () => GR.send ({ op: 'rec.set', key: 'studio', value: ! studio.on }, true).then (() => GR.render()) }, studio.on ? 'OUT 1+2: on' : 'OUT 1+2: off')]),
            recBar.build(),
            mp.on ? chainPage (items, picked, (n) => { GR.ui.masterRail = n; GR.render(); })
                  : h ('p', { class: 'hint', text: 'Pick a recording, then Remaster.' }));
        let was = JSON.stringify ([!! mp.on, !! studio.on, Math.round (studio.db)]);
        GR.onLive = (l) =>
        {
            recBar.live (l);
            const a = l.master || {}, st = l.studio || {};
            const key = JSON.stringify ([!! a.on, !! st.on, Math.round (st.db)]);
            if (key !== was && GR.dragging === 0) { was = key; GR.render(); }
        };
        return;
    }

    // ---- the recording mix ----
    if (page && page.kind === 'mix')
    {
        const items = recMixItems();
        if (GR.cameInto ('rec')) GR.ui.recRail = 0;
        const picked = GR.clamp (GR.ui.recRail || 0, 0, items.length - 1);
        // Laid out as the Remaster window (UI sweep, 1 Jan 2027, Trial R1): the title and meters stand still, the list of blocks
        // and the block's page each scroll on their own (app.css, "Trial R1").
        root.classList.add ('recmix');
        root.append (
            // Opened from the Remix window's Chain, Back goes back there (Tom found it went to the Record front page).
            page.from === 'remix' ? pageHead (() => go ({ kind: 'remix' }), 'Remix', 'Rec mix', r.hear ? 'On main' : 'File only')
                                  : pageHead (() => go (null), 'Record', 'Rec mix', r.hear ? 'On main' : 'File only'),
            recBar.build(),
            chainPage (items, picked, (n) => { GR.ui.recRail = n; GR.render(); }));
        GR.onLive = recBar.live;
        return;
    }

    // ---- the recordings on the drive: soundcheck, keep, copy to USB, clear ----
    const recs = GR.state.recordings || { list: [], drives: [], free: 0 };
    const liveCheck = (GR.live && GR.live.check) || {}, liveCopy = (GR.live && GR.live.copy) || {};
    const facts = (x) => [recLength (x.min), x.files + ' files', Number (x.gb).toFixed (x.gb < 1 ? 2 : 1) + ' GB', x.kept ? 'kept' : null, x.copied ? 'on USB' : 'not copied',
                          x.check > 0 ? null : 'no raw files', x.tuned > 0 ? (x.tuned === 1 ? 'vocal tuned' : x.tuned + ' vocals tuned') : null, x.masters > 0 ? x.masters + (x.masters === 1 ? ' master' : ' masters') : null].filter (Boolean).join (', ');
    const order = (c) => GR.send (c).then (() => GR.render());
    const copyTo = (names) =>
    {
        const drive = recs.drives[0];
        if (! drive) { GR.toast ('No USB drive.', true); return; }
        GR.ask ('Copy to "' + drive.name + '"? USB copying can click the audio: not during a set.', 'Copy', () => order ({ op: 'recs.copy', names, drive: drive.name }));
    };
    const watch = (line) =>
    {
        let wasCheck = !! liveCheck.on, wasCopy = !! liveCopy.on, wasClient = !! ((GR.live && GR.live.client) || {}).on;
        GR.onLive = (l) =>
        {
            const c = l.check || {}, p = l.copy || {}, cl = l.client || {};
            if (!! cl.on !== wasClient) { wasClient = !! cl.on; if (! cl.on && cl.result) GR.toast (cl.result, !! cl.failed); GR.render(); return; }
            if (!! c.on !== wasCheck || !! p.on !== wasCopy) { wasCheck = !! c.on; wasCopy = !! p.on; GR.render(); return; }
            // One line, cut with "..." where it is long (the player bar names the song and the time); a dropout warning comes first.
            line.textContent = c.on ? (c.missed > 0 ? 'Drive dropouts: ' + c.missed + '. ' : '') + 'Soundcheck: ' + c.name + ', ' + recClock (c.pos || 0) + ' of ' + recClock (c.len || 0) + (c.loops ? '. ' + c.loops : '')
                : p.on ? p.now + ' (' + Math.round ((p.done || 0) * 100) + '%). Leave the drive in.'
                : p.result ? p.result : Number (recs.free || 0).toFixed (0) + ' GB free';
            line.className = 'hint one-line' + ((p.failed && ! p.on && ! c.on) || c.missed > 0 ? ' bad' : '');
        };
        GR.onLive ({ check: liveCheck, copy: liveCopy });
    };

    // Tune vocal (28 Dec 2026, remote/tune.js, docs/vocal-tune.md): a raw vocal of this recording tuned before a remix, full screen.
    if (page && page.kind === 'tune')
    {
        GR.tunePage (root, page, () => go ({ kind: 'rec1', name: page.name }));
        return;
    }

    if (page && page.kind === 'rec1' && recs.list.some ((x) => x.name === page.name))
    {
        const x = recs.list.find ((y) => y.name === page.name);
        const playing = liveCheck.on && liveCheck.name === x.name;
        const line = h ('p', { class: 'hint' });
        const withLoops = GR.ui.recLoops !== false;     // remembered on this phone only
        const pick = GR.stemChoice();                    // a soundcheck's Rec writes stems too (this screen's own choice)
        const liveMaster = (GR.live && GR.live.master) || {};
        // Three groups in the order the work is done (29 Dec 2026, Tom: "I've already lost track of everything that I've built"):
        // play it back, make a new mix of it (tune, remix, remaster: numbered, each its own colour), and look after the files.
        const group = (title, colour, ...items) => tint (h ('section', { class: 'card rec-group' }, h ('h2', { text: title }), h ('div', { class: 'choices' }, items)), colour);
        const masterOpen = liveMaster.on && liveMaster.name === x.name;
        // The client copy (29 Dec 2026, docs/recording.md "The client copy"): a master as an MP3 named by song and date.
        const masters = x.masterList || [], newest = masters[masters.length - 1], liveClient = (GR.live && GR.live.client) || {};
        const shortMaster = (f) => f.replace (/^Master /, '').replace (/\.wav$/, '');
        const clientFor = (m) => order ({ op: 'recs.client', name: x.name, file: m.file });
        const pickMaster = () => GR.openSheet ({
            title: 'Client copy',
            build: (close) => [h ('div', { class: 'choices' }, masters.slice().reverse().map ((m) =>
                h ('button', { class: 'choice' + (m.client ? ' on' : ''), onclick: () => { close(); clientFor (m); } },
                    h ('b', { text: shortMaster (m.file) }), h ('small', { text: m.client ? 'Made: ' + m.client : 'No copy yet.' }))))],
        });
        root.append (
            pageHead (() => go ({ kind: 'recs' }), 'Recordings', x.name, facts (x)),
            line,
            group ('Playback', '#ff5a52',
                playing
                    ? h ('button', { class: 'choice on', onclick: () => order ({ op: 'check.stop' }) }, h ('b', { text: 'Stop soundcheck' }), h ('small', { text: 'Back to live inputs.' }))
                    : h ('button', { class: 'choice', disabled: ! (x.check > 0), onclick: () => order ({ op: 'check.start', name: x.name, loop: true, loops: withLoops }) }, h ('b', { text: 'Soundcheck' }),
                        h ('small', { text: x.check > 0 ? 'The night through the rig as it is now. Live sound, round and round.' : 'No raw files.' })),
                h ('button', { class: 'choice' + (withLoops ? ' on' : ''), 'aria-pressed': withLoops ? 'true' : 'false', disabled: playing || ! (x.check > 0), onclick: () => { GR.ui.recLoops = ! withLoops; GR.render(); } },
                    h ('b', { text: withLoops ? 'Footwork: on' : 'Footwork: off' }), h ('small', { text: 'Looper, kicks, FX switches, pedal, as played.' }))),
            group ('Post production', '#f2a93b',
                h ('button', { class: 'choice', disabled: ! (x.check > 0) || playing || !! liveMaster.on, onclick: () => { GR.ui.tunePanel = null; go ({ kind: 'tune', name: x.name }); } },
                    h ('b', { text: '1  Tune vocal' }), h ('small', { text: x.check > 0 ? 'Optional. Gentle pitch fix of a raw vocal.' : 'No raw files.' })),
                h ('button', { class: 'choice', disabled: ! (x.check > 0) || !! liveMaster.on,
                        onclick: () => GR.send ({ op: 'check.start', name: x.name, loop: false, loops: true }, true)
                            .then ((r) => r && r.ok ? GR.send ({ op: 'rec.set', key: 'studio', value: true }, true) : r).then ((r) => { if (r && r.ok) go ({ kind: 'remix' }); }) },
                    h ('b', { text: '2  Remix' }), h ('small', { text: 'Ride the rec mix faders, Rec a new recording.' })),
                h ('button', { class: 'choice' + (masterOpen ? ' on' : ''), disabled: ! x.pre,
                        onclick: () => masterOpen ? order ({ op: 'master.close' })
                            : GR.send ({ op: 'master.open', name: x.name }).then ((r) => { if (r && r.ok) go ({ kind: 'remaster' }); }) },
                    h ('b', { text: masterOpen ? 'Close remaster' : '3  Remaster' }),
                    h ('small', { text: x.pre ? 'The stereo mix through the master chain. Rec a master.' : 'No pre-master file.' })),
                h ('button', { class: 'choice' + (liveClient.on ? ' on' : ''), disabled: ! newest || !! liveClient.on,
                        onclick: () => masters.length > 1 ? pickMaster() : clientFor (newest) },
                    h ('b', { text: '4  Client copy' }),
                    h ('small', { text: liveClient.on ? liveClient.now + ' (' + Math.round ((liveClient.done || 0) * 100) + '%)'
                                       : ! newest ? 'No master yet.' : newest.client ? 'Made: ' + newest.client : 'MP3 of the master to send, named by song.' }))),
            group ('Manage', '#8a96a8',
                h ('button', { class: 'choice' + (x.kept ? ' on' : ''), 'aria-pressed': x.kept ? 'true' : 'false', onclick: () => order ({ op: 'recs.keep', name: x.name, on: ! x.kept }) },
                    h ('b', { text: x.kept ? 'Kept' : 'Keep' }), h ('small', { text: 'Safe from Clear.' })),
                h ('button', { class: 'choice', disabled: ! recs.drives.length || !! liveCopy.on, onclick: () => copyTo ([x.name]) }, h ('b', { text: 'Copy to USB' }),
                    h ('small', { text: recs.drives.length ? 'To "' + recs.drives[0].name + '", verified.' : 'No USB drive.' })),
                h ('button', { class: 'choice danger', disabled: x.kept || playing, onclick: () => GR.ask ('Delete ' + x.name + ' for good?' + (x.copied ? '' : ' It has NOT been copied to USB.'), 'Delete',
                        () => GR.send ({ op: 'recs.delete', name: x.name }).then (() => go ({ kind: 'recs' }))) },
                    h ('b', { text: 'Delete' }), h ('small', { text: x.kept ? 'Kept: unkeep first.' : 'Permanent.' }))));
        watch (line);
        return;
    }

    if (page && (page.kind === 'recs' || page.kind === 'rec1'))
    {
        const line = h ('p', { class: 'hint' });
        root.append (
            pageHead (() => go (null), 'Record', 'Recordings', 'Newest first'),
            line,
            liveCheck.on ? h ('button', { class: 'choice on', onclick: () => order ({ op: 'check.stop' }) }, h ('b', { text: 'Stop soundcheck' }), h ('small', { text: liveCheck.name })) : null,
            recs.list.length
                ? h ('div', { class: 'choices' }, recs.list.map ((x) => h ('button', { class: 'choice go', onclick: () => go ({ kind: 'rec1', name: x.name }) }, h ('b', { text: x.name }), h ('small', { text: facts (x) }))))
                : h ('p', { class: 'hint', text: 'No recordings.' }),
            h ('section', { class: 'card' },
                h ('h2', { text: 'All' }),
                h ('div', { class: 'choices' },
                    liveCopy.on
                        ? h ('button', { class: 'choice', onclick: () => order ({ op: 'recs.cancel' }) }, h ('b', { text: 'Stop copy' }), h ('small', { text: 'Files already verified stay on the drive.' }))
                        : h ('button', { class: 'choice', disabled: ! recs.drives.length, onclick: () => copyTo ([]) }, h ('b', { text: 'Copy all to USB' }),
                            h ('small', { text: recs.drives.length ? 'Uncopied ones, to "' + recs.drives[0].name + '".' : 'No USB drive.' })),
                    h ('button', { class: 'choice', disabled: !! liveCopy.on, onclick: () => GR.ask ('Delete every recording that has been copied to USB and checked? Kept ones stay.', 'Clear', () => order ({ op: 'recs.clear', copied: true })) },
                        h ('b', { text: 'Clear copied' }), h ('small', { text: 'Kept ones stay.' })),
                    h ('button', { class: 'choice danger', disabled: !! liveCopy.on, onclick: () => GR.ask ('Delete EVERY recording, copied or not? Only kept ones stay.', 'Clear all', () => order ({ op: 'recs.clear', copied: false })) },
                        h ('b', { text: 'Clear all' }), h ('small', { text: 'Copied or not. Kept ones stay.' })))));
        watch (line);
        return;
    }

    GR.ui.recPage = null;

    // ---- the front page: the button, and what it will write ----
    const clock = h ('div', { class: 'rec-clock', text: recClock (live0.sec || 0) });
    const line = h ('p', { class: 'hint' });
    const room = h ('p', { class: 'hint' });
    const meters = [h ('i'), h ('i')];
    const button = h ('button', { class: 'rec-button' + (live0.on ? ' on' : ''), 'aria-pressed': live0.on ? 'true' : 'false',
        onclick: () => live0.on
            ? GR.ask ('Stop recording? The files are saved as they are.', 'Stop recording', () => GR.send ({ op: 'rec.stop' }).then (() => GR.render()))
            : GR.send ({ op: 'rec.start' }).then (() => GR.render()) },
        h ('span', { class: 'rec-dot' }), h ('b', { text: live0.on ? 'Stop' : 'Record' }));
    const group = (title, colour, ...items) => tint (h ('section', { class: 'card rec-group' }, h ('h2', { text: title }), ...items), colour);
    const checkOn = GR.live && GR.live.check && GR.live.check.on;
    root.append (
        h ('section', { class: 'card rec-card' + (live0.on ? ' now' : '') },
            h ('div', { class: 'rec-top' }, button, h ('div', { class: 'rec-read' }, clock, h ('div', { class: 'rec-meters', 'aria-hidden': 'true' }, meters.map ((i) => h ('div', { class: 'meter flat' }, i))), line, room))),
        group ('Record setup', '#ff5a52',
            h ('div', { class: 'choices' },
                h ('button', { class: 'choice go', disabled: !! live0.on, onclick: () => go ({ kind: 'channels' }) }, h ('b', { text: 'Channels' }),
                    h ('small', { text: listed.filter ((x) => x.ch.rec !== 'none').length + '/' + listed.length + ' recorded' + (unused.length ? ', ' + unused.length + ' off' : '') + '. Rec point each.' })),
                h ('button', { class: 'choice go', onclick: () => go ({ kind: 'mix' }) }, h ('b', { text: 'Rec mix' }),
                    h ('small', { text: 'The client\'s stereo mix: Balance, Pan, master chain.' }))),
            h ('div', { class: 'choices' },
                h ('button', { class: 'choice go', onclick: () => go ({ kind: 'files' }) }, h ('b', { text: 'Files' }),
                    h ('small', { text: r.files.length + (r.files.length === 1 ? ' file: ' : ' files: ') + ([r.mix ? 'rec mix' : null, r.main ? 'main' : null, r.fx ? 'FX' : null, r.check ? 'raw' : null].filter (Boolean).join (', ') || 'none') + (m.on ? '' : '. Mixer off: raw only') })))),
        group ('Post production', '#f2a93b',
            h ('div', { class: 'choices' },
                h ('button', { class: 'choice go' + (checkOn ? ' on' : ''), onclick: () => go ({ kind: 'recs' }) }, h ('b', { text: 'Recordings' }),
                    h ('small', { text: checkOn ? 'Soundcheck: ' + GR.live.check.name : ((GR.state.recordings || { list: [] }).list.length) + ' on the rig. Soundcheck, tune, remix, remaster, copy.' })))));

    let wasOn = !! live0.on;

    GR.onLive = (l) =>
    {
        const x = l.rec || {};
        if (!! x.on !== wasOn) { wasOn = !! x.on; GR.render(); return; }
        clock.textContent = recClock (x.sec || 0);
        clock.className = 'rec-clock' + (x.on ? ' on' : '');
        line.textContent = x.note ? x.note
            : x.on ? (x.lost > 0 ? 'Drive too slow: ' + x.lost + ' samples dropped from the files (live sound unaffected).' : 'Recording ' + x.files + ' files, 0 dropped.')
            : x.files > 0 ? 'Last: ' + x.files + ' files in ' + x.folder : 'Stopped';
        line.className = 'hint one-line' + (x.note || x.lost > 0 ? ' bad' : '');
        room.textContent = Number (x.free || 0).toFixed (0) + ' GB free, about ' + Number (x.hours || 0).toFixed (1) + ' h';
        (x.pk || []).forEach ((p, i) => { if (meters[i]) meters[i].style.width = Math.round (GR.meterPos (p) * 100) + '%'; });
    };

    GR.onLive ({ rec: live0 });
};

// ---------------------------------------------------------------- Rig

let lastHistory = null;        // the Rig page's History card: the last answer, drawn at once on a redraw

// A Rig page of its own opens at its top; Back puts the Rig list back where it was, at the card that was pressed.
GR.rigGo = (to) =>
{
    const m = document.getElementById ('main');
    if (to && ! GR.ui.rigPage && m) GR.ui.rigScroll = m.scrollTop;
    GR.ui.rigPage = to;
    GR.toTop();
    GR.render();
    if (! to && m) m.scrollTop = GR.ui.rigScroll || 0;
};

GR.screens.rig = (root) =>
{
    const s = GR.state, r = s.rig;
    const backup = s.backup || { places: [], pending: '', atStart: '' };
    const live0 = GR.live || {};
    const reportBox = h ('textarea', { class: 'report', readonly: true, hidden: true, 'aria-label': 'The report' });
    const order = (c) => GR.send (c).then (() => GR.render());
    const page = GR.ui.rigPage;

    const copyReport = async () =>
    {
        try
        {
            const text = await GR.report();
            reportBox.hidden = false;
            reportBox.value = text;

            try { await navigator.clipboard.writeText (text); GR.toast ('Report copied.'); }
            catch (e) { reportBox.focus(); reportBox.select(); GR.toast ('Report below: hold, Select all, Copy.'); }
        }
        catch (e) { GR.toast ('The report did not arrive. Check the Wi-Fi.', true); }
    };

    // Where a backup goes or comes from: a USB drive first, else this computer. The choice is kept on this screen only.
    const places = backup.places || [];
    const place = places.find ((p) => p.name === GR.ui.backupPlace) || places.find ((p) => p.usb) || places[0] || { name: '', list: [] };
    const placeChips = places.length > 1 ? GR.chips (places.map ((p) => ({ id: p.name, label: p.usb ? p.name : 'This computer' })), place.name, (n) => { GR.ui.backupPlace = n; GR.render(); }) : null;
    const backupLine = h ('p', { class: 'hint' });

    // ---- a page of its own: the backups on one drive, to put one back ----
    if (page && page.kind === 'restore')
    {
        const busy = !! (live0.backup && live0.backup.on);
        root.append (
            pageHead (() => { GR.rigGo (null); }, 'Rig', 'Put back', place.name ? place.name : 'No drive'),
            placeChips,
            backupLine,
            place.list.length
                ? h ('div', { class: 'choices' }, place.list.map ((x) => h ('button', { class: 'choice', disabled: busy,
                        onclick: () => GR.ask ('Put back the backup "' + x.name + '" from "' + place.name + '"? Songs, presets, mixer set-ups and settings go back to how they were then. '
                                             + 'What is there now is kept on this computer first. Nothing changes until the app restarts.', 'Put back',
                                             () => GR.send ({ op: 'backup.restore', place: place.name, name: x.name }).then (() => { GR.rigGo (null); })) },
                    h ('b', { text: x.name }), h ('small', { text: x.files + ' files, ' + Number (x.mb).toFixed (1) + ' MB, ' + x.build }))))
                : h ('p', { class: 'hint', text: 'No backups on "' + place.name + '".' }));
        watchBackup (backupLine);
        return;
    }

    // ---- a page of its own: the start-up check (3 Dec 2026), the health list as big coloured tiles ----
    if (page && page.kind === 'start')
    {
        startCheck (root);
        return;
    }

    // ---- a page of its own: the Board check (4 Dec 2026), the guided test of the plywood test board (boardcheck.js) ----
    if (page && page.kind === 'bring')
    {
        GR.boardCheck (root);
        return;
    }

    if (! (page && page.kind === 'card')) GR.ui.rigPage = null;

    // ---- the health list: green, amber or red, one line each ----
    const healthList = h ('ul', { class: 'health' });
    const healthHead = h ('h2', { text: 'Health' });

    const drawHealth = (l) =>
    {
        const lines = l.health || [];
        const words = ['All good', 'Check', 'Fix first'];
        healthHead.textContent = lines.length ? 'Health: ' + words[l.worst || 0] : 'Health';
        healthHead.className = 'lv' + (l.worst || 0);
        healthList.replaceChildren (...lines.map ((x) => h ('li', { class: 'lv' + x.level }, h ('i', { 'aria-hidden': 'true' }), h ('b', { text: x.label }), h ('span', { text: x.text }))));
    };

    // ---- the safety net ----
    const busy = !! (live0.backup && live0.backup.on);
    const backupCard = h ('section', { class: 'card' },
        h ('h2', { text: 'Backup' }),
        backup.pending ? h ('div', { class: 'note warn' },
            h ('p', { text: 'Waiting to put back: ' + backup.pending + '. It goes in place when the app restarts.' }),
            h ('div', { class: 'choices' },
                h ('button', { class: 'choice', onclick: () => GR.ask ('Restart the app now? The sound stops for a few seconds.', 'Restart now', () => order ({ op: 'backup.restart' })) },
                    h ('b', { text: 'Restart now' }), h ('small', { text: 'Not during a set.' })),
                h ('button', { class: 'choice', onclick: () => order ({ op: 'backup.cancelRestore' }) }, h ('b', { text: 'Forget it' }), h ('small', { text: 'Nothing is put back.' })))) : null,
        backup.atStart ? h ('p', { class: 'hint', text: backup.atStart }) : null,
        placeChips,
        h ('div', { class: 'choices' },
            busy
                ? h ('button', { class: 'choice', onclick: () => order ({ op: 'backup.cancel' }) }, h ('b', { text: 'Stop' }), h ('small', { text: 'Nothing half-done is kept.' }))
                : h ('button', { class: 'choice', disabled: ! place.name, onclick: () => GR.ask ('Back up to "' + place.name + '"? ' + (place.usb ? 'USB copying can click the audio: not during a set.' : 'A copy on this computer does not save you if the computer dies: use a USB stick too.'), 'Back up',
                        () => order ({ op: 'backup.make', place: place.name })) },
                    h ('b', { text: 'Back up now' }), h ('small', { text: place.name ? 'To "' + place.name + '".' : 'No drive.' })),
            h ('button', { class: 'choice go', disabled: busy || ! place.list.length, onclick: () => { GR.rigGo ({ kind: 'restore' }); } },
                h ('b', { text: 'Put one back' }), h ('small', { text: place.list.length + (place.list.length === 1 ? ' backup' : ' backups') + ' on "' + place.name + '".' }))),
        backupLine);

    // ---- crash recovery (docs/crash-recovery.md): the song always comes back; finished loops come back after a crash while this is on ----
    const rec0 = live0.recover || { can: false };
    const recoverLine = h ('p', { class: 'hint' });
    // The switch follows the rig's live news (drawRecover), so it is right whoever changed it and however long the answer took.
    let keepSent = 0;
    const keepSwitch = GR.toggle (!! rec0.keep, (on) => { rec0.keep = on; keepSent = Date.now(); GR.send ({ op: 'recover.keep', on }); }, 'Keep loops');
    const drawRecover = (l) =>
    {
        const x = l.recover || {};
        if (Date.now() - keepSent > 1500) keepSwitch.setOn (!! x.keep);
        recoverLine.textContent = x.back ? x.text
            : x.keep ? (x.kept ? x.kept + (x.kept === 1 ? ' loop kept' : ' loops kept') + '.' : 'No loops yet.')
            : 'Loops are not kept.';
    };
    const recoverCard = rec0.can ? h ('section', { class: 'card' },
        h ('h2', { text: 'Crash recovery' }),
        h ('label', { class: 'inline' }, 'Keep loops', keepSwitch),
        recoverLine) : null;

    // ---- the spare drive (docs/spare-drive.md): a second drive in the rig computer holding the system as it was when last marked as
    // good. Only there once one is set up on the rig. The rig decides every word (live "spare"); the page can only say "mark". ----
    const spare0 = live0.spare || null;
    const spareLine = h ('p', { class: 'hint' }), spareTrouble = h ('p', { class: 'note warn' }), spareRemind = h ('p', { class: 'note warn' });
    const spareButton = h ('button', { class: 'choice', onclick: () => GR.ask ('Copy the whole system as it is now to the spare drive? Do it when the rig has just proved itself at a gig. It takes a few minutes and works the drive hard: not during a set.', 'Mark as good',
            () => GR.send ({ op: 'spare.mark' })) },
        h ('b', { text: 'Mark as good' }));
    const drawSpare = (l) =>
    {
        const x = l.spare;
        if (! x) return;
        const warn = x.is === 'unfinished' || x.is === 'missing' || x.is === 'onSpare' || x.is === 'onBadSpare';
        if (spareLine.textContent !== x.text) spareLine.textContent = x.text;
        spareLine.className = warn ? 'note warn' : 'hint';
        spareTrouble.hidden = ! x.trouble;
        if (x.trouble && spareTrouble.textContent !== x.trouble) spareTrouble.textContent = x.trouble;
        spareRemind.hidden = ! x.remind;
        if (x.remind && spareRemind.textContent !== x.remind) spareRemind.textContent = x.remind;
        spareButton.disabled = ! x.can;
    };
    // ---- the rig's own Wi-Fi (docs/rig-wifi.md; Tom, 13 Dec 2026: he will never remember the password). The password and its
    // join code are shown and changed ONLY on the rig's own screen: the rig answers "wifi." orders only from this computer
    // (RemoteServer), so a tablet or phone, or anyone on the home Wi-Fi, never gets it, and the tablet cannot cut itself off. ----
    const wifiLine0 = (live0.health || []).find ((x) => x.id === 'wifi');
    const wifiHere = GR.demo || ['127.0.0.1', 'localhost', '[::1]'].includes (location.hostname);
    const wifiShow = () => GR.send ({ op: 'wifi.show' }, true).then ((w) =>
    {
        if (! w || w.ok === false) return;
        GR.openSheet ({ small: true, title: 'Rig Wi-Fi', build: () => [
            h ('dl', { class: 'facts' },
                h ('dt', { text: 'Name' }), h ('dd', { text: w.name }),
                h ('dt', { text: 'Password' }), h ('dd', { class: 'wifi-pw', text: w.password })),
            w.code ? h ('img', { class: 'wifi-code', alt: 'Code to join the rig\'s Wi-Fi', src: 'data:image/svg+xml;base64,' + w.code }) : null,
            h ('p', { class: 'hint', text: w.code ? 'Scan with the tablet\'s camera to join.' : 'Type it on the tablet once: it remembers it.' }) ] });
    });
    const wifiChange = () =>
    {
        let pw = '';
        GR.openSheet ({ small: true, title: 'New Wi-Fi password', build: (close) => [
            h ('p', { text: '8 or more letters, numbers or signs.' }),
            h ('label', { class: 'field' }, 'Password', h ('input', { type: 'text', maxlength: 63, autocomplete: 'off', autocapitalize: 'none', spellcheck: false,
                oninput: (ev) => { pw = ev.target.value; } })),
            h ('p', { class: 'hint', text: 'If the hotspot is on now, it starts again with the new password: the tablet must join again and is off the rig for a moment. Not during a set.' }),
            h ('div', { class: 'row end' },
                h ('button', { class: 'btn', onclick: close }, 'Cancel'),
                h ('button', { class: 'btn primary', onclick: () =>
                {
                    if (pw.length < 8) return GR.toast ('The password needs at least 8 letters.', true);
                    GR.send ({ op: 'wifi.password', password: pw }).then ((r) => { if (r && r.ok !== false) close(); });
                } }, 'Save')) ] });
    };
    const wifiCard = wifiLine0 ? h ('section', { class: 'card' },
        h ('h2', { text: 'Wi-Fi' }),
        h ('p', { class: 'hint', text: wifiLine0.text }),
        wifiHere ? h ('div', { class: 'choices' },
            h ('button', { class: 'choice', onclick: wifiShow }, h ('b', { text: 'Show password' })),
            h ('button', { class: 'choice', onclick: wifiChange }, h ('b', { text: 'Change password' })),
            // Tom's override (13 Dec 2026): the home Wi-Fi stays automatic; these force one or the other now.
            h ('button', { class: 'choice', onclick: () => GR.ask ('Switch to the rig\'s own Wi-Fi now? Everything on the home Wi-Fi loses the rig (Claude too) until Back to home Wi-Fi, 4 hours, or the next start.', 'Use rig Wi-Fi',
                    () => GR.send ({ op: 'wifi.hotspot' })) },
                h ('b', { text: 'Use rig Wi-Fi' })),
            h ('button', { class: 'choice', onclick: () => GR.send ({ op: 'wifi.home' }) },
                h ('b', { text: 'Back to home Wi-Fi' })))
        : h ('p', { class: 'hint', text: 'Password: on the rig\'s own screen only.' })) : null;

    const spareCard = spare0 ? h ('section', { class: 'card' },
        h ('h2', { text: 'Spare drive' }),
        spareLine,
        spareTrouble,
        spareRemind,
        h ('div', { class: 'choices' }, spareButton),
        h ('p', { class: 'hint', text: 'Go back: start-up menu key at power on, pick the spare.' })) : null;

    // ---- notes for a later Claude: kept on the rig, backed up, and at the end of the report ----
    const notesBox = h ('textarea', { class: 'notes', rows: 5, maxlength: 20000, 'aria-label': 'Notes', placeholder: 'Goes with the report.' });
    notesBox.value = s.notes || '';
    const notesCard = h ('section', { class: 'card' },
        h ('h2', { text: 'Notes' }),
        notesBox,
        h ('div', { class: 'row end' },
            h ('button', { class: 'btn primary', onclick: () => { notesBox.blur(); GR.send ({ op: 'notes.set', text: notesBox.value }).then (() => GR.render (true)); } }, 'Save notes')));

    // ---- the health history (docs/health-warning.md): one row for each day the rig ran, asked for once when the screen opens ----
    const histLine = h ('p', { class: 'hint', text: 'Reading the history.' });
    const histBody = h ('tbody');
    const histCard = h ('section', { class: 'card' },
        h ('h2', { text: 'History' }),
        histLine,
        h ('table', { class: 'hist' },
            h ('thead', {}, h ('tr', {}, ['Day', 'Hrs', 'Drop', 'Hot s', 'Peak', 'Crash'].map ((t) => h ('th', { text: t })))),
            histBody),
        h ('div', { class: 'row end' },
            h ('button', { class: 'btn', onclick: () => markTestDay ('', true) }, 'Today is a test day'),
            h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'health.test' }, true) }, 'Test the warning')));
    // A test day (crashes and restarts made on purpose) is left out of the comparison; tap a day's name to mark it or take the mark off.
    const markTestDay = (d, on) => GR.send ({ op: 'health.testDay', d, on }, true).then (readHistory);
    // The last answer is drawn at once on every redraw and the fresh one replaces it: drawn empty and filled a moment later, the
    // card grew under the page and the Rig page crept 121 px further down at every redraw once scrolled past it.
    const showHistory = (r) =>
    {
        const log = (r && r.log) || { days: [] };
        histLine.textContent = ! r || r.ok === false ? 'The history did not arrive.'
            : log.text || (log.days.length ? 'Too little in 7 days to compare.' : 'Nothing yet.');
        histLine.className = log.rising ? 'note warn' : 'hint';
        histBody.replaceChildren (...log.days.map ((d) => h ('tr', { class: d.test ? 'hist-test' : '' },
            h ('td', { onclick: () => markTestDay (d.d, ! d.test),
                       text: new Date (d.d + 'T12:00:00').toLocaleDateString ('en-AU', { weekday: 'short', day: 'numeric', month: 'short' }) + (d.test ? ' (test)' : '') }),
            h ('td', { text: Number (d.h).toFixed (1) }),
            h ('td', { class: d.drop ? 'lv2' : '', text: String (d.drop) }),
            h ('td', { class: d.hot ? 'lv1' : '', text: String (d.hot) }),
            h ('td', { class: d.peak >= 175 ? 'lv2' : d.peak >= 100 ? 'lv1' : '', text: d.peak + '%' }),
            h ('td', { class: d.crash ? 'lv2' : '', text: String (d.crash) }))));
    };
    const readHistory = () => GR.send ({ op: 'health.log' }, true).then ((r) => { if (r && r.ok !== false) lastHistory = r; showHistory (r); });
    if (lastHistory) showHistory (lastHistory);
    readHistory();

    // ---- the clock: the computer's own time, shifted by hand when it is wrong (the computer's clock is never touched) ----
    const clockBig = h ('div', { class: 'clock-big' }), clockLine = h ('p', { class: 'hint' });
    const shift = (min) => h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'clock.shift', min }, true) }, (min > 0 ? '+' : '\u2212') + (Math.abs (min) === 60 ? '1 h' : Math.abs (min) + ' min'));
    const clockCard = h ('section', { class: 'card' },
        h ('h2', { text: 'Clock' }),
        clockBig,
        h ('div', { class: 'clock-set' }, shift (-60), shift (60), shift (-1), shift (1)),
        h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'clock.reset' }) }, 'Reset')),
        clockLine);
    const drawClock = (l) =>
    {
        const off = l.clkShift || 0, a = Math.abs (off);
        clockBig.textContent = l.clk || '';
        clockLine.textContent = off === 0 ? ''
            : 'Shifted ' + (off > 0 ? '+' : '\u2212') + (a >= 60 ? Math.floor (a / 60) + ' h' : '') + (a >= 60 && a % 60 ? ' ' : '') + (a % 60 ? (a % 60) + ' min' : '') + '.';
        clockLine.hidden = off === 0;
    };

    // ---- brightness (docs/brightness.md): Day, Night and Saver, each with a level for the main screen and one for the
    //      small switch screens. The rig decides every level and word; the board's own page darkens itself (core.js). ----
    const dim0 = live0.dim;
    const dimNote = h ('p', { class: 'note warn', hidden: true });
    const dimAuto = h ('p', { class: 'note', hidden: true });
    // Night at: every half hour from 4 pm to 10 pm, and whatever odd time the file holds.
    const dimTimes = [];
    for (let m = 16 * 60; m <= 22 * 60; m += 30) dimTimes.push (m);
    if (dim0 && ! dimTimes.includes (dim0.nightAt)) { dimTimes.push (dim0.nightAt); dimTimes.sort ((a, b) => a - b); }
    dimTimes.forEach ((m, i) => { dimTimes[i] = { id: m, label: ((Math.floor (m / 60) + 11) % 12 + 1) + ':' + String (m % 60).padStart (2, '0') + (m < 720 ? ' am' : ' pm') }; });
    const dimSet = (what, value) => GR.sendValue ('bright.' + what, { op: 'bright.set', what, value });
    // The three set-up buttons and the Wake switch follow the rig's live news (drawDim): pressing one changes nothing the page's state
    // holds, so nothing else would draw them again (Tom, 7 Dec 2026: Night went dark and its button did not light).
    let dimSent = 0;
    const dimModes = dim0 ? GR.chips ([{ id: 'day', label: 'Day' }, { id: 'night', label: 'Night' }, { id: 'saver', label: 'Saver' }], dim0.mode,
        (mode) => { dimSent = Date.now(); showDimMode (mode); GR.send ({ op: 'bright.mode', mode }); }, 'dim-modes') : null;
    const showDimMode = (mode) => [...dimModes.children].forEach ((b, i) => b.classList.toggle ('on', ['day', 'night', 'saver'][i] === mode));
    const wakeSwitch = GR.toggle (!! (dim0 && dim0.wake), (on) => { dimSent = Date.now(); GR.send ({ op: 'bright.set', what: 'wake', value: on }); }, 'Wake');
    let dimShown = dim0 ? dim0.mode : '';
    const dimCard = dim0 ? h ('section', { class: 'card' },
        h ('h2', { text: 'Brightness' }),
        h ('div', { class: 'fader-row' },
            GR.valueFader ({ id: 'dimMain', label: 'Main', unit: '', whole: true, min: 10, max: 100, def: dim0.mode === 'day' ? 100 : dim0.mode === 'night' ? 30 : 50, kind: 'knob' }, dim0.main, (v) => dimSet ('main', Math.round (v))),
            GR.valueFader ({ id: 'dimSw', label: 'Sw scr', unit: '', whole: true, min: 10, max: 100, def: dim0.mode === 'day' ? 100 : dim0.mode === 'night' ? 30 : 50, kind: 'knob' }, dim0.sw, (v) => dimSet ('sw', Math.round (v))),
            h ('div', { class: 'fader-side' }, dimModes)),
        h ('div', { class: 'dim-how' },
            h ('label', { class: 'inline' }, 'Wake', wakeSwitch),
            h ('label', { class: 'inline' }, 'For', GR.select ([5, 10, 20, 30, 60].map ((n) => ({ id: n, label: n + ' s' })), dim0.wakeSec, (v) => GR.send ({ op: 'bright.set', what: 'wakeSec', value: Number (v) }), 'Wake for')),
            h ('label', { class: 'inline' }, 'Main by', GR.select ([{ id: 'picture', label: 'Picture' }, { id: 'ddc', label: 'DDC' }, { id: 'wire', label: 'Wire' }], dim0.mainHow, (v) => GR.send ({ op: 'bright.set', what: 'mainHow', value: v }), 'Main by')),
            h ('label', { class: 'inline' }, 'Sw scr by', GR.select ([{ id: 'picture', label: 'Picture' }, { id: 'backlight', label: 'Backlight' }], dim0.swHow, (v) => GR.send ({ op: 'bright.set', what: 'swHow', value: v }), 'Sw scr by')),
            // Night by the clock and Saver by the power sense wire (5 Dec 2026, docs/brightness.md).
            h ('label', { class: 'inline' }, 'Night by', GR.select ([{ id: 'off', label: 'Hand' }, { id: 'sunset', label: 'Sunset' }, { id: 'time', label: 'Time' }], dim0.auto || 'off', (v) => GR.send ({ op: 'bright.set', what: 'auto', value: v }), 'Night by')),
            h ('label', { class: 'inline' }, 'Night at', GR.select (dimTimes, dim0.nightAt, (v) => GR.send ({ op: 'bright.set', what: 'nightAt', value: Number (v) }), 'Night at')),
            h ('label', { class: 'inline' }, 'Saver by', GR.select ([{ id: 'hand', label: 'Hand' }, { id: 'wire', label: 'Wire' }], dim0.saverAuto ? 'wire' : 'hand', (v) => GR.send ({ op: 'bright.set', what: 'saverAuto', value: v === 'wire' }), 'Saver by'))),
        dimAuto,
        dimNote) : null;
    const drawDim = (l) =>
    {
        const x = l.dim || {};
        if (dim0 && x.mode && Date.now() - dimSent > 1500)
        {
            wakeSwitch.setOn (!! x.wake);
            // Another set-up (picked here, on the top bar's chip, or by the clock): the two knobs show that set-up's own levels, so draw afresh.
            if (x.mode !== dimShown) { dimShown = x.mode; showDimMode (x.mode); if (! GR.dragging) GR.render(); }
        }
        const autoText = [x.nightText || '', x.saverAuto ? (x.power === 'mains' ? 'On the mains.' : x.power === 'bank' ? 'No mains: on the bank.' : '') : ''].filter (Boolean).join (' ');
        dimAuto.hidden = ! autoText;
        if (dimAuto.textContent !== autoText) dimAuto.textContent = autoText;
        dimNote.hidden = ! x.note;
        if (x.note && dimNote.textContent !== x.note) dimNote.textContent = x.note;
    };

    const load = h ('b'), late = h ('b');

    // ---- the interface (12 Dec 2026, the move to the Scarlett): the emergency rate switch (Tom's idea) and the input layout ----
    //      96k / 64 is Tom's standard, 48k / 32 the fallback; the rig remembers the one picked. A switch reopens the interface:
    //      a moment of silence and every loop cleared, so it asks first. The layout puts the Scarlett's sockets where songs and
    //      acts expect them (src/InputPatch.h); the switch shows only on a Scarlett.
    const rateChoice = (rate, big, small) => h ('button', { class: 'choice' + (r.rate === rate ? ' on' : ''), disabled: ! r.rateCan || !! r.rateWhyNot || r.rate === rate,
        onclick: () => GR.ask ('Switch to ' + big + '? The sound stops for a moment and every loop is cleared. Not during a song.', 'Switch',
            () => GR.send ({ op: 'audio.rate', rate }).then (() => GR.render())) },
        h ('b', { text: big }), h ('small', { text: small }));
    const audioCard = r.open ? h ('section', { class: 'card' },
        h ('h2', { text: 'Audio' }),
        h ('div', { class: 'choices' }, rateChoice (96000, '96k / 64', 'Standard'), rateChoice (48000, '48k / 32', 'Fallback')),
        r.rateWhyNot ? h ('p', { class: 'hint', text: r.rateWhyNot }) : null,
        r.layoutCan ? h ('div', { class: 'row' }, h ('label', { text: 'Scarlett inputs' }),
            GR.toggle (!! r.layoutWanted, (on) => order ({ op: 'audio.inputs', layout: on ? 'scarlett' : 'straight' }), 'Scarlett inputs')) : null) : null;

    // The start-up check's door: one big button, coloured by the worst line (Tom: before every gig).
    const startWord = h ('small');
    const startButton = h ('button', { class: 'choice go start-door', onclick: () => { GR.rigGo ({ kind: 'start' }); } },
        h ('b', { text: 'Start-up check' }), startWord);

    // Shut down (Tom, 18 Dec 2026, as his desks do): the computer shuts down the ordinary way, then the wall switch is safe.
    const offButton = r.canOff ? h ('button', { class: 'choice', onclick: () => GR.ask ('Shut the rig down? The sound stops. Switch off at the wall once the screen has gone dark.', 'Shut down',
            () => GR.send ({ op: 'rig.off', sure: true }, true).then (() => { if (GR.demo) GR.render(); }), { danger: true }) },
        h ('b', { text: 'Shut down' }), h ('small', { text: 'Then switch off at the wall' })) : null;
    // Gig mode (18 Dec 2026, Tom's yes; docs/gig-mode.md): set-ups cannot be changed while it is on. Not the carry lock.
    const gigCard = h ('section', { class: 'card gig-card' },
        h ('div', { class: 'row' }, h ('h2', { text: 'Gig mode' }),
            GR.toggle (!! r.gig, (on) => GR.send ({ op: 'gig.set', on }).then (() => GR.render()), 'Gig mode')),
        h ('p', { class: 'hint', text: r.gig ? 'On: nothing saved can be changed. Playing, faders, EQ, songs and soundcheck work.' : 'Off: set-ups can be changed.' }));

    // The Board check's door: the plywood test board, part by part (boardcheck.js). A workshop tool, so it sits low on the screen.
    const bringDoor = GR.boardCheckDoor();

    const demoCard = GR.demo ? h ('section', { class: 'card demo-card' },
            h ('h2', { text: 'This is the demo' }),
            h ('p', { text: 'Nothing here is connected to the rig, so nothing can break. The songs, sounds and mixer are a copy of Tom\'s laptop set-up. The looper is a simple stand-in that follows the switches, so the loops are pretend and the meters are made up.' }),
            h ('p', { class: 'hint', text: 'Loading a preset or a mixer set-up only says what would happen, because the demo does not have those files. Everything else can be changed, built, tried and saved, and is forgotten when the demo starts again.' }),
            h ('button', { class: 'btn', onclick: () => GR.ask ('Start the demo again from the beginning?', 'Start again', () => { GR.demoRig.reset(); GR.toast ('The demo is back at the start.'); }) }, 'Start the demo again')) : null;
    const factsCard = h ('section', { class: 'card' },
            h ('h2', { text: 'Rig' }),
            h ('dl', { class: 'facts' },
                h ('dt', { text: 'Audio' }), h ('dd', { text: r.open ? r.device : 'No audio device is open' }),
                h ('dt', { text: 'Rate / buffer' }), h ('dd', { text: r.open ? (r.rate / 1000) + ' kHz, ' + r.buffer + ' samples' : 'not running' }),
                r.pedal ? h ('dt', { text: 'RC-600' }) : null, r.pedal ? h ('dd', { text: 'Connected' }) : null,     // only while plugged in (14 Dec 2026)
                h ('dt', { text: 'DSP peak' }), h ('dd', {}, load),
                h ('dt', { text: 'Late' }), h ('dd', {}, late),
                h ('dt', { text: 'Build' }), h ('dd', { text: s.build })));
    const reportCard = h ('section', { class: 'card' },
            h ('h2', { text: 'Report' }),
            h ('button', { class: 'btn primary', onclick: copyReport }, 'Copy report'),
            reportBox);

    // The Rig screen as a front page of doors, like Record (UI sweep, 1 Jan 2027, Trial R2): the start-up check, Shut down, Gig mode
    // and the health list stay on the front; every other card has a page of its own, whole, with Back. Only where a card is reached
    // from changes.
    const doors = [
        { id: 'backup',  label: 'Backup',         cards: [backupCard] },
        { id: 'wifi',    label: 'Wi-Fi',          cards: [wifiCard] },
        { id: 'dim',     label: 'Brightness',     cards: [dimCard] },
        { id: 'clock',   label: 'Clock',          cards: [clockCard] },
        { id: 'hist',    label: 'History',        cards: [histCard] },
        { id: 'audio',   label: 'Audio',          cards: [factsCard, audioCard] },
        { id: 'spare',   label: 'Spare drive',    cards: [spareCard] },
        { id: 'recover', label: 'Crash recovery', cards: [recoverCard] },
        { id: 'notes',   label: 'Report',         cards: [reportCard, notesCard] },
        { id: 'demo',    label: 'Demo',           cards: [demoCard] },
    ].filter ((d) => d.cards[0]);
    const door = page && page.kind === 'card' ? doors.find ((d) => d.id === page.id) : null;
    if (page && ! door) GR.ui.rigPage = null;

    if (door)
    {
        root.classList.add ('rig-card', 'rig-card-' + door.id);
        root.append (pageHead (() => { GR.rigGo (null); }, 'Rig', door.label), door.cards);
    }
    else
    {
        root.classList.add ('rig-front');
        root.append (
            h ('div', { class: 'rig-top' }, startButton, offButton, gigCard),
            // The warnings at the top of the health card, so the front keeps two rows and fits the board (Tom, 2 Jan 2027).
            h ('section', { class: 'card rig-health' }, r.warnings.map ((w) => h ('div', { class: 'note warn', text: w })), healthHead, healthList),
            h ('div', { class: 'choices rig-doors' },
                doors.map ((d) => h ('button', { class: 'choice go', onclick: () => { GR.rigGo ({ kind: 'card', id: d.id }); } }, h ('b', { text: d.label }))),
                bringDoor.el));
    }

    watchBackup (backupLine, (l) =>
    {
        load.textContent = Math.round ((l.load || 0) * 100) + '%';
        late.textContent = String (l.late || 0);
        drawHealth (l);
        drawRecover (l);
        drawSpare (l);
        drawClock (l);
        drawDim (l);
        startButton.className = 'choice go start-door lv' + (l.worst || 0);
        startWord.textContent = ['Ready to play.', 'Something to check first.', 'Something to fix first.'][l.worst || 0];
        bringDoor.follow (l);
    });
};

/** The start-up check (3 Dec 2026, docs/remote.md "The start-up check"): one screen for the board, landscape first. Every line of
 *  the health list (src/Health.cpp) as a big tile coloured green, amber or red, the In tile with a meter for each socket in use,
 *  and one word across the top. Nothing here decides a colour: the rig does, so the report and the screen always agree. */
function startCheck (root)
{
    const words = ['READY', 'CHECK', 'FIX FIRST'];
    const banner = h ('div', { class: 'start-banner' });
    const grid = h ('div', { class: 'start-grid' });
    const tiles = {};
    const meters = h ('div', { class: 'start-meters' });
    const meterRows = {};
    const back = () => { GR.rigGo (null); };

    // Where a tap on a tile goes: the place that fixes it.
    const goes = {
        song: () => GR.go ('songs', true),
        backup: () => { GR.rigGo ({ kind: 'card', id: 'backup' }); },      // the Backup card's own page (Trial R2)
        restore: () => { GR.rigGo ({ kind: 'card', id: 'backup' }); },
    };

    const tileFor = (x) =>
    {
        if (tiles[x.id]) return tiles[x.id];
        const label = h ('b'), word = h ('em'), text = h ('span');
        const go = goes[x.id];
        const el = h (go ? 'button' : 'div', { class: 'start-tile', onclick: go || null }, h ('div', { class: 'start-tile-head' }, label, word), text);
        if (x.id === 'inputs') { el.classList.add ('wide'); el.append (meters); }
        tiles[x.id] = { el, label, word, text };
        return tiles[x.id];
    };

    const meterFor = (k) =>
    {
        if (meterRows[k.s]) return meterRows[k.s];
        const bar = h ('i'), mark = h ('span', { class: 'start-mark' });
        const row = h ('div', { class: 'start-meter' }, h ('b', { text: k.n }), h ('small', { text: GR.inName (k.s) }), h ('div', { class: 'start-bar' }, bar), mark);
        meterRows[k.s] = { row, bar, mark };
        return meterRows[k.s];
    };

    const draw = (l) =>
    {
        const lines = l.health || [];
        const worst = l.worst || 0;
        banner.className = 'start-banner lv' + worst;
        banner.textContent = lines.length ? words[worst] : 'Waiting for the rig';

        const shown = lines.filter ((x) => x.id !== 'notes').map ((x) =>
        {
            const t = tileFor (x);
            t.el.className = 'start-tile lv' + x.level + (x.id === 'inputs' ? ' wide' : '');
            t.label.textContent = x.label;
            t.word.textContent = ['OK', 'Check', 'Fix', 'Note'][x.level] || '';
            t.text.textContent = x.text;
            return t.el;
        });

        if (shown.length !== grid.children.length || shown.some ((el, i) => grid.children[i] !== el)) grid.replaceChildren (...shown);

        const ins = l.ins || [];
        const rows = ins.map ((k) =>
        {
            const m = meterFor (k);
            m.bar.style.width = Math.round (GR.meterPos (k.pk) * 100) + '%';
            m.row.className = 'start-meter' + (k.hot ? ' hot' : k.heard ? ' heard' : '');
            m.mark.textContent = k.hot ? 'Full' : k.heard ? '\u2713' : '-';
            return m.row;
        });

        if (rows.length !== meters.children.length || rows.some ((el, i) => meters.children[i] !== el)) meters.replaceChildren (...rows);
    };

    root.classList.add ('start-page');
    root.append (
        pageHead (back, 'Rig', 'Start-up check', 'Play or speak into every input.'),
        h ('div', { class: 'start-top' },
            banner,
            h ('button', { class: 'choice start-act', onclick: () => GR.send ({ op: 'start.reset' }).then (() => GR.toast ('Every input starts again unheard.')) },
                h ('b', { text: 'Check again' }), h ('small', { text: 'Inputs start unheard.' })),
            h ('button', { class: 'choice start-act', onclick: () => GR.go ('looper', true) },
                h ('b', { text: 'Ready' }), h ('small', { text: 'To the Looper.' }))),
        grid);

    GR.onLive = draw;
    draw (GR.live || {});
}

/** The Rig screen's backup line follows the copy; the screen is drawn again when a copy starts or ends. */
function watchBackup (line, more)
{
    let was = !! (GR.live && GR.live.backup && GR.live.backup.on);
    GR.onLive = (l) =>
    {
        const b = l.backup || {};
        if (!! b.on !== was) { was = !! b.on; GR.render(); return; }
        line.textContent = b.on ? b.now + ' (' + Math.round ((b.done || 0) * 100) + '%). Leave the drive in.' : (b.result || '');
        line.className = 'hint' + (b.failed && ! b.on ? ' bad' : '');
        if (more) more (l);
    };
    GR.onLive (GR.live || {});
}

})();


// ---------------------------------------------------------------- the strobe tuner, filling the screen

/* While the tuner is on it lies over everything (docs/tuner.md): a big note and four rows of
 * purple bands that stand still when the string is in tune, slide right when it is sharp and
 * left when it is flat. The rig's own screen draws its bands from the sound itself; a phone
 * hears about the note eight times a second, so here the bands are moved along by how far out
 * the note is (the same speed, a moment behind). The rig works out the whole cents to show,
 * whether that is in tune and how fast the bands move (30 Nov 2026), so the two screens agree. */
GR.strobe = (() =>
{
    let box = null, canvas, note, octave, line, foot, flat, sharp, shown = false;
    let turn = 0, slip = 0, target = 0, glow = 0.16, heard = false, last = 0, frame = 0;

    const silence = (tu) => tu.silence || (tu.mutes === false ? 'nothing' : 'guitars');

    const words = (s) =>
    {
        const tu = s.tuner, how = silence (tu), chans = tu.channels || [];
        const quiet = chans.filter ((c) => c.silent).map ((c) => c.name), live = chans.filter ((c) => ! c.silent).map ((c) => c.name);
        if (! (s.mixer && s.mixer.on)) return 'Mixer off: nothing is muted.';
        if (how === 'main') return 'Mutes the main mix. Monitors and break music stay.';
        if (how === 'nothing') return 'Nothing is muted.';
        if (! quiet.length) return 'No guitar channels set: nothing is muted.';
        return (tu.monitors !== false ? 'Muted in PA (live in monitors): ' : 'Muted: ') + quiet.join (', ') + '.' + (live.length ? ' Live: ' + live.join (', ') + '.' : '');
    };

    const build = () =>
    {
        canvas = h ('canvas', { class: 'strobe-bands' });
        note = h ('span', { class: 'strobe-letter', text: '-' });
        octave = h ('sub');
        line = h ('div', { class: 'strobe-line' });
        foot = h ('div', { class: 'strobe-foot' });
        flat = h ('div', { class: 'strobe-side', text: '\u25C0 FLAT' });
        sharp = h ('div', { class: 'strobe-side', text: 'SHARP \u25B6' });
        box = h ('div', { class: 'strobe', role: 'dialog', 'aria-label': 'Tuner' },
            h ('div', { class: 'strobe-head' },
                h ('b', { text: 'TUNER' }),
                h ('span', { class: 'grow' }),
                h ('button', { class: 'strobe-btn', onclick: () => { GR.ui.strobeHidden = true; GR.go ('tools'); follow (GR.live || {}); } }, 'Options'),
                h ('button', { class: 'strobe-btn', onclick: () => { GR.send ({ op: 'tuner.on', on: false }, true).then (() => GR.render()); if (GR.live && GR.live.tuner) GR.live.tuner.on = false; follow (GR.live || {}); GR.render(); } }, 'Done')),
            h ('div', { class: 'strobe-note' }, flat, h ('div', { class: 'strobe-name' }, note, octave), sharp),
            line, canvas, foot);
        document.body.append (box);
    };

    const draw = (time) =>
    {
        if (! shown) return;
        frame = requestAnimationFrame (draw);
        const dt = Math.min (0.1, (time - (last || time)) / 1000);
        last = time;
        slip += (target - slip) * Math.min (1, dt * 10);      // eases between the rig's readings
        if (heard) turn += slip * dt;

        const scale = window.devicePixelRatio || 1, w = canvas.clientWidth, hgt = canvas.clientHeight;
        if (canvas.width !== Math.round (w * scale) || canvas.height !== Math.round (hgt * scale)) { canvas.width = Math.round (w * scale); canvas.height = Math.round (hgt * scale); }
        const g = canvas.getContext ('2d');
        g.setTransform (scale, 0, 0, scale, 0, 0);
        g.clearRect (0, 0, w, hgt);

        const rows = 4, gap = Math.max (4, hgt * 0.035), rowH = (hgt - gap * (rows - 1)) / rows;

        for (let row = 0; row < rows; ++row)
        {
            const times = 1 << row, period = w / ((w < 520 ? 2 : 3) * times), y = hgt - rowH * (row + 1) - gap * row;
            const t = turn * times, offset = (t - Math.floor (t)) * period;
            const blur = GR.clamp ((Math.abs (slip) * times - 7) / 9, 0, 1);
            g.fillStyle = 'rgba(42, 22, 66, .55)';
            g.beginPath(); g.roundRect (0, y, w, rowH, 5); g.fill();
            g.save(); g.clip();
            if (blur > 0) { g.fillStyle = 'rgba(177, 77, 255, ' + (glow * 0.42 * blur) + ')'; g.fillRect (0, y, w, rowH); }
            if (blur < 1)
            {
                g.fillStyle = 'rgba(177, 77, 255, ' + (glow * (1 - blur)) + ')';
                for (let x = offset - period; x < w; x += period) { g.beginPath(); g.roundRect (x, y, period * 0.5, rowH, Math.min (5, period * 0.12)); g.fill(); }
            }
            g.restore();
        }
    };

    const follow = (l) =>
    {
        const t = l.tuner || {}, tu = (GR.state && GR.state.tuner) || {};
        if (! t.on) GR.ui.strobeHidden = false;
        const want = !! t.on && tu.fullScreen !== false && ! GR.ui.strobeHidden;

        if (want !== shown)
        {
            if (want && ! box) build();
            shown = want;
            if (box) box.hidden = ! want;
            cancelAnimationFrame (frame);
            if (want) { last = 0; turn = 0; frame = requestAnimationFrame (draw); }
        }

        if (! shown) return;

        heard = !! t.heard;
        const cents = t.whole === undefined ? Math.round (Number (t.cents) || 0) : t.whole, c = Math.abs (cents);
        const inTune = heard && (t.inTune === undefined ? c < 3 : !! t.inTune);
        target = heard ? (t.rate === undefined ? (Number (t.cents) || 0) * 0.015 : Number (t.rate)) : 0;      // periods a second the coarse row moves
        glow = ! heard ? 0.16 : 0.45 + 0.55 * (t.strength === undefined ? 0.8 : t.strength);
        const name = heard ? String (t.name) : '-';
        note.textContent = name.replace (/[-0-9]/g, '');
        octave.textContent = heard ? name.replace (/[^-0-9]/g, '') : '';
        box.className = 'strobe' + (! heard ? ' rest' : inTune ? ' good' : '');
        flat.className = 'strobe-side' + (heard && ! inTune && cents < 0 ? ' on' : '');
        sharp.className = 'strobe-side' + (heard && ! inTune && cents > 0 ? ' on' : '');
        line.textContent = ! heard ? 'Play one string' : inTune ? 'In tune' : c + (c === 1 ? ' cent ' : ' cents ') + (cents < 0 ? 'flat' : 'sharp');
        foot.textContent = GR.state ? words (GR.state) + (t.socket >= 0 ? ' Listening to input ' + (t.socket + 1) + '.' : '') : '';
    };

    return { follow, words, silence };
})();
