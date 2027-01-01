/* The remote screen: the Switches screen, every job of every foot switch in one place (docs/remote.md, "The Switches screen").
 *
 * Tom, 12 Dec 2026: giving switches their jobs meant going in and out of Build (looper jobs) and Effects (effect jobs).
 * This screen puts both on one board: the 18 switches as they sit (or the RC-600's 11), each tile coloured by its job,
 * and one page per switch that says its main job (Looper, FX, its own job, or Free), the picks for that job, and
 * everything else the press does (looper combos and more effects).
 *
 * Nothing new reaches the rig: the looper half is the Build screen's draft (builder.js, GR.loopKit), the effects half is
 * the Effects screen's switch rows (fxpages.js, GR.fxSwKit), and the orders are theirs (layout.try, layout.save,
 * fx.switches, fx.keepSwitches, fx.forgetSwitches, song.looper).
 *
 * Live at once (Tom, 12 Dec 2026): an effect job works the moment it is picked, as before. A looper job is tried on the
 * looper at once too, but only while no loop is recorded (trying a layout clears the loops); with loops going it waits
 * in the draft for Try. Save writes both halves into the song: the effects first, because saving a layout that was not
 * tried loads the song again.
 *
 * The rule Tom agreed on 1 Dec 2026 stays: a switch's main job is the looper or the effects, never both (an effect job
 * keeps the press from the looper). A looper combo still fires on any switch, so it sits under "Also" whatever the job.
 */
'use strict';

(() =>
{
const h = GR.h;
const L = () => GR.loopKit;
const F = () => GR.fxSwKit;
const kit = () => GR.bkit;

const pageColour = '#d4e157';
const ownColour = '#95a1af';
const bassColour = '#ff8a65';
const go = (page) => { GR.ui.swPage = page; const m = document.getElementById ('main'); if (m) m.scrollTop = 0; GR.render(); };
const bank = () => GR.looperOff() ? 0 : GR.ui.buildBank || 0;

/** True while the looper holds a loop: then a looper change waits for Try rather than clear it. */
const loopsGoing = () => !! (GR.live && GR.live.looper && GR.live.looper.tracks.some ((t) => t.a || t.s !== 0));

/** Switches with no bank number of their own (CTL3, CTL4, the board's SW 8, SW 9 and FX B to E): only combos for the looper. */
const comboOnly = (sw) => sw >= 9;

/** The looper's links that a press of this switch in this bank fires. */
const linksOf = (d, b, sw) => d.links.map ((l, i) => ({ l, i })).filter ((x) => x.l.src === GR.switchSource (b, sw));

// FX switches by bank (Tom, 27 Dec 2026; EffectsRack::rowActs): Bank 2 does what Bank 1 does unless the switch has rows
// of its own for Bank 2 (bank 2). A Bank 2 row 'free' (action 95) gives the switch back to the looper in Bank 2.
const B2 = 2, FREE = 95;
const ownB2 = (sw) => F().allRows().some ((r) => r.sw === sw && r.bank === B2);

/** The effect rows a press of this switch does in a bank (Bank 2's own, else the shared ones), with their places in the whole list. */
const rowsOf = (sw, b = bank()) => F().allRows().map ((r, i) => ({ r, i }))
    .filter ((x) => x.r.sw === sw && x.r.action !== FREE && (b === 1 && ownB2 (sw) ? x.r.bank === B2 : x.r.bank !== B2));

/** Sets what this switch does for the effects in a bank. In Bank 2 that makes the switch's own Bank 2 rows (Bank 1 stays as it is);
    in Bank 1 it changes the shared rows (Bank 2 follows them unless it has its own). */
function setRows (sw, b, list)
{
    const all = F().allRows();
    const two = b === 1;
    const keep = all.filter ((r) => r.sw !== sw || (two ? r.bank !== B2 : r.bank === B2));
    const mine = list.map ((r) => ({ sw, chain: r.chain, action: r.action, bank: two ? B2 : 0 }));
    if (two && ! mine.length && all.some ((r) => r.sw === sw && r.bank !== B2))
        mine.push ({ sw, chain: 0, action: FREE, bank: B2 });       // Bank 2 without Bank 1's FX
    if (keep.length + mine.length > F().maxRows()) return GR.toast ('All ' + F().maxRows() + ' effect rows are in use.', true);
    F().sendRows (keep.concat (mine));
}

/** Bank 2 goes back to doing what Bank 1 does on this switch. */
const sameAsBank1 = (sw) => F().sendRows (F().allRows().filter ((r) => ! (r.sw === sw && r.bank === B2)));

/** SW 7 while it is the BASS switch (BassSwitch.h): the same in every song, the song's own rows on it rest. */
const isBass = (sw) => sw === 9 && GR.bassSwitchOn();

/** The main job of a switch: 'fx', 'looper', 'own' or 'free'. */
function jobOf (d, b, sw)
{
    if (isBass (sw)) return 'own';
    if (rowsOf (sw, b).length) return 'fx';
    if (! GR.looperOff())
    {
        if (! comboOnly (sw) && d.banks[b][sw]) return 'looper';
        if (comboOnly (sw) && linksOf (d, b, sw).length && ! GR.ownJob (sw)) return 'looper';
    }
    return GR.ownJob (sw) ? 'own' : 'free';
}

/** "T3 Rec/Play" for a looper number. */
const codeWords = (code) =>
{
    const w = GR.describe (code);
    return w.short && w.short !== 'None' ? (w.track === null ? '' : w.track < 0 ? 'Cur ' : 'T' + (w.track + 1) + ' ') + w.short : '';
};

// ---------------------------------------------------------------- changing the looper's half

/** Changes the looper draft, then tries it on the looper at once when no loop would be lost. */
async function loopChange (fn)
{
    if (! await L().change (fn)) return;       // the safety check took it back
    if (! GR.looperOff() && ! loopsGoing() && L().dirty())
        GR.send (L().tryOrder(), true).then (() => GR.render());
}

// ---------------------------------------------------------------- the board

function tile (d, b, sw)
{
    if (sw === 17) return GR.pageTile();
    const { hue } = kit();
    const job = jobOf (d, b, sw);
    const rows = rowsOf (sw, b);
    const links = linksOf (d, b, sw).filter ((x) => GR.linkKnown (x.l.tgt));
    let who = '', what = '', colour = '', tag = '';
    const more = [];

    if (job === 'fx')
    {
        const w = F().rowWords (rows[0].r);
        who = w.who; what = w.what; tag = 'FX';
        colour = F().rowColour (rows[0].r);
        rows.slice (1).forEach ((x) => more.push ('+ ' + F().rowWords (x.r).what));
        links.forEach ((x) => more.push ('+ ' + GR.linkTarget (x.l.tgt)));
    }
    else if (job === 'looper')
    {
        tag = 'LOOP';
        if (comboOnly (sw))
        {
            const first = links[0];
            const words = first ? GR.linkTarget (first.l.tgt) : '';
            who = words.split (' ')[0]; what = words.slice (who.length + 1) || words;
            colour = first ? L().trackColour (GR.linkTrack (first.l.tgt)) : L().pageColours.switches;
            links.slice (1).forEach ((x) => more.push ('+ ' + GR.linkTarget (x.l.tgt)));
        }
        else
        {
            const w = GR.describe (d.banks[b][sw]);
            who = w.track === null ? '' : w.track < 0 ? 'Cur' : 'T' + (w.track + 1);
            what = w.short;
            colour = w.track !== null && w.track >= 0 ? L().trackColour (w.track) : L().pageColours.switches;
            const variant = (L().familyOf ((w.fn || {}).words || '') || { variants: [] }).variants.find ((v) => v[0] === (w.fn || {}).words);
            if (variant && variant[1] && variant[1] !== 'Tap only') more.push (variant[1]);
            links.forEach ((x) => more.push ('+ ' + GR.linkTarget (x.l.tgt)));
        }
    }
    else
    {
        what = job === 'own' ? GR.ownJob (sw) : 'Free';
        colour = job === 'own' ? (isBass (sw) ? bassColour : ownColour) : '';
        if (isBass (sw)) { tag = 'BASS'; who = (GR.live && GR.live.bass) ? 'On' : ''; }
        links.forEach ((x) => more.push ('+ ' + GR.linkTarget (x.l.tgt)));
    }

    return hue (h ('button', { class: 'pad build' + (job === 'free' && ! more.length ? ' idle' : ''), 'data-foot': sw, onclick: () => go ({ sw }) },
        h ('span', { class: 'pad-n', text: GR.padNumber (sw) }),
        tag ? h ('span', { class: 'pad-tag', text: tag }) : null,
        h ('span', { class: 'pad-who', text: who }),
        h ('span', { class: 'pad-fn', text: what }),
        more.slice (0, 2).map ((t) => h ('span', { class: 'pad-fx', text: t }))), colour);
}

function board (root, d)
{
    const { paint } = kit();
    paint (root, pageColour);
    root.append (
        h ('div', { class: 'page-head sw-head' },
            h ('div', { class: 'page-title' }, h ('b', { text: 'Switches' }), h ('small', { text: GR.looperOff() ? 'No looper in this song' : 'Step on one, or tap it' })),
            // the Bank chips beside the heading (Tom, 27 Dec 2026): the room under it goes to the switch screens
            GR.looperOff() ? null : GR.chips ([{ id: 0, label: 'Bank 1' }, { id: 1, label: 'Bank 2' }], bank(), (x) => { GR.ui.buildBank = x; GR.render(); }),
            h ('div', { class: 'row' }, GR.feetChip(), GR.pedalViewChips())),
        GR.looperOff() ? null : (GR.state.looperDangers || []).map ((t) => h ('p', { class: 'hint warn', text: t })),
        h ('div', { class: 'build-switches' }, GR.padGrid ((sw) => tile (d, bank(), sw), true)));
}

// ---------------------------------------------------------------- one switch

/** SW 7's page while it is the BASS switch: what it silences, which guitar the pedal brings back, and the switch itself. */
function bassPage (root, sw)
{
    const { section, pick, picks, paint } = kit();
    const b = GR.state.bass, chains = (GR.state.effects || {}).chains || [];
    const chainName = (c) => c >= 0 && chains[c] ? chains[c].name || 'Chain ' + (c + 1) : 'None';
    const set = (key, value) => GR.send ({ op: 'fx.bassSetup', [key]: value }).then (() => GR.render());
    const order = GR.padOrder();
    paint (root, bassColour);

    // Two columns on the board and a landscape tablet (Trial S1): the switch's job on the left, the chains on the right.
    // Upright and on a phone the page reads top to bottom as before: Job, Bass, Pedal, Now, Switch.
    const left = [
        section ('Job', picks ('jobs', [pick ('Bass', true, () => {}, { colour: bassColour, sub: 'Every song' })])),
        late (section ('Now', picks ('', [pick ((GR.live && GR.live.bass) ? 'Bass on' : 'Bass off', !! (GR.live && GR.live.bass), () => GR.send ({ op: 'fx.bass' }).then (() => GR.render()), { colour: bassColour })]))),
        late (section ('Switch', picks ('', [pick ('BASS', true, () => {}, { colour: bassColour }),
            pick ('Off', false, () => GR.ask ('Give SW 7 back to the songs? Each song\'s own CTL3 rows work again.', 'Turn off', () => set ('on', false)))]))),
    ];
    const right = [
        b.bassAt < 0 ? h ('p', { class: 'hint warn', text: 'No bass chain found. Name a chain Bass, or put the Bass9 copy in one.' }) : null,
        section ('Bass', picks ('', [pick ('Auto', b.chain === -2, () => set ('chain', -2), { sub: b.chain === -2 ? chainName (b.bassAt) : '' })]
            .concat (chains.map ((ch, c) => pick (chainName (c), b.chain === c, () => set ('chain', c)))))),
        h ('p', { class: 'hint', text: 'Mutes: ' + ((b.guitars || []).map (chainName).join (', ') || 'nothing') }),
        section ('Pedal', picks ('', [pick ('Auto', b.blend === -2, () => set ('blend', -2), { sub: b.blend === -2 ? chainName (b.blendAt) : '' }),
            pick ('None', b.blend === -1, () => set ('blend', -1))]
            .concat (chains.map ((ch, c) => c === b.bassAt ? null : pick (chainName (c), b.blend === c, () => set ('blend', c)))))),
        h ('p', { class: 'hint', text: 'Heel: bass alone. Toe: ' + chainName (b.blendAt) + ' full.' }),
    ];
    root.append (
        GR.pageHead (() => go (null), 'Switches', GR.padName (sw) || 'SW 7', 'Every song',
            [GR.feetChip()].concat (GR.stepButtons (Math.max (0, order.indexOf (sw)), order.length, (to) => go ({ sw: order[to] }), 'switch'))),
        columns (left, right));
}

/** A switch's page in two columns on the board and a landscape tablet (Trial S1; html.rail in app.css): what the switch is for on
    the left, what it does on the right. Elsewhere the two columns are not boxes at all (display: contents), so the cards keep their
    one column, in the order of before: a card marked late() comes after the right column's cards. No right column, one column. */
function columns (left, right)
{
    const l = left.flat (3).filter (Boolean), r = right.flat (3).filter (Boolean);
    return h ('div', { class: 'sw-cols' + (r.length ? '' : ' single') },
        h ('div', { class: 'sw-col sw-left' }, l), h ('div', { class: 'sw-col sw-right' }, r));
}
const late = (e) => { if (e) e.classList.add ('sw-late'); return e; };
const last = (e) => { if (e) e.classList.add ('sw-last'); return e; };

function switchPage (root, d, sw)
{
    if (isBass (sw)) return bassPage (root, sw);

    const { section, pick, picks, paint, hue } = kit();
    const b = bank();
    const job = jobOf (d, b, sw);
    const rows = rowsOf (sw, b);
    const links = linksOf (d, b, sw);
    const own = GR.ownJob (sw);
    const name = GR.padName (sw) || 'Switch';
    const waiting = ! comboOnly (sw) ? codeWords (d.banks[b][sw]) : '';

    // The four main jobs. Picking one takes the others' main job off this switch; combos stay.
    const toLooper = () =>
    {
        if (GR.looperOff()) return GR.toast ('The looper is off for this song. Turn it on first.', true);
        if (rows.length) setRows (sw, b, []);
        if (comboOnly (sw)) { if (! links.length) loopChange ((x) => { x.links.push ({ src: GR.switchSource (b, sw), tgt: 0 }); }); else GR.render(); return; }
        if (! d.banks[b][sw])
        {
            const fn = L().fnFor ('record play');
            loopChange ((x) => { x.banks[b][sw] = GR.codeFor (fn, sw < 6 ? sw : -1); });
        }
        else GR.render();
    };
    const toFx = () =>
    {
        if (rows.length) return;
        setRows (sw, b, [b === 1 && rowsOf (sw, 0).length ? rowsOf (sw, 0)[0].r : F().firstRow()]);
    };
    const toFree = () =>
    {
        if (rows.length) setRows (sw, b, []);
        if (! comboOnly (sw) && d.banks[b][sw]) loopChange ((x) => { x.banks[b][sw] = 0; });
        else if (comboOnly (sw) && links.length && job === 'looper') loopChange ((x) => { x.links = x.links.filter ((l) => l.src !== GR.switchSource (b, sw)); });
        else GR.render();
    };

    const jobColour = job === 'fx' ? F().rowColour (rows[0].r) : job === 'looper' ? L().pageColours.switches : job === 'own' ? ownColour : pageColour;
    paint (root, jobColour);

    const order = GR.padOrder();
    // Two columns on the board and a landscape tablet (Trial S1, columns()): Job, Bank 2 FX and Also on the left, the job's own
    // picks (Does, Hold / 2x, Track, or the effect row) on the right. Upright and on a phone: one column, in the order of before.
    const left = [], right = [];
    root.append (
        GR.pageHead (() => go (null), 'Switches', name, GR.looperOff() ? '' : 'Bank ' + (b + 1),
            [GR.feetChip()].concat (GR.stepButtons (Math.max (0, order.indexOf (sw)), order.length, (to) => go ({ sw: order[to] }), 'switch'))));
    left.push (
        section ('Job', picks ('jobs', [
            // A switch with a job of its own (SW 8 Tuner, SW 9 Tap) keeps it under a looper combo, so it has no Looper job.
            own ? null : pick ('Looper', job === 'looper', toLooper, { colour: L().pageColours.switches, cls: GR.looperOff() ? 'dim' : '', sub: GR.looperOff() ? 'Off in song' : '' }),
            pick ('FX', job === 'fx', toFx, { colour: '#c08cff' }),
            pick (own || 'Free', job === 'own' || job === 'free', toFree, { colour: own ? ownColour : '' }),
        ])));

    // Bank 2's FX: the same as Bank 1, or its own (Tom, 27 Dec 2026).
    if (b === 1 && (ownB2 (sw) || rowsOf (sw, 0).length))
        left.push (section ('Bank 2 FX', picks ('', [
            pick ('Same as B1', ! ownB2 (sw), () => sameAsBank1 (sw)),
            pick ('Own', ownB2 (sw), () => { if (! ownB2 (sw)) setRows (sw, 1, rowsOf (sw, 0).map ((x) => x.r)); }, { colour: '#c08cff' }),
        ])));

    // The picks for the main job.
    if (job === 'looper' && ! comboOnly (sw))
        right.push (L().loopPicks (d, b, sw, loopChange));
    else if (job === 'looper' && comboOnly (sw) && links[0])
        right.push (section ('Looper', L().targetPicks (links[0].l.tgt, (tgt) => loopChange ((x) => { x.links[links[0].i].tgt = tgt; }))));
    else if (job === 'fx')
        right.push (F().rowPicks (rows[0].r, (row) => { const list = rows.map ((x) => x.r); list[0] = row; setRows (sw, b, list); }, false));

    // Everything else on this press: more effects (only with an effect job) and looper combos.
    const extraFx = job === 'fx' ? rows.slice (1) : [];
    const extraLinks = job === 'looper' && comboOnly (sw) ? links.slice (1) : links;
    const items = [];
    extraFx.forEach ((x, k) => items.push (hue (h ('button', { class: 'blink', onclick: () => fxSheet (k + 1, sw, b) },
        h ('b', { text: 'FX: ' + F().rowWords (x.r).who + ' ' + F().rowWords (x.r).what }), h ('span', { class: 'bnav-go', text: '›' })), F().rowColour (x.r))));
    extraLinks.forEach ((x) => items.push (GR.linkKnown (x.l.tgt)
        ? hue (h ('button', { class: 'blink', onclick: () => L().targetSheet (name + ': also', x.i, loopChange) },
            h ('b', { text: 'Looper: ' + GR.linkTarget (x.l.tgt) }), h ('span', { class: 'bnav-go', text: '›' })), L().trackColour (GR.linkTrack (x.l.tgt)))
        : h ('div', { class: 'blink dim' }, h ('span', { text: GR.linkTarget (x.l.tgt) }),
            h ('button', { class: 'btn tiny danger-ghost', onclick: () => loopChange ((y) => { y.links.splice (x.i, 1); }) }, 'Remove'))));

    const addLink = () =>
    {
        if (GR.looperOff()) return GR.toast ('The looper is off for this song.', true);
        if (d.links.length >= GR.state.maxLinks) return GR.toast ('All ' + GR.state.maxLinks + ' looper links are in use.', true);
        L().change ((x) => { x.links.push ({ src: GR.switchSource (b, sw), tgt: 1 }); });
        L().targetSheet (name + ': also', GR.ui.draft.links.length - 1, loopChange, true);
    };
    const addFx = () =>
    {
        if (F().allRows().length >= F().maxRows()) return GR.toast ('All ' + F().maxRows() + ' effect rows are in use.', true);
        setRows (sw, b, rows.map ((x) => x.r).concat ([{ chain: rows[0].r.chain, action: 1 }]));
        fxSheet (rows.length, sw, b);
    };
    const add = () => job !== 'fx' ? addLink()
        : GR.openSheet ({ small: true, title: name + ': add', build: (close) => [h ('div', { class: 'bmore' },
            h ('button', { class: 'btn', onclick: () => { close(); addFx(); } }, 'FX'),
            h ('button', { class: 'btn', disabled: GR.looperOff(), onclick: () => { close(); addLink(); } }, 'Looper'))] });

    const also = section ('Also',
        items.length ? h ('div', { class: 'blinks' }, items) : h ('p', { class: 'hint', text: 'Nothing else.' }),
        h ('button', { class: 'btn', onclick: add }, '+ Add'));
    if (! items.length) also.classList.add ('also-none');      // on the board's screen: one line (app.css, "the shell")
    left.push (late (also));

    // What waits under an effect job, and what the looper does when the effects let go.
    if (job === 'fx' && waiting && ! GR.looperOff())
        right.push (last (h ('p', { class: 'hint', text: 'Looper job waiting under the FX: ' + waiting + '. Pick Looper to bring it back.' })));
    if (job === 'own' && links.length)
        right.push (last (h ('p', { class: 'hint', text: own + ' stays on this switch. The looper combo fires as well.' })));
    root.append (columns (left, right));
}

/** An extra effect row's sheet (the switch's k-th row in this bank): what it does, or take it off. */
function fxSheet (k, sw, b)
{
    GR.openSheet ({ title: (GR.padName (sw) || 'Switch') + ': also', build: (close) =>
    {
        const list = rowsOf (sw, b).map ((x) => x.r);
        const r = list[k];
        if (! r) { close(); return []; }
        return [
            F().rowPicks (r, (row) => { list[k] = row; setRows (sw, b, list); }, false),
            h ('div', { class: 'row end' },
                h ('button', { class: 'btn danger-ghost', onclick: () => { close(); list.splice (k, 1); setRows (sw, b, list); } }, 'Remove'),
                h ('button', { class: 'btn primary', onclick: close }, 'Done')),
        ];
    } });
}

// ---------------------------------------------------------------- the bar along the top: Try, Save, more

function topBar (root)
{
    const s = GR.state, ui = GR.ui;
    const cur = s.songs[s.current] || { name: 'No song' };
    if (ui.fxSwDirty !== undefined && ui.fxSwDirty !== s.current) ui.fxSwDirty = undefined;
    const fxDirty = ui.fxSwDirty !== undefined;
    const loopDirty = L().dirty();
    const loopUnsaved = loopDirty || s.layoutTried;
    const from = (s.fxSwitches || {}).from || '';

    const tryIt = () => GR.ask ('Try the looper jobs now? The loops you have now are cleared.', 'Try it',
        async () => { const r = await GR.send (L().tryOrder()); if (r.ok) GR.render(); }, { danger: true });

    const save = () => GR.ask ('Save these switches into "' + cur.name + '"?', 'Save', async () =>
    {
        // The effects first: a layout that was not tried loads the song again, which would drop unsaved effect rows.
        if (fxDirty) { const r = await GR.send ({ op: 'fx.keepSwitches', asDefault: false }); if (! r.ok) return; ui.fxSwDirty = undefined; }
        if (loopUnsaved) { const r = await GR.send (Object.assign (L().tryOrder(), { op: 'layout.save' })); if (! r.ok) return; ui.draftDirty = false; }
        if (! fxDirty && ! loopUnsaved) GR.toast ('Nothing to save: the song already has these switches.');
        GR.render();
    });

    const more = () => GR.openSheet ({ title: 'Switches', build: (close) => [h ('div', { class: 'bmore' },
        h ('button', { class: 'btn', onclick: () => { close(); GR.ask ('Make these FX jobs the default, for every song without switches of its own?', 'Save as default',
            async () => { const r = await GR.send ({ op: 'fx.keepSwitches', asDefault: true }); if (r.ok) { ui.fxSwDirty = undefined; GR.render(); } }); } }, 'FX jobs as default'),
        from === 'song' ? h ('button', { class: 'btn danger-ghost', onclick: () => { close(); GR.ask ('Take this song\'s own FX jobs out, so it uses the default\'s?', 'Use default',
            async () => { const r = await GR.send ({ op: 'fx.forgetSwitches' }); if (r.ok) { ui.fxSwDirty = undefined; GR.render(); } }); } }, 'FX jobs: use default') : null,
        loopDirty ? h ('button', { class: 'btn ghost', onclick: () => { close(); GR.ask ('Throw away the looper changes not yet tried?', 'Throw them away',
            () => { ui.draft = null; ui.draftDirty = false; GR.render(); }, { danger: true }); } }, 'Undo looper changes') : null,
        h ('button', { class: 'btn' + (GR.looperOff() ? ' on' : ''), onclick: () => { close(); GR.setLooper (GR.looperOff()); } }, GR.looperOff() ? 'Looper: Off' : 'Looper: On'))] });

    const status = loopDirty && loopsGoing() ? 'Looper jobs wait for Try' : fxDirty || loopUnsaved ? 'Changed, not saved' : 'Saved';
    root.append (h ('section', { class: 'card now bbar' },
        h ('div', { class: 'bbar-name' }, h ('b', { text: cur.name }), h ('small', { class: status === 'Saved' ? '' : 'dirty', text: status })),
        h ('div', { class: 'row' },
            loopDirty && ! GR.looperOff() ? h ('button', { class: 'btn', onclick: tryIt }, 'Try') : null,
            h ('button', { class: 'btn primary', onclick: save }, 'Save'),
            h ('button', { class: 'btn ghost', 'aria-label': 'More', onclick: more }, '⋯'))));
}

// ---------------------------------------------------------------- the screen

/** Opens the Switches screen, on one switch's page when given one (the Build and Effects screens' ways in). */
GR.openSwitches = (sw, b) =>
{
    if (b === 0 || b === 1) GR.ui.buildBank = b;
    GR.ui.swPage = sw >= 0 ? { sw } : null;
    GR.go ('switches');
};

GR.screens.switches = (root) =>
{
    root.classList.add ('strip-fit');       // the scroll strip only while the page scrolls (GR.fitStrip)
    const d = L().draft();
    topBar (root);
    const p = GR.ui.swPage;
    // A switch's own page is big buttons only, like the pedalboard: no scroll strip (Tom, 21 Dec 2026), its room goes to the name.
    if (p && p.sw >= 0 && p.sw < 17 && GR.padOrder().includes (p.sw)) { root.classList.replace ('strip-fit', 'strip-none'); switchPage (root, d, p.sw); }
    else { GR.ui.swPage = null; board (root, d); }
};

})();
