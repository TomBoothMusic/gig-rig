/* The remote screen: the Effects screen's big-button pages (docs/remote.md, "The Effects screen's pages").
 *
 * Tom, 1 Dec 2026, after the looper builder: "something similar in the effects". Below the
 * pedalboard sit three ways in, each a page of a few big buttons:
 *
 *   Order     which place each effect has in the chain: tap one, then tap its new place.
 *   Drive     the chain's drives on and off, and the drive preset swapped in one tap.
 *   Amp       which amp model the chain's amp plays (Tom's Dream '65 captures), one tap each.
 *   Switches  what each foot switch does for the effects, or hands it back to the looper
 *             (and from there to a looper combo on the Build screen).
 *
 * Colour by place (Tom, 1 Dec 2026): a chain's pages wear the mixer's colour for that chain as a soft
 * tint; the Switches pages wear the builder's switch colour, and each switch the colour of its chain.
 *
 * Orders: fx.move, fx.slotOn, fx.stack, fx.swap, fx.text, fx.update, song.keep, fx.switches, fx.keepSwitches,
 * fx.forgetSwitches, song.looper. Switch rows are live the moment they change; only Save puts them in the song.
 *
 * Looper off (Tom, 3 Dec 2026, band gigs): a song can have no looper. Then the Switches page says Free where it said
 * Looper, the "Looper" pick reads None, and nothing waits under an effect switch, so nothing can be stacked on one.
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
        nav ('Switches', (rows.length ? rows.length + ' in use' : GR.looperOff() ? 'None' : 'Looper only') + (GR.looperOff() ? ' · no looper' : ''), { kind: 'switches' }, switchColour()));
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
            h ('button', { class: 'btn tiny ghost forder-open', 'aria-label': 'Open ' + type.name, onclick: () => { GR.ui.fxView = null; GR.ui.fxPage = { c, i }; GR.render(); } }, 'Edit'));
    };

    paint (root, chainColour (c));
    root.append (
        GR.pageHead (back, 'Pedalboard', 'Order', chain.name + ' · ' + chain.slots.length + ' FX'),
        chainChips (c, () => GR.render()),
        moving !== null && moving !== undefined && chain.slots[moving]
            ? h ('div', { class: 'note forder-note', text: 'Moving ' + GR.shortName (GR.typeOf (chain.slots[moving].type).name) + ': tap its new place.' }) : null,
        h ('div', { class: 'forder' },
            h ('div', { class: 'forder-jack', text: 'IN · ' + GR.inName (chain.socket) }),
            chain.slots.length ? chain.slots.map (row) : h ('p', { class: 'hint', text: 'Empty chain.' }),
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

    paint (root, colour);
    root.append (
        GR.pageHead (() => go (null), 'Pedalboard', 'Amp', chain.name),
        chainChips (c, () => GR.render()),
        amps.length ? amps.map (({ slot, i }, n) => [
            section (amps.length > 1 ? 'Model ' + (n + 1) : 'Model', GR.ampPicks (c, i)),
            section ('On / Off', picks ('', [pick (GR.shortName (GR.typeOf (slot.type).name), slot.on, () =>
            {
                slot.on = ! slot.on;
                GR.send ({ op: 'fx.slotOn', chain: c, slot: i, on: slot.on }, true);
                GR.render();
            }, { sub: slot.on ? 'On' : 'Off', colour })])),
            section ('Knobs', h ('div', { class: 'blinks' },
                kit().hue (h ('button', { class: 'blink', onclick: () => { GR.ui.fxView = null; GR.ui.fxPage = { c, i }; GR.render(); } },
                    h ('b', { text: 'Input / Output' }), h ('span', { class: 'bnav-go', text: '›' })), colour))),
        ]) : h ('p', { class: 'hint', text: 'No amp in ' + chain.name + '.' }),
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
    const slots = chain.slots.map ((slot, i) => ({ slot, i })).filter ((x) => isDriveType (x.slot.type));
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
            kit().hue (h ('button', { class: 'blink', onclick: () => { GR.ui.fxView = null; GR.ui.fxPage = { c, i }; GR.render(); } },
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

const allRows = () => ((GR.state.fxSwitches || {}).rows || []).filter ((r) => r.sw >= 0).map ((r) => ({ sw: r.sw, chain: r.chain, action: r.action }));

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

/** The looper's job on a switch in bank 1, in a few words: "T1 Rec/Play", "2 combos", or ''. */
function looperJob (sw)
{
    if (GR.looperOff()) return '';      // no looper in this song: no job waits on any switch
    const s = GR.state, lay = s.layout || { banks: [[]], links: [] };
    const src = GR.switchSource (0, sw);
    const combos = (lay.links || []).filter ((l) => l.src === src).length;
    let words = '';
    if (sw < 9)
    {
        const w = GR.describe ((lay.banks[0] || [])[sw] || 0);
        words = w.short && w.short !== 'None' ? (w.track === null ? '' : w.track < 0 ? 'Cur ' : 'T' + (w.track + 1) + ' ') + w.short : '';
    }
    return [words, combos ? combos + (combos === 1 ? ' combo' : ' combos') : ''].filter (Boolean).join (' + ');
}

function switchesPage (root)
{
    const { paint, hue } = kit();
    const s = GR.state, names = (s.switches || []).map ((x) => x.name);
    const rows = allRows();
    const from = (s.fxSwitches || {}).from || '';
    if (GR.ui.fxSwDirty !== undefined && GR.ui.fxSwDirty !== s.current) GR.ui.fxSwDirty = undefined;
    const dirty = GR.ui.fxSwDirty !== undefined;

    const tile = (sw) =>
    {
        if (sw === 17) return GR.pageTile();
        const mine = rows.filter ((r) => r.sw === sw);
        const first = mine[0];
        const words = first ? rowWords (first) : null;
        const job = looperJob (sw);
        const own = GR.ownJob (sw);
        const colour = first ? (actionOf (first.action).chain || first.action >= 10 ? chainColour (first.chain) : switchColour()) : '';
        return hue (h ('button', { class: 'pad build' + (first ? '' : ' idle'), 'data-foot': sw, onclick: () => go ({ kind: 'switch', sw }) },
            h ('span', { class: 'pad-n', text: GR.padNumber (sw) }),
            h ('span', { class: 'pad-who', text: first ? words.who : own && ! job ? '' : GR.looperOff() ? '' : 'Looper' }),
            h ('span', { class: 'pad-fn', text: first ? words.what : (job || own || (GR.looperOff() ? 'Free' : 'None')) }),
            mine.slice (1).map ((r) => h ('span', { class: 'pad-fx', text: '+ ' + rowWords (r).what }))), colour);
    };

    const save = (asDefault) => GR.ask (asDefault ? 'Make these switches the default, for every song without switches of its own?' : 'Save these switches into "' + ((s.songs[s.current] || {}).name || 'this song') + '"?',
        'Save', async () => { const r = await GR.send ({ op: 'fx.keepSwitches', asDefault: !! asDefault }); if (r.ok) { GR.ui.fxSwDirty = undefined; GR.render(); } });
    const useDefault = () => GR.ask ('Take this song\'s own switches out, so it uses the default\'s?', 'Use default',
        async () => { const r = await GR.send ({ op: 'fx.forgetSwitches' }); if (r.ok) { GR.ui.fxSwDirty = undefined; GR.render(); } });

    paint (root, switchColour());
    root.append (
        h ('section', { class: 'card now bbar' },
            h ('div', { class: 'bbar-name' }, h ('b', { text: (s.songs[s.current] || { name: 'No song' }).name }),
                h ('small', { class: dirty ? 'dirty' : '', text: dirty ? 'Changed, not saved' : from === 'song' ? 'Song\'s own' : from === 'default' ? 'Default\'s' : 'None saved' })),
            h ('div', { class: 'row' },
                // Looper on or off for this song (saved at once): off frees every switch for the effects.
                h ('button', { class: 'btn' + (GR.looperOff() ? ' on' : ''), onclick: () => GR.setLooper (GR.looperOff()) }, GR.looperOff() ? 'Looper: Off' : 'Looper: On'),
                h ('button', { class: 'btn primary', onclick: () => save (false) }, 'Save'),
                h ('button', { class: 'btn ghost', 'aria-label': 'More', onclick: () => GR.openSheet ({ title: 'Switches', build: (close) => [h ('div', { class: 'bmore' },
                    h ('button', { class: 'btn', onclick: () => { close(); save (true); } }, 'Save as default'),
                    from === 'song' ? h ('button', { class: 'btn danger-ghost', onclick: () => { close(); useDefault(); } }, 'Use default') : null)] }) }, '⋯'))),
        GR.pageHead (() => go (null), 'Pedalboard', 'Switches', rows.length + ' of ' + maxRows() + ' rows', [GR.feetChip(), GR.pedalViewChips()]),
        h ('div', { class: 'build-switches' }, GR.padGrid (tile)));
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

function switchPage (root, sw)
{
    const { section, paint, hue } = kit();
    const s = GR.state, names = (s.switches || []).map ((x) => x.name);
    const name = GR.padName (sw) || names[sw] || 'Switch';
    const rows = allRows();
    const mineAt = rows.map ((r, i) => ({ r, i })).filter ((x) => x.r.sw === sw);
    const first = mineAt[0];
    const job = looperJob (sw);

    const setRow = (at, row) =>
    {
        const next = allRows();
        if (row === null)
        {
            // Looper: every row of this switch goes, so the looper has the switch again.
            sendRows (next.filter ((r) => r.sw !== sw));
            return;
        }
        if (at === null) { if (next.length >= maxRows()) return GR.toast ('All ' + maxRows() + ' rows are in use.', true); next.push (Object.assign ({ sw }, row)); }
        else next[at] = Object.assign ({ sw }, row);
        sendRows (next);
    };

    const extraSheet = (at) => GR.openSheet ({ title: name + ': also', build: (close) =>
    {
        const r = allRows()[at];
        if (! r) { close(); return []; }
        return [
            rowPicks (r, (row) => setRow (at, row), false),
            h ('div', { class: 'row end' },
                h ('button', { class: 'btn danger-ghost', onclick: () => { close(); const next = allRows(); next.splice (at, 1); sendRows (next); } }, 'Remove'),
                h ('button', { class: 'btn primary', onclick: close }, 'Done')),
        ];
    } });

    const looperEdit = () => { GR.ui.buildPage = { kind: 'switch', bank: 0, sw }; GR.ui.fxView = { kind: 'switch', sw }; GR.go ('build'); };

    paint (root, first ? (actionOf (first.r.action).chain || first.r.action >= 10 ? chainColour (first.r.chain) : switchColour()) : switchColour());
    root.append (
        GR.pageHead (() => go ({ kind: 'switches' }), 'Switches', name, first ? 'FX' : GR.looperOff() ? 'Free' : 'Looper', [GR.feetChip()].concat (GR.stepButtons (Math.max (0, GR.padOrder().indexOf (sw)), GR.padOrder().length, (to) => go ({ kind: 'switch', sw: GR.padOrder()[to] }), 'switch'))),
        rowPicks (first ? first.r : null, (row) => setRow (first ? first.i : null, row), true),
        first ? section ('Also on this press',
            mineAt.length > 1 ? h ('div', { class: 'blinks' }, mineAt.slice (1).map (({ r, i }) =>
                hue (h ('button', { class: 'blink', onclick: () => extraSheet (i) }, h ('b', { text: rowWords (r).who + ' ' + rowWords (r).what }), h ('span', { class: 'bnav-go', text: '›' })), chainColour (r.chain))))
                : h ('p', { class: 'hint', text: 'Nothing else.' }),
            rows.length < maxRows() ? h ('button', { class: 'btn', onclick: () => { setRow (null, { chain: first.r.chain, action: 1 }); extraSheet (allRows().length - 1); } }, '+ Add')
                            : h ('p', { class: 'hint', text: 'Full (' + maxRows() + ' rows in all).' })) : null,
        GR.looperOff()
            ? section ('Looper', h ('p', { class: 'hint', text: 'Off for this song: nothing else is on this switch.'
                  + (GR.ownJob (sw) ? ' Its own job, ' + GR.ownJob (sw) + (first ? ', waits.' : ', is on.') : '') }))
            : section ('Looper',
            h ('p', { class: 'hint', text: first ? 'FX has this switch. Looper job waiting: ' + (job || 'none') + '.' : 'Bank 1: ' + (job || 'nothing') + '.'
                + (GR.ownJob (sw) ? ' Its own job, ' + GR.ownJob (sw) + (first ? ', waits too.' : ', is on.') : '') }),
            first ? null : h ('button', { class: 'btn', onclick: looperEdit }, (sw >= 9 ? 'Combo' : 'Looper job') + ' in Build ›')));
}

// ---------------------------------------------------------------- the way the Effects screen asks for a page

/** Draws the page GR.ui.fxView asks for. False when there is none (the pedalboard is drawn). */
GR.fxView = (root, c) =>
{
    const v = GR.ui.fxView;
    if (! v) return false;
    if (v.kind === 'order')                       orderPage (root, c);
    else if (v.kind === 'drive')                  drivePage (root, c);
    else if (v.kind === 'amp')                    ampPage (root, c);
    else if (v.kind === 'switches')               switchesPage (root);
    else if (v.kind === 'switch' && v.sw >= 0)    switchPage (root, v.sw);
    else { GR.ui.fxView = null; return false; }
    return true;
};

})();
