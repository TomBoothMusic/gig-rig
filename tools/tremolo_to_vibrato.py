#!/usr/bin/env python3
"""Moves Tom's effect presets and songs from the first tremolo to the two built from circuits.

Tom, 30 Dec 2026: the tremolo belongs on the amp's face, called Vibrato as the amp calls it, with a tremolo pedal from
its circuit for the acoustic chain and anywhere else. So each `tremolo` in a saved chain goes one of two ways:

  into the amp's own Vibrato   when the chain has an `amp` before it whose capture is drawn as the combo (the amp that
                               has the circuit). The tremolo's slot is taken out; the amp gains Vibrato (on as the
                               tremolo was), Speed and Intensity.
  into the tremolo pedal       (`wavetrem`) everywhere else: the acoustic chain, a chain with no amp, an amp capture
                               drawn as other gear. The slot stays where it was, as the new pedal.

How the settings are matched (all measured with the effects' own code on a steady tone; straight lines between points):

  Speed     the same pulses a second. The amp's Speed knob runs from about 3.1 a second (at 1) to 11 (at 10): a slower
            tremolo than that cannot be had from the amp's circuit and is set to 1 (said in the list, so Tom can leave
            that chain on the pedal instead). The pedal's Rate runs from 0.8 to 10 a second.
  Intensity the same dip in dB at the bottom of each pulse (the old Intensity in percent is 1 less that share of the
            level), as the amp's Intensity knob or the pedal's Depth knob.
  Shape     the pedal's Wave, matched by how long the pulse spends between loud and quiet (the old pulse was rounder
            than the pedal's triangle, so the old 0 lands near Wave 6). The amp has no such knob: its pulse is the
            lamp's own, and the old Shape is let go.
  Level     the pedal's top is 1 to 2.5 dB under the guitar (the real pedal's own drop); its Level, ours, is set to give
            that back, so the loud part of each pulse is as loud as before. The amp's needs nothing.

Not the same, and said here so nobody is surprised: the amp's Vibrato pulses the amp itself, so a reverb or delay AFTER
the amp in the chain is no longer pulsed with it, as it was with the tremolo at the chain's end.

Folders it reads (give the GigRig documents folder, ~/Documents/GigRig):
  Effect presets/*.txt   the chains: each `slot=tremolo` block, its settings and on/off, and the `slot=amp` before it.
  Songs/*.txt            (Default sounds.txt too) the lines that name the tremolo: `set = chain N / tremolo / speed = 3`,
                         `set = chain N / tremolo / on`, `switch ... = chain N / tremolo on off`. Which way a song's line
                         goes follows the presets that song loads on that chain (its own `chain N =` lines, else the
                         Default sounds'), as this script moved them.
  Gear names.txt         Tom's own lines `amp: <words> = ... | look` say which captures are drawn as the combo.

A copy of each file it changes goes first into "Before amp vibrato" beside it (the app does not list that folder),
never over a copy already there. --undo puts the copies back.

  python3 tools/tremolo_to_vibrato.py ~/Documents/GigRig            (says what it would do, changes nothing)
  python3 tools/tremolo_to_vibrato.py ~/Documents/GigRig --go       (does it)
  python3 tools/tremolo_to_vibrato.py ~/Documents/GigRig --undo     (puts every kept copy back)

The chains in use are in the app's memory: load the song again afterwards to hear them. Needs a build with the amp's
Vibrato and the new pedal; an older build reports `wavetrem` as an effect it does not know.
"""
import math
import re
import shutil
import sys
from pathlib import Path

KEPT = 'Before amp vibrato'

# --- the amp's Vibrato ----------------------------------------------------------------------------------------------
# Pulses a second by the Speed knob, 1 to 10 in halves.
AMP_HZ = [3.10, 3.47, 3.87, 4.31, 4.79, 5.29, 5.82, 6.37, 6.92, 7.48, 8.02, 8.54, 9.02, 9.47, 9.86, 10.21, 10.51, 10.77, 10.98]
# The dip at the bottom of a pulse in dB by the Intensity knob, 1 to 10 in halves (at Speed 5).
AMP_DIP = [0.00, 0.92, 1.97, 3.14, 4.45, 5.90, 7.48, 9.19, 11.02, 12.97, 15.04, 17.24, 19.58, 22.11, 24.88, 27.99, 31.65, 36.32, 43.57]

# --- the tremolo pedal ----------------------------------------------------------------------------------------------
# Pulses a second by the Rate knob, 0 to 10 in halves.
PEDAL_HZ = [0.78, 1.11, 1.41, 1.69, 1.96, 2.23, 2.50, 2.77, 3.06, 3.35, 3.67, 4.01, 4.38, 4.78, 5.23, 5.75, 6.33, 7.01, 7.82, 8.80, 10.00]
# The dip in dB by Wave 0..10 (rows) and Depth 0 to 10 in halves (60 = silent).
PEDAL_DIP = [
    [0.00, 0.23, 0.47, 0.72, 0.98, 1.25, 1.53, 1.83, 2.15, 2.48, 2.84, 3.22, 3.62, 4.05, 4.52, 5.02, 5.56, 6.16, 6.82, 7.54, 8.36],
    [0.00, 0.25, 0.50, 0.77, 1.04, 1.33, 1.64, 1.96, 2.29, 2.65, 3.02, 3.42, 3.85, 4.31, 4.80, 5.33, 5.91, 6.55, 7.24, 8.02, 8.88],
    [0.00, 0.27, 0.55, 0.84, 1.14, 1.46, 1.79, 2.14, 2.50, 2.89, 3.30, 3.74, 4.20, 4.70, 5.23, 5.81, 6.44, 7.13, 7.89, 8.74, 9.70],
    [0.00, 0.29, 0.58, 0.89, 1.22, 1.56, 1.91, 2.28, 2.67, 3.09, 3.53, 4.00, 4.50, 5.03, 5.61, 6.24, 6.92, 7.68, 8.51, 9.45, 10.52],
    [0.00, 0.30, 0.62, 0.95, 1.29, 1.65, 2.03, 2.43, 2.85, 3.30, 3.77, 4.28, 4.83, 5.42, 6.06, 6.76, 7.53, 8.38, 9.35, 10.45, 11.73],
    [0.00, 0.33, 0.67, 1.03, 1.40, 1.80, 2.21, 2.65, 3.12, 3.62, 4.16, 4.73, 5.36, 6.04, 6.78, 7.61, 8.54, 9.60, 10.82, 12.26, 14.02],
    [0.00, 0.37, 0.75, 1.15, 1.58, 2.03, 2.51, 3.02, 3.56, 4.15, 4.79, 5.48, 6.24, 7.09, 8.05, 9.13, 10.39, 11.89, 13.74, 16.12, 19.48],
    [0.00, 0.41, 0.84, 1.29, 1.78, 2.29, 2.85, 3.44, 4.09, 4.79, 5.56, 6.41, 7.37, 8.46, 9.72, 11.22, 13.06, 15.42, 18.73, 24.23, 43.76],
    [0.00, 0.41, 0.85, 1.32, 1.81, 2.34, 2.90, 3.52, 4.18, 4.90, 5.70, 6.59, 7.58, 8.72, 10.03, 11.60, 13.54, 16.07, 19.68, 26.06, 60.00],
    [0.00, 0.41, 0.85, 1.32, 1.81, 2.34, 2.91, 3.52, 4.19, 4.92, 5.72, 6.61, 7.61, 8.74, 10.07, 11.65, 13.59, 16.13, 19.77, 26.22, 60.00],
    [0.00, 0.41, 0.85, 1.32, 1.81, 2.34, 2.91, 3.53, 4.19, 4.92, 5.72, 6.61, 7.61, 8.75, 10.07, 11.65, 13.60, 16.14, 19.78, 26.25, 60.00]]
# The top of a pulse against the guitar in dB (Level 0), by Wave 0..10 and Depth 0, 2.5, 5, 7.5, 10.
PEDAL_TOP = [
    [-1.03, -1.54, -1.96, -2.29, -2.52], [-1.03, -1.48, -1.84, -2.10, -2.26], [-1.03, -1.39, -1.65, -1.82, -1.87],
    [-1.03, -1.35, -1.58, -1.71, -1.74], [-1.03, -1.35, -1.57, -1.70, -1.73], [-1.03, -1.35, -1.57, -1.70, -1.73],
    [-1.03, -1.35, -1.57, -1.70, -1.73], [-1.03, -1.35, -1.57, -1.70, -1.73], [-1.03, -1.35, -1.57, -1.70, -1.73],
    [-1.03, -1.35, -1.57, -1.70, -1.73], [-1.03, -1.35, -1.57, -1.70, -1.73]]
# How long a pulse spends between loud and quiet (the share of the time in the middle half of its swing):
# the first tremolo by Shape 0..10, the pedal by Wave 0..10. Less = squarer.
OLD_MID = [0.30, 0.26, 0.21, 0.18, 0.14, 0.12, 0.10, 0.10, 0.08, 0.07, 0.07]
PEDAL_MID = [0.47, 0.47, 0.47, 0.44, 0.38, 0.34, 0.28, 0.23, 0.17, 0.12, 0.08]

# The first tremolo's settings when a file leaves one out.
OLD_SPEED, OLD_INTENSITY, OLD_SHAPE = 4.5, 30.0, 3.0


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


def line_up(table, x, step=1.0):
    """table[k] is the figure at x = k * step; straight lines between."""
    x = clamp(x / step, 0, len(table) - 1)
    k = min(int(x), len(table) - 2)
    return table[k] + (table[k + 1] - table[k]) * (x - k)


def place_in(table, target):
    """Where target sits in a table that only rises or only falls, as a place 0 .. len - 1 (held to its ends)."""
    rising = table[-1] >= table[0]
    for k in range(len(table) - 1):
        a, b = table[k], table[k + 1]
        if a == b:
            continue
        if (a <= target <= b) if rising else (a >= target >= b):
            return k + (target - a) / (b - a)
    first_ok = (target <= table[0]) if rising else (target >= table[0])
    return 0.0 if first_ok else float(len(table) - 1)


def dip_db(intensity_percent):
    left = 1.0 - clamp(intensity_percent, 0.0, 100.0) / 100.0
    return 60.0 if left <= 0.001 else -20.0 * math.log10(left)


def amp_speed(hz):
    return round(1.0 + 0.5 * place_in(AMP_HZ, hz), 2)


def amp_intensity(percent):
    return round(1.0 + 0.5 * place_in(AMP_DIP, dip_db(percent)), 2)


def pedal_rate(hz):
    return round(0.5 * place_in(PEDAL_HZ, hz), 2)


def pedal_wave(shape):
    return round(place_in(PEDAL_MID, line_up(OLD_MID, clamp(shape, 0, 10))), 2)


def pedal_depth(percent, wave):
    row = [line_up([PEDAL_DIP[w][d] for w in range(11)], wave) for d in range(21)]
    return round(0.5 * place_in(row, dip_db(percent)), 2)


def pedal_level(wave, depth):
    row = [line_up([PEDAL_TOP[w][d] for w in range(11)], wave) for d in range(5)]
    return round(-line_up(row, depth, 2.5), 1)


def number(text, default):
    try:
        return float(text)
    except (TypeError, ValueError):
        return default


def fmt(v):
    return ('%.2f' % v).rstrip('0').rstrip('.')


# --- which captures are the combo -----------------------------------------------------------------------------------
def capture_looks(root):
    """Tom's `amp: <words> = name | small line | maker | look` lines: (words, look), as the page reads them."""
    looks = []
    f = root / 'Gear names.txt'
    if f.is_file():
        for line in f.read_text(encoding='utf-8', errors='replace').split('\n'):
            line = line.split('#')[0]
            if not line.strip().lower().startswith('amp:') or '=' not in line:
                continue
            words, _, rest = line.partition('=')
            parts = [p.strip() for p in rest.split('|')]
            looks.append((words.strip()[4:].strip().lower(), parts[3].lower() if len(parts) > 3 else ''))
    return looks


def is_combo(model, looks):
    """The page's own rule (ampCapture in remote/gear.js): Tom's longest matching line, else a plain word in the name."""
    model = (model or '').lower()
    own = None
    if model:
        for words, look in looks:
            if words and words in model and (own is None or len(words) > len(own[0])):
                own = (words, look)
    if own and own[1]:
        return own[1] == 'combo'
    return not re.search(r'\bcab\b|flip ?top|\bdi\b|\bhead\b|top ?boost', model)


# --- presets ---------------------------------------------------------------------------------------------------------
def blocks_of(text):
    """The file's opening lines, then one list of lines per slot (its `slot=` line first)."""
    head, blocks = [], []
    for line in text.split('\n'):
        if line.strip().startswith('slot='):
            blocks.append([line])
        elif blocks:
            blocks[-1].append(line)
        else:
            head.append(line)
    return head, blocks


def values_of(block):
    v = {}
    for b in block[1:]:
        k, _, val = b.partition('=')
        v[k.strip()] = val.strip()
    return v


def move_preset(text, looks):
    """Returns the new text, what was done in words, and the way each tremolo went ('amp' / 'pedal') with its old Shape."""
    head, blocks = blocks_of(text)
    notes, ways, out = [], [], []
    for block in blocks:
        kind = block[0].strip()[5:]
        if kind != 'tremolo':
            out.append(block)
            continue
        trailing = []
        while len(block) > 1 and (block[-1].strip() == '' or block[-1].startswith('#')):
            trailing.insert(0, block.pop())
        v = values_of(block)
        hz = number(v.get('speed'), OLD_SPEED)
        pc = number(v.get('intensity'), OLD_INTENSITY)
        shape = number(v.get('shape'), OLD_SHAPE)
        on = v.get('on', '1')
        keep = [b for b in block[1:] if b.partition('=')[0].strip() not in ('speed', 'intensity', 'shape', 'on')]
        amp = next((b for b in reversed(out) if b[0].strip() == 'slot=amp'), None)
        if amp is not None and is_combo(values_of(amp).get('text.model', ''), looks):
            sp, it = amp_speed(hz), amp_intensity(pc)
            tail = []
            while len(amp) > 1 and (amp[-1].strip() == '' or amp[-1].startswith('#')):
                tail.insert(0, amp.pop())
            amp[:] = [b for b in amp if b.partition('=')[0].strip() not in ('vibrato', 'speed', 'intensity')]
            amp += ['vibrato=' + ('0' if on == '0' else '1'), 'speed=' + fmt(sp), 'intensity=' + fmt(it)] + tail
            if out and trailing:
                out[-1] += trailing
            slow = '  (SLOWER than the amp can go: its slowest is 3.1 a second)' if hz < AMP_HZ[0] - 0.02 else ''
            notes.append('tremolo -> the amp\'s Vibrato %s: %s a second -> Speed %s%s, intensity %s%% (%.1f dB) -> Intensity %s, shape %s let go'
                         % ('on' if on != '0' else 'off', fmt(hz), fmt(sp), slow, fmt(pc), dip_db(pc), fmt(it), fmt(shape)))
            ways.append(('amp', shape))
        else:
            w = pedal_wave(shape)
            d = pedal_depth(pc, w)
            lv = pedal_level(w, d)
            out.append(['slot=wavetrem', 'on=' + on] + keep
                       + ['rate=' + fmt(pedal_rate(hz)), 'wave=' + fmt(w), 'depth=' + fmt(d), 'level=' + fmt(lv)] + trailing)
            why = 'no amp before it' if amp is None else 'the amp\'s capture is not the combo'
            notes.append('tremolo -> the tremolo pedal (%s): %s a second -> Rate %s, shape %s -> Wave %s, intensity %s%% (%.1f dB) -> Depth %s, Level +%s dB'
                         % (why, fmt(hz), fmt(pedal_rate(hz)), fmt(shape), fmt(w), fmt(pc), dip_db(pc), fmt(d), fmt(lv)))
            ways.append(('pedal', shape))
    return '\n'.join(head + [b for block in out for b in block]), notes, ways


# --- songs -----------------------------------------------------------------------------------------------------------
SET = re.compile(r'^\s*set\s*=\s*([^/]+?)\s*/\s*tremolo(\s*#\d+)?\s*/\s*(.+?)\s*$', re.I)
SWITCH = re.compile(r'^(\s*(?:bank\s+\d+\s+)?switch\b[^=]*=\s*)([^/]+?)(\s*/\s*)tremolo(\s*#\d+)?\s+on\s+off\s*$', re.I)
CHAIN = re.compile(r'^\s*chain\s+(\d+)\s*=\s*(.+?)\s*$', re.I)
CALLED = re.compile(r'^#\s*chain\s+(\d+)\s+was called\s+"(.*)"', re.I)


def chain_number(words, names):
    w = words.strip().lower()
    m = re.match(r'^chain\s+(\d+)$', w)
    if m:
        return int(m.group(1))
    return names.get(w)


def song_facts(text):
    """The presets a song loads per chain, and what its chains were called."""
    presets, names = {}, {}
    for line in text.split('\n'):
        m = CALLED.match(line)
        if m:
            names[m.group(2).strip().lower()] = int(m.group(1))
        m = CHAIN.match(line)
        if m:
            presets.setdefault(int(m.group(1)), []).append(m.group(2).strip().lower())
    return presets, names


def move_song(text, ways_by_preset, default_presets):
    presets, names = song_facts(text)
    lines = text.split('\n')

    def way_for(chain_words):
        n = chain_number(chain_words, names)
        if n is None:
            return None, OLD_SHAPE
        found = None
        for p in presets.get(n) or default_presets.get(n) or []:
            for way in ways_by_preset.get(p, []):
                found = way                      # a later preset on the chain is stacked after: the last tremolo wins
        return found if found else (None, OLD_SHAPE)

    # the song's own Shape per chain, for working out the pedal's Depth
    shapes = {}
    for line in lines:
        m = SET.match(line)
        if m and m.group(3).lower().replace(' ', '').startswith('shape='):
            shapes[m.group(1).strip().lower()] = number(m.group(3).partition('=')[2], OLD_SHAPE)

    out, notes = [], []
    for line in lines:
        new = line
        m, s = SET.match(line), SWITCH.match(line)
        if m:
            chain, nth, what = m.group(1), (m.group(2) or '').strip(), m.group(3)
            (way, preset_shape) = way_for(chain)
            key, _, val = what.partition('=')
            key, val = key.strip().lower(), val.strip()
            if way is None:
                notes.append('LEFT AS IT IS (no moved preset found for its chain): ' + line.strip())
            elif way == 'amp':
                if key in ('on', 'off'):
                    new = 'set = %s / amp / vibrato = %s' % (chain, key)
                elif key == 'speed':
                    hz = number(val, OLD_SPEED)
                    new = 'set = %s / amp / speed = %s' % (chain, fmt(amp_speed(hz)))
                    if hz < AMP_HZ[0] - 0.02:
                        notes.append('    (%s a second is SLOWER than the amp can go: set to its slowest, 3.1)' % fmt(hz))
                elif key == 'intensity':
                    new = 'set = %s / amp / intensity = %s' % (chain, fmt(amp_intensity(number(val, OLD_INTENSITY))))
                else:
                    new = None                    # Shape: the amp has no such knob
            else:
                word = ' ' + nth if nth else ''
                shape = shapes.get(chain.strip().lower(), preset_shape)
                if key in ('on', 'off'):
                    new = 'set = %s / wavetrem%s / %s' % (chain, word, key)
                elif key == 'speed':
                    new = 'set = %s / wavetrem%s / rate = %s' % (chain, word, fmt(pedal_rate(number(val, OLD_SPEED))))
                elif key == 'shape':
                    new = 'set = %s / wavetrem%s / wave = %s' % (chain, word, fmt(pedal_wave(number(val, OLD_SHAPE))))
                elif key == 'intensity':
                    new = 'set = %s / wavetrem%s / depth = %s' % (chain, word, fmt(pedal_depth(number(val, OLD_INTENSITY), pedal_wave(shape))))
        elif s:
            (way, _) = way_for(s.group(2))
            if way == 'amp':
                new = '%s%s%samp vibrato' % (s.group(1), s.group(2), s.group(3))
            elif way == 'pedal':
                new = '%s%s%swavetrem%s on off' % (s.group(1), s.group(2), s.group(3), s.group(4) or '')
            else:
                notes.append('LEFT AS IT IS (no moved preset found for its chain): ' + line.strip())
        if new is None:
            notes.append('%s  ->  (taken out: the amp\'s Vibrato has no Shape)' % line.strip())
            continue
        if new != line:
            notes.append('%s  ->  %s' % (line.strip(), new.strip()))
        out.append(new)
    return '\n'.join(out), notes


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

    looks = capture_looks(root)
    changed, plans, ways_by_preset = 0, [], {}
    folder = root / 'Effect presets'
    if folder.is_dir():
        for f in sorted(folder.glob('*.txt')):
            text = f.read_text(encoding='utf-8', errors='replace')
            new, notes, ways = move_preset(text, looks)
            if ways:
                ways_by_preset[f.stem.lower()] = ways
            if new != text:
                plans.append((folder, f, new, notes))
    # A preset already moved by an earlier run still says which way its chain's song lines go.
        for f in sorted(folder.glob('*.txt')):
            if f.stem.lower() in ways_by_preset:
                continue
            _, blocks = blocks_of(f.read_text(encoding='utf-8', errors='replace'))
            for b in blocks:
                if b[0].strip() == 'slot=wavetrem':
                    ways_by_preset.setdefault(f.stem.lower(), []).append(('pedal', OLD_SHAPE))
                elif b[0].strip() == 'slot=amp' and 'vibrato' in values_of(b):
                    ways_by_preset.setdefault(f.stem.lower(), []).append(('amp', OLD_SHAPE))
    folder = root / 'Songs'
    if folder.is_dir():
        default = folder / 'Default sounds.txt'
        default_presets = song_facts(default.read_text(encoding='utf-8', errors='replace'))[0] if default.is_file() else {}
        for f in sorted(folder.glob('*.txt')):
            text = f.read_text(encoding='utf-8', errors='replace')
            new, notes = move_song(text, ways_by_preset, default_presets)
            if new != text or notes:
                plans.append((folder, f, new, notes))

    for folder, f, new, notes in plans:
        text = f.read_text(encoding='utf-8', errors='replace')
        if new != text:
            changed += 1
            print(('MOVED  ' if go else 'would move  ') + folder.name + '/' + f.name)
        else:
            print('not changed  ' + folder.name + '/' + f.name)
        for n in notes:
            print('    ' + n)
        if go and new != text:
            kept = folder / KEPT
            kept.mkdir(exist_ok=True)
            if not (kept / f.name).exists():
                shutil.copy2(f, kept / f.name)
            f.write_text(new, encoding='utf-8')
    print('%d file(s) %s.' % (changed, 'moved' if go else 'would change (nothing written: add --go)'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
