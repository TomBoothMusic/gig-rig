#!/usr/bin/env python3
"""Moves the channel compressors of saved acts to Auto (the 1970s unit's own timing), keeping a copy of every act.

Tom, 28 Dec 2026: "Auto as a baseline setting? Sure we will try it." An act saved before the Auto switch existed reads
as Manual on every channel, so nothing changed by itself. This sets every channel's compressor in every act of a folder
to Auto, as a channel that is new has it:

  auto=1, knee=0, and the threshold 4 dB lower (Auto measures the loudness, which sits under the peaks, and its knee is
  hard, so the same figure would squeeze less; 4 dB was about right on Tom's strumming). Nothing else is touched: ratio,
  make-up, SC HPF, whether the compressor is on.

Left alone: a compressor that is already on Auto, and a channel whose compressor has a key (ducking wants Manual's quick
attack; docs/mixer.md, "The compressors, made as the originals"). The outputs' compressors are not channels and are
not touched.

A copy of each act it changes is kept first in the folder "Before Auto" beside the acts (the app does not list it). It
never writes over a copy that is already there, so running it twice keeps the first copy. --undo puts the copies back.

  python3 tools/acts_to_auto.py ~/Documents/GigRig/Mixer/Acts            (says what it would do, changes nothing)
  python3 tools/acts_to_auto.py ~/Documents/GigRig/Mixer/Acts --go       (does it)
  python3 tools/acts_to_auto.py ~/Documents/GigRig/Mixer/Acts --undo     (puts every kept copy back)

The act in use is in the rig's own memory, not in its file: load the act again afterwards to hear it. Needs a build
with the Auto switch (the build after pull request 311); an older build ignores the new line and plays Manual.
"""
import re
import shutil
import sys
from pathlib import Path

KEPT = 'Before Auto'
LOWEST = -60.0          # the Threshold knob's bottom
USUAL = -18.0           # ...and where it starts: a file leaves out a setting that was never set


def number(text):
    try:
        return float(text)
    except ValueError:
        return None


def to_auto(text, shift):
    """The act's text with its channel compressors moved to Auto, and a line for each one moved or left."""
    lines = text.split('\n')
    keyed = set()
    channel = None
    for line in lines:
        head = re.fullmatch(r'\[channel (\d+)\]', line.strip())
        if line.strip().startswith('['):
            channel = int(head.group(1)) if head else None
        elif channel is not None and line.startswith('compkey='):
            if (number(line.split('=', 1)[1]) or 0) > 0:
                keyed.add(channel)

    notes = []
    out = []
    i = 0
    channel = None
    while i < len(lines):
        line = lines[i]
        head = re.fullmatch(r'\[channel (\d+) processing\]', line.strip())
        if line.strip().startswith('['):
            channel = int(head.group(1)) if head else None

        if channel is None or line.strip() != 'slot=mixcomp':
            out.append(line)
            i += 1
            continue

        # One compressor: its lines run to the next slot, the next section or the end.
        j = i + 1
        while j < len(lines) and not lines[j].startswith('slot=') and not lines[j].strip().startswith('['):
            j += 1
        block = lines[i + 1:j]
        while block and block[-1].strip() == '':        # blank lines before the next section stay where they are
            block.pop()
        tail = lines[i + 1 + len(block):j]
        values = {b.split('=', 1)[0]: b.split('=', 1)[1] for b in block if '=' in b}

        if channel in keyed:
            notes.append(f'channel {channel}: has a key, left on Manual')
        elif (number(values.get('auto', '0')) or 0) >= 0.5:
            notes.append(f'channel {channel}: already on Auto')
        else:
            was = number(values.get('threshold', ''))
            if was is None:
                was = USUAL
            new = {'auto': '1', 'knee': '0', 'threshold': f'{max(LOWEST, was - shift):g}'}
            done = set()
            for k, b in enumerate(block):
                key = b.split('=', 1)[0] if '=' in b else None
                if key in new:
                    block[k] = f'{key}={new[key]}'
                    done.add(key)
            block += [f'{key}={value}' for key, value in new.items() if key not in done]
            on = 'on' if (number(values.get('on', '0')) or 0) >= 0.5 else 'off'
            notes.append(f'channel {channel}: to Auto (compressor is {on}, threshold {was:g} to {new["threshold"]} dB)')

        out += [line] + block + tail
        i = j

    return '\n'.join(out), notes


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    flags = {a for a in sys.argv[1:] if a.startswith('--')}
    shift = 4.0
    for f in list(flags):
        if f.startswith('--shift='):
            shift = float(f.split('=', 1)[1])
            flags.discard(f)
    if len(args) != 1 or flags - {'--go', '--undo'}:
        print(__doc__)
        return 2

    folder = Path(args[0]).expanduser()
    if not folder.is_dir():
        print(f'No such folder: {folder}')
        return 1
    kept = folder / KEPT

    if '--undo' in flags:
        copies = sorted(kept.glob('*.txt')) if kept.is_dir() else []
        for copy in copies:
            shutil.copy2(copy, folder / copy.name)
            print(f'Put back: {copy.name}')
        print(f'{len(copies)} acts put back as they were. The copies are still in "{KEPT}".')
        return 0

    go = '--go' in flags
    changed = 0
    for act in sorted(folder.glob('*.txt')):
        text = act.read_text(encoding='utf-8')
        new, notes = to_auto(text, shift)
        print(f'{act.name}:')
        for note in notes or ['no channel compressor found']:
            print(f'  {note}')
        if new == text:
            continue
        changed += 1
        if go:
            kept.mkdir(exist_ok=True)
            if not (kept / act.name).exists():
                shutil.copy2(act, kept / act.name)
            act.write_text(new, encoding='utf-8')

    if go:
        print(f'{changed} acts changed. A copy of each as it was is in "{KEPT}". Load the act again to hear it.')
    else:
        print(f'{changed} acts would change. Nothing was changed: add --go to do it.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
