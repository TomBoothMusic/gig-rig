#!/usr/bin/env python3
"""Gives each of Tom's drive presets an EQ of its own, set flat, straight after its last drive.

Tom, 31 Dec 2026: "it'd be really nice just to be able to swap drives and have it sound good straight away ... maybe
we do carry the EQ with the drives." His electric sound is a base preset (gate, compressor, a graphic EQ, the amp,
reverbs, delays) with ONE drive preset stacked on it, and the Drive page swaps that drive preset for another. Until now
the only EQ was the base preset's, so tone shaping that suits one drive stayed in place for the next. With this, every
drive preset carries a graphic EQ of its own: whatever Tom sets on it belongs to that drive and is swapped with it.

What it does to a preset:

  - It looks only at DRIVE PRESETS as the app counts them (SongBook::isDrivePreset): every effect in the preset a drive,
    boost or fuzz, or a graphic EQ after one. (A whole chain saved as one preset, with the amp or anything else in it, is
    left alone and said so.)
  - It adds one `slot=eq` (the seven-band graphic EQ, the one already in the base preset) straight after the preset's
    LAST drive, switched on, with every band and its level at 0.
  - A drive preset that already has a graphic EQ after a drive is left as it is, and listed: from this build the Drive
    page lists it and NEXT DRIVE steps to it, which an older build did not.
  - A preset is NOT changed when a song (or the Default sounds) stacks it in a chain that would then hold more than 18
    effects (the app's most; it would leave the last ones out): it is listed with those songs' chains.

Why that EQ, and why the sound does not change: set flat, the graphic EQ hands on the very samples it is given (the
app's self-test holds it to that, "the graphic EQ set flat is a wire", at 48 and 96 kHz), and it adds no delay. So
every sound Tom has saved is the same to the last sample until he moves a slider. The mixer-style channel EQ was not
used because even at its starting settings it is not a wire (its low and high cuts are always in the path).

The app (from the build with this script) still counts such a preset as a drive preset, so the Drive page lists and
swaps it and the drive step switches find it, and the Drive page shows the EQ with the drives. AN OLDER BUILD WOULD
NOT: there a drive preset with an EQ in it drops off the Drive page's list. Run this only on a rig with the new build
(--undo puts everything back).

What it never touches: the base preset's own EQ, any preset with an amp, songs (a song names its presets and so gets
the new EQ with them; a song's own `set = chain / eq / ...` lines still mean the chain's first graphic EQ, which is
the base preset's, because the base comes first in the chain).

Folder it reads (give the GigRig documents folder, ~/Documents/GigRig):
  Effect presets/*.txt

A copy of each file it changes goes first into "Before drive EQ" beside it (the app does not list that folder), never
over a copy already there. --undo puts the copies back.

  python3 tools/drive_eq_into_presets.py ~/Documents/GigRig            (says what it would do, changes nothing)
  python3 tools/drive_eq_into_presets.py ~/Documents/GigRig --go       (does it)
  python3 tools/drive_eq_into_presets.py ~/Documents/GigRig --undo     (puts every kept copy back)

The chains in use are in the app's memory: load the song again afterwards (or swap the drive on the Drive page) to
get the new EQ into the chain.
"""
import re
import sys
from pathlib import Path

import _keep

KEPT = 'Before drive EQ'

# The effects list's "Drive" group (src/effects/Registry.cpp): the ones in use and the retired ones a saved preset may hold.
DRIVES = {'ts', 'bd', 'bluescircuit', 'klon', 'horseman', 'marshall', 'fuzz', 'facefuzz', 'boost'}
NAMES = {'ts': 'green overdrive', 'bd': 'blue overdrive', 'bluescircuit': 'blue overdrive (circuit)', 'klon': 'gold overdrive (first)',
         'horseman': 'gold overdrive (circuit)', 'marshall': 'amp in a box', 'fuzz': 'fuzz (first)', 'facefuzz': 'round fuzz (circuit)',
         'boost': 'clean boost'}
# The graphic EQ set flat: its seven bands and its level (the effect's own starting settings, written out so the file says so).
SONG_EQ = re.compile(r'^\s*(set\s*=|(?:bank\s+\d+\s+)?switch\b[^=]*=)\s*[^/]+/\s*eq\b', re.I)
FLAT_EQ = ['slot=eq', 'on=1', 'b100=0', 'b200=0', 'b400=0', 'b800=0', 'b1k6=0', 'b3k2=0', 'b6k4=0', 'level=0']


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


def kind_of(block):
    return block[0].strip()[5:].strip()


def is_on(block):
    for b in block[1:]:
        k, _, v = b.partition('=')
        if k.strip() == 'on':
            return v.strip() != '0'
    return True


def drive_shape(kinds):
    """The app's own rule (SongBook::isDrivePreset): not empty, and every slot a drive, or a graphic EQ after a drive."""
    seen = False
    for k in kinds:
        drive = k in DRIVES
        if not drive and not (seen and k == 'eq'):
            return False
        seen = seen or drive
    return bool(kinds)


def add_eq(text):
    """Returns the new text (the same text when nothing is to be done) and what was done, or why not, in words."""
    head, blocks = blocks_of(text)
    kinds = [kind_of(b) for b in blocks]
    drives = [i for i, k in enumerate(kinds) if k in DRIVES]
    if not drives:
        return text, None                                   # no drive: not our business, and not worth a line
    said = ', '.join('%s%s' % (NAMES[kinds[i]], '' if is_on(blocks[i]) else ' (off)') for i in drives)
    if 'amp' in kinds:
        return text, 'LEFT ALONE (a whole chain with its amp, not a drive preset): ' + said
    if not drive_shape(kinds):
        others = sorted(set(k for i, k in enumerate(kinds) if i not in drives))
        return text, 'LEFT ALONE (not a drive preset to the app: it also holds %s, so the Drive page does not list it): %s' % (
            ', '.join(others), said)
    if 'eq' in kinds:
        return text, ('ALREADY a drive preset with its own graphic EQ, left as it is. NOTE: from this build the Drive page lists it and'
                      ' NEXT DRIVE steps to it (an older build did not): ' + said)
    last = drives[-1]
    # The new slot goes straight after the last drive's own lines; blank lines and notes at its end stay at the end.
    block = blocks[last]
    trailing = []
    while len(block) > 1 and (block[-1].strip() == '' or block[-1].lstrip().startswith('#')):
        trailing.insert(0, block.pop())
    eq = list(FLAT_EQ) + trailing
    blocks.insert(last + 1, eq)
    note = 'flat graphic EQ added after %s   [%s]' % (NAMES[kinds[last]], said)
    return '\n'.join(head + [b for block in blocks for b in block]), note


# --- room in the chains ---------------------------------------------------------------------------------------------
MAX_SLOTS = 18       # fx::Chain::maxSlots (src/effects/Chain.h): a preset that does not all fit is cut short at load
NOT_CHAINS = re.compile(r'^(program|title|looper|looper .*|use looper|stomp|tempo|set|send|switches|switch.*|bank 2 switch.*|'
                        r'channel name|mixer effect|amps?|drives?)$', re.I)


def song_chains(text, presets):
    """chain words -> the presets a song stacks on it, in order (the app's SongSounds: one preset per line)."""
    chains = {}
    for line in text.split('\n'):
        if not line.strip() or line.lstrip().startswith('#') or '=' not in line:
            continue
        key, _, value = line.partition('=')
        key, value = re.sub(r'\s+', ' ', key.strip()).lower(), value.strip()
        if NOT_CHAINS.match(key):
            continue
        names = chains.setdefault(key, [])
        if value.lower() in presets:
            names.append(presets[value.lower()])
    return chains


def slot_count(text):
    return len(blocks_of(text)[1])


def too_full(root, folder, plans):
    """Presets whose new EQ would not fit a chain some song builds with them: name -> ['Songs/x.txt: chain 2 (18 -> 19)', ...]."""
    presets = {f.stem.lower(): f.stem for f in folder.glob('*.txt')}
    sizes = {f.stem: slot_count(_keep.read_text(f)) for f in folder.glob('*.txt')}
    songs = root / 'Songs'
    uses = []                                           # (where, chain, [presets])
    if songs.is_dir():
        default = songs / 'Default sounds.txt'
        fallback = song_chains(_keep.read_text(default), presets) if default.is_file() else {}
        for f in sorted(songs.glob('*.txt')):
            own = song_chains(_keep.read_text(f), presets)
            for chain, names in list(own.items()) + [(c, n) for c, n in fallback.items() if c not in own]:
                uses.append(('Songs/' + f.name, chain, names))
    full = {}
    changed = True
    while changed:                                      # dropping one preset's EQ can make room for another's
        changed = False
        for where, chain, names in uses:
            before = sum(sizes.get(n, 0) for n in names)
            after = before + sum(1 for n in names if n in plans and n not in full)
            if after > MAX_SLOTS and after > before:
                for n in names:
                    if n in plans and n not in full:
                        full[n] = []
                        changed = True
    for where, chain, names in uses:
        before = sum(sizes.get(n, 0) for n in names)
        after = before + sum(1 for n in names if n in plans)
        for n in names:
            if n in full and after > MAX_SLOTS:
                line = '%s: %s = %s (%d effects now, %d with the new EQ)' % (where, chain, ' + '.join(names), before, after)
                if line not in full[n]:
                    full[n].append(line)
    return full


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    root = Path(sys.argv[1]).expanduser()
    go, undo = '--go' in sys.argv, '--undo' in sys.argv
    folder = root / 'Effect presets'
    if not folder.is_dir():
        print('No "Effect presets" folder in', root)
        return 1
    if undo:
        _keep.undo([folder], KEPT)
        return 0

    plans = {}
    for f in sorted(folder.glob('*.txt')):
        text, form = _keep.read(f)
        new, note = add_eq(text)
        if note is not None:
            plans[f.stem] = (f, text, form, new, note)
    full = too_full(root, folder, {n for n, p in plans.items() if p[3] != p[1]})
    changed = 0
    for name, (f, text, form, new, note) in plans.items():
        if name in full:
            print('NOT CHANGED, NO ROOM  ' + folder.name + '/' + f.name)
            print('    with its own EQ a chain would hold more than %d effects, and the app would leave its last effects out:' % MAX_SLOTS)
            for line in full[name]:
                print('        ' + line)
            continue
        if new != text:
            changed += 1
            print(('ADDED  ' if go else 'would add  ') + folder.name + '/' + f.name)
        else:
            print('not changed  ' + folder.name + '/' + f.name)
        print('    ' + note)
        if go and new != text:
            _keep.write(folder, KEPT, f, new, form)
    # Songs that set a graphic EQ by a line of their own: said, never changed.
    songs = root / 'Songs'
    if changed and songs.is_dir():
        lines = []
        for f in sorted(songs.glob('*.txt')):
            for line in _keep.read_text(f).split('\n'):
                if SONG_EQ.match(line):
                    lines.append('    Songs/%s:  %s' % (f.name, line.strip()))
        if lines:
            print('Song lines that set a graphic EQ (not changed). "eq" means the chain\'s FIRST graphic EQ: still the base preset\'s as long as the')
            print('base has one in front of where the drives go (Electric Base 1 has). A drive\'s own EQ would be "eq #2" there.')
            print('\n'.join(lines))
    print('%d preset(s) %s.' % (changed, 'given their own EQ' if go else 'would be given their own EQ (nothing written: add --go)'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
