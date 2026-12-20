/* The Effects screen's Stomp page (Tom, 21 Dec 2026; docs/kick-pad.md, "The Stomp page").

   The stomp box's sound, drawn like one drum module in a rack: a Sound window (Classic, Tight, Deep or a recording of
   Tom's own), the drum's knobs (Pitch, Length, Click, Width, Touch), a kick-tuned EQ (Low shelf, Mid bell 150 to 800 Hz,
   High shelf), Punch, a Level fader and a pad to tap. Under it the presets and the song's choice.

   Everything is shaped inside the kick, before the mixer, so it is heard with the mixer off and on a festival direct out.
   The knobs' ranges and where they start come from the rig (state "stomp"); the page only draws. Orders stomp.*. */

'use strict';

(() =>
{
const h = GR.h;
const colour = '#c08cff';       // the stomp's colour everywhere (chainColours.stomp)
const go = (view) => { GR.ui.fxView = view; const m = document.getElementById ('main'); if (m) m.scrollTop = 0; GR.render(); };

/** One of the rig's knobs as a gear knob; the value is kept on the page as it turns. */
function knob (k, size)
{
    return GR.gearKnob (k, k.value, (v, done) =>
    {
        k.value = v;
        GR.send ({ op: 'stomp.set', key: k.id, value: v }, true);
        if (done) { GR.state.stomp.edited = true; }
    }, { size: size || 'M', style: 'black', name: k.label });
}

function soundWindow (st)
{
    const options = st.voices.map ((v, i) => ({ id: 'v' + i, label: v }))
        .concat (st.recs.map ((r) => ({ id: 'r' + r, label: 'Rec: ' + r.replace (/\.(wav|aiff?|flac)$/i, '') })));
    const now = st.rec ? 'r' + st.rec : 'v' + st.voice;
    return h ('div', { class: 'sd-window' }, h ('span', { class: 'sd-wlabel', text: 'SOUND' }),
        GR.select (options, now, (id) => GR.send (id[0] === 'v' ? { op: 'stomp.voice', voice: Number (id.slice (1)) } : { op: 'stomp.rec', name: id.slice (1) }, true), 'Sound'));
}

function pad ()
{
    // A tap plays a medium-hard kick; the rig turns it away while locked, as it does the real pad.
    const el = h ('button', { class: 'sd-pad', 'aria-label': 'Tap to hear it' }, h ('span', { text: 'TAP' }));
    el.addEventListener ('pointerdown', (ev) => { ev.preventDefault(); el.classList.add ('hit'); GR.send ({ op: 'stomp.hit', strength: 100 }, true); });
    const up = () => el.classList.remove ('hit');
    el.addEventListener ('pointerup', up);
    el.addEventListener ('pointerleave', up);
    return el;
}

GR.stompPage = (root) =>
{
    const st = GR.state.stomp || {};
    const { pick, picks, section, paint } = GR.bkit;
    paint (root, colour);
    root.append (GR.pageHead (() => go (null), 'Pedalboard', 'Stomp', st.preset ? st.preset + (st.edited ? ' (changed)' : '') : 'No preset'));

    if (! st.there)
    {
        root.append (h ('p', { class: 'hint', text: 'This rig has no stomp sound to set.' }));
        return;
    }

    const k = Object.fromEntries (st.knobs.map ((x) => [x.id, x]));
    const level = k.level;

    root.append (h ('div', { class: 'sd-face' },
        h ('div', { class: 'sd-ear l' }), h ('div', { class: 'sd-ear r' }),
        h ('div', { class: 'sd-top' }, h ('b', { class: 'sd-name', text: 'STOMP' }), h ('span', { class: 'sd-sub', text: 'DRUM MODULE' }), soundWindow (st),
            h ('span', { class: 'sd-led' + (st.on ? ' on' : ''), title: st.on ? 'On' : 'Off' })),
        h ('div', { class: 'sd-body' },
            h ('div', { class: 'sd-group' }, h ('div', { class: 'sd-glabel', text: 'DRUM' }),
                h ('div', { class: 'sd-knobs' }, knob (k.pitch), knob (k.length), knob (k.click), knob (k.width), knob (k.touch))),
            h ('div', { class: 'sd-group' }, h ('div', { class: 'sd-glabel', text: 'EQ' }),
                h ('div', { class: 'sd-knobs' }, knob (k.low), knob (k.mid), knob (k.midhz, 'S'), knob (k.high))),
            h ('div', { class: 'sd-group' }, h ('div', { class: 'sd-glabel', text: 'DYN' }),
                h ('div', { class: 'sd-knobs' }, knob (k.punch, 'L'))),
            h ('div', { class: 'sd-group sd-out' }, h ('div', { class: 'sd-glabel', text: 'OUT' }),
                h ('div', { class: 'sd-outrow' },
                    GR.valueFader (Object.assign ({}, level, { label: 'Level' }), level.value, (v, done) =>
                    {
                        level.value = v;
                        GR.send ({ op: 'stomp.set', key: 'level', value: v }, true);
                        if (done) st.edited = true;
                    }, { cls: 'sd-fader' }),
                    pad())))));

    // Presets: one tap loads; Save keeps the sound as it is now under a name.
    root.append (section ('Presets',
        st.presets.length ? picks ('fdrives', st.presets.map ((name) => pick (name, name === st.preset, async () =>
        {
            const r = await GR.send ({ op: 'stomp.load', name }, true);
            if (r.ok) { st.preset = name; st.edited = false; }
        }, { colour }))) : h ('p', { class: 'hint', text: 'No stomp presets yet.' }),
        h ('div', { class: 'row wrap' },
            st.preset ? h ('button', { class: 'btn', onclick: () => GR.ask ('Save the stomp as it is now over "' + st.preset + '"? Every song that uses it gets the change.', 'Save',
                () => GR.send ({ op: 'stomp.save', name: st.preset })) }, 'Save') : null,
            h ('button', { class: 'btn', onclick: () => GR.askName ('Save stomp preset', 'The sound, EQ, Punch and Level as they are now.', '', 'Save',
                (name) => GR.send ({ op: 'stomp.save', name })) }, 'Save as'))));

    // The song's choice: its own line, else every song's (Default sounds), else the stomp stays as it is.
    const song = (GR.state.songs[GR.state.current] || {}).name || 'this song';
    const says = st.song ? '"' + song + '" uses "' + st.song + '".' : st.songDefault ? '"' + song + '" uses every song\'s stomp, "' + st.songDefault + '".' : '"' + song + '" keeps the stomp as it is.';
    root.append (section ('Song',
        h ('p', { class: 'hint', text: says }),
        h ('div', { class: 'row wrap' },
            h ('button', { class: 'btn', disabled: ! st.preset, onclick: () => GR.send ({ op: 'stomp.song', name: st.preset }) }, 'Use for this song'),
            h ('button', { class: 'btn', disabled: ! st.preset, onclick: () => GR.ask ('Use "' + st.preset + '" for every song that has no stomp sound of its own?', 'Use',
                () => GR.send ({ op: 'stomp.song', name: st.preset, default: true })) }, 'Use for every song'),
            st.song ? h ('button', { class: 'btn', onclick: () => GR.send ({ op: 'stomp.song', name: '' }) }, 'Song: none') : null),
        st.edited ? h ('p', { class: 'hint', text: 'Changed since the preset was loaded: Save first, or the song keeps the preset as it was.' }) : null));
};

})();
