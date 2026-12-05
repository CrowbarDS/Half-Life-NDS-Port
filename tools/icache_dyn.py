#!/usr/bin/env python3
"""Would an ITCM heap of hot code, moved in and out as the game plays, beat
today's one fixed set? A model, from the I-cache profiler's counts over time.

usage: icache_dyn.py <measuring elf> <current elf> <scene dir> [<scene dir>...]
                     [--every=K] [--skip=N] [--budget=B] [--miss-us=U] [--copy-ns=C] [--site-us=S]
                     [--window=W] [--decay=D] [--margin=M] [--copy-bytes=Y] [--pool=open|today]
                     [--classes=c,c,...] [--signal=time|misses] [--family-elfs=<dir>] [--exclude=word,...]

Each scene dir holds the snapshots s.0, s.1, ... that the profiling melonDS
wrote every K frames (HLDS_ICACHE_FRAMES=K: tools/icache/setup.sh,
tools/icache/scenes.sh) and its families.txt. Two neighbours' difference is a
window of K frames; the first N windows (--skip, default 2: the map coming
up) are left out. The measuring ELF is an HLDS_ITCM_OFF=1 build, as for
tools/icache_rank.py, whose reading of the counts this shares.

The room: the budget (default tools/arm9-report.sh's ITCM_BUDGET) less what
stays in ITCM in the measuring build (the interrupts', the divide's, libnds's)
-- the heap's arena, in the design the fixed core is that.

Each scene is played against:
  today     the current ELF's ITCM members (those not in the fixed core);
  held out  one fixed set filled best first (misses a byte) from the OTHER
            scenes, as the rounds chose it;
  own best  one fixed set filled from the scene itself (what a set chosen per
            map could reach at most);
  heap      the arena as slabs of the size classes (--classes, else chosen
            from the candidates' sizes), seeded with today's set, swapped at
            the window's start by heat: heat = heat * decay + the window's
            sampler-like signal (lookups * 8 cycles, plus misses * a miss's
            cycles while in main memory: the sampler sees time, and code in
            ITCM takes less of it), every --window windows. A challenger takes
            a slot of its class from the coldest member only if its heat a
            byte beats the member's by --margin; at most --copy-bytes are
            copied a frame (the rest waits). A copy costs C ns a byte and S us
            for each call site aimed again (counted in the measuring ELF).
            Only the past is known when a choice is made.
A miss costs U us (0.69: 92 cycles of a DSi's 134 MHz, tools/hwtest/itcmswap on
the console, BlocksDS v2.0.1; a DS's taken as the same time), a copy into ITCM
about 3.25 cycles a byte (24 ns).

--pool=today: only today's ITCM members and the round-three outs may move
(the functions the macro would mark); open (default): any function of the
program, families left out.
"""
import collections
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import icache_rank as rank  # noqa: E402

OBJDUMP = '/opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-objdump'
ROUND_THREE_OUTS = ('ModelDraw::draw', 'walkTick', 'traceBoxes', 'aiTargetOf')


def budget_default():
    path = os.path.join(rank.ROOT, 'tools', 'arm9-report.sh')
    for line in open(path):
        m = re.match(r'ITCM_BUDGET\s*=\s*(\d+)', line)
        if m:
            return int(m.group(1))
    return 32384


def call_sites(elf, starts):
    """How many BL/BLX/B instructions aim at each function's start."""
    out = subprocess.run([OBJDUMP, '-d', '--no-show-raw-insn', elf], capture_output=True, text=True).stdout
    sites = collections.Counter()
    pat = re.compile(r'^\s*[0-9a-f]+:\s+(?:bl|blx|b)(?:eq|ne|cs|cc|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)?(?:\.n|\.w)?\s+([0-9a-f]+)\s')
    for line in out.splitlines():
        m = pat.match(line)
        if m:
            at = int(m.group(1), 16)
            if at in starts:
                sites[starts[at]] += 1
    return sites


def snapshots(scene):
    found = []
    for name in os.listdir(scene):
        m = re.match(r's\.(\d+)$', name)
        if m:
            found.append((int(m.group(1)), os.path.join(scene, name)))
    return [p for _, p in sorted(found)]


def scene_windows(scene, program, family_elfs, skip):
    """[(lookups, misses) Counter pairs], one a window, and the frames each spans."""
    fam = rank.family_functions(os.path.join(scene, 'families.txt'), family_elfs)
    table = sorted(program + fam)
    family = {n for _, _, n in fam}
    paths = snapshots(scene)
    windows, frames = [], []
    prev_l, prev_m, prev_f = collections.Counter(), collections.Counter(), None
    for k, path in enumerate(paths):
        lk, ms = collections.Counter(), collections.Counter()
        rank.attribute(table, {}, rank.snapshot(path), lk, ms)
        f = rank.frames_at(path)
        if k > 0:
            dl, dm = collections.Counter(lk), collections.Counter(ms)
            dl.subtract(prev_l)
            dm.subtract(prev_m)
            windows.append((+dl, +dm))
            frames.append((f - prev_f) if f is not None and prev_f is not None else None)
        prev_l, prev_m, prev_f = lk, ms, f
    sizes = {n: s for _, s, n in fam}
    return windows[skip:], frames[skip:], family, sizes


def greedy(order, size, room):
    chosen, used = [], 0
    for n in order:
        if used + size[n] <= room:
            chosen.append(n)
            used += size[n]
    return chosen


def classes_for(names, size, room, given):
    """Slot sizes and counts: given, or each size class's share of the
    candidates' bytes, from 256 bytes up in steps of 1.5."""
    if given:
        bounds = sorted(given)
    else:
        biggest = max(size[n] for n in names)
        bounds, b = [], 256
        while b < biggest:
            bounds.append(b)
            b = int(b * 1.5 + 31) & ~31
        bounds.append((biggest + 31) & ~31)
    return bounds


def class_of(bounds, s):
    for b in bounds:
        if s <= b:
            return b
    return None


def slab_counts(bounds, wanted_sets, size, room):
    """How many slots of each class: the most any of the own-best sets needs,
    cut down from the biggest class while it overflows the room, then the
    spare filled with more of the classes most asked for."""
    need = collections.Counter()
    for chosen in wanted_sets:
        here = collections.Counter(class_of(bounds, size[n]) for n in chosen)
        for c, k in here.items():
            need[c] = max(need[c], k)
    counts = {c: need.get(c, 0) for c in bounds}

    def used():
        return sum(c * k for c, k in counts.items())

    while used() > room:
        # (Take a slot from the class whose slots are most of the room.)
        c = max((c for c in bounds if counts[c] > 0), key=lambda c: c * counts[c])
        counts[c] -= 1
    for c in sorted(bounds, key=lambda c: -need.get(c, 0)):
        while used() + c <= room and need.get(c, 0) > 0:
            counts[c] += 1
            if counts[c] >= need[c] * 2:
                break
    return counts


def simulate_heap(windows, frames_each, size, sites, pool, bounds, counts, seed, opts):
    miss_cycles = 92.0
    miss_us = opts['miss_us']
    decay, margin, every = opts['decay'], opts['margin'], opts['window']
    copy_ns, site_us = opts['copy_ns'], opts['site_us']
    copy_room = opts['copy_bytes']
    slots = {c: [] for c in bounds}  # resident names by class
    for n in seed:
        c = class_of(bounds, size[n])
        if c is not None and len(slots[c]) < counts[c]:
            slots[c].append(n)
    heat = collections.Counter()
    saved_us = cost_us = 0.0
    swaps = copied = 0
    pending = []
    for w, (lk, ms) in enumerate(windows):
        frames = frames_each[w] or opts['every']
        resident = {n for c in bounds for n in slots[c]}
        # The window plays with what is resident now.
        saved_us += sum(ms[n] for n in resident) * miss_us
        # Then the sampler's view of it, and the choice for the next.
        for n in list(heat):
            heat[n] *= decay
        for n in set(lk) | set(ms):
            if n in pool:
                if opts['signal'] == 'misses':
                    heat[n] += ms[n]
                else:
                    heat[n] += lk[n] * 8 + (0 if n in resident else ms[n] * miss_cycles)
        if (w + 1) % every:
            continue
        want = []
        for c in bounds:
            members = sorted(slots[c], key=lambda n: heat[n] / size[n])
            free = counts[c] - len(members)
            others = sorted((n for n in pool if class_of(bounds, size[n]) == c and n not in resident and heat[n] > 0),
                            key=lambda n: -heat[n] / size[n])
            for n in others:
                if free > 0:
                    want.append((heat[n] / size[n], c, n, None))
                    free -= 1
                elif members and heat[n] / size[n] > (heat[members[0]] / size[members[0]]) * (1 + margin):
                    want.append((heat[n] / size[n], c, n, members.pop(0)))
                else:
                    break
        want.sort(reverse=True)
        room = copy_room * frames
        for _, c, n, out in want:
            if size[n] > room:
                continue
            room -= size[n]
            if out is not None:
                slots[c].remove(out)
                cost_us += sites.get(out, 1) * site_us
            slots[c].append(n)
            cost_us += size[n] * copy_ns / 1000.0 + sites.get(n, 1) * site_us
            swaps += 1
            copied += size[n]
    return saved_us, cost_us, swaps, copied


def main(argv):
    args = [a for a in argv[1:] if not a.startswith('--')]
    opts = dict(a[2:].split('=', 1) for a in argv[1:] if a.startswith('--') and '=' in a)
    if len(args) < 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    measuring, current, scenes = args[0], args[1], args[2:]
    every = int(opts.get('every', 16))
    skip = int(opts.get('skip', 2))
    budget = int(opts.get('budget', budget_default()))
    o = {
        'miss_us': float(opts.get('miss-us', 0.69)),
        'copy_ns': float(opts.get('copy-ns', 24.0)),
        'site_us': float(opts.get('site-us', 0.5)),
        'window': int(opts.get('window', 2)),
        'decay': float(opts.get('decay', 0.5)),
        'margin': float(opts.get('margin', 0.5)),
        'copy_bytes': int(opts.get('copy-bytes', 256)),
        'every': every,
        'signal': opts.get('signal', 'time'),
    }
    family_elfs = opts.get('family-elfs', os.path.join(rank.ROOT, 'build'))
    excluded = [w for w in opts.get('exclude', rank.EXCLUDE_DEFAULT).split(',') if w]
    program = [(a, s, n) for a, s, n in rank.functions(measuring) if not any(w in n for w in excluded)]
    size = {n: s for _, s, n in program}
    stays = {n for a, _, n in program if rank.ITCM_LOW <= a < rank.ITCM_HIGH}
    low, high = rank.symbol(measuring, '__itcm_start'), rank.symbol(measuring, '__itcm_end')
    fixed = (high - low) if low is not None and high is not None else 0
    room = budget - fixed
    today = {n for a, _, n in rank.functions(current) if rank.ITCM_LOW <= a < rank.ITCM_HIGH} - stays
    today = {n for n in today if n in size}
    sites = call_sites(measuring, {a: n for a, _, n in program})

    played = []
    families = set()
    for scene in scenes:
        windows, frames, family, fsizes = scene_windows(scene, program, family_elfs, skip)
        size.update(fsizes)
        families |= family
        played.append((os.path.basename(scene.rstrip('/')), windows, frames))
    if o['copy_bytes'] <= 0:
        o['copy_bytes'] = 1 << 30

    if opts.get('pool', 'open') == 'today':
        pool = set(today) | {n for n in size if any(w in n for w in ROUND_THREE_OUTS) and n not in stays}
    else:
        pool = {n for n in size if n not in stays and n not in families}

    totals = []
    for _, windows, _ in played:
        t = collections.Counter()
        for _, ms in windows:
            t.update(ms)
        totals.append(t)

    def order_of(counter):
        return sorted((n for n in counter if n in pool and counter[n] > 0 and size[n] > 0),
                      key=lambda n: -counter[n] / size[n])

    own_sets = [greedy(order_of(t), size, room) for t in totals]
    bounds = classes_for(pool, size, room, [int(x) for x in opts['classes'].split(',')] if opts.get('classes') else None)
    counts = slab_counts(bounds, own_sets, size, room)
    print('budget %d, fixed core %d, arena %d; pool %s (%d functions); today %d bytes' %
          (budget, fixed, room, opts.get('pool', 'open'), len(pool), sum(size[n] for n in today)))
    print('slabs: %s = %d bytes' % (' '.join('%dx%d' % (counts[c], c) for c in bounds if counts[c]),
                                    sum(c * k for c, k in counts.items())))
    print('policy: window %d x %d frames, decay %.2f, margin %.2f, copy %d B a frame, %.0f ns a byte, %.1f us a site'
          % (o['window'], every, o['decay'], o['margin'], o['copy_bytes'], o['copy_ns'], o['site_us']))
    print('\n%-12s %6s %9s | %9s %9s %9s | %9s %8s %6s %7s | %9s %9s' %
          ('scene', 'frames', 'misses/f', 'today', 'held out', 'own best', 'heap net', 'copies', 'swaps', 'KB in',
           'heap-tod', 'heap-held'))
    for k, (name, windows, frames_each) in enumerate(played):
        frames = sum(f or every for f in frames_each)
        t = totals[k]
        others = collections.Counter()
        for j, u in enumerate(totals):
            if j != k:
                others.update(u)
        held = greedy(order_of(others), size, room) if len(played) > 1 else own_sets[k]

        def kept(names):
            return sum(t[n] for n in names) * o['miss_us'] / 1000.0 / max(frames, 1)

        saved, cost, swaps, copied = simulate_heap(windows, frames_each, size, sites, pool, bounds, counts,
                                                   sorted(today, key=lambda n: -size[n]), o)
        heap = (saved - cost) / 1000.0 / max(frames, 1)
        print('%-12s %6d %9.0f | %9.3f %9.3f %9.3f | %9.3f %8.3f %6d %7.1f | %+9.3f %+9.3f' %
              (name[:12], frames, sum(t.values()) / max(frames, 1), kept(today), kept(held), kept(own_sets[k]),
               heap, cost / 1000.0 / max(frames, 1), swaps, copied / 1024.0, heap - kept(today), heap - kept(held)))
    print('\n(ms a frame of misses kept off main memory; heap net = kept less its copies and re-aimed calls)')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
