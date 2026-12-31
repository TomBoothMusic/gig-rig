#!/usr/bin/env python3
"""Gives each of Tom's drive presets an EQ of its own, set flat, straight after its last drive.

Tom, 31 Dec 2026: "it'd be really nice just to be able to swap drives and have it sound good straight away ... maybe
we do carry the EQ with the drives." His electric sound is a base preset (gate, compressor, a graphic EQ, the amp,
reverbs, delays) with ONE drive preset stacked on it, and the Drive page swaps that drive preset for another. Until now
the only EQ was the base preset's, so tone shaping that suits one drive stayed in place for the next. With this, every
drive preset carries a graphic EQ of its own: whatever Tom sets on it belongs to that drive and is swapped with it.

What it does to a preset:

  - It looks only at DRIVE PRESETS: a preset whose chain holds at least one drive, boost or fuzz and no amp. (A whole
    chain saved as one preset, with the amp in it, is left alone: its EQ is the chain's.)
  - It adds one `slot=eq` (the seven-band graphic EQ, the one already in the base preset) straight after the preset's
    LAST drive, switched on, with every band and its level at 0.
  - A drive preset that already has a graphic EQ after its last drive is left as it is.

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
import shutil
import sys
from pathlib import Path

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
    last = drives[-1]
    if 'eq' in kinds[last + 1:]:
        return text, 'already has its own EQ after ' + NAMES[kinds[last]] + ': left as it is'
    others = [k for i, k in enumerate(kinds) if i not in drives]
    # The new slot goes straight after the last drive's own lines; blank lines and notes at its end stay at the end.
    block = blocks[last]
    trailing = []
    while len(block) > 1 and (block[-1].strip() == '' or block[-1].lstrip().startswith('#')):
        trailing.insert(0, block.pop())
    eq = list(FLAT_EQ) + trailing
    blocks.insert(last + 1, eq)
    note = 'flat graphic EQ added after %s   [%s]%s' % (NAMES[kinds[last]], said,
                                                         '' if not others else '; it also holds ' + ', '.join(others) + ', left where they are')
    return '\n'.join(head + [b for block in blocks for b in block]), note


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
        kept = folder / KEPT
        if kept.is_dir():
            for f in sorted(kept.glob('*.txt')):
                shutil.copy2(f, folder / f.name)
                print('put back', folder.name + '/' + f.name)
        else:
            print('No "%s" folder: nothing to put back.' % KEPT)
        return 0

    changed = 0
    for f in sorted(folder.glob('*.txt')):
        text = f.read_text(encoding='utf-8', errors='replace')
        new, note = add_eq(text)
        if note is None:
            continue
        if new != text:
            changed += 1
            print(('ADDED  ' if go else 'would add  ') + folder.name + '/' + f.name)
        else:
            print('not changed  ' + folder.name + '/' + f.name)
        print('    ' + note)
        if go and new != text:
            kept = folder / KEPT
            kept.mkdir(exist_ok=True)
            if not (kept / f.name).exists():
                shutil.copy2(f, kept / f.name)
            f.write_text(new, encoding='utf-8')
    # Songs that set a graphic EQ by a line of their own: said, never changed.
    songs = root / 'Songs'
    if changed and songs.is_dir():
        lines = []
        for f in sorted(songs.glob('*.txt')):
            for line in f.read_text(encoding='utf-8', errors='replace').split('\n'):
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
