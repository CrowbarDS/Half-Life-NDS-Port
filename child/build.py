#!/usr/bin/env python3

# The DS Download Play child: the game, for a console that has not got it.
#
# An ordinary architectds ROM, built from this folder so that its build tree
# (child/build/...) is apart from the parent's. It is the parent's own code --
# the engine (engine -> ../source) and the game (game -> ../dll/hl) -- built
# once more with HLDS_CHILD:
#
#  - the game's core and the match's rules are linked into the program:
#    Download Play sends the header and the two processors' programs, never
#    a file system. The bosses and the soldiers are libraries apart (family ->
#    ../dll/family, built against this program's ELF, as the parent's are),
#    which the parent carries (dlplay/) and sends a demo's console when one
#    of its maps needs them (source/game/Families.cpp);
#  - the game's data is what it is sent, served from memory by the "air:"
#    drive (source/net/AirDevice.hpp). A card is looked for on a DSi in DSi
#    mode alone, its SD (source/platform/GuestCard.hpp);
#  - a Nintendo DS program only (unit code 0): sent over the air it runs in
#    DS mode, even on a DSi.
#
# No game content is in it. The host sends that after it has started, out of
# its own card (tools/hlds-convert's air/ archives). For a test with no host,
# HLDS_CHILD_TESTPACK=<map> builds one map's in (tools/child_testpack.py):
# that build is for an emulator on this PC, never to be given to anyone.
#
# Usage: ./make.sh builds it after the parent; or, from this folder with the
# project's venv active, python build.py.
#
# ONE CHILD A NET GAME: Half-Life's is built here, Opposing Force's in
# roms/gearbox/child/ -- a folder of links to this one's, beside its parent's
# own (../build.py: one ROM a game), so that each has its own build tree.
# Which game is the folder's. Opposing Force's is a DSi's, as its ROM is: it
# runs only in DSi mode with its 16 MB (source/main.cpp), has its family
# linked in (its weapons, in every match: HL_OPFOR_LINKED) and no demos, so
# no family to send. Decay's (roms/decay/child/) is a DSi's too, for its
# missions: the bosses and the soldiers are linked in ('linked').

import os
import subprocess
import sys

# (realpath: from roms/<game>/child/, through its link, the tree's own tools.)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.realpath(__file__))), 'tools'))
import blocksds_pin
# (Only the pinned BlocksDS, as the parent's: ../tools/blocksds_pin.py.)
blocksds_pin.check(os.environ.get('BLOCKSDS', '/opt/blocksds/core'))

from architectds import *

# (The parent's folder: its ARM7 program, its tools; and the tree's own.)
ROOT = os.path.abspath('..')
TREE = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
_parent = os.path.dirname(os.path.abspath('.'))
GAME = os.path.basename(_parent) if os.path.basename(os.path.dirname(_parent)) == 'roms' else 'hl'
CHILDREN = {
    'hl': {'defines': [], 'rom': 'hl-child.nds', 'title': 'HALF-LIFE DS', 'icon': 'Logo.bmp',
           'families': ('boss', 'military')},
    'gearbox': {'defines': ['HLDS_GAME=2', 'HL_OPFOR_LINKED'], 'rom': 'of-child.nds',
                'title': 'HALF-LIFE: OPPOSING FORCE', 'icon': 'LogoOpFor.bmp', 'families': ()},
    'decay': {'defines': ['HLDS_GAME=4'], 'rom': 'decay-child.nds', 'title': 'HALF-LIFE: DECAY',
              'icon': 'LogoDecay.bmp', 'families': (), 'linked': True},
}
if GAME not in CHILDREN:
    raise SystemExit('child/build.py: no Download Play child for %r (%s)' % (GAME, ', '.join(CHILDREN)))
CHILD = CHILDREN[GAME]
# (Its own picture, once someone has drawn it: Half-Life's until then.)
ICON = os.path.join(TREE, CHILD['icon'])
if not os.path.isfile(ICON):
    ICON = os.path.join(TREE, 'Logo.bmp')
TESTPACK = 'generated/airpack/airpack.bin'

CLEANING = '-c' in sys.argv or '--clean' in sys.argv
if not CLEANING:
    os.makedirs(os.path.dirname(TESTPACK), exist_ok=True)
    if subprocess.run([sys.executable, os.path.join(TREE, 'tools', 'child_testpack.py'), TESTPACK]).returncode != 0:
        raise SystemExit('the child test pack was not made')

# HLDS_CHILD_FROMCARD=<map>: a test that reads the streams off the emulator's
# card (air/), a packet's worth at a time, rather than linking them in: what
# is left of the memory is then what a guest sent them over the air has.
fromcard = os.environ.get('HLDS_CHILD_FROMCARD', '').strip()
extra = ['HLDS_CHILD_FROMCARD=\\"%s\\"' % fromcard] if fromcard else []
# HLDS_CHILD_SDSET=1 (with HLDS_DEV=1): a test that plays from the encrypted
# files on the console's SD card (source/net/GuestFiles.hpp) with no host,
# DSi mode only. Beside them, in _nds/dl_hl_nds: test.key, their keys;
# test.txt, the map, and on the next line debug_start.txt's numbers.
if os.environ.get('HLDS_CHILD_SDSET'):
    extra.append('HLDS_CHILD_SDSET')
# HLDS_CHILD_VRAMSOUND=1: the test of a sound played out of bank D given to
# the ARM7 (Sound.hpp, vramTest), at the start.
if os.environ.get('HLDS_CHILD_VRAMSOUND'):
    extra.append('HLDS_CHILD_VRAMSOUND')
# HLDS_DEV=1: a development build, as the parent's (../build.py): the test
# starts (debug_start.txt, debug_net.txt) and their walks.
if os.environ.get('HLDS_DEV'):
    extra.append('HLDS_DEV=1')
# HLDS_DEBUG=1: the full heap guard, as the parent's (../build.py).
if os.environ.get('HLDS_DEBUG'):
    extra.append('HLDS_GUARD_FULL')
# HLDS_SCFG_REV: the DSi's mended circuits, as the parent's (../build.py) --
# for a child running in DSi mode with SCFG open (its ARM7 is BlocksDS's).
_scfg = os.environ.get('HLDS_SCFG_REV', '').strip()
if _scfg:
    _masks = ['0', '0'] if _scfg == '0' else _scfg.split(',')
    extra.append('HLDS_SCFG_REV9=0x%X' % int(_masks[0], 16))

# The SD card's code, in the DSi part (tools/child_fat.py): a copy of libnds
# found before the stock one. (Not in the test that reads the emulator's
# card, which is a DS's too.)
CARD_LIBS = [] if fromcard else [os.path.join('build', 'libcard')]
if CARD_LIBS and not CLEANING:
    import child_fat
    child_fat.make(CARD_LIBS[0], os.path.join(os.environ.get('WONDERFUL_TOOLCHAIN', '/opt/wonderful'),
                                              'toolchain', 'gcc-arm-none-eabi'))

arm9 = Arm9Binary(
    # (dsi: the DSi part's own files. Last: what a header gives both them and
    # a DS guest's code, the linker keeps from the first object that has it,
    # and it must be in the part a DS has. tools/child_size.py checks.)
    sourcedirs=['engine', 'game', 'dsi'],
    includedirs=['engine', 'shared', 'thirdparty'],
    # HL_FAMILIES_APART: the bosses and the soldiers are not linked in.
    defines=['HL_HW_MATH', 'HLDS_CHILD', 'HL_STATIC_GAME'] +
            ([] if CHILD.get('linked') else ['HL_FAMILIES_APART']) + CHILD['defines'] + extra,
    # (The same libraries as the parent's: see ../build.py.)
    libs=['NEA', 'nds9', 'dswifi_dl9_noip'],
    libdirs=CARD_LIBS + [
        '${BLOCKSDS}/libs/libnds',
        '${BLOCKSDSEXT}/dswifi_dl',
        '${BLOCKSDSEXT}/nitro-engine-advanced',
    ],
    cxxflags='-Wall -Werror=stack-usage=4096 -O2 -std=gnu++26 -ftrivial-auto-var-init=uninitialized -fno-tree-loop-distribute-patterns -fno-threadsafe-statics -masm-syntax-unified -D_LITTLE_ENDIAN -include yas/detail/config/endian.hpp',
    ldflags=' '.join(['-Wl,--wrap=' + f for f in (
        'malloc', 'free', 'calloc', 'realloc', 'memalign', 'aligned_alloc', 'posix_memalign')] +
        # (The divide: source/HwMath.s, and ../build.py.)
        ['-Wl,--wrap=__aeabi_ldivmod', '-Wl,--wrap=__aeabi_uldivmod'] +
        # (memcpy, memset and memmove: source/HwCopy.s, and ../build.py. Its
        # memcmp, strlen and strcmp stay the library's: this program has no room.)
        ['-Wl,--wrap=memcpy', '-Wl,--wrap=memset', '-Wl,--wrap=memmove'] +
        ['-Wl,--undefined=calloc'] +
        # (printf and scanf at their integer level: as the parent's.)
        ['-Wl,--undefined=__i_vfprintf', '-Wl,--undefined=__i_vfscanf',
         '-Wl,--defsym=vfprintf=__i_vfprintf', '-Wl,--defsym=vfscanf=__i_vfscanf'] +
        # (DTCM's own data and heap: as the parent's, ../build.py.)
        ['-Wl,--defsym=__dtcm_data_size=4096'] +
        # (The interrupts' stack: as the parent's.)
        ['-Wl,--defsym=__irq_user_stack_size=512']),
)
# airpack_bin[] / airpack_bin_size: empty unless a test asked for a map.
arm9.add_data([os.path.dirname(TESTPACK)])
# (Its ID, as the parent's: ../tools/program_id.py.)
# None with every family linked in: there is nothing for it to match.
if not CHILD.get('linked'):
    arm9.post_link = ('python3 ../tools/program_id.py stamp', ['../tools/program_id.py'])
arm9.generate_elf()

# The bosses and the soldiers, built against this program as the parent's are
# against the parent (../build.py: THE FAMILIES), with this program's
# defines: the parent puts them in its NitroFS as dlplay/<family>.dsl.
# (Plain BL calls, as the parent's families': ../build.py says why they reach.)
FAMILY_WRAPS = ['malloc', 'free', 'calloc', 'realloc', 'memalign', 'aligned_alloc', 'posix_memalign',
                '__aeabi_ldivmod', '__aeabi_uldivmod', 'memcpy', 'memset', 'memmove']
families = []
for family in CHILD['families']:
    lib = Arm9DynamicLibrary(
        name=family,
        main_binary=arm9,
        sourcedirs=['family'],
        includedirs=['engine', 'shared', 'thirdparty'],
        defines=['__NDS__', '__BLOCKSDS__', 'ARM9', 'HL_HW_MATH', 'HLDS_CHILD', 'HL_STATIC_GAME',
                 'HL_FAMILIES_APART', 'HL_FAMILY_' + family.upper()] + CHILD['defines'] + extra,
        libdirs=[
            '${BLOCKSDS}/libs/libnds',
            '${BLOCKSDSEXT}/dswifi_dl',
            '${BLOCKSDSEXT}/nitro-engine-advanced',
        ],
        cxxflags='-Wall -Werror=stack-usage=4096 -O2 -std=gnu++26 -ftrivial-auto-var-init=uninitialized -fno-tree-loop-distribute-patterns -fno-threadsafe-statics -masm-syntax-unified -D_LITTLE_ENDIAN '
                 '-include yas/detail/config/endian.hpp',
        ldflags_first='-Wl,--just-symbols=' + arm9.elf_path,
        link_deps=[arm9.elf_path],
        ldflags=' '.join(['-Wl,--wrap=' + f for f in FAMILY_WRAPS] +
                         ['-Wl,--gc-sections', '-Wl,-u,GetFamilyAPI', '-Wl,-u,hlFamilyProgramId']),
        post_tool=('python3 ../tools/dsl_family.py ' + arm9.elf_path,
                   ['../tools/dsl_family.py', '../tools/dsl_strip.py', '../tools/program_id.py', arm9.elf_path]),
    )
    lib.generate_dsl()
    families.append(lib)

# The parent's ARM7 program, as it is (built first, by ../make.sh): the
# sound core and the wireless are the same.
arm7 = Arm7BinaryDefault(elf_path=os.path.join(ROOT, 'build', 'arm7', 'arm7.elf'))

nds = NdsRom(
    binaries=[arm9, arm7] + families,
    nds_path='out/' + CHILD['rom'],
    game_icon=ICON,
    game_title=CHILD['title'],
    game_subtitle=None,
    game_author='CrowbarDS',
    # (Hybrid: tools/dlp_twl_child.py folds its DSi parts in, for a console
    # that starts it in DSi mode.)
    unit_code=2,
)
nds.generate_nds()

nds.run_command_line_arguments()
