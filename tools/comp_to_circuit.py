#!/usr/bin/env python3
"""Switches the FET limiter's Circuit on in Tom's effect presets and songs, and moves each one's Output so it is as
loud as it was (Tom, 31 Dec 2026: "New circuit ... maybe do the same for all instances in the app").

Every `comp` in a preset that does not already say `circuit=1` gets it, with every knob kept. The circuit does not
turn the sound down by exactly as much as the first compressor did at the same knobs, so the script moves `output`
by the difference: the compressor is as loud after as before, and Tom's balance holds. At Ratio 4, where every one of
his saved compressors is, the difference is small (a quarter of a dB at most at his Release settings); at 20 and All it is several dB when
the Input is pushed hard. Output is held to its own range, -30 to 20 dB. A move of less than 0.05 dB is left out.

HOW THE TABLE WAS MEASURED (31 Dec 2026). Tom's own dry electric take (20 s of strumming and picking), turned down
24 dB to the level the rig really sees and brought to the rig's 96 kHz, through the compressor's own code at Output 0
and Mix 100, once with Circuit off and once with it on, at every Ratio, Input 0, 5, 10, 20 and 30 dB, and at Attack 1,
3 and 7 and Release 1, 5 and 7. How loud each came out is by the hearing model the drives' bypass levels were found
with (time-varying Zwicker loudness, ISO 532-1, the mean over the take, the dry take played at 74 dB SPL), written
down as "the dry take turned up by this many dB sounds as loud". Between the points the figures are joined by straight
lines; Attack's and Release's parts are added to each other; under Input 0 nothing on this take is compressed, so a dB
of Input is a dB of loudness. Mix under 100 is worked out from the two figures (the compressed sound and the dry one
are in step, so their levels add); that sum was checked against the hearing model at eight settings, Tom's own among
them, and held within 0.1 dB. It is a guitar's table: on a voice or a bass the figures are close but not exact, so
listen once after the move.

Folders it reads (give the GigRig documents folder, ~/Documents/GigRig):
  Effect presets/*.txt   the chains: each `slot=comp` block.
  Songs/*.txt            (Default sounds.txt too) a song's own changes to a compressor, `set = chain N / comp / input
                         = 8`. A song that sets a compressor's Input, Output, Attack, Release, Ratio or Mix gets its
                         own Output line, worked out from the song's settings over the preset's, and a line
                         `set = chain N / comp / circuit = 1` that says it has been done. A song that only switches
                         a compressor on or off needs nothing: it takes the preset's.

NOT moved: the compressor slot on the mixer's channel strips (Mixer/Acts). It was left on the first compressor on
purpose when the circuit was built, an act keeps a whole strip in one file, and those are Tom's to ask for.

A copy of each file it changes goes first into "Before circuit compressor" beside it (the app does not list that
folder), never over a copy already there. --undo puts the copies back.

  python3 tools/comp_to_circuit.py ~/Documents/GigRig            (says what it would do, changes nothing)
  python3 tools/comp_to_circuit.py ~/Documents/GigRig --go       (does it)
  python3 tools/comp_to_circuit.py ~/Documents/GigRig --undo     (puts every kept copy back)

The chains in use are in the app's memory: load the song again afterwards to hear them. Needs a build with the
Circuit switch (build 889 or later); an older build ignores the line and plays the first compressor at the new Output.
"""
import math
import re
import shutil
import sys
from pathlib import Path

KEPT = 'Before circuit compressor'

# --- the table ------------------------------------------------------------------------------------------------------
# How loud the compressor is over the dry take at Output 0 and Mix 100, in dB, by Ratio (rows: 4, 8, 12, 20, All) and
# Input 0, 5, 10, 20, 30 dB. BEFORE is the first compressor, CIRCUIT the circuit; each at Attack 3 and Release 5.
INPUTS = [0.0, 5.0, 10.0, 20.0, 30.0]
BEFORE = (
    # at Attack 3, Release 5
    [[0.00, 4.88, 8.96, 13.47, 16.13],
     [0.00, 4.97, 9.30, 13.63, 15.17],
     [0.00, 5.00, 9.64, 14.54, 15.85],
     [0.00, 5.00, 9.91, 15.89, 17.23],
     [0.00, 4.89, 8.84, 11.52, 10.85]],
    # what Attack 1 adds, then Attack 7
    [[0.00, 0.03, 0.16, 0.39, 0.43],
     [0.00, 0.01, 0.13, 0.43, 0.50],
     [0.00, 0.00, 0.08, 0.42, 0.52],
     [0.00, 0.00, 0.03, 0.38, 0.53],
     [0.00, 0.04, 0.27, 0.83, 0.94]],
    [[0.00, -0.03, -0.10, -0.23, -0.24],
     [0.00, -0.01, -0.09, -0.25, -0.28],
     [0.00, 0.00, -0.07, -0.25, -0.29],
     [0.00, 0.00, -0.03, -0.23, -0.30],
     [0.00, -0.06, -0.28, -0.75, -0.82]],
    # what Release 1 adds, then Release 7
    [[0.00, -0.24, -0.96, -1.47, -1.49],
     [0.00, -0.10, -0.88, -1.70, -1.75],
     [0.00, -0.02, -0.63, -1.73, -1.84],
     [0.00, 0.00, -0.24, -1.70, -1.91],
     [0.00, -0.25, -1.22, -2.36, -2.39]],
    [[0.00, 0.05, 0.26, 0.59, 0.64],
     [0.00, 0.02, 0.22, 0.66, 0.76],
     [0.00, 0.00, 0.13, 0.66, 0.79],
     [0.00, 0.00, 0.04, 0.61, 0.81],
     [0.00, 0.05, 0.33, 0.97, 1.07]])
CIRCUIT = (
    # at Attack 3, Release 5
    [[0.00, 4.92, 8.97, 13.36, 15.91],
     [0.00, 4.83, 8.35, 11.29, 12.85],
     [0.00, 4.89, 8.52, 11.40, 12.59],
     [0.00, 4.95, 8.76, 11.77, 12.66],
     [1.00, 6.00, 10.90, 15.99, 15.88]],
    # what Attack 1 adds, then Attack 7
    [[0.00, 0.00, 0.05, 0.24, 0.49],
     [0.00, 0.02, 0.09, 0.31, 0.56],
     [0.00, 0.01, 0.07, 0.26, 0.51],
     [0.00, 0.00, 0.04, 0.19, 0.41],
     [0.00, 0.00, 0.06, 0.45, 0.81]],
    [[0.00, 0.00, -0.02, -0.13, -0.31],
     [0.00, -0.01, -0.04, -0.16, -0.36],
     [0.00, -0.01, -0.03, -0.13, -0.30],
     [0.00, 0.00, -0.02, -0.08, -0.21],
     [0.00, 0.00, -0.07, -0.18, -0.38]],
    # what Release 1 adds, then Release 7
    [[0.00, -0.27, -1.47, -2.39, -2.07],
     [0.00, -0.44, -1.91, -2.40, -2.03],
     [0.00, -0.33, -1.86, -2.49, -2.09],
     [0.00, -0.20, -1.71, -2.59, -2.19],
     [0.00, 0.00, -0.34, -2.30, -2.10]],
    [[0.00, 0.04, 0.38, 0.84, 0.91],
     [0.00, 0.08, 0.41, 0.72, 0.82],
     [0.00, 0.05, 0.38, 0.68, 0.79],
     [0.00, 0.03, 0.35, 0.66, 0.77],
     [0.00, 0.00, 0.07, 1.42, 1.73]])


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


def at_input(row, inp):
    """A row's figure at this Input: straight lines between the points, a dB for a dB under Input 0."""
    if inp <= INPUTS[0]:
        return row[0] + (inp - INPUTS[0])
    for k in range(len(INPUTS) - 1):
        if inp <= INPUTS[k + 1]:
            return row[k] + (row[k + 1] - row[k]) * (inp - INPUTS[k]) / (INPUTS[k + 1] - INPUTS[k])
    return row[-1]


def knob_part(low, high, knob, lo, mid, hi, row_at):
    """What a knob away from where the table was measured adds: nothing at mid, the low table at lo, the high at hi."""
    if knob < mid:
        return row_at(low) * (mid - clamp(knob, lo, mid)) / (mid - lo)
    return row_at(high) * (clamp(knob, mid, hi) - mid) / (hi - mid)


def loudness(tables, inp, ratio, attack, release, mix):
    """How loud over the dry take, at Output 0."""
    base, a1, a7, r1, r7 = tables
    r = int(clamp(round(ratio), 0, 4))
    g = at_input(base[r], inp)
    g += knob_part(a1, a7, attack, 1.0, 3.0, 7.0, lambda t: at_input(t[r], inp) - min(inp, 0.0))
    g += knob_part(r1, r7, release, 1.0, 5.0, 7.0, lambda t: at_input(t[r], inp) - min(inp, 0.0))
    m = clamp(mix, 0.0, 100.0) / 100.0
    return 20.0 * math.log10(max(1.0e-6, m * 10.0 ** (g / 20.0) + (1.0 - m)))


def output_move(v):
    """How far Output moves so the circuit is as loud as the first compressor at these settings."""
    args = (v['input'], v['ratio'], v['attack'], v['release'], v['mix'])
    return loudness(BEFORE, *args) - loudness(CIRCUIT, *args)


STARTS = {'input': 0.0, 'output': 0.0, 'attack': 3.0, 'release': 5.0, 'ratio': 0.0, 'mix': 100.0}
RATIO_WORDS = ['4', '8', '12', '20', 'All']


def number(text, default):
    try:
        return float(text)
    except (TypeError, ValueError):
        return default


def fmt(v):
    return ('%.2f' % v).rstrip('0').rstrip('.') if abs(v) >= 0.005 else '0'


def describe(v):
    return 'input %s, ratio %s, attack %s, release %s, mix %s' % (
        fmt(v['input']), RATIO_WORDS[int(clamp(round(v['ratio']), 0, 4))], fmt(v['attack']), fmt(v['release']), fmt(v['mix']))


def new_output(v):
    """(the new Output, a note for the list)."""
    move = output_move(v)
    if abs(move) < 0.05:
        return v['output'], 'output stays %s dB' % fmt(v['output'])
    want = v['output'] + move
    new = round(clamp(want, -30.0, 20.0), 2)
    held = '' if abs(new - want) < 0.006 else ' (held at the end of its range: %.1f dB short, check by ear)' % abs(want - new)
    return new, 'output %s dB -> %s%s' % (fmt(v['output']), fmt(new), held)


# --- presets ---------------------------------------------------------------------------------------------------------
def comp_slots(text):
    """Each `slot=comp` block of a preset: (first line after `slot=`, one past its last line, its settings)."""
    lines = text.split('\n')
    found, i = [], 0
    while i < len(lines):
        if lines[i].strip() != 'slot=comp':
            i += 1
            continue
        j = i + 1
        while j < len(lines) and not lines[j].strip().startswith('slot='):
            j += 1
        v = dict(STARTS)
        circuit = False
        for b in lines[i + 1:j]:
            k, _, val = b.partition('=')
            k = k.strip()
            if k in STARTS:
                v[k] = number(val, STARTS[k])
            elif k == 'circuit':
                circuit = number(val, 0.0) >= 0.5
        v['circuit'] = circuit
        found.append((i + 1, j, v))
        i = j
    return found


def move_preset(text, _root=None):
    lines = text.split('\n')
    notes = []
    for first, end, v in reversed(comp_slots(text)):
        if v['circuit']:
            continue
        new, note = new_output(v)
        block = [b for b in lines[first:end] if b.partition('=')[0].strip() != 'circuit']
        trailing = []
        while block and (block[-1].strip() == '' or block[-1].startswith('#')):
            trailing.insert(0, block.pop())
        if new != v['output']:
            if any(b.partition('=')[0].strip() == 'output' for b in block):
                block = ['output=' + fmt(new) if b.partition('=')[0].strip() == 'output' else b for b in block]
            else:
                block.append('output=' + fmt(new))
        block.append('circuit=1')
        lines[first:end] = block + trailing
        notes.insert(0, 'compressor (%s): Circuit on, %s' % (describe(v), note))
    return '\n'.join(lines), notes


# --- songs -----------------------------------------------------------------------------------------------------------
COMP_WORDS = r'(?:comp|1176 style compressor)'
SET = re.compile(r'^\s*set\s*=\s*([^/]+?)\s*/\s*' + COMP_WORDS + r'(\s*#\s*\d+)?\s*/\s*([^=/]+?)\s*=\s*(.+?)\s*$', re.I)
CHAIN = re.compile(r'^\s*(chain\s*\d+)\s*=\s*(.+?)\s*$', re.I)


def squash(words):
    return re.sub(r'\s+', ' ', words.strip().lower())


def chain_presets(text):
    """chain words -> the presets a song stacks on that chain, in order."""
    presets = {}
    for line in text.split('\n'):
        m = CHAIN.match(line)
        if m:
            presets.setdefault(squash(m.group(1)), []).append(m.group(2))
    return presets


def preset_comps(root, names):
    """The compressors of the presets stacked on a chain, as they are on the disk (before this run moves them)."""
    comps = []
    for name in names:
        f = root / 'Effect presets' / (name + '.txt')
        kept = root / 'Effect presets' / KEPT / (name + '.txt')
        if f.is_file():
            comps += [v for _, _, v in comp_slots(f.read_bytes().decode('utf-8', errors='replace').replace('\r\n', '\n'))]
        elif kept.is_file():
            comps += [v for _, _, v in comp_slots(kept.read_text(encoding='utf-8', errors='replace'))]
    return comps


def move_song(text, root):
    lines = text.split('\n')
    # What the song sets on each compressor: (chain, which one) -> {setting: value}, and where its lines are.
    sets, where, spelled = {}, {}, {}
    for n, line in enumerate(lines):
        m = SET.match(line)
        if m:
            key = (squash(m.group(1)), int(re.sub(r'\D', '', m.group(2) or '') or 1))
            sets.setdefault(key, {})[m.group(3).strip().lower()] = m.group(4)
            where.setdefault(key, []).append(n)
            spelled[key] = (m.group(1), (m.group(2) or '').strip())
    notes, add_after, replace = [], {}, {}
    default = root / 'Songs' / 'Default sounds.txt'
    default_presets = chain_presets(default.read_text(encoding='utf-8', errors='replace')) if default.is_file() else {}
    own_presets = chain_presets(text)
    for key, song in sets.items():
        chain, nth = key
        if number(song.get('circuit'), 0.0) >= 0.5:
            continue                                        # done before
        if not any(k in song for k in ('input', 'output', 'attack', 'release', 'ratio', 'mix')):
            continue                                        # only on or off: the preset's own
        comps = preset_comps(root, own_presets.get(chain) or default_presets.get(chain) or [])
        chain_words, nth_words = spelled[key]
        words = '%s / comp%s' % (chain_words, ' ' + nth_words if nth_words else '')
        if nth > len(comps):
            notes.append('%s: the song sets a compressor this script cannot find in the chain\'s presets; left alone, check by ear' % words)
            continue
        base = comps[nth - 1]
        if base['circuit']:
            continue                                        # the preset already had the circuit when the song was set by ear
        v = dict(base)
        for k in STARTS:
            if k in song:
                v[k] = number(song[k], base[k])
        new, note = new_output(v)
        last = where[key][-1]
        extra = ['set = %s / circuit = 1' % words]
        if new != v['output']:
            if 'output' in song:
                for n in where[key]:
                    m = SET.match(lines[n])
                    if m.group(3).strip().lower() == 'output':
                        replace[n] = 'set = %s / output = %s' % (words, fmt(new))
            else:
                extra.insert(0, 'set = %s / output = %s' % (words, fmt(new)))
        elif 'output' not in song and abs(v['output'] - base['output']) < 0.006:
            # The preset's own Output moves with the preset; the song must hold the one worked out for its own knobs.
            extra.insert(0, 'set = %s / output = %s' % (words, fmt(new)))
        add_after[last] = extra
        notes.append('%s (%s): Circuit on, %s' % (words, describe(v), note))
    if not add_after and not replace:
        return text, notes
    out = []
    for n, line in enumerate(lines):
        out.append(replace.get(n, line))
        out += add_after.get(n, [])
    return '\n'.join(out), notes


def files(root):
    # Songs first: a song's own Output is worked out from its presets as they were.
    for sub, mover in (('Songs', move_song), ('Effect presets', move_preset)):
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
        raw = f.read_bytes().decode('utf-8', errors='replace')
        windows = '\r\n' in raw                              # a file keeps the line ends it has
        text = raw.replace('\r\n', '\n')
        new, notes = mover(text, root)
        if new == text:
            for n in notes:
                print('NOTE  ' + folder.name + '/' + f.name + ': ' + n)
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
            f.write_bytes((new.replace('\n', '\r\n') if windows else new).encode('utf-8'))
    print('%d file(s) %s.' % (changed, 'moved' if go else 'would change (nothing written: add --go)'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
