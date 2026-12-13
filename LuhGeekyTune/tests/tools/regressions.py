"""Repeatable signal checks. Run with a build path and optional 1.1 build path."""
from pathlib import Path
import subprocess as sp, sys
import numpy as np
import portable
build=Path(sys.argv[1]).resolve()
out=build/'diagnostics'
out.mkdir(exist_ok=True)
fs=48000
t=np.arange(fs*2)/fs
def trajectory(voice,tag,grip=0,b=build):
    wav=out/(tag+'.wav')
    csv=wav.with_suffix('.csv')
    portable.write(wav,voice,fs)
    sp.check_output([b/'render',wav,out/'aligned.wav','points='+str(csv),'grip='+str(grip),'block=64'])
    p=np.loadtxt(csv,delimiter=',',skiprows=1)
    return p[(p[:,0]>.15*fs)&(p[:,0]<1.93*fs)&(p[:,-1]>0)]
def octave(b):
    errors=[]
    for hz in [91,112,138,172,209,260,323,395,457]:
        for partial in (2,3):
            phase=2*np.pi*hz*t
            voice=.035*np.sin(phase)+.23*np.sin(partial*phase+.15)+.05*np.sin(partial*2*phase)
            p=trajectory(voice,'harmonic',b=b)
            if len(p)<90:errors.append(9999.)
            else: errors.append(round(abs(np.median(p[:,1])-69-12*np.log2(hz/440))*100,2))
    return np.array(errors)
if len(sys.argv)>2:
    old=octave(Path(sys.argv[2]).resolve())
    print('Earlier release, cents from the actual input frequency',old)
    print('Earlier release within 5 cents:',sum(old<5),'of',len(old))
new=octave(build)
print('New detector and pitch marks, median error in cents per tone',new)
print('New within 5 cents:',sum(new<5),'of',len(new))
def oscillator(notes):
    return .23*np.sin(np.cumsum(2*np.pi*440*2**((notes-69)/12)/fs))
edge=oscillator(57.5+.088*np.sin(t*2*np.pi*14))
def jumps(notes):return int(sum(np.diff(notes)!=0))
switches=[jumps(trajectory(edge,'boundary',g)[:,3]) for g in (0,.9)]
print('Near a semitone boundary, target changes at 0% and 90% grip',switches)
p=trajectory(oscillator(54+t*6),'slide',.9)
print('Continuous slide with 90% grip, first/last target and changes',p[0,3],p[-1,3],jumps(p[:,3]))
assert switches[0]>30 and switches[1]<.25*switches[0] and jumps(p[:,3])>=10
# Use an isolated broadband consonant directly after a shifted vowel.
rng=np.random.default_rng(723)
voice=.22*np.sin(2*np.pi*211*t)
cut=fs
voice[cut:]=0
voice[cut:cut+1200]=.11*rng.standard_normal(1200)
portable.write(out/'noise.wav',voice,fs)
scores=[]
for amount in (0,1):
    path=out/('protect'+str(amount)+'.wav')
    sp.check_output([build/'render_full',out/'noise.wav',path,'block=64','live=1','speedMs=0','clarity='+str(amount),'lowCutHz=20','deEss=0','comp=0','reverbMix=0','airDb=0','presenceDb=0'])
    y=portable.read(path)[0][:,0]
    scores.append(float(np.corrcoef(y[cut:cut+384],voice[cut:cut+384])[0,1]))
print('First 8 ms of noise, correlation to clean source with Consonants off/on',scores)
assert scores[1]>.90 and scores[1]>scores[0]+.15
assert (new<5).all()
for live in (0,1):
    def audition(title, *args):
        path=out/(title+'.wav')
        sp.check_output([build/'render_full',out/'noise.wav',path,'block=127','live='+str(live),'speedMs=0',*args])
        return portable.read(path)[0]
    a=audition('solo','tuneOnly=1','vocoder=.4','drive=.2','crowd=.375','doubleAmount=.4','reverbMix=.58','delayMix=.8')
    b=audition('lead','lowCutHz=20','deEss=0','comp=0','reverbMix=0','airDb=0','presenceDb=0')
    peak=np.max(np.abs(a-b))
    print('Tune only vs clean lead, Live =',live,'peak difference',peak)
    assert peak<1.e-6
print('PASS harmonic dominance, note boundaries, intentional slides and consonant attacks')

