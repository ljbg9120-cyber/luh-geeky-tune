#include "Processor.h"

namespace yt {
using namespace juce;
namespace {
struct KeyGroup {
    std::atomic<int> value{-1}, members{0};
};
KeyGroup groups[5];
void leave(int g){
    if(g && groups[g].members.fetch_sub(1)==1)groups[g].value.store(-1);
}
}
Processor::Processor(juce::File presetDirectory):AudioProcessor(BusesProperties()
    .withInput("Vocal",AudioChannelSet::stereo(),true)
    .withInput("Beat",AudioChannelSet::stereo(),false)
    .withOutput("Output",AudioChannelSet::stereo(),true)),
    tree(*this,nullptr,"LuhGeekyTuneState",layout()),params(tree){
    userDirectory=presetDirectory==File()?File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("LuhGeekyTune/Presets"):presetDirectory;
    other.data=bank()[0].data;
    startTimerHz(18);
}
Processor::~Processor(){stopTimer(); leave(lastGroup);}
bool Processor::isBusesLayoutSupported(const BusesLayout& l)const {
    auto audio=[](const AudioChannelSet& s){return s==AudioChannelSet::mono()||s==AudioChannelSet::stereo();};
    if(!audio(l.getMainInputChannelSet())||!audio(l.getMainOutputChannelSet()))return false;
    if(l.getMainInputChannelSet().size()>l.getMainOutputChannelSet().size())return false;
    return l.inputBuses.size()<2||l.getChannelSet(true,1).isDisabled()||audio(l.getChannelSet(true,1));
}
void Processor::prepareToPlay(double sr,int n){
    sr=sr>0?sr:48000;
    auto next=std::make_unique<dsp::VocalEngine>();
    next->prepare(sr,n,params.read());
    {
        ScopedLock lock(getCallbackLock());
        engine.swap(next); rate.store(sr); block.store(n); held.fill(0); serial=0; bell.prepare(sr);
        setLatencySamples(engine->getLatencySamples());
    }
}
void Processor::reset(){
    if(engine)engine->reset();
    held.fill(0);serial=0;bell.prepare(std::max(1.,rate.load()));
}
// Structural controls are non-automatable. Allocate a replacement on the
// message thread and swap between blocks, retaining the old engine until then.
void Processor::timerCallback(){
    double sr=rate.load();
    if(sr<=0)return;
    dsp::VocalStructure want=params.read();
    {
        ScopedTryLock l(getCallbackLock());
        if(!l.isLocked() || !engine || engine->getStructure()==want)return;
    }
    auto next=std::make_unique<dsp::VocalEngine>();
    next->prepare(sr,block.load(),want);
    {
        ScopedLock l(getCallbackLock());
        if(rate.load()!=sr||want!=params.read())return;
        engine.swap(next);
        setLatencySamples(engine->getLatencySamples());
    }
}
void Processor::keyLink(Values& v)noexcept {
    // Manual edits publish once. A Beat Lock source publishes live estimates.
    const int group=v.link;
    auto encode=[](int root,int scale,int toggles){return root|(scale<<4)|(toggles<<8);};
    const int local=encode(v.keyRoot,v.scale,v.noteToggles);
    if(group!=lastGroup){
        leave(lastGroup); lastGroup=group;lastKey=local;
        if(group&&groups[group].members.fetch_add(1)==0)groups[group].value.store(local);
    }
    if(!group)return;
    auto& shared=groups[group].value;
    if(v.keyMode==1){
        auto& t=engine->getTelemetry();
        if(t.keySource.load()!=0) shared.store(encode(t.keyRoot.load(),dsp::VocalEngine::familyScale(v.scale,t.keyMinor.load()),0));
    }else if(local!=lastKey)shared.store(local);
    else if(int key=shared.load();key>=0){
        v.keyRoot=key&15;v.scale=(key>>4)&15;v.noteToggles=(key>>8)&4095;
    }
    lastKey=local;
}
void Processor::processBlock(AudioBuffer<float>& b,MidiBuffer& m){process(b,m,false);}
void Processor::processBlockBypassed(AudioBuffer<float>& b,MidiBuffer& m){process(b,m,true);}
void Processor::process(AudioBuffer<float>& audio,MidiBuffer& midi,bool bypassed){
    ScopedNoDenormals guard;
    if(!engine||audio.getNumChannels()==0){midi.clear();return;}
    auto v=params.read(); v.bypass|=bypassed;
    if(engine->getStructure().route!=0)v.link=0;
    keyLink(v);
    dsp::HostInfo clock;
    if(auto* ph=getPlayHead())if(auto pos=ph->getPosition()){
        if(auto bpm=pos->getBpm();bpm&&std::isfinite(*bpm)&&*bpm>0)clock.bpm=*bpm;
        clock.playing=pos->getIsPlaying();
    }
    int request=listenCmd.exchange(0);
    if(request)engine->requestListen(request==1);
    const int pc=bellNote.exchange(-1);
    if(pc>=0&&!v.bypass&&engine->getStructure().route==0)bell.strike(pc,dsp::VocalEngine::scaleFor(v.keyRoot,v.scale,v.noteToggles),v.bell==2,v.a4);
    const int ni=getMainBusNumInputChannels(),no=getMainBusNumOutputChannels(),ns=getChannelCountOfBus(true,1);
    int start=0;
    auto pump=[&](int end){
        if(end<=start)return;
        const float* in[2]{}; const float* sc[2]{}; float* out[2]{};
        for(int c=0;c<ni;c++)in[c]=audio.getReadPointer(c,start);
        for(int c=0;c<ns;c++)sc[c]=audio.getReadPointer(ni+c,start);
        for(int c=0;c<no;c++)out[c]=audio.getWritePointer(c,start);
        dsp::NoteMask mask=0;
        int last=-1;
        for(int k=0;k<128;++k)if(held[k]){
            mask|=1<<(k%12);
            if(last<0||held[k]>held[last])last=k;
        }
        engine->process(in,ni,ns?sc:nullptr,ns,out,no,end-start,v,clock,mask,last);
        if(!v.bypass)bell.render(out,no,end-start);
        start=end;
    };
    for(auto ev:midi){
        if(ev.numBytes<3)continue;
        int status=ev.data[0]&0xf0, key=ev.data[1]&127;
        if(status!=0x90&&status!=0x80&&status!=0xb0)continue;
        pump(jlimit(0,audio.getNumSamples(),ev.samplePosition));
        if(status==0xb0){if(key==120||key==123)held.fill(0);}
        else held[key]=(status==0x90&&ev.data[2])?++serial:0;
    }
    pump(audio.getNumSamples()); midi.clear();
}
void Processor::readDisplay(Display& d,std::vector<dsp::PitchSnapshot>& points){
    points.clear();
    ScopedTryLock l(getCallbackLock());
    if(!l.isLocked()||!engine)return;
    d.rate=rate.load(); auto& t=engine->getTelemetry();
    d.in=t.inPeak.exchange(0); d.out=t.outPeak.exchange(0);
    d.comp=t.compGrDb.load(); d.ess=t.deEssDb.load();
    d.time=t.outputTimeSeconds.load(); d.root=t.keyRoot.load(); d.minor=t.keyMinor.load();
    d.mask=t.activeNoteMask.load(); d.source=t.keySource.load(); d.confidence=t.keyConfidence.load();
    d.chord=t.chord.load(); d.listening=t.listening.load(); d.listenRoot=t.listenRoot.load();
    d.listenConfidence=t.listenConfidence.load(); d.listenMinor=t.listenMinor.load(); d.persona=t.persona.load();
    for(int i=0;i<12;++i)d.chroma[i]=t.chroma[i].load();
    dsp::PitchSnapshot s;
    while(points.size()<8192&&engine->getPitchQueue().pop(s))points.push_back(s);
}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new yt::Processor();}

