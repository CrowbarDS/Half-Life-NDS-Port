#!/usr/bin/env python3

# The project build, expressed with architectds_nea_mod.
#
# Usage (after running ./setup-env.sh):
#   ./make.sh            # build
#   ./make.sh --help     # see all options
#
# No game content is built into the ROM. Every map, texture and sound is made
# by tools/hlds-convert from the player's own copy of Half-Life and read from
# the SD card under _nds/hl_nds/data/ at runtime.
#
# THE GAME's core -- the monsters, the weapons, the logic, the saves' map
# state (dll/hl/, and the shared headers it instantiates) -- is linked into
# the program (HL_STATIC_GAME), and still speaks to the engine through the
# tables in source/game/GameApi.hpp, as hl.dll does on the PC. What a map
# can do without -- the bosses, the soldiers, the match's rules -- is a
# library of its own, loaded with the map that needs it.
#
# HOT CODE: a source named Foo.arm.cpp is built as ARM instead of Thumb
# (architectds), and one named Foo.itcm.arm.cpp is ALSO placed in the 32 KB
# ITCM by the BlocksDS linker script, which matches objects on `*.itcm*`. The
# order of the two suffixes matters: architectds tests for the `.arm.cpp`
# ending, so Foo.arm.itcm.cpp would be ITCM but Thumb. A single function is
# marked in the source instead: HL_ARM, HL_ITCM (source/Hot.hpp) and, for the
# code the host shares, HL_HOT (shared/HlFixed.hpp).
#
# HLDS_JOBS=4 in the environment keeps ninja to four compilers at once.

import os
import sys

# (realpath: from roms/<game>/, through its link, the tree's own tools.)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.realpath(__file__)), 'tools'))
import blocksds_pin
# (Only the pinned BlocksDS: tools/blocksds_pin.py. Before architectds reads it.)
blocksds_pin.check(os.environ.get('BLOCKSDS', '/opt/blocksds/core'))

from architectds import *

# ONE ROM A GAME: Half-Life's is built here; the others' in roms/<game>/
# (bshift, gearbox, hunger, decay) -- folders of links to this one's sources,
# so that each has its own build tree (architectds writes build/ where it is
# run, as child/ does). Which game is the folder's name. Each program has its own families, built against it, and plays its own game
# (shared/HlGame.hpp) -- HLDS_GAME, the game's GameId, in the program, its
# families and its online library alike: what they share is the same only if
# it is compiled the same.
ROOT = os.path.dirname(os.path.realpath(__file__))
HERE = os.path.abspath('.')
GAME = os.path.basename(HERE) if os.path.basename(os.path.dirname(HERE)) == 'roms' else 'hl'
# (net: games between consoles -- matches, Download Play, online play --
# Half-Life's and Opposing Force's: shared/HlGameBuild.hpp's HLDS_WITH(NET).)
GAMES = {
    'hl': {'id': 0, 'rom': 'half-life-nds-port.nds', 'title': 'HALF-LIFE DS', 'code': 'WHLD',
           'icon': 'Logo.bmp', 'families': ('boss', 'military', 'net', 'ps2'), 'net': True},
    'bshift': {'id': 1, 'rom': 'blue-shift-nds-port.nds', 'title': 'HALF-LIFE: BLUE SHIFT', 'code': 'WHLB',
               'icon': 'LogoShift.bmp', 'families': ('boss', 'military', 'shift'), 'net': False},
    'gearbox': {'id': 2, 'rom': 'opposing-force-nds-port.nds', 'title': 'HALF-LIFE: OPPOSING FORCE', 'code': 'WHLO',
                'icon': 'LogoOpFor.bmp', 'families': ('boss', 'military', 'opfor', 'opforboss', 'net'), 'net': True},
    'hunger': {'id': 3, 'rom': 'they-hunger-nds-port.nds', 'title': 'THEY HUNGER', 'code': 'WHLT',
               'icon': 'LogoHunger.bmp', 'families': ('boss', 'military'), 'net': False},
    'decay': {'id': 4, 'rom': 'decay-nds-port.nds', 'title': 'HALF-LIFE: DECAY', 'code': 'WHLC',
              'icon': 'LogoDecay.bmp', 'families': ('boss', 'military', 'net'), 'net': True},
}
if GAME not in GAMES:
    raise SystemExit('build.py: no game %r (roms/<game>: %s)' % (GAME, ', '.join(GAMES)))
THE_GAME = GAMES[GAME]
NET = THE_GAME['net']
GAME_DEFINES = ['HLDS_GAME=%d' % THE_GAME['id']] if THE_GAME['id'] is not None else []
# (Its own picture, once someone has drawn it: Half-Life's until then.)
GAME_ICON = os.path.join(ROOT, THE_GAME['icon'])
if not os.path.isfile(GAME_ICON):
    GAME_ICON = os.path.join(ROOT, 'Logo.bmp')

# HLDS_PROFILE=1 ./make.sh builds the frame-time readout in (see below).
profile = ['HLDS_PROFILE=1'] if os.environ.get('HLDS_PROFILE') else []
# HLDS_BOX_TEST=1 ./make.sh builds the world's box test in (an experiment:
# WorldDraw.hpp, THE BOX TEST).
profile += ['HLDS_BOX_TEST=1'] if os.environ.get('HLDS_BOX_TEST') else []
# HLDS_SCFG_REV: the DSi's mended circuits turned on at the start (TWL
#  source/Global.cpp, arm7/source/main.cpp). Unset,
# all of them: on the ARM9 DMA, geometry, renderer, 2D, divider and card; on
# the ARM7 DMA, sound DMA, sound and card. 0: none, as before. Or the two
# masks, HLDS_SCFG_REV=<arm9>,<arm7> in hex (bits 0-7 of each SCFG_EXT), to
# tell on the console which one a change comes from.
SCFG_REV = []
_scfg = os.environ.get('HLDS_SCFG_REV', '').strip()
if _scfg:
    _masks = ['0', '0'] if _scfg == '0' else _scfg.split(',')
    if len(_masks) != 2:
        raise SystemExit('HLDS_SCFG_REV: 0, or <arm9>,<arm7> in hex (e.g. 9f,87)')
    try:
        _rev9, _rev7 = (int(m, 16) for m in _masks)
    except ValueError:
        raise SystemExit('HLDS_SCFG_REV: 0, or <arm9>,<arm7> in hex (e.g. 9f,87)')
    if (_rev9 | _rev7) & ~0xFF:
        raise SystemExit('HLDS_SCFG_REV: only bits 0-7 are circuit revisions')
    SCFG_REV = ['HLDS_SCFG_REV9=0x%X' % _rev9, 'HLDS_SCFG_REV7=0x%X' % _rev7]
profile += SCFG_REV
# HLDS_VOICE_DUMP=1 ./make.sh: each talk (TALK held, online) written to the
# card's data/voice.wav as it is let go -- heard (left) and as sent (right);
# and the first 8 s of what others said, as it came, to data/heard.wav (with
# heard.txt: how many packets were brought down or dropped).
profile += ['HLDS_VOICE_DUMP=1'] if os.environ.get('HLDS_VOICE_DUMP') else []
# HLDS_DEV=1 ./make.sh: a development build -- what tools/emu and room.sh
# start and steer the game with (debug_start.txt and its "go" walk,
# debug_net.txt, debug_reopen.txt). A release has none of it.
profile += ['HLDS_DEV=1'] if os.environ.get('HLDS_DEV') else []
# HLDS_CLIPLOG=1 (with HLDS_DEV): the view turned by debug_start.txt's "look"
# lines and what each pass left out written to the card's clip.bin
# (source/render/ClipLog.hpp, tools/emu/clipflips.py).
profile += ['HLDS_CLIPLOG=1'] if os.environ.get('HLDS_CLIPLOG') else []
# HLDS_COOP_BENCH=1 (with HLDS_PROFILE and HLDS_DEV, Decay's ROM): what a
# second player costs the host -- every 256 frames one stands beside the
# player or is gone again, and what the monsters and the partner's frame took
# goes to the card's data/coop.txt (dll/hl/Game.arm.cpp).
profile += ['HLDS_COOP_BENCH=1'] if os.environ.get('HLDS_COOP_BENCH') else []
# The DSi's DSP's rooms (Enhanced) are fed every 4 ms by a timer's interrupt
# (source/audio/DspAudio.cpp); HLDS_DSP_FEED_US=1300 or 2600 ./make.sh, more
# often, for an A/B by ear and by perf.txt.
profile += ['HLDS_DSP_FEED_US=' + os.environ['HLDS_DSP_FEED_US']] if os.environ.get('HLDS_DSP_FEED_US') else []
# HLDS_LAMPCHECK=1 (with HLDS_DEV): a DSi's check of what the hardware drew --
# the lamp's light where it should be, cracks by liquids -- the pass drawn
# again in flat ID colours and captured, on L+R+Select or debug_start.txt's
# "check" lines (source/render/LampCheck.hpp).
if os.environ.get('HLDS_LAMPCHECK'):
    if not os.environ.get('HLDS_DEV'):
        raise SystemExit('HLDS_LAMPCHECK needs HLDS_DEV=1 (its views come from debug_start.txt)')
    profile += ['HLDS_LAMPCHECK=1']
# HLDS_LAMPREUSE_CHECK=1 (with HLDS_PROFILE): each surface a DSi's lamp sends
# again as the pass before made it is made again as well, and the two held
# against each other: perf.txt's lamp line counts those that differ
# ("reuse-wrong", 0 if nothing stale is ever sent). Slower: to check, not play.
if os.environ.get('HLDS_LAMPREUSE_CHECK'):
    if not os.environ.get('HLDS_PROFILE'):
        raise SystemExit('HLDS_LAMPREUSE_CHECK needs HLDS_PROFILE=1 (its count is in perf.txt)')
    profile += ['HLDS_LAMPREUSE_CHECK=1']
# HLDS_CARD_TEST=1 (with HLDS_DEV): a card that lets the game down -- each of
# the save thread's writes a second and a half long -- and what came of it in
# the card's data/cardtest.txt (source/platform/CardWait.cpp). 2: with the
# card's lock given up after a second, as libnds alone has it.
CARD_TEST = os.environ.get('HLDS_CARD_TEST')
if CARD_TEST:
    if not os.environ.get('HLDS_DEV') or os.environ.get('HLDS_PROFILE'):
        raise SystemExit('HLDS_CARD_TEST needs HLDS_DEV=1, and not HLDS_PROFILE (which wraps the same calls)')
    profile += ['HLDS_CARD_TEST=' + CARD_TEST]
# HLDS_ITCM_OFF=1 ./make.sh: a build to measure with, not to play -- the
# program's code out of ITCM, but for the interrupts' (HL_ITCM_IRQ) and the
# divide's (HwMath.s), so that the I-cache profiler (build/tools/melonds-icache,
# tools/icache_rank.py) sees what each function would cost from main memory.
# arm9-report.sh --check fails on it, as it should.
profile += ['HLDS_ITCM_OFF=1'] if os.environ.get('HLDS_ITCM_OFF') else []
# HLDS_ICACHE_PHASES=1 (with HLDS_PROFILE and HLDS_ITCM_OFF): the profiler's
# sections also tell the I-cache profiler's melonDS which part of the frame
# is running (source/DebugLog.hpp), for misses counted by phase.
profile += ['HLDS_ICACHE_PHASES'] if os.environ.get('HLDS_ICACHE_PHASES') else []
# The DSi's hot code in NWRAM (source/platform/NwCode.hpp): the functions
# tools/nwcode.list names, copied there at boot from the ROM's nwcode.bin.
# It fills B1-B2, 64 KB; HLDS_NWCODE_KB=128 fills B1-B4, for an A/B (on the
# owner's DSi the second 64 KB gained nothing measurable).
# HLDS_NWCODE_OFF=1 leaves the file out of the ROM: all of it runs from main
# memory, the other half of an A/B.
NWCODE_LIST = 'tools/nwcode.list'
NWCODE_BIN = os.path.join('build', 'ld', 'nwcode.bin')
NWCODE_OFF = bool(os.environ.get('HLDS_NWCODE_OFF'))
NWCODE_BYTES = int(os.environ.get('HLDS_NWCODE_KB', '64')) * 1024
# HLDS_LIST_IN_MAIN=1: on a DSi the world's display list in main memory, as
# before NWRAM held it (source/platform/NwSlots.hpp): the other half of an
# A/B on the console, by perf.txt's "world list" line.
profile += ['HLDS_LIST_IN_MAIN=1'] if os.environ.get('HLDS_LIST_IN_MAIN') else []
# The overlays (below) are in the ROM's own ARM9 overlay table and its
# files, as retail games have them (source/Overlay.arm.cpp). HLDS_OVL_PACK=1
# ./make.sh packs them into NitroFS instead (ovl/arm9.ovl), as before.
OVL_ROM = not os.environ.get('HLDS_OVL_PACK')
profile += ['HL_OVL_FROM_ROM'] if OVL_ROM else []
# HLDS_DEBUG=1 ./make.sh builds the full heap guard in (source/Guard.hpp): a
# header and four bytes after every block, and small blocks held a while once
# given back. Without it (the release) the blocks are the allocator's own,
# with nothing added, and its chain is what is checked.
# (HLDS_DEBUG_BUILD: what else a debug build says, on the screen and in
# perf.txt -- an archive that seeks the slow way.)
guard = ['HLDS_GUARD_FULL', 'HLDS_DEBUG_BUILD'] if os.environ.get('HLDS_DEBUG') else []
# HLDS_HEAP_TRACE=1 ./make.sh: a debug build that says who holds the heap
# (Guard.hpp: the heap trace) -- each block's caller and generation, the
# blocks still held from before each map's load, and its peak, in
# data/heaptrace.txt (tools/heaptrace.py names the callers). On the
# release allocator, 8 bytes a block: not with HLDS_DEBUG's full guard.
trace = os.environ.get('HLDS_HEAP_TRACE')
if trace and guard:
    raise SystemExit('HLDS_HEAP_TRACE and HLDS_DEBUG are two ways of watching the heap: one at a time')
if trace:
    guard = ['HLDS_HEAP_TRACE', 'HLDS_DEBUG_BUILD']

# The 64-bit divide goes to the console's divider (source/HwMath.s), and to
# the library's for what the divider would answer otherwise.
HW_MATH_WRAPS = ['__aeabi_ldivmod', '__aeabi_uldivmod']
# A profiling build also counts the library's 32-bit divides by where they
# are called from (HwMath.s, the "div32sites:" line), and leaves them to it.
if os.environ.get('HLDS_PROFILE'):
    HW_MATH_WRAPS += ['__aeabi_idiv', '__aeabi_uidiv', '__aeabi_idivmod', '__aeabi_uidivmod']
# memcpy copies in bursts of eight words, memset stores four or eight,
# memmove copies as memcpy, from the end when it must, memcmp compares a
# word or four a turn, strlen tests a word a turn, strcmp goes a word a
# turn after its first bytes (source/HwCopy.s); the first three leave what
# is not word-aligned to the library's. (The child, short of room, keeps
# the library's memcmp, strlen and strcmp: child/build.py.)
HW_COPY_WRAPS = ['memcpy', 'memset', 'memmove', 'memcmp', 'strlen', 'strcmp']
# picolibc's printf and scanf at their integer level (the program's and the
# child's): see the program's link below.
INTEGER_STDIO = ['-Wl,--undefined=__i_vfprintf', '-Wl,--undefined=__i_vfscanf',
                 '-Wl,--defsym=vfprintf=__i_vfprintf', '-Wl,--defsym=vfscanf=__i_vfscanf']
# Bytes at the top of DTCM for its own data and for dtcm_malloc; the stack
# has the rest of DTCM under them. (The child sets the same: child/build.py.)
# libnds's own threads' stacks are there -- the FIFO's (1 KB) and its sleep
# thread's -- each with room for the interrupts that come in on it: its
# default, 4 KB.
DTCM_DATA_SIZE = 4096
# The stack each CPU's interrupt handlers run on, all of them, whichever
# thread they cut off (libnds's, since 2026-11-22). The ARM9's is at the top
# of DTCM, over its own data: what it takes, the program's stack has not;
# the ARM7's takes from the room its stack has in DS mode (its heap, unused
# there, would share it). The ARM9's handlers go 104 bytes deep at most
# (c1a3a, DS and DSi: perf.txt's "irq stack"; as their frames add up):
# libnds's own size, 512, is plenty. The ARM7's wireless handlers answer
# what they receive in the interrupt itself -- the DS mode's (Download Play,
# local play) builds an authentication reply, the DSi's card a WPA key's --
# about 1,050 bytes deep by their frames: on a 512-byte stack, the first
# radio frames of a Download Play send ran over the program's stack and the
# ARM7 stopped. (One test console hears none: melonDS never went there.)
# (The child sets the ARM9's: child/build.py; the ARM7 program is this one.)
IRQ_STACK_ARM9 = 512
IRQ_STACK_ARM7 = 1536

# OVERLAYS (tools/ovl.py, source/Overlay.hpp): code and data that share a
# region of main memory, a phase at a time, read from the ROM when the phase
# begins. Each region is as large as its largest overlay, so the program
# saves the rest. The linker script is the installed BlocksDS one with the
# regions put in, made here before the build is written, and the link
# checks what it made of them (tools/arm9_post_link.py).
import json
import ovl
# Region A: the front end's code (front) and what only a mounted map uses
# (map: its archive's index, and the display's pictures) -- about as large as
# each other, which is the larger being each game's own: what is added to
# either counts against a map's heap past the other's size. The program reaches either only through its
# gates (source/render/ProfileView.cpp, source/Global.cpp,
# source/render/HudDraw.arm.cpp).
OVERLAYS = {'regions': [
    {'name': 'A', 'overlays': [
        {'name': 'front', 'id': 'Front', 'mode': 'code',
         'files': ['*/source/render/ProfileViewBody.cpp.o', '*/source/net/DlSendBody.cpp.o'] if NET else []},
        {'name': 'map', 'id': 'Map', 'mode': 'bss'},
    ]},
    # Region B: the saves' work (save: the front end's and single play's) and
    # what only a match between consoles uses (match) -- a match keeps no
    # saves. The program reaches either only through their gates. (A
    # program with no matches, NET: no match nor Download Play, and the
    # saves' work the larger.)
    {'name': 'B', 'overlays': [o for o in [
        # (Its callbacks: the card's own calls, compared with as they are
        # called; what a save is streamed through, held by the writer only
        # while it is busy -- which the save's leave check keeps it; and the
        # UPDATING SAVES message, called only while the list is made.)
        {'name': 'save', 'id': 'Save', 'mode': 'code',
         'files': ['*/source/game/SaveGameBody.cpp.o'],
         'callbacks': ['_ZN6hldata8SaveCard*', '_ZN6hldata10SaveWriter*', '_ZN6hldata6detail*',
                       '_ZZN4hlrt8SaveGame4work*',
                       '_ZN4hlrt8SaveGame4work12_GLOBAL__N_1L12tellUpdatingEv'],
         'sizer': not NET or GAME == 'decay'},
        # A match's scores, its vote and its end (HL_OVL_CODE(match)), and
        # the picture the host takes of its map: the larger, through the
        # gates of BottomScreen.cpp, NetGame.cpp and main.cpp. (The vote
        # before a first match is the lobby's: the saves' work gives way.)
        # (Decay's missions are played by two and saved: a region of its own.)
        {'name': 'match', 'id': 'Match', 'mode': 'code', 'sizer': True} if NET and GAME != 'decay' else None,
        # What only start-up and a change of game do (HL_OVL_CODE(intro)):
        # the Valve intro, and the manifest's reading (ManifestBody.cpp),
        # through the gates of HudDraw.arm.cpp and Global.cpp. Never with a
        # map, nor in a match: the saves' work gives way, and comes back
        # when it is next asked for.
        {'name': 'intro', 'id': 'Intro', 'mode': 'code',
         'files': ['*/source/ManifestBody.cpp.o'],
         'callbacks': ['_ZN4hlrt12_GLOBAL__N_1L9drawIntroEv']},
        # The radio library's Download Play (SEND THE GAME's offer: what it
        # sends, its beacon, its guests), all of it, code and data: read in
        # when an offer begins, through NetLink.cpp's gates, and kept while
        # it lasts -- its leave check ends one, and with it the handler of
        # the guests' packets the library calls from an interrupt.
        {'name': 'dlplay', 'id': 'Dlplay', 'mode': 'full',
         'files': ['*libdswifi_dl9_hook.a:protocol.c.o', '*libdswifi_dl9_hook.a:rom.c.o',
                   '*libdswifi_dl9_hook.a:beacon_info.c.o'],
         'callbacks': ['Wifi_DlPlayFromClientHandler']} if NET else None,
    ] if o is not None]},
] + ([{'name': 'C', 'overlays': [{'name': 'match', 'id': 'Match', 'mode': 'code', 'sizer': True}]}] if GAME == 'decay' else [])}
# (Their sources last on the link line: architectds's link_last.)
OVL_SOURCES = ['source/render/ProfileViewBody.cpp', 'source/net/DlSendBody.cpp', 'source/game/SaveGameBody.cpp',
               'source/ManifestBody.cpp']
OVL_DIR = os.path.join('build', 'ld')
OVL_PACK = os.path.join(OVL_DIR, 'arm9.ovl')
OVL_MANIFEST = os.path.join(OVL_DIR, 'overlays.json')
# (The ROM's table, and a file for each overlay read from the card, by
# ndstool's names; or, HLDS_OVL_PACK, the pack.)
OVL_TABLE = os.path.join(OVL_DIR, 'y9.bin')
OVL_FILES_DIR = os.path.join(OVL_DIR, 'ovl')
OVL_FILES = [os.path.join(OVL_FILES_DIR, ovl.OVERLAY_FILE % i) for _o, i in ovl.files_of(ovl.Manifest(OVERLAYS))]
os.makedirs(OVL_DIR, exist_ok=True)
ovl._write_if_changed(OVL_MANIFEST, json.dumps(OVERLAYS, indent=1) + '\n')
# Library code in ITCM (tools/itcm_libs.py): copies of libnds, NEA and
# libgcc with the chosen functions' sections renamed for ITCM, found before
# the stock ones. Not in a measuring build (HLDS_ITCM_OFF): there, the
# libraries' code is measured from main memory like the rest.
ITCM_LIBS_DIR = os.path.join('build', 'libitcm')
ITCM_LIBS = [] if os.environ.get('HLDS_ITCM_OFF') else [ITCM_LIBS_DIR]
if ITCM_LIBS:
    import itcm_libs
    itcm_libs.make(ITCM_LIBS_DIR, os.path.join(os.environ.get('WONDERFUL_TOOLCHAIN', '/opt/wonderful'),
                                               'toolchain', 'gcc-arm-none-eabi'))
ovl.cmd_ld({'template': os.path.join(os.path.expandvars('${BLOCKSDS}'), 'sys', 'crts', 'ds_arm9.ld'),
            'specs': os.path.join(os.path.expandvars('${BLOCKSDS}'), 'sys', 'crts', 'ds_arm9.specs'),
            'manifest': OVL_MANIFEST, 'out-dir': OVL_DIR})

arm9 = Arm9Binary(
    # The engine (source/) and the game's core (dll/hl/), linked together
    # (HL_STATIC_GAME): a library of the core cost the heap ~53 KB more than
    # the same code linked in -- its loader's veneer pool, code both sides
    # carried, the forwarders between them. Families the core can do without
    # are libraries of their own, loaded with the map that needs them.
    sourcedirs=['source', 'dll/hl'],
    # 'thirdparty' puts yas on the include path as <yas/...>, the same spelling
    # the host converter uses -- both sides must agree on the serializer.
    # (build/ld: the overlays' list, OverlayList.gen.hpp, made above.)
    includedirs=['source', 'shared', 'thirdparty', OVL_DIR],
    # HLDS_PROFILE=1 in the environment builds the frame-time readout in:
    # where the frame went, split between input, the BSP walk and the send to
    # the geometry engine, on the overlay and in perf.txt. Off, every one of
    # its entry points is an empty inline (DebugLog.hpp), so the shipped
    # build carries none of it.
    # HL_FAMILIES_APART, HL_NET_APART: the families (below) are not linked in.
    defines=['HL_HW_MATH', 'HL_STATIC_GAME', 'HL_FAMILIES_APART', 'HL_NET_APART'] + GAME_DEFINES + profile + guard,
    # The wireless is the dswifi fork that also does DS Download Play
    # (github.com/Warioware64/dswifi, installed as "dswifi_dl" beside the
    # stock one). Its headers have the stock names (dswifi9.h), so
    # ${BLOCKSDS}/libs/dswifi must NOT be among the libdirs as well: which
    # set of headers came first would decide the build. It is the build
    # without the IP stack in it (dswifi_lwip.h): the online library (below)
    # brings the stack, and hands it over as it is loaded.
    libs=['NEA', 'nds9', 'dswifi_dl9_hook'],
    libdirs=ITCM_LIBS + [
        '${BLOCKSDS}/libs/libnds',
        '${BLOCKSDSEXT}/dswifi_dl',
        '${BLOCKSDSEXT}/nitro-engine-advanced',
    ],
    # -D_LITTLE_ENDIAN + force-including yas's endian config first locks yas to
    # little-endian in every TU *before* any <nds.h> can define _BIG_ENDIAN
    # (which yas would otherwise misread as "big-endian"). The converter writes
    # the yas archives on the host and the DS reads them back, so a byte-order
    # disagreement between the two would corrupt them silently.
    # stack-usage: no function may take more than 4 KB of the stack, which
    # is 14.4 KB of DTCM in all (Game::destroy's 9 KB overflowed it when a map
    # was left, 2026-10-30). The game library and the child are held to it too.
    # -fno-threadsafe-statics: a function's static is made with no lock
    # (source/StdHalts.cpp says why).
    # -ftrivial-auto-var-init=uninitialized: C++26 has the compiler fill
    # every local left without a value (a memset for each array and struct,
    # in the hottest loops too); nothing here reads one before it is set
    # (the host's builds, C++20, never filled them), so as before C++26. The
    # game library and the child are built the same.
    # -fno-tree-loop-distribute-patterns: a short loop that copies or fills
    # (three coordinates) stays a loop; GCC made each a call to memcpy or
    # memset, whose checks cost more than the few words they move.
    # -masm-syntax-unified: inline asm is read as the .s files are. By
    # default GCC reads it in the old syntax, where in Thumb `add r0, r1, r2`
    # is an `adds` that changes the flags unasked; now that is refused.
    cxxflags='-Wall -Werror=stack-usage=4096 -O2 -std=gnu++26 -ftrivial-auto-var-init=uninitialized -fno-tree-loop-distribute-patterns -fno-threadsafe-statics -masm-syntax-unified -D_LITTLE_ENDIAN '
             '-include yas/detail/config/endian.hpp',
    # Every malloc, free and the rest goes through the guarded heap
    # (source/Guard.hpp), which finds a write past a block or into one given
    # back, and says whose block it was.
    # (calloc kept, though nothing calls the allocator's own: the game
    # library is linked against the program's names, and asks for it by name
    # -- GameDll's resolver gives it the guarded one.)
    ldflags=' '.join(['-Wl,--wrap=' + f for f in (
        'malloc', 'free', 'calloc', 'realloc', 'memalign', 'aligned_alloc', 'posix_memalign')] +
        ['-Wl,--wrap=' + f for f in HW_MATH_WRAPS + HW_COPY_WRAPS] +
        # (A heap trace's: operator new says whose its block is.)
        (['-Wl,--wrap=_Znwj', '-Wl,--wrap=_Znaj'] if trace else []) +
        # (A profiling build's: every read of the card's sectors timed, FatFs's
        # own -- its tables, a seek's walk -- told apart: source/DebugLog.cpp.)
        (['-Wl,--wrap=libnds_disk_read', '-Wl,--wrap=libnds_disk_write'] if os.environ.get('HLDS_PROFILE') else []) +
        # (The card's lock, asked for again when libnds gives up on it:
        # source/platform/CardWait.cpp.)
        ['-Wl,--wrap=libnds_ff_mutex_take'] +
        (['-Wl,--wrap=libnds_disk_read', '-Wl,--wrap=libnds_disk_write'] if CARD_TEST else []) +
        # (... and the wireless library's thread's work timed: Section::Radio.)
        (['-Wl,--wrap=Wifi_Update'] if os.environ.get('HLDS_PROFILE') else []) +
        ['-Wl,--undefined=calloc'] +
        # What the online library (below) calls of the program that nothing
        # of the program's own calls: kept, or it would not load. (None in a
        # program without it.)
        ['-Wl,--undefined=' + f for f in ('Wifi_SetLwipOps', 'dswifi_set_errno', 'Wifi_Random', 'atoi', 'socket_fn_fcntl',
                                          'socket_fn_ioctl', 'cosema_wait_timeout', 'systemCounterGetTicks',
                                          'systemCounterTaskNewSendSignal', 'systemCounterTaskRemove',
                                          'systemCounterTaskIsActive', 'cothread_create') if NET] +
        # (A release's mark, for tools/arm9-report.sh: source/Guard.arm.cpp.)
        ['-Wl,--undefined=hlReleaseBuild'] +
        # printf and scanf without floats or 64-bit numbers (picolibc's
        # integer level): nothing in the program formats or reads either,
        # and the full ones cost every console about 6 KB of heap.
        INTEGER_STDIO +
        # DTCM's own data and its heap (dtcm_malloc), at the top of DTCM;
        # the stack has the rest under it.
        ['-Wl,--defsym=__dtcm_data_size=' + str(DTCM_DATA_SIZE)] +
        ['-Wl,--defsym=__irq_user_stack_size=' + str(IRQ_STACK_ARM9)] +
        # The linker script with the overlay regions (above), after the
        # stock specs: its *link: is the one used. The relocations kept, for
        # tools/ovl.py's check of what refers into an overlay.
        ['-specs=' + os.path.join(OVL_DIR, 'hl_arm9_link.specs'), '-Wl,--emit-relocs']),
    # Its overlays checked (tools/ovl.py); then the program's ID (a hash of
    # this ELF) stamped in: the families are built for this program alone,
    # and say so (tools/program_id.py; source/game/FamilyApi.hpp); then the
    # overlays written out -- their sums stamped in first and the ROM's
    # overlay table made, or (HLDS_OVL_PACK) packed for the ROM's NitroFS.
    # Last, the hot code's image for a DSi's NWRAM (tools/nwcode.py), of the
    # program as it now is.
    post_link=('python3 tools/arm9_post_link.py %s %s --nwcode %s %s %d' % ('rom' if OVL_ROM else 'pack', OVL_MANIFEST,
                                                                            NWCODE_LIST, NWCODE_BIN, NWCODE_BYTES),
               ['tools/arm9_post_link.py', 'tools/program_id.py', 'tools/ovl.py', OVL_MANIFEST,
                os.path.join(OVL_DIR, 'hl_arm9.ld'), os.path.join(OVL_DIR, 'hl_arm9_link.specs'),
                'tools/nwcode.py', NWCODE_LIST],
               ([OVL_TABLE] + OVL_FILES if OVL_ROM else [OVL_PACK]) + [NWCODE_BIN]),
    link_last=OVL_SOURCES,
)

arm9.generate_elf()

# THE FAMILIES: the bosses, the soldiers, the match's rules, each a library
# of its own (dll/family/, once for each), loaded with the map that needs it
# (source/game/Families.cpp). Each is linked against the program's ELF,
# taken first: what it calls of the core, of libc and the rest is the
# program's, at the program's addresses, and none of it is copied in.
# Its calls are plain BL, into the program too: the loader aims those at it,
# and a BL reaches 32 MB either way -- from anywhere on a DSi's 16 MB heap to
# the program, in main memory or ITCM, is 16 MB at most. (Its code in NWRAM
# is called by its entry in main memory.) tools/dsl_strip.py loads each
# family at both ends of the heap to prove it.
# Then tools/dsl_family.py: the program's symbols marked as such, what the
# loader would keep for nothing dropped, the program's ID stamped in.
FAMILY_WRAPS = ['malloc', 'free', 'calloc', 'realloc', 'memalign', 'aligned_alloc', 'posix_memalign'] + HW_MATH_WRAPS + HW_COPY_WRAPS
families = []
for family in THE_GAME['families']:
    lib = Arm9DynamicLibrary(
        name=family,
        main_binary=arm9,
        sourcedirs=['dll/family'],
        # (build/ld: the overlays' list, OverlayList.gen.hpp, made above.)
    includedirs=['source', 'shared', 'thirdparty', OVL_DIR],
        # (What Arm9Binary defines by itself, as well: libnds's and the
        # engine's headers lay their structures out by them. And the
        # program's own, all of them: the core's code it shares is the same
        # only if it is compiled the same.)
        defines=['__NDS__', '__BLOCKSDS__', 'ARM9', 'HL_HW_MATH', 'HL_STATIC_GAME', 'HL_FAMILIES_APART',
                 'HL_NET_APART', 'HL_FAMILY_' + family.upper()] + GAME_DEFINES + profile + guard,
        # (Only their headers: a family links nothing of its own.)
        libdirs=[
            '${BLOCKSDS}/libs/libnds',
            '${BLOCKSDSEXT}/dswifi_dl',
            '${BLOCKSDSEXT}/nitro-engine-advanced',
        ],
        cxxflags='-Wall -Werror=stack-usage=4096 -O2 -std=gnu++26 -ftrivial-auto-var-init=uninitialized -fno-tree-loop-distribute-patterns -fno-threadsafe-statics -masm-syntax-unified -D_LITTLE_ENDIAN '
                 '-include yas/detail/config/endian.hpp',
        ldflags_first='-Wl,--just-symbols=' + arm9.elf_path,
        link_deps=[arm9.elf_path],
        # (By the wrapped names it finds the program's guarded heap and
        # divide. Only what its two exports reach is kept.)
        ldflags=' '.join(['-Wl,--wrap=' + f for f in FAMILY_WRAPS] +
                         ['-Wl,--gc-sections', '-Wl,-u,GetFamilyAPI', '-Wl,-u,hlFamilyProgramId']),
        post_tool=('python3 tools/dsl_family.py ' + arm9.elf_path,
                   ['tools/dsl_family.py', 'tools/dsl_strip.py', 'tools/program_id.py', arm9.elf_path]),
    )
    lib.generate_dsl()
    families.append(lib)

# ONLINE PLAY, a library of its own too (source/net/OnlineApi.hpp): the
# relay's client (dll/online/) and the IP stack it talks through -- dswifi's,
# built apart (libdswifi_dl9_lwip.a: UDP over IPv4, Thumb, every call out by
# its address) -- loaded the first time the console goes online
# (source/net/OnlineDll.cpp), on a DS as on a DSi. Linked against the
# program's ELF as a family is, and made ready to load the same way
# (tools/dsl_family.py), its entry GetOnlineAPI.
# (Only in a program with games between consoles: NET.)
ONLINE = []
if NET:
    online = Arm9DynamicLibrary(
        name='online',
        main_binary=arm9,
        sourcedirs=['dll/online'],
        includedirs=['source', 'shared', 'thirdparty', OVL_DIR],
        defines=['__NDS__', '__BLOCKSDS__', 'ARM9', 'HL_HW_MATH', 'HL_STATIC_GAME', 'HL_FAMILIES_APART',
                 'HL_NET_APART'] + GAME_DEFINES + profile + guard,
        libs=['dswifi_dl9_lwip'],
        libdirs=[
            '${BLOCKSDS}/libs/libnds',
            '${BLOCKSDSEXT}/dswifi_dl',
            '${BLOCKSDSEXT}/nitro-engine-advanced',
        ],
        cxxflags='-Wall -Werror=stack-usage=4096 -O2 -std=gnu++26 -ftrivial-auto-var-init=uninitialized -fno-tree-loop-distribute-patterns -fno-threadsafe-statics -masm-syntax-unified -mlong-calls -D_LITTLE_ENDIAN '
                 '-include yas/detail/config/endian.hpp',
        ldflags_first='-Wl,--just-symbols=' + arm9.elf_path,
        link_deps=[arm9.elf_path],
        ldflags=' '.join(['-Wl,--wrap=' + f for f in FAMILY_WRAPS] +
                         ['-Wl,--gc-sections', '-Wl,-u,GetOnlineAPI', '-Wl,-u,hlFamilyProgramId']),
        post_tool=('python3 tools/dsl_family.py --api GetOnlineAPI ' + arm9.elf_path,
                   ['tools/dsl_family.py', 'tools/dsl_strip.py', 'tools/program_id.py', arm9.elf_path]),
    )
    online.generate_dsl()
    ONLINE = [online]

# The other processor's program: the game's own (arm7/source) -- what
# BlocksDS's default does, with the game's own sound core. It links
# the wireless library of the same build as the ARM9's: the two share the
# structures they talk through, and the library refuses a pair that do not
# match.
# Linked by BlocksDS's script made to keep each section's load address in
# step with where it runs (tools/arm7_ld.py; make.sh checks the result).
import arm7_ld
arm7_ld.write(os.path.expandvars('${BLOCKSDS}'), OVL_DIR)
arm7 = Arm7Binary(
    sourcedirs=['arm7/source'],
    includedirs=['shared'],
    defines=SCFG_REV,
    libs=['nds7', 'dswifi_dl7'],
    libdirs=['${BLOCKSDS}/libs/libnds', '${BLOCKSDSEXT}/dswifi_dl'],
    cxxflags='-Wall -O2 -std=gnu++20 -fno-exceptions -fno-rtti -masm-syntax-unified',
    ldflags='-Wl,--defsym=__irq_user_stack_size=' + str(IRQ_STACK_ARM7),
)
arm7.specs = '-specs=' + os.path.abspath(os.path.join(OVL_DIR, 'hl_arm7.specs'))
arm7.generate_elf()


nitrofs = NitroFS()
for lib in families + ONLINE:
    nitrofs.add_arm9_dsl(lib)
# (A family another game's -- or an older build's -- left there: ndstool takes
# all it finds.)
DSL_DIR = os.path.join('build', 'nitrofs', 'dsl')
if os.path.isdir(DSL_DIR):
    for name in os.listdir(DSL_DIR):
        if name.endswith('.dsl') and name[:-4] not in THE_GAME['families'] + (('online',) if NET else ()):
            os.remove(os.path.join(DSL_DIR, name))
# The program's overlays (above), read from here as each phase begins
# (source/Overlay.arm.cpp) -- unless they are in the ROM's own table.
if not OVL_ROM:
    nitrofs.add_file(OVL_PACK, 'ovl/arm9.ovl')
elif os.path.isfile(os.path.join('build', 'nitrofs', 'ovl', 'arm9.ovl')):
    # (A pack's build left its copy there, and ndstool takes all it finds.)
    os.remove(os.path.join('build', 'nitrofs', 'ovl', 'arm9.ovl'))
# The program the host sends consoles without the game by Download Play
# (child/build.py: built after this one, whose ARM7 program it uses -- so it
# is here from make.sh's second pass of this file on).
# (Half-Life's, Opposing Force's and Decay's: child/, roms/<game>/child/.)
CHILD_ROMS = {'hl': 'hl-child-twl.nds', 'gearbox': 'of-child-twl.nds', 'decay': 'decay-child-twl.nds'}
CHILD_ROM = os.path.join('child', 'out', CHILD_ROMS.get(GAME, ''))
if GAME in CHILD_ROMS and os.path.isfile(CHILD_ROM):
    nitrofs.add_file(CHILD_ROM, 'dlplay/child.nds')
    # ... and the families built for it, sent to a demo's console that needs
    # one (source/net/NetGame.cpp: a family's stream).
    for family in ('boss', 'military'):
        sent = os.path.join('child', 'build', family, family + '.dsl')
        if os.path.isfile(sent):
            nitrofs.add_file(sent, 'dlplay/' + family + '.dsl')
if not NWCODE_OFF:
    nitrofs.add_file(NWCODE_BIN, 'nwcode.bin')
elif os.path.isfile(os.path.join('build', 'nitrofs', 'nwcode.bin')):
    os.remove(os.path.join('build', 'nitrofs', 'nwcode.bin'))
nitrofs.generate_image()

nds = NdsRom(
    binaries=[arm9, arm7] + families + ONLINE + [nitrofs],
    # (Each at the top of the tree, beside the others.)
    nds_path=os.path.join(ROOT, THE_GAME['rom']),
    game_icon=GAME_ICON,
    game_title=THE_GAME['title'],
    # (Two lines, as a retail banner: the title, then who made it.)
    game_subtitle=None,
    game_author='CrowbarDS',
    # 2 = NDS + DSi hybrid: one ROM that runs on a DS and, booted in DSi mode,
    # gets the 16 MB of RAM and the 134 MHz clock (Global::Init).
    unit_code=2,
    # The game code's W and the ROM version 0x57 ('W'): TWiLight Menu++ takes
    # a homebrew so marked as able to draw for a 3DS's wide screen, offers
    # 16:10 for it, and swaps the wide TwlBg in (settings: Screen).
    # (Each game its own code, W kept: WHLD, WHLB, WHLO.)
    game_info=(THE_GAME['code'], '00', 'HOMEBREW', 0x57),
    # (The overlays as the ROM's own ARM9 overlay table: not HLDS_OVL_PACK.)
    arm9_overlay_table=OVL_TABLE if OVL_ROM else None,
    overlay_dir=OVL_FILES_DIR if OVL_ROM else None,
    overlay_files=OVL_FILES if OVL_ROM else [],
)
nds.generate_nds()

nds.run_command_line_arguments()
