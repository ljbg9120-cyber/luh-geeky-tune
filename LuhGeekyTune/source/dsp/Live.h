#pragma once
#include "HistoryBuffer.h"
#include "Tuner.h"

namespace yt::dsp {
// Low-latency lead. Both channels share a read trajectory. Re-centre the delay
// with a raised-cosine crossfade to a head exactly one input cycle away.
class Live {
    HistoryBuffer h[2];
    double level=0, edge=0, previous=0, protect=0;
    int edgeLag=1;
    double fs=48000, delay=0, next=0, ratio=1, centre=0, wet=0, x=1, dx=1;
public:
    // The oversampled drive is inside the 2 ms host delay budget.
    static int latency(double sr,int downstream) {return std::max(12,int(std::lround(.002*sr))-downstream);}
    void prepare(double sr,int downstream) {
        edgeLag=std::max(1,int(std::lround(sr/48000.)));
        fs=sr; centre=latency(sr,downstream);
        for(auto& b:h) b.prepare(int(.1*fs)+32);
        reset();
    }
    void reset() {
        for(auto& b:h) b.clear();
        level=edge=previous=protect=0;
        delay=next=centre; ratio=1; wet=0; x=1;
    }
    void run(const float* const* in,float* const* dst,int n,const Tuner& tuner,float clarity) noexcept {
        auto* p=tuner.pointNear(tuner.horizon());
        const auto& ts=tuner.getSettings();
        const bool neutral=ts.amount==0 && ts.transpose==0 && ts.vibratoCents==0;
        const bool pitched=p && p->voiced && !neutral;
        double input=pitched?p->midiIn-ts.transpose:57.;
        // On a held target, compensate for slow movement between the analysis
        // centre and the read head. No additional audio lookahead is required.
        if(pitched && p->appliedSpeedMs<25 && ts.amount>.5f){
            const auto* prev=tuner.pointNear(p->time-.014*fs);
            if(prev && prev->voiced && p->time-prev->time>.004*fs){
                const double slope=(p->midiIn-prev->midiIn)/(p->time-prev->time);
                const double ahead=clampValue(h[0].end()+.5*n-delay-p->time,0.,.023*fs);
                // Trust a trend only if the middle measurement agrees with it.
                const auto* mid=tuner.pointNear((p->time+prev->time)*.5);
                double residual=mid&&mid->voiced?std::abs(mid->midiIn-prev->midiIn-slope*(mid->time-prev->time)):1.;
                double trust=clampValue((.07-residual)/.06,0.,1.)*clampValue((32.-std::abs(slope)*fs)/14.,0.,1.);
                input+=clampValue(slope*(ahead+.0016*fs+.5*fs/midiToHz(input,ts.a4)),-.23,.23)*trust*ts.amount*(1.-p->appliedSpeedMs/25.);
            }
        }
        const double period=clampValue(fs/midiToHz(input,ts.a4),fs/1200.,fs/50.);
        const double goal=pitched?clampValue(std::exp2((p->midiOut-input)/12.),.4,2.5):1.;
        const double a=onePoleCoeff(.0016,fs), step=1./(.004*fs);
        const double env=onePoleCoeff(.00065,fs),attack=onePoleCoeff(.00038,fs),release=onePoleCoeff(.0028,fs);
        for(int i=0;i<n;++i){
            // Detect short sibilant bursts before the delayed voice reaches
            // the output. Use one decision for both channels. Keep the read
            // trajectory running so the next vowel returns without a reset.
            const double mono=.5*(in[0][i]+in[1][i]);
            const double past=edgeLag==1?previous:.5*(h[0].at(h[0].end()-edgeLag)+h[1].at(h[1].end()-edgeLag));
            previous=mono;
            const double diff=mono-past;
            level+=env*(mono*mono-level);
            edge+=env*(diff*diff-edge);
            double s=clarity*clampValue((edge-.20*level)/(.42*level+1.e-9),0.,1.);
            protect+=(s>protect?attack:release)*(s-protect);
            ratio+=a*(goal-ratio);
            wet=clampValue(wet+(pitched?step:-step),0.,1.);
            double delta=1.-ratio;
            if(wet==0.) {
                delay=centre; ratio=1.; x=1.;
                for(int c=0;c<2;++c) {
                    h[c].push(in[c][i]);
                    dst[c][i]=h[c].at(h[c].end()-1-int(centre));
                }
                continue;
            }
            if(x>=1. && wet>0.) {
                double lower=std::max(8.+std::max(0.,-delta)*.24*period,centre-period*.53);
                if((delta<0 && delay<=lower)||(delta>0 && delay>=std::max(centre+.55*period,period+8.))){
                    next=delay+(delta<0 ? period:-period);
                    // Finish the splice before a rising head reaches the sinc guard.
                    double fade=std::min(.004*fs,.22*period/std::max(.05,std::abs(delta)));
                    if(delta<0) fade=std::min(fade,(delay-5.5)/std::max(.05,-delta));
                    dx=1./std::max(1.,fade);
                    x=0.;
                }
            }
            float w=(float)(.5-.5*std::cos(kPi*x));
            for(int c=0;c<2;++c) {
                h[c].push(in[c][i]);
                auto t=h[c].end()-1;
                const float dry=h[c].at(t-(int)centre);
                auto read=[&](double d){return SincInterpolator::get().read(h[c],double(t)-std::max(5.,d));};
                float y=read(delay);
                if(x<1.) y+=w*(read(next)-y);
                dst[c][i]=dry+float(wet*(1.-protect))*(y-dry);
            }
            delay+=delta;
            if(x<1.){next+=delta; x+=dx; if(x>=1.) delay=next;}
        }
    }
};
}

