#!/usr/bin/env python3
"""Fails if the kernels' NWRAM copy would not run on its own once moved.

usage: check_nwk.py <readelf> <object>

The probe copies section nwk into NWRAM and runs it there, at another
address than the one it was linked at. That holds only if:
  - every branch made from it is relative and lands in it (a relative one
    out of it would land beside its target once moved);
  - no absolute address of anything in it is taken (that would run the copy
    left in main RAM: the figures would be main RAM's, without a word);
  - all it calls outside itself is the divide, which the game keeps in ITCM
    too (an absolute call, -mlong-calls: right from anywhere);
  - no other code of the object is left out of it.
"""
import re
import subprocess
import sys

ALLOWED_OUT = {'__aeabi_ldivmod', '__aeabi_uldivmod'}
BRANCHES = {'R_ARM_CALL', 'R_ARM_JUMP24', 'R_ARM_PC24', 'R_ARM_THM_CALL', 'R_ARM_THM_JUMP24'}


def run(readelf, *args):
    return subprocess.run([readelf, '-W', *args], check=True, capture_output=True, text=True).stdout


def main():
    readelf, obj = sys.argv[1], sys.argv[2]
    sections = {}  # index -> (name, flags, size)
    for m in re.finditer(r'^\s*\[\s*(\d+)\]\s+(\S+)\s+\S+\s+[0-9a-f]+\s+[0-9a-f]+\s+([0-9a-f]+)\s+\S+\s+([A-Z]*)',
                         run(readelf, '-S', obj), re.M):
        sections[int(m.group(1))] = (m.group(2), m.group(4), int(m.group(3), 16))
    nwk = [i for i, s in sections.items() if s[0] == 'nwk']
    errors = []
    if not nwk:
        errors.append('no section nwk')
    nwk = nwk[0] if nwk else -1
    for i, (name, flags, size) in sections.items():
        if i != nwk and 'X' in flags and size:
            errors.append(f'code left out of nwk: {name} ({size} bytes)')

    symbols = {}  # index -> (name, ndx)
    for m in re.finditer(r'^\s*(\d+):\s+[0-9a-f]+\s+\d+\s+\S+\s+\S+\s+\S+\s+(\S+)\s*(\S*)',
                         run(readelf, '-s', obj), re.M):
        ndx = m.group(2)
        symbols[int(m.group(1))] = (m.group(3), int(ndx) if ndx.isdigit() else ndx)

    current = None
    out = set()
    for line in run(readelf, '-r', obj).splitlines():
        head = re.match(r"Relocation section '([^']+)'", line)
        if head:
            current = head.group(1)
            continue
        if current not in ('.relnwk', '.relanwk', '.rel.nwk', '.rela.nwk'):
            continue
        m = re.match(r'\s*([0-9a-f]+)\s+([0-9a-f]+)\s+(R_ARM_\S+)', line)
        if not m:
            continue
        kind = m.group(3)
        name, ndx = symbols.get(int(m.group(2), 16) >> 8, ('?', '?'))
        inside = ndx == nwk
        where = f'{kind} at {m.group(1)} to {name or sections.get(ndx, ("section " + str(ndx),))[0]}'
        if kind in BRANCHES and not inside:
            if name in ALLOWED_OUT:
                errors.append(f'relative call out of nwk (wants -mlong-calls): {where}')
            else:
                errors.append(f'branch out of nwk: {where}')
        elif kind == 'R_ARM_ABS32' and inside:
            errors.append(f'absolute address of the copy left in main RAM: {where}')
        elif kind == 'R_ARM_ABS32' and ndx == 'UND':
            if name in ALLOWED_OUT:
                out.add(name)
            else:
                errors.append(f'uses something outside nwk: {where}')
    if errors:
        print('check_nwk: ' + obj, file=sys.stderr)
        for e in errors:
            print('  ' + e, file=sys.stderr)
        sys.exit(1)
    # (The trace divides: no call to the divide means the relocations were
    # not read, not that there are none.)
    if not out:
        print(f'check_nwk: {obj}: no call to the divide found: were its relocations read?', file=sys.stderr)
        sys.exit(1)
    size = sections[nwk][2]
    print(f'  NWK     {size} bytes, self-contained; calls {", ".join(sorted(out))}')


if __name__ == '__main__':
    main()
