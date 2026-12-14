#!/usr/bin/env python3
"""Measure the rooms of a recording made by tools/ref/rooms.sh (the real
game) or tools/ref/roomrender (the port's rooms, the same layout): one short
sound played in room 0, 1, ... 28 and then 0 again, GAP seconds apart (or
the rooms --rooms gives, as rooms.sh's ROOMS: the first is 0, the dry take).

  roomfit.py <rooms.raw|.wav> <sound.wav> [--rate N] [--at N] [--rooms "0 5 0"] [--out table.txt]

A .raw is 16-bit stereo at --rate (or, if none is given, the rate that fits
the sound best); a .wav says its own. Either is measured at the sound's own
rate (--at another): an energy summed over a response's samples grows with
the rate where the sound has nothing, so takes at different rates -- the
game's 22050 Hz, the port's 47605 -- only compare at one (2026-12-14: the
port's rooms seemed 2 dB quieter than the game's; at one rate, the same).
For each room, against room 0's take (the dry sound):

the room's impulse response (the take divided by the dry one) gives:

  lag    the left side behind the right (ms): its response's strongest early
  gain   the direct sound's loudness (its response's first 1.5 ms, summed)
  sharp  ... its sharpness: the head's biggest tap over its sum (1: as it is;
         less: a lowpass)
  wet    the energy of what the room adds (the response after 1.5 ms), dB
  t99%   ms until 99% of that energy is in (how long the room rings)
  tail   that part's brightness (spectral centroid, Hz)
  wander how much the dry part's loudness wanders (weirdo 1), dB
  peaks  the three strongest returns: delay (ms) and gain
"""
import sys

import numpy as np
from scipy import signal
from scipy.io import wavfile


def load(path, rate):
    if path.endswith('.wav'):
        rate, data = wavfile.read(path)
        data = data.astype(np.float64)
        if data.ndim == 1:
            data = np.stack([data, data], axis=1)
        return rate, data
    raw = np.fromfile(path, dtype='<i2').astype(np.float64)
    return rate, raw[: len(raw) // 2 * 2].reshape(-1, 2)


def sound_at(path, rate):
    r, s = wavfile.read(path)
    s = s.astype(np.float64)
    if s.dtype.kind == 'u' or s.max() <= 255 and s.min() >= 0:
        s = (s - 128.0) * 256.0
    if s.ndim > 1:
        s = s.mean(axis=1)
    if r != rate:
        s = signal.resample_poly(s, rate, r)
    return s


def onsets(mono, tmpl, rate, gap):
    """Where the sound starts each time: the matched filter's peaks, at least
    most of a gap apart, strongest first then in order."""
    c = signal.fftconvolve(mono, tmpl[::-1], mode='valid')
    c = np.abs(c)
    peaks, _ = signal.find_peaks(c, distance=int(gap * rate * 0.6), height=c.max() * 0.15)
    return peaks


def guess_rate(raw_path, sound_path):
    raw = np.fromfile(raw_path, dtype='<i2').astype(np.float64)
    mono = raw[: len(raw) // 2 * 2].reshape(-1, 2).mean(axis=1)
    best = None
    for rate in (11025, 22050, 44100, 48000):
        tmpl = sound_at(sound_path, rate)
        n = min(len(mono), rate * 12)
        c = signal.fftconvolve(mono[:n], tmpl[::-1], mode='valid')
        score = np.abs(c).max() / (np.linalg.norm(tmpl) * np.sqrt(np.convolve(mono[:n] ** 2, np.ones(len(tmpl)), 'valid').max()) + 1e-9)
        if best is None or score > best[0]:
            best = (score, rate)
    return best[1]


def centroid(x, rate):
    if len(x) < 64 or np.sum(x * x) == 0:
        return 0.0
    f, p = signal.welch(x, rate, nperseg=min(1024, len(x)))
    return float(np.sum(f * p) / (np.sum(p) + 1e-12))


def response(seg, dry, n):
    """The room's impulse response, one side: what turns the dry take into
    this one (the two divided, gently where the sound has little)."""
    D = np.fft.rfft(dry, n)
    S = np.fft.rfft(seg, n)
    p = np.abs(D) ** 2
    return np.fft.irfft(S * np.conj(D) / (p + 1e-3 * p.max()), n)


def measure(seg, dry, rate, snd_len):
    out = {}
    n = 1 << int(np.ceil(np.log2(len(seg) + len(dry))))
    hr = response(seg[:, 1], dry[:, 1], n)
    hl = response(seg[:, 0], dry[:, 1], n)
    ms = lambda k: 1000.0 * k / rate
    head = int(0.0015 * rate)
    # The left side late: where its response is strongest early on.
    early = int(0.11 * rate)
    out['lag'] = ms(int(np.argmax(np.abs(hl[:early]))))
    # The direct sound: its loudness (the head of the response, summed: a
    # lowpass keeps it whole at the bottom) and its brightness (the energy of
    # the head over its sum squared: 1 for a sound as it is, less dulled).
    hd = np.concatenate([hr[-int(0.001 * rate):], hr[:head]])
    out['gain'] = float(hd.sum())
    out['sharp'] = float(np.abs(hd).max() / (abs(hd.sum()) + 1e-9))
    # What the room adds: the response after the head.
    tail = hr[head: int(2.5 * rate)]
    e = tail ** 2
    total = e.sum()
    out['wet'] = 10 * np.log10(total + 1e-12)
    if total < 1e-6:
        out['t20'] = out['dull'] = 0.0
        out['peaks'] = []
    else:
        sch = np.cumsum(e[::-1])[::-1] / total
        below = np.nonzero(sch < 0.01)[0]
        out['t20'] = ms(head + (below[0] if len(below) else len(e)))
        f = np.fft.rfftfreq(len(tail), 1.0 / rate)
        P = np.abs(np.fft.rfft(tail)) ** 2
        band = (f >= 100) & (f <= 10000) # (what both a 22 kHz game and the port have)
        out['dull'] = float(np.sum(f[band] * P[band]) / (np.sum(P[band]) + 1e-12))
        pk, _ = signal.find_peaks(np.abs(tail[: int(0.45 * rate)]), distance=max(1, int(0.004 * rate)))
        top = pk[np.argsort(np.abs(tail[pk]))[::-1][:3]] if len(pk) else []
        # (Each return summed over a millisecond each side: what it adds,
        # however a lower rate or a dulling has spread it.)
        w = max(1, int(0.001 * rate))
        out['peaks'] = [(ms(head + p), float(tail[max(0, p - w): p + w + 1].sum())) for p in sorted(top)]
    # Loudness wandering (weirdo 1): the take against the dry one 10 ms at a
    # time, over the sound.
    k = max(1, int(0.01 * rate))
    a = np.sqrt(np.convolve(seg[:snd_len, 1] ** 2, np.ones(k), 'valid')[::k] + 1)
    b = np.sqrt(np.convolve(dry[:snd_len, 1] ** 2, np.ones(k), 'valid')[::k] + 1)
    sel = b > b.max() * 0.1
    ratio = 20 * np.log10(a[sel] / b[sel])
    out['wander'] = float(ratio.std()) if len(ratio) > 2 else 0.0
    return out


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    path, snd = argv[1], argv[2]
    rate, outp, at = None, None, None
    rooms = list(range(29)) + [0]
    rest = argv[3:]
    while rest:
        if rest[0] == '--rate':
            rate, rest = int(rest[1]), rest[2:]
        elif rest[0] == '--at':
            at, rest = int(rest[1]), rest[2:]
        elif rest[0] == '--rooms':
            rooms, rest = [int(x) for x in rest[1].split()], rest[2:]
        elif rest[0] == '--out':
            outp, rest = rest[1], rest[2:]
        else:
            print('roomfit: what is %s?' % rest[0])
            return 2
    if rate is None and path.endswith('.raw'):
        rate = guess_rate(path, snd)
    rate, data = load(path, rate)
    at = at or int(wavfile.read(snd)[0])
    if at != rate:
        g = np.gcd(int(at), int(rate))
        data = signal.resample_poly(data, at // g, rate // g, axis=0)
        rate = at
    tmpl = sound_at(snd, rate)
    # (Found on the right, which a room never makes late.)
    found = onsets(data[:, 1], tmpl, rate, 4.0)
    found = found - int(0.01 * rate)
    lines = ['# %s: %d Hz, %d sounds found (%d expected)' % (path, rate, len(found), len(rooms))]
    if len(found) < len(rooms):
        print('\n'.join(lines))
        print('roomfit: not every room was found')
        return 1
    found = found[:len(rooms)]
    span = int(np.min(np.diff(found)) * 0.95)
    segs = [data[o: o + span] for o in found]
    dry = segs[0]
    # (By their spectra's size: a take moved to another rate lands a part of
    # a sample from where the last did, which changes every sample.)
    first, again = np.abs(np.fft.rfft(dry[:len(tmpl), 1])), np.abs(np.fft.rfft(segs[-1][:len(tmpl), 1]))
    lines.append('# room 0 again against room 0: %s' % (
        'the same' if np.linalg.norm(again - first) < 0.02 * np.linalg.norm(first) else 'NOT the same'))
    lines.append('room   lag   gain sharp  wet dB   t99%  tail Hz wander  peaks (ms gain)')
    pre = int(0.01 * rate)
    base = None
    for at, room in enumerate(rooms[:-1]):
        m = measure(segs[at][pre:], dry[pre:], rate, len(tmpl))
        # (Gains against room 0's: what the division itself loses goes.)
        base = m['gain'] if base is None else base
        m['gain'] /= base
        m['peaks'] = [(t, g / base) for t, g in m['peaks']]
        peaks = '  '.join('%6.1f %6.3f' % p for p in m['peaks'])
        lines.append('%4d %5.1f %6.3f %5.2f %7.1f %6.0f %8.0f %6.2f  %s' % (
            room, m['lag'], m['gain'], m['sharp'], m['wet'], m['t20'], m['dull'], m['wander'], peaks))
    text = '\n'.join(lines)
    print(text)
    if outp:
        with open(outp, 'w') as f:
            f.write(text + '\n')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
