#!/usr/bin/env python3
"""Moves Tom's effect presets and songs from the first gold overdrive and vibe to the ones built from their circuits.

Tom, 30 Dec 2026, after the listening page: the circuit ones "sound better in every circumstance". So every `klon`
becomes `horseman` (Gold overdrive (circuit)) and every `univibe` becomes `lampvibe` (Photocell vibe (circuit)), each
with settings matched as closely as they can be:

  klon -> horseman   Gain the same number (both are the pedal's Gain knob, 0 to 10). Treble at noon (5): the first copy
                     was far brighter than the circuit, and Tom's low Treble settings were there to tame it; noon is what
                     he heard on the page. Output (the first copy's dB) becomes the circuit's Output pot, set so the
                     pedal is exactly as loud as before on Tom's own take, so it pushes the amp as hard as before.
  univibe -> lampvibe  Speed in Hz the same (held to the unit's own 0.5 to 7.6 Hz), Intensity and Chorus/Vibrato the same.
                     Level (dB) becomes the unit's Volume knob, set so it is exactly as loud as before on Tom's take.

The loudness tables were measured on Tom's electric take (seconds 19 to 41 of the 10 Dec W1 take) with each effect's own
code; between their points the figures are joined by straight lines.

Folders it reads (give the GigRig documents folder, ~/Documents/GigRig):
  Effect presets/*.txt   the chains: each `slot=klon` / `slot=univibe` block, its settings and on/off.
  Songs/*.txt            (Default sounds.txt too) the lines that name either effect: `set = chain N / klon / gain = 6`,
                         `switch ... = chain N / klon on off`. A song's own Output or Level change is worked out with the
                         song's own Gain change for that effect if it has one, else with the Gain of 3 (said in the list).

A copy of each file it changes goes first into "Before circuit pedals" beside it (the app does not list that folder),
never over a copy already there. --undo puts the copies back.

  python3 tools/pedals_to_circuit.py ~/Documents/GigRig            (says what it would do, changes nothing)
  python3 tools/pedals_to_circuit.py ~/Documents/GigRig --go       (does it)
  python3 tools/pedals_to_circuit.py ~/Documents/GigRig --undo     (puts every kept copy back)

The chains in use are in the app's memory: load the song again afterwards to hear them. Needs a build with both new
effects (build 862 or later); an older build reports `horseman` and `lampvibe` as effects it does not know.
"""
import re
import shutil
import sys
from pathlib import Path

KEPT = 'Before circuit pedals'

# --- the gold overdrive -------------------------------------------------------------------------------------------
# The first copy's loudness over the dry take at Output 0 dB, by Gain 0..10 (rows) and Treble 0, 2.5, 5, 7.5, 10.
KLON = [
    [1.04, 1.43, 1.84, 2.34, 3.03], [0.95, 1.44, 1.97, 2.60, 3.45], [3.75, 4.38, 5.05, 5.85, 6.87],
    [8.61, 9.26, 9.94, 10.75, 11.78], [13.04, 13.68, 14.34, 15.12, 16.12], [16.47, 17.10, 17.74, 18.51, 19.50],
    [19.05, 19.67, 20.31, 21.08, 22.07], [20.99, 21.61, 22.26, 23.03, 24.05], [22.48, 23.10, 23.75, 24.55, 25.61],
    [23.64, 24.26, 24.93, 25.76, 26.85], [24.57, 25.19, 25.88, 26.73, 27.86]]
# The circuit one's loudness at Treble 5 and Output 5, by Gain 0..10.
HORSE = [11.17, 12.96, 13.96, 14.89, 15.89, 17.06, 18.46, 20.23, 22.53, 25.75, 30.25]
# Its Output pot, 0 to 10 in halves (loudness at Gain 3; the pot is after everything, so only its difference counts).
HPOT = [-118.87, -4.93, 1.05, 4.54, 7.01, 8.93, 10.49, 11.81, 12.96, 13.98, 14.89, 15.71, 16.47, 17.18, 17.83,
        18.45, 19.03, 19.58, 20.10, 20.60, 21.09]
HPOT_AT5 = HPOT[10]

# --- the vibe -------------------------------------------------------------------------------------------------------
# The first vibe's loudness at Level 0 dB (Speed 2 Hz), by mode (Chorus, Vibrato) and Intensity 0, 2.5, 5, 7.5, 10.
UNI = [[0.79, 0.45, -0.18, -0.94, -1.63], [0.00, 0.00, 0.00, 0.00, 0.00]]
# The circuit one's at Volume 8.5.
LAMP = [[-5.35, -2.47, -0.92, -1.04, -1.24], [2.15, 2.10, 2.00, 1.87, 1.80]]
# Its Volume knob, 0 to 10 in halves (Chorus, Intensity 7).
LVOL = [-200.0, -40.22, -33.43, -29.12, -25.81, -23.04, -20.60, -18.39, -16.34, -14.40, -12.56, -10.78, -9.06, -7.39,
        -5.74, -4.13, -2.54, -0.96, 0.59, 2.14, 3.67]
LVOL_AT85 = LVOL[17]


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


def klon_loudness(gain, treble):
    rows = [line_up(r, treble, 2.5) for r in KLON]
    return line_up(rows, gain, 1.0)


def vibe_loudness(table, mode, intensity):
    return line_up(table[1 if mode >= 0.5 else 0], intensity, 2.5)


def horseman_output(gain, treble, output_db):
    want = klon_loudness(gain, treble) + output_db                  # how loud the first one was
    have = line_up(HORSE, gain, 1.0)                                # the circuit one at Output 5
    return round(clamp(knob_for(HPOT, HPOT_AT5 + want - have, 0.5), 0.0, 10.0), 2)


def lamp_volume(mode, intensity, level_db):
    want = vibe_loudness(UNI, mode, intensity) + level_db
    have = vibe_loudness(LAMP, mode, intensity)                     # at Volume 8.5
    return round(clamp(knob_for(LVOL, LVOL_AT85 + want - have, 0.5), 0.0, 10.0), 2)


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
        if kind not in ('klon', 'univibe'):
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
        keep = []          # on=, and any text lines (key:...) or lines this script does not know, kept as they are
        for b in block:
            k, _, val = b.partition('=')
            if k in ('gain', 'treble', 'output', 'speed', 'intensity', 'mode', 'level'):
                v[k] = val
            else:
                keep.append(b)
        if kind == 'klon':
            g = clamp(number(v.get('gain'), 3.0), 0, 10)
            t = clamp(number(v.get('treble'), 5.0), 0, 10)
            o = number(v.get('output'), 0.0)
            new = horseman_output(g, t, o)
            out.append('slot=horseman')
            out += keep + ['gain=' + fmt(g), 'treble=5', 'output=' + fmt(new)]
            notes.append('gold overdrive: gain %s, treble %s -> 5, output %s dB -> %s' % (fmt(g), fmt(t), fmt(o), fmt(new)))
        else:
            s = clamp(number(v.get('speed'), 2.2), 0.5, 7.6)
            n = clamp(number(v.get('intensity'), 7.0), 0, 10)
            m = 1 if number(v.get('mode'), 0) >= 0.5 else 0
            lv = number(v.get('level'), 0.0)
            vol = lamp_volume(m, n, lv)
            out.append('slot=lampvibe')
            out += keep + ['speed=' + fmt(s), 'intensity=' + fmt(n), 'mode=' + str(m), 'volume=' + fmt(vol)]
            notes.append('vibe: speed %s Hz, intensity %s, %s, level %s dB -> volume %s'
                         % (fmt(s), fmt(n), 'vibrato' if m else 'chorus', fmt(lv), fmt(vol)))
        out += trailing
    return '\n'.join(out), notes


# --- songs -----------------------------------------------------------------------------------------------------------
KLON_WORDS = r'(?:klon|klon style)'
VIBE_WORDS = r'(?:univibe|uni-vibe)'


def move_song(text):
    lines = text.split('\n')
    # The song's own Gain (gold overdrive) and mode/intensity (vibe) per chain, for working out Output and Level.
    sets = {}
    pat = re.compile(r'^\s*set\s*=\s*([^/]+?)\s*/\s*(' + KLON_WORDS + '|' + VIBE_WORDS + r')(\s*#\d+)?\s*/\s*([^=]+?)\s*=\s*(.+?)\s*$', re.I)
    for line in lines:
        m = pat.match(line)
        if m:
            sets[(m.group(1).lower(), m.group(2).lower(), (m.group(3) or '').strip(), m.group(4).lower())] = m.group(5)
    out, notes = [], []
    for line in lines:
        new = line
        m = pat.match(line)
        if m:
            chain, eff, nth, key, val = m.group(1), m.group(2).lower(), (m.group(3) or '').strip(), m.group(4).lower(), m.group(5)
            here = lambda k, d: number(sets.get((chain.lower(), eff, nth, k)), d)
            word = ' #' + nth.lstrip('#') if nth else ''
            if eff.startswith('klon'):
                if key in ('treble',):
                    val = '5'
                elif key == 'output':
                    g = here('gain', None)
                    note = '' if g is not None else ' (the song sets no Gain: worked out at 3, check by ear)'
                    val = fmt(horseman_output(g if g is not None else 3.0, 5.0 if here('treble', None) is None else here('treble', 5), number(val, 0)))
                    notes.append('song output -> %s%s' % (val, note))
                new = 'set = %s / horseman%s / %s = %s' % (chain, word, key, val)
            else:
                if key == 'level':
                    key = 'volume'
                    val = fmt(lamp_volume(here('mode', 0), here('intensity', 7.0), number(val, 0)))
                elif key == 'speed':
                    val = fmt(clamp(number(val, 2.2), 0.5, 7.6))
                new = 'set = %s / lampvibe%s / %s = %s' % (chain, word, key, val)
        elif re.match(r'^\s*(set|switch)\b', line, re.I):
            new = re.sub(r'(/\s*)' + KLON_WORDS + r'(?=(\s*#\d+)?\s*(/|on off|$))', r'\1horseman', line, flags=re.I)
            new = re.sub(r'(/\s*)' + VIBE_WORDS + r'(?=(\s*#\d+)?\s*(/|on off|$))', r'\1lampvibe', new, flags=re.I)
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
