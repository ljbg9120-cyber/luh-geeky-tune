#include "../../source/dsp/fx/Drive.h"
#include <cstdio>
#include <complex>
using namespace yt::dsp;
int main(){ VocalDrive d; d.prepare(48000,1); const int N=8192; std::vector<float> x(N,0); x[0]=1; float* p[1]={x.data()}; d.process(p,1,N);
  for (double f : {500.0, 1000.0, 3000.0, 8000.0}) { std::complex<double> H=0; for(int k=0;k<N;++k) H+= (double)x[k]*std::polar(1.0,-2*M_PI*f*k/48000);
    double ph=std::arg(H); // delay = -phase/omega (mod period)
    double w=2*M_PI*f/48000; double dly=-ph/w; while(dly<0) dly+=2*M_PI/w; printf("f=%5.0f |H|=%.4f delay=%.4f (+k*%.1f)\n", f, std::abs(H), dly, 2*M_PI/w); }
}
