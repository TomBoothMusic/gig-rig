#!/usr/bin/env python3
"""Moves the spring reverb in Tom's effect presets and songs into the amp's own Reverb, where the amp is the combo.

Tom, 30 Dec 2026: "the spring reverb could live on the amp face as well ... build the amp out like the amp". The amp
effect now has the combo's own Reverb knob (1 to 10, the amp's send, tank and return from its drawing). This script
moves a `spring` in a saved chain into it when all of these hold:

  - an `amp` comes before the spring in the chain (the nearest one is used; Tom, 31 Dec 2026: "This spring should
    definitely move to the AMP, and we'll get rid of the spring reverb out of the chain", so effects between them no
    longer stop it: the reverb then comes before them, and the list says which), and
  - that amp's capture is drawn as the combo (Tom's `amp:` lines in Gear names.txt, the page's own rule).

Then the spring's slot is taken out and the amp gains `reverb=`. Every other spring stays exactly as it is: one in a
chain with no amp, one after an amp capture drawn as other gear (those amps are not this amp: tools cannot give them
its tank).

How the setting is matched: by how loud the reverb is against the dry amp, measured with the effects' own code on
Tom's own dry electric take through his edge-of-break-up capture (the RMS of what the reverb adds over the RMS of the
amp alone). The old spring's level follows its Reverb, Dwell, Decay and a little its Tone; the amp's follows its one
knob. The amp's knob is set to give the same level.
    Tom's usual old settings land between 2 and 3.5 on the amp's knob.
What is NOT carried over, and said here so nobody is surprised:
  - Decay, Tone and Dwell. The amp has one knob, as the real one. Its tank rings about 3 seconds (the long-decay tank's
    data sheet), where Tom's old Decay settings rang 1.2 to 2.1 seconds: the same loudness, a longer, quieter tail.
  - A spring that was switched OFF in a preset becomes Reverb 1 (nothing): the level it would have had is in the list
    this script prints, and is lost from the file (the kept copy has it).
  - A song's switch that turns the spring on and off: the amp's Reverb has no switch job. Such a line is left as it
    is and named in the list; it then does nothing, because the spring is gone from the chain. Put the spring back in
    that song's chain by hand (or ask for a Reverb switch job).
  - A song that changes the amp's capture to one that is not the combo keeps the Reverb setting: the reverb goes with
    the amp effect, not with the capture.

Folders it reads (give the GigRig documents folder, ~/Documents/GigRig):
  Effect presets/*.txt   each `slot=spring` block and the `slot=amp` before it.
  Songs/*.txt            (Default sounds.txt too) the lines `set = chain N / spring / reverb = 3`, `... / decay = ...`,
                         `... / spring / on`. Which way a song's line goes follows the presets that song loads on that
                         chain (its own `chain N =` lines, else the Default sounds'), as this script moved them.
  Gear names.txt         Tom's own lines `amp: <words> = ... | look` say which captures are drawn as the combo.

A copy of each file it changes goes first into "Before amp reverb" beside it (the app does not list that folder),
never over a copy already there. --undo puts the copies back.

  python3 tools/spring_to_amp_reverb.py ~/Documents/GigRig            (says what it would do, changes nothing)
  python3 tools/spring_to_amp_reverb.py ~/Documents/GigRig --go       (does it)
  python3 tools/spring_to_amp_reverb.py ~/Documents/GigRig --undo     (puts every kept copy back)

It can be run before or after tools/tremolo_to_vibrato.py. The chains in use are in the app's memory: load the song
again afterwards to hear them. Needs a build with the amp's Reverb; an older build ignores the amp's `reverb` line.
"""
import math
import re
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tremolo_to_vibrato import (blocks_of, values_of, capture_looks, is_combo, number, fmt, clamp, line_up,
                                song_facts, chain_number)

KEPT = 'Before amp reverb'

# What the amp's Reverb adds against the dry amp, in dB, by its knob from 1.5 to 10 in halves (at 1 it adds nothing).
AMP_WET = [-25.33, -19.37, -15.91, -13.47, -11.58, -10.05, -8.76, -7.64, -6.65, -5.77, -4.97, -4.25, -3.57, -2.95, -2.37, -1.82, -1.30, -0.81]
# What the old spring adds against the dry amp, in dB, with its Reverb at 10 and Tone at 7:
# rows Decay 0, 2.5, 5, 7.5, 10; columns Dwell 0, 2.5, 5, 7.5, 10. Its Reverb knob is a plain share of that.
OLD_AT_10 = [[-10.08, -3.93, -0.44, 1.98, 3.80],
             [-7.91, -1.76, 1.73, 4.15, 5.97],
             [-6.56, -0.42, 3.08, 5.50, 7.32],
             [-5.60, 0.54, 4.04, 6.46, 8.28],
             [-4.86, 1.29, 4.79, 7.21, 9.03]]
# And what its Tone adds to that, at Tone 0, 5 and 10 (against Tone 7).
OLD_TONE = [-1.10, -0.30, 0.37]

# The old spring's settings when a file leaves one out.
OLD = {'reverb': 3.0, 'decay': 5.0, 'tone': 5.0, 'dwell': 5.0}


def old_level_db(v):
    """How loud the old spring was against the dry amp, in dB (None = silent)."""
    amount = clamp(v['reverb'], 0.0, 10.0) / 10.0
    if amount <= 0.0:
        return None
    row = [line_up(OLD_AT_10[d], v['dwell'], 2.5) for d in range(5)]
    return line_up(row, v['decay'], 2.5) + line_up(OLD_TONE, v['tone'], 5.0) + 20.0 * math.log10(amount)


def amp_knob(level_db):
    """The amp's Reverb knob that adds as much."""
    if level_db is None:
        return 1.0
    if level_db <= AMP_WET[0]:          # under 1.5 the pot is as good as a plain share
        return round(1.0 + 0.5 * 10.0 ** ((level_db - AMP_WET[0]) / 20.0), 2)
    for k in range(len(AMP_WET) - 1):
        if AMP_WET[k] <= level_db <= AMP_WET[k + 1]:
            return round(1.5 + 0.5 * (k + (level_db - AMP_WET[k]) / (AMP_WET[k + 1] - AMP_WET[k])), 2)
    return 10.0


def settings_of(v):
    return {k: number(v.get(k), OLD[k]) for k in OLD}


def words_for(s):
    lv = old_level_db(s)
    return 'reverb %s, decay %s, tone %s, dwell %s (%s)' % (fmt(s['reverb']), fmt(s['decay']), fmt(s['tone']), fmt(s['dwell']),
                                                              'silent' if lv is None else '%.1f dB against the amp' % lv)


# --- presets ---------------------------------------------------------------------------------------------------------
def move_preset(text, looks):
    """Returns the new text, what was done in words, and for each spring ('amp' or 'stays', its settings, on)."""
    head, blocks = blocks_of(text)
    notes, ways, out = [], [], []
    for block in blocks:
        kind = block[0].strip()[5:]
        if kind != 'spring':
            out.append(block)
            continue
        v = values_of(block)
        s = settings_of(v)
        on = v.get('on', '1') != '0'
        # the nearest amp before it, whatever sits between (Tom, 31 Dec 2026: move it anyway)
        amps = [b for b in out if b[0].strip() == 'slot=amp']
        amp = amps[-1] if amps else None
        at = max(i for i, b in enumerate(out) if b is amp) if amp is not None else len(out)
        between = [b[0].strip()[5:] for b in out[at + 1:]]
        between = [k for k in between if k != 'tremolo']
        if amp is None or not is_combo(values_of(amp).get('text.model', ''), looks):
            why = 'no amp before it' if amp is None else 'the amp\'s capture is not the combo'
            notes.append('spring STAYS as it is (%s): %s' % (why, words_for(s)))
            ways.append(('stays', s, on))
            out.append(block)
            continue
        trailing = []
        while len(block) > 1 and (block[-1].strip() == '' or block[-1].startswith('#')):
            trailing.insert(0, block.pop())
        knob = amp_knob(old_level_db(s)) if on else 1.0
        tail = []
        while len(amp) > 1 and (amp[-1].strip() == '' or amp[-1].startswith('#')):
            tail.insert(0, amp.pop())
        amp[:] = [b for b in amp if b.partition('=')[0].strip() != 'reverb']
        amp += ['reverb=' + fmt(knob)] + tail
        if trailing:
            out[-1] += trailing
        notes.append('spring -> the amp\'s Reverb %s: %s%s; decay, tone and dwell let go%s'
                     % (fmt(knob), words_for(s), '' if on else '; it was switched OFF, so Reverb 1 (on it would be %s)' % fmt(amp_knob(old_level_db(s))),
                        '' if not between else '; the reverb now comes BEFORE ' + ', '.join(between)))
        ways.append(('amp', s, on))
    return '\n'.join(head + [b for block in out for b in block]), notes, ways


# --- songs -----------------------------------------------------------------------------------------------------------
SET = re.compile(r'^\s*set\s*=\s*([^/]+?)\s*/\s*spring(\s*#\d+)?\s*/\s*(.+?)\s*$', re.I)
SWITCH = re.compile(r'^(\s*(?:bank\s+\d+\s+)?switch\b[^=]*=\s*)([^/]+?)(\s*/\s*)spring(\s*#\d+)?\s+on\s+off\s*$', re.I)


def move_song(text, ways_by_preset, default_presets):
    presets, names = song_facts(text)
    lines = text.split('\n')

    def way_for(chain_words):
        n = chain_number(chain_words, names)
        if n is None:
            return None
        found = None
        for p in presets.get(n) or default_presets.get(n) or []:
            for way in ways_by_preset.get(p, []):
                found = way                      # a later preset on the chain is stacked after: the last spring wins
        return found

    # The song's own spring settings per chain, on top of its preset's: the level is worked out from all four together.
    own, switched = {}, {}
    for line in lines:
        m = SET.match(line)
        if m:
            key, _, val = m.group(3).partition('=')
            key = key.strip().lower()
            chain = m.group(1).strip().lower()
            if key in OLD:
                own.setdefault(chain, {})[key] = number(val.strip(), OLD[key])
            elif key in ('on', 'off'):
                switched[chain] = key == 'on'

    out, notes, written = [], [], set()
    for line in lines:
        m, s = SET.match(line), SWITCH.match(line)
        if s:
            way = way_for(s.group(2))
            if way and way[0] == 'amp':
                notes.append('LEFT AS IT IS, AND NOW DOES NOTHING (the amp\'s Reverb has no switch job; the spring left this chain): ' + line.strip())
            out.append(line)
            continue
        if not m:
            out.append(line)
            continue
        chain = m.group(1)
        way = way_for(chain)
        if way is None:
            notes.append('LEFT AS IT IS (no preset with a spring found for its chain): ' + line.strip())
            out.append(line)
            continue
        if way[0] != 'amp':
            out.append(line)                    # that chain's spring stayed a spring
            continue
        c = chain.strip().lower()
        if c in written:
            notes.append('%s  ->  (taken out: one Reverb line says it all)' % line.strip())
            continue
        written.add(c)
        s = dict(way[1])
        s.update(own.get(c, {}))
        on = switched.get(c, way[2])
        knob = amp_knob(old_level_db(s)) if on else 1.0
        new = 'set = %s / amp / reverb = %s' % (chain, fmt(knob))
        notes.append('%s  ->  %s   [%s%s]' % (line.strip(), new, words_for(s), '' if on else ', switched off'))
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
            if new != text or notes:
                plans.append((folder, f, new, notes))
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
