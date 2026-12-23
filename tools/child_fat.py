#!/usr/bin/env python3
"""The SD card's code for the Download Play child, in its DSi part.

    tools/child_fat.py <out dir> [<toolchain root>]

writes <out dir>/lib/libnds9.a, a copy of libnds whose file code (FatFs, the
sector cache, the DSi's SD driver) has its sections renamed .twl.<name>,
which the stock linker script puts after the program: Download Play sends it
there, and on a DS it is the heap's (tools/dlp_twl_child.py). child/build.py
puts <out dir> first among the program's library folders.

A DS guest has no card, and must never call any of it: every file call asks
fat_isdrive() first, and that one is the child's own
(source/platform/NoCard.cpp), as is what else the code asks of libnds that
the child would link for it alone (REPLACED).
"""
import os
import shutil
import subprocess
import sys
import tempfile

from itcm_libs import tool, write_if_changed

LIBRARY = '${BLOCKSDS}/libs/libnds/lib/libnds9.a'
# The objects, each with a function it must have: two of libnds's objects may
# share a name (its CP15 cache.c and FatFs's).
OBJECTS = {
    'ff.c.o': 'libnds_f_mount',
    'ffunicode.c.o': 'libnds_ff_uni2oem',
    'ffsystem.c.o': 'libnds_ff_mutex_take',
    'diskio.c.o': 'libnds_disk_read',
    'cache.c.o': 'cache_sector_get',
    'fatfs_helpers.c.o': 'fatfs_error_to_posix',
    'fat_device.c.o': 'fat_open',
    'filesystem_setup.c.o': 'fatInit',
    'sdmmc.c.o': 'get_io_dsisd',
}
# What these objects define or call that NoCard.cpp answers instead.
REPLACED = {
    'fat_isdrive': 'libnds_fat_isdrive',
    'chdir': 'guestCardChdir',
    'strdup': 'guestCardStrdup',
    'mktime': 'guestCardMktime',
    'comutex_acquire_timeout': 'guestCardLock',
}
# Functions of libnds's that this code alone calls in the child, moved with it.
# They go by another name there: anything of a DS guest's that came to call one
# would not link, rather than call what a DS has not got.
TAKEN = {
    'fifosystem.c.o': ['fifoSendDatamsg', 'fifoWaitValue32'],
}


def output(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


def sections_to_move(root, path):
    """What the object puts in memory, but for what is the DSi's already."""
    found = []
    lines = output(tool(root, 'objdump'), '-h', path).splitlines()
    for line, flags in zip(lines, lines[1:]):
        part = line.split()
        if len(part) > 2 and part[0].isdigit() and 'ALLOC' in flags and int(part[2], 16) != 0 \
                and not part[1].startswith('.twl'):
            found.append(part[1])
    return found


def take_object(root, archive, name, function, tmp):
    """Out of the archive, the object of that name that has the function."""
    ar = tool(root, 'ar')
    for count in range(1, output(ar, 't', archive).split().count(name) + 1):
        work = os.path.join(tmp, '%s.%d' % (name, count))
        os.makedirs(work)
        output(ar, 'xN', str(count), '--output', work, archive, name)
        path = os.path.join(work, name)
        if any(line.split()[-2:] == ['T', function] for line in output(tool(root, 'nm'), path).splitlines()):
            output(ar, 'dN', str(count), archive, name)
            return path
    raise SystemExit('child_fat: no %s with %s() in %s' % (name, function, LIBRARY))


def make(out, root):
    lib = os.path.join(out, 'lib')
    os.makedirs(lib, exist_ok=True)
    os.makedirs(os.path.join(out, 'include'), exist_ok=True)  # (the build adds -isystem <dir>/include)
    renames = []
    for old, new in REPLACED.items():
        renames += ['--redefine-sym', '%s=%s' % (old, new)]
    for functions in TAKEN.values():
        for function in functions:
            renames += ['--redefine-sym', '%s=guestCard_%s' % (function, function)]
    with tempfile.TemporaryDirectory() as tmp:
        copy = os.path.join(tmp, 'libnds9.a')
        shutil.copyfile(os.path.expandvars(LIBRARY), copy)
        moved = []
        for name, function in OBJECTS.items():
            path = take_object(root, copy, name, function, tmp)
            moved.append((name, path, sections_to_move(root, path)))
        for name, functions in TAKEN.items():
            path = take_object(root, copy, name, functions[0], tmp)
            sections = ['.text.' + function for function in functions]
            missing = set(sections) - set(sections_to_move(root, path))
            if missing:
                raise SystemExit('child_fat: %s has no %s' % (name, ', '.join(sorted(missing))))
            moved.append((name, path, sections))
        done = []
        for name, path, sections in moved:
            args = list(renames)
            for section in sections:
                args += ['--rename-section', '%s=.twl%s' % (section, section)]
            done.append(os.path.join(tmp, 'card_' + name))
            output(tool(root, 'objcopy'), *args, path, done[-1])
        output(tool(root, 'ar'), 'rD', copy, *done)
        write_if_changed(copy, os.path.join(lib, 'libnds9.a'))


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    root = argv[2] if len(argv) > 2 else os.path.join(os.environ.get('WONDERFUL_TOOLCHAIN', '/opt/wonderful'),
                                                       'toolchain', 'gcc-arm-none-eabi')
    make(argv[1], root)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
