/* The Tune vocal page (Tom, 28 Dec 2026; docs/vocal-tune.md).

   Subtle pitch correction on a recording's raw vocal, before a remix: the vocal plays ALONE on OUT 1 and 2 while Tom turns
   the knobs, with a Tuned / Original switch and a phrase played round and round. Each song of the recording has its own
   key. Keep writes the song into the vocal's tuned copy (the raw file is never written); the soundcheck then plays the
   copy in that socket, so every loop of the voice is built again from it. Put back gives the song its raw sound again.

   The picture: the sung pitch (grey) and the tuned pitch (the page's colour) against the key's notes; a note left alone
   (an instrument in the mic, or under the Gate) is drawn faint. Tap to play from there; drag across to loop that stretch.

   The rig does all the work and keeps every setting; the page only draws and sends orders tune.*. */

'use strict';

(() =>
{
const h = GR.h;
const colour = '#ff7a6b';
const send = (c) => GR.send (c, true).then (() => GR.render());

let lines = null, linesFor = '', asking = false;      // the picture's two pitch lines, and what they were asked for
let view = { from: 0, to: 0 };                          // seconds of the song shown
let here = 0;                                           // when the page last told the rig it is open

const fmt = (s) => { s = Math.max (0, s); const m = Math.floor (s / 60); return m + ':' + String (Math.floor (s % 60)).padStart (2, '0'); };
const noteName = (st, midi) => st.keys[((Math.round (midi) % 12) + 12) % 12] + (Math.floor (Math.round (midi) / 12) - 1);

/** The rig keeps the page's lease: once a second while the page is drawn. Without it, playing stops by itself. */
function stillHere ()
{
    const now = Date.now();
    if (now - here > 1000) { here = now; GR.sendQuiet ({ op: 'tune.here' }); }
}

function fetchLines (st)
{
    const key = st.song + '|' + JSON.stringify (st.set) + '|' + view.from.toFixed (2) + '|' + view.to.toFixed (2) + '|' + st.busy;
    if (! st.ready || asking || key === linesFor) return;
    asking = true;
    GR.sendQuiet ({ op: 'tune.lines', from: view.from, to: view.to, n: 600 }).then ((r) =>
    {
        asking = false;
        if (r && r.ok && r.answer) { lines = r.answer; linesFor = key; GR.render(); }
    });
}

/** The pitch picture, drawn on a canvas and again at each live tick for the playhead. */
function picture (st)
{
    const canvas = h ('canvas', { class: 'tv-pic', 'aria-label': 'Sung and tuned pitch' });
    const wrap = h ('div', { class: 'tv-picwrap' }, canvas);
    const inKey = (pc) =>
    {
        const steps = st.set.scale === 1 ? [0, 2, 3, 5, 7, 8, 10] : st.set.scale === 2 ? [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11] : [0, 2, 4, 5, 7, 9, 11];
        return steps.includes (((pc - st.set.key) % 12 + 12) % 12);
    };

    const draw = () =>
    {
        const w = canvas.clientWidth, ht = canvas.clientHeight;
        if (! w || ! ht) return;
        const dpr = window.devicePixelRatio || 1;
        if (canvas.width !== Math.round (w * dpr)) { canvas.width = Math.round (w * dpr); canvas.height = Math.round (ht * dpr); }
        const g = canvas.getContext ('2d');
        g.setTransform (dpr, 0, 0, dpr, 0, 0);
        g.clearRect (0, 0, w, ht);
        g.fillStyle = '#121418';
        g.fillRect (0, 0, w, ht);

        const sung = lines ? lines.sung : [], tuned = lines ? lines.tuned : [], held = lines ? lines.held : [];
        const voiced = sung.filter ((v) => v > 0);
        let lo = voiced.length ? Math.min (...voiced) : 55, hi = voiced.length ? Math.max (...voiced) : 70;
        lo = Math.floor (lo) - 1.5; hi = Math.ceil (hi) + 1.5;
        if (hi - lo < 8) { const mid = (hi + lo) / 2; lo = mid - 4; hi = mid + 4; }
        const ref = (st.set.ref || 0) / 100;
        const y = (m) => ht - (m - lo) / (hi - lo) * ht;
        const x = (t) => (t - view.from) / Math.max (0.01, view.to - view.from) * w;

        // The key's notes: a line each, the home note brighter, named on the left.
        g.font = '11px system-ui, sans-serif';
        for (let m = Math.ceil (lo); m <= Math.floor (hi); ++m)
        {
            const pc = ((m % 12) + 12) % 12;
            if (! inKey (pc)) continue;
            const yy = y (m + ref);
            g.strokeStyle = pc === st.set.key ? 'rgba(255,255,255,0.28)' : 'rgba(255,255,255,0.10)';
            g.lineWidth = 1;
            g.beginPath (); g.moveTo (0, yy); g.lineTo (w, yy); g.stroke();
            if (ht / (hi - lo) >= 9 || pc === st.set.key) { g.fillStyle = 'rgba(255,255,255,0.45)'; g.fillText (noteName (st, m), 4, yy - 2); }
        }

        // The loop.
        const live = (GR.live || {}).tune || {};
        if (live.lb > live.la)
        {
            g.fillStyle = 'rgba(255,122,107,0.14)';
            g.fillRect (x (live.la), 0, x (live.lb) - x (live.la), ht);
        }

        const trace = (vals, style, width, skip) =>
        {
            g.strokeStyle = style; g.lineWidth = width; g.beginPath();
            let open = false;
            vals.forEach ((v, i) =>
            {
                if (! (v > 0) || (skip && skip (i))) { open = false; return; }
                const xx = (i + 0.5) / vals.length * w, yy = y (v);
                if (open) g.lineTo (xx, yy); else g.moveTo (xx, yy);
                open = true;
            });
            g.stroke();
        };
        trace (sung, 'rgba(200,205,212,0.55)', 1.5);
        trace (tuned, colour, 2.2, (i) => held[i]);
        trace (tuned, 'rgba(255,122,107,0.25)', 2.2, (i) => ! held[i]);

        // The playhead.
        const pos = live.pos || 0;
        if (pos >= view.from && pos <= view.to)
        {
            g.strokeStyle = '#fff'; g.lineWidth = 1.5;
            g.beginPath (); g.moveTo (x (pos), 0); g.lineTo (x (pos), ht); g.stroke();
        }

        if (! st.ready)
        {
            g.fillStyle = 'rgba(255,255,255,0.7)'; g.font = '15px system-ui, sans-serif';
            g.fillText ((st.busy || 'reading') + '… ' + Math.round (((GR.live || {}).tune || {}).prog * 100 || 0) + '%', 16, ht / 2);
        }
    };

    // Tap: play from there. Drag: loop that stretch.
    let down = null;
    const at = (ev) => { const r = canvas.getBoundingClientRect(); return view.from + (ev.clientX - r.left) / r.width * (view.to - view.from); };
    canvas.addEventListener ('pointerdown', (ev) => { down = at (ev); canvas.setPointerCapture (ev.pointerId); });
    canvas.addEventListener ('pointerup', (ev) =>
    {
        if (down === null) return;
        const up = at (ev), a = Math.min (down, up), b = Math.max (down, up);
        down = null;
        if (b - a > 0.3) GR.sendQuiet ({ op: 'tune.loop', from: a, to: b }).then (() => GR.sendQuiet ({ op: 'tune.play', from: a }));
        else GR.sendQuiet ({ op: 'tune.play', from: up });
    });

    wrap.draw = draw;
    requestAnimationFrame (draw);
    return wrap;
}

function setting (st, key, value)
{
    // Kept on the page at once so the knob stays where it was left while the rig sings the song again.
    if (key === 'key' || key === 'scale' || key === 'ref' || key === 'amount' || key === 'speed' || key === 'tol' || key === 'reach') st.set[key] = value;
    GR.send ({ op: 'tune.set', key, value }, true);
}

const knobOf = (st, key, label, min, max, unit, def, size) =>
    GR.gearKnob ({ id: key, label, min, max, def, unit }, st.set[key], (v, done) => { if (done) setting (st, key, v); }, { name: label, size: size || 'M', style: 'black' });

function stageRow (st, i)
{
    const s = st.set.stages[i];
    const names = ['Gentle', 'Firmer', 'Firmest'];
    return h ('div', { class: 'tv-stage' + (s.on ? '' : ' off') },
        h ('div', { class: 'tv-stage-name' }, h ('b', { text: 'Stage ' + (i + 1) }), h ('small', { text: names[i] }),
            GR.toggle (s.on, (on) => { s.on = on; GR.send ({ op: 'tune.set', key: 's' + (i + 1) + 'on', value: on }, true); }, 'Stage ' + (i + 1))),
        GR.gearKnob ({ id: 's' + i + 'ms', label: 'Speed', min: 20, max: 1000, def: [420, 220, 110][i], unit: 'ms' }, s.ms,
            (v, done) => { if (done) { s.ms = v; GR.send ({ op: 'tune.set', key: 's' + (i + 1) + 'ms', value: v }, true); } }, { name: 'Speed', size: 'S', style: 'black' }),
        GR.gearKnob ({ id: 's' + i + 'am', label: 'Amount', min: 0, max: 100, def: [35, 45, 55][i], unit: '%' }, s.amt,
            (v, done) => { if (done) { s.amt = v; GR.send ({ op: 'tune.set', key: 's' + (i + 1) + 'am', value: v }, true); } }, { name: 'Amount', size: 'S', style: 'black' }));
}

/** The list of a recording's raw files, to pick the vocal. */
function pickFile (root, page, back)
{
    root.append (GR.pageHead (back, 'Recording', 'Tune vocal', page.name));
    const box = h ('div', { class: 'choices' }, h ('p', { class: 'hint', text: 'Looking…' }));
    root.append (box, h ('p', { class: 'hint', text: 'Pick the vocal. Its raw file is never changed: the tuning goes into a copy.' }));
    GR.sendQuiet ({ op: 'tune.list', name: page.name }).then ((r) =>
    {
        if (! r || ! r.ok) { box.replaceChildren (h ('p', { class: 'hint', text: (r && r.error) || 'Could not list the files.' })); return; }
        const list = r.answer || [];
        // Each vocal in the colour of the mixer channel on its socket (Tom, 29 Dec 2026: the Record screen follows the mixer's colours).
        const chOn = (sock) => ((GR.state.mixer || {}).channels || []).find ((ch) => ch.on && ! ch.linked && ! ch.iem && ch.socket === sock);
        const hue = (el, sock) => { const ch = chOn (sock); if (ch && GR.channelColour) { el.classList.add ('hue'); el.style.setProperty ('--chain', GR.channelColour (ch)); } return el; };
        box.replaceChildren (...(list.length ? list.map ((f) => hue (
            h ('button', { class: 'choice go', onclick: () => GR.send ({ op: 'tune.open', name: page.name, file: f.file }).then ((x) => { if (x && x.ok) { page.file = f.file; GR.render(); } }) },
                h ('b', { text: f.file.replace (/ \(raw for soundcheck\)/, '').replace (/\.wav$/i, '') }),
                h ('small', { text: (chOn (f.socket) ? chOn (f.socket).name + ' \u00b7 ' : '') + (GR.inName ? GR.inName (f.socket) : 'In ' + f.socket) + (f.tuned ? ' \u00b7 tuned copy in use' : '') })), f.socket))
            : [h ('p', { class: 'hint', text: 'This recording has no raw files.' })]));
    });
}

GR.tunePage = (root, page, back) =>
{
    const st = GR.state.tune || { open: false };
    root.classList.add ('strip-none');
    GR.bkit.paint (root, colour);
    stillHere();

    const leave = () => { GR.sendQuiet ({ op: 'tune.stop' }); back(); };

    if (! st.open || st.rec !== page.name || (page.file && st.file !== page.file))
    {
        GR.ui.tunePanel = null;         // a vocal picked afresh opens on Correction, not on the card used last time
        pickFile (root, page, leave);
        return;
    }

    const live = (GR.live || {}).tune || {};
    const song = st.songs[st.song] || { name: '', from: 0, to: 0 };
    const len = st.len || (song.to - song.from);
    if (! (view.to > view.from) || view.to > len + 0.01 || view.song !== st.song) view = { from: 0, to: Math.min (len, 10), song: st.song };   // a phrase or two: a whole song is too close to read
    fetchLines (st);

    // ---- head: the song (each song of the recording has its own key and settings) ----
    const songPick = GR.select (st.songs.map ((s, i) => ({ id: i, label: (s.kept ? '✓ ' : '') + (i + 1) + '. ' + s.name + '  (' + fmt (s.from) + ')' })), st.song,
        (i) => { lines = null; GR.sendQuiet ({ op: 'tune.song', i: Number (i) }).then (() => GR.render()); }, 'Song');
    root.append (GR.pageHead (leave, 'Recording', 'Tune vocal', st.file.replace (/ \(raw for soundcheck\)/, '').replace (/\.wav$/i, '') + ' · ' + st.rec, songPick));

    // ---- the picture and the transport ----
    const pic = picture (st);
    const zoom = (secs) => { const mid = live.pos || (view.from + view.to) / 2; const a = secs >= len ? 0 : GR.clamp (mid - secs / 2, 0, Math.max (0, len - secs)); view = { from: a, to: Math.min (len, a + secs), song: st.song }; GR.render(); };
    root.append (pic, h ('div', { class: 'tv-transport' },
        h ('button', { class: 'btn big' + (live.p ? ' on' : ''), disabled: ! st.ready, onclick: () => live.p ? send ({ op: 'tune.stop' }) : send ({ op: 'tune.play', from: live.la < live.lb ? live.la : (live.pos >= len - 0.1 ? 0 : live.pos || 0) }) },
            live.p ? '■ Stop' : '▶ Play'),
        h ('button', { class: 'btn big tv-ab' + (live.orig ? ' orig' : ''), onclick: () => GR.sendQuiet ({ op: 'tune.orig', on: ! live.orig }) }, live.orig ? 'ORIGINAL' : 'TUNED'),
        h ('button', { class: 'btn' + (live.lb > live.la ? ' on' : ''), disabled: ! (live.lb > live.la), onclick: () => GR.sendQuiet ({ op: 'tune.loop', from: 0, to: 0 }) }, live.lb > live.la ? 'Loop ' + fmt (live.la) + '–' + fmt (live.lb) + ' ✕' : 'Loop: drag'),
        h ('span', { class: 'tv-time' }, h ('b', { text: fmt (live.pos || 0) + ' / ' + fmt (len) }),
            h ('small', { text: st.ready ? st.notes + ' notes · ' + st.offBefore + ' c → ' + st.offAfter + ' c' + (st.held ? ' · ' + st.held + ' left' : '') : (st.busy || 'reading') + '…' })),
        GR.chips ([{ id: 10, label: '10 s' }, { id: 30, label: '30 s' }, { id: 9999, label: 'Song' }],
            view.to - view.from >= len - 0.01 ? 9999 : Math.round (view.to - view.from), (secs) => zoom (secs), 'tv-zoom')));
    if (st.why) root.append (h ('p', { class: 'hint warn', text: st.why }));

    // ---- under the transport, one card at a time (the board's screen holds the page without scrolling) ----
    const panel = GR.ui.tunePanel || 'tune';
    const panels = [{ id: 'key', label: 'Key ' + st.keys[st.set.key] + (st.set.scale === 1 ? 'm' : st.set.scale === 2 ? ' chr' : '') },
                    { id: 'tune', label: 'Correction' }, { id: 'stages', label: 'Stages' },
                    { id: 'keep', label: song.kept ? 'Keep ✓' : 'Keep', cls: st.keptNow ? '' : song.kept ? 'tv-stale' : '' }];
    root.append (GR.chips (panels, panel, (id) => { GR.ui.tunePanel = id; GR.render(); }, 'tv-panels'));

    const gateAuto = st.set.gate === 'auto';
    const tunedName = st.hasTuned ? 'Soundcheck plays the ' + (st.use === 'tuned' ? 'tuned copy.' : 'raw file.') : 'Nothing kept yet.';
    if (panel === 'key')
        root.append (h ('section', { class: 'card tv-row tv-card' },
            h ('label', {}, 'Key', GR.select (st.keys.map ((k, i) => ({ id: i, label: k })), st.set.key, (v) => setting (st, 'key', Number (v)), 'Key')),
            h ('label', {}, 'Scale', GR.select (st.scales.map ((k, i) => ({ id: i, label: k })), st.set.scale, (v) => setting (st, 'scale', Number (v)), 'Scale')),
            knobOf (st, 'ref', 'Ref', -50, 50, 'c', 0),
            h ('div', { class: 'tv-find' },
                h ('button', { class: 'btn big', disabled: ! st.ready, onclick: () => send ({ op: 'tune.find' }) }, 'Find key'),
                st.ready && st.found ? h ('small', { class: 'tv-found', text: 'Found ' + st.keys[st.found.key] + ' ' + st.scales[st.found.scale] + ', Ref ' + st.found.ref + ' c (' + st.found.sure + '%)' }) : null)));
    else if (panel === 'tune')
        root.append (h ('section', { class: 'card tv-knobs tv-card' },
            knobOf (st, 'amount', 'Amount', 0, 100, '%', 100),
            knobOf (st, 'speed', 'Speed', 25, 400, '%', 100),
            knobOf (st, 'tol', 'Tol', 0, 50, 'c', 0),
            knobOf (st, 'reach', 'Reach', 20, 100, 'c', 60),
            h ('div', { class: 'tv-gate' },
                gateAuto ? h ('div', { class: 'tv-gate-auto' }, h ('b', { text: 'GATE' }), h ('span', { text: st.gate + ' dB' })) :
                    GR.gearKnob ({ id: 'gate', label: 'Gate', min: -90, max: -10, def: st.gate, unit: 'dB' }, Number (st.set.gate), (v, done) => { if (done) setting (st, 'gate', v); }, { name: 'Gate', size: 'M', style: 'black' }),
                h ('button', { class: 'btn tiny' + (gateAuto ? ' on' : ''), onclick: () => setting (st, 'gate', gateAuto ? st.gate : 'auto') }, 'Auto'))));
    else if (panel === 'stages')
        root.append (h ('section', { class: 'card tv-stages tv-card' }, [0, 1, 2].map ((i) => stageRow (st, i))));
    else
        root.append (h ('section', { class: 'card tv-card' },
            h ('div', { class: 'choices' },
                h ('button', { class: 'choice' + (st.keptNow ? ' on' : ''), disabled: ! st.ready || !! st.busy, onclick: () => send ({ op: 'tune.keep' }) },
                    h ('b', { text: st.keptNow ? 'Kept' : song.kept ? 'Keep again' : 'Keep this song' }), h ('small', { text: 'Into the tuned copy. Raw file never changed.' })),
                h ('button', { class: 'choice', disabled: ! song.kept || !! st.busy, onclick: () => GR.ask ('Put the raw sound of "' + song.name + '" back in the tuned copy?', 'Put back', () => send ({ op: 'tune.back' })) },
                    h ('b', { text: 'Put back' }), h ('small', { text: 'This song as sung.' })),
                h ('button', { class: 'choice' + (st.use === 'tuned' && st.hasTuned ? ' on' : ''), disabled: ! st.hasTuned, onclick: () => send ({ op: 'tune.use', tuned: st.use !== 'tuned' }) },
                    h ('b', { text: st.use === 'tuned' ? 'Use: Tuned' : 'Use: Raw' }), h ('small', { text: tunedName }))),
            st.error ? h ('p', { class: 'hint warn', text: st.error }) : null));
    if (panel !== 'keep' && st.error) root.append (h ('p', { class: 'hint warn', text: st.error }));

    // The playhead and the busy line move with the live data alone; the picture follows the playhead while playing.
    const wasPlaying = !! live.p, wasBusy = st.busy;
    GR.onLive = (l) =>
    {
        stillHere();
        const t = l.tune || {};
        if (!! t.p !== wasPlaying || (wasBusy && ! t.prog && false)) { GR.render(); return; }
        if (t.p && view.to - view.from < len - 0.01 && (t.pos > view.to || t.pos < view.from))
        {
            const span = view.to - view.from;
            view = { from: Math.min (Math.max (0, len - span), t.pos), to: Math.min (len, t.pos + span), song: st.song };
            fetchLines (st);
        }
        pic.draw();
    };
};

})();
