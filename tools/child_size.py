#!/usr/bin/env python3
"""The Download Play child's size, checked (make.sh runs it after the child).

  child_size.py [child/build/arm9/arm9.elf] [--dsi]

Two limits:
  - its program and data must end below 0x022C0000, where Download Play puts
    the ARM7's program as it arrives;
  - its code and data must be no more than what the converter's account of a
    guest's memory takes them to be (shared/HlGuest.hpp, kGuestImageBytes),
    or that account says maps fit that do not.
And no function a DS guest calls may be in the DSi's part of the program,
which its memory has not got: a header's function used both by a *.twl.cpp and
by another file is kept once, wherever the linker met it first.
A child that runs in DSi mode only (--dsi: Opposing Force's, Decay's) is held to the
first alone: a DS guest's account is not its. A test build
(HLDS_CHILD_TESTPACK, which links a map's data in) is reported
but not held to them. A development or measuring build (HLDS_DEV,
HLDS_PROFILE) is held to the first only: the converter's account is of the
release's child, so such a build's child, if sent, may find a map it is
offered too big for -- a test's risk, not a player's.
"""

import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NM = os.path.join(os.environ.get('WONDERFUL_TOOLCHAIN', '/opt/wonderful'),
                  'toolchain', 'gcc-arm-none-eabi', 'bin', 'arm-none-eabi-nm')
DLPLAY_ARM7_AT = 0x022C0000


def image_limit():
    text = open(os.path.join(ROOT, 'shared', 'HlGuest.hpp')).read()
    m = re.search(r'kGuestImageBytes\s*=\s*0x([0-9A-Fa-f]+)\s*\+\s*(\d+)\s*\*\s*1024(?:\s*\+\s*(\d+))?\s*;', text)
    # (Not read, the check would be skipped without a word: stop instead.)
    if not m:
        sys.exit('child_size: kGuestImageBytes in HlGuest.hpp is not of the form 0x<hex> + <n> * 1024 [+ <bytes>]')
    return int(m.group(1), 16) + int(m.group(2)) * 1024 + int(m.group(3) or 0)


def symbols(path, *args):
    out = subprocess.run([NM, *args, path], capture_output=True, text=True).stdout
    return [line.split() for line in out.splitlines() if len(line.split()) == 3]


def in_wrong_part(elf):
    """The functions of both parts that the linker put in the DSi's."""
    apart, others = set(), set()
    for folder, _, names in os.walk(os.path.dirname(elf)):
        for name in names:
            if name.endswith('.o'):
                shared = {s[2] for s in symbols(os.path.join(folder, name), '--defined-only') if s[1] in 'WVu'}
                (apart if '.twl.' in name else others).update(shared)
    placed = {s[2]: int(s[0], 16) for s in symbols(elf)}
    start, end = placed['__arm9i_start__'], placed['__arm9i_end__']
    return sorted(name for name in apart & others if start <= placed.get(name, 0) < end)


def main():
    args = [a for a in sys.argv[1:] if a != '--dsi']
    dsi = '--dsi' in sys.argv[1:]
    elf = args[0] if args else os.path.join(ROOT, 'child', 'build', 'arm9', 'arm9.elf')
    out = subprocess.run([NM, elf], capture_output=True, text=True).stdout
    end = next((int(line.split()[0], 16) for line in out.splitlines() if line.endswith(' __end__')), None)
    if end is None:
        sys.exit('child_size: no __end__ in %s' % elf)
    image = end - 0x02000000
    wrong = [] if dsi else in_wrong_part(elf)
    if wrong:
        sys.exit('child_size: a DS guest calls these, and they are in the DSi\'s part: ' + ', '.join(wrong))
    test = os.environ.get('HLDS_CHILD_TESTPACK', '').strip() != ''
    unsent = [name for name in ('HLDS_DEV', 'HLDS_PROFILE') if os.environ.get(name, '').strip() not in ('', '0')]
    limit = None if dsi else image_limit()
    print('child: program and data end at %#x (%d KB)%s%s' % (end, image // 1024, ' -- a test build' if test else '',
                                                             ' -- DSi mode only' if dsi else ''))
    if test:
        return
    if end > DLPLAY_ARM7_AT:
        sys.exit('child_size: past %#x, where Download Play puts the ARM7\'s program' % DLPLAY_ARM7_AT)
    if unsent:
        if limit is not None and image > limit:
            print('child: %d KB, over what HlGuest.hpp counts (%d KB): allowed in a %s build; '
                  'a map offered to its guests may not fit' % (image // 1024, limit // 1024, ' and '.join(unsent)))
        return
    if limit is not None and image > limit:
        sys.exit('child_size: %d KB, more than HlGuest.hpp counts (%d KB): raise kGuestImageBytes'
                 % (image // 1024, limit // 1024))


if __name__ == '__main__':
    main()
