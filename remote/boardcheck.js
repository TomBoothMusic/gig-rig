/* The Board check (4 Dec 2026; docs/bench-test.md, "The board check"): the Rig screen's guided test of the plywood test
 * board, one part at a time as it is wired. Landscape first, for a tablet propped beside the board.
 *
 * Six stages, each a button along the top with its score: Controller, Power, Screens, Switches, Knobs, Kick pad. On the
 * left the board as it sits in front of you (or the stage's few lines); on the right what to do now, what the rig saw,
 * what to check if it has not passed, and the step of the plywood test board page that built it.
 *
 * The page decides nothing: every state, sentence and "what to check" comes from the rig (src/BoardCheck.cpp, live
 * "bring"). While it is open it asks the rig to keep the check on once a second (order bring.on); when it stops, the
 * rig hands the board's switches, knobs and small screens back by itself within three seconds. */
'use strict';

(() =>
{
const h = GR.h;

const stateWord = ['To do', 'Pass', 'Fail', 'Look'];
const stateClass = ['todo', 'pass', 'fail', 'look'];

// The board as it sits in front of you: back row first, PAGE (SW 18) at its far left (Tom, 3 Dec 2026).
const boardRows = [[17, 12, 13, 14, 15, 16], [6, 7, 8, 9, 10, 11], [0, 1, 2, 3, 4, 5]];
const withPicture = (stage) => stage === 2 || stage === 3 || stage === 4;

// What a small screen can be showing (BoardCheck::Seen: the numbers are the rig's).
const seenChoices = [
    { seen: 1, label: 'Its own number', small: 'Flashing green.', cls: 'pass' },
    { seen: 4, label: 'Another number', small: 'Or the same as another screen.' },
    { seen: 3, label: 'Lit, no picture', small: 'White or grey all over.' },
    { seen: 2, label: 'Dark', small: 'No light at all.' },
    { seen: 5, label: 'Broken picture', small: 'Torn, flickering or wrong colours.' },
];

/** A line's own little card: its name, its state, what was seen, and what to check while it has not passed. */
function lineCard ()
{
    const label = h ('b'), word = h ('em'), text = h ('p', { class: 'bring-text' });
    const fixHead = h ('small', { class: 'bring-fix-head', text: 'If it does not pass' }), fix = h ('p', { class: 'bring-fix' });
    const step = h ('a', { class: 'bring-step', target: '_blank', rel: 'noopener' });
    const el = h ('div', { class: 'bring-line' }, h ('div', { class: 'bring-line-head' }, label, word), text, fixHead, fix, step);

    const set = (x, guide) =>
    {
        el.className = 'bring-line ' + (stateClass[x.st] || 'todo');
        label.textContent = x.label;
        word.textContent = stateWord[x.st] || '';
        text.textContent = x.text;
        fixHead.textContent = x.st === 1 ? 'How it is wired' : x.st === 3 ? 'Worth a look' : x.st === 2 ? 'What to check' : 'If it does not pass';
        fix.textContent = x.fix;
        step.textContent = 'Built in: ' + x.step + ' ›';
        step.href = (guide || '#') + (x.link ? '#' + x.link : '');
    };

    return { el, set };
}

GR.boardCheck = (root) =>
{
    const page = GR.ui.rigPage;
    const first = (GR.live && GR.live.bring) || {};
    if (page.stage === undefined) page.stage = first.stage || 0;
    const stage = page.stage;
    let askedAt = 0;

    const leave = () => { GR.sendQuiet ({ op: 'bring.off' }); GR.ui.rigPage = null; GR.render(); };
    const goStage = (s) => { page.stage = s; GR.render(); };

    // ---- along the top: the six stages with their scores ----
    const stageButtons = (first.stages || []).map ((s, i) =>
    {
        const score = h ('small');
        const el = h ('button', { class: 'bring-stage' + (i === stage ? ' on' : ''), onclick: () => goStage (i) }, h ('b', { text: s.name }), score);
        return { el, score };
    });

    // ---- on the right: what to do now ----
    const nowLine = h ('div', { class: 'bring-now' });
    const hintLine = h ('div', { class: 'note warn bring-hint', hidden: true });
    const aimed = lineCard();
    const actions = h ('div', { class: 'bring-actions' });
    const reportBox = h ('textarea', { class: 'report', readonly: true, hidden: true, rows: 10 });

    const copyReport = async () =>
    {
        const r = await GR.send ({ op: 'bring.report' }, true);
        if (! r.ok) return;
        reportBox.hidden = false;
        reportBox.value = r.note || '';

        try { await navigator.clipboard.writeText (reportBox.value); GR.toast ('Board check report copied.'); }
        catch (e) { reportBox.focus(); reportBox.select(); GR.toast ('Report below: hold, Select all, Copy.'); }
    };

    const again = h ('button', { class: 'btn tiny', onclick: () => GR.ask ('Start "' + ((first.stages || [])[stage] || {}).name + '" again? What this stage found so far is forgotten.',
                                                                           'Start again', () => GR.send ({ op: 'bring.reset', stage })) }, 'Start again');

    if (stage === 2)
    {
        actions.append (
            ...seenChoices.map ((c) => h ('button', { class: 'choice bring-seen ' + (c.cls || ''), onclick: () => { if (aimIndex >= 0) GR.sendQuiet ({ op: 'bring.screen', i: aimIndex, seen: c.seen }); } },
                h ('b', { text: c.label }), h ('small', { text: c.small }))),
            h ('button', { class: 'btn', onclick: () => GR.ask ('Mark every screen as showing its own number?', 'All good', () => GR.send ({ op: 'bring.screens' })) }, 'Every screen shows its own number'));
    }
    else if (stage === 3 || stage === 4)
    {
        actions.append (h ('button', { class: 'btn', onclick: () => { if (aimIndex >= 0) GR.sendQuiet ({ op: 'bring.fail', stage, i: aimIndex }); } },
            stage === 3 ? 'I pressed it: nothing happened' : 'I did that: nothing happened'));
    }
    else if (stage === 1)
    {
        const box = (id, label) =>
        {
            const input = h ('input', { type: 'number', inputmode: 'decimal', step: '0.01', min: '0', max: '30', placeholder: '3.30', 'aria-label': label + ', volts' });
            const save = () => { const v = parseFloat (input.value); if (! isNaN (v)) GR.send ({ op: 'bring.volts', id, v }).then ((r) => { if (r.ok) input.value = ''; }); };
            input.addEventListener ('keydown', (e) => { if (e.key === 'Enter') save(); });
            return h ('label', { class: 'bring-volts' }, h ('span', { text: label }), h ('div', { class: 'row' }, input, h ('span', { text: 'V' }), h ('button', { class: 'btn primary', onclick: save }, 'Save')));
        };

        actions.append (box ('power', 'No screen plugged in'), box ('powerload', 'Every screen lit, at the furthest one'));
    }

    // ---- on the left: the board, or the stage's few lines ----
    const left = h ('div', { class: 'bring-left' });
    const tiles = {}, cards = {};
    let aimIndex = -1;

    const tileFor = (i) =>
    {
        if (tiles[i]) return tiles[i];
        const big = h ('b'), small = h ('small');
        const el = h ('button', { class: 'bring-tile', onclick: () => GR.sendQuiet ({ op: 'bring.aim', stage, i }) }, big, small);
        tiles[i] = { el, big, small };
        return tiles[i];
    };

    if (stage === 2 || stage === 3)
        left.append (h ('div', { class: 'bring-board' }, boardRows.map ((row) => h ('div', { class: 'bring-row' }, row.map ((i) => tileFor (i).el)))),
                     h ('p', { class: 'hint', text: 'The board as it sits in front of you: back row at the top. Tap one to ask for it.' }));
    else if (stage === 4)
        left.append (h ('div', { class: 'bring-board knobs' }, h ('div', { class: 'bring-row' }, [0, 1, 2, 3, 4, 5].map ((i) => tileFor (i).el))),
                     h ('p', { class: 'hint', text: 'The six knobs, left to right. Tap one to ask for it.' }));

    const draw = (l) =>
    {
        const b = (l && l.bring) || {};

        // Keep the check on: asked again every second for as long as this page is the one showing.
        if (performance.now() - askedAt > 900)
        {
            askedAt = performance.now();
            GR.sendQuiet ({ op: 'bring.on', stage });
        }

        (b.stages || []).forEach ((s, i) =>
        {
            const btn = stageButtons[i];
            if (! btn) return;
            btn.score.textContent = s.pass + s.look + ' of ' + s.of + (s.fail ? ', ' + s.fail + ' failed' : '');
            btn.el.className = 'bring-stage' + (i === stage ? ' on' : '') + (s.fail ? ' fail' : s.pass + s.look === s.of ? ' pass' : s.look ? ' look' : '');
        });

        if (! b.on || b.stage !== stage)
        {
            nowLine.textContent = GR.state && GR.state.rig && GR.state.rig.locked ? 'The rig is locked. Unlock it to carry on.' : 'Starting...';
            return;
        }

        const lines = b.lines || [];
        aimIndex = b.aim === undefined ? -1 : b.aim;
        nowLine.textContent = b.now || '';
        hintLine.hidden = ! b.hint;
        hintLine.textContent = b.hint || '';

        if (withPicture (stage))
        {
            lines.forEach ((x) =>
            {
                const t = tileFor (x.i);
                t.el.className = 'bring-tile ' + stateClass[x.st] + (x.i === aimIndex ? ' aim' : '');
                t.big.textContent = stage === 2 ? String (x.i + 1) : x.label.replace (/ \(.*$/, '');
                t.small.textContent = stage === 2 ? stateWord[x.st] : (x.label.match (/\((.*)\)/) || [])[1] || '';
            });

            const x = lines.find ((y) => y.i === aimIndex);
            aimed.el.hidden = ! x;
            actions.hidden = ! x;
            if (x) aimed.set (x, b.guide);
        }
        else
        {
            aimed.el.hidden = true;

            lines.forEach ((x) =>
            {
                if (! cards[x.id]) { cards[x.id] = lineCard(); left.append (cards[x.id].el); }
                cards[x.id].set (x, b.guide);
            });
        }
    };

    root.classList.add ('bring-page');
    root.append (
        GR.pageHead (leave, 'Rig', 'Board check', 'Plywood test board', [h ('button', { class: 'btn primary', onclick: copyReport }, 'Copy report')]),
        h ('div', { class: 'bring-stages' }, stageButtons.map ((s) => s.el)),
        h ('div', { class: 'bring-body' + (withPicture (stage) ? ' picture' : '') },
            left,
            h ('div', { class: 'bring-right' }, nowLine, hintLine, actions, aimed.el, h ('div', { class: 'row between' },
                h ('p', { class: 'hint', text: 'While this page is open the board’s switches and knobs play nothing.' }), again))),
        reportBox);

    GR.onLive = draw;
    draw (GR.live || {});
};

/** The door on the Rig screen: one button with the score so far. Returns the button and a function that follows the live data. */
GR.boardCheckDoor = () =>
{
    const word = h ('small');
    const el = h ('button', { class: 'choice go bring-door', hidden: true, onclick: () => { GR.ui.rigPage = { kind: 'bring' }; GR.render(); } },
        h ('b', { text: 'Board check' }), word);

    const follow = (l) =>
    {
        const b = (l && l.bring) || {};
        el.hidden = ! b.can;
        const done = (b.pass || 0) + (b.look || 0);
        word.textContent = ! done && ! b.fail ? 'Test the plywood board part by part as you wire it.'
                                              : done + ' of ' + b.of + ' passed' + (b.fail ? ', ' + b.fail + ' failed.' : '.');
        el.className = 'choice go bring-door' + (b.fail ? ' lv2' : done && done === b.of ? ' lv0' : '');
    };

    return { el, follow };
};

})();
