#!/usr/bin/env python3
"""Cuts the recorded instruments in assets/instruments out of two free libraries (both CC0):
  git clone https://github.com/sgossner/VSCO-2-CE     (commit 52ceb82)
  git clone https://github.com/sgossner/VCSL          (commit 7f9e4b5)
  recorded_instruments.py <VSCO-2-CE> <VCSL> <output folder>
Every file is one key: cut to its attack, tuned to the key, 16 bit FLAC. No effects. Held sounds end in a loop
that starts LOOP seconds into the file and reaches to its end."""
import glob, os, re, subprocess, sys
import numpy as np
from scipy.ndimage import uniform_filter1d
from scipy.signal import resample

RATE, LOOP, FADE = 44100, 2.0, 0.6
PITCH = {n: i for i, n in enumerate('C C# D D# E F F# G G# A A# B'.split())}
V, Z = '{v}/Strings/', '{c}/Chordophones/Zithers/'
NAMED = r'_([A-G]#?)(-?\d)(?:_|\.)'
# name: files, lowest and highest key, keys between two files, longest file in seconds (0: loop), octave of the names, latest attack in seconds
SETS = {
    'Upright Piano':   (Z + 'Upright Piano, Knight/Sustains/Player_vl2_*.wav', 24, 100, 4, 8.0, 2, .010),
    'Harp':            (V + 'Harp/*.wav',                                      28, 101, 4, 6.0, 1, .010),
    'Harpsichord':     (Z + 'Harpsichord, English/Sustains/Normal/*.wav',      34,  88, 4, 6.0, 2, .010),
    'Tubular Bells':   ('{c}/Idiophones/Struck Idiophones/Tubular Bells 1/*_f*.wav', 58, 78, 3, 9.0, 2, .010),
    'Cello Section':   (V + 'Cello Section/susvib/*_v3_1.wav',                 36,  77, 4, 0,   2, .045),
    'Cello Short':     (V + 'Cello Section/spic/*_v2_RR1.wav',                 36,  77, 3, 2.0, 2, .014),
    'Viola Section':   (V + 'Viola Section/susvib/*_v1_1.wav',                 48,  86, 4, 0,   2, .045),
    'Violin Tremolo':  (V + 'Violin Section/Trem/*.wav',                    55,  86, 4, 0,   2, .045),
    'Double Bass Pizz':(V + 'Solo Contrabass/Pizz/*rr1.wav',                   28,  59, 3, 4.0, 2, .014),
    'Pipe Organ':      ('{v}/Keys/Organ/Quiet/*Man3*.wav',                     36,  96, 5, 0,   None, .045)}

def load(f):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', f, '-ac', '2', '-ar', str(RATE), '-f', 'f32le', '-'], capture_output=True, check=True).stdout
    return np.frombuffer(raw, 'f4').reshape(-1, 2).astype(float)

def hz(key): return 440 * 2 ** ((key - 69) / 12)

def find_key(y):
    """for files that do not say it: the strongest harmonic series"""
    m = y.mean(1); m = m[RATE // 2:RATE // 2 + RATE]; sp = np.abs(np.fft.rfft(m * np.hanning(len(m)), 1 << 18)); sp = np.log1p(200 * sp / sp.max())
    keys = np.arange(30, 100, .02)
    score = sum(sp[np.minimum(np.round(hz(keys) * h * (1 << 18) / RATE).astype(int), len(sp) - 1)] * .8 ** h for h in range(1, 9))
    return int(round(keys[score.argmax()]))

def cents(y, key):
    m = y.mean(1); on = np.argmax(np.abs(m) > .1 * np.abs(m).max()); m = m[on + 2000:on + 2000 + int(1.5 * RATE)]; size = 1 << 19
    sp = np.abs(np.fft.rfft(m * np.hanning(len(m)), size)) ** 2; off, weight = [], []
    for h in range(1, 5):
        a, b = (int(hz(key) * h * s * size / RATE) for s in (.96, 1.04)); w = sp[a:b]; k = a + np.arange(len(w)); q = w > w.max() * .25
        off.append(1200 * np.log2((k[q] * w[q]).sum() / w[q].sum() * RATE / size / (hz(key) * h))); weight.append(w.max())
    return float(np.dot(off, weight) / np.sum(weight))

def envelope(y): return np.sqrt(np.maximum(0, uniform_filter1d((y ** 2).mean(1), 220)))

def cut(y, latest):
    """from just before it speaks, or later where a bow takes its time"""
    e = envelope(y); first = int(np.argmax(e > .02 * e.max())); half = first + int(np.argmax(e[first:] > .55 * e[first:first + int(.8 * RATE)].max()))
    start = max(0, first - 40, half - int(latest * RATE)); fade = min(int(.004 * RATE) if start > first else 30, half - start) if half > start else 1
    y = y[start:].copy(); y[:fade] *= np.linspace(0, 1, fade)[:, None]; return y

def make_loop(y):
    s, f = int(LOOP * RATE), int(FADE * RATE); head = y[s - f:s].mean(1); best = (-2, 0)
    for e in range(int(4.0 * RATE), min(len(y) - int(.3 * RATE), int(5.6 * RATE)), 7):
        t = y[e - f:e].mean(1); r = np.dot(head[::3], t[::3]) / np.sqrt(np.dot(head[::3], head[::3]) * np.dot(t[::3], t[::3])); best = max(best, (r, e))
    r, e = best; t = np.linspace(0, 1, f); up, down = np.sin(t * np.pi / 2) ** 2, np.cos(t * np.pi / 2) ** 2
    norm = 1 / np.sqrt(up ** 2 + down ** 2 + 2 * up * down * max(0, r)); a, b = y[s - f:s], y[e - f:e]
    level = np.sqrt((b ** 2).mean() / (a ** 2).mean()); ramp = 1 + (level - 1) * down      # and the loudness meets as well
    y = y[:e].copy(); y[e - f:] = ((a * up[:, None] * ramp[:, None]) + b * down[:, None]) * norm[:, None]; return y, r

def main(v, c, out):
    os.makedirs(out, exist_ok=True); rng = np.random.default_rng(1); total = 0
    for name, (files, low, high, step, longest, octave, latest) in SETS.items():
        by_key = {}
        for f in sorted(glob.glob(files.format(v=v, c=c)), reverse='Trem' in files):     # the louder take first
            m = re.search(NAMED, os.path.basename(f)); key = PITCH[m[1]] + 12 * (int(m[2]) + octave) if octave is not None and m else find_key(load(f))
            if low <= key <= high: by_key.setdefault(key, f)
        keys = sorted(by_key); chosen = [keys[0]]
        while chosen[-1] != keys[-1]: chosen.append(max([k for k in keys if chosen[-1] < k <= chosen[-1] + step] or [min(k for k in keys if k > chosen[-1])]))
        zones, notes = [], []
        for key in chosen:
            y = load(by_key[key]); off = cents(y, key); y = y[:int(14 * RATE)]
            whole, turn = y, off
            for _ in range(3):              # sharp becomes longer, so lower
                y = resample(whole, int(round(len(whole) * 2 ** (turn / 1200))))
                turn += cents(y, key)
            y = cut(y, latest)
            if longest: y = y[:int(longest * RATE)]; n = min(len(y), int(RATE * min(1.5, longest / 3))); y[-n:] *= (np.cos(np.linspace(0, np.pi, n)) * .5 + .5)[:, None]; r = None
            else: y, r = make_loop(y)
            zones.append(y); notes.append((key, round(off), round(cents(y, key), 1), None if r is None else round(float(r), 2)))
        # neighbours equally loud: most of the way to a straight line over the keys
        loud = np.array([20 * np.log10(np.sqrt((y[:int(.8 * RATE)] ** 2).mean())) for y in zones]); line = np.polyval(np.polyfit(chosen, loud, 1), chosen)
        zones = [y * 10 ** (.95 * (t - l) / 20) for y, l, t in zip(zones, loud, line)]; top = max(np.abs(y).max() for y in zones); size = 0
        for key, y in zip(chosen, zones):
            pcm = np.clip(np.round(y * .75 / top * 32767 + rng.random(y.shape) - rng.random(y.shape)), -32768, 32767).astype('<i2')
            path = f'{out}/{name} {key}.flac'
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 's16le', '-ar', str(RATE), '-ac', '2', '-i', '-', '-map_metadata', '-1', '-fflags', '+bitexact', '-flags:a', '+bitexact', '-compression_level', '12', path], input=pcm.tobytes(), check=True)
            size += os.path.getsize(path)
        total += size; print(f'{name:17}{len(chosen):3} keys {size / 1e6:5.1f} MB  key, cents before, after, loop: {notes}')
    print(f'{total / 1e6:.1f} MB')

if __name__ == '__main__': main(*sys.argv[1:4])
