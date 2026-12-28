#!/usr/bin/env python3
"""Puts the Program EQ on the acoustic guitar's mixer channel in every saved act, keeping a copy of every act first.

Tom, 28 Dec 2026: the Program EQ's "low trick and air" on the acoustic, in all of his acts. The settings are clip 3 of
the studio EQ listening page: CPS 100, BOOST 3, ATTEN 3; KCS 12, BOOST 5, BANDWIDTH 7. Out is set so the channel is as
loud as it was (the page's clips were matched for loudness; on Tom's take of 10 Dec these settings are 2.3 dB louder).

In each act, for each channel whose name holds the word given (default "acoust") and that is not an in-ear channel:
  - the line eq=program goes in the channel's own section (the curve EQ's settings stay in the file, untouched);
  - the EQ's place is switched on if it was off (the place's switch is the curve EQ block's "on" line);
  - a programeq block with the settings goes in the channel's processing section, with the curve EQ's low cut as its HPF
    if one was set.
An act that holds names and routing only (no processing section; it is loaded over an act with the sounds) gets the
line eq=program alone, so that loading it does not put the channel back on the curve EQ.

  python3 acts_program_eq.py <Acts folder>            says what each act has and what it would do; changes nothing
  python3 acts_program_eq.py <Acts folder> --go       does it (copies first, in "Before Program EQ" beside the acts)
  python3 acts_program_eq.py <Acts folder> --undo     puts every kept copy back
"""
import re
import shutil
import sys
from pathlib import Path

KEPT = 'Before Program EQ'
SETTINGS = [('lowboost', '3'), ('lowatten', '3'), ('cps', '3'), ('highboost', '5'), ('bandwidth', '7'), ('kcs', '5'),
            ('highatten', '0'), ('attensel', '2'), ('eqin', '1'), ('hpf', None), ('drive', '0'), ('out', '-2.3')]


def sections(lines):
    """(name, first line, one past the last line) for every section, in order."""
    found = []
    for i, line in enumerate(lines):
        s = line.strip()
        if s.startswith('[') and s.endswith(']'):
            if found:
                found[-1][2] = i
            found.append([s[1:-1], i, len(lines)])
    return found


def blocks(lines, a, b):
    """(type, first line, one past the last) for every slot= block between lines a and b."""
    found = []
    for i in range(a, b):
        if lines[i].startswith('slot='):
            if found:
                found[-1][2] = i
            found.append([lines[i][5:].strip(), i, b])
    return found


def change(text, word):
    eol = '\r\n' if '\r\n' in text else '\n'
    lines = text.replace('\r\n', '\n').split('\n')
    notes = []
    done = 0
    for name in [s[0] for s in sections(lines) if re.fullmatch(r'channel \d+', s[0])]:
        # Looked up afresh each time, because lines move as blocks go in.
        _, a, b = [s for s in sections(lines) if s[0] == name][0]
        number = int(name.split()[1])
        values = dict(l.split('=', 1) for l in lines[a + 1:b] if '=' in l)
        shown = values.get('name', '')
        notes.append('  channel %d "%s" socket %s%s%s' % (number, shown, values.get('socket', '?'),
                     '' if values.get('on', '1') == '1' else ' (off)', ' (in-ear)' if values.get('iem', '0') != '0' else ''))
        if word.lower() not in shown.lower() or values.get('iem', '0') != '0':
            continue
        # The channel's processing section, looked up afresh because lines move.
        proc = [s for s in sections(lines) if s[0] == 'channel %d processing' % number]
        if not proc:
            # A names-and-routing act: it holds no sounds, and is loaded over an act that does. Without the line it
            # would put the channel back on the curve EQ; with it the Program EQ stays, set as the act before it had it.
            own = [i for i in range(a + 1, b) if lines[i].startswith('eq=')]
            notes.append('    no processing section (names and routing only); EQ kind now: ' + values.get('eq', 'curve'))
            if own:
                lines[own[0]] = 'eq=program'
            else:
                lines.insert(b, 'eq=program')
            notes.append('    -> eq=program, the line only: the settings are those of the act loaded before this one')
            done += 1
            continue
        _, pa, pb = proc[0]
        eq = [k for k in blocks(lines, pa + 1, pb) if k[0] == 'mixeq']
        low_cut = 20.0
        if eq:
            _, ea, eb = eq[0]
            had = [l for l in lines[ea + 1:eb] if l and not l.startswith('#')]
            notes.append('    curve EQ now: ' + ', '.join(had))
            for i in range(ea + 1, eb):
                if lines[i].startswith('lowcut='):
                    low_cut = float(lines[i].split('=', 1)[1])
                if lines[i] == 'on=0':
                    lines[i] = 'on=1'
                    notes.append('    the EQ place was OFF: switched on')
        else:
            notes.append('    curve EQ now: no block in the file (all at its starting settings, on)')
        notes.append('    EQ kind now: ' + values.get('eq', 'curve'))
        hpf = min(400.0, max(20.0, low_cut)) if low_cut > 21.0 else 20.0
        notes.append('    HPF: ' + ('%g Hz carried over from the curve EQ low cut' % hpf if hpf > 20.0 else 'none set (curve EQ low cut %g)' % low_cut))
        block = ['slot=programeq', 'on=0'] + ['%s=%s' % (k, v if v is not None else '%g' % hpf) for k, v in SETTINGS]
        old = [k for k in blocks(lines, pa + 1, pb) if k[0] == 'programeq']
        if old:
            _, oa, ob = old[0]
            notes.append('    program EQ block before: ' + ', '.join(l for l in lines[oa + 1:ob] if l))
            lines[oa:ob] = block
        else:
            end = pb
            while end > pa + 1 and lines[end - 1].strip() == '':
                end -= 1
            lines[end:end] = block
        # The channel's own section: eq=program as its last line (the section's lines have not moved: it is before the processing).
        own = [i for i in range(a + 1, b) if lines[i].startswith('eq=')]
        if own:
            lines[own[0]] = 'eq=program'
        else:
            lines.insert(b, 'eq=program')
        notes.append('    -> eq=program; ' + ', '.join(block[2:]))
        done += 1
    return eol.join(lines), notes, done


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    if not args:
        print(__doc__)
        return 2
    folder = Path(args[0]).expanduser()
    word = args[1] if len(args) > 1 else 'acoust'
    kept = folder / KEPT
    if '--undo' in sys.argv:
        for copy in sorted(kept.glob('*.txt')):
            shutil.copy2(copy, folder / copy.name)
            print('put back:', copy.name)
        return 0
    go = '--go' in sys.argv
    for act in sorted(folder.glob('*.txt')):
        with open(act, 'r', encoding='utf-8', newline='') as f:
            text = f.read()
        new, notes, done = change(text, word)
        print('%s: %s' % (act.name, ('%d channel(s) %s' % (done, 'changed' if go else 'would change')) if done else 'no channel with "%s" in its name' % word))
        print('\n'.join(notes))
        if go and done and new != text:
            kept.mkdir(exist_ok=True)
            if not (kept / act.name).exists():
                shutil.copy2(act, kept / act.name)
            with open(act, 'w', encoding='utf-8', newline='') as f:
                f.write(new)
    if not go:
        print('\nNothing was changed. Add --go to do it.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
