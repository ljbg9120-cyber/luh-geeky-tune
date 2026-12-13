"""Run the same renders on Windows or Linux. Uses only Python and NumPy."""
from pathlib import Path
import sys, subprocess as sp, json, shlex
import numpy as np
import portable
from analyze import gpitch, points_pitch
here=Path(__file__).parent
build=Path(sys.argv[1]).resolve()
out=build/'test-audio'
def run(*args):return sp.check_output([str(x) for x in args],text=True).strip()
run(sys.executable,here/'make_test_signals.py',out)
run(sys.executable,here/'make_beats.py',out/'beats')
print(run(build/'test_key',*sorted((out/'beats').glob('*.wav'))))
fails=0
def transients(x):
    hp=np.abs(portable.lfilter(*portable.butter(4,9000/24000,'high'),x))
    med=np.median(np.lib.stride_tricks.sliding_window_view(np.pad(hp[::8],60),121),axis=1)
    ratio=hp/(np.repeat(med,8)[:len(x)]+1.e-5)
    hits=np.where((ratio>12)&(np.abs(x)>1.e-4)&(ratio>np.roll(ratio,1))&(ratio>np.roll(ratio,-1)))[0]
    peaks=[]
    for h in hits:
        if not peaks or h-peaks[-1]>240:peaks.append(h)
    return len(peaks)
def check(name,sig,options):
    global fails
    src=out/(sig+'.wav');dst=out/(name+'.wav')
    info=json.loads(run(build/'render',src,dst,*options,'points='+str(dst.with_suffix('.csv'))))
    x=portable.read(src)[0][:,0];y=portable.read(dst)[0][:,0]
    ok=np.isfinite(y).all() and not info['underruns'] and not info['late']
    print(name,info,'peak',round(float(np.max(np.abs(y))),4),'PASS' if ok else 'FAIL',flush=True)
    if not ok:fails+=1
    if name.startswith('signal_'):
        print('Transient peak counts (in/out)',transients(x),transients(y))
        gpitch([dst,src.with_suffix('.f0.json'),'A','minor'])
        points_pitch([dst,dst.with_suffix('.csv')])
    if name=='identity':
        print('Null peak error',np.max(np.abs(y-x)))
        if not np.array_equal(y,x):fails+=1
for line in (here/'run_matrix.sh').read_text().splitlines():
    if line.startswith('check ') and not line.startswith('check {'):
        _,name,sig,*args=shlex.split(line)
        check(name,sig,args)
for sig in ['sing_offkey','low_voice','glide','steady_a3_sharp']:
    check('signal_'+sig,sig,['speed=0','key=A','scale=minor'])
check('identity','sing_offkey',['amount=0'])
sys.exit(fails)

