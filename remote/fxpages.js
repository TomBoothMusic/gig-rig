/* The remote screen: the Effects screen's big-button pages (docs/remote.md, "The Effects screen's pages").
 *
 * Tom, 1 Dec 2026, after the looper builder: "something similar in the effects". Below the
 * pedalboard sit three ways in, each a page of a few big buttons:
 *
 *   Order     which place each effect has in the chain: tap one, then tap its new place.
 *   Drive     the chain's drives on and off, and the drive preset swapped in one tap.
 *   Amp       which amp model the chain's amp plays (Tom's Dream '65 captures), one tap each.
 *   Stomp     the stomp box's own sound (remote/stomp.js), the same on every chain.
 *   Switches  opens the Switches screen (switches.js, 12 Dec 2026), where every switch's job is set,
 *             looper and effects together; this file keeps the effect rows' words and picks for it.
 *
 * Colour by place (Tom, 1 Dec 2026): a chain's pages wear the mixer's colour for that chain as a soft
 * tint; the Switches pages wear the builder's switch colour, and each switch the colour of its chain.
 *
 * Orders: fx.move, fx.slotOn, fx.stack, fx.swap, fx.text, fx.update, song.keep, fx.switches, fx.keepSwitches,
 * fx.forgetSwitches, song.looper. Switch rows are live the moment they change; only Save puts them in the song.
 *
 * Looper off (Tom, 3 Dec 2026, band gigs): a song can have no looper; the Switches screen then offers no looper job.
 */
'use strict';

(() =>
{
const h = GR.h;
const kit = () => GR.bkit;

const chainColour = (c) => GR.colourOfName (((GR.state.effects.chains || [])[c] || {}).name) || '#8fa3b8';
const switchColour = () => kit().pageColours.switches;
const go = (view) => { GR.ui.fxView = view; GR.ui.fxMoving = null; const m = document.getElementById ('main'); if (m) m.scrollTop = 0; GR.render(); };
const isDriveType = (type) => ((GR.state.fxCatalogue || []).find ((e) => e.id === type) || {}).group === 'Drive';

/** The chain picker along the top of a chain's page, each chip in its chain's colour. */
function chainChips (c, then)
{
    const fx = GR.state.effects;
    const chips = GR.chips (fx.chains.map ((ch, i) => ({ id: i, label: ch.name, cls: ch.on ? '' : 'dim' })), c, (i) => { GR.ui.fxChain = i; GR.ui.fxMoving = null; then(); }, 'scroll');
    [...chips.children].forEach ((chip, i) => { const col = chainColour (i); if (col) { chip.classList.add ('hue'); chip.style.setProperty ('--chain', col); } });
    return chips;
}

// ---------------------------------------------------------------- the ways in, under the pedalboard

GR.fxNavs = (c) =>
{
    const { hue } = kit();
    const s = GR.state, chain = s.effects.chains[c];
    const drives = chain.slots.filter ((x) => isDriveType (x.type));
    const rows = ((s.fxSwitches || {}).rows || []).filter ((r) => r.sw >= 0);
    const nav = (label, sub, view, colour) => hue (h ('button', { class: 'bnav', onclick: () => go (view) }, h ('b', { text: label }), h ('small', { text: sub }), h ('span', { class: 'bnav-go', text: '›' })), colour);

    const amps = chain.slots.filter ((x) => x.type === 'amp');

    return h ('div', { class: 'bnavs' },
        nav ('Order', chain.slots.length + ' FX', { kind: 'order' }, chainColour (c)),
        nav ('Drive', drives.length ? drives.map ((x) => GR.shortName (GR.typeOf (x.type).name) + (x.on ? '' : ' off')).join (' · ') : 'None', { kind: 'drive' }, chainColour (c)),
        amps.length ? nav ('Amp', amps.map ((x) => ampLabel (modelOf (x)).label + (x.on ? '' : ' off')).join (' · '), { kind: 'amp' }, chainColour (c)) : null,
        (s.stomp || {}).there ? nav ('Stomp', (s.stomp.rec ? 'Rec' : (s.stomp.voices || [])[s.stomp.voice] || '') + (s.stomp.preset ? ' · ' + s.stomp.preset : ''), { kind: 'stomp' }, '#c08cff') : null,
        hue (h ('button', { class: 'bnav', onclick: () => GR.openSwitches() }, h ('b', { text: 'Switches' }),
            h ('small', { text: (rows.length ? rows.length + ' FX jobs' : 'No FX jobs') + (GR.looperOff() ? ' · no looper' : '') }), h ('span', { class: 'bnav-go', text: '›' })), switchColour()));
};

// ---------------------------------------------------------------- Order: tap an effect, then tap its new place

function orderPage (root, c)
{
    const { paint } = kit();
    const chain = GR.state.effects.chains[c];
    const moving = GR.ui.fxMoving;
    const back = () => go (null);

    const tapRow = async (i) =>
    {
        if (moving === null || moving === undefined) { GR.ui.fxMoving = i; GR.render(); return; }
        GR.ui.fxMoving = null;
        if (moving !== i) await GR.send ({ op: 'fx.move', chain: c, slot: moving, to: i }, true);
        GR.render();
    };

    const row = (slot, i) =>
    {
        const picked = moving === i, target = moving !== null && moving !== undefined && ! picked;
        const type = GR.typeOf (slot.type);
        return h ('div', { class: 'forder-row' + (picked ? ' moving' : '') + (target ? ' target' : '') + (slot.on ? '' : ' off') },
            h ('button', { class: 'forder-main', onclick: () => tapRow (i), 'aria-label': picked ? 'Put ' + type.name + ' back' : target ? 'Move here' : 'Move ' + type.name },
                h ('span', { class: 'forder-n', text: String (i + 1) }),
                h ('span', { class: 'forder-name' }, h ('b', { text: GR.shortName (type.name) }), h ('small', { text: picked ? 'Moving' : target ? (i < moving ? '▲ Here' : '▼ Here') : type.name })),
                h ('span', { class: 'bnav-go', text: picked ? '✕' : target ? '⇥' : '⇅' })),
            h ('button', { class: 'forder-led' + (slot.on ? ' on' : ''), 'aria-label': type.name + (slot.on ? ' on' : ' off'),
                onclick: () => { slot.on = ! slot.on; GR.send ({ op: 'fx.slotOn', chain: c, slot: i, on: slot.on }, true); GR.render(); } }, h ('i'), h ('small', { text: slot.on ? 'On' : 'Off' })),
            h ('button', { class: 'btn tiny ghost forder-open', 'aria-label': 'Open ' + type.name, onclick: () => { GR.ui.fxView = null; GR.ui.fxPage = { c, i }; GR.toTop(); GR.render(); } }, 'Edit'));
    };

    // On the board and a landscape tablet (Trial E6, UI sweep 1 Jan 2027): the chain chips up in the head line and the effects in
    // two columns, still read top to bottom (first half left, second half right). Elsewhere as before.
    const rail = document.documentElement.classList.contains ('rail');
    const head = GR.pageHead (back, 'Pedalboard', 'Order', chain.name + ' · ' + chain.slots.length + ' FX');
    if (rail) { head.classList.add ('forder-head'); head.append (chainChips (c, () => GR.render())); }
    const rows = h ('div', { class: 'forder-rows' }, chain.slots.length ? chain.slots.map (row) : h ('p', { class: 'hint', text: 'Empty chain.' }));
    rows.style.setProperty ('--rows', String (Math.max (1, Math.ceil (chain.slots.length / 2))));

    paint (root, chainColour (c));
    root.append (
        head,
        rail ? null : chainChips (c, () => GR.render()),
        moving !== null && moving !== undefined && chain.slots[moving]
            ? h ('div', { class: 'note forder-note', text: 'Moving ' + GR.shortName (GR.typeOf (chain.slots[moving].type).name) + ': tap its new place.' }) : null,
        h ('div', { class: 'forder' },
            h ('div', { class: 'forder-jack', text: 'IN · ' + GR.inName (chain.socket) }),
            rows,
            h ('div', { class: 'forder-jack', text: 'OUT · mixer' })));
}

// ---------------------------------------------------------------- Amp: which amp model the chain's amp plays

const modelOf = (slot) => ((slot.t || {}).model || '').replace (/\.nam$/i, '');

/** "Dream 65 - Clean" shows as "Clean" with "Dream 65" under it; a name with no " - " shows whole. */
function ampLabel (name)
{
    const at = name.lastIndexOf (' - ');
    return at > 0 ? { label: name.slice (at + 3), sub: name.slice (0, at) } : { label: name || 'None', sub: '' };
}

/** The big buttons for one amp's model: one tap plays it (live at once; Keep for song saves it). Also used on the amp's own pedal page. */
GR.ampPicks = (c, i) =>
{
    const { pick, picks } = kit();
    const slot = GR.state.effects.chains[c].slots[i];
    const now = modelOf (slot);
    const list = (GR.state.fxAmps || []).slice();
    if (now && ! list.some ((n) => n.toLowerCase() === now.toLowerCase())) list.push (now);     // a model the song names but the folder lacks still shows
    if (! list.length) return h ('p', { class: 'hint', text: 'No amp models in the models folder.' });
    // Clean, then Break Up, then Driven: by how much they break up, as on the amp; anything else after them by name.
    const rank = (n) => { const i = [/clean/i, /break/i, /driv/i].findIndex ((re) => re.test (n)); return i < 0 ? 9 : i; };
    list.sort ((a, b) => rank (a) - rank (b) || a.localeCompare (b));

    return picks ('fdrives', list.map ((name) =>
    {
        const l = ampLabel (name), here = name.toLowerCase() === now.toLowerCase();
        return pick (l.label, here, async () =>
        {
            if (here) return;
            const r = await GR.send ({ op: 'fx.text', chain: c, slot: i, key: 'model', value: name }, true);
            if (r.ok) { slot.t = Object.assign ({}, slot.t, { model: name }); GR.render(); }
        }, { sub: l.sub, colour: chainColour (c) });
    }));
};

function ampPage (root, c)
{
    const { pick, picks, section, paint } = kit();
    const s = GR.state, chain = s.effects.chains[c];
    const colour = chainColour (c);
    const amps = chain.slots.map ((slot, i) => ({ slot, i })).filter ((x) => x.slot.type === 'amp');

    // A chain with more than one amp (Trial E5, UI sweep 1 Jan 2027): a chip per amp, and one amp's cards at a time, with its
    // On / Off and Knobs side by side (for one amp too).
    const shown = amps.length > 1 ? GR.clamp (GR.ui.fxAmp || 0, 0, amps.length - 1) : -1;
    const ampChips = amps.length > 1 ? GR.chips (amps.map (({ slot }, n) => ({ id: n, label: (n + 1) + ' ' + ampLabel (modelOf (slot)).label, cls: slot.on ? '' : 'dim' })), shown,
        (n) => { GR.ui.fxAmp = n; GR.render(); }, 'amp-chips') : null;
    if (ampChips) [...ampChips.children].forEach ((chip) => { chip.classList.add ('hue'); chip.style.setProperty ('--chain', colour); });

    paint (root, colour);
    root.append (
        GR.pageHead (() => go (null), 'Pedalboard', 'Amp', chain.name),
        ampChips ? h ('div', { class: 'amp-chiprow' }, chainChips (c, () => GR.render()), ampChips) : chainChips (c, () => GR.render()),
        amps.length ? amps.filter ((x, n) => shown < 0 || n === shown).map (({ slot, i }) => { const n = amps.findIndex ((x) => x.i === i); return [
            section (amps.length > 1 ? 'Model ' + (n + 1) : 'Model', GR.ampPicks (c, i)),
            h ('div', { class: 'amp-pair' },
            section ('On / Off', picks ('', [pick (GR.shortName (GR.typeOf (slot.type).name), slot.on, () =>
            {
                slot.on = ! slot.on;
                GR.send ({ op: 'fx.slotOn', chain: c, slot: i, on: slot.on }, true);
                GR.render();
            }, { sub: slot.on ? 'On' : 'Off', colour })])),
            section ('Knobs', h ('div', { class: 'blinks' },
                kit().hue (h ('button', { class: 'blink', onclick: () => { GR.ui.fxView = null; GR.ui.fxPage = { c, i }; GR.toTop(); GR.render(); } },
                    h ('b', { text: 'Input / Output' }), h ('span', { class: 'bnav-go', text: '›' })), colour)))),
        ]; }) : h ('p', { class: 'hint', text: 'No amp in ' + chain.name + '.' }),
        h ('div', { class: 'row wrap' },
            h ('button', { class: 'btn', onclick: () => GR.ask ('Keep the sounds as they are now for "' + ((s.songs[s.current] || {}).name || 'this song') + '"? This includes the amp model.', 'Keep',
                () => GR.send ({ op: 'song.keep' })) }, 'Keep for song'),
            chain.recipe.length ? h ('button', { class: 'btn', onclick: () => GR.ask ('Save the amp model and knobs on ' + chain.name + ' back into ' + chain.recipe.join (' + ')
                + '? Every song that uses ' + (chain.recipe.length === 1 ? 'that preset' : 'those presets') + ' gets the change.', 'Update', () => GR.send ({ op: 'fx.update', chain: c })) }, 'Update preset') : null));
}

// ---------------------------------------------------------------- Drive: on and off, and swapping the drive preset

function drivePage (root, c)
{
    const { pick, picks, section, paint } = kit();
    const s = GR.state, fx = s.effects, chain = fx.chains[c];
    const drives = (s.fxDrives || []);
    const parts = chain.recipe.map ((name, i) => ({ name, i })).filter ((p) => p.i > 0 && drives.includes (p.name));
    const colour = chainColour (c);
    // The drives, and each drive's own EQ (a graphic EQ straight after a drive, or after such an EQ: it came with the drive preset, 31 Dec 2026).
    const own = [];
    chain.slots.forEach ((slot, i) => own.push (isDriveType (slot.type) || (slot.type === 'eq' && i > 0 && own[i - 1])));
    const slots = chain.slots.map ((slot, i) => ({ slot, i })).filter ((x) => own[x.i]);
    const base = 'Electric Base 1';     // Tom's electric chain with no drive, built into the app (30 Nov 2026)
    const canSplit = fx.presets.includes (base) && /electric/i.test (chain.name) && drives.length > 0;

    const swap = (part, name) =>
    {
        const doIt = async () => { const r = await GR.send ({ op: 'fx.swap', chain: c, part: part.i, name }); if (r.ok) GR.render(); };
        if (chain.matches === false)
            GR.ask (chain.name + ' was changed by hand since it loaded. Swapping builds it afresh from its presets, so knobs turned since then go back to the presets.', 'Swap anyway', doIt);
        else
            doIt();
    };
    const stack = (name) => GR.send ({ op: 'fx.stack', chain: c, name }).then (() => GR.render());

    paint (root, colour);
    root.append (
        GR.pageHead (() => go (null), 'Pedalboard', 'Drive', chain.name),
        chainChips (c, () => GR.render()),
        section ('On / Off',
            slots.length ? picks ('', slots.map (({ slot, i }) => pick (GR.shortName (GR.typeOf (slot.type).name), slot.on, () =>
            {
                slot.on = ! slot.on;
                GR.send ({ op: 'fx.slotOn', chain: c, slot: i, on: slot.on }, true);
                GR.render();
            }, { sub: slot.on ? 'On' : 'Off', colour }))) : h ('p', { class: 'hint', text: 'No drive in ' + chain.name + '.' })),
        slots.length ? section ('Knobs', h ('div', { class: 'blinks' }, slots.map (({ slot, i }) =>
            kit().hue (h ('button', { class: 'blink', onclick: () => { GR.ui.fxView = null; GR.ui.fxPage = { c, i }; GR.toTop(); GR.render(); } },
                h ('b', { text: GR.typeOf (slot.type).name }), h ('span', { class: 'bnav-go', text: '›' })), colour)))) : null,
        parts.length
            ? parts.map ((part) => section (parts.length > 1 ? 'Preset ' + part.i : 'Preset',
                  picks ('fdrives', drives.map ((name) => pick (name.replace (/ Baseline 1$/i, ''), name === part.name, () => { if (name !== part.name) swap (part, name); }, { sub: /Baseline/i.test (name) ? 'Baseline' : '', colour })))))
            : slots.length && canSplit
            // The drives are inside one preset (an older electric preset): one tap rebuilds the chain as Electric Base 1 + a drive preset, after which swaps are one tap.
            ? section ('Preset', h ('p', { class: 'hint', text: 'Drives are inside "' + (chain.recipe[0] || 'the chain') + '". Pick one to rebuild as ' + base + ' + drive.' }),
                  picks ('fdrives', drives.map ((name) => pick (name.replace (/ Baseline 1$/i, ''), false, () =>
                      GR.ask ('Rebuild ' + chain.name + ' as "' + base + '" + "' + name + '"? Knobs turned since it loaded go back to the presets.', 'Rebuild', async () =>
                      {
                          const r = await GR.send ({ op: 'fx.preset', chain: c, name: base }, true);
                          if (r.ok) await GR.send ({ op: 'fx.stack', chain: c, name });
                          GR.render();
                      }), { colour }))))
            : slots.length
            ? section ('Preset', h ('p', { class: 'hint', text: 'Drives are inside "' + (chain.recipe[0] || 'the chain') + '".' }))
            : section ('Add drive',
                  drives.length ? picks ('fdrives', drives.map ((name) => pick (name.replace (/ Baseline 1$/i, ''), false, () =>
                      GR.ask ('Add "' + name + '" to ' + chain.name + '? It goes in front of the amp.', 'Add it', () => stack (name)), { colour })))
                                : h ('p', { class: 'hint', text: 'No drive presets.' })),
        h ('div', { class: 'row wrap' },
            chain.recipe.length ? h ('button', { class: 'btn', onclick: () => GR.ask ('Save the knobs turned on ' + chain.name + ' back into ' + chain.recipe.join (' + ')
                + '? Every song that uses ' + (chain.recipe.length === 1 ? 'that preset' : 'those presets') + ' gets the change.', 'Update', () => GR.send ({ op: 'fx.update', chain: c })) }, 'Update preset') : null,
            h ('button', { class: 'btn', onclick: () => GR.ask ('Keep the sounds as they are now for "' + ((s.songs[s.current] || {}).name || 'this song') + '"? This includes which drive preset each chain uses.', 'Keep',
                () => GR.send ({ op: 'song.keep' })) }, 'Keep for song')),
        h ('p', { class: 'hint', text: 'From: ' + (chain.recipe.length ? chain.recipe.join (' + ') : 'no preset') }));
}

// ---------------------------------------------------------------- Switches: what each foot switch does for the effects

// What a switch row can do (EffectsRack::PedalAssign). 'slot' stands for 10 + the effect's place.
const actions = [
    { id: 'looper', label: 'Looper' },
    { id: 'slot',   label: 'FX on/off', chain: true },
    { id: 1,        label: 'Chain',     chain: true, sub: 'On/off' },
    { id: 0,        label: 'A/B',       chain: true },
    { id: 6,        label: 'Wah',       chain: true, sub: 'Held' },
    { id: 3,        label: 'Whammy',    chain: true, sub: 'Held' },
    { id: 5,        label: 'Throw',     chain: true, sub: 'Held' },
    { id: 8,        label: 'Harmony',   chain: true, sub: 'Held' },
    { id: 7,        label: 'Next amp',  chain: true },
    { id: 93,       label: 'Prev amp',  chain: true },
    { id: 96,       label: 'Vibrato',   chain: true, sub: 'On/off' },
    { id: 91,       label: 'Next drive', chain: true },
    { id: 92,       label: 'Prev drive', chain: true },
    { id: 9,        label: 'Toe sw',    chain: true },
    { id: 2,        label: 'Tap' },
    { id: 4,        label: 'Take' },
    { id: 90,       label: 'Pedal toe', sub: 'Held' },
];
const actionOf = (a) => a >= 10 && a < 90 ? actions[1] : actions.find ((x) => x.id === a) || actions[0];

/** "Electric Wah", "Tap", "Klon on/off" for a row. */
function rowWords (r)
{
    const chain = GR.state.effects.chains[r.chain] || { name: 'Chain ' + (r.chain + 1), slots: [] };
    const act = actionOf (r.action);
    if (r.action >= 10 && r.action < 90)
    {
        const slot = chain.slots[r.action - 10];
        return { who: chain.name, what: slot ? GR.shortName (GR.typeOf (slot.type).name) : 'FX ' + (r.action - 9) };
    }
    return { who: act.chain ? chain.name : 'Any', what: act.label };
}

/** How many switch rows a song can hold (EffectsRack::numPedalAssigns: 6 until 2 Dec 2026, 12 until 3 Dec, now 24). */
const maxRows = () => GR.state.maxSwitchRows || 6;

// bank 2 = looper Bank 2's own row (EffectsRack::bankOwn, 27 Dec 2026); action 95 = free in Bank 2 (EffectsRack::actionFree).
const allRows = () => ((GR.state.fxSwitches || {}).rows || []).filter ((r) => r.sw >= 0).map ((r) => ({ sw: r.sw, chain: r.chain, action: r.action, bank: r.bank === 2 ? 2 : 0 }));

/** Sends the whole list of rows; the rig takes them at once. */
function sendRows (rows)
{
    const sw = GR.state.fxSwitches || (GR.state.fxSwitches = { rows: [], from: '' });
    const padded = rows.slice (0, maxRows());
    while (padded.length < maxRows()) padded.push ({ sw: -1, chain: 0, action: 0 });
    sw.rows = padded;
    GR.ui.fxSwDirty = GR.state.current;
    GR.send ({ op: 'fx.switches', rows: rows.slice (0, maxRows()) }, true);
    GR.render();
}

/** The picks for one row: what it does, which chain, which effect. 'set' gets the changed row. */
function rowPicks (r, set, allowLooper)
{
    const { pick, picks, section } = kit();
    const fx = GR.state.effects;
    const act = r ? actionOf (r.action) : actions[0];
    const choose = (a) =>
    {
        if (a.id === 'looper') return set (null);
        const chain = r ? r.chain : 0;
        const action = a.id === 'slot' ? 10 + Math.max (0, (fx.chains[chain].slots.findIndex ((x) => isDriveType (x.type)))) : a.id;
        set ({ chain, action });
    };

    const chainPick = r && act.chain ? section ('Chain', picks ('', fx.chains.map ((ch, i) => pick (ch.name, r.chain === i,
        () => set ({ chain: i, action: r.action >= 10 && r.action < 90 ? 10 : r.action }), { colour: chainColour (i) })))) : null;

    const slotPick = r && r.action >= 10 && r.action < 90 ? section ('FX', picks ('', (fx.chains[r.chain] || { slots: [] }).slots.map ((slot, k) =>
        pick (GR.shortName (GR.typeOf (slot.type).name), r.action === 10 + k, () => set ({ chain: r.chain, action: 10 + k }), { sub: String (k + 1), colour: chainColour (r.chain) })))) : null;

    return [
        section ('Does', picks ('', actions.filter ((a) => allowLooper || a.id !== 'looper').map ((a) =>
            pick (a.id === 'looper' && GR.looperOff() ? 'None' : a.label, r ? act === a : a.id === 'looper', () => choose (a), { sub: a.sub || '', colour: a.id === 'looper' ? '' : r && a.chain ? chainColour (r.chain) : '' })))),
        chainPick, slotPick,
    ];
}

/** The colour of a row's tile: its chain's, or the switch colour for Tap, Take and Pedal toe. */
const rowColour = (r) => actionOf (r.action).chain || r.action >= 10 ? chainColour (r.chain) : switchColour();

/** A new effect job: the electric chain's first drive on and off, or the first chain's. */
function firstRow()
{
    const fx = GR.state.effects;
    const c = Math.max (0, fx.chains.findIndex ((ch) => /electric/i.test (ch.name)));
    const k = (fx.chains[c] || { slots: [] }).slots.findIndex ((x) => isDriveType (x.type));
    return { chain: c, action: 10 + Math.max (0, k) };
}

// The effects' half of the Switches screen (switches.js).
GR.fxSwKit = { actions, actionOf, rowWords, rowPicks, rowColour, firstRow, allRows, sendRows, maxRows };

// ---------------------------------------------------------------- the way the Effects screen asks for a page

/** Draws the page GR.ui.fxView asks for. False when there is none (the pedalboard is drawn). */
GR.fxView = (root, c) =>
{
    const v = GR.ui.fxView;
    if (! v) return false;
    if (v.kind === 'order')                       orderPage (root, c);
    else if (v.kind === 'drive')                  drivePage (root, c);
    else if (v.kind === 'amp')                    ampPage (root, c);
    else if (v.kind === 'stomp' && GR.stompPage)  GR.stompPage (root);
    else { GR.ui.fxView = null; return false; }
    return true;
};

})();
