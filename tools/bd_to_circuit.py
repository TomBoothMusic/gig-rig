#!/usr/bin/env python3
"""Moves Tom's effect presets and songs from the first blue overdrive (`bd`) to the one built from its circuit
(`bluescircuit`, Blue overdrive (circuit)).

NOT RUN ON TOM'S FILES. It is here for the day Tom has listened to both and picked the circuit one; until then both
are offered and his saved sounds stay as they are.

  bd -> bluescircuit   Gain the same number and Tone the same number (both are the pedal's own knobs, 0 to 10). Level
                       (the first copy's dB) becomes the pedal's Level knob, set so the pedal is exactly as loud as
                       before on Tom's own take, so it pushes the amp as hard as before.

The first copy was muddier than the pedal: the move does not try to copy that. Tom's Tone settings were partly there to
fight the mud, so after the move a Tone a little lower than before may suit; that is for his ear.

The loudness tables were measured on Tom's electric take turned down to the level the rig's input really sees (24 dB
under the listening take), with each effect's own code; between their points the figures are joined by straight lines.

Folders it reads (give the GigRig documents folder, ~/Documents/GigRig):
  Effect presets/*.txt   the chains: each `slot=bd` block, its settings and on/off.
  Songs/*.txt            (Default sounds.txt too) the lines that name the effect: `set = chain N / bd / gain = 6`,
                         `switch ... = chain N / bd on off`. A song's own Level change is worked out with the song's own
                         Gain and Tone changes for that effect if it has them, else with Tom's usual Gain 6.55 and
                         Tone 5.9 (said in the list).

A copy of each file it changes goes first into "Before circuit blue overdrive" beside it (the app does not list that
folder), never over a copy already there. --undo puts the copies back.

  python3 tools/bd_to_circuit.py ~/Documents/GigRig            (says what it would do, changes nothing)
  python3 tools/bd_to_circuit.py ~/Documents/GigRig --go       (does it)
  python3 tools/bd_to_circuit.py ~/Documents/GigRig --undo     (puts every kept copy back)

The chains in use are in the app's memory: load the song again afterwards to hear them. Needs a build with the new
effect; an older build reports `bluescircuit` as an effect it does not know.
"""
import re
import shutil
import sys
from pathlib import Path

KEPT = 'Before circuit blue overdrive'

# The first copy's loudness over the dry take at Level 0 dB, by Gain 0..10 (rows) and Tone 0, 2.5, 5, 7.5, 10.
OLD = [
    [-6.28, -8.12, -9.63, -10.68, -11.10], [-2.94, -4.77, -6.28, -7.34, -7.75], [1.12, -0.71, -2.23, -3.28, -3.70],
    [5.44, 3.60, 2.08, 1.02, 0.60], [9.74, 7.90, 6.37, 5.30, 4.87], [13.65, 11.79, 10.26, 9.19, 8.76],
    [16.67, 14.80, 13.28, 12.26, 11.93], [18.55, 16.68, 15.22, 14.36, 14.33], [19.37, 17.53, 16.18, 15.61, 16.02],
    [19.40, 17.62, 16.43, 16.17, 17.03], [18.99, 17.26, 16.22, 16.22, 17.40]]
# The circuit one's loudness at Level 5, by Gain 0..10 (rows) and Tone 0, 2.5, 5, 7.5, 10.
NEW = [
    [2.00, 2.10, 2.47, 3.03, 3.72], [3.87, 3.98, 4.35, 4.91, 5.60], [6.21, 6.32, 6.68, 7.24, 7.93],
    [9.01, 9.12, 9.48, 10.04, 10.73], [12.23, 12.34, 12.69, 13.25, 13.94], [15.58, 15.68, 16.04, 16.59, 17.27],
    [18.53, 18.64, 18.99, 19.53, 20.21], [20.78, 20.89, 21.25, 21.80, 22.49], [22.30, 22.41, 22.78, 23.36, 24.07],
    [23.22, 23.34, 23.74, 24.34, 25.08], [23.76, 23.89, 24.30, 24.92, 25.68]]
# Its Level pot, 0 to 10 in halves (loudness at Gain 5, Tone 5; the pot is after the clipping, so only its difference counts).
POT = [-67.25, -11.57, -4.78, -0.46, 2.85, 5.62, 8.05, 10.25, 12.29, 14.21, 16.04, 17.80, 19.49, 21.15, 22.77, 24.38,
       25.97, 27.57, 29.19, 30.87, 32.65]
POT_AT5 = POT[10]

USUAL_GAIN, USUAL_TONE = 6.55, 5.9          # Tom's saved setting, for a song line that names a Level and nothing else
OLD_GAIN, OLD_TONE, OLD_LEVEL = 4.0, 5.0, 0.0   # where the first copy's knobs start (a preset that leaves one out)


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


def line_up(table, x, step):
    """table[k] is the figure at x = k * step; straight lines between."""
    x = clamp(x / step, 0, len(table) - 1)
    k = min(int(x), len(table) - 2)
    return table[k] + (table[k + 1] - table[k]) * (x - k)


def knob_for(table, target, step):
    """The knob position whose figure is target, in a table that rises (0 to 10)."""
    if target <= table[1]:
        return clamp(step * (target - table[0]) / (table[1] - table[0]), 0.0, step) if target > table[0] else 0.0
    for k in range(1, len(table) - 1):
        if target <= table[k + 1]:
            return step * (k + (target - table[k]) / (table[k + 1] - table[k]))
    return step * (len(table) - 1)


def loudness(table, gain, tone):
    return line_up([line_up(r, tone, 2.5) for r in table], gain, 1.0)


def level_knob(gain, tone, level_db):
    want = loudness(OLD, gain, tone) + level_db             # how loud the first one was
    have = loudness(NEW, gain, tone)                        # the circuit one at Level 5
    return round(clamp(knob_for(POT, POT_AT5 + want - have, 0.5), 0.0, 10.0), 2)


def number(text, default):
    try:
        return float(text)
    except (TypeError, ValueError):
        return default


def fmt(v):
    return ('%.2f' % v).rstrip('0').rstrip('.')


# --- presets ---------------------------------------------------------------------------------------------------------
def move_preset(text):
    lines = text.split('\n')
    out, notes, i = [], [], 0
    while i < len(lines):
        line = lines[i]
        kind = line.strip()[5:] if line.strip().startswith('slot=') else None
        if kind != 'bd':
            out.append(line)
            i += 1
            continue
        block, i = [], i + 1
        while i < len(lines) and not lines[i].strip().startswith('slot='):
            block.append(lines[i])
            i += 1
        trailing = []
        while block and (block[-1].strip() == '' or block[-1].startswith('#')):
            trailing.insert(0, block.pop())
        v = {}
        keep = []          # on=, and any lines this script does not know, kept as they are
        for b in block:
            k, _, val = b.partition('=')
            if k in ('gain', 'tone', 'level'):
                v[k] = val
            else:
                keep.append(b)
        g = clamp(number(v.get('gain'), OLD_GAIN), 0, 10)
        t = clamp(number(v.get('tone'), OLD_TONE), 0, 10)
        lv = number(v.get('level'), OLD_LEVEL)
        new = level_knob(g, t, lv)
        out.append('slot=bluescircuit')
        out += keep + ['level=' + fmt(new), 'tone=' + fmt(t), 'gain=' + fmt(g)]
        notes.append('blue overdrive: gain %s, tone %s, level %s dB -> level %s' % (fmt(g), fmt(t), fmt(lv), fmt(new)))
        out += trailing
    return '\n'.join(out), notes


# --- songs -----------------------------------------------------------------------------------------------------------
WORDS = r'(?:bd|blues driver style)'        # the effect's id and the name the app has always listed it under


def move_song(text):
    lines = text.split('\n')
    sets = {}
    pat = re.compile(r'^\s*set\s*=\s*([^/]+?)\s*/\s*(' + WORDS + r')(\s*#\d+)?\s*/\s*([^=]+?)\s*=\s*(.+?)\s*$', re.I)
    for line in lines:
        m = pat.match(line)
        if m:
            sets[(m.group(1).lower(), (m.group(3) or '').strip(), m.group(4).lower())] = m.group(5)
    out, notes = [], []
    for line in lines:
        new = line
        m = pat.match(line)
        if m:
            chain, nth, key, val = m.group(1), (m.group(3) or '').strip(), m.group(4).lower(), m.group(5)
            here = lambda k: number(sets.get((chain.lower(), nth, k)), None)
            word = ' #' + nth.lstrip('#') if nth else ''
            if key == 'level':
                g, t = here('gain'), here('tone')
                note = '' if g is not None and t is not None else \
                       ' (the song does not set both Gain and Tone: worked out at %s and %s where it is silent, check by ear)' \
                       % (fmt(USUAL_GAIN), fmt(USUAL_TONE))
                val = fmt(level_knob(clamp(USUAL_GAIN if g is None else g, 0, 10), clamp(USUAL_TONE if t is None else t, 0, 10),
                                     number(val, OLD_LEVEL)))
                notes.append('song level -> %s%s' % (val, note))
            new = 'set = %s / bluescircuit%s / %s = %s' % (chain, word, key, val)
        elif re.match(r'^\s*(set|switch)\b', line, re.I):
            new = re.sub(r'(/\s*)' + WORDS + r'(?=(\s*#\d+)?\s*(/|on off|$))', r'\1bluescircuit', line, flags=re.I)
        if new != line:
            notes.append('%s  ->  %s' % (line.strip(), new.strip()))
        out.append(new)
    return '\n'.join(out), notes


def files(root):
    for sub, mover in (('Effect presets', move_preset), ('Songs', move_song)):
        folder = root / sub
        if folder.is_dir():
            for f in sorted(folder.glob('*.txt')):
                yield folder, f, mover


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    root = Path(sys.argv[1]).expanduser()
    go, undo = '--go' in sys.argv, '--undo' in sys.argv
    if not (root / 'Effect presets').is_dir() and not (root / 'Songs').is_dir():
        print('No "Effect presets" or "Songs" folder in', root)
        return 1
    if undo:
        for sub in ('Effect presets', 'Songs'):
            kept = root / sub / KEPT
            if kept.is_dir():
                for f in sorted(kept.glob('*.txt')):
                    shutil.copy2(f, root / sub / f.name)
                    print('put back', sub + '/' + f.name)
        return 0
    changed = 0
    for folder, f, mover in files(root):
        text = f.read_text(encoding='utf-8', errors='replace')
        new, notes = mover(text)
        if new == text:
            continue
        changed += 1
        print(('MOVED  ' if go else 'would move  ') + folder.name + '/' + f.name)
        for n in notes:
            print('    ' + n)
        if go:
            kept = folder / KEPT
            kept.mkdir(exist_ok=True)
            if not (kept / f.name).exists():
                shutil.copy2(f, kept / f.name)
            f.write_text(new, encoding='utf-8')
    print('%d file(s) %s.' % (changed, 'moved' if go else 'would change (nothing written: add --go)'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
