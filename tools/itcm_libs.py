#!/usr/bin/env python3
"""Library code put in ITCM: copies of the libraries with the chosen
functions' sections renamed .itcm.text.<name>, which the stock linker script
places in ITCM (its `*(.itcm.*)`), where the original names would have gone
to main memory with every other `.text.*`.

    tools/itcm_libs.py <out dir> [<toolchain root>]

writes <out dir>/lib/libnds9.a, libNEA.a and libgcc.a; build.py puts <out
dir> first among the program's library folders, so these are the ones
linked. The child (Download Play) keeps the stock libraries: its ITCM has no
room for them.

libnds and NEA are built with a section a function, so one function moves
alone. libgcc's divides are an object each with one .text: the object moves
whole (__divsi3 with __aeabi_idivmod, __udivsi3 with __aeabi_uidivmod).

What is listed was chosen by the instruction cache's misses
(tools/icache_rank.py; docs/TECHNICAL.md), not by name: a function here must
be in the build's ITCM budget like the program's own (tools/arm9-report.sh).
"""
import os
import shutil
import subprocess
import sys
import tempfile

# (archive, its folder under $BLOCKSDS / $BLOCKSDSEXT) -> functions.
LIBNDS = ('libnds9.a', '${BLOCKSDS}/libs/libnds/lib')
LIBNEA = ('libNEA.a', '${BLOCKSDSEXT}/nitro-engine-advanced/lib')
SECTIONS = {
    LIBNDS: ['cosLerp', 'sinLerp', 'sinLutLookup',
             'keysHeld', 'keysDown', 'keysDownRepeat', 'setTransferInputData',
             'cothread_set_active_thread', 'cothread_main_thread_set_stack_base',
             'fifoInternalRecvInterrupt', 'systemMsgHandler'],
    LIBNEA: ['NEA_PolyFormat', 'NEA_PolyFormatGet', 'NEA_Process', 'NEA_PaletteUse', 'NEA_ClippingPlanesSetI',
             'NEA_OutliningSetColor', 'NEA_ToonTableFill', '__NEA_ThreadStallCheck'],
}
# ... and the other way: what libnds puts in ITCM itself that the game keeps
# in main memory, to leave the ITCM to what the cache's misses chose. Each
# runs at most a few times a frame: a wait with a timeout (online play's IP
# stack; the frame's for the think worker, when it is in a question) and the
# system counter's tasks that end it, on timer 2. A static function's
# section is named by its file and line (libnds's ITCM_CODE): a libnds where
# the line moved stops here, saying so, until this list is put right.
OUT_OF_ITCM = {
    LIBNDS: {'.itcm.text.cosema_wait_timeout': 'cosema_wait_timeout',
             '.itcm.text.comutex_acquire_timeout': 'comutex_acquire_timeout',
             '.itcm.text.source/common/system_counter.c.22': 'systemCounterTaskInsertInPlace',
             '.itcm.text.source/common/system_counter.c.103': 'systemCounterTaskProcess'},
}
# libgcc's objects moved whole.
LIBGCC_OBJECTS = ['_divsi3.o', '_udivsi3.o']
LIBGCC = 'lib/gcc/arm-none-eabi/16.2.0/thumb/arm946e-s/libgcc.a'


def tool(root, name):
    return os.path.join(root, 'bin', 'arm-none-eabi-' + name)


def run(*args):
    subprocess.run(args, check=True, capture_output=True, text=True)


def sections_of(root, archive):
    out = subprocess.run([tool(root, 'objdump'), '-h', archive], check=True, capture_output=True, text=True).stdout
    found = set()
    for line in out.splitlines():
        part = line.split()
        if len(part) > 2 and part[0].isdigit():
            found.add(part[1])
    return found


def write_if_changed(src, dst):
    """Copies src to dst only if they differ: the link reruns when it changed."""
    with open(src, 'rb') as f:
        data = f.read()
    try:
        with open(dst, 'rb') as f:
            if f.read() == data:
                return
    except OSError:
        pass
    with open(dst, 'wb') as f:
        f.write(data)


def make(out, root):
    lib = os.path.join(out, 'lib')
    os.makedirs(lib, exist_ok=True)
    os.makedirs(os.path.join(out, 'include'), exist_ok=True)  # (the build adds -isystem <dir>/include)
    with tempfile.TemporaryDirectory() as tmp:
        for (name, folder), functions in SECTIONS.items():
            src = os.path.join(os.path.expandvars(folder), name)
            have = sections_of(root, src)
            missing = [f for f in functions if '.text.' + f not in have]
            out = OUT_OF_ITCM.get((name, folder), {})
            missing += [f for section, f in out.items() if section not in have]
            if missing:
                raise SystemExit('itcm_libs: %s has no section for %s' % (src, ', '.join(missing)))
            copy = os.path.join(tmp, name)
            args = [tool(root, 'objcopy')]
            for f in functions:
                args += ['--rename-section', '.text.%s=.itcm.text.%s' % (f, f)]
            for section, f in out.items():
                args += ['--rename-section', '%s=.text.%s' % (section, f)]
            run(*(args + [src, copy]))
            write_if_changed(copy, os.path.join(lib, name))
        src = os.path.join(root, LIBGCC)
        copy = os.path.join(tmp, 'libgcc.a')
        shutil.copyfile(src, copy)
        work = os.path.join(tmp, 'gcc')
        os.makedirs(work)
        run(tool(root, 'ar'), 'x', '--output', work, src, *LIBGCC_OBJECTS)
        for obj in LIBGCC_OBJECTS:
            path = os.path.join(work, obj)
            run(tool(root, 'objcopy'), '--rename-section', '.text=.itcm.text.%s' % obj[:-2].lstrip('_'), path)
        run(tool(root, 'ar'), 'r', copy, *(os.path.join(work, o) for o in LIBGCC_OBJECTS))
        write_if_changed(copy, os.path.join(lib, 'libgcc.a'))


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
