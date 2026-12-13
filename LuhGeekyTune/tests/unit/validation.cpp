#include "dsp/VocalEngine.h"
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstdint>
#include <limits>
#include <new>
#if defined(_MSC_VER) || defined(__SSE__)
#include <xmmintrin.h>
#endif
using namespace yt::dsp;
// Count standard C++ heap allocations strictly inside a processing call.
static thread_local bool watching=false;
static int allocations=0,errors=0;
void* operator new(std::size_t n){if(watching)++allocations;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
static void check(bool ok,const char* label,double v=0){
    if(!ok)++errors;
    std::printf("%s  %-54s %.6f\n",ok?"PASS":"FAIL",label,v);
}
static VocalParams dry(){
    VocalParams p;p.deEss=p.comp=p.presenceDb=p.airDb=p.reverbMix=0;
    p.lowCutHz=20;p.safetyClip=false;return p;
}
struct Run {
    std::unique_ptr<VocalEngine> engine=std::make_unique<VocalEngine>();
    static constexpr int size=4096;
    float left[size]{},right[size]{},beat[size]{},o1[size]{},o2[size]{};
    double fs=48000;
    int time=0,latency=0;
    void prepare(double rate,int block,VocalStructure settings){
        fs=rate;engine->prepare(fs,block,settings);time=0;
        latency=engine->getLatencySamples();
        if(latency!=VocalEngine::computeLatencySamples(fs,settings))++errors;
    }
    void render(int n,VocalParams p,int midi=-1,bool side=false,bool mono=false){
        const float* in[]={left,right};const float* aux[]={beat};float* out[]={o1,o2};
        watching=true;
        engine->process(in,mono?1:2,side?aux:nullptr,side?1:0,out,mono?1:2,n,p,{140,true},midi<0?0:1<<(midi%12),midi);
        watching=false;time+=n;
    }
};
static double pitch(const std::vector<float>& v,double expected){
    double best=-2;int k=0;
    auto corr=[&](int lag){
        double xy=0,xx=0,yy=0;
        for(size_t i=v.size()/2;i+lag<v.size();++i){
            double x=v[i],y=v[i+lag];xy+=x*y;xx+=x*x;yy+=y*y;
        }
        return xy/std::sqrt(xx*yy+1e-30);
    };
    for(int i=int(48000/expected*.8);i<int(48000/expected*1.2);++i)if(double c=corr(i);c>best){best=c;k=i;}
    if(best<.7)return 9999;
    double dl=corr(k-1),dr=corr(k+1);
    double lag=k+.5*(dl-dr)/(dl+dr-2*best);
    return 1200*std::log2(48000/lag/expected);
}
int main(){
#if defined(_MSC_VER) || defined(__SSE__)
    _mm_setcsr(_mm_getcsr()|0x8040);
#elif defined(__aarch64__)
    // Same flush-to-zero state as hosts and JUCE's ScopedNoDenormals: FPCR.FZ is bit 24 on ARM64.
    uint64_t fpcr;__asm__ __volatile__("mrs %0, fpcr":"=r"(fpcr));
    __asm__ __volatile__("msr fpcr, %0"::"r"(fpcr|(uint64_t(1)<<24)));
#endif
    Run r;FastRandom rng;
    int count=0;
    for(int rate:{44100,48000,88200,96000,176400,192000})for(int block:{1,32,64,127,512,1024,4096}){
        VocalStructure s; s.live=(count%2)!=0;s.voiceRange=count%3;s.stabilizer=(count/2)%4;
        r.prepare(rate,block,s);
        auto p=dry();p.amount=0;
        bool bypass=(count%3==0);
        if(bypass){p.bypass=true;p.drive=.6f;p.outputDb=-8;p.reverbMix=.3f;p.amount=1;}
        auto total=r.latency+rate/8;
        std::vector<float> x(total),y(total);
        double err=0,peak=0;
        while(r.time<total){
            int pos=r.time,n=std::min(block,total-pos);
            for(int i=0;i<n;++i){
                x[pos+i]=r.left[i]=pos+i==0?.8f:rng.nextBipolar()*.16f;
                y[pos+i]=r.right[i]=rng.nextBipolar()*.15f;
            }
            r.render(n,p);
            for(int i=0;i<n;++i){
                int ix=pos+i-r.latency;
                err=std::max({err,std::abs(double(r.o1[i]-(ix>=0?x[ix]:0.f))),std::abs(double(r.o2[i]-(ix>=0?y[ix]:0.f)))});
                if(!std::isfinite(r.o1[i])||!std::isfinite(r.o2[i]))err=100;
            }
        }
        if(err!=0){std::printf("rate %d block %d ",rate,block);check(false,"stereo null",err);}
        ++count;
    }
    check(!errors,"Stereo exact identity / bypass and PDC cases",count);
    int pulseChecks=0;
    for(int rate:{44100,48000,88200,96000,176400,192000})for(int block:{1,32,64,127,512}){
        r.prepare(rate,block,{1,0,true});auto p=dry();p.amount=1.f;
        int expected=int(std::lround(.002*rate));
        int peak=-1;float amp=0;
        while(r.time<=expected+block){
            int pos=r.time;
            for(int i=0;i<block;++i)r.left[i]=r.right[i]=pos+i==0?.5f:0.f;
            r.render(block,p);
            for(int i=0;i<block;++i)if(std::abs(r.o1[i])>amp){amp=std::abs(r.o1[i]);peak=pos+i;}
        }
        if(peak!=expected||r.latency!=expected||amp<.49f)check(false,"Lead impulse / host PDC",peak);
        else ++pulseChecks;
    }
    check(pulseChecks==30,"Live lead impulse at 2 ms, 6 rates x 5 block sizes",pulseChecks);

    // Simulate a limited vocal whose downstream gate closes abruptly at
    // 250 ms. No nonzero input remains. An already excited room must ring
    // out, even if the user closes the send at the same moment.
    for(int route:{0,1,2}) {
        r.prepare(48000,64,{1,0,true,route});
        auto p=dry();p.reverbMix=.46f;p.reverbSize=.86f;p.safetyClip=true;
        double early=0,late=0,after=0,peak=0,first=0;bool valid=true;
        while(r.time<48000*5){
            int offset=r.time;
            if(offset>=12000 && route!=0)p.reverbMix=0.f;
            for(int i=0;i<64;++i){
                int j=offset+i;
                float val=j>=12000?0.f:clampValue(.97f*rng.nextBipolar(),-.43f,.43f);
                if(j==0)val=.35f;
                r.left[i]=r.right[i]=val;
            }
            r.render(64,p);
            for(int i=0;i<64;++i){
                int j=i+offset;
                const double x=r.o1[i],y=r.o2[i],power=x*x+y*y;
                if(!j)first=x;
                valid &= std::isfinite(power);
                peak=std::max({peak,std::abs(x),std::abs(y)});
                if(j>=24000 && j<36000)early+=power;
                if(j>=72000 && j<84000)late+=power;
                if(j>=216000 && j<228000)after+=power;
            }
        }
        const char* name=route==0?"Vocal":route==1?"Post reverb":"Wet return";
        std::printf("Room %s, delay %d samples, stereo RMS after gate %.2f / %.2f / %.2f dBFS\n",
            name,r.latency,10*std::log10(early/24000),10*std::log10(late/24000),10*std::log10(after/24000));
        check(valid && peak<=1. && early>late && late>.000001 && after<late && after>0 &&
            r.latency==(route==0?96:0) && std::abs(first-(route==1?.35:0.))<.00001,
            "Limited then gated audio decays without a cutoff",late);
    }
    // Enable and disable drive after multiple silent FIR intervals. The clean
    // sections must remain sample aligned and the reactivated path must not
    // reintroduce samples from an earlier take.
    {
        r.prepare(48000,32,{1,0,true});
        auto p=dry();p.amount=0;
        bool good=true; float change=0,previous=0,stale=0,clean=0,colour=0;
        while(r.time<96000){
            int pos=r.time;
            p.drive=((pos>=16000&&pos<32000)||pos>=80000)?.58f:0.f;
            for(int i=0;i<32;++i)r.left[i]=r.right[i]=pos+i<64800?.21f*float(std::sin(kTwoPi*(pos+i)*220/48000.)):0.f;
            r.render(32,p);
            for(int i=0;i<32;++i){
                int j=pos+i;
                float x=r.o1[i];
                good &= std::isfinite(x);
                change=std::max(change,std::abs(x-previous));previous=x;
                const float ref=.21f*float(std::sin(kTwoPi*(j-96)*220/48000.));
                if(j>20000 && j<26000)colour=std::max(colour,std::abs(x-ref));
                if(j>40000 && j<63000)clean=std::max(clean,std::abs(x-ref));
                if(j>80000)stale=std::max(stale,std::abs(x));
            }
        }
        check(good&&colour>.015f&&change<.10f,"Live drive blends into the clean path",change);
        check(clean==0.f && stale==0.f,"Live drive restores clean delay with no old audio",std::max(clean,stale));
    }
    double worstCents=0;
    for(int rate:{44100,48000,88200,96000,176400,192000})for(bool live:{false,true}){
        r.prepare(rate,127,{1,0,live});auto p=dry();
        std::vector<float> signal;
        while(r.time<rate){
            for(int i=0;i<127;++i){
                double phase=kTwoPi*224.5*(i+r.time)/rate;
                r.left[i]=r.right[i]=.12f*float(std::sin(phase)+.52*std::sin(phase*2)+.21*std::sin(phase*3));
            }
            r.render(127,p);
            signal.insert(signal.end(),r.o1,r.o1+127);
        }
        double cents=pitch(signal,220.*48000./rate);
        worstCents=std::max(std::abs(cents),worstCents);
        if(!std::isfinite(cents)||std::abs(cents)>4) {
            std::printf("%d Hz mode %d ",rate,(int)live);check(false,"Pitch error",cents);
        }
    }
    check(worstCents<4,"Worst sustained A3 error, 6 rates x 2 modes (cents)",worstCents);
    for(bool live:{false,true})for(int midi:{-1,60}){
        r.prepare(48000,64,{1,0,live});
        auto p=dry();p.midiMode=midi<0?0:2;p.glideMs=45;
        std::vector<float> y;
        while(r.time<72000){
            for(int i=0;i<64;++i){
                double t=(i+r.time)/r.fs;
                r.left[i]=.25f*float(std::sin(2*kPi*224.3*t)+.28*std::sin(4*kPi*224.3*t));
            }
            r.render(64,p,midi,false,true); y.insert(y.end(),r.o1,r.o1+64);
        }
        double cents=pitch(y,midi<0?220:midiToHz(60));
        check(std::abs(cents)<(live?4.:2.),live?(midi<0?"Live correction cents":"Live MIDI target cents"):(midi<0?"Studio correction cents":"Studio MIDI target cents"),cents);
    }
    r.prepare(48000,256,{});
    auto p=dry();p.keyMode=1;p.chordLock=true;
    r.engine->requestListen(true);
    float bleed=0;
    while(r.time<48000*4){
        for(int i=0;i<256;++i){
            double t=(r.time+i)/r.fs;
            r.left[i]=r.right[i]=0;
            r.beat[i]=float(.21*std::sin(kTwoPi*220*t)+.19*std::sin(kTwoPi*midiToHz(60)*t)+.17*std::sin(kTwoPi*midiToHz(64)*t));
        }
        r.render(256,p,-1,true);
        for(int i=0;i<256;++i)bleed=std::max(bleed,std::abs(r.o1[i]));
    }
    auto& telemetry=r.engine->getTelemetry();
    check(bleed==0,"Beat path rejection",bleed);
    check(telemetry.keySource==1&&telemetry.keyMinor&&telemetry.keyRoot==9,"Sidechain key A minor",telemetry.keyRoot.load());
    check(telemetry.chord==21,"Live A minor triad",telemetry.chord.load());
    check(telemetry.listening&&telemetry.listenRoot==9,"Listen capture",telemetry.listenRoot.load());
    for(bool live:{false,true}) {
        r.prepare(48000,128,{1,0,live});
        p=VocalParams();p.crowd=1;p.octDownLevel=.37f;p.octUpLevel=.41f;
        p.harm1Level=p.harm2Level=.23f;p.doubleAmount=.61f;p.delayMix=.28f;p.throwMix=.3f;
        p.throwPitch=-12;p.drive=.23f;p.stutterAmount=.53f;p.filterMix=.71f;p.filterLfoDepth=2;
        p.panDepth=.86f;p.crushMix=.42f;p.vocoder=.55f;p.switchMode=2;
        float peak=0;bool finite=true;
        const auto begin=std::chrono::steady_clock::now();
        while(r.time<48000*3){
            for(int i=0;i<128;++i){
                double t=(r.time+i)/r.fs;
                float y=float(std::sin(kTwoPi*169.35*t)*.19+std::sin(kTwoPi*338.7*t)*.08);
                r.left[i]=r.right[i]=(t>.90&&t<1.33)||t>2.6?0.f:y;
                if(r.time+i==531)r.left[i]=std::numeric_limits<float>::quiet_NaN();
                if(r.time+i==1031)r.right[i]=std::numeric_limits<float>::infinity();
            }
            p.speedMs=60.f+63.f*std::sin(.00008f*r.time);
            p.formantSemis=3.f*std::sin(.00012f*r.time);p.width=1+std::sin(.0004f*r.time);
            r.render(128,p);
            for(int i=0;i<128;++i){
                if(!std::isfinite(r.o1[i])||!std::isfinite(r.o2[i]))finite=false;
                peak=std::max({peak,std::abs(r.o1[i]),std::abs(r.o2[i])});
            }
        }
        auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();
        check(finite&&peak>.001&&peak<=1,"Finite output under automation with NaN and Inf inputs",peak);
        check(telemetry.persona>.95f,"Alternate phrase voice engaged",telemetry.persona.load());
        check(!r.engine->late(),"All layers, late samples",double(r.engine->late()));
        check(!r.engine->underruns(),"All layers, underruns",double(r.engine->underruns()));
        std::printf("%s heavy chain realtime factor %.3f\n",live?"Live":"Studio",elapsed/3.);
    }
    check(allocations==0,"C++ operator new calls inside DSP render",allocations);
    return errors>0;
}
