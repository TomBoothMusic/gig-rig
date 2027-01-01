#!/usr/bin/env python3
"""Moves Tom's effect presets and songs from the first gold overdrive, vibe, fuzz and wah to the ones built from their
circuits, and switches the green overdrive's circuit tone stage on (Tom's picks, 30 Dec 2026).

Fuzz: Fuzz kept, Volume matched for loudness on his take, Tone and Bias dropped (the pedal had neither). Wah: the Sixties
wah at its own settings (the first wah's heel, toe, Q and depth mean other things); a song's switch job "wah" (`chain 2 /
wah` at a line's end) drives either wah and is left alone. Green overdrive: `circuit=1`, every knob kept.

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
never over a copy already there. --undo puts the copies back
(tools/_keep.py: what it would write over is kept first in "Before undo <time>", a file changed after --go is
listed, and the folder is renamed "... (undone <time>)" so a later --go starts afresh).

  python3 tools/pedals_to_circuit.py ~/Documents/GigRig            (says what it would do, changes nothing)
  python3 tools/pedals_to_circuit.py ~/Documents/GigRig --go       (does it)
  python3 tools/pedals_to_circuit.py ~/Documents/GigRig --undo     (puts every kept copy back)

The chains in use are in the app's memory: load the song again afterwards to hear them. Needs a build with both new
effects (build 862 or later; the fuzz, wah and green overdrive's switch need the build after 30 Dec 2026's PR 338);
an older build reports the new ids as effects it does not know.
"""
import re
import sys
from pathlib import Path

import _keep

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


# --- the round fuzz (30 Dec 2026) ---------------------------------------------------------------------------------
# The first fuzz's loudness at Volume 0 dB, by Fuzz 0, 2, 4, 6, 8, 10 (rows), Tone 0, 5, 10, at Bias 5 or more
# (above 5 the bias hardly moves the level; Tom's 9.25 is there).
OLDFUZZ = [[2.49, 3.74, 5.54], [9.83, 11.08, 12.88], [15.70, 16.96, 18.80], [19.35, 20.65, 22.72],
           [21.07, 22.49, 24.92], [21.70, 23.23, 26.00]]
# The same at Bias 0 (it starves the sound: down to nothing at Fuzz 0).
OLDFUZZ_B0 = [[-40.0, -40.0, -40.0], [-15.07, -12.38, -8.02], [6.29, 8.04, 10.93], [15.67, 17.08, 19.33],
              [19.82, 21.23, 23.57], [21.35, 22.87, 25.57]]
# The circuit fuzz's loudness at Volume 10, by Fuzz 0..10 (its own knob law). Its Volume pot is after everything and
# logarithmic: 20 log10 of FaceFuzz::volumeTaper.
FACE = [16.39, 18.85, 20.88, 22.47, 23.66, 24.53, 25.14, 25.58, 25.89, 26.11, 26.25]


# The old fuzz's own starting settings (src/effects/fuzz/Fuzz.cpp): a preset or song holds only what was touched.
OLD_FUZZ_START = {'fuzz': 7.0, 'volume': 0.0, 'bias': 5.0, 'tone': 5.0}
# Settings the first wah and the circuit wah share, with the same meaning and range (src/effects/wah/Wah.cpp,
# src/effects/circuitwah/CircuitWah.cpp): carried over as they are.
WAH_CARRIED = [('glide', 20.0, 2000.0), ('level', -12.0, 12.0)]
# A song's own wah lines that stay: the pedal, those two, and a hand-written switch (`set = chain 2 / wah / on = 1`).
WAH_SONG_KEYS = ('pedal', 'glide', 'level', 'on')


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


def old_fuzz_loudness(fuzz, tone, bias):
    def grid(t):
        r = clamp(fuzz, 0, 10) / 2.0
        i = min(int(r), 4)
        c = clamp(tone, 0, 10) / 5.0
        j = min(int(c), 1)
        a = t[i][j] + (t[i][j + 1] - t[i][j]) * (c - j)
        b = t[i + 1][j] + (t[i + 1][j + 1] - t[i + 1][j]) * (c - j)
        return a + (b - a) * (r - i)
    w = clamp(bias, 0, 5) / 5.0
    return grid(OLDFUZZ_B0) + (grid(OLDFUZZ) - grid(OLDFUZZ_B0)) * w


def face_volume(fuzz, tone, bias, volume_db):
    import math
    want = old_fuzz_loudness(fuzz, tone, bias) + volume_db
    have = line_up(FACE, clamp(fuzz, 0, 10), 1.0)                  # at Volume 10
    share = 10 ** ((want - have) / 20.0)                           # of the Volume pot's track
    a = 4.3944
    if share >= 1.0:
        return 10.0
    return round(clamp(math.log(1.0 + share * (math.exp(a) - 1.0)) / a * 10.0, 0.0, 10.0), 2)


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
        if kind == 'ts':
            # The green overdrive keeps every knob and takes the circuit tone stage (Tom, 30 Dec 2026).
            out.append(line)
            i += 1
            j = i
            while j < len(lines) and not lines[j].strip().startswith('slot='):
                j += 1
            if not any(lines[k].startswith('circuit=') for k in range(i, j)):
                at = j
                while at > i and (lines[at - 1].strip() == '' or lines[at - 1].startswith('#')):
                    at -= 1
                out += lines[i:at] + ['circuit=1'] + lines[at:j]
                notes.append('green overdrive: circuit tone stage on, knobs kept')
            else:
                out += lines[i:j]
            i = j
            continue
        if kind not in ('klon', 'univibe', 'fuzz', 'wah'):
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
            if k in ('gain', 'treble', 'output', 'speed', 'intensity', 'mode', 'level', 'fuzz', 'tone', 'bias', 'volume',
                     'pedal', 'heel', 'toe', 'q', 'depth', 'glide'):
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
        elif kind == 'fuzz':
            # A preset holds only the settings that were touched: a missing one is at the old fuzz's own start
            # (src/effects/fuzz/Fuzz.cpp: Fuzz 7, Volume 0 dB, Bias 5, Tone 5).
            fz = clamp(number(v.get('fuzz'), OLD_FUZZ_START['fuzz']), 0, 10)
            t, b = number(v.get('tone'), OLD_FUZZ_START['tone']), number(v.get('bias'), OLD_FUZZ_START['bias'])
            vd = number(v.get('volume'), OLD_FUZZ_START['volume'])
            vol = face_volume(fz, t, b, vd)
            out.append('slot=facefuzz')
            out += keep + ['fuzz=' + fmt(fz), 'volume=' + fmt(vol)]
            notes.append('fuzz: fuzz %s kept, tone %s and bias %s gone, volume %s dB -> %s' % (fmt(fz), fmt(t), fmt(b), fmt(vd), fmt(vol)))
        elif kind == 'wah':
            # Glide and Level are the same settings on both wahs (ms 20 to 2000; dB -12 to 12, 0 where each starts):
            # they carry over. Heel, toe, Q and depth mean other things on the circuit.
            carried = []
            for k, lo, hi in WAH_CARRIED:
                if k in v:
                    carried.append('%s=%s' % (k, fmt(clamp(number(v[k], 0.0 if k == 'level' else 30.0), lo, hi))))
            out.append('slot=circuitwah')
            out += keep + ['model=1'] + carried
            notes.append('wah: the Sixties wah at its own settings (the first wah\'s heel, toe, Q and depth do not carry over%s)'
                         % ('; ' + ', '.join(carried) + ' kept' if carried else ''))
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
FUZZ_WORDS = r'(?:fuzz|fuzz face style)'
# The wah: only as an effect (`/ wah / setting` or `/ wah on off`). `chain 2 / wah` at a line's end is the switch job
# "wah", which drives whichever wah the chain has, and stays as it is.
WAH_WORDS = r'(?:wah|wah pedal)'


def move_song(text):
    lines = text.split('\n')
    # The song's own Gain (gold overdrive) and mode/intensity (vibe) per chain, for working out Output and Level.
    sets = {}
    pat = re.compile(r'^\s*set\s*=\s*([^/]+?)\s*/\s*(' + KLON_WORDS + '|' + VIBE_WORDS + '|' + FUZZ_WORDS + '|' + WAH_WORDS
                     + r')(\s*#\d+)?\s*/\s*([^=]+?)\s*=\s*(.+?)\s*$', re.I)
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
            if eff.startswith('fuzz'):
                if key in ('tone', 'bias'):
                    notes.append('%s  ->  (dropped: the circuit fuzz has no %s)' % (line.strip(), key))
                    continue
                if key == 'volume':
                    f_ = here('fuzz', None)
                    note = '' if f_ is not None else \
                        ' (the song sets no Fuzz: worked out at the old fuzz\'s start, %s, check by ear)' % fmt(OLD_FUZZ_START['fuzz'])
                    val = fmt(face_volume(f_ if f_ is not None else OLD_FUZZ_START['fuzz'], here('tone', OLD_FUZZ_START['tone']),
                                          here('bias', OLD_FUZZ_START['bias']), number(val, 0)))
                    notes.append('song fuzz volume -> %s%s' % (val, note))
                new = 'set = %s / facefuzz%s / %s = %s' % (chain, word, key, val)
            elif eff.startswith('wah'):
                if key not in WAH_SONG_KEYS:
                    notes.append('%s  ->  (dropped: the Sixties wah keeps its own %s)' % (line.strip(), key))
                    continue
                new = 'set = %s / circuitwah%s / %s = %s' % (chain, word, key, val)
            elif eff.startswith('klon'):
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
        elif re.match(r'^\s*(set|(?:bank\s+\d+\s+)?switch)\b', line, re.I):   # bank 2 rows too
            new = re.sub(r'(/\s*)' + KLON_WORDS + r'(?=(\s*#\d+)?\s*(/|on off|$))', r'\1horseman', line, flags=re.I)
            new = re.sub(r'(/\s*)' + VIBE_WORDS + r'(?=(\s*#\d+)?\s*(/|on off|$))', r'\1lampvibe', new, flags=re.I)
            new = re.sub(r'(/\s*)' + FUZZ_WORDS + r'(?=(\s*#\d+)?\s*(/|on off|$))', r'\1facefuzz', new, flags=re.I)
            new = re.sub(r'(/\s*)' + WAH_WORDS + r'(?=(\s*#\d+)?\s*(/|on off))', r'\1circuitwah', new, flags=re.I)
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
        _keep.undo([root / 'Effect presets', root / 'Songs'], KEPT)
        return 0
    changed = 0
    for folder, f, mover in files(root):
        text, form = _keep.read(f)                           # line ends, byte order mark and every byte kept
        new, notes = mover(text)
        if new == text:
            continue
        changed += 1
        print(('MOVED  ' if go else 'would move  ') + folder.name + '/' + f.name)
        for n in notes:
            print('    ' + n)
        if go:
            _keep.write(folder, KEPT, f, new, form)
    print('%d file(s) %s.' % (changed, 'moved' if go else 'would change (nothing written: add --go)'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
