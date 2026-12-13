#pragma once
#include "Parameters.h"
#include "dsp/fx/ExtraVoices.h"

namespace yt {
// Where File::moveToTrash() sends deleted user presets, named the way the OS names it.
inline juce::String trashName(){
   #if JUCE_WINDOWS
    return "Recycle Bin";
   #else
    return "Trash";
   #endif
}
struct Display {
    float in=0,out=0,comp=0,ess=0,confidence=0,listenConfidence=0,persona=0;
    int root=0,source=0,mask=0,listenRoot=-1,chord=-1;
    bool minor=false,listening=false,listenMinor=false;
    double time=0,rate=48000;
    std::array<float,12> chroma{};
};
class Processor final : public juce::AudioProcessor, private juce::Timer {
public:
    explicit Processor(juce::File presetDirectory = {});
    ~Processor() override;
    const juce::String getName()const override{return "Luh Geeky Tune";}
    bool acceptsMidi()const override{return true;}
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return 12.;}
    void prepareToPlay(double,int)override;
    void releaseResources()override{}
    void reset()override;
    bool isBusesLayoutSupported(const BusesLayout&)const override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;
    void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&)override;
    void processBlockBypassed(juce::AudioBuffer<float>&,juce::MidiBuffer&)override;
    juce::AudioProcessorParameter* getBypassParameter()const override{return params.control[id::bypass];}
    int getNumPrograms()override{return (int)bank().size();}
    int getCurrentProgram()override{return program.load();}
    void setCurrentProgram(int)override;
    const juce::String getProgramName(int i)override{return juce::isPositiveAndBelow(i,getNumPrograms())?bank()[i].name:juce::String();}
    void changeProgramName(int,const juce::String&)override{}
    void getStateInformation(juce::MemoryBlock&)override;
    void setStateInformation(const void*,int)override;
    bool hasEditor()const override{return true;}
    juce::AudioProcessorEditor* createEditor()override;
    void readDisplay(Display&,std::vector<dsp::PitchSnapshot>&);
    void audition(int pc){bellNote.store(pc);}
    void listen(bool start){listenCmd.store(start?1:2);}
    State tree;
    Params params;
    std::atomic<int> program{0},revision{0},zoom{100};
    std::atomic<bool> hints{true};
    struct Memory { Snapshot data{}; int index=0; juce::String user; };
    Memory capture();
    void restore(const Memory&);
    void checkpoint();
    void undo(bool redo);
    void compare();
    void factory(int);
    void init();
    void rescan();
    juce::String saveUser(juce::String);
    juce::String removeUser(int);
    juce::String loadUser(int);
    juce::String userName();
    std::vector<juce::File> users;
    std::vector<Memory> past,future;
    bool slotB=false;
private:
    void timerCallback()override;
    void process(juce::AudioBuffer<float>&,juce::MidiBuffer&,bool);
    void keyLink(Values&)noexcept;
    std::unique_ptr<dsp::VocalEngine> engine;
    dsp::Bell bell;
    std::atomic<int> bellNote{-1},listenCmd{0};
    std::array<uint64_t,128> held{};
    uint64_t serial=0;
    std::atomic<double> rate{0};
    std::atomic<int> block{512};
    int lastGroup=0,lastKey=-1;
    std::atomic<bool> custom{false};
    juce::File userDirectory;
    juce::CriticalSection names;
    juce::String user;
    Memory other;
};
}

