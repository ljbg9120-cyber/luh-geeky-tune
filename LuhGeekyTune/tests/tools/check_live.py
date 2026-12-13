"""After matrix.py, run check_live.py <build> [<old-render_full>].
Checks use synthetic audio and a simulated gate. No installed DAW is required.
"""
from pathlib import Path
import json, subprocess, sys, wave
import numpy as np
import portable
from analyze import gpitch
build = Path(sys.argv[1]).resolve()
audio = build / "test-audio"
out = build / "monitor-test"
out.mkdir(exist_ok=True)
exe = build / ("render_full.exe" if sys.platform == "win32" else "render_full")
def run(binary, source, target, *params):
    result = subprocess.check_output([str(binary),str(source),str(target),"block=64",*params],text=True)
    data = json.loads(result)
    print(target.name, data)
    x, sr = portable.read(target)
    assert np.isfinite(x).all() and np.max(np.abs(x)) <= 1.0 and sr == 48000
    return x, data
print("Synthetic A minor, hard tuning, 48 kHz, 64-frame blocks. Runtime varies by system.")
for name in ["sing_offkey","low_voice","glide","steady_a3_sharp"]:
    src = audio / (name + ".wav")
    ref = audio / (name + ".f0.json")
    options = ("live=1","speedMs=0","reverbMix=0","comp=0","deEss=0")
    if len(sys.argv)>2:
        old = out / ("Previous-" + name + ".wav")
        run(Path(sys.argv[2]),src,old,*options)
        gpitch([old,ref,"A","minor"])
    dst = out / ("Live-" + name + ".wav")
    signal, metrics = run(exe,src,dst,*options)
    assert metrics["latency"]==96
    gpitch([dst,ref,"A","minor"])
print("Artificially clamped level plus a hard gate. Compare reverb before vs after gate.")
x,sr = portable.read(out / "Live-sing_offkey.wav")
n = int(1.75*sr)
y = np.zeros(sr*4, dtype=np.float32)
y[:n] = np.clip(x[:n,0]*1.45,-.32,.32)
y[n-120:n] *= np.linspace(1.,0.,120)
source = out/"Limited-then-gated.wav"
portable.write(source,y,sr)
args = ("reverbMix=.23","reverbSize=.75")
post,info = run(exe,source,out/"Post.wav","route=1",*args)
wet,sendinfo = run(exe,source,out/"Wet.wav","route=2",*args)
assert info["latency"]==sendinfo["latency"]==0
assert np.max(np.abs(post - wet - y[:,None]))<1e-6
assert np.max(np.abs(wet[:int(.02*sr)]))==0
# Same excitation on both sides of the gate. In A the gate also closes on the reverb.
a=post.copy()
a[n-120:n]*=np.linspace(1.,0.,120)[:,None]
a[n:]=0
def rms(x):return np.sqrt(np.mean(x.astype(np.float64)**2))
early=rms(post[n+sr//8:n+sr//3])
late=rms(post[n+sr:n+sr*5//4])
end=rms(post[-sr//5:])
assert rms(a[n:])==0 and early>late>end>0
print("Post tail RMS in dBFS at 0.125-0.33, 1-1.25 and 2.05-2.25 seconds after cutoff",
      np.round(20*np.log10([early,late,end]),2))
print("Reverb-AB.wav plays the gate after the room first, then before it at 4 seconds.")
with wave.open(str(out/"Reverb-AB.wav"),"wb") as f:
    f.setparams((2,2,sr,0,"NONE",""))
    demo=np.concatenate((a,post))
    demo[-2400:]*=np.linspace(1,0,2400)[:,None]
    f.writeframes(np.rint(demo*28000).astype("<i2").tobytes())
print("PASS Live timings, post-limiter decay, wet-only isolation and audio bounds")
