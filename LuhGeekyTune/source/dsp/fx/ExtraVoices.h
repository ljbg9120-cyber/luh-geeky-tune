#pragma once
#include "../Biquad.h"
#include "../Scale.h"

namespace yt::dsp {
// The modulator drives matched analysis and carrier filter banks. A polyBLEP
// saw follows the pitch curve. Unvoiced fricatives pass through the dry path.
class ChannelVocoder {
    struct Band { Biquad mod, synth; float env=0; };
    std::array<Band,16> bands;
    double fs=48000, phase=0, inc=.003;
    float attack=0, release=0, smooth=0, gain=0;
public:
    void prepare(double sr){
        fs=sr; attack=onePoleCoeff(.002,sr); release=onePoleCoeff(.028,sr); smooth=onePoleCoeff(.005,sr);
        int k=0;
        for(auto& b:bands){
            auto c=BiquadCoeffs::bandPass(sr,95*std::pow(95.,k++/15.),3.1);
            b.mod.setCoeffs(c); b.synth.setCoeffs(c);
        }
        reset();
    }
    void reset(){for(auto& b:bands){b.mod.reset(); b.synth.reset(); b.env=0;} phase=0; gain=0;}
    void process(float* l,float* r,int n,double hz,float mix){
        if(mix<=0 && gain<1e-5f) {if(gain>0)reset();return;}
        for(int i=0;i<n;++i){
            if(hz>0) inc+=smooth*(clampValue(hz,48.,1300.)/fs-inc);
            gain+=smooth*((hz>0?mix:0.f)-gain);
            phase+=inc; if(phase>=1.)phase-=1.;
            double carrier=2.*phase-1.;
            if(phase<inc)carrier+=std::pow(phase/inc-1.,2);
            if(phase>1.-inc)carrier-=std::pow((phase-1.)/inc+1.,2);
            float dry=.5f*(l[i]+r[i]),y=0;
            for(auto& b:bands){
                float a=std::abs(b.mod.process(dry));
                b.env+=(a>b.env?attack:release)*(a-b.env);
                y+=b.env*b.synth.process((float)carrier);
            }
            l[i]+=gain*(3.8f*y-l[i]);r[i]+=gain*(3.8f*y-r[i]);
        }
    }
};

class Bell {
    struct Voice {double t=0,f=0;};
    Voice v[3];
    double sr=48000;
public:
    void prepare(double rate){ sr=rate; for(auto& a:v)a={}; }
    void strike(int pc,NoteMask mask,bool chord,float ref){
        for(int i=0;i<3;++i)
            v[i]={0.,i==0||chord?midiToHz(i?stepInScale(60+pc,2*i,mask):60+pc,ref):0.};
    }
    void render(float* const* out,int channels,int count){
        for(auto& a:v) if(a.f>0){
            for(int i=0;i<count;++i){
                double t=a.t/sr, p=kTwoPi*a.f*t;
                float y=float(.071*std::min(t*220.,1.)*std::exp(-5.*t)*std::sin(p+3.*std::exp(-10.*t)*std::sin(2.71*p)));
                for(int c=0;c<channels;++c)out[c][i]+=y;
                if(++a.t>sr*1.5){a.f=0;break;}
            }
        }
    }
};
}

