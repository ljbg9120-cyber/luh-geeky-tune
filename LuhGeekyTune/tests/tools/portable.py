"""Small NumPy-only helpers for these specific 48 kHz test signals."""
from pathlib import Path
import struct
import numpy as np

def write(path,y,fs,subtype="FLOAT"):
    b=np.array(y,dtype='<f4').tobytes()
    Path(path).write_bytes(struct.pack('<4sI8sIHHIIHH4sI',b'RIFF',36+len(b),b'WAVEfmt ',16,3,1,fs,4*fs,4,32,b'data',len(b))+b)
def read(path,**kwargs):
    b=Path(path).read_bytes()
    fmt,ch,fs=struct.unpack_from('<HHI',b,20)
    assert fmt==3 and b[36:40]==b'data'
    return np.frombuffer(b[44:],dtype='<f4').reshape(-1,ch),fs
def butter(n,f,kind):
    # Digital Butterworth sections via the bilinear transform.
    lo=np.atleast_1d(f)
    a=np.array([1.]); b=np.array([1.])
    w=np.tan(np.pi*lo/2)
    poles=np.exp(1j*np.pi*(2*np.arange(n)+1+n)/(2*n))
    if kind=='band':
        p=np.hstack([np.roots([1,-z*(w[1]-w[0]),w.prod()]) for z in poles])
        zeros=[1,-1]*n
        z0=np.exp(-2j*np.arctan(np.sqrt(w.prod())))
    elif kind=='high':
        p=w[0]/poles; zeros=[1]*n; z0=-1
    else:
        p=w[0]*poles; zeros=[-1]*n; z0=1
    a=np.poly((1+p)/(1-p)).real
    b=np.poly(zeros).astype(float)
    b*=abs(np.polyval(a,z0)/np.polyval(b,z0))
    return b,a
def lfilter(b,a,x):
    size=1<<(len(x)+8192).bit_length()
    return np.fft.irfft(np.fft.rfft(x,size)*np.fft.rfft(b,size)/np.fft.rfft(a,size),size)[:len(x)]

