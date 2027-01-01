"""What every move script in tools/ shares: reading and writing Tom's files byte for byte, the kept copies --go makes,
and --undo.

Reading and writing. A file is read as bytes. A UTF-8 byte order mark is taken off (so the first line matches like any
other) and put back on writing; Windows line ends are turned into plain ones only when every line has them, and put back
on writing; a byte that is not UTF-8 is carried through unchanged (surrogateescape), never turned into a question mark.
So a line the script did not touch is written back exactly as it was.

--go. Before a file's first change, a copy of it as it was goes into the script's kept folder (never over a copy already
there, so running --go twice keeps the first). The kept folder also holds "Written by --go.sha256": for each file, a
fingerprint of what --go last wrote. It does not end in .txt, so nothing takes it for a preset or song.

--undo.
  1. Each file that is about to be put back is first copied, as it is now, into "Before undo <time>" inside the kept folder.
  2. Each kept copy is put back, and a file that was changed after --go wrote it (its fingerprint differs) is listed,
     so Tom sees what his later edits were and where they are kept.
  3. The kept folder is renamed "<its name> (undone <time>)", so a later --go starts fresh and a later --undo never puts
     back a copy from before this one.
Nothing is ever deleted.
"""
import hashlib
import shutil
import sys
import time
from pathlib import Path

# A file may hold a byte that is not UTF-8 (kept exactly as it is); printing a note that quotes it must never stop a
# run half way, so the scripts' output shows such a byte as an escape instead of failing.
for _stream in (sys.stdout, sys.stderr):
    try:
        _stream.reconfigure (errors='backslashreplace')
    except (AttributeError, ValueError):
        pass

BOM = '\ufeff'
WRITTEN = 'Written by --go.sha256'


class Form:
    """How a file was written: its byte order mark and its line ends."""

    def __init__(self, bom, crlf):
        self.bom, self.crlf = bom, crlf


def decode(raw):
    """(text with plain line ends, its Form) from a file's bytes."""
    text = raw.decode('utf-8', errors='surrogateescape')
    bom = text.startswith(BOM)
    if bom:
        text = text[1:]
    lf = text.count('\n')
    crlf = lf > 0 and text.count('\r\n') == lf        # only when every line has one; mixed files keep their '\r's
    if crlf:
        text = text.replace('\r\n', '\n')
    return text, Form(bom, crlf)


def encode(text, form):
    if form.crlf:
        text = text.replace('\n', '\r\n')
    return ((BOM if form.bom else '') + text).encode('utf-8', errors='surrogateescape')


def read(f):
    """(text, Form) of a file on the disk."""
    return decode(Path(f).read_bytes())


def read_text(f):
    """Only the text: for a file the script reads but never writes."""
    return read(f)[0]


def fingerprint(data):
    return hashlib.sha256(data).hexdigest()


def _notes(kept):
    """name -> (fingerprint of what --go wrote, 'edited' when the file had been changed by hand before a later --go)."""
    notes = {}
    m = kept / WRITTEN
    if m.is_file():
        for line in m.read_text(encoding='utf-8', errors='surrogateescape').split('\n'):
            parts = line.split(' ', 2)
            if len(parts) == 3:
                notes[parts[2]] = (parts[0], parts[1])
    return notes


def _write_notes(kept, notes):
    body = ''.join('%s %s %s\n' % (h, flag, name) for name, (h, flag) in sorted(notes.items()))
    (kept / WRITTEN).write_bytes(body.encode('utf-8', errors='surrogateescape'))


def write(folder, kept_name, f, text, form):
    """--go's write: keep a copy of the file as it was (first time only), write the new text, note its fingerprint."""
    folder, f = Path(folder), Path(f)
    kept = folder / kept_name
    kept.mkdir(exist_ok=True)
    if not (kept / f.name).exists():
        shutil.copy2(f, kept / f.name)
    notes = _notes(kept)
    flag = '-'
    if f.name in notes:
        h, flag = notes[f.name]
        if h != fingerprint(f.read_bytes()):
            flag = 'edited'                              # changed by hand since an earlier --go: --undo must say so
    data = encode(text, form)
    f.write_bytes(data)
    notes[f.name] = (fingerprint(data), flag)
    _write_notes(kept, notes)


def stamp():
    return time.strftime('%Y-%m-%d %H-%M-%S')


def undo(places, kept_name, pattern='*.txt', label=None):
    """Put back every kept copy in each folder of places; see the top of this file. Prints what it does, returns how
    many files were put back."""
    when = stamp()
    put_back = 0
    found = False
    for folder in places:
        folder = Path(folder)
        kept = folder / kept_name
        if not kept.is_dir():
            continue
        found = True
        shown = label(folder) if label else folder.name
        notes = _notes(kept)
        before = kept / ('Before undo ' + when)
        edited = []
        for copy in sorted(p for p in kept.glob(pattern) if p.is_file()):
            target = folder / copy.name
            if target.is_file():
                now = target.read_bytes()
                if now != copy.read_bytes():
                    before.mkdir(exist_ok=True)
                    shutil.copy2(target, before / copy.name)
                note = notes.get(copy.name)
                if note and (note[1] == 'edited' or note[0] != fingerprint(now)):
                    edited.append(copy.name)
            shutil.copy2(copy, target)
            put_back += 1
            print('put back', shown + '/' + copy.name)
        gone = folder / ('%s (undone %s)' % (kept_name, when))
        n = 2
        while gone.exists():                             # two undos in one second: never over an older folder
            gone = folder / ('%s (undone %s, %d)' % (kept_name, when, n))
            n += 1
        kept.rename(gone)
        for name in edited:
            print('CHANGED SINCE --go  %s/%s: your later changes are not in the file now; the file as it was just now is'
                  ' in "%s/%s/%s"' % (shown, name, gone.name, before.name, name))
        print('The kept copies are now in "%s/%s"; a later --go starts afresh.' % (shown, gone.name))
    if not found:
        print('No "%s" folder: nothing to put back.' % kept_name)
    return put_back
