#!/usr/bin/env python3
"""Generate synthetic singing test signals with known pitch for the tuning-engine tests.

Each signal is a band-limited glottal-like source (additive, spectral tilt) shaped by
time-varying vowel formants, with off-key notes, onset scoops, vibrato, jitter, consonant
noise and silences. Ground truth f0 (Hz, 0 = unvoiced) is written next to each WAV.
"""
import json
import os
import sys

import numpy as np
try:
    import scipy.signal as sps
    import soundfile as sf
except ImportError:
    import portable as sps, portable as sf

FS = 48000
VOWELS = {  # F1..F4 (Hz) and bandwidths
    "a": ([730, 1090, 2440, 3400], [90, 110, 160, 250]),
    "e": ([530, 1840, 2480, 3500], [70, 100, 160, 250]),
    "i": ([300, 2290, 3010, 3600], [50, 100, 180, 250]),
    "o": ([570, 840, 2410, 3400], [80, 90, 160, 250]),
    "u": ([320, 870, 2240, 3400], [60, 90, 160, 250]),
}


def midi_to_hz(m):
    return 440.0 * 2.0 ** ((np.asarray(m) - 69.0) / 12.0)


def glottal_source(f0, fs=FS, tilt=1.35, seed=0):
    rng = np.random.default_rng(seed)
    f0 = np.maximum(f0, 1.0)
    jitter = 1.0 + 0.004 * sps.lfilter([0.02], [1, -0.98], rng.standard_normal(len(f0)))
    inst = f0 * jitter
    phase = 2 * np.pi * np.cumsum(inst) / fs
    out = np.zeros(len(f0))
    kmax = int(0.45 * fs / max(40.0, inst.min()))
    for k in range(1, kmax + 1):
        fk = k * inst
        taper = np.clip((0.45 * fs - fk) / (0.05 * fs), 0.0, 1.0)
        if not taper.any():
            break
        out += taper * np.sin(k * phase) / k ** tilt
    return out


def formant_filter(x, vowel, fs=FS):
    freqs, bws = VOWELS[vowel]
    y = x.copy()
    for f, bw in zip(freqs, bws):
        r = np.exp(-np.pi * bw / fs)
        theta = 2 * np.pi * f / fs
        a = [1.0, -2 * r * np.cos(theta), r * r]
        b = [1.0 - r]
        y = sps.lfilter(b, a, y)
    return y


def build(notes, fs=FS, seed=1, base_gain=0.25):
    """notes: list of dict(midi, dur, cents, vowel, scoop, vib, gap, consonant)."""
    rng = np.random.default_rng(seed)
    total = int(sum(n["dur"] + n.get("gap", 0.0) for n in notes) * fs) + fs // 2
    f0 = np.zeros(total)
    amp = np.zeros(total)
    vowel_w = {v: np.zeros(total) for v in VOWELS}
    noise = np.zeros(total)
    pos = int(0.25 * fs)
    for n in notes:
        gap = int(n.get("gap", 0.0) * fs)
        if n.get("consonant") and gap > 0:
            seg = rng.standard_normal(gap)
            kind = n["consonant"]
            if kind == "s":
                seg = sps.lfilter(*sps.butter(4, 4000 / (fs / 2), "high"), seg) * 0.08
            elif kind == "h":
                seg = sps.lfilter(*sps.butter(2, 2500 / (fs / 2), "low"), seg) * 0.03
            else:  # plosive burst
                env = np.exp(-np.arange(gap) / (0.008 * fs))
                seg = seg * env * 0.12
            fade = np.minimum(1, np.minimum(np.arange(gap), gap - np.arange(gap)) / (0.004 * fs))
            noise[pos:pos + gap] += seg * fade
        pos += gap
        dur = int(n["dur"] * fs)
        t = np.arange(dur) / fs
        target = n["midi"] + n.get("cents", 0.0) / 100.0
        m = np.full(dur, target)
        scoop = n.get("scoop", 0.0)
        if scoop:
            m += (scoop / 100.0) * np.exp(-t / 0.035)
        vib = n.get("vib", 0.0)
        if vib:
            onset = np.clip((t - 0.25) / 0.2, 0, 1)
            m += onset * (vib / 100.0) * np.sin(2 * np.pi * 5.5 * t)
        f0[pos:pos + dur] = midi_to_hz(m)
        env = np.minimum(1, t / 0.015) * np.minimum(1, (n["dur"] - t) / 0.04)
        amp[pos:pos + dur] = np.clip(env, 0, 1) * n.get("level", 1.0)
        vowel_w[n.get("vowel", "a")][pos:pos + dur] = 1.0
        pos += dur
    # Smooth vowel weights so formants glide between notes.
    win = np.hanning(int(0.03 * fs))
    win /= win.sum()
    for v in vowel_w:
        vowel_w[v] = np.convolve(vowel_w[v], win, mode="same")
    # Continue f0 through gaps for the source phase (gated by amp anyway).
    voiced = f0 > 0
    idx = np.where(voiced)[0]
    f0_filled = np.interp(np.arange(total), idx, f0[idx]) if len(idx) else np.full(total, 150.0)
    src = glottal_source(f0_filled, fs, seed=seed)
    src *= np.convolve(amp, win, mode="same")
    aspiration = sps.lfilter(*sps.butter(2, [1500 / (fs / 2), 6000 / (fs / 2)], "band"), rng.standard_normal(total)) * 0.01 * amp
    y = np.zeros(total)
    norm = np.zeros(total) + 1e-9
    for v, w in vowel_w.items():
        if w.max() > 0:
            y += w * formant_filter(src + aspiration, v, fs)
            norm += w
    y = y / np.maximum(norm, 1.0)
    y = y / (np.max(np.abs(y)) + 1e-12) * base_gain + noise
    gt = np.where(amp > 0.05, f0, 0.0)
    return y.astype(np.float32), gt


def save(name, y, gt, outdir):
    sf.write(os.path.join(outdir, name + ".wav"), y, FS, subtype="FLOAT")
    hop = int(0.005 * FS)
    gt_frames = gt[::hop]
    with open(os.path.join(outdir, name + ".f0.json"), "w") as f:
        json.dump({"hop": hop, "fs": FS, "f0": [round(float(v), 3) for v in gt_frames]}, f)


def main():
    outdir = sys.argv[1] if len(sys.argv) > 1 else "renders/signals"
    os.makedirs(outdir, exist_ok=True)
    # A natural minor melody, sung off-key with scoops, vibrato and consonants.
    mel = [57, 60, 62, 64, 62, 60, 59, 57, 64, 65, 64, 62, 60, 59, 60, 57]
    rng = np.random.default_rng(7)
    notes = []
    for i, m in enumerate(mel):
        notes.append(dict(midi=m, dur=float(rng.choice([0.22, 0.32, 0.45, 0.9])), cents=float(rng.uniform(-45, 45)),
                          vowel="aeiou"[i % 5], scoop=float(rng.choice([0, -80, -50, 60])), vib=35.0 if i % 4 == 3 else 0.0,
                          gap=float(rng.choice([0.0, 0.0, 0.06, 0.12])), consonant=str(rng.choice(["s", "t", "h"]))))
    y, gt = build(notes, seed=3)
    save("sing_offkey", y, gt, outdir)

    # Low male register (Yeat-style low melody) around 95-150 Hz.
    low = [43, 45, 47, 48, 47, 45, 43, 50, 48, 47]
    notes = [dict(midi=m, dur=0.35 + 0.15 * (i % 3), cents=float(rng.uniform(-40, 40)), vowel="aou"[i % 3],
                  scoop=-60.0 if i % 2 else 0.0, gap=0.05 if i % 3 == 0 else 0.0, consonant="t") for i, m in enumerate(low)]
    y, gt = build(notes, seed=5)
    save("low_voice", y, gt, outdir)

    # Steady vowel 30 cents sharp of A3 (two seconds), for exact-pitch and loudness checks.
    y, gt = build([dict(midi=57, dur=2.0, cents=30.0, vowel="a")], seed=9)
    save("steady_a3_sharp", y, gt, outdir)

    # Slow glide A2 -> A4 for transition checks (staircase expected with hard tune).
    dur = 4.0
    t = np.arange(int(dur * FS)) / FS
    m = 45 + 24 * t / dur
    f0 = np.zeros(int((dur + 0.5) * FS))
    f0[int(0.25 * FS):int(0.25 * FS) + len(t)] = midi_to_hz(m)
    idx = np.where(f0 > 0)[0]
    f0f = np.interp(np.arange(len(f0)), idx, f0[idx])
    src = glottal_source(f0f, seed=11)
    amp = (f0 > 0).astype(float)
    amp = np.convolve(amp, np.hanning(int(0.02 * FS)) / np.hanning(int(0.02 * FS)).sum(), mode="same")
    y = formant_filter(src * amp, "a")
    y = (y / np.max(np.abs(y)) * 0.25).astype(np.float32)
    save("glide", y, f0, outdir)
    print("signals written to", outdir)


if __name__ == "__main__":
    main()
