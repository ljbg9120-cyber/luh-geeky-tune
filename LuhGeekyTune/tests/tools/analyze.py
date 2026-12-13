#!/usr/bin/env python3
"""Objective checks for rendered tuning-engine output.

usage:
  analyze.py points <out.wav> <points.csv>
  analyze.py pitch  <out.wav> <key> <scale> [--plot out.png] [--gt in.f0.json] [--in in.wav]
  analyze.py null   <in.wav> <out.wav>
  analyze.py clicks <in.wav> <out.wav>

pitch : estimates output f0 with librosa.pyin and reports deviation (cents) from the nearest
        allowed note on stable voiced frames (frames within 25 ms of a note change excluded).
null  : identity test (Amount 0): residual of output vs input, in dB relative to input.
clicks: counts sample-level discontinuities (high-passed second difference spikes) in the
        output that are not present in the input.
"""
import json
import sys

import numpy as np
try:
    import soundfile as sf
except ImportError:
    import portable as sf

NOTE = {n: i for i, n in enumerate(["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"])}
SCALES = {
    "chromatic": list(range(12)), "major": [0, 2, 4, 5, 7, 9, 11], "minor": [0, 2, 3, 5, 7, 8, 10],
    "minorpentatonic": [0, 3, 5, 7, 10], "majorpentatonic": [0, 2, 4, 7, 9],
}


def load(path):
    y, fs = sf.read(path, dtype="float32", always_2d=True)
    return y.mean(axis=1), fs


def allowed_notes(key, scale):
    root = NOTE[key]
    pcs = {(root + s) % 12 for s in SCALES[scale]}
    return np.array([n for n in range(24, 108) if n % 12 in pcs])


def pitch(args):
    import librosa
    out, fs0 = load(args[0])
    out = librosa.resample(out, orig_sr=fs0, target_sr=16000)
    fs = 16000
    key, scale = args[1], args[2].lower()
    notes = allowed_notes(key, scale)
    f0, vflag, vprob = librosa.pyin(out, fmin=60, fmax=900, sr=fs, frame_length=1024, hop_length=80,
                                    resolution=0.05, max_transition_rate=200.0)
    midi = 69 + 12 * np.log2(np.where(vflag, f0, np.nan) / 440.0)
    nearest = notes[np.argmin(np.abs(midi[:, None] - notes[None, :]), axis=1)] if np.isfinite(midi).any() else None
    dev = (midi - nearest) * 100.0
    # exclude frames near note changes (+-25 ms) and low-confidence frames
    nn = np.where(np.isfinite(midi), nearest, -1)
    change = np.zeros_like(nn, dtype=bool)
    idx = np.where(np.diff(nn) != 0)[0]
    guard = int(0.025 * fs / 80) + 1
    for i in idx:
        change[max(0, i - guard): i + guard + 1] = True
    stable = np.isfinite(dev) & ~change & (vprob > 0.6)
    d = np.abs(dev[stable])
    res = {"frames": int(stable.sum()), "median_abs_cents": float(np.median(d)) if len(d) else None,
           "p90_abs_cents": float(np.percentile(d, 90)) if len(d) else None,
           "within_10c": float(np.mean(d < 10)) if len(d) else None,
           "within_20c": float(np.mean(d < 20)) if len(d) else None}
    print(json.dumps(res))
    if "--plot" in args:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        png = args[args.index("--plot") + 1]
        t = np.arange(len(midi)) * 80 / fs
        fig, ax = plt.subplots(2, 1, figsize=(14, 7), sharex=True)
        import librosa.display
        S = librosa.amplitude_to_db(np.abs(librosa.stft(out, n_fft=1024, hop_length=80)), ref=np.max)
        librosa.display.specshow(S, sr=fs, hop_length=80, x_axis="time", y_axis="log", ax=ax[0], cmap="magma")
        ax[0].set_ylim(60, 8000)
        for n in notes:
            ax[1].axhline(n, color="#333", lw=0.4)
        if "--in" in args:
            inp, fsi = load(args[args.index("--in") + 1])
            inp = librosa.resample(inp, orig_sr=fsi, target_sr=fs)
            f0i, vi, _ = librosa.pyin(inp, fmin=60, fmax=900, sr=fs, frame_length=1024, hop_length=80, resolution=0.05)
            ax[1].plot(np.arange(len(f0i)) * 80 / fs, 69 + 12 * np.log2(np.where(vi, f0i, np.nan) / 440), color="#6cf", lw=1, label="input")
        ax[1].plot(t, midi, color="#f33", lw=1.4, label="output")
        lo = np.nanmin(midi) if np.isfinite(midi).any() else 40
        hi = np.nanmax(midi) if np.isfinite(midi).any() else 80
        ax[1].set_ylim(lo - 2, hi + 2)
        ax[1].legend(loc="upper right")
        fig.tight_layout()
        fig.savefig(png, dpi=80)


def null(args):
    a, fs = load(args[0])
    b, _ = load(args[1])
    n = min(len(a), len(b))
    a, b = a[:n], b[:n]
    sig = np.sqrt(np.mean(a ** 2)) + 1e-12
    res = np.sqrt(np.mean((a - b) ** 2)) + 1e-12
    # also worst 10 ms window
    w = int(0.01 * fs)
    segs = [(np.sqrt(np.mean((a[i:i + w] - b[i:i + w]) ** 2)), np.sqrt(np.mean(a[i:i + w] ** 2))) for i in range(0, n - w, w)]
    worst = max((r / (s + 1e-9) for r, s in segs if s > sig * 0.1), default=0)
    print(json.dumps({"residual_db": float(20 * np.log10(res / sig)), "worst_window_db": float(20 * np.log10(worst + 1e-12))}))


def clicks(args):
    import scipy.signal as sps
    a, fs = load(args[0])
    b, _ = load(args[1])

    def spikes(x):
        hp = sps.sosfilt(sps.butter(4, 9000, "high", fs=fs, output="sos"), x)
        env = np.abs(hp)
        w = int(0.02 * fs)
        med = sps.medfilt(env[::8], 2 * (w // 16) + 1).repeat(8)[: len(env)] + 1e-5
        ratio = env / med
        peaks, _ = sps.find_peaks(ratio, height=12.0, distance=int(0.005 * fs))
        level = np.abs(x)
        loud = level[peaks] > 1e-4 if len(peaks) else np.array([], dtype=bool)
        return peaks[loud] if len(peaks) else peaks

    pa, pb = spikes(a), spikes(b)
    print(json.dumps({"input_spikes": int(len(pa)), "output_spikes": int(len(pb)),
                      "output_spike_times": [round(float(p / fs), 3) for p in pb[:20]]}))


def points_pitch(args):
    '''Read an aligned WAV and the tuner's points CSV. Check local autocorrelation
    near each stable target, excluding edges, silence and weak correlations.
    This measures local intonation, not the correctness of octave selection.'''
    x, fs = load(args[0])
    events = np.genfromtxt(args[1],delimiter=',',names=True)
    t = events['time']
    m = np.where(events['voiced']>0,events['target'],-1)
    width = round(.04*fs)
    errs, weak = [], 0
    for centre in range(width,len(x)-width,round(.01*fs)):
        i,j = np.searchsorted(t,[centre-width,centre+width])
        if j<=i or m[i]<0 or not (m[i:j]==m[i]).all():continue
        period=fs/(440*2**((m[i]-69)/12))
        lags=np.arange(int(period/2**(1/12))-1,int(period*2**(1/12))+2)
        start=centre-width//2
        ref=x[start:start+width].astype(float)
        compare=np.lib.stride_tricks.sliding_window_view(x[start:],width)[lags]
        c=np.sum(compare*ref,axis=1)/np.sqrt(np.sum(ref**2)*np.sum(compare**2,axis=1)+1e-22)
        k=np.argmax(c)
        if c[k]<.55 or k==0 or k+1==len(c):
            weak+=1
            continue
        den=c[k-1]-2*c[k]+c[k+1]
        measured=lags[k]+(.5*(c[k-1]-c[k+1])/den if den<0 else 0)
        errs.append(abs(1200*np.log2(period/measured)))
    print(json.dumps(dict(target_frames=len(errs),rejected=weak,
        target_median_cents=float(np.median(errs)) if errs else None,
        target_p90_cents=float(np.percentile(errs,90)) if errs else None)))

def gpitch(args):
    """Ground-truth-guided pitch check (limited search can miss octave errors).

    gpitch <out.wav> <gt.f0.json> <key> <scale> [transpose]
    For every voiced ground-truth frame, the expected output note is the allowed note nearest to
    the (transposed) input pitch; the output period is then measured with a YIN difference search
    limited to +-1.5 semitones around it. Reports cents deviation from the nearest allowed note.
    """
    out, fs = load(args[0])
    gt = json.load(open(args[1]))
    key, scale = args[2], args[3].lower()
    transpose = float(args[4]) if len(args) > 4 else 0.0
    notes = allowed_notes(key, scale)
    hop = gt["hop"]
    f0 = np.array(gt["f0"])
    win = int(0.03 * fs)
    devs, times = [], []
    for i, f in enumerate(f0):
        if f <= 0:
            continue
        c = i * hop
        # skip frames near voicing edges or pitch jumps in the ground truth
        lo_i, hi_i = max(0, i - 6), min(len(f0), i + 7)
        neigh = f0[lo_i:hi_i]
        if (neigh <= 0).any() or np.ptp(12 * np.log2(neigh / 440.0)) > 0.6:
            continue
        m_in = 69 + 12 * np.log2(f / 440.0) + transpose
        n_exp = notes[np.argmin(np.abs(notes - m_in))]
        P = fs / (440.0 * 2 ** ((n_exp - 69) / 12.0))
        lags = np.arange(int(P / 1.09), int(P * 1.09) + 2)
        a = c - win // 2
        if a < 0 or a + win + lags[-1] + 1 >= len(out):
            continue
        seg = out[a:a + win + lags[-1] + 2]
        x0 = seg[:win]
        d = np.array([np.sum((x0 - seg[L:L + win]) ** 2) for L in lags])
        k = int(np.argmin(d))
        if 0 < k < len(d) - 1:
            den = d[k - 1] - 2 * d[k] + d[k + 1]
            delta = 0.5 * (d[k - 1] - d[k + 1]) / den if den > 0 else 0.0
        else:
            delta = 0.0
        period = lags[k] + delta
        m_out = 69 + 12 * np.log2(fs / period / 440.0)
        devs.append((m_out - notes[np.argmin(np.abs(notes - m_out))]) * 100.0)
        times.append(c / fs)
    d = np.abs(np.array(devs))
    print(json.dumps({"frames": int(len(d)), "median_abs_cents": float(np.median(d)), "p90_abs_cents": float(np.percentile(d, 90)),
                      "max_abs_cents": float(d.max()), "within_5c": float(np.mean(d < 5)), "within_10c": float(np.mean(d < 10))}))


if __name__ == "__main__":
    mode, rest = sys.argv[1], sys.argv[2:]
    {"points": points_pitch, "pitch": pitch, "null": null, "clicks": clicks, "gpitch": gpitch}[mode](rest)
