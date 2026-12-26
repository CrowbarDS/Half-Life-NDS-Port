#!/usr/bin/env python3
"""Reads a clip log (the card's clip.bin from an HLDS_CLIPLOG build, see
source/render/ClipLog.hpp) and says what flickered while the view turned.

usage: clipflips.py <clip.bin> [<clip.bin of a second run>] [--window N] [--most N]
       clipflips.py <clip.bin> --dump <first pass> <last pass>   (each pass's budget)

Reported:
  - every pass in which a surface of the close zone was left out;
  - each surface or brush that went from drawn to left out, or back, more
    than `most` times (2) within `window` (10) passes -- passes in which it
    was neither (out of view) are not counted;
  - each model whose level or counted polygons changed more than `most`
    times within `window` passes (left out counts as a level);
  - with a second log: whether the two runs are the same, pass for pass.
"""
import struct
import sys


# The pass's budget figures, in the log's order (ClipLog.cpp).
FIGURES = ('budget', 'world', 'nearNeed', 'models', 'brushes', 'lamp', 'cutPolys', 'cutAt', 'yield', 'far',
           'took', 'overflow', 'underflow', 'lines', 'hwPolys', 'spare', 'quarters', 'autoFar')


def read(path):
    data = open(path, 'rb').read()
    passes = []
    at = 0
    while at + 20 <= len(data):
        no, yaw, pitch, flags, _, crc, cuts, brushes, models, watched = struct.unpack_from('<HHhBBIHHHH', data, at)
        at += 20
        figures = struct.unpack_from('<%dh' % len(FIGURES), data, at)
        at += 2 * len(FIGURES)
        cut = struct.unpack_from('<%dI' % cuts, data, at)
        at += cuts * 4
        br = struct.unpack_from('<%dH' % brushes, data, at)
        at += (brushes * 2 + 3) & ~3
        md = []
        for i in range(models):
            actor, packed, polys = struct.unpack_from('<3h', data, at + 6 * i)
            level = packed & 15
            # (actor, level or -1 left out, -2 behind a wall, polygons, class, levels, close)
            md.append((actor, {15: -1, 14: -2}.get(level, level), polys, (packed >> 4) & 15, (packed >> 8) & 15,
                       (packed >> 12) & 1))
        at += models * 6 + 2
        words = (watched + 31) // 32
        mask = struct.unpack_from('<%dI' % words, data, at)
        at += words * 4
        passes.append(dict(figures=dict(zip(FIGURES, figures)), no=no, yaw=yaw, pitch=pitch, flags=flags, crc=crc, cut=cut, brushes=br, models=md,
                           watched=watched, mask=mask))
    return passes, data


def flips(states, window, most):
    """states: list of (pass, value) with value None when not seen. The passes
    where a change makes more than `most` within `window`."""
    seen = [(p, v) for p, v in states if v is not None]
    changes = [seen[i][0] for i in range(1, len(seen)) if seen[i][1] != seen[i - 1][1]]
    bad = []
    for i in range(len(changes)):
        j = i
        while j + 1 < len(changes) and changes[j + 1] - changes[i] < window:
            j += 1
        if j - i + 1 > most:
            bad.append((changes[i], j - i + 1))
    return bad


def main():
    args = [a for a in sys.argv[1:]]
    window, most = 10, 2
    if '--window' in args:
        i = args.index('--window'); window = int(args[i + 1]); del args[i:i + 2]
    if '--most' in args:
        i = args.index('--most'); most = int(args[i + 1]); del args[i:i + 2]
    passes, data = read(args[0])
    if '--dump' in args:
        i = args.index('--dump')
        first, last = int(args[i + 1]), int(args[i + 2])
        for p in passes:
            if first <= p['no'] <= last:
                print('pass %d yaw %d flags %d pressure %d cuts %d (close %d) brushes cut %d/%d models %s | %s' % (
                    p['no'], p['yaw'] * 360 // 65536, p['flags'] & 3, p['flags'] >> 2, len(p['cut']),
                    sum(1 for c in p['cut'] if c >> 31), sum(1 for b in p['brushes'] if b & 0x8000), len(p['brushes']),
                    ' '.join('%d:%s%s/%d%s' % (m[0], 'epbxr'[m[3]] if m[3] < 5 else '?', m[1] if m[1] >= 0 else '-w'[-1 - m[1]], m[2], '*' if m[5] else '')
                             for m in p['models']),
                    ' '.join('%s %d' % kv for kv in p['figures'].items())))
        return 0
    print('%s: %d passes' % (args[0], len(passes)))
    if not passes:
        return 1
    # The watched surfaces, in the order first cut (as the log has them).
    order = []
    for p in passes:
        for c in p['cut']:
            s = c & 0x7FFFFFFF
            if s not in order:
                order.append(s)
    closeCuts = [(p['no'], [c & 0x7FFFFFFF for c in p['cut'] if c & 0x80000000]) for p in passes]
    closeCuts = [(n, s) for n, s in closeCuts if s]
    print('close zone left out: %d passes' % len(closeCuts))
    for n, s in closeCuts[:20]:
        print('  pass %d: surfaces %s' % (n, ' '.join(map(str, s[:12]))))
    cutTotal = sum(len(p['cut']) for p in passes)
    print('surfaces left out: %d in all, %d different; world cut short in %d passes, a brush in %d' % (
        cutTotal, len(order), sum(1 for p in passes if p['flags'] & 1), sum(1 for p in passes if p['flags'] & 2)))
    # Surfaces: drawn (mask bit), cut (in the list), else not seen.
    bad = 0
    for k, s in enumerate(order[:2048]):
        st = []
        for p in passes:
            cutNow = any((c & 0x7FFFFFFF) == s for c in p['cut'])
            drawn = k < p['watched'] and (p['mask'][k >> 5] >> (k & 31)) & 1
            st.append((p['no'], 'cut' if cutNow else ('drawn' if drawn else None)))
        f = flips(st, window, most)
        if f:
            bad += 1
            if bad <= 20:
                print('  surface %d flips: %s' % (s, ', '.join('%d changes from pass %d' % (c, n) for n, c in f[:4])))
    print('surfaces that flip: %d' % bad)
    # Brushes.
    ids = sorted({b & 0x7FFF for p in passes for b in p['brushes']})
    bad = 0
    for i in ids:
        st = []
        for p in passes:
            v = None
            for b in p['brushes']:
                if b & 0x7FFF == i:
                    v = 'cut' if b & 0x8000 else 'drawn'
            st.append((p['no'], v))
        f = flips(st, window, most)
        if f:
            bad += 1
            if bad <= 20:
                print('  brush %d flips: %s' % (i, ', '.join('%d changes from pass %d' % (c, n) for n, c in f[:4])))
    cutBrushes = sum(1 for p in passes for b in p['brushes'] if b & 0x8000)
    print('brushes: %d different, %d left out or cut short in all; that flip: %d' % (len(ids), cutBrushes, bad))
    # Models: level, and polygons counted.
    actors = sorted({m[0] for p in passes for m in p['models']})
    badLevel = badCount = badInOut = 0
    classes = ('enemy', 'person', 'pickup', 'body', 'prop')
    for a in actors:
        lv, pc, inout = [], [], []
        kind = levelsOf = None
        for p in passes:
            m = [x for x in p['models'] if x[0] == a]
            lv.append((p['no'], m[0][1] if m else None))
            pc.append((p['no'], m[0][2] if m and m[0][1] >= 0 else None))
            inout.append((p['no'], (m[0][1] >= 0) if m else None))
            if m:
                kind, levelsOf = m[0][3], m[0][4]
        f = flips(lv, window, most)
        g = flips(pc, window, most)
        h = flips(inout, window, most)
        levels = sorted({v for _, v in lv if v is not None})
        name = classes[kind] if kind is not None and kind < len(classes) else '?'
        if h:
            badInOut += 1
            print('  model %d (%s) goes in and out: %s' % (a, name, ', '.join(
                '%d changes from pass %d' % (c, n) for n, c in h[:4])))
        if f:
            badLevel += 1
            print('  model %d (%s, %s levels) level flips (levels %s): %s' % (a, name, levelsOf, levels, ', '.join(
                '%d changes from pass %d' % (c, n) for n, c in f[:4])))
        if g:
            badCount += 1
            if badCount <= 10:
                print('  model %d polygons counted change: %s' % (a, ', '.join(
                    '%d changes from pass %d' % (c, n) for n, c in g[:4])))
    print('models: %d seen; in and out: %d; level flips: %d; counted polygons that change more: %d' % (
        len(actors), badInOut, badLevel, badCount))
    if len(args) > 1:
        other, odata = read(args[1])
        if odata == data:
            print('second run: the same, byte for byte')
        else:
            first = next((i for i in range(min(len(passes), len(other))) if passes[i] != other[i]), None)
            print('second run: DIFFERENT (%d / %d passes; first apart at pass %s)' % (
                len(passes), len(other), passes[first]['no'] if first is not None else 'end'))
            same = sum(1 for a, b in zip(passes, other) if a['crc'] == b['crc'])
            print('  pictures the same in %d of %d passes' % (same, min(len(passes), len(other))))
    return 0


if __name__ == '__main__':
    sys.exit(main())
