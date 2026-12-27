/* The songbook inside the rig (19 Dec 2026, Tom's ask; docs/songbook.md): words and chords full screen, with the song
 * list in a narrow column down the left, auto scroll, transpose, capo, zoom, folders and setlists.
 *
 * The rig does the thinking (src/ChordBook.*): it moves the chords, keeps the scroll's clock so every screen scrolls
 * together, and loads a song's sounds when it is picked. This file only draws, and sends the orders (book.*).
 * It is for a tablet or a phone; the board's own screen does not show it (core.js takes the button off there). */
(() =>
{
const h = GR.h;
const book = () => (GR.state && GR.state.book) || { can: false, songs: [], folders: [], sets: [], ids: [], cur: '', list: 'all', listName: '' };

let chart = null;               // the open song as the rig gave it (book.get)
let fetching = false;
let zoomTimer = 0;

// The auto scroll. The rig says how many seconds it has run (below nothing while it waits); the page turns that into
// a place on the chart. A finger that moves the chart is kept as an offset, so the scroll carries on from there.
const sc = { el: null, run: false, t: 0, at: 0, base: 0, offset: 0, lastSet: null, raf: 0, pd: null, pu: null, keepTop: 0, keepId: '', btn: null };

const clock = (s) => { s = Math.max (0, Math.round (s)); return Math.floor (s / 60) + ':' + String (s % 60).padStart (2, '0'); };
const narrow = () => window.innerWidth < 700;
const songOf = (id) => book().songs.find ((x) => x.id === id);
const scrollTime = () => (chart && chart.seconds > 0 ? chart.seconds : book().usual || 210);

const loadChart = async () =>
{
    if (fetching) return;
    fetching = true;
    const r = await GR.sendQuiet ({ op: 'book.get', id: '' });
    fetching = false;
    const before = chart ? chart.id : '', was = JSON.stringify (chart);
    chart = r && r.ok ? r.chart : null;
    // The same answer as last time: nothing new to draw, and drawing is what asks again. A drawing runs the live tick, which
    // asks for the chart whenever the live line names another song than the chart held; with the live line a moment behind
    // the rig (just after a song was picked) that went round and round, a request and a whole drawing each time, until the
    // next live line came. In the demo, which answers at once, it never came: the page froze (found 28 Dec 2026).
    if (JSON.stringify (chart) === was) return;
    if (chart && chart.id !== before) { sc.keepTop = 0; sc.offset = 0; sc.base = 0; sc.lastSet = null; }
    if (GR.ui.tab === 'book') GR.render();
    else GR.renderSheets();
};

const save = (fields, quiet) => GR.send (Object.assign ({ op: 'book.save', id: chart ? chart.id : '' }, fields), quiet !== false);

// ---------------------------------------------------------------- the scroll

const turn = (by) =>
{
    const el = sc.el;
    if (! el) return;
    const step = by * el.clientHeight * 0.85;
    if (sc.run) sc.offset += step;
    else el.scrollBy ({ top: step, behavior: 'smooth' });
};

const tick = () =>
{
    sc.raf = 0;
    const el = sc.el;
    if (! sc.run || ! el || ! el.isConnected) return;

    const max = Math.max (0, el.scrollHeight - el.clientHeight);
    if (sc.lastSet !== null && Math.abs (el.scrollTop - sc.lastSet) > 1.5) sc.offset += el.scrollTop - sc.lastSet;      // a finger moved it

    const t = sc.t + (performance.now() - sc.at) / 1000;
    const part = Math.min (1, Math.max (0, t / scrollTime()));
    const span = Math.max (0, max - sc.base);
    sc.offset = Math.min (max - sc.base - part * span + 0, Math.max (-(sc.base + part * span), sc.offset));
    el.scrollTop = sc.base + part * span + sc.offset;
    sc.lastSet = el.scrollTop;
    sc.raf = requestAnimationFrame (tick);
};

// The auto scroll's own moves are not a finger: the page must go on drawing (a tapped tab) while it runs.
GR.ownScroll = (el) => sc.run && el === sc.el && sc.lastSet !== null && Math.abs (el.scrollTop - sc.lastSet) <= 1.5;

const paintScrollButton = () =>
{
    if (! sc.btn) return;
    const t = sc.t + (performance.now() - sc.at) / 1000;
    sc.btn.classList.toggle ('on', sc.run);
    sc.btn.textContent = ! sc.run ? '\u25b6 Scroll' : t < 0 ? '\u25a0 in ' + Math.ceil (-t) : '\u25a0 ' + clock (t) + ' / ' + clock (scrollTime());
};

const onLive = (live) =>
{
    const lb = live && live.book;
    if (! lb) return;

    if (sc.pd !== null && lb.pd !== sc.pd) turn (1);
    if (sc.pu !== null && lb.pu !== sc.pu) turn (-1);
    sc.pd = lb.pd;
    sc.pu = lb.pu;

    const was = sc.run;
    sc.run = !! lb.run;
    sc.t = lb.t;
    sc.at = performance.now();

    if (sc.run && ! was && sc.el) { sc.base = sc.el.scrollTop; sc.offset = 0; sc.lastSet = null; }
    if (sc.run && ! sc.raf) sc.raf = requestAnimationFrame (tick);
    paintScrollButton();

    if ((lb.id || '') !== (chart ? chart.id : '') || (chart && lb.v !== chart.v)) loadChart();
};

// ---------------------------------------------------------------- the chart

const drawLines = (lines) => lines.map ((ln) =>
{
    if (ln.k === 'h') return h ('div', { class: 'bk-head', text: ln.text });
    if (ln.k === 't') return h ('div', { class: 'bk-tab', text: ln.text });
    if (ln.k === 'b') return h ('div', { class: 'bk-blank' });

    const parts = ln.parts || [];
    const chords = parts.some ((p) => p[0]);
    return h ('div', { class: 'bk-line' + (ln.c ? ' chorus' : '') + (chords ? '' : ' plain') },
        parts.map ((p) => h ('span', { class: 'bk-seg' },
            chords ? h ('span', { class: 'bk-ch' + (p[2] ? ' mark' : ''), text: p[0] || '\u00a0' }) : null,
            h ('span', { class: 'bk-tx', text: p[1] || (chords ? '\u00a0' : '') }))));
});

const setZoom = (z) =>
{
    if (! chart) return;
    chart.zoom = Math.min (300, Math.max (50, Math.round (z)));
    if (sc.el) sc.el.style.setProperty ('--zoom', chart.zoom / 100);
    clearTimeout (zoomTimer);
    zoomTimer = setTimeout (() => save ({ zoom: chart.zoom }), 700);
};

// ---------------------------------------------------------------- sheets

const keySheet = () => GR.openSheet ({ small: true, title: 'Key', build: (close) =>
{
    if (! chart) return [h ('p', { class: 'hint', text: 'Open a song first.' })];
    // In a setlist the key is that gig's own (Tom, 19 Dec 2026): the song's own key is set from All songs or a folder.
    const inSet = chart.inSet || '';
    const put = (fields) => inSet ? GR.send (Object.assign ({ op: 'book.setKey', id: chart.id }, fields), true) : save (fields);
    const move = (key, by) => put ({ [key]: (((chart[key] + by) % 12) + 12) % 12 });
    const stepper = (label, key, text) => h ('div', { class: 'row between bk-step' }, h ('b', { text: label }),
        h ('div', { class: 'row' }, h ('button', { class: 'btn', onclick: () => move (key, -1) }, '\u2212'), h ('span', { class: 'bk-fig', text }), h ('button', { class: 'btn', onclick: () => move (key, 1) }, '+')));
    return [
        h ('p', { class: 'hint', text: chart.key ? 'Written in ' + chart.key + '.' : 'No key written. Set it in Edit to see key names.' }),
        inSet ? h ('p', { class: 'hint', text: chart.setKey ? 'This is its key in the setlist ' + inSet + ' only.' : 'A change here is kept for the setlist ' + inSet + ' only.' }) : null,
        stepper ('Transpose', 'transpose', (chart.transpose > 6 ? chart.transpose - 12 : '+' + chart.transpose) + (chart.sounds ? '  \u2192 ' + chart.sounds : '')),
        stepper ('Capo', 'capo', chart.capo ? 'fret ' + chart.capo + (chart.shapes ? '  (shapes in ' + chart.shapes + ')' : '') : 'none'),
        h ('div', { class: 'row end' }, inSet ? h ('button', { class: 'btn', disabled: ! chart.setKey, onclick: () => put ({ own: true }) }, 'Song\u2019s own')
                                             : h ('button', { class: 'btn', onclick: () => save ({ transpose: 0, capo: 0 }) }, 'Reset'), h ('button', { class: 'btn primary', onclick: close }, 'Done')),
    ];
} });

const timeSheet = () =>
{
    let time = '', pause = '';
    GR.openSheet ({ small: true, title: 'Scroll', build: (close) =>
    {
        const b = book();
        time = time || (chart && chart.seconds ? clock (chart.seconds) : '');
        pause = pause || (chart && chart.pause >= 0 ? String (chart.pause) : '');
        return [
            chart ? h ('label', { class: 'field' }, 'This song takes (min:sec)', h ('input', { type: 'text', inputmode: 'numeric', placeholder: clock (b.usual) + ' (usual)', value: time, oninput: (ev) => { time = ev.target.value; } })) : null,
            chart ? h ('label', { class: 'field' }, 'This song waits (sec)', h ('input', { type: 'number', min: 0, max: 120, placeholder: b.pause + ' (usual)', value: pause, oninput: (ev) => { pause = ev.target.value; } })) : null,
            h ('h3', { text: 'Every song' }),
            h ('div', { class: 'row between' }, h ('span', { text: 'Wait before scrolling' }),
                GR.select ([0, 5, 10, 15, 20, 30].map ((n) => ({ id: n, label: n + ' s' })), b.pause, (v) => GR.send ({ op: 'book.opt', key: 'pause', value: Number (v) }, true), 'Wait before scrolling')),
            h ('div', { class: 'row between' }, h ('span', { text: 'A song with no time takes' }),
                GR.select ([150, 180, 210, 240, 270, 300].map ((n) => ({ id: n, label: clock (n) })), b.usual, (v) => GR.send ({ op: 'book.opt', key: 'usual', value: Number (v) }, true), 'Usual time')),
            h ('div', { class: 'row between' }, h ('span', { text: 'Scroll starts' }),
                GR.select ([{ id: 'button', label: 'By its button' }, { id: 'pick', label: 'When a song opens' }], b.start, (v) => GR.send ({ op: 'book.opt', key: 'start', value: v }, true), 'Scroll starts')),
            h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: close }, 'Cancel'),
                h ('button', { class: 'btn primary', onclick: () => { close(); if (chart) save ({ seconds: time.trim() || 0, pause: pause === '' ? -1 : Number (pause) }); } }, 'Save')),
        ];
    } });
};

const keyChoices = [{ id: '', label: 'Not set' }].concat (['C', 'Db', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'].flatMap ((k) => [{ id: k, label: k }, { id: k + 'm', label: k + 'm' }]));

const editSheet = (fresh) =>
{
    const d = fresh ? { title: '', artist: '', key: '', text: '' } : { title: chart.title, artist: chart.artist, key: chart.key, text: chart.text };
    GR.openSheet ({ title: fresh ? 'New song' : 'Edit song', build: (close) => [
        h ('div', { class: 'row wrap bk-edit-top' },
            h ('label', { class: 'field grow' }, 'Title', h ('input', { type: 'text', value: d.title, oninput: (ev) => { d.title = ev.target.value; } })),
            h ('label', { class: 'field grow' }, 'Artist', h ('input', { type: 'text', value: d.artist, oninput: (ev) => { d.artist = ev.target.value; } })),
            h ('label', { class: 'field' }, 'Key', GR.select (keyChoices.some ((k) => k.id === d.key) ? keyChoices : keyChoices.concat ([{ id: d.key, label: d.key }]), d.key, (v) => { d.key = v; }, 'Key'))),
        h ('p', { class: 'hint', text: 'Type or paste the words. Chords go in [square brackets] inside the words, or on a line of their own above the words. A line like [Chorus] or Chorus: is a heading.' }),
        h ('textarea', { class: 'bk-text', spellcheck: 'false', autocapitalize: 'off', value: d.text, oninput: (ev) => { d.text = ev.target.value; } }),
        h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: close }, 'Cancel'),
            h ('button', { class: 'btn primary', onclick: async () =>
            {
                if (! d.title.trim()) return GR.toast ('Give the song a title first.', true);
                const r = await GR.send (Object.assign ({ op: 'book.save', id: fresh ? '' : chart.id }, d));
                if (r.ok) close();
            } }, 'Save')),
    ] });
};

const foldersOfSong = () => GR.openSheet ({ small: true, title: 'Folders', build: (close) =>
{
    const b = book(), mine = (chart && chart.folders) || [];
    return [
        b.folders.length ? null : h ('p', { class: 'hint', text: 'No folders yet. Make one with Folders under the song list.' }),
        b.folders.map ((f) => h ('label', { class: 'row between bk-tick' }, h ('span', { text: f }),
            GR.toggle (mine.includes (f), (on) => GR.send ({ op: 'book.folder', do: 'put', id: chart.id, name: f, on }, true), f))),
        h ('div', { class: 'row end' }, h ('button', { class: 'btn primary', onclick: close }, 'Done')),
    ];
} });

const manageFolders = () => GR.openSheet ({ small: true, title: 'Folders', build: (close) => [
    h ('p', { class: 'hint', text: 'A folder is a song list for one act. A song can be in several.' }),
    book().folders.map ((f) => h ('div', { class: 'row between bk-tick' }, h ('span', { text: f + '  (' + book().songs.filter ((x) => (x.f || []).includes (f)).length + ')' }),
        h ('div', { class: 'row' },
            h ('button', { class: 'btn tiny', onclick: () => GR.askName ('Rename folder', 'Its songs stay in it.', f, 'Rename', (to) => GR.send ({ op: 'book.folder', do: 'rename', name: f, to })) }, 'Rename'),
            h ('button', { class: 'btn tiny danger-ghost', onclick: () => GR.ask ('Remove the folder "' + f + '"? Its songs stay in the songbook.', 'Remove', () => GR.send ({ op: 'book.folder', do: 'remove', name: f }), { danger: true }) }, 'Remove')))),
    h ('div', { class: 'row end' },
        h ('button', { class: 'btn', onclick: () => GR.askName ('New folder', 'For example Solo, or a duo partner\u2019s name.', '', 'Add', (name) => GR.send ({ op: 'book.folder', do: 'add', name })) }, 'New folder'),
        h ('button', { class: 'btn primary', onclick: close }, 'Done')),
] });

const soundsSheet = () => GR.openSheet ({ small: true, title: 'Sounds', build: (close) =>
{
    if (! chart) return [];
    const b = book();
    const choices = [{ id: '', label: chart.program ? 'By program number ' + chart.program : 'General set-up' }].concat ((b.rigSongs || []).map ((n) => ({ id: n, label: n })));
    return [
        h ('p', { class: 'hint', text: 'Opening this song loads: ' + (chart.loads || 'the general set-up') + '.' }),
        h ('label', { class: 'field' }, 'Rig song (sounds and looper layout)', GR.select (choices, chart.song || '', (v) => save ({ song: v }), 'Rig song')),
        h ('button', { class: 'btn', onclick: () => GR.ask ('Give "' + chart.title + '" a rig song of its own? It starts as a copy of the sounds and looper layout loaded now.', 'Make it',
            () => GR.send ({ op: 'book.own', id: chart.id })) }, 'Its own sounds'),
        h ('label', { class: 'row between bk-tick' }, h ('span', { text: 'Opening a song loads its sounds' }),
            GR.toggle (b.sounds, (on) => GR.send ({ op: 'book.opt', key: 'sounds', value: on }, true), 'Load sounds')),
        h ('div', { class: 'row end' }, h ('button', { class: 'btn primary', onclick: close }, 'Done')),
    ];
} });

const addToSet = () => GR.openSheet ({ small: true, title: 'Add to setlist', build: (close) => [
    book().sets.length ? null : h ('p', { class: 'hint', text: 'No setlists yet. Make one with Sets under the song list.' }),
    book().sets.map ((s) => h ('button', { class: 'btn bk-wide', onclick: () => { close(); GR.send ({ op: 'book.set', do: 'add', name: s.name, id: chart.id }).then ((r) => { if (r.ok) GR.toast ('Added to ' + s.name + '.'); }); } },
        s.name + (s.date ? '  \u00b7 ' + s.date : ''))),
    h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: close }, 'Cancel')),
] });

const moreSheet = () => GR.openSheet ({ small: true, title: chart ? chart.title : 'Song', build: (close) =>
{
    const go = (fn) => () => { close(); fn(); };
    return [
        h ('div', { class: 'bk-menu' },
            h ('button', { class: 'btn', onclick: go (() => editSheet (false)) }, 'Edit words and chords'),
            h ('button', { class: 'btn', onclick: go (keySheet) }, 'Key and capo'),
            h ('button', { class: 'btn', onclick: go (timeSheet) }, 'Scroll time'),
            h ('button', { class: 'btn', onclick: go (foldersOfSong) }, 'Folders'),
            h ('button', { class: 'btn', onclick: go (addToSet) }, 'Add to setlist'),
            h ('button', { class: 'btn', onclick: go (soundsSheet) }, 'Sounds'),
            h ('button', { class: 'btn danger-ghost', onclick: go (() => GR.ask ('Delete "' + chart.title + '" from the songbook? Its file is moved to the Deleted folder, not destroyed.', 'Delete',
                () => GR.send ({ op: 'book.remove', id: chart.id }), { danger: true })) }, 'Delete song')),
        h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: close }, 'Close')),
    ];
} });

// ---- setlists ----
const setEditor = (from) =>
{
    const d = { name: from ? from.name : '', date: from ? from.date : '', ids: from ? from.ids.slice() : [] };
    const was = from ? from.name : '';
    let filter = '';

    const picker = () => GR.openSheet ({ title: 'Add songs', build: (close) =>
    {
        const rows = h ('div', { class: 'bk-pick' });
        const fill = () => rows.replaceChildren (...book().songs.filter ((x) => ! filter || (x.t + ' ' + x.a).toLowerCase().includes (filter)).slice (0, 300).map ((x) =>
            h ('button', { class: 'bk-pickrow' + (d.ids.includes (x.id) ? ' in' : ''), onclick: (ev) => { d.ids.push (x.id); ev.currentTarget.classList.add ('in'); count.textContent = d.ids.length + ' in the set'; } },
                h ('span', { text: x.t }), h ('small', { text: x.a }))));
        const count = h ('span', { class: 'hint', text: d.ids.length + ' in the set' });
        fill();
        return [
            h ('div', { class: 'row' }, h ('input', { type: 'search', class: 'grow', placeholder: 'Search', value: filter, oninput: (ev) => { filter = ev.target.value.toLowerCase(); fill(); } }), count),
            rows,
            h ('div', { class: 'row end' }, h ('button', { class: 'btn primary', onclick: () => { close(); GR.renderSheets(); } }, 'Done')),
        ];
    } });

    GR.openSheet ({ title: from ? 'Edit setlist' : 'New setlist', build: (close) =>
    {
        const total = d.ids.reduce ((n, id) => n + ((songOf (id) || {}).d || 0), 0);
        const move = (i, by) => { const j = i + by; if (j < 0 || j >= d.ids.length) return; [d.ids[i], d.ids[j]] = [d.ids[j], d.ids[i]]; GR.renderSheets(); };
        return [
            h ('div', { class: 'row wrap' },
                h ('label', { class: 'field grow' }, 'Name', h ('input', { type: 'text', value: d.name, oninput: (ev) => { d.name = ev.target.value; } })),
                h ('label', { class: 'field' }, 'Date', h ('input', { type: 'date', value: d.date, oninput: (ev) => { d.date = ev.target.value; } }))),
            h ('p', { class: 'hint', text: d.ids.length + ' songs' + (total ? ', about ' + clock (total) + ' of the songs that have a time' : '') }),
            h ('div', { class: 'bk-setrows' }, d.ids.map ((id, i) => h ('div', { class: 'bk-setrow' },
                h ('span', { class: 'bk-num', text: String (i + 1) }), h ('span', { class: 'grow', text: (songOf (id) || { t: id }).t }),
                h ('button', { class: 'btn tiny', 'aria-label': 'Up', onclick: () => move (i, -1) }, '\u2191'),
                h ('button', { class: 'btn tiny', 'aria-label': 'Down', onclick: () => move (i, 1) }, '\u2193'),
                h ('button', { class: 'btn tiny danger-ghost', 'aria-label': 'Take out', onclick: () => { d.ids.splice (i, 1); GR.renderSheets(); } }, '\u2715')))),
            h ('div', { class: 'row end wrap' },
                from ? h ('button', { class: 'btn danger-ghost', onclick: () => GR.ask ('Delete the setlist "' + was + '"? The songs stay in the songbook.', 'Delete', () => { close(); GR.send ({ op: 'book.set', do: 'remove', name: was }); }, { danger: true }) }, 'Delete') : null,
                h ('button', { class: 'btn', onclick: picker }, 'Add songs'),
                h ('button', { class: 'btn', onclick: close }, 'Cancel'),
                h ('button', { class: 'btn primary', onclick: async () =>
                {
                    if (! d.name.trim()) return GR.toast ('Name the setlist first.', true);
                    const r = await GR.send ({ op: 'book.set', do: 'save', name: d.name.trim(), date: d.date, ids: d.ids, was });
                    if (r.ok) { close(); GR.send ({ op: 'book.list', kind: 'set', name: d.name.trim() }, true); }
                } }, 'Save')),
        ];
    } });
};

const setsSheet = () => GR.openSheet ({ title: 'Setlists', build: (close) => [
    h ('p', { class: 'hint', text: 'A setlist is the songs of one gig, in order. Tap one to open it in the song list.' }),
    h ('div', { class: 'bk-setrows' }, book().sets.map ((s) => h ('div', { class: 'bk-setrow' },
        h ('button', { class: 'bk-setopen grow', onclick: () => { close(); GR.send ({ op: 'book.list', kind: 'set', name: s.name }, true); } },
            h ('b', { text: s.name }), h ('small', { text: (s.date ? s.date + ' \u00b7 ' : '') + s.ids.length + ' songs' })),
        h ('button', { class: 'btn tiny', onclick: () => setEditor (s) }, 'Edit')))),
    h ('div', { class: 'row end' }, h ('button', { class: 'btn', onclick: () => setEditor (null) }, 'New setlist'), h ('button', { class: 'btn primary', onclick: close }, 'Done')),
] });

// ---- bringing songs in ----
const sendBackup = async (file, replace, say) =>
{
    const bytes = new Uint8Array (await file.arrayBuffer());
    const size = 240 * 1024, of = Math.max (1, Math.ceil (bytes.length / size));

    for (let part = 0; part < of; ++part)
    {
        const piece = bytes.subarray (part * size, (part + 1) * size);
        let text = '';
        for (let i = 0; i < piece.length; i += 0x8000) text += String.fromCharCode.apply (null, piece.subarray (i, i + 0x8000));
        say ('Sending ' + Math.round (100 * (part + 1) / of) + '%');
        const r = await GR.sendQuiet ({ op: 'book.upload', part, of, replace, data: btoa (text) });
        if (! r || ! r.ok) return say ((r && r.error) || 'The rig did not answer. Try again.', true);
        if (part === of - 1) say (r.note || 'Imported.');
    }
};

// A song fetched from Ultimate Guitar is shown before it is saved (Tom, 24 Dec 2026: some versions are poor, and a
// second press on a version must not add it twice). Only the screen that asked for it opens the look.
const previewSheet = (addClose) =>
{
    GR.ui.bookPreview = true;
    let shown = null;
    const done = () => { GR.ui.bookPreview = false; GR.ui.bookAsked = false; };
    GR.sendQuiet ({ op: 'book.get', waiting: true }).then ((r) => { shown = r && r.ok ? r.chart : false; GR.renderSheets(); });

    GR.openSheet ({ title: 'Keep this song?', onClose: () => { if (GR.ui.bookPreview) { done(); GR.send ({ op: 'book.drop' }, true); } }, build: (close) =>
    {
        const head = shown ? h ('p', { class: 'hint' }, h ('b', { text: shown.title }), shown.artist ? ' \u00b7 ' + shown.artist : '',
                                 shown.sounds ? ' \u00b7 key ' + shown.sounds : '', shown.capo ? ' \u00b7 capo ' + shown.capo : '') : null;
        return [
            head,
            h ('div', { class: 'bk-page bk-preview' },
                shown ? drawLines (shown.lines || []) : h ('p', { class: 'hint', text: shown === false ? 'The fetched song is gone.' : 'Opening...' })),
            h ('div', { class: 'row end' },
                h ('button', { class: 'btn', onclick: () => { done(); GR.send ({ op: 'book.drop' }, true); close(); } }, 'Discard'),
                h ('button', { class: 'btn primary', disabled: ! shown, onclick: () => { done(); GR.send ({ op: 'book.keep' }, true); close(); if (addClose) addClose(); } }, 'Keep')),
        ];
    } });
};

// The rig fetches on its own thread, so the look opens once the rig names the song waiting (up to about half a minute).
// The page only believes live news read wholly after the rig answered the fetch order: the rig lets any older waiting song
// go when it takes the order, so a song named after that is the one just asked for. Build 666 gave up 1.5 s after the tap
// on news from before it (Tom's phone, 25 Dec 2026: a slow state download held the live news up), so the window never came.
// If the window is missed anyway, Add songs shows the waiting song as a row that opens it.
let addClose = null, fetchingUrl = '';
const fetchSong = async (url) =>
{
    fetchingUrl = url;
    GR.renderSheets();
    GR.ui.bookAsked = true;
    const done = () => { fetchingUrl = ''; GR.renderSheets(); };
    const r = await GR.send ({ op: 'book.fetch', url }, true);
    if (! r || ! r.ok) { done(); return; }          // refused (another fetch running, an address it will not fetch): said in a pop-up

    const answered = GR.liveSeq || 0, began = Date.now();
    const look = setInterval (() =>
    {
        const stop = () => { clearInterval (look); done(); };
        if (GR.ui.bookPreview || ! GR.ui.bookAsked || Date.now() - began > 45000) { stop(); return; }
        if ((GR.liveSeq || 0) < answered + 2) return;          // no live news read wholly after the answer yet
        const lb = (GR.live && GR.live.book) || {};
        if (lb.waiting) { stop(); previewSheet (addClose); return; }
        if (! lb.busy) stop();                                 // the fetch failed: the note says why
    }, 250);
};

const addSheet = () =>
{
    let words = '', link = '', replace = false, moreOpen = null;
    const line = h ('p', { class: 'note', hidden: true });
    const say = (text, bad) => { line.hidden = false; line.textContent = text; line.classList.toggle ('warn', !! bad); };

    GR.openSheet ({ title: 'Add songs', build: (close) =>
    {
        const b = book(), live = (GR.live && GR.live.book) || {};
        addClose = close;
        // The search and its list come first, the list as tall as the screen allows, and the other ways in are folded
        // under More (Tom, 24 Dec 2026: on a phone only one result could be seen). While a song is being fetched its row
        // says so and the others wait, so a second tap is never refused unseen.
        const busy = !! live.busy || fetchingUrl !== '', search = () => GR.send ({ op: 'book.search', words }, true);
        return [
            h ('div', { class: 'row bk-search' },
                h ('input', { type: 'search', class: 'grow', placeholder: 'Ultimate Guitar: song name', value: words, oninput: (ev) => { words = ev.target.value; },
                              onkeydown: (ev) => { if (ev.key === 'Enter') search(); } }),
                h ('button', { class: 'btn', disabled: busy, onclick: search }, 'Search')),
            live.note ? h ('p', { class: 'hint bk-note', text: live.note }) : null,
            (live.waiting || b.waiting) && ! GR.ui.bookPreview
                ? h ('button', { class: 'btn primary bk-wide', onclick: () => { GR.ui.bookAsked = true; previewSheet (addClose); } }, 'Fetched: ' + (live.waiting || b.waiting) + '. Keep it?') : null,
            (b.found || []).length ? h ('div', { class: 'bk-found' }, b.found.map ((f) =>
                h ('button', { class: 'bk-foundrow' + (busy && f.u === fetchingUrl ? ' on' : ''), disabled: busy, onclick: () => fetchSong (f.u) },
                    h ('span', { class: 'grow' }, h ('b', { text: f.t }), h ('small', { text: f.a + (f.v ? ' \u00b7 ver ' + f.v : '') })),
                    h ('span', { class: 'bk-stars', text: busy && f.u === fetchingUrl ? 'Fetching...' : (f.r ? '\u2605 ' + Number (f.r).toFixed (1) : 'no rating') + (f.n ? '  (' + f.n + ')' : '') })))) : null,
            h ('details', { class: 'bk-more', open: moreOpen === null ? ! (b.found || []).length : moreOpen, ontoggle: (ev) => { moreOpen = ev.target.open; } },
                h ('summary', { text: 'More: paste, write, Songbook Pro backup' }),
                h ('div', { class: 'row' },
                    h ('input', { type: 'url', class: 'grow', placeholder: 'Or paste a song\u2019s address', value: link, oninput: (ev) => { link = ev.target.value; } }),
                    h ('button', { class: 'btn', disabled: busy, onclick: () => fetchSong (link.trim()) }, 'Import')),
                h ('p', { class: 'hint', text: 'The rig fetches songs itself: it must be on the home Wi-Fi.' }),
                h ('button', { class: 'btn bk-wide', onclick: () => { close(); editSheet (true); } }, 'Write or paste a song'),
                h ('h3', { text: 'Songbook Pro backup' }),
                h ('p', { class: 'hint', text: 'In Songbook Pro: Settings, Backup & Sync, Backup Library. Then pick that file here. Songs, folders and setlists all come across.' }),
                h ('label', { class: 'row between bk-tick' }, h ('span', { text: 'Replace songs already here' }), GR.toggle (replace, (on) => { replace = on; }, 'Replace')),
                h ('input', { type: 'file', accept: '.sbpbackup,.zip,application/zip,application/octet-stream', onchange: (ev) => { const f = ev.target.files && ev.target.files[0]; if (f) sendBackup (f, replace, say); } }),
                line),
            h ('div', { class: 'row end' }, h ('button', { class: 'btn primary', onclick: close }, 'Done')),
        ];
    } });
};

// ---------------------------------------------------------------- the screen

GR.screens.book = (root) =>
{
    const b = book();
    root.classList.add ('book');

    if (! b.can) { root.append (h ('p', { class: 'hint pad', text: 'This rig has no songbook.' })); return; }

    if (GR.ui.bookFull === undefined) GR.ui.bookFull = GR.recall ('bookFull', true);
    if (GR.ui.bookList === undefined) GR.ui.bookList = narrow() ? false : GR.recall ('bookList', true);      // a phone starts with the list shut (Tom)
    document.documentElement.classList.toggle ('book-full', !! GR.ui.bookFull);

    if ((b.cur || '') !== (chart ? chart.id : '')) { if (! b.cur) chart = null; else loadChart(); }

    // ---- the list, down the left ----
    const filter = (GR.ui.bookFilter || '').toLowerCase();
    const ids = b.ids || [];
    const numbered = b.list === 'set';
    const rows = () => ids.map ((id, i) => ({ s: songOf (id), i })).filter ((x) => x.s && (! filter || (x.s.t + ' ' + x.s.a).toLowerCase().includes (filter))).map ((x) =>
        h ('button', { class: 'bk-row' + (x.s.id === b.cur ? ' on' : ''), title: x.s.a, onclick: () => { if (narrow()) { GR.ui.bookList = false; } GR.send ({ op: 'book.pick', id: x.s.id }, true); } },
            numbered ? h ('i', { text: String (x.i + 1) }) : null, h ('span', { text: x.s.t }), x.s.k ? h ('small', { text: x.s.k }) : null));

    const listBox = h ('div', { class: 'bk-rows', 'data-keep-scroll': 'booklist' }, rows());
    const pickList = (v) =>
    {
        const kind = v.startsWith ('f:') ? 'folder' : v.startsWith ('s:') ? 'set' : 'all';
        GR.send ({ op: 'book.list', kind, name: v.slice (2) }, true);
    };
    const which = b.list === 'folder' ? 'f:' + b.listName : b.list === 'set' ? 's:' + b.listName : 'a:';
    const chooser = h ('select', { class: 'bk-which', 'aria-label': 'Which songs', onchange: (ev) => pickList (ev.target.value) },
        h ('option', { value: 'a:', selected: which === 'a:' }, 'All songs (' + b.songs.length + ')'),
        b.folders.length ? h ('optgroup', { label: 'Folders' }, b.folders.map ((f) => h ('option', { value: 'f:' + f, selected: which === 'f:' + f }, f))) : null,
        b.sets.length ? h ('optgroup', { label: 'Setlists' }, b.sets.map ((s) => h ('option', { value: 's:' + s.name, selected: which === 's:' + s.name }, s.name))) : null);

    const list = h ('aside', { class: 'bk-list' + (GR.ui.bookList ? '' : ' shut') },
        chooser,
        h ('input', { type: 'search', class: 'bk-search', placeholder: 'Search', value: GR.ui.bookFilter || '', 'aria-label': 'Find a song',
                      oninput: (ev) => { GR.ui.bookFilter = ev.target.value; const f = ev.target.value.toLowerCase(); listBox.replaceChildren (...ids.map ((id, i) => ({ s: songOf (id), i }))
                          .filter ((x) => x.s && (! f || (x.s.t + ' ' + x.s.a).toLowerCase().includes (f))).map ((x) =>
                              h ('button', { class: 'bk-row' + (x.s.id === b.cur ? ' on' : ''), onclick: () => { if (narrow()) GR.ui.bookList = false; GR.send ({ op: 'book.pick', id: x.s.id }, true); } },
                                  numbered ? h ('i', { text: String (x.i + 1) }) : null, h ('span', { text: x.s.t }), x.s.k ? h ('small', { text: x.s.k }) : null))); } }),
        listBox,
        h ('div', { class: 'bk-listfoot' },
            h ('button', { class: 'btn tiny', onclick: addSheet }, '+ Add'),
            h ('button', { class: 'btn tiny', onclick: setsSheet }, 'Sets'),
            h ('button', { class: 'btn tiny', onclick: manageFolders }, 'Folders')));

    // ---- the song ----
    const toggleList = () => { GR.ui.bookList = ! GR.ui.bookList; if (! narrow()) GR.remember ('bookList', GR.ui.bookList); GR.render (true); };
    const toggleFull = () => { GR.ui.bookFull = ! GR.ui.bookFull; GR.remember ('bookFull', GR.ui.bookFull); GR.render (true); };

    sc.btn = h ('button', { class: 'btn tiny bk-scroll', onclick: () => GR.send ({ op: 'book.scroll', do: 'toggle' }, true) }, '\u25b6 Scroll');
    const keyText = chart ? (chart.sounds || '\u266a') + (chart.capo ? ' \u00b7 capo ' + chart.capo : '') : '';

    const bar = h ('div', { class: 'bk-bar' },
        h ('button', { class: 'btn tiny bk-ico', 'aria-label': 'Song list', onclick: toggleList }, '\u2630'),
        h ('div', { class: 'bk-title' }, h ('b', { text: chart ? chart.title : 'Songbook' }), h ('small', { text: chart ? chart.artist : b.songs.length + ' songs' })),
        chart ? h ('button', { class: 'btn tiny bk-key', 'aria-label': 'Key and capo', onclick: keySheet }, keyText) : null,
        chart ? sc.btn : null,
        chart ? h ('button', { class: 'btn tiny bk-ico', 'aria-label': 'Smaller text', onclick: () => setZoom (chart.zoom - 10) }, 'A\u2212') : null,
        chart ? h ('button', { class: 'btn tiny bk-ico', 'aria-label': 'Bigger text', onclick: () => setZoom (chart.zoom + 10) }, 'A+') : null,
        h ('button', { class: 'btn tiny bk-ico', 'aria-label': 'Previous song', onclick: () => GR.send ({ op: 'book.step', by: -1 }, true) }, '\u2039'),
        h ('button', { class: 'btn tiny bk-ico', 'aria-label': 'Next song', onclick: () => GR.send ({ op: 'book.step', by: 1 }, true) }, '\u203a'),
        chart ? h ('button', { class: 'btn tiny bk-ico', 'aria-label': 'More', onclick: moreSheet }, '\u22ef') : null,
        h ('button', { class: 'btn tiny bk-rig', onclick: toggleFull }, GR.ui.bookFull ? 'Rig' : 'Full'));

    const page = h ('div', { class: 'bk-page' },
        chart ? drawLines (chart.lines || [])
              : h ('div', { class: 'bk-empty' },
                    h ('h2', { text: b.songs.length ? 'Pick a song from the list' : 'The songbook is empty' }),
                    h ('p', { class: 'hint', text: b.songs.length ? 'The list is the column on the left. \u2630 hides and shows it.' : 'Bring your songs in from Songbook Pro, find one on Ultimate Guitar, or write one.' }),
                    b.songs.length ? null : h ('button', { class: 'btn primary', onclick: addSheet }, 'Add songs')));

    const el = h ('div', { class: 'bk-chart', style: { '--zoom': chart ? chart.zoom / 100 : 1 } }, page);

    // a tap (not a drag) on the lower part of the chart turns the page down, on the upper part up
    let downAt = null;
    el.addEventListener ('pointerdown', (ev) => { downAt = { x: ev.clientX, y: ev.clientY, t: performance.now() }; });
    el.addEventListener ('pointerup', (ev) =>
    {
        if (! downAt || ! chart) return;
        const still = Math.abs (ev.clientX - downAt.x) < 8 && Math.abs (ev.clientY - downAt.y) < 8 && performance.now() - downAt.t < 400;
        downAt = null;
        if (! still || window.getSelection().toString()) return;
        const box = el.getBoundingClientRect();
        turn ((ev.clientY - box.top) / box.height > 0.4 ? 1 : -1);
    });
    el.addEventListener ('scroll', () => { sc.keepTop = el.scrollTop; }, { passive: true });

    const same = chart && sc.keepId === chart.id;
    sc.keepId = chart ? chart.id : '';
    sc.el = el;
    sc.lastSet = null;
    if (! same) { sc.base = 0; sc.offset = 0; }             // a scroll left running starts the new song from its top
    const top = same ? sc.keepTop : 0;
    requestAnimationFrame (() => { el.scrollTop = top; sc.lastSet = sc.run ? el.scrollTop : null; if (sc.run && ! sc.raf) sc.raf = requestAnimationFrame (tick); });

    // on a phone the list lies over the song; a tap beside it shuts it
    const shade = narrow() && GR.ui.bookList ? h ('div', { class: 'bk-shade', onclick: toggleList }) : null;
    root.classList.toggle ('list-shut', ! GR.ui.bookList);
    root.append (list, shade, h ('div', { class: 'bk-main' }, bar, el));
    GR.onLive = onLive;
    paintScrollButton();
};

// leaving the Book screen brings the rig's bars back
const go = GR.go;
GR.go = (tab, home) => { if (tab !== 'book') document.documentElement.classList.remove ('book-full'); return go (tab, home); };
})();
