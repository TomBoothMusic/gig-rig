/* The remote screen's demo: a pretend rig kept inside the page (docs/remote.md, "The demo").
 *
 * It answers the same questions as the real rig (state, live, command) from a copy of a real
 * state captured from the app (remote/demo-data.js, made by tools/remote_demo.py), so the demo
 * shows Tom's real songs, sounds and mixer and cannot fall out of step with the real page.
 *
 * The looper here is a simple stand-in, NOT the rig's looper: it follows the switches closely
 * enough to try a layout (first loop sets the bar, a new track waits for the bar, one recording
 * at a time, holds and double presses, links, banks), with pretend loops and made-up meters.
 * Timing questions are answered by the real looper and its self-test, never by this.
 */
'use strict';

GR.makeDemoRig = (data) =>
{
    const copy = GR.copy;
    const now = () => performance.now();
    const rig = { changed: true, state: null };
    let lo, perSong, commands = 0, bm, tuner, pages, expd, byeUntil = 0;

    // Track states, as in the rig: 0 empty, 1 armed, 2 recording, 3 closing, 4 playing, 5 overdubbing, 6 stopping, 7 stopped
    const freshLooper = () => ({ bank: 0, cur: 0, rec: -1, bar: 0, t0: 0, tracks: Array.from ({ length: 6 }, () => ({ s: 0, a: false, d: false, u: false, len: 0, start: 0, at: 0, next: 4, last: 0, downAt: 0, hold: 0 })) });

    /** A song captured before 2 Dec 2026 lists the RC-600's 11 switches: the board's own seven (src/Pedal.h) are added. */
    const allSwitches = (list) =>
    {
        const boardOwn = ['SW 8 Tuner', 'SW 9 Tap', 'FX B', 'FX C', 'FX D', 'FX E', 'PAGE'];
        while (list.length < 18) list.push ({ name: boardOwn[list.length - 11], effects: '' });
        return list;
    };

    // ---------------------------------------------------------------- the pretend songbook (19 Dec 2026, docs/songbook.md)
    // Made-up songs with made-up words (the demo is public: never one of Tom's own charts). The real rig reads the chords,
    // moves them and keeps the scroll's clock in src/ChordBook.*; this is a stand-in close enough to try the screen.
    let sbk = null;
    const bkNotes = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'];
    const bkAt = (n) => ({ 'C': 0, 'B#': 0, 'C#': 1, 'Db': 1, 'D': 2, 'D#': 3, 'Eb': 3, 'E': 4, 'Fb': 4, 'F': 5, 'E#': 5, 'F#': 6, 'Gb': 6, 'G': 7, 'G#': 8, 'Ab': 8, 'A': 9, 'A#': 10, 'Bb': 10, 'B': 11, 'Cb': 11 })[n];
    const bkMove = (chord, by) => by % 12 === 0 ? chord : chord.replace (/[A-G][#b]?/g, (n) => bkAt (n) === undefined ? n : bkNotes[(bkAt (n) + by + 120) % 12]);
    const bkKey = (key, by) => key ? bkMove (key, by) : '';

    const bkLines = (text, by) =>
    {
        let chorus = false;
        return text.split ('\n').map ((raw) =>
        {
            const line = raw.replace (/\s+$/, '');
            const dir = line.match (/^\{\s*([a-z_]+)\s*:?\s*(.*?)\s*\}$/i);
            if (dir)
            {
                const name = dir[1].toLowerCase();
                if (name === 'soc' || name === 'start_of_chorus') { chorus = true; return dir[2] ? { k: 'h', text: dir[2] } : null; }
                if (name === 'eoc' || name === 'end_of_chorus') { chorus = false; return null; }
                return name === 'c' || name === 'comment' ? { k: 'h', text: dir[2] } : null;
            }
            const head = line.match (/^\[([^\]]+)\]$/) || line.match (/^([A-Za-z][A-Za-z0-9 -]*):$/);
            if (head && ! /^[A-G][#b]?(m|maj|sus|dim|add|\d|\/|$)/.test (head[1])) return { k: 'h', text: head[1] };
            if (! line.trim()) return { k: 'b' };
            const parts = [];
            let rest = line, chord = '';
            for (;;)
            {
                const open = rest.indexOf ('['), shut = rest.indexOf (']', open);
                if (open < 0 || shut < 0) break;
                if (open > 0 || chord) parts.push ([chord, rest.slice (0, open)]);
                chord = bkMove (rest.slice (open + 1, shut), by);
                rest = rest.slice (shut + 1);
            }
            parts.push ([chord, rest]);
            const o = { k: 'l', parts };
            if (chorus) o.c = true;
            return o;
        }).filter ((x) => x);
    };

    const bkBody = (key, a, b, c) => ['{c: Intro}', '[1] [4] [1] [5]', '', '{c: Verse 1}',
        '[1]' + a + ' in the [5]morning light', 'The [6m]kettle sings, the [4]day is bright', '[1]Boots beside the [5]kitchen door', '[4]One more mile and [5]then one [1]more', '',
        '{soc: Chorus}', '[4]Oh, ' + b + ', [1]carry me home', '[5]Down the gravel [6m]road I\u2019ve known', '[4]Hold the note and [1]let it ring', '[5]This is the one we all can [1]sing', '{eoc}', '',
        '{c: Verse 2}', '[1]Rain came through at [5]half past three', 'It [6m]washed the dust from the [4]apple tree', '[1]' + c + ' on the [5]radio', '[4]Turn it up and [5]off we [1]go', '',
        '{soc: Chorus}', '[4]Oh, ' + b + ', [1]carry me home', '[5]Down the gravel [6m]road I\u2019ve known', '[4]Hold the note and [1]let it ring', '[5]This is the one we all can [1]sing', '{eoc}', '',
        '{c: Bridge}', '[6m]Slow it down, [4]let it breathe', '[1]Count the stars be[5]tween the leaves', '[6m]Every road [4]bends around', '[5]To the place where we are found', '',
        '{c: Verse 3}', '[1]Sun goes down on the [5]western hill', 'The [6m]band packs up, the [4]room is still', '[1]One last chord for the [5]folks who stayed', '[4]Thank you all, that\u2019s [5]how it\u2019s [1]played', '',
        '{soc: Chorus}', '[4]Oh, ' + b + ', [1]carry me home', '[5]Down the gravel [6m]road I\u2019ve known', '[4]Hold the note and [1]let it ring', '[5]This is the one we all can [1]sing', '{eoc}', '',
        '{c: Outro}', '[1] [4] [1] [5] [1]'].join ('\n')
        .replace (/\[([1-6])(m?)\]/g, (m0, n, minor) => '[' + bkNotes[(bkAt (key) + [0, 0, 2, 4, 5, 7, 9][Number (n)]) % 12] + minor + ']');

    const bookReset = () =>
    {
        const made = [['Paddock Gate', 'The Check Band', 'G', 215, 11], ['Tin Roof Rain', 'The Check Band', 'A', 0, 0], ['Zinc Sky Tonight', 'Marlow Reed', 'D', 248, 12],
            ['Apple Tree Radio', 'Marlow Reed', 'C', 0, 0], ['Gravel Road Home', 'Juniper Lane', 'E', 232, 14], ['Half Past Three', 'Juniper Lane', 'G', 0, 0],
            ['Kettle Song', 'The Lantern Club', 'A', 198, 0], ['Western Hill', 'The Lantern Club', 'D', 0, 16], ['Boots By The Door', 'Odd Sock Parade', 'C', 205, 0],
            ['Count The Stars', 'Odd Sock Parade', 'F', 0, 0], ['Last Chord', 'Harbour Lights Trio', 'G', 221, 0], ['Let It Ring', 'Harbour Lights Trio', 'E', 0, 18],
            ['Morning Light', 'Sally Fenn', 'D', 240, 0], ['One More Mile', 'Sally Fenn', 'A', 0, 0], ['Room Is Still', 'Copper Kite', 'C', 262, 0],
            ['Slow It Down', 'Copper Kite', 'G', 0, 20], ['The Folks Who Stayed', 'Northbound Mail', 'F', 0, 0], ['Turn It Up', 'Northbound Mail', 'E', 187, 0]];
        const words = ['Coffee', 'Sunday', 'Summer', 'River', 'Lantern', 'Harbour'];
        const songs = made.map ((m, i) => ({ id: m[0] + ' - ' + m[1], title: m[0], artist: m[1], key: m[2], transpose: i === 0 ? 2 : 0, capo: i === 0 ? 2 : 0, seconds: m[3], zoom: 100, pause: -1, tempo: 0,
            program: m[4], song: '', folders: i % 3 === 0 ? ['Solo', 'Duo'] : i % 3 === 1 ? ['Solo'] : ['Duo'],
            text: bkBody (m[2], 'Woke up early', words[i % 6].toLowerCase() + ' wind', words[(i + 2) % 6] + ' songs') }));
        sbk = { songs, folders: ['Solo', 'Duo'], sets: [{ name: 'Hall Friday', date: '2026-12-20', ids: [0, 4, 2, 7, 10, 12, 15, 1].map ((i) => songs[i].id), keys: { [songs[4].id]: { t: 10 } } },
                                                        { name: 'Winery Sunday', date: '2026-12-28', ids: [6, 3, 9, 11, 13].map ((i) => songs[i].id), keys: {} }],
               list: 'all', listName: '', cur: songs[0].id, pause: 10, usual: 210, start: 'pick', sounds: true, v: 1, run: false, at: 0, pd: 0, pu: 0, found: [], foundFor: '', note: '' };
        bookState();
    };

    const bkSong = (id) => sbk.songs.find ((x) => x.id === id);
    const bkIds = () => sbk.list === 'folder' ? sbk.songs.filter ((x) => x.folders.includes (sbk.listName)).map ((x) => x.id)
                      : sbk.list === 'set' ? ((sbk.sets.find ((x) => x.name === sbk.listName) || { ids: [] }).ids.filter (bkSong)) : sbk.songs.map ((x) => x.id);

    // a song's own key in the setlist that is open (the rig's ChordBook::applySetKey)
    const bkOpenSet = (id) => { const s2 = sbk.list === 'set' ? sbk.sets.find ((y) => y.name === sbk.listName) : null; return s2 && s2.ids.includes (id) ? s2 : null; };

    const bookState = () =>
    {
        sbk.songs.sort ((a, b) => a.title.localeCompare (b.title));
        rig.state.book = { can: true, songs: sbk.songs.map ((x) => ({ id: x.id, t: x.title, a: x.artist, k: bkKey (x.key, x.transpose), d: x.seconds, f: x.folders.slice() })),
            folders: sbk.folders.slice(), sets: copy (sbk.sets), list: sbk.list, listName: sbk.listName, ids: bkIds(), cur: sbk.cur, pause: sbk.pause, usual: sbk.usual, start: sbk.start, sounds: sbk.sounds,
            found: copy (sbk.found), foundFor: sbk.foundFor, waiting: sbk.waiting ? sbk.waiting.title + ' - ' + sbk.waiting.artist : undefined, rigSongs: rig.state.songs.map ((x) => x.name) };
        ++sbk.v;
        touch();
    };

    const bookLive = () =>
    {
        const x = bkSong (sbk.cur), wait = x && x.pause >= 0 ? x.pause : sbk.pause;
        return { id: sbk.cur, v: sbk.v, run: sbk.run, t: sbk.run ? (now() - sbk.at) / 1000 - wait : 0, pd: sbk.pd, pu: sbk.pu, busy: false, note: sbk.note, waiting: sbk.waiting ? sbk.waiting.title + ' - ' + sbk.waiting.artist : undefined };
    };

    const bookPick = (id) =>
    {
        if (! bkSong (id)) return fail ('That song is not in the songbook any more.');
        sbk.cur = id;
        sbk.run = sbk.run || sbk.start === 'pick';
        sbk.at = now();
        bookState();
        return ok();
    };

    const bookCommand = (c) =>
    {
        const op = c.op, x = bkSong (c.id || sbk.cur);

        switch (op)
        {
            case 'book.pick':   return bookPick (c.id);
            case 'book.step':
            {
                const ids = bkIds(), i = ids.indexOf (sbk.cur), j = i < 0 ? 0 : i + (Number (c.by) < 0 ? -1 : 1);
                return j < 0 || j >= ids.length ? ok ('That is the end of the list.') : bookPick (ids[j]);
            }
            case 'book.list':
                sbk.list = c.kind === 'folder' && sbk.folders.includes (c.name) ? 'folder' : c.kind === 'set' && sbk.sets.some ((s2) => s2.name === c.name) ? 'set' : 'all';
                sbk.listName = sbk.list === 'all' ? '' : c.name;
                bookState();
                return ok();
            case 'book.get':
            {
                if (c.waiting)
                {
                    if (! sbk.waiting) return fail ('There is no fetched song waiting.');
                    const answer = ok();
                    answer.chart = Object.assign (copy (sbk.waiting), { sounds: sbk.waiting.key, shapes: sbk.waiting.key, capo: 0, lines: bkLines (sbk.waiting.text, 0) });
                    return answer;
                }
                if (! x) return fail ('That song is not in the songbook any more.');
                const inSet = bkOpenSet (x.id), own = (inSet && inSet.keys && inSet.keys[x.id]) || {};
                const transpose = own.t !== undefined ? own.t : x.transpose, capo = own.c !== undefined ? own.c : x.capo;
                const by = transpose - capo;
                const answer = ok();
                answer.chart = Object.assign (copy (x), { transpose, capo, inSet: inSet ? inSet.name : '', setKey: own.t !== undefined || own.c !== undefined, ownTranspose: x.transpose, ownCapo: x.capo,
                                                         sounds: bkKey (x.key, transpose), shapes: bkKey (x.key, by), lines: bkLines (x.text, by), v: sbk.v,
                                                         loads: x.song || (x.program ? (rig.state.songs.find ((y) => y.program === x.program) || { name: '' }).name : '') });
                return answer;
            }
            case 'book.save':
            {
                let t = c.id ? bkSong (c.id) : null;
                if (c.id && ! t) return fail ('That song is not in the songbook any more.');
                if (! t)
                {
                    if (! String (c.title || '').trim()) return fail ('Give the song a title first.');
                    t = { id: '', title: '', artist: '', key: '', transpose: 0, capo: 0, seconds: 0, zoom: 100, pause: -1, tempo: 0, program: 0, song: '', folders: sbk.list === 'folder' ? [sbk.listName] : [], text: '' };
                    sbk.songs.push (t);
                }
                const was = t.id;
                ['title', 'artist', 'key', 'text', 'song'].forEach ((k) => { if (typeof c[k] === 'string') t[k] = k === 'text' ? c[k] : c[k].trim(); });
                ['transpose', 'capo', 'zoom', 'pause', 'program'].forEach ((k) => { if (c[k] !== undefined) t[k] = Math.round (Number (c[k]) || 0); });
                if (c.seconds !== undefined) { const m = String (c.seconds).match (/^(\d+):(\d{1,2})$/); t.seconds = m ? Number (m[1]) * 60 + Number (m[2]) : Math.round (Number (c.seconds) || 0); }
                t.id = t.title + (t.artist ? ' - ' + t.artist : '');
                if (was && was !== t.id) sbk.sets.forEach ((s2) => { s2.ids = s2.ids.map ((id) => id === was ? t.id : id); });
                if (! was || sbk.cur === was) sbk.cur = t.id;
                bookState();
                const answer = ok();
                answer.book = { id: t.id };
                return answer;
            }
            case 'book.setKey':
            {
                const s2 = x ? bkOpenSet (x.id) : null;
                if (! s2) return fail ('Open a setlist with this song in it first.');
                s2.keys = s2.keys || {};
                const k = s2.keys[x.id] = c.own ? {} : Object.assign ({}, s2.keys[x.id]);
                if (! c.own && c.transpose !== undefined) k.t = ((Math.round (Number (c.transpose) || 0) % 12) + 12) % 12;
                if (! c.own && c.capo !== undefined) k.c = Math.min (11, Math.max (0, Math.round (Number (c.capo) || 0)));
                bookState();
                return ok();
            }
            case 'book.remove':
                if (! x) return fail ('That song is not in the songbook any more.');
                sbk.songs = sbk.songs.filter ((y) => y !== x);
                sbk.sets.forEach ((s2) => { s2.ids = s2.ids.filter ((id) => id !== x.id); });
                if (sbk.cur === x.id) sbk.cur = '';
                bookState();
                return ok ('Moved to the Deleted folder.');
            case 'book.folder':
            {
                const name = String (c.name || '').trim(), to = String (c.to || '').trim();
                if (c.do === 'add') { if (! name) return fail ('Give the folder a name.'); if (! sbk.folders.includes (name)) sbk.folders.push (name); }
                else if (c.do === 'rename') { if (! to) return fail ('Give the folder a name.'); sbk.folders = sbk.folders.map ((f) => f === name ? to : f); sbk.songs.forEach ((y) => { y.folders = y.folders.map ((f) => f === name ? to : f); }); if (sbk.listName === name) sbk.listName = to; }
                else if (c.do === 'remove') { sbk.folders = sbk.folders.filter ((f) => f !== name); sbk.songs.forEach ((y) => { y.folders = y.folders.filter ((f) => f !== name); }); if (sbk.list === 'folder' && sbk.listName === name) { sbk.list = 'all'; sbk.listName = ''; } }
                else if (c.do === 'put') { if (! x) return fail ('That song is not in the songbook any more.'); x.folders = x.folders.filter ((f) => f !== name); if (c.on) x.folders.push (name); }
                else return fail ('The songbook\u2019s folders have no "' + c.do + '".');
                bookState();
                return ok();
            }
            case 'book.set':
            {
                const name = String (c.name || '').trim();
                if (! name) return fail ('Name the setlist first.');
                if (c.do === 'save') { const old = sbk.sets.find ((s2) => s2.name === (c.was || name)); sbk.sets = sbk.sets.filter ((s2) => s2.name !== name && s2.name !== c.was); sbk.sets.push ({ name, date: String (c.date || ''), ids: (c.ids || []).filter (bkSong), keys: old && old.keys ? old.keys : {} }); if (sbk.list === 'set' && sbk.listName === c.was) sbk.listName = name; }
                else if (c.do === 'add') { const s2 = sbk.sets.find ((y) => y.name === name); if (! s2 || ! x) return fail ('That setlist is not there any more.'); s2.ids.push (x.id); }
                else if (c.do === 'remove') { sbk.sets = sbk.sets.filter ((s2) => s2.name !== name); if (sbk.list === 'set' && sbk.listName === name) { sbk.list = 'all'; sbk.listName = ''; } }
                else return fail ('The setlists have no "' + c.do + '".');
                bookState();
                return ok();
            }
            case 'book.scroll':
                sbk.run = c.do === 'start' ? true : c.do === 'stop' ? false : ! sbk.run;
                sbk.at = now();
                return ok();
            case 'book.turn':   if (Number (c.by) < 0) ++sbk.pu; else ++sbk.pd; return ok();
            case 'book.opt':
                if (c.key === 'pause') sbk.pause = Math.min (120, Math.max (0, Math.round (Number (c.value) || 0)));
                else if (c.key === 'usual') sbk.usual = Math.min (1200, Math.max (30, Math.round (Number (c.value) || 0)));
                else if (c.key === 'start') sbk.start = c.value === 'pick' ? 'pick' : 'button';
                else if (c.key === 'sounds') sbk.sounds = !! c.value;
                else return fail ('The songbook has no "' + c.key + '".');
                bookState();
                return ok();
            case 'book.search':
            {
                const w = String (c.words || '').trim();
                if (! w) return fail ('Type a song\u2019s name first.');
                sbk.foundFor = w;
                sbk.found = [[1, 1482, 4.8], [2, 311, 4.6], [3, 57, 4.1], [4, 9, 3.2]].map (([v, n, r]) => ({ t: w.replace (/\b\w/g, (ch) => ch.toUpperCase()), a: 'A pretend band', v, n, r, u: 'https://tabs.ultimate-guitar.com/tab/pretend/' + v }));
                sbk.note = 'Found ' + sbk.found.length + ' (pretend ones: the demo is not on the internet).';
                bookState();
                return ok();
            }
            case 'book.fetch':
            {
                if (! /^https:\/\/(tabs|www)\.ultimate-guitar\.com\//.test (String (c.url || ''))) return fail ('That is not an Ultimate Guitar address.');
                const title = (sbk.foundFor || 'A fetched song').replace (/\b\w/g, (ch) => ch.toUpperCase());
                sbk.waiting = { title, artist: 'A pretend band', key: 'G', text: bkBody ('G', 'Found it online', 'pretend wind', 'Borrowed songs') };
                sbk.note = 'Fetched "' + title + '": keep it or discard it (a pretend song: the demo is not on the internet).';
                bookState();
                return ok();
            }
            case 'book.keep':
            {
                if (! sbk.waiting) return fail ('There is no fetched song waiting.');
                const w = sbk.waiting;
                sbk.waiting = null;
                const made = bookCommand ({ op: 'book.save', id: '', title: w.title, artist: w.artist, key: w.key, text: w.text });
                sbk.note = made.ok ? 'Added "' + w.title + '".' : made.error;
                bookState();
                return made;
            }
            case 'book.drop':
                if (sbk.waiting) sbk.note = 'Not kept: ' + sbk.waiting.title + '.';
                sbk.waiting = null;
                bookState();
                return ok();
            case 'book.upload': return Number (c.part) === Number (c.of) - 1 ? ok ('The demo has no drive to keep a backup\u2019s songs on. On the rig this brings in every song, folder and setlist.') : ok();
            case 'book.own':
                if (! x) return fail ('That song is not in the songbook any more.');
                x.song = x.title;
                bookState();
                return ok ('"' + x.title + '" has a rig song of its own now (pretend: the demo keeps no files).');
            default: return fail ('The songbook has no order "' + op + '".');
        }
    };

    rig.reset = () =>
    {
        rig.state = copy (data.state);
        // The pretend rig is the finished one (7 Dec 2026): its output sockets are Out 1, Out 2, Out 3, Out 4 and the two in-ear
        // sockets; the main mix starts on the first two, the monitors are wedges on Out 3 and Out 4, and In-ears 1 and 2 are
        // always on (Mixer::setMainLocked; the app the data came from had no interface open).
        if (rig.state.mixer && rig.state.mixer.outputs)
        {
            const outs = rig.state.mixer.outputs;
            rig.state.mixer.outSockets = ['Out 1', 'Out 2', 'Out 3', 'Out 4', 'IEM 1 L', 'IEM 1 R', 'IEM 2 L', 'IEM 2 R'];
            rig.state.mixer.rigSockets = true;
            Object.assign (outs[0], { locked: false, socket: 1, pair: true, connected: true });
            [1, 2].forEach ((o) => { if (outs[o]) Object.assign (outs[o], { socket: 2 + o, pair: false, mono: true, connected: true, inEars: false, hasEars: true, ears: 0, knobEars: false, knobTo: o, follow: false }); });
            [3, 4].forEach ((o) => { if (outs[o]) Object.assign (outs[o], { ears: 0 }); if (outs[o] && outs[o].socket > 0 && (outs[o].socket < 3 || outs[o].socket > 4)) Object.assign (outs[o], { socket: 0, connected: false }); });
            [5, 6].forEach ((o) => { if (outs[o]) Object.assign (outs[o], { name: 'In-ears ' + (o - 4), kind: 'In-ears ' + (o - 4), ears: o - 4, isFill: false, locked: true,
                                                                             socket: 5 + 2 * (o - 5), pair: true, mono: false, connected: true, follow: false, inEars: false }); });
        }
        rig.state.demo = true;
        rig.state.build = 'the demo (a copy of ' + data.state.build + ')';
        rig.state.rig = { open: true, device: 'Pretend audio (the demo)', rate: 96000, buffer: 64, pedal: false, locked: false, warnings: [] };
        // Data captured before 2 Dec 2026 knows the RC-600's 11 switches only: add the board's own seven (src/Pedal.h) and the 12 rows.
        rig.state.switches = allSwitches (rig.state.switches);
        rig.state.maxSwitchRows = Math.max (rig.state.maxSwitchRows || 0, 24);      // 24 rows since 3 Dec 2026 (EffectsRack::numPedalAssigns)
        rig.state.looperOff = !! (rig.state.songs[rig.state.current] || {}).noLooper;
        if (rig.state.board === undefined) rig.state.board = false;
        otherSources();
        perSong = copy (data.songs);
        lo = freshLooper();
        // The demo has no files, so it pretends three mixes are in the break music folder.
        rig.state.breakMusic.mixes = ['Dinner jazz', 'Sunset chill', 'Dance floor warm-up'];
        rig.state.breakMusic.mix = '';
        bm = { playing: false, up: false, fade: 0, at: now(), pos: 0, knobOnBreak: false, venueAt: -1, faded: 0 };
        // The Venue page (4 Dec 2026): the demo's venues are the captured names, the first of them left changed last time.
        rig.state.mixer.venueInfo = rig.state.mixer.venues.map ((name, i) => ({ name, saved: '28 Nov 2026', last: i === 0 ? '3 Dec 2026' : '', hasLast: i === 0 }));
        // Channel names (4 Dec 2026): in the demo every channel starts with its act's name and no song name.
        rig.state.mixer.channels.forEach ((ch) => { ch.actName = ch.name; ch.nameSong = false; });
        tuner = { on: false, since: 0 };
        // Data captured before 3 Dec 2026 has no page turner: off, as a fresh install is.
        if (! rig.state.pages) rig.state.pages = { on: false, output: '', outputs: [], kind: 'cc', channel: 16, first: 102, songs: 'automatic',
                                                   messages: 'control changes 102 to 105 on channel 16 (page down, page up, next song, previous song)' };
        pages = { mode: 1, last: '' };
        // The expression pedal (18 Dec 2026): the demo pretends one is plugged in and not yet learned; once learned it rocks by itself.
        rig.state.exp = { there: true, set: false, toeSwitch: false };
        bookReset();
        rig.state.rig.canOff = true;
        expd = { learning: false, since: 0 };
        // Data captured before 28 Nov 2026 has no silence choice: the guitars, known by their names, as on the rig.
        const tu = rig.state.tuner;
        if (! tu.silence) tu.silence = tu.mutes === false ? 'nothing' : 'guitars';
        if (tu.fullScreen === undefined) tu.fullScreen = true;
        if (tu.monitors === undefined) tu.monitors = true;
        tuner.byHand = {};
        tunerChannels();
        // The demo has no drive, so it pretends three recordings are on the rig and a USB stick is plugged in.
        rig.state.recordings = { free: 212, drives: [{ name: 'USB STICK', free: 58 }], list: [
            { name: '2026-11-27 20-04-12', files: 13, min: 47.5, gb: 4.4, kept: false, copied: false, check: 5, pre: true, masters: 1, tuned: 0,
              masterList: [{ file: 'Master 2026-11-28 10-12-40 (95 to 312 s).wav', client: '' }] },
            { name: '2026-11-21 19-31-40', files: 12, min: 132.0, gb: 10.8, kept: false, copied: true, check: 5, pre: false, masters: 0, masterList: [] },
            { name: '2026-11-20 16-02-05', files: 7, min: 6.2, gb: 0.3, kept: true, copied: true, check: 5, pre: false, masters: 0, masterList: [] }] };
        vsc = { on: false, name: '', since: 0, len: 0, from: 0, paused: false, at: 0, repeat: false, songs: [] };
        mp = { on: false, said: '', file: '' };
        cc = { on: false, since: 0, rec: '', master: '', name: '', result: '', file: '' };
        usb = { on: false, since: 0, names: [], result: '', ms: 6000 };
        // The safety net (docs/backup.md): the pretend USB stick holds two backups; the demo copies nothing.
        rig.state.backup = { pending: '', atStart: '', places: [
            { name: 'USB STICK', free: 58, usb: true, list: [
                { name: '2026-11-30 17-12-40', files: 214, mb: 41.6, made: '30 Nov 2026 at 17:12', build: 'build-217' },
                { name: '2026-11-24 22-40-03', files: 160, mb: 39.2, made: '24 Nov 2026 at 22:40', build: 'build-80' }] },
            { name: 'This computer', free: 212, usb: false, list: [] }] };
        rig.state.notes = rig.state.notes || '';
        bk = { on: false, since: 0, ms: 4000, kind: '', place: '', name: '', result: '' };
        recFiles();     // the list of files a recording would write, worked out for the demo's own mixer
        // The app carries Tom's electric starters built in (30 Nov 2026); data captured before then has none in its lists.
        const builtIn = ['Electric Base 1'].concat (rig.state.fxDrives || []);
        [rig.state.effects].concat (perSong.map ((p) => p.effects).filter (Boolean)).forEach ((e) =>
            builtIn.forEach ((n) => { if (! e.presets.includes (n)) { e.presets.push (n); e.presets.sort(); } }));
        fxSwitchesFor (rig.state.current);
        // The demo cannot read presets, so it takes every captured chain as matching its presets until it is rearranged.
        [rig.state.effects].concat (perSong.map ((p) => p.effects).filter (Boolean)).forEach ((e) => e.chains.forEach ((ch) => { ch.matches = true; }));
        rig.changed = true;
    };

    // ---- the effects' switch rows (the Effects screen's Switches page). The captured data says what each switch
    // does in words (the Looper tab's "Effects:" line), so the demo reads the rows back out of those words.
    const actionWords = [['A/B', 0], ['chain on/off', 1], ['tap tempo', 2], ['whammy bend while held', 3], ['test take', 4], ['delay throw while held', 5],
                         ['wah sweep while held', 6], ['next amp sound', 7], ['amp vibrato on/off', 96], ['harmony while held', 8], ['toe switch', 9], ['pedal toe down while held', 90]];
    function fxSwitchesFor (index)
    {
        const s = rig.state, p = perSong[index] || {};
        if (p.fxSwitches) { s.fxSwitches = copy (p.fxSwitches); return; }
        const rows = [];
        (p.switches || s.switches || []).forEach ((x, sw) => String (x.effects || '').split (' + ').filter (Boolean).forEach ((w) =>
        {
            const m = /^chain (\d+) (.*)$/.exec (w), what = m ? m[2] : w, chain = m ? Number (m[1]) - 1 : 0;
            const slot = /^slot (\d+)/.exec (what);
            const known = actionWords.find ((a) => what.startsWith (a[0]));
            if (slot) rows.push ({ sw, chain, action: 9 + Number (slot[1]) });
            else if (known) rows.push ({ sw, chain, action: known[1] });
        }));
        while (rows.length < 6) rows.push ({ sw: -1, chain: 0, action: 0 });
        s.fxSwitches = { rows: rows.slice (0, 6), from: rows.some ((r) => r.sw >= 0) ? 'default' : '' };
    }

    // ---- stacking and swapping drive presets: the demo has no preset files, so it makes the drive from the preset's name.
    const driveSlots = (name) =>
    {
        const n = name.toLowerCase(), slot = (type, on) => { const v = {}; ((st().types[type] || {}).params || []).forEach ((p) => { v[p.id] = p.def; }); return { type, on, v }; };
        const main = n.includes ('marshall') ? 'marshall' : n.includes ('fuzz') ? 'fuzz' : n.includes ('screamer') ? 'ts' : 'bd';
        // Tom's rule (30 Nov 2026): the boost starts off, the main drive on. The Klon is the boost; in the Marshall preset the Tube Screamer is.
        return main === 'marshall' ? [slot ('ts', false), slot ('marshall', true)] : [slot ('klon', false), slot (main, true)];
    };
    const isDrive = (type) => (st().fxCatalogue.find ((e) => e.id === type) || {}).group === 'Drive';
    const ampAt = (ch) => { const k = ch.slots.findIndex ((x) => x.type === 'amp'); return k < 0 ? ch.slots.length : k; };

    const st = () => rig.state;
    const looksLikeGuitar = (name) => { const n = name.toLowerCase(); return ! /drum|kick|vocal|mic/.test (n) && /guitar|gtr|electric|acoustic|bass|uke|mandolin|banjo/.test (n); };
    const tunerChannels = () =>
    {
        rig.state.tuner.channels = rig.state.mixer.channels.filter ((c) => c.on && c.name).map ((c) =>
            ({ name: c.name, silent: tuner.byHand[c.name.toLowerCase()] !== undefined ? tuner.byHand[c.name.toLowerCase()] : looksLikeGuitar (c.name) }));
    };
    const lay = () => st().layout;
    const touch = () => { rig.changed = true; };
    const ok = (note) => ({ ok: true, note: note || '' });
    const fail = (error) => ({ ok: false, error });

    // ------------------------------------------------------------ the pretend looper

    const running = () => lo.tracks.some ((t) => t.s === 2 || t.s === 3 || t.s === 4 || t.s === 5 || t.s === 6);
    const nextBar = (t) => lo.bar > 0 ? lo.t0 + Math.ceil ((t - lo.t0) / lo.bar - 0.0001) * lo.bar : t;

    const fire = (src, depth) =>
    {
        if (depth > 3) return;
        lay().links.filter ((l) => l.src === src).forEach ((l) => target (l.tgt, depth + 1));
    };

    const setState = (i, s, depth) =>
    {
        const t = lo.tracks[i], was = t.s;
        t.s = s;
        if ((s === 2 || s === 5) && was !== 2 && was !== 5) fire (i, depth || 0);
        if (s === 4 && was !== 4) fire (6 + i, depth || 0);
    };

    const startRecording = (i, at, depth) =>
    {
        const t = lo.tracks[i];
        t.start = at; t.a = false; t.d = false; t.u = false; lo.rec = i;
        setState (i, 2, depth);
    };

    const closeRecording = (i, at, depth) =>
    {
        const t = lo.tracks[i];
        let len = at - t.start;

        if (lo.bar <= 0)
        {
            // The first loop sets the bar: guess how many bars it was from the song's tempo, or from a tempo people play at.
            const beats = lay().beats || 4, bpm = lay().tempo >= 30 ? lay().tempo : 0;
            let bars = 1;
            if (bpm > 0) bars = Math.max (1, Math.round (len * bpm / (beats * 60000)));
            else while (beats * 60000 * bars / len < 70 && bars < 64) bars *= 2;
            lo.bar = len / bars;
            lo.t0 = t.start;
        }
        else
            len = Math.max (1, Math.round (len / lo.bar)) * lo.bar;

        t.len = len; t.a = true;
        setState (i, lay().recThenPlay ? 4 : 5, depth);
        if (t.s === 5) t.d = true;
    };

    const finishOthers = (i, at, depth) => lo.tracks.forEach ((t, k) => { if (k !== i && (t.s === 2 || t.s === 1)) { if (t.s === 1) t.s = 0; else closeRecording (k, at, depth); } if (k !== i && t.s === 5) setState (k, 4, depth); });

    const act = (i, kind, depth) =>
    {
        const t = lo.tracks[i], at = now(), L = lay().tracks[i];
        lo.cur = i;

        if (kind === 'recPlay')
        {
            if (t.s === 0)
            {
                if (! L.inputs) return;
                finishOthers (i, at, depth);
                if (lo.bar > 0 && lay().quantise && running()) { t.s = 1; t.at = nextBar (at); }
                else startRecording (i, at, depth);
            }
            else if (t.s === 1)     t.s = 0;
            else if (t.s === 2)     { if (lo.bar > 0) { t.s = 3; t.at = t.start + Math.max (1, Math.round ((at - t.start) / lo.bar)) * lo.bar; if (t.at <= at) closeRecording (i, t.at, depth); } else closeRecording (i, at, depth); }
            else if (t.s === 4)     { finishOthers (i, at, depth); t.d = true; t.u = false; lo.rec = i; setState (i, 5, depth); }
            else if (t.s === 5)     setState (i, 4, depth);
            else if (t.s === 7 || t.s === 6) { if (t.s === 7) t.start = L.ret === 0 && lo.bar > 0 ? t.start : nextBar (at) - (lo.bar > 0 ? lo.bar : 0); setState (i, 4, depth); }
        }
        else if (kind === 'playStop')
        {
            if (t.s === 4 || t.s === 5)             stop (i, at);
            else if (t.s === 2)                     { closeRecording (i, at, depth); }
            else if (t.s === 7 || t.s === 6)        { if (L.ret !== 0) t.start = at; setState (i, 4, depth); }
        }
        else if (kind === 'stop')       { if (t.s === 2) closeRecording (i, at, depth); if (t.s === 1) t.s = 0; else if (t.s !== 0) stop (i, at); }
        else if (kind === 'clear')      { Object.assign (t, { s: 0, a: false, d: false, u: false, len: 0 }); if (! lo.tracks.some ((x) => x.a || x.s !== 0)) { lo.bar = 0; } }
        else if (kind === 'undo')
        {
            // As Looper::undo: a take being recorded is thrown away; an overdub is undone or redone; a track holding
            // only its first recording is emptied (Tom, 23 Nov 2026), so it shows blue and the next press records afresh.
            if (t.s === 1 || t.s === 2 || t.s === 3) { act (i, 'clear', depth); return; }
            if (t.s === 5) t.s = 4;
            if (t.d)        t.u = ! t.u;
            else if (t.a)   act (i, 'clear', depth);
        }
        else if (kind === 'undoOrClear') { if (t.s === 7) act (i, 'clear', depth); else act (i, 'undo', depth); }
    };

    const stop = (i, at) =>
    {
        const t = lo.tracks[i];
        if (! t.a) { t.s = 0; return; }
        if (lay().tracks[i].stop === 2 && t.len > 0) { t.s = 6; t.at = t.start + Math.ceil ((at - t.start) / t.len) * t.len; }
        else t.s = 7;
    };

    const allStartStop = (depth) =>
    {
        const at = now();

        if (running())
            lo.tracks.forEach ((t, i) => { if (t.s === 2) closeRecording (i, at, depth); if (t.s === 1) t.s = 0; if (t.s === 4 || t.s === 5 || t.s === 6) t.s = 7; });
        else
            lo.tracks.forEach ((t, i) => { if (t.s === 7) { t.start = at; setState (i, 4, depth); } });

        if (lo.bar > 0 && running()) lo.t0 = at;
    };

    const clearAll = () => { const bank = lo.bank; lo = freshLooper(); lo.bank = bank; };

    const kindNames = { 0: 'recPlay', 1: 'playStop', 2: 'stop', 3: 'clear', 5: 'undo' };

    function target (tgt, depth)
    {
        if (tgt === 80) return allStartStop (depth);
        const current = tgt >= 66 && tgt < 77;
        const kind = kindNames[current ? tgt - 66 : tgt % 11];
        const track = current ? (kind === 'undo' && lo.rec >= 0 ? lo.rec : lo.cur) : Math.floor (tgt / 11);     // undo acts on the last thing recorded, as the Looper
        if (kind && track >= 0 && track < 6) act (track, kind, depth);
    }

    // What each function does on a press, a hold (2 seconds) and a second press soon after the first.
    const plans = {
        'record play': ['recPlay'], 'record play, hold undo': ['recPlay', 'undo'], 'record play, hold undo, double stop': ['recPlay', 'undo', 'stop'],
        'record play, hold undo or clear, double stop': ['recPlay', 'undoOrClear', 'stop'],
        'play stop': ['playStop'], 'play stop, hold undo': ['playStop', 'undo'], 'play stop, hold undo or clear': ['playStop', 'undoOrClear'],
        'stop': ['stop'], 'stop, hold clear': ['stop', 'clear'], 'stop, double clear': ['stop', null, 'clear'], 'clear': ['clear'], 'undo redo': ['undo'],
        'all start stop': ['all'], 'all start stop, hold clear all': ['all', 'clearAll'], 'all start stop, double clear all': ['all', null, 'clearAll'], 'clear all': ['clearAll'], 'bank': ['bank'],
    };

    const press = { timers: {}, last: {} };

    const run = (what, track) =>
    {
        if (what === 'all')             allStartStop (0);
        else if (what === 'clearAll')   clearAll();
        else if (what === 'bank')       lo.bank = 1 - lo.bank;
        else if (what)                  act (track, what, 0);
    };

    // A hold's undo acts only on a track that was running when the switch went down; a hold's "undo or clear" clears a
    // stopped one (Looper's hold, p.stateBefore): a hold on a stopped or empty track's rec/play switch undoes nothing.
    const runHold = (what, track, before) =>
    {
        const running = before === 2 || before === 3 || before === 4 || before === 5 || before === 6;
        if (what === 'undo')                { if (running) act (track, 'undo', 0); }
        else if (what === 'undoOrClear')    { if (before === 7) act (track, 'clear', 0); else if (running) act (track, 'undo', 0); }
        else run (what, track);
    };

    const startedPlaying = (kind) =>
    {
        if (st().breakMusic[kind] && bm.playing && bm.up) { breakStep(); bm.up = false; bm.faded++; bm.knobOnBreak = false; }
    };

    const feet = { down: new Set(), presses: Array (18).fill (0), taken: Array (18).fill (false), pickUntil: 0 };     // what the rig's live "feet" says (a finger on a pad is a foot)

    const tapped = { last: -1e9, gaps: [], bpm: 0 };
    let fxMatch = null;             // a drive's Match being pretended (fx.match): { c, i, since }
    let bassPlaying = false;        // the BASS switch (SW 7): the demo plays no sound, it only remembers
    const pedal = (sw, down) =>
    {
        if (sw >= 0 && sw < 18) { if (down) { if (! feet.down.has (sw)) feet.presses[sw]++; feet.down.add (sw); } else feet.down.delete (sw); }
        // A Switches page is open: the foot only picks the switch (src/Pedal.h, SwitchPicking), and its release stays here too.
        if (sw >= 0 && sw < 18 && (down ? (feet.taken[sw] = feet.pickUntil > now()) : feet.taken[sw])) { if (! down) feet.taken[sw] = false; return; }
        clearTimeout (press.timers[sw]);
        if (! down) return;
        if (sw === 9 && s.bass && s.bass.on) { bassPlaying = ! bassPlaying; return; }     // SW 7, the BASS switch
        startedPlaying ('onSwitch');

        // The board's Tap switch, as EffectsRack::tap: two taps set a tempo, up to three gaps are averaged, more than two seconds starts again.
        if (sw === 12 && ! ((st().switches[12] || {}).effects))
        {
            const t = now(), gap = t - tapped.last;
            if (gap >= 200) { tapped.last = t; if (gap > 2000) tapped.gaps = []; else { tapped.gaps.push (gap); if (tapped.gaps.length > 3) tapped.gaps.shift(); tapped.bpm = 60000 / (tapped.gaps.reduce ((x, y) => x + y, 0) / tapped.gaps.length); } }
        }

        // Looper off for this song (docs/songs.md): the looper hears nothing; the board's SW 8 keeps its own job.
        if (st().looperOff) { if (sw === 11) { tuner.on = ! tuner.on; tuner.since = now(); rig.changed = true; } return; }

        const bank = lo.bank;
        fire (GR.switchSource (bank, sw), 0);
        if (sw === 11) { tuner.on = ! tuner.on; tuner.since = now(); rig.changed = true; }     // the board's SW 8 and SW 9 have their own jobs (MainComponent)
        if (sw >= 9) return;

        const d = GR.describe (lay().banks[bank][sw]);
        if (! d.fn) return;
        const plan = plans[d.fn.words] || [];
        const track = d.track === null ? 0 : d.track < 0 ? (plan[0] === 'undo' && lo.rec >= 0 ? lo.rec : lo.cur) : d.track;
        const t = now(), again = press.last[sw] && t - press.last[sw] < 400, before = lo.tracks[track].s;
        press.last[sw] = t;

        if (again && plan[2]) { run (plan[2], track); press.last[sw] = 0; }
        else run (plan[0], track);

        if (plan[1]) press.timers[sw] = setTimeout (() => runHold (plan[1], track, before), 2000);
    };

    const tick = (t) =>
    {
        lo.tracks.forEach ((tr, i) =>
        {
            const L = lay().tracks[i];
            if (tr.s === 1 && t >= tr.at)               startRecording (i, tr.at, 0);
            if (tr.s === 3 && t >= tr.at)               closeRecording (i, tr.at, 0);
            if (tr.s === 6 && t >= tr.at)               tr.s = 7;
            if (tr.s === 2 && L.bars > 0 && lo.bar > 0 && t >= tr.start + L.bars * lo.bar) closeRecording (i, tr.start + L.bars * lo.bar, 0);
        });
    };

    // ------------------------------------------------------------ the pretend break music, knob and tuner

    function breakStep()
    {
        const t = now(), b = st().breakMusic, dt = (t - bm.at) / 1000;
        bm.at = t;
        if (! bm.playing) { bm.fade = 0; return; }
        bm.pos = (bm.pos + dt) % 3483;
        bm.fade = bm.up ? Math.min (1, bm.fade + dt / Math.max (0.2, b.fadeUp)) : Math.max (0, bm.fade - dt / Math.max (0.2, b.fadeDown));
    }

    const clock = (sec) => Math.floor (sec / 60) + ':' + String (Math.floor (sec % 60)).padStart (2, '0');

    const knobScreen = () =>
    {
        const m = st().mixer, b = st().breakMusic;
        if (bm.knobOnBreak) return 'Break music: ' + (bm.playing ? (bm.up ? 'up' : 'faded down') : 'stopped') + ', level ' + b.level + ' dB. Turn = level, push = up or down, hold = back to the venue.';
        return bm.venueAt >= 0 && m.venues[bm.venueAt] ? 'Venue: push to load "' + m.venues[bm.venueAt] + '".' : 'Venue in use: ' + (m.venue || 'none loaded') + '.';
    };

    const knob = (what) =>
    {
        const m = st().mixer, b = st().breakMusic;

        if (what === 'hold')    { bm.knobOnBreak = ! bm.knobOnBreak; bm.venueAt = -1; return ok (knobScreen()); }
        if (what !== 'left' && what !== 'right' && what !== 'push') return fail ('The knob can go left or right, be pushed or be held.');

        if (bm.knobOnBreak)
        {
            breakStep();
            if (what === 'push')
            {
                if (! bm.playing) { if (! b.mix) return fail ('Choose a mix and press Play first.'); bm.playing = true; bm.up = true; }
                else bm.up = ! bm.up;
            }
            else { b.level = Math.min (b.maxLevel, Math.max (b.minLevel, b.level + (what === 'right' ? 1 : -1))); if (what === 'right' && bm.playing) bm.up = true; }
        }
        else if (what === 'push')   { if (bm.venueAt >= 0 && m.venues[bm.venueAt]) { m.venue = m.venues[bm.venueAt]; m.venueChanged = false; bm.venueAt = -1; } }
        else if (m.venues.length)   bm.venueAt = (Math.max (0, bm.venueAt) + (what === 'right' ? 1 : -1) + (bm.venueAt < 0 ? (what === 'right' ? 0 : 1) : 0) + m.venues.length) % m.venues.length;

        return ok (knobScreen());
    };

    rig.live = () =>
    {
        const t = now();
        tick (t);
        breakStep();
        const beats = lay().beats || 4, beatMs = lo.bar > 0 ? lo.bar / beats : 0;
        const since = beatMs > 0 ? t - lo.t0 : 0;
        const wobble = (seed) => 0.55 + 0.4 * Math.abs (Math.sin (t / 130 + seed * 1.7)) * Math.abs (Math.sin (t / 471 + seed));
        const chPeak = st().mixer.channels.map (() => 0);

        const tracks = lo.tracks.map ((tr, i) =>
        {
            const sounding = (tr.s === 4 || tr.s === 5 || tr.s === 6) && tr.a, taking = tr.s === 2 || tr.s === 3 || tr.s === 5;
            const pk = sounding || taking ? wobble (i) * 0.5 * (lay().tracks[i].level / 100) : 0;

            if (pk > 0)
                st().sources.filter ((src) => lay().tracks[i].inputs & src.bit).forEach ((src) =>
                    st().mixer.channels.forEach ((ch, c) => { if (ch.on && ch.socket === src.socket) chPeak[c] = Math.max (chPeak[c], pk); }));

            return { s: tr.s, a: tr.a, d: tr.d, u: tr.u, l: Math.max (1, Math.min (st().maxLanes, GR.lanesFor (lay().tracks[i].inputs))),
                     sec: tr.len / 1000, bars: lo.bar > 0 && tr.len > 0 ? Math.round (tr.len / lo.bar * 100) / 100 : 0,
                     pos: tr.s === 2 || tr.s === 3 ? (t - tr.start) / 1000 : tr.a && tr.len > 0 && tr.s !== 7 ? ((t - tr.start) % tr.len) / tr.len : 0, pk };
        });

        const live = {
            looper: { running: running(), bpm: beatMs > 0 ? Math.round (600000 / beatMs) / 10 : 0, bank: lo.bank, cur: lo.cur,
                      beat: beatMs > 0 ? Math.floor (since / beatMs) % beats : 0, bar: lo.bar > 0 ? Math.floor (since / lo.bar) : 0, ms: beatMs > 0 ? Math.round (since % beatMs) : -1, tracks },
            load: 0.21, late: 0, open: true,
            feet: { d: [...feet.down], p: feet.presses.slice(), pick: feet.pickUntil > now() },
        };

        const recSec = rec.on ? Math.round ((t - rec.since) / 1000) : rec.sec;
        live.rec = { on: rec.on, sec: recSec, lost: 0, files: rec.files, folder: rec.folder, free: 212, hours: Math.round (2110 / Math.max (1, st().mixer.rec.files.length * 0.6)) / 10,
                     pk: rec.on && st().mixer.on && st().mixer.rec.mix ? [wobble (3) * 0.4, wobble (5) * 0.4] : [0, 0], note: '' };

        if (usb.on && t - usb.since >= usb.ms)
        {
            usb.on = false;
            usb.names.forEach ((n) => { const x = recOf (n); if (x) x.copied = true; });
            usb.result = 'Copied ' + usb.names.length + (usb.names.length === 1 ? ' recording' : ' recordings') + ' to "USB STICK". Every file was read back and matched. (The demo only pretends.)';
            rig.changed = true;
        }

        // The soundcheck controls (18 Dec 2026): the pretend recording holds three of the songs, a third each; Repeat starts a song again at its end.
        if (vsc.on && vsc.repeat)
        {
            const m = checkSong (vsc.at), end = m + 1 < vsc.songs.length ? vsc.songs[m + 1].t : vsc.len;
            if (checkPos (t) >= end) { vsc.from = vsc.songs[m].t; vsc.since = t; }
        }
        if (vsc.on) vsc.at = checkPos (t);
        if (tv.open)
        {
            if (tv.p && ! (tv.lb > tv.la) && tvPos() >= tvLen()) { tv.p = false; tv.from = tvLen(); }
            live.tune = { p: tv.p, pos: Math.round (tvPos() * 100) / 100, orig: tv.orig, la: tv.la, lb: tv.lb, lvl: tv.lvl, prog: now() > tv.settled ? 1 : 0.5 };
            if (now() > tv.settled && tv.settled > 0) { tv.settled = 0; tvTouch(); }
        }
        // A soundcheck's Rec stops at the end of its song (or of the recording): the new recording waits for Keep or Discard.
        if (vsc.on && vsc.rec && vsc.at >= vsc.recTo - 0.05)
        {
            vsc.on = false; vsc.rec = false; vsc.made = stamp();
            st().recordings.list.unshift ({ name: vsc.made, files: 13, min: Math.round ((vsc.recTo - vsc.recFrom) / 6) / 10, gb: 0.4, kept: false, copied: false, check: 5, pre: true, masters: 0 });
            rig.changed = true;
        }
        // The master player (28 Dec 2026): it plays on, round a section with Loop, and a master is written in real time.
        if (mp.on && mp.play)
        {
            let at = mp.from + (t - mp.since) / 1000;
            const end = mp.rec ? mp.recTo : mp.loop && mp.b > mp.a ? mp.b : mp.len;
            if (at >= end)
            {
                if (mp.rec)
                {
                    mp.rec = false; mp.play = false; at = mp.recFrom;
                    const x = recOf (mp.name); if (x) { x.masters = (x.masters || 0) + 1; (x.masterList = x.masterList || []).push ({ file: mp.file, client: '' }); }
                    mp.said = 'Written: ' + mp.file + '. (The demo only pretends: nothing was written.)'; rig.changed = true;
                }
                else if (mp.loop && mp.b > mp.a) { at = mp.a; mp.from = mp.a; mp.since = t; }
                else { at = mp.len; mp.play = false; mp.said = 'The end of the recording.'; }
            }
            mp.pos = at;
        }
        live.master = mp.on ? { on: true, name: mp.name, pos: Math.round (mp.pos * 1000) / 1000, len: mp.len, play: mp.play, a: mp.a, b: mp.b, loop: mp.loop, rec: mp.rec,
                                done: mp.rec ? Math.min (1, Math.max (0, (mp.pos - mp.recFrom) / (mp.recTo - mp.recFrom))) : 0, peaks: true, missed: 0, said: mp.said, file: mp.file }
                            : { on: false, said: mp.said, file: mp.file };
        live.check = { on: vsc.on, name: vsc.name, pos: Math.floor (vsc.at), len: vsc.len, missed: 0, paused: vsc.paused, repeat: vsc.repeat, said: vsc.said || '', rec: !! vsc.rec, made: vsc.made || '',
                       listen: !! vsc.listen && (vsc.on || vsc.paused),
                       blocks: vsc.on || vsc.paused ? vsc.blocks || [] : undefined,
                       round: vsc.round && vsc.paused ? { id: vsc.round.id, from: vsc.round.from, len: vsc.round.len, turns: vsc.round.turns, said: vsc.round.said,
                                                          pos: vsc.round.from + ((t - vsc.round.since) / 1000) % vsc.round.len } : undefined,
                       moves: { n: (vsc.moves || []).length, on: !! vsc.movesOn && (vsc.on || vsc.paused), undo: vsc.movesBefore ? (vsc.moves || []).length - vsc.movesBefore.length : -1 },
                       songs: vsc.on || vsc.paused ? vsc.songs : undefined, at: vsc.on || vsc.paused ? checkSong (vsc.at) : undefined,
                       loops: vsc.on && vsc.loops ? 'Made again as it plays: 6 looper presses, 48 kicks, 2 effect switch presses, all through the sound as it is now.' : '' };
        if (bk.on && t - bk.since >= bk.ms)
        {
            bk.on = false;
            const b = st().backup;
            if (bk.kind === 'make')
            {
                const place = b.places.find ((p) => p.name === bk.place);
                const d = new Date(), made = d.getDate() + ' ' + d.toLocaleString ('en-AU', { month: 'short' }) + ' ' + d.getFullYear() + ' at ' + String (d.getHours()).padStart (2, '0') + ':' + String (d.getMinutes()).padStart (2, '0');
                if (place) place.list.unshift ({ name: stamp(), files: 214, mb: 41.7, made, build: st().build });
                bk.result = 'Backed up 214 files (42 MB) to "' + bk.place + '". Every file was read back and matched. (The demo only pretends.)';
                lastBackup = t;
            }
            else
            {
                b.pending = bk.name;
                bk.result = 'The backup "' + bk.name + '" is checked and waiting. It is put in place when the app starts again: press Restart now.';
            }
            rig.changed = true;
        }

        // Match on a drive (fx.match): the demo has no guitar, so it pretends three seconds of playing and then a level found.
        if (fxMatch)
        {
            const gone = (t - fxMatch.since) / 1000;
            if (gone < 3) live.fxMatch = { c: fxMatch.c, i: fxMatch.i, busy: 1, failed: 0, p: gone / 3, text: 'Match: keep playing... ' + gone.toFixed (1) + ' of 3 s' };
            else if (gone < 9) live.fxMatch = { c: fxMatch.c, i: fxMatch.i, busy: 0, failed: 0, p: 0, text: 'Matched (the demo only pretends: it has no sound).' };
            else fxMatch = null;
        }
        live.backup = { on: bk.on, done: bk.on ? Math.min (1, (t - bk.since) / bk.ms) : 0, now: bk.on ? (bk.kind === 'make' ? 'Backing up to "' + bk.place + '"' : 'Reading "' + bk.name + '"') : '', result: bk.result, failed: false };
        live.recover = { back: false, text: '', keep: keepLoops, kept: 0, can: true, done: true };     // crash recovery: the demo never crashes
        // The spare drive: the demo pretends one is fitted, and a copy takes twelve seconds.
        if (spareCopy && t - spareCopy >= 12000) { spareCopy = 0; spareMarked = 'today'; }
        const spareStep = spareCopy ? Math.min (4, 1 + Math.floor ((t - spareCopy) / 3000)) : 0;
        live.spare = spareCopy
            ? { is: 'copying', text: 'Copying, ' + spareStep + ' of 4: ' + ['getting the drive ready', 'copying the system (the longest part)', 'making it able to start the computer', 'finishing'][spareStep - 1] + '.', can: false, trouble: '', remind: '' }
            : { is: 'good', text: 'Spare marked as good ' + spareMarked + ', ' + (spareMarked === 'today' ? 'build-311' : 'build-306') + '.', can: true, trouble: '',
                remind: spareMarked === 'today' ? '' : 'build-311 has run for 6 hours here and the spare still holds build-306. If it has proved itself at a gig, mark as good.' };
        live.bring = bringLive (t);      // the Board check's pretend board
        // Brightness: the demo keeps the set-ups and darkens its own page as the board's screen would.
        if (dim.awakeUntil && t >= dim.awakeUntil) dim.awakeUntil = 0;
        {
            const m = dim.modes[dim.mode], awake = dim.awakeUntil > 0;
            live.dim = { mode: dim.mode, main: m.main, sw: m.sw, page: dim.mainHow === 'picture' ? (awake ? Math.max (m.main, dim.modes.day.main) : m.main) : 100, awake,
                         mainHow: dim.mainHow, swHow: dim.swHow, wake: dim.wake, wakeSec: dim.wakeSec,
                         auto: dim.auto, nightAt: dim.nightAt, saverAuto: dim.saverAuto, power: 'mains',
                         nightText: dim.auto === 'off' ? '' : 'Night at ' + (dim.auto === 'sunset' ? '8:36 pm (sunset)' : ((Math.floor (dim.nightAt / 60) + 11) % 12 + 1) + ':' + String (dim.nightAt % 60).padStart (2, '0') + ' pm') + ', Day at 5:27 am.',
                         note: dim.mode === 'saver' && (dim.mainHow === 'picture' || dim.swHow === 'picture') ? 'A darkened picture saves no power. Only a dimmed backlight does (DDC, Wire, Backlight).' : '' };
        }
        // The clock is this device's own, shifted as the Rig screen's Clock card asks; the warning chip shows for a while after Test the warning.
        {
            const d = new Date(), m = ((d.getHours() * 60 + d.getMinutes() + clockShift) % 1440 + 1440) % 1440, hr = Math.floor (m / 60);
            live.clk = (hr % 12 === 0 ? 12 : hr % 12) + ':' + String (m % 60).padStart (2, '0') + (hr < 12 ? ' am' : ' pm');
            live.clkShift = clockShift;
            live.warn = t < warnUntil ? { lv: 1, label: 'TEST', text: 'This is where the health warning shows: red DROPOUT when the sound may have clicked, amber DSP when a block came close to its limit. Nothing is wrong now.' }
                                      : { lv: 0, label: '', text: '' };
        }
        live.tap = Math.round (tapped.bpm * 10) / 10;      // the tapped tempo, while no loop has set one
        live.bass = bassPlaying ? 1 : 0;                    // the BASS switch
        live.fxo = { n: 0, c: 0, i: -1 };      // hold an effect switch to open its page: the demo's switches work no effects
        live.start = demoStart;          // the demo "starts" when the page opens (RemoteApi::startedAt)
        live.ins = demoSockets (t);
        live.health = demoHealth (t, live.ins);
        live.worst = live.health.reduce ((w, x) => x.level !== 3 && x.level > w ? x.level : w, 0);
        // The client copy (29 Dec 2026): a pretend MP3, made in three seconds.
        if (cc.on && t - cc.since > 3000)
        {
            cc.on = false;
            const x = recOf (cc.rec), m = x && (x.masterList || []).find ((y) => y.file === cc.master);
            if (m) m.client = cc.name;
            cc.result = 'Made ' + cc.name + ' (12.4 MB, MP3 320 kbps). (The demo only pretends: nothing was written.)'; cc.file = cc.name; rig.changed = true;
        }
        live.client = { on: cc.on, done: cc.on ? Math.min (1, (t - cc.since) / 3000) : 0, now: cc.on ? 'Making ' + cc.name.replace (/\.mp3$/, '') : '', result: cc.result, file: cc.file, failed: false };
        live.copy = { on: usb.on, done: usb.on ? Math.min (1, (t - usb.since) / usb.ms) : 0, now: usb.on ? 'Copying ' + usb.names.length + (usb.names.length === 1 ? ' recording' : ' recordings') : '', result: usb.result, failed: false };

        // The pretend page turner: switched on, it always has its tablet.
        const pgs = st().pages || {};
        live.pages = { line: ! pgs.on ? 'Off' : pgs.output ? 'Sending to ' + pgs.output : (pages.mode === 2 ? 'Bluetooth keyboard' : pages.mode === 3 ? 'Bluetooth MIDI and keyboard' : 'Bluetooth MIDI') + ': tablet connected' + (pages.mode === 2 ? '' : ', Songbook Pro listening'),
                       board: !! pgs.on && ! pgs.output, mode: pgs.on && ! pgs.output ? pages.mode : 0, tablet: !! pgs.on && pgs.songs !== 'rig', last: pages.last };

        live.book = bookLive();
        live.bye = t < byeUntil;
        const ex = st().exp || {};
        const rock = ex.set ? 50 + 50 * Math.sin ((t - expd.since) / 1500) : -1;
        live.exp = { learning: expd.learning, pos: Math.round (rock * 10) / 10, toe: !! ex.toeSwitch && rock > 98,
                     line: expd.learning ? 'Listening: controller 11 has gone from 0 to 127. Rock it fully both ways, then press Done.'
                         : ! ex.set ? 'No expression pedal is set up. Plug one in, press Learn, rock it fully both ways and click its toe switch.'
                         : 'Controller 11, channel 1 from \'EV-1-WL\', heel 0, toe 127. Now at ' + Math.round (rock) + ' (0 heel, 100 toe).' + (ex.toeSwitch ? ' Toe switch: controller 12.' : ' No toe switch.') };

        live.inMute = !! (st().mixer.on && st().mixer.inMute);
        live.studio = { on: studio.on, db: studio.db };
        live.hear = !! (st().mixer.on && st().mixer.rec && st().mixer.rec.hear);
        live.fohMute = !! (st().mixer.on && st().mixer.foh && st().mixer.foh.mute);
        live.howl = false;
        live.bt = { on: !! (st().bt && st().bt.on), peak: st().bt && st().bt.on ? 0.12 + 0.1 * Math.random() : 0 };
        const b = st().breakMusic;
        live.breakMusic = { playing: bm.playing, up: bm.up, fade: Math.round (bm.fade * bm.fade * 1000) / 1000, pos: bm.pos, len: 3483, mix: b.mix, level: b.level, knobOnBreak: bm.knobOnBreak, knob: knobScreen(),
            line: ! bm.playing ? (b.mix ? 'Stopped. "' + b.mix + '" will carry on from ' + clock (bm.pos) + '.' : 'Nothing chosen yet.')
                : 'Playing "' + b.mix + '": ' + clock (bm.pos) + ' of 58:03, ' + (bm.up ? 'up' : 'faded down (it comes back by hand only)') + ', level ' + b.level + ' dB' };

        // A pretend string being tuned: it starts flat and is brought up to pitch, again and again.
        const tuning = (t - tuner.since) / 1000, turn = tuning % 9;
        const cents = turn < 1 ? 0 : turn < 6 ? -32 * Math.exp (-(turn - 1) * 0.9) + 1.2 * Math.sin (t / 300) : 0.6 * Math.sin (t / 400);
        const string = [['E2', 82.41], ['A2', 110], ['D3', 146.83], ['G3', 196], ['B3', 246.94], ['E4', 329.63]][Math.floor (tuning / 9) % 6];
        const ref = st().tuner.reference / 440;
        live.tuner = { on: tuner.on, heard: tuner.on && turn >= 1, name: tuner.on && turn >= 1 ? string[0] : '', cents: tuner.on && turn >= 1 ? Math.round (cents * 10) / 10 : 0,
                       hz: tuner.on && turn >= 1 ? Math.round (string[1] * ref * Math.pow (2, cents / 1200) * 100) / 100 : 0, strobing: tuner.on && turn >= 1.2, whole: tuner.on && turn >= 1 ? Math.round (cents) : 0, inTune: tuner.on && turn >= 1 && Math.abs (cents) <= 3, rate: tuner.on && turn >= 1 ? Math.round (cents * 0.015 * 10000) / 10000 : 0, strength: tuner.on && turn >= 1 ? Math.round (Math.max (0.3, 1 - (turn - 1) / 10) * 100) / 100 : 0, socket: tuner.on ? (st().tuner.socket >= 0 ? st().tuner.socket : st().effects.chains[0].socket - 1) : -1 };

        const m = st().mixer;

        if (m.on)
        {
            const gain = (db) => db <= m.offDb + 0.5 ? 0 : Math.pow (10, db / 20);
            const tunedOut = (c) => tuner.on && st().tuner.silence === 'guitars' && (st().tuner.channels || []).some ((x) => x.name === c.name && x.silent);
            const keeps = st().tuner.monitors !== false;      // the monitors still carry the guitars
            const ch = m.channels.map ((c, i) => c.on && ! (tunedOut (c) && ! keeps) ? chPeak[i] * gain (c.trim) : 0);
            const sum = (pick, forMain) => Math.min (1.2, m.channels.reduce ((a, c, i) => a + (c.on && ! c.mute && ! (forMain && tunedOut (c)) ? ch[i] * gain (pick (c)) : 0), 0));
            const fx = m.fx.map ((e, f) => e.on ? sum ((c) => c.fx[f]) * 0.7 : 0);
            const out = m.outputs.map ((o, k) =>
            {
                const dry = k === 0 ? sum ((c) => c.fader, true) : sum ((c) => c.mon[k - 1]);
                const wet = m.fx.reduce ((a, e, f) => a + fx[f] * gain (k === 0 ? e.ret : e.mon[k - 1]), 0);
                const v = o.mute || (k === 0 && tuner.on && st().tuner.silence === 'main') ? 0 : Math.min (1, (dry + wet) * gain (o.level));
                return [v, o.mono ? v : v * 0.93];
            });

            live.mix = { ch, gr: m.channels.map ((c, i) => c.on && c.strip.some ((b) => b.on && /comp|la2a/.test (b.type)) ? -Math.min (9, ch[i] * 12) : 0), out, fx, limit: out[0][0] > 0.9 ? -1.5 : 0, guard: false };

            // Dynamic EQ: a pretend sound that comes and goes over each dynamic bell's Thresh, so its moving line can be seen.
            const dyn = [];
            const dynOf = (w, i, block) =>
            {
                if (! block || ! block.on || block.type !== 'mixeq') return;
                const rng = [1, 2, 3, 4, 5, 6].map ((b) => Number (block.v['b' + b + 'rng']) || 0);
                if (! rng.some (Boolean) || ! m.on) return;
                dyn.push ({ w, i, db: rng.map ((r, b) => Math.round (r * Math.pow (Math.max (0, Math.sin (t / (520 + 90 * b) + b)), 2) * 10) / 10) });
            };
            m.channels.forEach ((c, i) => dynOf ('ch', i, (c.strip || []).find ((b) => b.type === 'mixeq')));
            m.outputs.forEach ((o, i) => dynOf ('out', i, (o.chain || []).find ((b) => b.type === 'mixeq')));
            m.fx.forEach ((e, i) => dynOf ('fx', i, (e.eq || [])[0]));
            if (dyn.length) live.mix.dyn = dyn;
        }

        // The EQ curve's live picture: a pretend sound for the channel or output being looked at, lifted
        // and cut by its EQ when "after" is asked for, so the picture answers the curve as the rig's does.
        if (looking && t - looking.at < 5000)
        {
            const bandsHz = Array.from ({ length: 241 }, (_, i) => 20 * Math.pow (2, i / 24));
            const hump = (hz, at, wide, db) => db * Math.exp (-Math.pow (Math.log2 (hz / at) / wide, 2));
            const name = (looking.where === 'ch' ? (m.channels[looking.i] || {}).name : 'mix') || '';
            const shape = /stomp|kick/i.test (name) ? (hz) => -74 + hump (hz, 62, 0.5, 46) + hump (hz, 2500, 1.2, 16)
                        : /vocal|speech/i.test (name) ? (hz) => -72 + hump (hz, 220, 0.9, 34) + hump (hz, 2800, 1.3, 26) + hump (hz, 9000, 0.8, 10)
                        : /bass/i.test (name) ? (hz) => -72 + hump (hz, 90, 0.9, 40) + hump (hz, 900, 1.2, 14)
                        : /mix/i.test (name) ? (hz) => -52 - 3 * Math.log2 (hz / 100) * 0.4 + hump (hz, 80, 1, 8)
                        : (hz) => -72 + hump (hz, 180, 1.1, 32) + hump (hz, 3200, 1.4, 24);
            const block = looking.where === 'ch' ? ((m.channels[looking.i] || {}).strip || []).find ((b) => b.type === 'mixeq')
                                                 : ((m.outputs[looking.i] || {}).chain || []).find ((b) => b.type === 'mixeq');
            const eq = ! looking.before && block && block.on && GR.eqResponse ? GR.eqResponse (block.v, bandsHz, 96000) : bandsHz.map (() => 0);
            const loud = m.on ? 0.75 + 0.25 * Math.sin (t / 420) : 0;
            // A pretend sound: a shape for the kind of channel, a few notes that come and go, and a quick picture that jumps about over a slow one.
            const tenth = (x) => Math.round (Math.max (-100, x) * 10) / 10;
            const notes = (hz, i) => [0, 1, 2, 3, 4].reduce ((sum, k) =>
                sum + 9 * Math.max (0, Math.sin (t / (900 + 370 * k) + k * 2.1)) * Math.exp (-Math.pow (Math.log2 (hz / (110 * Math.pow (1.5, k) * (1 + 0.3 * Math.sin (t / 5000 + k)))) * 9, 2)), 0);
            const base = bandsHz.map ((hz, i) => shape (hz) + eq[i] + 20 * Math.log10 (loud) + notes (hz, i));
            live.rta = { where: looking.where, i: looking.i, before: looking.before, lowHz: 20, perOctave: 24,
                         db: base.map ((x, i) => m.on ? tenth (x + 2 * Math.sin (t / 610 + i * 0.21)) : -100),
                         quick: base.map ((x, i) => m.on ? tenth (x + 2 * Math.sin (t / 610 + i * 0.21) + 5 * Math.sin (t / 130 + i * 0.45) * Math.sin (t / 310 + i * 0.17) + 2 * Math.sin (t / 70 + i * 0.8)) : -100) };
        }

        return live;
    };

    // The EQ curve's live picture: what the page asked to look at (mix.rta). Like the rig, it stops when nobody has asked for five seconds.
    let looking = null;

    // ------------------------------------------------------------ commands, as RemoteApi::command answers them

    // The recorder: a stand-in that keeps time and lists the files the rig would write. It writes nothing.
    const rec = { on: false, since: 0, sec: 0, files: 0, folder: '' };
    // The stand-ins for a virtual soundcheck and a copy to USB: they only count time.
    const checkPos = (t) => vsc.len > 0 ? (vsc.from + (t - vsc.since) / 1000) % vsc.len : 0;
    const checkSong = (pos) => { let m = 0; vsc.songs.forEach ((x, i) => { if (x.t <= pos + 0.01) m = i; }); return m; };
    // A move noted while Rec runs (the demo keeps only a count; a control dragged is one move every 0.3 s).
    const noteMove = (control) =>
    {
        if (! vsc.movesPass) { vsc.movesBefore = (vsc.moves || []).slice(); vsc.movesPass = true; }
        vsc.moves = vsc.moves || [];
        const last = vsc.moves[vsc.moves.length - 1];
        if (! (last && last.c === control && now() - last.w < 300)) vsc.moves.push ({ c: control, w: now() });
    };
    const checkGo = (m, said) => { vsc.listen = false; vsc.round = null; vsc.from = vsc.songs[m].b === undefined ? vsc.songs[m].t : vsc.songs[m].b; vsc.since = now(); vsc.at = vsc.from; vsc.on = true; vsc.paused = false; vsc.said = said || 'Playing song ' + (m + 1) + ' of ' + vsc.songs.length + ' (' + vsc.songs[m].song + ').'; return ok (vsc.said); };
    let studio = { on: false, db: -20 };            // Studio: the recording mix on OUT 1 and 2 (never saved)
    let cc = { on: false, since: 0, rec: '', master: '', name: '', result: '', file: '' };       // the client copy being made (29 Dec 2026)
    let mp = { on: false, said: '', file: '' };       // the master player (28 Dec 2026): a pretend recording, nothing heard
    let vsc = { on: false, name: '', since: 0, len: 0, from: 0, paused: false, at: 0, repeat: false, songs: [] }, usb = { on: false, since: 0, names: [], result: '', ms: 6000 };
    // The stand-in for a backup or a restore being read: it only counts time.
    let bk = { on: false, since: 0, ms: 4000, kind: '', place: '', name: '', result: '' };
    // The health list as RemoteApi::healthInputs and src/Health.cpp make it, for the pretend rig.
    let lastBackup = 0;
    // The screens' brightness (docs/brightness.md): three set-ups, how each screen dims, and the wake.
    const dim = { mode: 'day', modes: { day: { main: 100, sw: 100 }, night: { main: 30, sw: 30 }, saver: { main: 50, sw: 50 } },
                  mainHow: 'picture', swHow: 'picture', wake: true, wakeSec: 10, awakeUntil: 0,
                  auto: 'sunset', nightAt: 19 * 60, saverAuto: false };   // the pretend rig has no clock to follow and is always on the mains
    // The Rig screen's clock, shifted by hand, and the warning chip's sample (shown for ten seconds by Test the warning).
    let clockShift = 0, warnUntil = 0;
    // The start-up check's sockets (RemoteApi::socketsInUse): each is "heard" a few seconds after the start or Check again, one by one.
    let heardFrom = 0;

    // ---- the Board check's pretend board (boardcheck.js; the real thinking is src/BoardCheck.cpp). There is no board here, so
    // while a stage is open the pretend board does what is asked by itself, a little at a time, with one fault of each kind to show
    // what a fail looks like. Screens and the two voltage readings are answered by hand, as on the real page. ----
    const bring = { until: 0, stage: 0, since: 0, sw: {}, enc: {}, scr: {}, volts: {}, aim: { 2: 0, 3: 0, 4: 0 }, phase: 0, step: 0 };
    const bringJobs = ['track 1', 'track 2', 'track 3', 'track 4', 'track 5', 'track 6', 'bass', 'tuner', 'tap', 'bank', 'undo', 'all start/stop', 'FX A', 'FX B', 'FX C', 'FX D', 'FX E', 'PAGE'];
    const bringKnobs = ['FOH', 'MON 1', 'MON 2', 'SONG', 'PA/VENUE', 'ADJUST'];
    const bringSeen = ['not looked at', 'its own number', 'dark', 'lit, no picture', 'another number', 'broken picture'];
    const bringStages = ['Controller', 'Power', 'Screens', 'Switches', 'Knobs', 'Kick pad'];

    const bringLines = (t) =>
    {
        const on = t < bring.until, age = on ? t - bring.since : 0;
        const all = [];
        const add = (stage, i, id, label, st, text, fix, step, link, seen) => all.push ({ stage, i, id, label, st, text, fix, step, link, seen: seen || 0 });
        const wired = 'Step 3, Wiring: Teensy pins';

        add (0, -1, 'controller', 'Controller', on ? 1 : 0, on ? 'The board\'s program is answering, and drives 18 screens.' : 'Open the Board check to ask the controller.',
             'Plug the Teensy\'s USB lead into this computer, then load GigRig-Controller-Board.hex from the same release as this app.', 'Step 4, The program on the Teensy', 'program');
        add (0, -1, 'chip', 'Switch chip', on ? 1 : 0, on ? 'The MCP23017 answers.' : 'Waits for the controller.',
             'On the MCP23017 board: SDA to Teensy pin 18, SCL to pin 19 (these two swapped is the usual slip), VIN to the Teensy\'s 3.3V pin, GND to ground, and A0, A1 and A2 to ground.', wired, 'wiring');

        ['power', 'powerload'].forEach ((id, k) =>
        {
            const v = bring.volts[id];
            const st = v === undefined ? 0 : v > 3.45 ? 2 : v >= 3.15 ? 1 : k === 1 && v >= 3.0 ? 3 : 2;
            add (1, -1, id, k ? '3.3 V, screens lit' : '3.3 V, no screens', st,
                 v === undefined ? (k ? 'With every screen plugged in and lit: measure at the screen furthest from the Pololu board, and type the reading in.'
                                      : 'Before any screen is plugged in: measure between the 3.3 V strip and the GND strip of a row, and type the reading in.')
                                 : v.toFixed (2) + ' V: ' + (st === 1 ? 'good.' : st === 3 ? 'the screens will work, but it sags under their load.' : v > 3.45 ? 'too high for the screens. Unplug the charger before a screen goes on.' : 'too low.'),
                 'The Pololu board takes the charger\'s 5 V on VIN and gives 3.3 V on VOUT; its GND joins the Teensy\'s ground. Never plug a screen into a strip that reads above 3.45 V.',
                 'Step 3, Wiring: The rest, one line each (Screen power)', 'wiring');
        });

        add (1, -1, 'sense', '3.3 V, sense wire', on ? 1 : 0,
             on ? 'Reads about 3.31 V now, steady (between 3.30 and 3.32 V this sitting). The sense wire is good to about 0.15 V: the multimeter\'s two lines are the exact ones.'
                : 'Nothing on the sense wire yet. Once it is fitted and the screens\' supply is on, the rig reads the 3.3 V by itself.',
             'The sense wire: from the screens\' 3.3 V strip through one 10 k resistor to Teensy pin 38, and a second 10 k resistor from pin 38 to ground. Never the strip straight to the pin.',
             'Step 3, Wiring: The rest, one line each (Sense wire)', 'wiring');

        // The controller's pins and plugs as firmware/shared/BoardPins.h has them (21 and 22 Dec 2026).
        const csBits = [1, 2, 3, 5, 6, 7, 9, 10, 11, 13, 14, 15, 18, 19, 21, 22, 23, 17];
        const csPlugs = [[8, 1], [8, 2], [8, 3], [9, 1], [9, 2], [9, 3], [10, 1], [10, 2], [10, 3], [11, 1], [11, 2], [11, 3], [12, 2], [12, 3], [13, 1], [13, 2], [13, 3], [12, 1]];

        for (let i = 0; i < 18; i++)
        {
            const seen = bring.scr[i] || 0;
            const bit = csBits[i];
            add (2, i, 'scr' + (i + 1), 'Screen ' + (i + 1), seen === 1 ? 1 : seen ? 2 : 0, seen ? 'Tom saw: ' + bringSeen[seen] + '.' : 'Not looked at yet.',
                 'Its CS wire comes from P' + csPlugs[i][0] + ' pin ' + csPlugs[i][1] + ', chip ' + (Math.floor (bit / 8) + 1) + ', Q' + 'ABCDEFGH'[bit % 8] + ' (pin ' + [15, 1, 2, 3, 4, 5, 6, 7][bit % 8] + '); the other seven are shared along its row strip.',
                 'Step 3, Wiring: Screens on plugs', 'screen-plugs', seen);
        }

        for (let i = 0; i < 18; i++)
        {
            const st = bring.sw[i] || 0;
            const swBits = [4, 5, 6, 2, 1, 0, 10, 9, 8, 12, 13, 14], swPins = [40, 41, 35, 34, 33, 39];
            const swPlugs = [[17, 1], [17, 2], [17, 3], [18, 1], [18, 2], [18, 3], [19, 1], [19, 2], [19, 3], [20, 1], [20, 2], [20, 3], [21, 2], [21, 3], [22, 1], [22, 2], [22, 3], [21, 1]];
            const place = (i < 12 ? (swBits[i] < 8 ? 'the MCP23017\'s A' + swBits[i] : 'the MCP23017\'s B' + (swBits[i] - 8)) : 'Teensy pin ' + swPins[i - 12])
                        + ', through plug P' + swPlugs[i][0] + ', its pin ' + swPlugs[i][1];
            add (3, i, 'sw' + (i + 1), 'SW ' + (i + 1) + ' (' + bringJobs[i] + ')', st,
                 st === 1 ? 'Pressed and let go (1 press).' : st === 2 ? 'A press arrived as SW 8 (tuner) while this switch was asked for.' : 'Not pressed yet.',
                 'Its wire goes to ' + place + '. ' + (st === 2 ? 'If you did press this one, its wire sits where SW 8 (tuner)\'s belongs: swap the two.'
                                                                  : 'Nothing arriving: a crimp pulled out of the plug, the wire off the switch\'s lug, or the plug\'s ground (pin 4).'),
                 'Step 3, Wiring: Leads cut for the finished board', 'wiring');
        }

        const knobPins = [[2, 1, 0], [4, 5, 6], [24, 25, 26], [30, 31, 32], [3, 29, 37], [14, 15, 16]], knobPlugs = [1, 2, 3, 4, 6, 5];

        for (let i = 0; i < 6; i++)
        {
            const st = bring.enc[i] || 0, p = knobPins[i];
            add (4, i, 'enc' + (i + 1), 'ENC ' + (i + 1) + ' (' + bringKnobs[i] + ')', st,
                 st === 1 ? '6 clicks clockwise, 5 anticlockwise, 1 push.' : st === 2 ? 'Counts backwards: turned clockwise, it counted down.' : 'Still to do: turn clockwise, turn anticlockwise, push.',
                 'Plug P' + knobPlugs[i] + ': pin 1 A (Teensy pin ' + p[0] + '), pin 2 B (pin ' + p[1] + '), pin 3 the push (pin ' + p[2] + '), pin 4 ground; the middle leg of the three and one push leg go to ground. '
                   + (st === 2 ? 'Swap its A and B wires (pins ' + p[0] + ' and ' + p[1] + '), then turn it clockwise again.' : 'No count when turned: A or B is not reaching its pin, or the ground is missing.'),
                 'Step 3, Wiring: The rest, one line each (Encoders)', 'wiring');
        }

        const pad = bring.pad || 0;
        const padFix = 'The pad\'s parts, as in bench Test D: red wire to point P, black to ground; at P a 1 M resistor to ground, a diode up to 3.3V (stripe at 3.3V), a diode up from ground (stripe at P), and 10 k from P to Teensy pin 22.';
        add (5, -1, 'padrest', 'Pad at rest', pad >= 1 ? 1 : 0, pad >= 1 ? 'Quiet at rest: never above 7 of 4095.' : 'Leave the pad and the switches alone: listening (' + Math.min (3, Math.floor (age / 1000)) + ' of 3 seconds).', padFix, 'Step 3, Wiring: The rest, one line each (Kick pad)', 'wiring');
        add (5, -1, 'padhit', 'Pad stomps', pad >= 2 ? 1 : 0, pad >= 2 ? '3 stomps heard, heights of 4095: 1180 (strength 71), 2240 (strength 99), 1730 (strength 87).' : 'Stomp the pad 3 times: 0 heard.', padFix, 'Step 3, Wiring: The rest, one line each (Kick pad)', 'wiring');
        add (5, -1, 'padcross', 'Pad and switches', pad >= 3 ? 1 : 0, pad >= 3 ? '20 footswitch presses, and none set the pad off. The biggest knock a footswitch made on the pad was 31 of 4095.' : pad >= 2 ? 'Stomp the footswitches around the pad, hard.' : 'Waits for the three stomps above.',
             'A footswitch that sets the pad off is shaking the board under it. On the Kick pad tab raise the board pad\'s Counts from to just above the height shown.', 'Step 5, Tests, in order (the kick pad on the board)', 'tests');
        return all;
    };

    const bringNext = (stage, count, done) =>
    {
        for (let k = 1; k <= count; k++)
        {
            const i = (bring.aim[stage] + k) % count;
            if (! done (i)) { bring.aim[stage] = i; return; }
        }
        bring.aim[stage] = -1;
    };

    // The pretend board does the next thing asked, about once a second.
    const bringWork = (t) =>
    {
        if (t >= bring.until || t - bring.step < 1100) return;
        bring.step = t;

        if (bring.stage === 3 && bring.aim[3] >= 0)
        {
            const i = bring.aim[3];
            bring.sw[i] = i === 8 && ! bring.swTried ? 2 : 1;       // SW 9's wire is in SW 8's place, the first time round
            if (i === 8) bring.swTried = true;
            bringNext (3, 18, (k) => !! bring.sw[k]);
        }
        else if (bring.stage === 4 && bring.aim[4] >= 0)
        {
            const i = bring.aim[4];
            if (i === 2 && ! bring.encTried) { bring.encTried = true; bring.enc[i] = 2; bringNext (4, 6, (k) => !! bring.enc[k]); bring.phase = 0; }    // ENC 3 is back to front
            else if (++bring.phase > 2) { bring.phase = 0; bring.enc[i] = 1; bringNext (4, 6, (k) => !! bring.enc[k]); }
        }
        else if (bring.stage === 5 && (bring.pad || 0) < 3 && t - bring.since > 3000)
        {
            bring.pad = (bring.pad || 0) + 1;
        }
    };

    const bringLive = (t) =>
    {
        bringWork (t);
        const all = bringLines (t), on = t < bring.until;
        const stages = bringStages.map ((name, s) =>
        {
            const mine = all.filter ((x) => x.stage === s);
            return { name, of: mine.length, pass: mine.filter ((x) => x.st === 1).length, fail: mine.filter ((x) => x.st === 2).length, look: mine.filter ((x) => x.st === 3).length };
        });
        const b = { can: true, on, stage: bring.stage, stages, of: all.length,
                    pass: stages.reduce ((n, x) => n + x.pass, 0), fail: stages.reduce ((n, x) => n + x.fail, 0), look: stages.reduce ((n, x) => n + x.look, 0) };
        if (! on) return b;

        const s = bring.stage, aim = s >= 2 && s <= 4 ? bring.aim[s] : -1;
        b.aim = aim;
        b.phase = s === 4 ? bring.phase : 0;
        b.guide = 'https://claude.ai/artifact/SiEsH3aNLyHxDgHJxQWNkC';
        b.hint = '';
        b.lines = all.filter ((x) => x.stage === s);
        b.now = s === 0 ? 'Both answer. On to the next stage. (The demo\'s board is pretend.)'
              : s === 1 ? (bring.volts.power === undefined ? 'Before any screen is plugged in, measure the screens\' 3.3 V with a multimeter and type it in.'
                           : bring.volts.powerload === undefined ? 'With every screen lit, measure at the furthest screen and type it in.' : 'Both readings are in. Measure again any time and type the new one over.')
              : s === 2 ? (aim < 0 ? 'Every screen is marked. Tap one to mark it again.' : 'Look at screen ' + (aim + 1) + '. It should flash green with a big ' + (aim + 1) + '. What does it show?')
              : s === 3 ? (aim < 0 ? 'Every switch is done. Tap one to try it again.' : 'Press and let go of SW ' + (aim + 1) + ' (' + bringJobs[aim] + '). Its own screen flashes yellow.')
              : s === 4 ? (aim < 0 ? 'Every knob is done. Tap one to try it again.'
                           : ['Turn ENC ' + (aim + 1) + ' (' + bringKnobs[aim] + ') clockwise, a quarter of a turn.', 'Now turn ENC ' + (aim + 1) + ' (' + bringKnobs[aim] + ') anticlockwise, a quarter of a turn.', 'Now push ENC ' + (aim + 1) + ' (' + bringKnobs[aim] + ') and let go.'][bring.phase])
              : ['Hands and feet off the board for five seconds.', 'Stomp the kick pad 3 times, a second apart.', 'Now stomp the footswitches around the pad, hard, 20 presses in all.', 'The pad is done.'][bring.pad || 0];
        return b;
    };

    // ---------------------------------------------------------------- the pretend Tune vocal page (28 Dec 2026, docs/vocal-tune.md)
    // A made-up voice (no real singing in the demo): the pitch lines are drawn from a made-up melody, a little off its notes,
    // and Tuned / Original, the loop and Keep only pretend. The real work is src/tune/, checked by part `tune`.
    const tv = { open: false, song: 0, keep: [false, false, false], use: 'raw', has: false, p: false, from: 0, since: 0, orig: false, la: 0, lb: 0, lvl: 0, settled: 0 };
    const tvSongs = [{ name: 'Made-up song 1', from: 12.4, to: 214.0 }, { name: 'Made-up song 2', from: 214.0, to: 431.5 }, { name: 'Made-up song 3', from: 431.5, to: 655.0 }];
    const tvKeys = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'];
    const tvSet = () => ({ key: [7, 2, 9][tv.song], scale: 0, ref: 0, amount: 100, speed: 100, tol: 0, reach: 60, gate: 'auto',
                           stages: [{ on: true, ms: 420, amt: 35 }, { on: true, ms: 220, amt: 45 }, { on: true, ms: 110, amt: 55 }] });
    let tvSettings = [tvSet()];
    const tvLen = () => tvSongs[tv.song].to - tvSongs[tv.song].from;
    const tvPos = () => tv.p ? (() => { let x = tv.from + (now() - tv.since) / 1000; if (tv.lb > tv.la && x >= tv.lb) x = tv.la + (x - tv.la) % (tv.lb - tv.la); return Math.min (x, tvLen()); })() : tv.from;
    const tvState = () =>
    {
        const keys = { open: false, keys: tvKeys, scales: ['Major', 'Minor', 'Chromatic'] };
        if (! tv.open) return keys;
        const set = tvSettings[tv.song] || (tvSettings[tv.song] = tvSet());
        const ready = now() > tv.settled;
        return Object.assign (keys, { open: true, rec: tv.rec, file: tv.file, socket: 6, song: tv.song, use: tv.use, hasTuned: tv.has, busy: ready ? '' : 'finding the pitch', ready,
            error: '', len: Math.round (tvLen() * 10) / 10, keptNow: tv.keep[tv.song], notes: 142, held: 9, gate: -52, offBefore: 17.8, offAfter: Math.round (17.8 * (1 - 0.82 * set.amount / 100) * 10) / 10, why: '',
            songs: tvSongs.map ((x, i) => Object.assign ({ kept: tv.keep[i] }, x)), set, found: { key: [7, 2, 9][tv.song], scale: 0, ref: 3, sure: 71 } });
    };
    const tvLines = (from, to, n) =>
    {
        const set = tvSettings[tv.song] || tvSet(), sung = [], tuned = [], held = [];
        const scale = [0, 2, 4, 5, 7, 9, 11].map ((x) => x + set.key);
        const k = (1 - 0.82 * set.amount / 100);
        for (let i = 0; i < n; ++i)
        {
            const t = from + (to - from) * (i + 0.5) / n, note = Math.floor (t / 0.7), phase = (t / 0.7) % 1;
            if (phase > 0.82 || Math.sin (note * 1.7) > 0.93) { sung.push (0); tuned.push (0); held.push (0); continue; }
            const step = Math.round (3 * Math.sin (note * 0.9) + 2 * Math.sin (note * 0.37)), deg = ((step % 7) + 7) % 7;
            const centre = 60 + scale[deg] + 12 * Math.floor (step / 7) - 12 * (scale[deg] >= 12 ? 1 : 0);
            const off = 0.28 * Math.sin (note * 2.3), vib = phase > 0.35 ? 0.15 * Math.sin (t * 2 * Math.PI * 5.5) : 0;
            sung.push (Math.round ((centre + off + vib) * 100) / 100);
            tuned.push (Math.round ((centre + off * k + vib * 0.9) * 100) / 100);
            held.push (note % 23 === 5 ? 1 : 0);
        }
        return { sung, tuned, held };
    };
    const tvTouch = () => { st().tune = tvState(); touch(); };
    const tuneCommand = (c) =>
    {
        const a = (x) => ({ ok: true, note: '', answer: x });
        switch (c.op)
        {
            case 'tune.list':  return a ([{ file: '01 Vocal (raw for soundcheck).wav', socket: 6, tuned: tv.has && tv.use === 'tuned' }, { file: '02 Acoustic (raw for soundcheck).wav', socket: 7, tuned: false }]);
            case 'tune.open':  Object.assign (tv, { open: true, rec: c.name, file: c.file, song: 0, p: false, from: 0, la: 0, lb: 0, settled: now() + 1500 }); tvTouch(); return ok();
            case 'tune.here':  return ok();
        }
        if (! tv.open) return fail ('No vocal is open on the Tune vocal page.');
        const set = tvSettings[tv.song] || (tvSettings[tv.song] = tvSet());
        switch (c.op)
        {
            case 'tune.close': tv.open = false; tv.p = false; tvTouch(); return ok();
            case 'tune.song':  if (! (c.i >= 0 && c.i < tvSongs.length)) return fail ('There is no such song.'); Object.assign (tv, { song: c.i, p: false, from: 0, la: 0, lb: 0, settled: now() + 1500 }); tvTouch(); return ok();
            case 'tune.find':  set.key = [7, 2, 9][tv.song]; set.scale = 0; set.ref = 3; tvTouch(); return ok();
            case 'tune.keep':  tv.keep[tv.song] = true; if (! tv.has) { tv.has = true; tv.use = 'tuned'; } { const x = st().recordings.list.find ((y) => y.name === tv.rec); if (x) x.tuned = tv.use === 'tuned' ? 1 : 0; } tvTouch(); return ok();
            case 'tune.back':  tv.keep[tv.song] = false; tvTouch(); return ok();
            case 'tune.use':   if (! tv.has) return fail ('Nothing has been kept yet, so there is no tuned file to play.'); tv.use = c.tuned ? 'tuned' : 'raw'; { const x = st().recordings.list.find ((y) => y.name === tv.rec); if (x) x.tuned = tv.use === 'tuned' ? 1 : 0; } tvTouch(); return ok();
            case 'tune.play':  Object.assign (tv, { p: true, from: Math.max (0, Number (c.from) || 0), since: now() }); return ok();
            case 'tune.stop':  Object.assign (tv, { from: tvPos(), p: false }); return ok();
            case 'tune.orig':  tv.orig = !! c.on; return ok();
            case 'tune.loop':  { const f = Number (c.from) || 0, t = Number (c.to) || 0; if (t > f + 0.05) { tv.la = f; tv.lb = t; } else { tv.la = tv.lb = 0; } return ok(); }
            case 'tune.level': tv.lvl = Number (c.db) || 0; return ok();
            case 'tune.lines': return a (tvLines (Number (c.from) || 0, Number (c.to) || tvLen(), Math.min (4000, Number (c.n) || 400)));
            case 'tune.set':
            {
                const key = String (c.key || ''), v = c.value;
                if (/^s[123](on|ms|am)$/.test (key)) { const g = set.stages[Number (key[1]) - 1]; if (key.endsWith ('on')) g.on = !! v; else if (key.endsWith ('ms')) g.ms = Number (v); else g.amt = Number (v); }
                else if (['key', 'scale', 'ref', 'amount', 'speed', 'tol', 'reach'].includes (key)) set[key] = Number (v);
                else if (key === 'gate') set.gate = v === 'auto' ? 'auto' : Number (v);
                else return fail ('Unknown setting: ' + key);
                tvTouch(); return ok();
            }
        }
        return fail ('Unknown order: ' + c.op);
    };

    const bringCommand = (c) =>
    {
        const t = now(), s = Number (c.stage), i = Number (c.i);

        switch (c.op)
        {
            case 'bring.on':
                if (! (s >= 0 && s < 6)) return fail ('There is no such stage.');
                if (t >= bring.until || s !== bring.stage) { bring.since = t; bring.step = t; bring.phase = 0; if (s >= 2 && s <= 4 && bring.aim[s] < 0) bring.aim[s] = 0; }
                bring.stage = s; bring.until = t + 3000;
                return ok();
            case 'bring.off':       bring.until = 0; return ok();
            case 'bring.aim':       if (s >= 2 && s <= 4 && i >= 0) { bring.aim[s] = i; bring.phase = 0; bring.step = t; } return ok();
            case 'bring.volts':
                if (c.id !== 'power' && c.id !== 'powerload') return fail ('There is no reading called "' + c.id + '".');
                if (! (c.v >= 0 && c.v <= 30)) return fail ('Type the multimeter\'s reading in volts, for example 3.31.');
                bring.volts[c.id] = Number (c.v); return ok();
            case 'bring.screen':
                if (! (i >= 0 && i < 18 && c.seen >= 0 && c.seen < 6)) return fail ('There is no such screen, or no such answer.');
                bring.scr[i] = c.seen; if (c.seen && i === bring.aim[2]) bringNext (2, 18, (k) => !! bring.scr[k]); return ok();
            case 'bring.screens':   for (let k = 0; k < 18; k++) bring.scr[k] = 1; bring.aim[2] = -1; return ok ('Every screen is marked as showing its own number.');
            case 'bring.fail':
                if (s !== 3 && s !== 4) return fail ('Only a switch or a knob can be marked as not working.');
                (s === 3 ? bring.sw : bring.enc)[i] = 2; bringNext (s, s === 3 ? 18 : 6, (k) => !! (s === 3 ? bring.sw : bring.enc)[k]); return ok();
            case 'bring.reset':
                if (isNaN (s) || s < 0 || s === 1) bring.volts = {};
                if (isNaN (s) || s < 0 || s === 2) { bring.scr = {}; bring.aim[2] = 0; }
                if (isNaN (s) || s < 0 || s === 3) { bring.sw = {}; bring.aim[3] = 0; bring.swTried = false; }
                if (isNaN (s) || s < 0 || s === 4) { bring.enc = {}; bring.aim[4] = 0; bring.phase = 0; bring.encTried = false; }
                if (isNaN (s) || s < 0 || s === 5) { bring.pad = 0; bring.since = t; }
                return ok (isNaN (s) || s < 0 ? 'The whole board check starts again.' : bringStages[s] + ' starts again.');
            case 'bring.report':
            {
                const all = bringLines (t);
                const marks = ['  ....  ', '  PASS  ', '  FAIL  ', '  LOOK  '];
                return ok ('THE BOARD CHECK (plywood test board)\n------------------------------------\n(The demo\'s pretend board.)\n'
                    + bringStages.map ((name, k) => name + ':\n' + all.filter ((x) => x.stage === k).map ((x) => marks[x.st] + x.label.padEnd (24) + ' ' + x.text
                        + (x.st >= 2 ? '\n          Check: ' + x.fix + ' (' + x.step + ')' : '')).join ('\n')).join ('\n') + '\n');
            }
        }
        return fail ('This build of the rig does not know "' + c.op + '". The page may be newer than the rig.');
    };
    let keepLoops = true;       // crash recovery's Keep loops (the demo only remembers the switch)
    let demoWifiPassword = 'pretend-password';     // the demo's made-up rig Wi-Fi password
    let spareCopy = 0, spareMarked = '3 days ago';      // the spare drive: when a pretend copy began (0: none), and when it was last marked
    const demoStart = Date.now();
    const demoSockets = (t) =>
    {
        const m = st().mixer, seen = new Set();
        if (! heardFrom) heardFrom = t;
        const all = (m.on ? m.channels.filter ((ch) => ch.on && ! ch.iem).map ((ch) => ({ s: ch.socket, n: ch.name }))
                          : (st().effects.chains || []).filter ((c) => c.on).map ((c, i) => ({ s: c.socket, n: c.name || 'Chain ' + (i + 1) })))
            .filter ((k) => k.s > 0 && ! seen.has (k.s) && seen.add (k.s)).sort ((a, b) => a.s - b.s);
        return all.map ((k, i) =>
        {
            const heard = t - heardFrom > 2500 * (i + 1);
            const pk = heard ? Math.round ((0.12 + 0.25 * Math.abs (Math.sin (t / 210 + i * 1.3))) * 1000) / 1000 : 0.001;
            return { s: k.s, n: k.n, pk, h: heard ? 0.4 : 0.001, heard, hot: false, c: 0 };
        });
    };
    const demoHealth = (t, ins) =>
    {
        const b = st().backup, days = lastBackup ? 0 : 3;
        const quiet = ins.filter ((k) => ! k.heard).map ((k) => k.n + ' (in ' + k.s + ')');
        const song = (st().songs[st().current] || {}).name;
        const list = [
            { id: 'audio', level: 0, label: 'Audio', text: 'Pretend audio (the demo), 96 kHz, 64 samples.' },
            ! ins.length ? { id: 'inputs', level: 1, label: 'In', text: 'No input in use.' }
                : quiet.length ? { id: 'inputs', level: 1, label: 'In', text: 'Not heard: ' + quiet.join (', ') + '.' }
                : { id: 'inputs', level: 0, label: 'In', text: (ins.length === 1 ? 'Heard: ' : 'All ' + ins.length + ' heard: ') + ins.map ((k) => k.n).join (', ') + '.' },
            song ? { id: 'song', level: 0, label: 'Song', text: '"' + song + '"' } : { id: 'song', level: 1, label: 'Song', text: 'No song loaded.' },
            { id: 'dsp', level: 0, label: 'DSP', text: 'Peak 21%.' },
            { id: 'late', level: 0, label: 'Late', text: 'None since start.' },
            { id: 'pedal', level: 1, label: 'Pedal', text: 'No board heard: screens only.' },
            { id: 'disk', level: 0, label: 'Disk', text: '212 GB free.' },
            { id: 'backup', level: 0, label: 'Backup', text: days === 0 ? 'Today.' : days + ' days ago.' },
            { id: 'wifi', level: 0, label: 'Wi-Fi', text: 'Home Wi-Fi. Away: hotspot "GigRig" (the demo pretends).' }];
        if (b.pending) list.push ({ id: 'restore', level: 1, label: 'Restore', text: '"' + b.pending + '" waiting: Restart now.' });
        else if (b.atStart) list.push ({ id: 'restore', level: 3, label: 'Restore', text: b.atStart });
        if (st().rig.locked) list.push ({ id: 'lock', level: 3, label: 'Lock', text: 'Locked. ENC 1 + ENC 6, 2 s, unlocks.' });
        return list;
    };
    const recOf = (name) => (st().recordings.list || []).find ((x) => x.name === name);
    const stamp = () => { const d = new Date(), p = (n) => String (n).padStart (2, '0'); return d.getFullYear() + '-' + p (d.getMonth() + 1) + '-' + p (d.getDate()) + ' ' + p (d.getHours()) + '-' + p (d.getMinutes()) + '-' + p (d.getSeconds()); };
    const recFiles = () =>
    {
        const m = st().mixer;
        const words = { raw: 'raw', effects: 'after effects', looper: m.on ? 'after looper' : 'after effects', processed: m.on ? 'after channel processing' : 'after effects' };
        const files = m.channels.filter ((ch) => ch.on && ch.rec !== 'none').map ((ch) => ch.name + ' (' + words[ch.rec] + ')');
        if (m.on && m.rec.fx)   m.fx.forEach ((e, f) => { if (e.on) files.push ('Effect ' + (f + 1) + ' ' + e.name); });
        if (m.on && m.rec.main) files.push ('Main mix (stereo)');
        if (m.on && m.rec.mix)  files.push ('Recording mix (stereo)');
        if (m.rec.check)        m.channels.forEach ((ch) => { if (ch.on && ch.rec !== 'raw' && ! ch.linked) files.push (ch.name + ' (raw for soundcheck)'); });
        m.rec.files = files;
    };

    // In-ear channels, as Mixer::inEarLive and Mixer::sendTakenByInEars work them out.
    // Festival direct outs (18 Dec 2026): an In-ears output is off its pair while a direct is on either side of it.
    const directsNow = () =>
    {
        const m = st().mixer;
        if (! m.rigSockets) return;
        m.channels.forEach ((ch) => { ch.direct = ch.direct || 0; ch.directOn = ch.direct > 0; });
        [5, 6].forEach ((o) =>
        {
            const x = m.outputs[o], first = 5 + 2 * (o - 5);
            if (x) Object.assign (x, m.channels.some ((ch) => ch.direct === first || ch.direct === first + 1) ? { connected: false } : { socket: first, connected: true });
            if (x && m.outputs[o - 4]) m.outputs[o - 4].hasEars = x.connected;      // the monitor is the wedge only while its in-ears are live
        });
        inEarsNow();
    };

    const inEarsNow = () =>
    {
        const m = st().mixer;
        // An in-ear channel sounds while its monitor is in-ears and the voice on its socket is on (Mixer::inEarLive).
        m.channels.forEach ((ch, c) =>
        {
            const twins = m.channels.filter ((d, i) => i !== c && ! d.iem && ch.socket > 0 && d.socket === ch.socket);
            const mon = m.outputs[ch.iem] || {};
            ch.iemLive = !! ch.iem && !! (mon.inEars || mon.hasEars) && (twins.length === 0 || twins.some ((d) => d.on));
        });
        m.channels.forEach ((ch, c) =>
        {
            ch.monTaken = [0, 1].map ((k) => ! ch.iem && ch.socket > 0 && ! (m.outputs[k + 1] || {}).hasEars      // with its in-ears output live the monitor is the wedge
                && m.channels.some ((d, i) => i !== c && d.iem === k + 1 && d.on && d.socket === ch.socket && d.iemLive));
        });
    };

    /** A channel's de-esser (30 Dec 2026); demo data captured before it has none, so one is made, off, at its starting settings. */
    const deEsserOf = (ch) => ch.deEsser || (ch.deEsser = { type: 'deesser', on: false, v: { frequency: 2500, range: 5, mode: 0 } });
    const blocksAt = (c) =>
    {
        const m = st().mixer;
        if (c.where === 'ch')   return (m.channels[c.i] || {}).strip;
        if (c.where === 'out')  return (m.outputs[c.i] || {}).chain;
        if (c.where === 'fx')   return (m.fx[c.i] || {}).effect;
        if (c.where === 'fxeq') return (m.fx[c.i] || {}).eq;
        if (c.where === 'rec')  return m.rec.chain;
        return null;
    };

    const setBlock = (block, id, value) =>
    {
        if (! block) return fail ('That part is not there.');
        if (id === 'on') block.on = !! value; else block.v[id] = Number (value);
        return ok();
    };

    const loadSong = (index, why) =>
    {
        const s = st(), p = perSong[index];
        if (! p) return fail ('There is no song with that number.');
        s.current = index;
        s.layout = copy (p.layout);
        s.layoutTried = false;
        s.layoutOwn = !! p.layoutOwn;
        s.layoutWords = p.layoutWords || '';
        s.songStatus = p.songStatus || '';
        s.songNote = 'Loaded "' + s.songs[index].name + '" (' + why + ').';
        s.songProblems = p.songProblems || [];
        s.looperOff = !! s.songs[index].noLooper;
        if (p.effects) s.effects = copy (p.effects);
        if (p.switches) s.switches = allSwitches (copy (p.switches));
        fxSwitchesFor (index);
        clearAll();
        startedPlaying ('onSong');
        return ok();
    };

    const goodLayout = (l) =>
    {
        if (! l || ! Array.isArray (l.tracks) || l.tracks.length !== 6 || ! Array.isArray (l.banks) || l.banks.length !== 2) return 'That is not a looper layout.';
        if ((l.links || []).length > st().maxLinks) return 'A layout can hold ' + st().maxLinks + ' links.';
        return '';
    };

    const addSong = (name, program) =>
    {
        const s = st();
        if (s.songs.some ((x) => x.name.toLowerCase() === name.toLowerCase())) return 'There is already a song called "' + name + '".';
        s.songs.push ({ name, program: program || 0, sounds: true, ownLayout: false, builtIn: false });
        const from = perSong[s.current];
        perSong.push (Object.assign (copy (from), { layout: copy (s.layout), layoutOwn: false, songStatus: name + (program ? ' (program ' + program + ')' : ' (no program number)') + ': a new song in the demo.' }));
        return '';
    };

    const saveLayout = (l, withTempo) =>
    {
        const s = st(), p = perSong[s.current];
        const keepLoops = s.layoutTried && JSON.stringify (s.layout) === JSON.stringify (l);
        p.layout = copy (l);
        if (! withTempo) p.layout.tempo = s.layout.tempo;
        p.layoutOwn = true;
        p.layoutWords = '(The demo does not write song files. On the rig the layout\'s lines are shown here.)';
        s.songs[s.current].ownLayout = true;
        s.layout = copy (p.layout);
        s.layoutOwn = true; s.layoutTried = false; s.layoutWords = p.layoutWords;
        if (! keepLoops) clearAll();
        return ok ('"' + s.songs[s.current].name + '" has its own looper layout now. (In the demo it lasts until the demo starts again.)');
    };

    // The looper's other inputs (14 Dec 2026, RemoteApi::state's "sources"): every mixer input that is not one of Tom's own
    // five, one per socket, named as its channel strip is now. Worked out again after every order, as the rig does at each state.
    const otherSources = () =>
    {
        const s = st();
        if (! s || ! s.sources) return;
        const own = s.sources.filter ((x) => x.own || ! (x.bit >= 256)).slice (0, 5);
        const taken = new Set (own.map ((x) => x.socket));
        const bySocket = {};
        ((s.mixer && s.mixer.channels) || []).forEach ((ch, c) =>
        {
            if (ch.iem || ch.linked || ! (ch.socket >= 1 && ch.socket <= 16)) return;
            const first = bySocket[ch.socket];
            if (first === undefined || (ch.on && ! s.mixer.channels[first].on)) bySocket[ch.socket] = c;
        });
        own.forEach ((x) =>
        {
            x.own = true;
            const c = bySocket[x.socket], alone = own.filter ((y) => y.socket === x.socket).length === 1;
            if (c !== undefined && alone) x.label = s.mixer.channels[c].name || 'Channel ' + (c + 1); else delete x.label;
        });
        const extra = Object.keys (bySocket).map (Number).filter ((k) => ! taken.has (k)).map ((k) => ({ c: bySocket[k], k })).sort ((a, b) => a.c - b.c);
        s.sources = own.concat (extra.map (({ c, k }) => ({ bit: 1 << (8 + k - 1), name: 'socket ' + k, label: s.mixer.channels[c].name || 'Channel ' + (c + 1),
                                                          socket: k, channel: c + 1, off: ! s.mixer.channels[c].on })));
    };

    rig.command = (c) =>
    {
        const answer = commandInner (c);
        otherSources();
        return answer;
    };

    const commandInner = (c) =>
    {
        const s = st(), m = s.mixer, fx = s.effects, op = c.op;
        const num = (v, lo2, hi) => Math.min (hi, Math.max (lo2, Number (v) || 0));
        const level = (v) => num (v, m.offDb, 10);

        // The carry lock: locked, the demo (like the rig) turns everything away except unlocking.
        if (op === 'lock.set')          { if (c.on && lo.tracks.some ((t) => t.s === 1 || t.s === 2 || t.s === 3 || t.s === 5)) return { ok: false, error: 'A loop is being recorded. Finish it first, then lock: nothing could end it while the controls are locked.' };
                                          s.rig.locked = !! c.on; touch(); return ok(); }
        if (s.rig.locked && op !== 'report') return { ok: false, error: 'The rig is locked. Hold Unlock to carry on.' };
        // Gig mode (18 Dec 2026, docs/gig-mode.md): the same list as GigMode::changesSetUp in src/GigMode.cpp. Keep the two in step.
        if (op === 'gig.set')           { s.rig.gig = !! c.on; touch(); return ok (s.rig.gig ? 'Gig mode on: set-ups cannot be changed. Everything you play and mix with works as normal.' : 'Gig mode off: set-ups can be changed again.'); }
        if (s.rig.gig && GR.gigRefuses (op, c)) return { ok: false, error: 'Gig mode is on, so set-ups cannot be changed. Turn it off on the Rig screen first.' };
        if (op === 'feet.pick')         { feet.pickUntil = c.on ? now() + 3000 : 0; return ok(); }
        if (op.startsWith ('book.'))    return bookCommand (c);         // the pretend songbook
        if (op.startsWith ('bring.'))   return bringCommand (c);        // the Board check: nothing else on the pretend rig changes
        if (op.startsWith ('tune.'))    return tuneCommand (c);         // the Tune vocal page: a made-up voice
        if (op === 'pedal')             { pedal (c.sw, !! c.down); return ok(); }

        commands++;
        touch();

        switch (op)
        {
            case 'looper.clearAll':     clearAll(); return ok();
            case 'report':              return ok (rig.report());
            case 'song.load':           return loadSong (c.index, 'chosen on the remote screen');
            case 'song.program':        { const i = s.songs.findIndex ((x) => x.program === c.program); return i < 0 ? fail ('No song has program number ' + c.program + '.') : loadSong (i, 'program ' + c.program); }
            case 'song.keep':           s.songs[s.current].sounds = true; perSong[s.current].effects = copy (s.effects); return ok ('The sounds are kept for "' + s.songs[s.current].name + '". (In the demo they last until the demo starts again.)');
            case 'song.again':          if (perSong[s.current].effects) s.effects = copy (perSong[s.current].effects); return ok ('The song\'s sounds are back.');
            case 'song.looper':
            {
                if (c.on === undefined) return fail ('Say on or off.');
                const song = s.songs[s.current];
                if (s.looperOff === ! c.on) return ok ('The looper is already ' + (c.on ? 'on' : 'off') + ' for "' + song.name + '".');
                song.noLooper = ! c.on;
                s.looperOff = ! c.on;
                clearAll();
                return ok (c.on ? 'The looper is back on for "' + song.name + '", with its own layout.'
                                : 'The looper is off for "' + song.name + '": every loop was cleared, and every switch is free for the effects. (In the demo this lasts until the demo starts again.)');
            }
            case 'song.new':            { const e = addSong (String (c.name || '').trim(), c.program); if (e) return fail (e); return loadSong (s.songs.length - 1, 'just added'); }
            case 'layout.check':        return { ok: true, note: '', dangers: [], fresh: [] };     // the demo has no safety check of its own: the rig's is in LooperLayout.cpp
            case 'song.waiting':        return fail ('No song is waiting.');                       // the demo's songs load at once
            case 'fx.bass':
                if (! s.bass || ! s.bass.on) return fail ('The BASS switch is off. Turn it on first.');
                bassPlaying = c.on === undefined ? ! bassPlaying : !! c.on;
                return ok();
            case 'fx.bassSetup':
                s.bass = Object.assign ({ on: true, chain: -2, blend: -2, bassAt: -1, blendAt: -1, guitars: [] }, s.bass);
                if (c.on !== undefined) { s.bass.on = !! c.on; if (! c.on) bassPlaying = false; }
                if (c.chain !== undefined) s.bass.chain = c.chain;
                if (c.blend !== undefined) s.bass.blend = c.blend;
                return ok();
            case 'layout.of':           return perSong[c.index] ? { ok: true, note: '', layout: copy (perSong[c.index].layout) } : fail ('There is no song with that number.');
            case 'layout.try':          { const e = goodLayout (c.layout); if (e) return fail (e); s.layout = copy (c.layout); if (! c.withTempo) s.layout.tempo = perSong[s.current].layout.tempo; s.layoutTried = true; clearAll(); return ok(); }
            case 'layout.save':         { const e = goodLayout (c.layout); return e ? fail (e) : saveLayout (c.layout, c.withTempo); }
            case 'layout.saveAs':       { const e = goodLayout (c.layout) || addSong (String (c.name || '').trim(), c.program); if (e) return fail (e); s.current = s.songs.length - 1; s.songStatus = perSong[s.current].songStatus; return saveLayout (c.layout, c.withTempo); }
            case 'layout.forget':
            {
                const p = perSong[s.current], first = data.songs[s.current];
                if (p.layoutOwn && first) { p.layout = copy (first.layout); p.layoutOwn = !! first.layoutOwn; s.songs[s.current].ownLayout = p.layoutOwn; }
                return loadSong (s.current, 'back on its saved layout');
            }
            case 'fx.enabled':          fx.enabled = !! c.on; return ok();
            case 'fx.chainOn':          if (! fx.chains[c.chain]) return fail ('There is no chain with that number.'); fx.chains[c.chain].on = !! c.on; return ok();
            case 'fx.preset':
            {
                // The one preset the demo can make: Electric Base 1 is the electric chain with no drive (the Drive page builds on it).
                const ch = fx.chains[c.chain];
                if (! ch || c.name !== 'Electric Base 1') return ok ('On the rig this loads the preset "' + c.name + '". The demo does not have the preset files, so nothing changed.');
                ch.slots = ch.slots.filter ((x) => ! isDrive (x.type));
                ch.recipe = [c.name];
                ch.matches = true;
                return ok();
            }
            case 'fx.stack':
            case 'fx.swap':
            {
                const ch = fx.chains[c.chain], name = String (c.name || '');
                if (! ch) return fail ('There is no chain with that number.');
                if (! fx.presets.includes (name)) return fail ('There is no preset called "' + name + '".');
                if (op === 'fx.swap' && ! (c.part >= 0 && c.part < ch.recipe.length)) return fail ('The chain has no preset at that place.');
                const add = driveSlots (name);
                let at = ampAt (ch);
                if (op === 'fx.swap')
                {
                    // A swap by hand keeps the boost as it was (Tom, 1 Dec 2026): the Klon, or the Tube Screamer beside a Marshall.
                    const drv = ch.slots.filter ((x) => isDrive (x.type)), boostOf = (list) => list.find ((x) => x.type === (list.some ((y) => y.type === 'marshall') ? 'ts' : 'klon'));
                    const was = boostOf (drv), will = boostOf (add);
                    if (was && will) will.on = was.on;
                    const first = ch.slots.findIndex ((x) => isDrive (x.type));
                    if (first >= 0) at = first;
                    ch.slots = ch.slots.filter ((x) => ! isDrive (x.type));
                    at = Math.min (at, ch.slots.length);
                }
                if (ch.slots.length + add.length > s.fxMaxSlots) return fail ('"' + name + '" does not fit: the chain holds ' + s.fxMaxSlots + ' effects.');
                ch.slots.splice (at, 0, ...add);
                const was = ch.recipe[c.part];
                if (op === 'fx.swap') ch.recipe[c.part] = name; else ch.recipe.push (name);
                ch.matches = true;
                return ok (op === 'fx.swap' ? 'Swapped "' + was + '" for "' + name + '".' : 'Added "' + name + '" to the chain.');
            }
            case 'fx.switches':
            {
                const rows = (c.rows || []).filter ((r) => r.sw >= 0);
                if (rows.length > st().maxSwitchRows) return fail ('Send up to ' + st().maxSwitchRows + ' switch rows.');
                const bad = rows.find ((r) => ! (r.sw < s.switches.length) || ! fx.chains[r.chain] || ! ((r.action >= 0 && r.action <= 9) || (r.action >= 90 && r.action <= 93) || (r.action === 95 && r.bank === 2) || (r.action >= 10 && r.action - 10 < fx.chains[r.chain].slots.length)));
                if (bad) return fail ('A switch cannot do that.');
                const padded = rows.map ((r) => ({ sw: r.sw, chain: r.chain, action: r.action, bank: r.bank === 2 ? 2 : 0 }));
                while (padded.length < st().maxSwitchRows) padded.push ({ sw: -1, chain: 0, action: 0 });
                s.fxSwitches = { rows: padded, from: s.fxSwitches.from };
                return ok();
            }
            case 'fx.keepSwitches':
                s.fxSwitches.from = c.asDefault ? (s.fxSwitches.from === 'song' ? 'song' : 'default') : 'song';
                if (! c.asDefault) perSong[s.current].fxSwitches = copy (s.fxSwitches);
                return ok ((c.asDefault ? 'Kept as the default\'s switches.' : 'Kept the switches for "' + s.songs[s.current].name + '".') + ' (In the demo they last until the demo starts again.)');
            case 'fx.forgetSwitches':
                delete perSong[s.current].fxSwitches;
                fxSwitchesFor (s.current);
                return ok ('"' + s.songs[s.current].name + '" follows the default\'s switches.');
            case 'fx.match':
            {
                // A drive's level matched to bypass loudness on what is played: only pretended here (see live.fxMatch).
                const slot = (fx.chains[c.chain] || { slots: [] }).slots[c.slot];
                if (! slot) return fail ('That effect is not there any more.');
                if (c.stop) { fxMatch = null; return ok(); }
                if ((s.fxCatalogue.find ((e) => e.id === slot.type) || {}).group !== 'Drive') return fail ('Match is for the drives, boosts and fuzzes: this effect has no level for it to set.');
                if (! slot.on) return fail ('Switch the effect on first: Match listens to what leaves it.');
                fxMatch = { c: c.chain, i: c.slot, since: now() };
                return ok ('Match: play now...');
            }
            case 'fx.slotOn':           return setBlock ((fx.chains[c.chain] || { slots: [] }).slots[c.slot], 'on', c.on);
            case 'fx.param':            return setBlock ((fx.chains[c.chain] || { slots: [] }).slots[c.slot], c.id, c.value);
            case 'fx.text':
            {
                // The amp's model by name (the Amp page): the demo has no sound, so only the name changes.
                const slot = (fx.chains[c.chain] || { slots: [] }).slots[c.slot];
                if (! slot) return fail ('That effect is not there any more.');
                if (c.key === 'model' && ! (s.fxAmps || []).includes (c.value)) return fail ('There is no amp model called "' + c.value + '" in the models folder.');
                slot.t = Object.assign ({}, slot.t, { [c.key]: c.value });
                return ok ('Model: ' + c.value);
            }
            case 'fx.add':
            {
                const ch = fx.chains[c.chain], type = s.fxCatalogue.find ((e) => e.id === c.type);
                if (! ch) return fail ('There is no chain with that number.');
                if (! type) return fail ('There is no effect called "' + c.type + '" to add.');
                if (ch.slots.length >= s.fxMaxSlots) return fail ('This chain is full: it holds ' + s.fxMaxSlots + ' effects. Remove one first.');
                const at = Math.min (ch.slots.length, Math.max (0, c.at === undefined ? ch.slots.length : Number (c.at)));
                const v = {};
                ((s.types[c.type] || {}).params || []).forEach ((p) => { v[p.id] = p.def; });
                ch.slots.splice (at, 0, { type: c.type, on: true, v });
                ch.matches = false;
                return ok ('Added at place ' + (at + 1) + '.');
            }
            case 'fx.remove':
            case 'fx.move':
            {
                const ch = fx.chains[c.chain];
                if (! ch) return fail ('There is no chain with that number.');
                if (! ch.slots[c.slot]) return fail ('That effect is not there any more.');
                ch.matches = false;
                if (op === 'fx.remove') { ch.slots.splice (c.slot, 1); return ok(); }
                if (! (c.to >= 0 && c.to < ch.slots.length)) return fail ('It is already at that end of the chain.');
                ch.slots.splice (c.to, 0, ch.slots.splice (c.slot, 1)[0]);
                return ok();
            }
            case 'fx.save':
            {
                const ch = fx.chains[c.chain], name = String (c.name || '').trim();
                if (! ch) return fail ('There is no chain with that number.');
                if (! name) return fail ('Type a name for the preset first.');
                if (! fx.presets.includes (name)) { fx.presets.push (name); fx.presets.sort(); }
                ch.recipe = [name];
                return ok ('Saved the preset "' + name + '". (The demo does not write files, so loading it back only says what would happen.)');
            }
            case 'fx.update':
            {
                const ch = fx.chains[c.chain];
                if (! ch) return fail ('There is no chain with that number.');
                return ok (ch.recipe.length ? 'On the rig this saves the changes back into ' + ch.recipe.join (', ') + '. The demo does not have the preset files, so nothing was saved.'
                                            : 'Nothing was saved: this chain was not built from presets.');
            }
            case 'mix.forget':
            {
                const list = { act: m.acts, venue: m.venues, monitors: m.monitorSets }[c.kind], word = { act: 'act', venue: 'venue', monitors: 'monitor set-up' }[c.kind];
                if (! list) return fail ('There is no kind of preset called "' + c.kind + '".');
                if (! list.includes (c.name)) return fail ('There is no preset called \'' + c.name + '\'.');
                list.splice (list.indexOf (c.name), 1);
                if (c.kind === 'venue' && m.venueInfo) m.venueInfo = m.venueInfo.filter ((x) => x.name !== c.name);
                if (c.kind === 'act' && m.act === c.name) m.actChanged = true;
                if (c.kind === 'venue' && m.venue === c.name) m.venueChanged = true;
                return ok ('Deleted the ' + word + ' "' + c.name + '". A copy is kept in the folder Deleted beside it.');
            }
            case 'mix.save':
            {
                const name = String (c.name || '').trim(), list = { act: m.acts, venue: m.venues, monitors: m.monitorSets }[c.kind];
                if (! name) return fail ('Type a name to save it under first.');
                if (! list) return fail ('There is no kind of preset called "' + c.kind + '".');
                if (! list.includes (name)) { list.push (name); list.sort(); }
                if (c.kind === 'act') { m.act = name; m.actChanged = false; }
                else if (c.kind === 'venue')
                {
                    m.venue = name; m.venueChanged = false;
                    m.venueInfo = m.venueInfo.filter ((v) => v.name !== name).concat ([{ name, saved: 'today', last: '', hasLast: false }]).sort ((a, b) => a.name.localeCompare (b.name));
                }
                else { m.monitors = name; m.monitorsChanged = false; }
                return ok ('Saved the ' + (c.kind === 'monitors' ? 'monitor set-up' : c.kind) + ' "' + name + '". (In the demo it lasts until the demo starts again.)');
            }
            case 'break.play':
            {
                const b = s.breakMusic, name = c.name || b.mix;
                if (! b.mixes.includes (name)) return fail ('There is no mix called "' + name + '" in the break music folder.');
                breakStep();
                if (name !== b.mix || c.fromStart) bm.pos = 0;
                b.mix = name; bm.playing = true; bm.up = true;
                return ok();
            }
            case 'break.stop':          breakStep(); bm.playing = false; bm.up = false; return ok();
            case 'break.up':            breakStep(); if (bm.playing) bm.up = true; return ok();
            case 'break.down':          breakStep(); bm.up = false; return ok();
            case 'bt.on':               if (! s.bt.can) return fail ('Bluetooth can only be played on the rig computer (Linux), not on this one.'); s.bt.on = !! c.on; return ok();
            case 'bt.level':            s.bt.level = num (c.value, s.bt.minLevel, s.bt.maxLevel); return ok();
            case 'break.level':         s.breakMusic.level = num (c.value, s.breakMusic.minLevel, s.breakMusic.maxLevel); return ok();
            case 'break.set':
            {
                const b = s.breakMusic, k = c.key;
                if (k === 'fadeDown' || k === 'fadeUp') b[k] = num (c.value, 0.2, 15);
                else if (k === 'onSwitch' || k === 'onSong' || k === 'onSound') b[k] = !! c.value;
                else if (k === 'soundDb') b.soundDb = num (c.value, -60, 0);
                else return fail ('The break music has no "' + k + '".');
                return ok();
            }
            case 'pages.set':
            {
                const p = s.pages, k = c.key;
                if (k === 'on') p.on = !! c.value;
                else if (k === 'output') p.output = String (c.value || '').trim();
                else if (k === 'kind') p.kind = c.value === 'note' || c.value === 'program' ? c.value : 'cc';
                else if (k === 'channel') p.channel = num (c.value, 1, 16);
                else if (k === 'first') p.first = Math.round (num (c.value, 0, 124));
                else if (k === 'songs') p.songs = c.value === 'songbook' || c.value === 'rig' ? c.value : 'automatic';
                else return fail ('The page turner has no "' + k + '".');
                p.first = Math.min (p.first, p.kind === 'cc' ? 106 : 124);
                const shown = p.first + (p.kind === 'program' ? 1 : 0);
                p.messages = (p.kind === 'note' ? 'notes ' : p.kind === 'program' ? 'program changes ' : 'control changes ') + shown + ' to ' + (shown + 3) + ' on channel ' + p.channel + ' (page down, page up, next song, previous song)';
                return ok();
            }
            case 'pages.turn':
            {
                const names = ['', 'Page down', 'Page up', 'Next song', 'Previous song'], a = Number (c.action), p = s.pages;
                if (! (a >= 1 && a <= 4)) return fail ('The page turner can do 1 (page down), 2 (page up), 3 (next song) or 4 (previous song).');
                if (a >= 3 && (! p.on || p.songs === 'rig'))
                {
                    // No tablet to change the song: the rig steps its own list, as the real one does.
                    const to = Math.min (s.songs.length - 1, Math.max (0, s.current + (a === 3 ? 1 : -1)));
                    if (to !== s.current) loadSong (to, 'the page turner');
                    pages.last = names[a] + ': the rig stepped its own song list (' + (p.on ? 'songs are set to the rig' : 'the page turner is off') + ')';
                }
                else pages.last = names[a] + (p.on ? ': sent to the tablet (a pretend one)' : ': not sent, the page turner is off');
                return ok (pages.last);
            }
            case 'pages.mode':
                if (! s.pages.on || s.pages.output) return fail ('The rig\'s own page turner is not connected, so there is nothing to set.');
                if (! [1, 2, 3].includes (Number (c.mode))) return fail ('The page turner can be 1 (Bluetooth MIDI), 2 (Bluetooth keyboard) or 3 (both).');
                pages.mode = Number (c.mode);
                return ok();
            case 'pages.forget':
                if (! s.pages.on || s.pages.output) return fail ('The rig\'s own page turner is not connected, so there is nothing to forget.');
                return ok();
            case 'rig.off':
                if (! c.sure) return fail ('Shutting down needs "sure": the page asks first.');
                byeUntil = now() + 6000;        // the demo pretends: the switch-off page shows for a few seconds, then the demo carries on
                return ok ('Shutting down. Switch off at the wall once the screen has gone dark.');
            case 'exp.move':
                if (typeof c.pos !== 'number') return fail ('exp.move needs "pos", 0 (heel) to 100 (toe).');
                return ok();
            // The Effects screen's Stomp page (21 Dec 2026): the demo keeps the knobs and presets on the page; there is no sound.
            case 'stomp.set':
            {
                const k = (s.stomp.knobs || []).find ((x) => x.id === c.key);
                if (! k) return fail ('The stomp has no knob called "' + c.key + '".');
                k.value = Math.min (k.max, Math.max (k.min, Number (c.value))); s.stomp.edited = true; return ok();
            }
            case 'stomp.voice':
                if (! (c.voice >= 0 && c.voice < s.stomp.voices.length)) return fail ('There is no such stomp sound.');
                s.stomp.voice = c.voice; s.stomp.rec = ''; s.stomp.edited = true; return ok();
            case 'stomp.rec':           return c.name ? fail ('"' + c.name + '" is not in the Kick sounds folder, so the built-in kick is playing.') : ok();
            case 'stomp.hit':           return ok();
            case 'stomp.save':
                if (! (c.name || '').trim()) return fail ('Give the stomp preset a name.');
                if (! s.stomp.presets.includes (c.name)) s.stomp.presets = s.stomp.presets.concat ([c.name]).sort();
                s.stomp.preset = c.name; s.stomp.edited = false; return ok ('Saved as "' + c.name + '".');
            case 'stomp.load':
                if (! s.stomp.presets.includes (c.name)) return fail ('There is no stomp preset called "' + c.name + '".');
                s.stomp.preset = c.name; s.stomp.edited = false; return ok ('Stomp sound "' + c.name + '".');
            case 'stomp.song':
                if (c.name && ! s.stomp.presets.includes (c.name)) return fail ('There is no stomp preset called "' + c.name + '".');
                if (c.default) s.stomp.songDefault = c.name; else s.stomp.song = c.name;
                return ok (c.name ? 'Stomp sound "' + c.name + '" for ' + (c.default ? 'every song without its own.' : 'this song.') : 'No stomp sound of its own for this song.');
            case 'exp.learn':           expd.learning = true; return ok();
            case 'exp.done':
                if (! expd.learning) return fail ('Learn is not running.');
                expd.learning = false; expd.since = now(); s.exp.set = true; s.exp.toeSwitch = true;
                return ok ('Learned: controller 11 on channel 1 from \'EV-1-WL\', heel at 0 and toe at 127. Toe switch: controller 12. If it works backwards, press Swap.');
            case 'exp.swap':
            case 'exp.forget':
                if (expd.learning) return fail ('Press Done first.');
                if (! s.exp.set) return fail ('No expression pedal is set up.');
                if (op === 'exp.forget') { s.exp.set = false; s.exp.toeSwitch = false; }
                return ok();
            case 'knob':                return knob (c.do);
            case 'tuner.on':            tuner.on = !! c.on; tuner.since = now(); tunerChannels(); return ok();
            case 'tuner.set':
            {
                const t = s.tuner, k = c.key;
                if (k === 'socket') t.socket = Math.round (num (c.value, -1, 31)); else if (k === 'reference') t.reference = num (c.value, t.minReference, t.maxReference);
                else if (k === 'mutes') { t.mutes = !! c.value; t.silence = t.mutes ? 'guitars' : 'nothing'; }
                else if (k === 'silence') { if (! ['guitars', 'main', 'nothing'].includes (c.value)) return fail ('The tuner can silence "guitars", "main" or "nothing".'); t.silence = c.value; t.mutes = c.value !== 'nothing'; }
                else if (k === 'fullScreen') t.fullScreen = !! c.value;
                else if (k === 'monitors') t.monitors = !! c.value;
                else if (k === 'channel') { if (! String (c.name || '').trim()) return fail ('Which channel?'); tuner.byHand[String (c.name).trim().toLowerCase()] = !! c.value; tunerChannels(); }
                else return fail ('The tuner has no "' + k + '".');
                return ok();
            }
            case 'mix.on':              m.on = !! c.on; recFiles(); return ok();
            case 'mix.guardReset':      return fail ('The mixer has not silenced itself, so there is nothing to reset.');
            case 'mix.muteIn':
                if (c.on && ! m.on) return fail ('The mixer is off, so there is nothing to mute here.');
                m.inMute = !! c.on;
                return ok (m.inMute ? 'Inputs muted. Loops, break music and Bluetooth carry on.' : 'Inputs live again.');
            case 'mix.phantomGo':
                return fail ('No 48 V is waiting to be switched on.');     // the pretend rig has no interface it can set, so it never asks
            case 'mix.direct':
            {
                // Festival direct outs (Mixer::setDirectOut, 18 Dec 2026): channel c alone on one of the eight output signals, with the venue.
                if (! m.rigSockets) return fail ('Direct outs are set on the rig\'s own sockets. This interface is the test one: use the laptop\'s Mixer tab.');
                const ch = m.channels[c.c], socket = Number (c.socket) || 0;
                if (! ch) return fail ('There is no channel with that number.');
                if (! Number.isInteger (socket) || socket < 0 || socket > 8) return fail ('There is no output socket with that number.');
                if (socket && ch.iem) return fail ('An IEM channel copies a voice for the in-ears. Give the voice\'s own channel the direct out.');
                const main = m.outputs[0];
                if (socket && socket <= 4 && main.connected && socket >= main.socket && socket <= main.socket + (main.pair ? 1 : 0))
                    return fail (m.outSockets[socket - 1] + ' has the main mix on it. Set the main mix\'s To to None (direct outs only), or to one other socket, to free it.');
                m.channels.forEach ((d) => { if (d === ch || (socket && d.direct === socket)) d.direct = 0; });
                ch.direct = socket;
                if (socket && socket <= 4)
                    m.outputs.forEach ((y, j) => { if (j > 0 && ! y.ears && y.socket > 0 && socket >= y.socket && socket <= y.socket + (y.pair ? 1 : 0)) { y.socket = 0; y.connected = false; } });
                directsNow();
                m.venueChanged = true;
                return ok (! socket ? 'Direct out off.' : 'Direct out on ' + m.outSockets[socket - 1] + '.' + (socket > 4 ? ' In-ears ' + (socket <= 6 ? 1 : 2) + ' is off while it is there.' : ''));
            }
            case 'mix.foh':
                if (! m.foh) m.foh = { level: 0, mute: false };
                if (c.key === 'level') { m.foh.level = Math.max (-90, Math.min (10, Number (c.value) || 0)); return ok(); }
                if (c.key === 'mute')
                {
                    if (c.value && ! m.on) return fail ('The mixer is off, so there is nothing to mute here.');
                    m.foh.mute = !! c.value;
                    return ok (m.foh.mute ? 'FOH muted: the main mix and the fills are silent, break music too. The monitors and in-ears stay live.' : 'FOH live again.');
                }
                return fail ('The FOH fader has no "' + c.key + '".');
            case 'rec.start':
                if (rec.on) return fail ('It is already recording.');
                if (mp.on) return fail ('The master player has a recording open: close it first (it stands in for the recording mix).');
                recFiles();
                if (! m.rec.files.length) return fail ('Nothing is set to be recorded. Give at least one channel a record point.');
                rec.on = true; rec.since = now(); rec.files = m.rec.files.length; rec.folder = 'a pretend folder (the demo writes no files)';
                return ok ('Recording ' + rec.files + ' files. (The demo only pretends.)');
            case 'rec.stop':
                if (! rec.on) return fail ('It is not recording.');
                rec.sec = Math.round ((now() - rec.since) / 1000); rec.on = false;
                st().recordings.list.unshift ({ name: stamp(), files: rec.files, min: Math.round (rec.sec / 6) / 10, gb: Math.round (rec.sec * rec.files * 0.000144 * 100) / 100, kept: false, copied: false, check: m.rec.check || m.channels.some ((ch) => ch.on && ch.rec === 'raw') ? 5 : 0 });
                return ok ('Saved ' + rec.files + ' files. (The demo only pretends: nothing was written.)');
            case 'check.start':
            {
                const x = recOf (c.name);
                if (! x) return fail ('There is no recording called "' + c.name + '".');
                if (! (x.check > 0)) return fail ('This recording has no raw files, so it cannot be played back as a soundcheck.');
                const len = Math.max (3, Math.round (x.min * 60)), names = st().songs.slice (0, 3).map ((y) => y.name);
                const kept = vsc && vsc.name === x.name ? { moves: vsc.moves, movesBefore: vsc.movesBefore } : {};      // a recording's moves stay with it
                vsc = { on: true, name: x.name, since: now(), len, loops: c.loops !== false, from: 0, paused: false, at: 0, repeat: false, moves: kept.moves, movesBefore: kept.movesBefore,
                        songs: names.map ((song, i) => { const t = Math.round (len * i / names.length); return { t, b: t, lo: t, hi: t + Math.round (len / names.length * 0.3), song }; }), said: '' };
                // Loop blocks: a pretend set for each song (a guitar loop and its overdub, a bass line, a vocal loop).
                vsc.blocks = [];
                vsc.songs.forEach ((s, i) =>
                {
                    const span = (i + 1 < vsc.songs.length ? vsc.songs[i + 1].t : len) - s.t;
                    [['Acoustic', 1, 1, 0.12, false], ['Acoustic', 1, 2, 0.24, false], ['Bass', 2, 1, 0.36, true], ['Vocal', 3, 1, 0.52, false]].forEach ((b) =>
                        vsc.blocks.push ({ id: vsc.blocks.length, tr: b[1], layer: b[2], bass: b[4], t: Math.round ((s.t + span * b[3]) * 10) / 10, a: Math.round ((s.t + span * b[3]) * 10) / 10, len: b[1] === 3 ? 16 : 8, bar: 2, name: b[0], under: false }));
                });
                vsc.round = null;
                return ok ('Playing ' + x.name + ' through the rig. (The demo only pretends: nothing is heard.)');
            }
            // Loop blocks (29 Dec 2026): a loop, or a stretch of the song, going round (the demo only moves a playhead).
            case 'check.block':
            case 'check.section':
            {
                if (! vsc.on && ! vsc.paused) return fail ('Start the recording\'s soundcheck first: its loops are listed once it is in the player.');
                if (vsc.rec) return fail ('A soundcheck is being recorded again. Finish that first.');
                const b = (vsc.blocks || []).find ((y) => y.id === Number (c.id));
                if (c.op === 'check.block' && ! b) return fail ('That loop is not in this recording\'s list.');
                if (vsc.on) { vsc.at = checkPos (now()); vsc.on = false; vsc.paused = true; }
                const longest = (vsc.blocks || []).filter ((y) => y.under).reduce ((m, y) => (! m || y.len < m ? y.len : m), 0), turns = Math.max (1, Number (c.turns) || 1);     // the shortest ticked loop
                const from = b ? b.t : c.t !== undefined ? Number (c.t) : vsc.round ? vsc.round.from : vsc.at;
                const bars = ! b && longest ? Math.round (longest * turns / 2) : 0;       // the demo's bar is two seconds
                const span = b ? b.len : longest ? longest * turns : Math.max (1, Number (c.secs) || 8);
                vsc.round = { id: b ? b.id : -1, from, len: span, since: now(), turns: b || ! longest ? 0 : turns,
                              said: b ? 'Looping track ' + b.tr + (b.layer > 1 ? '\'s overdub ' + (b.layer - 1) : '\'s loop') + ' from the raw recording, through the sound as it is now.'
                                      : 'Looping ' + span.toFixed (1) + ' seconds of the song' + (bars ? ': ' + bars + ' bars.' : '.') };
                return ok (vsc.round.said);
            }
            case 'check.under':
            {
                const b = (vsc.blocks || []).find ((y) => y.id === Number (c.id));
                if (b) b.under = c.on !== false;
                return ok();
            }
            case 'check.blockStop':
                if (! vsc.round) return fail ('Nothing is looping.');
                vsc.round = null;
                return ok ('Stopped. Play goes back to the song.');
            case 'check.stop':
                if (! vsc.on && ! vsc.paused) return fail ('No soundcheck is playing.');
                vsc.round = null;
                if (vsc.rec) { vsc.made = stamp(); st().recordings.list.unshift ({ name: vsc.made, files: 13, min: 0.5, gb: 0.1, kept: false, copied: false, check: 5, pre: true, masters: 0 }); }
                vsc.on = false; vsc.paused = false; vsc.repeat = false; vsc.rec = false; vsc.movesOn = false;
                return ok ('Stopped. The sockets hear what is plugged in again.');
            // The soundcheck controls (18 Dec 2026): the same answers as src/SoundcheckDeck.cpp, on a pretend recording.
            case 'check.pause':
                if (vsc.round) { vsc.round = null; return ok ('Stopped. Play goes back to the song.'); }
                if (vsc.paused) return fail ('It is already paused.');
                if (! vsc.on) return fail ('No soundcheck is playing.');
                if (vsc.rec) { vsc.rec = false; vsc.made = stamp(); st().recordings.list.unshift ({ name: vsc.made, files: 13, min: 0.5, gb: 0.1, kept: false, copied: false, check: 5, pre: true, masters: 0 }); }
                vsc.at = checkPos (now()); vsc.on = false; vsc.paused = true; vsc.said = 'Paused. The sockets hear what is plugged in until Play.';
                return ok (vsc.said);
            case 'check.play':
                if (! vsc.paused) return fail (vsc.on ? 'It is already playing.' : 'No soundcheck is paused.');
                vsc.round = null;
                vsc.from = vsc.at; vsc.since = now(); vsc.on = true; vsc.paused = false; vsc.said = 'Playing on from where it was paused.';
                return ok (vsc.said);
            case 'check.song':
            case 'check.next':
            case 'check.prev':
            {
                if (! vsc.on && ! vsc.paused) return fail ('No soundcheck is playing.');
                const pos = vsc.on ? checkPos (now()) : vsc.at, m = checkSong (pos);
                const to = c.op === 'check.song' ? Number (c.n) : c.op === 'check.next' ? (m + 1) % vsc.songs.length : (m > 0 && pos - vsc.songs[m].t < 3 ? m - 1 : m);
                if (! (to >= 0 && to < vsc.songs.length)) return fail ('There is no song ' + (Number (c.n) + 1) + ' in this recording.');
                return checkGo (to);
            }
            // A song's start, moved (held between where the song was opened and its first looper press), and the listening cursor.
            case 'check.startAt':
            {
                if (! vsc.on && ! vsc.paused) return fail ('No soundcheck is playing.');
                if (vsc.rec) return fail ('A recording of this soundcheck is running. Stop it first.');
                const x = vsc.songs[Number (c.n)];
                if (! x) return fail ('There is no song ' + (Number (c.n) + 1) + ' in this recording.');
                const want = c.t === undefined ? x.lo : Number (c.t);
                x.b = Math.min (x.hi, Math.max (x.lo, want));
                const said = want > x.hi + 0.05 ? 'The start can not go past this song\'s first looper press.'
                           : x.b - x.lo < 0.05 ? 'The start is where the song was opened.' : 'The start is ' + (x.b - x.lo).toFixed (1) + ' s after the song was opened.';
                if (c.play) { checkGo (Number (c.n)); vsc.said = said; }
                return ok (said);
            }
            // Moves remembered between passes of a remix (the demo only counts them: a fader moved while Rec runs is one move).
            case 'check.moves':
                if (c.on && ! vsc.on && ! vsc.paused) return fail ('No soundcheck is playing.');
                if (c.on !== undefined) vsc.movesOn = !! c.on;
                if ((c.undo || c.clear) && vsc.rec) return fail ('A recording is running. Stop it first.');
                if (c.undo) { if (! vsc.movesBefore) return fail ('There is no pass to take back.'); vsc.moves = vsc.movesBefore; vsc.movesBefore = null; }
                else if (c.clear) { vsc.movesBefore = (vsc.moves || []).length ? vsc.moves : null; vsc.moves = []; }
                return ok ((vsc.moves || []).length + ((vsc.moves || []).length === 1 ? ' move remembered.' : ' moves remembered.'));
            case 'check.listen':
                if (! vsc.on && ! vsc.paused) return fail ('No soundcheck is playing.');
                if (vsc.rec) return fail ('A recording of this soundcheck is running. Stop it first.');
                vsc.from = Math.min (Math.max (0, vsc.len - 0.5), Math.max (0, Number (c.t) || 0)); vsc.since = now(); vsc.at = vsc.from; vsc.on = true; vsc.paused = false; vsc.listen = true;
                vsc.said = 'Listening from here with the loops left out. Go back to the song\'s start for the loops.';
                return ok (vsc.said);
            case 'check.repeat':
                vsc.repeat = c.on !== false;
                vsc.said = vsc.repeat ? 'Repeat: this song starts again at its end.' : 'Repeat off: it plays on into the next song.';
                return ok (vsc.said);
            // The soundcheck controls' Rec (28 Dec 2026): the soundcheck from its start, once, recorded as a new recording.
            case 'check.rec':
            {
                const x = recOf (c.name || vsc.name);
                if (! x) return fail ('There is no recording called "' + (c.name || vsc.name) + '".');
                if (rec.on) return fail ('A recording is running already.');
                if (mp.on) return fail ('Close the master player first.');
                if (c.now)
                {
                    if (! vsc.on || vsc.rec) return fail ('Play the soundcheck first, then press Rec where the recording should begin.');
                    if (vsc.listen) return fail ('The loops are left out while listening. Go back to the song\'s start, then press Rec.');
                    const next = (vsc.songs || []).find ((y) => y.t > vsc.at + 0.05);
                    vsc.rec = true; vsc.movesPass = false; vsc.recFrom = vsc.at; vsc.recTo = next ? next.t : vsc.len; vsc.made = '';
                    return ok ('Recording from here' + (c.stems === 'raw' ? ', with raw stems' : c.stems === 'layers' ? ', with a stem for every loop' : c.stems ? ', with stems' : '') + '. It stops at the end of this song, or press Rec again. (The demo only pretends.)');
                }
                const len = Math.max (3, Math.round (x.min * 60)), names = st().songs.slice (0, 3).map ((y) => y.name);
                const songs = names.map ((song, i) => { const t = Math.round (len * i / names.length); return { t, b: t, lo: t, hi: t + Math.round (len / names.length * 0.3), song }; });
                const n = Number (c.song), one = n >= 0 && n < songs.length;
                const from = one ? songs[n].t : 0, to = one && n + 1 < songs.length ? songs[n + 1].t : len;
                vsc = { on: true, name: x.name, since: now(), len, loops: true, from, paused: false, at: from, repeat: false, rec: true, recFrom: from, recTo: to, songs, said: '', made: '' };
                return ok ((one ? 'Recording song ' + (n + 1) + ' of ' + x.name + ' again through the mix as it is now' : 'Recording ' + x.name + ' again through the mix as it is now, from its start')
                           + (c.stems === 'raw' ? ', with raw stems' : c.stems === 'layers' ? ', with a stem for every loop' : c.stems ? ', with stems' : '') + '. It stops at the end. (The demo only pretends.)');
            }
            case 'check.recStop':
                if (! vsc.rec) return fail ('No soundcheck is being recorded.');
                vsc.rec = false; vsc.made = stamp();
                st().recordings.list.unshift ({ name: vsc.made, files: 13, min: Math.max (0.1, Math.round ((vsc.at - vsc.recFrom) / 6) / 10), gb: 0.1, kept: false, copied: false, check: 5, pre: true, masters: 0 });
                return ok ('Stopped. Keep it or discard it?');
            case 'check.keep':
            case 'check.discard':
            {
                if (! vsc.made) return fail ('No new recording is waiting for an answer.');
                const made = vsc.made; vsc.made = '';
                if (c.op === 'check.discard') st().recordings.list = st().recordings.list.filter ((y) => y.name !== made);
                return ok (c.op === 'check.keep' ? 'Kept ' + made + '.' : 'Discarded ' + made + '.');
            }
            case 'master.discard':
            {
                if (mp.rec) return fail ('It is still being written. Stop it first.');
                if (! mp.file) return fail ('There is no master to discard.');
                const name = mp.file; mp.file = '';
                const x = recOf (mp.name); if (x && x.masters > 0 && ! /cut short/.test (name)) x.masters--;
                if (x && x.masterList) x.masterList = x.masterList.filter ((m) => m.file !== name);
                mp.said = 'Discarded ' + name + '.';
                return ok (mp.said);
            }
            // The master player (28 Dec 2026): the same answers as src/MasterPlayer.cpp, on a pretend recording.
            case 'master.open':
            {
                const x = recOf (c.name);
                if (! x) return fail ('There is no recording called "' + c.name + '".');
                if (rec.on) return fail ('Stop the recording first: the player stands in for the recording mix.');
                if (vsc.on || vsc.paused) return fail ('Stop the soundcheck first.');
                if (! x.pre) return fail ('This recording has no "Recording mix before mastering" file, so it cannot be mastered again. Recordings made from build 830 on have one.');
                const len = Math.max (3, Math.round (x.min * 60)), names = st().songs.slice (0, 5).map ((y) => y.name);
                mp = { on: true, name: x.name, len, pos: 0, from: 0, since: now(), play: false, a: 0, b: 0, loop: false, rec: false, file: '',
                       songs: names.map ((song, i) => ({ t: Math.round (len * i / names.length * 10) / 10, song })), said: 'Opened ' + x.name + ' to master again. Paused at the start.' };
                studio.on = true;
                return ok (mp.said + ' Heard on OUT 1 and 2 until Close.');
            }
            case 'master.peaks':
            {
                const bins = [], songs = mp.on ? mp.songs : [];
                for (let i = 0; i < 600; i++)
                {
                    const sec = (i + 0.5) / 600 * (mp.len || 1), k = songs.findIndex ((x, j) => sec >= x.t && (j + 1 >= songs.length || sec < songs[j + 1].t));
                    const into = k >= 0 ? sec - songs[k].t : 0, gap = into < 4 ? into / 4 : 1;
                    const shape = 0.45 + 0.25 * Math.sin (sec / 23 + k) + 0.12 * Math.sin (sec * 1.7) + 0.08 * Math.sin (sec * 7.3 + k * 2);
                    bins.push (Math.round (Math.max (0.02, Math.min (0.98, shape * gap)) * 1000) / 1000);
                }
                return { ok: true, note: '', master: { ready: true, peaks: mp.on ? bins : [], songs } };
            }
            case 'master.close':
                if (! mp.on) return fail ('No recording is open in the master player.');
                mp = { on: false, said: '', file: mp.file };
                studio.on = false;
                return ok ('Closed. The recording mix is the live mix again.');
            case 'master.play': case 'master.pause': case 'master.seek': case 'master.section': case 'master.loop': case 'master.rec': case 'master.stop':
            {
                if (! mp.on) return fail ('No recording is open in the master player.');
                const t = now(), here = () => (mp.pos || 0);
                if (c.op === 'master.play') { if (here() >= mp.len - 0.05) mp.pos = mp.b > mp.a ? mp.a : 0; mp.from = here(); mp.since = t; mp.play = true; mp.said = 'Playing from ' + here().toFixed (1) + ' s.'; }
                if (c.op === 'master.pause') { if (mp.rec) { mp.rec = false; mp.file += ' (cut short)'; } mp.play = false; mp.said = 'Paused at ' + here().toFixed (1) + ' s.'; }
                if (c.op === 'master.seek' && ! mp.rec) { mp.pos = Math.max (0, Math.min (mp.len, Number (c.t) || 0)); mp.from = mp.pos; mp.since = t; mp.said = 'At ' + mp.pos.toFixed (1) + ' s.'; }
                if (c.op === 'master.section' && ! mp.rec)
                {
                    let a = Math.max (0, Math.min (mp.len, Number (c.a) || 0)), b = Math.max (0, Math.min (mp.len, Number (c.b) || 0));
                    if (b < a) [a, b] = [b, a];
                    if (b - a < 0.25) a = b = 0;
                    mp.a = a; mp.b = b; if (! (b > a)) mp.loop = false;
                    mp.said = b > a ? 'Section ' + a.toFixed (1) + ' to ' + b.toFixed (1) + ' s.' : 'Section cleared.';
                }
                if (c.op === 'master.loop' && ! mp.rec) { mp.loop = c.on !== false && mp.b > mp.a; mp.said = mp.loop ? 'The section goes round and round.' : 'Plays on past the section.'; }
                if (c.op === 'master.rec')
                {
                    if (mp.rec) return fail ('A master is being written already.');
                    const d = new Date(), two = (n) => String (n).padStart (2, '0');
                    mp.recFrom = mp.b > mp.a ? mp.a : 0; mp.recTo = mp.b > mp.a ? mp.b : mp.len;
                    mp.file = 'Master ' + d.getFullYear() + '-' + two (d.getMonth() + 1) + '-' + two (d.getDate()) + ' ' + two (d.getHours()) + '-' + two (d.getMinutes()) + '-' + two (d.getSeconds())
                              + (mp.b > mp.a ? ' (' + Math.round (mp.a) + ' to ' + Math.round (mp.b) + ' s)' : '') + '.wav';
                    mp.rec = true; mp.pos = mp.recFrom; mp.from = mp.recFrom; mp.since = t; mp.play = true; mp.said = 'Writing ' + mp.file + '.';
                }
                if (c.op === 'master.stop' && mp.rec) { mp.rec = false; mp.play = false; mp.file = mp.file.replace ('.wav', ' (cut short).wav'); mp.said = 'Stopped early: ' + mp.file + '.'; }
                return ok (mp.said);
            }
            case 'recs.client':
            {
                const x = recOf (c.name);
                if (! x) return fail ('No such recording.');
                if (rec.on) return fail ('Stop the recording first: the client copy is made when nothing is being recorded.');
                if (mp.rec) return fail ('Wait for the master to finish first.');
                const list = x.masterList || [];
                if (! list.length) return fail ('This recording has no master yet: Remaster it first.');
                const m = c.file ? list.find ((y) => y.file === c.file) : list[list.length - 1];
                if (! m) return fail ('That master is not on the drive any more.');
                if (cc.on) return fail ('A client copy is already being made. Wait for it to finish.');
                const songs = st().songs || [], song = (songs[list.indexOf (m) % Math.max (1, songs.length)] || {}).name || 'Whole recording';
                cc = { on: true, since: now(), rec: x.name, master: m.file, name: song + ' - ' + x.name.slice (0, 10) + '.mp3', result: '', file: cc.file };
                return ok ('Making ' + cc.name.replace (/\.mp3$/, '') + '. It takes a minute or two.');
            }
            case 'recs.keep':
            {
                const x = recOf (c.name);
                if (! x) return fail ('There is no recording called "' + c.name + '".');
                x.kept = c.on !== false;
                return ok();
            }
            case 'recs.delete':
            {
                const x = recOf (c.name);
                if (! x) return fail ('There is no recording called "' + c.name + '".');
                if (x.kept) return fail ('This recording is kept. Switch Keep off first if it really should go.');
                if (vsc.on && vsc.name === x.name) return fail ('It is playing as a soundcheck. Stop the soundcheck first.');
                st().recordings.list = st().recordings.list.filter ((y) => y !== x);
                return ok ('Deleted ' + x.name + '. (The demo only pretends.)');
            }
            case 'recs.clear':
            {
                const all = st().recordings.list, stay = all.filter ((x) => x.kept || (c.copied !== false && ! x.copied) || (vsc.on && vsc.name === x.name));
                st().recordings.list = stay;
                return ok ('Cleared ' + (all.length - stay.length) + (all.length - stay.length === 1 ? ' recording.' : ' recordings.') + ' ' + stay.filter ((x) => x.kept).length + ' kept.');
            }
            case 'recs.copy':
            {
                if (usb.on) return fail ('A copy is already running.');
                if (rec.on) return fail ('Stop the recording first: a USB drive at work can make the sound click.');
                if (vsc.on) return fail ('Stop the soundcheck first: a USB drive at work can make the sound click.');
                if (c.drive !== 'USB STICK') return fail ('There is no drive called "' + c.drive + '".');
                const names = (c.names && c.names.length ? c.names : st().recordings.list.filter ((x) => ! x.copied).map ((x) => x.name)).filter ((n) => recOf (n));
                if (! names.length) return fail ('Every recording has already been copied.');
                usb = { on: true, since: now(), names, result: '', ms: 6000 };
                return ok ('Copying. Leave the drive in until it says it has finished.');
            }
            case 'backup.make':
            {
                if (bk.on) return fail ('A backup or restore is already running.');
                if (rec.on) return fail ('Stop the recording first: a USB drive at work can make the sound click.');
                if (! st().backup.places.some ((p) => p.name === c.place)) return fail ('There is no drive called "' + c.place + '". Is it plugged in?');
                bk = { on: true, since: now(), ms: 4000, kind: 'make', place: c.place, name: '', result: '' };
                return ok ('Backing up. Leave the drive in until it says it has finished.');
            }
            case 'backup.restore':
            {
                if (bk.on) return fail ('A backup or restore is already running.');
                const place = st().backup.places.find ((p) => p.name === c.place);
                if (! place) return fail ('There is no drive called "' + c.place + '". Is it plugged in?');
                if (! place.list.some ((x) => x.name === c.name)) return fail ('There is no finished backup called "' + c.name + '" on "' + c.place + '".');
                bk = { on: true, since: now(), ms: 3000, kind: 'restore', place: c.place, name: c.name, result: '' };
                return ok ('Reading the backup. Nothing changes until the app starts again.');
            }
            case 'backup.cancelRestore':
                if (! st().backup.pending) return fail ('No restore is waiting.');
                st().backup.pending = '';
                return ok();
            case 'backup.cancel':
                bk.on = false; bk.result = 'It stopped and nothing was kept: It was stopped.';
                return ok();
            case 'backup.restart':
            {
                if (bk.on) return fail ('Wait for the copy to finish first.');
                const b = st().backup;
                if (b.pending)
                {
                    const local = b.places.find ((p) => ! p.usb);
                    const kept = 'Before restore ' + stamp();
                    local.list.unshift ({ name: kept, files: 214, mb: 41.7, made: 'just now', build: st().build });
                    b.atStart = 'Put back the backup "' + b.pending + '" (214 files). What was there before is kept on this computer as "' + kept + '".';
                    b.pending = '';
                }
                bk.result = '';
                return ok ('Restarting. The screen comes back in a few seconds. (The demo only pretends.)');
            }
            case 'start.reset':
                heardFrom = now();
                return ok();
            case 'health.log':
            {
                // A pretend month: clean days, and one with a dropout and a busy spell, as src/HealthLog.cpp would list them.
                const days = [];
                for (let i = 0; i < 9; i++)
                {
                    const d = new Date (Date.now() - i * 2 * 86400000);
                    days.push ({ d: d.getFullYear() + '-' + String (d.getMonth() + 1).padStart (2, '0') + '-' + String (d.getDate()).padStart (2, '0'),
                                 h: [0.4, 3.6, 2.1, 4.2, 1.0, 3.3, 2.8, 4.0, 3.1][i], drop: i === 3 ? 1 : 0, hot: i === 3 ? 4 : 0, peak: [38, 52, 47, 93, 41, 55, 49, 51, 44][i], starts: 1, crash: 0 });
                }
                return { ok: true, note: '', log: { can: true, rising: false, text: 'Last 7 days: 1 dropout in 10.3 hours of running, 4 seconds close to overload. The 30 days before: no dropouts in 14.2 hours.', days } };
            }
            case 'screens.send':
                return ok (c.on ? 'Sending to the board\'s screens is on. (The demo only pretends.)' : 'Sending to the board\'s screens is off.');
            case 'health.testDay':
                return ok();        // the demo's history is made up afresh at each ask: nothing to mark
            case 'health.test':
                warnUntil = now() + 10000;
                return ok();
            case 'bright.mode':
                if (! dim.modes[c.mode]) return { ok: false, error: 'That is not one of Day, Night and Saver.' };
                dim.mode = c.mode;
                dim.awakeUntil = 0;
                return ok ({ day: 'Day', night: 'Night', saver: 'Saver' }[c.mode] + ': main screen ' + dim.modes[c.mode].main + ', switch screens ' + dim.modes[c.mode].sw + '.');
            case 'bright.set':
            {
                const level = Math.max (10, Math.min (100, Math.round (Number (c.value) || 0)));
                if (c.what === 'main')          { dim.modes[dim.mode].main = level; dim.awakeUntil = 0; }
                else if (c.what === 'sw')       dim.modes[dim.mode].sw = level;
                else if (c.what === 'wake')     dim.wake = !! c.value;
                else if (c.what === 'wakeSec')  dim.wakeSec = Math.max (3, Math.min (120, Math.round (Number (c.value) || 10)));
                else if (c.what === 'mainHow' && ['picture', 'ddc', 'wire'].includes (c.value))   dim.mainHow = c.value;
                else if (c.what === 'swHow' && ['picture', 'backlight'].includes (c.value))       dim.swHow = c.value;
                else if (c.what === 'auto' && ['off', 'sunset', 'time'].includes (c.value))       dim.auto = c.value;
                else if (c.what === 'nightAt')  dim.nightAt = Math.max (0, Math.min (1439, Math.round (Number (c.value) || 0)));
                else if (c.what === 'saverAuto') dim.saverAuto = !! c.value;
                else if (c.what === 'lat' || c.what === 'lon') { /* the pretend rig stays in Hobart */ }
                else return { ok: false, error: 'That cannot be set for the screens\' brightness.' };
                return ok();
            }
            case 'bright.wake':
                if (dim.wake && dim.modes[dim.mode].main < dim.modes.day.main) dim.awakeUntil = now() + dim.wakeSec * 1000;
                return ok();
            case 'clock.shift':
                clockShift = Math.max (-840, Math.min (840, clockShift + (Number (c.min) || 0)));
                return ok();
            case 'clock.reset':
                clockShift = 0;
                return ok ('The clock shows the computer\'s own time.');
            // The latency test and glitch check from afar (11 Dec 2026): the pretend rig has no interface to test.
            case 'audio.open':
            case 'audio.rate':          // the emergency rate switch (12 Dec 2026)
            case 'audio.inputs':        // the Scarlett's input layout (12 Dec 2026)
            case 'audio.latency':
            case 'audio.glitch':
                return { ok: false, error: 'The demo has no interface to test.' };
            case 'audio.tests':
                return Object.assign (ok(), { tests: { measuring: false, status: '', rate: 96000, buffer: 64, ins: 16, outs: 16, latency: [], glitch: { on: false, state: 'off' } } });
            case 'wifi.show':           // the rig's own Wi-Fi password (13 Dec 2026): the demo makes one up
                return Object.assign (ok(), { name: 'GigRig', password: demoWifiPassword, code: '' });
            case 'wifi.hotspot':
                return ok ('The rig\'s own Wi-Fi comes on in a few seconds (the demo only pretends).');
            case 'wifi.home':
                return ok ('Back to the home Wi-Fi in a few seconds (the demo only pretends).');
            case 'wifi.password':
                if (! c.password || c.password.length < 8) return { ok: false, error: 'The password needs at least 8 letters.' };
                demoWifiPassword = c.password;
                return ok ('Password changed. The hotspot uses it from its next start.');
            case 'spare.mark':
                if (spareCopy) return { ok: false, error: 'A copy is already running.' };
                if (st().record && st().record.on) return { ok: false, error: 'Stop the recording first: a drive hard at work can make the sound click.' };
                spareCopy = performance.now();
                return ok ('Copying to the spare drive. It takes a few minutes; carry on, but not during a set.');
            case 'recover.keep':
                keepLoops = c.on !== false;
                return ok (keepLoops ? 'Finished loops are kept, ready to come back after a crash.' : 'Loops are not kept: after a crash the song comes back, the loops do not.');
            case 'notes.set':
                st().notes = String (c.text || '').slice (0, 20000);
                return ok ('Notes saved.');
            case 'recs.cancel':
                usb.on = false; usb.result = 'The copy stopped: The copy was stopped.';
                return ok();
            case 'rec.set':
                if (c.key === 'studio') { studio.on = !! c.value; return ok (studio.on ? 'Studio: OUT 1 and 2 play the recording mix at the Speakers level. Nothing of the venue is changed.' : 'Studio off: OUT 1 and 2 play what the venue puts there again.'); }
                if (c.key === 'studioDb') { studio.db = Math.max (-60, Math.min (6, Number (c.value) || 0)); return ok(); }
                if (c.key === 'phone') { m.rec.phone = !! c.value; return ok(); }          // kept by the rig, not the act
                if (c.key === 'lufs') return ok ('The loudness meter starts afresh.');        // the pretend rig measures nothing
                if (c.key === 'order') { m.rec.stdOrder = m.rec.stdOrder || m.rec.order; m.rec.order = c.value === 'standard' ? m.rec.stdOrder : c.value; m.rec.orderStd = c.value === 'standard'; return ok(); }   // the pretend rig keeps the act's order
                if (c.key === 'watch') return ok();                                             // the Rec mix page is open: nothing to keep working here
                if (c.key === 'hear') { m.rec.hear = !! c.value; return ok (m.rec.hear ? 'The main speakers play the recording mix, at the main\'s level.' : 'The main speakers play the main mix again.'); }     // never saved
                if (c.key === 'phoneDb') { m.rec.phoneDb = Math.max (m.rec.phoneMin ?? -40, Math.min (m.rec.phoneMax ?? 12, Number (c.value) || 0)); return ok(); }
                if (c.key === 'level') m.rec.level = level (c.value);
                else if (['main', 'mix', 'fx', 'check'].includes (c.key)) { m.rec[c.key] = !! c.value; recFiles(); }
                else return fail ('The recorder has no "' + c.key + '".');
                m.actChanged = true;
                return ok();
            case 'mix.ch':
            {
                const ch = m.channels[c.c], k = c.key;
                if (! ch) return fail ('There is no channel with that number.');
                if (vsc.rec && vsc.on && (['fader', 'mute', 'pan', 'recLevel', 'recPan'].includes (k) || /^fx\d$/.test (k))) noteMove ('ch ' + c.c + ' ' + k);
                if (k === 'fader') ch.fader = level (c.value); else if (k === 'mute') ch.mute = !! c.value; else if (k === 'pan') ch.pan = num (c.value, -1, 1);
                else if (k === 'trim') ch.trim = num (c.value, -24, 24);
                else if (k === 'gain') return fail ('The rig cannot set this interface\'s Gain. Set it on the interface itself and use Trim here.');     // the pretend rig has no control, like every rig but a Scarlett 4th gen on Linux
                else if (k === 'inst') return fail ('The rig cannot switch this interface\'s Inst. Use the INST button on the interface itself.');
                else if (k === 'air') return fail ('The rig cannot switch this interface\'s Air. Use the AIR button on the interface itself.');
                else if (k === 'auto') return fail ('The rig cannot switch this interface\'s Auto Gain. Use the AUTO button on the interface itself.');
                else if (k === 'safe') return fail ('The rig cannot switch this interface\'s Safe. Use the SAFE button on the interface itself.');
                else if (k === 'phantom') return fail ('The rig cannot switch this interface\'s 48 V. Use the 48V button on the interface itself.');
                else if (k === 'on') { ch.on = !! c.value; recFiles(); }
                else if (/^mon[01]$/.test (k)) ch.mon[Number (k[3])] = level (c.value); else if (/^fx[0-7]$/.test (k)) ch.fx[Number (k[2])] = level (c.value);
                else if (/^fill[0-3]$/.test (k)) { ch.fill = ch.fill || []; while (ch.fill.length < 4) ch.fill.push (m.offDb); ch.fill[Number (k[4])] = level (c.value); }
                else if (/^monTap[01]$/.test (k)) { ch.monTap = ch.monTap || [0, 0]; ch.monTap[Number (k[6])] = Math.round (num (c.value, 0, 1)); }
                else if (k === 'preTap') ch.preTap = Math.round (num (c.value, 0, 2));
                else if (/^fillTap[0-3]$/.test (k)) { ch.fillTap = ch.fillTap || [0, 0, 0, 0]; ch.fillTap[Number (k[7])] = Math.round (num (c.value, 0, 1)); }
                else if (k === 'iem') ch.iem = Math.round (num (c.value, 0, 2));
                else if (k === 'eq')            // the kind of EQ in the EQ's place (28 Dec 2026); each kind keeps its own settings
                {
                    const kinds = { curve: 'mixeq', console: 'consoleeq', program: 'programeq' }, type = kinds[c.value], at = 3;
                    if (! type) return fail ("A channel's EQ is curve, console or program.");
                    if ((ch.eq || 'curve') !== c.value)
                    {
                        const was = ch.strip[at];
                        ch.eqKept = ch.eqKept || {};
                        ch.eqKept[was.type] = was.v;
                        let v = ch.eqKept[type];
                        if (! v) { v = {}; ((st().types[type] || {}).params || []).forEach ((p) => { v[p.id] = p.def; }); }
                        ch.strip[at] = { type, on: was.on, v };
                        ch.eq = c.value;
                        m.actChanged = true;
                    }
                }
                else if (k === 'colour')        // the strip's own colour (23 Dec 2026); looks only
                {
                    if (c.value && ! GR.stripColours.some ((x) => x.id === c.value)) return fail ('That is not one of the strip colours.');
                    ch.colour = c.value || '';
                    m.actChanged = true;
                }
                else if (k === 'socket')
                {
                    const s = Math.round (Number (c.value));
                    if (! (s >= 0 && s <= 16)) return fail ("A channel's socket is a number from 1 to 16, or 0 for none.");
                    ch.socket = s;
                }
                else if (k === 'link')
                {
                    // As RemoteApi does it: the right side goes on a spare channel that is not in use (the next one along when that is one, else the last free spare).
                    const rightOf = (x) => x.link && x.right ? m.channels[x.right - 1] : null;
                    if (c.value && (ch.iem || ch.linked)) return fail ('This channel cannot be made stereo: it is an in-ear channel, or the right side of a stereo channel already.');
                    if (!! c.value !== !! ch.link)
                    {
                        if (c.value)
                        {
                            const free = (i) => { const x = m.channels[i]; return !! x && x.spare && i !== c.c && ! x.on && ! x.iem && ! x.link && ! x.linked; };
                            let at = free (c.c + 1) ? c.c + 1 : -1;
                            for (let i = m.channels.length - 1; at < 0 && i >= 0; --i) if (free (i)) at = i;
                            if (at < 0) return fail ('Every spare channel is in use. A stereo channel uses one of the three spare channels inside the rig for its right side: switch a spare channel off first (or make another stereo channel mono).');
                            const next = m.channels[at], keep = { name: next.name, actName: next.actName, spare: next.spare, socket: ch.socket && ch.socket < 16 ? ch.socket + 1 : 0 };
                            ch.link = true; ch.right = at + 1; ch.pan = -1;
                            Object.assign (next, JSON.parse (JSON.stringify (ch)), keep, { link: false, right: 0, linked: true, pan: 1 });
                        }
                        else
                        {
                            const next = rightOf (ch);
                            ch.link = false; ch.right = 0; ch.pan = 0;
                            if (next) { next.linked = false; next.pan = 0; if (next.spare) { next.on = false; next.socket = 0; } }
                        }
                    }
                    recFiles();
                }
                else if (k === 'compKey')
                {
                    const key = Math.round (Number (c.value));
                    if (! (key >= 0 && key <= m.channels.length) || key === c.c + 1) return fail ("A compressor's key is another channel's number, or 0 for none.");
                    ch.compKey = key;
                }
                else if (k === 'iemVerb' || k === 'iemVerbAmount' || k === 'iemVerbDecay')
                {
                    const v = ch.iemVerb = ch.iemVerb || { on: false, amount: 50, decay: 1 };
                    if (k === 'iemVerb') v.on = !! c.value; else if (k === 'iemVerbAmount') v.amount = num (c.value, 0, 100); else v.decay = num (c.value, 0.5, 5.5);
                }
                else if (k === 'recLevel') ch.recLevel = num (c.value, m.offDb, 12); else if (k === 'recPan') ch.recPan = num (c.value, -1, 1);
                else if (k === 'rec') { if (! m.rec.points.some ((p) => p.id === c.value)) return fail ('A channel can record "none", "raw", "effects", "looper" or "processed".'); ch.rec = c.value; recFiles(); }
                else return fail ('A channel has no "' + k + '".');
                inEarsNow();
                m.actChanged = true;
                return ok();
            }
            case 'mix.order':
            {
                // A channel's blocks in a new order (Rearrange): every place in its strip once. The rig warms it up and fades across.
                const ch = m.channels[c.c], o = c.order, n = ch ? ch.strip.length : 0;
                if (! ch) return fail ('There is no channel with that number.');
                if (! Array.isArray (o) || o.length !== n) return fail ('A channel\'s order needs all ' + n + ' of its blocks.');
                if (! o.every ((k, i) => Number.isInteger (k) && k >= 0 && k < n && o.indexOf (k) === i)) return fail ('That order leaves out a block or has one twice.');
                ch.order = o.slice();
                // A stereo pair is one channel: the right side follows.
                if (ch.link && m.channels[(ch.right || c.c + 2) - 1]) m.channels[(ch.right || c.c + 2) - 1].order = o.slice();
                m.channels.forEach ((l, i) => { if (l.link && (l.right || i + 2) - 1 === c.c) l.order = o.slice(); });
                return ok();
            }
            case 'mix.out':
            {
                const o = m.outputs[c.o];
                // Mixer::setRigSocket (Tom, 9 Dec 2026): one of the rig's four XLR sockets, and one socket, one mix. For the main mix
                // 0 is Out 1 + 2, and one socket is mono there.
                const rigSocket = (k, socket) =>
                {
                    const x = m.outputs[k];
                    if (k === 0 && x.monoSet === undefined) x.monoSet = !! x.mono;
                    if (k === 0) Object.assign (x, { connected: true }, socket >= 1 && socket <= 4 ? { socket, pair: false, mono: true } : { socket: 1, pair: true, mono: x.monoSet === undefined ? x.mono : x.monoSet });
                    else Object.assign (x, { socket, pair: false, mono: true, connected: socket > 0 });
                    const last = x.socket + (x.pair ? 1 : 0);
                    if (x.socket > 0)
                        m.outputs.forEach ((y, j) => { if (j > 0 && j !== k && ! y.ears && y.socket >= x.socket && y.socket <= last) { y.socket = 0; y.connected = false; } });
                };
                if (! o) return fail ('There is no output with that number.');
                if (c.key === 'level') o.level = level (c.value); else if (c.key === 'mute') o.mute = !! c.value;
                else if (c.key === 'inEars' && c.o > 0 && ! o.isFill && ! o.ears)
                {
                    if (m.rigSockets) return fail ('On this interface the in-ears are always on, on their own two sockets: there is nothing to switch.');
                    o.inEars = !! c.value; o.mono = ! o.inEars; o.pair = o.inEars;      // setMonitorInEars
                }
                else if (c.key === 'knob' && c.o > 0 && ! o.isFill && ! o.ears)
                {
                    // The MON knob (11 Dec 2026): it turns the in-ears output of this monitor while that one is on a socket.
                    o.knobEars = !! c.value;
                    const ears = m.outputs.find ((y) => y.ears === c.o);
                    o.knobTo = o.knobEars && ears && ears.connected ? m.outputs.indexOf (ears) : c.o;
                }
                else if (c.key === 'follow' && (o.isFill || ((c.o === 1 || c.o === 2) && ! o.ears))) o.follow = !! c.value;      // a monitor too (14 Dec 2026)
                else if (c.key === 'preFader' && c.o > 0) o.preFader = !! c.value;
                else if (c.key === 'mono')
                {
                    if (c.o !== 0) return fail ('Only the main mix has a Mono switch: every other output on the rig is one signal already.');
                    o.monoSet = !! c.value;
                    o.mono = o.monoSet || ! o.pair;
                }
                else if (c.key === 'socket')
                {
                    const socket = Number (c.value);
                    if (socket === -1 && c.o === 0 && m.rigSockets)         // the main mix on no socket (Mixer::setMainNoSocket)
                    {
                        Object.assign (o, { socket: 0, pair: false, mono: true, connected: false });
                        m.venueChanged = true;
                        return ok();
                    }
                    if (! Number.isInteger (socket) || socket < 0 || socket > 8) return fail ('There is no output socket with that number.');
                    if (m.rigSockets)
                    {
                        if (o.ears) return fail (o.kind + ' always goes out on its own in-ear socket.');
                        if (socket > 4) return fail ('The in-ear sockets belong to In-ears 1 and In-ears 2. Choose Out 1, Out 2, Out 3 or Out 4.');
                        const main = m.outputs[0];
                        if (c.o > 0 && socket > 0 && main.connected && socket >= main.socket && socket <= main.socket + (main.pair ? 1 : 0))
                            return fail (m.outSockets[socket - 1] + ' has the main mix on it. Set the main mix to Mono, or move it, to free that socket.');
                        rigSocket (c.o, socket);
                        // the latest choice wins: a direct out on the socket it now takes comes off (Mixer::setRigSocket)
                        { const x = m.outputs[c.o], last = x.socket + (x.pair ? 1 : 0);
                          m.channels.forEach ((d) => { if (d.direct && d.direct <= 4 && d.direct >= x.socket && d.direct <= last) d.direct = 0; }); }
                        directsNow();
                        m.venueChanged = true;
                        return ok();
                    }
                    o.socket = socket; o.connected = socket > 0;
                }
                else return fail ('An output has no "' + c.key + '".');
                inEarsNow();
                if (c.o === 0 || (o.isFill && ! o.ears)) m.venueChanged = true; else m.monitorsChanged = true;
                return ok();
            }
            case 'mix.fx':
            {
                const e = m.fx[c.f], k = c.key;
                if (! e) return fail ('There is no mixer effect with that number.');
                if (k === 'ret') e.ret = level (c.value); else if (k === 'on') { e.on = !! c.value; if (e.on && c.f < 4) e.spare = false; }
                else if (/^ear[01]$/.test (k))
                {
                    if (typeof c.value === 'string' && c.value !== 'monitor') return fail ('An effect\'s in-ear level is a number of dB, or "monitor" to follow the monitor\'s send.');
                    e.ear = e.ear || [null, null]; e.ear[Number (k[3])] = typeof c.value === 'string' ? null : level (c.value);
                }
                else if (k === 'duckKey') { const n = Number (c.value) || 0; if (n < 0 || n > m.channels.length) return fail ('An effect\'s duck key is a channel\'s number, or 0 for none.'); e.duckKey = n; }
                else if (k === 'duck') e.duck = num (c.value, 0, 24); else if (k === 'duckThresh') e.duckThresh = num (c.value, -60, 0); else if (k === 'duckRelease') e.duckRelease = num (c.value, 50, 2000);
                else if (k === 'reset') { e.name = 'FX ' + (c.f + 1); e.colour = ''; return ok ('FX ' + (c.f + 1) + ' is as a fresh slot starts. Save the act to keep it that way.'); }
                else if (k === 'remove')
                {
                    // Removed (1 Jan 2027): off, nothing sent to it, a plain slot again, and on no screen until + FX adds it.
                    e.on = false; e.spare = true; e.name = 'FX ' + (c.f + 1); e.colour = ''; e.song = false;
                    m.channels.forEach ((ch) => { ch.fx[c.f] = m.offDb; if (ch.fxSong) ch.fxSong[c.f] = false; });
                    return ok ('FX ' + (c.f + 1) + ' removed. Save the act to keep it that way.');
                }
                else if (/^mon[01]$/.test (k)) e.mon[Number (k[3])] = level (c.value);
                else if (/^fill[0-3]$/.test (k)) { e.fill = e.fill || []; while (e.fill.length < 4) e.fill.push (m.offDb); e.fill[Number (k[4])] = level (c.value); }
                else if (k === 'lowCut') e.lowCut = num (c.value, 20, 2000); else if (k === 'highCut') e.highCut = num (c.value, 1000, 20000);
                else if (k === 'recLevel') e.recLevel = num (c.value, m.offDb, 12);
                else if (k === 'colour')
                {
                    if (c.value && ! GR.stripColours.some ((x) => x.id === c.value)) return fail ('That is not one of the strip colours.');
                    e.colour = c.value || '';
                }
                else if (k === 'type')
                {
                    if (! (st().fxCatalogue.find ((t) => t.id === c.value) || {}).slot) return fail ('A mixer effect cannot be "' + c.value + '".');
                    if ((e.effect[0] || {}).type !== c.value) { const v = {}; ((st().types[c.value] || {}).params || []).forEach ((p) => { v[p.id] = p.def; }); e.effect = [{ type: c.value, on: true, v }]; }
                }
                else if (k === 'spatial')
                {
                    // Tom's front, middle, back and room reverbs (28 Dec 2026): the rig's own recipe (startSpatialReverb in src/Mixer.cpp).
                    const r = { front: ['Front', 95, 3, 35, 10, 250, 9000], mid: ['Mid', 88, 5, 22, 30, 220, 8000],
                                back: ['Back', 82, 8, 12, 55, 200, 7000], room: ['Room', 5, 10, 0, 21, 180, 8000] }[String (c.value).toLowerCase()];
                    if (! r) return fail ("A reverb's place is front, mid, back or room.");
                    const v = {}; ((st().types.classicverb || {}).params || []).forEach ((p) => { v[p.id] = p.def; });
                    Object.assign (v, { program: 0, bass: 2.4, mid: 2, decayopt: 0, split: 1, early: r[1], width: r[2], predelay: r[3], depth: r[4] });
                    e.effect = [{ type: 'classicverb', on: true, v }];
                    const eq = (e.eq || [])[0];
                    if (eq) { eq.on = true; eq.v = Object.assign (eq.v || {}, { lowcut: r[5], highcut: r[6] }); }
                    if (! e.name || e.name === 'FX ' + (c.f + 1)) e.name = r[0];
                }
                else return fail ('A mixer effect has no "' + k + '".');
                m.venueChanged = true;
                return ok();
            }
            case 'mix.param':
                // A channel's de-esser (30 Dec 2026) is slot 9, a block of its own after the strip.
                if (c.where === 'ch' && c.slot === 9 && st().mixer.channels[c.i]) return setBlock (deEsserOf (st().mixer.channels[c.i]), c.id, c.value);
                return setBlock ((blocksAt (c) || [])[c.slot], c.id, c.value);
            case 'mix.rta':
                commands--;
                if (c.where === 'off') { looking = null; return ok(); }
                if ((c.where === 'ch' && m.channels[c.i]) || (c.where === 'out' && m.outputs[c.i])) { looking = { where: c.where, i: c.i, before: !! c.before, fast: 'fast' in c ? !! c.fast : !! (looking && looking.fast), at: now() }; return ok(); }
                return fail ('The live picture can look at a channel ("ch") or an output ("out"), or be switched "off".');
            case 'mix.bank':
            {
                m.banks = m.banks || [];
                const maxB = m.maxBanks || 4, maxF = m.maxBankFaders || 8;
                if (! (c.i >= 0 && c.i <= m.banks.length)) return fail ('There is no fader bank with that number.');
                if (c.remove)
                {
                    if (! m.banks[c.i]) return fail ('There is no fader bank with that number.');
                    const gone = m.banks.splice (c.i, 1)[0];
                    m.actChanged = true;
                    return ok ('Fader bank "' + gone.name + '" removed. Save the act to keep it that way.');
                }
                if (c.i >= maxB) return fail ('There is room for ' + maxB + ' fader banks. Remove one first.');
                const name = String (c.name || '').replace (/[\/=\[\]#,\r\n\t]/g, ' ').trim().slice (0, 16).trim(), items = Array.isArray (c.items) ? c.items.map (String) : [];
                if (! name) return fail ('Type a name first.');
                if (! items.length) return fail ('Pick at least one fader for the bank.');
                if (items.length > maxF) return fail ('A bank holds up to ' + maxF + ' faders.');
                const real = (k) => k === 'bt' || k === 'foh' || (/^ch\d+$/.test (k) && m.channels[Number (k.slice (2))]) || (/^fx\d+$/.test (k) && m.fx[Number (k.slice (2))]) || (/^out\d+$/.test (k) && m.outputs[Number (k.slice (3))]);
                const wrong = items.find ((k) => ! real (k));
                if (wrong !== undefined) return fail ('There is no fader called \'' + wrong.slice (0, 12) + '\'.');
                if (new Set (items).size !== items.length) return fail ('A fader can be in a bank once.');
                const isNew = c.i === m.banks.length;
                m.banks[c.i] = { name, items };
                m.actChanged = true;
                return ok ('Fader bank "' + name + '" ' + (isNew ? 'made' : 'changed') + '. Save the act to keep it.');
            }
            case 'mix.name':
            {
                const ch = m.channels[c.c], name = String (c.name || '').trim().slice (0, 40);
                if ('f' in c)       // one of the mixer's effect slots (28 Dec 2026)
                {
                    if (! m.fx[c.f]) return fail ('There is no mixer effect with that number.');
                    if (! name) return fail ('Type a name first.');
                    m.fx[c.f].name = name;
                    m.actChanged = true;
                    return ok ('Effect ' + (c.f + 1) + ' is now "' + name + '". Save the act to keep it.');
                }
                if (! ch) return fail ('There is no channel with that number.');
                if (c.song)
                {
                    ch.nameSong = !! name;
                    ch.name = name || ch.actName;
                    return ok (name ? 'Channel ' + (c.c + 1) + ' is called "' + name + '" for this song. (In the demo it lasts until the demo starts again.)'
                                    : 'Channel ' + (c.c + 1) + ' shows the act\'s name again for this song.');
                }
                if (! name) return fail ('Type a name first.');
                ch.actName = name;
                if (! ch.nameSong) ch.name = name;
                m.actChanged = true;
                return ok ('Channel ' + (c.c + 1) + ' is now "' + name + '". Save the act to keep it.');
            }
            case 'mix.preset':
                if (c.kind === 'venue')
                {
                    const v = (m.venueInfo || []).find ((x) => x.name === c.name);
                    if (! v) return fail ('There is no preset called \'' + c.name + '\'.');
                    if (c.last && ! v.hasLast) return fail ('There is no last-time copy of \'' + c.name + '\'.');
                    // Tonight's unsaved changes to the venue being left are kept as its last time, as on the rig.
                    const left = m.venueInfo.find ((x) => x.name === m.venue);
                    if (left && m.venueChanged) { left.hasLast = true; left.last = 'today'; }
                    m.venue = c.name; m.venueChanged = !! c.last;
                    return ok ('Venue \'' + c.name + '\' loaded' + (c.last ? ' as it was left last time (not saved yet).' : '.') + ' (The demo does not have the files, so the sound settings did not change.)');
                }
                return ok ('On the rig this loads the ' + c.kind + ' set-up "' + c.name + '". The demo does not have the files, so nothing changed.');
            case 'mix.keepFx':          if (c.default) return ok ('Kept as the default. (In the demo nothing is written.)');
                                        if (m.fx[c.f]) m.fx[c.f].song = true; return ok ('Kept for this song. (In the demo it lasts until the demo starts again.)');
            default:                    commands--; return fail ('This build of the rig does not know "' + op + '". The page may be newer than the rig.');
        }
    };

    rig.report = () => 'GigRig remote screen: the demo\n\nThis report comes from the demo, which is not connected to a rig.\n'
        + 'Song loaded: ' + (st().songs[st().current] || {}).name + '\nCommands carried out in the demo: ' + commands + '\n\n'
        + 'On the rig, this button gives the same text as the Copy report button on the rig\'s own screen.\n';

    rig.reset();
    return rig;
};
