#!/usr/bin/env python3
"""Synthetic beats with known keys for the key-detector test (pads + bass + hats + kick)."""
import sys, os
import numpy as np
try:
    import soundfile as sf
except ImportError:
    import portable as sf
FS = 48000
def saw(f, n, fs=FS):
    t = np.arange(n) / fs
    out = np.zeros(n)
    for k in range(1, int(0.45 * fs / f)):
        out += np.sin(2 * np.pi * k * f * t) / k
    return out
def beat(chords, bass, bpm=140, bars=8, detune_cents=0.0, seed=0):
    rng = np.random.default_rng(seed)
    beat_len = 60 / bpm; bar = int(4 * beat_len * FS)
    y = np.zeros(bar * bars)
    for b in range(bars):
        ch = chords[b % len(chords)]; bn = bass[b % len(bass)]
        seg = slice(b * bar, (b + 1) * bar)
        env = np.minimum(1, np.arange(bar) / 2000) * np.exp(-np.arange(bar) / (bar * 1.5))
        for m in ch:
            y[seg] += 0.12 * saw(440 * 2 ** ((m - 69 + detune_cents / 100) / 12), bar) * env
        y[seg] += 0.35 * np.sin(2 * np.pi * 440 * 2 ** ((bn - 69 + detune_cents / 100) / 12) * np.arange(bar) / FS) * env
        for q in range(8):  # hats
            s = b * bar + int(q * bar / 8); n = 2000
            y[s:s + n] += 0.05 * rng.standard_normal(n) * np.exp(-np.arange(n) / 300)
        for q in (0, 2.5):  # kick
            s = b * bar + int(q * bar / 4); n = 6000; t = np.arange(n) / FS
            y[s:s + n] += 0.6 * np.sin(2 * np.pi * (50 + 100 * np.exp(-t * 30)) * t) * np.exp(-t * 8)
    return (y / np.max(np.abs(y)) * 0.8).astype(np.float32)
out = sys.argv[1] if len(sys.argv) > 1 else "renders/beats"
os.makedirs(out, exist_ok=True)
# C# minor: C#m - A - E - B   (MIDI: C#4=61)
sf.write(f"{out}/csharp_minor.wav", beat([[61, 64, 68], [57, 61, 64], [64, 68, 71], [59, 63, 66]], [37, 33, 40, 35]), FS)
# F major: F - C - Dm - Bb
sf.write(f"{out}/f_major.wav", beat([[65, 69, 72], [60, 64, 67], [62, 65, 69], [58, 62, 65]], [41, 36, 38, 34], seed=1), FS)
# A minor detuned +30 cents: Am - F - G - Em
sf.write(f"{out}/a_minor_detuned.wav", beat([[57, 60, 64], [53, 57, 60], [55, 59, 62], [52, 55, 59]], [45, 41, 43, 40], detune_cents=30, seed=2), FS)
# G# minor dark: G#m - E - D#m (phrygian-ish trap loop)
sf.write(f"{out}/gsharp_minor.wav", beat([[56, 59, 63], [52, 56, 59], [51, 54, 58], [56, 59, 63]], [44, 40, 39, 44], seed=3), FS)
print("ok")
