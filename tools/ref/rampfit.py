#!/usr/bin/env python3
"""rampfit.py <take.raw|.wav> <sound.wav> [--rate N] [--from S] [--to S]
              [--step S] [--marks blip.wav] [--words a.wav,b.wav,...]

How a sound changes as it plays in a take (tools/ref/ramps.sh's, or the
port's EMU_AUDIO): its loudness and its pitch, every --step seconds (0.05).

- Loudness: the take's RMS over the step, in dB under the loudest step of
  the stretch, and as a percentage of it (the game's volumes are linear).
- Pitch: how much faster than recorded the sound is played, in percent --
  the shift, along a log-frequency axis, that best lays the step's spectrum
  over the sound's own (both ways in 1/96 octave, the best of them refined
  between bins). It needs a sound with a shape to its spectrum: a drone.
- --marks: where a short sound (a blip) starts in the take, by normalised
  correlation, printed as times: what each rig is timed from.
- --words: where each of these words starts and how long it is heard in the
  take, by correlation (at any pitch of 70-160%: the best), against how long
  the word is: what a line's squeezed words come to.

A .raw is 16-bit stereo at --rate (22050, the game's). Times are of the
take's samples (the game's sound is about 5% slow against the clock).
"""
import argparse
import sys

import numpy as np
from scipy import signal
from scipy.io import wavfile


def load(path, rate):
    if path.endswith('.wav'):
        r, data = wavfile.read(path)
        data = data.astype(np.float64)
        if data.ndim > 1:
            data = data.mean(axis=1)
        return r, data
    raw = np.fromfile(path, dtype='<i2').astype(np.float64)
    raw = raw[: len(raw) // 2 * 2].reshape(-1, 2)
    return rate, raw.mean(axis=1)


def sound_at(path, rate):
    r, data = wavfile.read(path)
    data = data.astype(np.float64)
    if data.ndim > 1:
        data = data.mean(axis=1)
    if data.dtype == np.uint8 or np.max(data) > 255 and np.min(data) >= 0:
        pass
    if np.min(data) >= 0:  # (8-bit: unsigned)
        data = data - 128.0
    if r != rate:
        data = signal.resample_poly(data, rate, r)
    return data


BINS = 96  # per octave
LO, HI = 80.0, 4000.0


def log_spectrum(x, rate, n=8192):
    w = np.zeros(n)
    m = min(len(x), n)
    w[:m] = x[:m] * np.hanning(m)
    mag = np.abs(np.fft.rfft(w))
    f = np.fft.rfftfreq(n, 1.0 / rate)
    grid = LO * 2.0 ** (np.arange(int(np.log2(HI / LO) * BINS)) / BINS)
    s = np.interp(grid, f, mag)
    s = np.log(s + 1e-3)
    return s - s.mean()


def pitch_of(seg, ref, rate, lo=-1.5, hi=1.5):
    s = log_spectrum(seg, rate)
    best, at, scores = -2.0, 0, {}
    for k in range(int(lo * BINS), int(hi * BINS) + 1):
        a = s[max(0, k):len(s) + min(0, k)]
        b = ref[max(0, -k):len(ref) - max(0, k)]
        if len(a) < BINS:
            continue
        c = float(np.dot(a - a.mean(), b - b.mean()) / (np.linalg.norm(a - a.mean()) * np.linalg.norm(b - b.mean()) + 1e-9))
        scores[k] = c
        if c > best:
            best, at = c, k
    k = float(at)
    if at - 1 in scores and at + 1 in scores:
        y0, y1, y2 = scores[at - 1], scores[at], scores[at + 1]
        d = y0 - 2 * y1 + y2
        if d != 0:
            k += 0.5 * (y0 - y2) / d
    return 100.0 * 2.0 ** (k / BINS), best


def marks(mono, tmpl, rate):
    c = signal.correlate(mono, tmpl, mode='valid', method='fft')
    e = np.sqrt(np.convolve(mono * mono, np.ones(len(tmpl)), mode='valid')) * np.linalg.norm(tmpl)
    c = c / (e + 1e-2 * e.max() + 1e-9)  # (silence: no mark, not noise over nothing)
    peaks, _ = signal.find_peaks(c, distance=int(rate * 0.5), height=0.5)
    return [(p / rate, c[p]) for p in peaks]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('take')
    ap.add_argument('sound')
    ap.add_argument('--rate', type=int, default=22050)
    ap.add_argument('--from', dest='start', type=float, default=0.0)
    ap.add_argument('--to', type=float, default=None)
    ap.add_argument('--step', type=float, default=0.05)
    ap.add_argument('--marks')
    ap.add_argument('--words')
    a = ap.parse_args()
    rate, mono = load(a.take, a.rate)
    if a.marks:
        for t, c in marks(mono, sound_at(a.marks, rate), rate):
            print('mark %.3f (%.2f)' % (t, c))
        return
    end = len(mono) / rate if a.to is None else a.to
    if a.words:
        stretch = mono[int(a.start * rate):int(end * rate)]
        for word in a.words.split(','):
            w = sound_at(word, rate)
            best = (0.0, 0, 100)
            for pitch in range(70, 161, 5):
                v = signal.resample_poly(w, 100, pitch) if pitch != 100 else w
                if len(v) >= len(stretch):
                    continue
                c = signal.correlate(stretch, v, mode='valid', method='fft')
                e = np.sqrt(np.convolve(stretch * stretch, np.ones(len(v)), mode='valid')) * np.linalg.norm(v)
                c = c / (e + 1e-2 * e.max() + 1e-9)
                p = int(np.argmax(c))
                if c[p] > best[0]:
                    best = (float(c[p]), p, pitch)
            c, p, pitch = best
            # How long it is heard: from where it was found to where the
            # take falls 30 dB under the word's loudest 10 ms.
            seg = stretch[p:p + int(len(w) * 2)]
            n = int(rate * 0.01)
            env = np.array([np.sqrt(np.mean(seg[i:i + n] ** 2)) for i in range(0, len(seg) - n, n)])
            loud = env.max() if len(env) else 1.0
            heard = len(env)
            for i in range(len(env) - 1, -1, -1):
                if env[i] > loud * 10 ** (-30 / 20):
                    heard = i + 1
                    break
            print('word %-28s at %.3f c=%.2f pitch~%d%% length %.3f s heard %.3f s (%.0f%%)' % (
                word.split('/')[-1], a.start + p / rate, c, pitch, len(w) / rate, heard * 0.01,
                100.0 * heard * 0.01 / (len(w) / rate)))
        return
    ref = log_spectrum(sound_at(a.sound, rate), rate, n=1 << 16)
    n = int(a.step * rate)
    rows = []
    for i in range(int(a.start * rate), int(end * rate) - n, n):
        seg = mono[i:i + max(n, 2048)]
        rms = float(np.sqrt(np.mean(seg[:n] ** 2)))
        p, c = pitch_of(seg, ref, rate)
        rows.append((i / rate, rms, p, c))
    loud = max(r[1] for r in rows) or 1.0
    print('# time     dB   vol%   pitch%  fit')
    for t, rms, p, c in rows:
        db = 20 * np.log10(rms / loud + 1e-9)
        print('%7.2f %6.1f %6.1f %7.1f %5.2f' % (t, db, 100 * rms / loud, p if rms > loud * 0.03 else float('nan'), c))


if __name__ == '__main__':
    sys.exit(main())
