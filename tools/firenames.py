#!/usr/bin/env python3
"""Names perf.txt's "fires" lines: what was fired, and by what, are written
as the map's name hashes (shared/HlLevel.hpp's nameHash); this puts the
entities' own names back, read from the map's .bsp.

    tools/firenames.py <perf.txt> <map.bsp> [<map name>]

Only the lines of that map (its name taken from the file's, if not given).
"""
import os
import re
import struct
import sys


def name_hash(text):
    h = 2166136261
    for c in text.lower().encode('latin1'):
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return h or 1


def entity_text(bsp):
    with open(bsp, 'rb') as f:
        data = f.read()
    # (The entities are lump 0 -- or 1 in Blue Shift's maps, which swap it
    # with the planes.)
    for lump in (0, 1):
        offset, length = struct.unpack_from('<ii', data, 4 + lump * 8)
        text = data[offset:offset + length]
        if text.lstrip().startswith(b'{'):
            return text.decode('latin1')
    raise SystemExit('%s: no entities found' % bsp)


def names_of(bsp):
    names = {}
    for key, value in re.findall(r'"([^"]*)"\s+"([^"]*)"', entity_text(bsp)):
        for text in (value, key.split('#')[0]):
            if text:
                names.setdefault(name_hash(text), text)
    return names


def main(argv):
    if len(argv) < 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    perf, bsp = argv[1], argv[2]
    map_name = argv[3] if len(argv) > 3 else os.path.splitext(os.path.basename(bsp))[0]
    names = names_of(bsp)

    def named(match):
        value = int(match.group(0), 16)
        return names.get(value, match.group(0)) if value else '-'

    with open(perf, encoding='latin1') as f:
        for line in f:
            if line.startswith('fires: %s ' % map_name):
                print(re.sub(r'\b[0-9a-f]{8}\b', named, line.rstrip('\n')))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
