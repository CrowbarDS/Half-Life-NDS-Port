#!/usr/bin/env python3
"""Print the path of one of a game folder's files, wherever the game keeps it.

    gamefile.py <game folder> <file, e.g. maps/they1.bsp> [cache folder]

A mod such as They Hunger keeps its maps, models and sounds in pak archives
(pak0.pak, pak1.pak, ...) rather than loose in its folder. The engine looks
for a file loose in the folder first, then in its paks from the highest
number down. A file found loose is printed as it is; one found in a pak is
copied out into the cache folder (default: build/ref/gamefiles/<game>) and
that copy's path is printed. Names are matched in any case. Exits 1 when
the game has no such file.
"""
import os
import struct
import sys


def find_loose(folder, rel):
    """The file under `folder` named `rel`, in any case, or None."""
    at = folder
    for part in rel.split('/'):
        try:
            names = os.listdir(at)
        except OSError:
            return None
        match = next((n for n in names if n.lower() == part.lower()), None)
        if match is None:
            return None
        at = os.path.join(at, match)
    return at if os.path.isfile(at) else None


def pak_number(name):
    digits = name[3:-4]
    return int(digits) if digits.isdigit() else -1


def paks_of(folder):
    """The folder's pakN.pak files, the one the engine looks in first first."""
    try:
        names = os.listdir(folder)
    except OSError:
        return []
    paks = [n for n in names if n.lower().startswith('pak') and n.lower().endswith('.pak')]
    return [os.path.join(folder, n) for n in sorted(paks, key=lambda n: pak_number(n.lower()), reverse=True)]


def find_in_pak(pak, rel):
    """(offset, size) of `rel` in the archive, or None."""
    with open(pak, 'rb') as f:
        head = f.read(12)
        if len(head) < 12 or head[:4] != b'PACK':
            return None
        offset, length = struct.unpack('<ii', head[4:])
        f.seek(offset)
        table = f.read(length)
    want = rel.lower()
    for i in range(0, len(table) - 63, 64):
        name = table[i:i + 56].split(b'\0')[0].decode('latin-1').replace('\\', '/').lower()
        if name == want:
            return struct.unpack('<ii', table[i + 56:i + 64])
    return None


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__.strip().split('\n\n')[1])
    folder = sys.argv[1].rstrip('/')
    rel = sys.argv[2].replace('\\', '/').lstrip('/')
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))
    cache = sys.argv[3] if len(sys.argv) == 4 else os.path.join(root, 'build', 'ref', 'gamefiles',
                                                                os.path.basename(folder).lower())
    loose = find_loose(folder, rel)
    if loose:
        print(loose)
        return
    for pak in paks_of(folder):
        found = find_in_pak(pak, rel)
        if found is None:
            continue
        offset, size = found
        out = os.path.join(cache, rel.lower())
        stamp = os.stat(pak)
        # (Copied again only when the archive changed since.)
        if not (os.path.isfile(out) and os.path.getsize(out) == size and os.path.getmtime(out) >= stamp.st_mtime):
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(pak, 'rb') as f:
                f.seek(offset)
                data = f.read(size)
            with open(out + '.part', 'wb') as f:
                f.write(data)
            os.replace(out + '.part', out)
        print(out)
        return
    sys.exit(1)


if __name__ == '__main__':
    main()
