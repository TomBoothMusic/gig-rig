/* The remote screen: the looper arrangement builder (docs/remote.md, "Building a looper layout").
 *
 * The builder works on a draft: a copy of the loaded song's layout (state.layout, the numbers
 * described in src/LooperLayout.h). Nothing reaches the looper until Try or Save, and the
 * rig checks the layout again when it arrives (layout::fromJson).
 *
 * Tom's rule (28 Nov 2026): many pages with few, big controls. So the builder is a home page
 * (the song, six track tiles, and the way to Switches, Links and Song) that leads to one page
 * per track and one page per switch. Every choice is a big button, not a drop-down list.
 * Short labels as on a sound desk (docs/labels.md, "The Build screen").
 *
 * Left out on purpose (Tom, 27 Nov 2026): reverse, one-shot, fades, replace overdub, half speed.
 * A layout that already has a fade keeps it; the builder just does not offer to add one.
 *
 * This file only changes the screen: the orders it sends (layout.try, layout.save, layout.saveAs,
 * layout.of, layout.forget) and the numbers in a layout are the same as before.
 */
'use strict';

(() =>
{
const h = GR.h;

// ---------------------------------------------------------------- words

const kinds = [
    { id: 0, label: 'Rec/Play' },
    { id: 1, label: 'Play/Stop' },
    { id: 2, label: 'Stop' },
    { id: 3, label: 'Clear' },
    { id: 5, label: 'Undo' },
];

/** What a switch can do, in families: the main action, then what a hold or a double press adds. */
const families = [
    { id: 'rec',    label: 'Rec/Play',  track: true,  variants: [['record play', 'Tap only'], ['record play, hold undo', 'Hold: Undo'],
                                                                 ['record play, hold undo, double stop', 'Hold: Undo · 2x: Stop'],
                                                                 ['record play, hold undo or clear, double stop', 'Hold: Undo/Clr · 2x: Stop']] },
    { id: 'play',   label: 'Play/Stop', track: true,  variants: [['play stop', 'Tap only'], ['play stop, hold undo', 'Hold: Undo'], ['play stop, hold undo or clear', 'Hold: Undo/Clr']] },
    { id: 'stop',   label: 'Stop',      track: true,  variants: [['stop', 'Tap only'], ['stop, hold clear', 'Hold: Clr'], ['stop, double clear', '2x: Clr']] },
    { id: 'clear',  label: 'Clear',     track: true,  variants: [['clear', '']] },
    { id: 'undo',   label: 'Undo',      track: true,  variants: [['undo redo', '']] },
    { id: 'all',    label: 'All',       track: false, variants: [['all start stop', 'Tap only'], ['all start stop, hold clear all', 'Hold: Clr all'], ['all start stop, double clear all', '2x: Clr all']] },
    { id: 'clrall', label: 'Clr all',   track: false, variants: [['clear all', '']] },
    { id: 'bank',   label: 'Bank',      track: false, variants: [['bank', '']] },
    { id: 'none',   label: 'None',      track: false, variants: [['nothing', '']] },
];

const familyOf = (words) => families.find ((f) => f.variants.some ((v) => v[0] === words));
const fnFor = (words) => GR.state.functions.find ((f) => f.words === words);
const cap = (t) => t.charAt (0).toUpperCase() + t.slice (1);

// Colour by place (Tom, 1 Dec 2026: he finds his way by how a page looks more than by what it says).
// Each track keeps one colour everywhere in the builder, in rainbow order so the place gives the colour;
// each input wears its chain's colour from the mixer; each of the three pages behind Home has its own.
const trackColours = ['#ff6b6b', '#ffa94d', '#f5d63d', '#5ed38a', '#4fb3ff', '#b68cff'];
const pageColours = { switches: '#e86fd0', links: '#2bc4b4', song: '#f2a93b' };    // Song in the Songs list's orange (Tom, 1 Dec 2026)
const trackColour = (n) => n === -2 ? '#f2a93b' : n < 0 ? '#95a1af' : trackColours[n] || '';
const sourceColour = (name) => (GR.chainColours || {})[name] || '';
const hue = (el, colour) => { if (colour) { el.classList.add ('tinted'); el.style.setProperty ('--hue', colour); } return el; };

/** "T1 Acoustic + Stomp" style names for a track's inputs. */
const inputsShort = (inputs) =>
{
    const names = GR.state.sources.filter ((s) => inputs & s.bit).map ((s) => cap (s.name));
    if (names.length > 2 && names.length === GR.state.sources.length) return 'Every input';
    return names.length ? names.join (' + ') : 'No input';
};

const barsText = (b) => b === 0 ? 'Free' : b + (b === 1 ? ' bar' : ' bars');

/** "T2 Play/Stop", "All" for a link's target number. */
GR.linkTarget = (tgt) =>
{
    if (tgt === 80) return 'All';
    const current = tgt >= 66 && tgt < 77;
    const track = current ? -1 : Math.floor (tgt / 11), kind = current ? tgt - 66 : tgt % 11;
    const k = kinds.find ((x) => x.id === kind);
    if (! k || (! current && track > 5)) return 'An RC-600 action this looper does not copy (number ' + tgt + ')';
    return (current ? 'Cur' : 'T' + (track + 1)) + ' ' + k.label;
};

/** False for a target the looper does not copy (kept in the layout so nothing from the RC-600 is lost). */
GR.linkKnown = (tgt) => ! GR.linkTarget (tgt).startsWith ('An RC-600');

/** The track a link acts on: 0 to 5, -1 the current track, -2 all of them. */
GR.linkTrack = (tgt) => tgt === 80 ? -2 : tgt >= 66 && tgt < 77 ? -1 : Math.floor (tgt / 11);

const linkSource = (src) =>
{
    if (src >= 0 && src <= 5)       return 'T' + (src + 1) + ' recs';
    if (src >= 6 && src <= 11)      return 'T' + (src - 5) + ' plays';
    const sw = GR.sourceSwitch (src);
    if (sw >= 0)                    return GR.padName (sw) + (src >= 13 && src <= 30 ? ' bank ' + (Math.floor ((src - 13) / 9) + 1) : '');
    return 'RC-600 source ' + src;
};

const sameLayout = (a, b) => JSON.stringify (a) === JSON.stringify (b);

// ---------------------------------------------------------------- the draft

/** The draft, started again from the loaded layout whenever that changes and the draft has no changes of its own. */
function draft()
{
    const s = GR.state, ui = GR.ui;
    const loadedKey = s.current + '|' + JSON.stringify (s.layout);

    if (! ui.draft || (! ui.draftDirty && ui.draftKey !== loadedKey))
    {
        ui.draft = GR.copy (s.layout);
        ui.draftKey = loadedKey;
        ui.draftDirty = false;
        ui.draftFrom = (s.songs[s.current] || {}).name || '';
        ui.draftTempo = s.layout.tempo >= 30;
    }

    return ui.draft;
}

const touch = () => { GR.ui.draftDirty = ! sameLayout (GR.ui.draft, GR.state.layout); };
const change = (fn) => { fn (GR.ui.draft); touch(); GR.render(); };
const go = (page) => { GR.ui.buildPage = page; const m = document.getElementById ('main'); if (m) m.scrollTop = 0; GR.render(); };

/** A big button that is picked or not. */
const pick = (label, on, onclick, o) =>
    hue (h ('button', Object.assign ({ class: 'pick' + (on ? ' on' : '') + (o && o.cls ? ' ' + o.cls : ''), 'aria-pressed': on ? 'true' : 'false', onclick }, o && o.attrs),
        h ('b', { text: label }), o && o.sub ? h ('small', { text: o.sub }) : null), o && o.colour);

/** Colours a whole builder page: its head and its picked buttons. */
const paint = (root, colour) => { root.classList.add ('bpage'); root.style.setProperty ('--page', colour); };

const picks = (cls, kids) => h ('div', { class: 'picks ' + (cls || '') }, kids);

const section = (label, ...kids) => h ('section', { class: 'card' }, h ('div', { class: 'label', text: label }), kids);

// The same big buttons for the Effects screen's pages (fxpages.js).
GR.bkit = { pick, picks, section, paint, hue, pageColours, trackColour };

// ---------------------------------------------------------------- the switches, as numbers

const switchSource = (bank, sw) => GR.switchSource (bank, sw);
const switchName = (bank, sw) => GR.padName (sw);

/** The switches that act on a track (for its page), as "SW1 Rec/Play". */
function switchesOn (d, track)
{
    const out = [];
    [0, 1].forEach ((bank) => d.banks[bank].forEach ((code, sw) =>
    {
        const w = GR.describe (code);
        if (w.track === track) out.push ((bank ? 'B2 ' : '') + 'SW' + (sw + 1) + ' ' + w.short);
    }));
    d.links.forEach ((l) =>
    {
        if (! GR.linkKnown (l.tgt) || l.tgt === 80) return;
        const t = l.tgt >= 66 && l.tgt < 77 ? -1 : Math.floor (l.tgt / 11);
        if (t === track) out.push ('+ ' + linkSource (l.src));
    });
    return out;
}

// ---------------------------------------------------------------- a link's target: which track, and what it does

function targetPicks (tgt, set)
{
    const all = tgt === 80;
    const current = tgt >= 66 && tgt < 77;
    const track = all ? -2 : current ? -1 : Math.floor (tgt / 11);
    const kind = all ? 0 : current ? tgt - 66 : tgt % 11;
    const make = (tr, k) => tr === -2 ? 80 : tr === -1 ? 66 + k : tr * 11 + k;
    const d = GR.ui.draft;

    return [
        h ('div', { class: 'label', text: 'Track' }),
        picks ('tracks7', [0, 1, 2, 3, 4, 5].map ((n) => pick ('T' + (n + 1), track === n, () => set (make (n, kind)), { sub: inputsShort (d.tracks[n].inputs), colour: trackColour (n) }))
            .concat ([pick ('Cur', track === -1, () => set (make (-1, kind)), { sub: 'Last used' }), pick ('All', all, () => set (80), { sub: 'Start/stop' })])),
        all ? null : h ('div', { class: 'label', text: 'Does' }),
        all ? null : picks ('', kinds.map ((k) => pick (k.label, kind === k.id, () => set (make (track, k.id))))),
    ];
}

function targetSheet (title, i)
{
    GR.openSheet ({ title, build: (close) =>
    {
        const l = GR.ui.draft.links[i];
        if (! l) { close(); return []; }
        return [
            targetPicks (l.tgt, (tgt) => change ((x) => { x.links[i].tgt = tgt; })),
            h ('div', { class: 'row end' },
                h ('button', { class: 'btn danger-ghost', onclick: () => { close(); change ((x) => { x.links.splice (i, 1); }); } }, 'Remove'),
                h ('button', { class: 'btn primary', onclick: close }, 'Done')),
        ];
    } });
}

// ---------------------------------------------------------------- home

function home (root, d)
{
    const s = GR.state;

    const tile = (t, i) =>
    {
        // A track no switch or link reaches is drawn quiet, so a one-track song reads as one track (Tom, 30 Nov 2026).
        const lanes = Math.min (GR.lanesFor (t.inputs), s.maxLanes);
        const used = t.inputs && switchesOn (d, i).length > 0;
        return hue (h ('button', { class: 'btile' + (used ? '' : ' idle'), onclick: () => go ({ kind: 'track', i }) },
            h ('b', { text: 'T' + (i + 1) }),
            h ('span', { class: 'btile-in', text: used ? inputsShort (t.inputs) : 'Unused' }),
            h ('small', { text: used ? barsText (t.bars) + (lanes > 1 ? ' · ' + lanes + ' lanes' : '') : t.inputs ? 'No switch' : 'No input' }),
            h ('span', { class: 'btile-dots' }, s.sources.filter ((x) => t.inputs & x.bit).map ((x) => h ('i', { style: { background: sourceColour (x.name) } })))), trackColour (i));
    };

    const nav = (label, sub, page) => hue (h ('button', { class: 'bnav', onclick: () => go (page) }, h ('b', { text: label }), h ('small', { text: sub }), h ('span', { class: 'bnav-go', text: '›' })), pageColours[page.kind]);
    const extras = d.links.filter ((l) => l.src > 11).length, links = d.links.length - extras;

    root.append (
        h ('div', { class: 'btiles' }, d.tracks.map (tile)),
        h ('div', { class: 'bnavs' },
            nav ('Switches', '2 banks', { kind: 'switches' }),
            nav ('Links', (links ? links + (links === 1 ? ' link' : ' links') : 'No links') + (extras ? ' · ' + extras + ' in combos' : ''), { kind: 'links' }),
            nav ('Song', d.beats + ' beats' + (GR.ui.draftTempo ? ' · ' + d.tempo + ' BPM' : ''), { kind: 'song' })));
}

// ---------------------------------------------------------------- one track

function trackPage (root, d, i)
{
    const t = d.tracks[i], s = GR.state;
    const lanes = GR.lanesFor (t.inputs);
    const set = (fn) => change ((x) => fn (x.tracks[i]));
    const lengths = [0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32];
    if (! lengths.includes (t.bars)) lengths.push (t.bars);

    const stops = [{ id: 0, label: 'Now' }, { id: 2, label: 'Loop end' }];
    if (t.stop === 1) stops.splice (1, 0, { id: 1, label: 'Fade (old)' });

    const uses = switchesOn (d, i);
    paint (root, trackColour (i));

    root.append (
        GR.pageHead (() => go (null), 'Build', 'Track ' + (i + 1),
            lanes === 0 ? 'No input' : lanes === 1 ? '1 lane' : Math.min (lanes, s.maxLanes) + ' lanes',
            GR.stepButtons (i, 6, (to) => go ({ kind: 'track', i: to }), 'track')),
        section ('In',
            picks ('sources', s.sources.map ((src) => pick (cap (src.name), !! (t.inputs & src.bit), () => set ((x) => { x.inputs ^= src.bit; }), { colour: sourceColour (src.name), cls: 'own' }))),
            lanes > s.maxLanes ? h ('div', { class: 'note', text: lanes + ' sockets, ' + s.maxLanes + ' lanes max: the last share a lane.' }) : null),
        section ('Length',
            picks ('lengths', lengths.map ((b) => pick (b === 0 ? 'Free' : String (b), t.bars === b, () => set ((x) => { x.bars = b; }))))),
        h ('div', { class: 'bpair' },
            section ('Restart',
                picks ('', [{ id: 0, label: 'In place' }, { id: 1, label: 'Bar 1' }, { id: 2, label: '1st note' }].map ((o) => pick (o.label, t.ret === o.id, () => set ((x) => { x.ret = o.id; }))))),
            section ('Stop',
                picks ('', stops.map ((o) => pick (o.label, t.stop === o.id, () => set ((x) => { x.stop = o.id; })))))),
        section ('Level',
            // A desk fader with its buttons beside it (Tom, 8 Dec 2026), in place of a slider lying down.
            h ('div', { class: 'fader-row' },
                GR.valueFader ({ id: 'level', label: 'Level', unit: '', whole: true, min: 0, max: 200, def: 100, kind: 'knob' }, t.level,
                    (v, done) => { if (done) set ((x) => { x.level = GR.clamp (Math.round (v), 0, 200); }); }),
                h ('div', { class: 'fader-side' },
                    h ('button', { class: 'btn step', 'aria-label': 'Level up', onclick: () => set ((x) => { x.level = Math.min (200, x.level + 1); }) }, '+'),
                    h ('button', { class: 'btn step', 'aria-label': 'Level down', onclick: () => set ((x) => { x.level = Math.max (0, x.level - 1); }) }, '\u2212'),
                    h ('button', { class: 'btn', onclick: () => set ((x) => { x.level = 100; }) }, '100')))),
        uses.length ? h ('p', { class: 'hint', text: 'Used by: ' + uses.join (', ') }) : h ('p', { class: 'hint', text: 'No switch uses this track yet.' }));
}

// ---------------------------------------------------------------- the switch board

function switchesPage (root, d)
{
    const bank = GR.ui.buildBank || 0;

    const tile = (sw) =>
    {
        if (sw === 17) return GR.pageTile();
        const code = sw < 9 ? d.banks[bank][sw] : 0;
        const what = GR.describe (code);
        const extras = d.links.filter ((l) => l.src === switchSource (bank, sw) && GR.linkKnown (l.tgt));
        const own = GR.ownJob (sw);
        // What the effects do with this switch (Tom, 7 Dec 2026: drives on FX D and FX E showed on the Effects screen's Switches
        // page and not here). Shown only: an effect's switch is set on the Effects screen.
        const fx = (GR.state.switches[sw] || {}).effects || '';
        const idle = ! what.short && ! extras.length && ! own && ! fx;
        const who = what.track === null ? '' : what.track < 0 ? 'Cur' : 'T' + (what.track + 1);

        const colour = what.track !== null ? trackColour (what.track) : what.short && what.short !== 'Bank' ? pageColours.switches : extras.length ? trackColour (GR.linkTrack (extras[0].tgt)) : '';
        return hue (h ('button', { class: 'pad build' + (idle ? ' idle' : ''), 'data-foot': sw, onclick: () => go ({ kind: 'switch', bank, sw }) },
            h ('span', { class: 'pad-n', text: GR.padNumber (sw) }),
            h ('span', { class: 'pad-who', text: who }),
            h ('span', { class: 'pad-fn', text: what.short || (extras.length ? '' : fx ? 'Effect' : own || 'None') }),
            extras.map ((l) => h ('span', { class: 'pad-fx', text: '+ ' + GR.linkTarget (l.tgt) })),
            fx ? h ('span', { class: 'pad-fx', text: fx }) : null), colour);
    };

    paint (root, pageColours.switches);
    root.append (
        GR.pageHead (() => go (null), 'Build', 'Switches', 'Bank ' + (bank + 1), [GR.feetChip(), GR.pedalViewChips(),
            h ('button', { class: 'btn tiny ghost', onclick: () => GR.ask ('Copy every switch of bank ' + (bank + 1) + ' onto bank ' + (2 - bank) + '?', 'Copy the bank', () => change ((x) => { x.banks[1 - bank] = x.banks[bank].slice(); })) }, 'Copy to B' + (2 - bank))]),
        GR.chips ([{ id: 0, label: 'Bank 1' }, { id: 1, label: 'Bank 2' }], bank, (b) => { GR.ui.buildBank = b; GR.render(); }),
        h ('div', { class: 'build-switches' }, GR.padGrid (tile)));
}

// ---------------------------------------------------------------- one switch

function switchPage (root, d, bank, sw)
{
    const s = GR.state;
    const src = switchSource (bank, sw);
    const code = sw < 9 ? d.banks[bank][sw] : 0;
    const now = GR.describe (code);
    const fam = now.fn ? familyOf (now.fn.words) : null;
    const track = now.track === null ? 0 : now.track;
    const extras = d.links.map ((l, i) => ({ l, i })).filter ((x) => x.l.src === src);
    const use = (s.switches[sw] || {}).effects;

    const setWords = (words, tr) => change ((x) =>
    {
        const fn = fnFor (words);
        if (fn) x.banks[bank][sw] = fn.words === 'nothing' ? 0 : GR.codeFor (fn, tr);
    });

    paint (root, pageColours.switches);

    // Step along the switches of this bank, in the order they sit (the RC-600's 11, or the board's 18).
    const order = GR.padOrder ();
    const steps = GR.stepButtons (Math.max (0, order.indexOf (sw)), order.length, (to) => go ({ kind: 'switch', bank, sw: order[to] }), 'switch');

    const main = sw < 9 ? [
        section ('Does',
            picks ('families', families.map ((f) => pick (f.label, fam === f, () => setWords (f.variants[0][0], track)))),
            ! fam && code ? h ('div', { class: 'note', text: now.long + '. Kept as it is until you pick something else.' }) : null,
            fam && fam.variants.length > 1 ? [
                h ('div', { class: 'label', text: 'Hold / 2x' }),
                picks ('variants', fam.variants.map ((v) => pick (v[1], now.fn.words === v[0], () => setWords (v[0], track)))),
            ] : null),
        fam && fam.track ? section ('Track',
            picks ('tracks7', [0, 1, 2, 3, 4, 5].map ((n) => pick ('T' + (n + 1), now.track === n, () => setWords (now.fn.words, n), { sub: inputsShort (d.tracks[n].inputs), colour: trackColour (n) }))
                .concat ([pick ('Cur', now.track === -1, () => setWords (now.fn.words, -1), { sub: 'Last used' })])),
            now.fn.index === 26 && now.track === -1 ? h ('p', { class: 'hint', text: 'Cur Play/Stop is saved as Play/Stop with Hold: Undo (the nearest the RC-600 has).' }) : null) : null,
    ] : null;

    root.append (
        GR.pageHead (() => go ({ kind: 'switches' }), 'Switches', switchName (bank, sw), sw < 9 ? 'Bank ' + (bank + 1) : 'Both banks', [GR.feetChip()].concat (steps || [])),
        main,
        section (sw < 9 && code ? 'Also on this press' : 'Does (combo)',
            extras.length ? h ('div', { class: 'blinks' }, extras.map (({ l, i }) =>
                GR.linkKnown (l.tgt)
                    ? hue (h ('button', { class: 'blink', onclick: () => targetSheet (switchName (bank, sw) + ': also', i) }, h ('b', { text: GR.linkTarget (l.tgt) }), h ('span', { class: 'bnav-go', text: '›' })), trackColour (GR.linkTrack (l.tgt)))
                    : h ('div', { class: 'blink dim' }, h ('span', { text: GR.linkTarget (l.tgt) }),
                        h ('button', { class: 'btn tiny danger-ghost', onclick: () => change ((x) => { x.links.splice (i, 1); }) }, 'Remove'))))
                : h ('p', { class: 'hint', text: 'Nothing else.' }),
            d.links.length < s.maxLinks
                ? h ('button', { class: 'btn', onclick: () => { change ((x) => { x.links.push ({ src, tgt: 1 }); }); targetSheet (switchName (bank, sw) + ': also', GR.ui.draft.links.length - 1); } }, '+ Add')
                : h ('p', { class: 'hint', text: 'Full (' + s.maxLinks + ' links in all).' })),
        use ? h ('div', { class: 'note', text: 'FX: ' + use + ' (set in the song\'s sounds). The FX job wins over the switch\'s own looper action; its combo still fires.' }) : null,
        ! use && GR.ownJob (sw) ? h ('div', { class: 'note', text: GR.ownJob (sw) + ': this switch\'s own job, unless the song\'s FX take it. A combo here fires as well.' }) : null);
}

// ---------------------------------------------------------------- links between tracks

function linkSheet (i)
{
    GR.openSheet ({ title: 'Link', build: (close) =>
    {
        const l = GR.ui.draft.links[i];
        if (! l) { close(); return []; }
        const plays = l.src >= 6;
        const t = plays ? l.src - 6 : l.src;
        const setSrc = (track, play) => change ((x) => { x.links[i].src = track + (play ? 6 : 0); });

        return [
            h ('div', { class: 'label', text: 'When' }),
            picks ('tracks7', [0, 1, 2, 3, 4, 5].map ((n) => pick ('T' + (n + 1), t === n, () => setSrc (n, plays), { sub: inputsShort (GR.ui.draft.tracks[n].inputs), colour: trackColour (n) }))),
            picks ('', [pick ('Recs', ! plays, () => setSrc (t, false)), pick ('Plays', plays, () => setSrc (t, true))]),
            h ('div', { class: 'label', text: 'Then' }),
            targetPicks (l.tgt, (tgt) => change ((x) => { x.links[i].tgt = tgt; })),
            h ('div', { class: 'row end' },
                h ('button', { class: 'btn danger-ghost', onclick: () => { close(); change ((x) => { x.links.splice (i, 1); }); } }, 'Remove'),
                h ('button', { class: 'btn primary', onclick: close }, 'Done')),
        ];
    } });
}

function linksPage (root, d)
{
    const s = GR.state;
    const mine = d.links.map ((l, i) => ({ l, i })).filter ((x) => x.l.src <= 11);
    paint (root, pageColours.links);

    root.append (
        GR.pageHead (() => go (null), 'Build', 'Links', d.links.length + ' of ' + s.maxLinks + ' used'),
        section ('Track links',
            mine.length ? h ('div', { class: 'blinks' }, mine.map (({ l, i }) =>
                hue (h ('button', { class: 'blink', onclick: () => linkSheet (i) },
                    h ('b', { text: linkSource (l.src) + ' → ' + GR.linkTarget (l.tgt) }), h ('span', { class: 'bnav-go', text: '›' })), trackColour (l.src % 6))))
                : h ('p', { class: 'hint', text: 'None.' }),
            d.links.length < s.maxLinks
                ? h ('button', { class: 'btn', onclick: () => { change ((x) => { x.links.push ({ src: 6, tgt: 22 }); }); linkSheet (GR.ui.draft.links.length - 1); } }, '+ Add')
                : h ('p', { class: 'hint', text: 'Full (' + s.maxLinks + ' in all).' })),
        combosSection (d));
}

/** Combos (Tom, 1 Dec 2026): one press that does several things, usually on a spare switch (a CTL, the bank
 *  switch, an unused track switch), so a track can start recording the moment another starts to play
 *  only where the song needs it, with the other foot busy. These are a switch's extra actions; the
 *  looper has always fired them on every press of that switch, whatever its own action is. */
function combosSection (d)
{
    const s = GR.state;
    const rows = [];
    [0, 1].forEach ((bank) => GR.padOrder().forEach ((sw) =>
    {
        if (bank === 1 && sw >= 9) return;      // CTL3, CTL4 and the board's own are the same in both banks
        const src = switchSource (bank, sw);
        const extras = d.links.filter ((l) => l.src === src);
        if (! extras.length) return;
        const own = sw < 9 ? GR.describe (d.banks[bank][sw]) : null;
        const ownWords = own && own.short ? (own.track === null ? '' : own.track < 0 ? 'Cur ' : 'T' + (own.track + 1) + ' ') + own.short : '';
        const what = [ownWords].concat (extras.map ((l) => GR.linkKnown (l.tgt) ? GR.linkTarget (l.tgt) : 'RC-600 action ' + l.tgt + ' (kept)')).filter (Boolean).join (' + ');
        rows.push (hue (h ('button', { class: 'blink', onclick: () => go ({ kind: 'switch', bank, sw }) },
            h ('b', { text: switchName (bank, sw) + (sw < 9 ? ' (B' + (bank + 1) + ')' : '') + ': ' + what }), h ('span', { class: 'bnav-go', text: '›' })), pageColours.switches));
    }));

    return section ('Combos: one press, several actions',
        rows.length ? h ('div', { class: 'blinks' }, rows) : h ('p', { class: 'hint', text: 'None.' }),
        d.links.length < s.maxLinks
            ? h ('button', { class: 'btn', onclick: () => comboSheet (d) }, '+ New combo')
            : h ('p', { class: 'hint', text: 'Full (' + s.maxLinks + ' in all).' }));
}

/** Pick the switch for a new combo: spare ones first, then any other. */
function comboSheet (d)
{
    GR.openSheet ({ title: 'Which switch?', build: (close) =>
    {
        const bank = GR.ui.buildBank || 0;
        const tile = (sw) =>
        {
            const code = sw < 9 ? d.banks[bank][sw] : 0;
            const w = GR.describe (code);
            const fx = (GR.state.switches[sw] || {}).effects;
            const own = GR.ownJob (sw);
            const spare = ! fx && ! own && (! code || (w.fn && w.fn.words === 'bank'));
            const now = fx ? 'FX' + (code ? '' : ' + combo') : own ? own : ! code ? 'Spare' : (w.track === null ? '' : w.track < 0 ? 'Cur ' : 'T' + (w.track + 1) + ' ') + w.short;
            return pick (switchName (bank, sw), false, () =>
            {
                close();
                change ((x) => { x.links.push ({ src: switchSource (bank, sw), tgt: 1 }); });
                go ({ kind: 'switch', bank, sw });
                targetSheet (switchName (bank, sw) + ': also', GR.ui.draft.links.length - 1);
            }, { sub: now, cls: spare ? '' : 'dim', colour: spare ? pageColours.switches : '' });
        };
        return [
            GR.chips ([{ id: 0, label: 'Bank 1' }, { id: 1, label: 'Bank 2' }], bank, (b) => { GR.ui.buildBank = b; GR.render(); }),
            h ('p', { class: 'hint', text: 'A spare switch (None or Bank, no FX) is the usual choice. Any switch works: its own action and any FX stay, and the combo comes on top.' }),
            picks ('', (GR.boardView() ? [13, 14, 15, 16, 9, 10, 11, 12, 0, 1, 2, 3, 4, 5, 6, 7, 8] : [9, 10, 0, 1, 2, 3, 4, 5, 6, 7, 8]).map (tile)),
        ];
    } });
}

// ---------------------------------------------------------------- the song's options

function songPage (root, d)
{
    const beats = [2, 3, 4, 5, 6, 7, 8, 9, 12];
    if (! beats.includes (d.beats)) beats.push (d.beats);
    const tempo = (v) => change ((x) => { x.tempo = GR.clamp (Math.round (v * 2) / 2, 30, 300); });
    paint (root, pageColours.song);

    root.append (
        GR.pageHead (() => go (null), 'Build', 'Song', 'Whole layout'),
        section ('Beats / bar', picks ('lengths', beats.map ((b) => pick (String (b), d.beats === b, () => change ((x) => { x.beats = b; }))))),
        h ('div', { class: 'bpair' },
            section ('After Rec', picks ('', [pick ('Play', d.recThenPlay, () => change ((x) => { x.recThenPlay = true; })), pick ('Dub', ! d.recThenPlay, () => change ((x) => { x.recThenPlay = false; }))])),
            section ('Rec start', picks ('', [pick ('Bar', d.quantise, () => change ((x) => { x.quantise = true; })), pick ('Now', ! d.quantise, () => change ((x) => { x.quantise = false; }))]))),
        section ('Tempo',
            picks ('', [pick ('Free', ! GR.ui.draftTempo, () => { GR.ui.draftTempo = false; touch(); GR.render(); }, { sub: '80 to 160 BPM' }),
                        pick ('Guide', !! GR.ui.draftTempo, () => { GR.ui.draftTempo = true; if (! (d.tempo >= 30)) d.tempo = 120; touch(); GR.render(); }, { sub: 'About this fast' })]),
            GR.ui.draftTempo ? h ('div', { class: 'blevel' },
                h ('button', { class: 'btn step', 'aria-label': 'Slower', onclick: () => tempo (d.tempo - 1) }, '−'),
                h ('input', { type: 'number', min: 30, max: 300, step: 0.5, value: String (d.tempo), 'aria-label': 'BPM', onchange: (ev) => tempo (Number (ev.target.value) || 120) }),
                h ('span', { class: 'hint', text: 'BPM' }),
                h ('button', { class: 'btn step', 'aria-label': 'Faster', onclick: () => tempo (d.tempo + 1) }, '+'),
                h ('button', { class: 'btn', 'aria-label': 'Tap the tempo', onclick: () => { const v = tapGuide(); if (v) tempo (v); } }, 'Tap')) : null));
}

// The Tap button beside a song's guide tempo: the average of up to the last four gaps; a gap of more than two
// seconds starts again. Two taps are enough. Only fills in the BPM box (the guide for the first loop's bar count).
const tapTimes = [];
function tapGuide()
{
    const t = performance.now();
    if (tapTimes.length && t - tapTimes[tapTimes.length - 1] > 2000) tapTimes.length = 0;
    tapTimes.push (t);
    while (tapTimes.length > 5) tapTimes.shift();
    if (tapTimes.length < 2) return 0;
    return 60000 * (tapTimes.length - 1) / (t - tapTimes[0]);
}

// ---------------------------------------------------------------- saving, copying, starting blank

function saveAsSheet()
{
    let name = '', program = 0;

    GR.openSheet ({ small: true, title: 'Save as new song', build: (close) => [
        h ('label', { class: 'field' }, 'Name', h ('input', { type: 'text', value: name, oninput: (ev) => { name = ev.target.value; } })),
        h ('label', { class: 'field' }, 'PC (0 = none)', h ('input', { type: 'number', min: 0, max: 128, value: String (program), oninput: (ev) => { program = Number (ev.target.value) || 0; } })),
        h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: close }, 'Cancel'),
            h ('button', { class: 'btn primary', onclick: async () =>
            {
                if (! name.trim()) return GR.toast ('Name it first.', true);
                const r = await GR.send ({ op: 'layout.saveAs', name: name.trim(), program, layout: GR.ui.draft, withTempo: !! GR.ui.draftTempo });
                if (r.ok) { GR.ui.draftDirty = false; close(); }
            } }, 'Save')),
    ] });
}

function copySheet()
{
    GR.openSheet ({ title: 'Copy a layout', build: (close) =>
        [h ('p', { class: 'hint', text: 'Into the draft. Nothing is saved yet.' }),
         h ('div', { class: 'songs' }, GR.state.songs.map ((song, i) => h ('button', { class: 'song', onclick: async () =>
         {
             const r = await GR.send ({ op: 'layout.of', index: i }, true);
             if (! r.ok || ! r.layout) return;
             const keep = GR.ui.draft.name;
             GR.ui.draft = GR.copy (r.layout);
             GR.ui.draft.name = keep;
             GR.ui.draftTempo = r.layout.tempo >= 30;
             GR.ui.buildPage = null;
             touch();
             GR.closeSheet();
             close();
             GR.render();
             GR.toast ('The draft now has the layout of "' + song.name + '".');
         } }, h ('span', { class: 'song-pc', text: song.program > 0 ? String (song.program) : '' }), h ('span', { class: 'song-title', text: song.name }))))] });
}

/** A blank layout: no inputs, no links, tracks free, restart in place, stop now, level 100. Switches 1 to 6 are
 *  empty; 7, 8 and 9 start as on the RC-600 in both banks: Bank, Undo on the current track, All (tap only)
 *  (Tom, 1 Dec 2026). */
function startBlank()
{
    GR.ask ('Start the draft again from a blank layout? Nothing is saved until you press Save.', 'Start blank', () =>
    {
        const d = GR.ui.draft;
        d.tracks = d.tracks.map (() => ({ inputs: 0, bars: 0, stop: 0, ret: 0, level: 100 }));
        const code = (words, track) => { const fn = fnFor (words); return fn ? GR.codeFor (fn, track) : 0; };
        const fixed = [0, 0, 0, 0, 0, 0, code ('bank', -1), code ('undo redo', -1), code ('all start stop', -1)];
        d.banks = [fixed.slice(), fixed.slice()];
        d.links = [];
        GR.ui.buildPage = null;
        touch();
        GR.render();
    });
}

function moreSheet (guard)
{
    const s = GR.state, ui = GR.ui;

    GR.openSheet ({ title: 'More', build: (close) =>
    {
        const after = (fn) => () => { close(); fn(); };
        return [
            h ('div', { class: 'bmore' },
                h ('button', { class: 'btn', onclick: after (saveAsSheet) }, 'Save as new song'),
                h ('button', { class: 'btn', onclick: after (copySheet) }, 'Copy from song'),
                h ('button', { class: 'btn', onclick: after (startBlank) }, 'Start blank'),
                ui.draftDirty ? h ('button', { class: 'btn ghost', onclick: after (() => GR.ask ('Throw away the changes in the draft?', 'Throw them away', () => { ui.draft = null; ui.draftDirty = false; GR.render(); }, { danger: true })) }, 'Undo my changes') : null,
                s.layoutOwn ? h ('button', { class: 'btn danger-ghost', onclick: after (() => guard ('Take this song\'s own layout out of its file, so it goes back to the one it had before?', 'Go back',
                    async () => { const r = await GR.send ({ op: 'layout.forget' }); if (r.ok) { ui.draft = null; ui.draftDirty = false; } })) }, 'Back to built-in layout') : null),
            h ('details', { class: 'card' }, h ('summary', { text: 'Song file lines' }),
                h ('pre', { class: 'words', text: ui.draftDirty ? 'Save or try the draft first.' : (s.layoutWords || '') })),
        ];
    } });
}

// ---------------------------------------------------------------- the screen

GR.screens.build = (root) =>
{
    const s = GR.state, d = draft(), ui = GR.ui;
    const cur = s.songs[s.current] || { name: 'No song' };
    const busy = () => GR.live && GR.live.looper.tracks.some ((t) => t.a || t.s !== 0);
    const guard = (text, yes, then) => busy() ? GR.ask (text + ' The loops you have now are cleared.', yes, then, { danger: true }) : then();
    const payload = () => ({ layout: ui.draft, withTempo: !! ui.draftTempo });

    const tryIt = () => guard ('Try this layout on the looper now?', 'Try it', async () => { const r = await GR.send (Object.assign ({ op: 'layout.try' }, payload())); if (r.ok) GR.toast ('The looper has the draft. Nothing is saved yet.'); });
    const stopTrying = () => guard ('Stop trying and go back to the saved layout?', 'Go back',
        async () => { const r = await GR.send ({ op: 'layout.forget' }); if (r.ok) { ui.draft = null; ui.draftDirty = false; } });
    const save = () => GR.ask ('Save this layout into "' + cur.name + '"?' + (cur.builtIn && ! cur.ownLayout ? ' The song then uses it in place of the layout copied from the RC-600, which stays in the rig and can be put back.' : ''), 'Save it',
        async () => { const r = await GR.send (Object.assign ({ op: 'layout.save' }, payload())); if (r.ok) ui.draftDirty = false; });

    const status = ui.draftDirty ? 'Draft, not saved' + (ui.draftFrom !== cur.name ? ' (from "' + ui.draftFrom + '")' : '')
                 : s.layoutTried ? 'On trial, not saved'
                 : s.layoutOwn ? 'Own layout' : 'Built-in: ' + s.layout.name;

    // The bar along the top stays on every page, so Try and Save are always one tap away.
    root.append (
        h ('section', { class: 'card now bbar' },
            h ('div', { class: 'bbar-name' }, h ('b', { text: cur.name }), h ('small', { class: ui.draftDirty ? 'dirty' : '', text: status })),
            h ('div', { class: 'row' },
                s.layoutTried && ! ui.draftDirty ? h ('button', { class: 'btn danger-ghost', onclick: stopTrying }, 'Stop trying')
                                                 : h ('button', { class: 'btn primary', onclick: tryIt }, 'Try'),
                h ('button', { class: 'btn', onclick: save }, 'Save'),
                h ('button', { class: 'btn ghost', 'aria-label': 'More', onclick: () => moreSheet (guard) }, '⋯'))));

    // Looper off for this song: the layout can still be built and saved, but the looper stays silent until it is turned on.
    if (GR.looperOff() && ! ui.buildPage)
        root.append (GR.looperOffCard ('A layout made here is kept for when the looper is on again.'));

    const p = ui.buildPage;
    if (p && p.kind === 'track' && d.tracks[p.i])        trackPage (root, d, p.i);
    else if (p && p.kind === 'switches')                  switchesPage (root, d);
    else if (p && p.kind === 'switch' && p.sw >= 0 && p.sw < 11) switchPage (root, d, p.bank, p.sw);
    else if (p && p.kind === 'links')                     linksPage (root, d);
    else if (p && p.kind === 'song')                      songPage (root, d);
    else { ui.buildPage = null; home (root, d); }
};

})();
