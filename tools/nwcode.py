#!/usr/bin/env python3
"""Hot code for the DSi's NWRAM: the image of the functions tools/nwcode.list
names, made for NWRAM B1 on (0x03748000), and what the program changes in
itself to call them there (source/platform/NwCode.cpp).

  nwcode.py build <arm9.elf> <arm9.map> <list> <out.bin> [--room N] [--report F]
  nwcode.py --self-test

Run by the program's link (tools/arm9_post_link.py), last: the ELF is then as
the ROM has it, its ID stamped. The image is a NitroFS file the console reads
at boot, in DSi mode alone; a DS never sees it.

What moves: a function of the program's resident code (.text) that is
  - ARM code (Thumb callers reach it by its entry, below: a Thumb BL does not
    reach NWRAM from main memory),
  - alone in its input section (a section of several functions calls between
    them with no relocation the copy could be put right by),
  - at least 8 bytes long (its entry is overwritten by a jump of two words),
  - with relocations of the kinds below only,
  - entered from nowhere but its start: no branch, no address, from outside
    it lands inside it, and no branch of its own lands on its second word
    (the copy in main memory still runs whatever was going on in it at boot,
    and its first two words are the jump).

The copy keeps its own branches (relative, the same layout); its calls and
jumps out are aimed again from NWRAM: at the copy of a function that moved
too, at the same place otherwise; its addresses of places inside itself
(jump tables) are the copy's. An address of a function's start is never
changed, here or anywhere: a function's address stays what it is, and a
call through it goes by the function's entry in main memory, where the
console writes a jump to the copy (ldr pc, [pc, #-4]; .word copy).

The console aims every ARM call and jump in .text, .itcm and .twl at a moved
function's start straight at its copy. Overlays (read from the ROM again each
time), families and Thumb code go by the entry.

The file (little-endian 32-bit words):
  'NWC1', version 1, the program's ID (8 bytes), base, image bytes,
  functions, patches;
  the image (to a word);
  functions: main address, offset in the image, size -- by main address,
  which is also the image's order;
  patches: address, word there now, word to write.
"""
import bisect
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ovl  # noqa: E402
import program_id  # noqa: E402

MAGIC = b'NWC1'
VERSION = 1
BASE = 0x03748000  # NWRAM B1, in the window the ROM's header gives B (NwSlots.hpp)
ROOM = 64 * 1024   # B1-B2

R_ARM_NONE, R_ARM_PC24, R_ARM_ABS32, R_ARM_CALL, R_ARM_JUMP24, R_ARM_V4BX, R_ARM_TLS_LE32 = 0, 1, 2, 28, 29, 40, 108
BRANCHES = (R_ARM_PC24, R_ARM_CALL, R_ARM_JUMP24)
KEPT = (R_ARM_NONE, R_ARM_V4BX, R_ARM_TLS_LE32)  # (a thread's offset: the same wherever the code is)
THM_CALLS = (10, 30)  # R_ARM_THM_CALL, R_ARM_THM_JUMP24
SITES = ('.text', '.itcm', '.twl')  # where the console aims calls again
STUB = 0xE51FF004  # ldr pc, [pc, #-4]
# Never moved: running when the console moves the rest, or called while it
# does (source/platform/NwCode.cpp: the caches, the critical section, the copy).
NEVER = ('main',)
NEVER_PREFIX = ('DC_', 'IC_', 'CP15_', 'enterCriticalSection', 'leaveCriticalSection', 'memcpy', 'memset', '__wrap_mem',
             '__aeabi_mem', 'hwCopy', '_ZN4hlrt6nwcode', '_ZN4hlrt2nw')


def arm_branch(word):
    """Whether an ARM word is B, BL or BLX (immediate)."""
    return (word & 0x0E000000) == 0x0A000000


def encode_branch(word, at, target):
    """`word` (B/BL/BLX) at `at` aimed at `target` instead; None if it cannot be."""
    if (word >> 28) == 0xF:  # BLX: to Thumb
        if not target & 1:
            return None
        delta = (target & ~1) - (at + 8)
        h = (delta >> 1) & 1
        delta &= ~2
        word = 0xFA000000 | (h << 24)
    else:
        if target & 3:
            return None
        delta = target - (at + 8)
        word &= 0xFF000000
    if delta & 3 or not -(1 << 25) <= delta < (1 << 25):
        return None
    return word | ((delta >> 2) & 0x00FFFFFF)


class Program:
    def __init__(self, elf_path, map_path):
        self.data = open(elf_path, 'rb').read()
        self.elf = ovl.Elf(self.data)
        self.id = program_id.read_bytes(self.data)
        self.text = self.elf.section('.text')
        self.code = {n: self.elf.section(n) for n in SITES if self.elf.section(n) is not None}
        # Every function: start, size, name, ARM or not.
        self.funcs = sorted({(s['value'] & ~1, s['size'], s['name'], not s['value'] & 1)
                             for s in self.elf.symbols if s['type'] == 2 and s['size'] > 0})
        self.starts = sorted({f[0] for f in self.funcs})
        # Mapping symbols: where code and data are, in each code section.
        self.marks = sorted((s['value'], s['name'][1]) for s in self.elf.symbols
                            if s['name'][:2] in ('$a', '$d', '$t') and s['type'] == 0)
        self.mark_at = [m[0] for m in self.marks]
        # Input sections of .text, from the link's map.
        self.inputs = sorted((a, s) for out, _sec, _obj, a, s in ovl.parse_map(open(map_path).read())
                             if out == '.text' and s > 0)
        # (Each with its own section: overlays share their addresses.)
        self.relocs = []
        self.sec_of = {}
        for sec, at, sym, kind in self.elf.relocations():
            # (Not to a weak name nothing defined: the linker has put
            # something else at the site.)
            if sym is not None and sym['shndx'] == 0 and sym['name']:
                continue
            if sec['flags'] & 2 and sec['addr']:  # SHF_ALLOC: the program's, not its debug data
                self.relocs.append((at, kind, sec['name']))
                self.sec_of[sec['name']] = sec
        self.relocs.sort()

    def in_section(self, sec, at):
        return sec['addr'] <= at < sec['addr'] + sec['size']

    def word(self, at):
        for sec in [self.text] + list(self.code.values()):
            if self.in_section(sec, at):
                return self.elf.word_at(sec, at)
        for sec in self.elf.sections:
            if sec['flags'] & 2 and sec['type'] == 1 and self.in_section(sec, at):
                return self.elf.word_at(sec, at)
        raise ValueError('no data at %#x' % at)

    def kind_at(self, at):
        """'a', 'd' or 't': what the mapping symbols say is at `at`."""
        i = bisect.bisect_right(self.mark_at, at) - 1
        return self.marks[i][1] if i >= 0 else 'a'

    def input_of(self, at):
        i = bisect.bisect_right(self.inputs, (at, 1 << 32)) - 1
        if i >= 0 and self.inputs[i][0] <= at < self.inputs[i][0] + self.inputs[i][1]:
            return self.inputs[i]
        return None

    def word_in(self, name, at):
        """The word at `at` of section `name` (the relocation's own)."""
        return self.elf.word_at(self.sec_of[name], at)

    def target(self, at, kind, sec='.text'):
        """Where the branch at `at` goes (ARM), or None if it is not one."""
        w = self.word_in(sec, at)
        if kind in BRANCHES and arm_branch(w):
            return ovl.arm_branch_target(w, at)
        return None


def choose(prog, names, room):
    """The functions to move, in the list's order until the room is used;
    and why the others were not."""
    by_name = {}
    for a, s, n, arm in prog.funcs:
        by_name.setdefault(n, []).append((a, s, arm))
    refused, chosen = [], []
    # Every place entered from outside its own function: branch targets
    # (relocated sites anywhere) and addresses held as words (ABS32).
    entered = {}
    for at, kind, sec in prog.relocs:
        if kind in BRANCHES:
            t = prog.target(at, kind, sec)
            if t is not None:
                entered.setdefault(t & ~1, []).append(at)
        elif kind in THM_CALLS:
            pair = prog.word_in(sec, at)
            if (pair & 0xF800) == 0xF000 and (pair >> 27) in (0x1F, 0x1D):  # (a BL or BLX pair)
                entered.setdefault(ovl.thumb_bl_target(pair, at) & ~1, []).append(at)
        elif kind == R_ARM_ABS32:
            entered.setdefault(prog.word_in(sec, at) & ~1, []).append(at)
    entry_keys = sorted(entered)
    used = 0
    for name in names:
        for a, s, arm in by_name.get(name, []):
            why = refuse(prog, a, s, arm, name, entered, entry_keys)
            if why:
                refused.append((name, why))
                continue
            inp = prog.input_of(a)
            size = (inp[1] + 3) & ~3
            if used + size > room:
                refused.append((name, 'no room'))
                continue
            chosen.append((a, size, name))
            used += size
        if name not in by_name:
            refused.append((name, 'not in this program'))
    chosen.sort()
    return chosen, refused


def refuse(prog, a, s, arm, name, entered, entry_keys):
    if name in NEVER or name.startswith(NEVER_PREFIX):
        return 'runs while the rest is moved'
    if not prog.in_section(prog.text, a):
        return 'not in .text'
    if not arm:
        return 'Thumb'
    inp = prog.input_of(a)
    if inp is None or inp[0] != a:
        return 'not the start of its input section'
    size = inp[1]
    if size < 8:
        return 'shorter than its entry jump'
    i = bisect.bisect_right(prog.starts, a)
    if i < len(prog.starts) and prog.starts[i] < a + size:
        return 'its input section holds other functions'
    if prog.kind_at(a) != 'a' or prog.kind_at(a + 4) != 'a':
        return 'its first two words are not ARM code'
    lo = bisect.bisect_left(prog.relocs, (a, -1, ''))
    for at, kind, _sec in prog.relocs[lo:]:
        if at >= a + size:
            break
        if kind not in BRANCHES + KEPT + (R_ARM_ABS32,):
            return 'relocation of kind %d at %#x' % (kind, at)
        if kind in BRANCHES and prog.target(at, kind, _sec) is None:
            return 'branch relocation on a word that is not one at %#x' % at
    # Entered from outside anywhere but at its start.
    j = bisect.bisect_right(entry_keys, a)
    while j < len(entry_keys) and entry_keys[j] < a + size:
        for site in entered[entry_keys[j]]:
            if not a <= site < a + size:
                return 'entered at %#x from %#x' % (entry_keys[j], site)
        j += 1
    # Its own branches (no relocation: inside it) onto its second word.
    sites = {at for at, _k, _s in prog.relocs[lo:] if at < a + size}
    for at in range(a, a + size, 4):
        if at in sites or prog.kind_at(at) != 'a':
            continue
        w = prog.word(at)
        if arm_branch(w) and (w >> 28) != 0xF and ovl.arm_branch_target(w, at) == a + 4:
            return 'a branch of its own lands on its second word'
    return None


def build(prog, chosen, base=BASE):
    """(image bytes, functions, patches)."""
    place = {}  # main start -> offset in the image
    funcs = []
    at = 0
    for a, size, _name in chosen:
        place[a] = at
        funcs.append((a, at, size))
        at += size
    starts = [a for a, _s, _n in chosen]

    def moved(t):
        """The copy's address of `t`, if `t` is in a moved function."""
        i = bisect.bisect_right(starts, t) - 1
        if i >= 0 and t < chosen[i][0] + chosen[i][1]:
            return base + place[chosen[i][0]] + (t - chosen[i][0])
        return None

    image = bytearray(at)
    for a, size, _name in chosen:
        o = place[a]
        sec = prog.text
        off = sec['offset'] + (a - sec['addr'])
        image[o:o + size] = prog.data[off:off + size]
    # The copies' own relocations.
    for a, size, name in chosen:
        lo = bisect.bisect_left(prog.relocs, (a, -1, ''))
        for site, kind, _sec in prog.relocs[lo:]:
            if site >= a + size:
                break
            o = place[a] + (site - a)
            w = struct.unpack_from('<I', image, o)[0]
            if kind in BRANCHES:
                t = ovl.arm_branch_target(w, site)
                if (w >> 28) == 0xF:
                    t |= 1  # (BLX: to Thumb)
                now = moved(t & ~1)
                new = encode_branch(w, base + o, (now | (t & 1)) if now is not None else t)
                if new is None:
                    raise SystemExit('nwcode: %s: the branch at %#x cannot reach %#x from NWRAM' % (name, site, t))
                struct.pack_into('<I', image, o, new)
            elif kind == R_ARM_ABS32:
                # A place inside itself (a jump table): the copy's. Its own
                # start, or anything else: as it is.
                if a < (w & ~1) < a + size:
                    struct.pack_into('<I', image, o, moved(w & ~1) | (w & 1))
    # What the console changes in the program: calls and jumps aimed at the
    # copies, then each moved function's entry.
    patches = {}
    for site, kind, sec in prog.relocs:
        if kind not in (R_ARM_CALL, R_ARM_JUMP24, R_ARM_PC24) or sec not in SITES:
            continue
        if moved(site) is not None:
            continue  # (inside a moved function: its copy is what runs)
        w = prog.word_in(sec, site)
        if not arm_branch(w) or (w >> 28) == 0xF:
            continue
        t = ovl.arm_branch_target(w, site)
        if t in place:
            new = encode_branch(w, site, base + place[t])
            if new is not None:
                patches[site] = (w, new)
    for a, o, _size in funcs:
        patches[a] = (prog.word(a), STUB)
        patches[a + 4] = (prog.word(a + 4), base + o)
    return bytes(image), funcs, sorted((k, old, new) for k, (old, new) in patches.items())


def write(path, prog_id, image, funcs, patches, base=BASE):
    out = bytearray(MAGIC)
    out += struct.pack('<I', VERSION) + prog_id
    out += struct.pack('<IIII', base, len(image), len(funcs), len(patches))
    out += image + bytes(-len(image) & 3)
    for f in funcs:
        out += struct.pack('<III', *f)
    for p in patches:
        out += struct.pack('<III', *p)
    tmp = path + '.tmp'
    with open(tmp, 'wb') as f:
        f.write(out)
    os.replace(tmp, path)


def read_list(path):
    names = []
    for line in open(path):
        line = line.split('#', 1)[0].strip()
        if line:
            names.append(line)
    return names


def cmd_build(argv):
    if len(argv) < 4:
        print(__doc__)
        return 2
    elf, mapfile, listfile, out = argv[:4]
    room, report = ROOM, None
    rest = argv[4:]
    while rest:
        if rest[0] == '--room':
            room, rest = int(rest[1], 0), rest[2:]
        elif rest[0] == '--report':
            report, rest = rest[1], rest[2:]
        else:
            print(__doc__)
            return 2
    prog = Program(elf, mapfile)
    chosen, refused = choose(prog, read_list(listfile), room)
    image, funcs, patches = build(prog, chosen)
    write(out, prog.id, image, funcs, patches)
    aimed = len(patches) - 2 * len(funcs)
    print('nwcode: %d functions, %d of %d bytes, %d calls aimed at them, %d not moved' %
          (len(funcs), len(image), room, aimed, len(refused)))
    if report:
        with open(report, 'w') as f:
            f.write('# main address, NWRAM address, size, name (tools/nwcode.py)\n')
            for (a, o, size), (_a, _s, name) in zip(funcs, chosen):
                f.write('%08x %08x %5d %s\n' % (a, BASE + o, size, name))
            for name, why in refused:
                f.write('# not moved: %s: %s\n' % (name, why))
    return 0


def self_test():
    # The encoder against hand-worked words.
    at = 0x02004000
    bl = 0xEB000000
    assert encode_branch(bl, at, at + 8) == 0xEB000000
    assert encode_branch(bl, at, at) == 0xEBFFFFFE
    assert encode_branch(0x0A000000, at, at + 16) == 0x0A000002  # (beq: its condition kept)
    nw = encode_branch(bl, BASE, 0x02004000)
    assert ovl.arm_branch_target(nw, BASE) == 0x02004000
    assert encode_branch(bl, BASE, 0x01FF0000) is not None  # (ITCM, from NWRAM)
    assert encode_branch(bl, at, 0x02004002) is None  # (ARM to a halfword)
    blx = encode_branch(0xFA000000, at, 0x02005003)  # (to Thumb at ...002)
    assert ovl.arm_branch_target(blx, at) == 0x02005002 and blx >> 28 == 0xF
    assert encode_branch(bl, 0x02000000, 0x04000008) is None  # (32 MB away)
    assert encode_branch(bl, 0x02000000, 0x04000004) is not None  # (just in reach)
    assert arm_branch(0xEB000000) and arm_branch(0xFA000000) and not arm_branch(STUB)
    print('nwcode: self-test passed')
    return 0


def main(argv):
    if len(argv) >= 2 and argv[1] == '--self-test':
        return self_test()
    if len(argv) >= 2 and argv[1] == 'build':
        return cmd_build(argv[2:])
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))
